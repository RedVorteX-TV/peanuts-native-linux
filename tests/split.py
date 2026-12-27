"""Try it anyway searches the game's shaders once a build: python3 tests/split.py <engine source folder> <builder folder>
A small made-up game (.nup with an update and an add-on) goes through pnl_tool.py new-profile and pack_android.py split_shaders, with the kept search and without: the same
package and tables; and every change of the files between the two searches again."""
import contextlib, io, os, shutil, struct, subprocess, sys, tempfile, types
from pathlib import Path

src, builder = Path(sys.argv[1]).resolve(), Path(sys.argv[2]).resolve()
TID, AOC = '0100AAAA0000A000', '0100AAAA0000B001'


def shader(n):   # a compute shader as the console's compiler writes it
    code = struct.pack('<I', 0x12345679) + bytes(0x2c) + struct.pack('<4Q', n + 1, 2, 3, 4)
    ctl = bytearray(0x880); struct.pack_into('<I', ctl, 0, 0x98761234); struct.pack_into('<I', ctl, 0x20, 0x880); struct.pack_into('<I', ctl, 0x704, len(code)); struct.pack_into('<3I', ctl, 0x748, 8, 8, 1)
    out = bytearray(0x200) + ctl + code; struct.pack_into('<I', out, 0, 0x19866891); struct.pack_into('<I', out, 0x44, len(out)); return bytes(out)


def nso(fill):
    seg = [bytes([fill]) * 0x1000] * 3; h = bytearray(0x100); h[:4] = b'NSO0'; at = 0x100
    for i, s in enumerate(seg): struct.pack_into('<3I', h, 0x10 + 0x10 * i, at, 0x1000 * i, len(s)); struct.pack_into('<I', h, 0x60 + 4 * i, len(s)); at += len(s)
    h[0x40:0x60] = bytes([fill]) * 32; return bytes(h) + b''.join(seg)


def tree(d): return {str(f.relative_to(d)): f.read_bytes() for f in sorted(d.rglob('*')) if f.is_file() and f.name != 'shader_files.tsv'}


with tempfile.TemporaryDirectory(prefix='split test ') as t:
    t = Path(t); eng = t / 'engine'; eng.mkdir()
    for d in ('dm', 'peanuts'): (eng / d).symlink_to(src / d)
    shutil.copytree(src / 'scripts', eng / 'scripts')
    for f in builder.glob('pnl_*.py'): shutil.copy(f, eng)
    npdm = bytearray(0x400); npdm[:4] = b'META'; npdm[12] = 1; struct.pack_into('<II', npdm, 0x70, 0x100, 0x40); npdm[0x100:0x104] = b'ACI0'; struct.pack_into('<Q', npdm, 0x110, int(TID, 16))
    for v, n in (('base', 0), ('updates/65536', 20)):
        b = t / 'dump' / v; (b / 'exefs').mkdir(parents=True); (b / 'romfs').mkdir(); (b / 'exefs/main').write_bytes(nso(n + 1)); (b / 'exefs/main.npdm').write_bytes(npdm)
        for i in range(12): (b / f'romfs/s{i}.bin').write_bytes(b''.join(shader(n + i * 3 + k) for k in range(3)))
    a = t / 'dump/dlc' / AOC / '0/romfs'; a.mkdir(parents=True); (a / 'x.bin').write_bytes(shader(500))
    nup, prof, tables = t / 'T.nup', t / 'profiles', None

    def pack():
        r = subprocess.run([sys.executable, str(eng / 'dm/tools/nup_pack.py'), str(t / 'dump'), str(nup), '--raw'], capture_output=True, text=True); assert nup.is_file(), r.stdout + r.stderr
    pack(); os.environ.update(DM_GAMES_DIR=str(prof), DM_GAME=TID)
    (prof / TID).mkdir(parents=True); GT = f'# Peanuts Native for Linux (Try it anyway)\ntitle_id\t{TID}\nprogram_id\t{TID}\nname\tT\nbuild\tv65536\tv65536\tmain={"15" * 16}\nmodules\tmain\nshader_note\tT\n'

    def first(**env):
        r = subprocess.run([sys.executable, str(eng / 'pnl_tool.py'), 'new-profile', str(nup), TID, str(prof)], capture_output=True, text=True, env=dict(os.environ, **env))
        return r.returncode, r.stdout + r.stderr
    (prof / TID / 'game.tsv').write_text(GT)
    rc, log = first(); assert rc == 0, log[-3000:]
    keep = prof / (TID + '.split'); assert (keep / 'key.json').is_file() and '37 shaders in the profile' in log, log[-3000:]
    if '--log' in sys.argv: print(log)
    sys.path[:0] = [str(eng / 'scripts'), str(eng / 'dm/tools')]; import pack_android as pa, pack_dump
    app, vers, dlc = pack_dump.scan(nup); parts = (pack_dump.version_part(nup, vers, 65536, 'romfs'), pack_dump.version_part(nup, vers, 65536, 'exefs'))
    g = types.SimpleNamespace(id=TID, dir=prof / TID, get=lambda *a: '', table=lambda n: str(prof / TID / n)); a = types.SimpleNamespace(shader_python=None, pack_ver=65536)
    runs = []; real = subprocess.run
    def run(argv, **k): runs.append(argv) if 'shader_split.py' in str(argv) else None; return real(argv, **k)
    pa.subprocess.run = run
    for f in ('may_lack', 'other_version_keys'): setattr(pa, f, lambda *a: set())

    def second(where, nros=None):
        runs.clear(); d = t / where; shutil.rmtree(d, ignore_errors=True); d.mkdir(); o = io.StringIO()
        with contextlib.redirect_stdout(o): pa.split_shaders(a, g, t / 'v', d / 'pkg', parts, pa.indexed_aoc(dlc, app), nros)
        return tree(d), len(runs), o.getvalue()
    save = t / 'save'; shutil.copytree(keep, save)
    def put(): shutil.rmtree(keep, ignore_errors=True); shutil.copytree(save, keep)
    one, n, o = second('one'); assert n == 0 and 'not searched twice' in o and not keep.exists(), (n, o)
    two, n, o = second('two'); assert n == 1, o
    assert one == two and len(pa.map_keys(t / 'one/shader_map.tsv')) == 37 and len(one['pkg/cs_other.bin']) >= 37 * 0x20, (sorted(one), sorted(set(one) ^ set(two)), [k for k in one if one[k] != two.get(k)])
    # anything else than the same files: searched again, with the same result
    def again(why, **k):
        x, n, o = second('three', **k); assert n == 1 and x == two and not keep.exists(), (why, n, o)
    put(); (keep / 'key.json').unlink(); again('no key')
    put(); shutil.rmtree(keep / 'pkg'); (keep / 'pkg').write_text('x'); (keep / 'shader_map.tsv').write_text('x'); again('damaged')
    put(); again('code modules', nros=t / 'nro')
    put(); os.utime(nup, (1, 1)); again('another .nup')
    # a stopped search: once more with 2 workers; J given by hand is kept
    (eng / 'dm').unlink(); shutil.copytree(src / 'dm/gfx/tools', eng / 'dm/gfx/tools')
    for f in (src / 'dm').iterdir():
        if f.name != 'gfx': (eng / 'dm' / f.name).symlink_to(f)
    for f in (src / 'dm/gfx').iterdir():
        if f.name != 'tools': (eng / 'dm/gfx' / f.name).symlink_to(f)
    s = eng / 'dm/gfx/tools/shader_split.py'; s.write_text("import os, sys\nif os.environ['J'] != '2': sys.exit(137)\n" + s.read_text())
    (prof / TID / 'split.stamp').unlink(); mem = (eng / 'pnl_split.py').read_text(); (eng / 'pnl_split.py').write_text(mem.replace("def workers(most", "def workers(most, *a): return 4\ndef _w(most"))
    rc, log = first(); assert rc == 0 and 'going on with 2' in log and keep.is_dir(), log[-2000:]
    (prof / TID / 'split.stamp').unlink(); rc, log = first(J='3'); assert rc and 'exit code 137' in log and not keep.exists(), log[-2000:]
    # the workers for the memory that is free
    sys.path.insert(0, str(builder)); import importlib; sys.modules.pop('pnl_split', None); import pnl_split
    def w(total, free, most=8): (t / 'm').write_text(f'MemTotal: {int(total * 1048576)} kB\nMemAvailable: {int(free * 1048576)} kB\n'); return pnl_split.workers(most, t / 'm', 8)
    assert [w(15, 11), w(15, 9.3), w(15, 6), w(15, 3), w(15, 1), w(11, 7), w(7.4, 5), w(15, 11, 4)] == [8, 8, 4, 1, 1, 5, 2, 4] and pnl_split.workers(8, t / 'none') == 2
print('split: ok')
