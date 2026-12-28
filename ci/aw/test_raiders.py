#!/usr/bin/env python3
"""A made-up game for ci/aw/test_raiders.sh: files in the layouts Splatoon Raiders has (tables, texts, archives, pictures, fonts), every name and picture invented here, and a record of
progress as spl_companion.c writes it.   test_raiders.py <empty folder> <a folder with body.ttf and display.ttf>
With the zstandard module the files are packed as the game's are, some with a dictionary; without it they lie there unpacked, which the reader takes too."""
import math, os, random, struct, sys
OUT, FONTS = sys.argv[1], sys.argv[2]
try: import zstandard
except ImportError: zstandard = None
def rotl(v, k): v &= 0xffffffff; return (v << k | v >> (32 - k)) & 0xffffffff
def h(s):
    b = s.encode(); v = 0; n = len(b) // 4 * 4
    mix = lambda k: rotl(k * 0xCC9E2D51, 15) * 0x1B873593 & 0xffffffff
    for i in range(0, n, 4): v ^= mix(struct.unpack_from('<I', b, i)[0]); v = (rotl(v, 13) * 5 + 0xE6546B64) & 0xffffffff
    if b[n:]: v ^= mix(int.from_bytes(b[n:], 'little'))
    v ^= len(b); v ^= v >> 16; v = v * 0x85EBCA6B & 0xffffffff; v ^= v >> 13; v = v * 0xC2B2AE35 & 0xffffffff; return v ^ v >> 16
class N:   # a name, kept as its number
    def __init__(s, n): s.n = n
class By(dict): pass   # a map whose keys are numbers of names
def byml(root):
    keys, words = set(), set()
    def walk(o):
        if isinstance(o, By): [walk(v) for v in o.values()]
        elif isinstance(o, dict): keys.update(o); [walk(v) for v in o.values()]
        elif isinstance(o, list): [walk(v) for v in o]
        elif isinstance(o, str): words.add(o)
    walk(root); keys, words = sorted(keys), sorted(words); b = bytearray(16)
    def table(l):
        o = len(b); b.extend(struct.pack('<I', 0xC2 | len(l) << 8) + bytes(4 * (len(l) + 1)))
        for i, s in enumerate(l): struct.pack_into('<I', b, o + 4 + 4 * i, len(b) - o); b.extend(s.encode() + b'\0')
        struct.pack_into('<I', b, o + 4 + 4 * len(l), len(b) - o); b.extend(bytes(-len(b) % 4)); return o
    ko, wo = table(keys), table(words)
    def val(o):
        if o is None: return 0xFF, 0
        if isinstance(o, bool): return 0xD0, int(o)
        if isinstance(o, N): return 0xD3, h(o.n)
        if isinstance(o, int): return 0xD1, o & 0xffffffff
        if isinstance(o, float): return 0xD2, struct.unpack('<I', struct.pack('<f', o))[0]
        if isinstance(o, str): return 0xA0, words.index(o)
        return (0x20 if isinstance(o, By) else 0xC1 if isinstance(o, dict) else 0xC0), node(o)
    def node(o):
        items = [(k, *val(v)) for k, v in o.items()] if isinstance(o, dict) else [(0, *val(v)) for v in o]; at = len(b)
        if isinstance(o, By): b.extend(struct.pack('<I', 0x20 | len(o) << 8)); [b.extend(struct.pack('<II', h(k), v)) for k, _, v in items]; b.extend(bytes(t for _, t, _ in items))
        elif isinstance(o, dict): b.extend(struct.pack('<I', 0xC1 | len(o) << 8)); [b.extend(struct.pack('<II', keys.index(k) | t << 24, v)) for k, t, v in sorted(items)]
        else: b.extend(struct.pack('<I', 0xC0 | len(o) << 8) + bytes(t for _, t, _ in items) + bytes(-len(o) % 4)); [b.extend(struct.pack('<I', v)) for _, _, v in items]
        b.extend(bytes(-len(b) % 4)); return at
    r = node(root); struct.pack_into('<2sHIII', b, 0, b'YB', 7, ko, wo, r); return bytes(b)
def msbt(t):
    def u(s):
        o = b''
        for c in s: o += struct.pack('<HHHH', 14, *{'\1': (2, 0, 0), '\2': (3, 1, 0), '\3': (0, 3, 4)}[c]) + (b'\7\0\7\0' if c == '\3' else b'') if c < '\4' else c.encode('utf-16le')
        return o + b'\0\0'
    k = list(t); body = b''.join(bytes([len(x.encode())]) + x.encode() + struct.pack('<I', i) for i, x in enumerate(k)); lbl = struct.pack('<III', 1, len(k), 12) + body; tx = [u(t[x]) for x in k]; o = 4 + 4 * len(k); off = []
    for x in tx: off.append(o); o += len(x)
    txt = struct.pack('<I', len(k)) + b''.join(struct.pack('<I', x) for x in off) + b''.join(tx); r = b'MsgStdBn' + struct.pack('<HHBBHHI10x', 0xFEFF, 0, 1, 3, 2, 0, 0)
    for m, d in ((b'LBL1', lbl), (b'TXT2', txt)): r += m + struct.pack('<I8x', len(d)) + d; r += b'\xab' * (-len(r) % 16)
    return r
def sarc(f):
    names, data, fat = b'', b'', b''
    for k, v in f.items(): data += bytes(-len(data) % 256); fat += struct.pack('<IIII', h(k), 0x01000000 | len(names) // 4, len(data), len(data) + len(v)); data += v; names += k.encode() + b'\0'; names += bytes(-len(names) % 4)
    head = 0x14 + 12 + len(fat) + 8 + len(names); at = head + -head % 256
    return struct.pack('<4sHHIII', b'SARC', 0x14, 0xFEFF, at + len(data), at, 0x100) + b'SFAT' + struct.pack('<HHI', 12, len(f), 0x65) + fat + b'SFNT' + struct.pack('<HH', 8, 0) + names + bytes(at - head) + data
def tile(lin, row, rows, th):   # rows into the block-linear order
    wide, tall = (row + 63) // 64, 8 << th; o = bytearray(wide * 64 * ((rows + tall - 1) // tall) * tall); X, Y = (0, 64, 256, 320), (0, 16, 32, 48, 128, 144, 160, 176)
    for y in range(rows):
        base = y // tall * wide * (512 << th) + y % tall // 8 * 512
        for x in range(0, row, 16): p = base + x // 64 * (512 << th) + Y[y & 7] + X[x // 16 & 3]; s = lin[y * row + x:y * row + min(x + 16, row)]; o[p:p + len(s)] = s
    return bytes(o)
def bntx(pics):   # {name: (w, h, kind, f(u, v) -> r, g, b, a of 0 to 1)}: "astc" in blocks of one colour, "bc4" its alpha
    b = bytearray(0x400 + 0x200 * len(pics)); b[:4] = b'BNTX'; struct.pack_into('<IQ', b, 0x24, len(pics), 0x40)
    for i, (n, (w, hh, kind, f)) in enumerate(pics.items()):
        o = 0x200 + 0x200 * i; struct.pack_into('<Q', b, 0x40 + 8 * i, o); b[o:o + 4] = b'BRTI'; cols, rows = (w + 3) // 4, (hh + 3) // 4; lin = bytearray()
        for y in range(rows):
            for x in range(cols):
                c = [min(1, max(0, q)) for q in f((x + .5) / cols, (y + .5) / rows)]
                lin += struct.pack('<Q4H', 0xFFFFFFFFFFFFFDFC, *(int(q * 65535) for q in c)) if kind == 'astc' else bytes([int(c[3] * 255)] * 2 + [0] * 6)
        th = next(t for t in range(5, -1, -1) if t == 0 or rows > (4 << t)); th = min(th, 4); struct.pack_into('<H', b, o + 0x12, 0); struct.pack_into('<I', b, o + 0x1c, 0x2d06 if kind == 'astc' else 0x1d01); struct.pack_into('<II', b, o + 0x24, w, hh); struct.pack_into('<I', b, o + 0x34, th)
        nm = o + 0x100; name = (n + '^q').encode(); struct.pack_into('<H', b, nm, len(name)); b[nm + 2:nm + 2 + len(name)] = name; struct.pack_into('<QQ', b, o + 0x60, nm, 0); struct.pack_into('<Q', b, o + 0x70, o + 0x1c0); b.extend(bytes(-len(b) % 512)); struct.pack_into('<Q', b, o + 0x1c0, len(b)); b.extend(tile(bytes(lin), cols * (16 if kind == 'astc' else 8), rows, th))
    return bytes(b)
files = {}
def put(p, d): files[p] = d
def table(n, l): put(f'RSDB/{n}.Product.110.rstbl.byml.zs', byml(l))

# ---- the made-up game ----
MATS = {'Goo': 'Sticky Goo', 'Horn': 'Bent Horn', 'Scale': 'Glass Scale', 'Mystic': 'Odd Pearl'}
FOES = [('Mudder', 'Mudder', 'Zako', None), ('Puffin', 'Puffin', 'Zako', 'Goo'), ('Lanky', 'Lanky Lampfish', 'Rare', 'Horn'), ('Boiler', 'Old Boiler', 'Rare', 'Scale'), ('Twins', 'The Twins', 'Elite', 'Horn'), ('Shutter', 'Shutterback', 'Rare', 'Goo'), ('BigOne', 'The Big One', 'Boss', None)]
PLACES = [('ph0_01', 'Pebble Landing', 'Ph0', 1), ('ph0_04', 'Low Gate', 'Ph0', 3), ('ph1_isl01', 'Rust Harbour', 'Ph1', 6), ('ph1_land02', 'Humming Crystal Pit', 'Ph1', 8), ('mini01', 'Lampfish Den', 'Ph1', 9), ('ph1_boss', 'The Drowned Theatre', 'Ph1', 12), ('ph2_isl01', 'Kelpwood', 'Ph2', 16), ('ph2_fort', 'Tin Ruins', 'Ph2', 18), ('ph5_fort01', 'x', 'Ph4', 50), ('C_01', 'Tightrope Trial', 'Ph1', 10)]
RELICS = {'AgiJump': ('Longer leaps', 'You jump farther by \1 sec while moving, up to a max of \1.'), 'StrGuard': ('Thicker shell', 'Takes less damage (\1) when standing still.'), 'TecAim': ('Steady hands', 'Shots spread less.'), 'InkMaster': ('Deep tank', 'Holds more ink \1.')}
SCR = {'Scrap_00': 'A torn map', 'Scrap_01': 'Letter from a diver', 'Scrap_02': 'Recipe: kelp soup'}; GAD = {'Drone': ('Buzzer', 'Agility', 1), 'Shield': ('Pot Lid', 'Strength', 1), 'Magnet': ('Big Magnet', 'Technique', 2)}
M = {'Glossary/DungeonName': {k: n for k, n, _, _ in PLACES}, 'Glossary/General': {'EndlessDungeon': 'The Endless Stairs'}, 'Glossary/IslandName': {f'Ph{i}': f'Part {i}' for i in range(5)}, 'Glossary/EnemyName': {k: n for k, n, _, _ in FOES},
     'Glossary/EnemyCategoryName': {'Zako': 'Lesser Salmonids', 'Rare': 'Boss Salmonids', 'Elite': 'Elites', 'Boss': 'Mythics'}, 'Glossary/ItemName_EnemyMaterial': {f'{k}_0{i}': n + (' (rare)' if i else '') for k, n in MATS.items() for i in (0, 1)}, 'Glossary/ItemName_General': {'Coin': 'Shards'},
     'Glossary/ItemName_Relic': {k + '_lv00': 'Relic ' + k for k in RELICS}, 'Glossary/ItemName_Scrapbook': {**SCR, 'Scrap_00_TwoLine': 'A torn\nmap'}, 'Glossary/RelicPower': {k: v[0] for k, v in RELICS.items()}, 'Glossary/WeaponName': {'Shooter': 'Plain Squirter'}, 'Glossary/GadgetName': {k: v[0] for k, v in GAD.items()},
     'Glossary/GadgetPartsType': {'Spring': 'Spring'}, 'Glossary/SystemName': {'Danger_Dry': 'Low water', 'Danger_Hot': 'Boiling', **{f'PlayerStyle_{t}_00': t + ' Tank' for t in ('Agility', 'Strength', 'Technique')}},
     'CommonMsg/Collection/CollectionEnemy': {f'{k}_{w}': t for k, n, _, _ in FOES for w, t in (('Behavior_00', f'・{n} walks in a straight line and does not like corners.\n・It stops <TAG>\3to eat .'), ('Defeat_00', '・Hit the lamp on its back, then jump away before it falls over. It sleeps for a while.\n・Two of them at once? Go for the one that glows .'), ('Habitat_01', '・Likes warm pipes.'), ('Habitat_02', '・Nobody has seen its feet.'))},
     'CommonMsg/Relic/RelicPowerExp': {k + '_lv1': v[1] for k, v in RELICS.items()}, 'CommonMsg/Gadget/GadgetExp': {k: 'Aim with \2 and let go to throw it.' for k in GAD}, 'Glossary/CampShipFeatureName': {'Kitchen': 'Galley', 'Radar': 'Lookout'},
     'LayoutMsg/CampShip_UpgradeCampMenu_00': {'Feature-Ship_000': 'Ship level', 'T_Explain_00-Feature-Ship_000': 'More room below deck.', 'T_Explain_00-Feature-Ship_001': 'A better engine.', 'T_Explain_00-Feature-Kitchen_000': 'Warm food before a raid.', 'T_Explain_00-Feature-Radar_000': 'Sees far.'}, 'LayoutMsg/CampShip_CollectionEnemy_00': {'T_Title_00': 'Habits', 'T_Title_01': 'How to beat it', 'T_Title_02': 'Field notes'}}
put('Mals/USen.Product.110.sarc.zs', sarc({k + '.msbt': msbt(v) for k, v in M.items()}))
foe = {k: f for k, *f in FOES}
table('CoopEnemyInfo', [{'__RowId': f'Work/Gyml/{k}.spl__X.gyml', 'Type': N(k), 'Category': N(c), 'DropMaterial': N(d or 'Invalid')} for k, _, c, d in FOES]); table('GadgetPartsInfo', [{'__RowId': 'Work/Gyml/PartsSpring.spl__P.gyml', 'PartsType': N('Spring')}]); table('CoopGadgetInfo', [{'Type': N(k), 'Style': N(v[1])} for k, v in GAD.items()])
R = lambda **k: {a: N(b) if isinstance(b, str) and a != 'GadgetParts' else b for a, b in k.items()}
who = {'ph0_01': ['Mudder'], 'ph0_04': ['Mudder', 'Puffin'], 'ph1_isl01': ['Mudder', 'Lanky', 'Puffin'], 'ph1_land02': ['Boiler', 'Shutter'], 'mini01': ['Lanky'], 'ph1_boss': ['BigOne'], 'ph2_isl01': ['Twins', 'Boiler', 'Lanky', 'Puffin', 'Shutter'], 'ph2_fort': ['Twins']}
gets = {'ph1_isl01': [R(Relic='AgiJump'), R(Type='Coin', Num=1250), R(EnemyMaterial='Mystic', Num=1), R(GadgetParts='Work/Gyml/PartsSpring.spl__P.gyml')], 'ph1_land02': [R(Relic='StrGuard'), R(WeaponType='Shooter')], 'ph2_isl01': [R(Relic='InkMaster'), R(GadgetType='Magnet')], 'ph1_boss': [R(Type='Coin', Num=900)]}
table('HuntDungeonInfo', [{'__RowId': f'Work/Gyml/{k}.spl__D.gyml', 'Island': N(i), 'Lv': By(Normal=lv, Hard=lv + 20, VeryHard=lv + 40), 'EnemyIcons': [N(e) for e in who.get(k, [])], 'DropScrap': [N(s) for s in {'ph1_isl01': ['Scrap_00', 'Scrap_01'], 'ph2_isl01': ['Scrap_02']}.get(k, [])],
    'DropChallengeMap': ['Work/Gyml/C_01.spl__D.gyml'] if k == 'ph1_isl01' else [], 'ClearReward': gets.get(k, []), 'ClearRewardHard': [R(Relic='TecAim')] if k == 'ph1_isl01' else [], **{'ClearReward' + t: [R(EnemyMaterial='Goo', Num=3)] + ([R(EnemyMaterial='Horn', Num=2)] if t == 'Agility' else []) for t in ('Agility', 'Strength', 'Technique') if k == 'ph1_isl01'}} for k, _, i, lv in PLACES])
table('HuntChallengeDungeonInfo', [{'ChallengeDungeonId': 7, 'Dungeon': 'Work/Gyml/C_01.spl__D.gyml'}])
need = lambda c, *m: {'CoinNum': c, 'EnemyMaterial': [{'Type': N(t), 'Rarity': N(r), 'Num': n} for t, r, n in m]}
put('Pack/SingletonParam.pack.zs', sarc({'Gyml/Singleton/spl__CampSeqParam.spl__CampSeqParam.bgyml': byml({'FeatureReleaseNeedResource': By(Kitchen=need(300, ('Goo', 'Common', 3)), Radar=need(2400, ('Horn', 'Common', 2), ('Scale', 'Rare', 1))), 'ShipLvData': [{}, {'AvailableFeature': [N('Kitchen')]}, {'NeedResource': need(1500, ('Goo', 'Common', 4), ('Horn', 'Common', 1)), 'AvailableFeature': [N('Radar')]}, {'NeedResource': need(9000, ('Mystic', 'Rare', 1)), 'AvailableFeature': []}]}),
    'Gyml/Singleton/spl__GadgetCreateParam.spl__GadgetCreateParam.bgyml': byml({'Elem': By({k: {'CampShipLv': v[2], 'NeedResource': need(400 * (i + 1), ('Horn', 'Common', 1 + i), ('Goo', 'Common', 2)) if i else {}} for i, (k, v) in enumerate(GAD.items())})})}))

# ---- pictures ----
def noise(x, y, s=0): return random.Random(int(x * 97) * 7919 + int(y * 89) * 104729 + s).random()
def torn(u, v): return 1, 1, 1, 1. if min(u, 1 - u) > .008 + .012 * noise(u * 0, v, 3) and min(v, 1 - v) > .02 + .06 * noise(u, 0, 5) else 0.
def corner(cx, cy): return lambda u, v: (1, 1, 1, 1. if (u if cx else 1 - u) < .94 - .05 * noise(0, v) and (v if cy else 1 - v) < .94 - .05 * noise(u, 0) else 0.)
def disc(r, g, b, hole=0): return lambda u, v: (r, g, b, 1. if hole < math.hypot(u - .5, v - .5) < .46 else 0.)
def scene(k): a = random.Random(k); c = [a.random() for _ in range(6)]; return lambda u, v: (c[0] * (1 - v) + c[1] * v, c[2] * (1 - v) + c[3] * v * .8, c[4] * .5 + .5 * (math.sin(u * 9 + c[5] * 6) * .12 + .55 > v), 1.)
def beast(k, white=False):
    a = random.Random(k); c = [.3 + .7 * a.random() for _ in range(3)]; r = .3 + .12 * a.random(); e = .08 + .05 * a.random()
    def f(u, v):
        d = math.hypot(u - .5, (v - .55) * (1 + a.random() * 0)); eye = min(math.hypot(u - .38, v - .45), math.hypot(u - .62, v - .45))
        if eye < e * .5: return .05, .05, .05, 1.
        if eye < e: return 1., 1., 1., 1.
        if d < r: return *c, 1.
        return (1., 1., 1., 1.) if white else (0., 0., 0., 0.)
    return f
P = 'bc4'; A = 'astc'
LAY = {'TabDungeonList_00': {'TabCmn_00': (416, 128, P, torn), 'WorldMapIcon_00': (128, 128, A, disc(.9, .5, .2)), 'ExplorationBot_10': (128, 128, A, beast('bot'))}, 'CmnHeader_00': {'CmnHeaderTab_00': (896, 64, P, torn)}, 'BtnCampShipMenuCollection_00': {'CampBtn_18': (128, 128, A, beast('fish'))}, 'WdmIconReward_00': {'Coin_00': (96, 96, A, disc(.2, .9, .8)), 'WorldMapIcon_17': (128, 128, A, disc(.8, .8, .75, .2))},
    'WdmIconCompass_00': {'Compass_00': (96, 96, A, disc(.75, .6, .3)), 'Compass_01': (96, 96, A, lambda u, v: (.8, .1, .1, 1. if abs(u - .5) < .05 and v < .5 and v > .15 else 0.))}, 'WdmMapPointStage_00': {'MenuBase_00': (992, 480, P, torn), 'PicBase_01': (992, 480, P, torn), 'Screw_00': (64, 64, A, disc(.85, .85, .8)), 'NetTape_01': (352, 128, P, lambda u, v: (1, 1, 1, 1. if int(u * 40) % 2 or int(v * 14) % 2 else .3)), 'PatternCollage_01': (256, 256, P, lambda u, v: (1, 1, 1, 1. if (u + v) * 6 % 1 < .5 else 0.))},
    'BtnWdmDungeonList_00': {'WdmListBase_00': (1088, 128, P, torn), 'WdmListBase_01': (400, 192, P, torn), 'WdmListBase_02': (192, 224, P, torn), 'Check_00': (128, 128, P, lambda u, v: (1, 1, 1, 1. if (u < .42 and abs(v - u - .3) < .09 and u > .1) or (u >= .38 and abs(v - 1.1 + u) < .09 and u < .92) else 0.))}, 'WdmDungeonList_00': {f'WindowCorner_0{i}': (128, 128, P, corner(i & 1, i > 1)) for i in range(4)}, 'CollectionEnemyIcon_00': {'CmnBtnBase_00': (288, 288, P, torn)},
    'CampShip_CollectionEnemyMenu_00': {'CampShipBG_02': (640, 360, A, lambda u, v: (.1 + .05 * noise(u, v), .16 + .1 * (int(u * 8) % 2) * v, .15, 1.))}, 'CampShip_CollectionEnemy_00': {f'EnemyWindow_0{i}': (160, 160, P, corner(i & 1, i > 1)) for i in range(4)}, 'WdmIconScrap_00': {'Scrap_00': (96, 96, A, lambda u, v: (.9, .85, .6, 1. if abs(u - .5) < .3 and abs(v - .5) < .42 else 0.))}, 'CollectionGaugeList_00': {'IconComplete_00': (128, 128, A, disc(.17, .85, .68, .3))},
    'IconRelicPower_00': {f'AffixRelicBase_{k}_00': (128, 128, A, disc(*c)) for k, c in (('CommonRelic', (.6, .6, .6)), ('AgilityRelic', (.3, .6, .9)), ('StrengthRelic', (.9, .4, .3)), ('TechniqueRelic', (.5, .8, .3)), ('LastRelic', (.9, .8, .2)))}}
for k, v in LAY.items(): put(f'Layout/{k}.Nin_Ounce_NVN2.blarc.zs', sarc({'blyt/x.bflyt': b'x' * 40, 'timg/__Combined.bntx': bntx(v)}))
def pic(p, w, hh, f): put(f'UI/Tex/{p}.bntx.zs', bntx({p.split('/')[-1]: (w, hh, A, f)}))
for k, *_ in PLACES: pic(f'Dungeon/{k}_crop', 512, 288, scene(k))
for k, *_ in FOES: pic(f'Enemy/{k}', 128, 128, beast(k)); pic(f'EnemyCollectionS/{k}_Collection', 128, 128, beast(k, True)); pic(f'EnemyCollectionL/{k}_Collection', 384, 384, beast(k, True))
for k in MATS: pic(f'EnemyMaterial/{k}_00', 96, 96, disc(*[random.Random(k + c).random() for c in 'rgb'])); pic(f'EnemyMaterial/{k}_01', 96, 96, disc(*[random.Random(k + c).random() for c in 'gbr'], .15))
for k in RELICS: pic(f'Relic/{k}', 96, 96, disc(1, 1, .9, .25))
for k in GAD: pic(f'Gadget/{k}', 128, 128, beast(k))
pic('Weapon/Shooter', 128, 128, beast('gun'))
def masked(p): b = open(p, 'rb').read(); m = 0x5A31C4E7; w = struct.pack('>II', 0x7F9A0218, len(b)) + b + bytes(-len(b) % 4); return b''.join(struct.pack('>I', x ^ m) for x in struct.unpack(f'>{len(w) // 4}I', w))
put('Font/Font.Nin_Ounce_NVN2.bfarc.zs', sarc({'scft/NinDev-Treasure_00.bfotf': masked(FONTS + '/display.ttf'), 'scft/SpMain.bfotf': masked(FONTS + '/body.ttf')}))
if zstandard:
    dic = zstandard.train_dictionary(16384, [v[i:i + 600] for v in files.values() for i in range(0, min(len(v), 60000), 600)], dict_id=3); files['Pack/ZsDic.pack.zs'] = zstandard.ZstdCompressor().compress(sarc({'pack.zsdic': dic.as_bytes()}))
    for k in files:
        if k != 'Pack/ZsDic.pack.zs': files[k] = zstandard.ZstdCompressor(dict_data=dic if k.startswith(('RSDB', 'Mals', 'Pack')) else None).compress(files[k])
for k, v in files.items(): p = os.path.join(OUT, k); os.makedirs(os.path.dirname(p), exist_ok=True); open(p, 'wb').write(v)

# ---- progress: 0 the first raid done, 1 in Part 1, 2 all of it ----
def record(ship, coins, last, places, relics, scraps, maps, mats, rooms, gads):
    b = b'SPL1' + struct.pack('<iiiiII', 5, coins, 3, ship, h(last), 0) + struct.pack('<I', len(places)) + b''.join(struct.pack('<I4B', h(k), *f) for k, f in places.items())
    for l in (relics, scraps): b += struct.pack('<I', len(l)) + b''.join(struct.pack('<II', h(k), 1) for k in l)
    b += struct.pack('<I', len(maps)) + b''.join(struct.pack('<II', k, 1) for k in maps) + struct.pack('<I', len(mats)) + b''.join(struct.pack('<III', h(k), r, n) for k, r, n in mats)
    for l in (rooms, gads): b += struct.pack('<I', len(l)) + b''.join(struct.pack('<I', h(k)) for k in l)
    return b
yes = (3, 0, 0, 1); new = (0, 0, 0, 1)
for i, r in enumerate((record(1, 118, 'ph0_01', {'ph0_01': yes, 'ph0_04': new}, [], [], [], [('Goo', 0, 1)], [], ['Drone']), record(1, 1640, 'ph1_isl01', {'ph0_01': yes, 'ph0_04': yes, 'ph1_isl01': new, 'ph1_land02': new, 'mini01': new}, [], [], [], [('Goo', 0, 4), ('Horn', 0, 1)], ['Kitchen'], ['Drone']),
    record(1, 2890, 'ph1_land02', {'ph0_01': yes, 'ph0_04': yes, 'ph1_isl01': yes, 'ph1_land02': new, 'mini01': new}, ['AgiJump'], ['Scrap_00'], [7], [('Goo', 0, 7), ('Horn', 0, 3), ('Mystic', 1, 1)], ['Kitchen'], ['Drone']), record(3, 99999, 'ph5_fort01', {k: (3, 3, 0, 1) if k != 'ph1_isl01' else yes for k, *_ in PLACES}, list(RELICS), list(SCR), [7], [('Goo', 0, 70)], ['Kitchen', 'Radar'], list(GAD)))): open(f'{OUT}/progress{i}.bin', 'wb').write(r)
