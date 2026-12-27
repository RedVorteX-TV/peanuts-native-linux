// Players' pictures: the Switch's own (AvatarImage, which the firmware import unpacks to <data>/firmware/avatar/chara), a photo of the player's, and what games are given
#include "core.hpp"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>
#define STB_IMAGE_IMPLEMENTATION
#define STB_IMAGE_STATIC
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "stb_image.h"
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#include "stb_image_write.h"
#pragma GCC diagnostic pop

namespace pn {
static std::string pictures_dir() { return P.data + "/profiles/pictures"; }
static std::string avatar_dir() { return P.data + "/firmware/avatar/chara"; }
std::string player_picture_path(const Player &p) { return p.picture.empty() ? "" : pictures_dir() + "/" + p.picture; }

std::vector<std::string> avatar_names() {
    std::vector<std::string> r;
    if (DIR *d = opendir(avatar_dir().c_str())) {
        while (auto *e = readdir(d)) { std::string n = e->d_name; if (n[0] != '.' && n.size() > 4 && n.compare(n.size() - 4, 4, ".szs") == 0) r.push_back(n); }
        closedir(d);
    }
    std::sort(r.begin(), r.end()); return r;
}
static bool yaz0(const std::string &in, std::vector<uint8_t> &out, size_t want) {   // exactly want bytes, or false
    auto b = [&](size_t i) { return (uint8_t)in[i]; };
    if (in.size() < 16 || in.compare(0, 4, "Yaz0") || ((size_t)b(4) << 24 | b(5) << 16 | b(6) << 8 | b(7)) != want) return false;
    out.clear(); out.reserve(want); size_t s = 16;
    while (out.size() < want) {
        if (s >= in.size()) return false;
        int flags = b(s++);
        for (int bit = 7; bit >= 0 && out.size() < want; bit--) {
            if (flags >> bit & 1) { if (s >= in.size()) return false; out.push_back(b(s++)); continue; }
            if (s + 2 > in.size()) return false;
            int b1 = b(s), b2 = b(s + 1); s += 2; size_t dist = ((b1 & 15) << 8 | b2) + 1, n = b1 >> 4;
            if (n) n += 2; else { if (s >= in.size()) return false; n = b(s++) + 0x12; }
            if (dist > out.size()) return false;
            for (size_t k = 0; k < n && out.size() < want; k++) out.push_back(out[out.size() - dist]);
        }
    }
    return true;
}
bool avatar_load(const std::string &name, Picture &out) {
    if (name.find('/') != std::string::npos) return false;
    out.w = out.h = PICTURE_SIZE; return yaz0(read_file(avatar_dir() + "/" + name, 8 << 20), out.rgba, (size_t)PICTURE_SIZE * PICTURE_SIZE * 4);
}

// How a phone's photo is turned (EXIF Orientation, 1 to 8; 1 when the file does not say): the pixels are stored as the sensor saw them
static int jpeg_turn(const std::string &f) {
    auto b = [&](size_t i) -> unsigned { return i < f.size() ? (uint8_t)f[i] : 0; };
    if (b(0) != 0xFF || b(1) != 0xD8) return 1;
    for (size_t i = 2; i + 4 < f.size() && b(i) == 0xFF && b(i + 1) != 0xDA;) {
        size_t len = b(i + 2) << 8 | b(i + 3);
        if (b(i + 1) == 0xE1 && f.compare(i + 4, 6, std::string("Exif\0\0", 6)) == 0) {
            size_t t = i + 10; bool le = b(t) == 'I';
            auto u16 = [&](size_t p) { return le ? b(p) | b(p + 1) << 8 : b(p) << 8 | b(p + 1); };
            auto u32 = [&](size_t p) { return le ? u16(p) | u16(p + 2) << 16 : u16(p) << 16 | u16(p + 2); };
            size_t d = t + u32(t + 4); unsigned n = u16(d);
            for (unsigned k = 0; k < n && k < 512; k++) if (u16(d + 2 + 12 * k) == 0x0112) { int v = (int)u16(d + 2 + 12 * k + 8); return v >= 1 && v <= 8 ? v : 1; }
            return 1;
        }
        if (len < 2) break;
        i += 2 + len;
    }
    return 1;
}
static Picture turned(const Picture &a, int t) {
    if (t <= 1) return a;
    Picture r; r.w = t >= 5 ? a.h : a.w; r.h = t >= 5 ? a.w : a.h; r.rgba.resize(a.rgba.size());
    for (int y = 0; y < r.h; y++) for (int x = 0; x < r.w; x++) {
        int u = x, v = y;
        switch (t) { case 2: u = a.w - 1 - x; break; case 3: u = a.w - 1 - x; v = a.h - 1 - y; break; case 4: v = a.h - 1 - y; break; case 5: u = y; v = x; break;
                     case 6: u = y; v = a.h - 1 - x; break; case 7: u = a.w - 1 - y; v = a.h - 1 - x; break; case 8: u = a.w - 1 - y; v = x; break; }
        memcpy(&r.rgba[((size_t)y * r.w + x) * 4], &a.rgba[((size_t)v * a.w + u) * 4], 4);
    }
    return r;
}
// The square at (x0, y0), side long, of a picture as n x n: every pixel under each new one counted by how much of it is there, colour weighted by its alpha
Picture picture_cut(const Picture &a, float x0, float y0, float side, int n) {
    Picture r; r.w = r.h = n; r.rgba.assign((size_t)n * n * 4, 0);
    const double st = side / n;
    for (int y = 0; y < n; y++) for (int x = 0; x < n; x++) {
        double ax = x0 + x * st, bx = ax + st, ay = y0 + y * st, by = ay + st;
        if (st < 1) { double cx = (ax + bx) / 2, cy = (ay + by) / 2; ax = cx - 0.5; bx = cx + 0.5; ay = cy - 0.5; by = cy + 0.5; }   // enlarged: one pixel's width, so it stays smooth
        double c[4] = {0, 0, 0, 0}, tot = 0;
        for (int v = (int)std::floor(ay); v < by; v++) for (int u = (int)std::floor(ax); u < bx; u++) {
            double k = (std::min(bx, u + 1.0) - std::max(ax, (double)u)) * (std::min(by, v + 1.0) - std::max(ay, (double)v)); if (k <= 0) continue;
            const uint8_t *p = &a.rgba[((size_t)std::clamp(v, 0, a.h - 1) * a.w + std::clamp(u, 0, a.w - 1)) * 4];
            for (int i = 0; i < 3; i++) c[i] += k * p[i] * p[3];
            c[3] += k * p[3]; tot += k;
        }
        uint8_t *q = &r.rgba[((size_t)y * n + x) * 4];
        if (c[3] > 0) { for (int i = 0; i < 3; i++) q[i] = (uint8_t)std::lround(c[i] / c[3]); q[3] = (uint8_t)std::lround(c[3] / tot); }
    }
    return r;
}
bool photo_load(const std::string &path, Picture &out, std::string &why) {   // made no larger than 1280 on its long side
    struct stat st; int w = 0, h = 0, n = 0;
    if (stat(path.c_str(), &st) || !S_ISREG(st.st_mode)) { why = "The file could not be read."; return false; }
    if (st.st_size > (64 << 20)) { why = "The photo is over 64 MB. Pick a smaller one."; return false; }
    std::string f = read_file(path, 64 << 20);
    if (!stbi_info_from_memory((const uint8_t *)f.data(), (int)f.size(), &w, &h, &n)) { why = "This picture's format is not known here. Use a JPG, PNG, BMP or GIF."; return false; }
    if (w < 16 || h < 16) { why = "The photo is too small."; return false; }
    if ((long long)w * h > 64000000ll) { why = "The photo has over 64 megapixels. Pick a smaller one."; return false; }
    uint8_t *px = stbi_load_from_memory((const uint8_t *)f.data(), (int)f.size(), &w, &h, &n, 4);
    if (!px) { why = "The photo is damaged, or a kind of JPG that cannot be read here. Save it again as a PNG."; return false; }
    int k = (std::max(w, h) + 1279) / 1280;   // whole pixels averaged: quick for a phone's 50 megapixels
    Picture a; a.w = std::max(1, w / k); a.h = std::max(1, h / k); a.rgba.resize((size_t)a.w * a.h * 4);
    for (int y = 0; y < a.h; y++) for (int x = 0; x < a.w; x++) {
        unsigned c[4] = {0, 0, 0, 0};
        for (int v = 0; v < k; v++) for (int u = 0; u < k; u++) { const uint8_t *p = px + ((size_t)(y * k + v) * w + x * k + u) * 4; for (int i = 0; i < 3; i++) c[i] += p[i] * p[3]; c[3] += p[3]; }
        uint8_t *q = &a.rgba[((size_t)y * a.w + x) * 4]; for (int i = 0; i < 3; i++) q[i] = c[3] ? (uint8_t)(c[i] / c[3]) : 0;
        q[3] = (uint8_t)(c[3] / (unsigned)(k * k));
    }
    stbi_image_free(px); out = turned(a, jpeg_turn(f)); return true;
}
bool picture_read(const std::string &path, Picture &out) {   // one kept by picture_keep
    int n; uint8_t *px = stbi_load(path.c_str(), &out.w, &out.h, &n, 4); if (!px) return false;
    out.rgba.assign(px, px + (size_t)out.w * out.h * 4); stbi_image_free(px); return out.w == PICTURE_SIZE && out.h == PICTURE_SIZE;
}
// Kept under a new name each time, so whatever still shows the old one is not changed under it. "" on failure
std::string picture_keep(const Picture &p) {
    mkdirs(pictures_dir()); std::string name;
    for (int i = 0; i < 100; i++) { name = now_stamp() + "-" + std::to_string(i) + ".png"; if (!is_file(pictures_dir() + "/" + name)) break; }
    std::string f = pictures_dir() + "/" + name, t = f + ".new";
    if (p.w != PICTURE_SIZE || p.h != PICTURE_SIZE || !stbi_write_png(t.c_str(), p.w, p.h, 4, p.rgba.data(), p.w * 4) || rename(t.c_str(), f.c_str())) { unlink(t.c_str()); return ""; }
    return name;
}
void picture_drop(const std::string &name) { if (!name.empty() && name.find('/') == std::string::npos) unlink((pictures_dir() + "/" + name).c_str()); }

uint32_t player_rgb(int i) {
    static const uint32_t c[PLAYERS_MAX] = {0xE8A03C, 0x4F9CF9, 0xF06292, 0x4CBE82, 0x9E7AF0, 0xEE6254, 0x30BCC8, 0x98A6BA};
    return c[(i % PLAYERS_MAX + PLAYERS_MAX) % PLAYERS_MAX];
}
// The picture as games ask for it (hle_account.c LoadProfileImage): 256 x 256, a baseline JPEG of at most 128 KiB, on the player's colour. -> the folder for
// DM_USER_IMAGES, "" for a player without a picture (games then get the engine's own, as before)
std::string player_image_dir(const Player &p, const char *uid) {
    Picture a; std::string dir = P.data + "/profiles/image", f = dir + "/" + uid + ".jpg", t = f + ".new"; 
    if (p.picture.empty() || !picture_read(player_picture_path(p), a) || !mkdirs(dir)) return "";
    uint32_t bg = player_rgb(p.colour); std::vector<uint8_t> rgb((size_t)a.w * a.h * 3);
    for (size_t i = 0; i < (size_t)a.w * a.h; i++) for (int k = 0; k < 3; k++) { unsigned al = a.rgba[i * 4 + 3], b = bg >> (16 - 8 * k) & 255; rgb[i * 3 + k] = (uint8_t)((a.rgba[i * 4 + k] * al + b * (255 - al) + 127) / 255); }
    for (int q = 90; q >= 40; q -= 10) {
        struct stat st; if (!stbi_write_jpg(t.c_str(), a.w, a.h, 3, rgb.data(), q) || stat(t.c_str(), &st)) break;
        if (st.st_size <= 128 << 10) { if (rename(t.c_str(), f.c_str())) break; return dir; }
    }
    unlink(t.c_str()); return "";
}
}   // namespace pn
