// Peanuts Native for Linux: DRAGON BALL XENOVERSE 2's companion - what is told apart in the running game's memory, read only.
// Fighters: the public cheats of 1.13 to 1.17.01 all have a fighter's number at +0x40, health at +0xF8 (most +0xFC), ki at +0x104 (most +0x108) and stamina at +0x164 (most
// +0x168); in save version 41's game (0AACEE913887BAA0) all but the number are 8 further on. The way to it from the program's variables is another one in nearly every update, and the places can move a little, so an object is taken for a fighter by its looks:
// a class of the program at its start, and those values in that order somewhere around those places.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "xv2_save.h"
#include <cmath>
#include <tuple>
#include <fcntl.h>
#include <unistd.h>

namespace xv2 {
struct Kind {   // a class of objects that look like fighters: its table in the program, and where the values are
    u64 table{}; u32 hp{0xf8}, st{0x6c}, num{0x40};   // st: from hp
    bool operator<(const Kind& o) const { return std::tie(table, hp, st, num) < std::tie(o.table, o.hp, o.st, o.num); }
    bool operator==(const Kind&) const = default;
    /// How far it is from the places that are known. Values moved together are likelier than ones moved apart (which is also what a wrong guess four bytes off looks like).
    u32 off() const { auto d = [](u32 a, u32 b) { return a > b ? a - b : b - a; }; return std::min(d(hp, 0xf8), d(hp, 0x100)) + d(st, 0x6c) * 64 + (num == 0x40 ? 0 : 1); }
};
struct Fighter { u64 at{}; int number{}; float hp{}, hp_max{}, ki{}, ki_max{}, st{}, st_max{}; };
constexpr size_t FighterSize = 0x240;

inline bool in(float x, float lo, float hi) { return std::isfinite(x) && x >= lo && x <= hi; }
inline bool amount(float x, float hi) { return x == 0 || in(x, .001f, hi); }   // no number of a game: what a pointer or a counter looks like as one
/// The values at the start of v, as k has them; false when they cannot be a fighter's.
inline bool fighter(const View& v, const Kind& k, Fighter& f) {
    f.hp_max = v.f(k.hp + 4); if (!in(f.hp_max, 500, 5e7f)) return false;
    f.hp = v.f(k.hp); if (!amount(f.hp, f.hp_max)) return false;
    f.st_max = v.f(k.hp + k.st + 4); if (!in(f.st_max, 50, 20000)) return false;
    f.st = v.f(k.hp + k.st); f.ki = v.f(k.hp + 12); if (!amount(f.st, f.st_max * 1.01f) || !amount(f.ki, 20000)) return false;
    const u32 n = v.w(k.num); if (n >= 32) return false;
    f.number = int(n); f.ki_max = v.f(k.hp + 16); if (!in(f.ki_max, 100, 20000) || f.ki_max < f.ki) f.ki_max = 0;   // not known for sure to be the most ki, so only when it could be
    return true;
}
/// Every way the object at the start of v (FighterSize bytes) could be a fighter.
template <class F> void looks(const View& v, u64 table, F&& found) {
    for (u32 hp = 0x90; hp <= 0x1a0; hp += 4) {
        if (!in(v.f(hp + 4), 500, 5e7f)) continue;
        for (u32 st = 0x5c; st <= 0x7c; st += 4) {
            Kind k{table, hp, st, 0x40}; Fighter f; if (fighter(v, k, f)) found(k, f);
            if (hp - 0xb8 != 0x40 && hp >= 0xc0) { k.num = hp - 0xb8; if (fighter(v, k, f)) found(k, f); }   // moved along with the others
        }
    }
}

/// Which pages of this process are in RAM (/proc/self/pagemap): a search must not fetch the game's memory back from swap, nor make pages of memory the game never used.
class Resident {
    int fd{-1};
  public:
    /// here: a place in the game that has just been read. Where the game's addresses are not this process's own, nothing is known and all is read.
    void open(u64 here) { if (sysconf(_SC_PAGESIZE) != 4096) return; fd = ::open("/proc/self/pagemap", O_RDONLY | O_CLOEXEC); u16 m = 0; if (fd >= 0 && (!pages(here, 1, m) || !m)) { ::close(fd); fd = -1; } }
    ~Resident() { if (fd >= 0) ::close(fd); }
    Resident() = default; Resident(const Resident&) = delete; Resident& operator=(const Resident&) = delete;
    explicit operator bool() const { return fd >= 0; }
    /// One bit for each of n (up to 16) pages from at on; false when it cannot be told.
    bool pages(u64 at, u32 n, u16& mask) const { u64 e[16]; if (fd < 0 || n > 16 || pread(fd, e, n * 8, off_t(at / 4096 * 8)) != ssize_t(n * 8)) return false; mask = 0; for (u32 i = 0; i < n; ++i) if (e[i] >> 63) mask = u16(mask | 1u << i); return true; }
};

/// The save's looks in memory: a stretch of the first fighter's block (race, looks, name), found on 8-byte steps.
struct Needle {
    Bytes b; u64 from{}; size_t size{};   // from: where it is in the save; size: the whole save's
    static Needle of(const Bytes& raw, const Save& s) { Needle n; if (s.heroes.empty()) return n; const Hero& h = s.heroes[0]; n.from = 124976 + u64(h.slot) * 50888 + u64(s64(s.base)) + 24; const size_t l = 44 + std::min<size_t>(h.name.size(), 63) + 1; if (!View(raw).has(n.from, l)) return Needle{}; n.b.assign(raw.begin() + std::ptrdiff_t(n.from), raw.begin() + std::ptrdiff_t(n.from + l)); n.size = raw.size(); return n; }
    u64 first() const { return View(b).q(0); }
};
/// A save as it stands in memory: the same, perhaps without its first letters.
inline std::shared_ptr<Save> parse_live(Bytes& b) { if (b.size() < 0x200) return {}; std::memcpy(b.data(), "#SAV", 4); return parse(b); }
} // namespace xv2
