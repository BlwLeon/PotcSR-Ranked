#include "game/save_redirect.h"

#include <windows.h>

#include <cstring>

#include "core/log.h"
#include "core/options.h"
#include "game/game.h"
#include "game/offsets.h"

namespace potcsr::game {

bool RedirectSaves() {
  auto*& company = *reinterpret_cast<const char**>(kCompanyFolder);
  auto*& game = *reinterpret_cast<const char**>(kGameFolder);
  // Only if this is what we know. Otherwise the normal save games would be at risk.
  if (!company || !game || std::strcmp(company, "DisneyInteractiveStudios") != 0 || std::strcmp(game, "LEGOPirates") != 0) {
    log::Write("saves: folder names not found, NOT redirected");
    return false;
  }
  static const std::string folder = GetOptions().save_folder;
  company = "PotcSR";
  game = folder.c_str();
  log::Info("saves: redirected to %APPDATA%\\PotcSR\\{}", folder);
  return true;
}

}  // namespace potcsr::game
