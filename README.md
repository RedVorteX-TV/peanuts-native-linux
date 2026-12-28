# Peanuts Native for Linux (aarch64)

A Linux port of [Peanuts Native](https://github.com/igawa6/peanuts-native) for arm64 handhelds — made for the **AYN Thor on ArmadaOS** —
packaged as one AppImage. It turns Switch games you own into native apps: the game's ARM64 code runs directly on the CPU, its graphics are
replayed on Vulkan (Mesa Turnip), and its shaders are translated ahead of time. No emulator.

Bring your own `prod.keys`, firmware (optional) and game dumps. Nothing from Nintendo is included or downloaded.

## This fork

This is RedVorteX-TV's fork of [christianball123/peanuts-native-linux](https://github.com/christianball123/peanuts-native-linux), used on an **AYN Odin 3 with ArmadaOS**. It has
everything of the original port, merged in by itself every 6 hours, and adds (each is explained further down):

- *Delete the build* and *Delete the game files*, separately, in each game's settings
- *Frame rate cap* with the Android app's FPSLocker rows, kept from the in-game menu for the next start
- *Uncached GPU memory* as a switch per game, off by default except for two games
- Sound with 5 ms periods, and *Large audio chunks* for a game whose sound still breaks up
- Game language matched to the languages the game has (European Xenoblade Chronicles 3)
- DRAGON BALL: Sparking! ZERO can be built (its Oodle shaders)
- Build on a game's page adds to the build queue while another game builds; the queue goes on while you play; *Screen off* while building
- Built games stay in the library without their files; an old build can be added to Steam; an *Exit* button
- ArmadaOS's power profile is left as you set it

## Using it

1. Download `PeanutsNative-aarch64.AppImage` from this repository's [releases](https://github.com/RedVorteX-TV/peanuts-native-linux/releases) and copy it to the handheld (e.g. `/var/home/armada/AppImages/`), make it executable
   (`chmod +x`, or Properties → Permissions in Dolphin) and start it. To start it from Game Mode, add it to Steam as a non-Steam game
   (or add the games themselves: see *Steam shortcuts* below).
2. The first start copies the build tools into `~/.local/share/peanuts-native/engine` (once per release, about 650 MB).
3. Setup: pick your `prod.keys` (keys from Eden, Ryujinx, yuzu and EmuDeck folders are found automatically), optionally your firmware
   (folder or `.zip`, for the console's fonts and Miis), and the folder with your `.nsp` / `.xci` / `.nsz` / `.xcz` / `.nup` files.
4. Pick a game → **Build** (5–40 minutes on the Thor) → **Play**.
5. In a game: press **Select + Start** together for the in-game menu (Resume, Take a screenshot, Power, Cheats, Bottom screen shown / hidden, Frame rate cap, Smooth motion, Frame rate counter, Quit game, with the time, battery and temperature at the top; D-pad or left stick to move, A to choose, B to close; F1 on a keyboard). The game keeps running behind it and gets no button presses while it is open.
6. Hold **Select + Start** for 1.5 seconds to quit (Settings → *Quit a game* can make it L + R + Select + Start or L3 + R3; Shift+Esc on a keyboard). F11 toggles full screen.

**Direct loading** is optional. In Settings → Your files, enable **Load NSP / XCI directly** before building.
The game reads its data from the original files. Keep the base, update, DLC and keys in place, including for Steam launches.
Compressed inputs and embedded updates that differ from your selection use a full `.nup`. Changing this setting only
affects future builds. Rebuilding does not delete old `.nup` files. Mods that import assets from a `.nup` still need one.

**Max clocks:** Settings → *Set up max clocks* installs a tiny root helper once (`/etc/peanuts-native/pn-clocks` and a sudoers rule
for your user only), so every game runs with the CPU on the performance governor at its top frequency and the GPU at its top frequency,
and both go back to normal when the game ends. Settings → *Power* (and per game in Game settings, or in the in-game menu) chooses it: *Full power* is this, *Balanced* leaves the clocks to the
system, *Battery saver* does that and holds 30 fps in games whose frame rate can be capped. If no password prompt appears (Game Mode has none),
run `sudo sh ~/.local/share/peanuts-native/install-max-clocks.sh` once in Konsole in Desktop Mode.

**Bottom screen (Eden Duo companions):** games with an Eden Duo companion show it on the Thor's bottom screen, with touch, while the game
plays on the top screen — the same pages as Eden Duo. About 60 companions come with the AppImage, every one eden-duo-companions has that needs no pictures made from a dump (Breath of the Wild, Diablo III, Final Fantasy I to VI, Persona 5 Royal, Mario Odyssey, Mario Wonder,
Mario Kart 8 Deluxe, Metroid Dread, Pokémon Legends Z-A, Sword/Shield, Brilliant Diamond/Shining Pearl, Animal Crossing, Fire Emblem Three Houses,
Echoes of Wisdom, Persona 3 Portable, Link's Awakening, Cult of the Lamb and more); the game's page says when one is there. In Game Mode the window goes through ArmadaOS's
`armada-run-bottom` onto the bottom screen and claims it above ArmadaLive (as the Thor builds of Eden Duo do); in Desktop Mode it opens
full screen on the other monitor. Turn it off per game in Game settings, or import another `.dsmod.zip` there — or just put the
`.dsmod.zip` in your games folder (or updates folder) and it imports itself on the next scan. A companion whose reader module is built only
for Android (`android-arm64-v8a`) is converted on import: the module gets a `linux-aarch64` copy that runs on `libpnl_bionic.so`, a small
stand-in for Android's C library (`runtime/src/pnl_bionic.c`). Its log: `…/logs/<title ID>-bottom.log`.

**Steam shortcuts:** a built game's page has **Add to Steam**: Steam gets a shortcut that starts that game directly
(`PeanutsNative….AppImage --launch <title ID>`, with max clocks and the bottom screen), with library, wide and hero artwork made from the
game's icon. Settings → *Add all built games to Steam* does every built game at once. In Game Mode the running Steam adds the game itself
(nothing to close; the artwork shows after Steam's next restart). In Desktop Mode Steam must be closed (it rewrites its list when it exits):
Peanuts Native offers to close it for you. The games are under Library → Non-Steam. From a terminal: `PeanutsNative….AppImage --add-to-steam <title ID>`. If you move the AppImage, add the games again.

**60 fps patch:** Game settings → *60 fps patch* looks up your exact version of a game in FPSLocker's public collection
([FPSLocker-Warehouse](https://github.com/masagrator/FPSLocker-Warehouse)) and applies its patch at every start, with no new build of the game. Turn it off if something in the game goes wrong.

**Get mods:** a game's page → *Get mods* shows the mods for that game on [GameBanana](https://gamebanana.com), with pictures: by downloads, likes or date, or by name. Opening one looks
into its files first and says which fit your game, which change its code (then the game is built again), and which cannot work here (made for a computer, for BCML, or needing Skyline
plugins). *Install* downloads, checks and unpacks it; files that come without a folder are put where your game has them. Mods with adult content are left out. If the wrong game comes up, choose the right one with *On GameBanana*.
Only the game's name, what you search for and what you open is sent to the site. Mods are their authors' work; the author and license are kept beside each one.

**Mods:** Game settings → *Mods* → *Add a mod* takes a mod folder, `.zip`, `.7z` or `.rar` in the usual Atmosphère / Eden layout (`romfs`, `exefs`,
`exefs_patches`, also inside `atmosphere/contents/<title ID>/`). Game-file mods (`romfs`) are layered over the game at every start, first one
wins, each with its own on/off switch. Code mods (`exefs` `.ips` or `.pchtxt` patches, replaced modules, `exefs_patches`) are applied when the game is built,
so adding, removing or switching one asks for a build.

**Cheats:** a game's page → *Cheats* → *Get cheats* downloads those made for your exact version of the game from
[switch-cheats-db](https://github.com/HamletDuFromage/switch-cheats-db) (mirrored from GBAtemp and NX-60FPS-RES-GFX-Cheats; all credit to the authors) and lists them with a switch each.
When there are none for your version, it says which versions have some. *Add a mod or cheats* also takes Atmosphère cheat files: a mod's `cheats` folder, a `.zip` of them, or one `<build ID>.txt`. They are off until you
switch them on while playing (Start + Select → *Cheats*, or the bottom screen), and stay as you left them. A cheat file only works with the game version it was made for;
Game settings says when it is for another. Cheats are not used in a game while *Play online* is on.

**Games list:** L1 / R1 change the order (A to Z, recently played, most played, ready first), Select marks a favorite, which stays at the front. Time played is counted per game.
*Build several games* builds the ones you pick one after another and keeps the handheld awake meanwhile. *Storage* shows what each build takes and deletes
builds, old logs and debug captures; saves, settings, mods, screenshots and your own game files are never touched.

*View* (or Settings → *Look* → *Games list*) switches between the grid and *Big covers*, one large cover at a time: left and right, the wheel or a touch turn them.

**Best settings:** Game settings → *Best settings* shows what was tested for a game and what of yours differs; *Use these* sets it, *Put mine back* undoes that, and *Keep my settings*
remembers your own. Only what somebody played or measured is listed (`launcher/data/best.tsv`); every other game shows the standard settings. Where a game draws wrong without a
setting, it is right by itself. Buttons, language, picture style and power are never changed.

**Menu sounds:** Settings → *Look* → *Menu sounds*: Off, Soft (the default) or Louder. They stop while a game runs.

**Screenshots:** Start + Select → *Take a screenshot* saves the game's picture to `~/Pictures/Peanuts Native/<game>`; the game's page → *Screenshots* shows them.

**Where you left off:** a game's page → *Where you left off* shows your last picture, a note you write to yourself (it is also on the game's page), and how the last session ran: average and
lowest frame rate with a graph, temperature and battery used. Pictures and figures come from the Peanuts engine; with Asterwake you still get the note and the save copies.

**Save timeline:** on the same page. A copy of your save is kept each time the game saves (at most one in three minutes, and one when you quit), with a picture of that moment. The newest 10 stay,
and *Keep for good* holds on to one. Going back to one backs up the save you have now first. It copies the game's own saves, so you start from that save, not from the exact moment. Off per game there.

**Finding and sorting your games:** *Find* over the list searches by name with a keyboard made for the controller. *Show* picks what the list holds: ready to play, not built yet, favorites, a newer update out, new DLC, or one of your own shelves ("Playing now", "Finished", or any name you give). A game's page has *Shelves*, which also hides a game from the list.

**DLC:** a game's page lists every DLC by its name and says whether it is in your build, not built yet, or damaged. When you add DLC to a game that is built already, its card says so ("3 new DLC, build again"). The names come from titledb's list, inside the AppImage.

**Before a build** a page shows the room it needs and what is free, looks over your files for cut-off or missing ones, and lists the DLC that goes in. You can start the build without waiting for it.

**Moving a build:** *Storage*, or *Move or delete the build* on a game's page, moves it between the handheld and an SD card. The copy is read back and compared before the old one is deleted; saves, settings and mods are not touched.

**Looks:** the sky takes on the colors of the game you are on, a launch screen with the game's cover stands in for the black screen while a game starts, and on ArmadaOS the bottom screen shows the game you are looking at with its time played, last picture and your note. Each has its switch in Settings → Look.

**Old game files go by themselves:** once a new build is ready, the .nup files older builds of that game left are deleted (Settings → *Delete old game files after a build* turns it off). Your own dumps and saves are never touched.

**Build kits:** Settings → *Build kits* shows newer setups for your games, and games this version does not have yet, from the [peanuts-kits](https://github.com/davdxpx/peanuts-kits) project's signed list, and gets them without a new AppImage. A kit is used from the game's next build; *Use the built-in one* goes back. Kits that need a newer engine are marked.

**Make a kit to share:** on the page of a game built with *Try it anyway*: its settings and shader list as one small file in Downloads, for a friend who has the same game on Peanuts Native for Android (0.2.3 or newer). No part of the game is in it. The Android app asks before it uses a kit that is not signed, and fixes this port makes while a game runs are not part of it. When some of the game's shaders are in none of its files, a `.txt` beside the kit has the steps that let your friend's own app save them while they play; send both.

**DRAGON BALL XENOVERSE 2** has a companion of this port's own (`companions/Xenoverse2`): your fighters with their skill sets, live health, ki and stamina in a
fight, every Parallel Quest with its opponents, rewards and your rank, the roster, your masters and your items. Names and portraits are read from your own game files and the
rest from your save, so nothing of the game comes with it and it does not depend on the game's version.

**Companion updates:** Settings → *Companions* shows newer Eden Duo companions for your games and gets them, without a new AppImage. Game settings → *Companion versions* has older ones and what changed.

**Buttons:** Game settings → *Change buttons* gives any button another job, for that game only. *Press by itself* there makes a button turbo (again and again while held) or keeps it pressed until
the next press (Peanuts engine).

**Splatoon Raiders** has its own page there: where to go next, who waits in each raid and how to beat them, what to save up for, where each material drops and where relics, scrolls and
compasses hide. Your progress and what you carry come from the running game, names and pictures from your own copy, and later islands stay hidden until you get there (choose how much it helps under the screw).

**Without a companion** the bottom screen shows the stats page, with touch buttons for a screenshot, power, the frame rate cap and cheats.

**Report a problem** on a game's page packs its newest game, bottom screen and build logs and its settings into one small `.zip` in Downloads, with account names, online codes and
sign-ins taken out. Nothing is sent anywhere by itself.

**Newer game updates:** the games list marks each Switch 1 game that has a newer update than yours, and the game's page says which one and whether Peanuts
Native supports it. The versions are titledb's public list, read whole twice a day (Settings → *Updates*); your games are not sent anywhere.

**Updates & DLC folder:** Settings → *Updates & DLC folder* points at a separate folder of updates and DLC (any depth); they are matched to the
games in your games folder by title ID, and games found only there are not listed.

**Game version:** with more than one update of a game, Game settings → *Update to build with* picks the one the next
build uses (Automatic: the update the game was last built from, else the newest one Peanuts Native's profile supports). An untested update may not start.

**Graphics:** games start with `DM_VK_GPL=0` (whole pipelines instead of linked pipeline libraries): with Mesa 26.3's Turnip, linked pipelines drew
some games' scenery wrong. `DM_VK_GPL=1` in a game's extra environment turns them back on. Mystery Dungeon DX also starts with `DM_VK_POOL_FB=0` (its menu art and effects were scrambled
with the texture pool reads on), `DM_VK_CS_ASYNC=0` and `DM_VK_GUEST_UNCACHED=1` (its models burst into spikes and its labels garbled now and then: the GPU read the game's memory through the CPU cache), and Kirby's Return to Dream Land Deluxe starts with `DM_VK_GUEST_UNCACHED=1` too (its shader programs read as garbage, then a crash). Every other game keeps its GPU pools in CPU-cached memory, as on Android: uncached memory makes the game's own reads of those pools slow, and on an Odin 3 it held Kirby and the Forgotten Land at 26 fps and ASTRAL CHAIN at 38 where they run at 60. Game settings › **Uncached GPU memory** turns it on or off for each game (on by default only for those two); turn it on if a game shows torn models, garbled text or crashes. If another game shows scrambled menus or effects, also try the other lines in its extra environment.

**FINAL FANTASY RESONANCE:** built with Unreal's own memory allocator (FMallocBinned3), as on the Switch, instead of the host heap upstream uses
(an iPhone has no room for the 38 GB of address space it reserves; Linux does). The game runs in a Switch-sized address space (`DM_ALIAS_SIZE`, address space only, no
extra RAM). A game built before asks for **Build again**. It also starts with `DM_VK_SB_GW=1` (models no longer burst into huge stretched shapes) and `DM_VK_OCCLUSION=0` (no HUD flicker).

**Pokémon Mystery Dungeon: Rescue Team DX:** starts with `DM_VK_SB_GW=1` (no exploding models) and `DM_VK_WORKER=0` (no static-box effects or replay crash).

**Miis:** Settings › Your Miis makes Miis (from a default or a random face, every part of the console's Mii editor as numbers, with a sketch of the
face). Games that ask for a Mii list them as the console's own (`DM_MII_DB`), as in the Android app.

**amiibo:** a game's settings › amiibo: on by default for a game AmiiboAPI lists. Add amiibo from the list of every amiibo, or import `.bin` dumps (only
the figure's ID and UID are read). While playing, Start + Select › amiibo puts one on Peanuts' stand; a note says when the game looks for one. The data a
game keeps on an amiibo stays with it, per game.

**Mod ports (CTGP Deluxe):** add the CTGP Deluxe download for Mario Kart 8 Deluxe 4.0.1 as it is (Add a mod): Peanuts Native's own port recipe
(`dm/games/<id>/mod_ports/`, its Java `ModPort`, run on a small bundled Java runtime) lays it out for this version with its 16 extra cups, without its
32-bit code. Build the game first, so the port can read the game's own text and pictures.

**Frame rate cap:** Game settings › *Frame rate cap* and the in-game menu (Start + Select), as in the Android app: the start passes the profile's
reviewed FPSLocker rows and the player's cap (`DM_FPSLOCKER`, `DM_FPS_TARGET`, `DM_FPS_LIMIT`: `pnl_tool.py launch`, GameActivity.settingsEnv), and a
frame-limit game's cap changes live through the host's frame limiter (`nxhost_fps_limit_set`); Game owned applies at the next start. A pick in the menu is
kept for the next start (`<data>/fps/<title id>`). Without the FPSLocker rows DRAGON BALL: Sparking! ZERO ran its 60 Hz fight steps at its engine's 30 fps:
slow motion and broken-up sound.

**Frame rate limit:** a second row, for games that are not on the host's frame limit list and for Switch 2 games: it holds any game at 30, 40, 45 or 60 with the host's own limiter. A game that
counts frames instead of time plays in slow motion with it: choose Auto again. In the in-game menu both are the one *Frame rate cap* line.

**Game language:** Game settings › *Game language* (the system's language by default, from `LANG`), as in the Android app: passed to the host as `DM_LANG`, and made a language the game's NACP has (a European Xenoblade Chronicles 3 has no American English
and crashed at boot when given the host's default, `en-US`). A `DM_LANG=` line in a game's extra environment still wins.

**Sound:** the audio device is asked for 5 ms periods, as Android's low-latency AAudio streams call back, and the period it really gets is reported as the stream's
burst (`runtime/src/pnl_aaudio.c`): SDL on PipeWire called back with 21 ms at a time, more than games that keep a few 5 ms blocks queued had ready, and the
gaps broke up the sound. A device that keeps a longer period turns on the host's own feeder ring. `PNL_AUDIO_FRAMES=<n>` (a game's extra environment) changes the period. Game settings › *Large audio chunks* (off by default) uses the original port's way for that game instead: 1024-frame chunks and the host's feeder ring.

**Build queue:** Build on another game while one builds adds it to the queue of *Build several games*; each starts when the one before it ends, also while you
play (a build stopped because a game needed the memory is made once the game has closed). A game still in line can be taken out on its page. *Screen off* on the
build page turns the screen black (off, on an OLED panel) while it builds; any button, key, click or touch wakes it.

**Built games without their files:** a build keeps its own copy of the game and its update, so removing the update (or every file) from your folders no
longer turns the game into "build again" or hides it: it stays ready and plays, and *Build again* waits until the files are back. Not for a build that plays straight from the files (*Load NSP / XCI directly*, Switch 2 games). A game that needs a
rebuild can still have its old build added to Steam (*Add the old build to Steam*). **Exit** (the library's top bar) closes the launcher.

**Deleting a game:** Game settings › *Delete* has two rows, each with its own question: *Delete the build* (what Peanuts Native made; your game files stay) and *Delete the
game files* (the .nsp / .xci / .nup with its updates and DLC, from the games folder and the updates & DLC folder; the build stays). The question lists the files, and says so
when the build plays straight from them (Load NSP / XCI directly, Switch 2 games). A file that holds another game too is never deleted. Saves always stay.

**Controller in the launcher:** every row, game card and file is reachable with the D-pad (ImGui 1.91+ leaves `InvisibleButton` out of controller
navigation unless it has `ImGuiButtonFlags_EnableNav`: only the plain buttons could be reached before, and the library's D-pad did nothing).

**32-bit games (experimental):** New Super Mario Bros. U Deluxe (update 1.0.2), Pikmin 3 Deluxe (update 1.2.0) and Luigi's Mansion 2 HD (1.0.0) can be built with
Try it anyway: their 32-bit code is translated to 64-bit once, while building, which takes several minutes more. Not yet tried on the AYN Thor with this port.

**Players:** Settings › Players: up to 8, each with a name, a colour and saves of their own in every game. With more than one, *Who's playing?* comes up before
a game starts, also from Steam (it can be turned off). To tie a Steam shortcut to one player, add `--profile <name>` to its launch options
(`--launch <title ID> --profile Anna`). The first player keeps the saves that were there; another's are in `…/profiles/<player>/saves/<title ID>`. A removed
player's saves are moved to `…/profiles/removed`, not deleted. A player's picture can be a photo (JPG, PNG, BMP or GIF),
one of the Switch's own profile pictures (read from the firmware added in Settings) or their initial; games that show the user's picture are given it.

**Smooth motion:** per game (and live in the in-game menu), ZeroFG makes 1, 2 or 3 frames between the game's own, so a 30 fps game moves like 60. It never goes past the
screen's refresh rate, needs a steady game and some GPU power to spare, and fast scenes can show small smears. The frame rate counter then shows both numbers.

**Upscaler:** per game, SGSR 1 (the default, as in the Android app), FSR 1 (with its sharpness), bilinear, nearest or the game's own.

**Updates:** GitHub Actions merges the original port into this fork every 6 hours (`.github/workflows/sync-upstream.yml`). When that, the fork or the Eden Duo companions
change, it builds a new AppImage on a native arm64 machine (`ci/build.sh`, `.github/workflows/release.yml`) and publishes it as a release. If the merge conflicts with the fork's own
changes, or the build fails, nothing is published and the last good release stays. The app checks for updates when it starts (Settings → *Updates*) and asks before it updates: it
downloads the new AppImage from this fork's releases, checks its SHA-256 and puts it in place of the running one (the previous one stays as `<name>.old`), so Steam shortcuts keep working.
From a terminal: `PeanutsNative….AppImage --check-update`.

**Peanuts Native's version:** the port is made from one fixed commit of igawa6/peanuts-native, 0.2.2.1, named in `ci/upstream.txt`. 0.2.3 moved every source file to a new folder, so the original
port takes its fixes and Smooth motion as patches (`patches/peanuts_dev_fixes.diff`, `patches/peanuts_023.diff`) until its edits have moved too. A new version there gives the build engine
a new identity, so games are offered **Build again** then; other updates keep them ready.

Where things are: builds `~/.local/share/peanuts-native/builds/<title ID>`, saves `…/saves/<title ID>`, logs `…/logs`,
settings `~/.config/peanuts-native/settings.ini`.

## What is in the AppImage

| | |
|---|---|
| `peanuts-native` | the launcher (SDL3 + Dear ImGui): setup, library, builds, game settings, controller-first |
| `peanuts-run` | the game player: Peanuts Native's host (the Android build's `libnxhost`, generic host) built for glibc, with an SDL3 front end |
| `nximport_cli` | Peanuts Native's importer (`.nsp/.xci/.nsz/.xcz` → `.nup`, icons, firmware fonts) |
| Python 3.14 + capstone, lz4, zbic | the packer (`peanuts/scripts/peanuts_build.py` → `scripts/pack_android.py`) |
| .NET 10 runtime | runs the repository's locked shader translator (`dm/gfx/tools/dmsh_xlate_bin`) |
| spirv-val | the shader build's validator |

Packs are made by upstream's own PC builder, unchanged, so a build here is the same pack the Android app makes.

## How the port works

* **Same packs as Android.** The packer rewrites game code to reach its per-thread slots through Bionic's `TLS_SLOT_APP`
  (`[tpidr_el0 + 0x10]`). On glibc arm64 that word is the first word of the main executable's static TLS block, so `peanuts-run`
  makes its first thread-local variable that word (`runtime/src/pnl_tls.c`, checked at link time by `runtime/check_tls.py` and at start
  by `pnl_tls_check`). Android packs then run unchanged.
* **Android NDK APIs on Linux** (`runtime/shim`): `ANativeWindow` → the SDL3 window (the Vulkan surface comes from SDL: Wayland or X11),
  AAudio → SDL3 audio, AMediaCodec (H.264, AAC) → FFmpeg's decoders, the Android log → stderr, system properties → device tree / DMI.
  The host compiles with `-D__ANDROID__` against these headers; four small upstream edits (`scripts/patch_upstream.py`, all behind `PEANUTS_LINUX`)
  make the replay take SDL's surface and the `libvulkan.so.1` loader.
* **Input**: SDL3 gamepads are fed to the host as Android key/axis events (`runtime/src/pnl_run.c`), gyro from the controller's sensors,
  touch from the window, rumble back to the pad.

* **Bottom screen**: the host renders the companion page (`nxhost_peanuts_frame`, as the Android app's second-display page polls it);
  `runtime/src/pnl_companion.c` copies each frame into a shared file and `peanuts-bottom` (`runtime/src/peanuts_bottom.c`) shows it on the
  bottom screen and writes touches back. It is a separate program because in Game Mode the bottom screen is its own Xwayland display.
  The companions' reader modules are the eden-duo-companions sources built for `linux-aarch64` (`scripts/build_companions.py`).

Oodle games the PC builder does not list (`scripts/patch_upstream.py` `PC_DECODE_EXTRA`, e.g. DRAGON BALL: Sparking! ZERO) are decoded by the bundled
ooz worker too; as for the others, the pack is made only when the split's shader keys are exactly the profile's.

Not in this version: dump *folders* in the library
(the builder takes them, the launcher lists only files).

Games that make some of their shaders while they run, with a compiler of their own (Crash Team Racing, Fire Emblem: Three Houses, Portal, The Binding of Isaac and others): Peanuts on
Android boots them during Build to save those; here *Make missing shaders while playing* (on by default) makes them in the first run, so the first screens can stay black for a moment.

## Building

On an x86-64 Ubuntu 24.04 machine with `clang lld gcc-aarch64-linux-gnu g++-aarch64-linux-gnu libc6-dev-arm64-cross cmake ninja-build squashfs-tools`:

1. SDL 3.2 for aarch64 (dynamic X11/Wayland/PipeWire/PulseAudio/ALSA), FFmpeg 7.1 (`--enable-decoder=h264,aac,aac_latm`, static) and zlib into one prefix.
2. `scripts/patch_upstream.py <peanuts-native tree>`, on the commit `ci/upstream.txt` names (`ci/build.sh` shows the ZeroFG sources and build kits it needs beside it).
3. `cmake -S runtime -B rt -DPN_SRC=<tree> -DPNL_PREFIX=<prefix> -DCMAKE_TOOLCHAIN_FILE=<aarch64 clang toolchain>` and build: `peanuts-run`.
4. `cmake -S launcher -B la -DIMGUI_DIR=… -DSTB_DIR=… -DSDL_PREFIX=<prefix>` (same toolchain): `peanuts-native`.
5. `dm/peanuts/import` for aarch64 (`nximport_cli`); `dm/third_party/ooz/build.sh` with the aarch64 compiler (`unoodle`);
   `_nxaes` / `_nxyaz0` against python-build-standalone 3.14 aarch64's headers.
6. python-build-standalone 3.14 aarch64 with the capstone, lz4 and zbic aarch64 wheels in site-packages; conda-forge linux-aarch64
   `dotnet-runtime` 10 and `spirv-tools`; AppImage `type2-runtime` for aarch64.
7. Companions: the eden-duo-companions `native/modules` built for aarch64 (GCC; `-DEDEN_SOURCE_ROOT=<eden-duo tree>`), then
   `scripts/build_companions.py <eden-duo-companions> <modules build dir> $B/companions`.
8. `scripts/build_appimage.sh <version> <out.AppImage>` (the build identity comes from `ci/engine-compat.tsv`, else the Peanuts Native version).

Or all of it at once, natively on an arm64 Ubuntu 24.04 machine: `ci/build.sh <version> <out folder>` (what the release workflow runs).

## License

GPL-3.0-or-later, as Peanuts Native. See `THIRD-PARTY.md` for the bundled parts and their licenses.
