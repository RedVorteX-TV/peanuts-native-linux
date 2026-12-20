#!/usr/bin/env python3
"""Asterwake's Linux hosts: H.264 movies and AAC sounds, decoded as Peanuts decodes them.

Asterwake's linux/shim/shim_media.c answers no decoder for every type ("H.264 and AAC movies and sounds stay off until this file decodes them"), so DRAGON BALL
XENOVERSE 2's videos had no pictures ("[RED] movie: the phone has no H.264 decoder"). This port's runtime/src/pnl_mediacodec.c is the same AMediaCodec / AMediaFormat
over FFmpeg's software decoders that peanuts-run links, for the same host files (dm/host/plat/movie_avc_android.c, dm/host/android/aac_android.c): it takes
shim_media.c's place, and the hosts link the FFmpeg ci/build.sh builds into the prefix (NX_SYSROOT). Any other type still answers NULL (AV1: dav1d, as before).
  patch_media.py <asterwake checkout> <peanuts-native-linux checkout>     Idempotent."""
import sys
from pathlib import Path

C, R = Path(sys.argv[1]), Path(sys.argv[2])
src = (R / 'runtime/src/pnl_mediacodec.c').read_text()
head = ('// Peanuts Native for Linux (ci/aw/patch_media.py): runtime/src/pnl_mediacodec.c in place of Asterwake\'s shim_media.c\n'
        '#ifndef AMEDIACODEC_CONFIGURE_FLAG_ENCODE\n#define AMEDIACODEC_CONFIGURE_FLAG_ENCODE 1   // (not in Asterwake\'s NdkMediaCodec.h)\n#endif\n')
(C / 'linux/shim/shim_media.c').write_text(head + src)
p = C / 'linux/host/CMakeLists.txt'; s = p.read_text()
if 'libavcodec.a' not in s:
    a = 'target_link_libraries(nxhost PRIVATE aw_companion nxarchive vpx dav1d zstddec '
    if s.count(a) != 1: sys.exit('patch_media: linux/host/CMakeLists.txt: the nxhost link line is not there once')
    s = s.replace(a, a + '${NX_SYSROOT}/lib/libavcodec.a ${NX_SYSROOT}/lib/libavutil.a ')
    p.write_text(s)
print('H.264 and AAC: runtime/src/pnl_mediacodec.c as linux/shim/shim_media.c, FFmpeg linked')
