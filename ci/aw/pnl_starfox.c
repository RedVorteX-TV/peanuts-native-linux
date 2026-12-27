// Peanuts Native for Linux: Star Fox's companion on the bottom screen (Switch 2, 0400E88025B1A000), after what Star Fox 64 3D had on its lower screen: a mission's
// briefing and ways out while it runs, the Lylat map with the run's route, each mission's hits and who came back, medals, Challenge Mode's goals and past runs.
// It follows the game through the game's own log (dm/host/game_area.h: levels, results screens, the way to the next mission); none of the game's memory is read, so
// hits, wingmates and goals are the player's to enter.
//
// The rules, stage texts, goals and layout follow Alpine's StarFoxCompanionView, StarFoxLog and StarFoxGoals (github.com/AlpineBuilds/alpine-releases, MIT, Copyright (c)
// 2026 seedds, Swap2-Native contributors); the drawing is this port's own. Fonts: Exo 2 and Barlow Semi Condensed (SIL OFL 1.1).
// ci/aw/patch_starfox.py puts it into Asterwake's linux/shim; ci/aw/pnl_aw_stats.c shows it. Its test: ci/aw/test_starfox.sh.
//   PNL_STARFOX_SAVE=<file>   where runs, medals and goals are kept
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <ctype.h>
#include <math.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "pnl_stb_truetype.h"
#pragma GCC diagnostic pop

int pn_ft_read(float *out_ms, int n);                                  // ci/aw/pnl_aw_stats.c: the newest frame times
void nxhost_game_area(char *buf, size_t n) __attribute__((weak));      // dm/host/hle_sdk16.c (ci/aw/patch_starfox.py)

// ================================================== the game: stages, runs ==================================================
enum { EASY, MEDIUM, HARD };
enum { ACCOMPLISHED, COMPLETE, WARP };
enum { NORMAL, EXPERT, EASY_MODE };
enum { NS = 16, KEEP = 40, MAXM = 12 };
typedef struct { int to, end; const char *how; } way_t;
typedef struct { const char *name; int col, lane; float row; int hits; uint32_t color; const char *tip; way_t w[3]; } stage_t;
enum { CORNERIA, SECTOR_Y, METEO, AQUAS, KATINA, FICHINA, ZONESS, SOLAR, SECTOR_X, SECTOR_Z, MACBETH, TITANIA, AREA_6, BOLSE, VENOM_2, VENOM };
#define NOWAY {-1, 0, NULL}
static const stage_t ST[NS] = {
    {"Corneria", 0, MEDIUM, .5f, 150, 0x3FA7D6, "About 70 hits by the checkpoint keeps the medal in reach. One charged shot into a group scores extra.",
     {{SECTOR_Y, ACCOMPLISHED, "Save Falco, fly through all 7 stone arches, follow him behind the waterfall and beat the Attack Carrier."}, {METEO, COMPLETE, "Beat Granga on the normal path."}, NOWAY}},
    {"Sector Y", 1, HARD, .2f, 150, 0x59C28B, "Shogun Troopers and the ships that cross your path fill the count. Save bombs for the big groups.",
     {{AQUAS, ACCOMPLISHED, "Finish with 100 hits or more."}, {KATINA, COMPLETE, "Finish with fewer than 100 hits."}, NOWAY}},
    {"Meteo", 1, EASY, .8f, 200, 0xB08968, "Most of the hits are in the second half, and the energy anomalies lead into its busiest part.",
     {{KATINA, WARP, "Fly through all 7 energy anomalies."}, {FICHINA, COMPLETE, "Beat the Meteo Crusher."}, NOWAY}},
    {"Aquas", 2, HARD, .1f, 150, 0x2F6FED, "One way out. Clams, squid and shells all count on the way down to Bacoon.", {{ZONESS, COMPLETE, "Beat Bacoon."}, NOWAY, NOWAY}},
    {"Katina", 2, MEDIUM, .5f, 150, 0xD9A441, "Keep on the Invader IIs while the Saucerer closes in, and mind the friendly fighters in the crowd.",
     {{SOLAR, ACCOMPLISHED, "Destroy the Saucerer before time runs out."}, {SECTOR_X, COMPLETE, "Time runs out and the base is lost."}, NOWAY}},
    {"Fichina", 2, EASY, .9f, 50, 0xBFE3F2, "The lowest medal goal there is. Star Wolf arrives with a clock running.",
     {{SOLAR, ACCOMPLISHED, "Beat all of Star Wolf before time runs out."}, {SECTOR_X, COMPLETE, "Time runs out first."}, NOWAY}},
    {"Zoness", 3, HARD, .1f, 250, 0x6BA368, "One of the hardest medals. A single sighting closes the way to Sector Z, so take each radar buoy from far off.",
     {{SECTOR_Z, ACCOMPLISHED, "Destroy all 36 radar buoys without being spotted."}, {MACBETH, COMPLETE, "A buoy spots you."}, NOWAY}},
    {"Solar", 3, MEDIUM, .5f, 100, 0xF9703E, "One way out. Bombs break up the plasma waves. Vulcain waits at the end.", {{MACBETH, COMPLETE, "Beat Vulcain."}, NOWAY, NOWAY}},
    {"Sector X", 3, EASY, .9f, 150, 0x8E7CC3, "The right-hand path has more to shoot. Bring Spyborg down fast, before it reaches Slippy.",
     {{SECTOR_Z, WARP, "Shoot open and fly through all 4 warp gates."}, {MACBETH, ACCOMPLISHED, "Beat Spyborg before it takes Slippy down."}, {TITANIA, COMPLETE, "Spyborg takes Slippy down: you go after him."}}},
    {"Sector Z", 4, HARD, .1f, 100, 0x5FD0C5, "The Copperheads are worth a lot each. What Katt shoots down does not count for you.",
     {{AREA_6, ACCOMPLISHED, "Destroy all 6 Copperhead missiles before one hits the Great Fox."}, {BOLSE, COMPLETE, "The Great Fox takes a hit."}, NOWAY}},
    {"Macbeth", 4, MEDIUM, .5f, 150, 0xA3704C, "About 100 hits before the train's last stretch is a good pace. The rail switch ends the fight at once.",
     {{AREA_6, ACCOMPLISHED, "Shoot all 8 rail locks, then the rail switch."}, {BOLSE, COMPLETE, "Beat the boss without the switch."}, NOWAY}},
    {"Titania", 4, EASY, .9f, 150, 0xE07A5F, "One way out. Everything living in the desert counts. Goras has Slippy, so mind your aim.", {{BOLSE, COMPLETE, "Beat Goras."}, NOWAY, NOWAY}},
    {"Area 6", 5, HARD, .2f, 300, 0x7B8CDE, "The highest goal of all. Arrive with bombs and spend them on the first minefield. The missiles that chase you count too.",
     {{VENOM_2, COMPLETE, "Beat Gorgon."}, NOWAY, NOWAY}},
    {"Bolse", 5, EASY, .8f, 150, 0x8D99AE, "One way out. Six energy towers first, then the Core.", {{VENOM, COMPLETE, "Destroy the Core."}, NOWAY, NOWAY}},
    {"Venom 2", 6, HARD, .2f, 200, 0xB5179E, "Shoot down all four of Star Wolf yourself, each one is worth 50. The true ending is behind them.", {NOWAY, NOWAY, NOWAY}},
    {"Venom", 6, EASY, .8f, 200, 0x6A994E, "The normal ending. The true one is through Area 6.", {NOWAY, NOWAY, NOWAY}},
};
// Challenge Mode: each stage's goals, six on Normal, then six on Expert
static const char *const GOAL[NS][12] = {
#include "pnl_starfox_goals.h"
};
typedef struct { int stage, hits, next; uint8_t back[3]; } mission_t;   // hits -1: not reported; next -1: the game has not said
typedef struct { long long at; int mode, n; mission_t m[MAXM]; } run_t;

static struct {
    run_t run[KEEP]; int nrun;
    int mode; unsigned medal[2]; uint16_t goals[NS];
    unsigned seen; int area, clocked; double since;   // area: a stage, -1 none; clocked: the stage the mission clock runs for
} G;

static run_t *run_now(void) { return G.nrun ? &G.run[G.nrun - 1] : NULL; }
static mission_t *run_last(run_t *r) { return r && r->n ? &r->m[r->n - 1] : NULL; }
static mission_t *run_of(run_t *r, int s) { for (int i = 0; r && i < r->n; i++) if (r->m[i].stage == s) return &r->m[i]; return NULL; }
static int run_total(const run_t *r) { int n = 0; for (int i = 0; r && i < r->n; i++) if (r->m[i].hits > 0) n += r->m[i].hits; return n; }
static int m_medal(const mission_t *m) { return m->hits >= ST[m->stage].hits && m->back[0] && m->back[1] && m->back[2]; }
static int log_record(void) { int n = 0; for (int i = 0; i < G.nrun; i++) { int t = run_total(&G.run[i]); if (t > n) n = t; } return n; }
static int log_best(int s, int mode) { int n = -1; for (int i = 0; i < G.nrun; i++) if (G.run[i].mode == mode) for (int k = 0; k < G.run[i].n; k++) if (G.run[i].m[k].stage == s && G.run[i].m[k].hits > n) n = G.run[i].m[k].hits; return n; }
static int is_exit(int from, int to) { for (int i = 0; i < 3; i++) if (ST[from].w[i].to == to) return 1; return 0; }
static mission_t mission(int s) { mission_t m = {s, -1, -1, {1, 1, 1}}; return m; }
static void run_begin(int s, long long at) {
    if (G.nrun == KEEP) { memmove(G.run, G.run + 1, (KEEP - 1) * sizeof G.run[0]); G.nrun--; }
    run_t *r = &G.run[G.nrun++]; memset(r, 0, sizeof *r); r->at = at; r->mode = G.mode; r->n = 1; r->m[0] = mission(s);
}
// The game entered a stage: the last mission again is a retry, a way out of it goes on with the run, anything else begins one there
static void log_enter(int s, long long at) {
    run_t *r = run_now(); mission_t *l = run_last(r);
    if (l) {
        if (l->stage == s && (l->hits < 0 || s != CORNERIA)) return;
        if (is_exit(l->stage, s) && r->n < MAXM) { l->next = s; r->m[r->n++] = mission(s); return; }
    }
    run_begin(s, at);
}
static void plain(const char *s, size_t n, char *out, size_t on) { size_t o = 0; for (size_t i = 0; i < n && o + 1 < on; i++) if (isalnum((unsigned char)s[i])) out[o++] = (char)tolower((unsigned char)s[i]); out[o] = 0; }
// The stage a name of the game's means ("sector_y", "sectory", "map_area6"), -1 none; before: the stage flown before it (tells the two Venoms apart where the name does not)
static int stage_named(const char *s, size_t n, int before) {
    char b[96], p[32];
    if (n > 4 && !strncasecmp(s, "map_", 4)) { s += 4; n -= 4; }
    plain(s, n, b, sizeof b);
    if (!strncmp(b, "venom", 5)) return strchr(b, '2') || strstr(b, "hard") || strstr(b, "alt") || before == AREA_6 ? VENOM_2 : VENOM;
    for (int i = 0; i < NS; i++) { plain(ST[i].name, strlen(ST[i].name), p, sizeof p); if (!strncmp(b, p, strlen(p))) return i; }
    return -1;
}
// The stage of a level path, -1 for the menus, the tutorial, the battle mode (it has Corneria, Sector Y and Fichina too) and what is not known
static int area_of(const char *path, int before) {
    char p[128]; size_t i = 0; for (; path[i] && i + 1 < sizeof p; i++) p[i] = (char)tolower((unsigned char)path[i]);
    p[i] = 0;
    if (strstr(p, "/frontend") || strstr(p, "tutorial") || !strncmp(p, "mp/", 3) || strstr(p, "/mp/") || strstr(p, "/mp_") || strstr(p, "battle")) return -1;
    const char *b = strrchr(p, '/'); b = b ? b + 1 : p;
    return stage_named(b, strlen(b), before);
}
static int log_next(const char *t, long long at) {   // "sectory_debrief_to_aquas"; also when a save is continued, whose run begins with the mission before
    const char *k = strstr(t, "_debrief_to_"); if (!k) return -1;
    int from = stage_named(t, (size_t)(k - t), -1); if (from < 0) return -1;
    int to = stage_named(k + 12, strlen(k + 12), from); if (to < 0 || !is_exit(from, to)) return -1;
    run_t *r = run_now(); mission_t *l = run_last(r);
    if (r && r->n > 1 && l->hits < 0 && l->stage == to && r->m[r->n - 2].stage == from) return to;   // back at it from the save
    if (!l || l->stage != from) run_begin(from, at);
    run_last(run_now())->next = to;
    return to;
}
static void log_drop(void) { run_t *r = run_now(); if (!r) return; if (--r->n <= 0) G.nrun--; else run_last(r)->next = -1; }

// ---- kept in a small text file ----
static char g_save[1024];
static void save(void) {
    if (!*g_save) return;
    char t[1100]; snprintf(t, sizeof t, "%s.new", g_save); FILE *f = fopen(t, "w"); if (!f) return;
    fprintf(f, "starfox 1\nmode %d\nmedals %u %u\ngoals", G.mode, G.medal[0], G.medal[1]); for (int i = 0; i < NS; i++) fprintf(f, " %u", G.goals[i]);
    fputc('\n', f);
    for (int i = 0; i < G.nrun; i++) {
        const run_t *r = &G.run[i]; fprintf(f, "run %lld %d", r->at, r->mode);
        for (int k = 0; k < r->n; k++) fprintf(f, " %d:%d:%d%d%d:%d", r->m[k].stage, r->m[k].hits, r->m[k].back[0], r->m[k].back[1], r->m[k].back[2], r->m[k].next);
        fputc('\n', f);
    }
    int bad = ferror(f); bad |= fclose(f) != 0;   // (a full disk: the file there is stays)
    if (bad) unlink(t); else rename(t, g_save);
}
static void load(void) {
    FILE *f = *g_save ? fopen(g_save, "r") : NULL; if (!f) return;
    char l[1024];
    while (fgets(l, sizeof l, f)) {
        int v; unsigned a, b;
        if (sscanf(l, "mode %d", &v) == 1 && v >= 0 && v <= 2) G.mode = v;
        else if (sscanf(l, "medals %u %u", &a, &b) == 2) { G.medal[0] = a & 0xffff; G.medal[1] = b & 0xffff; }
        else if (!strncmp(l, "goals", 5)) { char *p = l + 5; for (int i = 0; i < NS; i++) { char *e; unsigned long g = strtoul(p, &e, 10); if (e == p) break; G.goals[i] = (uint16_t)(g & 0xfff); p = e; } }
        else if (!strncmp(l, "run ", 4) && G.nrun < KEEP) {
            run_t r; memset(&r, 0, sizeof r); int o = 0;
            if (sscanf(l + 4, "%lld %d%n", &r.at, &r.mode, &o) < 2 || r.mode < 0 || r.mode > 2) continue;
            for (char *p = strtok(l + 4 + o, " \n"); p && r.n < MAXM; p = strtok(NULL, " \n")) {
                int s, h, n, x, y, z;
                if (sscanf(p, "%d:%d:%1d%1d%1d:%d", &s, &h, &x, &y, &z, &n) != 6 || s < 0 || s >= NS || h < -1 || h > 9999 || n < -1 || n >= NS) continue;
                r.m[r.n++] = (mission_t){s, h, n, {(uint8_t)!!x, (uint8_t)!!y, (uint8_t)!!z}};
            }
            if (r.n) G.run[G.nrun++] = r;
        }
    }
    fclose(f);
}

// ================================================== drawing: paths with soft edges, paints, text ==================================================
typedef struct { int k, n; float x0, y0, x1, y1; uint32_t c[4]; float s[4]; } paint;   // k 0 solid, 1 linear (x0,y0 -> x1,y1), 2 radial (x0,y0 radius x1); colours ARGB
static uint32_t *PX; static int W, H; static float D = 1;   // D: pixels of one unit; every layout below is in units, 472 across the Thor's lower screen
static float CX0, CY0, CX1, CY1, OX, OY;   // the clip in pixels; where the units begin
static float *ACC; static size_t ACC_N;
static float PT[4096][2]; static int NPT, START[256], NC;

static paint solid(uint32_t c) { paint p = {0}; p.c[0] = c; p.n = 1; return p; }
static float ux(float x) { return OX + x * D; }
static float uy(float y) { return OY + y * D; }
static paint linear(float x0, float y0, float x1, float y1, uint32_t a, uint32_t b) { paint p = {.k = 1, .n = 2, .x0 = ux(x0), .y0 = uy(y0), .x1 = ux(x1), .y1 = uy(y1), .c = {a, b}, .s = {0, 1}}; return p; }
static paint radial(float x, float y, float r, uint32_t a, uint32_t b) { paint p = {.k = 2, .n = 2, .x0 = ux(x), .y0 = uy(y), .x1 = r * D, .c = {a, b}, .s = {0, 1}}; return p; }
static uint32_t mix(uint32_t a, uint32_t b, float t) {
    uint32_t o = 0; for (int i = 0; i < 32; i += 8) { float x = (float)(a >> i & 255), y = (float)(b >> i & 255); o |= (uint32_t)(x + (y - x) * t + .5f) << i; } return o;
}
static uint32_t paint_at(const paint *p, float x, float y) {
    if (!p->k) return p->c[0];
    float t;
    if (p->k == 1) { float dx = p->x1 - p->x0, dy = p->y1 - p->y0, l = dx * dx + dy * dy; t = l > 0 ? ((x - p->x0) * dx + (y - p->y0) * dy) / l : 0; }
    else t = hypotf(x - p->x0, y - p->y0) / p->x1;
    if (t <= p->s[0]) return p->c[0];
    for (int i = 1; i < p->n; i++) if (t <= p->s[i]) return mix(p->c[i - 1], p->c[i], (t - p->s[i - 1]) / (p->s[i] - p->s[i - 1]));
    return p->c[p->n - 1];
}
static inline void put(int x, int y, uint32_t c, float cov) {
    float a = (float)(c >> 24) * cov; if (a <= .4f) return;
    uint32_t k = a >= 254.6f ? 256 : (uint32_t)(a * (256.f / 255.f)), *d = &PX[(size_t)y * W + x], v = *d;
    uint32_t rb = ((v & 0xff00ff) * (256 - k) + (c & 0xff00ff) * k) >> 8 & 0xff00ff, g = ((v & 0xff00) * (256 - k) + (c & 0xff00) * k) >> 8 & 0xff00;
    *d = 0xff000000u | rb | g;
}
// A path: closed contours, each turned to the same sense, so shapes laid over each other (a stroke's pieces) join instead of cancelling
static void p_new(void) { NPT = NC = 0; }
static void p_begin(void) { if (NC < 256) START[NC++] = NPT; }
static void p_px(float x, float y) { if (NPT < 4096) { PT[NPT][0] = x; PT[NPT][1] = y; NPT++; } }
static void p_at(float x, float y) { p_px(ux(x), uy(y)); }
static void acc_line(float *A, int w, int h, float x0, float y0, float x1, float y1) {   // signed areas of an edge, to be summed along each row
    if (y0 == y1) return;
    float dir = 1; if (y0 > y1) { float t = x0; x0 = x1; x1 = t; t = y0; y0 = y1; y1 = t; dir = -1; }
    float dxdy = (x1 - x0) / (y1 - y0), x = x0;
    for (int y = (int)y0; y < h && y < (int)ceilf(y1); y++) {
        float dy = fminf((float)(y + 1), y1) - fmaxf((float)y, y0), xn = x + dxdy * dy, d = dy * dir, a = x < xn ? x : xn, b = x < xn ? xn : x;
        float *l = A + (size_t)y * (w + 2); float a0 = floorf(a); int ai = (int)a0; float bc = ceilf(b); int bi = (int)bc;
        if (ai < 0) ai = 0;
        if (bi <= ai + 1) { float m = .5f * (x + xn) - a0; l[ai] += d - d * m; l[ai + 1] += d * m; }
        else {
            float s = 1 / (b - a), f = a - a0, q = .5f * s * (1 - f) * (1 - f), e = b - bc + 1, am = .5f * s * e * e;
            l[ai] += d * q;
            if (bi == ai + 2) l[ai + 1] += d * (1 - q - am);
            else { float a1 = s * (1.5f - f); l[ai + 1] += d * (a1 - q); for (int i = ai + 2; i < bi - 1; i++) l[i] += d * s; float a2 = a1 + (float)(bi - ai - 3) * s; l[bi - 1] += d * (1 - a2 - am); }
            l[bi] += d * am;
        }
        x = xn;
    }
}
static void p_fill(paint p) {
    if (NPT < 3) return;
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (int i = 0; i < NPT; i++) { x0 = fminf(x0, PT[i][0]); x1 = fmaxf(x1, PT[i][0]); y0 = fminf(y0, PT[i][1]); y1 = fmaxf(y1, PT[i][1]); }
    if (x1 <= CX0 || y1 <= CY0 || x0 >= CX1 || y0 >= CY1) return;
    float bx = floorf(x0), by = floorf(y0); int w = (int)(ceilf(x1) - bx) + 1, h = (int)(ceilf(y1) - by) + 1;
    if (w > 8192 || h > 8192) return;
    size_t need = (size_t)(w + 2) * h + 4;
    if (need > ACC_N) { float *a = realloc(ACC, need * sizeof *a); if (!a) return; ACC = a; ACC_N = need; }
    memset(ACC, 0, need * sizeof *ACC);
    for (int c = 0; c < NC; c++) {
        int a = START[c], b = c + 1 < NC ? START[c + 1] : NPT; if (b - a < 3) continue;
        float area = 0; for (int i = a; i < b; i++) { int j = i + 1 < b ? i + 1 : a; area += PT[i][0] * PT[j][1] - PT[j][0] * PT[i][1]; }
        for (int i = a; i < b; i++) { int j = i + 1 < b ? i + 1 : a, s = area >= 0 ? i : j, e = area >= 0 ? j : i; acc_line(ACC, w, h, PT[s][0] - bx, PT[s][1] - by, PT[e][0] - bx, PT[e][1] - by); }
    }
    for (int j = 0; j < h; j++) {
        int y = (int)by + j; if (y < (int)CY0 || y >= (int)CY1) continue;
        float s = 0; const float *l = ACC + (size_t)j * (w + 2);
        for (int i = 0; i < w; i++) { s += l[i]; float v = fabsf(s); if (v < .004f) continue; int x = (int)bx + i; if (x < (int)CX0 || x >= (int)CX1) continue; put(x, y, paint_at(&p, (float)x + .5f, (float)y + .5f), v > 1 ? 1 : v); }
    }
}
static void c_circle(float px, float py, float r) { p_begin(); int n = (int)(8 + sqrtf(r) * 5); if (n > 200) n = 200; for (int i = 0; i < n; i++) { float a = 6.2831853f * (float)i / (float)n; p_px(px + r * cosf(a), py + r * sinf(a)); } }
static void circle(float x, float y, float r, paint p) { p_new(); c_circle(ux(x), uy(y), r * D); p_fill(p); }
static void p_round(float x, float y, float w, float h, float r) {
    p_begin(); r = fminf(r, fminf(w, h) / 2);
    float X = ux(x), Y = uy(y), R = r * D, WW = w * D, HH = h * D; int n = 8;
    if (R < .5f) { p_px(X, Y); p_px(X + WW, Y); p_px(X + WW, Y + HH); p_px(X, Y + HH); return; }
    for (int q = 0; q < 4; q++) { float cx = q == 0 || q == 3 ? X + WW - R : X + R, cy = q < 2 ? Y + HH - R : Y + R; for (int i = 0; i <= n; i++) { float a = 1.5707963f * ((float)q + (float)i / (float)n); p_px(cx + R * cosf(a), cy + R * sinf(a)); } }
}
static void rect(float x, float y, float w, float h, float r, paint p) { p_new(); p_round(x, y, w, h, r); p_fill(p); }
// A line through points (pixels), round ends and joins; closed: back to its start
static void stroke(const float (*q)[2], int n, float w, int closed, paint p) {
    p_new(); float r = w * D / 2;
    for (int i = 0; i + 1 < n + closed; i++) {
        const float *a = q[i], *b = q[(i + 1) % n]; float dx = b[0] - a[0], dy = b[1] - a[1], l = hypotf(dx, dy); if (l < 1e-3f) continue;
        dx *= r / l; dy *= r / l; p_begin(); p_px(a[0] - dy, a[1] + dx); p_px(a[0] + dy, a[1] - dx); p_px(b[0] + dy, b[1] - dx); p_px(b[0] - dy, b[1] + dx);
    }
    // ends and joins: a disc at each point
    for (int i = 0; i < n && NC < 250; i++) { float R = r; p_begin(); int m = R > 6 ? 16 : 10; for (int t = 0; t < m; t++) { float a = 6.2831853f * (float)t / (float)m; p_px(q[i][0] + R * cosf(a), q[i][1] + R * sinf(a)); } }
    p_fill(p);
}
static void lineu(float x0, float y0, float x1, float y1, float w, uint32_t c) { float q[2][2] = {{ux(x0), uy(y0)}, {ux(x1), uy(y1)}}; stroke((const float (*)[2])q, 2, w, 0, solid(c)); }
static void ring(float x, float y, float r, float w, uint32_t c) { float q[48][2]; for (int i = 0; i < 48; i++) { float a = 6.2831853f * (float)i / 48; q[i][0] = ux(x) + r * D * cosf(a); q[i][1] = uy(y) + r * D * sinf(a); } stroke((const float (*)[2])q, 48, w, 1, solid(c)); }
static int star_pts(float x, float y, float r, float (*q)[2]) { for (int i = 0; i < 10; i++) { float a = -1.5707963f + (float)i * .62831853f, k = (i % 2 ? r * .46f : r) * D; q[i][0] = ux(x) + k * cosf(a); q[i][1] = uy(y) + k * sinf(a); } return 10; }
static void star(float x, float y, float r, paint p) { float q[10][2]; star_pts(x, y, r, q); p_new(); p_begin(); for (int i = 0; i < 10; i++) p_px(q[i][0], q[i][1]); p_fill(p); }
static void star_line(float x, float y, float r, float w, uint32_t c) { float q[10][2]; star_pts(x, y, r, q); stroke((const float (*)[2])q, 10, w, 1, solid(c)); }

// ---- text: baseline at y ----
enum { BODY, NUM, CAPS, FONTS };
static struct { stbtt_fontinfo f; unsigned char *d; int ok; } FT[FONTS];
typedef struct { uint32_t cp; uint16_t px; uint8_t f, used; int x, y, w, h; unsigned char *b; } glyph;
static glyph GC[1024];
static int u8(const char **s) {
    const unsigned char *p = (const unsigned char *)*s; int c = *p++;
    if (c >= 0xc0 && c < 0xe0 && (p[0] & 0xc0) == 0x80) { c = (c & 31) << 6 | (p[0] & 63); p++; }
    else if (c >= 0xe0 && (p[0] & 0xc0) == 0x80 && (p[1] & 0xc0) == 0x80) { c = (c & 15) << 12 | (p[0] & 63) << 6 | (p[1] & 63); p += 2; }
    *s = (const char *)p; return c;
}
static int has(int f, int cp) { return stbtt_FindGlyphIndex(&FT[f].f, cp) != 0; }
static float adv(int f, int cp, float sz) { if (!has(f, cp)) f = BODY; int a, l; stbtt_GetCodepointHMetrics(&FT[f].f, cp, &a, &l); return (float)a * stbtt_ScaleForMappingEmToPixels(&FT[f].f, sz * D); }
static float tw_n(int f, float sz, const char *s, const char *e) { float x = 0; while (*s && s < e) x += adv(f, u8(&s), sz); return x / D; }
static float tw(int f, float sz, const char *s) { return tw_n(f, sz, s, s + strlen(s)); }
static const glyph *glyph_of(int f, int cp, int px) {
    unsigned h = ((unsigned)cp * 2654435761u ^ (unsigned)px * 40503u ^ (unsigned)f * 977u) >> 7;
    glyph *g = NULL; for (unsigned i = 0; i < 8; i++) { g = &GC[(h + i) & 1023]; if (!g->used) break; if (g->cp == (uint32_t)cp && g->px == px && g->f == f) return g; }
    if (g->used) free(g->b);
    float sc = stbtt_ScaleForMappingEmToPixels(&FT[f].f, (float)px); int x0, y0, x1, y1; stbtt_GetCodepointBitmapBox(&FT[f].f, cp, sc, sc, &x0, &y0, &x1, &y1);
    *g = (glyph){(uint32_t)cp, (uint16_t)px, (uint8_t)f, 1, x0, y0, x1 - x0, y1 - y0, NULL};
    if (g->w > 0 && g->h > 0 && (g->b = malloc((size_t)g->w * g->h))) stbtt_MakeCodepointBitmap(&FT[f].f, g->b, g->w, g->h, g->w, sc, sc, cp);
    return g;
}
static void text_n(int f, float sz, float x, float y, const char *s, const char *e, uint32_t c) {
    float px = ux(x), py = uy(y); int isz = (int)(sz * D + .5f);
    while (*s && s < e) {
        int cp = u8(&s), ff = has(f, cp) ? f : BODY; const glyph *g = glyph_of(ff, cp, isz);
        if (g->b) { int ox = (int)floorf(px + .5f) + g->x, oy = (int)floorf(py + .5f) + g->y;
            for (int j = 0; j < g->h; j++) { int yy = oy + j; if (yy < (int)CY0 || yy >= (int)CY1) continue; for (int i = 0; i < g->w; i++) { int xx = ox + i; unsigned char v = g->b[j * g->w + i]; if (v && xx >= (int)CX0 && xx < (int)CX1) put(xx, yy, c, (float)v / 255.f); } } }
        px += adv(ff, cp, sz);
    }
}
static void text(int f, float sz, float x, float y, const char *s, uint32_t c) { text_n(f, sz, x, y, s, s + strlen(s), c); }
static void textc(int f, float sz, float x, float y, const char *s, uint32_t c) { text(f, sz, x - tw(f, sz, s) / 2, y, s, c); }
static void textr(int f, float sz, float x, float y, const char *s, uint32_t c) { text(f, sz, x - tw(f, sz, s), y, s, c); }
// Words over lines of w; returns the height taken. draw 0: measured only; upto: letters shown (-1 all)
static float para(int f, float sz, float x, float y, float w, const char *s, uint32_t c, int draw, int upto) {
    float lh = sz * 1.22f, top = y; const char *all = s, *stop = upto < 0 ? s + strlen(s) : s + upto;
    while (*s) {
        const char *e = s, *fit = NULL;
        for (;;) { while (*e && *e != ' ') e++; if (tw_n(f, sz, s, e) > w && fit) break; fit = e; if (!*e) break; e++; }
        if (draw && s < stop) text_n(f, sz, x, y + sz * .95f, s, fit < stop ? fit : stop, c);
        y += lh; s = fit; while (*s == ' ') s++;
    }
    (void)all; return y - top;
}

// ================================================== planets ==================================================
static float hash3(int x, int y, int s) { uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + (uint32_t)s * 2147483647u; h = (h ^ h >> 13) * 1274126177u; return (float)((h ^ h >> 16) & 0xffff) / 65535.f; }
static float vnoise(float x, float y, int s) { float fx = floorf(x), fy = floorf(y), u = x - fx, v = y - fy; int i = (int)fx, j = (int)fy; u = u * u * (3 - 2 * u); v = v * v * (3 - 2 * v);
    float a = hash3(i, j, s), b = hash3(i + 1, j, s), c = hash3(i, j + 1, s), d = hash3(i + 1, j + 1, s); return a + (b - a) * u + (c - a) * v + (a - b - c + d) * u * v; }
static float fbm(float x, float y, int s) { return .5f * vnoise(x, y, s) + .27f * vnoise(x * 2.1f, y * 2.1f, s + 1) + .15f * vnoise(x * 4.3f, y * 4.3f, s + 2) + .08f * vnoise(x * 8.7f, y * 8.7f, s + 3); }
// A globe's look: its low, middle and high ground, how fine, how stretched into bands, its poles' ice, its air
typedef struct { uint32_t lo, mid, hi; float fine, band, ice; uint32_t air; } look;
static const look LOOK[NS] = {
    [CORNERIA] = {0x14508F, 0x2F86C4, 0x5DA860, 2.3f, 1, .86f, 0x8CD3FF}, [AQUAS] = {0x0B2C7A, 0x1E5FD8, 0x57B8F5, 2.6f, 2.2f, 2, 0x6FB4FF},
    [KATINA] = {0x8A5A22, 0xD9A441, 0xF4D88A, 2.4f, 1.6f, 2, 0xFFE0A0}, [FICHINA] = {0x7FB4D2, 0xC9E8F5, 0xFFFFFF, 3, 1, .55f, 0xE4F7FF},
    [ZONESS] = {0x2F4A2B, 0x6BA368, 0xC0C76A, 2.8f, 1.8f, 2, 0xB2E08A}, [SOLAR] = {0xC22B0C, 0xF9703E, 0xFFE08A, 3.4f, 1, 2, 0xFFC46B},
    [MACBETH] = {0x4A2E1D, 0xA3704C, 0xD9AE82, 3.2f, 1, 2, 0xE7B98E}, [TITANIA] = {0x93402B, 0xE07A5F, 0xF7C59F, 1.9f, 3, 2, 0xFFB79C},
    [VENOM_2] = {0x4A0846, 0xB5179E, 0xF07BE0, 2.2f, 3.2f, 2, 0xFF8AEF}, [VENOM] = {0x27401A, 0x6A994E, 0xC3D86B, 2.2f, 3.2f, 2, 0xC4F08A},
};
typedef struct { int s, r; int n; uint32_t *p; } sprite;   // n x n, colour with its own alpha
static sprite SP[80];
static uint32_t argb(float r, float g, float b, float a) {
#define C8(v) (uint32_t)(fmaxf(0, fminf(1, v)) * 255 + .5f)
    return C8(a) << 24 | C8(r) << 16 | C8(g) << 8 | C8(b);
#undef C8
}
static void over(uint32_t *d, uint32_t c) {   // c over *d, both with alpha
    float a = (float)(c >> 24) / 255, b = (float)(*d >> 24) / 255 * (1 - a), o = a + b; if (o <= 0) return;
    uint32_t v = (uint32_t)(o * 255 + .5f) << 24;
    for (int i = 0; i < 24; i += 8) v |= (uint32_t)(((float)(c >> i & 255) * a + (float)(*d >> i & 255) * b) / o + .5f) << i;
    *d = v;
}
static void globe(uint32_t *P, int n, float cx, float cy, float r, const look *k, int seed, int sun) {
    for (int j = 0; j < n; j++) for (int i = 0; i < n; i++) {
        float x = ((float)i + .5f - cx) / r, y = ((float)j + .5f - cy) / r, d = sqrtf(x * x + y * y), px = 1 / r;
        float ar = (float)(k->air >> 16 & 255) / 255, ag = (float)(k->air >> 8 & 255) / 255, ab = (float)(k->air & 255) / 255;
        if (d < 1.5f) { float g = d <= 1 ? 1 : fmaxf(0, 1 - (d - 1) / (sun ? .5f : .2f)), lit = sun ? 1 : fmaxf(0, .45f - .55f * (x * .6f + y * .7f)); if (g > 0) over(&P[j * n + i], argb(ar, sun ? .55f : ag, sun ? .2f : ab, g * g * (sun ? .62f : .55f) * lit)); }
        float cov = (1 - d) / px + .5f; if (cov <= 0) continue; if (cov > 1) cov = 1;
        float z = sqrtf(fmaxf(0, 1 - d * d)), c = .951f, s = .309f, X = x * c + y * s, Y = -x * s + y * c;   // tilted 18 degrees
        float lon = atan2f(X, z + .02f), lat = asinf(fmaxf(-1, fminf(1, Y)));
        float t = fbm(lon * k->fine + 7, lat * k->fine * k->band + 3, seed), warp = fbm(lon * k->fine + 4 * t, lat * k->fine * k->band + 2 * t, seed + 9);
        t = fmaxf(0, fminf(1, (warp - .5f) * 2.1f + .5f));
        uint32_t m = t < .5f ? mix(k->lo, k->mid, t * 2) : mix(k->mid, k->hi, (t - .5f) * 2);
        if (k->ice < 1.5f && fabsf(Y) + .16f * (t - .5f) > k->ice) m = mix(m, 0xF6FCFF, .85f);
        float R = (float)(m >> 16 & 255) / 255, G_ = (float)(m >> 8 & 255) / 255, B = (float)(m & 255) / 255;
        if (sun) { float q = .8f + .45f * z; R *= q; G_ *= q; B *= q; }
        else {
            float l = fmaxf(0, -x * .52f - y * .5f + z * .69f), q = .1f + 1.05f * l, rim = powf(1 - z, 3) * fmaxf(0, .35f - .7f * (x * .6f + y * .7f)) * .9f, sp = k->ice < 1 ? powf(fmaxf(0, -x * .3f - y * .3f + z * .9f), 40) * .25f : 0;
            R = R * q + ar * rim + sp; G_ = G_ * q + ag * rim + sp; B = B * q + ab * rim + sp + .012f;
        }
        over(&P[j * n + i], argb(R, G_, B, cov));
    }
}
static const uint32_t *stage_sprite(int s, int r, int *n) {
    for (int i = 0; i < 80; i++) if (SP[i].p && SP[i].s == s && SP[i].r == r) { *n = SP[i].n; return SP[i].p; }
    static int nextslot; sprite *q = &SP[nextslot++ % 80]; free(q->p); int m = (int)((float)r * 3.2f) | 1; *q = (sprite){s, r, m, calloc((size_t)m * m, 4)}; if (!q->p) return NULL;
    float c = (float)m / 2, R = (float)r; uint32_t *P = q->p; uint32_t col = ST[s].color;
    if (s == SECTOR_X || s == SECTOR_Y || s == SECTOR_Z) {   // a nebula
        for (int j = 0; j < m; j++) for (int i = 0; i < m; i++) {
            float x = ((float)i - c) / R, y = ((float)j - c) / R, d = sqrtf(x * x + y * y), t = fbm(x * 1.6f + 9, y * 1.6f + 5, s * 31), v = fbm(x * 1.5f + 3 * t, y * 1.5f + 3 * t, s * 31 + 7);
            float a = fmaxf(0, 1.15f - d) * fmaxf(0, (v - .2f) * 2.4f); if (a > .95f) a = .95f;
            uint32_t h = mix(col, 0xFFFFFF, fmaxf(0, fminf(.6f, (v - .52f) * 2.6f))); h = mix(h, s == SECTOR_X ? 0xD0489A : s == SECTOR_Y ? 0x2C7BE0 : 0x3558D6, fmaxf(0, fminf(.75f, t * 1.2f - .25f)));
            P[j * m + i] = (uint32_t)(a * 235) << 24 | (h & 0xFFFFFF);
        }
    } else if (s == METEO) {
        static const float k[][3] = {{-.85f, -.6f, .16f}, {.05f, .8f, .18f}, {.35f, -.6f, .28f}, {-.55f, .6f, .3f}, {.5f, .3f, .42f}, {-.35f, -.2f, .55f}};
        look rock = {0x4E3A2A, 0xA07B5C, 0xD8B894, 3.6f, 1, 2, 0x000000};
        for (int i = 0; i < 6; i++) globe(P, m, c + k[i][0] * R, c + k[i][1] * R, k[i][2] * R, &rock, 50 + i * 13, 0);
    } else if (s == BOLSE) {
        look hull = {0x4C566B, 0x8D99AE, 0xDDE4F0, 5, 4, 2, 0xAFC4E8}; globe(P, m, c, c, R * .58f, &hull, 77, 0);
    } else if (s != AREA_6) globe(P, m, c, c, R, &LOOK[s], s * 17 + 5, s == SOLAR);
    *n = m; return P;
}
static uint32_t light(uint32_t c, float k) { uint32_t o = 0xff000000u; for (int i = 0; i < 24; i += 8) { float v = (float)(c >> i & 255) * k; o |= (uint32_t)(v > 255 ? 255 : v) << i; } return o; }
static void mark(int s, float x, float y, float r) {   // a stage's sign
    int n = 0; const uint32_t *p = stage_sprite(s, (int)(r * D + .5f), &n); int ox = (int)(ux(x) - (float)n / 2), oy = (int)(uy(y) - (float)n / 2);
    int half = s == VENOM || s == VENOM_2 || s == TITANIA; float q[33][2];   // a ring: its far half first, then the globe, then the near half
#define RING(from) do { for (int i = 0; i <= 32; i++) { float a = 3.14159265f * ((from) + (float)i / 32), X = r * 1.5f * cosf(a), Y = r * .36f * sinf(a); q[i][0] = ux(x + X * .94f + Y * .34f); q[i][1] = uy(y - X * .34f + Y * .94f); } \
        stroke((const float (*)[2])q, 33, r * .11f, 0, solid((light(s == TITANIA ? 0xE9C8A8 : ST[s].color, 1.45f) & 0xFFFFFF) | 0xC0000000u)); } while (0)
    if (half) RING(1);
    for (int j = 0; p && j < n; j++) for (int i = 0; i < n; i++) { uint32_t c = p[j * n + i]; int X = ox + i, Y = oy + j; if (c >> 24 && X >= (int)CX0 && X < (int)CX1 && Y >= (int)CY0 && Y < (int)CY1) put(X, Y, c, 1); }
    if (half) RING(0);
#undef RING
    if (s == SECTOR_X || s == SECTOR_Y || s == SECTOR_Z) textc(CAPS, r * 1.25f, x - r * .05f, y + r * .44f, ST[s].name + 7, 0xFFFFFFFF);
    if (s == BOLSE) { uint32_t c = light(ST[s].color, 1.25f); ring(x, y, r * .86f, r * .13f, c); for (int i = 0; i < 6; i++) { float a = (float)i * 1.0471976f; lineu(x + r * .6f * cosf(a), y + r * .6f * sinf(a), x + r * 1.04f * cosf(a), y + r * 1.04f * sinf(a), r * .13f, c); } }
    if (s == AREA_6) { static const float k[3][3] = {{0, -.35f, .62f}, {-.62f, .5f, .4f}, {.62f, .5f, .4f}};
        for (int i = 0; i < 3; i++) { float X = x + k[i][0] * r, Y = y + k[i][1] * r, z = k[i][2] * r; p_new(); p_begin(); p_at(X, Y - z); p_at(X + z * .8f, Y + z * .8f); p_at(X, Y + z * .4f); p_at(X - z * .8f, Y + z * .8f); p_fill(linear(X - z, Y, X + z, Y, light(ST[s].color, 1.4f), light(ST[s].color, .5f))); circle(X, Y + z * .62f, z * .16f, solid(0xFF8FE3FF)); } }
}

// ================================================== the page ==================================================
#define INK 0xFF061022u
#define TEXT 0xFFF4F8FFu
#define SOFT 0xFFB4C4DEu
#define MUTED 0xFF8A9DBDu
#define ACCENT 0xFF46A6FFu
#define GOLD 0xFFFFC94Au
#define GREEN 0xFF4FE39Au
#define RED 0xFFFF5D62u
#define LINEC 0x2EA9CBFFu
static const uint32_t LANE[3] = {0xFF4C9BFF, 0xFFFFD23F, 0xFFFF5D62};
static const char *const LANE_NAME[3] = {"Easy route", "Medium route", "Hard route"}, *const WAY[3] = {"Easy", "Medium", "Hard"}, *const WING[3] = {"Falco", "Peppy", "Slippy"}, *const MODE[3] = {"Normal", "Expert", "Easy"};
enum { T_MISSION, T_MAP, T_RECORDS, T_OPTIONS, TABS };
static const char *const TAB[TABS] = {"Mission", "Map", "Records", "Options"};
enum { A_NONE, A_TAB, A_STAGE, A_MEDAL, A_SEG, A_HITS, A_REPORT, A_STEP, A_DIAL, A_BACK, A_DROP, A_SAVE, A_GOAL, A_MODE, A_WHOLE, A_PICK };   // what a touch does
typedef struct { int act, arg; float x, y, w, h; } hit_t;   // pixels
static struct {
    int tab, picked, goals, report, hits, back[3], drawn; double leg0, type0, medal0, fade0, last_touch;   // report: a report is open for the run's last mission
    float scroll, speed, room;   // room: how far the page can scroll
    hit_t hit[128]; int nh, press_act, press_arg, down, moved; float px, py, sx, sy, s0; double pt;
    int fps, clock; int anim, dirty, dim; float VH;
} U;
static pthread_mutex_t g_mu = PTHREAD_MUTEX_INITIALIZER;
static struct { uint8_t down; float x, y; } g_q[256]; static int g_nq;
static double g_now; static double now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }
static uint32_t *BG;

static int pressed(int act, int arg) { return U.down && !U.moved && U.press_act == act && U.press_arg == arg; }
static void hit(int act, int arg, float x, float y, float w, float h) {
    hit_t k = {act, arg, ux(x), uy(y), w * D, h * D};   // (its part inside the clip)
    if (k.x < CX0) { k.w -= CX0 - k.x; k.x = CX0; }
    if (k.y < CY0) { k.h -= CY0 - k.y; k.y = CY0; }
    if (k.x + k.w > CX1) k.w = CX1 - k.x;
    if (k.y + k.h > CY1) k.h = CY1 - k.y;
    if (k.w > 0 && k.h > 0 && U.nh < 128) U.hit[U.nh++] = k;
}
static void clip(float x, float y, float w, float h) { CX0 = fmaxf(0, floorf(x * D)); CY0 = fmaxf(0, floorf(y * D)); CX1 = fminf((float)W, ceilf((x + w) * D)); CY1 = fminf((float)H, ceilf((y + h) * D)); }
static void unclip(void) { CX0 = CY0 = 0; CX1 = (float)W; CY1 = (float)H; OX = OY = 0; }
static void panel(float x, float y, float w, float h, int lit) {
    rect(x, y, w, h, 7, solid(lit ? 0x804FE39A : LINEC)); rect(x + .6f, y + .6f, w - 1.2f, h - 1.2f, 6.5f, linear(0, y, 0, y + h, lit ? 0xFF184454 : 0xFF152A4E, lit ? 0xFF10303E : 0xFF0E1C38));
}
static void lean(float x, float y, float w, float h, paint p) { float k = fminf(9, h * .24f); p_new(); p_begin(); p_at(x + k, y); p_at(x + w, y); p_at(x + w - k, y + h); p_at(x, y + h); p_fill(p); }
static void press_light(int act, int arg, float x, float y, float w, float h, int leaning) { if (!pressed(act, arg)) return; if (leaning) lean(x, y, w, h, solid(0x50FFFFFF)); else rect(x, y, w, h, 7, solid(0x38A9D4FF)); }
static void button(float x, float y, float w, float h, float sz, const char *s, int act, int arg, int main) {
    if (main) lean(x, y, w, h, linear(0, y, 0, y + h, 0xFF6CBBFF, 0xFF2F8FF0)); else { lean(x, y, w, h, solid(0xFF3A5583)); lean(x + 1, y + 1, w - 2, h - 2, solid(0xFF22375C)); }
    press_light(act, arg, x, y, w, h, 1); textc(NUM, sz, x + w / 2, y + h / 2 + sz * .35f, s, main ? INK : TEXT); hit(act, arg, x, y, w, h);
}
static void segments(float x, float y, float w, float h, const char *const *names, int n, int at, int act) {
    lean(x, y, w, h, solid(0xFF2A3F66)); lean(x + 1, y + 1, w - 2, h - 2, solid(0xFF060E1E)); float k = (w - 6) / (float)n;
    for (int i = 0; i < n; i++) { float a = x + 3 + (float)i * k; if (i == at) lean(a, y + 3, k, h - 6, solid(TEXT)); press_light(act, i, a, y + 3, k, h - 6, 1); textc(NUM, 15, a + k / 2, y + h / 2 + 5.3f, names[i], i == at ? INK : SOFT); hit(act, i, a, y, k, h); }
}
static void check(float x, float y, float w, int on, int cross) {
    float u = w / 20;
    if (on || cross) rect(x + u, y + u, w - 2 * u, w - 2 * u, 5 * u, solid(on ? GREEN : RED)); else { rect(x + u, y + u, w - 2 * u, w - 2 * u, 5 * u, solid(MUTED)); rect(x + 2.6f * u, y + 2.6f * u, w - 5.2f * u, w - 5.2f * u, 3.8f * u, solid(0xFF122444)); }
    if (on) { float q[3][2] = {{ux(x + 5.5f * u), uy(y + 10.5f * u)}, {ux(x + 8.8f * u), uy(y + 13.8f * u)}, {ux(x + 14.6f * u), uy(y + 6.8f * u)}}; stroke((const float (*)[2])q, 3, 2.4f * u, 0, solid(INK)); }
    else if (cross) { lineu(x + 6.5f * u, y + 6.5f * u, x + 13.5f * u, y + 13.5f * u, 2.4f * u, INK); lineu(x + 13.5f * u, y + 6.5f * u, x + 6.5f * u, y + 13.5f * u, 2.4f * u, INK); }
}
static void medal(float x, float y, float r, int won) {
    if (won) { circle(x, y, r * 1.35f, radial(x, y, r * 1.35f, 0x77FFC94A, 0x00FFC94A)); star(x, y + r * .06f, r * .95f, linear(0, y - r, 0, y + r, 0xFFFFE9A3, 0xFFE89A1C)); star_line(x, y + r * .06f, r * .95f, 1.2f, 0xFFFFF3C8); }
    else star_line(x, y + r * .06f, r * .86f, 2, 0x99A9CBFF);
}
static float figure(float x, float y, const char *name, const char *value, uint32_t c) { text(NUM, 12, x, y + 11, name, MUTED); text(CAPS, 21, x, y + 31, value, c); return fmaxf(tw(NUM, 12, name), tw(CAPS, 21, value)); }
static int has_medal(int s) { return G.mode != EASY_MODE && (G.medal[G.mode] >> s & 1); }
static int medals(void) { return G.mode == EASY_MODE ? 0 : __builtin_popcount(G.medal[G.mode]); }
static const char *F(char *b, size_t n, const char *f, ...) { va_list a; va_start(a, f); vsnprintf(b, n, f, a); va_end(a); return b; }
#define FMT(...) F((char[160]){0}, 160, __VA_ARGS__)

static void background(void) {
    unclip(); float w = (float)W / D, h = (float)H / D;
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {   // space, with clouds of dust in it
        float u = (float)x / D, v = (float)y / D, t = fbm(u / 95 + 3, v / 95 + 8, 5), k = fbm(u / 60 + 3 * t, v / 60, 17), d = hypotf(u - w * .82f, v - h * .2f) / (w * .62f), g = fmaxf(0, 1 - d) * k;
        float l = (float)y / (float)H; PX[(size_t)y * W + x] = argb((5 + 7 * l + 52 * g + 14 * t * k) / 255, (10 + 18 * l + 62 * g + 10 * k) / 255, (24 + 36 * l + 128 * g + 26 * k) / 255, 1);
    }
    for (int i = 0; i < 150; i++) { float a = hash3(i, 1, 7), b = hash3(i, 2, 7), c = hash3(i, 3, 7), r = .35f + a * b * 1.2f; circle(hash3(i, 4, 7) * w, hash3(i, 5, 7) * h, r, solid((uint32_t)(40 + 150 * c) << 24 | (c > .8f ? 0xFFE2C0 : 0xDCE9FF))); }
    // the edge of a world below, its air lit
    float R = w * 1.5f, cx = w * .3f, cy = h * .955f + R;
    for (int y = (int)(h * .8f * D); y < H; y++) for (int x = 0; x < W; x++) {
        float u = (float)x / D, v = (float)y / D, d = hypotf(u - cx, v - cy), o = d - R;
        if (o > 0) put(x, y, 0x5E9CFF | (uint32_t)(110 * expf(-o / 5.5f)) << 24, 1);
        else { float n = fbm(u / 26, (v - h) / 9, 3); put(x, y, mix(mix(0xFF3E7BD0, 0xFF0A1A38, fminf(1, -o / 11)), 0xFF9CC7F2, fmaxf(0, n - .55f) * 1.2f * fmaxf(0, 1 + o / 16)), fminf(1, .5f - o * D)); }
    }
}

static void tab_sign(int k, float x, float y, uint32_t c) {
    float r = 9;
    if (k == T_MISSION) { for (int i = 0; i < 4; i++) { float a = i % 2 ? r : -r, b = i < 2 ? -r : r, q[3][2] = {{ux(x + a), uy(y + b * .4f)}, {ux(x + a), uy(y + b)}, {ux(x + a * .4f), uy(y + b)}}; stroke((const float (*)[2])q, 3, 2, 0, solid(c)); } circle(x, y, 2.4f, solid(c)); }
    else if (k == T_MAP) { lineu(x - r, y + r * .5f, x, y - r * .6f, 2, c); lineu(x, y - r * .6f, x + r, y + r * .5f, 2, c); circle(x - r, y + r * .5f, 3.4f, solid(c)); circle(x, y - r * .6f, 3.4f, solid(c)); circle(x + r, y + r * .5f, 3.4f, solid(c)); }
    else if (k == T_RECORDS) star_line(x, y + 1, r * 1.1f, 2, c);
    else for (int i = -1; i < 2; i++) { float yy = y + (float)i * r * .75f; lineu(x - r, yy, x + r, yy, 2, c); circle(x + (i ? .35f : -.35f) * r, yy, 3, solid(c)); }
}
static void bar(void) {
    rect(0, 0, 472, 50, 0, solid(0xCC050B19)); rect(0, 49, 472, 1, 0, solid(LINEC));
    float w = 406.f / TABS;
    for (int i = 0; i < TABS; i++) {
        float x = 4 + (float)i * w, m = x + w / 2; int on = i == U.tab; uint32_t c = on ? TEXT : MUTED;
        if (on) { rect(x + 3, 0, w - 6, 50, 0, linear(0, 0, 0, 50, 0x0046A6FF, 0x5546A6FF)); rect(x + 3, 47, w - 6, 3, 0, solid(ACCENT)); }
        press_light(A_TAB, i, x + 2, 2, w - 4, 46, 0); tab_sign(i, m, 18, c); textc(NUM, 12.5f, m, 42, TAB[i], c);
        if (i == T_MISSION && U.report && !on) circle(m + 15, 9, 4, solid(GOLD));
        hit(A_TAB, i, x, 0, w, 50);
    }
    if (U.fps > 0) { textr(CAPS, 20, 460, 25, FMT("%d", U.fps), TEXT); textr(NUM, 11, 460, 40, "FPS", MUTED); }
}

static void scroll_begin(float y, float h) { clip(0, y, 472, h); if (U.scroll > U.room) U.scroll = U.room; if (U.scroll < 0) U.scroll = 0; OY = -U.scroll * D; }
static void scroll_end(float y, float h, float end) {   // end: where the content ended (units, unscrolled)
    OY = 0; float room = end - (y + h); if (room < 0) room = 0;
    if (room != U.room) { U.room = room; if (U.scroll > room) { U.scroll = room; U.dirty = 1; } }
    if (room > 1) { float k = h * h / (h + room); rect(466.5f, y + (h - k) * (U.scroll / room), 3, k, 1.5f, solid(0x66A9CBFF)); }
    unclip();
}

static void briefing(void) {
    int s = U.picked, here = G.area == s; const stage_t *S = &ST[s]; float y = 60;
    mark(s, 47, y + 31, 24);
    text(NUM, 14, 87, y + 13, S->col == 0 ? "Mission 1" : FMT("%s  \u2022  %s", S->col == 6 ? "Final mission" : FMT("Mission %d", S->col + 1), LANE_NAME[S->lane]), S->col == 0 ? SOFT : LANE[S->lane]);
    text(CAPS, 29, 87, y + 41, S->name, TEXT);
    int best = log_best(s, G.mode), nw = 0; while (nw < 3 && S->w[nw].to >= 0) nw++;
    text(BODY, 14, 87, y + 59, FMT("%s%s", G.mode == EASY_MODE ? "No medals on Easy" : FMT("Medal: %d hits, all wingmates safe", S->hits), best >= 0 ? FMT("  \u2022  Best %d", best) : ""), SOFT);
    if (G.mode != EASY_MODE) { medal(436, y + 20, 17, has_medal(s)); press_light(A_MEDAL, s, 412, y - 2, 48, 44, 0); hit(A_MEDAL, s, 408, y - 6, 56, 50); }
    if (here) { U.clock = 1; int t = (int)(g_now - G.since); textc(NUM, 16, 436, y + 58, FMT("%d:%02d", t / 60, t % 60), TEXT); }
    y += 70;
    run_t *r = run_now(); mission_t *f = run_of(r, s); int mine = f && f == run_last(r);
    const char *seg[2] = {nw ? "Routes" : "Briefing", FMT("Challenges %d/12", __builtin_popcount(G.goals[s]))};
    float bw = f && (mine || f->hits >= 0) ? 104 : 0;
    segments(12, y, 448 - (bw > 0 ? bw + 8 : 0), 40, seg, 2, U.goals, A_SEG);
    if (bw > 0) button(460 - bw, y, bw, 40, 15, f->hits < 0 ? "Enter hits" : FMT("%d hits", f->hits), A_HITS, 0, f->hits < 0 && !here);
    y += 48;
    float bottom = U.VH - 10;
    if (U.goals) {
        scroll_begin(y, U.VH - y); float yy[2] = {y, y};
        for (int side = 0; side < 2; side++) {
            float x = side ? 240 : 12; text(NUM, 13, x, y + 12, FMT("%s %d/6", side ? "Expert" : "Normal", __builtin_popcount(G.goals[s] >> side * 6 & 63)), MUTED); yy[side] += 18;
            for (int i = side * 6; i < side * 6 + 6; i++) {
                int met = G.goals[s] >> i & 1; float th = para(BODY, 14, 0, 0, 180, GOAL[s][i], 0, 0, -1), h = fmaxf(46, th + 12);
                panel(x, yy[side], 220, h, met); press_light(A_GOAL, i, x, yy[side], 220, h, 0); check(x + 8, yy[side] + h / 2 - 10, 20, met, 0);
                para(BODY, 14, x + 34, yy[side] + (h - th) / 2, 180, GOAL[s][i], met ? SOFT : TEXT, 1, -1); hit(A_GOAL, i, x, yy[side], 220, h); yy[side] += h + 5;
            }
        }
        scroll_end(y, U.VH - y, fmaxf(yy[0], yy[1]) + 5); return;
    }
    // the radio: the advice types itself in
    int len = (int)strlen(S->tip), shown = (int)((g_now - U.type0) / .022); if (!here || shown >= len) shown = -1; else U.anim = 1;
    float th = para(BODY, 15, 0, 0, 372, S->tip, 0, 0, -1), h = fmaxf(48, th + 14); panel(12, y, 448, h, 0);
    for (int i = 0; i < 5; i++) { static const float still[5] = {.3f, .6f, .9f, .55f, .35f}; float t = (float)((g_now - U.type0) / .13), q = 24 * (shown < 0 ? still[i] : .25f + .7f * fabsf(sinf(t + (float)i * 1.7f) * cosf(t * .6f + (float)i))); rect(24 + (float)i * 6, y + h / 2 - q / 2, 3.4f, q, 1.7f, solid(ACCENT)); }
    para(BODY, 15, 66, y + (h - th) / 2, 372, S->tip, TEXT, 1, shown); hit(A_WHOLE, 0, 12, y, 448, h); y += h + 8;
    if (!nw) return;
    float ww[3] = {1, 1, 1}, sum = 0, x = 12, room = 448 - 8 * (float)(nw - 1), high = 0;
    for (int i = 0; i < nw; i++) { if (nw == 2 && strlen(S->w[i].how) > 70) ww[i] = 1.5f; sum += ww[i]; }
    for (int i = 0; i < nw; i++) high = fmaxf(high, 58 + para(BODY, 14, 0, 0, room * ww[i] / sum - 22, S->w[i].how, 0, 0, -1));
    h = fminf(bottom - y, fmaxf(high, nw > 1 ? 128 : 0));
    for (int i = 0; i < nw; i++) {
        const way_t *e = &S->w[i]; const stage_t *T = &ST[e->to]; int taken = f && f->next == e->to; float w = room * ww[i] / sum, tx = x + (nw < 3 ? 52 : 12);
        panel(x, y, w, h, taken); rect(x + 1, y + 8, 3, h - 16, 1.5f, solid(taken ? GREEN : LANE[T->lane])); press_light(A_STAGE, e->to, x, y, w, h, 0);
        if (nw < 3) mark(e->to, x + 28, y + 26, 13.5f);
        text(CAPS, 17, tx, y + 23, T->name, TEXT);
        text(NUM, 12, tx, y + 39, taken ? "Your route" : e->end == ACCOMPLISHED ? FMT("%s  \u2022  %s", WAY[T->lane], nw < 3 ? "Special goal" : "Special") : e->end == WARP ? FMT("%s  \u2022  Warp", WAY[T->lane]) : LANE_NAME[T->lane], taken ? GREEN : LANE[T->lane]);
        para(BODY, 14, x + 12, y + 48, w - 22, e->how, SOFT, 1, -1); hit(A_STAGE, e->to, x, y, w, h); x += w + 8;
    }
}
static float dial_x(int n, int end) { return 26 + 420 * fminf(1, (float)n / (float)end); }
static int dial_end(void) { int g = ST[run_last(run_now())->stage].hits; return g + (g / 2 > 60 ? g / 2 : 60); }
static void debrief(void) {
    mission_t *m = run_last(run_now()); if (!m) { U.report = 0; return; }
    const stage_t *S = &ST[m->stage]; int easy = G.mode == EASY_MODE, won = !easy && U.hits >= S->hits && U.back[0] && U.back[1] && U.back[2]; float y = 60;
    mark(m->stage, 38, y + 23, 17); text(CAPS, 24, 70, y + 22, FMT("%s report", S->name), TEXT);
    text(BODY, 14, 70, y + 41, U.hits == 0 ? "Copy the hits the game shows" : easy ? "No medals on Easy" : won ? "Medal earned" : U.hits < S->hits ? FMT("%d more for the medal", S->hits - U.hits) : "No medal: a wingmate went down", won ? GOLD : SOFT);
    if (!easy) { float k = 1; if (won) { float t = (float)((g_now - U.medal0) / .38); if (t < 1) { U.anim = 1; k = 1 + .7f * (1 - t) * (1 - t); } } medal(434, y + 23, 18 * k, won); }
    y += 56; panel(12, y, 448, 104, 0);
    static const int step[4] = {-10, -1, 1, 10}; static const float bx[4] = {22, 84, 328, 390};
    for (int i = 0; i < 4; i++) button(bx[i], y + 9, 58, 44, 18, step[i] > 0 ? FMT("+%d", step[i]) : FMT("\u2212%d", -step[i]), A_STEP, step[i], 0);
    textc(CAPS, 46, 234, y + 47, FMT("%d", U.hits), won ? GOLD : TEXT);
    int end = dial_end(); float dy = y + 84, a = dial_x(U.hits, end);
    rect(26, dy - 4, 420, 8, 4, solid(0xFF223759)); if (a > 27) rect(26, dy - 4, a - 26, 8, 4, solid(!easy && U.hits >= S->hits ? GOLD : ACCENT));
    if (!easy) { float g = dial_x(S->hits, end); rect(g - 1, dy - 9, 2, 18, 0, solid(GOLD)); star(g - 16, dy - 15, 5.5f, solid(GOLD)); text(NUM, 12, g - 8, dy - 11, FMT("%d", S->hits), GOLD); }
    circle(a, dy + 1, 11, solid(0x55000000)); circle(a, dy, 10, solid(TEXT)); hit(A_DIAL, 0, 12, dy - 18, 448, 38);
    y += 118; text(NUM, 13, 12, y + 10, "Who made it back? Tap anyone who went down", MUTED); y += 18;
    for (int i = 0; i < 3; i++) { float x = 12 + (float)i * 152; panel(x, y, 144, 44, 0); press_light(A_BACK, i, x, y, 144, 44, 0); check(x + 12, y + 12, 20, U.back[i], 1); text(NUM, 16, x + 42, y + 28, WING[i], U.back[i] ? TEXT : RED); hit(A_BACK, i, x, y, 144, 44); }
    y = U.VH - 54; button(12, y, 172, 44, 16, "Don't count it", A_DROP, 0, 0); button(192, y, 268, 44, 16, "Save report", A_SAVE, 0, 1);
}

static float my0, my1;
static float sx_(int s) { return 48 + 376 * (float)ST[s].col / 6; }
static float sy_(int s) { return my0 + 33 + (my1 - my0 - 70) * (ST[s].row - .1f) / .8f; }
static void leg(int a, int b, float w, uint32_t c, float upto, int dash) {   // a way between two stages; upto: the part drawn, 0..1
    float x0 = ux(sx_(a)), y0 = uy(sy_(a)), x1 = ux(sx_(b)), y1 = uy(sy_(b)), m = (x0 + x1) / 2, q[41][2], len = 0, seg[8][2]; int n = 0, ns = 0;
    for (int i = 0; i <= 40; i++) { float t = (float)i / 40, u = 1 - t; if (t > upto) break; q[n][0] = u * u * u * x0 + 3 * u * u * t * m + 3 * u * t * t * m + t * t * t * x1; q[n][1] = u * u * u * y0 + 3 * u * u * t * y0 + 3 * u * t * t * y1 + t * t * t * y1; n++; }
    if (!dash) { if (n > 1) stroke((const float (*)[2])q, n, w, 0, solid(c)); return; }
    for (int i = 0; i < n; i++) { if (i) len += hypotf(q[i][0] - q[i - 1][0], q[i][1] - q[i - 1][1]) / D; int on = fmodf(len, 13) < 7; if (on && ns < 8) { seg[ns][0] = q[i][0]; seg[ns][1] = q[i][1]; ns++; } if ((!on || i == n - 1) && ns) { if (ns > 1) stroke((const float (*)[2])seg, ns, w, 0, solid(c)); ns = 0; } }
}
static void map(void) {
    run_t *r = run_now(); mission_t *l = run_last(r); float x = 12, y = 57;
    x += figure(x, y, "This run", FMT("%d", run_total(r)), TEXT) + 22; x += figure(x, y, "Record", FMT("%d", log_record()), TEXT) + 22; if (G.mode != EASY_MODE) figure(x, y, "Medals", FMT("%d/%d", medals(), NS), GOLD);
    for (int i = 0; i < 3; i++) { float yy = y + 6 + (float)i * 13; rect(396, yy - 1, 16, 2.4f, 1, solid(LANE[2 - i])); text(BODY, 12, 418, yy + 4, WAY[2 - i], SOFT); }
    my0 = 88; my1 = U.VH - 66;
    float grown = 1; if (!U.drawn) { U.drawn = 1; U.leg0 = g_now; } { float t = (float)((g_now - U.leg0) / .9); if (t < 1) { grown = 1 - (1 - t) * (1 - t); U.anim = 1; } }
    for (int pass = 0; pass < 2; pass++) for (int s = 0; s < NS; s++) for (int i = 0; i < 3 && ST[s].w[i].to >= 0; i++) {   // the run's legs over the others
        int to = ST[s].w[i].to, ahead = l && l->stage == s && l->next == to, on = ahead, newest = ahead; uint32_t c = LANE[ST[to].lane] & 0xFFFFFF;
        for (int k = 0; r && k + 1 < r->n; k++) if (r->m[k].stage == s && r->m[k + 1].stage == to) { on = 1; newest = k + 2 == r->n && l->next < 0; }
        if (on != (pass == 1)) continue;
        float up = newest ? grown : 1;
        if (on) { leg(s, to, 9, c | 0x40000000, up, 0); leg(s, to, 3.5f, c | 0xFF000000, up, ahead); } else leg(s, to, s == U.picked ? 2.4f : 1.5f, c | (s == U.picked ? 0xCC000000 : 0x60000000), 1, 0);
    }
    int at = G.area >= 0 ? G.area : l ? l->next >= 0 ? l->next : l->stage : CORNERIA; float R = fmaxf(12, fminf(19, (my1 - my0) * .075f));
    for (int s = 0; s < NS; s++) {
        float cx = sx_(s), cy = sy_(s); mission_t *m = run_of(r, s);
        if (s == U.picked) for (int i = 0; i < 4; i++) { float a = i % 2 ? 1 : -1, b = i < 2 ? -1 : 1, q = R + 6, k = q * .45f, z[3][2] = {{ux(cx + a * q), uy(cy + b * (q - k))}, {ux(cx + a * q), uy(cy + b * q)}, {ux(cx + a * (q - k)), uy(cy + b * q)}}; stroke((const float (*)[2])z, 3, 2, 0, solid(TEXT)); }
        mark(s, cx, cy, R); textc(NUM, 13, cx, cy + R + 18, ST[s].name, m || s == U.picked ? TEXT : SOFT);
        if (m && m->hits >= 0) { const char *w = FMT("%d", m->hits); float hw = tw(NUM, 12, w) / 2; text(NUM, 12, cx - 11 - hw, cy + R + 31, w, m_medal(m) ? GOLD : TEXT); for (int i = 0; i < 3; i++) rect(cx - 11 + hw + 4 + (float)i * 6, cy + R + 23, 4, 8, 1, solid(m->back[i] ? GREEN : RED)); }
        if (has_medal(s)) { float k = 7 * (l && l->stage == s ? 2.2f - 1.2f * grown : 1); star(cx + R * .9f, cy - R * .8f, k * 1.45f, solid(0xFF0A1730)); star(cx + R * .9f, cy - R * .8f, k, solid(GOLD)); }
        if (s == at) { float a = cy - R - 8; p_new(); p_begin(); p_at(cx - 7, a - 8.4f); p_at(cx + 7, a - 8.4f); p_at(cx, a); p_fill(solid(GREEN)); }
        hit(A_PICK, s, cx - 32, cy - R - 12, 64, 2 * R + 40);
    }
    y = U.VH - 60; panel(12, y, 448, 52, 0); mark(U.picked, 40, y + 26, 14); text(CAPS, 18, 70, y + 23, ST[U.picked].name, TEXT); int best = log_best(U.picked, G.mode);
    text(BODY, 13, 70, y + 40, FMT("%s%s", G.mode == EASY_MODE ? LANE_NAME[ST[U.picked].lane] : FMT("Medal at %d hits", ST[U.picked].hits), best >= 0 ? FMT("  \u2022  Best %d", best) : has_medal(U.picked) ? "" : "  \u2022  Not flown yet"), SOFT);
    button(330, y + 6, 122, 40, 15, "Open mission", A_STAGE, U.picked, 1);
}
static void records(void) {
    float y = 58, x = 12; int met = 0; for (int i = 0; i < NS; i++) met += __builtin_popcount(G.goals[i]);
    scroll_begin(51, U.VH - 51);
    x += figure(x, y, "Best run", FMT("%d", log_record()), TEXT) + 24; if (G.mode != EASY_MODE) x += figure(x, y, "Medals", FMT("%d/%d", medals(), NS), GOLD) + 24; figure(x, y, "Challenges", FMT("%d/192", met), GREEN);
    button(364, y, 96, 36, 15, MODE[G.mode], A_TAB, T_OPTIONS, 0); y += 44;
    for (int s = 0; s < NS; s++) {
        float a = 12 + (float)(s % 4) * 113.5f, b = y + (float)(s / 4) * 53; int best = log_best(s, G.mode); panel(a, b, 107.5f, 47, has_medal(s)); press_light(A_STAGE, s, a, b, 107.5f, 47, 0); mark(s, a + 20, b + 23, 10.5f);
        if (has_medal(s)) { star(a + 30, b + 13, 8.5f, solid(0xFF10203E)); star(a + 30, b + 13, 6, solid(GOLD)); }
        text(NUM, 14, a + 39, b + 20, ST[s].name, TEXT); text(BODY, 13, a + 39, b + 37, best < 0 ? FMT("\u2013 / %d", ST[s].hits) : FMT("%d / %d", best, ST[s].hits), best >= ST[s].hits ? GOLD : MUTED); hit(A_STAGE, s, a, b, 107.5f, 47);
    }
    y += 4 * 53 + 8; text(NUM, 17, 12, y + 16, "Past runs", TEXT); y += 24;
    if (!G.nrun) { text(BODY, 14, 12, y + 13, "None yet. Fly a mission and your run shows up here by itself.", SOFT); y += 22; }
    int rec = log_record();
    for (int i = G.nrun - 1; i >= 0; i--) {
        run_t *r = &G.run[i]; int t = run_total(r); panel(12, y, 448, 82, 0); text(CAPS, 17, 24, y + 22, FMT("%d hits", t), t > 0 && t == rec ? GOLD : TEXT);
        time_t at = (time_t)r->at; struct tm tm; char d[40] = ""; if (localtime_r(&at, &tm)) strftime(d, sizeof d, "%b %e, %Y", &tm); textr(BODY, 13, 448, y + 21, FMT("%s  \u2022  %s", MODE[r->mode], d), MUTED);
        float w = 424.f / (float)(r->n > 7 ? r->n : 7), ty = y + 42;
        for (int k = 0; k + 1 < r->n; k++) lineu(24 + w * ((float)k + .5f), ty, 24 + w * ((float)k + 1.5f), ty, 2, LANE[ST[r->m[k + 1].stage].lane]);
        for (int k = 0; k < r->n; k++) { mission_t *m = &r->m[k]; float cx = 24 + w * ((float)k + .5f); mark(m->stage, cx, ty, 9); textc(BODY, 11.5f, cx, ty + 21, ST[m->stage].name, SOFT); textc(NUM, 12, cx, ty + 34, m->hits < 0 ? "\u2013" : FMT("%d", m->hits), m_medal(m) && r->mode != EASY_MODE ? GOLD : TEXT); }
        y += 88;
    }
    scroll_end(51, U.VH - 51, y + 6);
}
static void options(void) {
    float y = 60; panel(12, y, 448, 114, 0); text(NUM, 17, 24, y + 24, "Difficulty", TEXT); text(BODY, 14, 24, y + 44, "Match what you play on. Medals and best hits are kept apart for each.", SOFT);
    static const char *const n[3] = {"Easy", "Normal", "Expert"}; segments(24, y + 58, 424, 42, n, 3, G.mode == EASY_MODE ? 0 : G.mode == NORMAL ? 1 : 2, A_MODE); y += 122;
    static const char *const how = "It follows the game by itself: a mission opens its briefing, its results screen asks for your hits, and your route draws itself on the map.";
    float h = 38 + para(BODY, 14, 0, 0, 424, how, 0, 0, -1) + 8; panel(12, y, 448, h, 0); text(NUM, 17, 24, y + 24, "How this screen works", TEXT); para(BODY, 14, 24, y + 34, 424, how, SOFT, 1, -1); y += h + 8;
    static const char *const you = "Hits, wingmates and Challenge goals are yours to enter: tap the star, a goal or \"Enter hits\". Playing Challenge Mode? Pick \"Don't count it\" on the report.";
    h = 38 + para(BODY, 14, 0, 0, 424, you, 0, 0, -1) + 8; panel(12, y, 448, h, 0); text(NUM, 17, 24, y + 24, "What you fill in", TEXT); para(BODY, 14, 24, y + 34, 424, you, SOFT, 1, -1);
}

// ---------- what happens ----------
static void open_tab(int t) { if (U.tab != t) U.fade0 = g_now; U.tab = t; U.scroll = U.speed = 0; U.dirty = 1; }
static void open_stage(int s) { U.picked = s; U.goals = 0; U.type0 = g_now - 60; U.report = 0; open_tab(T_MISSION); U.scroll = 0; }
static void ask(mission_t *m) { U.report = 1; U.hits = m->hits > 0 ? m->hits : 0; for (int i = 0; i < 3; i++) U.back[i] = m->back[i]; U.medal0 = 0; open_tab(T_MISSION); }
static int won_now(void) { mission_t *m = run_last(run_now()); return m && G.mode != EASY_MODE && U.hits >= ST[m->stage].hits && U.back[0] && U.back[1] && U.back[2]; }
static void set_hits(int v) { int w = won_now(); U.hits = v < 0 ? 0 : v > 999 ? 999 : v; if (!w && won_now()) U.medal0 = g_now; }
static void event(const char *kind, const char *what) {
    run_t *r = run_now(); mission_t *l = run_last(r); long long at = (long long)time(NULL);
    if (!strcmp(kind, "left")) G.area = -1;
    else if (!strcmp(kind, "level")) {
        int venom = l && (l->stage == VENOM || l->stage == VENOM_2), before = !l ? -1 : venom && r->n > 1 ? r->m[r->n - 2].stage : l->stage, s = area_of(what, before);
        G.area = s;
        if (s < 0 && venom && strcasestr(what, "andross")) { G.area = l->stage; return; }   // the last fight's own level, of the same mission
        if (s < 0) { G.clocked = -1; return; }
        log_enter(s, at); save(); U.report = 0; U.picked = s; U.goals = 0; U.type0 = g_now; if (G.clocked != s) { G.clocked = s; G.since = g_now; }
        open_tab(T_MISSION); U.last_touch = g_now;
    } else if (!strcmp(kind, "result")) {   // the game shows the hits now: the moment to copy them
        int s = G.area >= 0 ? G.area : stage_named(what, strlen(what), -1); if (s >= 0 && l && l->stage == s) ask(l);
        U.last_touch = g_now;
    } else if (!strcmp(kind, "next")) {
        int s = log_next(what, at); if (s < 0) return;
        save(); U.drawn = 0; U.picked = s; if (!U.report) open_tab(T_MAP);
    }
}
static void follow(char *t) {   // nxhost_game_area's text: "<n> <kind> <what>" lines, those not taken yet
    char *last = NULL; unsigned top = 0; for (char *p = t; p && *p; p = (p = strchr(p, '\n')) ? p + 1 : NULL) { last = p; top = (unsigned)strtoul(last, NULL, 10); }
    if (top == G.seen) return;
    for (char *sv = NULL, *p = strtok_r(t, "\n", &sv); p; p = strtok_r(NULL, "\n", &sv)) { unsigned n = 0; char k[16] = "", w[128] = ""; if (sscanf(p, "%u %15s %127[^\n]", &n, k, w) < 2 || n <= G.seen) continue; G.seen = n; event(k, w); }
    U.dirty = 1;
}
static void act(int a, int v) {
    mission_t *l = run_last(run_now()); U.dirty = 1;
    switch (a) {
    case A_TAB: if (v == T_MISSION && U.tab == T_MISSION) U.report = 0; open_tab(v); break;
    case A_STAGE: open_stage(v); break;
    case A_PICK: if (U.picked == v) open_stage(v); else U.picked = v; break;
    case A_MEDAL: G.medal[G.mode & 1] ^= 1u << v; save(); break;
    case A_SEG: U.goals = v; U.scroll = 0; break;
    case A_HITS: { run_t *r = run_now(); mission_t *m = run_of(r, U.picked); if (m && m == l) ask(m); break; }
    case A_STEP: set_hits(U.hits + v); break;
    case A_BACK: { int w = won_now(); U.back[v] = !U.back[v]; if (!w && won_now()) U.medal0 = g_now; break; }
    case A_DROP: if (l) { if (l->next < 0) log_drop(); else l->hits = -1; } save(); U.report = 0; open_tab(T_MAP); break;
    case A_SAVE: if (l) { l->hits = U.hits; for (int i = 0; i < 3; i++) l->back[i] = (uint8_t)U.back[i]; if (m_medal(l) && G.mode != EASY_MODE) G.medal[G.mode] |= 1u << l->stage; } save(); U.report = 0; U.drawn = 0; open_tab(T_MAP); break;
    case A_GOAL: G.goals[U.picked] ^= (uint16_t)(1u << v); save(); break;
    case A_MODE: { G.mode = v == 0 ? EASY_MODE : v == 1 ? NORMAL : EXPERT; run_t *r = run_now(); if (r && !run_total(r)) r->mode = G.mode; save(); break; }   // a run just begun takes it too
    case A_WHOLE: U.type0 = g_now - 60; break;
    }
}
static void dial(float x) { int end = dial_end(); set_hits((int)fmaxf(0, fminf((float)end, roundf((x / D - 26) / 420 * (float)end)))); }
static void touch(int down, float x, float y) {
    double t = g_now; U.dirty = 1;
    if (down && U.dim) { U.dim = 0; U.last_touch = t; U.down = 2; return; }   // the first touch only wakes the screen
    U.last_touch = t;
    if (U.down == 2) { if (!down) U.down = 0; return; }
    if (down && !U.down) {
        U.down = 1; U.moved = 0; U.sx = x; U.sy = y; U.s0 = U.scroll; U.speed = 0; U.py = y; U.pt = t; U.press_act = A_NONE;
        for (int i = U.nh - 1; i >= 0; i--) { hit_t *h = &U.hit[i]; if (x >= h->x && x < h->x + h->w && y >= h->y && y < h->y + h->h) { U.press_act = h->act; U.press_arg = h->arg; break; } }
        if (U.press_act == A_DIAL) dial(x);
    } else if (down) {
        if (U.press_act == A_DIAL) { dial(x); return; }
        if (!U.moved && hypotf(x - U.sx, y - U.sy) > 9 * D) U.moved = 1;
        if (U.moved && U.room > 0) { U.scroll = fmaxf(0, fminf(U.room, U.s0 - (y - U.sy) / D)); if (t > U.pt) U.speed = .6f * U.speed + .4f * (float)(-(y - U.py) / D / (t - U.pt)); }
        U.py = y; U.pt = t;
    } else if (U.down) { U.down = 0; if (!U.moved) { U.speed = 0; if (U.press_act != A_DIAL) act(U.press_act, U.press_arg); } else if (t - U.pt > .08) U.speed = 0; }
}

// ================================================== for ci/aw/pnl_aw_stats.c ==================================================
int pnl_starfox_init(void) {
    char exe[1024], dir[1200]; const char *e = getenv("PNL_FONT_DIR");
    if (e) snprintf(dir, sizeof dir, "%s", e);
    else { ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1); if (n <= 0) return 0; exe[n] = 0; char *s = strrchr(exe, '/'); if (s) *s = 0; snprintf(dir, sizeof dir, "%s/../../share/peanuts-native/fonts/starfox", exe); }
    static const char *const name[FONTS] = {"body.ttf", "bold.ttf", "display.ttf"};
    for (int i = 0; i < FONTS; i++) {
        char p[1300]; snprintf(p, sizeof p, "%s/%s", dir, name[i]); FILE *f = fopen(p, "rb"); if (!f) { fprintf(stderr, "[companion] Star Fox: no %s\n", p); return 0; }
        fseek(f, 0, SEEK_END); long n = ftell(f); rewind(f); FT[i].d = n > 0 ? malloc((size_t)n) : NULL; int ok = FT[i].d && fread(FT[i].d, 1, (size_t)n, f) == (size_t)n; fclose(f);
        if (!ok || !stbtt_InitFont(&FT[i].f, FT[i].d, stbtt_GetFontOffsetForIndex(FT[i].d, 0))) return 0;
    }
    const char *s = getenv("PNL_STARFOX_SAVE"); if (s) snprintf(g_save, sizeof g_save, "%s", s);
    G.area = G.clocked = -1; load(); mission_t *l = run_last(run_now());
    U.tab = T_MAP; U.picked = l ? l->next >= 0 ? l->next : l->stage : CORNERIA; U.drawn = 1; U.dirty = 1; g_now = U.last_touch = now_s(); U.leg0 = U.type0 = U.fade0 = -100; return 1;
}
void pnl_starfox_touch(int down, float x, float y) {   // the picture's pixels, from the touchscreen's thread; a held finger's newest place only
    pthread_mutex_lock(&g_mu);
    if (g_nq > 1 && down && g_q[g_nq - 1].down && g_q[g_nq - 2].down) g_nq--;
    if (g_nq < 256) { g_q[g_nq].down = (uint8_t)down; g_q[g_nq].x = x; g_q[g_nq].y = y; g_nq++; }
    pthread_mutex_unlock(&g_mu);
}
static void draw(void) {
    memcpy(PX, BG, (size_t)W * H * 4); unclip(); U.nh = 0; U.clock = 0;
    if (U.tab == T_MAP) map(); else if (U.tab == T_RECORDS) records(); else if (U.tab == T_OPTIONS) options(); else if (U.report) debrief(); else briefing();
    unclip();
    float t = (float)((g_now - U.fade0) / .15); if (t < 1) { U.anim = 1; int k = (int)(256 * (.3f + .7f * fmaxf(0, t))); for (size_t i = (size_t)(50 * D) * (size_t)W, n = (size_t)W * H; i < n; i++) { uint32_t v = PX[i], b = BG[i]; PX[i] = 0xff000000u | (((v & 0xff00ff) * (uint32_t)k + (b & 0xff00ff) * (uint32_t)(256 - k)) >> 8 & 0xff00ff) | (((v & 0xff00) * (uint32_t)k + (b & 0xff00) * (uint32_t)(256 - k)) >> 8 & 0xff00); } }
    bar();
    if (U.dim) for (size_t i = 0, n = (size_t)W * H; i < n; i++) PX[i] = 0xff000000u | ((PX[i] >> 2 & 0x3f3f3f) + (PX[i] >> 4 & 0x0f0f0f));
}
// A turn of the page into px (XRGB8888, w x h): 1 when it was drawn anew. Cheap when nothing changed; called 60 times a second
int pnl_starfox_frame(uint32_t *px, int w, int h) {
    static double t_draw, t_area, t_fps; g_now = now_s(); PX = px;
    if (w != W || h != H || !BG) { W = w; H = h; D = fminf((float)w / 472, (float)h / 408); U.VH = (float)h / D; free(BG); BG = malloc((size_t)w * h * 4); if (!BG) return 0; PX = BG; background(); PX = px; U.dirty = 1; }
    pthread_mutex_lock(&g_mu); int n = g_nq; float q[256][3]; for (int i = 0; i < n; i++) { q[i][0] = g_q[i].down; q[i][1] = g_q[i].x; q[i][2] = g_q[i].y; } g_nq = 0; pthread_mutex_unlock(&g_mu);
    for (int i = 0; i < n; i++) { touch(q[i][0] > 0, q[i][1], q[i][2]); if (i + 1 < n && U.dirty) { draw(); } }   // (a second tap in the same turn meets the page the first one made)
    if (g_now - t_area > .25) { t_area = g_now; if (nxhost_game_area) { char b[1024] = ""; nxhost_game_area(b, sizeof b); if (*b) follow(b); } }
    if (g_now - t_fps > 1) { t_fps = g_now; float ft[256], sum = 0; int k = pn_ft_read(ft, 256), c = 0; for (int i = k - 1; i >= 0 && sum < 1000; i--) { sum += ft[i]; c++; } int v = sum > 0 ? (int)((float)c * 1000 / sum + .5f) : 0; if (v != U.fps) { U.fps = v; U.dirty = 1; } if (U.clock && !U.dim) U.dirty = 1; }
    if (!U.down && fabsf(U.speed) > 8 && U.room > 0) { float d = (float)(g_now - U.pt); if (d > .1f) d = .1f; U.pt = g_now; U.scroll = fmaxf(0, fminf(U.room, U.scroll + U.speed * d)); U.speed *= expf(-4 * d); U.dirty = 1; } else if (!U.down) U.speed = 0;
    int dim = g_now - U.last_touch > 600; if (dim != U.dim) { U.dim = dim; U.dirty = 1; }   // an AMOLED panel: dimmed after 10 minutes with no touch and no new mission
    if (!U.dirty && !(U.anim && g_now - t_draw > .03)) return 0;
    U.dirty = U.anim = 0; t_draw = g_now; draw(); return 1;
}
