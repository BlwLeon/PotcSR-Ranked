#include "game/pad.h"

#include <windows.h>
#include <dinput.h>
#include <xinput.h>
#include <MinHook.h>

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cstring>

#include "core/log.h"
#include "game/import.h"
#include "game/offsets.h"

namespace potcsr::game {
namespace {

std::atomic<bool> g_block = false;

// What the slots of the EXE held before us: our exports. Always read through them and never from the system directly. Steam puts
// its hooks on the exports of the first XINPUT1_3.dll, and controllers from Nintendo and Sony only exist in those hooks.
using GetStateFunction = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
using GetCapabilitiesFunction = DWORD(WINAPI*)(DWORD, DWORD, XINPUT_CAPABILITIES*);
GetStateFunction g_get_state = nullptr;
GetCapabilitiesFunction g_get_capabilities = nullptr;

DWORD ReadPad(DWORD user, XINPUT_STATE* state) {
  const DWORD result = g_get_state ? g_get_state(user, state) : ERROR_DEVICE_NOT_CONNECTED;
  return result;
}

DWORD WINAPI GetState(DWORD user, XINPUT_STATE* state) {
  const DWORD result = ReadPad(user, state);
  if (result == ERROR_SUCCESS && g_block) state->Gamepad = {};
  return result;
}

DWORD WINAPI GetCapabilities(DWORD user, DWORD flags, XINPUT_CAPABILITIES* capabilities) {
  return g_get_capabilities ? g_get_capabilities(user, flags, capabilities) : ERROR_DEVICE_NOT_CONNECTED;
}

// The keyboard of the game is a DirectInput device. All devices share the functions, so one of our own shows where they are.
using GetDeviceState = HRESULT(WINAPI*)(IDirectInputDevice8A*, DWORD, void*);
using GetDeviceData = HRESULT(WINAPI*)(IDirectInputDevice8A*, DWORD, DIDEVICEOBJECTDATA*, DWORD*, DWORD);
bool KeysBlocked() {
  return g_block;
}

GetDeviceState g_device_state = nullptr;
GetDeviceData g_device_data = nullptr;

HRESULT WINAPI DeviceStateDetour(IDirectInputDevice8A* device, DWORD size, void* data) {
  const HRESULT result = g_device_state(device, size, data);
  if (KeysBlocked() && SUCCEEDED(result) && size == 256) std::memset(data, 0, size);  // 256 keys
  return result;
}

HRESULT WINAPI DeviceDataDetour(IDirectInputDevice8A* device, DWORD size, DIDEVICEOBJECTDATA* data, DWORD* count, DWORD flags) {
  const HRESULT result = g_device_data(device, size, data, count, flags);
  if (KeysBlocked() && SUCCEEDED(result) && count) *count = 0;
  return result;
}

bool HookKeyboard() {
  IDirectInput8A* input = nullptr;
  IDirectInputDevice8A* device = nullptr;
  bool ok = false;
  if (SUCCEEDED(DirectInput8Create(GetModuleHandleW(nullptr), DIRECTINPUT_VERSION, IID_IDirectInput8A, reinterpret_cast<void**>(&input), nullptr)) &&
      SUCCEEDED(input->CreateDevice(GUID_SysKeyboard, &device, nullptr))) {
    void** const functions = *reinterpret_cast<void***>(device);
    MH_Initialize();  // may have happened already
    ok = MH_CreateHook(functions[9], reinterpret_cast<void*>(&DeviceStateDetour), reinterpret_cast<void**>(&g_device_state)) == MH_OK &&
         MH_CreateHook(functions[10], reinterpret_cast<void*>(&DeviceDataDetour), reinterpret_cast<void**>(&g_device_data)) == MH_OK &&
         MH_EnableHook(functions[9]) == MH_OK && MH_EnableHook(functions[10]) == MH_OK;
  }
  if (device) device->Release();
  if (input) input->Release();
  return ok;
}

}  // namespace

bool InstallInput() {
  g_get_state = reinterpret_cast<GetStateFunction>(ReplaceImport(kImportXInputGetState, reinterpret_cast<void*>(&GetState)));
  g_get_capabilities = reinterpret_cast<GetCapabilitiesFunction>(ReplaceImport(kImportXInputGetCapabilities, reinterpret_cast<void*>(&GetCapabilities)));
  const bool ok = g_get_state && g_get_capabilities;
  log::Info("controller: {}, keyboard: {}", ok ? "ready" : "FAILED", HookKeyboard() ? "ready" : "FAILED");
  return ok;
}

void BlockInput(bool block) { g_block = block; }
bool InputBlocked() { return g_block; }

bool InFront() {
  DWORD process = 0;
  GetWindowThreadProcessId(GetForegroundWindow(), &process);
  return process == GetCurrentProcessId();
}

bool PadConnected(int user) {
  XINPUT_STATE state{};
  return ReadPad(user, &state) == ERROR_SUCCESS;
}

unsigned PadButtons() {
  XINPUT_STATE state{};
  if (ReadPad(0, &state) != ERROR_SUCCESS) return 0;
  const auto& pad = state.Gamepad;
  constexpr SHORT kFar = 20000;
  unsigned buttons = pad.wButtons;
  if (pad.sThumbLY > kFar) buttons |= XINPUT_GAMEPAD_DPAD_UP;
  if (pad.sThumbLY < -kFar) buttons |= XINPUT_GAMEPAD_DPAD_DOWN;
  return buttons;
}

}  // namespace potcsr::game
