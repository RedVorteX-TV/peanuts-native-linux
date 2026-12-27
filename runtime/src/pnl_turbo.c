// Buttons that press by themselves (Change buttons › Press by itself): PNL_TURBO="BUTTON_A=12,BUTTON_R1=stay" - 12 presses a second while held, or down until it is
// pressed again. The names are the physical buttons' of dm/host/android/input_map.c, so a button map (DM_PAD_MAP) still says what each one is in the game
// SPDX-License-Identifier: GPL-3.0-or-later
#include "pnl_turbo.h"
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

int nxhost_input_key(int dev, int keycode, _Bool down);

static const struct { const char *name; int key; } BTN[] = {{"BUTTON_A", 96}, {"BUTTON_B", 97}, {"BUTTON_X", 99}, {"BUTTON_Y", 100}, {"BUTTON_L1", 102}, {"BUTTON_R1", 103}, {"BUTTON_L2", 104}, {"BUTTON_R2", 105}, {"BUTTON_THUMBL", 106}, {"BUTTON_THUMBR", 107}};
#define NB (int)(sizeof BTN / sizeof *BTN)
#define NP 8
static int g_rate[NB], g_any = -1;   // presses a second, -1: stays down
static struct { int held, down; uint64_t next; } T[NP][NB]; static int g_dev[NP], g_ndev;

void pnl_turbo_parse(const char *s) {
    memset(g_rate, 0, sizeof g_rate); g_any = 0;
    while (s && *s) {
        size_t n = strcspn(s, ","); const char *eq = memchr(s, '=', n);
        if (eq) for (int i = 0; i < NB; i++) if (strlen(BTN[i].name) == (size_t)(eq - s) && !strncmp(BTN[i].name, s, (size_t)(eq - s))) {
            int r = !strncmp(eq + 1, "stay", 4) ? -1 : atoi(eq + 1); g_rate[i] = r > 15 ? 15 : r < -1 ? 0 : r; if (g_rate[i]) g_any = 1; }
        s += n; if (*s) s++;
    }
}
static int slot(int dev) { for (int i = 0; i < g_ndev; i++) if (g_dev[i] == dev) return i; if (g_ndev == NP) return -1; g_dev[g_ndev] = dev; return g_ndev++; }
static int button(int key) { for (int i = 0; i < NB; i++) if (BTN[i].key == key) return i; return -1; }
int pnl_turbo_has(int key) { if (g_any < 0) pnl_turbo_parse(getenv("PNL_TURBO")); int b = g_any ? button(key) : -1; return b >= 0 && g_rate[b] != 0; }
void pnl_turbo_key(int dev, int key, int down, uint64_t now) {
    int p = pnl_turbo_has(key) ? slot(dev) : -1, b = button(key);
    if (p < 0) { nxhost_input_key(dev, key, down); return; }
    if (g_rate[b] < 0) { if (down) { T[p][b].down = !T[p][b].down; nxhost_input_key(dev, key, T[p][b].down); } return; }
    if (T[p][b].held == !!down) return;
    T[p][b].held = !!down; T[p][b].down = !!down; T[p][b].next = now + 500 / (unsigned)g_rate[b]; nxhost_input_key(dev, key, down);
}
int pnl_turbo_tick(uint64_t now) {   // 1 while one is pressing: the caller then comes back within 8 ms
    int busy = 0; if (g_any <= 0) return 0;
    for (int p = 0; p < g_ndev; p++) for (int b = 0; b < NB; b++) if (T[p][b].held && g_rate[b] > 0) {
        busy = 1; if (now < T[p][b].next) continue;
        T[p][b].down = !T[p][b].down; T[p][b].next += 500 / (unsigned)g_rate[b]; if (T[p][b].next < now) T[p][b].next = now + 500 / (unsigned)g_rate[b];
        nxhost_input_key(g_dev[p], BTN[b].key, T[p][b].down);
    }
    return busy;
}
void pnl_turbo_release(void) {   // the in-game menu opened: nothing stays down behind it
    for (int p = 0; p < g_ndev; p++) for (int b = 0; b < NB; b++) { if (T[p][b].down) nxhost_input_key(g_dev[p], BTN[b].key, 0); T[p][b].down = T[p][b].held = 0; }
}
void pnl_turbo_gone(int dev) { for (int p = 0; p < g_ndev; p++) if (g_dev[p] == dev) { memmove(T + p, T + p + 1, sizeof *T * (size_t)(g_ndev - p - 1)); memmove(g_dev + p, g_dev + p + 1, sizeof *g_dev * (size_t)(g_ndev - p - 1)); g_ndev--; memset(T + g_ndev, 0, sizeof *T); return; } }
