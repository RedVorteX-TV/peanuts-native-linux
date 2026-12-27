/* peanuts-bottom: shows the game's companion page on the AYN Thor's bottom screen.
 *
 * Started by peanuts-run once a companion package has loaded:
 *   ArmadaOS Game Mode:   armada-run-bottom -- peanuts-bottom <map>
 *   Desktop / elsewhere:  peanuts-bottom <map>   (opens on the second monitor)
 *
 * In Game Mode the bottom screen is a separate Xwayland display that ArmadaLive normally owns.
 * Like the Eden Duo (Fritchii) helper, this window loads /armada-bottom-env, opens on that display
 * with the X11 driver and marks itself as the bottom layer's Steam game (STEAM_GAME and
 * GAMESCOPECTRL_BASELAYER_APPID), raising itself above ArmadaLive.  It claims the screen again
 * every couple of seconds in case ArmadaLive comes back to the front.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <SDL3/SDL.h>
#include <dlfcn.h>
#include <errno.h>
#include <math.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>

#include "pnl_bottom.h"

#define LOG(...) do { fprintf(stderr, "peanuts-bottom: " __VA_ARGS__); fputc('\n', stderr); fflush(stderr); } while (0)

static volatile sig_atomic_t g_stop;
static void on_signal(int s) { (void)s; g_stop = 1; }

/* ---- ArmadaOS bottom display ---------------------------------------------------------------- */

static int armada_env_path(char *out, size_t n) {
    const char *o = getenv("PNL_BOTTOM_ENV");
    if (o && *o) { snprintf(out, n, "%s", o); return access(out, R_OK) == 0; }
    const char *rt = getenv("XDG_RUNTIME_DIR");
    if (rt && *rt) { snprintf(out, n, "%s/armada-bottom-env", rt); if (access(out, R_OK) == 0) return 1; }
    snprintf(out, n, "/run/user/%u/armada-bottom-env", (unsigned)getuid());
    if (access(out, R_OK) == 0) return 1;
    snprintf(out, n, "/armada-bottom-env");
    return access(out, R_OK) == 0;
}

static int load_armada_env(void) {
    char path[512];
    if (!armada_env_path(path, sizeof path)) return 0;
    FILE *f = fopen(path, "r");
    if (!f) return 0;
    char line[2048];
    while (fgets(line, sizeof line, f)) {
        size_t l = strlen(line);
        while (l && (line[l - 1] == '\n' || line[l - 1] == '\r')) line[--l] = 0;
        if (!l || line[0] == '#') continue;
        char *eq = strchr(line, '=');
        if (!eq) continue;
        *eq = 0;
        char *key = line, *val = eq + 1;
        if (!strncmp(key, "export ", 7)) key += 7;
        size_t vl = strlen(val);
        if (vl >= 2 && ((val[0] == '"' && val[vl - 1] == '"') || (val[0] == '\'' && val[vl - 1] == '\''))) {
            val[vl - 1] = 0; val++;
        }
        setenv(key, val, 1);
    }
    fclose(f);
    return 1;
}

/* libX11 is loaded at run time so the AppImage does not need it on Wayland-only setups. */
typedef struct _XDisplay XDisplay;
typedef unsigned long XID_t;
static struct {
    void *lib;
    XID_t (*InternAtom)(XDisplay *, const char *, int);
    int (*ChangeProperty)(XDisplay *, XID_t, XID_t, XID_t, int, int, const unsigned char *, int);
    int (*RaiseWindow)(XDisplay *, XID_t);
    int (*Flush)(XDisplay *);
} X;

static int load_x11(void) {
    X.lib = dlopen("libX11.so.6", RTLD_NOW | RTLD_LOCAL);
    if (!X.lib) { LOG("libX11.so.6 not found: %s", dlerror()); return 0; }
    X.InternAtom = (XID_t (*)(XDisplay *, const char *, int))dlsym(X.lib, "XInternAtom");
    X.ChangeProperty = (int (*)(XDisplay *, XID_t, XID_t, XID_t, int, int, const unsigned char *, int))dlsym(X.lib, "XChangeProperty");
    X.RaiseWindow = (int (*)(XDisplay *, XID_t))dlsym(X.lib, "XRaiseWindow");
    X.Flush = (int (*)(XDisplay *))dlsym(X.lib, "XFlush");
    return X.InternAtom && X.ChangeProperty && X.RaiseWindow && X.Flush;
}

/* The same Steam app id the Thor Eden Duo helper uses for the bottom layer. */
#define THOR_BOTTOM_APPID 852199u
#define XA_CARDINAL_ 6

static void claim_bottom(SDL_Window *win, int verbose) {
    if (!X.lib || strcmp(SDL_GetCurrentVideoDriver() ? SDL_GetCurrentVideoDriver() : "", "x11")) return;
    SDL_PropertiesID p = SDL_GetWindowProperties(win);
    XDisplay *dpy = (XDisplay *)SDL_GetPointerProperty(p, SDL_PROP_WINDOW_X11_DISPLAY_POINTER, NULL);
    XID_t xid = (XID_t)SDL_GetNumberProperty(p, SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0);
    if (!dpy || !xid) return;
    uint32_t appid = THOR_BOTTOM_APPID;
    XID_t steam = X.InternAtom(dpy, "STEAM_GAME", 0);
    XID_t base = X.InternAtom(dpy, "GAMESCOPECTRL_BASELAYER_APPID", 0);
    X.ChangeProperty(dpy, xid, steam, XA_CARDINAL_, 32, 0, (const unsigned char *)&appid, 1);
    if (base) X.ChangeProperty(dpy, xid, base, XA_CARDINAL_, 32, 0, (const unsigned char *)&appid, 1);
    X.RaiseWindow(dpy, xid);
    X.Flush(dpy);
    if (verbose) LOG("claimed the bottom screen (X window 0x%lx)", (unsigned long)xid);
}

/* ---- main ------------------------------------------------------------------------------------- */

// ---------- the CRT filter on the bottom screen (PNL_BOTTOM_CRT = DM_VK_CRT's look, 1 to 5; Peanuts Native 0.1.11's "Also on the bottom screen") ----------
// The Android app draws upstream's crt.frag as an AGSL shader over the page (CompanionCrt). Here the SDL renderer does it: the look's per-pixel factor is worked
// out once per window size (crt.frag's math, with the beam's width and the dot matrix's bloom at a mid grey, so the factor does not depend on the picture),
// the page is drawn into a target (bent through a grid for the curved look), multiplied by the factor (MOD), and drawn brighter by the factor's gain (ADD).
static const float CRT_LOOKS[6][7] = {{0}, {360, 0.55f, 0, 0, 0, 1.20f, 0}, {270, 0.70f, 0.30f, 0, 0.20f, 1.40f, 0}, {270, 0.70f, 0.30f, 0.035f, 0.40f, 1.45f, 0},
                                      {270, 0, 0, 0, 0, 1, 1}, {180, 0, 0, 0, 0, 1, 2}};
static float crt_fract(float x) { return x - floorf(x); }
static void crt_warp(float curv, float lx, float ly, float *ox, float *oy) {   // crt.frag: c = l*2-1; c *= 1 + k.w * c.yx^2
    float cx = lx * 2 - 1, cy = ly * 2 - 1, nx = cx * (1 + curv * cy * cy), ny = cy * (1 + curv * cx * cx);
    *ox = nx * 0.5f + 0.5f; *oy = ny * 0.5f + 0.5f;
}
// The factor texture (RGB in 0..1) and the gain that multiplies it back
static SDL_Texture *crt_factor(SDL_Renderer *ren, int mode, int W, int H, float *gain) {
    const float *L = CRT_LOOKS[mode];
    float rows = fmaxf(1, fminf(L[0], H / 3.0f)), pitch = W >= 2400 || H >= 1400 ? 4 : 3;
    float *f = malloc((size_t)W * H * 3 * sizeof *f); if (!f) return NULL;
    float mx = 0;
    for (int y = 0; y < H; y++) for (int x = 0; x < W; x++) {
        float px_ = x + 0.5f, py = y + 0.5f, lx, ly, r, g, b;
        crt_warp(L[3], px_ / W, py / H, &lx, &ly);
        float ex = fminf(fmaxf((0.5f - fabsf(lx - 0.5f)) * W, 0), 1), ey = fminf(fmaxf((0.5f - fabsf(ly - 0.5f)) * H, 0), 1), edge = ex * ey;
        if (L[6] > 1.5f) {   // LCD3x
            float ax = px_ * (rows / H) * 6.2831853f, ay = py * (rows / H) * 6.2831853f, yf = (16 + sinf(ay)) / 17;
            r = yf * (4 + sinf(ax + 3.1415927f * 0.5f)) / 5; g = yf * (4 + sinf(ax + 3.1415927f * (0.5f - 2.0f / 3))) / 5; b = yf * (4 + sinf(ax + 3.1415927f * (0.5f - 4.0f / 3))) / 5;
        } else if (L[6] > 0.5f) {   // dot matrix
            float fx = crt_fract(px_ * (rows / H)), fy = crt_fract(py * (rows / H)), w = 0;
            for (int j = -1; j <= 1; j++) for (int i = -1; i <= 1; i++) { float dx = fx - i - 0.5f, dy = fy - j - 0.5f; w += expf(-2.4f * sqrtf(dx * dx + dy * dy)); }
            float mid = expf(-2.4f * sqrtf((fx - 0.5f) * (fx - 0.5f) + (fy - 0.5f) * (fy - 0.5f)));
            r = g = b = 0.35f * 1.2f * mid + 0.65f * w;
        } else {   // scanlines and the CRT looks: sqrt(col^2 * beam * mask * vignette * brightness) = col * sqrt(...)
            float ff = crt_fract(ly * rows) - 0.5f, sigma = 0.32f, beam = expf(-0.5f * ff * ff / (sigma * sigma));
            float k = 1 + (beam * 1.25f - 1) * L[1];
            float mr = 1, mg = 1, mb = 1;
            if (L[2] > 0) { float sp = crt_fract(px_ / pitch) * 3; mr = 1 + ((sp < 1 ? 2.25f : 0.25f) - 1) * L[2]; mg = 1 + ((sp >= 1 && sp < 2 ? 2.25f : 0.25f) - 1) * L[2]; mb = 1 + ((sp >= 2 ? 2.25f : 0.25f) - 1) * L[2]; }
            float v = 16 * lx * ly * (1 - lx) * (1 - ly); v = powf(fminf(fmaxf(v, 0), 1), 0.35f); float vig = 1 + (v - 1) * L[4];
            float c = k * vig * L[5];
            r = sqrtf(fmaxf(c * mr, 0)); g = sqrtf(fmaxf(c * mg, 0)); b = sqrtf(fmaxf(c * mb, 0));
        }
        r *= edge; g *= edge; b *= edge;
        float *o = f + ((size_t)y * W + x) * 3; o[0] = r; o[1] = g; o[2] = b;
        if (r > mx) mx = r; if (g > mx) mx = g; if (b > mx) mx = b;
    }
    if (mx <= 0) mx = 1;
    uint8_t *px = malloc((size_t)W * H * 4);
    if (!px) { free(f); return NULL; }
    for (size_t i = 0; i < (size_t)W * H; i++) { for (int c = 0; c < 3; c++) px[i * 4 + c] = (uint8_t)lrintf(fminf(f[i * 3 + c] / mx, 1) * 255); px[i * 4 + 3] = 255; }
    free(f);
    SDL_Texture *t = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STATIC, W, H);
    if (t) { SDL_UpdateTexture(t, NULL, px, W * 4); SDL_SetTextureBlendMode(t, SDL_BLENDMODE_MOD); SDL_SetTextureScaleMode(t, SDL_SCALEMODE_NEAREST); }
    free(px);
    *gain = mx;
    return t;
}
// The page drawn into the target: flat, or bent through a 48 x 48 grid for the curved look (each screen point shows the page at crt.frag's warped place)
static void crt_page(SDL_Renderer *ren, SDL_Texture *page, float curv, int W, int H) {
    if (curv <= 0) { SDL_RenderTexture(ren, page, NULL, NULL); return; }
    enum { N = 48 };
    static SDL_Vertex v[(N + 1) * (N + 1)]; static int idx[N * N * 6];
    for (int j = 0; j <= N; j++) for (int i = 0; i <= N; i++) {
        float lx = (float)i / N, ly = (float)j / N, ux, uy; crt_warp(curv, lx, ly, &ux, &uy);
        SDL_Vertex *q = &v[j * (N + 1) + i];
        q->position.x = lx * W; q->position.y = ly * H; q->tex_coord.x = fminf(fmaxf(ux, 0), 1); q->tex_coord.y = fminf(fmaxf(uy, 0), 1);
        q->color.r = q->color.g = q->color.b = q->color.a = 1;
    }
    int n = 0;
    for (int j = 0; j < N; j++) for (int i = 0; i < N; i++) {
        int a = j * (N + 1) + i, b = a + 1, c = a + N + 1, d = c + 1;
        idx[n++] = a; idx[n++] = b; idx[n++] = c; idx[n++] = b; idx[n++] = d; idx[n++] = c;
    }
    SDL_RenderGeometry(ren, page, v, (N + 1) * (N + 1), idx, n);
}

static int env_int(const char *k, int def) {
    const char *v = getenv(k);
    return (v && *v) ? atoi(v) : def;
}

static SDL_DisplayID pick_display(int armada) {
    int n = 0;
    SDL_DisplayID *ids = SDL_GetDisplays(&n);
    SDL_DisplayID pick = 0;
    if (!ids || n <= 0) { SDL_free(ids); return 0; }
    for (int i = 0; i < n; i++) {
        SDL_Rect b = {0};
        SDL_GetDisplayBounds(ids[i], &b);
        LOG("display %d: %s %dx%d at %d,%d", i, SDL_GetDisplayName(ids[i]) ? SDL_GetDisplayName(ids[i]) : "?", b.w, b.h, b.x, b.y);
    }
    int want = env_int("PNL_BOTTOM_DISPLAY", -1);
    if (want >= 0 && want < n) pick = ids[want];
    else if (armada) pick = ids[0];   /* the bottom Xwayland holds only the bottom screen */
    else if (n >= 2) {
        int game = env_int("PNL_GAME_DISPLAY", 0);
        if (game < 0 || game >= n) game = 0;
        /* Prefer the screen that is not the game's; among several, the smallest (the Thor's 3.9"). */
        long best = -1;
        for (int i = 0; i < n; i++) {
            if (i == game) continue;
            SDL_Rect b = {0};
            SDL_GetDisplayBounds(ids[i], &b);
            long area = (long)b.w * b.h;
            if (best < 0 || area < best) { best = area; pick = ids[i]; }
        }
    }
    SDL_free(ids);
    return pick;
}

int main(int argc, char **argv) {
    if (argc < 2) { fprintf(stderr, "usage: %s <map>\n", argv[0]); return 2; }
    const char *map_path = argv[1];
    signal(SIGTERM, on_signal);
    signal(SIGINT, on_signal);
    signal(SIGHUP, on_signal);
    unsetenv("LD_PRELOAD");

    int fd = open(map_path, O_RDWR | O_CLOEXEC);
    if (fd < 0) { LOG("cannot open %s: %s", map_path, strerror(errno)); return 1; }
    void *map = mmap(NULL, PNB_MAP_BYTES, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    close(fd);
    if (map == MAP_FAILED) { LOG("mmap failed: %s", strerror(errno)); return 1; }
    pnb_header *h = (pnb_header *)map;
    if (h->magic != PNB_MAGIC || h->version != PNB_VERSION) { LOG("bad map header"); return 1; }
    PNB_STORE32(&h->helper_pid, (uint32_t)getpid());
    pid_t host = (pid_t)h->host_pid;

    /* Game Mode: armada-run-bottom may write the env file just as we start. */
    int armada = 0;
    int force_armada = env_int("PNL_BOTTOM_ARMADA", 0);
    for (int i = 0; i < (force_armada ? 50 : 1); i++) {
        if (load_armada_env()) { armada = 1; if (getenv("DISPLAY") && *getenv("DISPLAY")) break; }
        if (force_armada) usleep(100000);
    }
    if (force_armada) armada = 1;
    if (armada) {
        const char *d = getenv("DISPLAY");
        if (!d || !*d) { LOG("Game Mode bottom screen has no DISPLAY; giving up"); return PNB_EXIT_NO_SCREEN; }
        // PNL_BOTTOM_VIDEO (the launcher's Settings › Bottom screen window): x11 (default; the window claims the bottom screen with gamescope's
        // atoms) or wayland (a client of the bottom gamescope's own Wayland socket, as ArmadaOS's KDE apps are: gamescope-secondary)
        const char *vid = getenv("PNL_BOTTOM_VIDEO");
        if (vid && !strcmp(vid, "wayland")) {
            if (!getenv("WAYLAND_DISPLAY") || !*getenv("WAYLAND_DISPLAY")) setenv("WAYLAND_DISPLAY", "gamescope-secondary", 1);
            setenv("SDL_VIDEODRIVER", "wayland,x11", 1);
        } else setenv("SDL_VIDEODRIVER", "x11", 1);
        load_x11();
        LOG("Game Mode bottom screen on DISPLAY=%s, WAYLAND_DISPLAY=%s (asked for %s)", d, getenv("WAYLAND_DISPLAY") ? getenv("WAYLAND_DISPLAY") : "-", vid && *vid ? vid : "x11");
    }
    SDL_SetHint(SDL_HINT_VIDEO_MINIMIZE_ON_FOCUS_LOSS, "0");
    SDL_SetHint(SDL_HINT_MOUSE_TOUCH_EVENTS, "0");
    SDL_SetHint(SDL_HINT_TOUCH_MOUSE_EVENTS, "0");
    SDL_SetHint(SDL_HINT_APP_NAME, "Peanuts Native Companion");
    SDL_SetHint(SDL_HINT_VIDEO_X11_NET_WM_BYPASS_COMPOSITOR, "0");
    alarm(8);   // a connection to the bottom screen that hangs (14 s, then a crash: log edddc0d4): ended, and peanuts-run starts the window again
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS)) { LOG("SDL_Init: %s", SDL_GetError()); return 1; }
    if (!armada && !strcmp(SDL_GetCurrentVideoDriver() ? SDL_GetCurrentVideoDriver() : "", "x11")) load_x11();
    { int nt = 0; SDL_TouchID *td = SDL_GetTouchDevices(&nt);   // for the log: whether this connection sees a touchscreen at all
      LOG("video driver %s; touch devices: %d%s%s", SDL_GetCurrentVideoDriver() ? SDL_GetCurrentVideoDriver() : "?", nt, nt && td ? ", the first: " : "", nt && td && SDL_GetTouchDeviceName(td[0]) ? SDL_GetTouchDeviceName(td[0]) : "");
      SDL_free(td); }

    SDL_DisplayID disp = pick_display(armada);
    if (!disp) { LOG("no second screen found"); SDL_Quit(); return PNB_EXIT_NO_SCREEN; }
    SDL_Rect b = {0};
    SDL_GetDisplayBounds(disp, &b);
    if (b.w <= 0 || b.h <= 0) { b.w = 1240; b.h = 1080; }

    SDL_PropertiesID cp = SDL_CreateProperties();
    SDL_SetStringProperty(cp, SDL_PROP_WINDOW_CREATE_TITLE_STRING, "Peanuts Native Companion");
    SDL_SetNumberProperty(cp, SDL_PROP_WINDOW_CREATE_X_NUMBER, SDL_WINDOWPOS_CENTERED_DISPLAY(disp));
    SDL_SetNumberProperty(cp, SDL_PROP_WINDOW_CREATE_Y_NUMBER, SDL_WINDOWPOS_CENTERED_DISPLAY(disp));
    SDL_SetNumberProperty(cp, SDL_PROP_WINDOW_CREATE_WIDTH_NUMBER, b.w);
    SDL_SetNumberProperty(cp, SDL_PROP_WINDOW_CREATE_HEIGHT_NUMBER, b.h);
    SDL_SetBooleanProperty(cp, SDL_PROP_WINDOW_CREATE_BORDERLESS_BOOLEAN, true);
    SDL_SetBooleanProperty(cp, SDL_PROP_WINDOW_CREATE_FULLSCREEN_BOOLEAN, !env_int("PNL_BOTTOM_WINDOWED", 0));
    SDL_SetBooleanProperty(cp, SDL_PROP_WINDOW_CREATE_FOCUSABLE_BOOLEAN, armada ? true : false);
    SDL_Window *win = SDL_CreateWindowWithProperties(cp);
    SDL_DestroyProperties(cp);
    if (!win) { LOG("window: %s", SDL_GetError()); SDL_Quit(); return 1; }
    SDL_Renderer *ren = SDL_CreateRenderer(win, NULL);
    if (!ren) { LOG("renderer: %s", SDL_GetError()); SDL_DestroyWindow(win); SDL_Quit(); return 1; }
    SDL_SetRenderVSync(ren, 1);
    if (armada) SDL_HideCursor();

    SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
    SDL_RenderClear(ren);
    SDL_RenderPresent(ren);
    alarm(0);
    if (armada) claim_bottom(win, 1);

    int pw = 0, ph = 0;
    SDL_GetWindowSizeInPixels(win, &pw, &ph);
    PNB_STORE32(&h->panel_w, (uint32_t)pw);
    PNB_STORE32(&h->panel_h, (uint32_t)ph);
    snprintf(h->where, sizeof h->where, "%s %s%s", SDL_GetCurrentVideoDriver(),
             armada ? (getenv("DISPLAY") ? getenv("DISPLAY") : "?") : (SDL_GetDisplayName(disp) ? SDL_GetDisplayName(disp) : "?"),
             armada ? " (Game Mode)" : "");
    PNB_STORE32(&h->helper_ready, PNB_LOAD32(&h->helper_ready) + 1);
    LOG("window %dx%d on %s", pw, ph, h->where);

    SDL_Texture *tex = NULL;
    int tw = 0, th = 0;
    uint64_t shown_seq = 0;
    int need_draw = 0;
    unsigned tick = 0;
    int mouse_down = 0;
    int crt_mode = env_int("PNL_BOTTOM_CRT", 0); if (crt_mode < 0 || crt_mode > 5) crt_mode = 0;
    SDL_Texture *crt_f = NULL, *crt_t = NULL; int crt_w = 0, crt_h = 0; float crt_gain = 1;

    while (!g_stop && !PNB_LOAD32(&h->quit)) {
        if (host > 0 && kill(host, 0) != 0 && errno == ESRCH) { LOG("game has exited"); break; }

        uint64_t seq = PNB_LOAD64(&h->frame_seq);
        if (seq && seq != shown_seq) {
            int w = (int)PNB_LOAD32(&h->frame_w), hh = (int)PNB_LOAD32(&h->frame_h);
            if (w > 0 && hh > 0 && w <= PNB_MAX_W && hh <= PNB_MAX_H) {
                if (!tex || tw != w || th != hh) {
                    if (tex) SDL_DestroyTexture(tex);
                    tex = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_STREAMING, w, hh);
                    if (tex) SDL_SetTextureScaleMode(tex, SDL_SCALEMODE_LINEAR);
                    tw = w; th = hh;
                }
                if (tex) SDL_UpdateTexture(tex, NULL, pnb_pixels(map, seq), w * 4);
                shown_seq = seq;
                need_draw = 1;
            }
        }
        if (need_draw) {
            // the CRT filter (PNL_BOTTOM_CRT): the factor texture is made again when the window's size changes
            if (crt_mode > 0 && tex && (crt_w != pw || crt_h != ph)) {
                if (crt_f) SDL_DestroyTexture(crt_f); if (crt_t) SDL_DestroyTexture(crt_t);
                crt_f = crt_factor(ren, crt_mode, pw, ph, &crt_gain);
                crt_t = SDL_CreateTexture(ren, SDL_PIXELFORMAT_RGBA32, SDL_TEXTUREACCESS_TARGET, pw, ph);
                crt_w = pw; crt_h = ph;
                if (!crt_f || !crt_t) { LOG("CRT filter: could not be set up (%s): the page is shown without it", SDL_GetError()); crt_mode = 0; }
                else LOG("CRT filter %d on the bottom screen (%dx%d, gain %.2f)", crt_mode, pw, ph, crt_gain);
            }
            if (crt_mode > 0 && tex && crt_f && crt_t) {
                SDL_SetRenderTarget(ren, crt_t);
                SDL_SetRenderDrawColor(ren, 0, 0, 0, 255); SDL_RenderClear(ren);
                crt_page(ren, tex, CRT_LOOKS[crt_mode][3], pw, ph);
                SDL_RenderTexture(ren, crt_f, NULL, NULL);   // MOD: the page times the factor
                SDL_SetRenderTarget(ren, NULL);
                SDL_SetRenderDrawColor(ren, 0, 0, 0, 255); SDL_RenderClear(ren);
                SDL_SetTextureBlendMode(crt_t, SDL_BLENDMODE_NONE); SDL_SetTextureAlphaModFloat(crt_t, 1); SDL_RenderTexture(ren, crt_t, NULL, NULL);
                SDL_SetTextureBlendMode(crt_t, SDL_BLENDMODE_ADD);   // and brighter by the gain: + (gain - 1) times itself
                for (float left = crt_gain - 1; left > 0.004f; left -= 1) { SDL_SetTextureAlphaModFloat(crt_t, fminf(left, 1)); SDL_RenderTexture(ren, crt_t, NULL, NULL); }
            } else {
            SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
            SDL_RenderClear(ren);
            if (tex) SDL_RenderTexture(ren, tex, NULL, NULL);
            }
            SDL_RenderPresent(ren);
            PNB_STORE32(&h->shown_frames, PNB_LOAD32(&h->shown_frames) + 1);
            need_draw = 0;
        }

        SDL_Event e;
        while (SDL_PollEvent(&e)) {
            pnb_touch t = {0};
            int have = 0;
            switch (e.type) {
            case SDL_EVENT_QUIT: g_stop = 1; break;
            case SDL_EVENT_WINDOW_FOCUS_GAINED: LOG("window has the input focus"); break;
            case SDL_EVENT_WINDOW_FOCUS_LOST: LOG("window lost the input focus"); break;
            case SDL_EVENT_WINDOW_EXPOSED: need_draw = 1; break;
            case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
                SDL_GetWindowSizeInPixels(win, &pw, &ph);
                PNB_STORE32(&h->panel_w, (uint32_t)pw);
                PNB_STORE32(&h->panel_h, (uint32_t)ph);
                need_draw = 1;
                break;
            case SDL_EVENT_FINGER_DOWN: case SDL_EVENT_FINGER_MOTION:
            case SDL_EVENT_FINGER_UP: case SDL_EVENT_FINGER_CANCELED:
                if (e.tfinger.windowID && e.tfinger.windowID != SDL_GetWindowID(win)) break;
                t.id = (int32_t)(e.tfinger.fingerID & 0x3fffffff) + 1;
                t.x = e.tfinger.x * (float)pw;
                t.y = e.tfinger.y * (float)ph;
                t.down = (e.type == SDL_EVENT_FINGER_DOWN || e.type == SDL_EVENT_FINGER_MOTION);
                have = 1;
                break;
            case SDL_EVENT_MOUSE_BUTTON_DOWN: case SDL_EVENT_MOUSE_BUTTON_UP:
                if (e.button.which == SDL_TOUCH_MOUSEID || e.button.button != SDL_BUTTON_LEFT) break;
                mouse_down = e.type == SDL_EVENT_MOUSE_BUTTON_DOWN;
                { int ww = 0, wh = 0; SDL_GetWindowSize(win, &ww, &wh); if (ww <= 0 || wh <= 0) break;
                  t.id = 0; t.x = e.button.x * pw / ww; t.y = e.button.y * ph / wh; }
                t.down = mouse_down;
                have = 1;
                break;
            case SDL_EVENT_MOUSE_MOTION:
                if (e.motion.which == SDL_TOUCH_MOUSEID || !mouse_down) break;
                { int ww = 0, wh = 0; SDL_GetWindowSize(win, &ww, &wh); if (ww <= 0 || wh <= 0) break;
                  t.id = 0; t.x = e.motion.x * pw / ww; t.y = e.motion.y * ph / wh; t.down = 1; have = 1; }
                break;
            default: break;
            }
            if (have) {
                static unsigned nt;   // the first touches and every 200th, for the log: where the fingers reach this window
                if (nt < 5 || nt % 200 == 0) LOG("touch %u: %s id %d at %.0f,%.0f (%s, window %dx%d)", nt, t.down ? "down" : "up", (int)t.id, t.x, t.y,
                                                  e.type >= SDL_EVENT_FINGER_DOWN && e.type <= SDL_EVENT_FINGER_CANCELED ? "finger" : "mouse", pw, ph);
                nt++;
                if (t.x < 0) t.x = 0;
                if (t.y < 0) t.y = 0;
                if (pw > 0 && t.x > pw - 1) t.x = (float)(pw - 1);
                if (ph > 0 && t.y > ph - 1) t.y = (float)(ph - 1);
                uint32_t head = h->touch_head;
                h->touch[head % PNB_TOUCH_RING] = t;
                PNB_STORE32(&h->touch_head, head + 1);
            }
        }

        if (armada && (++tick % 150) == 0) claim_bottom(win, 0);
        SDL_Delay(need_draw ? 1 : 8);
    }

    LOG("closing after %u frames", PNB_LOAD32(&h->shown_frames));
    if (tex) SDL_DestroyTexture(tex);
    SDL_DestroyRenderer(ren);
    SDL_DestroyWindow(win);
    SDL_Quit();
    PNB_STORE32(&h->helper_pid, 0);
    if (host > 0 && kill(host, 0) != 0) unlink(map_path);
    munmap(map, PNB_MAP_BYTES);
    return 0;
}
