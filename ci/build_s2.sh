#!/bin/bash
# Switch 2 games: Asterwake's engine (ci/cherry.txt; Banana Native's Switch 2 host, with its aarch64 Linux front end, linux/host) built natively here, one program per game
# (the game's profile is compiled in, as on Android and in its own Linux build), and the parts of its tree its packer needs (scripts/pack_android.py).
#
#   ci/build_s2.sh <work folder> <SDL3 prefix> <out folder>
#     env: CHERRY_URL, CHERRY_REF  the engine's repository and commit (default: ci/cherry.txt)
# Writes <out>/bin/nxhost_<title ID> for each game of ci/s2_games.txt that builds, <out>/engine (the packer's tree) and <out>/CHERRY_COMMIT.
# The programs are kept in <work folder>/s2cache/<commit>: a release whose Cherry commit did not change builds nothing again.
set -euo pipefail
W=${1:?work}; PFX=${2:?SDL3 prefix}; OUT=${3:?out}
HERE=$(cd "$(dirname "$0")/.." && pwd)
read -r URL0 REF0 < <(grep -v '^#' "$HERE/ci/cherry.txt" | head -1)
URL=${CHERRY_URL:-$URL0}; REF=${CHERRY_REF:-$REF0}
J=$(nproc)
C=$W/cherry
if [ ! -d "$C/.git" ] || [ "$(git -C "$C" rev-parse HEAD 2>/dev/null)" != "$REF" ] || [ "$(git -C "$C" remote get-url origin 2>/dev/null)" != "$URL" ]; then
  rm -rf "$C"
  git clone -q --filter=blob:none --no-checkout "$URL" "$C"
  git -C "$C" sparse-checkout set --no-cone '/*' '!/s1/' '!/wiki/' '!/docs/' '!/android/app/' '!/dm/games/01*/' '!/dm/ios/' '/dm/ios/tools/ios_metal.py' '!/dm/mac/' \
    $(grep -o '^01[0-9A-Fa-f]\{14\}' "$HERE/ci/s2_games.txt" | sed 's|.*|/dm/games/&/|')
  git -C "$C" checkout -q "$REF"
fi
SHA=$(git -C "$C" rev-parse HEAD)
# Switch 2 profiles Asterwake has none of: Cherry Native's (ci/s2_cherry.txt), put into its tree where it has no profile of its own. Not fetched: none of them
read -r CNURL CNREF < <(grep -v '^#' "$HERE/ci/s2_cherry.txt" | head -1)
CN=$W/cherry-native
if [ "$(git -C "$CN" rev-parse HEAD 2>/dev/null)" != "$CNREF" ]; then
  rm -rf "$CN"; mkdir -p "$CN"
  { git -C "$CN" init -q && git -C "$CN" remote add origin "$CNURL" && git -C "$CN" sparse-checkout set --no-cone '/dm/games/04*/' &&
    git -C "$CN" fetch -q --depth 1 --filter=blob:none origin "$CNREF" && git -C "$CN" checkout -q FETCH_HEAD; } || { echo "(Cherry Native's Switch 2 profiles could not be fetched)"; rm -rf "$CN"; }
fi
# Banana Native's newer copies of them (ci/s2_banana.txt), preferred; Cherry's is the fallback when a game's program does not build with Banana's (below)
read -r BNURL BNREF < <(grep -v '^#' "$HERE/ci/s2_banana.txt" | head -1)
BN=$W/banana-native
if [ "$(git -C "$BN" rev-parse HEAD 2>/dev/null)" != "$BNREF" ]; then
  rm -rf "$BN"; mkdir -p "$BN"
  { git -C "$BN" init -q && git -C "$BN" remote add origin "$BNURL" && git -C "$BN" sparse-checkout set --no-cone '/dm/games/04*/' &&
    git -C "$BN" fetch -q --depth 1 --filter=blob:none origin "$BNREF" && git -C "$BN" checkout -q FETCH_HEAD; } || { echo "(Banana Native's Switch 2 profiles could not be fetched)"; rm -rf "$BN"; }
fi
cn=0; bn=0; for id in $(grep -o '^04[0-9A-Fa-f]\{14\}' "$HERE/ci/s2_cherry.txt"); do
  [ -d "$C/dm/games/$id" ] && continue
  if [ -f "$BN/dm/games/$id/game.tsv" ]; then cp -a "$BN/dm/games/$id" "$C/dm/games/"; touch "$C/dm/games/$id/.pnl-banana"; bn=$((bn + 1))
  elif [ -f "$CN/dm/games/$id/game.tsv" ]; then cp -a "$CN/dm/games/$id" "$C/dm/games/"; cn=$((cn + 1)); fi; done
echo "Switch 2 profiles Asterwake has none of: $bn from Banana Native, $cn from Cherry Native, put into Asterwake's tree"
# Cherry's Linux CMakeLists lags its Android one: the host's companion.c needs the aw_companion library
python3 - "$C/linux/host/CMakeLists.txt" <<'PY'
import sys
p = sys.argv[1]; s = open(p).read()
if "aw_companion" not in s:
    a = "# tls_slot.c first"
    b = "target_link_libraries(nxhost PRIVATE vpx "
    assert s.count(a) == 1 and s.count(b) == 1, "Cherry CMakeLists changed"
    s = s.replace(a, 'file(GLOB companion_api CONFIGURE_DEPENDS "${TP}/*/aw_companion.h")\n'
                     'get_filename_component(companion_src "${companion_api}" DIRECTORY)\n'
                     'add_subdirectory("${companion_src}" ${CMAKE_CURRENT_BINARY_DIR}/companion)\n\n' + a)
    s = s.replace(b, "target_link_libraries(nxhost PRIVATE aw_companion vpx ")
    c = "project(nxhost_linux C ASM)"
    assert s.count(c) == 1, "Cherry CMakeLists changed"
    s = s.replace(c, "project(nxhost_linux C CXX ASM)")   # the companion is C++: CXX must be on at the top level
    open(p, "w").write(s)
PY
# The shared host (GAME=generic: nxhost_generic), as android/host/CMakeLists.txt builds it, for Linux: the game's title, modules and memory come from the pack's
# generated game.tsv (pack_android.py with DM_GAMES_DIR), which main_linux.c reads from DM_GENERIC_PROFILE / _TITLE / _MODULES / _BUILD (Android: Native.configureGeneric)
python3 - "$C/linux/host/CMakeLists.txt" "$C/linux/host/main_linux.c" <<'PY'
import sys
p, m = sys.argv[1], sys.argv[2]
s = open(p).read()
if "DM_GENERIC_HOST" not in s:
    def rep(a, b):
        global s
        assert s.count(a) == 1, "Asterwake's linux/host/CMakeLists.txt changed: " + a[:60]
        s = s.replace(a, b)
    rep("list(APPEND HOST_C ${HOST_ANDROID_C})\n",
        'if(GAME STREQUAL "generic")   # PNL: the shared host leaves out the game-specific Android files (their constructors register observation gates)\n'
        "  list(APPEND HOST_C ${HOST}/android/aac_android.c ${HOST}/android/input_android.c ${HOST}/android/input_map.c ${AND}/generic/generic_profile.c)\n"
        "else()\n  list(APPEND HOST_C ${HOST_ANDROID_C})\nendif()\n")
    a = s[s.index("set(GAME_H ${GEN}/${GAME}/game_profile.h)"):]
    a = a[:a.index('COMMENT "prewarm seed ${GAME}")') + len('COMMENT "prewarm seed ${GAME}")')]
    rep(a, 'if(GAME STREQUAL "generic")   # PNL\n'
           "  set(GAME_H ${GEN}/generic/game_profile.h)\n"
           "  add_custom_command(OUTPUT ${GAME_H} COMMAND ${Python3_EXECUTABLE} ${ROOT}/dm/games/game.py generic-header ${AND}/generic ${GAME_H}\n"
           "    DEPENDS ${AND}/generic/game.tsv ${ROOT}/dm/games/game.py)\n"
           "  set(SEED_H ${AND}/generic/vk_prewarm_seed.h)\n"
           "  add_custom_target(nxhost_seed)\n"
           "else()\n" + a + "\nendif()")
    rep("set_target_properties(nxhost PROPERTIES OUTPUT_NAME nxhost_${GAME})\n",
        "set_target_properties(nxhost PROPERTIES OUTPUT_NAME nxhost_${GAME})\n"
        'if(GAME STREQUAL "generic")   # PNL\n'
        "  target_compile_definitions(nxhost PRIVATE DM_GENERIC_HOST=1)\n"
        "  target_include_directories(nxhost PRIVATE ${AND}/generic)\n"
        "  set_source_files_properties(${AND}/generic/generic_profile.c PROPERTIES COMPILE_OPTIONS -U__ANDROID__)   # its JNI half is Android's (main_linux.c reads the profile)\n"
        "endif()\n")
    open(p, "w").write(s)
t = open(m).read()
if "DM_GENERIC_PROFILE" not in t:
    a = "    return nxhost_main(argc, argv);\n}"
    assert t.count(a) == 1, "Asterwake's linux/host/main_linux.c changed"
    t = t.replace(a, "#ifdef DM_GENERIC_HOST\n"
        "    {   // PNL: the pack's generated profile, before any guest code (Android: Native.configureGeneric)\n"
        '        const char *f = getenv("DM_GENERIC_PROFILE"), *t = getenv("DM_GENERIC_TITLE"), *m = getenv("DM_GENERIC_MODULES"), *b = getenv("DM_GENERIC_BUILD");\n'
        '        const char *e = f && t && m && b ? generic_profile_read(&dm_generic, f, t, m, b) : "DM_GENERIC_PROFILE, DM_GENERIC_TITLE, DM_GENERIC_MODULES and DM_GENERIC_BUILD are not all set";\n'
        '        if (e) { fprintf(stderr, "[RED] shared host: %s (%s)\\n", e, f ? f : "no profile"); return 78; }\n'
        "    }\n#endif\n" + a)
    t = t.replace("#include <stdint.h>\n", "#include <stdint.h>\n#ifdef DM_GENERIC_HOST\n#include \"generic_profile.h\"\n#endif\n", 1)
    assert "generic_profile.h" in t
    open(m, "w").write(t)
PY
# M_PURGE is Bionic's; glibc gives free heap pages back with malloc_trim
sed -i 's/mallopt(M_PURGE, 0);/malloc_trim(0);/' "$C/dm/gfx/vk_android/vka_pso.c"
# Rhythm Heaven Groove's Yum Bot song asks for two corrupt images (48000x1 with 49 levels, 1x270533254 with 257 samples) and the Thor's Turnip crashes in
# tu_image_init on them: the same vkCreateImage wrapper as the Peanuts engine's (scripts/patch_upstream.py), which logs an image the driver does not support
# and with PNL_IMG_GUARD=1 refuses it; pnl_img_dump lists the last images at a crash
python3 - "$HERE/scripts" "$C" <<'PY'
import sys
sys.path.insert(0, sys.argv[1]); import patch_upstream as P
root = sys.argv[2]
ed = [(f, o, n.replace('#ifdef PEANUTS_LINUX', '#ifdef NX_LINUX')) for f, o, n in P.EDITS if f == 'dm/gfx/vk_android/vka_dev.c' and 'pnl_img' in n]
assert len(ed) == 2, ed
ed.append(('dm/host/crash.c', '    dm_backtrace(PLAT_UC_FP(uc));\n',
           '    {   extern void pnl_img_dump(void) __attribute__((weak)); if (pnl_img_dump) pnl_img_dump(); }   // PNL: the images last asked of the driver (vka_dev.c)\n    dm_backtrace(PLAT_UC_FP(uc));\n'))
for f, o, n in ed:
    path = f'{root}/{f}'; t = open(path).read()
    if 'pnl_img' in t and f.endswith('crash.c'): continue
    if n in t: continue
    assert t.count(o) == 1, (f, t.count(o))
    open(path, 'w').write(t.replace(o, n))
print('PNL image guard in', root)
PY
# Audio: this port's AAudio over SDL3 (runtime/src/pnl_aaudio.c) in place of Asterwake's linux/shim/shim_aaudio.c, the same functions: 1024-frame chunks from the
# sound server and a burst as big as the chunk the device really takes (512 and a fixed 256 garbled Octopath Traveler 0 and FINAL FANTASY on the Thor)
cp "$HERE/runtime/src/pnl_aaudio.c" "$C/linux/shim/shim_aaudio.c"
# The companion's reads of memory outside the game's own (ci/aw/patch_companion.py): Unreal games on Asterwake allocate from the host's heap (its rewriter cuts
# FMallocBinned3), so FINAL FANTASY RESONANCE's name pool was refused and its companion said "Unsupported game version"
python3 "$HERE/ci/aw/patch_companion.py" "$C"
# The in-game menu (Start + Select) as on Peanuts (ci/aw/patch_menu.py: runtime/src/pnl_menu.c and ci/aw/pnl_aw_menu.c in linux/shim, front_sdl.c's pad events through it)
python3 "$HERE/ci/aw/patch_menu.py" "$C" "$HERE"
# The stats page on the bottom screen for games with no companion, as on Peanuts (ci/aw/patch_stats.py: runtime/src/pnl_stats.c and ci/aw/pnl_aw_stats.c in linux/host)
python3 "$HERE/ci/aw/patch_stats.py" "$C" "$HERE"
# Star Fox's companion on the bottom screen (ci/aw/pnl_starfox.c)
python3 "$HERE/ci/aw/patch_starfox.py" "$C" "$HERE"
# Its shader step's workers as processes (ci/aw/patch_vkbuild.py): its own are sub-interpreters, which cannot start the translator program Linux has, so the step
# ran on about one core (the launcher sets DMSH_VK_PROC_WORKERS=1). Left out, with a line, when the file is not the one the patch knows
# A Switch 2 profile without shader tables (ci/s2_cherry.txt) takes the dump's, as Cherry Native's Prepare does (ci/aw/patch_adopt_tables.py)
python3 "$HERE/ci/aw/patch_adopt_tables.py" "$C"
# A game with no profile of its own reaches its shader split (ci/aw/patch_generated_split.py): the map was checked before the split filled it
python3 "$HERE/ci/aw/patch_generated_split.py" "$C"
# H.264 movies and AAC sounds decoded as on Peanuts (ci/aw/patch_media.py: runtime/src/pnl_mediacodec.c as linux/shim/shim_media.c, FFmpeg from the prefix)
python3 "$HERE/ci/aw/patch_media.py" "$C" "$HERE"
# A sampler table of 32,768 IDs, as Peanuts' (ci/aw/patch_samplers.py): the samplers of later sampler pools were dropped past 4,096
python3 "$HERE/ci/aw/patch_samplers.py" "$C"
# Buffer -> texture copies mirrored into the texture's storage, as Peanuts does, where DM_VK_B2T_MIRROR=1 (ci/aw/patch_b2t.py: DRAGON BALL XENOVERSE 2's HUD and scenery)
python3 "$HERE/ci/aw/patch_b2t.py" "$C" "$HERE/ci/aw"
# Fixes and speed-ups from Alpine, the same engine tuned on a Thor (ci/aw/patch_alpine.py)
python3 "$HERE/ci/aw/patch_alpine.py" "$C"
# Fixes 3decker-NX (396b34f1, GPL-3.0) and Banana Native (MIT) made to the same engine: images and views retired one submission later (they could go while the GPU still
# read them), refused submissions and presents, viewport ranges, room for a sparse bind batch, more learned view formats
git -C "$C" apply -p1 "$HERE/ci/aw/upstream_fixes.diff"
python3 "$HERE/ci/aw/patch_vkbuild.py" "$C" "$HERE/ci/aw" || echo "(Asterwake's shader step keeps its threads: the worker-process patch did not apply)"
# Shader translator fixes from S2Arm (github.com/jhaizhou-ops/S2Arm; as patches/s2arm_shader_fixes.diff in Peanuts, and UBMSK, WARPSYNC, F2I to 64 bits of Switch 2 code)
# (after the worker processes, whose step compares the library version with the hosts' header)
git -C "$C" apply -p1 "$HERE/ci/aw/s2arm_xlate.diff"
# Splatoon Raiders: Alpine's rendering fixes, each behind a switch the launcher sets for that game, and its companion on the bottom screen (ci/aw/patch_raiders.py)
python3 "$HERE/ci/aw/patch_raiders.py" "$C" "$HERE"
echo "Switch 2 engine: $URL $SHA"
CACHE=$W/s2cache/$SHA-$(cat "$0" "$HERE/scripts/patch_upstream.py" "$HERE"/ci/aw/* "$HERE/ci/s2_cherry.txt" "$HERE/ci/s2_banana.txt" "$HERE/runtime/src/pnl_aaudio.c" "$HERE"/runtime/src/pnl_menu.[ch] "$HERE/runtime/src/pnl_amiibo.h" "$HERE/runtime/src/pnl_stats.c" "$HERE/runtime/src/pnl_mediacodec.c" | sha1sum | cut -c1-8); mkdir -p "$CACHE"   # (a change of this script's patches builds again)
rm -rf "$OUT"; mkdir -p "$OUT/bin" "$W/s2b"
# The translator again from that source, as ci/build.sh does for Peanuts': its dlls, their fingerprints in dmsh_chain.lock and the chain headers the programs are built with.
# Kept with the programs: a cached program and the packer's translator must name the same chain (a library of an older one plays meanwhile: same ABI)
T=$C/dm/gfx/tools; DN=$W/dotnet-sdk/dotnet
if [ ! -f "$CACHE/xlate/done" ]; then
  rm -rf "$CACHE/xlate" "$W/xlate_s2"; mkdir -p "$CACHE/xlate/bin"
  DOTNET_CLI_TELEMETRY_OPTOUT=1 DOTNET_NOLOGO=1 "$DN" build "$T/dmsh_xlate/dmsh_xlate.csproj" -c Release -nologo -v quiet -o "$W/xlate_s2"
  cp "$W/xlate_s2"/*.dll "$W/xlate_s2/dmsh_xlate.deps.json" "$W/xlate_s2/dmsh_xlate.runtimeconfig.json" "$CACHE/xlate/bin/"
  rm -rf "$W/xlate_s2"; touch "$CACHE/xlate/done"
fi
rm -rf "$T/dmsh_xlate/obj" "$T/dmsh_xlate/bin"
cp -f "$CACHE/xlate/bin"/* "$T/dmsh_xlate_bin/"
python3 - "$T" <<'PY'
import sys, os, hashlib
t = sys.argv[1]; lock = os.path.join(t, 'dmsh_chain.lock'); out = []; n = 0
for l in open(lock):
    k = l.split('\t', 1)[0]
    if k in ('dmsh_xlate.dll', 'Ryujinx.Graphics.Shader.dll', 'Ryujinx.Common.dll'):
        l = f"{k}\t{hashlib.sha256(open(os.path.join(t, 'dmsh_xlate_bin', k), 'rb').read()).hexdigest()[:16]}\n"; n += 1
    out.append(l)
assert n == 3, "Asterwake's dmsh_chain.lock changed"
open(lock, 'w').writelines(out)
PY
( cd "$T" && python3 dmsh_chain.py --header && python3 vk_android_build.py --header )
sha=$("$DN" "$T/dmsh_xlate_bin/dmsh_xlate.dll" --source-sha)
grep -q "^xlate_source	$sha$" "$T/dmsh_chain.lock" || { echo "the Switch 2 translator does not match its lock ($sha)"; exit 1; }
export CCACHE_DIR=$W/ccache CCACHE_MAXSIZE=3G
L=; command -v ccache >/dev/null && L="-DCMAKE_C_COMPILER_LAUNCHER=ccache -DCMAKE_CXX_COMPILER_LAUNCHER=ccache"
ok=0; bad=
for id in $(grep -o '^0[14][0-9A-Fa-f]\{14\}' "$HERE/ci/s2_games.txt") generic $(grep -o '^04[0-9A-Fa-f]\{14\}' "$HERE/ci/s2_cherry.txt"); do
  if [ ! -x "$CACHE/nxhost_$id" ]; then
    [ "$id" = generic ] || [ -f "$C/dm/games/$id/game.tsv" ] || { echo "$id: no profile in this engine commit"; bad="$bad $id"; continue; }
    B=$W/s2b/$id
    if CC=clang CXX=clang++ ASM=clang cmake -S "$C/linux/host" -B "$B" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DGAME="$id" -DNX_SYSROOT="$PFX" $L >"$B.log" 2>&1 &&
       ninja -C "$B" -j"$J" >>"$B.log" 2>&1; then
      cp "$B/nxhost_$id" "$CACHE/nxhost_$id"; strip "$CACHE/nxhost_$id" || true
      rm -rf "$B"
    elif [ -f "$C/dm/games/$id/.pnl-banana" ] && [ -f "$CN/dm/games/$id/game.tsv" ] && rm -rf "$B" "$C/dm/games/$id" && cp -a "$CN/dm/games/$id" "$C/dm/games/" &&
         echo "$id: did not build with Banana Native's profile: Cherry Native's instead" && tail -15 "$B.log" &&
         CC=clang CXX=clang++ ASM=clang cmake -S "$C/linux/host" -B "$B" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DGAME="$id" -DNX_SYSROOT="$PFX" $L >"$B.log" 2>&1 &&
         ninja -C "$B" -j"$J" >>"$B.log" 2>&1; then
      cp "$B/nxhost_$id" "$CACHE/nxhost_$id"; strip "$CACHE/nxhost_$id" || true; touch "$CACHE/cherry_$id"   # (a cached program keeps the profile it was built with)
      rm -rf "$B"
    else
      echo "$id: did not build:"; tail -40 "$B.log" || true; bad="$bad $id"; rm -rf "$B"
      [ "$ok" = 0 ] && { echo "first Switch 2 build failed: skipping the rest"; break; }
      continue
    fi
  fi
  if [ -f "$CACHE/cherry_$id" ] && [ -f "$C/dm/games/$id/.pnl-banana" ] && [ -f "$CN/dm/games/$id/game.tsv" ]; then rm -rf "$C/dm/games/$id"; cp -a "$CN/dm/games/$id" "$C/dm/games/"; fi
  cp "$CACHE/nxhost_$id" "$OUT/bin/"; ok=$((ok + 1))
done
echo "Switch 2 programs: $ok built${bad:+, not built:$bad}"
[ "$ok" -gt 0 ] || exit 1
# the packer's tree: what scripts/pack_android.py and the tools it runs read (dm/games for the Switch 2 profiles, dm/tools, dm/gfx/tools, scripts)
E=$OUT/engine; mkdir -p "$E/dm/gfx" "$E/dm/games"
# + what the shader tools hash (dmsh_chain.py FILES: dm/ios/tools/ios_metal.py and Ryujinx's shader sources; xlate_tree.py: the Ryujinx projects)
( cd "$C" && tar cf - --exclude='*/__pycache__' scripts dm/tools dm/gfx/tools dm/gfx/nvn linux/tools dm/ios/tools/ios_metal.py \
    dm/third_party/ryujinx/src/Ryujinx.Graphics.Shader dm/third_party/ryujinx/src/Ryujinx.Common dm/third_party/ryujinx/src/Spv.Generator ) | ( cd "$E" && tar xf - )
cp "$C"/dm/games/*.py "$E/dm/games/" 2>/dev/null || true
for f in "$C"/dm/games/*; do [ -f "$f" ] && cp "$f" "$E/dm/games/"; done
for id in $(cd "$OUT/bin" && ls | sed 's/^nxhost_//'); do if [ -d "$C/dm/games/$id" ]; then cp -a "$C/dm/games/$id" "$E/dm/games/"; fi; done
# a generated profile's guess (profile_guess.py) needs the host's hook names, which it reads from dm/host's sources unless they are packed (the APK's nxPackHostHooks)
python3 "$C/dm/games/profile_guess.py" --write-host-hooks "$E/dm/games/host_hooks.txt"
[ -s "$E/dm/games/host_hooks.txt" ] || { echo "no host_hooks.txt"; exit 1; }
# The packer must work from this copy alone: its shader chain version is the one the hosts were compiled with (dm/gfx/nvn/dmsh_chain.h)
V=$(cd "$E" && python3 dm/gfx/tools/dmsh_chain.py)
grep -q "$V" "$C/dm/gfx/nvn/dmsh_chain.h" || { echo "the packer's shader chain $V is not the hosts' ($(grep -o '"[0-9a-f]\{12\}"' "$C/dm/gfx/nvn/dmsh_chain.h" | head -1)): a file it hashes is missing from the copy"; exit 1; }
echo "shader chain $V"
echo "$SHA" > "$OUT/CHERRY_COMMIT"
echo "$URL" > "$OUT/CHERRY_URL"   # the launcher downloads Asterwake's own profile of a game without a host here from it (pnl_tool.py aw-profile)
