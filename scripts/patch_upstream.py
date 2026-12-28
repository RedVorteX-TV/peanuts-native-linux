#!/usr/bin/env python3
"""Applies Peanuts Native for Linux's few edits to a Peanuts Native source tree (igawa6/peanuts-native), in place.

Every edit is marked PNL and guarded by PEANUTS_LINUX, so the Android build of the same tree is unchanged. Each one must match exactly once:
a changed upstream file stops the build here with the file and the text that moved, instead of building something half-patched.
  usage: patch_upstream.py <peanuts-native tree>
"""
import re
import sys
from pathlib import Path

EDITS = [
    # Direct updates only extract updates/<version>/exefs. Recognize them as dumps in
    # the PC wrapper too, so it still sets up the game's native decoders.
    ("peanuts/scripts/peanuts_build.py",
     "    return (d / 'base' / 'exefs').is_dir() or (d / 'exefs').is_dir()",
     "    return (d / 'nsp-direct.tsv').is_file() or (d / 'base' / 'exefs').is_dir() or (d / 'exefs').is_dir()  # PNL"),

    # Vulkan: the window system's instance extensions (SDL's) instead of VK_KHR_android_surface; the loader under its runtime name
    ("dm/gfx/vk_android/vka_dev.c",
     '    if (!lib) lib = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);\n',
     '#ifdef PEANUTS_LINUX   // PNL: the runtime loader is libvulkan.so.1 (libvulkan.so is only in the -devel package)\n'
     '    if (!lib) lib = dlopen("libvulkan.so.1", RTLD_NOW | RTLD_LOCAL);\n'
     '#endif\n'
     '    if (!lib) lib = dlopen("libvulkan.so", RTLD_NOW | RTLD_LOCAL);\n'),
    ("dm/gfx/vk_android/vka_dev.c",
     '    const char *iext[4]; uint32_t niext = 0;\n'
     '    if (has_ext(ie, ne, VK_KHR_SURFACE_EXTENSION_NAME) && has_ext(ie, ne, VK_KHR_ANDROID_SURFACE_EXTENSION_NAME)) { iext[niext++] = VK_KHR_SURFACE_EXTENSION_NAME; iext[niext++] = VK_KHR_ANDROID_SURFACE_EXTENSION_NAME; V.has_android_surface = 1; }\n',
     '    const char *iext[16]; uint32_t niext = 0;   // PNL: room for the window system\'s extensions\n'
     '#ifdef PEANUTS_LINUX   // PNL: the extensions SDL needs for the game window (VK_KHR_surface + Wayland or X11), all present or none\n'
     '    { uint32_t nw = 0; const char *const *we = pnl_window_instance_extensions(&nw); int all = nw > 0 && nw <= 12;\n'
     '      for (uint32_t i = 0; all && i < nw; i++) if (!has_ext(ie, ne, we[i])) { VRED("the window system needs instance extension %s, which this driver lacks", we[i]); all = 0; }\n'
     '      if (all) { for (uint32_t i = 0; i < nw; i++) iext[niext++] = we[i]; V.has_android_surface = 1; VLOG("window system: %u instance extensions (%s%s)", nw, we[0], nw > 1 ? ", ..." : ""); } }\n'
     '#else\n'
     '    if (has_ext(ie, ne, VK_KHR_SURFACE_EXTENSION_NAME) && has_ext(ie, ne, VK_KHR_ANDROID_SURFACE_EXTENSION_NAME)) { iext[niext++] = VK_KHR_SURFACE_EXTENSION_NAME; iext[niext++] = VK_KHR_ANDROID_SURFACE_EXTENSION_NAME; V.has_android_surface = 1; }\n'
     '#endif\n'),
    ("dm/gfx/vk_android/vka_dev.c",
     '#include <dlfcn.h>\n',
     '#include <dlfcn.h>\n'
     '#ifdef PEANUTS_LINUX\n#include <android/native_window.h>   // PNL: pnl_window_instance_extensions\n#endif\n'),
    # The present: the surface made by SDL for the game window
    ("dm/gfx/vk_android/vka_present.c",
     '        VkAndroidSurfaceCreateInfoKHR si = {VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR, .window = w};\n'
     '        VkResult r = vk.vkCreateAndroidSurfaceKHR(V.inst, &si, NULL, &g_surf); VkBool32 ok = VK_FALSE;\n',
     '#ifdef PEANUTS_LINUX   // PNL: the game window\'s surface, made by SDL (Wayland or X11)\n'
     '        uint64_t sh = 0; VkResult r = pnl_window_create_surface(w, (void *)V.inst, &sh) ? VK_ERROR_INITIALIZATION_FAILED : VK_SUCCESS; g_surf = (VkSurfaceKHR)sh; VkBool32 ok = VK_FALSE;\n'
     '#else\n'
     '        VkAndroidSurfaceCreateInfoKHR si = {VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR, .window = w};\n'
     '        VkResult r = vk.vkCreateAndroidSurfaceKHR(V.inst, &si, NULL, &g_surf); VkBool32 ok = VK_FALSE;\n'
     '#endif\n'),
    # A command record the replay cannot read (a list's jump or handle into memory that is gone: Mystery Dungeon DX read 0x4160xxxxxx, outside the guest address space,
    # about 77 s in, twice, with the replay worker on and off): the rest of that list is dropped (one frame's draws) instead of the process ending. Only an address with
    # nothing mapped (mincore: ENOMEM) is taken; a mapped page another hook guards (pool swaps, dirty tracking) goes on to that hook
    ("dm/gfx/vk_android/vka_exec.c",
     'static int exec(const uint8_t *p, int depth) {   // 1: parked at a wait (g_pk holds where it goes on)\n'
     '    for (;;) {\n'
     '        op_hdr h; memcpy(&h, p, sizeof h);\n',
     '#ifdef PEANUTS_LINUX   // PNL: guarded record reads (scripts/patch_upstream.py)\n'
     '#include <setjmp.h>\n#include <signal.h>\n#include <errno.h>\n#include <sys/mman.h>\n#include <unistd.h>\n'
     'void dm_fault_hook_register(int (*fn)(void *addr, int is_write, void *uc));\n'
     'static __thread jmp_buf *g_hdr_guard;\n'
     'static _Atomic uint64_t g_hdr_faults;\n'
     'static int hdr_fault(void *addr, int is_write, void *uc) {\n'
     '    (void)uc; jmp_buf *j = g_hdr_guard; if (!j || is_write) return 0;\n'
     '    unsigned char v; long pg = sysconf(_SC_PAGESIZE); int e = errno;\n'
     '    int gone = mincore((void *)((uintptr_t)addr & ~(uintptr_t)(pg - 1)), (size_t)pg, &v) != 0 && errno == ENOMEM; errno = e;\n'
     '    if (!gone) return 0;\n'
     '    g_hdr_guard = NULL; _longjmp(*j, 1);\n'
     '}\n'
     'static int hdr_read(op_hdr *h, const uint8_t *p) {\n'
     '    static _Atomic int hooked; if (!atomic_load(&hooked)) { int z = 0; if (atomic_compare_exchange_strong(&hooked, &z, 1)) dm_fault_hook_register(hdr_fault); }\n'
     '    jmp_buf j;\n'
     '    if (_setjmp(j)) {\n'
     '        sigset_t m; sigemptyset(&m); sigaddset(&m, SIGSEGV); sigaddset(&m, SIGBUS); pthread_sigmask(SIG_UNBLOCK, &m, NULL);\n'
     '        uint64_t n = atomic_fetch_add(&g_hdr_faults, 1);\n'
     '        if (n < 8 || n % 100 == 0) VRED("command record at %p not readable (nothing mapped there): the rest of its list dropped (%llu so far)", (const void *)p, (unsigned long long)n + 1);\n'
     '        return 0;\n'
     '    }\n'
     '    g_hdr_guard = &j; atomic_signal_fence(memory_order_seq_cst);   // (the fences keep the compiler from dropping the guard store around the load)\n'
     '    memcpy(h, p, sizeof *h); atomic_signal_fence(memory_order_seq_cst); g_hdr_guard = NULL;\n'
     '    return 1;\n'
     '}\n'
     '#endif\n'
     'static int exec(const uint8_t *p, int depth) {   // 1: parked at a wait (g_pk holds where it goes on)\n'
     '    for (;;) {\n'
     '#ifdef PEANUTS_LINUX\n'
     '        op_hdr h; if (!hdr_read(&h, p)) return 0;   // PNL\n'
     '#else\n'
     '        op_hdr h; memcpy(&h, p, sizeof h);\n'
     '#endif\n'),
    # Guest memory without the CPU cache (DM_VK_GUEST_UNCACHED=1): the memory type the GPU reads the game's pools from, chosen without HOST_CACHED. A test for
    # Mystery Dungeon DX on the Thor (mainline msm + Turnip): CPU-written vertex data (posed models, text) torn on screen, worse the more pools are placed
    ("dm/gfx/vk_android/vka_dev.c",
     '    if (V.guest_type == UINT32_MAX) V.guest_type = vka_mem_type(~0u, HV, 0);\n',
     '    if (V.guest_type == UINT32_MAX) V.guest_type = vka_mem_type(~0u, HV, 0);\n'
     '#ifdef PEANUTS_LINUX   // PNL: DM_VK_GUEST_UNCACHED=1 (scripts/patch_upstream.py)\n'
     '    { char tl[256] = ""; int k = 0; for (uint32_t i = 0; i < V.memp.memoryTypeCount && k < 200; i++) k += snprintf(tl + k, sizeof tl - k, " %u:%#x", i, V.memp.memoryTypes[i].propertyFlags);\n'
     '      VLOG("memory types:%s", tl); }\n'
     '    { const char *e = getenv("DM_VK_GUEST_UNCACHED"); if (e && atoi(e)) {\n'
     '        uint32_t t = vka_mem_type(~0u, HV | VK_MEMORY_PROPERTY_DEVICE_LOCAL_BIT, VK_MEMORY_PROPERTY_HOST_CACHED_BIT);\n'
     '        if (t == UINT32_MAX) t = vka_mem_type(~0u, HV, VK_MEMORY_PROPERTY_HOST_CACHED_BIT);\n'
     '        if (t != UINT32_MAX) { V.guest_type = t; VLOG("DM_VK_GUEST_UNCACHED=1: guest memory type %u (%#x), not cached by the CPU", t, V.memp.memoryTypes[t].propertyFlags); }\n'
     '        else VRED("DM_VK_GUEST_UNCACHED=1: no host-visible coherent type without HOST_CACHED: guest memory type kept"); } }\n'
     '#endif\n'),
    # (pnl_mapped: an address with a mapping under it; host memory counts: some control sections are the host's own copies)
    ("dm/gfx/nvn/hle_nvn.c",
     'static int keys_hash(const NVNshaderData *sd, int mapped, uint8_t out[8]) {\n',
     '#ifdef PEANUTS_LINUX   // PNL (scripts/patch_upstream.py)\n'
     '#include <sys/mman.h>\n'
     'static int pnl_mapped(uintptr_t a) { if (a < 0x10000 || a >= (1ull << 48)) return 0; unsigned char v; return mincore((void *)(a & ~(uintptr_t)4095), 4096, &v) == 0; }\n'
     '#endif\n'
     'static int keys_hash(const NVNshaderData *sd, int mapped, uint8_t out[8]) {\n'),
    # A program's shader key is made at its first draw, on the replay thread, from the guest program object's control and code pointers. Mystery Dungeon DX
    # freed and reused a program object before that draw was replayed (4.5 minutes in, its control pointer read as 0x54fc934961660000): a pointer outside the
    # guest address space now gives no key (the draw is skipped) instead of a crash
    ("dm/gfx/nvn/hle_nvn.c",
     '    if (!sd->control) return 0;\n'
     '    nvn_ctl_lens(sd->control, &nctl, &ncode);\n'
     '    int code = sd->data && ncode && ncode < (1u << 24);\n',
     '    if (!sd->control) return 0;\n'
     '#ifdef PEANUTS_LINUX   // PNL: pointers of a program object the game reused (scripts/patch_upstream.py)\n'
     '    { uintptr_t ca = (uintptr_t)sd->control;\n'
     '      // (a section reaches as far as its own length says, 0x850 bytes in The Witcher 3: what follows it may be no memory at all)\n'
     '      if (!pnl_mapped(ca) || !pnl_mapped(ca + (nvn2_ctl(sd->control) ? 0xd8 : 0x708) - 1) || !pnl_mapped(ca + pnl_ctl_size(sd->control) - 1)) { static _Atomic int nr; if (atomic_fetch_add(&nr, 1) < 8) LOG("[RED] nvn: a program\'s control section at %#lx is not mapped (a program object reused before its draw was replayed?): no key, the draw is skipped", (unsigned long)ca); return 0; } }\n'
     '#endif\n'
     '    nvn_ctl_lens(sd->control, &nctl, &ncode);\n'
     '    int code = sd->data && ncode && ncode < (1u << 24);\n'
     '#ifdef PEANUTS_LINUX\n'
     '    { uintptr_t da = (uintptr_t)sd->data; if (code && !(pnl_mapped(da) && pnl_mapped(da + ncode - 1))) code = 0; }\n'
     '#endif\n'),
    # A module that compares the whole 20-byte build ID (Kirby's) rejects the host's 8-byte one: asked again with each full ID the manifest lists for this build
    ("dm/peanuts/rt/mods/mod_module.cpp",
     '        if (!api->supports_build(build.c_str())) {\n',
     '        bool pnl_build_ok = api->supports_build(build.c_str());   // PNL (scripts/patch_upstream.py)\n'
     '        for (const auto& b : builds) {\n'
     '            if (pnl_build_ok) break;\n'
     '            std::string full = Upper(b); while (full.size() < 64) full.push_back(\'0\');\n'
     '            std::string host = build; while (host.size() > 16 && host.back() == \'0\') host.pop_back();\n'
     '            if (full != build && (full.starts_with(host) || build.starts_with(Upper(b)))) pnl_build_ok = api->supports_build(full.c_str());\n'
     '        }\n'
     '        if (!pnl_build_ok) {\n'),
    # 0.1.10's GL interop (vka_gl.c) opens the system's EGL and GLES: on Linux their names carry the major version
    ("dm/gfx/vk_android/vka_gl.c",
     '    g_gles_lib = dlopen("libGLESv2.so", RTLD_NOW | RTLD_LOCAL);   // (libGLESv3.so is the same library)\n',
     '    g_gles_lib = dlopen("libGLESv2.so", RTLD_NOW | RTLD_LOCAL);   // (libGLESv3.so is the same library)\n'
     '#ifdef PEANUTS_LINUX   // PNL (scripts/patch_upstream.py)\n'
     '    if (!g_egl_lib) g_egl_lib = dlopen("libEGL.so.1", RTLD_NOW | RTLD_LOCAL);\n'
     '    if (!g_gles_lib) g_gles_lib = dlopen("libGLESv2.so.2", RTLD_NOW | RTLD_LOCAL);\n'
     '#endif\n'),
    # The companion's read cache takes the guest block's lines by their name ([anon:nxnative guest], prctl PR_SET_VMA_ANON_NAME). A kernel without anonymous VMA
    # names (ArmadaOS's) names none, so every read of the game's heap was a system call: Kirby's companion 2,800 a tick and 2,400 refused (the GPU's placed
    # pools, which process_vm_readv cannot read), the bottom screen far behind. On Linux any readable line inside the guest address space is the block's
    ("dm/peanuts/peanuts.c",
     '        if (!strstr(line, "[anon:nxnative guest]")) continue;   // the name first: most lines are not the guest\'s, and need no parsing\n',
     '#ifdef PEANUTS_LINUX   // PNL (scripts/patch_upstream.py)\n'
     '        if (!strstr(line, "[anon:nxnative guest]")) {\n'
     '            extern int dm_guest_as_contains(uintptr_t a);\n'
     '            uint64_t ga, gb; char gp[8];\n'
     '            // only the block\'s own anonymous memory, as the name marks it on Android: not the GPU\'s placed segments (a file of /dev/dri) or any other file\n'
     '            if (strchr(line, \'/\') || strchr(line, \'[\') || (getenv("PNL_COMPANION_FAST_READS") && getenv("PNL_COMPANION_FAST_READS")[0] == \'0\')) continue;   // on unless =0: the Kirby crash came back without it too (1.3.39, the same pc as 1.3.35), so it was not the cause\n'
     '            if (sscanf(line, "%" SCNx64 "-%" SCNx64 " %7s", &ga, &gb, gp) != 3 || gp[0] != \'r\' || gb <= ga || !dm_guest_as_contains((uintptr_t)ga) || !dm_guest_as_contains((uintptr_t)(gb - 1))) continue;\n'
     '        }\n'
     '#else\n'
     '        if (!strstr(line, "[anon:nxnative guest]")) continue;   // the name first: most lines are not the guest\'s, and need no parsing\n'
     '#endif\n'),
    # The companion's reads the kernel answers, a page at a time (PNL). Kirby's companion made 80,000 reads a tick of a byte or so each (pointer walks), every one a
    # process_vm_readv: 170 ms a tick, a whole core, the bottom screen at ~6 Hz. Plain loads of the game's memory (the read cache above) crashed Kirby, so the kernel
    # still does every read, but by whole 4 KiB pages kept for the rest of the tick: one system call where there were hundreds. A page the kernel refuses is
    # remembered as refused for the tick too. The companion's own writes drop the pages they touch. PNL_COMPANION_PAGE_CACHE=0 turns it off
    ("dm/peanuts/peanuts.c",
     'static int rt_mem_read(void *u, uint64_t addr, void *buf, size_t len) {\n',
     '#ifdef PEANUTS_LINUX   // PNL (scripts/patch_upstream.py)\n'
     '#define PNL_PC_BITS 11\n'
     'typedef struct { uint64_t pg; uint32_t epoch; int32_t ok; uint8_t d[4096]; } pnl_pc_ent;\n'
     "// Each of the companion's threads has a page cache of its own, so none waits for another's system calls (one cache behind one lock: the threads that sweep the heap held it\n"
     "// nearly all the time, and the thread that draws the page got one read in between; ticks of up to 1.8 s in Kirby's Return to Dream Land Deluxe)\n"
     'typedef struct { uint64_t slow; int low; pnl_pc_ent e[1 << PNL_PC_BITS]; } pnl_pc_cache;\n'
     'static __thread pnl_pc_cache *g_pnl_pc; static pthread_key_t g_pnl_pc_key; static pthread_once_t g_pnl_pc_once = PTHREAD_ONCE_INIT;\n'
     'static __thread int g_pnl_tick_thread;   // the thread that ticks the runtime (rt_thread)\n'
     'static _Atomic uint32_t g_pnl_pc_epoch = 1; static _Atomic uint64_t g_pnl_pc_fills, g_pnl_pc_reads, g_pnl_pc_spared;\n'
     'static void pnl_pc_key_make(void) { pthread_key_create(&g_pnl_pc_key, free); }\n'
     'static int pnl_pc_on(void) { static int on = -1; if (on < 0) { const char *e = getenv("PNL_COMPANION_PAGE_CACHE"); on = !(e && e[0] == \'0\'); } return on; }\n'
     'static inline uint32_t pnl_pc_slot(uint64_t pg) { return (uint32_t)((pg >> 12) * 2654435761u) >> (32 - PNL_PC_BITS); }\n'
     'static void pnl_pc_new_epoch(void) { if (!(atomic_fetch_add(&g_pnl_pc_epoch, 1) + 1)) atomic_store(&g_pnl_pc_epoch, 1); }\n'
     '// What is mapped, from /proc/self/maps (read again at most every 500 ms on a miss, and once a second): a page in no readable mapping is refused without a\n'
     "// system call. Kirby's companion sweeps the heap's whole 4 GiB region a page at a time; 577,000 of its million reads a tick were of unmapped pages.\n"
     "// refused: a device's mapping (/dev/dri: the GPU's placed pools) of which the kernel refused a page: it refuses them all (process_vm_readv takes no device memory), so the\n"
     "// rest is refused here until the table is read again. Kirby's sweeps asked for 3 million such pages in 30 s, three cores' worth\n"
     'typedef struct { uint64_t a, b; uint8_t r, dev; _Atomic uint8_t refused; } pnl_map;\n'
     'static pnl_map *g_pm; static int g_npm; static _Atomic int64_t g_pm_ms; static pthread_rwlock_t g_pm_rw = PTHREAD_RWLOCK_INITIALIZER;\n'
     'static void pnl_maps_load(void) {   // one thread at a time, beside the readers; a thread that finds one at it goes on with the table there is\n'
     '    static pthread_mutex_t one = PTHREAD_MUTEX_INITIALIZER;\n'
     '    if (atomic_load(&g_pm_ms) ? pthread_mutex_trylock(&one) : pthread_mutex_lock(&one)) return;\n'
     '    FILE *f = fopen("/proc/self/maps", "r"); pnl_map *m = NULL; int n = 0, cap = 0; char line[600];\n'
     '    while (f && fgets(line, sizeof line, f)) {\n'
     '        uint64_t a, b; char pm[8];\n'
     '        if (sscanf(line, "%" SCNx64 "-%" SCNx64 " %7s", &a, &b, pm) != 3) continue;\n'
     '        if (n == cap) { int c = cap ? cap * 2 : 2048; pnl_map *x = realloc(m, (size_t)c * sizeof *x); if (!x) break; m = x; cap = c; }\n'
     '        m[n].a = a; m[n].b = b; m[n].r = pm[0] == \'r\'; m[n].dev = strstr(line, " /dev/") != NULL; atomic_init(&m[n].refused, 0); n++;\n'
     '    }\n'
     '    if (f) fclose(f);\n'
     '    if (n) { pthread_rwlock_wrlock(&g_pm_rw); pnl_map *old = g_pm; g_pm = m; g_npm = n; pthread_rwlock_unlock(&g_pm_rw); free(old); } else free(m);\n'
     '    atomic_store(&g_pm_ms, mono_ns() / 1000000);\n'
     '    pthread_mutex_unlock(&one);\n'
     '}\n'
     'static pnl_map *pnl_maps_find(uint64_t pg) {   // under g_pm_rw\n'
     '    int lo = 0, hi = g_npm - 1;\n'
     '    while (lo <= hi) { int m = (lo + hi) / 2; if (g_pm[m].a > pg) hi = m - 1; else if (g_pm[m].b <= pg) lo = m + 1; else return &g_pm[m]; }\n'
     '    return NULL;\n'
     '}\n'
     '// The stretch of memory the last refused page of this thread lies in (a gap between mappings, or a mapping that is not readable): its other pages are refused without a look\n'
     "// at the table until the next tick. Kirby's sweeps ask for 8,300 such pages a tick, one after the other\n"
     'static __thread struct { uint32_t epoch; int rd; uint64_t a, b; } g_pnl_no;\n'
     "static int pnl_maps_readable(uint64_t pg, uint32_t ep) {   // 1 ask the kernel, 0 not readable, -1 a device's memory it refuses\n"
     '    pthread_rwlock_rdlock(&g_pm_rw);\n'
     '    int lo = 0, hi = g_npm - 1, at = -1;\n'
     '    while (lo <= hi) { int m = (lo + hi) / 2; if (g_pm[m].a > pg) hi = m - 1; else if (g_pm[m].b <= pg) lo = m + 1; else { at = m; break; } }\n'
     '    int r = at < 0 || !g_pm[at].r ? 0 : atomic_load_explicit(&g_pm[at].refused, memory_order_relaxed) ? -1 : 1;\n'
     '    if (r <= 0 && g_npm) {   // at < 0: hi is the mapping before the gap, lo the one after it\n'
     '        g_pnl_no.a = at >= 0 ? g_pm[at].a : hi >= 0 ? g_pm[hi].b : 0; g_pnl_no.b = at >= 0 ? g_pm[at].b : lo < g_npm ? g_pm[lo].a : g_pm[g_npm - 1].b;\n'
     '        g_pnl_no.rd = r; g_pnl_no.epoch = ep;\n'
     '    }\n'
     '    pthread_rwlock_unlock(&g_pm_rw); return r;\n'
     '}\n'
     'static void pnl_maps_refused(uint64_t pg) {\n'
     '    pthread_rwlock_rdlock(&g_pm_rw);\n'
     '    pnl_map *m = pnl_maps_find(pg); if (m && m->dev) atomic_store_explicit(&m->refused, 1, memory_order_relaxed);\n'
     '    pthread_rwlock_unlock(&g_pm_rw);\n'
     '}\n'
     'static int pnl_pc_read(uint64_t addr, void *buf, size_t len) {   // 0 read, nonzero refused (as plat_mem_read)\n'
     '    if (!pnl_pc_on() || !len || addr + len < addr) return plat_mem_read(addr, buf, len);\n'
     '    pnl_pc_cache *c = g_pnl_pc;\n'
     '    if (!c) {\n'
     '        pthread_once(&g_pnl_pc_once, pnl_pc_key_make);\n'
     '        c = calloc(1, sizeof *c); if (!c) return plat_mem_read(addr, buf, len);\n'
     '        g_pnl_pc = c; pthread_setspecific(g_pnl_pc_key, c);\n'
     '    }\n'
     '    uint32_t ep = atomic_load(&g_pnl_pc_epoch); int r = 0; uint8_t *out = buf;\n'
     '    while (len) {\n'
     '        uint64_t pg = addr & ~0xfffull; size_t off = (size_t)(addr - pg), k = 4096 - off; if (k > len) k = len;\n'
     '        if (g_pnl_no.epoch == ep && pg >= g_pnl_no.a && pg < g_pnl_no.b) { if (g_pnl_no.rd < 0) atomic_fetch_add_explicit(&g_pnl_pc_spared, 1, memory_order_relaxed); r = -1; break; }\n'
     '        pnl_pc_ent *e = &c->e[pnl_pc_slot(pg)];\n'
     '        if (e->pg != pg || e->epoch != ep) {\n'
     '            int64_t nowm = mono_ns() / 1000000, at = atomic_load(&g_pm_ms);\n'
     '            if (!at || nowm - at > 1000) pnl_maps_load();\n'
     '            int rd = pnl_maps_readable(pg, ep);\n'
     '            if (!rd && nowm - atomic_load(&g_pm_ms) > 500) { pnl_maps_load(); g_pnl_no.epoch = 0; rd = pnl_maps_readable(pg, ep); }\n'
     '            e->pg = pg; e->epoch = ep; e->ok = 0;\n'
     '            if (rd > 0) { e->ok = !plat_mem_read(pg, e->d, 4096); atomic_fetch_add_explicit(&g_pnl_pc_fills, 1, memory_order_relaxed); if (!e->ok) pnl_maps_refused(pg); }\n'
     '            else if (rd < 0) atomic_fetch_add_explicit(&g_pnl_pc_spared, 1, memory_order_relaxed);\n'
     '            // a worker that sweeps memory gives way to the thread that draws the page (they share the slow cores)\n'
     '            if (++c->slow == 100000 && !g_pnl_tick_thread && !c->low) { extern int setpriority(int, unsigned, int); c->low = 1; setpriority(0 /* PRIO_PROCESS */, (unsigned)gettid(), 19); }\n'
     '        }\n'
     '        if (!e->ok) { r = -1; break; }\n'
     '        memcpy(out, e->d + off, k); out += k; addr += k; len -= k;\n'
     '    }\n'
     '    atomic_fetch_add_explicit(&g_pnl_pc_reads, 1, memory_order_relaxed);\n'
     '    static _Atomic int64_t said; int64_t now = mono_ns() / 1000000, was = atomic_load(&said);\n'
     '    if (now - was >= 30000 && atomic_compare_exchange_strong(&said, &was, now)) {\n'
     '        uint64_t f = atomic_exchange(&g_pnl_pc_fills, 0), n = atomic_exchange(&g_pnl_pc_reads, 0), s = atomic_exchange(&g_pnl_pc_spared, 0);\n'
     '        __android_log_print(ANDROID_LOG_INFO, "peanuts", "companion page cache (Linux): %llu reads answered with %llu page reads of the kernel in the last 30 s; %llu pages of the GPU\'s memory refused without asking it", (unsigned long long)n, (unsigned long long)f, (unsigned long long)s); }\n'
     '    return r;\n'
     '}\n'
     'static void pnl_pc_drop(uint64_t addr, size_t len) { (void)addr; if (len) pnl_pc_new_epoch(); }   // the companion wrote: every thread reads its pages again\n'
     '#define PNL_KREAD(a, b, n) pnl_pc_read(a, b, n)\n'
     '#else\n'
     '#define PNL_KREAD(a, b, n) plat_mem_read(a, b, n)\n'
     '#endif\n'
     'static int rt_mem_read(void *u, uint64_t addr, void *buf, size_t len) {\n'),
    ("dm/peanuts/peanuts.c",
     '    if (plat_mem_read(addr, buf, len)) { atomic_fetch_add_explicit(&g_rdn_refused, 1,',
     '    if (PNL_KREAD(addr, buf, len)) { atomic_fetch_add_explicit(&g_rdn_refused, 1,'),
    ("dm/peanuts/peanuts.c",
     '    dm_guest_write_prepare((void *)(uintptr_t)addr, len);\n    if (!plat_mem_write(addr, buf, len)) return 1;\n',
     '    dm_guest_write_prepare((void *)(uintptr_t)addr, len);\n'
     '#ifdef PEANUTS_LINUX\n'
     '    { // PNL: the companion\'s writes are logged (the first 40 and a count), and PNL_COMPANION_WRITES=0 keeps them out of the game (Kirby crashed whenever its companion ran fast)\n'
     '      static int off = -1; if (off < 0) { const char *e = getenv("PNL_COMPANION_WRITES"); off = e && e[0] == \'0\'; }\n'
     '      static _Atomic uint64_t nw; uint64_t k = atomic_fetch_add(&nw, 1);\n'
     '      if (k < 40 || !(k & (k - 1))) { char what[96] = ""; for (int i = 0; i < g_nmod; i++) if (addr >= (uint64_t)(uintptr_t)g_mod[i].base && addr < (uint64_t)(uintptr_t)g_mod[i].base + g_mod[i].size) { snprintf(what, sizeof what, " (%s+0x%" PRIx64 ")", g_mod[i].name, addr - (uint64_t)(uintptr_t)g_mod[i].base); break; }\n'
     '        uint64_t v = 0; memcpy(&v, buf, len < 8 ? len : 8);\n'
     '        __android_log_print(ANDROID_LOG_INFO, "peanuts", "companion write #%llu: %zu bytes at 0x%" PRIx64 "%s, first bytes 0x%" PRIx64 "%s", (unsigned long long)k + 1, len, addr, what, v, off ? " (not written: PNL_COMPANION_WRITES=0)" : ""); }\n'
     '      if (off) return 1; }\n'
     '    pnl_pc_drop(addr, len);\n#endif\n'
     '    if (!plat_mem_write(addr, buf, len)) return 1;\n'),
    ("dm/peanuts/peanuts.c",
     '        pn_rt_tick(g_rt);   // the frames come through the sink above\n',
     '#ifdef PEANUTS_LINUX\n'
     '        g_pnl_tick_thread = 1; pnl_pc_new_epoch();   // a new tick: every page is read again\n'
     '#endif\n'
     '        pn_rt_tick(g_rt);   // the frames come through the sink above\n'),
    # The companion's thread runs below the game: nice 10, on the slowest cores (the Thor's A510s) while its ticks fit there; the threads it starts on every core but the fastest
    ("dm/peanuts/peanuts.c",
     'static void *rt_thread(void *arg) {\n',
     "#ifdef PEANUTS_LINUX   // PNL (scripts/patch_upstream.py): which cores the companion's threads run on\n"
     "// The slowest ones, below the game (nice 10), to begin with. That is enough for most pages, not for all: Kirby's Return to Dream Land Deluxe draws its page's pictures\n"
     "// itself, on threads of its own (45 and 38 s of CPU a minute into the game on the Thor's slow cores), and the page waits for them. So the threads the companion starts\n"
     "// may run on every core but the fastest, and the tick's own thread too once its ticks take more than half their 16.7 ms on average over a second. Still nice 10: a\n"
     '// thread of the game that wants the core has it. PNL_COMPANION_CORES=slow keeps them all on the slowest cores, PNL_COMPANION_ANYCORE=1 leaves the choice to the system\n'
     'static cpu_set_t g_pnl_wide; static int g_pnl_wide_n, g_pnl_tick_wide; static pid_t g_pnl_tick_tid;\n'
     'static struct { pid_t tid; int seen; uint64_t cpu; } g_pnl_helper[32]; static int g_pnl_nhelper;\n'
     'static void pnl_cores_start(int nic) {\n'
     '    long ncpu = sysconf(_SC_NPROCESSORS_CONF), mx[64] = {0}, lo = 0, top = 0; int have = 0, fast = 0;\n'
     '    if (ncpu > 64) ncpu = 64;\n'
     '    for (int i = 0; i < ncpu; i++) {\n'
     '        char pth[96]; snprintf(pth, sizeof pth, "/sys/devices/system/cpu/cpu%d/cpufreq/cpuinfo_max_freq", i); FILE *f = fopen(pth, "r");\n'
     '        if (f) { if (fscanf(f, "%ld", &mx[i]) != 1) mx[i] = 0; fclose(f); }\n'
     '        if (mx[i] && (!lo || mx[i] < lo)) lo = mx[i];\n'
     '        if (mx[i] > top) top = mx[i];\n'
     '    }\n'
     '    cpu_set_t cs; CPU_ZERO(&cs); CPU_ZERO(&g_pnl_wide);\n'
     '    for (int i = 0; i < ncpu; i++) { if (lo && mx[i] == lo) { CPU_SET(i, &cs); have++; } fast += top && mx[i] == top; }\n'
     '    if (have && have < ncpu) {\n'
     '        sched_setaffinity(0, sizeof cs, &cs);\n'
     '        const char *w = getenv("PNL_COMPANION_CORES");\n'
     '        if (!(w && !strcmp(w, "slow"))) for (int i = 0; i < ncpu; i++) if (ncpu - fast <= have || mx[i] != top) { CPU_SET(i, &g_pnl_wide); g_pnl_wide_n++; }\n'
     '    }\n'
     '    __android_log_print(ANDROID_LOG_INFO, "peanuts", "companion thread: nice %d, on %d of %ld cores (the slowest, %ld kHz); its helpers, and itself when its ticks are long, on %d", nic, have && have < ncpu ? have : (int)ncpu, ncpu, lo, g_pnl_wide_n ? g_pnl_wide_n : have);\n'
     '}\n'
     'static uint64_t pnl_task_cpu(pid_t tid) {   // clock ticks\n'
     '    char p[64], b[512]; snprintf(p, sizeof p, "/proc/self/task/%d/stat", (int)tid); int fd = open(p, O_RDONLY | O_CLOEXEC); if (fd < 0) return 0;\n'
     '    ssize_t n = read(fd, b, sizeof b - 1); close(fd); if (n <= 0) return 0;\n'
     "    b[n] = 0; char *e = strrchr(b, ')'); unsigned long long ut = 0, st = 0;\n"
     '    if (!e || sscanf(e + 1, " %*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %llu %llu", &ut, &st) != 2) return 0;\n'
     '    return ut + st;\n'
     '}\n'
     "// Once a second, on the tick's thread: threads with its name that are not it are the companion's (a thread takes the name and the cores of the one that starts it)\n"
     'static void pnl_cores_tick(int64_t busy_ns, unsigned ticks) {\n'
     '    if (g_pnl_wide_n && !g_pnl_tick_wide && ticks && busy_ns / ticks > 8000000) {\n'
     '        g_pnl_tick_wide = 1; sched_setaffinity(0, sizeof g_pnl_wide, &g_pnl_wide);\n'
     '        __android_log_print(ANDROID_LOG_INFO, "peanuts", "companion thread: its ticks take %.1f ms on the slowest cores: on %d cores from now on", busy_ns / 1e6 / ticks, g_pnl_wide_n);\n'
     '    }\n'
     '    DIR *d = opendir("/proc/self/task"); if (!d) return;\n'
     '    for (int i = 0; i < g_pnl_nhelper; i++) g_pnl_helper[i].seen = 0;\n'
     '    struct dirent *de;\n'
     '    while ((de = readdir(d))) {\n'
     '        pid_t t = (pid_t)atoi(de->d_name); if (t <= 0 || t == g_pnl_tick_tid) continue;\n'
     '        int k = 0; while (k < g_pnl_nhelper && g_pnl_helper[k].tid != t) k++;\n'
     '        if (k < g_pnl_nhelper) { g_pnl_helper[k].seen = 1; continue; }\n'
     '        char p[64], nm[32] = ""; snprintf(p, sizeof p, "/proc/self/task/%d/comm", (int)t);\n'
     '        int fd = open(p, O_RDONLY | O_CLOEXEC); if (fd < 0) continue;\n'
     '        ssize_t n = read(fd, nm, sizeof nm - 1); close(fd);\n'
     '        if (n < 12 || strncmp(nm, "peanuts-tick", 12) || g_pnl_nhelper == 32) continue;\n'
     '        g_pnl_helper[g_pnl_nhelper].tid = t; g_pnl_helper[g_pnl_nhelper].seen = 1; g_pnl_helper[g_pnl_nhelper++].cpu = 0;\n'
     '        if (g_pnl_wide_n) sched_setaffinity(t, sizeof g_pnl_wide, &g_pnl_wide);\n'
     '    }\n'
     '    closedir(d);\n'
     '    for (int i = 0; i < g_pnl_nhelper;) if (g_pnl_helper[i].seen) i++; else g_pnl_helper[i] = g_pnl_helper[--g_pnl_nhelper];\n'
     '}\n'
     'static void pnl_helpers_say(char *out, size_t n, double secs) {   // for the 30 s line: what the helpers used since the last one\n'
     '    uint64_t sum = 0; long hz = sysconf(_SC_CLK_TCK);\n'
     '    for (int i = 0; i < g_pnl_nhelper; i++) { uint64_t c = pnl_task_cpu(g_pnl_helper[i].tid); if (c > g_pnl_helper[i].cpu) { sum += c - g_pnl_helper[i].cpu; g_pnl_helper[i].cpu = c; } }\n'
     '    snprintf(out, n, "; its %d helper threads used %.1f%% of one core", g_pnl_nhelper, hz > 0 && secs > 0 ? 100.0 * (double)sum / hz / secs : 0.0);\n'
     '}\n'
     '#endif\n'
     'static void *rt_thread(void *arg) {\n'),
    ("dm/peanuts/peanuts.c",
     '    pthread_setname_np(pthread_self(), "peanuts-tick");\n',
     '    pthread_setname_np(pthread_self(), "peanuts-tick");\n'
     '#ifdef PEANUTS_LINUX   // PNL (scripts/patch_upstream.py)\n'
     '    { extern int setpriority(int, unsigned, int);\n'
     '      const char *nv = getenv("PNL_COMPANION_NICE"); int nic = nv ? atoi(nv) : 10;\n'
     '      setpriority(0 /* PRIO_PROCESS */, (unsigned)gettid(), nic);\n'
     '      g_pnl_tick_tid = gettid();\n'
     '      if (!getenv("PNL_COMPANION_ANYCORE")) pnl_cores_start(nic);\n'
     '    }\n'
     '#endif\n'),
    ("dm/peanuts/peanuts.c",
     '        busy += d; if (d > longest) longest = d; ticks++; hidden += !shown;\n',
     '        busy += d; if (d > longest) longest = d; ticks++; hidden += !shown;\n'
     '#ifdef PEANUTS_LINUX\n'
     '        { static int64_t at, sum; static unsigned k; sum += d; k++; if (!at) at = t1; if (t1 - at >= 1000000000) { pnl_cores_tick(sum, k); at = t1; sum = 0; k = 0; } }   // PNL\n'
     '#endif\n'),
    ("dm/peanuts/peanuts.c",
     '            char rds[1600]; rt_read_stats(rds, sizeof rds, ticks);\n',
     '            char rds[1600]; rt_read_stats(rds, sizeof rds, ticks);\n'
     '#ifdef PEANUTS_LINUX\n'
     '            { size_t l = strlen(rds); pnl_helpers_say(rds + l, sizeof rds - l, (t1 - stat_at) / 1e9); }   // PNL\n'
     '#endif\n'),
    # A page of the game's memory outside the read cache handed out as a pointer: its page was just read (the validity check), so no two more system calls for it
    ("dm/peanuts/peanuts.c",
     '    if (plat_mem_read(addr, &b, 1) || plat_mem_read(addr + len - 1, &b, 1)) return NULL;',
     '    if (PNL_KREAD(addr, &b, 1) || PNL_KREAD(addr + len - 1, &b, 1)) return NULL;'),
    # The read cache's answer remembered per thread, in place of a lock and a search for each of Kirby's 18,000 reads a tick
    ("dm/peanuts/peanuts.c",
     'static int rt_range_has(uint64_t addr, size_t len) {   // [addr, addr+len) inside one cached readable range\n',
     '#ifdef PEANUTS_LINUX   // PNL (scripts/patch_upstream.py): the range, or the gap between two, of the thread\'s last question, good until the cache is read again\n'
     'static int rt_range_has(uint64_t addr, size_t len) {\n'
     '    static __thread struct { uint32_t gen; int has; uint64_t a, b; } last;\n'
     '    uint32_t gen = atomic_load_explicit(&g_pnl_rd_gen, memory_order_acquire);\n'
     '    if (last.gen != gen || addr < last.a || addr >= last.b) {\n'
     '        pthread_mutex_lock(&g_rd_mu);\n'
     '        int lo = 0, hi = g_nrd - 1, at = -1;\n'
     '        while (lo <= hi) { int mid = (lo + hi) / 2; if (g_rd[mid].a > addr) hi = mid - 1; else if (g_rd[mid].b <= addr) lo = mid + 1; else { at = mid; break; } }\n'
     '        last.has = at >= 0; last.a = at >= 0 ? g_rd[at].a : hi >= 0 ? g_rd[hi].b : 0; last.b = at >= 0 ? g_rd[at].b : lo < g_nrd ? g_rd[lo].a : UINT64_MAX;\n'
     '        last.gen = atomic_load_explicit(&g_pnl_rd_gen, memory_order_relaxed);\n'
     '        pthread_mutex_unlock(&g_rd_mu);\n'
     '    }\n'
     '    return last.has && len <= last.b - addr;\n'
     '}\n'
     '__attribute__((unused)) static int rt_range_has_locked(uint64_t addr, size_t len) {\n'
     '#else\n'
     'static int rt_range_has(uint64_t addr, size_t len) {   // [addr, addr+len) inside one cached readable range\n'
     '#endif\n'),
    ("dm/peanuts/peanuts.c",
     'static void rt_ranges_refresh(void) {\n',
     'static _Atomic uint32_t g_pnl_rd_gen = 1;   // PNL: counts the refreshes (rt_range_has)\n'
     'static void rt_ranges_refresh(void) {\n'),
    ("dm/peanuts/peanuts.c",
     'memcpy(g_rd, r, n * sizeof r[0]); g_nrd = n; pthread_mutex_unlock(&g_rd_mu);\n',
     'memcpy(g_rd, r, n * sizeof r[0]); g_nrd = n; atomic_fetch_add(&g_pnl_rd_gen, 1); pthread_mutex_unlock(&g_rd_mu);\n'),
    # Read-only texel buffers over GPU stores not yet done (storage buffers, not only storage texel buffers): in place, not the CPU's stale copy
    ("dm/gfx/vk_android/vka_draw.c",
     '    if (gw) tbuf_gw_note(sh, r, addr, bytes, path, (uint32_t)(o % al), al);\n',
     '    if (gw) tbuf_gw_note(sh, r, addr, bytes, path, (uint32_t)(o % al), al);\n#ifdef PEANUTS_LINUX   // PNL (scripts/patch_upstream.py): a read-only texel buffer the GPU wrote in work that is not done by any other means than a storage texel buffer\n    // (storage buffer stores: vka_tex_gw_read answers 0) was copied from the CPU\'s bytes all the same, which are older than those stores. FINAL FANTASY RESONANCE\'s\n    // particles on the Thor: exploding effects, a crash of its render thread after each battle, GPU hangs. Read in place (or for a dispatch, copied on the GPU) instead.\n    // PNL_TBUF_OPAQUE=0 turns it off\n    if (path == VKTB_CPU && !storage && bytes && VKA_ENV("PNL_TBUF_OPAQUE", 1) && !vka_tex_gw_read(addr, bytes, NULL)) {\n        int np = viewable ? VKTB_PLACE : run >= bytes && g_tbuf_disp ? VKTB_GPU : VKTB_CPU;\n        if (np != VKTB_CPU) { static _Atomic int nl; if (atomic_fetch_add(&nl, 1) < 16) VLOG("PNL tbuf: shader %016llx binding %u: the texel buffer at %#llx (%llu bytes) has GPU stores not done over it: read %s, not the CPU\'s stale copy",\n                                  (unsigned long long)sh->key, r->binding, (unsigned long long)addr, (unsigned long long)bytes, np == VKTB_PLACE ? "in place" : "through a copy made on the GPU");\n                              path = np; if (path == VKTB_PLACE && g_tbuf_disp) vka_disp_settle(g_cb); }\n    }\n#endif\n'),
    # Giving back placed memory: one mremap, not fresh zero pages and a copy (a window where the game saw zeros / lost writes)
    ("dm/gfx/vk_android/vka_mem.c",
     '    } else {\n        void *dst = sw_mmap_fixed(s.lo, n);\n        if (dst == MAP_FAILED) {\n',
     '#ifdef PEANUTS_LINUX   // PNL (scripts/patch_upstream.py): the copy moved over the range in one mremap, as the swap\'s design says (vka_mem.c\'s head): readers see the old\n    // pages or the new ones, never zeros. The sparse copy-back below maps fresh zero pages read-write over the range first and copies the bytes in after, so a game\n    // thread that had the freed pool\'s memory back meanwhile read zeros or had its writes overwritten (FINAL FANTASY RESONANCE after each battle: hundreds of\n    // give-backs, then its render thread followed a garbage pointer; shader keys hashed from half-copied code). Off by default (v1.3.55 lost the drawing of the world with it on the Thor): PNL_UNPLACE_REMAP=1 tries it\n    } else if (getenv("PNL_UNPLACE_REMAP") && mremap(t, n, n, MREMAP_MAYMOVE | MREMAP_FIXED, (void *)s.lo) == (void *)s.lo) {\n        plat_mem_name_guest((void *)s.lo, n);\n        { static _Atomic int nl; if (!atomic_fetch_add(&nl, 1)) VLOG("PNL: pool memory given back by moving its copy over the range in one mremap"); }\n#endif\n    } else {\n        void *dst = sw_mmap_fixed(s.lo, n);\n        if (dst == MAP_FAILED) {\n'),
    # Placed memory parked when its pool goes, given back later (a game that remakes pools over the same memory: no swap)
    ("dm/gfx/vk_android/vka_mem.c",
     'static void uncover(seglist *l, segvec *v) {\n    for (int j = 0; j < l->n; j++) { int k = sg_find(l->lo[j]); if (k >= 0 && g_sg[k].lo == l->lo[j] && --g_sg[k].refs <= 0) detach(k, v); }\n',
     '#ifdef PEANUTS_LINUX   // PNL (scripts/patch_upstream.py): segments no pool needs are parked (left placed, in the table with no references) and given back\n// oldest first once more than PNL_PARK_MB are parked (default 0, off: with 256 the text of FINAL FANTASY RESONANCE drew as blocks, its glyphs not uploaded again). FINAL FANTASY RESONANCE makes and finalizes pools all the time\n// (13,500 give-backs, 19 GB swapped in 5 minutes), mostly over the same memory again: cover() takes a parked segment back with a reference, no swap at all, and\n// fewer swaps run under the game\'s threads (its crashes came during them)\nstatic struct { uintptr_t lo; size_t n; } *g_park; static int g_npark, g_parkcap, g_park0; static size_t g_park_bytes; static long g_park_max = -1; static uint64_t g_park_n; uint64_t pnl_park_reused;\nstatic void park_reap(segvec *v) {\n    while (g_park0 < g_npark && g_park_bytes > (size_t)g_park_max) {\n        uintptr_t lo = g_park[g_park0].lo; g_park_bytes -= g_park[g_park0].n; g_park0++;\n        int k = sg_find(lo); if (k >= 0 && g_sg[k].lo == lo && g_sg[k].refs <= 0) detach(k, v);\n    }\n    if (g_park0 > 64 && g_park0 * 2 > g_npark) { memmove(g_park, g_park + g_park0, (size_t)(g_npark - g_park0) * sizeof *g_park); g_npark -= g_park0; g_park0 = 0; }\n}\nstatic int park(int k) {\n    if (g_park_max < 0) { const char *e = getenv("PNL_PARK_MB"); g_park_max = (e && *e ? atol(e) : 0) << 20; }\n    size_t n = g_sg[k].hi - g_sg[k].lo;\n    if (!g_park_max || g_sg[k].fd_alias || n > (size_t)g_park_max / 2 || (atomic_load(&g_nhole) && vkh_over(&g_hole, g_sg[k].lo, g_sg[k].hi))) return 0;\n    if (g_npark == g_parkcap) { int c = g_parkcap ? g_parkcap * 2 : 256; void *q = realloc(g_park, (size_t)c * sizeof *g_park); if (!q) return 0; g_park = q; g_parkcap = c; }\n    g_sg[k].refs = 0; g_park[g_npark].lo = g_sg[k].lo; g_park[g_npark++].n = n; g_park_bytes += n;\n    if (!(g_park_n++ % 4096)) VLOG("PNL: placed memory parked when its pool goes: %llu parked, %llu taken again by a new pool, %.1f MiB parked now (PNL_PARK_MB %ld)",\n                                 (unsigned long long)g_park_n, (unsigned long long)pnl_park_reused, g_park_bytes / 1048576.0, g_park_max >> 20);\n    return 1;\n}\nstatic void uncover(seglist *l, segvec *v) {\n    for (int j = 0; j < l->n; j++) { int k = sg_find(l->lo[j]); if (k >= 0 && g_sg[k].lo == l->lo[j] && --g_sg[k].refs <= 0 && !park(k)) detach(k, v); }\n    park_reap(v);\n#else\nstatic void uncover(seglist *l, segvec *v) {\n    for (int j = 0; j < l->n; j++) { int k = sg_find(l->lo[j]); if (k >= 0 && g_sg[k].lo == l->lo[j] && --g_sg[k].refs <= 0) detach(k, v); }\n#endif\n'),
    ("dm/gfx/vk_android/vka_mem.c",
     '            if (!sl_has(l, g_sg[k].lo)) { pthread_rwlock_wrlock(&g_rw); g_sg[k].refs++; pthread_rwlock_unlock(&g_rw); sl_add(l, g_sg[k].lo); }\n',
     '#ifdef PEANUTS_LINUX\n            { extern uint64_t pnl_park_reused; if (!sl_has(l, g_sg[k].lo) && g_sg[k].refs <= 0) pnl_park_reused++; }   // PNL: a parked segment taken again (above)\n#endif\n            if (!sl_has(l, g_sg[k].lo)) { pthread_rwlock_wrlock(&g_rw); g_sg[k].refs++; pthread_rwlock_unlock(&g_rw); sl_add(l, g_sg[k].lo); }\n'),
    # Giving back placed memory with no access until its bytes are in (no window of zeros / lost writes)
    ("dm/gfx/vk_android/vka_mem.c",
     'static void unplace(const seg_t *sp) {\n',
     '#ifdef PEANUTS_LINUX\n// PNL (scripts/patch_upstream.py): giving back without a window. The sparse copy-back maps fresh pages read-write over the range and copies the bytes in after:\n// meanwhile every thread sees zeros there and its writes are overwritten by the copy (the swap\'s fault hook waits only for faults). The longer a game runs, the more\n// give-backs, the more of its memory hit: shader code hashed half-copied ("not in the shader library" with new keys each run), particles and meshes exploding, crashes.\n// Here the bytes go into a memfd first and the memfd is mapped over the range in one mmap: a thread sees the old\n// mapping (the driver keeps the range reserved with no access: it waits in the swap fault hook) or the new one with every byte (/proc/self/mem refused writes on the Thor). PNL_UNPLACE_OPEN=1: as before. 0 = not done (the caller\'s way)\nstatic int pnl_unplace_hidden(uintptr_t lo, size_t n, const uint8_t *t, const uint64_t *nz, size_t nz_cnt) {\n    { extern _Atomic uint64_t pnl_watch_addr __attribute__((weak)); uint64_t wa = &pnl_watch_addr ? atomic_load(&pnl_watch_addr) : 0;\n      if (wa >= lo && wa < lo + n) { static _Atomic int nw; if (atomic_fetch_add(&nw, 1) < 8) VLOG(\"PNL: the watched shader code %#llx: its pool memory %#llx+%#zx is given back now (a remap: the watch stops seeing writes there)\", (unsigned long long)wa, (unsigned long long)lo, n); } }\n    static int off = -1; if (off < 0) off = getenv(\"PNL_UNPLACE_OPEN\") != NULL;\n    if (off) return 0;\n    int fd = memfd_create(\"pnl-guest\", MFD_CLOEXEC);\n    if (fd < 0) { static int nr; if (!nr++) VRED(\"PNL: giving back pool memory: memfd_create failed (%s): copied in after the map, as before\", strerror(errno)); return 0; }\n    if (ftruncate(fd, (off_t)n)) { close(fd); return 0; }\n    size_t np = n >> 12;\n#define PNL_NZ(i) (!nz || (nz[(i) >> 6] >> ((i) & 63) & 1))\n    for (size_t i = 0; nz_cnt && i < np;) {\n        if (!PNL_NZ(i)) { i++; continue; }\n        size_t j = i; while (j < np && PNL_NZ(j)) j++;\n        size_t len = (j - i) << 12, d = 0;\n        while (d < len) { ssize_t w = pwrite(fd, t + (i << 12) + d, len - d, (off_t)((i << 12) + d)); if (w <= 0) { close(fd); return 0; } d += (size_t)w; }\n        i = j;\n    }\n#undef PNL_NZ\n    long r = syscall(__NR_mmap, lo, n, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_FIXED, fd, 0);\n    close(fd);\n    if (r == -1 || r != (long)lo) { static int nr; if (!nr++) VRED(\"PNL: giving back pool memory: the map of its bytes failed (%s): copied in after the map, as before\", strerror(errno)); return 0; }\n    { static int nl; if (!nl++) VLOG(\"PNL: pool memory given back with its bytes in one map (memfd): no thread sees zeros or loses a write\"); }\n    return 1;\n}\n#endif\nstatic void unplace(const seg_t *sp) {\n'),
    ("dm/gfx/vk_android/vka_mem.c",
     '    } else {\n        void *dst = sw_mmap_fixed(s.lo, n);\n        if (dst == MAP_FAILED) {\n',
     '#ifdef PEANUTS_LINUX\n    } else if (pnl_unplace_hidden(s.lo, n, t, nz, nz_cnt)) {\n        munmap(t, n);\n#endif\n    } else {\n        void *dst = sw_mmap_fixed(s.lo, n);\n        if (dst == MAP_FAILED) {\n'),
    # A shader key the library lacks made again from the code as the GPU sees it (code written after SetShaders)
    ('dm/gfx/nvn/hle_nvn.c',
     'typedef struct { uint8_t key[6][8]; uint8_t ok; const prog_t *owner; } prog_keys_t;\n',
     "#ifdef PEANUTS_LINUX   // PNL: the key's hash state after the control section, and the code's place, so a key can be made again from the code (nvn_prog_rekey)\ntypedef struct { uint8_t key[6][8]; uint8_t ok; const prog_t *owner; plat_sha256_t pnl_ctx[6]; uint64_t pnl_code[6]; uint32_t pnl_ncode[6]; uint8_t pnl_ok; } prog_keys_t;\n#else\ntypedef struct { uint8_t key[6][8]; uint8_t ok; const prog_t *owner; } prog_keys_t;\n#endif\n"),
    ('dm/gfx/nvn/hle_nvn.c',
     "// PEANUTS: the Android replay notes what a shader's control section says it captures by transform feedback (vka_tf.c), where the shader's key is made: the section\n",
     '#ifdef PEANUTS_LINUX\n// PNL (scripts/patch_upstream.py): a shader\'s key is a hash of its control section and its code, made at SetShaders. A game that writes the code after SetShaders\n// (or has a GPU copy put it there) got a key from bytes that were not the shader\'s: "not in the shader library" with new keys every run, the draws skipped (models\n// that vanish). The hash state after the control section is kept, and a key the library lacks is made again from the code as the GPU will see it (vka_tex_gw_read:\n// guest memory with the GPU writes still to come over it) at the draw\n__attribute__((weak)) int vka_tex_gw_read(uint64_t addr, uint64_t n, void *out);\n__attribute__((weak)) void dm_gfx_ctl_env(const char *key, const char *val);\n_Atomic uint64_t pnl_watch_addr;   // PNL: the watched shader code (vka_mem.c says when its pool memory is given back)\nstatic void pnl_ctx_save(const NVNshaderData *sd, prog_keys_t *k, int i) {\n    uint32_t ncode = 0, nctl;\n    k->pnl_ok &= (uint8_t)~(1u << i);\n    if (!sd->control) return;\n    nvn_ctl_lens(sd->control, &nctl, &ncode);\n    if (!(sd->data && ncode && ncode < (1u << 24))) return;\n    plat_sha256_t hc; plat_sha256_init(&hc);\n    if (nvn2_ctl(sd->control)) { uint8_t ctl[NVN2_KEY_CTL]; memcpy(ctl, sd->control, NVN2_KEY_CTL); memset(ctl + 0x30, 0, 4); plat_sha256_update(&hc, ctl, NVN2_KEY_CTL); }\n    else if (DM_GAME_SHADER_KEY_SKIP_LEN && DM_GAME_SHADER_KEY_SKIP_OFF + DM_GAME_SHADER_KEY_SKIP_LEN <= nctl) {\n        uint8_t ctl[0x880]; memcpy(ctl, sd->control, nctl); memset(ctl + DM_GAME_SHADER_KEY_SKIP_OFF, 0, DM_GAME_SHADER_KEY_SKIP_LEN); plat_sha256_update(&hc, ctl, nctl);\n    } else plat_sha256_update(&hc, sd->control, nctl);\n    k->pnl_ctx[i] = hc; k->pnl_code[i] = sd->data; k->pnl_ncode[i] = ncode; k->pnl_ok |= (uint8_t)(1u << i);\n}\nint nvn_prog_rekey(const prog_t *p, unsigned st, uint8_t key[8]) {\n    if (st >= p->nstage || st >= 6) return 0;\n    prog_keys_t *k = pk_get(p, 0);\n    if (!k || !(k->pnl_ok >> st & 1)) return 0;\n    uint64_t a = k->pnl_code[st]; uint32_t n = k->pnl_ncode[st];\n    uint8_t *b = malloc(n); if (!b) return 0;\n    int got = vka_tex_gw_read && vka_tex_gw_read(a, n, b), via_gw = got;\n    if (!got && nvn_shader_code_readable(a, n)) { memcpy(b, (const void *)(uintptr_t)a, n); got = 1; }\n    if (!got) { free(b); return 0; }\n    int cpu_same = -1; size_t ndiff = 0, fdiff = 0;   // PNL: with GPU writes overlaid (via_gw), is the CPU copy still the shader the key was made from, and how many bytes differ\n    if (via_gw && nvn_shader_code_readable(a, n)) { const uint8_t *c = (const uint8_t *)(uintptr_t)a; for (size_t i = 0; i < n; i++) if (c[i] != b[i]) { if (!ndiff++) fdiff = i; }\n      plat_sha256_t h2 = k->pnl_ctx[st]; plat_sha256_update(&h2, c, n); uint8_t m2[32]; plat_sha256_final(m2, &h2); cpu_same = !memcmp(m2, k->key[st], 8); }\n    plat_sha256_t hc = k->pnl_ctx[st]; plat_sha256_update(&hc, b, n); free(b);\n    uint8_t md[32]; plat_sha256_final(md, &hc);\n    if (!memcmp(md, k->key[st], 8)) return 0;\n    { static _Atomic int nd; if (atomic_fetch_add(&nd, 1) < 32) fprintf(stderr, \"[dm] PNL: shader code %#llx (%u bytes) read %s: the CPU bytes %s; %zu bytes differ from the CPU bytes, the first at +%#zx\\n\", (unsigned long long)a, n,\n        via_gw ? \"with GPU writes still to come laid over it\" : \"from memory\", cpu_same < 0 ? \"not compared\" : cpu_same ? \"still give the old key (only the coming GPU writes changed it)\" : \"changed too\", ndiff, fdiff); }\n    { extern void pnl_gw_dump(uint64_t, uint64_t) __attribute__((weak)); static _Atomic int ng; { uint64_t z = 0; atomic_compare_exchange_strong(&pnl_watch_addr, &z, a); }   /* PNL: the first such code is watched: a give-back of its pool memory says so (vka_mem.c) */\n      if (pnl_gw_dump && atomic_fetch_add(&ng, 1) < 6) { extern void pnl_pev_dump(uint64_t, uint64_t); extern void pnl_trap_arm(uint64_t, uint64_t) __attribute__((weak)); if (pnl_trap_arm) pnl_trap_arm(a, a + n); fprintf(stderr, \"[dm] PNL: pools made and finalized over that shader code, newest first:\\n\"); pnl_pev_dump(a, a + n); fprintf(stderr, \"[dm] PNL: GPU writes recorded over that shader code:\\n\"); pnl_gw_dump(a, a + n); } }\n    { static _Atomic int armed; const char *w = getenv(\"PNL_WATCH_SHADER\");   // PNL: a write watch (probe.c DM_PROBE_WATCH, needs DM_DEVTOOLS=1) on this code, to name who writes it next\n      if (w && atoi(w) > 0 && dm_gfx_ctl_env && !atomic_exchange(&armed, 1)) { char wb[48]; snprintf(wb, sizeof wb, \"%llx+8\", (unsigned long long)a); dm_gfx_ctl_env(\"DM_PROBE_WATCH\", wb); atomic_store(&pnl_watch_addr, a);\n        fprintf(stderr, \"[dm] PNL: shader code at %#llx (%u bytes) changed after SetShaders: write watch asked for it\\n\", (unsigned long long)a, n); } }\n    memcpy(k->key[st], md, 8); memcpy(key, md, 8);\n    return 1;\n}\n#endif\n// PEANUTS: the Android replay notes what a shader\'s control section says it captures by transform feedback (vka_tf.c), where the shader\'s key is made: the section\n'),
    ('dm/gfx/nvn/hle_nvn.c',
     '        if (keys_hash(&sd[i], 1, k->key[i])) { k->ok |= (uint8_t)(1u << i); nvn_tf_ctl_note(k->key[i], sd[i].control); /* PEANUTS: transform feedback layout (above) */ }\n',
     '        if (keys_hash(&sd[i], 1, k->key[i])) { k->ok |= (uint8_t)(1u << i); nvn_tf_ctl_note(k->key[i], sd[i].control); /* PEANUTS: transform feedback layout (above) */ }\n#ifdef PEANUTS_LINUX\n        pnl_ctx_save(&sd[i], k, i);   // PNL: (nvn_prog_rekey)\n#endif\n'),
    ('dm/gfx/vk_android/vka_shader.c',
     "        const vka_shlib *L; const dmsh_vk_entry *en = lib_find(key, &L);   // PEANUTS: or a mod's library (lib_find)\n        if (!en) {\n            out->bad |= VKA_BAD_MISSING;\n",
     '        const vka_shlib *L; const dmsh_vk_entry *en = lib_find(key, &L);   // PEANUTS: or a mod\'s library (lib_find)\n#ifdef PEANUTS_LINUX   // PNL: a key the library lacks, made again from the code as the GPU will see it (hle_nvn.c nvn_prog_rekey); still missing: not kept, tried again at the next draw\n        if (!en) { extern int nvn_prog_rekey(const prog_t *, unsigned, uint8_t *); uint8_t md2[8];\n            if (nvn_prog_rekey(p, i, md2)) { uint64_t k2 = vka_shlib_key(md2); const dmsh_vk_entry *e2 = lib_find(k2, &L);\n                static _Atomic int nk; if (atomic_fetch_add(&nk, 1) < 16) VLOG("PNL: program serial %llu stage %u: its code changed after SetShaders: key %016llx -> %016llx (%s)", (unsigned long long)p->serial, i, (unsigned long long)key, (unsigned long long)k2, e2 ? "in the library" : "not in it either");\n                key = k2; en = e2; }\n            if (!en) pnl_miss = 1; }\n#endif\n        if (!en) {\n            out->bad |= VKA_BAD_MISSING;\n'),
    ('dm/gfx/vk_android/vka_shader.c',
     '    for (unsigned i = 0; i < p->nstage && i < 6; i++) {   // (a program has at most 6 shaders: hle_nvn.c nvnProgramSetShaders)\n        uint8_t md[8];\n',
     '#ifdef PEANUTS_LINUX\n    int pnl_miss = 0;\n#endif\n    for (unsigned i = 0; i < p->nstage && i < 6; i++) {   // (a program has at most 6 shaders: hle_nvn.c nvnProgramSetShaders)\n        uint8_t md[8];\n'),
    ('dm/gfx/vk_android/vka_shader.c',
     "    vka_prog_put(p->serial, out);\n    return 1;\n}\n// A task / mesh shader's base words",
     "#ifdef PEANUTS_LINUX\n    if (!pnl_miss)\n#endif\n    vka_prog_put(p->serial, out);\n    return 1;\n}\n// A task / mesh shader's base words"),
    # No CPU-cached host-visible memory at all with DM_VK_GUEST_UNCACHED=1 (staging and readback too)
    ("dm/gfx/vk_android/vka_dev.c",
     'uint32_t vka_mem_type(uint32_t bits, VkMemoryPropertyFlags want, VkMemoryPropertyFlags avoid) {\n    for (uint32_t i = 0; i < V.memp.memoryTypeCount; i++)\n',
     'uint32_t vka_mem_type(uint32_t bits, VkMemoryPropertyFlags want, VkMemoryPropertyFlags avoid) {\n#ifdef PEANUTS_LINUX   // PNL (scripts/patch_upstream.py): with DM_VK_GUEST_UNCACHED=1 (the Linux default) no CPU-cached host-visible type at all: on the Thor\n    // (mainline msm + Turnip) the cached "coherent" type is not coherent. The guest pools were moved off it, but the staging blocks (the copies of the CPU\'s texel\n    // buffers, uniforms, expanded indices, instance tables) and the readback buffers still took it: what the CPU wrote reached the GPU stale (text and sprites\n    // scrambled, models spiking and flickering, in every game). Asked for HOST_CACHED: none, so every caller takes its fallback without it\n    { static int unc = -1; if (unc < 0) { const char *e = getenv("DM_VK_GUEST_UNCACHED"); unc = e && atoi(e) && !getenv("PNL_STAGING_CACHED"); }\n      if (unc && (want & VK_MEMORY_PROPERTY_HOST_CACHED_BIT)) return UINT32_MAX;\n      if (unc && (want & VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT)) avoid |= VK_MEMORY_PROPERTY_HOST_CACHED_BIT; }\n#endif\n    for (uint32_t i = 0; i < V.memp.memoryTypeCount; i++)\n'),
    # (the bounds' declaration first)
    ("dm/host/hle_svc.c",
     'static void map_add(uint64_t b, uint64_t n, uint64_t src, uint32_t st) {   // caller holds g_map_lock\n',
     "#ifdef PEANUTS_LINUX\nstatic _Atomic uint64_t g_pnl_src_lo = UINT64_MAX, g_pnl_src_hi;   // PNL: the live MapMemory sources' bounds (dm_map_source_freed)\n#endif\nstatic void map_add(uint64_t b, uint64_t n, uint64_t src, uint32_t st) {   // caller holds g_map_lock\n"),
    # A thread stack's MapMemory source freed before its UnmapMemory: nothing copied back (glibc reuses the block at once)
    # PNL: freed Unreal heap blocks held back before glibc scrambles them (use-after-free reads by the game); no moving glibc realloc
    ('dm/host/hle_uemalloc.c',
     'static void release(void *p) { if (p) { check_freed(p, "freed"); used(-(int64_t)plat_malloc_size(p)); plat_zone_free(g_zone, p); } }\n',
     '#ifdef PEANUTS_LINUX\n// PNL (scripts/patch_upstream.py): freed blocks are held back a while before they go to glibc. glibc\'s free writes a mangled list pointer and a random key over the\n// first 16 bytes of a small block at once (tcache safe-linking); Android\'s Scudo (where Peanuts is made) leaves a freed block\'s bytes alone, and the Switch\'s own\n// allocator puts valid pointers there. Unreal reads objects that another thread has just freed (FINAL FANTASY RESONANCE\'s render thread, main+0x164d8fc: its pointer\n// was the tcache word, e.g. 0xfffdbe0cb = the block\'s address >> 12, beside the tcache key; null + 0x104 the crash, again and again, and garbage list sizes), so on\n// Linux those reads met a scrambled block. Now a freed block keeps its bytes for PNL_UE_QUARANTINE_MS (default 3000; 0 = free at once), at most PNL_UE_QUARANTINE_MB held (default 1024; 512 let shader code and vertex data be reused under the game during loads)\n#include <pthread.h>\n#include <time.h>\nvoid dm_map_source_freed(uint64_t addr, uint64_t size);\ntypedef struct { void *p; size_t z; uint64_t t; } pnl_q_ent;\n#define PNL_QCAP (1u << 23)   /* 8M blocks (192 MB of address space, touched as used) */\nstatic pnl_q_ent *g_pnlq; static uint32_t g_pnlq_h, g_pnlq_t; static size_t g_pnlq_bytes; static pthread_mutex_t g_pnlq_mu = PTHREAD_MUTEX_INITIALIZER;\nstatic uint64_t pnl_q_ms(void) { static int v = -1; if (v < 0) { const char *e = getenv("PNL_UE_QUARANTINE_MS"); v = e ? atoi(e) : 3000; if (v < 0) v = 0; } return (uint64_t)v; }\nstatic uint64_t g_pnlq_forced, g_pnlq_forced_n, g_pnlq_minage = UINT64_MAX, g_pnlq_logt; static size_t g_pnlq_peak;\nstatic size_t pnl_q_cap(void) { static long v = -1; if (v < 0) { const char *e = getenv("PNL_UE_QUARANTINE_MB"); v = e && atol(e) > 0 ? atol(e) : 1024; } return (size_t)v << 20; }\nstatic uint64_t pnl_now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC_COARSE, &t); return (uint64_t)t.tv_sec * 1000u + (uint64_t)t.tv_nsec / 1000000u; }\nstatic void pnl_quarantine(void *p, size_t z) {\n    uint64_t ms = pnl_q_ms();\n    if (!ms) { plat_zone_free(g_zone, p); return; }\n    void *out[64]; int no = 0; uint64_t now = pnl_now_ms();\n    pthread_mutex_lock(&g_pnlq_mu);\n    if (!g_pnlq) {\n        g_pnlq = calloc(PNL_QCAP, sizeof *g_pnlq);\n        if (!g_pnlq) { pthread_mutex_unlock(&g_pnlq_mu); plat_zone_free(g_zone, p); return; }\n        LOG("PNL: Unreal heap: freed blocks keep their bytes for %llu ms before glibc reuses them (PNL_UE_QUARANTINE_MS)", (unsigned long long)ms);\n    }\n    if (g_pnlq_t - g_pnlq_h == PNL_QCAP) { pnl_q_ent *e = &g_pnlq[g_pnlq_h & (PNL_QCAP - 1)]; g_pnlq_forced++; g_pnlq_forced_n++; if (now - e->t < g_pnlq_minage) g_pnlq_minage = now - e->t; out[no++] = e->p; g_pnlq_bytes -= e->z; g_pnlq_h++; }\n    g_pnlq[g_pnlq_t & (PNL_QCAP - 1)] = (pnl_q_ent){p, z, now}; g_pnlq_t++; g_pnlq_bytes += z; if (g_pnlq_bytes > g_pnlq_peak) g_pnlq_peak = g_pnlq_bytes;\n    while (no < 64 && g_pnlq_h != g_pnlq_t) {\n        pnl_q_ent *e = &g_pnlq[g_pnlq_h & (PNL_QCAP - 1)];\n        if (now - e->t < ms && g_pnlq_bytes <= pnl_q_cap()) break;\n        if (now - e->t < ms) { g_pnlq_forced++; if (now - e->t < g_pnlq_minage) g_pnlq_minage = now - e->t; }\n        out[no++] = e->p; g_pnlq_bytes -= e->z; g_pnlq_h++;\n    }\n    if (now - g_pnlq_logt >= 60000) {\n        if (g_pnlq_logt) LOG("PNL: Unreal heap quarantine: %.0f MiB held (cap %zu MiB, PNL_UE_QUARANTINE_MB), %llu blocks let go early by the cap in the last minute (%llu of them by the count, the youngest %llu ms old), at most %.0f MiB held",\n                             g_pnlq_bytes / 1048576.0, pnl_q_cap() >> 20, (unsigned long long)g_pnlq_forced, (unsigned long long)g_pnlq_forced_n, (unsigned long long)(g_pnlq_forced ? g_pnlq_minage : 0), g_pnlq_peak / 1048576.0);\n        g_pnlq_logt = now; g_pnlq_forced = g_pnlq_forced_n = 0; g_pnlq_minage = UINT64_MAX; g_pnlq_peak = g_pnlq_bytes;\n    }\n    pthread_mutex_unlock(&g_pnlq_mu);\n    for (int i = 0; i < no; i++) plat_zone_free(g_zone, out[i]);\n}\nstatic void release(void *p) { if (p) { check_freed(p, "freed"); size_t z = plat_malloc_size(p); dm_map_source_freed((uint64_t)(uintptr_t)p, z); used(-(int64_t)z); pnl_quarantine(p, z); } }\n#else\nstatic void release(void *p) { if (p) { check_freed(p, "freed"); used(-(int64_t)plat_malloc_size(p)); plat_zone_free(g_zone, p); } }\n#endif\n'),
    ('dm/host/hle_uemalloc.c',
     '    if (a == 16) { void *q = plat_zone_realloc(g_zone, p, malloc16_size(n)); if (q) used((int64_t)plat_malloc_size(q) - (int64_t)old); return q; }   // PEANUTS(upstream-candidate): #455\n',
     '#ifdef PEANUTS_LINUX   // PNL: no glibc realloc: a block it moves is freed at once (scrambled, see release); grown or much shrunk, a new block and the old one held back\n    if (a == 16) { size_t want = malloc16_size(n); if (old >= want && want >= old / 2) return p;\n        void *q = alloc(n, a); if (!q) return NULL; memcpy(q, p, old < n ? old : n); release(p); return q; }\n#else\n    if (a == 16) { void *q = plat_zone_realloc(g_zone, p, malloc16_size(n)); if (q) used((int64_t)plat_malloc_size(q) - (int64_t)old); return q; }   // PEANUTS(upstream-candidate): #455\n#endif\n'),
    ('dm/host/hle_svc.c',
     "// Diagnostic (hle_uemalloc.c, DM_UE_FREE_CHECK): [addr, addr+size) overlaps the source of a live MapMemory (a moved thread stack); its source's base and size in *s, *n\n",
     '#ifdef PEANUTS_LINUX\n// PNL (scripts/patch_upstream.py): the SDK moves a new thread\'s stack from the Unreal heap into the stack region (MapMemory) and back at its end (UnmapMemory copies\n// it over the source). A game that frees the source block before that (FINAL FANTASY RESONANCE\'s movie and loader threads) had the old stack written over memory\n// the heap had given to something else: glibc hands a freed block out again at once (Android\'s Scudo seldom does), and the game followed garbage pointers in its\n// render thread after cutscenes and battles, more the longer it ran. Ranges freed under a live mapping are noted, and their UnmapMemory copies nothing back\nstatic struct { uint64_t lo, hi; } g_pnl_freed[128]; static int g_pnl_nfreed;\nvoid dm_map_source_freed(uint64_t addr, uint64_t size) {\n    if (!size || addr + size <= atomic_load_explicit(&g_pnl_src_lo, memory_order_relaxed) || addr >= atomic_load_explicit(&g_pnl_src_hi, memory_order_relaxed)) return;\n    pthread_mutex_lock(&g_map_lock);\n    for (int i = 0; i < g_nmap; ++i)\n        if (g_map[i].state == 0x0B && addr < g_map[i].src + g_map[i].size && g_map[i].src < addr + size) {\n            if (g_pnl_nfreed < 128) { g_pnl_freed[g_pnl_nfreed].lo = addr; g_pnl_freed[g_pnl_nfreed].hi = addr + size; g_pnl_nfreed++; }\n            static _Atomic int nl; if (atomic_fetch_add(&nl, 1) < 16)\n                LOG("PNL: heap block %#llx +%#llx freed while it is the source of MapMemory %#llx +%#llx: its UnmapMemory will not copy back over it", (unsigned long long)addr, (unsigned long long)size, (unsigned long long)g_map[i].src, (unsigned long long)g_map[i].size);\n            break;\n        }\n    pthread_mutex_unlock(&g_map_lock);\n}\nstatic int pnl_src_freed(uint64_t src, uint64_t size) {   // g_map_lock held: the records over it go\n    int hit = 0;\n    for (int j = 0; j < g_pnl_nfreed;) if (src < g_pnl_freed[j].hi && g_pnl_freed[j].lo < src + size) { hit = 1; g_pnl_freed[j] = g_pnl_freed[--g_pnl_nfreed]; } else j++;\n    return hit;\n}\n#endif\n// Diagnostic (hle_uemalloc.c, DM_UE_FREE_CHECK): [addr, addr+size) overlaps the source of a live MapMemory (a moved thread stack); its source\'s base and size in *s, *n\n'),
    ('dm/host/hle_svc.c',
     '    g_map[g_nmap++] = (typeof(g_map[0])){b, n, src, st};\n',
     '    g_map[g_nmap++] = (typeof(g_map[0])){b, n, src, st};\n#ifdef PEANUTS_LINUX\n    if (st == 0x0B) { if (src < atomic_load(&g_pnl_src_lo)) atomic_store(&g_pnl_src_lo, src); if (src + n > atomic_load(&g_pnl_src_hi)) atomic_store(&g_pnl_src_hi, src + n); }   // PNL (dm_map_source_freed)\n#endif\n'),
    ('dm/host/hle_svc.c',
     '        dm_guest_write_prepare((void *)src, size);\n        memcpy((void *)src, (void *)dst, size);\n        map_del(k - 1);\n',
     '#ifdef PEANUTS_LINUX\n        if (pnl_src_freed(src, size)) { static _Atomic int nl; if (atomic_fetch_add(&nl, 1) < 16) LOG("PNL: UnmapMemory %#llx -> %#llx +%#llx: its source was freed meanwhile: nothing copied back", (unsigned long long)dst, (unsigned long long)src, (unsigned long long)size); }\n        else\n#endif\n        { dm_guest_write_prepare((void *)src, size);\n        memcpy((void *)src, (void *)dst, size); }\n        map_del(k - 1);\n'),
    ('dm/gfx/vk_android/vka_tex.c',
     'static void gw_add(int kind, uint64_t dst, uint64_t n, uint64_t src, uint32_t value, const void *data) {\n    if (kind != GW_UPDATE)',
     '#ifdef PEANUTS_LINUX\n// PNL (scripts/patch_upstream.py): the last 16384 writes into guest memory that the replay recorded for the GPU (copies, fills, updates, storage buffer and texel buffer\n// stores), with the frame and the caller, so a crash over game data in GPU-visible memory can name the GPU writes that landed near it (crash.c, pnl_gw_dump)\n#include <dlfcn.h>\ntypedef struct { uint64_t dst, n, frame, src; const void *ra; uint32_t value; uint8_t kind; } pnl_gwr;\n#define PNL_GWR 16384\nstatic pnl_gwr g_pnl_gwr[PNL_GWR]; static _Atomic uint64_t g_pnl_gwn;\nuint64_t vka_frame(void);\nstatic void pnl_gwr_note(int kind, uint64_t dst, uint64_t n, uint64_t src, uint32_t value, const void *ra) {\n    uint64_t i = atomic_fetch_add_explicit(&g_pnl_gwn, 1, memory_order_relaxed); pnl_gwr *e = &g_pnl_gwr[i % PNL_GWR];\n    e->dst = dst; e->n = n; e->src = src; e->value = value; e->kind = (uint8_t)kind; e->ra = ra; e->frame = vka_frame();\n}\nvoid pnl_gw_dump(uint64_t lo, uint64_t hi) {\n    static const char *kn[] = {"copy", "fill", "update", "store"};\n    uint64_t t = atomic_load(&g_pnl_gwn); int shown = 0;\n    fprintf(stderr, "[dm]   (the replay is at frame %llu)\\n", (unsigned long long)vka_frame());\n    for (uint64_t k = 0; k < PNL_GWR && k < t && shown < 40; k++) {\n        pnl_gwr *e = &g_pnl_gwr[(t - 1 - k) % PNL_GWR];\n        if (!(e->dst < hi && e->dst + e->n > lo)) continue;\n        char sb[48] = ""; if (e->kind == 0) snprintf(sb, sizeof sb, " source %#llx", (unsigned long long)e->src);\n        Dl_info di; long off = dladdr(e->ra, &di) && di.dli_fbase ? (long)((const char *)e->ra - (const char *)di.dli_fbase) : 0;\n        fprintf(stderr, "[dm]   write #%llu frame %llu %s%s %#llx +%#llx (from +%#lx)%s\\n", (unsigned long long)(t - 1 - k), (unsigned long long)e->frame, kn[e->kind & 3],\n                e->kind == 3 && e->value == 1 ? " (texel buffer)" : "", (unsigned long long)e->dst, (unsigned long long)e->n, off, sb);\n        shown++;\n    }\n    if (!shown) fprintf(stderr, "[dm]   none in the last %d\\n", PNL_GWR);\n}\n#endif\nstatic void gw_add(int kind, uint64_t dst, uint64_t n, uint64_t src, uint32_t value, const void *data) {\n#ifdef PEANUTS_LINUX\n    pnl_gwr_note(kind, dst, n, src, value, __builtin_return_address(0));\n#endif\n    if (kind != GW_UPDATE)'),
    ('dm/host/crash.c',
     '    for (int i = 0; i < 29; i++) fprintf(stderr, "x%d=%#llx%s", i, (unsigned long long)PLAT_UC_X(uc, i), i % 6 == 5 ? "\\n" : " ");\n    fprintf(stderr, "\\n");\n',
     '    for (int i = 0; i < 29; i++) fprintf(stderr, "x%d=%#llx%s", i, (unsigned long long)PLAT_UC_X(uc, i), i % 6 == 5 ? "\\n" : " ");\n    fprintf(stderr, "\\n");\n#ifdef PEANUTS_LINUX   // PNL: registers that hold an address in the guest block: the GPU writes the replay recorded within 1 MiB of it (vka_tex.c pnl_gw_dump)\n    {   extern void pnl_gw_dump(uint64_t lo, uint64_t hi) __attribute__((weak));\n        if (pnl_gw_dump) { uint64_t done[8]; int nd = 0;\n            for (int i = 0; i < 29; i++) { uint64_t a = PLAT_UC_X(uc, i), k = a >> 21; int seen = 0;\n                if (a < 0x4000000000ull || a >= 0x4140000000ull) continue;\n                for (int j = 0; j < nd; j++) if (done[j] == k) seen = 1;\n                if (seen || nd == 8) continue; done[nd++] = k;\n                fprintf(stderr, "[dm] PNL: GPU writes recorded near x%d=%#llx, newest first:\\n", i, (unsigned long long)a);\n                pnl_gw_dump(a - 0x100000, a + 0x100000);\n                {   extern void pnl_swap_dump(uint64_t lo, uint64_t hi) __attribute__((weak));   // the pool memory swaps over it (vka_mem.c)\n                    if (pnl_swap_dump) { fprintf(stderr, "[dm] PNL: pool memory swaps over x%d=%#llx, newest first:\\n", i, (unsigned long long)a); pnl_swap_dump(a, a + 1); } } } } }\n    pnl_mem_line("at the crash");\n    {   // PNL: the code around pc and lr (to disassemble the game\'s crashing function), and the memory each guest-block register points at\n        uint64_t at[2] = {PLAT_UC_PC(uc), PLAT_UC_LR(uc)}; const char *nm[2] = {"pc", "lr"};\n        for (int j = 0; j < 2; j++) { uint32_t w[96]; uint64_t base = (at[j] & ~3ull) - (j ? 0x80 : 0x140);\n            if (plat_mem_read(base, w, sizeof w)) continue;\n            fprintf(stderr, "[dm] PNL: code at %s-%#x:", nm[j], j ? 0x80 : 0x140);\n            for (int i = 0; i < 96; i++) fprintf(stderr, "%s%08x", i % 16 ? " " : "\\n[dm]   ", w[i]);\n            fprintf(stderr, "\\n"); }\n        for (int i = 0; i < 29; i++) { uint64_t a = PLAT_UC_X(uc, i), v[32];\n            if (a < 0x4000000000ull || a >= 0x4140000000ull || (plat_mem_read(a, v, sizeof v) && pnl_pipe_read(a, v, sizeof v))) continue;\n            fprintf(stderr, "[dm] PNL: 256 bytes at x%d=%#llx:", i, (unsigned long long)a);\n            for (int k = 0; k < 32; k++) fprintf(stderr, "%s%llx", k % 8 ? " " : "\\n[dm]   ", (unsigned long long)v[k]);\n            fprintf(stderr, "\\n"); } }\n#endif\n'),
    ('dm/host/hle_uemalloc.c',
     'static plat_zone_t *g_zone;\n',
     "static plat_zone_t *g_zone;\n#ifdef PEANUTS_LINUX\n// PNL (scripts/patch_upstream.py): each Unreal block sits after a header of its own (16 bytes, or its alignment), so glibc's free writes its free-list words (tcache\n// next and key) into the header, not into the block. Android's Scudo keeps its chunk header before the block in the same way and leaves a freed block's bytes alone;\n// FINAL FANTASY RESONANCE's render thread reads objects other threads have freed (main+0x164d8fc: null + 0x104, a heap object whose first word was glibc's tcache\n// word), which on glibc met the free-list words in the block. The header's last word holds its size, read before the block is freed\n#include <malloc.h>\nstatic void *pnl_hz_alloc(size_t a, size_t n) {\n    if (n >= 0x10000 && a < 0x10000) a = 0x10000;   // as nxnative\'s newer hle_uemalloc.c: Unreal\'s own allocator gives blocks of 64 KiB and more a 64 KiB-aligned base, and code masks an interior pointer to it (Wwise there)\n    size_t h = a < 16 ? 16 : a; void *b = NULL;\n    if (h == 16) b = malloc(n + 16); else if (posix_memalign(&b, h, n + h)) b = NULL;\n    if (!b) return NULL;\n    uint8_t *p = (uint8_t *)b + h; ((uint64_t *)p)[-1] = h; return p;\n}\nstatic void *pnl_hz_base(const void *p) { return (uint8_t *)p - ((const uint64_t *)p)[-1]; }\nstatic size_t pnl_hz_size(const void *p) { return malloc_usable_size(pnl_hz_base(p)) - ((const uint64_t *)p)[-1]; }\nstatic void pnl_hz_free(void *p) { free(pnl_hz_base(p)); }\n#define plat_zone_malloc(z, n) ((void)(z), pnl_hz_alloc(16, (n)))\n#define plat_zone_memalign(z, a, n) ((void)(z), pnl_hz_alloc((a), (n)))\n#define plat_zone_free(z, p) ((void)(z), pnl_hz_free(p))\n#define plat_malloc_size(p) pnl_hz_size(p)\n#endif\n"),
    ('dm/host/crash.c', 'static void on_crash(int sig, siginfo_t *si, void *uc_) {\n', '#ifdef PEANUTS_LINUX\n// PNL (scripts/patch_upstream.py): FINAL FANTASY RESONANCE 1.0.1 (main 84e182f72ee1da4f) renders an object the game has already freed: its render thread loads a field of an\n// array element whose array pointer is now null (main+0x164d8fc, ldr w10, [x9, #0x5c], x9 = null + 0x38 * index; the crash at 0x104 / 0xa8 + 0x5c, again after the heap fixes).\n// A fault there is taken as the field reading 0, which the next instruction (cbz w10) treats as an element with nothing to draw: the element is skipped, the frame goes on\n// PNL_TRAP_SHADER=1 (diagnostic): the pages of shader code that changed after SetShaders are made read-only (hle_nvn.c nvn_prog_rekey), and the next write there is logged\n// with the writer\'s pc, lr, registers and frame chain (the game\'s code or the host\'s), then the pages are made writable again and the write goes on. Up to 12 writes\nstatic _Atomic uint64_t g_pnl_trap_lo, g_pnl_trap_hi; static _Atomic int g_pnl_trap_n;\nvoid pnl_trap_arm(uint64_t lo, uint64_t hi) {\n    static int on = -1; if (on < 0) { const char *e = getenv("PNL_TRAP_SHADER"); on = e && atoi(e) > 0; }\n    if (!on || atomic_load(&g_pnl_trap_n) >= 12 || atomic_load(&g_pnl_trap_hi)) return;\n    uint64_t a = lo & ~4095ull, b = (hi + 4095) & ~4095ull;\n    atomic_store(&g_pnl_trap_lo, a); atomic_store(&g_pnl_trap_hi, b);\n    if (mprotect((void *)(uintptr_t)a, b - a, PROT_READ)) { atomic_store(&g_pnl_trap_hi, 0); fprintf(stderr, "[dm] PNL trap: could not protect %#llx+%#llx\\n", (unsigned long long)a, (unsigned long long)(b - a)); return; }\n    fprintf(stderr, "[dm] PNL trap: shader code pages %#llx+%#llx made read-only: the next write there is logged\\n", (unsigned long long)a, (unsigned long long)(b - a));\n}\nstatic int pnl_trap_fault(siginfo_t *si, ucontext_t *uc, int is_write) {\n    uint64_t a = (uint64_t)(uintptr_t)si->si_addr, lo = atomic_load(&g_pnl_trap_lo), hi = atomic_load(&g_pnl_trap_hi);\n    if (!hi || a < lo || a >= hi || !is_write) return 0;\n    int k = atomic_fetch_add(&g_pnl_trap_n, 1) + 1;\n    fprintf(stderr, "[dm] PNL trap #%d: a write to shader code at %#llx (+%#llx in the trapped pages) by", k, (unsigned long long)a, (unsigned long long)(a - lo));\n    crash_off("pc", PLAT_UC_PC(uc)); crash_off("lr", PLAT_UC_LR(uc)); fprintf(stderr, "\\n[dm]  ");\n    for (int i = 0; i < 9; i++) { fprintf(stderr, " x%d=%#llx", i, (unsigned long long)PLAT_UC_X(uc, i)); }\n    fprintf(stderr, "\\n"); dm_backtrace(PLAT_UC_FP(uc));\n    { uint64_t sp = PLAT_UC_SP(uc), w[48]; if (!plat_mem_read(sp, w, sizeof w)) { fprintf(stderr, "[dm]   stack scan:"); for (int i = 0; i < 48; i++) { module_t *m = module_of((void *)(uintptr_t)w[i]); if (m) crash_off("", w[i]); } fprintf(stderr, "\\n"); } }\n    mprotect((void *)(uintptr_t)lo, hi - lo, PROT_READ | PROT_WRITE); atomic_store(&g_pnl_trap_hi, 0);\n    return 1;\n}\nstatic _Atomic unsigned g_pnl_skips;\nstatic int pnl_skip_fault(siginfo_t *si, ucontext_t *uc) {\n    static module_t *mm; static int st;   // 1 the build matches, -1 not\n    if (!st) { st = -1; for (int i = 0; i < g_nmod; i++) if (!strcmp(g_mod[i].name, "main")) { if (!strncmp(g_mod[i].build_id, "84e182f72ee1da4f", 16) || !strncmp(g_mod[i].build_id, "84E182F72EE1DA4F", 16)) { mm = &g_mod[i]; st = 1; } break; } }\n    if (st != 1 || (uint64_t)(uintptr_t)si->si_addr >= 0x10000) return 0;\n    uint64_t pc = PLAT_UC_PC(uc), base = (uint64_t)(uintptr_t)mm->base;\n    if (pc == base + 0x165157c) {   // the same freed objects, a second place: main+0x1651540 (a leaf, no frame) fills one instance record at x2 from the object at x0, whose array\n        // pointer [x0] is now null (umaddl x12, w9, #0x38, x8; ldr d5, [x12, #0x28]: the crash at null + 0x98). The record (the caller\'s stride, [x21 + 0x1c8]) is zeroed and\n        // the leaf returns to its caller (main+0x165170c), which goes on with the next object: this object is drawn as nothing for that frame\n        uint64_t out = PLAT_UC_X(uc, 2), x21 = PLAT_UC_X(uc, 21); uint32_t st = 0; uint8_t tmp[0x400];\n        if (!plat_mem_read(x21 + 0x1c8, &st, sizeof st) && st && st <= sizeof tmp && !plat_mem_read(out, tmp, st)) memset((void *)(uintptr_t)out, 0, st);\n        PLAT_UC_PC(uc) = PLAT_UC_LR(uc);\n        static _Atomic unsigned n2; if (atomic_fetch_add(&n2, 1) == 0) { static const char m[] = "[dm] PNL: FINAL FANTASY RESONANCE: the render thread met a freed object at main+0x165157c: skipped (the first of these; not a crash)\\n"; ssize_t r = write(2, m, sizeof m - 1); (void)r; }\n        return 1;\n    }\n    if (pc != base + 0x164d8fc) return 0;\n    PLAT_UC_X(uc, 10) = 0; PLAT_UC_PC(uc) = pc + 4;\n    if (atomic_fetch_add(&g_pnl_skips, 1) == 0) { static const char m[] = "[dm] PNL: FINAL FANTASY RESONANCE: the render thread met a freed object at main+0x164d8fc: skipped (the first of these; not a crash)\\n"; ssize_t r = write(2, m, sizeof m - 1); (void)r; }\n    return 1;\n}\n#endif\nstatic void on_crash(int sig, siginfo_t *si, void *uc_) {\n'),
    ('dm/host/crash.c', '        int is_write = (int)((PLAT_UC_ESR(uc) >> 6) & 1);   // The WnR bit of ESR\n        for (int i = 0; i < g_nfault_hook; i++)', '        int is_write = (int)((PLAT_UC_ESR(uc) >> 6) & 1);   // The WnR bit of ESR\n#ifdef PEANUTS_LINUX\n        if (sig == SIGSEGV && pnl_skip_fault(si, uc)) return;\n        if (sig == SIGSEGV && pnl_trap_fault(si, uc, is_write)) return;\n#endif\n        for (int i = 0; i < g_nfault_hook; i++)'),
    ('dm/gfx/nvn/hle_nvn.c', 'NVN(nvnMemoryPoolInitialize, NVNboolean, NVNmemoryPool *p, const NVNmemoryPoolBuilder *b) {\n    const pool_builder_t *s = (const pool_builder_t *)b; pool_t *o = (pool_t *)p;\n', '#ifdef PEANUTS_LINUX\n// PNL (scripts/patch_upstream.py): the last 8192 pool initializations and finalizations, so code that changed after SetShaders can be told apart: its pool finalized and a\n// new one made over its memory (the game moved on), or a pool over it still live while other data lands there (two allocations over one range)\ntypedef struct { uint64_t mem, size, t_us, frame; uint32_t flags; uint8_t fin; } pnl_pev;\n#define PNL_PEV 8192\nstatic pnl_pev g_pnl_pev[PNL_PEV]; static _Atomic uint64_t g_pnl_pevn;\nuint64_t vka_frame(void) __attribute__((weak));\nstatic void pnl_pev_note(const pool_t *o, int fin) {\n    if (!o->mem) return;\n    uint64_t i = atomic_fetch_add_explicit(&g_pnl_pevn, 1, memory_order_relaxed); pnl_pev *e = &g_pnl_pev[i % PNL_PEV];\n    struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts);\n    e->mem = (uint64_t)(uintptr_t)o->mem; e->size = o->size; e->flags = o->flags; e->fin = (uint8_t)fin; e->t_us = (uint64_t)ts.tv_sec * 1000000 + ts.tv_nsec / 1000; e->frame = vka_frame ? vka_frame() : 0;\n}\nvoid pnl_pev_dump(uint64_t lo, uint64_t hi) {\n    uint64_t t = atomic_load(&g_pnl_pevn), now; int shown = 0; struct timespec ts; clock_gettime(CLOCK_MONOTONIC, &ts); now = (uint64_t)ts.tv_sec * 1000000 + ts.tv_nsec / 1000;\n    for (uint64_t k = 0; k < PNL_PEV && k < t && shown < 24; k++) {\n        pnl_pev *e = &g_pnl_pev[(t - 1 - k) % PNL_PEV];\n        if (!(e->mem < hi && e->mem + e->size > lo)) continue;\n        fprintf(stderr, "[dm]   %s pool %#llx+%#llx flags %#x%s, %.2f s ago (frame %llu)\\n", e->fin ? "finalized" : "made", (unsigned long long)e->mem, (unsigned long long)e->size, e->flags,\n                e->flags & NVN_MEMORY_POOL_FLAGS_SHADER_CODE ? " (shader code)" : "", (now - e->t_us) / 1e6, (unsigned long long)e->frame);\n        shown++;\n    }\n    if (!shown) fprintf(stderr, "[dm]   none of the last %d pool events touched it\\n", PNL_PEV);\n}\n#endif\nNVN(nvnMemoryPoolInitialize, NVNboolean, NVNmemoryPool *p, const NVNmemoryPoolBuilder *b) {\n    const pool_builder_t *s = (const pool_builder_t *)b; pool_t *o = (pool_t *)p;\n#ifdef PEANUTS_LINUX\n    pnl_pev_note(&(pool_t){.mem = s->mem, .size = s->size, .flags = s->flags}, 0);\n#endif\n'),
    ('dm/gfx/nvn/hle_nvn.c', 'NVN(nvnMemoryPoolFinalize, void, NVNmemoryPool *p) { ', 'NVN(nvnMemoryPoolFinalize, void, NVNmemoryPool *p) { \n#ifdef PEANUTS_LINUX\n    pnl_pev_note((const pool_t *)p, 1);\n#endif\n'),
    ('dm/host/hle_uemalloc.c', 'typedef struct { void *p; size_t z; uint64_t t; } pnl_q_ent;\n#define PNL_QCAP (1u << 23)   /* 8M blocks (192 MB of address space, touched as used) */\nstatic pnl_q_ent *g_pnlq; static uint32_t g_pnlq_h, g_pnlq_t; static size_t g_pnlq_bytes; static pthread_mutex_t g_pnlq_mu = PTHREAD_MUTEX_INITIALIZER;\nstatic uint64_t pnl_q_ms(void) { static int v = -1; if (v < 0) { const char *e = getenv("PNL_UE_QUARANTINE_MS"); v = e ? atoi(e) : 3000; if (v < 0) v = 0; } return (uint64_t)v; }\nstatic uint64_t g_pnlq_forced, g_pnlq_forced_n, g_pnlq_minage = UINT64_MAX, g_pnlq_logt; static size_t g_pnlq_peak;\nstatic size_t pnl_q_cap(void) { static long v = -1; if (v < 0) { const char *e = getenv("PNL_UE_QUARANTINE_MB"); v = e && atol(e) > 0 ? atol(e) : 1024; } return (size_t)v << 20; }\nstatic uint64_t pnl_now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC_COARSE, &t); return (uint64_t)t.tv_sec * 1000u + (uint64_t)t.tv_nsec / 1000000u; }\nstatic void pnl_quarantine(void *p, size_t z) {\n    uint64_t ms = pnl_q_ms();\n    if (!ms) { plat_zone_free(g_zone, p); return; }\n    void *out[64]; int no = 0; uint64_t now = pnl_now_ms();\n    pthread_mutex_lock(&g_pnlq_mu);\n    if (!g_pnlq) {\n        g_pnlq = calloc(PNL_QCAP, sizeof *g_pnlq);\n        if (!g_pnlq) { pthread_mutex_unlock(&g_pnlq_mu); plat_zone_free(g_zone, p); return; }\n        LOG("PNL: Unreal heap: freed blocks keep their bytes for %llu ms before glibc reuses them (PNL_UE_QUARANTINE_MS)", (unsigned long long)ms);\n    }\n    if (g_pnlq_t - g_pnlq_h == PNL_QCAP) { pnl_q_ent *e = &g_pnlq[g_pnlq_h & (PNL_QCAP - 1)]; g_pnlq_forced++; g_pnlq_forced_n++; if (now - e->t < g_pnlq_minage) g_pnlq_minage = now - e->t; out[no++] = e->p; g_pnlq_bytes -= e->z; g_pnlq_h++; }\n    g_pnlq[g_pnlq_t & (PNL_QCAP - 1)] = (pnl_q_ent){p, z, now}; g_pnlq_t++; g_pnlq_bytes += z; if (g_pnlq_bytes > g_pnlq_peak) g_pnlq_peak = g_pnlq_bytes;\n    while (no < 64 && g_pnlq_h != g_pnlq_t) {\n        pnl_q_ent *e = &g_pnlq[g_pnlq_h & (PNL_QCAP - 1)];\n        if (now - e->t < ms && g_pnlq_bytes <= pnl_q_cap()) break;\n        if (now - e->t < ms) { g_pnlq_forced++; if (now - e->t < g_pnlq_minage) g_pnlq_minage = now - e->t; }\n        out[no++] = e->p; g_pnlq_bytes -= e->z; g_pnlq_h++;\n    }\n    if (now - g_pnlq_logt >= 60000) {\n        if (g_pnlq_logt) LOG("PNL: Unreal heap quarantine: %.0f MiB held (cap %zu MiB, PNL_UE_QUARANTINE_MB), %llu blocks let go early by the cap in the last minute (%llu of them by the count, the youngest %llu ms old), at most %.0f MiB held",\n                             g_pnlq_bytes / 1048576.0, pnl_q_cap() >> 20, (unsigned long long)g_pnlq_forced, (unsigned long long)g_pnlq_forced_n, (unsigned long long)(g_pnlq_forced ? g_pnlq_minage : 0), g_pnlq_peak / 1048576.0);\n        g_pnlq_logt = now; g_pnlq_forced = g_pnlq_forced_n = 0; g_pnlq_minage = UINT64_MAX; g_pnlq_peak = g_pnlq_bytes;\n    }\n    pthread_mutex_unlock(&g_pnlq_mu);\n    for (int i = 0; i < no; i++) plat_zone_free(g_zone, out[i]);\n}\n', 'typedef struct { void *p; size_t z; uint64_t t; } pnl_q_ent;\n// Two queues: small blocks (Unreal\'s objects, the ones read after their free) are held PNL_UE_QUARANTINE_MS (default 15000: at 3000 FINAL FANTASY RESONANCE still\n// wrote vertex data through freed objects into its live shader-code pool, and the floor\'s shaders were lost); blocks of PNL_UE_QUARANTINE_BIG_KB and more (default 64:\n// buffers, most of the bytes) PNL_UE_QUARANTINE_BIG_MS (default 3000), so the held memory stays near what it was\n#define PNL_QCAP (1u << 23)   /* 8M blocks a queue (192 MB of address space, touched as used) */\ntypedef struct { pnl_q_ent *e; uint32_t h, t; } pnl_qq;\nstatic pnl_qq g_pnlqq[2]; static size_t g_pnlq_bytes; static pthread_mutex_t g_pnlq_mu = PTHREAD_MUTEX_INITIALIZER; static int g_pnlq_init;\nstatic uint64_t pnl_envms(const char *n, int d) { const char *e = getenv(n); int v = e ? atoi(e) : d; return v < 0 ? 0 : (uint64_t)v; }\nstatic uint64_t pnl_q_ms(void) { static int64_t v = -1; if (v < 0) v = (int64_t)pnl_envms("PNL_UE_QUARANTINE_MS", 15000); return (uint64_t)v; }\nstatic uint64_t pnl_q_bigms(void) { static int64_t v = -1; if (v < 0) { v = (int64_t)pnl_envms("PNL_UE_QUARANTINE_BIG_MS", 3000); if ((uint64_t)v > pnl_q_ms()) v = (int64_t)pnl_q_ms(); } return (uint64_t)v; }\nstatic size_t pnl_q_bigsz(void) { static long v = -1; if (v < 0) { const char *e = getenv("PNL_UE_QUARANTINE_BIG_KB"); v = e && atol(e) > 0 ? atol(e) : 64; } return (size_t)v << 10; }\nstatic uint64_t g_pnlq_forced, g_pnlq_forced_n, g_pnlq_minage = UINT64_MAX, g_pnlq_logt; static size_t g_pnlq_peak;\nstatic size_t pnl_q_cap(void) { static long v = -1; if (v < 0) { const char *e = getenv("PNL_UE_QUARANTINE_MB"); v = e && atol(e) > 0 ? atol(e) : 1024; } return (size_t)v << 20; }\nstatic uint64_t pnl_now_ms(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC_COARSE, &t); return (uint64_t)t.tv_sec * 1000u + (uint64_t)t.tv_nsec / 1000000u; }\nstatic void pnl_quarantine(void *p, size_t z) {\n    uint64_t ms = pnl_q_ms();\n    if (!ms) { plat_zone_free(g_zone, p); return; }\n    void *out[64]; int no = 0; uint64_t now = pnl_now_ms(), lim[2] = {ms, pnl_q_bigms()};\n    pthread_mutex_lock(&g_pnlq_mu);\n    if (!g_pnlq_init) {\n        g_pnlqq[0].e = calloc(PNL_QCAP, sizeof(pnl_q_ent)); g_pnlqq[1].e = calloc(PNL_QCAP, sizeof(pnl_q_ent)); g_pnlq_init = 1;\n        LOG("PNL: Unreal heap: freed blocks keep their bytes for %llu ms (blocks of %zu KiB and more %llu ms) before glibc reuses them (PNL_UE_QUARANTINE_MS, _BIG_KB, _BIG_MS)",\n            (unsigned long long)ms, pnl_q_bigsz() >> 10, (unsigned long long)lim[1]);\n    }\n    int k = z >= pnl_q_bigsz(); pnl_qq *q = &g_pnlqq[k];\n    if (!q->e || !lim[k]) { pthread_mutex_unlock(&g_pnlq_mu); plat_zone_free(g_zone, p); return; }\n    if (q->t - q->h == PNL_QCAP) { pnl_q_ent *e = &q->e[q->h & (PNL_QCAP - 1)]; g_pnlq_forced++; g_pnlq_forced_n++; if (now - e->t < g_pnlq_minage) g_pnlq_minage = now - e->t; out[no++] = e->p; g_pnlq_bytes -= e->z; q->h++; }\n    q->e[q->t & (PNL_QCAP - 1)] = (pnl_q_ent){p, z, now}; q->t++; g_pnlq_bytes += z; if (g_pnlq_bytes > g_pnlq_peak) g_pnlq_peak = g_pnlq_bytes;\n    for (;;) {   // let go: what is due in either queue; over the cap, the oldest of the two heads (big blocks first when both are as old)\n        if (no == 64) break;\n        pnl_q_ent *h0 = g_pnlqq[0].e && g_pnlqq[0].h != g_pnlqq[0].t ? &g_pnlqq[0].e[g_pnlqq[0].h & (PNL_QCAP - 1)] : NULL;\n        pnl_q_ent *h1 = g_pnlqq[1].e && g_pnlqq[1].h != g_pnlqq[1].t ? &g_pnlqq[1].e[g_pnlqq[1].h & (PNL_QCAP - 1)] : NULL;\n        int j = -1;\n        if (h1 && now - h1->t >= lim[1]) j = 1; else if (h0 && now - h0->t >= lim[0]) j = 0;\n        else if (g_pnlq_bytes > pnl_q_cap() && (h0 || h1)) { j = !h0 ? 1 : !h1 ? 0 : (h1->t <= h0->t ? 1 : 0); pnl_q_ent *e = j ? h1 : h0; g_pnlq_forced++; if (now - e->t < g_pnlq_minage) g_pnlq_minage = now - e->t; }\n        if (j < 0) break;\n        pnl_q_ent *e = j ? h1 : h0; out[no++] = e->p; g_pnlq_bytes -= e->z; g_pnlqq[j].h++;\n    }\n    if (now - g_pnlq_logt >= 60000) {\n        if (g_pnlq_logt) LOG("PNL: Unreal heap quarantine: %.0f MiB held (cap %zu MiB, PNL_UE_QUARANTINE_MB), %llu blocks let go early by the cap in the last minute (%llu of them by the count, the youngest %llu ms old), at most %.0f MiB held",\n                             g_pnlq_bytes / 1048576.0, pnl_q_cap() >> 20, (unsigned long long)g_pnlq_forced, (unsigned long long)g_pnlq_forced_n, (unsigned long long)(g_pnlq_forced ? g_pnlq_minage : 0), g_pnlq_peak / 1048576.0);\n        g_pnlq_logt = now; g_pnlq_forced = g_pnlq_forced_n = 0; g_pnlq_minage = UINT64_MAX; g_pnlq_peak = g_pnlq_bytes;\n    }\n    pthread_mutex_unlock(&g_pnlq_mu);\n    for (int i = 0; i < no; i++) plat_zone_free(g_zone, out[i]);\n}\n'),
    # Unreal's own allocator (FMallocBinned3) kept for FINAL FANTASY RESONANCE: upstream cuts its constructor because it reserves 38 GB of address space, which an iPhone
    # cannot give, and runs Unreal's heap on a host malloc zone instead. On that zone the game's render thread kept reading objects whose memory was already someone else's
    # (main+0x164d8fc / +0x164da0c), and vertex data landed on its live shader code. Linux arm64 has the address space, so the engine's own allocator runs as on the Switch
    # (as Eden and ScarletNX run it); the launcher gives such a build a Switch-sized alias region (DM_ALIAS_SIZE), so the engine's 62 GB region is whole. PNL_UE_HOST_MALLOC=1
    # at build time keeps the cut. The rewriter's own bytes change with this edit, so its kept rewrites (rewrite_reuse.py) are made again
    ('dm/tools/patch_nso.py',
     "UE_CALLS, UE_VT, UE_SLOT, ue_why = ue_malloc.find(bytes(IMG), TEXT_END, RO_OFF, DATA_OFF)   # PEANUTS: every constructor call (#290)\n",
     "UE_CALLS, UE_VT, UE_SLOT, ue_why = ue_malloc.find(bytes(IMG), TEXT_END, RO_OFF, DATA_OFF)   # PEANUTS: every constructor call (#290)\n"
     "PNL_UE_OWN_MALLOC = ('0100606026F12000',)   # PNL (scripts/patch_upstream.py): games whose FMallocBinned3 runs (Linux: a Switch-sized alias region, DM_ALIAS_SIZE)\n"
     "if UE_CALLS and os.path.basename(os.environ.get('DM_GAME', '').rstrip('/')).upper() in PNL_UE_OWN_MALLOC and os.environ.get('PNL_UE_HOST_MALLOC') != '1':\n"
     "    print(f'{NAME}: {ue_why}: kept (PNL: Unreal\\'s own allocator runs, in a Switch-sized alias region)'); UE_CALLS = None\n"),
    # On an abort with no message (Unreal's shipping check()): the code around each frame of main and the bytes its adrp + add point at, in the log (FINAL FANTASY RESONANCE)
    ('dm/host/hle_sdk16.c',
     '// Abort: report the call site (module + offset) and the guest backtrace, then exit\nstatic void diag_abort(uint32_t res, void *lr) {\n',
     '#ifdef PEANUTS_LINUX\n// PNL (scripts/patch_upstream.py): an abort without a message (a shipping Unreal check()) is told by its code only. The code around each frame of main on the way to it\n// (frame pointers, up to 10 frames: 0x300 bytes before the return address, 0x40 after) and the bytes of every adrp + add target in that code that lies in main (64 of them),\n// so the check and the data it read can be read from the log. FINAL FANTASY RESONANCE: its render thread aborts at main+0x164da0c with Unreal\'s own allocator\nint dm_guest_as_contains(uintptr_t a);   // hle_svc.c\nstatic void pnl_abort_code(void *fp0) {\n    module_t *mm = NULL; for (int i = 0; i < g_nmod; i++) if (!strcmp(g_mod[i].name, "main")) { mm = &g_mod[i]; break; }\n    if (!mm) return;\n    uint64_t base = (uint64_t)(uintptr_t)mm->base, end = base + mm->size;\n    uint64_t *fp = (uint64_t *)fp0;\n    for (int f = 0, shown = 0; fp && f < 64 && shown < 10; f++) {\n        if (((uintptr_t)fp & 7) || !dm_guest_as_contains((uintptr_t)fp) ) break;\n        uint64_t lr = fp[1], nfp = fp[0];\n        if (lr >= base + 0x400 && lr < end) {\n            shown++;\n            uint64_t lo = (lr - 0x300) & ~3ull, hi = lr + 0x40;\n            LOG("PNL: abort frame %d: main+%#llx, code main+%#llx..+%#llx:", shown, (unsigned long long)(lr - base), (unsigned long long)(lo - base), (unsigned long long)(hi - base));\n            for (uint64_t a = lo; a < hi; a += 64) {\n                char ln[16 * 9 + 32]; int k = snprintf(ln, sizeof ln, "  +%#llx:", (unsigned long long)(a - base));\n                for (uint64_t b = a; b < a + 64 && b < hi; b += 4) k += snprintf(ln + k, sizeof ln - k, " %08x", *(uint32_t *)(uintptr_t)b);\n                LOG("%s", ln);\n            }\n            int nt = 0;\n            for (uint64_t a = lo; a + 4 < hi && nt < 64; a += 4) {\n                uint32_t w = *(uint32_t *)(uintptr_t)a;\n                if ((w & 0x9F000000) != 0x90000000) continue;\n                int64_t imm = ((int64_t)(((w >> 5) & 0x7FFFF) << 2 | ((w >> 29) & 3))) << 12; if (imm & (1ll << 32)) imm -= 1ll << 33;\n                uint64_t page = (a & ~0xFFFull) + (uint64_t)imm; unsigned rd = w & 31;\n                for (uint64_t b = a + 4; b < a + 16 && b < hi; b += 4) {\n                    uint32_t v = *(uint32_t *)(uintptr_t)b;\n                    if ((v & 0xFFC00000) != 0x91000000 || ((v >> 5) & 31) != rd) continue;\n                    uint64_t t = page + ((v >> 10) & 0xFFF);\n                    if (t < base || t + 96 > end) break;\n                    char txt[97]; const uint8_t *q = (const uint8_t *)(uintptr_t)t; int m = 0;\n                    for (int i = 0; i < 96; i++) if (q[i]) txt[m++] = q[i] >= 32 && q[i] < 127 ? (char)q[i] : \'.\';\n                    txt[m] = 0; nt++;\n                    LOG("  adrp+add at +%#llx -> main+%#llx: %08x %08x %08x %08x  \\"%s\\"", (unsigned long long)(a - base), (unsigned long long)(t - base),\n                        ((const uint32_t *)q)[0], ((const uint32_t *)q)[1], ((const uint32_t *)q)[2], ((const uint32_t *)q)[3], txt);\n                    break;\n                }\n            }\n        }\n        if (nfp <= (uint64_t)(uintptr_t)fp) break;\n        fp = (uint64_t *)(uintptr_t)nfp;\n    }\n}\n#endif\n' + '// Abort: report the call site (module + offset) and the guest backtrace, then exit\nstatic void diag_abort(uint32_t res, void *lr) {\n'),
    ('dm/host/hle_sdk16.c',
     '    dm_backtrace((uint64_t)__builtin_frame_address(1));\n    die("game aborted");\n',
     '    dm_backtrace((uint64_t)__builtin_frame_address(1));\n#ifdef PEANUTS_LINUX\n    pnl_abort_code(__builtin_frame_address(1));\n#endif\n    die("game aborted");\n'),
    # Diagnostic: copy-backs of GPU-drawn textures into guest memory, logged, and dumped over shader code that changed (they bypass the GPU-write log and page protections)
    ('dm/gfx/vk_android/vka_tex.c',
     'void vka_tex_writeback(VkCommandBuffer cb) {\n',
     '#ifdef PEANUTS_LINUX\n// PNL (scripts/patch_upstream.py): the GPU\'s writes of copied-back textures into guest memory (a linear texture\'s vkCmdCopyImageToBuffer, a block-linear one\'s packing\n// compute pass) are not in the GPU-write log (vka_tex_gw_*), and the CPU\'s page protections do not see them. FINAL FANTASY RESONANCE: shader code in a live pool\n// changed with no CPU write, pool event or logged GPU write over it, next to "texture serial ... 960x540: the CPU wrote it after its copy-back". A ring of the last\n// copy-backs, dumped over the range when shader code changes (hle_nvn.c nvn_prog_rekey)\ntypedef struct { uint64_t serial, lo, hi, frame, fence; const void *pool; uint64_t pgen, live; uint32_t w, h, fmt; int kind; } pnl_wbe;\nenum { PNL_NWB = 4096 };\nstatic pnl_wbe g_pnl_wb[PNL_NWB]; static _Atomic uint64_t g_pnl_nwb;\nstatic void pnl_wb_note(const vka_img *im, uint64_t bytes, int kind) {\n    uint64_t k = atomic_fetch_add(&g_pnl_nwb, 1); pnl_wbe *e = &g_pnl_wb[k % PNL_NWB];\n    e->serial = im->serial; e->lo = (uint64_t)(uintptr_t)im->mem; e->hi = e->lo + bytes; e->frame = vka_frame(); e->fence = vka_fence_last();\n    e->pool = im->pool; e->pgen = im->pgen; e->live = im->pool ? nvn_pool_live(im->pool, NULL, NULL) : 0; e->w = im->w; e->h = im->h; e->fmt = im->d.format; e->kind = kind;\n}\nvoid pnl_wb_dump(uint64_t lo, uint64_t hi) {\n    uint64_t n = atomic_load(&g_pnl_nwb), m = n < PNL_NWB ? n : PNL_NWB; int shown = 0;\n    fprintf(stderr, "[dm]   (%llu copy-backs so far; the replay is at frame %llu)\\n", (unsigned long long)n, (unsigned long long)vka_frame());\n    for (uint64_t i = 0; i < m && shown < 12; i++) {\n        const pnl_wbe *e = &g_pnl_wb[(n - 1 - i) % PNL_NWB];\n        if (e->hi <= lo || e->lo >= hi) continue;\n        shown++;\n        fprintf(stderr, "[dm]   %s copy-back of texture serial %llu %ux%u format %#x into %#llx+%#llx at frame %llu (fence %llu): its pool %p gen %llu, live gen then %llu%s\\n",\n                e->kind ? "block-linear" : "linear", (unsigned long long)e->serial, e->w, e->h, e->fmt, (unsigned long long)e->lo, (unsigned long long)(e->hi - e->lo),\n                (unsigned long long)e->frame, (unsigned long long)e->fence, e->pool, (unsigned long long)e->pgen, (unsigned long long)e->live,\n                e->pgen && e->live != e->pgen ? " (ITS POOL WAS GONE)" : "");\n    }\n    if (!shown) fprintf(stderr, "[dm]   none in the last %llu\\n", (unsigned long long)m);\n}\n#endif\n' + 'void vka_tex_writeback(VkCommandBuffer cb) {\n'),
    ('dm/gfx/vk_android/vka_tex.c',
     '        for (int k = 0; k < nrun; k++) vk.vkCmdCopyImageToBuffer(cb, im->img, VK_IMAGE_LAYOUT_GENERAL, cbuf[k], 1, &cs[k]);\n',
     '        for (int k = 0; k < nrun; k++) vk.vkCmdCopyImageToBuffer(cb, im->img, VK_IMAGE_LAYOUT_GENERAL, cbuf[k], 1, &cs[k]);\n#ifdef PEANUTS_LINUX\n        pnl_wb_note(im, (uint64_t)row * (h - 1) + (uint64_t)im->w * bpb, 0);   // PNL (above)\n#endif\n'),
    ('dm/gfx/vk_android/vka_tex.c',
     '            if (tiled_wb_record(cb, im, im->tiled_wb_levels)) any = 0;',
     '#ifdef PEANUTS_LINUX\n            pnl_wb_note(im, im->m.size, 1);   // PNL (above)\n#endif\n            if (tiled_wb_record(cb, im, im->tiled_wb_levels)) any = 0;'),
    ('dm/gfx/nvn/hle_nvn.c',
     'pnl_gw_dump(a, a + n); } }',
     'pnl_gw_dump(a, a + n); { extern void pnl_wb_dump(uint64_t, uint64_t) __attribute__((weak)); if (pnl_wb_dump) { fprintf(stderr, "[dm] PNL: copy-backs of GPU-drawn textures over that shader code, newest first:\\n"); pnl_wb_dump(a, a + n); } } } }'),
    # Diagnostic: which image each present shows (an old frame every other frame: FINAL FANTASY RESONANCE)
    ('dm/gfx/vk_android/vka_present.c',
     '    vka_img *im = it->src ? vka_tex_ref(it->src) : vka_tex_acquire(it->t.serial);\n',
     '    vka_img *im = it->src ? vka_tex_ref(it->src) : vka_tex_acquire(it->t.serial);\n' + '#ifdef PEANUTS_LINUX\n    // PNL (scripts/patch_upstream.py): which image each present shows. FINAL FANTASY RESONANCE on the Thor flips between the current frame and an old one every other\n    // frame: one of its two window textures stops being drawn, or its serial names a different image than the one drawn. Per serial: the image it named at its last\n    // present and that image\'s last use (its fence); a change of image, or no use since its last present, is logged (64 lines each), and counts every 300 presents\n    { static struct { uint64_t serial, fence; const void *im; } ps[8]; static uint64_t np, nstale, nswap; static int nl1, nl2;\n      np++;\n      if (im) { int k = -1; for (int i = 0; i < 8; i++) if (ps[i].serial == it->t.serial) { k = i; break; }\n        if (k < 0) { static int rr; k = rr++ % 8; ps[k].serial = it->t.serial; ps[k].im = NULL; ps[k].fence = 0; }\n        if (ps[k].im && ps[k].im != (const void *)im) { nswap++; if (nl1++ < 64) VLOG("PNL present: ticket %llu window texture serial %llu now names image %p (was %p): fence of its last use %llu",\n            (unsigned long long)it->ticket, (unsigned long long)it->t.serial, (const void *)im, ps[k].im, (unsigned long long)im->last_fence); }\n        else if (ps[k].im && im->last_fence <= ps[k].fence) { nstale++; if (nl2++ < 64) VLOG("PNL present: ticket %llu window texture serial %llu (image %p) shown again with no use since its last present (fence %llu): an old frame",\n            (unsigned long long)it->ticket, (unsigned long long)it->t.serial, (const void *)im, (unsigned long long)im->last_fence); }\n        ps[k].im = im; ps[k].fence = im->last_fence; }\n      if (np % 300 == 0) VLOG("PNL present: %llu presents, %llu showed an image with no use since its last present, %llu a serial naming another image", (unsigned long long)np, (unsigned long long)nstale, (unsigned long long)nswap); }\n#endif\n'),
    # A debug capture asked from the in-game menu (Save a debug capture), replayed by the launcher (peanuts-run PNL_REPLAY)
    ('dm/gfx/vk_android/vka_capture.c',
     'static uint64_t cap_hash_block(const uint8_t *p, size_t n) {\n',
     '#ifdef PEANUTS_LINUX\n// PNL (scripts/patch_upstream.py): a capture asked while the game runs (the in-game menu\'s Save a debug capture, peanuts-run pnl_menu.c): the next frame, into path, as\n// DM_NVN_CAPTURE=@<seconds> chooses it. One at a time; a later ask starts another (its own file)\n__attribute__((visibility("default"))) int pnl_capture_request(const char *path) {\n    if (!path || !*path) return 0;\n    (void)nvn_cap_enabled();   // DM_NVN_CAPTURE read once (g_cap_frame no longer -1)\n    if (g_cap_active) { CRED("a capture is being written: the ask for %s is left out", path); return 0; }\n    strlcpy(g_cap_path, path, sizeof g_cap_path); g_cap_done = 0; g_cap_failed = 0; g_cap_presents = 0; g_cap_at_s = 1e-6; g_cap_frame = 0;\n    CLOG("asked from the in-game menu: the next frame into %s", path);\n    return 1;\n}\n#endif\n' + 'static uint64_t cap_hash_block(const uint8_t *p, size_t n) {\n'),
    # Out-of-bounds image access as on the Switch (PNL_ROBUST_IMG=1, the launcher's default for FINAL FANTASY RESONANCE). A Maxwell surface load past an image's edge reads
    # 0 and a store past it is dropped; the replay turned robust image access off, so on Turnip a compute shader's threads past a size that is not a multiple of its group
    # (Unreal's passes at dynamic resolution: 218, 45, 5 texels...) read what lay there and wrote into whatever memory followed the image: NaN at image edges
    # (DM_VK_NANSCAN: the bottom row of a 384x218 target, the strip past the view of a 640x360 one), damage with no writer the logs could name (floor, models,
    # shader code), black frames. robustImageAccess2 (else robustImageAccess) when the device has it
    ('dm/gfx/vk_android/vka_dev.c',
     '    frob.robustBufferAccess2 = VK_FALSE; frob.robustImageAccess2 = VK_FALSE;   // only nullDescriptor: unbound slots read a null descriptor\n',
     '    frob.robustBufferAccess2 = VK_FALSE; frob.robustImageAccess2 = VK_FALSE;   // only nullDescriptor: unbound slots read a null descriptor\n'
     '#ifdef PEANUTS_LINUX\n'
     '    {   // PNL (scripts/patch_upstream.py): out-of-bounds image access as on the Switch: loads past an image read 0, stores past it are dropped\n'
     '        const char *ri = getenv("PNL_ROBUST_IMG");\n'
     '        if (ri && atoi(ri) > 0) {\n'
     '            VkPhysicalDeviceRobustness2FeaturesKHR qr = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_FEATURES_KHR};\n'
     '            VkPhysicalDeviceVulkan13Features q13 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_VULKAN_1_3_FEATURES, .pNext = x_rob ? (void *)&qr : NULL};\n'
     '            VkPhysicalDeviceFeatures2 q2 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &q13};\n'
     '            vk.vkGetPhysicalDeviceFeatures2(V.pd, &q2);\n'
     '            if (x_rob && qr.robustImageAccess2) frob.robustImageAccess2 = VK_TRUE;\n'
     '            if (q13.robustImageAccess) f13.robustImageAccess = VK_TRUE;\n'
     '            VLOG("PNL: robust image access %s: an image load past the edge reads 0 and a store past it is dropped, as on the Switch (PNL_ROBUST_IMG=0: off)",\n'
     '                 frob.robustImageAccess2 ? "on (robustImageAccess2)" : f13.robustImageAccess ? "on (robustImageAccess)" : "not on this device");\n'
     '        }\n'
     '    }\n'
     '    {   // PNL: out-of-bounds buffer access as on the Switch (PNL_ROBUST_BUF=1): a vertex fetch past a stream\'s bound size reads 0, as Maxwell\'s vertex fetch\n'
     '        // does; without it Turnip read whatever followed the buffer (FINAL FANTASY RESONANCE: text and models thrown across the screen)\n'
     '        const char *rb = getenv("PNL_ROBUST_BUF");\n'
     '        if (rb && atoi(rb) > 0) {\n'
     '            VkPhysicalDeviceRobustness2FeaturesKHR qr = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_ROBUSTNESS_2_FEATURES_KHR};\n'
     '            VkPhysicalDeviceFeatures2 q2 = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = x_rob ? (void *)&qr : NULL};\n'
     '            vk.vkGetPhysicalDeviceFeatures2(V.pd, &q2);\n'
     '            if (q2.features.robustBufferAccess) f2.features.robustBufferAccess = VK_TRUE;\n'
     '            if (x_rob && qr.robustBufferAccess2 && f2.features.robustBufferAccess) frob.robustBufferAccess2 = VK_TRUE;\n'
     '            VLOG("PNL: robust buffer access %s: a vertex fetch past a stream\'s size reads 0, as on the Switch (PNL_ROBUST_BUF=0: off)",\n'
     '                 frob.robustBufferAccess2 ? "on (robustBufferAccess2)" : f2.features.robustBufferAccess ? "on (robustBufferAccess)" : "not on this device");\n'
     '        }\n'
     '    }\n'
     '#endif\n'),
    # PNL_SERIAL_THREADS: named guest threads take turns (FINAL FANTASY RESONANCE: its game and render threads raced over freed objects)
    ('dm/host/hle_thread.c', 'static void core_lock_take(thr_t *t) {\n    if (!core_lock_on() || t->clk >= 0 || t->host_owned) return;', '#ifdef PEANUTS_LINUX\n// PNL (scripts/patch_upstream.py): PNL_SERIAL_THREADS=<name prefix>[,...] (read at start): the guest threads whose names begin so take turns on one lock (slot 3, which no\n// Switch game thread uses), whatever their core masks: two of them never run guest code at the same moment. FINAL FANTASY RESONANCE\'s render thread read objects its game\n// thread had already freed (a TArray with Num 36 > Max 25, then a free of an unrecognized pointer from the same function, main+0x164da0c). A holder that keeps guest code\n// past PNL_SERIAL_SLICE_US (default 2000) while another waits is preempted, as one core\'s threads are\nstatic __thread int tl_serial = -1;\nstatic int pnl_serial(thr_t *t) {\n    if (tl_serial >= 0) return tl_serial;\n    static const char *list; static int inited; if (!inited) { list = getenv("PNL_SERIAL_THREADS"); inited = 1; }\n    if (!list || !*list) return tl_serial = 0;\n    char nb[48]; const char *nm = thr_name(t, nb, sizeof nb); if (!nm || !strcmp(nm, "?")) return 0;   // no name yet: ask again later\n    int hit = 0; const char *q = list;\n    while (*q && !hit) { const char *e = strchr(q, \',\'); size_t n = e ? (size_t)(e - q) : strlen(q); if (n && !strncmp(nm, q, n)) hit = 1; q = e ? e + 1 : q + n; }\n    if (hit) LOG("PNL: thread %#x \'%s\' takes turns with the other PNL_SERIAL_THREADS threads", t->handle, nm);\n    return tl_serial = hit;\n}\nstatic void pnl_serial_take(thr_t *t) {\n    static uint64_t slice = 0; if (!slice) { const char *e = getenv("PNL_SERIAL_SLICE_US"); long v = e ? atol(e) : 2000; slice = (uint64_t)(v > 0 ? v : 2000) * 1000; }\n    const int c = 3;\n    pthread_once(&g_preempt_once, preempt_install);\n    pthread_mutex_lock(&g_core_lk[c].m); uint64_t my = g_core_lk[c].next++; uint64_t w0 = now_ns();\n    while (g_core_lk[c].serving != my) {\n        thr_t *o = g_core_lk[c].owner;\n        if (o && o != t && now_ns() - w0 > slice) { atomic_store(&o->preempt_req, 1); pthread_kill(o->pt, SIGURG); w0 = now_ns(); }\n        struct timespec ts; clock_gettime(CLOCK_REALTIME, &ts); ts.tv_nsec += 500000; if (ts.tv_nsec >= 1000000000) { ts.tv_sec++; ts.tv_nsec -= 1000000000; }\n        pthread_cond_timedwait(&g_core_lk[c].c, &g_core_lk[c].m, &ts);\n    }\n    g_core_lk[c].owner = t;\n    pthread_mutex_unlock(&g_core_lk[c].m); t->clk = c;\n}\n#endif\nstatic void core_lock_take(thr_t *t) {\n#ifdef PEANUTS_LINUX\n    if (t->clk < 0 && !t->host_owned && pnl_serial(t)) { pnl_serial_take(t); return; }\n#endif\n    if (!core_lock_on() || t->clk >= 0 || t->host_owned) return;'),
    # PNL_TBUF_GW_ALL: GPU copies / fills / inline updates count as pending writes for texel buffers (FINAL FANTASY RESONANCE: stale buffer-texture snapshots)
    ('dm/gfx/vk_android/vka_tex.c', 'static _Atomic int g_gw_tb;', '#ifdef PEANUTS_LINUX\n// PNL (scripts/patch_upstream.py): PNL_TBUF_GW_ALL=1: the GPU\'s copies, fills and inline updates into memory count as pending writes for a read-only texel buffer\n// over them, as a storage texel buffer\'s stores do: such a buffer is read where it is (or through a copy the GPU makes) instead of through the CPU\'s bytes taken\n// before the write ran. FINAL FANTASY RESONANCE (Unreal 5.6) copies its per-frame data into buffers its vertex shaders read as buffer textures: models and text thrown\n// across the screen, flicker\nstatic int pnl_gw_all(void) { static int v = -1; if (v < 0) { const char *e = getenv("PNL_TBUF_GW_ALL"); v = e && atoi(e) > 0; } return v; }\n#define PNL_GWTB(k, v) (((k) == GW_OPAQUE && (v)) || (pnl_gw_all() && ((k) == GW_COPY || (k) == GW_FILL || (k) == GW_UPDATE)))\n#else\n#define PNL_GWTB(k, v) ((k) == GW_OPAQUE && (v))\n#endif\nstatic _Atomic int g_gw_tb;'),
    ('dm/gfx/vk_android/vka_tex.c', '    if (kind == GW_OPAQUE && value) { gwf_add(&g_gwtbf, dst, dst + n);', '    if (PNL_GWTB(kind, value)) { gwf_add(&g_gwtbf, dst, dst + n);'),
    ('dm/gfx/vk_android/vka_tex.c', 'g_gw[i].fence, g_gw[i].kind == GW_OPAQUE && g_gw[i].value, addr, addr + n, done);', 'g_gw[i].fence, PNL_GWTB(g_gw[i].kind, g_gw[i].value), addr, addr + n, done);'),
    ('dm/gfx/vk_android/vka_tex.c', '            if (w->kind == GW_OPAQUE && w->value) atomic_fetch_sub_explicit(&g_gw_tb, 1,', '            if (PNL_GWTB(w->kind, w->value)) atomic_fetch_sub_explicit(&g_gw_tb, 1,'),
    ('dm/gfx/vk_android/vka_tex.c', '            if (g_gw[i].kind == GW_OPAQUE && g_gw[i].value) gwf_add(&g_gwtbf, g_gw[i].lo, g_gw[i].hi);', '            if (PNL_GWTB(g_gw[i].kind, g_gw[i].value)) gwf_add(&g_gwtbf, g_gw[i].lo, g_gw[i].hi);'),
    # ANativeWindow_setFrameRate is not in libnativewindow on Linux: the dlopen of it simply fails (no edit). The frame rate of the panel is the compositor's.
    # PNL_COMPANION_ANY_BUILD=1 (the launcher's default): a companion package made for another update of the game is loaded on this one. The running build is
    # taken as the newest build the package's module lists (the last of module.build_ids), for the module's check, its host API and the per-build data file; a package
    # with no module and no data file for this build takes its last <build>.json. The game's own code patches (load plans) still follow the real build
    ("dm/peanuts/rt/mods/mod_manifest.cpp",
     '            manifest.running_build_id = Common::HexToString(build_id, true);\n',
     '            manifest.running_build_id = Common::HexToString(build_id, true);\n'
     '            std::string pnl_short = build_id_short;   // PNL (scripts/patch_upstream.py): PNL_COMPANION_ANY_BUILD\n'
     '            std::string last; bool listed = false;\n'
     '            if (manifest_json->contains("module") && (*manifest_json)["module"].is_object() && (*manifest_json)["module"].contains("build_ids") &&\n'
     '                (*manifest_json)["module"]["build_ids"].is_array())\n'
     '                for (const auto& j : (*manifest_json)["module"]["build_ids"]) {\n'
     '                    if (!j.is_string()) continue;\n'
     '                    std::string b = j.get<std::string>();\n'
     '                    std::ranges::transform(b, b.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });\n'
     '                    if (b.size() < 16 || b.size() > 64 || !std::all_of(b.begin(), b.end(), [](unsigned char c) { return std::isxdigit(c) != 0; })) continue;\n'
     '                    last = b;\n'
     '                    if (b.compare(0, 16, build_id_short) != 0) continue;\n'
     '                    listed = true;\n'
     '                    // the host knows the build by its first bytes (the rest zeros); a module that compares the whole id (Diablo III\'s: 20 bytes at create) is given\n'
     '                    // the listed id it starts: the same build, its id completed\n'
     '                    std::string host = manifest.running_build_id; while (host.size() > 16 && host.back() == \'0\') host.pop_back();\n'
     '                    if (b.size() > host.size() && b.starts_with(host)) { std::string full = b; while (full.size() < 64) full.push_back(\'0\'); manifest.running_build_id = full; }\n'
     '                }\n'
     '            if (const char* pnl_e = std::getenv("PNL_COMPANION_ANY_BUILD"); pnl_e && pnl_e[0] == \'1\') {\n'
     '                if (!listed && !last.empty()) {\n'
     '                    std::string full = last; while (full.size() < 64) full.push_back(\'0\');\n'
     '                    manifest.running_build_id = full; pnl_short = last.substr(0, 16);\n'
     '                    LOG_WARNING(Core, "DSMod: \'{}\' is made for other builds of the game; loaded as build {} (PNL_COMPANION_ANY_BUILD)", subdir->GetName(), pnl_short);\n'
     '                }\n'
     '                std::string pl = pnl_short;\n'
     '                std::ranges::transform(pl, pl.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });\n'
     '                if (!ds_dir->GetFile(pnl_short + ".json") && !ds_dir->GetFile(pl + ".json") && !ds_dir->GetFile("data.json")) {\n'
     '                    std::string pick;\n'
     '                    for (const auto& f : ds_dir->GetFiles()) {\n'
     '                        const std::string n = f->GetName();\n'
     '                        if (n.size() == 21 && n.ends_with(".json") && std::all_of(n.begin(), n.begin() + 16, [](unsigned char c) { return std::isxdigit(c) != 0; }) && n > pick) pick = n;\n'
     '                    }\n'
     '                    if (!pick.empty()) {\n'
     '                        pnl_short = pick.substr(0, 16);\n'
     '                        std::ranges::transform(pnl_short, pnl_short.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });\n'
     '                        LOG_WARNING(Core, "DSMod: \'{}\' has no data file for this build: {} used (PNL_COMPANION_ANY_BUILD)", subdir->GetName(), pick);\n'
     '                    }\n'
     '                }\n'
     '            }\n'),
    # The module arena below 512 GiB (the Switch's 39-bit space), as Android's kernel places it: on Linux mmap(NULL) gave 0xffff..., and companion modules check the
    # game's pointers against the Switch's space (Diablo III's PlausibleHeap < 1 << 40: a static of main never passed, the bottom screen stayed at "Waiting for the
    # game world"; Animal Crossing's, Octopath's, Xenoblade's, Pokemon's < 1 << 39). Just under the top, away from the guest block (0x4000000000 up); the kernel's
    # choice when no place there is free
    ("dm/host/loader.c",
     '        a = mmap(NULL, total + ARENA_TAIL, PROT_NONE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0);\n',
     '#ifdef PEANUTS_LINUX   // PNL (scripts/patch_upstream.py)\n'
     '        a = MAP_FAILED;\n'
     '        { size_t len = (total + ARENA_TAIL + 0xfffffull) & ~0xfffffull;\n'
     '          for (uint64_t top = 0x7f00000000ull; a == MAP_FAILED && top >= 0x7000000000ull + len; top -= 0x200000000ull) {\n'
     '              void *h = (void *)(uintptr_t)((top - len) & ~0x1fffffull);\n'
     '              void *r = mmap(h, total + ARENA_TAIL, PROT_NONE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE | 0x100000 /* MAP_FIXED_NOREPLACE */, -1, 0);\n'
     '              if (r == h) a = r; else if (r != MAP_FAILED) munmap(r, total + ARENA_TAIL);\n'
     '          } }\n'
     '        if (a == MAP_FAILED) { a = mmap(NULL, total + ARENA_TAIL, PROT_NONE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0); LOG("[RED] module arena: no room below 512 GiB; the kernel gave %p", a); }\n'
     '#else\n'
     '        a = mmap(NULL, total + ARENA_TAIL, PROT_NONE, MAP_PRIVATE | MAP_ANON | MAP_NORESERVE, -1, 0);\n'
     '#endif\n'),
    # The package's load plan for this build, by the build id the package lists when it begins with the host's (the host knows the first 16 bytes; Diablo III's plan
    # is under its whole 20-byte id). Never another build's id (PNL_COMPANION_ANY_BUILD): a load plan writes into the game's code
    ("dm/peanuts/rt/peanuts_rt.cpp",
     '        const auto helper = PeanutsHelper::Install(sys, *config, build_id);\n',
     '        auto pnl_bid = build_id;   // PNL (scripts/patch_upstream.py)\n'
     '        { std::string host = Common::HexToString(build_id, true); while (host.size() > 16 && host.back() == \'0\') host.pop_back();\n'
     '          if (manifest->running_build_id.size() > host.size() && manifest->running_build_id.starts_with(host)) pnl_bid = ParseBuildId(manifest->running_build_id.c_str()); }\n'
     '        const auto helper = PeanutsHelper::Install(sys, *config, pnl_bid);\n'),
    ("dm/peanuts/rt/mods/mod_manifest.cpp",
     '            std::string build_id_lower = build_id_short;\n',
     '            std::string build_id_lower = pnl_short;   // PNL: PNL_COMPANION_ANY_BUILD\n'),
    ("dm/peanuts/rt/mods/mod_manifest.cpp",
     '                 {build_id_short + ".json", build_id_lower + ".json", std::string{"data.json"}}) {\n',
     '                 {pnl_short + ".json", build_id_lower + ".json", std::string{"data.json"}}) {   // PNL: PNL_COMPANION_ANY_BUILD\n'),
    ("dm/host/crash.c",
     'static int pnl_skip_fault(siginfo_t *si, ucontext_t *uc) {\n',
     'static int pnl_skip_fault(siginfo_t *si, ucontext_t *uc) {\n'
     '    {   // PNL: Diablo III (build 2607a74f5df7754c): the animation code at main+0x11a740 (a leaf) moves a point by one bone of the skeleton at x3 (64 bytes a bone), the bone\n'
     '        // index read from the caller\'s list at x2 (ldrsw x11, [x2], #0x18; add x11, x3, x11, lsl #6). Now and then that index is garbage (0x2c34d227 once, after minutes\n'
     '        // of play) and the read of the bone at main+0x11a760 lands outside every mapping. Bone 0 is used for that point instead: one point drawn out of place for a frame\n'
     '        static module_t *d3m; static int d3;   // 1 the build matches, -1 not\n'
     '        if (!d3) { d3 = -1; for (int i = 0; i < g_nmod; i++) if (!strcmp(g_mod[i].name, "main")) { if (!strncmp(g_mod[i].build_id, "2607a74f5df7754c", 16) || !strncmp(g_mod[i].build_id, "2607A74F5DF7754C", 16)) { d3m = &g_mod[i]; d3 = 1; } break; } }\n'
     '        if (d3 == 1 && PLAT_UC_PC(uc) == (uint64_t)(uintptr_t)d3m->base + 0x11a760 && PLAT_UC_X(uc, 11) != PLAT_UC_X(uc, 3) && (uint64_t)(uintptr_t)si->si_addr == PLAT_UC_X(uc, 11)) {\n'
     '            PLAT_UC_X(uc, 11) = PLAT_UC_X(uc, 3);\n'
     '            static _Atomic unsigned n3; if (atomic_fetch_add(&n3, 1) == 0) { static const char m[] = "[dm] PNL: Diablo III: a bad bone index at main+0x11a760: bone 0 used (the first of these; not a crash)\\n"; ssize_t r = write(2, m, sizeof m - 1); (void)r; }\n'
     '            return 1;\n'
     '        }\n'
     '    }\n'),
    # Mario Tennis Aces (and any game drawing text the same way): the glyph cache, a 4096x4096 R8 texture the CPU rasterizes letters into, sits in a CPU_UNCACHED pool.
    # storage_mode took it as ST_FILL (uploaded once at its first use, never again), so letters added later never reached the screen: missing letters, old ones showing
    ("dm/gfx/vk_android/vka_tex.c",
     '    else if (!(d->flags & NVN_TEXTURE_FLAGS_COMPRESSIBLE) && t->pool && ((pf & (NVN_MEMORY_POOL_FLAGS_CPU_NO_ACCESS | NVN_MEMORY_POOL_FLAGS_CPU_UNCACHED)) || nvn_flushed(t->mem, t->L.size))\n',
     '#ifdef PEANUTS_LINUX\n'
     '    // PNL (scripts/patch_upstream.py): a texture the follow rule would take at its first use (follow_first: a pool the CPU writes, no GPU-written image over it) but that\n'
     '    // the branch below fills once because its pool is CPU_UNCACHED or was flushed: when it has the shape of a CPU-drawn texture (uncompressed, one level, one layer, 2D),\n'
     '    // it follows its storage instead. Mario Tennis Aces rasterizes letters into its 4096x4096 R8 glyph cache (nn::font) after that first use: uploaded once, its text\n'
     '    // lost every letter added later and showed the old ones. A GPU write over it later still ends the following (tf_skip_locked). PNL_TEX_FOLLOW_FILL=0: as before\n'
     '    else if (follow_first && !comp && d->levels <= 1 && d->depth <= 1 && (d->target == NVN_TEXTURE_TARGET_2D || d->target == NVN_TEXTURE_TARGET_RECTANGLE) && t->pool &&\n'
     '             !(d->flags & NVN_TEXTURE_FLAGS_COMPRESSIBLE) && !(pf & NVN_MEMORY_POOL_FLAGS_CPU_NO_ACCESS) && ((pf & NVN_MEMORY_POOL_FLAGS_CPU_UNCACHED) || nvn_flushed(t->mem, t->L.size)) &&\n'
     '             VKA_ENV("PNL_TEX_FOLLOW_FILL", 1) != 0 && mem_any_mapped(c, t)) {\n'
     '        want = ST_TRACK; by_df = 1;\n'
     '        static _Atomic int npf; if (atomic_fetch_add(&npf, 1) < 4) VLOG("texture serial %llu %ux%u format %#x pool flags %#x: CPU-written storage, follows it (not filled once; PNL_TEX_FOLLOW_FILL)", (unsigned long long)t->serial, d->width, d->height, d->format, pf);\n'
     '    }\n'
     '#endif\n'
     '    else if (!(d->flags & NVN_TEXTURE_FLAGS_COMPRESSIBLE) && t->pool && ((pf & (NVN_MEMORY_POOL_FLAGS_CPU_NO_ACCESS | NVN_MEMORY_POOL_FLAGS_CPU_UNCACHED)) || nvn_flushed(t->mem, t->L.size))\n'),
    # Hyrule Warriors: Age of Calamity: its light lists (buffer textures of 1 to 8 MB) are re-uploaded after every dispatch that stores into them, several a frame. The CPU
    # read them from the game's memory, which is uncached on Linux (DM_VK_GUEST_UNCACHED): about 30 MB a frame at ~1.4 GB/s, 20 to 30 ms of the replay thread, 20 fps
    ("dm/gfx/vk_android/vka_tex.c",
     '    if (r1 > im->h) r1 = im->h;\n',
     '    if (r1 > im->h) r1 = im->h;\n'
     '#ifdef PEANUTS_LINUX\n'
     '    // PNL (scripts/patch_upstream.py): the rows wholly inside the storage are copied by the GPU straight from the placed guest memory, which the GPU reads at full speed,\n'
     '    // instead of by the CPU through uncached memory (DM_VK_GUEST_UNCACHED: ~1.4 GB/s; Age of Calamity\'s light lists, ~30 MB a frame). The GPU reads them when the copy runs,\n'
     '    // as the Switch\'s GPU reads its buffers. Content made on the side (gw_content\'s copy with pending GPU writes) is not guest memory: the CPU path below, as before.\n'
     '    // The last row past the storage\'s end stays the CPU\'s (zeros after the elements). PNL_TBUF_GPU_COPY=0: the CPU path for all of it\n'
     '    { size_t whole = pitch ? size / pitch : 0; uint32_t g1 = r1 < whole ? r1 : (uint32_t)whole; VkBuffer gb; VkDeviceSize go;\n'
     '      static int on = -1; if (on < 0) { const char *e = getenv("PNL_TBUF_GPU_COPY"); on = !e || atoi(e) != 0; }\n'
     '      if (on && g1 > r0 && vka_addr((uint64_t)(uintptr_t)t->mem + (uint64_t)r0 * pitch, (uint64_t)(g1 - r0) * pitch, &gb, &go, NULL) && !(go % im->f.bpb)) {\n'
     '          vka_barrier(cb);   // the GPU\'s earlier writes into that memory (the stores this re-upload follows) before the copy reads it\n'
     '          VkBufferImageCopy gc = {go, im->w, g1 - r0, {im->aspect, 0, 0, 1}, {0, (int32_t)r0, 0}, {im->w, g1 - r0, 1}};\n'
     '          vk.vkCmdCopyBufferToImage(cb, gb, im->img, VK_IMAGE_LAYOUT_GENERAL, 1, &gc);\n'
     '          if (nbytes) *nbytes += (uint64_t)(g1 - r0) * pitch;\n'
     '          static _Atomic int ng; if (atomic_fetch_add(&ng, 1) == 0) VLOG("buffer texture serial %llu: rows copied by the GPU from guest memory (PNL_TBUF_GPU_COPY)", (unsigned long long)im->serial);\n'
     '          r0 = g1;\n'
     '          if (r0 >= r1) return 1;\n'
     '      } }\n'
     '#endif\n'),
]


# FINAL FANTASY RESONANCE (0100606026F12000) 1.0.1, main 84e182f72ee1da4f477804bd05b54c15, with Unreal's own allocator (patch_nso.py PNL_UE_OWN_MALLOC): the render thread
# (main+0x164da08) sometimes frees a pointer FMallocBinned3 does not know, and Free's check (MallocBinned3.cpp, "Attempt to free an unrecognized pointer") ends the game
# (FATAL from main+0xb0a34, two minutes into play). The fatal block at main+0xb0a1c is entered only by a branch; it now goes to Free's own epilogue (main+0xb0878, the one
# the block before it branches to): the block is not freed (leaked) and the game goes on
FFR_MAIN = '84e182f72ee1da4f477804bd05b54c15'
# Shaders made while the game runs (pnl_tool.py live-shaders, the launcher's live shader worker): opened by the host as they come
LIVE_C = r'''#ifdef PEANUTS_LINUX
// PNL (scripts/patch_upstream.py): shaders made while the game runs. The launcher's live shader worker translates the shaders this host saved because the library
// lacked them (DM_NVN_SHDUMP) into small libraries in PNL_LIVE_SHLIB_DIR (pnl_tool.py live-shaders: lib-<time>.lib, each written whole and renamed in). Every 2 s
// (pnl_live_poll, from the draws' program lookup) a new one is opened, checked as a mod's library is, and searched after the game's and the mods' (lib_find). A
// program with a missing shader is not kept on Linux (the rekey edit), and pnl_live_gen empties the draws' program cache (vka_draw.c prog_ps), so its next draw
// finds the new shader: the parts that drew nothing draw a few seconds after the worker has made them, without a rebuild. Libraries are never closed (their
// shaders stay in use)
#define PNL_LIVE_MAX 64
static vka_shlib g_live[PNL_LIVE_MAX]; static _Atomic unsigned g_nlive; _Atomic unsigned pnl_live_gen;
static char g_live_seen[2 * PNL_LIVE_MAX][80]; static unsigned g_nlive_seen;   // the names opened or refused (each tried once)
static const dmsh_vk_entry *pnl_live_find(uint64_t key, const vka_shlib **L) {
    unsigned n = atomic_load_explicit(&g_nlive, memory_order_acquire);
    for (unsigned i = n; i-- > 0;) { const dmsh_vk_entry *e = vka_shlib_find(&g_live[i], key); if (e) { *L = &g_live[i]; return e; } }
    return NULL;
}
static int pnl_live_cmp(const void *a, const void *b) { return strcmp((const char *)a, (const char *)b); }
void pnl_live_poll(void) {
    static const char *dir; static int init; static _Atomic uint64_t next; static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
    struct timespec ts; clock_gettime(CLOCK_MONOTONIC_COARSE, &ts);
    uint64_t now = (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
    if (now < atomic_load_explicit(&next, memory_order_relaxed) || g_lib_state <= 0) return;
    if (pthread_mutex_trylock(&mu)) return;
    atomic_store(&next, now + 2000000000ull);
    if (!init) { dir = getenv("PNL_LIVE_SHLIB_DIR"); init = 1; }
    DIR *d = dir && *dir ? opendir(dir) : NULL;
    if (d) {
        static char names[256][80]; unsigned nn = 0; struct dirent *de;
        while ((de = readdir(d)) && nn < 256) { size_t l = strlen(de->d_name); if (de->d_name[0] != '.' && l > 4 && l < 80 && !strcmp(de->d_name + l - 4, ".lib")) snprintf(names[nn++], 80, "%s", de->d_name); }
        closedir(d);
        qsort(names, nn, 80, pnl_live_cmp);
        unsigned added = 0, n = atomic_load(&g_nlive);
        for (unsigned i = 0; i < nn && n < PNL_LIVE_MAX && g_nlive_seen < 2 * PNL_LIVE_MAX; i++) {
            int seen = 0; for (unsigned k = 0; k < g_nlive_seen; k++) if (!strcmp(g_live_seen[k], names[i])) { seen = 1; break; }
            if (seen) continue;
            snprintf(g_live_seen[g_nlive_seen++], 80, "%s", names[i]);
            char p[1200], err[256] = ""; snprintf(p, sizeof p, "%s/%s", dir, names[i]);
            vka_shlib *L = &g_live[n];
            if (!vka_shlib_open(L, p, DMSH_CHAIN, DMSH_VK_CHAIN, DM_GAME_ID, DMSH_VK_ABI, err, sizeof err)) { VRED("live shader library %s refused: %s", p, err); continue; }
            if (L->differs != g_lib.differs || L->h->subgroup_size != g_lib.h->subgroup_size || L->h->ssbo_align != g_lib.h->ssbo_align) {
                VRED("live shader library %s refused: made for other translator answers or another ABI than the game's library", p); vka_shlib_close(L); continue; }
            VLOG("live shader library %s: %u shaders made while the game runs, searched after the game's", p, L->h->entry_count);
            atomic_store_explicit(&g_nlive, ++n, memory_order_release); added++;
        }
        if (added) atomic_fetch_add(&pnl_live_gen, 1);
    }
    pthread_mutex_unlock(&mu);
}
#endif
'''

LIVE_EDITS = [
    ('dm/gfx/vk_android/vka_shader.c',
     'static const dmsh_vk_entry *lib_find(uint64_t key, const vka_shlib **L) {\n',
     LIVE_C + 'static const dmsh_vk_entry *lib_find(uint64_t key, const vka_shlib **L) {\n'),
    ('dm/gfx/vk_android/vka_shader.c',
     '    for (unsigned i = 0; !e && i < g_nmlib; i++) if ((e = vka_shlib_find(&g_mlib[i], key))) *L = &g_mlib[i];\n    return e;\n',
     '    for (unsigned i = 0; !e && i < g_nmlib; i++) if ((e = vka_shlib_find(&g_mlib[i], key))) *L = &g_mlib[i];\n'
     '#ifdef PEANUTS_LINUX\n    if (!e) e = pnl_live_find(key, L);   // PNL: shaders made while the game runs (above)\n#endif\n    return e;\n'),
    ('dm/gfx/vk_android/vka_shader.c',
     "    mod_libs_load();   // PEANUTS: the mods' own shaders (above)\n",
     "    mod_libs_load();   // PEANUTS: the mods' own shaders (above)\n#ifdef PEANUTS_LINUX\n    pnl_live_poll();   // PNL: the live libraries made in earlier runs\n#endif\n"),
    ('dm/gfx/vk_android/vka_draw.c',
     '    uint64_t sr = p->serial; typeof(g_pm[0]) *m = &g_pm[(sr ^ sr >> 6) & 63];\n',
     '#ifdef PEANUTS_LINUX   // PNL: a live shader library opened (vka_shader.c pnl_live_poll): the cached programs are looked up again, a missing shader may be there now\n'
     '    { extern void pnl_live_poll(void); extern _Atomic unsigned pnl_live_gen; static unsigned gen; pnl_live_poll();\n'
     '      unsigned g = atomic_load_explicit(&pnl_live_gen, memory_order_relaxed); if (g != gen) { memset(g_pm, 0, sizeof g_pm); gen = g; } }\n'
     '#endif\n'
     '    uint64_t sr = p->serial; typeof(g_pm[0]) *m = &g_pm[(sr ^ sr >> 6) & 63];\n'),
]
EDITS += LIVE_EDITS


# DRAGON BALL XENOVERSE 2: copies into a texture are mirrored into its storage (DM_VK_B2T_MIRROR, which its text and pictures need), but one small texture it copies
# into many times a second kept the mirror writing the game's memory and its pending GPU writes in the books all the time; after 2 to 14 minutes the models burst into
# spikes and the rest went black (with DM_VK_B2T_MIRROR=0 no burst in 8.5 minutes, but garbled text and pictures). PNL_B2T_REPEAT_FRAMES=<n>: a copy into storage the
# mirror wrote within the last n frames is not mirrored (the copy stands alone, as with the mirror off); one-off copies (glyph caches, pictures) still are
EDITS += [
    ('dm/gfx/vk_android/vka_tex.c',
     '    #undef B2T_SKIP\n    vka_barrier(cb);   // the source: written by the transfers before it; the storage: read by the copies before it\n',
     '    #undef B2T_SKIP\n'
     '#ifdef PEANUTS_LINUX\n'
     '    {   static int win = -1; if (win < 0) { const char *e = getenv("PNL_B2T_REPEAT_FRAMES"); win = e ? atoi(e) : 0; }   // PNL (scripts/patch_upstream.py): repeated copies left alone\n'
     '        if (win > 0) {\n'
     '            uint64_t vka_frame(void); uint64_t fr = vka_frame(), key = (uint64_t)(uintptr_t)t->mem + base + ((uint64_t)level << 56) + ((uint64_t)layer << 48);\n'
     '            static struct { uint64_t key, last; uint32_t n; } tab[1024]; static _Atomic unsigned long long nskip;\n'
     '            unsigned h = (unsigned)(((key >> 8) ^ (key >> 40)) * 0x9E3779B1u) & 1023u, slot = h;\n'
     '            for (unsigned p = 0; p < 8; p++) { unsigned q = (h + p) & 1023u; if (tab[q].key == key || !tab[q].key) { slot = q; break; } }\n'
     '            int rep = tab[slot].key == key && tab[slot].n && fr >= tab[slot].last && fr - tab[slot].last <= (uint64_t)win;\n'
     '            unsigned gap = tab[slot].key == key && fr >= tab[slot].last ? (unsigned)(fr - tab[slot].last) : 0;\n'
     '            if (tab[slot].key != key) { tab[slot].key = key; tab[slot].n = 0; }\n'
     '            tab[slot].last = fr; tab[slot].n++;\n'
     '            if (rep) {\n'
     '                unsigned long long k = atomic_fetch_add(&nskip, 1) + 1;\n'
     '                if (k <= 8 || !(k & (k - 1))) VLOG("buffer -> texture copy into serial %llu %ux%u format %#x level %u layer %u: not mirrored, its storage %p+%#llx was mirrored %u frames ago (PNL_B2T_REPEAT_FRAMES=%d; %llu such copies so far)",\n'
     '                    (unsigned long long)im->serial, im->w, im->h, t->d.format, level, layer, (void *)t->mem, (unsigned long long)base, gap, win, k);\n'
     '                return 0;\n'
     '            }\n'
     '        }\n'
     '    }\n'
     '#endif\n'
     '    vka_barrier(cb);   // the source: written by the transfers before it; the storage: read by the copies before it\n'),
    ('dm/gfx/vk_android/vka_draw.c',
     'static int stage_writes(const vka_dstate *d, int st, const vka_shader *sh, const vka_res *r, int n, int pool, c0_at *c0) {\n',
     '#ifdef PEANUTS_LINUX\n// PNL (scripts/patch_upstream.py): PNL_VX_SCAN=<n> (diagnostic, default 0 = off): every n-th frame, the data the vertex-side stages read is scanned for absurd floats\n// (NaN, infinite, or |x| >= 2^24): DRAGON BALL XENOVERSE 2\'s models burst into spikes after some minutes on Turnip, and no log line showed why. Two kinds:\n// - float vertex attributes (R32*_SFLOAT) of the bound streams: real positions and weights are never absurd, so every hit is logged (frame, stream, location, address)\n// - the uniform and storage buffers a vertex / geometry / tessellation shader binds: these hold ints and packed data too, so per (shader, binding) the most absurd\n//   words seen is kept, and a scan with more than before (after the first 16 scans of it) is logged: bone matrices gone bad show as a new high\n// At most 8 MiB read a scanned frame, 400 hit lines in all; a summary every 10 s. On the replay thread\ntypedef struct { uint64_t key; uint32_t bind, scans, maxbad, used; } pnl_vx_e;\nenum { PNL_VX_N = 16384, PNL_VX_SEEN = 4096 };\nstatic pnl_vx_e g_pnl_vx[PNL_VX_N];\nstatic uint64_t g_pnl_vx_seen[PNL_VX_SEEN], g_pnl_vx_seenf[PNL_VX_SEEN];\nstatic uint64_t g_pnl_vx_f = UINT64_MAX, g_pnl_vx_fbytes, g_pnl_vx_bytes, g_pnl_vx_n, g_pnl_vx_vbn, g_pnl_vx_ubhit, g_pnl_vx_vbhit, g_pnl_vx_t, g_pnl_vx_vs;\nstatic int g_pnl_vx_lines, g_pnl_vx_dumps;\nstatic uint32_t g_pnl_vx_buf[16384];\nstatic struct { uint64_t h, frame, first, sum; int trapped; } g_pnl_vx_clean[16384];   // vertex streams (address, size) last scanned with no absurd float, and when; since when its bytes stayed the same (sum), and whether its pages were trapped (PNL_VX_TRAP)\n__attribute__((weak)) int pnl_vtrap_arm(uint64_t lo, uint64_t hi);   // crash.c\nstatic uint64_t g_pnl_vx_armf; static int g_pnl_vx_arms, g_pnl_vx_clines, g_pnl_vx_cdumps;   // (changed streams: lines and dumps of their own, so the absurd hits keep theirs)\nextern uint64_t g_t0_ns __attribute__((weak));\nstatic double pnl_vx_secs(void) { return &g_t0_ns ? (now_ns() - g_t0_ns) / 1e9 : 0.0; }   // as DM_FSLOG\'s first column\nstatic int pnl_vx_frame(void) {   // 1 = this frame is scanned and its byte budget is not spent\n    static int every = -1;\n    if (every < 0) { const char *e = getenv("PNL_VX_SCAN"); every = e ? atoi(e) : 0; if (every < 0) every = 0;\n        if (every) VLOG("PNL_VX_SCAN=%d: every %d-th frame the vertex-side buffers and float vertex attributes are scanned for NaN, infinite and huge values", every, every); }\n    if (!every) return 0;\n    uint64_t f = vka_frame();\n    if (f % (uint64_t)every) return 0;\n    if (f != g_pnl_vx_f) {\n        g_pnl_vx_f = f; g_pnl_vx_fbytes = 0;\n        uint64_t now = now_ns();\n        if (!g_pnl_vx_t) g_pnl_vx_t = now;\n        else if (now - g_pnl_vx_t >= 10000000000ull) {\n            VLOG("PNL vx: up to frame %llu (%.0f s): %llu buffer scans and %llu vertex stream scans, %.1f MiB read; absurd values: %llu buffer new highs, %llu vertex attribute hits (all so far)",\n                 (unsigned long long)f, pnl_vx_secs(), (unsigned long long)g_pnl_vx_n, (unsigned long long)g_pnl_vx_vbn, g_pnl_vx_bytes / 1048576.0, (unsigned long long)g_pnl_vx_ubhit, (unsigned long long)g_pnl_vx_vbhit);\n            g_pnl_vx_t = now;\n        }\n    }\n    return g_pnl_vx_fbytes < (8u << 20);\n}\nstatic int pnl_vx_bad(uint32_t w) { uint32_t ex = (w >> 23) & 0xFF; return ex >= 127 + 24; }   // NaN, infinite (0xFF) or |x| >= 2^24\nstatic int pnl_vx_seen(uint64_t h) {   // 1 = this (shader, range) was scanned this frame already\n    uint32_t s = (uint32_t)(h >> 40) % PNL_VX_SEEN;\n    if (g_pnl_vx_seenf[s] == g_pnl_vx_f + 1 && g_pnl_vx_seen[s] == h) return 1;\n    g_pnl_vx_seenf[s] = g_pnl_vx_f + 1; g_pnl_vx_seen[s] = h; return 0;\n}\nstatic void pnl_vx_buf(uint64_t key, int st, const vka_res *r, int storage) {\n    if (st == 0) g_pnl_vx_vs = key;\n    if (st == 1 || st == 5 || !r->addr || !pnl_vx_frame()) return;\n    uint64_t n = r->size;\n    if (!n) { if (storage) return; n = 65536; }\n    if (n > sizeof g_pnl_vx_buf) n = sizeof g_pnl_vx_buf;\n    n &= ~(uint64_t)3; if (!n) return;\n    uint64_t h = (key * 0x9E3779B97F4A7C15ull) ^ r->addr ^ ((uint64_t)r->binding << 52) ^ n;\n    if (pnl_vx_seen(h)) return;\n    if (!cpu_read(r->addr, g_pnl_vx_buf, (size_t)n)) return;\n    g_pnl_vx_fbytes += n; g_pnl_vx_bytes += n; g_pnl_vx_n++;\n    uint32_t bad = 0, first = UINT32_MAX, nw = (uint32_t)(n / 4);\n    for (uint32_t i = 0; i < nw; i++) if (pnl_vx_bad(g_pnl_vx_buf[i])) { bad++; if (first == UINT32_MAX) first = i; }\n    uint32_t slot = (uint32_t)(((key ^ (key >> 29)) * 0xBF58476D1CE4E5B9ull + r->binding * 0x94D049BBu + (uint32_t)st) >> 20) & (PNL_VX_N - 1);\n    pnl_vx_e *e = NULL;\n    for (int p = 0; p < 16; p++) {\n        pnl_vx_e *c = &g_pnl_vx[(slot + p) & (PNL_VX_N - 1)];\n        if (!c->used) { *c = (pnl_vx_e){key, ((uint32_t)st << 16) | r->binding, 0, 0, 1}; e = c; break; }\n        if (c->key == key && c->bind == (((uint32_t)st << 16) | r->binding)) { e = c; break; }\n    }\n    if (!e) return;\n    e->scans++;\n    if (bad <= e->maxbad) return;\n    uint32_t before = e->maxbad; e->maxbad = bad;\n    if (e->scans <= 16) return;   // its usual content is still being learned\n    g_pnl_vx_ubhit++;\n    if (g_pnl_vx_lines >= 400) return;\n    g_pnl_vx_lines++;\n    float fv; memcpy(&fv, &g_pnl_vx_buf[first], 4);\n    VLOG("PNL vx: frame %llu: shader %016llx stage %d binding %u, %s buffer %#llx+%#llx: %u absurd words (NaN, infinite or |x| >= 2^24), before at most %u in %u scans; the first at word %u: %#x (%g)",\n         (unsigned long long)g_pnl_vx_f, (unsigned long long)key, st, r->binding, storage ? "storage" : "uniform", (unsigned long long)r->addr, (unsigned long long)n, bad, before, e->scans - 1,\n         first, g_pnl_vx_buf[first], (double)fv);\n}\nstatic void pnl_vx_stream(uint32_t stream, uint64_t addr, uint64_t size, uint32_t stride, const VkVertexInputAttributeDescription2EXT *a, uint32_t na) {\n    if (!addr || !size || !pnl_vx_frame()) return;\n    uint32_t nf[32], off[32], loc[32], k = 0;\n    for (uint32_t i = 0; i < na && k < 32; i++) {\n        if (a[i].binding != stream) continue;\n        uint32_t c = a[i].format == VK_FORMAT_R32_SFLOAT ? 1 : a[i].format == VK_FORMAT_R32G32_SFLOAT ? 2 : a[i].format == VK_FORMAT_R32G32B32_SFLOAT ? 3 : a[i].format == VK_FORMAT_R32G32B32A32_SFLOAT ? 4 : 0;\n        if (c) { nf[k] = c; off[k] = a[i].offset; loc[k] = a[i].location; k++; }\n    }\n    if (!k) return;\n    uint64_t n = size < sizeof g_pnl_vx_buf ? size : sizeof g_pnl_vx_buf;\n    uint64_t h = 0xA5A5A5A5ull ^ addr ^ ((uint64_t)stream << 52) ^ n ^ ((uint64_t)stride << 32);\n    if (pnl_vx_seen(h)) return;\n    if (!cpu_read(addr, g_pnl_vx_buf, (size_t)n)) return;\n    g_pnl_vx_fbytes += n; g_pnl_vx_bytes += n; g_pnl_vx_vbn++;\n    const uint8_t *b = (const uint8_t *)g_pnl_vx_buf;\n    uint64_t nv = stride ? n / stride : 1;\n    uint64_t ch = addr ^ (size << 40) ^ ((uint64_t)stride << 20); uint32_t ci = (uint32_t)((ch * 0x9E3779B97F4A7C15ull) >> 50);   // (16384 slots)\n    int anybad = 0;\n    for (uint32_t j = 0; j < k; j++) {\n        uint32_t bad = 0, firstv = 0, firstw = 0, vals = 0;\n        for (uint64_t v = 0; v < nv; v++) {\n            uint64_t o = v * stride + off[j];\n            if (o + 4u * nf[j] > n) break;\n            for (uint32_t c = 0; c < nf[j]; c++) { uint32_t w; memcpy(&w, b + o + 4 * c, 4); vals++; if (pnl_vx_bad(w)) { if (!bad) { firstv = (uint32_t)v; firstw = w; } bad++; } }\n        }\n        if (!bad) continue;\n        anybad = 1;\n        g_pnl_vx_vbhit++;\n        if (g_pnl_vx_lines >= 400) continue;\n        g_pnl_vx_lines++;\n        float fv; memcpy(&fv, &firstw, 4);\n        uint64_t cf = g_pnl_vx_clean[ci].h == ch ? g_pnl_vx_clean[ci].frame : 0;\n        char was[160]; if (cf) snprintf(was, sizeof was, "it was clean when scanned at frame %llu%s", (unsigned long long)cf, g_pnl_vx_clean[ci].trapped == 1 ? " (its pages were trapped from then: PNL vx trap)" : ""); else snprintf(was, sizeof was, "never scanned clean before");\n        VLOG("PNL vx: frame %llu (%.2f s): vertex stream %u at %#llx+%#llx (stride %u), float attribute location %u (%u components at offset %u): %u absurd values of %u in the first %llu vertices, the first at vertex %u: %#x (%g); %s; the last vertex shader bound %016llx",\n             (unsigned long long)g_pnl_vx_f, pnl_vx_secs(), stream, (unsigned long long)addr, (unsigned long long)size, stride, loc[j], nf[j], off[j], bad, vals, (unsigned long long)nv, firstv, firstw, (double)fv,\n             was, (unsigned long long)g_pnl_vx_vs);\n        if (8 * bad >= vals && cf && g_pnl_vx_dumps < 10) {   // an eighth or more absurd (a buffer overwritten, not a packed value read as a float): what touched its memory\n            g_pnl_vx_dumps++;\n            { uint64_t o = (uint64_t)firstv * stride; if (o + 64 > n) o = n >= 64 ? n - 64 : 0; const uint32_t *wv = (const uint32_t *)(b + (o & ~3ull));   // what the bytes are now (a fill, texture texels, other vertices)\n              fprintf(stderr, "[dm] PNL vx: the bytes at %#llx now:", (unsigned long long)(addr + (o & ~3ull))); for (int q = 0; q < 16 && (o & ~3ull) + 4u * q + 4 <= n; q++) fprintf(stderr, " %08x", wv[q]); fprintf(stderr, "\\n"); }\n            extern void pnl_pev_dump(uint64_t, uint64_t) __attribute__((weak)); extern void pnl_gw_dump(uint64_t, uint64_t) __attribute__((weak));\n            extern void pnl_wb_dump(uint64_t, uint64_t) __attribute__((weak)); extern void pnl_swap_dump(uint64_t, uint64_t) __attribute__((weak));\n            uint64_t lo = addr, hi = addr + size;\n            if (pnl_pev_dump) { fprintf(stderr, "[dm] PNL vx: memory pools made and finalized over %#llx+%#llx, newest first:\\n", (unsigned long long)lo, (unsigned long long)size); pnl_pev_dump(lo, hi); }\n            if (pnl_swap_dump) { fprintf(stderr, "[dm] PNL vx: placed-memory swaps (placements, joins, give-backs) over it, newest first:\\n"); pnl_swap_dump(lo, hi); }\n            if (pnl_gw_dump) { fprintf(stderr, "[dm] PNL vx: GPU writes recorded over it:\\n"); pnl_gw_dump(lo, hi); }\n            if (pnl_wb_dump) { fprintf(stderr, "[dm] PNL vx: copy-backs of GPU-drawn textures over it, newest first:\\n"); pnl_wb_dump(lo, hi); }\n            { extern void pnl_vtrap_dump(uint64_t, uint64_t) __attribute__((weak)); if (pnl_vtrap_dump) { fprintf(stderr, "[dm] PNL vx: trapped CPU writes over it (PNL_VX_TRAP), newest first:\\n"); pnl_vtrap_dump(lo, hi); } }\n            { extern void pnl_tex_dump(uint64_t, uint64_t) __attribute__((weak)); if (pnl_tex_dump) { fprintf(stderr, "[dm] PNL vx: textures over it or ending just before it, newest first:\\n"); pnl_tex_dump(lo, hi); } }\n        }\n    }\n    if (!anybad) {\n        uint64_t sum = 0xcbf29ce484222325ull; const uint64_t *q = (const uint64_t *)b; for (uint64_t i = 0; i < n / 8; i++) sum = (sum ^ q[i]) * 0x100000001b3ull;\n        if (g_pnl_vx_clean[ci].h == ch && g_pnl_vx_clean[ci].sum != sum && g_pnl_vx_clean[ci].frame - g_pnl_vx_clean[ci].first >= 300 && g_pnl_vx_clines < 150) {   // the same bytes for 300 frames, now other (still sane) bytes: a model changed under its draws (vertices off but not absurd: sheets and stretched faces)\n            g_pnl_vx_clines++;\n            VLOG(\"PNL vx: frame %llu (%.2f s): vertex stream %u at %#llx+%#llx (stride %u) changed: its bytes were the same from frame %llu to %llu; the last vertex shader bound %016llx\", (unsigned long long)g_pnl_vx_f, pnl_vx_secs(), stream,\n                 (unsigned long long)addr, (unsigned long long)size, stride, (unsigned long long)g_pnl_vx_clean[ci].first, (unsigned long long)g_pnl_vx_clean[ci].frame, (unsigned long long)g_pnl_vx_vs);\n            if (g_pnl_vx_cdumps < 4) { g_pnl_vx_cdumps++;\n                extern void pnl_pev_dump(uint64_t, uint64_t) __attribute__((weak)); extern void pnl_gw_dump(uint64_t, uint64_t) __attribute__((weak));\n                extern void pnl_wb_dump(uint64_t, uint64_t) __attribute__((weak)); extern void pnl_swap_dump(uint64_t, uint64_t) __attribute__((weak));\n                const uint32_t *wv = (const uint32_t *)b; fprintf(stderr, \"[dm] PNL vx: its first bytes now:\"); for (int q = 0; q < 16 && 4u * q + 4 <= n; q++) fprintf(stderr, \" %08x\", wv[q]); fprintf(stderr, \"\\n\");\n                if (pnl_pev_dump) { fprintf(stderr, \"[dm] PNL vx: memory pools made and finalized over it, newest first:\\n\"); pnl_pev_dump(addr, addr + size); }\n                if (pnl_swap_dump) { fprintf(stderr, \"[dm] PNL vx: placed-memory swaps over it, newest first:\\n\"); pnl_swap_dump(addr, addr + size); }\n                if (pnl_gw_dump) { fprintf(stderr, \"[dm] PNL vx: GPU writes recorded over it:\\n\"); pnl_gw_dump(addr, addr + size); }\n                if (pnl_wb_dump) { fprintf(stderr, \"[dm] PNL vx: copy-backs of GPU-drawn textures over it, newest first:\\n\"); pnl_wb_dump(addr, addr + size); }\n                { extern void pnl_vtrap_dump(uint64_t, uint64_t) __attribute__((weak)); if (pnl_vtrap_dump) { fprintf(stderr, \"[dm] PNL vx: trapped CPU writes over it (PNL_VX_TRAP), newest first:\\n\"); pnl_vtrap_dump(addr, addr + size); } }\n                { extern void pnl_tex_dump(uint64_t, uint64_t) __attribute__((weak)); if (pnl_tex_dump) { fprintf(stderr, \"[dm] PNL vx: textures over it or ending just before it, newest first:\\n\"); pnl_tex_dump(addr, addr + size); } } }\n        }\n        if (g_pnl_vx_clean[ci].h != ch || g_pnl_vx_clean[ci].sum != sum) { g_pnl_vx_clean[ci].h = ch; g_pnl_vx_clean[ci].sum = sum; g_pnl_vx_clean[ci].first = g_pnl_vx_f; g_pnl_vx_clean[ci].trapped = 0; }\n        g_pnl_vx_clean[ci].frame = g_pnl_vx_f;\n        if (g_pnl_vx_armf != g_pnl_vx_f) { g_pnl_vx_armf = g_pnl_vx_f; g_pnl_vx_arms = 0; }\n        if (pnl_vtrap_arm && !g_pnl_vx_clean[ci].trapped && g_pnl_vx_f - g_pnl_vx_clean[ci].first >= 300 && size >= 8192 && g_pnl_vx_arms < 8) {   // the same bytes for 300 frames: static model data\n            g_pnl_vx_arms++; g_pnl_vx_clean[ci].trapped = pnl_vtrap_arm(addr, addr + size) ? 1 : 2; }\n    }\n}\n#endif\nstatic int stage_writes(const vka_dstate *d, int st, const vka_shader *sh, const vka_res *r, int n, int pool, c0_at *c0) {\n'),
    ('dm/gfx/vk_android/vka_mem.c',
     'enum { NHIST = 64 };\n',
     'enum { NHIST = 8192 };   // PNL: 64 upstream; more for pnl_swap_dump (a level change makes thousands)\n'),
    ('dm/gfx/vk_android/vka_mem.c',
     'static struct { uintptr_t lo, hi; uint64_t end; void *by; } g_swhist[NHIST]; static unsigned g_nswhist; static void *g_sw_by;\n',
     'static struct { uintptr_t lo, hi; uint64_t end; void *by; } g_swhist[NHIST]; static unsigned g_nswhist; static void *g_sw_by;\n#ifdef PEANUTS_LINUX\n// PNL (scripts/patch_upstream.py, PNL_VX_SCAN): the recorded swaps over [lo, hi), newest first, with their age (read without the lock: a diagnostic)\nvoid pnl_swap_dump(uint64_t lo, uint64_t hi) {\n    uint64_t now = mono_ns(); unsigned n = g_nswhist, shown = 0;\n    for (unsigned i = 0; i < NHIST && i < n && shown < 16; i++) {\n        unsigned h = (n - 1 - i) % NHIST;\n        if (g_swhist[h].hi <= lo || g_swhist[h].lo >= hi) continue;\n        shown++;\n        fprintf(stderr, "[dm]   swap %#lx-%#lx (%.2f MiB) ended %.3f s ago\\n", (unsigned long)g_swhist[h].lo, (unsigned long)g_swhist[h].hi, (g_swhist[h].hi - g_swhist[h].lo) / 1048576.0,\n                g_swhist[h].end && now > g_swhist[h].end ? (now - g_swhist[h].end) / 1e9 : 0.0);\n    }\n    if (!shown) fprintf(stderr, "[dm]   none in the last %u swaps\\n", n < NHIST ? n : (unsigned)NHIST);\n}\n#endif\n'),
    ('dm/gfx/vk_android/vka_draw.c',
     '                if (ok && !storage) ub_peek_note(sh->key, st, &r[i]);\n',
     '                if (ok && !storage) ub_peek_note(sh->key, st, &r[i]);\n#ifdef PEANUTS_LINUX\n                if (ok) pnl_vx_buf(sh->key, st, &r[i], storage);   // PNL: PNL_VX_SCAN (above)\n#endif\n'),
    ('dm/gfx/vk_android/vka_draw.c',
     '        uint64_t addr = d->vbuf[st].address, size = d->vbuf[st].size;\n',
     '        uint64_t addr = d->vbuf[st].address, size = d->vbuf[st].size;\n#ifdef PEANUTS_LINUX\n        pnl_vx_stream(st, addr, size, d->stream[st].stride, VI.a, VI.na);   // PNL: PNL_VX_SCAN (stage_writes)\n#endif\n'),
    ('dm/host/crash.c', 'static _Atomic unsigned g_pnl_skips;\n', '// PNL (scripts/patch_upstream.py): PNL_VX_TRAP=1 (diagnostic, with PNL_VX_SCAN): DRAGON BALL XENOVERSE 2\'s model vertex data, clean for minutes, is overwritten by a CPU write\n// (no GPU write, copy-back, pool swap or file read over it: 0x55555555 in 16-byte records). The vertex detector (vka_draw.c) keeps up to 256 traps armed: the whole pages inside a\n// stream whose bytes stayed the same for 300 frames are made read-only, and the first write there is logged with the writer\'s pc, lr, registers and frame chain (a writer\n// already named gets one short line). The fault hooks (the dirty tracker, a pool swap) then see the write as before; if none claims it, the pages are made writable again.\n// A host write prepared over such pages (dm_guest_write_prepare: a file read) is logged with its caller and the pages made writable first\nenum { PNL_VT_N = 1024, PNL_VTF = 1024 };\nint pnl_ti_find(uint64_t lo, uint64_t *mem, uint64_t *end, char *d, size_t n) __attribute__((weak));   // hle_nvn.c: traps past a texture\nstatic _Atomic int g_pnl_te_n, g_pnl_te_in;\nstatic _Atomic uint64_t g_pnl_vt_lo[PNL_VT_N], g_pnl_vt_hi[PNL_VT_N]; static _Atomic int g_pnl_vt_fires, g_pnl_vt_armed, g_pnl_vt_npc;\nstatic uint64_t g_pnl_vt_pc[64], g_pnl_vt_lr[64];\n// Every fired trap (and every trap taken off for a swap or join: pc 0) in a ring with its writer\'s frame chain: a writer named before writes again unlogged, so when a\n// stream goes bad (vka_draw.c) the writes over its pages are dumped from here (pnl_vtrap_dump): the game\'s loader writing over a model still drawn shows there\nuint64_t vka_frame(void) __attribute__((weak));\ntypedef struct { uint64_t lo, hi, a, pc, lr, frame, x0, x2, ra[10]; int host; } pnl_vtf;\nstatic pnl_vtf g_pnl_vtf[1024]; static _Atomic uint64_t g_pnl_vtfn;\nstatic void pnl_vtf_note(uint64_t lo, uint64_t hi, uint64_t a, uint64_t pc, uint64_t lr, uint64_t fp, uint64_t x0, uint64_t x2, int host) {\n    uint64_t k = atomic_fetch_add(&g_pnl_vtfn, 1); pnl_vtf *e = &g_pnl_vtf[k % PNL_VTF]; memset(e, 0, sizeof *e);\n    e->lo = lo; e->hi = hi; e->a = a; e->pc = pc; e->lr = lr; e->x0 = x0; e->x2 = x2; e->host = host; e->frame = vka_frame ? vka_frame() : 0;\n    for (int i = 0; i < 10 && fp && !(fp & 7); i++) { uint64_t w[2]; if (plat_mem_read(fp, w, sizeof w)) break; e->ra[i] = w[1]; if (w[0] <= fp) break; fp = w[0]; }\n}\nvoid pnl_vtrap_dump(uint64_t lo, uint64_t hi) {   // the recorded writes over [lo, hi), newest first\n    uint64_t n = atomic_load(&g_pnl_vtfn), m = n < PNL_VTF ? n : PNL_VTF; int shown = 0;\n    for (uint64_t i = 0; i < m && shown < 6; i++) {\n        const pnl_vtf *e = &g_pnl_vtf[(n - 1 - i) % PNL_VTF];\n        if (e->hi <= lo || e->lo >= hi) continue;\n        shown++;\n        if (!e->pc && !e->host) { fprintf(stderr, "[dm]   frame %llu: its trap over %#llx+%#llx was taken off for a pool swap or join (not a write)\\n", (unsigned long long)e->frame, (unsigned long long)e->lo, (unsigned long long)(e->hi - e->lo)); continue; }\n        fprintf(stderr, "[dm]   frame %llu: %s write at %#llx (trapped pages %#llx+%#llx), x0=%#llx x2=%#llx, by", (unsigned long long)e->frame, e->host ? "a host" : "a", (unsigned long long)e->a,\n                (unsigned long long)e->lo, (unsigned long long)(e->hi - e->lo), (unsigned long long)e->x0, (unsigned long long)e->x2);\n        crash_off("pc", e->pc); if (e->lr) crash_off("lr", e->lr); fprintf(stderr, "\\n[dm]     chain:"); for (int j = 0; j < 10 && e->ra[j]; j++) crash_off("", e->ra[j]); fprintf(stderr, "\\n");\n    }\n    if (!shown) fprintf(stderr, "[dm]   none recorded (of the last %llu trapped writes)\\n", (unsigned long long)m);\n}\nuint64_t vka_frame(void) __attribute__((weak));\nstatic int pnl_vtrap_on(void) { static int on = -1; if (on < 0) { const char *e = getenv("PNL_VX_TRAP"); on = e && atoi(e) > 0; } return on; }\nint pnl_vtrap_arm(uint64_t lo, uint64_t hi) {   // the pages inside [lo, hi); 1 = armed. On the replay thread only\n    if (!pnl_vtrap_on()) return 0;\n    uint64_t a = (lo + 4095) & ~4095ull, b = hi & ~4095ull;\n    if (b <= a) return 0;\n    for (int i = 0; i < PNL_VT_N; i++) {\n        if (atomic_load(&g_pnl_vt_hi[i])) continue;\n        atomic_store(&g_pnl_vt_lo[i], a);\n        if (mprotect((void *)(uintptr_t)a, b - a, PROT_READ)) return 0;\n        atomic_store(&g_pnl_vt_hi[i], b);\n        int n = atomic_fetch_add(&g_pnl_vt_armed, 1) + 1;\n        if (n <= 4 || n % 64 == 0) fprintf(stderr, "[dm] PNL vx trap: model vertex pages %#llx+%#llx made read-only (%d armed so far): the first write there is logged\\n", (unsigned long long)a, (unsigned long long)(b - a), n);\n        return 1;\n    }\n    return 0;\n}\nstatic int pnl_vtrap_take(uint64_t lo, uint64_t hi, uint64_t *tlo, uint64_t *thi) {   // a trap over [lo, hi): disarmed (its pages not touched), 1 = there was one\n    for (int i = 0; i < PNL_VT_N; i++) {\n        uint64_t h = atomic_load(&g_pnl_vt_hi[i]); if (!h) continue;\n        uint64_t l = atomic_load(&g_pnl_vt_lo[i]); if (hi <= l || lo >= h) continue;\n        if (!atomic_compare_exchange_strong(&g_pnl_vt_hi[i], &h, 0)) continue;\n        *tlo = l; *thi = h; return 1;\n    }\n    return 0;\n}\nstatic int pnl_vtrap_fault(siginfo_t *si, ucontext_t *uc, int is_write) {\n    uint64_t a = (uint64_t)(uintptr_t)si->si_addr, lo, hi;\n    if (!is_write || !pnl_vtrap_take(a, a + 1, &lo, &hi)) return 0;\n    int k = atomic_fetch_add(&g_pnl_vt_fires, 1) + 1, seen = 0;\n    uint64_t pc = PLAT_UC_PC(uc), lr = PLAT_UC_LR(uc); int np = atomic_load(&g_pnl_vt_npc);\n    for (int j = 0; j < np && j < 64; j++) if (g_pnl_vt_pc[j] == pc && g_pnl_vt_lr[j] == lr) seen = 1;\n    if (!seen && np < 64) { g_pnl_vt_pc[np] = pc; g_pnl_vt_lr[np] = lr; atomic_store(&g_pnl_vt_npc, np + 1); }\n    unsigned long long fr = vka_frame ? (unsigned long long)vka_frame() : 0;\n    pnl_vtf_note(lo, hi, a, pc, lr, PLAT_UC_FP(uc), PLAT_UC_X(uc, 0), PLAT_UC_X(uc, 2), 0);\n    { uint64_t tm, te; char td[192];\n      if (pnl_ti_find && pnl_ti_find(lo, &tm, &te, td, sizeof td)) {\n        uint64_t x0 = PLAT_UC_X(uc, 0); int in = x0 >= tm && x0 < te, n = atomic_fetch_add(&g_pnl_te_n, 1) + 1, ni = in ? atomic_fetch_add(&g_pnl_te_in, 1) + 1 : 0;\n        if ((!in && n <= 250) || (in && ni <= 100)) {\n            fprintf(stderr, "[dm] PNL tex end #%d (frame %llu): a write at %#llx, %#llx past the end of texture %s at %#llx+%#llx%s:", n, fr, (unsigned long long)a, (unsigned long long)(a - te), td,\n                    (unsigned long long)tm, (unsigned long long)(te - tm), in ? ": A WRITE THAT STARTED INSIDE THE TEXTURE (x0) RUNS PAST ITS END" : "");\n            crash_off("pc", pc); crash_off("lr", lr); fprintf(stderr, "\\n[dm]  ");\n            for (int i = 0; i < 5; i++) fprintf(stderr, " x%d=%#llx", i, (unsigned long long)PLAT_UC_X(uc, i));\n            fprintf(stderr, "\\n"); if (in && ni <= 12) dm_backtrace(PLAT_UC_FP(uc));\n        }\n        for (int i = 0; i < g_nfault_hook; i++) if (g_fault_hook[i](si->si_addr, is_write, uc)) break;\n        mprotect((void *)(uintptr_t)lo, hi - lo, PROT_READ | PROT_WRITE);\n        return 1;\n      } }\n    if (!seen && k <= 40) {\n        fprintf(stderr, "[dm] PNL vx trap #%d (frame %llu): a write to model vertex data at %#llx (pages %#llx+%#llx) by a new writer:", k, fr, (unsigned long long)a, (unsigned long long)lo, (unsigned long long)(hi - lo));\n        crash_off("pc", pc); crash_off("lr", lr); fprintf(stderr, "\\n[dm]  ");\n        for (int i = 0; i < 9; i++) fprintf(stderr, " x%d=%#llx", i, (unsigned long long)PLAT_UC_X(uc, i));\n        fprintf(stderr, "\\n"); dm_backtrace(PLAT_UC_FP(uc));\n        { uint64_t sp = PLAT_UC_SP(uc), w[48]; if (!plat_mem_read(sp, w, sizeof w)) { fprintf(stderr, "[dm]   stack scan:"); for (int i = 0; i < 48; i++) { module_t *m = module_of((void *)(uintptr_t)w[i]); if (m) crash_off("", w[i]); } fprintf(stderr, "\\n"); } }\n    } else if (k <= 80) { fprintf(stderr, "[dm] PNL vx trap #%d (frame %llu): a write at %#llx (pages %#llx+%#llx) by a writer named before:", k, fr, (unsigned long long)a, (unsigned long long)lo, (unsigned long long)(hi - lo)); crash_off("pc", pc); crash_off("lr", lr); fprintf(stderr, "\\n"); }\n    for (int i = 0; i < g_nfault_hook; i++) if (g_fault_hook[i](si->si_addr, is_write, uc)) break;   // the dirty tracker or a pool swap protected these pages too: it sees the write first\n    mprotect((void *)(uintptr_t)lo, hi - lo, PROT_READ | PROT_WRITE);   // then writable in any case (a claim that left them read-only faulted the writer forever: v1.3.218 froze)\n    return 1;\n}\nvoid pnl_vtrap_clear(uint64_t lo, uint64_t hi) {   // vka_mem.c prot_runs: protections about to be read for a swap or join: the traps over [lo, hi) are taken off first (their\n    uint64_t tl, th;                                // read-only pages split the runs past what a join reads: "its protections could not be read", and a swap would put them back)\n    if (!atomic_load(&g_pnl_vt_armed)) return;\n    while (pnl_vtrap_take(lo, hi, &tl, &th)) { mprotect((void *)(uintptr_t)tl, th - tl, PROT_READ | PROT_WRITE); pnl_vtf_note(tl, th, 0, 0, 0, 0, 0, 0, 0); }\n}\nvoid pnl_vtrap_host(void *addr, size_t len, void *ra) {   // dm_guest_write_prepare: the host is about to write [addr, addr + len)\n    uint64_t lo, hi, a = (uint64_t)(uintptr_t)addr;\n    if (!len || !atomic_load(&g_pnl_vt_armed)) return;\n    while (pnl_vtrap_take(a, a + len, &lo, &hi)) {\n        int k = atomic_fetch_add(&g_pnl_vt_fires, 1) + 1;\n        pnl_vtf_note(lo, hi, a, (uint64_t)(uintptr_t)ra, 0, 0, a, len, 1);\n        { uint64_t tm, te; char td[192];\n          if (pnl_ti_find && pnl_ti_find(lo, &tm, &te, td, sizeof td)) {\n            int in = a >= tm && a < te, n = atomic_fetch_add(&g_pnl_te_n, 1) + 1;\n            if (n <= 250 || in) { fprintf(stderr, "[dm] PNL tex end #%d (frame %llu): a host write of %#zx bytes at %p over the page past texture %s at %#llx+%#llx%s, by", n, vka_frame ? (unsigned long long)vka_frame() : 0ull,\n                len, addr, td, (unsigned long long)tm, (unsigned long long)(te - tm), in ? ": IT STARTS INSIDE THE TEXTURE AND RUNS PAST ITS END" : ""); crash_off("", (uint64_t)(uintptr_t)ra); fprintf(stderr, "\\n"); }\n            mprotect((void *)(uintptr_t)lo, hi - lo, PROT_READ | PROT_WRITE); continue;\n          } }\n        if (k <= 80) { fprintf(stderr, "[dm] PNL vx trap #%d (frame %llu): a host write of %#zx bytes at %p prepared over model vertex pages %#llx+%#llx, by", k, vka_frame ? (unsigned long long)vka_frame() : 0ull, len, addr, (unsigned long long)lo, (unsigned long long)(hi - lo));\n            crash_off("", (uint64_t)(uintptr_t)ra); fprintf(stderr, "\\n"); }\n        mprotect((void *)(uintptr_t)lo, hi - lo, PROT_READ | PROT_WRITE);\n    }\n}\nstatic _Atomic unsigned g_pnl_skips;\n'),
    ('dm/host/crash.c', '        if (sig == SIGSEGV && pnl_trap_fault(si, uc, is_write)) return;\n', '        if (sig == SIGSEGV && pnl_trap_fault(si, uc, is_write)) return;\n        if (sig == SIGSEGV && pnl_vtrap_fault(si, uc, is_write)) return;\n'),
    ('dm/host/crash.c', 'void dm_guest_write_prepare(void *addr, size_t len) { for (int i = 0; i < g_nwrite_prep; i++) g_write_prep[i](addr, len); }', '#ifdef PEANUTS_LINUX\nvoid pnl_vtrap_host(void *addr, size_t len, void *ra);   // PNL_VX_TRAP (below)\n#endif\nvoid dm_guest_write_prepare(void *addr, size_t len) {\n#ifdef PEANUTS_LINUX\n    pnl_vtrap_host(addr, len, __builtin_return_address(0));\n#endif\n    for (int i = 0; i < g_nwrite_prep; i++) g_write_prep[i](addr, len); }'),
    ('dm/gfx/vk_android/vka_mem.c', 'static int prot_runs(uintptr_t lo, uintptr_t hi, prun *out, int max) {\n', '#ifdef PEANUTS_LINUX\nvoid pnl_vtrap_clear(uint64_t lo, uint64_t hi) __attribute__((weak));   // crash.c PNL_VX_TRAP\n#endif\nstatic int prot_runs(uintptr_t lo, uintptr_t hi, prun *out, int max) {\n#ifdef PEANUTS_LINUX\n    if (pnl_vtrap_clear) pnl_vtrap_clear(lo, hi);\n#endif\n'),
    ('dm/gfx/nvn/hle_nvn.c', 'NVN(nvnTextureInitialize, NVNboolean, NVNtexture *t, const NVNtextureBuilder *b) {\n', '#ifdef PEANUTS_LINUX\n// PNL (scripts/patch_upstream.py, PNL_VX_SCAN): the last 16384 textures initialized over pool memory (storage start, the size TextureBuilderGetStorageSize answered, the\n// shape), dumped by the vertex detector over a model stream that went bad (vka_draw.c): DRAGON BALL XENOVERSE 2\'s overwritten model data reads as block-compressed texels\n// (0x55555555, 0x54545454, 0x55ffaaaa: BC index bytes), so a texture whose storage was answered too small spills into the model after it, or one placed over it\ntypedef struct { uint64_t mem, size, serial, frame; uint32_t w, h, d, levels; int fmt, target, flags, pkg; } pnl_tie;\nenum { PNL_NTI = 16384 };\nstatic pnl_tie g_pnl_ti[PNL_NTI]; static _Atomic uint64_t g_pnl_nti;\nuint64_t vka_frame(void) __attribute__((weak));\nint pnl_vtrap_arm(uint64_t lo, uint64_t hi) __attribute__((weak));\nstatic int pnl_vtrap_arm_ok(void) { static int on = -1; if (on < 0) { const char *e = getenv("PNL_VX_TRAP"); on = pnl_vtrap_arm && e && atoi(e) > 0; } return on; }\nstatic void pnl_tq_push(uint64_t v);\nstatic void pnl_ti_note(const tex_t *o) {\n    if (!o->mem) return;\n    uint64_t k = atomic_fetch_add(&g_pnl_nti, 1); pnl_tie *e = &g_pnl_ti[k % PNL_NTI];\n    *e = (pnl_tie){(uint64_t)(uintptr_t)o->mem, o->L.size, o->serial, vka_frame ? vka_frame() : 0, o->d.width, o->d.height, o->d.depth, o->d.levels, o->d.format, o->d.target, o->d.flags, o->has_layout};\n    if (o->L.size >= 0x10000 && pnl_vtrap_arm_ok()) pnl_tq_push(k + 1);\n}\nvoid pnl_tex_dump(uint64_t lo, uint64_t hi) {   // the textures over [lo, hi) or ending within 1 MiB before it, newest first\n    uint64_t n = atomic_load(&g_pnl_nti), m = n < PNL_NTI ? n : PNL_NTI; int shown = 0;\n    for (uint64_t i = 0; i < m && shown < 10; i++) {\n        const pnl_tie *e = &g_pnl_ti[(n - 1 - i) % PNL_NTI];\n        uint64_t end = e->mem + e->size;\n        if (end <= lo - (lo > 0x100000 ? 0x100000 : lo) || e->mem >= hi) continue;\n        shown++;\n        char rel[64]; if (end <= lo) snprintf(rel, sizeof rel, "ends %#llx before it", (unsigned long long)(lo - end)); else snprintf(rel, sizeof rel, "OVER IT");\n        fprintf(stderr, "[dm]   texture serial %llu %ux%ux%u levels %u format %#x target %d flags %#x%s at %#llx+%#llx (storage size answered), frame %llu: %s\\n", (unsigned long long)e->serial,\n                e->w, e->h, e->d, e->levels, e->fmt, e->target, e->flags, e->pkg ? " packaged" : "", (unsigned long long)e->mem, (unsigned long long)e->size, (unsigned long long)e->frame, rel);\n    }\n    if (!shown) fprintf(stderr, "[dm]   none of the last %llu textures\\n", (unsigned long long)m);\n}\n// PNL_VX_TRAP: the page just past each texture of 64 KiB or more is made read-only (on the replay thread: pnl_ti_arm_pending), and each write there is logged by\n// crash.c with the writer and its registers (x0: a copy\'s destination). In XENOVERSE 2 the model data right after 512x512 DXT5 textures (0x40000 bytes, 1 level) was\n// overwritten with DXT5 blocks over about 0x15000 bytes, a third of the texture: as if its mip levels were written there too\nint pnl_vtrap_arm(uint64_t lo, uint64_t hi) __attribute__((weak));\ntypedef struct { uint64_t page, k, serial; _Atomic int left; } pnl_tea;\nstatic pnl_tea g_pnl_tea[1024]; static uint64_t g_pnl_tean;\nstatic _Atomic uint64_t g_pnl_tq[256], g_pnl_tqh; static uint64_t g_pnl_tqt;\nstatic void pnl_tq_push(uint64_t v) { uint64_t i = atomic_fetch_add(&g_pnl_tqh, 1); atomic_store(&g_pnl_tq[i % 256], v); }\nvoid pnl_ti_arm_pending(void) {   // vka_draw.c pnl_vx_stream, on the replay thread\n    uint64_t h = atomic_load_explicit(&g_pnl_tqh, memory_order_acquire);\n    if (g_pnl_tqt >= h) return;\n    if (h - g_pnl_tqt > 256) g_pnl_tqt = h - 256;\n    while (g_pnl_tqt < h) {\n        uint64_t v = atomic_exchange(&g_pnl_tq[g_pnl_tqt % 256], 0); if (!v) break; g_pnl_tqt++;\n        if (v >> 63) { pnl_tea *t = &g_pnl_tea[v & 1023]; if (t->page) pnl_vtrap_arm(t->page, t->page + 4096); continue; }\n        const pnl_tie *e = &g_pnl_ti[(v - 1) % PNL_NTI];\n        pnl_tea *t = &g_pnl_tea[g_pnl_tean++ % 1024];\n        t->page = 0; t->k = v - 1; t->serial = e->serial; atomic_store(&t->left, 16); t->page = (e->mem + e->size + 4095) & ~4095ull;\n        pnl_vtrap_arm(t->page, t->page + 4096);\n    }\n}\nint pnl_ti_find(uint64_t lo, uint64_t *mem, uint64_t *end, char *d, size_t n) {   // crash.c: a trap over lo fired; 1: it was past a texture (described), and it is armed again\n    for (int i = 0; i < 1024; i++) {\n        pnl_tea *t = &g_pnl_tea[i]; if (t->page != lo) continue;\n        const pnl_tie *e = &g_pnl_ti[t->k % PNL_NTI];\n        if (e->serial != t->serial) continue;\n        *mem = e->mem; *end = e->mem + e->size;\n        snprintf(d, n, "serial %llu %ux%ux%u levels %u format %#x target %d flags %#x (made at frame %llu)", (unsigned long long)e->serial, e->w, e->h, e->d, e->levels, e->fmt, e->target, e->flags, (unsigned long long)e->frame);\n        if (atomic_fetch_sub(&t->left, 1) > 1) pnl_tq_push(1ull << 63 | (uint64_t)i);\n        return 1;\n    }\n    return 0;\n}\n#endif\nNVN(nvnTextureInitialize, NVNboolean, NVNtexture *t, const NVNtextureBuilder *b) {\n'),
    ('dm/gfx/nvn/hle_nvn.c', '    if (s->gl_name) nvn_gl_tex_bind(o->serial, s->gl_name);', '#ifdef PEANUTS_LINUX\n    pnl_ti_note(o);   // PNL_VX_SCAN: the textures dumped over a model stream that went bad\n#endif\n    if (s->gl_name) nvn_gl_tex_bind(o->serial, s->gl_name);'),
    ('dm/gfx/vk_android/vka_draw.c', 'static void pnl_vx_stream(uint32_t stream, uint64_t addr, uint64_t size, uint32_t stride, const VkVertexInputAttributeDescription2EXT *a, uint32_t na) {\n    if (!addr || !size || !pnl_vx_frame()) return;\n    uint32_t nf[32]', '// PNL_VX_HIDE=1 (with PNL_VX_SCAN): a vertex stream that read clean and then has an absurd float attribute is bound as zeros (its triangles collapse: nothing drawn)\n// until a scan reads it clean again. DRAGON BALL XENOVERSE 2 keeps drawing models whose memory its loader filled with other data (texture blocks): screen-wide sheets\nstatic struct { uint64_t addr, size; } g_pnl_vxh[4096]; static int g_pnl_vxh_n; static uint64_t g_pnl_vxh_total;\nstatic int pnl_vxh_on(void) { static int v = -1; if (v < 0) { const char *e = getenv("PNL_VX_HIDE"); v = e && atoi(e) > 0; if (v) VLOG("PNL_VX_HIDE=1: a vertex stream that goes bad after reading clean is drawn with zeros until it reads clean again"); } return v; }\nstatic unsigned pnl_vxh_slot(uint64_t addr, uint64_t size) { return (unsigned)(((addr ^ (size << 36)) * 0x9E3779B97F4A7C15ull) >> 52); }\nstatic int pnl_vxh_has(uint64_t addr, uint64_t size) { if (!g_pnl_vxh_n) return 0; unsigned s = pnl_vxh_slot(addr, size); return g_pnl_vxh[s].addr == addr && g_pnl_vxh[s].size == size; }\nstatic int pnl_vx_stream(uint32_t stream, uint64_t addr, uint64_t size, uint32_t stride, const VkVertexInputAttributeDescription2EXT *a, uint32_t na) {\n    int hide = addr && pnl_vxh_has(addr, size);\n    if (!addr || !size || !pnl_vx_frame()) return hide;\n    uint32_t nf[32]'),
    ('dm/gfx/vk_android/vka_draw.c', '    if (!k) return;\n    uint64_t n = size < sizeof g_pnl_vx_buf', '    if (!k) return hide;\n    uint64_t n = size < sizeof g_pnl_vx_buf'),
    ('dm/gfx/vk_android/vka_draw.c', '    if (pnl_vx_seen(h)) return;\n    if (!cpu_read(addr, g_pnl_vx_buf, (size_t)n)) return;\n    g_pnl_vx_fbytes += n; g_pnl_vx_bytes += n; g_pnl_vx_vbn++;', '    if (pnl_vx_seen(h)) return hide;\n    if (!cpu_read(addr, g_pnl_vx_buf, (size_t)n)) return hide;\n    g_pnl_vx_fbytes += n; g_pnl_vx_bytes += n; g_pnl_vx_vbn++;'),
    ('dm/gfx/vk_android/vka_draw.c', '        anybad = 1;\n        g_pnl_vx_vbhit++;\n', '        anybad = 1;\n        g_pnl_vx_vbhit++;\n        if (!hide && g_pnl_vx_clean[ci].h == ch && pnl_vxh_on()) {   // it read clean before: overwritten, not a packed value read as a float\n            unsigned s = pnl_vxh_slot(addr, size); if (!g_pnl_vxh[s].addr) g_pnl_vxh_n++;\n            g_pnl_vxh[s].addr = addr; g_pnl_vxh[s].size = size; hide = 1;\n            if (++g_pnl_vxh_total <= 40 || !(g_pnl_vxh_total & (g_pnl_vxh_total - 1)))\n                VLOG("PNL vx hide #%llu: frame %llu: vertex stream at %#llx+%#llx (stride %u) went bad after reading clean at frame %llu: drawn with zeros until it reads clean again (PNL_VX_HIDE)",\n                     (unsigned long long)g_pnl_vxh_total, (unsigned long long)g_pnl_vx_f, (unsigned long long)addr, (unsigned long long)size, stride, (unsigned long long)g_pnl_vx_clean[ci].frame);\n        }\n'),
    ('dm/gfx/vk_android/vka_draw.c', '            g_pnl_vx_arms++; g_pnl_vx_clean[ci].trapped = pnl_vtrap_arm(addr, addr + size) ? 1 : 2; }\n    }\n}\n#endif\n', '            g_pnl_vx_arms++; g_pnl_vx_clean[ci].trapped = pnl_vtrap_arm(addr, addr + size) ? 1 : 2; }\n        if (hide) { unsigned s = pnl_vxh_slot(addr, size); g_pnl_vxh[s].addr = 0; g_pnl_vxh[s].size = 0; g_pnl_vxh_n--; hide = 0;\n            static int nb; if (nb++ < 20) VLOG("PNL vx hide: frame %llu: vertex stream at %#llx+%#llx reads clean again: drawn again", (unsigned long long)g_pnl_vx_f, (unsigned long long)addr, (unsigned long long)size); }\n    }\n    return hide;\n}\n#endif\n'),
    ('dm/gfx/vk_android/vka_draw.c', '        pnl_vx_stream(st, addr, size, d->stream[st].stride, VI.a, VI.na);   // PNL: PNL_VX_SCAN (stage_writes)\n', '        if (pnl_vx_stream(st, addr, size, d->stream[st].stride, VI.a, VI.na)) addr = 0;   // PNL: PNL_VX_SCAN (stage_writes); PNL_VX_HIDE: a stream gone bad reads zeros\n'),
    # Mario Golf: Super Rush: its CRA archive has the 2021 layout, which cra.index() reads and cra.Index() does not ("none of the game's 1 NROs holds its file table")
    ('dm/gfx/tools/shader_split.py', 'try: idx = cra.Index(body); break', 'try: idx = cra.index(body); break'),
    # Luigi's Mansion 3: a freeze report that tells a long load from a stop (pnl_stall_line), and four dumps from 4 s on
    ('dm/host/crash.c', 'void crash_dump_now(const char *why);\nstatic void *watchdog_main(void *arg) {\n', 'void crash_dump_now(const char *why);\n#ifdef PEANUTS_LINUX\n// PNL (scripts/patch_upstream.py): one line every 2 s while no frame comes (DM_STALL_DUMP), so a long load can be told from a stop: what the game read of its files so far, and\n// the thread that used the most CPU since the last line, with the core it was on and that core\'s clock now. Luigi\'s Mansion 3 stood 10 s in its first archive\n#include <dirent.h>\n__attribute__((weak)) void dm_fs_time(uint64_t *open_ns, uint64_t *read_ns, uint64_t *read_bytes);\nstatic void pnl_stall_line(uint64_t idle_ns) {\n    enum { N = 512 }; static struct { int tid; unsigned long long t; } was[N]; static int nwas; static uint64_t rb0;\n    static struct { int tid; unsigned long long t; } cur[N]; int n = 0, cpu = -1; unsigned long long best = 0; char who[32] = "none";\n    DIR *d = opendir("/proc/self/task"); struct dirent *e;\n    while (d && (e = readdir(d)) && n < N) {\n        int tid = atoi(e->d_name); if (tid <= 0) continue;\n        char p[64], b[768]; snprintf(p, sizeof p, "/proc/self/task/%d/stat", tid);\n        FILE *f = fopen(p, "r"); if (!f) continue;\n        size_t k = fread(b, 1, sizeof b - 1, f); fclose(f); b[k] = 0;\n        char *l = strchr(b, \'(\'), *r = strrchr(b, \')\'); if (!l || !r) continue;\n        unsigned long long u = 0, y = 0; int c = -1, fld = 3; char *sv = NULL;\n        for (char *w = strtok_r(r + 1, " ", &sv); w; w = strtok_r(NULL, " ", &sv), fld++) { if (fld == 14) u = strtoull(w, NULL, 10); else if (fld == 15) y = strtoull(w, NULL, 10); else if (fld == 39) c = atoi(w); }\n        cur[n].tid = tid; cur[n].t = u + y;\n        unsigned long long o = 0; for (int i = 0; i < nwas; i++) if (was[i].tid == tid) { o = was[i].t; break; }\n        if (nwas && u + y - o > best) { best = u + y - o; cpu = c; *r = 0; snprintf(who, sizeof who, "%s", l + 1); }\n        n++;\n    }\n    if (d) closedir(d);\n    int first = !nwas; memcpy(was, cur, sizeof(cur[0]) * (size_t)n); nwas = n;\n    long khz = 0; if (cpu >= 0) { char p[96]; snprintf(p, sizeof p, "/sys/devices/system/cpu/cpu%d/cpufreq/scaling_cur_freq", cpu); FILE *f = fopen(p, "r"); if (f) { if (fscanf(f, "%ld", &khz) != 1) khz = 0; fclose(f); } }\n    uint64_t rb = 0, rn = 0; if (dm_fs_time) dm_fs_time(NULL, &rn, &rb);\n    LOG("no frame for %.1f s: game files read %.1f MB so far (+%.1f), %.1f s in reads; busiest thread since the last line: %s, %llu ms of CPU, on core %d at %ld MHz", idle_ns / 1e9, rb / 1048576.0,\n        first ? 0.0 : (rb - rb0) / 1048576.0, rn / 1e9, first ? "(first line)" : who, first ? 0ull : best * 1000 / (unsigned long long)sysconf(_SC_CLK_TCK), cpu, khz / 1000);\n    rb0 = rb;\n}\n#endif\nstatic void *watchdog_main(void *arg) {\n'),
    ('dm/host/crash.c', '            static const unsigned after[3] = {0, 10, 40};\n            if (stage < 3 && idle', '#ifdef PEANUTS_LINUX   // PNL: sooner and more often, and a line every 2 s between them: a player closes a game that stands still long before 50 s\n            { static uint64_t line_at; static int lines; static uint64_t for_; if (for_ != last) { for_ = last; line_at = 0; lines = 0; }\n              if (idle >= 2 && lines < 60 && now - line_at >= 2000000000ull) { line_at = now; lines++; pnl_stall_line(now - last); } }\n            static const unsigned after[4] = {0, 4, 10, 40};\n            if (stage < 4 && idle\n#else\n            static const unsigned after[3] = {0, 10, 40};\n            if (stage < 3 && idle\n#endif\n                '),
    ('dm/host/crash.c', 'no frame presented for %llu s (dump %d of 3)', 'no frame presented for %llu s (dump %d)'),
    # Luigi's Mansion 3's inflate into memory the CPU does not cache: through ordinary memory (PNL_INFLATE)
    ('dm/host/loader.c', 'static void option_apply_patches(module_t *m) {\n    if (strcmp(m->name, "main") || m->nro) return;\n', '#ifdef PEANUTS_LINUX\n// PNL (scripts/patch_upstream.py): PNL_INFLATE=<main\'s build ID>,<offset of a bl to zlib\'s inflate>,<an offset inside inflate>: the game\'s own inflate writes into ordinary\n// memory, and its bytes are copied to where the game wants them when it returns. Luigi\'s Mansion 3 inflates its archives straight into a texture pool, which on Linux the CPU does not\n// cache (DM_VK_GUEST_UNCACHED): inflate reads its output back a byte at a time (the adler32 of all of it, the matches), 5.6 MB a second, 35 s of a still picture at the start.\n// Every bl in main to that function goes to a stub in the pages after the last module, which jumps to pnl_inflate\ntypedef struct { const uint8_t *next_in; uint32_t avail_in; uint64_t total_in; uint8_t *next_out; uint32_t avail_out; uint64_t total_out; const char *msg; void *state, *zalloc, *zfree, *opaque; } pnl_zs;\ntypedef int (*pnl_inflate_fn)(pnl_zs *z, int flush);\nstatic pnl_inflate_fn g_pnl_inflate; static uintptr_t g_pnl_inf_lo, g_pnl_inf_hi;\nstatic int pnl_inflate(pnl_zs *z, int flush) {\n    enum { KEEP = 1 << 20, MOST = 64 << 20 }; static __thread uint8_t *keep;\n    // a z_stream by its allocator, which is main\'s own code; anything else, and a small or very large output, goes to the function as it is\n    if (!z || (uintptr_t)z->zalloc - g_pnl_inf_lo >= g_pnl_inf_hi - g_pnl_inf_lo || (uintptr_t)z->zfree - g_pnl_inf_lo >= g_pnl_inf_hi - g_pnl_inf_lo\n        || !z->next_out || z->avail_out < 1024 || z->avail_out > MOST) return g_pnl_inflate(z, flush);\n    uint32_t n = z->avail_out; uint8_t *dst = z->next_out, *b;\n    if (n <= KEEP) { if (!keep) keep = malloc(KEEP); b = keep; } else b = malloc(n);\n    if (!b) return g_pnl_inflate(z, flush);\n    z->next_out = b;\n    int r = g_pnl_inflate(z, flush);\n    size_t got = (size_t)(z->next_out - b);\n    if (got <= n) { if (got) { dm_guest_write_prepare(dst, got); memcpy(dst, b, got); } z->next_out = dst + got; }\n    if (b != keep) free(b);\n    return r;\n}\nstatic void pnl_inflate_hook(module_t *m) {\n    const char *e = getenv("PNL_INFLATE"); char id[80]; unsigned long long at, in;\n    if (!e || sscanf(e, "%79[^,],%llx,%llx", id, &at, &in) != 3 || strcasecmp(id, m->build_id)) return;\n    if ((at & 3) || at + 4 > m->text_end || in >= m->text_end) { LOG("[RED] main: PNL_INFLATE: offsets outside the code"); return; }\n    uint32_t w; memcpy(&w, m->base + at, 4);\n    int64_t t = (int64_t)at + ((int64_t)(int32_t)(w << 6) >> 4);\n    if (w >> 26 != 0x25 || t < 0 || t > (int64_t)in || (int64_t)in - t > 0x4000) { LOG("[RED] main: PNL_INFLATE: the word at +%#llx (%08x) is no bl to the function around +%#llx: the game\'s inflate is left alone", at, w, in); return; }\n    uint8_t *s = dm_module_arena_tail(0x4000);\n    if (!s) { LOG("[RED] main: PNL_INFLATE: no room for its stub"); return; }\n    const uint32_t stub[2] = {0x58000050 /* ldr x16, #8 */, 0xD61F0200 /* br x16 */}; void *to = (void *)pnl_inflate;\n    memcpy(s, stub, 8); memcpy(s + 8, &to, 8);\n    if (mprotect(s, 0x4000, PROT_READ | PROT_EXEC)) { LOG("[RED] main: PNL_INFLATE: its stub cannot be made executable"); return; }\n    plat_icache_invalidate(s, 16);\n    g_pnl_inflate = (pnl_inflate_fn)(void *)(m->base + t); g_pnl_inf_lo = (uintptr_t)m->base; g_pnl_inf_hi = g_pnl_inf_lo + m->text_end;\n    int n = 0;\n    for (uint64_t o = 0; o + 4 <= m->text_end; o += 4) {\n        memcpy(&w, m->base + o, 4);\n        if (w >> 26 != 0x25 || (int64_t)o + ((int64_t)(int32_t)(w << 6) >> 4) != t) continue;\n        int64_t d = s - (m->base + o); if (d < -(128 << 20) || d >= (128 << 20)) continue;\n        w = 0x94000000u | ((uint32_t)(d >> 2) & 0x3FFFFFFu); memcpy(m->base + o, &w, 4); n++;\n    }\n    plat_icache_invalidate(m->base, m->text_end);\n    LOG("main: the game\'s inflate (main+%#llx, %d calls) writes to ordinary memory first (PNL_INFLATE)", (unsigned long long)t, n);\n}\n#endif\nstatic void option_apply_patches(module_t *m) {\n    if (strcmp(m->name, "main") || m->nro) return;\n#ifdef PEANUTS_LINUX\n    pnl_inflate_hook(m);\n#endif\n'),
    # Online rooms (runtime/online, copied in by online_rooms below): a room code never gets into a log line, as in upstream's online/rooms-client branch
    ('dm/host/hle_coop.c',
     '        size_t n = pn_local_ipv4_at(line, p);\n        if (n) { fputs("<lan>", stderr); p += n; } else fputc(*p++, stderr);',
     '        size_t n = pn_local_ipv4_at(line, p), k = n ? 0 : pn_local_code_at(line, p);\n        if (n) { fputs("<lan>", stderr); p += n; } else if (k) { fputs("<code>", stderr); p += k; } else fputc(*p++, stderr);'),
    # ---- Rustendo (online play): upstream's online host code (dm/peanuts/net, written for Nextendo Network on Android), for Rustendo's servers on Linux.
    # The launcher (launcher/src/rustendo.cpp) signs in, asks Rustendo for its addresses and keys and gives them here
    ('dm/peanuts/net/pn_net.c',
     '        const char *pid = getenv("PN_NEXTENDO_PID"), *tok = getenv("PN_NEXTENDO_TOKEN");\n',
     '        const char *pid = getenv("PN_NEXTENDO_PID"), *tok = getenv("PNL_RUSTENDO_TOKEN"), *srv = getenv("PN_NEXTENDO_SERVER"), *nat = getenv("PN_NEXTENDO_NAT");   // PNL: the token\'s file, and both of the server\'s addresses (none is built in)\n        if (!srv || !*srv || !nat || !*nat) tok = NULL;\n'),
    ('dm/peanuts/net/pn_net.c',
     'without a Nextendo account (PN_NEXTENDO_PID, PN_NEXTENDO_TOKEN): online play stays off for this run"',
     'without a Rustendo account, its token or its server\'s addresses (launcher/src/rustendo.cpp): online play stays off for this run"'),
    ('dm/peanuts/net/pn_net.c',
     'static char g_server[64] = "51.178.29.194", g_nat[64] = "164.132.111.120";',
     'static char g_server[64] = "", g_nat[64] = "";   // PNL: the launcher\'s alone (Rustendo\'s network-config) //'),
    ('dm/peanuts/net/pn_net.c',
     'static int sk_getaddrinfo_(const char *node, const char *serv, const void *hints, void **res, int typed) {',
     'static int sk_getaddrinfo_h(const char *node, const char *serv, const void *hints, void **res, int typed) {'),
    ('dm/peanuts/net/pn_net.c',
     '        if (typed) { void *ad = o->ai_addr;',
     "        if (!typed) { void *ad = o->ai_addr;   // PNL: glibc's struct addrinfo has addr at +0x18 and canonname at +0x20 (Android's has BSD's order): the typed form is glibc's own, the C library's form is the one to turn round\n           "),
    ('dm/peanuts/net/pn_net.c',
     'red ? " (Nextendo Network)" : "");',
     'red ? " (Rustendo)" : "");'),
    ('dm/peanuts/net/pn_net.c',
     'static int sk_getaddrinfo(const char *node, const char *serv, const void *hints, void **res) {',
     "// PNL: the game reads BSD's EAI_* numbers, which Android's are; glibc's are negative\nstatic int sk_getaddrinfo_(const char *node, const char *serv, const void *hints, void **res, int typed) {\n    switch (sk_getaddrinfo_h(node, serv, hints, res, typed)) {\n    case 0: return 0;\n    case EAI_AGAIN: return 2; case EAI_BADFLAGS: return 3; case EAI_FAIL: return 4; case EAI_FAMILY: return 5; case EAI_MEMORY: return 6;\n    case EAI_SERVICE: return 9; case EAI_SOCKTYPE: return 10; case EAI_SYSTEM: return 11;\n    default: return 8;   // EAI_NONAME, and glibc's EAI_NODATA\n    }\n}\nstatic int sk_getaddrinfo(const char *node, const char *serv, const void *hints, void **res) {"),
    ('dm/peanuts/net/pn_net.c',
     'if (sk_getaddrinfo(name, NULL, NULL, (void **)&ai)) {',
     "if (sk_getaddrinfo_(name, NULL, NULL, (void **)&ai, 1)) {   // PNL: the form with glibc's field order, read below\n       "),
    ('dm/peanuts/net/pn_account.c',
     'static int make_token(char *out, size_t cap) {\n',
     '// PNL: Rustendo\'s servers take the id_token its website signs for the account (GET /api/game/id-token), whole. The launcher writes it into a file only the player can read\n// (PNL_RUSTENDO_TOKEN) and writes a new one before it runs out, so it is read again each time the game asks. Never logged\nstatic int make_token(char *out, size_t cap) {\n    pthread_once(&g_id_once, id_init);\n    const char *path = getenv("PNL_RUSTENDO_TOKEN"); FILE *f = path && *path ? fopen(path, "rb") : NULL;\n    if (!f) { LOG("[RED] online: account: the game token\'s file could not be read"); return -1; }\n    size_t n = fread(out, 1, cap - 1, f), dots = 0; fclose(f);\n    while (n && (out[n - 1] == \'\\n\' || out[n - 1] == \'\\r\')) n--;\n    out[n] = 0;\n    for (size_t i = 0; i < n; i++) { unsigned char c = (unsigned char)out[i]; if (c == \'.\') dots++; else if (!((c >= \'0\' && c <= \'9\') || ((c | 32) >= \'a\' && (c | 32) <= \'z\') || c == \'-\' || c == \'_\')) n = 0; }\n    if (!n || n >= cap - 1 || dots != 2) { LOG("[RED] online: account: the game token\'s file does not hold a token"); return -1; }\n    return (int)n;\n}\n__attribute__((unused)) static int make_token_nextendo(char *out, size_t cap) {   // upstream\'s own, for Nextendo Network\n'),
    ('dm/peanuts/net/pn_account.c',
     '(void)ctx; (void)u; pthread_once(&g_key_once, key_init); return RES_OK;',
     '(void)ctx; (void)u; return RES_OK;   // PNL: no key of our own to make (make_token)'),
    ('dm/peanuts/net/pn_account.c',
     'LOG("online: account: %s, %s", g_pid != 0xcafe ? "a Nextendo PID" : "no Nextendo PID (0xcafe: the servers will turn it away)", have ? "a game token" : "no game token");',
     '(void)have; LOG("online: account: %s", g_pid != 0xcafe ? "a Rustendo player" : "no Rustendo player (0xcafe: the servers will turn it away)");'),
    ('dm/peanuts/net/pn_trust.c',
     'static const char *const g_android_dirs[] = {"/apex/com.android.conscrypt/cacerts", "/system/etc/security/cacerts", NULL};',
     'static const char *const g_android_dirs[] = {"/etc/ssl/certs/ca-certificates.crt", "/etc/pki/tls/certs/ca-bundle.crt", "/etc/ssl/cert.pem", "/etc/ssl/certs", NULL};   // PNL: Linux\'s (a bundle, else a folder)'),
    ('dm/peanuts/net/pn_trust.c',
     '        mbedtls_x509_crt_parse_path(&g_system, g_dirs[i]);\n',
     '        if (mbedtls_x509_crt_parse_file(&g_system, g_dirs[i]) < 0) mbedtls_x509_crt_parse_path(&g_system, g_dirs[i]);   // PNL: a bundle file, else a folder\n'),
    ('dm/peanuts/net/pn_trust.c',
     '    mbedtls_x509_crt_parse(&g_nextendo, (const unsigned char *)pn_nextendo_ca_pem, sizeof pn_nextendo_ca_pem);\n    for (unsigned i = 0; i < sizeof g_default_pins / sizeof *g_default_pins; i++)\n        add_pin(',
     '    // PNL: Rustendo\'s CA and keys, which the launcher asks its website for over HTTPS (network-config\'s ca_pem, /api/tls-pins), and none of Nextendo\'s\n    (void)pn_nextendo_ca_pem;\n    { const char *ca = getenv("PNL_RUSTENDO_CA"); if (ca && *ca) mbedtls_x509_crt_parse_file(&g_nextendo, ca); }\n    for (unsigned i = 0; i < 0 * sizeof g_default_pins / sizeof *g_default_pins; i++)\n        add_pin('),
    ('dm/peanuts/net/pn_trust.c',
     'if (!strcasecmp(g_pins[i].host, host) && !memcmp(h, g_pins[i].key, 32)) return 1;',
     'if ((!strcmp(g_pins[i].host, "*") || !strcasecmp(g_pins[i].host, host)) && !memcmp(h, g_pins[i].key, 32)) return 1;   // PNL: "*": Rustendo has one key for all its servers'),
    ('dm/peanuts/net/pn_trust.c',
     '!(*flags & ~(uint32_t)PIN_FORGIVES) && crt->next == NULL && key_pinned',
     '!(*flags & ~(uint32_t)PIN_FORGIVES) && key_pinned'),
    ('dm/peanuts/net/pn_trust.c',
     't->redirected ? "Nextendo Network\'s CA"',
     't->redirected ? "Rustendo\'s CA"'),
    # The acquire of a window image as on the Switch. There it returns once that image is off the screen, so the frame presented after it is shown and the GPU is done with that
    # frame: with two images, the game's last frame. Upstream's acquire hands out a sync for the image's own last present, a frame older. A game that counts on the Switch's
    # rule writes over command lists, vertices and textures the replay and the GPU still read: DRAGON BALL XENOVERSE 2's models burst after up to two hours ("command record of
    # size 0" just before: its command memory recorded over), Pokemon Mystery Dungeon DX the same. PNL_ACQUIRE_STRICT=1 (launcher/src/core.cpp): wait for that frame here
    ('dm/gfx/nvn/hle_nvn.c',
     '    if (tk) { uint64_t w0 = now_ns(); mtl_present_wait(tk); g_pq_wait_ns += now_ns() - w0; }\n',
     '    if (tk) { uint64_t w0 = now_ns(); mtl_present_wait(tk); g_pq_wait_ns += now_ns() - w0; }\n'
     '#ifdef PEANUTS_LINUX\n'
     '    {   static int strict = -1; if (strict < 0) { const char *e = getenv("PNL_ACQUIRE_STRICT"); strict = e && atoi(e); if (strict) LOG("PNL: an acquired window image means the frame after it is done on the GPU, as on the Switch (PNL_ACQUIRE_STRICT=1)"); }\n'
     '        uint64_t pf = strict && o->ntex >= 1 && o->ntex <= 4 ? o->pfence[(*idx + 1) % o->ntex] : 0;\n'
     '        if (pf && !mtl_wait_acq(pf, 0)) {\n'
     '            static uint64_t n, late, ns, max; uint64_t w0 = now_ns(); int ok = mtl_wait_acq(pf, 500000000ull) || pnl_wait_on(mtl_wait_acq, pf, 500000000ull); uint64_t w = now_ns() - w0;\n'
     '            n++; ns += w; if (w > max) max = w;\n'
     '            if (!ok && (++late <= 8 || !(late & 63))) LOG("[RED] PNL: the frame before was not done on the GPU after %.0f ms: the acquire goes on (%llu times)", w / 1e6, (unsigned long long)late);\n'
     '            if (n <= 4 || !(n & (n - 1))) LOG("PNL: acquire waited %.1f ms for the GPU to finish the frame before (%llu waits by frame %llu, %.1f ms each, longest %.1f)", w / 1e6, (unsigned long long)n, (unsigned long long)g_frame, ns / 1e6 / (double)n, max / 1e6);\n'
     '        }\n'
     '    }\n'
     '#endif\n'),
    # A wait for the GPU that gives up. Mario Golf: Super Rush draws a course's terrain into small textures while it loads (50,000 of them for a large one) and reads them on
    # the CPU after nvnSyncWait with 8 s: far more than the Switch needs, but the replay took 27 s, so the game read textures that were not drawn yet (the player fell through
    # the floor) and recorded over commands and textures still in use. A wait of a second or more is one the game expects to end: it goes on while the fence is not reached,
    # up to a minute in all. A wait that ran the whole minute ends that for the process (a fence that never comes). PNL_SYNC_PATIENT=0: as upstream
    ('dm/gfx/nvn/hle_nvn.c',
     '_Atomic uint64_t nvn_sync_wait_n[5];\n',
     '_Atomic uint64_t nvn_sync_wait_n[5];\n'
     '#ifdef PEANUTS_LINUX\n'
     '// PNL (scripts/patch_upstream.py): a wait for fence that ran out after waited_ns goes on, up to a minute in all; 1 = the fence was reached\n'
     'static int pnl_wait_on(int (*w)(uint64_t, uint64_t), uint64_t fence, uint64_t waited_ns) {\n'
     '    static _Atomic int on = -1; int k = atomic_load(&on);\n'
     '    if (k < 0) { const char *e = getenv("PNL_SYNC_PATIENT"); k = !(e && e[0] == \'0\'); atomic_store(&on, k); }\n'
     '    if (!k) return 0;\n'
     '    static _Atomic uint64_t n; uint64_t c = atomic_fetch_add(&n, 1) + 1, t0 = now_ns(); int ok = 0;\n'
     '    if (c <= 8 || !(c & 63)) LOG("PNL: a wait for the GPU ran out after %.1f s: it goes on, the work is still coming (%llu so far)", waited_ns / 1e9, (unsigned long long)c);\n'
     '    while (!(ok = w(fence, 1000000000ull)) && now_ns() - t0 < 60000000000ull) {}\n'
     '    if (!ok) { atomic_store(&on, 0); LOG("[RED] PNL: the GPU did not reach fence %llu in %.0f s more: waits end at their own time from now on", (unsigned long long)fence, (now_ns() - t0) / 1e9); }\n'
     '    else if (c <= 8 || !(c & 63)) LOG("PNL: the GPU was done %.1f s later", (now_ns() - t0) / 1e9);\n'
     '    return ok;\n'
     '}\n'
     '#endif\n'),
    ('dm/gfx/nvn/hle_nvn.c',
     'int ok = w(o->fence, timeout); atomic_fetch_add(&g_sync_ns, now_ns() - t0);',
     'int ok = w(o->fence, timeout);\n'
     '#ifdef PEANUTS_LINUX\n'
     '    if (!ok && timeout >= 1000000000ull) ok = pnl_wait_on(w, o->fence, timeout);   // PNL\n'
     '#endif\n'
     '    atomic_fetch_add(&g_sync_ns, now_ns() - t0);'),
    # A linear texture the GPU drew was not copied back when the pool object it was made in is no longer the same (Mario Golf's 1024x1024 terrain picture, at every course
    # load). The GPU writes memory, not pool objects: a texture the game still holds, whose storage is placed memory, is copied back. Rows that are not placed no longer keep
    # the rows before them from being copied, and the line says why, more than once
    ('dm/gfx/vk_android/vka_tex.c',
     'int nrun = 0, bad = (im->pgen && nvn_pool_live(im->pool, NULL, NULL) != im->pgen) || row % bpb;\n',
     'int nrun = 0, bad = (im->pgen && nvn_pool_live(im->pool, NULL, NULL) != im->pgen) || row % bpb;\n'
     '#ifdef PEANUTS_LINUX\n'
     '        int pnl_pool = im->pgen && nvn_pool_live(im->pool, NULL, NULL) != im->pgen, pnl_row = -1; uint64_t pnl_got = 0, pnl_off = 0;   // PNL (scripts/patch_upstream.py)\n'
     '        if (pnl_pool && im->refs > 1 && !im->linger && !(row % bpb)) bad = 0;   // (one reference is this queue\'s: another is a texture\'s the game still holds)\n'
     '#endif\n'),
    ('dm/gfx/vk_android/vka_tex.c',
     '            if (!got || !rows || !b || o % align) { bad = 1; break; }\n',
     '#ifdef PEANUTS_LINUX\n'
     '            if (!got || !rows || !b || o % align) { pnl_row = r; pnl_got = got; pnl_off = o; }   // PNL\n'
     '#endif\n'
     '            if (!got || !rows || !b || o % align) { bad = 1; break; }\n'),
    ('dm/gfx/vk_android/vka_tex.c',
     '        if (bad) { char segs[160]; vka_mem_describe((uint64_t)(uintptr_t)im->mem, segs, sizeof segs);\n',
     '#ifdef PEANUTS_LINUX\n'
     '        if (bad || pnl_pool) {   // PNL\n'
     '            static _Atomic uint64_t nn; uint64_t c = atomic_fetch_add(&nn, 1) + 1;\n'
     '            if (c <= 8 || !(c & (c - 1))) VLOG("PNL: linear texture serial %llu %ux%u format %#x at %p, row %zu: %s; pool %p made as %llu, now %llu, references %d; row %d has %#llx bytes at offset %#llx (%llu so far)", (unsigned long long)im->serial, im->w, h, im->d.format,\n'
     '                                               (const void *)im->mem, row, !bad ? "its pool object changed, copied back all the same" : nrun ? "copied back in part" : "not copied back", im->pool, (unsigned long long)im->pgen,\n'
     '                                               (unsigned long long)nvn_pool_live(im->pool, NULL, NULL), im->refs, pnl_row, (unsigned long long)pnl_got, (unsigned long long)pnl_off, (unsigned long long)c);\n'
     '            if (nrun) bad = 0;\n'
     '        }\n'
     '#endif\n'
     '        if (bad) { char segs[160]; vka_mem_describe((uint64_t)(uintptr_t)im->mem, segs, sizeof segs);\n'),
    # A freed texture's pages are given their write access back when no other live texture lies over them, found by a walk over all live images: with the 50,000 of a Mario Golf
    # course that walk, for each one freed, held the frames after a load up for seconds. Past 8,192 images the pages stay protected (a write there faults once, as before that rule)
    ('dm/gfx/vk_android/vka_tex.c',
     '    if (im->track && !im->pdead && im->mem && !im->vpool && im->L.size >= 4096) {\n',
     '    if (im->track && !im->pdead && im->mem && !im->vpool && im->L.size >= 4096 && g_nlive <= 8192 /* PNL */) {\n'),
    # From Alpine 2.0.744 (github.com/AlpineBuilds/alpine-releases), the same engine family tuned on a Thor. "Was this texture written?" reads one number for each clean run of
    # 64 pages, not every page's
    ('dm/gfx/nvn/nvn_dirty.c',
     '_Atomic uint64_t *gen; uint8_t *ever; size_t cap;',
     '_Atomic uint64_t *gen; _Atomic uint64_t *top; uint8_t *ever; size_t cap;'),
    ('dm/gfx/nvn/nvn_dirty.c',
     'static _Atomic(range_t *) g_blk[NBLK];\n',
     "// PNL (Alpine): top is the newest generation in each run of 64 pages, never below any of them (raised after the page's own, before the clock's second step in stamp_page)\nenum { TOP_SHIFT = 6, TOP = 1 << TOP_SHIFT };\nstatic _Atomic(range_t *) g_blk[NBLK];\n"),
    ('dm/gfx/nvn/nvn_dirty.c',
     'static void stamp_page(range_t *r, uintptr_t p) {\n    atomic_store(&r->gen[p], atomic_fetch_add(&g_now, 1) + 1);\n',
     'static void raise_top(range_t *r, uintptr_t p, uint64_t g) {\n    _Atomic uint64_t *t = &r->top[p >> TOP_SHIFT]; uint64_t o = atomic_load(t);\n    while (o < g && !atomic_compare_exchange_weak(t, &o, g)) {}\n}\nstatic void stamp_page(range_t *r, uintptr_t p) {\n    uint64_t g = atomic_fetch_add(&g_now, 1) + 1;\n    atomic_store(&r->gen[p], g); raise_top(r, p, g);\n'),
    ('dm/gfx/nvn/nvn_dirty.c',
     '    _Atomic uint64_t *gen = r->gen;\n',
     '    _Atomic uint64_t *gen = r->gen, *top = r->top; size_t nt = (np + TOP - 1) >> TOP_SHIFT;\n'),
    ('dm/gfx/nvn/nvn_dirty.c',
     'gen = calloc(np, sizeof *gen); ever = calloc(np, 1);\n        if (!state || !gen || !ever)',
     'gen = calloc(np, sizeof *gen); top = calloc(nt, sizeof *top); ever = calloc(np, 1);\n        if (!state || !gen || !top || !ever)'),
    ('dm/gfx/nvn/nvn_dirty.c',
     'memset((void *)gen, 0, np * sizeof *gen); memset(ever, 0, np);',
     'memset((void *)gen, 0, np * sizeof *gen); memset((void *)top, 0, nt * sizeof *top); memset(ever, 0, np);'),
    ('dm/gfx/nvn/nvn_dirty.c',
     'r->gen = gen; r->ever = ever;',
     'r->gen = gen; r->top = top; r->ever = ever;'),
    ('dm/gfx/nvn/nvn_dirty.c',
     'atomic_store(&r->gen[k], GEN_UNPROT);',
     'atomic_store(&r->gen[k], GEN_UNPROT); raise_top(r, k, GEN_UNPROT);'),
    ('dm/gfx/nvn/nvn_dirty.c',
     '    for (uintptr_t i = p; i <= q; i++) if (atomic_load(&r->gen[i]) > stamp) return 1;',
     '    for (uintptr_t i = p; i <= q; i = (i | (TOP - 1)) + 1) {\n        if (atomic_load(&r->top[i >> TOP_SHIFT]) <= stamp) continue;   // nothing in this run of pages is newer\n        for (uintptr_t k = i, e = (i | (TOP - 1)) < q ? i | (TOP - 1) : q; k <= e; k++) if (atomic_load(&r->gen[k]) > stamp) return 1;\n    }'),
    ('dm/gfx/nvn/nvn_dirty.c',
     '    for (uintptr_t i = p; i <= q; i++) if (atomic_load(&r->gen[i]) > stamp) { if (f == UINTPTR_MAX) f = i; l = i; }\n',
     '    for (uintptr_t i = p; i <= q; i = (i | (TOP - 1)) + 1) {\n        if (atomic_load(&r->top[i >> TOP_SHIFT]) <= stamp) continue;\n        for (uintptr_t k = i, e = (i | (TOP - 1)) < q ? i | (TOP - 1) : q; k <= e; k++) if (atomic_load(&r->gen[k]) > stamp) { if (f == UINTPTR_MAX) f = k; l = k; }\n    }\n'),
    # The block-linear write-back's compute pass is recorded between the game's dispatches: their last descriptors are no longer bound, so the next dispatch pushes its own again
    # (it ran on the write-back's buffers: one frame of wrong lighting)
    ('dm/gfx/vk_android/vka_tex.c',
     '        vk.vkCmdDispatch(cb, (geometry[i][7] + 63) / 64, 1, 1);\n    }\n',
     '        vk.vkCmdDispatch(cb, (geometry[i][7] + 63) / 64, 1, 1);\n    }\n    vka_dyn_invalidate();   // PNL (Alpine)\n'),
    # Turnip reads a compressed D16 depth array (shadow cascades) sampled after it is drawn as white blocks on the Thor's Adreno 740: made without compression. DM_VK_TURNIP_NOUBWC=0: off
    ('dm/gfx/vk_android/vka_tex.c',
     '    VkResult r = vk.vkCreateImage(V.dev, &ci, NULL, &im->img);\n    if (r && fcand) {',
     '    const VkImageUsageFlags zs_ = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;   // PNL (Alpine; Banana Native b7edbda5)\n    VkImageCompressionControlEXT dcc_ = {VK_STRUCTURE_TYPE_IMAGE_COMPRESSION_CONTROL_EXT, .pNext = ci.pNext, .flags = VK_IMAGE_COMPRESSION_DISABLED_EXT};\n    if (V.comp_ctl && V.driver_id == VK_DRIVER_ID_MESA_TURNIP && V.props.deviceID == 0x43050a01 && f->vk == VK_FORMAT_D16_UNORM && im->layers > 1 && (u & zs_) == zs_ && !rawv && !fcand\n        && VKA_ENV("DM_VK_TURNIP_NOUBWC", 3) & 2) {\n        ci.pNext = &dcc_;\n        static _Atomic int nl_; if (atomic_fetch_add(&nl_, 1) < 4) VLOG("PNL: depth array without UBWC: serial %llu %ux%u layers %u", (unsigned long long)t->serial, im->w, im->h, im->layers);\n    }\n    VkResult r = vk.vkCreateImage(V.dev, &ci, NULL, &im->img);\n    if (r && fcand) {'),
    # A list cut at a broken record says what lies there, and whether its submission was replayed late
    ('dm/gfx/vk_android/vka_exec.c',
     '        if (h.size < 8) { VRED("command record of size %u at %p (op %u): the list is cut here", h.size, (const void *)p, h.op); return 0; }\n',
     '        if (h.size < 8) {\n'
     '            uint64_t w_[6] = {0}; size_t wn_ = 4096 - ((uintptr_t)p & 4095); memcpy(w_, p, wn_ < sizeof w_ ? wn_ : sizeof w_);   // (not past the page)\n'
     '            VRED("command record of size %u at %p (op %u): the list is cut here (depth %d, frame %llu, fences done %llu / handed out %llu; now there: %016llx %016llx %016llx %016llx %016llx %016llx)", h.size, (const void *)p, h.op, depth,\n'
     '                 (unsigned long long)g_frame, (unsigned long long)vka_done(), (unsigned long long)vka_fence_last(), (unsigned long long)w_[0], (unsigned long long)w_[1], (unsigned long long)w_[2], (unsigned long long)w_[3], (unsigned long long)w_[4], (unsigned long long)w_[5]);\n'
     '            return 0; }\n'),
    # Try it anyway for a game whose files are Oodle-compressed (Bayonetta Origins' .pkz archives): there is no shader_map.tsv to check the bundled ooz decoder against
    # while the profile is being made (pnl_tool.py new-profile), and no other decoder here, so its output is taken; the mark file says it was used, and the pack's own
    # split then decodes with it too. A shader decoded wrongly has another key than the game asks for and is not drawn, as one that is missing
    ('dm/gfx/tools/ooz_split.py',
     '    if not os.path.isfile(profile_map):\n',
     '    pnl_new = os.environ.get(\'PNL_OOZ_NEW_PROFILE\', \'\')   # PNL (scripts/patch_upstream.py): the mark file of a profile being made\n'
     '    if not os.path.isfile(profile_map) and not pnl_new:\n'),
    ('dm/gfx/tools/ooz_split.py',
     "    marks = [_RUN] + (",
     "    marks = [_RUN] + ([pnl_new] if pnl_new else []) + ("),
    ('scripts/pack_android.py',
     '    if lost or more:\n        eg = lambda ks:',
     '    if lost or (more and not os.environ.get(\'PNL_NEW_PROFILE\')):   # PNL: a provisional profile\'s own tables came from the same decoder\n        eg = lambda ks:'),
    ('scripts/pack_android.py',
     '    if ooz: ooz_split_checked(ooz, g, tmp, ver)',
     '    if ooz and not ((pnl_mark := env.get(\'PNL_OOZ_NEW_PROFILE\')) and not Path(pnl_mark).exists()): ooz_split_checked(ooz, g, tmp, ver)   # (PNL: not a split it decoded nothing of)\n   '),
    # Games that compile some of their shaders while they run, with their own GLSLC (Crash Team Racing: 2 of 1,947; #14). The Android app boots such a game during Build to
    # save them, and the PC builder refused it. Here "Make missing shaders while playing" makes them in the first run, so the build goes on without them: runtime_shaders()
    # below takes the rows out of a profile that has others; one of nothing else (The Binding of Isaac) keeps them, and its library is built empty, as the app's first pass does
    ('peanuts/scripts/peanuts_build.py',
     "        if var == 'DM_UE_SHADERS' and 'DM_UE_DECODE' in have: continue\n",
     "        if var == 'DM_UE_SHADERS' and 'DM_UE_DECODE' in have: continue\n"
     "        if var == 'DM_GLSLC_CAPTURE': say(f'{name or app}: it makes its shaders while it runs: Make missing shaders while playing translates them in the first run'); continue   # PNL\n"),
    ('scripts/pack_android.py',
     'def may_lack(g, ver=None, other=None):\n',
     'def run_time_keys(g):   # PNL: the keys of the shaders only the running game makes (scripts/patch_upstream.py)\n'
     '    f = g.dir / \'shader_map.tsv\'\n'
     '    if not f.is_file() or os.environ.get(\'DM_GLSLC_CAPTURE\'): return set()\n'
     '    return {c[3] for c in (l.split(\'\\t\') for l in f.read_text(encoding=\'utf-8\').splitlines()) if len(c) > 4 and c[4].startswith(\'/glslc_capture/\')}\n\n\n'
     'def may_lack(g, ver=None, other=None):\n'),
    ('scripts/pack_android.py',
     '    return optional_keys(g) | (other_version_keys',
     '    return optional_keys(g) | run_time_keys(g) | (other_version_keys'),
    ('scripts/pack_android.py',
     "    if not map_keys(tmp / 'shader_map.tsv') and not no_nvn_shaders(g): raise",
     "    if not map_keys(tmp / 'shader_map.tsv') and not no_nvn_shaders(g) and not (run_time_keys(g) and map_keys(g.dir / 'shader_map.tsv') <= run_time_keys(g)): raise"),
    ('dm/gfx/tools/shader_split.py',
     "            print(f'[RED] main holds GLSL sources and imports glslcCompile, but there are no captured GLSLC outputs in {cap}: the shaders the game compiles at run time will have no translation', flush=True)",
     "            print('main compiles some of its shaders while it runs: Make missing shaders while playing translates those', flush=True)   # PNL"),
    # Every provisional profile with shader tables gets the decoder (after new-profile has run), also one that came with its tables (3decker-NX's, Cherry's: no split of ours
    # ran, so nothing said that the game is Oodle-compressed, and Bayonetta Origins' build found no shader). The mark file then says whether it decoded anything:
    # only such a split is checked against the profile's keys (ooz_split_checked)
    ('peanuts/scripts/peanuts_build.py',
     "    pymod, why = build_nxyaz0()   # shader_split.py's Yaz0 in C",
     "    pnl_ooz = REPO / 'peanuts/.build/ooz/unoodle'\n"
     "    pnl_pd = Path(os.environ['PNL_NEW_PROFILE']) / app if os.environ.get('PNL_NEW_PROFILE') and app else None\n"
     "    if pnl_pd and 'DM_OODLE_OOZ' not in pc and not os.environ.get('DM_OODLE_OOZ') and pnl_ooz.is_file() and (pnl_pd / 'shader_map.tsv').is_file():\n"
     "        pc['DM_OODLE_OOZ'], pc['PNL_OOZ_NEW_PROFILE'] = str(pnl_ooz), str(pnl_pd / 'oodle.used')   # PNL: for the Oodle-compressed files of this game, if it has any\n"
     "    pymod, why = build_nxyaz0()   # shader_split.py's Yaz0 in C"),
    # CopyCommands: a record that holds its own snapshot (the program of a BindProgram, the textures of SetRenderTargets, copies and clears) also holds the pointer to it.
    # Copied byte for byte, the pointer still named the snapshot in the source recording, which the game records over at once: Mario Golf: Super Rush takes each model's
    # set-up out of one scratch recording that way, and its draws were skipped ("program memory that holds no program") or took another model's program
    ('dm/gfx/nvn/hle_nvn.c',
     'enum { CMD_COPY_REC_MAX = (64 << 10) + 64 };\n',
     'enum { CMD_COPY_REC_MAX = (64 << 10) + 64 };\n'
     '// PNL (scripts/patch_upstream.py): the pointers of the record copied from s to d that name a snapshot inside s itself, moved to the copy\'s own\n'
     'static void cmd_copy_rebase(uint8_t *d, const uint8_t *s, uint32_t op, uint32_t size) {\n'
     '    size_t at[9]; int n = 0;\n'
     '    switch (op) {\n'
     '        case OP_BIND_PROGRAM: at[n++] = offsetof(p_bind_program, prog); break;\n'
     '        case OP_SET_RT: for (int i = 0; i < 8; i++) at[n++] = offsetof(p_set_rt, color) + 8 * (size_t)i; at[n++] = offsetof(p_set_rt, depth); break;\n'
     '        case OP_COPY_B2T: case OP_COPY_T2B: at[n++] = offsetof(p_copy_b2t, tex); break;\n'
     '        case OP_COPY_T2T: at[n++] = offsetof(p_copy_t2t, src); at[n++] = offsetof(p_copy_t2t, dst); break;\n'
     '        case OP_CLEAR_TEX: at[n++] = offsetof(p_clear_tex, tex); break;\n'
     '        case OP_DLSS: for (int i = 0; i < DLSS_TEXTURES; i++) at[n++] = offsetof(p_dlss, tex) + 8 * (size_t)i; break;\n'
     '        default: return;\n'
     '    }\n'
     '    for (int i = 0; i < n; i++) {\n'
     '        if (8 + at[i] + 8 > size) continue;\n'
     '        uint64_t v; memcpy(&v, d + 8 + at[i], 8);\n'
     '        if (v - (uint64_t)(uintptr_t)s >= size) continue;   // NULL, or the game\'s own object\n'
     '        v = v - (uint64_t)(uintptr_t)s + (uint64_t)(uintptr_t)d; memcpy(d + 8 + at[i], &v, 8);\n'
     '        static _Atomic int once; if (!atomic_exchange(&once, 1)) LOG("[nvn] PNL: CopyCommands: a copied record uses its own program and textures, not the source recording\'s");\n'
     '    }\n'
     '}\n'),
    ('dm/gfx/nvn/hle_nvn.c',
     '        memcpy(cmd_alloc(o, h.size), s, h.size);\n',
     '        { uint8_t *d = cmd_alloc(o, h.size); memcpy(d, s, h.size); cmd_copy_rebase(d, s, h.op, h.size); }   // PNL\n'),
    # A source list that calls another: the called list's records are copied too, as the driver's copy holds the commands and not a reference to them. The copy held a CALL into
    # the called recording, which the game may record over at once like the source (Mario Golf: Super Rush): the model then ran whatever stood there
    ('dm/gfx/nvn/hle_nvn.c',
     'static void cmd_copy_list(cmd_t *o, const uint8_t *s) {\n',
     'static void cmd_copy_list_at(cmd_t *o, const uint8_t *s, int depth) {   // PNL: depth, the called lists\n'),
    ('dm/gfx/nvn/hle_nvn.c',
     '        if (h.op == OP_JUMP && h.size >= 16) { memcpy(&s, s + 8, 8); continue; }\n        if (h.size < 8 ||',
     '        if (h.op == OP_JUMP && h.size >= 16) { memcpy(&s, s + 8, 8); continue; }\n'
     '        if (h.op == OP_CALL && h.size >= 16 && depth < 16) {   // PNL\n'
     '            const uint8_t *t; memcpy(&t, s + 8, 8);\n'
     '            { static _Atomic uint64_t k; uint64_t m = atomic_fetch_add(&k, 1) + 1; if (!(m & (m - 1))) LOG("[nvn] PNL: CopyCommands: a list the source calls is copied with it (%llu so far)", (unsigned long long)m); }\n'
     '            cmd_copy_list_at(o, t, depth + 1); s += h.size; continue;\n'
     '        }\n'
     '        if (h.size < 8 ||'),
    ('dm/gfx/nvn/hle_nvn.c',
     'NVN(nvnCommandBufferCopyCommands, void, NVNcommandBuffer *c, int n, const NVNcommandHandle *h) {\n',
     'static void cmd_copy_list(cmd_t *o, const uint8_t *s) { cmd_copy_list_at(o, s, 0); }   // PNL\n'
     'NVN(nvnCommandBufferCopyCommands, void, NVNcommandBuffer *c, int n, const NVNcommandHandle *h) {\n'),
    # PNL_LENT_KEEP=1: a grant of command memory that starts before a list whose tail is in a lent segment may only be a wide grant for the list in front of it (engines grant at
    # least 512 bytes for a list measured smaller and write only its records), so it does not free the segment: the list is still called. One that starts at the list, or inside it,
    # records over it. Past 512 MB of segments every overlap frees again
    ('dm/gfx/nvn/hle_nvn.c',
     '    for (int i = 0; i < g_nhostseg; i++) if (g_hostseg[i].busy && g_hostseg[i].org_hi > lo && g_hostseg[i].org_lo < hi) g_hostseg[i].busy = 0;\n',
     '    static int keep = -1; if (keep < 0) { const char *e = getenv("PNL_LENT_KEEP"); keep = e && *e == \'1\'; }   // PNL\n'
     '    for (int i = 0; i < g_nhostseg; i++) if (g_hostseg[i].busy && g_hostseg[i].org_hi > lo && g_hostseg[i].org_lo < hi) {\n'
     '        if (keep && g_hostseg[i].org_lo > lo && g_hostseg_bytes < (512u << 20)) {   // PNL\n'
     '            static uint64_t k; k++; if (!(k & (k - 1))) LOG("[nvn] PNL: a grant that starts before a list keeps the segment lent to it (%llu so far)", (unsigned long long)k);\n'
     '            continue; }\n'
     '        g_hostseg[i].busy = 0; }\n'),
    ('dm/gfx/nvn/hle_nvn.c',
     '    if (t == 1 || t % 1024 == 0) LOG("[nvn] the game\'s command memory ran short, the host lends a segment',
     '    if (!(t & (t - 1)) || t % 1024 == 0) LOG("[nvn] the game\'s command memory ran short, the host lends a segment'),
]

def online_rooms(root):
    """The co-op module and Peanuts Local as upstream's online/rooms-client branch has them (runtime/online): peer links that prove a room code and are encrypted"""
    import shutil
    src = Path(__file__).resolve().parent.parent / 'runtime/online'
    for f in sorted(src.rglob('*')):
        if f.is_file():
            shutil.copyfile(f, root / 'dm/peanuts' / f.relative_to(src))
    print('online rooms: the co-op module')

def ffr_patches(root):
    p = root / 'dm/games/0100606026F12000/patches.py'
    if p.exists():
        if FFR_MAIN in p.read_text(encoding='utf-8'): return
        sys.exit(f'[RED] {p} exists upstream now: the free-of-an-unknown-pointer cut is not added')
    p.write_text("# FINAL FANTASY RESONANCE (0100606026F12000): the rewriter's patches of this game's own builds (written by peanuts-native-linux scripts/patch_upstream.py ffr_patches)\n"
                 "CUTS = {\n"
                 f"  '{FFR_MAIN}': [\n"
                 "    (0xb0a1c, 'c0170390', '97ffff17', \"FMallocBinned3::Free of an unrecognized pointer: adrp x0 (the fatal error's file) → b main+0xb0878 (Free's epilogue): the block is leaked, not fatal\"),\n"
                 "  ],\n}\n", encoding='utf-8')
    print(f'wrote {p.relative_to(root)}')

# The shader translator: Maxwell's .FMZ on FMUL / FFMA (FP32). With it a product with a zero factor is zero whatever the other factor (Inf or NaN times 0 is 0, Direct3D 9's
# rule); the vendored translator read the bits (op.Fmz) and dropped them, so on the Vulkan replay 0 * Inf made NaN where the Switch makes 0 (upstream handles the Switch 2's
# .FMZ, AFmz in InstEmitAmpereAlu.cs, not the Switch's). FINAL FANTASY RESONANCE's depth-of-field and bloom passes wrote NaN outside the view (DM_VK_NANSCAN), and the picture
# flashed black, with black squares on the floor. ci/build.sh builds the translator again from this source and updates the lock and the chain headers
RYU_FA = 'dm/third_party/ryujinx/src/Ryujinx.Graphics.Shader/Instructions/InstEmitFloatArithmetic.cs'
def ryu_fmz(root):
    p = root / RYU_FA
    s = p.read_text(encoding='utf-8')
    if 'PNL: Maxwell .FMZ' in s: return
    reps = [
        ('EmitFfma(context, Instruction.FP32, srcA, srcB, srcC, op.Dest, op.NegA, op.NegC, op.Sat, op.WriteCC);',
         'EmitFfma(context, Instruction.FP32, srcA, srcB, srcC, op.Dest, op.NegA, op.NegC, op.Sat, op.WriteCC, ((int)op.Fmz & 2) != 0);', 5),
        ('EmitFmul(context, Instruction.FP32, op.Scale, srcA, srcB, op.Dest, op.NegA, op.Sat, op.WriteCC);',
         'EmitFmul(context, Instruction.FP32, op.Scale, srcA, srcB, op.Dest, op.NegA, op.Sat, op.WriteCC, ((int)op.Fmz & 2) != 0);', 3),
        ('EmitFmul(context, Instruction.FP32, MultiplyScale.NoScale, srcA, srcB, op.Dest, false, op.Sat, op.WriteCC);',
         'EmitFmul(context, Instruction.FP32, MultiplyScale.NoScale, srcA, srcB, op.Dest, false, op.Sat, op.WriteCC, ((int)op.Fmz & 2) != 0);', 1),
        ('            bool saturate,\n            bool writeCC)\n        {\n            bool isFP64 = fpType == Instruction.FP64;\n\n            srcB = context.FPNegate(srcB, negateB, fpType);\n            srcC = context.FPNegate(srcC, negateC, fpType);\n\n            Operand res = context.FPSaturate(context.FPFusedMultiplyAdd(srcA, srcB, srcC, fpType), saturate, fpType);\n',
         '            bool saturate,\n            bool writeCC,\n            bool fmz = false)\n        {\n            bool isFP64 = fpType == Instruction.FP64;\n\n            srcB = context.FPNegate(srcB, negateB, fpType);\n            srcC = context.FPNegate(srcC, negateC, fpType);\n\n            Operand fma = context.FPFusedMultiplyAdd(srcA, srcB, srcC, fpType);\n\n'
         '            if (fmz)   // PNL: Maxwell .FMZ: a zero factor makes the product 0, so the result is the addend (scripts/patch_upstream.py ryu_fmz)\n            {\n'
         '                fma = context.ConditionalSelect(context.BitwiseOr(context.FPCompareEqual(srcA, ConstF(0)), context.FPCompareEqual(srcB, ConstF(0))), srcC, fma);\n            }\n\n'
         '            Operand res = context.FPSaturate(fma, saturate, fpType);\n', 1),
        ('            bool saturate,\n            bool writeCC)\n        {\n            bool isFP64 = fpType == Instruction.FP64;\n\n            srcB = context.FPNegate(srcB, negateB, fpType);\n\n            if (scale != MultiplyScale.NoScale)\n',
         '            bool saturate,\n            bool writeCC,\n            bool fmz = false)\n        {\n            bool isFP64 = fpType == Instruction.FP64;\n\n            srcB = context.FPNegate(srcB, negateB, fpType);\n\n            if (scale != MultiplyScale.NoScale)\n', 1),
        ('            Operand res = context.FPSaturate(context.FPMultiply(srcA, srcB, fpType), saturate, fpType);\n',
         '            Operand mul = context.FPMultiply(srcA, srcB, fpType);\n\n'
         '            if (fmz)   // PNL: Maxwell .FMZ: a zero factor makes the product 0 (scripts/patch_upstream.py ryu_fmz)\n            {\n'
         '                mul = context.ConditionalSelect(context.BitwiseOr(context.FPCompareEqual(srcA, ConstF(0)), context.FPCompareEqual(srcB, ConstF(0))), ConstF(0), mul);\n            }\n\n'
         '            Operand res = context.FPSaturate(mul, saturate, fpType);\n', 1),
    ]
    for old, new, n in reps:
        c = s.count(old)
        if c != n: sys.exit(f'[RED] {RYU_FA}: {c} places for the .FMZ edit, not {n} (upstream changed):\n{old}')
        s = s.replace(old, new)
    p.write_text(s, encoding='utf-8')
    print(f'patched {RYU_FA} (Maxwell .FMZ)')

# Games whose Oodle shader archives the device's builder decodes with the open-source ooz worker, though upstream has no dm/games/<title ID>/pc_build.tsv
# "decode" row for them (peanuts_build.py pc_build: since Peanuts Native 0.2.0 that file, not a PC_DECODE table, says it). The pack is still made only when the
# split's shader keys are exactly the profile's (shader_split.py ooz_check), so a worker that decodes wrongly stops the build instead of making a broken pack.
# A title that has its own pc_build.tsv upstream is left as it is
PC_DECODE_EXTRA = {
    '010035F022078000': 'DRAGON BALL: Sparking! ZERO (Unreal IoStore, Oodle): its ShaderArchive IoStore chunks stopped the build at the split without a decoder',
}
def pc_decode_extra(root):
    n = 0
    for t, why in PC_DECODE_EXTRA.items():
        d = root / 'dm/games' / t
        if not d.is_dir(): sys.exit(f'[RED] {d}: no such game profile upstream (upstream changed): its Oodle decode row is not added')
        p = d / 'pc_build.tsv'
        if p.exists(): continue
        p.write_text('# PC builder facts for this game (peanuts/scripts/peanuts_build.py). Written by peanuts-native-linux scripts/patch_upstream.py pc_decode_extra\n'
                     f'decode\toodle\tPNL: {why}\n', encoding='utf-8')
        n += 1
    if n: print(f'wrote pc_build.tsv for {n} game(s) (Oodle decode)')
# A code mod's patch into a module's bss (Pokémon Legends: Z-A's Dynamic 60 FPS mod writes past its main's data): Eden and Atmosphère patch the module's whole memory,
# bss included, so such a mod works there; the builder refused it ("past the ...-byte limit"). The image may now grow into bss, and the patched NSO's data
# segment grows over what was written while bss shrinks by as much: the module's memory keeps its size and every address. A record past bss is still refused
EDITS += [
    ('dm/tools/patch_ips.py',
     'def apply_patches(image, patch_paths):\n',
     'def apply_patches(image, patch_paths, bss=0):   # PNL: bss, the module\'s bss size: a patch may write into it (Eden, Atmosphère)\n'),
    ('dm/tools/patch_ips.py',
     '            out = ips.apply(out, data, max_size=len(image), header=ips.NSO_HEADER)\n',
     '            out = ips.apply(out, data, max_size=len(image) + bss, header=ips.NSO_HEADER)   # PNL: into bss too\n'),
    ('dm/tools/patch_ips.py',
     "    struct.pack_into('<I', hdr, 0x3c, mod.bss)\n    body = b''\n    for i, (mo, sz) in enumerate(mod.segments):\n",
     "    segs, bss = list(mod.segments), mod.bss\n"
     "    dmo, dsz = segs[2]\n"
     "    if len(image) > dmo + dsz:   # PNL: a patch wrote into bss: the data segment takes those bytes, bss shrinks by as much (the module's memory stays the same)\n"
     "        extra = len(image) - (dmo + dsz)\n"
     "        if extra > bss: raise ips.Error(f'the patched image reaches {extra:#x} bytes past the data segment, more than the module\\'s bss ({bss:#x})')\n"
     "        segs[2] = (dmo, dsz + extra); bss -= extra\n"
     "    struct.pack_into('<I', hdr, 0x3c, bss)\n    body = b''\n    for i, (mo, sz) in enumerate(segs):\n"),
    ('dm/tools/patch_ips.py',
     '        image = apply_patches(mod.image, paths)\n',
     '        image = apply_patches(mod.image, paths, mod.bss)   # PNL: into bss too\n'),
    ('scripts/pack_android.py',
     '        image = patch_ips.apply_patches(mod.image, paths)\n',
     '        image = patch_ips.apply_patches(mod.image, paths, mod.bss)   # PNL: a patch into bss (Eden, Atmosphère)\n'),
]

# A damaged DLC file no longer stops the build (DRAGON BALL Xenoverse 2 with an 83-file DLC pack, one of them with a RomFS that fails its checksum): the import is
# run again without each DLC file the importer names as damaged, and the build says which were left out. PNL_SKIP_BAD_DLC=0 stops on it as before
EDITS += [
    ('peanuts/scripts/peanuts_build.py',
     "    cmd = [str(importer), '--keys', str(keys), 'nup', str(tmp), plan.app.lower(), str(plan.base_file)]\n"
     "    if plan.update_file: cmd.append(str(plan.update_file))\n"
     "    cmd += [str(f) for f in plan.dlc_files]\n"
     "    say(f'importing into {nup}')\n"
     "    ok = False\n"
     "    try:\n"
     "        rc, _ = run(cmd, dry, 'nup')\n"
     "        if rc: die(f'nup failed (exit code {rc})')\n",
     "    dlc = list(plan.dlc_files)   # PNL: less each damaged one the importer names\n"
     "    say(f'importing into {nup}')\n"
     "    ok = False\n"
     "    try:\n"
     "        while True:\n"
     "            cmd = [str(importer), '--keys', str(keys), 'nup', str(tmp), plan.app.lower(), str(plan.base_file)]\n"
     "            if plan.update_file: cmd.append(str(plan.update_file))\n"
     "            cmd += [str(f) for f in dlc]\n"
     "            if dry or not dlc or os.environ.get('PNL_SKIP_BAD_DLC') == '0':\n"
     "                rc, _ = run(cmd, dry, 'nup')\n"
     "                if rc: die(f'nup failed (exit code {rc})')\n"
     "                break\n"
     "            print('+ ' + shown(cmd), flush=True)\n"
     "            tail = ''\n"
     "            try:\n"
     "                pr = subprocess.Popen(cmd, env=ENV, stdout=subprocess.PIPE, stderr=subprocess.STDOUT)\n"
     "                for chunk in iter(lambda: pr.stdout.read1(65536), b''):\n"
     "                    t = chunk.decode('utf-8', 'replace'); sys.stdout.write(t); sys.stdout.flush(); tail = (tail + t)[-65536:]\n"
     "                rc = pr.wait()\n"
     "            except OSError as e: die(f'nup: cannot run {cmd[0]}: {e}')\n"
     "            if not rc: break\n"
     "            bad = [f for f in dlc if any(Path(f).name + ': the DLC ' in l and ' is damaged' in l for l in tail.splitlines())]\n"
     "            if not bad: die(f'nup failed (exit code {rc})')\n"
     "            for f in bad:\n"
     "                say(f'[RED] left out the damaged DLC {Path(f).name} (it fails its checksum: download it again to have it); importing the rest again')\n"
     "                dlc.remove(f)\n"
     "            Path(str(tmp)).unlink(missing_ok=True)\n"),
]

# DLC put beside the game after its .nup was made (Xenoverse 2: a bigger DLC folder whose files are dated before the .nup): the .nup was reused by the files' dates
# alone and the game went on without them. Its add-ons are compared with the files now. <nup>.dlc.tsv keeps the versions that went in and, by its SHA-256, each damaged
# file left out, so that one does not import the game again at every build. An add-on whose file is gone stays in the .nup: nothing is made again for it
EDITS += [
    ('peanuts/scripts/peanuts_build.py',
     "Plan = namedtuple('Plan', 'app name base_file version update_file dlc_files')\n",
     "Plan = namedtuple('Plan', 'app name base_file version update_file dlc_files')\n"
     "TITLES = []   # PNL: every title the probe found (dlc_titles)\n"),
    ('peanuts/scripts/peanuts_build.py',
     "        if (t.file, t.title) in sized: SIZES[(t.file, t.title)] = sized[(t.file, t.title)] + (t.app,)\n    return titles\n",
     "        if (t.file, t.title) in sized: SIZES[(t.file, t.title)] = sized[(t.file, t.title)] + (t.app,)\n    TITLES.extend(titles)\n    return titles\n"),
    ('peanuts/scripts/peanuts_build.py',
     "def import_nup(importer, keys, nup, plan, dry, force):\n",
     "def file_sha(f):   # PNL\n"
     "    import hashlib\n"
     "    with open(f, 'rb') as h: return hashlib.file_digest(h, 'sha256').hexdigest()\n"
     "\n"
     "\n"
     "def dlc_titles(app, files):   # PNL: {add-on's title ID: (version, file)} of the DLC files, the newest of each\n"
     "    out = {}\n"
     "    for t in TITLES:\n"
     "        if t.app == app and t.kind not in ('base', 'update') and t.file in files and (t.title not in out or t.version > out[t.title][0]): out[t.title] = (t.version, t.file)\n"
     "    return out\n"
     "\n"
     "\n"
     "def dlc_note(nup): return Path(str(nup) + '.dlc.tsv')\n"
     "\n"
     "\n"
     "def new_dlc(nup, plan):\n"
     "    \"\"\"PNL: the DLC files whose add-on is not in the .nup, or is there in an older version; [] too when the .nup does not read (the pack step says so)\"\"\"\n"
     "    want = dlc_titles(plan.app, plan.dlc_files)\n"
     "    if not want: return []\n"
     "    tools = str(Path(__file__).resolve().parents[2] / 'dm' / 'tools')\n"
     "    if tools not in sys.path: sys.path.append(tools)\n"
     "    try:\n"
     "        import nup as nup_mod\n"
     "        have = {f'{p.title_id:016X}' for p in nup_mod.open_nup(str(nup)).packages}\n"
     "    except Exception as e: say(f'[RED] the add-ons in {nup} could not be listed ({e}): used as it is'); return []\n"
     "    went, out = {}, {}\n"
     "    note = dlc_note(nup)\n"
     "    if note.is_file() and note.stat().st_mtime >= nup.stat().st_mtime:   # else of an earlier .nup\n"
     "        for line in note.read_text(encoding='utf-8', errors='replace').splitlines():\n"
     "            c = line.split('\\t')\n"
     "            if len(c) == 3 and c[0] == 'in' and c[2].isdigit(): went[c[1]] = int(c[2])\n"
     "            elif len(c) == 3 and c[0] == 'out': out.setdefault(c[1], set()).add(c[2])\n"
     "    return [f for t, (v, f) in want.items() if (t.upper() not in have or v > went.get(t, v)) and not (t in out and file_sha(f) in out[t])]\n"
     "\n"
     "\n"
     "def import_nup(importer, keys, nup, plan, dry, force):\n"),
    ('peanuts/scripts/peanuts_build.py',
     "    if nup.is_file() and not force and nup.stat().st_mtime > max(f.stat().st_mtime for f in inputs):\n"
     "        say(f'reusing {nup} (newer than its inputs; --force-nup rebuilds it)')\n"
     "        return\n",
     "    if nup.is_file() and not force and nup.stat().st_mtime > max(f.stat().st_mtime for f in inputs):\n"
     "        more = new_dlc(nup, plan)   # PNL\n"
     "        if not more:\n"
     "            say(f'reusing {nup} (newer than its inputs; --force-nup rebuilds it)')\n"
     "            return\n"
     "        say(f'{len(more)} DLC of yours not in the game file of the last build yet: importing the game again with them')\n"
     "        for f in more: say(f'  new: {Path(f).name}')\n"),
    ('peanuts/scripts/peanuts_build.py',
     "    if rc or 'ok,' not in last:\n"
     "        nup.unlink(missing_ok=True)   # so the next run rebuilds it rather than reusing a broken file\n"
     "        die(f'verify failed for {nup} (the .nup was removed): {last or \"no output\"}')\n"
     "    say(last)\n",
     "    if rc or 'ok,' not in last:\n"
     "        nup.unlink(missing_ok=True)   # so the next run rebuilds it rather than reusing a broken file\n"
     "        die(f'verify failed for {nup} (the .nup was removed): {last or \"no output\"}')\n"
     "    say(last)\n"
     "    try:   # PNL: what went in and what did not (new_dlc)\n"
     "        left = [f for f in plan.dlc_files if f not in dlc]\n"
     "        dlc_note(nup).write_text(''.join(f'in\\t{t}\\t{v}\\n' for t, (v, _f) in dlc_titles(plan.app, dlc).items())\n"
     "                                 + ''.join(f'out\\t{t}\\t{file_sha(f)}\\n' for t, (_v, f) in dlc_titles(plan.app, left).items()), encoding='utf-8')\n"
     "    except OSError as e: say(f'[RED] {dlc_note(nup)} was not written: {e}')\n"),
]

# A file that does not read as a Switch file though the launcher's scan had read it (Xenoverse 2 with 88 DLC files, one "not an NSP, XCI or NCA"): read again up to four
# times, past the system's cache and with pauses, and used as soon as it reads. One that never does stops the build, which says what the file starts with
EDITS += [
    ('peanuts/scripts/peanuts_build.py',
     "def probe(importer, keys, files):\n    say(f'probing {len(files)} file(s)')\n",
     "def probe(importer, keys, files, left=4):\n    say(f'probing {len(files)} file(s)')\n"),
    ('peanuts/scripts/peanuts_build.py',
     "    for f in files:\n        if str(f) not in with_titles: die(f'the importer found no title in {f} (its message is above)')\n",
     "    bad = [f for f in files if str(f) not in with_titles]\n"
     "    if bad and left:   # PNL: again, from the card itself\n"
     "        say(f'{len(bad)} file(s) did not read: trying again'); time.sleep(6 - left)\n"
     "        for f in bad:\n"
     "            try:\n"
     "                with open(f, 'rb') as h: os.posix_fadvise(h.fileno(), 0, 0, os.POSIX_FADV_DONTNEED)\n"
     "            except (OSError, AttributeError): pass\n"
     "        titles += probe(importer, keys, bad, left - 1)\n"
     "    elif bad:\n"
     "        for f in bad:\n"
     "            try:\n"
     "                with open(f, 'rb') as h: size, head = os.fstat(h.fileno()).st_size, h.read(16)\n"
     "                what = f'{size} bytes, it starts with {head.hex(\" \")}' + (': only zeros, so the copy on the card is not complete' if not any(head) else '')\n"
     "            except OSError as e: what = str(e)\n"
     "            say(f'[RED] {Path(f).name} does not read as a Switch file ({what})')\n"
     "        die(f'the importer could not read {len(bad)} of your files, tried five times: copy {\"it\" if len(bad) == 1 else \"them\"} to the card again, then build again (named above)')\n"),
    # a file that is an HFS0 (a card's secure partition on its own) under an .nsp name, which Eden opens too
    ('dm/peanuts/import/nx_nca.c',
     """    if (!memcmp(h, "PFS0", 4)) { c->kind = 0; if (read_fs0(c, 0, 0, NULL)) goto fail; }\n""",
     """    if (!memcmp(h, "PFS0", 4)) { c->kind = 0; if (read_fs0(c, 0, 0, NULL)) goto fail; }\n    else if (!memcmp(h, "HFS0", 4)) { c->kind = 0; if (read_fs0(c, 0, 1, NULL)) goto fail; }\n"""),
]

# The shader library is built with the AppImage's own Python, never the system's: ArmadaOS moved to Python 3.15, whose zstd made shader_python() take it, and the worker
# processes (the launcher's DMSH_VK_WORKER, 3.14) were then given its sys.path: "SyntaxError: lazy import re" and no build (Age of Calamity; every game)
EDITS += [
    ('scripts/pack_android.py',
     "    else: cands = ([sys.executable] if split else []) + [shutil.which('python3.14'), shutil.which('python3'), sys.executable]\n",
     "    else: cands = [sys.executable, shutil.which('python3.14'), shutil.which('python3')]   # PNL: this one first\n"),
    # a worker of another Python version keeps its own standard library
    ('dm/gfx/tools/split_pool.py',
     "path, tool, *script = pickle.load(r)\nsys.path[:] = path\n",
     "path, tool, *script = pickle.load(r)\n"
     "if path[:1] and isinstance(path[0], tuple) and path[0] != tuple(sys.version_info[:2]): sys.path[:] = [p for p in path[1:] if 'python3' not in p] + sys.path   # PNL\n"
     "else: sys.path[:] = [p for p in path if not isinstance(p, tuple)]\n"),
    ('dm/gfx/tools/split_pool.py',
     "w.write(pickle.dumps((sys.path, tool) if argv is None else (sys.path, tool, list(argv), dict(init_globals or {}))))",
     "path = [tuple(sys.version_info[:2]), *sys.path]; w.write(pickle.dumps((path, tool) if argv is None else (path, tool, list(argv), dict(init_globals or {}))))"),
]

# Try it anyway (the launcher's experimental build of a game Peanuts Native has no profile for): PNL_NEW_PROFILE=<profiles folder>. The profile check lets the
# game through, and once the .nup is there pnl_tool.py new-profile writes a provisional profile into that folder (DM_GAMES_DIR), which the pack then uses.
# A profile in DM_GAMES_DIR also counts for the check (a game tried before)
EDITS += [
    ('peanuts/scripts/peanuts_build.py',
     "def check_profile(app, version, any_version):\n    tsv = REPO / 'dm' / 'games' / app / 'game.tsv'\n    if not tsv.is_file(): die(f'no profile for {app} in dm/games: the pack cannot be made')\n",
     "def check_profile(app, version, any_version):\n    tsv = REPO / 'dm' / 'games' / app / 'game.tsv'\n"
     "    if not tsv.is_file():   # PNL: a provisional profile (DM_GAMES_DIR), or one made after the import (PNL_NEW_PROFILE)\n"
     "        tsv = next((Path(d) / app / 'game.tsv' for d in os.environ.get('DM_GAMES_DIR', '').split(os.pathsep) if d and (Path(d) / app / 'game.tsv').is_file()), tsv)\n"
     "    if not tsv.is_file() and os.environ.get('PNL_NEW_PROFILE'): say(f'no profile for {app}: a provisional one is made from the game files after the import'); return\n"
     "    if not tsv.is_file(): die(f'no profile for {app} in dm/games: the pack cannot be made')\n"),
    ('peanuts/scripts/peanuts_build.py',
     "    if 'DM_UE_DECODE' in pc:   # the folder the split decodes the Unreal archives into",
     "    if os.environ.get('PNL_NEW_PROFILE') and not args.dry_run and nup and app:   # PNL: Try it anyway: the provisional profile from the .nup (pnl_tool.py new-profile)\n"
     "        rc = subprocess.call([sys.executable, str(REPO / 'pnl_tool.py'), 'new-profile', str(nup), app, os.environ['PNL_NEW_PROFILE'], os.environ.get('PNL_GAME_NAME', '')], env=ENV)\n"
     "        if rc: die(f'the provisional profile was not made (exit code {rc})')\n"
     "    if 'DM_UE_DECODE' in pc:   # the folder the split decodes the Unreal archives into"),
    # after the pack: the experimental profile's mem_used from the rewritten modules (pnl_tool.py after-pack), which the launcher's runtime profile reads at each start
    ('peanuts/scripts/peanuts_build.py',
     "    timings['pack'] = time.monotonic() - t\n",
     "    timings['pack'] = time.monotonic() - t\n"
     "    if os.environ.get('PNL_NEW_PROFILE') and not args.dry_run:   # PNL: Try it anyway\n"
     "        for pid, pack_dir in packs:\n"
     "            if pid: subprocess.call([sys.executable, str(REPO / 'pnl_tool.py'), 'after-pack', str(pack_dir), pid, os.environ['PNL_NEW_PROFILE']], env=ENV)\n"),
]

# Which games' Unreal shader archives (and Oodle streams) this computer decodes comes from dm/games/<title ID>/pc_build.tsv, which is not part of a build kit, and 13 of upstream's own
# profiles with /ue_shaders/ rows have none either: Spyro Reignited Trilogy, Crash Bandicoot 4, Minecraft Dungeons, Sifu, Bloodstained and some 35 more stopped with "needs a step this
# computer cannot run" (build log 2026-12-27), though the split reads them here. Without the file they are decoded like the listed ones, for profiles with such rows and for games only a kit
# brought. The shaders must still be all of the profile's (a key is the hash of the shader's bytes); more than those do no harm, the library is the profile's
EDITS += [
    ('peanuts/scripts/peanuts_build.py',
     "    decode = pc_build(app)[0]\n    if not given",
     "    decode = pc_build(app)[0]\n    auto = decode is None and pnl_auto_decode(app)   # PNL\n    if auto: decode = 'oodle' if build_unoodle()[0] else 'unreal'\n    if not given"),
    ('peanuts/scripts/peanuts_build.py',
     "        env['DM_OODLE_OOZ'] = str(exe)\n",
     "        env['DM_OODLE_OOZ'] = str(exe)\n        if auto: env['PNL_OOZ_AUTO'] = '1'   # PNL: pack_android.py ooz_split_checked\n"),
    ('peanuts/scripts/peanuts_build.py',
     "def pc_decode(app, name=None):\n",
     "def pnl_auto_decode(app):\n"
     "    \"\"\"PNL: a game without pc_build.tsv whose shaders may need decoding: its map has /ue_shaders/ rows, or only a build kit brought it (pnl_kits.py kit_place)\"\"\"\n"
     "    k = REPO / 'pnl-kit-base'\n"
     "    return profile_has(app, '/ue_shaders/') or (k / f'{app}.kit').is_file() and not (k / app).exists() and (REPO / 'dm' / 'games' / app / 'shader_map.tsv').is_file()\n\n\n"
     "def pc_decode(app, name=None):\n"),
    ('scripts/pack_android.py',
     "    if lost or (more and not os.environ.get('PNL_NEW_PROFILE')):   # PNL: a provisional profile's own tables came from the same decoder\n",
     "    if lost or (more and not os.environ.get('PNL_NEW_PROFILE') and not os.environ.get('PNL_OOZ_AUTO')):   # PNL: a provisional profile's own tables came from the same decoder\n"),
    ('scripts/pack_android.py',
     "+ ' and no other', flush=True)\n",
     "+ (f' and {len(more):,} more, which are not built' if more else ' and no other'), flush=True)\n"),
]

# DRAGON BALL Xenoverse 2 aborts at its title screen (nn::diag abort, Result 0x2a2, main+0x93a188) when nn::friends::UserPresence::Initialize or Commit fails: it
# checks both. A console offline still takes a presence (it is kept until the next connection), so the offline host takes it too and sends it nowhere, as
# dm/peanuts/net/pn_friends.c does online. SetDescription likewise. No game was seen to need the failure
EDITS += [
    ('dm/host/hle_friends.c',
     'HLE_FORCE("_ZN2nn7friends12UserPresence10InitializeERKNS_7account3UidE", "presence unavailable (cut)", Result, h_fr_UpInit, void *self, const void *uid) { (void)self; (void)uid; return RES_FAIL; }',
     'HLE_FORCE("_ZN2nn7friends12UserPresence10InitializeERKNS_7account3UidE", "presence kept, sent nowhere (PNL)", Result, h_fr_UpInit, void *self, const void *uid) { (void)self; (void)uid; return RES_OK; }'),
    ('dm/host/hle_friends.c',
     'HLE_FORCE("_ZN2nn7friends12UserPresence14SetDescriptionEPKc", "presence unavailable (cut)", Result, h_fr_UpDesc, void *self, const char *s) { (void)self; (void)s; return RES_FAIL; }',
     'HLE_FORCE("_ZN2nn7friends12UserPresence14SetDescriptionEPKc", "presence kept, sent nowhere (PNL)", Result, h_fr_UpDesc, void *self, const char *s) { (void)self; (void)s; return RES_OK; }'),
    ('dm/host/hle_friends.c',
     'HLE_FORCE("_ZN2nn7friends12UserPresence6CommitEv", "presence unavailable (cut)", Result, h_fr_UpCommit, void *self) { (void)self; return RES_FAIL; }',
     'HLE_FORCE("_ZN2nn7friends12UserPresence6CommitEv", "presence kept, sent nowhere (PNL)", Result, h_fr_UpCommit, void *self) { (void)self; return RES_OK; }'),
]


# The copy of a control section kept for DM_NVN_SHDUMP (on in every game: Make missing shaders while playing) took 0x880 bytes whatever the section's own length. The Witcher 3's
# are 0x850 bytes, one ended at the end of its heap block and the copy read past it: "CRASH sig=11 addr=0x4c27100000 ... libc.so (memcpy)", h_nvnProgramSetShaders
EDITS += [
    ('dm/gfx/nvn/hle_nvn.c',
     'memcpy(c, sd[i].control, nvn2_ctl(sd[i].control) ? 0xd8 : 0x880);',
     'memcpy(c, sd[i].control, pnl_ctl_size(sd[i].control)); /* PNL: its own length */'),
    ('dm/gfx/nvn/hle_nvn.c',
     'static int keys_hash(const NVNshaderData *sd, int mapped, uint8_t out[8]) {',
     'static uint32_t pnl_ctl_size(const void *control) {   // PNL: the bytes of a control section that may be read\n'
     '    if (nvn2_ctl(control)) return 0xd8;\n'
     '    uint32_t n, code; nvn_ctl_lens(control, &n, &code); return n;\n'
     '}\n'
     'static int keys_hash(const NVNshaderData *sd, int mapped, uint8_t out[8]) {'),
]


# DM_NVN_SHDUMP saves each missing shader once: a program with a missing key is not kept on Linux (PNL rekey above), so its next draws come here again and
# would write the same two files at every draw. pnl_tool.py launch sets DM_NVN_SHDUMP for an experimental profile (Try it anyway)
EDITS += [
    ('dm/gfx/vk_android/vka_shader.c',
     'static int mem_read(uint64_t addr, void *out, size_t n) {',
     '#ifdef PEANUTS_LINUX   // PNL: a key saved once (DM_NVN_SHDUMP): 1 the first time; 0 after, or when the table is full\n'
     'static int pnl_dump_once(uint64_t key) {\n'
     '    static _Atomic uint64_t seen[16384];\n'
     '    if (!key) key = 1;\n'
     '    for (unsigned i = (unsigned)(key ^ key >> 29) & 16383, n = 0; n < 16384; i = (i + 1) & 16383, n++) {\n'
     '        uint64_t z = 0;\n'
     '        if (atomic_compare_exchange_strong(&seen[i], &z, key)) return 1;\n'
     '        if (z == key) return 0;\n'
     '    }\n'
     '    return 0;\n'
     '}\n'
     '#endif\n'
     'static int mem_read(uint64_t addr, void *out, size_t n) {'),
    ('dm/gfx/vk_android/vka_shader.c',
     'if (shd && p->sd[i].control) {',
     'if (shd && p->sd[i].control\n#ifdef PEANUTS_LINUX\n                && pnl_dump_once(key)   // (PNL)\n#endif\n                ) {'),
]


# A shader package split before the profile's map gained shaders (Try it anyway: the shaders saved in play, pnl_tool.py new-profile) is split again, not
# reused: vk_android_build.py stops on keys the package lacks ("91 of the 4054 shaders to build are not in the package", Xenoverse 2). Only the work folder's
# own package, and only for keys not listed as another build's (_absent.tsv)
EDITS += [
    ('scripts/pack_android.py',
     "        if not pkg.is_dir(): split_shaders(a, g, vdir, pkg, parts, aoc, collected_nros(work))   # also into a --shader-pkg folder that is not there yet",
     "        if pkg.is_dir() and not a.shader_pkg and (g.dir / 'shader_map.tsv').is_file() and pkg.with_name('shader_map.tsv').is_file():   # PNL\n"
     "            gone = map_keys(g.dir / 'shader_map.tsv') - map_keys(pkg.with_name('shader_map.tsv'))\n"
     "            if gone and (pkg / '_absent.tsv').is_file(): gone -= set((pkg / '_absent.tsv').read_text().split())\n"
     "            if gone:\n"
     "                print(f'shaders: the profile has {len(gone)} shaders the saved package {pkg} lacks: splitting again', flush=True)\n"
     "                shutil.rmtree(pkg, ignore_errors=True)\n"
     "        if not pkg.is_dir(): split_shaders(a, g, vdir, pkg, parts, aoc, collected_nros(work))   # also into a --shader-pkg folder that is not there yet"),
]


# Image creation through a PNL wrapper: a ring of the last create infos for the crash report, and the driver's own support query before each one (Rhythm Heaven
# Groove's Yum Bot game: Turnip crashed in tu_image_init). PNL_IMG_GUARD=1 refuses what the driver says it does not support
EDITS += [
    ('dm/gfx/vk_android/vka_dev.c', '#include "vka_auto.h"\n', '#include "vka_auto.h"\n#ifdef PEANUTS_LINUX\n// PNL: every vkCreateImage goes through here (scripts/patch_upstream.py). Rhythm Heaven Groove\'s Yum Bot game crashed the Thor\'s Turnip (Mesa 27.0-devel) inside\n// tu_image_init, at the start of the song, on a create info the driver cannot take. The image\'s description is kept in a ring (pnl_img_dump prints it at a\n// crash), one the driver says it does not support (vkGetPhysicalDeviceImageFormatProperties, the view formats of a VkImageFormatListCreateInfo) is logged,\n// and with PNL_IMG_GUARD=1 refused with VK_ERROR_FORMAT_NOT_SUPPORTED instead of handed to the driver\ntypedef struct { uint32_t fmt, type, tiling, usage, flags, w, h, d, mips, layers, samples, nview, view[6]; } pnl_img_rec;\nstatic pnl_img_rec g_pnl_img[8]; static _Atomic unsigned g_pnl_img_n;\nstatic PFN_vkCreateImage g_pnl_img_real;\nvoid pnl_img_dump(void) {\n    unsigned n = atomic_load(&g_pnl_img_n);\n    if (!n) return;\n    fprintf(stderr, "[dm] PNL: the last %u images asked of the driver, newest last:\\n", n < 8 ? n : 8);\n    for (unsigned i = n < 8 ? 0 : n - 8; i < n; i++) { const pnl_img_rec *r = &g_pnl_img[i & 7];\n        fprintf(stderr, "[dm]   #%u VkFormat %u type %u tiling %u usage %#x flags %#x %ux%ux%u mips %u layers %u samples %u views", i, r->fmt, r->type, r->tiling, r->usage, r->flags, r->w, r->h, r->d, r->mips, r->layers, r->samples);\n        for (uint32_t k = 0; k < r->nview && k < 6; k++) fprintf(stderr, " %u", r->view[k]);\n        fprintf(stderr, r->nview ? " (%u)\\n" : " none\\n", r->nview); }\n}\nstatic VKAPI_ATTR VkResult VKAPI_CALL pnl_img_create(VkDevice dev, const VkImageCreateInfo *ci, const VkAllocationCallbacks *al, VkImage *out) {\n    if (!ci) return g_pnl_img_real(dev, ci, al, out);\n    const VkImageFormatListCreateInfo *fl = NULL;\n    for (const VkBaseInStructure *b = ci->pNext; b; b = b->pNext) if (b->sType == VK_STRUCTURE_TYPE_IMAGE_FORMAT_LIST_CREATE_INFO) fl = (const VkImageFormatListCreateInfo *)b;\n    unsigned slot = atomic_fetch_add(&g_pnl_img_n, 1) & 7; pnl_img_rec *r = &g_pnl_img[slot];\n    *r = (pnl_img_rec){ci->format, ci->imageType, ci->tiling, ci->usage, ci->flags, ci->extent.width, ci->extent.height, ci->extent.depth, ci->mipLevels, ci->arrayLayers, ci->samples, fl ? fl->viewFormatCount : 0, {0}};\n    for (uint32_t k = 0; fl && k < fl->viewFormatCount && k < 6; k++) r->view[k] = fl->pViewFormats ? fl->pViewFormats[k] : 0xffffffffu;\n    char why[160] = "";\n    if (ci->tiling == VK_IMAGE_TILING_OPTIMAL || ci->tiling == VK_IMAGE_TILING_LINEAR) {\n        VkImageFormatProperties p; VkResult q = VK_SUCCESS;\n        if (!(ci->flags & VK_IMAGE_CREATE_EXTENDED_USAGE_BIT))   // (with it the image\'s own format need not take every usage)\n            q = vk.vkGetPhysicalDeviceImageFormatProperties(V.pd, ci->format, ci->imageType, ci->tiling, ci->usage, ci->flags, &p);\n        if (ci->format == VK_FORMAT_UNDEFINED) snprintf(why, sizeof why, "format UNDEFINED");\n        else if (q) snprintf(why, sizeof why, "the driver does not support format, usage and flags together (%d)", q);\n        else if (!(ci->flags & VK_IMAGE_CREATE_EXTENDED_USAGE_BIT) && (ci->extent.width > p.maxExtent.width || ci->extent.height > p.maxExtent.height || ci->extent.depth > p.maxExtent.depth ||\n                 ci->mipLevels > p.maxMipLevels || ci->arrayLayers > p.maxArrayLayers || !(ci->samples & p.sampleCounts)))\n            snprintf(why, sizeof why, "past the driver\'s limits (max %ux%ux%u, %u levels, %u layers, samples %#x)", p.maxExtent.width, p.maxExtent.height, p.maxExtent.depth, p.maxMipLevels, p.maxArrayLayers, p.sampleCounts);\n        for (uint32_t k = 0; !why[0] && fl && k < fl->viewFormatCount; k++) {\n            VkFormat vf = fl->pViewFormats ? fl->pViewFormats[k] : VK_FORMAT_UNDEFINED; VkFormatProperties fp = {0};\n            if (vf != VK_FORMAT_UNDEFINED) vk.vkGetPhysicalDeviceFormatProperties(V.pd, vf, &fp);\n            if (vf == VK_FORMAT_UNDEFINED || !(fp.optimalTilingFeatures | fp.linearTilingFeatures)) snprintf(why, sizeof why, "view format %u of the format list is not one the driver knows", (unsigned)vf);\n        }\n    }\n    if (why[0]) {\n        static _Atomic int nl; int guard = VKA_ENV("PNL_IMG_GUARD", 0) != 0;\n        if (atomic_fetch_add(&nl, 1) < 24) VRED("PNL: image VkFormat %u type %u tiling %u usage %#x flags %#x %ux%ux%u mips %u layers %u samples %u: %s%s", ci->format, ci->imageType, ci->tiling, ci->usage, ci->flags,\n                                               ci->extent.width, ci->extent.height, ci->extent.depth, ci->mipLevels, ci->arrayLayers, ci->samples, why, guard ? ": refused (PNL_IMG_GUARD)" : ": handed to the driver anyway (PNL_IMG_GUARD=1 refuses it)");\n        if (guard) { if (out) *out = VK_NULL_HANDLE; return VK_ERROR_FORMAT_NOT_SUPPORTED; }\n    }\n    return g_pnl_img_real(dev, ci, al, out);\n}\n#endif\n'),
    ('dm/gfx/vk_android/vka_dev.c', '    VKA_DEVICE_FNS(D)\n#undef D\n', '    VKA_DEVICE_FNS(D)\n#undef D\n#ifdef PEANUTS_LINUX\n    if (vk.vkCreateImage && VKA_ENV("PNL_IMG_WRAP", 1)) { g_pnl_img_real = vk.vkCreateImage; vk.vkCreateImage = pnl_img_create; }   // PNL (above)\n#endif\n'),
    ('dm/host/crash.c', '    {   extern void pnl_gw_dump(uint64_t lo, uint64_t hi) __attribute__((weak));\n', '    {   extern void pnl_img_dump(void) __attribute__((weak)); if (pnl_img_dump) pnl_img_dump(); }   // PNL: the images last asked of the driver (vka_dev.c)\n    {   extern void pnl_gw_dump(uint64_t lo, uint64_t hi) __attribute__((weak));\n'),
    ('dm/host/crash.c', 'static void on_crash(int sig, siginfo_t *si, void *uc_) {\n', '#ifdef PEANUTS_LINUX\n// PNL (scripts/patch_upstream.py): memory the GPU driver maps (a placed pool) cannot be read with process_vm_readv, which left it out of the crash report (Bayonetta 3\'s\n// archive); a write to a pipe reads it with the thread\'s own access, and fails instead of faulting\nstatic int pnl_pipe_read(uint64_t a, void *dst, size_t n) {\n    int p[2]; if (n > 4096 || pipe(p)) return -1;\n    ssize_t w = write(p[1], (const void *)(uintptr_t)a, n), r = w == (ssize_t)n ? read(p[0], dst, n) : -1;\n    close(p[0]); close(p[1]); return r == (ssize_t)n ? 0 : -1;\n}\nstatic void pnl_mem_line(const char *when) {   // the memory left, by system calls only\n    char b[2048]; int fd = open("/proc/meminfo", O_RDONLY | O_CLOEXEC); if (fd < 0) return;\n    ssize_t n = read(fd, b, sizeof b - 1); close(fd); if (n <= 0) return; b[n] = 0;\n    long v[2] = {-1, -1}; const char *k[2] = {"MemAvailable:", "SwapFree:"};\n    for (int i = 0; i < 2; i++) { const char *q = strstr(b, k[i]); if (q) v[i] = strtol(q + strlen(k[i]), NULL, 10) >> 10; }\n    fprintf(stderr, "[dm] PNL: memory %s: %ld MiB available, %ld MiB of swap free\\n", when, v[0], v[1]);\n}\n#endif\nstatic void on_crash(int sig, siginfo_t *si, void *uc_) {\n'),
    ('dm/host/crash.c', '#include <signal.h>\n', '#include <signal.h>\n#include <fcntl.h>\n'),
    # Rhythm Heaven Groove's Yum Bot: a render target object carrying a letter texture's serial (pnl_tex_fix)
    ('dm/gfx/nvn/hle_nvn.c',
     'static int texpool_reg_id(const NVNtexturePool *tp, int id) {',
     '#ifdef PEANUTS_LINUX\n// PNL (scripts/patch_upstream.py): a texture object whose serial names another texture. Rhythm Heaven Groove\'s Yum Bot game draws every frame into a render target whose\n// object carries serial 64, a 23x33 R8 letter texture, while its own description is RGBA8 at other storage: the object\'s description changed without an\n// nvnTextureInitialize (copied over a slot that held the letter, its serial left behind). The bot was drawn into the letter (no bot on screen, the letter\'s word lost).\n// Each Initialize notes its serial\'s storage, format and size; an object met with a serial whose note differs takes the serial of the last texture initialized with its\n// own storage and shape, else a new one. PNL_TEX_SERIAL_FIX=1 (the launcher sets it for Rhythm Heaven Groove)\ntypedef struct { uint64_t serial; const void *mem; uint32_t fmt, w, h; } pnl_tsn;\n#define PNL_TSN 8192\nstatic pnl_tsn g_pnl_by_serial[PNL_TSN], g_pnl_by_mem[PNL_TSN]; static pthread_mutex_t g_pnl_ts_mu = PTHREAD_MUTEX_INITIALIZER;\nstatic int pnl_ts_on(void) { static int on = -1; if (on < 0) { const char *e = getenv("PNL_TEX_SERIAL_FIX"); on = e && atoi(e) != 0; } return on; }\nstatic unsigned pnl_ts_h(uint64_t v) { v *= 0x9E3779B97F4A7C15ull; return (unsigned)(v >> 51) & (PNL_TSN - 1); }\nstatic void pnl_ts_note(const tex_t *o) {\n    if (!pnl_ts_on() || !o->serial) return;\n    pnl_tsn n = {o->serial, o->mem, o->d.format, o->d.width, o->d.height};\n    pthread_mutex_lock(&g_pnl_ts_mu);\n    g_pnl_by_serial[pnl_ts_h(o->serial)] = n;\n    if (o->mem) g_pnl_by_mem[pnl_ts_h((uint64_t)(uintptr_t)o->mem)] = n;\n    pthread_mutex_unlock(&g_pnl_ts_mu);\n}\nstatic void pnl_tex_fix(const NVNtexture *t_) {\n    tex_t *o = (tex_t *)t_;\n    if (!o || !pnl_ts_on() || o->magic != MAGIC(\'T\', \'E\', \'X\', 0) || !o->serial) return;\n    pthread_mutex_lock(&g_pnl_ts_mu);\n    const pnl_tsn *n = &g_pnl_by_serial[pnl_ts_h(o->serial)];\n    if (n->serial != o->serial || (n->mem == o->mem && n->fmt == o->d.format && n->w == o->d.width && n->h == o->d.height)) { pthread_mutex_unlock(&g_pnl_ts_mu); return; }\n    uint64_t old = o->serial; const pnl_tsn on = *n;\n    const pnl_tsn *m = o->mem ? &g_pnl_by_mem[pnl_ts_h((uint64_t)(uintptr_t)o->mem)] : NULL;\n    int found = m && m->serial && m->mem == o->mem && m->fmt == o->d.format && m->w == o->d.width && m->h == o->d.height;\n    uint64_t ns = found ? m->serial : nvn_new_serial();\n    o->serial = ns;\n    if (!found) { pnl_tsn nn = {ns, o->mem, o->d.format, o->d.width, o->d.height}; g_pnl_by_serial[pnl_ts_h(ns)] = nn; if (o->mem) g_pnl_by_mem[pnl_ts_h((uint64_t)(uintptr_t)o->mem)] = nn; }\n    pthread_mutex_unlock(&g_pnl_ts_mu);\n    static _Atomic int nl; if (atomic_fetch_add(&nl, 1) < 16)\n        LOG("[nvn] PNL: texture object %p (format %#x %ux%u, storage %p) carried serial %llu of a texture %#x %ux%u at %p: given serial %llu (%s) (PNL_TEX_SERIAL_FIX)", (void *)o, o->d.format, o->d.width, o->d.height, (void *)o->mem,\n            (unsigned long long)old, on.fmt, on.w, on.h, on.mem, (unsigned long long)ns, found ? "the texture initialized with its storage and shape" : "a new one");\n}\n#endif\nstatic int texpool_reg_id(const NVNtexturePool *tp, int id) {'),
    ('dm/gfx/nvn/hle_nvn.c',
     'o->serial = nvn_new_serial(); mtl_tex_init(o);',
     'o->serial = nvn_new_serial(); mtl_tex_init(o);\n#ifdef PEANUTS_LINUX\n    pnl_ts_note(o);   // PNL (pnl_tex_fix)\n#endif\n   '),
    ('dm/gfx/nvn/hle_nvn.c',
     'int hid = texpool_reg_id(tp, id); if (hid >= 0) mtl_reg_tex(hid, (const tex_t *)t, (const view_t *)v);',
     '\n#ifdef PEANUTS_LINUX\n    pnl_tex_fix(t);   // PNL\n#endif\n    int hid = texpool_reg_id(tp, id); if (hid >= 0) mtl_reg_tex(hid, (const tex_t *)t, (const view_t *)v);'),
    ('dm/gfx/nvn/hle_nvn.c',
     'int hid = texpool_reg_id(tp, id); if (hid >= 0) mtl_reg_image(hid, (const tex_t *)t, (const view_t *)v);',
     '\n#ifdef PEANUTS_LINUX\n    pnl_tex_fix(t);   // PNL\n#endif\n    int hid = texpool_reg_id(tp, id); if (hid >= 0) mtl_reg_image(hid, (const tex_t *)t, (const view_t *)v);'),
    ('dm/gfx/nvn/hle_nvn.c',
     '    if (!t) return NULL;\n    tex_t *s = (tex_t *)((uint8_t *)rec_ + off) + k;',
     '    if (!t) return NULL;\n#ifdef PEANUTS_LINUX\n    pnl_tex_fix(t);   // PNL\n#endif\n    tex_t *s = (tex_t *)((uint8_t *)rec_ + off) + k;'),
]


# Game profiles upstream does not have yet (games/ in this repo, games/README.md): copied into dm/games and listed in peanuts/games.json, which the launcher's catalog
# (builder/pnl_tool.py catalog) reads. One upstream has is upstream's
EXTRA_GAMES = {   # title id: (name, [(version, number, display)])
    '0100EBF00E702000': ('STAR OCEAN First Departure R', [('v0', 0, '1.0.0')]),
    '01006A300BA2C000': ('Umineko no Naku Koro ni Saku ~Nekobako to Musou no Koukyoukyoku~', [('v196608', 196608, '3.0')]),
}
# Games only the build kits have (github.com/igawa6/peanuts-kits, GPL-3.0: 0.2.3 gets its games from there); ci/build.sh puts those kits in $PNL_KITS
KIT_GAMES = {
    '010009E0263CA000': ('Moomin: Midsummer Madness', [('v262144', 262144, '1.0.4')]),
    '01000B202041A000': ('Dreadout', [('v131072', 131072, '1.0.3')]),
    '01001B90277BE000': ('Woodo', [('v131072', 131072, '1.1')]),
    '010030B01DC52000': ('Constance', [('v131072', 131072, '1.1.2.18259')]),
    '01008D9022462000': ('The Rogue Prince of Persia', [('v262144', 262144, '1.1.0')]),
}
# The default-gate epoch upstream's kits give a game its base profile here does not (peanuts-kits: 45 -> 53 fps at the start of Batman: Arkham Asylum)
KIT_BASELINE = {'0100E870163CA000': 3, '01003F00163CE000': 3}
def kit_baselines(root):
    for tid, n in KIT_BASELINE.items():
        p = root / 'dm/games' / tid / 'game.tsv'; s = p.read_text(encoding='utf-8')
        if '\nbaseline\t' in s: continue
        p.write_text(s.rstrip('\n') + f'\n\n# ---- Compatibility ----\n# PNL: as in the game\'s build kit (github.com/igawa6/peanuts-kits)\nbaseline\t{n}\n', encoding='utf-8'); print(f'baseline {n}: {tid}')

def extra_games(root):
    import json, os, shutil
    kits = os.environ.get('PNL_KITS')
    if not kits: print('no PNL_KITS: the games only the build kits have are left out')
    src = Path(__file__).resolve().parent.parent / 'games'
    gj = root / 'peanuts/games.json'
    d = json.loads(gj.read_text(encoding='utf-8'))
    have = {g['title_id'].upper() for g in d.get('games', [])}
    for tid, (name, builds) in {**EXTRA_GAMES, **(KIT_GAMES if kits else {})}.items():
        dst = root / 'dm/games' / tid
        if dst.exists() or tid in have:
            print(f'extra game {tid}: upstream has it, so its profile is kept')
            continue
        if tid in KIT_GAMES:   # a kit: README.md, profile/ and shaders/base/ of one folder here
            kit = Path(kits) / tid; dst.mkdir()
            for f in [kit / 'README.md', kit / 'profile/game.tsv', kit / 'profile/smoke.tsv', *sorted((kit / 'shaders/base').glob('*.tsv'))]:
                if f.is_file(): shutil.copyfile(f, dst / f.name)
        else: shutil.copytree(src / tid, dst)
        d['games'].append({'title_id': tid, 'name': name, 'profile_name': name,
                           'builds': [{'version': v, 'number': n, 'display': disp} for v, n, disp in builds],
                           'package': builds[-1][0], 'companion': False, 'profile': f'dm/games/{tid}/game.tsv', 'note': f'dm/games/{tid}/README.md'})
        print(f'extra game {tid}: {name}')
    gj.write_text(json.dumps(d, ensure_ascii=False, indent=1) + '\n', encoding='utf-8')

# Patches as diffs (patches/ in this repo), applied with git apply unless applied already (the marker is in the file)
# 3decker-NX (github.com/3decker/3decker-NX 19c973f, GPL-3.0; its sources are named in the files), applied before EDITS, whose texts are the ones after them
FIRST_DIFFS = [
    # shader finders: Unravel Two (kit.py), Diablo II: Resurrected (casc.py), Rayman Legends (ssr_ipk.py), Luigi's Mansion 2 HD, Mario Golf's 2021 layout, EA's keys;
    # Unreal shader archives go through the disk instead of memory (Mortal Kombat 1 ran out of memory)
    ('3decker_shader_tools.diff', 'dm/gfx/tools/shader_split.py', 'KIT = b'),
    # the code rewriter: hops for games with over 128 MB of code, jump tables (Ultra Street Fighter II), stubs and a frame step by function match
    ('3decker_rewriter.diff', 'dm/tools/patch_nso.py', 'reach_via'),
    # a 3D texture's learned view formats hold for every size: Luigi's Mansion 3's light volumes come in a new size per room, each a frame of wrong lighting
    ('3decker_view_learn_3d.diff', 'dm/gfx/vk_android/vka_tex.c', 'vl_any_size'),
]
DIFFS = [   # (diff, the file it changes, a text only the patched file has)
    # Sparus42/peanuts-native b240d88: learn each accelerometer's own 1 G (the AYN Thor's reads about 1.14 G at rest through InputPlumber, so the gyro's rest offset
    # was never taken off and the tilt correction never acted: the aim drifted)
    ('pad_motion_scale.diff', 'dm/host/android/pad_motion.h', 'PAD_MOTION_SCALE_W'),
    # 32-bit games (New Super Mario Bros. U Deluxe, Pikmin 3 Deluxe, Luigi's Mansion 2 HD): 3decker-NX abda7060 (by Kyss007) with its later fixes to dm/host/a32 and
    # dm/tools/a32. Last, as it was made against the tree with every change above in it
    ('3decker_a32.diff', 'dm/host/main.c', 'a32_pack_is'),
    # Fixes of Peanuts Native 0.2.3 while it is still being made (igawa6/peanuts-native, dev at 810fbed, MIT; ci/upstream.txt says why the port does not follow it yet):
    # small GPU counter writes are made instead of left out while their program is still compiling (particle counts gone stale), textures keep their registration when a
    # game makes a memory pool again over the same storage, the list of followed textures no longer grows, a refused submission or present keeps its order, saves survive
    # "delete save:/", films decode on a stack large enough. And Banana Native's 2e79029d: a clean-up of memory leaves the placeholder textures alone
    ('peanuts_dev_fixes.diff', 'dm/gfx/nvn/hle_nvn.c', 'nvn_pool_registration_live'),
    # 3decker-NX 396b34f1's shader finders: Sonic Origins, Mortal Kombat 11, Toy Story 3, Sakuna, Neon White, older Unity games, Cardfight!! Vanguard; very large games no longer
    # hold every shader in memory at once (Metroid Prime 4: Beyond). And Super Mario Odyssey: a save could stay on "Saving..." for good
    ('3decker_shader_tools_2.diff', 'dm/gfx/tools/shader_split.py', 'lcd1_inflate'),
    # Super Mario Maker 2: memory lent to a command list goes back when the list is written over, not when the game hands out memory near it (PNL_CMD_RECLAIM=write)
    ('cmd_reclaim_write.diff', 'dm/gfx/nvn/hle_nvn.c', 'PNL_CMD_RECLAIM'),
    # S2Arm (github.com/jhaizhou-ops/S2Arm): the shader translator's PRMT, IADD.PO, a branch kept where its target tells the two ways apart, a 2D texture's depth, addresses
    # with a negative offset; and Diablo III's job ring barriers (a worker ran a job of 1024 places ago after about an hour and a half)
    ('s2arm_shader_fixes.diff', 'dm/third_party/ryujinx/src/Ryujinx.Graphics.Shader/Translation/Optimizations/BranchElimination.cs', 'HasPhiConflict'),
    # Peanuts Native 0.2.3 (v0.2.3-1, 4d7476d6, MIT), what the diff above did not have yet. Smooth motion: frame generation with a choice of generator, ZeroFG among them (the port
    # adds its pacing without display timing; ZeroFG itself is put in place by ci/build.sh). A BindProgram record is 16 bytes again (Dragon Quest XI S ran out of command memory),
    # empty GPU waits no longer drop later events, limits on what a companion package can make the program allocate, a failed load plan is undone, more system calls answered.
    # Last, as it was made against the tree with every change above in it
    ('peanuts_023.diff', 'dm/gfx/vk_android/vka_framegen.c', 'vka_fg_backend_switch'),
    # Fixes of igawa6/peanuts-native up to dev 3086b518 (27 December 2026, MIT) that neither diff above had. Little Nightmares II (a poll of a sync never fenced), a
    # game that polls without end (LucaSystem), Marvel Ultimate Alliance 3 (10 fps), Tears of the Kingdom's slow-down after minutes, Next Level Games' shader files, updates whose
    # tables have a second level, Unreal games' shader archives read without a copy of every shader, NARUTO X BORUTO at other scales, threads closed before they start, writes
    # past a texture's level, a game's writes to the SD card never change a mod's files, saves and shader caches kept when the storage fails half way.
    # Left out: the RGB5A1 stand-in for Qualcomm's driver, the shader builder's new stamp (every built game would translate its shaders again), pool memory given back by
    # mremap (the Thor lost its world with it) and the removed Ocarina of Time skip. Last, as it was made against the tree with every change above in it
    ('peanuts_dev_1228.diff', 'dm/gfx/vk_android/vka_spvpatch.c', 'vka_spv_trim_cull'),
    # Spyro Reignited Trilogy's title screen (upstream's PR #1311): what its build kit asks for as movies.eos-last-time (builder/pnl_kits.py FEATURES)
    ('movie_eos_last_time.diff', 'dm/host/hle_movie.c', 'md_out_pts'),
]
def lz5_worker(root):
    # DRAGON QUEST XI S's paks are LZ5-compressed: upstream decodes them with the game's own code, which the PC builder cannot run, and the open-source worker reads Oodle only
    # (build log 2026-12-23: 263,935 streams refused, "read no shader"). The worker takes LZ5 2.0 too now (ci/lz5); its output counts only when every shader key is the profile's
    # (pack_android.py ooz_split_checked), as for Oodle
    import shutil
    z = root / 'dm/third_party/ooz'
    if (z / 'lz5').exists():
        shutil.rmtree(z / 'lz5')
    shutil.copytree(Path(__file__).resolve().parent.parent / 'ci/lz5', z / 'lz5')
    for name, old, new in (
        ('unoodle.cpp', 'int Kraken_Decompress(const byte *src, size_t src_len, byte *dst, size_t dst_len);   // kraken.cpp\n',
         'int Kraken_Decompress(const byte *src, size_t src_len, byte *dst, size_t dst_len);   // kraken.cpp\n'
         'extern "C" int Lizard_decompress_safe(const char *src, char *dst, int src_len, int dst_cap);   // PNL (scripts/patch_upstream.py): lz5/, LZ5 2.0\n'),
        ('unoodle.cpp', '    if (rn && cn && Kraken_Decompress(src, cn, dst, rn) == (int64_t)rn) got = rn;\n',
         '    // PNL: no decoder of Oodle\'s ("other"), and a level of LZ5 2.0 (10 to 49) in front: LZ5\n'
         '    if (rn && cn && *type_name(t) == \'o\' && src[0] >= 10 && src[0] <= 49) { if (Lizard_decompress_safe((const char *)src, (char *)dst, (int)cn, (int)rn) == (int64_t)rn) got = rn; }\n'
         '    else if (rn && cn && Kraken_Decompress(src, cn, dst, rn) == (int64_t)rn) got = rn;\n'),
        ('build.sh', 'cp "$Z/kraken.cpp" "$Z/stdafx.h" "$Z/unoodle.cpp" "$S/"\n', 'cp "$Z/kraken.cpp" "$Z/stdafx.h" "$Z/unoodle.cpp" "$S/"\ncp -r "$Z/lz5" "$S/"   # PNL\n'),
        ('build.sh', '-o "$OUT.tmp" unoodle.cpp kraken.cpp )\n', '-I lz5 -o "$OUT.tmp" unoodle.cpp kraken.cpp -x c lz5/lizard_decompress.c lz5/entropy/huf_decompress.c lz5/entropy/fse_decompress.c lz5/entropy/entropy_common.c )\n'),
    ):
        p = z / name
        s = p.read_text(encoding='utf-8')
        if new in s:
            continue
        if s.count(old) != 1:
            sys.exit(f'[RED] {p}: the text to patch is there {s.count(old)} times, not once (upstream changed):\n{old}')
        p.write_text(s.replace(old, new), encoding='utf-8')
    # the worker from the start, not after a first pass that reads both paks (13.8 GB) for nothing
    b = root / 'dm/games/01006C300E9F0000/pc_build.tsv'
    if not b.exists():
        b.write_text("# PC builder facts for this game (written by peanuts-native-linux scripts/patch_upstream.py lz5_worker)\n"
                     "decode\toodle\tDRAGON QUEST XI S (legacy Unreal paks, LZ5 2.0: the worker decodes it too)\n", encoding='utf-8')
    print('patched the Oodle worker: LZ5 2.0')

def no_twice(root):
    """The host stops every game at its start when two takeovers have one name ("duplicate entry in the forced takeover list"): two of the port's diffs may bring the same one"""
    seen = {}
    for f in sorted((root / 'dm').rglob('*.c')):
        if 'third_party' in f.parts or 'tests' in f.parts: continue
        for m in re.finditer(r'^[ \t]*(PN_|HLE_)FORCE(?:_BIG)?\(\s*"([^"]+)"', f.read_text(encoding='utf-8', errors='replace'), re.M):
            seen.setdefault((m[1], m[2]), []).append(str(f.relative_to(root)))
    twice = [f'{k[1]}: {", ".join(v)}' for k, v in seen.items() if len(v) > 1]
    if twice: sys.exit('[RED] a takeover is there twice, so no game would start:\n' + '\n'.join(twice))
    print(f'takeovers: {len(seen)} names, none twice')

# peanuts-run without a game (runtime/src/pnl_run.c, ci/build.sh): the takeover list as a game's start reads it, which ends the program when a name is there twice
EDITS += [('dm/host/loader.c', 'static void *force_lookup(const char *name) {\n', '#ifdef PEANUTS_LINUX\nunsigned pnl_tables_check(void) { force_init(); return g_nforce; }\n#endif\nstatic void *force_lookup(const char *name) {\n')]

def apply_diffs(root, diffs):
    import subprocess
    pd = Path(__file__).resolve().parent.parent / 'patches'
    for diff, rel, marker in diffs:
        if marker in (root / rel).read_text(encoding='utf-8'):
            continue
        r = subprocess.run(['git', 'apply', '-p1', str(pd / diff)], cwd=root, capture_output=True, text=True)
        if r.returncode:
            sys.exit(f'[RED] {diff} does not apply (upstream changed):\n{r.stderr}')
        print(f'applied {diff}')

def runtime_shaders(root):
    """The rows of the shaders only the running game makes (/glslc_capture/) go out of the profiles that have other shaders too: the split's tables are then the profile's
    byte for byte, so only the files that hold shaders are read"""
    for m in sorted((root / 'dm/games').glob('*/shader_map.tsv')):
        rows = [l.split('\t') for l in m.read_text(encoding='utf-8').splitlines() if not l.startswith('#')]
        rows = [c for c in rows if len(c) > 4 and c[0].endswith('.bin')]
        keys = {c[3] for c in rows if c[4].startswith('/glslc_capture/')}
        if not keys or len(keys) == len({c[3] for c in rows}):
            continue
        for n in ('shader_map.tsv', 'shader_facts.tsv', 'shader_pairs.tsv', 'pso_pairs.tsv', 'pso_manifest.tsv'):
            f = m.parent / n
            if not f.is_file():
                continue
            old = f.read_text(encoding='utf-8')
            new = ''.join(l for l in old.splitlines(True) if l.startswith('#') or not keys & set(re.split(r'[\s,;:=]+', l)))
            if new != old:
                f.write_text(new, encoding='utf-8')
        print(f'{m.parent.name}: {len(keys)} shaders of its own compiler left to the first run')

# DRAGON QUEST XI S stopped at its first pipelines ("PSO CommandMemory OOM Event"): Unreal gives each pipeline state's recording a buffer sized for the hardware's commands, with a
# callback that asserts when it is full. The host's records are larger (a BindProgram record holds a copy of the program), so the host asked that callback where the Switch never does.
# A callback like that is not asked: the host lends the rest of the recording a room (cmdarena_room), whose unused tail goes back when the recording ends, and the game's count
# of its command memory stays what it was when its own ran out
EDITS += [
    ('dm/gfx/nvn/hle_nvn.c',
     '// Get space for one record and keep `keep` bytes after it (OP_RESERVE, 0 for the END); if not enough, call back into the game per the NVN convention to add command memory\nstatic uint8_t *cmd_alloc_keep(cmd_t *o, uint32_t size, uint32_t keep) {\n    size = (size + 7) & ~7u;\n',
     """#ifdef PEANUTS_LINUX
// PNL (scripts/patch_upstream.py): whether a command memory callback only asserts: its first instructions name Unreal's message for a full pipeline state buffer, or it is
// DRAGON QUEST XI S 1.0.4's
static int pnl_str_is(uint64_t a) {   // "PSO CommandMemory" at a, as bytes or as 16-bit characters
    static const char w[] = "PSO CommandMemory"; enum { N = sizeof w - 1 }; uint8_t b[2 * N]; int n8 = 0, n16 = 0;
    if (plat_mem_read(a, b, sizeof b)) return 0;
    for (int i = 0; i < N; i++) { n8 += b[i] == (uint8_t)w[i]; n16 += b[2 * i] == (uint8_t)w[i] && !b[2 * i + 1]; }
    return n8 == N || n16 == N;
}
static uint64_t pnl_cb_body(uint64_t cb) {   // past the jumps of a callback that only jumps on
    for (int i = 0; i < 4; i++) {
        uint32_t x; if (plat_mem_read(cb, &x, 4) || (x & 0xFC000000u) != 0x14000000u) break;
        cb += (uint64_t)((int64_t)((int32_t)(x << 6) >> 6) * 4);
    }
    return cb;
}
static int pnl_cb_scan(uint64_t cb) {
    static uint32_t in[512]; uint64_t page[32] = {0}; int n = 512;   // (one caller at a time: pnl_cb_asserts' lock)
    while (n && plat_mem_read(cb, in, (size_t)n * 4)) n /= 2;
    for (int i = 0; i < n; i++) {
        uint32_t x = in[i], rd = x & 31, rn = x >> 5 & 31;
        if (x == 0xD65F03C0u) break;   // RET
        if ((x & 0x1F000000u) == 0x10000000u) {   // ADR, ADRP
            int64_t im = ((int64_t)(int32_t)(x << 8) >> 13) * 4 + (x >> 29 & 3); uint64_t pc = cb + 4u * (unsigned)i;
            page[rd] = x >> 31 ? (pc & ~0xfffull) + (uint64_t)(im * 4096) : pc + (uint64_t)im;
            if (!(x >> 31) && pnl_str_is(page[rd])) return 1;
        } else if ((x & 0xFF800000u) == 0x91000000u && page[rn]) {   // ADD Xd, Xn, #imm
            uint64_t a = page[rn] + ((uint64_t)(x >> 10 & 0xfff) << (x >> 22 & 1 ? 12 : 0));
            if (pnl_str_is(a)) return 1;
        }
    }
    return 0;
}
static int pnl_cb_asserts(const cmd_t *o) {
    enum { NCB = 64 }; static _Atomic uint64_t seen[NCB]; static uint8_t ans[NCB]; static _Atomic int n; static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
    uint64_t cb = (uint64_t)(uintptr_t)o->cb; if (!cb) return 0;
    for (int i = 0, k = atomic_load_explicit(&n, memory_order_acquire); i < k; i++) if (atomic_load_explicit(&seen[i], memory_order_relaxed) == cb) return ans[i];
    pthread_mutex_lock(&mu);
    int k = atomic_load(&n), r = -1;
    for (int i = 0; i < k; i++) if (seen[i] == cb) r = ans[i];
    if (r < 0) {
        uint64_t body = pnl_cb_body(cb); module_t *m = module_of((void *)(uintptr_t)body);
        uint64_t off = m ? body - (uint64_t)(uintptr_t)m->base : 0; size_t sz = (size_t)__atomic_load_n(&o->mem_size, __ATOMIC_RELAXED);
        r = m && pnl_cb_scan(body) ? 1 : 0;
        // DRAGON QUEST XI S 1.0.4: its callback calls the assertion at main+0x16dc61c; and a buffer it gave under 16 KB is a pipeline state's (its drawing gets far larger ones)
        if (!r && m && !strcmp(m->build_id, "1719aabfa5eae42b132b65770b871288") && ((off < 0x16dc620 && off >= 0x16dc620 - 0x800) || (sz && sz < 0x4000))) r = 2;
        if (r || k < 8) LOG("[nvn] PNL: command memory callback %s+%#llx (at %+lld), %#zx bytes given: %s", m ? m->name : "?", (unsigned long long)off, (long long)(body - cb), sz,
                            r ? "only asserts (Unreal's pipeline states): not asked, the host lends a room to a recording that needs more" : "asked for more memory, as on the Switch");
        if (k < NCB) { atomic_store_explicit(&seen[k], cb, memory_order_relaxed); ans[k] = (uint8_t)(r != 0); atomic_store_explicit(&n, k + 1, memory_order_release); }
    }
    pthread_mutex_unlock(&mu);
    return r != 0;
}
#endif
// Get space for one record and keep `keep` bytes after it (OP_RESERVE, 0 for the END); if not enough, call back into the game per the NVN convention to add command memory
static uint8_t *cmd_alloc_keep(cmd_t *o, uint32_t size, uint32_t keep) {
    size = (size + 7) & ~7u;
#ifdef PEANUTS_LINUX
    if (o->cb && (!o->cur || o->cur + size + keep > o->end) && size + keep <= HOSTSEG_SMALL && pnl_cb_asserts(o)) {   // PNL
        uint8_t *room = cmdarena_room();
        if (room) { cmd_new_segment(o, room, HOSTSEG_SMALL); if (t_pnl_room != o) { t_pnl_room = o; t_pnl_used = o->used; } }
    }
#endif
"""),
    ('dm/gfx/nvn/hle_nvn.c',
     '    o->recording = 0;\n    cmdarena_end(o);',
     '    o->recording = 0;\n#ifdef PEANUTS_LINUX\n    if (t_pnl_room == o) { o->used = t_pnl_used; t_pnl_room = NULL; }   // PNL: the room is not the game\'s memory\n#endif\n    cmdarena_end(o);'),
    ('dm/gfx/nvn/hle_nvn.c',
     '#define HOSTSEG_SZ (256u << 10)\n',
     '#define HOSTSEG_SZ (256u << 10)\n#ifdef PEANUTS_LINUX\nstatic __thread const cmd_t *t_pnl_room; static __thread uint64_t t_pnl_used;   // PNL: the recording with a lent room on this thread, and the bytes of its own memory it had used\n#endif\n'),
    # (between two of its own grants the count starts again: the note of the earlier room goes with it)
    ('dm/gfx/nvn/hle_nvn.c',
     '    CB(c)->used = 0;   // GetCommandMemoryUsed counts from the start',
     '#ifdef PEANUTS_LINUX\n    if (t_pnl_room == CB(c)) t_pnl_room = NULL;   // PNL\n#endif\n    CB(c)->used = 0;   // GetCommandMemoryUsed counts from the start'),
]

# Game settings > 60 fps patch: a file of FPSLocker's collection (builder/pnl_fps.py). Its code words go through upstream's DM_FPSLOCKER_PLAN; its memory writes, with the
# conditions they may have, are PNL_FPS_OPS, a file with a line for each, looked at on every present as FPSLocker does
EDITS += [
    ('dm/host/hle_fpslock.c',
     'static int limit_raw(void) {\n    int l = atomic_load(&g_fps_limit);',
     r"""#ifdef PEANUTS_LINUX
// PNL (scripts/patch_upstream.py): PNL_FPS_OPS, builder/pnl_fps.py's lines: "[i <place> <type> <comparison> <bytes>] (w <place> <bytes> | r <fps>)", a place "M <n> <offsets>" (main, then
// through pointers) or "V 1 <offset>" (the plan's data page)
typedef struct { uint8_t var, n; uint64_t off[8]; } pnl_fp;
typedef struct { uint8_t cond, cmp, w, len; char ty; pnl_fp at, to; uint8_t cv[8], v[64]; int fps; } pnl_fop;
static pnl_fop *g_pnl_fop; static int g_pnl_nfop; static _Atomic int g_pnl_fcap;
static int pnl_fhex(const char *s, uint8_t *o, int cap) {
    int n = 0; for (; s[0] && s[1]; s += 2) { unsigned v; char b[3] = {s[0], s[1], 0}; if (n >= cap || sscanf(b, "%2x", &v) != 1) return -1; o[n++] = (uint8_t)v; }
    return *s ? -1 : n;
}
static int pnl_fplace(char **sv, pnl_fp *p) {
    char *k = strtok_r(NULL, " ", sv), *c = strtok_r(NULL, " ", sv); if (!k || !c) return 0;
    p->var = *k == 'V'; p->n = (uint8_t)atoi(c); if ((*k != 'V' && *k != 'M') || p->n < 1 || p->n > 8) return 0;
    for (int i = 0; i < p->n; i++) { char *o = strtok_r(NULL, " ", sv); if (!o) return 0; p->off[i] = strtoull(o, NULL, 16); }
    return 1;
}
static int pnl_fline(char *l, pnl_fop *o) {
    static const char *const CMP[] = {"<", "<=", ">", ">=", "==", "!="}; static const char TY[] = "bBhHiIqQfd"; static const uint8_t SZ[] = {1, 1, 2, 2, 4, 4, 8, 8, 4, 8};
    char *sv, *t = strtok_r(l, " \n", &sv); memset(o, 0, sizeof *o); if (!t) return 0;
    if (!strcmp(t, "i")) {
        char *ty, *c, *v; o->cond = 1; if (!pnl_fplace(&sv, &o->at)) return 0;
        ty = strtok_r(NULL, " ", &sv); c = strtok_r(NULL, " ", &sv); v = strtok_r(NULL, " ", &sv); if (!ty || !c || !v || !*ty || !strchr(TY, *ty)) return 0;
        o->ty = *ty; while (o->cmp < 6 && strcmp(CMP[o->cmp], c)) o->cmp++;
        if (o->cmp == 6 || pnl_fhex(v, o->cv, 8) != SZ[strchr(TY, *ty) - TY]) return 0;
        if (!(t = strtok_r(NULL, " ", &sv))) return 0;
    }
    if (!strcmp(t, "r")) { char *v = strtok_r(NULL, " \n", &sv); o->fps = v ? atoi(v) : 0; return o->fps > 0; }
    if (strcmp(t, "w") || !pnl_fplace(&sv, &o->to)) return 0;
    char *v = strtok_r(NULL, " \n", &sv); int n = v ? pnl_fhex(v, o->v, sizeof o->v) : 0; o->w = 1; o->len = (uint8_t)n; return n > 0;
}
static uint64_t pnl_faddr(const module_t *m, const pnl_fp *p) {
    if (p->var) return m->fpslocker_data_off && p->off[0] < 0x4000 ? (uint64_t)(uintptr_t)m->base + m->fpslocker_data_off + p->off[0] : 0;
    uint64_t a = (uint64_t)(uintptr_t)m->base + p->off[0];
    for (int i = 1; i < p->n; i++) { uint64_t q; if (!rd(a, &q, 8) || q < 0x1000) return 0; a = q + p->off[i]; }
    return a;
}
#define PNL_FCMP(T) { T x, y; memcpy(&x, b, sizeof x); memcpy(&y, o->cv, sizeof y); r = o->cmp == 0 ? x < y : o->cmp == 1 ? x <= y : o->cmp == 2 ? x > y : o->cmp == 3 ? x >= y : o->cmp == 4 ? x == y : x != y; }
static int pnl_fholds(const module_t *m, const pnl_fop *o) {
    if (!o->cond) return 1;
    uint8_t b[8]; int r = 0; uint64_t a = pnl_faddr(m, &o->at); size_t n = strchr("bB", o->ty) ? 1 : strchr("hH", o->ty) ? 2 : strchr("iIf", o->ty) ? 4 : 8;
    if (!a || !rd(a, b, n)) return 0;
    switch (o->ty) {
        case 'b': PNL_FCMP(int8_t) break; case 'B': PNL_FCMP(uint8_t) break; case 'h': PNL_FCMP(int16_t) break; case 'H': PNL_FCMP(uint16_t) break; case 'i': PNL_FCMP(int32_t) break;
        case 'I': PNL_FCMP(uint32_t) break; case 'q': PNL_FCMP(int64_t) break; case 'Q': PNL_FCMP(uint64_t) break; case 'f': PNL_FCMP(float) break; default: PNL_FCMP(double)
    }
    return r;
}
static void pnl_fps_tick(void) {
    static int state; static const module_t *m; static int wrote;
    if (state < 0) return;
    if (!state) {
        state = -1; const char *e = getenv("PNL_FPS_OPS"), *nm = getenv("PNL_FPS_NAME"); if (!e || !*e) return;
        for (int i = 0; i < g_nmod; i++) if (!strcmp(g_mod[i].name, "main")) m = &g_mod[i];
        FILE *f = m ? fopen(e, "re") : NULL; if (!f) return;
        g_pnl_fop = calloc(256, sizeof *g_pnl_fop); char l[1100];
        while (g_pnl_fop && g_pnl_nfop < 256 && fgets(l, sizeof l, f)) { if (*l == '\n') continue; if (pnl_fline(l, &g_pnl_fop[g_pnl_nfop])) g_pnl_nfop++; else LOG("[RED] PNL: 60 fps patch: a line it does not know: left out"); }
        fclose(f); state = g_pnl_nfop ? 1 : -1;
        LOG("PNL: 60 fps patch %s (FPSLocker Warehouse) on: %d values looked at on each frame", nm ? nm : "?", g_pnl_nfop);
        if (state < 0) return;
    }
    int cap = 0; uint64_t lo = (uint64_t)(uintptr_t)m->base;
    for (int i = 0; i < g_pnl_nfop; i++) {
        const pnl_fop *o = &g_pnl_fop[i]; if (!pnl_fholds(m, o)) continue;
        if (!o->w) { cap = o->fps; continue; }
        uint8_t b[64]; uint64_t a = pnl_faddr(m, &o->to);
        if (!a || !rd(a, b, o->len) || !memcmp(b, o->v, o->len) || (a + o->len > lo && a < lo + m->text_end)) continue;   // (the code is not written to here)
        dm_guest_write_prepare((void *)(uintptr_t)a, o->len);
        if (o->len == 4 && !(a & 3)) { uint32_t v; memcpy(&v, o->v, 4); __atomic_store_n((uint32_t *)(uintptr_t)a, v, __ATOMIC_RELAXED); }
        else if (o->len == 8 && !(a & 7)) { uint64_t v; memcpy(&v, o->v, 8); __atomic_store_n((uint64_t *)(uintptr_t)a, v, __ATOMIC_RELAXED); }
        else memcpy((void *)(uintptr_t)a, o->v, o->len);
        if (!wrote++) LOG("PNL: 60 fps patch: first value written");
    }
    atomic_store_explicit(&g_pnl_fcap, cap >= 60 ? 0 : cap, memory_order_relaxed);
}
static int pnl_limit_raw(void);
static int limit_raw(void) { int l = pnl_limit_raw(), c = atomic_load_explicit(&g_pnl_fcap, memory_order_relaxed); return c && (!l || c < l) ? c : l; }
static int pnl_limit_raw(void) {
#else
static int limit_raw(void) {
#endif
    int l = atomic_load(&g_fps_limit);"""),
    ('dm/host/hle_fpslock.c',
     '    if (fpslocker_tick()) return;   // PEANUTS: one engine-FPS method at a time\n',
     '#ifdef PEANUTS_LINUX\n    pnl_fps_tick();   // PNL\n#endif\n    if (fpslocker_tick()) return;   // PEANUTS: one engine-FPS method at a time\n'),
    # A patch that does not fit leaves the game as it is, instead of stopping its start
    ('dm/host/loader.c',
     '    if (n<0) die("FPSLocker plan for %s failed expected-byte/bounds/branch check (%d); no code writes applied",m->build_id,n);\n',
     '    if (n<0 && getenv("PNL_FPS_OPS")) { LOG("[RED] PNL: the 60 fps patch does not fit this build of the game (%d): left out",n); unsetenv("PNL_FPS_OPS"); setenv("DM_FPSLOCKER_INTERVAL","0",1); free(p); m->fpslocker_plan=NULL; m->fpslocker_active=0; return; }   // PNL\n'
     '    if (n<0) die("FPSLocker plan for %s failed expected-byte/bounds/branch check (%d); no code writes applied",m->build_id,n);\n'),
]

# A game stuck in a loop that yields at full speed (Dragon Quest XI S after the name entry: its RHI thread, 1.9 million yields a second until it was closed) leaves its place in
# the log: the state dump at the end sees such a thread inside the host, without the game's frames
EDITS += [
    ('dm/host/hle_thread.c',
     'static void thr_yield(thr_t *me, const uint64_t *regs) {\n    if (!me) { sched_yield(); return; }\n',
     r"""#ifdef PEANUTS_LINUX
// PNL (scripts/patch_upstream.py): a thread whose calls were nearly all yields for 3 s, 30,000 or more a second: its registers, frames and the game's code at them, once, and its
// registers again a second later (what moves in the loop). Two threads at most
static void pnl_spin_mem(const char *what, uint64_t a, int n) {
    uint32_t w[64]; if (n > 64) n = 64;
    if (a < 0x100000 || (a & 3) || plat_mem_read(a, w, (size_t)n * 4)) return;
    char l[64 * 9 + 1]; int q = 0; for (int i = 0; i < n; i++) q += snprintf(l + q, sizeof l - (size_t)q, "%08x ", w[i]);
    module_t *m = module_of((void *)(uintptr_t)a);
    if (m) LOG("PNL spin: %s %s+%#llx: %s", what, m->name, (unsigned long long)(a - (uint64_t)(uintptr_t)m->base), l); else LOG("PNL spin: %s %#llx: %s", what, (unsigned long long)a, l);
}
static void pnl_spin_regs(thr_t *me, const uint64_t *r, const char *when) {
    char l[900], nb[32]; int q = 0;
    for (int i = 0; i < 31; i++) q += snprintf(l + q, sizeof l - (size_t)q, " x%d=%llx", i, (unsigned long long)r[i]);
    LOG("PNL spin: thread %#x '%s' %s:%s", me->handle, thr_name(me, nb, sizeof nb), when, l);
    for (int i = 19; i <= 28; i++) { char k[8]; snprintf(k, sizeof k, "[x%d]", i); pnl_spin_mem(k, r[i] & ~3ull, 24); }
}
static void pnl_spin_watch(thr_t *me, const uint64_t *r) {
    static __thread uint64_t t0, svc0, ny; static __thread int st; static _Atomic int told;
    if (st == 2 || (++ny & 4095)) return;
    uint64_t now = now_ns();
    if (!t0 || ny * 10 < (me->nsvc - svc0) * 9 || (!st && now - t0 > 4000000000ull)) { t0 = now; svc0 = me->nsvc; ny = 0; return; }   // other calls between, or too slow for a spin
    if (st) { if (now - t0 >= 1000000000ull) { pnl_spin_regs(me, r, "a second later"); st = 2; } return; }
    if (now - t0 < 3000000000ull || ny < 90000) return;
    if (atomic_fetch_add(&told, 1) >= 2) { st = 2; return; }
    LOG("[RED] PNL spin: a thread did nothing but yield for %.1f s (%llu times): the game waits for something in a loop", (now - t0) / 1e9, (unsigned long long)ny);
    pnl_spin_regs(me, r, "now");
    uint64_t lr = r[30], fp = r[29]; int code = 0;
    for (int k = 0; k < 24; k++) {
        module_t *m = module_of((void *)(uintptr_t)lr); uint64_t f[2]; char nm[24]; snprintf(nm, sizeof nm, "frame %d", k);
        if (m) {
            LOG("PNL spin: %s returns to %s+%#llx", nm, m->name, (unsigned long long)(lr - (uint64_t)(uintptr_t)m->base));
            if (!strcmp(m->name, "main") && code < 4) { code++; for (int o = -0x400; o < 0x300; o += 0x100) pnl_spin_mem("code", lr + (uint64_t)(int64_t)o, 64); }
        }
        if (fp & 7 || fp < 0x100000 || plat_mem_read(fp, f, 16)) break;
        if (k < 5) pnl_spin_mem("stack", fp, 64);
        if (f[0] <= fp) break;
        fp = f[0]; lr = f[1];
    }
    st = 1; t0 = now_ns(); svc0 = me->nsvc; ny = 0;
}
#endif
static void thr_yield(thr_t *me, const uint64_t *regs) {
    if (!me) { sched_yield(); return; }
#ifdef PEANUTS_LINUX
    pnl_spin_watch(me, regs);   // PNL
#endif
"""),
]

# The replay on its own thread with the game's command memory guarded (PNL_GRANT_GUARD=1; Xenoverse 2 at 60 fps, launcher/src/core.cpp). Its models burst when the game recorded
# over a list the replay thread had not read yet; replaying on the game's thread and waiting for the GPU at each acquire cure that, at 12 ms a frame. Here only a grant of
# command memory that work still queued may read waits for the replay: one whose bytes were not last granted two to four frames ago, the turn of a game with a set for each frame
EDITS += [
    ('dm/gfx/vk_android/vka_worker.c',
     'uint64_t mtl_present(const tex_t *t, double period_s, const int crop[4]) {\n',
     r"""#ifdef PEANUTS_LINUX
// PNL (scripts/patch_upstream.py): everything queued so far was replayed; waits for it at most 250 ms. The time waited in ns (0: nothing was queued), UINT64_MAX: it ran out
uint64_t pnl_worker_catch_up(void) {
    if (g_up <= 0 || t_worker) return 0;
    uint64_t t0 = wns(); int ok = 1;
    pthread_mutex_lock(&g_mu);
    uint64_t want = g_qin;
    if (g_qout >= want) { pthread_mutex_unlock(&g_mu); return 0; }
    while (g_qout < want && ok) {
        struct timespec dl; clock_gettime(CLOCK_REALTIME, &dl); dl.tv_nsec += 20000000; if (dl.tv_nsec >= 1000000000) { dl.tv_sec++; dl.tv_nsec -= 1000000000; }
        pthread_cond_timedwait(&g_cv, &g_mu, &dl);
        if (g_qout < want && wns() - t0 > 250000000ull) ok = 0;
    }
    pthread_mutex_unlock(&g_mu);
    return ok ? wns() - t0 + 1 : UINT64_MAX;
}
#endif
uint64_t mtl_present(const tex_t *t, double period_s, const int crop[4]) {
"""),
    ('dm/gfx/nvn/hle_nvn.c',
     'NVN(nvnCommandBufferAddCommandMemory, void, NVNcommandBuffer *c, const NVNmemoryPool *p, ptrdiff_t off, size_t n) {\n    const pool_t *pl = (const pool_t *)p;\n',
     r"""#ifdef PEANUTS_LINUX
// PNL (scripts/patch_upstream.py): PNL_GRANT_GUARD=1. The frame each 256 bytes of command memory were last granted in; 1: a grant now may be of bytes the replay has yet to read
__attribute__((weak)) uint64_t pnl_worker_catch_up(void);
enum { PNL_GG_N = 1 << 18 };
static struct { uint32_t tag, frame; } *g_pnl_gg;
static int pnl_grant_risky(uint64_t lo, uint64_t hi, uint32_t f) {
    uint64_t a = lo >> 8, b = (hi - 1) >> 8, skip = b - a >= 2; int risky = 0;   // the ends of a longer grant share their 256 bytes with its neighbours'
    for (uint64_t k = a; k <= b; k++) {
        uint32_t i = (uint32_t)(k & (PNL_GG_N - 1)), t = (uint32_t)(k >> 18) + 1, age = f - g_pnl_gg[i].frame;
        if (!(skip && (k == a || k == b)) && (g_pnl_gg[i].tag != t || age < 2 || age > 4)) risky = 1;
        g_pnl_gg[i].tag = t; g_pnl_gg[i].frame = f;
    }
    return risky;
}
static void pnl_grant_guard(uint64_t lo, uint64_t hi) {
    static _Atomic int on = -1; static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER; static uint64_t n, nw, ns, late, f0; int k = atomic_load_explicit(&on, memory_order_acquire);
    if (!k || hi <= lo) return;
    pthread_mutex_lock(&mu);
    if ((k = atomic_load(&on)) < 0) {
        const char *e = getenv("PNL_GRANT_GUARD"); k = e && *e == '1' && pnl_worker_catch_up && (g_pnl_gg = calloc(PNL_GG_N, sizeof *g_pnl_gg)); atomic_store_explicit(&on, k, memory_order_release);
        if (k) LOG("[nvn] PNL: command memory the replay may still read is not granted again before it did (PNL_GRANT_GUARD=1)");
    }
    if (!k) { pthread_mutex_unlock(&mu); return; }
    uint64_t f = dm_nvn_frame_count(); int risky = pnl_grant_risky(lo, hi, (uint32_t)f); n++;
    pthread_mutex_unlock(&mu);
    uint64_t w = risky ? pnl_worker_catch_up() : 0;
    pthread_mutex_lock(&mu);
    if (w == UINT64_MAX) { if (++late <= 4 || !(late & 63)) LOG("[RED] PNL: the replay did not catch up in 250 ms: the command memory is granted all the same (%llu times)", (unsigned long long)late); }
    else if (w) { nw++; ns += w; }
    if (f - f0 >= 1200) { if (f0) LOG("[nvn] PNL: command memory grants, a frame: %.1f, %.2f of them waited for the replay, %.2f ms", n / (double)(f - f0), nw / (double)(f - f0), ns / 1e6 / (double)(f - f0)); f0 = f; n = nw = ns = 0; }
    pthread_mutex_unlock(&mu);
}
#endif
NVN(nvnCommandBufferAddCommandMemory, void, NVNcommandBuffer *c, const NVNmemoryPool *p, ptrdiff_t off, size_t n) {
    const pool_t *pl = (const pool_t *)p;
#ifdef PEANUTS_LINUX
    if (pl && pl->mem && n >= 64) pnl_grant_guard((uint64_t)(uintptr_t)(pl->mem + off), (uint64_t)(uintptr_t)(pl->mem + off + n));   // PNL
#endif
"""),
]

# One shader search a build for Try it anyway (builder/pnl_split.py)
EDITS += [
    ('scripts/pack_android.py',
     "    r = subprocess.run([py, str(SPLIT), str(rd), str(ed / 'main'), str(tmp / 'pkg'),\n                        *[str(tmp / f) for f in ('shader_map.tsv', 'shader_facts.tsv', 'shader_pairs.tsv', 'pso_pairs.tsv')], *([AOC_SEP.join(f'{i}={p}' for i, p in aoc)] if aoc else [])], env=env)\n    if r.returncode: raise Error(f'shader_split.py exit code {r.returncode}')\n",
     "    sys.path.append(str(REPO)); import pnl_split   # PNL: Try it anyway searched these files minutes ago for the profile's tables: its package, not a second search\n    if not pnl_split.take(tmp, rd, ed / 'main', [f'{i}={p}' for i, p in aoc], g.dir, nros):\n        r = subprocess.run([py, str(SPLIT), str(rd), str(ed / 'main'), str(tmp / 'pkg'),\n                            *[str(tmp / f) for f in ('shader_map.tsv', 'shader_facts.tsv', 'shader_pairs.tsv', 'pso_pairs.tsv')], *([AOC_SEP.join(f'{i}={p}' for i, p in aoc)] if aoc else [])], env=env)\n        if r.returncode: raise Error(f'shader_split.py exit code {r.returncode}')\n"),
]

def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    root = Path(sys.argv[1])
    apply_diffs(root, FIRST_DIFFS)
    for rel, old, new in EDITS:
        p = root / rel
        s = p.read_text(encoding='utf-8')
        if new in s:
            continue   # applied already
        n = s.count(old)
        if n != 1:
            sys.exit(f'[RED] {rel}: the text to patch is there {n} times, not once (upstream changed):\n{old}')
        p.write_text(s.replace(old, new), encoding='utf-8')
        print(f'patched {rel}')
    online_rooms(root)
    ffr_patches(root)
    ryu_fmz(root)
    pc_decode_extra(root)
    extra_games(root)
    kit_baselines(root)
    runtime_shaders(root)
    lz5_worker(root)
    apply_diffs(root, DIFFS)
    no_twice(root)

if __name__ == '__main__':
    main()
