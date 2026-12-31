#include "game/blocks.h"

#include <windows.h>
#include <MinHook.h>

#include "game/offsets.h"

namespace potcsr::game {
namespace {

struct Block {
  Block* next;
};

Block* Swap(Block** list, Block* to, Block* from) {
  return static_cast<Block*>(InterlockedCompareExchangePointer(reinterpret_cast<void* volatile*>(list), to, from));
}

SRWLOCK g_taking = SRWLOCK_INIT;

// The game reads the first block and the one after it, and then makes the second one the first. If another thread takes both
// in between and puts the first one back, the list goes on with a block that is in use. Putting blocks back is fine as it is.
Block* __cdecl TakeBlockDetour(Block** list) {
  AcquireSRWLockExclusive(&g_taking);
  Block* first = *list;
  while (first) {
    Block* const now = Swap(list, first->next, first);
    if (now == first) break;
    first = now;
  }
  ReleaseSRWLockExclusive(&g_taking);
  return first;
}

bool Install(void* detour) {
  MH_Initialize();  // may have happened already
  void* const target = reinterpret_cast<void*>(kTakeBlock);
  return MH_CreateHook(target, detour, nullptr) == MH_OK && MH_EnableHook(target) == MH_OK;
}

}  // namespace

bool InstallBlockFix() { return Install(reinterpret_cast<void*>(&TakeBlockDetour)); }

}  // namespace potcsr::game
