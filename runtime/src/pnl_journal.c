// What the launcher shows as "Where you left off" (launcher/src/journal.cpp), measured while the game runs: its frame rate, heat and battery over the session, its last
// picture (taken as the in-game menu opens, without the menu) and a picture at each save, for the save timeline. All of it goes into $PNL_JOURNAL_DIR, a folder of the
// launcher's: session.tsv, last.png and save.png. Unset: nothing is measured
// SPDX-License-Identifier: GPL-3.0-or-later
#include "pnl_menu.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

int nxhost_fps(float *out, int n);
__attribute__((weak)) void dm_gfx_shot_at(long k, const char *path);
__attribute__((weak)) uint64_t dm_fs_commit_count(void);

#define MAXS 43200   // a value a second, 12 hours
static struct {
    int ready, on; const char *dir; uint8_t *fps; int n; uint64_t sec_t, file_t, vit_t, start; float temp; int b0, b1, plugged;
    char want[8]; uint64_t want_until, save_t, save_due; uint64_t commits;   // want: the picture asked for, "last" or "save"
} J = {.b0 = -1, .b1 = -1};

static void path_of(char *o, size_t n, const char *name) { snprintf(o, n, "%s/%s", J.dir, name); }
static int whole(const char *p) {   // a PNG whose last chunk is written
    unsigned char b[12]; FILE *f = fopen(p, "rbe"); if (!f) return 0;
    int ok = fseek(f, -12, SEEK_END) == 0 && fread(b, 1, 12, f) == 12 && !memcmp(b + 4, "IEND", 4); fclose(f); return ok;
}
static void shot(const char *what, uint64_t now) {
    if (!J.on || J.want[0] || !dm_gfx_shot_at || pnl_menu_shot_busy()) return;
    snprintf(J.want, sizeof J.want, "%s", what); J.want_until = now + 6000;
    char p[1200]; path_of(p, sizeof p, "new.png"); unlink(p); dm_gfx_shot_at(0, p);
}
static void shot_poll(uint64_t now) {
    if (!J.want[0]) return;
    char p[1200], q[1200], nm[16]; path_of(p, sizeof p, "new.png");
    if (whole(p)) { snprintf(nm, sizeof nm, "%s.png", J.want); path_of(q, sizeof q, nm); rename(p, q); J.want[0] = 0; }
    else if (now > J.want_until) { unlink(p); J.want[0] = 0; }
}
static int cmp(const void *a, const void *b) { return *(const uint8_t *)a - *(const uint8_t *)b; }
static void write_out(uint64_t now) {
    if (!J.n) return;
    uint8_t *s = malloc((size_t)J.n); if (!s) return;
    memcpy(s, J.fps, (size_t)J.n); qsort(s, (size_t)J.n, 1, cmp);
    int k = J.n / 100; if (k < 1) k = 1;
    double low = 0, sum = 0; for (int i = 0; i < k; i++) low += s[i]; for (int i = 0; i < J.n; i++) sum += s[i];
    int mid = s[J.n / 2], dips = 0; for (int i = 0, in = 0; i < J.n; i++) { int d = J.fps[i] < mid * 7 / 10; if (d && !in) dips++; in = d; }   // times it fell well under its usual rate
    free(s);
    char p[1200], q[1200]; path_of(p, sizeof p, "session.new"); path_of(q, sizeof q, "session.tsv");
    FILE *f = fopen(p, "we"); if (!f) return;
    fprintf(f, "seconds\t%llu\navg\t%.1f\nlow\t%.1f\nusual\t%d\ndips\t%d\ntemp\t%.0f\nbattery\t%d\t%d\t%d\nline\t", (unsigned long long)((now - J.start) / 1000), sum / J.n, low / k, mid, dips, J.temp, J.b0, J.b1, J.plugged);
    int pts = J.n < 240 ? J.n : 240;   // the whole session in at most 240 points, each the lowest of its stretch: a dip stays visible
    for (int i = 0; i < pts; i++) { int a = (int)((long long)J.n * i / pts), b = (int)((long long)J.n * (i + 1) / pts), m = 255; for (int x = a; x < b; x++) if (J.fps[x] < m) m = J.fps[x]; fprintf(f, "%s%d", i ? "," : "", m); }
    fputc('\n', f); int bad = ferror(f); if (fclose(f) || bad) unlink(p); else rename(p, q);
}
void pnl_journal_menu(uint64_t now) { shot("last", now); }
void pnl_journal_tick(uint64_t now, int menu_open) {
    if (!J.ready) {
        J.ready = 1; J.dir = getenv("PNL_JOURNAL_DIR"); if (!J.dir || !*J.dir) return;
        J.fps = malloc(MAXS); J.on = J.fps != NULL; J.start = now; if (dm_fs_commit_count) J.commits = dm_fs_commit_count();
    }
    if (!J.on) return;
    shot_poll(now);
    // A save: its picture 1.5 s later (games show their saving icon over a scene, not over the black of a change), at most one in 3 minutes, as the launcher copies saves
    if (dm_fs_commit_count) { uint64_t c = dm_fs_commit_count(); if (c != J.commits) { J.commits = c; if (!J.save_due && (!J.save_t || now - J.save_t > 170000)) J.save_due = now + 1500; } }
    if (J.save_due && now >= J.save_due && !menu_open) { J.save_due = 0; J.save_t = now; shot("save", now); }
    if (now - J.sec_t < 1000) return;
    J.sec_t = now;
    float v[1] = {0}; int fresh = nxhost_fps(v, 1);
    if (fresh && !menu_open && v[0] >= 1 && J.n < MAXS) J.fps[J.n++] = v[0] > 250 ? 250 : (uint8_t)(v[0] + .5f);
    if (!J.vit_t || now - J.vit_t > 15000) {
        J.vit_t = now; int b = -1, c = 0; float t = 0; pnl_vitals(&b, &c, &t); if (t > J.temp) J.temp = t; if (b >= 0) { if (J.b0 < 0) J.b0 = b; J.b1 = b; } if (c) J.plugged = 1;
    }
    if (now - J.file_t > 30000) { J.file_t = now; write_out(now); }
}
void pnl_journal_end(uint64_t now) { if (J.on) { shot_poll(now); write_out(now); } }
