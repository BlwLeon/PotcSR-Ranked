#include "game/frame.h"

#include <windows.h>

#include <atomic>
#include <chrono>
#include <deque>
#include <future>
#include <memory>
#include <mutex>

#include "core/log.h"
#include "game/import.h"
#include "game/offsets.h"

namespace potcsr::game {
namespace {

struct Work {
  std::function<std::string()> run;
  std::promise<std::string> answer;
};

using PeekMessageFunction = BOOL(WINAPI*)(MSG*, HWND, UINT, UINT, UINT);
PeekMessageFunction g_peek = nullptr;
void (*g_tick)() = nullptr;
std::atomic<unsigned> g_frames = 0;
std::mutex g_mutex;
std::deque<std::shared_ptr<Work>> g_work;

void RunWork() {
  std::deque<std::shared_ptr<Work>> work;
  {
    const std::lock_guard lock(g_mutex);
    work.swap(g_work);
  }
  for (const auto& item : work) item->answer.set_value(item->run());
}

BOOL WINAPI PeekMessageDetour(MSG* message, HWND window, UINT first, UINT last, UINT remove) {
  const BOOL found = g_peek(message, window, first, last, remove);
  static thread_local bool inside = false;
  if (!found && !inside) {  // the queue is empty, so this frame's messages are done
    inside = true;
    static const DWORD main_thread = GetCurrentThreadId();
    if (GetCurrentThreadId() == main_thread) {
      ++g_frames;
      RunWork();
      g_tick();
    }
    inside = false;
  }
  return found;
}

}  // namespace

bool InstallFrameTick(void (*tick)()) {
  g_tick = tick;
  g_peek = &PeekMessageA;
  const bool ok = ReplaceImport(kImportPeekMessageA, reinterpret_cast<void*>(&PeekMessageDetour)) != nullptr;
  log::Info("frame tick: {}", ok ? "installed" : "FAILED");
  return ok;
}

std::string RunOnMainThread(std::function<std::string()> run) {
  auto work = std::make_shared<Work>();
  work->run = std::move(run);
  auto answer = work->answer.get_future();
  {
    const std::lock_guard lock(g_mutex);
    g_work.push_back(work);
  }
  if (answer.wait_for(std::chrono::seconds(5)) == std::future_status::ready) return answer.get();
  const std::lock_guard lock(g_mutex);
  if (std::erase(g_work, work) == 0) return answer.get();  // it started in the last moment
  return "no frame within 5 s";
}

unsigned FrameCount() { return g_frames; }

}  // namespace potcsr::game
