// "Where you left off" and the save timeline. While a game runs its save folder is looked at every few seconds, and a copy is kept each time the game has saved (at most
// one in three minutes, and one when it ends), with the picture the game's host took of that moment (runtime/src/pnl_journal.c; Asterwake takes none). The copies are the
// player's own: <player>/save-timeline/<title id>/<time>/{main,device}, <time>.png and <time>.keep. The last session's figures, the last picture and the player's note
// are in <player>/journal/<title id>.{tsv,png,note}
// SPDX-License-Identifier: GPL-3.0-or-later
#include "core.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <functional>
#include <string>
#include <vector>
#include <dirent.h>
#include <sys/stat.h>
#include <unistd.h>

namespace pn {
static const long long MOST = 200ll << 20;   // a larger save is not copied while playing
static const int KEEP = 10;
static std::string now_dir() { return P.cache + "/playing"; }
static std::string jfile(const std::string &tid, const char *ext) { return player_data() + "/journal/" + tid + ext; }
static std::string timeline_dir(const std::string &tid) { return player_data() + "/save-timeline/" + tid; }
static double steady() { timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }
static void rm_rf(const std::string &d) { std::string o; run_capture({"rm", "-rf", d}, {}, o); }
bool timeline_on(const std::string &tid) { return C.game(tid, "save_timeline", "1") == "1"; }

struct Sig { std::string s; long long bytes = 0; int files = 0; bool operator==(const Sig &o) const { return s == o.s; } };
static void sig_add(const std::string &dir, const std::string &rel, Sig &g) {
    DIR *d = opendir(dir.c_str()); if (!d) return; std::vector<std::string> v; while (dirent *e = readdir(d)) if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) v.push_back(e->d_name); closedir(d); std::sort(v.begin(), v.end());
    for (auto &n : v) {
        if (g.files > 4000) return; struct stat st; std::string p = dir + "/" + n; if (lstat(p.c_str(), &st)) continue;
        if (S_ISDIR(st.st_mode)) { sig_add(p, rel + n + "/", g); continue; }
        g.files++; g.bytes += st.st_size; g.s += rel + n + "|" + std::to_string((long long)st.st_size) + "|" + std::to_string((long long)st.st_mtim.tv_sec) + "." + std::to_string((long long)st.st_mtim.tv_nsec) + "\n";
    }
}
static Sig sig_of(const std::string &main) { Sig g; sig_add(main, "m/", g); sig_add(main + "_device", "d/", g); return g; }
static struct { std::string tid, main, session; Sig kept, seen; double from = 0, look = 0, copied = -1e9; bool on = false; } g_j;

std::vector<SavePoint> timeline_of(const std::string &tid) {   // newest first
    std::vector<SavePoint> v; std::string root = timeline_dir(tid); DIR *d = opendir(root.c_str()); if (!d) return v;
    while (dirent *e = readdir(d)) {
        std::string n = e->d_name; int y, mo, da, h, mi, s; if (n.size() != 15 || sscanf(n.c_str(), "%4d%2d%2d-%2d%2d%2d", &y, &mo, &da, &h, &mi, &s) != 6 || !is_dir(root + "/" + n)) continue;
        SavePoint p; p.name = n; p.dir = root + "/" + n; p.kept = is_file(p.dir + ".keep"); if (is_file(p.dir + ".png")) p.picture = p.dir + ".png"; p.session = trim(read_file(p.dir + ".in"));
        tm t{}; t.tm_year = y - 1900; t.tm_mon = mo - 1; t.tm_mday = da; t.tm_hour = h; t.tm_min = mi; t.tm_sec = s; t.tm_isdst = -1; p.time = (long long)mktime(&t); v.push_back(p);
    }
    closedir(d); std::sort(v.begin(), v.end(), [](const SavePoint &a, const SavePoint &b) { return a.name > b.name; }); return v;
}
void timeline_remove(const SavePoint &p) { if (p.dir.find("/save-timeline/") == std::string::npos) return; rm_rf(p.dir); for (const char *x : {".png", ".keep", ".in"}) unlink((p.dir + x).c_str()); }
void timeline_keep(const SavePoint &p, bool on) { if (on) write_file(p.dir + ".keep", "1\n"); else unlink((p.dir + ".keep").c_str()); }
bool timeline_restore(const std::string &tid, const SavePoint &p, std::string &msg) { return save_import(tid, p.dir, "", msg); }   // (the save of now is backed up first)

static bool copy_now(const Sig &want) {
    char b[32]; time_t t = time(nullptr); strftime(b, sizeof b, "%Y%m%d-%H%M%S", localtime(&t)); std::string root = timeline_dir(g_j.tid), dir = root + "/" + b, tmp = root + "/.new", o;
    if (is_dir(dir)) return false; rm_rf(tmp); if (!mkdirs(tmp)) return false;
    bool ok = run_capture({"cp", "-a", "--reflink=auto", g_j.main, tmp + "/main"}, {}, o) == 0; if (ok && is_dir(g_j.main + "_device")) ok = run_capture({"cp", "-a", "--reflink=auto", g_j.main + "_device", tmp + "/device"}, {}, o) == 0;
    if (!ok || !(sig_of(g_j.main) == want)) { rm_rf(tmp); if (!ok) fprintf(stderr, "[launcher] save timeline: not copied: %s\n", trim(o).c_str()); return false; }   // the game saved meanwhile: at the next look
    if (rename(tmp.c_str(), dir.c_str())) { rm_rf(tmp); return false; }
    std::string shot = now_dir() + "/save.png"; struct stat st; if (stat(shot.c_str(), &st) == 0 && llabs((long long)t - (long long)st.st_mtime) < 200) { std::string m; run_capture({"mv", "-f", shot, dir + ".png"}, {}, m); }
    write_file(dir + ".in", std::to_string((long long)(steady() - g_j.from)) + "\n");
    int n = 0; for (auto &p : timeline_of(g_j.tid)) if (!p.kept && ++n > KEEP) timeline_remove(p);
    return true;
}
static void look(bool last) {
    if (!g_j.on) return;
    struct stat ps; if (!last) for (const char *x : {".pend1", ".pend2", "_device.pend1", "_device.pend2"}) if (stat((g_j.main + x).c_str(), &ps) == 0) return;   // the host is writing one
    Sig s = sig_of(g_j.main); if (s == g_j.kept || !s.files || s.bytes > MOST) { g_j.seen = s; return; }
    const bool still = s == g_j.seen; g_j.seen = s; if (!last && (!still || steady() - g_j.copied < 180)) return;   // written to since the last look: not in the middle of a save
    if (copy_now(s)) { g_j.kept = s; g_j.copied = steady(); }
}
void journal_begin(const Game &g) {
    g_j.tid = g.tid; g_j.main = player_data() + "/saves/" + g.tid; g_j.from = steady(); g_j.look = g_j.from; g_j.copied = -1e9; g_j.on = timeline_on(g.tid); g_j.kept = g_j.seen = Sig(); if (g_j.on) g_j.kept = g_j.seen = sig_of(g_j.main);
    // The save as it is before the first copy of this game: the timeline then starts with it
    if (g_j.on && g_j.kept.files && g_j.kept.bytes <= MOST && timeline_of(g.tid).empty()) copy_now(g_j.kept);
}
std::string journal_env() { rm_rf(now_dir()); mkdirs(now_dir()); return "PNL_JOURNAL_DIR=" + now_dir(); }
void journal_tick() { if (g_j.tid.empty() || steady() - g_j.look < 5) return; g_j.look = steady(); look(false); }
void journal_end() {
    if (g_j.tid.empty()) return; look(true);
    long long secs = (long long)(steady() - g_j.from); mkdirs(player_data() + "/journal"); std::string s = read_file(now_dir() + "/session.tsv"), f = jfile(g_j.tid, ".tsv");
    if (secs >= 60) {   // (a start that did not come up leaves the last real session in place)
        Session b = session_of(g_j.tid); std::string o = "ended\t" + std::to_string((long long)time(nullptr)) + "\nplayed\t" + std::to_string(secs) + "\n"; if (b.avg > 0) { char x[48]; snprintf(x, sizeof x, "before\t%.1f\n", b.avg); o += x; }
        write_file(f, o + s); std::string m, shot = is_file(now_dir() + "/last.png") ? "/last.png" : ""; unlink(jfile(g_j.tid, ".png").c_str());
        if (shot.empty()) { auto v = timeline_of(g_j.tid); if (!v.empty() && !v[0].picture.empty() && v[0].time > time(nullptr) - secs - 5) run_capture({"cp", v[0].picture, jfile(g_j.tid, ".png")}, {}, m); }
        else run_capture({"mv", "-f", now_dir() + shot, jfile(g_j.tid, ".png")}, {}, m);
    }
    g_j.tid.clear(); rm_rf(now_dir());
}
Session session_of(const std::string &tid) {
    Session r; for (auto &l : split(read_file(jfile(tid, ".tsv")), '\n')) {
        auto f = split(l, '\t'); if (f.size() < 2) continue; const std::string &k = f[0]; const double v = atof(f[1].c_str());
        if (k == "ended") r.ended = atoll(f[1].c_str()); else if (k == "played") r.seconds = (long long)v; else if (k == "avg") r.avg = v; else if (k == "low") r.low = v; else if (k == "dips") r.dips = (int)v; else if (k == "usual") r.usual = (int)v;
        else if (k == "temp") r.temp = (int)v; else if (k == "before") r.before = v; else if (k == "battery" && f.size() >= 4) { r.batt0 = (int)v; r.batt1 = atoi(f[2].c_str()); r.plugged = atoi(f[3].c_str()) != 0; }
        else if (k == "line") for (auto &x : split(f[1], ',')) if (!x.empty()) r.line.push_back((float)atof(x.c_str()));
    }
    std::string p = jfile(tid, ".png"); if (is_file(p)) r.picture = p; r.note = trim(read_file(jfile(tid, ".note"))); return r;
}
void session_note(const std::string &tid, const std::string &note) { mkdirs(player_data() + "/journal"); if (trim(note).empty()) unlink(jfile(tid, ".note").c_str()); else write_file(jfile(tid, ".note"), trim(note) + "\n"); }
}  // namespace pn
