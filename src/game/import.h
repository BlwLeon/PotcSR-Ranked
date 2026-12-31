#pragma once
#include <cstdint>

namespace potcsr::game {

// Puts another function into an import slot of the EXE and returns the previous one, or nullptr if that fails.
void* ReplaceImport(std::uintptr_t slot, void* replacement);

}  // namespace potcsr::game
