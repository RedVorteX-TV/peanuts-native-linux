#!/usr/bin/env python3
"""dlc-names.tsv for the launcher: title ID and name of every DLC titledb's US list knows (dlc_names.py <US.en.json> <out.tsv>)."""
import json, re, sys
src, out = sys.argv[1:]
with open(src, encoding='utf-8') as f: d = json.load(f)
rows = {}
for v in d.values():
    t, n = (v or {}).get('id') or '', (v or {}).get('name') or ''
    t, n = t.upper(), ' '.join(n.split())
    if re.fullmatch(r'0100[0-9A-F]{12}', t) and int(t, 16) & 0x1000 and n: rows[t] = n   # an add-on's ID: its game's, with this bit set
if len(rows) < 5000: sys.exit(f'only {len(rows)} DLC names in {src}: not the list this was written for')
with open(out, 'w', encoding='utf-8') as f: f.writelines(f'{t}\t{n}\n' for t, n in sorted(rows.items()))
print(f'dlc names: {len(rows)}')
