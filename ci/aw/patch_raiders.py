"""ci/build_s2.sh: Splatoon Raiders (0400380020056000) in Asterwake: the engine changes Alpine 2.0.875 made for it (github.com/AlpineBuilds/alpine-releases, GPL-3.0-or-later; the
target comparison is Banana Native's afb6e331, GPL), each off unless its switch is set, which launcher/src/core.cpp does for that game, and its bottom-screen companion
(ci/aw/pnl_raiders.cpp), built into that game's program alone. Run after ci/aw/patch_alpine.py and ci/aw/patch_starfox.py.
  patch_raiders.py <engine root> <peanuts-native-linux checkout>
Every group goes in whole or not at all, with a line that says so."""
import os, shutil, sys
C, H = sys.argv[1], sys.argv[2]
G = 'dm/gfx/vk_android/'
DRAW, EXEC, TEX, VKA, CTL, TL = (G + f for f in ('vka_draw.c', 'vka_exec.c', 'vka_tex.c', 'vka.h', 'vka_ctl.c', 'vka_texlimit.h'))
LOCK, NVN = 'dm/host/hle_fpslock.c', 'dm/gfx/nvn/hle_nvn.c'
CM, STATS = 'linux/host/CMakeLists.txt', 'linux/host/pnl_aw_stats.c'
BEGIN = '    if (!rp_begin(rt, has_rt && !capture, sc, has_sc, d, capture)) { g_skipped++; return; }\n'
GROUPS = [
 # DM_VK_RT_SERIAL=1: the bound targets compared by texture serial and view. Each SET_RT record holds snapshots of the textures of its own, so the same targets bound again came in
 # other pointers and ended the pass: Splatoon Raiders binds its ink map before every one of its draws (770-785 passes a frame, 83-92 with this; GPU p90 28 -> 16 ms on a Thor).
 # A pass kept open that way needs the depth / stencil rule by plane (pnl_dsplanes.h): only a plane written and sampled in one pass ends it
 ('render passes kept open over the same targets (DM_VK_RT_SERIAL)', [
  (DRAW, '// ---------- The render pass ----------\nstatic struct {\n',
   '// ---------- The render pass ----------\n#include "pnl_dsplanes.h"\n'
   '// PNL (Alpine, Banana Native afb6e331): the bound targets by value, each its texture\'s serial (0: none) and view, taken while the record is current\n'
   'typedef struct { uint64_t id; uint8_t has_v; view_t v; } rt_att;\ntypedef struct { uint8_t n; int has; rt_att c[8], d; } rt_key;\n'
   'static int rts_on(void) { return VKA_ENV("DM_VK_RT_SERIAL", 0); }\nstatic rt_key rt_key_of(const p_set_rt *rt, int has_rt);\nstatic struct {\n'),
  (DRAW, '    p_set_rt rt; int has_rt;                             // the targets it was opened for', '    rt_key rk; int zwrote, swrote;                       // PNL: those by serial; the planes of the depth / stencil attachment a draw or clear of the pass wrote\n    p_set_rt rt; int has_rt;                             // the targets it was opened for'),
  (DRAW, 'static struct { int n; p_set_rt rt; vka_pclear c[NPC]; } PC;\nstatic void pc_flush(void) { int n = PC.n; PC.n = 0; ',
   'static struct { int n, rt_cont; p_set_rt rt; rt_key rk; vka_pclear c[NPC]; } PC;   // rt_cont (PNL): a SET_RT of the same targets came while they waited\nstatic void pc_flush(void) { int n = PC.n; PC.n = 0; PC.rt_cont = 0; '),
  (DRAW, 'int vka_rt_same(const p_set_rt *a, int ha, const p_set_rt *b, int hb) { return rt_same(a, ha, b, hb); }\n',
   'static rt_att rt_att_of(const tex_t *t, const view_t *v, int has_v) { rt_att a; memset(&a, 0, sizeof a); a.id = t ? t->serial : 0; if (a.id && has_v) { a.has_v = 1; a.v = *v; } return a; }\n'
   'static rt_key rt_key_of(const p_set_rt *rt, int has_rt) {   // PNL\n'
   '    rt_key k; memset(&k, 0, sizeof k);\n    if (!has_rt || !rts_on()) return k;\n'
   '    k.has = 1; k.n = (uint8_t)(rt->n < 0 ? 0 : rt->n > 8 ? 8 : rt->n); k.d = rt_att_of(rt->depth, &rt->dview, rt->has_dview);\n'
   '    for (int i = 0; i < k.n; i++) k.c[i] = rt_att_of(rt->color[i], &rt->cview[i], rt->has_cview[i]);\n    return k;\n}\n'
   'static int att_same(const rt_att *a, const rt_att *b) { return a->id == b->id && a->has_v == b->has_v && (!a->has_v || view_same(&a->v, &b->v)); }\n'
   '// rt against the targets b (their key: k)\n'
   'static int rt_same_k(const p_set_rt *rt, int has_rt, const p_set_rt *b, int hb, const rt_key *k) {\n'
   '    if (!rts_on() || !k->has || !hb) return rt_same(rt, has_rt, b, hb);\n    if (!has_rt) return 0;\n'
   '    rt_key a = rt_key_of(rt, 1);\n    if (a.n != k->n || !att_same(&a.d, &k->d)) return 0;\n'
   '    for (int i = 0; i < a.n; i++) if (!att_same(&a.c[i], &k->c[i])) return 0;\n    return 1;\n}\n'
   'int vka_rt_same(const p_set_rt *a, int ha, const p_set_rt *b, int hb) { rt_key k = rt_key_of(b, hb); return rt_same_k(a, ha, b, hb, &k); }\n'),
  (DRAW, 'static p_set_rt g_miss_rt; static int g_miss_n;', 'static p_set_rt g_miss_rt; static rt_key g_miss_rk; static int g_miss_n;'),
  (DRAW, 'if (g_miss_n && rt_same(rt, 1, &g_miss_rt, 1)) g_miss_n++; else { g_miss_rt = *rt; g_miss_n = 1; }', 'if (g_miss_n && rt_same_k(rt, 1, &g_miss_rt, 1, &g_miss_rk)) g_miss_n++; else { g_miss_rt = *rt; g_miss_rk = rt_key_of(rt, 1); g_miss_n = 1; }'),
  (DRAW, 'if (!g_pass_keep || (rt_same(rt, has_rt, &R.rt, R.has_rt) && rp_area_fits(', 'if (!g_pass_keep || (rt_same_k(rt, has_rt, &R.rt, R.has_rt, &R.rk) && rp_area_fits('),
  (DRAW, '    if (PC.n && !rt_same(rt, has_rt, &PC.rt, 1)) pc_flush();                 ', '    if (PC.n && !rt_same_k(rt, has_rt, &PC.rt, 1, &PC.rk)) pc_flush();       '),
  (DRAW, '    if (has_rt) R.rt = *rt; R.has_rt = has_rt;\n', '    if (has_rt) R.rt = *rt; R.has_rt = has_rt; R.rk = rt_key_of(rt, has_rt);\n'),
  (DRAW, '&& !(g_miss_n >= 2 && has_rt && rt_same(rt, 1, &g_miss_rt, 1)) &&', '&& !(g_miss_n >= 2 && has_rt && rt_same_k(rt, 1, &g_miss_rt, 1, &g_miss_rk)) &&'),
  (DRAW, '        else vka_clear_outside(c);\n    }\n', '        else { vka_clear_outside(c); continue; }\n        if (ci < 0 && rts_on()) { if (c->asp & VK_IMAGE_ASPECT_DEPTH_BIT) R.zwrote = 1; if (c->asp & VK_IMAGE_ASPECT_STENCIL_BIT) R.swrote = 1; }   // PNL (Alpine): the pass writes the plane\n    }\n'),
  (DRAW, '    PC.n = 0;\n    return 1;\n}\nint vka_pass_keep(void)', '    R.rt_cont = PC.rt_cont; PC.n = 0; PC.rt_cont = 0;   // PNL: a SET_RT of these targets after the clears, as one continuing the pass (draw_body)\n    return 1;\n}\nint vka_pass_keep(void)'),
  (DRAW, 'void vka_rp_set_rt(const p_set_rt *rt) { if (R.on && rt && rt_same(rt, 1, &R.rt, R.has_rt)) R.rt_cont = 1; }',
   'void vka_rp_set_rt(const p_set_rt *rt) {\n    if (R.on && rt && rt_same_k(rt, 1, &R.rt, R.has_rt, &R.rk)) R.rt_cont = 1;\n'
   '    else if (!R.on && PC.n && rt && rts_on() && rt_same_k(rt, 1, &PC.rt, 1, &PC.rk)) PC.rt_cont = 1;   // PNL\n}'),
  (DRAW, 'return R.on && rt_same(rt, has_rt, &R.rt, R.has_rt); }', 'return R.on && rt_same_k(rt, has_rt, &R.rt, R.has_rt, &R.rk); }'),
  (DRAW, 'return R.on ? !rt_same(rt, has_rt, &R.rt, R.has_rt) : PC.n ? has_rt && !rt_same(rt, has_rt, &PC.rt, 1) : 1; }', 'return R.on ? !rt_same_k(rt, has_rt, &R.rt, R.has_rt, &R.rk) : PC.n ? has_rt && !rt_same_k(rt, has_rt, &PC.rt, 1, &PC.rk) : 1; }'),
  (DRAW, '    if (R.on) { if (!rt_same(rt, has_rt, &R.rt, R.has_rt)) vka_rp_end(); }\n    else if (PC.n && !rt_same(rt, has_rt, &PC.rt, 1)) pc_flush();\n',
   '    if (R.on) { if (!rt_same_k(rt, has_rt, &R.rt, R.has_rt, &R.rk)) vka_rp_end(); }\n    else if (PC.n && !rt_same_k(rt, has_rt, &PC.rt, 1, &PC.rk)) pc_flush();\n'),
  (DRAW, '    if (R.on && !rt_same(rt, has_rt, &R.rt, R.has_rt)) return 0;\n', '    if (R.on && !rt_same_k(rt, has_rt, &R.rt, R.has_rt, &R.rk)) return 0;\n'),
  (DRAW, '        if (PC.n && (!rt_same(rt, has_rt, &PC.rt, 1) || PC.n == NPC)) pc_flush();\n        if (!PC.n) PC.rt = *rt;\n',
   '        if (PC.n && (!rt_same_k(rt, has_rt, &PC.rt, 1, &PC.rk) || PC.n == NPC)) pc_flush();\n        if (!PC.n) { PC.rt = *rt; PC.rk = rt_key_of(rt, 1); PC.rt_cont = 0; }\n'),
  (DRAW, '    VkClearAttachment ca = {c->asp, ci >= 0 ? (uint32_t)ci : 0, c->in}; VkClearRect cr = {rc, 0, nl};\n    vka_oq_pass_end();',
   '    if (ci < 0 && rts_on()) {   // PNL (Alpine): a plane that draws of the pass sampled is cleared outside, after them\n'
   '        unsigned cw = ((c->asp & VK_IMAGE_ASPECT_DEPTH_BIT) ? VKDS_DEPTH : 0) | ((c->asp & VK_IMAGE_ASPECT_STENCIL_BIT) ? VKDS_STENCIL : 0);\n'
   '        if (cw & (unsigned)R.dread) return 0;\n        if (cw & VKDS_DEPTH) R.zwrote = 1;\n        if (cw & VKDS_STENCIL) R.swrote = 1;\n    }\n'
   '    VkClearAttachment ca = {c->asp, ci >= 0 ? (uint32_t)ci : 0, c->in}; VkClearRect cr = {rc, 0, nl};\n    vka_oq_pass_end();'),
  (DRAW, 'static int depth_sampled(vka_shader *const sh[VKA_NSTAGE], const vka_dstate *d) {\n',
   '// PNL (Alpine; nxnative a739027a): with the targets kept by serial, the planes of the pass\'s depth / stencil attachment the draw samples, the one it writes, and whether the pass ends for them\n'
   'static unsigned ds_sampled(vka_shader *const sh[VKA_NSTAGE], const vka_dstate *d) {\n'
   '    unsigned p = 0;\n    for (int st = 0; st < VKA_NSTAGE; st++) {\n        if (!sh[st] || (st == 1 && d->rast_discard)) continue;\n        const vka_res *r = g_wk.r[st];\n'
   '        for (int i = 0; i < g_wk.n[st] && p != VKDS_BOTH; i++) if (r[i].what == VKA_R_TEX && r[i].tid && vka_tex_id_in_pass_rec(r[i].tid, r[i].dim) == 2) p |= (unsigned)vka_tex_id_ds_planes(r[i].tid);\n'
   '    }\n    return p;\n}\n'
   'static unsigned ds_writes(const vka_dstate *d) {\n    if (d->rast_discard) return 0;\n'
   '    const unsigned ops[6] = {d->ds.fail_f, d->ds.zfail_f, d->ds.zpass_f, d->ds.fail_b, d->ds.zfail_b, d->ds.zpass_b};\n'
   '    return (R.df && d->ds.dt && d->ds.dw ? VKDS_DEPTH : 0) | (R.sf ? vkds_stencil_writes(d->ds.st, d->st_wmask[0], d->st_wmask[1], ops, NVN_STENCIL_OP_KEEP) : 0);\n}\n'
   'static int ds_feedback(vka_shader *const sh[VKA_NSTAGE], const vka_dstate *d, unsigned *ds) {\n'
   '    *ds = R.rt_cont || R.dread != VKDS_BOTH ? ds_sampled(sh, d) : 0;\n'
   '    return vkds_end(R.rt_cont, *ds, ds_writes(d), (R.zwrote ? VKDS_DEPTH : 0) | (R.swrote ? VKDS_STENCIL : 0), (unsigned)R.dread);\n}\n'
   'static int depth_sampled(vka_shader *const sh[VKA_NSTAGE], const vka_dstate *d) {\n'),
  (DRAW, '    if (R.on && (R.df || R.sf) && rt_same(rt, has_rt, &R.rt, R.has_rt)) {   // SetRenderTargets',
   '    if (rts_on()) { if (R.on && (R.df || R.sf) && rt_same_k(rt, has_rt, &R.rt, R.has_rt, &R.rk)) { unsigned ds; if (ds_feedback(sh, d, &ds)) vka_rp_end(); else R.dread |= (int)ds; } }   // PNL\n'
   '    else if (R.on && (R.df || R.sf) && rt_same(rt, has_rt, &R.rt, R.has_rt)) {   // SetRenderTargets'),
  (DRAW, BEGIN + '    if ((R.df || R.sf) && !R.dread && depth_sampled(sh, d)) R.dread = 1;\n',
   '    int fresh_ = !R.on;\n' + BEGIN +
   '    if (rts_on() && (R.df || R.sf)) {   // PNL (Alpine): a pass opened with clears that a SET_RT of its targets came after: a draw sampling a cleared plane reads it stored, from a pass begun again\n'
   '        unsigned ds;\n        if (fresh_ && R.rt_cont && ds_feedback(sh, d, &ds)) {\n            vka_rp_end();\n        ' + BEGIN.replace('\n', '\n        }\n') +
   '        if (R.dread != VKDS_BOTH) R.dread |= (int)ds_sampled(sh, d);\n'
   '        unsigned w = ds_writes(d); if (w & VKDS_DEPTH) R.zwrote = 1; if (w & VKDS_STENCIL) R.swrote = 1;\n    } else\n'
   '    if ((R.df || R.sf) && !R.dread && depth_sampled(sh, d)) R.dread = 1;\n'),
  (VKA, 'int vka_tex_id_in_pass_rec(int id, uint8_t dim);', 'int vka_tex_id_in_pass_rec(int id, uint8_t dim); int vka_tex_id_ds_planes(int id);   // PNL: the plane (pnl_dsplanes.h) a texture ID of a depth / stencil image reads\n//'),
  (TEX, 'int vka_tex_id_in_pass_rec(int id, uint8_t dim) {\n',
   'int vka_tex_id_ds_planes(int id) {   // PNL (Alpine): stencil for a stencil-mode texture or view or an image without depth, else depth (as id_view picks the aspect); both when not known\n'
   '    int r = 3;\n    pthread_mutex_lock(&g_tmu);\n    if (id > 0 && id < g_ntreg && g_treg[id].t.serial) {\n        const treg_ent *e = &g_treg[id]; smap_ent *s = map_get(e->t.serial);\n'
   '        if (s && s->im && s->im->aspect != VK_IMAGE_ASPECT_COLOR_BIT)\n'
   '            r = e->t.stencil || (e->has_v && e->v.set_dsmode && e->v.dsmode) || !(s->im->aspect & VK_IMAGE_ASPECT_DEPTH_BIT) ? 2 : 1;\n    }\n    pthread_mutex_unlock(&g_tmu);\n    return r;\n}\n'
   'int vka_tex_id_in_pass_rec(int id, uint8_t dim) {\n'),
 ]),
 # DM_VK_CHUNK_DRY=<n> (0: off; needs DM_VK_CRUMBS): the GPU found with nothing left at any point of a submission gets what is recorded once that is n draws. DM_VK_CHUNK_IDLE looks at
 # the submission's start only
 ('work sent to a GPU that ran dry in the middle (DM_VK_CHUNK_DRY)', [
  (EXEC, 'static int g_chunk_idle, g_idle_start;', 'static int g_chunk_idle, g_idle_start, g_chunk_dry;'),
  (EXEC, '    g_idle_start = g_chunk_idle > 0 && ', '    g_chunk_dry = VKA_ENV("DM_VK_CHUNK_DRY", 0);\n    g_idle_start = g_chunk_idle > 0 && '),
  (EXEC, 'static uint32_t g_crumb_id; static uint64_t g_crumb_fence;', 'static uint32_t g_crumb_id, g_crumb_end; static uint64_t g_crumb_fence;'),
  (EXEC, '    uint32_t id = ++g_crumb_id; if (!id) id = ++g_crumb_id;\n', '    uint32_t id = ++g_crumb_id; if (!id) id = ++g_crumb_id;\n    if (kind == CR_PART_END) g_crumb_end = id;   // PNL (gpu_dry)\n'),
  (EXEC, 'static inline void chunk_check(void) {\n',
   '// PNL (Alpine): the GPU has finished the last part handed over: its end crumb, in memory the CPU sees, has landed\nstatic inline int gpu_dry(void) {\n    if (g_crumb_lv <= 0 || !g_crumb_end) return 0;\n'
   '    return __atomic_load_n((const uint32_t *)g_crumb_buf.ptr + g_crumb_end % CRUMB_N, __ATOMIC_ACQUIRE) == g_crumb_end;\n}\nstatic inline void chunk_check(void) {\n'),
  (EXEC, '    int cp = VKA_ENV("DM_VK_CHUNK_PASS", 600);\n',
   '    if (g_chunk_dry > 0 && in >= (uint64_t)g_chunk_dry && !(in & 7) && g_nx < NCHUNK - 8 && gpu_dry()) {   // PNL (Alpine)\n'
   '        uint32_t w = 0, h = 0; int open = vka_rp_open_for(&S.rt, S.has_rt); if (open) (void)vka_rp_depth(&w, &h);\n'
   '        if (open ? (uint64_t)w * h < (16ull << 20) : vka_rp_split_ok(&S.rt, S.has_rt)) { vka_rp_end(); chunk(); return; }\n    }\n'
   '    int cp = VKA_ENV("DM_VK_CHUNK_PASS", 600);\n'),
 ]),
 # DM_VK_IMG_SUP_MS=<ms> (0: all at once): the most time a frame gives to images let go as overwritten (DM_VK_IMG_SUPERSEDE); the rest go in the next frames. Splatoon Raiders'
 # dynamic resolution leaves up to 350 targets a second, and one frame that let them all go stood still for 200-440 ms (Alpine's DM_VK_IMG_DEAD_MS)
 ('overwritten images let go within a frame\'s time (DM_VK_IMG_SUP_MS)', [
  (TEX, '    int rd = prune_ids_gather(c, nc);\n    if (rd) for (uint32_t r = 0; r < g_nrdp; r++) redirty_id((int)g_rdp[r].id);\n    for (int k = 0; k < nc; k++) {\n        vka_img *im = c[k].im;\n',
   '    int rd = prune_ids_gather(c, nc); uint32_t at = 0; uint64_t t0 = now_ns(), most = (uint64_t)VKA_ENV("DM_VK_IMG_SUP_MS", 0) * 1000000ull;   // PNL\n'
   '    for (int k = 0; k < nc; k++) {\n        if (most && k >= 2 && now_ns() - t0 >= most) { last = cur - EVERY + 1; break; }   // (looked at anew in the next frame)\n'
   '        while (rd && at < g_nrdp && g_rdp[at].k < (uint32_t)k) at++;\n        for (; rd && at < g_nrdp && g_rdp[at].k == (uint32_t)k; at++) redirty_id((int)g_rdp[at].id);\n        vka_img *im = c[k].im;\n'),
 ]),
 # DM_VK_IMG_LIMIT_WS=<frames> (0: off), with DM_VK_IMG_LIMIT_MB: that limit is where the cache starts, not where it ends. A pinned limit has no working set in this engine
 # (vktl_ws_active), so what a scene used a few frames ago went out for what it needs now, and images the GPU wrote, which cannot be evicted, count in it too: Splatoon Raiders at
 # 1600 MiB made 195 images and uploaded 96 MiB again in every frame of a raid (25-35 ms of the replay thread's 50). With this the working set stays as with a measured limit, and
 # the limit follows what was used in the last <frames> frames plus what the GPU wrote, as far as MemAvailable stays over 768 MiB (vktl_pinned_ws). One line every 10 s says what
 # was made, and what of it was made again after an eviction or after the game itself had let its texture go
 ('the picture cache keeps what the scene uses (DM_VK_IMG_LIMIT_WS)', [
  (TL, '// Images the saver evicted that come back',
   '// PNL (DM_VK_IMG_LIMIT_WS): a pinned limit that follows the scene: need (in use or GPU-written) and an eighth, never under the pinned one, and grown only out of memory over the floor\n'
   'static inline uint64_t vktl_pinned_ws(uint64_t pinned, uint64_t need, uint64_t img_bytes, uint64_t mem_avail) {\n'
   '    uint64_t want = need + need / 8, most = img_bytes + vktl_sub(mem_avail, 768 * VKTL_MIB);\n'
   '    if (!mem_avail || want <= pinned) return pinned;\n    if (most < want) want = most;\n    return want > pinned ? want : pinned;\n}\n'
   '// Images the saver evicted that come back'),
  (TEX, 'static vktl_gone g_gpu_gone[VKTL_GONE_N];',
   '// PNL (DM_VK_IMG_LIMIT_WS, its line): images evicted [0] or let go with their texture [1], and how many were made again within 120 frames (under g_tmu)\n'
   'static vktl_gone g_lw_gone[2][VKTL_GONE_N]; static int g_lw_ev; static uint64_t g_lw_n[2], g_lw_again[2], g_lw_againb[2];\n'
   'static int lw_frames(void) { int n = VKA_ENV("DM_VK_IMG_LIMIT_WS", 0); return n > 0 && VKA_ENV("DM_VK_IMG_LIMIT_MB", 0) > 0 ? n : 0; }\n'
   'static void lw_gone(const vka_img *im) { if (!lw_frames() || !im->mem) return; int k = !g_lw_ev; g_lw_n[k]++; vktl_gone_note(g_lw_gone[k], vktl_gone_key(im->mem, im->d.width, im->d.height, im->d.format), vka_frame()); }\n'
   'static void lw_made(const tex_t *t, uint64_t bytes) {\n    if (!lw_frames() || !t->mem) return;\n    uint64_t key = vktl_gone_key(t->mem, t->d.width, t->d.height, t->d.format);\n'
   '    for (int k = 0; k < 2; k++) if (vktl_gone_take(g_lw_gone[k], key, vka_frame(), 120)) { g_lw_again[k]++; g_lw_againb[k] += bytes; return; }\n}\n'
   'static vktl_gone g_gpu_gone[VKTL_GONE_N];'),
  (TEX, '    if (rc_on()) rc_note(im);\n    live_del(im);\n', '    if (rc_on()) rc_note(im);\n    lw_gone(im);   // PNL\n    live_del(im);\n'),
  (TEX, '    made_note((uint64_t)(uintptr_t)t->mem,', '    lw_made(t, mr.size);   // PNL\n    made_note((uint64_t)(uintptr_t)t->mem,'),
  (TEX, '    vksm_release_image(&g_smap, im, unref_locked);\n}\nstatic void img_evict_locked(', '    g_lw_ev = 1; vksm_release_image(&g_smap, im, unref_locked); g_lw_ev = 0;   // PNL\n}\nstatic void img_evict_locked('),
  (TEX, 'static uint64_t img_ws_bytes(uint64_t cur_frame) {',
   'static uint64_t img_need_bytes(uint64_t cur, uint64_t frames, uint64_t *gpu) {   // PNL: what was used within frames, and what the GPU wrote (gpu: its part)\n'
   '    uint64_t b = 0; *gpu = 0;\n    for (int i = 0; i < g_nlive; i++) {\n        const vka_img *im = g_live[i];\n        if (im->gpu_owned) *gpu += im->bytes;\n'
   '        if (im->gpu_owned || (im->last_frame && cur >= im->last_frame && cur - im->last_frame <= frames)) b += im->bytes;\n    }\n    return b;\n}\n'
   'static uint64_t img_ws_bytes(uint64_t cur_frame) {'),
  (TEX, '    g_img_pinned = env > 0;\n', '    int lws = lw_frames();   // PNL\n    g_img_pinned = env > 0 && !lws;\n'),
  (TEX, 'cur_frame < g_lim_frame + (g_psi.pressed || g_img_load.frame ? 15 : 60)', 'cur_frame < g_lim_frame + (g_psi.pressed || g_img_load.frame || lws ? 15 : 60)'),
  (TEX, '    if (env <= 0 || saver) in.ws_bytes = img_ws_bytes(cur_frame);\n', '    if (env <= 0 || saver || lws) in.ws_bytes = img_ws_bytes(cur_frame);\n'),
  (TEX, '    // DM_VK_IMG_HOLD=1 (live, default 0 = off): while MemAvailable is under',
   '    if (lws) {   // PNL\n        uint64_t avail = 0, gpu = 0, need = img_need_bytes(cur_frame, (uint64_t)lws, &gpu);\n'
   '        int fd = open("/proc/meminfo", O_RDONLY | O_CLOEXEC);\n'
   '        if (fd >= 0) { char buf[2048]; ssize_t n = read(fd, buf, sizeof buf - 1); close(fd); if (n > 0) { buf[n] = 0; avail = meminfo_kb(buf, "MemAvailable:") << 10; } }\n'
   '        lim = vktl_pinned_ws(lim, need, imgs, avail);\n'
   '        static uint64_t t0, f0, mn, mb, gn[2], an[2], ab[2]; uint64_t t = now_ns();\n'
   '        if (!t0 || t - t0 >= 10000000000ull) {\n            uint64_t fr = cur_frame > f0 ? cur_frame - f0 : 1;\n'
   '            if (t0) VLOG("picture cache: limit %.0f MiB, %.0f MiB in %d pictures (used in the last %d frames or drawn by the GPU %.0f, drawn by the GPU %.0f, the last 8 frames %.0f), %.0f MiB of memory free; in %llu frames %llu made (%.0f MiB), %llu evicted, %llu let go by the game; made again: %llu (%.0f MiB) after an eviction, %llu (%.0f MiB) after the game let them go",\n'
   '                lim / 1048576.0, imgs / 1048576.0, g_nlive, lws, need / 1048576.0, gpu / 1048576.0, in.ws_bytes / 1048576.0, avail / 1048576.0, (unsigned long long)fr, (unsigned long long)(g_img_made_n - mn), (g_img_made_b - mb) / 1048576.0,\n'
   '                (unsigned long long)(g_lw_n[0] - gn[0]), (unsigned long long)(g_lw_n[1] - gn[1]), (unsigned long long)(g_lw_again[0] - an[0]), (g_lw_againb[0] - ab[0]) / 1048576.0, (unsigned long long)(g_lw_again[1] - an[1]), (g_lw_againb[1] - ab[1]) / 1048576.0);\n'
   '            t0 = t; f0 = cur_frame; mn = g_img_made_n; mb = g_img_made_b; for (int k = 0; k < 2; k++) { gn[k] = g_lw_n[k]; an[k] = g_lw_again[k]; ab[k] = g_lw_againb[k]; }\n        }\n    }\n'
   '    // DM_VK_IMG_HOLD=1 (live, default 0 = off): while MemAvailable is under'),
  (TEX, '    g_img_keep = env <= 0 ? vktl_keep_set(&in, &cfg) : 0;\n', '    g_img_keep = env <= 0 || lws ? vktl_keep_set(&in, &cfg) : 0;\n'),
 ]),
 # PNL_PACED=1, which the launcher sets with DM_PRESENT_INTERVAL=display for a game whose speed follows its measured frame rate (its game.tsv's fps_decouple): only a build whose code
 # has the gate for that rate is presented so (without it the game would step by its own interval, at up to twice the speed). Its first line and its check of the speed always reach the log
 ('the game keeps its speed at any frame rate (PNL_PACED)', [
  (NVN, '    const char *m = getenv("DM_PRESENT_INTERVAL"); g_display_mode = m ? !strcmp(m, "display") : DM_GAME_PRESENT_DISPLAY;\n',
   '    const char *m = getenv("DM_PRESENT_INTERVAL"); g_display_mode = m ? !strcmp(m, "display") : DM_GAME_PRESENT_DISPLAY;\n'
   '    if (g_display_mode && getenv("PNL_PACED") && !gate_obs_present(OBS_SEAD_RATE)) { g_display_mode = 0; LOG("[RED] full speed at low frame rates: this build of the game lacks the gate for it: build the game again"); }   // PNL\n'),
  (LOCK, '    if (!nlog++) LOGQ(perf, "main: frame rate decoupled', '    if (!nlog++) LOG("main: frame rate decoupled'),
  (LOCK, '        LOGQ(perf, "main: sead rate: ', '        LOG("main: sead rate: '),
 ]),
 # The gate went silent in play and the game ran slow: the watch over it (ci/aw/pnl_sead.h)
 ('the speed gate is watched (PNL_PACED)', [
  (LOCK, 'static _Atomic uint32_t g_presents;', 'static _Atomic uint32_t g_pnl_sr_calls, g_pnl_sr_at; static _Atomic int g_pnl_pin_off;   // PNL (pnl_sead.h): the gate\'s calls, the present of its last one, the pin let go\nstatic _Atomic uint32_t g_presents;'),
  (LOCK, '    if (!g_sead_display || dm_fps_target() != 0) return 0;\n', '    if (!g_sead_display || dm_fps_target() != 0 || atomic_load(&g_pnl_pin_off)) return 0;   // PNL\n'),
  (LOCK, '    sead_rate_gate(r, param, now);\n}\n__attribute__((constructor))',
   '    if (!atomic_fetch_add(&g_pnl_sr_calls, 1) && getenv("PNL_PACED")) { int c = (param >> 10) & 31; int32_t v[2] = {0, 0}; if (c <= 28) rd(r[c], v, sizeof v); LOG("main: speed gate: first called at frame %u, the controller picks from %d to %d", atomic_load(&g_presents), v[0], v[1]); }   // PNL\n'
   '    atomic_store(&g_pnl_sr_at, atomic_load(&g_presents));\n    sead_rate_gate(r, param, now);\n}\n__attribute__((constructor))'),
  (LOCK, 'void dm_fps_lock_tick(void) {\n', '#include <dirent.h>\n#include "pnl_sead.h"   // PNL\nvoid dm_fps_lock_tick(void) {\n'),
  (LOCK, "   // sead_rate's frame count\n", "   // sead_rate's frame count\n    pnl_sead_tick();   // PNL\n"),
 ]),
 # A GPU reset: the game goes on (ci/aw/pnl_gpureset.c), and the log names what the kernel left out: at DM_VK_CRUMBS=1 the CPU notes each part's passes (their first pixel shaders) and
 # dispatches, nothing for the GPU (Alpine 2.0.875)
 ('a GPU reset does not end the game (PNL_RESET_GO_ON)', [
  (VKA, 'int vka_crumbs_level(void);\n', 'int vka_crumbs_level(void);\nvoid vka_crumb_pass(void); void vka_crumb_draw(uint64_t fs); void vka_crumbs_skipped(uint64_t fence);   // PNL\n'),
  (EXEC, 'int vka_crumbs_level(void) {\n',
   '// PNL (Alpine): what each part has in it, kept on the CPU alone, and the pixel shaders of the pass being recorded\n'
   'enum { CNOTE_N = 8192 }; typedef struct { uint64_t key, fs[3]; uint32_t after, draws; uint8_t kind, nfs; } cnote_t;\nstatic cnote_t g_cnote[CNOTE_N]; static uint32_t g_cnote_n;\n'
   'static struct { uint32_t nfs, draws; uint64_t fs[3]; } g_crumb_ps;\nint vka_crumbs_level(void) {\n'),
  (EXEC, 'void vka_crumb(VkCommandBuffer cb, int kind, uint64_t key) {   // outside a render pass (a fill may not be in one)\n',
   'void vka_crumb_pass(void) { g_crumb_ps.nfs = g_crumb_ps.draws = 0; }\n'
   'void vka_crumb_draw(uint64_t fs) {\n    if (vka_crumbs_level() < 1) return;\n    g_crumb_ps.draws++;\n    uint32_t n = g_crumb_ps.nfs < 3 ? g_crumb_ps.nfs : 3;\n'
   '    for (uint32_t i = 0; i < n; i++) if (g_crumb_ps.fs[i] == fs) return;\n    if (n < 3) g_crumb_ps.fs[g_crumb_ps.nfs++] = fs;\n}\n'
   'void vka_crumb(VkCommandBuffer cb, int kind, uint64_t key) {   // outside a render pass (a fill may not be in one)\n'
   '    if (cb && !vka_hung() && vka_crumbs_level() == 1 && (kind == CR_DISPATCH || kind == CR_PASS_END)) {\n'
   '        cnote_t *n = &g_cnote[g_cnote_n++ % CNOTE_N]; *n = (cnote_t){.key = key, .after = g_crumb_id, .kind = (uint8_t)kind};\n'
   '        if (kind == CR_PASS_END) { n->draws = g_crumb_ps.draws; n->nfs = (uint8_t)g_crumb_ps.nfs; memcpy(n->fs, g_crumb_ps.fs, sizeof n->fs); }\n        return;\n    }\n'),
  (EXEC, 'void vka_crumbs_dump(void) {\n',
   'static void crumb_part(uint32_t id) {   // PNL: what was recorded after that crumb and before the next\n'
   '    char b[1400]; size_t o = 0; uint32_t n = 0, end = g_cnote_n, first = end > CNOTE_N - 64 ? end - (CNOTE_N - 64) : 0;\n'
   '    for (uint32_t i = first; i < end; i++) {\n        const cnote_t c = g_cnote[i % CNOTE_N]; if (c.after != id) continue; n++;\n'
   '        if (c.kind == CR_DISPATCH) o += (size_t)snprintf(b + o, sizeof b - o, "%s dispatch %016llx", o ? ";" : "", (unsigned long long)c.key);\n'
   '        else { o += (size_t)snprintf(b + o, sizeof b - o, "%s pass %ux%u, %u draws", o ? ";" : "", (unsigned)(c.key >> 32), (unsigned)c.key, c.draws);\n'
   '               for (uint32_t k = 0; k < 3 && k < c.nfs; k++) o += (size_t)snprintf(b + o, sizeof b - o, " %016llx", (unsigned long long)c.fs[k]); }\n'
   '        if (o > sizeof b - 200) { VRED("GPU hang: after breadcrumb %u:%s", id, b); o = 0; }\n    }\n'
   '    if (o) VRED("GPU hang: after breadcrumb %u:%s", id, b);\n    VRED("GPU hang: %u passes and dispatches after breadcrumb %u, in their order", n, id);\n}\n'
   'void vka_crumbs_skipped(uint64_t fence) {   // PNL (Alpine): a reset gone past: the numbers in the commands the kernel left out never land\n'
   '    if (g_crumb_lv <= 0 || !g_crumb_id) return;\n'
   '    const volatile uint32_t *m = (const volatile uint32_t *)g_crumb_buf.ptr; uint32_t end = g_crumb_id, lo = end > CRUMB_N - 256 ? end - (CRUMB_N - 256) : 1, n = 0, seen = 0;\n'
   '    for (uint32_t i = lo; i <= end; i++) {\n        const crumb_t *c = &g_crumb[i % CRUMB_N]; if (c->fence > fence || c->fence + 12 < fence) continue;\n'
   '        seen++; if (m[i % CRUMB_N] != i && n++ < 8) { crumb_line("never written", i); if (n == 1 && c->kind == CR_PART_END && g_crumb_lv == 1) crumb_part(i - 1); }\n    }\n'
   '    VRED("GPU reset: %u of the %u breadcrumbs of submissions %llu to %llu were never written", n, seen, (unsigned long long)(fence > 12 ? fence - 12 : 0), (unsigned long long)fence);\n}\n'
   'void vka_crumbs_dump(void) {\n'),
  (EXEC, 'if (i >= lo) crumb_line(i == last ? "the last written" : "written", i);\n', 'if (i >= lo) crumb_line(i == last ? "the last written" : "written", i);\n    if (last && g_crumb_lv == 1) crumb_part(last);   // PNL\n'),
  (DRAW, '    R.on = 1; vka_n_rp++; ', '    R.on = 1; vka_n_rp++; vka_crumb_pass(); '),
  (DRAW, "    if (vka_gp_active) vka_gp_note(mesh ? 'm' : 'v', ", "    vka_crumb_draw(sh[1] ? sh[1]->key : 0);   // PNL\n    if (vka_gp_active) vka_gp_note(mesh ? 'm' : 'v', "),
  (CM, 'target_link_libraries(nxhost PRIVATE aw_companion ',
   'if(GAME STREQUAL "0400380020056000")   # PNL (ci/aw/pnl_gpureset.c)\n  target_sources(nxhost PRIVATE ${ROOT}/linux/raiders/pnl_gpureset.c)\nendif()\ntarget_link_libraries(nxhost PRIVATE aw_companion '),
 ]),
 # The companion, for this game's program alone
 ('the companion on the bottom screen', [
  (CM, 'target_link_libraries(nxhost PRIVATE aw_companion ',
   'if(GAME STREQUAL "0400380020056000")   # PNL: Splatoon Raiders\' companion (ci/aw/pnl_raiders.cpp), its reader of the game\'s record and of its files\n'
   '  add_library(pnl_raiders STATIC ${ROOT}/linux/raiders/pnl_raiders.cpp)\n'
   '  target_include_directories(pnl_raiders PRIVATE ${ROOT}/linux/raiders ${SHIM} ${TP}/astc)\n'
   '  target_compile_features(pnl_raiders PRIVATE cxx_std_20)\n  target_compile_options(pnl_raiders PRIVATE -O2 -fvisibility=hidden)\n'
   '  target_sources(nxhost PRIVATE ${ROOT}/linux/raiders/pnl_raiders_rom.c ${ROOT}/linux/raiders/spl_companion.c)\n'
   '  target_compile_definitions(nxhost PRIVATE PNL_RAIDERS=1)\n  target_link_libraries(nxhost PRIVATE pnl_raiders)\nendif()\ntarget_link_libraries(nxhost PRIVATE aw_companion '),
 ]),
]
src = {}
def get(f):
    if f not in src: src[f] = open(f'{C}/{f}', encoding='utf-8').read()
    return src[f]
red = 0
for name, edits in GROUPS:
    if edits[0][2] in get(edits[0][0]): print(f'Raiders: {name} (already)'); continue
    new = {}
    for f, a, b in edits:
        s = new.get(f, get(f))
        if s.count(a) != 1: print(f'[RED] Raiders: {name}: left out ({f}: {s.count(a)} places for {a.strip()[:90]!r})'); red = 1; break
        new[f] = s.replace(a, b)
    else:
        src.update(new); print(f'Raiders: {name}')
for f, s in src.items(): open(f'{C}/{f}', 'w', encoding='utf-8').write(s)
here = f'{H}/ci/aw/'
shutil.copy(here + 'pnl_dsplanes.h', f'{C}/{G}pnl_dsplanes.h')
shutil.copy(here + 'pnl_sead.h', f'{C}/dm/host/pnl_sead.h')
os.makedirs(f'{C}/linux/raiders', exist_ok=True)
for f in ('pnl_raiders.cpp', 'pnl_raiders_data.hpp', 'pnl_raiders_draw.hpp', 'pnl_raiders_rom.c', 'spl_companion.c', 'pnl_gpureset.c'): shutil.copy(here + f, f'{C}/linux/raiders/{f}')
sys.exit(red)
