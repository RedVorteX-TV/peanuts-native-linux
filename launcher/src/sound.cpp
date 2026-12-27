// Menu sounds (Settings › Look): short soft tones made here, no files. They are played by a thread of their own, so a sound system that is slow to answer never holds the menu up,
// and the device is let go when nothing was heard for a while and while a game runs.
// SPDX-License-Identifier: GPL-3.0-or-later
#include "core.hpp"
#include "sound.hpp"
#include <SDL3/SDL.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <map>
#include <memory>
#include <mutex>
#include <thread>
namespace pn {

struct Tone { float at, len, f0, f1, gain; };   // when it starts and how long (s), its pitch from and to (Hz)
static std::vector<Tone> tones(Snd s) {
    switch (s) {
    case Snd::Move:   return {{0, .055f, 1174.7f, 1174.7f, .16f}};
    case Snd::Select: return {{0, .11f, 659.3f, 659.3f, .30f}, {.045f, .20f, 987.8f, 987.8f, .30f}};
    case Snd::Back:   return {{0, .10f, 659.3f, 622.3f, .24f}, {.045f, .17f, 440.f, 440.f, .26f}};
    case Snd::On:     return {{0, .08f, 587.3f, 587.3f, .26f}, {.05f, .20f, 880.f, 880.f, .30f}};
    case Snd::Off:    return {{0, .08f, 587.3f, 587.3f, .26f}, {.05f, .18f, 392.f, 392.f, .28f}};
    case Snd::Note:   return {{0, .30f, 523.3f, 523.3f, .26f}, {.12f, .45f, 784.f, 784.f, .26f}};
    case Snd::Play:   return {{0, .50f, 261.6f, 392.f, .22f}, {.10f, .50f, 523.3f, 523.3f, .22f}, {.20f, .55f, 784.f, 784.f, .22f}, {.30f, .75f, 1046.5f, 1046.5f, .22f}};
    default:          return {{0, .45f, 523.3f, 523.3f, .24f}, {.12f, .45f, 659.3f, 659.3f, .24f}, {.24f, .45f, 784.f, 784.f, .24f}, {.36f, .80f, 1046.5f, 1046.5f, .26f}};   // Done
    }
}
static const int RATE = 48000;
std::vector<float> snd_make(Snd s) {   // mono; starts and ends at 0, so it never clicks
    float end = 0; auto v = tones(s); for (auto &t : v) end = std::max(end, t.at + t.len); std::vector<float> o((size_t)(end * RATE) + 1, 0.f);
    for (auto &t : v) {
        double ph = 0; const int n = (int)(t.len * RATE), a = (int)(t.at * RATE);
        for (int i = 0; i < n && a + i < (int)o.size(); i++) {
            float x = (float)i / n, in = std::min(1.f, i / (0.006f * RATE)), env = in * in * (3 - 2 * in) * std::exp(-4.2f * x) * (1 - x);
            ph += 2 * 3.14159265358979 * (t.f0 + (t.f1 - t.f0) * x) / RATE;
            o[(size_t)(a + i)] += t.gain * env * (float)(std::sin(ph) + 0.22 * std::sin(2 * ph) * std::exp(-9 * x) + 0.06 * std::sin(3 * ph) * std::exp(-14 * x));
        }
    }
    return o;
}

struct Voice { std::shared_ptr<const std::vector<float>> pcm; size_t at = 0; float vol = 1; };
static struct { std::mutex mu; std::condition_variable cv; std::vector<Voice> voices; std::vector<std::pair<Snd, float>> asked; bool quit = false, playing = false, off = false; Uint64 heard = 0; std::thread th; } X;
static void SDLCALL feed(void *, SDL_AudioStream *st, int more, int) {
    float b[512];
    while (more > 0) {
        int n = std::min<int>(512, (more + 3) / 4); std::fill(b, b + n, 0.f);
        { std::lock_guard<std::mutex> l(X.mu);
          for (auto &v : X.voices) { for (int i = 0; i < n && v.at < v.pcm->size(); i++) b[i] += (*v.pcm)[v.at++] * v.vol; }
          X.voices.erase(std::remove_if(X.voices.begin(), X.voices.end(), [](const Voice &v) { return v.at >= v.pcm->size(); }), X.voices.end()); }
        for (int i = 0; i < n; i++) b[i] = std::clamp(b[i], -0.9f, 0.9f);
        SDL_PutAudioStreamData(st, b, n * 4); more -= n * 4;
    }
}
static void worker() {
    SDL_AudioStream *st = nullptr; bool sub = false; std::map<Snd, std::shared_ptr<const std::vector<float>>> made; std::unique_lock<std::mutex> l(X.mu);
    while (!X.quit) {
        X.cv.wait_for(l, std::chrono::milliseconds(st ? 500 : 60000), [] { return X.quit || !X.asked.empty(); }); if (X.quit) break;
        auto asked = std::move(X.asked); X.asked.clear();
        if (!asked.empty() && !X.off) {
            X.heard = SDL_GetTicks();
            if (!st) {
                l.unlock(); SDL_AudioSpec sp = {SDL_AUDIO_F32, 1, RATE}; SDL_SetHint(SDL_HINT_AUDIO_DEVICE_STREAM_ROLE, "event");
                if (!sub) sub = SDL_InitSubSystem(SDL_INIT_AUDIO);
                st = sub ? SDL_OpenAudioDeviceStream(SDL_AUDIO_DEVICE_DEFAULT_PLAYBACK, &sp, feed, nullptr) : nullptr;
                if (!st) fprintf(stderr, "menu sounds: no sound device (%s)\n", SDL_GetError()); else SDL_ResumeAudioStreamDevice(st);
                l.lock(); if (!st) { X.off = true; continue; }
            }
            for (auto &a : asked) { auto &m = made[a.first]; if (!m) m = std::make_shared<const std::vector<float>>(snd_make(a.first)); if (X.voices.size() > 5) X.voices.erase(X.voices.begin()); X.voices.push_back({m, 0, a.second}); }
        }
        if (st && X.voices.empty() && SDL_GetTicks() - X.heard > (X.playing ? 1500u : 20000u)) { l.unlock(); SDL_DestroyAudioStream(st); st = nullptr; l.lock(); }   // let go
    }
    l.unlock(); if (st) SDL_DestroyAudioStream(st); if (sub) SDL_QuitSubSystem(SDL_INIT_AUDIO);
}
void snd(Snd s) {   // (the UI thread's)
    const std::string how = C.get("menu_sounds", "soft"); if (how == "off") return;
    std::lock_guard<std::mutex> l(X.mu); if (X.quit || X.off) return; if (!X.th.joinable()) X.th = std::thread(worker);
    if (X.asked.size() < 4) X.asked.push_back({s, how == "loud" ? 1.f : 0.42f}); X.cv.notify_one();
}
void snd_playing(bool game) { std::lock_guard<std::mutex> l(X.mu); X.playing = game; if (!game) X.off = false; }   // (a device that was missing is tried again after a game)
void snd_end() { { std::lock_guard<std::mutex> l(X.mu); X.quit = true; } X.cv.notify_one(); if (X.th.joinable()) X.th.join(); }
}
