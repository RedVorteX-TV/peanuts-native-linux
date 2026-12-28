#!/bin/sh
# Splatoon Raiders' companion page (pnl_raiders.cpp) on this machine, on a made-up game: the pages as .ppm pictures and the checks, then random touches and broken files, side by side.
#   test_raiders.sh <empty folder> <Asterwake checkout>   (PYTHON: one with the zstandard module tests the packed files too)
set -e
H=$(cd "$(dirname "$0")" && pwd); C=$(cd "$2" && pwd); mkdir -p "$1/game"; cd "$1"; cp "$H/../../runtime/third_party/stb_truetype.h" pnl_stb_truetype.h
export PNL_FONT_DIR="$H/../../assets/starfox-fonts" DM_ROMFS=$PWD/game; T=$C/dm/third_party; "${PYTHON:-python3}" "$H/test_raiders.py" "$PWD/game" "$PNL_FONT_DIR"
cat > stub.c <<'E'
#include "companion_image.h"
companion_image *companion_image_open(const char *s) { (void)s; return 0; }
void companion_image_provider(companion_image *i, AwRtRomfs *o) { (void)i; (void)o; }
E
build() { out=$1; shift; d=$out.d; mkdir -p "$d"; gcc -O2 -g -w -DNDEBUG "$@" -c "$T/zstd/zstddeclib.c" -o "$d/z.o" & a=$!; g++ -std=c++20 -O2 -g -w -DNDEBUG "$@" -I"$T/astc" -I"$T/eden-duo-mods/shim" -c "$T/astc/video_core/textures/astc.cpp" -o "$d/a.o" & b=$!
  gcc -O2 -g -Wall "$@" -I"$C/dm/host" -I"$T/eden-duo-mods" -c "$H/pnl_raiders_rom.c" -o "$d/r.o" & c=$!; gcc -O2 -g -Wall "$@" -I"$C/dm/host" -I"$T/eden-duo-mods" -c stub.c -o "$d/s.o" & e=$!; g++ -std=c++20 -O1 -g -Wall -Wextra -Wno-misleading-indentation "$@" -I. -I"$H" -c "$H/test_raiders.cpp" -o "$d/t.o" & f=$!
  for p in $a $b $c $e $f; do wait $p; done; g++ "$@" "$d"/*.o -o "$out" -lpthread; }
build t -fsanitize=address,undefined -fno-sanitize-recover=undefined & a=$!; build tr -fsanitize=thread & b=$!; build tf & c=$!; wait $a; wait $b; wait $c
rm -f run*.txt; PNL_RAIDERS_SAVE=$PWD/run.txt ./tf >fast.log 2>&1 || { cat fast.log; exit 1; }; cat fast.log
export ASAN_OPTIONS=detect_leaks=0; i=0; ps=""; run() { i=$((i + 1)); PNL_RAIDERS_SAVE=$PWD/run$i.txt "$@" >"log$i" 2>&1 & ps="$ps $!:$i"; }
run ./tf old; for n in 1 2 3; do run ./t $n; done; run ./t broken 1; run ./t broken 2; TURNS=400; export TURNS; run ./tr 4; unset TURNS
r=0; for p in $ps; do wait "${p%%:*}" || { r=1; cat "log${p##*:}"; }; tail -n 1 "log${p##*:}"; done
exit $r
