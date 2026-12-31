#include "update/update.h"

#include <windows.h>
#include <shellapi.h>
#include <winhttp.h>

#include <filesystem>
#include <fstream>
#include <functional>
#include <mutex>
#include <thread>

#include "core/language.h"
#include "core/log.h"
#include "core/sha256.h"
#include "update/release.h"

namespace potcsr::update {
namespace {

std::mutex g_mutex;
Status g_status;
Release g_release;

// Where to ask, and how the address of a download has to begin. Empty: do not ask.
struct Source {
  std::string latest, downloads, website;
};

Source GetSource() {
  const std::string repository = POTCSR_REPOSITORY;
  if (repository.empty()) return {};
  const std::string website = "https://github.com/" + repository + "/releases";
  return {"https://api.github.com/repos/" + repository + "/releases/latest", website + "/download/", website};
}

std::wstring Wide(const std::string& ascii) { return {ascii.begin(), ascii.end()}; }

struct Handle {
  HINTERNET h = nullptr;
  ~Handle() { if (h) WinHttpCloseHandle(h); }
};

// Calls take(data, size, size of all or 0) for every part. True if all of it came. Windows checks the certificate, and does not follow
// a way from https to http.
bool Get(const std::string& address, std::size_t most, const std::function<bool(const char*, std::size_t, std::size_t)>& take) {
  const std::wstring url = Wide(address);
  URL_COMPONENTS parts{.dwStructSize = sizeof(parts)};
  wchar_t host[256]{};
  parts.lpszHostName = host, parts.dwHostNameLength = ARRAYSIZE(host);
  parts.dwUrlPathLength = parts.dwExtraInfoLength = static_cast<DWORD>(-1);
  if (!WinHttpCrackUrl(url.c_str(), 0, 0, &parts)) return false;
  const DWORD flags = parts.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0;
  if (!flags) return false;
  const Handle session{WinHttpOpen(L"PotcSR-Ranked", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0)};
  if (!session.h) return false;
  WinHttpSetTimeouts(session.h, 8000, 8000, 8000, 15000);
  const Handle connection{WinHttpConnect(session.h, host, parts.nPort, 0)};
  if (!connection.h) return false;
  const std::wstring path = std::wstring(parts.lpszUrlPath, parts.dwUrlPathLength) + std::wstring(parts.lpszExtraInfo, parts.dwExtraInfoLength);
  const Handle request{WinHttpOpenRequest(connection.h, L"GET", path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags)};
  if (!request.h || !WinHttpSendRequest(request.h, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) || !WinHttpReceiveResponse(request.h, nullptr)) return false;
  DWORD status = 0, size = sizeof(status), length = 0;
  WinHttpQueryHeaders(request.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &size, WINHTTP_NO_HEADER_INDEX);
  if (status != 200) {
    log::Info("update: answer {}", status);
    return false;
  }
  size = sizeof(length);
  if (!WinHttpQueryHeaders(request.h, WINHTTP_QUERY_CONTENT_LENGTH | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &length, &size, WINHTTP_NO_HEADER_INDEX)) length = 0;
  std::size_t all = 0;
  char buffer[16384];
  for (DWORD n = 0;; all += n) {
    if (!WinHttpReadData(request.h, buffer, sizeof(buffer), &n)) return false;
    if (n == 0) return !length || all == length;
    if (all + n > most || !take(buffer, n, length)) return false;
  }
}

std::filesystem::path OwnFile() {
  HMODULE self = nullptr;
  wchar_t path[1024];
  GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<const wchar_t*>(&OwnFile), &self);
  const DWORD n = GetModuleFileNameW(self, path, ARRAYSIZE(path));
  return n > 0 && n < ARRAYSIZE(path) ? std::filesystem::path(path) : std::filesystem::path{};
}

std::filesystem::path With(std::filesystem::path path, const wchar_t* end) { return path += end; }

// Windows lets a DLL that is in use be renamed, but not overwritten.
std::string Install(const Release& release) {
  const auto file = OwnFile(), part = With(file, L".new"), old = With(file, L".old");
  std::error_code ignored;
  const auto fail = [&](const char* german, const char* english) {
    std::filesystem::remove(part, ignored);
    return std::string(Say(german, english));
  };
  constexpr std::size_t kMost = 64 << 20;
  {
    std::ofstream out(part, std::ios::binary | std::ios::trunc);
    if (!out) return fail("Kein Schreibrecht im Spielordner", "The game folder is write-protected");
    std::size_t done = 0;
    const bool complete = Get(release.url, kMost, [&](const char* data, std::size_t size, std::size_t all) {
      done += size;
      const std::lock_guard lock(g_mutex);
      if (all) g_status.percent = static_cast<int>(done * 100 / all);
      return static_cast<bool>(out.write(data, static_cast<std::streamsize>(size)));
    });
    if (!complete || !out.flush()) {
      out.close();
      return fail("Download fehlgeschlagen", "The download failed");
    }
  }
  if (Sha256File(part) != release.sha256) return fail("Die Datei ist beschädigt angekommen", "The file arrived damaged");
  if (!MoveFileExW(file.c_str(), old.c_str(), MOVEFILE_REPLACE_EXISTING)) return fail("Die alte Version lässt sich nicht ersetzen", "The old version cannot be replaced");
  if (!MoveFileExW(part.c_str(), file.c_str(), 0)) {
    MoveFileExW(old.c_str(), file.c_str(), 0);
    return fail("Die neue Version lässt sich nicht ablegen", "The new version cannot be put in place");
  }
  return {};
}

}  // namespace

void Check() {
  std::error_code ignored;
  std::filesystem::remove(With(OwnFile(), L".old"), ignored);  // of the last update
  std::filesystem::remove(With(OwnFile(), L".new"), ignored);
  const Source source = GetSource();
  if (source.latest.empty()) return log::Write("update: off in this build");
  g_status.state = State::Checking;  // nobody else knows it yet
  std::thread([source] {
    std::string answer;
    const bool there = Get(source.latest, 1 << 20, [&](const char* data, std::size_t size, std::size_t) { return answer.append(data, size), true; });
    const auto release = there ? ReadRelease(answer, POTCSR_VERSION, source.downloads) : std::nullopt;
    log::Info("update: {}", !there ? "no answer" : release ? release->version + " is there" : "nothing newer");
    const std::lock_guard lock(g_mutex);
    g_status.state = !there ? State::Unknown : release ? State::Available : State::Current;
    if (release) g_release = *release, g_status.version = release->version;
  }).detach();
}

void Download() {
  Release release;
  {
    const std::lock_guard lock(g_mutex);
    if (g_status.state != State::Available) return;
    g_status.state = State::Loading;
    g_status.percent = 0;
    g_status.error.clear();
    release = g_release;
  }
  std::thread([release] {
    const std::string error = Install(release);
    log::Info("update: {}", error.empty() ? "installed" : error);
    const std::lock_guard lock(g_mutex);
    g_status.state = error.empty() ? State::Installed : State::Available;
    g_status.error = error;
  }).detach();
}

Status Now() {
  const std::lock_guard lock(g_mutex);
  return g_status;
}

bool Blocks() {
  const State state = Now().state;
  return state == State::Available || state == State::Loading || state == State::Installed;
}

void OpenWebsite() {
  const std::string website = GetSource().website;
  if (!website.empty()) ShellExecuteA(nullptr, "open", website.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

}  // namespace potcsr::update
