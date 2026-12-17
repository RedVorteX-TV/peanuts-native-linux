#!/usr/bin/env python3
# Peanuts Native for Linux: the in-game menu (Start + Select) on Asterwake's Linux hosts. Puts runtime/src/pnl_menu.c and ci/aw/pnl_aw_menu.c into Asterwake's
# linux/shim (every .c there is built into each host) and has linux/host/front_sdl.c hand its pad and key events to pnl_aw_menu.c first.
#   patch_menu.py <asterwake checkout> <peanuts-native-linux checkout>
# SPDX-License-Identifier: GPL-3.0-or-later
import os, sys

C, R = sys.argv[1], sys.argv[2]
shim, src = os.path.join(C, 'linux/shim'), os.path.join(R, 'runtime/src')

def rd(p): return open(p, encoding='utf-8').read()
def wr(p, s): open(p, 'w', encoding='utf-8').write(s)
def sub(s, old, new, what):
    if s.count(old) != 1: sys.exit('patch_menu: %s: the text to replace is not there once (%d)' % (what, s.count(old)))
    return s.replace(old, new)

m = rd(os.path.join(src, 'pnl_menu.c'))
m = sub(m, '#include "../third_party/stb_truetype.h"', '#include "pnl_stb_truetype.h"', 'pnl_menu.c stb')
# the hosts are in usr/lib/cherry, the fonts in usr/share/peanuts-native/fonts
m = sub(m, '"%s/../share/peanuts-native/fonts"', '"%s/../../share/peanuts-native/fonts"', 'pnl_menu.c fonts')
# No live Console mode on Asterwake: FINAL FANTASY RESONANCE switched to docked from the menu flickered its map and UI and fell to 4-13 fps (log 90ae36ae,
# 2026-12-17). The mode chosen in Game settings before the game starts (DM_OPMODE) stays as it was
m = sub(m, '    if (it == IT_MODE) return dm_opmode && dm_set_opmode;\n', '    if (it == IT_MODE) return 0;   // (Asterwake: no live switch)\n', 'pnl_menu.c console mode')
m += '\nint pnl_menu_ok(void) { return M.ok; }\n'
wr(os.path.join(shim, 'pnl_menu.c'), m)
for f, to in (('pnl_menu.h', 'pnl_menu.h'), ('pnl_amiibo.h', 'pnl_amiibo.h'), ('../third_party/stb_truetype.h', 'pnl_stb_truetype.h')):
    wr(os.path.join(shim, to), rd(os.path.join(src, f)))
wr(os.path.join(shim, 'pnl_aw_menu.c'), rd(os.path.join(R, 'ci/aw/pnl_aw_menu.c')))

p = os.path.join(C, 'linux/host/front_sdl.c'); s = rd(p)
if 'pnl_aw_button' in s: print('front_sdl.c: the in-game menu already in'); sys.exit(0)
s = sub(s, '#include "android/input_android.h"\n',
        '#include "android/input_android.h"\n'
        '// Peanuts Native for Linux: the in-game menu (linux/shim/pnl_aw_menu.c)\n'
        'void pnl_aw_init(int w, int h); void pnl_aw_resize(int w, int h); int pnl_aw_menu_on(void); void pnl_aw_pad_gone(SDL_JoystickID id);\n'
        'void pnl_aw_button(SDL_JoystickID id, int b, bool down, int k); int pnl_aw_axis(SDL_JoystickID id, int a, int v); int pnl_aw_key(int sym, bool down); void pnl_aw_tick(void);\n',
        'front_sdl.c include')
s = sub(s, '    nxhost_input_device_removed((int)id); SDL_CloseGamepad(g_pad[i].pad); g_pad[i].pad = NULL;\n',
        '    nxhost_input_device_removed((int)id); SDL_CloseGamepad(g_pad[i].pad); g_pad[i].pad = NULL; pnl_aw_pad_gone(id);\n', 'front_sdl.c pad_remove')
s = sub(s, 'static void pad_axis(SDL_JoystickID id, int axis, int v) {\n',
        'static void pad_axis(SDL_JoystickID id, int axis, int v) {\n    if (pnl_aw_axis(id, axis, v)) return;   // the menu is open: the left stick moves through it\n',
        'front_sdl.c pad_axis')
s = sub(s, '    if (w > 0 && h > 0) { g_anw.width = w; g_anw.height = h; nxhost_touch_layout((float)w, (float)h, 0, 0, 1, 1); }\n',
        '    if (w > 0 && h > 0) { g_anw.width = w; g_anw.height = h; nxhost_touch_layout((float)w, (float)h, 0, 0, 1, 1); pnl_aw_resize(w, h); }\n',
        'front_sdl.c size_update')
s = sub(s, '    nxhost_rumble_callback(rumble, NULL);\n',
        '    nxhost_rumble_callback(rumble, NULL);\n    pnl_aw_init(g_anw.width, g_anw.height);\n', 'front_sdl.c init')
s = sub(s, '        int got = SDL_WaitEventTimeout(&e, 250);   // (a timeout so a held quit combo is seen without a new event)\n',
        '        int got = SDL_WaitEventTimeout(&e, pnl_aw_menu_on() ? 50 : 250);   // (a timeout so a held quit combo, or the menu\'s held-back Start / Select and frame rate counter, are seen without a new event)\n', 'front_sdl.c wait')
s = sub(s, '        if (!got) continue;\n', '        pnl_aw_tick();\n        if (!got) continue;\n', 'front_sdl.c tick')
s = sub(s, '        case SDL_EVENT_KEY_DOWN: if (e.key.key == SDLK_ESCAPE && (e.key.mod & SDL_KMOD_SHIFT)) quit("Shift+Esc"); break;\n',
        '        case SDL_EVENT_KEY_DOWN: case SDL_EVENT_KEY_UP:\n'
        '            if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_ESCAPE && (e.key.mod & SDL_KMOD_SHIFT)) { quit("Shift+Esc"); break; }\n'
        '            if (!e.key.repeat) pnl_aw_key((int)e.key.key, e.type == SDL_EVENT_KEY_DOWN); break;\n', 'front_sdl.c keys')
s = sub(s, '{ int k = pad_key(e.gbutton.button); if (k >= 0) nxhost_input_key((int)e.gbutton.which, k, e.gbutton.down);\n',
        '{ int k = pad_key(e.gbutton.button); pnl_aw_button(e.gbutton.which, e.gbutton.button, e.gbutton.down, k);   // the game\'s, or the menu\'s\n', 'front_sdl.c button')
s = sub(s, '                                                                         quit_combo(e.gbutton.button, e.gbutton.down); break; }\n',
        '                                                                         if (!pnl_aw_menu_on()) quit_combo(e.gbutton.button, e.gbutton.down); break; }   // the menu has Quit\n',
        'front_sdl.c quit combo')
wr(p, s)
print('front_sdl.c: the in-game menu (Start + Select) in')
