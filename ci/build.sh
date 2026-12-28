#!/bin/bash
# Peanuts Native for Linux: the whole build, from the newest Peanuts Native to the AppImage, on a native arm64 Ubuntu 24.04 machine
# (GitHub's ubuntu-24.04-arm runner; .github/workflows/release.yml runs it). Nothing is cross-compiled here.
#
#   ci/build.sh <version> <out folder>
#     env: UPSTREAM_REF   the igawa6/peanuts-native commit or branch to build (default: the one ci/upstream.txt names)
#          COMPANIONS_REF the igawa6/eden-duo-companions commit (default: its default branch)
#          W              the work folder (default: ./work)
# Writes <out>/PeanutsNative-aarch64.AppImage, its .sha256, <out>/upstream.txt (the commits built) and <out>/notes.md.
set -euo pipefail
VER=${1:?version}; OUT=$(mkdir -p "${2:?out folder}" && cd "$2" && pwd)
HERE=$(cd "$(dirname "$0")/.." && pwd)
W=$(mkdir -p "${W:-$HERE/work}" && cd "${W:-$HERE/work}" && pwd)
J=$(nproc)
PFX=$W/prefix
DL=$W/dl; mkdir -p "$DL" "$PFX"
say() { echo; echo "=== $*"; }
fetch() { [ -s "$DL/$2" ] || curl -fL --retry 4 -o "$DL/$2" "$1"; [ -z "${3:-}" ] || echo "$3  $DL/$2" | sha256sum -c -; }
[ "$(uname -m)" = aarch64 ] || { echo "ci/build.sh builds natively on arm64 (this is $(uname -m))"; exit 1; }

say "tools"
SUDO=; [ "$(id -u)" = 0 ] || SUDO=sudo
$SUDO apt-get update -q
$SUDO apt-get install -y -q --no-install-recommends clang lld llvm cmake ninja-build pkg-config patch patchelf ccache squashfs-tools zstd git curl unzip ca-certificates openjdk-21-jdk-headless \
  gcc g++ python3 python3-fonttools \
  libx11-dev libxext-dev libxrandr-dev libxcursor-dev libxi-dev libxfixes-dev libxss-dev libxtst-dev libxkbcommon-dev \
  libwayland-dev wayland-protocols libegl-dev libgles-dev libgl-dev libpipewire-0.3-dev libpulse-dev libasound2-dev libudev-dev \
  libdbus-1-dev libdrm-dev libgbm-dev libvulkan-dev zlib1g-dev
export CC=clang CXX=clang++
CLANG_TC=$HERE/ci/native-clang.cmake

say "Peanuts Native (upstream)"
rm -rf "$W/pn"
git clone -q --filter=blob:none https://github.com/igawa6/peanuts-native.git "$W/pn"
( cd "$W/pn" && git checkout -q "${UPSTREAM_REF:-$(grep -v '^#' "$HERE/ci/upstream.txt" | head -1)}" )
UP=$(cd "$W/pn" && git rev-parse HEAD); UP_DATE=$(cd "$W/pn" && git log -1 --format=%cs); PNV=$(cat "$W/pn/peanuts/VERSION")
echo "Peanuts Native $PNV, $UP ($UP_DATE)"
# The frame generator of Peanuts Native 0.2.3 (ZeroFG 1.3.0, Apache-2.0), at the places of the tree the port is made from (ci/upstream.txt)
UP23=4d7476d6c11520dec4135185641bf3e88343b894
( cd "$W/pn" && rm -rf .zfg && mkdir .zfg && git archive "$UP23" third_party/zerofg engine/gfx/vk_android/zerofg | tar x -C .zfg \
  && rm -rf dm/third_party/zerofg dm/gfx/vk_android/zerofg && mv .zfg/third_party/zerofg dm/third_party/zerofg && mv .zfg/engine/gfx/vk_android/zerofg dm/gfx/vk_android/zerofg && rm -rf .zfg )
# The games only the build kits have (github.com/igawa6/peanuts-kits, GPL-3.0; KIT_GAMES in scripts/patch_upstream.py): their folders of it, at a fixed commit
KITS_REF=cd9db3bf8eb098494fcc5cbb4a8a79078fb29c79; rm -rf "$W/kits"
git clone -q --filter=blob:none --no-checkout https://github.com/igawa6/peanuts-kits.git "$W/kits"
( cd "$W/kits" && git checkout -q "$KITS_REF" -- $(python3 -c 'import sys; sys.path.insert(0, sys.argv[1]); import patch_upstream as p; print(*("kits/" + t for t in p.KIT_GAMES))' "$HERE/scripts") )
# and the version of every kit at that commit: what the profiles in the AppImage are as new as (Settings > Build kits, launcher/src/kits.cpp)
( cd "$W/kits" && git checkout -q "$KITS_REF" -- 'kits/*/kit.toml' && python3 -c '
import glob, tomllib
for f in sorted(glob.glob("kits/*/kit.toml")): k = tomllib.load(open(f, "rb")); print(k["title_id"].upper(), k["version"], sep="\t")' > "$W/kit-versions.tsv" ); echo "build kits: $(wc -l < "$W/kit-versions.tsv") versions known"
# what every DLC is called (the launcher's DLC pages): titledb's US list, or the other copy of it
for w in blawar borntohonk; do
  curl -sSfL --retry 4 --retry-all-errors --max-time 600 -o "$W/titles.json" "https://raw.githubusercontent.com/$w/titledb/master/US.en.json" && python3 "$HERE/scripts/dlc_names.py" "$W/titles.json" "$W/dlc-names.tsv" && break
done; rm -f "$W/titles.json"; [ -s "$W/dlc-names.tsv" ] || { echo "no DLC names"; exit 1; }
PNL_KITS="$W/kits/kits" python3 "$HERE/scripts/patch_upstream.py" "$W/pn"

say "the shader translator again, from the port's edits of its source (scripts/patch_upstream.py ryu_fmz)"
# The translator's dlls in dm/gfx/tools/dmsh_xlate_bin are built from the vendored Ryujinx source, which the port edits (Maxwell .FMZ): built here with the .NET 10 SDK,
# the dlls put in place, their fingerprints written into dmsh_chain.lock, and the chain headers made again, so the host and the shader libraries name the new chain
# (a game's shader library is made again at its next Prepare; the old one plays meanwhile, same ABI)
if ! grep -q "PNL: Maxwell .FMZ" "$W/pn/dm/third_party/ryujinx/src/Ryujinx.Graphics.Shader/Instructions/InstEmitFloatArithmetic.cs"; then echo "the translator edit is not in the tree"; exit 1; fi
fetch https://dot.net/v1/dotnet-install.sh dotnet-install.sh
rm -rf "$W/dotnet-sdk"; bash "$DL/dotnet-install.sh" --channel 10.0 --install-dir "$W/dotnet-sdk" --no-path >/dev/null
export DOTNET_CLI_TELEMETRY_OPTOUT=1 DOTNET_NOLOGO=1 DOTNET_SKIP_FIRST_TIME_EXPERIENCE=1
XB=$W/pn/dm/gfx/tools/dmsh_xlate_bin
rm -rf "$W/xlate_out"
"$W/dotnet-sdk/dotnet" build "$W/pn/dm/gfx/tools/dmsh_xlate/dmsh_xlate.csproj" -c Release -nologo -v quiet -o "$W/xlate_out"
for f in "$W/xlate_out"/*.dll "$W/xlate_out"/dmsh_xlate.deps.json "$W/xlate_out"/dmsh_xlate.runtimeconfig.json; do cp -f "$f" "$XB/"; done
python3 - "$W/pn/dm/gfx/tools" <<'PY'
import sys, os, hashlib
t = sys.argv[1]; lock = os.path.join(t, 'dmsh_chain.lock'); xb = os.path.join(t, 'dmsh_xlate_bin')
sha = lambda p: hashlib.sha256(open(p, 'rb').read()).hexdigest()[:16]
out = []
for l in open(lock):
    k = l.split('\t', 1)[0]
    if k in ('dmsh_xlate.dll', 'Ryujinx.Graphics.Shader.dll', 'Ryujinx.Common.dll'): l = f'{k}\t{sha(os.path.join(xb, k))}\n'
    out.append(l)
open(lock, 'w').writelines(out); print(''.join(out))
PY
"$W/dotnet-sdk/dotnet" "$XB/dmsh_xlate.dll" --source-sha
( cd "$W/pn/dm/gfx/tools" && python3 dmsh_chain.py --header && python3 vk_android_build.py --header )
cat "$W/pn/dm/gfx/nvn/dmsh_chain.h" "$W/pn/dm/gfx/nvn/dmsh_chain_vk.h" | grep define

say "SDL 3.2.26"
fetch https://github.com/libsdl-org/SDL/releases/download/release-3.2.26/SDL3-3.2.26.tar.gz SDL3-3.2.26.tar.gz
rm -rf "$W/sdl" && mkdir -p "$W/sdl" && tar xzf "$DL/SDL3-3.2.26.tar.gz" -C "$W/sdl" --strip-components=1
cmake -S "$W/sdl" -B "$W/sdl/b" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX="$PFX" -DSDL_TESTS=OFF -DSDL_EXAMPLES=OFF -DSDL_STATIC=OFF \
  -DSDL_INSTALL_DOCS=OFF -DSDL_CAMERA=OFF -DSDL_JACK=OFF -DSDL_SNDIO=OFF -DSDL_IBUS=OFF -DSDL_KMSDRM=OFF -DSDL_WAYLAND_LIBDECOR=OFF >/dev/null
cmake --build "$W/sdl/b" -j"$J" >/dev/null && cmake --install "$W/sdl/b" >/dev/null

say "FFmpeg 7.1.2 (H.264 and AAC decoders, static)"
fetch https://ffmpeg.org/releases/ffmpeg-7.1.2.tar.xz ffmpeg-7.1.2.tar.xz
rm -rf "$W/ffmpeg" && mkdir -p "$W/ffmpeg" && tar xJf "$DL/ffmpeg-7.1.2.tar.xz" -C "$W/ffmpeg" --strip-components=1
( cd "$W/ffmpeg" && ./configure --prefix="$PFX" --cc=clang --enable-pic --disable-everything --disable-programs --disable-doc --disable-network --disable-autodetect \
    --disable-avdevice --disable-avformat --disable-avfilter --disable-swscale --disable-swresample --disable-postproc --enable-static --disable-shared \
    --enable-decoder='h264,aac,aac_latm' --enable-parser='h264,aac' --enable-bsf=h264_mp4toannexb >/dev/null && make -j"$J" >/dev/null && make install >/dev/null )
cp /usr/lib/aarch64-linux-gnu/libz.a "$PFX/lib/"

say "the game player (peanuts-run, peanuts-bottom)"
cmake -S "$HERE/runtime" -B "$W/rt" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$CLANG_TC" -DCMAKE_BUILD_TYPE=RelWithDebInfo -DPN_SRC="$W/pn" -DPNL_PREFIX="$PFX" >/dev/null
cmake --build "$W/rt" -j"$J"

say "the launcher (peanuts-native)"
[ -d "$W/imgui" ] || git clone -q --depth 1 --branch v1.92.5 https://github.com/ocornut/imgui.git "$W/imgui"
[ -d "$W/stb" ] || git clone -q --depth 1 https://github.com/nothings/stb.git "$W/stb"
cmake -S "$HERE/launcher" -B "$W/la" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$CLANG_TC" -DCMAKE_BUILD_TYPE=Release -DIMGUI_DIR="$W/imgui" -DSTB_DIR="$W/stb" -DSDL_PREFIX="$PFX" -DPNL_UPDATE_REPO="${GITHUB_REPOSITORY:-}" >/dev/null
cmake --build "$W/la" -j"$J"

say "the importer (nximport_cli)"
cmake -S "$W/pn/dm/peanuts/import" -B "$W/imp" -G Ninja -DCMAKE_TOOLCHAIN_FILE="$CLANG_TC" -DCMAKE_BUILD_TYPE=Release >/dev/null
cmake --build "$W/imp" -j"$J" --target nximport_cli nximport

say "Python 3.14 with the packer's packages"
fetch https://github.com/astral-sh/python-build-standalone/releases/download/20261123/cpython-3.14.10+20261123-aarch64-unknown-linux-gnu-install_only_stripped.tar.gz py.tar.gz
rm -rf "$W/py" && mkdir -p "$W/py" && tar xzf "$DL/py.tar.gz" -C "$W/py"
PY=$W/py/python
"$PY/bin/python3" -m pip install -q --disable-pip-version-check --no-warn-script-location capstone==5.0.7 lz4==4.4.5 zbic==1.0.1.post1 pyyaml==6.0.3

say "the Oodle worker and the packer's C modules"
rm -rf "$W/pn/peanuts/.build"
CC=gcc CXX=g++ "$PY/bin/python3" - "$W/pn" <<'EOF'
import sys
sys.path.insert(0, sys.argv[1] + '/peanuts/scripts')
import peanuts_build as b
for f in (b.build_unoodle, b.build_nxaes, b.build_nxyaz0):
    r, why = f()
    if not r: sys.exit(f'{f.__name__}: {why}')
    print(f.__name__, r)
EOF
"$PY/bin/python3" "$HERE/tests/split.py" "$W/pn" "$HERE/builder" | tail -1   # Try it anyway: one shader search a build, with the same result as two
"$PY/bin/python3" "$HERE/tests/unreal.py" "$W/pn" "$HERE/builder" > "$W/unreal.log" 2>&1 || { tail -40 "$W/unreal.log"; exit 1; }; tail -1 "$W/unreal.log"   # Unreal shader archives without a pc_build.tsv (a build kit's game)
mkdir -p "$W/prebuilt"
cp "$W/pn/peanuts/.build/ooz/unoodle" "$W/pn/peanuts/.build/pymod/"_nx*.so "$W/prebuilt/"

say ".NET 10 runtime and spirv-tools (conda-forge, linux-aarch64)"
conda_pkg() {   # <file> <sha256> -> $W/conda/<name>
	fetch "https://conda.anaconda.org/conda-forge/linux-aarch64/$1" "$1" "$2"
	local d=$W/conda/${1%.conda}; rm -rf "$d" "$d.x"; mkdir -p "$d" "$d.x"
	( cd "$d.x" && unzip -q "$DL/$1" && for t in pkg-*.tar.zst; do zstd -dcq "$t" | tar xf - -C "$d"; done ); rm -rf "$d.x"
}
conda_pkg dotnet-runtime-10.0.15-h4dd03ba_1.conda "$(sed -n 's/^dotnet-runtime \(.*\)$/\1/p' "$HERE/ci/pins.txt")"
conda_pkg spirv-tools-2026.4-hde6636f_2.conda "$(sed -n 's/^spirv-tools \(.*\)$/\1/p' "$HERE/ci/pins.txt")"

say "7-Zip (mods packed as .7z and .rar)"
fetch https://github.com/ip7z/7zip/releases/download/26.06/7z2606-linux-arm64.tar.xz 7z.tar.xz edcc408aacce77da5223728f2eceb5e9f6dc713b8a9df934ad21e2a7f7560627
rm -rf "$W/7z" && mkdir -p "$W/7z" && tar xJf "$DL/7z.tar.xz" -C "$W/7z"; "$W/7z/7zzs" | sed -n 2p

say "fonts and the AppImage runtime"
fetch https://github.com/rsms/inter/releases/download/v4.1/Inter-4.1.zip inter.zip
rm -rf "$W/inter" && mkdir -p "$W/inter" && unzip -q -j "$DL/inter.zip" extras/ttf/Inter-Regular.ttf extras/ttf/Inter-SemiBold.ttf extras/ttf/InterDisplay-Bold.ttf LICENSE.txt -d "$W/inter"
mkdir -p "$W/fonts"
cp "$W/pn/dm/third_party/fonts/NotoSans-Regular-subset.ttf" "$W/fonts/standard.ttf"
python3 "$W/pn/dm/tools/make_ext_font.py" "$W/fonts/nintendo_ext.ttf" "$W/pn/dm/third_party/fonts/NotoSans-Regular-subset.ttf"
fetch https://github.com/AppImage/type2-runtime/releases/download/continuous/runtime-aarch64 runtime-aarch64

say "the Eden Duo companions (reader modules for linux-aarch64)"
rm -rf "$W/edc" && git clone -q --filter=blob:none https://github.com/igawa6/eden-duo-companions.git "$W/edc"
( cd "$W/edc" && git checkout -q "${COMPANIONS_REF:-HEAD}" )
python3 "$HERE/ci/edc/patch_ffr_minimap.py" "$W/edc"   # FINAL FANTASY RESONANCE: minimap presses that do not take stop after two
python3 "$HERE/ci/edc/patch_kirby.py" "$W/edc"          # Kirby's Return to Dream Land Deluxe: the page's pictures drawn faster
python3 "$HERE/ci/edc/patch_echoes.py" "$W/edc"         # Echoes of Wisdom: the tabs work whenever they are shown
EDC=$(cd "$W/edc" && git rev-parse HEAD)
sed -i 's/;-Werror\b//g; s/-Werror;//g; s/ -Werror\b//g' "$W/edc/native/modules/CMakeLists.txt"   # another compiler's warnings are no reason to leave a companion out (FANTASY LIFE i)
[ -d "$W/eden" ] || git clone -q --depth 1 https://github.com/igawa6/eden-duo.git "$W/eden"
C=$W/eden/.cache/cpm; mkdir -p "$C/fmt" "$C/nlohmann_json" "$C/zstd" "$C/lz4"
[ -d "$C/fmt/12.1.0" ] || git clone -q --depth 1 --branch 12.1.0 https://github.com/fmtlib/fmt.git "$C/fmt/12.1.0"
[ -d "$C/nlohmann_json/v3.12.0" ] || git clone -q --depth 1 --branch v3.12.0 https://github.com/nlohmann/json.git "$C/nlohmann_json/v3.12.0"
[ -d "$C/zstd/latest" ] || git clone -q --depth 1 https://github.com/facebook/zstd.git "$C/zstd/latest"
[ -d "$C/lz4/v1.10.0" ] || git clone -q --depth 1 --branch v1.10.0 https://github.com/lz4/lz4.git "$C/lz4/v1.10.0"
# GCC: clang with libstdc++ refuses the modules' recursive std::pair<std::string, Value> (lp_unity.h)
CC=gcc CXX=g++ cmake -S "$W/edc/native/modules" -B "$W/dsm" -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=OFF -DEDEN_ACNH_BUILD_DIAGNOSTICS=OFF \
  -DEDEN_SOURCE_ROOT="$W/eden" -DCMAKE_C_FLAGS="-ffile-prefix-map=$W/=/src/" -DCMAKE_CXX_FLAGS="-ffile-prefix-map=$W/=/src/" >/dev/null
T=$(ninja -C "$W/dsm" -t targets all | grep -o "^dsmod-[a-z0-9-]*:" | sort -u | tr -d ':' | grep -v -- "-tool$\|-lib$" | tr '\n' ' ')
ninja -C "$W/dsm" -k 0 $T || echo "(some companion modules did not build; their packages are left out)"
bash "$HERE/ci/edc/build_extra.sh" "$W/edc" "$W/eden" "$W/dsm"   # the companions with build scripts of their own (FINAL FANTASY I to V, Sea of Stars, Star Ocean, Belmont's Curse)
# this port's own companion for DRAGON BALL XENOVERSE 2 (left alone if the companions repository gets one of its own)
if ! grep -rlqi '"title_id": *"\(0x\)\?010078D000F88000"' "$W/edc/packages" --include=manifest.json; then
  mkdir -p "$W/edc/packages/Xenoverse2"; cp -r "$HERE/companions/Xenoverse2/dualscreen" "$W/edc/packages/Xenoverse2/"; mkdir -p "$W/edc/packages/Xenoverse2/dualscreen/fonts"; cp "$HERE"/assets/starfox-fonts/* "$W/edc/packages/Xenoverse2/dualscreen/fonts/"
fi
rm -rf "$W/companions"
USER=x LOGNAME=x STRIP=strip python3 -I "$HERE/scripts/build_companions.py" "$W/edc" "$W/dsm" "$W/companions" | tee "$W/companions.txt"

say "Turnip drivers to bundle (Mesa: the newest release and main)"
rm -rf "$W/turnip"; bash "$HERE/ci/build_turnip.sh" "$W/tb" "$W/turnip" || true

say "Switch 2 engine (Cherry Native)"
bash "$HERE/ci/build_s2.sh" "$W" "$PFX" "$W/s2" || { echo "(the Switch 2 engine did not build: the AppImage goes without it)"; rm -rf "$W/s2"; }

say "the AppImage $VER"
B=$W RUNTIME=$DL/runtime-aarch64 SYSROOT=$PFX INTER=$W/inter STRIP=strip PYTHON_DIR=$PY \
  DOTNET_DIR=$W/conda/dotnet-runtime-10.0.15-h4dd03ba_1/lib/dotnet SPIRV_DIR=$W/conda/spirv-tools-2026.4-hde6636f_2 \
  UPSTREAM_COMMIT=$UP sh "$HERE/scripts/build_appimage.sh" "$VER" "$OUT/PeanutsNative-aarch64.AppImage"
# the bundle check: every program starts and the TLS slot is where the packs expect it
# (each prints its usage and exits non-zero: the output is kept and looked at, as pipefail would count the exit status)
o=$("$W/AppDir/usr/bin/peanuts-run" 2>&1 || true); grep -q "usage: peanuts-run" <<<"$o" && grep -q "takeovers: [1-9][0-9]*, ok" <<<"$o" || { echo "peanuts-run does not start:"; echo "$o"; exit 1; }
o=$("$W/AppDir/usr/bin/peanuts-bottom" 2>&1 || true); grep -q "usage:" <<<"$o" || { echo "peanuts-bottom does not start:"; echo "$o"; exit 1; }
# Asterwake's packer, as the launcher runs it (core.cpp cherry_ok / build_job): a writable copy, the translator wrapper beside its dlls, the bundled Python,
# .NET and spirv-val. The shader build with an empty package must get past its tool checks (chain version, spirv-val, the translator's lock) to the package
if [ -d "$W/AppDir/usr/share/peanuts-native/cherry-engine" ]; then
  T=$W/awtest; rm -rf "$T"; mkdir -p "$T/pkg" "$T/out"; cp -a "$W/AppDir/usr/share/peanuts-native/cherry-engine" "$T/eng"; chmod -R u+w "$T/eng"
  XB=$T/eng/dm/gfx/tools/dmsh_xlate_bin
  printf '#!/bin/sh\nexec "%s/usr/lib/dotnet/dotnet" "%s/dmsh_xlate.dll" "$@"\n' "$W/AppDir" "$XB" > "$XB/dmsh_xlate-linux"; chmod +x "$XB/dmsh_xlate-linux"
  o=$(cd "$T" && DM_GAME=0100D9F01D474000 XLATE="$XB/dmsh_xlate-linux" SPIRV_VAL="$W/AppDir/usr/bin/spirv-val" DOTNET_ROOT="$W/AppDir/usr/lib/dotnet" \
      timeout 900 "$W/AppDir/usr/python/bin/python3" "$T/eng/dm/gfx/tools/vk_android_build.py" --target vulkan "$T/pkg" "$T/out" 2>&1 || true)
  echo "Asterwake shader build check:"; echo "$o" | tail -5
  if grep -qE "Traceback|No such file|does not match the lock|does not hold the current|no spirv-val|does not run" <<<"$o"; then echo "Asterwake's packer cannot build shaders from the AppImage's copy"; exit 1; fi
  rm -rf "$T"
fi
( cd "$OUT" && sha256sum PeanutsNative-aarch64.AppImage > PeanutsNative-aarch64.AppImage.sha256 )
printf 'peanuts-native\t%s\t%s\t%s\neden-duo-companions\t%s\nport\t%s\n' "$PNV" "$UP" "$UP_DATE" "$EDC" "$(cd "$HERE" && git rev-parse HEAD 2>/dev/null || echo unknown)" > "$OUT/upstream.txt"
{
  echo "Peanuts Native for Linux $VER (aarch64, for the AYN Thor on ArmadaOS)"
  echo
  echo "- Peanuts Native $PNV, upstream commit ${UP:0:12} ($UP_DATE)"
  echo "- Port $(cd "$HERE" && git rev-parse --short=12 HEAD 2>/dev/null || echo unknown)"
  echo "- Eden Duo companions ${EDC:0:12}: $(grep -c '^  [0-9A-F]\{16\}' "$W/companions.txt" || true) packages"
  echo "- Build identity $(cat "$W/AppDir/usr/share/peanuts-native/engine/PNL_ENGINE_VERSION"): games built with another one are offered a rebuild"
  echo
  echo "Update from inside the app (Settings → Updates), or download PeanutsNative-aarch64.AppImage below."
} > "$OUT/notes.md"
cat "$OUT/notes.md"
