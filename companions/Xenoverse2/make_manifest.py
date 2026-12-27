#!/usr/bin/env python3
"""Peanuts Native for Linux: writes dualscreen/manifest.json and the per-build data files of DRAGON BALL XENOVERSE 2's companion (run after changing the page)
SPDX-License-Identifier: GPL-3.0-or-later"""
import json, pathlib
HERE = pathlib.Path(__file__).resolve().parent / 'dualscreen'
# the module takes any build; the list is what the runtime wants to see. The newest first known is last (the launcher loads the package as that one on a build not listed)
BUILDS = ['867B51C287259559', '54C53BF518BEF0ED', '0F4992D359C3B6DD', '3549519A39128DBB', '0D0E5AAB66AD6795', 'FFD194436F8D3D2D', 'F89026442C938F06', '5D6D051AEA5D556D', 'B7D0269DEAFF0BAD', 'FF91EEDA841180D5',
          '7C8F736193F9A137', '93D7DE7F4CABC22C', 'D3B3F636A2BF3628', '0AACEE913887BAA0']   # ... 1.26.00, 1.27.00
img = lambda x, y, w, h, src, **k: {'type': 'image', 'rect': [x, y, w, h], 'src': 'module:xv:' + src, **k}
live = lambda x, y, w, h, src, bind='xv.rev', **k: {'type': 'image', 'rect': [x, y, w, h], 'src_format': 'module:xv:' + src + '/%d', 'bind': bind, **k}
tap = lambda x, y, w, h, act, payload=None, **k: {'type': 'rect', 'rect': [x, y, w, h], 'bg': 0, 'color': 0, 'frame': 0, 'on_tap': act, **({} if payload is None else {'payload': str(payload)}), **k}
TABS = ['fighter', 'battle', 'quests', 'roster', 'masters', 'items']
def page(i, *w, scrolls=()):
    return {'id': TABS[i], 'title': TABS[i].title(), 'widgets': [img(0, 0, 1240, 1080, 'bg'), *w, live(0, 100, 1240, 980, 'wait', need_bind='xv.wait') if i > 1 else None, img(0, 0, 1240, 96, f'tabs/{i}'),
            *[tap(16 + 200 * k, 0, 200, 92, 'tab.' + t) for k, t in enumerate(TABS) if k != i]], **({'scrolls': list(scrolls)} if scrolls else {})}
bar = lambda x, y, w, h, bind, src, **k: {'type': 'bar', 'rect': [x, y, w, h], 'bind': bind, 'max': 10000, 'fill_dir': 'right', 'image': 'module:xv:' + src, 'color': 0, 'bg': 0, 'frame': 0, **k}
scroll = lambda id, rect, n, row, gate, reset, **k: {'id': id, 'rect': rect, 'count_bind': n, 'row_h': row, 'bar': '#FFFF8A1E', 'bar_track': '#33FFFFFF', 'bar_w': 6, 'show_bind': gate, 'reset_bind': reset, **k}
fighter = page(0, live(0, 100, 1240, 980, 'hero'), tap(20, 114, 590, 252, 'hero', 1, need_bind='xv.many'), *[tap(648 + 69 * i, 128, 68, 66, 'set', i, need_bind='xv.save') for i in range(8)])
battle = page(1, live(0, 100, 1240, 980, 'battle'), bar(212, 246, 976, 60, 'xv.hp', 'bar/0', need_bind='xv.fight'), bar(212, 342, 976, 48, 'xv.ki', 'bar/1', need_bind='xv.fight'), bar(212, 424, 976, 48, 'xv.st', 'bar/2', need_bind='xv.fight'),
              *[{'type': 'image', 'rect': [1136 - 36 * d, 248, 40, 56], 'src_format': 'module:xv:d/%d', 'bind': f'xv.d{d}', 'need_bind': f'xv.s{d}'} for d in range(8)],
              img(656, 604, 538, 76, 'o/{i}', repeat=6, repeat_bind='xv.others', repeat_dy=80), bar(668, 642, 514, 22, 'xv.o{i}', 'bar/3', repeat=6, repeat_bind='xv.others', repeat_dy=80))
Q = scroll('xv.qs', [28, 186, 1200, 886], 'xv.quests', 114, 'xv.qlist', 'xv.filter')
R = scroll('xv.rs', [26, 112, 1200, 962], 'xv.cast', 166, 'xv.clist', 'xv.ready', cols=4)
M = scroll('xv.ms', [26, 112, 1200, 962], 'xv.masters', 166, 'xv.ready', 'xv.ready', cols=4)
B = scroll('xv.bs', [28, 316, 1200, 756], 'xv.bag', 94, 'xv.ready', 'xv.bagtab')
detail = lambda src, gate: [live(0, 100, 1240, 980, src, need_bind=gate), tap(1020, 120, 200, 84, 'back', 0, need_bind=gate)]
quests = page(2, live(0, 100, 1240, 82, 'qh', need_bind='xv.qlist'), *[tap(28 + 204 * i, 106, 200, 72, 'filter', i, need_bind='xv.qlist') for i in range(3)],
              live(28, 186, 1184, 114, 'q/{i}', need_bind='xv.qlist', repeat=400, repeat_bind='xv.quests', repeat_dy=114, scroll='xv.qs', on_tap='quest', payload='{i}'), *detail('qc', 'xv.qopen'), scrolls=[Q])
roster = page(3, live(26, 112, 292, 162, 'r/{i}', need_bind='xv.clist', repeat=512, repeat_bind='xv.cast', repeat_cols=4, repeat_dx=296, repeat_row_dy=166, scroll='xv.rs', on_tap='chara', payload='{i}'), *detail('rc', 'xv.copen'), scrolls=[R])
masters = page(4, live(26, 112, 292, 162, 'm/{i}', repeat=33, repeat_bind='xv.masters', repeat_cols=4, repeat_dx=296, repeat_row_dy=166, scroll='xv.ms'), scrolls=[M])
items = page(5, live(0, 100, 1240, 212, 'bh', need_bind='xv.ready'), *[tap(30 + 238 * (i % 5), 108 + 66 * (i // 5), 230, 64, 'bag', i, need_bind='xv.ready') for i in range(13)],
             live(28, 316, 1184, 96, 'b/{i}', repeat=1024, repeat_bind='xv.bag', repeat_dy=94, scroll='xv.bs'), scrolls=[B])
pages = [fighter, battle, quests, roster, masters, items]
for p in pages: p['widgets'] = [w for w in p['widgets'] if w]
module = lambda a: {'kind': 'module', 'action': a, 'argument': '$payload'}
man = {'format': 1, 'title_id': '010078D000F88000', 'name': 'DRAGON BALL XENOVERSE 2', 'version': '1.2.1', 'min_runtime': 22, 'requires_module': True,
       '_about': "Peanuts Native for Linux: names, quests, portraits and texts are read from the player's own game files, fighters from the player's own save. Made by make_manifest.py.",
       'module': {'abi': 1, 'build_ids': BUILDS}, 'canvas_w': 1240, 'canvas_h': 1080, 'background': '#FF0A0F22', 'nav': False, 'haptics': {'enabled': True, 'respect_system': True, 'tap': 'click', 'refused': 'off'},
       'derived': [{'name': 'xv.qlist', 'expr': 'xv.ready > 0 && xv.qopen < 1'}, {'name': 'xv.clist', 'expr': 'xv.ready > 0 && xv.copen < 1'}],
       'page_binds': [{'point': 'xv.fight', 'equals': 1, 'when_equal': {'page': 'battle', 'transition': 'fade', 'duration_ms': 200}}],
       'actions': {**{'tab.' + t: {'kind': 'page', 'page': t, 'transition': 'fade', 'duration_ms': 120} for t in TABS}, **{a: module(a) for a in ('hero', 'set', 'filter', 'quest', 'chara', 'bag', 'back')}}, 'pages': pages}
HERE.mkdir(exist_ok=True); (HERE / 'manifest.json').write_text(json.dumps(man, indent=1) + '\n', encoding='utf-8')
for b in BUILDS: (HERE / f'{b}.json').write_text('{\n "points": {}\n}\n', encoding='utf-8')
