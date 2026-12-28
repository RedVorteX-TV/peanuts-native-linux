// Peanuts Native for Linux: the bottom screen's stats page on Asterwake's Linux hosts, for a game with no companion package (as peanuts-run shows it for
// Peanuts: runtime/src/pnl_stats.c, Settings > Bottom screen stats). ci/aw/patch_stats.py puts pnl_stats.c into linux/shim and this file into linux/host, has
// hle_nvn.c's nvnQueuePresentTexture call pnl_aw_ft_note, and has companion_panel_start call pnl_aw_stats_start when the game has no package.
//   PNL_BOTTOM_STATS=1   the launcher's ask (no companion package, the game's Bottom screen switch on, Settings > Bottom screen stats on)
//   NX_COMPANION_PANEL   the connector to lease (as for a companion: "auto", the first one offered), 0: none
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "drmlease.h"
#include <dslease.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

int pnl_stats_init(void);                      // pnl_stats.c
void pnl_stats_draw(uint32_t *px, int w, int h);
void pnl_stats_touch(int down, float x, float y);
int pnl_stats_due(void);

// ---- the frame times (pnl_stats.c reads them with pn_ft_read, as from Peanuts' dm/peanuts/peanuts_frametime.c) ----
enum { FT_N = 512 };
static float g_ft[FT_N]; static unsigned g_ft_n; static uint64_t g_ft_last; static pthread_mutex_t g_ft_mu = PTHREAD_MUTEX_INITIALIZER;
static uint64_t now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec; }
void pnl_aw_ft_note(void) {   // a present of the game's (nvnQueuePresentTexture)
    uint64_t t = now_ns();
    pthread_mutex_lock(&g_ft_mu);
    if (g_ft_last) {
        uint64_t d = t - g_ft_last;
        if (d < 2000000000ull) { g_ft[g_ft_n % FT_N] = (float)((double)d / 1e6); g_ft_n++; }   // (a pause of 2 s or more, a load or the menu, is no frame time)
    }
    g_ft_last = t;
    pthread_mutex_unlock(&g_ft_mu);
}
int pn_ft_read(float *out, int n) {   // the newest n frame times (ms), oldest first; none once the game has shown nothing for 3 s
    pthread_mutex_lock(&g_ft_mu);
    int have = g_ft_n < FT_N ? (int)g_ft_n : FT_N;
    if (!g_ft_last || now_ns() - g_ft_last > 3000000000ull) have = 0;
    if (n > have) n = have;
    for (int i = 0; i < n; i++) out[i] = g_ft[(g_ft_n - (unsigned)n + (unsigned)i) % FT_N];
    pthread_mutex_unlock(&g_ft_mu);
    return n;
}

// ---- the page on the leased lower panel (as companion_panel.c puts a companion's page there) ----
static int g_st_w, g_st_h, g_st_rot;
static void on_touch(const struct dsl_touch_point *p, void *data) {   // its buttons, and a touch brings a dimmed page back
    (void)data; float u, v; dsl_touch_to_upright(p, g_st_rot, &u, &v); pnl_stats_touch(p->down, u * (float)g_st_w, v * (float)g_st_h);
}

// ---- Star Fox's own companion (PNL_COMPANION=starfox: ci/aw/pnl_starfox.c), in the stats page's place ----
int pnl_starfox_init(void);
int pnl_starfox_frame(uint32_t *px, int w, int h);
void pnl_starfox_touch(int down, float x, float y);
#ifdef PNL_RAIDERS   // in Splatoon Raiders' program alone (ci/aw/pnl_raiders.cpp)
int pnl_raiders_init(void);
int pnl_raiders_frame(uint32_t *px, int w, int h);
void pnl_raiders_touch(int down, float x, float y);
#endif
struct own_page { const char *name, *title; int (*init)(void), (*frame)(uint32_t *, int, int); void (*touch)(int, float, float); };
static const struct own_page g_own[] = {
    {"starfox", "Star Fox", pnl_starfox_init, pnl_starfox_frame, pnl_starfox_touch},
#ifdef PNL_RAIDERS
    {"raiders", "Splatoon Raiders", pnl_raiders_init, pnl_raiders_frame, pnl_raiders_touch},
#endif
};
static int g_sf_w, g_sf_h, g_sf_rot;
static void on_sf_touch(const struct dsl_touch_point *p, void *data) {
    const struct own_page *o = data; float u, v; dsl_touch_to_upright(p, g_sf_rot, &u, &v);
    o->touch(p->down, u * (float)g_sf_w, v * (float)g_sf_h);
}
static void *own_thread(void *arg) {
    const struct own_page *o = arg;
    pthread_setname_np(pthread_self(), "pnl-companion");
    for (int i = 0; i < 600; i++) { pthread_mutex_lock(&g_ft_mu); unsigned n = g_ft_n; pthread_mutex_unlock(&g_ft_mu); if (n >= 2) break; struct timespec s = {0, 100000000}; nanosleep(&s, NULL); }
    const char *want = getenv("NX_COMPANION_PANEL");
    if (!drmlease_open(want && *want ? want : "auto", &g_sf_w, &g_sf_h)) { fprintf(stderr, "[companion] %s: no lower panel leased\n", o->title); return NULL; }
    g_sf_rot = drmlease_rotation();
    uint32_t *pic = calloc((size_t)g_sf_w * g_sf_h, 4);
    if (!pic) { drmlease_close(); return NULL; }
    const char *touch = getenv("NX_COMPANION_TOUCH");
    struct dsl_touch_thread *touches = dsl_touch_thread_start(touch && *touch ? touch : "bottom_touchscreen", on_sf_touch, (void *)o);
    fprintf(stderr, "[companion] %s: its companion is on the leased panel, %dx%d\n", o->title, g_sf_w, g_sf_h);
    while (drmlease_alive()) { drmlease_present(pic, g_sf_w, o->frame(pic, g_sf_w, g_sf_h)); struct timespec s = {0, 16000000}; nanosleep(&s, NULL); }
    if (touches) dsl_touch_thread_stop(touches);
    drmlease_close(); free(pic);
    return NULL;
}

static void *stats_thread(void *arg) {
    (void)arg;
    pthread_setname_np(pthread_self(), "pnl-stats");
    setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 10);   // behind the game's threads
    // after the game's first frames, as a companion opens its package once the game has drawn
    for (int i = 0; i < 600; i++) { pthread_mutex_lock(&g_ft_mu); unsigned n = g_ft_n; pthread_mutex_unlock(&g_ft_mu); if (n >= 2) break; struct timespec s = {0, 100000000}; nanosleep(&s, NULL); }
    if (!pnl_stats_init()) { fprintf(stderr, "[companion] stats page: no font: the lower panel stays as it is\n"); return NULL; }
    const char *want = getenv("NX_COMPANION_PANEL");
    int w = 0, h = 0;
    if (!drmlease_open(want && *want ? want : "auto", &w, &h)) { fprintf(stderr, "[companion] stats page: no lower panel leased\n"); return NULL; }
    g_st_w = w; g_st_h = h; g_st_rot = drmlease_rotation();
    uint32_t *page = calloc((size_t)w * h, 4), *pic = calloc((size_t)w * h, 4);
    if (!page || !pic) { drmlease_close(); free(page); free(pic); return NULL; }
    const char *touch = getenv("NX_COMPANION_TOUCH");
    struct dsl_touch_thread *touches = dsl_touch_thread_start(touch && *touch ? touch : "bottom_touchscreen", on_touch, NULL);
    fprintf(stderr, "[companion] no companion package: the stats page is on the leased panel, %dx%d\n", w, h);
    uint64_t next = 0;
    while (drmlease_alive()) {
        uint64_t t = now_ns(); int changed = 0;
        if (t >= next || pnl_stats_due()) {   // 2 times a second, as peanuts-run draws it, and at a touch
            pnl_stats_draw(page, w, h);
            for (size_t i = 0, n = (size_t)w * h; i < n; i++) { uint32_t v = page[i]; pic[i] = (v & 0xff) << 16 | (v & 0xff00) | (v >> 16 & 0xff); }   // R, G, B bytes -> XRGB8888
            changed = 1; next = t + 500000000ull;
        }
        drmlease_present(pic, w, changed);
        struct timespec s = {0, 16000000}; nanosleep(&s, NULL);
    }
    if (touches) dsl_touch_thread_stop(touches);
    drmlease_close(); free(page); free(pic);
    return NULL;
}

void pnl_aw_stats_start(void) {
    const char *on = getenv("PNL_BOTTOM_STATS"), *want = getenv("NX_COMPANION_PANEL"), *own = getenv("PNL_COMPANION");
    if (own && !(want && !strcmp(want, "0"))) for (size_t i = 0; i < sizeof g_own / sizeof *g_own; i++) if (!strcmp(own, g_own[i].name)) {
        if (!g_own[i].init()) break;   // (no letters: the stats page)
        pthread_t s; if (pthread_create(&s, NULL, own_thread, (void *)&g_own[i]) == 0) pthread_detach(s);
        return;
    }
    if (!on || atoi(on) != 1 || (want && !strcmp(want, "0"))) return;
    pthread_t t;
    if (pthread_create(&t, NULL, stats_thread, NULL) == 0) pthread_detach(t);
}
