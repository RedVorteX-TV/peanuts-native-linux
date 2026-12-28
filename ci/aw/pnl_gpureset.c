// Peanuts Native for Linux: a GPU reset does not end the game (PNL_RESET_GO_ON=<n>, at most n in 60 s; unset or 0: off). Put into a game's program by ci/aw/patch_raiders.py.
// The GPU stops now and then in Splatoon Raiders (Alpine's logs on the same Adreno 740 have it once in some thousand frames, cause open): the kernel resets it, leaves out the commands
// that hung and goes on, and on Android so does the game, a third of a second later. Mesa's driver for the mainline kernel gives the device up instead, by two of the kernel's rules:
//  - it asks for the count of GPU faults after each wait (MSM_PARAM_FAULTS) and calls the device lost when it rose. Here it is given the count from before
//  - a program that manages the GPU's addresses itself (MSM_PARAM_EN_VM_BIND) has its address space closed at a reset (msm_gpu.c recover_worker), and nothing it submits runs any more.
//    Here that mode is refused, as an older kernel does; the driver then lets the kernel keep the addresses, whose space stays open. It costs sparse images, which the renderer has a way without
// Alpine does the same on Android (vka_dev.c kg_reset_stat, DM_VK_RESET_GO_ON). libdrm's ioctl calls come here because the program exports the name; all others go through as they are.
// SPDX-License-Identifier: GPL-3.0-or-later
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <errno.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

struct msm_param { uint32_t pipe, param; uint64_t value; uint32_t len, pad; };   // drm/msm_drm.h struct drm_msm_param
enum { MSM_GET = 0x40, MSM_SET = 0x41, P_FAULTS = 0x09, P_VM_BIND = 0x16 };      // DRM_COMMAND_BASE + DRM_MSM_GET_PARAM / _SET_PARAM
#ifndef PNL_RESET_TEST
void vka_crumbs_skipped(uint64_t fence);   // vka_exec.c: the breadcrumbs the GPU never wrote
uint64_t vka_fence_queued(void);
#endif

static int limit(void) { static _Atomic int n = -1; if (n < 0) { const char *e = getenv("PNL_RESET_GO_ON"); int v = e ? atoi(e) : 0; n = v < 0 ? 0 : v > 15 ? 15 : v; } return n; }
static void *report_main(void *arg) {   // a second later: what was left out never lands, what came after it has
    struct timespec t = {1, 0}; nanosleep(&t, NULL); vka_crumbs_skipped((uint64_t)(uintptr_t)arg); return NULL;
}
static uint64_t faults_shown(uint64_t v) {   // the count the driver is given for the kernel's v
    static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER; static int have; static uint64_t last, hidden, at[16]; static unsigned n;
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); uint64_t t = (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec, out; int go = -1; unsigned k = 0;
    pthread_mutex_lock(&mu);
    if (!have) { have = 1; last = v; }
    if (v > last) {
        int in = 0; for (unsigned j = 0; j < 16 && j < n; j++) in += t - at[(n - 1 - j) % 16] < 60000000000ull;
        go = in < limit(); if (go) { hidden += v - last; at[n++ % 16] = t; } k = n; last = v;
    }
    out = v >= hidden ? v - hidden : 0;
    pthread_mutex_unlock(&mu);
    if (go >= 0) {
        fprintf(stderr, "[dm] [RED] the GPU stopped and the kernel reset it: %s (PNL_RESET_GO_ON=%d a minute; %u gone past in this run)\n",
                go ? "the game goes on, a picture or two may be wrong" : "too many in a minute, the driver is told", limit(), k);
        pthread_t th; if (go && !pthread_create(&th, NULL, report_main, (void *)(uintptr_t)vka_fence_queued())) pthread_detach(th);
    }
    return out;
}
__attribute__((visibility("default"))) int ioctl(int fd, unsigned long req, ...) {
    va_list ap; va_start(ap, req); void *arg = va_arg(ap, void *); va_end(ap);
    unsigned nr = req & 0xff, type = (req >> 8) & 0xff, size = (req >> 16) & 0x3fff;
    int msm = type == 'd' && size == sizeof(struct msm_param) && arg && limit() > 0;
    if (msm && nr == MSM_SET && ((struct msm_param *)arg)->param == P_VM_BIND) {
        static _Atomic int said; if (!said++) fprintf(stderr, "[dm] GPU resets: the game goes on after one, at most %d a minute (PNL_RESET_GO_ON); the kernel keeps the GPU's addresses for it\n", limit());
        errno = EINVAL; return -1;
    }
    int r = (int)syscall(SYS_ioctl, fd, req, arg);
    if (msm && !r && nr == MSM_GET && ((struct msm_param *)arg)->param == P_FAULTS) { int e = errno; struct msm_param *p = arg; p->value = faults_shown(p->value); errno = e; }
    return r;
}
