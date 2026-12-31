#include "game/watch.h"

#include <windows.h>

#include <mutex>

#include "core/log.h"

namespace potcsr::game {
namespace {

std::mutex g_mutex;
std::vector<Event> g_events;
State g_last;

void Add(const char* what, const State& state) {
  const double now = Now();
  log::Info("{:9.3f} {} level={} section={} area={} next={} loading={:d} free_play={:d}", now, what, state.level, state.section,
            state.area, state.next_level, state.loading, state.free_play);
  const std::lock_guard lock(g_mutex);
  g_events.push_back({now, what, state});
}

}  // namespace

double ComputerClock() {
  static const auto frequency = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return static_cast<double>(f.QuadPart); }();
  LARGE_INTEGER now;
  QueryPerformanceCounter(&now);
  return static_cast<double>(now.QuadPart) / frequency;
}

double Now() {
  static const double start = ComputerClock();
  return ComputerClock() - start;
}

void Watch() {
  const State state = ReadState();
  if (state.next_level != g_last.next_level && state.next_level >= 0) Add("next", state);
  if (state.loading != g_last.loading) Add(state.loading ? "loading" : "loaded", state);
  if (state.level != g_last.level) {
    Add("section", state);
    // Story sections lead to the results screen of the same area. That is the end of a level.
    if (state.status && !g_last.status && !state.free_play && !state.area.empty() && state.area == g_last.area) Add("finish", state);
  }
  g_last = state;
}

std::vector<Event> EventsSince(std::size_t first) {
  const std::lock_guard lock(g_mutex);
  return first < g_events.size() ? std::vector<Event>(g_events.begin() + static_cast<std::ptrdiff_t>(first), g_events.end()) : std::vector<Event>{};
}

}  // namespace potcsr::game
