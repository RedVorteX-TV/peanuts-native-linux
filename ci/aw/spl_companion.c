// From Alpine 2.0.875 (github.com/AlpineBuilds/alpine-releases, dm/host/android/spl_companion.c); put into Splatoon Raiders' program by ci/aw/patch_raiders.py
// SPDX-License-Identifier: GPL-3.0-or-later
// Splatoon Raiders (update 65536): what the companion screen shows, read from the running game's own record of the player's progress: places raided, scrolls, compasses, relics, materials, shards,
// the ship and the gadgets. Read only, through plat_mem_read (a page that went away fails instead of faulting), and only while the companion asks. No function of the game is called and nothing of it
// is written. Where the fields are was read from this build's code (the game's note, "The companion").
#include "hle.h"
#include "dm.h"
#include "plat/plat.h"
#include <stdatomic.h>
#include <stdint.h>
#include <string.h>

static const char BUILD[] = "663c2e087a083f05307f229dfc4042d5";
enum { KEEPER = 0x4dfe5f8, RELICS = 0x41191b0, SCRAPS = 0x4118880, MATERIALS = 0x410e910, GADGETS = 0x410ec10, ROOMS = 0x411940c };   // in main: the pointer to what keeps the record; the hashes of the names of five lists, "Invalid" first
enum { N_RELIC = 37, N_SCRAP = 57, N_MATERIAL = 17, N_GADGET = 19, N_ROOM = 14 };

static _Atomic int looked;   // 1: this build's main was looked for
static uint64_t base(void) {
    static _Atomic uint64_t at;
    if (!atomic_load(&looked)) { const char *id = dm_main_build(); if (!id || !*id) return 0; if (!strcmp(id, BUILD)) for (int i = 0; i < g_nmod; i++) if (!strcmp(g_mod[i].name, "main")) atomic_store(&at, (uint64_t)(uintptr_t)g_mod[i].base); atomic_store(&looked, 1); }
    return atomic_load(&at);
}
static int rd(uint64_t a, void *out, size_t n) { return a >= 0x100000000ull && !plat_mem_read(a, out, n); }
static uint64_t ptr(uint64_t a) { uint64_t v = 0; return rd(a, &v, 8) && !(v & 7) ? v : 0; }
static uint32_t word(uint64_t a) { uint32_t v = 0; rd(a, &v, 4); return v; }
typedef struct { uint8_t *p; size_t n, cap; } out_t;
static void put(out_t *o, const void *v, size_t n) { if (o->n + n <= o->cap) memcpy(o->p + o->n, v, n); o->n += n; }
static void put32(out_t *o, uint32_t v) { put(o, &v, 4); }
static void set32(out_t *o, size_t at, uint32_t v) { if (at + 4 <= o->cap) memcpy(o->p + at, &v, 4); }

/** The game's sorted maps: {first node, free nodes, -, how many u32, room for u32}; a node: {left, right, level, key u32, what it holds}. Its nodes by key into at and key; below 0 when it changed meanwhile */
enum { MOST = 256 };
static int nodes(uint64_t map, uint64_t *at, uint32_t *key) {
    uint32_t c[2]; uint64_t root; if (!rd(map, &root, 8) || !rd(map + 0x18, c, 8) || c[0] > c[1] || c[0] > MOST) return -1; if (!c[0]) return 0;
    uint64_t wait[MOST]; int n = 0, w = 0; if (!root) return -1; wait[w++] = root;
    while (w) { struct { uint64_t left, right, level; uint32_t key, more; } x; uint64_t a = wait[--w]; if ((a & 7) || n == MOST || !rd(a, &x, sizeof x)) return -1; at[n] = a; key[n++] = x.key; if (x.left && w < MOST) wait[w++] = x.left; if (x.right && w < MOST) wait[w++] = x.right; }
    return n == (int)c[0] ? n : -1;
}
/** The hash of the name of value v of a list of the game's */
static uint32_t name(uint64_t list, int n, uint32_t v) { return v + 1 < (uint32_t)n ? word(list + 4ull * (v + 1)) : 0; }
/** The i-th of a ring of the game's: {what holds it, room for u32, first u32}, each of the size given */
static uint64_t ring(uint64_t a, uint32_t i, uint32_t each, uint32_t most) { uint64_t p = ptr(a); uint32_t c[2]; if (!p || !rd(a + 8, c, 8) || !c[0] || c[0] > most || c[1] >= c[0] || i >= c[0]) return 0; i += c[1]; if (i >= c[0]) i -= c[0]; return p + (uint64_t)each * i; }
/** Flags in a ring of bytes: bit i for the i-th */
static uint32_t flags(uint64_t a, uint32_t n) { uint64_t p = 0; uint32_t c[2], f = 0; uint8_t b[32]; if (!rd(a, &p, 8) || !p || !rd(a + 8, c, 8) || c[0] < n || c[0] > sizeof b || c[1] >= c[0] || !rd(p, b, c[0])) return 0; for (uint32_t i = 0; i < n; i++) f |= (uint32_t)(b[(i + c[1]) % c[0]] & 1) << i; return f; }

// "SPL1"; the player's level, shards, skill points, the ship's level, the place gone to last {name, difficulty 0 to 2} (u32); then lists, each its length (u32) and its entries:
// places {name u32, for the three difficulties u8 each: 1 been there, 2 cleared; then u8: 1 its opening was shown}; relics {name, level}; scrolls {name, 1 for found}; compasses {the challenge's number, 1 for found};
// materials {name, 1 for the rare kind, how many}; rooms of the ship {name}; gadgets {name}. All u32 where nothing is said; a name is the game's hash of it (MurmurHash3, 32 bits, seed 0).
// 0: nothing yet, or it changed while it was read; -1: another build, which is not read. One caller at a time (the companion's reader thread)
__attribute__((visibility("default"))) int nxhost_spl_live(uint8_t *buf, size_t cap) {
    uint64_t b = base(), k, r; if (!b) return atomic_load(&looked) ? -1 : 0; k = ptr(b + KEEPER); r = k ? ptr(k + 0x110) : 0; if (!r) return 0; uint64_t bag = ptr(r + 0x560), map = ptr(r + 0x568), ship = ptr(r + 0x1af8); if (!bag || !map || !ship) return 0;
    if (word(b + RELICS) != 0x7e3d1e46 || word(b + ROOMS) != 0x7e3d1e46) return -1;   // the lists are where they were
    static uint64_t at[MOST]; static uint32_t key[MOST]; out_t o = {buf, 0, cap}; int n; uint32_t lv = word(r + 0x140), deck = word(ship + 0x70); if (lv > 9999 || deck > 99) return 0;
    put(&o, "SPL1", 4); put32(&o, lv); put32(&o, word(bag + 0xe20d0)); put32(&o, word(r + 0x348)); put32(&o, deck); put32(&o, word(map + 0x4b86c)); put32(&o, word(map + 0x4b870));
    if ((n = nodes(map + 0x48, at, key)) < 0) return 0; put32(&o, (uint32_t)n);
    for (int i = 0; i < n; i++) {
        uint8_t f[4] = {0}; put32(&o, key[i]); for (uint32_t d = 0; d < 3; d++) { uint64_t p = ring(at[i] + 0x120, d, 0x120, 8); uint8_t been = 0; if (!p) continue; rd(p + 0x71, &been, 1); f[d] = (been & 1) | (flags(p + 0x78, 4) ? 2 : 0); }
        rd(at[i] + 0x498, &f[3], 1); f[3] &= 1; put(&o, f, 4);
    }
    if ((n = nodes(bag + 0xc9510, at, key)) < 0) return 0; put32(&o, (uint32_t)n); for (int i = 0; i < n; i++) { put32(&o, name(b + RELICS, N_RELIC, key[i])); put32(&o, word(at[i] + 0x90)); }
    if ((n = nodes(bag + 0xcaa90, at, key)) < 0) return 0; put32(&o, (uint32_t)n); for (int i = 0; i < n; i++) { put32(&o, name(b + SCRAPS, N_SCRAP, key[i])); put32(&o, word(at[i] + 0x90) & 1); }
    if ((n = nodes(bag + 0xccbf0, at, key)) < 0) return 0; put32(&o, (uint32_t)n); for (int i = 0; i < n; i++) { put32(&o, key[i]); put32(&o, word(at[i] + 0x94) & 1); }
    if ((n = nodes(bag + 0xd6410, at, key)) < 0) return 0; put32(&o, (uint32_t)n); for (int i = 0; i < n; i++) { put32(&o, name(b + MATERIALS, N_MATERIAL, key[i] / 10)); put32(&o, key[i] % 10); put32(&o, word(at[i] + 0x2d8)); }
    uint32_t open = flags(ship + 0x78, N_ROOM - 1), many = 0; size_t len = o.n; put32(&o, 0); for (uint32_t i = 0; i < N_ROOM - 1; i++) if (open >> i & 1) { put32(&o, name(b + ROOMS, N_ROOM, i)); many++; } set32(&o, len, many);
    if ((n = nodes(bag + 0x68498, at, key)) < 0) return 0; put32(&o, (uint32_t)n); for (int i = 0; i < n; i++) put32(&o, name(b + GADGETS, N_GADGET, key[i]));
    return o.n <= cap ? (int)o.n : 0;
}
