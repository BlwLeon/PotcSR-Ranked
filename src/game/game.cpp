#include "game/game.h"

#include <windows.h>

#include <MinHook.h>

#include <cstring>
#include <utility>

#include "core/log.h"
#include "core/options.h"
#include "game/offsets.h"
#include "game/pad.h"

namespace potcsr::game {
namespace {

template <typename T>
T& At(std::uintptr_t address) {
  return *reinterpret_cast<T*>(address);
}

template <typename T>
T Read(std::uintptr_t address, T fallback) {
  T value;
  return SafeRead(address, &value, sizeof(value)) ? value : fallback;
}

std::string ReadText(std::uintptr_t address) {
  char text[64]{};
  for (std::size_t i = 0; i + 1 < sizeof(text); ++i) {
    if (!SafeRead(address + i, text + i, 1) || !text[i]) break;
  }
  return text;
}

bool ReadLevel(int index, Level& level) {
  const auto levels = Read<std::uintptr_t>(kLevels, 0);
  return levels && index >= 0 && index < Read<int>(kLevelCount, 0) && SafeRead(levels + index * sizeof(Level), &level, sizeof(level));
}

std::string AreaName(int area) {
  const auto areas = Read<std::uintptr_t>(kAreas, 0);
  return areas && area >= 0 ? ReadText(areas + area * sizeof(Area) + offsetof(Area, file)) : std::string{};
}

int FindLevel(const std::string& name) {
  Level level;
  for (int i = 0; ReadLevel(i, level); ++i) {
    if (_stricmp(ReadText(reinterpret_cast<std::uintptr_t>(level.name)).c_str(), name.c_str()) == 0) return i;
  }
  return -1;
}

std::string GoTo(int level) {
  const State now = ReadState();
  if (now.level < 0) return "the game is still starting";
  if (now.next_level >= 0) return "the game is already on its way to another level";
  using SetLevel = bool(__thiscall*)(void*, int, int);
  if (!reinterpret_cast<SetLevel>(kSetLevel)(reinterpret_cast<void*>(kLevelLoader), level, 0)) return "the game refused";
  reinterpret_cast<void (*)()>(kSetTransition)();
  if (now.title) reinterpret_cast<void(__thiscall*)(void*, bool)>(kLeaveTitle)(At<void*>(kTitleFlow), true);
  return {};
}

// The figures of the next section start with the players who are there now. Somebody with a device but without a seat has to join there,
// see PlayersIn: a figure that is marked as played does not take anybody from the queue.
void FiguresOfPlayers() {
  const auto seats = Read<std::uintptr_t>(kSeats, 0);
  for (std::uintptr_t player = 0; player < 2; ++player) {
    At<bool>(kFigureWasPlayed + 0x20 * player) = At<bool>(kPlayerActive + 8 * player) && Read<std::uintptr_t>(seats + kSeatSize * player, 0) != 0;
  }
}

std::string StartStory(int level) {
  At<int>(kFreePlayParty) = 0;
  At<int>(kFreePlay) = 0;
  [[maybe_unused]] const bool from_title = ReadState().title;
  const std::string error = GoTo(level);
  if (!error.empty()) return error;
  At<int>(kStoryStarted) = 1;
  FiguresOfPlayers();
  return error;
}

// Films run the same way on every start, no matter what this save game has seen before.
void ForgetFilms(int area) {
  const auto* const cutscenes = At<const std::uint8_t*>(kCutscenes);
  auto* const seen = At<std::uint32_t*>(kFilmsSeen);
  if (!cutscenes || !seen) return;
  Level level;
  const auto in_area = [&](const Film* film) { return film && ReadLevel(film->level, level) && level.area == area; };
  int count = 0;
  for (auto* film = *reinterpret_cast<const Film* const*>(cutscenes + kFirstFilm); film; film = film->next) {
    if (!in_area(film)) continue;
    seen[film->number / 32] &= ~(1u << film->number % 32);
    ++count;
  }
  // The game only compares the pointers. Without one the entry stands for nothing, and the game still frees it.
  for (auto* entry = *reinterpret_cast<PlayedFilm* const*>(cutscenes + kFirstPlayedFilm); entry; entry = entry->next) {
    if (in_area(entry->film)) entry->film = nullptr;
  }
  log::Info("{} films of the area can play again", count);
}

}  // namespace

bool SafeRead(std::uintptr_t address, void* out, std::size_t size) {
  __try {
    std::memcpy(out, reinterpret_cast<const void*>(address), size);
    return true;
  } __except (GetExceptionCode() == EXCEPTION_ACCESS_VIOLATION ? EXCEPTION_EXECUTE_HANDLER : EXCEPTION_CONTINUE_SEARCH) {
    return false;
  }
}

int (*g_keep_playing)() = nullptr;
bool g_end_trailer = false;

int(__fastcall* g_change_section)(void*, void*, void*) = nullptr;
int g_fresh_start = -1;  // the first section of an area that has to start from scratch
bool g_arriving = false;
int g_second_wanted = -1;  // device

// Without a previous area the game cleans up everything, like on the way in from the title screen.
int __fastcall ChangeSectionDetour(void* self, void* unused, void* data) {
  const int next = At<int>(kNextLevel), area = At<int>(kCurrentArea);
  if (std::exchange(g_fresh_start, -1) == next && next >= 0 && area >= 0) {
    reinterpret_cast<void (*)(Area*)>(kForgetArea)(At<Area*>(kAreas) + area);
    At<int>(kCurrentArea) = -1;
  }
  const int result = g_change_section(self, unused, data);
  if (g_arriving) FiguresOfPlayers();  // an intro section has no figures, so the game thinks that nobody plays
  return result;
}

int KeepPlayingDetour() { return std::exchange(g_end_trailer, false) ? 2 : g_keep_playing(); }

State ReadState() {
  State s;
  s.level = Read<int>(kCurrentLevel, -1);
  s.next_level = Read<int>(kNextLevel, -1);
  s.loading = Read<int>(kLoading, 0) != 0;
  s.free_play = Read<int>(kFreePlay, 0) != 0;
  Level level;
  if (!ReadLevel(s.level, level)) {
    s.level = -1;
    return s;
  }
  s.section = ReadText(reinterpret_cast<std::uintptr_t>(level.name));
  s.status = (level.flags & kStatusLevel) != 0;
  s.title = Read<std::uintptr_t>(kTitleLevel, 0) == Read<std::uintptr_t>(kLevels, 0) + s.level * sizeof(Level);
  if (!s.title) s.area = AreaName(level.area);  // the title screen counts as a part of 1-1PortRoyal
  return s;
}

bool IsPlayable(const State& s) {
  // 1-1PortRoyal_A
  return !s.area.empty() && s.section.size() == s.area.size() + 2 && s.section[s.area.size()] == '_' && s.section.back() >= 'A' &&
         s.section.back() <= 'E';
}

std::string Language() { return reinterpret_cast<const char* (*)(int)>(kLanguageName)(-1); }

std::string StartFresh(int area, int level) {
  ForgetFilms(area);
  std::string error = StartStory(level);
  if (error.empty()) g_fresh_start = level;
  return error;
}

std::string LoadArea(const std::string& area) {
  Level level;
  const int status = FindLevel(area + "_Status");
  if (!ReadLevel(status, level) || level.area < 0) return "no such area";
  const Area& data = At<const Area*>(kAreas)[level.area];
  if (data.level_count == 0) return "the area has no sections";
  log::Info("load area {} from section {}", area, data.levels[0]);
  return StartFresh(level.area, data.levels[0]);
}

std::string LoadFresh(const std::string& section) {
  Level level;
  const int index = FindLevel(section);
  if (!ReadLevel(index, level) || level.area < 0) return "no such section";
  log::Info("load section {}", section);
  return StartFresh(level.area, index);
}

bool InstallFreshStart() {
  MH_Initialize();  // may have happened already
  void* const target = reinterpret_cast<void*>(kChangeSection);
  return MH_CreateHook(target, reinterpret_cast<void*>(&ChangeSectionDetour), reinterpret_cast<void**>(&g_change_section)) == MH_OK &&
         MH_EnableHook(target) == MH_OK;
}

std::string LoadSection(const std::string& section) {
  const int level = FindLevel(section);
  return level < 0 ? "no such section" : StartStory(level);
}

bool InstallTrailerHook() {
  MH_Initialize();  // may have happened already
  void* const target = reinterpret_cast<void*>(kKeepPlaying);
  return MH_CreateHook(target, reinterpret_cast<void*>(&KeepPlayingDetour), reinterpret_cast<void**>(&g_keep_playing)) == MH_OK &&
         MH_EnableHook(target) == MH_OK;
}

void HoldTrailer() {
  *reinterpret_cast<float*>(kIdleTime) = 0;
  g_end_trailer = Read<int>(kFullScreenFilm, -1) == 0;
}

std::string GoToTitle() {
  if (ReadState().title) return "already there";
  const auto* title = At<const Level*>(kTitleLevel);
  return title ? GoTo(title->index) : "the game is still starting";
}

bool FilmRunning() {
  const auto* const cutscenes = At<const std::uint8_t*>(kCutscenes);
  return cutscenes && *reinterpret_cast<PlayingFilm* const*>(cutscenes + kPlayingFilm);
}

bool FadingIn() { return At<float>(kScreenFade) > 0.02f; }

void SkipFilm() {
  if (!FilmRunning()) return;
  auto* const film = *reinterpret_cast<PlayingFilm**>(At<std::uint8_t*>(kCutscenes) + kPlayingFilm);
  if (!(film->flags & kFilmCanBeSkipped) || film->flags & kFilmSkipped || !film->scene) return;
  *reinterpret_cast<std::uint32_t*>(film->scene + 0x8C) |= kSceneSkip;
  film->skip_prompt = 0;
  film->flags |= kFilmSkipped;
}

void SetPaused(bool paused) {
  if (auto* const owner = At<std::uint8_t*>(kPauseOwner)) *reinterpret_cast<int*>(owner + kPaused) = paused;
}

void SeedRandom(std::uint32_t seed) {
  At<std::uint32_t>(kRandom) = seed;
  At<std::uint32_t>(kRandomOld) = seed >> 16;
}

void KeepInputDevice(bool restore) {
  static int last = -1;
  const int device = Read<int>(kPlayerDevices, -1);
  if (Read<std::uint8_t>(kPlayerActive, 0)) {
    if (device >= 0) last = device;
    return;
  }
  if (Read<std::uint8_t>(kPlayerActive + 8, 0)) return;  // the first player dropped out, the second one plays on
  // While nobody is active, the game itself notes the device that was pressed last.
  int wanted = device >= 0 ? device : last;
  if (!restore || wanted >= kDeviceCount) return;
  if (wanted < 0 || (wanted < 4 && !PadConnected(wanted))) wanted = kFirstKeyboard;  // the controller is off
  reinterpret_cast<void (*)(int, int)>(kSetDevice)(0, wanted);
  log::Info("input device {} given back to the player, now {}", wanted, Read<int>(kPlayerDevices, -1));
}

namespace {

int (*g_swap_figure)(void*, void*, int, int) = nullptr;

// Somebody plays this figure, and with a controller or the keyboard.
bool IsPlayed(int player) {
  const auto figure = Read<std::uintptr_t>(kFigures + 4 * player, 0);
  if (!figure || !(Read<unsigned>(figure + kFigureFlags, 0) & kFigurePlayed)) return false;
  return Read<std::uintptr_t>(Read<std::uintptr_t>(figure + kFigureInput, 0), 0) != 0;
}

int SwapFigureDetour(void* from, void* to, int a, int b) {
  if (from) return g_swap_figure(from, to, a, b);
  static int count = 0;
  if (++count <= 5) log::Info("no figure to swap in {}, the game would have crashed", ReadState().section);
  return 0;
}

}  // namespace

bool InstallTwoPlayerFix() {
  MH_Initialize();  // may have happened already
  void* const target = reinterpret_cast<void*>(kSwapFigure);
  return MH_CreateHook(target, reinterpret_cast<void*>(&SwapFigureDetour), reinterpret_cast<void**>(&g_swap_figure)) == MH_OK &&
         MH_EnableHook(target) == MH_OK;
}

namespace {

bool(__fastcall* g_may_save)(void*, void*) = nullptr;
bool g_saving_allowed = true;

bool __fastcall MaySaveDetour(void* saver, void* unused) { return g_saving_allowed && g_may_save(saver, unused); }

void(__fastcall* g_page_done)(char*, void*) = nullptr;

// In a level that the mod started no page is open, and the game does not check that.
void __fastcall PageDoneDetour(char* flow, void* unused) {
  const int page = *reinterpret_cast<int*>(flow + kFlowPage);
  if (reinterpret_cast<void**>(flow + kFlowObjects)[page]) g_page_done(flow, unused);
}

void(__fastcall* g_take_signal)(void*, void*, void*, void*) = nullptr;

// The game does not check that there is no data.
void __fastcall TakeSignalDetour(void* receiver, void* unused, void* signal, void* data) {
  if (reinterpret_cast<std::uintptr_t>(signal) != kGameSignal || reinterpret_cast<std::uintptr_t>(data) != kNoData) return g_take_signal(receiver, unused, signal, data);
  log::Write("signal without data, the game would crash");
  reinterpret_cast<void(__thiscall*)(void*, void*, void*)>(kTakeSignalBase)(receiver, signal, data);
}

void (*g_show_hint)(void*, void*, int, int) = nullptr;
bool g_hints_allowed = true;

void ShowHintDetour(void* section, void* hint, int a, int b) {
  if (g_hints_allowed || !hint) g_show_hint(section, hint, a, b);
}

}  // namespace

bool InstallSaveLock() {
  MH_Initialize();  // may have happened already
  void* const target = reinterpret_cast<void*>(kMaySave);
  return MH_CreateHook(target, reinterpret_cast<void*>(&MaySaveDetour), reinterpret_cast<void**>(&g_may_save)) == MH_OK &&
         MH_EnableHook(target) == MH_OK;
}

bool InstallPageGuard() {
  MH_Initialize();  // may have happened already
  void* const target = reinterpret_cast<void*>(kPageDone);
  void* const signals = reinterpret_cast<void*>(kTakeSignal);
  return MH_CreateHook(target, reinterpret_cast<void*>(&PageDoneDetour), reinterpret_cast<void**>(&g_page_done)) == MH_OK && MH_EnableHook(target) == MH_OK &&
         MH_CreateHook(signals, reinterpret_cast<void*>(&TakeSignalDetour), reinterpret_cast<void**>(&g_take_signal)) == MH_OK && MH_EnableHook(signals) == MH_OK;
}

void AllowSaving(bool allowed) { g_saving_allowed = allowed; }

bool InstallHintLock() {
  MH_Initialize();  // may have happened already
  void* const target = reinterpret_cast<void*>(kShowHint);
  return MH_CreateHook(target, reinterpret_cast<void*>(&ShowHintDetour), reinterpret_cast<void**>(&g_show_hint)) == MH_OK &&
         MH_EnableHook(target) == MH_OK;
}

void AllowHints(bool allowed) {
  g_hints_allowed = allowed;
  if (!allowed) At<void*>(kHint) = nullptr;
}

void DropWaitingPlayers() {
  int& waiting = At<int>(kWaitingPlayers);
  if (waiting <= 0) return;
  const bool nobody = Read<std::uintptr_t>(kWaitingQueue, 0) == 0;
  if (!nobody && !(IsPlayed(0) && IsPlayed(1))) return;
  reinterpret_cast<void (*)()>(kForgetWaitingPlayers)();
  waiting = 0;
  log::Info("no longer waiting for a figure: {}", nobody ? "nobody was there" : "both are taken");
}

void StartWithPlayers(bool arriving) {
  g_arriving = arriving;
  if (!arriving) return;
  // A title screen that was still loading takes the devices away afterwards. The first player gets theirs back in KeepInputDevice.
  if (g_second_wanted >= 0 && Read<std::uint8_t>(kPlayerActive, 0)) SetSecondPlayer(g_second_wanted);
  FiguresOfPlayers();
}

int SetFirstPlayer(int device) {
  const auto set = reinterpret_cast<void (*)(int, int)>(kSetDevice);
  const bool active = Read<std::uint8_t>(kPlayerActive, 0) != 0;
  const int now = Read<int>(kPlayerDevices, -1);
  const bool there = device >= kFirstKeyboard || (device >= 0 && PadConnected(device));
  const bool same = active && (now == device || (now >= kFirstKeyboard && device >= kFirstKeyboard));
  if (there && !same) {
    if (Read<int>(kPlayerDevices + 8, -1) == device) set(1, -1);  // two players cannot share a controller
    set(0, device);
    log::Info("first player: device {}, now {}", device, Read<int>(kPlayerDevices, -1));
  } else if (!active) {
    set(1, -1);
    KeepInputDevice(true);
  }
  return Read<int>(kPlayerDevices, -1);
}

void SetSecondPlayer(int device) {
  g_second_wanted = device;
  const bool active = Read<std::uint8_t>(kPlayerActive + 8, 0) != 0;
  const int now = Read<int>(kPlayerDevices + 8, -1);
  if (device < 0 ? !active : active && (now == device || (now >= kFirstKeyboard && device >= kFirstKeyboard))) return;
  reinterpret_cast<void (*)(int, int)>(kSetDevice)(1, device);
  log::Info("second player: device {}, now {}", device, Read<int>(kPlayerDevices + 8, -1));
}

bool PlayersIn() {
  static int waited = 0;
  constexpr int kPatience = 120;  // frames
  bool all = true;
  for (std::uintptr_t player = 0; player < 2; ++player) {
    const int number = static_cast<int>(player);
    if (!Read<std::uint8_t>(kPlayerActive + 8 * player, 0) || !Read<std::uintptr_t>(kFigures + 4 * player, 0) || IsPlayed(number)) continue;
    all = false;
    if (waited == kPatience) log::Info("player {} gets no figure", number + 1);
    if (waited) continue;
    const auto input = Read<std::uintptr_t>(Read<std::uintptr_t>(kInputs, 0) + 4 * player, 0);
    if (Read<int>(input, -1) == number) reinterpret_cast<void (*)(std::uintptr_t, int)>(kJoin)(input, Read<int>(kPlayerDevices + 8 * player, -1));
  }
  waited = all || waited >= kPatience ? 0 : waited + 1;
  return waited == 0;
}

void KeepRunningInBackground() { At<int>(kRunInBackground) = 1; }

void AllowSkippingFilms() {
  auto* const cutscenes = At<std::uint8_t*>(kCutscenes);
  if (!cutscenes || cutscenes[kAlwaysAllowSkip]) return;
  cutscenes[kAlwaysAllowSkip] = 1;
  log::Write("films can be skipped");
}

}  // namespace potcsr::game
