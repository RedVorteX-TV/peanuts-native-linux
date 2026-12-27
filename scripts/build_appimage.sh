#!/bin/sh
# Assembles Peanuts Native for Linux (aarch64) into an AppImage, from parts built beforehand (see README.md, "Building"):
#   $B/rt/peanuts-run        the game player (runtime/, cross-built for aarch64)        $B/la/peanuts-native   the launcher (launcher/)
#   $B/imp/nximport_cli      the importer (dm/peanuts/import)                            $B/prebuilt/           unoodle, _nxaes, _nxyaz0 for aarch64 / Python 3.14
#   $B/py-a64/python         Python 3.14 aarch64 (python-build-standalone) with capstone, lz4, zbic in site-packages
#   $B/pn                    the patched peanuts-native tree                             $CONDA/                dotnet-runtime and spirv-tools (conda-forge, linux-aarch64)
#   $B/companions/<title id>  the Eden Duo companion packages (scripts/build_companions.py)  $B/rt/peanuts-bottom  the bottom-screen window
#   $B/fonts                 standard.ttf, nintendo_ext.ttf (dm/tools/make_ext_font.py)  $INTER                 Inter-*.ttf
# Usage: build_appimage.sh <version> <out.AppImage>
set -eu
VER=${1:?version}; OUT=${2:?output}
HERE=$(cd "$(dirname "$0")/.." && pwd)
B=${B:-/home/claude/build}; CONDA=${CONDA:-/home/claude/dl/conda}; INTER=${INTER:-/home/claude/deps/inter}; SYSROOT=${SYSROOT:-/opt/a64}
A=$B/AppDir
STRIP=${STRIP:-aarch64-linux-gnu-strip}
rm -rf "$A"; mkdir -p "$A/usr/bin" "$A/usr/lib" "$A/usr/share/peanuts-native/fonts" "$A/usr/share/applications" "$A/usr/share/icons/hicolor/256x256/apps" "$A/usr/share/metainfo"

# programs
cp "$B/imp/libnximport.so" "$A/usr/lib/"
cp "$B/la/peanuts-native" "$B/rt/peanuts-run" "$B/rt/peanuts-bottom" "$B/imp/nximport_cli" "$A/usr/bin/"
$STRIP "$A/usr/bin/peanuts-native" "$A/usr/bin/peanuts-run" "$A/usr/bin/peanuts-bottom" "$A/usr/bin/nximport_cli"
for p in peanuts-native peanuts-run peanuts-bottom; do patchelf --set-rpath '$ORIGIN/../lib' "$A/usr/bin/$p"; done   # no build-machine paths
cp "$SYSROOT/lib/libSDL3.so.0" "$A/usr/lib/"; $STRIP "$A/usr/lib/libSDL3.so.0"
cp "$B/rt/libpnl_bionic.so" "$A/usr/lib/"; $STRIP "$A/usr/lib/libpnl_bionic.so"   # Android-only companion modules (pnl_bionic.c)
for f in "$B"/rt/libpn_mod_*.so; do cp "$f" "$A/usr/lib/"; $STRIP "$A/usr/lib/$(basename "$f")"; done   # mod libraries (dm/mods: Mario Kart 8 Deluxe's CTGP gates, DBFZ), opened by name by hle_mod.c
ls "$A"/usr/lib/libpn_mod_ctgp.so >/dev/null   # Mario Kart 8 Deluxe crashes without it (issue #11)
cp "$B/pn/android/app/src/peanuts/res/raw/amiibo_db.tsv" "$A/usr/share/peanuts-native/"   # AmiiboAPI (MIT): the amiibo list and what each does in which game
cp "$HERE/launcher/data/best.tsv" "$A/usr/share/peanuts-native/"   # Best settings per game
# spirv-val and its library (conda-forge spirv-tools; RPATH $ORIGIN/../lib)
SP=${SPIRV_DIR:-$CONDA/spirv-tools-2026.4-hde6636f_2}
cp "$SP/bin/spirv-val" "$A/usr/bin/"; cp "$SP/lib/libSPIRV-Tools.so" "$A/usr/lib/"
# .NET 10 runtime (conda-forge dotnet-runtime) for the shader translator
cp -a "${DOTNET_DIR:-$CONDA/dotnet-runtime-10.0.15-h4dd03ba_1/lib/dotnet}" "$A/usr/lib/dotnet"
# Python 3.14 with the packer's packages
cp -a "${PYTHON_DIR:-$B/py-a64/python}" "$A/usr/python"
rm -rf "$A/usr/python/lib/python3.14/test" "$A/usr/python/lib/python3.14/idlelib" "$A/usr/python/lib/python3.14/tkinter" "$A/usr/python/lib/python3.14/turtledemo" \
       "$A/usr/python/lib/python3.14/ensurepip" "$A/usr/python/share"
find "$A/usr/python" -name __pycache__ -type d -prune -exec rm -rf {} +

# the build engine: the peanuts-native tree without its development parts, with the prebuilt helpers the builder would otherwise compile
E=$A/usr/share/peanuts-native/engine
mkdir -p "$E"
( cd "$B/pn" && tar cf - --exclude=./.git --exclude=./docs --exclude=./wiki --exclude=./android/app --exclude='*/__pycache__' --exclude=./peanuts/.build . ) | ( cd "$E" && tar xf - )
mkdir -p "$E/peanuts/.build/nximport" "$E/peanuts/.build/ooz" "$E/peanuts/.build/pymod"
cp "$A/usr/bin/nximport_cli" "$E/peanuts/.build/nximport/nximport_cli"
cp "$B/prebuilt/unoodle" "$E/peanuts/.build/ooz/unoodle"
cp "$B/prebuilt/"_nx*.so "$E/peanuts/.build/pymod/"
cp "$HERE/builder/pnl_tool.py" "$E/pnl_tool.py"
cp "$HERE/builder/pnl_fps.py" "$E/pnl_fps.py"   # Game settings > 60 fps patch
cp "$HERE/builder/pnl_split.py" "$E/pnl_split.py"   # Try it anyway: one shader search a build
cp "$HERE/builder/pnl_kits.py" "$E/pnl_kits.py"   # Settings > Build kits
cp "$HERE/builder/pnl_mods.py" "$E/pnl_mods.py"   # a game's page > Get mods
cp "$B/7z/7zzs" "$A/usr/bin/7zz"; chmod 755 "$A/usr/bin/7zz"; mkdir -p "$A/usr/share/doc/7zip"; cp "$B/7z/License.txt" "$A/usr/share/doc/7zip/"   # opens mods packed as .7z and .rar (pnl_tool.py unpack)
# The build engine's identity: builds made by another identity are offered a rebuild. A release whose build tools did not change keeps the
# previous identity (ENGINE_VERSION=<that release's PNL_ENGINE_VERSION>), so games built with it stay ready to play.
# Without ENGINE_VERSION: ci/engine-compat.tsv's identity for this Peanuts Native version (a release of upstream), else "pn-<version>"
PNV=$(cat "$B/pn/peanuts/VERSION" 2>/dev/null | tr -d '\n')
[ -n "${ENGINE_VERSION:-}" ] || ENGINE_VERSION=$(awk -F'\t' -v v="$PNV" '$1 == v { print $2 }' "$HERE/ci/engine-compat.tsv" 2>/dev/null)
[ -n "${ENGINE_VERSION:-}" ] || ENGINE_VERSION="pn-$PNV"
echo "$ENGINE_VERSION" > "$E/PNL_ENGINE_VERSION"
# files brought into an installed engine copy without a new identity (core.cpp engine_ok): launcher helpers and patches for builds the identity did not cover
cp -a "$HERE/builder/game-patches" "$E/pnl-game-patches"   # game patches for experimental profiles (pnl_tool.py new-profile), with their licenses
# Cherry Native's Switch 1 profiles for games Peanuts Native has none of (ci/s1_cherry.txt): starting profiles for Try it anyway (pnl_tool.py new-profile)
CNS=$B/cherry-s1; CNURL=$(grep -v '^#' "$HERE/ci/s1_cherry.txt" | head -1 | cut -d' ' -f1); CNREF=$(grep -v '^#' "$HERE/ci/s1_cherry.txt" | head -1 | cut -d' ' -f2)
IDS=$(grep -o '^01[0-9A-Fa-f]\{14\}' "$HERE/ci/s1_cherry.txt")
if [ "$(git -C "$CNS" rev-parse HEAD 2>/dev/null)" != "$CNREF" ]; then
  rm -rf "$CNS"; mkdir -p "$CNS"
  { git -C "$CNS" init -q && git -C "$CNS" remote add origin "$CNURL" && git -C "$CNS" sparse-checkout set --no-cone $(for i in $IDS; do echo "/s1/dm/games/$i/"; done) &&
    git -C "$CNS" fetch -q --depth 1 --filter=blob:none origin "$CNREF" && git -C "$CNS" checkout -q FETCH_HEAD; } || { echo "(Cherry Native's Switch 1 profiles could not be fetched)"; rm -rf "$CNS"; }
fi
n=0; mkdir -p "$E/pnl-cherry-s1"
for i in $IDS; do if [ ! -d "$E/dm/games/$i" ] && [ -f "$CNS/s1/dm/games/$i/game.tsv" ]; then cp -a "$CNS/s1/dm/games/$i" "$E/pnl-cherry-s1/"; n=$((n + 1)); fi; done
echo "Cherry Native's Switch 1 profiles: $n starting profiles for Try it anyway"
# 3decker-NX's Switch 1 profiles (ci/s1_3decker.txt), the same way; each compressed, as their shader tables are 400 MB together
DKS=$B/3decker-s1; DKURL=$(grep -v '^#' "$HERE/ci/s1_3decker.txt" | head -1 | cut -d' ' -f1); DKREF=$(grep -v '^#' "$HERE/ci/s1_3decker.txt" | head -1 | cut -d' ' -f2)
IDS=$(grep -o '^01[0-9A-Fa-f]\{14\}' "$HERE/ci/s1_3decker.txt")
if [ "$(git -C "$DKS" rev-parse HEAD 2>/dev/null)" != "$DKREF" ]; then
  rm -rf "$DKS"; mkdir -p "$DKS"
  { git -C "$DKS" init -q && git -C "$DKS" remote add origin "$DKURL" && git -C "$DKS" sparse-checkout set --no-cone $(for i in $IDS; do echo "/dm/games/$i/"; done) &&
    git -C "$DKS" fetch -q --depth 1 --filter=blob:none origin "$DKREF" && git -C "$DKS" checkout -q FETCH_HEAD; } || { echo "(3decker-NX's Switch 1 profiles could not be fetched)"; rm -rf "$DKS"; }
fi
# the 32-bit games' profiles, as this engine takes them: its newest set of default switches is 3, and Luigi's Mansion 2 HD's two shaders that only its own compiler makes
# while it runs (saved on a phone by a scripted run) are left to "Make missing shaders while playing"
L2=$DKS/dm/games/010048701995E000
# Super Mario Maker 2: this engine's core lock is "lock"; the launcher keeps it on for the whole session and sets the command memory rule (core.cpp)
[ ! -f "$DKS/dm/games/01009B90006DC000/game.tsv" ] || sed -i 's/^core_preempt\tlock_always$/core_preempt\tlock/; /^cmd_reclaim\t/d' "$DKS/dm/games/01009B90006DC000/game.tsv"
for i in 0100EA80032EA000 0100F4C009322000 010048701995E000; do [ ! -f "$DKS/dm/games/$i/game.tsv" ] || sed -i 's/^baseline\t4$/baseline\t3/' "$DKS/dm/games/$i/game.tsv"; done
[ ! -d "$L2" ] || { sed -i '/glslc_capture/d; /^capture_keys\t/d' "$L2/game.tsv" "$L2/shader_map.tsv"; sed -i '/d3ff93e32f2f20dc/d; /5295c34e7179442e/d' "$L2"/*.tsv; }
n=0; mkdir -p "$E/pnl-3decker-s1"
for i in $IDS; do if [ ! -d "$E/dm/games/$i" ] && [ ! -d "$E/pnl-cherry-s1/$i" ] && [ -f "$DKS/dm/games/$i/game.tsv" ]; then
  tar -C "$DKS/dm/games" --sort=name --owner=0 --group=0 --mtime=@0 -cf - "$i" | xz -T0 -6 > "$E/pnl-3decker-s1/$i.tar.xz"; n=$((n + 1)); fi; done
echo "3decker-NX's Switch 1 profiles: $n starting profiles for Try it anyway"
printf '%s\n' dm/games/0100606026F12000/patches.py > "$E/PNL_ENGINE_SYNC"
(cd "$E" && find pnl-game-patches -type f | sort) >> "$E/PNL_ENGINE_SYNC"
echo "${UPSTREAM_COMMIT:-unknown}" | cut -c1-12 > "$E/PNL_UPSTREAM_COMMIT"
# the copy's content, for an installed copy to know it is older (core.cpp engine_ok)
( cd "$E" && find . -type f ! -name PNL_ENGINE_STAMP -print0 | LC_ALL=C sort -z | xargs -0 sha256sum ) | sha256sum | cut -c1-16 > "$E/PNL_ENGINE_STAMP"

# the launcher's files
S=$A/usr/share/peanuts-native
# Switch 2 games (ci/build_s2.sh): Cherry Native's engine, one program per game, and its packer's tree
if [ -d "$B/s2/bin" ] && [ -n "$(ls -A "$B/s2/bin")" ]; then
  mkdir -p "$A/usr/lib/cherry"; cp "$B"/s2/bin/nxhost_* "$A/usr/lib/cherry/"
  for f in "$A"/usr/lib/cherry/nxhost_*; do patchelf --set-rpath '$ORIGIN/..' "$f"; done
  cp -a "$B/s2/engine" "$S/cherry-engine"; cp "$B/s2/CHERRY_COMMIT" "$S/cherry-engine/"; cp "$B/s2/CHERRY_URL" "$S/cherry-engine/" 2>/dev/null || true
fi
# mod ports (CTGP Deluxe and the like): Peanuts Native's own ModPort and its file formats (plain Java), with builder/modport/PnlModPort.java to run them,
# and a small Java runtime (java.base only) for them
JS=$B/pn/android/app/src/main/java/dev/peanuts/mods; MP=$B/modport; rm -rf "$MP"; mkdir -p "$MP/src/dev/peanuts/mods" "$MP/cls"
cp "$JS/ModPort.java" "$JS/Sarc.java" "$JS/Msbt.java" "$JS/Bntx.java" "$JS/Bflyt.java" "$JS/Bflan.java" "$HERE/builder/modport/PnlModPort.java" "$MP/src/dev/peanuts/mods/"
javac --release 17 -nowarn -d "$MP/cls" "$MP"/src/dev/peanuts/mods/*.java
jar --create --file "$S/modport.jar" -C "$MP/cls" .
jlink --add-modules java.base --strip-debug --no-man-pages --no-header-files --compress=2 --output "$A/usr/lib/jre"
echo "$VER" > "$S/VERSION"
# bundled Turnip drivers (ci/build_turnip.sh), picked in Settings › Graphics driver (core.cpp sets VK_DRIVER_FILES)
[ -d "$B/turnip" ] && [ -n "$(ls -A "$B/turnip" 2>/dev/null)" ] && cp -a "$B/turnip" "$S/turnip" || true
cp "$INTER/Inter-Regular.ttf" "$INTER/Inter-SemiBold.ttf" "$INTER/InterDisplay-Bold.ttf" "$S/fonts/"
cp "$INTER/LICENSE.txt" "$S/fonts/Inter-LICENSE.txt"
cp "$B/fonts/standard.ttf" "$B/fonts/nintendo_ext.ttf" "$S/fonts/"
mkdir -p "$S/fonts/starfox"; cp "$HERE/assets/starfox-fonts/"* "$S/fonts/starfox/"   # Star Fox's companion page (ci/aw/pnl_starfox.c)
python3 "$HERE/builder/pnl_tool.py" catalog "$B/pn/peanuts/games.json" "$S/catalog.tsv"
# the kit versions the profiles in here are as new as (ci/build.sh), of the games that have one: a game without is offered its kit
if [ -f "$B/dlc-names.tsv" ]; then cp "$B/dlc-names.tsv" "$S/dlc-names.tsv"; echo "dlc names: $(wc -l < "$S/dlc-names.tsv") in the AppImage"; fi
if [ -f "$B/kit-versions.tsv" ]; then   # (this script runs under plain sh: no $'\t')
  while IFS="$(printf '\t')" read -r i v; do [ ! -f "$E/dm/games/$i/game.tsv" ] || printf '%s\t%s\n' "$i" "$v"; done < "$B/kit-versions.tsv" > "$S/kit-versions.tsv"
  echo "build kits: $(wc -l < "$S/kit-versions.tsv") profiles with a kit version"
  [ -s "$S/kit-versions.tsv" ] || { echo "no profile got its kit version" >&2; exit 1; }
fi
cp "$HERE/appimage/install-max-clocks.sh" "$S/"
# the bottom screen's companion packages, one folder per title id
[ -d "$B/companions" ] && cp -a "$B/companions" "$S/companions"
cp "$HERE/appimage/peanuts-native.png" "$S/peanuts-native.png"
cp "$HERE/appimage/peanuts-native.png" "$A/usr/share/icons/hicolor/256x256/apps/peanuts-native.png"
cp "$HERE/appimage/peanuts-native.png" "$A/peanuts-native.png"; ln -sf peanuts-native.png "$A/.DirIcon"
cp "$HERE/LICENSE" "$S/LICENSE" 2>/dev/null || cp "$B/pn/LICENSE" "$S/LICENSE"
cp "$HERE/THIRD-PARTY.md" "$S/" 2>/dev/null || true
cp "$HERE/appimage/peanuts-native.desktop" "$A/peanuts-native.desktop"
cp "$HERE/appimage/peanuts-native.desktop" "$A/usr/share/applications/"
cp "$HERE/appimage/io.github.peanuts_native.linux.appdata.xml" "$A/usr/share/metainfo/" 2>/dev/null || true
cp "$HERE/appimage/AppRun" "$A/AppRun"; chmod 755 "$A/AppRun"

# the AppImage: the type 2 runtime for aarch64 (AppImage/type2-runtime) followed by the AppDir as a zstd squashfs, which is all an AppImage is
RUNTIME=${RUNTIME:-$B/runtime-aarch64}
SQ=$B/AppDir.squashfs; rm -f "$SQ"
mksquashfs "$A" "$SQ" -root-owned -noappend -comp zstd -Xcompression-level 15 -b 1M -quiet
cat "$RUNTIME" "$SQ" > "$OUT"; chmod 755 "$OUT"; rm -f "$SQ"
ls -la "$OUT"; sha256sum "$OUT"
