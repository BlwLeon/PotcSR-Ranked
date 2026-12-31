#pragma once
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "match/match.h"
#include "match/protocol.h"
#include "net/transport.h"

namespace potcsr::match {

// Up to kMaxPlayers players and their matches, one after the other. Knows the network but not the game.
//
// The host is connected to everybody and tells all of them who is there. A player keeps the number of their connection.
// While a match is running nobody can come in.
class Room {
 public:
  enum class State {
    Waiting,  // for somebody else, or for an answer from the host
    Lobby,    // at least two are here, no match has begun
    Playing,  // there is a match, maybe with its result
    Closed,   // the guest cannot stay: see problem()
  };

  // `name`: how the others see us. `rating`: 0 if nothing is at stake. `most`: players, for the host
  Room(Role role, std::unique_ptr<net::Transport> transport, std::string name, std::uint64_t user = 0, int rating = 0, int most = kMaxPlayers);

  void Update(Time now);       // receives, first in every frame
  void UpdateMatch(Time now);  // sends what the match has to say, last in every frame with a match
  bool Start(Time now, std::uint64_t seed);  // host only, from the lobby
  void SetRules(Rules rules);  // host only, for the next match. Everybody sees them. Not in rated rooms
  bool Kick(PlayerId player, Time now);  // host only. That one cannot come back into this room
  // After a match. The next one starts as soon as all want it, the host gives the seed.
  void WantRematch(Time now, std::uint64_t seed);

  State state() const { return state_; }
  Role role() const { return role_; }
  Match* match() { return match_.get(); }
  int match_number() const { return number_; }
  const std::vector<Member>& members() const { return members_; }  // the host first, with ourselves. Empty until the host has answered
  PlayerId self() const { return self_; }
  bool others() const { return members_.size() > 1; }
  bool open() const { return role_ == Role::Host && !Running() && static_cast<int>(members_.size()) < most_; }  // one more can come in
  int rating() const { return rating_; }
  const Rules& rules() const { return rules_; }
  Reason problem() const { return problem_; }  // why the last one left or could not join, and who that was
  const std::string& problem_name() const { return problem_name_; }
  net::Transport& transport() { return *transport_; }

 private:
  void Receive(net::Peer peer, const Packet& packet, Time now);
  void Join(net::Peer peer, const Hello& hello);
  void Lost(net::Peer peer, Reason reason, Time now);
  void Close(Reason reason);
  void Refuse(net::Peer peer, Reason reason);
  void SetMembers(std::vector<Member> members);
  void TellMembers();
  void Send(net::Peer peer, const Packet& packet, bool reliable = true) { transport_->Send(peer, Encode(packet), reliable); }
  bool Running() const;
  Member* Of(PlayerId id);
  void BeginIfAllReady(Time now);
  void Begin(Time now, std::uint64_t seed);

  const Role role_;
  const std::unique_ptr<net::Transport> transport_;
  const std::string name_;
  const std::uint64_t user_;
  const int rating_, most_;
  State state_ = State::Waiting;
  PlayerId self_ = kHostPlayer;
  std::vector<Member> members_;
  bool answered_ = false;  // for a guest: the host has the same version
  std::unique_ptr<Match> match_;
  int number_ = 0;
  Rules rules_;
  std::vector<Member> banned_;
  std::uint64_t seed_ = 0;  // of the next match
  Reason problem_ = Reason::None;
  std::string problem_name_;
};

}  // namespace potcsr::match
