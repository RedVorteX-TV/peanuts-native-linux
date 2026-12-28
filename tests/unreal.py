"""A game with Unreal shader archives and no pc_build.tsv (what only a build kit brings: Spyro Reignited Trilogy) builds here: python3 tests/unreal.py <engine source folder> <builder folder>
Made-up games: zlib shaders in a version 1 archive (version 7 pak, Unreal 4.20) and a version 2 archive (version 9 pak). The build's own check lets them through, the split
finds every shader of the profile, a shader more does no harm and a shader less stops the build."""
import contextlib, hashlib, io, os, shutil, struct, sys, tempfile, types, zlib
from pathlib import Path

src = Path(sys.argv[1]).resolve(); sys.path[:0] = [str(src / 'peanuts/scripts'), str(src / 'scripts'), str(src / 'dm/tools'), str(Path(sys.argv[2]).resolve())]
import pack_android as pa, peanuts_build as pb
TID = '0100AAAA0000A000'; MAIN = hashlib.sha256(b'main').digest()


def record(n):   # a compute shader as Unreal keeps it: LSLG
    code = struct.pack('<I', 0x12345679) + bytes(0x2c) + struct.pack('<4Q', n + 1, 2, 3, 4)
    ctl = bytearray(0x880); struct.pack_into('<I', ctl, 0, 0x98761234); struct.pack_into('<I', ctl, 0x20, 0x880); struct.pack_into('<I', ctl, 0x704, len(code)); struct.pack_into('<3I', ctl, 0x748, 8, 8, 1)
    return b'LSLGSC' + bytes(26) + struct.pack('<I', len(code)) + code + struct.pack('<I', len(ctl)) + bytes(ctl) + bytes(24)


def archive(recs, version):
    head, ents, code = b'', b'', b''
    for r in recs:
        d = zlib.compress(r) if version == 1 else r; h = hashlib.sha1(r).digest(); e = struct.pack('<QIIB', len(code), len(d), len(r), 5); code += d
        if version == 1: ents += h + e
        else: head += h; ents += e
    n = struct.pack('<I', len(recs))
    return struct.pack('<I', 1) + n + ents + code if version == 1 else struct.pack('<II', 2, 0) + n + head + struct.pack('<I', 0) + n + ents + struct.pack('<II', 0, 0) + code


def pak(files, version):   # version 7 or 9, zlib blocks
    fstr = lambda s: struct.pack('<i', len(s) + 1) + s.encode() + b'\0'
    body, index = b'', fstr('../../../') + struct.pack('<i', len(files))
    for name, raw in files.items():
        parts = [zlib.compress(raw[i:i + 0x10000]) for i in range(0, len(raw), 0x10000)]; at, blocks = 57 + 16 * len(parts), b''
        for p in parts: blocks += struct.pack('<qq', at, at + len(p)); at += len(p)
        data = b''.join(parts); tail = hashlib.sha1(data).digest() + struct.pack('<i', len(parts)) + blocks + struct.pack('<BI', 0, 0x10000)
        index += fstr(name) + struct.pack('<qqqi', len(body), len(data), len(raw), 1) + tail; body += struct.pack('<qqqi', 0, len(data), len(raw), 1) + tail + data
    return body + index + (bytes(16) if version == 9 else b'') + struct.pack('<BIIQQ', 0, 0x5A6F12E1, version, len(body), len(index)) + hashlib.sha1(index).digest() + (b'\0' + b'Zlib'.ljust(160, b'\0') if version == 9 else b'')


def nso():
    seg = [b'\1' * 0x1000] * 3; h = bytearray(0x100); h[:4] = b'NSO0'; at = 0x100
    for i, s in enumerate(seg): struct.pack_into('<3I', h, 0x10 + 0x10 * i, at, 0x1000 * i, len(s)); struct.pack_into('<I', h, 0x60 + 4 * i, len(s)); at += len(s)
    h[0x40:0x60] = MAIN; return bytes(h) + b''.join(seg)


pb.build_unoodle = lambda: (Path('/bin/false'), ''); pb.build_nxaes = lambda: (Path('/'), '')   # these archives need neither (nothing here is Oodle or encrypted)
for version, pv in ((1, 7), (2, 9)):
    with tempfile.TemporaryDirectory(prefix='unreal test ') as t:
        t = Path(t); prof = t / 'eng/dm/games' / TID; prof.mkdir(parents=True); pb.REPO = t / 'eng'; os.environ.update(DM_GAMES_DIR=str(prof.parent), DM_GAME=TID)
        ar = lambda k: {f'Falcon/Content/ShaderArchive-{n}-GLSL_SWITCH.ushaderbytecode': archive([record(i) for i in r], version) for n, r in (('Global', range(5)), ('Falcon', range(5, k)))}
        rom, exe = t / 'v/romfs/Falcon/Content/Paks', t / 'v/exefs'; rom.mkdir(parents=True); exe.mkdir()
        (exe / 'main').write_bytes(nso()); (rom / 'pakchunk0-Switch.pak').write_bytes(pak({'Falcon/a.uasset': b'x' * 200000, **ar(40)}, pv))
        (prof / 'game.tsv').write_text(f'title_id\t{TID}\nprogram_id\t{TID}\nname\tT\nbuild\tv65536\t1.01\tmain={MAIN.hex()[:32]}\nmodules\tmain\nshader_versions\tv65536\nshader_groups\tShaderArchive-Global-=global ShaderArchive-=game\nshader_note\tT\n')
        g = types.SimpleNamespace(id=TID, dir=prof, get=lambda k, d='': d, table=lambda n: str(prof / n)); a = types.SimpleNamespace(shader_python=None, pack_ver=65536, dlc_count=0)
        row = 'cs_game.bin\t0\tcompute\t0123456789abcdef\t/ue_shaders/ShaderArchive-Falcon-GLSL_SWITCH.ushaderbytecode#UE0\n'; (prof / 'shader_map.tsv').write_text(row)

        def build(name):
            env = pb.pc_decode(TID, 'T'); pb.check_device_steps(TID, 'T', env)   # exits when the build refuses the game
            assert 'DM_UE_DECODE' in env, env
            env['DM_UE_DECODE'] = str(t / f'{name}-ue'); os.environ.update(env); d = t / name; d.mkdir(); o = io.StringIO()
            try:
                with contextlib.redirect_stdout(o): pa.split_shaders(a, g, t / 'v', d / 'pkg')
            finally: [os.environ.pop(k, None) for k in env]
            return pa.map_keys(d / 'shader_map.tsv'), d

        # the profile's tables, made by the split itself (as a kit's are)
        real = pa.map_keys; pa.map_keys = lambda p: {'x'} & set() if Path(p) == prof / 'shader_map.tsv' else real(p)
        os.environ['PNL_NEW_PROFILE'] = '1'; keys, d = build('first'); os.environ.pop('PNL_NEW_PROFILE'); pa.map_keys = real
        assert len(keys) == 40, len(keys)
        for f in ('shader_map.tsv', 'shader_facts.tsv', 'shader_pairs.tsv'): shutil.copy(d / f, prof / f)
        assert build('again')[0] == keys
        (rom / 'pakchunk0-Switch.pak').write_bytes(pak(ar(42), pv)); assert len(build('more')[0]) == 42
        (rom / 'pakchunk0-Switch.pak').write_bytes(pak(ar(30), pv))
        try: build('less'); raise SystemExit('a build without 10 of the shaders went on')
        except pa.Error as e: assert '10 of' in str(e), e
        old, pb.pnl_auto_decode = pb.pnl_auto_decode, lambda app: False   # what the check did before: the game refused
        try: build('before'); raise SystemExit('not refused')
        except (SystemExit, Exception) as e: assert 'not refused' not in str(e) and not (t / 'before').exists(), e
        pb.pnl_auto_decode = old
        # a game that only a kit brought, with its shaders elsewhere: the worker goes along; the app's own profiles without the file stay as they were
        (prof / 'shader_map.tsv').write_text(row.replace('/ue_shaders/', '/x/')); k = t / 'eng/pnl-kit-base'; k.mkdir(); assert pb.pc_decode(TID) == {}
        (k / f'{TID}.kit').write_text('x'); assert 'DM_OODLE_OOZ' in pb.pc_decode(TID); (k / TID).mkdir(); assert pb.pc_decode(TID) == {}
    print(f'version {version}: ok', flush=True)
print('unreal: ok')
