#pragma once
#include "config/config.h"

struct HWND__;

namespace potcsr::game {

// The three values that the video options of the game know. Some tricks need more than 1000 pictures per second, others 30.
using config::VSync;

VSync GetVSync();  // as it is, or as it will be once the game is in front again
// Main thread, outside of a loading screen. Sets up the Direct3D device again if that is needed, as the options do. `keep`: also in the
// settings of the player, otherwise their file stays as it is. Waits as long as the game is minimized.
void SetVSync(VSync wanted, bool keep);

HWND__* Window();  // of the game, null before there is one
void TickDisplay();  // every frame

}  // namespace potcsr::game
