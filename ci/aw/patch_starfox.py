"""ci/build_s2.sh: Star Fox's companion for the bottom screen (ci/aw/pnl_starfox.c) into Asterwake: the page in linux/shim, and what it follows the game by, the game's own log
lines about its levels (ci/aw/game_area.h, Alpine's, MIT), kept in dm/host/hle_sdk16.c's nn::diag output. Run after ci/aw/patch_stats.py (its pnl_aw_stats.c shows the page).
  patch_starfox.py <engine root> <peanuts-native-linux checkout>"""
import shutil, sys
C, R = sys.argv[1], sys.argv[2]
shutil.copy(f'{R}/ci/aw/game_area.h', f'{C}/dm/host/game_area.h')
for f in ('pnl_starfox.c', 'pnl_starfox_goals.h'): shutil.copy(f'{R}/ci/aw/{f}', f'{C}/linux/shim/{f}')
p = f'{C}/dm/host/hle_sdk16.c'; s = open(p, encoding='utf-8').read()
if 'nxhost_game_area' in s: print('hle_sdk16.c: the level log already in'); sys.exit(0)
a = 'HLE_FORCE("_ZN2nn4diag6detail7PutImplERKNS0_11LogMetaDataEPKcm",'
b = 'if (n) LOGQ(hle, "[game] %.*s", (int)n, s);\n}\n'
if s.count(a) != 1 or s.count(b) != 1: print('[RED] hle_sdk16.c: the game log is not where the patch knows it: Star Fox\'s companion does not follow the game'); sys.exit(0)
s = s.replace(b, b[:-2] + """    if (n) {   // PNL: levels, results and ways on, for a companion page (ci/aw/patch_starfox.py)
        pthread_mutex_lock(&g_area_mu); int ch = game_area_line(&g_area, s, n); char p[GA_TEXT]; if (ch) memcpy(p, g_area.ev[g_area.seq % GA_KEEP], sizeof p); pthread_mutex_unlock(&g_area_mu);
        if (ch) LOG("companion: %s", p);
    }
}
""")
s = s.replace(a, """#include "game_area.h"
static game_area g_area; static pthread_mutex_t g_area_mu = PTHREAD_MUTEX_INITIALIZER;
__attribute__((visibility("default"))) void nxhost_game_area(char *buf, size_t n) {   // what the game last said of its levels, a line each
    if (!buf || !n) return;
    pthread_mutex_lock(&g_area_mu); game_area_text(&g_area, buf, n); pthread_mutex_unlock(&g_area_mu);
}
""" + a)
open(p, 'w', encoding='utf-8').write(s)
print('Star Fox\'s companion: the page in linux/shim, the level log in hle_sdk16.c')
