// The game imports XINPUT1_3.dll (ordinals 2 and 4). This DLL takes that name and hands every call on to the system.
//
// The mod starts on the first call and not in DllMain: by then the code of the game is decrypted, and nothing runs
// under the loader lock.
#include "proxy/xinput_proxy.h"

#include <windows.h>

#include <mutex>
#include <string>

namespace potcsr::proxy {
namespace {

HMODULE LoadSystemXInput() {
  wchar_t folder[MAX_PATH];
  const UINT n = GetSystemDirectoryW(folder, MAX_PATH);
  if (n == 0 || n >= MAX_PATH) return nullptr;
  return LoadLibraryExW((std::wstring(folder, n) + L"\\XINPUT1_3.dll").c_str(), nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
}

std::once_flag g_once;  // one for all ordinals

template <WORD Ordinal, typename... Args>
DWORD Forward(Args... args) {
  std::call_once(g_once, Start);
  static const HMODULE system = LoadSystemXInput();
  using Function = DWORD(WINAPI*)(Args...);
  static const auto function = system ? reinterpret_cast<Function>(GetProcAddress(system, MAKEINTRESOURCEA(Ordinal))) : nullptr;
  return function ? function(args...) : ERROR_DEVICE_NOT_CONNECTED;
}

}  // namespace

}  // namespace potcsr::proxy

using potcsr::proxy::Forward;

extern "C" {
DWORD WINAPI ProxyGetState(DWORD user, void* state) { return Forward<2>(user, state); }
DWORD WINAPI ProxySetState(DWORD user, void* vibration) { return Forward<3>(user, vibration); }
DWORD WINAPI ProxyGetCapabilities(DWORD user, DWORD flags, void* capabilities) { return Forward<4>(user, flags, capabilities); }
void WINAPI ProxyEnable(BOOL enable) { Forward<5>(enable); }
DWORD WINAPI ProxyGetDSoundAudioDeviceGuids(DWORD user, GUID* render, GUID* capture) { return Forward<6>(user, render, capture); }
DWORD WINAPI ProxyGetBatteryInformation(DWORD user, BYTE type, void* information) { return Forward<7>(user, type, information); }
DWORD WINAPI ProxyGetKeystroke(DWORD user, DWORD reserved, void* key) { return Forward<8>(user, reserved, key); }
}
