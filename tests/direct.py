"""Run with python3 tests/direct.py <upstream tree> <direct_test executable>."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

upstream, fixture = map(Path, sys.argv[1:])
helper = Path(__file__).resolve().parents[1] / 'builder/pnl_tool.py'
with tempfile.TemporaryDirectory(prefix='direct test ') as d:
    root = Path(d)
    subprocess.run([fixture, '--export-fixture', root], check=True)
    pack = root / 'pack'
    pack.mkdir()
    (pack / 'profile.bin').touch()
    (pack / 'main.patched.bin').touch()
    tid = '0100AAAA0000B000'
    (pack / 'pack.tsv').write_text(
        f'format\t1\ntarget\tandroid\ntitle_id\t{tid}\nversion\t131072\n'
        'modules\tmain\nromfs\tnsp-direct.tsv:romfs\naoc\t1\tnsp-direct.tsv:aoc/1\n')
    env = dict(os.environ, NX_KEYS=str(root / 'prod.keys'),
               PYTHONPATH=os.pathsep.join(str(upstream / p) for p in ('dm/tools', 'dm/peanuts')))
    # This pack has its own runtime profile.
    def launch(kind, error=None):
        result = subprocess.run([sys.executable, helper, 'launch', pack,
                                 root / ('direct_' + kind) / 'nsp-direct.tsv', root],
                                env=env, text=True, capture_output=True)
        if error:
            assert result.returncode and error in result.stdout, result
            return
        assert result.returncode == 0, result
        return dict(line.split('=', 1) for line in result.stdout.splitlines())

    values = launch('plain')
    assert values['DM_NX_KEYS'] == env['NX_KEYS']
    assert values['DM_ROMFS'] == f'nsp:{root}/plain-base.nsp|{root}/plain-update.nsp'
    # the mod tools read the game's file list and files out of its .nsp / .xci: a direct build's list, or the files as they are
    lib = next((p for p in (fixture.parent / 'libnximport.so', fixture.parent.parent / 'libnximport.so') if p.is_file()), None)
    if lib:
        code = '''import sys, os; sys.path.insert(0, sys.argv[1]); import pnl_mods as m
a, b = m.game_files(sys.argv[2]), m.game_files(sys.argv[3]); assert len(a) > 5 and a == b, (len(a), len(b))
d = m.Direct(sys.argv[3]); n = 0
for p in a.values():
    with d.open(p) as f: n += len(f.read())
assert n, 'nothing read'; q, left = m.loose(['My mod/' + p for p in a.values()], a); assert len(q) == 1 and not left and set(q[0][2].values()) == {'romfs/' + p for p in a.values()}, q
assert m.game_files('nsp:/not/there.nsp') == {}; print(len(a), n)'''
        for kind, ext in (('plain', 'nsp'), ('card', 'xci')):
            r = subprocess.run([sys.executable, '-c', code, helper.parent, root / f'direct_{kind}' / 'nsp-direct.tsv', f'nsp:{root}/{kind}-base.{ext}|{root}/{kind}-update.nsp'],
                               env=dict(env, DM_NXIMPORT_LIB=str(lib), PYTHONPATH=os.pathsep.join([env['PYTHONPATH']])), text=True, capture_output=True)
            assert r.returncode == 0, r; print('mods:', kind, r.stdout.strip())
    link = root / 'aoc' / tid / '1.nsp'
    assert link.samefile(root / 'dlc1.nsp')
    assert launch('card')['DM_ROMFS'] == f'nsp:{root}/card-base.xci|{root}/card-update.nsp'
    assert not link.is_symlink()
    (root / 'plain-update.nsp').unlink()
    launch('plain', 'plain-update.nsp')
    del env['NX_KEYS']
    launch('card', 'prod.keys')
    assert not list(root.rglob('*.nup'))
