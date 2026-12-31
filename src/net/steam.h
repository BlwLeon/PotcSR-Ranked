#pragma once
#include <functional>
#include <memory>
#include <string>

#include "net/transport.h"

class ISteamNetworkingSockets;

// Between Steam users, through Valve's network: encrypted, and both sides are who they claim to be.
namespace potcsr::net {

// `accept` decides who may come in, `most` guests at the same time. `hidden`: only through Valve's relays, so that strangers
// do not learn our address. Null and an error if there is no Steam.
std::unique_ptr<Transport> HostSteam(ISteamNetworkingSockets* steam, std::function<bool(std::uint64_t user)> accept, int most, bool hidden, std::string& error);
std::unique_ptr<Transport> JoinSteam(ISteamNetworkingSockets* steam, std::uint64_t host, bool hidden, std::string& error);

}  // namespace potcsr::net
