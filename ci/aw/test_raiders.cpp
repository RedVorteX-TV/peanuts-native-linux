// The test of pnl_raiders.cpp (test_raiders.sh) on the made-up game of test_raiders.py: its files read, each page written as a picture, then with a number: touches at random, and with
// "broken <n>": the game's files and record with bytes changed at random, which may be refused but nothing worse.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "pnl_raiders.cpp"
#include <atomic>
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "test_raiders.cpp:%d: %s\n", __LINE__, #x); _exit(1); } } while (0)
static Bytes slurp(const str &p) { FILE *f = fopen(p.c_str(), "rb"); CHECK(f); Bytes b(1 << 20); b.resize(fread(b.data(), 1, b.size(), f)); fclose(f); return b; }
static std::atomic<int> AT{-1}; static Bytes REC[4];   // AT: the record the game has now; -1 none yet, -2 a version that is not read
extern "C" int nxhost_spl_live(uint8_t *b, size_t cap) { int i = AT; if (i == -2) return -1; if (i < 0) return 0; CHECK(REC[i].size() <= cap); memcpy(b, REC[i].data(), REC[i].size()); return (int)REC[i].size(); }
extern "C" int pn_ft_read(float *o, int n) { n = std::min(n, 120); for (int i = 0; i < n; i++) o[i] = 16.7f; return n; }
static uint32_t px[1240 * 1080];
static void turn(int ms) { for (double e = now_s() + ms / 1000.; now_s() < e;) { pnl_raiders_frame(px, 1240, 1080); usleep(4000); } }
static void settle_art() { for (int i = 0; i < 400; i++) { turn(12); bool b = false; for (auto &e : NEAR) b |= e.second.asked; if (!b && !DIRTY) return; } }
static void shot(const char *n) { U.up = 0; settle_art(); FILE *f = fopen((str(n) + ".ppm").c_str(), "wb"); fprintf(f, "P6 1240 1080 255\n"); for (uint32_t v : px) { uint8_t c[3] = {(uint8_t)(v >> 16), (uint8_t)(v >> 8), (uint8_t)v}; fwrite(c, 1, 3, f); } fclose(f); }
static void until(int rec, int part) { AT = rec; for (int i = 0; i < 600 && !(P.live && P.reach == part && P.live->last == (rec == 0 ? "ph0_01" : rec == 1 ? "ph1_isl01" : rec == 2 ? "ph1_land02" : "ph5_fort01")); i++) turn(10); CHECK(P.live && P.reach == part); U.up = 0; turn(40); }
static void press(float x, float y) { pnl_raiders_touch(1, x * D, y * D); turn(10); pnl_raiders_touch(0, x * D, y * D); turn(10); U.up = 0; turn(10); }
static bool find(Node &n, const str &s, float &x, float &y) { bool in = n.kind == Node::TEXT && n.s.find(s) != str::npos; if (in) { x = n.x + n.W / 2; y = n.y + n.H / 2; return true; } for (auto &c : n.in) if (find(*c, s, x, y)) return true; return false; }
static bool shows(const str &s) { float x, y; return find(*P.list, s, x, y) || (P.side && find(*P.side, s, x, y)); }
static void tap_on(const str &s) { float x = 0, y = 0; if (!find(*P.list, s, x, y) && !(P.side && find(*P.side, s, x, y))) { fprintf(stderr, "nothing says %s\n", s.c_str()); _exit(1); } if (y > P.VH - 30 || y < 70) { P.scroll = std::max(0.f, std::min(P.room, P.scroll + y - 200)); DIRTY = true; turn(10); find(*P.list, s, x, y); } press(x, y); }
static void tab(int i) { Rc r{}; for (auto &h : U.hits) if (h.tap == &U.tabs[i]) r = h.r; press(r.x + r.w / 2, r.y + r.h / 2); CHECK(P.tab == i && P.pages.empty()); }

static int fuzz(int seed) {
    srand((unsigned)seed); int down = 0; const char *e = getenv("TURNS"); int turns = e ? atoi(e) : 2500; until(seed % 3, seed % 3 ? 1 : 0);
    for (int i = 0; i < turns; i++) { if (rand() % 3 == 0) down = !down; if (rand() % 90 == 0) AT = rand() % 4; if (rand() % 300 == 0) P.automatic = rand() & 1; pnl_raiders_touch(down, (float)(rand() % 1240), (float)(rand() % 1080)); if (i % 4 == 0) { pnl_raiders_frame(px, 1240, 1080); CHECK(P.tab >= 0 && P.tab < TABS && P.scroll >= 0 && P.scroll <= P.room); } }
    printf("fuzz %d ok\n", seed); fflush(stdout); _exit(0);
}
static int broken(int seed) {
    srand((unsigned)seed); std::map<str, Bytes> kept; int seen = 0, bad = 0; double end = now_s() + 20; bool hurt = false;
    Source from = [&](const str &p) { if (!kept.count(p)) kept[p] = game_file(p); Bytes b = kept[p]; if (hurt && rand() % 3 == 0) { for (int n = 1 + rand() % 4; n; n--) b[(size_t)rand() % (rand() & 1 ? std::min<size_t>(b.size(), 4096) : b.size())] = (uint8_t)rand(); if (rand() % 8 == 0) b.resize((size_t)rand() % b.size()); } return b; };
    Words w(from, "en-US"); hurt = true; std::vector<str> pics = {"Layout/WdmMapPointStage_00.Nin_Ounce_NVN2.blarc.zs", "UI/Tex/Enemy/Lanky.bntx.zs"};
    while (now_s() < end) {
        seen++; try { Words q(from, "en-US"); for (auto &p : q.places) q.sources(p->rewards.empty() ? "Goo_00" : p->rewards[0].key); } catch (const std::exception &) { bad++; }
        for (auto &p : pics) try { Bytes b = from(p); pictures(b, p[0] == 'L' ? std::vector<Want>{{"MenuBase_00", 300}, {"Screw_00", 40}} : std::vector<Want>{{"", 160}}); } catch (const std::exception &) { bad++; }
        try { Bytes b = REC[seed % 4]; for (int n = 1 + rand() % 3; n; n--) b[(size_t)rand() % b.size()] = (uint8_t)rand(); if (rand() % 4 == 0) b.resize((size_t)rand() % b.size()); State::of(b.data(), b.size(), w); } catch (const std::exception &) { bad++; }
        try { font(from("Font/Font.Nin_Ounce_NVN2.bfarc.zs")); } catch (const std::exception &) { }
    }
    printf("broken %d ok: %d rounds, %d refused\n", seed, seen, bad); CHECK(seen > 20 && bad > 5); fflush(stdout); _exit(0);
}
int main(int c, char **v) {
    str g = getenv("DM_ROMFS"); for (int i = 0; i < 4; i++) REC[i] = slurp(g + "/progress" + std::to_string(i) + ".bin");
    CHECK(pnl_raiders_init()); if (c > 2) return broken(atoi(v[2]));
    if (c > 1 && !strcmp(v[1], "old")) { AT = -2; for (int i = 0; i < 500 && P.automatic; i++) turn(10); CHECK(!P.automatic); U.up = 0; turn(20); shot("k-old-version"); tap_on("Cleared it"); CHECK(P.done.count("ph0_01")); tab(OPTIONS); tap_on("Part 1"); CHECK(P.reach == 1); shot("l-old-options"); tab(BUILDS); shot("m-old-build"); printf("old ok\n"); fflush(stdout); _exit(0); }
    pnl_raiders_frame(px, 1240, 1080); shot("0-start"); for (int i = 0; i < 900 && !(P.words && !PIECE.empty()); i++) turn(10); CHECK(P.words && FT[PLAIN] && FT[BIG]); CHECK(PIECE.size() == 35);
    if (c > 1) return fuzz(atoi(v[1]));
    auto &w = *P.words; CHECK(w.lacks.empty()); CHECK(w.places.size() == 10 && w.foes.size() == 7 && w.relics.size() == 4 && w.scrolls.size() == 3 && w.builds.size() == 7);
    CHECK(w.place("ph5_fort01")->name == "The Endless Stairs"); CHECK(w.place("C_01")->from == w.place("ph1_isl01") && w.place("C_01")->part == 1); CHECK(w.relic("AgiJump")->says == "You jump farther a little while moving." && w.relic("StrGuard")->says == "Takes less damage when standing still.");
    CHECK(w.foe("Lanky")->does == "Lanky Lampfish walks in a straight line and does not like corners.\nIt stops to eat."); CHECK(w.build("Shield")->says == "Aim with the stick and let go to throw it."); CHECK(w.sources("Horn_00")[0]->id == "mini01");
    { int goo = 0; for (auto &r : w.place("ph1_isl01")->rewards) if (r.key == "Goo_00") { goo++; CHECK(r.tank.empty()); } CHECK(goo == 1); }
    until(0, 0); shot("1-next"); CHECK(shows("Low Gate")); until(1, 1); CHECK(P.pages.size() == 1 && P.pages[0] == "place/ph1_isl01"); shot("2-went-out"); until(2, 1); CHECK(P.pages.size() <= 1); shot("3-after");
    tab(NEXT); shot("4-next"); CHECK(shows("Ready to build")); tap_on("Pot Lid"); shot("5-build"); tap_on("Save up for this"); CHECK(P.pin == "Shield"); tab(NEXT); CHECK(shows("Saving up for")); shot("6-saving");
    tab(RAIDS); shot("7-raids"); CHECK(!shows("Kelpwood")); tap_on("Rust Harbour"); shot("8-place"); CHECK(shows("Yours already")); P.scroll = P.room; DIRTY = true; shot("9-place-end");
    tab(FOES); shot("a-salmonids"); tap_on("Lanky Lampfish"); shot("b-lampfish"); CHECK(P.side); tap_on("Lampfish Den"); tap_on("Back"); CHECK(P.pages.size() == 1); tab(BUILDS); shot("c-builds"); tab(FIND); shot("d-materials"); tap_on("Bent Horn"); shot("e-horn"); tab(FIND); tap_on("Relics"); shot("f-relics"); tap_on("Scrolls"); CHECK(shows("Letter from a diver")); shot("g-scrolls");
    tab(OPTIONS); shot("h-options"); tap_on("Light hints"); CHECK(P.guide == LIGHT); tab(FIND); shot("i-light"); tap_on("scroll"); CHECK(shows("still hidden here")); tab(OPTIONS); tap_on("No hints"); tab(NEXT); shot("j-no-hints"); tab(OPTIONS); tap_on("Full guide"); tap_on("Show later islands"); CHECK(P.all); tab(RAIDS); CHECK(shows("Kelpwood")); tab(OPTIONS); tap_on("Show later islands");
    until(3, 5); tab(NEXT); shot("n-all-done"); CHECK(shows("Low water") && shows("Rust Harbour"));
    // a finger pulls the list and lets go of it
    tab(RAIDS); pnl_raiders_touch(1, 600, 900); turn(10); for (int i = 1; i < 9; i++) { pnl_raiders_touch(1, 600, 900 - 60.f * (float)i); turn(16); } CHECK(P.scroll > 100 && P.pages.empty()); pnl_raiders_touch(0, 600, 420); float a = P.scroll; turn(120); CHECK(P.pages.empty() && P.scroll >= a);
    Page q; q.save_file = P.save_file; q.load(); CHECK(q.guide == FULL && !q.all && q.reach == 5 && q.done == P.done && q.pin.empty() && q.tab == RAIDS);
    double t = now_s(); for (int i = 0; i < 40; i++) { DIRTY = true; if (i % 10 == 0) P.stale = true; pnl_raiders_frame(px, 1240, 1080); } printf("ok, draw %.1f ms\n", (now_s() - t) * 1000 / 40); fflush(stdout); _exit(0);
}
