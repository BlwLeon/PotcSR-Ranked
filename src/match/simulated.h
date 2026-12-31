#pragma once
#include <cstdint>
#include <deque>
#include <random>
#include <utility>
#include <vector>

#include "match/match.h"

namespace potcsr::match {

// An opponent without a game: a real guest whose loading and finish are only made up. For playing alone.
class SimulatedOpponent {
 public:
  struct Habits {
    Time load_min = 2 * kSecond, load_max = 4 * kSecond;
    Time finish_min = 180 * kSecond, finish_max = 480 * kSecond;
    Time delay = 20'000;        // of every message, one way
    Time clock_offset = 0;      // its clock minus ours
  };

  SimulatedOpponent(Habits habits, std::uint32_t seed);

  // Carries messages in both directions and lets the opponent act. After it has stopped, nothing moves any more.
  void Update(Match& host, Time now);
  void Disconnect() { connected_ = false; }
  const Match& guest() const { return guest_; }

 private:
  struct Mail {
    Time due;
    bool to_host;
    Message message;
  };

  Time Between(Time low, Time high);

  const Habits habits_;
  std::mt19937 random_;
  Match guest_{Role::Guest};
  bool connected_ = true;
  Time loaded_at_ = 0, finish_after_ = 0;
  std::deque<Mail> mail_;
};

}  // namespace potcsr::match
