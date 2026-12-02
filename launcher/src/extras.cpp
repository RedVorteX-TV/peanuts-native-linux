// Peanuts Native for Linux — the player's Miis and amiibo, as the Android app keeps them (dev.peanuts.mii.MiiStore, dev.peanuts.amiibo.AmiiboStore / AmiiboDb /
// AmiiboBin): <data>/mii/miis.tsv and database.bin (DM_MII_DB), <data>/amiibo/own/<ID>-<UID>/tag.txt; the AmiiboAPI table <share>/amiibo_db.tsv.
#include "core.hpp"
#include "extras.hpp"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <dirent.h>
#include <random>
#include <sys/stat.h>
#include <unistd.h>

namespace pn {

// ---------- Miis ----------
static std::vector<MiiField> make_fields() {
    std::vector<MiiField> f = {
        {"gender", 40, "Gender", 0, 1, "Profile"}, {"favorite_color", 39, "Favourite colour", 0, 11, "Profile"}, {"height", 41, "Height", 0, 127, "Profile"},
        {"build", 42, "Build", 0, 127, "Profile"}, {"faceline_type", 45, "Face shape", 0, 11, "Face"}, {"faceline_color", 46, "Skin colour", 0, 9, "Face"},
        {"faceline_wrinkle", 47, "Wrinkles", 0, 11, "Face"}, {"faceline_make", 48, "Make-up", 0, 11, "Face"}, {"hair_type", 49, "Hair style", 0, 131, "Hair"},
        {"hair_color", 50, "Hair colour", 0, 99, "Hair"}, {"hair_flip", 51, "Hair parting flipped", 0, 1, "Hair"}, {"eye_type", 52, "Eyes", 0, 59, "Eyes"},
        {"eye_color", 53, "Eye colour", 0, 99, "Eyes"}, {"eye_scale", 54, "Eye size", 0, 7, "Eyes"}, {"eye_aspect", 55, "Eye height", 0, 6, "Eyes"},
        {"eye_rotate", 56, "Eye rotation", 0, 7, "Eyes"}, {"eye_x", 57, "Eye spacing", 0, 12, "Eyes"}, {"eye_y", 58, "Eye position", 0, 18, "Eyes"},
        {"eyebrow_type", 59, "Eyebrows", 0, 23, "Eyebrows"}, {"eyebrow_color", 60, "Eyebrow colour", 0, 99, "Eyebrows"}, {"eyebrow_scale", 61, "Eyebrow size", 0, 8, "Eyebrows"},
        {"eyebrow_aspect", 62, "Eyebrow height", 0, 6, "Eyebrows"}, {"eyebrow_rotate", 63, "Eyebrow rotation", 0, 11, "Eyebrows"}, {"eyebrow_x", 64, "Eyebrow spacing", 0, 12, "Eyebrows"},
        {"eyebrow_y", 65, "Eyebrow position", 3, 18, "Eyebrows"}, {"nose_type", 66, "Nose", 0, 17, "Nose"}, {"nose_scale", 67, "Nose size", 0, 8, "Nose"},
        {"nose_y", 68, "Nose position", 0, 18, "Nose"}, {"mouth_type", 69, "Mouth", 0, 35, "Mouth"}, {"mouth_color", 70, "Mouth colour", 0, 99, "Mouth"},
        {"mouth_scale", 71, "Mouth size", 0, 8, "Mouth"}, {"mouth_aspect", 72, "Mouth height", 0, 6, "Mouth"}, {"mouth_y", 73, "Mouth position", 0, 18, "Mouth"},
        {"beard_type", 75, "Beard", 0, 5, "Facial hair"}, {"beard_color", 74, "Beard colour", 0, 99, "Facial hair"}, {"mustache_type", 76, "Mustache", 0, 5, "Facial hair"},
        {"mustache_scale", 77, "Mustache size", 0, 8, "Facial hair"}, {"mustache_y", 78, "Mustache position", 0, 16, "Facial hair"}, {"glass_type", 79, "Glasses", 0, 19, "Glasses"},
        {"glass_color", 80, "Glasses colour", 0, 99, "Glasses"}, {"glass_scale", 81, "Glasses size", 0, 7, "Glasses"}, {"glass_y", 82, "Glasses position", 0, 20, "Glasses"},
        {"mole_type", 83, "Mole", 0, 1, "Mole"}, {"mole_scale", 84, "Mole size", 0, 8, "Mole"}, {"mole_x", 85, "Mole across", 0, 16, "Mole"}, {"mole_y", 86, "Mole down", 0, 30, "Mole"},
    };
    return f;
}
const std::vector<MiiField> &mii_fields() { static const std::vector<MiiField> f = make_fields(); return f; }
static const MiiField *mii_field(const std::string &k) { for (auto &f : mii_fields()) if (k == f.key) return &f; return nullptr; }

// The console's six default Miis (hle_mii.c mii_defs, Ryujinx's DefaultMii, MIT), in mii_fields' order
static const int DEFAULTS[6][46] = {
    {0, 4, 64, 64, 0, 4, 0, 0, 68, 8, 0, 2, 8, 4, 3, 4, 2, 12, 6, 8, 4, 3, 6, 2, 10, 1, 4, 9, 23, 19, 4, 3, 13, 0, 8, 0, 4, 10, 0, 8, 4, 10, 0, 4, 2, 20},
    {0, 5, 64, 64, 0, 0, 0, 0, 55, 6, 0, 2, 12, 4, 3, 4, 2, 12, 6, 6, 4, 3, 6, 2, 10, 1, 4, 9, 23, 19, 4, 3, 13, 0, 8, 0, 4, 10, 0, 8, 4, 10, 0, 4, 2, 20},
    {0, 0, 64, 64, 0, 1, 0, 0, 33, 1, 0, 2, 8, 4, 3, 4, 2, 12, 6, 1, 4, 3, 6, 2, 10, 1, 4, 9, 23, 19, 4, 3, 13, 0, 8, 0, 4, 10, 0, 8, 4, 10, 0, 4, 2, 20},
    {1, 2, 64, 64, 0, 2, 0, 0, 24, 8, 0, 4, 8, 4, 3, 3, 2, 12, 0, 8, 4, 3, 6, 2, 10, 1, 4, 9, 23, 19, 4, 3, 13, 0, 8, 0, 4, 10, 0, 8, 4, 10, 0, 4, 2, 20},
    {1, 6, 64, 64, 0, 0, 0, 0, 14, 7, 0, 4, 13, 4, 3, 3, 2, 12, 0, 7, 4, 3, 6, 2, 10, 1, 4, 9, 23, 19, 4, 3, 13, 0, 8, 0, 4, 10, 0, 8, 4, 10, 0, 4, 2, 20},
    {1, 7, 64, 64, 0, 0, 0, 0, 12, 1, 0, 4, 8, 4, 3, 3, 2, 12, 0, 1, 4, 3, 6, 2, 10, 1, 4, 9, 23, 19, 4, 3, 13, 0, 8, 0, 4, 10, 0, 8, 4, 10, 0, 4, 2, 20},
};

int Mii::get(const std::string &k) const { auto i = v.find(k); return i == v.end() ? 0 : i->second; }
void Mii::set(const std::string &k, int x) { const MiiField *f = mii_field(k); if (f) v[k] = std::max(f->min, std::min(f->max, x)); }

static std::mt19937 &rng() { static std::mt19937 r((unsigned)time(nullptr) ^ (unsigned)getpid()); return r; }
static void new_id(uint8_t id[16]) {   // a UUID version 4, as the mii service makes create IDs
    FILE *f = fopen("/dev/urandom", "rb"); size_t got = f ? fread(id, 1, 16, f) : 0; if (f) fclose(f);
    for (size_t i = got; i < 16; i++) id[i] = (uint8_t)rng()();
    id[6] = (id[6] & 0x0f) | 0x40; id[8] = (id[8] & 0x3f) | 0x80;
}
static size_t u8_len(const std::string &s) { size_t n = 0; for (unsigned char c : s) if ((c & 0xc0) != 0x80) n++; return n; }
std::string mii_clean_name(const std::string &s) {
    std::string t; for (char c : s) t += (c == '\t' || c == '\n' || c == '\r') ? ' ' : c;
    t = trim(t); if (t.empty()) t = "Mii";
    if (u8_len(t) > 10) { size_t n = 0, i = 0; for (; i < t.size(); i++) if (((unsigned char)t[i] & 0xc0) != 0x80) { if (n == 10) break; n++; } t = t.substr(0, i); }
    return t;
}
Mii mii_default(int idx, const std::string &name) {
    Mii m; m.name = mii_clean_name(name); new_id(m.id);
    idx = std::max(0, std::min(5, idx));
    for (size_t i = 0; i < mii_fields().size(); i++) m.set(mii_fields()[i].key, DEFAULTS[idx][i]);
    return m;
}
Mii mii_random(const std::string &name) {
    auto &r = rng(); Mii m = mii_default((int)(r() % 6), name);
    for (const char *k : {"gender", "favorite_color", "faceline_type", "faceline_color", "hair_type", "hair_flip", "eye_type", "eyebrow_type", "nose_type", "mouth_type"}) {
        const MiiField *f = mii_field(k); m.set(k, f->min + (int)(r() % (unsigned)(f->max - f->min + 1)));
    }
    m.set("hair_color", (int)(r() % 8)); m.set("eyebrow_color", m.get("hair_color")); m.set("eye_color", 8 + (int)(r() % 6));
    m.set("height", 32 + (int)(r() % 64)); m.set("build", 32 + (int)(r() % 64));
    return m;
}
std::string mii_hex(const uint8_t id[16]) { char b[33]; for (int i = 0; i < 16; i++) snprintf(b + 2 * i, 3, "%02x", id[i]); return b; }

static std::string mii_dir() { return P.data + "/mii"; }
std::string mii_database_path() { return mii_dir() + "/database.bin"; }

std::vector<Mii> mii_load() {
    std::vector<Mii> out;
    for (auto &line : split(read_file(mii_dir() + "/miis.tsv", 1 << 20), '\n')) {
        auto c = split(line, '\t');
        if (c.size() < 3 || c[0].size() != 32) continue;
        Mii m; bool ok = true;
        for (int i = 0; i < 16; i++) { char *e; long v = strtol(c[0].substr(2 * i, 2).c_str(), &e, 16); if (*e) ok = false; m.id[i] = (uint8_t)v; }
        if (!ok) continue;
        m.name = mii_clean_name(c[1]);
        for (size_t i = 0; i < mii_fields().size(); i++) m.set(mii_fields()[i].key, DEFAULTS[0][i]);
        for (auto &kv : split(c[2], ',')) { size_t e = kv.find('='); if (e != std::string::npos && e > 0) m.set(kv.substr(0, e), atoi(kv.c_str() + e + 1)); }
        out.push_back(m);
        if (out.size() == 100) break;
    }
    return out;
}

static void put16(std::string &b, size_t at, uint16_t v) { b[at] = (char)(v & 0xff); b[at + 1] = (char)(v >> 8); }
std::string mii_charinfo(const Mii &m) {
    std::string b(0x58, '\0');
    memcpy(&b[0], m.id, 16);
    // the nickname as UTF-16 (10 characters at most)
    std::u16string u; std::string n = mii_clean_name(m.name);
    for (size_t i = 0; i < n.size();) {
        unsigned char c = (unsigned char)n[i]; uint32_t cp; int len = c < 0x80 ? 1 : c < 0xe0 ? 2 : c < 0xf0 ? 3 : 4;
        cp = len == 1 ? c : len == 2 ? c & 0x1f : len == 3 ? c & 0x0f : c & 0x07;
        for (int k = 1; k < len && i + k < n.size(); k++) cp = cp << 6 | ((unsigned char)n[i + k] & 0x3f);
        i += len;
        if (cp >= 0x10000) { cp -= 0x10000; u += (char16_t)(0xd800 + (cp >> 10)); u += (char16_t)(0xdc00 + (cp & 0x3ff)); } else u += (char16_t)cp;
    }
    for (size_t i = 0; i < 11 && i < u.size(); i++) put16(b, 16 + 2 * i, (uint16_t)u[i]);
    for (auto &f : mii_fields()) b[f.offset] = (char)std::max(f.min, std::min(f.max, m.get(f.key)));
    return b;
}

bool mii_save(const std::vector<Mii> &miis) {
    mkdirs(mii_dir());
    std::string tsv, db = std::string("PNMII1\0\0", 8);
    uint32_t n = (uint32_t)std::min<size_t>(miis.size(), 100);
    for (int i = 0; i < 4; i++) db += (char)(n >> (8 * i) & 0xff);
    for (uint32_t i = 0; i < n; i++) {
        const Mii &m = miis[i];
        tsv += mii_hex(m.id) + "\t" + mii_clean_name(m.name) + "\t";
        bool first = true;
        for (auto &f : mii_fields()) { if (!first) tsv += ","; first = false; tsv += std::string(f.key) + "=" + std::to_string(m.get(f.key)); }
        tsv += "\n";
        db += mii_charinfo(m);
    }
    auto put = [](const std::string &p, const std::string &s) { std::string t = p + ".tmp"; return write_file(t, s) && rename(t.c_str(), p.c_str()) == 0; };
    return put(mii_dir() + "/miis.tsv", tsv) && put(mii_database_path(), db);
}

// The colours behind the colour numbers (MiiLook, from vee / FFL): for the editor's picture
static const uint32_t COMMON_COLOR[100] = {
    0x2D2828, 0x402010, 0x5C180A, 0x7C3A14, 0x787880, 0x4E3E10, 0x885818, 0xD0A04A, 0x000000, 0x6C7070, 0x663C2C, 0x605E30, 0x4654A8, 0x387058, 0x603810, 0xA81008,
    0x203068, 0xA86000, 0x787068, 0xD85208, 0xF00C08, 0xF54848, 0xF09A74, 0x8C5040, 0x842626, 0xFF7366, 0xFFA6A6, 0xFFC0BA, 0x732E3B, 0x991F3D, 0x8A173E, 0xB53E42,
    0xC71E56, 0xB05381, 0xC7546E, 0xFA7597, 0xFCACC9, 0xFFC9D8, 0x311C40, 0x37283D, 0x4C184D, 0x6F42B3, 0x855CB8, 0xC083CC, 0xA893C9, 0xC5ACE6, 0xEEBEFA, 0xD2C5ED,
    0x191F40, 0x123F66, 0x2A82D4, 0x57B4F2, 0x7AC5DE, 0x89A6FA, 0x84BDFA, 0xA1E3FF, 0x0B2E36, 0x013D3B, 0x0D4F59, 0x236663, 0x307E8C, 0x4FAEB0, 0x7AC49E, 0x7FD4C0,
    0x87E5B6, 0x0A4A35, 0x437A00, 0x027562, 0x369970, 0x4BAD1A, 0x92BF0A, 0x63C788, 0x9EE042, 0x96DE7E, 0xBBF2AA, 0x99932B, 0xA69563, 0xCCC039, 0xCCB987, 0xD9CC82,
    0xD5D96F, 0xD5E683, 0xD8FA9D, 0x7D4500, 0xE6BB7A, 0xFEE24A, 0xFADE82, 0xF7EA9C, 0xFAF89B, 0xA64D1E, 0xFF960D, 0xD19B69, 0xFFB266, 0xFFC28C, 0xE5CFB1, 0x414141,
    0x9B9B9B, 0xBEBEBE, 0xDCD7CD, 0xFFFFFF,
};
static const uint32_t FACELINE_COLOR[10] = {0xFFD3AD, 0xFFB66B, 0xDE7942, 0xFFAA8C, 0xAD5129, 0x632C18, 0xFFBEA5, 0xFFC58F, 0x8C3C23, 0x3C2D23};
static const uint32_t FAVORITE_COLOR[12] = {0xD21E14, 0xFF6E19, 0xFFD820, 0x78D220, 0x007830, 0x0A48B4, 0x3CAADE, 0xF55A7D, 0x7328AD, 0x483818, 0xE0E0E0, 0x181814};
uint32_t mii_color_rgb(const std::string &key, int v) {
    if (key == "faceline_color") return FACELINE_COLOR[std::max(0, std::min(9, v))];
    if (key == "favorite_color") return FAVORITE_COLOR[std::max(0, std::min(11, v))];
    return COMMON_COLOR[std::max(0, std::min(99, v))];
}

// ---------- amiibo ----------
static std::string amiibo_root() { return P.data + "/amiibo"; }
std::string amiibo_dir() { return amiibo_root(); }

const AmiiboDb &amiibo_db() {
    static AmiiboDb db; static bool loaded = false;
    if (loaded) return db;
    loaded = true;
    for (auto &line : split(read_file(P.share + "/amiibo_db.tsv", 8 << 20), '\n')) {
        if (line.empty() || line[0] == '#') continue;
        auto f = split(line, '\t');
        if (f[0] == "A" && f.size() >= 3) { db.all.push_back({f[1], f[2]}); db.names[f[1]] = f[2]; }
        else if (f[0] == "S" && f.size() >= 3) db.series[lower(f[1])] = f[2];
        else if (f[0] == "W" && f.size() >= 3) { size_t n = (size_t)atoi(f[1].c_str()); if (db.words.size() <= n) db.words.resize(n + 1); db.words[n] = f[2]; }
        else if (f[0] == "U" && f.size() >= 5) {
            std::string tid = f[1]; for (auto &c : tid) c = (char)toupper((unsigned char)c);
            int w = atoi(f[2].c_str());
            for (auto &id : split(f[4], ',')) { auto &u = db.uses[tid][id]; if (std::find(u.begin(), u.end(), w) == u.end()) u.push_back(w); }
        }
    }
    std::sort(db.all.begin(), db.all.end(), [](const AmiiboInfo &a, const AmiiboInfo &b) { return lower(amiibo_title(a.name)) < lower(amiibo_title(b.name)); });
    return db;
}
std::string amiibo_title(const std::string &name) { size_t i = name.find(" - "); return i == std::string::npos ? name : name.substr(0, i) + " (" + name.substr(i + 3) + ")"; }
std::string amiibo_name_of(const std::string &id) {
    auto &db = amiibo_db(); auto i = db.names.find(lower(id));
    return i != db.names.end() ? i->second : "amiibo " + id.substr(0, 8) + " " + id.substr(8);
}
std::string amiibo_series_of(const std::string &id) {
    if (id.size() != 16) return ""; auto &db = amiibo_db(); auto i = db.series.find(lower(id.substr(12, 2))); return i == db.series.end() ? "" : i->second;
}
std::vector<AmiiboInfo> amiibo_fitting(const std::string &tid) {
    std::vector<AmiiboInfo> out; auto &db = amiibo_db(); std::string t = tid; for (auto &c : t) c = (char)toupper((unsigned char)c);
    auto u = db.uses.find(t); if (u == db.uses.end()) return out;
    for (auto &a : db.all) if (u->second.count(a.id)) out.push_back(a);
    return out;
}
std::string amiibo_uses(const std::string &tid, const std::string &id) {
    auto &db = amiibo_db(); std::string t = tid; for (auto &c : t) c = (char)toupper((unsigned char)c);
    auto u = db.uses.find(t); if (u == db.uses.end()) return "";
    auto w = u->second.find(lower(id)); if (w == u->second.end()) return "";
    std::string s; for (int x : w->second) if (x >= 0 && (size_t)x < db.words.size() && !db.words[x].empty()) s += (s.empty() ? "" : "; ") + db.words[x];
    return s;
}

std::vector<OwnAmiibo> amiibo_own() {
    std::vector<OwnAmiibo> out; std::string root = amiibo_root() + "/own";
    DIR *d = opendir(root.c_str()); if (!d) return out;
    while (dirent *e = readdir(d)) {
        if (e->d_name[0] == '.') continue;
        OwnAmiibo o; o.key = e->d_name; o.dir = root + "/" + o.key;
        for (auto &l : split(read_file(o.dir + "/tag.txt"), '\n')) {
            size_t q = l.find('='); if (q == std::string::npos) continue;
            std::string k = l.substr(0, q), v = trim(l.substr(q + 1));
            if (k == "id") o.id = lower(v); else if (k == "uid") o.uid = lower(v); else if (k == "from") o.from = v;
        }
        if (o.id.size() != 16 || o.uid.size() != 14) continue;
        o.name = amiibo_name_of(o.id);
        DIR *a = opendir(o.dir.c_str());
        if (a) { while (dirent *f = readdir(a)) if (!strncmp(f->d_name, "area-", 5) && strstr(f->d_name, ".bin")) o.areas++; closedir(a); }
        out.push_back(o);
    }
    closedir(d);
    std::sort(out.begin(), out.end(), [](const OwnAmiibo &a, const OwnAmiibo &b) { return lower(amiibo_title(a.name)) < lower(amiibo_title(b.name)); });
    return out;
}

static bool add_own(const std::string &id, const std::string &uid, const std::string &from, const std::string &file, std::string &key) {
    key = id + "-" + uid; std::string d = amiibo_root() + "/own/" + key;
    if (is_file(d + "/tag.txt")) return true;   // already one of the player's
    if (!mkdirs(d)) return false;
    char now[32]; snprintf(now, sizeof now, "%lld", (long long)time(nullptr) * 1000);
    return write_file(d + "/tag.txt", "id=" + id + "\nuid=" + uid + "\nfrom=" + from + "\nfile=" + file + "\nadded=" + now + "\n");
}
std::string amiibo_add_listed(const std::string &id) {
    for (auto &o : amiibo_own()) if (o.id == lower(id) && o.from == "list") return o.key;   // the player's copy of it, with its game data
    uint8_t u[7]; for (auto &b : u) b = (uint8_t)rng()(); u[0] = 0x04;
    char uid[15]; for (int i = 0; i < 7; i++) snprintf(uid + 2 * i, 3, "%02x", u[i]);
    std::string key; return add_own(lower(id), uid, "list", "", key) ? key : "";
}
// A .bin dump (532, 540 or 572 bytes): the UID (pages 0 and 1, without the check byte) and the ID (plain at 0x54); nothing encrypted is read
static bool read_bin(const std::string &p, std::string &id, std::string &uid) {
    struct stat st{}; if (stat(p.c_str(), &st) != 0 || (st.st_size != 532 && st.st_size != 540 && st.st_size != 572)) return false;
    std::string b = read_file(p, 1024); if (b.size() != (size_t)st.st_size) return false;
    char h[3]; id.clear(); uid.clear();
    for (int i = 0; i < 8; i++) { snprintf(h, 3, "%02x", (unsigned char)b[0x54 + i]); id += h; }
    for (int i : {0, 1, 2, 4, 5, 6, 7}) { snprintf(h, 3, "%02x", (unsigned char)b[i]); uid += h; }
    return id != "0000000000000000";
}
int amiibo_import(const std::string &path, std::string &why) {
    std::vector<std::string> files;
    std::function<void(const std::string &, int)> walk = [&](const std::string &d, int depth) {
        DIR *dir = opendir(d.c_str()); if (!dir) return;
        while (dirent *e = readdir(dir)) {
            std::string n = e->d_name; if (n[0] == '.') continue; std::string f = d + "/" + n;
            if (is_dir(f)) { if (depth < 4) walk(f, depth + 1); } else if (lower(n).size() > 4 && lower(n).substr(lower(n).size() - 4) == ".bin") files.push_back(f);
        }
        closedir(dir);
    };
    if (is_dir(path)) walk(path, 0); else files.push_back(path);
    int added = 0;
    for (auto &f : files) {
        std::string id, uid, key;
        if (!read_bin(f, id, uid)) continue;
        if (add_own(id, uid, "file", basename_of(f), key)) added++;
    }
    if (!added) why = files.size() == 1 ? "This is not an amiibo dump (.bin of 532, 540 or 572 bytes)." : "No amiibo dumps (.bin) found there.";
    return added;
}
bool amiibo_remove(const std::string &key) {
    if (key.empty() || key.find('/') != std::string::npos || key[0] == '.') return false;
    std::string out; return run_capture({"rm", "-rf", amiibo_root() + "/own/" + key}, {}, out) == 0;
}

}  // namespace pn
