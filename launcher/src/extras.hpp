// Peanuts Native for Linux — the player's Miis and amiibo (extras.cpp)
#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace pn {

struct MiiField { const char *key; int offset; const char *label; int min, max; const char *section; };
struct Mii {
    std::string name; uint8_t id[16] = {}; std::map<std::string, int> v;
    int get(const std::string &k) const;
    void set(const std::string &k, int x);   // clamped to the console's range
};
const std::vector<MiiField> &mii_fields();
std::vector<Mii> mii_load();
bool mii_save(const std::vector<Mii> &miis);   // miis.tsv and database.bin (the host's DM_MII_DB)
Mii mii_default(int idx, const std::string &name);   // the console's default Miis 0 to 5
Mii mii_random(const std::string &name);
std::string mii_clean_name(const std::string &s);
std::string mii_hex(const uint8_t id[16]);
std::string mii_charinfo(const Mii &m);
std::string mii_database_path();
uint32_t mii_color_rgb(const std::string &key, int v);   // 0xRRGGBB of a colour field's value

struct AmiiboInfo { std::string id, name; };
struct AmiiboDb {
    std::vector<AmiiboInfo> all; std::map<std::string, std::string> names, series; std::vector<std::string> words;
    std::map<std::string, std::map<std::string, std::vector<int>>> uses;   // title ID -> amiibo ID -> uses
};
struct OwnAmiibo { std::string key, id, uid, from, dir, name; int areas = 0; };
const AmiiboDb &amiibo_db();
std::string amiibo_title(const std::string &name);   // "Link - Archer" -> "Link (Archer)"
std::string amiibo_name_of(const std::string &id);
std::string amiibo_series_of(const std::string &id);   // "Kirby", "Super Smash Bros." (the figure's amiibo series)
std::vector<AmiiboInfo> amiibo_fitting(const std::string &tid);
std::string amiibo_uses(const std::string &tid, const std::string &id);
std::vector<OwnAmiibo> amiibo_own();
std::string amiibo_add_listed(const std::string &id);   // the key of the player's copy, "" on an error
int amiibo_import(const std::string &path, std::string &why);   // .bin files (a file or a folder): how many were added
bool amiibo_remove(const std::string &key);
std::string amiibo_dir();

}  // namespace pn
