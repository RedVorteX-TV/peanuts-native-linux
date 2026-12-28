// Peanuts Native for Linux: drawing and layout of Splatoon Raiders' companion (ci/aw/pnl_raiders.cpp): pictures and letters blended into the page's pixels, and rows and columns of
// them. All lengths are units: 472 across the Thor's lower screen.
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include "pnl_raiders_data.hpp"
#include <cmath>
#include <unordered_map>
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#include "pnl_stb_truetype.h"
#pragma GCC diagnostic pop

namespace raiders {
// ---------- pixels ----------
static uint32_t *PX; static int W, H; static float D = 1; static int CX0, CY0, CX1, CY1;   // D: pixels of a unit; the clip in pixels
static float TILT, TILT_X;   // what is drawn goes down by TILT for each pixel right of TILT_X (a plate hung askew)
static int sx_(float x) { return (int)std::lround(x * D); }
static int dy_(float px) { return TILT ? (int)std::lround((px - TILT_X) * TILT) : 0; }
static inline void put(int x, int y, uint32_t c, uint32_t a) {   // a: 0 to 255, over the colour's own alpha
    a = a * (c >> 24) / 255; if (!a) return;
    uint32_t k = a + (a >> 7), *d = &PX[(size_t)y * W + x], v = *d;
    *d = 0xff000000u | (((v & 0xff00ff) * (256 - k) + (c & 0xff00ff) * k) >> 8 & 0xff00ff) | (((v & 0xff00) * (256 - k) + (c & 0xff00) * k) >> 8 & 0xff00);
}
struct Rc { float x, y, w, h; Rc inset(float a) const { return {x + a, y + a, w - 2 * a, h - 2 * a}; } };
static void box(int x0, int y0, int x1, int y1, uint32_t c) { x0 = std::max(x0, CX0); y0 = std::max(y0, CY0); x1 = std::min(x1, CX1); y1 = std::min(y1, CY1); for (int y = y0; y < y1; y++) for (int x = x0; x < x1; x++) put(x, y, c, 255); }
static void round_rect(Rc r, float rad, uint32_t c) {
    float X0 = r.x * D, Y0 = r.y * D, X1 = (r.x + r.w) * D, Y1 = (r.y + r.h) * D, R = std::min(rad * D, std::min(X1 - X0, Y1 - Y0) / 2), cx = (X0 + X1) / 2, cy = (Y0 + Y1) / 2, hw = (X1 - X0) / 2 - R, hh = (Y1 - Y0) / 2 - R;
    for (int y = std::max(CY0, (int)Y0); y < std::min(CY1, (int)Y1 + 1); y++) for (int x = std::max(CX0, (int)X0); x < std::min(CX1, (int)X1 + 1); x++) {
        float qx = std::max(0.f, std::fabs((float)x + .5f - cx) - hw), qy = std::max(0.f, std::fabs((float)y + .5f - cy) - hh), v = R + .5f - std::sqrt(qx * qx + qy * qy); if (v > 0) put(x, y, c, v >= 1 ? 255 : (uint32_t)(v * 255)); }
}
static void segment(float x0, float y0, float x1, float y1, float w, uint32_t c) {   // a line with round ends
    x0 *= D; y0 *= D; x1 *= D; y1 *= D; float r = w * D / 2, dx = x1 - x0, dy = y1 - y0, l = std::max(1e-6f, dx * dx + dy * dy); int o = dy_((x0 + x1) / 2);
    for (int y = std::max(CY0 - o, (int)(std::min(y0, y1) - r)); y < std::min(CY1 - o, (int)(std::max(y0, y1) + r) + 2); y++) for (int x = std::max(CX0, (int)(std::min(x0, x1) - r)); x < std::min(CX1, (int)(std::max(x0, x1) + r) + 2); x++) {
        float px = (float)x + .5f - x0, py = (float)y + .5f - y0, t = std::max(0.f, std::min(1.f, (px * dx + py * dy) / l)), v = r + .5f - std::hypot(px - t * dx, py - t * dy); if (v > 0) put(x, y + o, c, v >= 1 ? 255 : (uint32_t)(v * 255)); }
}

// ---------- pictures: kept in the sizes they are drawn in ----------
struct Sized { PicP of, pic; unsigned used; };
static auto &SIZED = *new std::map<std::tuple<const Pic *, int, int, int>, Sized>; static size_t SIZED_B; static unsigned TURN;
static PicP turned(const PicP &p, float deg) {   // about its middle
    float a = deg * 3.14159265f / 180, c = std::cos(a), s = std::sin(a); auto o = std::make_shared<Pic>(); o->w = (int)std::ceil(std::fabs(c) * p->w + std::fabs(s) * p->h) + 2; o->h = (int)std::ceil(std::fabs(s) * p->w + std::fabs(c) * p->h) + 2; o->px.resize((size_t)o->w * o->h);
    auto at = [&](int x, int y) { return x < 0 || y < 0 || x >= p->w || y >= p->h ? 0u : p->px[(size_t)y * p->w + x]; };
    for (int y = 0; y < o->h; y++) for (int x = 0; x < o->w; x++) {
        float u = (float)x + .5f - (float)o->w / 2, v = (float)y + .5f - (float)o->h / 2, X = c * u + s * v + (float)p->w / 2 - .5f, Y = -s * u + c * v + (float)p->h / 2 - .5f; int i = (int)std::floor(X), j = (int)std::floor(Y); float f = X - (float)i, g = Y - (float)j;
        float q[4] = {(1 - f) * (1 - g), f * (1 - g), (1 - f) * g, f * g}, m[4] = {0, 0, 0, 0}; uint32_t e[4] = {at(i, j), at(i + 1, j), at(i, j + 1), at(i + 1, j + 1)};
        for (int k = 0; k < 4; k++) { float w = q[k] * (float)(e[k] >> 24); m[0] += w; m[1] += w * (float)(e[k] >> 16 & 255); m[2] += w * (float)(e[k] >> 8 & 255); m[3] += w * (float)(e[k] & 255); }
        if (m[0] >= .5f) o->px[(size_t)y * o->w + x] = (uint32_t)std::min(255.f, m[0] + .5f) << 24 | (uint32_t)std::min(255.f, m[1] / m[0] + .5f) << 16 | (uint32_t)std::min(255.f, m[2] / m[0] + .5f) << 8 | (uint32_t)std::min(255.f, m[3] / m[0] + .5f);
    }
    return o;
}
static PicP sized(const PicP &p, int w, int h, float deg = 0) {
    w = std::max(1, std::min(w, 4096)); h = std::max(1, std::min(h, 4096)); auto k = std::make_tuple(p.get(), w, h, (int)std::lround(deg * 10)); auto i = SIZED.find(k); if (i != SIZED.end()) { i->second.used = TURN; return i->second.pic; }
    if (SIZED_B > (48u << 20)) for (auto e = SIZED.begin(); e != SIZED.end();) { if (e->second.used + 1 < TURN) { SIZED_B -= e->second.pic->bytes(); e = SIZED.erase(e); } else ++e; }
    PicP s = p->w == w && p->h == h ? p : std::make_shared<const Pic>(shrunk(*p, w, h)); if (deg != 0) s = turned(s, deg); SIZED[k] = {p, s, TURN}; SIZED_B += s->bytes(); return s;
}
enum { AS_IS, TINTED, INKED };   // INKED: a drawing on white, printed on what is under it
static void blit(const Pic &s, int X, int Y, int how, uint32_t color) {
    uint32_t ca = how == TINTED ? 255 : color >> 24;
    for (int x = std::max(0, CX0 - X); x < std::min(s.w, CX1 - X); x++) {
        int o = Y + dy_((float)(X + x)); for (int y = std::max(0, CY0 - o); y < std::min(s.h, CY1 - o); y++) {
            uint32_t v = s.px[(size_t)y * s.w + x], a = v >> 24; if (!a) continue;
            if (how == TINTED) put(X + x, o + y, color, a);
            else if (how == AS_IS) put(X + x, o + y, v | 0xff000000u, a * ca / 255);
            else { uint32_t d = PX[(size_t)(o + y) * W + X + x], m = 0xff000000u; for (int b = 0; b < 24; b += 8) m |= (d >> b & 255) * (v >> b & 255) / 255 << b; put(X + x, o + y, m, a); }
        }
    }
}
static void pic(const PicP &p, Rc r, int how = AS_IS, uint32_t color = 0xffffffffu) { if (p) blit(*sized(p, sx_(r.w), sx_(r.h)), sx_(r.x), sx_(r.y), how, color); }
// Whole, in the middle of r; in: the edge left free, a part of r
static void whole(const PicP &p, Rc r, float in = 0, int how = AS_IS, uint32_t color = 0xffffffffu) {
    if (!p || p->w < 1 || p->h < 1) return;
    float k = std::min(r.w * (1 - 2 * in) / (float)p->w, r.h * (1 - 2 * in) / (float)p->h), w = (float)p->w * k, h = (float)p->h * k; pic(p, {r.x + (r.w - w) / 2, r.y + (r.h - h) / 2, w, h}, how, color);
}
static void askew(const PicP &p, float cx, float cy, float w, float h, float deg, uint32_t color) { if (!p) return; PicP s = sized(p, sx_(w), sx_(h), deg); blit(*s, sx_(cx) - s->w / 2, sx_(cy) - s->h / 2, TINTED, color); }
// p over all of r, cut at its longer side, in the shape of mask (null: r)
static void cover(const PicP &p, Rc r, const PicP &mask) {
    if (!p || p->w < 1 || p->h < 1) return;
    int X = sx_(r.x), Y = sx_(r.y), w = std::max(1, sx_(r.w)), h = std::max(1, sx_(r.h)); float k = std::max((float)w / (float)p->w, (float)h / (float)p->h); PicP s = sized(p, std::max(w, (int)std::lround((float)p->w * k)), std::max(h, (int)std::lround((float)p->h * k))), m = mask ? sized(mask, w, h) : nullptr; int ox = (s->w - w) / 2, oy = (s->h - h) / 2;
    for (int y = std::max(0, CY0 - Y); y < std::min(h, CY1 - Y); y++) for (int x = std::max(0, CX0 - X); x < std::min(w, CX1 - X); x++) { uint32_t v = s->px[(size_t)(y + oy) * s->w + x + ox], a = v >> 24; if (m) a = a * (m->px[(size_t)y * w + x] >> 24) / 255; if (a) put(X + x, Y + y, v | 0xff000000u, a); }
}
// p side by side over r in color, in the shape of mask
static void tiled(const PicP &p, Rc r, const PicP &mask, uint32_t color) {
    if (!p || !mask || p->w < 1 || p->h < 1) return;
    int X = sx_(r.x), Y = sx_(r.y), w = std::max(1, sx_(r.w)), h = std::max(1, sx_(r.h)); PicP m = sized(mask, w, h);
    for (int y = std::max(0, CY0 - Y); y < std::min(h, CY1 - Y); y++) for (int x = std::max(0, CX0 - X); x < std::min(w, CX1 - X); x++) { uint32_t a = (p->px[(size_t)(y % p->h) * p->w + x % p->w] >> 24) * (m->px[(size_t)y * w + x] >> 24) / 255; if (a) put(X + x, Y + y, color, a); }
}

// ---------- letters ----------
struct Font {
    Bytes data; stbtt_fontinfo f; float cap = .7f;   // cap: how high its capitals are, of its size
    static std::shared_ptr<Font> of(Bytes b) {
        auto o = std::make_shared<Font>(); o->data = std::move(b); int at = o->data.size() > 12 ? stbtt_GetFontOffsetForIndex(o->data.data(), 0) : -1; if (at < 0 || !stbtt_InitFont(&o->f, o->data.data(), at)) return nullptr;
        int x0, y0, x1, y1; if (stbtt_GetCodepointBox(&o->f, 'H', &x0, &y0, &x1, &y1)) { float c = (float)y1 * stbtt_ScaleForMappingEmToPixels(&o->f, 1); if (c > .3f && c < 1.2f) o->cap = c; }
        return o;
    }
    bool has(int cp) const { return stbtt_FindGlyphIndex(&f, cp) != 0; }
};
using FontP = std::shared_ptr<Font>;
enum Face { PLAIN, BIG, OWN, OWN_BOLD, FACES };   // the game's text and its large letters; this port's own (Barlow)
static FontP *const FT = new FontP[FACES];
struct Glyph { int x, y, w, h; std::vector<uint8_t> b; float adv; }; static auto &GLYPH = *new std::unordered_map<uint64_t, Glyph>;
static int next(const char *&s, const char *e) {
    uint32_t c = (uint8_t)*s++; int n = c >= 0xF0 ? 3 : c >= 0xE0 ? 2 : c >= 0xC0 ? 1 : 0; if (n) c &= 0x3F >> n; for (; n && s < e && ((uint8_t)*s & 0xC0) == 0x80; n--) c = c << 6 | ((uint8_t)*s++ & 63); return (int)c;
}
static Face face_for(Face f, int cp) { if (FT[f] && FT[f]->has(cp)) return f; for (Face k : {PLAIN, OWN}) if (FT[k] && FT[k]->has(cp)) return k; return OWN; }
static const Glyph &glyph(Face f, int cp, int px) {
    uint64_t k = (uint64_t)f << 40 | (uint64_t)px << 24 | (uint32_t)cp; auto i = GLYPH.find(k); if (i != GLYPH.end()) return i->second;
    if (GLYPH.size() > 6000) GLYPH.clear();
    Glyph g{}; const stbtt_fontinfo *t = &FT[f]->f; float sc = stbtt_ScaleForMappingEmToPixels(t, (float)px); int a, l, x1, y1; stbtt_GetCodepointHMetrics(t, cp, &a, &l); g.adv = (float)a * sc; stbtt_GetCodepointBitmapBox(t, cp, sc, sc, &g.x, &g.y, &x1, &y1); g.w = x1 - g.x; g.h = y1 - g.y;
    if (g.w > 0 && g.h > 0 && g.w < 1024 && g.h < 1024) { g.b.resize((size_t)g.w * g.h); stbtt_MakeCodepointBitmap(t, g.b.data(), g.w, g.h, g.w, sc, sc, cp); } else g.w = g.h = 0;
    return GLYPH[k] = std::move(g);
}
static const int TICK = 0x2713;   // drawn here: few letters have it
static float advance(Face f, int cp, float sz) { return cp == TICK ? sz * .8f : glyph(face_for(f, cp), cp, sx_(sz)).adv / D; }
static float wide(Face f, float sz, const str &s) { float x = 0; const char *p = s.data(), *e = p + s.size(); while (p < e) x += advance(f, next(p, e), sz); return x; }
static float cap_of(Face f) { return FT[f] ? FT[f]->cap : FT[OWN] ? FT[OWN]->cap : .7f; }
static void letters(Face f, float sz, float x, float base, const str &s, uint32_t c) {
    float px = x * D; const char *p = s.data(), *e = p + s.size(); int isz = sx_(sz);
    while (p < e) {
        int cp = next(p, e); if (cp == TICK) { float u = px / D; segment(u + sz * .1f, base - sz * .3f, u + sz * .28f, base - sz * .08f, sz * .13f, c); segment(u + sz * .28f, base - sz * .08f, u + sz * .66f, base - sz * .62f, sz * .13f, c); px += sz * .8f * D; continue; }
        const Glyph &g = glyph(face_for(f, cp), cp, isz); int X = (int)std::lround(px) + g.x, Y = sx_(base) + g.y + dy_(px + g.adv / 2);
        for (int y = std::max(0, CY0 - Y); y < std::min(g.h, CY1 - Y); y++) for (int i = std::max(0, CX0 - X); i < std::min(g.w, CX1 - X); i++) if (uint8_t v = g.b[(size_t)y * g.w + i]) put(X + i, Y + y, c, v);
        px += g.adv;
    }
}
// Words over lines of w; most: lines at most, the last one with an ellipsis (0: any)
static std::vector<str> wrapped(Face f, float sz, const str &s, float w, int most) {
    std::vector<str> o; const char *p = s.data(), *e = p + s.size(), *line = p, *fit = nullptr, *after = nullptr; float x = 0;
    while (p < e) {
        const char *q = p; int cp = next(p, e); if (cp == '\n') { o.emplace_back(line, q); line = p; x = 0; fit = nullptr; continue; }
        if (cp == ' ') { fit = q; after = p; } else if (cp >= 0x2E80 && q > line && !(cp >= 0x3001 && cp <= 0x3002) && cp != 0xFF01 && cp != 0xFF1F && cp != 0xFF0C && cp != 0x30FC) { fit = after = q; }   // (these may not begin a line)
        x += advance(f, cp, sz); if (x <= w + .01f || cp == ' ' || q == line) continue;
        if (!fit) { fit = after = q; }   // a word longer than the line
        o.emplace_back(line, fit); line = after; while (line < e && *line == ' ') line++;
        if (p < line) p = line;
        p = line; x = 0; fit = nullptr;
    }
    if (line < e || o.empty()) o.emplace_back(line, e);
    if (most > 0 && (int)o.size() > most) { str l = o[(size_t)most - 1]; o.resize((size_t)most); l += " "; for (;;) { while (!l.empty() && (l.back() == ' ' || ((uint8_t)l.back() & 0xC0) == 0x80)) l.pop_back(); if (l.empty() || wide(f, sz, l + "\xE2\x80\xA6") <= w) break; l.pop_back(); } 
        const str &whole_line = o.back(); size_t keep = l.size(); while (keep < whole_line.size() && ((uint8_t)whole_line[keep] & 0xC0) == 0x80) keep++; o.back() = whole_line.substr(0, keep) + "\xE2\x80\xA6"; if (wide(f, sz, o.back()) > w && !l.empty()) { while (!l.empty() && ((uint8_t)l.back() & 0xC0) == 0x80) l.pop_back(); if (!l.empty()) l.pop_back(); o.back() = l + "\xE2\x80\xA6"; } }
    return o;
}

// ---------- rows and columns ----------
static constexpr float UNSET = -3, WRAP = -2, MATCH = -1;
struct Node; using N = std::unique_ptr<Node>; using Paint = std::function<void(Rc)>;
struct Node {
    enum Kind { ROW, COL, TEXT, SIZED_, FRAME } kind;
    float w = UNSET, h = WRAP, weight = 0, ml = 0, mt = 0, mr = 0, mb = 0, pl = 0, pt = 0, pr = 0, pb = 0, minw = 0, minh = 0;   // its width and height, the space around it and in it
    bool middle = false, top = false, right = false, bottom = false;   // middle: what is in it (or its text) in the middle; top: a row's parts at the top; right, bottom: where a frame puts it
    float tilt = 0; Paint paint; std::function<void()> tap; std::vector<N> in;
    str s; float size = 15; uint32_t color = 0xffffffffu; Face face = PLAIN; int most = 0; std::vector<str> lines;
    float x = 0, y = 0, W = 0, H = 0;   // what it got
    float line() const { return size * (face == BIG ? 1.16f : 1.24f); }
};
static N make(Node::Kind k) { N n = std::make_unique<Node>(); n->kind = k; return n; }
static void measure(Node &n, float avail, bool exact) {
    if (n.w >= 0) { avail = n.w; exact = true; }
    avail = std::max(0.f, avail); float in = std::max(0.f, avail - n.pl - n.pr), W = 0, H = 0;
    if (n.kind == Node::TEXT) { n.lines = wrapped(n.face, n.size, n.s, in, n.most); for (auto &l : n.lines) W = std::max(W, wide(n.face, n.size, l)); H = n.line() * (float)n.lines.size(); }
    else if (n.kind == Node::ROW) {
        float left = in, share = 0; for (auto &c : n.in) { if (c->weight > 0) { share += c->weight; left -= c->ml + c->mr; continue; } measure(*c, std::max(0.f, left - c->ml - c->mr), false); left -= c->W + c->ml + c->mr; }
        for (auto &c : n.in) if (c->weight > 0) measure(*c, std::max(0.f, left) * c->weight / share, true);
        for (auto &c : n.in) { W += c->W + c->ml + c->mr; H = std::max(H, c->H + c->mt + c->mb); }
    } else if (n.kind == Node::COL) {
        for (int turn = exact ? 1 : 0; turn < 2; turn++) { if (turn && !exact) in = W; W = turn ? W : 0; H = 0; for (auto &c : n.in) { float a = in - c->ml - c->mr; measure(*c, a, turn && c->w != WRAP); W = std::max(W, c->W + c->ml + c->mr); H += c->H + c->mt + c->mb; } }
    } else if (n.kind == Node::FRAME) for (auto &c : n.in) { measure(*c, in - c->ml - c->mr, c->w == MATCH); H = std::max(H, c->H + c->mt + c->mb); }
    n.W = exact ? avail : std::min(avail, std::max(n.minw, W + n.pl + n.pr)); n.H = n.h >= 0 ? n.h : std::max(n.minh, H + n.pt + n.pb);
}
static void place(Node &n, float x, float y) {
    n.x = x; n.y = y; float in = n.H - n.pt - n.pb, wd = n.W - n.pl - n.pr;
    if (n.kind == Node::ROW) { float cx = x + n.pl, all = 0; for (auto &c : n.in) all += c->W + c->ml + c->mr; if (n.middle) cx += std::max(0.f, (wd - all) / 2); for (auto &c : n.in) { cx += c->ml; if (c->h == MATCH) c->H = in; place(*c, cx, y + n.pt + (n.top ? c->mt : c->mt + (in - c->H - c->mt - c->mb) / 2)); cx += c->W + c->mr; } }
    else if (n.kind == Node::COL) { float cy = y + n.pt, all = 0; for (auto &c : n.in) all += c->H + c->mt + c->mb; if (n.middle) cy += std::max(0.f, (in - all) / 2); for (auto &c : n.in) { cy += c->mt; place(*c, x + n.pl + c->ml + (n.middle ? (wd - c->ml - c->mr - c->W) / 2 : 0), cy); cy += c->H + c->mb; } }
    else if (n.kind == Node::FRAME) for (auto &c : n.in) place(*c, c->right ? x + n.W - n.pr - c->mr - c->W : x + n.pl + c->ml, c->bottom ? y + n.H - n.pb - c->mb - c->H : y + n.pt + c->mt);
}
struct Hit { Rc r; const std::function<void()> *tap; };
static void paint(Node &n, std::vector<Hit> &hits, float vy0, float vy1) {   // vy0, vy1: what is seen of the page
    if (n.y > vy1 || n.y + n.H < vy0) return;
    Rc r = {n.x, n.y, n.W, n.H}; if (n.paint) n.paint(r); float t = TILT, tx = TILT_X; if (n.tilt) { TILT = n.tilt; TILT_X = (n.x + n.W / 2) * D; }
    if (n.kind == Node::TEXT) { float lh = n.line(), y = n.y + n.pt + std::max(0.f, (n.H - n.pt - n.pb - lh * (float)n.lines.size()) / 2), cap = cap_of(n.face) * n.size; for (auto &l : n.lines) { float x = n.middle ? n.x + n.pl + (n.W - n.pl - n.pr - wide(n.face, n.size, l)) / 2 : n.x + n.pl; letters(n.face, n.size, x, y + (lh + cap) / 2, l, n.color); y += lh; } }
    if (n.tap) { float a = std::max(n.y, vy0), b = std::min(n.y + n.H, vy1); if (b > a) hits.push_back({{n.x, a, n.W, b - a}, &n.tap}); }
    for (auto &c : n.in) paint(*c, hits, vy0, vy1);
    TILT = t; TILT_X = tx;
}
}
