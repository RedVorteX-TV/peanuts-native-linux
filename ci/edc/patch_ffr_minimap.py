#!/usr/bin/env python3
# Peanuts Native for Linux: FINAL FANTASY RESONANCE's companion stops pressing the minimap switch (RS) where the presses do not take.
# Seen on the Thor, 2026-12-17 (video and log a66a5af1): in the Shipyard the game's minimap and its button hints faded in and out
# every second or two until the party left the area: the companion pressed RS every 1.5 s to bring the minimap back to the state it
# expected, and the state it read never came to match. Now two presses in a row that do not take end it for that map (two presses
# leave the game as it was); a new map or a tap on the switch starts over. Every press that takes works as before.
#   patch_ffr_minimap.py <eden-duo-companions checkout>
# SPDX-License-Identifier: GPL-3.0-or-later
import os, sys

p = os.path.join(sys.argv[1], 'native/modules/ffr_minimap.h')
if not os.path.isfile(p): print('ffr_minimap.h: not in this companions commit, left alone'); sys.exit(0)
s = open(p, encoding='utf-8').read()
if 'stuck_map' in s: print('ffr_minimap.h: already patched'); sys.exit(0)
E = [
    ('    int map_id = -1;\n',
     '    int map_id = -1;\n    int misses = 0, stuck_map = -1;  // Peanuts Native for Linux: automatic presses in a row that did not take; the map they were given up on\n'),
    ('        pending = hidden != want_hidden;\n        tapped = pending;\n',
     '        pending = hidden != want_hidden;\n        tapped = pending;\n        misses = 0, stuck_map = -1;\n'),
    ('            arrival_ms = now;\n        } else if (resumed && !pending && collapsed != want_hidden) {\n',
     '            arrival_ms = now;\n            misses = 0, stuck_map = -1;\n        } else if (resumed && !pending && collapsed != want_hidden && map_id != stuck_map) {\n'),
    ('        if (pending && (expired || (field && hidden == want_hidden))) pending = false;\n',
     '        if (pending && (expired || (field && hidden == want_hidden))) pending = false, misses = 0;\n'),
    ('        if (!field || !button_free || now - pressed_ms <= pace) return false;\n        pressed_ms = now;\n',
     '        if (!field || !button_free || now - pressed_ms <= pace) return false;\n'
     '        if (!tapped && misses >= 2) {  // two presses that did not take: the game stays as it is on this map\n'
     '            pending = false, stuck_map = map_id, misses = 0, want_hidden = hidden;\n'
     '            if (mode != Auto) mode = hidden ? Zone : Shown;\n'
     '            return false;\n'
     '        }\n'
     '        if (!tapped) ++misses;\n'
     '        pressed_ms = now;\n'),
]
for old, new in E:
    if s.count(old) != 1: print('ffr_minimap.h: the companion changed (%r not there once): left alone' % old[:50]); sys.exit(0)
    s = s.replace(old, new)
open(p, 'w', encoding='utf-8').write(s)
print('ffr_minimap.h: automatic minimap presses that do not take stop after two')
