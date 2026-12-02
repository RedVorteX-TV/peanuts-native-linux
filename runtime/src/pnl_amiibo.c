// Peanuts Native for Linux: the amiibo stand from the in-game menu (what the Android app's AmiiboStand and AmiiboTag do): the player's own amiibo, kept by
// the launcher under <data>/amiibo/own/<ID>-<UID>/ (tag.txt; the host writes area-<access>.bin, .title and common.txt there), described for the host's
// stand (dm/peanuts/peanuts_amiibo.c nxhost_peanuts_amiibo_place) with the owner's Mii (the first of DM_MII_DB, else a default Mii) and placed.
// Only for a game started with PN_AMIIBO=1 (the launcher's amiibo switch); PNL_AMIIBO_DIR is the amiibo folder, PNL_AMIIBO_DB the AmiiboAPI table.
//
// SPDX-License-Identifier: GPL-3.0-or-later
#include "pnl_amiibo.h"
#include <dirent.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <time.h>

int nxhost_peanuts_amiibo_place(const char *desc);
void nxhost_peanuts_amiibo_remove(void);
size_t nxhost_peanuts_amiibo_status(char *out, size_t cap);

static pnl_amiibo g_list[PNL_AMIIBO_MAX];
static int g_n = -1;

int pnl_amiibo_enabled(void) { const char *e = getenv("PN_AMIIBO"); return e && *e == '1' && getenv("PNL_AMIIBO_DIR"); }

static int prop(const char *path, const char *key, char *out, size_t cap) {
    FILE *f = fopen(path, "r"); if (!f) return 0;
    char line[512]; size_t kl = strlen(key); int ok = 0;
    while (fgets(line, sizeof line, f)) {
        if (!strncmp(line, key, kl) && line[kl] == '=') {
            char *v = line + kl + 1; v[strcspn(v, "\r\n")] = 0; snprintf(out, cap, "%s", v); ok = 1; break;
        }
    }
    fclose(f); return ok;
}

// AmiiboAPI's name of an ID ("Link - Archer"), from the table's "A <id> <name>" rows
static void db_name(const char *id, char *out, size_t cap) {
    snprintf(out, cap, "amiibo %.8s %.8s", id, id + 8);
    const char *p = getenv("PNL_AMIIBO_DB"); FILE *f = p ? fopen(p, "r") : NULL; if (!f) return;
    char line[512];
    while (fgets(line, sizeof line, f)) {
        if (line[0] != 'A' || line[1] != '\t' || strncasecmp(line + 2, id, 16) || line[18] != '\t') continue;
        char *n = line + 19; n[strcspn(n, "\r\n")] = 0; snprintf(out, cap, "%s", n); break;
    }
    fclose(f);
}
// "Link - Archer" → "Link (Archer)"; the nickname: the character's name, at most 10 characters
static void title_of(const char *name, char *out, size_t cap) {
    const char *d = strstr(name, " - ");
    if (!d) { snprintf(out, cap, "%s", name); return; }
    snprintf(out, cap, "%.*s (%s)", (int)(d - name), name, d + 3);
}
static void nick_of(const char *name, char *out, size_t cap) {
    const char *d = strstr(name, " - "); size_t n = d ? (size_t)(d - name) : strlen(name);
    size_t chars = 0, i = 0;
    for (; i < n; i++) { if (((unsigned char)name[i] & 0xc0) != 0x80) { if (chars == 10) break; chars++; } }
    while (i > 0 && name[i - 1] == ' ') i--;
    if (i >= cap) i = cap - 1;
    memcpy(out, name, i); out[i] = 0;
}

static int by_title(const void *a, const void *b) { return strcasecmp(((const pnl_amiibo *)a)->title, ((const pnl_amiibo *)b)->title); }

int pnl_amiibo_list(const pnl_amiibo **out) {
    if (g_n < 0) {
        g_n = 0;
        const char *root = getenv("PNL_AMIIBO_DIR"); char own[700];
        snprintf(own, sizeof own, "%s/own", root ? root : ".");
        DIR *d = opendir(own);
        if (d) {
            struct dirent *e;
            while ((e = readdir(d)) && g_n < PNL_AMIIBO_MAX) {
                if (e->d_name[0] == '.') continue;
                pnl_amiibo *a = &g_list[g_n]; memset(a, 0, sizeof *a);
                snprintf(a->dir, sizeof a->dir, "%s/%s", own, e->d_name);
                char tag[800]; snprintf(tag, sizeof tag, "%s/tag.txt", a->dir);
                if (!prop(tag, "id", a->id, sizeof a->id) || !prop(tag, "uid", a->uid, sizeof a->uid) || strlen(a->id) != 16 || strlen(a->uid) != 14) continue;
                snprintf(a->key, sizeof a->key, "%s", e->d_name);
                char added[32] = ""; if (prop(tag, "added", added, sizeof added)) a->added_ms = strtoll(added, NULL, 10);
                char name[160]; db_name(a->id, name, sizeof name);
                title_of(name, a->title, sizeof a->title); nick_of(name, a->nick, sizeof a->nick);
                g_n++;
            }
            closedir(d);
        }
        qsort(g_list, (size_t)g_n, sizeof g_list[0], by_title);
    }
    *out = g_list; return g_n;
}

static void day(long long ms, char *out, size_t cap) {
    time_t t = ms > 0 ? (time_t)(ms / 1000) : time(NULL); struct tm tm; localtime_r(&t, &tm);
    strftime(out, cap, "%Y-%m-%d", &tm);
}

// The owner's Mii: the first of the player's Miis (DM_MII_DB: "PNMII1\0\0", a count, 0x58-byte CharInfo records), else the console's first default Mii
// MiiStore.FIELDS' CharInfo offsets, in its order, and the values of its DEFAULTS[0]
static const unsigned char k_off[46] = {40, 39, 41, 42, 45, 46, 47, 48, 49, 50, 51, 52, 53, 54, 55, 56, 57, 58, 59, 60, 61, 62, 63, 64, 65, 66, 67, 68, 69, 70, 71, 72, 73,
                                        75, 74, 76, 77, 78, 79, 80, 81, 82, 83, 84, 85, 86};
static const unsigned char k_def0[46] = {0, 4, 64, 64, 0, 4, 0, 0, 68, 8, 0, 2, 8, 4, 3, 4, 2, 12, 6, 8, 4, 3, 6, 2, 10, 1, 4, 9, 23, 19, 4, 3, 13, 0, 8, 0, 4, 10, 0, 8, 4, 10, 0, 4, 2, 20};
static void owner_mii(unsigned char mii[0x58]) {
    static const unsigned char id[16] = {0x50, 0x4e, 0x4c, 0x6d, 0x69, 0x69, 0x40, 0x00, 0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01};
    memset(mii, 0, 0x58); memcpy(mii, id, 16);
    const char *nm = "Player"; for (int i = 0; nm[i]; i++) mii[16 + 2 * i] = (unsigned char)nm[i];
    for (int i = 0; i < 46; i++) mii[k_off[i]] = k_def0[i];
    const char *p = getenv("DM_MII_DB"); FILE *f = p ? fopen(p, "rb") : NULL; if (!f) return;
    unsigned char h[12];
    if (fread(h, 1, 12, f) == 12 && !memcmp(h, "PNMII1", 6) && (h[8] | h[9] << 8 | h[10] << 16 | (unsigned)h[11] << 24) > 0) {
        unsigned char m[0x58]; if (fread(m, 1, 0x58, f) == 0x58) memcpy(mii, m, 0x58);
    }
    fclose(f);
}

static void hex(const unsigned char *b, size_t n, char *out) { static const char d[] = "0123456789abcdef"; for (size_t i = 0; i < n; i++) { out[2 * i] = d[b[i] >> 4]; out[2 * i + 1] = d[b[i] & 15]; } out[2 * n] = 0; }

int pnl_amiibo_place(int i) {
    const pnl_amiibo *l; int n = pnl_amiibo_list(&l);
    if (i < 0 || i >= n) return 0;
    const pnl_amiibo *a = &l[i];
    size_t cap = 64 * 1024; char *d = malloc(cap); if (!d) return 0;
    unsigned char mii[0x58]; owner_mii(mii); char miih[0x58 * 2 + 1]; hex(mii, 0x58, miih);
    char created[16], today[16], c[800], writes[16] = "0", written[32] = "";
    day(a->added_ms, created, sizeof created); day(0, today, sizeof today);
    snprintf(c, sizeof c, "%s/common.txt", a->dir); prop(c, "writes", writes, sizeof writes); prop(c, "written", written, sizeof written);
    const char *tid = getenv("PNL_TITLE_ID");
    size_t o = (size_t)snprintf(d, cap, "key=%s\nid=%s\nuid=%s\nname=%s\nmii=%s\ncreated=%s\nwrites=%s\n%s%s%stoday=%s\ndir=%s\ntitle=%s\n", a->key, a->id, a->uid, a->nick, miih,
                                created, writes, *written ? "written=" : "", written, *written ? "\n" : "", today, a->dir, tid ? tid : "");
    // the games' data kept for it: area-<access>.bin, at most 0xd8 bytes each
    DIR *dd = opendir(a->dir);
    if (dd) {
        struct dirent *e;
        while ((e = readdir(dd))) {
            if (strncmp(e->d_name, "area-", 5) || strlen(e->d_name) != 17 || strcmp(e->d_name + 13, ".bin")) continue;
            char p[900]; snprintf(p, sizeof p, "%s/%s", a->dir, e->d_name);
            FILE *f = fopen(p, "rb"); if (!f) continue;
            unsigned char b[0xd8 + 1]; size_t k = fread(b, 1, sizeof b, f); fclose(f);
            if (k == 0 || k > 0xd8 || o + 16 + 2 * k > cap) continue;
            char bh[0xd8 * 2 + 1]; hex(b, k, bh);
            o += (size_t)snprintf(d + o, cap - o, "area=%.8s:%s\n", e->d_name + 5, bh);
        }
        closedir(dd);
    }
    int r = nxhost_peanuts_amiibo_place(d);
    fprintf(stderr, "[peanuts-run] amiibo: %s %s\n", a->title, r == 1 ? "placed (the game found it)" : r == 2 ? "placed (found when the game looks)" : "refused");
    free(d);
    return r;
}

void pnl_amiibo_remove(void) { nxhost_peanuts_amiibo_remove(); fprintf(stderr, "[peanuts-run] amiibo: taken off the stand\n"); }

int pnl_amiibo_status(int *searching, char *on, size_t cap) {
    char b[512] = ""; nxhost_peanuts_amiibo_status(b, sizeof b);
    int st = 0; const char *p = strstr(b, "state="); if (p) st = atoi(p + 6);
    if (searching) *searching = st == 1;
    if (on) {
        on[0] = 0; const char *k = strstr(b, "\non="); if (!k) k = strstr(b, "\nready=");
        if (k) { k = strchr(k, '=') + 1; size_t n = strcspn(k, "\n"); if (n) {
            const pnl_amiibo *l; int cnt = pnl_amiibo_list(&l);
            for (int i = 0; i < cnt; i++) if (strlen(l[i].key) == n && !strncmp(l[i].key, k, n)) { snprintf(on, cap, "%s", l[i].title); break; }
        } }
    }
    return st;
}
