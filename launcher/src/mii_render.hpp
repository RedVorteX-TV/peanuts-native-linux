// Peanuts Native for Linux — Miis drawn from the player's own firmware parts (the MiiModel system data Setup's firmware step extracts into
// <data>/firmware/miimodel), as the Android app's dev.peanuts.mii.MiiGl / MiiParts / MiiPixels / MiiLook / Tegra draw them, on OpenGL ES 3 of its own
// (EGL, off screen) on a thread of its own. Pictures come back as premultiplied RGBA rows, top to bottom.
#pragma once
#include "extras.hpp"
#include <cstdint>
#include <string>
#include <vector>

namespace pn {

bool mii_parts_present();   // the firmware's Mii parts are there (a texture and a shape file)
// Asks for a picture of m, px square, turned yaw degrees, zoom (1: head and shoulders; ~2: the face fills it). key names it; asking again for a key
// already asked for does nothing. front: before the others (the live preview).
void mii_render_request(const std::string &key, const Mii &m, int px, float yaw, float zoom, bool front);
// A finished picture, taken out of the results (rgba: px*px*4); false while it is not done
bool mii_render_take(const std::string &key, std::vector<uint8_t> &rgba, int &px);
void mii_render_drop_pending();   // forget the pictures asked for and not started (a new tab, a new Mii)
std::string mii_render_status();  // "" while it works, else why there are no pictures

}  // namespace pn
