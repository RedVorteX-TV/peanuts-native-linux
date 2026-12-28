// Peanuts Native for Linux: Splatoon Raiders' companion on the bottom screen (Switch 2, 0400380020056000): where to go next and what for, how to beat who waits there, what the ship and
// the gadgets cost, where each material comes from, and where relics, scrolls and compasses turn up. Names, pictures and letters are read from the player's own copy while it runs
// (pnl_raiders_data.hpp, pnl_raiders_rom.c), and where the player is, what they have done and what they carry comes from the running game, read and never written (spl_companion.c). What
// lies further on stays hidden until then. Only a version of the game it cannot read asks the player instead.
//
// Its pages, rules, texts and look follow Alpine's RaidersCompanionView and RaidersArt (github.com/AlpineBuilds/alpine-releases 2.0.875, GPL-3.0-or-later); the drawing is this port's.
// ci/aw/patch_raiders.py builds it into that game's program; ci/aw/pnl_aw_stats.c shows it. Its test: ci/aw/test_raiders.sh.
//   PNL_RAIDERS_SAVE=<file>   what the player chose, and the progress seen last
// SPDX-License-Identifier: GPL-3.0-or-later
#include "pnl_raiders_draw.hpp"
#include <condition_variable>
#include <deque>
#include <mutex>
#include <span>
#include <thread>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

extern "C" {
int pn_ft_read(float *out_ms, int n);                        // ci/aw/pnl_aw_stats.c: the newest frame times
uint8_t *pnl_raiders_read(const char *path, size_t *n);      // pnl_raiders_rom.c
int nxhost_spl_live(uint8_t *buf, size_t cap);               // spl_companion.c
}
namespace Tegra::Texture::ASTC {   // dm/third_party/astc, in the companion library
void Decompress(std::span<const uint8_t> data, uint32_t width, uint32_t height, uint32_t depth, uint32_t block_width, uint32_t block_height, std::span<uint8_t> output);
}

namespace raiders {
void astc(const uint8_t *in, size_t n, uint32_t w, uint32_t h, uint32_t bw, uint32_t bh, uint8_t *rgba) { Tegra::Texture::ASTC::Decompress({in, n}, w, h, 1, bw, bh, {rgba, (size_t)w * h * 4}); }
static double now_s() { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (double)t.tv_sec + (double)t.tv_nsec / 1e9; }
static void say(const str &s) { static str &last = *new str; if (s != last) fprintf(stderr, "[companion] Splatoon Raiders: %s\n", (last = s).c_str()); }

// ================================================== the reader's thread: files, pictures, the progress ==================================================
// (what the threads share is never taken down: they still run while the program ends)
static std::mutex &MU = *new std::mutex; static std::condition_variable &CV = *new std::condition_variable; static std::deque<std::function<void()>> &WORK = *new std::deque<std::function<void()>>, &INBOX = *new std::deque<std::function<void()>>;   // INBOX: what it hands to the page's thread
static void work(std::function<void()> f) { { std::lock_guard<std::mutex> l(MU); WORK.push_back(std::move(f)); } CV.notify_one(); }
static void post(std::function<void()> f) { std::lock_guard<std::mutex> l(MU); INBOX.push_back(std::move(f)); }
static void reader() {
    pthread_setname_np(pthread_self(), "pnl-raiders-rd"); setpriority(PRIO_PROCESS, (id_t)syscall(SYS_gettid), 15);   // behind the game's threads
    for (;;) { std::function<void()> f; { std::unique_lock<std::mutex> l(MU); CV.wait(l, [] { return !WORK.empty(); }); f = std::move(WORK.front()); WORK.pop_front(); } try { f(); } catch (const std::exception &e) { say(e.what()); } }
}
static Bytes game_file(const str &path) { size_t n = 0; uint8_t *b = pnl_raiders_read(path.c_str(), &n); if (!b) throw Bad("no " + path); Bytes o(b, b + n); free(b); return o; }

// ================================================== the look: pieces of the game's menus, its pictures ==================================================
// the colours of the game's menus, as they show on screen (its layouts keep them linear)
enum : uint32_t { CREAM = 0xFFE4E4D7, SOFT = 0xFFB9C2B4, TEAL = 0xFF007360, DEEP = 0xF2063022, ROW_ = 0xEB0F1210, LIME = 0xFFA9BB00, SLATE = 0xFF56685F, PAPER = 0xFFD5D5BF, SHEET = 0xFFEAE8D7, ORANGE = 0xFFCB781D, RUST = 0xFF7A2E0C, CORAL = 0xFFE36841, BRIGHT = 0xFF2BD9AE, NIGHT = 0xFF0C2424, WHITE = 0xFFFFFFFF };
struct Pieces { const char *of; std::vector<Want> want; };   // the file, then each piece and how wide at most. The plain ones are white, to be coloured
static const std::vector<Pieces> &wanted() {
    static const std::vector<Pieces> &v = *new std::vector<Pieces>{
        {"TabDungeonList_00", {{"TabCmn_00", 420}, {"WorldMapIcon_00", 160}, {"ExplorationBot_10", 160}}}, {"CmnHeader_00", {{"CmnHeaderTab_00", 900}}}, {"BtnCampShipMenuCollection_00", {{"CampBtn_18", 160}}}, {"WdmIconReward_00", {{"Coin_00", 160}, {"WorldMapIcon_17", 160}}},
        {"WdmIconCompass_00", {{"Compass_00", 160}, {"Compass_01", 160}}}, {"WdmMapPointStage_00", {{"MenuBase_00", 1000}, {"PicBase_01", 1000}, {"Screw_00", 80}, {"NetTape_01", 362}, {"PatternCollage_01", 400}}}, {"BtnWdmDungeonList_00", {{"WdmListBase_00", 1100}, {"WdmListBase_01", 408}, {"WdmListBase_02", 204}, {"Check_00", 128}}},
        {"WdmDungeonList_00", {{"WindowCorner_00", 150}, {"WindowCorner_01", 150}, {"WindowCorner_02", 150}, {"WindowCorner_03", 150}}}, {"CollectionEnemyIcon_00", {{"CmnBtnBase_00", 300}}}, {"CampShip_CollectionEnemyMenu_00", {{"CampShipBG_02", 1240}}},
        {"CampShip_CollectionEnemy_00", {{"EnemyWindow_00", 200}, {"EnemyWindow_01", 200}, {"EnemyWindow_02", 200}, {"EnemyWindow_03", 200}}}, {"WdmIconScrap_00", {{"Scrap_00", 160}}}, {"CollectionGaugeList_00", {{"IconComplete_00", 160}}},
        {"IconRelicPower_00", {{"AffixRelicBase_CommonRelic_00", 160}, {"AffixRelicBase_AgilityRelic_00", 160}, {"AffixRelicBase_StrengthRelic_00", 160}, {"AffixRelicBase_TechniqueRelic_00", 160}, {"AffixRelicBase_LastRelic_00", 160}}}};
    return v;
}
static std::map<str, PicP> &PIECE = *new std::map<str, PicP>; struct Shown { PicP p; bool asked = false, none = false; unsigned used = 0; }; static std::map<str, Shown> &NEAR = *new std::map<str, Shown>; static size_t NEAR_B; static bool DIRTY = true, NEW_BG = true;   // the page's thread's
static PicP part(const str &n) { auto i = PIECE.find(n); return i == PIECE.end() ? nullptr : i->second; }
static str art_place(const str &id) { return "UI/Tex/Dungeon/" + id + "_crop.bntx.zs"; }
static str art_foe(const str &id) { return "UI/Tex/Enemy/" + id + ".bntx.zs"; }
static str foe_page(const str &id) { return id == "SakeLast1" ? "SakeLast" : id == "SakeBossSecret" ? "SakeSecret" : id; }
static str art_sheet(const str &id) { return "UI/Tex/EnemyCollectionL/" + foe_page(id) + "_Collection.bntx.zs"; }
static str art_tile(const str &id) { return "UI/Tex/EnemyCollectionS/" + foe_page(id) + "_Collection.bntx.zs"; }
static str art_drop(const str &id) { return "UI/Tex/EnemyMaterial/" + id + ".bntx.zs"; }
static str art_relic(const str &id) { return "UI/Tex/Relic/" + id + ".bntx.zs"; }
static str art_gadget(const str &id) { return "UI/Tex/Gadget/" + id + ".bntx.zs"; }
static str art_reward(const Reward &r) { return r.what == "relic" ? art_relic(r.key) : r.what == "gadget" ? art_gadget(r.key) : r.what == "weapon" ? "UI/Tex/Weapon/" + r.key + ".bntx.zs" : r.what == "material" ? art_drop(r.key) : ""; }
// The picture when it is there; null otherwise, and it is on its way unless the game has none
static PicP art(const str &path, int wide) {
    if (path.empty()) return nullptr;
    Shown &s = NEAR[path]; s.used = TURN; if (s.p || s.none || s.asked) return s.p;
    s.asked = true; work([path, wide] {
        PicP p; try { auto m = pictures(game_file(path), {{"", wide}}); if (!m.empty()) p = m.begin()->second; } catch (const std::exception &e) { static int n; if (n++ < 12) say(path + ": " + e.what()); }
        post([path, p] {
            if (p && NEAR_B > (48u << 20)) for (auto i = NEAR.begin(); i != NEAR.end();) { if (i->second.p && i->second.used + 2 < TURN) { NEAR_B -= i->second.p->bytes(); i = NEAR.erase(i); } else ++i; }
            Shown &s = NEAR[path]; s.asked = false; s.p = p; s.none = !p; if (p) NEAR_B += p->bytes(); DIRTY = true;
        });
    });
    return nullptr;
}

static void draw_piece(Rc r, const str &of, uint32_t color, bool shade) {   // over all of r; shade: with its edge below, as the game's strips have
    PicP b = part(of); if (!b) { round_rect(r, 4, color); return; }
    if (shade) pic(b, {r.x + 1, r.y + 1.5f, r.w, r.h}, TINTED, 120u << 24);
    pic(b, r, TINTED, color);
}
static Paint piece_bg(const str &of, uint32_t color, bool shade) { return [=](Rc r) { draw_piece(r, of, color, shade); }; }
// A sheet with torn corners from four pieces, for any size
static Paint sheet_bg(const str &of, uint32_t color, float corner) {
    return [=](Rc r) {
        PicP p[4]; for (int i = 0; i < 4; i++) p[i] = part(of + std::to_string(i)); if (!p[0] || !p[1] || !p[2] || !p[3]) { round_rect(r, 5, color); return; }
        int x0 = sx_(r.x), y0 = sx_(r.y), x1 = sx_(r.x + r.w), y1 = sx_(r.y + r.h), c = std::min(sx_(corner), std::min(x1 - x0, y1 - y0) / 2), e = (int)std::lround((float)c * .06f); if (c < 1) return;
        for (int i = 0; i < 4; i++) blit(*sized(p[i], c, c), i & 1 ? x1 - c : x0, i < 2 ? y0 : y1 - c, TINTED, color);
        box(x0 + c, y0 + e, x1 - c, y1 - e, color); box(x0 + e, y0 + c, x0 + c, y1 - c, color); box(x1 - c, y0 + c, x1 - e, y1 - c, color);
    };
}
static void photo(Rc r, const str &id, const str &shape) { PicP m = part(shape); if (m) pic(m, r, TINTED, SLATE); else round_rect(r, 4, SLATE); cover(art(art_place(id), 640), r, m); }
// The card the game's map shows a place on: orange, with its collage of the sea, a tape and the picture
static void map_card(Rc r, const str &id) {
    PicP b = part("MenuBase_00"), c = part("PatternCollage_01"), t = part("NetTape_01");
    if (!b) round_rect(r, 6, ORANGE); else { pic(b, {r.x, r.y + 2, r.w, r.h - 2}, TINTED, RUST); Rc q = {r.x, r.y, r.w, r.h - 2}; pic(b, q, TINTED, ORANGE); tiled(c, q, b, (RUST & 0xFFFFFF) | 70u << 24); }
    photo({r.x + 9, r.y + 9, r.w - 18, r.h - 19}, id, "PicBase_01"); askew(t, r.x + r.w - 45, r.y + r.h - 65, 94, 34, -14, (LIME & 0xFFFFFF) | 230u << 24);
}

// ================================================== the pages ==================================================
enum { NEXT, RAIDS, FOES, BUILDS, FIND, OPTIONS, TABS }; enum { NONE, LIGHT, FULL };
static const char *const TAB[TABS] = {"Next", "Raids", "Salmonids", "Build", "Find", ""}, *const SIGN[TABS] = {"ExplorationBot_10", "WorldMapIcon_00", "CampBtn_18", "WorldMapIcon_17", "Compass_00", "Screw_00"};
static const char *const KIND[] = {"Island raid", "Crystal mine", "Ruins", "Den", "Boss", "Challenge"}, *const PART[] = {"First islands", "Part 1", "Part 2", "Part 3", "Final raid", "After the story"};
using Places = std::vector<Place *>;
static const char *const X_ = "\xC3\x97", *const DOT = "\xE2\x80\xA2", *const GO = "\xE2\x80\xBA", *const BACK_ = "\xE2\x80\xB9 Back", *const OK_ = " \xE2\x9C\x93";
static str count(int n) { str s = std::to_string(n); for (int i = (int)s.size() - 3; i > 0; i -= 3) s.insert((size_t)i, ","); return s; }

struct Page {
    std::shared_ptr<Words> words; str trouble; bool reading = false; int tries = 0;
    std::shared_ptr<State> live; bool automatic = true, asking = false; int silent = 0; str went, raid;   // live: the player's progress by the running game, null before the first; automatic: the game says it, so nothing is ticked off by hand; raid: the page that opened by itself when the player set out
    int guide = FULL, tab = NEXT, reach = 0, seek = 0; bool all = false; str pin; std::set<str> done, opened; std::vector<str> pages; str save_file;   // guide: how much help; opened: what was tapped open; pages: what was opened over the tab, "place/<id>", "foe/<id>", "build/<id>" or "drop/<material>", the last on top
    N list, side; str shown; float scroll = 0, room = 0, VH = 408; bool stale = true, late = false; std::function<void()> after;   // after: a tap's work, done once its page is no longer in use

    // ---------- kept ----------
    void save() const {
        if (save_file.empty()) return;
        str t = save_file + ".new"; FILE *f = fopen(t.c_str(), "w"); if (!f) return;
        fprintf(f, "raiders 1\npage %d\nreach %d\nall %d\nguide %d\npin %s\n", tab == OPTIONS ? NEXT : tab, reach, all, guide, pin.c_str()); for (auto &k : done) fprintf(f, "done %s\n", k.c_str());
        bool bad = ferror(f); bad |= fclose(f) != 0; if (bad) unlink(t.c_str()); else rename(t.c_str(), save_file.c_str());   // (a full disk: the file there is stays)
    }
    void load() {
        FILE *f = save_file.empty() ? nullptr : fopen(save_file.c_str(), "r"); if (!f) return;
        char l[256]; int v; while (fgets(l, sizeof l, f)) { l[strcspn(l, "\r\n")] = 0; if (sscanf(l, "page %d", &v) == 1) tab = std::max(0, std::min((int)FIND, v)); else if (sscanf(l, "reach %d", &v) == 1) reach = std::max(0, std::min((int)AFTER, v)); else if (sscanf(l, "all %d", &v) == 1) all = v == 1; else if (sscanf(l, "guide %d", &v) == 1) guide = std::max((int)NONE, std::min((int)FULL, v)); else if (!strncmp(l, "pin ", 4)) pin = l + 4; else if (!strncmp(l, "done ", 5) && l[5] && done.size() < 1000) done.insert(l + 5); }
        fclose(f);
    }

    // ---------- the game's files and its progress ----------
    void read() {
        reading = true; tries++; const char *e = getenv("DM_LANG"); str lang = e && *e ? e : "en-US";
        work([this, lang] {
            double t = now_s(); std::shared_ptr<Words> w; str bad; try { w = std::make_shared<Words>(game_file, lang); } catch (const std::exception &x) { bad = x.what(); }
            if (!w) { say("the game's tables: " + bad); post([this, bad] { reading = false; trouble = bad; stale = true; }); return; }
            char m[256]; snprintf(m, sizeof m, "the game's words in %s: %zu places, %zu Salmonids, %zu relics, %zu scrolls, %zu things to build in %d ms", lang.c_str(), w->places.size(), w->foes.size(), w->relics.size(), w->scrolls.size(), w->builds.size(), (int)((now_s() - t) * 1000)); say(m + (w->lacks.empty() ? str() : "; without " + w->lacks));
            FontP ft[2]; try { auto f = files(game_file("Font/Font.Nin_Ounce_NVN2.bfarc.zs"), {"scft/SpMain.bfotf", "scft/NinDev-Treasure_00.bfotf"}); ft[0] = Font::of(font(f["scft/SpMain.bfotf"])); ft[1] = Font::of(font(f["scft/NinDev-Treasure_00.bfotf"])); } catch (const std::exception &x) { say(str("the letters: ") + x.what()); }
            post([this, w, a = ft[0], b = ft[1]] { reading = false; words = w; trouble.clear(); FT[PLAIN] = a; FT[BIG] = b; GLYPH.clear(); shown.clear(); stale = true; });
            t = now_s(); std::map<str, PicP> got; size_t want = 0; for (auto &p : wanted()) { want += p.want.size(); try { for (auto &e : pictures(game_file(str("Layout/") + p.of + ".Nin_Ounce_NVN2.blarc.zs"), p.want)) got[e.first] = e.second; } catch (const std::exception &x) { say(str(p.of) + ": " + x.what()); } }
            say("the game's own look: " + std::to_string(got.size()) + " of " + std::to_string(want) + " pieces in " + std::to_string((int)((now_s() - t) * 1000)) + " ms"); post([got] { PIECE = got; NEW_BG = DIRTY = true; });
        });
    }
    // Asks the running game for the player's progress; a version it cannot read leaves it to the player after a while
    void ask() {
        if (asking || !automatic) return;
        asking = true; auto w = words; work([this, w] {
            static uint8_t buf[32768]; std::shared_ptr<State> s; int n = nxhost_spl_live(buf, sizeof buf); if (n > 0) try { s = std::make_shared<State>(State::of(buf, (size_t)n, *w)); } catch (const std::exception &e) { say(str("the progress: ") + e.what()); }
            post([this, s, n] { asking = false; if (s) { silent = 0; take(s); } else if (!live && (n < 0 || ++silent == 300)) { automatic = false; stale = true; say("this version of the game does not tell the progress"); } });
        });
    }
    // What the game says replaces what was kept from the last time; a record without any place is one the save is not loaded into yet
    bool take(const std::shared_ptr<State> &s) {
        if (live && s->same(*live)) return false;
        bool out = live && !s->last.empty() && s->last != went, back_ = live && !raid.empty() && s->done.count(raid) && !live->done.count(raid); went = s->last; if (s->done.empty() && s->ready.empty() && !s->reach && !done.empty() && !live) return false;
        int p = 0; for (auto &k : s->done) p += k.rfind("relic_", 0) && k.rfind("map_", 0) && k.rfind("build_", 0) && k.rfind("Scrap_", 0); say("the player's progress: ship " + std::to_string(s->ship) + ", " + std::to_string(s->shards) + " shards, " + std::to_string(p) + " places cleared, " + PART[s->reach] + ", last at " + (s->last.empty() ? "none" : s->last) + (s->unknown ? ", " + std::to_string(s->unknown) + " without a name" : ""));
        bool kept = done != s->done || reach != s->reach; live = s; done = s->done; reach = s->reach; if (done.count("build_" + pin)) { pin.clear(); kept = true; } if (kept) save();
        if (back_ && pages.size() == 1 && pages[0] == "place/" + raid) pages.clear(); if (back_) raid.clear();
        if (out && tab == NEXT && pages.empty() && guide != NONE && !done.count(s->last)) { raid = s->last; pages.push_back("place/" + raid); }   // who waits there, at a glance
        stale = true; return true;
    }

    // ---------- what may be shown ----------
    bool open(const Place *p) const { return p && (all || p->part <= reach); }
    bool open(const Foe *f) const { if (all) return true; if (f->at.empty()) return f->rank == LESSER; for (auto p : f->at) if (open(p)) return true; return false; }   // from the first place it waits at; the lesser ones, met everywhere, from the start
    bool open(const Relic *r) const { if (all) return true; for (auto p : r->at) if (open(p)) return true; return false; }
    bool open(const str &material) const { return all || !here(words->sources(material)).empty(); }
    Places here(const Places &l) const { Places a, first; for (auto p : l) if (open(p)) (p->part == 0 ? first : a).push_back(p); return a.empty() ? first : a; }   // the first islands close once they are cleared, so only when nowhere else has it
    bool built(const Build &b) const { return done.count("build_" + b.id); }
    int ship() const { int n = 1; for (auto &b : words->builds) if (b.kind == SHIP && built(b)) n = std::max(n, b.ship + 1); return n; }
    bool told(const str &id) const { return guide == FULL || (guide == LIGHT && opened.count(id)); }
    int has(const str &m) const { return live ? live->many(m) : -1; }   // below 0 while that is not known
    bool enough(const Build &b) const { return live && live->enough(b); }
    static std::vector<str> hidden(const Place *p) { std::vector<str> a = p->scrolls; for (auto c : p->compass) a.push_back("map_" + c->id); return a; }   // its scrolls, and the compasses to challenges
    static bool is_map(const str &k) { return k.rfind("map_", 0) == 0; }
    str left(const Place *p) const {   // "2 scrolls and a compass" of what still lies hidden
        int a = 0, c = 0; for (auto &k : hidden(p)) if (!done.count(k)) (is_map(k) ? c : a)++;
        str x = !a ? "" : a == 1 ? "A scroll" : std::to_string(a) + " scrolls", y = !c ? "" : c == 1 ? "a compass" : std::to_string(c) + " compasses"; if (x.empty() && !y.empty()) { y[0] = y[0] == 'a' ? 'A' : y[0]; return y; } return y.empty() ? x : x + " and " + y;
    }

    // ---------- what a tap does ----------
    void on(std::function<void()> f) { after = std::move(f); }
    std::function<void()> tap(std::function<void()> f) { return [this, f] { on(f); }; }
    void go(const str &p) { if (pages.empty() || pages.back() != p) pages.push_back(p); }
    std::function<void()> to(const str &p) { return tap([this, p] { go(p); }); }
    void back() { if (!pages.empty()) pages.pop_back(); }
    void open_tab(int t) { tab = t; shown.clear(); if (t != OPTIONS) save(); }
    void mark(const str &k) { if (automatic) return; if (!done.erase(k)) done.insert(k); save(); }
    void set_reach(int n) { if (automatic) return; reach = std::max(0, std::min((int)AFTER, n)); save(); }
    void set_pin(const str &id) { pin = id; save(); }

    // ---------- pieces ----------
    static bool latin(const str &s) { const char *p = s.data(), *e = p + s.size(); while (p < e) { int c = next(p, e); if (c > 0x17F && c != 0x2019) return false; } return true; }
    static Face big(const str &s) { return FT[BIG] && latin(s) ? BIG : FT[PLAIN] ? PLAIN : OWN_BOLD; }   // the game's large letters have Latin only
    static N text(const str &s, float size, uint32_t color, Face f = PLAIN) { N n = make(Node::TEXT); n->s = s; n->size = size; n->color = color; n->face = f; return n; }
    static N line(const str &s, float size, uint32_t color, Face f = PLAIN) { N n = text(s, size, color, f); n->most = 1; return n; }
    static N row() { return make(Node::ROW); }
    static N col() { return make(Node::COL); }
    static N pad(N n, float l, float t, float r, float b) { n->pl = l; n->pt = t; n->pr = r; n->pb = b; return n; }
    static Node *add(Node *p, N c) { if (c->w == UNSET) c->w = p->kind == Node::COL ? MATCH : WRAP; p->in.push_back(std::move(c)); return p->in.back().get(); }
    static Node *add(const N &p, N c) { return add(p.get(), std::move(c)); }
    static N top(N c, float m) { c->w = MATCH; c->mt = m; return c; }
    static N gap(N c, float m) { if (c->w < 0) c->w = WRAP; c->mr = m; return c; }
    static N grow(N c, float k = 1, float ml = 0) { c->w = WRAP; c->weight = k; c->ml = ml; return c; }
    static N strip() { N l = pad(row(), 11, 6, 12, 7); l->paint = piece_bg("WdmListBase_00", ROW_, false); return l; }
    static N panel() { N l = pad(col(), 12, 10, 12, 11); l->paint = sheet_bg("WindowCorner_0", DEEP, 26); return l; }
    static N square(float s, Paint p) { N n = make(Node::SIZED_); n->w = n->h = s; n->paint = std::move(p); return n; }
    static N space(float w) { N n = make(Node::SIZED_); n->w = w; n->h = 1; return n; }
    static N piece(const str &name, float s) { return square(s, [name](Rc r) { whole(part(name), r); if (name == "Compass_00") whole(part("Compass_01"), r); }); }
    static N picture(const str &path, int wide, float s) { return square(s, [path, wide](Rc r) { whole(art(path, wide), r); }); }
    static void paper(Rc r, uint32_t c) { PicP b = part("CmnBtnBase_00"); if (b) pic(b, r, TINTED, c); else round_rect(r, 5, c); }
    static N tile(const str &path, float s) { return square(s, [path](Rc r) { paper(r, PAPER); whole(art(path, 160), r, .12f, path.find("Collection") != str::npos ? INKED : AS_IS); }); }   // a picture on a cut of paper, as the game's lists have them
    static N relic(const str &id, float s) {   // on its eight-sided plate, by the tank it is for
        str k = id.size() > 6 && !id.compare(id.size() - 6, 6, "Master") && id.find("Ink") == str::npos ? "LastRelic" : !id.rfind("Agi", 0) ? "AgilityRelic" : !id.rfind("Str", 0) ? "StrengthRelic" : !id.rfind("Tec", 0) ? "TechniqueRelic" : "CommonRelic";
        return square(s, [id, k](Rc r) { whole(part("AffixRelicBase_" + k + "_00"), r); whole(art(art_relic(id), 160), r, .17f); });
    }
    static N tickbox(bool on) { return square(30, [on](Rc r) { paper(r, on ? PAPER : SLATE); if (!on) { paper(r.inset(2.5f), DEEP | 0xFF000000u); return; } PicP c = part("Check_00"); if (c) whole(c, r, .02f, TINTED, TEAL); else { segment(r.x + 7, r.y + 15, r.x + 13, r.y + 21, 3, TEAL); segment(r.x + 13, r.y + 21, r.x + 23, r.y + 9, 3, TEAL); } }); }
    static N note(const str &s) { N t = pad(text(s, 15, SOFT), 16, 5, 16, 5); t->middle = true; return t; }
    static str further(int n) { return std::to_string(n) + (n == 1 ? " more shows up as you get further." : " more show up as you get further."); }
    static N head(const str &s, const str &n = "") { N r = pad(row(), 12, 0, 14, 0); r->paint = piece_bg("CmnHeaderTab_00", TEAL, true); r->minh = 31; add(r, grow(line(s, 17, CREAM, big(s)))); if (!n.empty()) add(r, text(n, 15, CREAM)); return r; }   // on the game's own torn strip
    static N tag(const str &s) { N t = pad(text(s, 14, NIGHT), 8, 3, 8, 4); t->paint = piece_bg("TabCmn_00", LIME, false); return t; }
    static N arrow() { return text(GO, 22, SOFT, OWN); }
    N button(const str &s, uint32_t color, std::function<void()> f) { N t = pad(text(s, 16, color == LIME || color == BRIGHT || color == PAPER ? NIGHT : WHITE), 10, 4, 10, 5); t->middle = true; t->minh = 44; t->paint = piece_bg("TabCmn_00", color, true); t->tap = tap(std::move(f)); return t; }
    static N says_done(const str &s) { N t = text(s, 16, BRIGHT); t->middle = true; t->minh = 44; return t; }   // where a button would be
    N pair(N other) { N r = row(); add(r, grow(button(BACK_, TEAL, [this] { back(); }), other ? .5f : 1)); if (other) add(r, grow(std::move(other), 1, 6)); return r; }   // Back, and what else can be done here
    N flip(const str &name, const str &says, bool on_, std::function<void()> f) { N r = strip(), c = col(); add(c, text(name, 16.5f, CREAM)); add(c, text(says, 14.5f, SOFT)); add(r, grow(std::move(c))); add(r, tickbox(on_)); r->tap = tap(std::move(f)); return r; }
    N more(const str &id, const str &s) { N r = strip(); add(r, grow(text(s, 15.5f, BRIGHT))); add(r, tag("Show")); r->tap = tap([this, id] { opened.insert(id); }); return r; }   // what a tap shows, with light hints
    static N gift(const Reward &x, float s) { return x.what == "relic" ? relic(x.key, s) : picture(art_reward(x), 160, s); }
    N sign(const Build &b, float s) { return b.kind == GADGET ? tile(art_gadget(b.id), s) : piece(b.kind == SHIP ? "ExplorationBot_10" : "WorldMapIcon_17", s); }
    N level(int n) { N c = col(); c->middle = true; c->minw = 44; c->minh = 52; c->paint = piece_bg("WdmListBase_02", PAPER, false); N a = text("Lv", 12, NIGHT), b = text(std::to_string(n), 20, NIGHT, big("1")); a->middle = b->middle = true; add(c, std::move(a)); add(c, std::move(b)); return c; }

    // ---------- Next: where to go now, and what is still missing for the thing the player saves up for ----------
    void next_page(Node *l) {
        Place *p = nullptr; auto fits = [&](Place *q) { return open(q) && q->kind != CHALLENGE && !done.count(q->id); };
        for (int turn = 0; turn < 3 && !p; turn++) for (auto &q : words->places) if (!p && fits(q.get()) && (turn == 2 || all || q->part == reach) && (turn || !live || live->ready.count(q->id))) p = q.get();
        if (p && guide == NONE) { add(l, top(head("Open raids"), 2)); int n = 0; for (auto &q : words->places) if (n < 4 && fits(q.get()) && q->part == p->part && (!live || live->ready.empty() || live->ready.count(q->id) || q.get() == p)) { add(l, top(raid_row(q.get()), 4)); n++; } }
        else if (p) {   // the place, then who waits there: nothing to tap before setting out
            add(l, top(head("Go here next"), 2)); add(l, top(card(p, true), 5)); str id = p->id; if (!automatic) add(l, top(button("Cleared it", LIME, [this, id] { mark(id); }), 5));
            int n = 0; for (auto f : p->foes) if (n < 2 && !f->beat.empty()) { add(l, top(tip(f), 5)); n++; }
        } else { add(l, top(head("All cleared here!"), 2)); if (reach < AFTER && !all && !automatic) add(l, top(button(onward(), LIME, [this] { set_reach(reach + 1); }), 6)); harder(l); }
        const Build *w = words->build(pin); if (w && !built(*w)) { add(l, top(head("Saving up for"), 10)); add(l, top(wish(*w), 5)); }
        else { auto a = good(); if (!a.empty() && (guide != NONE || enough(*a[0]))) { add(l, top(head(enough(*a[0]) ? "Ready to build" : "Worth building"), 10)); for (auto b : a) add(l, top(cost(*b), 4)); } }
        int n = 0; for (auto &q : words->places) if (done.count(q->id) && q->kind != CHALLENGE) for (auto &k : hidden(q.get())) if (!done.count(k)) n++;
        if (n > 0 && guide != NONE) { N r = strip(); add(r, gap(piece("Scrap_00", 34), 9)); add(r, grow(text(n == 1 ? "Something's left to find where you've been" : std::to_string(n) + " things left to find where you've been", 15.5f, CREAM))); r->tap = tap([this] { seek = 2; open_tab(FIND); }); add(l, top(std::move(r), 10)); }
    }
    void harder(Node *l) {   // every place done once: those whose harder raids still give something
        if (!live || reach < AFTER) return;
        for (int h = 1; h < 3; h++) { Places a; for (auto &p : words->places) if (p->level[h] > 0 && done.count(p->id) && !live->harder.count(std::to_string(h) + "/" + p->id)) for (auto &x : p->rewards) if (x.how == h && a.size() < 3 && (a.empty() || a.back() != p.get())) a.push_back(p.get()); if (a.empty()) continue; add(l, top(head(words->harder[h]), 8)); for (auto p : a) add(l, top(raid_row(p, h), 4)); return; }
    }
    str onward() const { return reach + 1 == LAST ? "I've reached the final raid" : reach + 1 == AFTER ? "I finished the story" : "I've reached the next islands"; }
    std::vector<const Build *> good() const {   // what to build next: what can be built right now, else what the ship is ready for and whose materials can be had already
        std::vector<const Build *> a; int s = ship(); if (!reach && !all) return a;
        auto fits = [&](const Build &b) { return a.size() < 3 && !built(b) && b.ship <= s && (b.shards || !b.needs.empty()); };
        for (auto &b : words->builds) if (fits(b) && enough(b)) a.push_back(&b);
        if (!a.empty()) return a;
        for (auto &b : words->builds) if (fits(b)) { bool ok = true; for (auto &n : b.needs) ok &= open(n.key); if (ok) a.push_back(&b); }
        return a;
    }
    N wish(const Build &b) {   // the thing saved up for: each material and the best place for it
        N c = panel(), h = row(), t = col(); add(h, gap(sign(b, 44), 10)); add(t, line(b.name, 17, CREAM, big(b.name))); if (b.shards > 0) { N k = row(); add(k, gap(piece("Coin_00", 20), 4)); add(k, text(shards(b), 15, live && live->shards >= b.shards ? BRIGHT : CREAM)); add(t, std::move(k)); } add(h, grow(std::move(t)));
        str id = b.id; if (enough(b)) add(h, tag("Ready")); else if (!automatic) { N q = button("Built it", LIME, [this, id] { mark("build_" + id); }); q->w = 96; add(h, std::move(q)); } add(c, std::move(h)); for (auto &n : b.needs) add(c, top(need(n), 5)); c->tap = to("build/" + b.id); return c;
    }
    str shards(const Build &b) const { return live ? count(std::min(live->shards, b.shards)) + " / " + count(b.shards) : count(b.shards); }
    N need(const Need &n) {
        int have = has(n.key); bool ok = have >= n.many; N r = row(), c = col(); add(r, gap(tile(art_drop(n.key), 40), 10)); add(c, line(n.name + (have < 0 ? str("  ") + X_ + std::to_string(n.many) : "   " + std::to_string(std::min(have, n.many)) + " / " + std::to_string(n.many)), 15.5f, ok ? BRIGHT : CREAM));
        auto p = here(words->sources(n.key)); auto f = words->drops(n.key); str from = f.empty() ? "" : f[0]->name; if (guide == NONE) p.clear();
        if (ok || guide != NONE) add(c, line(ok ? "You have enough" : guide == LIGHT ? from.empty() ? "Tap for where to look" : from + " drops it" : p.empty() ? "Turns up further on" : (from.empty() ? "First clear of " : from + " at ") + p[0]->name + ", Lv " + std::to_string(p[0]->level[0]), 14, ok ? SOFT : BRIGHT));
        add(r, grow(std::move(c))); if (!p.empty()) { add(r, arrow()); r->tap = to("drop/" + n.key); } return r;
    }

    // ---------- Raids ----------
    void raids(Node *l) {
        for (int part = all ? (int)AFTER : reach; part >= 0; part--) {   // where the player is comes first
            Places in; int open_ = 0; for (auto &p : words->places) if (p->part == part && p->kind != CHALLENGE) { in.push_back(p.get()); open_ += !done.count(p->id); } if (in.empty()) continue;
            add(l, top(head(PART[part], std::to_string((int)in.size() - open_) + " / " + std::to_string(in.size())), l->in.empty() ? 2 : 12)); for (auto p : in) add(l, top(raid_row(p), 4));
            if (part == reach && reach < AFTER && !all && !automatic) add(l, top(button(onward(), LIME, [this] { set_reach(reach + 1); }), 8));
        }
    }
    // A place as the game's own list has it: a torn strip with its picture, its name and the paper with the Salmonids' level. how: 0, or one of the two harder settings
    N raid_row(const Place *p, int how = 0) {
        N q = pad(row(), 6, 4, 6, 4); q->paint = piece_bg("WdmListBase_00", ROW_, false); bool ok = !how && done.count(p->id); N v = make(Node::SIZED_); v->w = 112; v->h = 54; str id = p->id; v->paint = [id](Rc r) { photo(r, id, "WdmListBase_01"); }; add(q, std::move(v));
        N a = pad(col(), 10, 0, 6, 0), k = row(); add(a, line(p->name, 16.5f, ok ? SOFT : CREAM, big(p->name))); add(k, grow(line(KIND[p->kind], 14, SOFT)));
        if (guide != NONE) { int n = 0, s = 0; for (auto f : p->foes) if (n++ < 4) add(k, picture(art_foe(f->id), 160, 27)); for (auto &x : hidden(p)) if (!done.count(x)) { if (!s++) add(k, space(5)); add(k, piece(is_map(x) ? "Compass_00" : "Scrap_00", 22)); } }
        add(a, std::move(k)); add(q, grow(std::move(a))); add(q, ok ? piece("IconComplete_00", 44) : level(p->level[how])); q->tap = to("place/" + p->id); return q;
    }
    // A place as the game's map shows it: the picture on an orange card, its name on a plate screwed to it; full: with what the first clear gives
    N card(const Place *p, bool full) {
        N f = make(Node::FRAME); str id = p->id; f->paint = [id](Rc r) { map_card(r, id); }; f->minh = full ? 168 : 150;
        N h = pad(row(), 9, 1, 14, 2); add(h, gap(piece("Screw_00", 13), 7)); add(h, line(p->name, 21, WHITE, big(p->name))); h->tilt = -.021f; h->ml = 8; h->mt = 5; h->w = WRAP; h->mr = 70;
        h->paint = [](Rc r) { PicP b = part("TabCmn_00"); if (!b) { round_rect(r, 4, CORAL); return; } askew(b, r.x + r.w / 2 + 1, r.y + r.h / 2 + 1.5f, r.w, r.h, -1.2f, 120u << 24); askew(b, r.x + r.w / 2, r.y + r.h / 2, r.w, r.h, -1.2f, CORAL); }; add(f, std::move(h));
        N e = level(p->level[0]); e->w = 46; e->right = true; e->mt = 10; e->mr = 16; add(f, std::move(e));
        N b = pad(row(), 10, 3, 10, 3); b->paint = piece_bg("WdmListBase_00", ROW_, false); b->w = MATCH; b->h = 46; b->bottom = true; b->ml = b->mr = b->mb = 12; if (guide != NONE) for (auto x : p->foes) add(b, picture(art_foe(x->id), 160, 38)); else add(b, text(KIND[p->kind], 15.5f, CREAM)); add(b, grow(space(1)));
        if (guide != NONE) { int k = 0; for (auto &x : p->rewards) if (!x.how && !art_reward(x).empty() && k++ < 4) add(b, gap(gift(x, 34), 4)); for (auto &x : hidden(p)) if (!done.count(x)) add(b, gap(piece(is_map(x) ? "Compass_00" : "Scrap_00", 32), 4)); }
        add(f, std::move(b)); if (full) f->tap = to("place/" + p->id); return f;
    }
    void place_page(Node *l, const Place *p) {
        add(l, top(card(p, false), 1)); bool ok = done.count(p->id); str id = p->id; add(l, top(pair(automatic ? ok ? says_done(str("Cleared") + OK_) : nullptr : button(ok ? str("Cleared") + OK_ : "Mark as cleared", ok ? BRIGHT : LIME, [this, id] { mark(id); })), 4));
        if (p->kind == CHALLENGE) { N c = panel(); add(c, text("The game hands you a set weapon and gadgets here, so it doesn't matter what you've built.", 15.5f, CREAM)); if (p->from && guide != NONE) add(c, top(text("Its compass turns up at " + p->from->name + ".", 15.5f, BRIGHT), 4)); add(l, top(std::move(c), 6)); return; }
        if (!p->foes.empty() && guide != NONE) { add(l, top(head("Who's waiting"), 10)); for (auto f : p->foes) add(l, top(tip(f), 5)); }
        for (int how = 0; how < 3; how++) {
            std::vector<const Reward *> w; for (auto &x : p->rewards) if (x.how == how) w.push_back(&x); if (w.empty() || (how && !all && reach < AFTER)) continue;
            bool got = !how ? ok : live && live->harder.count(std::to_string(how) + "/" + p->id); if (guide == NONE && !got) continue;
            add(l, top(head(how ? words->harder[how] : "First clear", got && automatic ? "Yours already" : !how ? "" : "Lv " + std::to_string(p->level[how])), 10)); N c = panel(); for (auto x : w) add(c, top(reward(*x), c->in.empty() ? 0 : 5)); add(l, top(std::move(c), 5));
        }
        auto h = hidden(p); bool t = told("look/" + p->id); str rest = left(p); if (!t) h.erase(std::remove_if(h.begin(), h.end(), [&](const str &k) { return !done.count(k); }), h.end()); if (guide == NONE) rest.clear(); if (h.empty() && (t || rest.empty())) return;
        add(l, top(head(t || !rest.empty() ? "Look for" : "Found here"), 10)); if (!t && !rest.empty()) add(l, top(more("look/" + p->id, rest + " still hidden here"), 4)); for (auto &k : h) add(l, top(look(k, ""), 4));
    }
    static str first(const str &s) { size_t e = s.find('\n'); for (size_t i = 1; i < s.size() && i < e; i++) if (s[i] == ' ' && strchr(".!?", s[i - 1])) return s.substr(0, i); return s.substr(0, e); }   // its first sentence
    N tip(const Foe *f) { N r = pad(row(), 9, 8, 12, 9), c = col(); r->paint = sheet_bg("WindowCorner_0", DEEP, 26); add(r, gap(tile(art_foe(f->id), 66), 11)); add(c, line(f->name, 17, CREAM, big(f->name))); N t = text(guide == FULL ? replaced(f->beat, "\n", " ") : first(f->beat), 15, CREAM); t->most = 4; add(c, std::move(t)); add(r, grow(std::move(c))); r->tap = to("foe/" + f->id); return r; }   // who waits, on paper: the picture and the first things that help
    N reward(const Reward &x) {
        N r = row(), c = col(); add(r, gap(!art_reward(x).empty() ? gift(x, 36) : piece(x.what == "shards" ? "Coin_00" : "WorldMapIcon_17", 34), 10)); const Relic *k = x.what == "relic" ? words->relic(x.key) : nullptr;
        add(c, line((k ? k->power : x.name) + (x.many > 1 ? str("  ") + X_ + count(x.many) : ""), 15.5f, CREAM)); str s = k ? k->says : x.what == "part" ? "Gadget part" : x.what == "gadget" ? "Gadget" : x.what == "weapon" ? "Weapon" : ""; if (!s.empty()) add(c, text(s, 14, SOFT)); if (!x.tank.empty()) add(c, line("Only with the " + x.tank, 14, BRIGHT)); add(r, grow(std::move(c))); return r;
    }

    // ---------- Salmonids ----------
    void foes(Node *l) {
        int later = 0; for (int rank : {BOSSES, ELITE, MYTHIC, LESSER}) {
            std::vector<const Foe *> a; for (auto &f : words->foes) if (f->rank == rank) { if (open(f.get())) a.push_back(f.get()); else later++; } if (a.empty()) continue; add(l, top(head(words->ranks[rank]), l->in.empty() ? 2 : 11));
            for (size_t i = 0; i < a.size(); i += 5) { N r = row(); r->top = true; for (size_t k = i; k < i + 5; k++) { float ml = k > i ? 5 : 0; if (k >= a.size()) { add(r, grow(space(1), 1, ml)); continue; } N c = col(); c->middle = true; add(c, tile(art_tile(a[k]->id), 82)); N t = text(a[k]->name, 14, CREAM); t->middle = true; t->most = 2; add(c, std::move(t)); c->tap = to("foe/" + a[k]->id); add(r, grow(std::move(c), 1, ml)); } add(l, top(std::move(r), 5)); }
        }
        if (later) add(l, top(note(further(later)), 6));
    }
    // As its research page: the picture on a sheet of paper at the left, the notes at the right, how to beat it first
    N foe_page_(Node *l, const Foe *f) {
        N s = col(), p = make(Node::SIZED_); str id = f->id; p->h = 190; Paint sheet = sheet_bg("EnemyWindow_0", SHEET, 60); p->paint = [id, sheet](Rc r) { sheet(r); whole(art(art_sheet(id), 480), r.inset(10), 0, INKED); }; add(s, std::move(p));
        if (!f->drop_name.empty()) { N d = pad(strip(), 8, 5, 8, 6); add(d, gap(picture(art_drop(f->drop), 160, 34), 7)); N t = text(f->drop_name, 14.5f, CREAM); t->most = 2; add(d, grow(std::move(t))); d->tap = to("drop/" + f->drop); add(s, top(std::move(d), 6)); }
        add(s, top(button(BACK_, TEAL, [this] { back(); }), 6)); add(l, text(f->name, 23, CREAM, big(f->name))); add(l, line(words->ranks[f->rank], 14.5f, BRIGHT)); if (guide == NONE) { add(l, top(note("Hints are off. You can turn them on under the screw at the top."), 10)); return s; }
        if (told("foe/" + f->id)) notes(l, words->notes[1], "How to beat it", f->beat); else if (!f->beat.empty()) add(l, top(more("foe/" + f->id, "How to beat it"), 9));
        notes(l, words->notes[0], "What it does", f->does); auto at = here(f->at); if (!at.empty()) { add(l, top(head("Where it waits"), 10)); for (auto x : at) add(l, top(spot(x), 4)); } notes(l, words->notes[2], "Fun facts", f->notes); return s;
    }
    void notes(Node *l, const str &name, const str &other, const str &s) { if (s.empty()) return; add(l, top(head(name.empty() ? other : name), 9)); size_t i = 0; while (i <= s.size()) { size_t e = std::min(s.find('\n', i), s.size()); N r = row(), d = text(DOT, 15.5f, BRIGHT, OWN); r->top = true; d->w = 13; add(r, std::move(d)); add(r, grow(text(s.substr(i, e - i), 15.5f, CREAM))); add(l, top(std::move(r), 4)); i = e + 1; } }
    N spot(const Place *p) { N r = strip(), c = col(); add(c, line(p->name, 15.5f, CREAM)); add(c, line(str(KIND[p->kind]) + ", Lv " + std::to_string(p->level[0]), 14, SOFT)); add(r, grow(std::move(c))); add(r, arrow()); r->tap = to("place/" + p->id); return r; }   // a place in a few words, for a narrow column

    // ---------- Build: the ship and the gadgets, and what they cost ----------
    void builds(Node *l) {
        int s = ship(), later = 0; add(l, top(head("Your ship", "Level " + std::to_string(s)), 2)); for (auto &b : words->builds) if (b.kind != GADGET) { if (b.ship <= s || built(b) || all) add(l, top(cost(b), 4)); else later++; } if (later) add(l, top(note("More opens up when you upgrade the ship."), 4));
        for (auto t : TANKS) { bool f = true; for (auto &b : words->builds) if (b.kind == GADGET && b.tank == t) { if (f) add(l, top(head(words->tanks[t]), 11)); f = false; add(l, top(cost(b), 4)); } }
        if (words->builds.empty()) add(l, top(note("Nothing to build was found in this version of the game."), 16));
    }
    N cost(const Build &b) {   // in a row: its picture, its name and the materials it takes
        N r = strip(), c = col(), k = row(); bool ok = built(b), later = b.ship > ship(); add(r, gap(sign(b, 46), 10)); add(c, line(b.name, 16.5f, ok ? SOFT : CREAM, big(b.name))); if (later && !ok) add(k, text("Ship level " + std::to_string(b.ship) + "   ", 14, CORAL));
        auto pic_ = [&](N n, float m) { n->mr = m; add(k, std::move(n)); };
        if (b.shards > 0) { pic_(piece("Coin_00", 20), 2); add(k, gap(text(count(b.shards), 14, !ok && live && live->shards >= b.shards ? BRIGHT : CREAM), 9)); }
        for (auto &n : b.needs) { pic_(picture(art_drop(n.key), 160, 24), 1); int have = has(n.key); add(k, gap(text(ok || have < 0 ? std::to_string(n.many) : std::to_string(std::min(have, n.many)) + "/" + std::to_string(n.many), 14, !ok && have >= n.many ? BRIGHT : CREAM), 8)); }
        if (!b.shards && b.needs.empty()) add(k, text("Found in the first raids", 14, SOFT)); add(c, std::move(k)); add(r, grow(std::move(c))); add(r, ok ? piece("IconComplete_00", 36) : enough(b) && !later && (b.shards || !b.needs.empty()) ? tag("Ready") : b.id == pin ? tag("Saving") : arrow()); r->tap = to("build/" + b.id); return r;
    }
    void build_page(Node *l, const Build &b) {
        N c = panel(), h = row(), t = col(); add(h, gap(sign(b, 72), 12)); add(t, text(b.name, 21, CREAM, big(b.name))); str q = b.kind == GADGET ? words->tanks[b.tank] : ""; if (b.ship > 1) q += (q.empty() ? str() : str("  ") + DOT + "  ") + "Ship level " + std::to_string(b.ship); if (!q.empty()) add(t, line(q, 14.5f, BRIGHT)); add(h, grow(std::move(t))); add(c, std::move(h)); if (!b.says.empty()) add(c, top(text(b.says, 15.5f, CREAM), 5)); add(l, top(std::move(c), 2));
        bool ok = built(b), is = b.id == pin; str id = b.id; N r = row(); if (!ok && (b.shards || !b.needs.empty())) add(r, grow(button(is ? "Stop saving" : "Save up for this", is ? SLATE : LIME, [this, id, is] { set_pin(is ? "" : id); }), 1.2f)); if (automatic) { if (r->in.empty() && ok) add(r, grow(says_done(str("Built") + OK_))); } else add(r, grow(button(ok ? str("Built") + OK_ : "Built it", ok ? BRIGHT : ORANGE, [this, id] { mark("build_" + id); }), 1, r->in.empty() ? 0 : 6)); add(l, top(pair(r->in.empty() ? nullptr : std::move(r)), 5));
        if ((!b.shards && b.needs.empty()) || (ok && automatic)) return;
        add(l, top(head("What it takes", !ok && enough(b) && b.ship <= ship() ? "Ready to build" : ""), 10)); N n = panel(); if (b.shards > 0) { N k = row(); add(k, gap(piece("Coin_00", 36), 12)); add(k, text(shards(b) + " shards", 15.5f, live && live->shards >= b.shards ? BRIGHT : CREAM)); add(n, std::move(k)); } for (auto &x : b.needs) add(n, top(need(x), 6)); add(l, top(std::move(n), 5));
    }

    // ---------- Find: materials, relics, scrolls ----------
    void find(Node *l) {
        N t = row(); static const char *const s[3] = {"Materials", "Relics", "Scrolls"}; for (int i = 0; i < 3; i++) add(t, grow(button(s[i], seek == i ? ORANGE : TEAL, [this, i] { seek = i; }), 1, i ? 5 : 0)); add(l, top(std::move(t), 2));
        if (seek == 0) { int later = 0; for (auto &e : words->materials) if (open(e.first)) add(l, top(material(e.first, e.second), 4)); else later++; if (later) add(l, top(note(further(later)), 6)); } else if (seek == 1) relics(l); else scrolls(l);
    }
    N material(const str &key, const str &name) {
        N r = strip(), c = col(); add(r, gap(tile(art_drop(key), 44), 11)); add(c, line(name, 16, CREAM)); auto p = here(words->sources(key)); auto f = words->drops(key);
        if (guide == LIGHT) add(c, line(f.empty() ? "Tap for where to look" : f[0]->name + " drops it", 14, BRIGHT)); else if (guide == FULL && !p.empty()) add(c, line((f.empty() ? "First clear of " : f[0]->name + " at ") + p[0]->name + ", Lv " + std::to_string(p[0]->level[0]), 14, BRIGHT));
        add(r, grow(std::move(c))); int have = has(key); if (have >= 0) add(r, gap(text(X_ + count(have), 17, have ? CREAM : SOFT), 10)); add(r, arrow()); r->tap = to("drop/" + key); return r;
    }
    void drop(Node *l, const str &k) {   // a material: who drops it, the places for it with the best first, and what it is for
        N c = panel(), h = row(), t = col(), w = row(); add(h, gap(tile(art_drop(k), 66), 12)); str n = words->materials[k]; add(t, text(n, 20, CREAM, big(n))); if (has(k) >= 0) add(t, text("You have " + count(has(k)), 15.5f, BRIGHT));
        if (guide != NONE) for (auto f : words->drops(k)) if (open(f)) { N v = picture(art_foe(f->id), 160, 40); v->mr = 6; v->tap = to("foe/" + f->id); add(w, std::move(v)); } if (!w->in.empty()) { add(w, text("Tap for how to beat it", 14, SOFT)); add(t, std::move(w)); } add(h, grow(std::move(t))); add(c, std::move(h)); add(l, top(std::move(c), 2)); add(l, top(pair(nullptr), 5));
        auto p = here(words->sources(k)); if (!p.empty() && guide == LIGHT && !told("drop/" + k)) add(l, top(more("drop/" + k, "The best places for it"), 9)); else if (!p.empty() && guide != NONE) { add(l, top(head("Best places"), 9)); int i = 0; for (auto x : p) if (i++ < 6) add(l, top(raid_row(x), 4)); }
        bool any = false; for (auto &b : words->builds) if (!built(b)) for (auto &y : b.needs) if (y.key == k) { if (!any) add(l, top(head("What it's for"), 10)); any = true; if (b.ship <= ship() + 1 || all) add(l, top(cost(b), 4)); }
    }
    void relics(Node *l) {
        int later = 0; for (int turn = 0; turn < 2; turn++) for (auto &x : words->relics) {   // those still to find first
            str k = "relic_" + x->id; bool ok = done.count(k); if (ok != (turn == 1) || (!ok && guide == NONE)) continue; if (!ok && !open(x.get())) { later++; continue; }
            N r = strip(), c = col(); add(r, gap(relic(x->id, 50), 11)); add(c, text(x->power, 16, ok ? SOFT : CREAM)); if (!x->says.empty()) add(c, text(x->says, 14.5f, SOFT)); auto p = here(x->at); bool t = ok || told(k);
            if (!p.empty() && guide != NONE) add(c, text(!t ? "Somewhere in " + str(p[0]->part == 0 ? "the first islands" : p[0]->part < LAST ? PART[p[0]->part] : "the last ones") + ". Tap for the place" : p[0]->name + ", Lv " + std::to_string(p[0]->level[0]) + (p.size() > 1 ? "  +" + std::to_string(p.size() - 1) : ""), 14, BRIGHT));
            add(r, grow(std::move(c))); if (ok || !automatic) add(r, tickbox(ok)); if (!t && !p.empty()) r->tap = tap([this, k] { opened.insert(k); }); else if (!automatic) r->tap = tap([this, k] { mark(k); }); else if (!p.empty()) r->tap = to("place/" + p[0]->id); add(l, top(std::move(r), 4));
        }
        if (guide == NONE) { if (l->in.size() == 1) add(l, top(note("Relics you find show up here."), 16)); return; }
        if (later) add(l, top(note(further(later)), 6));
    }
    void scrolls(Node *l) {
        std::vector<N> had; int n = 0;
        if (guide != FULL) {   // by place: how many are left there, not which; or only what was found
            for (auto &p : words->places) if (p->kind != CHALLENGE) { for (auto &k : hidden(p.get())) if (done.count(k)) had.push_back(look(k, p->name)); str s = left(p.get()); if (guide == NONE || s.empty() || !open(p.get())) continue; N r = strip(), c = col(); add(r, gap(piece("Scrap_00", 38), 11)); add(c, text(p->name, 15.5f, CREAM)); add(c, line(s, 14, BRIGHT)); add(r, grow(std::move(c))); add(r, arrow()); r->tap = to("place/" + p->id); add(l, top(std::move(r), 4)); }
            if (had.empty()) { if (l->in.size() == 1) add(l, top(note(guide == NONE ? "Scrolls and compasses you find show up here." : "Scrolls and compasses start turning up in Part 1."), 16)); return; }
        } else {
            for (auto &p : words->places) if (open(p.get()) && p->kind != CHALLENGE) for (auto &k : hidden(p.get())) { n++; N v = look(k, p->name + ", Lv " + std::to_string(p->level[0])); if (done.count(k)) had.push_back(std::move(v)); else add(l, top(std::move(v), 4)); }
            if (!n) { add(l, top(note("Scrolls and compasses start turning up in Part 1."), 16)); return; } if ((int)had.size() == n) add(l, top(note("That's everything so far!"), 8)); if (had.empty()) return;
        }
        add(l, top(head("Found", std::to_string(had.size())), 11)); for (auto &v : had) add(l, top(std::move(v), 4));
    }
    // Something hidden to tick off: a scroll, or a compass and the challenge it leads to
    N look(const str &k, const str &where) {
        bool ok = done.count(k), map = is_map(k); Place *q = map ? words->place(k.substr(4)) : nullptr; str name = map ? q ? q->name : "" : words->scrolls[k]; N r = strip(), c = col(); add(r, gap(piece(map ? "Compass_00" : "Scrap_00", 38), 11)); add(c, text(name, 15.5f, ok ? SOFT : CREAM)); add(c, line(where.empty() ? map ? "Compass to a challenge" : "Briny Scroll" : where, 14, where.empty() ? SOFT : BRIGHT)); add(r, grow(std::move(c))); if (ok || !automatic) add(r, tickbox(ok));
        if (!automatic) r->tap = tap([this, k] { mark(k); }); else if (map && q && (ok || where.empty())) r->tap = to("place/" + q->id); else if (!where.empty()) for (auto &p : words->places) { auto h = hidden(p.get()); if (std::find(h.begin(), h.end(), k) != h.end()) { r->tap = to("place/" + p->id); break; } }
        return r;
    }

    void options(Node *l) {
        add(l, top(head("How much help?"), 2)); N g = row(); static const char *const n3[3] = {"No hints", "Light hints", "Full guide"}; for (int i = 0; i < 3; i++) add(g, grow(button(n3[i], guide == i ? LIME : TEAL, [this, i] { guide = i; opened.clear(); save(); }), 1, i ? 5 : 0)); add(l, top(std::move(g), 5));
        static const char *const what[3] = {"Only your progress, what you carry and what things cost.", "A nudge in the right direction. Tap when you want to know more.", "Where to go, how to beat them and where everything is."}; add(l, top(note(what[guide]), 4));
        if (automatic) { add(l, top(head("Your progress", live ? PART[reach] : ""), 10)); N c = panel(); add(c, text(live ? "Comes straight from your game, so there's nothing to tick off." : "Fills in by itself once your save is loaded.", 15.5f, CREAM)); add(l, top(std::move(c), 5)); }
        else { add(l, top(head("How far are you?"), 10)); for (int i = 0; i <= AFTER; i += 2) { N r = row(); for (int k = i; k < i + 2; k++) add(r, grow(button(PART[k], reach == k ? LIME : TEAL, [this, k] { set_reach(k); }), 1, k > i ? 6 : 0)); add(l, top(std::move(r), 5)); } }
        add(l, top(note("Anything later stays hidden, so there are no spoilers."), 3)); add(l, top(flip("Show later islands too", all ? "Spoilers included." : "Off, so there are no spoilers.", all, [this] { all = !all; save(); }), 8));
    }
    void waiting(Node *l) {
        bool lost = !trouble.empty() && tries >= 5; l->middle = true; l->minh = VH - 80; N t = text(lost ? "Couldn't open the game's files" : "Getting things ready", 21, CREAM, FT[PLAIN] ? PLAIN : OWN_BOLD); t->middle = true; add(l, std::move(t)); add(l, top(note(lost ? "Your game is fine. Send us the log and we'll sort it out." : "This fills in by itself once the game has started."), 4));
    }

    // ---------- the page's rows, made anew when something changed ----------
    void make_page() {
        str page = pages.empty() ? "" : pages.back(), id = page.substr(page.find('/') + 1), s = std::to_string(tab) + "/" + std::to_string(seek) + "/" + page + (words ? "" : "-"); if (s != shown) scroll = 0; shown = s; stale = false;
        N l = col(); l->pb = 14; side = nullptr;
        if (tab == OPTIONS && pages.empty()) options(l.get()); else if (!words) waiting(l.get());
        else if (!page.empty()) {
            if (!page.rfind("foe/", 0)) { if (auto f = words->foe(id)) side = foe_page_(l.get(), f); } else if (!page.rfind("place/", 0)) { if (auto p = words->place(id)) place_page(l.get(), p); } else if (!page.rfind("build/", 0)) { if (auto b = words->build(id)) build_page(l.get(), *b); } else drop(l.get(), id);
        } else if (tab == NEXT) next_page(l.get()); else if (tab == RAIDS) raids(l.get()); else if (tab == FOES) foes(l.get()); else if (tab == BUILDS) builds(l.get()); else find(l.get());
        list = std::move(l); if (side) { side->w = 190; measure(*side, 190, true); place(*side, 8, 60); } measure(*list, side ? 256 : 456, true); room = std::max(0.f, list->H - (VH - 60)); scroll = std::max(0.f, std::min(room, scroll));
    }
};
static Page &P = *new Page;

// ================================================== drawing and touches ==================================================
struct Finger { std::vector<Hit> hits; std::function<void()> tabs[TABS]; int down = 0, moved = 0, press = -1; float sx = 0, sy = 0, s0 = 0, py = 0, speed = 0; double pt = 0, last_touch = 0, up = 0; bool dim = false; int fps = 0; }; static Finger &U = *new Finger;
static std::vector<uint32_t> &BG = *new std::vector<uint32_t>; static double g_now;
struct Touch { bool down; float x, y; }; static std::deque<Touch> &TOUCH = *new std::deque<Touch>; static std::mutex &TMU = *new std::mutex;

static void toward(int x0, int y0, int x1, int y1, uint32_t k) {   // what is there, k of 256 toward the ground
    x0 = std::max(0, x0); y0 = std::max(0, y0); x1 = std::min(W, x1); y1 = std::min(H, y1);
    for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) { uint32_t &v = PX[(size_t)y * W + x], b = BG[(size_t)y * W + x]; v = 0xff000000u | (((v & 0xff00ff) * (256 - k) + (b & 0xff00ff) * k) >> 8 & 0xff00ff) | (((v & 0xff00) * (256 - k) + (b & 0xff00) * k) >> 8 & 0xff00); }
}
static void draw() {
    TURN++; CX0 = CY0 = 0; CX1 = W; CY1 = H; TILT = 0; float vw = (float)W / D;
    if (NEW_BG) { NEW_BG = false; uint32_t *p = PX; PX = BG.data(); std::fill(BG.begin(), BG.end(), 0xFF10130Fu); PicP b = part("CampShipBG_02"); if (b) cover(b, {0, 0, vw, P.VH}, nullptr); PX = p; }
    memcpy(PX, BG.data(), BG.size() * 4); U.hits.clear(); if (P.stale || !P.list) P.make_page();
    // the page
    if (P.side) paint(*P.side, U.hits, 0, P.VH);
    place(*P.list, P.side ? 208 : 8, 60 - P.scroll); CY0 = sx_(60); paint(*P.list, U.hits, 60, P.VH); CY0 = 0;
    int f = sx_(12), y0 = sx_(60), x0 = sx_(P.side ? 206 : 0); if (P.scroll > 0) for (int i = 0; i < f; i++) toward(x0, y0 + i, W, y0 + i + 1, (uint32_t)(256 * (f - i) / f)); if (P.scroll < P.room) for (int i = 0; i < f; i++) toward(x0, H - 1 - i, W, H - i, (uint32_t)(256 * (f - i) / f));
    // the tabs
    static const float K[TABS] = {.85f, .85f, 1.15f, .85f, .85f, .55f}; float x = 5, room = vw - 5 - 4 - 34 - 15, all = 0; for (float k : K) all += k;
    for (int i = 0; i < TABS; i++) {
        bool on = i == P.tab; float w = room * K[i] / all; Rc r = {x, 4, w, 52}; draw_piece(r, "TabCmn_00", on ? LIME : SLATE, true); float s = i == OPTIONS ? 25 : 27, t = i == OPTIONS ? 0 : 15; Rc q = {x + (w - s) / 2, 4 + (52 - s - t) / 2, s, s}; PicP p = part(SIGN[i]);
        if (p) { whole(p, q); if (i == FIND) whole(part("Compass_01"), q); } else if (i == OPTIONS) for (int k = 0; k < 3; k++) segment(q.x + 4, q.y + 6 + 6.5f * (float)k, q.x + s - 4, q.y + 6 + 6.5f * (float)k, 2.5f, on ? NIGHT : CREAM);
        if (t > 0) { float z = 14; while (z > 9 && wide(PLAIN, z, TAB[i]) > w - 4) z -= .5f; float by = p ? q.y + s + 12 : 35; letters(PLAIN, z, x + (w - wide(PLAIN, z, TAB[i])) / 2, by, TAB[i], on ? NIGHT : CREAM); }
        U.tabs[i] = [i] { P.on([i] { P.pages.clear(); P.open_tab(i); }); }; U.hits.push_back({{x, 0, w, 58}, &U.tabs[i]}); x += w + 3;
    }
    if (U.fps > 0) { str n = std::to_string(U.fps); float cx = vw - 21; letters(PLAIN, 14, cx - wide(PLAIN, 14, n) / 2, 28, n, SOFT); letters(PLAIN, 12, cx - wide(PLAIN, 12, "fps") / 2, 43, "fps", SOFT); }
    if (U.down == 1 && !U.moved && U.press >= 0 && U.press < (int)U.hits.size()) { Rc r = U.hits[(size_t)U.press].r; toward(sx_(r.x), sx_(r.y), sx_(r.x + r.w), sx_(r.y + r.h), 77); }
    if (U.dim) for (size_t i = 0, n = BG.size(); i < n; i++) PX[i] = 0xff000000u | ((PX[i] >> 2 & 0x3f3f3f) + (PX[i] >> 4 & 0x0f0f0f));
}
static void settle() { if (P.after) { auto f = std::move(P.after); P.after = nullptr; f(); P.stale = true; } }
static void touch(const Touch &e) {
    double t = g_now; float y = e.y / D, x = e.x / D; DIRTY = true;
    if (e.down && U.dim) { U.dim = false; U.last_touch = t; U.down = 2; return; }   // the first touch only wakes the screen
    U.last_touch = t; if (U.down == 2) { if (!e.down) U.down = 0; return; }
    if (e.down && !U.down) { U.down = 1; U.moved = std::fabs(U.speed) > 60; U.sx = x; U.sy = U.py = y; U.s0 = P.scroll; U.speed = 0; U.pt = t; U.press = -1; for (int i = (int)U.hits.size() - 1; i >= 0; i--) { Rc r = U.hits[(size_t)i].r; if (x >= r.x && x < r.x + r.w && y >= r.y && y < r.y + r.h) { U.press = i; break; } } }   // (a finger on a moving list stops it)
    else if (e.down) {
        if (!U.moved && std::hypot(x - U.sx, y - U.sy) > 9) U.moved = 1;
        if (U.moved && P.room > 0 && U.sy >= 60) { P.scroll = std::max(0.f, std::min(P.room, U.s0 - (y - U.sy))); if (t > U.pt) U.speed = .6f * U.speed + .4f * (float)(-(y - U.py) / (t - U.pt)); }
        U.py = y; U.pt = t;
    } else if (U.down) { U.down = 0; U.up = t; if (!U.moved) { U.speed = 0; if (U.press >= 0 && U.press < (int)U.hits.size()) { (*U.hits[(size_t)U.press].tap)(); settle(); } } else if (t - U.pt > .08) U.speed = 0; U.pt = t; }
}
static FontP own_font(const str &dir, const char *n) { FILE *f = fopen((dir + "/" + n).c_str(), "rb"); if (!f) return nullptr; Bytes b; uint8_t t[16384]; size_t k; while ((k = fread(t, 1, sizeof t, f)) > 0) b.insert(b.end(), t, t + k); fclose(f); return Font::of(std::move(b)); }
}

// ================================================== for ci/aw/pnl_aw_stats.c ==================================================
using namespace raiders;
extern "C" int pnl_raiders_init(void) {
    char exe[1024]; const char *e = getenv("PNL_FONT_DIR"); str dir; if (e) dir = e; else { ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1); if (n <= 0) return 0; exe[n] = 0; dir = exe; dir = dir.substr(0, dir.rfind('/')) + "/../../share/peanuts-native/fonts/starfox"; }
    FT[OWN] = own_font(dir, "body.ttf"); FT[OWN_BOLD] = own_font(dir, "bold.ttf"); if (!FT[OWN] || !FT[OWN_BOLD]) { fprintf(stderr, "[companion] Splatoon Raiders: no letters in %s\n", dir.c_str()); return 0; }
    const char *s = getenv("PNL_RAIDERS_SAVE"); if (s) P.save_file = s; P.load(); g_now = U.last_touch = now_s(); std::thread(reader).detach(); return 1;
}
extern "C" void pnl_raiders_touch(int down, float x, float y) {   // the picture's pixels, from the touchscreen's thread; a held finger's newest place only
    std::lock_guard<std::mutex> l(TMU); size_t n = TOUCH.size(); if (n > 1 && down && TOUCH[n - 1].down && TOUCH[n - 2].down) TOUCH.pop_back(); if (TOUCH.size() < 256) TOUCH.push_back({down != 0, x, y});
}
// A turn of the page into px (XRGB8888, w x h): 1 when it was drawn anew. Cheap when nothing changed; called 60 times a second
extern "C" int pnl_raiders_frame(uint32_t *px, int w, int h) {
    static double t_ask = -100, t_fps; g_now = now_s(); PX = px;
    if (w != W || h != H || BG.empty()) { W = w; H = h; D = std::min((float)w / 472, (float)h / 408); P.VH = (float)h / D; BG.assign((size_t)w * h, 0); GLYPH.clear(); SIZED.clear(); SIZED_B = 0; NEW_BG = DIRTY = P.stale = true; }
    for (;;) { std::function<void()> f; { std::lock_guard<std::mutex> l(MU); if (INBOX.empty()) break; f = std::move(INBOX.front()); INBOX.pop_front(); } bool was = P.stale; str at = P.pages.empty() ? "" : P.pages.back(); f(); if (P.stale && !was) { DIRTY = true; if ((P.pages.empty() ? "" : P.pages.back()) != at) U.last_touch = g_now; } }
    std::deque<Touch> q; { std::lock_guard<std::mutex> l(TMU); q.swap(TOUCH); }
    if (U.down || (g_now - U.up < .7 && P.list && q.empty())) { if (P.stale) { P.late = true; P.stale = false; } } else if (P.late) { P.late = false; P.stale = DIRTY = true; }   // the page is not made again under a finger
    while (!q.empty()) { touch(q.front()); q.pop_front(); if (!q.empty() && (P.stale || !P.list)) draw(); }   // (a second tap in the same turn meets the page the first one made)
    if (g_now - t_ask > (P.words ? 1.5 : 3)) { t_ask = g_now; if (P.words) P.ask(); else if (!P.reading && P.tries < 5) P.read(); }
    if (g_now - t_fps > 1) { t_fps = g_now; float ft[256], sum = 0; int k = pn_ft_read(ft, 256), c = 0; for (int i = k - 1; i >= 0 && sum < 1000; i--) { sum += ft[i]; c++; } int v = sum > 0 ? (int)((float)c * 1000 / sum + .5f) : 0; if (v != U.fps) { U.fps = v; DIRTY = true; } }
    if (!U.down && std::fabs(U.speed) > 8 && P.room > 0) { float d = std::min(.1f, (float)(g_now - U.pt)); U.pt = g_now; P.scroll = std::max(0.f, std::min(P.room, P.scroll + U.speed * d)); U.speed *= std::exp(-4 * d); DIRTY = true; } else if (!U.down) U.speed = 0;
    bool dim = g_now - U.last_touch > 600; if (dim != U.dim) { U.dim = dim; DIRTY = true; }   // an AMOLED panel: dimmed after 10 minutes with no touch and no new place
    if (!DIRTY && !P.stale) return 0;
    DIRTY = false; draw(); return 1;
}
