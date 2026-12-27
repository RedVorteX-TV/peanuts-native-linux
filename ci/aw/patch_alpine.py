"""ci/build_s2.sh: fixes and speed-ups for Asterwake from Alpine 2.0.744 (github.com/AlpineBuilds/alpine-releases, its source archive; MIT, some of them Banana Native's, GPL),
a build of the same engine tuned on the AYN Thor. Each group below goes in whole or not at all, with a line that says so.
  patch_alpine.py <engine root>"""
import os, shutil, sys
R = sys.argv[1] + '/dm/gfx/'
NVN, OBJ, DIRTY = 'nvn/hle_nvn.c', 'nvn/nvn_obj.h', 'nvn/nvn_dirty.c'
DEV, VKA, TEX, EXEC, WORK = ('vk_android/' + f for f in ('vka_dev.c', 'vka.h', 'vka_tex.c', 'vka_exec.c', 'vka_worker.c'))
GROUPS = [
 # GetCommandMemoryUsed counts the game's own command memory only: bytes written into a segment the host lent moved the game's idea of how far its memory was used past where
 # its records end, so it packed the next recording over live ones (Ocarina of Time: lists cut at broken records, then a crash). A recording kept wholly in lent segments
 # still reports its bytes. DM_NVN_USED_GUEST=0: as before
 ('command memory used counts the game\'s own', [
  (OBJ, '} cmd_t; ', '    uint64_t host_used; uint32_t in_host;   // PNL (Alpine): bytes in host-lent segments since the game last added command memory; the write position is in one\n} cmd_t; '),
  (NVN, 'static void cmd_new_segment(cmd_t *o, uint8_t *mem, size_t n) {\n',
   'static int used_guest(void) { static int v = -1; if (v < 0) { const char *e = getenv("DM_NVN_USED_GUEST"); v = !(e && *e == \'0\'); } return v; }   // PNL (Alpine)\n'
   'static void cmd_count(cmd_t *o, uint64_t n) { if (o->in_host && used_guest()) o->host_used += n; else o->used += n; }\n'
   'static void cmd_new_segment(cmd_t *o, uint8_t *mem, size_t n, int host) {\n'),
  (NVN, '        o->used += 16; }', '        cmd_count(o, 16); }'),
  (NVN, '    o->cur = start; o->end = end;\n}\n', '    o->cur = start; o->end = end; o->in_host = (uint32_t)host;\n}\n'),
  (NVN, 'cmd_new_segment(CB(c), hostseg_take(CB(c), sz), sz); return; }', 'cmd_new_segment(CB(c), hostseg_take(CB(c), sz), sz, 1); if (pl && used_guest()) { CB(c)->used = 0; CB(c)->host_used = 0; } return; }'),
  (NVN, '    cmd_new_segment(CB(c), pl->mem + off, n);\n    CB(c)->used = 0;', '    cmd_new_segment(CB(c), pl->mem + off, n, 0);\n    CB(c)->used = 0; CB(c)->host_used = 0;'),
  (NVN, 'cmd_new_segment(o, hostseg_take(o, sz), sz); break;', 'cmd_new_segment(o, hostseg_take(o, sz), sz, 1); break;'),
  (NVN, 'o->cur += size; o->used += size; put_hdr(p, 0, size);', 'o->cur += size; cmd_count(o, size); put_hdr(p, 0, size);'),
  (NVN, '    return m->begin ? (size_t)m->used : 0; }', '    return m->begin ? (size_t)(m->used ? m->used : m->host_used) : 0; }'),
 ]),
 # A removed virtual pool's translations are forgotten
 ('translations of a removed virtual pool', [
  (NVN, 'g_nvp--; break; }\n', 'g_nvp--; break; }\n    atomic_fetch_add(&g_vp_gen, 1);   // PNL (Alpine): cached translations must not outlive a removed pool\n'),
 ]),
 # Turnip reads two kinds of compressed image back wrong on the Thor's Adreno 740: D16 depth arrays sampled after they are drawn (shadow cascades as white blocks), and RGB9E5
 # packed through an R32_UINT view. Both are made without compression. DM_VK_TURNIP_NOUBWC: 1 the RGB9E5 ones, 2 the arrays, 3 both (default), 0 off
 ('images Turnip reads back wrong compressed', [
  (VKA, '    int driver_id;', '    int img_noubwc;   // PNL (Alpine): DM_VK_TURNIP_NOUBWC\'s kinds, 0 without VK_EXT_image_compression_control\n    int driver_id;'),
  (DEV, '    if (x_cderiv) dext[ndext++] = VK_KHR_COMPUTE_SHADER_DERIVATIVES_EXTENSION_NAME;\n',
   '    if (x_cderiv) dext[ndext++] = VK_KHR_COMPUTE_SHADER_DERIVATIVES_EXTENSION_NAME;\n'
   '    int x_comp = VKA_ENV("DM_VK_TURNIP_NOUBWC", 3) && has_ext(de, nde, VK_EXT_IMAGE_COMPRESSION_CONTROL_EXTENSION_NAME);   // PNL (Alpine)\n'
   '    if (x_comp) dext[ndext++] = VK_EXT_IMAGE_COMPRESSION_CONTROL_EXTENSION_NAME;\n'),
  (DEV, '    void *chain = placed ? &fmp : NULL;\n',
   '    static VkPhysicalDeviceImageCompressionControlFeaturesEXT fcomp = {VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_COMPRESSION_CONTROL_FEATURES_EXT};\n    void *chain = placed ? &fmp : NULL;\n'),
  (DEV, ' LINK(x_cderiv, fcd)\n', ' LINK(x_cderiv, fcd) LINK(x_comp, fcomp)\n'),
  (DEV, '    V.pc_merge = merge && f8.maintenance8;\n', '    V.pc_merge = merge && f8.maintenance8;\n    V.img_noubwc = x_comp && fcomp.imageCompressionControl ? VKA_ENV("DM_VK_TURNIP_NOUBWC", 3) : 0;   // PNL (Alpine)\n'),
  (TEX, '.usage = im->usage};\n    return vk.vkCreateImage(V.dev, &ci, NULL, out);\n',
   '.usage = im->usage};\n'
   '    // PNL (Alpine; Banana Native 76159735, b7edbda5): no UBWC on the two kinds of image Turnip reads back wrong\n'
   '    VkImageCompressionControlEXT nocomp = {VK_STRUCTURE_TYPE_IMAGE_COMPRESSION_CONTROL_EXT, .pNext = ci.pNext, .flags = VK_IMAGE_COMPRESSION_DISABLED_EXT};\n'
   '    const VkImageUsageFlags zs_ = VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;\n'
   '    int nc = V.driver_id != VK_DRIVER_ID_MESA_TURNIP ? 0\n'
   '           : (V.img_noubwc & 1) && (im->usage & VK_IMAGE_USAGE_STORAGE_BIT) && vkfl_has(&im->fl, (uint32_t)im->f.vk, VK_FORMAT_E5B9G9R9_UFLOAT_PACK32) && vkfl_has(&im->fl, (uint32_t)im->f.vk, VK_FORMAT_R32_UINT) ? 1\n'
   '           : (V.img_noubwc & 2) && V.props.deviceID == 0x43050a01 && im->f.vk == VK_FORMAT_D16_UNORM && im->layers > 1 && (im->usage & zs_) == zs_ ? 2 : 0;\n'
   '    if (nc) {\n'
   '        ci.pNext = &nocomp;\n'
   '        static _Atomic int logged[3]; if (atomic_fetch_add(&logged[nc], 1) < 4)\n'
   '            VLOG("image without UBWC (DM_VK_TURNIP_NOUBWC): serial %llu %ux%u layers %u VkFormat %d: %s", (unsigned long long)im->serial, im->w, im->h, im->layers, (int)im->f.vk,\n'
   '                 nc == 1 ? "packed RGB9E5 written through R32_UINT" : "sampled D16 array");\n'
   '    }\n'
   '    return vk.vkCreateImage(V.dev, &ci, NULL, out);\n'),
 ]),
 # "Was this texture written?" reads one number for each run of 64 pages that is clean, not every page's (Mario Kart World: 2 to 3 ms a frame of a run went into it)
 ('the write check by runs of pages', [
  (DIRTY, '_Atomic uint64_t *gen; uint8_t *ever; size_t cap;', '_Atomic uint64_t *gen; _Atomic uint64_t *top; uint8_t *ever; size_t cap;'),
  (DIRTY, 'static _Atomic(range_t *) g_blk[NBLK];\n',
   '// PNL (Alpine): top is the newest generation in each run of 64 pages, never below any of them (raised after the page\'s own, before the clock\'s second step in stamp_page)\n'
   'enum { TOP_SHIFT = 6, TOP = 1 << TOP_SHIFT };\nstatic _Atomic(range_t *) g_blk[NBLK];\n'),
  (DIRTY, 'static void stamp_page(range_t *r, uintptr_t p) {\n    atomic_store(&r->gen[p], atomic_fetch_add(&g_now, 1) + 1);\n',
   'static void raise_top(range_t *r, uintptr_t p, uint64_t g) {\n    _Atomic uint64_t *t = &r->top[p >> TOP_SHIFT]; uint64_t o = atomic_load(t);\n    while (o < g && !atomic_compare_exchange_weak(t, &o, g)) {}\n}\n'
   'static void stamp_page(range_t *r, uintptr_t p) {\n    uint64_t g = atomic_fetch_add(&g_now, 1) + 1;\n    atomic_store(&r->gen[p], g); raise_top(r, p, g);\n'),
  (DIRTY, '    _Atomic uint64_t *gen = r->gen;\n', '    _Atomic uint64_t *gen = r->gen, *top = r->top; size_t nt = (np + TOP - 1) >> TOP_SHIFT;\n'),
  (DIRTY, 'gen = calloc(np, sizeof *gen); ever = calloc(np, 1);\n        if (!state || !gen || !ever)', 'gen = calloc(np, sizeof *gen); top = calloc(nt, sizeof *top); ever = calloc(np, 1);\n        if (!state || !gen || !top || !ever)'),
  (DIRTY, 'memset((void *)gen, 0, np * sizeof *gen); memset(ever, 0, np);', 'memset((void *)gen, 0, np * sizeof *gen); memset((void *)top, 0, nt * sizeof *top); memset(ever, 0, np);'),
  (DIRTY, 'r->gen = gen; r->ever = ever;', 'r->gen = gen; r->top = top; r->ever = ever;'),
  (DIRTY, 'atomic_store(&r->gen[k], GEN_UNPROT);', 'atomic_store(&r->gen[k], GEN_UNPROT); raise_top(r, k, GEN_UNPROT);'),
  (DIRTY, '    for (uintptr_t i = p; i <= q; i++) if (atomic_load(&r->gen[i]) > stamp) return 1;',
   '    for (uintptr_t i = p; i <= q; i = (i | (TOP - 1)) + 1) {\n        if (atomic_load(&r->top[i >> TOP_SHIFT]) <= stamp) continue;   // nothing in this run of pages is newer\n'
   '        for (uintptr_t k = i, e = (i | (TOP - 1)) < q ? i | (TOP - 1) : q; k <= e; k++) if (atomic_load(&r->gen[k]) > stamp) return 1;\n    }'),
  (DIRTY, '    for (uintptr_t i = p; i <= q; i++) if (atomic_load(&r->gen[i]) > stamp) { if (f == UINTPTR_MAX) f = i; l = i; }\n',
   '    for (uintptr_t i = p; i <= q; i = (i | (TOP - 1)) + 1) {\n        if (atomic_load(&r->top[i >> TOP_SHIFT]) <= stamp) continue;\n'
   '        for (uintptr_t k = i, e = (i | (TOP - 1)) < q ? i | (TOP - 1) : q; k <= e; k++) if (atomic_load(&r->gen[k]) > stamp) { if (f == UINTPTR_MAX) f = k; l = k; }\n    }\n'),
 ]),
 # A submission that starts while the GPU has nothing left to run sends its first parts early, after n, 2n, 4n and 8n draws, instead of after 600: the GPU stood idle while they
 # were recorded (Ocarina of Time on a Thor: 5.3 ms of a 47 ms frame). DM_VK_CHUNK_IDLE=<n> (default 64, 0: off)
 ('work sent early to an idle GPU', [
  (EXEC, 'static int g_chunk_draws = -1, g_nx;', 'static int g_chunk_idle, g_idle_start;   // PNL (Alpine): DM_VK_CHUNK_IDLE\nstatic int g_chunk_draws = -1, g_nx;'),
  (EXEC, '    g_nx = 0; g_chunk_d0 = g_stat_draws;\n',
   '    g_chunk_idle = VKA_ENV("DM_VK_CHUNK_IDLE", 64); if (g_chunk_idle < 0) g_chunk_idle = 0;\n    g_idle_start = g_chunk_idle > 0 && vka_done() >= vka_fence_queued();   // the GPU has run everything queued\n    g_nx = 0; g_chunk_d0 = g_stat_draws;\n'),
  (EXEC, '    if (g_chunk_draws > 0 && in >= (uint64_t)g_chunk_draws && vka_rp_split_ok(',
   '    if (g_idle_start && g_nx < 4) {   // PNL (Alpine): the first parts of a submission that found the GPU idle go out early, growing\n'
   '        uint64_t want = (uint64_t)g_chunk_idle << g_nx;\n'
   '        if (in >= want && (g_chunk_draws <= 0 || want < (uint64_t)g_chunk_draws)) {\n'
   '            if (vka_rp_open_for(&S.rt, S.has_rt)) {\n'
   '                uint32_t w = 0, h = 0; (void)vka_rp_depth(&w, &h);\n'
   '                if ((uint64_t)w * h < (16ull << 20)) { vka_rp_end(); chunk(); return; }   // (never a 6400x6400 ink map mid-pass, as below)\n'
   '            } else if (vka_rp_split_ok(&S.rt, S.has_rt)) { vka_rp_end(); chunk(); return; }\n'
   '        }\n'
   '    }\n'
   '    if (g_chunk_draws > 0 && in >= (uint64_t)g_chunk_draws && vka_rp_split_ok('),
 ]),
 # The fastest core, where there is a single one (the Thor's X3), for the thread that needs it most: ci/aw/pnl_topcore.h (Alpine keeps the thread that records the game's drawing
# there: 4.1-4.8 us a draw, 6.3-6.6 on any core)
 ('the fastest core for the thread that needs it', [
  (WORK, '#include <sched.h>\n#include <dirent.h>\n', '#include <sched.h>\n#include <dirent.h>\n#include "pnl_topcore.h"\n'),
  (WORK, '    if (r != r_was) { r_was = r; if (r) { aff_set(0, r); VLOG("DM_VK_AFF_REPLAY=%#x", r); } }\n}\n',
   '    if (r != r_was) { r_was = r; if (r) { aff_set(0, r); VLOG("DM_VK_AFF_REPLAY=%#x", r); } }\n    ptc_check(r || a ? 0 : VKA_ENV("DM_VK_AFF_TOP", 1));   // PNL\n}\n'),
 ]),
]
src = {}
def get(f):
    if f not in src: src[f] = open(R + f, encoding='utf-8').read()
    return src[f]
bad = 0
for name, edits in GROUPS:
    if edits[0][2] in get(edits[0][0]): print(f'Alpine: {name} (already)'); continue
    new = {}
    for f, a, b in edits:
        s = new.get(f, get(f))
        if s.count(a) != 1: print(f'[RED] Alpine: {name}: left out ({f}: {s.count(a)} places for {a.strip()[:80]!r})'); bad += 1; break
        new[f] = s.replace(a, b)
    else:
        src.update(new); print(f'Alpine: {name}')
for f, s in src.items(): open(R + f, 'w', encoding='utf-8').write(s)
if '#include "pnl_topcore.h"' in get(WORK): shutil.copy(os.path.join(os.path.dirname(os.path.abspath(__file__)), 'pnl_topcore.h'), os.path.join(os.path.dirname(R + WORK), 'pnl_topcore.h'))
sys.exit(0)
