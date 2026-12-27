// The mod browser's data (builder/pnl_mods.py asks GameBanana, checks and installs): lists, one mod's page, an install as a job, and what each installed mod came from.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "core.hpp"
#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#define SIMPLEWEBP_IMPLEMENTATION
#include "../third_party/simplewebp.h"
#pragma GCC diagnostic pop

namespace pn {
static std::vector<std::string> tool(std::initializer_list<std::string> a) { std::vector<std::string> v = {P.python, P.engine + "/pnl_mods.py"}; v.insert(v.end(), a); return v; }
// The rows of an answer; "" or why there is none
static std::string ask(const std::vector<std::string> &cmd, std::vector<std::vector<std::string>> &rows) {
    std::string out, state, why; run_capture(cmd, tool_env(), out);
    for (auto &l : split(out, '\n')) { if (l.rfind("state=", 0) == 0) state = trim(l.substr(6)); else if (l.rfind("why=", 0) == 0) why = trim(l.substr(4)); else if (l.size() > 1 && l[1] == '\t') rows.push_back(split(l, '\t')); }
    for (auto &r : rows) r.resize(std::max<size_t>(r.size(), 14));
    return state == "ok" ? "" : !why.empty() ? why : "The mod list could not be read. " + trim(out).substr(0, 200);
}
std::string mod_sections(const std::string &name, std::vector<ModSection> &out) {
    std::vector<std::vector<std::string>> rows; std::string why = ask(tool({"sections", name}), rows);
    for (auto &r : rows) if (r[0] == "G") out.push_back({r[1], r[3], atoi(r[2].c_str())});
    return why;
}
ModList mod_list(const std::string &section, const std::string &sort, int page, const std::string &search) {
    ModList l; std::vector<std::vector<std::string>> rows; l.why = ask(tool({"list", section, sort, std::to_string(page), search.empty() ? "-" : search}), rows);
    for (auto &r : rows) {
        if (r[0] == "M") { ModCard c; c.id = r[1]; c.name = r[2]; c.author = r[3]; c.likes = atol(r[4].c_str()); c.views = atol(r[5].c_str()); c.at = atoll(r[6].c_str()); c.version = r[7]; c.category = r[8]; c.mature = r[9] == "1"; c.pic = r[10]; c.old = trim(r[11]) == "1"; l.cards.push_back(c); }
        else if (r[0] == "T") { l.total = atol(r[1].c_str()); l.more = r[2] == "1"; l.hidden = atoi(r[3].c_str()); }
    }
    return l;
}
std::string mod_pic_path(const std::string &url) { return url.empty() ? "" : P.cache + "/mod-pictures/" + basename_of(url); }
void mod_pics(const std::vector<std::string> &urls) { if (urls.empty()) return; mkdirs(P.cache); auto cmd = tool({"pics", P.cache + "/mod-pictures"}); cmd.insert(cmd.end(), urls.begin(), urls.end()); std::string o; run_capture(cmd, tool_env(), o); }
bool webp_read(const std::string &path, Picture &out) {
    std::string b = read_file(path, 8 << 20); if (b.size() < 16 || b.compare(0, 4, "RIFF") || b.compare(8, 4, "WEBP")) return false;
    simplewebp *w = nullptr; if (simplewebp_load_from_memory(b.data(), b.size(), nullptr, &w) != SIMPLEWEBP_NO_ERROR) return false;
    size_t x = 0, y = 0; simplewebp_get_dimensions(w, &x, &y); bool ok = x && y && x <= 8192 && y <= 8192;
    if (ok) { out.w = (int)x; out.h = (int)y; out.rgba.assign(x * y * 4, 255); ok = simplewebp_decode(w, out.rgba.data(), nullptr) == SIMPLEWEBP_NO_ERROR; }
    simplewebp_unload(w); return ok;
}
ModPage mod_page(const std::string &id, const std::string &tid, const std::string &nup) {
    ModPage p; p.id = id; std::vector<std::vector<std::string>> rows; p.why = ask(tool({"page", id, tid, nup.empty() ? "-" : nup}), rows);
    for (auto &r : rows) switch (r[0].empty() ? 0 : r[0][0]) {
        case 'N': p.name = r[1]; break; case 'A': p.author = r[1]; break; case 'U': p.url = r[1]; break; case 'P': p.pic = trim(r[1]); break;
        case 'S': p.likes = atol(r[1].c_str()); p.downloads = atol(r[2].c_str()); p.at = atoll(r[3].c_str()); break;
        case 'D': p.text += (p.text.empty() ? "" : "\n") + r[1]; break;
        case 'F': { ModFile f; f.id = r[1]; f.name = r[2]; f.size = strtoull(r[3].c_str(), nullptr, 10); f.at = atoll(r[4].c_str()); f.downloads = atol(r[5].c_str()); f.verdict = r[6]; f.why = r[7]; f.note = r[8]; p.files.push_back(f); break; }
        case 'V': for (auto &f : p.files) if (f.id == r[1]) f.parts.push_back(r[2]); break;
    }
    return p;
}
std::vector<ModSource> mod_sources(const std::string &tid) {
    std::vector<ModSource> v;
    for (auto &m : mods_of(tid)) {
        std::string t = read_file(m.dir + "/source.tsv"); if (t.empty()) continue; ModSource s; s.name = m.name;
        for (auto &l : split(t, '\n')) { auto f = split(l, '\t'); if (f.size() < 2) continue; if (f[0] == "mod") s.mod = trim(f[1]); else if (f[0] == "file") s.file = trim(f[1]); else if (f[0] == "date") s.at = atoll(f[1].c_str()); else if (f[0] == "author") s.author = trim(f[1]); }
        if (!s.mod.empty()) v.push_back(s);
    }
    return v;
}
std::shared_ptr<Job> mod_get(const std::string &tid, const std::string &mod, const std::string &file, const std::string &part, const std::string &nup, const std::string &old, std::shared_ptr<ModGot> got) {
    auto cmd = tool({"get", mod, file, tid, P.data + "/mods", nup.empty() ? "-" : nup, part.empty() ? "-" : part, old.empty() ? "-" : old}); mkdirs(P.logs);
    return start_job("Getting a mod", P.logs + "/mod-download.log", {[cmd, got](Job &j) {
        j.set_phase("Downloading"); return job_run(j, cmd, tool_env(), [got](Job &j, const std::string &l) {
            if (l.rfind("pct=", 0) == 0) j.progress = (float)atoi(l.c_str() + 4) / 100.f; else if (l.rfind("phase=", 0) == 0) { j.set_phase(trim(l.substr(6))); j.progress = -1.f; }
            else if (l.rfind("name=", 0) == 0) got->name = trim(l.substr(5)); else if (l.rfind("why=", 0) == 0) got->why = trim(l.substr(4)); else if (l.rfind("kinds=", 0) == 0) got->kinds = trim(l.substr(6));
            else if (l.rfind("warning: ", 0) == 0) got->notes.push_back(trim(l.substr(9))); else if (l.rfind("X\t", 0) == 0) got->same.push_back(trim(l.substr(2))); }); }});
}
}   // namespace pn
