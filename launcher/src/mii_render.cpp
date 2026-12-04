// Peanuts Native for Linux — Miis drawn from the player's own firmware parts, as the Android app draws them (dev.peanuts.mii: MiiParts, Tegra, MiiPixels,
// MiiLook, MiiGl; their layouts and numbers from the vee project, github.com/j0lol/vee, MIT or Apache-2.0, and bcdec, github.com/iOrange/bcdec, MIT or
// Unlicense). OpenGL ES 3 of its own, through EGL with no window (EGL and GLES and zlib are opened at run time, so the launcher starts where they are missing),
// on a thread of its own; pictures come back as premultiplied RGBA rows, top to bottom (mii_render.hpp).
#include "mii_render.hpp"
#include "core.hpp"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <dlfcn.h>
#include <fcntl.h>
#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <sys/mman.h>
#include <sys/stat.h>
#include <thread>
#include <unistd.h>

namespace pn {

// ====================================================================== the parts files (MiiParts, Tegra) ======================================================
namespace {
enum { T_HAT = 0, T_EYE, T_EYEBROW, T_BEARD, T_WRINKLE, T_MAKEUP, T_GLASS, T_MOLE, T_MOUTH, T_MUSTACHE, T_NOSELINE };
enum { S_BEARD = 0, S_FACELINE, S_MASK, S_HAT_NORMAL, S_HAT_CAP, S_FOREHEAD_NORMAL, S_FOREHEAD_CAP, S_HAIR_NORMAL, S_HAIR_CAP, S_GLASS, S_NOSE, S_NOSELINE };
const int TEX_COUNT[] = {132, 62, 24, 2, 12, 12, 20, 2, 37, 6, 18};
const int SHAPE_COUNT[] = {4, 12, 12, 132, 132, 132, 132, 132, 132, 1, 18, 18};
enum { F_R8 = 0, F_RG8, F_RGBA8, F_BC4, F_BC5, F_BC7, F_ASTC4X4 };
const int TEX_ENTRIES = 0x64, TEX_ENTRY = 0x1c, SHAPE_ENTRIES = 0x6c, SHAPE_ENTRY = 0x58, HAIR_TRANSFORM = 0x48, FACELINE_TRANSFORM = 0x24;
int sum(const int *a, int n) { int s = 0; for (int i = 0; i < n; i++) s += a[i]; return s; }
const int TEX_PARTS = sum(TEX_COUNT, 11), SHAPE_PARTS = sum(SHAPE_COUNT, 12);
const int HAIR_TRANSFORMS_AT = SHAPE_ENTRIES + SHAPE_ENTRY * SHAPE_PARTS, FACELINE_TRANSFORMS_AT = HAIR_TRANSFORMS_AT + HAIR_TRANSFORM * 132;
const int SHAPE_TABLES_END = FACELINE_TRANSFORMS_AT + FACELINE_TRANSFORM * 12;
const char *TEXTURE_FILES[] = {"NXTextureMidSRGB.dat", "NXTextureMidLinear.dat", "NXTextureLowSRGB.dat", "NXTextureLowLinear.dat"};
const char *SHAPE_FILES[] = {"ShapeMid.dat", "ShapeHigh.dat"};

std::string model_dir() {
    const char *e = getenv("DM_MII_MODEL"); if (e && *e) return e;
    return P.data + "/firmware/miimodel";
}
std::string first_file(const std::string &dir, const char *const *names, int n) {
    for (int i = 0; i < n; i++) { struct stat st; std::string f = dir + "/" + names[i]; if (!stat(f.c_str(), &st) && S_ISREG(st.st_mode) && st.st_size > 0) return f; }
    return "";
}

struct Tex { int w = 0, h = 0, format = 0; std::vector<uint8_t> data; };
struct Shape { std::vector<float> pos, nor, uv; std::vector<uint16_t> idx; };

// zlib's uncompress, opened at run time
typedef int (*uncompress_t)(uint8_t *, unsigned long *, const uint8_t *, unsigned long);
uncompress_t z_uncompress() {
    static uncompress_t f = [] { void *h = dlopen("libz.so.1", RTLD_NOW | RTLD_LOCAL); if (!h) h = dlopen("libz.so", RTLD_NOW | RTLD_LOCAL); return h ? (uncompress_t)dlsym(h, "uncompress") : nullptr; }();
    return f;
}

struct Mapped {
    const uint8_t *p = nullptr; size_t n = 0;
    bool open(const std::string &f) {
        int fd = ::open(f.c_str(), O_RDONLY | O_CLOEXEC); if (fd < 0) return false;
        struct stat st; if (fstat(fd, &st) || st.st_size <= 0 || st.st_size > (64 << 20)) { close(fd); return false; }
        void *m = mmap(nullptr, (size_t)st.st_size, PROT_READ, MAP_PRIVATE, fd, 0); close(fd);
        if (m == MAP_FAILED) return false;
        p = (const uint8_t *)m; n = (size_t)st.st_size; return true;
    }
    uint32_t u32(size_t at) const { uint32_t v = 0; if (at + 4 <= n) memcpy(&v, p + at, 4); return v; }
    uint16_t u16(size_t at) const { uint16_t v = 0; if (at + 2 <= n) memcpy(&v, p + at, 2); return v; }
    uint8_t u8(size_t at) const { return at < n ? p[at] : 0; }
    float f32(size_t at) const { float v = 0; if (at + 4 <= n) memcpy(&v, p + at, 4); return v; }
};

int entry(const int *counts, int kinds, int kind, int index) {
    if (kind < 0 || kind >= kinds || index < 0 || index >= counts[kind]) return -1;
    int n = 0; for (int k = 0; k < kind; k++) n += counts[k];
    return n + index;
}
bool inflate_part(const Mapped &f, uint32_t off, uint32_t stored, uint32_t size, std::vector<uint8_t> &out) {
    if (!z_uncompress() || !stored || !size || (uint64_t)off + stored > f.n || size > (64u << 20)) return false;
    out.assign(size, 0); unsigned long got = size;
    if (z_uncompress()(out.data(), &got, f.p + off, stored) != 0 || got != size) return false;
    return true;
}
int block_height_mip0(int rows) { int hh = rows + rows / 2; return hh >= 128 ? 16 : hh >= 64 ? 8 : hh >= 32 ? 4 : hh >= 16 ? 2 : 1; }
size_t tegra_offset(int x, int y, int widthBytes, int bh) {
    int gobsWide = (widthBytes + 63) / 64, blockRows = 8 * bh;
    int block = (y / blockRows) * gobsWide + x / 64, inBlock = ((y % blockRows) / 8) * 512;
    int gx = x % 64, gy = y % 8;
    int inGob = (gx / 32) * 256 + (gy / 2) * 64 + ((gx % 32) / 16) * 32 + (gy % 2) * 16 + gx % 16;
    return (size_t)block * 512 * bh + inBlock + inGob;
}
size_t tegra_size(int widthBytes, int rows, int bh) { int gobsWide = (widthBytes + 63) / 64, blockRows = 8 * bh; return (size_t)gobsWide * ((rows + blockRows - 1) / blockRows) * 512 * bh; }
int block_size(int f) { return f >= F_BC4 ? 4 : 1; }
int bytes_per_block(int f) { switch (f) { case F_R8: return 1; case F_RG8: return 2; case F_RGBA8: return 4; case F_BC4: return 8; default: return 16; } }

float half_f(uint16_t h) {
    int s = (h >> 15) & 1, e = (h >> 10) & 0x1f, m = h & 0x3ff; float v;
    if (e == 0) v = m * (1.f / (1 << 24));
    else if (e == 31) v = m == 0 ? INFINITY : NAN;
    else { uint32_t b = (uint32_t)(e - 15 + 127) << 23 | (uint32_t)m << 13; memcpy(&v, &b, 4); }
    return s ? -v : v;
}
float snorm10(int32_t bits) { int v = (int32_t)((uint32_t)bits << 22) >> 22; return std::max(-1.f, v / 511.f); }

struct Parts {
    Mapped tex, shape; std::string texName, shapeName;
    bool open(std::string &why) {
        std::string dir = model_dir(), t = first_file(dir, TEXTURE_FILES, 4), s = first_file(dir, SHAPE_FILES, 2);
        if (t.empty() || s.empty()) { why = "Your firmware's Mii parts are missing (" + dir + "): import your firmware in Settings to see your Miis"; return false; }
        if (!tex.open(t) || !shape.open(s)) { why = "The Mii parts could not be read"; return false; }
        if (tex.n < (size_t)(TEX_ENTRIES + TEX_ENTRY * TEX_PARTS) || memcmp(tex.p, "NFTR", 4)) { why = t + ": not a Mii texture file"; return false; }
        if (shape.n < (size_t)SHAPE_TABLES_END || memcmp(shape.p, "NFSR", 4)) { why = s + ": not a Mii shape file"; return false; }
        texName = t.substr(t.rfind('/') + 1); shapeName = s.substr(s.rfind('/') + 1);
        if (!z_uncompress()) { why = "zlib (libz.so.1) is missing"; return false; }
        return true;
    }
    bool texture(int kind, int index, Tex &out) const {
        int e = entry(TEX_COUNT, 11, kind, index); if (e < 0) return false;
        size_t at = TEX_ENTRIES + (size_t)TEX_ENTRY * e;
        uint32_t off = tex.u32(at), size = tex.u32(at + 4), stored = tex.u32(at + 8);
        int w = tex.u16(at + 0x14), h = tex.u16(at + 0x16), format = tex.u8(at + 0x18), tile = tex.u8(at + 0x1a);
        if (!size || !w || !h || format > F_ASTC4X4) return false;
        std::vector<uint8_t> raw; if (!inflate_part(tex, off, stored, size, raw)) return false;
        int bw = block_size(format), bpb = bytes_per_block(format), wb = (w + bw - 1) / bw, hb = (h + bw - 1) / bw, widthBytes = wb * bpb;
        out.w = w; out.h = h; out.format = format; out.data.assign((size_t)widthBytes * hb, 0);
        if (tile == 0) {
            int bh = block_height_mip0(hb);
            if (raw.size() < tegra_size(widthBytes, hb, bh)) return false;
            for (int y = 0; y < hb; y++) for (int x = 0; x < widthBytes; x += 16) memcpy(&out.data[(size_t)y * widthBytes + x], &raw[tegra_offset(x, y, widthBytes, bh)], std::min(16, widthBytes - x));
        } else { if (raw.size() < out.data.size()) return false; memcpy(out.data.data(), raw.data(), out.data.size()); }
        return true;
    }
    bool shape_(int kind, int index, Shape &out) const {
        int e = entry(SHAPE_COUNT, 12, kind, index); if (e < 0) return false;
        size_t at = SHAPE_ENTRIES + (size_t)SHAPE_ENTRY * e;
        uint32_t off = shape.u32(at), size = shape.u32(at + 4), stored = shape.u32(at + 8);
        if (!size) return false;
        uint32_t ao[5], as[5]; for (int i = 0; i < 5; i++) { ao[i] = shape.u32(at + 0x10 + 4 * i); as[i] = shape.u32(at + 0x24 + 4 * i); }
        uint32_t io = shape.u32(at + 0x38), is = shape.u32(at + 0x3c);
        std::vector<uint8_t> d; if (!inflate_part(shape, off, stored, size, d)) return false;
        auto fits = [&](uint64_t o, uint64_t l) { return o + l <= d.size(); };
        uint32_t n = as[0] / 8;
        if (!fits(ao[0], (uint64_t)n * 8) || !fits(io, is) || (as[1] && !fits(ao[1], (uint64_t)n * 4)) || (as[2] && !fits(ao[2], (uint64_t)n * 4))) return false;
        auto rd16 = [&](size_t o) { uint16_t v; memcpy(&v, &d[o], 2); return v; };
        auto rd32 = [&](size_t o) { int32_t v; memcpy(&v, &d[o], 4); return v; };
        out.pos.assign(n * 3, 0); out.nor.assign(n * 3, 0); out.uv.clear(); if (as[2]) out.uv.assign(n * 2, 0);
        for (uint32_t v = 0; v < n; v++) {
            for (int c = 0; c < 3; c++) out.pos[3 * v + c] = half_f(rd16(ao[0] + 8 * v + 2 * c));
            if (as[1]) { int32_t p = rd32(ao[1] + 4 * v); out.nor[3 * v] = snorm10(p); out.nor[3 * v + 1] = snorm10(p >> 10); out.nor[3 * v + 2] = snorm10(p >> 20); }
            if (as[2]) { out.uv[2 * v] = half_f(rd16(ao[2] + 4 * v)); out.uv[2 * v + 1] = half_f(rd16(ao[2] + 4 * v + 2)); }
        }
        out.idx.resize(is / 2);
        for (size_t i = 0; i < out.idx.size(); i++) { out.idx[i] = rd16(io + 2 * i); if (out.idx[i] >= n) return false; }
        return true;
    }
    void faceline_transform(int i, float f[9]) const { i = std::clamp(i, 0, 11); for (int k = 0; k < 9; k++) f[k] = shape.f32(FACELINE_TRANSFORMS_AT + (size_t)FACELINE_TRANSFORM * i + 4 * k); }
};

// ====================================================================== pixels (MiiPixels: BC4, BC5, BC7 from bcdec) =========================================
int channels(int format) { switch (format) { case F_R8: case F_BC4: return 1; case F_RG8: case F_BC5: return 2; case F_RGBA8: case F_BC7: return 4; default: return 0; } }
uint64_t u64le(const uint8_t *b) { uint64_t v = 0; for (int i = 7; i >= 0; i--) v = v << 8 | b[i]; return v; }
void bc4(const uint8_t *in, uint8_t *out, int c, int stride) {
    uint64_t block = u64le(in); int a0 = block & 0xff, a1 = block >> 8 & 0xff, a[8]; a[0] = a0; a[1] = a1;
    if (a0 > a1) for (int i = 1; i < 7; i++) a[i + 1] = ((7 - i) * a0 + i * a1) / 7;
    else { for (int i = 1; i < 5; i++) a[i + 1] = ((5 - i) * a0 + i * a1) / 5; a[6] = 0; a[7] = 255; }
    uint64_t idx = block >> 16;
    for (int i = 0; i < 16; i++) { out[i * stride + c] = (uint8_t)a[idx & 7]; idx >>= 3; }
}
const int BITS_RGB[] = {4, 6, 5, 7, 5, 7, 7, 5}, BITS_A[] = {0, 0, 0, 0, 6, 8, 7, 5};
const int W2[] = {0, 21, 43, 64}, W3[] = {0, 9, 18, 27, 37, 46, 55, 64}, W4[] = {0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64};
const int HAS_PBITS = 0b11001011;
const char *P2 =
    "A01100110011001BA00100010001000BA11101110111011BA00100110011011BA00000010001001BA01101110111111BA00100110111111BA00000010011011B"
    "A00000000001001BA01101111111111BA00000010111111BA00000000001011BA00101111111111BA00000001111111BA00011111111111BA00000000000111B"
    "A00010001110111BA1B1000100000000A0000000B0001110A1B1001100010000A0B1000100000000A0001000B1001110A0000000B0001100A11100110011000B"
    "A0B1000100010000A0001000B0001100A1B0011001100110A0B1011001101100A0010111B1101000A0001111B1110000A1B1000110001110A0B1100110011100"
    "A10101010101010BA00011110000111BA10110B001011010A0110011B1001100A0B1110000111100A1010101B0101010A11010010110100BA10110101010010B"
    "A1B1001111001110A0010011B1001000A0B1001001001100A0B1101111011100A1B0100110010110A01111001100001BA11001101001100BA00001B001100000"
    "A10011B001000000A0B0011100100000A00000B001110010A0000100B1100100A11011001001001BA01101101100100BA1B0001110011100A0B1100111000110"
    "A11011001100100BA11000110011100BA11111101000000BA00110001110011BA00011110011001BA0B1001111110000A0B0001011101110A10001000111011B";
const char *P3 =
    "A01B00110221222CA00B0011C2112221A0002001C211221BA22C00220011011BA0000000B122112CA01B00110022002CA02C00221111111BA0110011C211221B"
    "A0000000B111222CA0001111B111222CA00011B12222222CA01200B20012001CA11201B20112011CA1220B220122012CA01B01121122122CA01B2001C2002220"
    "A00B00110112112CA11B0011C0012200A0001122B122112CA02C00220022111BA11B01110222022CA00B0001C2212221A00000B10122012CA0001100C2B02210"
    "A12C0B2200110000A0120012B122222CA11012C1B2210110A00001B012C11221A0221102B102002CA1100B102002222CA011012201C2001BA0002000C211222B"
    "A0000002B122122CA22C00220012001BA01B00120022022CA1200B2001C00120A00011B122C20000A1201201C0B20120A1202012BC010120A011220011C2001B"
    "A01111C22200001BA10B01012222222CA0000000C121212BA0221B220022112CA02C00110022001BA22012C10220122BA10122C22222010BA0002121C121212B"
    "A10B01010101222CA22C01110222011BA0021B120002111CA0002B122112211CA2220B110111022CA0021112B112000CA1100B100110222CA000000021B2211C"
    "A1100B102222222CA022001100B1002CA0221122B122002CA000000000002B1CA00C00010002000BA22212220222B22CA10B22222222222CA11B2011C2012220";
int partition_of(int n, int p, int i) {
    if (n == 1) return i == 0 ? 0x80 : 0;
    char ch = (n == 2 ? P2 : P3)[p * 16 + i];
    return ch >= 'A' ? 0x80 | (ch - 'A') : ch - '0';
}
struct Bits {
    uint64_t lo, hi;
    int read(int n) {
        if (n == 0) return 0;
        uint64_t mask = (1ull << n) - 1; int v = (int)(lo & mask);
        lo = lo >> n | (hi & mask) << (64 - n); hi >>= n; return v;
    }
};
int lerp(int a, int b, const int *w, int i) { return (a * (64 - w[i]) + b * w[i] + 32) >> 6; }
void bc7(const uint8_t *in, uint8_t *out) {
    Bits s{u64le(in), u64le(in + 8)};
    int mode = 0; while (mode < 8 && s.read(1) == 0) mode++;
    if (mode >= 8) { memset(out, 0, 64); return; }
    int partition = 0, subsets = 1, rotation = 0, isb = 0;
    if (mode == 0 || mode == 1 || mode == 2 || mode == 3 || mode == 7) { subsets = mode == 0 || mode == 2 ? 3 : 2; partition = s.read(mode == 0 ? 4 : 6); }
    int ends = subsets * 2;
    if (mode == 4 || mode == 5) { rotation = s.read(2); if (mode == 4) isb = s.read(1); }
    int e[6][4] = {};
    for (int c = 0; c < 3; c++) for (int j = 0; j < ends; j++) e[j][c] = s.read(BITS_RGB[mode]);
    if (BITS_A[mode] > 0) for (int j = 0; j < ends; j++) e[j][3] = s.read(BITS_A[mode]);
    if (mode == 0 || mode == 1 || mode == 3 || mode == 6 || mode == 7) {
        for (int j = 0; j < ends; j++) for (int c = 0; c < 4; c++) e[j][c] <<= 1;
        if (mode == 1) { int p0 = s.read(1), p1 = s.read(1); for (int c = 0; c < 3; c++) { e[0][c] |= p0; e[1][c] |= p0; e[2][c] |= p1; e[3][c] |= p1; } }
        else if (HAS_PBITS & (1 << mode)) for (int j = 0; j < ends; j++) { int p = s.read(1); for (int c = 0; c < 4; c++) e[j][c] |= p; }
    }
    int pb = (HAS_PBITS >> mode) & 1;
    for (int j = 0; j < ends; j++) {
        int bits = BITS_RGB[mode] + pb;
        for (int c = 0; c < 3; c++) { e[j][c] = e[j][c] << (8 - bits); e[j][c] = (e[j][c] | e[j][c] >> bits) & 0xff; }
        bits = BITS_A[mode] + pb;
        e[j][3] = e[j][3] << (8 - bits); e[j][3] = (e[j][3] | e[j][3] >> bits) & 0xff;
    }
    if (BITS_A[mode] == 0) for (int j = 0; j < ends; j++) e[j][3] = 0xff;
    int ib = mode == 0 || mode == 1 ? 3 : mode == 6 ? 4 : 2, ib2 = mode == 4 ? 3 : mode == 5 ? 2 : 0;
    const int *w = ib == 2 ? W2 : ib == 3 ? W3 : W4, *w2 = ib2 == 2 ? W2 : W3;
    int idx[16];
    for (int i = 0; i < 16; i++) { int set = partition_of(subsets, partition, i); idx[i] = s.read((set & 0x80) ? ib - 1 : ib); }
    for (int i = 0; i < 16; i++) {
        int set = partition_of(subsets, partition, i) & 3, k = idx[i];
        int *a0 = e[set * 2], *a1 = e[set * 2 + 1], r, g, b, a;
        if (ib2 == 0) { r = lerp(a0[0], a1[0], w, k); g = lerp(a0[1], a1[1], w, k); b = lerp(a0[2], a1[2], w, k); a = lerp(a0[3], a1[3], w, k); }
        else {
            int k2 = s.read(i != 0 ? ib2 : ib2 - 1);
            if (isb == 0) { r = lerp(a0[0], a1[0], w, k); g = lerp(a0[1], a1[1], w, k); b = lerp(a0[2], a1[2], w, k); a = lerp(a0[3], a1[3], w2, k2); }
            else { r = lerp(a0[0], a1[0], w2, k2); g = lerp(a0[1], a1[1], w2, k2); b = lerp(a0[2], a1[2], w2, k2); a = lerp(a0[3], a1[3], w, k); }
        }
        int t;
        if (rotation == 1) { t = a; a = r; r = t; } else if (rotation == 2) { t = a; a = g; g = t; } else if (rotation == 3) { t = a; a = b; b = t; }
        out[i * 4] = (uint8_t)r; out[i * 4 + 1] = (uint8_t)g; out[i * 4 + 2] = (uint8_t)b; out[i * 4 + 3] = (uint8_t)a;
    }
}
std::vector<uint8_t> decode(const Tex &t) {
    int ch = channels(t.format);
    if (ch == 0) return {};
    if (t.format <= F_RGBA8) return t.data;
    int w = t.w, h = t.h, bw = (w + 3) / 4, bh = (h + 3) / 4, bpb = bytes_per_block(t.format);
    std::vector<uint8_t> out((size_t)w * h * ch); uint8_t px[64];
    for (int by = 0; by < bh; by++) for (int bx = 0; bx < bw; bx++) {
        size_t at = ((size_t)by * bw + bx) * bpb; if (at + bpb > t.data.size()) continue;
        if (t.format == F_BC4) bc4(&t.data[at], px, 0, 1);
        else if (t.format == F_BC5) { bc4(&t.data[at], px, 0, 2); bc4(&t.data[at + 8], px, 1, 2); }
        else bc7(&t.data[at], px);
        for (int y = 0; y < 4 && by * 4 + y < h; y++) for (int x = 0; x < 4 && bx * 4 + x < w; x++) memcpy(&out[(((size_t)by * 4 + y) * w + bx * 4 + x) * ch], &px[(y * 4 + x) * ch], ch);
    }
    return out;
}

// ====================================================================== the look (MiiLook) =====================================================================
const uint32_t COMMON_COLOR[100] = {
    0x2D2828, 0x402010, 0x5C180A, 0x7C3A14, 0x787880, 0x4E3E10, 0x885818, 0xD0A04A, 0x000000, 0x6C7070, 0x663C2C, 0x605E30, 0x4654A8, 0x387058, 0x603810, 0xA81008,
    0x203068, 0xA86000, 0x787068, 0xD85208, 0xF00C08, 0xF54848, 0xF09A74, 0x8C5040, 0x842626, 0xFF7366, 0xFFA6A6, 0xFFC0BA, 0x732E3B, 0x991F3D, 0x8A173E, 0xB53E42,
    0xC71E56, 0xB05381, 0xC7546E, 0xFA7597, 0xFCACC9, 0xFFC9D8, 0x311C40, 0x37283D, 0x4C184D, 0x6F42B3, 0x855CB8, 0xC083CC, 0xA893C9, 0xC5ACE6, 0xEEBEFA, 0xD2C5ED,
    0x191F40, 0x123F66, 0x2A82D4, 0x57B4F2, 0x7AC5DE, 0x89A6FA, 0x84BDFA, 0xA1E3FF, 0x0B2E36, 0x013D3B, 0x0D4F59, 0x236663, 0x307E8C, 0x4FAEB0, 0x7AC49E, 0x7FD4C0,
    0x87E5B6, 0x0A4A35, 0x437A00, 0x027562, 0x369970, 0x4BAD1A, 0x92BF0A, 0x63C788, 0x9EE042, 0x96DE7E, 0xBBF2AA, 0x99932B, 0xA69563, 0xCCC039, 0xCCB987, 0xD9CC82,
    0xD5D96F, 0xD5E683, 0xD8FA9D, 0x7D4500, 0xE6BB7A, 0xFEE24A, 0xFADE82, 0xF7EA9C, 0xFAF89B, 0xA64D1E, 0xFF960D, 0xD19B69, 0xFFB266, 0xFFC28C, 0xE5CFB1, 0x414141,
    0x9B9B9B, 0xBEBEBE, 0xDCD7CD, 0xFFFFFF};
const uint32_t UPPER_LIP_COLOR[100] = {
    0x171414, 0x201008, 0x2E0C05, 0x4A230C, 0x54545A, 0x271F08, 0x52350E, 0xB18028, 0x000000, 0x4C4E4E, 0x331E16, 0x3A381D, 0x2A3265, 0x274E3E, 0x301C08, 0x650A05,
    0x101834, 0x764300, 0x544E49, 0x823018, 0x780C0C, 0x882028, 0xDC7850, 0x461E0A, 0x4F1717, 0x99453D, 0xE68585, 0xE6A19B, 0x451C23, 0x5C1325, 0x530E25, 0x6D2528,
    0x771234, 0x6A324D, 0x773242, 0xAF526A, 0xE38CAC, 0xE6ABBB, 0x190E20, 0x1C141F, 0x260C27, 0x43286B, 0x50376E, 0x865C8F, 0x76678D, 0xAB90CF, 0xD4A0E1, 0xB8AAD5,
    0x0D1020, 0x092033, 0x1D5B94, 0x3297DA, 0x5CADC8, 0x6786E1, 0x629FE1, 0x80C7E6, 0x06171B, 0x011F1E, 0x07282D, 0x184745, 0x225862, 0x308B8D, 0x60B087, 0x63BFA9,
    0x69CE9B, 0x05251B, 0x284900, 0x01463B, 0x266B4E, 0x2C8A00, 0x6E9900, 0x47B36F, 0x82CA1F, 0x7AC860, 0x9EDA8C, 0x6B671E, 0x746845, 0xA39816, 0xB8A36D, 0xC3B565,
    0xBFC351, 0xBDCF64, 0xBCE17D, 0x4B2900, 0xCFA15A, 0xE5C622, 0xE1C35F, 0xDED07C, 0xE1DF7A, 0x642E12, 0xCC780A, 0xBC824C, 0xE69240, 0xE6A469, 0xCEB696, 0x212121,
    0x7C7C7C, 0xABABAB, 0xC6C1B6, 0xD9D9D9};
const uint32_t FACELINE_COLOR[10] = {0xFFD3AD, 0xFFB66B, 0xDE7942, 0xFFAA8C, 0xAD5129, 0x632C18, 0xFFBEA5, 0xFFC58F, 0x8C3C23, 0x3C2D23};
const uint32_t FAVORITE_COLOR[12] = {0xD21E14, 0xFF6E19, 0xFFD820, 0x78D220, 0x007830, 0x0A48B4, 0x3CAADE, 0xF55A7D, 0x7328AD, 0x483818, 0xE0E0E0, 0x181814};
uint32_t common(int i) { return COMMON_COLOR[std::clamp(i, 0, 99)]; }
uint32_t upper_lip(int i) { return UPPER_LIP_COLOR[std::clamp(i, 0, 99)]; }
uint32_t skin_c(int i) { return FACELINE_COLOR[std::clamp(i, 0, 9)]; }
uint32_t favorite(int i) { return FAVORITE_COLOR[std::clamp(i, 0, 11)]; }
const uint32_t WHITE = 0xFFFFFF, BLACK = 0x000000;
enum { M_COLOR = 0, M_DIRECT, M_LAYERED, M_ALPHA, M_LUM_ALPHA, M_LUM };
struct Tint { int mode; uint32_t r, g, b; };
const float TEX_SCALE_X = 0.88961464f, TEX_SCALE_Y = 0.9276675f, MAGIC_Y = 1.1600001f;
float scale2dim(float s) { return 1.f + 0.4f * s; }
float rotate2deg(int r) { return (360.f / 32.f) * (r % 32); }
float unit(float x) { return x / 64.f; }
const float EYE_Y = 18.451525f, EYE_W = 342 / 64.f, EYE_H = 288 / 64.f, BROW_Y = 16.549807f, BROW_W = 324 / 64.f, BROW_H = 288 / 64.f;
const float MOUTH_Y = 29.25885f, MOUTH_W = 396 / 64.f, MOUTH_H = 288 / 64.f, MUSTACHE_Y = 31.763554f, MUSTACHE_W = 288 / 64.f, MUSTACHE_H = 576 / 64.f;
const float MOLE_X = 17.766165f, MOLE_Y = 17.95986f;
const int8_t EYE_ROT[] = {3, 4, 4, 4, 3, 4, 4, 4, 3, 4, 4, 4, 4, 3, 3, 4, 4, 4, 3, 3, 4, 3, 4, 3, 3, 4, 3, 4, 4, 3,
                          4, 4, 4, 3, 3, 3, 4, 4, 3, 3, 3, 4, 4, 3, 3, 3, 3, 3, 3, 3, 3, 3, 4, 4, 4, 4, 3, 4, 4, 3,
                          4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4, 4};
const int8_t BROW_ROT[] = {26, 26, 27, 25, 26, 25, 26, 25, 28, 25, 26, 24, 27, 27, 26, 26, 25, 25, 26, 26, 27, 26, 25, 27};
enum { O_CENTER = 0, O_LEFT, O_RIGHT };
struct Place { float x, y, w, h, deg; int origin; };
struct Mask { Place eyeL, eyeR, browL, browR, mouth, mustacheL, mustacheR, mole; };
Mask make_mask(const Mii &m, float px) {
    float base = unit(px); Mask k;
    float es = scale2dim(m.get("eye_scale")), ea = 0.12f * m.get("eye_aspect") + 0.64f;
    float ex = TEX_SCALE_X * m.get("eye_x"), ey = EYE_Y + MAGIC_Y * TEX_SCALE_Y * m.get("eye_y");
    float edeg = rotate2deg(m.get("eye_rotate") + 32 - EYE_ROT[std::clamp(m.get("eye_type"), 0, (int)sizeof EYE_ROT - 1)]);
    k.eyeL = {base * (32 + ex), base * ey, base * EYE_W * es, base * EYE_H * es * ea, 360 - edeg, O_LEFT};
    k.eyeR = {base * (32 - ex), base * ey, base * EYE_W * es, base * EYE_H * es * ea, edeg, O_RIGHT};
    float bs = scale2dim(m.get("eyebrow_scale")), ba = 0.12f * m.get("eyebrow_aspect") + 0.64f;
    float bx = TEX_SCALE_X * m.get("eyebrow_x"), by = BROW_Y + MAGIC_Y * TEX_SCALE_Y * m.get("eyebrow_y");
    float bdeg = rotate2deg(m.get("eyebrow_rotate") + BROW_ROT[std::clamp(m.get("eyebrow_type"), 0, (int)sizeof BROW_ROT - 1)]);
    k.browL = {base * (32 + bx), base * by, base * BROW_W * bs, base * BROW_H * bs * ba, 360 - bdeg, O_LEFT};
    k.browR = {base * (32 - bx), base * by, base * BROW_W * bs, base * BROW_H * bs * ba, bdeg, O_RIGHT};
    float ms = scale2dim(m.get("mouth_scale")), ma = 0.12f * m.get("mouth_aspect") + 0.64f, my = MOUTH_Y + MAGIC_Y * TEX_SCALE_Y * m.get("mouth_y");
    k.mouth = {base * 32, base * my, base * MOUTH_W * ms, base * MOUTH_H * ms * ma, 0, O_CENTER};
    float us = scale2dim(m.get("mustache_scale")), uy = MUSTACHE_Y + MAGIC_Y * TEX_SCALE_Y * m.get("mustache_y");
    k.mustacheL = {base * 32, base * uy, base * MUSTACHE_W * us, base * MUSTACHE_H * us, 0, O_LEFT};
    k.mustacheR = {base * 32, base * uy, base * MUSTACHE_W * us, base * MUSTACHE_H * us, 0, O_RIGHT};
    float os = scale2dim(m.get("mole_scale")), ox = MOLE_X + 2 * TEX_SCALE_X * m.get("mole_x"), oy = MOLE_Y + MAGIC_Y * TEX_SCALE_Y * m.get("mole_y");
    k.mole = {base * ox, base * oy, base * os, base * os, 0, O_CENTER};
    return k;
}

// ====================================================================== EGL and OpenGL ES 3, opened at run time ===============================================
typedef void *EGLDisplay; typedef void *EGLConfig; typedef void *EGLContext; typedef void *EGLSurface; typedef int EGLint; typedef unsigned EGLBoolean;
typedef unsigned GLenum; typedef unsigned GLuint; typedef int GLint; typedef int GLsizei; typedef float GLfloat; typedef unsigned char GLboolean; typedef ptrdiff_t GLsizeiptr; typedef char GLchar; typedef unsigned GLbitfield;
#define EGLF(X) X(eglGetProcAddress, void *(*)(const char *)) X(eglGetDisplay, EGLDisplay (*)(void *)) X(eglInitialize, EGLBoolean (*)(EGLDisplay, EGLint *, EGLint *)) \
    X(eglChooseConfig, EGLBoolean (*)(EGLDisplay, const EGLint *, EGLConfig *, EGLint, EGLint *)) X(eglCreateContext, EGLContext (*)(EGLDisplay, EGLConfig, EGLContext, const EGLint *)) \
    X(eglCreatePbufferSurface, EGLSurface (*)(EGLDisplay, EGLConfig, const EGLint *)) X(eglMakeCurrent, EGLBoolean (*)(EGLDisplay, EGLSurface, EGLSurface, EGLContext)) \
    X(eglGetError, EGLint (*)()) X(eglBindAPI, EGLBoolean (*)(unsigned)) X(eglQueryString, const char *(*)(EGLDisplay, EGLint))
#define GLF(X) X(glGenTextures, void (*)(GLsizei, GLuint *)) X(glBindTexture, void (*)(GLenum, GLuint)) X(glTexImage2D, void (*)(GLenum, GLint, GLint, GLsizei, GLsizei, GLint, GLenum, GLenum, const void *)) \
    X(glCompressedTexImage2D, void (*)(GLenum, GLint, GLenum, GLsizei, GLsizei, GLint, GLsizei, const void *)) X(glTexParameteri, void (*)(GLenum, GLenum, GLint)) \
    X(glPixelStorei, void (*)(GLenum, GLint)) X(glDeleteTextures, void (*)(GLsizei, const GLuint *)) X(glGenBuffers, void (*)(GLsizei, GLuint *)) X(glBindBuffer, void (*)(GLenum, GLuint)) \
    X(glBufferData, void (*)(GLenum, GLsizeiptr, const void *, GLenum)) X(glDeleteBuffers, void (*)(GLsizei, const GLuint *)) X(glCreateShader, GLuint (*)(GLenum)) \
    X(glShaderSource, void (*)(GLuint, GLsizei, const GLchar *const *, const GLint *)) X(glCompileShader, void (*)(GLuint)) X(glGetShaderiv, void (*)(GLuint, GLenum, GLint *)) \
    X(glGetShaderInfoLog, void (*)(GLuint, GLsizei, GLsizei *, GLchar *)) X(glCreateProgram, GLuint (*)()) X(glAttachShader, void (*)(GLuint, GLuint)) X(glLinkProgram, void (*)(GLuint)) \
    X(glGetProgramiv, void (*)(GLuint, GLenum, GLint *)) X(glGetProgramInfoLog, void (*)(GLuint, GLsizei, GLsizei *, GLchar *)) X(glUseProgram, void (*)(GLuint)) \
    X(glGetUniformLocation, GLint (*)(GLuint, const GLchar *)) X(glUniformMatrix4fv, void (*)(GLint, GLsizei, GLboolean, const GLfloat *)) \
    X(glUniformMatrix3fv, void (*)(GLint, GLsizei, GLboolean, const GLfloat *)) X(glUniform1i, void (*)(GLint, GLint)) X(glUniform1f, void (*)(GLint, GLfloat)) \
    X(glUniform3f, void (*)(GLint, GLfloat, GLfloat, GLfloat)) X(glUniform4f, void (*)(GLint, GLfloat, GLfloat, GLfloat, GLfloat)) X(glActiveTexture, void (*)(GLenum)) \
    X(glDrawArrays, void (*)(GLenum, GLint, GLsizei)) X(glDrawElements, void (*)(GLenum, GLsizei, GLenum, const void *)) X(glEnableVertexAttribArray, void (*)(GLuint)) \
    X(glDisableVertexAttribArray, void (*)(GLuint)) X(glVertexAttribPointer, void (*)(GLuint, GLint, GLenum, GLboolean, GLsizei, const void *)) \
    X(glGenFramebuffers, void (*)(GLsizei, GLuint *)) X(glBindFramebuffer, void (*)(GLenum, GLuint)) X(glFramebufferTexture2D, void (*)(GLenum, GLenum, GLenum, GLuint, GLint)) \
    X(glDeleteFramebuffers, void (*)(GLsizei, const GLuint *)) X(glGenRenderbuffers, void (*)(GLsizei, GLuint *)) X(glBindRenderbuffer, void (*)(GLenum, GLuint)) \
    X(glRenderbufferStorageMultisample, void (*)(GLenum, GLsizei, GLenum, GLsizei, GLsizei)) X(glFramebufferRenderbuffer, void (*)(GLenum, GLenum, GLenum, GLuint)) \
    X(glDeleteRenderbuffers, void (*)(GLsizei, const GLuint *)) X(glViewport, void (*)(GLint, GLint, GLsizei, GLsizei)) X(glClearColor, void (*)(GLfloat, GLfloat, GLfloat, GLfloat)) \
    X(glClear, void (*)(GLbitfield)) X(glEnable, void (*)(GLenum)) X(glDisable, void (*)(GLenum)) X(glBlendFunc, void (*)(GLenum, GLenum)) X(glDepthFunc, void (*)(GLenum)) \
    X(glDepthMask, void (*)(GLboolean)) X(glPolygonOffset, void (*)(GLfloat, GLfloat)) X(glBlitFramebuffer, void (*)(GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLint, GLbitfield, GLenum)) \
    X(glReadPixels, void (*)(GLint, GLint, GLsizei, GLsizei, GLenum, GLenum, void *)) X(glFinish, void (*)()) X(glGetError, GLenum (*)()) \
    X(glCheckFramebufferStatus, GLenum (*)(GLenum)) X(glGetString, const unsigned char *(*)(GLenum))
#define DECL(n, t) using n##_t = t; n##_t n = nullptr;
struct Api { EGLF(DECL) GLF(DECL) };
#undef DECL
Api G;
enum : GLenum {
    GL_TEXTURE_2D = 0x0DE1, GL_TEXTURE_MIN_FILTER = 0x2801, GL_TEXTURE_MAG_FILTER = 0x2800, GL_TEXTURE_WRAP_S = 0x2802, GL_TEXTURE_WRAP_T = 0x2803, GL_LINEAR = 0x2601,
    GL_NEAREST = 0x2600, GL_CLAMP_TO_EDGE = 0x812F, GL_MIRRORED_REPEAT = 0x8370, GL_UNPACK_ALIGNMENT = 0x0CF5, GL_PACK_ALIGNMENT = 0x0D05, GL_R8 = 0x8229, GL_RG8 = 0x822B,
    GL_RGBA8 = 0x8058, GL_RED = 0x1903, GL_RG = 0x8227, GL_RGBA = 0x1908, GL_UNSIGNED_BYTE = 0x1401, GL_UNSIGNED_SHORT = 0x1403, GL_FLOAT = 0x1406,
    GL_ARRAY_BUFFER = 0x8892, GL_ELEMENT_ARRAY_BUFFER = 0x8893, GL_STATIC_DRAW = 0x88E4, GL_VERTEX_SHADER = 0x8B31, GL_FRAGMENT_SHADER = 0x8B30, GL_COMPILE_STATUS = 0x8B81,
    GL_LINK_STATUS = 0x8B82, GL_TEXTURE0 = 0x84C0, GL_TRIANGLES = 0x0004, GL_TRIANGLE_FAN = 0x0006, GL_FRAMEBUFFER = 0x8D40, GL_READ_FRAMEBUFFER = 0x8CA8,
    GL_DRAW_FRAMEBUFFER = 0x8CA9, GL_RENDERBUFFER = 0x8D41, GL_COLOR_ATTACHMENT0 = 0x8CE0, GL_DEPTH_ATTACHMENT = 0x8D00, GL_DEPTH_COMPONENT24 = 0x81A6,
    GL_COLOR_BUFFER_BIT = 0x4000, GL_DEPTH_BUFFER_BIT = 0x0100, GL_DEPTH_TEST = 0x0B71, GL_BLEND = 0x0BE2, GL_CULL_FACE = 0x0B44, GL_ONE = 1, GL_ONE_MINUS_SRC_ALPHA = 0x0303,
    GL_LEQUAL = 0x0203, GL_POLYGON_OFFSET_FILL = 0x8037, GL_COMPRESSED_RGBA_ASTC_4x4 = 0x93B0, GL_FRAMEBUFFER_COMPLETE = 0x8CD5, GL_RENDERER = 0x1F01,
};

// ---- matrices, column-major, as android.opengl.Matrix makes them ----
struct M4 { float m[16]; };
M4 ident() { M4 r{}; r.m[0] = r.m[5] = r.m[10] = r.m[15] = 1; return r; }
M4 mul(const M4 &a, const M4 &b) { M4 r{}; for (int c = 0; c < 4; c++) for (int rr = 0; rr < 4; rr++) { float s = 0; for (int k = 0; k < 4; k++) s += a.m[k * 4 + rr] * b.m[c * 4 + k]; r.m[c * 4 + rr] = s; } return r; }
M4 ortho(float l, float r, float b, float t, float n, float f) {
    M4 o{}; o.m[0] = 2 / (r - l); o.m[5] = 2 / (t - b); o.m[10] = -2 / (f - n); o.m[12] = -(r + l) / (r - l); o.m[13] = -(t + b) / (t - b); o.m[14] = -(f + n) / (f - n); o.m[15] = 1; return o;
}
M4 translate(const M4 &m, float x, float y, float z) { M4 t = ident(); t.m[12] = x; t.m[13] = y; t.m[14] = z; return mul(m, t); }
M4 scale(const M4 &m, float x, float y, float z) { M4 t = ident(); t.m[0] = x; t.m[5] = y; t.m[10] = z; return mul(m, t); }
M4 rotate(const M4 &m, float deg, float x, float y, float z) {
    float a = deg * (float)M_PI / 180, c = cosf(a), s = sinf(a), l = sqrtf(x * x + y * y + z * z); x /= l; y /= l; z /= l;
    M4 r = ident();
    r.m[0] = x * x * (1 - c) + c; r.m[1] = y * x * (1 - c) + z * s; r.m[2] = x * z * (1 - c) - y * s;
    r.m[4] = x * y * (1 - c) - z * s; r.m[5] = y * y * (1 - c) + c; r.m[6] = y * z * (1 - c) + x * s;
    r.m[8] = x * z * (1 - c) + y * s; r.m[9] = y * z * (1 - c) - x * s; r.m[10] = z * z * (1 - c) + c;
    return mul(m, r);
}
M4 perspective(float fovy, float aspect, float n, float f) {
    float t = 1.f / tanf(fovy * (float)M_PI / 360.f); M4 p{};
    p.m[0] = t / aspect; p.m[5] = t; p.m[10] = (f + n) / (n - f); p.m[11] = -1; p.m[14] = 2 * f * n / (n - f); return p;
}
M4 look_at(float ex, float ey, float ez, float cx, float cy, float cz, float ux, float uy, float uz) {
    float fx = cx - ex, fy = cy - ey, fz = cz - ez, rlf = 1 / sqrtf(fx * fx + fy * fy + fz * fz); fx *= rlf; fy *= rlf; fz *= rlf;
    float sx = fy * uz - fz * uy, sy = fz * ux - fx * uz, sz = fx * uy - fy * ux, rls = 1 / sqrtf(sx * sx + sy * sy + sz * sz); sx *= rls; sy *= rls; sz *= rls;
    float vx = sy * fz - sz * fy, vy = sz * fx - sx * fz, vz = sx * fy - sy * fx;
    M4 m{}; m.m[0] = sx; m.m[1] = vx; m.m[2] = -fx; m.m[4] = sy; m.m[5] = vy; m.m[6] = -fy; m.m[8] = sz; m.m[9] = vz; m.m[10] = -fz; m.m[15] = 1;
    return translate(m, -ex, -ey, -ez);
}

const char *VS_2D = "#version 300 es\nuniform mat4 uM; layout(location=0) in vec2 aPos; layout(location=1) in vec2 aUv; out vec2 vUv;\n"
                    "void main() { vUv = aUv; gl_Position = uM * vec4(aPos, 0.0, 1.0); }\n";
const char *FS_2D = "#version 300 es\nprecision mediump float;\nuniform sampler2D uTex; uniform int uMode; uniform vec4 uR, uG, uB; in vec2 vUv; out vec4 o;\n"
                    "void main() {\n  vec4 t = texture(uTex, vUv); vec4 c;\n  if (uMode == 0) c = uR;\n  else if (uMode == 1) c = t;\n"
                    "  else if (uMode == 2) c = vec4(t.r * uR.rgb + t.g * uG.rgb + t.b * uB.rgb, t.a * uR.a);\n  else if (uMode == 3) c = vec4(uR.rgb, t.r);\n"
                    "  else if (uMode == 4) c = vec4(t.r * uR.rgb, t.g * uR.a);\n  else c = vec4(t.r * uR.rgb, 1.0);\n  o = vec4(c.rgb * c.a, c.a);\n}\n";
const char *VS_3D = "#version 300 es\nuniform mat4 uVP; uniform mat3 uRot; uniform vec3 uScale, uOffset, uPivot;\n"
                    "layout(location=0) in vec3 aPos; layout(location=1) in vec3 aNor; layout(location=2) in vec2 aUv; out vec3 vN; out vec2 vUv;\n"
                    "void main() {\n  vec3 p = aPos * uScale + uOffset;\n  vN = uRot * normalize(aNor / uScale);\n  vUv = aUv;\n"
                    "  gl_Position = uVP * vec4(uRot * (p - uPivot) + uPivot, 1.0);\n}\n";
const char *FS_3D = "#version 300 es\nprecision mediump float;\nuniform vec4 uColor; uniform sampler2D uTex; uniform int uUseTex; uniform float uShine; in vec3 vN; in vec2 vUv; out vec4 o;\n"
                    "void main() {\n  vec3 rgb = uColor.rgb * uColor.a; float a = uColor.a;\n"
                    "  if (uUseTex == 1) { vec4 t = texture(uTex, vUv); rgb = rgb * (1.0 - t.a) + t.rgb; a = a + t.a * (1.0 - a); }\n"
                    "  if (a < 0.004) discard;\n  vec3 n = normalize(vN); vec3 l = normalize(vec3(-0.35, 0.5, 0.8));\n  float d = max(dot(n, l), 0.0);\n"
                    "  float rim = pow(1.0 - clamp(n.z, 0.0, 1.0), 2.5);\n  float s = pow(max(dot(n, normalize(l + vec3(0.0, 0.0, 1.0))), 0.0), 28.0) * uShine;\n"
                    "  o = vec4(rgb * (0.62 + 0.45 * d) + rgb * rim * 0.16 + vec3(s) * a, a);\n}\n";

struct Mesh { GLuint vbo = 0, ibo = 0; int count = 0; float mn[3] = {1e30f, 1e30f, 1e30f}, mx[3] = {-1e30f, -1e30f, -1e30f}; };
struct Piece { Mesh *mesh = nullptr; float sc[3] = {1, 1, 1}, off[3] = {0, 0, 0}; uint32_t color = 0; GLuint tex = 0; bool decal = false; float shine = 0; };
struct Head {
    std::vector<Piece> pieces; std::vector<GLuint> own; Mesh body[2]; bool hasBody = false; uint32_t bodyColor = 0, skin = 0;
    float mn[3] = {1e30f, 1e30f, 1e30f}, mx[3] = {-1e30f, -1e30f, -1e30f};
};
const uint32_t OPAQUE = 0xff000000u;

class Renderer {
public:
    std::string why;   // why there are no pictures ("" while fine)
    bool start() {
        if (started) return ok;
        started = true;
        if (!parts.open(why)) return false;
        void *e = dlopen("libEGL.so.1", RTLD_NOW | RTLD_LOCAL); if (!e) e = dlopen("libEGL.so", RTLD_NOW | RTLD_LOCAL);
        void *g = dlopen("libGLESv2.so.2", RTLD_NOW | RTLD_LOCAL); if (!g) g = dlopen("libGLESv2.so", RTLD_NOW | RTLD_LOCAL);
        if (!e || !g) { why = "OpenGL ES (libEGL, libGLESv2) is missing"; return false; }
#define LOADE(n, t) G.n = (Api::n##_t)dlsym(e, #n);
        EGLF(LOADE)
#undef LOADE
#define LOADG(n, t) G.n = (Api::n##_t)dlsym(g, #n); if (!G.n && G.eglGetProcAddress) G.n = (Api::n##_t)G.eglGetProcAddress(#n); if (!G.n) { why = std::string("OpenGL ES lacks ") + #n; return false; }
        GLF(LOADG)
#undef LOADG
        // no window: Mesa's surfaceless platform, else the default display; the context draws into framebuffers of its own
        typedef EGLDisplay (*gpd_t)(unsigned, void *, const EGLint *);
        gpd_t gpd = G.eglGetProcAddress ? (gpd_t)G.eglGetProcAddress("eglGetPlatformDisplayEXT") : nullptr;
        if (gpd) dpy = gpd(0x31DD /* EGL_PLATFORM_SURFACELESS_MESA */, nullptr, nullptr);
        EGLint maj, min;
        if (!dpy || !G.eglInitialize(dpy, &maj, &min)) { dpy = G.eglGetDisplay(nullptr); if (!dpy || !G.eglInitialize(dpy, &maj, &min)) { why = "no EGL display"; return false; } }
        G.eglBindAPI(0x30A0 /* EGL_OPENGL_ES_API */);
        const EGLint attr[] = {0x3040 /* RENDERABLE_TYPE */, 0x40 /* ES3 */, 0x3033 /* SURFACE_TYPE: any (the default asks for a window) */, 0, 0x3024, 8, 0x3023, 8, 0x3022, 8, 0x3038};
        EGLConfig cfg = nullptr; EGLint n = 0;
        if (!G.eglChooseConfig(dpy, attr, &cfg, 1, &n) || n < 1) { why = "no OpenGL ES 3 config"; return false; }
        const EGLint ca[] = {0x3098 /* CONTEXT_CLIENT_VERSION */, 3, 0x3038};
        ctx = G.eglCreateContext(dpy, cfg, nullptr, ca);
        if (!ctx) { why = "no OpenGL ES 3 context"; return false; }
        if (!G.eglMakeCurrent(dpy, nullptr, nullptr, ctx)) {   // without EGL_KHR_surfaceless_context: a 1x1 pbuffer
            const EGLint pa[] = {0x3057, 1, 0x3056, 1, 0x3038};
            const EGLint attr2[] = {0x3040, 0x40, 0x3033 /* SURFACE_TYPE */, 0x1 /* PBUFFER */, 0x3024, 8, 0x3023, 8, 0x3022, 8, 0x3021, 8, 0x3038};
            if (G.eglChooseConfig(dpy, attr2, &cfg, 1, &n) && n >= 1) { ctx = G.eglCreateContext(dpy, cfg, nullptr, ca); pbuf = G.eglCreatePbufferSurface(dpy, cfg, pa); }
            if (!ctx || !pbuf || !G.eglMakeCurrent(dpy, pbuf, pbuf, ctx)) { why = "the OpenGL ES context could not be made current"; return false; }
        }
        prog2d = program(VS_2D, FS_2D); prog3d = program(VS_3D, FS_3D);
        if (!prog2d || !prog3d) { why = "the Mii shaders did not build"; return false; }
        G.glGenBuffers(1, &quad); G.glBindBuffer(GL_ARRAY_BUFFER, quad);
        const float q[] = {0, -0.5f, 0, 0, 1, -0.5f, 1, 0, 1, 0.5f, 1, 1, 0, 0.5f, 0, 1};
        G.glBufferData(GL_ARRAY_BUFFER, sizeof q, q, GL_STATIC_DRAW);
        const unsigned char *rn = G.glGetString(GL_RENDERER);
        fprintf(stderr, "[launcher] Mii pictures: %s, %s, on %s\n", parts.texName.c_str(), parts.shapeName.c_str(), rn ? (const char *)rn : "?");
        ok = true; return true;
    }
    // m's picture, px square, premultiplied RGBA rows top to bottom
    bool picture(const Mii &m, int px, float yaw, float zoom, std::vector<uint8_t> &out) {
        if (!start()) return false;
        Head h; build(h, m);
        bool r = offscreen(h, px, yaw, 0, zoom, out);
        release(h);
        return r;
    }
private:
    bool started = false, ok = false;
    Parts parts;
    EGLDisplay dpy = nullptr; EGLContext ctx = nullptr; EGLSurface pbuf = nullptr;
    GLuint prog2d = 0, prog3d = 0, quad = 0;
    std::map<int, std::pair<GLuint, int>> textures;   // part -> {texture, channels}; texture 0: none
    std::map<long, std::unique_ptr<Mesh>> meshes;      // part -> mesh; null: none

    static GLuint shader(GLenum kind, const char *src) {
        GLuint s = G.glCreateShader(kind); G.glShaderSource(s, 1, &src, nullptr); G.glCompileShader(s);
        GLint okk = 0; G.glGetShaderiv(s, GL_COMPILE_STATUS, &okk);
        if (!okk) { char log[1024] = ""; G.glGetShaderInfoLog(s, sizeof log, nullptr, log); fprintf(stderr, "[launcher] Mii shader: %s\n", log); return 0; }
        return s;
    }
    static GLuint program(const char *vs, const char *fs) {
        GLuint v = shader(GL_VERTEX_SHADER, vs), f = shader(GL_FRAGMENT_SHADER, fs); if (!v || !f) return 0;
        GLuint p = G.glCreateProgram(); G.glAttachShader(p, v); G.glAttachShader(p, f); G.glLinkProgram(p);
        GLint okk = 0; G.glGetProgramiv(p, GL_LINK_STATUS, &okk);
        if (!okk) { char log[1024] = ""; G.glGetProgramInfoLog(p, sizeof log, nullptr, log); fprintf(stderr, "[launcher] Mii shader link: %s\n", log); return 0; }
        return p;
    }
    static void sampler(GLint wrap) {
        G.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR); G.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
        G.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap); G.glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap);
    }
    GLuint part_texture(int kind, int index) {
        int key = kind * 1000 + index;
        auto it = textures.find(key); if (it != textures.end()) return it->second.first;
        Tex t; GLuint id = 0;
        if (parts.texture(kind, index, t)) {
            G.glGenTextures(1, &id); G.glBindTexture(GL_TEXTURE_2D, id); G.glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
            int ch = channels(t.format);
            if (ch == 0) G.glCompressedTexImage2D(GL_TEXTURE_2D, 0, GL_COMPRESSED_RGBA_ASTC_4x4, t.w, t.h, 0, (GLsizei)t.data.size(), t.data.data());
            else { auto px = decode(t); GLenum in = ch == 1 ? GL_R8 : ch == 2 ? GL_RG8 : GL_RGBA8, fmt = ch == 1 ? GL_RED : ch == 2 ? GL_RG : GL_RGBA;
                   G.glTexImage2D(GL_TEXTURE_2D, 0, in, t.w, t.h, 0, fmt, GL_UNSIGNED_BYTE, px.data()); }
            sampler(GL_CLAMP_TO_EDGE);
        }
        textures[key] = {id, 0};
        return id;
    }
    static void make_mesh(Mesh &m, const std::vector<float> &pos, const std::vector<float> &nor, const std::vector<float> &uv, const std::vector<uint16_t> &idx) {
        size_t n = pos.size() / 3; std::vector<float> v(n * 8, 0.f);
        for (size_t i = 0; i < n; i++) {
            for (int c = 0; c < 3; c++) { v[8 * i + c] = pos[3 * i + c]; v[8 * i + 3 + c] = nor[3 * i + c]; m.mn[c] = std::min(m.mn[c], pos[3 * i + c]); m.mx[c] = std::max(m.mx[c], pos[3 * i + c]); }
            if (!uv.empty()) { v[8 * i + 6] = uv[2 * i]; v[8 * i + 7] = uv[2 * i + 1]; }
        }
        GLuint b[2]; G.glGenBuffers(2, b); m.vbo = b[0]; m.ibo = b[1]; m.count = (int)idx.size();
        G.glBindBuffer(GL_ARRAY_BUFFER, m.vbo); G.glBufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(v.size() * 4), v.data(), GL_STATIC_DRAW);
        G.glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, m.ibo); G.glBufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(idx.size() * 2), idx.data(), GL_STATIC_DRAW);
    }
    Mesh *part_mesh(int kind, int index) {
        long key = (long)kind << 32 | (unsigned)index;
        auto it = meshes.find(key); if (it != meshes.end()) return it->second.get();
        Shape s; std::unique_ptr<Mesh> m;
        if (parts.shape_(kind, index, s)) { m = std::make_unique<Mesh>(); make_mesh(*m, s.pos, s.nor, s.uv, s.idx); }
        Mesh *r = m.get(); meshes[key] = std::move(m); return r;
    }
    static Piece *add(Head &h, Mesh *mesh, uint32_t color) { if (!mesh) return nullptr; Piece p; p.mesh = mesh; p.color = color; h.pieces.push_back(p); return &h.pieces.back(); }
    static void grow(Head &h, const Piece &p) {
        for (int c = 0; c < 3; c++) { float a = p.mesh->mn[c] * p.sc[c] + p.off[c], b = p.mesh->mx[c] * p.sc[c] + p.off[c];
            h.mn[c] = std::min(h.mn[c], std::min(a, b)); h.mx[c] = std::max(h.mx[c], std::max(a, b)); }
    }
    static void set3(float d[3], float a, float b, float c) { d[0] = a; d[1] = b; d[2] = c; }
    void build(Head &h, const Mii &m) {
        h.pieces.reserve(16);
        int face = m.get("faceline_type"), hair = m.get("hair_type");
        float ft[9]; parts.faceline_transform(face, ft);
        float flip = m.get("hair_flip") ? -1.f : 1.f;
        uint32_t skin = OPAQUE | skin_c(m.get("faceline_color"));
        Piece *p = add(h, part_mesh(S_FACELINE, face), skin);
        GLuint faceTex = faceline_texture(m);
        if (p && faceTex) { p->tex = faceTex; h.own.push_back(faceTex); } else if (faceTex) h.own.push_back(faceTex);
        if ((p = add(h, part_mesh(S_FOREHEAD_NORMAL, hair), skin))) { set3(p->off, ft[0], ft[1], ft[2]); set3(p->sc, flip, 1, 1); }
        if ((p = add(h, part_mesh(S_HAIR_NORMAL, hair), OPAQUE | common(m.get("hair_color"))))) { set3(p->off, ft[0], ft[1], ft[2]); set3(p->sc, flip, 1, 1); p->shine = 0.25f; }
        if ((p = add(h, part_mesh(S_HAT_NORMAL, hair), OPAQUE | favorite(m.get("favorite_color"))))) {
            set3(p->off, ft[0], ft[1], ft[2]); set3(p->sc, flip, 1, 1);
            GLuint t = decal_texture(T_HAT, hair, {M_LUM, favorite(m.get("favorite_color")), 0, 0}, 128, 32); if (t) { p->tex = t; h.own.push_back(t); }
        }
        float ns = 0.175f * m.get("nose_scale") + 0.4f, noseDy = (m.get("nose_y") - 8) * -1.5f;
        float nose2[3] = {ft[3], ft[4] + noseDy, ft[5]};
        if ((p = add(h, part_mesh(S_NOSE, m.get("nose_type")), skin))) { set3(p->off, nose2[0], nose2[1], nose2[2]); set3(p->sc, ns, ns, ns); }
        int bt = m.get("beard_type");
        if (bt > 0 && bt < 4) if ((p = add(h, part_mesh(S_BEARD, bt), OPAQUE | common(m.get("beard_color"))))) { set3(p->off, ft[6], ft[7], ft[8]); p->shine = 0.15f; }
        for (auto &q : h.pieces) grow(h, q);
        GLuint mask = mask_texture(m);
        if ((p = add(h, part_mesh(S_MASK, face), 0)) && mask) { p->tex = mask; p->decal = true; }
        if (mask) h.own.push_back(mask);
        if ((p = add(h, part_mesh(S_NOSELINE, m.get("nose_type")), 0))) {
            set3(p->off, nose2[0], nose2[1], nose2[2]); set3(p->sc, ns, ns, ns); p->decal = true;
            GLuint t = decal_texture(T_NOSELINE, m.get("nose_type"), {M_ALPHA, BLACK, 0, 0}, 256, 256); if (t) { p->tex = t; h.own.push_back(t); }
        }
        if (m.get("glass_type") != 0 && (p = add(h, part_mesh(S_GLASS, 0), 0))) {
            float gs = 0.15f * m.get("glass_scale") + 0.4f, gdy = (m.get("glass_y") - 11) * -1.5f + 5.f;
            set3(p->off, ft[3], ft[4] + gdy, ft[5] + 2); set3(p->sc, gs, gs, gs); p->decal = true;
            GLuint t = decal_texture(T_GLASS, m.get("glass_type"), {M_LUM_ALPHA, common(m.get("glass_color")), 0, 0}, 512, 512); if (t) { p->tex = t; h.own.push_back(t); }
        }
        make_body(h, m);
        h.bodyColor = OPAQUE | favorite(m.get("favorite_color")); h.skin = skin;
    }
    void release(Head &h) {
        if (!h.own.empty()) G.glDeleteTextures((GLsizei)h.own.size(), h.own.data());
        if (h.hasBody) for (auto &b : h.body) { GLuint x[2] = {b.vbo, b.ibo}; G.glDeleteBuffers(2, x); }
    }
    // The body: neck and shoulders turned around the body's axis (the firmware has only heads), as MiiGl.body
    void make_body(Head &h, const Mii &m) {
        if (h.pieces.empty()) return;
        const Mesh &fm = *h.pieces[0].mesh;
        float fw = fm.mx[0] - fm.mn[0], fh = fm.mx[1] - fm.mn[1], fd = fm.mx[2] - fm.mn[2];
        float cx = (fm.mn[0] + fm.mx[0]) / 2, cz = (fm.mn[2] + fm.mx[2]) / 2 - fd * 0.08f, chin = fm.mn[1];
        float buildF = 0.88f + 0.28f * m.get("build") / 127.f, shoulder = fw * 0.70f * buildF, depth = 0.56f, neckR = fw * 0.19f;
        float top = chin - fh * 0.03f, height = fh * 1.3f;
        const int seg = 96, ring = 36, round_ = ring * 2 / 5; float drop = height * 0.27f;
        std::vector<float> pos((seg + 1) * (ring + 1) * 3);
        for (int r = 0; r <= ring; r++) {
            float rad, y, arms;
            if (r <= round_) { double th = M_PI / 2 * r / round_; rad = neckR + (shoulder - neckR) * (float)pow(sin(th), 2 / 3.0); y = top - drop * (1.f - (float)pow(cos(th), 2 / 3.0)); arms = (float)std::max(0.0, (th - 0.9) / (M_PI / 2 - 0.9)); }
            else { float t = (r - round_) / (float)(ring - round_); rad = shoulder * (1.f + 0.07f * t); y = top - drop - t * (height - drop); arms = 1; }
            for (int s = 0; s <= seg; s++) {
                double ph = 2 * M_PI * s / seg; float c = (float)cos(ph), g = (fabsf(c) - 0.74f) / 0.06f, rr = rad * (1.f - 0.03f * arms * expf(-g * g));
                int k = r * (seg + 1) + s; pos[3 * k] = cx + rr * c; pos[3 * k + 1] = y; pos[3 * k + 2] = cz + rr * depth * (float)sin(ph);
            }
        }
        lathe(h.body[0], pos, seg, ring);
        std::vector<float> npos((seg + 1) * 2 * 3);
        for (int r = 0; r <= 1; r++) { float y = r == 0 ? chin + fh * 0.3f : top - height * 0.1f;
            for (int s = 0; s <= seg; s++) { double ph = 2 * M_PI * s / seg; int k = r * (seg + 1) + s; npos[3 * k] = cx + neckR * (float)cos(ph); npos[3 * k + 1] = y; npos[3 * k + 2] = cz + neckR * 0.9f * (float)sin(ph); } }
        lathe(h.body[1], npos, seg, 1);
        h.hasBody = true;
    }
    static void lathe(Mesh &out, const std::vector<float> &pos, int seg, int ring) {
        std::vector<uint16_t> idx; idx.reserve(seg * ring * 6);
        for (int r = 0; r < ring; r++) for (int s = 0; s < seg; s++) { int a = r * (seg + 1) + s, b = a + seg + 1;
            uint16_t t[6] = {(uint16_t)a, (uint16_t)b, (uint16_t)(a + 1), (uint16_t)(a + 1), (uint16_t)b, (uint16_t)(b + 1)}; idx.insert(idx.end(), t, t + 6); }
        std::vector<float> nor(pos.size(), 0.f);
        for (size_t t = 0; t < idx.size(); t += 3) {
            int a = idx[t] * 3, b = idx[t + 1] * 3, c = idx[t + 2] * 3;
            float ux = pos[b] - pos[a], uy = pos[b + 1] - pos[a + 1], uz = pos[b + 2] - pos[a + 2], vx = pos[c] - pos[a], vy = pos[c + 1] - pos[a + 1], vz = pos[c + 2] - pos[a + 2];
            float nx = uy * vz - uz * vy, ny = uz * vx - ux * vz, nz = ux * vy - uy * vx;
            for (int q : {a, b, c}) { nor[q] += nx; nor[q + 1] += ny; nor[q + 2] += nz; }
        }
        float ox = 0, oz = 0; for (size_t k = 0; k < pos.size(); k += 3) { ox += pos[k]; oz += pos[k + 2]; } ox /= pos.size() / 3.f; oz /= pos.size() / 3.f;
        for (size_t k = 0; k < nor.size(); k += 3) {
            float l = sqrtf(nor[k] * nor[k] + nor[k + 1] * nor[k + 1] + nor[k + 2] * nor[k + 2]);
            if (l < 1e-6f) { nor[k + 2] = 1; continue; }
            float sign = (nor[k] * (pos[k] - ox) + nor[k + 2] * (pos[k + 2] - oz)) < 0 ? -1.f : 1.f;
            nor[k] = sign * nor[k] / l; nor[k + 1] = sign * nor[k + 1] / l; nor[k + 2] = sign * nor[k + 2] / l;
        }
        make_mesh(out, pos, nor, {}, idx);
    }
    // ---- face textures ----
    template <class F> GLuint draw_texture(int w, int h, const float clear[4], F draw) {
        GLuint id, fb; G.glGenTextures(1, &id); G.glBindTexture(GL_TEXTURE_2D, id);
        G.glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr); sampler(GL_MIRRORED_REPEAT);
        G.glGenFramebuffers(1, &fb); G.glBindFramebuffer(GL_FRAMEBUFFER, fb); G.glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, id, 0);
        G.glViewport(0, 0, w, h); G.glClearColor(clear[0], clear[1], clear[2], clear[3]); G.glClear(GL_COLOR_BUFFER_BIT);
        G.glDisable(GL_DEPTH_TEST); G.glEnable(GL_BLEND); G.glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        G.glUseProgram(prog2d); G.glBindBuffer(GL_ARRAY_BUFFER, quad);
        G.glEnableVertexAttribArray(0); G.glEnableVertexAttribArray(1);
        G.glVertexAttribPointer(0, 2, GL_FLOAT, 0, 16, (const void *)0); G.glVertexAttribPointer(1, 2, GL_FLOAT, 0, 16, (const void *)8);
        draw();
        G.glDisableVertexAttribArray(0); G.glDisableVertexAttribArray(1);
        G.glBindFramebuffer(GL_FRAMEBUFFER, 0); G.glDeleteFramebuffers(1, &fb); G.glDisable(GL_BLEND);
        return id;
    }
    void color(GLuint prog, const char *name, uint32_t argb) {
        G.glUniform4f(G.glGetUniformLocation(prog, name), (argb >> 16 & 0xff) / 255.f, (argb >> 8 & 0xff) / 255.f, (argb & 0xff) / 255.f, (argb >> 24) / 255.f);
    }
    void draw2d(GLuint tex, const Tint &t, const M4 &m) {
        G.glUniformMatrix4fv(G.glGetUniformLocation(prog2d, "uM"), 1, 0, m.m); G.glUniform1i(G.glGetUniformLocation(prog2d, "uMode"), t.mode);
        color(prog2d, "uR", OPAQUE | t.r); color(prog2d, "uG", OPAQUE | t.g); color(prog2d, "uB", OPAQUE | t.b);
        G.glActiveTexture(GL_TEXTURE0); G.glBindTexture(GL_TEXTURE_2D, tex); G.glUniform1i(G.glGetUniformLocation(prog2d, "uTex"), 0);
        G.glDrawArrays(GL_TRIANGLE_FAN, 0, 4);
    }
    void place(GLuint part, const Tint &t, float res, const Place &p) {
        if (!part || p.w <= 0 || p.h <= 0) return;
        M4 mv = translate(ident(), p.x, p.y, 0); mv = rotate(mv, p.deg, 0, 0, 1); mv = scale(mv, p.w * TEX_SCALE_X, p.h * TEX_SCALE_Y, 1);
        if (p.origin == O_CENTER) mv = translate(mv, -0.5f, 0, 0);
        else if (p.origin == O_RIGHT) mv = translate(mv, -1.f, 0, 0);
        else { mv = translate(mv, 1.f, 0, 0); mv = scale(mv, -1.f, 1, 1); }
        draw2d(part, t, mul(ortho(0, res, 0, res, -1, 1), mv));
    }
    GLuint mask_texture(const Mii &m) {
        const float res = 256; Mask k = make_mask(m, res);
        GLuint eye = part_texture(T_EYE, m.get("eye_type")), brow = part_texture(T_EYEBROW, m.get("eyebrow_type"));
        GLuint mouth = part_texture(T_MOUTH, m.get("mouth_type")), must = part_texture(T_MUSTACHE, m.get("mustache_type")), mole = part_texture(T_MOLE, m.get("mole_type") == 0 ? 0 : 1);
        Tint te{M_LAYERED, BLACK, WHITE, common(m.get("eye_color"))}, tb{M_ALPHA, common(m.get("eyebrow_color")), 0, 0};
        Tint tm{M_LAYERED, common(m.get("mouth_color")), upper_lip(m.get("mouth_color")), WHITE}, tu{M_ALPHA, common(m.get("beard_color")), 0, 0}, to{M_ALPHA, BLACK, 0, 0};
        const float clear[4] = {0, 0, 0, 0};
        return draw_texture(512, 512, clear, [&] {
            place(eye, te, res, k.eyeL); place(eye, te, res, k.eyeR); place(brow, tb, res, k.browL); place(brow, tb, res, k.browR);
            place(mouth, tm, res, k.mouth); place(must, tu, res, k.mustacheL); place(must, tu, res, k.mustacheR);
            if (m.get("mole_type") != 0) place(mole, to, res, k.mole);
        });
    }
    GLuint faceline_texture(const Mii &m) {
        GLuint wr = m.get("faceline_wrinkle") ? part_texture(T_WRINKLE, m.get("faceline_wrinkle")) : 0;
        GLuint mk = m.get("faceline_make") ? part_texture(T_MAKEUP, m.get("faceline_make")) : 0;
        int bt = m.get("beard_type"); GLuint bd = bt >= 4 ? part_texture(T_BEARD, bt - 4) : 0;
        if (!wr && !mk && !bd) return 0;
        uint32_t sk = skin_c(m.get("faceline_color"));
        M4 full = ortho(0, 1, -0.5f, 0.5f, -1, 1);
        const float clear[4] = {(sk >> 16 & 0xff) / 255.f, (sk >> 8 & 0xff) / 255.f, (sk & 0xff) / 255.f, 1};
        return draw_texture(512, 512, clear, [&] {
            if (wr) draw2d(wr, {M_ALPHA, common(m.get("faceline_color")), 0, 0}, full);
            if (mk) draw2d(mk, {M_DIRECT, 0, 0, 0}, full);
            if (bd) draw2d(bd, {M_ALPHA, common(m.get("beard_color")), 0, 0}, full);
        });
    }
    GLuint decal_texture(int kind, int index, Tint t, int w, int h) {
        GLuint part = part_texture(kind, index); if (!part) return 0;
        M4 full = ortho(0, 1, -0.5f, 0.5f, -1, 1); const float clear[4] = {0, 0, 0, 0};
        return draw_texture(w, h, clear, [&] { draw2d(part, t, full); });
    }
    // ---- drawing a head ----
    void draw_piece(const Piece &p) {
        G.glUniform3f(G.glGetUniformLocation(prog3d, "uScale"), p.sc[0], p.sc[1], p.sc[2]);
        G.glUniform3f(G.glGetUniformLocation(prog3d, "uOffset"), p.off[0], p.off[1], p.off[2]);
        color(prog3d, "uColor", p.color);
        G.glUniform1f(G.glGetUniformLocation(prog3d, "uShine"), p.shine);
        G.glUniform1i(G.glGetUniformLocation(prog3d, "uUseTex"), p.tex ? 1 : 0);
        G.glActiveTexture(GL_TEXTURE0); G.glBindTexture(GL_TEXTURE_2D, p.tex);
        G.glBindBuffer(GL_ARRAY_BUFFER, p.mesh->vbo); G.glBindBuffer(GL_ELEMENT_ARRAY_BUFFER, p.mesh->ibo);
        G.glEnableVertexAttribArray(0); G.glEnableVertexAttribArray(1); G.glEnableVertexAttribArray(2);
        G.glVertexAttribPointer(0, 3, GL_FLOAT, 0, 32, (const void *)0); G.glVertexAttribPointer(1, 3, GL_FLOAT, 0, 32, (const void *)12); G.glVertexAttribPointer(2, 2, GL_FLOAT, 0, 32, (const void *)24);
        G.glDrawElements(GL_TRIANGLES, p.mesh->count, GL_UNSIGNED_SHORT, nullptr);
        G.glDisableVertexAttribArray(0); G.glDisableVertexAttribArray(1); G.glDisableVertexAttribArray(2);
    }
    void draw_head(Head &h, int w, int hgt, float yaw, float pitch, float zoom) {
        if (h.pieces.empty()) return;
        float cx = (h.mn[0] + h.mx[0]) / 2, cy = (h.mn[1] + h.mx[1]) / 2, cz = (h.mn[2] + h.mx[2]) / 2;
        float size = std::max(h.mx[0] - h.mn[0], h.mx[1] - h.mn[1]), fovy = 22, aspect = w / (float)hgt;
        float span = size * 1.5f / zoom; if (aspect < 0.8f) span = std::max(span, size * 1.25f / zoom / aspect);
        float dist = span / 2 / tanf(fovy / 2 * (float)M_PI / 180), lookY = cy - size * 0.12f / zoom;
        M4 vp = mul(perspective(fovy, aspect, dist * 0.2f, dist * 4), look_at(cx, lookY, cz + dist, cx, lookY, cz, 0, 1, 0));
        M4 r4 = rotate(rotate(ident(), yaw, 0, 1, 0), pitch, 1, 0, 0);
        float rot[9] = {r4.m[0], r4.m[1], r4.m[2], r4.m[4], r4.m[5], r4.m[6], r4.m[8], r4.m[9], r4.m[10]};
        G.glUseProgram(prog3d);
        G.glUniformMatrix4fv(G.glGetUniformLocation(prog3d, "uVP"), 1, 0, vp.m); G.glUniformMatrix3fv(G.glGetUniformLocation(prog3d, "uRot"), 1, 0, rot);
        G.glUniform3f(G.glGetUniformLocation(prog3d, "uPivot"), cx, cy, cz); G.glUniform1i(G.glGetUniformLocation(prog3d, "uTex"), 0);
        G.glEnable(GL_DEPTH_TEST); G.glDepthFunc(GL_LEQUAL); G.glDisable(GL_CULL_FACE); G.glDisable(GL_BLEND); G.glDepthMask(1);
        if (h.hasBody) { Piece b; b.mesh = &h.body[0]; b.color = h.bodyColor; b.shine = 0.08f; draw_piece(b); Piece n; n.mesh = &h.body[1]; n.color = h.skin; draw_piece(n); }
        for (auto &p : h.pieces) if (!p.decal) draw_piece(p);
        G.glEnable(GL_BLEND); G.glBlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA); G.glDepthMask(0);
        G.glEnable(GL_POLYGON_OFFSET_FILL); G.glPolygonOffset(-1, -2);
        for (auto &p : h.pieces) if (p.decal && p.tex) draw_piece(p);
        G.glDisable(GL_POLYGON_OFFSET_FILL); G.glDepthMask(1); G.glDisable(GL_BLEND);
    }
    bool offscreen(Head &h, int px, float yaw, float pitch, float zoom, std::vector<uint8_t> &out) {
        GLuint fb, rb[2]; G.glGenFramebuffers(1, &fb); G.glGenRenderbuffers(2, rb);
        G.glBindFramebuffer(GL_FRAMEBUFFER, fb);
        G.glBindRenderbuffer(GL_RENDERBUFFER, rb[0]); G.glRenderbufferStorageMultisample(GL_RENDERBUFFER, 4, GL_RGBA8, px, px);
        G.glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb[0]);
        G.glBindRenderbuffer(GL_RENDERBUFFER, rb[1]); G.glRenderbufferStorageMultisample(GL_RENDERBUFFER, 4, GL_DEPTH_COMPONENT24, px, px);
        G.glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, rb[1]);
        G.glViewport(0, 0, px, px); G.glClearColor(0, 0, 0, 0); G.glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        draw_head(h, px, px, yaw, pitch, zoom);
        GLuint tex, fb2; G.glGenTextures(1, &tex); G.glBindTexture(GL_TEXTURE_2D, tex);
        G.glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, px, px, 0, GL_RGBA, GL_UNSIGNED_BYTE, nullptr);
        G.glGenFramebuffers(1, &fb2); G.glBindFramebuffer(GL_DRAW_FRAMEBUFFER, fb2); G.glFramebufferTexture2D(GL_DRAW_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, tex, 0);
        G.glBindFramebuffer(GL_READ_FRAMEBUFFER, fb);
        G.glBlitFramebuffer(0, 0, px, px, 0, 0, px, px, GL_COLOR_BUFFER_BIT, GL_NEAREST);
        G.glBindFramebuffer(GL_READ_FRAMEBUFFER, fb2);
        std::vector<uint8_t> src((size_t)px * px * 4); G.glPixelStorei(GL_PACK_ALIGNMENT, 1);
        G.glReadPixels(0, 0, px, px, GL_RGBA, GL_UNSIGNED_BYTE, src.data());
        G.glBindFramebuffer(GL_FRAMEBUFFER, 0);
        GLuint fbs[2] = {fb, fb2}; G.glDeleteFramebuffers(2, fbs); G.glDeleteRenderbuffers(2, rb); G.glDeleteTextures(1, &tex);
        out.resize(src.size());
        for (int y = 0; y < px; y++) memcpy(&out[(size_t)y * px * 4], &src[(size_t)(px - 1 - y) * px * 4], (size_t)px * 4);   // GL's rows run bottom up
        return G.glGetError() == 0;
    }
};

// ====================================================================== the queue and its thread ==============================================================
struct MiiJob { std::string key; Mii m; int px; float yaw, zoom; };
// never destroyed: the thread waits on them for the process's life, and a condition variable destroyed at exit with a waiter hangs the exit
std::mutex &mu = *new std::mutex; std::condition_variable &cv = *new std::condition_variable;
std::deque<MiiJob> &jobs = *new std::deque<MiiJob>; std::set<std::string> &asked = *new std::set<std::string>;
std::map<std::string, std::pair<std::vector<uint8_t>, int>> &done = *new std::map<std::string, std::pair<std::vector<uint8_t>, int>>;
std::string &status = *new std::string; std::atomic<bool> running{false};
void worker() {
    Renderer r;
    for (;;) {
        MiiJob j;
        { std::unique_lock<std::mutex> l(mu); cv.wait(l, [] { return !jobs.empty(); }); j = std::move(jobs.front()); jobs.pop_front(); }
        std::vector<uint8_t> px; bool ok = false;
        try { ok = r.picture(j.m, j.px, j.yaw, j.zoom, px); } catch (...) { ok = false; }
        std::lock_guard<std::mutex> l(mu);
        if (!r.why.empty()) status = r.why;
        asked.erase(j.key);
        if (ok) done[j.key] = {std::move(px), j.px};
        else if (!r.why.empty()) { jobs.clear(); asked.clear(); }
    }
}
}  // namespace

bool mii_parts_present() {
    std::string d = model_dir();
    return !first_file(d, TEXTURE_FILES, 4).empty() && !first_file(d, SHAPE_FILES, 2).empty();
}
void mii_render_request(const std::string &key, const Mii &m, int px, float yaw, float zoom, bool front) {
    std::lock_guard<std::mutex> l(mu);
    if (!status.empty() || done.count(key) || asked.count(key)) return;
    if (!running.exchange(true)) std::thread(worker).detach();
    asked.insert(key);
    MiiJob j{key, m, px, yaw, zoom};
    if (front) jobs.push_front(std::move(j)); else jobs.push_back(std::move(j));
    cv.notify_one();
}
bool mii_render_take(const std::string &key, std::vector<uint8_t> &rgba, int &px) {
    std::lock_guard<std::mutex> l(mu);
    auto it = done.find(key); if (it == done.end()) return false;
    rgba = std::move(it->second.first); px = it->second.second; done.erase(it);
    return true;
}
void mii_render_drop_pending() {
    std::lock_guard<std::mutex> l(mu);
    for (auto &j : jobs) asked.erase(j.key);
    jobs.clear();
}
std::string mii_render_status() { std::lock_guard<std::mutex> l(mu); return status; }

}  // namespace pn
