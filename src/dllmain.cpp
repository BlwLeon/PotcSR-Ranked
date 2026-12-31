#include <windows.h>

#include "core/crash.h"
#include "core/language.h"
#include "core/log.h"
#include "core/options.h"
#include "core/sha256.h"
#include "game/display.h"
#include "game/blocks.h"
#include "game/frame.h"
#include "game/game.h"
#include "game/menus.h"
#include "game/offsets.h"
#include "game/pad.h"
#include "game/save_redirect.h"
#include "game/watch.h"
#include "proxy/xinput_proxy.h"
#include "ranked/session.h"
#include "ui/overlay.h"
#include "update/update.h"

namespace potcsr {
namespace {

std::filesystem::path HostExe() {
  wchar_t path[1024];
  const DWORD n = GetModuleFileNameW(nullptr, path, ARRAYSIZE(path));
  return n > 0 && n < ARRAYSIZE(path) ? std::filesystem::path(path) : std::filesystem::path{};
}

void Refuse(const std::string& hash) {
  log::Info("unknown EXE (sha256 {}), staying inactive", hash);
  MessageBoxW(nullptr,
              L"PotcSR Ranked does not know this version of the game and stays off.\n\n"
              L"It needs LEGO Pirates of the Caribbean 1.1.0.0 from Steam.",
              L"PotcSR Ranked", MB_OK | MB_ICONWARNING | MB_SETFOREGROUND);
}

void Tick() {
  static bool first = true;
  if (first) {
    first = false;
    WatchForCrashes();
    log::Write("first frame");
    SetGerman(game::Language() == "GERMAN");
    log::Info("language of the game: {}", game::Language());
  }
  game::KeepRunningInBackground();
  game::TickDisplay();
  game::AllowSkippingFilms();
  game::Watch();
  game::WatchMenus();
  ranked::Tick();
  ui::Tick();
}

}  // namespace

void proxy::Start() {
  const Options& options = GetOptions();
  log::Open(options.folder);
  log::Info("PotcSR {} loaded, instance {}", POTCSR_VERSION, options.instance);
  if (const std::string hash = Sha256File(HostExe()); hash != game::kExeSha256) {
    Refuse(hash.empty() ? "unreadable" : hash);
    return;
  }
  game::Now();
  WatchForCrashes();
  if (!game::RedirectSaves()) return;  // never touch the normal save games
  if (!game::InstallFrameTick(Tick)) return;
  game::InstallInput();
  ui::Install();
  update::Check();
  log::Info("fresh start of levels: {}", game::InstallFreshStart() ? "ready" : "FAILED");
  log::Info("trailer: {}", game::InstallTrailerHook() ? "ready" : "FAILED");
  log::Info("memory: {}", game::InstallBlockFix() ? "ready" : "FAILED");
  log::Info("two players: {}", game::InstallTwoPlayerFix() ? "ready" : "FAILED");
  log::Info("no saving in matches: {}", game::InstallSaveLock() ? "ready" : "FAILED");
  log::Info("video settings in levels: {}", game::InstallPageGuard() ? "ready" : "FAILED");
  log::Info("no hints in matches: {}", game::InstallHintLock() ? "ready" : "FAILED");
  log::Info("title menu: {}", game::InstallMenus() ? "ready" : "FAILED");
}

}  // namespace potcsr

BOOL WINAPI DllMain(HINSTANCE self, DWORD reason, LPVOID) {
  if (reason == DLL_PROCESS_ATTACH) {
    DisableThreadLibraryCalls(self);
  }
  return TRUE;
}
