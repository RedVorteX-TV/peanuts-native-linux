// Peanuts Native for Linux: which thread gets the fastest core, on Asterwake's Linux hosts (included by dm/gfx/vk_android/vka_worker.c, ci/aw/patch_alpine.py).
//
// The Thor has one core faster than the rest (the X3). Alpine keeps the thread that records the game's drawing there, which is right for most games. In Splatoon Raiders it is
// not: the game's own busiest thread works 80 % of the time against the recording's 27 %, and the frames wait for it. So a small thread looks at every thread's CPU time each
// two seconds and gives the core to the busiest: the recording thread at first, another only when it needs clearly more (1.6 times, as the holder's work takes about 1.4 times
// less on that core) at two looks running. A thread that never sleeps (over 98.5 %) is spinning, not working, and does not count.
//   DM_VK_AFF_TOP=1   the default; 2: the recording thread always, as Alpine; 0: off
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <dirent.h>
#include <pthread.h>
#include <sched.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

enum { PTC_MAX = 512 };
typedef struct { int tid; uint64_t ns; } ptc_ent;
typedef struct { ptc_ent e[PTC_MAX]; int n, holder, next, looks; } ptc_state;   // the last look's times; who holds the core; who asked for it at the last look, how often running

// One look: cur (n threads with their CPU time in ns), dt since the last. Returns the thread that should hold the core (0: the one that has it)
static int ptc_pick(ptc_state *s, const ptc_ent *cur, int n, uint64_t dt, int home) {
    int best = 0, alive = 0; uint64_t bd = 0, hd = 0;
    if (n > PTC_MAX) n = PTC_MAX;
    for (int i = 0; i < n; i++) {
        uint64_t was = 0; int known = 0;
        for (int k = 0; k < s->n; k++) { int j = (i + k) % s->n; if (s->e[j].tid == cur[i].tid) { was = s->e[j].ns; known = 1; break; } }
        uint64_t d = known && cur[i].ns > was ? cur[i].ns - was : 0;
        if (cur[i].tid == s->holder) { alive = 1; hd = d; }
        if (d > bd && d < dt / 1000 * 985) { bd = d; best = cur[i].tid; }
    }
    memcpy(s->e, cur, (size_t)n * sizeof *cur); s->n = n;
    if (!alive) { s->looks = 0; s->next = 0; return home; }
    if (best && best != s->holder && bd * 100 >= dt * 35 && bd * 10 > hd * 16) {
        s->looks = s->next == best ? s->looks + 1 : 1; s->next = best;
        if (s->looks >= 2) { s->looks = 0; s->next = 0; return best; }
    } else { s->looks = 0; s->next = 0; }
    return 0;
}

static struct { _Atomic int mode, up; int home; cpu_set_t top, all; char name[2][20]; } g_ptc;
static uint64_t ptc_cpu_ns(int tid) {   // the thread's time on a core (schedstat's first number)
    char p[64]; snprintf(p, sizeof p, "/proc/self/task/%d/schedstat", tid); FILE *f = fopen(p, "re"); if (!f) return 0;
    unsigned long long v = 0; if (fscanf(f, "%llu", &v) != 1) v = 0;
    fclose(f); return v;
}
static const char *ptc_name(int tid, char *b, size_t n) {
    char p[64]; snprintf(p, sizeof p, "/proc/self/task/%d/comm", tid); FILE *f = fopen(p, "re"); b[0] = 0;
    if (f) { if (!fgets(b, (int)n, f)) b[0] = 0; fclose(f); b[strcspn(b, "\n")] = 0; }
    return b;
}
static void *ptc_main(void *arg) {
    (void)arg; pthread_setname_np(pthread_self(), "pnl-topcore");
    static ptc_state s; static ptc_ent cur[PTC_MAX]; int me = (int)syscall(SYS_gettid), moves = 0, refused = 0; struct timespec t; char nm[24];
    clock_gettime(CLOCK_MONOTONIC, &t); uint64_t last = (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec;
    sched_setaffinity(0, sizeof g_ptc.all, &g_ptc.all);
    for (;;) {
        int mode = atomic_load(&g_ptc.mode), n = 0; DIR *d = opendir("/proc/self/task"); struct dirent *e;
        while (d && (e = readdir(d))) {
            int tid = atoi(e->d_name); if (tid <= 0 || tid == me) continue;
            if (n < PTC_MAX) { cur[n].tid = tid; cur[n++].ns = mode == 1 ? ptc_cpu_ns(tid) : 0; }
            // a thread the holder started takes its one core over: back on every core
            cpu_set_t is; if (tid != s.holder && !sched_getaffinity(tid, sizeof is, &is) && CPU_EQUAL(&is, &g_ptc.top)) sched_setaffinity(tid, sizeof g_ptc.all, &g_ptc.all);
        }
        if (d) closedir(d);
        clock_gettime(CLOCK_MONOTONIC, &t); uint64_t now = (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec, dt = now - last; last = now;
        int want = ptc_pick(&s, cur, n, dt, g_ptc.home); if (mode != 1) want = g_ptc.home;
        if (mode == 0) { if (s.holder) sched_setaffinity(s.holder, sizeof g_ptc.all, &g_ptc.all); s.holder = 0; }
        else {
            if (want && want != s.holder) {
                if (s.holder) sched_setaffinity(s.holder, sizeof g_ptc.all, &g_ptc.all);
                s.holder = want; if (moves++ < 12) VLOG("the fastest core goes to thread %d '%s' (DM_VK_AFF_TOP=%d)", want, ptc_name(want, nm, sizeof nm), mode);
            }
            cpu_set_t is; if (sched_getaffinity(s.holder, sizeof is, &is) || !CPU_EQUAL(&is, &g_ptc.top))   // (a parked core refuses: tried again at the next look)
                if (sched_setaffinity(s.holder, sizeof g_ptc.top, &g_ptc.top) && refused++ < 3) VLOG("the fastest core refused a thread");
        }
        struct timespec w = {2, 0}; nanosleep(&w, NULL);
    }
    return NULL;
}
// From the recording thread, at each job: starts the look once; mode as DM_VK_AFF_TOP
static void ptc_check(int mode) {
    atomic_store_explicit(&g_ptc.mode, mode, memory_order_relaxed);
    if (!mode || atomic_load_explicit(&g_ptc.up, memory_order_relaxed)) return;
    atomic_store(&g_ptc.up, 1);
    long best = 0; int nbest = 0; cpu_set_t may; CPU_ZERO(&may); sched_getaffinity(0, sizeof may, &may);   // (the cores this program may use)
    for (int c = 0; c < 32; c++) {
        char p[80]; long v = 0; snprintf(p, sizeof p, "/sys/devices/system/cpu/cpu%d/cpu_capacity", c); FILE *f = CPU_ISSET(c, &may) ? fopen(p, "re") : NULL; if (!f) continue;
        if (fscanf(f, "%ld", &v) != 1) v = 0;
        fclose(f); CPU_SET(c, &g_ptc.all); if (v > best) { best = v; CPU_ZERO(&g_ptc.top); nbest = 0; } if (v == best && v) { CPU_SET(c, &g_ptc.top); nbest++; }
    }
    if (nbest != 1) { VLOG("DM_VK_AFF_TOP: no single fastest core: off"); return; }
    g_ptc.home = (int)syscall(SYS_gettid); pthread_t th;
    if (!pthread_create(&th, NULL, ptc_main, NULL)) pthread_detach(th);
}
