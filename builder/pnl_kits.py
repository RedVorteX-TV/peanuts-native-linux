#!/usr/bin/env python3
# Build kits (.pnk, github.com/davdxpx/peanuts-kits, what Peanuts Native 0.2.3 gets its games from): the signed list of them, one downloaded and unpacked, and one placed
# over the build engine's profile of its game and taken away again. A kit is data only: the game's settings, its shader tables, its prewarm seed.
# SPDX-License-Identifier: GPL-3.0-or-later
import base64, hashlib, json, os, re, shutil, subprocess, sys, tempfile, time, tomllib, zipfile
from pathlib import Path

ENGINE = Path(__file__).resolve().parent
FEED = 'https://github.com/davdxpx/peanuts-kits/releases/latest/download'
FILES = 'https://github.com/davdxpx/peanuts-kits/releases/download/'
ROOT_KEYS = {'4a264e92aec74b19': 'm1SfvQaoOdRbCh+xG7WIG0TtqNrXZ9RhaQgYAOpOvlk='}   # peanuts-root (peanuts-kits trust/public/root_keys.toml)
# What this engine can use of a kit's [abi]: core API and shader chain as the kits', the default-gate epochs up to BASELINE (dm/gfx/vk_android/vka_dgates.h), and the
# named features in FEATURES, each with the row that turns it on in game.tsv (a kit may ask for it without having the row: Spyro Reignited Trilogy)
CORE_API, SCHEMA, CHAIN, BASELINE = 2, 8, 2, 3
FEATURES = {'movies.eos-last-time': 'movie_eos_last_time\ton'}
MAX_KIT = 64 << 20


# ---- Ed25519 (RFC 8032), only the check of a signature: the bundled Python has no library for it ----
P = 2 ** 255 - 19; L = 2 ** 252 + 27742317777372353535851937790883648493; D = -121665 * pow(121666, P - 2, P) % P; I = pow(2, (P - 1) // 4, P)
def _x(y, sign):
    if y >= P: return None
    x2 = (y * y - 1) * pow(D * y * y + 1, P - 2, P) % P
    if not x2: return None if sign else 0
    x = pow(x2, (P + 3) // 8, P)
    if (x * x - x2) % P: x = x * I % P
    if (x * x - x2) % P: return None
    return P - x if x & 1 != sign else x
def _add(p, q):
    a, b = (p[1] - p[0]) * (q[1] - q[0]) % P, (p[1] + p[0]) * (q[1] + q[0]) % P; c, d = 2 * p[3] * q[3] * D % P, 2 * p[2] * q[2] % P
    e, f, g, h = b - a, d - c, d + c, b + a
    return e * f % P, g * h % P, f * g % P, e * h % P
def _mul(s, p):
    q = (0, 1, 1, 0)
    while s:
        if s & 1: q = _add(q, p)
        p = _add(p, p); s >>= 1
    return q
def _point(b):
    y = int.from_bytes(b, 'little'); s = y >> 255; y &= (1 << 255) - 1; x = _x(y, s)
    return None if x is None else (x, y, 1, x * y % P)
_BY = 4 * pow(5, P - 2, P) % P; _BX = _x(_BY, 0); _B = (_BX, _BY, 1, _BX * _BY % P)
def signed(pub, msg, sig):
    if len(pub) != 32 or len(sig) != 64: return False
    a, r, s = _point(pub), _point(sig[:32]), int.from_bytes(sig[32:], 'little')
    if a is None or r is None or s >= L: return False
    if any(_same(_mul(8, q), (0, 1, 1, 0)) for q in (a, r)): return False   # a point of small order
    h = int.from_bytes(hashlib.sha512(sig[:32] + pub + msg).digest(), 'little') % L
    return _same(_mul(s, _B), _add(r, _mul(h, a)))
def _same(p, q): return (p[0] * q[2] - q[0] * p[2]) % P == 0 and (p[1] * q[2] - q[1] * p[2]) % P == 0


def _signed_toml(raw, keys):
    """A root-signed list: its text without the signature lines, when one of keys signed it"""
    text = raw.decode('utf-8'); lines = text.splitlines(True); n = len(lines)
    while n and lines[n - 1].startswith('# mncf-signature: '): n -= 1
    body = ''.join(lines[:n]); digest = hashlib.sha256(body.encode()).digest()
    for l in lines[n:]:
        c = l.split()
        if len(c) == 5 and c[2] == 'ed25519' and c[3] in keys and signed(base64.b64decode(keys[c[3]]), digest, base64.b64decode(c[4])): return tomllib.loads(body)
    raise ValueError('the list of keys is not signed by the kits project')


def _fetch(url, dst, most, tries=1):
    local = url.startswith('file:')
    r = subprocess.run(['curl', '-fsSL', '--proto', '=file' if local else '=https', '--retry', str(tries), '--connect-timeout', '15', '--max-time', '300', '--max-filesize', str(most), '-o', str(dst), url], capture_output=True, text=True)
    if r.returncode or not Path(dst).is_file(): raise OSError('it could not be downloaded: ' + r.stderr.strip()[:200])
    return Path(dst).read_bytes()


def _why_not(k):
    need = set(k.get('needs') or []) - set(FEATURES)
    if need or int(k.get('core_api') or 0) != CORE_API or int(k.get('engine_baseline') or 0) > BASELINE: return 'new'
    return ''


def one_line(s): return ' '.join(str(s).split())


def kits_list(out, source=None, keys=None):
    """The signed list into a table, for the launcher: K rows (title ID, version, day, bytes, sha256, address, "new" when this engine cannot use it, how far it was tried,
    the game's updates it builds, name), newest first, and C rows (title ID, version, day, a change). Prints state=ok or error"""
    base, out = source or FEED, Path(out)
    try:
        with tempfile.TemporaryDirectory() as tmp:
            t = Path(tmp); feed = _fetch(base + '/feed.json', t / 'f', 32 << 20, 2); sig = _fetch(base + '/feed.json.sig', t / 's', 4096); dele = _fetch(base + '/delegations.toml', t / 'd', 4 << 20)
            try: revoked = {str(x.get('key_id')) for x in _signed_toml(_fetch(base + '/revocations.toml', t / 'r', 4 << 20), keys or ROOT_KEYS).get('revocations', [])}
            except OSError: revoked = set()   # (there is none so far)
        day, ok = time.strftime('%Y-%m-%d', time.gmtime()), False
        for d in _signed_toml(dele, keys or ROOT_KEYS).get('delegations', []):
            if d.get('role') != 'trusted_ci' or d.get('key_id') in revoked or not str(d.get('valid_from', '')) <= day <= str(d.get('expires_at', '9999')): continue
            ok = ok or signed(base64.b64decode(d['pubkey']), feed, bytes.fromhex(sig.decode('ascii').strip()))
        if not ok: raise ValueError('the list is not signed by the kits project')
        f = json.loads(feed)
        if f.get('version') != 1 or not f.get('kits'): raise ValueError('this version of the list needs a newer Peanuts Native')
        serial = int(f.get('serial') or 0); old = re.match(r'# (\d+)', out.read_text(encoding='utf-8')) if out.is_file() else None
        if old and int(old[1]) > serial: raise ValueError('the list is older than the one here')
        rows = [f'# {serial}']; n = 0; words = ('untested', 'experimental', 'supported', 'verified')
        for k in f['kits']:
            tid = str(k.get('title_id', '')).upper()
            if not re.fullmatch(r'01[0-9A-F]{14}', tid): continue
            dates = {str(c.get('version')): str(c.get('date') or '')[:10] for c in k.get('changes') or []}
            for v in [k] + list(k.get('older') or []):
                ver, sha, url = str(v.get('kit_version') or v.get('version') or ''), str(v.get('sha256') or '').lower(), str(v.get('download_url') or v.get('url') or '')
                if not re.fullmatch(r'\d+(\.\d+){1,3}', ver) or not re.fullmatch(r'[0-9a-f]{64}', sha) or re.search(r'\s', url) or not url.startswith(('file:' if base.startswith('file:') else FILES, FILES)): continue
                b = [x for x in v.get('builds') or k.get('builds') or [] if isinstance(x, dict)]; st = [x.get('status') for x in b if x.get('status') in words]
                rows.append('\t'.join(['K', tid, ver, dates.get(ver, ''), str(int(v.get('size') or 0)), sha, url, _why_not({**k, **v}), max(st, key=words.index, default=''), ', '.join(one_line(x.get('version', '')) for x in b), one_line(k.get('name', tid))])); n += 1
            for c in k.get('changes') or []:
                for l in c.get('lines') or []: rows.append('\t'.join(['C', tid, str(c.get('version')), str(c.get('date') or '')[:10], one_line(l.get('text', ''))[:300]]))
        if not n: raise ValueError('the list is empty')
    except (OSError, ValueError, KeyError, AttributeError, TypeError) as e: print('state=error\nwhy=' + one_line(e)[:300]); return
    out.parent.mkdir(parents=True, exist_ok=True); t = out.with_name(out.name + '.new'); t.write_text('\n'.join(rows) + '\n', encoding='utf-8'); os.replace(t, out)
    print(f'state=ok\ncount={n}')


SHADER_TABLES = re.compile(r'(shader|pso|dual|bf|geo|vk|gl)_[a-z_]+\.tsv(\.conflicts\.tsv)?')
def _place_name(n, sets):
    """Where a file of a kit goes in the game's profile folder, or None when it stays in the kit"""
    m = re.fullmatch(r'profile/((?:[A-Za-z0-9_\-]+/)?[A-Za-z0-9_\-]+\.tsv)', n)
    if m: return m[1]
    m = re.fullmatch(r'shaders/([A-Za-z0-9_.\-]+)/([A-Za-z0-9_.\-]+)', n)
    if m and m[1] in sets and SHADER_TABLES.fullmatch(m[2]): return m[2]
    return 'vk_prewarm.bin' if n == 'seeds/vk_prewarm.bin' else None


def _known_keys():
    """The settings this engine reads: the ones its own profiles have and its tools name"""
    ks = set()
    for f in (ENGINE / 'dm/games').glob('01*/game.tsv'): ks |= {l.split('\t')[0].strip() for l in f.read_text(encoding='utf-8', errors='replace').splitlines() if l.strip() and l[:1] != '#'}
    for g in ('dm/games/*.py', 'dm/peanuts/profile/*.py', 'scripts/*.py', 'dm/gfx/tools/*.py', 'dm/tools/*.py', 'peanuts/scripts/*.py', 'pnl_*.py'):
        for f in ENGINE.glob(g): ks |= set(re.findall(r'''['"]([a-z][a-z0-9_]+)['"]''', f.read_text(encoding='utf-8', errors='replace')))
    return ks


def _base_dir(tid): return ENGINE / 'pnl-kit-base' / tid


def kit_get(tid, ver, url, sha, dest):
    """One kit, checked against the signed list's sha256, unpacked as <dest>/<title ID>/files (what goes over the game's profile) and kit.tsv; the one before stays as <title ID>.prev"""
    tid, dest = tid.upper(), Path(dest); dest.mkdir(parents=True, exist_ok=True)
    if not re.fullmatch(r'01[0-9A-F]{14}', tid): raise ValueError('not a game')
    for old in dest.glob('.get-*'): shutil.rmtree(old, ignore_errors=True)
    with tempfile.TemporaryDirectory(dir=str(dest), prefix='.get-') as tmp:
        tmp = Path(tmp); z = tmp / 'kit.pnk'
        if hashlib.sha256(_fetch(url, z, MAX_KIT, 2)).hexdigest() != sha.lower(): raise ValueError('the download is damaged (its checksum is not the published one): try again')
        new = tmp / tid; files = new / 'files'; files.mkdir(parents=True)
        with zipfile.ZipFile(z) as a:
            infos = a.infolist(); names = [i.filename for i in infos]
            if len(names) > 400 or len(set(names)) != len(names) or sum(i.file_size for i in infos) > 1 << 30: raise ValueError('not a build kit')
            if any(n.startswith('/') or '\\' in n or '..' in n.split('/') or n.lower().endswith('.py') for n in names): raise ValueError('the kit holds a file it must not')
            if 'kit.toml' not in names or 'profile/game.tsv' not in names: raise ValueError('not a build kit')
            m = tomllib.loads(a.read('kit.toml').decode('utf-8')); abi = m.get('abi') or {}
            if str(m.get('title_id', '')).upper() != tid or str(m.get('version')) != ver: raise ValueError('this kit is for another game or another version')
            if str(m.get('format')) != 'pnk/1' or int(abi.get('profile_schema') or 0) > SCHEMA or int(abi.get('shader_chain') or 0) != CHAIN or _why_not(abi): raise ValueError('needs-newer-app: this kit needs a newer engine')
            sets = {str(b.get('shaders')) for b in (m.get('builds') or {}).values() if isinstance(b, dict) and b.get('shaders')} or {n.split('/')[1] for n in names if n.startswith('shaders/')}
            if len(sets) > 1: raise ValueError('needs-newer-app: this kit has more than one set of shaders')
            for i in infos:
                rel = _place_name(i.filename, sets)
                if rel:
                    (files / rel).parent.mkdir(exist_ok=True)
                    with a.open(i) as r, open(files / rel, 'wb') as w: shutil.copyfileobj(r, w, 1 << 20)
        _own_edits(tid, files); gt = files / 'game.tsv'
        for row in (FEATURES[n] for n in abi.get('needs') or []):
            s = gt.read_text(encoding='utf-8')
            if not re.search('^' + row.split('\t')[0] + '\t', s, re.M): gt.write_text(s.rstrip('\n') + '\n\n# what the kit asks for (kit.toml needs)\n' + row + '\n', encoding='utf-8')
        keys = {l.split('\t')[0].strip() for l in (files / 'game.tsv').read_text(encoding='utf-8').splitlines() if l.strip() and l[:1] != '#'}; odd = sorted(keys - _known_keys())
        # The engine must read it: the profile header, made from the kit's settings
        env = dict(os.environ, DM_GAMES_FIRST='1', DM_GAMES_DIR=str(tmp / 'try')); (tmp / 'try').mkdir(); shutil.copytree(files, tmp / 'try' / tid)
        r = subprocess.run([sys.executable, str(ENGINE / 'dm/games/game.py'), 'header', tid, str(tmp / 'h')], env=env, capture_output=True, text=True)
        if r.returncode: raise ValueError('needs-newer-app: ' + one_line((r.stderr.strip().splitlines() or ['?'])[-1])[:200])
        (new / 'kit.tsv').write_text(f'version\t{ver}\nsha256\t{sha.lower()}\ndate\t{one_line(m.get("released", ""))}\nname\t{one_line(m.get("name", tid))}\nunknown\t{",".join(odd)}\n', encoding='utf-8')
        cur, prev = dest / tid, dest / (tid + '.prev')
        if cur.exists():
            if prev.exists(): shutil.rmtree(prev)
            os.replace(cur, prev)
        os.replace(new, cur)
    print(f'kit={ver}\nunknown={",".join(odd)}')


def _own_edits(tid, files):
    """What this port changes in the profiles it ships, for a kit's (scripts/patch_upstream.py): the shaders only the running game makes go out of the tables of a game that
    has others too (runtime_shaders), and its own depth_mode rows stay"""
    m = files / 'shader_map.tsv'
    if m.is_file():
        rows = [c for c in (l.split('\t') for l in m.read_text(encoding='utf-8').splitlines() if not l.startswith('#')) if len(c) > 4 and c[0].endswith('.bin')]
        keys = {c[3] for c in rows if c[4].startswith('/glslc_capture/')}
        if keys and len(keys) != len({c[3] for c in rows}):
            for n in ('shader_map.tsv', 'shader_facts.tsv', 'shader_pairs.tsv', 'pso_pairs.tsv', 'pso_manifest.tsv'):
                f = files / n
                if f.is_file(): f.write_text(''.join(l for l in f.read_text(encoding='utf-8').splitlines(True) if l.startswith('#') or not keys & set(re.split(r'[\s,;:=]+', l))), encoding='utf-8')
    ours = _base_dir(tid) / 'game.tsv'
    if not ours.is_file(): ours = ENGINE / 'dm/games' / tid / 'game.tsv'
    g = files / 'game.tsv'; s = g.read_text(encoding='utf-8')
    if ours.is_file() and not re.search(r'^depth_mode\t', s, re.M):
        for l in ours.read_text(encoding='utf-8').splitlines():
            if l.startswith('depth_mode\t'): g.write_text(s.rstrip('\n') + '\n\n# this port\'s\n' + l + '\n', encoding='utf-8')


def kit_place(tid, src, always=False):
    """The kit unpacked in src over the engine's profile of the game, which is kept beside it; "-": the engine's own profile again"""
    tid = tid.upper()
    if not re.fullmatch(r'01[0-9A-F]{14}', tid): raise ValueError('not a game')
    dst, base = ENGINE / 'dm/games' / tid, _base_dir(tid); mark = base.with_name(tid + '.kit'); had = mark.read_text(encoding='utf-8') if mark.is_file() else ''
    want = '' if src == '-' else (Path(src) / 'kit.tsv').read_text(encoding='utf-8')
    if want == had and not (want and always): return
    if had:   # back to the engine's own first; the mark goes last, so an interrupted run is done again
        if base.is_dir():
            if dst.exists(): shutil.rmtree(dst)
            shutil.copytree(base, dst)
        elif dst.exists(): shutil.rmtree(dst)
        mark.unlink()
        if base.exists(): shutil.rmtree(base)
    if not want: print('profile: the engine\'s own'); return
    base.parent.mkdir(exist_ok=True); tmp = base.with_name(tid + '.new')
    for x in (tmp, base):
        if x.exists(): shutil.rmtree(x)
    if dst.is_dir(): shutil.copytree(dst, tmp); os.replace(tmp, base)
    mark.write_text(want, encoding='utf-8'); shutil.copytree(Path(src) / 'files', dst, dirs_exist_ok=True)
    print('profile: build kit ' + (re.search(r'^version\t(.*)$', want, re.M) or [0, '?'])[1])


CODE_KEYS = set('fps_decouple variant variant_romfs fpslocker_plan fps_plan fps_plan_120 aspect_plan ue_malloc drs_floor fpslocker fps_memory fps_lock fps_step_elapsed aspect skip_layers window_fn '
                'fps_steps drs_ctl devtools option_patch cheats game_args game_env fastboot_env'.split())   # what the Android app takes from signed kits only (PnkStore.CODE_KEYS)
SHARED = re.compile(r'(shader_map|shader_facts|shader_facts_manual|shader_pairs|shader_files|shader_optional|pso_pairs|pso_manifest|bf_want|geo_mesh|dual_want|vk_delta)\.tsv')


# What a friend does on Android when some of the game's shaders are in none of its files (written beside the kit). Rebuild is not named: in Peanuts Native 0.2.3 it looks for a
# downloaded kit when the game's only kit is an opened one and stops; with the game's data removed the build starts from nothing and reads the saved shaders
HOW = '''How to use {kit}
({name}, on Peanuts Native for Android 0.2.3 or newer)

{n} of this game's shaders are in none of its files: the game puts them together while it runs. Your own
app saves them as you play, and the next build adds them. Until then parts of the picture stay black.

Once:
1. Open the kit with Peanuts Native. Say yes to changing the old file and to using a kit that is not signed.
2. Game settings > Advanced > Extra environment. Add this line exactly, then Save:

DM_NVN_SHDUMP=/storage/emulated/0/Android/data/dev.nxnative.android.peanuts/files/nvn_shdump

Then, each time something is black or missing:
3. Play for a few minutes, through the parts that look wrong. Black is fine: that is when they are saved.
4. Close the game. Settings > Storage > Remove {name} data. Your saves stay.
5. Build the game again. If it says shaders are missing, choose Try anyway.

Two or three rounds should cover most of the game. Keep the line from step 2.
'''


def kit_share(tid, prof, pack, out):
    """A game's own profile (Try it anyway) as a build kit file for another player: Peanuts Native on Android changes this older form of a kit into its own when it is opened there
    (OldKit, crates/android-pack-jni/src/oldkit.rs). Settings and lists of shader names only: no game file and no code. The shaders saved in play are the game's, so only their names
    go along: the Android app builds a shader only when the kit's list names it, and reads the ones it saved itself (DM_NVN_SHDUMP=<its files>/nvn_shdump, which PackService gives the split).
    Without the names nothing the friend saves could ever be built, and those parts stay black (Xenoverse 2: about 640 vertex shaders, 87 % of the draws)"""
    tid, prof, out = tid.upper(), Path(prof), Path(out)
    if not (prof / 'game.tsv').is_file(): raise ValueError('this game has no profile of its own')
    lines = [l.rstrip() for l in (prof / 'game.tsv').read_text(encoding='utf-8').splitlines()]; rows = [l.split('\t') for l in lines if l.strip() and l[:1] != '#']
    if ['title_id', tid] not in rows: raise ValueError('the profile is of another game')
    left = sorted({r[0] for r in rows} & CODE_KEYS); keep = [r for r in rows if r[0] not in CODE_KEYS]
    # the update it was built with, when the profile names only an earlier one
    ptsv = Path(pack) / 'pack.tsv' if pack != '-' else None
    if ptsv and ptsv.is_file():
        pr = [l.split('\t') for l in ptsv.read_text(encoding='utf-8').splitlines()]; ver = next((r[1] for r in pr if r[0] == 'version'), ''); ids = [r[1] for r in pr if r[0] == 'build' and len(r) > 1]
        main = next((i for i in ids if i.startswith('main=')), '')
        if ver.isdigit() and main and not any(r[0] == 'build' and main in r for r in keep):
            at = max((i for i, r in enumerate(keep) if r[0] == 'build'), default=0); keep.insert(at + 1, ['build', 'v' + ver, 'v' + ver] + ids)
    tabs = {}
    for f in sorted(prof.iterdir()):
        if f.is_file() and SHARED.fullmatch(f.name): tabs[f.name] = f.read_text(encoding='utf-8', errors='replace').splitlines(True)
    m = [c for c in (l.rstrip('\n').split('\t') for l in tabs.get('shader_map.tsv', []) if l[:1] != '#') if len(c) > 4 and c[0].endswith('.bin')]
    here = {c[3] for c in m if c[4].startswith('/nvn_shdump')}; here -= {c[3] for c in m if not c[4].startswith('/nvn_shdump')}
    total = len({c[3] for c in m} - here)   # what the friend's own game files hold; here: what their app has to save in play
    if not total: raise ValueError('its shader list is not made yet: build the game first')
    files = {}
    for n, ls in tabs.items(): files[n] = ''.join(ls)
    files['game.tsv'] = '# Made on Peanuts Native for Linux from a profile guessed from the game\'s files, not checked by the project\n' + ''.join('\t'.join(r) + '\n' for r in keep)
    for n, t in files.items():
        if re.search(r'/(home|media|mnt|run)/', t): raise ValueError(f'{n} names a folder of this handheld')   # nothing of the player's goes along
    name = one_line(next((r[1] for r in keep if r[0] == 'name' and len(r) > 1), tid))
    t = time.gmtime(); ver = f'1.{time.strftime("%Y%m%d", t)}.{int(time.strftime("%H%M%S", t))}'   # each kit is newer than the one before: the app asks for a build when a kit's version changed
    head = f'format\t1\ntitle_id\t{tid}\nversion\t{ver}\nname\t{name}\nsource\tPeanuts Native for Linux\n'
    out.parent.mkdir(parents=True, exist_ok=True); tmp = out.with_name(out.name + '.new')
    with zipfile.ZipFile(tmp, 'w', zipfile.ZIP_DEFLATED) as z:
        for n, t in [('kit.tsv', head)] + [(f'dm/games/{tid}/{n}', t) for n, t in sorted(files.items())]: z.writestr(zipfile.ZipInfo(n, (2026, 1, 1, 0, 0, 0)), t.encode('utf-8'), zipfile.ZIP_DEFLATED)
    os.replace(tmp, out); how = out.with_suffix('.txt'); how.unlink(missing_ok=True)
    if here: how.write_text(HOW.format(name=name, kit=out.name, n=len(here)), encoding='utf-8')
    print(f'shared={out}\nshaders={total}\nin_play={len(here)}\nsettings_left={",".join(left)}')


def main(a):
    try:
        if len(a) in (2, 3) and a[0] == 'list': return kits_list(*a[1:])
        if len(a) == 6 and a[0] == 'get': return kit_get(*a[1:])
        if len(a) in (3, 4) and a[0] == 'place': return kit_place(a[1], a[2], len(a) == 4)
        if len(a) == 5 and a[0] == 'share': return kit_share(*a[1:])
    except (OSError, ValueError, KeyError, TypeError, zipfile.BadZipFile) as e: print('error: ' + one_line(e)[:300]); return 1
    print('usage: pnl_kits.py list <table> | get <title ID> <version> <address> <sha256> <folder> | place <title ID> <unpacked kit or -> [always] | share <title ID> <profile> <build or -> <file>', file=sys.stderr); return 2


if __name__ == '__main__': sys.exit(main(sys.argv[1:]) or 0)
