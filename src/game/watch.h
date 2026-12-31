#pragma once
#include <string>
#include <vector>

#include "game/game.h"

namespace potcsr::game {

// Follows the game from frame to frame. All times are seconds since the mod started (QueryPerformanceCounter).
struct Event {
  double time = 0;
  std::string what;  // "section", "loading", "loaded", "finish"
  State state;
};

double Now();
double ComputerClock();  // the same one, in seconds since the computer started
void Watch();                                  // once per frame, on the main thread
std::vector<Event> EventsSince(std::size_t first);  // any thread

}  // namespace potcsr::game
