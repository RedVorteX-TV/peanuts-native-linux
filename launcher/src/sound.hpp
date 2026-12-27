// Menu sounds (sound.cpp). SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <vector>
namespace pn {
enum class Snd { None, Move, Select, Back, On, Off, Note, Done, Play };
void snd(Snd s);
void snd_playing(bool game);   // a game has the screen: the sound device is let go
void snd_end();
std::vector<float> snd_make(Snd s);
}
