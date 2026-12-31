#include "game/import.h"

#include <windows.h>

namespace potcsr::game {

void* ReplaceImport(std::uintptr_t slot, void* replacement) {
  auto** const at = reinterpret_cast<void**>(slot);
  DWORD before = 0;
  if (!*at || !VirtualProtect(at, sizeof(*at), PAGE_READWRITE, &before)) return nullptr;
  void* const previous = InterlockedExchangePointer(at, replacement);
  VirtualProtect(at, sizeof(*at), before, &before);
  return previous;
}

}  // namespace potcsr::game
