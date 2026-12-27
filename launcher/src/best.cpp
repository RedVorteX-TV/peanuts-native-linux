// Best settings per game (Game settings › Best settings): what somebody played or measured (launcher/data/best.tsv), what of the player's settings differs from it, and the
// player's own settings kept to come back to. Only settings that decide how well a game runs are looked at: the look, the buttons, the language and the power are the player's.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "core.hpp"
#include <cstring>
namespace pn {

struct BestRow { bool fix = false; std::vector<std::pair<std::string, std::string>> set; std::vector<std::string> env; std::string seen; };
static const std::vector<BestRow> &best_rows(const std::string &tid) {
    static std::map<std::string, std::vector<BestRow>> all; static std::string from; static const std::vector<BestRow> none;
    if (std::string p = P.share + "/best.tsv"; from != p) {
        from = p; all.clear();
        for (auto &l : split(read_file(p), '\n')) {
            auto f = split(l, '\t'); if (l.empty() || l[0] == '#' || f.size() < 5 || (f[1] != "fix" && f[1] != "use")) continue;
            BestRow r; r.fix = f[1] == "fix"; r.seen = trim(f[4]);
            for (auto &s : split(f[2], ';')) if (size_t k = s.find('='); k != std::string::npos) r.set.push_back({s.substr(0, k), s.substr(k + 1)});
            for (auto &s : split(f[3], ';')) if (s.find('=') != std::string::npos) r.env.push_back(s);
            all[f[0]].push_back(r);
        }
    }
    auto i = all.find(tid); return i == all.end() ? none : i->second;
}
std::string best_fix(const std::string &tid, const std::string &key) {   // what a fix sets for everyone; "": nothing
    for (auto &r : best_rows(tid)) if (r.fix) for (auto &s : r.set) if (s.first == key) return s.second;
    return "";
}
std::vector<std::string> best_env(const std::string &tid) {
    std::vector<std::string> v; for (auto &r : best_rows(tid)) if (r.fix || C.get(tid + ".tuned") == "1") v.insert(v.end(), r.env.begin(), r.env.end());
    return v;
}
// the settings looked at, and what they are when nobody says otherwise
struct Knob { const char *key, *name, *def; };
static const std::vector<Knob> KNOBS = {{"pso_async", "Background shader builds", "1"}, {"live_shaders", "Make missing shaders while playing", "1"}, {"profile_fps", "Profile frame rate", "1"}, {"acquire_strict", "Finish each frame first", ""},
    {"safe_gfx", "Fix broken models", "0"}, {"android_way", "Android's way", "0"}, {"ram_saver", "RAM saver", "0"}, {"companion_fast", "Fast companion", "1"}, {"console_mode", "Console mode", "auto"}};
static std::string knob_now(const std::string &tid, const Knob &k) {
    if (!strcmp(k.key, "pso_async")) return pso_async_on(tid) ? "1" : "0";
    return C.game(tid, k.key, *k.def ? k.def : strict_default(tid));
}
static std::string knob_text(const Knob &k, const std::string &v) { if (!strcmp(k.key, "console_mode")) return v == "docked" ? "Docked" : v == "handheld" ? "Handheld" : "Game default"; return v == "1" ? "On" : "Off"; }
BestInfo best_info(const std::string &tid) {
    BestInfo b; bool extra = false;
    for (auto &r : best_rows(tid)) { b.known = true; if (!r.seen.empty()) b.seen += (b.seen.empty() ? "" : "\n\n") + r.seen; if (!r.fix && !r.env.empty()) extra = true; }
    for (auto &k : KNOBS) {
        std::string want = *k.def ? k.def : strict_default(tid), now = knob_now(tid, k); for (auto &r : best_rows(tid)) for (auto &s : r.set) if (s.first == k.key) want = s.second;
        b.rows.push_back({k.key, k.name, knob_text(k, now), knob_text(k, want), want, now != want}); b.differ += now != want;
    }
    if (extra) { bool on = C.get(tid + ".tuned") == "1"; b.rows.push_back({"tuned", "Speed switches for this game", on ? "On" : "Off", "On", "1", !on}); b.differ += !on; }
    return b;
}
// ---------- the player's settings of a game, all in one line ----------
static const char *KEPT[] = {"pso_async", "live_shaders", "profile_fps", "acquire_strict", "safe_gfx", "android_way", "ram_saver", "companion_fast", "console_mode", "tuned", "fps_patch", "fps_cap", "upscaler", "upscaler_sharp", "graphics_scale", "crt", "max_clocks", "power_saver", "smooth"};
static std::string snapshot(const std::string &tid) { std::string s = "1"; for (const char *k : KEPT) if (auto i = C.kv.find(tid + "." + k); i != C.kv.end() && i->second.find(';') == std::string::npos) s += std::string(";") + k + "=" + i->second; return s; }
static void restore(const std::string &tid, const std::string &s) {   // what was not set then is not set again
    for (const char *k : KEPT) C.kv.erase(tid + "." + k);
    for (auto &x : split(s, ';')) if (size_t e = x.find('='); e != std::string::npos) for (const char *k : KEPT) if (x.compare(0, e, k) == 0) C.kv[tid + "." + k] = x.substr(e + 1);
    C.save();
}
void best_use(const std::string &tid) {
    BestInfo b = best_info(tid); if (!b.differ) return;
    C.kv["before_best." + tid] = snapshot(tid);
    for (auto &r : b.rows) if (r.differs) C.kv.erase(tid + "." + r.key);   // back to what the list and Settings say, then what still differs is set for this game
    for (auto &r : best_info(tid).rows) if (r.differs) C.kv[tid + "." + r.key] = r.value;
    C.save();
}
bool best_can_undo(const std::string &tid) { return !C.get("before_best." + tid).empty(); }
void best_undo(const std::string &tid) { std::string s = C.get("before_best." + tid); if (s.empty()) return; C.kv.erase("before_best." + tid); restore(tid, s); }
void best_keep(const std::string &tid) { C.set("kept." + tid, snapshot(tid)); }
int best_kept(const std::string &tid) { std::string s = C.get("kept." + tid); return s.empty() ? 0 : s == snapshot(tid) ? 2 : 1; }   // 0: none kept, 1: they differ from now, 2: in use
void best_kept_use(const std::string &tid) { std::string s = C.get("kept." + tid); if (!s.empty()) { C.kv["before_best." + tid] = snapshot(tid); restore(tid, s); } }
}
