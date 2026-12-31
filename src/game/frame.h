#pragma once
#include <functional>
#include <string>

namespace potcsr::game {

// Runs `tick` once per frame on the main thread, where the game asks Windows for messages. That is outside of its own
// update and drawing, so levels can be changed there.
bool InstallFrameTick(void (*tick)());

// Runs a function in the next frame and waits for its answer. For other threads.
std::string RunOnMainThread(std::function<std::string()> work);

unsigned FrameCount();

}  // namespace potcsr::game
