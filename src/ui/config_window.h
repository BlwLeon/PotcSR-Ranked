#pragma once

// The window with the settings, used with the mouse. Lies over the title menu.
namespace potcsr::ui {

void OpenConfig(bool open, bool room = false);  // any thread. `room`: with the rules for friends in front
bool ConfigOpen();
// Main thread, every frame: true as long as the game must not get any input. `allowed`: closes when a match begins.
bool TickConfig(bool allowed);
void DrawConfig();  // while drawing

}  // namespace potcsr::ui
