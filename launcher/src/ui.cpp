// Peanuts Native for Linux — the launcher: setup, the library, builds and play, made for the AYN Thor's top screen and its controller (touch and mouse work too).
#include "core.hpp"
#include <set>
#include "extras.hpp"
#include "mii_render.hpp"
#include "imgui.h"
#include "imgui_internal.h"
#include "sound.hpp"
#include "backends/imgui_impl_sdl3.h"
#include "backends/imgui_impl_sdlrenderer3.h"
#include <SDL3/SDL.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <cstring>
#include <dirent.h>
#include <map>
#include <sys/stat.h>
#include <unistd.h>
#include <csignal>
#include <fcntl.h>
#include <mutex>
#include <thread>
#include <sys/mman.h>
#include <sys/wait.h>
#define _Static_assert static_assert
#include "../../runtime/src/pnl_bottom.h"
#undef _Static_assert
#define STB_IMAGE_IMPLEMENTATION
#define STBI_ONLY_PNG
#define STBI_ONLY_JPEG
#include "stb_image.h"

using namespace pn;

// ---------- look ----------
static float S = 1.f;   // scale: 1 at 1080 pixels of height
static ImFont *F_REG, *F_SEMI, *F_DISP;
static const ImU32 C_TEXT = IM_COL32(236, 239, 244, 255), C_OK = IM_COL32(91, 209, 139, 255), C_WARN = IM_COL32(242, 166, 90, 255), C_ERR = IM_COL32(242, 109, 109, 255);
static ImU32 C_BG, C_PANEL, C_CARD, C_CARD_HI, C_ACCENT, C_ACCENT_SOFT, C_ON_ACCENT, C_DIM, C_FAINT, C_SCROLL, C_SCROLL_HI;   // set_palette()
static ImU32 C_G0, C_G1, C_G2, C_ON_FILL, C_EDGE;   // the gradient of highlights (G0 to G1 fills, all three round a focus ring), text on such a fill, a card's edge
static ImVec4 v4(ImU32 c) { return ImGui::ColorConvertU32ToFloat4(c); }
static ImU32 alpha(ImU32 c, float a) { return (c & 0x00FFFFFF) | ((ImU32)(a * 255) << 24); }
static ImU32 mix(ImU32 a, ImU32 b, float t) {   // a towards b; alpha from a
    auto ch = [&](int s) { return (ImU32)std::lround(((a >> s) & 255) * (1 - t) + ((b >> s) & 255) * t) << s; };
    return ch(0) | ch(8) | ch(16) | (a & 0xFF000000);
}
// Settings › Theme. Galaxy: violet, pink and blue glass over a nebula. Peanuts: amber on charcoal. Steam: Steam's own accent (a Decky CSS Loader theme's, or Steam's blue) on
// navy, as the Steam interface around it. Cards and panels let the sky behind them through (sky_draw)
static void set_palette() {
    int a = ui_accent(); const bool galaxy = ui_theme() == "galaxy";
    if (galaxy) {
        C_BG = IM_COL32(9, 8, 24, 255); C_PANEL = IM_COL32(19, 16, 42, 214); C_CARD = IM_COL32(44, 38, 84, 150); C_CARD_HI = IM_COL32(74, 62, 134, 190);
        C_ACCENT = IM_COL32(167, 139, 250, 255); C_ACCENT_SOFT = IM_COL32(207, 192, 255, 255);
        C_DIM = IM_COL32(190, 187, 216, 255); C_FAINT = IM_COL32(146, 142, 180, 255); C_SCROLL = IM_COL32(120, 108, 180, 130); C_SCROLL_HI = IM_COL32(167, 139, 250, 220);
    } else if (a < 0) {
        C_BG = IM_COL32(13, 15, 20, 255); C_PANEL = IM_COL32(22, 25, 32, 222); C_CARD = IM_COL32(40, 44, 56, 176); C_CARD_HI = IM_COL32(58, 62, 76, 214);
        C_ACCENT = IM_COL32(232, 176, 75, 255); C_ACCENT_SOFT = IM_COL32(243, 208, 138, 255);
        C_DIM = IM_COL32(184, 191, 204, 255); C_FAINT = IM_COL32(136, 144, 160, 255); C_SCROLL = IM_COL32(64, 71, 87, 255); C_SCROLL_HI = IM_COL32(96, 104, 122, 255);
    } else {
        C_BG = IM_COL32(12, 18, 30, 255); C_PANEL = IM_COL32(19, 29, 45, 222); C_CARD = IM_COL32(34, 50, 76, 170); C_CARD_HI = IM_COL32(46, 74, 100, 214);
        C_ACCENT = IM_COL32((a >> 16) & 255, (a >> 8) & 255, a & 255, 255); C_ACCENT_SOFT = mix(C_ACCENT, IM_COL32(255, 255, 255, 255), 0.45f);
        C_DIM = IM_COL32(178, 193, 212, 255); C_FAINT = IM_COL32(136, 155, 180, 255); C_SCROLL = IM_COL32(86, 107, 131, 255); C_SCROLL_HI = IM_COL32(130, 164, 182, 255);
    }
    float lum = 0.2126f * (C_ACCENT & 255) + 0.7152f * ((C_ACCENT >> 8) & 255) + 0.0722f * ((C_ACCENT >> 16) & 255);   // ImU32 is ABGR
    C_ON_ACCENT = lum > 140 ? mix(C_BG, IM_COL32(0, 0, 0, 255), 0.4f) : IM_COL32(255, 255, 255, 255);   // text on an accent fill
    const ImU32 white = IM_COL32(255, 255, 255, 255);
    C_EDGE = galaxy ? IM_COL32(190, 176, 255, 38) : IM_COL32(255, 255, 255, 20);
    if (galaxy) { C_G0 = IM_COL32(112, 82, 240, 255); C_G1 = IM_COL32(204, 70, 184, 255); C_G2 = IM_COL32(86, 200, 250, 255); C_ON_FILL = white; }
    else { C_G0 = C_ACCENT; C_G1 = mix(C_ACCENT, C_ACCENT_SOFT, 0.6f); C_G2 = C_ACCENT_SOFT; C_ON_FILL = C_ON_ACCENT; }
}
static float px(float v) { return std::round(v * S); }

static void apply_style() {
    set_palette();
    ImGuiStyle &st = ImGui::GetStyle(); st = ImGuiStyle();
    st.WindowRounding = px(26); st.ChildRounding = px(20); st.FrameRounding = px(18); st.GrabRounding = px(12); st.PopupRounding = px(26); st.ScrollbarRounding = px(10);
    st.WindowPadding = ImVec2(px(28), px(24)); st.FramePadding = ImVec2(px(22), px(14)); st.ItemSpacing = ImVec2(px(16), px(14)); st.ItemInnerSpacing = ImVec2(px(12), px(10));
    st.ScrollbarSize = px(22); st.ScrollbarPadding = px(7); st.WindowBorderSize = 0; st.ChildBorderSize = 0; st.FrameBorderSize = 0; st.PopupBorderSize = std::max(1.f, px(2));
    st.FontSizeBase = px(26); st.FontScaleMain = 1.f;
    ImVec4 *c = st.Colors;
    c[ImGuiCol_Text] = v4(C_TEXT); c[ImGuiCol_TextDisabled] = v4(C_FAINT); c[ImGuiCol_WindowBg] = ImVec4(0, 0, 0, 0);   // the sky shows
    c[ImGuiCol_ChildBg] = ImVec4(0, 0, 0, 0);
    c[ImGuiCol_PopupBg] = v4(mix(C_BG, C_CARD_HI, 0.22f)); c[ImGuiCol_Border] = v4(alpha(C_ACCENT, 0.45f)); c[ImGuiCol_FrameBg] = v4(C_CARD); c[ImGuiCol_FrameBgHovered] = v4(C_CARD_HI); c[ImGuiCol_FrameBgActive] = v4(C_CARD_HI);
    c[ImGuiCol_Button] = v4(C_CARD); c[ImGuiCol_ButtonHovered] = v4(C_CARD_HI); c[ImGuiCol_ButtonActive] = v4(mix(C_CARD_HI, C_ACCENT, 0.25f));
    c[ImGuiCol_Header] = v4(C_CARD); c[ImGuiCol_HeaderHovered] = v4(C_CARD_HI); c[ImGuiCol_HeaderActive] = v4(mix(C_CARD_HI, C_ACCENT, 0.25f));
    c[ImGuiCol_CheckMark] = v4(C_ACCENT); c[ImGuiCol_SliderGrab] = v4(C_ACCENT); c[ImGuiCol_SliderGrabActive] = v4(C_ACCENT_SOFT);
    c[ImGuiCol_ScrollbarBg] = ImVec4(0, 0, 0, 0); c[ImGuiCol_ScrollbarGrab] = v4(C_SCROLL); c[ImGuiCol_ScrollbarGrabHovered] = v4(C_SCROLL_HI);
    c[ImGuiCol_NavCursor] = v4(C_ACCENT); c[ImGuiCol_Separator] = v4(C_EDGE); c[ImGuiCol_TextSelectedBg] = v4(alpha(C_ACCENT, 90 / 255.f));
    c[ImGuiCol_ModalWindowDimBg] = ImVec4(0.01f, 0.01f, 0.04f, 0.66f); c[ImGuiCol_PlotHistogram] = v4(C_ACCENT);
}

// ---------- textures ----------
static SDL_Renderer *R;
static std::map<std::string, SDL_Texture *> g_tex;
struct Mood { ImU32 tint = 0; SDL_Texture *blur = nullptr; };   // of a picture: the colour it is about, and itself far out of focus (a backdrop)
static std::map<std::string, Mood> g_mood;
static SDL_Texture *make_texture(int w, int h, const void *rgba) {
    SDL_Texture *t = SDL_CreateTexture(R, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, w, h);
    if (t) { SDL_UpdateTexture(t, nullptr, rgba, w * 4); SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND); SDL_SetTextureScaleMode(t, SDL_SCALEMODE_LINEAR); }
    return t;
}
static Mood mood_of(const unsigned char *p, int w, int h) {
    enum { N = 32 }; std::vector<float> a(N * N * 3), b(N * N * 3); float sum[3] = {0, 0, 0}, wt = 0; if (w < 1 || h < 1) return {};
    for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) {
        int x0 = x * w / N, x1 = std::max(x0 + 1, (x + 1) * w / N), y0 = y * h / N, y1 = std::max(y0 + 1, (y + 1) * h / N), n = 0; float c[3] = {0, 0, 0};
        const int sx = std::max(1, (x1 - x0) / 4), sy = std::max(1, (y1 - y0) / 4);
        for (int j = y0; j < y1 && j < h; j += sy) for (int i = x0; i < x1 && i < w; i += sx, n++) for (int k = 0; k < 3; k++) c[k] += p[((size_t)j * w + i) * 4 + k];
        for (int k = 0; k < 3; k++) a[(y * N + x) * 3 + k] = c[k] /= std::max(1, n);
        float hi = std::max({c[0], c[1], c[2]}), sat = hi - std::min({c[0], c[1], c[2]}), k = sat * sat + 1; wt += k; for (int q = 0; q < 3; q++) sum[q] += c[q] * k;   // its vivid parts count most
    }
    for (int pass = 0; pass < 4; pass++) {   // across, down, twice
        const int dx = pass & 1 ? 0 : 1, dy = pass & 1;
        for (int y = 0; y < N; y++) for (int x = 0; x < N; x++) for (int k = 0; k < 3; k++) { float v = 0; for (int d = -4; d <= 4; d++) v += a[(std::clamp(y + d * dy, 0, N - 1) * N + std::clamp(x + d * dx, 0, N - 1)) * 3 + k]; b[(y * N + x) * 3 + k] = v / 9; }
        a.swap(b);
    }
    std::vector<ImU32> o(N * N); for (int i = 0; i < N * N; i++) o[i] = IM_COL32((int)a[i * 3], (int)a[i * 3 + 1], (int)a[i * 3 + 2], 255);
    float c[3], hi = 1; for (int k = 0; k < 3; k++) { c[k] = sum[k] / wt; hi = std::max(hi, c[k]); }
    Mood m; const float up = std::max(1.f, 215.f / hi); m.tint = IM_COL32((int)std::min(255.f, c[0] * up), (int)std::min(255.f, c[1] * up), (int)std::min(255.f, c[2] * up), 255); m.blur = make_texture(N, N, o.data());
    return m;
}
static SDL_Texture *texture(const std::string &path) {
    if (path.empty()) return nullptr;
    auto it = g_tex.find(path); if (it != g_tex.end()) return it->second;
    int w, h, n; unsigned char *px_ = stbi_load(path.c_str(), &w, &h, &n, 4); SDL_Texture *t = nullptr;
    if (px_) { t = make_texture(w, h, px_); g_mood[path] = mood_of(px_, w, h); stbi_image_free(px_); }
    g_tex[path] = t; return t;
}

// ---------- drawing helpers ----------
static void text_at(ImDrawList *dl, ImFont *f, float size, ImVec2 p, ImU32 col, const char *s, float wrap = 0) { dl->AddText(f, px(size), p, col, s, nullptr, wrap); }
static ImVec2 text_size(ImFont *f, float size, const char *s, float wrap = -1) { return f->CalcTextSizeA(px(size), FLT_MAX, wrap < 0 ? 0 : wrap, s); }
static void text_mid(ImDrawList *dl, ImFont *f, float size, ImVec2 at, ImU32 col, const std::string &t) { ImVec2 ts = text_size(f, size, t.c_str()); text_at(dl, f, size, ImVec2(at.x - ts.x / 2, at.y), col, t.c_str()); }
static bool g_mouse = false;   // the pointer was used last, not the controller: only then does what lies under it light up (main loop)
static bool lit() { return (g_mouse && ImGui::IsItemHovered()) || ImGui::IsItemFocused(); }
static void shade(ImDrawList *dl, int v0, ImVec2 a, ImVec2 b, ImU32 c0, ImU32 c1) {   // what was drawn since v0 in a gradient from corner a to corner b; its transparency kept
    float dx = b.x - a.x, dy = b.y - a.y, l = std::max(1.f, dx * dx + dy * dy);
    for (int i = v0; i < dl->VtxBuffer.Size; i++) { ImDrawVert &v = dl->VtxBuffer[i]; float t = std::clamp(((v.pos.x - a.x) * dx + (v.pos.y - a.y) * dy) / l, 0.f, 1.f); v.col = (mix(c0, c1, t) & 0x00FFFFFF) | (v.col & 0xFF000000); }
}
static void grad_rect(ImDrawList *dl, ImVec2 a, ImVec2 b, float round, float al = 1) { int v0 = dl->VtxBuffer.Size; dl->AddRectFilled(a, b, alpha(IM_COL32_WHITE, al), round); shade(dl, v0, a, b, C_G0, C_G1); }
static void ring(ImDrawList *dl, ImVec2 a, ImVec2 b, float round, float th, float al = 1) {   // the focus: the theme's three colours, wandering round it
    int v0 = dl->VtxBuffer.Size; dl->AddRect(a, b, alpha(IM_COL32_WHITE, al), round, 0, th);
    const float cx = (a.x + b.x) / 2, cy = (a.y + b.y) / 2, tm = (float)std::fmod(ImGui::GetTime(), 1000.0) * 1.1f; const ImU32 g[3] = {mix(C_G0, IM_COL32_WHITE, 0.25f), mix(C_G1, IM_COL32_WHITE, 0.2f), C_G2};
    for (int i = v0; i < dl->VtxBuffer.Size; i++) {
        ImDrawVert &v = dl->VtxBuffer[i]; float t = std::atan2((v.pos.y - cy) / std::max(1.f, b.y - a.y), (v.pos.x - cx) / std::max(1.f, b.x - a.x)) / 6.2831853f + 0.5f + tm / 6.2831853f; t = (t - std::floor(t)) * 3;
        int k = std::min(2, (int)t); v.col = (mix(g[k], g[(k + 1) % 3], t - k) & 0x00FFFFFF) | (v.col & 0xFF000000);
    }
}
static void glow(ImDrawList *dl, ImVec2 a, ImVec2 b, float round, ImU32 col, float spread, float al) {   // light falling off round a card
    enum { ARC = 9, N = ARC * 4, RINGS = 6 }; const ImVec2 uv = ImGui::GetFontTexUvWhitePixel(), c[4] = {ImVec2(b.x - round, b.y - round), ImVec2(a.x + round, b.y - round), ImVec2(a.x + round, a.y + round), ImVec2(b.x - round, a.y + round)};
    dl->PrimReserve((RINGS - 1) * N * 6, RINGS * N); const unsigned at = dl->_VtxCurrentIdx;   // one smooth band of rings, each fainter
    for (int k = 0; k < RINGS; k++) { float t = k / (float)(RINGS - 1), rr = round + spread * t, f = (1 - t) * (1 - t);
        for (int q = 0; q < N; q++) { float g = (q / ARC + (q % ARC) / (float)(ARC - 1)) * 1.5707963f; dl->PrimWriteVtx(ImVec2(c[q / ARC].x + std::cos(g) * rr, c[q / ARC].y + std::sin(g) * rr), uv, alpha(col, std::min(1.f, al * 1.9f) * f)); } }
    for (int k = 0; k < RINGS - 1; k++) for (int q = 0; q < N; q++) { unsigned v0 = at + k * N + q, v1 = at + k * N + (q + 1) % N; for (unsigned v : {v0, v1, v1 + N, v0, v1 + N, v0 + N}) dl->PrimWriteIdx((ImDrawIdx)v); }
}
static void glass(ImDrawList *dl, ImVec2 a, ImVec2 b, float round, ImU32 fill) {   // a card or panel: the sky through it, brighter at the top, a thin edge
    int v0 = dl->VtxBuffer.Size; dl->AddRectFilled(a, b, fill, round); shade(dl, v0, a, ImVec2(a.x, b.y), mix(fill, IM_COL32_WHITE, 0.07f), fill);
    dl->AddRect(a, b, C_EDGE, round, 0, std::max(1.f, px(1.5f)));
}
static void row_bg(ImDrawList *dl, ImVec2 a, ImVec2 b, bool on, float round = 18) {
    glass(dl, a, b, px(round), on ? C_CARD_HI : C_CARD); float t = px(3); if (on) ring(dl, ImVec2(a.x + t / 2, a.y + t / 2), ImVec2(b.x - t / 2, b.y - t / 2), px(round), t);
}
static void chevron(ImDrawList *dl, ImVec2 c, float r, int dir, ImU32 col) { ImVec2 p[3] = {ImVec2(c.x - dir * r * 0.5f, c.y - r), ImVec2(c.x + dir * r * 0.5f, c.y), ImVec2(c.x - dir * r * 0.5f, c.y + r)}; dl->AddPolyline(p, 3, col, 0, px(3)); }

// ---------- the sky ----------
// Behind every screen. The nebula and its small stars are painted once (a tenth of a second or so), then moved very slowly; the bright stars twinkle, and now and then one falls
static uint32_t hash2(int x, int y, uint32_t s) { uint32_t h = (uint32_t)x * 374761393u + (uint32_t)y * 668265263u + s * 2246822519u; h = (h ^ (h >> 13)) * 1274126177u; return h ^ (h >> 16); }
static float noise2(float x, float y, uint32_t s) {
    int xi = (int)std::floor(x), yi = (int)std::floor(y); float fx = x - xi, fy = y - yi; fx = fx * fx * (3 - 2 * fx); fy = fy * fy * (3 - 2 * fy);
    auto v = [&](int i, int j) { return (hash2(xi + i, yi + j, s) & 0xFFFF) / 65535.f; };
    return (v(0, 0) * (1 - fx) + v(1, 0) * fx) * (1 - fy) + (v(0, 1) * (1 - fx) + v(1, 1) * fx) * fy;
}
static float fbm(float x, float y, uint32_t s, int oct) { float v = 0, a = 0.5f; for (int i = 0; i < oct; i++) { v += a * noise2(x, y, s + i); float nx = x * 1.6f + y * 1.2f, ny = y * 1.6f - x * 1.2f; x = nx; y = ny; a *= 0.5f; } return v; }
static float sstep(float a, float b, float x) { x = std::clamp((x - a) / (b - a), 0.f, 1.f); return x * x * (3 - 2 * x); }
static SDL_Texture *sky_paint() {
    enum { GW = 384, GH = 216, K = 5, SW = GW * K, SH = GH * K };
    const bool galaxy = ui_theme() == "galaxy"; auto rgb = [](ImU32 c, float *o) { for (int k = 0; k < 3; k++) o[k] = (float)(c >> (8 * k) & 255); };
    float base[3], n0[3], n1[3], n2[3]; rgb(C_BG, base);
    if (galaxy) { rgb(IM_COL32(104, 62, 214, 255), n0); rgb(IM_COL32(214, 66, 160, 255), n1); rgb(IM_COL32(44, 128, 226, 255), n2); }
    else { rgb(mix(C_ACCENT, C_BG, 0.45f), n0); rgb(mix(C_ACCENT, C_BG, 0.25f), n1); rgb(C_CARD_HI, n2); }
    const float gain = galaxy ? 1.f : 0.45f; std::vector<float> f((size_t)(GW + 1) * (GH + 1) * 3), lum((size_t)(GW + 1) * (GH + 1));
    for (int y = 0; y <= GH; y++) for (int x = 0; x <= GW; x++) {
        float u = (float)x / GH, v = (float)y / GH, wx = fbm(u * 2.1f + 3, v * 2.1f, 11, 4), wy = fbm(u * 2.1f, v * 2.1f + 7, 23, 4);
        float d = fbm(u * 2.4f + wx * 1.7f, v * 2.4f + wy * 1.7f, 37, 6), e = fbm(u * 3.4f - wy * 1.4f + 9, v * 3.4f + wx, 53, 5), dust = fbm(u * 4.2f + wx * 2.2f, v * 4.2f - wy * 2, 71, 6);
        float along = (v - 0.50f) + (u - 0.89f) * 0.42f, band = std::exp(-along * along * 6.5f);   // the milky way: from the lower left to the upper right
        float a = sstep(0.38f, 0.80f, d) * (0.20f + 0.95f * band), b = sstep(0.42f, 0.78f, e) * band, c = sstep(0.36f, 0.78f, 1 - d) * (0.28f + 0.35f * (1 - band));
        float dark = 1 - 0.72f * sstep(0.46f, 0.70f, dust) * band, core = std::exp(-((u - 1.36f) * (u - 1.36f) * 5 + (v - 0.27f) * (v - 0.27f) * 11));
        size_t i = (size_t)y * (GW + 1) + x; lum[i] = band;
        for (int k = 0; k < 3; k++) f[i * 3 + k] = base[k] * (0.75f + 0.3f * band) + gain * dark * (n0[k] * a * 0.50f + n1[k] * b * 0.34f + n2[k] * c * 0.22f + (n1[k] * 0.55f + 95) * core * (0.10f + 0.28f * a));
    }
    std::vector<ImU32> o((size_t)SW * SH);
    for (int y = 0; y < SH; y++) {
        int gy = y / K; float fy = (y % K) / (float)K; const float edge = 1 - 0.38f * sstep(0.55f, 1.05f, std::fabs(y / (float)SH - 0.5f) * 2);
        for (int x = 0; x < SW; x++) {
            int gx = x / K; float fx = (x % K) / (float)K, dth = (hash2(x, y, 5) & 255) / 255.f - 0.5f; const float *p = &f[((size_t)gy * (GW + 1) + gx) * 3], *q = p + (GW + 1) * 3; int c[3];
            for (int k = 0; k < 3; k++) c[k] = (int)std::clamp(((p[k] * (1 - fx) + p[k + 3] * fx) * (1 - fy) + (q[k] * (1 - fx) + q[k + 3] * fx) * fy) * edge + 0.5f + dth, 0.f, 255.f);   // dithered: no bands in the dark
            o[(size_t)y * SW + x] = IM_COL32(c[0], c[1], c[2], 255);
        }
    }
    for (int i = 0; i < 5200; i++) {   // small stars, more of them along the band
        int x = 1 + (int)(hash2(i, 1, 91) % (SW - 2)), y = 1 + (int)(hash2(i, 2, 91) % (SH - 2)); float r = (hash2(i, 3, 91) & 0xFFFF) / 65535.f;
        if ((hash2(i, 4, 91) & 0xFFFF) / 65535.f > 0.22f + 0.78f * lum[(size_t)(y / K) * (GW + 1) + x / K]) continue;
        float br = 0.16f + 0.84f * std::pow(r, 7.f); uint32_t hue = hash2(i, 5, 91) % 10; const ImU32 col = hue < 2 ? IM_COL32(255, 214, 186, 255) : hue < 5 ? IM_COL32(178, 204, 255, 255) : IM_COL32(245, 240, 255, 255);
        auto put = [&](int px_, int py, float k) { ImU32 &d = o[(size_t)py * SW + px_]; d = mix(d, col, std::min(1.f, k)); };
        put(x, y, br); if (br > 0.4f) for (int k = 0; k < 4; k++) put(x + (k == 0) - (k == 1), y + (k == 2) - (k == 3), br * 0.38f);
    }
    return make_texture(SW, SH, o.data());
}
static void star_glow(ImDrawList *dl, ImVec2 c, float r, ImU32 col, float al) {   // a soft disc: bright in the middle, nothing at its edge
    const int n = 18; dl->PrimReserve(n * 3, n + 1); ImDrawIdx b = (ImDrawIdx)dl->_VtxCurrentIdx; const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
    dl->PrimWriteVtx(c, uv, alpha(col, al)); for (int i = 0; i < n; i++) { float a = i * 6.2831853f / n; dl->PrimWriteVtx(ImVec2(c.x + std::cos(a) * r, c.y + std::sin(a) * r), uv, alpha(col, 0)); }
    for (int i = 0; i < n; i++) { dl->PrimWriteIdx(b); dl->PrimWriteIdx((ImDrawIdx)(b + 1 + i)); dl->PrimWriteIdx((ImDrawIdx)(b + 1 + (i + 1) % n)); }
}
static SDL_Texture *g_sky = nullptr;
static std::string g_tone_icon, g_tone_tid;   // the game the cursor is on (or was last): its cover tints the sky, and the bottom screen shows it
static bool g_tone_soft = false;   // the game page has its own picture behind it
static void tone_at(const Game &g) { g_tone_icon = g.icon_path; g_tone_tid = g.tid; }
static void sky_draw() {
    SDL_Texture *&t = g_sky; static std::string of; std::string now = ui_theme(); if (!t || of != now) { if (t) SDL_DestroyTexture(t); t = sky_paint(); of = now; }
    ImDrawList *dl = ImGui::GetBackgroundDrawList(); ImVec2 ds = ImGui::GetIO().DisplaySize; const bool move = C.get("sky_motion", "1") == "1"; const float tm = move ? (float)std::fmod(ImGui::GetTime(), 36000.0) : 3.f;
    const float scale = std::max(ds.x / 1920.f, ds.y / 1080.f) * 1.07f, w = 1920 * scale, h = 1080 * scale; ImVec2 c(ds.x / 2 + std::sin(tm * 0.021f) * (w - ds.x) * 0.45f, ds.y / 2 + std::cos(tm * 0.017f) * (h - ds.y) * 0.45f);
    if (t) dl->AddImage((ImTextureID)(intptr_t)t, ImVec2(c.x - w / 2, c.y - h / 2), ImVec2(c.x + w / 2, c.y + h / 2));
    {   // the colours of the game's cover, far out of focus: they come and go slowly
        static std::map<std::string, float> on; const bool want = C.get("sky_cover", "1") == "1"; if (want && !g_tone_icon.empty() && g_mood.count(g_tone_icon)) on.emplace(g_tone_icon, 0.f); const float step = std::min(0.1f, ImGui::GetIO().DeltaTime) / 0.7f;
        for (auto i = on.begin(); i != on.end();) { float &k = i->second; k = want && i->first == g_tone_icon ? std::min(1.f, k + step) : k - step; auto m = g_mood.find(i->first); if (k <= 0 || m == g_mood.end()) { i = on.erase(i); continue; }
            const float e = k * k * (3 - 2 * k), side = ds.x * 1.1f; if (m->second.blur) dl->AddImage((ImTextureID)(intptr_t)m->second.blur, ImVec2(ds.x / 2 - side / 2, ds.y / 2 - side / 2), ImVec2(ds.x / 2 + side / 2, ds.y / 2 + side / 2), ImVec2(0, 0), ImVec2(1, 1), alpha(IM_COL32_WHITE, (g_tone_soft ? 0.08f : 0.22f) * e)); ++i; }
    }
    for (int i = 0; i < 64; i++) {   // nearer: they drift by, and twinkle each at its own pace
        auto rnd = [&](int k) { return (hash2(i, k, 173) & 0xFFFF) / 65535.f; };
        float sp = 0.6f + 2.2f * rnd(4), x = std::fmod(rnd(1) * (ds.x + 40) + tm * sp * S, ds.x + 40) - 20, y = rnd(2) * ds.y, tw = 0.5f + 0.5f * std::sin(tm * (0.5f + 1.5f * rnd(3)) + rnd(5) * 6.28f), big = rnd(6); if (y < px(110)) big *= 0.8f;   // no bright one behind the headings
        float al = (0.22f + 0.6f * tw) * (big > 0.86f ? 1.f : 0.7f), r = px(big > 0.86f ? 2.3f : 1.4f); ImU32 col = rnd(7) < 0.35f ? mix(C_G2, IM_COL32_WHITE, 0.55f) : rnd(7) < 0.6f ? mix(C_G1, IM_COL32_WHITE, 0.6f) : IM_COL32_WHITE; col |= 0xFF000000;
        star_glow(dl, ImVec2(x, y), r * (big > 0.86f ? 7 : 4), col, al * 0.42f); dl->AddCircleFilled(ImVec2(x, y), r, alpha(col, al), 10);
        if (big > 0.86f) { float l = r * (3 + 3 * tw); dl->AddLine(ImVec2(x - l, y), ImVec2(x + l, y), alpha(col, al * 0.2f), 1); dl->AddLine(ImVec2(x, y - l), ImVec2(x, y + l), alpha(col, al * 0.2f), 1); }
    }
    if (move) {   // a shooting star every 17 seconds
        const float every = 17, len = 1.1f; int n = (int)(tm / every); float k = (tm - n * every - 6) / len;
        if (k > 0 && k < 1) {
            auto rnd = [&](int q) { return (hash2(n, q, 311) & 0xFFFF) / 65535.f; }; float x0 = ds.x * (0.25f + 0.7f * rnd(1)), y0 = ds.y * 0.32f * rnd(2), go = px(760) * k, fade = std::sin(k * 3.14159f), tail = px(230) * fade;
            ImVec2 dir(-0.87f, 0.49f), p(x0 + dir.x * go, y0 + dir.y * go); const int n2 = 16;
            for (int i = 0; i < n2; i++) { float a = i / (float)n2, b = (i + 1) / (float)n2; dl->AddLine(ImVec2(p.x - dir.x * tail * a, p.y - dir.y * tail * a), ImVec2(p.x - dir.x * tail * b, p.y - dir.y * tail * b), IM_COL32(235, 228, 255, (int)(210 * fade * (1 - a) * (1 - a))), px(2.6f) * (1 - a) + 0.6f); }
            star_glow(dl, p, px(16), IM_COL32(220, 210, 255, 255), 0.7f * fade);
        }
    }
}
static void draw_logo(ImDrawList *dl, ImVec2 c, float r);
static void draw_peanut(ImDrawList *dl, ImVec2 c, float r, ImU32 col) {   // the mark: a peanut shell, tilted, two lobes with a waist, a little texture
    float ang = -0.5f, ca = std::cos(ang), sa = std::sin(ang);
    auto P_ = [&](float x, float y) { return ImVec2(c.x + (x * ca - y * sa) * r, c.y + (x * sa + y * ca) * r); };
    dl->AddCircleFilled(P_(-0.42f, 0.f), r * 0.56f, col, 40);
    dl->AddCircleFilled(P_(0.44f, 0.f), r * 0.52f, col, 40);
    dl->AddCircleFilled(P_(0.0f, 0.f), r * 0.40f, col, 40);
    ImU32 dot = alpha(C_BG, 70 / 255.f);
    const float d[][2] = {{-0.62f, -0.18f}, {-0.40f, 0.16f}, {-0.22f, -0.22f}, {0.30f, 0.16f}, {0.52f, -0.20f}, {0.66f, 0.12f}};
    for (auto &q : d) dl->AddCircleFilled(P_(q[0], q[1]), r * 0.07f, dot, 12);
    dl->AddCircleFilled(P_(-0.52f, -0.30f), r * 0.12f, IM_COL32(255, 255, 255, 50), 16);
}
static void draw_logo(ImDrawList *dl, ImVec2 c, float r) {   // the peanut as a planet: a ring round it, the near half in front
    const float rx = r * 1.5f, ry = r * 0.40f, rot = -0.42f, cs = std::cos(rot), sn = std::sin(rot); auto at = [&](float a) { float x = std::cos(a) * rx, y = std::sin(a) * ry; return ImVec2(c.x + x * cs - y * sn, c.y + x * sn + y * cs); };
    auto half = [&](float from, float al) { ImVec2 p[29]; for (int i = 0; i < 29; i++) p[i] = at(from + 3.14159f * i / 28); int v0 = dl->VtxBuffer.Size; dl->AddPolyline(p, 29, alpha(IM_COL32_WHITE, al), 0, std::max(1.5f, r * 0.11f)); shade(dl, v0, ImVec2(c.x - rx, c.y), ImVec2(c.x + rx, c.y), C_G2, mix(C_G1, IM_COL32_WHITE, 0.2f)); };
    star_glow(dl, c, r * 1.9f, C_ACCENT, 0.22f); half(3.14159f, 0.45f); draw_peanut(dl, c, r * 0.86f, IM_COL32(236, 184, 92, 255)); half(0, 1.f);
}
static void button_glyph(ImDrawList *dl, ImVec2 c, float r, const char *label, ImU32 bg) {
    ImVec2 ts = text_size(F_SEMI, 18, label); const float e = std::max(0.f, ts.x / 2 + px(8) - r);   // a longer name (L1/R1): a pill
    if (e > 0) dl->AddRectFilled(ImVec2(c.x - r - e, c.y - r), ImVec2(c.x + r + e, c.y + r), bg, r); else dl->AddCircleFilled(c, r, bg, 40); text_at(dl, F_SEMI, 18, ImVec2(c.x - ts.x / 2, c.y - ts.y / 2), C_BG, label);
}
static void pill(ImDrawList *dl, ImVec2 p, const char *s, ImU32 fg, ImU32 bg) {
    ImVec2 ts = text_size(F_SEMI, 18, s); ImVec2 q(p.x + ts.x + px(24), p.y + ts.y + px(10));
    dl->AddRectFilled(p, q, bg, px(100)); text_at(dl, F_SEMI, 18, ImVec2(p.x + px(12), p.y + px(5)), fg, s);
}

static Snd g_snd = Snd::None; static double g_snd_at = -9;   // the sound this frame asks for, played once at its end (main loop)
static void restore_focus();
static bool nav_button(const char *id, ImVec2 size) {
    // Custom rows draw their own focus outline. Keep ImGui's for standard buttons.
    ImGui::PushStyleColor(ImGuiCol_NavCursor, IM_COL32(0, 0, 0, 0));
    bool pressed = ImGui::InvisibleButton(id, size, ImGuiButtonFlags_EnableNav);
    ImGui::PopStyleColor();
    restore_focus();
    if (pressed && g_snd != Snd::Back) g_snd = Snd::Select;
    return pressed;
}

// A big button: accent (primary) or plain. Returns true when pressed (click, tap, A on the controller)
static bool big_button(const char *label, float w, bool primary = false, bool enabled = true) {
    ImGui::PushFont(F_SEMI, px(26));
    ImGui::BeginDisabled(!enabled);
    for (ImGuiCol k : {ImGuiCol_Button, ImGuiCol_ButtonHovered, ImGuiCol_ButtonActive, ImGuiCol_NavCursor}) ImGui::PushStyleColor(k, ImVec4(0, 0, 0, 0));   // drawn here, under its text
    ImGui::PushStyleColor(ImGuiCol_Text, v4(primary ? C_ON_FILL : C_TEXT));
    ImDrawList *dl = ImGui::GetWindowDrawList(); dl->ChannelsSplit(2); dl->ChannelsSetCurrent(1);
    bool r = ImGui::Button(label, ImVec2(w, px(68)));
    dl->ChannelsSetCurrent(0);
    { ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax(); const bool on = enabled && lit(), down = on && ImGui::IsItemActive(); const float rd = px(20), t = px(3); if (down) { a.x += t; a.y += t / 2; b.x -= t; b.y -= t / 2; }
      if (primary) { grad_rect(dl, a, b, rd, enabled ? 1.f : 0.32f); int v0 = dl->VtxBuffer.Size; dl->AddRectFilled(a, b, IM_COL32(255, 255, 255, on ? 62 : 34), rd); for (int i = v0; i < dl->VtxBuffer.Size; i++) if (dl->VtxBuffer[i].pos.y > (a.y + b.y) / 2) dl->VtxBuffer[i].col &= 0x00FFFFFF;   // light from above
                     if (on) dl->AddRect(ImVec2(a.x + t / 2, a.y + t / 2), ImVec2(b.x - t / 2, b.y - t / 2), alpha(IM_COL32_WHITE, 0.92f), rd, 0, t); }
      else { glass(dl, a, b, rd, enabled ? (on ? C_CARD_HI : C_CARD) : alpha(C_CARD, 0.3f)); if (on) ring(dl, ImVec2(a.x + t / 2, a.y + t / 2), ImVec2(b.x - t / 2, b.y - t / 2), rd, t); } }
    dl->ChannelsMerge();
    if (r && enabled) g_snd = Snd::Select;
    if (enabled) restore_focus();
    ImGui::PopStyleColor(5);
    ImGui::EndDisabled(); ImGui::PopFont();
    return r && enabled;
}

// ---------- state ----------
enum class Screen { Prepare, Setup, Library, Game, Build, Settings, GameSettings, Browser, Log, Miis, MiiEdit, Amiibo, AmiiboAdd, Who, Players, PlayerEdit, Pictures, PhotoCut, Queue, Storage, Shots, Shot, Buttons, Best, Cheats, Companions, Kits, Journal, Find, Show, GameShelves, ShelfName, Dlc, Check, Place, Mods, ModPage, ModFind };
static std::vector<Screen> g_stack;
static Screen cur() { return g_stack.empty() ? Screen::Library : g_stack.back(); }
// Remember the source control by stable widget ID, even if the library reorders.
static bool g_message_open = false;
static std::map<Screen, ImGuiID> return_to;
static ImGuiID restore_id;
static void go(Screen s) {
    if (!g_stack.empty() && !g_message_open) return_to[cur()] = ImGui::GetCurrentContext()->NavId;
    g_stack.push_back(s);
}
static void back() { if (g_stack.size() > 1) { g_stack.pop_back(); g_snd = Snd::Back; } }
static std::string g_sel_tid;              // the game the Game page shows
static std::shared_ptr<Job> g_job;         // the build or setup job on screen
static std::string g_job_tid;              // the game it builds
static bool g_dim = false;                 // the screen kept dark during a build (Screen off); any input wakes it
static bool g_quit_request = false;        // Exit (the library's button)

static std::string g_message, g_message_title;
static std::string g_log_path, g_log_text;
static std::function<void()> g_steam_run;   // waiting for Steam to close (a job)
static pid_t g_play_pid = -1; static std::string g_play_log; static double g_play_start = 0; static std::string g_play_name;
static SDL_Window *W;
static bool g_focus_first = true;          // put the controller's cursor on the first item of a new screen
static std::vector<Mii> g_miis; static int g_mii_at = -1; static bool g_miis_loaded = false; static std::string g_mii_section = "Profile";

static std::string g_confirm_label; static std::function<void()> g_confirm;   // a second button on the message box
static void message(const std::string &title, const std::string &text) { g_message_title = title; g_message = text; g_message_open = true; g_confirm = nullptr; if (g_snd == Snd::None) g_snd = Snd::Note; }
static void confirm(const std::string &title, const std::string &text, const std::string &yes, std::function<void()> on_yes) { message(title, text); g_confirm_label = yes; g_confirm = std::move(on_yes); }

// ---------- the file browser (a page of its own: works with the controller, in Game Mode and on the desktop alike) ----------
struct Browser { std::string title, cwd; bool dirs = false; std::vector<std::string> exts; std::function<void(const std::string &)> pick; } B;
static void browse(const std::string &title, const std::string &start, bool dirs, std::vector<std::string> exts, std::function<void(const std::string &)> pick) {
    B.title = title; B.dirs = dirs; B.exts = std::move(exts); B.pick = std::move(pick);
    B.cwd = is_dir(start) ? start : is_file(start) ? dirname_of(start) : home();
    go(Screen::Browser); g_focus_first = true;
}

// ---------- a player's picture: a disc of their colour with their initial ----------
static ImU32 player_colour(int i) { uint32_t c = player_rgb(i); return IM_COL32(c >> 16 & 255, c >> 8 & 255, c & 255, 255); }
struct Face { SDL_Texture *big = nullptr, *small = nullptr; };   // a picture for discs of any size: a small one drawn from the big would sparkle
static std::vector<SDL_Texture *> g_tex_gone;   // freed once the frame that may still draw them is out
static SDL_Texture *texture_of(const Picture &p) {
    SDL_Texture *t = SDL_CreateTexture(R, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, p.w, p.h);
    if (t) { SDL_UpdateTexture(t, nullptr, p.rgba.data(), p.w * 4); SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND); SDL_SetTextureScaleMode(t, SDL_SCALEMODE_LINEAR); }
    return t;
}
static Face face_of(const Picture &p) { return {texture_of(p), texture_of(picture_cut(p, 0, 0, (float)p.w, 72))}; }
static void face_free(Face &f) { if (f.big) g_tex_gone.push_back(f.big); if (f.small) g_tex_gone.push_back(f.small); f = Face(); }
static const Face *player_face(const Player &p) {
    static std::map<std::string, Face> have; if (p.picture.empty()) return nullptr;
    auto it = have.find(p.picture);
    if (it == have.end()) { Picture a; Face f; if (picture_read(player_picture_path(p), a)) f = face_of(a); it = have.emplace(p.picture, f).first; }
    return it->second.big ? &it->second : nullptr;
}
static void draw_player(ImDrawList *dl, ImVec2 c, float r, const std::string &name, int colour, const Face *face) {
    const ImU32 col = player_colour(colour), lo = mix(col, IM_COL32(0, 0, 0, 255), 0.34f), hi = mix(col, IM_COL32(255, 255, 255, 255), 0.16f);
    int seg = r > px(40) ? 96 : 48, v0 = dl->VtxBuffer.Size;
    dl->AddCircleFilled(c, r, IM_COL32_WHITE, seg);
    for (int i = v0; i < dl->VtxBuffer.Size; i++) {   // lit from the top left, the soft edge's transparency kept
        ImDrawVert &v = dl->VtxBuffer[i]; float t = std::clamp(((v.pos.x - c.x) * 0.4f + (v.pos.y - c.y)) / (r * 2.2f) + 0.5f, 0.f, 1.f);
        v.col = (mix(hi, lo, t) & 0x00FFFFFF) | (v.col & 0xFF000000);
    }
    if (face && face->big) {
        SDL_Texture *t = r < 48 && face->small ? face->small : face->big;
        dl->AddImageRounded((ImTextureID)(intptr_t)t, ImVec2(c.x - r, c.y - r), ImVec2(c.x + r, c.y + r), ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, r); return;
    }
    size_t n = 1; while (n < name.size() && ((unsigned char)name[n] & 0xC0) == 0x80) n++;
    std::string in = name.empty() ? "?" : name.substr(0, n); if (in.size() == 1) in[0] = (char)toupper((unsigned char)in[0]);
    float sz = r / std::max(S, 0.01f) * 1.02f; ImVec2 ts = text_size(F_DISP, sz, in.c_str());
    text_at(dl, F_DISP, sz, ImVec2(c.x - ts.x / 2, c.y - ts.y / 2), IM_COL32(255, 255, 255, 245), in.c_str());
}
static void draw_player(ImDrawList *dl, ImVec2 c, float r, const Player &p) { draw_player(dl, c, r, p.label(), p.colour, player_face(p)); }
static std::string fit_text(ImFont *f, float size, std::string s, float w) {   // cut with an ellipsis where it is too long
    if (text_size(f, size, s.c_str()).x <= w) return s;
    while (!s.empty() && text_size(f, size, (s + "\u2026").c_str()).x > w) { do s.pop_back(); while (!s.empty() && ((unsigned char)s.back() & 0xC0) == 0x80); if (!s.empty() && (unsigned char)s.back() >= 0xC0) s.pop_back(); }
    return trim(s) + "\u2026";
}

// ---------- frame pieces ----------
static void topbar(const char *subtitle) {
    ImDrawList *dl = ImGui::GetWindowDrawList(); ImVec2 o = ImGui::GetWindowPos(); float w = ImGui::GetWindowWidth();
    bool library = cur() == Screen::Library;
    const char *heading = library ? "Library" : (subtitle && *subtitle ? subtitle : "Peanuts Native");
    draw_logo(dl, ImVec2(o.x + px(86), o.y + px(59)), px(27));
    std::string meta = (isdigit((unsigned char)P.version[0]) ? "v" : "") + P.version;
    ImVec2 vs = text_size(F_SEMI, 23, meta.c_str());
    SDL_Texture *me = texture(rustendo_picture());   // signed in to Rustendo: the player's profile picture, in the corner
    float edge = o.x + w - px(56) - (me ? px(78) : 0), right = edge - vs.x, meta_x = right;
    if (me) { ImVec2 c(o.x + w - px(56) - px(29), o.y + px(59)); float r = px(29);
              dl->AddImageRounded((ImTextureID)(intptr_t)me, ImVec2(c.x - r, c.y - r), ImVec2(c.x + r, c.y + r), ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, r); dl->AddCircle(c, r, alpha(C_ACCENT, 0.8f), 48, px(2)); }
    if (library && players().size() > 1) {   // several players: whose saves games start with, beside the version
        Player who = player_now(); std::string n = fit_text(F_SEMI, 23, who.label(), px(260)); ImVec2 ns = text_size(F_SEMI, 23, n.c_str());
        float cw = ns.x + px(78), x1 = right - px(24), x0 = x1 - cw;
        glass(dl, ImVec2(x0, o.y + px(34)), ImVec2(x1, o.y + px(84)), px(25), C_CARD); draw_player(dl, ImVec2(x0 + px(26), o.y + px(59)), px(20), who);
        text_at(dl, F_SEMI, 23, ImVec2(x0 + px(56), o.y + px(59) - ns.y / 2), C_TEXT, n.c_str()); right = x0; meta_x = edge - vs.x; }
    text_at(dl, F_SEMI, 21, ImVec2(meta_x, o.y + px(47)), C_FAINT, meta.c_str());
    dl->PushClipRect(o, ImVec2(right - px(32), o.y + px(100)), true);
    { int v0 = dl->VtxBuffer.Size; ImVec2 hs = text_size(F_DISP, 46, heading), h0(o.x + px(144), o.y + px(34)); text_at(dl, F_DISP, 46, h0, C_TEXT, heading); shade(dl, v0, h0, ImVec2(h0.x + hs.x, h0.y + hs.y), IM_COL32_WHITE, mix(C_ACCENT_SOFT, IM_COL32_WHITE, 0.15f)); }
    if (library && subtitle)
        text_at(dl, F_REG, 24, ImVec2(o.x + px(170) + text_size(F_DISP, 46, heading).x, o.y + px(49)), C_DIM, subtitle);
    dl->PopClipRect();
    ImGui::SetCursorPosY(px(124)); ImGui::Dummy(ImVec2(0, 0)); ImGui::SetCursorPosY(px(124));
}
static void hints(std::initializer_list<std::pair<const char *, const char *>> items) {
    ImDrawList *dl = ImGui::GetForegroundDrawList(); ImVec2 ds = ImGui::GetIO().DisplaySize;
    float y = ds.y - px(48), x = ds.x - px(48);
    std::vector<std::pair<const char *, const char *>> v(items); std::reverse(v.begin(), v.end());
    dl->AddRectFilled(ImVec2(0, ds.y - px(88)), ds, C_PANEL);
    { ImVec2 a(0, ds.y - px(88)), b(ds.x, ds.y - px(86)), m(ds.x / 2, b.y); ImU32 c = alpha(C_ACCENT, 0.55f), z = alpha(C_ACCENT, 0); dl->AddRectFilledMultiColor(a, m, z, c, c, z); dl->AddRectFilledMultiColor(ImVec2(m.x, a.y), b, c, z, z, c); }
    for (auto &it : v) {
        ImVec2 ts = text_size(F_REG, 22, it.second); x -= ts.x; text_at(dl, F_REG, 22, ImVec2(x, y - ts.y / 2), C_DIM, it.second);
        x -= px(30); ImU32 bg = !strcmp(it.first, "A") ? C_OK : !strcmp(it.first, "B") ? C_ERR : !strcmp(it.first, "X") ? IM_COL32(110, 160, 255, 255) : C_ACCENT;
        { float e = std::max(0.f, text_size(F_SEMI, 18, it.first).x / 2 + px(8) - px(18)); x -= e; button_glyph(dl, ImVec2(x, y), px(18), it.first, bg); x -= px(40) + e; }
    }
}
static bool drawing_message;
static bool pad_pressed(ImGuiKey k) { return (!g_message_open || drawing_message) && ImGui::IsKeyPressed(k, false); }
static bool back_pressed() { return pad_pressed(ImGuiKey_GamepadFaceRight) || pad_pressed(ImGuiKey_Escape) || ((!g_message_open || drawing_message) && ImGui::IsMouseClicked(3)); }
// Called right after the widget that should hold the controller's cursor when a screen opens
static void restore_focus() {
    if (restore_id && ImGui::GetItemID() == restore_id) {
        ImGui::SetKeyboardFocusHere(-1);
        restore_id = 0;
        g_focus_first = false;
    }
}
static void focus_here() { if (g_focus_first && !restore_id) { ImGui::SetItemDefaultFocus(); ImGui::SetKeyboardFocusHere(-1); g_focus_first = false; } }

// ---------- Prepare: the build engine copy on first start ----------
static void screen_prepare() {
    topbar("");
    ImVec2 ds = ImGui::GetIO().DisplaySize; ImDrawList *dl = ImGui::GetWindowDrawList();
    if (!g_job) { g_job = prepare_engine_job(); }
    float t = (float)ImGui::GetTime();
    draw_peanut(dl, ImVec2(ds.x / 2, ds.y / 2 - px(80) + std::sin(t * 3) * px(6)), px(70), C_ACCENT);
    std::string ph = g_job->get_phase(); if (ph.empty()) ph = "Getting ready";
    ImVec2 ts = text_size(F_SEMI, 30, ph.c_str()); text_at(dl, F_SEMI, 30, ImVec2((ds.x - ts.x) / 2, ds.y / 2 + px(30)), C_TEXT, ph.c_str());
    const char *sub = "Peanuts Native is setting up its build tools. This happens once per release.";
    ts = text_size(F_REG, 22, sub); text_at(dl, F_REG, 22, ImVec2((ds.x - ts.x) / 2, ds.y / 2 + px(80)), C_DIM, sub);
    float bw = px(520), bx = (ds.x - bw) / 2, by = ds.y / 2 + px(140);
    dl->AddRectFilled(ImVec2(bx, by), ImVec2(bx + bw, by + px(10)), C_CARD, px(5));
    float seg = std::fmod(t * 0.6f, 1.4f) - 0.4f; dl->AddRectFilled(ImVec2(bx + bw * std::max(0.f, seg), by), ImVec2(bx + bw * std::min(1.f, seg + 0.4f), by + px(10)), C_ACCENT, px(5));
    if (g_job->done) {
        if (g_job->rc == 0 && engine_ok()) { g_job.reset(); g_stack.clear(); go((keys_ok() && is_dir(C.get("games_dir"))) ? Screen::Library : Screen::Setup); if (cur() == Screen::Library) LIB.rescan(); }
        else { std::string err; { std::lock_guard<std::mutex> g(g_job->mu); for (auto &l : g_job->lines) err += l + "\n"; }
               message("The build tools could not be set up", "Peanuts Native needs about 1 GB free in your home folder.\n\n" + err + "\nLog: " + g_job->log_path); g_job.reset(); }
    }
}

// ---------- Setup: keys, firmware, games folder ----------
// One card per step, side by side: its number (a tick once done), what it is, where it stands, and its button(s)
static void setup_card_begin(int n, const char *title, const char *text, bool done, const std::string &status, float w, float h) {
    ImGui::BeginChild(title, ImVec2(w, h), ImGuiChildFlags_NavFlattened, ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoScrollbar);
    ImDrawList *dl = ImGui::GetWindowDrawList(); ImVec2 p = ImGui::GetWindowPos();
    glass(dl, p, ImVec2(p.x + w, p.y + h), px(24), C_CARD);
    if (done) dl->AddRect(p, ImVec2(p.x + w, p.y + h), alpha(C_OK, 0.5f), px(24), 0, px(2));
    ImVec2 c(p.x + px(52), p.y + px(56));
    dl->AddCircleFilled(c, px(26), done ? C_OK : C_ACCENT, 40);
    if (done) { dl->AddLine(ImVec2(c.x - px(11), c.y + px(1)), ImVec2(c.x - px(3), c.y + px(9)), C_ON_ACCENT, px(4)); dl->AddLine(ImVec2(c.x - px(3), c.y + px(9)), ImVec2(c.x + px(12), c.y - px(8)), C_ON_ACCENT, px(4)); }
    else { char t[4]; snprintf(t, sizeof t, "%d", n); ImVec2 ts = text_size(F_SEMI, 26, t); text_at(dl, F_SEMI, 26, ImVec2(c.x - ts.x / 2, c.y - ts.y / 2), C_ON_ACCENT, t); }
    text_at(dl, F_SEMI, 30, ImVec2(p.x + px(96), p.y + px(36)), C_TEXT, title);
    text_at(dl, F_REG, 21, ImVec2(p.x + px(28), p.y + px(110)), C_DIM, text, w - px(56));
    if (!status.empty()) {
        dl->PushClipRect(ImVec2(p.x + px(28), p.y), ImVec2(p.x + w - px(28), p.y + h), true);
        text_at(dl, F_SEMI, 20, ImVec2(p.x + px(28), p.y + h - px(196)), done ? C_OK : C_WARN, status.c_str());
        dl->PopClipRect();
    }
    ImGui::SetCursorPosY(h - px(162)); ImGui::Indent(px(24));
}
static void setup_card_end() { ImGui::Unindent(px(24)); ImGui::EndChild(); }
static void screen_setup() {
    topbar("Setup");
    ImVec2 ds = ImGui::GetIO().DisplaySize; float m = px(72), gap = px(28), w = ds.x - 2 * m, cw = (w - 2 * gap) / 3, ch = std::min(px(450), ds.y - px(470));
    ImGui::SetCursorPos(ImVec2(m, px(132)));
    ImGui::PushFont(F_DISP, px(50)); ImGui::TextUnformatted("Welcome"); ImGui::PopFont();
    ImGui::SetCursorPosX(m); ImGui::PushFont(F_REG, px(25)); ImGui::PushStyleColor(ImGuiCol_Text, v4(C_DIM)); ImGui::PushTextWrapPos(m + w);
    ImGui::TextUnformatted("Peanuts Native turns Switch games you own into native apps for this handheld: each game is rebuilt for its own CPU and GPU, with no emulator in between. Set up these three things once.");
    ImGui::PopTextWrapPos(); ImGui::PopStyleColor(); ImGui::PopFont();
    float y = ImGui::GetCursorPosY() + px(26), bw = cw - px(48);

    bool k = keys_ok(); std::string ks = C.get("keys");
    ImGui::SetCursorPos(ImVec2(m, y));
    std::vector<std::string> found = k ? std::vector<std::string>{} : detect_keys();
    setup_card_begin(1, "Your keys", "prod.keys from your own console. Peanuts Native never downloads keys and never sends them anywhere.", k,
                     k ? basename_of(dirname_of(ks)) + "/" + basename_of(ks) : found.empty() ? "Not set" : "Found one on this system", cw, ch);
    if (!found.empty()) { std::string l = "Use " + basename_of(dirname_of(dirname_of(found[0]))) + "'s keys"; if (big_button(l.c_str(), bw, true)) C.set("keys", found[0]); focus_here(); }
    else ImGui::Dummy(ImVec2(bw, px(68)));
    if (big_button(k ? "Choose another file" : "Choose prod.keys", bw, !k && found.empty())) browse("Choose your prod.keys", ks.empty() ? home() : ks, false, {".keys"}, [](const std::string &p) { C.set("keys", p); });
    if (!k && found.empty()) focus_here();
    setup_card_end();

    std::string fw = C.get("firmware"); bool f = is_file(P.data + "/firmware/fonts/standard.ttf");
    ImGui::SetCursorPos(ImVec2(m + cw + gap, y));
    setup_card_begin(2, "Your firmware", "Optional. A firmware dump from your console, as a folder or a .zip: games then show their own fonts and Miis.", f,
                     f ? "Fonts read" : "Not set (games use stand-in fonts)", cw, ch);
    ImGui::Dummy(ImVec2(bw, px(68)));
    ImGui::BeginDisabled(!k);
    if (big_button(f ? "Read another firmware" : "Choose firmware", bw)) browse("Choose your firmware folder or .zip", fw.empty() ? home() : fw, false, {".zip", "/"}, [](const std::string &p) {
        C.set("firmware", p); g_job = extract_fonts_job(p); g_job_tid.clear(); go(Screen::Build); g_focus_first = true; });
    ImGui::EndDisabled();
    setup_card_end();

    std::string gd = C.get("games_dir"); bool g = is_dir(gd);
    ImGui::SetCursorPos(ImVec2(m + 2 * (cw + gap), y));
    setup_card_begin(3, "Your games", "The folder with your dumps: .nsp, .xci, .nsz, .xcz or .nup, with their updates and DLC. Sub-folders count too.", g,
                     g ? gd : "Not set", cw, ch);
    ImGui::Dummy(ImVec2(bw, px(68)));
    if (big_button(g ? "Choose another folder" : "Choose games folder", bw, k && !g)) browse("Choose your games folder", gd.empty() ? home() : gd, true, {}, [](const std::string &p) { C.set("games_dir", p); });
    if (k && !g) focus_here();
    setup_card_end();

    ImGui::SetCursorPos(ImVec2((ds.x - px(560)) / 2, y + ch + px(34)));
    if (big_button("Go to my games", px(560), true, k && g)) { C.set("setup_done", "1"); g_stack.clear(); go(Screen::Library); LIB.rescan(); g_focus_first = true; }
    if (k && g) focus_here();
    hints({{"A", "Select"}});
}

// ---------- Library ----------
static const char *state_text(const Game &g, ImU32 &fg, ImU32 &bg) {
    switch (g.state) {
    case GameState::Ready: fg = C_OK; bg = alpha(C_OK, 0.16f); return "Ready";
    case GameState::NeedsRebuild: fg = C_WARN; bg = alpha(C_WARN, 0.16f); return "Installed · older build";
    case GameState::NeedsBuild: fg = C_ACCENT_SOFT; bg = alpha(C_ACCENT, 0.16f); return g.version_supported ? "Build" : "Build · update?";
    case GameState::Building: fg = C_ACCENT_SOFT; bg = alpha(C_ACCENT, 0.16f); return "Building";
    default: fg = C_DIM; bg = alpha(C_DIM, 0.14f); return "Not supported yet";
    }
}
// ---------- Rustendo: does the game play online ----------
static ImU32 online_colour(RustendoState s) { return s == RustendoState::On ? C_OK : s == RustendoState::No ? C_FAINT : C_WARN; }
static void online_icon(ImDrawList *dl, ImVec2 c, float r, RustendoState s) {   // a globe; struck through while online does not work for the game
    ImU32 col = online_colour(s); float t = std::max(1.f, r * 0.15f);
    dl->AddCircle(c, r, col, 32, t); dl->AddEllipse(c, ImVec2(r * 0.45f, r), col, 0, 24, t); dl->AddLine(ImVec2(c.x - r, c.y), ImVec2(c.x + r, c.y), col, t);
    if (s != RustendoState::No) return;
    float d = r * 1.15f;
    dl->AddLine(ImVec2(c.x - d, c.y + d), ImVec2(c.x + d, c.y - d), C_CARD, t * 4); dl->AddLine(ImVec2(c.x - d, c.y + d), ImVec2(c.x + d, c.y - d), C_DIM, t * 1.4f);
}
// ---------- a newer update of the game (gameupd.cpp) ----------
static bool upd_worth(const GameUpdate &u) { return u.any && u.fit != GameUpdate::NotYet; }
static ImU32 upd_colour(const GameUpdate &u) { return upd_worth(u) ? C_ACCENT_SOFT : C_DIM; }
static void upd_icon(ImDrawList *dl, ImVec2 c, float r, ImU32 col) {   // an arrow up, on a disc
    float t = std::max(1.5f, r * 0.2f), h = r * 0.5f; dl->AddCircleFilled(c, r, alpha(C_BG, 0.86f), 32); dl->AddCircle(c, r, col, 32, std::max(1.f, r * 0.1f));
    ImVec2 p[3] = {ImVec2(c.x - h * 0.85f, c.y - h * 0.1f), ImVec2(c.x, c.y - h), ImVec2(c.x + h * 0.85f, c.y - h * 0.1f)};
    dl->AddPolyline(p, 3, col, 0, t); dl->AddLine(ImVec2(c.x, c.y - h * 0.9f), ImVec2(c.x, c.y + h), col, t);
}
static void draw_cover(ImDrawList *dl, const Game &g, ImVec2 a, ImVec2 b, float rounding) {
    SDL_Texture *t = texture(g.icon_path);
    if (t) dl->AddImageRounded((ImTextureID)(intptr_t)t, a, b, ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, rounding);
    else {
        int v0 = dl->VtxBuffer.Size; dl->AddRectFilled(a, b, IM_COL32_WHITE, rounding); shade(dl, v0, a, b, mix(C_G0, C_BG, 0.62f), mix(C_G1, C_BG, 0.74f));
        std::string ini; for (auto &w : split(g.name, ' ')) if (!w.empty() && isalnum((unsigned char)w[0]) && ini.size() < 2) ini += (char)toupper((unsigned char)w[0]);
        float sz = (b.y - a.y) * 0.32f / S; ImVec2 ts = text_size(F_DISP, sz, ini.c_str());
        text_at(dl, F_DISP, sz, ImVec2((a.x + b.x - ts.x) / 2, (a.y + b.y - ts.y) / 2), alpha(C_ACCENT_SOFT, 0.6f), ini.c_str());
    }
}
static void companions_open(const std::string &tid);   // (below)
static void kits_open(const std::string &tid);
static void mods_open(const Game &g);
static std::string mods_nup(const Game &g);   // ui_mods.inc
static std::atomic<int> g_kshare{0}; static std::string g_kshare_out, g_kshare_why; static int g_kshare_n = 0, g_kshare_play = 0;   // 1: making it, 2: done
static void kit_share_start(const Game &g) { if (g_kshare) return; g_kshare = 1; std::thread([g] { g_kshare_why.clear(); g_kshare_out = kit_share(g, g_kshare_why, g_kshare_n, g_kshare_play); g_kshare = 2; }).detach(); }
static bool g_jo_read = true;   // screen_journal reads its files again
// ---------- updates ----------
static std::atomic<int> g_upd_state{0};   // 0 not checked, 1 checking, 2 a newer one, 3 up to date, 4 could not check
static UpdateInfo g_upd; static std::string g_upd_why; static std::mutex g_upd_mu; static bool g_upd_offered = false;
// Game settings > 60 fps patch: looked up on a thread, answered on the UI's
static struct { std::atomic<int> state{0}; std::string tid, got, why; } g_fpsp;   // 0 idle, 1 looking, 2 answered
static void fps_patch_on(const Game &g) {
    if (g_fpsp.state == 1) return;
    g_fpsp.tid = g.tid; g_fpsp.why.clear(); g_fpsp.state = 1;
    std::thread([g] { g_fpsp.got = fps_patch_get(g, g_fpsp.why); g_fpsp.state = 2; }).detach();
}
static void fps_patch_poll() {
    if (g_fpsp.state != 2 || g_message_open) return;
    g_fpsp.state = 0;
    if (g_fpsp.got == "ok") {
        C.set(g_fpsp.tid + ".fps_patch", "1"); C.set(g_fpsp.tid + ".profile_fps", "1");
        std::string t = "The game runs at up to 60 fps from the next time you play. If something in it goes wrong, turn this off again."; std::string mods;
        for (auto &m : mods_of(g_fpsp.tid)) if (m.enabled && m.code) mods += (mods.empty() ? "" : ", ") + m.name;
        if (!mods.empty()) t += "\n\nThis game also has a code mod on: " + mods + ". If that is a 60 fps mod too, turn it off under Mods and build the game again: use one of the two, not both.";
        message("60 fps patch on", t);
    } else if (g_fpsp.got == "own") message("Nothing to add", "This game already has a 60 fps setting in Peanuts Native: Profile frame rate.");
    else if (g_fpsp.got == "none") message("No patch for this version", "FPSLocker's collection has no 60 fps patch for your version of this game. Another update of the game may have one.");
    else message("The patch could not be used", g_fpsp.why);
}
static void update_check_async() {
    if (g_upd_state == 1) return;
    g_upd_state = 1;
    std::thread([] {
        UpdateInfo u; std::string why; bool ok = update_check(u, why);
        std::lock_guard<std::mutex> l(g_upd_mu);
        if (!ok) { g_upd_why = why; g_upd_state = 4; return; }
        g_upd = u; g_upd_state = version_newer(u.version, P.version) ? 2 : 3;
    }).detach();
}
// ---------- online rooms ----------
static std::atomic<int> g_onl_state{0};   // 0 not asked, 1 asking the router, 2 answered
static OnlineRoom g_onl; static std::mutex g_onl_mu;
static void online_check_async() {
    if (g_onl_state.exchange(1) == 1) return;
    std::string key = online_secret(), manual = C.get("online_address");
    std::thread([key, manual] {
        OnlineRoom o; if (key.empty()) o.note = "This device gave no random numbers for a code."; else o = online_check(key, manual);
        { std::lock_guard<std::mutex> l(g_onl_mu); g_onl = o; } g_onl_state = 2;
    }).detach();
}
static void restart_self() {
    const char *ai = getenv("APPIMAGE");
    if (!ai) return;
    fflush(nullptr);
    execl(ai, ai, (char *)nullptr);
    message("Restart Peanuts Native", std::string("The update is installed. Close Peanuts Native and open it again (") + strerror(errno) + ").");
}
static void update_start() {
    UpdateInfo u; { std::lock_guard<std::mutex> l(g_upd_mu); u = g_upd; }
    std::string why; if (!update_possible(why)) { message("Cannot update here", "Peanuts Native can only update itself when it runs from its AppImage file: " + why + ".\n\nDownload it from github.com/" + update_repo() + "/releases instead."); return; }
    g_job = update_job(u); g_job_tid.clear();
    std::string ver = u.version;
    g_steam_run = [ver] { confirm("Updated to " + ver, "Peanuts Native " + ver + " is installed. Restart now to use it? Your games, settings and Steam shortcuts stay as they are.", "Restart now", [] { restart_self(); }); };
    go(Screen::Build); g_focus_first = true;
}
static void update_offer() {
    UpdateInfo u; { std::lock_guard<std::mutex> l(g_upd_mu); u = g_upd; }
    std::string notes = u.notes.size() > 700 ? u.notes.substr(0, 700) + "…" : u.notes;
    confirm("Update available: " + u.version, "You have " + P.version + ". " + (notes.empty() ? std::string("") : "What's new:\n" + notes + "\n\n") + "The update downloads the new AppImage and puts it in place of this one.",
            "Update now", [] { update_start(); });
}

// ---------- several builds, one after another ----------
struct QueueItem { std::string tid, name, log; int st = 0; bool again = false; };   // st 0: in line, 1: building, 2: ready, 3: failed; again: a ready game built once more
static std::vector<QueueItem> g_queue; static bool g_queue_on = false; static std::shared_ptr<Job> g_queue_job; static std::set<std::string> g_queue_pick;
static std::string queue_state(const std::string &tid) { if (g_queue_on) for (auto &q : g_queue) if (q.tid == tid) return q.st == 0 ? "In line to build" : ""; return ""; }
static int queue_left() { int n = 0; for (auto &q : g_queue) n += q.st < 2; return g_queue_on ? n : 0; }
static bool can_queue(const Game &g) { return g.cat && (g.state == GameState::NeedsBuild || g.state == GameState::NeedsRebuild) && (g.is_nup || !g.base.empty()); }
static void queue_stop() { g_queue_on = false; g_queue.erase(std::remove_if(g_queue.begin(), g_queue.end(), [](const QueueItem &q) { return q.st < 2; }), g_queue.end()); keep_awake(false); }
static void queue_start(const std::vector<Game> &games) {
    g_queue.clear(); for (auto &g : games) g_queue.push_back({g.tid, g.name, "", 0});
    g_queue_on = !g_queue.empty(); g_queue_job.reset(); if (g_queue_on && C.get("queue_awake", "1") == "1") keep_awake(true);
}
// Build on a game's page while something else is being built: it goes in line (the running build is in the list too, so its end is told with the others')
static bool queued(const std::string &tid) { return !queue_state(tid).empty(); }
static void unqueue(const std::string &tid) { g_queue.erase(std::remove_if(g_queue.begin(), g_queue.end(), [&](const QueueItem &q) { return q.tid == tid && q.st == 0; }), g_queue.end()); }
static bool find_game(const std::string &tid, Game &out);
static void queue_add(const Game &g) {
    if (queued(g.tid)) return;
    if (!g_queue_on) {
        g_queue.clear(); g_queue_job.reset(); Game r;
        if (g_job && g_job->running && !g_job_tid.empty() && find_game(g_job_tid, r)) { g_queue.push_back({r.tid, r.name, g_job->log_path, 1}); g_queue_job = g_job; }
        g_queue_on = true; if (C.get("queue_awake", "1") == "1") keep_awake(true);
    }
    g_queue.push_back({g.tid, g.name, "", 0, g.state == GameState::Ready});
}
static void queue_tick() {   // every frame, not while a game has the screen
    if (!g_queue_on) return;
    for (auto &q : g_queue) if (q.st == 1) {
        if (g_queue_job && !g_queue_job->done) return;
        if (g_queue_job && g_queue_job->cancelled) { q.st = 0; break; }   // stopped to make room for a game (the player's own Stop ends the queue): once more
        q.st = g_queue_job && g_queue_job->rc == 0 ? 2 : 3;
        if (g_queue_job && !g_queue_job->taken) { g_queue_job->taken = true; CAT.load_extra(provisional_dir()); LIB.refresh_builds(); }
        g_queue_job.reset(); break;
    }
    if ((g_job && g_job->running) || g_steam_run || LIB.scanning) return;   // (an update, Steam's shortcuts, a rescan: after those)
    for (auto &q : g_queue) if (q.st == 0) {
        Game g; bool found = false; for (auto &x : LIB.snapshot()) if (x.tid == q.tid) { g = x; found = true; }
        if (found && g.state == GameState::Ready && !q.again) { q.st = 2; continue; }
        if (!found || !(can_queue(g) || (q.again && g.cat && (g.is_nup || !g.base.empty())))) { q.st = 3; continue; }
        q.st = 1; g_queue_job = g_job = build_job(g, g.state == GameState::NeedsRebuild); g_job_tid = g.tid; q.log = g_job->log_path; return;
    }
    if (g_message_open) return;
    std::string ok, bad; for (auto &q : g_queue) (q.st == 2 ? ok : bad) += "\n" + q.name;
    g_queue_on = false; keep_awake(false); g_queue.clear();
    message(bad.empty() ? "Everything is built" : ok.empty() ? "The builds did not finish" : "The builds are done", (ok.empty() ? "" : "Ready to play:" + ok) + (ok.empty() || bad.empty() ? "" : "\n\n") + (bad.empty() ? "" : "Not built:" + bad + "\n\nReport a problem on a game's page packs its build log."));
}
// ---------- Report a problem ----------
static std::atomic<int> g_rep_state{0}; static std::string g_rep_out, g_rep_why;   // 1: being made, 2: made (or not)
static void report_start(const std::string &tid, const std::string &name) {
    if (g_rep_state) return; g_rep_state = 1;
    std::string set = report_settings(tid), who = rustendo_signed_in() ? rustendo_name() : std::string();
    std::thread([tid, name, set, who] { g_rep_why.clear(); g_rep_out = report_make(tid, name, set, who, g_rep_why); g_rep_state = 2; }).detach();
}
static void report_poll() {
    if (g_rep_state != 2 || g_message_open) return; g_rep_state = 0;
    if (g_rep_out.empty()) { message("No report was made", g_rep_why); return; }
    struct stat st = {}; stat(g_rep_out.c_str(), &st);
    message("Your report is ready", basename_of(g_rep_out) + " (" + human_size((uint64_t)st.st_size) + ") is in your Downloads folder.\n\nSend that one file with a line about what went wrong. It holds this game's newest log, its bottom screen and build logs, and its settings. Your account names, online codes and sign-ins are taken out.");
}
static std::atomic<int> g_sto_state{0};   // Storage. 0: to be read, 1: reading, 2: read, 3: deleting
static void storage_open() { if (g_sto_state == 2) g_sto_state = 0; go(Screen::Storage); g_focus_first = true; }   // counted each time it is opened
// ---------- small things of the games list ----------
static const std::vector<std::pair<std::string, std::string>> LIB_SORTS = {{"name", "A to Z"}, {"recent", "Recently played"}, {"played", "Most played"}, {"ready", "Ready first"}};
static void sort_step(int d) { g_snd = Snd::Select; std::string v = C.get("library_sort", "name"); int n = (int)LIB_SORTS.size(), at = 0; for (int i = 0; i < n; i++) if (LIB_SORTS[i].first == v) at = i; C.set("library_sort", LIB_SORTS[(at + d + n) % n].first); }
static void star(ImDrawList *dl, ImVec2 c, float r, ImU32 col) {   // a favorite
    for (int i = 0; i < 5; i++) { float a = -1.5707963f + i * 1.2566371f, w = 0.6283185f, q = r * 0.46f;
        ImVec2 p[4] = {c, ImVec2(c.x + std::cos(a - w) * q, c.y + std::sin(a - w) * q), ImVec2(c.x + std::cos(a) * r, c.y + std::sin(a) * r), ImVec2(c.x + std::cos(a + w) * q, c.y + std::sin(a + w) * q)}; dl->AddConvexPolyFilled(p, 4, col); }
}
static bool chip(const char *id, const std::string &t, const char *dim_part = nullptr, float *wide = nullptr) {   // a small button of the strip over the list
    ImVec2 ts = text_size(F_SEMI, 21, t.c_str()), ds = dim_part ? text_size(F_REG, 21, dim_part) : ImVec2(0, 0); float w = ts.x + ds.x + px(44) + (dim_part ? px(8) : 0), h = px(50);
    ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + w, a.y + h); bool pressed = nav_button(id, ImVec2(w, h)); const bool on = lit(); ImDrawList *dl = ImGui::GetWindowDrawList();
    glass(dl, a, b, h / 2, on ? C_CARD_HI : C_CARD); if (on) ring(dl, a, b, h / 2, px(3));
    float x = a.x + px(22); if (dim_part) { text_at(dl, F_REG, 21, ImVec2(x, a.y + (h - ds.y) / 2), C_DIM, dim_part); x += ds.x + px(8); }
    text_at(dl, F_SEMI, 21, ImVec2(x, a.y + (h - ts.y) / 2), on ? C_TEXT : C_ACCENT_SOFT, t.c_str()); if (wide) *wide = w; return pressed;
}

static void request_quit() {
    if (g_job && g_job->running) {
        message("Build in progress", "Finish or cancel the current job before quitting.");
        return;
    }
    confirm("Quit Peanuts Native?", "Return to Steam.", "Quit", [] {
        SDL_Event e{}; e.type = SDL_EVENT_QUIT; SDL_PushEvent(&e);
    });
}
static const ImU32 C_GOLD = IM_COL32(255, 206, 92, 255);
static std::string g_find;                  // what the list is searched for
static void find_open();
static std::string new_dlc_text(const Game &g) { return std::to_string(g.new_dlc) + " new DLC, build again"; }
static int g_cov_at = 0; static float g_cov_pos = 0; static std::string g_cov_tid;
static void library_covers(const std::vector<Game> &games) {   // one large cover, its neighbours beside it, smaller and dimmer; left and right turn them
    const int n = (int)games.size(); if (!n) return;
    { bool there = false; for (int i = 0; i < n; i++) if (games[i].tid == g_cov_tid) { if (g_cov_at != i) { g_cov_at = i; g_cov_pos = (float)i; } there = true; } if (!there) { g_cov_at = std::clamp(g_cov_at, 0, n - 1); g_cov_pos = (float)g_cov_at; } }   // the same game after another order
    const float W0 = ImGui::GetWindowWidth(), H0 = ImGui::GetWindowHeight(), big = std::min(px(560), H0 - px(290)), cx = ImGui::GetWindowPos().x + W0 / 2, cy = ImGui::GetWindowPos().y + px(98) + big / 2;
    ImGui::SetCursorPos(ImVec2(W0 / 2 - big / 2, px(98))); ImGui::PushID("covers"); bool pressed = nav_button("cover", ImVec2(big, big)); focus_here(); const bool on = ImGui::IsItemFocused(), hov = lit(); const ImGuiID id = ImGui::GetItemID(); ImGui::PopID();
    int step = 0;
    if (on && !g_message_open) {
        const ImGuiKey L[] = {ImGuiKey_GamepadDpadLeft, ImGuiKey_LeftArrow, ImGuiKey_GamepadLStickLeft}, Rr[] = {ImGuiKey_GamepadDpadRight, ImGuiKey_RightArrow, ImGuiKey_GamepadLStickRight};
        for (int s : {-1, 1}) for (ImGuiKey k : s < 0 ? L : Rr) { if (ImGui::IsKeyPressed(k, false)) step = (g_cov_at + s + n) % n - g_cov_at; else if (ImGui::IsKeyPressed(k, true) && g_cov_at + s >= 0 && g_cov_at + s < n) step = s; ImGui::SetKeyOwner(k, id); }   // held: stops at the ends
    }
    if (float mw = ImGui::GetIO().MouseWheel; mw != 0 && !g_message_open && ImGui::IsWindowHovered()) step = std::clamp(g_cov_at + (mw < 0 ? 1 : -1), 0, n - 1) - g_cov_at;
    auto place = [&](int i, ImVec2 &a, ImVec2 &b) { float d = i - g_cov_pos, ad = std::fabs(d), k = std::min(1.f, ad), sz = big * (1 - 0.42f * k - 0.05f * std::max(0.f, ad - 1)), x = cx + (d < 0 ? -1 : 1) * (k * big * 0.86f + std::max(0.f, ad - 1) * big * 0.60f); a = ImVec2(x - sz / 2, cy - sz / 2); b = ImVec2(x + sz / 2, cy + sz / 2); return ad; };
    if (!g_message_open && ImGui::IsMouseClicked(0) && ImGui::IsWindowHovered()) for (int i = std::max(0, g_cov_at - 3); i < std::min(n, g_cov_at + 4); i++) { ImVec2 a, b; place(i, a, b); if (i != g_cov_at && ImGui::IsMouseHoveringRect(a, b) && !ImGui::IsMouseHoveringRect(ImVec2(cx - big / 2, cy - big / 2), ImVec2(cx + big / 2, cy + big / 2))) step = i - g_cov_at; }   // a touch on a neighbour
    if (step) { g_cov_at += step; g_snd = Snd::Move; }
    g_cov_tid = games[g_cov_at].tid; const Game &g = games[g_cov_at]; tone_at(g);
    if (std::fabs(g_cov_at - g_cov_pos) > 5) g_cov_pos = g_cov_at - (g_cov_at > g_cov_pos ? 3.f : -3.f);   // from one end to the other: only the last bit
    g_cov_pos += (g_cov_at - g_cov_pos) * std::min(1.f, ImGui::GetIO().DeltaTime * 12); if (std::fabs(g_cov_at - g_cov_pos) < 0.002f) g_cov_pos = (float)g_cov_at;
    ImDrawList *dl = ImGui::GetWindowDrawList(); std::vector<int> v; for (int i = std::max(0, (int)g_cov_pos - 4); i <= std::min(n - 1, (int)g_cov_pos + 5); i++) v.push_back(i);
    std::sort(v.begin(), v.end(), [&](int a, int b) { return std::fabs(a - g_cov_pos) > std::fabs(b - g_cov_pos); });
    for (int i : v) {
        const Game &q = games[i]; ImVec2 a, b; float ad = place(i, a, b), near = 1 - std::min(1.f, ad), rd = px(18) + px(12) * near; if (b.x < 0 || a.x > ImGui::GetIO().DisplaySize.x) continue;
        texture(q.icon_path); auto mo = g_mood.find(q.icon_path); if (near > 0) glow(dl, a, b, rd, mo != g_mood.end() && mo->second.tint ? mo->second.tint : C_ACCENT, px(70), 0.42f * near);
        draw_cover(dl, q, a, b, rd); const float dim = (1 - near) * std::min(0.72f, 0.22f + 0.14f * ad) + (q.cat ? 0.f : 0.3f * near); if (dim > 0) dl->AddRectFilled(a, b, alpha(C_BG, dim), rd);
        if (near < 0.5f) dl->AddRect(a, b, C_EDGE, rd, 0, std::max(1.f, px(1.5f))); else if (on || hov) ring(dl, a, b, rd, px(5), near);
        if (play_record(q.tid).favorite) { ImVec2 c(b.x - px(34), a.y + px(34)); dl->AddCircleFilled(c, px(22), alpha(C_BG, 0.82f), 32); star(dl, c, px(15), IM_COL32(255, 206, 92, 255)); }
    }
    // the name, then what is to know about it in one line
    float y = cy + big / 2 + px(26); { float fs = 44; ImVec2 ts = text_size(F_DISP, fs, g.name.c_str()); if (ts.x > W0 - px(160)) { fs = std::max(24.f, fs * (W0 - px(160)) / ts.x); ts = text_size(F_DISP, fs, g.name.c_str()); } text_at(dl, F_DISP, fs, ImVec2(cx - ts.x / 2, y), C_TEXT, g.name.c_str()); y += px(66); }
    ImU32 fg, bg; std::string st = state_text(g, fg, bg); if (g_job && g_job->running && g_job_tid == g.tid) { st = "Building"; fg = C_ACCENT_SOFT; bg = alpha(C_ACCENT, 0.16f); } if (std::string q = queue_state(g.tid); !q.empty()) st = q;
    struct Bit { std::string t; ImU32 fg, bg; }; std::vector<Bit> bits = {{st, fg, bg}}; const PlayRecord pr = play_record(g.tid);
    if (pr.seconds >= 60) bits.push_back({play_time_text(pr.seconds) + (pr.last ? " · " + play_last_text(pr.last) : ""), C_TEXT, alpha(C_DIM, 0.16f)});
    if (GameUpdate u = game_update(g); upd_worth(u)) bits.push_back({"Update out", C_ACCENT_SOFT, alpha(C_ACCENT, 0.16f)});
    if (g.new_dlc) bits.push_back({new_dlc_text(g), C_GOLD, alpha(C_GOLD, 0.16f)});
    { RustendoState os = rustendo_state(g); if (os != RustendoState::No) bits.push_back({os == RustendoState::On ? "Online works" : os == RustendoState::SignIn ? "Online works: sign in" : os == RustendoState::Off ? "Online is off" : "Online needs another version", online_colour(os), alpha(online_colour(os), 0.14f)}); }
    float w = -px(12); for (auto &b : bits) w += text_size(F_SEMI, 18, b.t.c_str()).x + px(24) + px(12); float x = cx - w / 2; for (auto &b : bits) { pill(dl, ImVec2(x, y), b.t.c_str(), b.fg, b.bg); x += text_size(F_SEMI, 18, b.t.c_str()).x + px(36); }
    { std::string c = std::to_string(g_cov_at + 1) + " of " + std::to_string(n); ImVec2 ts = text_size(F_REG, 20, c.c_str()); text_at(dl, F_REG, 20, ImVec2(cx - ts.x / 2, y + px(50)), C_DIM, c.c_str()); }
    if (on && (pad_pressed(ImGuiKey_GamepadBack) || pad_pressed(ImGuiKey_F4))) { bool f = !play_record(g.tid).favorite; play_favorite(g.tid, f); g_snd = f ? Snd::On : Snd::Off; }
    if (pressed && !step) { g_sel_tid = g.tid; go(Screen::Game); g_focus_first = true; }
}
static void screen_library() {
    fps_patch_poll();
    if (g_upd_state == 2 && !g_upd_offered && !g_message_open && !(g_job && g_job->running)) { g_upd_offered = true; update_offer(); }
    if (!g_message_open && !LIB.scanning) {   // Rustendo added a game: told once, when it is one of the player's
        std::string names; for (auto &t : rustendo_new_games()) for (auto &g : LIB.snapshot()) if (g.tid == t) names += (names.empty() ? "" : "\n") + g.name;
        if (!names.empty()) message("Online works now", "Rustendo added online play for:\n\n" + names + "\n\n" + (rustendo_signed_in() ? "It is on the next time you play." : "Sign in to Rustendo in Settings to use it."));
    }
    std::string selected;
    char sub[128]; auto games = LIB.snapshot(); const std::string order = C.get("library_sort", "name"); library_order(games, order); int nsup = 0, nready = 0; for (auto &g : games) { if (g.cat) nsup++; if (!g.pack_dir.empty()) nready++; }
    int nupd = 0; for (auto &g : games) if (upd_worth(game_update(g))) nupd++;
    int sn = snprintf(sub, sizeof sub, "%d games · %d installed", (int)games.size(), nready); if (nupd) snprintf(sub + sn, sizeof sub - sn, " · %d update%s out", nupd, nupd == 1 ? "" : "s");
    if (int q = queue_left()) { size_t n = strlen(sub); snprintf(sub + n, sizeof sub - n, " · %d to build", q); }
    topbar(sub);
    {   // Exit: closes the launcher (Desktop Mode has no other way than the window's own button); a running or queued build is asked about first
        ImVec2 keep = ImGui::GetCursorPos(); float ew = px(120), vx = ImGui::GetWindowWidth() - px(56) - text_size(F_REG, 20, ("Linux · " + P.version).c_str()).x;
        ImGui::SetCursorPos(ImVec2(vx - px(28) - ew, px(34)));
        ImGui::PushFont(F_SEMI, px(22)); ImGui::PushStyleVar(ImGuiStyleVar_FrameRounding, px(10)); ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(px(10), px(8)));
        ImGui::PushStyleColor(ImGuiCol_Button, v4(C_CARD)); ImGui::PushStyleColor(ImGuiCol_ButtonHovered, v4(alpha(C_ERR, 0.35f)));
        if (ImGui::Button("Exit", ImVec2(ew, 0))) {
            if ((g_job && g_job->running) || queue_left())
                confirm("Exit Peanuts Native?", "A build is running" + std::string(queue_left() < 2 ? "" : " and more are queued") + ". Exiting stops it; you can build again later.", "Exit", [] { g_quit_request = true; });
            else g_quit_request = true;
        }
        ImGui::PopStyleColor(2); ImGui::PopStyleVar(2); ImGui::PopFont();
        ImGui::SetCursorPos(keep);
    }
    ImDrawList *dl = ImGui::GetWindowDrawList(); ImVec2 ds = ImGui::GetIO().DisplaySize;
    if (LIB.scanning) {
        char s[96]; snprintf(s, sizeof s, "Looking through your games… %d / %d", LIB.scan_done.load(), LIB.scan_total.load());
        ImVec2 o = ImGui::GetWindowPos(); text_at(dl, F_REG, 22, ImVec2(o.x + px(56), o.y + px(96)), C_ACCENT_SOFT, s);
    } else if (LIB.unreadable > 0) {
        char s[200]; int n = LIB.unreadable; snprintf(s, sizeof s, "%d file%s could not be read: are your keys from the console these games were dumped on, and new enough for them?", n, n == 1 ? "" : "s");
        ImVec2 o = ImGui::GetWindowPos(); text_at(dl, F_REG, 22, ImVec2(o.x + px(56), o.y + px(96)), C_WARN, s);
    }
    if (games.empty() && !LIB.scanning) {
        const char *t = LIB.scan_error.empty() ? "No games found yet" : "Your games folder is missing";
        std::string s = LIB.scan_error.empty() ? "Put your .nsp, .xci, .nsz, .xcz or .nup files in\n" + C.get("games_dir") + "\nand rescan." : LIB.scan_error;
        draw_logo(dl, ImVec2(ds.x / 2, ds.y / 2 - px(140)), px(64));
        ImVec2 ts = text_size(F_SEMI, 34, t); text_at(dl, F_SEMI, 34, ImVec2((ds.x - ts.x) / 2, ds.y / 2 - px(30)), C_TEXT, t);
        for (int i = 0; auto &l : split(s, '\n')) { ts = text_size(F_REG, 22, l.c_str()); text_at(dl, F_REG, 22, ImVec2((ds.x - ts.x) / 2, ds.y / 2 + px(24) + i++ * px(32)), C_DIM, l.c_str()); }
        ImGui::SetCursorPos(ImVec2((ds.x - px(640)) / 2, ds.y / 2 + px(140)));
        ImGui::BeginGroup();
        if (big_button("Rescan", px(310), true)) LIB.rescan();
        focus_here();
        ImGui::SameLine(); if (big_button("Change folder", px(310))) browse("Choose your games folder", C.get("games_dir"), true, {}, [](const std::string &p) { C.set("games_dir", p); LIB.rescan(); });
        ImGui::EndGroup();
    } else {
        float gap = px(30), avail = ds.x - px(112);
        int cols = std::max(1, (int)std::round((avail + gap) / px(308)));
        float cw = std::min(px(286), std::floor((avail - (cols - 1) * gap) / cols));
        float ch = cw + px(92);
        float total = cols * cw + (cols - 1) * gap, x0 = (ImGui::GetWindowWidth() - total) / 2;
        ImGui::SetCursorPos(ImVec2(0, px(126)));
        const bool covers = C.get("library_view", "grid") == "covers";
        ImGui::BeginChild("grid", ImVec2(ImGui::GetWindowWidth(), ds.y - px(126) - px(88)), 0, ImGuiWindowFlags_NoBackground);
        {   // over the list: its order, several builds, storage
            const char *sn = "A to Z"; for (auto &o : LIB_SORTS) if (o.first == order) sn = o.second.c_str();
            ImGui::SetCursorPos(ImVec2(x0, px(20))); if (chip("sort", sn, "Sort by")) sort_step(1);
            ImGui::SameLine(0, px(16)); std::string show = C.get("library_show", "all"), sl = show == "ready" ? "Ready to play" : show == "build" ? "Not built yet" : show == "favorites" ? "Favorites" : show == "updates" ? "Update out" : show == "dlc" ? "New DLC" : show == "hidden" ? "Hidden" : show.rfind("shelf:", 0) == 0 ? show.substr(6) : "All games";
            if (chip("show", sl, "Show")) { go(Screen::Show); g_focus_first = true; }
            ImGui::SameLine(0, px(16)); std::string fs = g_find; if (!fs.empty()) fs[0] = (char)toupper((unsigned char)fs[0]); if (chip("find", fs.empty() ? "Find" : fs, fs.empty() ? nullptr : "Find")) find_open();
            if (!g_find.empty()) { ImGui::SameLine(0, px(16)); if (chip("unfind", "Clear")) g_find.clear(); }
            ImGui::SameLine(0, px(16)); int left = queue_left(); if (chip("queue", left ? std::to_string(left) + (left == 1 ? " build to go" : " builds to go") : "Build several games")) { go(Screen::Queue); g_focus_first = true; }
            ImGui::SameLine(0, px(16)); if (chip("storage", "Storage")) { storage_open(); }
            ImGui::SameLine(0, px(16)); if (chip("view", covers ? "Big covers" : "Grid", "View")) C.set("library_view", covers ? "grid" : "covers");
            const size_t all = games.size(); const std::string only = show == "all" ? "" : show; games.erase(std::remove_if(games.begin(), games.end(), [&](const Game &g) { return !library_shows(g, only, g_find); }), games.end());
            if (games.empty() && all && !LIB.scanning) {
                ImVec2 o = ImGui::GetWindowPos(); const float cy = ImGui::GetWindowHeight() * 0.42f; text_mid(dl, F_SEMI, 34, ImVec2(o.x + ImGui::GetWindowWidth() / 2, o.y + cy), C_TEXT, !g_find.empty() ? "No game has that in its name here" : "Nothing here yet"); text_mid(dl, F_REG, 23, ImVec2(o.x + ImGui::GetWindowWidth() / 2, o.y + cy + px(52)), C_DIM, !g_find.empty() ? "Looking in: " + sl : show.rfind("shelf:", 0) == 0 ? "Put a game on this shelf from its own page: Shelves" : "None of your games belongs under " + sl + " now");
                ImGui::SetCursorPos(ImVec2(ImGui::GetWindowWidth() / 2 - px(170), cy + px(120))); if (big_button("Show all games", px(340), true)) { g_find.clear(); C.set("library_show", "all"); g_focus_first = true; } focus_here();
            }
        }
        if (covers) { selected.clear(); library_covers(games); }
        bool shown_unsupported_header = false; int col = 0; float y = px(96);
        if (!covers) for (size_t i = 0; i < games.size(); i++) {
            const Game &g = games[i];
            if (!g.cat && !shown_unsupported_header) {
                if (col) { y += ch + gap; col = 0; }
                shown_unsupported_header = true;
                ImGui::SetCursorPos(ImVec2(x0, y)); ImGui::PushFont(F_SEMI, px(26)); ImGui::PushStyleColor(ImGuiCol_Text, v4(C_DIM));
                ImGui::TextUnformatted(nsup ? "Not supported yet" : "None of these games is supported yet"); ImGui::PopStyleColor(); ImGui::PopFont();
                y += px(52);
            }
            ImGui::SetCursorPos(ImVec2(x0 + col * (cw + gap), y));
            ImGui::PushID(g.tid.c_str());
            bool pressed = nav_button("card", ImVec2(cw, ch));
            if (i == 0) focus_here();
            bool hov = lit();
            if (!hov && !ImGui::IsItemVisible()) { ImGui::PopID(); if (++col == cols) { col = 0; y += ch + gap; } continue; }   // scrolled away
            ImVec2 a = ImGui::GetItemRectMin(), b = ImGui::GetItemRectMax(); ImDrawList *gdl = ImGui::GetWindowDrawList();
            static std::map<std::string, float> lift; float &up = lift[g.tid]; up += ((hov ? 1.f : 0.f) - up) * std::min(1.f, ImGui::GetIO().DeltaTime * 13); if (up < 0.004f) up = 0;   // rises as the cursor comes
            a.y -= px(6) * up; b.y -= px(6) * up;
            const float in = px(12) - px(4) * up; ImVec2 art(a.x + in, a.y + in), art_end(b.x - in, a.y + cw - in);
            if (up > 0) { texture(g.icon_path); auto mo = g_mood.find(g.icon_path); glow(gdl, a, b, px(24), mo != g_mood.end() && mo->second.tint ? mo->second.tint : C_ACCENT, px(30), 0.34f * up); }   // in the colour of its picture
            glass(gdl, a, b, px(24), mix(C_CARD, C_CARD_HI, up));
            draw_cover(gdl, g, art, art_end, px(16));
            if (!g.cat) gdl->AddRectFilled(art, art_end, alpha(C_BG, 0.55f), px(16));
            if (up > 0) ring(gdl, a, b, px(24), px(4), up);
            float tx = a.x + px(18), ty = a.y + cw + px(2);
            gdl->PushClipRect(ImVec2(tx, ty), ImVec2(b.x - px(12), ty + 2 * px(23)), true);
            text_at(gdl, F_SEMI, 23, ImVec2(tx, ty), C_TEXT, g.name.c_str(), cw - px(28));
            gdl->PopClipRect();
            ImU32 fg, bg; const char *st = state_text(g, fg, bg);
            if (g_job && g_job->running && g_job_tid == g.tid) { st = "Building"; fg = C_ACCENT_SOFT; }
            const PlayRecord pr = play_record(g.tid); std::string line = st;
            if (std::string q = queue_state(g.tid); !q.empty()) { line = q; fg = C_ACCENT_SOFT; } else if (g.state == GameState::Ready && pr.seconds >= 60) line += " · " + (pr.seconds >= 3600 ? std::to_string(pr.seconds / 3600) + " h" : std::to_string(pr.seconds / 60) + " min");
            st = line.c_str();
            if (pr.favorite) { ImVec2 c(art_end.x - px(26), art.y + px(26)); gdl->AddCircleFilled(c, px(18), alpha(C_BG, 0.82f), 32); star(gdl, c, px(12), IM_COL32(255, 206, 92, 255)); }
            gdl->AddCircleFilled(ImVec2(tx + px(5), b.y - px(23)), px(5), fg);
            text_at(gdl, F_SEMI, 19, ImVec2(tx + px(20), b.y - px(33)), fg, st);
            { std::string on; RustendoState os = rustendo_state(g, &on);
              online_icon(gdl, ImVec2(b.x - px(27), b.y - px(23)), px(11), os);
              if (hov) {   // the card under the cursor says it in words, over its picture
                  std::string t = os == RustendoState::No ? "Online doesn't work yet" : os == RustendoState::On ? "Online works" : os == RustendoState::SignIn ? "Online works: sign in" : os == RustendoState::Off ? "Online is off" : "Online needs another version";
                  ImVec2 ts = text_size(F_SEMI, 18, t.c_str()), q(b.x - px(10) - ts.x - px(24), art_end.y - px(42));
                  pill(gdl, q, t.c_str(), os == RustendoState::No ? C_TEXT : online_colour(os), alpha(C_BG, 0.86f));
              } }
            { GameUpdate u = game_update(g);   // a newer update: in words where it is of use here, else the arrow alone until the cursor comes
              if (u.any) {
                  ImU32 col = upd_colour(u); const char *t = upd_worth(u) ? "Update out" : "Update out · not supported yet"; ImVec2 at(art.x + px(10), art.y + px(10));
                  if (upd_worth(u) || hov) {
                      ImVec2 ts = text_size(F_SEMI, 18, t), q(at.x + ts.x + px(46), at.y + px(32));
                      gdl->AddRectFilled(at, q, alpha(C_BG, 0.86f), px(100)); gdl->AddRect(at, q, alpha(col, 0.55f), px(100), 0, std::max(1.f, px(1.5f)));
                      text_at(gdl, F_SEMI, 18, ImVec2(at.x + px(34), at.y + px(16) - ts.y / 2), col, t);
                  }
                  upd_icon(gdl, ImVec2(at.x + px(16), at.y + px(16)), px(upd_worth(u) || hov ? 11 : 13), col);
              } }
            if (g.new_dlc) {   // DLC added since it was built
                const std::string t = new_dlc_text(g); ImVec2 ts = text_size(F_SEMI, 18, t.c_str()), q(art.x + px(10), art_end.y - px(hov ? 84 : 42)), e(q.x + ts.x + px(28), q.y + px(32)); gdl->AddRectFilled(q, e, alpha(C_BG, 0.88f), px(100)); gdl->AddRect(q, e, alpha(C_GOLD, 0.6f), px(100), 0, std::max(1.f, px(1.5f))); text_at(gdl, F_SEMI, 18, ImVec2(q.x + px(14), q.y + px(16) - ts.y / 2), C_GOLD, t.c_str()); }
            if (ImGui::IsItemFocused()) { selected = g.name; tone_at(g); if (pad_pressed(ImGuiKey_GamepadBack) || pad_pressed(ImGuiKey_F4)) { bool f = !play_record(g.tid).favorite; play_favorite(g.tid, f); g_snd = f ? Snd::On : Snd::Off; } }
            if (pressed) { g_sel_tid = g.tid; go(Screen::Game); g_focus_first = true; }
            ImGui::PopID();
            if (++col == cols) { col = 0; y += ch + gap; }
        }
        if (!covers) { ImGui::SetCursorPos(ImVec2(0, y + (col ? ch + gap : 0) + px(40))); ImGui::Dummy(ImVec2(1, 1)); }
        ImGui::EndChild();
    }
    if (pad_pressed(ImGuiKey_GamepadFaceUp) || pad_pressed(ImGuiKey_F2)) { go(Screen::Settings); g_focus_first = true; }
    if (pad_pressed(ImGuiKey_GamepadFaceLeft) || pad_pressed(ImGuiKey_F5)) LIB.rescan();
    if (pad_pressed(ImGuiKey_GamepadL1)) sort_step(-1);
    if (pad_pressed(ImGuiKey_GamepadR1) || pad_pressed(ImGuiKey_F3)) sort_step(1);
    if (back_pressed()) request_quit();
    hints({{"A", "Open"}, {"Select", "Favorite"}, {"L1/R1", "Sort"}, {"X", "Rescan"}, {"Y", "Settings"}, {"B", "Quit"}});
    if (!selected.empty() && ds.x > px(1300)) {
        auto *footer = ImGui::GetForegroundDrawList();
        footer->PushClipRect(ImVec2(0, ds.y - px(88)), ImVec2(ds.x - px(1120), ds.y), true);
        text_at(footer, F_SEMI, 26, ImVec2(px(56), ds.y - px(60)), C_TEXT, selected.c_str());
        footer->PopClipRect();
    }
}

// ---------- Game page ----------
static std::string version_label(const Game &g, uint32_t v) {   // the catalog's own name for an update ("1.3.0"), else its number
    if (g.cat) for (auto &b : g.cat->builds) if (b.second == v) return v ? "update " + b.first : "base game " + b.first;
    return v ? "update v" + std::to_string(v) : "base game";
}
static std::string g_move_tid;              // the game whose build is being moved
static void check_open(const Game &g, bool force); static void find_open(); static void place_open(const std::string &tid); static void low_stop(); static void delete_rows(const Game &g, float w);
static bool moving(const std::string &tid) { if (g_move_tid != tid || !(g_job && g_job->running)) return false; message("Not now", "This game's build is being moved. Wait until that is done."); return true; }
static bool find_game(const std::string &tid, Game &out) { for (auto &g : LIB.snapshot()) if (g.tid == tid) { out = g; return true; } return false; }
static void start_build(const Game &g, bool force) {
    if (moving(g.tid)) return;
    if (g_job && g_job->running) {   // another build (or a setup job) is running: this one goes in line behind it
        if (g_job_tid != g.tid) { queue_add(g); message("Added to the build queue", g.name + " is built after what is in line before it. You can keep using the handheld, or turn the screen off on the build page."); }
        return;
    }
    g_job = build_job(g, force); g_job_tid = g.tid; go(Screen::Build); g_focus_first = true;
}
static std::function<void()> g_who_then; static std::string g_who_game;   // what "Who's playing?" goes on to, and the game it is for
static void start_play_now(const Game &g);
static void start_play(const Game &g) {
    if (moving(g.tid)) return;
    if (!player_ask()) { start_play_now(g); return; }
    g_who_then = [g] { start_play_now(g); }; g_who_game = g.name; go(Screen::Who); g_focus_first = true;
}
static void start_play_go(const Game &g);
static void start_play_now(const Game &g) {
    static bool said = false;   // once each time the launcher runs
    if (!said && gpu_memory_unset()) { said = true; confirm("One setup step is missing", "Without it, models and textures can break apart in long sessions, in any game.\n\nIn Desktop Mode, open Settings \xE2\x80\xBA Play defaults and choose \"" + std::string(clocks_helper_installed() ? "Set up graphics memory" : "Set up max clocks and graphics memory") + "\". It asks for your password once.", "Play anyway", [g] { start_play_now(g); }); return; }
    std::string low = play_memory_warning(g); if (low.empty()) { start_play_go(g); return; }
    confirm("Little memory is free", low, "Play anyway", [g] { start_play_go(g); });
}
static Game g_lp_game; static int g_lp_n = 0;   // the launch screen: the game it is for, and the frame it is at (0: none)
static void play_begin(const Game &g);
static void start_play_go(const Game &g) {
    if (C.get("launch_screen", "1") != "1") { unsetenv("PNL_LAUNCH_PIC"); play_begin(g); if (g_play_pid > 0) SDL_HideWindow(W); return; }
    g_lp_game = g; g_lp_n = 1;   // drawn for a few frames, then the game starts (the main loop)
}
static void play_begin(const Game &g) {
    low_stop(); std::string err;
    pid_t pid = play_start(g, g_play_log, err);
    if (pid < 0) { message("The game could not start", err); return; }
    snd(Snd::Play); snd_playing(true); g_snd = Snd::None; g_play_pid = pid; g_play_start = ImGui::GetTime(); g_play_name = g.name;   // (its caller hides the window: the game takes the screen, and the launcher comes back when it ends)
}
// Add to Steam: straight away when Steam is closed; in Desktop Mode it can close Steam first (a job: Steam takes a few seconds to go)
static void add_to_steam(const std::vector<Game> &games) {
    auto run = [games] {
        std::string msg, all; int ok = 0;
        for (auto &g : games) { if (steam_add(g, msg)) ok++; else { message("Not added to Steam", msg); return; } all = msg; }
        if (games.size() == 1) message("Added to Steam", all);
        else message("Added to Steam", std::to_string(ok) + " games were added with their artwork. They show up the next time Steam starts: in Game Mode they are under Library → Non-Steam.");
    };
    if (g_job && g_job->running) { message("Not now", "Peanuts Native is still busy (" + g_job->title + "). Add to Steam when that is done."); return; }
    if (steam_users().empty()) { message("Steam is not set up", "No Steam account was found on this handheld. Open Steam once and sign in, then try again."); return; }
    if (!steam_running()) { run(); return; }
    if (steam_game_mode()) {   // Steam has to keep running: it adds the games itself (a job: up to 20 seconds a game)
        auto res = std::make_shared<std::string>();
        g_job = start_job("Adding to Steam", P.logs + "/steam-" + now_stamp() + ".log", {[games, res](Job &j) {
            int n = 0;
            for (auto &g : games) {
                if (j.cancelled) return 1;
                j.set_phase("Adding " + g.name); if (games.size() > 1) j.progress = (float)n / games.size();
                std::string m; int rc = steam_add_live(g, m, j.cancelled);
                if (j.cancelled) return 1;
                if (rc) { *res = m; j.add_line("[RED] " + m); if (n) j.add_line(std::to_string(n) + " of " + std::to_string(games.size()) + " games are in Steam"); return 1; }
                j.add_line(g.name + ": in Steam"); *res = m; n++;
            }
            if (games.size() > 1) *res = std::to_string(n) + " games are in Steam now: Library → Non-Steam. Their artwork shows after Steam's next restart.";
            return 0; }});
        g_job_tid.clear(); g_steam_run = [res] { message("Added to Steam", *res); }; go(Screen::Build); g_focus_first = true; return;
    }
    confirm("Close Steam first?", "Steam is open, and it rewrites its list of shortcuts when it closes, which would undo this. Peanuts Native can close Steam now, add the "
            + std::string(games.size() == 1 ? "game" : "games") + ", and you start Steam again afterwards (or switch back to Game Mode).", "Close Steam and add", [games, run] {
        g_job = start_job("Adding to Steam", P.logs + "/steam-" + now_stamp() + ".log", {[](Job &j) {
            j.set_phase("Closing Steam");
            std::string out; run_capture({"steam", "-shutdown"}, {}, out);
            if (steam_running()) run_capture({"flatpak", "run", "com.valvesoftware.Steam", "-shutdown"}, {}, out);
            for (int i = 0; i < 300 && steam_running(); i++) { if (j.cancelled) return 1; usleep(100000); }
            if (steam_running()) { j.add_line("[RED] Steam did not close within 30 seconds. Close it yourself (Steam menu → Exit) and try again."); return 1; }
            j.add_line("Steam is closed"); return 0; }});
        g_job_tid.clear(); g_steam_run = run; go(Screen::Build); g_focus_first = true; });
}
static void info_row(const char *k, const std::string &v, ImU32 col = C_TEXT) {
    ImGui::PushFont(F_REG, px(22)); ImGui::PushStyleColor(ImGuiCol_Text, v4(C_DIM)); ImGui::TextUnformatted(k); ImGui::PopStyleColor();
    ImGui::SameLine(px(260)); ImGui::PushStyleColor(ImGuiCol_Text, v4(col)); ImGui::TextWrapped("%s", v.c_str()); ImGui::PopStyleColor(); ImGui::PopFont();
}
static void screen_game() {
    Game g; if (!find_game(g_sel_tid, g)) { back(); return; }
    ImVec2 ds = ImGui::GetIO().DisplaySize; float m = px(56), cover = std::min(px(420), ds.y - px(330));
    ImDrawList *dl = ImGui::GetWindowDrawList(); ImVec2 o = ImGui::GetWindowPos();
    texture(g.icon_path); tone_at(g); Mood mood = g_mood.count(g.icon_path) ? g_mood[g.icon_path] : Mood();
    if (mood.blur) {   // the game's own picture far out of focus, fading into the sky
        int v0 = dl->VtxBuffer.Size; float side = ds.x; dl->AddImage((ImTextureID)(intptr_t)mood.blur, ImVec2(o.x, o.y + ds.y / 2 - side / 2), ImVec2(o.x + side, o.y + ds.y / 2 + side / 2));
        for (int i = v0; i < dl->VtxBuffer.Size; i++) dl->VtxBuffer[i].col = alpha(IM_COL32_WHITE, dl->VtxBuffer[i].pos.x < o.x + side / 2 ? 0.36f : 0.06f);
    }
    topbar("Game details");
    ImVec2 ca(o.x + m, o.y + px(150)), cb(ca.x + cover, ca.y + cover);
    glow(dl, ca, cb, px(28), mood.tint ? mood.tint : C_ACCENT, px(54), 0.26f);
    draw_cover(dl, g, ca, cb, px(28)); dl->AddRect(ca, cb, IM_COL32(255, 255, 255, 46), px(28), 0, px(2));
    float x = m + cover + px(56), w = ds.x - x - m;
    ImGui::SetCursorPos(ImVec2(x, px(132)));
    ImGui::BeginChild("info", ImVec2(w, ds.y - px(132) - px(100)), ImGuiChildFlags_NavFlattened, ImGuiWindowFlags_NoBackground);
    ImGui::PushFont(F_DISP, px(50)); ImGui::PushTextWrapPos(w); ImGui::TextUnformatted(g.name.c_str()); ImGui::PopTextWrapPos(); ImGui::PopFont();
    ImU32 fg, bg; const char *st = state_text(g, fg, bg);
    bool building = g_job && g_job->running && g_job_tid == g.tid;
    ImVec2 pp = ImGui::GetCursorScreenPos(); pill(ImGui::GetWindowDrawList(), pp, building ? "Building" : queued(g.tid) ? "Queued" : st, fg, bg); ImGui::Dummy(ImVec2(0, px(44)));
    std::string files = g.is_nup ? basename_of(g.base) : (g.base.empty() ? "no base game file" : "base game");
    if (!g.is_nup) { for (auto &u : g.updates) files += ", " + version_label(g, u.version); if (!g.dlcs.empty()) files += ", " + std::to_string(g.dlcs.size()) + " DLC"; }
    info_row("Title ID", g.tid);
    info_row("Your files", files);
    if (g.new_dlc) info_row("New DLC", std::to_string(g.new_dlc) + (g.new_dlc == 1 ? " DLC of yours is" : " DLC of yours are") + " not in the build yet. Build again puts " + (g.new_dlc == 1 ? "it" : "them") + " in.", C_GOLD);
    if (!g.broken.empty()) info_row("Damaged", std::to_string(g.broken.size()) + (g.broken.size() == 1 ? " file" : " files") + " could not be read: see DLC below", C_ERR);
    if (GameUpdate u = game_update(g); u.any) {
        ImVec2 p = ImGui::GetCursorScreenPos(); info_row("Newer update", "       " + u.text(), upd_colour(u)); upd_icon(ImGui::GetWindowDrawList(), ImVec2(p.x + px(270), p.y + px(13)), px(11), upd_colour(u)); }
    if (players().size() > 1) { Player who = player_now(); ImVec2 p = ImGui::GetCursorScreenPos(); info_row("Player", "       " + who.label());
        draw_player(ImGui::GetWindowDrawList(), ImVec2(p.x + px(272), p.y + px(14)), px(14), who); }
    { std::string t; RustendoState os = rustendo_state(g, &t); ImVec2 p = ImGui::GetCursorScreenPos(); info_row("Online", "       " + t, os == RustendoState::No ? C_DIM : online_colour(os));
      online_icon(ImGui::GetWindowDrawList(), ImVec2(p.x + px(270), p.y + px(13)), px(10), os); }
    if (!g.direct_manifest.empty()) info_row("Storage", "Direct · Keep original files and keys in place", C_ACCENT_SOFT);
    { PlayRecord r = play_record(g.tid); if (r.starts || r.seconds) info_row("Played", play_time_text(r.seconds) + (r.last ? " · last played " + play_last_text(r.last) : "")); }
    { static std::string nt, note; static Uint64 na = 0; if (nt != g.tid || SDL_GetTicks() - na > 2000) { nt = g.tid; na = SDL_GetTicks(); note = session_of(g.tid).note; } if (!note.empty()) info_row("Your note", note, C_ACCENT_SOFT); }
    if (g.cat) {
        info_row("Supported", g.supported_versions().empty() ? "base game" : "update " + g.supported_versions());
        info_row("Builds with", version_label(g, g.version) + (g.version_supported ? "" : "  (not a supported update: it may not work)"), g.version_supported ? C_TEXT : C_WARN);
        { std::string lab = companion_label(g); if (lab.empty() && own_companion(g.tid)) lab = own_companion(g.tid);
          if (!lab.empty()) info_row("Bottom screen", C.game(g.tid, "bottom_screen", "1") == "1" ? lab : lab + " (off in Game settings)", C.game(g.tid, "bottom_screen", "1") == "1" ? C_OK : C_DIM);
          else if (g.cat->companion) info_row("Bottom screen", "Has an Eden Duo companion that can be downloaded: Settings, Companions", C_DIM); }
        if (g.cat->unlisted) info_row("Profile", "New: Peanuts Native has a setup for this game but has not released it yet. It may not run right.", C_WARN);
        if (g.cat->provisional) info_row("Profile", "Experimental: guessed from your game files on this handheld (Try it anyway). It may not start or may not draw right.", C_WARN);
        if (g.cat->provisional) {   // the shaders the game saved in play (pnl_tool.py launch: DM_NVN_SHDUMP) against those the last split read (new-profile's split.stamp)
            static std::string st_tid; static Uint64 st_at = 0; static int st_saved = 0, st_split = 0;
            if (st_tid != g.tid || SDL_GetTicks() - st_at > 3000) {
                st_tid = g.tid; st_at = SDL_GetTicks(); st_saved = 0; st_split = 0;
                if (DIR *d = opendir((provisional_dir() + "/" + g.tid + ".shdump").c_str())) {
                    while (dirent *e = readdir(d)) { size_t l = strlen(e->d_name); if (l > 5 && !strcmp(e->d_name + l - 5, ".code")) st_saved++; }
                    closedir(d);
                }
                std::string stamp = read_file(provisional_dir() + "/" + g.tid + "/split.stamp");
                size_t k = stamp.find("saved shaders ");
                if (k != std::string::npos) st_split = atoi(stamp.c_str() + k + 14);
            }
            if (st_saved > st_split)
                info_row("Shaders", std::to_string(st_saved - st_split) + " new shaders were saved while you played (parts that showed black). They are made while you play (Game settings); Build again also puts them in the game's own library.", C_DIM);
        }
    } else if (!aw_mode(g)) info_row("Status", "Peanuts Native has no profile for this game yet. Supported games are listed on the Peanuts Native page. Asterwake's engine may run it: Game settings, Engine.", C_DIM);
    if (aw_mode(g) && !(g.cat && g.cat->s2))
        info_row("Engine", basename_of(aw_host(g.tid)) == "nxhost_generic" ? "Asterwake (experimental), with a profile made from your game files" : "Asterwake (experimental), with its own profile for this game", C_WARN);
    if (aw_mode(g)) {   // the shaders an Asterwake run saved (core.cpp aw_dump_dir) since the build read them: checked every 3 s
        static std::string at_tid; static Uint64 at_at = 0; static int at_new = -1;
        if (at_tid != g.tid || SDL_GetTicks() - at_at > 3000) { at_tid = g.tid; at_at = SDL_GetTicks(); at_new = aw_new_saved_shaders(g); }
        if (at_new > 0) info_row("Shaders", std::to_string(at_new) + " new shaders were saved while you played. They are made while you play; Build again also puts them in the game's build.", C_DIM);
    }
    if (!g.pack_dir.empty()) info_row("Build", g.state == GameState::Ready ? "ready, made from your " + version_label(g, g.version) : "older build available to play", g.state == GameState::Ready ? C_OK : C_WARN);
    if (g.files_gone) info_row("Build files", "what this build was made from is no longer in your folders: it plays from its own copy. Put it back to build again", C_DIM);
    static KitNews kn; static bool kn_share = false; { static std::string at; static Uint64 when = 0; if (at != g.tid || SDL_GetTicks() - when > 2000) { at = g.tid; when = SDL_GetTicks(); kn = kit_news(g.tid); kn_share = kit_shareable(g); } }
    const bool kit_new = kn.update && !aw_mode(g) && !(g.cat && g.cat->s2);
    if (kit_new) info_row("Build kit", (g.cat && !kn.have.empty() ? "A newer setup for this game is out: " : "There is a tested setup for this game: ") + kn.all[kn.newest].version, C_OK);
    else if (kn.waits && !aw_mode(g)) info_row("Build kit", "There is a tested setup for this game, but it needs a newer version of this app", C_WARN);
    else if (!kn.got.empty() && kn.have == kn.got) info_row("Build kit", kn.got + ", downloaded", C_DIM);
    ImGui::Dummy(ImVec2(0, px(18)));
    float bw = std::min(w, px(560));
    if (g.cat || aw_mode(g)) {
        if (building) { if (big_button("Show the build", bw, true)) { go(Screen::Build); g_focus_first = true; } focus_here(); }
        else if (g.state == GameState::Ready) {
            if (big_button("Play", bw, true)) start_play(g);
            focus_here();
            if (big_button(steam_has(g) ? "Update Steam shortcut" : "Add to Steam", bw)) add_to_steam({g});
            if (big_button("Game settings", bw)) { go(Screen::GameSettings); g_focus_first = true; }
            if (queued(g.tid)) { if (big_button("Remove from the build queue", bw)) unqueue(g.tid); }
            else if (big_button(g_job && g_job->running ? "Build again (add to the queue)" : "Build again", bw, false, !g.files_gone)) { if (g_job && g_job->running) start_build(g, false); else check_open(g, false); }
            { std::string q = C.get("quit_combo", "1");
              const char *qt = q == "1" ? "To quit: hold Select + Start" : q == "2" ? "To quit: hold L + R + Select + Start" : q == "3" ? "To quit: hold L3 + R3 (press both sticks)" : "";
              std::string ts = std::string("In-game menu: press Select + Start together") + (*qt ? std::string("\n") + qt : std::string()); const char *t = ts.c_str();
              { ImGui::PushFont(F_REG, px(20)); ImGui::PushStyleColor(ImGuiCol_Text, v4(C_DIM)); ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + bw); ImGui::TextWrapped("%s", t); ImGui::PopTextWrapPos(); ImGui::PopStyleColor(); ImGui::PopFont(); } }
        } else {
            bool busy = g_job && g_job->running, have = g.is_nup || !g.base.empty();
            if (!g.pack_dir.empty()) {
                if (big_button("Play installed build", bw, true)) start_play(g);
                focus_here();
            }
            if (queued(g.tid)) { if (big_button("Remove from the build queue", bw, g.pack_dir.empty())) unqueue(g.tid); }
            else if (big_button(busy ? (g.state == GameState::NeedsRebuild ? "Build again (add to the queue)" : "Build (add to the queue)") : g.state == GameState::NeedsRebuild ? "Build again" : "Build", bw, g.pack_dir.empty(), have))
                { const bool f = g.state == GameState::NeedsRebuild; if (busy) start_build(g, f); else check_open(g, f); }
            focus_here();
            if (busy) { ImGui::PushStyleColor(ImGuiCol_Text, v4(C_DIM)); ImGui::TextUnformatted(queued(g.tid) ? "Waiting for the build before it." : "Another build is running: this one can wait in the queue."); ImGui::PopStyleColor(); }
            if (!g.is_nup && g.base.empty()) { ImGui::PushStyleColor(ImGuiCol_Text, v4(C_WARN)); ImGui::TextWrapped("The base game's file is not in your games folder. Add it and rescan."); ImGui::PopStyleColor(); }
            if (!g.pack_dir.empty() && big_button(steam_has(g) ? "Update Steam shortcut (old build)" : "Add the old build to Steam", bw)) add_to_steam({g});
            if (big_button("Game settings", bw)) { go(Screen::GameSettings); g_focus_first = true; }
            ImGui::PushFont(F_REG, px(21)); ImGui::PushStyleColor(ImGuiCol_Text, v4(C_DIM));
            ImGui::TextWrapped("A build reads your game files, rewrites the game's code for this CPU and translates its shaders for this GPU. Most games take 5 to 40 minutes; you can keep using the handheld meanwhile.");
            ImGui::PopStyleColor(); ImGui::PopFont();
        }
        // an experimental profile: made again from the game files (after a fix in a newer release, or to start over)
        if (g.cat && g.cat->provisional && !aw_mode(g) && !building && big_button("Make the profile again", bw, false, !(g_job && g_job->running) && (g.is_nup || !g.base.empty()))) {
            std::string o; run_capture({"rm", "-rf", provisional_dir() + "/" + g.tid}, {}, o); start_build(g, false);   // (the .nup is kept)
        }
    } else {
        // Try it anyway: a profile guessed from the game's own files on this handheld (pnl_tool.py new-profile), then the usual build
        bool can = !(g_job && g_job->running);
        if (building) { if (big_button("Show the build", bw, true)) { go(Screen::Build); g_focus_first = true; } focus_here(); }
        else if (kit_new && big_button("Get its build kit", bw, true)) { kits_open(g.tid); }
        if (kit_new && !building) focus_here();
        if (!building && big_button("Try it anyway (experimental)", bw, !kit_new, can && (g.is_nup || !g.base.empty()))) start_build(g, false);
        if (!building && !kit_new) focus_here();
        if (!can && !building) { ImGui::PushStyleColor(ImGuiCol_Text, v4(C_DIM)); ImGui::TextUnformatted("Another build is running."); ImGui::PopStyleColor(); }
        if (!g.is_nup && g.base.empty()) { ImGui::PushStyleColor(ImGuiCol_Text, v4(C_WARN)); ImGui::TextWrapped("The base game's file is not in your games folder. Add it and rescan."); ImGui::PopStyleColor(); }
        if (!aw_host(g.tid).empty() && big_button("Game settings (engine)", bw)) { go(Screen::GameSettings); g_focus_first = true; }
        if (big_button("Back to my games", bw)) back();
        ImGui::PushFont(F_REG, px(21)); ImGui::PushStyleColor(ImGuiCol_Text, v4(C_DIM));
        ImGui::TextWrapped("Try it anyway reads the game's files, guesses a profile for it and builds it with that. The first try of a big game can take an hour or more and needs free space about the size of the game. The game may not start or may not draw right: if it does not work, send the build log and the game's log.");
        ImGui::PopStyleColor(); ImGui::PopFont();
    }
    if (!g.pack_dir.empty()) { static std::string at; static Uint64 when = 0; static int n = 0; if (at != g.tid || SDL_GetTicks() - when > 2000) { at = g.tid; when = SDL_GetTicks(); n = (int)shots_of(g.tid).size(); }
        if (big_button("Where you left off", bw)) { g_jo_read = true; go(Screen::Journal); g_focus_first = true; }
        if (big_button("Cheats", bw)) { go(Screen::Cheats); g_focus_first = true; }
        if (!aw_mode(g) && !(g.cat && g.cat->s2) && big_button("Get mods", bw)) mods_open(g);
        if (big_button(n ? ("Screenshots (" + std::to_string(n) + ")###shots").c_str() : "Screenshots###shots", bw)) { go(Screen::Shots); g_focus_first = true; } }
    if (!g.dlc_files.empty() || !g.broken.empty()) { const int nd = (int)g.dlcs.size() + (int)g.broken.size(); if (big_button(("DLC (" + std::to_string(nd) + ")###dlc").c_str(), bw)) { go(Screen::Dlc); g_focus_first = true; } }
    if (big_button("Shelves", bw)) { go(Screen::GameShelves); g_focus_first = true; }
    if (!g.pack_dir.empty() && big_button("Move or delete the build", bw)) place_open(g.tid);
    if (kit_new && g.cat && big_button("Newer build kit", bw)) kits_open(g.tid);
    if (kn_share) {
        if (big_button(g_kshare ? "Making the kit…###kshare" : "Make a kit to share###kshare", bw, false, !g_kshare)) kit_share_start(g);
        ImGui::PushFont(F_REG, px(20)); ImGui::PushStyleColor(ImGuiCol_Text, v4(C_DIM)); ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + bw); ImGui::TextWrapped("For a friend with this game on Peanuts Native for Android. One small file in Downloads, with no part of the game in it"); ImGui::PopTextWrapPos(); ImGui::PopStyleColor(); ImGui::PopFont();
    }
    if (g.cat || !g.pack_dir.empty()) if (big_button(play_record(g.tid).favorite ? "Remove from favorites###fav" : "Add to favorites###fav", bw)) play_favorite(g.tid, !play_record(g.tid).favorite);
    if (big_button(g_rep_state == 1 ? "Packing the report…###report" : "Report a problem###report", bw, false, g_rep_state == 0)) report_start(g.tid, g.name);
    ImGui::PushFont(F_REG, px(20)); ImGui::PushStyleColor(ImGuiCol_Text, v4(C_DIM)); ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + bw); ImGui::TextWrapped("Packs this game's logs into one small file in Downloads, ready to send"); ImGui::PopTextWrapPos(); ImGui::PopStyleColor(); ImGui::PopFont();
    ImGui::EndChild();
    if (back_pressed()) back();
    hints({{"A", "Select"}, {"B", "Back"}});
}

// ---------- Build progress (a game's build, or a setup job) ----------
// A finished build (or a stopped Try it anyway, which may have made its profile) goes into the library, whatever screen is up. Once per job, by a mark on the job itself:
// a new job often gets the memory of the one before it, and told apart by its address the next build was taken for the last one (Luigi's Mansion 2 HD built fine and its
// page went on offering Try it anyway)
static void take_finished_build() {
    if (!g_move_tid.empty() && g_job && g_job->done) { g_move_tid.clear(); g_sto_state = 0; LIB.refresh_builds(); if (g_job->rc == 0) g_snd = Snd::Done; }
    if (!g_job || !g_job->done || g_job->taken || g_job_tid.empty()) return;
    g_job->taken = true; CAT.load_extra(provisional_dir()); LIB.refresh_builds(); if (g_job->rc == 0) g_snd = Snd::Done;
}
static void screen_build() {
    if (!g_job) { back(); return; }
    topbar(g_job->title.c_str());
    ImVec2 ds = ImGui::GetIO().DisplaySize; float m = px(56), w = ds.x - 2 * m;
    ImDrawList *dl = ImGui::GetWindowDrawList(); ImVec2 o = ImGui::GetWindowPos();
    bool done = g_job->done, ok = done && g_job->rc == 0;
    if (done && g_steam_run) {   // Steam has closed (or not): add the games now, or leave the job's message on screen
        auto f = g_steam_run; g_steam_run = nullptr;
        if (ok) { g_job.reset(); back(); f(); return; }
    }
    std::string ph = done ? (ok ? (g_job_tid.empty() ? "Done" : "Ready to play") : (g_job->cancelled ? "Stopped" : g_job_tid.empty() ? "Not finished" : "The build stopped")) : g_job->get_phase();
    double el = (done ? g_job->ended : std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count()) - g_job->started;
    char tm[128]; snprintf(tm, sizeof tm, "%d:%02d", (int)el / 60, (int)el % 60);
    // Estimated time left in this step: from how fast the bar moved since the step began (a step's bar starts again at its own 0). Shown once the step has run
    // 20 seconds and moved 3%; none for a step that reports no progress
    { static double ej = -1; static std::string eph; static double et0 = 0; static float ep0 = -1.f;
      float pr = g_job->progress; double now = el;
      if (ej != g_job->started || eph != ph || (pr >= 0 && ep0 >= 0 && pr + 0.02f < ep0)) { ej = g_job->started; eph = ph; et0 = now; ep0 = pr; }
      else if (ep0 < 0 && pr >= 0) { et0 = now; ep0 = pr; }
      if (!done && pr >= 0 && ep0 >= 0 && pr < 1.f && now - et0 >= 20 && pr - ep0 >= 0.03f) {
          double left = (now - et0) * (1.0 - pr) / (pr - ep0);
          char eta[64];
          if (left < 90) snprintf(eta, sizeof eta, "under 2 min left in this step");
          else if (left < 5400) snprintf(eta, sizeof eta, "about %d min left in this step", (int)(left / 60 + 0.5));
          else snprintf(eta, sizeof eta, "about %.1f h left in this step", left / 3600);
          size_t n = strlen(tm); snprintf(tm + n, sizeof tm - n, "  ·  %s", eta);
      } }
    text_at(dl, F_DISP, 40, ImVec2(o.x + m, o.y + px(136)), done ? (ok ? C_OK : C_ERR) : C_TEXT, ph.c_str());
    ImVec2 ts = text_size(F_REG, 26, tm); text_at(dl, F_REG, 26, ImVec2(o.x + ds.x - m - ts.x, o.y + px(148)), C_DIM, tm);
    float by = o.y + px(206), p = g_job->progress;
    auto bar = [&](float x0, float x1) { if (x1 - x0 < px(14)) x1 = x0 + px(14); grad_rect(dl, ImVec2(x0, by), ImVec2(x1, by + px(14)), px(7)); star_glow(dl, ImVec2(x1 - px(5), by + px(7)), px(34), mix(C_G1, IM_COL32_WHITE, 0.4f), 0.55f); dl->AddCircleFilled(ImVec2(x1 - px(7), by + px(7)), px(5), IM_COL32_WHITE, 20); };   // a comet
    dl->AddRectFilled(ImVec2(o.x + m, by), ImVec2(o.x + m + w, by + px(14)), C_CARD, px(7));
    if (done) dl->AddRectFilled(ImVec2(o.x + m, by), ImVec2(o.x + m + w, by + px(14)), ok ? C_OK : C_ERR, px(7));
    else if (p >= 0) bar(o.x + m, o.x + m + w * std::min(1.f, p));
    else { float t = std::fmod((float)ImGui::GetTime() * 0.5f, 1.3f) - 0.3f; bar(o.x + m + w * std::max(0.f, t), o.x + m + w * std::min(1.f, t + 0.3f)); }
    // the output, newest at the bottom
    ImGui::SetCursorPos(ImVec2(m, px(246)));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, v4(C_PANEL));
    bool qline = queue_left() > 1;
    ImGui::BeginChild("log", ImVec2(w, ds.y - px(246) - px(200) - (qline ? px(44) : 0)), ImGuiChildFlags_AlwaysUseWindowPadding, 0);
    ImGui::PushFont(F_REG, px(19));
    { std::lock_guard<std::mutex> g(g_job->mu);
      for (auto &l : g_job->lines) { bool red = l.find("[RED]") != std::string::npos; if (red) ImGui::PushStyleColor(ImGuiCol_Text, v4(C_ERR)); else ImGui::PushStyleColor(ImGuiCol_Text, v4(C_DIM)); ImGui::TextWrapped("%s", l.c_str()); ImGui::PopStyleColor(); } }
    if (!done) ImGui::SetScrollHereY(1.0f);
    ImGui::PopFont(); ImGui::EndChild(); ImGui::PopStyleColor();
    if (qline) {   // the build queue: what comes next
        std::string q; for (auto &i : g_queue) if (i.st == 0) q += (q.empty() ? "Up next: " : ", ") + i.name;
        ImGui::PushFont(F_REG, px(22)); ImGui::SetCursorPos(ImVec2(m, ds.y - px(178) - px(46)));
        ImGui::PushStyleColor(ImGuiCol_Text, v4(C_ACCENT_SOFT)); ImGui::PushTextWrapPos(m + w); ImGui::TextUnformatted(q.c_str()); ImGui::PopTextWrapPos(); ImGui::PopStyleColor(); ImGui::PopFont();
    }
    ImGui::SetCursorPos(ImVec2(m, ds.y - px(178)));
    if (!done) { if (big_button(queue_left() > 1 ? "Stop all builds###stop" : "Stop###stop", px(300))) { if (g_queue_on && g_job == g_queue_job) queue_stop(); g_job->cancel(); } focus_here(); ImGui::SameLine(); if (big_button("Back (keeps building)", px(420))) back();
        // Screen off (as the Android app's): the screen goes black, which on an OLED panel is off, and the launcher draws a few frames a second; any button wakes it
        ImGui::SameLine(); if (big_button("Screen off", px(280))) g_dim = true;
    }
    else {
        if (ok && !g_job_tid.empty()) {
            Game g;
            if (find_game(g_job_tid, g) && g.state == GameState::Ready) { if (big_button("Play now", px(300), true)) { g_job.reset(); back(); start_play(g); return; } focus_here(); ImGui::SameLine(); }
        }
        if (big_button("Done", px(300), g_job_tid.empty() || !ok)) { g_job.reset(); back(); g_focus_first = true; return; }
        if (!ok || g_job_tid.empty()) focus_here();
        ImGui::SameLine(); if (big_button("Open the full log", px(380))) { g_log_path = g_job->log_path; g_log_text = read_file(g_log_path, 4 << 20); go(Screen::Log); g_focus_first = true; }
        if (!ok) { ImGui::PushFont(F_REG, px(21)); ImGui::PushStyleColor(ImGuiCol_Text, v4(C_DIM)); ImGui::Text("Log: %s", g_job->log_path.c_str()); ImGui::PopStyleColor(); ImGui::PopFont(); }
    }
    if (back_pressed() && !g_stack.empty()) { if (done) g_job.reset(); back(); }
    hints({{"A", "Select"}, {"B", done ? "Close" : "Back"}});
}

// ---------- Log viewer ----------
static void screen_log() {
    topbar(basename_of(g_log_path).c_str());
    ImVec2 ds = ImGui::GetIO().DisplaySize; float m = px(56);
    ImGui::SetCursorPos(ImVec2(m, px(130)));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, v4(C_PANEL));
    ImGui::BeginChild("logv", ImVec2(ds.x - 2 * m, ds.y - px(130) - px(110)), 0, 0);
    ImGui::PushFont(F_REG, px(18));
    ImGui::TextUnformatted(g_log_text.c_str(), g_log_text.c_str() + g_log_text.size());
    if (g_focus_first) { ImGui::SetScrollHereY(1.0f); g_focus_first = false; }
    float sy = ImGui::GetScrollY(), step = px(60);
    if (ImGui::IsKeyDown(ImGuiKey_GamepadDpadDown) || ImGui::IsKeyDown(ImGuiKey_DownArrow) || ImGui::IsKeyDown(ImGuiKey_GamepadLStickDown)) ImGui::SetScrollY(sy + step * 0.5f);
    if (ImGui::IsKeyDown(ImGuiKey_GamepadDpadUp) || ImGui::IsKeyDown(ImGuiKey_UpArrow) || ImGui::IsKeyDown(ImGuiKey_GamepadLStickUp)) ImGui::SetScrollY(sy - step * 0.5f);
    ImGui::PopFont(); ImGui::EndChild(); ImGui::PopStyleColor();
    if (back_pressed()) back();
    hints({{"B", "Back"}});
}

// ---------- Browser ----------
static void screen_browser() {
    topbar(B.title.c_str());
    ImVec2 ds = ImGui::GetIO().DisplaySize; float m = px(56), w = ds.x - 2 * m;
    ImGui::SetCursorPos(ImVec2(m, px(124)));
    ImGui::PushFont(F_SEMI, px(24)); ImGui::PushStyleColor(ImGuiCol_Text, v4(C_ACCENT_SOFT)); ImGui::TextUnformatted(B.cwd.c_str()); ImGui::PopStyleColor(); ImGui::PopFont();
    // places
    std::vector<std::pair<std::string, std::string>> places = {{"Home", home()}};
    const char *user = getenv("USER");
    for (std::string base : {std::string("/run/media/") + (user ? user : ""), std::string("/run/media"), std::string("/media/") + (user ? user : ""), std::string("/mnt")}) {
        DIR *d = opendir(base.c_str()); if (!d) continue;
        while (auto *e = readdir(d)) { if (e->d_name[0] == '.') continue; std::string p = base + "/" + e->d_name; if (is_dir(p) && base != "/run/media") places.push_back({e->d_name, p}); }
        closedir(d);
    }
    for (auto &n : {"Downloads", "Emulation", "Games", "ROMs"}) if (is_dir(home() + "/" + n)) places.push_back({n, home() + "/" + n});
    ImGui::SetCursorPosX(m);
    for (size_t i = 0; i < places.size() && i < 8; i++) { if (i) ImGui::SameLine(); ImGui::PushFont(F_REG, px(22)); if (ImGui::Button(places[i].first.c_str())) B.cwd = places[i].second; ImGui::PopFont(); }
    // entries
    std::vector<std::pair<std::string, bool>> ents;
    if (DIR *d = opendir(B.cwd.c_str())) {
        while (auto *e = readdir(d)) {
            std::string n = e->d_name; if (n == "." || n == ".." || n[0] == '.') continue;
            std::string p = B.cwd + "/" + n; bool dir = is_dir(p);
            if (!dir) { if (B.dirs) continue; bool okx = B.exts.empty(); for (auto &x : B.exts) if (x != "/" && lower(n).size() >= x.size() && lower(n).compare(n.size() - x.size(), x.size(), x) == 0) okx = true; if (!okx) continue; }
            ents.push_back({n, dir});
        }
        closedir(d);
    }
    std::sort(ents.begin(), ents.end(), [](auto &a, auto &b) { if (a.second != b.second) return a.second; return lower(a.first) < lower(b.first); });
    float listh = ds.y - ImGui::GetCursorPosY() - px(200);
    ImGui::SetCursorPosX(m);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, v4(C_PANEL));
    ImGui::BeginChild("ents", ImVec2(w, listh), ImGuiChildFlags_NavFlattened);
    ImGui::PushFont(F_REG, px(24));
    bool first = true; float rw = w - px(44);
    auto row = [&](const std::string &name, int kind) -> bool {   // kind: 0 up, 1 folder, 2 file
        ImGui::PushID(name.c_str()); ImVec2 p = ImGui::GetCursorScreenPos(); float h = px(58);
        bool pressed = nav_button("r", ImVec2(rw, h));
        bool hov = lit(); ImDrawList *dl = ImGui::GetWindowDrawList();
        if (hov) row_bg(dl, p, ImVec2(p.x + rw, p.y + h), true, 14);
        float ix = p.x + px(22), iy = p.y + h / 2;
        if (kind == 1) { dl->AddRectFilled(ImVec2(ix, iy - px(10)), ImVec2(ix + px(30), iy + px(12)), C_ACCENT, px(3)); dl->AddRectFilled(ImVec2(ix, iy - px(14)), ImVec2(ix + px(13), iy - px(8)), C_ACCENT, px(2)); }
        else if (kind == 2) { dl->AddRectFilled(ImVec2(ix + px(4), iy - px(14)), ImVec2(ix + px(26), iy + px(14)), C_DIM, px(3)); dl->AddRectFilled(ImVec2(ix + px(8), iy - px(6)), ImVec2(ix + px(22), iy - px(4)), C_PANEL); dl->AddRectFilled(ImVec2(ix + px(8), iy + px(1)), ImVec2(ix + px(22), iy + px(3)), C_PANEL); }
        else { dl->AddTriangleFilled(ImVec2(ix + px(15), iy - px(12)), ImVec2(ix + px(3), iy + px(6)), ImVec2(ix + px(27), iy + px(6)), C_DIM); }
        ImVec2 ts = text_size(F_REG, 24, name.c_str());
        text_at(dl, kind == 2 ? F_SEMI : F_REG, 24, ImVec2(p.x + px(72), iy - ts.y / 2), kind == 2 ? C_ACCENT_SOFT : C_TEXT, name.c_str());
        ImGui::PopID(); return pressed;
    };
    if (B.cwd != "/") { if (row("Up one folder", 0)) { B.cwd = dirname_of(B.cwd); g_focus_first = true; } if (first) focus_here(); first = false; }
    for (auto &e : ents) {
        if (row(e.first, e.second ? 1 : 2)) {
            std::string p = B.cwd + "/" + e.first;
            if (e.second) { B.cwd = p; g_focus_first = true; }
            else { auto pick = B.pick; back(); g_focus_first = true; pick(p); ImGui::PopFont(); ImGui::EndChild(); ImGui::PopStyleColor(); return; }
        }
        if (first) focus_here();
        first = false;
    }
    if (ents.empty()) { ImGui::PushStyleColor(ImGuiCol_Text, v4(C_FAINT)); ImGui::TextUnformatted(B.dirs ? "No folders here." : "No matching files here."); ImGui::PopStyleColor(); }
    ImGui::PopFont(); ImGui::EndChild(); ImGui::PopStyleColor();
    ImGui::SetCursorPos(ImVec2(m, ds.y - px(170)));
    bool want_dir = B.dirs || std::find(B.exts.begin(), B.exts.end(), "/") != B.exts.end();
    if (want_dir) { if (big_button("Use this folder", px(380), true)) { auto pick = B.pick; std::string p = B.cwd; back(); g_focus_first = true; pick(p); return; } ImGui::SameLine(); }
    if (big_button("Cancel", px(260))) { back(); g_focus_first = true; return; }
    if (back_pressed()) { back(); return; }
    if (pad_pressed(ImGuiKey_GamepadFaceLeft) && B.cwd != "/") {
        B.cwd = dirname_of(B.cwd); g_focus_first = true;
    }
    if (pad_pressed(ImGuiKey_GamepadFaceUp) && want_dir) { auto pick = B.pick; std::string p = B.cwd; back(); pick(p); return; }
    hints(want_dir ? std::initializer_list<std::pair<const char *, const char *>>{{"A", "Open"}, {"Y", "Use this folder"}, {"X", "Up"}, {"B", "Cancel"}}
                   : std::initializer_list<std::pair<const char *, const char *>>{{"A", "Open / choose"}, {"X", "Up"}, {"B", "Cancel"}});
}

// ---------- Settings ----------
static bool toggle_row(const char *label, const char *desc, bool v, float w) {
    ImGui::PushID(label);
    float wrap = std::max(px(120), w - px(144));
    float h = desc ? px(76) + text_size(F_REG, 20, desc, wrap).y : px(70);
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool pressed = nav_button("row", ImVec2(w, h));
    bool hov = lit(); ImDrawList *dl = ImGui::GetWindowDrawList();
    row_bg(dl, p, ImVec2(p.x + w, p.y + h), hov);
    text_at(dl, F_SEMI, 25, ImVec2(p.x + px(24), p.y + px(desc ? 14 : 20)), C_TEXT, label);
    if (desc) text_at(dl, F_REG, 20, ImVec2(p.x + px(24), p.y + px(54)), C_DIM, desc, wrap);
    float sw = px(72), sh = px(38), sx = p.x + w - sw - px(24), sy = p.y + (h - sh) / 2;
    dl->AddRectFilled(ImVec2(sx, sy), ImVec2(sx + sw, sy + sh), alpha(C_FAINT, 0.35f), sh / 2); if (v) grad_rect(dl, ImVec2(sx, sy), ImVec2(sx + sw, sy + sh), sh / 2);
    dl->AddCircleFilled(ImVec2(v ? sx + sw - sh / 2 : sx + sh / 2, sy + sh / 2), sh / 2 - px(4), C_TEXT, 24);
    if (pressed) g_snd = v ? Snd::Off : Snd::On;
    ImGui::PopID();
    return pressed;
}
static bool choice_row(const char *label, const char *desc, const std::vector<std::pair<std::string, std::string>> &opts, std::string &value, float w) {
    size_t idx = 0; for (size_t i = 0; i < opts.size(); i++) if (opts[i].first == value) idx = i;
    const std::string &shown = opts[idx].second;
    ImVec2 ts = text_size(F_SEMI, 24, shown.c_str());
    ImGui::PushID(label);
    float wrap = std::max(px(120), w - ts.x - px(190));
    float h = desc ? px(76) + text_size(F_REG, 20, desc, wrap).y : px(70);
    ImVec2 p = ImGui::GetCursorScreenPos();
    bool pressed = nav_button("row", ImVec2(w, h));
    bool hov = lit(); ImDrawList *dl = ImGui::GetWindowDrawList();
    row_bg(dl, p, ImVec2(p.x + w, p.y + h), hov);
    text_at(dl, F_SEMI, 25, ImVec2(p.x + px(24), p.y + px(desc ? 14 : 20)), C_TEXT, label);
    if (desc) text_at(dl, F_REG, 20, ImVec2(p.x + px(24), p.y + px(54)), C_DIM, desc, wrap);
    { float x1 = p.x + w - px(24), x0 = x1 - ts.x - px(92), cy = p.y + h / 2; dl->AddRectFilled(ImVec2(x0, cy - px(23)), ImVec2(x1, cy + px(23)), alpha(C_ACCENT, hov ? 0.26f : 0.14f), px(23));
      text_at(dl, F_SEMI, 24, ImVec2(x0 + px(46), cy - ts.y / 2), hov ? C_TEXT : C_ACCENT_SOFT, shown.c_str()); chevron(dl, ImVec2(x0 + px(23), cy), px(7), -1, C_ACCENT_SOFT); chevron(dl, ImVec2(x1 - px(23), cy), px(7), 1, C_ACCENT_SOFT); }
    bool changed = false;
    if (pressed || (ImGui::IsItemFocused() && (pad_pressed(ImGuiKey_GamepadDpadRight) || pad_pressed(ImGuiKey_RightArrow)))) { idx = (idx + 1) % opts.size(); changed = true; g_snd = Snd::Select; }
    if (ImGui::IsItemFocused() && (pad_pressed(ImGuiKey_GamepadDpadLeft) || pad_pressed(ImGuiKey_LeftArrow))) { idx = (idx + opts.size() - 1) % opts.size(); changed = true; }
    if (changed) value = opts[idx].first;
    ImGui::PopID();
    return changed;
}
static void detail_row(const char *label, const std::string &value, float w) {
    ImGui::PushFont(F_SEMI, px(26));
    ImGui::TextUnformatted(label);
    ImGui::PopFont();
    ImGui::PushFont(F_REG, px(24));
    ImGui::PushStyleColor(ImGuiCol_Text, v4(C_DIM));
    ImGui::PushTextWrapPos(ImGui::GetCursorPosX() + w);
    ImGui::TextUnformatted(value.c_str());
    ImGui::PopTextWrapPos();
    ImGui::PopStyleColor();
    ImGui::PopFont();
}
static void link_row(const char *label, const std::string &value, float w, std::function<void()> on) {
    ImGui::PushID(label);
    ImVec2 p = ImGui::GetCursorScreenPos(); float h = px(96);
    bool pressed = nav_button("row", ImVec2(w, h));
    bool hov = lit(); ImDrawList *dl = ImGui::GetWindowDrawList();
    row_bg(dl, p, ImVec2(p.x + w, p.y + h), hov);
    text_at(dl, F_SEMI, 25, ImVec2(p.x + px(24), p.y + px(14)), C_TEXT, label);
    dl->PushClipRect(p, ImVec2(p.x + w - px(60), p.y + h), true);
    text_at(dl, F_REG, 20, ImVec2(p.x + px(24), p.y + px(54)), value.empty() ? C_FAINT : C_DIM, value.empty() ? "not set" : value.c_str());
    dl->PopClipRect();
    chevron(dl, ImVec2(p.x + w - px(38), p.y + h / 2), px(9), 1, hov ? C_TEXT : C_FAINT);
    ImGui::PopID();
    if (pressed) on();
}
static void section(const char *t, bool first = false) { if (!first) ImGui::Dummy(ImVec2(0, px(16))); ImGui::PushFont(F_SEMI, px(24)); ImGui::PushStyleColor(ImGuiCol_Text, v4(C_ACCENT_SOFT));
    { ImVec2 p = ImGui::GetCursorScreenPos(); float h = ImGui::GetTextLineHeight(); grad_rect(ImGui::GetWindowDrawList(), ImVec2(p.x + px(2), p.y + px(3)), ImVec2(p.x + px(7), p.y + h - px(3)), px(3)); ImGui::SetCursorPosX(ImGui::GetCursorPosX() + px(20)); }
    ImGui::TextUnformatted(t); ImGui::PopStyleColor(); ImGui::PopFont(); }

// ---------- Settings › Online play: the Rustendo account ----------
static void rustendo_settings(float w) {
    section("Online play (Rustendo)");
    std::string say; int st = rustendo_sign_state(&say);
    if (!rustendo_app_builtin() && !rustendo_signed_in()) {
        static char id[80]; static bool init = false; if (!init) { init = true; snprintf(id, sizeof id, "%s", C.get("rustendo_app_id").c_str()); }
        detail_row("Rustendo app ID", "Rustendo gives each app an ID. On rustendo.network sign in, open Dashboard › Developer apps › New app, add the redirect http://127.0.0.1:53682/callback, tick identity, presence and game, and enter the client ID here", w);
        ImGui::PushFont(F_REG, px(26)); ImGui::SetNextItemWidth(w);
        if (ImGui::InputTextWithHint("##rapp", "The app's client ID", id, sizeof id)) C.set("rustendo_app_id", trim(id));
        ImGui::PopFont();
    }
    if (rustendo_signed_in()) {
        link_row("Rustendo account", rustendo_name() + " · press to sign out", w, [] { confirm("Sign out of Rustendo?", "Games play offline until you sign in again.", "Sign out", [] { rustendo_sign_out(); }); });
        if (st == 3 && say != "Signed in.") detail_row("Online play", say, w);
    } else if (st == 1 || st == 2) {
        link_row("Stop signing in", say, w, [] { rustendo_sign_cancel(); });
        if (st == 1) {
            static char addr[1024]; detail_row("Did the browser end on a page that does not open?", "Copy that page's address and paste it here", w);
            ImGui::PushFont(F_REG, px(26)); ImGui::SetNextItemWidth(w);
            ImGui::InputTextWithHint("##rpaste", "http://127.0.0.1:…/callback?code=…", addr, sizeof addr);
            if (ImGui::IsItemDeactivatedAfterEdit()) { rustendo_sign_paste(addr); addr[0] = 0; }
            ImGui::PopFont();
        }
    } else link_row("Sign in to Rustendo", st == 4 ? say : "The free community server for Switch online play. Opens rustendo.network in the browser", w, [] { rustendo_sign_in(); });
    static std::atomic<int> chk{0};   // 1 asking, 2 could not
    long long at = rustendo_checked(); std::string when = "Not checked yet";
    if (at) { long long m = std::max(0LL, ((long long)time(nullptr) - at) / 60); when = "Checked " + (m < 2 ? std::string("just now") : m < 120 ? std::to_string(m) + " minutes ago" : std::to_string(m / 60) + " hours ago"); }
    int n = 0; for (auto &g : LIB.snapshot()) { RustendoState s = rustendo_state(g); if (s != RustendoState::No) n++; }
    link_row("Games that work online", chk == 1 ? "Asking Rustendo…" : (chk == 2 ? "Rustendo could not be reached. " : "") + std::to_string(n) + " of your games · " + when + ", and again by itself every few hours", w, [] {
        if (chk != 1) { chk = 1; std::thread([] { chk = rustendo_check(12) ? 0 : 2; }).detach(); } });
}

static const char *POWER_TEXT = "Full power: the CPU and GPU at their highest speed. Balanced: the system decides. Battery saver: that, and 30 fps where the game can. Also in the in-game menu (Start + Select)";
static void screen_settings() {
    topbar("Settings");
    ImVec2 ds = ImGui::GetIO().DisplaySize; float w = std::min(ds.x - px(112), px(1240));
    ImGui::SetCursorPos(ImVec2((ds.x - w) / 2, px(124)));
    ImGui::BeginChild("set", ImVec2(w + px(48), ds.y - px(124) - px(100)), 0, ImGuiWindowFlags_NoBackground);
    w -= px(4);
    if (const char *sy = getenv("PNL_DEMO_SCROLL")) ImGui::SetScrollY(px((float)atof(sy)));   // screenshots of the lower rows
    section("Your files", true);
    link_row("Keys", C.get("keys"), w, [] { browse("Choose your prod.keys", C.get("keys").empty() ? home() : C.get("keys"), false, {".keys"}, [](const std::string &p) { C.set("keys", p); LIB.rescan(); }); });
    focus_here();
    link_row("Games folder", C.get("games_dir"), w, [] { browse("Choose your games folder", C.get("games_dir"), true, {}, [](const std::string &p) { C.set("games_dir", p); LIB.rescan(); }); });
    link_row("Updates & DLC folder", C.get("updates_dir").empty() ? std::string("Optional: a folder of updates and DLC, matched to the games in your games folder") : C.get("updates_dir"), w, [] {
        browse("Choose your updates & DLC folder", C.get("updates_dir").empty() ? C.get("games_dir") : C.get("updates_dir"), true, {}, [](const std::string &p) { C.set("updates_dir", p); LIB.rescan(); }); });
    if (!C.get("updates_dir").empty()) link_row("Stop using the updates & DLC folder", C.get("updates_dir"), w, [] { C.set("updates_dir", ""); LIB.rescan(); });
    link_row("Firmware (fonts)", is_file(P.data + "/firmware/fonts/standard.ttf") ? C.get("firmware") : std::string(), w, [] {
        browse("Choose your firmware folder or .zip", C.get("firmware").empty() ? home() : C.get("firmware"), false, {".zip", "/"}, [](const std::string &p) { C.set("firmware", p); g_job = extract_fonts_job(p); g_job_tid.clear(); go(Screen::Build); g_focus_first = true; }); });
    link_row("Build folder", (C.get("builds_dir").empty() ? std::string("The app's own storage") : builds_root()) + " · To move a build, open its game's page and choose Move or delete the build", w, [] { browse("Choose where builds are kept", builds_root(), true, {}, [](const std::string &p) {
        if (g_job && g_job->running) { message("Not now", "Wait until the build or move that is running is done, then change the folder."); return; }
        if (p != P.data + "/builds" && access(p.c_str(), W_OK)) { message("Not this folder", "Peanuts Native cannot write to " + p + ". Choose another one."); return; }
        builds_root_use(p); LIB.rescan(); }); });
    if (!C.get("builds_dir").empty()) link_row("Go back to the app's own storage", "New builds go to this handheld's own storage again. The ones you have stay where they are and still play", w, [] {
        if (g_job && g_job->running) { message("Not now", "Wait until the build or move that is running is done, then change the folder."); return; }
        builds_root_use(""); LIB.rescan(); g_focus_first = true; });
    if (toggle_row("Load NSP / XCI directly", "Keep original files and keys in place. Compressed games use a full .nup.", C.on("nsp_direct", false), w))
        C.set("nsp_direct", C.on("nsp_direct", false) ? "0" : "1");
    if (toggle_row("Delete old game files after a build", "Once a new build is ready, the .nup an older one left goes. Your own dumps and saves stay.", C.on("drop_old_nups", true), w))
        C.set("drop_old_nups", C.on("drop_old_nups", true) ? "0" : "1");
    link_row("Storage", "How much room each game's build takes, and what can be deleted", w, [] { storage_open(); });
    link_row("Build several games", queue_left() ? std::to_string(queue_left()) + " to go" : "One after another, for example overnight", w, [] { go(Screen::Queue); g_focus_first = true; });
    section("Play defaults");
    { std::string v = C.get("layout", "switch");
      if (choice_row("Button layout", "Switch: A is the right button, as on the Switch. Labels: A is the button labelled A.", {{"switch", "Switch"}, {"xbox", "Labels"}}, v, w)) C.set("layout", v); }
    { std::string v = C.get("quit_combo", "1");
      if (choice_row("Quit a game", "Hold these buttons for 1.5 seconds while playing to close the game", {{"1", "Select + Start"}, {"2", "L + R + Select + Start"}, {"3", "L3 + R3"}, {"0", "Off"}}, v, w)) C.set("quit_combo", v); }
    { std::string v = power_of("");
      if (choice_row("Power", clocks_helper_installed() ? POWER_TEXT : "Full power needs a one-time setup with your password (below). Battery saver: 30 fps where the game can", {{"full", "Full power"}, {"balanced", "Balanced"}, {"saver", "Battery saver"}}, v, w)) power_set("", v); }
    if (toggle_row("Keep graphics memory in place", gpu_memory_helper_installed() ? "While a game runs its graphics are not moved out to swap, which may break models and textures in long sessions. For every game" : "May stop models and textures breaking in long sessions, in every game. Needs a one-time setup with your password (below)",
                   C.get("gpu_keep", "1") == "1", w)) C.set("gpu_keep", C.get("gpu_keep", "1") == "1" ? "0" : "1");
    if (!clocks_helper_installed() || !gpu_memory_helper_installed()) link_row(clocks_helper_installed() ? "Set up graphics memory" : "Set up max clocks and graphics memory", "Installs small helpers so no password is asked each time", w, [] {
        std::string inst = clocks_installer_path(); std::string out; const char *user = getenv("USER");
        int rc = run_capture({"pkexec", "env", std::string("PN_USER=") + (user ? user : ""), "sh", inst}, {}, out);
        helpers_ask_again(); if (rc == 0 && clocks_helper_installed() && gpu_memory_helper_installed()) message("All set up", "While a game runs, the CPU and GPU run at full speed and its graphics memory stays in place. Each has its own switch here.");
        else message("Set it up in a terminal", "Open a terminal (Konsole) in Desktop Mode and run:\n\n    sudo sh " + inst + "\n\nThen come back here." + (out.empty() ? "" : "\n\n" + trim(out))); });
    if (toggle_row("Free memory for the game", "When memory runs low while you play, closes the web browser, Discord, Spotify, the performance overlay and a running build, so the game can go on", C.get("mem_rescue", "1") == "1", w))
        C.set("mem_rescue", C.get("mem_rescue", "1") == "1" ? "0" : "1");
    if (toggle_row("Motion controls", "The controller's gyro, and the Thor's own motion sensor, for games that use it", C.on("gyro", true), w)) C.set("gyro", C.on("gyro", true) ? "0" : "1");
    if (toggle_row("Rumble", nullptr, C.on("rumble", true), w)) C.set("rumble", C.on("rumble", true) ? "0" : "1");
    if (toggle_row("Background shader builds", "Smoother start; a few effects may pop in late the first time", C.on("pso_async", true), w)) C.set("pso_async", C.on("pso_async", true) ? "0" : "1");
    { std::vector<std::pair<std::string, std::string>> o = {{"system", "ArmadaOS's"}};
      for (const char *d : {"stable", "newest"}) { std::string ver = trim(read_file(P.share + "/turnip/" + d + "/VERSION")); if (!ver.empty()) o.push_back({d, std::string(d[0] == 's' ? "Stable " : "Newest ") + ver}); }
      std::string v = C.get("gpu_driver", "system");
      if (o.size() > 1 && choice_row("Graphics driver", "The Turnip GPU driver games use. Try another if models stretch or the picture flickers: Stable is Mesa's newest release, Newest its development version", o, v, w)) C.set("gpu_driver", v); }
    { std::string v = C.get("display", "0");
      if (choice_row("Screen", "Which display games open on (the Thor's top screen is the first)", {{"0", "First"}, {"1", "Second"}}, v, w)) C.set("display", v); }
    if (toggle_row("Play in a window", "For Desktop Mode; F11 switches while playing", C.on("windowed", false), w)) C.set("windowed", C.on("windowed", false) ? "0" : "1");
    { std::string v = C.get("crt", "0");
      if (choice_row("CRT filter", "How every game's picture is drawn: as an old TV, a handheld's dots or an LCD's stripes (each game can pick its own)", {{"0", "Off"}, {"1", "Scanlines"}, {"2", "CRT"}, {"3", "Curved CRT"}, {"4", "Dot matrix"}, {"5", "LCD3x"}}, v, w)) C.set("crt", v); }
    if (toggle_row("Bottom screen stats", "Games without a companion show frame rate, GPU, CPU, temperature, power and RAM on the bottom screen", C.on("bottom_stats", true), w)) C.set("bottom_stats", C.on("bottom_stats", true) ? "0" : "1");
    if (toggle_row("CRT filter on the bottom screen too", "The companion's page gets the game's CRT look as well", C.on("crt_bottom", false), w)) C.set("crt_bottom", C.on("crt_bottom", false) ? "0" : "1");
    { std::string v = C.get("bottom_video", "wayland");
      if (choice_row("Bottom screen window", "How the companion's window joins ArmadaOS's bottom screen. Wayland: the way ArmadaOS's own apps join it (touch works). X11: the old way", {{"x11", "X11"}, {"wayland", "Wayland"}}, v, w)) C.set("bottom_video", v); }
    rustendo_settings(w);
    section("Players");
    { auto v = players(); std::string n; for (auto &p : v) n += (n.empty() ? "" : ", ") + p.label();
      link_row("Players", v.size() > 1 ? n : "Share this handheld: each player gets saves of their own", w, [] { go(Screen::Players); g_focus_first = true; }); }
    section("Miis");
    link_row("Your Miis", "Make Miis that games list as the console's own (Mario Kart, Tomodachi Life, ...)", w, [] { g_miis_loaded = false; go(Screen::Miis); g_focus_first = true; });
    section("Steam");
    link_row("Add all built games to Steam", steam_users().empty() ? "Steam is not set up on this handheld" : "Shortcuts with artwork, so they can be played from Game Mode", w, [] {
        std::vector<Game> ready; for (auto &g : LIB.snapshot()) if (!g.pack_dir.empty()) ready.push_back(g);   // an older build plays too (its shortcut keeps working after a rebuild)
        if (ready.empty()) message("No games to add", "Build a game first; built games can then be added to Steam."); else add_to_steam(ready); });
    section("Look");
    { std::string v = C.get("library_view", "grid"); if (choice_row("Games list", "Grid: every game at a glance. Big covers: one large cover at a time", {{"grid", "Grid"}, {"covers", "Big covers"}}, v, w)) C.set("library_view", v); }
    { std::string v = C.get("menu_sounds", "soft"); if (choice_row("Menu sounds", "Soft tones as you move and choose. Never while a game runs", {{"off", "Off"}, {"soft", "Soft"}, {"loud", "Louder"}}, v, w)) C.set("menu_sounds", v); }
    { std::string v = ui_theme();
      if (choice_row("Theme", "Galaxy: a violet nebula. Peanuts: amber on charcoal. Steam: the accent of Steam's interface, a Decky CSS Loader theme's when one sets it. The in-game menu takes its colour too", {{"galaxy", "Galaxy"}, {"peanuts", "Peanuts"}, {"steam", "Steam"}}, v, w)) { C.set("theme", v); apply_style(); } }
    if (toggle_row("Moving stars", "The sky behind every page drifts and twinkles. Off: it stands still", C.get("sky_motion", "1") == "1", w)) C.set("sky_motion", C.get("sky_motion", "1") == "1" ? "0" : "1");
    if (toggle_row("Colors from the cover", "The sky takes on the colors of the game you are on", C.get("sky_cover", "1") == "1", w)) C.set("sky_cover", C.get("sky_cover", "1") == "1" ? "0" : "1");
    if (toggle_row("Launch screen", "A game's cover on the stars while it starts, in place of a black screen", C.get("launch_screen", "1") == "1", w)) C.set("launch_screen", C.get("launch_screen", "1") == "1" ? "0" : "1");
    if (toggle_row("Games on the bottom screen", "While you look through your games the bottom screen shows the one you are on: time played, your last picture and your note. For ArmadaOS", C.get("bottom_games", "1") == "1", w)) C.set("bottom_games", C.get("bottom_games", "1") == "1" ? "0" : "1");
    section("Updates");
    if (toggle_row("Check for updates when it starts", "Asks GitHub for a newer Peanuts Native for Linux; it never updates without asking you", C.get("update_check", "1") == "1", w))
        C.set("update_check", C.get("update_check", "1") == "1" ? "0" : "1");
    { int st = g_upd_state; std::string v; { std::lock_guard<std::mutex> l(g_upd_mu); v = st == 2 ? "Version " + g_upd.version + " is available (you have " + P.version + ")" : st == 3 ? "You have the newest version (" + P.version + ")" : st == 1 ? "Checking…" : st == 4 ? "Could not check: " + g_upd_why : "You have " + P.version; }
      if (st == 2) link_row("Update now", v, w, [] { update_offer(); });
      else link_row("Check for updates", v, w, [] { update_check_async(); }); }
    if (toggle_row("Newer game updates", "Marks the Switch 1 games in your list that have a newer update than yours, and says whether Peanuts Native supports it. Reads titledb's public list twice a day; your own games are not sent anywhere", C.get("game_updates", "1") == "1", w))
        C.set("game_updates", C.get("game_updates", "1") == "1" ? "0" : "1");
    if (C.get("game_updates", "1") == "1") {
        static std::atomic<int> chk{0};   // 1 reading, 2 could not
        long long at = game_updates_checked(); std::string v = "Not checked yet"; int n = 0; for (auto &g : LIB.snapshot()) if (game_update(g).any) n++;
        if (at) { long long m = std::max(0LL, ((long long)time(nullptr) - at) / 60); v = std::to_string(n) + " of your games have one · checked " + (m < 2 ? std::string("just now") : m < 120 ? std::to_string(m) + " minutes ago" : m < 2880 ? std::to_string(m / 60) + " hours ago" : std::to_string(m / 1440) + " days ago"); }
        link_row("Check your games now", chk == 1 ? "Reading the list…" : (chk == 2 ? "The list could not be reached. " : "") + v, w, [] {
            if (chk != 1) { chk = 1; std::thread([] { chk = game_updates_check() ? 0 : 2; }).detach(); } });
    }
    link_row("Companions", "Newer maps, items and quests for the bottom screen, without waiting for an update of this app", w, [] { companions_open(""); });
    link_row("Build kits", "Newer setups for your games, and games this version does not have yet, without waiting for an update of this app", w, [] { kits_open(""); });
    if (big_button("Quit Peanuts Native", px(480))) request_quit();
    // One read-only navigation stop. Let ImGui scroll the whole text into
    // view without making the individual lines look or behave like buttons.
    ImGui::Dummy(ImVec2(0, px(12)));
    ImVec2 about = ImGui::GetCursorScreenPos();
    ImGui::PushFont(F_SEMI, px(26));
    ImGui::TextColored(v4(C_ACCENT_SOFT), "About");
    ImGui::PopFont();
    { std::string why; bool t = tools_ok(&why);
      detail_row("Build tools", t ? "Python 3.14, the importer, .NET 10 and spirv-val are bundled and ready" : why, w); }
    detail_row("Logs", P.logs + "   (Report a problem on a game's page packs the ones to send)", w);
    ImGui::PushFont(F_REG, px(24)); ImGui::PushStyleColor(ImGuiCol_Text, v4(C_DIM)); ImGui::PushTextWrapPos(w);
    ImGui::TextUnformatted("Peanuts Native for Linux, built on Peanuts Native by igawa6 (a fork of Banana Native by moceure, built on nxnative by seedds) and the Eden Duo companion runtime. "
                           "GPL-3.0-or-later. It contains no Nintendo code, keys or firmware, and plays only games you dumped from your own console.");
    ImGui::PopTextWrapPos(); ImGui::PopStyleColor(); ImGui::PopFont();
    ImVec2 end(about.x + w, ImGui::GetCursorScreenPos().y);
    ImGui::ItemAdd(ImRect(about, end), ImGui::GetID("about-text"));
    bool reading = ImGui::IsItemFocused();
    if (reading) {
        auto y = about.y + px(14);
        ImGui::GetWindowDrawList()->AddLine(ImVec2(about.x + px(96), y), ImVec2(end.x, y), C_ACCENT, px(2));
    }
    ImGui::Dummy(ImVec2(0, px(16)));
    ImGui::EndChild();
    if (back_pressed()) back();
    if (reading) hints({{"B", "Back"}});
    else hints({{"A", "Change"}, {"B", "Back"}});
}

// ---------- Miis (Settings › Miis): the player's own, which games list as the console's (DM_MII_DB) ----------
static void miis_save() { if (!mii_save(g_miis)) message("Not saved", "The Miis could not be written to " + P.data + "/mii."); }
static ImU32 rgb_col(uint32_t c, int a = 255) { return IM_COL32(c >> 16 & 255, c >> 8 & 255, c & 255, a); }

// A drawing of a Mii from its numbers (not the console's model): the face in its skin colour, hair, eyes, eyebrows, nose, mouth, facial hair, glasses and mole
static void draw_mii(ImDrawList *dl, ImVec2 c, float r, const Mii &m) {
    ImU32 skin = rgb_col(mii_color_rgb("faceline_color", m.get("faceline_color"))), hair = rgb_col(mii_color_rgb("hair_color", m.get("hair_color")));
    ImU32 eyec = rgb_col(mii_color_rgb("eye_color", m.get("eye_color"))), brow = rgb_col(mii_color_rgb("eyebrow_color", m.get("eyebrow_color")));
    ImU32 mouth = rgb_col(mii_color_rgb("mouth_color", m.get("mouth_color"))), beard = rgb_col(mii_color_rgb("beard_color", m.get("beard_color")));
    ImU32 fav = rgb_col(mii_color_rgb("favorite_color", m.get("favorite_color"))), glass = rgb_col(mii_color_rgb("glass_color", m.get("glass_color")));
    float wide = 0.85f + m.get("build") / 127.f * 0.3f, tall = 0.9f + m.get("height") / 127.f * 0.2f;
    // shirt in the favourite colour
    dl->AddRectFilled(ImVec2(c.x - r * 0.95f * wide, c.y + r * 0.95f), ImVec2(c.x + r * 0.95f * wide, c.y + r * 1.6f), fav, r * 0.4f, ImDrawFlags_RoundCornersTop);
    // hair behind, face
    int ht = m.get("hair_type");
    if (ht != 30 && ht != 31) dl->AddEllipseFilled(ImVec2(c.x, c.y - r * 0.12f), ImVec2(r * 0.98f * wide, r * 0.98f * tall), hair, 0, 48);
    float fw = r * (0.78f + (m.get("faceline_type") % 4) * 0.03f) * wide, fh = r * 0.86f * tall;
    dl->AddEllipseFilled(ImVec2(c.x, c.y + r * 0.08f), ImVec2(fw, fh), skin, 0, 48);
    // fringe
    if (ht != 30 && ht != 31) {
        float side = m.get("hair_flip") ? -1.f : 1.f;
        dl->PathArcTo(ImVec2(c.x, c.y - r * 0.12f), r * 0.86f * wide, 3.14159f * 1.05f, 3.14159f * 1.95f, 32);
        dl->PathLineTo(ImVec2(c.x + side * r * 0.55f * wide, c.y - r * 0.30f)); dl->PathLineTo(ImVec2(c.x - side * r * 0.30f * wide, c.y - r * 0.42f));
        dl->PathFillConvex(hair);
    }
    // eyes and eyebrows
    float ex = r * (0.18f + m.get("eye_x") * 0.022f), ey = c.y + r * (-0.05f + (m.get("eye_y") - 12) * 0.03f), es = r * (0.06f + m.get("eye_scale") * 0.012f);
    for (int sgn : {-1, 1}) {
        ImVec2 e(c.x + sgn * ex, ey);
        dl->AddEllipseFilled(e, ImVec2(es * 1.1f, es * (1.1f + (m.get("eye_aspect") - 3) * 0.12f)), IM_COL32(255, 255, 255, 255), 0, 20);
        dl->AddCircleFilled(e, es * 0.62f, eyec, 16); dl->AddCircleFilled(e, es * 0.28f, IM_COL32(15, 15, 15, 255), 12);
        float bx = r * (0.18f + m.get("eyebrow_x") * 0.022f), by = c.y + r * (-0.05f + (m.get("eyebrow_y") - 10) * 0.03f) - es * 1.9f, bw = r * (0.12f + m.get("eyebrow_scale") * 0.01f);
        float tilt = (m.get("eyebrow_rotate") - 6) * 0.012f * r;
        dl->AddLine(ImVec2(c.x + sgn * (bx - bw), by + tilt), ImVec2(c.x + sgn * (bx + bw), by - tilt), brow, r * 0.05f);
    }
    // nose, mouth
    float ny = c.y + r * (0.18f + (m.get("nose_y") - 9) * 0.025f), ns = r * (0.04f + m.get("nose_scale") * 0.008f);
    dl->AddCircleFilled(ImVec2(c.x, ny), ns, IM_COL32(0, 0, 0, 40), 16);
    float my = c.y + r * (0.45f + (m.get("mouth_y") - 13) * 0.025f), mw = r * (0.12f + m.get("mouth_scale") * 0.015f), mh = r * (0.03f + m.get("mouth_aspect") * 0.01f);
    dl->AddEllipseFilled(ImVec2(c.x, my), ImVec2(mw, mh), mouth, 0, 24);
    // beard, mustache
    if (m.get("beard_type")) dl->AddEllipseFilled(ImVec2(c.x, c.y + r * 0.62f), ImVec2(fw * 0.75f, r * 0.28f), beard, 0, 32);
    if (m.get("beard_type")) dl->AddEllipseFilled(ImVec2(c.x, my), ImVec2(mw * 1.1f, mh * 1.4f), mouth, 0, 24);
    if (m.get("mustache_type")) { float yy = my - mh - r * 0.05f - (m.get("mustache_y") - 10) * r * 0.01f, ww = r * (0.12f + m.get("mustache_scale") * 0.015f);
        dl->AddEllipseFilled(ImVec2(c.x - ww * 0.5f, yy), ImVec2(ww * 0.55f, r * 0.05f), beard, 0, 16); dl->AddEllipseFilled(ImVec2(c.x + ww * 0.5f, yy), ImVec2(ww * 0.55f, r * 0.05f), beard, 0, 16); }
    // glasses, mole
    if (m.get("glass_type")) { float gs = es * (1.9f + m.get("glass_scale") * 0.15f), gy = ey + (m.get("glass_y") - 10) * r * 0.012f;
        for (int sgn : {-1, 1}) dl->AddCircle(ImVec2(c.x + sgn * ex, gy), gs, glass, 24, r * 0.035f);
        dl->AddLine(ImVec2(c.x - ex + gs, gy), ImVec2(c.x + ex - gs, gy), glass, r * 0.03f); }
    if (m.get("mole_type")) dl->AddCircleFilled(ImVec2(c.x + (m.get("mole_x") - 8) * r * 0.06f, c.y + (m.get("mole_y") - 10) * r * 0.035f), r * (0.02f + m.get("mole_scale") * 0.004f), IM_COL32(40, 25, 20, 255), 12);
}

// A number row: Left / Right (or A) step through the console's range; a colour field shows its colour
static bool num_row(const MiiField &f, Mii &m, float w) {
    ImGui::PushID(f.key);
    ImVec2 p = ImGui::GetCursorScreenPos(); float h = px(70);
    bool pressed = nav_button("row", ImVec2(w, h));
    bool hov = lit(); ImDrawList *dl = ImGui::GetWindowDrawList();
    row_bg(dl, p, ImVec2(p.x + w, p.y + h), hov);
    text_at(dl, F_SEMI, 24, ImVec2(p.x + px(22), p.y + px(20)), C_TEXT, f.label);
    int v = m.get(f.key); std::string k = f.key; bool colour = k.find("color") != std::string::npos;
    std::string shown = k == "gender" ? (v ? "Female" : "Male") : (k == "hair_flip" || k == "mole_type") ? (v ? "Yes" : "No")
                      : std::to_string(v - f.min + 1) + " / " + std::to_string(f.max - f.min + 1);
    shown = "<  " + shown + "  >";
    ImVec2 ts = text_size(F_SEMI, 23, shown.c_str()); float tx = p.x + w - ts.x - px(24);
    text_at(dl, F_SEMI, 23, ImVec2(tx, p.y + (h - ts.y) / 2), C_ACCENT_SOFT, shown.c_str());
    if (colour) dl->AddRectFilled(ImVec2(tx - px(52), p.y + px(17)), ImVec2(tx - px(16), p.y + h - px(17)), rgb_col(mii_color_rgb(k, v)), px(8));
    int d = 0;
    if (pressed || (ImGui::IsItemFocused() && (pad_pressed(ImGuiKey_GamepadDpadRight) || pad_pressed(ImGuiKey_RightArrow)))) d = 1;
    if (ImGui::IsItemFocused() && (pad_pressed(ImGuiKey_GamepadDpadLeft) || pad_pressed(ImGuiKey_LeftArrow))) d = -1;
    if (ImGui::IsItemFocused() && pad_pressed(ImGuiKey_GamepadR1)) d = 10;
    if (ImGui::IsItemFocused() && pad_pressed(ImGuiKey_GamepadL1)) d = -10;
    if (d) { int n = f.max - f.min + 1; int x = ((v - f.min + d) % n + n) % n + f.min; m.set(f.key, x); }
    ImGui::PopID();
    return d != 0;
}

// ---------- the Mii editor, as the Android app's (dev.peanuts.mii.MiiEditor): the live Mii drawn from the firmware's parts (mii_render.cpp), the parts of the
// current tab as pictures to pick, and the tab's colours, placing and sizes. L1 / R1 change the tab, Y is Random, X is Undo, + is Done, B leaves (asking first) ----------
struct MiiPic { SDL_Texture *t = nullptr; int used = 0; };
static std::map<std::string, MiiPic> g_pics; static int g_pic_frame = 0;
// A picture of m (key names it), made off the screen thread; nullptr until it is there
static SDL_Texture *mii_pic(const std::string &key, const Mii &m, int size, float yaw, float zoom, bool front) {
    auto it = g_pics.find(key);
    if (it != g_pics.end()) { it->second.used = g_pic_frame; return it->second.t; }
    std::vector<uint8_t> rgba; int n = 0;
    if (mii_render_take(key, rgba, n)) {
        SDL_Texture *t = SDL_CreateTexture(R, SDL_PIXELFORMAT_ABGR8888, SDL_TEXTUREACCESS_STATIC, n, n);
        if (t) { SDL_UpdateTexture(t, nullptr, rgba.data(), n * 4); SDL_SetTextureBlendMode(t, SDL_BLENDMODE_BLEND_PREMULTIPLIED); SDL_SetTextureScaleMode(t, SDL_SCALEMODE_LINEAR); }
        g_pics[key] = {t, g_pic_frame};
        return t;
    }
    mii_render_request(key, m, size, yaw, zoom, front);
    return nullptr;
}
static void mii_pics_trim() {   // at most 700 pictures: the ones not shown longest go
    g_pic_frame++;
    if (g_pics.size() <= 700) return;
    std::vector<std::pair<int, std::string>> by; for (auto &e : g_pics) by.push_back({e.second.used, e.first});
    std::sort(by.begin(), by.end());
    for (size_t i = 0; i + 600 < by.size(); i++) { auto it = g_pics.find(by[i].second); if (it->second.t) SDL_DestroyTexture(it->second.t); g_pics.erase(it); }
}
static std::string mii_key(const Mii &m) { return std::to_string(std::hash<std::string>{}(mii_charinfo(m) + m.name)); }

struct MiiGroup { const char *field; int count; const char *label; float zoom; };
struct MiiTab { const char *name; std::vector<MiiGroup> groups; const char *color; int palette; const char *across, *down; std::vector<std::array<const char *, 4>> steps; };
enum { PAL_COMMON = 0, PAL_SKIN, PAL_FAVORITE };
static const std::vector<MiiTab> &mii_tabs() {
    static const std::vector<MiiTab> t = {
        {"Hair", {{"hair_type", 132, nullptr, 0.95f}}, "hair_color", PAL_COMMON, nullptr, nullptr, {}},
        {"Eyes", {{"eye_type", 60, nullptr, 2.1f}}, "eye_color", PAL_COMMON, "eye_x", "eye_y",
         {{"eye_scale", "Size", "Smaller", "Bigger"}, {"eye_aspect", "Shape", "Rounder", "Taller"}, {"eye_rotate", "Turn", "Less", "More"}}},
        {"Mouth", {{"mouth_type", 36, nullptr, 2.1f}}, "mouth_color", PAL_COMMON, nullptr, "mouth_y", {{"mouth_scale", "Size", "Smaller", "Bigger"}, {"mouth_aspect", "Shape", "Flatter", "Taller"}}},
        {"Brows", {{"eyebrow_type", 24, nullptr, 2.1f}}, "eyebrow_color", PAL_COMMON, "eyebrow_x", "eyebrow_y",
         {{"eyebrow_scale", "Size", "Smaller", "Bigger"}, {"eyebrow_aspect", "Shape", "Flatter", "Taller"}, {"eyebrow_rotate", "Turn", "Less", "More"}}},
        {"Nose", {{"nose_type", 18, nullptr, 2.1f}}, nullptr, PAL_COMMON, nullptr, "nose_y", {{"nose_scale", "Size", "Smaller", "Bigger"}}},
        {"Face", {{"faceline_type", 12, "Shape", 1.35f}, {"faceline_wrinkle", 12, "Wrinkles", 1.6f}, {"faceline_make", 12, "Make-up", 1.6f}}, "faceline_color", PAL_SKIN, nullptr, nullptr, {}},
        {"Extras", {{"glass_type", 20, "Glasses", 1.6f}, {"beard_type", 6, "Beard", 1.4f}, {"mustache_type", 6, "Mustache", 1.8f}, {"mole_type", 2, "Mole", 1.8f}}, nullptr, PAL_COMMON, nullptr, nullptr, {}},
        {"Body", {}, "favorite_color", PAL_FAVORITE, nullptr, nullptr, {}},
    };
    return t;
}
// In Extras: the picked group's colour, across, down and size
static std::array<const char *, 4> mii_extra(const std::string &f) {
    if (f == "glass_type") return {"glass_color", nullptr, "glass_y", "glass_scale"};
    if (f == "beard_type") return {"beard_color", nullptr, nullptr, nullptr};
    if (f == "mustache_type") return {"beard_color", nullptr, "mustache_y", "mustache_scale"};
    return {nullptr, "mole_x", "mole_y", "mole_scale"};
}
static std::vector<int> mii_classic(const std::string &f) {
    if (f == "eye_color") return {8, 9, 10, 11, 12, 13};
    if (f == "mouth_color") return {19, 20, 21, 22, 23};
    if (f == "glass_color") return {8, 14, 15, 16, 17, 18};
    return {8, 1, 2, 3, 4, 5, 6, 7};
}
static struct MiiEd {
    Mii m; int index = -1; std::string original; std::vector<std::map<std::string, int>> undo; int tab = 0; std::string group; bool more = false;
    float yaw = 0, drag_yaw = 0; bool focus_tile = true; int pad_start[2] = {0, 0}; bool pad_drag = false; char name[64] = "";
} ED;
static const MiiField *mii_field_of(const std::string &k) { for (auto &f : mii_fields()) if (k == f.key) return &f; return nullptr; }
static void mii_edit_open(int index, const Mii &m) {
    ED = MiiEd(); ED.index = index; ED.m = m; ED.original = index >= 0 ? mii_charinfo(m) + m.name : ""; snprintf(ED.name, sizeof ED.name, "%s", m.name.c_str());
    mii_render_drop_pending(); go(Screen::MiiEdit); g_focus_first = true;
}
static void ed_change(const char *field, int v) {
    if (!field) return;
    if (ED.m.get(field) == v) return;
    ED.undo.push_back(ED.m.v); if (ED.undo.size() > 200) ED.undo.erase(ED.undo.begin());
    ED.m.set(field, v);
}
static const MiiGroup *ed_group() {
    auto &t = mii_tabs()[ED.tab];
    for (auto &g : t.groups) if (ED.group == g.field) return &g;
    return t.groups.empty() ? nullptr : &t.groups[0];
}
static bool ed_changed() { return ED.index < 0 || mii_charinfo(ED.m) + ED.m.name != ED.original; }
static void ed_done() {
    if (ED.index < 0 && g_miis.size() >= 100) { message("Too many Miis", "There are already 100 Miis. Delete one first."); return; }
    ED.m.name = mii_clean_name(ED.name); if (ED.m.name.empty()) ED.m.name = "Mii";
    if (ED.index >= 0 && ED.index < (int)g_miis.size()) g_miis[ED.index] = ED.m; else g_miis.push_back(ED.m);
    miis_save(); back();
}
static void ed_leave() {
    if (!ed_changed() || (ED.index < 0 && ED.undo.empty())) { back(); return; }
    confirm("Leave without saving?", "The changes to this Mii are not kept.", "Leave", [] { back(); });
}
static void ed_set_tab(int t) { int n = (int)mii_tabs().size(); ED.tab = ((t % n) + n) % n; ED.group.clear(); ED.more = false; ED.focus_tile = true; mii_render_drop_pending(); }

// A swatch: the colour, ringed when it is the field's value
static bool ed_swatch(const char *id, uint32_t rgb, bool on, ImVec2 sz) {
    ImGui::PushID(id); ImVec2 p = ImGui::GetCursorScreenPos();
    bool pr = nav_button("s", sz); bool hov = lit();
    ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + sz.x, p.y + sz.y), rgb_col(rgb), px(9));
    dl->AddRect(p, ImVec2(p.x + sz.x, p.y + sz.y), on ? C_ACCENT : hov ? C_ACCENT_SOFT : alpha(C_FAINT, 0.4f), px(9), 0, px(on ? 4 : hov ? 3 : 1));
    ImGui::PopID(); return pr;
}
static void ed_palette(const char *field, int palette, float w) {
    auto rgb = [&](int k) { return palette == PAL_SKIN ? mii_color_rgb("faceline_color", k) : palette == PAL_FAVORITE ? mii_color_rgb("favorite_color", k) : mii_color_rgb("hair_color", k); };
    auto grid = [&](const std::vector<int> &which, int cols, float h) {
        float gap = px(6), sw = (w - gap * (cols - 1)) / cols;
        for (size_t i = 0; i < which.size(); i++) {
            if (i % cols) ImGui::SameLine(0, gap);
            char id[16]; snprintf(id, sizeof id, "c%d", which[i]);
            if (ed_swatch(id, rgb(which[i]), ED.m.get(field) == which[i], ImVec2(sw, h))) ed_change(field, which[i]);
        }
    };
    if (palette == PAL_COMMON) {
        auto cl = mii_classic(field); bool in = std::find(cl.begin(), cl.end(), ED.m.get(field)) != cl.end();
        grid(cl, 8, px(46));
        if (ED.more || !in) { std::vector<int> all(100); for (int k = 0; k < 100; k++) all[k] = k; ImGui::Dummy(ImVec2(0, px(4))); grid(all, 10, px(30)); }
        else { ImGui::PushFont(F_SEMI, px(20)); if (ImGui::Button("More colours", ImVec2(w, px(44)))) ED.more = true; ImGui::PopFont(); }
    } else { std::vector<int> all(palette == PAL_SKIN ? 10 : 12); for (size_t k = 0; k < all.size(); k++) all[k] = (int)k; grid(all, palette == PAL_SKIN ? 5 : 6, px(50)); }
}
static void ed_stepper(const char *field, const char *label, const char *less, const char *more, float w) {
    const MiiField *f = mii_field_of(field); if (!f) return;
    ImGui::PushID(field); ImGui::PushFont(F_SEMI, px(20));
    float lw = px(78), vw = px(86), bw = (w - lw - vw - px(16)) / 2;
    ImGui::AlignTextToFramePadding(); ImGui::TextUnformatted(label); ImGui::SameLine(lw);
    if (ImGui::Button(less, ImVec2(bw, px(46)))) ed_change(field, ED.m.get(field) - 1);
    ImGui::SameLine(0, px(8));
    char v[32]; snprintf(v, sizeof v, "%d of %d", ED.m.get(field) - f->min + 1, f->max - f->min + 1);
    ImVec2 c = ImGui::GetCursorScreenPos(); ImVec2 ts = text_size(F_SEMI, 20, v);
    text_at(ImGui::GetWindowDrawList(), F_SEMI, 20, ImVec2(c.x + (vw - ts.x) / 2, c.y + (px(46) - ts.y) / 2), C_DIM, v);
    ImGui::Dummy(ImVec2(vw, px(46))); ImGui::SameLine(0, px(8));
    if (ImGui::Button(more, ImVec2(bw, px(46)))) ed_change(field, ED.m.get(field) + 1);
    ImGui::PopFont(); ImGui::PopID();
}
// Place: buttons for each way, and a pad to drag (a step every 22 px); a whole drag is one Undo
static void ed_place(const char *across, const char *down, float w) {
    ImGui::PushFont(F_SEMI, px(20));
    float bw = (w - px(24)) / 4;
    if (down) { if (ImGui::Button("Up", ImVec2(bw, px(46)))) ed_change(down, ED.m.get(down) - 1); ImGui::SameLine(0, px(8));
                if (ImGui::Button("Down", ImVec2(bw, px(46)))) ed_change(down, ED.m.get(down) + 1); }
    if (across) { if (down) ImGui::SameLine(0, px(8)); if (ImGui::Button("Closer", ImVec2(bw, px(46)))) ed_change(across, ED.m.get(across) - 1); ImGui::SameLine(0, px(8));
                  if (ImGui::Button("Apart", ImVec2(bw, px(46)))) ed_change(across, ED.m.get(across) + 1); }
    ImGui::PopFont();
    ImVec2 p = ImGui::GetCursorScreenPos(); ImVec2 sz(w, px(120));
    ImGui::InvisibleButton("pad", sz, ImGuiButtonFlags_MouseButtonLeft);
    ImDrawList *dl = ImGui::GetWindowDrawList();
    dl->AddRectFilled(p, ImVec2(p.x + sz.x, p.y + sz.y), C_CARD, px(14)); dl->AddRect(p, ImVec2(p.x + sz.x, p.y + sz.y), alpha(C_FAINT, 0.4f), px(14));
    const char *t = across && down ? "Drag here: up and down moves it, sideways spaces it" : "Drag here: up and down moves it";
    ImVec2 ts = text_size(F_REG, 19, t); text_at(dl, F_REG, 19, ImVec2(p.x + (sz.x - ts.x) / 2, p.y + (sz.y - ts.y) / 2), C_DIM, t);
    if (ImGui::IsItemActivated()) { ED.pad_start[0] = across ? ED.m.get(across) : 0; ED.pad_start[1] = down ? ED.m.get(down) : 0; ED.undo.push_back(ED.m.v); ED.pad_drag = true; }
    if (ImGui::IsItemActive()) {
        ImVec2 d = ImGui::GetMouseDragDelta(0, 0); float step = px(22);
        if (across) ED.m.set(across, ED.pad_start[0] + (int)std::lround(d.x / step));
        if (down) ED.m.set(down, ED.pad_start[1] + (int)std::lround(d.y / step));
    } else if (ED.pad_drag) { ED.pad_drag = false; if (!ED.undo.empty() && ED.undo.back() == ED.m.v) ED.undo.pop_back(); }
}

static void screen_mii_edit() {
    mii_pics_trim();
    auto &tabs = mii_tabs(); const MiiTab &t = tabs[ED.tab];
    topbar(ED.index >= 0 ? ("Edit " + ED.m.name).c_str() : "New Mii");
    ImVec2 ds = ImGui::GetIO().DisplaySize; float W2 = std::min(ds.x - px(80), px(1760)), left = (ds.x - W2) / 2, top = px(118), bottom = ds.y - px(92);
    bool parts = mii_parts_present() && mii_render_status().empty();
    // ---- the tabs and the header's buttons
    ImGui::SetCursorPos(ImVec2(left, top));
    ImGui::PushFont(F_SEMI, px(22));
    for (int i = 0; i < (int)tabs.size(); i++) {
        bool on = i == ED.tab;
        ImGui::PushStyleColor(ImGuiCol_Button, v4(on ? C_ACCENT : C_CARD)); ImGui::PushStyleColor(ImGuiCol_Text, v4(on ? C_ON_ACCENT : C_TEXT));
        if (ImGui::Button(tabs[i].name, ImVec2(std::min(px(118), (W2 - px(3 * 156 + 20)) / tabs.size() - px(6)), px(50)))) ed_set_tab(i);
        ImGui::PopStyleColor(2); ImGui::SameLine(0, px(6));
    }
    float bx = left + W2 - px(3 * 150 + 12);
    ImGui::SetCursorPos(ImVec2(bx, top));
    if (ImGui::Button("Random (Y)", ImVec2(px(150), px(50)))) { ED.undo.push_back(ED.m.v); Mii r = mii_random(ED.m.name); ED.m.v = r.v; }
    ImGui::SameLine(0, px(6));
    ImGui::BeginDisabled(ED.undo.empty());
    if (ImGui::Button("Undo (X)", ImVec2(px(150), px(50))) && !ED.undo.empty()) { ED.m.v = ED.undo.back(); ED.undo.pop_back(); }
    ImGui::EndDisabled(); ImGui::SameLine(0, px(6));
    ImGui::PushStyleColor(ImGuiCol_Button, v4(C_ACCENT)); ImGui::PushStyleColor(ImGuiCol_Text, v4(C_ON_ACCENT));
    if (ImGui::Button("Done (+)", ImVec2(px(150), px(50)))) ed_done();
    ImGui::PopStyleColor(2); ImGui::PopFont();
    float y0 = top + px(66), h = bottom - y0;
    // ---- the live Mii: turned by the right stick or by dragging it
    float pw = std::min(px(440), W2 * 0.27f), tw = px(450), mw = W2 - pw - tw - px(40);
    {
        ImDrawList *bg = ImGui::GetWindowDrawList();
        ImVec2 a(left, y0), b(left + pw, y0 + std::min(h, pw * 1.25f));
        glass(bg, a, b, px(22), C_PANEL);
        float rx = ImGui::GetKeyData(ImGuiKey_GamepadRStickRight)->AnalogValue - ImGui::GetKeyData(ImGuiKey_GamepadRStickLeft)->AnalogValue;
        if (std::fabs(rx) > 0.2f) ED.yaw = std::clamp(ED.yaw + rx * 3.f, -80.f, 80.f);
        ImGui::SetCursorScreenPos(a); ImGui::InvisibleButton("turn", ImVec2(b.x - a.x, b.y - a.y));
        if (ImGui::IsItemActivated()) ED.drag_yaw = ED.yaw;
        if (ImGui::IsItemActive()) ED.yaw = std::clamp(ED.drag_yaw + ImGui::GetMouseDragDelta(0, 0).x * 0.4f, -80.f, 80.f);
        if (parts) {
            int yq = (int)std::lround(ED.yaw / 5) * 5;
            static SDL_Texture *last = nullptr; static std::string last_key;
            std::string key = "p:" + mii_key(ED.m) + ":" + std::to_string(yq);
            SDL_Texture *tx = mii_pic(key, ED.m, 512, (float)yq, 1.f, true);
            if (tx) { last = tx; last_key = key; } else if (last && !g_pics.count(last_key)) last = nullptr;
            float side = std::min(b.x - a.x, b.y - a.y) - px(20);
            ImVec2 c((a.x + b.x) / 2, (a.y + b.y) / 2);
            if (last) bg->AddImage((ImTextureID)(intptr_t)last, ImVec2(c.x - side / 2, c.y - side / 2), ImVec2(c.x + side / 2, c.y + side / 2));
        } else {
            draw_mii(bg, ImVec2((a.x + b.x) / 2, a.y + (b.y - a.y) * 0.42f), (b.x - a.x) * 0.28f, ED.m);
            std::string why = mii_render_status().empty() ? "Your firmware's Mii parts are missing: import your firmware (Settings) to see your Mii as games show it. This is a sketch." : mii_render_status();
            ImGui::PushFont(F_REG, px(18)); ImGui::PushStyleColor(ImGuiCol_Text, v4(C_FAINT));
            ImGui::SetCursorScreenPos(ImVec2(a.x + px(16), b.y - px(92))); ImGui::PushTextWrapPos(b.x - px(16)); ImGui::TextUnformatted(why.c_str()); ImGui::PopTextWrapPos();
            ImGui::PopStyleColor(); ImGui::PopFont();
        }
        if (parts) text_at(bg, F_REG, 17, ImVec2(a.x + px(16), b.y - px(30)), C_FAINT, "Turn: right stick, or drag");
    }
    // ---- the tiles: this Mii with each part of the tab
    ImGui::SetCursorPos(ImVec2(left + pw + px(20), y0));
    ImGui::BeginChild("tiles", ImVec2(mw, h), ImGuiChildFlags_NavFlattened, ImGuiWindowFlags_NoBackground);
    {
        int cols = std::max(3, (int)(mw / px(150))); float gap = px(10), ts = (mw - px(14) - gap * (cols - 1)) / cols;
        if (t.groups.empty()) {   // Body: the favourite colour, big
            section("Favourite colour");
            ed_palette("favorite_color", PAL_FAVORITE, mw - px(14));
            if (ED.focus_tile) { ED.focus_tile = false; }
        }
        for (auto &g : t.groups) {
            if (g.label) section(g.label);
            for (int k = 0; k < g.count; k++) {
                if (k % cols) ImGui::SameLine(0, gap);
                ImGui::PushID(g.field); ImGui::PushID(k);
                bool on = ED.m.get(g.field) == k, current = ed_group() == &g;
                if (on && current && ED.focus_tile) { ImGui::SetKeyboardFocusHere(); ED.focus_tile = false; g_focus_first = false; }
                ImVec2 p = ImGui::GetCursorScreenPos();
                bool pr = nav_button("t", ImVec2(ts, ts));
                bool hov = lit(), vis = ImGui::IsItemVisible();
                ImDrawList *dl = ImGui::GetWindowDrawList();
                dl->AddRectFilled(p, ImVec2(p.x + ts, p.y + ts), hov ? C_CARD_HI : C_CARD, px(14));
                if (vis) {
                    if (parts) {
                        Mii v = ED.m; v.set(g.field, k);
                        if (!strcmp(g.field, "mole_type") && k == 1) v.set("mole_scale", std::max(4, v.get("mole_scale")));
                        SDL_Texture *tx = mii_pic(std::string("t:") + g.field + ":" + mii_key(v) + ":" + std::to_string((int)(g.zoom * 100)), v, 160, 0, g.zoom, false);
                        if (tx) { dl->PushClipRect(p, ImVec2(p.x + ts, p.y + ts), true); dl->AddImageRounded((ImTextureID)(intptr_t)tx, p, ImVec2(p.x + ts, p.y + ts), ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, px(14)); dl->PopClipRect(); }
                    } else { char n[8]; snprintf(n, sizeof n, "%d", k + 1); ImVec2 q = text_size(F_SEMI, 24, n); text_at(dl, F_SEMI, 24, ImVec2(p.x + (ts - q.x) / 2, p.y + (ts - q.y) / 2), C_DIM, n); }
                }
                dl->AddRect(p, ImVec2(p.x + ts, p.y + ts), on ? C_ACCENT : hov ? C_ACCENT_SOFT : C_EDGE, px(14), 0, px(on ? 4 : hov ? 3 : 1));
                if (pr) { ED.group = g.field; ed_change(g.field, k); }
                if (ImGui::IsItemFocused() && ED.group != g.field && t.groups.size() > 1) ED.group = g.field;   // the tools follow the group the cursor is in
                ImGui::PopID(); ImGui::PopID();
            }
        }
        if (const MiiGroup *g = ed_group()) {
            const MiiField *f = mii_field_of(g->field);
            ImGui::Dummy(ImVec2(0, px(6)));
            ImGui::PushFont(F_REG, px(19)); ImGui::PushStyleColor(ImGuiCol_Text, v4(C_DIM));
            ImGui::Text("%s %d of %d", g->label ? g->label : t.name, ED.m.get(g->field) + 1, f ? f->max - f->min + 1 : g->count);
            ImGui::PopStyleColor(); ImGui::PopFont();
        }
        ImGui::Dummy(ImVec2(0, px(30)));
    }
    ImGui::EndChild();
    // ---- the tools: colour, placing, sizes; Body's name, gender, height and build
    ImGui::SetCursorPos(ImVec2(left + W2 - tw, y0));
    ImGui::BeginChild("tools", ImVec2(tw, h), ImGuiChildFlags_NavFlattened, ImGuiWindowFlags_NoBackground);
    {
        float w = tw - px(16);
        const char *color = t.color, *across = t.across, *down = t.down; std::vector<std::array<const char *, 4>> steps = t.steps; std::string title = t.name;
        if (!strcmp(t.name, "Extras")) { const MiiGroup *g = ed_group(); auto x = mii_extra(g->field); color = x[0]; across = x[1]; down = x[2]; steps.clear(); if (x[3]) steps.push_back({x[3], "Size", "Smaller", "Bigger"}); title = g->label; }
        ImGui::PushFont(F_DISP, px(28)); ImGui::TextUnformatted(title.c_str()); ImGui::PopFont();
        std::vector<const char *> resets; if (across) resets.push_back(across); if (down) resets.push_back(down); for (auto &s : steps) resets.push_back(s[0]);
        if (!resets.empty()) { ImGui::SameLine(w - px(120)); ImGui::PushFont(F_SEMI, px(20));
            if (ImGui::Button("Reset", ImVec2(px(120), px(40)))) { Mii d = mii_default(0, "x"); ED.undo.push_back(ED.m.v); for (auto r : resets) ED.m.set(r, d.get(r)); }
            ImGui::PopFont(); }
        if (!strcmp(t.name, "Body")) {
            section("Name");
            ImGui::PushFont(F_SEMI, px(24)); ImGui::SetNextItemWidth(w);
            if (ImGui::InputTextWithHint("##name", "Name (10 characters)", ED.name, sizeof ED.name)) ED.m.name = mii_clean_name(ED.name);
            ImGui::PopFont();
            section("Gender");
            ImGui::PushFont(F_SEMI, px(22));
            for (int gsel = 0; gsel < 2; gsel++) {
                bool on = ED.m.get("gender") == gsel; if (gsel) ImGui::SameLine(0, px(8));
                ImGui::PushStyleColor(ImGuiCol_Button, v4(on ? C_ACCENT : C_CARD)); ImGui::PushStyleColor(ImGuiCol_Text, v4(on ? C_ON_ACCENT : C_TEXT));
                if (ImGui::Button(gsel ? "Female" : "Male", ImVec2((w - px(8)) / 2, px(50)))) ed_change("gender", gsel);
                ImGui::PopStyleColor(2);
            }
            ImGui::PopFont();
            for (const char *bf : {"height", "build"}) {
                section(!strcmp(bf, "height") ? "Height" : "Build");
                int v = ED.m.get(bf); ImGui::SetNextItemWidth(w); ImGui::PushID(bf);
                if (ImGui::SliderInt("##s", &v, 0, 127, "")) ED.m.set(bf, v);
                if (ImGui::IsItemActivated()) ED.undo.push_back(ED.m.v);
                ImGui::PopID();
            }
            if (ED.index >= 0) {
                section("This Mii");
                int at = ED.index;
                if (at > 0) link_row("Make it the first", "The first Mii owns your amiibo and comes first in games", w, [at] { std::swap(g_miis[0], g_miis[at]); miis_save(); ED.index = 0; });
                if (g_miis.size() < 100) link_row("Duplicate", "A copy to change, as a new Mii", w, [] { Mii c = ED.m; Mii n = mii_default(0, c.name + " 2"); n.v = c.v; mii_edit_open(-1, n); });
                link_row("Delete", "Removes it from your Miis", w, [at] { confirm("Delete " + g_miis[at].name + "?", "Games will no longer list it.", "Delete", [at] { g_miis.erase(g_miis.begin() + at); miis_save(); back(); }); });
            }
        }
        if (color && strcmp(t.name, "Body")) { section("Colour"); ed_palette(color, t.palette, w); }
        if (!strcmp(t.name, "Hair")) {
            ImGui::Dummy(ImVec2(0, px(6)));
            if (toggle_row("Part on the other side", "The hair's parting flipped", ED.m.get("hair_flip") != 0, w)) ed_change("hair_flip", ED.m.get("hair_flip") ? 0 : 1);
        }
        if (across || down) { section("Place"); ed_place(across, down, w); }
        if (!steps.empty()) section("Size and shape");
        for (auto &s : steps) ed_stepper(s[0], s[1], s[2], s[3], w);
        ImGui::Dummy(ImVec2(0, px(30)));
    }
    ImGui::EndChild();
    // ---- the controller
    bool typing = ImGui::GetIO().WantTextInput;
    if (!typing) {
        if (pad_pressed(ImGuiKey_GamepadL1) || pad_pressed(ImGuiKey_PageUp)) ed_set_tab(ED.tab - 1);
        if (pad_pressed(ImGuiKey_GamepadR1) || pad_pressed(ImGuiKey_PageDown)) ed_set_tab(ED.tab + 1);
        if (pad_pressed(ImGuiKey_GamepadFaceUp)) { ED.undo.push_back(ED.m.v); Mii r = mii_random(ED.m.name); ED.m.v = r.v; }
        if (pad_pressed(ImGuiKey_GamepadFaceLeft) && !ED.undo.empty()) { ED.m.v = ED.undo.back(); ED.undo.pop_back(); }
        if (pad_pressed(ImGuiKey_GamepadStart)) ed_done();
        if (back_pressed()) ed_leave();
    }
    hints({{"L1/R1", "Tab"}, {"A", "Pick"}, {"Y", "Random"}, {"X", "Undo"}, {"+", "Done"}, {"B", "Back"}});
}

static void screen_miis() {
    mii_pics_trim();
    if (!g_miis_loaded) { g_miis = mii_load(); g_miis_loaded = true; }
    topbar("Miis");
    ImVec2 ds = ImGui::GetIO().DisplaySize; float w = std::min(ds.x - px(112), px(1240));
    ImGui::SetCursorPos(ImVec2((ds.x - w) / 2, px(124)));
    ImGui::BeginChild("miis", ImVec2(w + px(20), ds.y - px(124) - px(100)), ImGuiChildFlags_NavFlattened, ImGuiWindowFlags_NoBackground);
    w -= px(4);
    ImGui::PushFont(F_REG, px(21)); ImGui::PushStyleColor(ImGuiCol_Text, v4(C_DIM)); ImGui::PushTextWrapPos(w);
    ImGui::TextUnformatted("Your own Miis. Games that ask for a Mii (Mario Kart 8 Deluxe, Tomodachi Life, Miitopia and others) list them as the console's own, before the six "
                           "default Miis, and the first one is the owner of your amiibo. Up to 100.");
    ImGui::PopTextWrapPos(); ImGui::PopStyleColor(); ImGui::PopFont(); ImGui::Dummy(ImVec2(0, px(8)));
    if (g_miis.size() < 100) {
        link_row("New Mii", "Starts from one of the console's default Miis", w, [] { mii_edit_open(-1, mii_default((int)(g_miis.size() % 6), "Mii " + std::to_string(g_miis.size() + 1))); });
        focus_here();
        link_row("Random Mii", "A surprise face to start from", w, [] { mii_edit_open(-1, mii_random("Mii " + std::to_string(g_miis.size() + 1))); });
    }
    if (!g_miis.empty()) section("Your Miis");
    for (int i = 0; i < (int)g_miis.size(); i++) {
        ImGui::PushID(i);
        ImVec2 p = ImGui::GetCursorScreenPos(); float h = px(110);
        bool pressed = nav_button("mii", ImVec2(w, h));
        bool hov = lit(); ImDrawList *dl = ImGui::GetWindowDrawList();
        row_bg(dl, p, ImVec2(p.x + w, p.y + h), hov);
        dl->PushClipRect(p, ImVec2(p.x + w, p.y + h), true);
        SDL_Texture *pic = mii_parts_present() && mii_render_status().empty() ? mii_pic("l:" + mii_key(g_miis[i]), g_miis[i], 200, 0, 1.f, false) : nullptr;
        if (pic) dl->AddImage((ImTextureID)(intptr_t)pic, ImVec2(p.x + px(16), p.y + px(4)), ImVec2(p.x + px(118), p.y + px(106)));
        else draw_mii(dl, ImVec2(p.x + px(70), p.y + px(52)), px(40), g_miis[i]);
        dl->PopClipRect();
        text_at(dl, F_SEMI, 27, ImVec2(p.x + px(140), p.y + px(22)), C_TEXT, g_miis[i].name.c_str());
        text_at(dl, F_REG, 20, ImVec2(p.x + px(140), p.y + px(62)), C_DIM, i == 0 ? "First: your amiibo's owner. A: edit" : "A: edit");
        if (pressed) { g_mii_at = i; mii_edit_open(i, g_miis[i]); }
        ImGui::PopID();
    }
    ImGui::Dummy(ImVec2(0, px(40)));
    ImGui::EndChild();
    if (back_pressed()) back();
    hints({{"A", "Open"}, {"B", "Back"}});
}

// ---------- amiibo (a game's settings › amiibo): the player's own, added from the list or from .bin dumps ----------
static std::string g_amiibo_tid;
static void screen_amiibo() {
    Game g; if (!find_game(g_amiibo_tid, g)) { back(); return; }
    topbar(("amiibo · " + g.name).c_str());
    ImVec2 ds = ImGui::GetIO().DisplaySize; float w = std::min(ds.x - px(112), px(1240));
    ImGui::SetCursorPos(ImVec2((ds.x - w) / 2, px(124)));
    ImGui::BeginChild("amb", ImVec2(w + px(20), ds.y - px(124) - px(100)), ImGuiChildFlags_NavFlattened, ImGuiWindowFlags_NoBackground);
    w -= px(4);
    std::string tid = g.tid; bool on = amiibo_on(tid);
    if (toggle_row("amiibo for this game", "Peanuts' stand takes the game's amiibo reader; place one from the in-game menu (Start + Select)", on, w)) C.set(tid + ".amiibo", on ? "0" : "1");
    focus_here();
    link_row("Add an amiibo", "From the list of every amiibo (the ones that work in this game first)", w, [] { go(Screen::AmiiboAdd); g_focus_first = true; });
    link_row("Import amiibo dumps", "A .bin file or a folder of them (only the figure's ID and UID are read)", w, [] {
        browse("Choose an amiibo .bin or a folder", home() + "/Downloads", false, {".bin", "/"}, [](const std::string &p) {
            std::string why; int n = amiibo_import(p, why);
            if (n) message("amiibo added", std::to_string(n) + (n == 1 ? " amiibo is" : " amiibo are") + " now yours, for every game."); else message("Nothing added", why); }); });
    auto own = amiibo_own();
    section(own.empty() ? "You have no amiibo yet" : "Your amiibo (for every game)");
    for (auto &o : own) {
        std::string uses = amiibo_uses(tid, o.id);
        std::string d = (uses.empty() ? std::string("Not listed for this game") : "In this game: " + uses) + (o.areas ? " · keeps game data" : "");
        std::string key = o.key, nm = amiibo_title(o.name);
        ImGui::PushID(key.c_str());
        link_row(nm.c_str(), amiibo_series_of(o.id) + " series · " + d, w, [key, nm] { confirm("Remove " + nm + "?", "It is taken out of your amiibo, with the data games kept on it.", "Remove", [key] { amiibo_remove(key); }); });
        ImGui::PopID();
    }
    ImGui::Dummy(ImVec2(0, px(40)));
    ImGui::EndChild();
    if (back_pressed()) back();
    hints({{"A", "Select"}, {"B", "Back"}});
}
static void screen_amiibo_add() {
    Game g; if (!find_game(g_amiibo_tid, g)) { back(); return; }
    topbar("Add an amiibo");
    ImVec2 ds = ImGui::GetIO().DisplaySize; float w = std::min(ds.x - px(112), px(1240));
    ImGui::SetCursorPos(ImVec2((ds.x - w) / 2, px(124)));
    ImGui::BeginChild("amba", ImVec2(w + px(20), ds.y - px(124) - px(100)), ImGuiChildFlags_NavFlattened, ImGuiWindowFlags_NoBackground);
    w -= px(4);
    static char q[64] = "";
    ImGui::PushFont(F_SEMI, px(24)); ImGui::SetNextItemWidth(w); ImGui::InputTextWithHint("##q", "Search every amiibo by name", q, sizeof q); ImGui::PopFont();
    std::string ql = lower(trim(q));
    auto add = [](const AmiiboInfo &a) {
        std::string nm = amiibo_title(a.name);
        if (amiibo_add_listed(a.id).empty()) message("Not added", "It could not be saved in " + amiibo_dir() + ".");
        else message("amiibo added", nm + " is yours now: place it from the in-game menu (Start + Select, then amiibo).");
    };
    int shown = 0;
    if (ql.empty()) {
        auto fit = amiibo_fitting(g.tid);
        section(fit.empty() ? "AmiiboAPI lists no amiibo for this game: search above" : "amiibo that work in this game");
        for (auto &a : fit) { ImGui::PushID(a.id.c_str()); std::string u = amiibo_series_of(a.id) + " series · " + amiibo_uses(g.tid, a.id);
                              link_row(amiibo_title(a.name).c_str(), u, w, [a, add] { add(a); }); ImGui::PopID(); if (!shown++) focus_here(); if (shown > 300) break; }
    } else {
        section("Found");
        for (auto &a : amiibo_db().all) {
            if (lower(a.name).find(ql) == std::string::npos) continue;
            std::string u = amiibo_uses(g.tid, a.id); ImGui::PushID(a.id.c_str());
            link_row(amiibo_title(a.name).c_str(), amiibo_series_of(a.id) + " series · " + (u.empty() ? "not listed for this game" : "in this game: " + u), w, [a, add] { add(a); });
            ImGui::PopID();
            if (++shown >= 80) break;
        }
        if (!shown) { ImGui::PushFont(F_REG, px(21)); ImGui::TextUnformatted("No amiibo by that name."); ImGui::PopFont(); }
    }
    ImGui::Dummy(ImVec2(0, px(40)));
    ImGui::EndChild();
    if (!ImGui::GetIO().WantTextInput && back_pressed()) back();
    hints({{"A", "Add"}, {"B", "Back"}});
}

static void screen_game_settings() {
    Game g; if (!find_game(g_sel_tid, g)) { back(); return; }
    topbar(("Settings · " + g.name).c_str());
    ImVec2 ds = ImGui::GetIO().DisplaySize; float w = std::min(ds.x - px(112), px(1240));
    ImGui::SetCursorPos(ImVec2((ds.x - w) / 2, px(124)));
    ImGui::BeginChild("gset", ImVec2(w + px(48), ds.y - px(124) - px(100)), 0, ImGuiWindowFlags_NoBackground);
    if (const char *sy = getenv("PNL_DEMO_SCROLL")) ImGui::SetScrollY(px((float)atof(sy)));   // screenshots of the lower rows
    w -= px(4);
    auto key = [&](const char *k) { return g.tid + "." + k; };
    auto gv = [&](const char *k, const char *def) { return C.game(g.tid, k, def); };
    if (!(g.cat && g.cat->s2) && !aw_host(g.tid).empty()) {   // Asterwake's engine (core.cpp aw_mode): its own build beside the Peanuts one, which stays
        std::string v = gv("engine", "peanuts");
        if (choice_row("Engine", basename_of(aw_host(g.tid)) == "nxhost_generic" ? "Asterwake is experimental here: it makes a profile from your game files. Needs its own Build"
                                                                                  : "Asterwake has its own profile for this game (experimental). Needs its own Build", {{"peanuts", "Peanuts Native"}, {"asterwake", "Asterwake"}}, v, w)) {
            C.set(key("engine"), v); LIB.refresh_builds(); }
        focus_here();
    }
    { BestInfo b = best_info(g.tid); const char *n = b.differ == 1 ? " setting of yours differs" : " of your settings differ";
      link_row("Best settings", b.differ ? (b.known ? "Tested for this game · " : "Standard settings · ") + std::to_string(b.differ) + n : b.known ? "Tested for this game, and you are using them" : "You are using the standard ones", w, [] { go(Screen::Best); g_focus_first = true; }); focus_here(); }
    { std::string v = gv("layout", "switch"); if (choice_row("Button layout", nullptr, {{"switch", "Switch"}, {"xbox", "Labels"}}, v, w)) C.set(key("layout"), v); focus_here(); }
    { size_t n = pad_map_of(g.tid).size(); link_row("Change buttons", n ? std::to_string(n) + (n == 1 ? " button changed" : " buttons changed") + " for this game" : "Give any button another job, for this game only", w, [] { go(Screen::Buttons); g_focus_first = true; }); }
    { std::string sys = system_lang_code(), sysname = "English (US)";
      for (auto &l : GAME_LANGUAGES) if (l.first == sys) sysname = l.second;
      std::vector<std::pair<std::string, std::string>> opts = {{"", "System (" + sysname + ")"}};
      for (auto &l : GAME_LANGUAGES) opts.push_back(l);
      std::string v = gv("language", "");
      if (choice_row("Game language", "The language the game is told the console uses. A game without it picks one of its own", opts, v, w)) C.set(key("language"), v); }
    { std::string v = gv("upscaler", "sgsr");
      if (choice_row("Upscaler", "How the picture is scaled up to the screen (and what replaces a game's own upscaler)", {{"sgsr", "SGSR 1"}, {"fsr", "FSR 1"}, {"bilinear", "Bilinear"}, {"nearest", "Nearest"}, {"native", "Game's own"}}, v, w)) C.set(key("upscaler"), v); }
    if (gv("upscaler", "sgsr") == "fsr") { std::string v = gv("upscaler_sharp", "0.25");
      if (choice_row("FSR sharpness", nullptr, {{"-1", "Off"}, {"1", "Softer"}, {"0.5", "Soft"}, {"0.25", "Default"}, {"0", "Max"}}, v, w)) C.set(key("upscaler_sharp"), v); }
    if (!aw_mode(g)) { std::string v = gv("smooth", "off");
      if (choice_row("Smooth motion", "Makes extra frames between the game's own: a 30 fps game moves like 60. Needs a steady game and some GPU power to spare; fast scenes can show small smears, and buttons answer slightly later. Also in the in-game menu", {{"off", "Off"}, {"2", "2x frames"}, {"3", "3x frames"}, {"4", "4x frames"}}, v, w)) C.set(key("smooth"), v); }
    { std::string v = gv("console_mode", "auto"); if (choice_row("Console mode", "Docked games render at a higher resolution; handheld runs lighter", {{"auto", "Game default"}, {"handheld", "Handheld"}, {"docked", "Docked"}}, v, w)) C.set(key("console_mode"), v); }
    if (!aw_mode(g)) { const FpsCaps &fc = fps_caps(g.tid);
      if (!fc.choices.empty()) {
          std::string dn = fc.dflt; for (auto &c : fc.choices) if (c.first == fc.dflt) dn = c.second;
          std::vector<std::pair<std::string, std::string>> opts = {{"", "Default (" + dn + ")"}}; for (auto &c : fc.choices) opts.push_back(c);
          std::string v = fps_choice(g.tid);
          if (choice_row("Frame rate cap", fc.list == "limit" ? "Also in Start + Select; Game owned: next start" : "Also in the in-game menu (Start + Select)", opts, v, w))
              fps_choice_set(g.tid, v);
      } }
    if (aw_mode(g)) if (auto rs = aw_resolutions(g.tid); !rs.empty()) {
        std::vector<std::pair<std::string, std::string>> o = {{"", "Auto"}};
        for (auto &r : rs) o.push_back({r.size, r.size});
        std::string v = gv("graphics_scale", ""), low = rs[0].size; unsigned lw = rs[0].w; for (auto &r : rs) if (r.w < lw) { lw = r.w; low = r.size; }
        if (choice_row("Game resolution", ("The size the game draws its scenes at (sets the console mode too). " + low + " is the fastest; Auto follows Console mode").c_str(), o, v, w)) C.set(key("graphics_scale"), v); }
    { std::string v = gv("crt", "0");
      if (choice_row("CRT filter", "An old TV's scanlines, a handheld's dots or an LCD's stripes over the picture", {{"0", "Off"}, {"1", "Scanlines"}, {"2", "CRT"}, {"3", "Curved CRT"}, {"4", "Dot matrix"}, {"5", "LCD3x"}}, v, w)) C.set(key("crt"), v); }
    { std::string v = power_of(g.tid); if (choice_row("Power", POWER_TEXT, {{"full", "Full power"}, {"balanced", "Balanced"}, {"saver", "Battery saver"}}, v, w)) power_set(g.tid + ".", v); }
    { std::string lab = companion_label(g); bool own = lab.empty() && own_companion(g.tid);
      std::string d = own ? own_companion(g.tid) + std::string(g.tid == "0400380020056000" ? ": where to go next, how to beat the Salmonids, what to build and where everything is, on the Thor's bottom screen" : ": mission briefings, the Lylat map, medals, challenges and records, on the Thor's bottom screen") : lab.empty() ? (C.on("bottom_stats", true) ? "No companion yet (import one below): the bottom screen shows the stats page" : "No companion package for this game yet (import one below)") : lab + ", on the Thor's bottom screen";
      if (toggle_row("Bottom screen companion", d.c_str(), gv("bottom_screen", "1") == "1", w)) C.set(key("bottom_screen"), gv("bottom_screen", "1") == "1" ? "0" : "1");
      if (!own && gv("bottom_screen", "1") == "1" && toggle_row("Fast companion", "Reads the game's memory directly: a smooth bottom screen. Turn off if the game crashes only with it on", gv("companion_fast", "1") == "1", w)) C.set(key("companion_fast"), gv("companion_fast", "1") == "1" ? "0" : "1");
      // a companion made for another update of the game: off unless turned on (core.cpp play_start, PNL_COMPANION_ANY_BUILD)
      const char *wdef = lab.find("(made for another update") != std::string::npos ? "0" : "1";
      if (!own && gv("bottom_screen", "1") == "1" && toggle_row("Companion can change the game", wdef[0] == '0' ? "This companion was made for another update of the game: what it writes may land in the wrong place. Off unless you turn it on" : "Lets the companion write into the game (some hide the game's HUD). Turn off if a game crashes only with the companion on", gv("companion_writes", wdef) == "1", w)) C.set(key("companion_writes"), gv("companion_writes", wdef) == "1" ? "0" : "1");
      std::string tid = g.tid;
      link_row("Import a companion package", "An Eden Duo .dsmod.zip (Android-only ones are converted). Tip: a .dsmod.zip put in your games folder imports itself", w, [tid] {
          browse("Choose a .dsmod.zip", home() + "/Downloads", false, {".zip"}, [tid](const std::string &p) {
              std::string why; std::string got = companion_import(p, why);
              if (got.empty()) message("Not imported", why);
              else if (got != tid) message("Imported for another game", "That package is for title " + got + ", not this game. It is kept and used when you play that game.");
              else { Game gg; C.set(tid + ".companion_pick", "");   // a new import: automatic again, so the import is used when it fits
                     std::string lab = find_game(tid, gg) ? companion_label(gg) : "It";
                     message("Companion imported", lab + " is used on the bottom screen from the next time you play."); } }); });
      link_row("Companion versions", "Newer ones, and earlier ones if a new one gives trouble", w, [tid] { companions_open(tid); });
      { auto cs = companion_choices(g);
        if (cs.size() > 1) {
            std::vector<std::pair<std::string, std::string>> opts = {{"", "Automatic"}};
            for (auto &c : cs) opts.push_back({c.key, c.name + (c.key == "imported" ? " (imported)" : c.key == "got" ? " (downloaded " + c.version + ")" : "") + (c.fits ? "" : " (other update)")});
            std::string v = gv("companion_pick", "");
            if (choice_row("Companion package", "This game has more than one. Automatic: your imported one, else the one made for your update", opts, v, w)) C.set(key("companion_pick"), v);
        } } }
    { std::string tid = g.tid; bool fits = !amiibo_fitting(tid).empty();
      link_row("amiibo", std::string(amiibo_on(tid) ? "On" : "Off") + (fits ? " · this game uses amiibo" : "") + " · your amiibo and the stand", w, [tid] { g_amiibo_tid = tid; go(Screen::Amiibo); g_focus_first = true; }); }
    if (toggle_row("Background shader builds", nullptr, pso_async_on(g.tid), w)) C.set(key("pso_async"), pso_async_on(g.tid) ? "0" : "1");
    if (toggle_row("Make missing shaders while playing", "Parts that draw black or invisible are translated in the background and appear a few seconds later, without a rebuild", gv("live_shaders", "1") == "1", w)) C.set(key("live_shaders"), gv("live_shaders", "1") == "1" ? "0" : "1");
    if (!aw_mode(g) && !g.pack_dir.empty()) {
        bool on = gv("fps_patch", "0") == "1"; const bool busy = g_fpsp.state == 1;
        if (toggle_row("60 fps patch", busy ? "Looking for the patch for your version of this game..." : "Runs a 30 fps game at 60, with a patch from FPSLocker's collection made for your exact version. No new build; needs the internet once", on || busy, w) && !busy) {
            if (on) C.set(key("fps_patch"), "0"); else fps_patch_on(g);
        }
    }
    if (toggle_row("Profile frame rate", "On: the game's profile sets its frame rate as on Android (60 fps unlocks, frame limits). Off: the game's own rate", gv("profile_fps", "1") == "1", w)) C.set(key("profile_fps"), gv("profile_fps", "1") == "1" ? "0" : "1");
    if (aw_mode(g) || gv("profile_fps", "1") != "1" || fps_caps(g.tid).list != "limit") { std::string v = gv("fps_cap", "0");
      if (choice_row("Frame rate limit", fps_limit_of(g) ? "For a game the handheld cannot hold at 60: a steady 30 or 40 feels better than a rate that jumps, and runs cooler. Also in the in-game menu" : "For a game the handheld cannot hold at 60: a steady 30 or 40 feels better than a rate that jumps. If this game then plays in slow motion, choose Auto again. Also in the in-game menu", {{"0", "Auto"}, {"30", "30"}, {"40", "40"}, {"45", "45"}, {"60", "60"}}, v, w)) C.set(key("fps_cap"), v); }
    if (toggle_row("RAM saver", aw_mode(g) ? "Uses much less memory; textures are a little softer. For a game that is closed because the memory ran out" : "Keeps big texture pools in a file instead of memory (for the largest games)", gv("ram_saver", "0") == "1", w)) C.set(key("ram_saver"), gv("ram_saver", "0") == "1" ? "0" : "1");
    if (!aw_mode(g)) { std::string d = guest_uncached_default(g.tid);
      if (toggle_row("Uncached GPU memory", "Try it if the game shows torn models, garbled text or crashes. Off is faster", gv("guest_uncached", d.c_str()) == "1", w))
          C.set(key("guest_uncached"), gv("guest_uncached", d.c_str()) == "1" ? "0" : "1"); }
    if (toggle_row("Large audio chunks", "Try it if the game's sound breaks up", gv("audio_large_chunks", "0") == "1", w))
        C.set(key("audio_large_chunks"), gv("audio_large_chunks", "0") == "1" ? "0" : "1");
    { std::string cap = latest_capture(g.tid);   // a debug capture saved from the in-game menu (PNL_CAPTURE_MENU=1): replayed here, pictures of each drawing step beside it
      if (!cap.empty()) { Game gg = g; link_row("Replay the debug capture", basename_of(cap) + " · writes a picture of each drawing step", w, [gg, cap] {
          std::string log, err; pid_t pid = play_start(gg, log, err, cap);
          if (pid < 0) message("The replay could not start", err);
          else message("Replaying the capture", "This takes a few minutes. When the game's log in the logs folder ends with \"replay ended\", send that log and the folder " + basename_of(cap) + ".out (zip it) from the captures folder."); }); } }
    if (toggle_row("Finish each frame first", "As on the Switch: a frame is fully drawn before the game reuses its memory. Prevents broken models and textures. Turn off only if this game got slower", gv("acquire_strict", strict_default(g.tid)) == "1", w)) C.set(key("acquire_strict"), gv("acquire_strict", strict_default(g.tid)) == "1" ? "0" : "1");
    if (toggle_row("Fix broken models", "For models that burst into spikes and scrambled textures: turns on every fix found so far. The game may run slower and needs more memory", gv("safe_gfx", "0") == "1", w)) C.set(key("safe_gfx"), gv("safe_gfx", "0") == "1" ? "0" : "1");
    if (toggle_row("Android's way", "Runs the game with Peanuts Native's Android settings instead of this port's Linux fixes (for comparing)", gv("android_way", "0") == "1", w)) C.set(key("android_way"), gv("android_way", "0") == "1" ? "0" : "1");
    if (toggle_row("Motion controls", nullptr, gv("gyro", "1") == "1", w)) C.set(key("gyro"), gv("gyro", "1") == "1" ? "0" : "1");
    if (toggle_row("Rumble", nullptr, gv("rumble", "1") == "1", w)) C.set(key("rumble"), gv("rumble", "1") == "1" ? "0" : "1");
    { std::string v = gv("display", "0"); if (choice_row("Screen", nullptr, {{"0", "First"}, {"1", "Second"}}, v, w)) C.set(key("display"), v); }
    if (toggle_row("Play in a window", nullptr, gv("windowed", "0") == "1", w)) C.set(key("windowed"), gv("windowed", "0") == "1" ? "0" : "1");
    // Online play on Rustendo (rustendo.cpp): by itself for each game its servers run
    { section("Online play (Rustendo)");
      std::string t; RustendoState os = rustendo_state(g, &t);
      if (os == RustendoState::On || os == RustendoState::Off) {
          if (toggle_row("Play online", (t + ". Everyone you meet needs the same game, so turn it off while you use mods that change how it plays").c_str(), os == RustendoState::On, w)) C.set(key("rustendo"), os == RustendoState::On ? "0" : "1");
      } else detail_row(os == RustendoState::No ? "Online doesn't work yet" : "Online", os == RustendoState::No && !aw_mode(g) ? "Rustendo's servers do not run this game. This is checked every few hours, and online turns on by itself when they add it" : t, w);
    }
    // Peanuts Local: the game's own local wireless play with other devices on the same Wi-Fi (core.cpp play_start writes the start lines)
    { section("Local play and online rooms");
      std::string v = gv("local_play", "off");
      if (choice_row("Local play", "Play the game's local wireless mode (Mario Kart 8 Deluxe: Wireless Play) with other devices running Peanuts Native, on the same Wi-Fi or over the internet. Every device needs the same game version and the same mods",
                     {{"off", "Off"}, {"host", "Host"}, {"join", "Join"}}, v, w)) C.set(key("local_play"), v);
      std::string reach = gv("local_reach", "wifi");
      if (v == "host" && choice_row("Who can join", "Online: also friends anywhere, with a code you give them. Your device opens one port on your router while the game runs. The code holds your internet address, so give it only to people you trust. The game's traffic is encrypted",
                                    {{"wifi", "This Wi-Fi"}, {"online", "Online"}}, reach, w)) C.set(key("local_reach"), reach);
      if (v == "host" && reach == "online") {
          if (g_onl_state == 0) online_check_async();
          OnlineRoom o; { std::lock_guard<std::mutex> l(g_onl_mu); o = g_onl; }
          if (g_onl_state != 2) detail_row("Your online code", "Asking your router...", w);
          else {
              detail_row("Your online code", o.ok ? o.code : std::string("None yet"), w);
              detail_row("Connection", o.note, w);
              if (o.ok) { std::string code = o.code; link_row("Copy the code", "To paste it in a message", w, [code] { ImGui::SetClipboardText(code.c_str()); message("Copied", "Send the code to your friends. They choose Join in this game's settings and paste it."); }); }
              link_row("Check again", "Asks your router once more", w, [] { online_check_async(); });
              if (o.ok) link_row("Make a new code", "The old code stops working", w, [] { confirm("Make a new code?", "Friends who have the old code need the new one to join.", "New code", [] { online_secret(true); online_check_async(); }); });
          }
          static char ab[32]; static bool abi = false; if (!abi) { abi = true; snprintf(ab, sizeof ab, "%s", C.get("online_address").c_str()); }
          if (*ab || (g_onl_state == 2 && !o.router)) {
              ImGui::PushFont(F_REG, px(26)); ImGui::SetNextItemWidth(w);
              if (ImGui::InputTextWithHint("##onladdr", "Only if you opened port 47600 (TCP and UDP) yourself: your internet address", ab, sizeof ab)) C.set("online_address", ab);
              if (ImGui::IsItemDeactivatedAfterEdit()) online_check_async();
              ImGui::PopFont();
          }
          detail_row("How to host", "Start the game and create a room in its local play (Mario Kart 8 Deluxe: Wireless Play, then Create Room). Friends join while your game runs; Start + Select > Online room shows the code again", w);
      } else if (v == "host") {
          auto ips = local_lan_ipv4s();
          if (ips.empty()) detail_row("Your room code", "Not on a Wi-Fi network: connect to the same Wi-Fi as the others (or a phone's hotspot) first", w);
          else { uint32_t ip = ips[0]; char a[32]; snprintf(a, sizeof a, "%u.%u.%u.%u", ip >> 24, ip >> 16 & 255, ip >> 8 & 255, ip & 255);
                 detail_row("Your room code", local_room_code(ip, 47600) + "   (address " + a + ")", w);
                 detail_row("How to host", "Tell the others this code, start the game, and create a room in its local play (Mario Kart 8 Deluxe: Wireless Play, then Create Room). Keep playing while they join: when your game stops, the room closes. In game, Start + Select > Local play also shows your code and joins a room by its code", w); }
      } else if (v == "join") {
          static char jb[64]; static std::string jfor;
          if (jfor != g.tid) { snprintf(jb, sizeof jb, "%s", gv("local_join", "").c_str()); jfor = g.tid; }
          ImGui::PushFont(F_REG, px(26)); ImGui::SetNextItemWidth(w);
          if (ImGui::InputTextWithHint("##localjoin", "The host's room code or online code", jb, sizeof jb)) C.set(key("local_join"), jb);
          ImGui::PopFont();
          std::string err = local_join_error(jb), h; int pt = 0;
          if (!err.empty()) detail_row("Join", err, w);
          else if (std::string k; online_join_parse(jb, h, pt, k)) detail_row("Join online", "The code is complete. When the host's room is open, start the game, open its local play and pick the room (Mario Kart 8 Deluxe: Wireless Play)", w);
          else if (local_join_parse(jb, h, pt)) detail_row("Join", "The host at " + h + (pt == 47600 ? std::string() : ":" + std::to_string(pt)) + ". Start the game, open its local play and pick the host's room (Mario Kart 8 Deluxe: Wireless Play)", w);
      } }
    // saves: from and to Eden (and its relatives), as a .zip, and the backups made before each import
    { section(players().size() > 1 ? ("Saves: " + player_now().label() + "'s").c_str() : "Saves");
      std::string tid = g.tid, name = g.name;
      static std::string s_tid, s_who; std::string who = player_now().id; static std::vector<EmuSave> s_emu; static std::vector<std::pair<std::string, std::string>> s_bk; static int s_gen = -1; static int s_dirty = 0;
      if (s_tid != tid || s_who != who || s_gen != s_dirty) { s_tid = tid; s_who = who; s_gen = s_dirty; s_emu = saves_from_emus(tid); s_bk = save_backups(tid); }
      bool have = save_exists(tid);
      const EmuSave *emain = nullptr, *edev = nullptr;
      for (auto &e : s_emu) { if (e.kind == "main" && !emain) emain = &e; }
      if (emain) for (auto &e : s_emu) if (e.kind == "device" && e.emu == emain->emu && !edev) edev = &e;
      auto when = [](long long t) { char b[64]; time_t tt = (time_t)t; strftime(b, sizeof b, "%Y-%m-%d %H:%M", localtime(&tt)); return std::string(b); };
      if (emain) {
          std::string emu = emain->emu; emu[0] = (char)toupper((unsigned char)emu[0]);
          std::string src = emain->path, dev = edev ? edev->path : "";
          link_row(("Import save from " + emu).c_str(), emu + "'s save of this game, last changed " + when(emain->mtime) + (have ? ". Yours is backed up first" : ""), w, [tid, src, dev, emu] {
              confirm("Import " + emu + "'s save?", "This game's save here is replaced by " + emu + "'s (yours is backed up first, and can be restored below).", "Import", [tid, src, dev] {
                  std::string m; bool ok = save_import(tid, src, dev, m); message(ok ? "Save imported" : "Not imported", m); s_dirty++; }); });
          std::string dst = emain->path;
          if (have) link_row(("Export save to " + emu).c_str(), "Puts this save in " + emu + " (" + emu + "'s is kept beside it as a backup)", w, [tid, dst, emu] {
              confirm("Export to " + emu + "?", "Close " + emu + " first. Its save of this game is replaced by this one; the old one is kept beside it.", "Export", [tid, dst] {
                  std::string m; bool ok = save_export(tid, dst, m); message(ok ? "Save exported" : "Not exported", m); s_dirty++; }); });
      } else detail_row("Import save from Eden", "No Eden save of this game found (Eden, yuzu, citron, sudachi, suyu, torzu). Play it once in Eden, or pick a .zip or folder below", w);
      link_row("Import save from a .zip or folder", "An Eden save folder (right-click the game › Open Save Data Location), or a .zip exported here", w, [tid] {
          browse("Choose a save .zip or folder", home(), false, {".zip", "/"}, [tid](const std::string &p) {
              confirm("Import this save?", p + "\n\nThis game's save here is replaced (yours is backed up first).", "Import", [tid, p] {
                  std::string m; bool ok = save_import(tid, p, "", m); message(ok ? "Save imported" : "Not imported", m); s_dirty++; }); }); });
      if (have) link_row("Export save as a .zip", "To your Downloads folder. Unzip it into Eden's save folder of this game to use it there", w, [tid, name] {
          char b[32]; time_t t = time(nullptr); strftime(b, sizeof b, "%Y%m%d-%H%M%S", localtime(&t));
          std::string out = home() + "/Downloads/save-" + tid + "-" + b + ".zip";
          std::string m; bool ok = save_export(tid, out, m); message(ok ? "Save exported" : "Not exported", m); });
      for (size_t i = 0; i < s_bk.size() && i < 5; i++) {
          std::string dir = s_bk[i].first, nm = s_bk[i].second;
          link_row(("Restore backup " + std::to_string(i + 1)).c_str(), nm, w, [tid, dir, nm] {
              confirm("Restore this backup?", nm + "\n\nThe save you have now is backed up first.", "Restore", [tid, dir] {
                  std::string m; bool ok = save_import(tid, dir, "", m); message(ok ? "Backup restored" : "Not restored", m); s_dirty++; }); });
      }
    }
    // the game's version: which update the next build uses
    { auto vs = versions_available(g);
      if (!g.is_nup && vs.size() > 1) {
          section("Game version");
          std::vector<std::pair<std::string, std::string>> opts = {{"", "Automatic"}};
          for (auto v : vs) { bool sup = false; if (g.cat) for (auto &b : g.cat->builds) if (b.second == v) sup = true;
                              opts.push_back({std::to_string(v), version_label(g, v) + (sup ? "" : " (untested)")}); }
          std::string cur = gv("version_pick", "");
          std::string d = "Next build: " + version_label(g, g.version) + (g.version_supported ? "" : ". Peanuts Native has no profile row for it, so it may not start");
          if (choice_row("Update to build with", d.c_str(), opts, cur, w)) { C.set(key("version_pick"), cur); LIB.rescan(); }
      } }
    // mods: romfs (files) at every start, code (exefs) at the next build
    { section("Cheats"); int n = 0, on = 0; static std::string at; static Uint64 when = 0; static std::vector<Cheat> cs; if (at != g.tid || SDL_GetTicks() - when > 1500) { at = g.tid; when = SDL_GetTicks(); cs = cheat_list(g); }
      for (auto &c : cs) if (c.kind == 0) { n++; on += c.on; }
      link_row("Cheats", cheats_barred(g) ? "Not used while Play online is on" : n ? std::to_string(n) + " for your version, " + (on ? std::to_string(on) + " on" : std::string("all off")) : "Get them from the internet, for your exact version of the game", w, [] { go(Screen::Cheats); g_focus_first = true; }); }
    { section("Mods");
      std::string tid = g.tid;
      for (auto &m : mods_of(g.tid)) {
          std::string d = std::string(m.romfs ? "game files" : "") + (m.code ? std::string(m.romfs ? " + " : "") + "code (applied when the game is built)" : "") +
                          (m.cheats ? std::string(m.romfs || m.code ? " + " : "") + cheats_text(g, m) : "");
          if (toggle_row(m.name.c_str(), d.c_str(), m.enabled, w)) { mod_enable(tid, m.name, !m.enabled); if (m.code) LIB.refresh_builds(); }
          std::string nm = m.name;
          link_row(("Remove " + m.name).c_str(), "Deletes this mod from Peanuts Native's mods folder", w, [tid, nm] {
              confirm("Remove " + nm + "?", "The mod's files are deleted from Peanuts Native's mods folder. Your original download is not touched.", "Remove", [tid, nm] {
                  mod_remove(tid, nm); LIB.refresh_builds(); }); });
      }
      std::string gnup = mods_nup(g);
      if (!aw_mode(g) && !(g.cat && g.cat->s2)) link_row("Get mods", "Look through the mods other players made, and install one from here", w, [g] { mods_open(g); });
      link_row("Add a mod or cheats", "A mod folder, .zip, .7z or .rar (romfs / exefs / cheats / atmosphere/contents/" + g.tid + "/...), loose game files, or a cheat file (.txt). CTGP Deluxe: add the download as it is", w, [tid, gnup] {
          browse("Choose a mod folder, .zip, .7z, .rar or cheat .txt", home() + "/Downloads", false, {".zip", ".7z", ".rar", ".txt", "/"}, [tid, gnup](const std::string &p) {
              std::string why, note; std::string got = mod_import(tid, p, why, gnup, &note);
              if (got.empty()) message("Not added", why);
              else { bool code = false, only = false; for (auto &m : mods_of(tid)) if (m.name == got) { code = m.code; only = m.cheats && !m.code && !m.romfs; }
                     if (only) { message("Cheats added", "Play the game, press Start + Select and open Cheats to switch them on. They stay as you leave them."); return; }
                     message("Mod added", got + (code ? " changes the game's code, so the game needs to be built again (the game's page offers it)." : " is used from the next time you play.") + (note.empty() ? "" : "\n" + note));
                     LIB.refresh_builds(); } }); }); }
    section("Advanced: extra environment (one KEY=value per line, the host's DM_* switches)");
    static char buf[4096]; static std::string loaded_for;
    if (loaded_for != g.tid) { snprintf(buf, sizeof buf, "%s", C.get(key("env")).c_str()); loaded_for = g.tid; }
    ImGui::PushFont(F_REG, px(22));
    if (ImGui::InputTextMultiline("##env", buf, sizeof buf, ImVec2(w, px(200)))) C.set(key("env"), buf);
    ImGui::PopFont();
    if (big_button("Reset this game's settings", px(520))) {
        for (auto it = C.kv.begin(); it != C.kv.end();) { if (it->first.rfind(g.tid + ".", 0) == 0) it = C.kv.erase(it); else ++it; }
        C.save(); loaded_for.clear();
    }
    delete_rows(g, w);
    ImGui::Dummy(ImVec2(0, px(40)));
    ImGui::EndChild();
    if (back_pressed() && !ImGui::GetIO().WantTextInput) back();
    hints({{"A", "Change"}, {"B", "Back"}});
}

// ---------- players: "Who's playing?", the list and one player (issue #13) ----------
static bool g_launch_mode = false, g_launch_go = false, g_launch_end = false;   // --launch: only the question is shown
static std::string g_pl_id; static bool g_pl_new = false; static char g_pl_name[64]; static int g_pl_colour = 0;
static int g_pl_pic = 0; static Picture g_pl_photo; static Face g_pl_face; static Player g_pl_was;   // the picture while editing. 0: the one they have, 1: none, 2: g_pl_photo
static void player_pic(int what, const Picture *p = nullptr) { face_free(g_pl_face); g_pl_photo = p ? *p : Picture(); if (p) g_pl_face = face_of(*p); g_pl_pic = what; }
static void player_open(const Player *p, int n) {
    g_pl_new = !p; g_pl_id = p ? p->id : ""; g_pl_colour = p ? p->colour : player_free_colour(); g_pl_was = p ? *p : Player(); player_pic(0);
    snprintf(g_pl_name, sizeof g_pl_name, "%s", p ? p->label().c_str() : ("Player " + std::to_string(n + 1)).c_str());
    go(Screen::PlayerEdit); g_focus_first = true;
}
static float page_begin(const char *id, float top = 124) {   // a page's scrolling middle; returns its rows' width
    ImVec2 ds = ImGui::GetIO().DisplaySize; float w = std::min(ds.x - px(112), px(1240));
    ImGui::SetCursorPos(ImVec2((ds.x - w) / 2, px(top)));
    ImGui::BeginChild(id, ImVec2(w + px(48), ds.y - px(top) - px(100)), 0, ImGuiWindowFlags_NoBackground);
    return w - px(4);
}
// A player as a card: picture, name and a line under it. p null: the "add" card
static bool player_card(const Player *p, const char *under, ImVec2 size, bool mark) {
    ImGui::PushID(p ? p->id.empty() ? "/first" : p->id.c_str() : "/add");
    ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + size.x, a.y + size.y); bool pressed = nav_button("card", size);
    bool hov = lit(); ImDrawList *dl = ImGui::GetWindowDrawList();
    static std::map<ImGuiID, float> grow; float &t = grow[ImGui::GetItemID()]; t += ((hov ? 1.f : 0.f) - t) * std::min(1.f, ImGui::GetIO().DeltaTime * 14);   // eases in and out
    ImU32 col = p ? player_colour(p->colour) : C_ACCENT;
    ImU32 base = mix(C_CARD, C_CARD_HI, t); int v0 = dl->VtxBuffer.Size;
    dl->AddRectFilled(a, b, base, px(24));
    if (p) for (int i = v0; i < dl->VtxBuffer.Size; i++) {   // their colour, from the top edge down
        ImDrawVert &v = dl->VtxBuffer[i]; float k = std::clamp(1 - (v.pos.y - a.y) / size.y, 0.f, 1.f);
        v.col = (mix(base, col, k * (0.10f + 0.12f * t)) & 0x00FFFFFF) | (v.col & 0xFF000000);
    }
    dl->AddRect(a, b, C_EDGE, px(24), 0, std::max(1.f, px(1.5f)));
    if (t > 0.02f) dl->AddRect(a, b, alpha(col, t), px(24), 0, px(4));
    float r = size.y * 0.235f * (1 + 0.06f * t); ImVec2 c(a.x + size.x / 2, a.y + size.y * 0.36f);
    if (p) {
        if (mark) dl->AddCircle(c, r + px(9), alpha(col, 0.55f), 96, px(4));
        draw_player(dl, c, r, *p);
    } else {
        dl->AddCircle(c, r, mix(C_FAINT, C_ACCENT, t), 96, px(4)); float k = r * 0.38f; ImU32 pc = mix(C_DIM, C_ACCENT_SOFT, t);
        dl->AddRectFilled(ImVec2(c.x - k, c.y - px(3)), ImVec2(c.x + k, c.y + px(3)), pc, px(3)); dl->AddRectFilled(ImVec2(c.x - px(3), c.y - k), ImVec2(c.x + px(3), c.y + k), pc, px(3));
    }
    text_mid(dl, F_SEMI, 30, ImVec2(c.x, a.y + size.y * 0.69f), C_TEXT, fit_text(F_SEMI, 30, p ? p->label() : "Add a player", size.x - px(32)));
    text_mid(dl, F_REG, 21, ImVec2(c.x, a.y + size.y * 0.69f + px(44)), mark ? mix(col, IM_COL32(255, 255, 255, 255), 0.35f) : C_DIM, under);
    ImGui::PopID();
    return pressed;
}
// Cards in centred rows. n: how many; draw(i, size) draws one and returns whether it was pressed. -1: none
static int card_rows(int n, float w, float x0, const std::function<bool(int, ImVec2)> &draw) {
    const float gap = px(26); int per = n <= 5 ? n : (n + 1) / 2; int hit = -1;
    ImVec2 size(std::min(px(290), (w - gap * (per - 1)) / per), px(n <= 5 ? 340 : 312));
    for (int i = 0; i < n; i++) {
        int in_row = std::min(per, n - i / per * per), k = i % per;
        if (!k) { if (i) ImGui::SetCursorPosY(ImGui::GetCursorPosY() - ImGui::GetStyle().ItemSpacing.y + gap); }
        else ImGui::SameLine(0, 0);
        ImGui::SetCursorPosX(x0 + (w - in_row * size.x - (in_row - 1) * gap) / 2 + k * (size.x + gap));
        if (draw(i, size)) hit = i;
    }
    return hit;
}
static void screen_who() {
    ImVec2 ds = ImGui::GetIO().DisplaySize, o = ImGui::GetWindowPos(); ImDrawList *dl = ImGui::GetWindowDrawList();
    auto v = players(); Player now = player_now(); ImU32 glow = player_colour(now.colour);
    dl->AddRectFilledMultiColor(o, ImVec2(o.x + ds.x, o.y + ds.y * 0.6f), alpha(glow, 0.10f), alpha(glow, 0.10f), alpha(glow, 0), alpha(glow, 0));
    int rows = v.size() > 5 ? 2 : 1; float block = px(150) + rows * px(rows > 1 ? 338 : 340), top = std::max(px(60), (ds.y - px(88) - block) / 2 - px(10));
    text_mid(dl, F_DISP, 56, ImVec2(o.x + ds.x / 2, o.y + top), C_TEXT, "Who's playing?");
    if (!g_who_game.empty()) text_mid(dl, F_REG, 26, ImVec2(o.x + ds.x / 2, o.y + top + px(76)), C_DIM, fit_text(F_REG, 26, g_who_game, ds.x - px(200)));
    ImGui::SetCursorPos(ImVec2(0, top + px(150)));
    int hit = card_rows((int)v.size(), std::min(ds.x - px(112), px(1600)), (ds.x - std::min(ds.x - px(112), px(1600))) / 2, [&](int i, ImVec2 size) {
        bool me = v[i].id == now.id, r = player_card(&v[i], me ? "Played last" : "", size, me); if (me) focus_here(); return r; });
    if (hit >= 0) {
        player_pick(v[hit].id); back();
        if (g_launch_mode) g_launch_go = true;
        else if (g_who_then) { auto f = std::move(g_who_then); g_who_then = nullptr; f(); return; }
    } else if (back_pressed()) { if (g_launch_mode) g_launch_end = true; else { g_who_then = nullptr; back(); } }
    hints({{"A", "Play"}, {"B", g_launch_mode ? "Quit" : "Back"}});
}
static void screen_players() {
    topbar("Players");
    float w = page_begin("players"); auto v = players(); int n = (int)v.size(); Player now = player_now();
    ImGui::PushFont(F_REG, px(23)); ImGui::PushStyleColor(ImGuiCol_Text, v4(C_DIM)); ImGui::PushTextWrapPos(w);
    ImGui::TextUnformatted("Each player has saves of their own in every game. Games, settings and Miis are shared. The saves you already have belong to the first player.");
    ImGui::PopTextWrapPos(); ImGui::PopStyleColor(); ImGui::PopFont(); ImGui::Dummy(ImVec2(0, px(10)));
    bool more = n < PLAYERS_MAX;
    int hit = card_rows(n + (more ? 1 : 0), w, 0, [&](int i, ImVec2 size) {
        if (i == n) { bool r = player_card(nullptr, "Starts every game fresh", size, false); if (n == 1) focus_here(); return r; }
        bool me = n > 1 && v[i].id == now.id, r = player_card(&v[i], me ? "Playing now" : "Edit", size, me); if (n > 1 && !i) focus_here(); return r; });
    if (n > 1) {
        ImGui::Dummy(ImVec2(0, px(6)));
        bool ask = C.get("player_ask", "1") == "1";
        if (toggle_row("Ask who's playing", "Each time a game starts, from here or from Steam", ask, w)) C.set("player_ask", ask ? "0" : "1");
        std::vector<std::pair<std::string, std::string>> opt; for (auto &p : v) opt.push_back({p.id, p.label()});
        std::string cur = now.id;
        if (choice_row("Playing as", ask ? "Who the question starts on, and whose saves Game settings shows" : "Every game starts with this player's saves", opt, cur, w)) player_pick(cur);
    }
    ImGui::Dummy(ImVec2(0, px(40)));
    ImGui::EndChild();
    if (hit >= 0) player_open(hit < n ? &v[hit] : nullptr, n);
    else if (back_pressed()) back();
    hints({{"A", "Change"}, {"B", "Back"}});
}
// The player's picture: a photo, one of the console's own, or their initial
static void read_firmware(const std::string &from) {   // (again): a firmware read by an old version gave its fonts only
    C.set("firmware", from); g_job = extract_fonts_job(from); g_job_tid.clear();
    g_steam_run = [] { if (avatar_names().empty()) message("No pictures in this firmware", "The Switch's own profile pictures were not found in it. Choose a whole firmware dump (the folder or .zip with all its .nca files)."); };
    go(Screen::Build); g_focus_first = true;
}
static Picture g_cut; static SDL_Texture *g_cut_tex = nullptr; static float g_cut_x, g_cut_y, g_cut_zoom;   // the photo being placed, the middle of the view and how close
static void photo_open(const std::string &file) {
    std::string why; Picture a;
    if (!photo_load(file, a, why)) { message("This photo cannot be used", why); return; }
    g_cut = std::move(a); if (g_cut_tex) g_tex_gone.push_back(g_cut_tex);
    g_cut_tex = texture_of(g_cut); g_cut_x = g_cut.w / 2.f; g_cut_y = g_cut.h > g_cut.w ? g_cut.h * 0.42f : g_cut.h / 2.f; g_cut_zoom = 1;   // faces sit above a tall photo's middle
    go(Screen::PhotoCut); g_focus_first = true;
}
static std::string photo_start() { std::string at = C.get("photo_dir"); for (auto &d : {at, home() + "/Pictures", home() + "/Downloads"}) if (!d.empty() && is_dir(d)) return d; return home(); }
static void screen_pictures() {
    topbar("Choose a picture");
    float w = page_begin("pictures"); ImDrawList *dl = ImGui::GetWindowDrawList();
    static std::map<std::string, Face> faces; static std::vector<std::string> names; static double seen = -1; double t = ImGui::GetTime();
    if (t - seen > 0.5 || seen < 0) { for (auto &f : faces) face_free(f.second); faces.clear(); names = avatar_names(); }   // opened (again)
    seen = t;
    const int per = 7; const float gap = px(18), cell = std::floor((w - gap * (per - 1)) / per), x0 = ImGui::GetCursorPosX(); int at = 0, load = 0; const ImU32 col = player_colour(g_pl_colour);
    auto tile = [&](const char *id, const std::function<void(ImVec2, float, bool)> &draw) {
        if (at % per) ImGui::SameLine(0, 0); else if (at) ImGui::SetCursorPosY(ImGui::GetCursorPosY() - ImGui::GetStyle().ItemSpacing.y + gap);
        ImGui::SetCursorPosX(x0 + (at % per) * (cell + gap)); at++;
        ImGui::PushID(id); ImVec2 a = ImGui::GetCursorScreenPos(), b(a.x + cell, a.y + cell); bool hit = nav_button("tile", ImVec2(cell, cell)), hov = lit();
        row_bg(dl, a, b, hov, 20);
        if (ImGui::IsItemVisible()) draw(ImVec2(a.x + cell / 2, a.y + cell / 2), cell * 0.40f, hov);
        focus_here(); ImGui::PopID(); return hit;
    };
    int act = 0; std::string pick;
    if (tile("/photo", [&](ImVec2 c, float r, bool hov) {   // a picture frame with a hill and a sun
            ImU32 k = hov ? C_ACCENT_SOFT : C_DIM; float a = r * 0.62f, y = c.y - r * 0.26f; ImVec2 lo(c.x - a, y - a * 0.72f), hi(c.x + a, y + a * 0.72f);
            dl->AddRect(lo, hi, k, px(8), 0, px(4)); dl->AddCircleFilled(ImVec2(c.x - a * 0.45f, y - a * 0.24f), a * 0.15f, k, 24);
            ImVec2 pts[] = {{lo.x + px(7), hi.y - px(7)}, {c.x - a * 0.30f, y + a * 0.14f}, {c.x - a * 0.02f, y + a * 0.38f}, {c.x + a * 0.34f, y - a * 0.16f}, {hi.x - px(7), y + a * 0.34f}, {hi.x - px(7), hi.y - px(7)}};
            dl->AddConcavePolyFilled(pts, 6, k); text_mid(dl, F_SEMI, 22, ImVec2(c.x, c.y + r * 0.56f), C_TEXT, "Your photo"); })) act = 1;
    if (tile("/initial", [&](ImVec2 c, float r, bool) { draw_player(dl, c, r, player_clean(g_pl_name), g_pl_colour, nullptr); })) act = 2;
    if (names.empty()) {
        ImGui::Dummy(ImVec2(0, px(6)));
        std::string fw = C.get("firmware"); bool have = !fw.empty() && access(fw.c_str(), R_OK) == 0;
        link_row("Get the Switch's own pictures", have ? "Reads them from the firmware you added: " + basename_of(fw) : "From your Switch's firmware (a folder or .zip)", w, [have, fw] {
            if (have) read_firmware(fw); else browse("Choose your firmware folder or .zip", home(), false, {".zip", "/"}, [](const std::string &p) { read_firmware(p); }); });
    }
    for (auto &n : names) if (tile(n.c_str(), [&](ImVec2 c, float r, bool) {
            auto it = faces.find(n);
            if (it == faces.end() && load < 6) { load++; Picture a; it = faces.emplace(n, avatar_load(n, a) ? face_of(a) : Face()).first; }   // a few a frame, as they scroll into view
            dl->AddCircleFilled(c, r, col, 64); if (it != faces.end() && it->second.big) draw_player(dl, c, r, "", g_pl_colour, &it->second); })) { act = 3; pick = n; }
    ImGui::Dummy(ImVec2(0, px(40)));
    ImGui::EndChild();
    if (act == 1) browse("Choose a photo", photo_start(), false, {".jpg", ".jpeg", ".png", ".bmp", ".gif"}, [](const std::string &p) { C.set("photo_dir", dirname_of(p)); photo_open(p); });
    else if (act == 2) { player_pic(1); back(); }
    else if (act == 3) { Picture a; if (avatar_load(pick, a)) { player_pic(2, &a); back(); } else message("This picture cannot be read", "Add your firmware again in Settings, then try once more."); }
    else if (back_pressed()) back();
    hints({{"A", "Choose"}, {"B", "Back"}});
}
static void screen_photo_cut() {   // no list here: the controller moves the photo itself
    topbar("Place your photo");
    ImGuiIO &io = ImGui::GetIO(); ImVec2 ds = io.DisplaySize, o = ImGui::GetWindowPos(); ImDrawList *dl = ImGui::GetWindowDrawList();
    ImVec2 a(o.x + px(56), o.y + px(124)), b(o.x + ds.x - px(56), o.y + ds.y - px(112)), c((a.x + b.x) / 2, (a.y + b.y) / 2); float r = std::min((b.y - a.y) / 2 - px(36), px(400));
    float minside = (float)std::min(g_cut.w, g_cut.h); auto side = [&] { return minside / g_cut_zoom; };
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    ImGui::SetCursorScreenPos(a); ImGui::SetNextItemAllowOverlap(); ImGui::InvisibleButton("photo", ImVec2(b.x - a.x, b.y - a.y));
    float dx = 0, dy = 0, dz = 0, dt = std::min(io.DeltaTime, 0.05f); auto down = [](ImGuiKey k) { return ImGui::GetKeyData(k)->AnalogValue > 0 || ImGui::IsKeyDown(k) ? std::max(ImGui::GetKeyData(k)->AnalogValue, ImGui::IsKeyDown(k) ? 0.35f : 0.f) : 0.f; };
    if (!g_message_open) {
        dx = std::max({down(ImGuiKey_GamepadDpadRight), down(ImGuiKey_GamepadLStickRight), down(ImGuiKey_GamepadRStickRight), down(ImGuiKey_RightArrow)}) - std::max({down(ImGuiKey_GamepadDpadLeft), down(ImGuiKey_GamepadLStickLeft), down(ImGuiKey_GamepadRStickLeft), down(ImGuiKey_LeftArrow)});
        dy = std::max({down(ImGuiKey_GamepadDpadDown), down(ImGuiKey_GamepadLStickDown), down(ImGuiKey_GamepadRStickDown), down(ImGuiKey_DownArrow)}) - std::max({down(ImGuiKey_GamepadDpadUp), down(ImGuiKey_GamepadLStickUp), down(ImGuiKey_GamepadRStickUp), down(ImGuiKey_UpArrow)});
        dz = std::max({down(ImGuiKey_GamepadR1), down(ImGuiKey_GamepadR2), down(ImGuiKey_PageUp)}) - std::max({down(ImGuiKey_GamepadL1), down(ImGuiKey_GamepadL2), down(ImGuiKey_PageDown)});
    }
    g_cut_x += dx * dt * side() * 0.7f; g_cut_y += dy * dt * side() * 0.7f; g_cut_zoom *= std::exp(dz * dt * 1.6f);
    if (ImGui::IsItemActive()) { g_cut_x -= io.MouseDelta.x * side() / (2 * r); g_cut_y -= io.MouseDelta.y * side() / (2 * r); }
    if (ImGui::IsItemHovered() && io.MouseWheel) g_cut_zoom *= std::exp(io.MouseWheel * 0.12f);
    auto keep = [&] { g_cut_zoom = std::clamp(g_cut_zoom, 1.f, 8.f); float sd = side(); g_cut_x = std::clamp(g_cut_x, sd / 2, g_cut.w - sd / 2); g_cut_y = std::clamp(g_cut_y, sd / 2, g_cut.h - sd / 2); };
    keep();
    // the whole photo, dark, and over it the part that is taken, in its disc on the player's colour
    { float sd = side(), k = 2 * r / sd; ImVec2 p0(c.x - g_cut_x * k, c.y - g_cut_y * k), p1(p0.x + g_cut.w * k, p0.y + g_cut.h * k); ImTextureID t = (ImTextureID)(intptr_t)g_cut_tex;
      dl->AddRectFilled(a, b, C_PANEL, px(24)); dl->PushClipRect(a, b, true); if (g_cut_tex) dl->AddImage(t, p0, p1, ImVec2(0, 0), ImVec2(1, 1), IM_COL32(255, 255, 255, 70)); dl->PopClipRect();
      dl->AddRect(ImVec2(a.x - px(12), a.y - px(12)), ImVec2(b.x + px(12), b.y + px(12)), C_BG, px(34), 0, px(24));
      dl->AddCircleFilled(c, r, player_colour(g_pl_colour), 128);
      if (g_cut_tex) dl->AddImageRounded(t, ImVec2(c.x - r, c.y - r), ImVec2(c.x + r, c.y + r), ImVec2((g_cut_x - sd / 2) / g_cut.w, (g_cut_y - sd / 2) / g_cut.h), ImVec2((g_cut_x + sd / 2) / g_cut.w, (g_cut_y + sd / 2) / g_cut.h), IM_COL32_WHITE, r);
      dl->AddCircle(c, r + px(4), IM_COL32(255, 255, 255, 230), 128, px(5)); }
    float bs = px(76), by = c.y - bs / 2;   // for touch
    ImGui::PushFont(F_DISP, px(38)); ImGui::PushStyleColor(ImGuiCol_Button, v4(alpha(C_CARD_HI, 0.92f)));
    ImGui::SetCursorScreenPos(ImVec2(c.x - r - px(60) - bs, by)); if (ImGui::Button("\u2212##out", ImVec2(bs, bs))) g_cut_zoom /= 1.2f;
    ImGui::SetCursorScreenPos(ImVec2(c.x + r + px(60), by)); if (ImGui::Button("+##in", ImVec2(bs, bs))) g_cut_zoom *= 1.2f;
    ImGui::PopStyleColor(); ImGui::PopFont();
    ImGui::SetCursorScreenPos(ImVec2(b.x - px(36 + 260), b.y - px(36 + 68))); bool use = big_button("Use photo", px(260), true);
    ImGui::PopItemFlag();
    keep(); float sd = side();
    if (use || pad_pressed(ImGuiKey_GamepadFaceDown) || pad_pressed(ImGuiKey_Enter)) { Picture q = picture_cut(g_cut, g_cut_x - sd / 2, g_cut_y - sd / 2, sd, PICTURE_SIZE); player_pic(2, &q); back(); back(); }
    else if (back_pressed()) back();
    hints({{"A", "Use photo"}, {"L", "Smaller"}, {"R", "Larger"}, {"B", "Back"}});
}
static void screen_player_edit() {
    topbar(g_pl_new ? "New player" : "Edit player");
    float w = page_begin("player", 150);
    ImDrawList *dl = ImGui::GetWindowDrawList(); ImVec2 p = ImGui::GetCursorScreenPos(); const float side = px(400), h = px(520);
    dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), C_CARD, px(24));
    ImU32 col = player_colour(g_pl_colour); std::string shown = player_clean(g_pl_name);
    dl->AddRectFilled(p, ImVec2(p.x + side, p.y + h), alpha(col, 0.12f), px(24), ImDrawFlags_RoundCornersLeft);
    ImVec2 c(p.x + side / 2, p.y + px(190)); dl->AddCircle(c, px(134), alpha(col, 0.45f), 96, px(4)); draw_player(dl, c, px(120), shown, g_pl_colour, g_pl_pic == 2 ? &g_pl_face : g_pl_pic == 0 ? player_face(g_pl_was) : nullptr);
    text_mid(dl, F_SEMI, 34, ImVec2(c.x, p.y + px(342)), C_TEXT, fit_text(F_SEMI, 34, shown.empty() ? "?" : shown, side - px(40)));
    float x = side + px(44), iw = w - x - px(44); ImVec2 at = ImGui::GetCursorPos();
    auto head = [&](const char *t) { ImGui::SetCursorPosX(at.x + x); ImGui::PushFont(F_SEMI, px(22)); ImGui::TextColored(v4(C_ACCENT_SOFT), "%s", t); ImGui::PopFont(); ImGui::SetCursorPosX(at.x + x); };
    ImGui::SetCursorPos(ImVec2(at.x + px(40), at.y + h - px(68 + 40)));
    ImGui::PushStyleColor(ImGuiCol_Button, v4(alpha(col, 0.28f))); ImGui::PushStyleColor(ImGuiCol_ButtonHovered, v4(alpha(col, 0.42f)));
    if (big_button("Change picture", side - px(80))) { go(Screen::Pictures); g_focus_first = true; }
    ImGui::PopStyleColor(2);
    ImGui::SetCursorPos(ImVec2(at.x, at.y + px(40)));
    head("Name");
    ImGui::PushStyleColor(ImGuiCol_FrameBg, v4(C_BG)); ImGui::PushFont(F_REG, px(28)); ImGui::SetNextItemWidth(iw); ImGui::InputTextWithHint("##plname", "Name", g_pl_name, sizeof g_pl_name); ImGui::PopFont(); ImGui::PopStyleColor();
    ImGui::SetCursorPosX(at.x + x); ImGui::PushFont(F_REG, px(20)); ImGui::PushStyleColor(ImGuiCol_Text, v4(C_DIM)); ImGui::PushTextWrapPos(at.x + x + iw);
    ImGui::TextUnformatted("Shown in games that greet the console's user. In Game Mode, Steam + X opens the keyboard.");
    ImGui::PopTextWrapPos(); ImGui::PopStyleColor(); ImGui::PopFont(); ImGui::Dummy(ImVec2(0, px(8)));
    head("Colour");
    float cell = std::min(px(76), iw / PLAYERS_MAX);
    for (int i = 0; i < PLAYERS_MAX; i++) {
        if (i) ImGui::SameLine(0, 0);
        ImGui::PushID(i); ImVec2 q = ImGui::GetCursorScreenPos(); if (nav_button("colour", ImVec2(cell, cell))) g_pl_colour = i;
        bool hov = lit(); ImVec2 m(q.x + cell / 2, q.y + cell / 2); float r = cell * 0.31f;
        dl->AddCircleFilled(m, r, player_colour(i), 48);
        if (i == g_pl_colour) { dl->AddLine(ImVec2(m.x - r * 0.42f, m.y + r * 0.02f), ImVec2(m.x - r * 0.1f, m.y + r * 0.36f), IM_COL32_WHITE, px(4)); dl->AddLine(ImVec2(m.x - r * 0.1f, m.y + r * 0.36f), ImVec2(m.x + r * 0.46f, m.y - r * 0.34f), IM_COL32_WHITE, px(4)); }
        if (hov) dl->AddCircle(m, r + px(7), C_TEXT, 48, px(3));
        ImGui::PopID();
    }
    ImGui::SetCursorPos(ImVec2(at.x + x, at.y + h - px(68 + 40)));
    float bw = (iw - px(16)) / 2; bool leave = false;
    if (big_button(g_pl_new ? "Add player" : "Save", bw, true)) {
        std::string why; leave = g_pl_new ? player_add(g_pl_name, why, g_pl_colour) : player_edit(g_pl_id, g_pl_name, g_pl_colour, why);
        if (!leave) message("Not saved", why);
        else if (g_pl_pic) {
            std::string id = g_pl_new ? players().back().id : g_pl_id, f = g_pl_pic == 2 ? picture_keep(g_pl_photo) : "";
            if ((g_pl_pic == 2 && f.empty()) || !player_picture(id, f)) { picture_drop(f); message("The picture was not saved", "It could not be written to " + P.data + "."); }
        }
    }
    focus_here();
    if (!g_pl_new && !g_pl_id.empty()) {
        ImGui::SameLine(0, px(16));
        ImGui::PushStyleColor(ImGuiCol_Button, v4(C_CARD_HI)); bool rem = big_button("Remove", bw); ImGui::PopStyleColor();
        if (rem) {
            std::string id = g_pl_id, nm; for (auto &q : players()) if (q.id == id) nm = q.label();
            confirm("Remove " + nm + "?", "Their saves are not deleted: they are moved to a folder of their own, and the next page says where.", "Remove", [id, nm] {
                std::string kept; bool ok = player_remove(id, kept); if (ok) back();
                message(ok ? nm + " was removed" : "Not removed", !ok ? "The player's folder could not be moved." : kept.empty() ? "There were no saves." : "Their saves are in:\n\n" + kept); });
        }
    }
    ImGui::SetCursorPos(ImVec2(at.x, at.y + h)); ImGui::Dummy(ImVec2(1, px(10)));
    ImGui::EndChild();
    if (leave || (back_pressed() && !ImGui::GetIO().WantTextInput)) back();
    hints({{"A", "Choose"}, {"B", "Back"}});
}

// ---------- the message box ----------
static void draw_message() {
    if (!g_message_open) return;
    ImGui::OpenPopup("msg");
    ImVec2 ds = ImGui::GetIO().DisplaySize; float w = std::min(ds.x - px(160), px(1100));
    ImGui::SetNextWindowSize(ImVec2(w, 0)); ImGui::SetNextWindowPos(ImVec2(ds.x / 2, ds.y / 2), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
    if (ImGui::BeginPopupModal("msg", nullptr, ImGuiWindowFlags_NoTitleBar | ImGuiWindowFlags_NoResize | ImGuiWindowFlags_NoMove)) {
        { ImDrawList *dl = ImGui::GetWindowDrawList(); ImVec2 a = ImGui::GetWindowPos(), b(a.x + ImGui::GetWindowWidth(), a.y + ImGui::GetWindowHeight()); const float rd = ImGui::GetStyle().WindowRounding;
          dl->PushClipRect(ImVec2(0, 0), ds, false); glow(dl, a, b, rd, C_ACCENT, px(60), 0.16f); ring(dl, a, b, rd, px(2), 0.8f); dl->PopClipRect(); }
        ImGui::PushFont(F_DISP, px(36)); ImGui::TextWrapped("%s", g_message_title.c_str()); ImGui::PopFont();
        ImGui::Dummy(ImVec2(0, px(6)));
        ImGui::PushFont(F_REG, px(23)); ImGui::PushStyleColor(ImGuiCol_Text, v4(C_DIM));
        ImGui::BeginChild("msgtext", ImVec2(0, std::min(px(520), text_size(F_REG, 23, g_message.c_str(), w - px(60)).y + px(20))), 0, ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoNavFocus);
        ImGui::TextWrapped("%s", g_message.c_str()); ImGui::EndChild();
        ImGui::PopStyleColor(); ImGui::PopFont();
        ImGui::Dummy(ImVec2(0, px(10)));
        if (g_confirm) {
            if (big_button(g_confirm_label.c_str(), px(460), true)) { auto f = g_confirm; g_confirm = nullptr; g_message_open = false; ImGui::CloseCurrentPopup(); f(); }
            ImGui::SameLine();
            if (big_button("Cancel", px(220)) || (!ImGui::IsWindowAppearing() && back_pressed())) { g_confirm = nullptr; g_message_open = false; ImGui::CloseCurrentPopup(); }
        } else if (big_button("OK", px(220), true) || back_pressed()) { g_message_open = false; ImGui::CloseCurrentPopup(); }
        if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere(-1);
        ImGui::EndPopup();
    }
}

// ---------- Build several games ----------
static void screen_queue() {
    topbar("Build several games"); float w = page_begin("queue"); if (const char *sy = getenv("PNL_DEMO_SCROLL")) ImGui::SetScrollY(px((float)atof(sy)));
    if (g_queue_on) {
        if (big_button("Show the build", px(400), true, g_job && g_job->running)) { go(Screen::Build); g_focus_first = true; } focus_here();
        ImGui::SameLine(); if (big_button("Stop all builds", px(400))) confirm("Stop all builds?", "The build that is running stops, and the games still in line are not built. Games that are ready stay ready.", "Stop", [] { auto j = g_queue_job; queue_stop(); if (j && j->running) j->cancel(); });
        ImGui::Dummy(ImVec2(0, px(10)));
        for (auto &q : g_queue) {
            ImGui::PushID(q.tid.c_str()); ImVec2 p = ImGui::GetCursorScreenPos(); float h = px(76); nav_button("q", ImVec2(w, h)); ImDrawList *dl = ImGui::GetWindowDrawList(); row_bg(dl, p, ImVec2(p.x + w, p.y + h), lit());
            const char *t = q.st == 0 ? "In line" : q.st == 1 ? "Building" : q.st == 2 ? "Ready" : "Not built"; ImU32 col = q.st == 0 ? C_DIM : q.st == 1 ? C_ACCENT_SOFT : q.st == 2 ? C_OK : C_ERR;
            float pr = q.st == 1 && g_queue_job ? g_queue_job->progress.load() : -1.f; std::string sub = q.st == 1 && g_queue_job ? g_queue_job->get_phase() : "";
            text_at(dl, F_SEMI, 25, ImVec2(p.x + px(24), p.y + px(sub.empty() ? 23 : 12)), C_TEXT, q.name.c_str()); if (!sub.empty()) text_at(dl, F_REG, 19, ImVec2(p.x + px(24), p.y + px(43)), C_DIM, sub.c_str());
            ImVec2 ts = text_size(F_SEMI, 22, t); text_at(dl, F_SEMI, 22, ImVec2(p.x + w - px(24) - ts.x, p.y + (h - ts.y) / 2), col, t);
            if (pr >= 0) grad_rect(dl, ImVec2(p.x + px(20), p.y + h - px(6)), ImVec2(p.x + px(20) + std::max(px(8), (w - px(40)) * std::min(1.f, pr)), p.y + h - px(2)), px(2));
            ImGui::PopID();
        }
    } else {
        std::vector<Game> can; for (auto &g : LIB.snapshot()) if (can_queue(g)) can.push_back(g); library_order(can, "name");
        std::vector<Game> on; for (auto &g : can) if (g_queue_pick.count(g.tid)) on.push_back(g);
        if (can.empty()) { ImGui::PushFont(F_SEMI, px(30)); ImGui::TextUnformatted("Every supported game is built"); ImGui::PopFont(); ImGui::PushStyleColor(ImGuiCol_Text, v4(C_DIM)); ImGui::TextWrapped("Games you add to your games folder show up here."); ImGui::PopStyleColor(); if (big_button("Back", px(300))) back(); focus_here(); }
        else {
            const bool all = on.size() == can.size();
            if (big_button(on.empty() ? "Pick games below###start" : ("Build " + std::to_string(on.size()) + (on.size() == 1 ? " game" : " games") + " now###start").c_str(), px(460), true, !on.empty() && !(g_job && g_job->running))) { g_queue_pick.clear(); queue_start(on); g_focus_first = true; }
            ImGui::SameLine(); if (big_button(all ? "Pick none###all" : "Pick all###all", px(260))) { g_queue_pick.clear(); if (!all) for (auto &g : can) g_queue_pick.insert(g.tid); } focus_here();
            if (g_job && g_job->running) { ImGui::PushStyleColor(ImGuiCol_Text, v4(C_DIM)); ImGui::TextUnformatted("Another build is running. Wait for it, then start these."); ImGui::PopStyleColor(); }
            else { ImGui::PushFont(F_REG, px(21)); ImGui::PushStyleColor(ImGuiCol_Text, v4(C_DIM)); ImGui::TextWrapped("They build one after another. Plug in the charger and leave it, for example overnight. A game that fails is skipped."); ImGui::PopStyleColor(); ImGui::PopFont(); }
            if (toggle_row("Stay awake until they are done", "The handheld does not go to sleep by itself while these build", C.get("queue_awake", "1") == "1", w)) C.set("queue_awake", C.get("queue_awake", "1") == "1" ? "0" : "1");
            section("Your games");
            for (auto &g : can) {
                bool v = g_queue_pick.count(g.tid) > 0; std::string d = std::string(g.state == GameState::NeedsRebuild ? "Has an older build" : "Not built yet") + " · " + version_label(g, g.version) + (g.version_supported ? "" : " (not a supported update)");
                ImGui::PushID(g.tid.c_str()); if (toggle_row(g.name.c_str(), d.c_str(), v, w)) { if (v) g_queue_pick.erase(g.tid); else g_queue_pick.insert(g.tid); } ImGui::PopID();
            }
        }
    }
    ImGui::Dummy(ImVec2(0, px(40))); ImGui::EndChild(); if (back_pressed()) back(); hints({{"A", "Select"}, {"B", "Back"}});
}

// ---------- Storage ----------
static StorageInfo g_sto; static std::mutex g_sto_mu; static std::string g_sto_say; static std::atomic<bool> g_sto_refresh{false};
static void storage_run(std::function<std::string()> first = nullptr) {   // first: what to delete before reading again
    g_sto_state = first ? 3 : 1; std::vector<std::string> roots = build_roots();
    std::thread([roots, first] { std::string say = first ? first() : ""; g_sto_state = 1; StorageInfo i = storage_read(roots[0]);
        for (size_t k = 1; k < roots.size(); k++) for (auto &b : storage_read(roots[k]).builds) if (std::none_of(i.builds.begin(), i.builds.end(), [&](auto &x) { return x.first == b.first; })) i.builds.push_back(b);
        std::sort(i.builds.begin(), i.builds.end(), [](auto &a, auto &b) { return a.second > b.second; }); { std::lock_guard<std::mutex> l(g_sto_mu); g_sto = i; if (first) g_sto_say = say; } if (first) g_sto_refresh = true; g_sto_state = 2; }).detach();
}
static void screen_storage() {
    topbar("Storage");
    if (g_sto_state == 0) storage_run();
    float w = page_begin("storage"); if (const char *sy = getenv("PNL_DEMO_SCROLL")) ImGui::SetScrollY(px((float)atof(sy)));
    StorageInfo i; std::string say; { std::lock_guard<std::mutex> l(g_sto_mu); i = g_sto; say = g_sto_say; } uint64_t used = 0; for (auto &b : i.builds) used += b.second;
    const bool busy = g_sto_state != 2; ImDrawList *dl = ImGui::GetWindowDrawList();
    { ImVec2 p = ImGui::GetCursorScreenPos(); float h = px(148); glass(dl, p, ImVec2(p.x + w, p.y + h), px(24), C_CARD);
      std::string t = i.total ? human_size(i.free) + " free" : "Counting…", r = g_sto_state == 3 ? "Deleting…" : busy ? "Counting…" : human_size(used) + " in " + std::to_string(i.builds.size()) + (i.builds.size() == 1 ? " build" : " builds");
      text_at(dl, F_DISP, 36, ImVec2(p.x + px(28), p.y + px(22)), C_TEXT, t.c_str()); ImVec2 ts = text_size(F_REG, 24, r.c_str()); text_at(dl, F_REG, 24, ImVec2(p.x + w - px(28) - ts.x, p.y + px(32)), C_DIM, r.c_str());
      float x0 = p.x + px(28), x1 = p.x + w - px(28), y = p.y + px(96); dl->AddRectFilled(ImVec2(x0, y), ImVec2(x1, y + px(20)), alpha(C_FAINT, 0.35f), px(10));
      if (i.total) { float all = (float)((double)(i.total - i.free) / i.total), mine = std::min(all, (float)((double)used / i.total)); dl->AddRectFilled(ImVec2(x0, y), ImVec2(x0 + std::max(px(20), (x1 - x0) * all), y + px(20)), alpha(C_ACCENT_SOFT, 0.35f), px(10)); if (used) grad_rect(dl, ImVec2(x0, y), ImVec2(x0 + std::max(px(20), (x1 - x0) * mine), y + px(20)), px(10)); }
      ImGui::Dummy(ImVec2(w, h)); }
    if (!say.empty()) { ImGui::PushStyleColor(ImGuiCol_Text, v4(C_ACCENT_SOFT)); ImGui::TextWrapped("%s", say.c_str()); ImGui::PopStyleColor(); }
    ImGui::PushFont(F_REG, px(21)); ImGui::PushStyleColor(ImGuiCol_Text, v4(C_DIM)); ImGui::TextWrapped("Choose a build to move it to another drive or delete it. Neither touches your saves, settings, mods, screenshots or your own game files. You can build the game again any time."); ImGui::PopStyleColor(); ImGui::PopFont();
    section("Builds"); auto games = LIB.snapshot(); const uint64_t top = i.builds.empty() ? 1 : std::max<uint64_t>(1, i.builds[0].second); bool any = false;
    for (auto &b : i.builds) {
        const Game *g = nullptr; for (auto &x : games) if (x.tid == b.first) g = &x; const CatalogEntry *ce = CAT.find(b.first);
        std::string tid = b.first, name = g ? g->name : ce ? ce->name : tid, d = !g ? "Not in your games list" : g->state == GameState::Ready ? "Ready to play" : !g->pack_dir.empty() ? "An older build" : "Not finished, or for another version", size = human_size(b.second);
        if (PlayRecord r = play_record(tid); r.last) d += " · last played " + play_last_text(r.last);
        const bool building = (g_job && g_job->running && g_job_tid == tid) || !queue_state(tid).empty(); if (building) d = "Being built";
        ImGui::PushID(tid.c_str()); ImVec2 p = ImGui::GetCursorScreenPos(); float h = px(100); bool pressed = nav_button("b", ImVec2(w, h)), hov = lit(); if (!any && !busy) focus_here(); any = true;
        row_bg(dl, p, ImVec2(p.x + w, p.y + h), hov); ImVec2 c0(p.x + px(14), p.y + px(12)), c1(c0.x + px(76), c0.y + px(76)); if (g) draw_cover(dl, *g, c0, c1, px(12)); else dl->AddRectFilled(c0, c1, C_CARD_HI, px(12));
        text_at(dl, F_SEMI, 25, ImVec2(p.x + px(110), p.y + px(12)), C_TEXT, name.c_str()); text_at(dl, F_REG, 20, ImVec2(p.x + px(110), p.y + px(46)), C_DIM, d.c_str());
        ImVec2 ts = text_size(F_SEMI, 26, size.c_str()); text_at(dl, F_SEMI, 26, ImVec2(p.x + w - px(24) - ts.x, p.y + px(26)), hov ? C_TEXT : C_ACCENT_SOFT, size.c_str());
        grad_rect(dl, ImVec2(p.x + px(110), p.y + h - px(18)), ImVec2(p.x + px(110) + std::max(px(8), (w - px(134)) * (float)((double)b.second / top)), p.y + h - px(12)), px(3), hov ? 1.f : 0.6f); ImGui::PopID();
        if (pressed) {
            if (busy) message("One moment", "Storage is still being counted."); else if (building) message("Not now", "This game is being built. Stop the build first.");
            else place_open(tid);
        }
    }
    if (!any) { ImGui::PushStyleColor(ImGuiCol_Text, v4(C_DIM)); ImGui::TextUnformatted(busy ? "Counting…" : "No builds yet."); ImGui::PopStyleColor(); }
    section("Leftovers");
    link_row("Old logs", i.nlogs ? human_size(i.logs) + " in " + std::to_string(i.nlogs) + (i.nlogs == 1 ? " log" : " logs") + " older than two days" : "None older than two days", w, [i, busy] { if (i.nlogs && !busy) confirm("Delete old logs?", std::to_string(i.nlogs) + (i.nlogs == 1 ? " log" : " logs") + " older than two days will be deleted. Newer ones stay, so a report still has them.", "Delete", [] { storage_run([] { return std::to_string(storage_drop_logs()) + " old logs deleted."; }); }); });
    if (!any && !busy) focus_here();
    if (i.ncaptures) link_row("Debug captures", human_size(i.captures) + " of saved frames, made with the debug capture switch", w, [busy] { if (!busy) confirm("Delete the debug captures?", "The saved frames and the pictures made from them are deleted.", "Delete", [] { storage_run([] { return std::string(storage_drop_captures() ? "The debug captures are deleted." : "Some debug captures could not be deleted."); }); }); });
    ImGui::Dummy(ImVec2(0, px(40))); ImGui::EndChild(); if (back_pressed()) back(); hints({{"A", "Move or delete"}, {"B", "Back"}});
}

static bool g_sto_rescan = false;
static void storage_poll() {   // something was deleted: the library at once, then its folders again; said in a message where the Storage page is not there to say it
    if (g_sto_refresh.exchange(false)) { LIB.refresh_builds(); g_sto_rescan = true; if (cur() != Screen::Storage) { std::lock_guard<std::mutex> l(g_sto_mu); message("Storage", g_sto_say); } }
    if (g_sto_rescan && !LIB.scanning) { g_sto_rescan = false; LIB.rescan(); }
}

// ---------- a game's screenshots ----------
static std::vector<std::string> g_shots; static std::map<std::string, SDL_Texture *> g_shot_tex; static SDL_Texture *g_shot_big = nullptr; static std::string g_shot_big_path; static int g_shot_at = 0; static bool g_shot_new = true;
static void shots_free(bool all) { if (all) { for (auto &t : g_shot_tex) if (t.second) g_tex_gone.push_back(t.second); g_shot_tex.clear(); } if (g_shot_big) g_tex_gone.push_back(g_shot_big); g_shot_big = nullptr; g_shot_big_path.clear(); }
static void fit_image(ImDrawList *dl, SDL_Texture *t, ImVec2 a, ImVec2 b, float round) { float tw = 1, th = 1; SDL_GetTextureSize(t, &tw, &th); float k = std::min((b.x - a.x) / tw, (b.y - a.y) / th); ImVec2 c((a.x + b.x) / 2, (a.y + b.y) / 2), h(tw * k / 2, th * k / 2); if (round <= 0) { dl->AddImage((ImTextureID)(intptr_t)t, ImVec2(c.x - h.x, c.y - h.y), ImVec2(c.x + h.x, c.y + h.y)); return; } dl->AddImageRounded((ImTextureID)(intptr_t)t, ImVec2(c.x - h.x, c.y - h.y), ImVec2(c.x + h.x, c.y + h.y), ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, round); }
static std::string shot_when(const std::string &path) { std::string n = basename_of(path); return n.size() >= 19 && n[10] == '_' ? n.substr(0, 10) + "  " + n.substr(11, 2) + ":" + n.substr(14, 2) : n; }
static void shot_delete(const std::string &p) { confirm("Delete this screenshot?", shot_when(p), "Delete", [p] { unlink(p.c_str()); g_shot_new = true; if (cur() == Screen::Shot) { shots_free(false); g_shots = shots_of(g_sel_tid); if (g_shots.empty()) back(); else g_shot_at = std::min(g_shot_at, (int)g_shots.size() - 1); } }); }
static void screen_shots() {
    Game g; if (!find_game(g_sel_tid, g)) { back(); return; } topbar(("Screenshots · " + g.name).c_str());
    if (g_focus_first || g_shot_new) { g_shots = shots_of(g.tid); g_shot_new = false; } ImVec2 ds = ImGui::GetIO().DisplaySize;
    if (g_shots.empty()) {
        ImDrawList *dl = ImGui::GetWindowDrawList(); text_mid(dl, F_SEMI, 34, ImVec2(ds.x / 2, ds.y / 2 - px(80)), C_TEXT, "No screenshots yet"); text_mid(dl, F_REG, 23, ImVec2(ds.x / 2, ds.y / 2 - px(24)), C_DIM, "While you play, press Start + Select and choose Take a screenshot.");
        ImGui::SetCursorPos(ImVec2(ds.x / 2 - px(150), ds.y / 2 + px(50))); if (big_button("Back", px(300))) back(); focus_here(); if (back_pressed()) back(); hints({{"B", "Back"}}); return;
    }
    float w = page_begin("shots"); const int cols = 3; float gap = px(22), cw = (w - gap * (cols - 1)) / cols, ch = cw * 9 / 16; ImVec2 at0 = ImGui::GetCursorPos(); bool loaded = false; std::string sel;
    for (int i = 0; i < (int)g_shots.size(); i++) {
        ImGui::SetCursorPos(ImVec2(at0.x + (i % cols) * (cw + gap), at0.y + px(8) + (i / cols) * (ch + px(58)))); ImGui::PushID(g_shots[i].c_str()); bool pressed = nav_button("shot", ImVec2(cw, ch + px(38))); if (i == 0) focus_here(); if (ImGui::IsItemFocused()) sel = g_shots[i];
        if (ImGui::IsItemVisible()) {
            bool hov = lit(); ImVec2 a = ImGui::GetItemRectMin(), b(a.x + cw, a.y + ch); ImDrawList *dl = ImGui::GetWindowDrawList(); auto t = g_shot_tex.find(g_shots[i]);
            if (t == g_shot_tex.end() && !loaded) { Picture p; loaded = true; t = g_shot_tex.emplace(g_shots[i], shot_load(g_shots[i], 640, p) ? texture_of(p) : nullptr).first; }   // one a frame
            dl->AddRectFilled(a, b, C_CARD, px(16)); if (t != g_shot_tex.end() && t->second) fit_image(dl, t->second, a, b, px(16)); if (hov) ring(dl, a, b, px(16), px(4));
            text_at(dl, F_REG, 19, ImVec2(a.x + px(6), b.y + px(8)), hov ? C_TEXT : C_DIM, shot_when(g_shots[i]).c_str());
        }
        ImGui::PopID(); if (pressed) { g_shot_at = i; go(Screen::Shot); g_focus_first = true; }
    }
    ImGui::Dummy(ImVec2(0, px(30))); ImGui::EndChild();
    if (!sel.empty() && pad_pressed(ImGuiKey_GamepadFaceLeft)) shot_delete(sel);
    { std::string d = shots_dir(g.tid, g.name), t = d.rfind(home(), 0) == 0 ? "~" + d.substr(home().size()) : d; hints({{"A", "Open"}, {"X", "Delete"}, {"B", "Back"}}); auto *f = ImGui::GetForegroundDrawList(); f->PushClipRect(ImVec2(0, 0), ImVec2(ds.x - px(560), ds.y), true); text_at(f, F_REG, 20, ImVec2(px(56), ds.y - px(58)), C_DIM, t.c_str()); f->PopClipRect(); }
    if (back_pressed()) { shots_free(true); back(); }
}
static void screen_shot() {
    if (g_shots.empty()) { back(); return; } const int n = (int)g_shots.size(); g_shot_at = std::clamp(g_shot_at, 0, n - 1);
    const int d = pad_pressed(ImGuiKey_GamepadDpadRight) || pad_pressed(ImGuiKey_RightArrow) || pad_pressed(ImGuiKey_GamepadLStickRight) ? 1 : pad_pressed(ImGuiKey_GamepadDpadLeft) || pad_pressed(ImGuiKey_LeftArrow) || pad_pressed(ImGuiKey_GamepadLStickLeft) ? n - 1 : 0; g_shot_at = (g_shot_at + d) % n;
    const std::string p = g_shots[g_shot_at]; if (g_shot_big_path != p) { shots_free(false); g_shot_big_path = p; Picture q; if (shot_load(p, 2560, q)) g_shot_big = texture_of(q); }
    ImVec2 ds = ImGui::GetIO().DisplaySize; ImDrawList *dl = ImGui::GetWindowDrawList(); dl->AddRectFilled(ImVec2(0, 0), ds, IM_COL32(0, 0, 0, 200)); if (g_shot_big) fit_image(dl, g_shot_big, ImVec2(px(20), px(20)), ImVec2(ds.x - px(20), ds.y - px(104)), 0); else text_mid(dl, F_REG, 24, ImVec2(ds.x / 2, ds.y / 2), C_DIM, "This picture could not be read");
    if (pad_pressed(ImGuiKey_GamepadFaceLeft)) shot_delete(p);
    std::string t = shot_when(p) + "   ·   " + std::to_string(g_shot_at + 1) + " of " + std::to_string(n); hints({{"Left/Right", "Next"}, {"X", "Delete"}, {"B", "Back"}}); text_at(ImGui::GetForegroundDrawList(), F_REG, 22, ImVec2(px(56), ds.y - px(60)), C_TEXT, t.c_str());
    if (back_pressed()) { shots_free(false); back(); }
}

// ---------- Best settings ----------
static void screen_best() {
    Game g; if (!find_game(g_sel_tid, g)) { back(); return; } topbar(("Best settings · " + g.name).c_str()); float w = page_begin("best"); if (const char *sy = getenv("PNL_DEMO_SCROLL")) ImGui::SetScrollY(px((float)atof(sy)));
    BestInfo b = best_info(g.tid); const std::string tid = g.tid; ImDrawList *dl = ImGui::GetWindowDrawList();
    { std::string t = b.known ? "Tested for this game" : "Nobody has written down better ones for this game yet", d = b.known ? b.seen : "The standard settings are the best start. When you find something that works better, keep it below, or send it with Report a problem.";
      ImVec2 p = ImGui::GetCursorScreenPos(); float wrap = w - px(56), h = px(84) + text_size(F_REG, 22, d.c_str(), wrap).y; glass(dl, p, ImVec2(p.x + w, p.y + h), px(24), C_CARD);
      text_at(dl, F_SEMI, 28, ImVec2(p.x + px(28), p.y + px(20)), b.known ? C_OK : C_TEXT, t.c_str()); text_at(dl, F_REG, 22, ImVec2(p.x + px(28), p.y + px(62)), C_DIM, d.c_str(), wrap); ImGui::Dummy(ImVec2(w, h)); ImGui::Dummy(ImVec2(0, px(6))); }
    const bool undo = best_can_undo(tid); const int kept = best_kept(tid); bool changed = false;
    if (big_button(!b.differ ? "You are using these###use" : b.known ? "Use these###use" : "Use the standard settings###use", px(460), true, b.differ > 0)) { best_use(tid); g_snd = Snd::Done; changed = true; } if (b.differ) focus_here();
    if (undo) { ImGui::SameLine(); if (big_button("Put mine back", px(340))) { best_undo(tid); changed = true; } if (!b.differ) focus_here(); }
    if (aw_mode(g)) { ImGui::PushStyleColor(ImGuiCol_Text, v4(C_WARN)); ImGui::TextWrapped("These were tested with the Peanuts Native engine. This game is set to Asterwake."); ImGui::PopStyleColor(); }
    ImGui::PushFont(F_REG, px(21)); ImGui::PushStyleColor(ImGuiCol_Text, v4(C_DIM)); ImGui::TextWrapped("Your buttons, language, picture style and power are never changed by Use these. Changes count from the next time you play."); ImGui::PopStyleColor(); ImGui::PopFont();
    section("Your own");
    if (kept != 2) { link_row("Keep my settings", kept ? "Replaces the ones you kept before" : "Remembers how this game is set now, so you can try other settings and come back", w, [tid] { best_keep(tid); g_snd = Snd::On; }); if (!b.differ && !undo) focus_here(); }
    if (kept == 1) link_row("Go back to the ones I kept", "This game's speed and picture settings as you kept them", w, [tid] { best_kept_use(tid); g_snd = Snd::Done; });
    if (kept == 2) { link_row("Your kept settings are in use", "Try other settings: you can come back here", w, [] {}); if (!b.differ && !undo) focus_here(); }
    section("Yours and the best");
    for (auto &r : b.rows) {
        ImVec2 p = ImGui::GetCursorScreenPos(); float h = px(56); ImGui::PushID(r.key.c_str()); if (nav_button("row", ImVec2(w, h))) g_snd = Snd::None; ImGui::PopID(); const bool on = lit();   // (so that the controller can go down the list)
        dl->AddRectFilled(p, ImVec2(p.x + w, p.y + h), on ? C_CARD_HI : alpha(C_CARD, r.differs ? 0.9f : 0.45f), px(16)); if (r.differs) dl->AddRect(p, ImVec2(p.x + w, p.y + h), alpha(C_WARN, 0.6f), px(16), 0, px(2));
        text_at(dl, F_SEMI, 23, ImVec2(p.x + px(24), p.y + px(14)), r.differs ? C_TEXT : C_DIM, r.name.c_str()); std::string t = r.best; ImVec2 ts = text_size(F_SEMI, 23, t.c_str()); float x = p.x + w - px(24) - ts.x; text_at(dl, F_SEMI, 23, ImVec2(x, p.y + px(14)), C_OK, t.c_str());
        if (r.differs) { x -= px(34); chevron(dl, ImVec2(x + px(12), p.y + h / 2), px(6), 1, C_DIM); std::string o = "yours: " + r.now; ts = text_size(F_REG, 21, o.c_str()); text_at(dl, F_REG, 21, ImVec2(x - px(10) - ts.x, p.y + px(16)), C_WARN, o.c_str()); }
    }
    ImGui::Dummy(ImVec2(0, px(40))); ImGui::EndChild(); if (changed) g_focus_first = true;   // the buttons are others now
    if (back_pressed()) back(); hints({{"A", "Select"}, {"B", "Back"}});
}

// ---------- Cheats: got from the public collection, and switched on or off before playing ----------
static struct { std::atomic<int> state{0}; Game g; CheatsGot got; } g_chg; static std::string g_ch_tid; static std::vector<Cheat> g_ch; static bool g_ch_read = true;   // state 1: asking, 2: answered
static void cheats_start(const Game &g) { if (g_chg.state) return; g_chg.g = g; g_chg.state = 1; std::thread([] { g_chg.got = cheats_get(g_chg.g); g_chg.state = 2; }).detach(); }
static void cheats_poll() {
    if (g_chg.state != 2 || g_message_open) return; const CheatsGot r = g_chg.got; const Game g = g_chg.g; g_chg.state = 0; g_ch_read = true;
    if (r.state == "ok") { mod_enable(g.tid, CHEATS_MOD, true); g_snd = Snd::Done; if (cur() != Screen::Cheats) message("Cheats added", g.name + " has " + std::to_string(r.count) + (r.count == 1 ? " cheat" : " cheats") + " now. They are all off until you switch one on."); else { g_ch_tid.clear(); g_focus_first = true; } }
    else if (r.state == "none") {
        std::string v; int k = 0; for (auto i = r.others.rbegin(); i != r.others.rend() && k < 8; ++i, ++k) v += "\n" + version_label(g, *i); if (r.others.size() > 8) v += "\nand " + std::to_string(r.others.size() - 8) + " older";
        message(r.builds ? "No cheats for your version yet" : "No cheats for this game yet", r.builds ? "You have " + version_label(g, g.version) + ". The collection has cheats for " + (v.empty() ? std::to_string(r.builds) + " other version" + (r.builds == 1 ? "" : "s") + " of this game" : "these versions:\n" + v) + "\n\nA cheat only works with the exact version it was made for. The collection grows, so try again later."
                                                                                               : "The collection has none for " + g.name + ". It grows, so try again later.");
    } else message("The cheats could not be downloaded", r.why);
}
static void screen_cheats() {
    Game g; if (!find_game(g_sel_tid, g)) { back(); return; } topbar(("Cheats · " + g.name).c_str()); float w = page_begin("cheats"); if (const char *sy = getenv("PNL_DEMO_SCROLL")) ImGui::SetScrollY(px((float)atof(sy)));
    if (g_ch_read || g_ch_tid != g.tid || (g_focus_first && !restore_id)) { g_ch_tid = g.tid; g_ch = cheat_list(g); g_ch_read = false; }
    const bool busy = g_chg.state != 0, built = game_main_build(g).size() >= 16; bool have = false; for (auto &m : mods_of(g.tid)) have |= m.name == CHEATS_MOD; int n = 0, on = 0; for (auto &c : g_ch) if (c.kind == 0) { n++; on += c.on; }
    ImDrawList *dl = ImGui::GetWindowDrawList();
    { std::string t = cheats_barred(g) ? "Cheats are off while Play online is on" : n ? (on ? std::to_string(on) + " of " + std::to_string(n) + " on" : std::to_string(n) + (n == 1 ? " cheat for your version" : " cheats for your version")) : !built ? "Build the game first" : "No cheats yet",
                  d = cheats_barred(g) ? "Online, everyone plays by the same rules. Turn off Play online for this game to use them." : !built ? "Cheats are made for one exact version of a game, so it has to be built before they can be found." :
                      std::string("They come from switch-cheats-db on GitHub, made by many authors. Switch them on here or while you play (Start + Select, Cheats). A cheat can upset a game or its save, so export your save first if it matters to you.");
      ImVec2 p = ImGui::GetCursorScreenPos(); float wrap = w - px(56), h = px(84) + text_size(F_REG, 22, d.c_str(), wrap).y; glass(dl, p, ImVec2(p.x + w, p.y + h), px(24), C_CARD);
      text_at(dl, F_SEMI, 28, ImVec2(p.x + px(28), p.y + px(20)), on && !cheats_barred(g) ? C_OK : C_TEXT, t.c_str()); text_at(dl, F_REG, 22, ImVec2(p.x + px(28), p.y + px(62)), C_DIM, d.c_str(), wrap); ImGui::Dummy(ImVec2(w, h)); ImGui::Dummy(ImVec2(0, px(6))); }
    if (big_button(busy ? "Looking…###get" : have ? "Look for newer ones###get" : "Get cheats###get", px(400), !n, built && !busy)) cheats_start(g); if (built && !busy) focus_here();
    if (on) { ImGui::SameLine(); if (big_button("All off", px(240))) { for (auto &c : g_ch) c.on = false; cheat_set(g, g_ch); g_snd = Snd::Off; g_focus_first = true; } }
    if (have && !busy) { ImGui::SameLine(); std::string tid = g.tid; if (big_button("Remove them", px(300))) confirm("Remove the downloaded cheats?", "Your save and your own cheat files stay. You can download them again any time.", "Remove", [tid] { mod_remove(tid, CHEATS_MOD); g_ch_read = true; g_focus_first = true; }); }
    if (!built) if (big_button("Back", px(240))) back();
    if (!built) focus_here();
    if (!g_ch.empty()) section("For your version");
    for (size_t i = 0; i < g_ch.size(); i++) {
        Cheat &c = g_ch[i]; ImGui::PushID((int)i);
        if (c.kind == 3) { ImGui::PushFont(F_SEMI, px(21)); ImGui::PushStyleColor(ImGuiCol_Text, v4(C_ACCENT_SOFT)); ImGui::TextWrapped("%s", c.name.c_str()); ImGui::PopStyleColor(); ImGui::PopFont(); }
        else if (c.kind == 1) detail_row(c.name.c_str(), "Always on: other cheats need it", w);
        else if (toggle_row(c.name.c_str(), nullptr, c.on, w)) { c.on = !c.on; cheat_set(g, g_ch); }
        ImGui::PopID();
    }
    ImGui::Dummy(ImVec2(0, px(40))); ImGui::EndChild(); if (back_pressed()) back(); hints({{"A", "Select"}, {"B", "Back"}});
}

// ---------- Companions: newer ones for the bottom screen, all games or one game's versions (companions.cpp) ----------
struct CompanionRow { Game g; CompanionNews n; std::string label; };
static std::vector<CompanionRow> g_co; static bool g_co_read = true; static std::string g_co_tid;   // g_co_tid: one game's page, "" for all
static struct { std::atomic<int> state{0}, at{0}; std::vector<CompanionVersion> todo; std::vector<std::string> why; } g_cog;   // state 1: downloading, 2: done
static std::atomic<int> g_coc{0}; static std::string g_coc_why;   // the list: 1 reading, 2 read, 3 could not
static void companions_open(const std::string &tid) { g_co_tid = tid; g_co_read = true; go(Screen::Companions); g_focus_first = true; }
static void companions_ask() { if (g_coc == 1) return; g_coc = 1; std::thread([] { std::string w; bool ok = companions_check(&w); g_coc_why = w; g_coc = ok ? 2 : 3; }).detach(); }
static void companions_start(const std::vector<CompanionVersion> &v) {
    if (g_cog.state || v.empty()) return;
    g_cog.todo = v; g_cog.why.assign(v.size(), ""); g_cog.at = 0; g_cog.state = 1;
    std::thread([] { for (size_t i = 0; i < g_cog.todo.size(); i++) { g_cog.at = (int)i; g_cog.why[i] = companion_get(g_cog.todo[i]); } g_cog.state = 2; }).detach();
}
static void companions_poll() {
    if (g_coc == 2) { g_coc = 0; g_co_read = true; g_focus_first |= cur() == Screen::Companions; } if (g_coc == 3 && !g_message_open) { g_coc = 0; message("The list of companions could not be read", g_coc_why); }
    if (g_cog.state != 2 || g_message_open) return;
    std::string bad, name; int ok = 0;
    for (size_t i = 0; i < g_cog.todo.size(); i++) {
        Game g; if (!find_game(g_cog.todo[i].tid, g)) continue;
        if (g_cog.why[i].empty()) { companion_use_got(g); ok++; name = g.name; } else bad += (bad.empty() ? "" : "\n") + (g_cog.todo.size() > 1 ? g.name + ": " : "") + g_cog.why[i];
    }
    g_cog.state = 0; g_co_read = true; if (cur() == Screen::Companions) g_focus_first = true; if (ok) g_snd = Snd::Done;
    if (!bad.empty()) message(ok ? "Some companions were not downloaded" : "Not downloaded", bad);
    else if (cur() != Screen::Companions) message(ok == 1 ? "Companion ready" : "Companions ready", (ok == 1 ? name + "'s companion is" : std::to_string(ok) + " companions are") + " used from the next time you play.");
}
static std::string size_mb(long long b) { return b <= 0 ? "" : b < (1 << 20) ? "under 1 MB" : std::to_string((b + (1 << 19)) >> 20) + " MB"; }
static void screen_companions() {
    Game one; const bool single = !g_co_tid.empty(); if (single && !find_game(g_co_tid, one)) { back(); return; }
    topbar(single ? ("Companion · " + one.name).c_str() : "Companions"); float w = page_begin("companions"); if (const char *sy = getenv("PNL_DEMO_SCROLL")) ImGui::SetScrollY(px((float)atof(sy)));
    if (g_co_read) { g_co_read = false; g_co.clear();
        for (auto &g : LIB.snapshot()) if (!single || g.tid == g_co_tid) { CompanionRow r; r.g = g; r.n = companion_news(g); r.label = companion_label(g); if (r.label.empty() && own_companion(g.tid)) r.label = own_companion(g.tid); if (single || !r.label.empty() || !r.n.all.empty()) g_co.push_back(r); }
        std::stable_sort(g_co.begin(), g_co.end(), [](const CompanionRow &a, const CompanionRow &b) { return a.n.update > b.n.update; }); }
    const bool busy = g_cog.state != 0; std::vector<CompanionVersion> news; for (auto &r : g_co) if (r.n.update) news.push_back(r.n.all[r.n.newest]);
    ImDrawList *dl = ImGui::GetWindowDrawList(); const long long at = companions_checked();
    { long long m = std::max(0LL, ((long long)time(nullptr) - at) / 60); std::string when = !at ? "Not checked yet" : "Checked " + (m < 2 ? std::string("just now") : m < 120 ? std::to_string(m) + " minutes ago" : m < 2880 ? std::to_string(m / 60) + " hours ago" : std::to_string(m / 1440) + " days ago");
      std::string t = busy ? "Downloading " + (g_cog.todo.size() > 1 ? std::to_string(g_cog.at + 1) + " of " + std::to_string(g_cog.todo.size()) + "…" : std::string("the companion…"))
                    : single ? (g_co.empty() || g_co[0].label.empty() ? (news.empty() ? "No companion for this game yet" : "There is a companion for this game") : g_co[0].label)
                    : !at ? "See what is new" : news.empty() ? "Your companions are up to date" : std::to_string(news.size()) + (news.size() == 1 ? " new companion for your games" : " new companions for your games");
      std::string d = single ? (g_co.empty() || g_co[0].label.empty() ? "" : "In use on the bottom screen. ") + when + ". A version you pick is used from the next time you play, and you can always come back here."
                             : when + ". Companions are the maps, items and quests on the bottom screen, by the Eden Duo companions project. New ones come out between updates of this app.";
      ImVec2 p = ImGui::GetCursorScreenPos(); float wrap = w - px(56), h = px(84) + text_size(F_REG, 22, d.c_str(), wrap).y; glass(dl, p, ImVec2(p.x + w, p.y + h), px(24), C_CARD);
      text_at(dl, F_SEMI, 28, ImVec2(p.x + px(28), p.y + px(20)), !busy && !news.empty() ? C_OK : C_TEXT, t.c_str()); text_at(dl, F_REG, 22, ImVec2(p.x + px(28), p.y + px(62)), C_DIM, d.c_str(), wrap); ImGui::Dummy(ImVec2(w, h)); ImGui::Dummy(ImVec2(0, px(6))); }
    if (!news.empty()) { if (big_button(busy ? "Downloading…###all" : news.size() == 1 ? "Get it###all" : "Get them all###all", px(400), true, !busy)) companions_start(news); if (!busy) focus_here(); ImGui::SameLine(); }
    if (big_button(g_coc == 1 ? "Checking…###chk" : "Check now###chk", px(300), false, g_coc != 1)) companions_ask(); if (news.empty() || busy) focus_here();
    if (single && !g_co.empty()) {
        const CompanionRow &r = g_co[0]; auto cs = companion_choices(r.g); bool got = false, others = false; std::string gotv; for (auto &c : cs) { if (c.key == "got") { got = true; gotv = c.pkg + " " + c.version; } else others = true; }
        int pick = companion_pick(r.g, cs); std::string now = pick >= 0 ? cs[pick].pkg + " " + cs[pick].version : "";
        if (got && !busy) { ImGui::SameLine(); if (big_button(others ? "Use the built-in one" : "Remove it", px(400))) { companion_drop_got(r.g); g_co_read = true; g_focus_first = true; g_snd = Snd::Off; } }
        if (!r.n.all.empty()) section("Versions"); std::string pkg; bool many = false; for (auto &v : r.n.all) many |= v.pkg != r.n.all[0].pkg;
        for (auto &v : r.n.all) {
            const bool cur_v = v.pkg + " " + v.version == now; std::string l = v.version + (many ? "  ·  " + v.pkg : "") + (cur_v ? "  ·  in use" : ""), d = v.date + (v.size ? "  ·  " + size_mb(v.size) : "") + (v.too_new ? "  ·  needs a newer Peanuts Native" : v.notes.empty() ? "" : "  ·  " + v.notes);
            CompanionVersion vv = v; std::string gn = r.g.name; ImGui::PushID(v.pkg.c_str());
            link_row(l.c_str(), d, w, [vv, gn, cur_v] { if (cur_v || g_cog.state) return; confirm("Use version " + vv.version + "?", gn + "\n" + vv.date + (vv.size ? ", " + size_mb(vv.size) : "") + (vv.notes.empty() ? "" : "\n\n" + vv.notes), "Download", [vv] { companions_start({vv}); }); }); ImGui::PopID();
        }
    } else if (!single) {
        ImGui::Dummy(ImVec2(0, px(8)));
        if (toggle_row("Look for new companions", "Reads the public list twice a day and marks what is new here. Which games you have is not sent", C.get("companion_updates", "1") == "1", w)) C.set("companion_updates", C.get("companion_updates", "1") == "1" ? "0" : "1");
        if (!g_co.empty()) section("Your games");
        for (auto &r : g_co) { std::string tid = r.g.tid; ImGui::PushID(tid.c_str());
            link_row(r.g.name.c_str(), r.n.update ? (r.label.empty() ? "New: " : "New version: ") + r.n.all[r.n.newest].version + (r.n.have.empty() ? "" : ", you have " + r.n.have) + (r.n.all[r.n.newest].size ? "  ·  " + size_mb(r.n.all[r.n.newest].size) : "") : r.label, w, [tid] { companions_open(tid); }); ImGui::PopID(); }
    }
    ImGui::Dummy(ImVec2(0, px(40))); ImGui::EndChild(); if (back_pressed()) { back(); if (single) { g_co_tid.clear(); g_co_read = true; } } hints({{"A", "Select"}, {"B", "Back"}});
}

// ---------- Build kits: newer setups of the games, all or one game's (kits.cpp) ----------
struct KitRow { Game g; KitNews n; };
static std::vector<KitRow> g_ki; static bool g_ki_read = true; static std::string g_ki_tid; static std::vector<KitVersion> g_ki_more;   // g_ki_tid: one game's page, "" for all; g_ki_more: games the AppImage has no profile of
static struct { std::atomic<int> state{0}, at{0}; std::vector<KitVersion> todo; std::vector<std::string> why; bool chosen = false; } g_kig;   // state 1: downloading, 2: done
static std::atomic<int> g_kic{0}; static std::string g_kic_why;
static void kits_open(const std::string &tid) { g_ki_tid = tid; g_ki_read = true; go(Screen::Kits); g_focus_first = true; }
static void kits_ask() { if (g_kic == 1) return; g_kic = 1; std::thread([] { std::string w; bool ok = kits_check(&w); g_kic_why = w; g_kic = ok ? 2 : 3; }).detach(); }
static bool kit_busy(const std::string &tid) { return g_job && g_job->running && (tid.empty() || g_job_tid == tid); }
static void kits_start(const std::vector<KitVersion> &v, bool chosen) {
    if (g_kig.state || v.empty()) return;
    for (auto &k : v) if (kit_busy(k.tid)) { message("This game is being built", "Wait until its build is finished, then get the kit."); return; }
    g_kig.todo = v; g_kig.why.assign(v.size(), ""); g_kig.at = 0; g_kig.chosen = chosen; g_kig.state = 1;
    std::thread([] { for (size_t i = 0; i < g_kig.todo.size(); i++) { g_kig.at = (int)i; g_kig.why[i] = kit_get(g_kig.todo[i], g_kig.chosen); } g_kig.state = 2; }).detach();
}
static void kits_poll() {
    if (g_kshare == 2 && !g_message_open) {
        g_kshare = 0;
        if (g_kshare_out.empty()) message("The kit was not made", g_kshare_why);
        else { g_snd = Snd::Done; message("Your kit is ready", basename_of(g_kshare_out) + " is in your Downloads folder, with the names of " + std::to_string(g_kshare_n) + " shaders and the game's settings. No part of the game is in it: your friend needs their own copy.\n\nOn Android (Peanuts Native 0.2.3 or newer) they open the file with Peanuts Native, say yes to changing the old file and to using a kit that is not signed, then build the game. "
            + (g_kshare_play ? "\n\n" + std::to_string(g_kshare_play) + " more shaders are in none of the game's files: their app has to save those while they play and build again, or parts of the picture stay black. The steps are in the .txt file beside the kit, so send both files."
                : std::string("Fixes this app makes while a game runs are not part of a kit, so it can play differently there."))); }
    }
    if (g_kic == 2) { g_kic = 0; g_ki_read = true; g_focus_first |= cur() == Screen::Kits; } if (g_kic == 3 && !g_message_open) { g_kic = 0; message("The list of build kits could not be read", g_kic_why); }
    if (g_kig.state != 2 || g_message_open || !kits_catalog()) return;
    std::string bad, name; int ok = 0; bool built = false;
    for (size_t i = 0; i < g_kig.todo.size(); i++) { Game g; std::string n = find_game(g_kig.todo[i].tid, g) ? g.name : g_kig.todo[i].name; if (g_kig.why[i].empty()) { ok++; name = n; built |= !g.pack_dir.empty(); } else bad += (bad.empty() ? "" : "\n") + (g_kig.todo.size() > 1 ? n + ": " : "") + g_kig.why[i]; }
    g_kig.state = 0; g_ki_read = true; if (cur() == Screen::Kits) g_focus_first = true; if (ok) { g_snd = Snd::Done; LIB.rescan(); }
    if (!bad.empty()) message(ok ? "Some kits were not downloaded" : "Not downloaded", bad);
    else message(ok == 1 ? "Build kit ready" : "Build kits ready", (ok == 1 ? name + " uses it" : std::to_string(ok) + " games use them") + " from the next build. " + (built ? "Press Build again on the game's page when you like; what is installed keeps working until then." : "Press Build on the game's page."));
}
static void screen_kits() {
    Game one; const bool single = !g_ki_tid.empty(); if (single && !find_game(g_ki_tid, one)) { back(); return; }
    topbar(single ? ("Build kit · " + one.name).c_str() : "Build kits"); float w = page_begin("kits"); if (const char *sy = getenv("PNL_DEMO_SCROLL")) ImGui::SetScrollY(px((float)atof(sy)));
    if (g_ki_read) { g_ki_read = false; g_ki.clear(); std::set<std::string> have;
        for (auto &g : LIB.snapshot()) { have.insert(g.tid); if (single ? g.tid != g_ki_tid : g.cat && g.cat->s2) continue; KitRow r; r.g = g; r.n = kit_news(g.tid); if (single || !r.n.all.empty() || !r.n.got.empty()) g_ki.push_back(r); }
        std::stable_sort(g_ki.begin(), g_ki.end(), [](const KitRow &a, const KitRow &b) { return a.n.update > b.n.update; });
        g_ki_more = kits_new_games(); g_ki_more.erase(std::remove_if(g_ki_more.begin(), g_ki_more.end(), [&](const KitVersion &v) { return have.count(v.tid) > 0; }), g_ki_more.end());
        std::sort(g_ki_more.begin(), g_ki_more.end(), [](const KitVersion &a, const KitVersion &b) { return a.name < b.name; }); }
    const bool busy = g_kig.state != 0; std::vector<KitVersion> news; for (auto &r : g_ki) if (r.n.update) news.push_back(r.n.all[r.n.newest]);
    ImDrawList *dl = ImGui::GetWindowDrawList(); const long long at = kits_checked();
    { long long m = std::max(0LL, ((long long)time(nullptr) - at) / 60); std::string when = !at ? "Not checked yet" : "Checked " + (m < 2 ? std::string("just now") : m < 120 ? std::to_string(m) + " minutes ago" : m < 2880 ? std::to_string(m / 60) + " hours ago" : std::to_string(m / 1440) + " days ago");
      const KitNews *n = single && !g_ki.empty() ? &g_ki[0].n : nullptr; const bool down = n && !n->got.empty() && n->have == n->got;
      std::string t = busy ? "Downloading " + (g_kig.todo.size() > 1 ? std::to_string(g_kig.at + 1) + " of " + std::to_string(g_kig.todo.size()) + "…" : std::string("the build kit…"))
                    : n ? (n->update ? (n->have.empty() ? "There is a build kit for this game" : "A newer build kit is out: " + n->all[n->newest].version) : n->have.empty() ? "No build kit for this game yet" : "Build kit " + n->have + (down ? " (downloaded)" : " (built in)"))
                    : !at ? "See what is new" : news.empty() ? "Your build kits are up to date" : std::to_string(news.size()) + (news.size() == 1 ? " new build kit for your games" : " new build kits for your games");
      std::string d = (n && n->update && !n->have.empty() ? "You have " + n->have + ". " : "") + when + (single ? ". A kit is used from the game's next build, and you can always come back here." : ". A build kit is what the build knows about a game: its settings and its list of shaders, by the peanuts-kits project. New ones come out between updates of this app.");
      if (n && n->waits) d += " Version " + n->all[0].version + " needs a newer Peanuts Native.";
      ImVec2 p = ImGui::GetCursorScreenPos(); float wrap = w - px(56), h = px(84) + text_size(F_REG, 22, d.c_str(), wrap).y; glass(dl, p, ImVec2(p.x + w, p.y + h), px(24), C_CARD);
      text_at(dl, F_SEMI, 28, ImVec2(p.x + px(28), p.y + px(20)), !busy && !news.empty() ? C_OK : C_TEXT, t.c_str()); text_at(dl, F_REG, 22, ImVec2(p.x + px(28), p.y + px(62)), C_DIM, d.c_str(), wrap); ImGui::Dummy(ImVec2(w, h)); ImGui::Dummy(ImVec2(0, px(6))); }
    if (!news.empty()) { if (big_button(busy ? "Downloading…###all" : news.size() == 1 ? "Get it###all" : "Get them all###all", px(400), true, !busy)) kits_start(news, false); if (!busy) focus_here(); ImGui::SameLine(); }
    if (big_button(g_kic == 1 ? "Checking…###chk" : "Check now###chk", px(300), false, g_kic != 1)) kits_ask(); if (news.empty() || busy) focus_here();
    if (single && !g_ki.empty()) {
        const KitRow &r = g_ki[0]; const std::string tid = r.g.tid;
        if (!r.n.got.empty() && !busy) { ImGui::SameLine(); if (big_button(r.n.builtin.empty() ? "Remove it" : "Use the built-in one", px(400))) {
            if (kit_busy(tid)) message("This game is being built", "Wait until its build is finished."); else if (!LIB.scanning) { std::string bad = kit_drop(tid); if (!bad.empty()) message("Not finished", bad); LIB.rescan(); g_ki_read = true; g_focus_first = true; g_snd = Snd::Off; } } }
        if (!r.n.all.empty()) section("Versions");
        for (auto &v : r.n.all) {
            const bool cur_v = v.version == r.n.have; std::string l = v.version + (cur_v ? "  ·  in use" : ""), d = v.date + (v.size ? "  ·  " + size_mb(v.size) : "") + (v.builds.empty() ? "" : "  ·  for update " + v.builds) + (v.status.empty() ? "" : "  ·  " + v.status) + (v.too_new ? "  ·  needs a newer Peanuts Native" : "");
            KitVersion vv = v; std::string gn = r.g.name; ImGui::PushID(v.version.c_str());
            link_row(l.c_str(), d, w, [vv, gn, cur_v] { if (cur_v || g_kig.state) return; if (vv.too_new) { message("Not yet", "This kit needs a newer Peanuts Native. It will be offered after an update of this app."); return; }
                confirm("Use version " + vv.version + "?", gn + "\n" + vv.date + (vv.size ? ", " + size_mb(vv.size) : "") + "\n\nIt is used from the game's next build.", "Download", [vv] { kits_start({vv}, true); }); }); ImGui::PopID();
        }
        if (!r.n.all.empty() && !r.n.all[0].changes.empty()) { section("What changed"); auto &cs = r.n.all[0].changes;
            for (size_t i = 0; i < cs.size();) { std::string head = cs[i].first, first = cs[i].second, all; size_t k = i; for (; k < cs.size() && cs[k].first == head; k++) all += (all.empty() ? "" : "\n\n") + cs[k].second;
                if (k - i > 1) first += "  (+" + std::to_string(k - i - 1) + ")"; ImGui::PushID((int)i); link_row(head.c_str(), first, w, [head, all] { message(head, all); }); ImGui::PopID(); i = k; } }
    } else if (!single) {
        ImGui::Dummy(ImVec2(0, px(8)));
        if (toggle_row("Look for new build kits", "Reads the project's signed list twice a day and marks what is new here. Which games you have is not sent, and nothing is downloaded until you say so", C.get("kit_updates", "1") == "1", w)) C.set("kit_updates", C.get("kit_updates", "1") == "1" ? "0" : "1");
        if (!g_ki.empty()) section("Your games");
        for (auto &r : g_ki) { std::string tid = r.g.tid; ImGui::PushID(tid.c_str());
            link_row(r.g.name.c_str(), r.n.update ? (r.n.have.empty() ? "New: " : "New version: ") + r.n.all[r.n.newest].version + (r.n.have.empty() ? "" : ", you have " + r.n.have) : (r.n.have.empty() ? "Needs a newer Peanuts Native" : r.n.have + (r.n.have == r.n.got ? "  ·  downloaded" : "")), w, [tid] { kits_open(tid); }); ImGui::PopID(); }
        if (!g_ki_more.empty()) { section("More games"); std::string l; for (auto &v : g_ki_more) l += (l.empty() ? "" : "\n") + v.name;
            link_row("Games that work with a kit", std::to_string(g_ki_more.size()) + (g_ki_more.size() == 1 ? " game" : " games") + " newer than this version of the app. Put one in your games folder and its kit is offered here", w, [l] { message("Games that work with a kit", l); }); }
    }
    ImGui::Dummy(ImVec2(0, px(40))); ImGui::EndChild(); if (back_pressed()) { back(); if (single) { g_ki_tid.clear(); g_ki_read = true; } } hints({{"A", "Select"}, {"B", "Back"}});
}

// ---------- Where you left off: the player's note, the last session and the saves of before (journal.cpp) ----------
static void session_graph(ImDrawList *dl, const Session &s, ImVec2 a, ImVec2 b) {   // the frame rate over the session, its lowest of each stretch
    float top = 30; for (float v : s.line) top = std::max(top, v); top = top <= 32 ? 35 : top <= 63 ? 66 : top * 1.08f; const float l = a.x + px(52), n = (float)std::max<size_t>(s.line.size() - 1, 1); auto y = [&](float v) { return b.y - (b.y - a.y) * std::clamp(v / top, 0.f, 1.f); };
    for (int g : {30, 60}) if ((float)g < top) { dl->AddLine(ImVec2(l, y((float)g)), ImVec2(b.x, y((float)g)), alpha(C_FAINT, 0.35f), px(1)); text_at(dl, F_REG, 18, ImVec2(a.x, y((float)g) - px(11)), C_FAINT, std::to_string(g).c_str()); }
    dl->AddLine(ImVec2(l, b.y), ImVec2(b.x, b.y), alpha(C_FAINT, 0.35f), px(1)); if (s.line.size() < 2) return;
    std::vector<ImVec2> p; for (size_t i = 0; i < s.line.size(); i++) p.push_back(ImVec2(l + (b.x - l) * (float)i / n, y(s.line[i])));
    const ImDrawListFlags fl = dl->Flags; dl->Flags &= ~ImDrawListFlags_AntiAliasedFill;   // no seams between the stretches
    for (size_t i = 0; i + 1 < p.size(); i++) { const float x0 = floorf(p[i].x), x1 = floorf(p[i + 1].x); ImVec2 q[4] = {ImVec2(x0, p[i].y), ImVec2(x1, p[i + 1].y), ImVec2(x1, b.y), ImVec2(x0, b.y)}; dl->AddQuadFilled(q[0], q[1], q[2], q[3], alpha(C_ACCENT, 0.16f)); }
    dl->Flags = fl; dl->AddPolyline(p.data(), (int)p.size(), C_ACCENT_SOFT, 0, px(3));
}
static void screen_journal() {
    Game g; if (!find_game(g_sel_tid, g)) { back(); return; } topbar(("Where you left off · " + g.name).c_str()); static Session s; static std::vector<SavePoint> pts; static char note[400]; static std::string at, shown; static bool typing = false;
    if (g_jo_read || at != g.tid) { at = g.tid; g_jo_read = false; s = session_of(g.tid); pts = timeline_of(g.tid); snprintf(note, sizeof note, "%s", s.note.c_str()); shown.clear(); g_focus_first = true; for (auto &t : g_shot_tex) if (t.second) g_tex_gone.push_back(t.second); g_shot_tex.clear(); }
    float w = page_begin("journal"); if (const char *sy = getenv("PNL_DEMO_SCROLL")) ImGui::SetScrollY(px((float)atof(sy))); ImDrawList *dl = ImGui::GetWindowDrawList(); bool loaded = false;
    auto pic = [&](const std::string &p) -> SDL_Texture * { if (p.empty()) return nullptr; auto t = g_shot_tex.find(p); if (t == g_shot_tex.end()) { if (loaded) return nullptr; loaded = true; Picture q; t = g_shot_tex.emplace(p, shot_load(p, 640, q) ? texture_of(q) : nullptr).first; } return t->second; };
    { ImVec2 p = ImGui::GetCursorScreenPos(); const float h = px(236), iw = (h - px(40)) * 16 / 9; glass(dl, p, ImVec2(p.x + w, p.y + h), px(24), C_CARD); ImVec2 a(p.x + px(20), p.y + px(20)), b(a.x + iw, a.y + h - px(40)); dl->AddRectFilled(a, b, C_BG, px(16));
      if (SDL_Texture *t = pic(s.picture)) fit_image(dl, t, a, b, px(16)); else draw_cover(dl, g, ImVec2((a.x + b.x) / 2 - (b.y - a.y) / 2, a.y), ImVec2((a.x + b.x) / 2 + (b.y - a.y) / 2, b.y), px(16));
      const float x = b.x + px(32), tw = p.x + w - px(24) - x; PlayRecord r = play_record(g.tid);
      text_at(dl, F_SEMI, 30, ImVec2(x, p.y + px(24)), C_TEXT, s.ended ? (play_time_text(s.seconds) + ", " + play_last_text(s.ended)).c_str() : r.last ? ("Last played " + play_last_text(r.last)).c_str() : "Not played yet");
      std::string d = s.note.empty() ? (s.ended ? "Write yourself a note below: what you were doing, where to go next." : "After you play, this shows your last picture, how long you played and how it ran.") : s.note;
      text_at(dl, F_REG, 23, ImVec2(x, p.y + px(72)), s.note.empty() ? C_DIM : C_TEXT, d.c_str(), tw); ImGui::Dummy(ImVec2(w, h)); ImGui::Dummy(ImVec2(0, px(6))); }
    ImGui::PushFont(F_REG, px(25)); ImGui::SetNextItemWidth(w); ImGui::InputTextWithHint("##note", "Your note for next time", note, sizeof note); typing = ImGui::IsItemActive(); if (ImGui::IsItemDeactivatedAfterEdit()) { session_note(g.tid, note); s.note = trim(note); g_snd = Snd::On; } ImGui::PopFont();   // (never focused by itself: that would open the keyboard)
    if (s.ended && s.avg > 0) {
        section("Last session"); char a1[64], b1[64]; snprintf(a1, sizeof a1, "%.0f", s.avg); snprintf(b1, sizeof b1, "%.0f", s.low);
        std::vector<std::pair<std::string, std::string>> k = {{a1, "average fps"}, {b1, "fps at its lowest"}, {std::to_string(s.dips), s.dips == 1 ? "clear dip" : "clear dips"}}; if (s.temp) k.push_back({std::to_string(s.temp) + "\xC2\xB0""C", "hottest"});
        if (s.batt0 >= 0 && !s.plugged && s.batt0 > s.batt1) k.push_back({std::to_string(s.batt0 - s.batt1) + "%", "battery used"});
        ImVec2 p = ImGui::GetCursorScreenPos(); const float h = px(300); if (nav_button("session", ImVec2(w, h))) g_snd = Snd::None; focus_here(); glass(dl, p, ImVec2(p.x + w, p.y + h), px(24), C_CARD); if (lit()) dl->AddRect(p, ImVec2(p.x + w, p.y + h), alpha(C_ACCENT, 0.8f), px(24), 0, px(2));
        const float cw = (w - px(48)) / (float)k.size(); for (size_t i = 0; i < k.size(); i++) { text_at(dl, F_DISP, 40, ImVec2(p.x + px(28) + cw * (float)i, p.y + px(18)), C_TEXT, k[i].first.c_str()); text_at(dl, F_REG, 20, ImVec2(p.x + px(28) + cw * (float)i, p.y + px(70)), C_DIM, k[i].second.c_str()); }
        session_graph(dl, s, ImVec2(p.x + px(28), p.y + px(118)), ImVec2(p.x + w - px(28), p.y + h - px(24))); ImGui::Dummy(ImVec2(0, px(2)));
        if (s.before > 0 && s.avg > 0) { double df = s.avg - s.before; char t[96]; if (df > 1 || df < -1) snprintf(t, sizeof t, "%.0f fps %s than the session before it", df < 0 ? -df : df, df > 0 ? "faster" : "slower"); else snprintf(t, sizeof t, "As fast as the session before it"); ImGui::PushFont(F_REG, px(21)); ImGui::PushStyleColor(ImGuiCol_Text, v4(C_DIM)); ImGui::TextUnformatted(t); ImGui::PopStyleColor(); ImGui::PopFont(); }
    }
    section("Save timeline"); const std::string tid = g.tid;
    if (toggle_row("Keep a copy when the game saves", "The newest 10, each with a picture where the engine can take one. They start again from that save, not from the exact moment", timeline_on(tid), w)) C.set(tid + ".save_timeline", timeline_on(tid) ? "0" : "1");
    if (!(s.ended && s.avg > 0)) focus_here();
    if (pts.empty()) detail_row("No copies yet", "They appear here after the game has saved while you play", w);
    SavePoint sel; bool any = false;
    for (auto &q : pts) {
        ImVec2 p = ImGui::GetCursorScreenPos(); const float h = px(126); ImGui::PushID(q.name.c_str()); bool pressed = nav_button("point", ImVec2(w, h)); if (ImGui::IsItemFocused()) { sel = q; any = true; } const bool on = lit(); const bool vis = ImGui::IsItemVisible(); ImGui::PopID(); row_bg(dl, p, ImVec2(p.x + w, p.y + h), on);
        ImVec2 a(p.x + px(14), p.y + px(12)), b(a.x + (h - px(24)) * 16 / 9, p.y + h - px(12)); dl->AddRectFilled(a, b, C_BG, px(12)); if (vis) { if (SDL_Texture *t = pic(q.picture)) fit_image(dl, t, a, b, px(12)); else if (q.picture.empty()) text_mid(dl, F_REG, 19, ImVec2((a.x + b.x) / 2, (a.y + b.y) / 2 - px(12)), C_FAINT, "No picture"); }
        char c[48]; time_t tt = (time_t)q.time; tm lt; localtime_r(&tt, &lt); strftime(c, sizeof c, "%H:%M", &lt); std::string day = play_last_text(q.time), t = day.empty() ? c : day + ", " + c; t[0] = (char)toupper((unsigned char)t[0]);
        text_at(dl, F_SEMI, 26, ImVec2(b.x + px(26), p.y + px(28)), C_TEXT, t.c_str()); long long in = atoll(q.session.c_str()); text_at(dl, F_REG, 21, ImVec2(b.x + px(26), p.y + px(70)), C_DIM, (std::string(q.kept ? "Kept for good  ·  " : "") + (in < 60 ? "at the start of a session" : play_time_text(in) + " into a session")).c_str());
        chevron(dl, ImVec2(p.x + w - px(38), p.y + h / 2), px(9), 1, on ? C_TEXT : C_FAINT);
        if (pressed) { SavePoint c2 = q; confirm("Go back to this save?", t + "\n\nThe game starts from this save the next time you play. The save you have now is backed up first (Game settings, Saves).", "Go back to it", [tid, c2] { std::string m; bool ok = timeline_restore(tid, c2, m); message(ok ? "You are back at that save" : "Not restored", m); g_jo_read = true; }); }
    }
    ImGui::Dummy(ImVec2(0, px(40))); ImGui::EndChild();
    if (any && !g_message_open && pad_pressed(ImGuiKey_GamepadFaceLeft)) confirm("Delete this copy?", "Your save itself stays as it is.", "Delete", [sel] { timeline_remove(sel); g_jo_read = true; });
    if (any && !g_message_open && pad_pressed(ImGuiKey_GamepadFaceUp)) { timeline_keep(sel, !sel.kept); for (auto &q : pts) if (q.name == sel.name) q.kept = !sel.kept; g_snd = sel.kept ? Snd::Off : Snd::On; }
    if (back_pressed() && !typing) { shots_free(true); g_jo_read = true; back(); } if (any) hints({{"A", "Go back to it"}, {"Y", sel.kept ? "Don't keep" : "Keep for good"}, {"X", "Delete"}, {"B", "Back"}}); else hints({{"A", "Select"}, {"B", "Back"}});
}

// ---------- Change buttons: what each button of the controller is in this game ----------
static void screen_buttons() {
    Game g; if (!find_game(g_sel_tid, g)) { back(); return; } topbar(("Buttons · " + g.name).c_str()); float w = page_begin("buttons"); if (const char *sy = getenv("PNL_DEMO_SCROLL")) ImGui::SetScrollY(px((float)atof(sy)));
    const bool labels = C.game(g.tid, "layout", "switch") == "xbox"; auto m = pad_map_of(g.tid); auto shown = [](const std::string &id) { for (auto &t : pad_targets()) if (t.first == id) return t.second; return id; };
    ImGui::PushFont(F_REG, px(21)); ImGui::PushStyleColor(ImGuiCol_Text, v4(C_DIM)); ImGui::TextWrapped("Pick what each button is on the Switch in this game. The in-game menu (Start + Select) keeps its own buttons. Used from the next time you play."); ImGui::PopStyleColor(); ImGui::PopFont();
    if (!m.empty()) { if (big_button("Put them all back", px(400))) for (auto &b : pad_buttons()) pad_map_set(g.tid, b.id, ""); focus_here(); }
    const char *heads[] = {"Buttons", "Shoulders and triggers", "Sticks, Start and Select", "D-pad"}; int k = 0;
    for (auto &b : pad_buttons()) {
        if (k % 4 == 0) section(heads[k / 4]); k++;
        const std::string def = labels ? b.is_labels : b.is; std::vector<std::pair<std::string, std::string>> o; for (auto &t : pad_targets()) o.push_back({t.first == def ? "" : t.first, t.second + (t.first == def ? " (as usual)" : "")});
        std::string v = m.count(b.id) ? m[b.id] : ""; if (v == def) v = "";
        if (choice_row(b.name, v.empty() ? nullptr : ("Usually " + shown(def)).c_str(), o, v, w)) pad_map_set(g.tid, b.id, v);
        if (m.empty()) focus_here();
    }
    if (!aw_mode(g)) {
        section("Press by itself"); ImGui::PushFont(F_REG, px(21)); ImGui::PushStyleColor(ImGuiCol_Text, v4(C_DIM)); ImGui::TextWrapped("Turbo presses a button again and again while you hold it. Stays pressed keeps it down until you press it again. A game at 30 fps can miss some of the fastest presses."); ImGui::PopStyleColor(); ImGui::PopFont();
        for (auto &b : pad_buttons()) { if (!strncmp(b.id, "DPAD", 4) || !strcmp(b.id, "BUTTON_START") || !strcmp(b.id, "BUTTON_SELECT")) continue;
            std::string v = turbo_of(g.tid, b.id); ImGui::PushID(b.id); if (choice_row((std::string(b.name) + "##t").c_str(), nullptr, {{"", "Normal"}, {"5", "Turbo, slow"}, {"8", "Turbo"}, {"12", "Turbo, fast"}, {"stay", "Stays pressed"}}, v, w)) turbo_set(g.tid, b.id, v); ImGui::PopID(); }
    }
    ImGui::Dummy(ImVec2(0, px(40))); ImGui::EndChild(); if (back_pressed()) back(); hints({{"A", "Change"}, {"Left/Right", "Change"}, {"B", "Back"}});
}

static void fonts_load() {
    ImGuiIO &io = ImGui::GetIO(); std::string fd = P.share + "/fonts/";
    F_REG = io.Fonts->AddFontFromFileTTF((fd + "Inter-Regular.ttf").c_str(), 26.f);
    F_SEMI = io.Fonts->AddFontFromFileTTF((fd + "Inter-SemiBold.ttf").c_str(), 26.f);
    F_DISP = io.Fonts->AddFontFromFileTTF((fd + "InterDisplay-Bold.ttf").c_str(), 40.f);
    if (!F_REG) F_REG = io.Fonts->AddFontDefault(); if (!F_SEMI) F_SEMI = F_REG; if (!F_DISP) F_DISP = F_SEMI;
}
#include "ui_more.inc"
#include "ui_mods.inc"

// ---------- --launch <title id>: straight into a built game, no launcher window (what Steam shortcuts run) ----------
static volatile pid_t g_direct_pid = -1;
static void direct_forward(int sig) { if (g_direct_pid > 0) kill(-g_direct_pid, sig == SIGINT ? SIGTERM : sig); }
static int launch_direct(std::string tid) {
    for (auto &c : tid) c = (char)toupper((unsigned char)c);
    auto box = [](const std::string &title, const std::string &text) { fprintf(stderr, "%s: %s\n", title.c_str(), text.c_str()); SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, title.c_str(), text.c_str(), nullptr); };
    Game g; g.tid = tid; g.cat = CAT.find(tid); g.name = g.cat ? g.cat->name : tid;
    refresh_build(g);
    if (!g.built_version.empty()) g.version = (uint32_t)strtoul(g.built_version.c_str(), nullptr, 10);
    // Playing an installed pack only needs read access to the bundled tools.
    // A Steam shortcut may be the first launch since an update.
    P.engine = P.engine_src;
    if (!is_file(P.engine + "/pnl_tool.py")) { box("Peanuts Native", "Launch helper missing from the AppImage."); return 1; }
    if (g.pack_dir.empty()) { box("Peanuts Native", "Game " + tid + " is not built. Open Peanuts Native and build it first."); return 1; }
    if (C.get("launch_screen", "1") == "1") launch_picture_alone(g);
    std::string log, err;
    pid_t pid = play_start(g, log, err);
    if (pid < 0) { box("The game could not start", err); return 1; }
    g_direct_pid = pid;
    struct sigaction sa = {}; sa.sa_handler = direct_forward; sigemptyset(&sa.sa_mask);
    sigaction(SIGTERM, &sa, nullptr); sigaction(SIGINT, &sa, nullptr); sigaction(SIGHUP, &sa, nullptr);
    int rc = 0; double t0 = (double)SDL_GetTicks() / 1000;
    while (!play_poll(pid, rc)) usleep(100000);
    if (std::string mem = play_memory_note(); !mem.empty()) {
        box("The game closed: the memory ran out", "It was closed before the whole system froze." + (mem == "?" ? std::string() : "\n\nWhat held the most memory: " + mem + ".") +
            "\n\nClose the web browser, Discord and other programs, or restart the handheld and start the game first.\n\nFull log: " + log);
        return rc;
    }
    if (rc != 0 && rc != 143 && rc != 130 && rc != 128 + SIGTERM) {
        std::string tail = read_file(log, 8 << 20); auto lines = split(tail, '\n'); std::string last;
        for (size_t i = lines.size() > 12 ? lines.size() - 12 : 0; i < lines.size(); i++) last += lines[i] + "\n";
        box((double)SDL_GetTicks() / 1000 - t0 < 15 ? "The game did not start" : "The game stopped", "Exit code " + std::to_string(rc) + ". The end of its log:\n\n" + last + "\nFull log: " + log);
    }
    return rc;
}

// ---------- main ----------
int main(int argc, char **argv) {
    P.init(); C.load(); builds_root_check(); CAT.load(P.share + "/catalog.tsv"); CAT.load_s2(); CAT.load_extra(provisional_dir()); kits_catalog();
    std::string launch;   // --launch <title id> [--profile <name>]: with several players and none named, "Who's playing?" comes first
    for (int i = 1; i < argc; i++) if (!strcmp(argv[i], "--profile") && (i + 1 >= argc || !player_force(argv[i + 1]))) {
        std::string names; for (auto &p : players()) names += (names.empty() ? "" : ", ") + p.label();
        std::string t = std::string("No player is called \"") + (i + 1 < argc ? argv[i + 1] : "") + "\". The players are: " + names + ".";
        fprintf(stderr, "%s\n", t.c_str()); SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "Peanuts Native", t.c_str(), nullptr); return 1;   // not somebody else's save
    }
    for (int i = 1; i + 1 < argc; i++) if (!strcmp(argv[i], "--launch")) { launch = argv[i + 1]; if (!player_ask()) return launch_direct(launch); g_launch_mode = true;
        std::string tid = launch; for (auto &c : tid) c = (char)toupper((unsigned char)c); if (auto *e = CAT.find(tid)) g_who_game = e->name; break; }
    for (int i = 1; i < argc; i++) if (!strcmp(argv[i], "--check-update")) {   // from a terminal: what the newest release is
        UpdateInfo u; std::string why;
        if (!update_check(u, why)) { printf("could not check: %s\n", why.c_str()); return 1; }
        printf("newest: %s (you have %s)%s\n%s\nsha256: %s\nsize: %llu\n", u.version.c_str(), P.version.c_str(), version_newer(u.version, P.version) ? ": an update" : "", u.url.c_str(), u.sha_url.c_str(), (unsigned long long)u.size);
        return 0;
    }
    for (int i = 1; i + 1 < argc; i++) if (!strcmp(argv[i], "--add-to-steam")) {   // from a terminal: peanuts-native --add-to-steam <title id> (a running Steam adds it itself)
        std::string tid = argv[i + 1]; for (auto &c : tid) c = (char)toupper((unsigned char)c);
        Game g; g.tid = tid; g.cat = CAT.find(tid); g.name = g.cat ? g.cat->name : tid; refresh_build(g);
        if (const char *n = getenv("PNL_STEAM_NAME")) g.name = n;
        std::string msg; std::atomic<bool> stop{false}; bool ok = steam_running() ? steam_add_live(g, msg, stop) == 0 : steam_add(g, msg); printf("%s\n", msg.c_str()); return ok ? 0 : 1;
    }
    bool windowed = C.on("launcher_windowed", false);
    for (int i = 1; i < argc; i++) { if (!strcmp(argv[i], "--windowed")) windowed = true; if (!strcmp(argv[i], "--fullscreen")) windowed = false; }
    SDL_SetHint(SDL_HINT_APP_NAME, "Peanuts Native");
    SDL_SetHint(SDL_HINT_APP_ID, "io.github.peanuts_native.linux");
    SDL_SetHint(SDL_HINT_VIDEO_WAYLAND_SCALE_TO_DISPLAY, "1");
    if (steam_game_mode() && low_wanted()) SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");   // the window on the bottom screen may hold the focus
    if (!SDL_Init(SDL_INIT_VIDEO | SDL_INIT_GAMEPAD | SDL_INIT_EVENTS)) { fprintf(stderr, "SDL: %s\n", SDL_GetError()); return 1; }
    int nd = 0; SDL_DisplayID *ds = SDL_GetDisplays(&nd); SDL_Rect db = {0, 0, 1920, 1080}; if (ds && nd) SDL_GetDisplayBounds(ds[0], &db);
    if (ds && nd) if (const SDL_DisplayMode *m = SDL_GetDesktopDisplayMode(ds[0]); m && m->refresh_rate >= 30 && m->refresh_rate <= 240) g_display_hz = (int)(m->refresh_rate + 0.5f);
    SDL_free(ds);
    W = SDL_CreateWindow("Peanuts Native", windowed ? 1600 : db.w, windowed ? 900 : db.h, SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY | (windowed ? 0 : SDL_WINDOW_FULLSCREEN));
    if (!W) { fprintf(stderr, "window: %s\n", SDL_GetError()); return 1; }
    R = SDL_CreateRenderer(W, nullptr);
    if (!R) { fprintf(stderr, "renderer: %s\n", SDL_GetError()); return 1; }
    SDL_SetRenderVSync(R, 1);
    if (std::string icon = P.share + "/peanuts-native.png"; is_file(icon)) { int w, h, n; unsigned char *p = stbi_load(icon.c_str(), &w, &h, &n, 4); if (p) { SDL_Surface *s = SDL_CreateSurfaceFrom(w, h, SDL_PIXELFORMAT_ABGR8888, p, w * 4); SDL_SetWindowIcon(W, s); SDL_DestroySurface(s); stbi_image_free(p); } }
    IMGUI_CHECKVERSION(); ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO(); io.IniFilename = nullptr; io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
    io.ConfigNavCursorVisibleAuto = true;
    fonts_load();
    ImGui_ImplSDL3_InitForSDLRenderer(W, R); ImGui_ImplSDLRenderer3_Init(R);
    ImGui_ImplSDL3_SetGamepadMode(ImGui_ImplSDL3_GamepadMode_AutoAll, nullptr, 0);
    int last_h = 0;
    if (g_launch_mode) go(Screen::Who);
    else if (!engine_ok()) go(Screen::Prepare);
    else if (!keys_ok() || !is_dir(C.get("games_dir"))) go(Screen::Setup);
    else { go(Screen::Library); LIB.rescan(); }
    if (!g_launch_mode && C.get("update_check", "1") == "1" && !getenv("PNL_DEMO")) update_check_async();
    if (!g_launch_mode && !getenv("PNL_DEMO")) { rustendo_watch(); game_updates_watch(); companions_watch(); kits_watch(); logs_shrink_async(); }
    std::string why; if (!g_launch_mode && !tools_ok(&why) && !getenv("PNL_DEMO")) message("Peanuts Native is incomplete", why + "\n\nDownload the AppImage again.");
    // ---- screenshot hooks for the build machine's checks: PNL_SHOT=<file.bmp> after PNL_SHOT_FRAMES frames; PNL_DEMO=1 fills the library with sample games ----
    const char *shot = getenv("PNL_SHOT"); int shot_frames = getenv("PNL_SHOT_FRAMES") ? atoi(getenv("PNL_SHOT_FRAMES")) : 30, frame = 0;
    if (getenv("PNL_DEMO")) {
        std::lock_guard<std::mutex> l(LIB.mu); LIB.games.clear(); int i = 0;
        for (auto &kv : CAT.by_tid) {
            Game g; g.tid = kv.first; g.name = kv.second.name; g.cat = &kv.second; g.base = "/games/" + g.name + ".nsp";
            g.version = kv.second.builds.empty() ? 0 : kv.second.builds.back().second; g.version_supported = true;
            g.state = i % 5 == 0 ? GameState::Ready : i % 7 == 3 ? GameState::NeedsRebuild : GameState::NeedsBuild;
            if (const char *icons = getenv("PNL_DEMO_ICONS")) {
                g.icon_path = std::string(icons) + "/" + g.tid + ".png";
                if (!is_file(g.icon_path)) g.icon_path = std::string(icons) + "/" + std::to_string(i % 6) + ".png";
            }
            LIB.games.push_back(g); if (++i >= 14) break;
        }
        Game u; u.tid = "0100ABCD12340000"; u.name = "A Game Without a Profile"; u.base = "/games/x.nsp"; LIB.games.push_back(u);
        g_stack.clear(); go(Screen::Library);
        const char *sc = getenv("PNL_DEMO_SCREEN");
        if (sc && !strcmp(sc, "game")) { g_sel_tid = LIB.games[1].tid; go(Screen::Game); }
        if (sc && !strcmp(sc, "ready")) { g_sel_tid = LIB.games[0].tid; go(Screen::Game); }
        if (sc && !strcmp(sc, "settings")) go(Screen::Settings);
        if (const char *lp = getenv("PNL_DEMO_PLAYERS")) for (std::string w; (int)players().size() < atoi(lp);) if (!player_add("Player " + std::to_string(players().size() + 1), w)) break;
        if (sc && !strcmp(sc, "gsettings")) { g_sel_tid = LIB.games[0].tid; go(Screen::GameSettings); }
        if (sc && (!strcmp(sc, "queue") || !strcmp(sc, "queuerun"))) { go(Screen::Queue); g_queue_pick = {LIB.games[1].tid, LIB.games[2].tid};
            if (!strcmp(sc, "queuerun")) { g_queue_on = true; int st = 3; for (int k : {0, 1, 2, 3, 4}) g_queue.push_back({LIB.games[k].tid, LIB.games[k].name, "", st == 3 ? (st = 2, 3) : k == 1 ? 2 : k == 2 ? 1 : 0});
                g_queue_job = g_job = std::make_shared<Job>(); g_job->title = "Building"; g_job->running = true; g_job_tid = LIB.games[2].tid; g_job->progress = 0.62f; g_job->set_phase("Translating shaders (the longest step)"); } }
        if (sc && !strncmp(sc, "x-", 2)) { Game &q = LIB.games[0]; g_sel_tid = q.tid; std::string b = q.tid.substr(0, 12); for (int k = 1; k < 9; k++) { GameFile f; char t[20]; snprintf(t, sizeof t, "%016llX", strtoull(q.tid.c_str(), nullptr, 16) + 0x1000 + k); f.title = t; f.path = std::string("/games/x [") + t + "].nsp"; f.version = 0; f.size = 104857600ull * k; q.dlc_files.push_back(f); q.dlcs.push_back(f.path); } q.broken.push_back("/games/Broken pack [" + q.tid.substr(0, 12) + "].nsp"); q.new_dlc = 3; q.pack_dir = "/"; q.build_dir = "/tmp/x/" + q.tid;
            if (!strcmp(sc, "x-dlc")) go(Screen::Dlc); if (!strncmp(sc, "x-mod", 5)) { if (const char *n = getenv("PNL_DEMO_NAME")) q.name = n; if (const char *t = getenv("PNL_DEMO_TID")) g_sel_tid = q.tid = t; mods_open(q); if (const char *i = getenv("PNL_DEMO_MOD")) mods_go(i); if (!strcmp(sc, "x-modfind")) { mods_word_open(false); g_md.typed = "linkle"; } } if (!strcmp(sc, "x-check")) check_open(q, false); if (!strcmp(sc, "x-place")) place_open(q.tid); if (!strcmp(sc, "x-find")) { find_open(); g_find = "a"; } if (!strcmp(sc, "x-show")) go(Screen::Show); if (!strcmp(sc, "x-gshelves")) go(Screen::GameShelves); if (!strcmp(sc, "x-name")) { shelf_new_open(""); g_shelf_new = "rainy days"; } if (!strcmp(sc, "x-game")) go(Screen::Game); if (!strcmp(sc, "x-play")) { if (const char *t = getenv("PNL_DEMO_TID")) { q.tid = t; q.cat = CAT.find(t); if (q.cat) q.name = q.cat->name; refresh_build(q); g_sel_tid = t; } go(Screen::Game); start_play_go(q); } if (!strcmp(sc, "x-launch")) { g_lp_game = q; g_lp_n = -1000; } }
        if (sc && !strcmp(sc, "storage")) go(Screen::Storage);
        if (sc && !strcmp(sc, "shots")) { g_sel_tid = LIB.games[0].tid; go(Screen::Shots); }
        if (sc && !strcmp(sc, "shot")) { g_sel_tid = LIB.games[0].tid; g_shots = shots_of(g_sel_tid); go(Screen::Shot); }
        if (sc && !strcmp(sc, "covers")) { C.kv["library_view"] = "covers"; g_cov_tid = LIB.games[std::min<size_t>(3, LIB.games.size() - 1)].tid; }
        if (sc && !strncmp(sc, "best", 4)) { Game &q = LIB.games[0]; q.tid = !strcmp(sc, "best") ? "0100B1A00D8CE000" : "0100149019460000"; if (!strcmp(sc, "best")) C.kv[q.tid + ".safe_gfx"] = "1"; g_sel_tid = q.tid; go(Screen::Best); }
        if (sc && !strcmp(sc, "cheats")) { if (const char *pk = getenv("PNL_DEMO_PACK")) LIB.games[0].pack_dir = pk; g_sel_tid = LIB.games[0].tid; go(Screen::Cheats); }
        if (sc && !strcmp(sc, "buttons")) { g_sel_tid = LIB.games[0].tid; go(Screen::Buttons); }
        if (sc && !strcmp(sc, "setup")) { g_stack.clear(); go(Screen::Setup); }
        if (sc && !strcmp(sc, "who")) { g_who_game = LIB.games[0].name; go(Screen::Who); }
        if (sc && (!strcmp(sc, "companions") || !strcmp(sc, "companion"))) { if (const char *t = getenv("PNL_DEMO_TID")) LIB.games[0].tid = t; companions_open(!strcmp(sc, "companion") ? LIB.games[0].tid : ""); }
        if (sc && (!strcmp(sc, "kits") || !strcmp(sc, "kit"))) { if (const char *t = getenv("PNL_DEMO_TID")) LIB.games[0].tid = t; kits_open(!strcmp(sc, "kit") ? LIB.games[0].tid : ""); }
        if (sc && !strcmp(sc, "newgame")) { if (const char *t = getenv("PNL_DEMO_TID")) LIB.games.back().tid = t; g_sel_tid = LIB.games.back().tid; go(Screen::Game); }
        if (sc && !strcmp(sc, "journal")) { LIB.games[0].pack_dir = "/"; g_sel_tid = LIB.games[0].tid; go(Screen::Journal); }
        if (sc && !strcmp(sc, "players")) go(Screen::Players);
        if (sc && !strcmp(sc, "player")) { auto v = players(); player_open(&v.back(), (int)v.size()); }
        if (sc && !strcmp(sc, "pictures")) { auto v = players(); go(Screen::Players); player_open(&v.back(), (int)v.size()); go(Screen::Pictures); }
        if (sc && !strcmp(sc, "photo") && getenv("PNL_DEMO_PHOTO")) { auto v = players(); player_open(&v.back(), (int)v.size()); go(Screen::Pictures); photo_open(getenv("PNL_DEMO_PHOTO")); }
        if (sc && !strcmp(sc, "message")) confirm("Update Peanuts Native?", "Version 9.9.9 is available (you have " + P.version + ").\n\nIt downloads now and starts again when it is done.", "Update now", [] {});
        if (sc && !strcmp(sc, "miis")) go(Screen::Miis);
        if (sc && !strcmp(sc, "miiedit")) { g_miis = mii_load(); g_miis_loaded = true; if (g_miis.empty()) { g_miis.push_back(mii_default(0, "Christian")); g_miis.push_back(mii_random("Rex")); } g_mii_at = 0;
                                            mii_edit_open(0, g_miis[0]);
                                            if (const char *ts = getenv("PNL_DEMO_SECTION")) for (int i = 0; i < (int)mii_tabs().size(); i++) if (!strcmp(mii_tabs()[i].name, ts)) ed_set_tab(i); }
        if (sc && !strcmp(sc, "amiibo")) { g_amiibo_tid = "01006B601380E000"; for (auto &gg : LIB.games) if (gg.tid == "01006B601380E000") g_amiibo_tid = gg.tid; LIB.games[0].tid = g_amiibo_tid; go(Screen::Amiibo); }
        if (sc && !strcmp(sc, "amiiboadd")) { g_amiibo_tid = LIB.games[0].tid = "01006B601380E000"; go(Screen::AmiiboAdd); }
        if (sc && !strcmp(sc, "browser")) browse("Choose your games folder", "/usr", true, {}, [](const std::string &) {});
        if (sc && !strcmp(sc, "build")) {
            g_job = std::make_shared<Job>(); g_job->title = "Building " + LIB.games[2].name; g_job->running = true; g_job_tid = LIB.games[2].tid;
            g_job->started = std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count() - 754; g_job->set_phase("Translating shaders (the longest step)"); g_job->progress = 0.62f;
            for (auto *l : {"+ nximport_cli --keys prod.keys nup ...", "import: 6.2 GiB in 41.3s", "pack_android.py: rewriting main (12.4 MiB)", "shaders: 41,228 of 66,410 translated", "[RED] example: one shader was skipped"}) g_job->add_line(l);
            if (getenv("PNL_DEMO_QUEUE")) { g_queue_on = true; g_queue_job = g_job; g_queue = {{LIB.games[2].tid, LIB.games[2].name, "", 1}, {LIB.games[4].tid, LIB.games[4].name}, {LIB.games[6].tid, LIB.games[6].name}}; }
            go(Screen::Build);
            if (!strcmp(getenv("PNL_DEMO_DIM") ? getenv("PNL_DEMO_DIM") : "", "1")) g_dim = true;
        }
        if (sc && !strcmp(sc, "rebuild")) { LIB.games[3].pack_dir = "/demo"; LIB.games[3].state = GameState::NeedsRebuild; g_sel_tid = LIB.games[3].tid; go(Screen::Game); }
    }
    bool quit = false;
    while (!quit) {
        SDL_Event e;
        bool playing = g_play_pid > 0 && !g_lp_n;
        if (playing) {   // the game has the screen: wait for it quietly
            int rc;
            if (play_poll(g_play_pid, rc)) {
                double secs = ImGui::GetTime() - g_play_start; g_play_pid = -1;
                SDL_ShowWindow(W); SDL_RaiseWindow(W); g_focus_first = true; snd_playing(false);
                bool hang = false;
                { std::string t = read_file(g_play_log, 8 << 20); hang = t.find("GPU hang: the host exits") != std::string::npos || t.find("vk: GPU hang:") != std::string::npos; }
                std::string mem = play_memory_note();
                if (!mem.empty())
                    message("The game closed: the memory ran out", "It was closed before the whole system froze.\n\n" + (mem == "?" ? std::string() : "What held the most memory: " + mem + ".\n\n") +
                            "Close the web browser, Discord and other programs, or restart the handheld and start the game first. If it happens again, turn on RAM saver in the game's settings, or turn off its bottom screen companion, and send the log:\n\n" + g_play_log);
                else if (hang)   // the GPU stopped (the driver lost the device): the engine ends the game cleanly, so its exit code is 0
                    message("The game closed: the GPU stopped responding", "The graphics driver stopped answering after " + std::to_string((int)(secs / 60)) + " min, so the game could not go on (the log says \"GPU hang\").\n\n"
                            "Try another graphics driver: Settings › Graphics driver (Stable or Newest). If it happens again at the same place, send the log:\n\n" + g_play_log);
                else if (rc != 0 && rc != 143 && !(rc == 130)) {
                    std::string tail = read_file(g_play_log, 8 << 20); auto lines = split(tail, '\n'); std::string last;
                    for (size_t i = lines.size() > 14 ? lines.size() - 14 : 0; i < lines.size(); i++) last += lines[i] + "\n";
                    message(secs < 15 ? "The game did not start" : "The game stopped", "Exit code " + std::to_string(rc) + ". The end of its log:\n\n" + last + "\nFull log: " + g_play_log);
                }
            }
            while (SDL_PollEvent(&e)) if (e.type == SDL_EVENT_QUIT) quit = true;
            if (g_play_pid > 0) { if (!(g_queue_job && g_queue_job->cancelled)) queue_tick(); SDL_Delay(100); continue; }   // the queue goes on while a game plays; a build stopped to make room for it waits until it has ended
        }
        while (SDL_PollEvent(&e)) {
            if (g_dim) {   // Screen off: the first button, key, click or touch only wakes the screen
                bool input = e.type == SDL_EVENT_KEY_DOWN || e.type == SDL_EVENT_GAMEPAD_BUTTON_DOWN || e.type == SDL_EVENT_MOUSE_BUTTON_DOWN || e.type == SDL_EVENT_FINGER_DOWN ||
                             e.type == SDL_EVENT_MOUSE_WHEEL || (e.type == SDL_EVENT_GAMEPAD_AXIS_MOTION && (e.gaxis.value > 16000 || e.gaxis.value < -16000)) ||
                             (e.type == SDL_EVENT_MOUSE_MOTION && (std::fabs(e.motion.xrel) + std::fabs(e.motion.yrel) > 8));
                if (input) { g_dim = false; g_focus_first = true; continue; }
                if (e.type != SDL_EVENT_QUIT && e.type != SDL_EVENT_WINDOW_CLOSE_REQUESTED && e.type != SDL_EVENT_GAMEPAD_ADDED && e.type != SDL_EVENT_GAMEPAD_REMOVED &&
                    e.type != SDL_EVENT_KEY_UP && e.type != SDL_EVENT_GAMEPAD_BUTTON_UP && e.type != SDL_EVENT_MOUSE_BUTTON_UP) continue;
            }
            ImGui_ImplSDL3_ProcessEvent(&e);
            if (e.type == SDL_EVENT_QUIT) quit = true;
            if (e.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED && e.window.windowID == SDL_GetWindowID(W)) quit = true;
            if (e.type == SDL_EVENT_KEY_DOWN && e.key.key == SDLK_F11) SDL_SetWindowFullscreen(W, !(SDL_GetWindowFlags(W) & SDL_WINDOW_FULLSCREEN));
        }
        if (SDL_GetWindowFlags(W) & SDL_WINDOW_MINIMIZED) { SDL_Delay(50); continue; }
        if (g_quit_request) quit = true;
        if (g_dim) { take_finished_build(); queue_tick(); }   // the queue goes on in the dark
        if (g_dim) {   // black, a few frames a second; a faint line of where the build is, moving every minute so no pixel stays lit
            SDL_SetRenderDrawColor(R, 0, 0, 0, 255); SDL_RenderClear(R);
            ImGui_ImplSDLRenderer3_NewFrame(); ImGui_ImplSDL3_NewFrame(); ImGui::NewFrame();
            {   std::string t;
                if (g_job) { int pc = g_job->progress >= 0 ? (int)(g_job->progress * 100) : -1; Game jg;
                    t = (find_game(g_job_tid, jg) ? jg.name + "  " : std::string()) + (g_job->done ? (g_job->rc == 0 ? "done" : "stopped") : pc >= 0 ? std::to_string(pc) + " %" : "building");
                    if (int q = queue_left(); q > 1) t += "  ·  " + std::to_string(q - 1) + " queued"; }
                ImVec2 ds2 = io.DisplaySize; int slot = (int)(SDL_GetTicks() / 60000) % 7;
                ImGui::GetForegroundDrawList()->AddText(F_REG, px(20), ImVec2(px(60) + slot * ds2.x / 9, px(40) + slot * ds2.y / 9), IM_COL32(60, 60, 60, 255), t.c_str()); }
            ImGui::Render(); SDL_SetRenderScale(R, io.DisplayFramebufferScale.x, io.DisplayFramebufferScale.y);
            ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), R);
            if (shot && ++frame == shot_frames) { SDL_Surface *sf = SDL_RenderReadPixels(R, nullptr); if (sf) { SDL_SaveBMP(sf, shot); SDL_DestroySurface(sf); } quit = true; }
            SDL_RenderPresent(R);
            if (!shot) SDL_Delay(250);
            continue;
        }
        int ww, wh; SDL_GetRenderOutputSize(R, &ww, &wh);
        if (wh != last_h && wh > 0) {
            last_h = wh; S = std::max(0.6f, wh / 1080.f);
            int lw, lh; SDL_GetWindowSize(W, &lw, &lh); float dens = lh > 0 ? (float)wh / (float)lh : 1.f; (void)dens;
            apply_style();
        }
        ImGui_ImplSDLRenderer3_NewFrame(); ImGui_ImplSDL3_NewFrame(); ImGui::NewFrame();
        if (io.MouseDelta.x || io.MouseDelta.y || io.MouseDown[0]) g_mouse = ImGui::GetFrameCount() > 5;   // a pointer left lying on a card does not light it beside the one the controller is on
        for (ImGuiKey k : {ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadDpadRight, ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadDpadDown, ImGuiKey_GamepadLStickLeft, ImGuiKey_GamepadLStickRight, ImGuiKey_GamepadLStickUp, ImGuiKey_GamepadLStickDown,
                           ImGuiKey_LeftArrow, ImGuiKey_RightArrow, ImGuiKey_UpArrow, ImGuiKey_DownArrow}) if (ImGui::IsKeyDown(k)) g_mouse = false;
        { static bool first = true; Uint64 t0 = SDL_GetTicks(); g_tone_soft = cur() == Screen::Game; sky_draw(); if (first && getenv("PNL_DEMO")) fprintf(stderr, "sky: %d ms\n", (int)(SDL_GetTicks() - t0)); first = false; }
        ImGui::SetNextWindowPos(ImVec2(0, 0)); ImGui::SetNextWindowSize(io.DisplaySize);
        ImGui::Begin("main", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBringToFrontOnFocus | ImGuiWindowFlags_NoSavedSettings);
        ImGui::PushFont(F_REG, px(26));
        static Screen last = Screen::Prepare;
        static size_t depth = 0;
        if (cur() != last) {
            last = cur();
            g_focus_first = true;
            restore_id = g_stack.size() < depth ? return_to[cur()] : 0;
            depth = g_stack.size();
        }
        take_finished_build(); storage_poll(); queue_tick(); report_poll(); cheats_poll(); companions_poll(); kits_poll(); mods_poll();
        switch (cur()) {
        case Screen::Prepare: screen_prepare(); break;
        case Screen::Setup: screen_setup(); break;
        case Screen::Library: screen_library(); break;
        case Screen::Game: screen_game(); break;
        case Screen::Build: screen_build(); break;
        case Screen::Settings: screen_settings(); break;
        case Screen::GameSettings: screen_game_settings(); break;
        case Screen::Browser: screen_browser(); break;
        case Screen::Log: screen_log(); break;
        case Screen::Miis: screen_miis(); break;
        case Screen::MiiEdit: screen_mii_edit(); break;
        case Screen::Amiibo: screen_amiibo(); break;
        case Screen::AmiiboAdd: screen_amiibo_add(); break;
        case Screen::Who: screen_who(); break;
        case Screen::Players: screen_players(); break;
        case Screen::PlayerEdit: screen_player_edit(); break;
        case Screen::Pictures: screen_pictures(); break;
        case Screen::PhotoCut: screen_photo_cut(); break;
        case Screen::Queue: screen_queue(); break;
        case Screen::Storage: screen_storage(); break;
        case Screen::Shots: screen_shots(); break;
        case Screen::Shot: screen_shot(); break;
        case Screen::Buttons: screen_buttons(); break;
        case Screen::Best: screen_best(); break;
        case Screen::Cheats: screen_cheats(); break;
        case Screen::Companions: screen_companions(); break;
        case Screen::Kits: screen_kits(); break;
        case Screen::Journal: screen_journal(); break;
        case Screen::Find: screen_find(); break;
        case Screen::Show: screen_show(); break;
        case Screen::GameShelves: screen_game_shelves(); break;
        case Screen::ShelfName: screen_shelf_name(); break;
        case Screen::Dlc: screen_dlc(); break;
        case Screen::Mods: screen_mods(); break;
        case Screen::ModPage: screen_mod_page(); break;
        case Screen::ModFind: screen_mod_find(); break;
        case Screen::Check: screen_check(); break;
        case Screen::Place: screen_place(); break;
        }
        // A removed item falls back to the page default on the next frame.
        restore_id = 0;
        drawing_message = true;
        draw_message();
        drawing_message = false;
        {   // the frame's sound: what was chosen, else the cursor's step
            static ImGuiID nav = 0; const ImGuiID now = ImGui::GetCurrentContext()->NavId; bool keys = false;
            for (ImGuiKey k : {ImGuiKey_GamepadDpadLeft, ImGuiKey_GamepadDpadRight, ImGuiKey_GamepadDpadUp, ImGuiKey_GamepadDpadDown, ImGuiKey_GamepadLStickLeft, ImGuiKey_GamepadLStickRight, ImGuiKey_GamepadLStickUp, ImGuiKey_GamepadLStickDown,
                               ImGuiKey_LeftArrow, ImGuiKey_RightArrow, ImGuiKey_UpArrow, ImGuiKey_DownArrow}) keys |= ImGui::IsKeyDown(k);
            if (now != nav && keys && g_snd == Snd::None && ImGui::GetTime() - g_snd_at > 0.05) g_snd = Snd::Move;
            nav = now; if (g_snd != Snd::None) { if (!shot) snd(g_snd); g_snd_at = ImGui::GetTime(); g_snd = Snd::None; }
        }
        // ImGui also binds Y to activation and X to window switching. Reserve
        // launcher shortcuts for the next frame before ImGui processes them.
        ImGuiID owner = ImGui::GetID("launcher shortcuts");
        if (cur() == Screen::Library || cur() == Screen::Browser || cur() == Screen::MiiEdit || cur() == Screen::Find || cur() == Screen::ShelfName)
            ImGui::SetKeyOwner(ImGuiKey_GamepadFaceUp, owner);
        ImGui::SetKeyOwner(ImGuiKey_GamepadFaceLeft, owner);
        if (!io.WantTextInput) ImGui::SetKeyOwner(ImGuiKey_GamepadFaceRight, owner);
        if (g_lp_n) launch_page(ImGui::GetForegroundDrawList(), io.DisplaySize, g_lp_game); else low_build();
        ImGui::PopFont();
        ImGui::End();
        ImGui::Render();
        SDL_SetRenderScale(R, io.DisplayFramebufferScale.x, io.DisplayFramebufferScale.y);
        SDL_SetRenderDrawColor(R, 12, 18, 30, 255); SDL_RenderClear(R);
        ImGui_ImplSDLRenderer3_RenderDrawData(ImGui::GetDrawData(), R);
        if (!g_lp_n) low_show();
        if (g_lp_n == 3) { SDL_Surface *sf = SDL_RenderReadPixels(R, nullptr); launch_picture_save(sf); SDL_DestroySurface(sf); }
        if (shot && ++frame == shot_frames) {
            SDL_Surface *sf = SDL_RenderReadPixels(R, nullptr);
            if (sf) { SDL_SaveBMP(sf, shot); SDL_DestroySurface(sf); }
            quit = true;
        }
        SDL_RenderPresent(R);
        if (g_lp_n) { if (g_lp_n == 3) { play_begin(g_lp_game); if (g_play_pid <= 0) g_lp_n = -1; } if (++g_lp_n > 4) { g_lp_n = 0; SDL_HideWindow(W); } }   // shown before the game starts, and once more under it
        for (auto *t : g_tex_gone) SDL_DestroyTexture(t);
        g_tex_gone.clear();
        if (g_launch_go || g_launch_end) quit = true;
    }
    if (g_job && g_job->running) g_job->cancel();
    low_stop(); if (g_low_dl) { IM_DELETE(g_low_dl); g_low_dl = nullptr; }
    ImGui_ImplSDLRenderer3_Shutdown(); ImGui_ImplSDL3_Shutdown(); ImGui::DestroyContext();
    snd_end(); SDL_DestroyRenderer(R); SDL_DestroyWindow(W); SDL_Quit();
    if (g_launch_go) return launch_direct(launch);
    return 0;
}
