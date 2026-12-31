#include "steam/steam.h"

#include <windows.h>

#include <steam/isteamnetworkingsockets.h>
#include <steam/isteamnetworkingutils.h>

#include <algorithm>
#include <charconv>
#include <cstring>
#include <format>
#include <string_view>
#include <utility>

#include "core/log.h"
#include "game/watch.h"

namespace potcsr::steam {
namespace {

// Places of the functions in the interfaces, the same for all with this version. Read from the forwarding functions of a
// steam_api64.dll that asks for these versions.
constexpr const char* kClientVersion = "SteamClient017";
constexpr const char* kFriendsVersion = "SteamFriends015";
constexpr const char* kUserVersion = "SteamUser018";
constexpr const char* kUtilsVersion = "SteamUtils007";
constexpr const char* kLobbiesVersion = "SteamMatchMaking009";
namespace client { constexpr int kCreatePipe = 0, kConnectUser = 2, kGetInterface = 12; }
namespace user { constexpr int kGetId = 2; }
namespace utils { constexpr int kImageSize = 5, kImage = 6, kApp = 9, kIsDone = 11, kResult = 13; }
namespace lobbies {
constexpr int kRequest = 4, kFilterText = 5, kFilterDistance = 9, kFilterCount = 10, kAt = 12, kCreate = 13, kLeave = 15, kGetData = 19, kSetData = 20;
}
namespace friends {
constexpr int kOwnName = 0, kCount = 3, kAt = 4, kState = 6, kName = 7, kGame = 8, kIsFriend = 17, kAvatar = 35, kLoadUser = 37, kSetPresence = 43,
              kPresence = 45, kInvite = 49;
}

constexpr int kRealFriends = 4;            // k_EFriendFlagImmediate
constexpr int kJoinRequestCallback = 337;  // GameRichPresenceJoinRequested_t: uint64 friend, char connect[256]
constexpr int kMaxFriends = 2000;
constexpr const char* kRoomKey = "potcsr_room";
constexpr const char* kConnectKey = "connect";  // known to Steam itself
constexpr std::string_view kJoinOption = "+potcsr_join ";

template <typename R, int kPlace, typename... A>
R Call(void* object, A... a) {
  using Function = R(__thiscall*)(void*, A...);
  return (*reinterpret_cast<Function**>(object))[kPlace](object, a...);
}

// Functions that return a CSteamID get the place for it as their first argument.
template <int kPlace, typename... A>
UserId CallForId(void* object, A... a) {
  UserId id = 0;
  Call<UserId*, kPlace, UserId*, A...>(object, &id, a...);
  return id;
}

struct FriendGame {  // FriendGameInfo_t
  std::uint64_t game = 0;  // the lower 24 bits are the app
  std::uint32_t ip = 0;
  std::uint16_t port = 0, query_port = 0;
  std::uint64_t lobby = 0;
};
static_assert(sizeof(FriendGame) == 24);

struct CallbackMessage {  // CallbackMsg_t
  std::int32_t user;
  int kind;
  std::uint8_t* data;
  int size;
};

struct Api {
  std::int32_t pipe = 0;
  void* friends = nullptr;
  void* user = nullptr;
  void* utils = nullptr;
  void* lobbies = nullptr;
  ISteamNetworkingSockets* sockets = nullptr;
  ISteamNetworkingUtils* network = nullptr;
  bool(__cdecl* next_callback)(std::int32_t, CallbackMessage*) = nullptr;
  void(__cdecl* free_callback)(std::int32_t) = nullptr;
  std::uint32_t app = 0;
};

// Empty on success.
std::string Connect(Api& api) {
  const HMODULE dll = GetModuleHandleW(L"steamclient.dll");
  if (!dll) return "steamclient.dll is not loaded";
  const auto create = reinterpret_cast<void*(__cdecl*)(const char*, int*)>(reinterpret_cast<void*>(GetProcAddress(dll, "CreateInterface")));
  api.next_callback = reinterpret_cast<decltype(api.next_callback)>(reinterpret_cast<void*>(GetProcAddress(dll, "Steam_BGetCallback")));
  api.free_callback = reinterpret_cast<decltype(api.free_callback)>(reinterpret_cast<void*>(GetProcAddress(dll, "Steam_FreeLastCallback")));
  if (!create || !api.next_callback || !api.free_callback) return "steamclient.dll lacks a function";
  void* const c = create(kClientVersion, nullptr);
  if (!c) return "no SteamClient";
  api.pipe = Call<std::int32_t, client::kCreatePipe>(c);
  const auto logged_in = api.pipe ? Call<std::int32_t, client::kConnectUser>(c, api.pipe) : 0;
  if (!logged_in) return "nobody is logged in to Steam";
  const auto get = [&](const char* version) { return Call<void*, client::kGetInterface>(c, logged_in, api.pipe, version); };
  api.friends = get(kFriendsVersion);
  api.user = get(kUserVersion);
  api.utils = get(kUtilsVersion);
  api.lobbies = get(kLobbiesVersion);
  api.sockets = static_cast<ISteamNetworkingSockets*>(get(STEAMNETWORKINGSOCKETS_INTERFACE_VERSION));
  api.network = static_cast<ISteamNetworkingUtils*>(get(STEAMNETWORKINGUTILS_INTERFACE_VERSION));
  if (!api.friends || !api.user || !api.utils || !api.lobbies || !api.sockets || !api.network) return "this Steam lacks an interface";
  api.app = Call<std::uint32_t, utils::kApp>(api.utils);
  // Takes some seconds in the background, so as early as possible.
  api.network->InitRelayNetworkAccess();
  api.sockets->InitAuthentication();
  return {};
}

const Api* g_api = nullptr;  // set by Tick
void WatchLobbies();
std::optional<UserId> g_wanted_room;

std::optional<UserId> RoomIn(std::string_view command) {
  const auto at = command.find(kJoinOption);
  if (at == std::string_view::npos) return std::nullopt;
  command.remove_prefix(at + kJoinOption.size());
  UserId user = 0;
  const auto [rest, failed] = std::from_chars(command.data(), command.data() + command.size(), user);
  // Universe "public", type "individual", instance "desktop": the upper half is the same for everybody.
  if (failed != std::errc{} || user >> 32 != 0x01100001) return std::nullopt;
  return user;
}

std::string JoinCommand() { return std::format("{}{}", kJoinOption, OwnId()); }

template <typename F>
void ForEachFriend(F&& f) {
  if (!g_api) return;
  const int count = std::min(Call<int, friends::kCount>(g_api->friends, kRealFriends), kMaxFriends);
  for (int i = 0; i < count; ++i) f(CallForId<friends::kAt>(g_api->friends, i, kRealFriends));
}

bool PlaysThisGame(UserId friend_id) {
  FriendGame game;
  return Call<bool, friends::kGame>(g_api->friends, friend_id, &game) && (game.game & 0xFFFFFF) == g_api->app;
}

std::string NameOf(UserId friend_id) {
  const char* name = Call<const char*, friends::kName>(g_api->friends, friend_id);
  return name ? name : "";
}

}  // namespace

bool Available() { return g_api != nullptr; }

void Tick() {
  static Api api;
  static double next_try = 0;
  if (!g_api) {
    if (game::Now() < next_try) return;
    next_try = game::Now() + 5;
    static std::string before = "-";
    const std::string error = Connect(api);
    if (error != before) log::Info("steam: {}", error.empty() ? std::format("ready, app {}", api.app) : error);
    before = error;
    if (!error.empty()) return;
    g_api = &api;
    AnnounceRoom(false);  // Steam keeps what a crashed run has announced
    std::string command;  // not GetCommandLineA, nothing is left of our part there by now
    for (const wchar_t* c = GetCommandLineW(); *c; ++c) command += *c < 128 ? static_cast<char>(*c) : '?';
    g_wanted_room = RoomIn(command);
    if (g_wanted_room) log::Write("steam: started to join a friend");
  }
  WatchLobbies();
  CallbackMessage message{};
  while (api.next_callback(api.pipe, &message)) {
    if (message.kind == kJoinRequestCallback && message.size >= static_cast<int>(sizeof(UserId)) + 256) {
      char connect[257]{};  // from outside
      std::memcpy(connect, message.data + sizeof(UserId), 256);
      g_wanted_room = RoomIn(connect);
      log::Info("steam: asked to join a friend{}", g_wanted_room ? "" : ", but not in a way we know");
    }
    api.free_callback(api.pipe);
  }
}

UserId OwnId() { return g_api ? CallForId<user::kGetId>(g_api->user) : 0; }

std::string OwnName() {
  const char* name = g_api ? Call<const char*, friends::kOwnName>(g_api->friends) : nullptr;
  return name ? name : "";
}

bool IsFriend(UserId id) { return g_api && id && Call<bool, friends::kIsFriend>(g_api->friends, id, kRealFriends); }

std::vector<Friend> OnlineFriends() {
  std::vector<Friend> found;
  ForEachFriend([&](UserId id) {
    if (Call<int, friends::kState>(g_api->friends, id) != 0) found.push_back({id, NameOf(id), PlaysThisGame(id)});
  });
  std::ranges::sort(found, [](const Friend& a, const Friend& b) { return a.plays != b.plays ? a.plays : a.name < b.name; });
  return found;
}

std::vector<Friend> HostingFriends() {
  std::vector<Friend> found;
  ForEachFriend([&](UserId id) {
    if (!PlaysThisGame(id)) return;
    const char* room = Call<const char*, friends::kPresence>(g_api->friends, id, kRoomKey);
    if (room && *room) found.push_back({id, NameOf(id), true});
  });
  std::ranges::sort(found, {}, &Friend::name);
  return found;
}

bool Invite(UserId id) {
  return IsFriend(id) && Call<bool, friends::kInvite>(g_api->friends, id, JoinCommand().c_str());
}

void AnnounceRoom(bool on) {
  static std::optional<bool> announced;
  if (!g_api || announced == on) return;
  const std::string command = JoinCommand();
  const auto set = [](const char* key, const char* value) { return Call<bool, friends::kSetPresence>(g_api->friends, key, value); };
  const bool ok = set(kRoomKey, on ? POTCSR_VERSION : nullptr) & set(kConnectKey, on ? command.c_str() : nullptr);
  announced = on;
  log::Info("steam: friends {} join: {}", on ? "can" : "cannot", ok ? "ok" : "refused");
}

std::optional<UserId> TakeJoinRequest() {
  const auto wanted = g_wanted_room;
  g_wanted_room.reset();
  return wanted;
}

std::optional<Image> AvatarOf(UserId id) {
  const int handle = g_api && id ? Call<int, friends::kAvatar>(g_api->friends, id) : 0;
  if (handle <= 0) {
    // Steam knows friends by itself, others only when asked.
    if (g_api && id >> 32 == 0x01100001) Call<bool, friends::kLoadUser>(g_api->friends, id, false);
    return std::nullopt;
  }
  std::uint32_t width = 0, height = 0;
  if (!Call<bool, utils::kImageSize>(g_api->utils, handle, &width, &height) || !width || !height || width > 256 || height > 256) return std::nullopt;
  Image image{static_cast<int>(width), static_cast<int>(height), std::vector<std::uint8_t>(std::size_t{4} * width * height)};
  if (!Call<bool, utils::kImage>(g_api->utils, handle, image.rgba.data(), static_cast<int>(image.rgba.size()))) return std::nullopt;
  return image;
}

namespace {

constexpr const char* kVersionKey = "potcsr_queue";
struct LobbyCreated {  // LobbyCreated_t
  static constexpr int kCallback = 513;
  int result = 0;  // 1: ok
  std::uint64_t lobby = 0;
};
struct LobbyList {  // LobbyMatchList_t
  static constexpr int kCallback = 510;
  std::uint32_t count = 0;
};
static_assert(sizeof(LobbyCreated) == 16 && sizeof(LobbyList) == 4);

std::uint64_t g_creating = 0, g_searching = 0, g_lobby = 0;  // the first two are calls that Steam still works on
bool g_wanted = false;
std::string g_version;
int g_rating = 0, g_port = 0;
std::optional<std::vector<Lobby>> g_found;

// Nothing as long as Steam works on it. An empty result if it failed.
template <typename T>
std::optional<T> Finish(std::uint64_t& call) {
  bool failed = false;
  if (!call || !Call<bool, utils::kIsDone>(g_api->utils, call, &failed)) return std::nullopt;
  T result;
  if (failed || !Call<bool, utils::kResult>(g_api->utils, call, static_cast<void*>(&result), static_cast<int>(sizeof(T)), T::kCallback, &failed) || failed) result = {};
  call = 0;
  return result;
}

int Number(const char* text) {
  int value = 0;
  if (text) std::from_chars(text, text + std::strlen(text), value);
  return value;
}

void WatchLobbies() {
  if (const auto created = Finish<LobbyCreated>(g_creating)) {
    if (created->result != 1) {
      log::Info("steam: no lobby, result {}", created->result);
    } else if (!g_wanted) {  // changed our mind meanwhile
      Call<void, lobbies::kLeave>(g_api->lobbies, created->lobby);
    } else {
      g_lobby = created->lobby;
      const auto set = [](const char* key, const std::string& value) { return Call<bool, lobbies::kSetData>(g_api->lobbies, g_lobby, key, value.c_str()); };
      const bool ok = set("host", std::to_string(OwnId())) & set("rating", std::to_string(g_rating)) & set("port", std::to_string(g_port)) &
                      set(kVersionKey, g_version);  // last, others search for it
      log::Info("steam: lobby open: {}", ok ? "ok" : "refused");
    }
  }
  if (const auto list = Finish<LobbyList>(g_searching)) {
    g_found.emplace();
    for (int i = 0; i < static_cast<int>(std::min(list->count, 50u)); ++i) {
      const std::uint64_t id = CallForId<lobbies::kAt>(g_api->lobbies, i);
      const auto get = [&](const char* key) { return Call<const char*, lobbies::kGetData>(g_api->lobbies, id, key); };
      const char* host = get("host");  // all of this comes from strangers
      const auto user = host ? RoomIn(std::string(kJoinOption) + host) : std::nullopt;
      if (id && id != g_lobby && user) g_found->push_back({id, *user, std::clamp(Number(get("rating")), 0, 9999), std::clamp(Number(get("port")), 0, 65535)});
    }
  }
}

}  // namespace

void OpenLobby(const std::string& version, int rating, int port) {
  if (!g_api) return;
  g_wanted = true;
  g_version = version, g_rating = rating, g_port = port;
  constexpr int kPublic = 2, kMembers = 2;
  if (!g_lobby && !g_creating) g_creating = Call<std::uint64_t, lobbies::kCreate>(g_api->lobbies, kPublic, kMembers);
}

void CloseLobby() {
  g_wanted = false;
  if (g_lobby) Call<void, lobbies::kLeave>(g_api->lobbies, g_lobby);
  g_lobby = 0;
}

std::uint64_t OwnLobby() { return g_lobby; }

void SearchLobbies(const std::string& version) {
  if (!g_api || g_searching) return;
  constexpr int kEqual = 0, kWorldwide = 3;
  Call<void, lobbies::kFilterText>(g_api->lobbies, kVersionKey, version.c_str(), kEqual);
  Call<void, lobbies::kFilterDistance>(g_api->lobbies, kWorldwide);
  Call<void, lobbies::kFilterCount>(g_api->lobbies, 50);
  g_searching = Call<std::uint64_t, lobbies::kRequest>(g_api->lobbies);
}

std::optional<std::vector<Lobby>> TakeLobbies() { return std::exchange(g_found, std::nullopt); }

ISteamNetworkingSockets* Sockets() { return g_api ? g_api->sockets : nullptr; }

}  // namespace potcsr::steam
