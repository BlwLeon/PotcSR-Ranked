#include "ui/avatars.h"

#include <map>
#include <mutex>

#include "game/watch.h"
#include "steam/steam.h"
#include "ui/renderer.h"

namespace potcsr::ui {
namespace {

struct Avatar {
  steam::Image image;
  double next_try = 0;
  ImTextureID texture = 0;
  int device = 0;  // that the texture belongs to
};
std::mutex g_mutex;
std::map<std::uint64_t, Avatar> g_avatars;

}  // namespace

void WantAvatar(std::uint64_t user) {
  if (!user) return;
  const std::lock_guard lock(g_mutex);
  Avatar& avatar = g_avatars[user];
  if (!avatar.image.rgba.empty() || game::Now() < avatar.next_try) return;
  avatar.next_try = game::Now() + 1;  // Steam loads it in the background
  if (auto image = steam::AvatarOf(user)) avatar.image = std::move(*image);
}

ImTextureID AvatarTexture(std::uint64_t user) {
  const std::lock_guard lock(g_mutex);
  const auto found = g_avatars.find(user);
  if (found == g_avatars.end() || found->second.image.rgba.empty()) return 0;
  Avatar& avatar = found->second;
  if (avatar.device != DeviceNumber()) {
    avatar.texture = MakeTexture(avatar.image.width, avatar.image.height, avatar.image.rgba.data());
    avatar.device = DeviceNumber();
  }
  return avatar.texture;
}

}  // namespace potcsr::ui
