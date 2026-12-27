// The real library scan over generated files: a finished build stays listed (and playable) when its original dump is gone.
// Configure launcher with -DPNL_TEST_LIBRARY=ON in a separate build directory, then run ctest.
#define main launcher_main
#include "../launcher/src/ui.cpp"
#undef main
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STB_IMAGE_WRITE_STATIC
#include "stb_image_write.h"
#include <cstdio>
#include <filesystem>
#include <stdexcept>
#include <sys/time.h>
#include <unistd.h>

namespace fs = std::filesystem;
static void check(bool ok, const char *reason) {
    if (!ok) throw std::runtime_error(reason);
}

static void test_installed(const std::string &base) {
    const std::string tid = "0100000000000001", builds = base + "/builds", title = builds + "/" + tid;
    C.kv["games_dir"] = base + "/empty";
    C.kv["builds_dir"] = builds;
    P.cache = base + "/cache";
    P.data = base + "/data";
    P.engine_version = "current";
    CAT.by_tid[tid] = {tid, "Test", {{"1.1", 65536}}, false};
    mkdirs(P.cache); mkdirs(P.data); mkdirs(C.get("games_dir"));
    const auto pack = title + "/" + tid + "-work/android-pack";
    mkdirs(pack);
    write_file(title + "/test.nup", "fixture");
    write_file(pack + "/pack.tsv", "title_id\t" + tid + "\nversion\t65536\nromfs\ttest.nup:base/romfs\n");
    auto scan = [] {
        LIB.rescan();
        for (int i = 0; i < 500 && LIB.scanning; ++i) usleep(10000);
        check(!LIB.scanning, "scan timed out");
        return LIB.snapshot();
    };
    check(scan().empty(), "unfinished package listed");
    write_file(title + "/.pnl-built", "previous 65536\n");
    auto games = scan();
    check(games.size() == 1 && games[0].is_nup && games[0].version == 65536 &&
          games[0].state == GameState::NeedsRebuild && games[0].base == title + "/test.nup",
          "older package missing from library");
    write_file(title + "/.pnl-built", "current 65536\n");
    check(scan().at(0).state == GameState::Ready, "current package not ready");
    fs::remove(title + "/test.nup");
    check(scan().empty(), "missing package listed");
}

// Players (issue #13): the list, whose folder saves go to, and what a game's process is given
static void test_players(const std::string &base) {
    P.data = base + "/pdata"; P.config = base + "/pconf"; P.logs = base + "/plogs"; P.bin = base + "/pbin"; P.engine = base + "/peng"; P.python = base + "/pbin/py"; P.share = base + "/pshare";
    for (auto &d : {P.data, P.config, P.logs, P.bin, P.engine, P.share, P.data + "/saves/01"}) mkdirs(d);
    write_file(P.data + "/saves/01/a", "first's");
    std::string why, kept, out = base + "/ran";
    check(players().size() == 1 && player_now().label() == "Player 1" && player_data() == P.data && !player_ask(), "one player: as before");
    check(!player_add("  ", why) && !player_add("player 1", why), "empty or taken name");
    check(player_add("Zo\u00eb & Co", why) && player_add("../../x", why) && player_add("zoe", why) && player_add("Zoe!", why), "add");
    auto v = players(); check(v.size() == 5 && v[1].colour == 1 && v[4].colour == 4 && v[1].id == "zo-co" && v[2].id == "x" && v[3].id == "zoe" && v[4].id == "zoe-2", "ids");
    check(player_ask() && player_now().id.empty(), "asks; the first until another is picked");
    check(player_clean(std::string(31, 'a') + "\u00eb") == std::string(31, 'a'), "cut between characters");
    check(!player_edit("x", "ZOE", 2, why) && player_edit("x", "Max", 5, why) && players()[2].colour == 5 && players()[2].name == "Max" && players()[2].id == "x", "rename keeps the folder");
    write_file(P.python, "#!/bin/sh\necho DM_ROMFS=x\n"); write_file(P.bin + "/peanuts-run", "#!/bin/sh\nenv | grep -E '^DM_(SAVE|USERS|USER|USER_IMAGES)=' | sort > " + out + ".t; mv " + out + ".t " + out + "\n");
    chmod(P.python.c_str(), 0755); chmod((P.bin + "/peanuts-run").c_str(), 0755);
    Game g; g.tid = "0100000000000009"; g.name = "T"; g.pack_dir = base; g.nup = base + "/t.nup"; write_file(g.nup, "x");
    auto ran = [&] {
        unlink(out.c_str()); std::string log, err; pid_t pid = play_start(g, log, err); check(pid > 0, err.c_str());
        int rc = 0; for (int i = 0; i < 100 && !play_poll(pid, rc); i++) usleep(50000);
        return read_file(out);
    };
    check(ran() == "DM_SAVE=" + P.data + "/saves/" + g.tid + "\n", "the first player, unnamed: exactly as before");
    check(player_pick("zo-co") && ran() == "DM_SAVE=" + P.data + "/profiles/zo-co/saves/" + g.tid + "\nDM_USERS=78626c000000000153574e4154495645:Zo%C3%AB%20%26%20Co\n", "another player's own folder and name");
    check(!save_exists("01") && player_pick("") && save_exists("01"), "Game settings shows the player's own save");
    check(!player_force("nobody") && player_force("MAX") && player_now().id == "x" && C.get("player") == "" && !player_ask(), "--profile: this run only, no question");
    check(player_force("Player 1") && player_now().id.empty(), "--profile: the first player");
    write_file(P.data + "/profiles/x/saves/01", "keep"); C.set("player", "x");
    check(player_remove("x", kept) && read_file(kept + "/saves/01") == "keep" && players().size() == 4 && C.get("player") == "" && !player_remove("", kept), "removed: saves kept");
    check(player_edit("", "Ann", 7, why) && players()[0].colour == 7 && players()[0].name == "Ann" && player_data() == P.data && read_file(P.data + "/saves/01/a") == "first's", "the first player renamed: same saves");
}

static void test_pictures(const std::string &base) {   // after test_players: the first player and three others
    std::string why; Picture a, b;
    check(avatar_names().empty(), "no firmware, no pictures");
    const std::string dir = P.data + "/firmware/avatar/chara"; mkdirs(dir);
    // 256 x 256 of one colour, half see-through: a literal pixel, then references 4 back
    std::string z("Yaz0\0\4\0\0\0\0\0\0\0\0\0\0", 16); size_t left = PICTURE_SIZE * PICTURE_SIZE * 4 - 4; z += (char)0xF0; z += "\x10\x20\x30\x80"; int bits = 4;
    while (left) { if (!bits) { z += '\0'; bits = 8; } size_t n = std::min<size_t>(left, 273); check(n >= 18, "fixture"); z += '\0'; z += '\3'; z += (char)(n - 18); left -= n; bits--; }
    write_file(dir + "/b.szs", z); write_file(dir + "/a.szs", z.substr(0, z.size() / 2)); write_file(dir + "/c.szs", std::string("Yaz0\0\4\0\0\0\0\0\0\0\0\0\0\0\x10\0\0", 20)); write_file(dir + "/readme", "x");
    check(avatar_names() == std::vector<std::string>({"a.szs", "b.szs", "c.szs"}), "the pictures' names");
    check(avatar_load("b.szs", a) && a.rgba[0] == 0x10 && a.rgba[4 * 65535 + 3] == 0x80, "a picture of the console's");
    check(!avatar_load("a.szs", b) && !avatar_load("c.szs", b) && !avatar_load("../chara/b.szs", b) && !avatar_load("none.szs", b), "a cut or wrong one is refused");
    std::string f = picture_keep(a); check(!f.empty() && player_picture("", f), "kept"); C.set("player", "");
    Player p = player_now(); check(p.picture == f && picture_read(player_picture_path(p), b) && b.rgba == a.rgba, "read back as it was");
    std::string d = player_image_dir(p, "u"), j = read_file(d + "/u.jpg"); int w, h, n; check(j.size() > 100 && j.size() <= 128 << 10 && stbi_info_from_memory((const uint8_t *)j.data(), (int)j.size(), &w, &h, &n) && w == 256 && h == 256 && n == 3, "a game's JPEG");
    std::string f2 = picture_keep(a); check(f2 != f && player_picture("", f2) && !is_file(P.data + "/profiles/pictures/" + f) && is_file(P.data + "/profiles/pictures/" + f2), "a new one replaces the old");
    check(player_edit("", players()[0].name.empty() ? "One" : players()[0].name, 3, why) && players()[0].picture == f2, "a rename keeps it");
    check(player_picture("", "") && players()[0].picture.empty() && !is_file(P.data + "/profiles/pictures/" + f2) && player_image_dir(player_now(), "u").empty(), "none again");
    // an alone, unnamed player with a picture
    const std::string was = read_file(P.data + "/profiles.tsv"); unlink((P.data + "/profiles.tsv").c_str());
    f = picture_keep(a); check(player_picture("", f) && players().size() == 1 && players()[0].picture == f && players()[0].name.empty(), "one player's picture");
    player_picture("", ""); write_file(P.data + "/profiles.tsv", was);
    // photos: a 40 x 20 one, red on its left half, turned each way a camera can write
    std::string ppm; { std::vector<uint8_t> px(40 * 20 * 3); for (int i = 0; i < 800; i++) { px[i * 3] = i % 40 < 20 ? 250 : 5; px[i * 3 + 2] = i % 40 < 20 ? 5 : 250; }
        stbi_write_jpg_to_func([](void *c, void *q, int k) { ((std::string *)c)->append((char *)q, k); }, &ppm, 40, 20, 3, px.data(), 95); }
    const char *red[] = {"", "left", "right", "right", "left", "top", "top", "bottom", "bottom"};
    for (int t = 1; t <= 8; t++) {
        std::string e("\xFF\xE1\0\x22" "Exif\0\0MM\0*\0\0\0\10\0\1\1\x12\0\3\0\0\0\1\0?\0\0\0\0\0\0", 36); e[29] = (char)t;
        write_file(base + "/t.jpg", ppm.substr(0, 2) + e + ppm.substr(2)); check(photo_load(base + "/t.jpg", b, why), why.c_str());
        check(t >= 5 ? b.w == 20 && b.h == 40 : b.w == 40 && b.h == 20, "a turned photo's shape");
        auto r = [&](int x, int y) { return b.rgba[(y * b.w + x) * 4] > 128; }; int m = b.w - 3, l = b.h - 3;
        std::string at = r(2, 2) ? (r(m, 2) ? "top" : "left") : (r(m, 2) ? "right" : "bottom"); check(at == red[t] && r(m, l) == (at == "right" || at == "bottom"), "a turned photo's side");
    }
    b = picture_cut(b, 0, 0, 20, PICTURE_SIZE); check(b.w == 256 && b.rgba.size() == 256 * 256 * 4 && b.rgba[3] == 255, "cut");
    write_file(base + "/bad.png", "not a picture"); check(!photo_load(base + "/bad.png", b, why) && !why.empty() && !photo_load(base + "/none.png", b, why), "a broken photo is refused");
}
static void test_game_updates(const std::string &base) {   // gameupd.cpp: what the list says of a game, by what the player has and what Peanuts supports
    std::map<std::string, std::pair<uint32_t, std::string>> m;
    check(versions_parse("{\n \"0100000000000002\": {\"65536\": \"2020-01-01\", \"262144\": \"2026-12-21\", \"131072\": \"2021-01-01\"}, \"01000000000000ab\": {}, \"0100000000000003\": {\"0\": \"2020-01-01\"}}", m), "list not read");
    check(m.size() == 2 && m["0100000000000002"].first == 262144 && m["0100000000000002"].second == "2026-12-21", "newest version of the list");
    for (const char *bad : {"", "404: Not Found", "{", "{}", "[1]", "{\"0100000000000002\": {\"65536\": \"2020-01-01\"}", "{\"0100000000000002\": {\"65536\": \"20", "{\"a\": {\"b\": {\"c\": \"d\"}}}"}) check(!versions_parse(bad, m), "a broken list was taken");
    P.cache = base + "/cache-upd"; mkdirs(P.cache);
    write_file(P.cache + "/game-versions.json", "{\"0100000000000002\": {\"65536\": \"2020-01-01\", \"262144\": \"2026-12-21\"}, \"0400000000000002\": {\"65536\": \"2026-01-01\"}}");
    CatalogEntry all{"0100000000000002", "T", {{"1.0", 0}, {"1.4", 262144}}}, some{"0100000000000002", "T", {{"1.0", 0}, {"1.2", 131072}}}, ahead{"0100000000000002", "T", {{"1.5", 327680}}}, own{"0100000000000002", "T", {{"v0", 0}}, false, true}, s2{"0400000000000002", "T", {{"1.1", 65536}}, false, false, true};
    auto at = [](uint32_t v, const CatalogEntry *c) { Game g; g.tid = c ? c->tid : "0100000000000002"; g.version = v; g.cat = c; return game_update(g); };
    auto u = at(65536, &all); check(u.any && u.fit == GameUpdate::Works && u.label() == "1.4" && u.date == "2026-12-21", "a supported update");
    u = at(65536, &some); check(u.any && u.fit == GameUpdate::OlderWorks && u.version == 262144 && u.works_name == "1.2", "a supported one before the newest");
    u = at(131072, &some); check(u.any && u.fit == GameUpdate::NotYet, "an update not supported yet");
    u = at(262144, &ahead); check(u.any && u.version == 327680 && u.fit == GameUpdate::Works && u.date.empty(), "the catalog knows a newer one");
    u = at(0, &own); check(u.any && u.fit == GameUpdate::Unknown && u.label() == "v262144", "an experimental profile");
    u = at(0, nullptr); check(u.any && u.fit == GameUpdate::Unknown, "a game without a profile");
    check(!at(262144, &all).any && !at(262144, nullptr).any && !at(0, &s2).any, "nothing newer");
    Game g; g.tid = "0100000000000002"; g.version = 0; g.cat = &all; GameFile f; f.version = 262144; g.updates.push_back(f); check(!game_update(g).any, "the update is among the files, the build uses another");
    g.updates.clear(); C.kv["game_updates"] = "0"; check(!game_update(g).any, "turned off"); C.kv.erase("game_updates"); check(game_update(g).any, "turned on again");
}

static Game shelf_game(const std::string &tid, const char *name, const CatalogEntry *cat, GameState st) { Game g; g.tid = tid; g.name = name; g.cat = cat; g.state = st; return g; }
static void test_shelf(const std::string &base) {   // shelf.cpp: play times, the order, power, buttons, cheats, screenshots, reports, storage
    P.data = base + "/data"; P.cache = base + "/cache"; P.logs = P.data + "/logs"; P.config = base + "/config"; mkdirs(P.logs); C.kv.clear(); CatalogEntry ce;
    const std::string a = "01000000000000A1", b = "01000000000000B2", c = "01000000000000C3";
    // play times and favorites
    check(play_record(a).starts == 0 && play_time_text(0) == "Not played yet" && play_time_text(12000) == "3 h 20 min" && play_time_text(3600) == "1 h" && play_last_text(time(nullptr)) == "today" && play_last_text(time(nullptr) - 86400) == "yesterday", "play texts");
    write_file(P.data + "/play.tsv", b + "\t7200\t1000\t4\t0\nbroken line\n"); shelf_play_begin(shelf_game(a, "Alpha", &ce, GameState::Ready)); shelf_play_end();
    check(play_record(a).starts == 1 && play_record(a).last > 1000 && play_record(b).seconds == 7200 && play_record(b).starts == 4, "play record");
    std::vector<Game> v = {shelf_game(c, "Unknown", nullptr, GameState::Unsupported), shelf_game(b, "beta", &ce, GameState::NeedsBuild), shelf_game(a, "Alpha", &ce, GameState::Ready)};
    auto order = [&](const char *how) { library_order(v, how); return v[0].tid.substr(14) + v[1].tid.substr(14) + v[2].tid.substr(14); };
    check(order("name") == "A1B2C3" && order("played") == "B2A1C3" && order("recent") == "A1B2C3" && order("ready") == "A1B2C3", "order");
    play_favorite(b, true); check(order("name") == "B2A1C3" && play_record(b).seconds == 7200, "favorite first"); play_favorite(b, false);
    // power: older settings mean what they meant, and a change made in the game is kept for that game alone
    check(power_of(a) == "full", "power default"); C.kv["max_clocks"] = "0"; check(power_of(a) == "balanced", "power from max clocks"); power_set(a + ".", "saver"); check(power_of(a) == "saver" && power_of(b) == "balanced", "power per game");
    std::vector<std::string> env; Game g = shelf_game(a, "Al/pha: Two", &ce, GameState::Ready); g.pack_dir = base + "/pack"; write_file(g.pack_dir + "/pack.tsv", "build\tmain=aabbccddeeff0011223344\n");
    shelf_play_begin(g); usleep(500000); write_file(P.cache + "/power-request", "balanced\n"); shelf_play_tick(); check(power_of(a) == "balanced" && !is_file(P.cache + "/power-request"), "power from the game"); shelf_play_end();
    // buttons
    pad_map_set(a, "BUTTON_A", "ZL"); pad_map_set(a, "BUTTON_L2", "B"); check(C.get(a + ".pad_map") == "BUTTON_A=ZL,BUTTON_L2=B", "button map"); pad_map_set(a, "BUTTON_L2", "");
    // cheats of the mods that are on, one file per build
    const std::string mods = P.data + "/mods/" + a; write_file(mods + "/One/cheats/AABBCCDDEEFF0011.txt", "[Coins]\n"); write_file(mods + "/Two/cheats/aabbccddeeff0011.txt", "[Lives]\n"); write_file(mods + "/Three/cheats/0000000000000001.txt", "[Other]\n"); write_file(mods + "/Three/cheats/readme.txt", "x");
    std::string dir = cheats_folder(g), t = read_file(dir + "/AABBCCDDEEFF0011.txt"); check(t.find("[Coins]") != std::string::npos && t.find("[Lives]") != std::string::npos && is_file(dir + "/0000000000000001.txt") && !is_file(dir + "/readme.txt"), "cheats together");
    for (auto &m : mods_of(a)) check((cheats_text(g, m).find("your version") != std::string::npos) == (m.name != "Three"), "cheats fit"); write_file(dir + "/AABBCCDDEEFF0011.enabled", "Coins"); mod_enable(a, "Three", false); mod_enable(a, "One", false);
    cheats_folder(g); check(!is_file(dir + "/0000000000000001.txt") && is_file(dir + "/AABBCCDDEEFF0011.enabled") && read_file(dir + "/AABBCCDDEEFF0011.txt").find("[Coins]") == std::string::npos, "cheats of mods that are off");
    shelf_play_env(g, env); std::string all; for (auto &e : env) all += e + "\n"; check(all.find("DM_CHEATS=" + dir) != std::string::npos && all.find("DM_PAD_MAP=BUTTON_A=ZL\n") != std::string::npos && all.find("PNL_POWER=balanced\n") != std::string::npos, "start lines");
    // screenshots: one folder per game, whatever the game is called later
    std::string sd = shots_dir(a, "Al/pha: Two"); check(sd == home() + "/Pictures/Peanuts Native/Al pha  Two [" + a + "]" && shots_dir(a, "Other") == sd, "screenshot folder");
    std::vector<uint8_t> px(1920 * 1080 * 3, 90); stbi_write_png((sd + "/2026-01-01_10-00-00.png").c_str(), 1920, 1080, 3, px.data(), 1920 * 3); Picture pic; check(shots_of(a).size() == 1 && shot_load(shots_of(a)[0], 640, pic) && pic.w == 640 && pic.h == 360 && pic.rgba[0] == 90, "screenshot read");
    // the report: nothing private, the end of a long log kept
    std::string sc = report_scrub("x PN_NEXTENDO_TOKEN=abc def\nDM_SAVE=/home/anna/x\nhi annaplays\n", "/home/anna", "annaplays"); check(sc == "x PN_NEXTENDO_TOKEN=(hidden)\nDM_SAVE=~/x\nhi (player)\n", "scrub");
    std::string why; P.python = "/usr/bin/python3"; check(report_make(b, "Beta", "", "", why).empty() && !why.empty(), "no logs, no report");
    std::string big = "START " + home() + "\n"; for (int i = 0; i < 700000; i++) big += "line line\n"; big += "THE END\n"; write_file(P.logs + "/" + a + "-20260101-100000.log", big); write_file(P.logs + "/" + a + "-bottom.log", "bottom"); write_file(P.logs + "/build-" + a + "-20260101-090000.log", "built");
    std::string zip = report_make(a, "Al/pha: Two", report_settings(a), "", why), out; check(is_file(zip) && fs::file_size(zip) < 400000, "report made");
    run_capture({"/usr/bin/python3", "-I", "-c", "import zipfile,sys\nz=zipfile.ZipFile(sys.argv[1]);print(sorted(z.namelist()));g=z.read('game.log').decode();print(g[:8],g[-8:],len(g)<7000000,'left out' in g);print(z.read('about.txt').decode())", zip}, {}, out);
    check(out.find("['about.txt', 'bottom-screen.log', 'build.log', 'game.log']") != std::string::npos && out.find("START ~") != std::string::npos && out.find("THE END") != std::string::npos && out.find("True True") != std::string::npos && out.find("pad_map=BUTTON_A=ZL") != std::string::npos && out.find(home()) == std::string::npos, out.c_str());
    // storage: a build goes, everything beside it stays; nothing that is not a build's folder can be named
    const std::string bd = base + "/b2"; write_file(bd + "/" + a + "/x.bin", std::string(1 << 20, 'x')); write_file(bd + "/" + b + "/y.bin", "y"); write_file(bd + "/notes/keep.txt", "k"); write_file(P.data + "/saves/" + a + "/s", "save"); fs::create_directory_symlink(bd + "/notes", bd + "/" + c);
    StorageInfo si = storage_read(bd); check(si.builds.size() == 2 && si.builds[0].first == a && si.builds[0].second >= (1 << 20) && si.free > 0, "storage read");
    check(!storage_drop_build(bd, "notes", why) && !storage_drop_build(bd, "../b2", why) && !storage_drop_build(bd, c, why) && storage_drop_build(bd, a, why) && !is_dir(bd + "/" + a) && is_file(bd + "/" + b + "/y.bin") && is_file(bd + "/notes/keep.txt") && is_file(P.data + "/saves/" + a + "/s"), "storage delete");
    {   // the .nup files older builds left
        std::string d = base + "/oldnup"; mkdirs(d); auto f = [&](const std::string &n) { write_file(d + "/" + n, n); return d + "/" + n; }; std::vector<std::string> gone; const std::string t = "[" + a + "]";
        std::string keep = f("G " + t + "[v3].nup"), o1 = f("G " + t + "[v2].nup"), o2 = f("G " + t + "[v3].nup.tmp"), aw = f("G " + t + "[v1].nup"), mine = f("G " + t + ".nup"), mine2 = f("My dump.nup"), other = f("X [" + b + "][v1].nup"), odd = f("G " + t + "[v2] copy.nup"), pic = f("G " + t + "[v3].png");
        f("G " + t + "[v2].png"); f("G " + t + "[v2].nup.dlc.tsv"); std::string note = f("G " + t + "[v3].nup.dlc.tsv");
        check(storage_drop_old_nups(d, a, d + "/none.nup", {}, gone) == 0 && gone.empty() && is_file(o1), "old nups: nothing without the new one");
        storage_drop_old_nups(d, a, keep, {aw, ""}, gone);
        check(gone.size() == 2 && !is_file(o1) && !is_file(o2) && !is_file(d + "/G " + t + "[v2].png") && !is_file(d + "/G " + t + "[v2].nup.dlc.tsv"), "old nups deleted");
        for (auto &p : {keep, aw, mine, mine2, other, odd, pic, note}) check(is_file(p), "old nups: kept");
    }
    struct timeval old[2] = {{1000, 0}, {1000, 0}}; utimes((P.logs + "/" + a + "-bottom.log").c_str(), old); check(storage_drop_logs() == 1 && log_newest(a) == P.logs + "/" + a + "-20260101-100000.log", "old logs");
    // the queue: one after another, a failure is skipped, and it ends
    g_queue_on = false; C.set("queue_awake", "0"); { std::lock_guard<std::mutex> l(LIB.mu); LIB.games = {shelf_game(a, "Alpha", &ce, GameState::Ready), shelf_game(b, "beta", &ce, GameState::NeedsBuild)}; }
    queue_start(LIB.snapshot()); g_job.reset(); g_message_open = false; queue_tick(); check(!g_queue_on && g_message_open && g_message.find("Ready to play:\nAlpha") != std::string::npos && g_message.find("Not built:\nbeta") != std::string::npos, "queue end"); g_message_open = false;
    queue_start(LIB.snapshot()); g_queue[0].st = 1; g_job = g_queue_job = std::make_shared<Job>(); g_job->running = true; queue_tick(); check(g_queue_on && g_queue[0].st == 1 && queue_left() == 2, "queue waits"); g_job->running = false; g_job->rc = 1; g_job->done = true; queue_tick(); check(!g_queue_on && g_message.find("Not built:\nAlpha\nbeta") != std::string::npos, "queue failure"); g_message_open = false; g_job.reset();
}
static void test_cheats(const std::string &base) {   // cheats_get (pnl_tool.py) from a collection on disk, cheat_list and cheat_set
    P.data = base + "/cd"; P.python = "/usr/bin/python3"; C.kv.clear(); std::string src = std::string(__FILE__); src = src.substr(0, src.rfind("/tests/")); const std::string tid = "01000000000000A1", db = base + "/db";
    write_file(db + "/cheats/" + tid + ".json", R"({"AABBCCDDEEFF0011":{"[Section]":"[Section]\n","[Coins]":"[Coins]\n04000000 00000001 00000002\nnot code; rm -rf\n","{Master}":"{Master}\n580F0000 0203AA80\n","[Lives]":"[Lives]\n04000000 1 2\n04000000 00000003\n"},"1111111111111111":{"[Old]":"[Old]\n04000000 00000001 00000002\n"},"2222222222222222":{"[Empty]":"[Empty]\n"},"attribution":{"a.txt":"thanks"}})");
    write_file(db + "/versions/" + tid + ".json", R"({"0":"1111111111111111","65536":"2222222222222222","131072":"AABBCCDDEEFF0011","latest":131072,"title":"T"})");
    auto get = [&](const std::string &t, const std::string &b) { std::string o; run_capture({"/usr/bin/python3", src + "/builder/pnl_tool.py", "cheats-get", t, b, P.data + "/mods", "file://" + db}, {}, o); return o; };
    std::string o = get(tid, "AABBCCDDEEFF00112233"); check(o.find("state=ok\ncount=3") != std::string::npos, o.c_str()); o = get(tid, "9999999999999999"); check(o.find("state=none\nbuilds=2\nothers=0,131072") != std::string::npos, o.c_str());
    o = get("01000000000000B2", "9999999999999999"); check(o.find("state=none\nbuilds=0\nothers=\n") != std::string::npos, o.c_str()); write_file(db + "/cheats/01000000000000C3.json", "<html>"); check(get("01000000000000C3", "9999999999999999").find("state=error") != std::string::npos, "broken answer"); check(get("../../../etc", "9999999999999999").find("state=error") != std::string::npos, "bad title");
    std::string t = read_file(P.data + "/mods/" + tid + "/Downloaded cheats/cheats/AABBCCDDEEFF0011.txt"); check(t == "[Section]\n\n[Coins]\n04000000 00000001 00000002\n\n{Master}\n580F0000 0203AA80\n\n[Lives]\n04000000 00000003\n", t.c_str());
    write_file(P.data + "/mods/" + tid + "/Mine/cheats/aabbccddeeff0011.txt", "[Coins]\r\n04000000 00000009 00000002\r\n"); Game g; g.tid = tid; g.pack_dir = base + "/cpack"; write_file(g.pack_dir + "/pack.tsv", "build\tmain=aabbccddeeff00112233\n");
    auto v = cheat_list(g); check(v.size() == 5 && v[0].kind == 3 && v[1].key == "Coins" && v[2].kind == 1 && v[3].name == "Lives" && v[4].key == "Coins #2" && !v[1].on, "cheat list");
    const std::string en = P.data + "/cheats/" + tid + "/AABBCCDDEEFF0011.enabled"; v[4].on = v[3].on = true; cheat_set(g, v); check(read_file(en) == "Lives\nCoins #2\n", "cheats kept as the engine keeps them"); v = cheat_list(g); check(v[4].on && v[3].on && !v[1].on, "cheats read again");
    mod_enable(tid, "Mine", false); v = cheat_list(g); check(v.size() == 4, "a mod that is off"); v[3].on = false; v[1].on = true; cheat_set(g, v); check(read_file(en) == "Coins\nCoins #2\n", "what belongs to it stays");
    check(mod_remove(tid, CHEATS_MOD) && cheat_list(g).empty(), "cheats removed");
}
static void test_mods(const std::string &base) {   // pnl_mods.py against a site kept on disk: lists, which files fit, installs (loose files by the game's own, one of several versions, an update in place), refusals
    P.data = base + "/md"; P.python = "/usr/bin/python3"; C.kv.clear(); std::string src = std::string(__FILE__); src = src.substr(0, src.rfind("/tests/")); P.engine = src + "/builder"; const std::string tid = "01000000000000E1", api = base + "/gb"; setenv("PNL_MODS_API", ("file://" + api).c_str(), 1); std::string o;
    write_file(api + "/Util_Game_NameMatch.json", R"~({"_aRecords":[{"_idRow":3,"_sName":"Some Game 2"},{"_idRow":4,"_sName":"Some Game (PC)"},{"_idRow":5,"_sName":"Some Game"},{"_idRow":6,"_sName":"Some Game (Switch)"}]})~"); write_file(api + "/Util_Search_Results.json", R"~({"_aRecords":[]})~");
    std::vector<ModSection> se; o = mod_sections("Some Game\xE2\x84\xA2: Deluxe", se); check(o.empty() && se.size() == 2 && se[0].id == "6" && se[0].score >= 90 && se[1].id == "5", "the Switch part first, no other games");
    write_file(api + "/Mod_Index.json", R"~({"_aMetadata":{"_nRecordCount":3,"_bIsComplete":true},"_aRecords":[{"_idRow":7,"_sModelName":"Mod","_sName":"A\tMod","_bHasFiles":true,"_sInitialVisibility":"show","_nLikeCount":4},{"_idRow":8,"_sModelName":"Mod","_sName":"x","_bHasFiles":true,"_sInitialVisibility":"hide"},{"_idRow":9,"_sModelName":"Mod","_sName":"y","_bHasFiles":true,"_sInitialVisibility":"warn","_aPreviewMedia":{"_aImages":[{"_sType":"screenshot","_sBaseUrl":"https://images.gamebanana.com/i","_sFile":"a.jpg"}]}}]})~");
    ModList l = mod_list("6", "popular", 1, ""); check(l.why.empty() && l.cards.size() == 2 && l.cards[0].name == "A Mod" && l.cards[0].likes == 4 && l.cards[1].mature && l.cards[1].pic.empty() && l.hidden == 1 && !l.more, "a list without what the site hides");
    write_file(base + "/mk.py", R"~(import zipfile, hashlib, json, sys
api, tid = sys.argv[1:]
packs = {1: {'atmosphere/contents/' + tid + '/romfs/a.bin': 'A', 'atmosphere/contents/' + tid[:-4] + '1001/romfs/dlc.bin': 'D', 'readme.txt': 'r'}, 2: {'One/romfs/a.bin': '1', 'Two/romfs/a.bin': '2', 'Two/exefs/x.ips': 'p'}, 3: {'movie3.cpk': 'M'}, 4: {'01000000000000F2/romfs/a.bin': 'o'}, 5: {'x/romfs/skyline/plugins/p.nro': 'n'}, 6: {'romfs/a.bin': 'bad sum'}, 7: {'../evil/romfs/a': 'e'}, 9: {'romfs/a.bin': 'main', 'Alt/romfs/a.bin': 'alt'}, 10: {'Mod/Red/data/a.bin': 'r', 'Mod/Blue/data/a.bin': 'b'}, 11: {'mods/Jump.pchtxt': 'j', 'mods/Run.pchtxt': 'r'}, 12: {'0123456789ABCDEF.txt': '[a]', 'ReadMe.txt': 'x'}, 13: {'100% save/file0': 's'}}
inner = {'10x.zip': {'romfs/a.bin': 'ten'}, '20x.zip': {'romfs/a.bin': 'twenty'}}
files = []
for i, c in packs.items():
    p = f'{api}/f{i}.zip'
    with zipfile.ZipFile(p, 'w') as z:
        for n, t in c.items(): z.writestr(n, t)
    b = open(p, 'rb').read(); files.append({'_idRow': i, '_sFile': f'f{i}.zip', '_nFilesize': len(b), '_sDownloadUrl': 'file://' + p, '_sMd5Checksum': 'x' if i == 6 else hashlib.md5(b).hexdigest(), '_sAvState': 'done', '_sAvResult': 'clean', '_sAnalysisResult': 'ok'})
    open(f'{api}/File_{i}_RawFileList.json', 'w').write('\n'.join(c))
import io
with zipfile.ZipFile(f'{api}/f14.zip', 'w') as z:
    for n, c in inner.items():
        k = io.BytesIO()
        with zipfile.ZipFile(k, 'w') as y:
            for m, t in c.items(): y.writestr(m, t)
        z.writestr(n, k.getvalue())
b = open(f'{api}/f14.zip', 'rb').read(); files.append(dict(files[0], _idRow=14, _sFile='f14.zip', _nFilesize=len(b), _sDownloadUrl=f'file://{api}/f14.zip', _sMd5Checksum=hashlib.md5(b).hexdigest())); open(f'{api}/File_14_RawFileList.json', 'w').write('10x.zip/romfs/a.bin\n20x.zip/romfs/a.bin')
files.append(dict(files[0], _idRow=8, _sFile='v.zip', _sAvResult='virus')); open(f'{api}/File_8_RawFileList.json', 'w').write('romfs/a.bin')
json.dump({'_sName': "Tom's: Mod", '_aSubmitter': {'_sName': 'Tom'}, '_tsDateModified': 50, '_sText': 'Hi<br><b>you</b>&amp;<script>x</script><li>one', '_aFiles': files}, open(f'{api}/Mod_7_ProfilePage.json', 'w'))
)~"); check(run_capture({"/usr/bin/python3", "-I", base + "/mk.py", api, tid}, {}, o) == 0, o.c_str());
    ModPage p = mod_page("7", tid, ""); auto v = [&](const char *id) { for (auto &f : p.files) if (f.id == id) return f; return ModFile(); }; check(p.why.empty() && p.author == "Tom" && p.text == "Hi\nyou&\n• one", (p.why + p.text).c_str());
    check(v("1").verdict == "ok" && v("2").verdict == "code" && v("2").parts.size() == 2 && v("3").verdict == "unsure" && v("4").verdict == "no" && v("5").verdict == "no" && v("8").verdict == "no", "which files fit");
    check(v("9").parts.size() == 2 && v("10").verdict == "unsure" && v("11").verdict == "code" && v("11").parts.size() == 2 && v("12").verdict == "ok" && v("13").verdict == "no" && v("14").verdict == "ok" && v("14").parts.size() == 2, "files without a romfs folder");
    auto get = [&](const char *f, const char *part, const char *old) { auto g = std::make_shared<ModGot>(); auto j = mod_get(tid, "7", f, part, "", old, g); while (!j->done) usleep(20000); return *g; }; const std::string root = P.data + "/mods/" + tid + "/";
    ModGot g = get("1", "", ""); check(g.name == "Toms Mod" && read_file(root + "Toms Mod/romfs/a.bin") == "A" && !is_file(root + "Toms Mod/romfs/dlc.bin") && mod_sources(tid).size() == 1 && mod_sources(tid)[0].file == "1", (g.name + g.why).c_str()); mod_enable(tid, "Toms Mod", false);
    g = get("2", "Two", ""); check(g.name == "Toms Mod - Two" && read_file(root + g.name + "/romfs/a.bin") == "2" && is_file(root + g.name + "/exefs/x.ips") && g.same.size() == 1 && g.same[0] == "Toms Mod", (g.name + g.why).c_str()); g = get("2", "Nope", ""); check(g.name.empty() && !g.why.empty(), "a version that is not there");
    g = get("1", "", "Toms Mod"); check(g.name == "Toms Mod" && mods_of(tid).size() == 2 && !mods_of(tid)[0].enabled, "in place of the old one, its switch kept");
    { auto had = mods_of(tid).size(); auto one = [&](const char *f, const char *part, const char *file, const char *text) { ModGot q = get(f, part, ""); check(!q.name.empty() && read_file(root + q.name + "/" + file) == text, (std::string(f) + part + ": " + q.name + q.why).c_str()); if (!q.name.empty()) mod_remove(tid, q.name); };
      one("9", "", "romfs/a.bin", "main"); one("9", "Alt", "romfs/a.bin", "alt"); one("11", "mods/Run.pchtxt", "exefs/Run.pchtxt", "r"); one("12", "", "cheats/0123456789ABCDEF.txt", "[a]"); one("14", "20x.zip", "romfs/a.bin", "twenty"); g = get("14", "", ""); check(g.name.empty() && !g.why.empty(), "which of them"); check(mods_of(tid).size() == had, "removed again"); }
    for (const char *f : {"10", "13", "3", "4", "5", "6", "7", "8", "99"}) { g = get(f, "", ""); check(g.name.empty() && !g.why.empty(), f); } check(mods_of(tid).size() == 2 && !is_dir(P.data + "/mods/evil") && !is_dir(P.data + "/mods/" + tid + "/evil"), "nothing left behind"); check(run_capture({"sh", "-c", "ls -A \"$1\" | grep -c '^\\.get' ", "sh", root}, {}, o) == 1, "no half downloads");
    check(run_capture({"/usr/bin/python3", "-c", R"~(import sys; sys.path.insert(0, sys.argv[1]); import pnl_mods as m
g = {x.lower(): x for x in ('movie.cpk', 'Data/Char/a.bin', 'Data/Char/b.bin', 'Data/Map/c.bin', 'Other/b.bin')}
def one(paths, game=g): q, left = m.loose(paths, game); assert len(q) < 2, q; return ({a: b.partition('/')[2] for a, b in q[0][2].items()} if q else {}), left
assert one(['movie3.cpk', 'readme.txt'])[0] == {'movie3.cpk': 'movie3.cpk'}, 1
assert one(['My mod/data/char/A.bin', 'My mod/data/char/new.bin'])[0] == {'My mod/data/char/A.bin': 'Data/Char/a.bin', 'My mod/data/char/new.bin': 'Data/char/new.bin'}, 2
assert one(['x/c.bin'])[0] == {'x/c.bin': 'Data/Map/c.bin'} and one(['b.bin'])[0] == {} and one(['zzz.exe'])[0] == {} and one(['a.bin'], {})[0] == {}, 3
assert one(['Other/Else/c.bin'])[0] == {}, 'its folders say otherwise'
q, _ = m.loose(['Red/data/char/a.bin', 'Blue/data/char/a.bin'], g); assert [f for f, _, _ in q] == ['Blue', 'Red'] and q[1][2] == {'Red/data/char/a.bin': 'romfs/Data/Char/a.bin'}, q
assert len(m.loose(['One/data/char/a.bin', 'Two/data/map/c.bin'], g)[0]) == 1, 'one mod in two folders'
t = {x: x for x in ('arc/data.trpfd', 'arc/data.trpfs')}; assert one(['M/arc/data.trpfd', 'M/world/a.bin'], t) == ({'M/arc/data.trpfd': 'arc/data.trpfd', 'M/world/a.bin': 'world/a.bin'}, 0) and one(['world/a.bin'], t)[0] == {}, 'trpfd'
p = {x: x for x in ('root_000.pkz', 'movie/a.webm')}
assert one(['TakeIt/core/x.dat', 'z_TakeIt.pkz'], p) == ({'z_TakeIt.pkz': 'z_TakeIt.pkz'}, 1) and one(['a/pl.dat'], p)[0] == {} and '.pkz' in m.judge('a.zip', ['a/pl.dat'], '0100000000000001', p)[1], 'pkz'
assert m.score('Bayonetta 2', 'Bayonetta 3') == 0 and m.score('Diablo III: Eternal Collection', 'Diablo III') >= 90 and m.score('STORY OF SEASONS: Grand Bazaar', 'Story of Seasons') < 90 and m.score('Pokemon Sword', 'Pokemon Sword & Shield') >= 90 and m.score('Xenoverse 2', 'Xenoverse 2 (PS4)') == 0, 4)~", src + "/builder"}, {}, o) == 0, o.c_str()); unsetenv("PNL_MODS_API");
}
static void test_journal(const std::string &base) {   // journal.cpp: copies of a save as the game saves, the newest 10 and the kept ones, the last session's figures
    P.data = base + "/jod"; P.cache = base + "/joc"; P.share = base + "/jos"; C.kv.clear(); mkdirs(P.cache); const std::string tid = "01000000000000D5", sv = P.data + "/saves/" + tid, tl = P.data + "/save-timeline/" + tid; Game g; g.tid = tid;
    journal_begin(g); check(timeline_of(tid).empty(), "nothing to copy"); mkdirs(sv + "/sub"); write_file(sv + "/sub/a", "one"); journal_end(); auto v = timeline_of(tid); check(v.size() == 1 && read_file(v[0].dir + "/main/sub/a") == "one", "a copy at the end");
    journal_begin(g); journal_end(); check(timeline_of(tid).size() == 1, "no copy of the same save"); usleep(1100000); write_file(sv + "/sub/a", "two!"); mkdirs(sv + "_device"); write_file(sv + "_device/d", "x"); journal_begin(g); write_file(sv + "/sub/a", "three"); journal_end();
    v = timeline_of(tid); check(v.size() == 2 && read_file(v[0].dir + "/main/sub/a") == "three" && is_file(v[0].dir + "/device/d"), "newest first, with the device save");
    for (int i = 10; i < 22; i++) { std::string d = tl + "/202001" + std::to_string(i) + "-120000"; mkdirs(d + "/main"); write_file(d + ".png", "p"); } for (auto &p : timeline_of(tid)) if (p.name == "20200110-120000") timeline_keep(p, true);
    usleep(1100000); journal_begin(g); write_file(sv + "/sub/a", "four4"); journal_end(); v = timeline_of(tid); check(v.size() == 11 && v.back().kept && v.back().name == "20200110-120000" && !is_file(tl + "/20200111-120000.png"), "the newest 10 and the kept one");
    timeline_remove(v[0]); check(timeline_of(tid).size() == 10, "removed"); C.set(tid + ".save_timeline", "0"); journal_begin(g); write_file(sv + "/sub/a", "five55"); journal_end(); check(timeline_of(tid).size() == 10, "switched off");
    mkdirs(P.data + "/journal"); write_file(P.data + "/journal/" + tid + ".tsv", "ended\t100\nplayed\t3700\nbefore\t28.5\nseconds\t3700\navg\t29.8\nlow\t12.0\nusual\t30\ndips\t2\ntemp\t61\nbattery\t80\t43\t0\nline\t30,29,12\n"); session_note(tid, " key in the well ");
    Session s = session_of(tid); check(s.seconds == 3700 && s.avg > 29.7 && s.before > 28 && s.dips == 2 && s.temp == 61 && s.batt0 == 80 && s.batt1 == 43 && !s.plugged && s.line.size() == 3 && s.note == "key in the well", "the last session"); session_note(tid, ""); check(session_of(tid).note.empty(), "note gone");
    turbo_set(tid, "BUTTON_A", "8"); turbo_set(tid, "BUTTON_R1", "stay"); check(C.get(tid + ".turbo") == "BUTTON_A=8,BUTTON_R1=stay" && turbo_of(tid, "BUTTON_A") == "8", "turbo"); turbo_set(tid, "BUTTON_A", ""); turbo_set(tid, "BUTTON_R1", ""); check(C.kv.count(tid + ".turbo") == 0, "turbo off");
}
static void test_companions(const std::string &base) {   // companions.cpp and the pick between the AppImage's, a downloaded and an imported package
    P.data = base + "/cod"; P.share = base + "/cos"; P.cache = base + "/coc"; P.version = "1.0"; C.kv.clear(); const std::string tid = "01000000000000D4", U = "https://github.com/x", pk = "/package.json";
    check(companion_version_cmp("1.10.0", "1.9.0") > 0 && companion_version_cmp("1.0", "1.0.0") == 0 && companion_version_cmp("1.0.1", "1.0.2") < 0, "companion versions");
    auto put = [&](const std::string &dir, const std::string &v, const char *name = "ADS") { mkdirs(dir + "/dualscreen"); write_file(dir + pk, "{\"name\": \"" + std::string(name) + "\", \"version\": \"" + v + "\"}"); write_file(dir + "/dualscreen/manifest.json", "{\"title_id\": \"" + tid + "\"}"); };
    mkdirs(P.cache); write_file(P.cache + "/companions.tsv", tid + "\tADS\t1.10.0\t2026-12-01\t5\tab\t" + U + "\tnotes\n" + tid + "\tADS\t1.9.0\t2026-11-01\t5\tab\t" + U + "\t\nbroken\n" + tid + "\tBDS\t3.0.0\t2026-11-01\t5\tab\t" + U + "\t\n");
    Game g; g.tid = tid; const std::string bun = P.share + "/companions/" + tid, got = P.data + "/companions-got/" + tid, imp = P.data + "/companions/" + tid;
    auto n = companion_news(g); check(n.all.size() == 3 && n.update && n.newest == 0 && n.have.empty(), "a game without one");
    put(bun, "1.9.0"); n = companion_news(g); check(n.update && n.all[n.newest].version == "1.10.0" && n.have == "1.9.0", "a newer one");
    write_file(bun + pk, "{\"name\": \"BDS\", \"version\": \"3.0.0\"}"); check(!companion_news(g).update, "another package of the game is no update"); put(bun, "1.9.0");
    put(got, "1.10.0"); companion_use_got(g); check(companion_source(g) == got && !companion_news(g).update && C.game(tid, "companion_pick", "").empty(), "the downloaded one");
    put(bun, "1.10.0"); check(companion_source(g) == bun, "the AppImage caught up"); put(got, "1.2.0"); companion_use_got(g); check(companion_source(g) == got && !companion_news(g).update, "an older one on purpose");
    companion_drop_got(g); check(companion_source(g) == bun && !is_dir(got) && C.game(tid, "companion_pick", "").empty(), "back"); put(bun, "1.0.0"); put(imp, "1.0.0"); check(companion_source(g) == imp && !companion_news(g).update, "an import stays");
}
static void test_kits(const std::string &base) {   // kits.cpp: which kit a build uses, what is offered, the catalog and a build's stamp
    P.data = base + "/kid"; P.share = base + "/kis"; P.cache = base + "/kic"; P.engine = base + "/kie"; P.engine_version = "current"; C.kv.clear(); const std::string tid = "01000000000000E0", nu = "01000000000000F0", U = "https://github.com/x";
    mkdirs(P.share); mkdirs(P.cache); write_file(P.share + "/kit-versions.tsv", tid + "\t1.2.0\n");
    auto row = [&](const std::string &t, const std::string &v, const std::string &no = "") { return "K\t" + t + "\t" + v + "\t2026-12-20\t5\tab\t" + U + "\t" + no + "\tsupported\t1.0, 1.1\tA Game\n"; };
    write_file(P.cache + "/kits.tsv", "# 5\n" + row(tid, "2.0.0", "new") + row(tid, "1.10.0") + "C\t" + tid + "\t2.0.0\t2026-12-20\tFaster\nbroken\nC\t" + nu + "\tx\n" + row(nu, "1.0.0"));
    KitNews n = kit_news(tid); check(n.all.size() == 2 && n.newest == 1 && n.update && n.waits && n.have == "1.2.0" && n.builtin == "1.2.0" && n.all[0].changes.size() == 1, "a newer kit, and one for a newer app");
    n = kit_news(nu); check(n.update && n.have.empty() && kits_new_games().size() == 1 && kit_in_use(nu).empty(), "a new game");
    auto put = [&](const std::string &t, const std::string &v) { mkdirs(P.data + "/kits/" + t + "/files"); write_file(P.data + "/kits/" + t + "/kit.tsv", "version\t" + v + "\n"); write_file(P.data + "/kits/" + t + "/files/game.tsv", "name\tNew One\nbuild\tv65536\t1.1\tmain=a\nbuild\tv0\t1.0\tmain=b\n"); };
    put(tid, "1.10.0"); n = kit_news(tid); check(kit_in_use(tid) == "1.10.0" && !n.update && n.got == n.have, "the downloaded one"); put(tid, "1.1.0"); check(kit_in_use(tid).empty() && kit_news(tid).have == "1.2.0", "the AppImage is newer");
    write_file(P.data + "/kits/" + tid + "/chosen", "1.1.0\n"); check(kit_in_use(tid) == "1.1.0" && !kit_news(tid).update, "an older one on purpose");
    put(nu, "1.0.0"); CAT.by_tid[tid] = {tid, "Test", {{"1.1", 65536}}, false}; check(kits_catalog(), "catalog"); const CatalogEntry *c = CAT.find(nu); check(c && c->name == "New One" && c->builds.size() == 2 && !c->provisional && CAT.find(tid)->builds.size() == 2, "its game is in the catalog");
    Game g; g.tid = nu; g.version = 65536; g.cat = c; C.kv["builds_dir"] = base + "/kib"; g.build_dir = base + "/kib/" + nu; const std::string pack = g.build_dir + "/" + nu + "-work/android-pack"; mkdirs(pack); write_file(g.build_dir + "/t.nup", "x"); write_file(pack + "/pack.tsv", "title_id\t" + nu + "\nversion\t65536\nromfs\tt.nup:base/romfs\n");
    write_file(g.build_dir + "/.pnl-built", "current 65536\n"); refresh_build(g); check(g.state == GameState::NeedsRebuild && !g.pack_dir.empty(), "built before its kit"); write_file(g.build_dir + "/.pnl-built", "current 65536 kit:1.0.0\n"); refresh_build(g); check(g.state == GameState::Ready, "built with its kit");
    kit_drop(nu); check(!is_dir(P.data + "/kits/" + nu) && CAT.find(nu)->provisional && kit_news(nu).update, "removed"); CAT.by_tid.erase(tid); CAT.by_tid.erase(nu); C.kv.clear();
}
static void test_best(const std::string &base) {   // best.cpp and sound.cpp
    P.data = base + "/data"; P.share = base + "/share"; mkdirs(P.share); C.kv.clear(); std::string src = std::string(__FILE__); src = src.substr(0, src.rfind("/tests/")); std::string tsv = read_file(src + "/launcher/data/best.tsv");
    write_file(P.share + "/best.tsv", tsv); const std::string rain = "0100149019460000", doom = "0100B1A00D8CE000", xv = "010078D000F88000", none = "0100000000000001"; int rows = 0;
    for (auto &l : split(tsv, '\n')) if (!l.empty() && l[0] != '#') { auto f = split(l, '\t'); check(f.size() == 5 && f[0].size() == 16 && f[4].size() > 20, "best row"); rows++; for (auto &s : split(f[2], ';')) { bool ok = s.empty(); for (auto &r : best_info(none).rows) ok |= s.rfind(r.key + "=", 0) == 0; check(ok, s.c_str()); } }
    check(rows >= 10, "best rows");
    check(!best_info(none).known && best_info(none).differ == 0 && best_env(none).empty() && pso_async_on(none), "no entry");
    C.kv["pso_async"] = "1"; check(!pso_async_on(rain) && best_info(rain).differ == 0, "a fix is on by itself"); C.kv[rain + ".pso_async"] = "1"; check(pso_async_on(rain) && best_info(rain).differ == 1, "the player's own setting wins");
    C.kv["pso_async"] = "0"; best_use(rain); check(!pso_async_on(rain) && !C.kv.count(rain + ".pso_async") && best_can_undo(rain), "use these"); best_undo(rain); check(pso_async_on(rain) && !best_can_undo(rain), "put mine back"); C.kv.erase("pso_async");
    check(best_env(doom) == std::vector<std::string>({"DM_NVN_REPORT_VALUE_TS=1"}) && best_info(doom).differ == 1, "speed switches wait"); C.kv[doom + ".safe_gfx"] = "1"; C.kv[doom + ".layout"] = "xbox"; C.kv[doom + ".crt"] = "2"; best_keep(doom); check(best_kept(doom) == 2, "kept");
    best_use(doom); check(best_env(doom).size() == 3 && best_info(doom).differ == 0 && best_kept(doom) == 1 && C.get(doom + ".layout") == "xbox" && C.get(doom + ".crt") == "2", "speed switches on"); C.kv[doom + ".upscaler"] = "fsr";
    best_kept_use(doom); check(best_kept(doom) == 2 && C.get(doom + ".safe_gfx") == "1" && best_env(doom).size() == 1 && !C.kv.count(doom + ".upscaler") && C.get(doom + ".layout") == "xbox", "back to the kept ones");
    C.kv[xv + ".safe_gfx"] = "1"; C.kv[xv + ".pso_async"] = "0"; check(best_info(xv).differ == 2, "xv2"); best_use(xv); check(best_info(xv).differ == 0, "xv2 used");
    for (Snd s : {Snd::Move, Snd::Select, Snd::Back, Snd::On, Snd::Off, Snd::Note, Snd::Done, Snd::Play}) {   // no clicks: from 0 to 0 without a jump; never too loud
        auto v = snd_make(s); float peak = 0, jump = std::fabs(v[0]) + std::fabs(v.back()); for (size_t i = 0; i < v.size(); i++) { peak = std::max(peak, std::fabs(v[i])); if (i) jump = std::max(jump, std::fabs(v[i] - v[i - 1])); }
        check(peak > 0.04f && peak < 0.7f && jump < 0.09f && v.size() < 48000 * 2, ("sound " + std::to_string((int)s) + " " + std::to_string(peak) + " " + std::to_string(jump)).c_str()); }
    C.kv["menu_sounds"] = "loud"; SDL_SetHint(SDL_HINT_AUDIO_DRIVER, "disk"); std::string raw = base + "/out.raw"; SDL_SetHint(SDL_HINT_AUDIO_DISK_OUTPUT_FILE, raw.c_str()); snd(Snd::Select); usleep(700000); snd_end();
    std::string pcm = read_file(raw, 8 << 20); bool heard = false; for (char c : pcm) heard |= c != 0; check(pcm.size() > 20000 && heard, "sound played");
}
static void test_files(const std::string &base) {   // gamefiles.cpp: DLC of a build, the look over the files, moving a build, shelves
    P.data = base + "/fdata"; P.share = base + "/fshare"; P.logs = base + "/flogs"; for (auto &d : {P.data, P.share, P.logs}) mkdirs(d); C.kv.clear(); shelves_reload(); build_places_reload(); const std::string tid = "010078D000F88000", root = base + "/fb"; C.kv["builds_dir"] = root;
    auto put = [](std::string &s, size_t at, uint64_t v, int n) { for (int i = 0; i < n; i++) s[at + i] = (char)(v >> (8 * i)); };
    auto nup = [&](const std::string &path, const std::vector<uint64_t> &dlc) { std::string s(0x80 + 0x30 + 64 * (dlc.size() + 1), 0); memcpy(&s[0], "NUP\1", 4); put(s, 4, 0x80, 4); put(s, 8, 0x80, 8); put(s, 72, dlc.size() + 1, 4); for (size_t i = 0; i <= dlc.size(); i++) { put(s, 0xB0 + 64 * i, i ? dlc[i - 1] : 0x010078D000F88000ull, 8); s[0xB0 + 64 * i + 28] = i ? 2 : 0; } write_file(path, s); };
    const std::string dir = root + "/" + tid, np = dir + "/XV2 [" + tid + "][v1].nup", pack = dir + "/" + tid + "-work/android-pack"; mkdirs(pack); nup(np, {0x010078D000F89001ull, 0x010078D000F89002ull, 0x010078D000F89007ull});
    write_file(pack + "/pack.tsv", "version\t65536\nromfs\tXV2 [" + tid + "][v1].nup:romfs\n"); write_file(dir + "/.pnl-built", "x 65536\n");
    write_file(P.share + "/dlc-names.tsv", "010078D000F89002\tDRAGON BALL XENOVERSE 2 - Super Pack 1\n010078D000F89006\tLegend Patrol Pack\n"); static CatalogEntry ce{tid, "XV2", {{"1.1", 65536}}, false};
    Game g; g.tid = tid; g.name = "DRAGON BALL XENOVERSE™ 2"; g.name = "DRAGON BALL XENOVERSE 2"; g.cat = &ce; g.version = 65536; auto add = [&](const char *t, uint32_t v) { GameFile f; f.title = t; f.version = v; f.path = base + "/" + t + ".nsp"; f.size = 5; write_file(f.path, "x"); g.dlc_files.push_back(f); g.dlcs.push_back(f.path); };
    add("010078D000F89001", 0); add("010078D000F89002", 65536); add("010078D000F89006", 0); add("010078D000F8900A", 0); refresh_build(g); check(g.nup == np && g.new_dlc == 2, "new DLC: what the .nup lacks");
    sleep(1); write_file(np + ".dlc.tsv", "in\t010078D000F89001\t0\nin\t010078D000F89002\t0\nout\t010078D000F8900A\tabc\n"); refresh_build(g); check(g.new_dlc == 2, "a newer version counts, a damaged one does not");
    g.broken = {base + "/Pack [010078D000F8900B][v0].nsp"}; auto v = dlc_items(g); auto of = [&](const char *t) -> DlcItem { for (auto &d : v) if (d.title == t) return d; return {}; }; check(v.size() == 6 && of("010078D000F89001").state == DlcState::In && of("010078D000F89002").state == DlcState::Newer && of("010078D000F89002").name == "Super Pack 1" && of("010078D000F89006").state == DlcState::NotBuilt && of("010078D000F89006").name == "Legend Patrol Pack"
          && of("010078D000F8900A").state == DlcState::Damaged && of("010078D000F8900A").name == "DLC number 10" && of("010078D000F8900B").state == DlcState::Unreadable && of("010078D000F89007").state == DlcState::OnlyBuild, "every DLC and where it stands");
    sleep(1); write_file(base + "/010078D000F8900A.nsp", "again"); refresh_build(g); check(g.new_dlc == 3, "copied again: worth another try"); check(app_of_title("010078D000F89006") == tid && app_of_title("010078D000F88800") == tid && app_of_title(tid) == tid && app_of_title("x").empty(), "whose title it is");
    // files: whole, cut off, zeros, holes
    auto pfs = [&](size_t body) { std::string s(16 + 24 + 16 + body, 0); memcpy(&s[0], "PFS0", 4); put(s, 4, 1, 4); put(s, 8, 16, 4); put(s, 24, body, 8); uint32_t x = 1; for (size_t i = 56; i < s.size(); i++) { x = x * 1664525u + 1013904223u; s[i] = (char)(x >> 24); } return s; };
    std::string why, f = base + "/t.nsp", whole = pfs(9 << 20); write_file(f, whole); check(file_check(f, why) == FileCheck::Good, "a whole file"); write_file(f, whole.substr(0, 5 << 20)); check(file_check(f, why) == FileCheck::Bad && why.find("cut off") != std::string::npos, "a cut-off file");
    write_file(f, std::string(9 << 20, 0)); check(file_check(f, why) == FileCheck::Bad, "zeros"); std::string hole = whole; std::fill(hole.begin() + (3 << 20), hole.end(), 0); write_file(f, hole); check(file_check(f, why) == FileCheck::Doubt, "holes"); check(file_check(base + "/none", why) == FileCheck::Bad, "no file");
    { g.base = f; write_file(f, whole); BuildCheck c; build_check(g, c); check(c.ready && c.total == 6 && c.done == 6 && c.bad.size() == 5 && c.need > (1u << 30) && c.free, "the look over a game's files"); }
    // moving: to another drive when there is one (/dev/shm), and back
    char shm[] = "/dev/shm/pnl-move-XXXXXX"; const bool two = mkdtemp(shm) != nullptr; const std::string far = two ? std::string(shm) + "/b" : base + "/far"; std::string big = whole; mkdirs(dir + "/aoc"); write_file(dir + "/big.bin", big); check(symlink(np.c_str(), (dir + "/aoc/1.nup").c_str()) == 0, "link"); check(symlink("../big.bin", (dir + "/aoc/rel").c_str()) == 0, "link"); mkdirs(dir + "/asterwake"); write_file(dir + "/asterwake/.aw-src", np + "\n"); chmod((dir + "/big.bin").c_str(), 0755);
    struct stat s0, s1; stat(np.c_str(), &s0); auto run = [&](const std::string &to) { auto j = build_move(g, to); for (int i = 0; i < 1000 && !j->done; i++) usleep(10000); return j->done ? (int)j->rc : -1; };
    auto there = [&](const std::string &r) { const std::string d = r + "/" + tid; char l[4096] = ""; ssize_t n = readlink((d + "/aoc/1.nup").c_str(), l, sizeof l - 1); return n > 0 && std::string(l, (size_t)n) == d + "/" + basename_of(np) && read_file(d + "/aoc/rel", 32 << 20) == big && trim(read_file(d + "/asterwake/.aw-src")) == d + "/" + basename_of(np) && access((d + "/big.bin").c_str(), X_OK) == 0 && stat((d + "/" + basename_of(np)).c_str(), &s1) == 0 && s1.st_mtime == s0.st_mtime; };
    check(run(far) == 0 && there(far) && !is_dir(dir) && build_root_of(tid) == far, "moved to another drive"); refresh_build(g); check(g.build_dir == far + "/" + tid && !g.pack_dir.empty() && g.new_dlc == 3, "it plays from there"); build_places_reload(); check(build_root_of(tid) == far && build_roots().size() == 2, "remembered");
    mkdirs(dir); write_file(dir + "/x", "1"); check(run(root) != 0 && there(far) && build_root_of(tid) == far, "never over another build"); unlink((dir + "/x").c_str()); check(run(root) == 0 && there(root) && !is_dir(far + "/" + tid) && build_root_of(tid) == root && build_roots().size() == 1, "and back"); refresh_build(g);
    check(run(base + "/near") == 0 && there(base + "/near") && !is_dir(dir), "on the same drive"); refresh_build(g); check(run("/proc/none") != 0 && there(base + "/near"), "a place that cannot be written to"); if (two) fs::remove_all(shm);
    { // many small files go together, and are read back; the build folder changed and back: nothing drops out of the list
      const std::string u = "0100AAAA0000C000", own = P.data + "/builds", card = base + "/card", work = own + "/" + u + "/" + u + "-work", rs = work + "/lib/results"; mkdirs(work + "/android-pack"); mkdirs(rs); mkdirs(card); build_places_reload();
      write_file(work + "/android-pack/pack.tsv", "version\t0\n"); for (int i = 0; i < 3000; i++) write_file(rs + "/" + std::to_string(i), std::string((size_t)(i % 7) * 100, (char)i));
      const std::string was = C.get("builds_dir"); C.kv["builds_dir"] = ""; check(build_root_of(u) == own, "the app's own folder"); builds_root_use(card); check(builds_root() == card && build_root_of(u) == own, "a new folder: the build before it is still found");
      unlink((P.data + "/build-places.tsv").c_str()); build_places_reload(); check(build_root_of(u) == card, "(an earlier release lost it)"); builds_root_check(); check(build_root_of(u) == own, "found again at the start");
      char sh[] = "/dev/shm/pnl-small-XXXXXX"; const std::string to = mkdtemp(sh) ? std::string(sh) : base + "/small"; Game m; m.tid = u; m.name = "Small"; m.build_dir = own + "/" + u; auto j = build_move(m, to); for (int i = 0; i < 2000 && !j->done; i++) usleep(10000);
      bool all = j->done && j->rc == 0 && build_root_of(u) == to && !is_dir(own + "/" + u); for (int i = 0; i < 3000; i++) { std::string p = to + "/" + u + "/" + u + "-work/lib/results/" + std::to_string(i); if (!is_file(p) || read_file(p) != std::string((size_t)(i % 7) * 100, (char)i)) all = false; } check(all, "3,000 small files moved");
      builds_root_use(""); check(C.get("builds_dir").empty() && build_root_of(u) == to, "back to the app's own storage, the build where it is"); builds_root_use(to); check(build_root_of(u) == to && build_roots().size() >= 1, "its folder is the usual one"); C.kv["builds_dir"] = was; std::string o; fs::remove_all(to); build_places_reload(); unlink((P.data + "/build-places.tsv").c_str()); build_places_reload(); }
    // shelves and the filter
    g.name = "Pokémon Violet"; g.state = GameState::Ready; check(shelves().size() == 3 && shelf_add(" Rainy\tdays ") && !shelf_add("rainy days") && !shelf_add(" "), "a new shelf"); shelf_put("Rainy days", tid, true); game_hide(tid, true); shelves_reload(); check(shelves().size() == 4 && shelves()[3].games.count(tid) && game_hidden(tid), "kept");
    check(!library_shows(g, "", "") && library_shows(g, "hidden", "") && library_shows(g, "", "pokemon"), "hidden, but found"); game_hide(tid, false); check(library_shows(g, "shelf:Rainy days", "") && !library_shows(g, "shelf:Finished", "") && library_shows(g, "ready", "vio poke") && !library_shows(g, "", "mario") && library_shows(g, "dlc", "") && !library_shows(g, "favorites", ""), "what shows"); shelf_remove("Rainy days"); check(shelves().size() == 3, "gone"); C.kv.clear(); build_places_reload();
}
static void test_delete(const std::string &base) {   // Game settings > Delete (gamefiles.cpp own_files): only the game's own files, only in the player's folders
    const std::string dir = base + "/dgames", up = base + "/dupd", root = dir + "/builds", tid = "0100BBBB0000A000", bd = root + "/" + tid; P.data = base + "/ddata";
    for (auto &d : {dir + "/dump/base/exefs", dir + "/plain", up, bd + "/direct [" + tid + "]", P.data}) mkdirs(d);
    C.kv.clear(); C.kv["games_dir"] = dir; C.kv["updates_dir"] = up; C.kv["builds_dir"] = root; build_places_reload();
    auto file = [&](const std::string &p) { write_file(p, std::string(5000, 'x')); return p; };
    Game g, h; g.tid = tid; g.name = "One"; g.build_dir = bd; h.tid = "0100CCCC0000A000"; h.build_dir = root + "/" + h.tid;
    auto gf = [&](const std::string &p) { GameFile f; f.path = p; return f; };
    const std::string b = file(dir + "/one.nsp"), u = file(up + "/one-upd.nsp"), d = file(dir + "/one-dlc.nsp"), two = file(dir + "/two games.xci"), out = file(base + "/outside.nsp"), in = file(bd + "/one.nup");
    g.base = b; g.updates = {gf(u), gf(b), gf(out)}; g.dlc_files = {gf(d), gf(two)}; g.dlcs = {d, two}; h.base = two; std::vector<Game> all = {g, h};
    auto o = own_files(g, all); check(o.paths == std::vector<std::string>({b, u, d}) && o.shared == std::vector<std::string>({two}) && o.size > 0 && !o.played, "a game's own files: once each, none of another game's, none outside");
    g.pack_dir = bd; g.nup = in; check(!own_files(g, all).played, "a build with its own copy"); unlink(in.c_str()); check(symlink(b.c_str(), in.c_str()) == 0 && own_files(g, all).played, "a build that is a link to the file");
    unlink(in.c_str()); file(in); write_file(bd + "/direct [" + tid + "]/nsp-direct.tsv", "x"); check(own_files(g, all).played, "a direct build"); unlink((bd + "/direct [" + tid + "]/nsp-direct.tsv").c_str());
    Game n = g; n.base = in; n.updates.clear(); n.dlc_files.clear(); n.dlcs.clear(); check(own_files(n, all).paths.empty(), "a build's own copy is not the player's file");
    std::string why; check(own_files_drop({in, out, dir + "/plain", dir, dir + "/x/../one.nsp"}, why) == 0 && is_file(in) && is_file(out) && is_dir(dir + "/plain") && is_file(b), "never a build, another folder or a plain folder");
    why.clear(); check(own_files_drop(o.paths, why) == 3 && why.empty() && !is_file(b) && !is_file(u) && !is_file(d) && is_file(two) && is_file(in), "deleted, the build and the other game stay");
    check(own_files_drop({dir + "/dump"}, why) == 1 && !is_dir(dir + "/dump"), "a dump folder"); why.clear(); check(own_files_drop({b}, why) == 0 && !why.empty(), "gone already: said");
    file(b); check(storage_drop_build(root, tid, why) && !is_dir(bd) && is_file(b), "the build alone: the file stays");
}
int main() {
    char tmp[] = "/tmp/pnl-library-XXXXXX";
    check(mkdtemp(tmp) != nullptr, "mkdtemp");
    setenv("HOME", tmp, 1);
    try { test_installed(tmp); test_players(tmp); test_pictures(tmp); test_game_updates(tmp); test_shelf(tmp); test_best(tmp); test_cheats(tmp); test_mods(tmp); test_companions(tmp); test_journal(tmp); test_kits(tmp); test_files(tmp); test_delete(tmp); }
    catch (const std::exception &e) { std::fprintf(stderr, "FAIL: %s\n", e.what()); fs::remove_all(tmp); return 1; }
    fs::remove_all(tmp);
    std::puts("library: ok");
    return 0;
}
