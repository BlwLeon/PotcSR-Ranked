#pragma once
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

// The connections between a host and its guests. Guests are not connected to each other. Main thread only.
namespace potcsr::net {

using Peer = int;
inline constexpr Peer kHost = 0;  // for a guest. The host counts its guests from 1 and never uses a number again.

struct Event {
  enum class Kind { Connected, Disconnected, Data };
  Kind kind{};
  Peer peer = kHost;
  std::string data{};  // Disconnected: kLeft or anything for the log
};
inline constexpr std::string_view kLeft = "left";  // the other side closed the connection itself

class Transport {
 public:
  virtual ~Transport() = default;  // tells the others
  // Everything since the last call, in order. Never blocks.
  virtual std::vector<Event> Poll() = 0;
  // Reliable data arrives in order, anything else may be lost or late. Nothing happens if that one is gone.
  virtual void Send(Peer peer, std::string_view data, bool reliable) = 0;
  // Ends this connection, without an event. Reliable data sent before should still arrive.
  virtual void Disconnect(Peer peer) = 0;
  virtual bool Connected() const = 0;  // to anybody, or just about to be
  virtual std::uint64_t User(Peer) const { return 0; }  // SteamID64, 0 without Steam
};

}  // namespace potcsr::net
