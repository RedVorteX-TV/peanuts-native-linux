#!/bin/bash
# Peanuts Native for Linux: the companions' reader modules that native/modules/CMakeLists.txt does not build (each has a script of its own, for Android), for
# linux-aarch64: FINAL FANTASY I to V, Sea of Stars, Star Ocean The Second Story R (one freestanding source each: no C library), Belmont's Curse (C++, lz4) and this port's own for DRAGON BALL XENOVERSE 2.
# Without them their packages were left out of the AppImage. The flags are those of tools/ffpr/build_all.py, tools/sea-of-stars/package.py, tools/so2r/build_module.sh
# and native/modules/belmont_build.sh, less -Werror and with Android's
# -fno-math-errno (sqrtf as an instruction: there is no C library to call). One that does not build is named and the others go on.
#   build_extra.sh <eden-duo-companions checkout> <eden-duo checkout> <out folder>
# TARGET=aarch64-linux-gnu cross-compiles the freestanding ones and leaves Belmont's out (for a check on another machine)
# SPDX-License-Identifier: GPL-3.0-or-later
set -u
R=$(cd "$1" && pwd); E=$(cd "$2" && pwd); mkdir -p "$3"; O=$(cd "$3" && pwd); M=$R/native/modules
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
X=${TARGET:+--target=$TARGET}; case "${TARGET:-$(uname -m)}" in aarch64*) X="$X -mno-outline-atomics";; esac
printf '{ global: eden_dsmod_get_*; local: *; };\n' > "$T/exports"
FREE="-O2 -fno-math-errno -fPIC -shared -nostdlib -ffreestanding -fno-builtin -fno-stack-protector -fvisibility=hidden -fuse-ld=lld -Wl,--no-undefined -Wl,--version-script=$T/exports -ffile-prefix-map=$R=. -ffile-prefix-map=$E=eden-duo -I$E/src"
done_() { if [ "$2" = 0 ]; then mv "$T/$1.so" "$O/$1.so" && echo "$1.so"; else echo "$1.so did not build:"; tail -15 "$T/$1.log"; fi; }
c() { local t=$1; shift; clang $X $FREE -Wl,-soname,$t.so "$@" -o "$T/$t.so" >"$T/$t.log" 2>&1; done_ $t $?; }
P=$M/ffpr
c 01000EA014150000 -I"$P" -I"$P/ff1" "$P/ffi_live.c"
c 01006B7014156000 -I"$P" -I"$P/ff2" "$P/live.c"
c 01002E2014158000 -I"$P" -I"$P/ff3" "$P/live.c"
c 01004B301415A000 -I"$P" -I"$P/ff4" "$P/live.c"
c 0100AA201415C000 -I"$P" -I"$P/ff5" "$P/live.c"
c 01008C0016544000 '-DCOMPANION_VERSION="1.0.0"' -I"$M/sea-of-stars" "$M/sea-of-stars/companion.c"
c 010065301A2E0000 -x c++ -std=c++17 -fno-exceptions -fno-rtti -fno-threadsafe-statics -DSO2R_DIAG=0 "$M/so2r/010065301A2E0000.cpp"
[ -n "${TARGET:-}" ] && exit 0
B=0100BA4026E94000; L=$E/.cache/cpm/lz4/v1.10.0/lib
( set -e; S=; for f in $B belmont_assets belmont_map_assets belmont_map_tiles belmont_map_fog belmont_map_render belmont_world_map belmont_map_labels belmont_map_landmarks \
    belmont_equipment_assets belmont_landmark_render belmont_objective_labels chained_echoes_unity; do S="$S $M/$f.cpp"; done
  F="-O2 -fPIC -fvisibility=hidden -ffile-prefix-map=$E=eden-duo -ffile-prefix-map=$R=."; ps=
  gcc $F -c "$L/lz4.c" -o "$T/lz4.o"
  for f in $S "$E/externals/bc_decoder/bc_decoder.cpp"; do g++ -std=c++20 $F -pthread -I"$E/src" -I"$E/externals/bc_decoder" -I"$L" -c "$f" -o "$T/$(basename "$f" .cpp).b.o" & ps="$ps $!"; done
  for p in $ps; do wait $p; done
  g++ -shared -pthread "$T"/*.b.o "$T/lz4.o" -Wl,--no-undefined -Wl,--version-script="$T/exports" -o "$T/$B.so" ) >"$T/$B.log" 2>&1; done_ $B $?
# DRAGON BALL XENOVERSE 2: this port's own companion (companions/Xenoverse2)
XV=$(cd "$(dirname "$0")/../.." && pwd); X2=010078D000F88000
( set -e; F="-std=c++20 -O2 -DNDEBUG -fPIC -fvisibility=hidden -pthread -ffile-prefix-map=$E=eden-duo -ffile-prefix-map=$XV=."
  g++ $F -I"$E/src" -I"$E/externals/bc_decoder" -I"$XV/runtime/third_party" -c "$XV/companions/Xenoverse2/module/$X2.cpp" -o "$T/xv2.x.o" & a=$!
  g++ $F -w -I"$E/externals/bc_decoder" -c "$E/externals/bc_decoder/bc_decoder.cpp" -o "$T/bcn.x.o"; wait $a
  g++ -shared -pthread "$T"/*.x.o -Wl,--no-undefined -Wl,--version-script="$T/exports" -o "$T/$X2.so" ) >"$T/$X2.log" 2>&1; done_ $X2 $?
