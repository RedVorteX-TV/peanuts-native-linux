#!/bin/bash
# Turnip (Mesa's Vulkan driver for Adreno GPUs) built for Linux aarch64, bundled beside the system's so a game can run on another driver than ArmadaOS's
# (Settings › Graphics driver in the launcher; core.cpp sets VK_DRIVER_FILES to the bundled one's manifest).
#   ci/build_turnip.sh <work folder> <out folder>
# Writes <out>/<name>/libvulkan_freedreno.so, freedreno_icd.json (its library path relative to the manifest) and VERSION, for each of:
#   stable   the newest Mesa release (mesa-X.Y.Z tag)
#   newest   Mesa's main branch as it is now
#   alpine   Alpine's Turnip for the AYN Thor Max: the Mesa commit its patches are for, with them (ci/turnip-alpine)
# A driver that does not build is left out (the release goes on without it).
set -uo pipefail
W=${1:?work folder}; OUT=${2:?out folder}
mkdir -p "$W" "$OUT"
MESA=https://gitlab.freedesktop.org/mesa/mesa.git
J=$(nproc)
SUDO=; [ "$(id -u)" = 0 ] || SUDO=sudo
$SUDO apt-get install -y -q --no-install-recommends bison flex glslang-tools libwayland-bin pkg-config libdrm-dev python3-pip python3-venv libexpat1-dev libzstd-dev zlib1g-dev \
  libx11-xcb-dev libxcb-dri3-dev libxcb-present-dev libxcb-randr0-dev libxcb-shm0-dev libxcb-sync-dev libxcb-xfixes0-dev libxshmfence-dev libxrandr-dev \
  libwayland-dev wayland-protocols >/dev/null || exit 0
python3 -m venv "$W/mvenv" && "$W/mvenv/bin/pip" install -q meson mako pyyaml packaging ply || exit 0
export PATH="$W/mvenv/bin:$PATH" CC=gcc CXX=g++
DEPS=$W/mesa-deps; mkdir -p "$DEPS"
export PKG_CONFIG_PATH="$DEPS/lib/pkgconfig:$DEPS/lib/aarch64-linux-gnu/pkgconfig:$DEPS/share/pkgconfig:${PKG_CONFIG_PATH:-}"

# newer libdrm and wayland-protocols than Ubuntu 24.04's, which Mesa's main branch may ask for (headers and pkg-config only: the system's libdrm is used at run time)
if [ ! -f "$DEPS/.done" ]; then
  rm -rf "$W/libdrm" "$W/wlp"
  git clone -q --depth 1 https://gitlab.freedesktop.org/mesa/drm.git "$W/libdrm" &&
  meson setup "$W/libdrm/b" "$W/libdrm" --prefix="$DEPS" -Dbuildtype=release -Dintel=disabled -Dradeon=disabled -Damdgpu=disabled -Dnouveau=disabled \
    -Dvmwgfx=disabled -Dfreedreno=enabled -Dtests=false -Dman-pages=disabled -Dvalgrind=disabled -Dcairo-tests=disabled >"$W/libdrm.log" 2>&1 &&
  ninja -C "$W/libdrm/b" install >>"$W/libdrm.log" 2>&1 &&
  git clone -q --depth 1 https://gitlab.freedesktop.org/wayland/wayland-protocols.git "$W/wlp" &&
  meson setup "$W/wlp/b" "$W/wlp" --prefix="$DEPS" -Dtests=false >/dev/null && ninja -C "$W/wlp/b" install >/dev/null &&
  touch "$DEPS/.done" || { echo "(turnip: newer libdrm / wayland-protocols did not build: the system's are used)"; tail -15 "$W/libdrm.log" 2>/dev/null; }
fi

build() {   # <name> <git ref> [<Mesa commit> <folder of patches>: that commit, with those applied in name order]
  local name=$1 ref=$2 commit=${3:-} patches=${4:-} src=$W/mesa-$1
  echo "--- turnip $name ($ref)"
  if [ -n "$commit" ]; then
    rm -rf "$src" && git clone -q --filter=blob:none --no-checkout "$MESA" "$src" && git -C "$src" checkout -q --detach "$commit" || { echo "(turnip $name: Mesa $commit not fetched: left out)"; return 0; }
    local p; for p in "$patches"/*.patch; do git -C "$src" apply "$p" || { echo "(turnip $name: $(basename "$p") does not apply: left out)"; return 0; }; done
    echo "turnip $name: $(ls "$patches"/*.patch | wc -l) patches applied"
  else
    rm -rf "$src" && git clone -q --depth 1 --branch "$ref" "$MESA" "$src" || { echo "(turnip $name: clone failed)"; return 0; }
  fi
  local rev; rev=$(cd "$src" && git rev-parse --short=10 HEAD); local mv; mv=$(cat "$src/VERSION" 2>/dev/null)
  meson setup "$src/b" "$src" --prefix="$src/inst" -Dbuildtype=release -Db_ndebug=true \
    -Dvulkan-drivers=freedreno -Dfreedreno-kmds=msm -Dgallium-drivers= -Dplatforms=x11,wayland \
    -Dopengl=false -Dgles1=disabled -Dgles2=disabled -Dglx=disabled -Degl=disabled -Dgbm=disabled \
    -Dllvm=disabled -Dvalgrind=disabled -Dlibunwind=disabled -Dzstd=enabled >"$W/turnip-$name.log" 2>&1 &&
  ninja -C "$src/b" -j"$J" install >>"$W/turnip-$name.log" 2>&1 || { echo "(turnip $name did not build: left out)"; grep -E "ERROR|error:" "$W/turnip-$name.log" | grep -v mtls-dialect | head -20; tail -15 "$W/turnip-$name.log"; return 0; }
  local so; so=$(find "$src/inst" -name libvulkan_freedreno.so | head -1)
  [ -n "$so" ] || { echo "(turnip $name: no libvulkan_freedreno.so)"; return 0; }
  mkdir -p "$OUT/$name"
  cp "$so" "$OUT/$name/"; strip "$OUT/$name/libvulkan_freedreno.so"
  local api; api=$(sed -n 's/.*"api_version": *"\([^"]*\)".*/\1/p' "$(find "$src/inst" -name 'freedreno_icd*.json' | head -1)" 2>/dev/null); [ -n "$api" ] || api=1.4.0
  printf '{\n    "ICD": {\n        "api_version": "%s",\n        "library_path": "./libvulkan_freedreno.so"\n    },\n    "file_format_version": "1.0.1"\n}\n' "$api" > "$OUT/$name/freedreno_icd.json"
  echo "Mesa $mv ($rev)${commit:+, Alpine patches}" > "$OUT/$name/VERSION"
  echo "turnip $name: Mesa $mv ($rev), $(du -h "$OUT/$name/libvulkan_freedreno.so" | cut -f1)"
}
stable=$(git ls-remote --tags --refs "$MESA" 'mesa-*' | awk -F/ '{print $3}' | grep -E '^mesa-[0-9]+\.[0-9]+\.[0-9]+$' | sort -V | tail -1)
[ -n "$stable" ] && build stable "$stable"
build newest main
build alpine main 01638af585 "$(cd "$(dirname "$0")" && pwd)/turnip-alpine"
exit 0
