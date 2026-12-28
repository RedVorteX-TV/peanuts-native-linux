# Peanuts Native for Linux — what is inside

Peanuts Native for Linux is licensed **GPL-3.0-or-later** (LICENSE), as Peanuts Native is. It bundles:

| Part | Where from | License |
|---|---|---|
| Peanuts Native (host, packer, game profiles, companion runtime) | github.com/igawa6/peanuts-native | GPL-3.0-or-later as a whole; parts MIT (nxnative by seedds, Banana Native by moceure) — see engine/LICENSE, engine/android/NOTICE.md, engine/dm/third_party/README.md |
| Switch 1 starting profiles for Try it anyway (engine/pnl-cherry-s1: ci/s1_cherry.txt), imported by Cherry Native from Banana Native | github.com/skoghostz/cherry-native | GPL-3.0 |
| Switch 1 starting profiles for Try it anyway (engine/pnl-3decker-s1: ci/s1_3decker.txt), each by the author its README.md names; shader finders, code rewriter and 3D view-format changes (patches/3decker_*.diff; parts by seedds/nxnative (MIT), hidayat077/Polar (GPL-3.0) and Wick3dPhant0m/Asterwake) | github.com/3decker/3decker-NX | GPL-3.0 |
| 32-bit games (patches/3decker_a32.diff: dm/tools/a32, the ARM32 to ARM64 translator, and dm/host/a32, its runtime), by Kyss007 (igawa6/peanuts-native pull request 3271), ported by 3decker-NX; instruction patterns from dynarmic (0BSD, dm/tools/a32/DYNARMIC-LICENSE.txt) | github.com/3decker/3decker-NX | GPL-3.0, 0BSD |
| Switch 2 game profiles (cherry-engine/dm/games: ci/s2_banana.txt) | git.eden-emu.dev/Wick3dPhant0m/BananaNative | MIT, Copyright (c) 2026 seedds |
| Engine fixes and speed-ups in both engines (ci/aw/patch_alpine.py, scripts/patch_upstream.py "From Alpine"), from Alpine 2.0.744 | github.com/AlpineBuilds/alpine-releases | MIT, Copyright (c) 2026 seedds, Swap2-Native contributors, EddizEge; parts GPL-3.0-or-later |
| Shader translator fixes and Diablo III's job ring barriers (patches/s2arm_shader_fixes.diff, ci/aw/s2arm_xlate.diff), changed for Peanuts Native and Asterwake, from S2Arm | github.com/jhaizhou-ops/S2Arm | translator parts MIT (Copyright (c) Ryujinx Team and Contributors) with S2Arm's changes, the rest Apache-2.0, Copyright 2026 S2Arm contributors |
| Eden Duo companion packages and their reader modules (usr/share/peanuts-native/companions) | github.com/igawa6/eden-duo-companions | GPL-3.0 |
| Online rooms' co-op module (runtime/online: peer connections, encryption, resume), by davdxpx, from the branch online/rooms-client (a230ee1f) | github.com/igawa6/peanuts-native | GPL-3.0-or-later; parts MIT (runtime/online/coop/LICENSE) |
| Build kits of five games (Moomin: Midsummer Madness, Dreadout, Woodo, Constance, The Rogue Prince of Persia) | github.com/igawa6/peanuts-kits | GPL-3.0 |
| The list of build kits and the kits themselves, downloaded when the player asks (Settings > Build kits); none of them is in the AppImage | github.com/davdxpx/peanuts-kits | GPL-3.0 |
| ZeroFG 1.3.0 (Smooth motion), unchanged, as Peanuts Native 0.2.3 vendors it (third_party/zerofg) | github.com/ZeroFGLabs/ZeroFG | Apache-2.0 (or GPL-2.0-or-later; used under Apache-2.0) |
| Mbed TLS (online play: dm/peanuts/third_party/mbedtls) | github.com/Mbed-TLS/mbedtls | Apache-2.0 or GPL-2.0-or-later |
| SDL 3 | libsdl.org | zlib |
| Dear ImGui | github.com/ocornut/imgui | MIT |
| stb_image, stb_image_write, stb_truetype | github.com/nothings/stb | public domain / MIT |
| simplewebp (launcher/third_party/simplewebp.h: the mod browser's pictures) | github.com/MikuAuahDark/simplewebp | BSD-3-Clause, from Google's libwebp; the text is at the end of the file |
| 7-Zip 26.06 (usr/bin/7zz, a program of its own: opens mods packed as .7z and .rar) | github.com/ip7z/7zip | LGPL-2.1-or-later, BSD-3-Clause and the unRAR license restriction (usr/share/doc/7zip/License.txt) |
| Mods and their lists and pictures (a game's page > Get mods), fetched from GameBanana when the player opens them; none is part of this repository or the AppImage | gamebanana.com | each author's own license, kept beside the mod (source.tsv) |
| LZ5 2.0 / Lizard decoder | github.com/inikep/lizard (`ci/lz5`) | BSD-2-Clause |
| FFmpeg (libavcodec, libavutil: H.264 and AAC decoders only) | ffmpeg.org | LGPL-2.1-or-later |
| zlib | zlib.net | zlib |
| Python 3.14 (python-build-standalone) | github.com/astral-sh/python-build-standalone | PSF and the licenses in usr/python |
| Capstone 5, python-lz4, zbic | PyPI | BSD-3-Clause, BSD-3-Clause, GPL-2.0 |
| .NET 10 runtime | conda-forge dotnet-runtime | MIT |
| SPIRV-Tools | conda-forge spirv-tools | Apache-2.0 |
| Star Fox's companion page (ci/aw/pnl_starfox.c, pnl_starfox_goals.h, game_area.h): rules, texts, layout and level log from Alpine 2.0.744 | github.com/AlpineBuilds/alpine-releases | MIT, Copyright (c) 2026 seedds, Swap2-Native contributors |
| Splatoon Raiders' companion page (ci/aw/pnl_raiders.cpp, pnl_raiders_data.hpp, spl_companion.c): rules, texts, look and the reader of the progress, and the rendering fixes of ci/aw/patch_raiders.py, pnl_dsplanes.h, from Alpine 2.0.875. Names, pictures and letters come from the player's own copy; none is part of this repository or the AppImage | github.com/AlpineBuilds/alpine-releases | GPL-3.0-or-later |
| DRAGON BALL XENOVERSE 2's companion (companions/Xenoverse2): the layouts of the game's files and save were learned from eternity_common, XV2-Tools and xv2savdec_switch (no code of theirs) | github.com/eterniti/eternity_common, github.com/LazyBone152/XV2-Tools, github.com/mineminemine/xv2savdec_switch | - |
| The versions of Switch games (versions.json), fetched by the launcher; none of it is part of this repository or the AppImage | github.com/borntohonk/titledb, else github.com/blawar/titledb | see those repositories |
| Cheats (a game's page), fetched from the collection when the player asks for them; none is part of this repository or the AppImage | github.com/HamletDuFromage/switch-cheats-db, from GBAtemp and NX-60FPS-RES-GFX-Cheats | no license named; their authors' |
| 60 fps patches (Game settings), fetched from the collection when the player turns one on; none is part of this repository or the AppImage | github.com/masagrator/FPSLocker-Warehouse | no license named; its authors' |
| Exo 2, Barlow Semi Condensed (Star Fox's, Splatoon Raiders' and Xenoverse 2's companion pages: assets/starfox-fonts) | github.com/googlefonts/Exo-2.0, github.com/jpt/barlow | SIL OFL 1.1 (assets/starfox-fonts/OFL.txt) |
| Inter (launcher font) | rsms.me/inter | SIL OFL 1.1 |
| Noto Sans subset (stand-in game font) | dm/third_party/fonts | SIL OFL 1.1 |

It contains no Nintendo code, keys or firmware, never downloads any, and plays only games you dumped from your own console.
