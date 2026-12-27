"""Try it anyway: the shader search of the game's files is done once a build. pnl_tool.py new-profile searches every file to write the profile's tables, and pack_android.py
(split_shaders) then searched every file again for the shader package, with the same result (a game's first build on a handheld: up to an hour each). The first search's package
and tables are kept in <profiles folder>/<title id>.split, and the build takes them when the game's files, its update, its add-ons, the shaders saved in play and the search
itself are the same; else it searches as before."""
import hashlib, json, os, shutil, sys
from pathlib import Path

TABLES = ('shader_map.tsv', 'shader_facts.tsv', 'shader_pairs.tsv', 'pso_pairs.tsv')


def folder(profile_dir): p = Path(profile_dir); return p.with_name(p.name + '.split')


def _where(p):
    """A path of the game's files: inside a .nup the .nup's own path, size and time with the path in it"""
    s = str(p); k = s.lower().find('.nup:'); f, rest = (s[:k + 4], s[k + 4:]) if k >= 0 else (s, '')
    st = os.stat(f); return [os.path.realpath(f), rest, st.st_size, st.st_mtime_ns]


def key(rom, main, aoc, profile_dir):
    """What the search read. aoc: the add-ons' <index>=<root>"""
    engine = Path(__file__).resolve().parent; p = Path(profile_dir); sh = p.with_name(p.name + '.shdump')
    with Path(main).open('rb') if isinstance(main, str) else main.open('rb') as f: m = hashlib.sha256(f.read()).hexdigest()
    add = []
    for a in aoc: i, r = str(a).split('=', 1); add.append([i, *_where(r)])
    return json.loads(json.dumps(dict(rom=_where(rom), main=m, aoc=add, saved=sorted(f.name for f in sh.iterdir() if f.name.endswith('.code')) if sh.is_dir() else [],
                                      split=hashlib.sha256((engine / 'dm/gfx/tools/shader_split.py').read_bytes()).hexdigest())))


def keep(work, rom, main, aoc, profile_dir):
    """The search's package and tables in work, kept for the build that follows"""
    d = folder(profile_dir); shutil.rmtree(d, ignore_errors=True)
    try:
        d.mkdir(parents=True)
        os.replace(Path(work) / 'pkg', d / 'pkg')
        for t in TABLES:
            if (Path(work) / t).is_file(): shutil.copyfile(Path(work) / t, d / t)
        (d / 'key.json').write_text(json.dumps(key(rom, main, aoc, profile_dir)), encoding='utf-8')
    except OSError as e:
        shutil.rmtree(d, ignore_errors=True); print(f'shaders: this search is not kept for the build ({e}): it searches again', flush=True)


def take(tmp, rom, main, aoc, profile_dir, nros=None):
    """The kept search moved into tmp (pkg and its tables): True; False when there is none or it is not of these files. It is gone from its folder either way.
    nros: the build has code modules collected from the game, which the first search was not given: searched again"""
    d, tmp = folder(profile_dir), Path(tmp)
    if not d.is_dir(): return False
    try:
        if nros or json.loads((d / 'key.json').read_text(encoding='utf-8')) != key(rom, main, aoc, profile_dir):
            print('shaders: the first search was not of exactly these files: searching again', flush=True); return False
        prof = Path(profile_dir) / 'shader_map.tsv'
        if not prof.is_file() or prof.read_bytes() != (d / 'shader_map.tsv').read_bytes(): return False
        for f in list(d.iterdir()):
            if f.name != 'key.json': shutil.move(str(f), str(tmp / f.name))
        print('shaders: taken from the search this build began with (not searched twice)', flush=True); return True
    except (OSError, ValueError, KeyError) as e:
        print(f'shaders: the first search does not read ({e}): searching again', flush=True)
        for f in list(tmp.iterdir()): shutil.rmtree(f, ignore_errors=True) if f.is_dir() else f.unlink()
        return False
    finally: shutil.rmtree(d, ignore_errors=True)


def workers(most, meminfo='/proc/meminfo', cores=None):
    """How many processes search at once: as many as the free memory carries (2 GB left alone, 0.9 GB each), at most one a core and `most`. A handheld of 8 GB: 2 at most,
    as the official app"""
    m = {}
    try:
        for l in open(meminfo): k, _, v = l.partition(':'); m[k] = int(v.split()[0]) / 1048576
    except (OSError, ValueError, IndexError): return 2
    n = min(most, cores or os.cpu_count() or 2, int((m.get('MemAvailable', 0) - 2) / 0.9))
    if m.get('MemTotal', 0) < 9.5: n = min(n, 2)
    return max(1, n)
