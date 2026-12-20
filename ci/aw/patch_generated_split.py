#!/usr/bin/env python3
"""Asterwake's packer (scripts/pack_android.py): a game with no profile of its own reaches its shader split.

A profile the packer makes from the game files (android_profile.discover, profile_guess.write_provisional) starts with empty shader tables (EMPTY_TABLES), which the
split fills. pack_shaders checked the map (require_shaders) before the split ran, so every such game stopped with "has no shader in its shader_map.tsv" without its
files being read (DRAGON BALL XENOVERSE 2 on Asterwake, 2026-12-17). The check is left out for a generated profile not split yet (no split.tsv): the split that
follows stops on its own when it reads no shader (empty_split), and reads the shaders the host saved in play (DM_NVN_SHDUMP_DIR, shader_split.py nvn_dumps).
Idempotent; a pack_android.py without the line this patch knows is left alone, with a line."""
import sys
from pathlib import Path

p = Path(sys.argv[1]) / 'scripts' / 'pack_android.py'
s = p.read_text()
if 'PNL generated split' in s: print('pack_android.py: a generated profile reaches its split (already)'); sys.exit(0)
a = "    require_shaders(g)   # an empty map without the profile's word for it is no library to pack\n"
if s.count(a) != 1 or s.count('def pack_shaders(a, g, work, out, vdir, parts=None, aoc=(), generated=False):') != 1:
    print('pack_android.py: not the file the generated-split patch knows: left as it is'); sys.exit(0)
s = s.replace(a, "    if not (generated and not g.table('split.tsv').is_file()): require_shaders(g)   # PNL generated split: a generated profile not split yet has empty tables until its split\n")
p.write_text(s)
print('pack_android.py: a generated profile reaches its split')
