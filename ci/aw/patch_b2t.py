#!/usr/bin/env python3
"""Asterwake's Vulkan layer: buffer -> texture copies mirrored into the texture's block-linear storage, as the Peanuts engine does (its DM_VK_B2T_MIRROR).

On the Switch a copy into a texture writes the texture's storage. Asterwake writes only its Vulkan image, so a texture the game later makes over the same storage, or
reads from it, gets what was there before: DRAGON BALL XENOVERSE 2 on Asterwake drew parts of its HUD and scenery black or not at all (on Peanuts, the same copies
unmirrored garbled its text and pictures). The mirror is ci/aw/b2t_mirror.inc (Peanuts' vka_tex_b2t_mirror and its compute shader, vka_block_linear_spv.h), off unless
DM_VK_B2T_MIRROR=1, which the launcher sets per game. Idempotent; a tree it does not know is left alone, with a line. argv: <Asterwake tree> <this folder>"""
import shutil, sys
from pathlib import Path

root, here = Path(sys.argv[1]), Path(sys.argv[2])
vk = root / 'dm/gfx/vk_android'
tex, exe, hdr = vk / 'vka_tex.c', vk / 'vka_exec.c', vk / 'vka.h'
ts, es, hs = tex.read_text(), exe.read_text(), hdr.read_text()
if 'vka_tex_b2t_mirror' in ts: print('Asterwake: buffer -> texture mirror (already)'); sys.exit(0)

lv_old = '    if (!vka_img_lv(im, &lv) || c->r.width <= 0 || c->r.height <= 0) return;\n    size_t row = S.copy_stride'
cp_old = '        vk.vkCmdCopyBufferToImage(g_cb, bounce ? s.buf : b, im->img, VK_IMAGE_LAYOUT_GENERAL, (uint32_t)n, rg); vka_img_written(im, VKA_SUP_COPY);\n'
h_old = 'void vka_tex_gw_opaque(uint64_t dst, uint64_t n);'
end = '\n#endif\n'
if es.count(lv_old) != 1 or es.count(cp_old) != 1 or hs.count(h_old) != 1 or not ts.endswith(end) or 'g_tiled_wb_pipe' in ts:
    print('Asterwake: not the tree the buffer -> texture mirror patch knows: left as it is'); sys.exit(0)

es = es.replace(lv_old, '    unsigned lv_game = lv;   // PNL (ci/aw/patch_b2t.py): the game\'s level, for the storage mirror\n' + lv_old)
es = es.replace(cp_old, cp_old + '        if (!is3d) for (int z = 0; z < nz; z++) if (!vka_tex_b2t_mirror(g_cb, im, c->tex, lv_game, l0 + (unsigned)(c->r.zoffset + z), &c->r, bounce ? s.buf : b, '
                                  '(bounce ? s.off : o) + (VkDeviceSize)z * img, row, row * rows)) break;   // PNL (ci/aw/patch_b2t.py)\n')
hs = hs.replace(h_old, 'int vka_tex_b2t_mirror(VkCommandBuffer cb, const vka_img *im, const tex_t *t, unsigned level, unsigned layer, const NVNcopyRegion *r, VkBuffer sbuf, '
                       'VkDeviceSize soff, size_t row, size_t span);   // PNL (ci/aw/patch_b2t.py)\n' + h_old)
ts = ts[:-len(end)] + '\n' + (here / 'b2t_mirror.inc').read_text() + end
shutil.copy(here / 'vka_block_linear_spv.h', vk / 'vka_block_linear_spv.h')
exe.write_text(es); hdr.write_text(hs); tex.write_text(ts)
print('Asterwake: buffer -> texture copies mirrored into storage where DM_VK_B2T_MIRROR=1')
