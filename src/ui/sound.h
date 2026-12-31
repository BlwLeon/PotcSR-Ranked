#pragma once
#include <string>

namespace potcsr::ui {

// All of them are sounds of the game. How loud they are is in the config.
enum class Cue { Found, Tick, Go, RoundEnd, MatchEnd };

// The end of a match in seconds, along the beats of Cue::MatchEnd. The sound lasts 4.4 s: two beats, a roll, the loudest beat, silence.
inline constexpr double kDrums = 0.8;  // nothing to hear before that
inline constexpr double kFirstBeat = kDrums + 0.16, kRoll = kDrums + 0.45, kLastBeat = kDrums + 1.88;
inline constexpr double kRating = kLastBeat + 0.6, kMatchEnd = kDrums + 4.2;

void Play(Cue cue);     // main thread
void Preview(Cue cue);  // any thread, for the config
void MuteGame(bool mute);  // main thread. Only our sounds are left. Afterwards the game fades in again.
void TickSounds();      // main thread, every frame
void BlinkInTaskBar();  // if another window is in front

}  // namespace potcsr::ui
