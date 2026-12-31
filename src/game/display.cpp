#include "game/display.h"

#include <windows.h>

#include <array>
#include <cstring>
#include <iterator>
#include <optional>

#include "core/log.h"
#include "core/options.h"
#include "game/game.h"
#include "game/offsets.h"
#include "game/pad.h"

namespace potcsr::game {
namespace {

constexpr std::size_t kPathSize = 1024;

int& Value(std::uintptr_t address) { return *reinterpret_cast<int*>(address); }

void Call(std::uintptr_t address) { reinterpret_cast<void (*)()>(address)(); }

// We run while the game handles its messages. Without this, resetting the device can freeze the game, see kFrameLocks.
class WithoutFrameLocks {
 public:
  WithoutFrameLocks() {
    for (std::size_t i = std::size(kFrameLocks); i-- > 0;) {
      const auto& section = *reinterpret_cast<const CRITICAL_SECTION*>(kFrameLocks[i].section);
      held_[i] = section.RecursionCount == 1 && section.OwningThread == reinterpret_cast<HANDLE>(static_cast<ULONG_PTR>(GetCurrentThreadId()));
      if (held_[i]) Call(kFrameLocks[i].give);
    }
  }
  ~WithoutFrameLocks() {
    for (std::size_t i = 0; i < std::size(kFrameLocks); ++i)
      if (held_[i]) Call(kFrameLocks[i].take);
  }
  WithoutFrameLocks(const WithoutFrameLocks&) = delete;
  WithoutFrameLocks& operator=(const WithoutFrameLocks&) = delete;

 private:
  std::array<bool, std::size(kFrameLocks)> held_{};
};

struct Change {
  VSync wanted;
  bool keep;
};
std::optional<Change> g_waiting;

bool InWindow() { return *reinterpret_cast<const bool*>(kWindowed); }

// Minimized, the game takes over the new values but leaves the device as it was.
bool CanReset() { return !IsIconic(Window()) && (InWindow() || InFront()); }

// In full screen the picture would stay in front of everything after Alt-Tab, because we let the game go on in the background.
void MinimizeWhenLeft() {
  static bool was_in_front = false;
  if (InFront()) {
    was_in_front = true;
    return;
  }
  if (!was_in_front || !GetForegroundWindow()) return;  // nothing is in front for a moment while Windows switches
  was_in_front = false;
  // Not at once: the game holds its locks here, see kFrameLocks.
  if (const HWND window = Window(); window && !InWindow() && !IsIconic(window)) ShowWindowAsync(window, SW_SHOWMINNOACTIVE);
}

}  // namespace

VSync GetVSync() { return g_waiting ? g_waiting->wanted : static_cast<VSync>(Value(kVSyncNow)); }

void SetVSync(VSync wanted, bool keep) {
  g_waiting.reset();
  const VSync before = GetVSync();
  if (before == wanted) return;
  if (!CanReset()) {
    g_waiting = {wanted, keep};
    log::Info("vsync: {} -> {} when the game is in front again", static_cast<int>(before), static_cast<int>(wanted));
    return;
  }
  // The game writes its settings on the way.
  auto* const path = reinterpret_cast<char*>(kSettingsPath);
  char original[kPathSize];
  std::memcpy(original, path, kPathSize);
  if (!keep) strncpy_s(path, kPathSize, (GetOptions().folder / "pcconfig-match.txt").string().c_str(), _TRUNCATE);
  Value(kVSyncWanted) = static_cast<int>(wanted);
  {
    const WithoutFrameLocks unlocked;
    reinterpret_cast<void(__thiscall*)(void*, int)>(kApplyDisplay)(reinterpret_cast<void*>(kDisplay), 1);
  }
  std::memcpy(path, original, kPathSize);
  log::Info("vsync: {} -> {}", static_cast<int>(before), static_cast<int>(GetVSync()));
}

HWND Window() {
  for (HWND window = nullptr; (window = FindWindowExW(nullptr, window, L"TTalesWindow", nullptr));) {
    DWORD process = 0;
    GetWindowThreadProcessId(window, &process);
    if (process == GetCurrentProcessId()) return window;
  }
  return nullptr;
}

void TickDisplay() {
  MinimizeWhenLeft();
  if (!g_waiting || !CanReset()) return;
  if (const State state = ReadState(); state.loading || state.next_level >= 0) return;
  const Change change = *g_waiting;
  SetVSync(change.wanted, change.keep);
}

}  // namespace potcsr::game
