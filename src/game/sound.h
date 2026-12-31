#pragma once
#include <cstdint>
#include <optional>
#include <vector>

namespace potcsr::game {

// Sounds of the game by their name in Audio\samples.cfg, for example "MK_Pickup". All of this only on the main thread.

// Many sounds are only there in levels that need them. This one stays loaded from now on. False if it does not exist (yet).
bool KeepSoundLoaded(const char* name);
bool SoundLoaded(const char* name);

// A copy that does not depend on the game any more, 16 bit mono.
struct Wave {
  std::vector<std::int16_t> samples;
  int rate = 0;
  float volume = 1;  // from samples.cfg
};
std::optional<Wave> CopySound(const char* name);  // nothing as long as it is not loaded

void SetGameVolume(float volume);  // of everything the game plays, 1: as always

}  // namespace potcsr::game
