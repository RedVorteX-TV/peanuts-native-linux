#!/usr/bin/env python3
"""Peanuts Native for Linux: the launcher's helper, run with the bundled Python inside the build engine (a copy of the peanuts-native tools).

  pnl_tool.py launch <pack folder> <game .nup or nsp-direct.tsv> <data folder> [--fps <cap, "" for the default>] [--hz <display Hz>]
      Everything the host needs to start a built game, as KEY=value lines on stdout (what the Android launcher's GameActivity.start and
      GenericProfile.envLines work out): DM_ROMFS, the add-on links (DM_AOC_DIR), the generic host's runtime profile (DM_PROFILE_*), the pack's
      title / version / application. Errors: a line "error: <text>" and exit code 1.
  pnl_tool.py probe-dump <dump folder>
      A Switch 2 game's dump folder (base/, updates/<version>/, dlc/): the same lines as probe-nup, from its main.npdm and control.nacp.
  pnl_tool.py s2-launch <pack folder> <game .nup or dump folder> <data folder>
      A Switch 2 game's start (Cherry Native's pack): DM_ROMFS, DM_ROMFS_PROGRAM_<i>, the add-on links (DM_AOC_DIR) and PNL_SAVE_ID, as launch does.
      With a last argument "generic": the shared host runs it, and a pack made with Asterwake's own profile gets the runtime part as game.generic.tsv.
  pnl_tool.py aw-profile <title id> <engine repository URL> <commit> <profiles folder>
      Asterwake's own profile of the game, downloaded from its repository at that commit: "hand=1", "hand=0" (none) or "hand=?" (offline).
  pnl_tool.py probe-nup <file.nup>
      The title of a .nup the launcher found in the games folder: lines "title <id>", "app <id>", "version <n>", "name <text>", "addons <n>".
  pnl_tool.py catalog <games.json> <out.tsv>
      The supported games (peanuts/games.json) as tab-separated rows for the launcher: title ID, name, builds (display=number,...), companion.
  pnl_tool.py import-mod <title id> <mod folder, .zip, .7z or .rar> <mods folder> [name] [--game <game .nup, nsp-direct.tsv or nsp:base|update>]
      A mod the game's profile has a port for (dm/games/<id>/mod_ports, e.g. CTGP Deluxe) is installed as the port lays it out (Java: modport.jar).
      A mod (Atmosphère / Eden / yuzu layout: romfs, exefs, exefs_patches, cheats, at any depth) copied into <mods folder>/<name>/ with those folders
      at its top. Prints "name=<name>" and "kinds=<romfs,exefs,...>".
  pnl_tool.py extract <file.nup> <path inside> <out file>
      One file out of a .nup, e.g. base/exefs/main or base/romfs/Data/Managed/Metadata/global-metadata.dat (update/<version>/... for an update).
  pnl_tool.py pchtxt <file.pchtxt> <out folder>
      An IPSwitch text patch (yuzu / Eden: exefs/*.pchtxt) as the IPS32 file Atmosphère and the builder read: <out folder>/<its @nsobid>.ips, from its
      @enabled blocks (offsets plus @flag offset_shift; values as the bytes written, or "text"). Prints "ips=<path> records=<n>".
  pnl_tool.py import-dsmod <file.dsmod.zip> <companions folder>
  pnl_tool.py companions-list <table to write>
  pnl_tool.py companion-get <title id> <address> <sha256 or ""> <companions folder>
      An Eden Duo companion package, checked and unpacked into <companions folder>/<title id>/. Prints "title_id=<id>" and "name=<text>".
      A package whose module is built only for Android (android-arm64-v8a) gets a linux-aarch64 copy that runs on libpnl_bionic.so ("converted=...").
  pnl_tool.py new-profile <game .nup> <title id> <profiles folder> [name]
      A provisional profile for a game Peanuts Native has none for (Try it anyway): the survey of the .nup's newest version (code modules, RomFS headers),
      the keys dm/games/profile_guess.py guesses from it (scripts/build_ipa_from_nsp.py write_profile), then a full shader split into its tables.
      Written into <profiles folder>/<title id>/ (DM_GAMES_DIR); a profile already there is reused, and only its split is made again while its map is empty.
  pnl_tool.py after-pack <pack folder> <title id> <profiles folder>
      An experimental profile after its build: mem_used from the rewritten modules (as build_ipa_from_nsp.py refine_after_rewrite), so a game that sizes its
      heap as the pool less the used memory leaves room for its code (DRAGON BALL Xenoverse 2: 108 MB of modules, the default 64 MB reported).
  pnl_tool.py steam-accent
      The accent colour of Steam's own interface as "#rrggbb": its --gpColor-Blue, which Decky CSS Loader themes change, read from Steam's
      debugging port (localhost:8080, on while Decky runs) and resolved by Steam itself. Steam's default, #1a9fff, when that port is not there.
"""
import json, os, re, shutil, struct, sys
from pathlib import Path

ENGINE = Path(__file__).resolve().parent
sys.path.insert(0, str(ENGINE / 'dm' / 'tools'))
sys.path.insert(0, str(ENGINE / 'dm' / 'peanuts' / 'profile'))


def fail(msg):
    print(f'error: {msg}')
    sys.exit(1)


def read_pack(d):
    rows = {}
    p = d / 'pack.tsv'
    if not p.is_file(): fail(f'{d} has no pack.tsv: build the game again')
    for line in p.read_text(encoding='utf-8').splitlines():
        if not line or line.startswith('#'): continue
        k, _, v = line.partition('\t')
        rows.setdefault(k, []).append(v)
    one = lambda k: (rows.get(k) or [''])[0]
    if one('format') != '1': fail(f'pack format {one("format")!r}, this launcher reads 1: build the game again')
    if one('target') != 'android': fail(f'not a pack for the Android host (target {one("target")!r}): build the game again')
    return rows, one


def selector_of(romfs_rel, version):
    """pack.tsv's romfs row names <name>.nup:<selector>/romfs; a pack made from a folder names the version's package (Pack.romfsSelector)"""
    for ext in ('.nup:', '.nsp:'):
        k = romfs_rel.rfind(ext)
        if k >= 0:
            rest = romfs_rel[k + len(ext):]
            for sel in ('base',):
                if rest == sel or rest.startswith(sel + '/'): return sel
            if rest.startswith('update/'):
                v = rest[len('update/'):].split('/', 1)[0]
                if v.isdigit(): return f'update/{int(v)}'
            if rest.startswith('addon/'): return rest.split('/', 2)[0] + '/' + rest.split('/', 2)[1].lower()
    try: v = int(version)
    except ValueError: v = 0
    return 'base' if v == 0 else f'update/{v}'


def nacp_languages(n):
    """The game's control.nacp SupportedLanguageFlag (bit i: the NACP's i-th language, en-US first), from the .nup's meta blocks (record type 2, the control data;
    a packer from 2026-11-04 on writes every type one lower, so a type 0 record anywhere means the shifted numbers): the newest update's, else the base's; 0 unknown"""
    import nup
    def block(p):
        f = nup.PKG.unpack_from(n.toc, n.o_pkg + nup.PKG.size * p.index); moff, msize = f[9], f[10]
        if not moff or not msize or msize > 8 << 20: return b''
        with open(n.path, 'rb') as fh: fh.seek(moff); return fh.read(msize)
    def recs(b):
        o = 0
        while o + 8 <= len(b):
            t, ln = struct.unpack_from('<H', b, o)[0], struct.unpack_from('<I', b, o + 4)[0]
            if ln > len(b) - o - 8: break
            yield t, b[o + 8:o + 8 + ln]; o += 8 + ln
    base = next((p for p in n.packages if p.kind == nup.BASE), None)
    upd = max((p for p in n.packages if p.kind == nup.UPDATE), key=lambda p: p.version, default=None)
    blocks = [b for b in (block(upd) if upd else b'', block(base) if base else b'')]
    shift = 1 if any(t == 0 for b in blocks for t, _ in recs(b)) else 0
    for b in blocks:
        for t, d in recs(b):
            if t + shift == 2 and len(d) >= 0x3030:
                v = struct.unpack_from('<I', d, 0x302C)[0]
                if v: return v
    return 0


# ---------- the frame rate (the Android app's FrameRateCaps, Prefs.paceCap / fpsCap and GameActivity.settingsEnv, peanuts 0.1.11) ----------
# The host applies a profile's fps_target and fps_limit from profile.bin itself; what the app adds at start, and this did not, is the reviewed FPSLocker rows
# (DM_FPSLOCKER: engine memory writes such as Unreal's FixedFrameRate and rhi.SyncInterval) and the player's own cap. DRAGON BALL: Sparking! ZERO's code is cut to
# step its fights at 60 Hz, and without DM_FPSLOCKER its engine stayed at its own 30 fps: half the frames for the same steps, the game in slow motion.
# A choice is stored as the app stores it: GAME_OWNED (-2), 0 (60 fps on the frame limit list, the game's own on the fps_target list), or a rate; None = not chosen
GAME_OWNED = -2


class FpsProfile:
    """The frame rate fields of a game.tsv (android/app/build.gradle nxProfiles, Profile.java)"""
    def __init__(self, tid):
        self.tid = tid
        d = ENGINE / 'dm' / 'games' / tid
        rows = {}
        t = d / 'game.tsv'
        if t.is_file():
            for line in t.read_text(encoding='utf-8', errors='replace').splitlines():
                c = line.split('\t')
                while len(c) > 1 and c[-1] == '': c.pop()   # Groovy's split drops trailing empty fields
                rows.setdefault(c[0], []).append(c)
        self.known = t.is_file()
        r = lambda k: rows.get(k, [])
        first = lambda k: (r(k)[0][1].strip() if r(k) and len(r(k)[0]) > 1 else '')
        self.decoupled = bool(r('fps_decouple'))
        v = first('fps_limit'); self.fps_limit = int(v) if v.isdigit() else 0
        self.present_only = bool(r('fps_limit_present'))
        v = first('fps_target'); self.fps_target = int(v) if v.isdigit() else 0
        pp = d / 'patches.py'
        self.steps_rows = bool(r('fps_steps')) or (self.fps_target > 0 and pp.is_file() and re.search(r'(?m)^\s*FRAME_STEP\s*=', pp.read_text(errors='replace')) is not None)
        v = first('fps_limit_max'); self.fps_limit_max = int(v) if v in ('90', '120') else 60
        self.fps_locker = ';'.join(','.join(c[1:6]) for c in r('fpslocker') + r('fps_memory') if len(c) == 6)
        self.fps_locker_plan = ';'.join(','.join(c[1:5]) for c in r('fpslocker_plan') + r('fps_plan') if len(c) == 5)
        self.fps_limit_min = 30 if first('fps_limit_min') == '30' else 20
        self.fps_modes = first('fps_modes') if len(r('fps_modes')) == 1 else ''
        self.fps_plan_120 = ';'.join(','.join(c[1:5]) for c in r('fps_plan_120') if len(c) == 5)
        self.elapsed_frame_step = bool(r('fps_step_elapsed'))
        self.owned_by_default = bool(r('fps_owned_default'))
        self.thermal_cap = bool(r('thermal_cap'))

    def opt_in_present_rate(self): return self.present_only and self.fps_limit == 0 and not self.decoupled
    def mode_caps(self):
        if not self.fps_modes: return []
        vals = [int(x) for x in self.fps_modes.split(',')]
        return [GAME_OWNED] + [0 if v == 60 else v for v in reversed(vals)]
    def fps_mode(self, selected):
        value = 0 if selected in (60, -1) else selected
        if not self.fps_modes: return value
        return value if value in self.mode_caps() else 0
    def plan_matches(self, main_build):
        if not self.fps_locker_plan or not main_build: return True
        return any(row.startswith(main_build + ',') for row in self.fps_locker_plan.split(';'))
    def uses_mode_target(self): return bool(self.fps_plan_120) or (bool(self.fps_modes) and not self.fps_locker and not self.fps_locker_plan)
    def mode_target(self, selected): m = self.fps_mode(selected); return 0 if m == 120 else 30 if m == 30 else 60
    def mode_env(self, selected):
        high = self.fps_mode(selected) == 120
        rate = 120 if high else 30 if self.fps_mode(selected) == 30 else 60
        return [f'DM_FPSLOCKER_PLAN={self.fps_plan_120 if high else ""}', f'DM_FPSLOCKER={self.fps_locker if high else ""}', f'DM_FPSLOCKER_INTERVAL={1 if high else 0}',
                f'DM_FPS_TARGET={self.mode_target(selected)}', f'DM_FPS_LIMIT={rate}', 'DM_PRESENT_INTERVAL=game', f'DM_PRESENT_HZ={120 if high else 60}', f'DM_VSYNC_HZ={120 if high else 60}']

    # FrameRateCaps
    def limited(self): return self.decoupled or self.fps_limit > 0 or self.opt_in_present_rate() or self.owned_by_default
    def steps(self): return self.steps_rows and not self.elapsed_frame_step and ',time_ratio_f32,' not in self.fps_locker and ',clock,-,1' not in self.fps_locker_plan
    def owned_before(self): return self.opt_in_present_rate() or self.owned_by_default
    def pace_max(self): return self.fps_limit_max if not self.decoupled and (self.fps_limit > 0 or self.opt_in_present_rate()) else 60
    def pace_caps(self):
        if self.fps_modes: return self.mode_caps()
        if self.steps() or ',vsync_u32,' in self.fps_locker: return [GAME_OWNED, 0, 30, 20]
        m = self.pace_max()
        allr = [GAME_OWNED, 120, 90, 0, 45, 40, 30, 20] if m >= 120 else [GAME_OWNED, 90, 0, 45, 40, 30, 20] if m >= 90 else [GAME_OWNED, 0, 45, 40, 30, 20]
        return allr if self.fps_limit_min <= 20 else [v for v in allr if v <= 0 or v >= self.fps_limit_min]
    def default_limit(self):
        c = self.pace_caps(); return 0 if 0 in c else 30 if 30 in c else GAME_OWNED
    def target_caps(self):
        out = []
        for v in (0, 120, 90, 60, 45, 40, 30, 20, 15):
            ok = v == 0 or (v <= 60 and v in (60, 30, 20, 15))   # 40 / 45: only where the host's engine rows hold them (fps_rates), not known here
            if ok and v > 0 and self.fps_modes: ok = str(v) in self.fps_modes.split(',')
            if ok: out.append(v)
        return out


def _normalize(value, maximum):
    if value == GAME_OWNED: return GAME_OWNED
    if maximum >= 120 and value >= 120: return 120
    if maximum >= 90 and value >= 90: return 90
    return 0 if value <= 0 or value >= 60 else 45 if value >= 45 else 40 if value >= 40 else 30 if value >= 30 else 20


def _on_screen(stored, hz):
    mx = max(60, hz)
    return (mx if mx > 60 else 0) if stored > 60 and stored > mx else stored


def _limit_rate(stored, hz): v = _on_screen(stored, hz); return v if v > 0 else 60


def _target_cap(stored, offered):
    if stored <= 0: return stored
    best = max((v for v in offered if 0 < v <= stored), default=0)
    low = min((v for v in offered if v > 0), default=0)
    return best or low or stored


def fps_choices(p):
    """-> (the list kind, [(value, label)], the default's value): what Game settings and the in-game menu offer (SidePanel / GameSettings)"""
    if p.limited():
        return 'limit', [(v, 'Game owned' if v == GAME_OWNED else f'{60 if v <= 0 else v} fps') for v in p.pace_caps()], pace_cap(p, None)
    return 'target', [(v, 'Game owned' if v == 0 else f'{v} fps') for v in p.target_caps()], fps_cap(p, None)


def pace_cap(p, chosen):
    """Prefs.paceCap (no recommended cap and no main-screen default here: the profile's limit, else FrameRateCaps.defaultLimit for opt-in pacing)"""
    owned = p.owned_before()
    default = p.default_limit() if owned else -1
    v = _normalize(chosen if chosen is not None else (p.fps_limit if p.fps_limit > 0 and not owned else default), p.pace_max())
    if p.fps_modes: return p.fps_mode(v)
    return p.fps_limit_min if 0 < v < p.fps_limit_min else v


def fps_cap(p, chosen):
    """Prefs.fpsCap for a game on the fps_target list: its own cap, else -1 (the host starts at the profile's fps_target) or 60"""
    v = chosen if chosen is not None else (-1 if p.fps_target > 0 else 60)
    return _target_cap(v, p.target_caps())


def fps_env(p, chosen, main_build, hz):
    """GameActivity.settingsEnv's frame rate lines -> (env lines, owned at start, a note). chosen: the player's stored cap or None. Frame-rate variants (Animal
    Crossing's speed fix) and Hold 60 fps are not handled here: such games start as the host's defaults have them"""
    env = []
    mode = _on_screen(pace_cap(p, chosen), hz)
    has_plan = p.plan_matches(main_build)
    owned = not has_plan or (p.limited() and mode == GAME_OWNED)
    if not p.fps_plan_120 and (p.fps_locker or p.fps_locker_plan) and not owned: env.append('DM_FPSLOCKER_INTERVAL=1')
    if has_plan and p.fps_locker_plan: env.append('DM_FPSLOCKER_PLAN=' + p.fps_locker_plan)
    if not p.fps_plan_120 and p.fps_locker and not owned: env.append('DM_FPSLOCKER=' + p.fps_locker)
    if owned: env.append('DM_MAIN_HANDOFF_NOTIFY=0')   # upstream b485d7d
    if owned:
        env += ['DM_FPSLOCKER=', 'DM_FPSLOCKER_OWNED=1', 'DM_FPSLOCKER_INTERVAL=0', 'DM_FPS_TARGET=0', 'DM_FPS_LIMIT=0',
                'DM_PRESENT_INTERVAL=game', 'DM_PRESENT_HZ=60', 'DM_VSYNC_HZ=60', 'DM_FPS_DECOUPLE=0']
    elif p.fps_plan_120:
        env += p.mode_env(mode)
    elif p.decoupled:
        env += ['DM_PRESENT_INTERVAL=display', f'DM_PRESENT_HZ={hz}', 'DM_FPS_TARGET=0', f'DM_FPS_LIMIT={_limit_rate(pace_cap(p, chosen), hz)}']
    elif p.limited():
        if p.uses_mode_target(): env.append(f'DM_FPS_TARGET={p.mode_target(mode)}')
        mx = p.pace_max()
        if mx > 60 or p.opt_in_present_rate():
            h = max(60, min(mx, hz))
            env += [f'DM_PRESENT_HZ={h}', f'DM_VSYNC_HZ={h}']
            if not p.elapsed_frame_step: env.append('DM_FPS_TARGET=0')
            if p.opt_in_present_rate() or p.elapsed_frame_step: env.append('DM_PRESENT_INTERVAL=display')
        if chosen is not None or p.owned_before(): env.append(f'DM_FPS_LIMIT={_limit_rate(pace_cap(p, chosen), hz)}')
    else:
        cap = fps_cap(p, chosen)
        if cap >= 0: env.append(f'DM_FPS_TARGET={cap}')
    if p.elapsed_frame_step: env.append('DM_FPS_ELAPSED_STEP=1')   # upstream b485d7d
    if p.thermal_cap: env.append('DM_THERMAL_CAP=1')
    kind, ch, _ = fps_choices(p)
    running = GAME_OWNED if owned else (mode if kind == 'limit' else fps_cap(p, chosen))
    # what peanuts-run's in-game menu offers and does (pnl_menu.c): the list, the cap the game started with, and whether a pick also selects an engine mode
    env += [f'PNL_FPS_LIST={kind}', 'PNL_FPS_CHOICES=' + ','.join(str(v) for v, _ in ch), f'PNL_FPS_START={running}', f'PNL_FPS_OWNED_AT_START={1 if owned else 0}',
            f'PNL_FPS_MODE_TARGET={1 if p.uses_mode_target() else 0}', f'PNL_FPS_PLAN120={1 if p.fps_plan_120 else 0}', f'PNL_FPS_HZ={hz}']
    note = f'{kind} list, {"chosen " + str(chosen) if chosen is not None else "default"} -> ' + ('Game owned' if owned else f'{running}') + (', FPSLocker rows' if p.fps_locker and not owned else '')
    return env, owned, note


def fps_caps_cmd(tid):
    """pnl_tool.py fps-caps <title id>: the launcher's Game settings › Frame rate cap. Lines: "list <limit|target>", "default <value>", then "<value>\t<label>" """
    p = FpsProfile(tid)
    kind, ch, dflt = fps_choices(p)
    print(f'list {kind}'); print(f'default {dflt}')
    for v, label in ch: print(f'{v}\t{label}')
    return 0


def profile_env(gt, main_build):
    """The rest of the environment the Android app's start gives the host from the game's profile (upstream's profile_env, christianball123 b485d7d):
    Unreal's allocator rows, the engine frame-limit rows, the dynamic-resolution floors and the aspect plan. The frame rate itself (FPSLocker rows,
    the frame limit, the player's cap) is fps_env's, which this fork already had with the launcher's Frame rate cap"""
    rows = {}
    for l in gt.read_text(encoding='utf-8', errors='replace').splitlines():
        c = [x.strip() for x in l.split('\t')]
        if c[0] and not c[0].startswith('#'): rows.setdefault(c[0], []).append(c)
    def join(keys, n):
        return ';'.join(','.join(c[1:n]) for k in keys for c in rows.get(k, []) if len(c) == n)
    mb = main_build[:32].lower()
    def matches(spec): return not spec or not mb or any(r.startswith(mb + ',') for r in spec.split(';'))
    out = []
    v = join(('ue_malloc',), 7)
    if v: out.append(f'DM_UE_MALLOC={v}')
    v = join(('fps_lock',), 7)
    if v: out.append(f'DM_FPS_LOCK_ROWS={v}')
    v = join(('drs_floor',), 6)
    if v: out.append(f'DM_DRS_FLOOR_ROWS={v}')
    v = join(('aspect_plan',), 5)
    if v and matches(v): out.append(f'DM_ASPECT_PLAN={v}')
    # An option the profile recommends on every driver whose work is code words (option, option_patch, recommend): on, as Android starts it
    # (Profile.buildOptionsEnv). Only the options named here: Luigi's Mansion 3 at a fixed docked resolution (its changing one filled the Thor's
    # memory with images, 8 GB, and the game stalled: the profile's README)
    for opt in ('DM_LM3_FIXED_RES',):
        if ['recommend', 'any', f'option.{opt}=on'] not in [c[:3] for c in rows.get('recommend', [])]: continue
        v = ';'.join(f'{c[2]},m{c[3]},{c[4]},{c[5]}' for c in rows.get('option_patch', []) if len(c) == 6 and c[1] == opt)
        if v and matches(v): out += [f'{opt}=1', f'DM_OPTION_PATCHES={v}']
    return out


def launch(pack_dir, nup_path, data, fps=None, hz=60):
    import nup
    pack_dir, nup_path, data = Path(pack_dir).resolve(), Path(nup_path).resolve(), Path(data).resolve()
    rows, one = read_pack(pack_dir)
    tid = one('title_id').upper()
    for m in one('modules').split():
        if not (pack_dir / f'{m}.patched.bin').is_file(): fail(f'the build has no {m}.patched.bin: build the game again')
    if not nup_path.is_file(): fail(f'the game file {nup_path} is gone: build the game again')
    out = [f'PNL_TITLE_ID={tid}', f'PNL_NAME={one("name")}', f'PNL_VERSION={one("version")}']
    if one('romfs') == 'nsp-direct.tsv:romfs':
        sys.path.insert(0, str(ENGINE / 'dm' / 'peanuts'))
        import nsp_romfs
        m = nsp_romfs.parse_manifest(nup_path)
        if m.title_id != tid or str(m.version) != one('version') or not m.base:
            fail('Direct files do not match the build. Build the game again.')
        keys = os.environ.get('NX_KEYS')
        if not keys or not Path(keys).is_file(): fail('Select prod.keys in Settings to play direct builds.')
        addons = {idx: path for idx, (_, path) in m.aoc.items()}
        for path in [m.base, m.update, *addons.values()]:
            if path and not Path(path).is_file(): fail(f'Restore {path} or rebuild from the new location.')
        out += [f'DM_NX_KEYS={keys}', f'DM_ROMFS={m.romfs_spec()}']
        nacp = nup_path.parent / (f'updates/{m.version}' if m.version else 'base') / 'control/control.nacp'
        if nacp.is_file() and nacp.stat().st_size >= 0x3030:
            out.append(f'PNL_NACP_LANGS={struct.unpack_from("<I", nacp.read_bytes(), 0x302C)[0]:x}')
        suffix = 'nsp'
    else:
        n = nup.Nup(str(nup_path))
        sel = selector_of(one('romfs'), one('version'))
        pkg = next((p for p in n.packages if p.selector == sel), None)
        if pkg is not None and pkg.romfs == nup.NONE and sel.startswith('update/'):   # an update without a RomFS of its own: the base's
            pkg = next((p for p in n.packages if p.kind == nup.BASE), None); sel = 'base'
        if pkg is None or pkg.romfs == nup.NONE: fail(f'{nup_path.name} has no RomFS in {sel}: build the game again')
        out.append(f'DM_ROMFS={nup_path}:{sel}/romfs')
        try: out.append(f'PNL_NACP_LANGS={nacp_languages(n):x}')   # the game's languages: the launcher gives it one it has (Xenoblade Chronicles 3's European release crashed given en-US)
        except Exception: pass
        addons = {p.title_id & 0xFFF: nup_path for p in n.packages if p.kind == nup.ADDON and p.romfs != nup.NONE}
        suffix = 'nup'
    app = one('application') or tid
    out.append(f'PNL_SAVE_ID={app.upper()}')
    # the main module's whole build ID (dev.peanuts.build.GameEnv.ensureBuildId): a companion's reader module may list whole IDs and refuse the 8-byte prefix the host has
    main_id = next((v.partition('=')[2] for v in rows.get('build', []) if v.partition('=')[0] == 'main'), '')
    if len(main_id) >= 16 and all(c in '0123456789abcdefABCDEF' for c in main_id): out.append(f'PN_BUILD_ID={main_id.upper()}')
    try:
        fenv, _, fnote = fps_env(FpsProfile(tid), fps, main_id, hz)
        out += fenv; out.append(f'PNL_FPS_NOTE={fnote}')
    except Exception as e: out.append(f'PNL_FPS_NOTE=not worked out ({type(e).__name__}: {e})')
    # add-ons: DM_AOC_DIR holds <index>.nup → the .nup that has that add-on (Pack.aocLinks); the old links go first
    aoc = data / 'aoc' / tid
    aoc.mkdir(parents=True, exist_ok=True)
    for f in aoc.iterdir():
        if f.is_symlink() or f.is_file(): f.unlink()
    linked = 0
    for v in rows.get('aoc', []):
        idx, _, _rel = v.partition('\t')
        if idx.isdigit() and int(idx) in addons:
            os.symlink(str(addons[int(idx)]), str(aoc / f'{int(idx)}.{suffix}')); linked += 1
    out.append(f'DM_AOC_DIR={aoc}')
    out.append(f'PNL_ADDONS={linked}')
    # the generic host's runtime profile (android/app/build.gradle genProfiles, GenericProfile.envLines): profile.bin (a modded build's own beside the pack wins), the
    # prewarm seed, the program pairs (16 bytes a row) and the profile's program list
    prof = data / 'profiles'; prof.mkdir(parents=True, exist_ok=True)
    pbin = pack_dir / 'profile.bin'
    if not pbin.is_file():
        import gen_runtime_profile as g
        pbin = prof / f'{tid}.profile.bin'
        sys.argv = ['gen_runtime_profile.py', 'profile', tid, str(pbin)]
        try: g.main()
        except SystemExit as e:
            if e.code not in (None, 0): fail(f'no runtime profile for {tid} (gen_runtime_profile.py: {e.code})')
    seed = prof / f'{tid}.seed'
    gdir = ENGINE / 'dm' / 'games' / tid
    if not (gdir / 'game.tsv').is_file():   # an experimental profile (Try it anyway, DM_GAMES_DIR): its tables, and the shaders its library lacks saved for its next split
        for d in os.environ.get('DM_GAMES_DIR', '').split(os.pathsep):
            if d and (Path(d) / tid / 'game.tsv').is_file():
                gdir = Path(d) / tid
                if os.environ.get('PNL_SHDUMP', '1') != '0': out.append(f'DM_NVN_SHDUMP={Path(d) / (tid + ".shdump")}')
                break
    src = gdir / 'vk_prewarm.bin'
    seed.write_bytes(src.read_bytes() if src.is_file() else b'')
    pairs, seen = bytearray(), set()
    for t in ('shader_pairs.tsv', 'pso_pairs.tsv'):
        f = gdir / t
        if not f.is_file(): continue
        for l in f.read_text(encoding='utf-8', errors='replace').splitlines():
            c = l.strip().split()
            if l.startswith('#') or len(c) < 2: continue
            if all(len(x) == 16 and all(ch in '0123456789abcdefABCDEF' for ch in x) for x in c[:2]) and (c[0] + c[1]).lower() not in seen:
                seen.add((c[0] + c[1]).lower()); pairs += bytes.fromhex(c[0] + c[1])
    pf = prof / f'{tid}.pairs'; pf.write_bytes(bytes(pairs))
    progs = gdir / 'vk_programs.bin'
    pg = prof / f'{tid}.programs'
    if progs.is_file() and progs.stat().st_size % 64 == 0: pg.write_bytes(progs.read_bytes())
    elif pg.exists(): pg.unlink()
    gt = gdir / 'game.tsv' if (gdir / 'game.tsv').is_file() else pack_dir / 'game.tsv'
    if gt.is_file():
        try: out += profile_env(gt, main_id)
        except Exception as e: print(f'# profile rows not read: {e}', file=sys.stderr)
    if os.environ.get('PNL_FPS_PATCH') == '1':   # Game settings > 60 fps patch
        try:
            import pnl_fps
            got, why = pnl_fps.start_env(data, tid, main_id, (pack_dir / 'main.patched.bin').read_bytes(), gt.read_text(encoding='utf-8', errors='replace') if gt.is_file() else '')
        except Exception as e: got, why = [], f'{type(e).__name__}: {e}'
        out += got or ['PNL_FPS_NOTE=' + why.replace('\n', ' ')]
    out += [f'DM_PROFILE_PATH={pbin}', f'DM_PROFILE_SEED={seed if seed.stat().st_size else ""}',
            f'DM_PROFILE_PAIRS={pf if pairs else ""}', f'DM_PROFILE_PROGRAMS={pg if pg.is_file() else ""}']
    print('\n'.join(out))


def fps_patch(pack_dir, tid, data):
    """Game settings > 60 fps patch, turned on: the build's file of FPSLocker's collection, and whether it can be used (pnl_fps.py)"""
    import pnl_fps
    pack_dir, data = Path(pack_dir), Path(data); rows, one = read_pack(pack_dir)
    main_id = next((v.partition('=')[2] for v in rows.get('build', []) if v.partition('=')[0] == 'main'), '')
    if len(main_id) < 32: print('state=error\nwhy=this build of the game does not say its version: build it again'); return
    gts = [ENGINE / 'dm' / 'games' / tid / 'game.tsv'] + [Path(d) / tid / 'game.tsv' for d in os.environ.get('DM_GAMES_DIR', '').split(os.pathsep) if d] + [pack_dir / 'game.tsv']
    tsv = next((g.read_text(encoding='utf-8', errors='replace') for g in gts if g.is_file()), '')
    if not pnl_fps.fetch(data, tid, main_id, tsv): return
    got, why = pnl_fps.start_env(data, tid, main_id, (pack_dir / 'main.patched.bin').read_bytes(), tsv)
    print('state=ok' if got else f'state=error\nwhy={why}')


def probe_nup(path):
    import nup
    n = nup.Nup(path)
    base = next((p for p in n.packages if p.kind == nup.BASE), None)
    upd = max((p for p in n.packages if p.kind == nup.UPDATE), key=lambda p: p.version, default=None)
    main = base or upd or n.packages[0]
    app = main.title_id & ~0xFFF if main.kind != nup.ADDON else (main.title_id - 0x1000) & ~0xFFF
    print(f'title {main.title_id:016X}')
    print(f'app {app:016X}')
    print(f'version {upd.version if upd else (base.version if base else 0)}')
    print(f'addons {sum(1 for p in n.packages if p.kind == nup.ADDON)}')
    name = Path(path).name
    for tag in ('[', '.nup'):
        k = name.find(tag)
        if k > 0: name = name[:k]
    print(f'name {name.strip()}')


def probe_dump(folder):
    """A Switch 2 game's dump folder (Cherry Native's layout: base/[program/<n>/]exefs, updates/<version>/, dlc/): its title ID from main.npdm, the newest update, its name"""
    f = Path(folder)
    npdm = next((p for p in (f / 'base/program/0/exefs/main.npdm', f / 'base/exefs/main.npdm') if p.is_file()), None)
    if npdm is None: fail(f'{f} has no base/exefs/main.npdm')
    b = npdm.read_bytes()
    if b[:4] != b'META' or len(b) < 0x78: fail(f'{npdm} is not an NPDM')
    aci = struct.unpack_from('<I', b, 0x70)[0]
    if b[aci:aci + 4] != b'ACI0': fail(f'{npdm} has no ACI0')
    tid = struct.unpack_from('<Q', b, aci + 0x10)[0]
    vers = [int(d.name) for d in (f / 'updates').iterdir() if d.is_dir() and d.name.isdigit()] if (f / 'updates').is_dir() else []
    ver = max(vers, default=0)
    name = ''
    for c in ([f / f'updates/{ver}/program/0/control/control.nacp', f / f'updates/{ver}/control/control.nacp'] if ver else []) + [f / 'base/program/0/control/control.nacp', f / 'base/control/control.nacp']:
        if c.is_file():
            d = c.read_bytes()
            for i in range(16):
                t = d[i * 0x300:i * 0x300 + 0x200].split(b'\0', 1)[0].decode('utf-8', 'replace').strip()
                if t: name = t; break
            if name: break
    print(f'title {tid:016X}')
    print(f'app {tid & ~0xFFF:016X}')
    print(f'version {ver}')
    print(f'name {name or f.name}')


def s2_launch(pack_dir, game, data, generic=False):
    """A Switch 2 game's start (Cherry Native's GameActivity.start and Pack.romfsPath / aocLinks): DM_ROMFS, the add-on links in DM_AOC_DIR, each program's
    RomFS (DM_ROMFS_PROGRAM_<i>) and the save's title, as KEY=value lines"""
    pack_dir, game, data = Path(pack_dir).resolve(), Path(game).resolve(), Path(data).resolve()
    rows, one = read_pack(pack_dir)
    tid = one('title_id').upper()
    for m in one('modules').split():
        if not (pack_dir / f'{m}.patched.bin').is_file(): fail(f'the build has no {m}.patched.bin: build the game again')
    is_nup = game.is_file()
    if not is_nup and not game.is_dir(): fail(f'the game {game} is gone: put it back or build the game again')
    top = game.parent if is_nup else game
    def where(rel):   # a pack.tsv path: <name>.nup:<package>/... names this game's .nup (or another .nup beside it); a folder's, a path inside it
        k = rel.find('.nup:')
        if k < 0: return str(top / rel)
        name = rel[:k + 4]
        f = game if is_nup and (name == game.name or not (top / name).is_file()) else top / name
        return f'{f}:{rel[k + 5:]}'
    out = [f'PNL_TITLE_ID={tid}', f'PNL_NAME={one("name")}', f'PNL_VERSION={one("version")}', f'DM_ROMFS={where(one("romfs"))}']
    for v in rows.get('romfs_program', []):
        i, _, rel = v.partition('\t')
        if i.isdigit(): out.append(f'DM_ROMFS_PROGRAM_{int(i)}={where(rel)}')
    aoc = data / 'aoc' / tid
    aoc.mkdir(parents=True, exist_ok=True)
    for f in aoc.iterdir():
        if f.is_symlink() or f.is_file(): f.unlink()
    linked = 0
    for v in rows.get('aoc', []):
        idx, _, rel = v.partition('\t')
        if not idx.isdigit(): continue
        k = rel.find('.nup:')
        if k >= 0:
            target = where(rel).partition('.nup:')[0] + '.nup'
            if Path(target).is_file(): os.symlink(target, str(aoc / f'{int(idx)}.nup')); linked += 1
        elif (top / rel).is_dir(): os.symlink(str(top / rel), str(aoc / str(int(idx)))); linked += 1
    out += [f'DM_AOC_DIR={aoc}', f'PNL_ADDONS={linked}', f'PNL_SAVE_ID={(one("application") or tid).upper()}']
    # A generated profile (Asterwake's shared host, nxhost_generic): the pack's game.tsv and what it must match, as Native.configure hands them over on Android.
    # generic: the launcher runs the shared host on a pack made with one of Asterwake's own profiles (aw-profile): the runtime part of that game.tsv, as the
    # shared host reads a generated one (android/host/generic/generic_profile.c: one build row, provisional 1, graphics nvn), goes into game.generic.tsv
    gt = pack_dir / 'game.tsv'
    lines = gt.read_text(encoding='utf-8', errors='replace').splitlines() if gt.is_file() else []
    want = 'v' + one('version')
    if any(l.split('\t')[:2] == ['provisional', '1'] for l in lines):
        prof = gt
    elif generic and lines:
        kv, builds = {}, []
        for l in lines:
            c = l.split('\t')
            if len(c) < 2 or l.startswith('#'): continue
            if c[0] == 'build': builds.append(c)
            else: kv.setdefault(c[0], c[1].strip())
        b = [c for c in builds if c[1].strip() == want]
        if not b: fail(f'Asterwake\'s profile of this game has no build {want}: press Build again')
        g = [f'title_id\t{tid}', f'program_id\t{kv.get("program_id", tid)}', f'modules\t{one("modules")}']
        for k in ('mem_reserve', 'mem_alias', 'mem_stack', 'app_pool'):
            if k not in kv: fail(f'Asterwake\'s profile of this game has no {k}')
            g.append(f'{k}\t{kv[k]}')
        g += [f'sys_resource\t{kv.get("sys_resource", "0x2000000")}', f'mem_used\t{kv.get("mem_used", "0x4000000")}',
              f'op_mode\t{"handheld" if kv.get("op_mode") == "handheld" else "console"}', '\t'.join(x.strip() for x in b[0]), 'provisional\t1', 'graphics\tnvn']
        prof = pack_dir / 'game.generic.tsv'
        prof.write_text('\n'.join(g) + '\n', encoding='utf-8')
    else:
        prof = None
    if prof is not None:
        out += [f'DM_GENERIC_PROFILE={prof}', f'DM_GENERIC_TITLE={tid}', f'DM_GENERIC_MODULES={one("modules")}',
                'DM_GENERIC_BUILD=' + want + '\t' + '\t'.join(rows.get('build', []))]
    print('\n'.join(out))


def aw_profile(tid, url, commit, root):
    """Asterwake's own profile of a Switch 1 game (dm/games/<title id>/ at the engine's commit), downloaded into <root>/<title id>/ for the shared host's packer
    (DM_GAMES_DIR): the release ships the hosts of a few games only, and a game's own profile has its shader tables, which a survey of the game may not find.
    Prints "hand=1" (in place), "hand=0" (Asterwake has none) or "hand=?" (GitHub could not be reached: the packer surveys the game instead)"""
    import re, subprocess
    tid = tid.upper(); root = Path(root); d = root / tid; stamp = d / '.aw-hand'
    if (d / 'game.tsv').is_file() and stamp.is_file() and stamp.read_text().strip() == commit: print('hand=1'); return 0
    m = re.match(r'https://github\.com/([^/]+)/([^/.]+)', url)
    if not m: print('hand=?'); return 0
    def get(u, dst=None):
        args = ['curl', '-sSL', '--retry', '2', '--connect-timeout', '20', '--max-time', '600', '-H', 'User-Agent: peanuts-native-linux', '-w', '%{http_code}']
        if dst is None: args += ['-H', 'Accept: application/vnd.github+json']
        r = subprocess.run(args + ['-o', str(dst) if dst else '-', u], capture_output=True)
        if r.returncode: return None, b''
        body, code = r.stdout[:-3], r.stdout[-3:].decode(errors='replace')
        return code, body
    code, body = get(f'https://api.github.com/repos/{m.group(1)}/{m.group(2)}/contents/dm/games/{tid}?ref={commit}')
    if code == '404': print('hand=0'); return 0
    try: items = json.loads(body) if code == '200' else None
    except ValueError: items = None
    if not isinstance(items, list) or not any(i.get('name') == 'game.tsv' for i in items): print('hand=0' if isinstance(items, list) else 'hand=?'); return 0
    tmp = root / f'.{tid}.download'
    shutil.rmtree(tmp, ignore_errors=True); tmp.mkdir(parents=True)
    for i in items:
        if i.get('type') != 'file': continue
        name = i['name']
        if '/' in name or name.startswith('.'): continue
        raw = f'https://raw.githubusercontent.com/{m.group(1)}/{m.group(2)}/{commit}/dm/games/{tid}/{name}'
        code, _ = get(raw, tmp / name)
        if code != '200' or (tmp / name).stat().st_size != i.get('size', -1):
            shutil.rmtree(tmp, ignore_errors=True); print(f'{name}: download failed ({code})', file=sys.stderr); print('hand=?'); return 0
    (tmp / '.aw-hand').write_text(commit + '\n')
    shutil.rmtree(d, ignore_errors=True); os.replace(tmp, d)
    print('hand=1'); return 0


def catalog(src, dst):
    d = json.loads(Path(src).read_text(encoding='utf-8'))
    lines = []
    for gm in d.get('games', []):
        builds = ','.join(f'{b.get("display") or b.get("number")}={b.get("number")}' for b in gm.get('builds', []))
        name = gm.get('name', '').replace('\t', ' ')
        lines.append('\t'.join([gm['title_id'].upper(), name, builds, '1' if gm.get('companion') else '0']))
    # the profiles in dm/games that games.json leaves out (upstream's release list, peanuts/release-titles.txt, names what its APK ships): the build engine has them, so
    # without a row here such a game was sent to Try it anyway, which stops at a game that has a profile (Hyrule Warriors: Definitive Edition). Marked in the fifth column
    listed = {l.split('\t')[0] for l in lines}
    for f in sorted(Path(src).resolve().parent.parent.glob('dm/games/01*/game.tsv')):
        tid = f.parent.name.upper()
        if len(tid) != 16 or tid in listed or int(tid, 16) & 0x1FFF: continue   # (a program of a game of several is not a game of its own)
        kv, builds = {}, []
        for l in f.read_text(encoding='utf-8').splitlines():
            c = l.split('\t')
            if len(c) >= 2 and c[0] == 'name': kv['name'] = c[1].strip()
            if len(c) >= 3 and c[0] == 'build' and c[1][:1] == 'v' and c[1][1:].isdigit(): builds.append(f'{c[1] if c[2].strip() in ("", "?") else c[2].strip()}={c[1][1:]}')
        if builds: lines.append('\t'.join([tid, kv.get('name') or tid, ','.join(builds), '0', '1']))
    Path(dst).write_text('# title id\tname\tbuilds (display=version number)\tcompanion\tnot on the release list\n' + '\n'.join(lines) + '\n', encoding='utf-8')
    print(f'{len(lines)} games')


# ---- mod ports (the game's profile: dm/games/<title id>/mod_ports/<port>.tsv; Peanuts Native's ModPort, run by builder/modport/PnlModPort.java) ----
def _glob(g):
    import re
    out, i = '', 0
    while i < len(g):
        if g[i] == '*' and i + 1 < len(g) and g[i + 1] == '*': out += '.*'; i += 2; continue
        out += '[^/]*' if g[i] == '*' else re.escape(g[i]); i += 1
    return re.compile(out)


def _recipe_rows(path):
    rows = []
    for line in path.read_text(encoding='utf-8').splitlines():
        l = line.split('#', 1)[0].replace('\r', '')
        if l.strip(): rows.append([c.strip() for c in l.split('\t')])
    return rows


def _mod_files(root):
    out = []
    for dp, _, fns in os.walk(root):
        for f in fns: out.append(Path(dp, f).relative_to(root).as_posix())
    return out


def find_port(tid, root):
    """The game's mod port whose every match row the mod (its root: the folder with romfs/) has; None: none"""
    d = ENGINE / 'dm' / 'games' / tid / 'mod_ports'
    if not d.is_dir(): return None
    files = _mod_files(root)
    for r in sorted(d.glob('*.tsv')):
        ms = [c[1] for c in _recipe_rows(r) if c[0] == 'match' and len(c) > 1]
        if ms and all(any(f == m or f.startswith(m.rstrip('/') + '/') for f in files) for m in ms): return r
    return None


def game_files_for_port(recipe, root, game_nup, out):
    """The files of the game's RomFS the port reads (the archives its rows edit, message archives for songs, gamefile rows, the extra tracks' sound
    banks), out of the game's .nup (its newest update with a RomFS, else the base) into out at their RomFS paths. False: no game file to read"""
    import nup, pnl_mods
    direct = None
    if pnl_mods.is_direct(game_nup):   # a direct build, or a game not built yet: out of its .nsp / .xci
        try: direct = pnl_mods.Direct(str(game_nup))
        except Exception as e: print(f'note=the game file could not be read: {e}'); return False
        sel = 'its .nsp'
    else:
        if not game_nup or not Path(game_nup).is_file(): return False
        n = nup.Nup(str(game_nup))
        upd = max((p for p in n.packages if p.kind == nup.UPDATE and p.romfs != nup.NONE), key=lambda p: p.version, default=None)
        sel = f'update/{upd.version}' if upd else 'base'
    rows, files = _recipe_rows(recipe), _mod_files(root)
    want = set()
    edits = [_glob(c[1]) for c in rows if c[0] in ('text', 'texture', 'newtexture', 'frame', 'pane', 'textpane', 'member') and len(c) > 1]
    songs = any(c[0] == 'song' for c in rows)
    import re
    for f in files:
        if any(g.fullmatch(f) for g in edits) or (songs and re.fullmatch(r'romfs/UI/[A-Za-z]{4}/message\.sarc', f)): want.add(f[len('romfs/'):])
    for c in rows:
        if c[0] == 'gamefile' and len(c) > 1: want.add(c[1])
        if c[0] == 'track' and len(c) > 4:
            b = c[4]; want |= {f'Course/{b}/Course_{b}.barslist', f'Course/{b}/Course_{b}.bars', f'Course/{b}/Course.bars'}
    got = 0
    for w in sorted(want):
        try:
            if direct: k = direct.h.find(w); folder = direct.h.entry_raw(k).is_dir
            else: k = n.node(f'{sel}/romfs/{w}'); folder = n.is_dir(k)
        except (FileNotFoundError, NotADirectoryError): continue
        if folder: continue
        t = Path(out) / w; t.parent.mkdir(parents=True, exist_ok=True)
        with (direct.open(w) if direct else n.open(k)) as f, open(t, 'wb') as o:
            while True:
                b = f.read(1 << 20)
                if not b: break
                o.write(b)
        got += 1
    print(f'port_game_files={got} ({sel})')
    return True


def run_port(recipe, root, dst, game_dir):
    import subprocess
    usr = ENGINE.parent.parent.parent   # AppDir/usr (engine: usr/share/peanuts-native/engine)
    java = os.environ.get('PNL_JAVA') or str(usr / 'lib' / 'jre' / 'bin' / 'java')
    jar = os.environ.get('PNL_MODPORT_JAR') or str(ENGINE.parent / 'modport.jar')
    if not Path(java).is_file() or not Path(jar).is_file(): fail('this build has no mod port runner (Java): update Peanuts Native')
    r = subprocess.run([java, '-Xmx1g', '-cp', jar, 'dev.peanuts.mods.PnlModPort', str(recipe), str(root), str(dst), str(game_dir) if game_dir else '-'],
                       capture_output=True, text=True)
    name = None
    for l in r.stdout.splitlines():
        if l.startswith('error: '): fail('the mod port: ' + l[7:])
        if l.startswith('name='): name = l[5:]
    if r.returncode != 0 or not name: fail('the mod port did not finish: ' + (r.stdout + r.stderr).strip()[-400:])
    return name


CHEATS_DB = 'https://raw.githubusercontent.com/HamletDuFromage/switch-cheats-db/master'   # its cheats: the authors', from GBAtemp and NX-60FPS-RES-GFX-Cheats
CHEATS_NAME = 'Downloaded cheats'


def cheats_text(cheats):
    """One build's cheats of the collection as an Atmosphere cheat file: the headers and the code words, nothing else that a file may hold; and how many have code"""
    import re
    out, n = [], 0
    for key, body in cheats.items():
        m = re.match(r'\s*([\[{])([^\r\n]*)', key)
        if not m or not isinstance(body, str): continue
        end = ']' if m[1] == '[' else '}'
        name = ''.join(c for c in m[2].split(end)[0] if c.isprintable()).strip()
        code = [' '.join(l.split()) for l in body.replace(key, '', 1).splitlines() if re.fullmatch(r'\s*[0-9A-Fa-f]{8}(\s+[0-9A-Fa-f]{8})*\s*', l)]
        if not name: continue
        out.append(m[1] + name + end + '\n' + ''.join(c + '\n' for c in code)); n += bool(code)
    return '\n'.join(out), n


def cheats_get(tid, build, mods, source=None):
    """The cheats for one version of a game from the public collection, kept as a mod of their own. Prints state=ok, none (others=<versions that have some>) or error"""
    import json, re, subprocess, tempfile
    tid, build, source = tid.upper(), build[:16].upper(), source or CHEATS_DB
    if not re.fullmatch(r'[0-9A-F]{16}', tid) or not re.fullmatch(r'[0-9A-F]{16}', build): print('state=error\nwhy=this build of the game does not say its version: build it again'); return
    def get(kind, tmp):   # None: not there
        f = Path(tmp) / kind
        r = subprocess.run(['curl', '-sSL', '--proto', '=https,file' if source.startswith('file:') else '=https', '--max-time', '40', '--max-filesize', '30000000', '-o', str(f), '-w', '%{http_code}', f'{source}/{kind}/{tid}.json'], capture_output=True, text=True)
        if r.stdout.strip() == '404' or r.returncode == 37: return None
        if r.returncode or r.stdout.strip() not in ('200', '000') or not f.is_file(): raise OSError((r.stderr.strip() or f'answer {r.stdout.strip()}')[:200])
        d = json.loads(f.read_text(encoding='utf-8-sig', errors='replace'))
        if not isinstance(d, dict): raise ValueError('not a list of cheats')
        return d
    with tempfile.TemporaryDirectory() as tmp:
        try: db = get('cheats', tmp)
        except (OSError, ValueError) as e: print(f'state=error\nwhy=the collection of cheats could not be read: {e}'.replace('\r', ' ')); return
        by = {k.upper(): v for k, v in (db or {}).items() if re.fullmatch(r'[0-9A-Fa-f]{16}', k) and isinstance(v, dict)}
        text, n = cheats_text(by.get(build, {}))
        if n:
            root = Path(mods) / tid / CHEATS_NAME; (root / 'cheats').mkdir(parents=True, exist_ok=True)
            f = root / 'cheats' / f'{build}.txt'; f.with_suffix('.part').write_text(text, encoding='utf-8'); os.replace(f.with_suffix('.part'), f)
            who = db.get('attribution'); who = '\n\n'.join(f'{k}\n{v}' for k, v in who.items()) if isinstance(who, dict) else ''
            (root / 'credits.txt').write_text(f'From {CHEATS_DB.replace("raw.githubusercontent.com", "github.com").replace("/master", "")}\n\n{who}\n', encoding='utf-8')
            print(f'state=ok\ncount={n}'); return
        have = {b for b, c in by.items() if cheats_text(c)[1]}; vs = []
        if have:
            try: vs = sorted({int(k) for k, v in (get('versions', tmp) or {}).items() if k.isdigit() and isinstance(v, str) and v.upper() in have})
            except (OSError, ValueError): pass
        print(f'state=none\nbuilds={len(have)}\nothers=' + ','.join(map(str, vs)))


def unzip_checked(src, tmp):
    import zipfile
    with zipfile.ZipFile(src) as z:
        for i in z.infolist():
            n = i.filename
            if n.startswith('/') or '\\' in n or any(part == '..' for part in n.split('/')): fail(f'unsafe path in the zip: {n}')
            if (i.external_attr >> 16) & 0o170000 == 0o120000: fail(f'the zip holds a link: {n}')
        z.extractall(tmp)


def unpack(src, tmp):
    """A mod's archive into tmp: .zip, .7z and .rar with 7-Zip (bin/7zz of the AppImage), else a .zip with Python. Nothing may land outside, no links"""
    import re, shutil, subprocess, zipfile
    z = shutil.which('7zz')
    if not z:
        if not zipfile.is_zipfile(src): fail('this file is not a .zip, and 7-Zip is not there to open it')
        return unzip_checked(src, tmp)
    r = subprocess.run([z, 'l', '-slt', '-ba', '-p-', '--', str(src)], capture_output=True, text=True, errors='replace', stdin=subprocess.DEVNULL)
    if r.returncode: fail('it needs a password' if 'password' in (r.stdout + r.stderr).lower() else 'this file could not be opened: it is damaged, or not a .zip, .7z or .rar')
    total, n = 0, 0
    for l in r.stdout.splitlines():
        k, _, v = l.partition(' = ')
        if k == 'Path':
            n += 1
            if v.startswith('/') or any(p == '..' for p in re.split(r'[/\\]', v)): fail(f'unsafe path in it: {v}')
        elif k == 'Size' and v.isdigit(): total += int(v)
        elif k == 'Encrypted' and v == '+': fail('it needs a password')
        elif k in ('Symbolic Link', 'Hard Link') and v.strip(): fail('it holds a link')
    if n > 200000 or total > shutil.disk_usage(tmp).free - (200 << 20): fail(f'not enough free space: unpacked it is {total >> 20} MB')
    r = subprocess.run([z, 'x', '-y', '-bd', '-p-', '-o' + str(tmp), '--', str(src)], capture_output=True, text=True, errors='replace', stdin=subprocess.DEVNULL)
    if r.returncode > 1: fail('it could not be unpacked: ' + ((r.stderr or r.stdout).strip().splitlines() or ['?'])[-1][:200])
    if any(p.is_symlink() for p in Path(tmp).rglob('*')): shutil.rmtree(tmp, ignore_errors=True); fail('it holds a link')
    subprocess.run(['chmod', '-R', 'u+rwX', str(tmp)])


def import_mod(tid, src, dest_root, name=None, game_nup=None):
    import re, shutil, tempfile, zipfile
    tid, src, dest_root = tid.upper(), Path(src), Path(dest_root)
    kinds_wanted = ('romfs', 'exefs', 'exefs_patches', 'cheats')
    with tempfile.TemporaryDirectory(dir=str(dest_root.parent) if dest_root.parent.is_dir() else None) as tmp:
        root = src
        if src.is_file():
            if re.fullmatch(r'[0-9A-Fa-f]{16,64}\.txt', src.name):   # a cheat file on its own: <build ID>.txt
                (Path(tmp) / 'cheats').mkdir(); shutil.copyfile(src, Path(tmp) / 'cheats' / src.name)
            elif src.suffix.lower() == '.txt': fail("a cheat file's name is the game version's build ID, 16 letters and digits, for example 1A2B3C4D5E6F7788.txt")
            else: unpack(src, tmp)
            root = Path(tmp)
        elif not src.is_dir(): fail(f'{src} is not there')
        found = {}
        for dirpath, dirnames, _ in os.walk(root):
            depth = len(Path(dirpath).relative_to(root).parts)
            if depth > 7: dirnames[:] = []; continue
            for d in list(dirnames):
                k = d.lower()
                if k in kinds_wanted and k not in found:
                    p = Path(dirpath) / d
                    parts = [x.upper() for x in p.relative_to(root).parts]
                    other = [x for x in parts if re.fullmatch(r'0100[0-9A-F]{12}', x) and x != tid]
                    if other: fail(f'this mod is for another game ({other[0]}), not {tid}')
                    found[k] = p
            dirnames[:] = [d for d in dirnames if d.lower() not in kinds_wanted]
        loose = [] if found else sorted(p for p in root.rglob('*.txt') if re.fullmatch(r'[0-9A-Fa-f]{16,64}\.txt', p.name) and p.is_file())[:64]
        if loose:   # cheat files without a cheats folder
            other = {x.upper() for p in loose for x in p.relative_to(root).parts if re.fullmatch(r'0100[0-9A-Fa-f]{12}', x) and x.upper() != tid}
            if other: fail(f'these cheats are for another game ({sorted(other)[0]}), not {tid}')
            bag = Path(tmp) / '.loose' / 'cheats'; bag.mkdir(parents=True)
            for p in loose: shutil.copyfile(p, bag / p.name)
            found['cheats'] = bag
        if not found:   # loose files: their place is looked up in the game's own files
            import pnl_mods
            if src.is_file(): pnl_mods.inner(root)
            paths = [str(q.relative_to(root)) for q in sorted(root.rglob('*')) if q.is_file()][:200000]
            parts, _ = pnl_mods.parts_of(paths, tid)   # folders inside an archive that was in the archive
            if len(parts) == 1:
                for d in (root / parts[0][0]).iterdir():
                    if d.is_dir() and d.name.lower() in kinds_wanted: found[d.name.lower()] = d
            else:
                game = pnl_mods.game_files(game_nup); sets, left = pnl_mods.loose(paths, game) if not parts else ([(f, k, {}) for f, k in parts], 0)
                if len(sets) > 1: fail(f'it holds {len(sets)} versions of the mod: ' + ', '.join(f or 'the main one' for f, _, _ in sets[:8]) + '. Unpack it and add the folder of the one you want')
                if not sets:
                    what = pnl_mods.not_a_mod(src.name, paths, game)
                    fail(what[0].lower() + what[1:] if what else "it does not say where its files go in the game (no romfs, exefs or cheats folder), and they are not files this game has" if game else "it has no romfs, exefs or cheats folder, and the game's own files could not be read to find the place of what is in it. Build the game first, then add it again")
                bag = Path(tmp) / '.loose'
                for a, b in sets[0][2].items(): t = bag / b; t.parent.mkdir(parents=True, exist_ok=True); shutil.copyfile(root / a, t)
                for d in bag.iterdir(): found[d.name] = d
                if left: print(f'warning: {left} of its files have no place in the game and were left out')
        if not found:
            fail('no romfs, exefs or cheats folder in it. A mod has one of these, for example MyMod/romfs/... or atmosphere/contents/' + tid + '/romfs/...')
        # a mod the game's profile has a port for (CTGP Deluxe for Mario Kart 8 Deluxe): installed as the port lays it out, without its code
        port = find_port(tid, found['romfs'].parent) if 'romfs' in found else None
        if port:
            proot = found['romfs'].parent
            gdir = Path(tmp) / '.game'
            have_game = game_files_for_port(port, proot, game_nup, gdir)
            if not have_game: print("warning: no game file to read: the port's names and pictures stay out (import the mod again after building the game)")
            dest_root.mkdir(parents=True, exist_ok=True)
            pname = [c[1] for c in _recipe_rows(port) if c[0] == 'name'][0]
            nm = re.sub(r'[^A-Za-z0-9 ._()+-]', '_', name or pname).strip(' .') or 'Mod'
            dst = dest_root / nm; i = 2
            while dst.exists(): dst = dest_root / f'{nm} ({i})'; i += 1
            part = dest_root / (dst.name + '.partial')
            shutil.rmtree(part, ignore_errors=True); part.mkdir()
            try: run_port(port, proot, part, gdir if have_game else None)
            except SystemExit: shutil.rmtree(part, ignore_errors=True); raise
            part.rename(dst)
            print(f'name={dst.name}')
            print('kinds=romfs')
            print(f'port={port.stem}')
            return
        if not name:
            name = src.stem if src.is_file() else src.name
            if re.fullmatch(r'[0-9A-Fa-f]{16,64}', name): name = 'Cheats'
            if name.lower() in ('romfs', 'exefs', 'contents', 'atmosphere', tid.lower()): name = 'Mod'
        name = re.sub(r'[^A-Za-z0-9 ._()+-]', '_', name).strip(' .') or 'Mod'
        dest_root.mkdir(parents=True, exist_ok=True)
        dst = dest_root / name; i = 2
        while dst.exists(): dst = dest_root / f'{name} ({i})'; i += 1
        part = dest_root / (dst.name + '.partial')
        shutil.rmtree(part, ignore_errors=True); part.mkdir()
        for k, p in found.items(): shutil.copytree(p, part / k, symlinks=False)
        part.rename(dst)
    print(f'name={dst.name}')
    print('kinds=' + ','.join(k for k in kinds_wanted if k in found))


def extract(nup_path, inner, out):
    import nup
    n = nup.Nup(str(nup_path))
    try: k = n.node(inner)
    except FileNotFoundError as e: fail(f'{inner}: not in {Path(nup_path).name} ({e.strerror})')
    if n.is_dir(k): fail(f'{inner} is a folder')
    with n.open(k) as f, open(out, 'wb') as o:
        while True:
            b = f.read(1 << 20)
            if not b: break
            o.write(b)
    print(f'wrote {out} ({Path(out).stat().st_size} bytes)')


def pchtxt(src, out_dir):
    import re
    bid, shift, enabled, le, recs = None, 0, False, False, []
    for n, raw in enumerate(Path(src).read_text(encoding='utf-8', errors='replace').splitlines(), 1):
        line = raw.strip()
        if not line or line.startswith('#'): continue
        low = line.lower()
        if low.startswith('@nsobid-'): bid = re.sub(r'[^0-9a-fA-F]', '', line[8:]).upper(); continue
        if low.startswith('@flag'):
            f = line.split()
            if len(f) >= 3 and f[1].lower() == 'offset_shift': shift = int(f[2], 0)
            continue
        if low.startswith('@little-endian'): le = True; continue
        if low.startswith('@big-endian'): le = False; continue
        if low.startswith('@enabled'): enabled = True; continue
        if low.startswith('@disabled') or low.startswith('@stop'): enabled = False; continue
        if line.startswith('@') or line.startswith('//'): continue
        if not enabled: continue
        m = re.match(r'([0-9A-Fa-f]{1,8})\s+("(?:[^"\\]|\\.)*"|[0-9A-Fa-f]+)', line)
        if not m: fail(f'{src}:{n}: not a patch line: {raw}')
        off = int(m.group(1), 16) + shift
        v = m.group(2)
        if v.startswith('"'):
            data = bytes(v[1:-1], 'utf-8').decode('unicode_escape').encode('latin-1')
        else:
            if len(v) % 2: fail(f'{src}:{n}: odd number of hex digits: {v}')
            data = bytes.fromhex(v)
            if le: data = data[::-1]
        recs.append((off, data))
    if not bid: fail(f'{src}: no @nsobid- line (which module build it is for)')
    out = Path(out_dir); out.mkdir(parents=True, exist_ok=True)
    body = bytearray(b'IPS32')
    for off, data in recs:
        for i in range(0, len(data), 0xFFFF):
            chunk = data[i:i + 0xFFFF]
            body += struct.pack('>IH', off + i, len(chunk)) + chunk
    body += b'EEOF'
    dst = out / f'{bid}.ips'   # one folder per .pchtxt: Atmosphère's rule matches the file by its name (the build ID) alone
    dst.write_bytes(bytes(body))
    print(f'ips={dst} records={len(recs)} build={bid}')


# ---- Eden Duo companion modules built only for Android: made loadable on Linux (libpnl_bionic.so stands in for bionic) ----
BIONIC_NEEDS = {'libc.so', 'libm.so', 'libdl.so', 'liblog.so'}


def android_module_to_linux(data):
    """An android-arm64-v8a module (a bionic shared library): its libc / libm / libdl / liblog needs become "libc.so" (libpnl_bionic.so's soname)
    and every symbol version it asks for becomes "LIBC" (the one version libpnl_bionic.so defines). Nothing else in the file changes."""
    b = bytearray(data)
    if b[:4] != b'\x7fELF' or b[4] != 2 or b[5] != 1: fail('the Android module is not a 64-bit little-endian ELF file')
    e_type, e_machine = struct.unpack_from('<HH', b, 16)
    if e_type != 3 or e_machine != 183: fail('the Android module is not an arm64 shared library')
    phoff, = struct.unpack_from('<Q', b, 32); phentsize, phnum = struct.unpack_from('<HH', b, 54)
    loads, dyn = [], None
    for i in range(phnum):
        p_type, _flags, off, vaddr, _pa, filesz = struct.unpack_from('<IIQQQQ', b, phoff + i * phentsize)
        if p_type == 1: loads.append((vaddr, off, filesz))
        if p_type == 2: dyn = (off, filesz)
    if dyn is None: fail('the Android module has no dynamic section')

    def at(va):
        for v, o, n in loads:
            if v <= va < v + n: return o + va - v
        fail(f'the Android module: address {va:#x} is outside its file')
    tags = []
    for i in range(dyn[1] // 16):
        t, v = struct.unpack_from('<qQ', b, dyn[0] + i * 16)
        if t == 0: break
        tags.append((t, v))
    d = {}
    for t, v in tags: d.setdefault(t, v)
    for t, name in ((0x6000000f, 'packed relocations (DT_ANDROID_REL)'), (0x60000011, 'packed relocations (DT_ANDROID_RELA)'), (0x6fffe000, 'packed relocations (DT_ANDROID_RELR)')):
        if t in d: fail(f'the Android module uses {name}, which Linux cannot load')
    strtab, strsz = at(d[5]), d[10]

    def s_at(o):
        e = b.index(0, strtab + o); return b[strtab + o:e].decode('latin-1')

    def put(o, text):   # a string rewritten in place, padded with NULs to its old length
        old = len(s_at(o)); nb = text.encode() + b'\0' * (old - len(text) + 1)
        if len(text) > old: fail(f'cannot rename {s_at(o)!r} to {text!r}')
        b[strtab + o:strtab + o + old + 1] = nb
    renamed = set()
    for t, v in tags:
        if t != 1: continue
        n = s_at(v)
        if n == 'libc.so' or v in renamed: continue
        if n not in BIONIC_NEEDS: fail(f'the Android module needs {n}, which has no Linux stand-in (only libc, libm, libdl and liblog do)')
        put(v, 'libc.so'); renamed.add(v)
    if 0x6ffffffe in d:   # DT_VERNEED: files → libc.so, versions → LIBC
        def elf_hash(name):
            h = 0
            for ch in name.encode():
                h = ((h << 4) + ch) & 0xffffffff; g = h & 0xf0000000
                if g: h ^= g >> 24
                h &= ~g & 0xffffffff
            return h
        vn, libc_name = at(d[0x6ffffffe]), None
        for _ in range(d.get(0x6fffffff, 0)):
            _ver, cnt, vfile, vaux, vnext = struct.unpack_from('<HHIII', b, vn)
            f = s_at(vfile)
            if f != 'libc.so':
                if f not in BIONIC_NEEDS: fail(f'the Android module asks for versions of {f}')
                put(vfile, 'libc.so')
            a = vn + vaux
            for _ in range(cnt):
                _h, flags, other, vname, anext = struct.unpack_from('<IHHII', b, a)
                if libc_name is None:
                    if s_at(vname) != 'LIBC': put(vname, 'LIBC')
                    libc_name = vname
                struct.pack_into('<IHHII', b, a, elf_hash('LIBC'), flags, other, libc_name, anext)
                if not anext: break
                a += anext
            if not vnext: break
            vn += vnext
    return bytes(b)


def convert_android_module(pkg_dir, man, tid):
    """modules/linux-aarch64/<tid>.so made from the package's android-arm64-v8a module, and named in dualscreen/manifest.json"""
    import hashlib
    libs = (man.get('module') or {}).get('libraries', {})
    src = libs.get('android-arm64-v8a', {}).get('path')
    if not src: return False
    data = (pkg_dir / 'dualscreen' / src).read_bytes()
    out = android_module_to_linux(data)
    rel = f'modules/linux-aarch64/{Path(src).name}'
    dst = pkg_dir / 'dualscreen' / rel
    dst.parent.mkdir(parents=True, exist_ok=True); dst.write_bytes(out)
    libs['linux-aarch64'] = {'path': rel, 'sha256': hashlib.sha256(out).hexdigest(), 'converted_from': 'android-arm64-v8a'}
    (pkg_dir / 'dualscreen' / 'manifest.json').write_text(json.dumps(man, indent=2) + '\n', encoding='utf-8')
    return True


COMPANIONS_API = 'https://api.github.com/repos/igawa6/eden-duo-companions/releases'
COMPANION_RUNTIME = 25   # dm/peanuts/rt/mods/mod_runtime.h DualScreenRuntimeVersion (scripts/build_companions.py has the same)


def version_key(v):
    import re
    return tuple(int(x) for x in re.findall(r'\d+', v)[:6])


def companions_list(out, source=None):
    """Every companion the Eden Duo companions' releases have, into a table: title ID, package, version, day, bytes, sha256, address, what changed. Prints state=ok or error"""
    import json, re, subprocess, tempfile
    base, rows, seen = source or COMPANIONS_API, [], set()
    try:
        with tempfile.TemporaryDirectory() as tmp:
            for page in range(1, 21):
                f = Path(tmp) / 'page'; url = f'{base}/{page}.json' if base.startswith('file:') else f'{base}?per_page=100&page={page}'
                r = subprocess.run(['curl', '-fsSL', '--proto', '=file' if base.startswith('file:') else '=https', '--connect-timeout', '15', '--max-time', '90', '--max-filesize', '60000000',
                                    '-H', 'Accept: application/vnd.github+json', '-o', str(f), url], capture_output=True, text=True)
                if r.returncode: raise OSError(('GitHub answers only so many questions an hour: try again later. ' if ' 403' in r.stderr or ' 429' in r.stderr else '') + r.stderr.strip()[:200])
                rel = json.loads(f.read_text(encoding='utf-8'))
                if not isinstance(rel, list): raise ValueError('not a list of releases')
                for x in rel:
                    if x.get('draft') or x.get('prerelease'): continue
                    for a in x.get('assets') or []:
                        m = re.fullmatch(r'([0-9A-Fa-f]{16})-([A-Za-z0-9]+)-(\d[0-9A-Za-z.\-]{0,31})\.dsmod\.zip', str(a.get('name')))
                        d = re.fullmatch(r'sha256:([0-9A-Fa-f]{64})', str(a.get('digest'))); url = str(a.get('browser_download_url'))
                        if not m or not url.startswith(('https://github.com/igawa6/eden-duo-companions/', 'file:' if base.startswith('file:') else 'https://github.com/igawa6/eden-duo-companions/')) or re.search(r'\s', url): continue
                        k = (m[1].upper(), m[2], m[3])
                        if k in seen: continue
                        seen.add(k); note = ' '.join(re.sub(r'[*`#>]|\[([^\]]*)\]\([^)]*\)', lambda q: q[1] or '', str(x.get('body') or '')).split())
                        rows.append(k + (str(x.get('published_at') or '')[:10], str(int(a.get('size') or 0)), d[1].lower() if d else '', url, note[:400]))
                if len(rel) < 100: break
        if not rows: raise ValueError('the list is empty')
    except (OSError, ValueError, AttributeError) as e: print(f'state=error\nwhy={e}'.replace('\r', ' ')); return
    rows.sort(key=lambda r: (r[0], r[1], version_key(r[2])), reverse=True)
    f = Path(out); f.parent.mkdir(parents=True, exist_ok=True); t = f.with_name(f.name + '.new'); t.write_text(''.join('\t'.join(r) + '\n' for r in rows), encoding='utf-8'); os.replace(t, f)
    print(f'state=ok\ncount={len(rows)}')


def companion_get(tid, url, sha, dest_root):
    """One of those, checked against its published sha256 and put into <dest_root>/<title ID> as an imported one is"""
    import hashlib, subprocess, tempfile
    dest_root = Path(dest_root); dest_root.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=str(dest_root), prefix='.get-') as tmp:
        f = Path(tmp) / 'companion.dsmod.zip'
        r = subprocess.run(['curl', '-fsSL', '--proto', '=file' if url.startswith('file:') else '=https', '--retry', '2', '--connect-timeout', '15', '--max-time', '900', '--max-filesize', '1000000000', '-o', str(f), url], capture_output=True, text=True)
        if r.returncode or not f.is_file(): fail('it could not be downloaded: ' + r.stderr.strip()[:200])
        h = hashlib.sha256()
        with f.open('rb') as z:
            for b in iter(lambda: z.read(1 << 20), b''): h.update(b)
        if sha and h.hexdigest() != sha.lower(): fail('the download is damaged (its checksum is not the published one): try again')
        import_dsmod(f, dest_root, tid)


def import_dsmod(zpath, dest_root, want=None):
    import re, shutil, zipfile
    dest_root = Path(dest_root)
    with zipfile.ZipFile(zpath) as z:
        names = z.namelist()
        if len(names) > 20000: fail('this package has too many files')
        total = 0
        for i in z.infolist():
            n = i.filename
            if n.startswith('/') or '\\' in n or any(part == '..' for part in n.split('/')): fail(f'unsafe path in the package: {n}')
            if (i.external_attr >> 16) & 0o170000 == 0o120000: fail(f'the package holds a link: {n}')
            total += i.file_size
        if total > 2 << 30: fail('this package is too large')
        if 'package.json' not in names or 'dualscreen/manifest.json' not in names:
            fail('this is not an Eden Duo companion package (no package.json and dualscreen/manifest.json)')
        pj = json.loads(z.read('package.json').decode('utf-8'))
        if pj.get('type') != 'dual-screen-mod': fail('package.json is not a dual-screen package')
        tid = str(pj.get('title_id', '')).upper()
        if not re.fullmatch(r'[0-9A-F]{16}', tid): fail('the package has no valid title ID')
        man = json.loads(z.read('dualscreen/manifest.json').decode('utf-8'))
        if str(man.get('title_id', tid)).upper() != tid: fail('the package and its manifest name different games')
        if want and tid != want.upper(): fail(f'this companion is for another game ({tid})')
        need = max(int(x.get('min_runtime') or 0) for x in (pj, man))
        if need > COMPANION_RUNTIME: fail(f'needs-newer-app: this companion needs a newer Peanuts Native (companion runtime {need}, this one has {COMPANION_RUNTIME})')
        libs = (man.get('module') or {}).get('libraries', {})
        convert = bool(man.get('module')) and 'linux-aarch64' not in libs
        if convert and 'android-arm64-v8a' not in libs:
            fail('this package needs a native reader module and has none for Linux on ARM (linux-aarch64) or Android (android-arm64-v8a) to convert')
        dest_root.mkdir(parents=True, exist_ok=True)
        tmp, dst, old = dest_root / (tid + '.new'), dest_root / tid, dest_root / (tid + '.old')
        shutil.rmtree(tmp, ignore_errors=True); shutil.rmtree(old, ignore_errors=True)
        z.extractall(tmp)
    if convert:
        try:
            convert_android_module(tmp, man, tid)
        except SystemExit:
            shutil.rmtree(tmp, ignore_errors=True); raise
        print('converted=android-arm64-v8a')
    if dst.exists(): dst.rename(old)
    tmp.rename(dst)
    shutil.rmtree(old, ignore_errors=True)
    print(f'title_id={tid}')
    print(f'name={pj.get("name", "")}')


# ---------- saves: from and to Eden (and its relatives), as zips, and the backups made before each import ----------
# Eden keeps a game's save in <eden data>/nand/user/save/0000000000000000/<user ID, 32 hex>/<title ID>/: the files the game wrote, as they are, the same files
# Peanuts' DM_SAVE folder holds. The all-zero user ID holds a game's device save (Peanuts: <save>_device). Ryujinx keeps saves another way and is not read.
SAVE_EMUS = ('eden', 'citron', 'sudachi', 'suyu', 'yuzu', 'torzu')

def _emu_roots():
    home = Path.home(); out = []
    for e in SAVE_EMUS:
        out.append((e, home / '.local/share' / e))
        for v in (home / '.var/app').glob(f'*{e}*') if (home / '.var/app').is_dir() else []:
            out.append((e + ' (Flatpak)', v / 'data' / e))
    extra = os.environ.get('PNL_EDEN_DIRS', '')
    for d in extra.split(':'):
        if d: out.append(('custom', Path(d)))
    for media in (Path('/run/media'), Path('/var/media'), Path('/media')):   # an Eden folder kept on an SD card ("user" beside a portable AppImage)
        if media.is_dir():
            for u in list(media.glob('*/*/user')) + list(media.glob('*/user')) + list(media.glob('*/*/*/user')):
                if (u / 'nand/user/save').is_dir(): out.append(('portable', u))
    return out

def _newest(d):
    t = d.stat().st_mtime
    for f in d.rglob('*'):
        try: t = max(t, f.stat().st_mtime)
        except OSError: pass
    return t

def saves_emu(tid):
    tid = tid.upper(); seen = set()
    for emu, root in _emu_roots():
        base = root / 'nand/user/save/0000000000000000'
        if not base.is_dir(): continue
        for u in base.iterdir():
            d = u / tid
            if not d.is_dir() or not any(d.iterdir()): continue
            r = str(d.resolve())
            if r in seen: continue
            seen.add(r)
            kind = 'device' if set(u.name) <= {'0'} else 'main'
            print(f'{kind}\t{d}\t{emu}\t{int(_newest(d))}')

def _unpacked(src, tmp):
    """The folder to take a save from: src itself, or a zip unpacked into tmp; a zip of a single top folder (or a chain of them) is that folder"""
    src = Path(src)
    if src.is_file():
        import zipfile
        with zipfile.ZipFile(src) as z:
            for n in z.namelist():
                q = Path(n)
                if q.is_absolute() or '..' in q.parts or '\\' in n: fail(f'{src.name}: an entry outside the zip ({n})')
            z.extractall(tmp)
        src = Path(tmp)
    while True:
        kids = [k for k in src.iterdir() if k.name not in ('__MACOSX', '.DS_Store')]
        dirs = [k for k in kids if k.is_dir()]
        if len(kids) == 1 and dirs and dirs[0].name == 'main': return src   # a backup made here (_layout): its save may be a single folder itself
        if len(kids) == 1 and dirs and not dirs[0].name.endswith('_device'): src = dirs[0]; continue
        return src

def _layout(src):
    """(main, device) folders in an unpacked save: a Peanuts export (<tid>/ and <tid>_device/, or main/ and device/), else the folder itself as the main save"""
    kids = {k.name: k for k in src.iterdir() if k.is_dir()}
    files = [k for k in src.iterdir() if k.is_file()]
    if 'main' in kids and not files: return kids['main'], kids.get('device')
    dev = [k for n, k in kids.items() if n.endswith('_device')]
    if dev and not files:
        m = kids.get(dev[0].name[:-7])
        if m: return m, dev[0]
    return src, None

def _backup(data, tid, why):
    import time
    saves = Path(data) / 'saves'; b = Path(data) / 'save-backups' / tid / (time.strftime('%Y%m%d-%H%M%S') + '-' + why)
    took = False
    for name, sub in ((tid, 'main'), (tid + '_device', 'device')):
        d = saves / name
        if d.is_dir() and any(d.iterdir()):
            b.mkdir(parents=True, exist_ok=True); shutil.copytree(d, b / sub); took = True
    return b if took else None

def _replace(src, dst):
    dst = Path(dst); new = dst.with_name(dst.name + '.importing')
    shutil.rmtree(new, ignore_errors=True); shutil.copytree(src, new)
    for leftover in (dst.with_name(dst.name + '.work'), dst.with_name(dst.name + '.new')): shutil.rmtree(leftover, ignore_errors=True)
    old = dst.with_name(dst.name + '.old'); shutil.rmtree(old, ignore_errors=True)
    if dst.exists(): dst.rename(old)
    new.rename(dst); shutil.rmtree(old, ignore_errors=True)

def save_import(tid, data, src, device_src=None):
    import tempfile
    tid = tid.upper(); saves = Path(data) / 'saves'; saves.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=data) as tmp:
        root = _unpacked(src, tmp)
        main, dev = _layout(root)
        if device_src: dev = Path(device_src)
        if not any(main.iterdir()): fail('that save is empty')
        b = _backup(data, tid, 'before-import')
        _replace(main, saves / tid)
        if dev and dev.is_dir() and any(dev.iterdir()): _replace(dev, saves / (tid + '_device'))
    n = sum(1 for f in (saves / tid).rglob('*') if f.is_file())
    print(f'files={n}')
    if b: print(f'backup={b}')

def save_export(tid, data, out):
    """A zip of the save: <tid>/ (the files, as Eden keeps them) and <tid>_device/ when there is a device save. out: a .zip, or an emulator's save folder"""
    import zipfile
    tid = tid.upper(); saves = Path(data) / 'saves'; main = saves / tid
    if not main.is_dir() or not any(main.iterdir()): fail('this game has no save yet: play it first')
    out = Path(out)
    if out.suffix.lower() == '.zip':
        out.parent.mkdir(parents=True, exist_ok=True); tmp = out.with_name(out.name + '.part')
        with zipfile.ZipFile(tmp, 'w', zipfile.ZIP_DEFLATED) as z:
            for d in (main, saves / (tid + '_device')):
                if d.is_dir():
                    for f in sorted(d.rglob('*')):
                        if f.is_file(): z.write(f, f'{d.name}/{f.relative_to(d)}')
        tmp.rename(out); print(f'out={out}'); return
    # straight into an emulator's save folder (…/<user ID>/<tid>): what was there is kept beside it as <tid>.peanuts-backup-<time>
    import time
    if out.name.upper() != tid: fail(f'{out} is not a save folder of {tid}')
    if out.exists():
        keep = out.with_name(out.name + '.peanuts-backup-' + time.strftime('%Y%m%d-%H%M%S')); shutil.copytree(out, keep); print(f'backup={keep}')
    _replace(main, out)
    dev = saves / (tid + '_device')
    if dev.is_dir() and any(dev.iterdir()):
        zero = out.parent.parent / ('0' * 32) / out.name
        if zero.exists():
            keep = zero.with_name(zero.name + '.peanuts-backup-' + time.strftime('%Y%m%d-%H%M%S')); shutil.copytree(zero, keep)
        zero.parent.mkdir(parents=True, exist_ok=True); _replace(dev, zero)
    print(f'out={out}')

def save_backups(tid, data):
    b = Path(data) / 'save-backups' / tid.upper()
    if b.is_dir():
        for d in sorted(b.iterdir(), reverse=True):
            if (d / 'main').is_dir(): print(f'{d}\t{d.name}')


STEAM_DEFAULT_ACCENT = '#1a9fff'   # Steam's own fallback for var(--gpColor-Blue) (steamui)


def steam_accent():
    """Settings › Colours › Steam: Steam's accent, from the first gamepad UI page its debugging port lists (stdlib only: a minimal WebSocket client)."""
    import base64, re, socket, urllib.request
    js = ("(()=>{const e=document.createElement('div');e.style.color='var(--gpColor-Blue, " + STEAM_DEFAULT_ACCENT + ")';"
          "(document.body||document.documentElement).appendChild(e);const c=getComputedStyle(e).color;e.remove();return c})()")
    def ask(ws_url):
        hostport, path = ws_url.split('://', 1)[1].split('/', 1)
        host, port = hostport.rsplit(':', 1)
        with socket.create_connection((host, int(port)), timeout=1.5) as s:
            key = base64.b64encode(os.urandom(16)).decode()
            s.sendall(f'GET /{path} HTTP/1.1\r\nHost: {hostport}\r\nUpgrade: websocket\r\nConnection: Upgrade\r\n'
                      f'Sec-WebSocket-Key: {key}\r\nSec-WebSocket-Version: 13\r\n\r\n'.encode())
            buf = b''
            while b'\r\n\r\n' not in buf:
                c = s.recv(4096)
                if not c: return None
                buf += c
            if b' 101 ' not in buf.split(b'\r\n', 1)[0]: return None
            rest = buf.split(b'\r\n\r\n', 1)[1]
            def exact(n):
                nonlocal rest
                while len(rest) < n:
                    c = s.recv(65536)
                    if not c: raise OSError('closed')
                    rest += c
                out, rest = rest[:n], rest[n:]
                return out
            msg = json.dumps({'id': 1, 'method': 'Runtime.evaluate', 'params': {'expression': js, 'returnByValue': True}}).encode()
            mask = os.urandom(4); n = len(msg)
            head = bytes([0x81]) + (bytes([0x80 | n]) if n < 126 else bytes([0x80 | 126]) + struct.pack('>H', n))
            s.sendall(head + mask + bytes(b ^ mask[i % 4] for i, b in enumerate(msg)))
            for _ in range(50):
                b0, b1 = exact(2); n = b1 & 0x7f
                if n == 126: n = struct.unpack('>H', exact(2))[0]
                elif n == 127: n = struct.unpack('>Q', exact(8))[0]
                data = exact(n)
                if b0 & 0x0f != 1: continue
                r = json.loads(data)
                if r.get('id') == 1: return r.get('result', {}).get('result', {}).get('value')
        return None
    colour = None
    try:
        pages = json.load(urllib.request.urlopen('http://localhost:8080/json', timeout=1.5))
        rank = lambda p: 0 if p.get('title') == 'Steam Big Picture Mode' else 1 if p.get('title', '').startswith('QuickAccess') else 2 if p.get('title') == 'SharedJSContext' else 9
        for p in sorted((p for p in pages if p.get('webSocketDebuggerUrl') and rank(p) < 9), key=rank):
            v = ask(p['webSocketDebuggerUrl'])
            m = re.match(r'rgba?\(\s*(\d+)[ ,]+(\d+)[ ,]+(\d+)', v or '')
            if m: colour = '#%02x%02x%02x' % tuple(min(255, int(x)) for x in m.groups()); break
    except (OSError, ValueError):
        pass
    print(colour or STEAM_DEFAULT_ACCENT)


# ---- a provisional profile (Try it anyway): what build_ipa_from_nsp.py does for a game without a profile, on the .nup, without its Mac heap check ----
def new_profile(nup_path, tid, out_root, name=''):
    import subprocess
    tid = tid.upper()
    sys.path.insert(0, str(ENGINE / 'scripts')); sys.path.insert(0, str(ENGINE / 'dm' / 'games'))
    import pack_dump, profile_guess as pg, nacp
    import build_ipa_from_nsp as B
    B.pg, B.nacp = pg, nacp   # (its main() imports these as globals)
    if (ENGINE / 'dm' / 'games' / tid / 'game.tsv').is_file(): fail(f'Peanuts Native has a profile for {tid}: build it as usual')
    out = Path(out_root) / tid
    nupp = Path(nup_path).resolve()
    try: app, vers, dlc = pack_dump.scan(nupp)
    except Exception as e: fail(f'{nupp.name}: {e}')
    if f'{app:016X}' != tid: fail(f'{nupp.name} is {app:016X}, not {tid}')
    ver = max(vers, default=0)
    exefs, rom = (pack_dump.version_part(nupp, vers, ver, part) for part in ('exefs', 'romfs'))
    work = Path(out_root) / f'{tid}.work'
    shutil.rmtree(work, ignore_errors=True); work.mkdir(parents=True)
    try:
        seed, seedx = ENGINE / 'pnl-cherry-s1' / tid, ENGINE / 'pnl-3decker-s1' / f'{tid}.tar.xz'
        have = out / 'game.tsv'
        if seedx.is_file() and have.is_file() and 'Peanuts Native for Linux (Try it anyway)' in have.read_text(encoding='utf-8', errors='replace'):
            # a profile an earlier release guessed for a game this one brings a tested profile of (Bayonetta Origins): replaced
            print('provisional profile: the one guessed by an earlier release is replaced by 3decker-NX\'s', flush=True); shutil.rmtree(out)
        if not have.is_file() and ((seed / 'game.tsv').is_file() or seedx.is_file()):
            # another project's profile of the game in place of the survey's guess, with its shader tables: Cherry Native's (ci/s1_cherry.txt: imported from Banana Native,
            # not yet run there or here) or 3decker-NX's (ci/s1_3decker.txt). The stamp says the tables are the ones for this game as it is now, so they are made again
            # only once add-ons or shaders saved in play come; 3decker-NX's only for the build of main they were made from, else the full split makes this version's
            tmp = Path(str(out) + '.partial'); shutil.rmtree(tmp, ignore_errors=True)
            same = True
            if (seed / 'game.tsv').is_file(): shutil.copytree(seed, tmp); who = 'Cherry Native\'s profile of this game (imported from Banana Native, experimental, not run on this handheld yet)'
            else:
                import tarfile
                box = Path(str(out) + '.unpack'); shutil.rmtree(box, ignore_errors=True)
                with tarfile.open(seedx, 'r:xz') as tf: tf.extractall(box, filter='data')
                os.replace(box / tid, tmp); shutil.rmtree(box, ignore_errors=True); who = '3decker-NX\'s profile of this game (experimental, not run on this handheld yet)'
                with (exefs / 'main').open('rb') as f: h = f.read(0x60)
                same = h[:4] == b'NSO0' and f'main={h[0x40:0x50].hex()}' in (tmp / 'game.tsv').read_text(encoding='utf-8').split()
                if not same: print('provisional profile: made from another version of the game, so its shaders are looked for in this one\'s files', flush=True)
            shd0 = Path(out_root) / f'{tid}.shdump'
            n0 = sum(1 for f in shd0.iterdir() if f.name.endswith('.code')) if shd0.is_dir() else 0
            if same and (tmp / 'shader_map.tsv').is_file(): (tmp / 'split.stamp').write_text(f'add-ons {len(dlc)}\nsaved shaders {n0}\n', encoding='utf-8')
            shutil.rmtree(out, ignore_errors=True); os.replace(tmp, out)
            for sib in sorted(seed.parent.glob(tid[:15] + '?')) if seed.is_dir() else ():   # the other programs of a game of several (Super Mario 3D All-Stars), beside it
                if sib.name != tid and not (Path(out_root) / sib.name).exists(): shutil.copytree(sib, Path(out_root) / sib.name)
            print(f'provisional profile: {who}: {out / "game.tsv"}', flush=True)
        if not (out / 'game.tsv').is_file():
            print(f'survey: the code modules and RomFS of {"update v" + str(ver) if ver else "the base game"} (no game files are written)', flush=True)
            pack_dump.exefs(exefs, work / 'ExeFS')
            if not pg.aarch64(work / 'ExeFS' / 'main.npdm'): fail('this is a 32-bit game, and only New Super Mario Bros. U Deluxe, Pikmin 3 Deluxe and Luigi\'s Mansion 2 HD are set up among those so far')
            n = 0
            with open(work / 'romfs_manifest.tsv', 'w', encoding='utf-8') as f:   # path, size and the first 32 bytes of each RomFS file (what pg.facts_of reads)
                f.write('# path\tbytes\tfirst 32 bytes (hex)\n')
                for path, size, head in pg.romfs_files(rom):
                    f.write(f'{path}\t{size}\t{head.hex()}\n'); n += 1
            print(f'survey: {n} RomFS files', flush=True)
            F = pg.facts_of(work / 'ExeFS', work / 'romfs_manifest.tsv')
            print('survey: modules ' + ', '.join(F['mods']) + '; markers ' + ('; '.join(f'{k} ({", ".join(v)})' for k, v in F['markers'].items()) or 'none'), flush=True)
            tmp = Path(str(out) + '.partial'); shutil.rmtree(tmp, ignore_errors=True)
            B.write_profile(tmp, app, {'F': F, 'name': name or '', 'display': f'v{ver}', 'version': f'v{ver}', 'survey': 'Peanuts Native for Linux (Try it anyway)'})
            if 'NVN' not in F['markers'] and ({'Vulkan', 'EGL / OpenGL'} & set(F['markers'])):   # it draws through the Vulkan or OpenGL layer: no NVN shaders to split (pack_android.py no_nvn_shaders)
                t = (tmp / 'game.tsv').read_text(encoding='utf-8').replace('shaders (provisional profile)', 'shaders (provisional profile): no NVN shaders, it draws with ' + ' and '.join(sorted({'Vulkan', 'EGL / OpenGL'} & set(F['markers']))))
                (tmp / 'game.tsv').write_text(t, encoding='utf-8')
            shutil.rmtree(out, ignore_errors=True); os.replace(tmp, out)
            print(f'provisional profile: {out / "game.tsv"}', flush=True)
            print((out / 'game.tsv').read_text(encoding='utf-8'), flush=True)
        else: print(f'provisional profile: reusing {out / "game.tsv"}', flush=True)
        # game patches this release ships for an experimental profile (builder/game-patches/<id>/patches.py, in the engine copy as pnl-game-patches): MATCH_CUTS the
        # rewrite takes from the profile (DM_GAMES_DIR); a changed file changes the rewrite's key, so the game's code is rewritten with it
        gp = ENGINE / 'pnl-game-patches' / tid / 'patches.py'
        if gp.is_file() and (not (out / 'patches.py').is_file() or (out / 'patches.py').read_bytes() != gp.read_bytes()):
            shutil.copyfile(gp, out / 'patches.py'); print(f'game patches: {gp.parent.name}/patches.py put into the profile', flush=True)
        elif not gp.is_file() and (out / 'patches.py').is_file() and 'pnl_tool.py new-profile' in (out / 'patches.py').read_text(encoding='utf-8', errors='replace'):
            # one an earlier release put there and this one no longer ships (Xenoverse 2's full-rate patch: its models burst in Conton City): taken out, so the code is rewritten without it
            (out / 'patches.py').unlink(); print(f'game patches: {tid}/patches.py of an earlier release taken out of the profile', flush=True)
        gt = gp.with_name('patches.tsv')   # the same as data rows (Metroid Prime 4: Beyond), for profiles that come with none of their own
        if gt.is_file() and (not (out / 'patches.tsv').is_file() or (out / 'patches.tsv').read_bytes() != gt.read_bytes()):
            shutil.copyfile(gt, out / 'patches.tsv'); print(f'game patches: {tid}/patches.tsv put into the profile', flush=True)
        mapf = out / 'shader_map.tsv'
        if 'no nvn shaders' in (out / 'game.tsv').read_text(encoding='utf-8', errors='replace').lower():
            print('shaders: none to split (the game draws through Vulkan or OpenGL)', flush=True); return
        # the shaders the host saved in play because the library lacked them (pnl_tool.py launch sets DM_NVN_SHDUMP for an experimental profile; shader_split.py
        # nvn_dumps), and the add-ons' RomFS: the tables are made again when either is not what the last split read
        shd = Path(out_root) / f'{tid}.shdump'
        saved = sum(1 for f in shd.iterdir() if f.name.endswith('.code')) if shd.is_dir() else 0
        aoc = [f'{pack_dump.dlc_index(t, app)}={v}' for t, v in sorted(dlc.items())]   # as pack_android.py's own split names them
        stamp = f'add-ons {len(aoc)}\nsaved shaders {saved}\n'
        sf = out / 'split.stamp'
        has = mapf.is_file() and any(l.split('\t')[0].endswith('.bin') for l in mapf.read_text(encoding='utf-8', errors='replace').splitlines() if not l.startswith('#'))
        if has and sf.is_file() and sf.read_text(encoding='utf-8', errors='replace') == stamp:
            print(f'shaders: the profile has its shader tables already ({len(aoc)} add-ons, {saved} shaders saved in play)', flush=True); return
        if has: print(f'shaders: the tables are made again: {len(aoc)} add-ons and {saved} shaders saved in play now (the last split: ' + (sf.read_text(encoding="utf-8", errors="replace").strip().replace(chr(10), ", ") if sf.is_file() else 'the game alone') + ')', flush=True)
        # the full split (every RomFS file) into the profile's tables; the build then splits again as usual, targeted by them. As many workers as the free
        # memory carries (pnl_split.py workers): the full scan of a game's big archives with too many ran the Thor out of memory beside Steam (Sparus42/peanuts-native,
        # Umineko), and with 2 the search was an hour of Xenoverse 2's 94 minutes on Android. One that stops goes on once with 2, from
        # the files already searched (DM_SPLIT_RESUME)
        import pnl_split
        jobs = os.environ.get('J') or str(pnl_split.workers(8 if os.environ.get('DM_SPLIT_WORKER') else 4))
        shutil.rmtree(pnl_split.folder(out), ignore_errors=True)
        env = dict(os.environ, DM_GAME=tid, DM_GAMES_DIR=os.pathsep.join([str(Path(out_root))] + [d for d in os.environ.get('DM_GAMES_DIR', '').split(os.pathsep) if d and d != str(Path(out_root))]),
                   DM_SPLIT_FILES=str(work / 'shader_files.tsv'), J=jobs, DM_SPLIT_DIRECT='1', DM_SPLIT_RESUME=str(work / 'scan'))
        env.pop('DM_SPLIT_TARGETED', None)
        if saved: env['DM_NVN_SHDUMP_DIR'] = str(shd)
        else: env.pop('DM_NVN_SHDUMP_DIR', None)
        # Oodle-compressed game files (Bayonetta Origins' .pkz): decoded with the bundled open-source ooz worker, which touches the mark file when it is used
        ooz, mark = ENGINE / 'peanuts/.build/ooz/unoodle', out / 'oodle.used'
        mark.unlink(missing_ok=True)
        if 'DM_OODLE_OOZ' not in env and ooz.is_file(): env['DM_OODLE_OOZ'] = str(ooz)
        env['PNL_OOZ_NEW_PROFILE'] = str(mark)
        print('shaders: the full split of every RomFS file (a few minutes to an hour for a big game)', flush=True)
        split = lambda: subprocess.run([sys.executable, str(ENGINE / 'dm/gfx/tools/shader_split.py'), str(rom), str(exefs / 'main'), str(work / 'pkg'),
                            *[str(work / f) for f in ('shader_map.tsv', 'shader_facts.tsv', 'shader_pairs.tsv', 'pso_pairs.tsv')], *(['\x1f'.join(aoc)] if aoc else [])], env=env)
        r = split()
        if r.returncode and int(jobs) > 2 and 'J' not in os.environ:
            print(f'shaders: the search with {jobs} workers stopped (exit code {r.returncode}): going on with 2', flush=True)
            env['J'] = '2'; shutil.rmtree(work / 'pkg', ignore_errors=True); r = split()
        if r.returncode: fail(f'the shader split stopped (exit code {r.returncode})')
        if mark.is_file(): print('shaders: some of the game\'s files are Oodle-compressed: decoded with the bundled Oodle decoder', flush=True)
        rows = sum(1 for l in (work / 'shader_map.tsv').read_text(encoding='utf-8', errors='replace').splitlines() if l.split('\t')[0].endswith('.bin'))
        for f in ('shader_map.tsv', 'shader_facts.tsv', 'shader_pairs.tsv', 'pso_pairs.tsv', 'shader_files.tsv'):
            if (work / f).is_file(): shutil.copyfile(work / f, out / f)
        print(f'shaders: {rows} shaders in the profile\'s shader_map.tsv', flush=True)
        if not rows: fail('the shader split found no shader in the game\'s files: it keeps them in a form Peanuts Native does not read yet, so it cannot draw')
        (out / 'split.stamp').write_text(stamp, encoding='utf-8')
        pnl_split.keep(work, rom, exefs / 'main', aoc, out)   # for the build's own split (pack_android.py split_shaders)
    finally:
        shutil.rmtree(work, ignore_errors=True)


def after_pack(pack_dir, tid, out_root):
    tid = tid.upper(); p = Path(out_root) / tid / 'game.tsv'
    if not p.is_file(): return   # not an experimental profile
    shutil.rmtree(Path(out_root) / f'{tid}.split', ignore_errors=True)   # (a search the build had no use for)
    try: a32 = any(l.split('\t')[:2] == ['arch', 'a32'] for l in (Path(pack_dir) / 'pack.tsv').read_text(encoding='utf-8').splitlines())
    except OSError: a32 = False
    if a32: return   # a 32-bit game: translated apart (no fixups tables to read), its profile's mem_used holds
    sys.path.insert(0, str(ENGINE / 'dm' / 'games'))
    import profile_guess as pg, game as gamemod
    os.environ['DM_GAMES_DIR'] = os.pathsep.join([str(Path(out_root))] + [d for d in os.environ.get('DM_GAMES_DIR', '').split(os.pathsep) if d])
    mods = gamemod.load(tid).words('modules')
    try: used = pg.mem_used(pack_dir, mods) or 0x4000000
    except (OSError, KeyError, ValueError) as e: print(f'[RED] mem_used: the rewritten modules in {pack_dir} do not read ({e}): the profile keeps its value'); return
    lines, out = p.read_text(encoding='utf-8').splitlines(), []
    for l in lines:
        if l.startswith('mem_used\t'):
            if out and out[-1].startswith('# used memory'): out.pop()
            continue
        out.append(l)
    while out and not out[-1].strip(): out.pop()
    if used != 0x4000000: out += ['', '# used memory for the rewritten modules (the image less its bss, at least the default 64 MB): pnl_tool.py after-pack', f'mem_used\t{used:#x}']
    if out != lines:
        p.write_text('\n'.join(out) + '\n', encoding='utf-8')
    print(f'mem_used {used:#x}: from the rewritten modules ({", ".join(mods)})', flush=True)


def live_shaders(dump_dir, game_lib, live_dir):
    """Shaders made while the game runs (the launcher's live shader worker, while the game is played): the shaders the host saved because its library lacked them
    (DM_NVN_SHDUMP: <key>.ctl + <key>.code in dump_dir) that neither the game's library (game_lib, or -) nor an earlier live library (live_dir/*.lib) has, translated
    as upstream translates a mod's own shaders (dm/peanuts/mods/mod_shaders.py: a library the host searches after the game's) into live_dir/lib-<time>.lib. The
    host opens each new .lib there within a few seconds (scripts/patch_upstream.py PNL_LIVE_SHLIB_DIR), so the parts that were black draw without a rebuild.
    DM_GAME: the game's profile folder. Prints live=<file>, live=none (nothing new) or the build's [RED] lines"""
    import time
    dump_dir, live = Path(dump_dir), Path(live_dir)
    live.mkdir(parents=True, exist_ok=True)
    sys.path[:0] = [str(ENGINE / 'dm/peanuts/mods'), str(ENGINE / 'dm/gfx/tools'), str(ENGINE / 'dm/tools')]
    import mod_shaders as M
    import shader_split as S
    def scan(_romfs, split_dir):   # in place of the mod's RomFS scan: the saved shaders alone (shader_split.py nvn_dumps, as a split takes them)
        dumps = S.nvn_dumps(str(dump_dir))
        t = S.split_tables([], [], [], dumps, 1, None, {}, None)
        S.write_outputs(t, os.path.join(split_dir, 'pkg'), *(os.path.join(split_dir, n) for n in M.TABLES))
        return len(dumps)
    game_keys = M.library_keys
    def library_keys(path):   # the game's keys and every earlier live library's: only what none has is translated
        keys = set(game_keys(path))
        for f in sorted(live.glob('*.lib')): keys |= game_keys(str(f))
        return keys
    M.scan, M.library_keys = scan, library_keys
    if 'XLATE' not in os.environ:   # the translator as the Peanuts build runs it (pack_android.py peanuts_env)
        sys.path.insert(0, str(ENGINE / 'peanuts/scripts'))
        import prepare_pc_translator
        os.environ['XLATE'] = str(prepare_pc_translator.resolve())
    os.environ.setdefault('DMSH_VK_ZSTD_LEVEL', '3')
    out = live / f'.work-{os.getpid()}'
    shutil.rmtree(out, ignore_errors=True)
    os.environ['PN_MOD_SHADERS_WORK'] = str(live / f'.scan-{os.getpid()}')
    try:
        empty = out / 'romfs'; empty.mkdir(parents=True)
        code = M.main([str(empty), game_lib, str(out)])
        if code: print(f'[RED] live shaders: the build ended with code {code}'); return code
        lib = next(iter(sorted(out.glob('v-*/' + M.LIB))), None)
        if lib is None: print('live=none'); return 0
        dst = live / f'lib-{int(time.time() * 1000)}.lib'
        os.replace(lib, dst)   # one rename: the host opens only whole .lib files
        print(f'live={dst}')
        return 0
    finally:
        shutil.rmtree(out, ignore_errors=True); shutil.rmtree(live / f'.scan-{os.getpid()}', ignore_errors=True)


def main():
    a = sys.argv[1:]
    if len(a) == 4 and a[0] == 'launch': return launch(a[1], a[2], a[3])
    if len(a) >= 4 and a[0] == 'launch' and len(a) % 2 == 0:   # launch <pack> <nup> <data> [--fps <cap or "">] [--hz <display Hz>]
        o = dict(zip(a[4::2], a[5::2]))
        if set(o) <= {'--fps', '--hz', '--lang'}:   # --lang: an older launcher's; the language is the launcher's own (PNL_NACP_LANGS)
            f = o.get('--fps', '')
            return launch(a[1], a[2], a[3], int(f) if re.fullmatch(r'-?\d+', f) else None, int(o['--hz']) if o.get('--hz', '').isdigit() else 60)
    if len(a) == 2 and a[0] == 'fps-caps': return fps_caps_cmd(a[1])
    if len(a) == 4 and a[0] == 'fps-patch': return fps_patch(a[1], a[2], a[3])
    if len(a) in (4, 5) and a[0] == 'cheats-get': return cheats_get(*a[1:])
    if len(a) == 4 and a[0] == 'live-shaders': return live_shaders(a[1], a[2], a[3])
    if len(a) == 2 and a[0] == 'probe-nup': return probe_nup(a[1])
    if len(a) == 2 and a[0] == 'probe-dump': return probe_dump(a[1])
    if len(a) == 4 and a[0] == 's2-launch': return s2_launch(a[1], a[2], a[3])
    if len(a) == 5 and a[0] == 's2-launch' and a[4] == 'generic': return s2_launch(a[1], a[2], a[3], True)
    if len(a) == 5 and a[0] == 'aw-profile': return aw_profile(*a[1:])
    if len(a) == 3 and a[0] == 'catalog': return catalog(a[1], a[2])
    if len(a) == 3 and a[0] == 'import-dsmod': return import_dsmod(a[1], a[2])
    if len(a) in (2, 3) and a[0] == 'companions-list': return companions_list(*a[1:])
    if len(a) == 5 and a[0] == 'companion-get': return companion_get(*a[1:])
    if len(a) == 4 and a[0] == 'extract': return extract(a[1], a[2], a[3])
    if len(a) == 3 and a[0] == 'pchtxt': return pchtxt(a[1], a[2])
    if len(a) == 2 and a[0] == 'saves-emu': return saves_emu(a[1])
    if a == ['steam-accent']: return steam_accent()
    if len(a) in (4, 5) and a[0] == 'new-profile': return new_profile(*a[1:])
    if len(a) == 4 and a[0] == 'after-pack': return after_pack(a[1], a[2], a[3])
    if len(a) in (4, 5) and a[0] == 'save-import': return save_import(*a[1:])
    if len(a) == 4 and a[0] == 'save-export': return save_export(a[1], a[2], a[3])
    if len(a) == 3 and a[0] == 'save-backups': return save_backups(a[1], a[2])
    if len(a) >= 4 and a[0] == 'import-mod':
        g = a.index('--game') if '--game' in a else -1
        gn = a[g + 1] if g > 0 and g + 1 < len(a) else None
        rest = a[1:g] if g > 0 else a[1:]
        return import_mod(rest[0], rest[1], rest[2], rest[3] if len(rest) > 3 else None, gn)
    sys.exit(__doc__)


if __name__ == '__main__':
    try:
        main()
    except SystemExit:
        raise
    except Exception as e:   # the launcher shows the line
        fail(f'{type(e).__name__}: {e}')
