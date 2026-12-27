// The in-game menu (Start + Select). peanuts-run draws it into an RGBA picture and hands it to the host's overlay (nxhost_overlay_set slot 0), which the
// present draws over every game frame. The game keeps running behind it; while the menu is open the controller's buttons go to the menu only.
//
//   Resume · Take a screenshot · Bottom screen Shown/Hidden · Power · Frame rate cap (the game's / 30 / 60 ...) · Frame rate counter On/Off · Console mode Handheld/Docked ·
//   Local play (when on in Game settings) · CRT filter · Cheats (when the game has a cheat file) · Quit game. At the top right: the time, the battery, the temperature.
//   The stats page on the bottom screen (pnl_stats.c) has a few of these as touch buttons: pnl_menu_quick
//
// Text: Inter (the launcher's font, in the AppImage's share/peanuts-native/fonts) through stb_truetype.
//
// SPDX-License-Identifier: GPL-3.0-or-later
#define _GNU_SOURCE
#include <time.h>
#include "pnl_menu.h"
#include <math.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include <ifaddrs.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <net/if.h>

#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "../third_party/stb_truetype.h"

int nxhost_overlay_set(int slot, const void *px, int w, int h, int stride);
int nxhost_fps(float *out, int n);
void nxhost_fps_cap_set(int fps);
void nxhost_fps_limit_set(int fps);
int nxhost_fps_cap_status(char *buf, int n);
void nxhost_fps_limit_set(int fps);
extern atomic_int pnl_bottom_blank;     // pnl_companion.c: 1 = the bottom screen shows black
int pnl_companion_active(void);
#include "pnl_amiibo.h"

enum { IT_RESUME, IT_SHOT, IT_BOTTOM, IT_POWER, IT_CAP, IT_SMOOTH, IT_FPS, IT_MODE, IT_LOCAL, IT_CRT, IT_AMIIBO, IT_CHEATS, IT_CAPTURE, IT_QUIT, IT_N };
// Smooth motion: frames made between the game's own (ZeroFG; the host's vka_framegen.c), live
__attribute__((weak)) void nxhost_framegen_set(int on, int multiplier, int target_rate, int flow_pct);
__attribute__((weak)) void nxhost_framegen_backend_set(const char *name);
__attribute__((weak)) int nxhost_framegen_status(char *buf, int n);   // 1 making frames, 2 on and waiting, -1 it cannot
static int g_smooth = -1;   // 0 off, 2..4
static int smooth_get(void) { if (g_smooth < 0) { const char *e = getenv("DM_LSFG"), *m = getenv("DM_LSFG_MULT"); int k = m ? atoi(m) : 2; g_smooth = e && *e == '1' ? k < 2 ? 2 : k > 4 ? 4 : k : 0; } return g_smooth; }
static void smooth_step(int dir) {
    int i = smooth_get() ? smooth_get() - 1 : 0; i = (i + dir + 4) % 4; g_smooth = i ? i + 1 : 0;
    nxhost_framegen_set(g_smooth > 0, g_smooth ? g_smooth : 2, 0, 0); fprintf(stderr, "[peanuts-run] smooth motion: %d\n", g_smooth);
}
static void cap_init(void);
// Console mode, live: the host's operation mode (hle_oe.c dm_set_opmode: the game gets its operation mode notification, as when a Switch is docked or taken out)
__attribute__((weak)) int dm_opmode(void);
__attribute__((weak)) void dm_set_opmode(int m);
// Peanuts Local (the launcher's Game settings › Local play writes DM_COOP): the room as the co-op node sees it, and the rooms handed to its game's room list
// (dm/peanuts/peanuts_local.c; dm_coop_node_made: NULL until the game first uses its local wireless)
__attribute__((weak)) size_t nxhost_peanuts_local_room(char *out, size_t cap);
__attribute__((weak)) int nxhost_peanuts_local_hosts(const char *spec);
__attribute__((weak)) void *dm_coop_node_made(void);
static int local_on(void) { const char *c = getenv("DM_COOP"); return c && *c && strcmp(c, "off") && strcmp(c, "0") && nxhost_peanuts_local_room; }
// An online room (the launcher's Who can join: Online; launcher/src/online.cpp): the code friends join with, or why there is none
static int local_net(void) { const char *c = getenv("DM_COOP_INTERNET"); return c && !strcmp(c, "1"); }
static const char *net_env(const char *k) { const char *c = getenv(k); return c ? c : ""; }
static int local_auto(void) { const char *c = getenv("DM_COOP"); return c && !strncmp(c, "auto", 4); }
// Room codes, as upstream's app writes them (android dev.peanuts.local.RoomCode; the launcher's core.cpp local_room_code): C 192.168.x.y, B 172.16-31.x.y, A 10.x.y.z,
// D any other, in Crockford base32; 4 more characters when the port is not 47600
static const char RC[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
static void rc_b32(char *o, uint64_t v, int n) { for (int i = n - 1; i >= 0; i--) { o[i] = RC[v & 31]; v >>= 5; } o[n] = 0; }
static void rc_encode(uint32_t ip, char out[16]) {
    if (ip >> 16 == 0xC0A8) { out[0] = 'C'; rc_b32(out + 1, ip & 0xFFFF, 4); }
    else if (ip >> 20 == 0xAC1) { out[0] = 'B'; rc_b32(out + 1, ip & 0xFFFFF, 4); }
    else if (ip >> 24 == 10) { out[0] = 'A'; rc_b32(out + 1, ip & 0xFFFFFF, 5); }
    else { out[0] = 'D'; rc_b32(out + 1, ip, 7); }
}
static int rc_digit(char c) { for (int i = 0; i < 32; i++) if (RC[i] == c) return i; return -1; }
static int rc_lan(uint32_t ip) { return ip >> 24 == 127 || ip >> 24 == 10 || ip >> 20 == 0xAC1 || ip >> 16 == 0xC0A8 || ip >> 16 == 0xA9FE; }
static int rc_decode(const char *s, uint32_t *ip, unsigned *port) {   // 1 when s is a room code of a LAN address
    size_t n = strlen(s); int body; uint64_t max;
    switch (s[0]) { case 'C': body = 4; max = 1ull << 16; break; case 'B': body = 4; max = 1ull << 20; break; case 'A': body = 5; max = 1ull << 24; break; case 'D': body = 7; max = 1ull << 32; break; default: return 0; }
    if (n != (size_t)(1 + body) && n != (size_t)(1 + body + 4)) return 0;
    uint64_t v = 0; for (int i = 1; i <= body; i++) { int d = rc_digit(s[i]); if (d < 0) return 0; v = v << 5 | (uint64_t)d; }
    if (v >= max) return 0;
    *ip = s[0] == 'C' ? 0xC0A80000u | (uint32_t)v : s[0] == 'B' ? 0xAC100000u | (uint32_t)v : s[0] == 'A' ? 0x0A000000u | (uint32_t)v : (uint32_t)v;
    *port = 47600;
    if (n > (size_t)(1 + body)) { uint64_t p = 0; for (size_t i = 1 + body; i < n; i++) { int d = rc_digit(s[i]); if (d < 0) return 0; p = p << 5 | (uint64_t)d; } if (p < 1 || p > 65535) return 0; *port = (unsigned)p; }
    return rc_lan(*ip);
}
static uint32_t lan_ip(void) {   // this device's LAN address, the Wi-Fi's first (0: none)
    struct ifaddrs *ifs = NULL; uint32_t wifi = 0, other = 0;
    if (getifaddrs(&ifs) != 0) return 0;
    for (struct ifaddrs *i = ifs; i; i = i->ifa_next) {
        if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET || !(i->ifa_flags & IFF_UP) || (i->ifa_flags & IFF_LOOPBACK)) continue;
        uint32_t ip = ntohl(((struct sockaddr_in *)i->ifa_addr)->sin_addr.s_addr);
        if (!rc_lan(ip) || ip >> 24 == 127) continue;
        if (i->ifa_name && !strncmp(i->ifa_name, "wl", 2)) { if (!wifi) wifi = ip; } else if (!other) other = ip;
    }
    freeifaddrs(ifs);
    return wifi ? wifi : other;
}
static int room_field(const char *room, const char *key, char *out, size_t n) {   // the value of "key=" in the room's lines
    size_t k = strlen(key); out[0] = 0;
    for (const char *p = room; *p;) {
        const char *e = strchr(p, '\n'); size_t len = e ? (size_t)(e - p) : strlen(p);
        if (len > k && !strncmp(p, key, k) && p[k] == '=') { size_t m = len - k - 1; if (m >= n) m = n - 1; memcpy(out, p + k + 1, m); out[m] = 0; return 1; }
        p += len + (e != NULL);
    }
    return 0;
}
// Save a debug capture (the frame on screen, for the replay: PNL_CAPTURE_MENU=1 in the game's extra environment shows it; vka_capture.c pnl_capture_request)
extern int pnl_capture_request(const char *path) __attribute__((weak));
static int g_capture_said;
// The CRT filter, changed live: the host reads DM_VK_CRT again at the next frame (vka_ctl.c dm_gfx_ctl_env; vka_present.c crt_mode)
__attribute__((weak)) void dm_gfx_ctl_env(const char *key, const char *val);
static const char *const CRT_NAMES[] = {"Off", "Scanlines", "CRT", "Curved CRT", "Dot matrix", "LCD3x"};
static int crt_now = -1;
static int crt_get(void) { if (crt_now < 0) { const char *e = getenv("DM_VK_CRT"); crt_now = e ? atoi(e) : 0; if (crt_now < 0 || crt_now > 5) crt_now = 0; } return crt_now; }
static void crt_step(int dir) {
    if (!dm_gfx_ctl_env) return;
    crt_now = (crt_get() + dir + 6) % 6; char v[8]; snprintf(v, sizeof v, "%d", crt_now);
    dm_gfx_ctl_env("DM_VK_CRT", v); fprintf(stderr, "[peanuts-run] CRT filter: %s\n", CRT_NAMES[crt_now]);
}

// A picture of the game (without the menu or the counters): the host writes the next frame it shows to a PNG on a thread of its own (vka_ctl.c)
__attribute__((weak)) void dm_gfx_shot_at(long k, const char *path);
// Cheats: the host's own engine for Atmosphère cheat files (hle_cheats.c), with the files of the mods that are on (the launcher's DM_CHEATS). What is switched on here is
// remembered by it. Kinds: 0 a cheat, 1 always on (a master code), 2 cannot run, 3 a heading
__attribute__((weak)) int dm_cheats_ncheats(void);
__attribute__((weak)) int dm_cheats_nothers(void);
__attribute__((weak)) const char *dm_cheat_name_at(int i);
__attribute__((weak)) const char *dm_cheat_why_at(int i);
__attribute__((weak)) int dm_cheat_kind_at(int i);
__attribute__((weak)) int dm_cheat_on_at(int i);
__attribute__((weak)) void dm_cheat_toggle(int i);
static int cheats_n(void) { return dm_cheats_ncheats && dm_cheat_name_at && dm_cheat_kind_at && dm_cheat_on_at && dm_cheat_toggle ? dm_cheats_ncheats() : 0; }
static int cheats_other(void) { return dm_cheats_nothers ? dm_cheats_nothers() : 0; }   // files for other versions of the game
static int cheats_on(void) { int k = 0; for (int i = 0, n = cheats_n(); i < n; i++) k += dm_cheat_kind_at(i) == 0 && dm_cheat_on_at(i); return k; }
// Power: Full power (the launcher's helper holds the clocks at the top), Balanced (the system's own clocks), Battery saver (those, and 30 fps where the game's limiter takes it).
// The launcher holds the clocks: a change goes to it through PNL_POWER_FILE, and it keeps the choice for this game. PNL_POWER_CLOCKS=0: its helper is not set up, no Full power
static const char *const POWER_IDS[] = {"full", "balanced", "saver"}, *const POWER_NAMES[] = {"Full power", "Balanced", "Battery saver"};
static atomic_int g_power = -1;
static int power_clocks(void) { const char *e = getenv("PNL_POWER_CLOCKS"); return e && !strcmp(e, "1"); }
static int power_get(void) {
    int p = atomic_load(&g_power); if (p >= 0) return p;
    const char *e = getenv("PNL_POWER"); p = 1; for (int i = 0; i < 3; i++) if (e && !strcmp(e, POWER_IDS[i])) p = i;
    if (p == 0 && !power_clocks()) p = 1;
    atomic_store(&g_power, p); return p;
}

static struct {
    int ok, open, sel, w, h, show_fps, cap, rates, lim;
    stbtt_fontinfo bold, reg; unsigned char *bold_data, *reg_data;
    uint32_t *px; char title[128];
    uint64_t fps_t; int fps_shown; uint32_t *fpx; int fw, fh;
    int mode, asel, atop;   // mode 1: the amiibo list (asel 0: take it off the stand, 1..: the player's own); mode 2: Local play; mode 3: Cheats (asel, atop)
    signed char code[12]; int cpos; char lmsg[160];   // mode 2: the room code being entered (each slot an index into RC, -1 blank) and what the last Join said
    int searching; uint64_t toast_until; int toast;
    char shot[1200]; uint64_t shot_until; int saver, cap_before; uint64_t saver_t, vit_t;   // a screenshot asked for; Battery saver's 30 fps: 1 to be set, 2 set
} M;
static atomic_uint g_quick; static atomic_int g_quick_cheat = -1, g_cap_now;   // the bottom screen's touch buttons (another thread): done in pnl_menu_tick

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

void pnl_menu_init(int w, int h, const char *title) {
    cap_init();
    char exe[1024]; ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
    if (n <= 0) return;
    exe[n] = 0; char *sl = strrchr(exe, '/'); if (sl) *sl = 0;
    char dir[1100]; snprintf(dir, sizeof dir, "%s/../share/peanuts-native/fonts", exe);
    static const char *const bold[] = {"Inter-SemiBold.ttf", "InterDisplay-Bold.ttf", "Inter-Regular.ttf", "standard.ttf", NULL};
    static const char *const reg[] = {"Inter-Regular.ttf", "Inter-SemiBold.ttf", "standard.ttf", NULL};
    if (!load_font(&M.bold, &M.bold_data, dir, bold) || !load_font(&M.reg, &M.reg_data, dir, reg)) {
        fprintf(stderr, "[peanuts-run] in-game menu: no font in %s: the menu is off\n", dir); return;
    }
    snprintf(M.title, sizeof M.title, "%s", title && *title ? title : "Peanuts Native");
    M.w = w; M.h = h; M.ok = 1; M.saver = getenv("PNL_POWER_FILE") && power_get() == 2;
}
void pnl_menu_resize(int w, int h) { if (w > 0 && h > 0) { M.w = w; M.h = h; if (M.open) pnl_menu_redraw(); } }
int pnl_menu_is_open(void) { return M.open; }

// ---- Drawing (premultiplied RGBA, as the overlay takes it) ----
typedef struct { float r, g, b, a; } col;
// The highlight: Peanuts' amber, or the launcher's Settings › Theme (PNL_ACCENT=rrggbb, PNL_THEME), with dark or white text on it by its brightness
static int menu_galaxy(void);
static void menu_accent(col *accent, col *on) {
    static int done; static col a = {1.f, .80f, .20f, 1}, t = {.08f, .08f, .10f, 1};
    if (!done) {
        done = 1; const char *e = getenv("PNL_ACCENT"); char *end;
        unsigned long v = e && *e ? strtoul(e, &end, 16) : 0;
        if (e && *e && !*end && strlen(e) == 6) {
            a = (col){((v >> 16) & 255) / 255.f, ((v >> 8) & 255) / 255.f, (v & 255) / 255.f, 1};
            if (.2126f * a.r + .7152f * a.g + .0722f * a.b <= .55f) t = (col){1, 1, 1, 1};
        }
    }
    *accent = a; *on = menu_galaxy() ? (col){1, 1, 1, 1} : t;
}
static inline void blend(uint32_t *d, col c, float cov) {
    float a = c.a * cov; if (a <= 0) return;
    uint32_t v = *d; float dr = (v & 255) / 255.f, dg = (v >> 8 & 255) / 255.f, db = (v >> 16 & 255) / 255.f, da = (v >> 24) / 255.f;
    dr = c.r * a + dr * (1 - a); dg = c.g * a + dg * (1 - a); db = c.b * a + db * (1 - a); da = a + da * (1 - a);
    *d = (uint32_t)(dr * 255 + .5f) | (uint32_t)(dg * 255 + .5f) << 8 | (uint32_t)(db * 255 + .5f) << 16 | (uint32_t)(da * 255 + .5f) << 24;
}
static void rrect(uint32_t *px, int W, int H, float x, float y, float w, float h, float rad, col c) {
    int x0 = (int)floorf(x), y0 = (int)floorf(y), x1 = (int)ceilf(x + w), y1 = (int)ceilf(y + h);
    if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0; if (x1 > W) x1 = W; if (y1 > H) y1 = H;
    for (int j = y0; j < y1; j++) for (int i = x0; i < x1; i++) {
        float cx = i + .5f, cy = j + .5f;
        float qx = fmaxf(fmaxf(x + rad - cx, cx - (x + w - rad)), 0), qy = fmaxf(fmaxf(y + rad - cy, cy - (y + h - rad)), 0);
        float d = sqrtf(qx * qx + qy * qy) - rad;   // < 0 inside
        float cov = d <= -.5f ? 1 : d >= .5f ? 0 : .5f - d;
        if (cx < x || cx > x + w || cy < y || cy > y + h) cov = fminf(cov, 0);
        if (cov > 0) blend(&px[(size_t)j * W + i], c, cov);
    }
}
static int menu_galaxy(void) { static int g = -1; if (g < 0) { const char *e = getenv("PNL_THEME"); g = e && !strcmp(e, "galaxy"); } return g; }
static col col_mix(col a, col b, float t) { t = t < 0 ? 0 : t > 1 ? 1 : t; return (col){a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t}; }
// A menu's panel. The launcher's Galaxy theme: deep violet to blue with a few stars and a thin lit edge
static void menu_panel(uint32_t *px, int W, int H, float x, float y, float w, float h, float s, col plain) {
    const float rad = 28 * s; if (!menu_galaxy()) { rrect(px, W, H, x, y, w, h, rad, plain); return; }
    const col edge0 = {.45f, .62f, 1.f, .75f}, edge1 = {.85f, .42f, .86f, .75f}, c0 = {.070f, .055f, .165f, .97f}, c1 = {.165f, .085f, .270f, .97f}, c2 = {.050f, .080f, .185f, .97f};
    int x0 = (int)x, y0 = (int)y, x1 = (int)ceilf(x + w), y1 = (int)ceilf(y + h); if (x0 < 0) x0 = 0; if (y0 < 0) y0 = 0; if (x1 > W) x1 = W; if (y1 > H) y1 = H;
    const float th = fmaxf(1.5f, 2 * s);
    for (int j = y0; j < y1; j++) for (int i = x0; i < x1; i++) {
        float cx = i + .5f, cy = j + .5f, u = (cx - x) / w, v = (cy - y) / h, qx = fmaxf(fmaxf(x + rad - cx, cx - (x + w - rad)), 0), qy = fmaxf(fmaxf(y + rad - cy, cy - (y + h - rad)), 0);
        float in = fminf(fminf(cx - x, x + w - cx), fminf(cy - y, y + h - cy)), d = qx > 0 && qy > 0 ? rad - sqrtf(qx * qx + qy * qy) : in, cov = d + .5f; if (cov <= 0) continue; if (cov > 1) cov = 1;
        float a = 1 - ((u - .95f) * (u - .95f) * 1.6f + (v - .05f) * (v - .05f) * 2.2f), b = 1 - (u * u * 1.8f + (v - 1) * (v - 1) * 2.f);
        col c = col_mix(col_mix(c0, c1, a), c2, b);
        float e = th + .5f - d; if (e > 0) c = col_mix(c, col_mix(edge0, edge1, u), (e > 1 ? 1 : e) * .8f);
        c.a = .97f; blend(&px[(size_t)j * W + i], c, cov);
    }
    unsigned k = 7; for (int i = 0; i < 46; i++) {
        float f[4]; for (int q = 0; q < 4; q++) { k = k * 1103515245u + 12345u; f[q] = (k >> 16 & 0x7fff) / 32767.f; }
        float z = (f[2] * f[2] * 2.2f + 1.4f) * s; rrect(px, W, H, x + 20 * s + f[0] * (w - 40 * s), y + 20 * s + f[1] * (h - 40 * s), z, z, z / 2, (col){.86f, .84f, 1, .10f + .34f * f[3]});
    }
}
// What the cursor is on
static void menu_sel(uint32_t *px, int W, int H, float x, float y, float w, float h, float rad, col accent) {
    if (!menu_galaxy()) { rrect(px, W, H, x, y, w, h, rad, accent); return; }
    int x0 = (int)x < 0 ? 0 : (int)x, y0 = (int)y < 0 ? 0 : (int)y, x1 = (int)ceilf(x + w) > W ? W : (int)ceilf(x + w), y1 = (int)ceilf(y + h) > H ? H : (int)ceilf(y + h);
    for (int j = y0; j < y1; j++) for (int i = x0; i < x1; i++) {
        float cx = i + .5f, cy = j + .5f, qx = fmaxf(fmaxf(x + rad - cx, cx - (x + w - rad)), 0), qy = fmaxf(fmaxf(y + rad - cy, cy - (y + h - rad)), 0), cov = rad - sqrtf(qx * qx + qy * qy) + .5f;
        if (cx < x || cx > x + w || cy < y || cy > y + h || cov <= 0) continue;
        blend(&px[(size_t)j * W + i], col_mix((col){.44f, .32f, .94f, 1}, (col){.80f, .275f, .72f, 1}, (cx - x) / w), cov > 1 ? 1 : cov);
    }
}
// UTF-8: the next code point (é in Pokémon), advancing *s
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
    while (*p) {
        int c = utf8_next(&p), adv, lsb; stbtt_GetCodepointHMetrics(f, c, &adv, &lsb); x += adv * sc;
        if (*p) { const unsigned char *q = p; x += sc * stbtt_GetCodepointKernAdvance(f, c, utf8_next(&q)); }
    }
    return x;
}
// baseline at y
static void text(uint32_t *px, int W, int H, stbtt_fontinfo *f, float size, float x, float y, const char *s, col c) {
    float sc = stbtt_ScaleForPixelHeight(f, size);
    const unsigned char *p = (const unsigned char *)s;
    while (*p) {
        int cp = utf8_next(&p);
        int adv, lsb, x0, y0, x1, y1; stbtt_GetCodepointHMetrics(f, cp, &adv, &lsb);
        float fx = x - floorf(x);
        stbtt_GetCodepointBitmapBoxSubpixel(f, cp, sc, sc, fx, 0, &x0, &y0, &x1, &y1);
        int gw = x1 - x0, gh = y1 - y0;
        if (gw > 0 && gh > 0) {
            unsigned char *g = malloc((size_t)gw * gh);
            if (g) {
                stbtt_MakeCodepointBitmapSubpixel(f, g, gw, gh, gw, sc, sc, fx, 0, cp);
                int ox = (int)floorf(x) + x0, oy = (int)floorf(y) + y0;
                for (int j = 0; j < gh; j++) { int yy = oy + j; if (yy < 0 || yy >= H) continue;
                    for (int i = 0; i < gw; i++) { int xx = ox + i; if (xx < 0 || xx >= W) continue;
                        unsigned char v = g[j * gw + i]; if (v) blend(&px[(size_t)yy * W + xx], c, v / 255.f); } }
                free(g);
            }
        }
        x += adv * sc; if (*p) { const unsigned char *q = p; x += sc * stbtt_GetCodepointKernAdvance(f, cp, utf8_next(&q)); }
    }
}

// The frame rate cap, as the Android app's in-game panel (SidePanel, GameActivity's cap(v)): the launcher's pnl_tool.py launch hands the list the game is on
// (PNL_FPS_LIST: "limit", the frame limit list, or "target", the fps_target list), its choices (PNL_FPS_CHOICES: -2 = Game owned; on the limit list 0 is 60 fps,
// on the target list the game's own) and the cap it started with. A limit-list pick goes to the host's frame limiter (nxhost_fps_limit_set), and to its engine
// mode for a game whose fps_modes select one; Game owned, or leaving it, applies at the next start, as in the app. A target-list pick is nxhost_fps_cap_set.
// A target-list game the engine knows no limiter of its own in takes the port's way instead (cap_read: the host's frame limit), which is not written down.
// Every other pick is written to PNL_FPS_SAVE, the launcher's per-game cap, so the next start and Game settings › Frame rate cap keep it.
// Without PNL_FPS_LIST (an older launcher): the host's own list (nxhost_fps_cap_status), as before
#define CAP_GAME_OWNED (-2)
static struct { int list, ch[12], n, at, start, owned_start, mode_target, plan120, hz; } F;   // list: 0 none, 1 limit, 2 target
static int env_int(const char *k, int d) { const char *v = getenv(k); return v && *v ? atoi(v) : d; }
static void cap_init(void) {
    const char *l = getenv("PNL_FPS_LIST"), *c = getenv("PNL_FPS_CHOICES");
    F.list = !l ? 0 : !strcmp(l, "limit") ? 1 : !strcmp(l, "target") ? 2 : 0;
    F.n = 0;
    for (const char *q = c ? c : ""; *q && F.n < 12; ) { char *e; long v = strtol(q, &e, 10); if (e == q) break; F.ch[F.n++] = (int)v; q = *e == ',' ? e + 1 : e; }
    if (F.n < 1) F.list = 0;
    F.start = env_int("PNL_FPS_START", 0); F.owned_start = env_int("PNL_FPS_OWNED_AT_START", 0);
    F.mode_target = env_int("PNL_FPS_MODE_TARGET", 0); F.plan120 = env_int("PNL_FPS_PLAN120", 0); F.hz = env_int("PNL_FPS_HZ", 60);
    F.at = 0; for (int i = 0; i < F.n; i++) if (F.ch[i] == F.start) F.at = i;
}
static int on_screen(int v) { int mx = F.hz > 60 ? F.hz : 60; return v > 60 && v > mx ? (mx > 60 ? mx : 0) : v; }
static int limit_rate(int v) { int r = on_screen(v); return r > 0 ? r : 60; }
static int restart_needed(int v) { return (v == CAP_GAME_OWNED) != (F.owned_start != 0) || (F.plan120 && (v == 120) != (F.start == 120)); }
static void cap_save(int v) {
    const char *p = getenv("PNL_FPS_SAVE"); if (!p || !*p) return;
    char tmp[1100]; snprintf(tmp, sizeof tmp, "%s.tmp", p);
    FILE *f = fopen(tmp, "w"); if (!f) return;
    fprintf(f, "%d\n", v); fclose(f); rename(tmp, p);
}
static void cap_label(char *val, size_t n) {
    if (F.list == 1 && M.saver != 2) {   // (Battery saver holds 30: M.cap says it)
        int v = F.ch[F.at];
        if (v == CAP_GAME_OWNED) snprintf(val, n, "Game owned"); else snprintf(val, n, "%d fps", v <= 0 ? 60 : v);
        if (restart_needed(v)) { size_t l = strlen(val); snprintf(val + l, n - l, " (next start)"); }
        return;
    }
    if (!M.rates) snprintf(val, n, "Not for this game"); else if (M.cap) snprintf(val, n, "%d fps", M.cap); else snprintf(val, n, "Game's own");
}
static const int k_rates[6] = {15, 20, 30, 40, 45, 60};
// The game's cap and the rates it takes (bits of k_rates). A game the engine knows no limiter of its own in (it said "Not for this game") is held by the host's frame limit
// instead, *lim: 1 its profile or the player set one at the start (DM_FPS_LIMIT; The Witcher 3), 2 none so far, so "Game's own" is a choice too. A game that counts frames
// instead of the time runs slower under it, so Battery saver leaves 2 alone. The limit asked for is what the menu shows (the host may hold a lower whole step of the screen)
static int g_lim_set = -1;
static int cap_read(int *rates, int *lim) {
    static int up; char b[128] = ""; int cap = nxhost_fps_cap_status(b, sizeof b), c = 0, r = 0, f = 0, l = 0, k = sscanf(b, "%d %d %d %d", &c, &r, &f, &l);
    const char *e = getenv("DM_FPS_LIMIT"); *rates = k >= 2 ? r : 0; *lim = 0; if (f > 0 || l > 0) up = 1;   // (the game's own code is loaded: before that nothing is known)
    if (k >= 4 && !r && up) { *lim = e && atoi(e) > 0 ? 1 : 2; *rates = 0x3e; cap = g_lim_set >= 0 ? g_lim_set : l; }
    return cap;
}
static void cap_refresh(void) { M.cap = cap_read(&M.rates, &M.lim); }
static void cap_put(int fps) { if (M.lim) { g_lim_set = fps > 0 || M.lim == 2 ? fps : 60; nxhost_fps_limit_set(g_lim_set); } else nxhost_fps_cap_set(fps); }
static void cap_step(int dir) {
    if (F.list == 1) {
        if (F.n < 2) return;
        M.saver = 0;   // (the player's own choice: Battery saver leaves it)
        F.at = (F.at + dir + F.n) % F.n; int v = F.ch[F.at];
        cap_save(v);
        if (v != CAP_GAME_OWNED && !F.owned_start && !restart_needed(v)) {
            g_lim_set = limit_rate(v); nxhost_fps_limit_set(g_lim_set);
            if (F.mode_target) { int m = v == 30 ? 30 : v == 120 ? 0 : 60; nxhost_fps_cap_set(m); }
            fprintf(stderr, "[peanuts-run] frame limit %d fps (live)\n", limit_rate(v));
        } else fprintf(stderr, "[peanuts-run] frame rate cap %d: applies at the next start\n", v);
        return;
    }
    // the choices: 0 (the game's own) and the rates this game's limiters take
    int ch[7], n = 0; if (M.lim != 1) ch[n++] = 0;
    for (int i = 0; i < 6; i++) if (M.rates >> i & 1) ch[n++] = k_rates[i];
    if (n < 2) return;
    int at = 0; for (int i = 0; i < n; i++) if (ch[i] == M.cap) at = i;
    at = (at + dir + n) % n; M.cap = ch[at]; M.saver = 0; cap_put(M.cap); if (F.list == 2 && !M.lim) cap_save(M.cap);   // (the player's own choice: Battery saver leaves it)
}
static void power_step(int dir) {
    int p = power_get(), was = p; do p = (p + dir + 3) % 3; while (p == 0 && !power_clocks());
    atomic_store(&g_power, p);
    if (was == 2 && M.saver == 2) { cap_put(M.cap_before); cap_refresh(); }
    M.saver = p == 2; M.saver_t = 0;
    const char *f = getenv("PNL_POWER_FILE");
    if (f && *f) { char t[1100]; snprintf(t, sizeof t, "%s.new", f); FILE *h = fopen(t, "we"); if (h) { fprintf(h, "%s\n", POWER_IDS[p]); if (fclose(h) == 0) rename(t, f); } }
    fprintf(stderr, "[peanuts-run] power: %s\n", POWER_NAMES[p]);
}
static void saver_tick(uint64_t now_ms) {   // the game's frame rate limiter may come up a while after the start: looked for once a second
    if (M.saver != 1 || now_ms - M.saver_t < 1000) return;
    M.saver_t = now_ms; cap_refresh();
    if (!(M.rates >> 2 & 1) || M.lim == 2) return;
    M.cap_before = M.cap; M.saver = 2;
    if (!M.cap || M.cap > 30) { cap_put(30); cap_refresh(); if (M.open) pnl_menu_redraw(); }
}
static void toast_draw(const char *t);
static void toast_show(const char *t, int ms) { struct timespec n; clock_gettime(CLOCK_MONOTONIC, &n); M.toast = 3; M.toast_until = (uint64_t)n.tv_sec * 1000 + (uint64_t)n.tv_nsec / 1000000 + (uint64_t)ms; toast_draw(t); }
static uint64_t mono_ms(void) { struct timespec n; clock_gettime(CLOCK_MONOTONIC, &n); return (uint64_t)n.tv_sec * 1000 + (uint64_t)n.tv_nsec / 1000000; }
static int shot_can(void) { const char *d = getenv("PNL_SHOTS_DIR"); return dm_gfx_shot_at && d && *d; }
static void shot_take(void) {
    if (!shot_can() || M.shot[0]) return;
    time_t now = time(NULL); struct tm tm; localtime_r(&now, &tm); char st[32]; strftime(st, sizeof st, "%Y-%m-%d_%H-%M-%S", &tm);
    const char *d = getenv("PNL_SHOTS_DIR"); snprintf(M.shot, sizeof M.shot, "%s/%s.png", d, st);
    for (int i = 2; i < 100 && access(M.shot, F_OK) == 0; i++) snprintf(M.shot, sizeof M.shot, "%s/%s-%d.png", d, st, i);
    M.shot_until = mono_ms() + 6000; dm_gfx_shot_at(0, M.shot);
}
int pnl_menu_shot_busy(void) { return M.shot[0] != 0; }
static int png_whole(const char *p) {   // its last chunk is written
    unsigned char b[12]; FILE *f = fopen(p, "rbe"); if (!f) return 0;
    int ok = fseek(f, -12, SEEK_END) == 0 && fread(b, 1, 12, f) == 12 && !memcmp(b + 4, "IEND", 4); fclose(f); return ok;
}
static void shot_tick(void) {
    if (!M.shot[0]) return;
    int ok = png_whole(M.shot); if (!ok && mono_ms() < M.shot_until) return;
    fprintf(stderr, "[peanuts-run] screenshot %s: %s\n", ok ? "saved" : "not saved", M.shot); M.shot[0] = 0;
    if (!M.open) toast_show(ok ? "Screenshot saved" : "The screenshot could not be saved", 2500);
}
static int item_shown(int it) {
    if (it == IT_BOTTOM) return pnl_companion_active();
    if (it == IT_AMIIBO) return pnl_amiibo_enabled();
    if (it == IT_CRT) return dm_gfx_ctl_env != NULL;
    if (it == IT_SMOOTH) return nxhost_framegen_set && nxhost_framegen_backend_set && nxhost_framegen_status;
    if (it == IT_CAPTURE) return pnl_capture_request && getenv("PNL_CAPTURE_MENU") && atoi(getenv("PNL_CAPTURE_MENU")) > 0;
    if (it == IT_MODE) return dm_opmode && dm_set_opmode;
    if (it == IT_LOCAL) return local_on();
    if (it == IT_SHOT) return shot_can();
    if (it == IT_POWER) return getenv("PNL_POWER_FILE") != NULL;
    if (it == IT_CHEATS) return cheats_n() > 0 || cheats_other() > 0;
    return 1;
}

static void redraw_amiibo(uint32_t *px, int W, int H, float s);
static void redraw_local(uint32_t *px, int W, int H, float s);
static void redraw_cheats(uint32_t *px, int W, int H, float s);
static float text_wrap(uint32_t *px, int W, int H, float size, float x, float y, float w, const char *s, col c);
// The time, the battery and the temperature, at the top right of the menu (pnl_stats.c reads the last two)
static void vitals_draw(uint32_t *px, int W, int H, float s, float right, float base, col dim) {
    const float fs = 24 * s; char t[48]; float x = right; int batt = -1, charging = 0; float temp = 0; pnl_vitals(&batt, &charging, &temp);
    time_t now = time(NULL); struct tm tm; localtime_r(&now, &tm); strftime(t, sizeof t, "%H:%M", &tm);
    x -= text_w(&M.bold, fs, t); text(px, W, H, &M.bold, fs, x, base, t, (col){1, 1, 1, 1});
    if (batt >= 0) {
        snprintf(t, sizeof t, "%d%%", batt); x -= 26 * s + text_w(&M.reg, fs, t); text(px, W, H, &M.reg, fs, x, base, t, dim);
        const col c = charging ? (col){.45f, .90f, .60f, 1} : batt <= 15 ? (col){1, .45f, .40f, 1} : dim; const float bw = 40 * s, bh = 20 * s, by = base - 18 * s, e = 2.5f * s;
        x -= bw + 14 * s;   // a battery, filled as far as it is charged
        rrect(px, W, H, x, by, bw, bh, 5 * s, (col){c.r, c.g, c.b, .30f}); rrect(px, W, H, x + bw + 1.5f * s, by + 6 * s, 3.5f * s, bh - 12 * s, 1.5f * s, c);
        rrect(px, W, H, x + e, by + e, fmaxf((bw - 2 * e) * (batt > 100 ? 100 : batt) / 100.f, 3 * s), bh - 2 * e, 3 * s, c);
    }
    if (temp > 0) { snprintf(t, sizeof t, "%.0f\u00b0C", temp); x -= 26 * s + text_w(&M.reg, fs, t);
        text(px, W, H, &M.reg, fs, x, base, t, temp >= 85 ? (col){1, .45f, .40f, 1} : temp >= 75 ? (col){1, .72f, .35f, 1} : dim); }
}
void pnl_menu_redraw(void) {
    if (!M.ok || !M.open) return;
    int W = M.w, H = M.h; size_t need = (size_t)W * H;
    uint32_t *px = realloc(M.px, need * 4); if (!px) return; M.px = px;
    for (size_t i = 0; i < need; i++) px[i] = 0x8c000000u;   // the game dimmed (black, 55 %)
    float s = H / 1080.f; if (W / 1920.f < s) s = W / 1920.f; if (s < .5f) s = .5f;
    if (M.mode == 1) { redraw_amiibo(px, W, H, s); return; }
    if (M.mode == 2) { redraw_local(px, W, H, s); return; }
    if (M.mode == 3) { redraw_cheats(px, W, H, s); return; }
    int items[IT_N], n = 0; for (int i = 0; i < IT_N; i++) if (item_shown(i)) items[n++] = i;
    float row = 76 * s, pw = 820 * s, top = 150 * s; { float fit = (H - 24 * s - top - 104 * s) / n; if (row > fit) row = fit; }   // many items: closer together
    float ph = top + n * row + 104 * s;
    float x = (W - pw) / 2, y = (H - ph) / 2;
    const col panel = {.105f, .114f, .141f, .97f}, line = {1, 1, 1, .08f}, white = {1, 1, 1, 1}, dim = {.70f, .72f, .78f, 1};
    col accent, dark; menu_accent(&accent, &dark);
    menu_panel(px, W, H, x, y, pw, ph, s, panel);
    // header
    text(px, W, H, &M.reg, 24 * s, x + 44 * s, y + 58 * s, "IN-GAME MENU", dim);
    vitals_draw(px, W, H, s, x + pw - 44 * s, y + 58 * s, dim);
    char t[128]; snprintf(t, sizeof t, "%s", M.title);
    if (text_w(&M.bold, 40 * s, t) > pw - 88 * s) {   // too long: cut with "..."
        size_t l = strlen(t);
        while (l > 1) { t[--l] = 0; while (l > 1 && ((unsigned char)t[l - 1] & 0xc0) == 0x80) t[--l] = 0; if (l > 1 && (unsigned char)t[l - 1] >= 0xc0) t[--l] = 0; char u[132]; snprintf(u, sizeof u, "%s...", t); if (text_w(&M.bold, 40 * s, u) <= pw - 88 * s) { snprintf(t, sizeof t, "%s", u); break; } }
    }
    text(px, W, H, &M.bold, 40 * s, x + 44 * s, y + 108 * s, t, white);
    rrect(px, W, H, x + 44 * s, y + top - 12 * s, pw - 88 * s, 2 * s, 0, line);
    // rows
    for (int r = 0; r < n; r++) {
        int it = items[r]; float ry = y + top + r * row; int on = M.sel == it;
        if (on) menu_sel(px, W, H, x + 24 * s, ry + 6 * s, pw - 48 * s, row - 12 * s, 16 * s, accent);
        const char *label = it == IT_RESUME ? "Resume" : it == IT_SHOT ? "Take a screenshot" : it == IT_POWER ? "Power" : it == IT_CHEATS ? "Cheats" : it == IT_BOTTOM ? "Bottom screen" : it == IT_CAP ? "Frame rate cap" : it == IT_SMOOTH ? "Smooth motion" : it == IT_FPS ? "Frame rate counter" : it == IT_CRT ? "CRT filter" : it == IT_MODE ? "Console mode" : it == IT_LOCAL ? local_net() ? "Online room" : "Local play" : it == IT_AMIIBO ? "amiibo" : it == IT_CAPTURE ? "Save a debug capture" : "Quit game";
        char val[64] = "";
        if (it == IT_AMIIBO) { int sr = 0; char on[160] = ""; pnl_amiibo_status(&sr, on, sizeof on);
            if (*on) snprintf(val, sizeof val, "%.40s", on); else snprintf(val, sizeof val, "%s", sr ? "The game is looking" : "Choose one"); }
        if (it == IT_BOTTOM) snprintf(val, sizeof val, "%s", atomic_load(&pnl_bottom_blank) ? "Hidden" : "Shown");
        if (it == IT_CAP) cap_label(val, sizeof val);
        if (it == IT_SMOOTH) { int k = smooth_get(), st = nxhost_framegen_status(NULL, 0); if (!k) snprintf(val, sizeof val, "Off"); else snprintf(val, sizeof val, "%dx frames%s", k, st == -1 ? ", not possible here" : st == 2 ? ", waiting" : ""); }
        if (it == IT_FPS) snprintf(val, sizeof val, "%s", M.show_fps ? "On" : "Off");
        if (it == IT_CRT) snprintf(val, sizeof val, "%s", CRT_NAMES[crt_get()]);
        if (it == IT_MODE) snprintf(val, sizeof val, "%s", dm_opmode() == 0 ? "Handheld" : "Docked");
        if (it == IT_LOCAL) {
            char room[2048] = "", ph[16], cnt[8], code[16] = ""; uint32_t ip = lan_ip(); if (ip) rc_encode(ip, code);
            nxhost_peanuts_local_room(room, sizeof room); room_field(room, "phase", ph, sizeof ph); room_field(room, "count", cnt, sizeof cnt);
            if (!strcmp(ph, "open")) snprintf(val, sizeof val, "Hosting, %s playing", cnt);
            else if (!strcmp(ph, "joined")) snprintf(val, sizeof val, "In a room, %s playing", cnt);
            else if (!local_auto()) snprintf(val, sizeof val, "Joining the launcher's room");
            else if (local_net()) snprintf(val, sizeof val, "%s", *net_env("PNL_ONLINE_CODE") ? "Show the code" : "Not reachable");
            else if (*code) snprintf(val, sizeof val, "Your code %s", code);
            else snprintf(val, sizeof val, "Not on Wi-Fi");
        }
        if (it == IT_POWER) snprintf(val, sizeof val, "%s", POWER_NAMES[power_get()]);
        if (it == IT_CHEATS) { int k = cheats_on(); if (!cheats_n()) snprintf(val, sizeof val, "For another version"); else if (k) snprintf(val, sizeof val, "%d on", k); else snprintf(val, sizeof val, "All off"); }
        if (it == IT_CAPTURE) snprintf(val, sizeof val, "%s", g_capture_said ? "Asked: see the log" : "The next frame");
        col tc = on ? dark : white, vc = on ? dark : dim;
        float base = ry + row / 2 + 11 * s;
        text(px, W, H, &M.bold, 32 * s, x + 56 * s, base, label, tc);
        if (*val) {
            int arrows = on && (it == IT_SMOOTH || it == IT_BOTTOM || it == IT_POWER || it == IT_FPS || it == IT_CRT || it == IT_MODE || (it == IT_CAP && (F.list == 1 ? F.n > 1 : M.rates)));
            char v2[96]; snprintf(v2, sizeof v2, arrows ? "<  %s  >" : "%s", val);
            text(px, W, H, &M.reg, 30 * s, x + pw - 56 * s - text_w(&M.reg, 30 * s, v2), base, v2, vc);
        }
    }
    // footer
    const char *hint = "A  Select      B  Back      Left / Right  Change      Start + Select  Close";
    text(px, W, H, &M.reg, 22 * s, x + (pw - text_w(&M.reg, 22 * s, hint)) / 2, y + ph - 38 * s, hint, dim);
    nxhost_overlay_set(0, px, W, H, W * 4);
}

static void redraw_amiibo(uint32_t *px, int W, int H, float s) {
    const pnl_amiibo *l; int n = pnl_amiibo_list(&l), rows = n + 1, vis = rows < 8 ? rows : 8;
    if (M.asel < M.atop) M.atop = M.asel; if (M.asel >= M.atop + vis) M.atop = M.asel - vis + 1;
    float row = 70 * s, pw = 900 * s, top = 150 * s, ph = top + vis * row + (n ? 104 : 150) * s;
    float x = (W - pw) / 2, y = (H - ph) / 2;
    const col panel = {.105f, .114f, .141f, .97f}, line = {1, 1, 1, .08f}, white = {1, 1, 1, 1}, dim = {.70f, .72f, .78f, 1};
    col accent, dark; menu_accent(&accent, &dark);
    menu_panel(px, W, H, x, y, pw, ph, s, panel);
    int sr = 0; char on[160] = ""; pnl_amiibo_status(&sr, on, sizeof on);
    text(px, W, H, &M.reg, 24 * s, x + 44 * s, y + 58 * s, sr ? "AMIIBO - THE GAME IS LOOKING FOR ONE" : "AMIIBO", dim);
    char t[200]; snprintf(t, sizeof t, *on ? "On the stand: %.60s" : "Place an amiibo", on);
    text(px, W, H, &M.bold, 36 * s, x + 44 * s, y + 106 * s, t, white);
    rrect(px, W, H, x + 44 * s, y + top - 12 * s, pw - 88 * s, 2 * s, 0, line);
    for (int r = 0; r < vis; r++) {
        int i = M.atop + r; float ry = y + top + r * row; int sel = M.asel == i;
        if (sel) menu_sel(px, W, H, x + 24 * s, ry + 6 * s, pw - 48 * s, row - 12 * s, 16 * s, accent);
        const char *label = i == 0 ? "Take it off the stand" : l[i - 1].title;
        text(px, W, H, &M.bold, 30 * s, x + 56 * s, ry + row / 2 + 10 * s, label, sel ? dark : (i == 0 ? dim : white));
    }
    if (!n) text(px, W, H, &M.reg, 22 * s, x + 56 * s, y + top + vis * row + 40 * s, "You have no amiibo yet: add them in Peanuts Native's game settings (amiibo).", dim);
    const char *hint = rows > vis ? "A  Place      B  Back      Up / Down  More" : "A  Place      B  Back";
    text(px, W, H, &M.reg, 22 * s, x + (pw - text_w(&M.reg, 22 * s, hint)) / 2, y + ph - 38 * s, hint, dim);
    nxhost_overlay_set(0, px, W, H, W * 4);
}

static void clip_text(stbtt_fontinfo *f, float size, char *t, size_t cap, float w) {   // too long: cut with "..."
    if (text_w(f, size, t) <= w) return;
    size_t l = strlen(t); char u[300];
    while (l > 0) { l--; while (l > 0 && ((unsigned char)t[l] & 0xc0) == 0x80) l--; t[l] = 0; snprintf(u, sizeof u, "%s...", t); if (text_w(f, size, u) <= w) break; }
    snprintf(t, cap, "%s", u);
}
static void redraw_cheats(uint32_t *px, int W, int H, float s) {
    int n = cheats_n(), vis = n < 9 ? n : 9;
    if (M.asel >= n) M.asel = n ? n - 1 : 0;
    if (M.asel < M.atop) M.atop = M.asel; if (M.asel >= M.atop + vis) M.atop = M.asel - vis + 1; if (M.atop < 0) M.atop = 0;
    float row = 66 * s, pw = 1040 * s, top = 150 * s, ph = top + (n ? vis * row : 90 * s) + 150 * s, x = (W - pw) / 2, y = (H - ph) / 2;
    const col panel = {.105f, .114f, .141f, .97f}, line = {1, 1, 1, .08f}, white = {1, 1, 1, 1}, dim = {.70f, .72f, .78f, 1}, off = {1, 1, 1, .16f};
    col accent, dark; menu_accent(&accent, &dark);
    menu_panel(px, W, H, x, y, pw, ph, s, panel);
    text(px, W, H, &M.reg, 24 * s, x + 44 * s, y + 58 * s, "CHEATS", dim); vitals_draw(px, W, H, s, x + pw - 44 * s, y + 58 * s, dim);
    char t[300]; int on = cheats_on(); if (!n) snprintf(t, sizeof t, "Not for this version"); else if (on) snprintf(t, sizeof t, "%d of %d on", on, n); else snprintf(t, sizeof t, "All off");
    text(px, W, H, &M.bold, 36 * s, x + 44 * s, y + 106 * s, t, white);
    rrect(px, W, H, x + 44 * s, y + top - 12 * s, pw - 88 * s, 2 * s, 0, line);
    if (!n) text_wrap(px, W, H, 24 * s, x + 44 * s, y + top + 36 * s, pw - 88 * s, "The cheat files of this game's mods are made for another version of it. A cheat works only with the exact version it was written for.", dim);
    for (int r = 0; r < vis; r++) {
        int i = M.atop + r, k = dm_cheat_kind_at(i), sel = M.asel == i; float ry = y + top + r * row, mid = ry + row / 2;
        if (sel) menu_sel(px, W, H, x + 24 * s, ry + 5 * s, pw - 48 * s, row - 10 * s, 14 * s, accent);
        snprintf(t, sizeof t, "%s", dm_cheat_name_at(i)); clip_text(&M.bold, 28 * s, t, sizeof t, pw - 260 * s);
        text(px, W, H, &M.bold, (k == 3 ? 24 : 28) * s, x + 56 * s, mid + 10 * s, t, sel ? dark : k == 0 || k == 1 ? white : dim);
        if (k == 0) {   // a switch
            int o = dm_cheat_on_at(i); float w = 64 * s, h = 34 * s, sx = x + pw - 56 * s - w, sy = mid - h / 2; const col g = {.30f, .80f, .50f, 1};
            rrect(px, W, H, sx, sy, w, h, h / 2, o ? g : sel ? (col){dark.r, dark.g, dark.b, .30f} : off); rrect(px, W, H, o ? sx + w - h + 4 * s : sx + 4 * s, sy + 4 * s, h - 8 * s, h - 8 * s, h / 2 - 4 * s, white);
        } else if (k != 3) { const char *v = k == 1 ? "Always on" : "Can't run"; text(px, W, H, &M.reg, 24 * s, x + pw - 56 * s - text_w(&M.reg, 24 * s, v), mid + 9 * s, v, sel ? dark : dim); }
    }
    const char *why = n && dm_cheat_why_at ? dm_cheat_why_at(M.asel) : "";
    if (why && *why) { snprintf(t, sizeof t, "%s", why); clip_text(&M.reg, 22 * s, t, sizeof t, pw - 88 * s); text(px, W, H, &M.reg, 22 * s, x + 44 * s, y + ph - 88 * s, t, dim); }
    else if (n > vis) { snprintf(t, sizeof t, "%d / %d", M.asel + 1, n); text(px, W, H, &M.reg, 22 * s, x + (pw - text_w(&M.reg, 22 * s, t)) / 2, y + ph - 88 * s, t, dim); }
    const char *hint = n ? "A  On / Off      B  Back      Left / Right  Page" : "B  Back";
    text(px, W, H, &M.reg, 22 * s, x + (pw - text_w(&M.reg, 22 * s, hint)) / 2, y + ph - 38 * s, hint, dim);
    nxhost_overlay_set(0, px, W, H, W * 4);
}

static float text_wrap(uint32_t *px, int W, int H, float size, float x, float y, float w, const char *s, col c) {   // words on lines of at most w; the baseline after the last
    char l[256] = ""; size_t n = 0;
    while (*s) {
        size_t k = strcspn(s, " "), m = n;
        if (n + k + 2 > sizeof l) break;
        if (n) l[m++] = ' ';
        memcpy(l + m, s, k); l[m + k] = 0;
        if (n && text_w(&M.reg, size, l) > w) { l[n] = 0; text(px, W, H, &M.reg, size, x, y, l, c); y += size * 1.4f; memcpy(l, s, k); l[k] = 0; m = 0; }
        n = m + k; s += k; while (*s == ' ') s++;
    }
    if (n) { text(px, W, H, &M.reg, size, x, y, l, c); y += size * 1.4f; }
    return y;
}
static void redraw_online(uint32_t *px, int W, int H, float s, float x, float y, float pw, const char *wifi) {   // the host's online room: its code, on the panel redraw_local drew
    const col line = {1, 1, 1, .08f}, white = {1, 1, 1, 1}, dim = {.70f, .72f, .78f, 1};
    const char *code = net_env("PNL_ONLINE_CODE"); float ph = 640 * s, in = pw - 88 * s, at;
    text(px, W, H, &M.bold, 34 * s, x + 44 * s, y + 116 * s, *code ? "Your online code" : "Friends online can't reach this device", white);
    if (*code) { float z = 50 * s, cw = text_w(&M.bold, z, code); if (cw > in) { z *= in / cw; cw = in; } text(px, W, H, &M.bold, z, x + (pw - cw) / 2, y + 200 * s, code, white); }
    at = text_wrap(px, W, H, 24 * s, x + 44 * s, y + (*code ? 262 : 170) * s, in, net_env("PNL_ONLINE_NOTE"), dim) + 14 * s;
    rrect(px, W, H, x + 44 * s, at - 18 * s, in, 2 * s, 0, line); at += 26 * s;
    if (*code) at = text_wrap(px, W, H, 24 * s, x + 44 * s, at, in, "Create a room in the game's local play (Mario Kart 8 Deluxe: Wireless Play). Friends choose Join in this game's settings and type the code.", white) + 14 * s;
    if (*wifi) { char t[160]; snprintf(t, sizeof t, "Friends on the same Wi-Fi join with the code %s.", wifi); text_wrap(px, W, H, 24 * s, x + 44 * s, at, in, t, dim); }
    text(px, W, H, &M.reg, 22 * s, x + (pw - text_w(&M.reg, 22 * s, "B  Back")) / 2, y + ph - 38 * s, "B  Back", dim);
    nxhost_overlay_set(0, px, W, H, W * 4);
}
static void redraw_local(uint32_t *px, int W, int H, float s) {
    float pw = 980 * s, ph = 640 * s, x = (W - pw) / 2, y = (H - ph) / 2;
    const col panel = {.105f, .114f, .141f, .97f}, line = {1, 1, 1, .08f}, white = {1, 1, 1, 1}, dim = {.70f, .72f, .78f, 1}, box = {1, 1, 1, .10f};
    col accent, dark; menu_accent(&accent, &dark);
    menu_panel(px, W, H, x, y, pw, ph, s, panel);
    text(px, W, H, &M.reg, 24 * s, x + 44 * s, y + 58 * s, local_net() ? "ONLINE ROOM" : "LOCAL PLAY (SAME WI-FI)", dim);
    char code[16] = "", t[200]; uint32_t ip = lan_ip(); if (ip) rc_encode(ip, code);
    if (local_net()) { redraw_online(px, W, H, s, x, y, pw, code); return; }
    if (*code) snprintf(t, sizeof t, "Your room code: %s", code); else snprintf(t, sizeof t, "Not on a Wi-Fi network");
    text(px, W, H, &M.bold, 40 * s, x + 44 * s, y + 110 * s, t, white);
    text(px, W, H, &M.reg, 24 * s, x + 44 * s, y + 150 * s, "To host: create a room in the game's local play and tell the others this code.", dim);
    rrect(px, W, H, x + 44 * s, y + 180 * s, pw - 88 * s, 2 * s, 0, line);
    text(px, W, H, &M.bold, 30 * s, x + 44 * s, y + 236 * s, "Join a room: the host's code", white);
    float bw = 62 * s, bh = 84 * s, gap = 10 * s, bx = x + (pw - (12 * bw + 11 * gap)) / 2, by = y + 270 * s;
    for (int i = 0; i < 12; i++) {
        int sel = M.cpos == i; float cx = bx + i * (bw + gap);
        if (sel) menu_sel(px, W, H, cx, by, bw, bh, 12 * s, accent); else rrect(px, W, H, cx, by, bw, bh, 12 * s, box);
        char ch[2] = { M.code[i] >= 0 ? RC[(int)M.code[i]] : (sel ? '_' : ' '), 0 };
        if (ch[0] != ' ') text(px, W, H, &M.bold, 44 * s, cx + (bw - text_w(&M.bold, 44 * s, ch)) / 2, by + bh / 2 + 16 * s, ch, sel ? dark : white);
    }
    if (M.lmsg[0]) text(px, W, H, &M.reg, 24 * s, x + 44 * s, by + bh + 56 * s, M.lmsg, white);
    text(px, W, H, &M.reg, 24 * s, x + 44 * s, by + bh + 100 * s, "Then open the game's local play and pick the host's room (Mario Kart 8 Deluxe: Wireless Play).", dim);
    const char *hint = "Up / Down  Letter      Left / Right  Move      A  Join      B  Back";
    text(px, W, H, &M.reg, 22 * s, x + (pw - text_w(&M.reg, 22 * s, hint)) / 2, y + ph - 38 * s, hint, dim);
    nxhost_overlay_set(0, px, W, H, W * 4);
}
static void local_join(void) {
    char c[13]; int n = 0; for (int i = 0; i < 12 && M.code[i] >= 0; i++) c[n++] = RC[(int)M.code[i]]; c[n] = 0;
    uint32_t ip = 0; unsigned port = 0;
    if (!rc_decode(c, &ip, &port)) { snprintf(M.lmsg, sizeof M.lmsg, "%s isn't a room code on this Wi-Fi. Check it with the host.", n ? c : "That"); return; }
    char a[64]; snprintf(a, sizeof a, "%u.%u.%u.%u", ip >> 24, ip >> 16 & 255, ip >> 8 & 255, ip & 255);
    if (dm_coop_node_made && dm_coop_node_made() && nxhost_peanuts_local_hosts) {   // the game has its local wireless up: the room goes into its room list
        char spec[96]; snprintf(spec, sizeof spec, "Room %s\t%s\t%u\n", c, a, port);
        int k = nxhost_peanuts_local_hosts(spec);
        snprintf(M.lmsg, sizeof M.lmsg, k > 0 ? "Room %s added: it shows in the game's room list." : "Room %s could not be added.", c);
    } else {   // not yet: the co-op node joins it when the game opens its local play (coop_ldn.c DM_COOP_JOIN: auto becomes join:<it>)
        char j[64]; snprintf(j, sizeof j, "%s:%u", a, port); setenv("DM_COOP_JOIN", j, 1);
        snprintf(M.lmsg, sizeof M.lmsg, "Room %s: the game joins it when you open its local play.", c);
    }
    fprintf(stderr, "[peanuts-run] local play: join room %s\n", c);
}

void pnl_menu_open(void) {
    if (!M.ok || M.open) return;
    M.open = 1; M.sel = IT_RESUME; M.mode = 0; M.toast = 0; cap_refresh();
    long av = -1, sw = -1; FILE *mf = fopen("/proc/meminfo", "r");   // players open the menu when something looks wrong: the memory left then goes to the log
    if (mf) { char l[128]; while (fgets(l, sizeof l, mf)) { sscanf(l, "MemAvailable: %ld", &av); sscanf(l, "SwapFree: %ld", &sw); } fclose(mf); }
    fprintf(stderr, "[peanuts-run] in-game menu opened (%ld MiB of memory available, %ld MiB of swap free)\n", av < 0 ? av : av >> 10, sw < 0 ? sw : sw >> 10);
    pnl_menu_redraw();
}
void pnl_menu_close(void) {
    if (!M.open) return;
    M.open = 0; nxhost_overlay_set(0, NULL, 0, 0, 0);
    fprintf(stderr, "[peanuts-run] in-game menu closed\n");
}
void pnl_menu_toggle(void) { if (M.open) pnl_menu_close(); else pnl_menu_open(); }

static void move(int dir) {
    int it = M.sel;
    for (int k = 0; k < IT_N; k++) { it = (it + dir + IT_N) % IT_N; if (item_shown(it)) break; }
    M.sel = it;
}
static int change(int dir) {
    switch (M.sel) {
    case IT_BOTTOM: atomic_store(&pnl_bottom_blank, !atomic_load(&pnl_bottom_blank)); return 1;
    case IT_CAP: cap_step(dir); return 1;
    case IT_SMOOTH: smooth_step(dir); return 1;
    case IT_CRT: crt_step(dir); return 1;
    case IT_POWER: power_step(dir); return 1;
    case IT_FPS: M.show_fps = !M.show_fps; if (!M.show_fps) { nxhost_overlay_set(1, NULL, 0, 0, 0); M.fps_shown = -1; } return 1;
    case IT_MODE: { int m = dm_opmode() == 0 ? 1 : 0; dm_set_opmode(m); fprintf(stderr, "[peanuts-run] console mode: %s\n", m ? "docked" : "handheld"); return 1; }
    default: return 0;
    }
}
static void cheat_flip(int i) {
    if (i < 0 || i >= cheats_n() || dm_cheat_kind_at(i) != 0) return;
    dm_cheat_toggle(i); fprintf(stderr, "[peanuts-run] cheat \"%s\": %s\n", dm_cheat_name_at(i), dm_cheat_on_at(i) ? "on" : "off");
}
int pnl_menu_input(int what) {
    if (!M.open) return PNL_MENU_NONE;
    if (M.mode == 1) {
        const pnl_amiibo *l; int rows = pnl_amiibo_list(&l) + 1;
        switch (what) {
        case PNL_IN_UP: M.asel = (M.asel + rows - 1) % rows; break;
        case PNL_IN_DOWN: M.asel = (M.asel + 1) % rows; break;
        case PNL_IN_BACK: M.mode = 0; break;
        case PNL_IN_OK: if (M.asel == 0) pnl_amiibo_remove(); else pnl_amiibo_place(M.asel - 1); pnl_menu_close(); return PNL_MENU_NONE;
        default: return PNL_MENU_NONE;
        }
        pnl_menu_redraw();
        return PNL_MENU_NONE;
    }
    if (M.mode == 3) {
        int n = cheats_n(); if (!n && what != PNL_IN_BACK) return PNL_MENU_NONE;
        switch (what) {
        case PNL_IN_UP: M.asel = (M.asel + n - 1) % n; break;
        case PNL_IN_DOWN: M.asel = (M.asel + 1) % n; break;
        case PNL_IN_LEFT: M.asel = M.asel > 8 ? M.asel - 8 : 0; break;
        case PNL_IN_RIGHT: M.asel = M.asel + 8 < n ? M.asel + 8 : n - 1; break;
        case PNL_IN_BACK: M.mode = 0; break;
        case PNL_IN_OK: cheat_flip(M.asel); break;
        default: return PNL_MENU_NONE;
        }
        pnl_menu_redraw();
        return PNL_MENU_NONE;
    }
    if (M.mode == 2 && local_net()) { if (what != PNL_IN_BACK && what != PNL_IN_OK) return PNL_MENU_NONE; M.mode = 0; pnl_menu_redraw(); return PNL_MENU_NONE; }   // the online code's page
    if (M.mode == 2) {
        int i = M.cpos, first = i == 0;
        switch (what) {
        case PNL_IN_UP: case PNL_IN_DOWN: {
            if (first) { static const char F[] = "CBAD"; int k = 0; for (int j = 0; j < 4; j++) if (M.code[0] >= 0 && RC[(int)M.code[0]] == F[j]) k = j;
                         k = (k + (what == PNL_IN_UP ? 1 : 3)) % 4; M.code[0] = (signed char)rc_digit(F[k]); }
            else { int v = M.code[i] + (what == PNL_IN_UP ? 1 : -1); if (v > 31) v = -1; if (v < -1) v = 31; M.code[i] = (signed char)v; }   // -1: blank (the code ends before it)
            M.lmsg[0] = 0; break; }
        case PNL_IN_LEFT: if (M.cpos > 0) M.cpos--; break;
        case PNL_IN_RIGHT: if (M.cpos < 11) { M.cpos++; if (M.code[M.cpos] < 0 && M.code[M.cpos - 1] >= 0) M.code[M.cpos] = 0; } break;
        case PNL_IN_BACK: M.mode = 0; break;
        case PNL_IN_OK: local_join(); break;
        default: return PNL_MENU_NONE;
        }
        pnl_menu_redraw();
        return PNL_MENU_NONE;
    }
    switch (what) {
    case PNL_IN_UP: move(-1); break;
    case PNL_IN_DOWN: move(1); break;
    case PNL_IN_LEFT: if (!change(-1)) return PNL_MENU_NONE; break;
    case PNL_IN_RIGHT: if (!change(1)) return PNL_MENU_NONE; break;
    case PNL_IN_BACK: pnl_menu_close(); return PNL_MENU_NONE;
    case PNL_IN_OK:
        if (M.sel == IT_RESUME) { pnl_menu_close(); return PNL_MENU_NONE; }
        if (M.sel == IT_QUIT) { pnl_menu_close(); return PNL_MENU_QUIT; }
        if (M.sel == IT_SHOT) { pnl_menu_close(); shot_take(); return PNL_MENU_NONE; }
        if (M.sel == IT_CHEATS) { M.mode = 3; M.asel = 0; M.atop = 0; while (M.asel < cheats_n() - 1 && dm_cheat_kind_at(M.asel) == 3) M.asel++; break; }
        if (M.sel == IT_AMIIBO) { M.mode = 1; M.asel = 1; M.atop = 0; break; }
        if (M.sel == IT_LOCAL) {   // the room code page: only a node that hosts or looks (auto) takes another room; the launcher's Join already names one
            if (!local_auto()) { pnl_menu_redraw(); return PNL_MENU_NONE; }
            M.mode = 2; M.cpos = 1; M.lmsg[0] = 0;
            if (M.code[0] < 0 || !M.code[0]) { memset(M.code, -1, sizeof M.code); uint32_t ip = lan_ip(); char c[16] = "C0000"; if (ip) { rc_encode(ip, c); c[5] = 0; } for (int k = 0; k < 5 && c[k]; k++) M.code[k] = (signed char)rc_digit(c[k]); }
            break; }
        if (M.sel == IT_CAPTURE) {   // the frame after the menu closes is captured (the game waits about 20 s while it is written)
            const char *h = getenv("HOME"), *t = getenv("PNL_TITLE_ID"); char path[1024]; time_t now = time(NULL); struct tm tmv; localtime_r(&now, &tmv); char st[32]; strftime(st, sizeof st, "%Y%m%d-%H%M%S", &tmv);
            snprintf(path, sizeof path, "%s/.local/share/peanuts-native/captures/%s-%s.nvncap", h ? h : ".", t ? t : "game", st);
            if (pnl_capture_request(path)) { g_capture_said = 1; fprintf(stderr, "[peanuts-run] debug capture asked: %s\n", path); }
            pnl_menu_close(); return PNL_MENU_NONE; }
        change(1); break;
    default: return PNL_MENU_NONE;
    }
    pnl_menu_redraw();
    return PNL_MENU_NONE;
}

// The frame rate counter (top right), redrawn twice a second while it is on
static void toast_draw(const char *t) {
    float s = M.h / 1080.f; if (s < .5f) s = .5f;
    float wide = text_w(&M.bold, 28 * s, t) + 60 * s; if (wide > M.w * .94f) { s *= M.w * .94f / wide; wide = text_w(&M.bold, 28 * s, t) + 60 * s; }
    int w = (int)wide, h = (int)(64 * s); uint32_t *px = calloc((size_t)w * h, 4); if (!px) return;
    col hi, on_; menu_accent(&hi, &on_);
    rrect(px, w, h, 0, 0, w, h, 16 * s, (col){.06f, .06f, .08f, .88f}); text(px, w, h, &M.bold, 28 * s, 30 * s, h / 2 + 10 * s, t, hi);
    nxhost_overlay_set(0, px, w, h, w * 4); free(px);
}
// The launcher's word to the player (PNL_NOTICE: a file it replaces with a new line, as when it made room in memory), 9 s long; behind the open menu it waits
static void notice_toast(uint64_t now_ms) {
    static const char *f; static int ready; static uint64_t last; static struct timespec seen; static ino_t ino;
    if (!ready) { ready = 1; f = getenv("PNL_NOTICE"); }
    if (!f || !*f || M.open || now_ms - last < 500) return;
    last = now_ms;
    if (M.toast == 2 && now_ms > M.toast_until) { M.toast = 0; nxhost_overlay_set(0, NULL, 0, 0, 0); }
    struct stat st; if (stat(f, &st) || (st.st_ino == ino && st.st_mtim.tv_sec == seen.tv_sec && st.st_mtim.tv_nsec == seen.tv_nsec)) return;
    ino = st.st_ino; seen = st.st_mtim;
    char t[200] = ""; FILE *h = fopen(f, "re"); if (!h) return; if (!fgets(t, sizeof t, h)) t[0] = 0; fclose(h); t[strcspn(t, "\n")] = 0;
    if (*t) { M.toast = 2; M.toast_until = now_ms + 9000; toast_draw(t); }
}
static void amiibo_toast(uint64_t now_ms) {
    // the game started looking for an amiibo: a note at the top for 5 s, once per search (the stand is in the in-game menu)
    if (!pnl_amiibo_enabled()) return;
    static uint64_t last; if (now_ms - last < 250) return; last = now_ms;
    int sr = 0; pnl_amiibo_status(&sr, NULL, 0);
    if (sr && !M.searching && !M.open) {
        M.toast = 1; M.toast_until = now_ms + 5000;
        toast_draw("The game is looking for an amiibo: Start + Select, then amiibo");
    }
    M.searching = sr;
    if (M.toast == 1 && !M.open && (now_ms > M.toast_until || !sr)) { M.toast = 0; nxhost_overlay_set(0, NULL, 0, 0, 0); }
}
// ---- the touch buttons of the bottom screen's stats page (pnl_stats.c, another thread): what a button says, and a press, done at the next tick ----
int pnl_menu_quick_label(int q, char *out, size_t n) {   // 0: not for this game
    if (!M.ok) return 0;
    if (q == PNL_QUICK_SHOT && shot_can()) { snprintf(out, n, "Screenshot"); return 1; }
    if (q == PNL_QUICK_POWER && item_shown(IT_POWER)) { snprintf(out, n, "%s", POWER_NAMES[power_get()]); return 1; }
    if (q == PNL_QUICK_CAP) { int c = atomic_load(&g_cap_now); if (c < 0) return 0; if (c) snprintf(out, n, "Cap %d fps", c); else snprintf(out, n, "No fps cap"); return 1; }
    if (q == PNL_QUICK_CHEATS && cheats_n() > 0) { int k = cheats_on(); if (k) snprintf(out, n, "Cheats: %d on", k); else snprintf(out, n, "Cheats"); return 1; }
    return 0;
}
void pnl_menu_quick(int q) { atomic_fetch_or(&g_quick, 1u << q); }
int pnl_menu_cheats(void) { return M.ok ? cheats_n() : 0; }
int pnl_menu_cheat(int i, char *name, size_t n, int *on) { if (i < 0 || i >= cheats_n()) return -1; snprintf(name, n, "%s", dm_cheat_name_at(i)); *on = dm_cheat_on_at(i); return dm_cheat_kind_at(i); }
void pnl_menu_cheat_flip(int i) { atomic_store(&g_quick_cheat, i); }
static void quick_tick(uint64_t now_ms) {
    static uint64_t last; unsigned q = atomic_exchange(&g_quick, 0); int c = atomic_exchange(&g_quick_cheat, -1);
    if (q & 1u << PNL_QUICK_SHOT) shot_take();
    if (q & 1u << PNL_QUICK_POWER) power_step(1);
    if (q & 1u << PNL_QUICK_CAP) { cap_refresh(); cap_step(1); }
    if (c >= 0) cheat_flip(c);
    if (q || now_ms - last > 1000) { last = now_ms; int rates, lim, cap = cap_read(&rates, &lim); atomic_store(&g_cap_now, rates ? cap : -1); }
    if ((q || c >= 0) && M.open) pnl_menu_redraw();
}
void pnl_menu_tick(uint64_t now_ms) {
    if (M.ok) {
        amiibo_toast(now_ms); notice_toast(now_ms); saver_tick(now_ms); quick_tick(now_ms); shot_tick();
        if (M.toast == 3 && mono_ms() > M.toast_until) { M.toast = 0; if (!M.open) nxhost_overlay_set(0, NULL, 0, 0, 0); }
        if (M.open && M.mode != 2 && now_ms - M.vit_t > 10000) { if (M.vit_t) pnl_menu_redraw(); M.vit_t = now_ms; }   // the clock and the battery stay right in an open menu
    }
    if (!M.ok || !M.show_fps || now_ms - M.fps_t < 500) return;
    M.fps_t = now_ms;
    float v[5] = {0}; nxhost_fps(v, 5); int f = (int)(v[0] + .5f), made = v[3] == 1.f ? (int)(v[1] + .5f) : 0, both = f + made * 1000;   // made: with Smooth motion's frames
    if (both == M.fps_shown) return;
    M.fps_shown = both;
    float s = M.h / 1080.f; if (s < .5f) s = .5f;
    char t[32]; if (made > f) snprintf(t, sizeof t, "%d > %d FPS", f, made); else snprintf(t, sizeof t, "%d FPS", f);
    int w = (int)(text_w(&M.bold, 30 * s, t) + 40 * s), h = (int)(52 * s);
    uint32_t *px = realloc(M.fpx, (size_t)w * h * 4); if (!px) return; M.fpx = px;
    memset(px, 0, (size_t)w * h * 4);
    rrect(px, w, h, 4 * s, 4 * s, w - 8 * s, h - 8 * s, 12 * s, (col){.06f, .06f, .08f, .78f});
    col c = f >= 55 ? (col){.55f, .95f, .55f, 1} : f >= 28 ? (col){1, .85f, .35f, 1} : (col){1, .45f, .40f, 1};
    text(px, w, h, &M.bold, 30 * s, 20 * s, h / 2 + 11 * s, t, c);
    nxhost_overlay_set(1, px, w, h, w * 4);
}
