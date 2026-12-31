#include "net/steam.h"

#include <steam/isteamnetworkingsockets.h>

#include <algorithm>
#include <map>
#include <set>
#include <utility>

namespace potcsr::net {
namespace {

constexpr int kPort = 0;
constexpr int kLeftCode = k_ESteamNetConnectionEnd_App_Min + 1, kRefusedCode = k_ESteamNetConnectionEnd_App_Min + 2;
constexpr int kMaxPerPoll = 512;  // the rest waits for the next frame
constexpr int kMaxSize = 64 * 1024;

class SteamTransport;
std::set<SteamTransport*> g_live;  // callbacks may still arrive for one that is gone

class SteamTransport final : public Transport {
 public:
  SteamTransport(ISteamNetworkingSockets* sockets, std::function<bool(std::uint64_t)> accept, int most) : sockets_(sockets), accept_(std::move(accept)), most_(most) { g_live.insert(this); }
  ~SteamTransport() override {
    g_live.erase(this);
    while (!peers_.empty()) Disconnect(peers_.begin()->first);
    if (listen_ != k_HSteamListenSocket_Invalid) sockets_->CloseListenSocket(listen_);
  }
  SteamTransport(const SteamTransport&) = delete;
  SteamTransport& operator=(const SteamTransport&) = delete;

  bool Host(bool hidden) {
    SteamNetworkingConfigValue_t options[kOptions + 1];
    SetOptions(options);
    listen_ = sockets_->CreateListenSocketP2P(kPort, kOptions + hidden, options);
    return listen_ != k_HSteamListenSocket_Invalid;
  }

  bool Join(std::uint64_t host, bool hidden) {
    SteamNetworkingConfigValue_t options[kOptions + 1];
    SetOptions(options);
    SteamNetworkingIdentity identity;
    identity.SetSteamID64(host);
    return SetHost(sockets_->ConnectP2P(identity, kPort, kOptions + hidden, options));
  }

  std::vector<Event> Poll() override {
    sockets_->RunCallbacks();
    for (const auto& [peer, connection] : peers_) Receive(peer, connection);
    return std::exchange(events_, {});
  }

  void Send(Peer peer, std::string_view data, bool reliable) override {
    const auto found = peers_.find(peer);
    if (found == peers_.end()) return;
    const int flags = reliable ? k_nSteamNetworkingSend_ReliableNoNagle : k_nSteamNetworkingSend_UnreliableNoNagle;
    sockets_->SendMessageToConnection(found->second, data.data(), static_cast<std::uint32_t>(data.size()), flags, nullptr);
  }

  void Disconnect(Peer peer) override {
    const auto found = peers_.find(peer);
    if (found == peers_.end()) return;
    sockets_->CloseConnection(found->second, kLeftCode, "left", true);
    peers_.erase(found);
  }

  bool Connected() const override { return !peers_.empty(); }

  std::uint64_t User(Peer peer) const override {
    SteamNetConnectionInfo_t info;
    const auto found = peers_.find(peer);
    return found != peers_.end() && sockets_->GetConnectionInfo(found->second, &info) ? info.m_identityRemote.GetSteamID64() : 0;
  }

 private:
  static constexpr int kOptions = 4;  // and one more for hidden connections
  void SetOptions(SteamNetworkingConfigValue_t* options) {
    options[0].SetPtr(k_ESteamNetworkingConfig_Callback_ConnectionStatusChanged, reinterpret_cast<void*>(&OnStatus));
    options[1].SetInt64(k_ESteamNetworkingConfig_ConnectionUserData, static_cast<std::int64_t>(reinterpret_cast<std::intptr_t>(this)));
    options[2].SetInt32(k_ESteamNetworkingConfig_TimeoutConnected, 10000);  // the library answers on its own thread, also while a level loads
    options[3].SetInt32(k_ESteamNetworkingConfig_TimeoutInitial, 20000);    // the first contact with the relays takes a while
    options[kOptions].SetInt32(k_ESteamNetworkingConfig_P2P_Transport_ICE_Enable, k_nSteamNetworkingConfig_P2P_Transport_ICE_Enable_Disable);
  }

  bool SetHost(HSteamNetConnection connection) {
    if (connection == k_HSteamNetConnection_Invalid) return false;
    peers_[kHost] = connection;
    return true;
  }

  void Receive(Peer peer, HSteamNetConnection connection) {
    SteamNetworkingMessage_t* message = nullptr;
    for (int i = 0; i < kMaxPerPoll && sockets_->ReceiveMessagesOnConnection(connection, &message, 1) > 0; ++i) {
      if (message->m_cbSize > 0 && message->m_cbSize <= kMaxSize) {
        events_.push_back({Event::Kind::Data, peer, {static_cast<const char*>(message->m_pData), static_cast<std::size_t>(message->m_cbSize)}});
      }
      message->Release();
    }
  }

  static void OnStatus(SteamNetConnectionStatusChangedCallback_t* info) {
    auto* self = reinterpret_cast<SteamTransport*>(static_cast<std::intptr_t>(info->m_info.m_nUserData));
    if (g_live.contains(self)) self->OnStatusChanged(*info);
  }

  void OnStatusChanged(const SteamNetConnectionStatusChangedCallback_t& info) {
    const auto known = std::ranges::find(peers_, info.m_hConn, &std::pair<const Peer, HSteamNetConnection>::second);
    switch (info.m_info.m_eState) {
      case k_ESteamNetworkingConnectionState_Connecting:
        if (info.m_info.m_hListenSocket == k_HSteamListenSocket_Invalid) break;  // our own attempt
        if (known != peers_.end()) break;
        if (static_cast<int>(peers_.size()) >= most_ || !accept_ || !accept_(info.m_info.m_identityRemote.GetSteamID64()) ||
            sockets_->AcceptConnection(info.m_hConn) != k_EResultOK) {
          sockets_->CloseConnection(info.m_hConn, kRefusedCode, "refused", false);
          break;
        }
        peers_[++last_peer_] = info.m_hConn;
        break;
      case k_ESteamNetworkingConnectionState_Connected:
        if (known != peers_.end()) events_.push_back({Event::Kind::Connected, known->first});
        break;
      case k_ESteamNetworkingConnectionState_ClosedByPeer:
      case k_ESteamNetworkingConnectionState_ProblemDetectedLocally:
        if (known != peers_.end()) {
          Receive(known->first, known->second);  // what arrived before the end, as long as the handle is valid
          events_.push_back({Event::Kind::Disconnected, known->first, info.m_info.m_eEndReason == kLeftCode ? std::string(kLeft) : info.m_info.m_szEndDebug});
          peers_.erase(known);
        }
        sockets_->CloseConnection(info.m_hConn, 0, nullptr, false);
        break;
      default: break;
    }
  }

  ISteamNetworkingSockets* const sockets_;
  const std::function<bool(std::uint64_t)> accept_;
  const int most_;
  HSteamListenSocket listen_ = k_HSteamListenSocket_Invalid;
  std::map<Peer, HSteamNetConnection> peers_;
  Peer last_peer_ = kHost;
  std::vector<Event> events_;
};

}  // namespace

std::unique_ptr<Transport> HostSteam(ISteamNetworkingSockets* steam, std::function<bool(std::uint64_t)> accept, int most, bool hidden, std::string& error) {
  if (steam) {
    if (auto transport = std::make_unique<SteamTransport>(steam, std::move(accept), most); transport->Host(hidden)) return transport;
  }
  error = steam ? "Steam does not let us listen" : "no Steam";
  return nullptr;
}

std::unique_ptr<Transport> JoinSteam(ISteamNetworkingSockets* steam, std::uint64_t host, bool hidden, std::string& error) {
  if (steam) {
    if (auto transport = std::make_unique<SteamTransport>(steam, nullptr, 1); transport->Join(host, hidden)) return transport;
  }
  error = steam ? "Steam does not let us connect" : "no Steam";
  return nullptr;
}

}  // namespace potcsr::net
