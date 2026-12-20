#!/usr/bin/env python3
"""Asterwake's Vulkan layer (dm/gfx/vk_android/vka_tex.c): a sampler table of up to 32,768 IDs, as Peanuts' (its PEANUTS(upstream-candidate) DM_VK_SAMP_SLOTS).

Asterwake caps the bindless sampler table at 4,096. A game with more than one sampler pool numbers the later pools past the first one's range (nvn_dpool.h), and
every sampler there was left unwritten ("[RED] vk: sampler ID 4864 beyond the table (4096)": DRAGON BALL XENOVERSE 2's textures that use them did not draw). The
table holds 4096 * 8 IDs, capped by the device's limits as before; DM_VK_SAMP_SLOTS=4096 is the old table. Idempotent; a vka_tex.c without the line is left alone, with a line."""
import sys
from pathlib import Path

p = Path(sys.argv[1]) / 'dm/gfx/vk_android/vka_tex.c'; s = p.read_text()
a = 'g_nsamp_slots = MIN(4096u, HEAD('
if 'DM_VK_SAMP_SLOTS' in s: print('vka_tex.c: the sampler table holds 32,768 IDs (already)'); sys.exit(0)
if s.count(a) != 1: print('vka_tex.c: not the file the sampler-table patch knows: left as it is'); sys.exit(0)
p.write_text(s.replace(a, 'g_nsamp_slots = MIN((uint32_t)VKA_ENV("DM_VK_SAMP_SLOTS", 4096 * 8), HEAD('))   # (PNL: ci/aw/patch_samplers.py)
print('vka_tex.c: the sampler table holds 32,768 IDs')
