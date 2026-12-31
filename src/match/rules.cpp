#include "match/rules.h"

#include <algorithm>

#include "match/levels.h"

namespace potcsr::match {

Rules Cleaned(Rules rules) {
  if (rules.mode != Rules::Mode::Points) rules.mode = Rules::Mode::WinnerOnly, rules.rounds = 0;
  rules.to_win = std::clamp(rules.to_win, 1, kMostPoints);
  rules.rounds = std::clamp(rules.rounds, 0, kMostRounds);
  std::vector<std::string> levels;
  for (auto& area : rules.levels) {
    const bool known = std::ranges::any_of(AllLevels(), [&](const LevelInfo& level) { return area == level.area; });
    if (known && std::ranges::find(levels, area) == levels.end()) levels.push_back(std::move(area));
  }
  rules.levels = std::move(levels);
  return rules;
}

}  // namespace potcsr::match
