#pragma once
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "match/match.h"
#include "match/room.h"
#include "match/simulated.h"
#include "stats/history.h"

// Plays a match in the game: loads the levels, holds the game until the start, recognises the finish.

namespace potcsr::ranked {

using match::Time;

Time Now();  // microseconds, monotonic

struct Person {
  match::PlayerId id = 0;
  std::string name;
  std::uint64_t steam = 0;  // 0 if they are not there
  int rating = 0;
  int points = 0;
  bool out = false;   // has given up this round
  bool gone = false;  // out of the match
  int place = 0;      // section of the level, 0 if nobody knows
  std::optional<Time> time{};  // of this round, with points
};

// What the overlay shows. A copy, any thread.
struct View {
  match::Phase phase = match::Phase::Idle;
  int round = 0;
  std::string title;  // of the level
  Time start = 0;     // of the round, valid from Countdown on
  std::optional<Time> own_time;
  bool restarting = false;
  bool to_title = false;  // on the way there, what can be seen is a level or a loading screen
  bool given_up = false;
  int own_points = 0, other_points = 0;  // the best of the others
  bool host = true;
  std::vector<Person> people;  // who plays or has played the match, otherwise who is in the room. We are the first one
  std::vector<match::Round> rounds;
  int sections = 0;        // of the level
  bool by_points = false;  // match::Rules::Points
  bool won = false;        // the match
  Time decided = 0;        // when the last of the rounds ended, 0 before that
  std::string match_point;  // who can win the match with this round, can be empty
  bool last_round = false;  // of a fixed number
  match::Rules rules;      // of the room
  bool can_kick = false;
  bool can_end_round = false;
  std::vector<bool> new_best;  // for each of the rounds
  std::optional<Time> best;    // own time for this level before the match
  std::string reason;
  std::string opponent;  // the names of all others
  bool fall_rescue = true;  // in this level
  std::string hint;         // about the settings of this level

  // Of the room with other players, if there is one
  bool in_room = false;
  match::Room::State room = match::Room::State::Closed;
  int in_room_with = 0;  // others
  bool own_rematch = false;
  std::string ready, not_ready;  // names of others who want the next match, or not yet
  bool can_invite = false;
  int match_number = 0;
  std::string note;  // why nobody is there any more

  // Ranked
  bool ranked = false;  // this room, or the result of its match
  int own_rating = 0;  // before the match
  std::optional<int> new_rating;         // empty: it does not count, or not yet
  std::optional<Time> searching_since;  // also while practising
  std::string found_name;  // somebody to play against is there, not empty until the match begins
  int found_rating = 0;
  Time found_since = 0, found_start = 0;  // it begins about then

  bool practice = false;  // one level, alone
  std::optional<Time> practice_best;  // since the start of the game
  std::string practice_room;  // where the player is, for example "B"
  std::string practice_from;  // where they began, empty: at the start of the level
};
View GetView();
const stats::History& GetHistory();  // main thread

// All of these on the main thread. Empty string on success, otherwise what is wrong.
std::string StartSolo(match::SimulatedOpponent::Habits habits, std::vector<std::string> pool, std::optional<std::uint64_t> seed);
// One level alone, as often as somebody likes. The search goes on. Also instead of the practice that is running.
// `room`: begins there, for example "B". The time does not count as the best one then.
std::string StartPractice(const std::string& area, const std::string& room = {});
std::string SwitchRoom(bool back);  // while practising
// A room with other players, on this side as the host or as the guest.
std::string EnterRoom(match::Role role, std::unique_ptr<net::Transport> transport, const std::string& own_name);
// The same through Steam, for friends.
std::string HostSteamRoom();
std::string JoinSteamRoom(std::uint64_t host);
bool RoomOpen();  // our room, for one more friend
// Looks for anybody who looks, too. The match starts by itself. `port`: for several games on one computer.
std::string StartQueue(int port = 0);
void StopQueue();
std::string StartMatch(std::vector<std::string> pool, std::optional<std::uint64_t> seed);  // host only
std::string Rematch();
net::Transport* Connection();  // null without a room
std::string RestartLevel();  // the clock runs on
std::string GiveUpRound();
std::string EndRound();  // host only, once out of it: does not wait for those who still race
std::string Kick(match::PlayerId player);  // host of a room for friends
std::string Leave();  // the match, its result, or the room. Practice first, a search goes on then
// In the config: for the level of the match, without a match for all of them.
void SetFallRescue(bool on);
bool BlocksInput();   // nobody may move before the start
void Tick();          // once per frame

}  // namespace potcsr::ranked
