// Peanuts Native for Linux: what Splatoon Raiders' own files and its running record say, for its companion (ci/aw/pnl_raiders.cpp): the places to raid with the Salmonids, rewards,
// scrolls and compasses of each, the game's field notes, the relics, and what the ship and the gadgets cost, in the language the game is played in. Read from the player's own copy
// while it runs; none of it is in this program. After RaidersTable, RaidersWords, RaidersState, WeaveTable and bntx_pics.h of Alpine 2.0.875
// (github.com/AlpineBuilds/alpine-releases, GPL-3.0-or-later), in C++.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <algorithm>
#include <cstdint>
#include <cstring>
#include <map>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>
#include <vector>
#include <functional>

namespace raiders {
using Bytes = std::vector<uint8_t>;
using str = std::string;
struct Bad : std::runtime_error { using std::runtime_error::runtime_error; };
using Source = std::function<Bytes(const str &)>;   // one of the game's files, whole and unpacked; throws Bad

// ---------- reading with bounds ----------
struct View {
    const uint8_t *b; size_t n;
    void need(uint64_t o, uint64_t k) const { if (o > n || k > n - o) throw Bad("a broken file"); }
    uint8_t u8(uint64_t o) const { need(o, 1); return b[o]; }
    uint16_t u16(uint64_t o) const { need(o, 2); uint16_t v; memcpy(&v, b + o, 2); return v; }
    uint32_t u32(uint64_t o) const { need(o, 4); uint32_t v; memcpy(&v, b + o, 4); return v; }
    uint64_t u64(uint64_t o) const { need(o, 8); uint64_t v; memcpy(&v, b + o, 8); return v; }
    str z(uint64_t o) const { need(o, 1); const void *e = memchr(b + o, 0, n - o); if (!e) throw Bad("a broken file"); return str((const char *)b + o, (const char *)e); }
};
// The number the game's tables give a name (MurmurHash3, 32 bits, seed 0)
inline uint32_t rotl(uint32_t v, int k) { return v << k | v >> (32 - k); }
inline uint32_t hash(const str &s) {
    auto mix = [](uint32_t k) { return rotl(k * 0xCC9E2D51u, 15) * 0x1B873593u; };
    uint32_t h = 0; size_t i = 0; for (; i + 4 <= s.size(); i += 4) { uint32_t k; memcpy(&k, s.data() + i, 4); h ^= mix(k); h = rotl(h, 13) * 5 + 0xE6546B64u; }
    uint32_t k = 0; for (size_t j = s.size(); j-- > i;) k = k << 8 | (uint8_t)s[j];
    if (i < s.size()) h ^= mix(k);
    h ^= (uint32_t)s.size(); h ^= h >> 16; h *= 0x85EBCA6Bu; h ^= h >> 13; h *= 0xC2B2AE35u; return h ^ h >> 16;
}

// ---------- tables (BYML) ----------
struct Val {
    enum Kind { NIL, NUM, REAL, WORD, LIST, MAP, HASHED } k = NIL;
    long long num = 0; double real = 0; str word; std::vector<Val> list; std::map<str, Val> map; std::vector<uint32_t> by;   // by: the keys of a map that has hashes for them, each for the value in its place in list
    const Val &operator[](const char *key) const;
    bool is_map() const { return k == MAP || k == HASHED; }
    int i() const { return k == NUM ? (int)num : k == REAL ? (int)real : 0; }
};
inline const Val &Val::operator[](const char *key) const { static const Val &none = *new Val; if (k == HASHED) { uint32_t h = hash(key); for (size_t i = 0; i < by.size(); i++) if (by[i] == h) return list[i]; return none; } auto i = map.find(key); return i == map.end() ? none : i->second; }
class Table {
    View x; std::vector<str> keys, words; int nodes = 0;
    std::vector<str> strings(uint32_t o) { std::vector<str> s; if (!o) return s; uint32_t n = x.u32(o) >> 8; if (n > x.n / 4) throw Bad("a broken table"); for (uint32_t i = 0; i < n; i++) s.push_back(x.z((uint64_t)o + x.u32(o + 4 + 4ull * i))); return s; }
    Val node(uint32_t o, int deep) {
        if (deep > 40 || ++nodes > 2000000) throw Bad("a table nested too deep");
        uint32_t w = x.u32(o), kind = w & 255, n = w >> 8; if (n > x.n / 4) throw Bad("a broken table");
        Val r;
        if (kind == 0xC0) { r.k = Val::LIST; uint64_t at = (uint64_t)o + 4 + ((n + 3ull) & ~3ull); r.list.reserve(n); for (uint32_t i = 0; i < n; i++) r.list.push_back(value(x.u8((uint64_t)o + 4 + i), at + 4ull * i, deep)); return r; }
        if (kind == 0xC1) { r.k = Val::MAP; for (uint32_t i = 0; i < n; i++) { uint64_t q = (uint64_t)o + 4 + 8ull * i; uint32_t v = x.u32(q), key = v & 0xFFFFFF; if (key >= keys.size()) throw Bad("a broken table"); r.map[keys[key]] = value(v >> 24, q + 4, deep); } return r; }
        if (kind == 0x20 || kind == 0x21) {   // a map whose keys are hashes of 4 or 8 bytes; the kinds of its values come after them
            r.k = Val::HASHED; uint32_t wide = kind == 0x20 ? 4 : 8, each = wide + 4; uint64_t kinds = (uint64_t)o + 4 + (uint64_t)n * each;
            for (uint32_t i = 0; i < n; i++) { uint64_t q = (uint64_t)o + 4 + (uint64_t)i * each; r.by.push_back(x.u32(q)); r.list.push_back(value(x.u8(kinds + i), q + wide, deep)); } return r;
        }
        throw Bad("a table's node of kind " + std::to_string(kind));
    }
    Val value(uint32_t kind, uint64_t o, int deep) {
        uint32_t v = x.u32(o); Val r;
        switch (kind) {
        case 0xA0: if (v >= words.size()) throw Bad("a broken table"); r.k = Val::WORD; r.word = words[v]; return r;
        case 0xC0: case 0xC1: case 0x20: case 0x21: return node(v, deep + 1);
        case 0xD0: r.k = Val::NUM; r.num = v != 0; return r;
        case 0xD1: case 0xD3: r.k = Val::NUM; r.num = (int32_t)v; return r;
        case 0xD2: { float f; memcpy(&f, &v, 4); r.k = Val::REAL; r.real = f == f && f > -1e9f && f < 1e9f ? f : 0; return r; }
        case 0xD4: case 0xD5: r.k = Val::NUM; r.num = (long long)x.u64(v); return r;
        case 0xD6: { uint64_t q = x.u64(v); double d; memcpy(&d, &q, 8); r.k = Val::REAL; r.real = d == d && d > -1e9 && d < 1e9 ? d : 0; return r; }
        case 0xFF: return r;
        default: throw Bad("a table's value of kind " + std::to_string(kind));
        }
    }
    explicit Table(const Bytes &b) : x{b.data(), b.size()} { if (b.size() < 16 || b[0] != 'Y' || b[1] != 'B') throw Bad("no table"); keys = strings(x.u32(4)); words = strings(x.u32(8)); }
public:
    static Val of(const Bytes &b) { Table t(b); uint32_t root = t.x.u32(12); return root ? t.node(root, 0) : Val(); }
};

// ---------- archives (SARC): the files whose names are in want ----------
inline std::map<str, Bytes> files(const Bytes &b, const std::vector<str> &want) {
    View x{b.data(), b.size()}; if (b.size() < 32 || memcmp(b.data(), "SARC", 4)) throw Bad("no archive");
    uint32_t at = x.u16(4), data = x.u32(12), n = x.u16(at + 6ull); uint64_t names = at + 12ull + 16ull * n + 8; std::map<str, Bytes> m;
    for (uint32_t i = 0; i < n; i++) {
        uint64_t o = at + 12ull + 16ull * i; str s = x.z(names + 4ull * (x.u32(o + 4) & 0xFFFFFF)); if (std::find(want.begin(), want.end(), s) == want.end()) continue;
        uint64_t p = (uint64_t)data + x.u32(o + 8), e = (uint64_t)data + x.u32(o + 12); if (e < p) throw Bad("a broken archive"); x.need(p, e - p); m[s] = Bytes(b.begin() + (long)p, b.begin() + (long)e);
    }
    return m;
}

// ---------- texts (msbt) ----------
static const char HOLE[] = "\xEE\x80\x80";   // U+E000: where the game puts a word of its own into a text
inline void utf8(str &o, uint32_t c) { if (c < 0x80) o += (char)c; else if (c < 0x800) { o += (char)(0xC0 | c >> 6); o += (char)(0x80 | (c & 63)); } else if (c < 0x10000) { o += (char)(0xE0 | c >> 12); o += (char)(0x80 | (c >> 6 & 63)); o += (char)(0x80 | (c & 63)); } else { o += (char)(0xF0 | c >> 18); o += (char)(0x80 | (c >> 12 & 63)); o += (char)(0x80 | (c >> 6 & 63)); o += (char)(0x80 | (c & 63)); } }
inline str replaced(str s, const str &a, const str &b) { for (size_t p = 0; (p = s.find(a, p)) != str::npos; p += b.size()) s.replace(p, a.size(), b); return s; }
inline str squeezed(const str &s) { str o; bool gap = false; for (unsigned char c : s) if (c == ' ' || (c >= 9 && c <= 13)) gap = true; else { if (gap && !o.empty()) o += ' '; gap = false; o += (char)c; } return o; }
inline str plain_text(const View &x, uint64_t o, bool wide, int group) {
    str s; int w = wide ? 2 : 1;
    while (o + (uint64_t)w <= x.n) {
        uint32_t c = wide ? x.u16(o) : x.u8(o); if (!c) break;
        if (c == 14) { if (o + w + 6 > x.n) break; if (group >= 0 && x.u16(o + w) == (uint32_t)group) s += HOLE; o += w + 6ull + x.u16(o + w + 4); continue; }
        if (c == 15) { o += w + 4ull; continue; }
        o += w;
        if (c == 10 || c == 13) s += ' ';
        else if (!wide) s += (char)c;
        else if (c >= 0xD800 && c < 0xDC00 && o + 2 <= x.n && (x.u16(o) & 0xFC00) == 0xDC00) { utf8(s, 0x10000 + ((c - 0xD800) << 10) + (x.u16(o) - 0xDC00u)); o += 2; }
        else if (c < 0xD800 || c >= 0xE000) utf8(s, c);
    }
    str t; for (size_t i = 0; i < s.size(); i++) {   // "<TAG>"
        if (s[i] == '<') { size_t e = i + 1; while (e < s.size() && s[e] >= 'A' && s[e] <= 'Z') e++; if (e > i + 1 && e < s.size() && s[e] == '>') { i = e; continue; } }
        t += s[i];
    }
    return squeezed(t);
}
// group: the one kind of the game's marks that leaves a HOLE, -1 for none
inline std::map<str, str> texts(const Bytes &b, int group) {
    View x{b.data(), b.size()}; if (b.size() < 32 || memcmp(b.data(), "MsgStdBn", 8)) throw Bad("no file of texts");
    bool wide = b[12] == 1; int n = x.u16(14); uint64_t o = 32, t = 0; uint32_t tn = 0; std::vector<std::pair<str, uint32_t>> label;
    for (int i = 0; i < n && o + 16 <= b.size(); i++) {
        uint32_t z = x.u32(o + 4); uint64_t d = o + 16; x.need(d, z);
        if (!memcmp(b.data() + o, "LBL1", 4)) {
            uint32_t groups = x.u32(d); if (groups > b.size() / 8) throw Bad("a broken file of texts");
            for (uint32_t g = 0; g < groups; g++) { uint32_t k = x.u32(d + 4 + g * 8ull); uint64_t q = d + x.u32(d + 8 + g * 8ull); for (; k; k--) { uint32_t l = x.u8(q); x.need(q + 1, l); label.emplace_back(str((const char *)b.data() + q + 1, l), x.u32(q + 1 + l)); q += l + 5ull; } }
        } else if (!memcmp(b.data() + o, "TXT2", 4)) { t = d; tn = x.u32(d); }
        o = (d + z + 15) & ~15ull;
    }
    if (!t) throw Bad("no texts");
    std::map<str, str> m; for (auto &e : label) if (e.second < tn) m[e.first] = plain_text(x, t + x.u32(t + 4 + 4ull * e.second), wide, group);
    return m;
}

// ---------- a font of the game's: OpenType under a one-word mask, which its known first word gives ----------
inline Bytes font(const Bytes &b) {
    auto be = [&](size_t o) { return o + 4 <= b.size() ? (uint32_t)b[o] << 24 | (uint32_t)b[o + 1] << 16 | (uint32_t)b[o + 2] << 8 | b[o + 3] : 0u; };
    if (b.size() < 16) throw Bad("no font");
    uint32_t mask = be(0) ^ 0x7F9A0218u, n = be(4) ^ mask; if (n < 12 || n > b.size() - 8) throw Bad("a font's size");
    Bytes o((n + 3) & ~3u); for (size_t i = 0; i < o.size(); i += 4) { uint32_t v = be(8 + i) ^ mask; o[i] = (uint8_t)(v >> 24); o[i + 1] = (uint8_t)(v >> 16); o[i + 2] = (uint8_t)(v >> 8); o[i + 3] = (uint8_t)v; }
    if (memcmp(o.data(), "\0\1\0\0", 4) && memcmp(o.data(), "OTTO", 4)) throw Bad("a font's head");
    o.resize(n); return o;
}

// ---------- the game's words ----------
enum { LAST = 4, AFTER = 5 }; enum { RAID, CRYSTAL, RUINS, DEN, BOSS, CHALLENGE }; enum { LESSER, BOSSES, ELITE, MYTHIC }; enum { SHIP, ROOM, GADGET };
static const char *const TANKS[3] = {"Agility", "Strength", "Technique"};
struct Place; struct Foe;
struct Reward { str what, key, name, tank; int many = 1, how = 0; };   // what: relic, weapon, material, part, shards, gadget; key: its picture's name; how: 0 the first clear, 1 and 2 on the harder settings
struct Place { str id, name; int part = 0, kind = 0, level[3] = {0, 0, 0}; std::vector<Foe *> foes; std::vector<str> scrolls; std::vector<Place *> compass; std::vector<Reward> rewards; Place *from = nullptr; };   // from: where a challenge's compass turns up
struct Foe { str id, name, does, beat, notes, drop, drop_name; int rank = 0; std::vector<Place *> at; };
struct Need { str key, name; int many = 0; };
struct Build { str id, name, says, tank; int kind = 0, ship = 1, shards = 0; std::vector<Need> needs; };
struct Relic { str id, name, power, says; std::vector<Place *> at; };

inline str folder(const str &l) {   // of the game's texts, for a console language
    static const std::map<str, str> m = {{"ja", "JPja"}, {"en-GB", "EUen"}, {"fr", "EUfr"}, {"fr-CA", "USfr"}, {"de", "EUde"}, {"it", "EUit"}, {"es", "EUes"}, {"es-419", "USes"}, {"ko", "KRko"}, {"zh-Hans", "CNzh"}, {"zh-CN", "CNzh"}, {"zh-Hant", "TWzh"}, {"zh-TW", "TWzh"}, {"nl", "EUnl"}};
    auto i = m.find(l); return i == m.end() ? "USen" : i->second;
}

class Words {
    std::map<uint32_t, str> name; std::map<str, std::map<str, str>> text; str language;
    static constexpr const char *MSG[] = {"Glossary/DungeonName", "Glossary/General", "Glossary/IslandName", "Glossary/EnemyName", "Glossary/EnemyCategoryName", "Glossary/ItemName_EnemyMaterial", "Glossary/ItemName_General", "Glossary/ItemName_Relic", "Glossary/ItemName_Scrapbook", "Glossary/RelicPower", "Glossary/WeaponName", "Glossary/GadgetName", "Glossary/GadgetPartsType", "Glossary/SystemName", "CommonMsg/Collection/CollectionEnemy", "CommonMsg/Relic/RelicPowerExp", "CommonMsg/Gadget/GadgetExp", "Glossary/CampShipFeatureName", "LayoutMsg/CampShip_UpgradeCampMenu_00", "LayoutMsg/CampShip_CollectionEnemy_00"};
    void hashed(const str &s) { name[hash(s)] = s; }
    str t(const char *file, const str &k) const { auto f = text.find(file); if (f == text.end()) return ""; auto i = f->second.find(k); return i == f->second.end() ? "" : replaced(replaced(i->second, " .", "."), " ,", ","); }
    str key(uint32_t h) const { auto i = name.find(h); return i == name.end() || i->second == "Invalid" ? "" : i->second; }   // the name behind a number of the tables, "" for none
    str key(const Val &v) const { return v.k == Val::NUM ? key((uint32_t)v.num) : ""; }
    static std::vector<Val> list(const Source &from, const char *n) { Val o = Table::of(from(str("RSDB/") + n + ".Product.110.rstbl.byml.zs")); if (o.k != Val::LIST) throw Bad(str("the table ") + n); return std::move(o.list); }
    static str file(const Val &v) { if (v.k != Val::WORD) return ""; str s = v.word.substr(v.word.rfind('/') + 1); return s.substr(0, s.find('.')); }   // "Work/Gyml/X.spl__Y.gyml" is X
    static bool starts(const str &s, const char *p) { return s.rfind(p, 0) == 0; }

    str notes_of(const str &k) const { str s = t("CollectionEnemy", k), o; size_t i = 0; while (i <= s.size()) { size_t e = s.find("\xE3\x83\xBB", i); str p = squeezed(s.substr(i, e == str::npos ? str::npos : e - i)); if (!p.empty()) o += (o.empty() ? "" : "\n") + p; if (e == str::npos) break; i = e + 3; } return o; }   // one a line: the game begins each with a dot of its own
    void read_foes(const std::vector<Val> &l) {
        for (auto &m : l) {
            auto f = std::make_unique<Foe>(); f->id = key(m["Type"]); if (f->id.empty() || foe(f->id)) continue; f->name = t("EnemyName", f->id); if (f->name.empty()) continue;
            str r = key(m["Category"]); f->rank = r == "Boss" ? MYTHIC : r == "Elite" ? ELITE : r == "Rare" ? BOSSES : LESSER;
            f->does = notes_of(f->id + "_Behavior_00"); f->beat = notes_of(f->id + "_Defeat_00"); str a = notes_of(f->id + "_Habitat_01"), b = notes_of(f->id + "_Habitat_02"); f->notes = a + (a.empty() || b.empty() ? "" : "\n") + b;
            str d = key(m["DropMaterial"]); if (!d.empty()) { f->drop = d + "_00"; f->drop_name = t("ItemName_EnemyMaterial", f->drop); if (f->drop_name.empty()) f->drop.clear(); }
            foes.push_back(std::move(f));
        }
    }
    // A relic's text without the numbers the game puts in itself, as they grow with the relic's level
    str plain(str s) const {
        const str h = HOLE; for (const char *a : {"(", "\xEF\xBC\x88"}) for (const char *z : {")", "\xEF\xBC\x89"}) { s = replaced(s, " " + str(a) + h + z, ""); s = replaced(s, str(a) + h + z, ""); }
        if (starts(language, "en")) { s = replaced(s, ", up to a max of " + h, ""); s = replaced(s, " up to a max of " + h, ""); s = replaced(s, "by " + h + " sec", "a little"); }
        s = replaced(s, " " + h, ""); return squeezed(replaced(s, h, ""));
    }
    void read_relics() { for (auto &e : text["RelicPower"]) { auto r = std::make_unique<Relic>(); r->id = e.first; r->power = t("RelicPower", e.first); r->name = t("ItemName_Relic", e.first + "_lv00"); r->says = plain(t("RelicPowerExp", e.first + "_lv1")); if (!r->power.empty() && !r->name.empty()) relics.push_back(std::move(r)); } }
    bool reward(const Val &m, const std::map<str, str> &parts, Reward &w) const {
        w.many = std::max(1, m["Num"].i()); str k;
        if (!(k = key(m["Relic"])).empty() && relic(k)) { w.what = "relic"; w.key = k; w.name = relic(k)->name; w.many = 1; }
        else if (!(k = key(m["WeaponType"])).empty()) { w.what = "weapon"; w.key = k; w.name = t("WeaponName", k); w.many = 1; }
        else if (!(k = key(m["GadgetType"])).empty()) { w.what = "gadget"; w.key = k; w.name = t("GadgetName", k); w.many = 1; }
        else if (!(k = key(m["EnemyMaterial"])).empty()) { w.what = "material"; w.key = k + (k == "Mystic" ? "_01" : "_00"); w.name = t("ItemName_EnemyMaterial", w.key); }
        else if (auto p = parts.find(file(m["GadgetParts"])); p != parts.end() && !p->second.empty()) { w.what = "part"; w.key = p->second; w.name = t("GadgetPartsType", p->second); w.many = 1; }
        else if (key(m["Type"]) == "Coin") { w.what = "shards"; w.key.clear(); w.name = t("ItemName_General", "Coin"); }
        else return false;
        return !w.name.empty();
    }
    // What every tank gets alike is no reward of a tank
    static void same(std::vector<Reward> &l) {
        for (size_t i = 0; i < l.size(); i++) {
            Reward a = l[i]; if (a.tank.empty()) continue; auto like = [&](const Reward &b) { return !b.tank.empty() && b.what == a.what && b.key == a.key && b.many == a.many && b.how == a.how; };
            if (std::count_if(l.begin(), l.end(), like) != 3) continue;
            l[i].tank.clear(); l.erase(std::remove_if(l.begin(), l.end(), like), l.end());
        }
    }
    void read_places(const std::vector<Val> &l, const std::map<str, str> &parts) {
        std::vector<std::pair<str, std::vector<str>>> maps;
        for (auto &m : l) {
            auto o = std::make_unique<Place>(); Place &p = *o; p.id = file(m["__RowId"]); p.name = t("DungeonName", p.id); if (p.name.empty() || place(p.id) || (starts(p.id, "ph5_fort") && p.id != "ph5_fort01") || starts(p.id, "ph6")) continue;
            if (p.id == "ph5_fort01") { str n = t("General", "EndlessDungeon"); if (!n.empty()) p.name = n; }
            const Val &lv = m["Lv"]; for (size_t j = 0; j < lv.by.size(); j++) { str k = key(lv.by[j]); int i = k == "Normal" ? 0 : k == "Hard" ? 1 : k == "VeryHard" ? 2 : -1; if (i >= 0) p.level[i] = lv.list[j].i(); }
            static const char *const SET[3] = {"Normal", "Hard", "VeryHard"}; if (lv.k == Val::MAP) for (int i = 0; i < 3; i++) p.level[i] = lv[SET[i]].i();
            for (int i = 1; i < 3; i++) if (p.level[i] <= p.level[0]) p.level[i] = 0;
            str is = key(m["Island"]); auto digit = [](char c) { return c >= '0' && c <= '9' ? std::min((int)LAST, c - '0') : (int)AFTER; };
            p.kind = starts(p.id, "C_") ? CHALLENGE : starts(p.id, "mini") ? DEN : p.id.find("boss") != str::npos ? BOSS : p.id.find("fort") != str::npos || p.id == "ph0_04" ? RUINS : p.id.find("land") != str::npos ? CRYSTAL : RAID;
            p.part = starts(p.id, "ph5") || p.level[0] > 40 ? (int)AFTER : starts(is, "Ph") && is.size() > 2 ? digit(is[2]) : starts(p.id, "ph") && p.id.size() > 2 ? digit(p.id[2]) : (int)AFTER;
            if (p.kind != CHALLENGE) for (auto &e : m["EnemyIcons"].list) { Foe *f = foe(key(e)); if (f && std::find(p.foes.begin(), p.foes.end(), f) == p.foes.end()) { p.foes.push_back(f); f->at.push_back(&p); } }
            for (auto &s : m["DropScrap"].list) { str k = key(s); if (scrolls.count(k)) p.scrolls.push_back(k); }
            std::vector<str> c; for (auto &s : m["DropChallengeMap"].list) c.push_back(file(s)); maps.emplace_back(p.id, c);
            static const char *const AT[6] = {"ClearReward", "ClearRewardHard", "ClearRewardVeryHard", "ClearRewardAgility", "ClearRewardStrength", "ClearRewardTechnique"};
            for (int i = 0; i < 6; i++) for (auto &q : m[AT[i]].list) { Reward w; if (!q.is_map() || !reward(q, parts, w)) continue; w.how = i < 3 ? i : 0; if (i >= 3) w.tank = t("SystemName", str("PlayerStyle_") + TANKS[i - 3] + "_00"); if (w.what == "relic") { Relic *r = relic(w.key); if (std::find(r->at.begin(), r->at.end(), &p) == r->at.end()) r->at.push_back(&p); } p.rewards.push_back(w); }
            same(p.rewards); places.push_back(std::move(o));
        }
        std::stable_sort(places.begin(), places.end(), [](auto &a, auto &b) { return a->part != b->part ? a->part < b->part : a->level[0] != b->level[0] ? a->level[0] < b->level[0] : a->id < b->id; });
        for (auto &e : maps) for (auto &c : e.second) { Place *p = place(e.first), *q = place(c); if (!p || !q || p == q) continue; p->compass.push_back(q); q->from = p; q->part = p->part; }
        auto low = [](Place *a, Place *b) { return a->level[0] < b->level[0]; };
        for (auto &f : foes) std::stable_sort(f->at.begin(), f->at.end(), low);
        for (auto &r : relics) std::stable_sort(r->at.begin(), r->at.end(), low);
    }
    void need(Build &b, const Val &o) const {
        if (!o.is_map()) return;
        b.shards = std::max(0, o["CoinNum"].i());
        for (auto &k : o["EnemyMaterial"].list) { str ty = key(k["Type"]); if (ty.empty()) continue; Need n; n.key = ty + (key(k["Rarity"]) == "Rare" ? "_01" : "_00"); n.name = t("ItemName_EnemyMaterial", n.key); n.many = k["Num"].i(); if (!n.name.empty()) b.needs.push_back(n); }
    }
    void read_builds(const Source &from) {
        const str cs = "Gyml/Singleton/spl__CampSeqParam.spl__CampSeqParam.bgyml", gc = "Gyml/Singleton/spl__GadgetCreateParam.spl__GadgetCreateParam.bgyml"; auto f = files(from("Pack/SingletonParam.pack.zs"), {cs, gc}); if (f.size() != 2) throw Bad("the ship's tables");
        Val seq = Table::of(f[cs]), gad = Table::of(f[gc]); const Val &cost = seq["FeatureReleaseNeedResource"]; const auto &levels = seq["ShipLvData"].list;
        for (size_t i = 1; i < levels.size(); i++) {
            const Val &m = levels[i];
            if (i > 1) { Build b; need(b, m["NeedResource"]); b.id = "ship_" + std::to_string(i); b.kind = SHIP; b.ship = (int)i - 1; b.name = t("CampShip_UpgradeCampMenu_00", "Feature-Ship_000") + " " + std::to_string(i); b.says = t("CampShip_UpgradeCampMenu_00", "T_Explain_00-Feature-Ship_00" + std::to_string(i - 2)); if (b.shards > 0 || !b.needs.empty()) builds.push_back(b); }
            for (auto &o : m["AvailableFeature"].list) { str k = key(o); if (k.empty()) continue; Build b; need(b, cost[k.c_str()]); b.id = "room_" + k; b.kind = ROOM; b.ship = (int)i; b.name = t("CampShipFeatureName", k); b.says = t("CampShip_UpgradeCampMenu_00", "T_Explain_00-Feature-" + k + "_000"); if (!b.name.empty() && !build(b.id)) builds.push_back(b); }
        }
        std::map<int, str> tank; for (auto &m : list(from, "CoopGadgetInfo")) tank[m["Type"].i()] = key(m["Style"]);
        std::vector<Build> g; const Val &el = gad["Elem"];
        auto add = [&](uint32_t h, const Val &m) { str k = key(h); if (k.empty()) return; Build b; need(b, m["NeedResource"]); b.id = k; b.kind = GADGET; b.ship = std::max(1, m["CampShipLv"].i()); b.name = t("GadgetName", k); b.says = replaced(replaced(t("GadgetExp", k), HOLE, starts(language, "en") ? "the stick" : ""), "  ", " "); str s = tank[(int)h]; if (b.name.empty() || (s != TANKS[0] && s != TANKS[1] && s != TANKS[2])) return; b.tank = s; g.push_back(b); };
        for (size_t j = 0; j < el.by.size(); j++) add(el.by[j], el.list[j]);
        for (auto &e : el.map) add(hash(e.first), e.second);
        std::stable_sort(g.begin(), g.end(), [](const Build &a, const Build &b) { return a.ship != b.ship ? a.ship < b.ship : a.shards != b.shards ? a.shards < b.shards : a.name < b.name; }); for (auto &b : g) if (!build(b.id)) builds.push_back(b);
    }
public:
    std::vector<std::unique_ptr<Place>> places; std::vector<std::unique_ptr<Foe>> foes; std::vector<std::unique_ptr<Relic>> relics; std::map<str, str> scrolls, materials, tanks; std::map<uint32_t, str> challenges; std::vector<Build> builds;
    str harder[3], ranks[4], notes[3], lacks;   // the game's own words for the harder settings, the kinds of Salmonids and its titles for their notes
    Place *place(const str &id) const { for (auto &p : places) if (p->id == id) return p.get(); return nullptr; }
    Foe *foe(const str &id) const { for (auto &f : foes) if (f->id == id) return f.get(); return nullptr; }
    Relic *relic(const str &id) const { for (auto &r : relics) if (r->id == id) return r.get(); return nullptr; }
    const Build *build(const str &id) const { for (auto &b : builds) if (b.id == id) return &b; return nullptr; }

    Words(const Source &from, const str &lang) : language(lang) {
        std::vector<str> want; for (auto m : MSG) want.push_back(str(m) + ".msbt");
        auto f = files(from("Mals/" + folder(lang) + ".Product.110.sarc.zs"), want);
        for (auto m : MSG) {
            str s = m; auto i = f.find(s + ".msbt"); if (i == f.end()) throw Bad("no " + s); str last = s.substr(s.rfind('/') + 1);
            auto &x = text[last] = texts(i->second, last == "RelicPowerExp" ? 2 : last == "GadgetExp" ? 3 : -1); for (auto &e : x) { hashed(e.first); size_t c = e.first.rfind('_'); if (c != str::npos && c > 0) hashed(e.first.substr(0, c)); }
        }
        for (auto s : {"Invalid", "Normal", "Hard", "VeryHard", "Common", "Rare", "Agility", "Strength", "Technique", "Relic", "Weapon", "EnemyMaterial", "Scrap", "Coin", "GadgetParts", "Gadget", "Default", "Zako", "Elite", "Boss"}) hashed(s);
        harder[1] = t("SystemName", "Danger_Dry"); harder[2] = t("SystemName", "Danger_Hot"); const char *r[4] = {"Zako", "Rare", "Elite", "Boss"}; for (int i = 0; i < 4; i++) ranks[i] = t("EnemyCategoryName", r[i]);
        for (int i = 0; i < 3; i++) notes[i] = t("CampShip_CollectionEnemy_00", "T_Title_0" + std::to_string(i));
        for (auto k : TANKS) tanks[k] = t("SystemName", str("PlayerStyle_") + k + "_00");
        for (auto &e : text["ItemName_EnemyMaterial"]) if (!e.second.empty()) materials[e.first] = t("ItemName_EnemyMaterial", e.first);
        for (auto &e : text["ItemName_Scrapbook"]) if (!e.second.empty() && !(e.first.size() > 8 && e.first.compare(e.first.size() - 8, 8, "_TwoLine") == 0)) scrolls[e.first] = e.second;
        read_foes(list(from, "CoopEnemyInfo")); read_relics();
        std::map<str, str> parts; for (auto &p : list(from, "GadgetPartsInfo")) parts[file(p["__RowId"])] = key(p["PartsType"]);
        read_places(list(from, "HuntDungeonInfo"), parts); if (places.empty()) throw Bad("no places");
        try { read_builds(from); } catch (const std::exception &e) { lacks = str("builds: ") + e.what(); builds.clear(); }   // the companion does without
        try { for (auto &m : list(from, "HuntChallengeDungeonInfo")) challenges[(uint32_t)m["ChallengeDungeonId"].i()] = file(m["Dungeon"]); } catch (const std::exception &e) { lacks += (lacks.empty() ? "" : "; ") + str("challenges: ") + e.what(); }
        text.clear(); name.clear();
    }
    // Who drops a material
    std::vector<Foe *> drops(const str &m) const { std::vector<Foe *> l; for (auto &f : foes) if (f->drop == m) l.push_back(f.get()); std::stable_sort(l.begin(), l.end(), [](Foe *a, Foe *b) { return a->rank < b->rank; }); return l; }
    // Where a material comes from, the best first: a den full of the one who drops it, then the places where the most of its kind wait, the easier first (not the first islands: a cleared one
    // closes); for one no Salmonid drops, the first clears that give it
    std::vector<Place *> sources(const str &m) const {
        auto from = drops(m); std::vector<std::pair<Place *, int>> n;
        for (auto &p : places) { int k = 0; if (p->part == 0) continue; if (from.empty()) { for (auto &r : p->rewards) if (r.how == 0 && r.key == m) k = 1; } else { for (Foe *f : p->foes) if (std::find(from.begin(), from.end(), f) != from.end()) k++; if (k && p->kind == DEN) k += 10; } if (k) n.emplace_back(p.get(), k); }
        std::stable_sort(n.begin(), n.end(), [](auto &a, auto &b) { return a.second != b.second ? a.second > b.second : a.first->level[0] < b.first->level[0]; }); std::vector<Place *> l; for (auto &e : n) l.push_back(e.first); return l;
    }
};

// ---------- the player's progress, as spl_companion.c writes it ----------
struct State {
    int level = 0, shards = 0, points = 0, ship = 0, reach = 0, unknown = 0; str last;   // last: the place gone to last; reach: the furthest part that was reached
    std::set<str> done, ready, harder;   // done: a place's id, a scroll's, "map_" and a challenge, "relic_", "build_"; ready: places the game has opened; harder: "1/<id>", "2/<id>"
    std::map<str, int> has;
    static State of(const uint8_t *b, size_t n, const Words &w) {
        View x{b, n}; if (n < 32 || memcmp(b, "SPL1", 4)) throw Bad("the progress's head");
        size_t at = 4; auto get = [&] { uint32_t v = x.u32(at); at += 4; return v; }; State s; std::map<uint32_t, str> name; auto find = [&](uint32_t h) { auto i = name.find(h); return i == name.end() ? str() : i->second; };
        for (auto &p : w.places) name[hash(p->id)] = p->id;
        s.level = (int)get(); s.shards = std::max(0, (int)get()); s.points = (int)get(); s.ship = (int)get(); s.last = find(get()); get();
        for (uint32_t i = get(); i; i--) {
            str k = find(get()); uint32_t v = get(); if (k.empty()) continue; uint8_t f[4]; memcpy(f, &v, 4); const Place *p = w.place(k); int any = f[0] | f[1] | f[2]; bool clear = any & 2;
            if (clear) s.done.insert(k);
            if (f[3]) s.ready.insert(k);
            for (int h = 1; h < 3; h++) if (f[h] & 2) s.harder.insert(std::to_string(h) + "/" + k); if ((any & 3) && p->kind != CHALLENGE) s.reach = std::max(s.reach, p->part);
            if (clear && (p->kind == BOSS || k == "ph0_04")) s.reach = std::max(s.reach, std::min((int)AFTER, p->part + 1));   // the way on opens
        }
        name.clear(); for (auto &r : w.relics) name[hash(r->id)] = r->id;
        for (uint32_t i = get(); i; i--) { str k = find(get()); get(); if (!k.empty()) s.done.insert("relic_" + k); else s.unknown++; }
        name.clear(); for (auto &e : w.scrolls) name[hash(e.first)] = e.first;
        for (uint32_t i = get(); i; i--) { str k = find(get()); if (!get()) continue; if (!k.empty()) s.done.insert(k); else s.unknown++; }
        for (uint32_t i = get(); i; i--) { auto c = w.challenges.find(get()); if (!get()) continue; if (c != w.challenges.end()) s.done.insert("map_" + c->second); else s.unknown++; }
        name.clear(); for (auto &e : w.materials) if (e.first.size() > 3) { str k = e.first.substr(0, e.first.size() - 3); name[hash(k)] = k; }
        for (uint32_t i = get(); i; i--) { str k = find(get()); uint32_t rare = get(); int many = (int)get(); if (!k.empty()) s.has[k + (rare == 1 ? "_01" : "_00")] = std::max(0, many); else s.unknown++; }
        name.clear(); for (auto &b : w.builds) name[hash(b.id.rfind("room_", 0) == 0 ? b.id.substr(5) : b.id)] = b.id;
        for (int turn = 0; turn < 2; turn++) for (uint32_t i = get(); i; i--) { str k = find(get()); if (!k.empty()) s.done.insert("build_" + k); }
        for (auto &b : w.builds) if (b.kind == SHIP && b.ship < s.ship) s.done.insert("build_" + b.id);
        return s;
    }
    int many(const str &m) const { auto i = has.find(m); return i == has.end() ? 0 : i->second; }
    bool enough(const Build &b) const { if (shards < b.shards) return false; for (auto &n : b.needs) if (many(n.key) < n.many) return false; return true; }
    bool same(const State &o) const { return level == o.level && shards == o.shards && ship == o.ship && reach == o.reach && last == o.last && done == o.done && has == o.has && ready == o.ready && harder == o.harder; }
};

// ---------- pictures (BNTX) ----------
struct Pic { int w = 0, h = 0; std::vector<uint32_t> px; size_t bytes() const { return px.size() * 4; } };   // 0xAARRGGBB, its colour not multiplied by the alpha
using PicP = std::shared_ptr<const Pic>;
void astc(const uint8_t *in, size_t n, uint32_t w, uint32_t h, uint32_t bw, uint32_t bh, uint8_t *rgba);   // pnl_raiders.cpp

// Rows out of the Switch 2's block-linear order; th: log2 of a block's height in GOBs
inline Bytes rows(const uint8_t *src, size_t avail, uint32_t row, uint32_t high, uint32_t th, bool linear) {
    Bytes lin((size_t)row * high); if (linear) { memcpy(lin.data(), src, std::min(avail, lin.size())); return lin; }
    static const uint16_t X2[4] = {0, 64, 256, 320}, Y2[8] = {0, 16, 32, 48, 128, 144, 160, 176}; uint32_t gobs = 1u << th; uint64_t block = 512ull * gobs, wide = (row + 63ull) >> 6;
    for (uint32_t y = 0; y < high; y++) {
        uint32_t g8 = y & ~7u; uint64_t base = (uint64_t)(g8 >> (3 + th)) * wide * block + (uint64_t)((g8 & (8 * gobs - 1)) >> 3) * 512; uint8_t *d = lin.data() + (size_t)y * row;
        for (uint32_t x = 0; x < row; x += 16) { uint64_t o = base + (uint64_t)(x >> 6) * block + Y2[y & 7] + X2[x >> 4 & 3]; uint32_t k = std::min(16u, row - x); if (o + k <= avail) memcpy(d + x, src + o, k); }
    }
    return lin;
}
inline Pic shrunk(const Pic &p, int w, int h) {   // the average of what each pixel covers, by alpha; also makes larger ones (nearest places blended)
    Pic o; o.w = std::max(1, w); o.h = std::max(1, h); o.px.resize((size_t)o.w * o.h); if (p.w < 1 || p.h < 1) return o;
    struct Span { int a, n; }; std::vector<float> wt; std::vector<Span> sx, sy; std::vector<float> wx, wy;
    auto plan = [](int from, int to, std::vector<Span> &s, std::vector<float> &v, int &most) {
        double k = (double)from / to; most = (int)std::max(2.0, k + 3); s.resize((size_t)to); v.assign((size_t)to * most, 0);
        for (int i = 0; i < to; i++) {
            float *q = &v[(size_t)i * most];
            if (k >= 1) { double a = i * k, z = a + k; int f = (int)a, l = std::min(from - 1, (int)(z - 1e-9)); s[(size_t)i] = {f, std::min(l - f + 1, most)}; for (int j = 0; j < s[(size_t)i].n; j++) q[j] = (float)((std::min(z, (double)f + j + 1) - std::max(a, (double)f + j)) / k); }
            else { double c = std::max(0.0, std::min(from - 1.0, (i + .5) * k - .5)); int f = std::min((int)c, std::max(0, from - 2)); s[(size_t)i] = {f, std::min(2, from)}; q[0] = from > 1 ? (float)(1 - (c - f)) : 1; q[1] = (float)(c - f); }
        }
    };
    int mx, my; plan(p.w, o.w, sx, wx, mx); plan(p.h, o.h, sy, wy, my);
    std::vector<float> t((size_t)o.w * 4 * p.h);   // across first
    for (int y = 0; y < p.h; y++) for (int x = 0; x < o.w; x++) { float *d = &t[((size_t)y * o.w + x) * 4]; const uint32_t *s = &p.px[(size_t)y * p.w + sx[(size_t)x].a]; const float *q = &wx[(size_t)x * mx]; float a = 0, r = 0, g = 0, b = 0; for (int j = 0; j < sx[(size_t)x].n; j++) { float v = q[j] * (float)(s[j] >> 24); a += v; r += v * (float)(s[j] >> 16 & 255); g += v * (float)(s[j] >> 8 & 255); b += v * (float)(s[j] & 255); } d[0] = a; d[1] = r; d[2] = g; d[3] = b; }
    for (int y = 0; y < o.h; y++) for (int x = 0; x < o.w; x++) { const float *q = &wy[(size_t)y * my]; float v[4] = {0, 0, 0, 0}; for (int j = 0; j < sy[(size_t)y].n; j++) { const float *s = &t[((size_t)(sy[(size_t)y].a + j) * o.w + x) * 4]; for (int c = 0; c < 4; c++) v[c] += q[j] * s[c]; }
        uint32_t a = (uint32_t)std::min(255.f, v[0] + .5f), c = 0; if (v[0] > 0) for (int i = 1; i < 4; i++) c = c << 8 | (uint32_t)std::min(255.f, v[i] / v[0] + .5f); o.px[(size_t)y * o.w + x] = a << 24 | c; }
    return o;
}
// Pictures of a file by name, each no wider than asked; with no names, the first one under ""
struct Want { str name; int wide; };
inline std::map<str, PicP> pictures(const Bytes &whole, const std::vector<Want> &want) {
    std::map<str, PicP> out; Bytes in; const Bytes *f = &whole;
    if (whole.size() > 4 && !memcmp(whole.data(), "SARC", 4)) { auto m = files(whole, {"timg/__Combined.bntx"}); if (m.empty()) throw Bad("no pictures in an archive"); in = std::move(m.begin()->second); f = &in; }
    View x{f->data(), f->size()}; if (f->size() < 0x38 || memcmp(f->data(), "BNTX", 4)) throw Bad("no pictures");
    uint32_t n = x.u32(0x24); uint64_t arr = x.u64(0x28); if (n > f->size() / 8) throw Bad("broken pictures");
    for (uint32_t i = 0; i < n; i++) {
        uint64_t o = x.u64(arr + 8ull * i); x.need(o, 0x78); if (memcmp(f->data() + o, "BRTI", 4)) continue;
        uint64_t nm = x.u64(o + 0x60); str s((const char *)f->data() + nm + 2, (x.need(nm, 2), x.need(nm + 2, x.u16(nm)), x.u16(nm))); s = s.substr(0, s.find('^')); int most = 0;
        if (want.empty() || want[0].name.empty()) { if (i) break; most = want.empty() ? 4096 : want[0].wide; s.clear(); } else for (auto &q : want) if (q.name == s) most = q.wide;
        if (!most || out.count(s)) continue;
        bool linear = x.u16(o + 0x12) == 1; uint32_t code = x.u32(o + 0x1c) >> 8, w = x.u32(o + 0x24), h = x.u32(o + 0x28), th = std::min(5u, x.u32(o + 0x34)), bw, bh, bpb;
        static const uint8_t DIM[14][2] = {{4, 4}, {5, 4}, {5, 5}, {6, 5}, {6, 6}, {8, 5}, {8, 6}, {8, 8}, {10, 5}, {10, 6}, {10, 8}, {10, 10}, {12, 10}, {12, 12}};
        if (code == 0x0b) { bw = bh = 1; bpb = 4; } else if (code == 0x1d) { bw = bh = 4; bpb = 8; } else if (code >= 0x2d && code <= 0x3a) { bw = DIM[code - 0x2d][0]; bh = DIM[code - 0x2d][1]; bpb = 16; } else continue;
        if (!w || !h || w > 8192 || h > 8192) continue;
        uint64_t at = x.u64(x.u64(o + 0x70)); if (at >= f->size()) continue;
        uint32_t row = (w + bw - 1) / bw * bpb, high = (h + bh - 1) / bh; Bytes lin = rows(f->data() + at, f->size() - at, row, high, th, linear);
        auto p = std::make_shared<Pic>(); p->w = (int)w; p->h = (int)h; p->px.resize((size_t)w * h); auto swap = [](const uint8_t *c) { return (uint32_t)c[3] << 24 | (uint32_t)c[0] << 16 | (uint32_t)c[1] << 8 | c[2]; };
        if (code == 0x0b) for (size_t k = 0; k < p->px.size(); k++) p->px[k] = swap(&lin[k * 4]);
        else if (code == 0x1d) {   // BC4: one channel, white with its value as the alpha
            for (uint32_t y = 0; y < h; y += 4) for (uint32_t q = 0; q < w; q += 4) {
                const uint8_t *b = &lin[(size_t)(y / 4) * row + q / 4 * 8]; int a = b[0], z = b[1]; uint8_t v[8] = {b[0], b[1]}; if (a > z) for (int j = 1; j < 7; j++) v[j + 1] = (uint8_t)(((7 - j) * a + j * z + 3) / 7); else { for (int j = 1; j < 5; j++) v[j + 1] = (uint8_t)(((5 - j) * a + j * z + 2) / 5); v[6] = 0; v[7] = 255; }
                uint64_t k = 0; for (int j = 0; j < 6; j++) k |= (uint64_t)b[2 + j] << (8 * j);
                for (uint32_t j = 0; j < 4 && y + j < h; j++) for (uint32_t c = 0; c < 4 && q + c < w; c++) p->px[(size_t)(y + j) * w + q + c] = (uint32_t)v[k >> (3 * (4 * j + c)) & 7] << 24 | 0xFFFFFF;
            }
        } else { Bytes rgba((size_t)w * h * 4); astc(lin.data(), lin.size(), w, h, bw, bh, rgba.data()); for (size_t k = 0; k < p->px.size(); k++) p->px[k] = swap(&rgba[k * 4]); }
        if ((int)w > most) p = std::make_shared<Pic>(shrunk(*p, most, (int)((double)h * most / w + .5)));
        out[s] = p;
    }
    return out;
}
}
