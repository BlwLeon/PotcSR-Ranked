#pragma once
#include <string>

namespace potcsr::game {

// Sees every controller read of the game.
bool InstallInput();
// The game gets no input from controllers and keyboard, for our own menu.
void BlockInput(bool block);
bool InputBlocked();
bool PadConnected(int user);  // 0 to 3
bool InFront();               // our window has the focus
// Buttons (XINPUT_GAMEPAD_...) of the first controller, not blocked. The left stick counts as the cross.
unsigned PadButtons();

}  // namespace potcsr::game
