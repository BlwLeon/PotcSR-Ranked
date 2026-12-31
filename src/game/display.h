#pragma once
#include "config/config.h"

namespace potcsr::game {

// The three values that the video options of the game know. Some tricks need more than 1000 pictures per second, others 30.
using config::VSync;

VSync GetVSync();
// Main thread, outside of a loading screen. Sets up the Direct3D device again if that is needed, as the options do. `keep`: also in the
// settings of the player, otherwise their file stays as it is.
void SetVSync(VSync wanted, bool keep);

}  // namespace potcsr::game
