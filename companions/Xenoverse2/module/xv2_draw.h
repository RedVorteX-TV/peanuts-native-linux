// Peanuts Native for Linux: DRAGON BALL XENOVERSE 2's companion - a small software canvas (slanted panels, gradients, glows, real type) for its pictures
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cmath>
#include "bc_decoder.h"
#include "stb_truetype.h"
#include "xv2_files.h"

namespace xv2 {
inline void block_bc(int kind, const u8* in, u32 out[16]) {
    u8 t[64]; if (kind == 1) bcn::DecodeBc1(in, t, 0, 0, 4, 4); else if (kind == 2) bcn::DecodeBc2(in, t, 0, 0, 4, 4); else if (kind == 3) bcn::DecodeBc3(in, t, 0, 0, 4, 4); else bcn::DecodeBc7(in, t, 0, 0, 4, 4);
    std::memcpy(out, t, 64);
}
/// Colours are written 0xRRGGBB with an alpha of their own.
struct Ink { u32 rgb{}; float a{1}; };
class Font {
  public:
    bool open(Bytes b) { data = std::move(b); return !data.empty() && stbtt_InitFont(&f, data.data(), stbtt_GetFontOffsetForIndex(data.data(), 0)); }
    bool has(u32 c) const { return !data.empty() && stbtt_FindGlyphIndex(&f, int(c)) != 0; }
    stbtt_fontinfo f{}; Bytes data;
};
inline u32 next(const std::string& s, size_t& i) {
    u8 c = u8(s[i++]); int n = c < 0x80 ? 0 : c < 0xe0 ? 1 : c < 0xf0 ? 2 : 3; u32 r = n == 0 ? c : n == 1 ? c & 31u : n == 2 ? c & 15u : c & 7u;
    while (n-- && i < s.size()) r = r << 6 | (u8(s[i++]) & 63u);
    return r;
}
class Canvas {
  public:
    int w, h; std::vector<u32> px;
    Canvas(int a, int b) : w(a), h(b), px(size_t(a) * size_t(b), 0) {}
    void dot(int x, int y, u32 rgb, float a) {   // straight alpha, "over"
        if (x < 0 || y < 0 || x >= w || y >= h || a <= 0.002f) return;
        a = std::min(a, 1.f); u32& d = px[size_t(y) * size_t(w) + size_t(x)]; float da = float(d >> 24) / 255.f, oa = a + da * (1 - a); u32 r = 0;
        for (int k = 0; k < 3; ++k) { float s = float(rgb >> (16 - k * 8) & 255), t = float(d >> (k * 8) & 255); r |= u32(std::lround((s * a + t * da * (1 - a)) / oa)) << (k * 8); }
        d = r | u32(std::lround(oa * 255)) << 24;
    }
    static u32 mix(u32 a, u32 b, float t) { u32 r = 0; t = std::clamp(t, 0.f, 1.f); for (int s = 0; s < 24; s += 8) r |= u32(std::lround(float(a >> s & 255) * (1 - t) + float(b >> s & 255) * t)) << s; return r; }
    /// How far (px) a point is outside a rounded box leaning by `lean` px per px of height.
    static float out(float px, float py, float x, float y, float bw, float bh, float r, float lean) {
        px += (py - y - bh / 2) * lean; float qx = std::fabs(px - x - bw / 2) - bw / 2 + r, qy = std::fabs(py - y - bh / 2) - bh / 2 + r;
        return std::hypot(std::max(qx, 0.f), std::max(qy, 0.f)) + std::min(std::max(qx, qy), 0.f) - r;
    }
    void box(float x, float y, float bw, float bh, float r, Ink c, float lean = 0) { grad(x, y, bw, bh, r, c, c, true, lean); }
    void grad(float x, float y, float bw, float bh, float r, Ink a, Ink b, bool down, float lean = 0) {
        float s = std::fabs(lean) * bh / 2 + 1;
        for (int j = std::max(0, int(y) - 1); j < std::min(h, int(y + bh) + 2); ++j) for (int i = std::max(0, int(x - s)); i < std::min(w, int(x + bw + s) + 1); ++i) {
            float c = std::clamp(.5f - out(float(i) + .5f, float(j) + .5f, x, y, bw, bh, r, lean), 0.f, 1.f); if (c <= 0) continue;
            float t = down ? (float(j) - y) / bh : (float(i) - x) / bw; dot(i, j, mix(a.rgb, b.rgb, t), c * (a.a + (b.a - a.a) * std::clamp(t, 0.f, 1.f)));
        }
    }
    void line(float x, float y, float bw, float bh, float r, float t, Ink c, float lean = 0) {
        float s = std::fabs(lean) * bh / 2 + 2;
        for (int j = std::max(0, int(y) - 2); j < std::min(h, int(y + bh) + 3); ++j) for (int i = std::max(0, int(x - s)); i < std::min(w, int(x + bw + s) + 1); ++i) {
            float d = out(float(i) + .5f, float(j) + .5f, x, y, bw, bh, r, lean); dot(i, j, c.rgb, c.a * std::clamp(.5f - d, 0.f, 1.f) * std::clamp(.5f + d + t, 0.f, 1.f));
        }
    }
    /// A panel with its top left and bottom right corners cut off, a hairline and a bright top edge.
    void panel(float x, float y, float bw, float bh, float cut, Ink a, Ink b, Ink edge) {
        for (int j = std::max(0, int(y) - 1); j < std::min(h, int(y + bh) + 2); ++j) for (int i = std::max(0, int(x) - 1); i < std::min(w, int(x + bw) + 2); ++i) {
            const float X = float(i) + .5f, Y = float(j) + .5f, d = std::max({out(X, Y, x, y, bw, bh, 5, 0), (cut - (X - x) - (Y - y)) * .7071f, (cut - (x + bw - X) - (y + bh - Y)) * .7071f}), c = std::clamp(.5f - d, 0.f, 1.f); if (c <= 0) continue;
            const float t = (Y - y) / bh; dot(i, j, mix(a.rgb, b.rgb, t), c * (a.a + (b.a - a.a) * t)); dot(i, j, edge.rgb, edge.a * c * std::clamp(d + 2.f, 0.f, 1.f) * (1 - .72f * std::clamp((X - x) / bw * .6f + t * .6f, 0.f, 1.f)));
        }
    }
    /// A Dragon Ball with its stars (1 to 7).
    void ball(float cx, float cy, float r, int stars, float al = 1) {
        for (int j = int(cy - r) - 1; j <= int(cy + r) + 1; ++j) for (int i = int(cx - r) - 1; i <= int(cx + r) + 1; ++i) {
            const float x = (float(i) + .5f - cx) / r, y = (float(j) + .5f - cy) / r, d = std::hypot(x, y), c = std::clamp((1 - d) * r + .5f, 0.f, 1.f); if (c <= 0) continue;
            const float l = std::clamp(1.05f - std::hypot(x + .28f, y + .34f) * .72f, 0.f, 1.f); u32 k = l > .6f ? mix(0xFF9A1C, 0xFFD968, (l - .6f) / .4f) : mix(0xB23A05, 0xFF9A1C, l / .6f); if (d > .86f) k = mix(k, 0xFFC25A, (d - .86f) * 2.6f); dot(i, j, k, c * al);
        }
        static const float at[7][7][2] = {{{0, 0}}, {{-.26f, .12f}, {.26f, -.12f}}, {{0, -.27f}, {-.29f, .2f}, {.29f, .2f}}, {{-.25f, -.25f}, {.25f, -.25f}, {-.25f, .25f}, {.25f, .25f}}, {{0, 0}, {0, -.42f}, {.42f, 0}, {0, .42f}, {-.42f, 0}},
            {{0, 0}, {0, -.44f}, {.42f, -.12f}, {.27f, .38f}, {-.27f, .38f}, {-.42f, -.12f}}, {{0, 0}, {-.23f, -.4f}, {.23f, -.4f}, {.46f, 0}, {.23f, .4f}, {-.23f, .4f}, {-.46f, 0}}};
        const int n = std::clamp(stars, 1, 7); for (int k = 0; k < n; ++k) star(cx + at[n - 1][k][0] * r, cy + at[n - 1][k][1] * r, r * (n == 1 ? .34f : n < 5 ? .25f : .2f), {0xC41E0A, al});
        glow(cx - r * .38f, cy - r * .46f, r * .42f, {0xFFFFFF, .75f * al});
    }
    void glow(float cx, float cy, float r, Ink c) { for (int j = std::max(0, int(cy - r)); j < std::min(h, int(cy + r) + 1); ++j) for (int i = std::max(0, int(cx - r)); i < std::min(w, int(cx + r) + 1); ++i) { float d = 1 - std::hypot(float(i) - cx, float(j) - cy) / r; if (d > 0) dot(i, j, c.rgb, c.a * d * d); } }
    void star(float cx, float cy, float r, Ink c) {   // five points
        for (int j = int(cy - r) - 1; j <= int(cy + r) + 1; ++j) for (int i = int(cx - r) - 1; i <= int(cx + r) + 1; ++i) { int in = 0; for (int s = 0; s < 9; ++s) { float x = float(i) + float(s % 3) / 3 + .17f - cx, y = float(j) + float(s / 3) / 3 + .17f - cy, a = std::atan2(x, -y), k = 6.2831853f / 5; a = std::fabs(std::remainder(a, k)); float d = std::hypot(x, y), ro = r, ri = r * .45f, ex = ri * std::sin(k / 2), ey = ri * std::cos(k / 2), X = d * std::sin(a), Y = d * std::cos(a); in += (ex - 0) * (Y - ro) - (ey - ro) * (X - 0) < 0; } dot(i, j, c.rgb, c.a * float(in) / 9); }
    }
    /// A picture into a box: "cover" keeps its shape and crops, with rounded corners. Downscaling averages, so small portraits stay clean.
    void image(const Image& m, float x, float y, float bw, float bh, float r, float a = 1, float lean = 0, bool cover = true) {
        if (!m) return;
        float s = cover ? std::max(bw / float(m.w), bh / float(m.h)) : std::min(bw / float(m.w), bh / float(m.h)), ox = x + (bw - float(m.w) * s) / 2, oy = cover ? y : y + (bh - float(m.h) * s) / 2; int n = std::clamp(int(std::ceil(1 / s)), 1, 6);
        float e = std::fabs(lean) * bh / 2 + 1;
        for (int j = std::max(0, int(y)); j < std::min(h, int(y + bh) + 1); ++j) for (int i = std::max(0, int(x - e)); i < std::min(w, int(x + bw + e) + 1); ++i) {
            float c = std::clamp(.5f - out(float(i) + .5f, float(j) + .5f, x, y, bw, bh, r, lean), 0.f, 1.f); if (c <= 0) continue;
            float R = 0, G = 0, B = 0, A = 0;
            for (int q = 0; q < n * n; ++q) {
                float u = (float(i) + (float(q % n) + .5f) / float(n) - ox) / s - .5f, v = (float(j) + (float(q / n) + .5f) / float(n) - oy) / s - .5f; int X = int(std::floor(u)), Y = int(std::floor(v)); float fx = u - float(X), fy = v - float(Y);
                for (int k = 0; k < 4; ++k) { int xx = X + (k & 1), yy = Y + (k >> 1); if (xx < 0 || yy < 0 || xx >= m.w || yy >= m.h) continue; u32 p = m.px[size_t(yy) * size_t(m.w) + size_t(xx)]; float t = (k & 1 ? fx : 1 - fx) * (k >> 1 ? fy : 1 - fy) * float(p >> 24) / 255.f; R += t * float(p & 255); G += t * float(p >> 8 & 255); B += t * float(p >> 16 & 255); A += t; }
            }
            if (A > 0) dot(i, j, u32(std::min(R / A, 255.f)) << 16 | u32(std::min(G / A, 255.f)) << 8 | u32(std::min(B / A, 255.f)), A / float(n * n) * c * a);
        }
    }
    static float width(const Font& f, float size, const std::string& s) {
        if (f.data.empty()) return 0;
        float k = stbtt_ScaleForMappingEmToPixels(&f.f, size), x = 0; int last = 0; for (size_t i = 0; i < s.size();) { int g = stbtt_FindGlyphIndex(&f.f, int(next(s, i))), a, b; stbtt_GetGlyphHMetrics(&f.f, g, &a, &b); if (last) x += k * float(stbtt_GetGlyphKernAdvance(&f.f, last, g)); x += k * float(a); last = g; } return x;
    }
    static std::string cut(const Font& f, float size, std::string s, float max) {
        if (width(f, size, s) <= max) return s;
        while (!s.empty()) { do s.pop_back(); while (!s.empty() && (u8(s.back()) & 0xc0) == 0x80); if (!s.empty() && u8(s.back()) >= 0xc0) s.pop_back(); while (!s.empty() && s.back() == ' ') s.pop_back(); if (width(f, size, s + "…") <= max) break; } return s + "…";
    }
    /// y is the middle of the capitals; align 0 left, 1 centre, 2 right. Returns the width.
    float text(const Font& f, float size, float x, float y, const std::string& in, Ink c, int align = 0, float max = 0, bool shrink = false) {
        if (f.data.empty()) return 0;
        std::string s = in; if (max > 0) { if (shrink) { float t = width(f, size, s); if (t > max) size = std::max(size * max / t, size * .68f); } s = cut(f, size, s, max); }
        float t = width(f, size, s), k = stbtt_ScaleForMappingEmToPixels(&f.f, size); if (align) x -= align == 1 ? t / 2 : t;
        int x0, y0, x1, y1; stbtt_GetCodepointBox(&f.f, 'H', &x0, &y0, &x1, &y1); float base = y + float(y1) * k / 2; int last = 0;
        for (size_t i = 0; i < s.size();) {
            int g = stbtt_FindGlyphIndex(&f.f, int(next(s, i))), a, b; stbtt_GetGlyphHMetrics(&f.f, g, &a, &b); if (last) x += k * float(stbtt_GetGlyphKernAdvance(&f.f, last, g));
            float fx = std::floor(x), fy = std::floor(base); int gw, gh, gx, gy; u8* m = stbtt_GetGlyphBitmapSubpixel(&f.f, k, k, x - fx, base - fy, g, &gw, &gh, &gx, &gy);
            if (m) { for (int j = 0; j < gh; ++j) for (int q = 0; q < gw; ++q) if (u8 v = m[j * gw + q]) dot(int(fx) + gx + q, int(fy) + gy + j, c.rgb, c.a * float(v) / 255.f); stbtt_FreeBitmap(m, nullptr); }
            x += k * float(a); last = g;
        }
        return t;
    }
    /// Wrapped text, `lines` at most; returns the lines drawn.
    int para(const Font& f, float size, float x, float y, float max, float step, int lines, const std::string& s, Ink c) {
        std::vector<std::string> l; std::string cur; size_t i = 0;
        while (i < s.size()) { size_t e = s.find(' ', i); if (e == std::string::npos) e = s.size(); std::string word = s.substr(i, e - i), t = cur.empty() ? word : cur + " " + word; if (width(f, size, t) > max && !cur.empty()) { l.push_back(cur); cur = word; } else cur = t; i = e + 1; }
        if (!cur.empty()) l.push_back(cur);
        if (int(l.size()) > lines) { for (size_t k = size_t(lines); k < l.size(); ++k) l[size_t(lines) - 1] += " " + l[k]; l.resize(size_t(lines)); l.back() = cut(f, size, l.back(), max); }
        for (size_t k = 0; k < l.size(); ++k) text(f, size, x, y + step * float(k), l[k], c, 0, max);
        return int(l.size());
    }
};
} // namespace xv2
