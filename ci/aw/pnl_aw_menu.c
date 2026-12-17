// Peanuts Native for Linux: the in-game menu (Start + Select) on Asterwake. ci/build_s2.sh copies this, runtime/src/pnl_menu.c and its headers into
// Asterwake's linux/shim (built into every host), and ci/aw/patch_menu.py has linux/host/front_sdl.c hand its pad events here first.
// The same rules as peanuts-run (runtime/src/pnl_run.c): Start + Select together opens or closes the menu; Start or Select alone reaches the game 120 ms late,
// so the combo's first button never does; while the menu is open the pad drives the menu only. Without a font the menu is off and front_sdl's own
// Select + Start held 2 s quit stays as it was.
// SPDX-License-Identifier: GPL-3.0-or-later
#define _GNU_SOURCE
#include <SDL3/SDL.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include "android/input_android.h"
#include "pnl_menu.h"
#include "pnl_amiibo.h"
int pnl_menu_ok(void);

// What pnl_menu.c asks for that only peanuts-run has: no amiibo stand and no bottom screen switch here (their items stay hidden)
atomic_int pnl_bottom_blank;
int pnl_companion_active(void) { return 0; }
int pnl_amiibo_enabled(void) { return 0; }
int pnl_amiibo_list(const pnl_amiibo **out) { if (out) *out = NULL; return 0; }
int pnl_amiibo_place(int i) { (void)i; return 0; }
void pnl_amiibo_remove(void) {}
int pnl_amiibo_status(int *searching, char *on, size_t cap) { if (searching) *searching = 0; if (on && cap) *on = 0; return 0; }

#define MP 8
#define BIT(b) (1u << (b))
static struct { int used; SDL_JoystickID id; Uint32 held, pend; Uint64 pend_since, menu_since; int stick_dir; int key[32]; } P[MP];
static const Uint32 MENU = BIT(SDL_GAMEPAD_BUTTON_BACK) | BIT(SDL_GAMEPAD_BUTTON_START);
static int g_ok, g_confirm = SDL_GAMEPAD_BUTTON_EAST, g_back = SDL_GAMEPAD_BUTTON_SOUTH;

static int slot(SDL_JoystickID id) {
    for (int i = 0; i < MP; i++) if (P[i].used && P[i].id == id) return i;
    for (int i = 0; i < MP; i++) if (!P[i].used) { memset(&P[i], 0, sizeof P[i]); P[i].used = 1; P[i].id = id; for (int b = 0; b < 32; b++) P[i].key[b] = -1; return i; }
    return -1;
}
void pnl_aw_pad_gone(SDL_JoystickID id) { for (int i = 0; i < MP; i++) if (P[i].used && P[i].id == id) P[i].used = 0; }

void pnl_aw_init(int w, int h) {
    const char *t = getenv("PNL_TITLE");
    pnl_menu_init(w, h, t && *t ? t : "Asterwake");
    g_ok = pnl_menu_ok();   // the font loaded: the menu works (build_s2.sh adds pnl_menu_ok to its copy of pnl_menu.c)
    const char *l = getenv("PNL_LAYOUT");
    if (l && !strcmp(l, "xbox")) { g_confirm = SDL_GAMEPAD_BUTTON_SOUTH; g_back = SDL_GAMEPAD_BUTTON_EAST; }
    fprintf(stderr, "[front] in-game menu (Start + Select): %s\n", g_ok ? "on" : "off (no font)");
}
int pnl_aw_menu_on(void) { return g_ok; }
void pnl_aw_resize(int w, int h) { pnl_menu_resize(w, h); }

static void release_all(void) {   // the game lets go of everything held when the menu opens
    static const int axes[] = {AA_X, AA_Y, AA_Z, AA_RZ, AA_LTRIGGER, AA_RTRIGGER};
    for (int i = 0; i < MP; i++) if (P[i].used) {
        for (int b = 0; b < 32; b++) if (P[i].key[b] >= 0) { nxhost_input_key((int)P[i].id, P[i].key[b], false); P[i].key[b] = -1; }
        float z[6] = {0}; nxhost_input_axes((int)P[i].id, (int *)axes, z, 6);
        P[i].pend = 0; P[i].stick_dir = 0;
    }
}
static void key(int s, int b, int k, bool down) {
    if (k < 0) return;
    nxhost_input_key((int)P[s].id, k, down);
    if (b >= 0 && b < 32) P[s].key[b] = down ? k : -1;
}
static void menu_quit(void) { fprintf(stderr, "[front] quit from the in-game menu: the host is asked to end (SIGTERM)\n"); kill(getpid(), SIGTERM); }
static int menu_button(int b) {
    if (b == SDL_GAMEPAD_BUTTON_DPAD_UP) return PNL_IN_UP;
    if (b == SDL_GAMEPAD_BUTTON_DPAD_DOWN) return PNL_IN_DOWN;
    if (b == SDL_GAMEPAD_BUTTON_DPAD_LEFT) return PNL_IN_LEFT;
    if (b == SDL_GAMEPAD_BUTTON_DPAD_RIGHT) return PNL_IN_RIGHT;
    if (b == g_confirm) return PNL_IN_OK;
    if (b == g_back) return PNL_IN_BACK;
    return -1;
}

// A pad button; k: the game's key for it (-1 none). Every press goes through here (front_sdl.c), which sends it on to the game when it is the game's
void pnl_aw_button(SDL_JoystickID id, int b, bool down, int k) {
    int s = slot(id);
    if (!g_ok || s < 0 || b < 0 || b >= 32) { if (k >= 0 && !pnl_menu_is_open()) nxhost_input_key((int)id, k, down); return; }
    Uint32 bit = BIT(b), was = P[s].held;
    if (down) P[s].held |= bit; else P[s].held &= ~bit;
    int swallow = P[s].menu_since && (bit & MENU) && !down;   // the combo's buttons let go after it opened or closed the menu
    if (!(P[s].held & MENU)) P[s].menu_since = 0;
    if ((P[s].held & MENU) == MENU) {
        if ((was & MENU) != MENU) {
            P[s].pend &= ~MENU;   // the first of the two, held back, never reaches the game
            if (!pnl_menu_is_open()) { pnl_menu_open(); if (pnl_menu_is_open()) release_all(); } else pnl_menu_close();
            P[s].menu_since = SDL_GetTicks();
        }
        return;
    }
    if (pnl_menu_is_open()) {
        if (bit & MENU) return;
        if (down) { int m = menu_button(b); if (m >= 0 && pnl_menu_input(m) == PNL_MENU_QUIT) menu_quit(); }
        return;
    }
    if (swallow) return;
    if (bit & MENU) {   // Start or Select alone: held back a moment, then the game's
        if (down) { P[s].pend |= bit; P[s].pend_since = SDL_GetTicks(); return; }
        if (P[s].pend & bit) { P[s].pend &= ~bit; if (k >= 0) { nxhost_input_key((int)id, k, true); nxhost_input_key((int)id, k, false); } return; }   // a quick tap
    }
    key(s, b, k, down);
}

// A stick: 1 = the menu's (the left stick moves through it), 0 = the game's
int pnl_aw_axis(SDL_JoystickID id, int a, int v) {
    if (!pnl_menu_is_open()) return 0;
    int s = slot(id); if (s < 0 || (a != SDL_GAMEPAD_AXIS_LEFTX && a != SDL_GAMEPAD_AXIS_LEFTY)) return 1;
    int d = v > 16000 ? 1 : v < -16000 ? -1 : 0, code = a == SDL_GAMEPAD_AXIS_LEFTY ? (d > 0 ? 2 : 1) : (d > 0 ? 4 : 3);
    int sh = a == SDL_GAMEPAD_AXIS_LEFTY ? 0 : 8, was = P[s].stick_dir >> sh & 15;
    if (d && was != code) { P[s].stick_dir = (P[s].stick_dir & ~(15 << sh)) | code << sh;
        pnl_menu_input(code == 1 ? PNL_IN_UP : code == 2 ? PNL_IN_DOWN : code == 3 ? PNL_IN_LEFT : PNL_IN_RIGHT); }
    if (!d && v > -8000 && v < 8000) P[s].stick_dir &= ~(15 << sh);
    return 1;
}

// Keys while the menu is open (F1 opens or closes it): 1 = the menu's
int pnl_aw_key(int sym, bool down) {
    if (!g_ok) return 0;
    if (sym == SDLK_F1) { if (down) pnl_menu_toggle(); return 1; }
    if (!pnl_menu_is_open()) return 0;
    if (!down) return 1;
    int m = sym == SDLK_UP ? PNL_IN_UP : sym == SDLK_DOWN ? PNL_IN_DOWN : sym == SDLK_LEFT ? PNL_IN_LEFT : sym == SDLK_RIGHT ? PNL_IN_RIGHT
          : sym == SDLK_RETURN || sym == SDLK_Z ? PNL_IN_OK : sym == SDLK_ESCAPE || sym == SDLK_X ? PNL_IN_BACK : -1;
    if (m >= 0 && pnl_menu_input(m) == PNL_MENU_QUIT) menu_quit();
    return 1;
}

// Every pass of front_sdl's event loop: Start / Select held back past 120 ms go to the game; the menu's frame rate counter and toasts
void pnl_aw_tick(void) {
    Uint64 now = SDL_GetTicks();
    for (int i = 0; i < MP; i++) if (P[i].used && P[i].pend && now - P[i].pend_since >= 120) {
        for (int b = 0; b < 32; b++) if (P[i].pend >> b & 1) {
            static const int keys[2][2] = {{SDL_GAMEPAD_BUTTON_START, AK_BUTTON_START}, {SDL_GAMEPAD_BUTTON_BACK, AK_BUTTON_SELECT}};
            for (int j = 0; j < 2; j++) if (keys[j][0] == b) key(i, b, keys[j][1], true);
        }
        P[i].pend = 0;
    }
    if (g_ok) pnl_menu_tick(now);
}
