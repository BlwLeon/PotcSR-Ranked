#include "core/log.h"

#include <windows.h>
#include <share.h>

#include <cstdio>
#include <mutex>

namespace potcsr::log {
namespace {

std::mutex g_mutex;
std::FILE* g_file = nullptr;

}  // namespace

void Open(const std::filesystem::path& folder) {
  const std::lock_guard lock(g_mutex);
  if (g_file) return;
  std::error_code ec;
  std::filesystem::create_directories(folder, ec);
  std::filesystem::rename(folder / L"potcsr.log", folder / L"potcsr.prev.log", ec);
  g_file = _wfsopen((folder / L"potcsr.log").c_str(), L"w", _SH_DENYWR);
}

void Write(std::string_view line) {
  const std::lock_guard lock(g_mutex);
  if (!g_file) return;
  SYSTEMTIME t;
  GetLocalTime(&t);
  std::fprintf(g_file, "%02u:%02u:%02u.%03u [%5lu] %.*s\n", t.wHour, t.wMinute, t.wSecond, t.wMilliseconds,
               GetCurrentThreadId(), static_cast<int>(line.size()), line.data());
  std::fflush(g_file);
}

}  // namespace potcsr::log
