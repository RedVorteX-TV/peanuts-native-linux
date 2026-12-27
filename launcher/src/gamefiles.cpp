// The player's game files and their builds: which DLC is in a build and what each is called, a look over the files before a build, the drive a build is kept on and moving it
// to another, and the shelves of the games list. Drawing is ui.cpp's.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "core.hpp"
#include <algorithm>
#include <cerrno>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <dirent.h>
#include <fcntl.h>
#include <map>
#include <mutex>
#include <set>
#include <sys/stat.h>
#include <sys/statvfs.h>
#include <unistd.h>
namespace pn {

static bool title_id(const std::string &s) { return s.size() == 16 && s.find_first_not_of("0123456789ABCDEFabcdef") == std::string::npos; }
static std::string upper(std::string s) { for (auto &c : s) c = (char)toupper((unsigned char)c); return s; }
static std::string hex16(uint64_t v) { char b[24]; snprintf(b, sizeof b, "%016llX", (unsigned long long)v); return b; }
static bool ends(const std::string &s, const char *e) { size_t n = strlen(e); return s.size() >= n && s.compare(s.size() - n, n, e) == 0; }
static long long touched(const std::string &p) { struct stat st; return stat(p.c_str(), &st) ? 0 : (long long)std::max(st.st_mtime, st.st_ctime); }

// ---------- the DLC of a build ----------
// The add-ons a .nup holds, from its own list (dm/tools/nup.py: superblock 0x80, TOC header 0x30, package records of 0x40). False: not a .nup that reads
bool nup_addons(const std::string &path, std::set<std::string> &out) {
    out.clear(); int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC); if (fd < 0) return false;
    unsigned char h[0x80]; bool ok = false; auto u32 = [](const unsigned char *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; };
    auto u64 = [&](const unsigned char *p) { return (uint64_t)u32(p) | (uint64_t)u32(p + 4) << 32; };
    if (pread(fd, h, sizeof h, 0) == (ssize_t)sizeof h && !memcmp(h, "NUP\1", 4)) {
        uint64_t toc = u64(h + 8); uint32_t n = u32(h + 72);
        if (n && n < 65536 && toc < (1ull << 40)) {
            std::vector<unsigned char> p((size_t)n * 64);
            if (pread(fd, p.data(), p.size(), (off_t)(toc + 0x30)) == (ssize_t)p.size()) { ok = true; for (uint32_t i = 0; i < n; i++) if (p[i * 64 + 28] == 2) out.insert(hex16(u64(&p[i * 64]))); }
        }
    }
    close(fd); return ok;
}
struct BuiltDlc { bool known = false; std::set<std::string> in, out; std::map<std::string, uint32_t> ver; long long at = 0; };   // out: left out as damaged (peanuts_build.py's note beside the .nup)
static BuiltDlc built_dlc(const Game &g) {
    BuiltDlc b;
    if (!g.direct_manifest.empty()) {
        const uint64_t base = strtoull(g.tid.c_str(), nullptr, 16);
        for (auto &l : split(read_file(g.direct_manifest, 8 << 20), '\n')) { auto c = split(l, '\t'); if (c.size() >= 2 && c[0] == "aoc") b.in.insert(hex16(base + 0x1000 + strtoull(c[1].c_str(), nullptr, 10))); }
        b.known = true; return b;
    }
    if (g.nup.empty() || !nup_addons(g.nup, b.in)) return b;
    b.known = true; struct stat n, t; std::string note = g.nup + ".dlc.tsv";
    if (stat(g.nup.c_str(), &n) == 0 && stat(note.c_str(), &t) == 0 && t.st_mtime >= n.st_mtime) {
        b.at = t.st_mtime;
        for (auto &l : split(read_file(note), '\n')) { auto c = split(l, '\t'); if (c.size() != 3) continue; if (c[0] == "in") b.ver[upper(c[1])] = (uint32_t)strtoul(c[2].c_str(), nullptr, 10); else if (c[0] == "out") b.out.insert(upper(c[1])); }
    }
    return b;
}
static DlcState dlc_state(const BuiltDlc &b, const GameFile &f) {
    if (!b.known) return DlcState::NotBuilt;
    if (b.in.count(f.title)) { auto v = b.ver.find(f.title); return v != b.ver.end() && f.version > v->second ? DlcState::Newer : DlcState::In; }
    return b.out.count(f.title) && touched(f.path) <= b.at ? DlcState::Damaged : DlcState::NotBuilt;   // copied again since: worth another try
}
void dlc_count(Game &g) {   // refresh_build's: how many of the player's DLC files the build does not have yet
    g.new_dlc = 0; if (g.pack_dir.empty() || g.dlc_files.empty() || (g.cat && g.cat->s2)) return;
    BuiltDlc b = built_dlc(g); if (!b.known) return; std::set<std::string> seen;
    for (auto &f : g.dlc_files) { DlcState s = dlc_state(b, f); if ((s == DlcState::NotBuilt || s == DlcState::Newer) && seen.insert(f.title).second) g.new_dlc++; }
}

// ---------- what DLC is called: <share>/dlc-names.tsv (title ID, name), from titledb when the AppImage is made (scripts/dlc_names.py) ----------
static std::mutex g_names_mu; static std::map<std::string, std::string> g_names; static bool g_names_read = false;
static std::string tidy_name(std::string n, const std::string &game) {   // without the game's own name before it
    auto key = [](const std::string &s) { std::string o; for (unsigned char c : s) if (isalnum(c) || c >= 0x80) o += (char)tolower(c); return o; };
    std::string k = key(game), acc; if (k.size() > 3) for (size_t i = 0; i < n.size(); i++) {
        acc = key(n.substr(0, i + 1)); if (acc.size() < k.size()) continue; if (acc != k) break;
        size_t j = i + 1; while (j < n.size() && (n[j] == ' ' || n[j] == '-' || n[j] == ':' || n[j] == '|' || n.compare(j, 3, "–") == 0 || n.compare(j, 3, "™") == 0 || n.compare(j, 2, "®") == 0)) j += (unsigned char)n[j] >= 0xE0 ? 3 : (unsigned char)n[j] >= 0xC0 ? 2 : 1;
        if (n.size() - j > 1) n = n.substr(j); break;
    }
    return n;
}
std::string dlc_name(const std::string &title, const std::string &path, const std::string &game) {
    { std::lock_guard<std::mutex> l(g_names_mu);
      if (!g_names_read) { g_names_read = true; for (auto &s : split(read_file(P.share + "/dlc-names.tsv", 32 << 20), '\n')) { size_t t = s.find('\t'); if (t == 16) g_names[s.substr(0, 16)] = trim(s.substr(17)); } }
      auto i = g_names.find(upper(title)); if (i != g_names.end() && !i->second.empty()) return tidy_name(i->second, game); }
    std::string n = basename_of(path); for (size_t a = 0; (a = n.find('[', a)) != std::string::npos;) {   // "[DLC Legendary Pack 1]" in a file's name
        size_t e = n.find(']', a); if (e == std::string::npos) break; std::string in = n.substr(a + 1, e - a - 1); a = e; if (in.size() > 4 && (in.compare(0, 4, "DLC ") == 0)) return in.substr(4).find_first_not_of("0123456789") == std::string::npos ? "DLC number " + in.substr(4) : in.substr(4); }
    return title_id(title) ? "DLC number " + std::to_string(strtoull(title.c_str(), nullptr, 16) & 0xFFF) : n;
}
std::vector<DlcItem> dlc_items(const Game &g) {   // (reads files: a thread's, or once per visit)
    std::vector<DlcItem> v; BuiltDlc b = g.pack_dir.empty() ? BuiltDlc() : built_dlc(g); std::map<std::string, size_t> at;
    for (auto &f : g.dlc_files) {
        DlcItem i; i.title = f.title; i.path = f.path; i.size = f.size; i.version = f.version; i.name = dlc_name(f.title, f.path, g.name); i.state = dlc_state(b, f);
        auto k = at.find(i.title); if (k == at.end()) { at[i.title] = v.size(); v.push_back(i); } else if (v[k->second].version < i.version) v[k->second] = i;   // two files of one DLC: the newer
    }
    for (auto &t : b.in) if (!at.count(t)) { DlcItem i; i.title = t; i.name = dlc_name(t, "", g.name); i.state = DlcState::OnlyBuild; v.push_back(i); }
    for (auto &p : g.broken) { DlcItem i; i.path = p; std::string t = title_in_name(p); i.title = t; i.name = dlc_name(t, p, g.name); i.state = DlcState::Unreadable; struct stat st; if (stat(p.c_str(), &st) == 0) i.size = (uint64_t)st.st_size; v.push_back(i); }
    auto rank = [](DlcState s) { return s == DlcState::Unreadable ? 0 : s == DlcState::Damaged ? 1 : s == DlcState::NotBuilt ? 2 : s == DlcState::Newer ? 3 : 4; };
    std::stable_sort(v.begin(), v.end(), [&](const DlcItem &x, const DlcItem &y) { return rank(x.state) != rank(y.state) ? rank(x.state) < rank(y.state) : lower(x.name) < lower(y.name); });
    return v;
}
std::string title_in_name(const std::string &path) { std::string n = basename_of(path); for (size_t a = 0; (a = n.find('[', a)) != std::string::npos; a++) if (n.size() > a + 17 && n[a + 17] == ']' && title_id(n.substr(a + 1, 16))) return upper(n.substr(a + 1, 16)); return ""; }
std::string app_of_title(const std::string &t) {   // the game a title ID belongs to: its base, an update (…800) or DLC (…1000 and up)
    if (!title_id(t)) return ""; uint64_t v = strtoull(t.c_str(), nullptr, 16); return hex16(v & 0x1000 ? (v & ~0xFFFull) - 0x1000 : v & ~0xFFFull);
}

// ---------- a look over a game's files before a build ----------
// Its head and, for an .nsp / .nsz, whether every file its list names is there in whole; then samples out of the big ones: their content is encrypted or compressed, so
// blocks of nothing but zeros are holes a cut-off copy left. A file with a few flipped bytes passes: only the build's checksums find that
FileCheck file_check(const std::string &path, std::string &why) {
    int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC); if (fd < 0) { why = errno == ENOENT ? "it is not there any more" : std::string("it cannot be opened: ") + strerror(errno); return FileCheck::Bad; }
    struct Fd { int f; ~Fd() { close(f); } } hold{fd}; struct stat st; if (fstat(fd, &st) || !S_ISREG(st.st_mode)) { why = "it is not a file"; return FileCheck::Bad; }
    const uint64_t size = (uint64_t)st.st_size; std::vector<unsigned char> h(4096); ssize_t got = pread(fd, h.data(), h.size(), 0);
    if (got < 0) { why = std::string("the card could not read it: ") + strerror(errno); return FileCheck::Bad; }
    if (got < 512) { why = "it is almost empty"; return FileCheck::Bad; }
    auto zero = [](const unsigned char *p, size_t n) { return std::all_of(p, p + n, [](unsigned char c) { return !c; }); };
    if (zero(h.data(), (size_t)got)) { why = "it starts with nothing but zeros, so the copy is not complete"; return FileCheck::Bad; }
    if (memcmp(h.data(), "PFS0", 4)) return FileCheck::Good;   // an .xci or .nup: the importer looks at it
    auto u32 = [](const unsigned char *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }; auto u64 = [&](const unsigned char *p) { return (uint64_t)u32(p) | (uint64_t)u32(p + 4) << 32; };
    const uint32_t n = u32(&h[4]), st_n = u32(&h[8]); if (!n || n > 4096 || st_n > (1u << 20)) { why = "its list of contents is damaged"; return FileCheck::Bad; }
    const uint64_t data = 16 + 24ull * n + st_n; std::vector<unsigned char> list((size_t)24 * n); if (pread(fd, list.data(), list.size(), 16) != (ssize_t)list.size()) { why = "it is cut off"; return FileCheck::Bad; }
    uint64_t end = data; std::vector<std::pair<uint64_t, uint64_t>> big; for (uint32_t i = 0; i < n; i++) { uint64_t o = u64(&list[24 * i]), s = u64(&list[24 * i + 8]); if (o > (1ull << 44) || s > (1ull << 44)) { why = "its list of contents is damaged"; return FileCheck::Bad; } end = std::max(end, data + o + s); if (s >= (4u << 20)) big.push_back({data + o, s}); }
    if (end > size) { why = "it is cut off: " + human_size(size) + " of " + human_size(end); return FileCheck::Bad; }
    int holes = 0, seen = 0; std::vector<unsigned char> b(4096);
    for (auto &e : big) { const int k = (int)std::min<uint64_t>(24, 8 + (e.second >> 26)); for (int i = 0; i < k; i++) {
        const uint64_t at = e.first + (0x10000 + (e.second - 0x20000) / (uint64_t)k * (uint64_t)i + 0x7001ull * (uint64_t)(i * 7 % 13)) % (e.second - 0x2000); ssize_t r = pread(fd, b.data(), b.size(), (off_t)at);
        if (r < 0) { why = std::string("the card could not read all of it: ") + strerror(errno); return FileCheck::Bad; } seen++; if (r == (ssize_t)b.size() && zero(b.data(), b.size())) holes++; } }
    if (holes >= 3 && holes * 4 >= seen) { why = "parts of it are empty, so the copy may not be complete"; return FileCheck::Doubt; }
    return FileCheck::Good;
}
static uint64_t free_at(std::string at, uint64_t *total = nullptr) { while (at.size() > 1 && !is_dir(at)) at = dirname_of(at); struct statvfs v; if (statvfs(at.c_str(), &v)) return 0; if (total) *total = (uint64_t)v.f_blocks * v.f_frsize; return (uint64_t)v.f_bavail * v.f_frsize; }
void build_check(const Game &g, BuildCheck &c) {   // (a thread's: BuildCheck is read by the screen meanwhile)
    std::vector<std::string> files; std::string upd; uint64_t bytes = 0; if (!g.base.empty() && !g.is_dump) files.push_back(g.base); for (auto &u : g.updates) if (u.version == g.version) { files.push_back(u.path); break; }
    for (auto &d : g.dlcs) files.push_back(d); for (auto &b : g.broken) if (std::find(files.begin(), files.end(), b) == files.end()) files.push_back(b);
    for (auto &f : files) { struct stat st; if (stat(f.c_str(), &st) == 0) bytes += lower(f).ends_with("z") ? (uint64_t)st.st_size * 8 / 5 : (uint64_t)st.st_size; }   // (.nsz / .xcz: about what they unpack to)
    const bool direct = !g.direct_manifest.empty(), again = !g.is_nup && !direct && !g.nup.empty() && g.built_version == std::to_string(g.version) && !g.new_dlc;
    { std::lock_guard<std::mutex> l(c.mu); c.total = (int)files.size(); c.free = free_at(g.build_dir); c.again = again; c.need = (again || direct || g.is_nup ? 0 : bytes) + (1ull << 30); }   // 1 GB: the shaders and the code
    for (auto &f : files) {
        if (c.stop) return; std::string why; FileCheck r = file_check(f, why); std::lock_guard<std::mutex> l(c.mu); c.done++;
        if (r != FileCheck::Good) { std::string t = title_in_name(f), app = t.empty() ? "" : app_of_title(t); bool dlc = !t.empty() && (strtoull(t.c_str(), nullptr, 16) & 0x1000); c.bad.push_back({f, f == g.base ? "The base game" : dlc ? dlc_name(t, f, g.name) : basename_of(f), why, r == FileCheck::Bad}); }
    }
    std::lock_guard<std::mutex> l(c.mu); c.ready = true;
}

// ---------- the drive a build is kept on: <data>/build-places.tsv (title ID, folder), for the games moved out of the usual build folder ----------
static std::mutex g_place_mu; static std::map<std::string, std::string> g_place; static bool g_place_read = false;
static std::string place_file() { return P.data + "/build-places.tsv"; }
static void place_load() { if (g_place_read) return; g_place_read = true; g_place.clear(); for (auto &l : split(read_file(place_file()), '\n')) { auto c = split(l, '\t'); if (c.size() == 2 && title_id(c[0]) && !c[1].empty() && c[1][0] == '/') g_place[c[0]] = c[1]; } }
void build_places_reload() { std::lock_guard<std::mutex> l(g_place_mu); g_place_read = false; }
std::string build_root_of(const std::string &tid) { { std::lock_guard<std::mutex> l(g_place_mu); place_load(); auto i = g_place.find(tid); if (i != g_place.end()) return i->second; } return builds_root(); }
static bool place_set(const std::string &tid, const std::string &root, const std::string &usual) {
    std::lock_guard<std::mutex> l(g_place_mu); place_load(); if (root == usual) g_place.erase(tid); else g_place[tid] = root;
    std::string s; for (auto &p : g_place) s += p.first + "\t" + p.second + "\n"; return write_file(place_file(), s);
}
std::vector<std::string> build_roots() { std::vector<std::string> v = {builds_root()}; std::lock_guard<std::mutex> l(g_place_mu); place_load(); for (auto &p : g_place) if (std::find(v.begin(), v.end(), p.second) == v.end()) v.push_back(p.second); return v; }
std::vector<BuildPlace> build_places() {   // where a build could go: the folders in use, the handheld's own storage, the cards and drives plugged in
    std::vector<BuildPlace> v; auto add = [&](std::string n, const std::string &p) { for (auto &x : v) if (x.path == p) return; BuildPlace b; b.name = n; b.path = p; b.free = free_at(p, &b.total); v.push_back(b); };
    auto removable = [](const std::string &p) { return p.rfind("/run/media/", 0) == 0 || p.rfind("/var/media/", 0) == 0 || p.rfind("/media/", 0) == 0 || p.rfind("/mnt/", 0) == 0; };
    std::string own = P.data + "/builds"; add("This handheld's storage", own); for (auto &r : build_roots()) if (r != own) add(removable(r) ? "SD card or drive" : "Your build folder", r);
    for (auto &l : split(read_file("/proc/self/mounts"), '\n')) { auto c = split(l, ' '); if (c.size() < 4 || !removable(c[1])) continue; std::string m; for (size_t i = 0; i < c[1].size(); i++) if (c[1][i] == '\\' && i + 3 < c[1].size()) { m += (char)strtol(c[1].substr(i + 1, 3).c_str(), nullptr, 8); i += 3; } else m += c[1][i];
        struct stat a, b; bool have = false; if (stat(m.c_str(), &a)) continue; for (auto &x : v) { std::string at = x.path; while (at.size() > 1 && !is_dir(at)) at = dirname_of(at); if (stat(at.c_str(), &b) == 0 && a.st_dev == b.st_dev && x.path.rfind(m, 0) == 0) have = true; } if (!have && access(m.c_str(), W_OK) == 0) add("SD card or drive", m + "/Peanuts Native/builds"); }
    return v;
}
// The folder new builds go to ("" or the app's own: the app's own). The builds in the folder used until now stay in the list, and play, from where they are
static void places_keep(const std::string &root, const std::string &usual) {   // the finished builds in root, which is not the usual folder (any more)
    if (root == usual) return; std::vector<std::string> v; if (DIR *d = opendir(root.c_str())) { while (dirent *e = readdir(d)) if (title_id(e->d_name)) v.push_back(e->d_name); closedir(d); }
    std::lock_guard<std::mutex> l(g_place_mu); place_load(); bool any = false;
    for (auto &t : v) { const std::string b = root + "/" + t; if (g_place.count(t) || is_dir(usual + "/" + t) || !(is_file(b + "/" + t + "-work/android-pack/pack.tsv") || is_file(b + "/asterwake/" + t + "-work/android-pack/pack.tsv"))) continue; g_place[t] = root; any = true; }
    for (auto i = g_place.begin(); i != g_place.end();) if (i->second == usual) { i = g_place.erase(i); any = true; } else ++i;
    if (any) { std::string s; for (auto &p : g_place) s += p.first + "\t" + p.second + "\n"; write_file(place_file(), s); }
}
void builds_root_use(const std::string &path) { const std::string old = builds_root(), own = P.data + "/builds"; C.set("builds_dir", path == own ? "" : path); places_keep(old, builds_root()); places_keep(own, builds_root()); }
void builds_root_check() { places_keep(P.data + "/builds", builds_root()); }   // (at the start: the folder was changed by a release that lost sight of the builds before it)
// A build holds thousands of small files (one for each shader). Each written through to the card and read back by itself took hours on an SD card, so the small ones are
// written first and read back after one sync for all; each counts in the progress as the work it is, not by its few bytes
static const uint64_t SMALL = 1 << 20, EACH = 256 << 10;
struct CopyJob { Job &j; std::string from, to; uint64_t total = 0, done = 0; std::string why; int last = -1; struct Small { std::string path; uint64_t hash, size; }; std::vector<Small> small; };
static uint64_t count_files(const std::string &p) { uint64_t n = 0; if (DIR *d = opendir(p.c_str())) { while (dirent *e = readdir(d)) { std::string f = e->d_name; struct stat st; if (f == "." || f == ".." || lstat((p + "/" + f).c_str(), &st)) continue; n += S_ISDIR(st.st_mode) ? count_files(p + "/" + f) : 1; } closedir(d); } return n; }
static uint64_t hash_more(uint64_t h, const unsigned char *p, size_t n) { size_t i = 0; for (; i + 8 <= n; i += 8) { uint64_t w; memcpy(&w, p + i, 8); h = (h ^ w) * 0x9E3779B97F4A7C15ull; h ^= h >> 29; } for (; i < n; i++) h = (h ^ p[i]) * 0x100000001B3ull; return h; }
static bool copy_tree(CopyJob &c, const std::string &a, const std::string &b, int depth) {
    struct stat st; if (lstat(a.c_str(), &st)) { c.why = a + ": " + strerror(errno); return false; }
    if (c.j.cancelled || depth > 64) { c.why = "stopped"; return false; }
    if (S_ISLNK(st.st_mode)) { char t[4096]; ssize_t n = readlink(a.c_str(), t, sizeof t - 1); if (n > 0) { t[n] = 0; std::string at = t; if (at.rfind(c.from + "/", 0) == 0) at = c.to + at.substr(c.from.size()); if (symlink(at.c_str(), b.c_str()) == 0) return true; } if (stat(a.c_str(), &st)) return true; }   // a card without links gets what it points at; one that points nowhere is left
    if (S_ISDIR(st.st_mode)) {
        if (mkdir(b.c_str(), 0755) && errno != EEXIST) { c.why = b + ": " + strerror(errno); return false; }
        DIR *d = opendir(a.c_str()); if (!d) { c.why = a + ": " + strerror(errno); return false; } std::vector<std::string> v; while (dirent *e = readdir(d)) if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) v.push_back(e->d_name); closedir(d);
        for (auto &n : v) if (!copy_tree(c, a + "/" + n, b + "/" + n, depth + 1)) return false;
        timespec t[2] = {st.st_atim, st.st_mtim}; utimensat(AT_FDCWD, b.c_str(), t, 0); return true;
    }
    if (!S_ISREG(st.st_mode)) return true;
    int in = open(a.c_str(), O_RDONLY | O_CLOEXEC), out = open(b.c_str(), O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, st.st_mode & 0777); static thread_local std::vector<unsigned char> buf(4 << 20); uint64_t h = 1, h2 = 1; bool ok = in >= 0 && out >= 0; if (!ok) c.why = (in < 0 ? a : b) + ": " + strerror(errno);
    auto step = [&](uint64_t n) { c.done += n; c.j.progress = c.total ? (float)std::min(1.0, (double)c.done / (2.0 * (double)c.total)) : 0; return !c.j.cancelled; };
    for (ssize_t n; ok && (n = read(in, buf.data(), buf.size())) != 0;) { if (n < 0) { if (errno == EINTR) continue; c.why = a + ": " + strerror(errno); ok = false; break; } h = hash_more(h, buf.data(), (size_t)n);
        for (ssize_t w = 0; ok && w < n;) { ssize_t k = write(out, buf.data() + w, (size_t)(n - w)); if (k < 0 && errno == EINTR) continue; if (k <= 0) { c.why = b + ": " + strerror(errno); ok = false; } else w += k; } if (!step((uint64_t)n)) { c.why = "stopped"; ok = false; } }
    const bool later = (uint64_t)st.st_size < SMALL; if (ok) step(EACH);
    if (ok && later) c.small.push_back({b, h, (uint64_t)st.st_size});
    if (ok && !later && fsync(out)) { c.why = b + ": " + strerror(errno); ok = false; }
    if (ok && !later) { step(EACH);   // read back from the card itself: a copy that went wrong must not cost the build
        posix_fadvise(out, 0, 0, POSIX_FADV_DONTNEED); lseek(out, 0, SEEK_SET);
        for (ssize_t n; ok;) { size_t want = buf.size(), have = 0; while (have < want && (n = read(out, buf.data() + have, want - have)) != 0) { if (n < 0) { if (errno == EINTR) continue; c.why = b + ": " + strerror(errno); ok = false; break; } have += (size_t)n; } if (!have || !ok) break; h2 = hash_more(h2, buf.data(), have); if (!step(have)) { c.why = "stopped"; ok = false; } }
    }
    if (in >= 0) close(in);
    if (out >= 0) { timespec t[2] = {st.st_atim, st.st_mtim}; futimens(out, t); if (close(out) && ok) { c.why = b + ": " + strerror(errno); ok = false; } }
    struct stat o; if (ok && ((!later && h != h2) || stat(b.c_str(), &o) || o.st_size != st.st_size)) { c.why = basename_of(b) + " does not read back as it was written: the card may be failing"; ok = false; }
    return ok;
}
static bool copy_check(CopyJob &c) {   // the small files, read back from the card once all are on it
    if (c.small.empty()) return true;
    sync(); sync();   // (twice: a card behind Android's storage service gets the data by the first)
    std::vector<unsigned char> b(SMALL);
    for (auto &f : c.small) {
        if (c.j.cancelled) { c.why = "stopped"; return false; }
        int fd = open(f.path.c_str(), O_RDONLY | O_CLOEXEC); if (fd < 0) { c.why = f.path + ": " + strerror(errno); return false; }
        posix_fadvise(fd, 0, 0, POSIX_FADV_DONTNEED); size_t have = 0; ssize_t n = 0; while (have < b.size() && ((n = read(fd, b.data() + have, b.size() - have)) > 0 || (n < 0 && errno == EINTR))) if (n > 0) have += (size_t)n;
        int e = errno; close(fd); if (n < 0) { c.why = f.path + ": " + strerror(e); return false; }
        if (have != f.size || (have && hash_more(1, b.data(), have) != f.hash)) { c.why = basename_of(f.path) + " does not read back as it was written: the card may be failing"; return false; }
        c.done += f.size + EACH; c.j.progress = c.total ? (float)std::min(1.0, (double)c.done / (2.0 * (double)c.total)) : 0;
    }
    return true;
}
static void relink(const std::string &dir, const std::string &from, const std::string &to, int depth) {   // links that name the old folder
    DIR *d = opendir(dir.c_str()); if (!d || depth > 64) { if (d) closedir(d); return; }
    while (dirent *e = readdir(d)) { std::string n = e->d_name, p = dir + "/" + n; struct stat st; if (n == "." || n == ".." || lstat(p.c_str(), &st)) continue;
        if (S_ISDIR(st.st_mode)) relink(p, from, to, depth + 1);
        else if (S_ISLNK(st.st_mode)) { char t[4096]; ssize_t k = readlink(p.c_str(), t, sizeof t - 1); if (k <= 0) continue; t[k] = 0; std::string at = t; if (at.rfind(from + "/", 0) == 0 && unlink(p.c_str()) == 0 && symlink((to + at.substr(from.size())).c_str(), p.c_str())) continue; } }
    closedir(d);
}
std::shared_ptr<Job> build_move(const Game &g, const std::string &root) {
    const std::string src = g.build_dir, dst = root + "/" + g.tid, tid = g.tid, usual = builds_root();
    return start_job("Moving " + g.name, P.logs + "/move-" + tid + "-" + now_stamp() + ".log", {[=](Job &j) {
        auto fail = [&](const std::string &w) { j.add_line("[RED] " + w); return 1; };
        if (!title_id(tid) || !is_dir(src) || src == dst) return fail("There is nothing to move.");
        if (!mkdirs(root)) return fail(root + " cannot be written to.");
        struct statvfs fv; if (statvfs(root.c_str(), &fv) == 0 && (fv.f_flag & ST_NOEXEC)) return fail("Games cannot run from there: that drive is set not to run programs.");
        struct stat a, b; if (stat(src.c_str(), &a) || stat(root.c_str(), &b)) return fail("The folders could not be read.");
        if (is_dir(dst)) { if (a.st_dev == b.st_dev && stat(dst.c_str(), &b) == 0 && a.st_ino == b.st_ino) return fail("It is there already."); if (rmdir(dst.c_str())) return fail("There is an older build of this game in " + dst + ". Delete that folder first, or choose another place."); stat(root.c_str(), &b); }
        std::string o, tmp = dst + ".moving"; j.set_phase("Looking at the build"); const uint64_t need = disk_use(src); j.add_line(human_size(need) + ": " + src + " to " + dst);
        bool copied = false;
        if (a.st_dev != b.st_dev || rename(src.c_str(), dst.c_str())) {
            if (free_at(root) < need + (256u << 20)) return fail(human_size(need) + " is needed there, " + human_size(free_at(root)) + " is free.");
            run_capture({"rm", "-rf", "--one-file-system", "--", tmp}, {}, o); j.set_phase("Copying, and reading it back to be sure"); CopyJob c{j}; c.from = src; c.to = dst; c.total = need + count_files(src) * EACH;
            if (!copy_tree(c, src, tmp, 0) || !copy_check(c) || rename(tmp.c_str(), dst.c_str())) { if (c.why.empty()) c.why = strerror(errno); run_capture({"rm", "-rf", "--one-file-system", "--", tmp}, {}, o); if (j.cancelled) { j.add_line("Stopped. The build is where it was."); return 1; } return fail("Not moved, the build is where it was: " + c.why); }
            copied = true;
        } else relink(dst, src, dst, 0);
        for (const char *f : {"/asterwake/.aw-src", "/.aw-src"}) if (std::string p = dst + f, t = read_file(p); t.rfind(src + "/", 0) == 0) write_file(p, dst + t.substr(src.size()));   // (the one file that names the folder)
        if (!place_set(tid, root, usual)) { if (!copied && rename(dst.c_str(), src.c_str()) == 0) return fail("The new place could not be saved. The build is where it was."); if (copied) run_capture({"rm", "-rf", "--one-file-system", "--", dst}, {}, o); build_places_reload(); return fail("The new place could not be saved. The build is where it was."); }
        if (copied) { j.set_phase("Deleting the old copy"); if (run_capture({"rm", "-rf", "--one-file-system", "--", src}, {}, o)) j.add_line("The old copy could not be deleted: " + src); }
        j.progress = 1.f; j.add_line("Done"); return 0;
    }});
}

// ---------- shelves: <data>/shelves.tsv ("S" name, a shelf; "G" name, title ID, a game on it; "H" title ID, a game hidden from the list) ----------
static std::vector<Shelf> g_shelves; static std::set<std::string> g_hidden; static bool g_shelves_read = false;   // (the UI thread's)
static std::string shelf_file() { return P.data + "/shelves.tsv"; }
static void shelf_load() {
    if (g_shelves_read) return; g_shelves_read = true; g_shelves.clear(); g_hidden.clear();
    if (!is_file(shelf_file())) { for (const char *n : {"Playing now", "Want to play", "Finished"}) g_shelves.push_back({n, {}}); return; }
    for (auto &l : split(read_file(shelf_file()), '\n')) { auto c = split(l, '\t'); if (c.size() == 2 && c[0] == "S" && !c[1].empty()) g_shelves.push_back({c[1], {}}); else if (c.size() == 3 && c[0] == "G" && title_id(c[2])) { for (auto &s : g_shelves) if (s.name == c[1]) s.games.insert(c[2]); } else if (c.size() == 2 && c[0] == "H" && title_id(c[1])) g_hidden.insert(c[1]); }
}
static void shelf_save() { std::string t; for (auto &s : g_shelves) { t += "S\t" + s.name + "\n"; for (auto &g : s.games) t += "G\t" + s.name + "\t" + g + "\n"; } for (auto &h : g_hidden) t += "H\t" + h + "\n"; write_file(shelf_file(), t); }
void shelves_reload() { g_shelves_read = false; }
const std::vector<Shelf> &shelves() { shelf_load(); return g_shelves; }
void shelf_put(const std::string &name, const std::string &tid, bool on) { shelf_load(); for (auto &s : g_shelves) if (s.name == name) { if (on) s.games.insert(tid); else s.games.erase(tid); } shelf_save(); }
bool shelf_add(std::string name) { shelf_load(); for (auto &c : name) if (c == '\t' || c == '\n') c = ' '; name = trim(name); if (name.empty() || name.size() > 60 || g_shelves.size() >= 40) return false; for (auto &s : g_shelves) if (lower(s.name) == lower(name)) return false; g_shelves.push_back({name, {}}); shelf_save(); return true; }
void shelf_remove(const std::string &name) { shelf_load(); g_shelves.erase(std::remove_if(g_shelves.begin(), g_shelves.end(), [&](const Shelf &s) { return s.name == name; }), g_shelves.end()); shelf_save(); }
bool game_hidden(const std::string &tid) { shelf_load(); return g_hidden.count(tid) > 0; }
void game_hide(const std::string &tid, bool on) { shelf_load(); if (on) g_hidden.insert(tid); else g_hidden.erase(tid); shelf_save(); }
bool library_shows(const Game &g, const std::string &what, const std::string &find) {
    const bool hid = game_hidden(g.tid); if (what == "hidden") { if (!hid) return false; } else if (hid && find.empty()) return false;   // (a search finds hidden ones too)
    if (what == "ready" && g.state != GameState::Ready) return false;
    if (what == "build" && (!g.cat || g.state == GameState::Ready)) return false;
    if (what == "favorites" && !play_record(g.tid).favorite) return false;
    if (what == "updates") { GameUpdate u = game_update(g); if (!u.any) return false; }
    if (what == "dlc" && !g.new_dlc) return false;
    if (what.rfind("shelf:", 0) == 0) { bool on = false; for (auto &s : shelves()) if (s.name == what.substr(6) && s.games.count(g.tid)) on = true; if (!on) return false; }
    if (find.empty()) return true;
    auto key = [](const std::string &s) { std::string o; for (size_t i = 0; i < s.size(); i++) { unsigned char c = (unsigned char)s[i]; if (c == 0xC3 && i + 1 < s.size()) { unsigned char d = (unsigned char)s[++i] | 0x20; o += d >= 0xA0 && d <= 0xA5 ? 'a' : d >= 0xA8 && d <= 0xAB ? 'e' : d >= 0xAC && d <= 0xAF ? 'i' : d >= 0xB2 && d <= 0xB6 ? 'o' : d >= 0xB9 && d <= 0xBC ? 'u' : d == 0xA7 ? 'c' : d == 0xB1 ? 'n' : '?'; } else if (isalnum(c) || c >= 0x80) o += (char)tolower(c); } return o; };   // Pokemon finds Pokémon
    const std::string n = key(g.name); for (auto &w : split(find, ' ')) if (std::string k = key(w); !k.empty() && n.find(k) == std::string::npos) return false;
    return true;
}

// ---------- Game settings > Delete: the player's own files of a game ----------
static std::string real_of(const std::string &p) { char *r = realpath(p.c_str(), nullptr); std::string s = r ? r : p; free(r); return s; }
static bool under(const std::string &p, const std::string &dir) { return !dir.empty() && p.size() > dir.size() + 1 && p.rfind(dir + "/", 0) == 0; }
static bool own_place(const std::string &p) {   // in the games folder or the updates & DLC folder, and not a part of a build kept there
    if (p.find("/../") != std::string::npos) return false;
    for (auto &r : build_roots()) if (under(p, r) && title_id(p.substr(r.size() + 1, p.find('/', r.size() + 1) - r.size() - 1))) return false;
    return under(p, C.get("games_dir")) || under(p, C.get("updates_dir"));
}
static std::vector<std::string> files_of(const Game &g) {
    std::vector<std::string> v; auto add = [&](const std::string &p) { if (!p.empty() && std::find(v.begin(), v.end(), p) == v.end()) v.push_back(p); };
    add(g.base); for (auto &u : g.updates) add(u.path); for (auto &d : g.dlc_files) add(d.path); for (auto &d : g.dlcs) add(d); return v;
}
OwnFiles own_files(const Game &g, const std::vector<Game> &all) {
    OwnFiles o; std::set<std::string> others, real; for (auto &x : all) if (x.tid != g.tid) for (auto &p : files_of(x)) others.insert(p);
    for (auto &p : files_of(g)) {
        struct stat st; if (!own_place(p) || lstat(p.c_str(), &st)) continue;
        if (others.count(p)) { o.shared.push_back(p); continue; }
        o.paths.push_back(p); o.size += disk_use(p); real.insert(real_of(p));
    }
    if (g.build_dir.empty() || o.paths.empty()) return o;
    const bool s2 = g.cat && g.cat->s2;   // a Switch 2 game is played from its own file or folder
    const std::string aw = s2 ? "" : read_file(g.build_dir + "/asterwake/.aw-src"), awsrc = aw.substr(0, aw.find('\n'));
    o.played = (s2 && !g.pack_dir.empty()) || is_file(g.build_dir + "/direct [" + g.tid + "]/nsp-direct.tsv") || (!g.nup.empty() && real.count(real_of(g.nup))) || (!awsrc.empty() && real.count(real_of(awsrc)));
    return o;
}
int own_files_drop(const std::vector<std::string> &paths, std::string &why) {
    int n = 0;
    for (auto &p : paths) {
        struct stat st; std::string o; errno = 0; bool ok = false;
        if (!own_place(p) || lstat(p.c_str(), &st)) { why += "\n" + basename_of(p) + (errno ? std::string(": ") + strerror(errno) : ": not in your games folder"); continue; }
        if (S_ISDIR(st.st_mode)) {   // only a dump folder as the library knows them, never another folder
            if (is_dir(p + "/base/exefs") || is_dir(p + "/base/program")) ok = run_capture({"rm", "-rf", "--one-file-system", "--", p}, {}, o) == 0 && !is_dir(p); else o = "not a game's dump folder";
        } else { ok = unlink(p.c_str()) == 0; if (!ok) o = strerror(errno); }
        if (ok) n++; else why += "\n" + basename_of(p) + ": " + (o.empty() ? "could not be deleted" : o);
    }
    return n;
}
}
