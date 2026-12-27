#!/usr/bin/env python3
"""Peanuts Native for Linux: the Eden Duo companion packages for the AppImage, with linux-aarch64 reader modules.

  build_companions.py <eden-duo-companions checkout> <built modules folder> <out folder>

Every package the companions repository releases (tools/build_release.sh: its `pkg` lines give each package's version, minimum runtime and
build IDs) is made with the repository's own packager (tools/build_dualscreen_package.py) and unpacked into <out>/<title id>/, the layout the
launcher copies next to a game's build. The reader modules are the repository's native/modules sources built for Linux on ARM; the packager
puts them in as "linux-aarch64" (the platform the companion runtime in peanuts-run asks for). A package whose module did not build, or that
needs a newer companion runtime than this one, is left out and listed.
"""
import json, os, re, shlex, shutil, subprocess, sys, tempfile, zipfile
from pathlib import Path

RUNTIME_VERSION = 25   # dm/peanuts/rt/mods/mod_runtime.h DualScreenRuntimeVersion
PLATFORM = 'linux-aarch64'


def release_lines(script: Path):
    """The `pkg` invocations of build_release.sh, continuation lines joined."""
    text = script.read_text(encoding='utf-8').replace('\\\n', ' ')
    for line in text.splitlines():
        s = line.strip()
        if s.startswith('pkg ') and not s.startswith('pkg()'):
            yield s


def build_ids(pkg_dir: Path):
    m = json.loads((pkg_dir / 'dualscreen' / 'manifest.json').read_text(encoding='utf-8'))
    ids = (m.get('module') or {}).get('build_ids')
    if not ids and (pkg_dir / 'package.json').is_file():
        ids = (json.loads((pkg_dir / 'package.json').read_text(encoding='utf-8')).get('module') or {}).get('build_ids')
    return ids or []


def module_dirs(repo: Path):
    """The folder (relative to the modules' build folder) each package's reader module is built into, by package folder name: the release script names a
    package's module variable (TOTK_PURAHPAD_LINUX_SO), its header names that variable's CMake target (dsmod-totk-purahpad), and CMakeLists may put a
    target's library in a folder of its own (LIBRARY_OUTPUT_DIRECTORY .../totk-purahpad) when two share a title ID and so a file name"""
    script = (repo / 'tools' / 'build_release.sh').read_text(encoding='utf-8')
    cm = (repo / 'native' / 'modules' / 'CMakeLists.txt').read_text(encoding='utf-8')
    target_dir = {m.group(1): m.group(2) for m in re.finditer(r'set_target_properties\((dsmod-[a-z0-9-]+) PROPERTIES\s+LIBRARY_OUTPUT_DIRECTORY\s+"\$\{CMAKE_CURRENT_BINARY_DIR\}/([^"]+)"', cm)}
    var_target, lines = {}, script.splitlines()
    for i, l in enumerate(lines):
        m = re.match(r'#\s+([A-Z0-9_]+)_LINUX_SO\b', l)
        if not m: continue
        t = re.search(r'\((dsmod-[a-z0-9-]+)', l) or (re.search(r'\((dsmod-[a-z0-9-]+)', lines[i + 1]) if i + 1 < len(lines) else None)
        if t: var_target[m.group(1)] = t.group(1)
    out = {}
    for line in script.replace('\\\n', ' ').splitlines():
        s = line.strip()
        if not s.startswith('pkg ') or s.startswith('pkg()'): continue
        d = shlex.split(s)[1] if len(shlex.split(s)) > 1 else ''
        v = re.search(r'linux-x86_64=\$\{?([A-Z0-9_]+)_LINUX_SO', s)
        if d and v and v.group(1) in var_target: out[d] = target_dir.get(var_target[v.group(1)], '')
    return out


def main():
    repo, mods, out = (Path(a).resolve() for a in sys.argv[1:4])
    sys.path.insert(0, str(repo / 'tools'))
    import build_dualscreen_package as bdp
    bdp.PLATFORMS = set(bdp.PLATFORMS) | {PLATFORM}
    strip = os.environ.get('STRIP') or shutil.which('llvm-strip') or shutil.which('aarch64-linux-gnu-strip') or shutil.which('strip')
    out.mkdir(parents=True, exist_ok=True)
    jobs = {}
    for line in release_lines(repo / 'tools' / 'build_release.sh'):
        line = re.sub(r'"\$\{[A-Z0-9_]+:-([^}]*)\}"', r'\1', line)
        line = re.sub(r'\$\(build_ids ([A-Za-z0-9]+)\)', lambda m: ' '.join(f'--build-id {b}' for b in build_ids(repo / 'packages' / m.group(1))), line)
        a = shlex.split(line)[1:]
        d, version, rest = a[0], a[2], a[3:]
        args, has_module, i = {'build_ids': [], 'min_runtime': None, 'title_id': None, 'name': None}, False, 0
        while i < len(rest):
            k = rest[i]; v = rest[i + 1] if i + 1 < len(rest) else None
            if k == '--module': has_module = True
            elif k == '--build-id': args['build_ids'].append(v)
            elif k == '--min-runtime': args['min_runtime'] = int(v)
            elif k == '--title-id': args['title_id'] = v
            elif k == '--name': args['name'] = v
            else: raise SystemExit(f'{d}: unknown packager argument {k}')
            i += 2
        jobs[d] = (version, has_module, args)
    # packages the release script does not list but that carry their own package.json
    for p in sorted((repo / 'packages').iterdir()):
        if p.name in jobs or not (p / 'package.json').is_file(): continue
        pj = json.loads((p / 'package.json').read_text(encoding='utf-8'))
        jobs[p.name] = (pj.get('version', '1.0.0'), bool(pj.get('requires_module') or pj.get('module')),
                        {'build_ids': (pj.get('module') or {}).get('build_ids') or build_ids(p), 'min_runtime': pj.get('min_runtime'), 'title_id': pj.get('title_id'), 'name': pj.get('name')})
    # and those with neither (Breath of the Wild, Diablo III, Fire Emblem Engage ...): what is needed is in the manifest; the build IDs, when it names none, are the
    # folders of its code patches (dualscreen/guest/<build ID>/). These were left out without a word before
    for p in sorted((repo / 'packages').iterdir()):
        mf = p / 'dualscreen' / 'manifest.json'
        if p.name in jobs or not mf.is_file(): continue
        m = json.loads(mf.read_text(encoding='utf-8'))
        ids = [i.upper() for i in (m.get('module') or {}).get('build_ids') or []]
        if not ids: ids = sorted({g.name.upper() for g in p.glob('dualscreen/guest/*') if re.fullmatch(r'[0-9A-Fa-f]{64}', g.name)})
        v = m.get('version') if re.fullmatch(r'\d+\.\d+\.\d+', str(m.get('version') or '')) else None
        readme = (p / 'README.md').read_text(encoding='utf-8') if (p / 'README.md').is_file() else ''
        rv = re.search(r'\b[Cc]ompanion\s+(?:version\s+)?(\d+\.\d+\.\d+)', readme)
        jobs[p.name] = (v or (rv.group(1) if rv else '1.0.0'), bool(m.get('requires_module') or m.get('module')),
                        {'build_ids': ids, 'min_runtime': m.get('min_runtime'), 'title_id': m.get('title_id'), 'name': m.get('name')})
    # a module whose build IDs only its own packaging script names (tools/so2r/make_package.sh: --build-id D214BA64D902AEDA)
    for d, (version, has_module, args) in jobs.items():
        if not has_module or args['build_ids']: continue
        for sh in sorted((repo / 'tools').glob('*/*.sh')):
            t = sh.read_text(encoding='utf-8')
            if re.search(r'packages/' + re.escape(d) + r'\b', t): args['build_ids'] = sorted(set(re.findall(r'--build-id\s+([0-9A-Fa-f]{16,64})\b', t)))
            if args['build_ids']: break
    mdirs = module_dirs(repo)
    # More than one package for a title (Tears of the Kingdom and its Purah Pad edition): the first in name order whose name the others extend is the
    # title's default (<out>/<title id>); each other goes to <out>/<title id>.variants/<package> and the launcher picks by the game's build ID
    by_tid = {}
    for d, (version, has_module, args) in jobs.items():
        man = json.loads((repo / 'packages' / d / 'dualscreen' / 'manifest.json').read_text(encoding='utf-8'))
        by_tid.setdefault((args['title_id'] or man.get('title_id') or '').upper(), []).append(d)
    primary = {tid: sorted(ds, key=lambda x: (len(x), x))[0] for tid, ds in by_tid.items()}
    made, skipped = [], []
    with tempfile.TemporaryDirectory() as tmp:
        tmp = Path(tmp)
        for d, (version, has_module, args) in sorted(jobs.items()):
            src = repo / 'packages' / d
            man = json.loads((src / 'dualscreen' / 'manifest.json').read_text(encoding='utf-8'))
            tid = (args['title_id'] or man.get('title_id') or '').upper()
            if args['min_runtime'] and args['min_runtime'] > RUNTIME_VERSION:
                skipped.append(f'{d}: needs companion runtime {args["min_runtime"]}'); continue
            modules = []
            if has_module or man.get('requires_module'):
                sub = mdirs.get(d, '')
                so = mods / sub / f'{tid}.so'
                if not so.is_file():
                    skipped.append(f'{d}: its reader module ({sub + "/" if sub else ""}{tid}.so) did not build'); continue
                stripped = tmp / 'so' / d / f'{tid}.so'; stripped.parent.mkdir(parents=True, exist_ok=True)
                shutil.copyfile(so, stripped)
                subprocess.run([strip, '--strip-all', str(stripped)], check=True)
                modules = [f'{PLATFORM}={stripped}']
            try:
                z = bdp.build_package(src, tmp / 'zips', version, name=args['name'], override_title_id=args['title_id'], modules=modules,
                                      module_build_ids=args['build_ids'] or None, min_runtime=args['min_runtime'])
            except bdp.PackageError as e:
                skipped.append(f'{d}: {e}'); continue
            dst = out / tid if primary.get(tid) == d else out / f'{tid}.variants' / d
            shutil.rmtree(dst, ignore_errors=True)
            with zipfile.ZipFile(z) as zf: zf.extractall(dst)
            pj = json.loads((dst / 'package.json').read_text(encoding='utf-8'))
            made.append(f'{tid}  {pj["name"]} {pj["version"]}' + ('  (module' + (f' {mdirs[d]}/' if mdirs.get(d) else '') + ')' if modules else '') + ('' if primary.get(tid) == d else '  (variant)'))
    print(f'{len(made)} companion packages:'); print('\n'.join('  ' + m for m in made))
    if skipped: print(f'{len(skipped)} left out:'); print('\n'.join('  ' + s for s in skipped))


if __name__ == '__main__':
    main()
