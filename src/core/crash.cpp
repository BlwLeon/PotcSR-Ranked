#include "core/crash.h"

#include <windows.h>
#include <dbghelp.h>

#include <atomic>

#include "core/log.h"
#include "core/options.h"

namespace potcsr {
namespace {

LPTOP_LEVEL_EXCEPTION_FILTER g_before = nullptr;

LONG WINAPI OnCrash(EXCEPTION_POINTERS* info) {
  // The game catches some of its crashes and runs into them again in every frame.
  static std::atomic<int> count = 0;
  const int number = ++count;
  if (number > 3) return g_before ? g_before(info) : EXCEPTION_CONTINUE_SEARCH;
  const auto* record = info->ExceptionRecord;
  log::Info("CRASH {:#x} at {:#x}, access {:#x}", record->ExceptionCode, reinterpret_cast<std::uintptr_t>(record->ExceptionAddress),
            record->NumberParameters > 1 ? record->ExceptionInformation[1] : 0);
  SYSTEMTIME t;
  GetLocalTime(&t);
  const auto path = GetOptions().folder / std::format(L"crash-{:02}{:02}{:02}-{}.dmp", t.wHour, t.wMinute, t.wSecond, number);
  const HANDLE file = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
  if (file != INVALID_HANDLE_VALUE) {
    MINIDUMP_EXCEPTION_INFORMATION exception{GetCurrentThreadId(), info, FALSE};
    MiniDumpWriteDump(GetCurrentProcess(), GetCurrentProcessId(), file, MiniDumpWithIndirectlyReferencedMemory, &exception, nullptr, nullptr);
    CloseHandle(file);
  }
  return g_before ? g_before(info) : EXCEPTION_CONTINUE_SEARCH;
}

}  // namespace

void WatchForCrashes() {
  const auto before = SetUnhandledExceptionFilter(OnCrash);
  if (before != OnCrash) g_before = before;
}

}  // namespace potcsr
