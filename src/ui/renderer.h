// Draws on top of the finished picture of the game, with ImGui.
#pragma once
#include <cstdint>

#include <imgui.h>

namespace potcsr::ui {

// `draw` is called for every picture between the frames of ImGui, by the thread that presents.
bool InstallRenderer(void (*draw)());

// Only while drawing. The textures survive a reset of the device but not a new device, then the number changes.
ImTextureID MakeTexture(int width, int height, const std::uint8_t* rgba);  // 0 if it fails
int DeviceNumber();

}  // namespace potcsr::ui
