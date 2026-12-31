#include "core/options.h"

#include <windows.h>

#include <algorithm>
#include <format>

namespace potcsr {
namespace {

std::wstring Environment(const wchar_t* name) {
  wchar_t text[1024];
  const DWORD n = GetEnvironmentVariableW(name, text, ARRAYSIZE(text));
  return n > 0 && n < ARRAYSIZE(text) ? std::wstring(text, n) : std::wstring{};
}

int Digit(wchar_t c) { return c >= L'1' && c <= L'9' ? c - L'0' : 0; }

}  // namespace

std::wstring ParseText(const std::wstring& command_line, const std::wstring& option) {
  const std::wstring key = L"-" + option + L"=";
  const auto at = command_line.find(key);
  if (at == std::wstring::npos) return {};
  std::wstring text = command_line.substr(at + key.size());
  text.resize(std::min(text.size(), text.find_first_of(L" \"")));
  std::ranges::replace(text, L'_', L' ');
  return text;
}

int ParseInstance(const std::wstring& command_line, const std::wstring& environment) {
  constexpr std::wstring_view kSwitch = L"-potcsr-instance=";
  if (const auto at = command_line.find(kSwitch); at != std::wstring::npos && at + kSwitch.size() < command_line.size()) {
    if (const int n = Digit(command_line[at + kSwitch.size()])) return n;
  }
  if (environment.size() == 1 && Digit(environment[0])) return Digit(environment[0]);
  return 1;
}

const Options& GetOptions() {
  static const Options options = [] {
    Options o;
    o.instance = ParseInstance(GetCommandLineW(), Environment(L"POTCSR_INSTANCE"));
    o.folder = std::filesystem::path(Environment(L"LOCALAPPDATA")) / L"PotcSR" / std::to_wstring(o.instance);
    o.save_folder = std::format("Instance{}", o.instance);
    return o;
  }();
  return options;
}

}  // namespace potcsr
