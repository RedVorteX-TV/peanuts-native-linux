// Peanuts Native for Linux — the launcher's model: where things live, the settings, the game library, and the jobs it runs (scans, builds, setup, games).
#pragma once
#include <atomic>
#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <set>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include <sys/types.h>

namespace pn {

// ---------- Paths ----------
struct Paths {
    std::string appdir;     // $APPDIR (inside the AppImage) or the folder above bin/ in a plain install
    std::string share;      // <appdir>/usr/share/peanuts-native: engine/, fonts, catalog.tsv
    std::string bin;        // <appdir>/usr/bin: peanuts-run, nximport_cli, spirv-val
    std::string python;     // <appdir>/usr/python/bin/python3
    std::string engine_src; // <share>/engine (read-only in the AppImage)
    std::string data;       // ~/.local/share/peanuts-native
    std::string config;     // ~/.config/peanuts-native
    std::string cache;      // ~/.cache/peanuts-native
    std::string engine;     // <data>/engine: the build engine, a writable copy of engine_src
    std::string dotnet;     // <appdir>/usr/lib/dotnet: the .NET 10 runtime the shader translator runs on
    std::string logs;       // <data>/logs
    std::string version;    // this release
    std::string engine_version;
    std::string cherry_bin;    // <appdir>/usr/lib/cherry: nxhost_<title id>, the Switch 2 engine (Cherry Native) built for each Switch 2 game
    std::string cherry_src;    // <share>/cherry-engine: Cherry Native's packer tree (read-only in the AppImage)
    std::string cherry;        // <data>/cherry-engine: its writable copy, which builds run from
    void init();
};
extern Paths P;

// ---------- Settings: ~/.config/peanuts-native/settings.ini, key=value; per-game keys are "<title id>.<key>" ----------
struct Config {
    std::map<std::string, std::string> kv;
    void load(); void save() const;
    std::string get(const std::string &k, const std::string &def = "") const;
    bool on(const std::string &k, bool def) const;
    int num(const std::string &k, int def) const;
    void set(const std::string &k, const std::string &v);
    std::string game(const std::string &tid, const std::string &k, const std::string &def) const;   // the game's own, else the global default
};
extern Config C;
// Settings › Theme: "galaxy" (the default), "peanuts" or "steam"
std::string ui_theme();
// Its highlight: -1 for Peanuts' own (amber), else 0xRRGGBB: the galaxy's violet, or Steam's accent (pnl_tool.py steam-accent), read once a run
int ui_accent();

// ---------- Small helpers ----------
std::string home();
bool is_file(const std::string &p);
bool is_dir(const std::string &p);
bool mkdirs(const std::string &p);
std::string read_file(const std::string &p, size_t max = 1 << 20);
bool write_file(const std::string &p, const std::string &s);
std::string basename_of(const std::string &p);
std::string dirname_of(const std::string &p);
std::string lower(std::string s);
std::string trim(const std::string &s);
std::vector<std::string> split(const std::string &s, char c);
std::string human_size(uint64_t bytes);
std::string now_stamp();
std::string version_display(uint32_t v);   // 65536 → "v65536"

// ---------- Processes ----------
// argv[0] is looked up on PATH. env: extra KEY=value lines over this process's environment. out_fd: where stdout and stderr go (-1: /dev/null)
pid_t spawn(const std::vector<std::string> &argv, const std::vector<std::string> &env, int out_fd, bool own_group, bool errors = true);   // errors: its stderr goes to out_fd too, else nowhere
// Runs to the end; the output (stdout and stderr) comes back
int run_capture(const std::vector<std::string> &argv, const std::vector<std::string> &env, std::string &out, bool errors = true);

// A long job (a build, the tools setup): its output line by line, its state, cancel
struct Job {
    std::string title;
    std::atomic<bool> running{false}, done{false}, cancelled{false};
    std::atomic<int> rc{0};
    std::atomic<float> progress{-1.f};     // 0..1, or -1 when not known
    std::atomic<pid_t> pid{-1};
    double started = 0, ended = 0;
    std::string log_path;
    std::mutex mu;
    std::deque<std::string> lines;        // the last few hundred lines
    std::string phase;                    // what it is doing now, for the screen
    std::vector<std::string> errors;      // its [RED] lines
    bool taken = false;                   // the finished build's state was read into the library (the UI thread)
    void add_line(const std::string &l);
    void set_phase(const std::string &p) { std::lock_guard<std::mutex> g(mu); phase = p; }
    std::string get_phase() { std::lock_guard<std::mutex> g(mu); return phase; }
    void cancel();
};
// Runs the steps one after the other on a thread of their own; a step returns its exit code (non-zero stops the job)
using Step = std::function<int(Job &)>;
std::shared_ptr<Job> start_job(const std::string &title, const std::string &log_path, std::vector<Step> steps);
// One process as a job step: its output goes to the job (and its log), a line filter may set the progress
int job_run(Job &j, const std::vector<std::string> &argv, const std::vector<std::string> &env, std::function<void(Job &, const std::string &)> on_line = nullptr);

// Finish each frame first (PNL_ACQUIRE_STRICT) when the player has not set it. Off for Kirby's Return to Dream Land Deluxe: two window images, the wait took 13 ms of nearly
// every frame (39 fps where it ran at 50 to 60, log 72d983f2), and its runs without it had no broken command record
inline const char *strict_default(const std::string &tid) { return tid == "01006B601380E000" ? "0" : "1"; }
// ---------- The supported games (catalog.tsv, made from peanuts/games.json) ----------
// provisional: an experimental profile made on this handheld (Try it anyway: pnl_tool.py new-profile into provisional_dir()), not one Peanuts Native ships
struct CatalogEntry { std::string tid, name; std::vector<std::pair<std::string, uint32_t>> builds; bool companion = false, provisional = false, s2 = false, unlisted = false; };   // unlisted: a profile Peanuts Native has but does not list as released yet; s2: a Switch 2 game, built and played with Cherry Native's engine
struct Catalog {
    std::map<std::string, CatalogEntry> by_tid;   // entries are only added (a Game keeps a pointer to its entry)
    mutable std::mutex mu;   // load_extra (the UI thread) beside find (the library scan's thread)
    void load(const std::string &path);
    void load_extra(const std::string &dir);   // the experimental profiles in dir (<title id>/game.tsv) that the catalog does not have
    const CatalogEntry *find(const std::string &tid) const;
    void load_s2();   // the Switch 2 games this release has an engine for (P.cherry_bin/nxhost_<id>, their profiles in P.cherry_src/dm/games)
};
std::string provisional_dir();
bool cherry_ok(std::string *why = nullptr);   // the Switch 2 packer's copy is in place (copied from the AppImage when its commit changed)   // the experimental profiles (DM_GAMES_DIR): kept in the data folder, so an update of the engine keeps them
extern Catalog CAT;

// ---------- The library ----------
struct GameFile { std::string path, title, app, kind, name; uint32_t version = 0; uint64_t size = 0; };
enum class GameState { Unsupported, NeedsBuild, Building, Ready, NeedsRebuild };
struct Game {
    std::string tid;                 // the application's title ID
    std::string name;
    std::string base;                // the base game file (.nsp / .xci / .nsz / .xcz), or a .nup that holds everything
    bool is_nup = false;
    bool is_dump = false;            // base is a dump folder (base/, updates/, dlc/: a Switch 2 game's, Cherry Native's layout)
    bool in_games_dir = false;       // the scan found one of its files in the games folder (not only in the updates folder)
    std::vector<GameFile> updates;   // newest first
    std::vector<std::string> dlcs;
    std::vector<GameFile> dlc_files; // the same files with their title IDs and versions
    std::vector<std::string> broken; // files named after this game that could not be read
    int new_dlc = 0;                 // DLC of the player's that the build does not have yet (dlc_count)
    uint32_t version = 0;            // the version a build uses: the newest update the catalog supports, else the newest
    bool version_supported = false;
    const CatalogEntry *cat = nullptr;
    // its build
    std::string build_dir, pack_dir, nup, direct_manifest;
    std::string built_version;
    bool files_gone = false;         // built, but the file(s) the build was made from are no longer in the folders: it plays from its own copy, Build again needs them back
    std::string icon_path;
    GameState state = GameState::Unsupported;
    std::string supported_versions() const;
};
struct Library {
    std::mutex mu;
    std::vector<Game> games;
    std::atomic<bool> scanning{false};
    std::atomic<int> scan_done{0}, scan_total{0}, unreadable{0};   // unreadable: files the importer could not read (other keys?)
    std::string scan_error;
    std::atomic<int> generation{0};
    void rescan();                    // in the background
    void refresh_builds();            // the build state of each game, again (after a build)
    std::vector<Game> snapshot();
};
extern Library LIB;
std::string builds_root();
// ---------- game files, places of builds, shelves (gamefiles.cpp) ----------
enum class DlcState { In, NotBuilt, Newer, Damaged, Unreadable, OnlyBuild };
struct DlcItem { std::string title, name, path; uint64_t size = 0; uint32_t version = 0; DlcState state = DlcState::NotBuilt; };
bool nup_addons(const std::string &path, std::set<std::string> &out);
void dlc_count(Game &g); std::vector<DlcItem> dlc_items(const Game &g);
std::string dlc_name(const std::string &title, const std::string &path, const std::string &game);
std::string title_in_name(const std::string &path); std::string app_of_title(const std::string &title);
enum class FileCheck { Good, Doubt, Bad };
FileCheck file_check(const std::string &path, std::string &why);
struct BuildCheck { std::mutex mu; std::atomic<bool> stop{false}; bool ready = false, again = false; int done = 0, total = 0; uint64_t need = 0, free = 0; struct Bad { std::string path, name, why; bool sure; }; std::vector<Bad> bad; };   // again: the game's files are in place already
void build_check(const Game &g, BuildCheck &c);
struct BuildPlace { std::string name, path; uint64_t free = 0, total = 0; };
void builds_root_use(const std::string &path); void builds_root_check(); std::string build_root_of(const std::string &tid); std::vector<std::string> build_roots(); std::vector<BuildPlace> build_places(); void build_places_reload();
std::shared_ptr<Job> build_move(const Game &g, const std::string &root);
// Game settings > Delete: the player's own files of a game (.nsp, .xci, .nup, updates, DLC, a dump folder), apart from its build
struct OwnFiles { std::vector<std::string> paths, shared; uint64_t size = 0; bool played = false; };   // shared: files that hold another game too, never deleted; played: the build reads the game out of them, it does not start without them
OwnFiles own_files(const Game &g, const std::vector<Game> &all);
int own_files_drop(const std::vector<std::string> &paths, std::string &why);   // how many are gone; why: what could not be deleted
struct Shelf { std::string name; std::set<std::string> games; };
const std::vector<Shelf> &shelves(); void shelves_reload(); void shelf_put(const std::string &name, const std::string &tid, bool on); bool shelf_add(std::string name); void shelf_remove(const std::string &name);
bool game_hidden(const std::string &tid); void game_hide(const std::string &tid, bool on);
bool library_shows(const Game &g, const std::string &what, const std::string &find);
void refresh_build(Game &g);
bool pso_async_on(const std::string &tid);   // Background shader builds for this game: its own setting, else off for Mario Golf: Super Rush, else the global one
struct AwRes { std::string size; unsigned w; int scale; bool handheld; };
std::vector<AwRes> aw_resolutions(const std::string &tid);   // the render sizes a game's Asterwake profile offers (Game settings > Game resolution); empty: none
std::string aw_host(const std::string &tid);   // Asterwake's program for a game: its own, else the shared nxhost_generic; "" when this release has neither
bool aw_mode(const Game &g);                   // the game plays with Asterwake (a Switch 2 game, or Game settings' engine)
int aw_new_saved_shaders(const Game &g);   // Asterwake, a profile made from the game files: shaders saved in play since its last build (-1: none, or never built)

// ---------- Setup ----------
bool keys_ok();
bool tools_ok(std::string *why = nullptr);       // the bundled tools are all there (Python, the importer, .NET, spirv-val)
bool engine_ok();                                 // the build engine copy is this release's
std::shared_ptr<Job> prepare_engine_job();        // copies the engine (first start / new release)
std::shared_ptr<Job> extract_fonts_job(const std::string &firmware);
std::vector<std::string> detect_keys();           // prod.keys of emulators already on this system
bool clocks_helper_installed();
bool gpu_memory_helper_installed();
bool gpu_memory_unset();     // Keep graphics memory in place is on, but its one-time setup is missing
void helpers_ask_again();    // after a setup
std::string clocks_installer_path();              // writes the one-time installer script and returns its path

// ---------- Build and play ----------
std::shared_ptr<Job> build_job(const Game &g, bool force);   // a game without a profile, or with an experimental one, is built with PNL_NEW_PROFILE (Try it anyway)
struct PlayResult { int rc = 0; bool crashed = false; std::string log; double seconds = 0; };
// ---------- Online play on Rustendo (rustendo.cpp) ----------
struct RustendoGame { std::string tid, name, status; bool supported = false; int players = 0; };
enum class RustendoState { No, Version, SignIn, Off, On };   // No: Rustendo does not run the game (yet)
RustendoState rustendo_state(const Game &g, std::string *text = nullptr);   // text: one line for the player
bool rustendo_check(int seconds);                 // reads Rustendo's list of games now
void rustendo_watch();                            // in the background: now, and every few hours
long long rustendo_checked();                     // when it was last read (Unix time, 0 never)
std::vector<std::string> rustendo_new_games();    // title IDs that began to work since the last call
std::string rustendo_app_id(); bool rustendo_app_builtin();
bool rustendo_signed_in(); std::string rustendo_name(); std::string rustendo_picture(); void rustendo_sign_in(); void rustendo_sign_out(); void rustendo_sign_cancel();
int rustendo_sign_state(std::string *text);       // 0 nothing, 1 waiting for the browser, 2 talking to Rustendo, 3 signed in, 4 not
std::string rustendo_sign_url(); void rustendo_sign_paste(const std::string &address);
std::string rustendo_play_begin(const Game &g, std::vector<std::string> &env); void rustendo_play_tick(); void rustendo_play_end();

// Starts the game; the launcher waits on it with play_wait
// the frame rate cap: the stored choice ("" = the default), the choices pnl_tool.py fps-caps works out from the profile (cached), the screen's refresh rate (ui.cpp)
struct FpsCaps { std::string list, dflt; std::vector<std::pair<std::string, std::string>> choices; };
std::string fps_choice(const std::string &tid);
void fps_choice_set(const std::string &tid, const std::string &v);
const FpsCaps &fps_caps(const std::string &tid);
extern int g_display_hz;
std::string guest_uncached_default(const std::string &tid);   // "1" for the games that start with uncached GPU memory (Game settings › Uncached GPU memory)
pid_t play_start(const Game &g, std::string &log_path, std::string &error, const std::string &replay = "");   // replay: a debug capture to replay (PNL_REPLAY) instead of playing
std::string latest_capture(const std::string &tid);   // the newest debug capture of the game (captures/<title>-*.nvncap), or ""
void logs_shrink_async();   // game logs of over 64 MB made short enough to send
bool play_poll(pid_t pid, int &rc);   // true once it has ended
std::string play_memory_note();       // the last game was ended because the memory ran out: the programs that held the most; "" otherwise
bool fps_limit_of(const Game &g);   // the profile holds the game with a frame limit, so its speed does not depend on the rate (Game settings > Frame rate limit)
std::string fps_patch_get(const Game &g, std::string &why);   // the game's 60 fps patch, fetched: "ok", "own", "none" or "error" (blocks: a thread of its own)
std::string play_memory_warning(const Game &g);   // before a start: little memory is free and programs that can be closed hold much of it ("": all well)
void clocks(bool on);

// ---------- The bottom screen (Eden Duo companion packages) ----------
// The package for a game: one you imported (<data>/companions/<title id>) wins over the one in this AppImage (<share>/companions/<title id>). Empty: none
struct CompanionChoice { std::string key, dir, name, version, pkg; bool converted = false, fits = true; };
std::vector<CompanionChoice> companion_choices(const Game &g);   // imported, bundled, bundled variants, downloaded
int companion_pick(const Game &g, const std::vector<CompanionChoice> &cs);   // the one the next start uses: its place in cs, -1 for none
int companion_version_cmp(const std::string &a, const std::string &b);       // below 0: a is older
// Newer companions from the Eden Duo companions' releases (companions.cpp). Each package's versions, newest first
struct CompanionVersion { std::string tid, pkg, version, date, sha, url, notes; long long size = 0; bool too_new = false; };   // too_new: it was tried, and needs a newer Peanuts Native
struct CompanionNews { std::vector<CompanionVersion> all; int newest = -1; std::string have; bool update = false; };   // newest: place in all of the package in use (-1: it has none); have: its version now
CompanionNews companion_news(const Game &g);
bool companions_check(std::string *why = nullptr);   // reads the list (blocks: a thread's)
long long companions_checked();                      // when it was last read, 0 never
void companions_watch();                             // twice a day while the launcher is open and the setting is on
std::string companion_get(const CompanionVersion &v);   // downloads and puts it in: "" or why not (a thread's)
void companion_use_got(const Game &g);               // the one just downloaded is used from the next start, also when it is an older one
void companion_drop_got(const Game &g);              // back to the one that comes with Peanuts Native
std::vector<std::string> tool_env();   // for pnl_tool.py
std::string game_main_build(const Game &g);
std::string companion_source(const Game &g);
std::string companion_label(const Game &g);   // "Persona 5 Royal companion 1.2.0 (imported)" and so on
// Puts the package where the game's host looks (builds/<id>/<id>-work/peanuts/DualScreen-<id>), when it is missing or different. false: no package
const char *own_companion(const std::string &tid);   // the name of the companion page of the port's own in the game's host (ci/aw/pnl_starfox.c, pnl_raiders.cpp), used when no package is there; null: none
bool companion_install(const Game &g, std::string *why = nullptr);
// Build kits from the peanuts-kits project's list (kits.cpp). A game's versions, newest first
struct KitVersion { std::string tid, version, date, sha, url, status, builds, name; long long size = 0; bool too_new = false; std::vector<std::pair<std::string, std::string>> changes; };   // changes: on the newest, "<version> · <day>" and a line
struct KitNews { std::vector<KitVersion> all; int newest = -1; std::string have, builtin, got; bool update = false, waits = false; };   // newest: the newest this engine can use; have: in use for a build; waits: a newer one needs a newer Peanuts Native
KitNews kit_news(const std::string &tid);                          // (the UI thread's)
std::string kit_in_use(const std::string &tid);                    // the downloaded kit's version when the next build uses it, else ""
std::string kit_builtin(const std::string &tid);                   // the kit the AppImage's own profile is as new as, "" when it has none
bool kits_check(std::string *why = nullptr);                       // reads the list (blocks: a thread's)
long long kits_checked();
void kits_watch();
std::string kit_get(const KitVersion &v, bool chosen);             // downloads and unpacks it: "" or why not (a thread's). chosen: used though it is not newer
std::string kit_place(const std::string &tid);                     // the build engine's profile of the game: the kit in use, or its own again. "" or why not
std::string kit_drop(const std::string &tid);                      // back to the AppImage's own
std::vector<KitVersion> kits_new_games();
bool kits_catalog();                                               // (the UI thread's) false: the library is being read, ask again
bool kit_shareable(const Game &g);                                 // a game with a profile made on this handheld, built
std::string kit_share(const Game &g, std::string &why, int &shaders, int &in_play);   // that profile as a kit file in Downloads: its path, or "" with why (a thread's); in_play: shaders the friend's app must save itself (then the steps are beside the kit, .txt)
// A .dsmod.zip from the Eden Duo companions releases: checked and unpacked into <data>/companions/<its title id>. Returns the title id, or "" with why
// saves: from and to Eden (and yuzu, citron, sudachi, suyu, torzu), as a .zip, and the backups made before each import (builder/pnl_tool.py save-*)
struct EmuSave { std::string kind, path, emu; long long mtime = 0; };   // kind: main or device
std::vector<EmuSave> saves_from_emus(const std::string &tid);
bool save_import(const std::string &tid, const std::string &src, const std::string &device_src, std::string &msg);
bool save_export(const std::string &tid, const std::string &out, std::string &msg);
std::vector<std::pair<std::string, std::string>> save_backups(const std::string &tid);   // (folder, name), newest first
bool save_exists(const std::string &tid);
// ---------- players (issue #13) ----------
// Each has saves and save backups of their own. The first is the one every earlier version had: id "", its saves stay where they were (<data>/saves), and it cannot be
// removed. Another's are in <data>/profiles/<id>/. Kept in <data>/profiles.tsv
const int PLAYERS_MAX = 8;   // as on a console; also how many colours there are
struct Player { std::string id, name; int colour = 0; std::string picture;   // a file of <data>/profiles/pictures, "" for the initial
                 std::string label() const { return name.empty() ? "Player 1" : name; } };
std::vector<Player> players();                       // never empty
Player player_now();                                 // who games start as: --profile's, else the last one picked
bool player_pick(const std::string &id);             // the one games start as from now on
bool player_force(const std::string &name);          // --profile <name or id>: for this run only; false: nobody is called that
std::string player_clean(const std::string &name);   // as a console keeps it: one line, at most 32 bytes
bool player_add(const std::string &name, std::string &why, int colour = -1);   // -1: one nobody has
bool player_edit(const std::string &id, const std::string &name, int colour, std::string &why);
int player_free_colour();
bool player_picture(const std::string &id, const std::string &file);   // file: picture_keep's, "" for none; the one before goes
// ---------- pictures (pictures.cpp) ----------
const int PICTURE_SIZE = 256;   // a console's
struct Picture { int w = 0, h = 0; std::vector<uint8_t> rgba; };
uint32_t player_rgb(int colour);
std::string player_picture_path(const Player &p);
std::vector<std::string> avatar_names();             // the console's own pictures, from the firmware; empty when none was read
bool avatar_load(const std::string &name, Picture &out);
bool photo_load(const std::string &path, Picture &out, std::string &why);
Picture picture_cut(const Picture &a, float x, float y, float side, int n);
bool picture_read(const std::string &path, Picture &out);
std::string picture_keep(const Picture &p); void picture_drop(const std::string &name);
std::string player_image_dir(const Player &p, const char *uid);   // DM_USER_IMAGES
bool player_remove(const std::string &id, std::string &kept);   // kept: where their saves were put (they are never deleted)
// "Where you left off" and the save timeline (journal.cpp), for the player of now
struct SavePoint { std::string name, dir, picture, session; long long time = 0; bool kept = false; };   // session: seconds into the session it was made
std::vector<SavePoint> timeline_of(const std::string &tid); bool timeline_on(const std::string &tid);
void timeline_remove(const SavePoint &p); void timeline_keep(const SavePoint &p, bool on); bool timeline_restore(const std::string &tid, const SavePoint &p, std::string &msg);
struct Session { long long ended = 0, seconds = 0; double avg = 0, low = 0, before = 0; int usual = 0, dips = 0, temp = 0, batt0 = -1, batt1 = -1; bool plugged = false; std::vector<float> line; std::string picture, note; };
Session session_of(const std::string &tid); void session_note(const std::string &tid, const std::string &note);
void journal_begin(const Game &g); void journal_tick(); void journal_end(); std::string journal_env();
std::string player_data();                           // the folder that holds the current player's saves/ and save-backups/
bool player_ask();                                   // whether to ask "Who's playing?" before a game
// the game's language (Game settings): a console language code passed as DM_LANG, "" for the system's language
extern const std::vector<std::pair<std::string, std::string>> GAME_LANGUAGES;   // (code, name)
std::string system_lang_code();
std::string game_language_supported(const std::string &code, uint32_t nacp_flags);   // the console's code for $LANG / $LC_ALL / $LC_MESSAGES, "" when it has none
std::string companion_import(const std::string &zip, std::string &why);
void companion_autoimport();
bool amiibo_on(const std::string &tid);   // the game's amiibo switch (on by default for a game AmiiboAPI lists)   // .dsmod.zip files in the games / updates folders: imported on each scan

// ---------- Mods (<data>/mods/<title id>/<mod name>/{romfs,exefs,exefs_patches,cheats}) ----------
struct ModInfo { std::string name, dir; bool romfs = false, code = false, cheats = false, enabled = true; };
std::vector<ModInfo> mods_of(const std::string &tid);
std::string mod_import(const std::string &tid, const std::string &path, std::string &why, const std::string &game_nup = "", std::string *note = nullptr);   // the mod's name, or "" with why
bool mod_remove(const std::string &tid, const std::string &name);
void mod_enable(const std::string &tid, const std::string &name, bool on);
// The mod browser (mods.cpp, builder/pnl_mods.py): GameBanana's lists. All but mod_sources and mod_get wait for the network: on a thread of their own
struct ModSection { std::string id, name; int score = 0; };   // a part of the site; score 90 and up: surely this game's
struct ModCard { std::string id, name, author, version, category, pic; long likes = 0, views = 0; long long at = 0; bool mature = false, old = false; };
struct ModList { std::string why; std::vector<ModCard> cards; long total = 0; bool more = false; int hidden = 0; };
struct ModFile { std::string id, name, verdict, why, note; uint64_t size = 0; long long at = 0; long downloads = 0; std::vector<std::string> parts; };   // verdict: ok, code, placed, unsure or no. parts: versions in one file
struct ModPage { std::string id, why, name, author, url, pic, text; long likes = 0, downloads = 0; long long at = 0; std::vector<ModFile> files; };
struct ModSource { std::string name, mod, file, author; long long at = 0; };   // name: the installed mod's
struct ModGot { std::string name, why, kinds; std::vector<std::string> notes, same; };   // same: mods with some of the same files
std::string mod_sections(const std::string &name, std::vector<ModSection> &out);   // "" or why not
ModList mod_list(const std::string &section, const std::string &sort, int page, const std::string &search);
ModPage mod_page(const std::string &id, const std::string &tid, const std::string &nup);
void mod_pics(const std::vector<std::string> &urls); std::string mod_pic_path(const std::string &url); bool webp_read(const std::string &path, Picture &out);
std::vector<ModSource> mod_sources(const std::string &tid);
std::shared_ptr<Job> mod_get(const std::string &tid, const std::string &mod, const std::string &file, const std::string &part, const std::string &nup, const std::string &old, std::shared_ptr<ModGot> got);
std::string code_mods_key(const std::string &tid);   // what the enabled code mods are: part of a build's stamp, so changing them asks for a build
// ---------- Game versions ----------
// A newer update than the player's, from titledb's list (gameupd.cpp); Switch 1 games
struct GameUpdate {
    enum Fit { Unknown, Works, OlderWorks, NotYet } fit = Unknown;   // whether Peanuts Native supports it; OlderWorks: not this one, but `works`, newer than the player's too
    bool any = false; uint32_t version = 0, works = 0; std::string date, name, works_name;
    std::string label() const, text() const;
};
GameUpdate game_update(const Game &g);
bool game_updates_check(std::string *why = nullptr);   // reads the list now (blocking)
bool versions_parse(const std::string &json, std::map<std::string, std::pair<uint32_t, std::string>> &out);
long long game_updates_checked();                       // when it was last read (0: never)
void game_updates_watch();
std::vector<uint32_t> versions_available(const Game &g);   // 0 for the base game, then the updates found

// ---------- Updates (the port's GitHub releases) ----------
struct UpdateInfo { std::string version, url, sha_url, notes; uint64_t size = 0; };
bool version_newer(const std::string &a, const std::string &b);   // a > b, numerically by dotted parts
// Asks GitHub for the newest release (blocking, a few seconds at most). true: out filled; false: why
bool update_check(UpdateInfo &out, std::string &why);
// Whether this copy can replace itself: run from an AppImage file in a folder it can write to
bool update_possible(std::string &why);
// Downloads, checks the SHA-256, and puts the new AppImage in place of this one (the old one kept as <name>.old)
std::shared_ptr<Job> update_job(const UpdateInfo &u);
std::string update_repo();

// ---------- Steam shortcuts ----------
bool steam_running();
bool steam_game_mode();   // inside Steam's Game Mode session (gamescope)
std::vector<std::string> steam_users();   // .../Steam/userdata/<id> folders
// Adds (or updates) the game's shortcut, with artwork, for every Steam user here. Steam must be closed; it reads shortcuts when it starts
bool steam_add(const Game &g, std::string &msg);
int steam_add_live(const Game &g, std::string &msg, const std::atomic<bool> &stop);   // while Steam runs (Game Mode): 0 in Steam, 1 not added, 2 asked but not seen in its list
bool steam_has(const Game &g);
std::string launch_command_exe();   // what the shortcut runs: this AppImage

// Peanuts Local (a game's own local wireless play between devices on the same Wi-Fi; upstream's co-op module in peanuts-run, nothing else involved).
// Room codes are upstream's (android dev.peanuts.local.RoomCode): a code from a phone running Peanuts Native works here and the other way round
std::string local_room_code(uint32_t ip, int port);                      // ip as a.b.c.d in one big-endian number
std::string local_join_error(const std::string &input);                  // "" when input is a room code (this Wi-Fi's or an online one) or a LAN address, else what is wrong with it
bool local_join_parse(const std::string &input, std::string &host, int &port);
std::vector<uint32_t> local_lan_ipv4s();                                 // this device's LAN addresses, the Wi-Fi's first
std::string local_player_id();                                           // this device's player ID (DM_UID), made once and kept
std::string local_mods_value(const std::string &tid);                    // DM_COOP_MODS: 16 zeros without mods (upstream's value), else a hash of the mods on

// Online rooms (online.cpp): the same local wireless play over the internet, device to device. The code holds the host's address and the room's key
struct OnlineRoom { bool ok = false, router = false; int port = 47600; std::string code, note; };   // ok: others can join with code; note: how, or why not
std::string online_secret(bool fresh = false);                           // the room's key ("" when the system gives no random numbers)
OnlineRoom online_check(const std::string &secret, const std::string &manual);        // asks the router; takes up to some seconds
OnlineRoom online_host_begin(const std::string &secret, const std::string &manual);   // the same, and the port stays open until online_host_end
void online_host_end();
bool online_join_parse(const std::string &input, std::string &host, int &port, std::string &secret);   // a code from an online room

// ---------- What is kept about the games beside their builds (shelf.cpp) ----------
struct PlayRecord { long long seconds = 0, last = 0; int starts = 0; bool favorite = false; };
PlayRecord play_record(const std::string &tid);
void play_favorite(const std::string &tid, bool on);
std::string play_time_text(long long seconds);   // "3 h 20 min"
std::string play_last_text(long long when);      // "yesterday"
void library_order(std::vector<Game> &v, const std::string &how);   // name, recent, played or ready; favorites first
std::string power_of(const std::string &tid);    // full, balanced or saver
void power_set(const std::string &prefix, const std::string &v);   // prefix: "<title ID>." or "" for every game
void shelf_play_env(const Game &g, std::vector<std::string> &env);
void shelf_play_begin(const Game &g); void shelf_play_tick(); void shelf_play_end();
struct PadButton { const char *id, *name, *is, *is_labels; };   // is: what it is on the Switch; is_labels: with Button layout on Labels
const std::vector<PadButton> &pad_buttons();
const std::vector<std::pair<std::string, std::string>> &pad_targets();
std::string turbo_of(const std::string &tid, const std::string &button); void turbo_set(const std::string &tid, const std::string &button, const std::string &v);   // "", "5", "8", "12" presses a second or "stay"
std::map<std::string, std::string> pad_map_of(const std::string &tid);
void pad_map_set(const std::string &tid, const std::string &from, const std::string &to);
std::string cheats_folder(const Game &g);        // the cheats of its mods that are on, put together for the engine; "": none
std::string cheats_text(const Game &g, const ModInfo &m);
struct Cheat { std::string name, key; int kind = 0; bool on = false; };   // kind 0: a cheat, 1: always on (a master code), 3: a heading
std::vector<Cheat> cheat_list(const Game &g);    // those for the player's version, of every mod that is on
void cheat_set(const Game &g, const std::vector<Cheat> &all);   // which are on, as the engine keeps it
bool cheats_barred(const Game &g);               // not used while Play online is on
struct CheatsGot { std::string state, why; int count = 0, builds = 0; std::vector<uint32_t> others; };   // state: ok, none or error
CheatsGot cheats_get(const Game &g);             // from the public collection, for this version of the game (a thread's: it may take a while)
extern const char *CHEATS_MOD;                   // the mod they are kept as
std::string shots_dir(const std::string &tid, const std::string &name);
std::vector<std::string> shots_of(const std::string &tid);
bool shot_load(const std::string &path, int most, Picture &out);
std::string log_newest(const std::string &tid);
std::string report_scrub(std::string s, const std::string &home_dir, const std::string &player);
std::string report_settings(const std::string &tid);
std::string report_make(const std::string &tid, const std::string &name, const std::string &settings, const std::string &player, std::string &why);
struct StorageInfo { uint64_t free = 0, total = 0, logs = 0, captures = 0; int nlogs = 0, ncaptures = 0; std::vector<std::pair<std::string, uint64_t>> builds; };
uint64_t disk_use(const std::string &path);
StorageInfo storage_read(const std::string &builds);
bool storage_drop_build(const std::string &builds, const std::string &tid, std::string &why);
uint64_t storage_drop_old_nups(const std::string &dir, const std::string &tid, const std::string &keep, const std::vector<std::string> &used, std::vector<std::string> &gone);
int storage_drop_logs(); bool storage_drop_captures();
void keep_awake(bool on);
// ---------- Best settings per game (best.cpp, launcher/data/best.tsv) ----------
struct BestInfo { struct Row { std::string key, name, now, best, value; bool differs; }; bool known = false; std::string seen; int differ = 0; std::vector<Row> rows; };
BestInfo best_info(const std::string &tid);
std::string best_fix(const std::string &tid, const std::string &key);
std::vector<std::string> best_env(const std::string &tid);
void best_use(const std::string &tid); bool best_can_undo(const std::string &tid); void best_undo(const std::string &tid);
void best_keep(const std::string &tid); int best_kept(const std::string &tid); void best_kept_use(const std::string &tid);
}  // namespace pn
