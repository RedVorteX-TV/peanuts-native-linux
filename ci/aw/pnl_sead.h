// Peanuts Native for Linux (PNL_PACED): the watch over the speed gate (hle_fpslock.c sead_rate), in hle_fpslock.c before dm_fps_lock_tick, once a present. Put there by ci/aw/patch_raiders.py.
// A run of Splatoon Raiders at 25 fps had the gate in its code and none of its lines in the log: the game's frame-rate controller does not reach the division the gate sits on. The gate's
// first call holds the controller's longest interval at 1 (sead_pin), and a controller whose interval does not change leaves the division out. So, once the gate has fallen silent, the
// measured rate goes where the controller would have put it, in its own field and its framework's (this build's places, taken only while they hold a rate), at every present the gate
// is not called for. Where they do not hold one, the game's own longest interval comes back, and the controller has something to work out again
// and every 10 s a line with the speed the game really runs at, from the step its own clock takes.
// SPDX-License-Identifier: GPL-3.0-or-later
static uint64_t pnl_sead_base(void) {   // main of the one build whose places are known (Splatoon Raiders, update 65536), else 0
    static uint64_t at; static int looked;
    if (looked) return at;
    const char *id = dm_main_build(); if (!id || !*id) return 0;
    looked = 1;
    if (!strcmp(id, "663c2e087a083f05307f229dfc4042d5")) for (int i = 0; i < g_nmod; i++) if (!strcmp(g_mod[i].name, "main")) at = (uint64_t)(uintptr_t)g_mod[i].base;
    return at;
}
enum { PNL_STEP = 0x4d24ef0, PNL_CTL_IN_FW = 0x260, PNL_CTL_RATE = 0x50, PNL_FW_RATE = 0xe0 };   // (dm/games/0400380020056000/game.tsv, fps_decouple)
static int pnl_rate_like(int32_t v) { return v >= 5 && v <= 60; }
static int pnl_sead_put(uint64_t ctl, int32_t rate) {   // 1: both fields held a rate and have the measured one now
    int32_t a = 0, b = 0; uint64_t pa = ctl + PNL_CTL_RATE, pb = ctl - PNL_CTL_IN_FW + PNL_FW_RATE;
    if ((ctl & 7) || ctl < 0x100000 || !rd(pa, &a, 4) || !rd(pb, &b, 4) || !pnl_rate_like(a) || !pnl_rate_like(b)) return 0;
    dm_guest_write_prepare((void *)(uintptr_t)pa, 4); __atomic_store_n((int32_t *)(uintptr_t)pa, rate, __ATOMIC_RELAXED);
    dm_guest_write_prepare((void *)(uintptr_t)pb, 4); __atomic_store_n((int32_t *)(uintptr_t)pb, rate, __ATOMIC_RELAXED);
    return 1;
}
static double pnl_gpu_mhz(const char *file) {
    static char dir[128]; static int looked; double v = 0;
    if (!looked) { looked = 1; DIR *d = opendir("/sys/class/devfreq"); struct dirent *e; while (d && (e = readdir(d))) if (strstr(e->d_name, "gpu")) snprintf(dir, sizeof dir, "/sys/class/devfreq/%.80s", e->d_name); if (d) closedir(d); }
    if (!dir[0]) return 0;
    char p[180]; snprintf(p, sizeof p, "%s/%s", dir, file); FILE *f = fopen(p, "re"); if (!f) return 0;
    if (fscanf(f, "%lf", &v) != 1) v = 0;
    fclose(f); return v / 1e6;
}
static void pnl_sead_code(uint64_t base) {   // the controller's and its caller's words, for the one case nothing here explains: the gate never called at all
    static const uint32_t at[][2] = {{0x3df0200, 0x3df0320}, {0x3df0ca0, 0x3df0e80}};
    for (int k = 0; k < 2; k++) for (uint32_t o = at[k][0]; o < at[k][1]; o += 32) {
        uint32_t w[8]; if (!rd(base + o, w, sizeof w)) return;
        LOG("main: speed gate: main+%#x: %08x %08x %08x %08x %08x %08x %08x %08x", o, w[0], w[1], w[2], w[3], w[4], w[5], w[6], w[7]);
    }
}
static struct { struct timespec last; double debt, wall, game, t10; uint32_t n, direct_n; int stage, said_never, bad; } g_ps;
static void pnl_sead_step(double dt, uint32_t presents, uint32_t calls, uint32_t called_at, uint64_t ctl, uint64_t base) {   // one present, dt after the one before (the test calls it)
    uint32_t silent = presents - called_at;
    if (!calls) {
        if (presents == 900 && !g_ps.said_never++) { LOG("[RED] main: speed gate: in the game's code and not called once in %u frames", presents); if (base) pnl_sead_code(base); }
    } else if (!base) {   // another game of sead's (Donkey Kong Bananza): its pacing works as it is, only the line below
    } else if (g_ps.stage == 0) {
        if (silent >= 30) { g_ps.stage = 1; g_ps.debt = 0; LOG("main: speed gate: called %u times, then not for %u frames: the measured rate goes to the game's framework directly", calls, silent); }
    } else if (g_ps.stage == 1 && silent >= 2 && dt > 0) {
        int direct = pnl_sead_put(ctl, sead_rate_pick(dt, &g_ps.debt));
        if (direct) { g_ps.direct_n++; g_ps.bad = 0; }
        else if (++g_ps.bad == 60) {
            g_ps.stage = 2; atomic_store(&g_pnl_pin_off, 1); sead_pin(ctl, 0);
            LOG("[RED] main: speed gate: the framework's rate is not where it was: left alone, and the controller has its own intervals back");
        }
    }
    float s = 0; int have = base && rd(base + PNL_STEP, &s, 4) && s > 0 && s <= 12;
    if (dt > 0 && dt < 0.5) { g_ps.wall += dt; g_ps.n++; if (have) g_ps.game += s / 60.0; }
    g_ps.t10 += dt;
    if (g_ps.t10 >= 10 && g_ps.wall > 0) {
        char sp[80] = ""; if (g_ps.game > 0) snprintf(sp, sizeof sp, "game speed %.0f %% of real time (its last step %.2f sixtieths), ", 100 * g_ps.game / g_ps.wall, s);
        LOG("main: %s%.1f fps, speed gate called %u times, last %u frames ago, rate set directly in %u frames; GPU at %.0f of %.0f MHz", sp, g_ps.n / g_ps.wall, calls, calls ? silent : presents,
            g_ps.direct_n, pnl_gpu_mhz("cur_freq"), pnl_gpu_mhz("max_freq"));
        g_ps.t10 = g_ps.wall = g_ps.game = 0; g_ps.n = g_ps.direct_n = 0;
    }
}
static void pnl_sead_tick(void) {
    static int on = -1; if (on < 0) on = getenv("PNL_PACED") && gate_obs_present(OBS_SEAD_RATE);
    if (!on || !sead_rate_on()) return;
    struct timespec now; clock_gettime(CLOCK_MONOTONIC, &now); struct timespec was = g_ps.last; g_ps.last = now;
    double dt = was.tv_sec ? (double)(now.tv_sec - was.tv_sec) + (now.tv_nsec - was.tv_nsec) / 1e9 : 0;
    uint32_t calls = atomic_load(&g_pnl_sr_calls);
    pnl_sead_step(dt, atomic_load(&g_presents), calls, atomic_load(&g_pnl_sr_at), g_sr.ctl, pnl_sead_base());
}
