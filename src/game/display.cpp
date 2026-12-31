#include "game/display.h"

#include <windows.h>

#include <array>
#include <cstring>
#include <iterator>

#include "core/log.h"
#include "core/options.h"
#include "game/offsets.h"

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

}  // namespace

VSync GetVSync() { return static_cast<VSync>(Value(kVSyncNow)); }

void SetVSync(VSync wanted, bool keep) {
  const VSync before = GetVSync();
  if (before == wanted) return;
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

}  // namespace potcsr::game
