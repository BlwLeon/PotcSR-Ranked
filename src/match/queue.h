#pragma once
#include <cstdint>
#include <map>
#include <optional>
#include <vector>

#include "match/match.h"

// Finds somebody to play against without a server of our own. Everybody who waits has a public entry with a number.
// Look first, open an own entry only if nobody waits. If two have opened one at the same time, the one with the larger
// number goes to the other. Steam does not always show both to each other, so after some time the other one goes. Knows neither the game nor the network.
namespace potcsr::match {

struct QueueEntry {
  std::uint64_t id = 0;
  std::uint64_t host = 0;
  int rating = 0;
  int port = 0;  // not 0: a game on the same computer
};

class Queue {
 public:
  static constexpr Time kSearchEvery = 5 * kSecond;
  static constexpr Time kYield = 9 * kSecond;   // so long the one with the smaller number waits for the other
  static constexpr Time kAvoid = 30 * kSecond;  // an entry that did not answer

  struct Step {
    enum class Kind { None, Search, Open, Join };
    Kind kind = Kind::None;
    QueueEntry entry{};  // Join: close the own entry first
  };

  Queue(int rating, Time now) : rating_(rating), since_(now), next_search_(now) {}

  // `own`: number of the own entry, 0 without one. `busy`: somebody is just coming in, so stay.
  Step Next(Time now, std::uint64_t own, bool busy);
  void Found(std::vector<QueueEntry> entries) { found_ = std::move(entries); }  // answer to Search
  void Failed(Time now);  // the last Join
  Time since() const { return since_; }

 private:
  const int rating_;
  const Time since_;
  Time next_search_;
  bool open_ = false;
  std::optional<std::vector<QueueEntry>> found_;
  std::uint64_t joining_ = 0;
  std::map<std::uint64_t, Time> avoid_;  // until when
  std::map<std::uint64_t, Time> expected_;  // entries that should come to us, seen since when
};

inline constexpr int kFirstRating = 1000;
int NewRating(int own, int other, bool won);  // Elo, K = 32

}  // namespace potcsr::match
