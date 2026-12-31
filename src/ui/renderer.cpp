#include "ui/renderer.h"

#include <windows.h>
#include <d3d9.h>
#include <MinHook.h>
#include <imgui.h>
#include <imgui_impl_dx9.h>

#include <string>

#include "core/log.h"

namespace potcsr::ui {
namespace {

using Present = HRESULT(WINAPI*)(IDirect3DDevice9*, const RECT*, const RECT*, HWND, const RGNDATA*);
using Reset = HRESULT(WINAPI*)(IDirect3DDevice9*, D3DPRESENT_PARAMETERS*);
Present g_present = nullptr;
Reset g_reset = nullptr;
void (*g_draw)() = nullptr;
IDirect3DDevice9* g_device = nullptr;
int g_device_number = 0;

template <typename T>
struct Com {
  T* p = nullptr;
  ~Com() { if (p) p->Release(); }
};

void LoadFont() {
  auto& io = ImGui::GetIO();
  char windows[MAX_PATH]{};
  GetWindowsDirectoryA(windows, sizeof(windows));
  const std::string file = std::string(windows) + "\\Fonts\\segoeuib.ttf";
  if (GetFileAttributesA(file.c_str()) == INVALID_FILE_ATTRIBUTES || !io.Fonts->AddFontFromFileTTF(file.c_str(), 32)) io.Fonts->AddFontDefault();
}

void Draw(IDirect3DDevice9* device) {
  if (device != g_device) {
    if (g_device) {
      ImGui_ImplDX9_Shutdown();
    } else {
      ImGui::CreateContext();
      ImGui::GetIO().IniFilename = nullptr;
      LoadFont();
    }
    ImGui_ImplDX9_Init(device);
    g_device = device;
    ++g_device_number;
    Com<IDirect3DSwapChain9> chain;
    D3DPRESENT_PARAMETERS p{};
    if (SUCCEEDED(device->GetSwapChain(0, &chain.p)) && SUCCEEDED(chain.p->GetPresentParameters(&p))) {
      log::Info("drawing on a new device, {}x{} {}", p.BackBufferWidth, p.BackBufferHeight, p.Windowed ? "in a window" : "full screen");
    }
  }
  Com<IDirect3DSurface9> back, target, depth;
  D3DSURFACE_DESC size;
  if (FAILED(device->GetBackBuffer(0, 0, D3DBACKBUFFER_TYPE_MONO, &back.p)) || FAILED(back.p->GetDesc(&size))) return;
  auto& io = ImGui::GetIO();
  io.DisplaySize = {static_cast<float>(size.Width), static_cast<float>(size.Height)};
  ImGui_ImplDX9_NewFrame();
  ImGui::NewFrame();
  g_draw();
  ImGui::Render();
  if (ImGui::GetDrawData()->TotalVtxCount == 0) return;

  // The ImGui backend restores everything except these.
  device->GetRenderTarget(0, &target.p);
  device->GetDepthStencilSurface(&depth.p);
  D3DVIEWPORT9 viewport;
  device->GetViewport(&viewport);
  DWORD srgb = FALSE;
  device->GetRenderState(D3DRS_SRGBWRITEENABLE, &srgb);
  device->SetRenderTarget(0, back.p);
  device->SetDepthStencilSurface(nullptr);
  device->SetRenderState(D3DRS_SRGBWRITEENABLE, FALSE);
  if (SUCCEEDED(device->BeginScene())) {
    ImGui_ImplDX9_RenderDrawData(ImGui::GetDrawData());
    device->EndScene();
  }
  device->SetRenderState(D3DRS_SRGBWRITEENABLE, srgb);
  device->SetRenderTarget(0, target.p);
  device->SetDepthStencilSurface(depth.p);
  device->SetViewport(&viewport);
}

HRESULT WINAPI PresentDetour(IDirect3DDevice9* device, const RECT* from, const RECT* to, HWND window, const RGNDATA* dirty) {
  static HRESULT before = D3D_OK;
  const HRESULT state = device->TestCooperativeLevel();
  if (state != before) log::Info("device state {:#x}", static_cast<unsigned long>(state));
  before = state;
  if (state == D3D_OK) Draw(device);
  return g_present(device, from, to, window, dirty);
}

// After Alt-Tab in full screen. The game's Reset fails as long as anything of ours is left in video memory.
HRESULT WINAPI ResetDetour(IDirect3DDevice9* device, D3DPRESENT_PARAMETERS* parameters) {
  if (device == g_device) ImGui_ImplDX9_InvalidateDeviceObjects();
  const HRESULT result = g_reset(device, parameters);  // ImGui creates its objects again with the next picture
  log::Info("device reset: {:#x}", static_cast<unsigned long>(result));
  return result;
}

}  // namespace

int DeviceNumber() { return g_device_number; }

ImTextureID MakeTexture(int width, int height, const std::uint8_t* rgba) {
  IDirect3DTexture9* texture = nullptr;
  if (FAILED(g_device->CreateTexture(static_cast<UINT>(width), static_cast<UINT>(height), 1, 0, D3DFMT_A8R8G8B8, D3DPOOL_MANAGED, &texture, nullptr))) return 0;
  D3DLOCKED_RECT to;
  if (FAILED(texture->LockRect(0, &to, nullptr, 0))) {
    texture->Release();
    return 0;
  }
  for (int y = 0; y < height; ++y) {
    auto* row = static_cast<std::uint8_t*>(to.pBits) + y * to.Pitch;
    for (int x = 0; x < width; ++x, rgba += 4, row += 4) {
      row[0] = rgba[2];
      row[1] = rgba[1];
      row[2] = rgba[0];
      row[3] = rgba[3];
    }
  }
  texture->UnlockRect(0);
  return static_cast<ImTextureID>(reinterpret_cast<std::uintptr_t>(texture));
}

bool InstallRenderer(void (*draw)()) {
  g_draw = draw;
  // The functions are the same for all devices, so one of our own shows where they are.
  Com<IDirect3D9> d3d{Direct3DCreate9(D3D_SDK_VERSION)};
  if (!d3d.p) return false;
  D3DPRESENT_PARAMETERS p{};
  p.Windowed = TRUE;
  p.SwapEffect = D3DSWAPEFFECT_DISCARD;
  p.hDeviceWindow = GetDesktopWindow();
  p.BackBufferWidth = p.BackBufferHeight = 4;
  Com<IDirect3DDevice9> device;
  if (FAILED(d3d.p->CreateDevice(D3DADAPTER_DEFAULT, D3DDEVTYPE_HAL, p.hDeviceWindow,
                                 D3DCREATE_SOFTWARE_VERTEXPROCESSING | D3DCREATE_DISABLE_DRIVER_MANAGEMENT | D3DCREATE_FPU_PRESERVE, &p, &device.p))) {
    return false;
  }
  void** const functions = *reinterpret_cast<void***>(device.p);
  MH_Initialize();  // may have happened already
  return MH_CreateHook(functions[17], reinterpret_cast<void*>(&PresentDetour), reinterpret_cast<void**>(&g_present)) == MH_OK &&
         MH_CreateHook(functions[16], reinterpret_cast<void*>(&ResetDetour), reinterpret_cast<void**>(&g_reset)) == MH_OK &&
         MH_EnableHook(functions[17]) == MH_OK && MH_EnableHook(functions[16]) == MH_OK;
}

}  // namespace potcsr::ui
