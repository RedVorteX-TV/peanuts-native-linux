// Peanuts Native for Linux: DRAGON BALL XENOVERSE 2's companion - the save, read only.
// The Switch file is the PC one without its first header: a 0x80-byte block (AES-256-CTR, the game's fixed key) that holds the key of the rest
// (github.com/mineminemine/xv2savdec_switch). Inside, everything the PC layout (XV2-Tools SAV_File.cs, MIT) has is 8 bytes earlier: there is no Steam ID.
// The part the updates since 1.10 added is found by looking at it, not by trusting one offset.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "xv2_files.h"

namespace xv2 {
class Aes256 {
    std::array<u8, 240> k{}; static const std::array<u8, 256>& S() { static const auto t = [] { std::array<u8, 256> s{}; u8 p = 1, q = 1; do { p = u8(p ^ (p << 1) ^ (p & 0x80 ? 0x1b : 0)); q ^= u8(q << 1); q ^= u8(q << 2); q ^= u8(q << 4); if (q & 0x80) q ^= 9; auto r = [&](int n) { return u8(q << n | q >> (8 - n)); }; s[p] = u8(q ^ r(1) ^ r(2) ^ r(3) ^ r(4) ^ 0x63); } while (p != 1); s[0] = 0x63; return s; }(); return t; }
    static u8 x2(u8 a) { return u8(a << 1 ^ (a & 0x80 ? 0x1b : 0)); }
  public:
    explicit Aes256(const u8* key) {
        std::memcpy(k.data(), key, 32); u8 rc = 1;
        for (int i = 32; i < 240; i += 4) { u8 t[4]; std::memcpy(t, &k[size_t(i - 4)], 4); if (i % 32 == 0) { u8 a = t[0]; t[0] = u8(S()[t[1]] ^ rc); t[1] = S()[t[2]]; t[2] = S()[t[3]]; t[3] = S()[a]; rc = x2(rc); } else if (i % 32 == 16) for (u8& c : t) c = S()[c]; for (int j = 0; j < 4; ++j) k[size_t(i + j)] = k[size_t(i - 32 + j)] ^ t[j]; }
    }
    void enc(const u8* in, u8* out) const {
        u8 s[16]; for (int i = 0; i < 16; ++i) s[i] = in[i] ^ k[size_t(i)];
        for (int r = 1; r <= 14; ++r) {
            u8 t[16]; for (int i = 0; i < 16; ++i) t[i] = S()[s[(i + 4 * (i & 3)) & 15]];
            if (r < 14) for (int c = 0; c < 16; c += 4) { u8 a = t[c], b = t[c + 1], d = t[c + 2], e = t[c + 3], x = a ^ b ^ d ^ e; t[c] = u8(a ^ x ^ x2(a ^ b)); t[c + 1] = u8(b ^ x ^ x2(b ^ d)); t[c + 2] = u8(d ^ x ^ x2(d ^ e)); t[c + 3] = u8(e ^ x ^ x2(e ^ a)); }
            for (int i = 0; i < 16; ++i) s[i] = t[i] ^ k[size_t(r * 16 + i)];
        }
        std::memcpy(out, s, 16);
    }
    void ctr(const u8* iv, u8* d, size_t n) const { u8 c[16], o[16]; std::memcpy(c, iv, 16); for (size_t i = 0; i + 16 <= n; i += 16) { enc(c, o); for (int j = 0; j < 16; ++j) d[i + size_t(j)] ^= o[j]; for (int j = 15; j >= 0 && !++c[j]; --j) {} } }
};
inline const u8* save_key() { return reinterpret_cast<const u8*>("PR]-<Q9*WxHsV8rcW!JuH7k_ug:T5ApX"); }
inline const u8* save_iv() { return reinterpret_cast<const u8*>("_Y7]mD1ziyH#Ar=0"); }
/// The save in the clear, or empty: a file the game is still writing fails the checksum and is read again later.
inline Bytes unlock(Bytes b) {
    if (b.size() < 0x200) return {};
    if (!std::memcmp(b.data(), "\x48\x89\x01\x4c", 4)) b.erase(b.begin(), b.begin() + 0x20);   // a PC save someone moved over
    Aes256(save_key()).ctr(save_iv(), b.data(), 0x80);
    if (std::memcmp(b.data(), "#SAV", 5)) return {};
    size_t n = std::min<size_t>(View(b).w(0x7c), b.size() - 0x80); const int k = b[5] & 4 ? 0x4c : 0x1c; u8 sum = 0;
    for (size_t i = 0; i + 0x20 <= n; i += 0x20) sum = u8(sum + b[0x80 + i]);
    if (sum != b[0x1b]) return {};
    Aes256(&b[size_t(k)]).ctr(&b[size_t(k) + 0x20], b.data() + 0x80, n);
    if (std::memcmp(b.data() + 0x80, "#SAV", 5)) return {};
    return Bytes(b.begin() + 0x80, b.begin() + 0x80 + std::ptrdiff_t(n));
}
struct Done { int state{}, rank{}, win{}, score{}; bool operator==(const Done&) const = default; };
struct Preset { std::array<u32, 6> wear{}; std::array<u32, 9> skill{}; bool operator==(const Preset&) const = default; };   // top, bottom, gloves, shoes, accessory, super soul; 4 supers, 2 ultimates, evasive, blast, awoken
struct Hero {
    int slot{}, race{}, level{}; u32 xp{}, points{}; std::array<int, 6> stat{}; std::string name; std::array<Preset, 8> sets; std::array<std::array<u16, 2>, 33> master{};
    u32 missions{}, foes{}, combo{}, damage{}; std::unordered_map<u32, Done> pq;
    bool operator==(const Hero&) const = default;
};
struct Save {
    int version{}; u32 zeni{}, medals{}; std::vector<Hero> heroes; std::array<std::vector<std::pair<u32, u8>>, 9> bag; std::array<std::vector<u32>, 6> skills; int base{}, late{}; bool late_ok{};
    bool operator==(const Save&) const = default;
};
inline std::shared_ptr<Save> parse(const Bytes& b) {
    View v(b); if (!v.magic("#SAV")) return {};
    constexpr u64 Cac = 124976, Len = 50888; int base = 0, top = 0;
    auto good = [&](int d, int i) { u64 o = Cac + u64(i) * Len + u64(s64(d)); int l = int(v.w(o + 172)), r = int(v.w(o + 20)); std::string n = v.z(o + 68, 64); return v.has(o, Len) && l >= 1 && l <= 999 && r >= 0 && r < 8 && !n.empty() && u8(n[0]) >= 0x20; };
    for (int d : {-8, 0, -0x98}) { int c = 0; for (int i = 0; i < 8; ++i) c += good(d, i); if (c > top) { top = c; base = d; } }
    if (!top) return {};
    auto s = std::make_shared<Save>(); s->base = base; s->version = b[5]; s->zeni = v.w(u64(44 + base)); s->medals = v.w(u64(48 + base)); if (!s->medals && s->version >= 41) s->medals = v.w(u64(96 + base));   // the newest versions keep them at the second place, and 0 at the first (save version 41: 646 -> 665 -> 676, each time a quest paid)
    // parallel quests past the 192nd live in the late part: 24-byte records of type 1, ids following on
    constexpr u64 More = 530120, MoreLen = 25392; int lt = 0;
    for (int d : {base, base - 0x90, base + 8, base - 8}) { int c = 0; for (int i = 0; i < 8; ++i) if (good(base, i)) for (int k = 0; k < 6; ++k) { u64 o = More + u64(i) * MoreLen + u64(k) * 24 + u64(s64(d)); u32 id = v.w(o + 4); c += v.w(o) == 1 && id >= 190 && id < 400 && v.w(o + 8) < 8 && v.w(o + 12) < 8; } if (c > lt) { lt = c; s->late = d; } }
    s->late_ok = lt > 0;
    for (int i = 0; i < 8; ++i) {
        if (!good(base, i)) continue;
        u64 z = u64(i) * Len + u64(s64(base)), o = Cac + z; Hero h; h.slot = i; h.race = int(v.w(o + 20)); h.name = v.z(o + 68, 64); h.level = int(v.w(o + 172)); h.xp = v.w(o + 176); h.points = v.w(o + 180);
        for (int k = 0; k < 6; ++k) h.stat[size_t(k)] = int(v.w(o + 184 + u64(k) * 4));
        for (int p = 0; p < 8; ++p) { u64 a = 125184 + z + u64(p) * 96; for (int k = 0; k < 6; ++k) h.sets[size_t(p)].wear[size_t(k)] = v.w(a + u64(k) * 4); for (int k = 0; k < 9; ++k) h.sets[size_t(p)].skill[size_t(k)] = v.w(a + 60 + u64(k) * 4); }
        for (int k = 0; k < 33; ++k) h.master[size_t(k)] = {v.h(125956 + z + u64(k) * 8), u16(v.w(125956 + z + u64(k) * 8 + 4) != 0)};
        u64 p = 126276 + z; h.missions = v.h(p + 74); h.foes = v.h(p + 104); h.combo = v.h(p + 106); h.damage = v.h(p + 108);
        auto list = [&](u64 a, int n) { for (int k = 0; k < n; ++k, a += 24) { if (!v.has(a, 24) || v.w(a) == 0xffffffff) break; if (v.w(a) == 1) h.pq[v.w(a + 4)] = {int(v.w(a + 8)), int(v.w(a + 12)), int(v.w(a + 16)), int(v.w(a + 20))}; } };
        list(100912 + z, 192); if (s->late_ok) list(More + u64(i) * MoreLen + u64(s64(s->late)), 31);
        s->heroes.push_back(std::move(h));
    }
    for (int c = 0; c < 9; ++c) for (int k = 0; k < 512; ++k) { u64 o = u64(5136 + c * 4096 + k * 8 + base); u32 id = v.w(o); if (id != 0xffffffff && v.b(o + 4) != 255 && id < 65536 && v.b(o + 5)) s->bag[size_t(c)].emplace_back(id, v.b(o + 5)); }
    for (int c = 0; c < 6; ++c) for (int k = 0; k < 1024; ++k) { u64 o = u64(46128 + c * 8192 + k * 8 + base); if (v.w(o) != 0xffffffff && v.b(o + 4) != 255 && v.b(o)) s->skills[size_t(c)].push_back(v.h(o + 6)); }
    return s;
}
} // namespace xv2
