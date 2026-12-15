#!/bin/bash
# Switch 2 games: Cherry Native's engine (Banana Native's Switch 2 host, with its aarch64 Linux front end, linux/host) built natively here, one program per game
# (the game's profile is compiled in, as on Android and in Cherry's own Linux build), and the parts of its tree its packer needs (scripts/pack_android.py).
#
#   ci/build_s2.sh <work folder> <SDL3 prefix> <out folder>
#     env: CHERRY_REF  the skoghostz/cherry-native commit (default: ci/cherry.txt)
# Writes <out>/bin/nxhost_<title ID> for each game of ci/s2_games.txt that builds, <out>/engine (the packer's tree) and <out>/CHERRY_COMMIT.
# The programs are kept in <work folder>/s2cache/<commit>: a release whose Cherry commit did not change builds nothing again.
set -euo pipefail
W=${1:?work}; PFX=${2:?SDL3 prefix}; OUT=${3:?out}
HERE=$(cd "$(dirname "$0")/.." && pwd)
REF=${CHERRY_REF:-$(grep -v '^#' "$HERE/ci/cherry.txt" | head -1)}
J=$(nproc)
C=$W/cherry
if [ ! -d "$C/.git" ] || [ "$(git -C "$C" rev-parse HEAD 2>/dev/null)" != "$REF" ]; then
  rm -rf "$C"
  git clone -q --filter=blob:none --no-checkout https://github.com/skoghostz/cherry-native.git "$C"
  git -C "$C" sparse-checkout set --no-cone '/*' '!/s1/' '!/wiki/' '!/docs/' '!/android/app/' '!/dm/games/01*/' '!/dm/ios/' '!/dm/mac/'
  git -C "$C" checkout -q "$REF"
fi
SHA=$(git -C "$C" rev-parse HEAD)
echo "Cherry Native $SHA"
CACHE=$W/s2cache/$SHA; mkdir -p "$CACHE"
rm -rf "$OUT"; mkdir -p "$OUT/bin" "$W/s2b"
export CCACHE_DIR=$W/ccache CCACHE_MAXSIZE=3G
L=; command -v ccache >/dev/null && L=-DCMAKE_C_COMPILER_LAUNCHER=ccache
ok=0; bad=
for id in $(grep -o '^04[0-9A-Fa-f]\{14\}' "$HERE/ci/s2_games.txt"); do
  if [ ! -x "$CACHE/nxhost_$id" ]; then
    [ -f "$C/dm/games/$id/game.tsv" ] || { echo "$id: no profile in this Cherry commit"; bad="$bad $id"; continue; }
    B=$W/s2b/$id
    if CC=clang ASM=clang cmake -S "$C/linux/host" -B "$B" -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo -DGAME="$id" -DNX_SYSROOT="$PFX" $L >"$B.log" 2>&1 &&
       ninja -C "$B" -j"$J" >>"$B.log" 2>&1; then
      cp "$B/nxhost_$id" "$CACHE/nxhost_$id"; strip "$CACHE/nxhost_$id" || true
      rm -rf "$B"
    else
      echo "$id: did not build:"; tail -40 "$B.log" || true; bad="$bad $id"; rm -rf "$B"; continue
    fi
  fi
  cp "$CACHE/nxhost_$id" "$OUT/bin/"; ok=$((ok + 1))
done
echo "Switch 2 programs: $ok built${bad:+, not built:$bad}"
[ "$ok" -gt 0 ] || exit 1
# the packer's tree: what scripts/pack_android.py and the tools it runs read (dm/games for the Switch 2 profiles, dm/tools, dm/gfx/tools, scripts)
E=$OUT/engine; mkdir -p "$E/dm/gfx" "$E/dm/games"
( cd "$C" && tar cf - --exclude='*/__pycache__' scripts dm/tools dm/gfx/tools dm/gfx/nvn linux/tools ) | ( cd "$E" && tar xf - )
cp "$C"/dm/games/*.py "$E/dm/games/" 2>/dev/null || true
for f in "$C"/dm/games/*; do [ -f "$f" ] && cp "$f" "$E/dm/games/"; done
for id in $(cd "$OUT/bin" && ls | sed 's/^nxhost_//'); do cp -a "$C/dm/games/$id" "$E/dm/games/"; done
echo "$SHA" > "$OUT/CHERRY_COMMIT"
