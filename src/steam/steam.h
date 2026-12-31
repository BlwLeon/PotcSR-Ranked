// The Steam the game was started with: friends, invitations, what friends see of us, and Valve's network.
// Uses the steamclient.dll that is in the process anyway, so no file of Steam comes along with the mod. Main thread only.
#pragma once
#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <vector>

class ISteamNetworkingSockets;

namespace potcsr::steam {

using UserId = std::uint64_t;  // SteamID64, 0 for nobody

struct Friend {
  UserId id = 0;
  std::string name;
  bool plays = false;  // this game, right now
};

struct Image {
  int width = 0, height = 0;
  std::vector<std::uint8_t> rgba;
};

bool Available();
void Tick();  // once per frame
UserId OwnId();
std::string OwnName();
bool IsFriend(UserId user);

std::vector<Friend> OnlineFriends();   // those in this game first, then by name
std::vector<Friend> HostingFriends();  // with an open room, by name
bool Invite(UserId user);              // a message from Steam, answered there

// While on, friends find us among the hosting ones and see "join game" in Steam.
void AnnounceRoom(bool on);

// Somebody accepted an invitation or chose "join game" at a friend: whose room, once. Also if Steam started the game for it.
std::optional<UserId> TakeJoinRequest();

std::optional<Image> AvatarOf(UserId user);  // 64 x 64. Nothing until Steam has loaded it, then ask again later

// Public entries by which strangers find each other. Steam removes ours when the game ends. Everything here takes a while.
struct Lobby {
  std::uint64_t id = 0;
  UserId host = 0;
  int rating = 0;
  int port = 0;  // not 0: a game on the same computer
};
void OpenLobby(const std::string& version, int rating, int port);
void CloseLobby();
std::uint64_t OwnLobby();  // 0 until it is there
void SearchLobbies(const std::string& version);
std::optional<std::vector<Lobby>> TakeLobbies();  // the answer, once, without our own. Empty also if the search failed

ISteamNetworkingSockets* Sockets();  // null without Steam

}  // namespace potcsr::steam
