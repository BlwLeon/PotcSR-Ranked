#pragma once
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "match/match.h"

// What the games send each other, one JSON object per packet. See docs/protocol.md.
namespace potcsr::match {

inline constexpr int kProtocol = 4;  // raise it with every change that an older version does not understand

struct Hello {
  int protocol = kProtocol;
  std::string version = POTCSR_VERSION;
  std::string name;
  int rating = 0;  // 0: this match is not rated
};

struct Member {  // of a room
  PlayerId id = 0;
  std::string name;
  std::uint64_t user = 0;  // SteamID64
  int rating = 0;
  bool ready = false;      // for the next match
};
inline constexpr int kMaxPlayers = 4;

struct Packet {
  enum class Type { Hello, Members, Rules, Refused, Match, Rematch };
  Type type{};
  Hello hello{};
  std::vector<Member> members{};  // Members: from the host, all of them after every change
  PlayerId you = 0;               // Members
  Rules rules{};                  // Rules: from the host, for the next match
  Reason refused = Reason::None;  // Refused
  int match = 0;  // Match: which one in this room, counted from 1. Late messages of the last one must not touch the next.
  Message message{};
};

std::string Encode(const Packet& packet);
std::optional<Packet> Decode(std::string_view data);  // nothing for anything that we do not know, it comes from outside

}  // namespace potcsr::match
