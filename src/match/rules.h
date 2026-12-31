#pragma once
#include <string>
#include <vector>

namespace potcsr::match {

// What the host of a room for friends chooses. Ranked always uses the defaults.
struct Rules {
  enum class Mode {
    WinnerOnly,  // one point for the first one
    Points,      // one for everybody who is beaten: 3, 2, 1, 0 with four players
  };
  Mode mode = Mode::WinnerOnly;
  int to_win = 3;         // points
  int rounds = 0;         // with Points: after so many rounds the most points win. 0: whoever has `to_win` first
  bool in_order = false;  // the levels as they stand in the list, otherwise shuffled
  std::vector<std::string> levels{};  // empty: all
  bool operator==(const Rules&) const = default;
};

inline constexpr int kMostPoints = 99, kMostRounds = 20;

// Rules come from files and from other computers: unknown levels go, numbers stay within the limits.
Rules Cleaned(Rules rules);

}  // namespace potcsr::match
