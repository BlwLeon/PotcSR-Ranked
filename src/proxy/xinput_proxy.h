#pragma once
#include <windows.h>

namespace potcsr::proxy {

// Defined in dllmain.cpp, runs once on the first XInput call of the game.
void Start();

}  // namespace potcsr::proxy
