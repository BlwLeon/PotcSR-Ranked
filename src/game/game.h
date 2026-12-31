#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace potcsr::game {

struct State {
  int level = -1;       // index in levels.txt
  std::string section;  // "1-1PortRoyal_A"
  std::string area;     // "1-1PortRoyal", empty outside of areas
  int next_level = -1;  // the game was asked to go there
  bool loading = false;
  bool free_play = false;
  bool status = false;  // results screen
  bool title = false;
};

// Safe on every thread, also while the game is still starting.
State ReadState();
// One of the sections with a letter, not a film before, between or after them.
bool IsPlayable(const State& state);

// Copies memory of the game. False if it is not readable.
bool SafeRead(std::uintptr_t address, void* out, std::size_t size);

// The next ones only on the main thread (frame.h).

std::string Language();  // "GERMAN", "ENGLISH" and so on, main thread
// Starts the area in story mode, from its first section and with nothing done in it, also out of the same area.
// Empty string on success, otherwise what is wrong.
std::string LoadArea(const std::string& area);
// The same from another section.
std::string LoadFresh(const std::string& section);
bool InstallFreshStart();
std::string LoadSection(const std::string& section);
bool InstallTrailerHook();
void HoldTrailer();  // every frame: the title screen does not start its trailer, a running one ends
std::string GoToTitle();

bool FilmRunning();
bool FadingIn();  // the picture is not fully visible yet
// The same as skipping it with the buttons. Nothing happens while the film does not allow it.
void SkipFilm();

// Stops the world without the menu. The start button flips it, so set it in every frame.
void SetPaused(bool paused);

// The next random numbers of the game follow from this.
void SeedRandom(std::uint32_t seed);

// The title screen takes the input device from the player until a key is pressed there. A match that starts without that key
// would not react to anything, so the last device is given back. Call every frame, restore only in a level of a match.
void KeepInputDevice(bool restore);

// A second player can join as usual (one player with two controllers). Without this the game can crash in levels with a third figure.
bool InstallTwoPlayerFix();
// A second player who presses at the wrong moment stays in the queue for a figure forever, and in the next section the second figure
// belongs to nobody. Call every frame.
void DropWaitingPlayers();

// A match starts without a slot to save in, the game would ask for one in the middle of the level.
bool InstallSaveLock();
void AllowSaving(bool allowed);

// Without it the game crashes when somebody changes the video settings in a level.
bool InstallPageGuard();

// Tutorial messages. A match never learns which ones the player knows, so they would come again every time.
bool InstallHintLock();
void AllowHints(bool allowed);

// Whether the next level starts with a second player, and on which device. -1: alone. Main thread, before the level is loaded.
void SetSecondPlayer(int device);
int SetFirstPlayer(int device);  // -1: keeps the one they have. Returns the device they got
// Every frame. True on the way to the first section that can be played: both players have their figures from the first moment.
void StartWithPlayers(bool arriving);
// In the first section, every frame until it is true: everybody with a device has a figure. Needs a world that is not paused.
bool PlayersIn();

// Alt-Tab must not stop a match.
void KeepRunningInBackground();

// Films can be skipped although this save game has never seen them. Call every frame, the game may reset it.
void AllowSkippingFilms();

}  // namespace potcsr::game
