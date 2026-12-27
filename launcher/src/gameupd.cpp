// Newer updates of the player's Switch games: titledb's versions.json (title ID: {version: date}, of every Switch 1 game), read whole now and then, so no list of the
// player's games leaves the device. borntohonk's copy, which is kept up (blawar's, where it came from, rests for months at a time and stands in when the other is away)
#include "core.hpp"
#include <atomic>
#include <map>
#include <mutex>
#include <thread>
#include <algorithm>
#include <cstring>
#include <sys/stat.h>
#include <unistd.h>

namespace pn {
struct Newest { uint32_t version = 0; std::string date; };
typedef std::map<std::string, Newest> Versions;
static std::mutex g_mu; static Versions g_v; static bool g_loaded = false; static long long g_at = 0;   // under g_mu
static std::atomic<bool> g_on{true};   // Settings' switch, for the thread below (the settings themselves are the UI thread's)
static bool on() { return g_on = C.get("game_updates", "1") == "1"; }

static std::string file() { return P.cache + "/game-versions.json"; }
// {"0100…": {"65536": "2017-10-26", …}, …}: strings, colons and braces and nothing else. False: not that, or cut short
bool versions_parse(const std::string &j, std::map<std::string, std::pair<uint32_t, std::string>> &out) {
    out.clear(); std::string tid, key; bool have_key = false; int depth = 0; size_t i = 0;
    for (; i < j.size(); i++) {
        char c = j[i];
        if (isspace((unsigned char)c) || c == ',' || c == ':') continue;
        if (c == '{') { if (++depth > 2 || (depth == 2 && !have_key)) return false; if (depth == 2) tid = key; have_key = false; continue; }
        if (c == '}') { if (have_key) return false; if (--depth == 0) break; continue; }
        if (c != '"' || !depth) return false;
        size_t e = j.find('"', i + 1); if (e == std::string::npos) return false;
        std::string s = j.substr(i + 1, e - i - 1); i = e;
        if (depth == 1) { for (auto &x : s) x = (char)toupper((unsigned char)x); key = s; have_key = true; continue; }
        if (!have_key) { key = s; have_key = true; continue; }
        have_key = false;
        if (tid.size() != 16 || key.empty() || key.size() > 10 || key.find_first_not_of("0123456789") != std::string::npos) continue;
        unsigned long long v = strtoull(key.c_str(), nullptr, 10); if (v > UINT32_MAX) continue;
        auto &n = out[tid]; if (v >= n.first) n = {(uint32_t)v, s.size() == 10 ? s : ""};
    }
    return depth == 0 && i < j.size() && !out.empty();
}
static bool read_versions(const std::string &path, Versions &v) {
    std::map<std::string, std::pair<uint32_t, std::string>> m; if (!versions_parse(read_file(path, 32 << 20), m)) return false;
    v.clear(); for (auto &p : m) v[p.first] = {p.second.first, p.second.second};
    return true;
}
static void load() {   // under g_mu
    if (g_loaded) return;
    g_loaded = true; struct stat st;
    if (stat(file().c_str(), &st) == 0 && read_versions(file(), g_v)) g_at = st.st_mtime;
}
bool game_updates_check(std::string *why) {
    static std::mutex one; std::lock_guard<std::mutex> l1(one);
    mkdirs(P.cache); std::string tmp = file() + ".new", o; Versions v; int rc = 0;
    for (const char *who : {"borntohonk", "blawar"}) {
        rc = run_capture({"curl", "-fsSL", "--connect-timeout", "15", "--max-time", "120", "-o", tmp, std::string("https://raw.githubusercontent.com/") + who + "/titledb/master/versions.json"}, {}, o, false);
        if (rc == 0 && read_versions(tmp, v) && v.size() > 5000) {   // (it has 14,000 games: a much shorter one is not it)
            std::lock_guard<std::mutex> l(g_mu); load();
            size_t older = 0; for (auto &p : g_v) { auto it = v.find(p.first); if (it == v.end() || it->second.version < p.second.version) older++; }
            if (older > g_v.size() / 100 && !strcmp(who, "blawar")) break;   // the stand-in is behind what is here already
            if (rename(tmp.c_str(), file().c_str()) != 0) { if (why) *why = "the list could not be saved"; unlink(tmp.c_str()); return false; }
            g_v = std::move(v); g_at = time(nullptr); return true;
        }
    }
    unlink(tmp.c_str()); if (why) *why = rc == 127 || rc == -1 ? "curl is not installed" : "the list could not be reached";
    return false;
}
long long game_updates_checked() { std::lock_guard<std::mutex> l(g_mu); load(); return g_at; }
void game_updates_watch() {   // the launcher's: at most twice a day while it is open and the setting is on
    on();
    std::thread([] {
        for (;;) {
            bool due = g_on && time(nullptr) - game_updates_checked() > 12 * 3600;
            sleep(due && !game_updates_check() ? 1800 : 60);
        }
    }).detach();
}
GameUpdate game_update(const Game &g) {
    GameUpdate u; if (!on() || g.tid.rfind("01", 0) != 0 || (g.cat && g.cat->s2)) return u;   // (titledb has no Switch 2 versions)
    uint32_t have = g.version; for (auto &f : g.updates) have = std::max(have, f.version);
    if (!g.built_version.empty()) have = std::max(have, (uint32_t)strtoul(g.built_version.c_str(), nullptr, 10));
    { std::lock_guard<std::mutex> l(g_mu); load(); auto it = g_v.find(g.tid); if (it != g_v.end()) { u.version = it->second.version; u.date = it->second.date; } }
    bool list = g.cat && !g.cat->provisional && !g.cat->builds.empty() && !aw_mode(g);   // the versions Peanuts supports are known (an experimental profile is of the player's own files)
    uint32_t best = 0; std::string best_name;
    if (g.cat && !g.cat->provisional) for (auto &b : g.cat->builds) {
        if (b.second > u.version) { u.version = b.second; u.date.clear(); }   // the catalog knows a newer one than the list
        if (b.second > best) { best = b.second; best_name = b.first; }
    }
    if (u.version <= have) return GameUpdate();
    u.any = true;
    if (list) {
        if (best == u.version) { u.fit = GameUpdate::Works; u.name = best_name; }
        else if (best > have) { u.fit = GameUpdate::OlderWorks; u.works = best; u.works_name = best_name; }
        else u.fit = GameUpdate::NotYet;
    } else if (best == u.version) u.name = best_name;
    return u;
}
std::string GameUpdate::label() const { return name.empty() ? "v" + std::to_string(version) : name; }
std::string GameUpdate::text() const {
    std::string t = label() + (date.empty() ? "" : " · " + date), o = works_name.empty() ? "v" + std::to_string(works) : works_name;
    switch (fit) {
    case Works: return t + " · works with Peanuts Native: update the game on your Switch, dump the update and build again";
    case OlderWorks: return t + " · Peanuts Native doesn't support it yet, but it does support " + o + ", which is newer than yours";
    case NotYet: return t + " · Peanuts Native doesn't support it yet: keep the version you have";
    default: return t + " · not known to work here yet: keep the files you have if you try it";
    }
}
}  // namespace pn
