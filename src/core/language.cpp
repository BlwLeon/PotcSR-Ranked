#include "core/language.h"

#include <atomic>

namespace potcsr {
namespace {
std::atomic<bool> g_german = false;
}  // namespace

void SetGerman(bool german) { g_german = german; }
bool German() { return g_german; }

}  // namespace potcsr
