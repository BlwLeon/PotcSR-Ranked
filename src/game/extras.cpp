#include "game/extras.h"

#include "core/log.h"
#include "game/game.h"
#include "game/offsets.h"

namespace potcsr::game {
namespace {

ExtraList* List() { return *reinterpret_cast<ExtraList**>(kExtras); }

}  // namespace

void AllowOnlyFallRescue(bool on) {
  const auto* const list = List();
  if (!list || !list->extras) return;
  for (int i = 0; i < list->count; ++i) {
    const Extra& extra = list->extras[i];
    const bool wanted = on && extra.kind == reinterpret_cast<const void*>(kFallRescue);
    if ((extra.on != 0) == wanted) continue;
    reinterpret_cast<int (*)(const void*, int)>(kSetExtra)(extra.kind, wanted);
    log::Info("extra {} {}", i, wanted ? "on" : "off");
  }
}

void ExtrasOff() {
  if (List() && List()->extras) reinterpret_cast<void (*)(int)>(kExtrasOff)(0);
}

std::string FallRescueName() {
  const char* text = nullptr;
  char name[64]{};
  if (SafeRead(kFallRescue + 4, &text, sizeof(text)) && text) {
    for (std::size_t i = 0; i + 1 < sizeof(name); ++i) {
      if (!SafeRead(reinterpret_cast<std::uintptr_t>(text) + i, name + i, 1) || !name[i]) break;
    }
  }
  return *name ? name : "Fall Rescue";
}

}  // namespace potcsr::game
