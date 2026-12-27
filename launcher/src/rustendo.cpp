// Peanuts Native for Linux — online play on Rustendo (rustendo.network), the community's free server for the Switch's online services:
//  - which games it runs: its public list (GET /api/games), read at the start, every few hours and before a game starts, so a game it adds works without an update here;
//  - the account: signed in on Rustendo's own website in the browser (OAuth with PKCE, a redirect to this device), so the password is never seen here;
//  - what a game needs at its start: a game token, the servers' addresses, their CA and keys, asked for each time and never built in. The engine's side is
//    dm/peanuts/net (scripts/patch_upstream.py).
// Rustendo's guide for apps like this one: https://rustendo.network/docs/recomp
#include "core.hpp"

#include <algorithm>
#include <arpa/inet.h>
#include <cerrno>
#include <cstring>
#include <fcntl.h>
#include <future>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <signal.h>
#include <sys/file.h>
#include <sys/random.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <unistd.h>

namespace pn {

// This port's app on Rustendo (its Dashboard › Developer apps). Public, not a secret: an app that signs in with PKCE has none. Empty: Settings asks for one
static const char *const APP_ID = "764dd1f6afb0a112";
static const char *const SCOPES = "identity presence game";

static std::string server() {   // another server: rustendo_server=https://... in settings.ini (a self-hosted Rustendo)
    const char *e = getenv("PNL_RUSTENDO_API"); std::string s = trim(e && *e ? std::string(e) : C.get("rustendo_server"));
    while (!s.empty() && s.back() == '/') s.pop_back();
    return s.rfind("https://", 0) == 0 || s.rfind("http://", 0) == 0 ? s : "https://rustendo.network";
}
std::string rustendo_app_id() { return *APP_ID ? APP_ID : trim(C.get("rustendo_app_id")); }
bool rustendo_app_builtin() { return *APP_ID != 0; }
static std::string dir() { std::string d = P.data + "/rustendo"; mkdirs(d); chmod(d.c_str(), 0700); return d; }
static std::string tag() {   // each server's files apart: one server's tokens never reach another
    std::string s = server(), o; if (s == "https://rustendo.network") return "";
    for (char c : s.substr(s.find("//") + 2)) o += isalnum((unsigned char)c) ? c : '_';
    return "-" + o;
}
static bool write_private(const std::string &path, const std::string &text) {   // whole or not at all, readable by this user alone
    std::string t = path + ".tmp" + std::to_string(getpid()); unlink(t.c_str());
    int fd = open(t.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_CLOEXEC, 0600); if (fd < 0) return false;
    bool ok = write(fd, text.data(), text.size()) == (ssize_t)text.size(); ok = close(fd) == 0 && ok;
    if (ok && rename(t.c_str(), path.c_str()) == 0) return true;
    unlink(t.c_str()); return false;
}

// ---------- JSON, as much as the API's answers need ----------
struct JV {
    enum T { Null, Bool, Num, Str, Arr, Obj } t = Null;
    std::string s; std::vector<JV> a; std::vector<std::string> k;   // s: a string's text, a number's digits, "true"; a: an array's or object's values, k: the object's keys
    const JV &operator[](const char *key) const { static const JV none; for (size_t i = 0; i < k.size() && i < a.size(); i++) if (k[i] == key) return a[i]; return none; }
    std::string str() const { return t == Str || t == Num ? s : ""; }
    long long num() const { return t == Num || t == Str ? strtoll(s.c_str(), nullptr, 10) : 0; }
};
struct JP {
    const std::string &j; size_t i = 0; int depth = 0;
    void ws() { while (i < j.size() && isspace((unsigned char)j[i])) i++; }
    static void utf8(std::string &o, unsigned c) {
        if (c < 0x80) o += (char)c; else if (c < 0x800) { o += (char)(0xc0 | c >> 6); o += (char)(0x80 | (c & 63)); }
        else if (c < 0x10000) { o += (char)(0xe0 | c >> 12); o += (char)(0x80 | (c >> 6 & 63)); o += (char)(0x80 | (c & 63)); }
        else { o += (char)(0xf0 | c >> 18); o += (char)(0x80 | (c >> 12 & 63)); o += (char)(0x80 | (c >> 6 & 63)); o += (char)(0x80 | (c & 63)); }
    }
    bool hex4(unsigned &c) { if (i + 4 > j.size()) return false; char b[5] = {}; memcpy(b, &j[i], 4); char *e; c = (unsigned)strtoul(b, &e, 16); i += 4; return e == b + 4; }
    bool str(std::string &out) {
        if (i >= j.size() || j[i] != '"') return false;
        for (i++; i < j.size() && j[i] != '"'; i++) {
            if (j[i] != '\\') { out += j[i]; continue; }
            if (++i >= j.size()) return false;
            switch (j[i]) {
            case 'n': out += '\n'; break; case 't': out += '\t'; break; case 'r': case 'b': case 'f': break;
            case 'u': { i++; unsigned c, d; if (!hex4(c)) return false;
                        if (c >= 0xd800 && c < 0xdc00 && j.compare(i, 2, "\\u") == 0) { i += 2; if (!hex4(d)) return false; c = 0x10000 + ((c - 0xd800) << 10) + (d - 0xdc00); }
                        utf8(out, c); i--; break; }
            default: out += j[i];
            }
        }
        if (i >= j.size()) return false;
        i++; return true;
    }
    bool value(JV &v) {
        ws(); if (i >= j.size() || depth > 32) return false;
        char c = j[i]; depth++; bool ok = true;
        if (c == '"') { v.t = JV::Str; ok = str(v.s); }
        else if (c == '{' || c == '[') {
            char end = c == '{' ? '}' : ']'; v.t = c == '{' ? JV::Obj : JV::Arr; i++; ws();
            if (i < j.size() && j[i] == end) i++;
            else for (;;) {
                std::string k; ws();
                if (c == '{') { if (!str(k)) { ok = false; break; } ws(); if (i >= j.size() || j[i++] != ':') { ok = false; break; } }
                JV x; if (!value(x)) { ok = false; break; }
                if (c == '{') v.k.push_back(k);
                v.a.push_back(std::move(x));
                ws(); if (i >= j.size()) { ok = false; break; }
                if (j[i] == ',') { i++; continue; }
                ok = j[i++] == end; break;
            }
        } else {
            size_t b = i; while (i < j.size() && (isalnum((unsigned char)j[i]) || strchr("+-.", j[i]))) i++;
            v.s = j.substr(b, i - b); ok = !v.s.empty();
            v.t = v.s == "null" ? JV::Null : v.s == "true" || v.s == "false" ? JV::Bool : JV::Num;
        }
        depth--; return ok;
    }
};
static JV json(const std::string &s) { JP p{s}; JV v; if (!p.value(v)) return JV(); return v; }
static std::string quoted(const std::string &s) { std::string o = "\""; for (char c : s) { if (c == '"' || c == '\\') o += '\\'; if ((unsigned char)c >= 0x20) o += c; } return o + "\""; }   // for JSON and for curl's config file

// ---------- HTTP: curl, its request in a private file, so no token is ever on a command line ----------
struct Answer { int status = 0; std::string body; };
static Answer http(const std::string &method, const std::string &path, const std::string &token = "", const std::string &body = "", int seconds = 10) {
    static std::atomic<unsigned> n{0};
    std::string url = server() + path, f = dir() + "/request" + std::to_string(getpid()) + "-" + std::to_string(n++);
    std::string c = "url = " + quoted(url) + "\nrequest = " + quoted(method) + "\nsilent\nmax-time = " + std::to_string(seconds) + "\nconnect-timeout = 6\nmax-filesize = 4000000\n"
                    "proto = \"=http,https\"\nuser-agent = " + quoted("peanuts-native-linux/" + P.version) + "\nheader = \"Accept: application/json\"\nwrite-out = \"\\n%{http_code}\"\n";
    if (!token.empty()) c += "header = " + quoted("Authorization: Bearer " + token) + "\n";
    if (!body.empty()) c += "data-raw = " + quoted(body) + "\nheader = " + quoted(std::string("Content-Type: ") + (body[0] == '{' ? "application/json" : "application/x-www-form-urlencoded")) + "\n";
    Answer a; std::string out;
    if (!write_private(f, c)) return a;
    // its stdout alone: started from Steam, the overlay in LD_PRELOAD makes ld.so print an error before the answer, which then was no JSON ("error 200" at the sign-in)
    run_capture({"curl", "-q", "-K", f}, {"LD_PRELOAD="}, out, false); unlink(f.c_str());
    size_t k = out.rfind('\n'); if (k == std::string::npos) return a;
    a.status = atoi(out.c_str() + k + 1); a.body = out.substr(0, k); return a;
}
static std::string refusal(const Answer &a) {   // what the website refused, as something the player can act on (its reasons are matched by their text: it has no codes)
    std::string why = json(a.body)["error"].str(); auto says = [&](const char *t) { return strcasestr(why.c_str(), t) != nullptr; };
    if (!a.status) return "Rustendo did not answer. Check your internet connection.";
    if (says("verify your email")) return "Confirm your email address first: Rustendo sent you a message when you made the account.";
    if (says("suspended")) return "Rustendo says this account is suspended.";
    if (says("scope")) return "The sign-in lacks a permission. Sign out, then sign in again and allow everything it asks.";
    if (a.status == 401) return "The Rustendo sign-in has run out. Sign in again in Settings.";
    return "Rustendo answered: " + (why.empty() ? "error " + std::to_string(a.status) : why);
}

// ---------- which games work online ----------
static std::mutex g_mu;   // everything below that is static and not atomic
static std::map<std::string, RustendoGame> g_games; static long long g_games_at = 0; static bool g_games_loaded = false;
static std::vector<std::string> g_new;   // games that began to work online since the last look, for the launcher to tell
static bool parse_games(const std::string &body, std::map<std::string, RustendoGame> &out) {
    JV v = json(body); if (v.t != JV::Arr || v.a.empty()) return false;
    for (auto &g : v.a) {
        RustendoGame r; r.name = g["name"].str(); r.tid = g["title_id"].str(); r.supported = g["status"].str() == "supported"; r.status = g["status"].str(); r.players = (int)g["online"].num();
        for (auto &c : r.tid) c = (char)toupper((unsigned char)c);
        if (r.tid.size() == 16) out[r.tid] = r;
    }
    return !out.empty();
}
static void games_load() {   // under g_mu: the list as last read, or what was true when this was written (December 2026)
    if (g_games_loaded) return;
    g_games_loaded = true; std::string f = dir() + "/games" + tag() + ".json"; struct stat st;
    if (stat(f.c_str(), &st) == 0 && parse_games(read_file(f, 4 << 20), g_games)) { g_games_at = st.st_mtime; return; }
    for (auto &p : {std::pair<const char *, const char *>{"01006F8002326000", "Animal Crossing: New Horizons"}, {"0100152000022000", "Mario Kart 8 Deluxe"}}) {
        RustendoGame r; r.tid = p.first; r.name = p.second; r.supported = true; r.status = "supported"; g_games[r.tid] = r;
    }
}
bool rustendo_check(int seconds) {   // reads the list now
    Answer a = http("GET", "/api/games", "", "", seconds); std::map<std::string, RustendoGame> now;
    if (a.status != 200 || !parse_games(a.body, now)) return false;
    std::lock_guard<std::mutex> l(g_mu); games_load();
    for (auto &p : now) if (p.second.supported) { auto it = g_games.find(p.first); if (it == g_games.end() || !it->second.supported) g_new.push_back(p.first); }
    g_games = now; g_games_at = time(nullptr); write_private(dir() + "/games" + tag() + ".json", a.body);
    return true;
}
bool rustendo_game(const std::string &tid, RustendoGame &out) {
    std::lock_guard<std::mutex> l(g_mu); games_load();
    auto it = g_games.find(tid); if (it == g_games.end()) return false;
    out = it->second; return true;
}
long long rustendo_checked() { std::lock_guard<std::mutex> l(g_mu); games_load(); return g_games_at; }
std::vector<std::string> rustendo_new_games() { std::lock_guard<std::mutex> l(g_mu); auto r = g_new; g_new.clear(); return r; }
static void picture_check();
void rustendo_watch() {   // the launcher's: now, then every three hours while it is open (ten minutes after a try that failed)
    std::thread([] { for (;;) { bool ok = rustendo_check(12); picture_check(); sleep(ok ? 3 * 3600 : 600); } }).detach();
}
// The version Rustendo runs a game at, where it runs just one: another version cannot meet the players there. "" when it names none
static bool version_fits(const std::string &tid, const std::string &have, std::string &want) {
    if (tid == "0100152000022000") { want = "4.0.1"; return have == want; }
    if (tid == "01006F8002326000") { want = "3.0.3"; return have.rfind("3.0.", 0) == 0; }
    return true;
}
static std::string display_version(const Game &g) {
    if (g.cat) for (auto &b : g.cat->builds) if (b.second == g.version) return b.first;
    return "";
}
RustendoState rustendo_state(const Game &g, std::string *text) {
    RustendoGame r; std::string t; RustendoState s = RustendoState::No;
    if (!rustendo_game(g.tid, r) || !r.supported) t = r.status == "planned" ? "Online doesn't work yet · Rustendo plans to add this game" : "Online doesn't work yet";
    else if (aw_mode(g)) t = "Online doesn't work yet with the Asterwake engine";
    else {
        std::string want, have = display_version(g);
        if (!version_fits(g.tid, have, want)) { s = RustendoState::Version; t = "Online needs version " + want + " of this game" + (have.empty() ? "" : " (yours is " + have + ")"); }
        else if (!rustendo_signed_in()) { s = RustendoState::SignIn; t = "Online works: sign in to Rustendo in Settings"; }
        else if (C.game(g.tid, "rustendo", "1") != "1") { s = RustendoState::Off; t = "Online works · turned off in Game settings"; }
        else { s = RustendoState::On; t = "Online works" + (r.players > 0 ? " · " + std::to_string(r.players) + (r.players == 1 ? " player" : " players") + " online" : std::string()); }
    }
    if (text) *text = t;
    return s;
}

// ---------- the account ----------
struct Account { std::string access, refresh, name, code, country; unsigned long long pid = 0; long long until = 0; };   // until: when access runs out
static Account g_acc; static bool g_acc_loaded = false;
static std::string account_file() { return dir() + "/account" + tag() + ".json"; }
static Account account_read() {
    Account a; JV v = json(read_file(account_file(), 1 << 16));
    a.access = v["access"].str(); a.refresh = v["refresh"].str(); a.name = v["name"].str(); a.code = v["friend_code"].str(); a.country = v["country"].str();
    a.pid = strtoull(v["pid"].str().c_str(), nullptr, 10); a.until = v["until"].num(); return a;
}
static bool account_write(const Account &a) {
    { std::lock_guard<std::mutex> l(g_mu); g_acc = a; g_acc_loaded = true; }
    return write_private(account_file(), "{\"access\":" + quoted(a.access) + ",\"refresh\":" + quoted(a.refresh) + ",\"name\":" + quoted(a.name) + ",\"friend_code\":" + quoted(a.code) +
                                         ",\"country\":" + quoted(a.country) + ",\"pid\":\"" + std::to_string(a.pid) + "\",\"until\":" + std::to_string(a.until) + "}\n");
}
static Account account() { std::lock_guard<std::mutex> l(g_mu); if (!g_acc_loaded) { g_acc = account_read(); g_acc_loaded = true; } return g_acc; }
bool rustendo_signed_in() { return !account().refresh.empty(); }
std::string rustendo_name() { Account a = account(); return a.name + (a.code.empty() ? "" : " · friend code " + a.code); }
// The player's profile picture. Rustendo's website draws it from the profile's background, character and frame (or the name's initials on a colour, as on the
// site) at an address that spells those out, so a new choice is a new address: the file's name is that address's hash. picture.txt names the one in use
static std::string g_pic; static bool g_pic_loaded = false;
static std::string picture_name() { return dir() + "/picture" + tag() + ".txt"; }
static void picture_set(const std::string &file) {   // "" none
    std::string old; { std::lock_guard<std::mutex> l(g_mu); old = g_pic_loaded ? g_pic : trim(read_file(picture_name(), 256)); g_pic = file; g_pic_loaded = true; }
    if (file.empty()) unlink(picture_name().c_str()); else write_private(picture_name(), file + "\n");
    if (old != file && old.rfind("picture-", 0) == 0 && old.find('/') == std::string::npos) unlink((dir() + "/" + old).c_str());
}
std::string rustendo_picture() {   // its file, "" with nobody signed in or none yet
    if (!rustendo_signed_in()) return "";
    std::lock_guard<std::mutex> l(g_mu);
    if (!g_pic_loaded) { g_pic = trim(read_file(picture_name(), 256)); g_pic_loaded = true; }
    return g_pic.rfind("picture-", 0) || g_pic.find('/') != std::string::npos ? "" : dir() + "/" + g_pic;
}
void rustendo_sign_out() {
    Account a = account(); { std::lock_guard<std::mutex> l(g_mu); g_acc = Account(); g_acc_loaded = true; }
    unlink(account_file().c_str()); picture_set("");
    if (!a.refresh.empty()) std::thread([t = a.refresh] { http("POST", "/oauth/revoke", "", "token=" + t); }).detach();
}
static std::string pct(const std::string &s) { std::string o; char b[4]; for (unsigned char c : s) if (isalnum(c) || strchr("-._~", c)) o += (char)c; else { snprintf(b, sizeof b, "%%%02X", c); o += b; } return o; }
static bool tokens_from(const Answer &r, Account &a) {
    JV v = json(r.body); std::string t = v["access_token"].str(), n = v["refresh_token"].str(); if (r.status != 200 || t.empty()) return false;
    a.access = t; if (!n.empty()) a.refresh = n;
    long long ttl = v["expires_in"].num(); a.until = time(nullptr) + (ttl > 0 ? ttl : 3600); return true;
}
// A token for the website, renewed when it has under two minutes left. A refresh token works once, so one renewal at a time, over every copy of the launcher
// (the lock), and the file is read again first: another copy may have renewed it. seconds: how long to wait at most
static std::string access_token(std::string &why, int seconds = 10) {
    int lk = open((dir() + "/lock").c_str(), O_RDWR | O_CREAT | O_CLOEXEC, 0600); if (lk >= 0) flock(lk, LOCK_EX);
    struct Unlock { int fd; ~Unlock() { if (fd >= 0) close(fd); } } u{lk};
    Account a = account_read(); { std::lock_guard<std::mutex> l(g_mu); g_acc = a; g_acc_loaded = true; }
    if (a.refresh.empty()) { why = "Not signed in to Rustendo."; return ""; }
    if (!a.access.empty() && a.until - time(nullptr) > 120) return a.access;
    Answer r = http("POST", "/oauth/token", "", "grant_type=refresh_token&refresh_token=" + pct(a.refresh) + "&client_id=" + pct(rustendo_app_id()), seconds);
    if (tokens_from(r, a)) { if (!account_write(a)) why = "The Rustendo sign-in could not be saved."; return a.access; }
    why = refusal(r);
    if (r.status == 400 || r.status == 401) {   // it no longer takes this sign-in: a new one is needed
        a = Account(); account_write(a); unlink(account_file().c_str()); why = "The Rustendo sign-in has run out. Sign in again in Settings.";
    }
    return "";
}

// ---------- signing in ----------
static void sha256(const std::string &m, uint8_t out[32]) {
    static const uint32_t K[64] = {
        0x428a2f98,0x71374491,0xb5c0fbcf,0xe9b5dba5,0x3956c25b,0x59f111f1,0x923f82a4,0xab1c5ed5,0xd807aa98,0x12835b01,0x243185be,0x550c7dc3,0x72be5d74,0x80deb1fe,0x9bdc06a7,0xc19bf174,
        0xe49b69c1,0xefbe4786,0x0fc19dc6,0x240ca1cc,0x2de92c6f,0x4a7484aa,0x5cb0a9dc,0x76f988da,0x983e5152,0xa831c66d,0xb00327c8,0xbf597fc7,0xc6e00bf3,0xd5a79147,0x06ca6351,0x14292967,
        0x27b70a85,0x2e1b2138,0x4d2c6dfc,0x53380d13,0x650a7354,0x766a0abb,0x81c2c92e,0x92722c85,0xa2bfe8a1,0xa81a664b,0xc24b8b70,0xc76c51a3,0xd192e819,0xd6990624,0xf40e3585,0x106aa070,
        0x19a4c116,0x1e376c08,0x2748774c,0x34b0bcb5,0x391c0cb3,0x4ed8aa4a,0x5b9cca4f,0x682e6ff3,0x748f82ee,0x78a5636f,0x84c87814,0x8cc70208,0x90befffa,0xa4506ceb,0xbef9a3f7,0xc67178f2};
    uint32_t h[8] = {0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
    std::string d = m; d += (char)0x80; while (d.size() % 64 != 56) d += (char)0;
    for (int i = 7; i >= 0; i--) d += (char)((uint64_t)m.size() * 8 >> (8 * i));
    auto rr = [](uint32_t x, int n) { return x >> n | x << (32 - n); };
    for (size_t o = 0; o < d.size(); o += 64) {
        uint32_t w[64], v[8]; memcpy(v, h, sizeof v);
        for (int i = 0; i < 16; i++) { const uint8_t *q = (const uint8_t *)&d[o + 4 * i]; w[i] = (uint32_t)q[0] << 24 | q[1] << 16 | q[2] << 8 | q[3]; }
        for (int i = 16; i < 64; i++) w[i] = w[i - 16] + (rr(w[i - 15], 7) ^ rr(w[i - 15], 18) ^ w[i - 15] >> 3) + w[i - 7] + (rr(w[i - 2], 17) ^ rr(w[i - 2], 19) ^ w[i - 2] >> 10);
        for (int i = 0; i < 64; i++) {
            uint32_t a = v[7] + (rr(v[4], 6) ^ rr(v[4], 11) ^ rr(v[4], 25)) + ((v[4] & v[5]) ^ (~v[4] & v[6])) + K[i] + w[i];
            uint32_t b = (rr(v[0], 2) ^ rr(v[0], 13) ^ rr(v[0], 22)) + ((v[0] & v[1]) ^ (v[0] & v[2]) ^ (v[1] & v[2]));
            v[7] = v[6]; v[6] = v[5]; v[5] = v[4]; v[4] = v[3] + a; v[3] = v[2]; v[2] = v[1]; v[1] = v[0]; v[0] = a + b;
        }
        for (int i = 0; i < 8; i++) h[i] += v[i];
    }
    for (int i = 0; i < 32; i++) out[i] = (uint8_t)(h[i / 4] >> (24 - 8 * (i % 4)));
}
static std::string b64url(const uint8_t *p, size_t n) {
    static const char A[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_"; std::string o;
    for (size_t i = 0; i < n; i += 3) { uint32_t v = p[i] << 16 | (i + 1 < n ? p[i + 1] << 8 : 0) | (i + 2 < n ? p[i + 2] : 0); for (int k = 0; k < 4; k++) if (i * 8 + k * 6 < n * 8) o += A[v >> (18 - 6 * k) & 63]; }
    return o;
}
static std::string unb64(const std::string &s) {
    std::string o; uint32_t v = 0; int n = 0;
    for (char c : s) { int d = c >= 'A' && c <= 'Z' ? c - 'A' : c >= 'a' && c <= 'z' ? c - 'a' + 26 : c >= '0' && c <= '9' ? c - '0' + 52 : c == '-' || c == '+' ? 62 : c == '_' || c == '/' ? 63 : -1; if (d < 0) break; v = v << 6 | d; if ((n += 6) >= 8) { n -= 8; o += (char)(v >> n & 255); } }
    return o;
}
static std::string query_value(const std::string &url, const std::string &key) {   // key's value in a URL's query, decoded
    size_t q = url.find('?'); if (q == std::string::npos) return "";
    for (auto &kv : split(url.substr(q + 1, url.find_first_of(" #\r\n", q) - q - 1), '&')) if (kv.rfind(key + "=", 0) == 0) {
        std::string v = kv.substr(key.size() + 1), o;
        for (size_t i = 0; i < v.size(); i++) if (v[i] == '%' && i + 2 < v.size()) { o += (char)strtoul(v.substr(i + 1, 2).c_str(), nullptr, 16); i += 2; } else o += v[i] == '+' ? ' ' : v[i];
        return o;
    }
    return "";
}
static std::atomic<int> g_sign{0};   // 0 nothing, 1 waiting for the browser, 2 talking to Rustendo, 3 signed in, 4 not
static std::string g_sign_text, g_sign_paste, g_sign_url;   // under g_mu
static std::atomic<bool> g_sign_stop{false};
int rustendo_sign_state(std::string *text) { std::lock_guard<std::mutex> l(g_mu); if (text) *text = g_sign_text; return g_sign; }
std::string rustendo_sign_url() { std::lock_guard<std::mutex> l(g_mu); return g_sign_url; }
static void sign_say(int s, const std::string &t) { std::lock_guard<std::mutex> l(g_mu); g_sign_text = t; g_sign = s; }
void rustendo_sign_cancel() { g_sign_stop = true; }
void rustendo_sign_paste(const std::string &address) { std::lock_guard<std::mutex> l(g_mu); g_sign_paste = trim(address); }   // the address the browser ended on, when it could not reach this device
static void open_browser(const std::string &url) {   // Game Mode has no desktop browser: Steam's own opens the page there
    std::string o;
    if (const char *t = getenv("PNL_RUSTENDO_BROWSER")) run_capture({t, url}, {}, o);   // the tests'
    else if (!(steam_game_mode() && run_capture({"timeout", "15", "steam", "steam://openurl/" + url}, {}, o) == 0)) run_capture({"timeout", "15", "xdg-open", url}, {}, o);
}
static std::string page(const char *title, const char *text) {
    std::string b = std::string("<!doctype html><meta charset=utf-8><meta name=viewport content='width=device-width'><title>Peanuts Native</title><body style='font:20px sans-serif;background:#0c121e;color:#eceff4;text-align:center;padding-top:20vh'><h1>") + title + "</h1><p>" + text;
    return "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: " + std::to_string(b.size()) + "\r\nCache-Control: no-store\r\nReferrer-Policy: no-referrer\r\nConnection: close\r\n\r\n" + b;
}
static JV account_details(const std::string &tok, Account &a) {   // the name, friend code, country and player number behind a sign-in
    JV v = json(http("GET", "/api/me", tok).body);
    a.name = v["display_name"].str(); if (a.name.empty()) a.name = v["username"].str(); if (a.name.empty()) a.name = "Rustendo player";
    a.code = v["friend_code"].str(); a.country = v["country"].str(); a.pid = strtoull(v["pid"].str().c_str(), nullptr, 10); return v;
}
static void picture_fetch(const JV &me, unsigned long long pid) {   // me: /api/me's answer
    std::string name = me["display_name"].str(); if (name.empty()) name = me["username"].str(); if (name.empty()) return;
    const JV &av = me["avatar"]; auto part = [&](const char *k) { std::string v = av[k].str(); return v.empty() || v == "null" ? std::string("null") : quoted(v); };
    std::string spec = "{\"b\":" + part("background") + ",\"i\":" + part("icon") + ",\"f\":" + part("frame") + ",\"n\":" + quoted(name) + "}";
    uint8_t h[32]; sha256(server() + spec, h); char hex[33]; for (int i = 0; i < 16; i++) snprintf(hex + 2 * i, 3, "%02x", h[i]);
    std::string file = std::string("picture-") + hex + ".jpg", path = dir() + "/" + file;
    if (!is_file(path)) {
        Answer r = http("GET", "/icons/avatar/256/" + b64url((const uint8_t *)spec.data(), spec.size()));
        if (r.status != 200 || r.body.size() < 64 || (r.body.compare(0, 2, "\xff\xd8") && r.body.compare(0, 4, "\x89PNG"))) return;   // the one there was stays
        if (!write_private(path, r.body)) return;
    }
    if (account().pid == pid) picture_set(file); else unlink(path.c_str());   // signed out, or in as another player, meanwhile
}
static void picture_check() {
    if (!rustendo_signed_in()) return;
    std::string why, tok = access_token(why); if (tok.empty()) return;
    unsigned long long pid = account().pid; JV me = json(http("GET", "/api/me", tok).body);
    if (pid && strtoull(me["pid"].str().c_str(), nullptr, 10) == pid) picture_fetch(me, pid);
}
static void sign_in_run() {
    uint8_t rnd[48], h[32];
    if (getrandom(rnd, sizeof rnd, 0) != (ssize_t)sizeof rnd) return sign_say(4, "This device gave no random numbers.");
    std::string verifier = b64url(rnd, 32), state = b64url(rnd + 32, 16); sha256(verifier, h);
    int s = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC, 0); sockaddr_in a = {}; a.sin_family = AF_INET; a.sin_addr.s_addr = htonl(INADDR_LOOPBACK); socklen_t al = sizeof a;
    if (s < 0 || bind(s, (sockaddr *)&a, sizeof a) || listen(s, 8) || getsockname(s, (sockaddr *)&a, &al)) { if (s >= 0) close(s); return sign_say(4, "This device could not wait for the browser's answer."); }
    std::string redirect = "http://127.0.0.1:" + std::to_string(ntohs(a.sin_port)) + "/callback";
    std::string url = server() + "/oauth/authorize?client_id=" + pct(rustendo_app_id()) + "&redirect_uri=" + pct(redirect) + "&response_type=code&scope=" + pct(SCOPES) + "&state=" + state +
                      "&code_challenge=" + b64url(h, 32) + "&code_challenge_method=S256";
    { std::lock_guard<std::mutex> l(g_mu); g_sign_url = url; g_sign_paste.clear(); }
    sign_say(1, "Waiting for you to sign in and press Allow in the browser…");
    std::thread([url] { open_browser(url); }).detach();
    std::string code, denied; long long end = time(nullptr) + 900;
    while (code.empty() && denied.empty() && !g_sign_stop && time(nullptr) < end) {
        std::string got; { std::lock_guard<std::mutex> l(g_mu); got.swap(g_sign_paste); }
        int c = -1;
        if (got.empty()) {
            pollfd p = {s, POLLIN, 0}; if (poll(&p, 1, 300) <= 0) continue;
            if ((c = accept4(s, nullptr, nullptr, SOCK_CLOEXEC)) < 0) continue;
            timeval tv = {3, 0}; setsockopt(c, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof tv); char b[4096]; ssize_t n;
            while (got.size() < 16384 && got.find("\r\n") == std::string::npos && (n = recv(c, b, sizeof b, 0)) > 0) got.append(b, (size_t)n);
            got = got.rfind("GET /callback?", 0) == 0 ? got.substr(4, got.find(' ', 4) - 4) : "";
        }
        bool ours = !got.empty() && query_value(got, "state") == state;   // any other page that reaches this port is not Rustendo's answer to this sign-in
        if (ours) { code = query_value(got, "code"); if (code.empty()) { denied = query_value(got, "error"); if (denied.empty()) denied = "no answer"; } }
        if (c >= 0) {
            std::string r = !ours ? "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\nConnection: close\r\n\r\n" : code.empty() ? page("Not signed in", "You can close this page and try again in Peanuts Native.") : page("You are signed in", "You can close this page and go back to Peanuts Native.");
            if (send(c, r.data(), r.size(), MSG_NOSIGNAL) < 0) {}
            shutdown(c, SHUT_WR); close(c);
        } else if (!ours && !got.empty()) sign_say(1, "That address is not the one this sign-in ends on. It starts with http://127.0.0.1 and has \"code=\" in it.");
    }
    close(s); { std::lock_guard<std::mutex> l(g_mu); g_sign_url.clear(); }
    if (code.empty()) return sign_say(4, g_sign_stop ? "Sign-in cancelled." : denied.empty() ? "The browser gave no answer in 15 minutes." : denied == "access_denied" ? "You did not allow Peanuts Native to use the account." : "Rustendo refused the sign-in: " + denied);
    sign_say(2, "Signing in…");
    Account acc; Answer r = http("POST", "/oauth/token", "", "grant_type=authorization_code&code=" + pct(code) + "&code_verifier=" + verifier + "&redirect_uri=" + pct(redirect) + "&client_id=" + pct(rustendo_app_id()), 20);
    if (!tokens_from(r, acc) || acc.refresh.empty()) return sign_say(4, refusal(r));
    JV me = account_details(acc.access, acc);
    if (!account_write(acc)) return sign_say(4, "The sign-in could not be saved in " + dir() + ".");
    picture_fetch(me, acc.pid);
    // a game token is asked for right away: Rustendo gives none until the account's email address is confirmed, which is better told now than at a game's start
    Answer t = http("GET", "/api/game/id-token", acc.access);
    sign_say(3, t.status == 200 ? "Signed in." : "Signed in, but games can't go online yet. " + refusal(t));
}
void rustendo_sign_in() {
    if (g_sign == 1 || g_sign == 2) return;
    if (rustendo_app_id().empty()) return sign_say(4, "This release has no Rustendo app ID yet: enter one above.");
    g_sign_stop = false; sign_say(1, "Opening your browser…"); std::thread(sign_in_run).detach();
}

// ---------- a game's start, and while it runs ----------
static std::string g_play_tid; static std::atomic<long long> g_token_until{0}, g_next_presence{0}; static std::atomic<bool> g_tick_busy{false};
static std::string token_file() { return dir() + "/game-token"; }
static std::string ipv4(const std::string &host) {   // the engine redirects to IPv4 addresses, all a Switch knows
    addrinfo hi = {}, *r = nullptr; hi.ai_family = AF_INET; hi.ai_socktype = SOCK_STREAM; char b[INET_ADDRSTRLEN] = "";
    if (host.empty() || getaddrinfo(host.c_str(), nullptr, &hi, &r) || !r) return "";
    inet_ntop(AF_INET, &((sockaddr_in *)r->ai_addr)->sin_addr, b, sizeof b); freeaddrinfo(r); return b;
}
static bool game_token(const std::string &tok, unsigned long long &pid, std::string &why, int seconds = 10) {
    Answer r = http("GET", "/api/game/id-token", tok, "", seconds); JV v = json(r.body); std::string t = v["id_token"].str(); auto part = split(t, '.');
    if (r.status != 200 || part.size() != 3) { why = refusal(r); return false; }
    unsigned long long p = strtoull(json(unb64(part[1]))["pid"].str().c_str(), nullptr, 10); if (p) pid = p;   // the player number the token itself carries is the one the servers go by
    if (!write_private(token_file(), t)) { why = "The game's token could not be written."; return false; }
    long long ttl = v["expires_in"].num(); g_token_until = time(nullptr) + (ttl > 0 ? ttl : 3600); return true;
}
// The start lines of a game that plays online. "": it does; else why it plays offline this time (also "" with no lines: a game that is not online at all)
std::string rustendo_play_begin(const Game &g, std::vector<std::string> &env) {
    { std::lock_guard<std::mutex> l(g_mu); g_play_tid.clear(); }
    if (!rustendo_signed_in()) return "";
    if (time(nullptr) - rustendo_checked() > 6 * 3600) rustendo_check(4);   // started from Steam: the launcher's own checks do not run then
    if (rustendo_state(g) != RustendoState::On) return "";
    std::string why, tok = access_token(why); if (tok.empty()) return why;
    unsigned long long pid = account().pid; std::string w2;
    auto cfg = std::async(std::launch::async, [&] {
        Answer r; if (g.tid == "0100152000022000") r = http("GET", "/api/developers/network-config?game=mk8dx", tok);
        if (r.status != 200) r = http("GET", "/api/developers/network-config", tok);
        return r; });
    auto pin = std::async(std::launch::async, [] { return http("GET", "/api/tls-pins"); });
    bool ok = game_token(tok, pid, w2); Answer c = cfg.get(), k = pin.get();
    if (!ok) return w2;
    if (c.status != 200) return refusal(c);
    JV v = json(c.body); std::string ip = ipv4(v["server_host"].str()), nat = ipv4(v["nat_host"].str()), ca = v["ca_pem"].str(), pins;
    if (server().rfind("https://", 0) == 0) for (auto &x : json(k.body)["pins"].a) {   // over HTTPS alone, where the website's own certificate vouches for the answer
        std::string b = unb64(x.str()); if (b.size() != 32) continue;
        char h[3]; pins += pins.empty() ? "*=" : ",*="; for (unsigned char ch : b) { snprintf(h, sizeof h, "%02x", ch); pins += h; }
    }
    if (ip.empty() || nat.empty() || !pid) return "Rustendo gave no server address this game can use.";
    if (ca.empty() && pins.empty()) return "Rustendo gave no key to know its servers by.";
    std::string cf = dir() + "/ca.pem"; if (!write_private(cf, ca)) return "Rustendo's certificate could not be written.";
    env.push_back("PN_ONLINE=1"); env.push_back("PN_NEXTENDO_PID=" + std::to_string(pid)); env.push_back("PN_NEXTENDO_SERVER=" + ip); env.push_back("PN_NEXTENDO_NAT=" + nat);
    env.push_back("PNL_RUSTENDO_TOKEN=" + token_file()); if (!ca.empty()) env.push_back("PNL_RUSTENDO_CA=" + cf);
    env.push_back("PN_NEXTENDO_PIN=" + pins);
    std::string cc = account().country; if (cc.size() == 2) env.push_back("PN_NEXTENDO_COUNTRY=" + cc);
    std::lock_guard<std::mutex> l(g_mu); g_play_tid = g.tid; g_next_presence = 0; return "";
}
void rustendo_play_tick() {   // often, while a game runs: a new game token before the old one runs out, and "playing" for the friends who look, once a minute
    long long now = time(nullptr); std::string tid; { std::lock_guard<std::mutex> l(g_mu); tid = g_play_tid; }
    if (tid.empty() || (now < g_next_presence && g_token_until - now > 600) || g_tick_busy.exchange(true)) return;
    if (now >= g_next_presence) g_next_presence = now + 60;
    std::thread([tid, now] {
        std::string why, tok = access_token(why);
        if (!tok.empty()) {
            unsigned long long pid = 0;
            if (g_token_until - now <= 600 && !game_token(tok, pid, why)) sleep(20);
            http("POST", "/api/presence", tok, "{\"status\":1,\"app_id\":" + quoted(tid) + "}");
        } else sleep(20);
        g_tick_busy = false;
    }).detach();
}
void rustendo_play_end() {
    std::string tid; { std::lock_guard<std::mutex> l(g_mu); tid.swap(g_play_tid); } if (tid.empty()) return;
    unlink(token_file().c_str());
    Account a = account(); if (!a.access.empty() && a.until > time(nullptr)) http("POST", "/api/presence", a.access, "{\"status\":0,\"app_id\":" + quoted(tid) + "}", 3);
}

}   // namespace pn
