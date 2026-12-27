// Run the real ImGui navigation with generated files and controller events.
// Configure launcher with -DPNL_TEST_LAUNCHER=ON in a separate build directory.
#define main launcher_main
#include "../launcher/src/ui.cpp"
#undef main
#include <filesystem>
#include <stdexcept>

namespace fs = std::filesystem;
static void check(bool ok, const char *reason) {
    if (!ok) throw std::runtime_error(reason);
}

static void frame() {
    ImGui::NewFrame();
    ImGui::SetNextWindowPos({0,0});
    ImGui::SetNextWindowSize(ImGui::GetIO().DisplaySize);
    ImGui::Begin("main", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings);
    if (cur() == Screen::Browser) screen_browser();
    else if (cur() == Screen::Settings) screen_settings();
    else if (cur() == Screen::Best) screen_best();
    else if (cur() == Screen::Game) ;
    else screen_library();
    drawing_message = true;
    draw_message();
    drawing_message = false;
    ImGui::SetKeyOwner(ImGuiKey_GamepadFaceRight, ImGui::GetID("launcher shortcuts"));
    ImGui::End();
    ImGui::Render();
}

static void tap(ImGuiKey key) {
    ImGui::GetIO().AddKeyEvent(key, true);
    frame();
    ImGui::GetIO().AddKeyEvent(key, false);
    for (int i = 0; i < 4; ++i) frame();
}

static void test_browser(const std::string &folder) {
    for (int i = 0; i < 20; ++i) mkdirs(folder + "/" + std::to_string(i));
    ImGui::CreateContext();
    auto &io = ImGui::GetIO();
    io.IniFilename = nullptr;
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad;
    io.BackendFlags |= ImGuiBackendFlags_HasGamepad | ImGuiBackendFlags_RendererHasTextures;
    io.DisplaySize = {1920, 1080};
    F_REG = F_SEMI = F_DISP = io.Fonts->AddFontDefault();
    apply_style();
    go(Screen::Library);
    std::string selected;
    auto open = [&](bool dirs) {
        selected.clear();
        browse("Test", folder, dirs, {}, [&](const auto &path) { selected = path; });
        for (int i = 0; i < 5; ++i) frame();
    };
    auto down = [] { tap(ImGuiKey_GamepadDpadDown); };
    auto accept = [] { tap(ImGuiKey_GamepadFaceDown); };
    auto cancel = [] { tap(ImGuiKey_GamepadFaceRight); };
    open(true);
    down(); accept();
    check(B.cwd != folder, "did not enter folder");
    cancel();
    check(cur() == Screen::Library && selected.empty(), "Back must cancel at any depth");
    for (bool dirs : {true, false}) {
        open(dirs);
        for (int i = 0; i < 21; ++i) down();
        accept();
        check(cur() == Screen::Library, "footer unreachable");
        check(selected == (dirs ? folder : ""), "wrong footer action");
    }
    message("Test", std::string(1600, 'x'));
    for (int i = 0; i < 5; ++i) frame();
    accept();
    check(!g_message_open, "cannot activate OK");
    cancel();
    check(g_message_open, "Back closed the quit popup on its opening frame");
    cancel();
    check(!g_message_open, "cannot cancel quit");
    go(Screen::Settings);
    g_focus_first = true;
    for (int i = 0; i < 5; ++i) frame();
    for (int i = 0; i < 70; ++i) down();
    auto *window = GImGui->NavWindow;
    check(window && GImGui->NavId == window->GetID("about-text"), "About unreachable");
    check(window->ScrollMax.y - window->Scroll.y < 60, "About is clipped");
    accept();
    check(!g_message_open && cur() == Screen::Settings, "About should have no action");
    tap(ImGuiKey_GamepadDpadUp);
    check(GImGui->NavId == window->GetID("Quit Peanuts Native"), "cannot leave About");
    // the big covers: left and right turn them (never away to the strip over them), the ends meet, another order keeps the game, up reaches the strip, A opens
    static CatalogEntry ce; g_stack.clear(); go(Screen::Library); C.kv["library_view"] = "covers"; { std::lock_guard<std::mutex> l(LIB.mu); LIB.games.clear();
        for (int i = 0; i < 6; ++i) { Game g; g.tid = "010000000000000" + std::to_string(i); g.name = std::string(1, char('A' + i)); g.cat = &ce; g.state = i == 4 ? GameState::Ready : GameState::NeedsBuild; LIB.games.push_back(g); } }
    auto settle = [] { for (int i = 0; i < 5; ++i) frame(); }; auto at = [] { return g_cov_tid.empty() ? '?' : (char)('A' + (g_cov_tid.back() - '0')); }; auto left = [] { tap(ImGuiKey_GamepadDpadLeft); }; auto right = [] { tap(ImGuiKey_GamepadDpadRight); };
    g_focus_first = true; settle(); const ImGuiID cover = GImGui->NavId; check(at() == 'A' && cover, "covers: first"); right(); right(); check(at() == 'C' && GImGui->NavId == cover, "covers: right"); left(); left(); left(); check(at() == 'F' && GImGui->NavId == cover, "covers: the ends meet");
    left(); check(at() == 'E', "covers: E"); g_snd = Snd::None; sort_step(-1); settle(); check(at() == 'E' && g_cov_at == 0, "covers: the same game in another order"); check(g_snd == Snd::Select, "sound of a choice");
    tap(ImGuiKey_GamepadDpadUp); check(GImGui->NavId != cover, "covers: up reaches the strip"); right(); check(at() == 'E', "covers: the strip does not turn them"); tap(ImGuiKey_GamepadDpadDown); check(GImGui->NavId == cover, "covers: back down");
    accept(); check(cur() == Screen::Game && g_sel_tid.back() == '4', "covers: A opens");
    // Best settings: every row can be reached, Use these and back again
    C.kv[g_sel_tid + ".safe_gfx"] = "1"; go(Screen::Best); g_focus_first = true; settle(); check(best_info(g_sel_tid).differ == 1, "best: differs"); accept(); settle(); check(best_info(g_sel_tid).differ == 0 && cur() == Screen::Best, "best: used");
    accept(); settle(); check(C.get(g_sel_tid + ".safe_gfx") == "1", "best: put back"); for (int i = 0; i < 20; ++i) down(); window = GImGui->NavWindow; check(window && window->ScrollMax.y - window->Scroll.y < 90, "best: the end is reached");
    g_snd = Snd::None; cancel(); check(cur() == Screen::Game && g_snd == Snd::Back, "best: Back, with its sound");
    ImGui::DestroyContext();
}

int main() {
    char tmp[] = "/tmp/pnl-test-XXXXXX";
    check(mkdtemp(tmp) != nullptr, "mkdtemp");
    setenv("HOME", tmp, 1);
    test_browser(std::string(tmp) + "/picker");
    fs::remove_all(tmp);
    puts("Picker navigation, About and quit confirmation passed");
}
