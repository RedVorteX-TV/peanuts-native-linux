// From Alpine 2.0.744 (github.com/AlpineBuilds/alpine-releases, dm/host/game_area.h), MIT, Copyright (c) 2026 seedds, Swap2-Native contributors
// What a game says of its levels in its own log (nn::diag's text, hle_sdk16.c), for a companion screen that follows the game (Star Fox, StarFoxCompanionView.java). No memory of
// the game is read. Star Fox's package system logs "game-0-package: Loading <path>.level.package_list (<handle>)" for each level and "Unloading <path>.level.package (<handle>)"
// when it goes ("Async hint using" lines only read ahead and do not count). Kept, each with a number that goes up:
//   level <path>   a stage (environments/<stage>/map_<stage>), the tutorial (levels/tutorial/map_tutorial) or the menus (environments/frontend/frontend)
//   left           the level above went without another in its place yet
//   result <name>  the results screen of a mission (ui/mission_results/mission_results_location_<name>)
//   next <name>    the way from one mission to the next (cinematics/…/<from>_debrief_to_<to>_cin; also at a start from a save)
// Free of the host, for its unit test (dm/host/tests/t_game_area.c)
#ifndef GAME_AREA_H
#define GAME_AREA_H
#include <stdio.h>
#include <string.h>
enum { GA_KEEP = 8, GA_TEXT = 112 };
typedef struct { unsigned seq; char at[96]; char ev[GA_KEEP][GA_TEXT]; } game_area;   // at: the level now, "" none; ev[seq % GA_KEEP]: event seq
static inline const char *ga_find(const char *s, size_t n, const char *w) {
    size_t m = strlen(w);
    for (size_t i = 0; m <= n && i <= n - m; i++) if (s[i] == w[0] && !memcmp(s + i, w, m)) return s + i;
    return NULL;
}
static inline int ga_put(game_area *a, const char *kind, const char *s, size_t n) {
    a->seq++; snprintf(a->ev[a->seq % GA_KEEP], GA_TEXT, "%s%s%.*s", kind, n ? " " : "", (int)n, s); return 1;
}
// A log text; 1 when it was an event (the text of it: a->ev[a->seq % GA_KEEP])
static inline int game_area_line(game_area *a, const char *s, size_t n) {
    const char *e = s + n, *p = ga_find(s, n, "package: "); if (!p) return 0;
    p += 9; int off = 0;
    if ((size_t)(e - p) > 10 && !memcmp(p, "Unloading ", 10)) off = 1; else if ((size_t)(e - p) <= 8 || memcmp(p, "Loading ", 8)) return 0;
    const char *d = ga_find(p, (size_t)(e - p), "/data/"); if (!d) return 0;
    d += 6; while (d < e && *d != '/') d++;
    if (d == e) return 0;
    d++;
    const char *x = ga_find(d, (size_t)(e - d), ".level"); if (!x) return 0;
    size_t m = (size_t)(x - d); const char *b = x; while (b > d && b[-1] != '/') b--;
    size_t bn = (size_t)(x - b); const char res[] = "mission_results_location_"; const size_t rn = sizeof res - 1;
    if (!off && bn > rn && !memcmp(b, res, rn)) return ga_put(a, "result", b + rn, bn - rn);
    if (!off && bn > 4 && !memcmp(x - 4, "_cin", 4) && ga_find(b, bn, "_debrief_to_")) return ga_put(a, "next", b, bn - 4);
    int map = bn > 4 && !memcmp(b, "map_", 4), menu = bn == 8 && !memcmp(b, "frontend", 8);
    if ((!map && !menu) || m >= sizeof a->at) return 0;
    if (off) { if (strlen(a->at) != m || memcmp(a->at, d, m)) return 0; a->at[0] = 0; return ga_put(a, "left", "", 0); }
    memcpy(a->at, d, m); a->at[m] = 0; return ga_put(a, "level", d, m);   // (the same level again: a restart, an event too)
}
// The events kept, oldest first, a line each: "<seq> <event>\n"
static inline void game_area_text(const game_area *a, char *buf, size_t n) {
    size_t o = 0; if (!n) return; buf[0] = 0;
    for (unsigned q = a->seq > GA_KEEP ? a->seq - GA_KEEP + 1 : 1; a->seq && q <= a->seq; q++) {
        int k = snprintf(buf + o, n - o, "%u %s\n", q, a->ev[q % GA_KEEP]);
        if (k < 0 || (size_t)k >= n - o) { buf[o] = 0; return; }
        o += (size_t)k;
    }
}
#endif
