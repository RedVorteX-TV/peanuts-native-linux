#!/usr/bin/env python3
"""Asterwake's packer (scripts/pack_android.py): a Switch 2 profile without shader tables takes this dump's, as Cherry Native's Prepare does (PackService.adoptSplitTables).

The Switch 2 profiles this port takes from Cherry Native (ci/s2_cherry.txt, nxnative's newer profiles) carry no shader_map.tsv: nxnative makes the tables from each
dump. The split of such a profile scans every file of the game; its tables then become the profile's (shader_map.tsv, shader_facts.tsv, shader_pairs.tsv,
pso_pairs.tsv), so vk_android_build.py reads them as it reads a committed map. A profile with its own map is left as it is. Idempotent; a pack_android.py
without the places this patch knows is left alone, with a line."""
import sys
from pathlib import Path

p = Path(sys.argv[1]) / 'scripts' / 'pack_android.py'
s = p.read_text()
if 'PNL adopt tables' in s: print('pack_android.py: profiles without shader tables take the split\'s (already)'); sys.exit(0)
a = "    if not map_keys(tmp / 'shader_map.tsv') and not no_nvn_shaders(g): raise Error(empty_split(g, rd, tmp))   # no shader read is a failure, not an empty library\n"
b = ("        if not pkg.is_dir() or (generated and not g.table('split.tsv').is_file()): split_shaders(")
if s.count(a) != 1 or s.count(b) != 1:
    print('pack_android.py: not the file the adopt-tables patch knows: left as it is'); sys.exit(0)
s = s.replace(a, a +
    "    if not generated and not (g.dir / 'shader_map.tsv').is_file():   # PNL adopt tables: a profile without shader tables (Cherry Native's nxnative profiles) takes this dump's\n"
    "        for f in ('shader_map.tsv', 'shader_facts.tsv', 'shader_pairs.tsv', 'pso_pairs.tsv'):\n"
    "            if (tmp / f).is_file(): shutil.copyfile(tmp / f, g.dir / f)\n"
    "        print(f'shaders: the profile {g.id} has no shader tables: this dump\\'s split tables are taken as its own', flush=True)\n")
s = s.replace(b, "        if not pkg.is_dir() or (not generated and not (g.dir / 'shader_map.tsv').is_file()) or (generated and not g.table('split.tsv').is_file()): split_shaders(")
p.write_text(s)
print('pack_android.py: profiles without shader tables take the split\'s')
