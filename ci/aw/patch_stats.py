#!/usr/bin/env python3
# Peanuts Native for Linux: the bottom screen's stats page on Asterwake's Linux hosts for a game with no companion package, as on Peanuts. Puts runtime/src/pnl_stats.c
# into Asterwake's linux/shim (every .c there is built into each host) and ci/aw/pnl_aw_stats.c into linux/host beside companion_panel.c, has dm/gfx/nvn/hle_nvn.c's nvnQueuePresentTexture note each frame's
# time, and has linux/host/companion_panel.c's companion_panel_start start the stats page when the game has no package (NX_COMPANION unset, PNL_BOTTOM_STATS=1).
# Run after ci/aw/patch_menu.py (its pnl_stb_truetype.h in linux/shim).
#   patch_stats.py <asterwake checkout> <peanuts-native-linux checkout>
# SPDX-License-Identifier: GPL-3.0-or-later
import os, sys

C, R = sys.argv[1], sys.argv[2]
shim = os.path.join(C, 'linux/shim')

def rd(p): return open(p, encoding='utf-8').read()
def wr(p, s): open(p, 'w', encoding='utf-8').write(s)
def sub(s, old, new, what):
    if s.count(old) != 1: sys.exit('patch_stats: %s: the text to replace is not there once (%d)' % (what, s.count(old)))
    return s.replace(old, new)

if not os.path.isfile(os.path.join(shim, 'pnl_stb_truetype.h')): sys.exit('patch_stats: run ci/aw/patch_menu.py first (linux/shim/pnl_stb_truetype.h)')
m = rd(os.path.join(R, 'runtime/src/pnl_stats.c'))
m = sub(m, '#include "../third_party/stb_truetype.h"', '#include "pnl_stb_truetype.h"', 'pnl_stats.c stb')
if '#include "pnl_menu.h"' not in m or not os.path.isfile(os.path.join(shim, 'pnl_menu.h')): sys.exit('patch_stats: pnl_menu.h is not in linux/shim')
# the hosts are in usr/lib/cherry, the fonts in usr/share/peanuts-native/fonts
m = sub(m, '"%s/../share/peanuts-native/fonts"', '"%s/../../share/peanuts-native/fonts"', 'pnl_stats.c fonts')
wr(os.path.join(shim, 'pnl_stats.c'), m)
# pnl_aw_stats.c beside companion_panel.c, built with it (the dslease headers are given to those files alone)
wr(os.path.join(C, 'linux/host/pnl_aw_stats.c'), rd(os.path.join(R, 'ci/aw/pnl_aw_stats.c')))
p = os.path.join(C, 'linux/host/CMakeLists.txt'); s = rd(p)
if 'pnl_aw_stats.c' not in s:
    s = sub(s, 'set(LEASE_C ${CMAKE_CURRENT_SOURCE_DIR}/companion_panel.c ', 'set(LEASE_C ${CMAKE_CURRENT_SOURCE_DIR}/pnl_aw_stats.c ${CMAKE_CURRENT_SOURCE_DIR}/companion_panel.c ', 'CMakeLists.txt LEASE_C')
    wr(p, s)

p = os.path.join(C, 'dm/gfx/nvn/hle_nvn.c'); s = rd(p)
if 'pnl_aw_ft_note' not in s:
    s = sub(s, 'NVN(nvnQueuePresentTexture, void, NVNqueue *q, NVNwindow *w, int idx) {\n    (void)q; win_t *o = (win_t *)w; o->presents++;\n',
            'void pnl_aw_ft_note(void);   // PNL: linux/host/pnl_aw_stats.c (the bottom screen\'s stats page: ci/aw/patch_stats.py)\n'
            'NVN(nvnQueuePresentTexture, void, NVNqueue *q, NVNwindow *w, int idx) {\n    (void)q; win_t *o = (win_t *)w; o->presents++; pnl_aw_ft_note();\n',
            'hle_nvn.c present')
    wr(p, s)

p = os.path.join(C, 'linux/host/companion_panel.c'); s = rd(p)
if 'pnl_aw_stats_start' not in s:
    s = sub(s, 'void companion_panel_start(void) {\n    const char *package = getenv("NX_COMPANION"), *want = getenv("NX_COMPANION_PANEL");\n'
               '    if (!package || !*package || (want && !strcmp(want, "0"))) return;\n',
            'void companion_panel_start(void) {\n    const char *package = getenv("NX_COMPANION"), *want = getenv("NX_COMPANION_PANEL");\n'
            '    if ((!package || !*package) && !(want && !strcmp(want, "0"))) { pnl_aw_stats_start(); return; }   // PNL: no package: the stats page (PNL_BOTTOM_STATS=1)\n'
            '    if (!package || !*package || (want && !strcmp(want, "0"))) return;\n',
            'companion_panel.c start')
    # a package that is missing or that the runtime refuses: the stats page in its place, as on Peanuts (it starts only with PNL_BOTTOM_STATS=1)
    s = sub(s, 'no dualscreen/manifest.json there, no companion\\n", package); return; }', 'no dualscreen/manifest.json there, no companion\\n", package); pnl_aw_stats_start(); return; }', 'companion_panel.c manifest')
    s = sub(s, 'static void *panel_thread(void *package) {\n', 'void pnl_aw_stats_start(void);   // PNL: linux/host/pnl_aw_stats.c (ci/aw/patch_stats.py)\nstatic void *panel_thread(void *package) {\n', 'companion_panel.c thread')
    s = sub(s, 'if (companion_panel_run(package, 0) < 0) return NULL;', 'if (companion_panel_run(package, 0) < 0) { pnl_aw_stats_start(); return NULL; }', 'companion_panel.c refused')
    wr(p, s)
print('the stats page for games without a companion: pnl_stats.c in linux/shim, pnl_aw_stats.c in linux/host, frame times from nvnQueuePresentTexture')
