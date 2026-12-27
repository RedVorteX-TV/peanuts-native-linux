// The mod browser (part of ui.cpp, which includes this file): a game's mods as cards, one mod with its files, and the words to look for. Data: mods.cpp.
// SPDX-License-Identifier: GPL-3.0-or-later

template <class T> struct Asked { std::atomic<bool> done{false}; T r; };   // an answer on its way; dropped when the page moved on
template <class T, class F> static std::shared_ptr<Asked<T>> ask_for(F f) { auto a = std::make_shared<Asked<T>>(); std::thread([a, f] { a->r = f(); a->done = true; }).detach(); return a; }
struct Sections { std::string why; std::vector<ModSection> v; };
static struct {
    std::string tid, gname, nup, section, section_name, sort = "popular", search, why, typed; int page = 0, hidden = 0; bool more = false, choose = false, typing_game = false; std::vector<ModCard> cards; std::vector<ModSection> sections;
    std::shared_ptr<Asked<ModList>> list; std::shared_ptr<Asked<Sections>> secs; std::shared_ptr<Asked<ModPage>> page_ask; ModPage mod; std::string mod_id, open_file; std::vector<ModSource> mine; int focus = -1;
    std::shared_ptr<Job> job; std::shared_ptr<ModGot> got; std::string job_tid, job_mod, job_file;
} g_md;
static std::map<std::string, SDL_Texture *> g_md_tex; static std::shared_ptr<std::atomic<int>> g_md_pics = std::make_shared<std::atomic<int>>(0);   // pictures still on their way
// Where a mod's tools read the game's own files (which files it has): the built .nup, a direct build's list, a .nup of the user's, else its .nsp / .xci as they are
static std::string mods_nup(const Game &g) {
    if (!g.nup.empty()) return g.nup; if (!g.direct_manifest.empty() && is_file(g.direct_manifest)) return g.direct_manifest; if (g.is_nup) return g.base;
    auto raw = [](const std::string &p) { const std::string l = lower(p); return l.ends_with(".nsp") || l.ends_with(".xci"); }; if (!raw(g.base)) return "";
    std::string s = "nsp:" + g.base; for (auto &u : g.updates) if (u.version == g.version && raw(u.path) && u.path != g.base) { s += "|" + u.path; break; }
    return s;
}
static std::string days_ago(long long t) { long long d = ((long long)time(nullptr) - t) / 86400; if (t <= 0) return ""; auto n = [](long long k, const char *w) { return std::to_string(k) + " " + w + (k == 1 ? "" : "s") + " ago"; }; return d < 1 ? "today" : d < 60 ? n(d, "day") : d < 730 ? n(d / 30, "month") : n(d / 365, "year"); }
static std::string short_count(long n) { char b[32]; if (n >= 1000000) snprintf(b, sizeof b, "%.1fM", n / 1e6); else if (n >= 10000) snprintf(b, sizeof b, "%ldK", n / 1000); else snprintf(b, sizeof b, "%ld", n); return b; }
static void mods_pics(std::vector<std::string> u) { u.erase(std::remove(u.begin(), u.end(), std::string()), u.end()); if (u.empty()) return; auto c = g_md_pics; ++*c; std::thread([c, u] { for (size_t i = 0; i < u.size(); i += 4) mod_pics({u.begin() + (long)i, u.begin() + (long)std::min(u.size(), i + 4)}); --*c; }).detach(); }
static SDL_Texture *mods_tex(const std::string &url) {   // nullptr while it is not there; one is read a frame
    if (url.empty()) return nullptr; auto i = g_md_tex.find(url); if (i != g_md_tex.end()) return i->second; static int at = -1; if (at == ImGui::GetFrameCount()) return nullptr; const std::string f = mod_pic_path(url); if (!is_file(f)) return nullptr; at = ImGui::GetFrameCount();
    Picture p; if (!webp_read(f, p)) { int n; p = Picture(); if (uint8_t *q = stbi_load(f.c_str(), &p.w, &p.h, &n, 4)) { p.rgba.assign(q, q + (size_t)p.w * p.h * 4); stbi_image_free(q); } } return g_md_tex[url] = p.rgba.empty() ? nullptr : texture_of(p);
}
static void mods_free() { for (auto &t : g_md_tex) if (t.second) g_tex_gone.push_back(t.second); g_md_tex.clear(); }
static void fill_image(ImDrawList *dl, SDL_Texture *t, ImVec2 a, ImVec2 b, float round, int flags = 0) { float tw = 1, th = 1; SDL_GetTextureSize(t, &tw, &th); float k = (b.x - a.x) / (b.y - a.y), q = tw / th, u = 0, v = 0; if (q > k) u = (1 - k / q) / 2; else v = (1 - q / k) / 2; dl->AddImageRounded((ImTextureID)(intptr_t)t, a, b, ImVec2(u, v), ImVec2(1 - u, 1 - v), IM_COL32_WHITE, round, flags); }
static std::string file_size(uint64_t n) { return n >= 10 << 20 ? human_size(n) : n >= 1 << 20 ? std::to_string(n >> 20) + "." + std::to_string((n & 1048575) * 10 >> 20) + " MB" : std::to_string(std::max<uint64_t>(1, n >> 10)) + " KB"; }
static std::string clipped(ImFont *f, float size, const std::string &s, float w) {   // with … when it does not fit
    if (text_size(f, size, s.c_str()).x <= w) return s; std::string t = s; while (!t.empty()) { unsigned char c = (unsigned char)t.back(); t.pop_back(); if ((c & 0xC0) != 0x80 && text_size(f, size, (t + "…").c_str()).x <= w) break; } return trim(t) + "…";
}
static void mods_ask(int page) {
    auto &m = g_md; if (m.section.empty()) return; if (page == 1) { m.cards.clear(); m.hidden = 0; m.more = false; } m.page = page; m.why.clear(); m.list = ask_for<ModList>([s = m.section, o = m.sort, page, q = m.search] { return mod_list(s, o, page, q); });
}
static void mods_section(const std::string &id, const std::string &name) { auto &m = g_md; m.section = id; m.section_name = name; m.choose = false; m.search.clear(); C.set(m.tid + ".mod_section", id); C.set(m.tid + ".mod_section_name", name); mods_ask(1); g_focus_first = true; }
static void mods_find_section(const std::string &name) { g_md.why.clear(); g_md.sections.clear(); g_md.secs = ask_for<Sections>([name] { Sections s; s.why = mod_sections(name, s.v); return s; }); }
static void mods_open(const Game &g) {
    auto &m = g_md; m.mine = mod_sources(g.tid); m.nup = mods_nup(g);
    if (m.tid != g.tid || (m.cards.empty() && !m.list && !m.secs)) { m.tid = g.tid; m.gname = g.name; m.list = nullptr; m.secs = nullptr; m.cards.clear(); m.search.clear(); m.sort = "popular"; m.why.clear(); m.choose = false; m.page = 0; m.hidden = 0; m.more = false; m.section = C.get(g.tid + ".mod_section"); m.section_name = C.get(g.tid + ".mod_section_name"); if (m.section.empty()) mods_find_section(g.name); else mods_ask(1); }
    go(Screen::Mods); g_focus_first = true;
}
static void mods_poll() {   // answers and the install, whatever page is open
    auto &m = g_md;
    if (m.secs && m.secs->done) { auto r = m.secs->r; m.secs = nullptr; m.why = r.why; m.sections = r.v; g_focus_first |= cur() == Screen::Mods; if (!m.choose && !r.v.empty() && r.v[0].score >= 90) mods_section(r.v[0].id, r.v[0].name); else m.choose = true; }
    if (m.list && m.list->done) { auto r = m.list->r; m.list = nullptr; m.why = r.why; const bool first = m.cards.empty(); std::vector<std::string> u; for (auto &c : r.cards) { bool have = false; for (auto &o : m.cards) have |= o.id == c.id; if (!have) { m.cards.push_back(c); u.push_back(c.pic); } } m.more = r.more; m.hidden += r.hidden; if (!r.why.empty() && m.page > 1) m.page--, m.more = true; mods_pics(u); if (cur() == Screen::Mods && first) g_focus_first = true; }
    if (m.page_ask && m.page_ask->done) { m.mod = m.page_ask->r; m.page_ask = nullptr; mods_pics({m.mod.pic}); if (cur() == Screen::ModPage) g_focus_first = true; }
    if (m.job && m.job->done && !g_message_open) {
        auto j = m.job; auto got = m.got; const std::string tid = m.job_tid; m.job = nullptr; Game g; const bool have = find_game(tid, g); if (cur() == Screen::ModPage) g_focus_first = true;
        if (j->cancelled) return; if (j->rc || got->name.empty()) { message("The mod was not installed", got->why.empty() ? "It stopped before it was done. Try again." : got->why); return; }
        const bool code = got->kinds.find("exefs") != std::string::npos, only = got->kinds == "cheats"; if (code) LIB.refresh_builds(); m.mine = mod_sources(m.tid); g_snd = Snd::Done;
        std::string t = only ? "Play the game, press Start + Select and open Cheats to switch them on." : code ? "It changes the game's code, so " + (have ? g.name : std::string("the game")) + " needs to be built again. Its page offers that." : "It is used from the next time you play. Switch it off any time in Game settings, Mods.";
        if (!got->same.empty()) { t += "\n\nIt changes some of the same files as "; for (size_t i = 0; i < got->same.size(); i++) t += (i ? ", " : "") + got->same[i]; t += ". Only one of them can work for those files, so switch the other off if something looks wrong."; }
        for (auto &n : got->notes) t += "\n\n" + std::string(1, (char)toupper((unsigned char)n[0])) + n.substr(1) + "."; message("Installed: " + got->name, t);
    }
}
static const ModSource *mods_mine(const std::string &mod, const std::string &file = "") { for (auto &s : g_md.mine) if (s.mod == mod && (file.empty() || s.file == file)) return &s; return nullptr; }
static void mods_word_open(bool game) { g_md.typing_game = game; g_md.typed = game ? "" : lower(g_md.search); go(Screen::ModFind); g_focus_first = true; }
static void waiting(ImVec2 c, const char *t) { ImDrawList *dl = ImGui::GetWindowDrawList(); const float a = (float)ImGui::GetTime() * 4; dl->PathArcTo(c, px(26), a, a + 4.2f, 40); dl->PathStroke(C_ACCENT, 0, px(5)); text_mid(dl, F_REG, 23, ImVec2(c.x, c.y + px(48)), C_DIM, t); }

static bool mod_card(const ModCard &c, ImVec2 at, float cw, float ph) {
    ImGui::SetCursorPos(at); ImGui::PushID(c.id.c_str()); const float h = ph + px(116); const bool pressed = nav_button("mod", ImVec2(cw, h));
    if (ImGui::IsItemVisible()) {
        const bool on = lit(); ImDrawList *dl = ImGui::GetWindowDrawList(); ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax(), pb(b.x, a.y + ph); glass(dl, a, b, px(20), on ? C_CARD_HI : C_CARD);
        if (SDL_Texture *t = mods_tex(c.pic)) fill_image(dl, t, a, pb, px(20), ImDrawFlags_RoundCornersTop);
        else { int v0 = dl->VtxBuffer.Size; dl->AddRectFilled(a, pb, IM_COL32_WHITE, px(20), ImDrawFlags_RoundCornersTop); shade(dl, v0, a, pb, mix(C_G0, C_BG, 0.7f), mix(C_G1, C_BG, 0.8f)); text_mid(dl, F_SEMI, 22, ImVec2((a.x + b.x) / 2, a.y + ph / 2 - px(13)), alpha(C_ACCENT_SOFT, 0.7f), c.mature ? "Picture hidden: mature" : c.category.empty() ? "Mod" : c.category); }
        const ModSource *s = mods_mine(c.id); if (s) pill(dl, ImVec2(a.x + px(12), a.y + px(12)), c.at > s->at ? "Newer one out" : "Installed", C_ON_FILL, c.at > s->at ? C_WARN : C_OK); else if (c.old) pill(dl, ImVec2(a.x + px(12), a.y + px(12)), "Outdated", C_TEXT, IM_COL32(0, 0, 0, 170));
        const float x = a.x + px(18), tw = cw - px(36); text_at(dl, F_SEMI, 23, ImVec2(x, pb.y + px(14)), C_TEXT, clipped(F_SEMI, 23, c.name, tw).c_str());
        text_at(dl, F_REG, 19, ImVec2(x, pb.y + px(46)), C_DIM, clipped(F_REG, 19, "by " + c.author, tw).c_str());
        std::string l = std::to_string(c.likes) + (c.likes == 1 ? " like" : " likes") + "  ·  " + short_count(c.views) + " views  ·  " + days_ago(c.at); text_at(dl, F_REG, 18, ImVec2(x, pb.y + px(76)), C_ACCENT_SOFT, clipped(F_REG, 18, l, tw).c_str()); if (on) ring(dl, a, b, px(20), px(4));
    }
    ImGui::PopID(); return pressed;
}
static void mods_go(const std::string &id) { auto &m = g_md; m.mod_id = id; m.open_file.clear(); m.mod = ModPage(); m.page_ask = ask_for<ModPage>([id, t = m.tid, n = m.nup] { return mod_page(id, t, n); }); go(Screen::ModPage); g_focus_first = true; }
static void screen_mods() {
    auto &m = g_md; Game g; if (!find_game(m.tid, g)) { back(); return; } topbar(("Mods · " + g.name).c_str()); tone_at(g); const float w = page_begin("mods"); if (const char *sy = getenv("PNL_DEMO_SCROLL")) ImGui::SetScrollY(px((float)atof(sy))); const ImVec2 wp = ImGui::GetWindowPos(); const float ww = ImGui::GetWindowWidth(), wh = ImGui::GetWindowHeight();
    if (m.secs) { waiting(ImVec2(wp.x + ww / 2, wp.y + wh * 0.4f), "Looking for this game on GameBanana"); ImGui::EndChild(); if (back_pressed()) { m.secs = nullptr; back(); } hints({{"B", "Back"}}); return; }
    if (m.choose) {   // the site has several parts that may be meant, or none by this name
        section(m.sections.empty() ? "No mods found under this name" : "Which one is it?", true); dim_text(!m.why.empty() ? m.why : m.sections.empty() ? "GameBanana has no part for this game that Peanuts Native could find. Try a shorter or different name." : "Choose the one for this game. Take the one that says Switch if there is one: mods for a computer usually do not work.", m.why.empty() ? C_DIM : C_WARN, 22); ImGui::Dummy(ImVec2(0, px(6)));
        for (auto &s : m.sections) { if (pick_row(s.id.c_str(), s.name, "", s.score >= 45 ? "Likely" : "", s.id == m.section, w)) { mods_section(s.id, s.name); break; } focus_here(); }
        if (pick_row("other", "Type another name", "", "", false, w)) mods_word_open(true); focus_here();
        ImGui::Dummy(ImVec2(0, px(30))); ImGui::EndChild(); if (back_pressed()) { if (!m.section.empty()) { m.choose = false; m.why.clear(); g_focus_first = true; } else back(); } hints({{"A", "Choose"}, {"B", "Back"}}); return;
    }
    static const std::pair<const char *, const char *> sorts[] = {{"popular", "Most downloaded"}, {"liked", "Most liked"}, {"updated", "Just updated"}, {"new", "Newest"}}; int si = 0; for (int i = 0; i < 4; i++) if (m.sort == sorts[i].first) si = i;
    if (chip("find", m.search.empty() ? "Search" : m.search, m.search.empty() ? nullptr : "Search")) mods_word_open(false); ImGui::SameLine(0, px(16));
    if (!m.search.empty()) { if (chip("clear", "Clear")) { m.search.clear(); mods_ask(1); g_focus_first = true; } } else if (chip("sort", sorts[si].second, "Sort by")) { m.sort = sorts[(si + 1) % 4].first; mods_ask(1); }
    ImGui::SameLine(0, px(16)); if (chip("section", clipped(F_SEMI, 21, m.section_name, px(380)), "On GameBanana")) { m.choose = true; mods_find_section(m.gname); g_focus_first = true; }
    ImGui::SameLine(0, px(16)); if (chip("mine", "Your mods")) { back(); g_sel_tid = m.tid; go(Screen::GameSettings); g_focus_first = true; }
    const int cols = 3; const float gap = px(22), cw = (w - gap * (cols - 1)) / cols, ph = cw * 9 / 16, step = ph + px(116) + gap; ImGui::Dummy(ImVec2(0, px(8))); ImVec2 o = ImGui::GetCursorPos();
    for (int i = 0; i < (int)m.cards.size(); i++) { if (mod_card(m.cards[i], ImVec2(o.x + (i % cols) * (cw + gap), o.y + (i / cols) * step), cw, ph)) { mods_go(m.cards[i].id); break; } focus_here(); }
    ImGui::SetCursorPos(ImVec2(o.x, o.y + (float)((m.cards.size() + cols - 1) / cols) * step));
    if (m.list) { if (m.cards.empty()) waiting(ImVec2(wp.x + ww / 2, wp.y + wh * 0.45f), "Getting the mods"); else { ImGui::Dummy(ImVec2(w, px(110))); waiting(ImVec2(ImGui::GetItemRectMin().x + w / 2, ImGui::GetItemRectMin().y + px(34)), "Getting more"); } }
    else if (!m.why.empty()) { dim_text(m.why, C_WARN, 23); if (big_button("Try again", px(300), true)) mods_ask(m.cards.empty() ? 1 : m.page + 1); if (m.cards.empty()) focus_here(); }
    else if (m.cards.empty()) dim_text(m.search.empty() ? "Nobody has put mods for this game there yet." : "No mod with that in its name.", C_DIM, 24);
    else if (m.more && big_button("Show more", px(300))) mods_ask(m.page + 1);
    if (!m.list && !m.cards.empty()) { ImGui::Dummy(ImVec2(0, px(6))); dim_text("From GameBanana, made by its members. Mods can upset a game or its save, so export your save first if it matters to you." + std::string(m.hidden ? " " + std::to_string(m.hidden) + (m.hidden == 1 ? " mod with adult content is" : " mods with adult content are") + " not shown." : ""), C_FAINT, 19); }
    ImGui::Dummy(ImVec2(0, px(30))); ImGui::EndChild(); if (back_pressed()) { if (!m.search.empty()) { m.search.clear(); mods_ask(1); g_focus_first = true; } else { mods_free(); m.cards.clear(); back(); } } hints({{"A", "Open"}, {"B", "Back"}});
}
static void mods_get(const Game &g, const ModFile &f, const std::string &part) {
    auto &m = g_md; const ModSource *same = mods_mine(m.mod.id, f.id), *any = mods_mine(m.mod.id); std::string old = same ? same->name : ""; if (!same && any) { bool there = false; for (auto &x : m.mod.files) there |= x.id == any->file; if (!there) old = any->name; }   // its file is gone from the site: this one takes its place
    if (f.parts.size() > 1) old.clear();   // other versions of the same file may stand beside each other
    if (g_job && g_job->running && g_job_tid == g.tid) { message("Not now", g.name + " is being built. Get mods for it when that is done."); return; } if (m.job) { message("One at a time", "Another mod is still being installed."); return; }
    m.job_tid = g.tid; m.job_mod = m.mod.id; m.job_file = f.id; m.got = std::make_shared<ModGot>(); m.job = mod_get(g.tid, m.mod.id, f.id, part, m.nup, old, m.got);
}
static void screen_mod_page() {
    auto &m = g_md; Game g; if (!find_game(m.tid, g)) { back(); return; } topbar(("Mods · " + g.name).c_str()); tone_at(g); const float w = page_begin("mod"); if (const char *sy = getenv("PNL_DEMO_SCROLL")) ImGui::SetScrollY(px((float)atof(sy))); ImDrawList *dl = ImGui::GetWindowDrawList(); const ImVec2 wp = ImGui::GetWindowPos(); auto done = [&] { ImGui::EndChild(); if (back_pressed()) { m.page_ask = nullptr; back(); } };
    if (m.page_ask) { waiting(ImVec2(wp.x + ImGui::GetWindowWidth() / 2, wp.y + ImGui::GetWindowHeight() * 0.4f), "Opening the mod and looking into its files"); done(); hints({{"B", "Back"}}); return; }
    ModPage &p = m.mod; if (!p.why.empty()) { dim_text(p.why, C_WARN, 24); if (big_button("Try again", px(300), true)) { const std::string id = m.mod_id; m.page_ask = ask_for<ModPage>([id, t = m.tid, n = m.nup] { return mod_page(id, t, n); }); } focus_here(); done(); hints({{"A", "Select"}, {"B", "Back"}}); return; }
    { ImVec2 a = ImGui::GetCursorScreenPos(); const float pw = px(480), ph = pw * 9 / 16; ImVec2 b(a.x + pw, a.y + ph); if (SDL_Texture *t = mods_tex(p.pic)) fill_image(dl, t, a, b, px(22)); else { int v0 = dl->VtxBuffer.Size; dl->AddRectFilled(a, b, IM_COL32_WHITE, px(22)); shade(dl, v0, a, b, mix(C_G0, C_BG, 0.7f), mix(C_G1, C_BG, 0.8f)); text_mid(dl, F_SEMI, 22, ImVec2((a.x + b.x) / 2, (a.y + b.y) / 2 - px(13)), alpha(C_ACCENT_SOFT, 0.7f), p.pic.empty() ? "No picture" : "Picture"); }
      const float x = b.x + px(32), tw = a.x + w - x; ImVec2 ns = text_size(F_DISP, 34, p.name.c_str(), tw); text_at(dl, F_DISP, 34, ImVec2(x, a.y + px(4)), C_TEXT, p.name.c_str(), tw); float y = a.y + ns.y + px(16); std::string by = "by " + p.author; text_at(dl, F_SEMI, 23, ImVec2(x, y), C_ACCENT_SOFT, by.c_str()); y += px(36);
      std::string st = std::to_string(p.likes) + (p.likes == 1 ? " like" : " likes") + "  ·  " + short_count(p.downloads) + " downloads  ·  " + days_ago(p.at); text_at(dl, F_REG, 21, ImVec2(x, y), C_DIM, st.c_str()); y += px(40);
      if (const ModSource *s = mods_mine(p.id)) { pill(dl, ImVec2(x, y), p.at > s->at ? "You have an older one" : "Installed", C_ON_FILL, p.at > s->at ? C_WARN : C_OK); y += px(44); } std::string u = p.url.substr(p.url.find("//") == std::string::npos ? 0 : p.url.find("//") + 2); text_at(dl, F_REG, 19, ImVec2(x, y), C_FAINT, u.c_str()); ImGui::Dummy(ImVec2(w, std::max(ph, y + px(26) - a.y))); }
    const bool here = m.job && m.job_mod == p.id;
    if (here) { ImVec2 a = ImGui::GetCursorScreenPos(); a.y += px(10); const float h = px(96); ImVec2 b(a.x + w, a.y + h); glass(dl, a, b, px(20), C_CARD); const float f = m.job->progress; std::string t = m.job->get_phase(); if (f >= 0) t += "  " + std::to_string((int)(f * 100)) + "%"; text_at(dl, F_SEMI, 24, ImVec2(a.x + px(24), a.y + px(16)), C_TEXT, t.c_str());
        ImVec2 q(a.x + px(24), a.y + px(62)), r(b.x - px(24), a.y + px(74)); dl->AddRectFilled(q, r, alpha(C_TEXT, 0.12f), px(6)); const float len = r.x - q.x; if (f >= 0) grad_rect(dl, q, ImVec2(q.x + std::max(px(12), len * f), r.y), px(6)); else { float k = (float)std::fmod(ImGui::GetTime() * 0.6, 1.0), x0 = q.x + len * std::max(0.f, k * 1.3f - 0.3f), x1 = q.x + len * std::min(1.f, k * 1.3f); if (x1 - x0 > px(12)) grad_rect(dl, ImVec2(x0, q.y), ImVec2(x1, r.y), px(6)); }
        ImGui::Dummy(ImVec2(w, h + px(16))); if (big_button("Stop", px(240))) m.job->cancel(); focus_here(); }
    section(p.files.size() == 1 ? "File" : "Files"); bool any = false;
    for (auto &f : p.files) {
        const bool can = f.verdict == "ok" || f.verdict == "code" || f.verdict == "placed", mine = mods_mine(p.id, f.id); any |= can; std::string sub = f.why + (f.note.empty() ? "" : "  ·  " + f.note), r = mine ? "Installed" : file_size(f.size); const ImU32 col = mine ? C_OK : can ? C_ACCENT_SOFT : f.verdict == "no" ? C_ERR : C_WARN;
        if (pick_row(f.id.c_str(), f.name, sub, r, false, w, col)) {
            if (here) message("One moment", "This mod is still being installed."); else if (!can) message(f.verdict == "no" ? "This file cannot be used" : "This one is not sure to fit", f.why + "." + (f.verdict == "no" ? "" : "\n\nWhat it is about is on the mod's page at " + p.url + ". If you know where its files go, download it there, put them in a folder called romfs, and use Add a mod in Game settings.") + (f.note.empty() ? "" : "\n\nIts maker says: " + f.note));
            else if (f.parts.size() > 1) { m.open_file = m.open_file == f.id ? "" : f.id; }
            else { const ModFile q = f; confirm(mine ? "Install it again?" : "Install this mod?", p.name + "\n" + f.name + ", " + file_size(f.size) + "\n\n" + (f.verdict == "code" ? "It changes the game's code: you build the game again after." : "It is used from the next time you play. Nothing in your game files is changed.") + " You can switch it off or remove it in Game settings.", "Install", [g, q] { mods_get(g, q, ""); g_focus_first = true; }); }
        }
        if (!here) focus_here();
        if (m.open_file == f.id) for (auto &part : f.parts) { std::string n = part.empty() ? "The main version" : part; if (pick_row((f.id + part).c_str(), "      " + n.substr(n.rfind('/') == std::string::npos ? 0 : n.rfind('/') + 1), n.find('/') == std::string::npos ? "" : "       " + n, "Install", false, w)) { const ModFile q = f; mods_get(g, q, part); g_focus_first = true; } }
    }
    if (p.files.empty()) dim_text("There is nothing to download on this page.", C_DIM, 23); else if (!any) { ImGui::Dummy(ImVec2(0, px(4))); dim_text("None of its files is sure to work here. Many mods are for a computer, or need tools that only run on a real Switch.", C_WARN, 21); }
    if (!p.text.empty()) { section("About"); ImVec2 a = ImGui::GetCursorScreenPos(); const float wr = w - px(56), h = text_size(F_REG, 22, p.text.c_str(), wr).y + px(48); ImGui::PushID("about"); nav_button("t", ImVec2(w, h)); const bool on = lit(); ImGui::PopID(); glass(dl, a, ImVec2(a.x + w, a.y + h), px(22), C_CARD); if (on) ring(dl, a, ImVec2(a.x + w, a.y + h), px(22), px(2)); text_at(dl, F_REG, 22, ImVec2(a.x + px(28), a.y + px(24)), C_DIM, p.text.c_str(), wr); }
    if (p.files.empty()) { if (big_button("Back", px(240))) back(); focus_here(); }
    ImGui::Dummy(ImVec2(0, px(30))); done(); hints({{"A", "Install"}, {"B", "Back"}});
}
static void screen_mod_find() {
    auto &m = g_md; topbar(m.typing_game ? "The game's name" : "Search mods"); ImVec2 ds = ImGui::GetIO().DisplaySize, o = ImGui::GetWindowPos(); const float w = std::min(px(900), ds.x - px(112)), x = (ds.x - w) / 2; letter_box(ImVec2(o.x + x, o.y + px(180)), w, m.typed, m.typing_game ? "Part of the game's name" : "What the mod is called");
    ImGui::SetCursorPos(ImVec2(x - px(8), px(300))); ImGui::BeginChild("keys", ImVec2(w + px(16), px(440)), 0, ImGuiWindowFlags_NoBackground); ImGui::SetCursorPos(ImVec2(px(8), px(8))); const bool fin = letters(m.typed, 40, w, "Search"); ImGui::EndChild();
    if (fin) { const std::string t = trim(m.typed); if (t.size() < 3) message("A little longer", "Type at least three letters."); else { back(); if (m.typing_game) { m.choose = true; mods_find_section(t); } else { m.search = t; mods_ask(1); } g_focus_first = true; } }
    if (back_pressed()) back(); hints({{"A", "Press"}, {"X", "Delete"}, {"Y", "Space"}, {"B", "Back"}});
}
