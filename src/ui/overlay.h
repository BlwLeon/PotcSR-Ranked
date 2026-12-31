#pragma once

namespace potcsr::ui {

// Timer, countdown, results and what the rows behind our entry on the title screen do.
void Install();
void Tick();  // once per frame on the main thread, reads the input for the menu

}  // namespace potcsr::ui
