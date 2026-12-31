#pragma once

namespace potcsr::game {

// The game keeps its free memory in lists that several threads use at the same time. Taking a block out of one can break
// the list. With this, only one thread at a time takes something out.
bool InstallBlockFix();

}  // namespace potcsr::game
