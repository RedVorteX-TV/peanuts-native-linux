// Peanuts Native for Linux: DRAGON BALL XENOVERSE 2's companion - the game's own files: CPK archives (CRI), CRILAYLA, EMB texture packs, and the MSG, CMS, CUS, IDB and
// QXD tables. Everything is read on the device from the player's own copy; nothing of the game is part of this package.
// Formats: github.com/LazyBone152/XV2-Tools (MIT) and github.com/eterniti/eternity_common describe them; this reader is written from those descriptions.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <array>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace xv2 {
using u8 = uint8_t; using u16 = uint16_t; using u32 = uint32_t; using u64 = uint64_t; using s32 = int32_t; using s64 = int64_t;
using Bytes = std::vector<u8>;

/// Bounds-checked little- and big-endian reads: outside the data they give 0.
struct View {
    const u8* p{}; size_t n{};
    View() = default;
    View(const u8* a, size_t b) : p(a), n(b) {}
    View(const Bytes& b) : p(b.data()), n(b.size()) {}
    bool has(u64 o, u64 l) const { return o <= n && l <= n - o; }
    u8 b(u64 o) const { return has(o, 1) ? p[o] : u8(0); }
    u16 h(u64 o) const { return has(o, 2) ? u16(p[o] | p[o + 1] << 8) : u16(0); }
    u32 w(u64 o) const { return has(o, 4) ? u32(p[o]) | u32(p[o + 1]) << 8 | u32(p[o + 2]) << 16 | u32(p[o + 3]) << 24 : 0; }
    u64 q(u64 o) const { return u64(w(o)) | u64(w(o + 4)) << 32; }
    float f(u64 o) const { u32 v = w(o); float r; std::memcpy(&r, &v, 4); return r; }
    u16 H(u64 o) const { return has(o, 2) ? u16(p[o] << 8 | p[o + 1]) : u16(0); }
    u32 W(u64 o) const { return has(o, 4) ? u32(H(o)) << 16 | H(o + 2) : 0; }
    u64 Q(u64 o) const { return u64(W(o)) << 32 | W(o + 4); }
    std::string z(u64 o, size_t max = 512) const { std::string s; while (o < n && p[o] && s.size() < max) s += char(p[o++]); return s; }
    bool magic(const char* m) const { return n >= 4 && !std::memcmp(p, m, 4); }
};

inline std::string lower(std::string s) { for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c))); return s; }
inline bool ends(std::string_view s, std::string_view e) { return s.size() >= e.size() && s.substr(s.size() - e.size()) == e; }

/// size == 0 and out == nullptr asks for the file's size.
using ReadFn = std::function<size_t(const std::string& path, u64 off, void* out, size_t size)>;

// ---- CRI: @UTF tables, CPK, CRILAYLA ---------------------------------------------------------------------------------------------------------------------
struct Utf {
    struct Cell { u64 num{}; std::string str; };
    u32 rows{}; std::unordered_map<std::string, int> col; std::vector<u8> store, type; std::vector<u32> at; std::vector<Cell> constant;
    View d; u32 rows_at{}, str_at{}, row_len{};
    static size_t width(u8 t) { static const u8 w[12] = {1, 1, 2, 2, 4, 4, 8, 8, 4, 8, 4, 8}; return t < 12 ? w[t] : 0; }
    Cell cell(u8 t, u64 p) const {
        Cell c; size_t w = width(t);
        if (t == 10) { c.str = d.z(u64(str_at) + d.W(p)); return c; }
        c.num = w == 1 ? d.b(p) : w == 2 ? d.H(p) : w == 4 ? d.W(p) : d.Q(p);
        return c;
    }
    bool open(View v) {
        d = v; if (!d.magic("@UTF")) return false;
        rows_at = d.W(8) + 8; str_at = d.W(12) + 8; u16 nc = d.H(24); row_len = d.H(26); rows = d.W(28);
        u64 p = 32; u32 r = 0;
        for (u16 i = 0; i < nc; ++i) {
            if (!d.has(p, 5)) return false;
            u8 f = d.b(p); if (!f) { f = d.b(p + 3); p += 4; }
            std::string name = d.z(u64(str_at) + d.W(p + 1)); p += 5; u8 st = f & 0xf0, t = f & 15; size_t w = width(t); if (!w) return false;
            Cell c; u32 a = 0;
            if (st == 0x30) { c = cell(t, p); p += w; } else if (st == 0x50) { a = r; r += u32(w); }
            col[name] = int(store.size()); store.push_back(st); type.push_back(t); at.push_back(a); constant.push_back(c);
        }
        return row_len >= r && d.has(rows_at, u64(rows) * row_len);
    }
    Cell get(u32 row, const char* name) const {
        auto it = col.find(name); if (it == col.end()) return {};
        int c = it->second;
        return store[c] == 0x50 ? cell(type[c], u64(rows_at) + u64(row) * row_len + at[c]) : constant[c];
    }
};

/// CRILAYLA, whose 8-byte tag a few archives leave blank (the sizes after it are then right all the same).
inline bool layla(const Bytes& in, u64 want, Bytes& out) {
    View v(in);
    if (in.size() < 0x110 || in.size() < 16) return false;
    bool tag = !std::memcmp(in.data(), "CRILAYLA", 8), blank = v.q(0) == 0 && want > in.size() && u64(v.w(8)) + 0x100 == want;
    if (!tag && !blank) return false;
    u32 un = v.w(8), off = v.w(12);
    if (un > (512u << 20) || !v.has(u64(off) + 0x10, 0x100)) return false;
    out.assign(size_t(un) + 0x100, 0); std::memcpy(out.data(), in.data() + off + 0x10, 0x100);
    s64 ip = s64(off) + 0x10 - 1; u32 pool = 0; int bits = 0; const size_t end = size_t(0x100) + un - 1; size_t n = 0; bool bad = false;
    auto get = [&](int c) { u32 r = 0; while (c) { if (!bits) { if (ip < 0) { bad = true; return 0u; } pool = in[size_t(ip--)]; bits = 8; } int k = std::min(bits, c); r = r << k | ((pool >> (bits - k)) & ((1u << k) - 1)); bits -= k; c -= k; } return r; };
    while (n < un && !bad) {
        if (!get(1)) { out[end - n++] = u8(get(8)); continue; }
        size_t o = end - n + get(13) + 3, l = 3; static const int w[4] = {2, 3, 5, 8}; int i = 0;
        for (; i < 4; ++i) { u32 t = get(w[i]); l += t; if (t != (1u << w[i]) - 1) break; }
        if (i == 4) for (u32 t = 255; t == 255 && !bad;) { t = get(8); l += t; }
        for (; l && n < un; --l, --o, ++n) { if (o >= out.size()) return false; out[end - n] = out[o]; }
    }
    return !bad;
}

/// Every archive the game has, with all versions of a file: which archive wins is the game's business, so a table is taken from the version that knows the most
/// entries (an update only ever adds to them) and later archives win a tie.
class Archives {
  public:
    struct Entry { int cpk; u64 off; u32 size, full; };
    ReadFn read; std::vector<std::string> cpks; std::unordered_map<std::string, std::vector<Entry>> files; size_t names{};
    bool add(const std::string& path) {
        Bytes h; if (!chunk(path, 0, h)) return false;
        Utf u; if (!u.open(h) || !u.rows) return false;
        u64 toc = u.get(0, "TocOffset").num, con = u.get(0, "ContentOffset").num, base = con ? std::min(toc, con) : toc;
        if (!toc) return false;
        Bytes t; if (!chunk(path, toc, t)) return false;
        Utf f; if (!f.open(t)) return false;
        int id = int(cpks.size()); cpks.push_back(path);
        for (u32 i = 0; i < f.rows; ++i) {
            std::string n = f.get(i, "FileName").str, dir = f.get(i, "DirName").str; if (!dir.empty()) n = dir + "/" + n;
            n = lower(n); ++names;
            // the character and effect files are most of the archives and this companion has no use for them
            if (n.compare(0, 8, "data/ui/") && n.compare(0, 9, "data/msg/") && n.compare(0, 12, "data/system/") && n.compare(0, 11, "data/quest/")) continue;
            files[n].push_back({id, f.get(i, "FileOffset").num + base, u32(f.get(i, "FileSize").num), u32(f.get(i, "ExtractSize").num)});
        }
        return true;
    }
    Bytes load(const Entry& e) const {
        Bytes b(e.size); if (e.size > (128u << 20) || !pull(cpks[size_t(e.cpk)], e.off, b.data(), b.size())) return {};
        Bytes o; return layla(b, e.full, o) ? o : b;
    }
    bool pull(const std::string& p, u64 off, u8* out, size_t n) const {
        for (size_t at = 0; at < n;) { size_t k = std::min<size_t>(n - at, 4u << 20), g = read(p, off + at, out + at, k); if (g != k) return false; at += k; }
        return true;
    }
    /// The best version of a file by `score` (0: not usable); newest archive first on a tie.
    Bytes best(const std::string& name, const std::function<u64(const Bytes&)>& score) const {
        auto it = files.find(lower(name)); Bytes r; u64 top = 0; if (it == files.end()) return r;
        for (const Entry& e : it->second) { Bytes b = load(e); u64 s = score(b); if (s && s >= top) { top = s; r = std::move(b); } }
        return r;
    }
  private:
    bool chunk(const std::string& path, u64 off, Bytes& t) const {   // "CPK " / "TOC ": tag, flags, size, table
        u8 h[16]; if (read(path, off, h, 16) != 16) return false;
        if (std::memcmp(h, "CPK ", 4) && std::memcmp(h, "TOC ", 4)) return false;
        u64 n = View(h, 16).q(8); if (n < 32 || n > (64u << 20)) return false;
        t.resize(size_t(n)); if (!pull(path, off + 16, t.data(), t.size())) return false;
        if (std::memcmp(t.data(), "@UTF", 4)) { u8 m = 0x5f; for (u8& c : t) { c ^= m; m = u8(m * 0x15); } }
        return !std::memcmp(t.data(), "@UTF", 4);
    }
};

// ---- text ------------------------------------------------------------------------------------------------------------------------------------------------
inline void put_utf8(std::string& s, u32 c) {
    if (c < 0x80) s += char(c);
    else if (c < 0x800) { s += char(0xc0 | c >> 6); s += char(0x80 | (c & 63)); }
    else if (c < 0x10000) { s += char(0xe0 | c >> 12); s += char(0x80 | (c >> 6 & 63)); s += char(0x80 | (c & 63)); }
    else { s += char(0xf0 | c >> 18); s += char(0x80 | (c >> 12 & 63)); s += char(0x80 | (c >> 6 & 63)); s += char(0x80 | (c & 63)); }
}
/// The game's texts carry HTML entities and, here and there, <tags>.
inline std::string plain(const std::string& in) {
    std::string o;
    for (size_t i = 0; i < in.size(); ++i) {
        if (in[i] == '&') {
            size_t e = in.find(';', i);
            if (e != std::string::npos && e - i <= 8) {
                std::string k = in.substr(i + 1, e - i - 1); u32 c = 0;
                if (k == "amp") c = '&'; else if (k == "apos") c = '\''; else if (k == "quot") c = '"'; else if (k == "lt") c = '<'; else if (k == "gt") c = '>'; else if (k == "nbsp") c = ' ';
                else if (k.size() > 1 && k[0] == '#') c = u32(std::strtoul(k.c_str() + (k[1] == 'x' ? 2 : 1), nullptr, k[1] == 'x' ? 16 : 10));
                if (c && c < 0x110000) { put_utf8(o, c); i = e; continue; }
            }
        }
        if (in[i] == '<') { size_t e = in.find('>', i); if (e != std::string::npos && e - i < 48) { i = e; continue; } }
        if (in[i] == '\n' || in[i] == '\r' || in[i] == '\t') { if (!o.empty() && o.back() != ' ') o += ' '; continue; }
        o += in[i];
    }
    while (!o.empty() && o.back() == ' ') o.pop_back();
    return o;
}
struct Msg {
    std::vector<std::string> names, texts; std::unordered_map<std::string, u32> by;
    static u64 count(const Bytes& b) { View v(b); return v.magic("#MSG") ? u64(v.w(8)) + 1 : 0; }
    bool open(const Bytes& b) {
        View v(b); if (!v.magic("#MSG")) return false;
        // how a letter is stored: 1 byte, 2 (the PC version) or 4 (the Switch version, where a few signs - line feed [ ] % * - still take 2)
        auto wide = [](u16 f) { int x = f >> 8 ? f >> 8 : f & 255; return x > 2 ? 2 : x; }; const int un = wide(v.h(4)), uv = wide(v.h(6)); u32 n = v.w(8), na = v.w(12), la = v.w(20); if (n > 200000 || !v.has(na, u64(n) * 16) || !v.has(la, u64(n) * 8)) return false;
        auto str = [&](u32 at, int wide) {
            if (!wide) return v.z(at, 4096);
            if (wide == 2) { std::string s; for (u64 o = at; v.has(o, 2) && s.size() < 8192;) { u32 c = v.h(o); if (!c) break; o += v.has(o, 4) && !v.h(o + 2) ? 4 : 2; put_utf8(s, c); } return s; }
            std::string s; for (u64 o = at; v.has(o, 2) && s.size() < 8192; o += 2) { u32 c = v.h(o); if (!c) break; if (c >= 0xd800 && c < 0xdc00) { u32 l = v.h(o + 2); if (l >= 0xdc00 && l < 0xe000) { c = 0x10000 + ((c - 0xd800) << 10) + (l - 0xdc00); o += 2; } } put_utf8(s, c); } return s; };
        for (u32 i = 0; i < n; ++i) {
            names.push_back(str(v.w(na + u64(i) * 16), un)); u32 k = v.w(la + u64(i) * 8), at = v.w(la + u64(i) * 8 + 4); std::string t;
            for (u32 j = 0; j < k && j < 16; ++j) { std::string s = str(v.w(at + u64(j) * 16), uv); if (!t.empty()) t += ' '; t += s; }
            texts.push_back(plain(t)); by.emplace(lower(names.back()), i);
        }
        return true;
    }
    std::string named(const std::string& n) const { auto i = by.find(lower(n)); return i == by.end() ? std::string() : texts[i->second]; }
    std::string at(u32 i) const { return i < texts.size() ? texts[i] : std::string(); }
};

// ---- tables ----------------------------------------------------------------------------------------------------------------------------------------------
struct Item { u16 id, stars, name, info; };
struct Idb {
    std::vector<Item> all; std::unordered_map<u32, u32> by;
    static u64 count(const Bytes& b) { View v(b); return v.magic("#IDB") ? u64(v.w(8)) + 1 : 0; }
    bool open(const Bytes& b) {
        View v(b); if (!v.magic("#IDB")) return false;
        u32 n = v.w(8), at = v.w(12); if (!n || at >= b.size()) return false;
        size_t len = (b.size() - at) / n; if (len < 0x20) return false;   // the record grew in 1.18 and 1.22: its size is what the file says it is
        for (u32 i = 0; i < n; ++i) { u64 o = at + u64(i) * len; all.push_back({v.h(o), v.h(o + 2), v.h(o + 4), v.h(o + 6)}); by.emplace(all.back().id, i); }
        return true;
    }
    const Item* find(u32 id) const { auto i = by.find(id); return i == by.end() ? nullptr : &all[i->second]; }
};
struct Chara { u32 id; std::string code; };
struct Cus {
    enum { Super, Ultimate, Evasive, Unknown, Blast, Awoken, Kinds };
    std::unordered_map<u32, u32> id2[Kinds];   // skill ID1 -> ID2 (what the texts and rewards go by)
    std::map<std::pair<u32, u32>, std::array<u16, 9>> sets;   // (character, costume) -> 4 supers, 2 ultimates, evasive, blast, awoken
    static u64 count(const Bytes& b) { View v(b); return v.magic("#CUS") ? u64(v.w(8)) + v.w(0x10) + v.w(0x14) + v.w(0x18) + v.w(0x24) + 1 : 0; }
    bool open(const Bytes& b) {
        View v(b); if (!v.magic("#CUS")) return false;
        u32 n = v.w(8), at = v.w(12); if (!v.has(at, u64(n) * 32)) return false;
        for (u32 i = 0; i < n; ++i) { u64 o = at + u64(i) * 32; std::array<u16, 9> s; for (int k = 0; k < 9; ++k) s[size_t(k)] = v.h(o + 8 + u64(k) * 2); sets.emplace(std::pair(v.w(o), v.w(o + 4)), s); }
        // the skill record: 0x44 bytes, 0x48 since 1.19 and maybe more later; the length is the one with which every type byte and first ID stay believable
        for (int k = 0; k < Kinds; ++k) {
            u32 c = v.w(0x10 + u64(k) * 4), a = v.w(0x28 + u64(k) * 4); if (!c || c > 20000) continue;
            u32 top = 0, len = 0;
            for (u32 l = 0x40; l <= 0x80; l += 4) { u32 good = 0; for (u32 i = 0; i < c; ++i) { u64 o = a + u64(i) * l; if (!v.has(o, l)) break; u8 x = v.b(o), y = v.b(o + 1); if ((std::isupper(x) || std::isdigit(x)) && (std::isupper(y) || std::isdigit(y)) && !v.b(o + 7)) ++good; } if (good > top) { top = good; len = l; } }
            if (len) for (u32 i = 0; i < c; ++i) { u64 o = a + u64(i) * len; if (!v.has(o, len)) break; id2[k].emplace(v.h(o + 8), v.h(o + 10)); }
        }
        return true;
    }
};
struct Reward { u32 type, id, when; bool skill; };
struct Quest { std::string code; u32 id{}; u16 time{}, stars{}; u32 level{}, xp{}, zeni{}; std::string title, outline; std::vector<std::pair<u16, u16>> foes; std::vector<Reward> gets; std::vector<std::string> chars; };
inline std::vector<Quest> quests(const Bytes& b) {
    std::vector<Quest> r; View v(b); if (!v.magic("#QXD")) return r;
    u32 n = v.w(8), at = v.w(12); if (n > 4096) return r;
    // 0x124 bytes since 1.21, 0x11C before: the second quest's name tells which
    u32 len = 0; for (u32 l : {0x124u, 0x11cu, 0x128u, 0x12cu, 0x130u}) { bool ok = n > 1; for (u32 i = 1; i < std::min(n, 6u) && ok; ++i) ok = v.b(at + u64(i) * l + 3) == '_' && v.w(at + u64(i) * l + 16) == i; if (ok) { len = l; break; } }
    if (!len) return r;
    const int x = len == 0x11c ? -8 : 0;
    for (u32 i = 0; i < n; ++i) {
        u64 o = at + u64(i) * len; if (!v.has(o, len)) break;
        Quest q; q.code = v.z(o, 16); q.id = v.w(o + 16); q.time = v.h(o + 0x68); q.stars = v.h(o + 0x6a); if (!x) q.level = v.w(o + 0x6c);
        q.xp = v.w(o + 0x80 + x); q.zeni = v.w(o + 0x8c + x);
        u32 nm = v.w(o + 0x20), mo = v.w(o + 0x24);
        for (u32 k = 0; k < nm && k < 16; ++k) { std::string s = v.z(mo + u64(k) * 32, 32), l = lower(s); if (ends(l, "_title")) q.title = s; else if (ends(l, "_outline")) q.outline = s; }
        for (int k = 0; k < 6; ++k) { u16 c = v.h(o + 0xcc + x + u64(k) * 6); if (c != 0xffff) q.foes.emplace_back(c, v.h(o + 0xce + x + u64(k) * 6)); }
        u32 ni = v.w(o + 0xa8 + x), io = v.w(o + 0xac + x), ns = v.w(o + 0xb0 + x), so = v.w(o + 0xb4 + x), nc = v.w(o + 0xb8 + x), co = v.w(o + 0xbc + x);
        for (u32 k = 0; k < ni && k < 64 && v.has(io + u64(k) * 32, 32); ++k) if (v.w(io + u64(k) * 32 + 16) != 2) q.gets.push_back({v.w(io + u64(k) * 32), v.w(io + u64(k) * 32 + 4), v.w(io + u64(k) * 32 + 8), false});
        for (u32 k = 0; k < ns && k < 64 && v.has(so + u64(k) * 20, 20); ++k) q.gets.push_back({v.w(so + u64(k) * 20), v.w(so + u64(k) * 20 + 4), v.w(so + u64(k) * 20 + 8), true});
        for (u32 k = 0; k < nc && k < 16 && v.has(co + u64(k) * 8, 8); ++k) q.chars.push_back(v.z(co + u64(k) * 8, 3));
        r.push_back(std::move(q));
    }
    return r;
}

// ---- textures --------------------------------------------------------------------------------------------------------------------------------------------
struct Image { int w{}, h{}; std::vector<u32> px; explicit operator bool() const { return !px.empty(); } };   // 0xAABBGGRR
struct Emb {
    struct Part { std::string name; u32 off, size; }; std::vector<Part> parts;
    static u64 count(const Bytes& b) { View v(b); return v.magic("#EMB") ? u64(v.w(12)) + 1 : 0; }
    bool open(View v) {
        if (!v.magic("#EMB")) return false;
        u32 n = v.w(12), t = v.w(24), nt = v.w(28); if (n > 20000 || !v.has(t, u64(n) * 8)) return false;
        for (u32 i = 0; i < n; ++i) { u32 a = t + i * 8; Part p; p.off = a + v.w(a); p.size = v.w(a + 4); if (nt) p.name = lower(v.z(v.w(nt + u64(i) * 4), 64)); parts.push_back(p); }
        return true;
    }
};
void block_bc(int kind, const u8* in, u32 out[16]);   // xv2_draw.h: BC1, 2, 3 and 7 blocks
/// The Switch's own texture file ("DFvN": a header and blocks, one describing the picture, one with its bytes in the GPU's order).
inline bool xtx(View v, Image& im) {
    u64 info = 0, data = 0, size = 0; for (u64 o = v.w(4), k = 0; k < 16 && v.has(o, 0x24) && !std::memcmp(v.p + o, "HBvN", 4); ++k) { u64 len = v.q(o + 8), at = o + v.q(o + 16); u32 t = v.w(o + 24); if (at < o || len > v.n || !v.has(at, len)) return false; if (t == 2 && !info && len >= 0x78) info = at; if (t == 3 && !data) { data = at; size = len; } o = at + len; if (info && data) break; }
    if (!info || !data) return false;
    const u32 w = v.w(info + 12), h = v.w(info + 16), f = v.w(info + 28); if (!w || !h || w > 4096 || h > 4096) return false;
    int kind = 0; if (f == 0x41 || f == 0x42 || f == 0x45 || f == 0x46) kind = 1; else if (f == 0x43 || f == 0x47) kind = 2; else if (f == 0x44 || f == 0x48) kind = 3; else if (f == 0x4d || f == 0x4e) kind = 7; else if (f == 0x25 || f == 0x38) kind = 32; else if (f == 1) kind = 8; else return false;
    const u32 bs = kind == 1 ? 8 : kind == 32 ? 4 : kind == 8 ? 1 : 16; const bool blocks = kind < 8; const u32 bw = blocks ? (w + 3) / 4 : w, bh = blocks ? (h + 3) / 4 : h, gobs = (bw * bs + 63) / 64;
    // the height of a block of GOBs: what the file says when the bytes agree, else the usual one for this height
    auto full = [&](u32 g) { return u64(gobs) * 64 * ((bh + 8 * g - 1) / (8 * g)) * 8 * g; };
    u32 g = v.w(info + 0x6c) & 7, G = g <= 5 ? 1u << g : 0; if (!G || full(G) > size) { G = 16; while (G > 1 && bh <= 8 * G / 2 + 8 * G / 6) G /= 2; while (G > 1 && full(G) > size) G /= 2; }
    if (full(G) > size) return false;
    auto at = [&](u32 x, u32 y) { u64 a = u64(y / (8 * G)) * gobs * G * 512 + u64(x / 64) * G * 512 + u64(y % (8 * G) / 8) * 512; x %= 64; y %= 8; return data + a + (x / 32) * 256 + (y / 2) * 64 + (x % 32 / 16) * 32 + (y % 2) * 16 + x % 16; };
    im.w = int(w); im.h = int(h); im.px.assign(size_t(w) * h, 0);
    for (u32 y = 0; y < bh; ++y) for (u32 x = 0; x < bw; ++x) {
        const u64 a = at(x * bs, y); if (!v.has(a, bs)) return false;
        if (kind == 32) im.px[size_t(y) * w + x] = v.w(a); else if (kind == 8) im.px[size_t(y) * w + x] = 0xff000000u | u32(v.b(a)) * 0x10101u;
        else { u32 o[16]; block_bc(kind, v.p + a, o); for (u32 j = 0; j < 16; ++j) { u32 X = x * 4 + j % 4, Y = y * 4 + j / 4; if (X < w && Y < h) im.px[size_t(Y) * w + X] = o[j]; } }
    }
    return true;
}
inline bool dds(View v, Image& im) {
    if (v.magic("DFvN")) return xtx(v, im);
    if (!v.magic("DDS ") || v.n < 128) return false;
    int h = int(v.w(12)), w = int(v.w(16)); if (w < 1 || h < 1 || w > 4096 || h > 4096) return false;
    u32 fl = v.w(80), cc = v.w(84), bits = v.w(88); size_t at = 128; int kind = 0;
    auto four = [&](const char* s) { return !std::memcmp(&cc, s, 4); };
    if (fl & 4) {
        if (four("DXT1")) kind = 1; else if (four("DXT3")) kind = 2; else if (four("DXT5")) kind = 3;
        else if (four("DX10")) { u32 f = v.w(128); at = 148; if (f >= 70 && f <= 72) kind = 1; else if (f >= 73 && f <= 75) kind = 2; else if (f >= 76 && f <= 78) kind = 3; else if (f >= 97 && f <= 99) kind = 7; else if (f == 28 || f == 29) kind = 32; }
        if (!kind) return false;
    } else if (bits == 32 || bits == 24 || bits == 16 || bits == 8) kind = 32; else return false;
    im.w = w; im.h = h; im.px.assign(size_t(w) * size_t(h), 0);
    if (kind == 32) {
        const u32 by = at == 128 ? bits / 8 : 4; if (!v.has(at, u64(w) * u64(h) * by)) return false;
        u32 m[4] = {v.w(92), v.w(96), v.w(100), v.w(104)}; if (!(fl & 1)) m[3] = 0;
        if (at != 128 || !m[0]) { m[0] = 0xff; m[1] = 0xff00; m[2] = 0xff0000; m[3] = 0xff000000; }
        for (size_t i = 0; i < im.px.size(); ++i) { u32 c = by == 4 ? v.w(at + i * 4) : 0, o = 0; for (u32 q = 0; by < 4 && q < by; ++q) c |= u32(v.b(at + i * by + q)) << (q * 8); for (int k = 0; k < 4; ++k) { u32 x = 255; if (m[k]) { x = (c & m[k]) >> __builtin_ctz(m[k]); if (u32 top = m[k] >> __builtin_ctz(m[k]); top != 255) x = u32(u64(x) * 255 / top); } else if (k && k < 3) x = o & 255; o |= (x & 255) << (k * 8); } im.px[i] = o; }
        return true;
    }
    const size_t bs = kind == 1 ? 8 : 16; const int bw = (w + 3) / 4, bh = (h + 3) / 4; if (!v.has(at, u64(bw) * u64(bh) * bs)) return false;
    for (int y = 0; y < bh; ++y) for (int x = 0; x < bw; ++x) { u32 o[16]; block_bc(kind, v.p + at + (size_t(y) * size_t(bw) + size_t(x)) * bs, o); for (int j = 0; j < 16; ++j) { int px = x * 4 + j % 4, py = y * 4 + j / 4; if (px < w && py < h) im.px[size_t(py) * size_t(w) + size_t(px)] = o[j]; } }
    return true;
}
} // namespace xv2
