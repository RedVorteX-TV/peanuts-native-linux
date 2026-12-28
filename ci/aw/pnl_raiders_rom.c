// Peanuts Native for Linux: the files of the running game for Splatoon Raiders' companion (ci/aw/pnl_raiders.cpp): out of the copy the game runs from (DM_ROMFS: the build's
// package, its update over its base; or a folder), unpacked (zstd, with the game's own dictionaries of Pack/ZsDic.pack.zs). Nothing is written anywhere.
// ci/aw/patch_raiders.py builds it into that game's program.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "companion_image.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

// dm/third_party/zstd/zstddeclib.c
typedef struct ZSTD_DCtx_s ZSTD_DCtx;
unsigned long long ZSTD_getFrameContentSize(const void *src, size_t n);
unsigned ZSTD_isError(size_t r);
ZSTD_DCtx *ZSTD_createDCtx(void);
size_t ZSTD_freeDCtx(ZSTD_DCtx *c);
size_t ZSTD_decompress_usingDict(ZSTD_DCtx *c, void *dst, size_t cap, const void *src, size_t n, const void *dict, size_t dn);

static AwRtRomfs g_fs; static companion_image *g_img; static char g_dir[1024];
static uint8_t *g_zd; static size_t g_zdn;   // ZsDic.pack, unpacked
enum { DICTS = 16 }; static struct { uint32_t id; const uint8_t *p; size_t n; } g_dict[DICTS]; static int g_ndict, g_looked;

static uint16_t le16(const uint8_t *p) { uint16_t v; memcpy(&v, p, 2); return v; }
static uint32_t le32(const uint8_t *p) { uint32_t v; memcpy(&v, p, 4); return v; }

static int opened(void) {
    static int tried; const char *spec = getenv("DM_ROMFS"); struct stat st;
    if (g_img || *g_dir) return 1;
    if (tried || !spec || !*spec) return 0;
    tried = 1;
    if (!stat(spec, &st) && S_ISDIR(st.st_mode)) { snprintf(g_dir, sizeof g_dir, "%s", spec); return 1; }
    if (!(g_img = companion_image_open(spec))) { fprintf(stderr, "[companion] Splatoon Raiders: the game's files are not readable from %s\n", spec); return 0; }
    companion_image_provider(g_img, &g_fs); return 1;
}
static uint8_t *raw(const char *path, size_t *n) {
    enum { MOST = 1 << 30 }; uint8_t *b = NULL; *n = 0;
    if (*g_dir) {
        char p[1400]; snprintf(p, sizeof p, "%s/%s", g_dir, path); FILE *f = fopen(p, "rb"); if (!f) return NULL;
        fseek(f, 0, SEEK_END); long z = ftell(f); rewind(f); if (z > 0 && z < MOST && (b = malloc((size_t)z)) && fread(b, 1, (size_t)z, f) != (size_t)z) { free(b); b = NULL; }
        fclose(f); if (b) *n = (size_t)z;
        return b;
    }
    uint64_t z = 0; int h = g_fs.open(g_fs.user, path, &z); if (h < 0) return NULL;
    if (z > 0 && z < MOST && (b = malloc((size_t)z))) {
        uint64_t at = 0; while (at < z) { int64_t k = g_fs.read(g_fs.user, h, at, b + at, z - at); if (k <= 0) break; at += (uint64_t)k; }
        if (at < z) { free(b); b = NULL; } else *n = (size_t)z;
    }
    g_fs.close(g_fs.user, h); return b;
}
// A zstd frame's dictionary, 0 for none
static uint32_t dict_of(const uint8_t *b, size_t n) {
    if (n < 6) return 0;
    static const uint8_t len[4] = {0, 1, 2, 4}; uint8_t d = b[4]; size_t at = 5 + !(d & 0x20), k = len[d & 3]; uint32_t v = 0; if (at + k > n) return 0;
    for (size_t i = 0; i < k; i++) v |= (uint32_t)b[at + i] << (8 * i);
    return v;
}
static uint8_t *unzip(uint8_t *b, size_t *n) {   // takes b
    if (*n < 12 || le32(b) != 0xFD2FB528u) return b;
    unsigned long long z = ZSTD_getFrameContentSize(b, *n); uint8_t *o = NULL; const void *d = NULL; size_t dn = 0; uint32_t id = dict_of(b, *n);
    if (id) for (int i = 0; i < g_ndict; i++) if (g_dict[i].id == id) { d = g_dict[i].p; dn = g_dict[i].n; }
    if (z && z < (1ull << 30) && (!id || d) && (o = malloc((size_t)z))) {
        ZSTD_DCtx *c = ZSTD_createDCtx(); size_t r = c ? ZSTD_decompress_usingDict(c, o, (size_t)z, b, *n, d, dn) : 0; if (c) ZSTD_freeDCtx(c);
        if (!c || ZSTD_isError(r) || r != z) { free(o); o = NULL; }
    }
    free(b); *n = o ? (size_t)z : 0; return o;
}
static void dicts(void) {   // an archive (SARC) of zstd dictionaries, each with its number at 4
    if (g_looked) return;
    g_looked = 1; g_zd = raw("Pack/ZsDic.pack.zs", &g_zdn); if (g_zd) g_zd = unzip(g_zd, &g_zdn);
    if (!g_zd || g_zdn < 0x28 || memcmp(g_zd, "SARC", 4)) return;
    uint32_t at = le16(g_zd + 4), data = le32(g_zd + 12); if ((size_t)at + 12 > g_zdn) return;
    uint32_t cnt = le16(g_zd + at + 6);
    for (uint32_t i = 0; i < cnt && g_ndict < DICTS && (size_t)at + 12 + 16 * (i + 1) <= g_zdn; i++) {
        const uint8_t *e = g_zd + at + 12 + 16 * i; uint64_t s = (uint64_t)data + le32(e + 8), z = (uint64_t)data + le32(e + 12);
        if (z <= g_zdn && s + 8 < z && le32(g_zd + s) == 0xEC30A437u) { g_dict[g_ndict].id = le32(g_zd + s + 4); g_dict[g_ndict].p = g_zd + s; g_dict[g_ndict++].n = (size_t)(z - s); }
    }
}
// The file, whole and unpacked (malloc'd), or NULL. One caller at a time (the companion's reader thread)
uint8_t *pnl_raiders_read(const char *path, size_t *n) {
    *n = 0; if (!opened()) return NULL;
    dicts(); uint8_t *b = raw(path, n); return b ? unzip(b, n) : NULL;
}
