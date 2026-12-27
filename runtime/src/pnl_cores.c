// Peanuts Native for Linux: which cores the game's busy threads run on.
// Kirby's Return to Dream Land Deluxe on the Thor (log f2ec72d9, 2026-12-23): 44 to 55 frames a second in stages with the GPU at 6 ms a frame. The frame waited for
// the game's own three worker threads, which use a third of a core each and are due every 16.7 ms. The handheld has three slow cores (2.0 GHz) beside five fast ones, and the
// system may put a thread that sleeps this often on a slow one. That this is what costs the frames is not proven by that log (it does not say where threads ran): the lines below say it.
//   - every 30 s the log says, for the busiest threads, how much of a core each used, how often it was seen on a slow core and how long it waited for a core (every game)
//   - PNL_FAST_CORES=1: threads of the process that are busy (15 % of a core and more over a second), and not in the background (nice above 0), keep to the fast cores, as long as
//     all of them together leave a quarter of those free; let go when that no longer holds, or after ten quiet seconds. The host's own threads that work for the frame count too
//   - PNL_HOTSPOTS=1: 100 times a second of its CPU time, where a busy thread's code is (perf, this process alone, no signals): the places met most, every 30 s
//   - what the system did with memory: pages swapped out and in, and reports of the GPU driver about a fault (/sys/class/devcoredump). Xenoverse 2's models burst for good in the
//     moment a hand-over to the driver took 150 ms (logs 6e207900 and abbf3f52), in the second a page of the game's pool read back as zeros: the kernel moving graphics memory out?
// SPDX-License-Identifier: GPL-3.0-or-later
#define _GNU_SOURCE
#include "pnl.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/perf_event.h>
#include <pthread.h>
#include <sched.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <sys/utsname.h>
#include <time.h>
#include <unistd.h>

#ifndef CORES_SYS
#define CORES_SYS "/sys/devices/system/cpu"   // (a test gives its own)
#endif
#define SAY(...) do { fprintf(stderr, "[peanuts-run] cores: " __VA_ARGS__); fputc('\n', stderr); } while (0)
enum { MAXT = 256, NTOP = 6, NHOT = 4, HPAGES = 8, NPC = 4096 };
typedef struct { pid_t tid; int seen, pinned, quiet, nice; char name[20]; uint64_t cpu, wait, cpu30, wait30, d; unsigned runs, slow; } thr;
static thr g_t[MAXT]; static int g_n, g_place;   // g_place: PNL_FAST_CORES
static cpu_set_t g_fast, g_all; static int g_nfast, g_nslow; static uint64_t g_slow_mask;
static struct { uint64_t pc; unsigned n; } g_pc[NPC]; static unsigned g_pc_n, g_pc_lost;
static struct { pid_t tid; int fd; struct perf_event_mmap_page *m; } g_hot[NHOT]; static int g_hot_off = 1;

static uint64_t ns_now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (uint64_t)t.tv_sec * 1000000000ull + (uint64_t)t.tv_nsec; }
static int slurp(char *b, size_t cap, const char *fmt, int tid) {
    char p[80]; snprintf(p, sizeof p, fmt, tid); int fd = open(p, O_RDONLY | O_CLOEXEC); if (fd < 0) return 0;
    ssize_t n = read(fd, b, cap - 1); close(fd); if (n <= 0) return 0; b[n] = 0; return 1;
}
static int cores_read(void) {   // 0: all cores alike, or the system does not say
    long nc = sysconf(_SC_NPROCESSORS_CONF), mx[64] = {0}, lo = 0, hi = 0; if (nc > 64) nc = 64;
    CPU_ZERO(&g_fast); CPU_ZERO(&g_all);
    for (int i = 0; i < nc; i++) {
        char b[32]; if (!slurp(b, sizeof b, CORES_SYS "/cpu%d/cpufreq/cpuinfo_max_freq", i)) return 0;
        mx[i] = atol(b); if (mx[i] <= 0) return 0; if (!lo || mx[i] < lo) lo = mx[i]; if (mx[i] > hi) hi = mx[i]; }
    if (hi * 4 < lo * 5) return 0;   // less than a quarter apart
    for (int i = 0; i < nc; i++) { CPU_SET(i, &g_all); if (mx[i] == lo) { g_slow_mask |= 1ull << i; g_nslow++; } else { CPU_SET(i, &g_fast); g_nfast++; } }
    return g_nfast >= 4;
}
static void scan(void) {   // once a second: each thread's CPU time and its wait for a core (/proc/self/task/<tid>/schedstat, ns)
    DIR *d = opendir("/proc/self/task"); if (!d) return;
    for (int i = 0; i < g_n; i++) g_t[i].seen = 0;
    for (struct dirent *e; (e = readdir(d));) {
        pid_t tid = (pid_t)atoi(e->d_name); if (tid <= 0) continue;
        char b[96]; unsigned long long c = 0, w = 0; if (!slurp(b, sizeof b, "/proc/self/task/%d/schedstat", tid) || sscanf(b, "%llu %llu", &c, &w) != 2) continue;
        int k = 0; while (k < g_n && g_t[k].tid != tid) k++;
        if (k == g_n) { if (g_n == MAXT) continue; memset(&g_t[g_n], 0, sizeof g_t[0]); g_t[g_n].tid = tid; g_t[g_n].cpu = g_t[g_n].cpu30 = c; g_t[g_n].wait30 = w;
            cpu_set_t cs; if (g_place && !sched_getaffinity(tid, sizeof cs, &cs) && CPU_EQUAL(&cs, &g_fast)) g_t[g_n].pinned = 1;   // started by a thread kept there: let go like it
            g_n++; }
        thr *t = &g_t[k]; t->seen = 1; t->d = c - t->cpu; t->cpu = c; t->wait = w;
        if (t->d > 20000000) { if (slurp(t->name, sizeof t->name, "/proc/self/task/%d/comm", tid)) t->name[strcspn(t->name, "\n")] = 0; t->nice = getpriority(PRIO_PROCESS, (id_t)tid); }
    }
    closedir(d);
    for (int i = 0; i < g_n;) if (g_t[i].seen) i++; else g_t[i] = g_t[--g_n];
}
static int foreground(const thr *t) { return t->nice <= 0 && strncmp(t->name, "peanuts-tick", 12) && strncmp(t->name, "DSMod", 5) && strncmp(t->name, "vk-prewarm", 10); }
static void pin(thr *t, int on) {
    if (sched_setaffinity(t->tid, sizeof g_all, on ? &g_fast : &g_all) && errno != ESRCH) { static int said; if (!said++) SAY("a thread could not be moved: %s", strerror(errno)); return; }
    t->pinned = on; t->quiet = 0;
}
static void place(uint64_t dt) {
    static int stood_down, first = 1; uint64_t sum = 0; int n = 0;
    for (int i = 0; i < g_n; i++) if (foreground(&g_t[i]) && (g_t[i].pinned || g_t[i].d * 100 >= dt * 15)) sum += g_t[i].d;
    const uint64_t room = dt * (uint64_t)g_nfast;
    if (sum * 4 > room * 3) {   // too much for the fast cores alone
        for (int i = 0; i < g_n; i++) if (g_t[i].pinned) pin(&g_t[i], 0), n++;
        if (n && stood_down++ < 5) SAY("the busy threads use %.1f of the %d fast cores: every core again", (double)sum / (double)dt, g_nfast);
        return;
    }
    if (sum * 10 > room * 6) return;   // no more of them near the limit
    for (int i = 0; i < g_n; i++) {
        thr *t = &g_t[i];
        if (t->pinned) { t->quiet = t->d * 100 < dt * 3 ? t->quiet + 1 : 0; if (t->quiet >= 10) pin(t, 0); }
        else if (foreground(t) && t->d * 100 >= dt * 15) { pin(t, 1); n += t->pinned; }
    }
    if (n && first) { first = 0; SAY("the game's busy threads keep to the %d fast cores (PNL_FAST_CORES=0: off)", g_nfast); }
}
// ---- where the busy threads' code is ----
static void hot_close(int i) { if (g_hot[i].m) munmap(g_hot[i].m, (1 + HPAGES) * (size_t)sysconf(_SC_PAGESIZE)); if (g_hot[i].tid) close(g_hot[i].fd); memset(&g_hot[i], 0, sizeof g_hot[i]); }
static void hot_open(int i, pid_t tid) {
    struct perf_event_attr a; memset(&a, 0, sizeof a); a.size = sizeof a; a.type = PERF_TYPE_SOFTWARE; a.config = PERF_COUNT_SW_TASK_CLOCK;
    a.sample_period = 10000000; a.sample_type = PERF_SAMPLE_IP; a.exclude_kernel = 1; a.exclude_hv = 1;
    int fd = (int)syscall(SYS_perf_event_open, &a, tid, -1, -1, PERF_FLAG_FD_CLOEXEC);
    if (fd < 0) { if (errno != ESRCH) { SAY("no code places: perf says %s", strerror(errno)); g_hot_off = 1; } return; }
    void *m = mmap(NULL, (1 + HPAGES) * (size_t)sysconf(_SC_PAGESIZE), PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    if (m == MAP_FAILED) { SAY("no code places: %s", strerror(errno)); close(fd); g_hot_off = 1; return; }
    g_hot[i].tid = tid; g_hot[i].fd = fd; g_hot[i].m = m;
}
static void hot_note(uint64_t pc) {
    pc &= ~63ull; unsigned h = (unsigned)((pc >> 6) * 2654435761u) % NPC;
    for (int k = 0; k < 32; k++, h = (h + 1) % NPC) if (g_pc[h].pc == pc || !g_pc[h].n) { g_pc[h].pc = pc; g_pc[h].n++; g_pc_n++; return; }
    g_pc_lost++;
}
static void hot_read(void) {
    const size_t cap = HPAGES * (size_t)sysconf(_SC_PAGESIZE), page = (size_t)sysconf(_SC_PAGESIZE);
    for (int i = 0; i < NHOT; i++) {
        if (!g_hot[i].m) continue;
        const char *b = (const char *)g_hot[i].m + page; uint64_t head = __atomic_load_n(&g_hot[i].m->data_head, __ATOMIC_ACQUIRE), at = g_hot[i].m->data_tail;
        while (at + sizeof(struct perf_event_header) <= head) {
            struct perf_event_header h; for (size_t k = 0; k < sizeof h; k++) ((char *)&h)[k] = b[(at + k) % cap];
            if (h.size < sizeof h) break;
            if (h.type == PERF_RECORD_SAMPLE && h.size >= sizeof h + 8) { uint64_t pc; for (size_t k = 0; k < 8; k++) ((char *)&pc)[k] = b[(at + sizeof h + k) % cap]; hot_note(pc); }
            at += h.size;
        }
        __atomic_store_n(&g_hot[i].m->data_tail, head, __ATOMIC_RELEASE);
    }
}
static void hot_follow(uint64_t dt) {   // the game's own busy threads: those the host names (vk-, dm, pnl) are left out
    for (int i = 0; i < NHOT; i++) if (g_hot[i].tid) { int k = 0; while (k < g_n && g_t[k].tid != g_hot[i].tid) k++; if (k == g_n) hot_close(i); }
    for (int k = 0; k < g_n && !g_hot_off; k++) {
        thr *t = &g_t[k]; if (t->d * 100 < dt * 15 || !foreground(t) || !strncmp(t->name, "vk-", 3) || !strncmp(t->name, "dm ", 3)) continue;
        int free_at = -1, have = 0; for (int i = 0; i < NHOT; i++) { if (g_hot[i].tid == t->tid) have = 1; else if (!g_hot[i].tid && free_at < 0) free_at = i; }
        if (!have && free_at >= 0) hot_open(free_at, t->tid);
    }
}
static void where(char *o, size_t cap, uint64_t pc) {   // file+offset (as in the file), or the bare address
    snprintf(o, cap, "%llx", (unsigned long long)pc);
    FILE *f = fopen("/proc/self/maps", "re"); if (!f) return;
    char l[600];
    while (fgets(l, sizeof l, f)) {
        unsigned long long a, b, off; int at = 0; if (sscanf(l, "%llx-%llx %*s %llx %*s %*s %n", &a, &b, &off, &at) < 3) continue;
        if (pc < a || pc >= b) continue;
        l[strcspn(l, "\n")] = 0; const char *nm = at ? strrchr(l + at, '/') : NULL; nm = nm ? nm + 1 : at && l[at] ? l + at : "memory";
        snprintf(o, cap, "%.24s+%llx", nm, (unsigned long long)(pc - a + off)); break;
    }
    fclose(f);
}
static void say(uint64_t dt) {
    thr *top[NTOP] = {0};
    for (int i = 0; i < g_n; i++) { thr *t = &g_t[i]; for (int k = 0; k < NTOP; k++) if (!top[k] || t->cpu - t->cpu30 > top[k]->cpu - top[k]->cpu30) { memmove(&top[k + 1], &top[k], sizeof top[0] * (size_t)(NTOP - 1 - k)); top[k] = t; break; } }
    char o[1600]; int n = 0;
    for (int k = 0; k < NTOP && top[k]; k++) { thr *t = top[k]; if ((t->cpu - t->cpu30) * 100 < dt * 3) break;
        n += snprintf(o + n, sizeof o - (size_t)n, "%s%s %d: %.0f%% of a core, on a slow one %u of %u times seen running, waited %.1f%%%s", n ? "; " : "", t->name, (int)t->tid, 100.0 * (double)(t->cpu - t->cpu30) / (double)dt,
                      t->slow, t->runs, 100.0 * (double)(t->wait - t->wait30) / (double)dt, t->pinned ? " (kept to the fast ones)" : ""); }
    if (n) SAY("the last %.0f s: %s", (double)dt / 1e9, o);
    for (int i = 0; i < g_n; i++) { g_t[i].cpu30 = g_t[i].cpu; g_t[i].wait30 = g_t[i].wait; g_t[i].runs = g_t[i].slow = 0; }
    if (g_pc_n >= 100) {
        n = 0;
        for (int k = 0; k < 24; k++) { int b = 0; for (int i = 1; i < NPC; i++) if (g_pc[i].n > g_pc[b].n) b = i; if (g_pc[b].n < 3) break; char w[64]; where(w, sizeof w, g_pc[b].pc); n += snprintf(o + n, sizeof o - (size_t)n, " %s:%u", w, g_pc[b].n); g_pc[b].n = 0; }
        SAY("the game's busy code, %u samples (%u not counted):%s", g_pc_n, g_pc_lost, o);
    }
    memset(g_pc, 0, sizeof g_pc); g_pc_n = g_pc_lost = 0;
}
#ifndef CORES_VMSTAT
#define CORES_VMSTAT "/proc/vmstat"
#define CORES_DUMPS "/sys/class/devcoredump"
#endif
static void mem_watch(int say30) {   // once a second
    static const char *const nm[4] = {"pswpout ", "pswpin ", "allocstall_normal ", "allocstall_movable "};
    static uint64_t was[4], at30[4]; static int ready, lines, dumps; static char b[16384];
    uint64_t v[4] = {0}; int fd = open(CORES_VMSTAT, O_RDONLY | O_CLOEXEC); if (fd < 0) return;
    size_t n = 0; for (ssize_t k; n < sizeof b - 1 && (k = read(fd, b + n, sizeof b - 1 - n)) > 0;) n += (size_t)k;
    close(fd); b[n] = 0;
    for (int i = 0; i < 4; i++) for (char *p = b; (p = strstr(p, nm[i])); p++) if (p == b || p[-1] == '\n') { v[i] = strtoull(p + strlen(nm[i]), NULL, 10); break; }
    int d = 0; DIR *dir = opendir(CORES_DUMPS); if (dir) { for (struct dirent *e; (e = readdir(dir));) d += !strncmp(e->d_name, "devcd", 5); closedir(dir); }
    if (!ready) { struct utsname u; ready = 1; memcpy(was, v, sizeof v); memcpy(at30, v, sizeof v); dumps = d; if (!uname(&u)) SAY("kernel %s; %d driver fault reports from before", u.release, d); return; }
    if (d > dumps) SAY("the driver made a fault report just now (%d in all): the GPU met an address it could not read, or hung", d);
    dumps = d;
    const uint64_t out = v[0] - was[0], in = v[1] - was[1], st = v[2] + v[3] - was[2] - was[3];
    if ((out >= 4096 || in >= 4096 || st >= 8) && lines++ < 400) SAY("memory in the last second: %llu MiB swapped out, %llu MiB in, %llu threads made to wait for free memory", (unsigned long long)out >> 8, (unsigned long long)in >> 8, (unsigned long long)st);
    memcpy(was, v, sizeof v);
    if (say30) { if (v[0] != at30[0] || v[1] != at30[1]) SAY("memory in the last 30 s: %llu MiB swapped out, %llu MiB in", (unsigned long long)(v[0] - at30[0]) >> 8, (unsigned long long)(v[1] - at30[1]) >> 8); memcpy(at30, v, sizeof v); }
}
static void *mem_thread(void *arg) {   // on its own: the rest stops where all cores are alike
    (void)arg; pthread_setname_np(pthread_self(), "pnl-mem"); for (unsigned t = 0;; t++) { mem_watch(t % 30 == 29); usleep(1000000); }
    return NULL;
}
static void *cores_thread(void *arg) {
    (void)arg; pthread_setname_np(pthread_self(), "pnl-cores"); setpriority(PRIO_PROCESS, (id_t)gettid(), 5);
    const char *e = getenv("PNL_FAST_CORES"); const int fast = e && atoi(e); e = getenv("PNL_HOTSPOTS"); g_hot_off = !(e && atoi(e));
    if (!cores_read()) { SAY("all alike here, or not told apart: nothing to choose"); return NULL; }
    g_place = fast; uint64_t t1 = ns_now(), t30 = t1; scan();
    for (unsigned tick = 1;; tick++) {
        usleep(100000);
        for (int i = 0; i < g_n; i++) {   // ten times a second: is a busy thread running, and on which core
            thr *t = &g_t[i]; if (t->d < 30000000) continue;
            char b[512]; if (!slurp(b, sizeof b, "/proc/self/task/%d/stat", t->tid)) continue;
            char *p = strrchr(b, ')'); if (!p || p[1] != ' ' || p[2] != 'R') continue;
            int cpu = -1, f = 3; for (p += 2; *p && f < 39; p++) if (*p == ' ') f++;
            if (f == 39) cpu = atoi(p);
            if (cpu >= 0 && cpu < 64) { t->runs++; t->slow += g_slow_mask >> cpu & 1; }
        }
        if (!g_hot_off) hot_read();
        if (tick % 10) continue;
        uint64_t now = ns_now(), dt = now - t1; t1 = now; scan();
        if (fast) place(dt);
        if (!g_hot_off) hot_follow(dt);
        if (now - t30 >= 30000000000ull) { say(now - t30); t30 = now; }
    }
    return NULL;
}
void pnl_cores_begin(void) { const char *e = getenv("PNL_CORES_LOG"); if (e && !strcmp(e, "0")) return; pthread_t t; if (!pthread_create(&t, NULL, cores_thread, NULL)) pthread_detach(t);
    if (!pthread_create(&t, NULL, mem_thread, NULL)) pthread_detach(t); }
