// What the launcher keeps about the player's games beside their builds: play times and favorites, the order of the list, the report to send when something is wrong,
// how much room builds take, screenshots, cheats, power and button maps. Drawing is ui.cpp's.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "core.hpp"
#include <algorithm>
#include <set>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <sys/wait.h>
#include <unistd.h>
#include "stb_image.h"
namespace pn {

static std::vector<std::string> names_in(const std::string &dir) {
    std::vector<std::string> v; if (DIR *d = opendir(dir.c_str())) { while (dirent *e = readdir(d)) if (e->d_name[0] != '.') v.push_back(e->d_name); closedir(d); }
    std::sort(v.begin(), v.end()); return v;
}
static bool ends(const std::string &s, const char *e) { size_t n = strlen(e); return s.size() >= n && s.compare(s.size() - n, n, e) == 0; }
static bool title_id(const std::string &s) { return s.size() == 16 && s.find_first_not_of("0123456789ABCDEFabcdef") == std::string::npos; }
static double steady() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }   // (stands still while the handheld sleeps)

// ---------- play times and favorites: <data>/play.tsv, a line per game: title ID, seconds, last played (Unix time), starts, favorite ----------
// Steam's shortcuts start games from a launcher of their own, so the file is read again before each change
static std::string play_file() { return P.data + "/play.tsv"; }
static std::map<std::string, PlayRecord> play_read() {
    std::map<std::string, PlayRecord> m;
    for (auto &l : split(read_file(play_file()), '\n')) {
        auto f = split(l, '\t'); if (f.size() < 5 || !title_id(f[0])) continue;
        PlayRecord r; r.seconds = std::max(0ll, atoll(f[1].c_str())); r.last = atoll(f[2].c_str()); r.starts = atoi(f[3].c_str()); r.favorite = f[4] == "1"; m[f[0]] = r;
    }
    return m;
}
static std::map<std::string, PlayRecord> g_play; static double g_play_seen = -100; static timespec g_play_time; static long long g_play_size = -1;
static const std::map<std::string, PlayRecord> &play_all() {
    if (steady() - g_play_seen > 2) {
        g_play_seen = steady(); struct stat st;
        if (stat(play_file().c_str(), &st)) { g_play.clear(); g_play_size = -1; }
        else if (st.st_size != g_play_size || st.st_mtim.tv_sec != g_play_time.tv_sec || st.st_mtim.tv_nsec != g_play_time.tv_nsec) { g_play = play_read(); g_play_time = st.st_mtim; g_play_size = st.st_size; }
    }
    return g_play;
}
static void play_change(const std::string &tid, const std::function<void(PlayRecord &)> &f) {
    if (!title_id(tid)) return;
    auto m = play_read(); f(m[tid]); std::string s;
    for (auto &[t, r] : m) if (r.starts || r.seconds || r.favorite) s += t + "\t" + std::to_string(r.seconds) + "\t" + std::to_string(r.last) + "\t" + std::to_string(r.starts) + "\t" + (r.favorite ? "1" : "0") + "\n";
    write_file(play_file(), s); g_play_seen = -100;
}
PlayRecord play_record(const std::string &tid) { auto &m = play_all(); auto i = m.find(tid); return i == m.end() ? PlayRecord() : i->second; }
void play_favorite(const std::string &tid, bool on) { play_change(tid, [on](PlayRecord &r) { r.favorite = on; }); }
std::string play_time_text(long long s) {
    if (s < 60) return s > 0 ? "Under a minute" : "Not played yet";
    long long m = s / 60; return m < 60 ? std::to_string(m) + " min" : std::to_string(m / 60) + " h" + (m % 60 ? " " + std::to_string(m % 60) + " min" : "");
}
std::string play_last_text(long long t) {
    if (t <= 0) return ""; time_t now = time(nullptr), a = (time_t)t; tm x, y; localtime_r(&now, &x); localtime_r(&a, &y);
    x.tm_hour = y.tm_hour = 12; x.tm_min = y.tm_min = x.tm_sec = y.tm_sec = 0; x.tm_isdst = y.tm_isdst = -1;
    long days = (long)((difftime(mktime(&x), mktime(&y)) + 43200) / 86400);
    if (days <= 0) return "today"; if (days == 1) return "yesterday"; if (days < 14) return std::to_string(days) + " days ago";
    char b[32]; strftime(b, sizeof b, "%Y-%m-%d", &y); return std::string("on ") + b;
}
void library_order(std::vector<Game> &v, const std::string &how) {   // supported games first, favorites first among those
    std::map<std::string, PlayRecord> m = play_all();
    std::stable_sort(v.begin(), v.end(), [&](const Game &a, const Game &b) {
        const bool ca = a.cat != nullptr, cb = b.cat != nullptr; if (ca != cb) return ca;
        auto ia = m.find(a.tid), ib = m.find(b.tid); const PlayRecord none, &ra = ia == m.end() ? none : ia->second, &rb = ib == m.end() ? none : ib->second;
        if (ra.favorite != rb.favorite) return ra.favorite;
        if (how == "recent" && ra.last != rb.last) return ra.last > rb.last;
        if (how == "played" && ra.seconds != rb.seconds) return ra.seconds > rb.seconds;
        if (how == "ready") { int x = a.state == GameState::Ready ? 0 : a.pack_dir.empty() ? 2 : 1, y = b.state == GameState::Ready ? 0 : b.pack_dir.empty() ? 2 : 1; if (x != y) return x < y; }
        return lower(a.name) < lower(b.name); });
}

// ---------- power ----------
// Full power: the helper holds the CPU and GPU at the top (Settings › Set up max clocks). Balanced: the system's own clocks. Battery saver: those, and 30 fps where the
// game's limiter takes it (runtime/src/pnl_menu.c). Kept as max_clocks and power_saver, so older settings mean what they meant
std::string power_of(const std::string &tid) { return C.game(tid, "power_saver", "0") == "1" ? "saver" : C.game(tid, "max_clocks", "1") == "1" ? "full" : "balanced"; }
void power_set(const std::string &prefix, const std::string &v) { C.kv[prefix + "power_saver"] = v == "saver" ? "1" : "0"; C.set(prefix + "max_clocks", v == "full" ? "1" : "0"); }
static std::string power_file() { return P.cache + "/power-request"; }

// ---------- while a game runs ----------
static std::string g_now_tid; static double g_now_from = 0, g_now_said = 0; static long long g_now_saved = 0;
static void play_count(bool last) {   // now and then, so that a frozen handheld loses a minute at the most
    if (g_now_tid.empty()) return; const long long s = (long long)(steady() - g_now_from), add = s - g_now_saved; if (add < 60 && !last) return;
    g_now_saved = s; play_change(g_now_tid, [add](PlayRecord &r) { r.seconds += std::max(0ll, add); r.last = (long long)time(nullptr); });
}
void shelf_play_begin(const Game &g) {
    g_now_tid = g.tid; g_now_from = steady(); g_now_said = 0; g_now_saved = 0;
    play_change(g.tid, [](PlayRecord &r) { r.starts++; r.last = (long long)time(nullptr); }); journal_begin(g);
}
void shelf_play_tick() {
    if (g_now_tid.empty() || steady() - g_now_said < 0.4) return; g_now_said = steady();
    play_count(false); journal_tick();
    if (is_file(power_file())) {   // Power, changed in the in-game menu: the clocks now, and this game's setting
        std::string v = trim(read_file(power_file())); unlink(power_file().c_str());
        if (v == "full" || v == "balanced" || v == "saver") { power_set(g_now_tid + ".", v); clocks(v == "full"); }
    }
}
void shelf_play_end() { play_count(true); journal_end(); g_now_tid.clear(); unlink(power_file().c_str()); }
void shelf_play_env(const Game &g, std::vector<std::string> &env) {
    unlink(power_file().c_str());
    env.push_back("PNL_POWER=" + power_of(g.tid)); env.push_back("PNL_POWER_FILE=" + power_file()); env.push_back(std::string("PNL_POWER_CLOCKS=") + (clocks_helper_installed() ? "1" : "0"));
    if (std::string d = shots_dir(g.tid, g.name); mkdirs(d)) env.push_back("PNL_SHOTS_DIR=" + d);
    if (std::string m = C.get(g.tid + ".pad_map"); !m.empty()) env.push_back("DM_PAD_MAP=" + m);   // (the engines' own: dm/host/android/input_map.c)
    if (std::string t = C.get(g.tid + ".turbo"); !t.empty()) env.push_back("PNL_TURBO=" + t);   // (runtime/src/pnl_turbo.c)
    env.push_back(journal_env());
    if (std::string d = cheats_folder(g); !d.empty()) env.push_back("DM_CHEATS=" + d);
}

// ---------- button maps (Game settings › Buttons): "<button>=<Switch button>,..." of what differs, the names of dm/host/android/input_map.c ----------
const std::vector<PadButton> &pad_buttons() {   // by where they are: what is printed on them differs from pad to pad
    static const std::vector<PadButton> v = {{"BUTTON_B", "Right button", "A", "B"}, {"BUTTON_A", "Bottom button", "B", "A"}, {"BUTTON_Y", "Top button", "X", "Y"}, {"BUTTON_X", "Left button", "Y", "X"},
        {"BUTTON_L1", "Left shoulder", "L", "L"}, {"BUTTON_R1", "Right shoulder", "R", "R"}, {"BUTTON_L2", "Left trigger", "ZL", "ZL"}, {"BUTTON_R2", "Right trigger", "ZR", "ZR"},
        {"BUTTON_THUMBL", "Left stick, pressed", "LS", "LS"}, {"BUTTON_THUMBR", "Right stick, pressed", "RS", "RS"}, {"BUTTON_START", "Start", "PLUS", "PLUS"}, {"BUTTON_SELECT", "Select", "MINUS", "MINUS"},
        {"DPAD_UP", "D-pad up", "UP", "UP"}, {"DPAD_DOWN", "D-pad down", "DOWN", "DOWN"}, {"DPAD_LEFT", "D-pad left", "LEFT", "LEFT"}, {"DPAD_RIGHT", "D-pad right", "RIGHT", "RIGHT"}};
    return v;
}
const std::vector<std::pair<std::string, std::string>> &pad_targets() {
    static const std::vector<std::pair<std::string, std::string>> v = {{"A", "A"}, {"B", "B"}, {"X", "X"}, {"Y", "Y"}, {"L", "L"}, {"R", "R"}, {"ZL", "ZL"}, {"ZR", "ZR"}, {"LS", "Left stick press"}, {"RS", "Right stick press"},
        {"PLUS", "+"}, {"MINUS", "-"}, {"UP", "D-pad up"}, {"DOWN", "D-pad down"}, {"LEFT", "D-pad left"}, {"RIGHT", "D-pad right"}, {"NONE", "Nothing"}};
    return v;
}
std::string turbo_of(const std::string &tid, const std::string &button) { for (auto &p : split(C.get(tid + ".turbo"), ',')) if (p.rfind(button + "=", 0) == 0) return p.substr(button.size() + 1); return ""; }
void turbo_set(const std::string &tid, const std::string &button, const std::string &v) {
    std::string s; for (auto &p : split(C.get(tid + ".turbo"), ',')) if (!p.empty() && p.rfind(button + "=", 0) != 0) s += (s.empty() ? "" : ",") + p;
    if (!v.empty()) s += (s.empty() ? "" : ",") + button + "=" + v; if (s.empty()) { C.kv.erase(tid + ".turbo"); C.save(); } else C.set(tid + ".turbo", s);
}
std::map<std::string, std::string> pad_map_of(const std::string &tid) {
    std::map<std::string, std::string> m; for (auto &p : split(C.get(tid + ".pad_map"), ',')) if (size_t k = p.find('='); k != std::string::npos) m[p.substr(0, k)] = p.substr(k + 1); return m;
}
void pad_map_set(const std::string &tid, const std::string &from, const std::string &to) {   // to "": as it was
    auto m = pad_map_of(tid); if (to.empty()) m.erase(from); else m[from] = to;
    std::string s; for (auto &[a, b] : m) s += (s.empty() ? "" : ",") + a + "=" + b;
    if (s.empty()) { C.kv.erase(tid + ".pad_map"); C.save(); } else C.set(tid + ".pad_map", s);
}

// ---------- cheats: the .txt files of the mods that are on, by the build they are for, in the folder the engine's cheat code reads (hle_cheats.c) ----------
static std::string cheat_build(const std::string &file) {   // <build ID>.txt, its first 16 digits
    if (!ends(lower(file), ".txt")) return ""; std::string b = file.substr(0, file.size() - 4); if (b.size() < 16 || b.find_first_not_of("0123456789ABCDEFabcdef") != std::string::npos) return "";
    b = b.substr(0, 16); for (auto &c : b) c = (char)toupper((unsigned char)c); return b;
}
bool cheats_barred(const Game &g) { return rustendo_state(g) == RustendoState::On; }   // online, everyone plays by the same rules
std::string cheats_folder(const Game &g) {
    std::string dir = P.data + "/cheats/" + g.tid; std::map<std::string, std::string> all;
    if (!cheats_barred(g)) for (auto &m : mods_of(g.tid)) if (m.enabled && m.cheats) for (auto &n : names_in(m.dir + "/cheats")) if (std::string b = cheat_build(n); !b.empty()) all[b] += read_file(m.dir + "/cheats/" + n, 8 << 20) + "\n\n";
    for (auto &n : names_in(dir)) if (std::string b = cheat_build(n); !b.empty() && !all.count(b)) unlink((dir + "/" + n).c_str());   // (what was switched on, <build>.enabled, stays)
    if (all.empty()) return "";
    mkdirs(dir); for (auto &[b, t] : all) if (read_file(dir + "/" + b + ".txt", 16 << 20) != t) write_file(dir + "/" + b + ".txt", t);
    return dir;
}
std::string cheats_text(const Game &g, const ModInfo &m) {   // one line on a mod's cheats
    std::string mine = game_main_build(g).substr(0, 16); int n = 0; bool fits = false;
    for (auto &f : names_in(m.dir + "/cheats")) if (std::string b = cheat_build(f); !b.empty()) {
        n++; if (b != mine) continue; fits = true; }
    if (!n) return "cheats (no cheat file with a build ID as its name)";
    if (cheats_barred(g)) return "cheats: not used while Play online is on";
    return mine.empty() ? "cheats: switch them on while playing (Start + Select)" : fits ? "cheats for your version: switch them on while playing (Start + Select, Cheats)" : "cheats, but for another version of the game: they won't work with yours";
}

const char *CHEATS_MOD = "Downloaded cheats";
static std::string cheats_enabled(const Game &g) { return P.data + "/cheats/" + g.tid + "/" + game_main_build(g).substr(0, 16) + ".enabled"; }
std::vector<Cheat> cheat_list(const Game &g) {   // read as the engine reads them (hle_cheats.c parse_file, cheat_key), so that what is on here is on there
    std::vector<Cheat> v; std::string mine = game_main_build(g).substr(0, 16), dir = mine.size() == 16 ? cheats_folder(g) : ""; if (dir.empty()) return v;
    std::map<std::string, int> seen; bool code = true;
    for (auto &raw : split(read_file(dir + "/" + mine + ".txt", 4 << 20), '\n')) {
        std::string l = trim(raw); if (l.empty()) continue; char end = l[0] == '[' ? ']' : l[0] == '{' ? '}' : 0;
        if (!end) { if (!v.empty() && l.size() >= 8 && l.find_first_not_of("0123456789abcdefABCDEF \t") == std::string::npos) code = true; if (code && !v.empty() && v.back().kind == 3) v.back().kind = v.back().key[0] == '{' ? 1 : 0; continue; }
        size_t q = l.find(end, 1); if (q == std::string::npos || q < 2 || v.size() >= 256) { code = false; continue; }
        std::string n = l.substr(1, q - 1); if (n.size() > 127) { size_t k = 127; while (k > 0 && ((unsigned char)n[k] & 0xC0) == 0x80) k--; n.resize(k); }
        Cheat c; c.name = n; c.kind = 3; c.key = end == '}' ? "{" : "["; v.push_back(c); code = false;
        if (std::string r = trim(l.substr(q + 1)); r.size() >= 8 && r.find_first_not_of("0123456789abcdefABCDEF \t") == std::string::npos) v.back().kind = end == '}' ? 1 : 0;
    }
    std::vector<std::string> on = split(read_file(cheats_enabled(g)), '\n'); for (auto &s : on) while (!s.empty() && s.back() == '\r') s.pop_back();
    for (auto &c : v) { int k = seen[c.name]++; c.key = k ? c.name + " #" + std::to_string(k + 1) : c.name; c.on = c.kind == 0 && std::find(on.begin(), on.end(), c.key) != on.end(); }
    return v;
}
void cheat_set(const Game &g, const std::vector<Cheat> &all) {   // (what belongs to cheats of mods that are off just now stays in the file)
    std::string f = cheats_enabled(g), s; std::set<std::string> known; for (auto &c : all) { known.insert(c.key); if (c.kind == 0 && c.on) s += c.key + "\n"; }
    for (auto &l : split(read_file(f), '\n')) if (!l.empty() && !known.count(l)) s += l + "\n";
    write_file(f, s);
}
CheatsGot cheats_get(const Game &g) {
    CheatsGot r; std::string b = game_main_build(g), out; if (b.size() < 16) { r.state = "error"; r.why = "Build the game first: cheats are made for one exact version of it."; return r; }
    run_capture({P.python, P.engine + "/pnl_tool.py", "cheats-get", g.tid, b, P.data + "/mods"}, tool_env(), out);
    for (auto &l : split(out, '\n')) {
        if (l.rfind("state=", 0) == 0) r.state = trim(l.substr(6)); if (l.rfind("why=", 0) == 0) r.why = trim(l.substr(4)); if (l.rfind("count=", 0) == 0) r.count = atoi(l.c_str() + 6); if (l.rfind("builds=", 0) == 0) r.builds = atoi(l.c_str() + 7);
        if (l.rfind("others=", 0) == 0) for (auto &x : split(l.substr(7), ',')) if (!trim(x).empty()) r.others.push_back((uint32_t)strtoul(x.c_str(), nullptr, 10));
    }
    if (r.state != "ok" && r.state != "none" && r.state != "error") { r.state = "error"; r.why = trim(out).substr(0, 300); }
    return r;
}

// ---------- screenshots: ~/Pictures/Peanuts Native/<name> [<title ID>] ----------
std::string shots_dir(const std::string &tid, const std::string &name) {
    std::string root = home() + "/Pictures/Peanuts Native", tag = "[" + tid + "]";
    for (auto &n : names_in(root)) if (ends(n, tag.c_str())) return root + "/" + n;
    std::string s; for (char c : name) s += strchr("/\\:*?\"<>|", c) || (unsigned char)c < 32 ? ' ' : c;
    s = trim(s); while (!s.empty() && s[0] == '.') s.erase(0, 1); if (s.size() > 90) { s.resize(90); while (!s.empty() && ((unsigned char)s.back() & 0xC0) == 0x80) s.pop_back(); if (!s.empty() && (unsigned char)s.back() >= 0xC0) s.pop_back(); }
    return root + "/" + (s.empty() ? "" : s + " ") + tag;
}
std::vector<std::string> shots_of(const std::string &tid) {   // newest first
    std::vector<std::string> v; std::string d = shots_dir(tid, ""); for (auto &n : names_in(d)) if (ends(lower(n), ".png")) v.push_back(d + "/" + n);
    std::reverse(v.begin(), v.end()); return v;
}
bool shot_load(const std::string &path, int most, Picture &out) {   // no wider than most, whole pixels averaged
    int w = 0, h = 0, n = 0; uint8_t *px = stbi_load(path.c_str(), &w, &h, &n, 3); if (!px) return false;
    const int k = std::max(1, (w + most - 1) / most); out.w = std::max(1, w / k); out.h = std::max(1, h / k); out.rgba.resize((size_t)out.w * out.h * 4);
    for (int y = 0; y < out.h; y++) for (int x = 0; x < out.w; x++) {
        unsigned c[3] = {0, 0, 0}, m = 0; for (int v = 0; v < k && y * k + v < h; v++) for (int u = 0; u < k && x * k + u < w; u++, m++) { const uint8_t *p = px + ((size_t)(y * k + v) * w + x * k + u) * 3; for (int i = 0; i < 3; i++) c[i] += p[i]; }
        uint8_t *q = &out.rgba[((size_t)y * out.w + x) * 4]; for (int i = 0; i < 3; i++) q[i] = (uint8_t)(c[i] / m); q[3] = 255;
    }
    stbi_image_free(px); return true;
}

// ---------- a report to send: the game's newest logs, cut to size and with nothing private in them, in one .zip ----------
static void put_all(std::string &s, const std::string &a, const std::string &b) { if (a.empty()) return; for (size_t i = 0; (i = s.find(a, i)) != std::string::npos; i += b.size()) s.replace(i, a.size(), b); }
std::string report_scrub(std::string s, const std::string &home_dir, const std::string &player) {
    for (const char *k : {"DM_COOP_ROOM=", "PNL_ONLINE_CODE=", "PN_NEXTENDO_PID=", "PN_NEXTENDO_COUNTRY=", "PN_NEXTENDO_TOKEN=", "DM_COOP=join:", "DM_COOP_JOIN=", "access_token", "refresh_token", "Bearer "})
        for (size_t i = 0; (i = s.find(k, i)) != std::string::npos;) { i += strlen(k); size_t e = s.find('\n', i); if (e == std::string::npos) e = s.size(); s.replace(i, e - i, "(hidden)"); }
    if (home_dir.size() > 1) put_all(s, home_dir, "~");   // the account's name is in it
    if (player.size() > 2) put_all(s, player, "(player)");
    return s;
}
static std::string log_cut(const std::string &path, long long head, long long tail) {   // the start and the end of a long log
    FILE *f = fopen(path.c_str(), "rbe"); if (!f) return ""; struct stat st; if (fstat(fileno(f), &st)) { fclose(f); return ""; }
    std::string s; auto take = [&](long long at, long long n) { std::string b((size_t)n, 0); if (fseeko(f, at, SEEK_SET)) return std::string(); b.resize(fread(b.data(), 1, b.size(), f)); return b; };
    if (st.st_size <= head + tail) s = take(0, st.st_size);
    else { s = take(0, head); std::string e = take(st.st_size - tail, tail); if (size_t k = e.find('\n'); k != std::string::npos) e.erase(0, k + 1);
           s += "\n[report] " + std::to_string((st.st_size - head - tail) >> 10) + " KB of the middle are left out here\n" + e; }
    fclose(f); return s;
}
std::string log_newest(const std::string &tid) {   // a game's newest log (tid "": any game's)
    std::string best; timespec bt = {0, 0};
    for (auto &n : names_in(P.logs)) {
        if (n.size() < 22 || !title_id(n.substr(0, 16)) || n[16] != '-' || !isdigit((unsigned char)n[17]) || !ends(n, ".log") || (!tid.empty() && n.rfind(tid, 0) != 0)) continue;
        struct stat st; if (stat((P.logs + "/" + n).c_str(), &st)) continue;
        if (best.empty() || st.st_mtim.tv_sec > bt.tv_sec || (st.st_mtim.tv_sec == bt.tv_sec && st.st_mtim.tv_nsec > bt.tv_nsec)) { best = P.logs + "/" + n; bt = st.st_mtim; }
    }
    return best;
}
std::string report_settings(const std::string &tid) {   // (on the UI thread: it reads the settings) what is set, without anything private
    std::string s;
    for (const char *k : {"layout", "max_clocks", "power_saver", "gpu_driver", "gpu_keep", "pso_async", "mem_rescue", "crt", "crt_bottom", "bottom_stats", "bottom_video", "display", "windowed", "theme", "nsp_direct", "game_updates"})
        if (C.kv.count(k)) s += std::string("  ") + k + "=" + C.get(k) + "\n";
    for (auto &[k, v] : C.kv) if (!tid.empty() && k.rfind(tid + ".", 0) == 0 && k.find("join") == std::string::npos) { std::string t = v; std::replace(t.begin(), t.end(), '\n', ' '); s += "  " + k.substr(17) + "=" + t + "\n"; }
    return s;
}
std::string report_make(const std::string &tid, const std::string &name, const std::string &settings, const std::string &player, std::string &why) {   // returns the .zip (may take a second or two)
    std::vector<std::pair<std::string, std::string>> in;   // path, name in the zip
    if (std::string l = log_newest(tid); !l.empty()) in.push_back({l, "game.log"});
    for (auto &[suffix, as] : std::vector<std::pair<const char *, const char *>>{{"-bottom.log", "bottom-screen.log"}, {"-live-shaders.log", "live-shaders.log"}, {"-shader-layer.log", "shader-layer.log"}})
        if (is_file(P.logs + "/" + tid + suffix)) in.push_back({P.logs + "/" + tid + suffix, as});
    { std::string best; for (auto &n : names_in(P.logs)) if (n.rfind("build-" + tid + "-", 0) == 0 && ends(n, ".log")) best = n;   // (the date is in the name)
      if (!best.empty()) in.push_back({P.logs + "/" + best, "build.log"}); }
    if (in.empty()) { why = "There is no log for this game yet. Play or build it once, then send a report."; return ""; }
    char dir[4096]; mkdirs(P.cache); snprintf(dir, sizeof dir, "%s/report-XXXXXX", P.cache.c_str()); if (!mkdtemp(dir)) { why = std::string("The report's folder could not be made: ") + strerror(errno); return ""; }
    std::string d = dir, about = "Peanuts Native for Linux " + P.version + " (engine " + P.engine_version + ")\nGame: " + name + " [" + tid + "]\nMade: " + now_stamp() + "\n\nSettings:\n" + settings + "\nLogs:\n";
    std::vector<std::string> py = {P.python, "-I", "-c", "import sys, zipfile\nz = zipfile.ZipFile(sys.argv[1], 'w', zipfile.ZIP_DEFLATED, compresslevel=9)\nfor f in sys.argv[3:]: z.write(sys.argv[2] + '/' + f, f)\nz.close()\n"};
    std::string safe; for (char c : name) safe += isalnum((unsigned char)c) ? c : '-'; while (safe.find("--") != std::string::npos) put_all(safe, "--", "-"); safe = safe.substr(0, 40);
    std::string dl = home() + "/Downloads", out = dl + "/report-" + safe + "-" + now_stamp() + ".zip"; mkdirs(dl); py.push_back(out); py.push_back(d); py.push_back("about.txt");
    for (auto &[p, as] : in) { struct stat st = {}; stat(p.c_str(), &st); about += "  " + as + ": " + basename_of(p) + ", " + human_size((uint64_t)st.st_size) + "\n"; write_file(d + "/" + as, report_scrub(log_cut(p, 2 << 20, 4 << 20), home(), player)); py.push_back(as); }
    write_file(d + "/about.txt", report_scrub(about, home(), player));
    std::string o; int rc = run_capture(py, {}, o); std::string x; run_capture({"rm", "-rf", "--", d}, {}, x);
    if (rc || !is_file(out)) { unlink(out.c_str()); why = "The .zip could not be written to " + dl + "." + (trim(o).empty() ? "" : "\n\n" + trim(o)); return ""; }
    return out;
}

// ---------- storage ----------
uint64_t disk_use(const std::string &path) {   // what a file or folder takes, links not followed
    struct stat st; if (lstat(path.c_str(), &st)) return 0; uint64_t n = (uint64_t)st.st_blocks * 512; if (!S_ISDIR(st.st_mode)) return n;
    if (DIR *d = opendir(path.c_str())) { while (dirent *e = readdir(d)) if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) n += disk_use(path + "/" + e->d_name); closedir(d); }
    return n;
}
static std::vector<std::string> old_logs() {   // two days old and more
    std::vector<std::string> v; for (auto &n : names_in(P.logs)) { std::string p = P.logs + "/" + n; struct stat st; if (ends(n, ".log") && lstat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode) && time(nullptr) - st.st_mtime > 2 * 86400) v.push_back(p); } return v;
}
StorageInfo storage_read(const std::string &builds) {   // (a thread's: it goes through every file of every build)
    StorageInfo s; struct statvfs v; std::string at = builds; while (at.size() > 1 && !is_dir(at)) at = dirname_of(at);
    if (statvfs(at.c_str(), &v) == 0) { s.free = (uint64_t)v.f_bavail * v.f_frsize; s.total = (uint64_t)v.f_blocks * v.f_frsize; }
    for (auto &n : names_in(builds)) { struct stat st; if (title_id(n) && lstat((builds + "/" + n).c_str(), &st) == 0 && S_ISDIR(st.st_mode)) s.builds.push_back({n, disk_use(builds + "/" + n)}); }
    std::sort(s.builds.begin(), s.builds.end(), [](auto &a, auto &b) { return a.second > b.second; });
    for (auto &p : old_logs()) { s.logs += disk_use(p); s.nlogs++; }
    if (is_dir(P.data + "/captures")) for (auto &n : names_in(P.data + "/captures")) { s.captures += disk_use(P.data + "/captures/" + n); s.ncaptures++; }
    return s;
}
bool storage_drop_build(const std::string &builds, const std::string &tid, std::string &why) {   // the build alone: saves, mods, settings and the player's own files are elsewhere
    std::string p = builds + "/" + tid, o; struct stat st;
    if (!title_id(tid) || lstat(p.c_str(), &st) || !S_ISDIR(st.st_mode)) { why = "There is no build of it in " + builds + "."; return false; }
    if (run_capture({"rm", "-rf", "--one-file-system", "--", p}, {}, o) == 0 && !is_dir(p)) return true;
    why = trim(o); return false;
}
// The game files older builds of a game left in its build folder ("<name> [<title ID>][v<version>].nup", its icon and DLC note, a cut-off import's .nup.tmp), once a build
// has made `keep`: deleted, what they took is returned. Only names the builder gives, only in that folder, never `keep`, nor a file in `used` (the player's own, Asterwake's)
uint64_t storage_drop_old_nups(const std::string &dir, const std::string &tid, const std::string &keep, const std::vector<std::string> &used, std::vector<std::string> &gone) {
    struct stat ks, st; uint64_t n = 0; if (!title_id(tid) || dirname_of(keep) != dir || lstat(keep.c_str(), &ks) || !S_ISREG(ks.st_mode) || !ks.st_size) return 0;
    auto same = [&](const std::string &p, const struct stat &a) { struct stat b; return !p.empty() && stat(p.c_str(), &b) == 0 && a.st_dev == b.st_dev && a.st_ino == b.st_ino; };
    const std::string mark = "[" + tid + "][v";
    for (auto &f : names_in(dir)) {
        bool tmp = ends(f, ".nup.tmp"); if (!tmp && !ends(f, ".nup")) continue;
        std::string stem = f.substr(0, f.size() - (tmp ? 8 : 4)); size_t k = stem.rfind(mark); if (k == std::string::npos) continue;
        std::string v = stem.substr(k + mark.size()); if (v.size() < 2 || v.back() != ']' || v.find_first_not_of("0123456789") != v.size() - 1) continue;
        std::string p = dir + "/" + f; if (p == keep || lstat(p.c_str(), &st) || !S_ISREG(st.st_mode) || same(keep, st)) continue;
        if (std::any_of(used.begin(), used.end(), [&](const std::string &u) { return u == p || same(u, st); })) continue;
        uint64_t b = (uint64_t)st.st_blocks * 512; if (unlink(p.c_str())) continue;
        n += b; gone.push_back(f); if (!tmp && dir + "/" + stem + ".nup" != keep) { unlink((dir + "/" + stem + ".png").c_str()); unlink((p + ".dlc.tsv").c_str()); }
    }
    return n;
}
int storage_drop_logs() { int n = 0; for (auto &p : old_logs()) n += unlink(p.c_str()) == 0; return n; }
bool storage_drop_captures() { std::string o; bool ok = true; for (auto &n : names_in(P.data + "/captures")) ok = run_capture({"rm", "-rf", "--one-file-system", "--", P.data + "/captures/" + n}, {}, o) == 0 && ok; return ok; }

// ---------- several builds one after another: the handheld stays awake meanwhile ----------
static pid_t g_awake = -1;
void keep_awake(bool on) {   // (it ends with this launcher whatever happens: the command watches it)
    if (g_awake > 0 && waitpid(g_awake, nullptr, WNOHANG) == g_awake) g_awake = -1;
    if (on && g_awake < 0) g_awake = spawn({"systemd-inhibit", "--what=idle:sleep", "--who=Peanuts Native", "--why=Building games", "--mode=block", "sh", "-c", "while kill -0 " + std::to_string(getpid()) + " 2>/dev/null; do sleep 5; done"}, {}, -1, true);
    if (!on && g_awake > 0) { kill(-g_awake, SIGTERM); waitpid(g_awake, nullptr, 0); g_awake = -1; }
}
}
