#include "match/room.h"

#include <algorithm>
#include <utility>

namespace potcsr::match {

Room::Room(Role role, std::unique_ptr<net::Transport> transport, std::string name, std::uint64_t user, int rating, int most)
    : role_(role), transport_(std::move(transport)), name_(std::move(name)), user_(user), rating_(rating), most_(most) {
  if (role_ == Role::Host) members_.push_back({.id = kHostPlayer, .name = name_, .user = user, .rating = rating_, .ready = true});
}

bool Room::Running() const { return match_ && match_->phase() != Phase::MatchResult && match_->phase() != Phase::Aborted; }

Member* Room::Of(PlayerId id) {
  const auto found = std::ranges::find(members_, id, &Member::id);
  return found != members_.end() ? &*found : nullptr;
}

void Room::Update(Time now) {
  for (const auto& event : transport_->Poll()) {
    using Kind = net::Event::Kind;
    if (event.kind == Kind::Connected) {
      Send(event.peer, {.type = Packet::Type::Hello, .hello = {.name = name_, .rating = rating_}});
    } else if (event.kind == Kind::Disconnected) {
      Lost(event.peer, event.data == net::kLeft ? Reason::Left : Of(event.peer) ? Reason::ConnectionLost : Reason::NoAnswer, now);
    } else if (const auto packet = Decode(event.data)) {
      Receive(event.peer, *packet, now);
    }
  }
}

void Room::UpdateMatch(Time now) {
  if (!match_) return;
  match_->Update(now);
  for (auto& message : match_->TakeOutgoing()) {
    const bool clock = message.type == Message::Type::Ping || message.type == Message::Type::Pong;  // worthless when late
    const PlayerId to = message.peer;
    const Packet packet{.type = Packet::Type::Match, .match = number_, .message = std::move(message)};
    if (role_ == Role::Guest) {
      Send(net::kHost, packet, !clock);
    } else {
      for (const Member& m : members_) if (m.id != self_ && (to == kNobody || to == m.id)) Send(m.id, packet, !clock);
    }
  }
}

void Room::Receive(net::Peer peer, const Packet& p, Time now) {
  using Type = Packet::Type;
  if (state_ == State::Closed) return;
  if (p.type == Type::Hello) {
    if (p.hello.protocol != kProtocol) {
      transport_->Disconnect(peer);  // the other side notices it by itself, both have sent their version
      return Lost(peer, Reason::OtherVersion, now);
    }
    answered_ = true;
    if (role_ == Role::Host) Join(peer, p.hello);
    return;
  }
  if (role_ == Role::Host) {
    Member* const sender = Of(peer);
    if (!sender) return;
    if (p.type == Type::Rematch && p.match == number_) {
      sender->ready = true;
      TellMembers();
      BeginIfAllReady(now);
    } else if (p.type == Type::Match && match_ && p.match == number_) {
      Message message = p.message;
      message.peer = peer;
      match_->Receive(message, now);
    }
    return;
  }
  if (!answered_) return;
  if (p.type == Type::Refused) return Close(p.refused);
  if (p.type == Type::Rules) {
    rules_ = p.rules;
    return;
  }
  if (p.type == Type::Members) {
    self_ = p.you;
    return SetMembers(p.members);
  }
  if (p.type != Type::Match || members_.empty()) return;
  // The first message of the next match. Whoever has just come in knows its number from this.
  if (p.match > number_ && p.message.type == Message::Type::Start && p.message.round == 1) {
    number_ = p.match - 1;
    Begin(now, 0);
  }
  if (match_ && p.match == number_) match_->Receive(p.message, now);
}

void Room::Refuse(net::Peer peer, Reason reason) {
  Send(peer, {.type = Packet::Type::Refused, .refused = reason});
  transport_->Disconnect(peer);
}

void Room::Join(net::Peer peer, const Hello& hello) {
  if (Of(peer)) return;
  if (static_cast<int>(members_.size()) >= most_) return Refuse(peer, Reason::RoomFull);
  if (Running()) return Refuse(peer, Reason::RoomBusy);
  // Several games on one computer have the same account, then the name has to do.
  const std::uint64_t user = transport_->User(peer);
  const auto is_banned = [&](const Member& m) { return m.user && m.user != user_ ? m.user == user : m.name == hello.name; };
  if (std::ranges::any_of(banned_, is_banned)) return Refuse(peer, Reason::Kicked);
  problem_ = Reason::None;
  auto members = members_;
  members.push_back({.id = peer, .name = hello.name, .user = user, .rating = hello.rating, .ready = true});
  SetMembers(std::move(members));
  TellMembers();
  Send(peer, {.type = Packet::Type::Rules, .rules = rules_});
}

void Room::SetRules(Rules rules) {
  rules = Cleaned(std::move(rules));
  if (role_ != Role::Host || rating_ > 0 || rules == rules_) return;
  rules_ = std::move(rules);
  for (const Member& m : members_) if (m.id != self_) Send(m.id, {.type = Packet::Type::Rules, .rules = rules_});
}

bool Room::Kick(PlayerId player, Time now) {
  const Member* const member = Of(player);
  if (role_ != Role::Host || rating_ > 0 || !member || player == self_) return false;
  banned_.push_back(*member);
  Refuse(player, Reason::Kicked);
  Lost(player, Reason::Kicked, now);
  return true;
}

void Room::TellMembers() {
  if (role_ != Role::Host) return;
  for (const Member& m : members_) if (m.id != self_) Send(m.id, {.type = Packet::Type::Members, .members = members_, .you = m.id});
}

void Room::SetMembers(std::vector<Member> members) {
  for (const Member& before : members_) {
    if (std::ranges::find(members, before.id, &Member::id) != members.end()) continue;
    problem_name_ = before.name;
    if (role_ == Role::Guest) problem_ = Reason::Left;
  }
  if (members.size() > members_.size()) problem_ = Reason::None;
  members_ = std::move(members);
  if (state_ == State::Waiting && others()) state_ = State::Lobby;
  if (state_ == State::Lobby && !others()) state_ = State::Waiting;
}

void Room::Lost(net::Peer peer, Reason reason, Time now) {
  if (role_ == Role::Guest) return Close(reason);
  if (match_) match_->Leave(peer, reason, now);  // nothing happens if there is a result already
  if (!Of(peer)) {
    // Somebody who never got in. That matters only as long as nobody else is here.
    if (!others() && reason != Reason::NoAnswer) problem_ = reason, problem_name_.clear();
    return;
  }
  auto members = members_;
  std::erase_if(members, [&](const Member& m) { return m.id == peer; });
  SetMembers(std::move(members));
  problem_ = reason;
  TellMembers();
  if (match_) BeginIfAllReady(now);  // the others may have waited for this one
}

void Room::Close(Reason reason) {
  if (state_ == State::Closed) return;  // the end of the connection comes after the reason for it
  problem_ = reason;
  problem_name_ = members_.empty() ? "" : members_.front().name;
  if (match_) {
    match_->Abort(reason);
    match_->TakeOutgoing();
  }
  members_.clear();
  state_ = State::Closed;
}

bool Room::Start(Time now, std::uint64_t seed) {
  if (role_ != Role::Host || state_ != State::Lobby) return false;
  Begin(now, seed);
  return true;
}

void Room::Begin(Time now, std::uint64_t seed) {
  Settings settings{.rules = rules_, .seed = seed, .players = {}, .self = self_};
  for (Member& m : members_) {
    settings.players.push_back(m.id);
    m.ready = false;
  }
  match_ = std::make_unique<Match>(role_, std::move(settings));
  ++number_;
  problem_ = Reason::None;
  state_ = State::Playing;
  match_->Begin(now);
}

void Room::WantRematch(Time now, std::uint64_t seed) {
  Member* const own = Of(self_);
  if (!own || !others() || !match_ || Running() || own->ready) return;
  own->ready = true;
  seed_ = seed;
  if (role_ == Role::Guest) return Send(net::kHost, {.type = Packet::Type::Rematch, .match = number_});
  TellMembers();
  BeginIfAllReady(now);
}

void Room::BeginIfAllReady(Time now) {
  if (role_ == Role::Host && !Running() && others() && std::ranges::all_of(members_, &Member::ready)) Begin(now, seed_);
}

}  // namespace potcsr::match
