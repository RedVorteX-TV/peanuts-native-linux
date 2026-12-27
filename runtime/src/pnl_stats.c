// The bottom screen's stats page for a game with no companion (the Android app's StatsView: Settings > Library > Games without a companion: Stats).
// pnl_companion.c calls pnl_stats_draw 2 times a second and hands the picture to peanuts-bottom through the same shared file a companion's page uses.
//
//   header:  the game's name, and pills: the console mode (DOCKED / HANDHELD), the GPU driver, the state (COOL / WARM / HOT from the SoC's temperature)
//   the frame rate (big), with the frame time and the 1% low beside it
//   a frame-time graph: the last 30 s, the worst frame of each half second, with the 30 and 60 fps lines
//   tiles: frame time, 1% low, GPU (load from the engine's frame times, clock), CPU (fastest core's clock and its cap), temperature, power (watts, battery %),
//          RAM (the game's and the system's), the run's time
//
// Burn-in guard (the Thor's bottom screen is AMOLED and this page stays up for hours), as on Android: a black page, the page moves round a circle of 8 px
// (a step every 30 s), and it dims after 10 minutes without a touch; a touch brings it back.
//
// SPDX-License-Identifier: GPL-3.0-or-later
#define _GNU_SOURCE
#include <ctype.h>
#include <dirent.h>
#include <math.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "../third_party/stb_truetype.h"

int pn_ft_read(float *out_ms, int n);                       // dm/peanuts/peanuts_frametime.c: the newest frame times, oldest first
int nxhost_fps_cap_status(char *buf, int n) __attribute__((weak));
#include "pnl_menu.h"   // the page's touch buttons do what the in-game menu does (pnl_menu_quick)

static struct {
    int ok; stbtt_fontinfo bold, reg; unsigned char *bold_data, *reg_data;
    double t0, last_sample, last_dev, last_touch;
    // 30 s of history: 60 half-second buckets (the worst frame time in each), newest last
    float worst[60]; int nb; double bucket_t; float bucket_worst;
    float fps, ft_avg, low1;
    // devices
    double gpu_t_prev; float gpu_load, gpu_mhz; int gpu_seen;
    float cpu_ghz, cpu_cap_ghz, temp_c, temp_peak, watts, rss_mb, sys_used_mb, sys_total_mb; int batt, charging, have_power;
    char title[128], driver[48], mode[16];
    // touch: the buttons as last drawn, what is held, the cheats page and how far it is scrolled
    struct { float x, y, w, h; int what; } hit[40]; int nhit, held, moved, page; float s, tx, ty, ly, scroll, scroll_max; double again; int dirty, asleep;
} S;
enum { HIT_CHEATS = 100, HIT_BACK, HIT_CHEAT0 = 200 };   // (below 100: PNL_QUICK_*)

static double now_s(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }

static unsigned char *slurp(const char *path) {
    FILE *f = fopen(path, "rb"); if (!f) return NULL;
    fseek(f, 0, SEEK_END); long n = ftell(f); fseek(f, 0, SEEK_SET);
    unsigned char *d = n > 0 ? malloc((size_t)n) : NULL;
    if (d && fread(d, 1, (size_t)n, f) != (size_t)n) { free(d); d = NULL; }
    fclose(f); return d;
}
static int load_font(stbtt_fontinfo *fi, unsigned char **data, const char *dir, const char *const names[]) {
    char p[1200];
    for (int i = 0; names[i]; i++) {
        snprintf(p, sizeof p, "%s/%s", dir, names[i]);
        if ((*data = slurp(p)) && stbtt_InitFont(fi, *data, stbtt_GetFontOffsetForIndex(*data, 0))) return 1;
        free(*data); *data = NULL;
    }
    return 0;
}
// a small text file's first line, as a number (0 when it does not read)
static double read_num(const char *path) {
    FILE *f = fopen(path, "r"); if (!f) return 0;
    double v = 0; if (fscanf(f, "%lf", &v) != 1) v = 0; fclose(f); return v;
}
static int read_line(const char *path, char *out, size_t n) {
    FILE *f = fopen(path, "r"); if (!f) return 0;
    int ok = fgets(out, (int)n, f) != NULL; fclose(f);
    if (ok) { size_t l = strlen(out); while (l && (out[l - 1] == '\n' || out[l - 1] == ' ')) out[--l] = 0; }
    return ok;
}

int pnl_stats_init(void) {
    if (S.ok) return 1;
    char exe[1024]; ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
    if (n <= 0) return 0;
    exe[n] = 0; char *sl = strrchr(exe, '/'); if (sl) *sl = 0;
    char dir[1100]; snprintf(dir, sizeof dir, "%s/../share/peanuts-native/fonts", exe);
    static const char *const bold[] = {"Inter-SemiBold.ttf", "InterDisplay-Bold.ttf", "Inter-Regular.ttf", "standard.ttf", NULL};
    static const char *const reg[] = {"Inter-Regular.ttf", "Inter-SemiBold.ttf", "standard.ttf", NULL};
    if (!load_font(&S.bold, &S.bold_data, dir, bold) || !load_font(&S.reg, &S.reg_data, dir, reg)) {
        fprintf(stderr, "[peanuts-run] bottom stats: no font in %s: no stats page\n", dir); return 0;
    }
    const char *t = getenv("PNL_TITLE"); snprintf(S.title, sizeof S.title, "%s", t && *t ? t : "Peanuts Native");
    const char *m = getenv("DM_OPMODE"); snprintf(S.mode, sizeof S.mode, "%s", m && atoi(m) == 1 ? "DOCKED" : "HANDHELD");
    // the GPU driver: the launcher's choice is a Vulkan ICD file (…/turnip-<name>/freedreno_icd.json or <name>.json); none: the system's
    const char *icd = getenv("VK_DRIVER_FILES"); if (!icd || !*icd) icd = getenv("VK_ICD_FILENAMES");
    snprintf(S.driver, sizeof S.driver, "SYSTEM DRIVER");
    if (icd && *icd) {
        char p[512]; snprintf(p, sizeof p, "%s", icd); char *c = strchr(p, ':'); if (c) *c = 0;
        char *b = strrchr(p, '/'); const char *name = b ? b + 1 : p;
        if (!strcmp(name, "freedreno_icd.json") && b) { *b = 0; char *b2 = strrchr(p, '/'); name = b2 ? b2 + 1 : p; }
        char nm[48]; snprintf(nm, sizeof nm, "%s", name); char *dot = strstr(nm, ".json"); if (dot) *dot = 0;
        for (char *q = nm; *q; q++) { *q = (char)toupper((unsigned char)*q); if (*q == '_' || *q == '-') *q = ' '; }
        if (*nm) snprintf(S.driver, sizeof S.driver, "%s", nm);
    }
    S.t0 = now_s(); S.last_touch = S.t0; S.ok = 1;
    return 1;
}

static int hit_at(float x, float y) { for (int i = 0; i < S.nhit; i++) if (x >= S.hit[i].x && x < S.hit[i].x + S.hit[i].w && y >= S.hit[i].y && y < S.hit[i].y + S.hit[i].h) return S.hit[i].what; return -1; }
static void hit_add(float x, float y, float w, float h, int what) { if (S.nhit < 40) { S.hit[S.nhit].x = x; S.hit[S.nhit].y = y; S.hit[S.nhit].w = w; S.hit[S.nhit].h = h; S.hit[S.nhit++].what = what; } }
// A finger on the page (its pixels). A tap that starts and ends on a button presses it, a drag scrolls the cheats; the first touch on a dimmed page only wakes it
void pnl_stats_touch(int down, float x, float y) {
    double t = now_s();
    if (down && !S.held) { S.asleep = t - S.last_touch > 600; S.held = 1; S.moved = 0; S.tx = x; S.ty = S.ly = y; S.dirty = 1; }
    else if (down) {
        if (fabsf(x - S.tx) + fabsf(y - S.ty) > 24 * S.s) S.moved = 1;
        if (S.moved && S.page && !S.asleep) { float v = S.scroll - (y - S.ly); S.scroll = v < 0 ? 0 : v > S.scroll_max ? S.scroll_max : v; S.dirty = 1; }
        S.ly = y;
    } else if (S.held) {
        S.held = 0; int w = S.moved || S.asleep ? -1 : hit_at(S.tx, S.ty);
        if (w >= HIT_CHEAT0) pnl_menu_cheat_flip(w - HIT_CHEAT0);
        else if (w == HIT_BACK) S.page = 0;
        else if (w == HIT_CHEATS) { S.page = 1; S.scroll = 0; }
        else if (w >= 0) pnl_menu_quick(w);
        S.dirty = 1; if (w >= 0) S.again = t + 0.15;   // drawn again once the game's side has done it
    }
    S.last_touch = t;
}
int pnl_stats_due(void) {   // the page wants to be drawn now, ahead of its half second
    if (S.dirty) { S.dirty = 0; return 1; }
    if (S.again > 0 && now_s() >= S.again) { S.again = 0; return 1; }
    return 0;
}

// ---- sampling ----
static void sample_frames(double t) {
    static float ft[512];
    int n = pn_ft_read(ft, 512);
    // the last second's frames: frame rate and average frame time
    float sum = 0; int k = 0;
    for (int i = n - 1; i >= 0 && sum < 1000.f; i--) { sum += ft[i]; k++; }
    S.fps = sum > 0 ? k * 1000.f / sum : 0; S.ft_avg = k ? sum / k : 0;
    if (n == 0 || t - S.last_sample > 3) S.fps = 0;
    // the frames since the last sample (by their time), into the half-second bucket
    float span = (float)((t - S.last_sample) * 1000.0); if (span > 1000) span = 1000;
    float acc = 0, worst = 0;
    for (int i = n - 1; i >= 0 && acc < span; i--) { acc += ft[i]; if (ft[i] > worst) worst = ft[i]; }
    if (worst > S.bucket_worst) S.bucket_worst = worst;
    if (t - S.bucket_t >= 0.5) {
        if (S.nb < 60) S.worst[S.nb++] = S.bucket_worst;
        else { memmove(S.worst, S.worst + 1, 59 * sizeof S.worst[0]); S.worst[59] = S.bucket_worst; }
        S.bucket_worst = 0; S.bucket_t = t;
    }
    // 1% low over the frames there are (up to ~8 s): the 99th percentile frame time
    if (n >= 20) {
        static float srt[512]; memcpy(srt, ft, (size_t)n * sizeof ft[0]);
        for (int i = 1; i < n; i++) { float v = srt[i]; int j = i - 1; while (j >= 0 && srt[j] > v) { srt[j + 1] = srt[j]; j--; } srt[j + 1] = v; }
        float p99 = srt[(int)(n * 0.99f) < n ? (int)(n * 0.99f) : n - 1];
        S.low1 = p99 > 0 ? 1000.f / p99 : 0;
    }
    S.last_sample = t;
}

// The GPU's load, from the engine's own times of its frames. Not from the DRM descriptors' fdinfo, as before: for each read the kernel walks every buffer the game has with
// the table locked that a submission to the GPU needs too, so once a second the game's drawing stood still for it (Splatoon Raiders: frames of 100 ms and more with the GPU idle)
double mtl_gpu_ms(uint64_t f) __attribute__((weak));   // vka_exec.c: a finished frame's time on the GPU, -1 when it is not in (yet)
uint64_t vka_frame(void) __attribute__((weak));
static void sample_gpu(double t) {
    static uint64_t next; static char clk[300]; static int looked;
    if (mtl_gpu_ms && vka_frame) {
        uint64_t f = vka_frame(), to = f > 8 ? f - 8 : 0; double ms = 0;   // (a frame's time comes in a few frames late)
        if (next + 60 < to) next = to > 60 ? to - 60 : 0;   // (the engine keeps the newest frames' times only)
        for (; next < to; next++) { double g = mtl_gpu_ms(next); if (g > 0) ms += g; }
        if (S.gpu_seen && t > S.gpu_t_prev) { float l = (float)(ms / ((t - S.gpu_t_prev) * 1e3) * 100.0); S.gpu_load = l > 100 ? 100 : l; }
        S.gpu_t_prev = t; S.gpu_seen = 1;
    }
    if (!looked) {   // devfreq: the GPU's clock in Hz
        looked = 1; DIR *dv = opendir("/sys/class/devfreq"); struct dirent *e;
        if (dv) { while ((e = readdir(dv))) if (strstr(e->d_name, "gpu")) snprintf(clk, sizeof clk, "/sys/class/devfreq/%s/cur_freq", e->d_name); closedir(dv); }
    }
    if (*clk) { double v = read_num(clk); if (v > 0) S.gpu_mhz = (float)(v / 1e6); }
}
static void sample_devices(void) {
    // CPU: the fastest core's clock now, and the cap on it
    float best = 0, cap = 0;
    for (int c = 0; c < 16; c++) {
        char p[128]; snprintf(p, sizeof p, "/sys/devices/system/cpu/cpu%d/cpufreq/scaling_cur_freq", c);
        double v = read_num(p); if (v <= 0) continue;
        if (v / 1e6 > best) { best = (float)(v / 1e6); snprintf(p, sizeof p, "/sys/devices/system/cpu/cpu%d/cpufreq/scaling_max_freq", c); cap = (float)(read_num(p) / 1e6); }
    }
    S.cpu_ghz = best; S.cpu_cap_ghz = cap;
    // temperature: the hottest CPU / GPU zone (any zone where none is named so)
    static short zone[128]; static int nz = -1, named;   // the zones that count, found once: a read of some takes the kernel a while
    if (nz < 0) {
        nz = 0;
        for (int all = 0; all < 2 && !nz; all++) for (int z = 0; z < 128; z++) {
            char p[128], ty[64]; snprintf(p, sizeof p, "/sys/class/thermal/thermal_zone%d/type", z);
            if (!read_line(p, ty, sizeof ty)) { if (z > 8) break; continue; }
            for (char *q = ty; *q; q++) *q = (char)tolower((unsigned char)*q);
            if (all || strstr(ty, "cpu") || strstr(ty, "gpu") || strstr(ty, "soc")) { zone[nz++] = (short)z; named = !all; }
        }
    }
    float hot = 0, any_hot = 0;
    for (int i = 0; i < nz; i++) {
        char p[128]; snprintf(p, sizeof p, "/sys/class/thermal/thermal_zone%d/temp", zone[i]);
        double v = read_num(p) / 1000.0; if (v <= 0 || v > 150) continue;
        if (v > any_hot) any_hot = (float)v;
        if (named && v > hot) hot = (float)v;
    }
    S.temp_c = hot > 0 ? hot : any_hot; if (S.temp_c > S.temp_peak) S.temp_peak = S.temp_c;
    // battery: level, charging, power in watts
    S.have_power = 0;
    DIR *d = opendir("/sys/class/power_supply");
    if (d) { struct dirent *e;
        while ((e = readdir(d))) {
            if (e->d_name[0] == '.') continue;
            char p[300], ty[32], st[32] = ""; snprintf(p, sizeof p, "/sys/class/power_supply/%s/type", e->d_name);
            if (!read_line(p, ty, sizeof ty) || strcmp(ty, "Battery")) continue;
            snprintf(p, sizeof p, "/sys/class/power_supply/%s/capacity", e->d_name); S.batt = (int)read_num(p);
            snprintf(p, sizeof p, "/sys/class/power_supply/%s/status", e->d_name); read_line(p, st, sizeof st); S.charging = !strcmp(st, "Charging") || !strcmp(st, "Full");
            snprintf(p, sizeof p, "/sys/class/power_supply/%s/power_now", e->d_name); double w = fabs(read_num(p)) / 1e6;
            if (w <= 0) { snprintf(p, sizeof p, "/sys/class/power_supply/%s/current_now", e->d_name); double i = fabs(read_num(p));
                          snprintf(p, sizeof p, "/sys/class/power_supply/%s/voltage_now", e->d_name); double v = read_num(p); w = i * v / 1e12; }
            S.watts = (float)w; S.have_power = 1; break;
        }
        closedir(d); }
    // RAM: the game's (resident) and the system's in use / total
    FILE *f = fopen("/proc/self/status", "r"); char line[256];
    if (f) { while (fgets(line, sizeof line, f)) if (!strncmp(line, "VmRSS:", 6)) S.rss_mb = (float)(strtod(line + 6, NULL) / 1024); fclose(f); }
    double tot = 0, avail = 0; f = fopen("/proc/meminfo", "r");
    if (f) { while (fgets(line, sizeof line, f)) { if (!strncmp(line, "MemTotal:", 9)) tot = strtod(line + 9, NULL); else if (!strncmp(line, "MemAvailable:", 13)) avail = strtod(line + 13, NULL); } fclose(f); }
    S.sys_total_mb = (float)(tot / 1024); S.sys_used_mb = (float)((tot - avail) / 1024);
}

static pthread_mutex_t g_dev = PTHREAD_MUTEX_INITIALIZER; static double g_dev_t;
static void devices(double t) { pthread_mutex_lock(&g_dev); if (g_dev_t <= 0 || t - g_dev_t >= 0.9) { sample_devices(); g_dev_t = t; } pthread_mutex_unlock(&g_dev); }
void pnl_vitals(int *batt, int *charging, float *temp) { devices(now_s()); *batt = S.have_power ? S.batt : -1; *charging = S.charging; *temp = S.temp_c; }   // the in-game menu's corner

// ---- drawing (RGBA, opaque) ----
typedef struct { float r, g, b, a; } col;
static col BG = {0, 0, 0, 1}, CARD = {.075f, .075f, .085f, 1}, LINE = {.2f, .2f, .22f, 1}, TXT = {1, 1, 1, 1}, DIM = {.55f, .55f, .58f, 1},
                 GREEN = {.29f, .87f, .5f, 1}, ORANGE = {1, .62f, .2f, 1}, RED = {1, .33f, .33f, 1}, BLUE = {.4f, .65f, 1, 1};
static void theme(void) {   // the launcher's Settings › Theme: violet cards on the same black
    static int done; if (done) return; done = 1; const char *e = getenv("PNL_THEME"); if (!e || strcmp(e, "galaxy")) return;
    CARD = (col){.088f, .070f, .170f, 1}; LINE = (col){.235f, .200f, .380f, 1}; DIM = (col){.655f, .635f, .775f, 1}; BLUE = (col){.655f, .545f, .98f, 1};
}
static inline void blend(uint32_t *d, col c, float cov) {
    float a = c.a * cov; if (a <= 0) return; if (a > 1) a = 1;
    uint32_t v = *d; float dr = (v & 255) / 255.f, dg = (v >> 8 & 255) / 255.f, db = (v >> 16 & 255) / 255.f;
    dr = c.r * a + dr * (1 - a); dg = c.g * a + dg * (1 - a); db = c.b * a + db * (1 - a);
    *d = (uint32_t)(dr * 255 + .5f) | (uint32_t)(dg * 255 + .5f) << 8 | (uint32_t)(db * 255 + .5f) << 16 | 0xff000000u;
}
static void rrect(uint32_t *px, int W, int H, float x, float y, float w, float h, float rad, col c) {
    int x0 = (int)floorf(x), y0 = (int)floorf(y), x1 = (int)ceilf(x + w), y1 = (int)ceilf(y + h);
    if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0; if (x1 > W) x1 = W; if (y1 > H) y1 = H;
    if (rad > w / 2) rad = w / 2; if (rad > h / 2) rad = h / 2;
    // a row's middle, where only the height counts: one value, written at once when it covers whole pixels
    int m0 = (int)ceilf(x + rad - .5f), m1 = (int)floorf(x + w - rad - .5f) + 1; if (m0 < x0) m0 = x0; if (m1 > x1) m1 = x1;
    uint32_t solid = (uint32_t)(c.r * 255 + .5f) | (uint32_t)(c.g * 255 + .5f) << 8 | (uint32_t)(c.b * 255 + .5f) << 16 | 0xff000000u;
    for (int j = y0; j < y1; j++) for (int i = x0; i < x1; i++) {
        float cx = i + .5f, cy = j + .5f;
        if (i == m0 && m1 > m0 && c.a >= 1 && fmaxf(fmaxf(y + rad - cy, cy - (y + h - rad)), 0) - rad <= -.5f) {
            for (uint32_t *d = &px[(size_t)j * W + i], *e = d + (m1 - m0); d < e; d++) *d = solid;
            i = m1 - 1; continue;
        }
        float qx = fmaxf(fmaxf(x + rad - cx, cx - (x + w - rad)), 0), qy = fmaxf(fmaxf(y + rad - cy, cy - (y + h - rad)), 0);
        float dd = sqrtf(qx * qx + qy * qy) - rad;
        float cov = dd <= -.5f ? 1 : dd >= .5f ? 0 : .5f - dd;
        if (cov > 0) blend(&px[(size_t)j * W + i], c, cov);
    }
}
static int utf8_next(const unsigned char **s) {
    const unsigned char *p = *s; int c = *p++;
    if (c >= 0xc0 && c < 0xe0 && (p[0] & 0xc0) == 0x80) { c = (c & 0x1f) << 6 | (p[0] & 0x3f); p += 1; }
    else if (c >= 0xe0 && c < 0xf0 && (p[0] & 0xc0) == 0x80 && (p[1] & 0xc0) == 0x80) { c = (c & 0x0f) << 12 | (p[0] & 0x3f) << 6 | (p[1] & 0x3f); p += 2; }
    else if (c >= 0x80) c = '?';
    *s = p; return c;
}
static float text_w(stbtt_fontinfo *f, float size, const char *s) {
    float sc = stbtt_ScaleForPixelHeight(f, size), x = 0;
    const unsigned char *p = (const unsigned char *)s;
    while (*p) { int c = utf8_next(&p), adv, lsb; stbtt_GetCodepointHMetrics(f, c, &adv, &lsb); x += adv * sc; }
    return x;
}
// A letter's picture, kept: the page uses few letters at few sizes
typedef struct { const stbtt_fontinfo *f; float size; int cp, adv, x0, y0, gw, gh; unsigned char *g; } glyph;
static const glyph *glyph_of(stbtt_fontinfo *f, float size, int cp) {
    enum { N = 1024 }; static glyph tab[N]; static int used;
    uint32_t h; memcpy(&h, &size, 4); h = (h ^ (uint32_t)cp * 0x9E3779B1u ^ (f == &S.bold ? 0x5bd1e995u : 0)) * 0x85EBCA6Bu; h ^= h >> 15;
    for (unsigned k = 0; k < N; k++) {
        glyph *e = &tab[(h + k) % N];
        if (e->f == f && e->size == size && e->cp == cp) return e;
        if (e->f) continue;
        if (used >= N * 3 / 4) { for (int i = 0; i < N; i++) free(tab[i].g); memset(tab, 0, sizeof tab); used = 0; e = &tab[h % N]; }
        float sc = stbtt_ScaleForPixelHeight(f, size); int lsb, x1, y1;
        e->f = f; e->size = size; e->cp = cp; used++;
        stbtt_GetCodepointHMetrics(f, cp, &e->adv, &lsb); stbtt_GetCodepointBitmapBox(f, cp, sc, sc, &e->x0, &e->y0, &x1, &y1);
        e->gw = x1 - e->x0; e->gh = y1 - e->y0;
        if (e->gw > 0 && e->gh > 0 && (e->g = malloc((size_t)e->gw * e->gh))) stbtt_MakeCodepointBitmap(f, e->g, e->gw, e->gh, e->gw, sc, sc, cp);
        return e;
    }
    return NULL;
}
static void text(uint32_t *px, int W, int H, stbtt_fontinfo *f, float size, float x, float y, const char *s, col c) {
    float sc = stbtt_ScaleForPixelHeight(f, size);
    const unsigned char *p = (const unsigned char *)s;
    while (*p) {
        const glyph *g = glyph_of(f, size, utf8_next(&p)); if (!g) continue;
        if (g->g) {
            int ox = (int)floorf(x) + g->x0, oy = (int)floorf(y) + g->y0;
            for (int j = 0; j < g->gh; j++) { int yy = oy + j; if (yy < 0 || yy >= H) continue;
                for (int i = 0; i < g->gw; i++) { int xx = ox + i; if (xx < 0 || xx >= W) continue;
                    unsigned char v = g->g[j * g->gw + i]; if (v) blend(&px[(size_t)yy * W + xx], c, v / 255.f); } }
        }
        x += g->adv * sc;
    }
}
// a pill: its text, filled with a faint tint of its colour; returns its width
static float pill(uint32_t *px, int W, int H, float s, float x, float y, const char *t, col c) {
    float fs = 22 * s, w = text_w(&S.bold, fs, t) + 28 * s, h = 40 * s;
    col tint = {c.r * .18f, c.g * .18f, c.b * .18f, 1};
    rrect(px, W, H, x, y, w, h, h / 2, tint);
    text(px, W, H, &S.bold, fs, x + 14 * s, y + h / 2 + fs * .36f, t, c);
    return w;
}
static void tile(uint32_t *px, int W, int H, float s, float x, float y, float w, float h, const char *label, const char *value, const char *sub, float meter, col mc) {
    rrect(px, W, H, x, y, w, h, 20 * s, CARD);
    text(px, W, H, &S.bold, 20 * s, x + 20 * s, y + 38 * s, label, DIM);
    text(px, W, H, &S.bold, 46 * s, x + 20 * s, y + 96 * s, value, TXT);
    if (sub && *sub) text(px, W, H, &S.reg, 21 * s, x + 20 * s, y + 130 * s, sub, DIM);
    if (meter >= 0) {
        float mw = w - 40 * s, my = y + h - 22 * s;
        rrect(px, W, H, x + 20 * s, my, mw, 7 * s, 3.5f * s, LINE);
        if (meter > 1) meter = 1;
        if (meter > 0) rrect(px, W, H, x + 20 * s, my, fmaxf(mw * meter, 7 * s), 7 * s, 3.5f * s, mc);
    }
}

static int target_fps(void) {
    if (nxhost_fps_cap_status) { char b[128] = ""; int cap = nxhost_fps_cap_status(b, sizeof b); if (cap > 0) return cap; }
    const char *e = getenv("DM_FPS_TARGET"); int v = e ? atoi(e) : 0;
    return v > 0 ? v : 0;
}

static void fit_text(stbtt_fontinfo *f, float size, char *t, float w) {   // too long: cut with "..."
    if (text_w(f, size, t) <= w) return;
    size_t l = strlen(t); char u[200];
    while (l > 0) { l--; while (l > 0 && ((unsigned char)t[l] & 0xc0) == 0x80) l--; t[l] = 0; snprintf(u, sizeof u, "%.180s...", t); if (text_w(f, size, u) <= w) break; }
    strcpy(t, u);
}
static void button(uint32_t *px, int W, int H, float s, float x, float y, float w, float h, const char *label, int what) {
    int lit = S.held && !S.moved && !S.asleep && S.tx >= x && S.tx < x + w && S.ty >= y && S.ty < y + h;
    rrect(px, W, H, x, y, w, h, 20 * s, lit ? BLUE : CARD); if (!lit) rrect(px, W, H, x + 24 * s, y + h - 5 * s, w - 48 * s, 3 * s, 1.5f * s, BLUE);
    char t[200]; snprintf(t, sizeof t, "%s", label); float fs = 26 * s; fit_text(&S.bold, fs, t, w - 24 * s);
    text(px, W, H, &S.bold, fs, x + (w - text_w(&S.bold, fs, t)) / 2, y + h / 2 + fs * .34f, t, TXT); hit_add(x, y, w, h, what);
}
static void draw_cheats(uint32_t *px, int W, int H, float s, float x, float y, float cw) {   // the cheats page: a switch each
    const int n = pnl_menu_cheats(); const float hh = 100 * s, row = 96 * s, gap = 12 * s, top = y + hh + 18 * s, room = H - top - 28 * s;
    S.scroll_max = fmaxf(n * (row + gap) - gap - room, 0); if (S.scroll > S.scroll_max) S.scroll = S.scroll_max;
    for (int i = 0; i < n; i++) {
        float ry = top + i * (row + gap) - S.scroll; if (ry + row < top || ry > H) continue;
        char nm[200]; int on = 0, k = pnl_menu_cheat(i, nm, sizeof nm, &on); if (k < 0) continue;
        if (k != 3) rrect(px, W, H, x, ry, cw, row, 20 * s, CARD);
        const float fs = (k == 3 ? 24 : 30) * s; fit_text(&S.bold, fs, nm, cw - (k == 3 ? 48 : 220) * s); text(px, W, H, &S.bold, fs, x + 24 * s, ry + row / 2 + fs * .34f, nm, k == 0 || k == 1 ? TXT : DIM);
        if (k == 0) {
            const float w = 92 * s, h = 48 * s, sx = x + cw - 24 * s - w, sy = ry + (row - h) / 2;
            rrect(px, W, H, sx, sy, w, h, h / 2, on ? GREEN : LINE); rrect(px, W, H, on ? sx + w - h + 5 * s : sx + 5 * s, sy + 5 * s, h - 10 * s, h - 10 * s, h / 2 - 5 * s, TXT);
            float y0 = fmaxf(ry, top); if (ry + row - y0 > 24 * s) hit_add(x, y0, cw, ry + row - y0, HIT_CHEAT0 + i);
        } else if (k != 3) { const char *v = k == 1 ? "Always on" : "Can't run"; text(px, W, H, &S.reg, 24 * s, x + cw - 24 * s - text_w(&S.reg, 24 * s, v), ry + row / 2 + 8 * s, v, DIM); }
    }
    for (int j = 0; j < (int)top && j < H; j++) for (int i = 0; i < W; i++) px[(size_t)j * W + i] = 0xff000000u;   // over rows scrolled up
    rrect(px, W, H, x, y, cw, hh, 24 * s, CARD); text(px, W, H, &S.bold, 38 * s, x + 24 * s, y + hh / 2 + 13 * s, "Cheats", TXT);
    float bw = 190 * s; rrect(px, W, H, x + cw - bw - 14 * s, y + 14 * s, bw, hh - 28 * s, 18 * s, LINE);
    text(px, W, H, &S.bold, 28 * s, x + cw - 14 * s - bw / 2 - text_w(&S.bold, 28 * s, "Back") / 2, y + hh / 2 + 10 * s, "Back", TXT); hit_add(x + cw - bw - 14 * s, y, bw + 14 * s, hh, HIT_BACK);
    if (S.scroll_max > 0) { float bh = fmaxf(room * room / (room + S.scroll_max), 40 * s); rrect(px, W, H, x + cw + 8 * s, top + (room - bh) * S.scroll / S.scroll_max, 6 * s, bh, 3 * s, DIM); }
}

void pnl_stats_draw(uint32_t *px, int W, int H) {
    double t = now_s(); theme();
    sample_frames(t);
    if (t - S.last_dev >= 1.0) { sample_gpu(t); devices(t); S.last_dev = t; }
    for (size_t i = 0, n = (size_t)W * H; i < n; i++) px[i] = 0xff000000u;
    (void)BG;
    // burn-in guard: a circle of 8 px, a step every 30 s
    int step = (int)((t - S.t0) / 30.0) % 8;
    float s = fminf(W, H) / 1080.f, ox = 4 * s * cosf(step * 0.785398f), oy = 4 * s * sinf(step * 0.785398f);
    float m = 28 * s, x = m + ox, y = m + oy, cw = W - 2 * m;
    char b1[64], b2[64];
    S.nhit = 0; S.s = s;
    if (S.page && pnl_menu_cheats() > 0) { draw_cheats(px, W, H, s, x, y, cw); goto dim; }
    S.page = 0;
    // the touch buttons, along the bottom
    float foot = H - m * .5f;
    { char lb[PNL_QUICK_N][64]; int q[PNL_QUICK_N], nq = 0; for (int i = 0; i < PNL_QUICK_N; i++) if (pnl_menu_quick_label(i, lb[nq], sizeof lb[0])) q[nq++] = i;
      if (nq) { float g = 18 * s, bw = (cw - g * (nq - 1)) / nq, bh = 84 * s, by = H - m - bh + oy; foot = by - g;
          for (int i = 0; i < nq; i++) button(px, W, H, s, x + i * (bw + g), by, bw, bh, lb[i], q[i] == PNL_QUICK_CHEATS ? HIT_CHEATS : q[i]); } }

    // header
    float hh = 128 * s;
    rrect(px, W, H, x, y, cw, hh, 24 * s, CARD);
    { char t2[128]; snprintf(t2, sizeof t2, "%s", S.title); float fs = 38 * s;
      while (text_w(&S.bold, fs, t2) > cw - 48 * s && strlen(t2) > 4) { size_t l = strlen(t2); t2[l - 4] = '.'; t2[l - 3] = '.'; t2[l - 2] = 0; }
      text(px, W, H, &S.bold, fs, x + 24 * s, y + 52 * s, t2, TXT); }
    { float px0 = x + 24 * s, py = y + 70 * s;
      px0 += pill(px, W, H, s, px0, py, S.mode, BLUE) + 10 * s;
      px0 += pill(px, W, H, s, px0, py, S.driver, DIM) + 10 * s;
      const char *st = S.temp_c >= 80 ? "HOT" : S.temp_c >= 70 ? "WARM" : "COOL";
      pill(px, W, H, s, px0, py, S.temp_c > 0 ? st : "LIVE", S.temp_c >= 80 ? RED : S.temp_c >= 70 ? ORANGE : GREEN); }
    y += hh + 18 * s;

    // the frame rate
    int tgt = target_fps();
    float fh = 190 * s;
    rrect(px, W, H, x, y, cw, fh, 24 * s, CARD);
    { snprintf(b1, sizeof b1, "%.0f", S.fps);
      col fc = tgt > 0 && S.fps < tgt * 0.85f ? ORANGE : GREEN;
      text(px, W, H, &S.bold, 140 * s, x + 24 * s, y + 150 * s, b1, fc);
      float fw = text_w(&S.bold, 140 * s, b1);
      text(px, W, H, &S.bold, 34 * s, x + 36 * s + fw, y + 150 * s, "FPS", DIM);
      if (tgt > 0) { snprintf(b2, sizeof b2, "TARGET %d", tgt); text(px, W, H, &S.bold, 24 * s, x + 36 * s + fw, y + 108 * s, b2, DIM); }
      float rx = x + cw - 24 * s;
      snprintf(b2, sizeof b2, "%.1f ms", S.ft_avg); float w2 = text_w(&S.bold, 40 * s, b2);
      text(px, W, H, &S.bold, 40 * s, rx - w2, y + 82 * s, b2, TXT);
      w2 = text_w(&S.bold, 20 * s, "FRAME TIME"); text(px, W, H, &S.bold, 20 * s, rx - w2, y + 40 * s, "FRAME TIME", DIM);
      snprintf(b2, sizeof b2, "%.0f fps", S.low1); w2 = text_w(&S.bold, 40 * s, b2);
      text(px, W, H, &S.bold, 40 * s, rx - w2, y + 168 * s, b2, TXT);
      w2 = text_w(&S.bold, 20 * s, "1% LOW"); text(px, W, H, &S.bold, 20 * s, rx - w2, y + 126 * s, "1% LOW", DIM); }
    y += fh + 18 * s;

    // the graph: 30 s, the worst frame of each half second, scaled to 50 ms (or the worst seen, up to 100 ms)
    float gh = H > W ? 260 * s : 200 * s;
    rrect(px, W, H, x, y, cw, gh, 24 * s, CARD);
    { text(px, W, H, &S.bold, 20 * s, x + 24 * s, y + 38 * s, "FRAME TIME  ·  LAST 30 S", DIM);
      float gx = x + 24 * s, gy = y + 56 * s, gw = cw - 48 * s, ghh = gh - 80 * s;
      float top = 50; for (int i = 0; i < S.nb; i++) if (S.worst[i] > top) top = S.worst[i]; if (top > 100) top = 100;
      float lines[2] = {33.3f, 16.7f}; const char *ln[2] = {"30", "60"};
      for (int k = 0; k < 2; k++) { float ly = gy + ghh - ghh * lines[k] / top; rrect(px, W, H, gx, ly, gw, fmaxf(1.5f * s, 1), 0, LINE);
          text(px, W, H, &S.reg, 18 * s, gx + gw - text_w(&S.reg, 18 * s, ln[k]), ly - 6 * s, ln[k], DIM); }
      float bw = (gw - 44 * s) / 60.f;   // the right 44 px: the 30 and 60 labels
      for (int i = 0; i < S.nb; i++) {
          float v = fminf(S.worst[i], top), bh = ghh * v / top; if (bh < 2 * s) bh = 2 * s;
          col c = S.worst[i] > 50 ? RED : S.worst[i] > 34.5f ? ORANGE : GREEN;
          rrect(px, W, H, gx + (60 - S.nb + i) * bw + bw * .15f, gy + ghh - bh, bw * .7f, bh, bw * .3f, c);
      } }
    y += gh + 18 * s;

    // tiles: 2 columns on a tall screen, 4 on a wide one
    int cols = H > W * 1.15f ? 2 : 4;
    float gap = 18 * s, tw = (cw - gap * (cols - 1)) / cols, th = 170 * s;
    int ti = 0;
#define TILE(lbl, val, sub, met, mc) do { float tx = x + (ti % cols) * (tw + gap), ty = y + (ti / cols) * (th + gap); \
        if (ty + th <= foot + 2 * s) tile(px, W, H, s, tx, ty, tw, th, lbl, val, sub, met, mc); ti++; } while (0)
    { char v[48], sb[64];
      snprintf(v, sizeof v, "%.0f%%", S.gpu_load);
      if (S.gpu_mhz > 0) snprintf(sb, sizeof sb, "%.0f MHz", S.gpu_mhz); else sb[0] = 0;
      if (S.gpu_seen) TILE("GPU", v, sb, S.gpu_load / 100.f, S.gpu_load > 95 ? ORANGE : BLUE);
      if (S.cpu_ghz > 0) { snprintf(v, sizeof v, "%.2f GHz", S.cpu_ghz); if (S.cpu_cap_ghz > 0) snprintf(sb, sizeof sb, "cap %.2f GHz", S.cpu_cap_ghz); else sb[0] = 0;
          TILE("CPU", v, sb, S.cpu_cap_ghz > 0 ? S.cpu_ghz / S.cpu_cap_ghz : -1, BLUE); }
      if (S.temp_c > 0) { snprintf(v, sizeof v, "%.0f °C", S.temp_c); snprintf(sb, sizeof sb, "peak %.0f °C", S.temp_peak);
          TILE("TEMP", v, sb, S.temp_c / 100.f, S.temp_c >= 80 ? RED : S.temp_c >= 70 ? ORANGE : GREEN); }
      if (S.have_power) { snprintf(v, sizeof v, "%.1f W", S.watts); snprintf(sb, sizeof sb, "battery %d%%%s", S.batt, S.charging ? " · charging" : "");
          TILE("POWER", v, sb, S.batt / 100.f, S.batt <= 15 ? RED : GREEN); }
      if (S.rss_mb > 0) { snprintf(v, sizeof v, "%.1f GB", S.rss_mb / 1024.f);
          snprintf(sb, sizeof sb, "system %.1f / %.1f GB", S.sys_used_mb / 1024.f, S.sys_total_mb / 1024.f);
          TILE("RAM", v, sb, S.sys_total_mb > 0 ? S.sys_used_mb / S.sys_total_mb : -1, BLUE); }
      int run = (int)(t - S.t0); snprintf(v, sizeof v, "%d:%02d:%02d", run / 3600, run / 60 % 60, run % 60);
      TILE("PLAYING", v, "", -1, BLUE); }
#undef TILE

dim:
    // dims after 10 minutes without a touch
    if (now_s() - S.last_touch > 600) for (size_t i = 0, n = (size_t)W * H; i < n; i++) { uint32_t v = px[i];
        px[i] = 0xff000000u | ((v & 0xff) * 3 / 10) | (((v >> 8 & 0xff) * 3 / 10) << 8) | (((v >> 16 & 0xff) * 3 / 10) << 16); }
}
