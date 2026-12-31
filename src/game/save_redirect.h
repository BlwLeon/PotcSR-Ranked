#pragma once

namespace potcsr::game {

// Save games go to %APPDATA%\PotcSR\<folder>\SavedGames from now on. Steam's cloud does not look there.
bool RedirectSaves();

}  // namespace potcsr::game
