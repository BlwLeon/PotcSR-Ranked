// Pictures of the players from Steam.
#pragma once
#include <cstdint>

#include <imgui.h>

namespace potcsr::ui {

void WantAvatar(std::uint64_t user);         // main thread, every frame
ImTextureID AvatarTexture(std::uint64_t user);  // while drawing. 0 until it is there

}  // namespace potcsr::ui
