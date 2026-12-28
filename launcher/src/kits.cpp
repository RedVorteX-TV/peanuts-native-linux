// Build kits between two releases of this port: the peanuts-kits project's signed list (what Peanuts Native 0.2.3 gets its games from), read now and then (the whole list: which
// games the player has is not sent), and a kit downloaded when the player asks (builder/pnl_kits.py checks, unpacks and places it). One lives in <data>/kits/<title id>; it is used
// for the game's next build while it is newer than the profile in the AppImage (kit-versions.tsv), or when the player chose that version (the file "chosen" beside it). No setting
// is read here but on the UI thread: the library scan asks kit_in_use too
#include "core.hpp"
#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <ctime>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

namespace pn {
static std::mutex g_mu; static std::map<std::string, std::vector<KitVersion>> g_v; static std::map<std::string, std::string> g_own; static long long g_at = -1; static std::string g_own_of;   // under g_mu
static std::atomic<bool> g_on{true}; static std::mutex g_place;   // g_place: one hand at a time in the engine's profiles
static std::string table() { return P.cache + "/kits.tsv"; }
static std::string root() { return P.data + "/kits"; }
static std::string row_of(const std::string &file, const char *key) { std::string k = std::string(key) + "\t"; for (auto &l : split(read_file(file), '\n')) if (l.rfind(k, 0) == 0) return trim(l.substr(k.size())); return ""; }
static void own_load() {   // under g_mu: the kits the AppImage's profiles are as new as
    std::string f = P.share + "/kit-versions.tsv"; if (g_own_of == f) return;
    g_own_of = f; g_own.clear(); for (auto &l : split(read_file(f), '\n')) { auto c = split(l, '\t'); if (c.size() >= 2 && c[0].size() == 16) g_own[c[0]] = trim(c[1]); }
}
static void load() {   // under g_mu
    own_load(); struct stat st; long long at = stat(table().c_str(), &st) == 0 ? (long long)st.st_mtime : 0; if (at == g_at) return;
    g_at = at; g_v.clear();
    for (auto &l : split(read_file(table(), 16 << 20), '\n')) {
        auto f = split(l, '\t'); if (f.size() < 2 || f[1].size() != 16) continue;
        if (f[0] == "K" && f.size() >= 11) { KitVersion v; v.tid = f[1]; v.version = f[2]; v.date = f[3]; v.size = atoll(f[4].c_str()); v.sha = f[5]; v.url = f[6]; v.too_new = f[7] == "new"; v.status = f[8]; v.builds = f[9]; v.name = f[10]; g_v[v.tid].push_back(v); }
        else if (f[0] == "C" && f.size() >= 5) { auto it = g_v.find(f[1]); if (it != g_v.end() && !it->second.empty()) it->second[0].changes.push_back({f[2] + (f[3].empty() ? "" : "  ·  " + f[3]), f[4]}); }
    }
}
std::string kit_builtin(const std::string &tid) { std::lock_guard<std::mutex> l(g_mu); own_load(); auto i = g_own.find(tid); return i == g_own.end() ? "" : i->second; }
std::string kit_in_use(const std::string &tid) {
    std::string d = root() + "/" + tid, v = tid.size() == 16 ? row_of(d + "/kit.tsv", "version") : ""; if (v.empty()) return "";
    std::string own = kit_builtin(tid); return own.empty() || is_file(d + "/chosen") || companion_version_cmp(v, own) > 0 ? v : "";
}
KitNews kit_news(const std::string &tid) {
    KitNews n; g_on = C.get("kit_updates", "1") == "1"; n.builtin = kit_builtin(tid); n.got = row_of(root() + "/" + tid + "/kit.tsv", "version"); std::string use = kit_in_use(tid); n.have = use.empty() ? n.builtin : use;
    { std::lock_guard<std::mutex> l(g_mu); load(); auto it = g_v.find(tid); if (it == g_v.end()) return n; n.all = it->second; }
    for (size_t k = 0; k < n.all.size() && n.newest < 0; k++) if (!n.all[k].too_new) n.newest = (int)k;
    n.update = n.newest >= 0 && !is_file(root() + "/" + tid + "/chosen") && (n.have.empty() || companion_version_cmp(n.have, n.all[n.newest].version) < 0);
    n.waits = !n.all.empty() && n.all[0].too_new && (n.have.empty() || companion_version_cmp(n.have, n.all[0].version) < 0);
    return n;
}
bool kits_check(std::string *why) {
    static std::mutex one; std::lock_guard<std::mutex> l1(one); mkdirs(P.cache); std::string out, state, w;
    run_capture({P.python, P.engine + "/pnl_kits.py", "list", table()}, tool_env(), out);
    for (auto &l : split(out, '\n')) { if (l.rfind("state=", 0) == 0) state = trim(l.substr(6)); if (l.rfind("why=", 0) == 0) w = trim(l.substr(4)); }
    if (state != "ok") { if (why) *why = w.empty() ? trim(out).substr(0, 300) : w; return false; }
    write_file(P.cache + "/kits.app", P.version + "\n");   // the version of this app that read the list: a newer one may use kits an older one marked as too new
    std::lock_guard<std::mutex> l(g_mu); g_at = -1; load(); return true;
}
long long kits_checked() { std::lock_guard<std::mutex> l(g_mu); load(); return g_at; }
void kits_watch() {
    g_on = C.get("kit_updates", "1") == "1";
    std::thread([] { for (;;) { bool due = g_on && (time(nullptr) - kits_checked() > 12 * 3600 || trim(read_file(P.cache + "/kits.app")) != P.version); sleep(due && !kits_check() ? 3600 : 60); } }).detach();
}
std::string kit_get(const KitVersion &v, bool chosen) {
    std::string out, why; int rc = run_capture({P.python, P.engine + "/pnl_kits.py", "get", v.tid, v.version, v.url, v.sha, root()}, tool_env(), out); bool ok = false;
    for (auto &l : split(out, '\n')) { if (l.rfind("kit=", 0) == 0) ok = true; if (l.rfind("error: ", 0) == 0) why = trim(l.substr(7)); }
    if (rc == 0 && ok) { std::string c = root() + "/" + v.tid + "/chosen"; if (chosen) write_file(c, v.version + "\n"); else unlink(c.c_str()); return ""; }
    if (why.rfind("needs-newer-app: ", 0) == 0) return "This kit needs a newer Peanuts Native. Try it again after an update of this app.";
    return why.empty() ? "It did not work: " + trim(out).substr(0, 300) : why;
}
std::string kit_place(const std::string &tid) {
    std::lock_guard<std::mutex> l(g_place); std::string d = root() + "/" + tid, mark = read_file(P.engine + "/pnl-kit-base/" + tid + ".kit"), want = kit_in_use(tid).empty() ? "" : read_file(d + "/kit.tsv"), out;
    if (mark == want) return "";
    int rc = run_capture({P.python, P.engine + "/pnl_kits.py", "place", tid, want.empty() ? "-" : d}, tool_env(), out); return rc ? "The build kit could not be put in place: " + trim(out).substr(0, 300) : "";
}
std::string kit_drop(const std::string &tid) {
    std::string d = root() + "/" + tid, out; if (tid.size() != 16) return "";
    if (is_dir(d) || is_dir(d + ".prev")) run_capture({"rm", "-rf", d, d + ".prev"}, {}, out);
    // a game only its kit brought: "Try it anyway" again (the entry stays, see kits_catalog)
    if (kit_builtin(tid).empty()) { std::lock_guard<std::mutex> l(CAT.mu); auto it = CAT.by_tid.find(tid); if (it != CAT.by_tid.end()) it->second.provisional = true; }
    return kit_place(tid);
}
std::string kit_share(const Game &g, std::string &why, int &shaders, int &in_play) {
    std::string out = home() + "/Downloads/kit-" + g.tid + "-" + now_stamp() + ".zip", o; shaders = in_play = 0;
    int rc = run_capture({P.python, P.engine + "/pnl_kits.py", "share", g.tid, provisional_dir() + "/" + g.tid, g.pack_dir.empty() ? "-" : g.pack_dir, out}, tool_env(), o);
    for (auto &l : split(o, '\n')) { if (l.rfind("shaders=", 0) == 0) shaders = atoi(l.c_str() + 8); if (l.rfind("in_play=", 0) == 0) in_play = atoi(l.c_str() + 8); if (l.rfind("error: ", 0) == 0) why = trim(l.substr(7)); }
    if (rc == 0 && is_file(out)) return out;
    if (why.empty()) why = trim(o).substr(0, 300); return "";
}
bool kit_shareable(const Game &g) { return g.cat && g.cat->provisional && !g.pack_dir.empty() && is_file(provisional_dir() + "/" + g.tid + "/shader_map.tsv"); }
std::vector<KitVersion> kits_new_games() {   // the newest usable kit of each game this release has no profile of
    std::vector<KitVersion> r; std::lock_guard<std::mutex> l(g_mu); load();
    for (auto &p : g_v) if (!g_own.count(p.first)) for (auto &v : p.second) if (!v.too_new) { r.push_back(v); break; }
    return r;
}
// The games and game updates the downloaded kits bring, into the catalog. A Game keeps a pointer to its entry, so an entry is changed in place and never taken out: only on the UI
// thread, and not while the library scan reads them (false: ask again)
bool kits_catalog() {
    if (LIB.scanning) return false;
    DIR *d = opendir(root().c_str()); if (!d) return true;
    while (dirent *e = readdir(d)) {
        std::string tid = e->d_name; if (tid.size() != 16 || tid.find('.') != std::string::npos || kit_in_use(tid).empty()) continue;
        CatalogEntry ce; ce.tid = tid;
        for (auto &l : split(read_file(root() + "/" + tid + "/files/game.tsv"), '\n')) {
            auto c = split(l, '\t'); if (c.size() >= 2 && c[0] == "name") ce.name = trim(c[1]);
            if (c.size() >= 3 && c[0] == "build" && c[1].size() > 1 && c[1][0] == 'v') ce.builds.push_back({c[2] == "?" || c[2].empty() ? c[1] : c[2], (uint32_t)strtoul(c[1].c_str() + 1, nullptr, 10)});
        }
        if (ce.name.empty()) ce.name = tid;
        std::lock_guard<std::mutex> l(CAT.mu); auto it = CAT.by_tid.find(tid);
        if (it == CAT.by_tid.end()) CAT.by_tid[tid] = ce;
        else if (!it->second.s2) { it->second.provisional = false; for (auto &b : ce.builds) if (std::none_of(it->second.builds.begin(), it->second.builds.end(), [&](const auto &x) { return x.second == b.second; })) it->second.builds.push_back(b); }
    }
    closedir(d); return true;
}
}  // namespace pn
