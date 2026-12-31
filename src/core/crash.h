#pragma once

namespace potcsr {

// Writes a small minidump into the folder of this instance when the game crashes. Call again to stay the last one to
// be asked, the game may set its own handler.
void WatchForCrashes();

}  // namespace potcsr
