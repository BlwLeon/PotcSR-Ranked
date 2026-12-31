#pragma once
#include <string>

// Looks for a newer release on GitHub at every start. Downloads only when the player asks for it, into the folder of the game, and it is
// used from the next start on. All functions can be called by any thread.
namespace potcsr::update {

enum class State {
  Off,        // this build does not know a repository
  Checking,
  Unknown,    // GitHub cannot be reached
  Current,    // nothing newer
  Available,
  Loading,
  Installed,  // the game has to start again
};

struct Status {
  State state = State::Off;
  std::string version;  // the newer one
  int percent = 0;      // while loading
  std::string error;    // of the last download
};

void Check();     // in the background
void Download();  // as well
Status Now();
bool Blocks();         // there is a newer version and this is not it: no matches with others
void OpenWebsite();    // the page with the releases, in the browser

}  // namespace potcsr::update
