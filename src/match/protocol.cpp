#include "match/protocol.h"

#include <algorithm>
#include <array>
#include <nlohmann/json.hpp>

namespace potcsr::match {
namespace {

using nlohmann::json;
using Type = Message::Type;

constexpr std::array<std::pair<Type, const char*>, 11> kTypes{{{Type::Start, "start"}, {Type::Loaded, "loaded"}, {Type::Go, "go"},
                                                             {Type::Finish, "finish"}, {Type::GiveUp, "giveup"}, {Type::Left, "left"}, {Type::Place, "place"}, {Type::Result, "result"},
                                                             {Type::Ping, "ping"}, {Type::Pong, "pong"}, {Type::Bye, "bye"}}};

template <typename T>
void Put(json& j, const char* key, const T& value, const T& usual) {
  if (value != usual) j[key] = value;
}

std::string Name(const json& j) {
  auto name = j.value("name", "");
  if (name.size() > 64) name.resize(64);
  return name;
}

int Rating(const json& j) { return std::clamp(j.value("rating", 0), 0, 9999); }

// Nothing we would have to understand is lost: the names come from outside and may be broken.
std::string Text(const json& j) { return j.dump(-1, ' ', false, json::error_handler_t::replace); }

}  // namespace

std::string Encode(const Packet& p) {
  if (p.type == Packet::Type::Hello) return Text({{"t", "hello"}, {"protocol", p.hello.protocol}, {"version", p.hello.version}, {"name", p.hello.name}, {"rating", p.hello.rating}});
  if (p.type == Packet::Type::Rematch) return json{{"t", "rematch"}, {"match", p.match}}.dump();
  if (p.type == Packet::Type::Refused) return json{{"t", "refused"}, {"reason", static_cast<int>(p.refused)}}.dump();
  if (p.type == Packet::Type::Members) {
    json members = json::array();
    for (const Member& m : p.members) members.push_back({{"id", m.id}, {"name", m.name}, {"user", m.user}, {"rating", m.rating}, {"ready", m.ready}});
    return Text({{"t", "members"}, {"you", p.you}, {"members", std::move(members)}});
  }
  if (p.type == Packet::Type::Rules) {
    return Text({{"t", "rules"}, {"points", p.rules.mode == Rules::Mode::Points}, {"to_win", p.rules.to_win}, {"rounds", p.rules.rounds}, {"in_order", p.rules.in_order}, {"levels", p.rules.levels}});
  }
  const Message& m = p.message;
  json j{{"match", p.match}, {"round", m.round}};
  for (const auto& [type, name] : kTypes) if (type == m.type) j["t"] = name;
  Put(j, "area", m.area, {});
  Put(j, "seed", m.seed, std::uint32_t{0});
  Put(j, "time", m.time, Time{0});
  Put(j, "other", m.other, Time{0});
  Put(j, "who", m.who, kNobody);
  Put(j, "reason", static_cast<int>(m.reason), 0);
  Put(j, "place", m.place, 0);
  Put(j, "over", m.over, false);
  for (const auto& [player, time] : m.times) j["times"].push_back({player, time});
  for (const auto& [player, points] : m.points) j["points"].push_back({player, points});
  return j.dump();
}

std::optional<Packet> Decode(std::string_view data) {
  try {
    const json j = json::parse(data);
    const auto type = j.at("t").get<std::string>();
    Packet p;
    if (type == "hello") {
      p.type = Packet::Type::Hello;
      p.hello = {.protocol = j.at("protocol").get<int>(), .version = j.value("version", ""), .name = Name(j), .rating = Rating(j)};
      return p;
    }
    const int reason = j.value("reason", 0);
    if (reason < 0 || reason > static_cast<int>(Reason::Last)) return std::nullopt;
    if (type == "refused") {
      p.type = Packet::Type::Refused;
      p.refused = static_cast<Reason>(reason);
      return p;
    }
    if (type == "rules") {
      p.type = Packet::Type::Rules;
      p.rules = Cleaned({.mode = j.at("points").get<bool>() ? Rules::Mode::Points : Rules::Mode::WinnerOnly, .to_win = j.at("to_win").get<int>(), .rounds = j.at("rounds").get<int>(),
                         .in_order = j.at("in_order").get<bool>(), .levels = j.at("levels").get<std::vector<std::string>>()});
      return p;
    }
    if (type == "members") {
      p.type = Packet::Type::Members;
      p.you = j.at("you").get<int>();
      bool with_us = false;
      for (const auto& m : j.at("members")) {
        p.members.push_back({.id = m.at("id").get<int>(), .name = Name(m), .user = m.value("user", std::uint64_t{0}), .rating = Rating(m), .ready = m.value("ready", false)});
        with_us |= p.members.back().id == p.you;
      }
      if (!with_us || p.you == kHostPlayer || p.members.size() > kMaxPlayers || p.members.front().id != kHostPlayer) return std::nullopt;
      return p;
    }
    p.match = j.at("match").get<int>();
    if (type == "rematch") {
      p.type = Packet::Type::Rematch;
      return p;
    }
    const auto known = std::ranges::find_if(kTypes, [&](const auto& t) { return type == t.second; });
    if (known == kTypes.end()) return std::nullopt;
    p.type = Packet::Type::Match;
    p.message = {.type = known->first, .round = j.value("round", 0), .who = j.value("who", kNobody), .area = j.value("area", ""), .seed = j.value("seed", 0u), .time = j.value("time", Time{0}),
                 .other = j.value("other", Time{0}), .place = std::clamp(j.value("place", 0), 0, 9), .over = j.value("over", false), .reason = static_cast<Reason>(reason)};
    if (j.contains("points")) {
      for (const auto& each : j.at("points")) p.message.points[each.at(0).get<int>()] = each.at(1).get<int>();
    }
    if (j.contains("times")) {
      for (const auto& t : j.at("times")) p.message.times[t.at(0).get<int>()] = t.at(1).get<Time>();
    }
    return p;
  } catch (const json::exception&) {
    return std::nullopt;
  }
}

}  // namespace potcsr::match
