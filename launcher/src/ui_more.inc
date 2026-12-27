// Pages of the launcher (part of ui.cpp, which includes this file): find a game, shelves, a game's DLC, the look over the files before a build, where a build is kept,
// the launch screen and the game page on the Thor's bottom screen. SPDX-License-Identifier: GPL-3.0-or-later

static void dim_text(const std::string &t, ImU32 col, float size = 21) { ImGui::PushFont(F_REG, px(size)); ImGui::PushStyleColor(ImGuiCol_Text, v4(col)); ImGui::TextWrapped("%s", t.c_str()); ImGui::PopStyleColor(); ImGui::PopFont(); }
static void check_mark(ImDrawList *dl, ImVec2 c, float r, ImU32 col) { ImVec2 p[3] = {ImVec2(c.x - r * 0.62f, c.y + r * 0.02f), ImVec2(c.x - r * 0.16f, c.y + r * 0.46f), ImVec2(c.x + r * 0.64f, c.y - r * 0.44f)}; dl->AddPolyline(p, 3, col, 0, std::max(2.f, r * 0.24f)); }
// A row to choose: its name, a line under it, a count or a tick at the end
static bool pick_row(const char *id, const std::string &label, const std::string &sub, const std::string &right, bool on, float w, ImU32 rc = 0, const Game *g = nullptr) {
    ImGui::PushID(id); ImVec2 p = ImGui::GetCursorScreenPos(); const float h = px(sub.empty() ? 72 : 92), x0 = g ? px(100) : px(24); bool pressed = nav_button("pick", ImVec2(w, h)); const bool hov = lit(); ImDrawList *dl = ImGui::GetWindowDrawList();
    if (ImGui::IsItemVisible() || hov) {
        row_bg(dl, p, ImVec2(p.x + w, p.y + h), hov); if (g) draw_cover(dl, *g, ImVec2(p.x + px(12), p.y + px(10)), ImVec2(p.x + px(12) + h - px(20), p.y + h - px(10)), px(12));
        float rx = p.x + w - px(24); if (on) { ImVec2 c(rx - px(16), p.y + h / 2); dl->AddCircleFilled(c, px(17), alpha(C_ACCENT, 0.9f), 32); check_mark(dl, c, px(15), C_ON_FILL); rx -= px(52); }
        if (!right.empty()) { ImVec2 ts = text_size(F_SEMI, 21, right.c_str()); text_at(dl, F_SEMI, 21, ImVec2(rx - ts.x, p.y + (h - ts.y) / 2), rc ? rc : hov ? C_TEXT : C_ACCENT_SOFT, right.c_str()); rx -= ts.x + px(18); }
        dl->PushClipRect(p, ImVec2(rx, p.y + h), true); ImVec2 ls = text_size(F_SEMI, 25, label.c_str()); text_at(dl, F_SEMI, 25, ImVec2(p.x + x0, sub.empty() ? p.y + (h - ls.y) / 2 : p.y + px(13)), C_TEXT, label.c_str());
        if (!sub.empty()) text_at(dl, F_REG, 20, ImVec2(p.x + x0, p.y + px(51)), C_DIM, sub.c_str()); dl->PopClipRect();
    }
    ImGui::PopID(); return pressed;
}

// ---------- letters to press: a keyboard for the controller and touch (a real one works too) ----------
static bool letters(std::string &t, size_t most, float w, const char *done) {
    static const char *const rows[] = {"1234567890", "qwertyuiop", "asdfghjkl", "zxcvbnm"}; const float gap = px(10), kw = (w - 9 * gap) / 10, kh = px(74); ImVec2 o = ImGui::GetCursorPos(); bool fin = false;
    auto put = [&](char c) { if (t.size() < most && !(c == ' ' && (t.empty() || t.back() == ' '))) t += c; }; auto del = [&] { while (!t.empty()) { unsigned char c = (unsigned char)t.back(); t.pop_back(); if ((c & 0xC0) != 0x80) break; } };
    auto key = [&](const char *id, const std::string &s, ImVec2 at, float kwid, bool primary = false) {
        ImGui::SetCursorPos(at); ImGui::PushID(id); bool r = nav_button("k", ImVec2(kwid, kh)); const bool on = lit(); ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax(); ImDrawList *dl = ImGui::GetWindowDrawList();
        if (primary) { grad_rect(dl, a, b, px(16), on ? 1.f : 0.8f); if (on) dl->AddRect(a, b, IM_COL32_WHITE, px(16), 0, px(3)); } else { glass(dl, a, b, px(16), on ? C_CARD_HI : C_CARD); if (on) ring(dl, a, b, px(16), px(3)); }
        ImVec2 ts = text_size(F_SEMI, 27, s.c_str()); text_at(dl, F_SEMI, 27, ImVec2((a.x + b.x - ts.x) / 2, (a.y + b.y - ts.y) / 2), primary ? C_ON_FILL : C_TEXT, s.c_str()); ImGui::PopID(); return r; };
    float y = o.y; for (int r = 0; r < 4; r++, y += kh + gap) { const int n = (int)strlen(rows[r]); float x = o.x + (w - n * kw - (n - 1) * gap) / 2; for (int i = 0; i < n; i++, x += kw + gap) { char id[2] = {rows[r][i], 0}; if (key(id, std::string(1, (char)toupper(rows[r][i])), ImVec2(x, y), kw)) put(rows[r][i]); if (r == 1 && i == 4) focus_here(); } }
    const float q = (w - 3 * gap) / 10; if (key("space", "Space", ImVec2(o.x, y), q * 4)) put(' '); if (key("del", "Delete", ImVec2(o.x + q * 4 + gap, y), q * 2)) del(); if (key("clr", "Clear", ImVec2(o.x + q * 6 + 2 * gap, y), q * 2)) t.clear(); if (key("done", done, ImVec2(o.x + q * 8 + 3 * gap, y), q * 2, true)) fin = true;
    if (!g_message_open) { for (int i = 0; i < 26; i++) if (ImGui::IsKeyPressed((ImGuiKey)(ImGuiKey_A + i))) put((char)('a' + i)); for (int i = 0; i < 10; i++) if (ImGui::IsKeyPressed((ImGuiKey)(ImGuiKey_0 + i))) put((char)('0' + i));
        if (ImGui::IsKeyPressed(ImGuiKey_Backspace) || pad_pressed(ImGuiKey_GamepadFaceLeft)) del(); if (pad_pressed(ImGuiKey_GamepadFaceUp)) put(' '); }
    return fin;
}
static void letter_box(ImVec2 a, float w, const std::string &t, const char *hint) {
    ImDrawList *dl = ImGui::GetWindowDrawList(); ImVec2 b(a.x + w, a.y + px(84)); glass(dl, a, b, px(22), C_CARD); dl->AddRect(a, b, alpha(C_ACCENT, 0.6f), px(22), 0, px(2)); ImVec2 ts = text_size(F_SEMI, 34, t.empty() ? hint : t.c_str());
    dl->PushClipRect(a, b, true); const float x = std::min(a.x + px(28), b.x - px(40) - ts.x); text_at(dl, F_SEMI, 34, ImVec2(t.empty() ? a.x + px(28) : x, a.y + px(42) - ts.y / 2), t.empty() ? C_FAINT : C_TEXT, t.empty() ? hint : t.c_str());
    if (std::fmod(ImGui::GetTime(), 1.1) < 0.65) { float cx = (t.empty() ? a.x + px(24) : x + ts.x + px(t.back() == ' ' ? 14 : 5)); dl->AddRectFilled(ImVec2(cx, a.y + px(22)), ImVec2(cx + px(3), b.y - px(22)), C_ACCENT_SOFT); } dl->PopClipRect();
}
static std::string g_shelf_new; static std::string g_shelf_for;   // the name being typed, and the game that goes on the new shelf at once
static void find_open() { g_find.clear(); go(Screen::Find); g_focus_first = true; }
static void screen_find() {
    topbar("Find a game"); ImVec2 ds = ImGui::GetIO().DisplaySize, o = ImGui::GetWindowPos(); const float m = px(56), w = std::min(px(900), (ds.x - 2 * m) * 0.52f), x1 = m + w + px(48);
    std::string shown = g_find; if (!shown.empty()) shown[0] = (char)toupper((unsigned char)shown[0]); letter_box(ImVec2(o.x + m, o.y + px(140)), w, shown, "Type part of a name");
    ImGui::SetCursorPos(ImVec2(m - px(8), px(252))); ImGui::BeginChild("keys", ImVec2(w + px(16), px(440)), ImGuiChildFlags_NavFlattened, ImGuiWindowFlags_NoBackground); ImGui::SetCursorPos(ImVec2(px(8), px(8))); const bool fin = letters(g_find, 40, w, "List"); ImGui::EndChild();
    auto games = LIB.snapshot(); library_order(games, C.get("library_sort", "name")); std::vector<const Game *> v; if (!g_find.empty()) for (auto &g : games) if (library_shows(g, "", g_find)) v.push_back(&g);
    std::string head = g_find.empty() ? std::to_string(games.size()) + " games to look through" : v.empty() ? "No game has that in its name" : std::to_string(v.size()) + (v.size() == 1 ? " game" : " games"); text_at(ImGui::GetWindowDrawList(), F_SEMI, 24, ImVec2(o.x + x1, o.y + px(150)), C_ACCENT_SOFT, head.c_str());
    ImGui::SetCursorPos(ImVec2(x1 - px(8), px(196))); ImGui::BeginChild("found", ImVec2(ds.x - x1 - m + px(16), ds.y - px(196) - px(96)), ImGuiChildFlags_NavFlattened, ImGuiWindowFlags_NoBackground); const float rw = ds.x - x1 - m - px(14);
    ImGui::SetCursorPos(ImVec2(px(8), px(6))); for (auto *g : v) { ImU32 fg, bg; std::string st = state_text(*g, fg, bg); ImGui::SetCursorPosX(px(8)); bool p = pick_row(g->tid.c_str(), g->name, st + (game_hidden(g->tid) ? " · hidden from the list" : ""), "", false, rw, 0, g); if (ImGui::IsItemFocused()) tone_at(*g); if (p) { g_sel_tid = g->tid; go(Screen::Game); g_focus_first = true; } }
    ImGui::EndChild();
    if (fin) { back(); } if (back_pressed()) { g_find.clear(); back(); } hints({{"A", "Press"}, {"X", "Delete"}, {"Y", "Space"}, {"B", "Back"}});
}
static void screen_shelf_name() {
    topbar("New shelf"); ImVec2 ds = ImGui::GetIO().DisplaySize, o = ImGui::GetWindowPos(); const float w = std::min(px(900), ds.x - px(112)), x = (ds.x - w) / 2; std::string shown = g_shelf_new; if (!shown.empty()) shown[0] = (char)toupper((unsigned char)shown[0]);
    letter_box(ImVec2(o.x + x, o.y + px(180)), w, shown, "Name the shelf"); ImGui::SetCursorPos(ImVec2(x - px(8), px(300))); ImGui::BeginChild("keys", ImVec2(w + px(16), px(440)), 0, ImGuiWindowFlags_NoBackground); ImGui::SetCursorPos(ImVec2(px(8), px(8))); const bool fin = letters(g_shelf_new, 30, w, "Make it"); ImGui::EndChild();
    if (fin) { if (shown = trim(shown); shelf_add(shown)) { if (!g_shelf_for.empty()) shelf_put(shown, g_shelf_for, true); g_snd = Snd::On; back(); } else message("Not made", shown.empty() ? "Give the shelf a name first." : "There is a shelf called " + shown + " already."); }
    if (back_pressed()) back(); hints({{"A", "Press"}, {"X", "Delete"}, {"Y", "Space"}, {"B", "Back"}});
}
static void shelf_new_open(const std::string &tid) { g_shelf_new.clear(); g_shelf_for = tid; go(Screen::ShelfName); g_focus_first = true; }
static void screen_show() {   // which games the list shows
    topbar("Show"); const float w = page_begin("show"); const auto games = LIB.snapshot(); const std::string now = C.get("library_show", "all"); int nh = 0; for (auto &g : games) nh += game_hidden(g.tid);
    auto row = [&](const std::string &id, const std::string &label, const std::string &sub) { int n = 0; for (auto &g : games) n += library_shows(g, id == "all" ? "" : id, ""); const bool p = pick_row(id.c_str(), label, sub, std::to_string(n), now == id, w); if (now == id) focus_here();
        if (id.rfind("shelf:", 0) == 0 && ImGui::IsItemFocused() && pad_pressed(ImGuiKey_GamepadFaceLeft)) confirm("Take this shelf away?", label + "\n\nThe games on it stay in your list.", "Take it away", [label, id] { shelf_remove(label); if (C.get("library_show", "all") == id) C.set("library_show", "all"); });
        if (p) { C.set("library_show", id); g_find.clear(); back(); } };
    section("Games", true); row("all", "All games", ""); row("ready", "Ready to play", ""); row("build", "Not built yet", ""); row("favorites", "Favorites", ""); row("updates", "Newer update out", ""); row("dlc", "New DLC to build", "");
    section("Your shelves"); { std::vector<std::string> names; for (auto &s : shelves()) names.push_back(s.name); for (auto &n : names) row("shelf:" + n, n, ""); }
    if (pick_row("new", "+  New shelf", "Put games on it from their own page: Shelves", "", false, w)) shelf_new_open("");
    if (nh) { section("Out of sight"); row("hidden", "Hidden games", "Show one again from its own page: Shelves"); }
    ImGui::Dummy(ImVec2(0, px(30))); ImGui::EndChild(); if (back_pressed()) back(); hints({{"A", "Show"}, {"X", "Take a shelf away"}, {"B", "Back"}});
}
static void screen_game_shelves() {
    Game g; if (!find_game(g_sel_tid, g)) { back(); return; } topbar(("Shelves · " + g.name).c_str()); tone_at(g); const float w = page_begin("gshelves"); section("Shelves", true);
    std::vector<std::pair<std::string, bool>> v; for (auto &s : shelves()) v.push_back({s.name, s.games.count(g.tid) > 0});
    for (auto &s : v) { if (toggle_row(s.first.c_str(), nullptr, s.second, w)) shelf_put(s.first, g.tid, !s.second); focus_here(); }
    if (pick_row("new", "+  New shelf", "This game goes on it at once", "", false, w)) shelf_new_open(g.tid);
    focus_here(); section("Games list"); const bool hid = game_hidden(g.tid); if (toggle_row("Hide this game", "It leaves the list. Find it again with Find, or under Show, Hidden games", hid, w)) game_hide(g.tid, !hid);
    ImGui::Dummy(ImVec2(0, px(30))); ImGui::EndChild(); if (back_pressed()) back(); hints({{"A", "Change"}, {"B", "Back"}});
}

// ---------- a game's DLC ----------
static void screen_dlc() {
    Game g; if (!find_game(g_sel_tid, g)) { back(); return; } topbar(("DLC · " + g.name).c_str()); tone_at(g);
    static std::vector<DlcItem> v; static std::string of; static long gen = -1; if (of != g.tid || gen != (long)LIB.generation) { of = g.tid; gen = (long)LIB.generation; v = dlc_items(g); }
    int in = 0, neu = 0, bad = 0; for (auto &d : v) { if (d.state == DlcState::In || d.state == DlcState::OnlyBuild) in++; else if (d.state == DlcState::NotBuilt || d.state == DlcState::Newer) neu++; else bad++; }
    const float w = page_begin("dlc"); if (const char *sy = getenv("PNL_DEMO_SCROLL")) ImGui::SetScrollY(px((float)atof(sy))); ImDrawList *dl = ImGui::GetWindowDrawList(); const bool built = !g.pack_dir.empty();
    { ImVec2 p = ImGui::GetCursorScreenPos(); const float h = px(132), cw = w / 3; glass(dl, p, ImVec2(p.x + w, p.y + h), px(24), C_CARD); const std::pair<int, std::string> c[] = {{in, "in your build"}, {neu, built ? "to build" : "for the first build"}, {bad, "damaged"}}; const ImU32 col[] = {C_OK, C_ACCENT_SOFT, bad ? C_ERR : C_DIM};
      for (int i = 0; i < 3; i++) { std::string n = std::to_string(c[i].first); ImVec2 a = text_size(F_DISP, 46, n.c_str()), b = text_size(F_REG, 21, c[i].second.c_str()); float x = p.x + cw * i + cw / 2; text_at(dl, F_DISP, 46, ImVec2(x - a.x / 2, p.y + px(18)), col[i], n.c_str()); text_at(dl, F_REG, 21, ImVec2(x - b.x / 2, p.y + px(82)), C_DIM, c[i].second.c_str()); if (i) dl->AddLine(ImVec2(p.x + cw * i, p.y + px(28)), ImVec2(p.x + cw * i, p.y + h - px(28)), C_EDGE); } ImGui::Dummy(ImVec2(w, h)); }
    if (neu && built && !(g_job && g_job->running)) { if (big_button(neu == 1 ? "Build again to put it in" : "Build again to put them in", px(520), true)) { check_open(g, false); } focus_here(); }
    ImGui::Dummy(ImVec2(0, px(6)));
    for (auto &d : v) {
        const bool err = d.state == DlcState::Damaged || d.state == DlcState::Unreadable; std::string r = d.state == DlcState::In || d.state == DlcState::OnlyBuild ? "In your build" : d.state == DlcState::Newer ? "Newer version" : d.state == DlcState::NotBuilt ? (built ? "Not built yet" : "Goes in") : "Damaged";
        std::string sub = d.title + (d.version ? " · v" + std::to_string(d.version) : "") + (d.size ? " · " + human_size(d.size) : d.state == DlcState::OnlyBuild && !g.is_nup ? " · its file is not in your folder now" : "");
        if (pick_row((d.title + d.path).c_str(), d.name, sub, r, false, w, err ? C_ERR : r == "In your build" ? C_OK : C_ACCENT_SOFT))
            message(d.name, (d.state == DlcState::Damaged ? "This file did not match its own checksum when the game was built, so the game would not be able to read it. Copy it to the handheld again, or dump it again, then build again.\n\n" : d.state == DlcState::Unreadable ? "This file could not be read at all: it is cut off or damaged, or your keys do not fit it. Copy it to the handheld again, then rescan.\n\n" : "") + (d.path.empty() ? d.title : d.path));
        focus_here();
    }
    if (v.empty()) dim_text("No DLC for this game in your games folder, or your updates & DLC folder (Settings).", C_DIM, 24);
    ImGui::Dummy(ImVec2(0, px(30))); ImGui::EndChild(); if (back_pressed()) back(); hints({{"A", "Details"}, {"B", "Back"}});
}

// ---------- before a build ----------
static std::shared_ptr<BuildCheck> g_chk; static std::vector<DlcItem> g_chk_dlc; static bool g_chk_force = false; static std::string g_chk_tid;
static void check_open(const Game &g, bool force) {
    if (moving(g.tid)) return; if (g_job && g_job->running) { message("Not now", "Peanuts Native is still busy (" + g_job->title + "). Build when that is done."); return; }
    if (g_chk) g_chk->stop = true; g_chk = std::make_shared<BuildCheck>(); g_chk_dlc = dlc_items(g); g_chk_force = force; g_chk_tid = g.tid; auto c = g_chk; std::thread([g, c] { build_check(g, *c); }).detach(); go(Screen::Check); g_focus_first = true;
}
static void screen_check() {
    Game g; if (!find_game(g_chk_tid, g) || !g_chk) { back(); return; } topbar("Before the build"); tone_at(g); ImDrawList *dl; bool ready, again; int done, total; uint64_t need, fr; std::vector<BuildCheck::Bad> bad;
    { std::lock_guard<std::mutex> l(g_chk->mu); ready = g_chk->ready; again = g_chk->again; done = g_chk->done; total = g_chk->total; need = g_chk->need; fr = g_chk->free; bad = g_chk->bad; }
    const float w = page_begin("check"); dl = ImGui::GetWindowDrawList(); const bool tight = total && need > fr;
    { ImVec2 p = ImGui::GetCursorScreenPos(); const float h = px(128); draw_cover(dl, g, p, ImVec2(p.x + h, p.y + h), px(20)); text_at(dl, F_DISP, 40, ImVec2(p.x + h + px(28), p.y + px(18)), C_TEXT, g.name.c_str()); std::string s = "Builds with your " + version_label(g, g.version) + " · kept in " + dirname_of(g.build_dir); text_at(dl, F_REG, 22, ImVec2(p.x + h + px(28), p.y + px(76)), C_DIM, s.c_str()); ImGui::Dummy(ImVec2(w, h + px(6))); }
    { ImVec2 p = ImGui::GetCursorScreenPos(); const float h = px(136); glass(dl, p, ImVec2(p.x + w, p.y + h), px(24), C_CARD); std::string a = !total ? "Counting…" : "Needs about " + human_size(need), b = total ? human_size(fr) + " free" : ""; text_at(dl, F_SEMI, 28, ImVec2(p.x + px(28), p.y + px(22)), tight ? C_ERR : C_TEXT, a.c_str()); ImVec2 ts = text_size(F_REG, 24, b.c_str()); text_at(dl, F_REG, 24, ImVec2(p.x + w - px(28) - ts.x, p.y + px(25)), C_DIM, b.c_str());
      const float x0 = p.x + px(28), x1 = p.x + w - px(28), y = p.y + px(84), k = fr ? (float)std::min(1.0, (double)need / (double)fr) : 1.f; dl->AddRectFilled(ImVec2(x0, y), ImVec2(x1, y + px(18)), alpha(C_FAINT, 0.35f), px(9)); if (total) { const float xe = x0 + std::max(px(18), (x1 - x0) * k); if (tight) dl->AddRectFilled(ImVec2(x0, y), ImVec2(xe, y + px(18)), C_ERR, px(9)); else grad_rect(dl, ImVec2(x0, y), ImVec2(xe, y + px(18)), px(9)); } ImGui::Dummy(ImVec2(w, h)); }
    if (tight) dim_text("That is more than is free there. Delete a build or old files (Settings, Storage), or move a build to another drive.", C_WARN); else if (again) dim_text("The game's files are in place from the last build, so this one only makes its code and shaders.", C_DIM);
    ImGui::PushID("go"); if (big_button(tight ? "Build anyway" : "Build now", px(420), true)) { ImGui::PopID(); g_chk->stop = true; const bool f = g_chk_force; g_stack.pop_back(); start_build(g, f); return; } ImGui::PopID(); focus_here();
    ImGui::SameLine(); if (big_button("Not now", px(240))) { g_chk->stop = true; back(); ImGui::EndChild(); return; }
    section("Your files");
    { std::string t = !total ? "Looking at your files…" : !ready ? "Looking at your files…  " + std::to_string(done) + " of " + std::to_string(total) : bad.empty() ? (total == 1 ? "Your file looks whole" : "All " + std::to_string(total) + " files look whole") : std::to_string(bad.size()) + (bad.size() == 1 ? " file needs a look" : " files need a look");
      ImVec2 p = ImGui::GetCursorScreenPos(); ImU32 c = !ready ? C_ACCENT_SOFT : bad.empty() ? C_OK : C_ERR; ImVec2 q(p.x + px(16), p.y + px(17)); if (ready && bad.empty()) { dl->AddCircleFilled(q, px(16), alpha(c, 0.2f), 32); check_mark(dl, q, px(14), c); } else dl->AddCircleFilled(q, px(6), c); text_at(dl, F_SEMI, 25, ImVec2(p.x + px(46), p.y + px(2)), c, t.c_str()); ImGui::Dummy(ImVec2(w, px(38))); }
    for (auto &b : bad) if (std::string why = b.why; why[0] = (char)toupper((unsigned char)why[0]), pick_row(b.path.c_str(), b.name, why, access(b.path.c_str(), F_OK) ? "Missing" : b.sure ? "Damaged" : "Maybe", false, w, b.sure ? C_ERR : C_WARN)) message(b.name, "This file " + (b.why.rfind("it ", 0) == 0 ? b.why.substr(3) : "has a problem: " + b.why) + ".\n\nCopy it to the handheld again, then rescan.\n\n" + b.path);
    if (!bad.empty()) dim_text("A damaged DLC would be missing in the game until it is copied again; the rest of the build works without it. A damaged base game or update stops the build.", C_DIM);
    if (!g_chk_dlc.empty()) { std::vector<const DlcItem *> neu; int in = 0; for (auto &d : g_chk_dlc) { if (d.state == DlcState::NotBuilt || d.state == DlcState::Newer) neu.push_back(&d); else if (d.state == DlcState::In) in++; }
        section(("DLC: " + std::to_string(neu.size() + in) + (neu.size() + in == 1 ? " goes in" : " go in")).c_str()); if (in) dim_text(std::to_string(in) + " already in your last build" + (neu.empty() ? "" : ", " + std::to_string(neu.size()) + " new:"), C_DIM, 23);
        for (auto *d : neu) if (pick_row(d->title.c_str(), d->name, "", human_size(d->size), false, w)) message(d->name, d->path); }
    ImGui::Dummy(ImVec2(0, px(30))); ImGui::EndChild(); if (back_pressed()) { g_chk->stop = true; back(); } hints({{"A", "Select"}, {"B", "Back"}});
}

// ---------- Game settings > Delete: the build and the player's own files, each by itself ----------
static void build_delete_ask(const Game &g, bool again, uint64_t size) {
    const std::string root = dirname_of(g.build_dir), left = steam_has(g) ? "\n\nIts Steam shortcut stays until you remove it in Steam." : "";
    confirm("Delete this build?", g.name + (size ? " · " + human_size(size) : "") + "\n\nYour saves, settings, mods and your own game files stay." + (again ? " To play it again, build it again from its page." : "\n\nIts game file is not in your games folder now: you can only build it again once you put it back.") + left, "Delete the build", [tid = g.tid, root, name = g.name, size] {
        const std::string s = size ? ": " + human_size(size) + " free again." : "."; storage_run([root, tid, name, s] { std::string why; return storage_drop_build(root, tid, why) ? "Deleted the build of " + name + s : "The build of " + name + " was not deleted. " + why; }); if (cur() == Screen::Place) back(); });
}
static void delete_rows(const Game &g, float w) {
    static std::string at; static Uint64 when = 0; static OwnFiles own; static int gen = -1;
    if (at != g.tid || gen != LIB.generation || SDL_GetTicks() - when > 5000) { at = g.tid; gen = LIB.generation; when = SDL_GetTicks(); own = own_files(g, LIB.snapshot()); }
    if (g_sto_state == 0) storage_run();
    uint64_t size = 0; { std::lock_guard<std::mutex> l(g_sto_mu); for (auto &b : g_sto.builds) if (b.first == g.tid) size = b.second; }
    const bool busy = (g_job && g_job->running) || !queue_state(g.tid).empty(), counting = g_sto_state != 2, built = is_dir(g.build_dir), nup_only = g.is_nup && own.paths.empty();
    auto can = [busy, counting] { if (busy) message("Not now", "Something is being built or moved. Try again when that is done."); else if (counting) message("One moment", "Storage is still being counted."); return !busy && !counting; };
    section("Delete");
    link_row("Delete the build", !built ? "This game has no build" : (size ? human_size(size) + " · " : std::string()) + "The game as Peanuts Native made it. Your own game files stay", w, [&] {
        if (!built) message("Nothing to delete", "This game has no build."); else if (can()) build_delete_ask(g, !g.base.empty() && !nup_only && access(g.base.c_str(), R_OK) == 0, size); });
    const size_t n = own.paths.size(); const std::string files = std::to_string(n) + (n == 1 ? " file" : " files");
    link_row("Delete the game files", n ? files + " · " + human_size(own.size) + " · The .nsp, .xci or .nup with its updates and DLC. The build stays" : own.shared.empty() ? "None in your games folder" : "Its file holds other games too", w, [&] {
        std::string sh; for (auto &p : own.shared) sh += "\n" + basename_of(p);
        if (!n) { message("Nothing to delete", own.shared.empty() ? "This game has no files in your games folder or your updates & DLC folder." : "This file holds other games too, so it is not deleted from here:\n" + sh); return; }
        if (!can()) return;
        std::string list; for (size_t i = 0; i < n && i < 12; i++) list += "\n" + own.paths[i]; if (n > 12) list += "\n… and " + std::to_string(n - 12) + " more";
        const std::string then = own.played ? "The build plays straight from these files: WITHOUT THEM THE GAME DOES NOT START ANY MORE." : !g.pack_dir.empty() ? "The game still plays: its build has a copy of its own. You can only build it again once you put the files back." : "This game is not built: it leaves your library.";
        confirm("Delete the game files?", g.name + " · " + files + " · " + human_size(own.size) + "\n\n" + then + "\n\nYour saves stay. The files are deleted for good, there is no recycle bin:\n" + list + (sh.empty() ? "" : "\n\nThese hold other games too and stay:" + sh), "Delete the files", [paths = own.paths, name = g.name, s = human_size(own.size)] {
            storage_run([paths, name, s] { std::string why; const int k = own_files_drop(paths, why); return k == (int)paths.size() ? "Deleted the game files of " + name + ": " + s + " free again." : "Deleted " + std::to_string(k) + " of " + std::to_string(paths.size()) + " files of " + name + ". Not deleted:" + why; }); at.clear(); }); });
}

// ---------- where a build is kept ----------
static std::string g_place_tid;
static void place_open(const std::string &tid) { g_place_tid = tid; if (g_sto_state == 0) storage_run(); go(Screen::Place); g_focus_first = true; }
static void screen_place() {
    const std::string tid = g_place_tid; Game g; bool listed = find_game(tid, g); static std::string at; static Uint64 when = 0; static std::vector<BuildPlace> places; if (at != tid || SDL_GetTicks() - when > 3000) { at = tid; when = SDL_GetTicks(); places = build_places(); }
    if (!listed) { g.tid = tid; g.cat = CAT.find(tid); g.name = g.cat ? g.cat->name : tid; g.build_dir = build_root_of(tid) + "/" + tid; }
    topbar("Move or delete a build"); tone_at(g); const float w = page_begin("place"); ImDrawList *dl = ImGui::GetWindowDrawList(); uint64_t size = 0; { std::lock_guard<std::mutex> l(g_sto_mu); for (auto &b : g_sto.builds) if (b.first == tid) size = b.second; }
    const bool counting = g_sto_state != 2, busy = (g_job && g_job->running) || !queue_state(tid).empty(); const std::string root = dirname_of(g.build_dir);
    { ImVec2 p = ImGui::GetCursorScreenPos(); const float h = px(150); draw_cover(dl, g, p, ImVec2(p.x + h, p.y + h), px(22)); text_at(dl, F_DISP, 42, ImVec2(p.x + h + px(30), p.y + px(24)), C_TEXT, g.name.c_str()); std::string s = counting ? "Counting its size…" : human_size(size) + (listed ? "" : " · not in your games list"); text_at(dl, F_REG, 24, ImVec2(p.x + h + px(30), p.y + px(86)), C_DIM, s.c_str()); ImGui::Dummy(ImVec2(w, h)); }
    section("Kept on");
    for (auto &p : places) {
        const bool here = p.path == root; if (pick_row(p.path.c_str(), p.name, p.path, here ? "Here now" : human_size(p.free) + " free", here, w)) {
            if (here) message("It is here now", p.path); else if (busy) message("Not now", "Something is being built or moved. Try again when that is done."); else if (counting) message("One moment", "The build is still being counted.");
            else confirm("Move this build?", g.name + (size ? " · " + human_size(size) : "") + "\n\nTo: " + p.name + "\n" + p.path + "\n\nThe copy is read back and compared before the old one goes. Saves, settings, mods and screenshots stay where they are.", "Move it", [g, p] {
                g_move_tid = g.tid; g_sto_state = 0; g_job = build_move(g, p.path); g_job_tid.clear(); go(Screen::Build); g_focus_first = true; });
        }
        focus_here();
    }
    dim_text("A card is slower than the handheld's own storage: games load a little longer from it.", C_DIM);
    section("Or"); const bool again = listed && !g.base.empty() && access(g.base.c_str(), R_OK) == 0;
    if (big_button("Delete this build", px(420), false, !counting && !busy)) build_delete_ask(g, again, size);
    ImGui::Dummy(ImVec2(0, px(30))); ImGui::EndChild(); if (back_pressed()) back(); hints({{"A", "Select"}, {"B", "Back"}});
}

// ---------- the launch screen: shown as a game starts, and drawn into the game's own window by peanuts-run (runtime/src/pnl_splash.c) until the game draws ----------
static const float LP_X0 = 0.36f, LP_X1 = 0.64f, LP_Y = 0.872f, LP_H = 0.0075f;   // the bar, in parts of the picture (pnl_splash.c moves a light along it)
static void launch_page(ImDrawList *dl, ImVec2 ds, const Game &g) {
    dl->AddRectFilled(ImVec2(0, 0), ds, C_BG | 0xFF000000); if (g_sky) { const float k = std::max(ds.x / 1920, ds.y / 1080); ImVec2 h(960 * k, 540 * k); dl->AddImage((ImTextureID)(intptr_t)g_sky, ImVec2(ds.x / 2 - h.x, ds.y / 2 - h.y), ImVec2(ds.x / 2 + h.x, ds.y / 2 + h.y)); }
    texture(g.icon_path); Mood md = g_mood.count(g.icon_path) ? g_mood[g.icon_path] : Mood(); if (md.blur) dl->AddImage((ImTextureID)(intptr_t)md.blur, ImVec2(0, ds.y / 2 - ds.x / 2), ImVec2(ds.x, ds.y / 2 + ds.x / 2), ImVec2(0, 0), ImVec2(1, 1), alpha(IM_COL32_WHITE, 0.42f));
    dl->AddRectFilledMultiColor(ImVec2(0, 0), ds, IM_COL32(0, 0, 0, 30), IM_COL32(0, 0, 0, 30), IM_COL32(0, 0, 0, 170), IM_COL32(0, 0, 0, 170));
    const float side = ds.y * 0.46f; ImVec2 a(ds.x / 2 - side / 2, ds.y * 0.13f), b(a.x + side, a.y + side); glow(dl, a, b, px(34), md.tint ? md.tint : C_ACCENT, px(90), 0.5f); draw_cover(dl, g, a, b, px(34)); dl->AddRect(a, b, IM_COL32(255, 255, 255, 60), px(34), 0, px(2));
    float fs = 54; ImVec2 ts = text_size(F_DISP, fs, g.name.c_str()); if (ts.x > ds.x - px(160)) { fs = std::max(24.f, fs * (ds.x - px(160)) / ts.x); ts = text_size(F_DISP, fs, g.name.c_str()); } text_at(dl, F_DISP, fs, ImVec2(ds.x / 2 - ts.x / 2, b.y + ds.y * 0.05f), C_TEXT, g.name.c_str());
    text_mid(dl, F_REG, 25, ImVec2(ds.x / 2, ds.y * 0.80f), C_DIM, "Starting the game"); dl->AddRectFilled(ImVec2(ds.x * LP_X0, ds.y * LP_Y), ImVec2(ds.x * LP_X1, ds.y * (LP_Y + LP_H)), IM_COL32(60, 60, 78, 255), 0);
    text_mid(dl, F_REG, 21, ImVec2(ds.x / 2, ds.y * 0.905f), C_FAINT, "The first start of a game takes longer, and some stay dark for a while after this");
}
static void launch_picture_save(SDL_Surface *s) {   // "PNLP", width, height, the bar's colour, then the pixels as X11 has them (blue, green, red, nothing)
    const std::string path = P.cache + "/launch-screen.bin"; unsetenv("PNL_LAUNCH_PIC"); SDL_Surface *c = s ? SDL_ConvertSurface(s, SDL_PIXELFORMAT_BGRA32) : nullptr; if (!c) return; ImVec4 k = v4(C_G1); uint32_t h[4] = {0x504C4E50u, (uint32_t)c->w, (uint32_t)c->h, (uint32_t)(k.x * 255) << 16 | (uint32_t)(k.y * 255) << 8 | (uint32_t)(k.z * 255)};
    if (FILE *f = fopen((path + ".new").c_str(), "wb")) { bool ok = fwrite(h, sizeof h, 1, f) == 1; for (int y = 0; ok && y < c->h; y++) ok = fwrite((const char *)c->pixels + (size_t)y * c->pitch, 4, (size_t)c->w, f) == (size_t)c->w; ok = fclose(f) == 0 && ok; if (ok && rename((path + ".new").c_str(), path.c_str()) == 0) setenv("PNL_LAUNCH_PIC", path.c_str(), 1); else unlink((path + ".new").c_str()); }
    SDL_DestroySurface(c);
}
static void launch_picture_alone(const Game &g) {   // from a Steam shortcut there is no launcher window: drawn in memory
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO)) return; SDL_Rect db = {0, 0, 1920, 1080}; { int n = 0; SDL_DisplayID *d = SDL_GetDisplays(&n); int at = atoi(C.get("display", "0").c_str()); if (at < 0 || at >= n) at = 0; if (d && n) SDL_GetDisplayBounds(d[at], &db); SDL_free(d); } SDL_QuitSubSystem(SDL_INIT_VIDEO);
    if (db.w < 320 || db.h < 240 || db.w > 7680 || db.h > 4320) return; SDL_Surface *s = SDL_CreateSurface(db.w, db.h, SDL_PIXELFORMAT_ARGB8888); SDL_Renderer *was = R; R = s ? SDL_CreateSoftwareRenderer(s) : nullptr; if (!R) { R = was; if (s) SDL_DestroySurface(s); return; }
    ImGui::CreateContext(); ImGuiIO &io = ImGui::GetIO(); io.IniFilename = nullptr; fonts_load(); ImGui_ImplSDLRenderer3_Init(R); S = std::max(0.6f, db.h / 1080.f); g_tex.clear(); g_mood.clear(); g_sky = nullptr; ui_theme(); apply_style();
    for (int i = 0; i < 2; i++) { ImGui_ImplSDLRenderer3_NewFrame(); io.DisplaySize = ImVec2((float)db.w, (float)db.h); io.DeltaTime = 1 / 60.f; ImGui::NewFrame(); if (!g_sky) g_sky = sky_paint(); launch_page(ImGui::GetForegroundDrawList(), io.DisplaySize, g); ImGui::Render(); SDL_SetRenderDrawColor(R, 0, 0, 0, 255); SDL_RenderClear(R); ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), R); SDL_RenderPresent(R); }
    launch_picture_save(s); ImGui_ImplSDLRenderer3_Shutdown(); ImGui::DestroyContext(); g_tex.clear(); g_mood.clear(); g_sky = nullptr; SDL_DestroyRenderer(R); SDL_DestroySurface(s); R = was;
}

// ---------- the bottom screen while the games are looked through: the game under the cursor ----------
// peanuts-bottom shows it, as it shows a companion's page in a game (runtime/src/pnl_companion.c): this side draws the page and hands over its pixels. ArmadaOS only, and
// gone before a game starts, which brings its own
static struct { std::string path; void *map = nullptr; pid_t pid = -1; uint64_t seq = 0; int tries = 0; double next = 0, at = 0; std::string key; bool off = false; uint32_t ready = 0; } g_low;
static struct { std::mutex mu; std::string want, have; bool busy = false; Picture pic; bool fresh = false; } g_low_shot; static SDL_Texture *g_low_tex = nullptr; static std::string g_low_tex_of;
static bool low_wanted() { return C.get("bottom_games", "1") == "1" && !g_launch_mode; }
static void low_stop() {
    if (g_low.map) { auto *h = (pnb_header *)g_low.map; PNB_STORE32(&h->quit, 1u); const pid_t hp = (pid_t)PNB_LOAD32(&h->helper_pid); int st; bool gone = false;
        for (int i = 0; i < 80 && !gone; i++) { if (g_low.pid > 0 && waitpid(g_low.pid, &st, WNOHANG) == g_low.pid) g_low.pid = -1; gone = g_low.pid <= 0 && (hp <= 0 || kill(hp, 0) != 0); if (!gone) { if (i == 30) { if (hp > 0) kill(hp, SIGTERM); if (g_low.pid > 0) kill(-g_low.pid, SIGTERM); } usleep(10000); } }
        if (g_low.pid > 0) { kill(-g_low.pid, SIGKILL); waitpid(g_low.pid, &st, 0); g_low.pid = -1; } munmap(g_low.map, PNB_MAP_BYTES); g_low.map = nullptr; unlink(g_low.path.c_str()); }
    g_low.seq = 0; g_low.ready = 0; g_low.key.clear(); g_low.next = 0;
}
static bool low_start() {
    static const char *run = "/usr/bin/armada-run-bottom"; const std::string exe = P.bin + "/peanuts-bottom"; const char *test = getenv("PNL_LOW_TEST"); if ((!test && access(run, X_OK)) || access(exe.c_str(), X_OK)) { g_low.off = true; return false; }
    std::string dir = access("/dev/shm", W_OK) == 0 ? "/dev/shm" : getenv("XDG_RUNTIME_DIR") ? getenv("XDG_RUNTIME_DIR") : "/tmp"; g_low.path = dir + "/peanuts-native-bottom-" + std::to_string(getpid()); int fd = open(g_low.path.c_str(), O_RDWR | O_CREAT | O_TRUNC | O_CLOEXEC, 0600); if (fd < 0) { g_low.off = true; return false; }
    void *m = ftruncate(fd, (off_t)PNB_MAP_BYTES) == 0 ? mmap(nullptr, PNB_MAP_BYTES, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0) : MAP_FAILED; close(fd); if (m == MAP_FAILED) { unlink(g_low.path.c_str()); g_low.off = true; return false; }
    g_low.map = m; auto *h = (pnb_header *)m; h->magic = PNB_MAGIC; h->version = PNB_VERSION; h->host_pid = (uint32_t)getpid(); g_low.tries++; const std::string log = P.logs + "/launcher-bottom.log", video = C.get("bottom_video", "wayland"); mkdirs(P.logs);
    g_low.pid = fork(); if (g_low.pid == 0) {
        setsid(); int l = open(log.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0644); if (l >= 0) { dup2(l, 1); dup2(l, 2); if (l > 2) close(l); } unsetenv("LD_PRELOAD"); setenv("PNL_BOTTOM_VIDEO", video.c_str(), 1);
        if (!test) { setenv("PNL_BOTTOM_ARMADA", "1", 1); execl(run, run, "--", exe.c_str(), g_low.path.c_str(), (char *)nullptr); } else execl(exe.c_str(), exe.c_str(), g_low.path.c_str(), (char *)nullptr); _exit(127); }
    if (g_low.pid < 0) { low_stop(); g_low.off = true; return false; } return true;
}
static void low_shot_want(const std::string &p) {   // the picture is read on a thread: a full one takes a tenth of a second
    std::lock_guard<std::mutex> l(g_low_shot.mu); g_low_shot.want = p; if (g_low_shot.busy || g_low_shot.have == p || p.empty()) return; g_low_shot.busy = true;
    std::thread([p] { Picture q; bool ok = shot_load(p, 960, q); std::lock_guard<std::mutex> l2(g_low_shot.mu); g_low_shot.busy = false; g_low_shot.have = p; if (ok) { g_low_shot.pic = std::move(q); g_low_shot.fresh = true; } }).detach();
}
static void low_page(ImDrawList *dl, ImVec2 ds, const Game *g, const std::string &note, SDL_Texture *shot, int ngames) {
    dl->AddRectFilled(ImVec2(0, 0), ds, C_BG | 0xFF000000); if (g_sky) { const float k = std::max(ds.x / 1920, ds.y / 1080); ImVec2 h(960 * k, 540 * k); dl->AddImage((ImTextureID)(intptr_t)g_sky, ImVec2(ds.x / 2 - h.x, ds.y / 2 - h.y), ImVec2(ds.x / 2 + h.x, ds.y / 2 + h.y)); }
    if (!g) { draw_logo(dl, ImVec2(ds.x / 2, ds.y / 2 - px(70)), px(110)); text_mid(dl, F_DISP, 50, ImVec2(ds.x / 2, ds.y / 2 + px(80)), C_TEXT, "Peanuts Native"); text_mid(dl, F_REG, 26, ImVec2(ds.x / 2, ds.y / 2 + px(152)), C_DIM, std::to_string(ngames) + " games"); return; }
    texture(g->icon_path); Mood md = g_mood.count(g->icon_path) ? g_mood[g->icon_path] : Mood(); if (md.blur) dl->AddImage((ImTextureID)(intptr_t)md.blur, ImVec2(0, 0), ImVec2(ds.x, ds.x), ImVec2(0, 0), ImVec2(1, 1), alpha(IM_COL32_WHITE, 0.45f)); dl->AddRectFilledMultiColor(ImVec2(0, 0), ds, 0, 0, IM_COL32(0, 0, 0, 180), IM_COL32(0, 0, 0, 180));
    const float m = px(56), c = px(400); ImVec2 a(m, m), b(m + c, m + c); glow(dl, a, b, px(30), md.tint ? md.tint : C_ACCENT, px(60), 0.4f); draw_cover(dl, *g, a, b, px(30)); dl->AddRect(a, b, IM_COL32(255, 255, 255, 60), px(30), 0, px(2));
    const float x = b.x + px(48), tw = ds.x - x - m; float fs = 48, y = m + px(4); ImVec2 ts = text_size(F_DISP, fs, g->name.c_str(), tw); while (ts.y > px(180) && fs > 26) { fs -= 3; ts = text_size(F_DISP, fs, g->name.c_str(), tw); } dl->AddText(F_DISP, px(fs), ImVec2(x, y), C_TEXT, g->name.c_str(), nullptr, tw); y += ts.y + px(18);
    ImU32 fg, bg; std::string st = state_text(*g, fg, bg); if (g_job && g_job->running && g_job_tid == g->tid) { st = "Building"; fg = C_ACCENT_SOFT; bg = alpha(C_ACCENT, 0.16f); } pill(dl, ImVec2(x, y), st.c_str(), fg, bg); y += px(62);
    const PlayRecord r = play_record(g->tid); { std::string t = r.seconds >= 60 ? play_time_text(r.seconds) : "Not played yet"; text_at(dl, F_DISP, 38, ImVec2(x, y), C_TEXT, t.c_str()); y += px(54); if (r.last) { t = "Last played " + play_last_text(r.last); text_at(dl, F_REG, 25, ImVec2(x, y), C_DIM, t.c_str()); y += px(40); } }
    if (g->new_dlc) { std::string t = std::to_string(g->new_dlc) + " new DLC: build again"; text_at(dl, F_SEMI, 23, ImVec2(x, y), C_GOLD, t.c_str()); y += px(36); } if (GameUpdate u = game_update(*g); upd_worth(u)) text_at(dl, F_SEMI, 23, ImVec2(x, y), upd_colour(u), "A newer update is out");
    const float y1 = b.y + px(48), h1 = ds.y - y1 - m; float nx = m, nw = ds.x - 2 * m;
    if (shot) { float iw = 16, ih = 9; SDL_GetTextureSize(shot, &iw, &ih); float w = h1 * iw / ih; const float most = note.empty() ? nw : nw * 0.64f; float h = h1; if (w > most) { h = most * ih / iw; w = most; } ImVec2 p(note.empty() ? (ds.x - w) / 2 : m, y1), q(p.x + w, p.y + h); dl->AddImageRounded((ImTextureID)(intptr_t)shot, p, q, ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, px(24)); dl->AddRect(p, q, IM_COL32(255, 255, 255, 60), px(24), 0, px(2)); pill(dl, ImVec2(p.x + px(16), q.y - px(50)), "Where you left off", C_TEXT, alpha(C_BG, 0.86f)); nx = q.x + px(28); nw = ds.x - m - nx; }
    if (!note.empty()) { ImVec2 p(nx, y1), q(nx + nw, y1 + (shot ? h1 : std::min(h1, px(220)))); if (shot) { float iw = 16, ih = 9; SDL_GetTextureSize(shot, &iw, &ih); q.y = y1 + std::min(h1, (ds.x - 2 * m) * 0.64f * ih / iw); } glass(dl, p, q, px(24), C_CARD); text_at(dl, F_SEMI, 22, ImVec2(p.x + px(24), p.y + px(20)), C_ACCENT_SOFT, "Your note"); dl->PushClipRect(p, ImVec2(q.x, q.y - px(12)), true); dl->AddText(F_REG, px(25), ImVec2(p.x + px(24), p.y + px(60)), C_TEXT, note.c_str(), nullptr, nw - px(48)); dl->PopClipRect(); }
    if (!shot && note.empty()) { text_mid(dl, F_REG, 25, ImVec2(ds.x / 2, y1 + h1 * 0.4f), C_DIM, "Your last picture of the game and your note show here once you have played"); }
}
static ImDrawList *g_low_dl = nullptr; static ImVec2 g_low_size;
static void low_build() {   // in the frame, so its letters join the frame's
    g_low_size = ImVec2(0, 0); const double now = ImGui::GetTime(); const char *demo = getenv("PNL_LOW_SHOT"); if (demo && cur() != Screen::Game && cur() != Screen::Library) return; static std::string seen; static double since = 0; ImVec2 ds(1240, 1080);
    if (!demo) {
        if (g_low.off) return; if (!low_wanted()) { if (g_low.map) low_stop(); g_low.tries = 0; return; }
        if (!g_low.map) { if (now < g_low.next) return; if (g_low.tries >= 3) { g_low.off = true; return; } g_low.next = now + 4; if (!low_start()) return; }
        auto *h = (pnb_header *)g_low.map; int st = 0; if (g_low.pid > 0 && waitpid(g_low.pid, &st, WNOHANG) == g_low.pid) { g_low.pid = -1; const int code = WIFEXITED(st) ? WEXITSTATUS(st) : 128; g_low.at = now; if (code) { low_stop(); g_low.next = now + 3; if (code == PNB_EXIT_NO_SCREEN) g_low.off = true; return; } }
        if (g_low.pid <= 0) { pid_t hp = (pid_t)PNB_LOAD32(&h->helper_pid); if (now - g_low.at > 8 && (hp <= 0 || kill(hp, 0) != 0)) { low_stop(); g_low.next = now + 3; return; } }   // (armada-run-bottom may hand the window on and return)
        const uint32_t rdy = PNB_LOAD32(&h->helper_ready); if (!rdy) return; if (rdy != g_low.ready) { g_low.ready = rdy; g_low.tries = 0; g_low.key.clear(); } ds = ImVec2((float)PNB_LOAD32(&h->panel_w), (float)PNB_LOAD32(&h->panel_h)); if (ds.x < 64 || ds.y < 64 || ds.x > PNB_MAX_W || ds.y > PNB_MAX_H) return;
    }
    if (g_tone_tid != seen) { seen = g_tone_tid; since = now; } if (!demo && now - since < 0.18) return;   // running through the list: once the cursor rests
    static double look = -10; static std::string looked, note, pic; if (looked != g_tone_tid || now - look > 3) { looked = g_tone_tid; look = now; note.clear(); pic.clear(); if (!g_tone_tid.empty()) { Session q = session_of(g_tone_tid); note = q.note; pic = q.picture; if (pic.empty()) { auto v = shots_of(g_tone_tid); if (!v.empty()) pic = v[0]; } } low_shot_want(pic); }
    { std::lock_guard<std::mutex> l(g_low_shot.mu); if (g_low_shot.fresh) { g_low_shot.fresh = false; if (g_low_tex) g_tex_gone.push_back(g_low_tex); g_low_tex = make_texture(g_low_shot.pic.w, g_low_shot.pic.h, g_low_shot.pic.rgba.data()); g_low_tex_of = g_low_shot.have; } }
    Game g; const bool have = !g_tone_tid.empty() && find_game(g_tone_tid, g); const bool shot = have && !pic.empty() && g_low_tex_of == pic && g_low_tex; const bool making = have && g_job && g_job->running && g_job_tid == g.tid;
    std::string key = have ? g.tid + "|" + note + "|" + (shot ? pic : "") + "|" + g.icon_path + "|" + std::to_string((int)g.state) + std::to_string(g.new_dlc) + (making ? "b" : "") : "none" + std::to_string(LIB.snapshot().size()); key += "|" + ui_theme() + std::to_string((int)(now / 60)) + "|" + std::to_string((int)ds.x);
    if (key == g_low.key && !demo) return; g_low.key = key; if (!g_low_dl) g_low_dl = IM_NEW(ImDrawList)(ImGui::GetDrawListSharedData());
    const float was = S; S = std::min(ds.x / 1240.f, ds.y / 1080.f); g_low_dl->_ResetForNewFrame(); g_low_dl->PushTexture(ImGui::GetIO().Fonts->TexRef); g_low_dl->PushClipRect(ImVec2(0, 0), ds); low_page(g_low_dl, ds, have ? &g : nullptr, note, shot ? g_low_tex : nullptr, (int)LIB.snapshot().size()); S = was; g_low_size = ds;
}
static void low_show() {   // after the frame is drawn, before it is shown
    if (g_low_size.x < 1) return; const int w = (int)g_low_size.x, h = (int)g_low_size.y; static SDL_Texture *rt = nullptr; static int tw = 0, th = 0; if (!rt || tw != w || th != h) { if (rt) SDL_DestroyTexture(rt); rt = SDL_CreateTexture(R, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_TARGET, w, h); tw = w; th = h; } if (!rt) return;
    ImDrawData d; d.Clear(); d.Valid = true; d.DisplaySize = g_low_size; d.FramebufferScale = ImVec2(1, 1); d.OwnerViewport = ImGui::GetMainViewport(); d.Textures = &ImGui::GetPlatformIO().Textures; g_low_dl->_PopUnusedDrawCmd(); d.AddDrawList(g_low_dl);
    SDL_SetRenderTarget(R, rt); SDL_SetRenderDrawColor(R, 0, 0, 0, 255); SDL_RenderClear(R); ImGui_ImplSDLRenderer3_RenderDrawData(&d, R); SDL_Surface *s = SDL_RenderReadPixels(R, nullptr); SDL_SetRenderTarget(R, nullptr); if (!s) return;
    if (const char *p = getenv("PNL_LOW_SHOT")) SDL_SaveBMP(s, p);
    if (g_low.map && s->w == w && s->h == h) { auto *hd = (pnb_header *)g_low.map; SDL_ConvertPixels(w, h, s->format, s->pixels, s->pitch, SDL_PIXELFORMAT_RGBA32, pnb_pixels(g_low.map, g_low.seq + 1), w * 4); PNB_STORE32(&hd->frame_w, (uint32_t)w); PNB_STORE32(&hd->frame_h, (uint32_t)h); g_low.seq++; PNB_STORE64(&hd->frame_seq, g_low.seq); }
    SDL_DestroySurface(s);
}
