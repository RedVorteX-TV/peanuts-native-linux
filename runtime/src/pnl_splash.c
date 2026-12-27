/* Peanuts Native for Linux - the launch screen in the game's own window.
 *
 * The launcher leaves a picture (PNL_LAUNCH_PIC: the game's cover on the stars); it is put into the window until the game shows its first frames, with a light moving
 * along its bar, so a game that loads for a while does not look frozen. X11 windows only, over a connection to the X server of its own: nothing of SDL's or the
 * Vulkan driver's is touched, and whatever goes wrong here only means there is no picture.
 *
 * SPDX-License-Identifier: GPL-3.0-or-later
 */
#include <SDL3/SDL.h>
#include <dlfcn.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int pn_ft_read(float *out_ms, int n) __attribute__((weak));   /* the game's newest frame times */
int64_t nxhost_prewarm_progress(void) __attribute__((weak));  /* shaders prepared: total << 32 | done */

/* the bar, in parts of the picture: as launcher/src/ui_more.inc draws it (LP_X0 ...) */
#define BAR_X0 0.36
#define BAR_X1 0.64
#define BAR_Y  0.872
#define BAR_H  0.0075

typedef struct { int x, y, width, height, border, depth; void *visual; char rest[512]; } xattrs;   /* the start of XWindowAttributes */
static struct {
    void *(*OpenDisplay)(const char *); int (*CloseDisplay)(void *); int (*GetWindowAttributes)(void *, unsigned long, xattrs *);
    void *(*CreateGC)(void *, unsigned long, unsigned long, void *); int (*SetForeground)(void *, void *, unsigned long); int (*FillRectangle)(void *, unsigned long, void *, int, int, unsigned, unsigned);
    void *(*CreateImage)(void *, void *, unsigned, int, int, char *, unsigned, unsigned, int, int); int (*PutImage)(void *, unsigned long, void *, void *, int, int, int, int, unsigned, unsigned); int (*Free)(void *); int (*Sync)(void *, int);
    int (*(*SetErrorHandler)(int (*)(void *, void *)))(void *, void *);
} X;
static unsigned long g_win; static void *g_dpy; static uint32_t *g_px; static int g_w, g_h; static uint32_t g_col;
static int (*g_prev)(void *, void *);
static int on_error(void *d, void *e) { return d == g_dpy ? 0 : g_prev ? g_prev(d, e) : 0; }   /* a window gone meanwhile must not end the game */

static uint32_t mixc(uint32_t a, uint32_t b, double t) { uint32_t o = 0; for (int s = 0; s < 24; s += 8) { double x = (a >> s & 255) * (1 - t) + (b >> s & 255) * t; o |= (uint32_t)(x + .5) << s; } return o; }
static void *run(void *arg) {
    (void)arg; void *gc = NULL, *img = NULL; uint32_t *fit = NULL; int w = 0, h = 0, shown = 0; Uint64 t0 = SDL_GetTicks(); float ft[2];
    g_dpy = X.OpenDisplay(NULL); if (!g_dpy) goto out;
    g_prev = X.SetErrorHandler(on_error);
    while (SDL_GetTicks() - t0 < 15 * 60 * 1000) {
        if (pn_ft_read && pn_ft_read(ft, 2) == 2) break;   /* the game draws */
        xattrs a; memset(&a, 0, sizeof a);
        if (!X.GetWindowAttributes(g_dpy, g_win, &a) || a.width < 64 || a.height < 64 || a.width > 8192 || a.height > 8192 || (a.depth != 24 && a.depth != 32)) { SDL_Delay(100); continue; }
        if (a.width != w || a.height != h) {   /* at first, and when the window takes another size */
            w = a.width; h = a.height; uint32_t *n = malloc((size_t)w * h * 4); if (!n) break;
            for (int y = 0; y < h; y++) { const uint32_t *s = g_px + (size_t)((int64_t)y * g_h / h) * g_w; for (int x = 0; x < w; x++) n[(size_t)y * w + x] = s[(int64_t)x * g_w / w]; }
            if (img) X.Free(img); free(fit); fit = n;
            if (!gc) gc = X.CreateGC(g_dpy, g_win, 0, NULL);
            img = X.CreateImage(g_dpy, a.visual, (unsigned)a.depth, 2 /* ZPixmap */, 0, (char *)fit, (unsigned)w, (unsigned)h, 32, w * 4); if (!img || !gc) break;
            X.PutImage(g_dpy, g_win, gc, img, 0, 0, 0, 0, (unsigned)w, (unsigned)h); X.Sync(g_dpy, 0);
            if (!shown) { shown = 1; fprintf(stderr, "[peanuts-run] launch screen: %dx%d, after %d ms\n", w, h, (int)(SDL_GetTicks() - t0)); }
        } else if (SDL_GetTicks() - t0 < 3000 && (SDL_GetTicks() - t0) % 400 < 70) X.PutImage(g_dpy, g_win, gc, img, 0, 0, 0, 0, (unsigned)w, (unsigned)h);   /* the window may still be coming up, and lose what was drawn */
        int x0 = (int)(w * BAR_X0), x1 = (int)(w * BAR_X1), y = (int)(h * BAR_Y), bh = (int)(h * BAR_H + .5); if (bh < 3) bh = 3;
        int64_t p = nxhost_prewarm_progress ? nxhost_prewarm_progress() : 0; int64_t total = p > 0 ? p >> 32 : 0, done = p > 0 ? p & 0xffffffff : 0; const int N = 56;
        double at = (double)((SDL_GetTicks() - t0) % 1700) / 1700 * 1.5 - 0.25;
        for (int i = 0; i < N; i++) {   /* shaders being prepared: how far; else a light passing by */
            double c = (i + .5) / N, k; if (total > 0 && done < total) k = c <= (double)done / total ? 1 : 0; else { k = 1 - (c > at ? c - at : at - c) / 0.2; if (k < 0) k = 0; k = k * k * (3 - 2 * k); }
            int xa = x0 + (x1 - x0) * i / N, xb = x0 + (x1 - x0) * (i + 1) / N; X.SetForeground(g_dpy, gc, 0xff000000ul | mixc(0x3C3C4E, g_col, k)); X.FillRectangle(g_dpy, g_win, gc, xa, y, (unsigned)(xb - xa), (unsigned)bh);
        }
        X.Sync(g_dpy, 0); SDL_Delay(40);
    }
out:
    if (img) X.Free(img);
    free(fit); free(g_px); g_px = NULL;   /* the connection and the error handler stay: a late error still has its handler, and closing would take the picture's GC with it for nothing */
    return NULL;
}
void pnl_splash_start(SDL_Window *win) {
    const char *path = getenv("PNL_LAUNCH_PIC"), *drv = SDL_GetCurrentVideoDriver(); if (!path || !*path || !drv || strcmp(drv, "x11")) return;
    g_win = (unsigned long)SDL_GetNumberProperty(SDL_GetWindowProperties(win), SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0); if (!g_win) return;
    void *l = dlopen("libX11.so.6", RTLD_NOW | RTLD_LOCAL); if (!l) return;
    struct { const char *n; void *to; } f[] = {{"XOpenDisplay", &X.OpenDisplay}, {"XCloseDisplay", &X.CloseDisplay}, {"XGetWindowAttributes", &X.GetWindowAttributes}, {"XCreateGC", &X.CreateGC}, {"XSetForeground", &X.SetForeground}, {"XFillRectangle", &X.FillRectangle},
                                               {"XCreateImage", &X.CreateImage}, {"XPutImage", &X.PutImage}, {"XFree", &X.Free}, {"XSync", &X.Sync}, {"XSetErrorHandler", &X.SetErrorHandler}};
    for (size_t i = 0; i < sizeof f / sizeof *f; i++) { void *s = dlsym(l, f[i].n); if (!s) return; memcpy(f[i].to, &s, sizeof s); }
    FILE *fp = fopen(path, "rb"); if (!fp) return; uint32_t h[4];
    int ok = fread(h, sizeof h, 1, fp) == 1 && h[0] == 0x504C4E50u && h[1] >= 64 && h[2] >= 64 && h[1] <= 8192 && h[2] <= 8192; if (ok) { g_w = (int)h[1]; g_h = (int)h[2]; g_col = h[3]; g_px = malloc((size_t)g_w * g_h * 4); ok = g_px && fread(g_px, 4, (size_t)g_w * g_h, fp) == (size_t)g_w * g_h; }
    fclose(fp); if (!ok) { free(g_px); g_px = NULL; return; }
    pthread_t t; if (pthread_create(&t, NULL, run, NULL) == 0) pthread_detach(t);
}
