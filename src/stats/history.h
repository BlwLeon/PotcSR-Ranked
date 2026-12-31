#pragma once
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

#include "match/match.h"

// All matches played on this computer, one line of JSON each. Knows neither the game nor the network.
namespace potcsr::stats {

using match::Time;

struct PlayedRound {
  std::string area;
  std::optional<Time> time;     // empty: the other one was faster, or somebody gave up
  std::optional<Time> loading;  // part of it in loading screens
  std::optional<Time> other_time;  // of the fastest of the others
  bool won = false;
};

struct PlayedMatch {
  std::int64_t when = 0;  // unix time of the end
  std::string opponent;           // with several of them: all names
  std::uint64_t opponent_id = 0;  // on Steam, only with one of them
  bool practice = false;
  bool finished = true;  // false: somebody left or the line was cut
  int own_points = 0, other_points = 0;  // the best of the others
  std::vector<int> all_other_points;     // only with several of them
  bool ranked = false;
  bool won = false;          // of ranked ones, also if the other one has left
  int rating_before = 0, rating = 0, opponent_rating = 0;  // of ranked ones. `rating` is the one after it
  std::vector<PlayedRound> rounds;
};

struct LevelStats {
  std::string area;
  int played = 0, won = 0, reached_end = 0;
  std::optional<Time> best, best_without_loading, average;
};

class History {
 public:
  explicit History(std::filesystem::path file);  // reads it, skips what it does not understand
  bool Add(const PlayedMatch& match);             // false: could not be written, then it counts only until the game ends

  // A ranked match begins. If the game ends before it does, this is what counts: a defeat.
  void Begin(const PlayedMatch& if_left);
  int Rating() const;  // after the last ranked match

  const std::vector<PlayedMatch>& matches() const { return matches_; }  // oldest first
  std::optional<Time> Best(const std::string& area) const;
  std::vector<LevelStats> Levels() const;  // all levels in the order of the story

 private:
  std::filesystem::path Running() const;

  std::filesystem::path file_;
  std::vector<PlayedMatch> matches_;
};

// From the view of this player.
PlayedMatch FromMatch(const match::Match& match, std::int64_t when);

}  // namespace potcsr::stats
