#!/usr/bin/env python3
# Peanuts Native for Linux: Kirby's Return to Dream Land Deluxe's companion draws its pictures faster; the pictures are the same, byte for byte.
# Seen on the Thor, 2026-12-22 (logs 66d6bb8d, 093a0dad): the page came seconds late and hardly moved. The module's two drawing threads had
# used 45 and 38 s of CPU a minute into the game: a page waits until each of its pictures is drawn.
#   - an outlined text asked every pixel's whole neighbourhood, a square root each: now only the inked pixels at a shape's edge spread, from a table
#   - a picture's textures were unpacked again whenever more than three archives were in use: up to 24 archives (192 MB) and 192 MB of pictures stay
#     while the system has memory to spare; the module's own 3 and 64 MB when under 1.4 GB is left with the swap (log fc37f958: it ran out)
#   - four drawing threads instead of two
#   - the compiler rounds with one instruction in place of a call (-fno-math-errno, for these files)
#   - the stage script it looks for in every stage is looked for a slice of the heap a tick, not all 4 GiB every tick
#   - a picture that took 250 ms or more is named in the log (the first 60)
#   patch_kirby.py <eden-duo-companions checkout>
# Each part goes in on its own; one whose place the companion changed is left out.
# SPDX-License-Identifier: GPL-3.0-or-later
import os, sys

D = os.path.join(sys.argv[1], 'native/modules')
PARTS = [
 ('outlined text', 'kirby_draw.cpp', [(
'''        const int rad = static_cast<int>(std::ceil(radius));
        std::vector<float> cover(fill.size(), 0.0f);
        for (std::uint32_t py = 0; py < h; ++py)
            for (std::uint32_t px = 0; px < w; ++px) {
                float& r = cover[std::size_t(py) * w + px];
                for (int dy = -rad; dy <= rad; ++dy)
                    for (int dx = -rad; dx <= rad; ++dx) {
                        const int sx = static_cast<int>(px) + dx, sy = static_cast<int>(py) + dy;
                        if (sx < 0 || sy < 0 || sx >= static_cast<int>(w) || sy >= static_cast<int>(h))
                            continue;
                        const float reach = std::clamp(radius + 0.5f - std::hypot(float(dx), float(dy)), 0.0f, 1.0f);
                        r = std::max(r, fill[std::size_t(sy) * w + std::size_t(sx)] * reach);
                    }
            }
        return cover;
''',
'''        // Peanuts Native for Linux (ci/edc/patch_kirby.py): the same maximum, taken from each inked pixel outwards. A pixel whose four
        // neighbours are all full ink like itself adds nothing past itself: the neighbour towards any other pixel is nearer to it
        const int rad = std::max(0, static_cast<int>(std::ceil(radius))), side = 2 * rad + 1, iw = static_cast<int>(w), ih = static_cast<int>(h);
        std::vector<float> cover(fill.size(), 0.0f), reach(std::size_t(side) * std::size_t(side));
        for (int dy = -rad; dy <= rad; ++dy)
            for (int dx = -rad; dx <= rad; ++dx)
                reach[std::size_t(dy + rad) * std::size_t(side) + std::size_t(dx + rad)] =
                    std::clamp(radius + 0.5f - std::hypot(float(dx), float(dy)), 0.0f, 1.0f);
        const float self = reach[std::size_t(rad) * std::size_t(side) + std::size_t(rad)];
        for (int sy = 0; sy < ih; ++sy)
            for (int sx = 0; sx < iw; ++sx) {
                const std::size_t s = std::size_t(sy) * w + std::size_t(sx);
                const float v = fill[s];
                if (!(v > 0))
                    continue;
                if (v == 1 && sx > 0 && sy > 0 && sx + 1 < iw && sy + 1 < ih && fill[s - 1] == 1 && fill[s + 1] == 1 && fill[s - w] == 1 &&
                    fill[s + w] == 1) {
                    cover[s] = std::max(cover[s], self);
                    continue;
                }
                const int x0 = std::max(0, sx - rad), n = std::min(iw - 1, sx + rad) - x0 + 1;
                for (int y = std::max(0, sy - rad); y <= std::min(ih - 1, sy + rad); ++y) {
                    float* const c = &cover[std::size_t(y) * w + std::size_t(x0)];
                    const float* const k = &reach[std::size_t(y - sy + rad) * std::size_t(side) + std::size_t(x0 - sx + rad)];
                    for (int i = 0; i < n; ++i) {
                        const float t = v * k[i];
                        c[i] = t > c[i] ? t : c[i];
                    }
                }
            }
        return cover;
''')]),
 ('file cursor', 'kirby_files.cpp', [(
'''    const int rad = static_cast<int>(std::ceil(reach));
    for (int y = 0; y < static_cast<int>(oh); ++y)
''',
'''    const int rad = static_cast<int>(std::ceil(reach));
    std::vector<float> disc; // Peanuts Native for Linux (ci/edc/patch_kirby.py): the ring's shape, worked out once
    for (int dy = -rad; dy <= rad; ++dy)
        for (int dx = -rad; dx <= rad; ++dx)
            disc.push_back(std::clamp(reach + 0.5f - std::hypot(float(dx), float(dy)), 0.0f, 1.0f));
    for (int y = 0; y < static_cast<int>(oh); ++y)
'''), (
'''                    ring = std::max(ring, inside(x + dx, y + dy) *
                                              std::clamp(reach + 0.5f - std::hypot(float(dx), float(dy)), 0.0f, 1.0f));
''',
'''                    if (const float k = disc[std::size_t(dy + rad) * std::size_t(2 * rad + 1) + std::size_t(dx + rad)]; k > ring)
                        ring = std::max(ring, inside(x + dx, y + dy) * k);
''')]),
 ('unpacked archives kept', 'kirby_assets.cpp', [(
'constexpr std::size_t CachedArchives = 3;\n',
'''constexpr std::size_t CachedArchives = 24, CachedArchiveBytes = 192 * 1024 * 1024; // (3 archives: Peanuts Native for Linux, ci/edc/patch_kirby.py)
// little memory left on the system (and swap): the module's own small limits again, 3 archives and 64 MB of pictures
inline bool MemoryShort() {
    long avail = -1, swap = 0;
    if (std::FILE* f = std::fopen("/proc/meminfo", "re")) {
        char l[160];
        while (std::fgets(l, sizeof l, f)) {
            std::sscanf(l, "MemAvailable: %ld", &avail);
            std::sscanf(l, "SwapFree: %ld", &swap);
        }
        std::fclose(f);
    }
    return avail >= 0 && avail + swap < 1400 * 1024;
}
'''), (
'''        if (archives.size() > CachedArchives)
            archives.pop_back();
''',
'''        std::size_t held = 0;
        for (const auto& a : archives)
            held += a.second->size();
        const bool tight = MemoryShort();
        while (archives.size() > 3 && (tight || archives.size() > CachedArchives || held > CachedArchiveBytes)) {
            held -= archives.back().second->size();
            archives.pop_back();
        }
''')]),
 ('decoded pictures kept', 'kirby_assets.h', [('image_budget = 64 * 1024 * 1024', 'image_budget = 192 * 1024 * 1024')]),
 ('fewer kept when memory is short', 'kirby_assets.cpp', [('#include <cstring>\n', '#include <cstdio>\n#include <cstring>\n'), (
'    std::scoped_lock lock{impl->mutex};\n    if (const auto it = impl->images.find(k); it != impl->images.end())\n        return it->second;\n    impl->images.emplace(k, shared);\n',
'    const std::size_t budget = impl->used > 64 * 1024 * 1024 && MemoryShort() ? 64 * 1024 * 1024 : impl->budget;\n    std::scoped_lock lock{impl->mutex};\n    if (const auto it = impl->images.find(k); it != impl->images.end())\n        return it->second;\n    impl->images.emplace(k, shared);\n'), (
'    while (impl->used > impl->budget && impl->lru.size() > 1) {', '    while (impl->used > budget && impl->lru.size() > 1) {')]),
 ('four drawing threads', '01006B601380E000.cpp', [('    std::array<std::thread, 2> files_workers;\n', '    std::array<std::thread, 4> files_workers;\n')]),
 ('the stage script looked for a slice at a time', '01006B601380E000.cpp', [(
'''    // all or nothing: every word must read as expected before any is written
    bool BasilPatch(''',
'''    // Peanuts Native for Linux (ci/edc/patch_kirby.py): the same search in slices, for the caller that asks every tick of a stage. While the
    // file was not found each tick walked the heap's whole 4 GiB region: 150 ms a tick, the page at 6 a second (log 72d983f2)
    u64 step_cursor{}, step_retry{}, step_pages{};
    int step_passes{};
    bool FindStepFileSlice(const EdenDsmodHostApi& host, u64 tick) {
        if (StepFileValid(host, step_file))
            return true;
        step_file = 0;
        if (tick < step_retry)
            return false;
        const u64 begin = host.get_heap_begin(host.userdata) & ~u64{0xFFF}, end = host.get_heap_end(host.userdata);
        if (step_cursor < begin || step_cursor >= end)
            step_cursor = begin, step_pages = 0;
        for (int n = 0; n < 4096 && step_cursor < end; ++n, step_cursor += 0x1000) {
            const u8* p = host.get_read_pointer(host.userdata, step_cursor, sizeof StepHeader);
            if (!p)
                continue;
            ++step_pages;
            if (std::memcmp(p, StepHeader, sizeof StepHeader) == 0) {
                step_file = step_cursor;
                break;
            }
        }
        if (!step_file && step_cursor < end)
            return false;
        if (++step_passes <= 4 && host.log)
            host.log(host.userdata, EDEN_DSMOD_LOG_INFO,
                     ("Kirby DSMod stage script " + (step_file ? "at " + KirbyHex(step_file) : std::string{"not found"}) + " after " +
                      std::to_string(step_pages) + " readable pages").c_str());
        step_cursor = 0;
        if (!step_file)
            step_retry = tick + 600;
        return step_file != 0;
    }

    // all or nothing: every word must read as expected before any is written
    bool BasilPatch('''), (
'(smoke_easy_type && SmokeReady(host)) || !FindStepFile(host))',
'(smoke_easy_type && SmokeReady(host)) || !FindStepFileSlice(host, smoke_tick))')]),
 ('slow pictures named in the log', '01006B601380E000.cpp', [(
'''            std::scoped_lock lock{files_mutex};
            files_cache[key] = image ? std::make_shared<const KirbyAssets::Image>(std::move(*image)) : nullptr;
''',
'''            // Peanuts Native for Linux (ci/edc/patch_kirby.py)
            if (const auto took = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - started).count();
                took >= 250 && logger.log) {
                static std::atomic<int> said{0};
                if (said.fetch_add(1) < 60)
                    logger.log(logger.userdata, EDEN_DSMOD_LOG_INFO,
                               ("Kirby DSMod slow picture: " + key + " " + std::to_string(took) + " ms, waiting " + std::to_string(now) + " now + " +
                                std::to_string(ahead) + " ahead").c_str());
            }
            std::scoped_lock lock{files_mutex};
            files_cache[key] = image ? std::make_shared<const KirbyAssets::Image>(std::move(*image)) : nullptr;
''')]),
 ('rounding without a call', 'CMakeLists.txt', [(
'# EDEN_KIRBY_BUILD_DEV compiles in the research tools',
'''# Peanuts Native for Linux (ci/edc/patch_kirby.py): lround as one instruction; nothing here reads errno after a sum
set_source_files_properties(01006B601380E000.cpp kirby_art.cpp kirby_chara.cpp kirby_colour.cpp kirby_draw.cpp kirby_files.cpp kirby_font.cpp
    kirby_fx.cpp kirby_gates.cpp kirby_layout.cpp kirby_mago.cpp kirby_modes.cpp kirby_planet.cpp kirby_soul.cpp PROPERTIES COMPILE_OPTIONS "-fno-math-errno")
# EDEN_KIRBY_BUILD_DEV compiles in the research tools''')]),
]
for name, f, edits in PARTS:
    p = os.path.join(D, f)
    if not os.path.isfile(p): print('%s: not in this companions commit (%s)' % (f, name)); continue
    s = t = open(p, encoding='utf-8').read()
    for old, new in edits:
        if new in t or t.count(old) != 1: t = None; break
        t = t.replace(old, new)
    if t is None: print('%s: already patched, or the companion changed: left alone (%s)' % (f, name)); continue
    open(p, 'w', encoding='utf-8').write(t); print('%s: %s' % (f, name))
