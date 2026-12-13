// The real library scan over generated files: a finished build stays listed (and playable) when its original dump is gone.
// Configure launcher with -DPNL_TEST_LIBRARY=ON in a separate build directory, then run ctest.
#define main launcher_main
#include "../launcher/src/ui.cpp"
#undef main
#include <cstdio>
#include <filesystem>
#include <stdexcept>
#include <unistd.h>

namespace fs = std::filesystem;
static void check(bool ok, const char *reason) {
    if (!ok) throw std::runtime_error(reason);
}

static void test_installed(const std::string &base) {
    const std::string tid = "0100000000000001", builds = base + "/builds", title = builds + "/" + tid;
    C.kv["games_dir"] = base + "/empty";
    C.kv["builds_dir"] = builds;
    P.cache = base + "/cache";
    P.data = base + "/data";
    P.engine_version = "current";
    CAT.by_tid[tid] = {tid, "Test", {{"1.1", 65536}}, false};
    mkdirs(P.cache); mkdirs(P.data); mkdirs(C.get("games_dir"));
    const auto pack = title + "/" + tid + "-work/android-pack";
    mkdirs(pack);
    write_file(title + "/test.nup", "fixture");
    write_file(pack + "/pack.tsv", "title_id\t" + tid + "\nversion\t65536\nromfs\ttest.nup:base/romfs\n");
    auto scan = [] {
        LIB.rescan();
        for (int i = 0; i < 500 && LIB.scanning; ++i) usleep(10000);
        check(!LIB.scanning, "scan timed out");
        return LIB.snapshot();
    };
    check(scan().empty(), "unfinished package listed");
    write_file(title + "/.pnl-built", "previous 65536\n");
    auto games = scan();
    check(games.size() == 1 && games[0].is_nup && games[0].version == 65536 &&
          games[0].state == GameState::NeedsRebuild && games[0].base == title + "/test.nup",
          "older package missing from library");
    write_file(title + "/.pnl-built", "current 65536\n");
    check(scan().at(0).state == GameState::Ready, "current package not ready");
    fs::remove(title + "/test.nup");
    check(scan().empty(), "missing package listed");
}

int main() {
    char tmp[] = "/tmp/pnl-library-XXXXXX";
    check(mkdtemp(tmp) != nullptr, "mkdtemp");
    setenv("HOME", tmp, 1);
    try { test_installed(tmp); }
    catch (const std::exception &e) { std::fprintf(stderr, "FAIL: %s\n", e.what()); fs::remove_all(tmp); return 1; }
    fs::remove_all(tmp);
    std::puts("library: ok");
    return 0;
}
