#pragma once
#include <string>

namespace potcsr::game {

// The extras ("red hats") of the game. In a match only fall rescue is allowed, bought or not, because many routes need it.
// Main thread.
void AllowOnlyFallRescue(bool on);  // every frame of a match, switches all others off
void ExtrasOff();
std::string FallRescueName();  // in the language of the game

}  // namespace potcsr::game
