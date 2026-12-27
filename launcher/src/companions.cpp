// Newer companions between two releases of this port: the Eden Duo companions' releases on GitHub, read now and then (the whole list: which games the player has is not
// sent), and downloaded when the player asks. A downloaded package lives in <data>/companions-got/<title id>, apart from the player's own imports and the AppImage's
// packages, whose reader modules are built for Linux: as soon as the AppImage has the same version or a newer one, that is used again (core.cpp companion_pick)
#include "core.hpp"
#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <ctime>
#include <map>
#include <mutex>
#include <set>
#include <thread>
#include <sys/stat.h>
#include <unistd.h>

namespace pn {
static std::mutex g_mu; static std::map<std::string, std::vector<CompanionVersion>> g_v; static long long g_at = -1; static std::set<std::string> g_new;   // under g_mu
static std::atomic<bool> g_on{true};
static std::string table() { return P.cache + "/companions.tsv"; }
static std::string got_root() { return P.data + "/companions-got"; }
static std::string too_new_file() { return got_root() + "/.needs-newer-app"; }   // a line per package this version of the port cannot use, under its own version
static std::string id_of(const CompanionVersion &v) { return P.version + " " + v.tid + " " + v.pkg + " " + v.version; }

int companion_version_cmp(const std::string &a, const std::string &b) {
    size_t i = 0, k = 0;
    while (i < a.size() || k < b.size()) {
        auto num = [](const std::string &s, size_t &p) { while (p < s.size() && (s[p] < '0' || s[p] > '9')) p++; unsigned long long n = 0; while (p < s.size() && s[p] >= '0' && s[p] <= '9') n = n * 10 + (unsigned)(s[p++] - '0'); return n; };
        unsigned long long x = num(a, i), y = num(b, k); if (x != y) return x < y ? -1 : 1;
    }
    return 0;
}
static void load() {   // under g_mu
    struct stat st; long long at = stat(table().c_str(), &st) == 0 ? (long long)st.st_mtime : 0; if (at == g_at) return;
    g_at = at; g_v.clear(); g_new.clear();
    for (auto &l : split(read_file(table(), 8 << 20), '\n')) {
        auto f = split(l, '\t'); if (f.size() < 8 || f[0].size() != 16) continue;
        CompanionVersion v; v.tid = f[0]; v.pkg = f[1]; v.version = f[2]; v.date = f[3]; v.size = atoll(f[4].c_str()); v.sha = f[5]; v.url = f[6]; v.notes = f[7]; g_v[v.tid].push_back(v);
    }
    for (auto &p : g_v) std::stable_sort(p.second.begin(), p.second.end(), [](const CompanionVersion &a, const CompanionVersion &b) { return a.pkg != b.pkg ? a.pkg < b.pkg : companion_version_cmp(a.version, b.version) > 0; });
    for (auto &l : split(read_file(too_new_file()), '\n')) if (!l.empty()) g_new.insert(l);
}
CompanionNews companion_news(const Game &g) {
    CompanionNews n; g_on = C.get("companion_updates", "1") == "1";
    { std::lock_guard<std::mutex> l(g_mu); load(); auto it = g_v.find(g.tid); if (it == g_v.end()) return n; n.all = it->second; for (auto &v : n.all) v.too_new = g_new.count(id_of(v)); }
    auto cs = companion_choices(g); int i = companion_pick(g, cs); std::string pkg = i >= 0 ? cs[i].pkg : ""; if (i >= 0) n.have = cs[i].version;
    for (size_t k = 0; k < n.all.size() && n.newest < 0; k++) if ((i < 0 || n.all[k].pkg == pkg) && !n.all[k].too_new) n.newest = (int)k;
    // An update: nothing here yet, or a newer one. Not for the player's own import or their choice of a package: those stay until they say otherwise
    n.update = n.newest >= 0 && !own_companion(g.tid) && (i < 0 || (cs[i].key != "imported" && C.game(g.tid, "companion_pick", "") != "got" && companion_version_cmp(n.have, n.all[n.newest].version) < 0));
    return n;
}
bool companions_check(std::string *why) {
    static std::mutex one; std::lock_guard<std::mutex> l1(one); mkdirs(P.cache); std::string out, state, w;
    run_capture({P.python, P.engine + "/pnl_tool.py", "companions-list", table()}, tool_env(), out);
    for (auto &l : split(out, '\n')) { if (l.rfind("state=", 0) == 0) state = trim(l.substr(6)); if (l.rfind("why=", 0) == 0) w = trim(l.substr(4)); }
    if (state != "ok") { if (why) *why = w.empty() ? trim(out).substr(0, 300) : w; return false; }
    std::lock_guard<std::mutex> l(g_mu); g_at = -1; load(); return true;
}
long long companions_checked() { std::lock_guard<std::mutex> l(g_mu); load(); return g_at; }
void companions_watch() {
    g_on = C.get("companion_updates", "1") == "1";
    std::thread([] { for (;;) { bool due = g_on && time(nullptr) - companions_checked() > 12 * 3600; sleep(due && !companions_check() ? 3600 : 60); } }).detach();
}
std::string companion_get(const CompanionVersion &v) {
    std::string out, why; int rc = run_capture({P.python, P.engine + "/pnl_tool.py", "companion-get", v.tid, v.url, v.sha, got_root()}, tool_env(), out); bool ok = false;
    for (auto &l : split(out, '\n')) { if (l.rfind("title_id=", 0) == 0) ok = true; if (l.rfind("error: ", 0) == 0) why = trim(l.substr(7)); }
    if (rc == 0 && ok) return "";
    if (why.rfind("needs-newer-app: ", 0) == 0) {
        why = "This companion needs a newer Peanuts Native. It will be offered again after an update.";
        std::lock_guard<std::mutex> l(g_mu); if (g_new.insert(id_of(v)).second) { std::string s; for (auto &x : g_new) if (x.rfind(P.version + " ", 0) == 0) s += x + "\n"; write_file(too_new_file(), s); }
    }
    return why.empty() ? "It did not work: " + trim(out).substr(0, 300) : why;
}
void companion_use_got(const Game &g) {
    C.set(g.tid + ".companion_pick", ""); auto cs = companion_choices(g); int i = companion_pick(g, cs);
    if (i < 0 || cs[i].key != "got") for (auto &c : cs) if (c.key == "got") C.set(g.tid + ".companion_pick", "got");   // an older one, or one for another update: because the player chose it
}
void companion_drop_got(const Game &g) {
    std::string d = got_root() + "/" + g.tid, out; if (g.tid.size() == 16 && is_dir(d)) run_capture({"rm", "-rf", d}, {}, out);
    if (C.game(g.tid, "companion_pick", "") == "got") C.set(g.tid + ".companion_pick", "");
}
}  // namespace pn
