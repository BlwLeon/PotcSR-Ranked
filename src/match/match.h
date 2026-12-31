#pragma once
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "match/rules.h"

// Rules of a match. Knows neither the game nor the network, everything comes in through the functions below.
//
// The host picks the levels and decides the rounds. Only the start of a round is synchronised. After that the clock runs
// on, also through loading screens, and as soon as a round is decided all go to the next level. Whoever gives up a round
// or leaves is out of it, and the last one who is not wins it. With one player only it is practice: whoever finishes has won.
//
// With Rules::Points a round goes on until only one still races. Everybody gets a point for each one they have beaten: by a
// better time, or because the other one has given up or left. Whoever still races is behind those who have finished.

namespace potcsr::match {

using Time = std::int64_t;  // microseconds of the local clock, or a duration
inline constexpr Time kSecond = 1'000'000;

enum class Role { Host, Guest };
using PlayerId = int;  // 0 is the host, the guests count from 1
inline constexpr PlayerId kHostPlayer = 0, kNobody = -1;
enum class Phase {
  Idle,
  Loading,    // the level loads here
  Ready,      // loaded, waiting for the others
  Countdown,
  Racing,     // also after the own finish, until the host has decided
  MatchResult,
  Aborted,
};
const char* NameOf(Phase phase);

// Why a match or a room ended
enum class Reason {
  None,
  Left,            // the other one
  ConnectionLost,
  NoAnswer,
  OtherVersion,
  OwnLevel,        // did not load
  OtherLevel,
  RoomFull,
  RoomBusy,        // a match is running there
  Kicked,          // by the host
  Last = Kicked,
};
const char* NameOf(Reason reason);

struct Message {
  enum class Type { Start, Loaded, Go, Finish, GiveUp, Left, Place, Result, Ping, Pong, Bye };
  Type type{};
  // For the host: who sent it, or who gets it, nobody for all. Not part of what is sent.
  PlayerId peer = kNobody;
  int round = 0;
  PlayerId who = kNobody;      // GiveUp, Left, Place, Finish: from the host, about whom. Result: the winner
  std::string area{};          // Start
  std::uint32_t seed = 0;      // Start: for the random numbers of the game
  Time time = 0;               // Go: start in the host's clock. Finish: own time. Ping, Pong: clock of the sender of Ping
  Time other = 0;              // Finish: part of it in loading screens. Pong: clock of the host
  int place = 0;               // Place: the section they are in, see NextPlace
  std::map<PlayerId, Time> times{};  // Result
  std::map<PlayerId, int> points{};  // Result: of this round
  bool over = false;                 // Result: of the match
  Reason reason = Reason::None;      // Bye, as the sender sees it
};

struct Round {
  int number = 0;
  std::string area;
  PlayerId winner = kNobody;         // nobody: same time, no point
  std::map<PlayerId, Time> times{};  // of those who finished
  std::map<PlayerId, int> points{};  // what they got for it, only with Rules::Points
  std::optional<Time> loading{};     // own time in loading screens, only for the statistics
  std::optional<Time> TimeOf(PlayerId player) const;
};

struct Settings {
  Rules rules{};
  std::uint64_t seed = 0;
  std::vector<PlayerId> players = {0, 1};
  PlayerId self = 1;  // for a guest
  Time countdown = 3 * kSecond;
};

struct Player {
  PlayerId id = 0;
  int points = 0;
  bool loaded = false;  // known to the host only
  bool out = false;     // has given up this round
  bool gone = false;    // for the rest of the match
  bool in_round = true;  // was still there when the round began
  int place = 0;        // section, 0 if nobody knows
  std::optional<Time> time{};
};

class Match {
 public:
  static constexpr Time kGrace = 300'000;  // a faster finish of somebody else may still be on its way
  static constexpr Time kLoadTimeout = 90 * kSecond;

  explicit Match(Role role, Settings settings = {});

  void Begin(Time now);  // host only
  void Receive(const Message& message, Time now);
  void Loaded(Time now);
  void Finished(Time now, Time in_loading_screens);
  void GiveUp(Time now);  // this round
  void Reached(int place);  // a section of the level
  void EndRound(Time now);  // host only, with Rules::Points: does not wait for those who still race
  void Leave(PlayerId player, Reason reason, Time now);  // host only: that one is gone. Ends the match if nobody else is left
  void Abort(Reason reason);
  void Update(Time now);

  std::vector<Message> TakeOutgoing();
  std::optional<std::string> TakeLoad();  // area to load now

  Role role() const { return role_; }
  Phase phase() const { return phase_; }
  int round() const { return round_; }
  const std::string& area() const { return area_; }
  std::uint32_t seed() const { return seed_; }  // of the round, the same for all
  Time start() const { return start_; }  // of the round, valid from Countdown on
  PlayerId self() const { return self_; }
  const std::vector<Player>& players() const { return players_; }  // also those who are gone
  std::optional<Time> own_time() const { return Of(self_)->time; }
  bool given_up() const { return Of(self_)->out; }
  int own_points() const { return Of(self_)->points; }
  int other_points() const;  // of the best of them
  PlayerId leader() const;   // of those who are still there, nobody if several are
  bool by_points() const { return settings_.rules.mode == Rules::Mode::Points; }
  const std::vector<Round>& rounds() const { return rounds_; }  // the decided ones
  // Who can win the match with this round. Nobody in the first one, and nobody if the number of rounds is fixed.
  std::vector<PlayerId> MatchPoint() const;
  bool LastRound() const;  // the number of rounds is fixed, and this is the last one or one more after a tie
  Reason reason() const { return reason_; }                     // of Aborted

 private:
  void StartRound(int round, const std::string& area, std::uint32_t seed, Time now);
  void NextRound(Time now);
  void StartIfAllLoaded(Time now);
  void DecideIfOneIsLeft(Time now);
  void TellLoaded();
  void Decide(PlayerId winner, Time now);
  void DecideByTimes(Time now);
  std::map<PlayerId, int> PointsFor(PlayerId winner) const;
  bool Over() const;
  void Record(const Message& result);
  void End(Reason reason);
  const Player* Of(PlayerId id) const;
  Player* Of(PlayerId id) { return const_cast<Player*>(std::as_const(*this).Of(id)); }
  int Active() const;  // players who still race in this round
  void Send(Message message);

  const Role role_;
  const Settings settings_;
  const PlayerId self_;
  std::vector<Player> players_;
  std::vector<std::string> order_;
  Phase phase_ = Phase::Idle;
  int round_ = 0;
  std::string area_;
  std::uint32_t seed_ = 0;
  Time phase_since_ = 0;
  Time start_ = 0;
  std::optional<Time> loading_;
  std::vector<Round> rounds_;
  Reason reason_ = Reason::None;

  // Guest: clock of the host minus own clock, from the fastest answer to a ping. Measured again before every round, two
  // computers drift apart by some hundredths of a second in the course of a match.
  Time clock_offset_ = 0;
  std::optional<Time> best_round_trip_;
  Time last_ping_ = 0;

  std::vector<Message> outgoing_;
  std::optional<std::string> load_;
};

}  // namespace potcsr::match
