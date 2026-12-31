#include "match/match.h"

#include <algorithm>
#include <utility>

#include "match/levels.h"

namespace potcsr::match {

using Type = Message::Type;

const char* NameOf(Phase phase) {
  switch (phase) {
    case Phase::Idle: return "idle";
    case Phase::Loading: return "loading";
    case Phase::Ready: return "ready";
    case Phase::Countdown: return "countdown";
    case Phase::Racing: return "racing";
    case Phase::MatchResult: return "result";
    case Phase::Aborted: return "aborted";
  }
  return "?";
}

const char* NameOf(Reason reason) {
  switch (reason) {
    case Reason::None: return "";
    case Reason::Left: return "left";
    case Reason::ConnectionLost: return "connection lost";
    case Reason::NoAnswer: return "no answer";
    case Reason::OtherVersion: return "other version";
    case Reason::OwnLevel: return "own level did not load";
    case Reason::OtherLevel: return "other level did not load";
    case Reason::RoomFull: return "room full";
    case Reason::RoomBusy: return "a match is running there";
    case Reason::Kicked: return "kicked";
  }
  return "?";
}

std::optional<Time> Round::TimeOf(PlayerId player) const {
  const auto found = times.find(player);
  return found != times.end() ? std::optional(found->second) : std::nullopt;
}

Match::Match(Role role, Settings settings) : role_(role), settings_(std::move(settings)), self_(role == Role::Host ? kHostPlayer : settings_.self) {
  for (const PlayerId id : settings_.players) players_.push_back({.id = id});
  if (!Of(self_)) players_.push_back({.id = self_});
  if (role_ == Role::Host) {
    order_ = settings_.rules.levels.empty() ? DefaultPool() : settings_.rules.levels;
    if (!settings_.rules.in_order) order_ = Shuffled(std::move(order_), settings_.seed);
  }
}

const Player* Match::Of(PlayerId id) const {
  const auto found = std::ranges::find(players_, id, &Player::id);
  return found != players_.end() ? &*found : nullptr;
}

int Match::Active() const {
  return static_cast<int>(std::ranges::count_if(players_, [](const Player& p) { return !p.out && !p.gone; }));
}

int Match::other_points() const {
  int best = 0;
  for (const Player& p : players_) if (p.id != self_) best = std::max(best, p.points);
  return best;
}

PlayerId Match::leader() const {
  const Player* best = nullptr;
  bool shared = false;
  for (const Player& p : players_) {
    if (p.gone) continue;
    if (!best || p.points > best->points) best = &p, shared = false;
    else shared |= p.points == best->points;
  }
  return best && !shared ? best->id : kNobody;
}

void Match::Begin(Time now) {
  if (role_ == Role::Host && phase_ == Phase::Idle) NextRound(now);
}

void Match::NextRound(Time now) {
  // Again from the start when all have been played.
  const std::string area = order_[static_cast<std::size_t>(round_) % order_.size()];
  const auto seed = static_cast<std::uint32_t>((settings_.seed + static_cast<std::uint64_t>(round_ + 1)) * 0x9E3779B97F4A7C15u >> 32);
  Send({.type = Type::Start, .round = round_ + 1, .area = area, .seed = seed});
  StartRound(round_ + 1, area, seed, now);
}

void Match::StartRound(int round, const std::string& area, std::uint32_t seed, Time now) {
  round_ = round;
  area_ = area;
  seed_ = seed;
  for (Player& p : players_) {
    p.loaded = p.out = false;
    p.in_round = !p.gone;
    p.place = 0;
    p.time.reset();
  }
  loading_.reset();
  best_round_trip_.reset();
  last_ping_ = 0;
  phase_ = Phase::Loading;
  phase_since_ = now;
  load_ = area;
}

void Match::Loaded(Time now) {
  if (phase_ != Phase::Loading) return;
  phase_ = Phase::Ready;
  if (role_ == Role::Host) {
    Of(self_)->loaded = true;
    StartIfAllLoaded(now);
  } else {
    TellLoaded();
  }
}

void Match::StartIfAllLoaded(Time now) {
  if (phase_ != Phase::Ready || !std::ranges::all_of(players_, [](const Player& p) { return p.loaded || p.gone; })) return;
  start_ = now + settings_.countdown;
  phase_ = Phase::Countdown;
  Send({.type = Type::Go, .round = round_, .time = start_});
}

void Match::Finished(Time now, Time in_loading_screens) {
  if (phase_ != Phase::Racing || own_time() || given_up()) return;
  const Time time = now - start_;
  loading_ = in_loading_screens;
  Of(self_)->time = time;
  if (role_ == Role::Guest || by_points()) Send({.type = Type::Finish, .round = round_, .who = self_, .time = time, .other = in_loading_screens});
}

void Match::GiveUp(Time now) {
  if (phase_ != Phase::Racing || own_time() || given_up()) return;
  Of(self_)->out = true;
  Send({.type = Type::GiveUp, .round = round_, .who = self_});
  DecideIfOneIsLeft(now);
}

void Match::Reached(int place) {
  Player& own = *Of(self_);
  if (phase_ != Phase::Racing || !place || own.place == place) return;
  own.place = place;
  Send({.type = Type::Place, .round = round_, .who = self_, .place = place});
}

void Match::EndRound(Time now) {
  if (role_ == Role::Host && phase_ == Phase::Racing && by_points()) DecideByTimes(now);
}

void Match::DecideIfOneIsLeft(Time now) {
  if (role_ != Role::Host || phase_ != Phase::Racing || Active() > 1) return;
  const auto last = std::ranges::find_if(players_, [](const Player& p) { return !p.out && !p.gone; });
  Decide(last != players_.end() ? last->id : kNobody, now);
}

void Match::Leave(PlayerId id, Reason reason, Time now) {
  Player* const player = Of(id);
  if (role_ != Role::Host || !player || player->gone || phase_ == Phase::Idle || phase_ == Phase::MatchResult || phase_ == Phase::Aborted) return;
  player->gone = true;
  if (std::ranges::count(players_, false, &Player::gone) < 2) return Abort(reason);
  Send({.type = Type::Left, .round = round_, .who = id});
  StartIfAllLoaded(now);
  DecideIfOneIsLeft(now);
}

void Match::End(Reason reason) {
  reason_ = reason;
  phase_ = Phase::Aborted;
}

void Match::Abort(Reason reason) {
  if (phase_ == Phase::Idle || phase_ == Phase::MatchResult || phase_ == Phase::Aborted) return;
  End(reason);
  Send({.type = Type::Bye, .round = round_, .reason = reason});
}

// Not before the clock of the host is known, otherwise the start would be at a wrong time.
void Match::TellLoaded() {
  if (role_ != Role::Guest || phase_ != Phase::Ready || Of(self_)->loaded || !best_round_trip_) return;
  Of(self_)->loaded = true;
  Send({.type = Type::Loaded, .round = round_});
}

void Match::Receive(const Message& m, Time now) {
  if (phase_ == Phase::MatchResult || phase_ == Phase::Aborted) return;
  if (m.type == Type::Bye) {
    const Reason reason = m.reason == Reason::OwnLevel ? Reason::OtherLevel : m.reason == Reason::OtherLevel ? Reason::OwnLevel : m.reason;
    return role_ == Role::Host ? Leave(m.peer, reason, now) : End(reason);
  }
  if (role_ == Role::Host) {
    Player* const player = Of(m.peer);
    if (!player || player->gone) return;
    if (m.type == Type::Ping) return Send({.type = Type::Pong, .peer = m.peer, .time = m.time, .other = now});
    if (m.round != round_) return;  // late, that round is over
    if (m.type == Type::Loaded) {
      player->loaded = true;
      StartIfAllLoaded(now);
    } else if (m.type == Type::Finish && phase_ == Phase::Racing && !player->out) {
      player->time = m.time;
      if (by_points()) Send({.type = Type::Finish, .round = round_, .who = m.peer, .time = m.time});
    } else if (m.type == Type::Place && (phase_ == Phase::Racing || phase_ == Phase::Countdown)) {
      player->place = m.place;
      Send({.type = Type::Place, .round = round_, .who = m.peer, .place = m.place});
    } else if (m.type == Type::GiveUp && phase_ == Phase::Racing && !player->time) {
      player->out = true;
      Send({.type = Type::GiveUp, .round = round_, .who = m.peer});
      DecideIfOneIsLeft(now);
    }
    return;
  }
  switch (m.type) {
    case Type::Start:
      if (m.round == round_ + 1) StartRound(m.round, m.area, m.seed, now);
      break;
    case Type::Go:
      if (m.round != round_ || phase_ != Phase::Ready) break;
      start_ = m.time - clock_offset_;
      phase_ = Phase::Countdown;
      break;
    case Type::Result:
      if (m.round != round_) break;
      for (Player& p : players_) p.time = m.times.contains(p.id) ? std::optional(m.times.at(p.id)) : std::nullopt;
      Record(m);
      break;
    case Type::GiveUp:
      if (Player* const p = Of(m.who); p && m.round == round_) p->out = true;
      break;
    case Type::Finish:
      if (Player* const p = Of(m.who); p && p->id != self_ && m.round == round_) p->time = m.time;
      break;
    case Type::Place:
      if (Player* const p = Of(m.who); p && p->id != self_ && m.round == round_) p->place = m.place;
      break;
    case Type::Left:
      if (Player* const p = Of(m.who)) p->gone = true;
      break;
    case Type::Pong: {
      const Time round_trip = now - m.time;
      if (round_trip < 0 || (best_round_trip_ && round_trip >= *best_round_trip_)) break;
      best_round_trip_ = round_trip;
      clock_offset_ = m.other - (m.time + round_trip / 2);
      TellLoaded();
      break;
    }
    default: break;
  }
}

void Match::Update(Time now) {
  if (phase_ == Phase::Countdown && now >= start_) phase_ = Phase::Racing;
  // The host decides about the others, a guest gives them some time for it.
  if (phase_ == Phase::Loading && now - phase_since_ > kLoadTimeout) return Abort(Reason::OwnLevel);
  if (phase_ == Phase::Ready && now - phase_since_ > kLoadTimeout + (role_ == Role::Guest ? 10 * kSecond : 0)) {
    if (role_ == Role::Guest) return Abort(Reason::OtherLevel);
    std::vector<PlayerId> missing;
    for (const Player& p : players_) if (!p.loaded && !p.gone) missing.push_back(p.id);
    for (const PlayerId id : missing) {
      Send({.type = Type::Bye, .peer = id, .round = round_, .reason = Reason::OtherLevel});
      Leave(id, Reason::OtherLevel, now);
    }
    return;
  }
  if (role_ == Role::Guest) {
    if ((phase_ == Phase::Loading || phase_ == Phase::Ready) && now - last_ping_ >= kSecond / 5) {
      last_ping_ = now;
      Send({.type = Type::Ping, .time = now});
    }
    return;
  }
  if (phase_ != Phase::Racing) return;
  std::optional<Time> first, last;
  int racing = 0;
  for (const Player& p : players_) {
    if (!p.time) racing += !p.out && !p.gone;
    else first = std::min(first.value_or(*p.time), *p.time), last = std::max(last.value_or(*p.time), *p.time);
  }
  if (!first || racing > (by_points() ? 1 : static_cast<int>(players_.size()))) return;
  if (racing && now < start_ + (by_points() ? *last : *first) + kGrace) return;
  DecideByTimes(now);
}

// By the measured times, not by who was heard of first.
void Match::DecideByTimes(Time now) {
  std::optional<Time> best;
  PlayerId winner = kNobody;
  for (const Player& p : players_) {
    if (!p.time || (best && *p.time > *best)) continue;
    winner = best == p.time ? kNobody : p.id;
    best = p.time;
  }
  Decide(winner, now);
}

std::map<PlayerId, int> Match::PointsFor(PlayerId winner) const {
  if (!by_points()) return winner == kNobody ? std::map<PlayerId, int>{} : std::map<PlayerId, int>{{winner, 1}};
  const auto rank = [](const Player& p) { return p.time ? std::pair(0, *p.time) : std::pair(p.out || p.gone ? 2 : 1, Time{0}); };
  std::map<PlayerId, int> points;
  for (const Player& p : players_) {
    if (p.in_round) points[p.id] = static_cast<int>(std::ranges::count_if(players_, [&](const Player& other) { return other.in_round && rank(p) < rank(other); }));
  }
  return points;
}

// With the points of the last round. If several are in front, there is one more round.
bool Match::Over() const {
  const PlayerId first = leader();
  if (first == kNobody) return false;
  const Rules& rules = settings_.rules;
  return by_points() && rules.rounds ? static_cast<int>(rounds_.size()) >= rules.rounds : Of(first)->points >= rules.to_win;
}

std::vector<PlayerId> Match::MatchPoint() const {
  const Rules& rules = settings_.rules;
  std::vector<PlayerId> players;
  if (rounds_.empty() || (by_points() && rules.rounds)) return players;
  const auto there = static_cast<int>(std::ranges::count(players_, false, &Player::gone));
  const int most = by_points() ? there - 1 : 1;
  for (const Player& p : players_) if (!p.gone && p.points + most >= rules.to_win) players.push_back(p.id);
  return players;
}

bool Match::LastRound() const {
  const Rules& rules = settings_.rules;
  return by_points() && rules.rounds && static_cast<int>(rounds_.size()) + 1 >= rules.rounds;
}

void Match::Decide(PlayerId winner, Time now) {
  Message result{.type = Type::Result, .round = round_, .who = winner, .points = PointsFor(winner)};
  for (const Player& p : players_) if (p.time) result.times[p.id] = *p.time;
  Record(result);
  result.over = Over();
  if (result.over) phase_ = Phase::MatchResult;
  Send(std::move(result));
  if (phase_ != Phase::MatchResult) NextRound(now);
}

void Match::Record(const Message& result) {
  Round& round = rounds_.emplace_back(Round{.number = round_, .area = area_, .winner = result.who, .loading = loading_});
  for (const Player& p : players_) if (p.time) round.times[p.id] = *p.time;
  if (by_points()) round.points = result.points;
  for (const auto& [id, points] : result.points) if (Player* const p = Of(id)) p->points += points;
  if (result.over) phase_ = Phase::MatchResult;
}

void Match::Send(Message message) { outgoing_.push_back(std::move(message)); }

std::vector<Message> Match::TakeOutgoing() { return std::exchange(outgoing_, {}); }

std::optional<std::string> Match::TakeLoad() { return std::exchange(load_, std::nullopt); }

}  // namespace potcsr::match
