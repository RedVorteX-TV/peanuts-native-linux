// Peanuts Native for Linux — the launcher's model (core.hpp).
#include "core.hpp"
#include "extras.hpp"
#include <functional>
#include <sys/stat.h>
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <ifaddrs.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <net/if.h>
#include <fcntl.h>
#include <regex>
#include <set>
#include <signal.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

namespace pn {
Paths P; Config C; Catalog CAT; Library LIB;

static double now_s() { return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count(); }

// ---------- helpers ----------
std::string home() { const char *h = getenv("HOME"); return h && *h ? h : "/tmp"; }
bool is_file(const std::string &p) { struct stat st; return !p.empty() && stat(p.c_str(), &st) == 0 && S_ISREG(st.st_mode); }
bool is_dir(const std::string &p) { struct stat st; return !p.empty() && stat(p.c_str(), &st) == 0 && S_ISDIR(st.st_mode); }
bool mkdirs(const std::string &p) {
    if (p.empty() || is_dir(p)) return true;
    std::string parent = dirname_of(p);
    if (parent != p && !mkdirs(parent)) return false;
    return mkdir(p.c_str(), 0755) == 0 || errno == EEXIST;
}
std::string read_file(const std::string &p, size_t max) {
    FILE *f = fopen(p.c_str(), "rb"); if (!f) return "";
    std::string s; char b[65536]; size_t n;
    while (s.size() < max && (n = fread(b, 1, sizeof b, f)) > 0) s.append(b, n);
    fclose(f); return s;
}
bool write_file(const std::string &p, const std::string &s) {
    mkdirs(dirname_of(p));
    std::string tmp = p + ".tmp"; FILE *f = fopen(tmp.c_str(), "wb"); if (!f) return false;
    bool ok = fwrite(s.data(), 1, s.size(), f) == s.size(); ok = fclose(f) == 0 && ok;
    return ok && rename(tmp.c_str(), p.c_str()) == 0;
}
std::string basename_of(const std::string &p) { size_t k = p.find_last_of('/'); return k == std::string::npos ? p : p.substr(k + 1); }
std::string dirname_of(const std::string &p) { size_t k = p.find_last_of('/'); return k == std::string::npos ? "." : k == 0 ? "/" : p.substr(0, k); }
std::string lower(std::string s) { for (auto &c : s) c = (char)tolower((unsigned char)c); return s; }
std::string trim(const std::string &s) { size_t a = s.find_first_not_of(" \t\r\n"), b = s.find_last_not_of(" \t\r\n"); return a == std::string::npos ? "" : s.substr(a, b - a + 1); }
std::vector<std::string> split(const std::string &s, char c) { std::vector<std::string> v; size_t a = 0, b; while ((b = s.find(c, a)) != std::string::npos) { v.push_back(s.substr(a, b - a)); a = b + 1; } v.push_back(s.substr(a)); return v; }
std::string human_size(uint64_t b) { char t[32]; if (b >= (1ull << 30)) snprintf(t, sizeof t, "%.1f GB", b / 1073741824.0); else snprintf(t, sizeof t, "%.0f MB", b / 1048576.0); return t; }
std::string now_stamp() { time_t t = time(nullptr); struct tm tm; localtime_r(&t, &tm); char b[32]; strftime(b, sizeof b, "%Y%m%d-%H%M%S", &tm); return b; }
std::string version_display(uint32_t v) { return v ? "v" + std::to_string(v) : "base game"; }

// ---------- paths ----------
void Paths::init() {
    char exe[4096]; ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1); exe[n > 0 ? n : 0] = 0;
    const char *ad = getenv("APPDIR");
    std::string usr = ad && *ad ? std::string(ad) + "/usr" : dirname_of(dirname_of(exe));   // <usr>/bin/peanuts-native
    appdir = ad && *ad ? ad : dirname_of(usr);
    bin = usr + "/bin"; share = usr + "/share/peanuts-native"; python = usr + "/python/bin/python3"; dotnet = usr + "/lib/dotnet";
    engine_src = share + "/engine";
    const char *x = getenv("XDG_DATA_HOME"); data = (x && *x ? std::string(x) : home() + "/.local/share") + "/peanuts-native";
    x = getenv("XDG_CONFIG_HOME"); config = (x && *x ? std::string(x) : home() + "/.config") + "/peanuts-native";
    x = getenv("XDG_CACHE_HOME"); cache = (x && *x ? std::string(x) : home() + "/.cache") + "/peanuts-native";
    engine = data + "/engine"; logs = data + "/logs";
    cherry_bin = dirname_of(bin) + "/lib/cherry"; cherry_src = share + "/cherry-engine"; cherry = data + "/cherry-engine";
    version = trim(read_file(share + "/VERSION")); if (version.empty()) version = "dev";
    engine_version = trim(read_file(engine_src + "/PNL_ENGINE_VERSION"));
    mkdirs(data); mkdirs(config); mkdirs(cache); mkdirs(logs);
}

// ---------- settings ----------
void Config::load() {
    kv.clear();
    for (auto &l : split(read_file(P.config + "/settings.ini"), '\n')) {
        if (l.empty() || l[0] == '#') continue;
        size_t e = l.find('='); if (e == std::string::npos) continue;
        std::string v = l.substr(e + 1);
        for (size_t i = 0; (i = v.find("\\n", i)) != std::string::npos;) { v.replace(i, 2, "\n"); i++; }
        kv[trim(l.substr(0, e))] = v;
    }
}
void Config::save() const {
    std::string s = "# Peanuts Native settings\n";
    for (auto &p : kv) { std::string v = p.second; for (size_t i = 0; (i = v.find('\n', i)) != std::string::npos;) { v.replace(i, 1, "\\n"); i += 2; } s += p.first + "=" + v + "\n"; }
    write_file(P.config + "/settings.ini", s);
}
std::string Config::get(const std::string &k, const std::string &def) const { auto i = kv.find(k); return i == kv.end() ? def : i->second; }
bool Config::on(const std::string &k, bool def) const { auto i = kv.find(k); return i == kv.end() ? def : i->second == "1" || i->second == "true"; }
int Config::num(const std::string &k, int def) const { auto i = kv.find(k); return i == kv.end() || i->second.empty() ? def : atoi(i->second.c_str()); }
void Config::set(const std::string &k, const std::string &v) { kv[k] = v; save(); }
std::string Config::game(const std::string &tid, const std::string &k, const std::string &def) const { auto i = kv.find(tid + "." + k); return i != kv.end() ? i->second : get(k, def); }

// ---------- processes ----------
static std::vector<std::string> merged_env(const std::vector<std::string> &extra) {
    std::map<std::string, std::string> m; std::vector<std::string> order;
    for (char **e = environ; *e; e++) { std::string s = *e; size_t k = s.find('='); if (k == std::string::npos) continue; std::string key = s.substr(0, k); if (!m.count(key)) order.push_back(key); m[key] = s; }
    for (auto &s : extra) { size_t k = s.find('='); if (k == std::string::npos) continue; std::string key = s.substr(0, k); if (!m.count(key)) order.push_back(key); m[key] = s; }
    std::vector<std::string> out; for (auto &k : order) out.push_back(m[k]); return out;
}
pid_t spawn(const std::vector<std::string> &argv, const std::vector<std::string> &env, int out_fd, bool own_group, bool errors) {
    std::vector<std::string> envs = merged_env(env);
    std::vector<char *> a, e; for (auto &s : argv) a.push_back((char *)s.c_str()); a.push_back(nullptr);
    for (auto &s : envs) e.push_back((char *)s.c_str()); e.push_back(nullptr);
    std::string path; for (auto &s : envs) if (s.rfind("PATH=", 0) == 0) path = s.substr(5);
    pid_t pid = fork();
    if (pid == 0) {
        if (own_group) setpgid(0, 0);
        int dn = open("/dev/null", O_RDWR); dup2(dn, 0);
        int o = out_fd >= 0 ? out_fd : dn; dup2(o, 1); dup2(errors ? o : dn, 2);
        for (int fd = 3; fd < 1024; fd++) close(fd);
        signal(SIGPIPE, SIG_DFL); signal(SIGCHLD, SIG_DFL);
        if (argv[0].find('/') != std::string::npos) execve(a[0], a.data(), e.data());
        else for (auto &d : split(path, ':')) { std::string p = (d.empty() ? "." : d) + "/" + argv[0]; execve(p.c_str(), a.data(), e.data()); }
        _exit(127);
    }
    return pid;
}
int run_capture(const std::vector<std::string> &argv, const std::vector<std::string> &env, std::string &out, bool errors) {
    int p[2]; if (pipe2(p, O_CLOEXEC)) return -1;
    pid_t pid = spawn(argv, env, p[1], false, errors); close(p[1]);
    out.clear(); char b[8192]; ssize_t n; while ((n = read(p[0], b, sizeof b)) > 0) out.append(b, (size_t)n); close(p[0]);
    if (pid < 0) return -1;
    int st = 0; while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
    return WIFEXITED(st) ? WEXITSTATUS(st) : 128 + (WIFSIGNALED(st) ? WTERMSIG(st) : 0);
}

void Job::add_line(const std::string &l0) {
    std::string l = l0; while (!l.empty() && (l.back() == '\r' || l.back() == '\n')) l.pop_back();
    std::lock_guard<std::mutex> g(mu);
    lines.push_back(l); while (lines.size() > 400) lines.pop_front();
    if (l.find("[RED]") != std::string::npos || l.rfind("error:", 0) == 0) { errors.push_back(l); if (errors.size() > 40) errors.erase(errors.begin()); }
}
void Job::cancel() {
    cancelled = true; pid_t p = pid;
    if (p > 0) { kill(-p, SIGTERM); kill(p, SIGTERM); std::thread([p] { sleep(4); kill(-p, SIGKILL); kill(p, SIGKILL); }).detach(); }
}
static std::weak_ptr<Job> g_mem_job; static std::mutex g_mem_job_mu;   // the last game build started (mem_guard)
std::shared_ptr<Job> start_job(const std::string &title, const std::string &log_path, std::vector<Step> steps) {
    auto j = std::make_shared<Job>(); if (title.rfind("Building ", 0) == 0 || title.rfind("Trying ", 0) == 0) { std::lock_guard<std::mutex> l(g_mem_job_mu); g_mem_job = j; }
    j->title = title; j->log_path = log_path; j->running = true; j->started = now_s();
    std::thread([j, steps] {
        int rc = 0;
        for (auto &s : steps) { if (j->cancelled) { rc = 130; break; } rc = s(*j); if (rc) break; }
        if (j->cancelled && !rc) rc = 130;
        j->rc = rc; j->ended = now_s(); j->running = false; j->done = true;
    }).detach();
    return j;
}
// ---------- memory ----------
// Kirby's Return to Dream Land Deluxe, log fc37f958 (2026-12-23): the game started with about 1 GB less memory free than the runs before, all of it and all of the swap
// went, and the whole handheld froze. So the log now says at the start what memory is free and which programs hold the most, and a game that is about to take the last
// of it is ended while the system still answers
#ifndef MEMINFO
#define MEMINFO "/proc/meminfo"   // (a test gives its own)
#endif
static bool mem_free(long &avail, long &swap) {   // MiB
    char b[8192]; int fd = open(MEMINFO, O_RDONLY | O_CLOEXEC); if (fd < 0) return false;
    ssize_t n = read(fd, b, sizeof b - 1); close(fd); if (n <= 0) return false; b[n] = 0;
    const char *a = strstr(b, "MemAvailable:"), *s = strstr(b, "SwapFree:"); if (!a) return false;
    avail = strtol(a + 13, nullptr, 10) >> 10; swap = s ? strtol(s + 9, nullptr, 10) >> 10 : 0; return true;
}
static std::string mem_users(size_t most) {   // the programs that hold the most memory, copies of one together: "steamwebhelper 1.2 GB (9), ..."
    std::map<std::string, std::pair<long, int>> by; DIR *d = opendir("/proc"); if (!d) return "";
    while (dirent *e = readdir(d)) {
        if (!isdigit((unsigned char)e->d_name[0])) continue;
        FILE *f = fopen((std::string("/proc/") + e->d_name + "/status").c_str(), "re"); if (!f) continue;
        char l[256]; std::string name; long kb = 0;   // anonymous and shared memory and what is swapped out; not RssFile, which the system takes back by itself
        while (fgets(l, sizeof l, f)) {
            if (!strncmp(l, "Name:", 5)) name = trim(l + 5);
            else if (!strncmp(l, "RssAnon:", 8) || !strncmp(l, "RssShmem:", 9) || !strncmp(l, "VmSwap:", 7)) kb += strtol(strchr(l, ':') + 1, nullptr, 10);
        }
        fclose(f); if (kb > 0) { auto &v = by[name]; v.first += kb; v.second++; }
    }
    closedir(d);
    std::vector<std::pair<std::string, std::pair<long, int>>> v(by.begin(), by.end()); std::sort(v.begin(), v.end(), [](auto &a, auto &b) { return a.second.first > b.second.first; });
    std::string o; char t[64];
    for (size_t i = 0; i < v.size() && i < most; i++) {
        if (v[i].second.first < 50 << 10) break;
        snprintf(t, sizeof t, " %.1f GB", v[i].second.first / 1048576.0); o += (i ? ", " : "") + v[i].first + t; if (v[i].second.second > 1) o += " (" + std::to_string(v[i].second.second) + ")"; }
    return o;
}
// Programs beside a game that can hold a lot of memory and that lose nothing much by closing (a browser opens its tabs again), by their names as /proc cuts them (15 letters);
// first the program itself, after the first nullptr the names of its helpers
struct Prog { const char *title; const char *names[16]; int own; };   // own: how many of the names are the program itself
static const Prog PROGS[] = {
    {"the web browser", {"firefox", "firefox-bin", "librewolf", "chrome", "chromium", "brave", "vivaldi-bin", "msedge", "opera", "zen", "Isolated Web Co", "Web Content", "WebExtensions", "Privileged Cont", nullptr}, 10},
    {"Discord", {"vesktop.bin", "vesktop", "Discord", "discord", "legcord", nullptr}, 5},
    {"Spotify", {"spotify", nullptr}, 1},
    {"the performance overlay (MangoHud)", {"mangoapp", nullptr}, 1},
};
// Before a game starts: "" when there is memory enough, else which programs the player can close hold a lot of it. Splatoon Raiders, log db1d337b (2026-12-23): 3.8 GB free at the
// start with a browser and Discord open beside it: a frame rate that swapping held down, and six minutes later nothing was left
static std::string mem_warning(long avail_mb, bool s2, const std::function<long(const char *const *)> &held_kb) {
    if (avail_mb <= 0 || avail_mb >= (s2 ? 5500 : 3000)) return "";
    std::string o; long sum = 0; bool overlay = false; char t[32];
    for (auto &p : PROGS) {
        long kb = held_kb(p.names); if (kb < 300 << 10) continue;
        snprintf(t, sizeof t, ": %.1f GB", kb / 1048576.0); o += "    " + std::string(p.title) + t + "\n"; sum += kb; overlay |= !strcmp(p.names[0], "mangoapp");
    }
    if (sum < 600 << 10) return "";
    snprintf(t, sizeof t, "%.1f GB", avail_mb / 1024.0);
    return "Only " + std::string(t) + " of memory is free, and these hold a lot of it:\n\n" + o + "\nClose them first: with too little memory a game runs slowly, can show broken text and pictures, and may be closed after a while." +
           (overlay ? " The performance overlay gives its memory back when the handheld is restarted." : "");
}
static long held_kb(const char *const *names) {
    long sum = 0; DIR *d = opendir("/proc"); if (!d) return 0;
    while (dirent *e = readdir(d)) {
        if (!isdigit((unsigned char)e->d_name[0])) continue;
        FILE *f = fopen((std::string("/proc/") + e->d_name + "/status").c_str(), "re"); if (!f) continue;
        char l[256]; bool ours = false;
        while (fgets(l, sizeof l, f)) {
            if (!strncmp(l, "Name:", 5)) { std::string n = trim(l + 5); for (auto p = names; *p; p++) if (n == *p) ours = true; if (!ours) break; }
            else if (!strncmp(l, "RssAnon:", 8) || !strncmp(l, "RssShmem:", 9) || !strncmp(l, "VmSwap:", 7)) sum += strtol(strchr(l, ':') + 1, nullptr, 10);
        }
        fclose(f);
    }
    closedir(d); return sum;
}
std::string play_memory_warning(const Game &g) { long a = 0, s = 0; return mem_free(a, s) ? mem_warning(a, g.cat && g.cat->s2, held_kb) : ""; }
static std::atomic<pid_t> g_mem_pid{-1}; static std::mutex g_mem_mu; static std::string g_mem_note;
std::string play_memory_note() { std::lock_guard<std::mutex> l(g_mem_mu); return g_mem_note; }
static void mem_log(const std::string &path, const std::string &line) {
    int fd = open(path.c_str(), O_WRONLY | O_APPEND | O_CLOEXEC); if (fd < 0) return; std::string t = "[launcher] " + line + "\n"; if (write(fd, t.data(), t.size()) < 0) {} close(fd); }
// The last of the memory: under 250 MB left and under 350 with the swap. A run of the same game that went well had 513 and 1274
bool mem_gone(long avail, long swap) { return avail < 250 && avail + swap < 350; }
// Whether the system may move the GPU's own memory out to swap (the msm driver's enable_eviction): Asterwake's notes suspect it of pictures that come back broken once memory is short
static std::string gpu_memory_status();   // (below)
static std::string log_env_line(const std::string &e);
static std::string gpu_swap() { std::string v = gpu_memory_status(); return "; the GPU's memory can go to swap: " + (!v.empty() ? v : !is_file("/etc/peanuts-native/pn-gpu-memory") ? "not known, the setup for it was not done" : gpu_memory_helper_installed() ? "this driver does not say" : "not known, its helper may not be run without a password"); }
std::string notice_path() { return P.cache + "/game-notice"; }   // PNL_NOTICE: a line written here shows over the game (runtime/src/pnl_menu.c)
static std::string mem_start() { long a = 0, s = 0; if (!mem_free(a, s)) return ""; return "memory at the start: " + std::to_string(a) + " MiB available, " + std::to_string(s) + " MiB of swap free; the most is held by " + mem_users(8) + gpu_swap(); }
// ---- when memory runs short in a game ----
// First what runs beside the game gives way, so that the player's progress is not lost: the programs of PROGS are asked to close (SIGTERM, as their own Quit; never killed), then a
// build this launcher runs is stopped, then the GPU's memory may go to swap after all, then the player is told to save. Should the last of the memory go at once, the game stands
// still while that is done and goes on after. Only when nothing helps is it ended, before the whole system freezes. Settings › Free memory for the game (mem_rescue): off, nothing is closed
static std::atomic<bool> g_mem_tight{false};   // no new shader builds beside the game just now
static std::string proc_name(int pid, int *parent = nullptr) {
    FILE *f = fopen(("/proc/" + std::to_string(pid) + "/status").c_str(), "re"); if (!f) return ""; char l[256]; std::string n;
    while (fgets(l, sizeof l, f)) { if (!strncmp(l, "Name:", 5)) n = trim(l + 5); else if (!strncmp(l, "PPid:", 5)) { if (parent) *parent = atoi(l + 5); break; } }
    fclose(f); return n;
}
static void set_oom(int pid, const char *v) { int fd = open(("/proc/" + std::to_string(pid) + "/oom_score_adj").c_str(), O_WRONLY | O_CLOEXEC); if (fd >= 0) { if (write(fd, v, strlen(v)) < 0) {} close(fd); } }
static void each_of(const Prog &p, bool own_only, const std::function<void(int)> &f) {   // the player's processes of a program; own_only: the first of each, not those it started
    auto has = [&](const std::string &n, int most) { for (int i = 0; i < most && p.names[i]; i++) if (n == p.names[i]) return true; return false; };
    std::vector<int> v; DIR *d = opendir("/proc"); if (!d) return;
    while (dirent *e = readdir(d)) {
        int pid = atoi(e->d_name), up = 0; struct stat st; if (pid <= 1 || stat((std::string("/proc/") + e->d_name).c_str(), &st) || st.st_uid != getuid()) continue;
        std::string n = proc_name(pid, &up); if (!has(n, own_only ? p.own : 16) || (own_only && up > 1 && has(proc_name(up), p.own))) continue;
        v.push_back(pid);
    }
    closedir(d); for (int pid : v) f(pid);
}
static std::string close_beside() {   // asks them to close; which: "the web browser and Discord"
    std::vector<std::string> t; if (C.get("mem_rescue", "1") != "1") return "";
    for (auto &p : PROGS) { if (held_kb(p.names) < 200 << 10) continue; int n = 0; each_of(p, true, [&](int pid) { if (!kill(pid, SIGTERM)) n++; }); if (n) t.push_back(p.title); }
    std::string o; for (size_t i = 0; i < t.size(); i++) o += (i ? i + 1 == t.size() ? " and " : ", " : "") + t[i]; return o;
}
static bool stop_build() {
    if (C.get("mem_rescue", "1") != "1") return false; std::shared_ptr<Job> j; { std::lock_guard<std::mutex> l(g_mem_job_mu); j = g_mem_job.lock(); }
    if (!j || !j->running || j->cancelled) return false; j->cancel(); return true;
}
static void notice(const std::string &t) { std::string p = notice_path(); write_file(p + ".new", t + "\n"); rename((p + ".new").c_str(), p.c_str()); }
static void gpu_memory_give();   // (below)
static void mem_guard(pid_t pid, const std::string &log) {
    { std::lock_guard<std::mutex> l(g_mem_mu); g_mem_note.clear(); }
    g_mem_pid = pid; g_mem_tight = false;
    // should the kernel have to end a program: those beside the game first, then the game, not the desktop
    set_oom(pid, "300"); if (C.get("mem_rescue", "1") == "1") for (auto &p : PROGS) each_of(p, false, [](int q) { set_oom(q, "1000"); });
    std::thread([pid, log] {
        int low = 0, tight = 0, step = 0; long a = 0, s = 0; double said = 0, next = 0, paused = -1000, warned = -1000; const char *off = getenv("PNL_MEMORY_GUARD"); const bool on = !(off && !strcmp(off, "0"));
        auto left = [&] { return std::to_string(a) + " MiB available, " + std::to_string(s) + " MiB of swap free"; };
        while (g_mem_pid == pid) {
            usleep(300000); if (!mem_free(a, s)) continue; const double now = now_s();
            if (a + s < 900 && now - said > 60) { said = now; mem_log(log, "memory is low: " + left()); }
            if (!on || g_mem_pid != pid) continue;
            tight = a + s < 1400 || a < 300 ? tight + 1 : 0; g_mem_tight = tight > 0;
            if (a + s > 2200 && a > 700) step = 0;
            if (tight >= 3 && now >= next && step < 3) {   // one thing at a time, and time for it to show
                next = now + 6; std::string had = left();
                if (step == 0) { step = 1; std::string who = close_beside(); if (!who.empty()) { mem_log(log, "memory is short (" + had + "): asked " + who + " to close"); notice("Memory ran low: closed " + who + " to keep the game running"); continue; } }
                if (step == 1) { step = 2; if (stop_build()) { mem_log(log, "memory is short (" + had + "): stopped the build beside the game"); notice("Memory ran low: stopped the build to keep the game running"); continue; } }
                if (step == 2) { step = 3; if (s > 200) { mem_log(log, "memory is short (" + had + "): the GPU's memory may go to swap from here on"); gpu_memory_give(); continue; } }
            }
            if (step == 3 && tight >= 3 && a + s < 900 && now >= next && now - warned > 120) { warned = now; mem_log(log, "told the player to save"); notice("Memory is almost full: save your game now"); }
            low = mem_gone(a, s) ? low + 1 : 0;
            if (low < 2 || g_mem_pid != pid) continue;
            if (now - paused > 60) {   // gone all at once: the game stands still while room is made
                paused = now; kill(-pid, SIGSTOP); std::string who = close_beside(); const bool b = stop_build();
                if (!who.empty() || b) {
                    mem_log(log, "the memory is nearly gone (" + left() + "): the game waits while " + (who.empty() ? "" : who + (b ? " and " : "")) + (b ? "the build" : "") + " closes");
                    while (g_mem_pid == pid && now_s() - now < 8 && (!mem_free(a, s) || a + s < 900 || a < 350)) usleep(200000);
                }
                kill(-pid, SIGCONT);
                if (!mem_gone(a, s)) { char t[16]; snprintf(t, sizeof t, "%.1f", now_s() - now); mem_log(log, std::string("the game goes on after ") + t + " s: " + left()); notice("Memory ran out for a moment: closed " + (who.empty() ? "the build" : who) + ". Save your game soon"); low = 0; continue; }
            }
            if (g_mem_pid != pid) continue;
            std::string who = mem_users(6);   // read before the game ends, which is quick: a few hundred small files that are not on the disk
            { std::lock_guard<std::mutex> l(g_mem_mu); g_mem_note = who.empty() ? "?" : who; }
            kill(-pid, SIGKILL); kill(pid, SIGKILL);   // still this game: only play_poll, on another thread, reaps it, after which g_mem_pid is -1
            mem_log(log, "[RED] the game was ended before the system froze: " + std::to_string(a) + " MiB of memory available, " + std::to_string(s) + " MiB of swap free; the most was held by " + who + " (PNL_MEMORY_GUARD=0: off)");
            return;
        }
    }).detach();
}

int job_run(Job &j, const std::vector<std::string> &argv, const std::vector<std::string> &env, std::function<void(Job &, const std::string &)> on_line) {
    int p[2]; if (pipe2(p, O_CLOEXEC)) return -1;
    FILE *log = j.log_path.empty() ? nullptr : fopen(j.log_path.c_str(), "ab");
    if (log) { fprintf(log, "+"); for (auto &a : argv) fprintf(log, " %s", a.c_str()); fprintf(log, "\n"); fflush(log); }
    pid_t pid = spawn(argv, env, p[1], true); close(p[1]);
    j.pid = pid;
    std::string buf; char b[4096]; ssize_t n;
    while ((n = read(p[0], b, sizeof b)) > 0) {
        if (log) { fwrite(b, 1, (size_t)n, log); fflush(log); }
        buf.append(b, (size_t)n);
        size_t k;
        while ((k = buf.find_first_of("\n\r")) != std::string::npos) {
            std::string line = buf.substr(0, k); buf.erase(0, k + 1);
            if (line.empty()) continue;
            j.add_line(line); if (on_line) on_line(j, line);
        }
    }
    if (!buf.empty()) { j.add_line(buf); if (on_line) on_line(j, buf); }
    close(p[0]);
    int st = 0; if (pid > 0) while (waitpid(pid, &st, 0) < 0 && errno == EINTR) {}
    j.pid = -1;
    int rc = pid < 0 ? 127 : WIFEXITED(st) ? WEXITSTATUS(st) : 128 + (WIFSIGNALED(st) ? WTERMSIG(st) : 0);
    if (log) { fprintf(log, "(exit code %d)\n", rc); fclose(log); }
    return rc;
}

// ---------- catalog ----------
void Catalog::load(const std::string &path) {
    by_tid.clear();
    for (auto &l : split(read_file(path), '\n')) {
        if (l.empty() || l[0] == '#') continue;
        auto c = split(l, '\t'); if (c.size() < 4) continue;
        CatalogEntry e; e.tid = c[0]; e.name = c[1]; e.companion = c[3] == "1"; e.unlisted = c.size() > 4 && trim(c[4]) == "1";
        for (auto &b : split(c[2], ',')) { size_t k = b.find('='); if (k == std::string::npos) continue; e.builds.push_back({b.substr(0, k), (uint32_t)strtoul(b.c_str() + k + 1, nullptr, 10)}); }
        by_tid[e.tid] = e;
    }
}
const CatalogEntry *Catalog::find(const std::string &tid) const { std::lock_guard<std::mutex> l(mu); auto i = by_tid.find(tid); return i == by_tid.end() ? nullptr : &i->second; }
std::string provisional_dir() { return P.data + "/game-profiles"; }
void Catalog::load_extra(const std::string &dir) {
    DIR *d = opendir(dir.c_str()); if (!d) return;
    while (dirent *e = readdir(d)) {
        std::string tid = e->d_name; if (tid.size() != 16 || tid.find('.') != std::string::npos) continue;
        std::string tsv = read_file(dir + "/" + tid + "/game.tsv"); if (tsv.empty()) continue;
        CatalogEntry ce; ce.tid = tid; ce.provisional = true;
        for (auto &l : split(tsv, '\n')) {
            auto c = split(l, '\t');
            if (c.size() >= 2 && c[0] == "name") ce.name = c[1];
            if (c.size() >= 3 && c[0] == "build" && c[1].size() > 1 && c[1][0] == 'v') {
                uint32_t v = (uint32_t)strtoul(c[1].c_str() + 1, nullptr, 10);
                ce.builds.push_back({c[2] == "?" || c[2].empty() ? c[1] : c[2], v});
            }
        }
        if (ce.name.empty()) ce.name = tid;
        std::lock_guard<std::mutex> l(mu);
        if (!by_tid.count(tid)) by_tid[tid] = ce;
    }
    closedir(d);
}
// Switch 2 games: each title ID this release has an engine program for, named by its Cherry Native profile (name and build rows, as load_extra reads them)
void Catalog::load_s2() {
    DIR *d = opendir(P.cherry_bin.c_str()); if (!d) return;
    while (dirent *e = readdir(d)) {
        std::string n = e->d_name; if (n.rfind("nxhost_", 0) != 0) continue;
        std::string tid = n.substr(7); if (tid.size() != 16 || tid.rfind("04", 0) != 0) continue;   // (Switch 1 hosts and nxhost_generic: the opt-in engine's, aw_host)
        for (auto &c : tid) c = (char)toupper((unsigned char)c);
        CatalogEntry ce; ce.tid = tid; ce.s2 = true;
        for (auto &l : split(read_file(P.cherry_src + "/dm/games/" + n.substr(7) + "/game.tsv"), '\n')) {
            auto c = split(l, '\t');
            if (c.size() >= 2 && c[0] == "name") ce.name = trim(c[1]);
            if (c.size() >= 3 && c[0] == "build" && c[1].size() > 1 && c[1][0] == 'v') ce.builds.push_back({c[2].empty() ? c[1] : c[2], (uint32_t)strtoul(c[1].c_str() + 1, nullptr, 10)});
        }
        if (ce.name.empty()) ce.name = tid;
        std::lock_guard<std::mutex> l(mu); by_tid[tid] = ce;
    }
    closedir(d);
}
std::string Game::supported_versions() const {
    if (!cat) return "";
    std::string s; for (auto &b : cat->builds) { if (!s.empty()) s += ", "; s += b.first; }
    return s;
}

// ---------- tools ----------
std::vector<std::string> tool_env() {
    std::string path = P.bin + ":" + P.dotnet + ":" + (getenv("PATH") ? getenv("PATH") : "/usr/bin:/bin");
    return {"PATH=" + path, "NX_IMPORTER=" + P.bin + "/nximport_cli", "NX_KEYS=" + C.get("keys"), "DOTNET_ROOT=" + P.dotnet,
            "DOTNET_SYSTEM_GLOBALIZATION_INVARIANT=1", "DOTNET_CLI_TELEMETRY_OPTOUT=1", "DOTNET_NOLOGO=1", "DOTNET_gcServer=0",
            "PYTHONUNBUFFERED=1", "PYTHONUTF8=1", "PYTHONDONTWRITEBYTECODE=1", "PYTHONNOUSERSITE=1",
            "DM_PACKER_COMMIT=" + trim(read_file(P.engine + "/PNL_UPSTREAM_COMMIT")),
            "DM_GAMES_DIR=" + provisional_dir(),   // experimental profiles (Try it anyway), searched after the engine's dm/games   // pack.tsv's packer row (no git in the engine copy)
            "PNL_JAVA=" + dirname_of(P.bin) + "/lib/jre/bin/java", "PNL_MODPORT_JAR=" + P.share + "/modport.jar"};   // mod ports (pnl_tool.py import-mod)   // pack.tsv's packer row (no git in the engine copy)
}
// Game settings > Frame rate limit, for any game on either engine: the host's frame limit, in the profile's place. The later line wins
static void fps_cap_env(const Game &g, std::vector<std::string> &env) { int r = atoi(C.game(g.tid, "fps_cap", "0").c_str()); if (r >= 20 && r <= 60) env.push_back("DM_FPS_LIMIT=" + std::to_string(r)); }
bool fps_limit_of(const Game &g) {   // (its game.tsv's "fps_limit <rate>", as pnl_tool.py launch reads it; asked on every frame of the page, so kept)
    static std::string tid, pack; static bool yes = false; static std::mutex mu; std::lock_guard<std::mutex> l(mu);
    if (tid == g.tid && pack == g.pack_dir) return yes;
    std::string t = read_file(P.engine + "/dm/games/" + g.tid + "/game.tsv"); if (t.empty()) t = read_file(g.pack_dir + "/game.tsv");
    t = "\n" + t; size_t p = t.find("\nfps_limit\t"); tid = g.tid; pack = g.pack_dir;
    return yes = (p != std::string::npos && atoi(t.c_str() + p + 11) > 0) || (aw_mode(g) && t.find("\nfps_decouple\tsead") != std::string::npos);   // (or its speed follows the rate)
}
// Game settings > 60 fps patch, turned on: the patch of FPSLocker's collection for this build, fetched. "ok"; "own": the game's profile has a 60 fps unlock already;
// "none": no patch for this version; "error" (why)
std::string fps_patch_get(const Game &g, std::string &why) {
    if (g.pack_dir.empty()) { why = "Build the game first."; return "error"; }
    std::string out, st; run_capture({P.python, P.engine + "/pnl_tool.py", "fps-patch", g.pack_dir, g.tid, P.data}, tool_env(), out);
    for (auto &l : split(out, '\n')) { if (l.rfind("state=", 0) == 0) st = trim(l.substr(6)); if (l.rfind("why=", 0) == 0) why = trim(l.substr(4)); }
    if (st.empty()) { st = "error"; why = trim(out).substr(0, 300); }
    return st;
}
bool keys_ok() { std::string k = C.get("keys"); return is_file(k) && read_file(k, 1 << 16).find("header_key") != std::string::npos; }
bool tools_ok(std::string *why) {
    struct { const char *what; std::string path; } need[] = {{"the game player", P.bin + "/peanuts-run"}, {"the importer", P.bin + "/nximport_cli"},
        {"Python", P.python}, {".NET", P.dotnet + "/dotnet"}, {"spirv-val", P.bin + "/spirv-val"}};
    for (auto &n : need) if (!is_file(n.path)) { if (why) *why = std::string(n.what) + " is missing (" + n.path + ")"; return false; }
    return true;
}
// The Switch 2 packer runs from a writable copy of the AppImage's (its tools write beside themselves); copied again when the AppImage brings another Cherry commit
bool cherry_ok(std::string *why) {
    std::string want = trim(read_file(P.cherry_src + "/CHERRY_COMMIT"));
    if (want.empty()) { if (why) *why = "this release has no Switch 2 engine"; return false; }
    // copied again for another engine commit, or another release of this launcher (a release can change what the copy holds with the same commit)
    if (trim(read_file(P.cherry + "/CHERRY_COMMIT")) != want || trim(read_file(P.cherry + "/.pnl-release")) != P.version || !is_file(P.cherry + "/scripts/pack_android.py")) {
        std::string o;
        int rc = run_capture({"sh", "-c", "rm -rf \"$2.part\" && cp -a \"$1\" \"$2.part\" && chmod -R u+w \"$2.part\" && rm -rf \"$2\" && mv \"$2.part\" \"$2\"", "sh", P.cherry_src, P.cherry}, {}, o);
        if (rc) { if (why) *why = "Asterwake's packer could not be copied: " + trim(o); return false; }
        write_file(P.cherry + "/.pnl-release", P.version + "\n");
    }
    // the shader translator: the portable dlls under the bundled .NET runtime (Cherry's linux/tools/linux-pack.sh writes the same wrapper; written at each
    // build, as the AppImage's mount folder changes from run to run)
    // beside the dlls (as linux-pack.sh puts it): vk_android_build.py checks the translator's dlls in the folder of the XLATE it is given (dmsh_chain.XLATE_DIR)
    std::string xb = P.cherry + "/dm/gfx/tools/dmsh_xlate_bin";
    write_file(xb + "/dmsh_xlate-linux", "#!/bin/sh\nexec \"" + P.dotnet + "/dotnet\" \"" + xb + "/dmsh_xlate.dll\" \"$@\"\n");
    chmod((xb + "/dmsh_xlate-linux").c_str(), 0755);
    return true;
}
bool engine_ok() {
    bool ok = !P.engine_version.empty() && trim(read_file(P.engine + "/PNL_ENGINE_VERSION")) == P.engine_version && is_file(P.engine + "/peanuts/scripts/peanuts_build.py");
    // The copy's content (PNL_ENGINE_STAMP: the upstream commit and the port's edits) can change while the build identity stays: then it is copied again
    // (the Prepare step, a minute), and games built before stay ready
    std::string stamp = trim(read_file(P.engine_src + "/PNL_ENGINE_STAMP"));
    if (ok && !stamp.empty() && trim(read_file(P.engine + "/PNL_ENGINE_STAMP")) != stamp) ok = false;
    // The launcher's helper is not part of the build engine's identity: a newer release brings a newer one without a rebuild of the games
    // and so are the files PNL_ENGINE_SYNC lists (fixes that need no rebuild of games already built, e.g. a game's patches for an update it gained)
    if (ok) {
        std::vector<std::string> files = {"pnl_tool.py", "pnl_fps.py", "pnl_kits.py", "pnl_mods.py"};
        for (auto &l : split(read_file(P.engine_src + "/PNL_ENGINE_SYNC"), '\n')) { std::string f = trim(l); if (!f.empty() && f[0] != '#' && f.find("..") == std::string::npos) files.push_back(f); }
        for (auto &f : files) { std::string mine = read_file(P.engine_src + "/" + f, 16 << 20); if (!mine.empty() && read_file(P.engine + "/" + f, 16 << 20) != mine) write_file(P.engine + "/" + f, mine); }
    }
    return ok;
}
std::shared_ptr<Job> prepare_engine_job() {
    return start_job("Preparing the build engine", P.logs + "/engine.log", {
        [](Job &j) { j.set_phase("Copying the build tools (one time, about a minute)"); std::string tmp = P.engine + ".new";
                     return job_run(j, {"sh", "-c", "rm -rf \"$1\" && cp -a \"$2\" \"$1\"", "sh", tmp, P.engine_src}, {}); },
        [](Job &j) { j.set_phase("Finishing");   // the prebuilt importer, Oodle worker and Python modules are newer than their sources (peanuts_build.py rebuilds older ones)
                     std::string tmp = P.engine + ".new";
                     return job_run(j, {"sh", "-c", "find \"$1/peanuts/.build\" -type f -exec touch {} + 2>/dev/null; rm -rf \"$2.old\"; [ ! -e \"$2\" ] || mv \"$2\" \"$2.old\"; mv \"$1\" \"$2\" && rm -rf \"$2.old\"",
                                        "sh", tmp, P.engine}, {}); },
        [](Job &j) { j.set_phase("Fonts"); mkdirs(P.data + "/fonts");   // the shared-font stand-ins (GameFonts.java): the host serves them unless firmware fonts are set
                     clocks_installer_path();   // the max-clocks installer beside the data, for a terminal (README)
                     return job_run(j, {"sh", "-c", "cp -f \"$1\"/standard.ttf \"$1\"/nintendo_ext.ttf \"$2\"/ 2>/dev/null; true", "sh", P.share + "/fonts", P.data + "/fonts"}, {}); },
    });
}
std::shared_ptr<Job> extract_fonts_job(const std::string &firmware) {
    std::string out = P.data + "/firmware/fonts";
    return start_job("Reading the firmware", P.logs + "/firmware.log", {
        [firmware, out](Job &j) { j.set_phase("Taking the console's fonts from your firmware"); mkdirs(out);
            return job_run(j, {P.bin + "/nximport_cli", "--keys", C.get("keys"), "fonts", firmware, out}, tool_env()); },
    });
}
std::vector<std::string> detect_keys() {
    std::string h = home();
    std::vector<std::string> c = {h + "/.switch/prod.keys", h + "/.local/share/eden/keys/prod.keys", h + "/.local/share/citron/keys/prod.keys",
        h + "/.local/share/yuzu/keys/prod.keys", h + "/.local/share/suyu/keys/prod.keys", h + "/.local/share/sudachi/keys/prod.keys",
        h + "/.config/Ryujinx/system/prod.keys", h + "/.var/app/io.github.ryubing.Ryujinx/config/Ryujinx/system/prod.keys",
        h + "/Emulation/bios/switch/prod.keys", h + "/Emulation/bios/yuzu/prod.keys", h + "/Emulation/bios/eden/keys/prod.keys",
        h + "/.var/app/dev.eden_emu.eden/data/eden/keys/prod.keys", h + "/Documents/prod.keys", h + "/Downloads/prod.keys"};
    std::vector<std::string> out; for (auto &p : c) if (is_file(p)) out.push_back(p); return out;
}

// ---------- the library ----------
std::string ui_theme() { std::string t = C.get("theme", "galaxy"); return t == "peanuts" || t == "steam" ? t : "galaxy"; }
int ui_accent() {
    static std::string mode; static int rgb = -1;
    std::string m = ui_theme();
    if (m == mode) return rgb;
    mode = m; rgb = m == "galaxy" ? 0xa78bfa : -1;
    if (m == "steam") {
        std::string out; run_capture({P.python, P.engine_src + "/pnl_tool.py", "steam-accent"}, tool_env(), out);
        // The helper's stderr shares the pipe: started from Steam, its LD_PRELOAD (the overlay) makes ld.so print errors before the colour, so read the last line
        std::string last; for (auto &l : split(out, '\n')) if (!trim(l).empty()) last = trim(l);
        rgb = last.size() == 7 && last[0] == '#' && strspn(last.c_str() + 1, "0123456789abcdefABCDEF") == 6 ? (int)strtoul(last.c_str() + 1, nullptr, 16) : 0x1a9fff;
    }
    return rgb;
}

std::string builds_root() { std::string b = C.get("builds_dir"); return b.empty() ? P.data + "/builds" : b; }
// Asterwake's engine for a game: the program for it, its own (a Switch 2 game's, or a Switch 1 game whose profile it has: ci/s2_games.txt) else the shared host,
// nxhost_generic, which runs the profile the packer generates from the game's own files (pack_android.py with DM_GAMES_DIR); "" when this release has neither
std::string aw_host(const std::string &tid) {
    std::string own = P.cherry_bin + "/nxhost_" + tid, gen = P.cherry_bin + "/nxhost_generic";
    return is_file(own) ? own : is_file(gen) ? gen : "";
}
// The render sizes a game's Asterwake profile names (game.tsv graphics_scale rows: <size> <scale> <console|handheld>), as its Android launcher's Game resolution offers them.
// One size for each scale and mode, the largest: a smaller one needs a size gate that only its Android host has
std::vector<AwRes> aw_resolutions(const std::string &tid) {
    std::vector<AwRes> v; if (basename_of(aw_host(tid)) == "nxhost_generic") return v;
    for (auto &l : split(read_file(P.cherry_src + "/dm/games/" + tid + "/game.tsv"), '\n')) {
        auto c = split(l, '\t'); if (c.size() < 4 || c[0] != "graphics_scale") continue;
        unsigned w = 0, h = 0; int sc = atoi(c[2].c_str()); bool hh = trim(c[3]) == "handheld";
        if (sscanf(c[1].c_str(), "%ux%u", &w, &h) != 2 || !w || !h || sc < 0 || sc > 2) continue;
        bool dup = false; for (auto &r : v) if (r.scale == sc && r.handheld == hh) { dup = true; if (w > r.w) { r.w = w; r.size = trim(c[1]); } }
        if (!dup) v.push_back({trim(c[1]), w, sc, hh});
    }
    return v;
}
static bool aw_generic(const std::string &tid) { return basename_of(aw_host(tid)) == "nxhost_generic"; }
// Played with Asterwake: a Switch 2 game always, any other game when its Game settings' engine is Asterwake
bool aw_mode(const Game &g) {
    if (g.cat && g.cat->s2) return true;
    return C.game(g.tid, "engine", "peanuts") == "asterwake" && !aw_host(g.tid).empty();
}
// Where an Asterwake build of a game goes: a Switch 2 game's build folder (as before), else a folder of its own beside the Peanuts build, which stays as it was
static std::string aw_dir(const Game &g) { return g.cat && g.cat->s2 ? g.build_dir : g.build_dir + "/asterwake"; }
static std::string live_dump_dir(const Game &g);
// The shaders an Asterwake run saved because its library lacked them (the host's DM_NVN_SHDUMP: <key>.ctl + <key>.code, as Peanuts' host saves them): a Switch 1
// game's folder is the one Peanuts' runs fill (live_dump_dir), so both engines' saved shaders go into the next build of either; a Switch 2 game's is its own
static std::string aw_dump_dir(const Game &g) { return g.cat && g.cat->s2 ? aw_dir(g) + "/shdump" : live_dump_dir(g); }
// Asterwake's run-time shader layer (vka_shader.c DM_VK_LAYER_DIR): the host asks for each shader its library lacks in req/, and shader_layer.py builds them into
// lib/v-<V>/dmsh_vk.lib, which the host maps while it plays (aw_layer_start). Beside the pack, so it stays between runs and builds
static std::string aw_layer_dir(const Game &g) { return aw_dir(g) + "/shader-layer"; }
static size_t shader_files(const std::string &dir, const char *ext) {   // <key><ext> files with their .ctl (".code": a saved shader; ".ctl": a layer request)
    size_t n = 0; size_t el = strlen(ext);
    if (DIR *d = opendir(dir.c_str())) { while (dirent *e = readdir(d)) { std::string f = e->d_name;
        if (f.size() > el && f[0] != '.' && f.compare(f.size() - el, el, ext) == 0 && is_file(dir + "/" + f.substr(0, f.size() - el) + ".ctl")) n++; } closedir(d); }
    return n;
}
int aw_new_saved_shaders(const Game &g) {
    if (!aw_mode(g) || !aw_generic(g.tid)) return -1;
    std::string st = aw_dir(g) + "/.aw-dumps"; if (!is_file(st)) return -1;
    return (int)shader_files(aw_dump_dir(g), ".code") - atoi(read_file(st).c_str());
}
static std::string aw_stamp(const Game &g) { return std::string(g.cat && g.cat->s2 ? "s2 " : "aw ") + trim(read_file(P.cherry_src + "/CHERRY_COMMIT")) + " " + std::to_string(g.version); }
static bool game_ext(const std::string &n, bool *nup) {
    std::string l = lower(n); auto ends = [&](const char *e) { size_t k = strlen(e); return l.size() > k && l.compare(l.size() - k, k, e) == 0; };
    *nup = ends(".nup");
    return *nup || ends(".nsp") || ends(".xci") || ends(".nsz") || ends(".xcz");
}
static void walk(const std::string &dir, int depth, std::vector<std::pair<std::string, uint64_t>> &out) {
    DIR *d = opendir(dir.c_str()); if (!d) return;
    while (struct dirent *e = readdir(d)) {
        std::string n = e->d_name; if (n.empty() || n[0] == '.') continue;
        std::string p = dir + "/" + n; struct stat st; if (stat(p.c_str(), &st)) continue;
        bool nup;
        // a Switch 2 game's dump folder (base/ with exefs/ or program/, Cherry Native's layout): listed with a trailing "/", not walked into
        if (S_ISDIR(st.st_mode) && (is_dir(p + "/base/exefs") || is_dir(p + "/base/program"))) { out.push_back({p + "/", 0}); continue; }
        if (S_ISDIR(st.st_mode)) { if (depth < 4) walk(p, depth + 1, out); }
        else if (S_ISREG(st.st_mode) && game_ext(n, &nup)) out.push_back({p, (uint64_t)st.st_size});
    }
    closedir(d);
}
struct ProbeLine { std::string title, app, kind, name; uint32_t version; };
static std::map<std::string, std::vector<ProbeLine>> load_probe_cache() {
    std::map<std::string, std::vector<ProbeLine>> m;
    for (auto &l : split(read_file(P.cache + "/probe.tsv", 16 << 20), '\n')) {
        auto c = split(l, '\t'); if (c.size() != 6) continue;
        m[c[0]].push_back({c[1], c[2], c[3], c[5], (uint32_t)strtoul(c[4].c_str(), nullptr, 10)});
    }
    return m;
}
static std::string cache_key(const std::string &p) { struct stat st; if (stat(p.c_str(), &st)) return p; return p + "|" + std::to_string(st.st_size) + "|" + std::to_string(st.st_mtime); }

void refresh_build(Game &g) {
    g.build_dir = build_root_of(g.tid) + "/" + g.tid; g.new_dlc = 0;
    g.pack_dir.clear(); g.nup.clear(); g.direct_manifest.clear(); g.built_version.clear();
    std::string pack = g.build_dir + "/" + g.tid + "-work/android-pack";
    std::string tsv = read_file(pack + "/pack.tsv");
    if (g.cat && g.cat->s2) {   // a Switch 2 game: Cherry Native's pack, played from the game's own .nup or dump folder; its stamp names the engine's commit
        for (auto &l : split(tsv, '\n')) { auto c = split(l, '\t'); if (c.size() >= 2 && c[0] == "version") g.built_version = c[1]; }
        std::string stamp = trim(read_file(g.build_dir + "/.pnl-built"));
        if (!tsv.empty() && !stamp.empty()) g.pack_dir = pack;
        g.state = g.pack_dir.empty() ? GameState::NeedsBuild : stamp == "s2 " + trim(read_file(P.cherry_src + "/CHERRY_COMMIT")) + " " + std::to_string(g.version) ? GameState::Ready : GameState::NeedsRebuild;
        std::string icon = P.cache + "/icons/" + g.tid + ".png"; g.icon_path = is_file(icon) ? icon : "";
        return;
    }
    if (!tsv.empty()) {
        std::string romfs;
        for (auto &l : split(tsv, '\n')) { auto c = split(l, '\t'); if (c.size() >= 2 && c[0] == "version") g.built_version = c[1]; if (c.size() >= 2 && c[0] == "romfs") romfs = c[1]; }
        size_t k = romfs.find(".nup:");
        std::string nup = k == std::string::npos ? "" : g.build_dir + "/" + romfs.substr(0, k + 4);
        if (is_file(g.build_dir + "/.pnl-built")) {
            if (romfs == "nsp-direct.tsv:romfs") {
                g.direct_manifest = g.build_dir + "/direct [" + g.tid + "]/nsp-direct.tsv";
                if (is_file(g.direct_manifest)) g.pack_dir = pack;
            } else if (k != std::string::npos && romfs.substr(0, k).find('/') == std::string::npos && is_file(nup)) { g.pack_dir = pack; g.nup = nup; }
        }
    }
    if (!g.cat && (g.cat = CAT.find(g.tid))) {   // an experimental profile made since the scan (Try it anyway)
        g.version_supported = false; for (auto &b : g.cat->builds) if (b.second == g.version) g.version_supported = true;
    }
    if (!g.cat) g.state = GameState::Unsupported;
    else if (g.pack_dir.empty()) g.state = GameState::NeedsBuild;
    else {
        std::string stamp = trim(read_file(g.build_dir + "/.pnl-built"));   // "<engine version> <game version>"
        std::string mk = code_mods_key(g.tid), kit = kit_in_use(g.tid);
        bool same = stamp == P.engine_version + " " + std::to_string(g.version) + (mk.empty() ? "" : " " + mk) + (kit.empty() ? "" : " kit:" + kit);
        g.state = same ? GameState::Ready : GameState::NeedsRebuild;
    }
    if (aw_mode(g)) {   // Asterwake's build of a Switch 1 game: its own pack (aw_dir), made from the game's .nup (the Peanuts build's, or one imported for it)
        std::string d = aw_dir(g), pack = d + "/" + g.tid + "-work/android-pack", stamp = trim(read_file(d + "/.pnl-built"));
        g.pack_dir = is_file(pack + "/pack.tsv") && !stamp.empty() ? pack : ""; g.direct_manifest.clear();
        g.built_version.clear(); for (auto &l : split(read_file(pack + "/pack.tsv"), '\n')) { auto c = split(l, '\t'); if (c.size() >= 2 && c[0] == "version") g.built_version = c[1]; }
        g.state = g.pack_dir.empty() ? GameState::NeedsBuild : stamp == aw_stamp(g) ? GameState::Ready : GameState::NeedsRebuild;
    }
    dlc_count(g);
    std::string icon = P.cache + "/icons/" + g.tid + ".png";
    g.icon_path = is_file(icon) ? icon : "";
}

void Library::rescan() {
    if (scanning.exchange(true)) return;
    std::thread([this] {
        companion_autoimport();
        std::string dir = C.get("games_dir"); std::string keys = C.get("keys");
        std::vector<std::pair<std::string, uint64_t>> files; if (is_dir(dir)) walk(dir, 0, files);
        // the updates & DLC folder (Settings): its updates and add-ons join the games of the games folder; a game only there is not listed
        std::set<std::string> extra;
        std::string ud = C.get("updates_dir");
        if (!ud.empty() && is_dir(ud)) {
            std::vector<std::pair<std::string, uint64_t>> more; walk(ud, 0, more);
            std::set<std::string> have; for (auto &f : files) have.insert(f.first);
            for (auto &f : more) if (!have.count(f.first)) { files.push_back(f); extra.insert(f.first); }
        }
        for (auto &r : build_roots()) if (r != builds_root())   // the builds moved to a place inside the games folder are not game files
            files.erase(std::remove_if(files.begin(), files.end(), [&](auto &f) { return f.first.rfind(r + "/0", 0) == 0 && f.first.size() > r.size() + 17 && f.first[r.size() + 17] == '/'; }), files.end());
        std::sort(files.begin(), files.end());
        scan_total = (int)files.size(); scan_done = 0;
        auto cache = load_probe_cache(); std::map<std::string, std::vector<ProbeLine>> found;
        std::vector<std::string> to_probe;
        for (auto &f : files) { auto key = cache_key(f.first); auto it = cache.find(key); if (it != cache.end()) { found[f.first] = it->second; scan_done++; } else to_probe.push_back(f.first); }
        // probe the new files: .nup through pnl_tool.py, the rest with the importer, a few at a time
        static const std::regex FILE_RE(R"(^(.+)  \((\d+) titles?, [0-9.]+s\)$)");
        static const std::regex TITLE_RE(R"re(^\s+title ([0-9A-Fa-f]{16})\s+app ([0-9A-Fa-f]{16})\s+kind (\S+)\s+version (\d+)\s+name "(.*)"\s+publisher ".*"\s*$)re");
        std::vector<std::string> batch;
        auto flush = [&] {
            if (batch.empty()) return;
            std::vector<std::string> argv = {P.bin + "/nximport_cli", "--keys", keys, "probe"}; argv.insert(argv.end(), batch.begin(), batch.end());
            std::string out; run_capture(argv, tool_env(), out);
            std::string cur; std::smatch m;
            for (auto &l : split(out, '\n')) {
                if (std::regex_match(l, m, FILE_RE)) { cur = m[1]; found[cur]; continue; }
                if (!cur.empty() && std::regex_match(l, m, TITLE_RE)) found[cur].push_back({std::string(m[1]), std::string(m[2]), std::string(m[3]), std::string(m[5]), (uint32_t)strtoul(std::string(m[4]).c_str(), nullptr, 10)});
            }
            for (auto &b : batch) if (!found.count(b)) found[b] = {};   // unreadable (wrong keys?): remembered as nothing
            scan_done += (int)batch.size(); batch.clear();
        };
        for (auto &f : to_probe) {
            bool nup; game_ext(f, &nup);
            bool dump = !f.empty() && f.back() == '/';
            if (nup || dump) {
                std::string out; run_capture({P.python, P.engine + "/pnl_tool.py", dump ? "probe-dump" : "probe-nup", dump ? f.substr(0, f.size() - 1) : f}, tool_env(), out);
                ProbeLine pl{}; pl.kind = dump ? "dump" : "nup";
                for (auto &l : split(out, '\n')) { size_t k = l.find(' '); if (k == std::string::npos) continue; std::string key = l.substr(0, k), v = l.substr(k + 1);
                    if (key == "title") pl.title = v; else if (key == "app") pl.app = v; else if (key == "version") pl.version = (uint32_t)atoi(v.c_str()); else if (key == "name") pl.name = v; }
                found[f] = pl.app.empty() ? std::vector<ProbeLine>{} : std::vector<ProbeLine>{pl}; scan_done++;
            } else { batch.push_back(f); if (batch.size() >= 8) flush(); }
        }
        flush();
        { int bad = 0; for (auto &f : files) if (found[f.first].empty()) bad++; unreadable = bad; }
        // the cache, again
        std::string cs; for (auto &f : files) for (auto &pl : found[f.first]) cs += cache_key(f.first) + "\t" + pl.title + "\t" + pl.app + "\t" + pl.kind + "\t" + std::to_string(pl.version) + "\t" + pl.name + "\n";
        write_file(P.cache + "/probe.tsv", cs);
        // group by application
        std::map<std::string, Game> by;
        for (auto &f : files) for (auto &pl : found[f.first]) {
            std::string app = pl.app; for (auto &c : app) c = (char)toupper((unsigned char)c);
            if (app.size() != 16) continue;
            if (extra.count(f.first) && pl.kind != "update" && pl.kind != "dlc") continue;   // a base game or .nup in the updates folder: not taken from there
            Game &g = by[app]; g.tid = app;
            if (!extra.count(f.first)) g.in_games_dir = true;
            if (pl.kind == "base") { g.base = f.first; if (!pl.name.empty()) g.name = pl.name; }
            else if (pl.kind == "update") { GameFile u; u.path = f.first; u.version = pl.version; u.kind = "update"; u.size = f.second; g.updates.push_back(u); if (g.name.empty() && !pl.name.empty()) g.name = pl.name; }
            else if (pl.kind == "dlc") { if (std::find(g.dlcs.begin(), g.dlcs.end(), f.first) == g.dlcs.end()) g.dlcs.push_back(f.first); GameFile d; d.path = f.first; d.title = pl.title; for (auto &c : d.title) c = (char)toupper((unsigned char)c); d.version = pl.version; d.kind = "dlc"; d.size = f.second; g.dlc_files.push_back(d); }
            else if (pl.kind == "nup") { if (g.base.empty() || !g.is_nup) { g.base = f.first; g.is_nup = true; g.version = pl.version; } if (g.name.empty()) g.name = pl.name; }
            else if (pl.kind == "dump") { g.base = f.first.substr(0, f.first.size() - 1); g.is_nup = true; g.is_dump = true; g.version = pl.version; if (g.name.empty()) g.name = pl.name; }
        }
        // files that could not be read, beside the game their names say they belong to
        for (auto &f : files) if (found[f.first].empty()) { auto it = by.find(app_of_title(title_in_name(f.first))); if (it != by.end()) it->second.broken.push_back(f.first); }
        // Installed packages survive removal of the original dump. Only read the
        // package named by a completed build, never loose files in a work tree.
        for (const std::string &root : build_roots()) if (DIR *d = opendir(root.c_str())) {
            while (auto *entry = readdir(d)) {
                std::string id = entry->d_name;
                if (id.size() != 16 || id.find_first_not_of("0123456789ABCDEF") != std::string::npos) continue;
                auto existing = by.find(id);
                if (existing != by.end() && !existing->second.base.empty()) continue;
                Game installed;
                installed.tid = id;
                refresh_build(installed);
                if (installed.nup.empty() || installed.built_version.empty()) continue;
                const auto &version = installed.built_version;
                if (version.find_first_not_of("0123456789") != std::string::npos) continue;
                auto v = strtoul(version.c_str(), nullptr, 10);
                if (v > UINT32_MAX) continue;
                installed.version = (uint32_t)v;
                installed.base = installed.nup;
                installed.is_nup = true;
                installed.in_games_dir = true;
                by[id] = std::move(installed);
            }
            closedir(d);
        }
        std::vector<Game> out;
        for (auto &kv : by) {
            Game g = kv.second;
            if (g.base.empty() && g.updates.empty()) continue;   // DLC alone
            if (!g.in_games_dir) continue;   // only updates in the updates folder: a game you do not have in the games folder
            g.cat = CAT.find(g.tid);
            if (g.cat && (g.name.empty() || g.name == "?")) g.name = g.cat->name;
            if (g.name.empty()) g.name = basename_of(g.base.empty() ? g.updates[0].path : g.base);
            std::sort(g.updates.begin(), g.updates.end(), [](const GameFile &a, const GameFile &b) { return a.version > b.version; });
            if (!g.is_nup) {
                g.version = g.updates.empty() ? 0 : g.updates[0].version; g.version_supported = false;
                std::vector<uint32_t> have = {}; if (!g.base.empty()) have.push_back(0); for (auto &u : g.updates) have.push_back(u.version);
                if (g.cat) for (uint32_t v : have) { for (auto &b : g.cat->builds) if (b.second == v && (!g.version_supported || v > g.version)) { g.version = v; g.version_supported = true; } }
                // the version the player chose in Game settings, when that file is here
                std::string pick = C.game(g.tid, "version_pick", "");
                if (!pick.empty() && pick.find_first_not_of("0123456789") == std::string::npos) {
                    uint32_t pv = (uint32_t)strtoul(pick.c_str(), nullptr, 10);
                    if (std::find(have.begin(), have.end(), pv) != have.end()) {
                        g.version = pv; g.version_supported = false;
                        if (g.cat) for (auto &b : g.cat->builds) if (b.second == pv) g.version_supported = true;
                    }
                }
            } else if (g.cat) for (auto &b : g.cat->builds) if (b.second == g.version) g.version_supported = true;
            if (g.base.empty() && !g.updates.empty() && !g.is_nup) g.base = "";   // an update alone: the builder needs the base too
            refresh_build(g);
            // Automatic keeps the update a game was last built from (when its file is still here), so Build again does not drop back to another version
            if (!g.is_nup && C.game(g.tid, "version_pick", "").empty() && !g.built_version.empty()) {
                uint32_t bv = (uint32_t)strtoul(g.built_version.c_str(), nullptr, 10);
                bool here = bv == 0 ? !g.base.empty() : std::any_of(g.updates.begin(), g.updates.end(), [&](const GameFile &u) { return u.version == bv; });
                // the build keeps its own copy of the game and the update (its .nup), so a removed update file does not make it older: it stays the build it is
                if (!here && !g.pack_dir.empty()) g.files_gone = true;
                if ((here || g.files_gone) && bv != g.version) {
                    g.version = bv; g.version_supported = false;
                    if (g.cat) for (auto &b : g.cat->builds) if (b.second == bv) g.version_supported = true;
                    refresh_build(g);
                }
            }
            out.push_back(std::move(g));
        }
        // built games whose files are all gone from the folders: they still play from the build's own copy (and from their Steam shortcut)
        {   std::set<std::string> listed; for (auto &g : out) listed.insert(g.tid);
            if (DIR *d = opendir(builds_root().c_str())) {
                while (struct dirent *e = readdir(d)) {
                    std::string tid = e->d_name; if (tid.size() != 16 || tid.find_first_not_of("0123456789ABCDEFabcdef") != std::string::npos) continue;
                    for (auto &ch : tid) ch = (char)toupper((unsigned char)ch);
                    if (listed.count(tid)) continue;
                    Game g; g.tid = tid; g.cat = CAT.find(tid); if (!g.cat) continue;
                    g.name = g.cat->name; refresh_build(g); if (g.pack_dir.empty()) continue;
                    g.version = (uint32_t)strtoul(g.built_version.c_str(), nullptr, 10);
                    for (auto &b : g.cat->builds) if (b.second == g.version) g.version_supported = true;
                    g.files_gone = true; refresh_build(g);
                    out.push_back(std::move(g));
                }
                closedir(d);
            } }
        std::sort(out.begin(), out.end(), [](const Game &a, const Game &b) {
            if ((a.cat != nullptr) != (b.cat != nullptr)) return a.cat != nullptr;
            return lower(a.name) < lower(b.name); });
        { std::lock_guard<std::mutex> g(mu); games = std::move(out); scan_error = is_dir(dir) ? "" : "The games folder is not there: " + dir; }
        generation++;
        // the icons, after the list is up
        mkdirs(P.cache + "/icons");
        for (auto &g : snapshot()) {
            std::string icon = P.cache + "/icons/" + g.tid + ".png"; if (is_file(icon)) continue;
            std::string src = g.base.empty() && !g.updates.empty() ? g.updates[0].path : g.base;
            std::string o;
            if (g.is_nup) { std::string beside = g.base.substr(0, g.base.size() - 4) + ".png"; if (is_file(beside)) run_capture({"cp", beside, icon}, {}, o); }
            else if (!src.empty()) run_capture({P.bin + "/nximport_cli", "--keys", keys, "icon", src, g.tid, icon}, tool_env(), o);
            if (is_file(icon)) { std::lock_guard<std::mutex> l(mu); for (auto &x : games) if (x.tid == g.tid) x.icon_path = icon; generation++; }
        }
        scanning = false;
    }).detach();
}
void Library::refresh_builds() { std::lock_guard<std::mutex> g(mu); for (auto &x : games) refresh_build(x); generation++; }
std::vector<Game> Library::snapshot() { std::lock_guard<std::mutex> g(mu); return games; }

// the libraries of the shaders made while the game runs (live_shaders_start)
static std::string live_lib_dir(const std::string &tid) { return P.data + "/live-shaders/" + tid; }
// ---------- build ----------
std::shared_ptr<Job> build_job(const Game &g0, bool force) {
    Game g = g0;
    std::string log = P.logs + "/build-" + g.tid + "-" + now_stamp() + ".log";
    bool experimental = (!g.cat || g.cat->provisional) && !is_file(P.engine + "/dm/games/" + g.tid + "/game.tsv") && !is_file(P.engine_src + "/dm/games/" + g.tid + "/game.tsv") && kit_in_use(g.tid).empty();   // Try it anyway: no profile yet, or an experimental one (its shader split made again while it is empty)
    if (force && !aw_mode(g)) {   // only the build kit is another one: the game's files are imported already
        std::string st = trim(read_file(g.build_dir + "/.pnl-built")), mk = code_mods_key(g.tid); if (size_t k = st.find(" kit:"); k != std::string::npos) st.resize(k);
        if (st == P.engine_version + " " + std::to_string(g.version) + (mk.empty() ? "" : " " + mk)) force = false;
    }
    const bool drop_old = C.on("drop_old_nups", true);
    return start_job((experimental ? "Trying " : "Building ") + g.name, log, {
        [g, force, experimental, drop_old](Job &j) {
            if (aw_mode(g)) {   // Asterwake's packer (scripts/pack_android.py, as its Linux linux-pack.sh runs it) from the game's .nup or dump folder
                bool s2 = g.cat && g.cat->s2;
                std::string why;
                j.set_phase("Preparing Asterwake's packer");
                if (!cherry_ok(&why)) { j.add_line("[RED] " + why); return 1; }
                std::string d = aw_dir(g);
                mkdirs(d); unlink((d + "/.pnl-built").c_str());
                std::string pack = d + "/" + g.tid + "-work/android-pack", src = g.base;
                auto env = tool_env();
                if (!s2 && !g.is_nup) {   // a Switch 1 game's files: the Peanuts build's .nup when it holds this update, else one imported for Asterwake (nximport_cli, as peanuts_build.py makes it)
                    std::string pv; for (auto &l : split(read_file(g.build_dir + "/" + g.tid + "-work/android-pack/pack.tsv"), '\n')) { auto c = split(l, '\t'); if (c.size() >= 2 && c[0] == "version") pv = c[1]; }
                    if (!g.nup.empty() && is_file(g.nup) && pv == std::to_string(g.version)) { src = g.nup; j.add_line("Using the game files of the Peanuts build: " + basename_of(src)); }
                    else {
                        if (g.base.empty()) { j.add_line("[RED] the base game's file is not in your games folder: the build needs it with the update"); return 1; }
                        src = d + "/game.nup";
                        std::vector<std::string> cmd = {P.bin + "/nximport_cli", "--keys", C.get("keys"), "nup", src + ".tmp", lower(g.tid), g.base};
                        for (auto &u : g.updates) if (u.version == g.version) cmd.push_back(u.path);
                        for (auto &dl : g.dlcs) cmd.push_back(dl);
                        j.set_phase("Importing your game files");
                        unlink(src.c_str());
                        int rc = job_run(j, cmd, env);
                        if (rc || j.cancelled) { unlink((src + ".tmp").c_str()); return rc ? rc : 130; }
                        if (rename((src + ".tmp").c_str(), src.c_str())) { j.add_line("[RED] cannot write " + src); return 1; }
                    }
                }
                write_file(d + "/.aw-src", src + "\n");   // the game the pack was made from, which play_start_s2 gives the host
                long n = sysconf(_SC_NPROCESSORS_ONLN); if (n < 2) n = 2; if (n > 8) n = 8;
                std::vector<std::string> argv = {P.python, P.cherry + "/scripts/pack_android.py", src, "--out", pack, "-J", std::to_string(n), "--shader-python", P.python};
                env.push_back("XLATE=" + P.cherry + "/dm/gfx/tools/dmsh_xlate_bin/dmsh_xlate-linux"); env.push_back("SPIRV_VAL=" + P.bin + "/spirv-val");
                // The shader step on every core: worker processes (ci/aw/patch_vkbuild.py), as the Peanuts build's DMSH_VK_WORKER; "DMSH_VK_PROC_WORKERS=0" in the environment: threads
                { const char *pw = getenv("DMSH_VK_PROC_WORKERS"); if (!(pw && *pw)) env.push_back("DMSH_VK_PROC_WORKERS=1");
                  long w = n > 6 ? 6 : n; env.push_back("DMSH_VK_PROCS=" + std::to_string(w)); }
                // An Unreal game's shader archives, Oodle-compressed in its paks: Asterwake's Linux split reads them decoded (DM_UE_SHADERS; its NSP script decodes
                // them on a Mac). The Peanuts build decodes them itself (ue_ondevice.py with the ooz worker) and keeps them beside its shader package: read from there,
                // nothing decoded or copied again (FINAL FANTASY RESONANCE)
                if (!s2) {
                    std::string ue = g.build_dir + "/" + g.tid + "-work/android-shaders/ue_shaders"; bool have = false;
                    if (DIR *dd = opendir(ue.c_str())) { while (dirent *e = readdir(dd)) { std::string n = e->d_name; if (n.size() > 16 && n.compare(n.size() - 16, 16, ".ushaderbytecode") == 0 && n[0] != '.') have = true; } closedir(dd); }
                    if (have) { env.push_back("DM_UE_SHADERS=" + ue); j.add_line("Using the Unreal shader archives the Peanuts build decoded: " + ue); }
                }
                // The shared host: the game's profile in this private folder (DM_GAMES_DIR). Asterwake's own profile of the game when its repository has one (the
                // release builds the hosts of a few games only; its own profile has the game's shader tables, which a survey may not find: FINAL FANTASY RESONANCE),
                // else, or when the pack refuses it (another update of the game), one the packer makes from the game files
                bool hand = false; std::string prof = d + "/profiles", nohand = d + "/.aw-nohand2", commit = trim(read_file(P.cherry + "/CHERRY_COMMIT")), ro, T = g.tid;
                for (auto &c : T) c = (char)toupper((unsigned char)c);
                if (aw_generic(g.tid)) {
                    mkdirs(prof);
                    env.push_back("DM_GAMES_DIR=" + prof);
                    if (trim(read_file(nohand)) != commit) {
                        std::string url = trim(read_file(P.cherry + "/CHERRY_URL")), o;
                        if (url.empty()) url = "https://github.com/Link-248/asterwake.git";
                        j.set_phase("Downloading Asterwake's profile of the game");
                        run_capture({P.python, P.engine + "/pnl_tool.py", "aw-profile", g.tid, url, commit, prof}, tool_env(), o);
                        hand = o.find("hand=1") != std::string::npos;
                        if (o.find("hand=?") != std::string::npos) j.add_line("Asterwake's profile of this game could not be downloaded (offline?): one is made from your game files");
                    }
                    if (hand && read_file(pack + "/game.tsv").find("provisional\t1") != std::string::npos) run_capture({"rm", "-rf", pack}, {}, ro);   // made with a surveyed profile before
                    if (hand) j.add_line("Using Asterwake's own profile of this game (from its repository), with its shared program");
                    else { run_capture({"rm", "-rf", prof + "/" + T}, {}, ro); j.add_line("Asterwake has no profile of its own for this game: one is made from your game files (experimental)"); }
                }
                // A Switch 2 profile without shader tables (Cherry Native's, ci/s2_cherry.txt): the packer takes this dump's (ci/aw/patch_adopt_tables.py) into the
                // writable copy of the engine, which a new release copies again; they are kept beside the build and put back, so the next build does not scan every file again
                std::string tabs = d + "/tables", pdir = P.cherry + "/dm/games/" + T;
                const bool own_tables = s2 && is_dir(P.cherry_src + "/dm/games/" + T) && !is_file(P.cherry_src + "/dm/games/" + T + "/shader_map.tsv");
                static const char *const TABLES[] = {"shader_map.tsv", "shader_facts.tsv", "shader_pairs.tsv", "pso_pairs.tsv"};
                if (own_tables) {
                    j.add_line("Switch 2 profile from Cherry Native (experimental, tested on a Mac only): its shaders are found in your game files");
                    if (!is_file(pdir + "/shader_map.tsv") && is_file(tabs + "/shader_map.tsv"))
                        for (auto *t : TABLES) if (is_file(tabs + "/" + t)) write_file(pdir + "/" + t, read_file(tabs + "/" + t, 1u << 30));
                }
                // A profile made from the game files: the shaders the game asked for in play and its library lacked (aw_dump_dir, also Peanuts' runs of a Switch 1 game) go
                // into its shader split (shader_split.py nvn_dumps: DM_NVN_SHDUMP_DIR). When there are more than the last build read, the split and the library are made again
                const bool surveyed = aw_generic(g.tid) && !hand; const std::string dumps = aw_dump_dir(g), dstamp = d + "/.aw-dumps";
                const size_t ndump = surveyed ? shader_files(dumps, ".code") : 0;
                if (ndump) {
                    env.push_back("DM_NVN_SHDUMP_DIR=" + dumps);
                    if (trim(read_file(dstamp)) != std::to_string(ndump)) {
                        std::string sh = d + "/" + g.tid + "-work/android-shaders";
                        run_capture({"rm", "-rf", sh + "/pkg", sh + "/lib", prof + "/" + T + "/split.tsv"}, {}, ro);
                        j.add_line("Using the " + std::to_string(ndump) + " shaders saved while you played: the game's shaders are split and built again with them");
                    } else j.add_line("Using the " + std::to_string(ndump) + " shaders saved while you played (no new ones since the last build)");
                }
                j.add_line(std::string(s2 ? "Switch 2 game" : "Switch 1 game") + ": Asterwake's engine (" + trim(read_file(P.cherry + "/CHERRY_COMMIT")).substr(0, 12) + "), experimental on this handheld");
                j.set_phase("Rewriting the game's code");
                int rc = job_run(j, argv, env, [](Job &jj, const std::string &l) {
                    std::string ll = lower(l);
                    if (ll.find("shader") != std::string::npos || ll.find("translat") != std::string::npos) jj.set_phase("Translating shaders (the longest step)");
                    else if (ll.find("rewrit") != std::string::npos || ll.find("patch_nso") != std::string::npos) jj.set_phase("Rewriting the game's code");
                    else if (ll.find("done:") != std::string::npos) jj.set_phase("Finishing");
                    unsigned d = 0, t = 0; char ph[128];
                    if (sscanf(l.c_str(), "progress %u %u %127[^\n]", &d, &t, ph) >= 2 && t) jj.progress = (float)d / (float)t;
                });
                bool ue_missing = false;
                { std::lock_guard<std::mutex> lk(j.mu); for (auto &e : j.errors) if (e.find("decoded shader code archives") != std::string::npos) ue_missing = true; }
                bool worker_failed = false;
                { std::lock_guard<std::mutex> lk(j.mu); for (auto &e : j.lines) if (e.find("RuntimeError: shader worker") != std::string::npos || e.find("RuntimeError: every shader worker ended") != std::string::npos) worker_failed = true; }
                if (rc && worker_failed) {   // the worker processes failed: once more on this process's threads (the shaders already translated are kept)
                    j.add_line("[RED] The shader workers stopped: going on with one process (slower)");
                    for (auto &e : env) if (e.rfind("DMSH_VK_PROC_WORKERS=", 0) == 0) e = "DMSH_VK_PROC_WORKERS=0";
                    rc = job_run(j, argv, env, [](Job &jj, const std::string &l) {
                        unsigned d = 0, t = 0; char ph[128];
                        if (sscanf(l.c_str(), "progress %u %u %127[^\n]", &d, &t, ph) >= 2 && t) jj.progress = (float)d / (float)t;
                    });
                }
                if (rc && ue_missing) {   // the shaders, not the profile: a profile made from the game files would stop at the same place, after rewriting the code again
                    j.add_line("[RED] This Unreal game's shaders are compressed, and Asterwake on Linux reads them only once decoded. Build the game once with Peanuts Native "
                               "(Game settings > Engine: Peanuts Native, then Build), then switch back to Asterwake and build again: it reuses the shaders Peanuts decoded, and the code it already rewrote");
                    return rc;
                }
                if (rc && hand) {   // Asterwake's profile did not fit this copy of the game: once more with a profile made from the game files (and not again for this engine)
                    j.add_line("[RED] Asterwake's own profile did not work for your copy of the game: making one from your game files instead");
                    write_file(nohand, commit + "\n"); run_capture({"rm", "-rf", prof + "/" + T, pack}, {}, ro);
                    j.set_phase("Rewriting the game's code"); j.progress = 0.f;
                    rc = job_run(j, argv, env, [](Job &jj, const std::string &l) {
                        unsigned d = 0, t = 0; char ph[128];
                        if (sscanf(l.c_str(), "progress %u %u %127[^\n]", &d, &t, ph) >= 2 && t) jj.progress = (float)d / (float)t;
                    });
                }
                if (rc && !j.cancelled) {   // no shader found in the game's files (DRAGON BALL XENOVERSE 2, 2026-12-17): the code alone, its shaders made while it plays
                    bool no_shaders = false;
                    { std::lock_guard<std::mutex> lk(j.mu); for (auto &e : j.lines) if (e.find("has no shader in its shader_map.tsv") != std::string::npos || e.find("the shader split read no shader") != std::string::npos) no_shaders = true; }
                    if (!no_shaders) return rc;
                    j.add_line("[RED] Asterwake's tools found no shaders in this game's files: the game's code is built alone. Its shaders are made while you play "
                               "(the first time, things appear as they are built) and saved: press Build again after playing to put them in the game's build");
                    argv.push_back("--no-shaders");
                    j.set_phase("Rewriting the game's code"); j.progress = 0.f;
                    rc = job_run(j, argv, env, [](Job &jj, const std::string &l) {
                        unsigned d = 0, t = 0; char ph[128];
                        if (sscanf(l.c_str(), "progress %u %u %127[^\n]", &d, &t, ph) >= 2 && t) jj.progress = (float)d / (float)t;
                    });
                }
                if (rc) return rc;
                if (!is_file(pack + "/pack.tsv")) { j.add_line("[RED] the packer finished without making " + pack + "/pack.tsv"); return 1; }
                if (surveyed) write_file(dstamp, std::to_string(ndump) + "\n");   // the saved shaders this build read
                if (own_tables && is_file(pdir + "/shader_map.tsv")) { mkdirs(tabs); for (auto *t : TABLES) if (is_file(pdir + "/" + t)) write_file(tabs + "/" + t, read_file(pdir + "/" + t, 1u << 30)); }
                write_file(d + "/.pnl-built", aw_stamp(g) + "\n");
                // A Switch 2 game built for the shared host before this release had its own program (Splatoon Raiders): that build, in asterwake/, is not played any more
                if (std::string old = d + "/asterwake"; s2 && is_file(old + "/.aw-src") && !is_file(old + "/game.nup") && src.rfind(old + "/", 0) != 0) {
                    run_capture({"rm", "-rf", old}, {}, ro); j.add_line("Removed the earlier build made for Asterwake's shared program"); }
                j.set_phase("Ready to play"); j.progress = 1.f;
                return 0;
            }
            if (!engine_ok()) { j.add_line("[RED] the build engine is not ready: restart Peanuts Native"); return 1; }
            const std::string kit = kit_in_use(g.tid);
            if (std::string kw = kit_place(g.tid); !kw.empty()) { j.add_line("[RED] " + kw); return 1; }
            if (!kit.empty()) j.add_line("Build kit " + kit + " (peanuts-kits, downloaded)");
            mkdirs(g.build_dir);
            if (experimental) j.add_line("Experimental: Peanuts Native has no profile for this game, so one is guessed from its files on this handheld. It may not start or may not draw right: send the build log and the game's log.");
            std::vector<std::string> argv = {P.python, P.engine + "/peanuts/scripts/peanuts_build.py"};
            if (g.is_nup) argv.push_back(g.base);
            else {
                if (g.base.empty()) { j.add_line("[RED] the base game's file is not in your games folder: the build needs it with the update"); return 1; }
                argv.push_back(g.base);
                for (auto &u : g.updates) if (u.version == g.version) argv.push_back(u.path);
                for (auto &d : g.dlcs) argv.push_back(d);
            }
            auto env = tool_env();
            if (experimental) { mkdirs(provisional_dir()); env.push_back("PNL_NEW_PROFILE=" + provisional_dir()); env.push_back("PNL_GAME_NAME=" + g.name);
                env.push_back("DM_NVN_SHDUMP_DIR=" + provisional_dir() + "/" + g.tid + ".shdump"); }   // the shaders saved in play (pnl_tool.py launch), for the build's split as for the profile's
            if (C.on("nsp_direct", false) && !g.is_nup && !experimental) {   // (Try it anyway reads the game from its .nup)
                // An XCI may contain its own update or DLC. Pass each container once.
                std::vector<std::string> files;
                bool eligible = true;
                for (size_t i = 2; i < argv.size(); ++i) {
                    auto ext = lower(argv[i]);
                    if (!ext.ends_with(".nsp") && !ext.ends_with(".xci")) eligible = false;
                    if (std::find(files.begin(), files.end(), argv[i]) == files.end()) files.push_back(argv[i]);
                }
                if (eligible) {
                    std::string dir = g.build_dir + "/direct [" + g.tid + "]";
                    std::vector<std::string> cmd = {P.bin + "/nximport_cli", "--keys", C.get("keys"), "exefs", dir, g.tid};
                    cmd.insert(cmd.end(), files.begin(), files.end());
                    j.set_phase("Reading code from NSP / XCI");
                    bool compressed = false;
                    int rc = job_run(j, cmd, env, [&](Job &, const std::string &line) {
                        if (line.find("compressed dump") != std::string::npos) compressed = true;
                    });
                    if (j.cancelled || (rc && !compressed)) return rc ? rc : 130;
                    // The importer always takes the latest embedded update. Respect a different selection.
                    auto manifest = split(read_file(dir + "/nsp-direct.tsv"), '\n');
                    if (!rc && std::find(manifest.begin(), manifest.end(), "version\t" + std::to_string(g.version)) != manifest.end()) {
                        argv.resize(2);
                        argv.push_back(dir);
                        env.push_back("DM_NX_KEYS=" + C.get("keys"));
                        env.push_back("DM_NXIMPORT_LIB=" + dirname_of(P.bin) + "/lib/libnximport.so");
                        j.add_line("Direct build. Keep the original game, updates, DLC and keys in place.");
                    } else j.add_line("Compressed data or a different embedded update. Using a full .nup.");
                } else j.add_line("Compressed input. Using a full .nup.");
            }
            unlink((g.build_dir + "/.pnl-built").c_str());
            argv.insert(argv.end(), {"--keys", C.get("keys"), "--nup", g.build_dir});
            if (!g.is_nup && g.version) { argv.push_back("--update"); argv.push_back(std::to_string(g.version)); }
            if (force) argv.push_back("--force-nup");
            if (!g.version_supported) argv.push_back("--any-version");
            // code mods (exefs / exefs_patches of the mods that are on): pack_android.py patches the modules before it rewrites them
            {
                std::vector<std::string> modules;
                std::string ptsv = read_file(P.engine + "/dm/games/" + g.tid + "/game.tsv"); if (ptsv.empty()) ptsv = read_file(provisional_dir() + "/" + g.tid + "/game.tsv");
                for (auto &l : split(ptsv, '\n')) if (l.rfind("modules\t", 0) == 0) modules = split(trim(l.substr(8)), ' ');
                std::vector<std::string> extra;
                for (auto &m : mods_of(g.tid)) {
                    if (!m.enabled || !m.code) continue;
                    std::vector<std::string> patch_dirs;
                    std::string ex = m.dir + "/exefs";
                    if (is_dir(ex)) {
                        bool ips = false;
                        if (DIR *d = opendir(ex.c_str())) { while (dirent *e = readdir(d)) {
                            std::string n = e->d_name, ln = lower(n);
                            if (ln.size() > 4 && (ln.compare(ln.size() - 4, 4, ".ips") == 0 || (ln.size() > 6 && ln.compare(ln.size() - 6, 6, ".ips32") == 0))) ips = true;
                            else if (std::find(modules.begin(), modules.end(), n) != modules.end() && is_file(ex + "/" + n)) { extra.push_back("--mod-exefs"); extra.push_back(n + "=" + ex + "/" + n); }
                          } closedir(d); }
                        if (ips) patch_dirs.push_back(ex);
                        // IPSwitch text patches (yuzu / Eden's exefs/*.pchtxt): made into IPS32 files, one folder each, for the builder
                        int nth = 0;
                        if (DIR *d = opendir(ex.c_str())) { while (dirent *e = readdir(d)) {
                            std::string n = e->d_name, ln = lower(n);
                            if (ln.size() <= 7 || ln.compare(ln.size() - 7, 7, ".pchtxt") != 0) continue;
                            std::string od = g.build_dir + "/.mod-pchtxt/" + m.name + "/" + std::to_string(nth++), o;
                            run_capture({"rm", "-rf", od}, {}, o);
                            int rc = run_capture({P.python, P.engine + "/pnl_tool.py", "pchtxt", ex + "/" + n, od}, tool_env(), o);
                            j.add_line((rc ? "[RED] " : "") + std::string("code mod ") + m.name + ": " + n + ": " + trim(o));
                            if (!rc) patch_dirs.push_back(od);
                          } closedir(d); }
                    }
                    std::string ep = m.dir + "/exefs_patches";
                    if (DIR *d = opendir(ep.c_str())) { while (dirent *e = readdir(d)) { std::string n = e->d_name; if (n[0] != '.' && is_dir(ep + "/" + n)) patch_dirs.push_back(ep + "/" + n); } closedir(d); }
                    for (auto &pd : patch_dirs) for (auto &mod : modules) { extra.push_back("--mod-patches"); extra.push_back(mod + "=" + pd); }
                    j.add_line("code mod: " + m.name);
                }
                if (!extra.empty()) { argv.push_back("--"); argv.insert(argv.end(), extra.begin(), extra.end()); }
            }
            j.set_phase("Starting");
            auto on_line = [](Job &jj, const std::string &l) {
                // the steps peanuts_build.py and pack_android.py print, as phases for the screen
                static const std::pair<const char *, const char *> marks[] = {
                    {"provisional profile", "Making a profile for the game (experimental)"}, {"survey:", "Reading the game's files (experimental)"},
                    {"full split", "Finding the game's shaders (the first try of a game: up to an hour)"},
                    {"building the importer", "Preparing the importer"}, {"import", "Importing your game files"}, {"nximport_cli", "Importing your game files"},
                    {"pack_android.py", "Rewriting the game's code"}, {"rewrit", "Rewriting the game's code"}, {"patch_nso", "Rewriting the game's code"},
                    {"shader", "Translating shaders (the longest step)"}, {"split", "Reading the game's shaders"}, {"translat", "Translating shaders (the longest step)"},
                    {"done:", "Finishing"}};
                std::string ll = lower(l);
                for (auto &m : marks) if (ll.find(m.first) != std::string::npos) { jj.set_phase(m.second); break; }
                unsigned d = 0, t = 0; char ph[128];
                if (sscanf(l.c_str(), "progress %u %u %127[^\n]", &d, &t, ph) >= 2 && t) jj.progress = (float)d / (float)t;
                else { size_t pct = l.find('%'); if (pct != std::string::npos && pct >= 1 && pct <= 5) { float v = (float)atof(l.c_str()); if (v > 0 && v <= 100) jj.progress = v / 100.f; } }
            };
            // The shader step in worker processes (vk_android_build.py DMSH_VK_WORKER / DMSH_VK_WORKERS, as pack_android.py does on Windows): with threads of one
            // interpreter the Python half of each shader holds the GIL and the translation runs on about one core (FINAL FANTASY RESONANCE's 73,496 shaders took
            // hours). The library is the same; workers that do not start leave it to the threads, as before. "DMSH_VK_WORKERS=1" in the environment: threads only
            { long n = sysconf(_SC_NPROCESSORS_ONLN); if (n < 2) n = 2; if (n > 6) n = 6;
              const char *w = getenv("DMSH_VK_WORKERS");
              env.push_back("DMSH_VK_WORKER=" + P.python); env.push_back("DMSH_VK_WORKERS=" + std::string(w && *w ? w : std::to_string(n).c_str())); }
            int rc = job_run(j, argv, env, on_line);
            // A .nup the build reused whose code no longer reads whole ("segment decompresses to ... bytes, not the ... of the header: the file is damaged": Pokémon
            // Legends: Z-A, its .nup on the SD card damaged since the build that made it). The .nup is made again from the game's own files, once
            auto damaged = [&] { std::lock_guard<std::mutex> lk(j.mu); for (auto &e : j.lines) if (e.find("the file is damaged") != std::string::npos) return true; return false; };
            if (rc && !j.cancelled && !force && damaged()) {
                j.add_line("The game's .nup from an earlier build is damaged: making it again from your game files");
                { std::lock_guard<std::mutex> lk(j.mu); for (auto &e : j.lines) if (e.find("the file is damaged") != std::string::npos) e.replace(e.find("the file is damaged"), 19, "the copy is damaged");
                  j.errors.clear(); }
                auto at = std::find(argv.begin(), argv.end(), std::string("--"));
                argv.insert(at, "--force-nup");
                rc = job_run(j, argv, env, on_line);
                if (rc && !j.cancelled && damaged())
                    j.add_line("[RED] The game's code is damaged in your game files too (the base game, the update or the DLC): dump them again from the console, then build again");
            }
            // Oodle-compressed game files (Bayonetta 3's .pkz archives) for a game whose profile names no PC decoder (dm/games/<id>/pc_build.tsv): the Android app
            // decodes them with the game's own code, which needs the phone. The build runs once more with the bundled open-source ooz worker; pack_android.py takes
            // its output only when every shader key is the profile's, so a wrong decode stops the build instead of giving wrong shaders
            auto oodle = [&] { std::lock_guard<std::mutex> lk(j.mu); for (auto &e : j.lines) if (e.find("Oodle- or LZ5-compressed game files") != std::string::npos) return true; return false; };
            std::string ooz = P.engine + "/peanuts/.build/ooz/unoodle";
            if (rc && !j.cancelled && oodle() && is_file(ooz) && is_file(P.engine + "/dm/games/" + g.tid + "/shader_map.tsv")
                && std::none_of(env.begin(), env.end(), [](const std::string &e) { return e.rfind("DM_OODLE_OOZ=", 0) == 0; })) {
                j.add_line("The game's files are Oodle-compressed: building again with the bundled Oodle decoder");
                { std::lock_guard<std::mutex> lk(j.mu); j.errors.clear(); }
                env.push_back("DM_OODLE_OOZ=" + ooz);
                rc = job_run(j, argv, env, on_line);
            }
            if (rc) return rc;
            Game t = g; refresh_build(t);
            std::string pack = g.build_dir + "/" + g.tid + "-work/android-pack";
            if (!is_file(pack + "/pack.tsv")) { j.add_line("[RED] the builder finished without making " + pack + "/pack.tsv"); return 1; }
            { std::string o; run_capture({"rm", "-rf", live_lib_dir(g.tid)}, {}, o); }   // the shaders made while playing: the new library is made again (an experimental profile's takes them in)
            { std::string mk = code_mods_key(g.tid); write_file(g.build_dir + "/.pnl-built", P.engine_version + " " + std::to_string(g.version) + (mk.empty() ? "" : " " + mk) + (kit.empty() ? "" : " kit:" + kit) + "\n"); }
            // the title's icon the builder writes beside the .nup
            std::string icon = P.cache + "/icons/" + g.tid + ".png";
            if (!is_file(icon)) { std::string o; run_capture({"sh", "-c", "for f in \"$1\"/*.png; do [ -f \"$f\" ] && cp \"$f\" \"$2\" && break; done", "sh", g.build_dir, icon}, {}, o); }
            if (drop_old) {   // the game files of older builds (another update's, a cut-off import's), now that this one is whole
                refresh_build(t); std::vector<std::string> used = {g.base, trim(read_file(g.build_dir + "/asterwake/.aw-src"))}, gone;
                for (auto &u : g.updates) used.push_back(u.path); for (auto &d : g.dlcs) used.push_back(d);
                if (uint64_t n = t.nup.empty() ? 0 : storage_drop_old_nups(g.build_dir, g.tid, t.nup, used, gone); !gone.empty()) {
                    for (auto &f : gone) j.add_line("Deleted the old game file " + f);
                    j.add_line(human_size(n) + " free again");
                }
            }
            j.set_phase("Ready to play"); j.progress = 1.f;
            return 0;
        }});
}

// ---------- clocks ----------
static const char *CLOCKS_HELPER = "/etc/peanuts-native/pn-clocks";
// Whether a helper is there and may be run without a password: asked of the helper itself. (Its rule in /etc/sudoers.d cannot be looked for: on Fedora's kin, ArmadaOS too, only
// root may look into that folder, so both helpers always counted as missing.) A yes stays; a no is asked again after 5 seconds, as the pages ask on every frame
static bool helper_ok(const char *helper, std::atomic<int> &known, std::atomic<double> &at) {
    if (known == 1) return true; if (!is_file(helper)) return false; const double now = now_s(); if (known == 2 && now - at < 5) return false;
    std::string out; const bool ok = run_capture({"sudo", "-n", helper, "status"}, {}, out) == 0; at = now; known = ok ? 1 : 2; return ok;
}
static std::atomic<int> g_clocks_known{0}, g_gpumem_known{0}; static std::atomic<double> g_clocks_at{0}, g_gpumem_at{0};
void helpers_ask_again() { g_clocks_known = 0; g_gpumem_known = 0; }
bool clocks_helper_installed() { return helper_ok(CLOCKS_HELPER, g_clocks_known, g_clocks_at); }
std::string clocks_installer_path() {
    std::string src = read_file(P.share + "/install-max-clocks.sh");
    std::string dst = P.data + "/install-max-clocks.sh";
    write_file(dst, src); chmod(dst.c_str(), 0755); return dst;
}
void clocks(bool on) {
    if (!clocks_helper_installed()) return;
    std::string out; run_capture({"sudo", "-n", CLOCKS_HELPER, on ? "on" : "off"}, {}, out);
}

// The GPU's memory kept in RAM while a game runs, not moved out to swap: Xenoverse 2's models burst for good in long runs, with stalls in the driver; the first long run without it moved was clean (not proven yet)
static const char *GPU_HELPER = "/etc/peanuts-native/pn-gpu-memory";
bool gpu_memory_helper_installed() { return helper_ok(GPU_HELPER, g_gpumem_known, g_gpumem_at); }
bool gpu_memory_unset() { return C.get("gpu_keep", "1") == "1" && is_dir("/sys/module/msm") && !gpu_memory_helper_installed(); }
static std::string gpu_memory(const char *what) { std::string out; if (gpu_memory_helper_installed()) run_capture({"sudo", "-n", GPU_HELPER, what}, {}, out); return trim(out); }
static std::string gpu_memory_status() {
    std::string v = trim(read_file("/sys/module/msm/parameters/enable_eviction")); if (!v.empty()) return v;   // (root's alone on ArmadaOS: the helper reads it)
    v = gpu_memory("status"); return !v.empty() && (v.back() == 'Y' || v.back() == 'N') ? v.substr(v.size() - 1) : "";
}
static void gpu_memory_give() { std::thread([] { gpu_memory("free"); }).detach(); }
static void gpu_memory_hold() { if (C.get("gpu_keep", "1") == "1") gpu_memory("hold"); }

// ---------- play ----------
// The frame rate cap (as the Android app's Game settings › Frame rate cap and its in-game panel): one file a game, <data>/fps/<title id>, holding the stored cap
// (-2 = Game owned; on a frame-limit game 0 is 60 fps, on an fps_target game the game's own), absent for the default. peanuts-run's in-game menu writes it too
// (PNL_FPS_SAVE), so a pick there is the next start's
int g_display_hz = 60;
static std::string fps_file(const std::string &tid) { return P.data + "/fps/" + tid; }
std::string fps_choice(const std::string &tid) {
    std::string v = trim(read_file(fps_file(tid), 64));
    return std::regex_match(v, std::regex("-?[0-9]{1,3}")) ? v : "";
}
void fps_choice_set(const std::string &tid, const std::string &v) {
    if (v.empty()) { unlink(fps_file(tid).c_str()); return; }
    mkdirs(P.data + "/fps"); write_file(fps_file(tid), v + "\n");
}
const FpsCaps &fps_caps(const std::string &tid) {
    static std::map<std::string, FpsCaps> cache;
    auto it = cache.find(tid); if (it != cache.end()) return it->second;
    FpsCaps f; std::string out;
    if (run_capture({P.python, P.engine + "/pnl_tool.py", "fps-caps", tid}, tool_env(), out) == 0)
        for (auto &l : split(out, '\n')) {
            if (l.rfind("list ", 0) == 0) f.list = trim(l.substr(5));
            else if (l.rfind("default ", 0) == 0) f.dflt = trim(l.substr(8));
            else if (size_t t = l.find('\t'); t != std::string::npos) f.choices.push_back({trim(l.substr(0, t)), trim(l.substr(t + 1))});
        }
    return cache[tid] = f;
}

// Uncached GPU memory (DM_VK_GUEST_UNCACHED=1) by default only where the cached type showed stale data on Turnip + mainline msm
std::string guest_uncached_default(const std::string &tid) {
    return tid == "01003D200BAA2000"     // Mystery Dungeon DX: posed models (spikes) and text torn, the GPU reading the game's pools stale
        || tid == "01006B601380E000"     // Kirby's Return to Dream Land Deluxe: its shader programs' control sections read as garbage, then a crash
        ? "1" : "0";
}

// Games whose own Unreal allocator the build keeps (scripts/patch_upstream.py, patch_nso.py PNL_UE_OWN_MALLOC): part of the build's stamp, so a game built before asks for a build
bool pso_async_on(const std::string &tid) {
    if (!C.kv.count(tid + ".pso_async")) { std::string v = best_fix(tid, "pso_async"); if (!v.empty()) return v == "1"; }   // a game that draws wrong with them (data/best.tsv)
    if (tid == "0100C9C00E25C000" && !C.kv.count(tid + ".pso_async")) return false;   // see play_start
    return C.game(tid, "pso_async", "1") == "1";
}
static bool ue_own_malloc(const std::string &tid) { return tid == "0100606026F12000"; }
std::string latest_capture(const std::string &tid) {
    std::string dir = P.data + "/captures", best; time_t bt = 0;
    if (DIR *d = opendir(dir.c_str())) { while (dirent *e = readdir(d)) { std::string n = e->d_name;
        if (n.rfind(tid + "-", 0) != 0 || n.size() < 8 || n.compare(n.size() - 7, 7, ".nvncap") != 0) continue;
        struct stat st; std::string f = dir + "/" + n; if (stat(f.c_str(), &st) == 0 && st.st_mtime >= bt) { bt = st.st_mtime; best = f; } } closedir(d); }
    return best;
}
// Asterwake's run-time shader layer while the game runs (the Linux side of its Android LayerService): every 3 s the requests in <layer>/req; when there are ones
// not built and none came in the last check, shader_layer.py builds them (at the lowest priority, two workers) into the layer the host maps once a second. A run
// builds a batch: it runs again until every request is settled, or a run settles no more than the last. One worker at a time; it ends with the game
static std::atomic<bool> g_layer_busy{false};
static void aw_layer_start(pid_t pid, const Game &g) {
    if (g_layer_busy.exchange(true)) return;
    std::string root = aw_layer_dir(g), log = P.logs + "/" + g.tid + "-shader-layer.log", T = g.tid;
    for (auto &c : T) c = (char)toupper((unsigned char)c);
    std::vector<std::string> env = tool_env();
    env.push_back("DM_GAME=" + T); if (aw_generic(g.tid)) env.push_back("DM_GAMES_DIR=" + aw_dir(g) + "/profiles");   // (the profile the build used)
    env.push_back("XLATE=" + P.cherry + "/dm/gfx/tools/dmsh_xlate_bin/dmsh_xlate-linux"); env.push_back("SPIRV_VAL=" + P.bin + "/spirv-val");
    env.push_back("J=2"); env.push_back("DMSH_VK_PROC_WORKERS=1"); env.push_back("DMSH_VK_PROCS=2"); env.push_back("TMPDIR=" + P.cache + "/tmp");
    std::vector<std::string> argv = {"nice", "-n", "19", P.python, P.cherry + "/dm/gfx/tools/shader_layer.py", "--game", T, "--root", root, "--build", "--live"};
    std::thread([pid, root, log, env, argv] {
        size_t last = (size_t)-1, ran_at = (size_t)-1; long todo_last = -1; bool more = false;
        while (kill(pid, 0) == 0) {
            size_t n = shader_files(root + "/req", ".ctl");
            if (n && n == last && (n != ran_at || more) && !g_mem_tight) {
                std::string out; auto t0 = std::chrono::steady_clock::now();
                int rc = run_capture(argv, env, out);
                long ms = (long)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
                if (FILE *f = fopen(log.c_str(), "a")) { fprintf(f, "%s %zu requests, %ld s, exit %d\n%s\n", now_stamp().c_str(), n, ms / 1000, rc, out.c_str()); fclose(f); }
                long todo = -1; size_t k = out.find(" new of the "); if (k != std::string::npos) todo = atol(out.c_str() + k + 12);   // ("N shaders (M new of the T not built yet": T)
                more = rc == 0 && todo > 0 && (n != ran_at || todo < todo_last || todo_last < 0) && out.find("every one settled") == std::string::npos;
                ran_at = n; todo_last = more ? todo : -1;
            }
            last = n;
            for (int i = 0; i < 30 && kill(pid, 0) == 0; i++) usleep(100000);
        }
        g_layer_busy = false;
    }).detach();
}
// A Switch 2 game: Cherry Native's engine for it (P.cherry_bin/nxhost_<title id>), started in its pack folder with the paths its Linux README names
// ---------- players (core.hpp) ----------
static std::string g_player_forced; static bool g_player_is_forced = false;
std::vector<Player> players() {
    std::vector<Player> r = {{"", "", 0, ""}};
    for (auto &l : split(read_file(P.data + "/profiles.tsv"), '\n')) {
        auto f = split(l, '\t'); if (f.size() < 2) continue;   // id, name, colour, picture
        std::string pic = f.size() > 3 && f[3].find('/') == std::string::npos && f[3][0] != '.' ? f[3] : "";
        std::string id = f[0], name = player_clean(f[1]); int col = f.size() > 2 ? (atoi(f[2].c_str()) % PLAYERS_MAX + PLAYERS_MAX) % PLAYERS_MAX : (int)r.size() % PLAYERS_MAX;
        if (id.empty()) { r[0].name = name; r[0].colour = f.size() > 2 ? col : 0; r[0].picture = pic; continue; }
        if (id.find('/') != std::string::npos || id[0] == '.' || name.empty()) continue;
        bool dup = false; for (auto &p : r) dup |= p.id == id;
        if (!dup && (int)r.size() < PLAYERS_MAX) r.push_back({id, name, col, pic});
    }
    return r;
}
static bool players_write(const std::vector<Player> &v) {
    std::string s; for (auto &p : v) s += p.id + "\t" + p.name + "\t" + std::to_string(p.colour) + "\t" + p.picture + "\n";
    std::string f = P.data + "/profiles.tsv";   // whole or not at all: a cut list would hide someone's saves
    return write_file(f + ".new", s) && read_file(f + ".new") == s && rename((f + ".new").c_str(), f.c_str()) == 0;
}
Player player_now() {
    auto v = players(); std::string id = g_player_is_forced ? g_player_forced : C.get("player", "");
    for (auto &p : v) if (p.id == id) return p;
    return v[0];
}
bool player_pick(const std::string &id) { for (auto &p : players()) if (p.id == id) { if (C.get("player", "") != id) C.set("player", id); return true; } return false; }
bool player_force(const std::string &name) {
    auto v = players();
    for (auto &p : v) if (lower(p.label()) == lower(trim(name))) { g_player_forced = p.id; g_player_is_forced = true; return true; }
    for (auto &p : v) if (!p.id.empty() && p.id == name) { g_player_forced = p.id; g_player_is_forced = true; return true; }
    return false;
}
std::string player_clean(const std::string &name) {
    std::string s; for (char c : name) s += (unsigned char)c < 32 || c == 127 ? ' ' : c;
    s = trim(s);
    if (s.size() > 32) { size_t n = 32; while (n && ((unsigned char)s[n] & 0xC0) == 0x80) n--; s = trim(s.substr(0, n)); }   // cut between characters
    return s;
}
static bool player_name_ok(const std::vector<Player> &v, const std::string &id, const std::string &name, std::string &why) {
    if (name.empty()) { why = "Give the player a name."; return false; }
    for (auto &p : v) if (p.id != id && lower(p.label()) == lower(name)) { why = "There is already a player called " + p.label() + "."; return false; }
    return true;
}
int player_free_colour() {
    auto v = players();
    for (int c = 0; c < PLAYERS_MAX; c++) { bool used = false; for (auto &p : v) used |= p.colour == c; if (!used) return c; }
    return 0;
}
bool player_add(const std::string &name, std::string &why, int colour) {
    auto v = players(); std::string n = player_clean(name);
    if ((int)v.size() >= PLAYERS_MAX) { why = "There can be " + std::to_string(PLAYERS_MAX) + " players, as on a Switch."; return false; }
    if (!player_name_ok(v, "\n", n, why)) return false;
    std::string base; for (char c : lower(n)) if ((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9')) base += c; else if (!base.empty() && base.back() != '-') base += '-';
    while (!base.empty() && base.back() == '-') base.pop_back();
    if (base.empty() || base == "removed" || base == "pictures" || base == "image") base = "player";
    std::string id = base;   // a folder nobody has, whatever is in there already
    auto taken = [&](const std::string &x) { for (auto &p : v) if (p.id == x) return true; return is_dir(P.data + "/profiles/" + x); };
    for (int i = 2; taken(id); i++) id = base + "-" + std::to_string(i);
    v.push_back({id, n, colour < 0 ? player_free_colour() : colour % PLAYERS_MAX, ""});
    if (!mkdirs(P.data + "/profiles/" + id + "/saves") || !players_write(v)) { why = "The player could not be written to " + P.data + "."; return false; }
    return true;
}
bool player_edit(const std::string &id, const std::string &name, int colour, std::string &why) {
    auto v = players(); std::string n = player_clean(name);
    if (!player_name_ok(v, id, n, why)) return false;
    for (auto &p : v) if (p.id == id) { p.name = n; p.colour = colour % PLAYERS_MAX; }
    if (!players_write(v)) { why = "The change could not be written to " + P.data + "."; return false; }
    return true;
}
bool player_picture(const std::string &id, const std::string &file) {
    auto v = players(); std::string old; bool any = false;
    for (auto &p : v) if (p.id == id) { old = p.picture; p.picture = file; any = true; }
    if (!any || !players_write(v)) return false;
    if (old != file) picture_drop(old);
    return true;
}
bool player_remove(const std::string &id, std::string &kept) {
    if (id.empty()) return false;
    auto v = players(), w = v; w.erase(std::remove_if(w.begin(), w.end(), [&](const Player &p) { return p.id == id; }), w.end());
    if (w.size() == v.size()) return false;
    std::string from = P.data + "/profiles/" + id; kept = P.data + "/profiles/removed/" + id + "-" + now_stamp();
    if (is_dir(from)) { mkdirs(P.data + "/profiles/removed"); if (rename(from.c_str(), kept.c_str())) return false; } else kept.clear();
    if (!players_write(w)) { if (!kept.empty()) rename(kept.c_str(), from.c_str()); return false; }
    for (auto &p : v) if (p.id == id) picture_drop(p.picture);
    if (C.get("player", "") == id) C.set("player", "");
    return true;
}
std::string player_data() { Player p = player_now(); if (p.id.empty()) return P.data; std::string d = P.data + "/profiles/" + p.id; mkdirs(d + "/saves"); return d; }
bool player_ask() { return !g_player_is_forced && C.get("player_ask", "1") == "1" && players().size() > 1; }
// The name games show for the player (nn::account's nickname). One user only, the host's fixed one, whoever plays: each player's save folder is a console of its own to the
// game, so what a game keeps for the whole console (Animal Crossing's island, Mario Kart 8's common save) is each player's own too. Nobody named: "Player", as before
static void player_env(std::vector<std::string> &env) {
    static const char *const UID = "78626c000000000153574e4154495645";   // the host's fixed user (hle_account.c k_uid)
    Player p = player_now();
    if (std::string d = player_image_dir(p, UID); !d.empty()) env.push_back("DM_USER_IMAGES=" + d);
    if (p.name.empty() && p.id.empty()) return;
    std::string n; char b[4]; for (unsigned char c : p.name) if (isalnum(c)) n += (char)c; else { snprintf(b, sizeof b, "%%%02X", c); n += b; }
    env.push_back(std::string("DM_USERS=") + UID + ":" + n);
}

static pid_t play_start_s2(const Game &g, std::string &log_path, std::string &error) {
    std::string host = aw_host(g.tid);
    if (host.empty()) { error = "This release has no Asterwake engine for " + g.tid + "."; return -1; }
    if (g.pack_dir.empty()) { error = "This game is not built yet."; return -1; }
    std::string src = g.base;
    if (!(g.cat && g.cat->s2)) { src = trim(read_file(aw_dir(g) + "/.aw-src")); if (src.empty() || !(is_file(src) || is_dir(src))) { error = "The game files this build was made from are gone: press Build again."; return -1; } }
    std::string out; std::vector<std::string> env; std::string save_id = g.tid;
    std::vector<std::string> la = {P.python, P.engine + "/pnl_tool.py", "s2-launch", g.pack_dir, src, P.data};
    if (aw_generic(g.tid)) la.push_back("generic");   // a pack made with Asterwake's own profile: its runtime part for the shared host (game.generic.tsv)
    int rc = run_capture(la, tool_env(), out);
    for (auto &l : split(out, '\n')) {
        if (l.rfind("error: ", 0) == 0) { error = l.substr(7); return -1; }
        if (l.rfind("PNL_SAVE_ID=", 0) == 0) save_id = l.substr(12);
        if (l.find('=') != std::string::npos && (l.rfind("DM_", 0) == 0 || l.rfind("PNL_", 0) == 0)) env.push_back(l);
    }
    if (rc) { error = "The game could not be prepared (" + std::to_string(rc) + "): " + trim(out); return -1; }
    std::string save = player_data() + "/saves/" + save_id, temp = P.data + "/temp/" + g.tid, root = P.data + "/root", tmp = P.cache + "/tmp", hm = P.data + "/s2-home";
    mkdirs(save); mkdirs(temp); mkdirs(root); mkdirs(tmp); mkdirs(hm);
    env.insert(env.end(), {"DM_SAVE=" + save, "DM_TEMP=" + temp, "DM_ROOT=" + root, "TMPDIR=" + tmp, "HOME=" + hm,
                           "DM_BUILD_COMMIT=peanuts-native-linux " + P.version + " asterwake " + trim(read_file(P.cherry_src + "/CHERRY_COMMIT")).substr(0, 12)});
    player_env(env);
    std::string fw = P.data + "/firmware/fonts";
    if (is_file(fw + "/standard.ttf")) { env.push_back("DM_SHARED_FONT=" + fw + "/standard.ttf"); if (is_file(fw + "/nintendo_ext.ttf")) env.push_back("DM_SHARED_FONT_EXT=" + fw + "/nintendo_ext.ttf"); }
    { std::string drv = C.game(g.tid, "gpu_driver", C.get("gpu_driver", "system"));
      std::string icd = P.share + "/turnip/" + drv + "/freedreno_icd.json";
      if (drv != "system" && is_file(icd)) { env.push_back("VK_DRIVER_FILES=" + icd); env.push_back("VK_ICD_FILENAMES=" + icd); } }
    // Cherry's Linux notes (linux/README.md): no swap on a 12 GB handheld: the texture cache held at 2300 MB; a cache prune that does not hold a frame for a second
    { long pages = sysconf(_SC_PHYS_PAGES), psz = sysconf(_SC_PAGE_SIZE);
      if (pages > 0 && psz > 0 && (double)pages * psz < 14.0 * 1073741824.0) env.push_back("DM_VK_IMG_LIMIT_MB=2300"); }
    env.push_back("DM_VK_PRUNE_MS=3");
    // Splatoon Raiders, as Alpine sets it (ci/aw/patch_raiders.py): render target caches held by the picture and not its address, images drawn over let go with a limit on the time
    // that takes, small submissions while the GPU waits, a short wait at a contended lock, and its cheaper descriptor and view bookkeeping. The game's own extra settings win
    if (g.tid == "0400380020056000") env.insert(env.end(), {"DM_VK_RT_SERIAL=1", "DM_VK_IMG_SUPERSEDE=1", "DM_VK_IMG_SUP_MS=2", "DM_VK_CRUMBS=1", "DM_VK_CHUNK_DRY=48", "DM_OOT_SHORT_YIELD=1", "DM_VK_REPLAY_HOT=1", "DM_VK_TEX_SCOPED=1", "DM_VK_PUSH_DELTA=1", "DM_QOS_MAP=1", "DM_VK_IMG_LIMIT_WS=30",
        // a GPU reset is gone past as on Android (ci/aw/pnl_gpureset.c); Mesa picks tiles or memory for each pass by the time both take; one frame in 900 timed by pass for the log
        "PNL_RESET_GO_ON=4", "TU_AUTOTUNE_ALGO=profiled", "DM_VK_GPUPROF=900"});
    // A game whose speed follows its measured frame rate (Donkey Kong Bananza, Splatoon Raiders), as Asterwake's own launcher starts it: shown on the screen's own tick, up to 60. Without
    // these the game waits out its own longer interval when a frame comes late
    if (("\n" + read_file(g.pack_dir + "/game.tsv")).find("\nfps_decouple\tsead") != std::string::npos) env.insert(env.end(), {"PNL_PACED=1", "DM_PRESENT_INTERVAL=display", "DM_PRESENT_HZ=60", "DM_FPS_TARGET=0", "DM_FPS_LIMIT=60"});
    std::string mode = C.game(g.tid, "console_mode", "auto"); if (mode == "handheld") env.push_back("DM_OPMODE=0"); else if (mode == "docked") env.push_back("DM_OPMODE=1");
    // Game resolution: a Switch 2 game that sizes its scenes by the console's graphics scale; its size sets the scale and the mode together (over Console mode)
    { std::string want = C.game(g.tid, "graphics_scale", "");
      if (!want.empty()) for (auto &r : aw_resolutions(g.tid)) if (r.size == want) {
          env.erase(std::remove_if(env.begin(), env.end(), [](const std::string &e) { return e.rfind("DM_OPMODE=", 0) == 0; }), env.end());
          env.push_back("DM_GRAPHICS_SCALE=" + std::to_string(r.scale)); env.push_back(std::string("DM_OPMODE=") + (r.handheld ? "0" : "1")); break; } }
    // RAM saver: big pools in a file is this engine's default already on a handheld with 12 GB, so here it also leaves the finest level out of large textures (a quarter of
    // their memory each) and holds the texture cache lower
    if (C.game(g.tid, "ram_saver", "0") == "1") {
        for (auto &e : env) if (e.rfind("DM_VK_IMG_LIMIT_MB=", 0) == 0) e = "DM_VK_IMG_LIMIT_MB=1600";
        env.push_back("DM_MEM_FILEBACK=1"); env.push_back("DM_MEM_FILEBACK_KINDS=shader,texture"); env.push_back("DM_VK_TEX_SOFT=1"); }
    { std::string l = C.game(g.tid, "language", ""); if (l.empty()) l = system_lang_code(); if (!l.empty()) env.push_back("DM_LANG=" + l); }
    // The bottom screen: the same companion package Peanuts uses (Game settings › Companion package; converted Android modules run on libpnl_bionic.so, which
    // LD_LIBRARY_PATH below finds), put in place as for Peanuts and shown by Asterwake on the Thor's lower panel (linux/host/companion_panel.c: Gamescope's lease)
    { bool on = C.game(g.tid, "bottom_screen", "1") == "1"; std::string why;
      if (on && companion_install(g, &why)) { env.push_back("NX_COMPANION=" + g.build_dir + "/" + g.tid + "-work/peanuts/DualScreen-" + g.tid); env.push_back("NX_COMPANION_PANEL=auto"); 
          if (C.get("bottom_stats", "1") == "1") env.push_back("PNL_BOTTOM_STATS=1"); }   // (the stats page when it does not load)
      else if (on && own_companion(g.tid)) {   // the port's own page (ci/aw/pnl_starfox.c, pnl_raiders.cpp); the stats page should it not start
          mkdirs(P.data + "/companion-data"); bool ra = g.tid == "0400380020056000"; env.push_back(ra ? "PNL_COMPANION=raiders" : "PNL_COMPANION=starfox"); env.push_back((ra ? "PNL_RAIDERS_SAVE=" : "PNL_STARFOX_SAVE=") + P.data + "/companion-data/" + (ra ? "raiders.txt" : "starfox.txt")); env.push_back("NX_COMPANION_PANEL=auto");
          if (C.get("bottom_stats", "1") == "1") env.push_back("PNL_BOTTOM_STATS=1"); }
      else if (on && C.get("bottom_stats", "1") == "1") { env.push_back("PNL_BOTTOM_STATS=1"); env.push_back("NX_COMPANION_PANEL=auto"); }   // no companion: the stats page there, as on Peanuts (ci/aw/pnl_aw_stats.c)
      else { env.push_back("NX_COMPANION_PANEL=0"); if (on) fprintf(stderr, "[launcher] %s: no companion on Asterwake: %s\n", g.tid.c_str(), why.c_str()); } }
    // Shaders while it plays: the run-time layer (aw_layer_start builds what the host asks for), and the shaders it lacked saved for the next build (aw_dump_dir)
    { bool have = false; for (auto &e : env) if (e.rfind("DM_VK_LAYER_DIR=", 0) == 0) have = true;
      if (!have) { mkdirs(aw_layer_dir(g) + "/req"); env.push_back("DM_VK_LAYER_DIR=" + aw_layer_dir(g)); } }
    { bool have = false; for (auto &e : env) if (e.rfind("DM_NVN_SHDUMP=", 0) == 0) have = true;
      if (!have) { mkdirs(aw_dump_dir(g)); env.push_back("DM_NVN_SHDUMP=" + aw_dump_dir(g)); } }
    // Rhythm Heaven Groove's Yum Bot song asks for two corrupt images that crash the Thor's Turnip: refused, as on Peanuts (ci/build_s2.sh puts the same wrapper in)
    if (g.tid == "0100D9F01D474000") env.push_back("PNL_IMG_GUARD=1");
    // the in-game menu (ci/aw/pnl_aw_menu.c): its title, its A / B by the layout, its highlight colour, as peanuts-run gets them
    env.push_back("PNL_TITLE=" + g.name); env.push_back("PNL_LAYOUT=" + C.game(g.tid, "layout", "switch"));
    if (int a = ui_accent(); a >= 0) { char t[24]; snprintf(t, sizeof t, "PNL_ACCENT=%06x", a); env.push_back(t); }
    env.push_back("PNL_THEME=" + ui_theme()); unlink(notice_path().c_str()); env.push_back("PNL_NOTICE=" + notice_path());
    fps_cap_env(g, env);
    shelf_play_env(g, env);   // power, screenshots, the button map, cheats
    for (auto &l : split(C.get(g.tid + ".env"), '\n')) { std::string t = trim(l); if (!t.empty() && t[0] != '#' && t.find('=') != std::string::npos) env.push_back(t); }   // extra lines win
    log_path = P.logs + "/" + g.tid + "-" + now_stamp() + ".log";
    int fd = open(log_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_APPEND | O_CLOEXEC, 0644);   // append: mem_guard writes to it too
    if (fd < 0) { error = "Cannot write the log " + log_path; return -1; }
    std::string head = "Peanuts Native " + P.version + " (Switch 2: Asterwake " + trim(read_file(P.cherry_src + "/CHERRY_COMMIT")).substr(0, 12) + ") — " + g.name + " [" + g.tid + "] " + version_display(g.version) + "\n";
    for (auto &e : env) head += "  " + log_env_line(e) + "\n";
    if (write(fd, head.data(), head.size()) < 0) {}
    gpu_memory_hold(); if (power_of(g.tid) == "full") clocks(true);
    std::vector<std::string> e2 = env; e2.push_back("LD_LIBRARY_PATH=" + dirname_of(P.bin) + "/lib" + (getenv("LD_LIBRARY_PATH") ? std::string(":") + getenv("LD_LIBRARY_PATH") : ""));
    { std::string m = mem_start() + "\n"; if (write(fd, m.data(), m.size()) < 0) {} }
    pid_t pid = spawn({"sh", "-c", "cd \"$1\" && exec \"$2\" \"$1\"", "sh", g.pack_dir, host}, e2, fd, true);
    close(fd);
    if (pid < 0) { error = "The Switch 2 engine did not start."; clocks(false); gpu_memory("free"); return -1; }
    mem_guard(pid, log_path);
    shelf_play_begin(g);
    aw_layer_start(pid, g);
    return pid;
}
// ---------- shaders made while the game runs ----------
static std::string live_dump_dir(const Game &g) { return g.cat && g.cat->provisional ? provisional_dir() + "/" + g.tid + ".shdump" : P.data + "/shdump/" + g.tid; }
// The live shader worker, while the game runs: every 3 s the shaders the host saved (a .code and a .ctl each); when there are new ones and none came in the last
// check, pnl_tool.py live-shaders translates those that no library has yet (at the lowest priority, on two cores) into a library the host opens as it plays.
// One worker at a time; it ends with the game (a translation it started still finishes: the next start opens its library)
static std::atomic<bool> g_live_busy{false};
static void live_shaders_start(pid_t pid, const Game &g, const std::string &dump) {
    if (g_live_busy.exchange(true)) return;
    std::string prof = g.cat && g.cat->provisional && is_file(provisional_dir() + "/" + g.tid + "/game.tsv") ? provisional_dir() + "/" + g.tid : P.engine + "/dm/games/" + g.tid;
    std::string lib = "-";   // the game's own library: the pack's newest shaders/v-*/dmsh_vk.lib
    { time_t bt = 0; std::string sd = g.pack_dir + "/shaders";
      if (DIR *d = opendir(sd.c_str())) { while (dirent *e = readdir(d)) { std::string n = e->d_name; if (n.rfind("v-", 0) != 0) continue;
          std::string f = sd + "/" + n + "/dmsh_vk.lib"; struct stat st; if (stat(f.c_str(), &st) == 0 && st.st_mtime >= bt) { bt = st.st_mtime; lib = f; } } closedir(d); } }
    std::string live = live_lib_dir(g.tid), log = P.logs + "/" + g.tid + "-live-shaders.log";
    std::vector<std::string> env = tool_env(); env.push_back("DM_GAME=" + prof); env.push_back("J=2"); env.push_back("TMPDIR=" + P.cache + "/tmp");
    std::thread([pid, dump, lib, live, log, env] {
        std::set<std::string> done; size_t last = (size_t)-1;
        while (kill(pid, 0) == 0) {
            std::set<std::string> have;
            if (DIR *d = opendir(dump.c_str())) { while (dirent *e = readdir(d)) { std::string n = e->d_name;
                if (n.size() > 5 && n.compare(n.size() - 5, 5, ".code") == 0 && is_file(dump + "/" + n.substr(0, n.size() - 5) + ".ctl")) have.insert(n); } closedir(d); }
            bool fresh = false; for (auto &n : have) if (!done.count(n)) { fresh = true; break; }
            if (fresh && have.size() == last && !g_mem_tight) {   // new shaders, and none came since the last check: the game is past the place that wanted them
                std::string out; auto t0 = std::chrono::steady_clock::now();
                int rc = run_capture({"nice", "-n", "19", P.python, P.engine + "/pnl_tool.py", "live-shaders", dump, lib, live}, env, out);
                long ms = (long)std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
                std::string head = now_stamp() + " " + std::to_string(have.size()) + " saved shaders, " + std::to_string(ms / 1000) + " s, exit " + std::to_string(rc) + "\n";
                if (FILE *f = fopen(log.c_str(), "a")) { fputs(head.c_str(), f); fputs(out.c_str(), f); fputs("\n", f); fclose(f); }
                done = have;   // a shader the translator refused is not tried again in this run
            }
            last = have.size();
            for (int i = 0; i < 30 && kill(pid, 0) == 0; i++) usleep(100000);
        }
        g_live_busy = false;
    }).detach();
}
// A start line as the log shows it: logs get shared, so an online room's code, its key, the host's internet address and the Rustendo player stay out
static std::string log_env_line(const std::string &e) {
    for (const char *k : {"DM_COOP_ROOM=", "PNL_ONLINE_CODE=", "PN_NEXTENDO_PID=", "PN_NEXTENDO_COUNTRY=", "PN_NEXTENDO_TOKEN="}) if (e.rfind(k, 0) == 0 && e.size() > strlen(k)) return std::string(k) + "(hidden)";
    if (e.rfind("DM_COOP=join:", 0) == 0) return "DM_COOP=join:(hidden)";
    return e;
}
pid_t play_start(const Game &g, std::string &log_path, std::string &error, const std::string &replay) {
    if (aw_mode(g)) return play_start_s2(g, log_path, error);
    const auto &source = g.direct_manifest.empty() ? g.nup : g.direct_manifest;
    if (g.pack_dir.empty() || source.empty()) { error = "This game is not built yet."; return -1; }
    // a build made with a downloaded kit is played with that kit's settings, also after the build engine was copied again (kits.cpp)
    if (std::string k = kit_in_use(g.tid); !k.empty() && (trim(read_file(g.build_dir + "/.pnl-built")) + " ").find(" kit:" + k + " ") != std::string::npos) if (std::string kw = kit_place(g.tid); !kw.empty()) fprintf(stderr, "[launcher] %s: %s\n", g.tid.c_str(), kw.c_str());
    std::string out;
    // the frame rate: the game's stored cap (Game settings or the in-game menu), and the screen's refresh rate (caps above 60, display-paced games)
    mkdirs(P.data + "/fps");
    std::vector<std::string> tenv = tool_env();
    if (C.game(g.tid, "fps_patch", "0") == "1" && C.game(g.tid, "profile_fps", "1") == "1") tenv.push_back("PNL_FPS_PATCH=1");
    int rc = run_capture({P.python, P.engine + "/pnl_tool.py", "launch", g.pack_dir, source, P.data, "--fps", fps_choice(g.tid), "--hz", std::to_string(g_display_hz)}, tenv, out);
    std::vector<std::string> env; std::string save_id = g.tid;
    // Game settings › Profile frame rate off: none of the frame rate lines pnl_tool.py makes from the profile (profile_env), the game's own rate as before
    const bool pfps = C.game(g.tid, "profile_fps", "1") == "1";
    static const char *const FPS_KEYS[] = {"DM_FPS_TARGET=", "DM_FPS_LIMIT=", "DM_FPSLOCKER", "DM_PRESENT_INTERVAL=", "DM_PRESENT_HZ=", "DM_VSYNC_HZ=",
                                           "DM_FPS_DECOUPLE=", "DM_FPS_ELAPSED_STEP=", "DM_MAIN_HANDOFF_NOTIFY=", "PNL_FPS_LIST=", "PNL_FPS_CHOICES="};
    for (auto &l : split(out, '\n')) {
        if (l.rfind("error: ", 0) == 0) { error = l.substr(7); return -1; }
        if (!pfps) { bool f = false; for (auto *k : FPS_KEYS) if (l.rfind(k, 0) == 0) f = true; if (f) continue; }
        if (l.rfind("PNL_SAVE_ID=", 0) == 0) save_id = l.substr(12);
        if (l.find('=') != std::string::npos && (l.rfind("DM_", 0) == 0 || l.rfind("PNL_", 0) == 0)) env.push_back(l);
    }
    if (rc) { error = "The game could not be prepared (" + std::to_string(rc) + "): " + trim(out); return -1; }
    // off: said to the host too, which takes the profile's own rows where no line says otherwise (The Witcher 3 stayed at 60)
    if (!pfps) { env.push_back("DM_PRESENT_INTERVAL=game"); env.push_back("DM_FPS_LIMIT=0"); }
    // Frame rate limit: not for a game on the frame limit list, whose Frame rate cap (above, --fps) is the same limiter with its FPSLocker rows and Game owned
    if (!pfps || fps_caps(g.tid).list != "limit") fps_cap_env(g, env);
    std::string save = player_data() + "/saves/" + save_id, temp = P.data + "/temp/" + g.tid, root = P.data + "/root", tmp = P.cache + "/tmp";
    mkdirs(save); mkdirs(temp); mkdirs(root); mkdirs(tmp);
    env.insert(env.end(), {"DM_SAVE=" + save, "DM_TEMP=" + temp, "DM_ROOT=" + root, "TMPDIR=" + tmp, "DM_FONT_DIR=" + P.data + "/fonts",
                           "DM_BUILD_COMMIT=peanuts-native-linux " + P.version, "PNL_TITLE=" + g.name});
    player_env(env);
    // mods: the romfs folders of the mods that are on, first one wins (the host's DM_ROMFS_OVERLAY; the companion reads the same files)
    { std::string ov; for (auto &m : mods_of(g.tid)) if (m.enabled && m.romfs && m.dir.find(':') == std::string::npos) ov += (ov.empty() ? "" : ":") + m.dir + "/romfs";
      if (!ov.empty()) env.push_back("DM_ROMFS_OVERLAY=" + ov); }
    // the bottom screen: the game's companion package in place, or off
    if (C.game(g.tid, "bottom_screen", "1") == "1" && companion_install(g)) {
        env.push_back("PNL_BOTTOM_LOG=" + P.logs + "/" + g.tid + "-bottom.log");
        if (C.get("bottom_stats", "1") == "1") env.push_back("PNL_BOTTOM_STATS=1");   // a companion that does not load: the stats page in its place, not an empty screen
    } else {
        env.push_back("PN_COMPANION=off");
        // no companion: the stats page there instead (Settings > Bottom screen stats; the game's own Bottom screen switch off leaves the screen alone)
        if (C.game(g.tid, "bottom_screen", "1") == "1" && C.get("bottom_stats", "1") == "1") {
            env.push_back("PNL_BOTTOM_STATS=1"); env.push_back("PNL_BOTTOM_LOG=" + P.logs + "/" + g.tid + "-bottom.log");
        }
    }
    std::string fw = P.data + "/firmware/fonts";
    if (is_file(fw + "/standard.ttf")) { env.push_back("DM_SHARED_FONT=" + fw + "/standard.ttf"); if (is_file(fw + "/nintendo_ext.ttf")) env.push_back("DM_SHARED_FONT_EXT=" + fw + "/nintendo_ext.ttf"); }
    if (is_file(P.data + "/firmware/miimodel/ShapeHigh.dat")) env.push_back("DM_MII_MODEL=" + P.data + "/firmware/miimodel");
    // the game's settings (Game settings in the launcher), each with its global default
    // "Android's way" (a game setting, off by default): none of this port's own graphics and memory defaults below, and the host's Linux-only changes that have a
    // switch turned back to upstream's behavior (texel buffers read as upstream reads them, pool memory given back as upstream gives it back), so a game runs as
    // Peanuts Native runs it on Android, as far as Linux allows: the GPU driver (Turnip, not Qualcomm's), the C library's malloc and Unreal's allocator (kept: the
    // host heap on glibc is not Android's either) stay this port's
    const bool aw = C.game(g.tid, "android_way", "0") == "1";
    if (aw) { env.push_back("PNL_TBUF_OPAQUE=0"); env.push_back("PNL_UNPLACE_OPEN=1"); }
    // Mesa 26.3's Turnip draws some games' scenery wrong from pipelines linked out of graphics pipeline libraries (Mystery Dungeon DX: the world broken, the
    // Pokémon fine; DM_VK_GPL=0 fixed it on the Thor). Whole pipelines instead, on Linux by default; "DM_VK_GPL=1" in a game's extra environment turns them back on
    if (!aw) env.push_back("DM_VK_GPL=0");
    // The game's GPU pools in CPU-cached memory, as on Android. Uncached memory (DM_VK_GUEST_UNCACHED=1) only for the games that showed stale data with the
    // cached type on Turnip + mainline msm (guest_uncached_default): for every game it made each CPU read of the game's pools go to RAM, and CPU-bound games lost a third to
    // more than half their frame rate (Odin 3, Eco profile: Kirby and the Forgotten Land 26.5 -> 60 fps, ASTRAL CHAIN 38 -> 60, same scene).
    // Game settings › Uncached GPU memory (not with Android's way) turns it on or off for each game (on by default only for the games in guest_uncached_default); a
    // "DM_VK_GUEST_UNCACHED" line in a game's extra environment comes later and wins
    if (!aw && C.game(g.tid, "guest_uncached", guest_uncached_default(g.tid)) == "1") env.push_back("DM_VK_GUEST_UNCACHED=1");
    // Game settings › Large audio chunks: the original port's way (1024-frame chunks, the host's feeder ring: Octopath Traveler 0 and Final Fantasy on the Thor)
    // instead of this fork's default, PipeWire's quantum forced to 256 while the game plays (Sparking! ZERO on the Odin 3: 0 underruns). Off for every game
    // unless turned on; a PNL_AUDIO_FORCE_QUANTUM line in a game's extra environment comes later and wins
    if (C.game(g.tid, "audio_large_chunks", "0") == "1") env.push_back("PNL_AUDIO_FORCE_QUANTUM=0");
    // Every game too (first found in Mystery Dungeon DX, then FINAL FANTASY RESONANCE: text and sprites scrambled, models bursting into spikes and flickering
    // the longer it ran): the texture pool reads off, and compute work (skinning, particles) not run beside the draws. "DM_VK_POOL_FB=1" / "DM_VK_CS_ASYNC=1"
    // in a game's extra environment turn them back on
    // Rhythm Heaven Groove keeps the texture pool reads on (upstream's default, as it plays on Android): with them off, a texture its shaders read only through the pool
    // is never made and reads as nothing (the Yum Bot game: no bot, words missing)
    if (!aw) { env.push_back(g.tid == "0100D9F01D474000" ? "DM_VK_POOL_FB=1" : "DM_VK_POOL_FB=0"); env.push_back("DM_VK_CS_ASYNC=0"); }
    // Copies into a texture are mirrored into its storage in the game's memory (upstream's default) in every game but FINAL FANTASY RESONANCE: on the Thor the mirror
    // wrote over memory that game had moved on to using (its shader code changed under it, models broke and the render thread crashed). It was off for every game
    // for a while, and three games then lost what the copies make: The Legend of Zelda: Echoes of Wisdom (letters of its glyph cache, some models), DRAGON BALL
    // Xenoverse 2 (garbled text, no character models) and Rhythm Heaven Groove (the Yum Bot game drew nothing). "DM_VK_B2T_MIRROR=0" / "=1" in a game's extra environment
    // Pokémon Mystery Dungeon: Rescue Team DX the same as RESONANCE: it played clean for 12 minutes while the mirror was off (its fixes below were found then), and its
    // textures and models broke again once the mirror was back on for every game
    if (!aw) env.push_back(g.tid == "0100606026F12000" || g.tid == "01003D200BAA2000" ? "DM_VK_B2T_MIRROR=0" : "DM_VK_B2T_MIRROR=1");
    // Every game: a memory pool of up to 1.25 GB is placed whole. By parts (upstream's way from 1 GB on), the parts are joined into new memory when a buffer lies across
    // two of them, and that is what burst Xenoverse 2's models. Larger pools stay in parts: whole, a 3.4 GB pool (Pokopia) does not fit a handheld with 12 GB
    if (!aw) env.push_back("DM_VK_PLACE_PART_MB=1280");
    // Every game: an acquired window image means the frame presented after it is done on the GPU, as on the Switch (scripts/patch_upstream.py PNL_ACQUIRE_STRICT). Without it
    // Xenoverse 2 and Mystery Dungeon DX wrote over command lists still being read, and their models burst. With three window images the frame waited for is two back, done by
    // then as a rule; with two it is the last one, which can cost a heavy 60 fps game speed: Game settings › Finish each frame first turns it off for a game
    // (strict_default: off for the games it slowed that never burst without it)
    if (!aw && C.game(g.tid, "acquire_strict", strict_default(g.tid)) == "1") env.push_back("PNL_ACQUIRE_STRICT=1");
    // New Super Mario Bros. U Deluxe and Pikmin 3 Deluxe (32-bit games): what 3decker-NX's profiles recommend. Turnip tore the corners of buttons and dialogs without the
    // first; New Super Mario Bros. U Deluxe closed on less than its full memory without the second (it does nothing where the memory is there)
    if (g.tid == "0100EA80032EA000" || g.tid == "0100F4C009322000") env.push_back("IR3_SHADER_DEBUG=noearlypreamble");
    if (g.tid == "0100EA80032EA000") env.push_back("DM_A32_HEAP_FIT=on");
    // FINAL FANTASY RESONANCE: the game profile recommends DM_VK_IMG_FLOAT on every driver (its lighting volumes wrote NaN on Turnip: the picture and the HUD strobed,
    // upstream issue #489). The profile's "recommend" rows are not read by this launcher, so it is set here; "DM_VK_IMG_FLOAT=0" in the game's extra environment turns it off
    if (g.tid == "0100606026F12000") env.push_back("DM_VK_IMG_FLOAT=1");
    // Rhythm Heaven Groove: an image the driver says it does not support is refused, not handed to it (the Yum Bot game crashed Turnip in tu_image_init at the
    // start of its song). The engine logs every such image in every game; "PNL_IMG_GUARD=0" in the game's extra environment hands them over again
    if (g.tid == "0100D9F01D474000") env.push_back("PNL_IMG_GUARD=1");
    // Rhythm Heaven Groove: a texture object carrying another texture's serial gets its own (the Yum Bot game drew the bot into a letter's texture: no bot, a word lost);
    // "PNL_TEX_SERIAL_FIX=0" in the game's extra environment turns it off
    if (g.tid == "0100D9F01D474000") env.push_back("PNL_TEX_SERIAL_FIX=1");
    // Rhythm Heaven Groove, diagnostic for the Yum Bot game (no bot): each draw's targets and textures, what they stand for, from frame 1500 (the menus before it are shorter)
    if (g.tid == "0100D9F01D474000") { env.push_back("DM_VK_TEX_PEEK=all"); env.push_back("DM_VK_LOG_FROM=1500"); env.push_back("DM_VK_LOG_LINES=4000"); }
    // FINAL FANTASY RESONANCE on the Thor: storage buffers that compute work writes count as GPU writes (DM_VK_SB_GW, the profile key sb_gw), so a draw does not read
    // them through a copy of the CPU's bytes taken before the dispatch wrote them; with the copy, models burst into huge stretched shapes (orange smears over the
    // screen) now and then in the Earth Shrine, with it none in 10 minutes of going in and out. Occlusion queries off (every query reports visible): the HUD
    // flickered with them. "DM_VK_SB_GW=0" / "DM_VK_OCCLUSION=1" in the game's extra environment turn them back
    if (!aw && g.tid == "0100606026F12000") { env.push_back("DM_VK_SB_GW=1"); env.push_back("DM_VK_OCCLUSION=0"); }
    // Bayonetta 3 on the Thor (Turnip): a grid of light dots on every second pixel over characters, their hair and railings. The engine makes warp shuffles inside a quad quad
    // operations on Turnip (it cured Luigi's Mansion 3's coloured lines), also in this game's FilterShaderResolveWithHalf, which lays the half-size picture over the scene.
    // Left as they are here, the grid is gone. "DM_VK_QUAD_SHFL=1" in the game's extra environment turns the rewrite back on
    if (!aw && g.tid == "01004A4010FEA000") env.push_back("DM_VK_QUAD_SHFL=0");
    // Every game: buffer and image accesses past their end as on the Switch (a read gives 0, a write is dropped: scripts/patch_upstream.py, vka_dev.c). Without them
    // Turnip reads whatever follows (FINAL FANTASY RESONANCE: text and models thrown across the screen), and an access far past the end can stop the GPU: the driver
    // loses the device and the game closes (Yoshi's Crafted World after 4 minutes, "GPU hang ... the device is lost"). "PNL_ROBUST_BUF=0" / "PNL_ROBUST_IMG=0" in
    // a game's extra environment turn them off
    if (!aw) { env.push_back("PNL_ROBUST_BUF=1"); env.push_back("PNL_ROBUST_IMG=1"); }
    // Buffer textures read where they are, never through a snapshot of the CPU's bytes taken before the GPU's own copies into them ran (patch_upstream.py PNL_TBUF_GW_ALL)
    if (g.tid == "0100606026F12000") { env.push_back("PNL_TBUF_GW_ALL=1"); env.push_back("DM_VK_TBUF_COPY=0"); }
    // Diagnostic (one release): the pages of shader code that change after SetShaders are made read-only and the next CPU write there is logged with its writer
    // (patch_upstream.py PNL_TRAP_SHADER, crash.c pnl_trap_fault; the write goes on). PNL_TRAP_SHADER=0 in the extra environment: off
    if (g.tid == "0100606026F12000") env.push_back("PNL_TRAP_SHADER=1");
    // Its game and render threads take turns (never run at the same moment): the render thread read objects the game thread had freed (patch_upstream.py PNL_SERIAL_THREADS)
    if (g.tid == "0100606026F12000") env.push_back("PNL_SERIAL_THREADS=GameThread,RenderThread");
    // Pokémon Mystery Dungeon: Rescue Team DX on the Thor: DM_VK_SB_GW=1 as above (Pokémon models burst into spikes without it); the replay inline on the game's thread
    // (DM_VK_WORKER=0): with the replay thread the game wrote its next frame's commands over command memory the thread had not read yet ("command record of size 0 ...
    // the list is cut here"), effects drew as boxes of static and a texture copy read a garbage texture address and crashed (vka_tex_get). Inline: 12 minutes at 60 fps,
    // no cut list, no static, no crash. "DM_VK_WORKER=1" / "DM_VK_SB_GW=0" in the game's extra environment turn them back
    if (!aw && g.tid == "01003D200BAA2000") { env.push_back("DM_VK_SB_GW=1"); env.push_back("DM_VK_WORKER=0"); }
    // DRAGON BALL Xenoverse 2 on the Thor: models burst into huge stretched shapes over the screen and the rest goes black. In the first mission: vertex fetches past a
    // buffer read 0 as on the Switch (PNL_ROBUST_BUF) cured it. Later in play it came back (after 2 to 14 minutes) with no line in the log; neither the replay worker
    // off (v1.3.188) nor the replay's per-draw reuse off (v1.3.190) changed it. Every run logs "shader-code pools: more than 1024 live ... later ones are placed as
    // before (not in the table)": the game makes over a thousand small SHADER_CODE pools, the first 1024 placed only when a command or texture hands the GPU data in
    // them (DM_VK_PLACE_SHADER_POOLS=0, the Vulkan default), the rest at once. Every one placed at once, as before that default (DM_VK_PLACE_SHADER_POOLS=1).
    // "DM_VK_PLACE_SHADER_POOLS=0" / "PNL_ROBUST_BUF=0" in the game's extra environment turn them back
    // Xenoverse 2: copies into a texture it repeats within 60 frames are not mirrored into its storage (scripts/patch_upstream.py PNL_B2T_REPEAT_FRAMES): with every copy
    // mirrored the models burst into spikes after 2 to 14 minutes, with none its text and pictures were garbled. "PNL_B2T_REPEAT_FRAMES=0" in the extra environment: all mirrored
    if (!aw && g.tid == "010078D000F88000") for (const char *e : {"DM_VK_SB_GW=1", "PNL_ROBUST_BUF=1", "DM_VK_PLACE_SHADER_POOLS=1", "PNL_B2T_REPEAT_FRAMES=60",
        // The explosions after 2 to 60 minutes: the game's 1 GB pool was placed by parts of 16 MiB, joined into new memory when a buffer lay across two of them. With the
        // pool placed whole there is nothing to join (about 450 MiB more memory): 70 minutes without one. "DM_VK_PLACE_PART_MB=1024" in the extra environment: by parts
        "DM_VK_PLACE_PART_MB=0",
        // Its heap broke into pieces with large blocks on 64 KB boundaries, and a load never ended (a 98 MB block refused with 505 MB free). "DM_ALLOC_BIG_ALIGN=1": aligned
        "DM_ALLOC_BIG_ALIGN=0",
        // They came back after 1 h 55 min (v1.3.241), a list of draw commands recorded over before the replay thread had read it: the game's thread replays it itself, at once
        // (the same 30 fps in v1.3.188); and PNL_ACQUIRE_STRICT above
        "DM_VK_WORKER=0"}) env.push_back(e);
    // Game settings › Fix broken models: every remedy found so far for models that burst and scrambled textures, for a game that has no fix of its own yet: pools of up to
    // 2 GB placed whole, shader-code pools placed at once, the replay on the game's own thread, the last frame done before the next one starts, and copies into textures not mirrored into their storage (or, in the games
    // that lose text or models without the mirror, only repeated ones not). It costs speed and memory, so it is off by default
    if (!aw && C.game(g.tid, "safe_gfx", "0") == "1") {
        bool needs_mirror = g.tid == "01008CF01BAAC000" || g.tid == "010078D000F88000" || g.tid == "0100D9F01D474000" || g.tid == "010085500130A000";
        for (const char *e : {"DM_VK_SB_GW=1", "DM_VK_WORKER=0", "PNL_ACQUIRE_STRICT=1", "DM_VK_PLACE_SHADER_POOLS=1"}) env.push_back(e);
        if (g.tid != "010078D000F88000") env.push_back("DM_VK_PLACE_PART_MB=2048");
        env.push_back(needs_mirror ? "PNL_B2T_REPEAT_FRAMES=60" : "DM_VK_B2T_MIRROR=0");
    }
    // Xenoverse 2 with its 60 fps patch reached 30 to 49 frames a second (log e9ff5424): the GPU needs 8 ms a frame, but the replay on the game's thread (6 ms) and the wait for the
    // GPU at each acquire (6 ms) come on top of the game's own work. With the patch on, the replay runs beside the game again and only command memory it may still read is waited for
    // (patch_upstream.py PNL_GRANT_GUARD), and the busy threads keep to the fast cores. Fix broken models, or the patch off: the careful way above
    else if (!aw && g.tid == "010078D000F88000" && C.game(g.tid, "fps_patch", "0") == "1" && C.game(g.tid, "profile_fps", "1") == "1")
        for (const char *e : {"DM_VK_WORKER=1", "PNL_ACQUIRE_STRICT=0", "PNL_GRANT_GUARD=1", "PNL_FAST_CORES=1", "PNL_HOTSPOTS=1"}) env.push_back(e);
    // Luigi's Mansion 3 froze at its first loading screen with nothing in the log: when no frame comes for 4 seconds, what each of the game's threads waits for is
    // written to the log (four times a freeze; the game goes on), and every 2 s how much of its files it has read. "DM_STALL_DUMP=0" in the extra environment: off
    if (g.tid == "0100DCA0064A6000") env.push_back("DM_STALL_DUMP=4");
    // Kirby's Return to Dream Land Deluxe dropped to 44-55 frames a second in stages with the GPU at 6 ms a frame: every frame waits for the game's own worker threads. They
    // keep to the fast cores (runtime/src/pnl_cores.c), and the log says where they ran and which code took the time. "PNL_FAST_CORES=0" in the extra environment: off
    if (!aw && g.tid == "01006B601380E000") { env.push_back("PNL_FAST_CORES=1"); env.push_back("PNL_HOTSPOTS=1"); }
    // Its archives are unpacked straight into a texture pool, memory the CPU does not cache here (DM_VK_GUEST_UNCACHED), read back a byte at a time: 35 s of a still
    // picture at the start. Update 1.4.0's inflate goes through ordinary memory (patch_upstream.py PNL_INFLATE). "PNL_INFLATE=0" in the extra environment: off
    if (g.tid == "0100DCA0064A6000") env.push_back("PNL_INFLATE=79e5950ffa85acf63e28c9aec051eac2,0x1bd80,0x103cd08");
    // A build that kept Unreal's own allocator (its main's fixups table names no UE_MALLOC_VT: the constructor was not cut) gets a Switch-sized alias region, 65 GB of address space
    // (only address space: nothing is used until the game maps it), so the engine's 62 GB region, and the allocator's 38 GB inside it, are whole as on the Switch
    if (ue_own_malloc(g.tid)) {
        std::string fx = read_file(g.pack_dir + "/main.fixups.tsv");
        if (!fx.empty() && fx.find("UE_MALLOC_VT") == std::string::npos) env.push_back("DM_ALIAS_SIZE=0x1040000000");
    }
    // The Vulkan driver: the system's (ArmadaOS's Turnip) or one bundled in the AppImage (ci/build_turnip.sh: "stable", the newest Mesa release; "newest", Mesa's main).
    // A game's own choice wins over Settings'. The loader reads only the bundled manifest, whose library path is relative to it
    { std::string drv = C.game(g.tid, "gpu_driver", C.get("gpu_driver", "system"));
      std::string icd = P.share + "/turnip/" + drv + "/freedreno_icd.json";
      if (drv != "system" && is_file(icd)) { env.push_back("VK_DRIVER_FILES=" + icd); env.push_back("VK_ICD_FILENAMES=" + icd); } }
    // Per game, found on the Thor (ArmadaOS, Mesa 26.3 Turnip); a game's extra environment comes later and wins
    // Mario Golf: Super Rush draws parts of a course once, while it loads, and only reads them from then on: with the background builds 6,000 draws of a load were skipped and
    // what they held stayed missing for the round. Its pipelines are made at once unless the game's own setting says otherwise (1.5 s in all at a load).
    // PNL_LENT_KEEP: command memory lent to a list the game still calls stays with it (patch_upstream.py)
    env.push_back("DM_VK_PSO_ASYNC=" + std::string(pso_async_on(g.tid) ? "2" : "0"));
    if (!aw && g.tid == "0100C9C00E25C000") env.push_back("PNL_LENT_KEEP=1");
    // Super Mario Maker 2 (3decker-NX's profile): its workers count on one core's threads never running at the same moment, all session long (the profile's core lock ends after
    // 20 s otherwise), and its small command lists lie closer together than the memory it hands out for them
    if (!aw && g.tid == "01009B90006DC000") { env.push_back("DM_CORE_LOCK_SECS=0"); env.push_back("PNL_CMD_RECLAIM=write"); }
    std::string mode = C.game(g.tid, "console_mode", "auto"); if (mode == "handheld") env.push_back("DM_OPMODE=0"); else if (mode == "docked") env.push_back("DM_OPMODE=1");
    if (C.game(g.tid, "ram_saver", "0") == "1") { env.push_back("DM_MEM_FILEBACK=1"); env.push_back("DM_MEM_FILEBACK_KINDS=shader,texture"); }
    // the Upscaler (as the Android app's GameUpscaler): what runs in place of a game's own neural upscaler and how a smaller picture is scaled to the screen.
    // nearest, bilinear, fsr (FSR 1, with its sharpness), native (the game's network), sgsr (Snapdragon Game Super Resolution 1, the default)
    { std::string up = C.game(g.tid, "upscaler", "sgsr"), sh = C.game(g.tid, "upscaler_sharp", "0.25");
      int nd = up == "nearest" ? 3 : up == "bilinear" ? 1 : up == "fsr" ? 2 : up == "native" ? 0 : 4;
      env.push_back("DM_VK_NDSR=" + std::to_string(nd)); env.push_back("DM_VK_NDSR_SHARP=" + sh);
      env.push_back(std::string("DM_VK_FSR=") + (nd == 2 ? "1" : "0")); env.push_back("DM_VK_FSR_SHARP=" + sh);
      env.push_back(std::string("DM_VK_PRESENT_NEAREST=") + (nd == 3 ? "1" : "0")); env.push_back(std::string("DM_VK_PRESENT_SGSR=") + (nd == 4 ? "1" : "0")); }
    // Smooth motion: ZeroFG makes frames between the game's own (off, 2, 3 or 4 times as many; also live in the in-game menu)
    if (!aw) { std::string sm = C.game(g.tid, "smooth", "off"); bool on = sm == "2" || sm == "3" || sm == "4"; env.push_back("DM_FG_BACKEND=zerofg"); env.push_back(std::string("DM_LSFG=") + (on ? "1" : "0")); env.push_back("DM_LSFG_MULT=" + (on ? sm : std::string("2"))); }
    // the player's Miis (Settings › Miis): the games list them as the console's own
    if (is_file(mii_database_path())) env.push_back("DM_MII_DB=" + mii_database_path());
    // amiibo (the game's settings): Peanuts' stand takes the game's nfc and nfp; the in-game menu places one of the player's own
    if (amiibo_on(g.tid)) { env.push_back("PN_AMIIBO=1"); env.push_back("PNL_AMIIBO_DIR=" + amiibo_dir()); env.push_back("PNL_AMIIBO_DB=" + P.share + "/amiibo_db.tsv"); }
    env.push_back("PNL_BOTTOM_VIDEO=" + C.get("bottom_video", "wayland"));   // the bottom screen window: X11 or Wayland (Settings)
    env.push_back("PNL_LAYOUT=" + C.game(g.tid, "layout", "switch"));
    if (int a = ui_accent(); a >= 0) { char t[24]; snprintf(t, sizeof t, "PNL_ACCENT=%06x", a); env.push_back(t); }
    env.push_back("PNL_THEME=" + ui_theme()); unlink(notice_path().c_str()); env.push_back("PNL_NOTICE=" + notice_path());   // the in-game menu's highlight (Settings › Theme)
    env.push_back("PNL_DISPLAY=" + C.game(g.tid, "display", "0"));
    env.push_back("PNL_WINDOWED=" + C.game(g.tid, "windowed", "0"));
    { std::string l = C.game(g.tid, "language", ""); if (l == "system" || l == "default") l = "";   // values this fork's 1.3.x launcher stored
      if (l.empty()) l = system_lang_code();   // Game settings › Game language: the system's by default
      uint32_t flags = 0; for (auto &e : env) if (e.rfind("PNL_NACP_LANGS=", 0) == 0) flags = (uint32_t)strtoul(e.c_str() + 15, nullptr, 16);
      if (l.empty() && flags) l = "en-US";   // the host's default must fit the game too
      std::string r = game_language_supported(l, flags);   // a language the game lacks becomes one it has, as the console does (issue #3: XC3's European release has no en-US)
      if (!r.empty()) env.push_back("DM_LANG=" + r); }
    { std::string crt = C.game(g.tid, "crt", "0");   // the CRT filter (Peanuts Native 0.1.11: DM_VK_CRT 1-5), and on the bottom screen too
      if (crt != "0" && !crt.empty()) { env.push_back("DM_VK_CRT=" + crt); if (C.get("crt_bottom", "0") == "1") env.push_back("PNL_BOTTOM_CRT=" + crt); } }
    env.push_back("PNL_COMPANION_FAST_READS=" + C.game(g.tid, "companion_fast", "1"));   // off: every companion read through the kernel (game settings)
    // A companion made for another update of the game is loaded too, as the newest build it lists (patch_upstream.py PNL_COMPANION_ANY_BUILD; "PNL_COMPANION_ANY_BUILD=0"
    // in the extra environment: such a companion is refused again). Its writes then stay out of the game unless the player turned them on in Game settings: what it
    // writes was found for another build, and a write to the wrong place can break the game or its save
    env.push_back("PNL_COMPANION_ANY_BUILD=1");
    bool comp_other = false; { auto cs = companion_choices(g); int i = companion_pick(g, cs); comp_other = i >= 0 && !cs[i].fits; }
    { std::string w = C.game(g.tid, "companion_writes", ""); if (w.empty()) w = comp_other ? "0" : "1";
      env.push_back("PNL_COMPANION_WRITES=" + w); }   // off: the companion's writes are logged, not made (game settings)
    env.push_back("PNL_GYRO=" + C.game(g.tid, "gyro", "1"));
    env.push_back("PNL_RUMBLE=" + C.game(g.tid, "rumble", "1"));
    env.push_back("PNL_QUIT_COMBO=" + C.get("quit_combo", "1"));
    env.push_back("PNL_FPS_SAVE=" + fps_file(g.tid));   // the in-game menu's cap pick, kept for the next start
    // Peanuts Local (Game settings › Local play): the start lines upstream's app writes (android dev.peanuts.local.ArmedStart.lines). Host: the game's own
    // local play makes the room; join: the host's room, by its room code or address. A DM_COOP line in the extra environment wins ("DM_COOP=off": none)
    { std::string lm = C.game(g.tid, "local_play", "off"), jh; int jp = 0;
      std::string key; bool join = lm == "join" && local_join_parse(C.game(g.tid, "local_join", ""), jh, jp), net = join && online_join_parse(C.game(g.tid, "local_join", ""), jh, jp, key);
      if (lm == "host" && C.game(g.tid, "local_reach", "wifi") == "online") {   // an online room (online.cpp): the port is opened on the router now and closed when the game ends (play_poll)
          key = online_secret(); net = !key.empty();
          bool off = false; for (auto &l : split(C.get(g.tid + ".env"), '\n')) if (trim(l).rfind("DM_COOP=", 0) == 0) off = true;   // the extra environment's own DM_COOP
          if (net && !off) { OnlineRoom o = online_host_begin(key, C.get("online_address")); jp = o.port; env.push_back("PNL_ONLINE_CODE=" + o.code); env.push_back("PNL_ONLINE_NOTE=" + o.note); }
      }
      if (lm == "host" || join) {
          env.push_back(lm == "host" ? "DM_COOP=auto" + (jp && jp != 47600 ? ":" + std::to_string(jp) : std::string()) : "DM_COOP=join:" + jh + ":" + std::to_string(jp));
          env.push_back("DM_COOP_DISCOVERY=0"); env.push_back("DM_UID=" + local_player_id()); env.push_back("DM_COOP_MODS=" + local_mods_value(g.tid));
          env.push_back(net ? "DM_COOP_INTERNET=1" : "DM_COOP_INTERNET=0"); env.push_back("DM_COOP_ROOM=" + key);
          if (net) env.push_back("DM_COOP_ACCESS=code");
      } }
    // Online play on Rustendo (rustendo.cpp), for a game its servers run, with an account signed in: the engine's online code gets its token, addresses and keys
    std::string online_off; if (replay.empty()) online_off = rustendo_play_begin(g, env);
    // Shaders made while the game runs (Game settings › Make missing shaders while playing, on by default): the host saves each shader its library lacks
    // (DM_NVN_SHDUMP: an experimental profile's .shdump folder, which Build again also reads, else data/shdump/<title ID>), the live shader worker translates them
    // (live_shaders_start, pnl_tool.py live-shaders) and the host opens what it makes from PNL_LIVE_SHLIB_DIR within a few seconds (scripts/patch_upstream.py)
    const bool live_sh = replay.empty() && C.game(g.tid, "live_shaders", "1") == "1";
    if (live_sh) {
        bool have_dump = false; for (auto &e : env) if (e.rfind("DM_NVN_SHDUMP=", 0) == 0) have_dump = true;
        if (!have_dump) { mkdirs(live_dump_dir(g)); env.push_back("DM_NVN_SHDUMP=" + live_dump_dir(g)); }
        mkdirs(live_lib_dir(g.tid)); env.push_back("PNL_LIVE_SHLIB_DIR=" + live_lib_dir(g.tid));
    }
    for (auto &e : best_env(g.tid)) env.push_back(e);   // Game settings › Best settings
    if (replay.empty()) shelf_play_env(g, env);   // power, screenshots, the button map, cheats
    for (auto &l : split(C.get(g.tid + ".env"), '\n')) { std::string t = trim(l); if (!t.empty() && t[0] != '#' && t.find('=') != std::string::npos) env.push_back(t); }   // extra lines win
    if (!replay.empty()) env.push_back("PNL_REPLAY=" + replay);   // peanuts-run replays the capture instead of playing (pnl_run.c)
    log_path = P.logs + "/" + g.tid + (replay.empty() ? "-" : "-replay-") + now_stamp() + ".log";
    int fd = open(log_path.c_str(), O_WRONLY | O_CREAT | O_TRUNC | O_APPEND | O_CLOEXEC, 0644);   // append: mem_guard writes to it too
    if (fd < 0) { error = "Cannot write the log " + log_path; online_host_end(); rustendo_play_end(); return -1; }
    std::string head = "Peanuts Native " + P.version + " (engine " + P.engine_version + ") — " + g.name + " [" + g.tid + "] " + version_display(g.version) + "\n";
    for (auto &e : env) head += "  " + log_env_line(e) + "\n";
    if (!online_off.empty()) head += "[RED] Rustendo: this game plays offline this time. " + online_off + "\n";
    if (write(fd, head.data(), head.size()) < 0) {}
    if (replay.empty()) gpu_memory_hold();
    if (replay.empty() && power_of(g.tid) == "full") clocks(true);
    std::vector<std::string> e2 = env; e2.push_back("LD_LIBRARY_PATH=" + dirname_of(P.bin) + "/lib" + (getenv("LD_LIBRARY_PATH") ? std::string(":") + getenv("LD_LIBRARY_PATH") : ""));
    { std::string m = mem_start() + "\n"; if (write(fd, m.data(), m.size()) < 0) {} }
    pid_t pid = spawn({P.bin + "/peanuts-run", g.pack_dir}, e2, fd, true);
    close(fd);
    if (pid < 0) { error = "The game player did not start."; clocks(false); gpu_memory("free"); online_host_end(); rustendo_play_end(); return -1; }
    mem_guard(pid, log_path);
    if (replay.empty()) shelf_play_begin(g);
    if (live_sh) { std::string dump = live_dump_dir(g); for (auto &e : env) if (e.rfind("DM_NVN_SHDUMP=", 0) == 0) dump = e.substr(14); live_shaders_start(pid, g, dump); }
    return pid;
}
bool play_poll(pid_t pid, int &rc) {
    int st = 0; pid_t r = waitpid(pid, &st, WNOHANG);
    if (r == 0) { rustendo_play_tick(); shelf_play_tick(); return false; }
    rc = r < 0 ? -1 : WIFEXITED(st) ? WEXITSTATUS(st) : 128 + (WIFSIGNALED(st) ? WTERMSIG(st) : 0);
    g_mem_pid = -1;
    shelf_play_end();
    clocks(false); gpu_memory("free");
    online_host_end();   // the router's port, when this game was an online host
    rustendo_play_end();
    return true;
}

// ---------- logs too large to send ----------
// A game's log of over 64 MB (one line at every draw made one of over 1 GB before runtime/src/pnl_log.c held such lines back) becomes its first 6 MB, its last 6 MB and,
// between them, the kinds of line that filled it, with how often each came. Logs of other names, and one written to in the last two minutes, are left alone
static std::string log_kind(const char *p, size_t n) {
    std::string o; for (size_t i = 0; i < n && o.size() < 110;) { unsigned char c = (unsigned char)p[i];
        if (c >= '0' && c <= '9') { while (i < n && (isdigit((unsigned char)p[i]) || (p[i] >= 'a' && p[i] <= 'f') || p[i] == 'x')) i++; o += '#'; } else { o += (char)c; i++; } }
    return o;
}
static bool log_shrink(const std::string &path) {
    const long long KEEP = 6 << 20; struct stat st; if (stat(path.c_str(), &st) || st.st_size < (64ll << 20) || time(nullptr) - st.st_mtime < 120) return false;
    FILE *in = fopen(path.c_str(), "rbe"); if (!in) return false;
    std::string tmp = path + ".short"; FILE *out = fopen(tmp.c_str(), "wbe"); if (!out) { fclose(in); return false; }
    struct Kind { unsigned long long n = 0, bytes = 0; std::string first; }; std::map<std::string, Kind> kinds;
    char *l = nullptr; size_t cap = 0; ssize_t n; long long at = 0; bool said = false;
    auto summary = [&] {
        std::vector<std::pair<std::string, Kind>> v(kinds.begin(), kinds.end()); std::sort(v.begin(), v.end(), [](auto &a, auto &b) { return a.second.bytes > b.second.bytes; });
        fprintf(out, "\n[log] shortened by the launcher: it was %lld MB. The middle is left out; what filled it, most first:\n", (long long)st.st_size >> 20);
        for (size_t i = 0; i < v.size() && i < 60; i++) fprintf(out, "[log] %llu times, %llu KB: %s\n", v[i].second.n, v[i].second.bytes >> 10, v[i].second.first.c_str());
        fprintf(out, "[log] and the end:\n"); said = true; };
    while ((n = getline(&l, &cap, in)) > 0) {
        if (at < KEEP) fwrite(l, 1, (size_t)n, out);
        else if (at < st.st_size - KEEP) { std::string key = log_kind(l, (size_t)n); auto it = kinds.find(key);
            if (it == kinds.end()) { if (kinds.size() >= 4000) key = "(other lines)"; it = kinds.emplace(key, Kind()).first; it->second.first = trim(std::string(l, std::min<size_t>((size_t)n, 700))); }
            it->second.n++; it->second.bytes += (unsigned long long)n; }
        else { if (!said) summary(); fwrite(l, 1, (size_t)n, out); }
        at += n;
    }
    free(l); fclose(in); if (!said) summary();
    bool ok = !ferror(out); ok = fclose(out) == 0 && ok;
    if (ok && rename(tmp.c_str(), path.c_str()) == 0) return true;
    unlink(tmp.c_str()); return false;
}
void logs_shrink_async() {   // when the launcher opens
    std::thread([] {
        DIR *d = opendir(P.logs.c_str()); if (!d) return; std::vector<std::string> v;
        while (dirent *e = readdir(d)) { std::string n = e->d_name; if (n.size() > 21 && n.rfind("01", 0) == 0 && n[16] == '-' && n.compare(n.size() - 4, 4, ".log") == 0) v.push_back(P.logs + "/" + n); }
        closedir(d); for (auto &p : v) log_shrink(p);
    }).detach();
}

// ---------- the bottom screen ----------
static std::string json_str(const std::string &j, const std::string &key) {   // a top-level "key": "value" (package.json is small and flat where we read it)
    size_t k = j.find("\"" + key + "\""); if (k == std::string::npos) return "";
    k = j.find(':', k); if (k == std::string::npos) return "";
    k = j.find('"', k); if (k == std::string::npos) return "";
    std::string out; for (size_t i = k + 1; i < j.size() && j[i] != '"'; i++) { if (j[i] == '\\' && i + 1 < j.size()) i++; out += j[i]; }
    return out;
}
// The game's main build ID, from its build (pack.tsv's "build	main=<id>"), upper case; "" when not built
std::string game_main_build(const Game &g) {
    if (g.pack_dir.empty()) return "";
    for (auto &l : split(read_file(g.pack_dir + "/pack.tsv"), '\n')) if (l.rfind("build\tmain=", 0) == 0) { std::string v = trim(l.substr(11)); for (auto &c : v) c = (char)toupper((unsigned char)c); return v; }
    return "";
}
// The companion packages a game can use: the imported one (Game settings › Import), the bundled one, and the bundled variants (another package for the same title,
// <bundled>.variants/<package>: Tears of the Kingdom's companion and its Purah Pad edition). key: "imported", "bundled", "variant:<package>"
std::vector<CompanionChoice> companion_choices(const Game &g) {
    std::vector<CompanionChoice> r;
    auto ok = [](const std::string &d) { return is_file(d + "/package.json") && is_file(d + "/dualscreen/manifest.json"); };
    std::string build = game_main_build(g);
    auto add = [&](const std::string &key, const std::string &dir) {
        if (!ok(dir)) return;
        CompanionChoice c; c.key = key; c.dir = dir;
        std::string pj = read_file(dir + "/package.json"), man = read_file(dir + "/dualscreen/manifest.json");
        c.pkg = json_str(pj, "name");
        c.name = json_str(pj, "display_name"); if (c.name.empty()) c.name = json_str(pj, "name"); if (c.name.empty()) c.name = "Companion";
        c.version = json_str(pj, "version");
        c.converted = man.find("\"converted_from\"") != std::string::npos;
        // the builds its reader module takes (manifest module.build_ids): fits when it lists none, the game's build is unknown, or one matches the first 16 digits
        std::vector<std::string> ids; size_t k = man.find("\"build_ids\"");
        if (k != std::string::npos) { size_t e = man.find(']', k); std::string list = man.substr(k, e == std::string::npos ? std::string::npos : e - k);
            for (size_t q = list.find('"', 11); q != std::string::npos; q = list.find('"', q + 1)) { size_t q2 = list.find('"', q + 1); if (q2 == std::string::npos) break; ids.push_back(list.substr(q + 1, q2 - q - 1)); q = q2; } }
        c.fits = ids.empty() || build.size() < 16;
        for (auto id : ids) { for (auto &ch : id) ch = (char)toupper((unsigned char)ch); if (id.size() >= 16 && build.size() >= 16 && id.compare(0, 16, build, 0, 16) == 0) c.fits = true; }
        r.push_back(c);
    };
    add("imported", P.data + "/companions/" + g.tid);
    std::string bun = P.share + "/companions/" + g.tid;
    add("bundled", bun);
    if (DIR *d = opendir((bun + ".variants").c_str())) {
        std::vector<std::string> names; while (struct dirent *e = readdir(d)) if (e->d_name[0] != '.') names.push_back(e->d_name);
        closedir(d); std::sort(names.begin(), names.end());
        for (auto &n : names) add("variant:" + n, bun + ".variants/" + n);
    }
    add("got", P.data + "/companions-got/" + g.tid);
    return r;
}
// The one the next start uses: the player's pick (Game settings › Companion package), else automatic: the imported one when it fits the game's build (an import is the
// player's choice; issue #4: the bundled Purah Pad edition was used over an imported Tears of the Kingdom companion), unless it is an Android module converted here and a
// bundled package of the same name, with a real Linux module, fits too; then the bundled one, then a bundled variant that fits; then anything there is
int companion_pick(const Game &g, const std::vector<CompanionChoice> &cs) {
    std::string want = C.game(g.tid, "companion_pick", "");
    for (size_t i = 0; i < cs.size(); i++) if (!want.empty() && cs[i].key == want) return (int)i;
    int imp = -1; for (size_t i = 0; i < cs.size(); i++) if (cs[i].key == "imported") imp = (int)i;
    if (imp >= 0 && cs[imp].fits) {
        if (cs[imp].converted) for (size_t i = 0; i < cs.size(); i++) if ((int)i != imp && cs[i].fits && cs[i].name == cs[imp].name) return (int)i;
        return imp;
    }
    // a downloaded one (companions.cpp) while it is newer than the AppImage's own package of that name
    int got = -1; for (size_t i = 0; i < cs.size(); i++) if (cs[i].key == "got" && cs[i].fits) got = (int)i;
    if (got >= 0) { for (auto &c : cs) if (c.key != "got" && c.key != "imported" && c.fits && c.pkg == cs[got].pkg && companion_version_cmp(c.version, cs[got].version) >= 0) { got = -1; break; } }
    if (got >= 0) return got;
    for (size_t i = 0; i < cs.size(); i++) if (cs[i].key != "imported" && cs[i].fits) return (int)i;
    for (size_t i = 0; i < cs.size(); i++) if (cs[i].key == "bundled") return (int)i;
    return cs.empty() ? -1 : 0;
}
std::string companion_source(const Game &g) {
    auto cs = companion_choices(g); int i = companion_pick(g, cs);
    return i < 0 ? "" : cs[i].dir;
}
std::string companion_label(const Game &g) {
    auto cs = companion_choices(g); int i = companion_pick(g, cs);
    if (i < 0) return "";
    std::string l = cs[i].name; if (!cs[i].version.empty()) l += " " + cs[i].version;
    if (cs[i].key == "imported") l += " (imported)"; if (cs[i].key == "got") l += " (downloaded)";
    if (!cs[i].fits) l += " (made for another update of the game)";
    return l;
}
const char *own_companion(const std::string &tid) { return tid == "0400E88025B1A000" ? "Star Fox companion" : tid == "0400380020056000" ? "Splatoon Raiders companion" : nullptr; }
bool companion_install(const Game &g, std::string *why) {
    std::string src = companion_source(g);
    if (src.empty()) { if (why) *why = "no companion package for this game"; return false; }
    std::string root = g.build_dir + "/" + g.tid + "-work/peanuts", dst = root + "/DualScreen-" + g.tid;
    std::string stamp = src + "\n" + read_file(src + "/package.json") + read_file(src + "/dualscreen/manifest.json");
    if (trim(read_file(dst + "/.pnl-source")) == trim(stamp) && is_file(dst + "/package.json")) return true;   // already in place
    mkdirs(root);
    std::string tmp = dst + ".new", old = dst + ".old", out;   // .new/.old: the host skips these while they exist
    run_capture({"rm", "-rf", tmp, old}, {}, out);
    if (run_capture({"cp", "-a", src, tmp}, {}, out) != 0) { if (why) *why = "could not copy the companion: " + trim(out); return false; }
    write_file(tmp + "/.pnl-source", stamp + "\n");
    if (is_dir(dst)) rename(dst.c_str(), old.c_str());
    if (rename(tmp.c_str(), dst.c_str()) != 0) { if (why) *why = "could not put the companion in place"; return false; }
    run_capture({"rm", "-rf", old}, {}, out);
    return true;
}
// ---------- saves ----------
std::vector<EmuSave> saves_from_emus(const std::string &tid) {
    std::string out; std::vector<EmuSave> r;
    run_capture({P.python, P.engine + "/pnl_tool.py", "saves-emu", tid}, tool_env(), out);
    for (auto &l : split(out, '\n')) { auto f = split(l, '\t'); if (f.size() >= 4 && (f[0] == "main" || f[0] == "device")) r.push_back({f[0], f[1], f[2], atoll(f[3].c_str())}); }
    std::sort(r.begin(), r.end(), [](const EmuSave &a, const EmuSave &b) { return a.mtime > b.mtime; });
    return r;
}
static bool save_tool(const std::vector<std::string> &args, std::string &msg) {
    std::vector<std::string> a = {P.python, P.engine + "/pnl_tool.py"}; a.insert(a.end(), args.begin(), args.end());
    std::string out; int rc = run_capture(a, tool_env(), out); msg.clear();
    for (auto &l : split(out, '\n')) {
        if (l.rfind("error: ", 0) == 0) { msg = l.substr(7); return false; }
        if (l.rfind("backup=", 0) == 0) msg += "Your old save was backed up to " + l.substr(7) + ". ";
        if (l.rfind("out=", 0) == 0) msg += "Saved to " + l.substr(4) + ". ";
        if (l.rfind("files=", 0) == 0) msg += l.substr(6) + " files imported. ";
    }
    if (rc) { msg = "It did not work (" + std::to_string(rc) + "): " + trim(out); return false; }
    return true;
}
bool save_import(const std::string &tid, const std::string &src, const std::string &dev, std::string &msg) {
    std::vector<std::string> a = {"save-import", tid, player_data(), src}; if (!dev.empty()) a.push_back(dev);
    return save_tool(a, msg);
}
bool save_export(const std::string &tid, const std::string &out, std::string &msg) { return save_tool({"save-export", tid, player_data(), out}, msg); }
std::vector<std::pair<std::string, std::string>> save_backups(const std::string &tid) {
    std::string out; std::vector<std::pair<std::string, std::string>> r;
    run_capture({P.python, P.engine + "/pnl_tool.py", "save-backups", tid, player_data()}, tool_env(), out);
    for (auto &l : split(out, '\n')) { auto f = split(l, '\t'); if (f.size() >= 2) r.push_back({f[0], f[1]}); }
    return r;
}
bool save_exists(const std::string &tid) {
    DIR *d = opendir((player_data() + "/saves/" + tid).c_str()); if (!d) return false;
    bool any = false; while (struct dirent *e = readdir(d)) if (strcmp(e->d_name, ".") && strcmp(e->d_name, "..")) { any = true; break; }
    closedir(d); return any;
}

// ---------- the game's language ----------
const std::vector<std::pair<std::string, std::string>> GAME_LANGUAGES = {
    {"en-US", "English (US)"}, {"en-GB", "English (UK)"}, {"ja", "Japanese"}, {"fr", "French"}, {"fr-CA", "French (Canada)"}, {"de", "German"}, {"it", "Italian"},
    {"es", "Spanish (Spain)"}, {"es-419", "Spanish (Latin America)"}, {"nl", "Dutch"}, {"pt", "Portuguese"}, {"pt-BR", "Portuguese (Brazil)"}, {"ru", "Russian"},
    {"ko", "Korean"}, {"zh-Hans", "Chinese (Simplified)"}, {"zh-Hant", "Chinese (Traditional)"}, {"pl", "Polish"}, {"th", "Thai"}};
// As the Android app's GameLanguage.supported: the code itself when the game's NACP SupportedLanguageFlag (bit i: NACP_LANGS[i]) has it, else the same language's other
// variant (en-US → en-GB), else the game's first; flags 0 (unknown): as it is. Polish and Thai (outside the NACP's sixteen) only from a NACP that marks more than sixteen
static const char *NACP_LANGS[16] = {"en-US", "en-GB", "ja", "fr", "de", "es-419", "es", "it", "nl", "fr-CA", "pt", "ru", "ko", "zh-Hant", "zh-Hans", "pt-BR"};
std::string game_language_supported(const std::string &code, uint32_t flags) {
    if (code.empty() || !flags) return code;
    int i = -1; for (int j = 0; j < 16; j++) if (code == NACP_LANGS[j]) i = j;
    if (i < 0 && (flags >> 16)) return code;
    if (i >= 0 && (flags >> i & 1)) return code;
    std::string lang = code.substr(0, code.find('-'));
    for (int j = 0; j < 16; j++) if ((flags >> j & 1) && std::string(NACP_LANGS[j]).substr(0, std::string(NACP_LANGS[j]).find('-')) == lang) return NACP_LANGS[j];
    for (int j = 0; j < 16; j++) if (flags >> j & 1) return NACP_LANGS[j];
    return code;
}
// As the Android app's GameLanguage.code: fr_CA.UTF-8 is fr-CA, en_GB is en-GB, pt_BR is pt-BR, es_MX is es-419, zh_TW is zh-Hant
std::string system_lang_code() {
    const char *v = nullptr;
    for (const char *k : {"LC_ALL", "LC_MESSAGES", "LANG"}) { const char *e = getenv(k); if (e && *e && strcmp(e, "C") && strcmp(e, "POSIX")) { v = e; break; } }
    if (!v) return "";
    std::string t = v; t = t.substr(0, t.find('.')); t = t.substr(0, t.find('@'));
    std::string lang = lower(t.substr(0, t.find('_'))), region = t.find('_') != std::string::npos ? lower(t.substr(t.find('_') + 1)) : "";
    if (lang == "ja") return "ja";
    if (lang == "en") return region.empty() || region == "us" || region == "ca" || region == "ph" ? "en-US" : "en-GB";
    if (lang == "fr") return region == "ca" ? "fr-CA" : "fr";
    if (lang == "de" || lang == "it" || lang == "nl" || lang == "ru" || lang == "ko" || lang == "pl" || lang == "th") return lang;
    if (lang == "es") return region.empty() || region == "es" ? "es" : "es-419";
    if (lang == "pt") return region == "br" ? "pt-BR" : "pt";
    if (lang == "zh") return region == "tw" || region == "hk" || region == "mo" ? "zh-Hant" : "zh-Hans";
    return "";
}

std::string companion_import(const std::string &zip, std::string &why) {
    std::string out;
    int rc = run_capture({P.python, P.engine + "/pnl_tool.py", "import-dsmod", zip, P.data + "/companions"}, tool_env(), out);
    std::string tid;
    for (auto &l : split(out, '\n')) { if (l.rfind("title_id=", 0) == 0) tid = trim(l.substr(9)); if (l.rfind("error: ", 0) == 0) why = l.substr(7); }
    if (rc != 0 || tid.empty()) { if (why.empty()) why = trim(out); return ""; }
    return tid;
}

// .dsmod.zip packages dropped into the games folder or the updates & DLC folder (or a folder one level down) import themselves on every scan;
// a package already imported (same path, size and time) is not done again. Android-only packages are converted by import-dsmod.
void companion_autoimport() {
    std::string seen_file = P.data + "/companions/.auto-imported", seen = read_file(seen_file), add;
    std::vector<std::string> roots; for (auto k : {"games_dir", "updates_dir"}) { std::string d = C.get(k); if (!d.empty() && is_dir(d)) roots.push_back(d); }
    std::vector<std::string> zips;
    std::function<void(const std::string &, int)> look = [&](const std::string &dir, int depth) {
        DIR *d = opendir(dir.c_str()); if (!d) return;
        while (dirent *e = readdir(d)) {
            std::string n = e->d_name; if (n[0] == '.') continue; std::string f = dir + "/" + n;
            if (is_dir(f)) { if (depth < 1) look(f, depth + 1); continue; }
            if (lower(n).size() > 10 && lower(n).compare(lower(n).size() - 10, 10, ".dsmod.zip") == 0) zips.push_back(f);
        }
        closedir(d);
    };
    for (auto &r : roots) look(r, 0);
    for (auto &z : zips) {
        struct stat st{}; if (stat(z.c_str(), &st) != 0) continue;
        std::string line = z + "|" + std::to_string((long long)st.st_size) + "|" + std::to_string((long long)st.st_mtime);
        bool done = false; for (auto &l : split(seen, '\n')) if (l == line) done = true;
        if (done) continue;
        std::string why, tid = companion_import(z, why);
        fprintf(stderr, "[launcher] companion package %s: %s\n", z.c_str(), tid.empty() ? ("not imported: " + why).c_str() : ("imported for " + tid).c_str());
        add += line + "\n";   // a package that fails is not tried again until it changes
    }
    if (!add.empty()) { mkdirs(P.data + "/companions"); write_file(seen_file, seen + add); }
}

// ---------- mods ----------
static std::string mods_root(const std::string &tid) { return P.data + "/mods/" + tid; }
std::vector<ModInfo> mods_of(const std::string &tid) {
    std::vector<ModInfo> out; std::string root = mods_root(tid);
    if (DIR *d = opendir(root.c_str())) {
        while (dirent *e = readdir(d)) {
            std::string n = e->d_name; if (n[0] == '.' || (n.size() > 8 && n.compare(n.size() - 8, 8, ".partial") == 0)) continue;
            ModInfo m; m.name = n; m.dir = root + "/" + n; if (!is_dir(m.dir)) continue;
            m.romfs = is_dir(m.dir + "/romfs"); m.code = is_dir(m.dir + "/exefs") || is_dir(m.dir + "/exefs_patches"); m.cheats = is_dir(m.dir + "/cheats");
            m.enabled = C.get(tid + ".mod:" + n, "1") == "1";
            out.push_back(m);
        }
        closedir(d);
    }
    std::sort(out.begin(), out.end(), [](const ModInfo &a, const ModInfo &b) { return lower(a.name) < lower(b.name); });
    return out;
}
std::string mod_import(const std::string &tid, const std::string &path, std::string &why, const std::string &game_nup, std::string *note) {
    std::string out;
    std::vector<std::string> cmd = {P.python, P.engine + "/pnl_tool.py", "import-mod", tid, path, mods_root(tid)};
    if (!game_nup.empty()) { cmd.push_back("--game"); cmd.push_back(game_nup); }   // a mod port reads the game's own archives (CTGP Deluxe)
    int rc = run_capture(cmd, tool_env(), out);
    std::string name;
    for (auto &l : split(out, '\n')) {
        if (l.rfind("name=", 0) == 0) name = trim(l.substr(5)); if (l.rfind("error: ", 0) == 0) why = l.substr(7);
        if (note && l.rfind("port=", 0) == 0) *note += "It was converted for this version of the game (mod port " + trim(l.substr(5)) + "). ";
        if (note && l.rfind("warning: ", 0) == 0) *note += l.substr(9) + ". ";
    }
    if (rc != 0 || name.empty()) { if (why.empty()) why = trim(out); return ""; }
    return name;
}
bool mod_remove(const std::string &tid, const std::string &name) {
    if (name.empty() || name.find('/') != std::string::npos || name == "." || name == "..") return false;
    std::string out; return run_capture({"rm", "-rf", "--", mods_root(tid) + "/" + name}, {}, out) == 0;
}
void mod_enable(const std::string &tid, const std::string &name, bool on) { C.set(tid + ".mod:" + name, on ? "1" : "0"); }
static void tree_sig(const std::string &dir, uint64_t &h) {   // names, sizes and times of a folder's files
    if (DIR *d = opendir(dir.c_str())) {
        std::vector<std::string> names; while (dirent *e = readdir(d)) if (e->d_name[0] != '.') names.push_back(e->d_name);
        closedir(d); std::sort(names.begin(), names.end());
        for (auto &n : names) {
            std::string p = dir + "/" + n; struct stat st; if (stat(p.c_str(), &st)) continue;
            for (char c : n) h = (h ^ (unsigned char)c) * 1099511628211ull;
            if (S_ISDIR(st.st_mode)) tree_sig(p, h); else { h = (h ^ (uint64_t)st.st_size) * 1099511628211ull; h = (h ^ (uint64_t)st.st_mtime) * 1099511628211ull; }
        }
    }
}
static std::string code_mods_key_(const std::string &tid);
std::string code_mods_key(const std::string &tid) {
    std::string k = code_mods_key_(tid);
    if (ue_own_malloc(tid)) k += k.empty() ? "ue-own-malloc-3" : " ue-own-malloc-3";   // -2: FINAL FANTASY RESONANCE's Free cut (patch_upstream.py ffr_patches); -3: its shaders made again with Maxwell .FMZ (ryu_fmz)
    return k;
}
static std::string code_mods_key_(const std::string &tid) {
    uint64_t h = 1469598103934665603ull; bool any = false;
    for (auto &m : mods_of(tid)) {
        if (!m.enabled || !m.code) continue;
        any = true; for (char c : m.name) h = (h ^ (unsigned char)c) * 1099511628211ull;
        tree_sig(m.dir + "/exefs", h); tree_sig(m.dir + "/exefs_patches", h);
    }
    if (!any) return "";
    char b[32]; snprintf(b, sizeof b, "mods-%016llx", (unsigned long long)h); return b;
}
// ---------- versions ----------
std::vector<uint32_t> versions_available(const Game &g) {
    std::vector<uint32_t> v; if (g.is_nup) { v.push_back(g.version); return v; }
    if (!g.base.empty()) v.push_back(0);
    for (auto &u : g.updates) if (std::find(v.begin(), v.end(), u.version) == v.end()) v.push_back(u.version);
    return v;
}

// ---------- updates ----------
#ifndef PNL_UPDATE_REPO
#define PNL_UPDATE_REPO "christianball123/peanuts-native-linux"
#endif
std::string update_repo() { const char *r = getenv("PNL_UPDATE_REPO"); return r && *r ? r : PNL_UPDATE_REPO; }
bool version_newer(const std::string &a, const std::string &b) {
    auto parts = [](const std::string &v) { std::vector<long> o; std::string t = v; if (!t.empty() && (t[0] == 'v' || t[0] == 'V')) t = t.substr(1);
                                            for (auto &x : split(t, '.')) o.push_back(strtol(x.c_str(), nullptr, 10)); return o; };
    auto x = parts(a), y = parts(b); size_t n = std::max(x.size(), y.size()); x.resize(n, 0); y.resize(n, 0);
    for (size_t i = 0; i < n; i++) if (x[i] != y[i]) return x[i] > y[i];
    return false;
}
// The string value of "key" in a JSON text from pos on (GitHub's release JSON; escapes \" \\ \n \/ \uXXXX handled enough for names, URLs and notes)
static std::string json_value(const std::string &j, const std::string &key, size_t &pos) {
    size_t k = j.find("\"" + key + "\"", pos); if (k == std::string::npos) return "";
    size_t c = j.find(':', k); if (c == std::string::npos) return "";
    size_t i = c + 1; while (i < j.size() && isspace((unsigned char)j[i])) i++;
    if (i >= j.size()) return "";
    std::string out;
    if (j[i] != '"') { while (i < j.size() && j[i] != ',' && j[i] != '}' && !isspace((unsigned char)j[i])) out += j[i++]; pos = i; return out; }
    for (i++; i < j.size() && j[i] != '"'; i++) {
        if (j[i] == '\\' && i + 1 < j.size()) { char e = j[++i]; if (e == 'n') out += '\n'; else if (e == 't') out += ' '; else if (e == 'r') continue; else if (e == 'u' && i + 4 < j.size()) { out += '?'; i += 4; } else out += e; }
        else out += j[i];
    }
    pos = i; return out;
}
bool update_check(UpdateInfo &out, std::string &why) {
    std::string body;
    int rc = run_capture({"curl", "-fsSL", "--max-time", "12", "-H", "Accept: application/vnd.github+json", "-H", "User-Agent: peanuts-native-linux/" + P.version,
                          "https://api.github.com/repos/" + update_repo() + "/releases/latest"}, {}, body, false);   // stdout alone: started from Steam, ld.so's complaint about the overlay comes before the answer
    if (rc != 0) { why = rc == 127 || rc == -1 ? "curl is not installed" : "GitHub could not be reached (offline, or no release yet)"; return false; }
    size_t p = 0; out.version = json_value(body, "tag_name", p);
    if (out.version.empty()) { why = "GitHub's answer had no release in it"; return false; }
    if (!out.version.empty() && (out.version[0] == 'v' || out.version[0] == 'V')) out.version = out.version.substr(1);
    p = 0; out.notes = json_value(body, "body", p);
    // the assets: the AppImage and its .sha256, by name
    size_t a = body.find("\"assets\""); if (a == std::string::npos) { why = "the release has no files"; return false; }
    for (size_t q = a;;) {
        size_t before = q; std::string name = json_value(body, "name", q); if (name.empty() || q <= before) break;
        size_t q2 = q; std::string url = json_value(body, "browser_download_url", q2);
        size_t q3 = q; std::string size = json_value(body, "size", q3);
        if (name == "PeanutsNative-aarch64.AppImage") { out.url = url; if (q3 < q2 + 2000) out.size = strtoull(size.c_str(), nullptr, 10); }
        else if (name == "PeanutsNative-aarch64.AppImage.sha256") out.sha_url = url;
        q = std::max(q, q2);
    }
    if (out.url.empty()) { why = "the newest release (" + out.version + ") has no PeanutsNative-aarch64.AppImage"; return false; }
    return true;
}
bool update_possible(std::string &why) {
    const char *ai = getenv("APPIMAGE");
    if (!ai || !*ai || !is_file(ai)) { why = "this copy is not running from an AppImage file"; return false; }
    if (access(dirname_of(ai).c_str(), W_OK) != 0) { why = "the folder of " + std::string(ai) + " is read-only for you"; return false; }
    return true;
}
std::shared_ptr<Job> update_job(const UpdateInfo &u) {
    return start_job("Updating Peanuts Native to " + u.version, P.logs + "/update-" + now_stamp() + ".log", {[u](Job &j) {
        std::string why; if (!update_possible(why)) { j.add_line("[RED] " + why); return 1; }
        std::string ai = getenv("APPIMAGE"), tmp = ai + ".download";
        unlink(tmp.c_str());
        j.set_phase("Downloading " + u.version);
        int devnull = open("/dev/null", O_WRONLY | O_CLOEXEC);
        pid_t pid = spawn({"curl", "-fsSL", "--retry", "3", "--connect-timeout", "20", "-o", tmp, u.url}, {}, devnull, true);
        if (devnull >= 0) close(devnull);
        if (pid < 0) { j.add_line("[RED] curl could not start"); return 1; }
        int st = 0;
        auto sample = std::chrono::steady_clock::now();
        off_t previous = 0;
        for (;;) {
            pid_t r = waitpid(pid, &st, WNOHANG);
            if (r == pid) break;
            if (j.cancelled) { kill(-pid, SIGTERM); waitpid(pid, &st, 0); unlink(tmp.c_str()); j.add_line("cancelled"); return 1; }
            struct stat sb;
            auto now = std::chrono::steady_clock::now();
            double seconds = std::chrono::duration<double>(now - sample).count();
            if (seconds >= 2 && stat(tmp.c_str(), &sb) == 0) {
                double rate = (sb.st_size - previous) / seconds;
                sample = now;
                previous = sb.st_size;
                char status[160];
                snprintf(status, sizeof status, "Downloading  %.1f MB", sb.st_size / 1e6);
                std::string phase = status;
                if (u.size) {
                    j.progress = std::min(0.95f, (float)sb.st_size / (float)u.size * 0.95f);
                    snprintf(status, sizeof status, " of %.1f MB", u.size / 1e6);
                    phase += status;
                }
                if (rate > 0) {
                    snprintf(status, sizeof status, "  ·  %.0f KB/s", rate / 1000);
                    phase += status;
                    if (u.size > (uint64_t)sb.st_size) {
                        long long left = (long long)((u.size - sb.st_size) / rate);
                        snprintf(status, sizeof status, "  ·  ~%lld:%02lld left", left / 60, left % 60);
                        phase += status;
                    }
                } else phase += "  ·  Waiting for data";
                j.set_phase(phase);
            }
            usleep(200000);
        }
        if (!WIFEXITED(st) || WEXITSTATUS(st) != 0) { unlink(tmp.c_str()); j.add_line("[RED] the download failed (curl " + std::to_string(WIFEXITED(st) ? WEXITSTATUS(st) : -1) + ")"); return 1; }
        j.set_phase("Checking the download");
        if (!u.sha_url.empty()) {
            std::string want, got;
            if (run_capture({"curl", "-fsSL", "--max-time", "30", u.sha_url}, {}, want, false) != 0) { unlink(tmp.c_str()); j.add_line("[RED] the checksum file could not be downloaded"); return 1; }
            run_capture({"sha256sum", tmp}, {}, got, false);
            want = trim(want).substr(0, 64); got = trim(got).substr(0, 64);
            if (want.size() != 64 || want != got) { unlink(tmp.c_str()); j.add_line("[RED] the download is damaged (SHA-256 " + got + ", expected " + want + "): nothing was changed"); return 1; }
            j.add_line("SHA-256 " + got + ": correct");
        }
        struct stat sb; if (stat(tmp.c_str(), &sb) != 0 || sb.st_size < (1 << 20)) { unlink(tmp.c_str()); j.add_line("[RED] the download is too small to be the AppImage"); return 1; }
        chmod(tmp.c_str(), 0755);
        std::string old = ai + ".old"; unlink(old.c_str());
        if (link(ai.c_str(), old.c_str()) != 0) j.add_line("(could not keep the old version as " + old + ")");
        if (rename(tmp.c_str(), ai.c_str()) != 0) { j.add_line("[RED] could not replace " + ai + ": " + strerror(errno)); return 1; }
        j.add_line("Peanuts Native " + u.version + " is in place: " + ai + " (the previous version: " + old + ")");
        j.set_phase("Updated to " + u.version); j.progress = 1.f;
        return 0;
    }});
}

}  // namespace pn

namespace pn {
bool amiibo_on(const std::string &tid) { return C.game(tid, "amiibo", amiibo_fitting(tid).empty() ? "0" : "1") == "1"; }
}

// ---------- Peanuts Local ----------
namespace pn {
static const char LOCAL_B32[] = "0123456789ABCDEFGHJKMNPQRSTVWXYZ";
static const int LOCAL_PORT = 47600;
static std::string local_b32(uint64_t v, int n) { std::string o((size_t)n, '0'); for (int i = n - 1; i >= 0; i--) { o[(size_t)i] = LOCAL_B32[v & 31]; v >>= 5; } return o; }
std::string local_room_code(uint32_t ip, int port) {
    std::string code;
    if (ip >> 16 == 0xC0A8) code = "C" + local_b32(ip & 0xFFFF, 4);
    else if (ip >> 20 == 0xAC1) code = "B" + local_b32(ip & 0xFFFFF, 4);
    else if (ip >> 24 == 10) code = "A" + local_b32(ip & 0xFFFFFF, 5);
    else code = "D" + local_b32(ip, 7);
    return port == LOCAL_PORT ? code : code + local_b32((uint64_t)port, 4);
}
static int local_digit(char u) { for (int i = 0; i < 32; i++) if (LOCAL_B32[i] == u) return i; return -1; }
static bool local_normalize(const std::string &in, std::string &out) {   // upper case without spaces and '-', I and L as 1, O as 0 (upstream's RoomCode.normalize)
    out.clear();
    for (char ch : in) {
        if (ch == ' ' || ch == '-') continue;
        char u = (char)toupper((unsigned char)ch);
        if (u == 'I' || u == 'L') u = '1'; else if (u == 'O') u = '0';
        if (local_digit(u) < 0) return false;
        out += u;
    }
    return true;
}
static bool local_decode(const std::string &s, uint32_t &ip, int &port) {
    if (s.empty()) return false;
    int body; uint64_t max;
    switch (s[0]) { case 'C': body = 4; max = 1ull << 16; break; case 'B': body = 4; max = 1ull << 20; break; case 'A': body = 5; max = 1ull << 24; break; case 'D': body = 7; max = 1ull << 32; break; default: return false; }
    if ((int)s.size() != 1 + body && (int)s.size() != 1 + body + 4) return false;
    auto value = [&](size_t a, size_t b) { uint64_t v = 0; for (size_t i = a; i < b; i++) v = v << 5 | (uint64_t)local_digit(s[i]); return v; };
    uint64_t v = value(1, (size_t)(1 + body));
    if (v >= max) return false;
    ip = s[0] == 'C' ? 0xC0A80000u | (uint32_t)v : s[0] == 'B' ? 0xAC100000u | (uint32_t)v : s[0] == 'A' ? 0x0A000000u | (uint32_t)v : (uint32_t)v;
    port = LOCAL_PORT;
    if ((int)s.size() > 1 + body) { uint64_t p = value((size_t)(1 + body), s.size()); if (p < 1 || p > 65535) return false; port = (int)p; }
    return true;
}
static int local_decimal(const std::string &s, size_t digits, int max) {
    if (s.empty() || s.size() > digits) return -1;
    int v = 0; for (char ch : s) { if (ch < '0' || ch > '9') return -1; v = v * 10 + (ch - '0'); }
    return v > max ? -1 : v;
}
static bool local_address(const std::string &text, uint32_t &ip, int &port) {   // a.b.c.d with an optional :port
    std::string s = trim(text); size_t colon = s.find(':');
    auto parts = split(colon == std::string::npos ? s : s.substr(0, colon), '.');
    if (parts.size() != 4) return false;
    ip = 0; for (auto &p : parts) { int o = local_decimal(p, 3, 255); if (o < 0) return false; ip = ip << 8 | (uint32_t)o; }
    port = colon == std::string::npos ? LOCAL_PORT : local_decimal(s.substr(colon + 1), 5, 65535);
    return port >= 1;
}
static bool local_lan(uint32_t ip) { return ip >> 24 == 127 || ip >> 24 == 10 || ip >> 20 == 0xAC1 || ip >> 16 == 0xC0A8 || ip >> 16 == 0xA9FE; }
std::string local_join_error(const std::string &input) {
    std::string t = trim(input); uint32_t ip = 0; int port = 0;
    if (t.empty()) return "Type the host's room code or address.";
    if (t.find('.') != std::string::npos) {
        if (!local_address(t, ip, port) || ip >> 24 == 0 || ip >> 28 >= 14) return "That address is not complete. It looks like 192.168.x.y.";
        return local_lan(ip) ? "" : "That address is on the internet, not on this Wi-Fi.";
    }
    std::string s;
    if (!local_normalize(t, s)) return "That code has a letter codes don't use. Check it with the host.";
    if (s.size() == 16) return "That code is for the room server of Peanuts Native on Android, which this version can't use. Ask for a code made on Linux.";
    { std::string h, k; if (online_join_parse(t, h, port, k)) return ""; }
    if (s.size() > 16) return "That online code isn't right. It has 24 letters and digits (or 28). Check it with the host.";
    if (s.size() < 5 || s.size() > 12) return "Room codes have 5 to 12 characters.";
    if (!local_decode(s, ip, port)) return "That isn't a room code. Check it with the host.";
    return local_lan(ip) ? "" : "That address is on the internet, not on this Wi-Fi.";
}
bool online_join_parse(const std::string &input, std::string &host, int &port, std::string &secret) {   // the host's address as in a room code, then the room's 16 symbols
    std::string s; uint32_t ip = 0;
    if (input.find('.') != std::string::npos || !local_normalize(trim(input), s) || s.size() < 21 || s.size() > 28) return false;
    if (!local_decode(s.substr(0, s.size() - 16), ip, port) || ip >> 24 == 0 || ip >> 24 == 127 || ip >> 28 >= 14) return false;
    char b[32]; snprintf(b, sizeof b, "%u.%u.%u.%u", ip >> 24, ip >> 16 & 255, ip >> 8 & 255, ip & 255); host = b;
    secret = s.substr(s.size() - 16); return true;
}
bool local_join_parse(const std::string &input, std::string &host, int &port) {
    { std::string k; if (online_join_parse(input, host, port, k)) return true; }
    if (!local_join_error(input).empty()) return false;
    std::string t = trim(input), s; uint32_t ip = 0;
    bool ok = t.find('.') != std::string::npos ? local_address(t, ip, port) : (local_normalize(t, s) && local_decode(s, ip, port));
    if (!ok) return false;
    char b[32]; snprintf(b, sizeof b, "%u.%u.%u.%u", ip >> 24, ip >> 16 & 255, ip >> 8 & 255, ip & 255); host = b;
    return true;
}
std::vector<uint32_t> local_lan_ipv4s() {
    std::vector<uint32_t> wifi, other;
    struct ifaddrs *ifs = nullptr;
    if (getifaddrs(&ifs) != 0) return {};
    for (struct ifaddrs *i = ifs; i; i = i->ifa_next) {
        if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET || !(i->ifa_flags & IFF_UP) || (i->ifa_flags & IFF_LOOPBACK)) continue;
        uint32_t ip = ntohl(((struct sockaddr_in *)i->ifa_addr)->sin_addr.s_addr);
        if (!local_lan(ip) || ip >> 24 == 127) continue;
        std::string n = i->ifa_name ? i->ifa_name : "";
        auto &v = n.rfind("wl", 0) == 0 ? wifi : other;   // wlan0, wlp1s0: the Wi-Fi first
        if (std::find(v.begin(), v.end(), ip) == v.end()) v.push_back(ip);
    }
    freeifaddrs(ifs);
    wifi.insert(wifi.end(), other.begin(), other.end());
    return wifi;
}
std::string local_player_id() {
    auto valid = [](const std::string &s) {
        if (s.size() != 32 || s == "78626c000000000153574e4154495645" || s == std::string(32, '0')) return false;   // the first user's fixed Uid, every device's
        for (char ch : s) if (!(ch >= '0' && ch <= '9') && !(ch >= 'a' && ch <= 'f')) return false;
        return true; };
    std::string id = C.get("local_player_id");
    if (valid(id)) return id;
    for (int tries = 0; tries < 4; tries++) {
        unsigned char b[16] = {0}; bool got = false;
        int fd = open("/dev/urandom", O_RDONLY | O_CLOEXEC);
        if (fd >= 0) { got = read(fd, b, sizeof b) == (ssize_t)sizeof b; close(fd); }
        if (!got) { srand((unsigned)time(nullptr) ^ ((unsigned)getpid() << 8) ^ (unsigned)tries); for (auto &x : b) x = (unsigned char)(rand() & 255); }
        char h[33]; for (int i = 0; i < 16; i++) snprintf(h + 2 * i, 3, "%02x", b[i]);
        id = h;
        if (valid(id)) { C.set("local_player_id", id); return id; }
    }
    return "5045414e5554534c494e555800000001";
}
std::string local_mods_value(const std::string &tid) {
    std::vector<std::string> on;
    for (auto &m : mods_of(tid)) if (m.enabled && (m.romfs || m.code)) on.push_back(m.name);
    if (on.empty()) return "0000000000000000";   // upstream's value for a start without mods (ModsFingerprint.NONE)
    std::sort(on.begin(), on.end());
    uint64_t h = 1469598103934665603ull;   // FNV-1a of the names: devices with the same mods on agree, one with others is turned away at the join
    for (auto &n : on) { for (unsigned char ch : n) { h ^= ch; h *= 1099511628211ull; } h ^= 0xff; h *= 1099511628211ull; }
    if (!h) h = 1;
    char b[17]; snprintf(b, sizeof b, "%016llx", (unsigned long long)h); return b;
}
}  // namespace pn
