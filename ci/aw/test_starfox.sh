#!/bin/sh
# Star Fox's companion page (pnl_starfox.c) on this machine: the pages as .ppm pictures and the checks, then random touches, side by side.   test_starfox.sh <empty folder>
set -e
H=$(cd "$(dirname "$0")" && pwd); mkdir -p "$1"; cd "$1"; cp "$H/../../runtime/third_party/stb_truetype.h" pnl_stb_truetype.h
export PNL_FONT_DIR="$H/../../assets/starfox-fonts"
gcc -std=gnu11 -O2 -g -fsanitize=address,undefined -fno-sanitize-recover=undefined -Wall -I. -I"$H" "$H/test_starfox.c" -o t -lm -lpthread & a=$!
gcc -std=gnu11 -O2 -Wall -I. -I"$H" "$H/test_starfox.c" -o tf -lm -lpthread & b=$!
wait $a; wait $b
rm -f run.txt fast.txt f?.txt
PNL_STARFOX_SAVE=$PWD/fast.txt ./tf
PNL_STARFOX_SAVE=$PWD/run.txt ./t & p0=$!
for i in 1 2 3; do PNL_STARFOX_SAVE=$PWD/f$i.txt ./t $i & eval p$i=$!; done
r=0; for p in $p0 $p1 $p2 $p3; do wait $p || r=1; done
exit $r
