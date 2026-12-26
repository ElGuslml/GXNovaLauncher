// The launcher's graphics device on POSIX systems (gfx.h): SDL's GPU API, over Vulkan. The SDK's SDL build has it and
// has neither OpenGL nor SDL_render, and Dear ImGui has a backend for it.
//
// gfx.h names Direct3D's types, which the pages pass from here to the 3D previews without looking inside: Device() is
// the SDL_GPUDevice, Context() the same (each preview takes a command buffer of its own), a shader resource view an
// SDL_GPUTexture, which is also what ImGui's backend takes as a texture id.

#include "ui/gfx.h"

#include <SDL3/SDL.h>
#include <imgui_impl_sdlgpu3.h>

#include "launcher_log.h"
#include "posix/gpu_upload.h"

namespace ui::gfx {
namespace {

SDL_GPUDevice* g_device = nullptr;
SDL_Window* g_window = nullptr;
ImVec4 g_clear;

}  // namespace

bool Init(void* window) {
  g_window = static_cast<SDL_Window*>(window);
  g_device = SDL_CreateGPUDevice(SDL_GPU_SHADERFORMAT_SPIRV, false, nullptr);
  if (!g_device) {
    launcher::Log("SDL GPU: no device (%s)", SDL_GetError());
    return false;
  }
  if (!SDL_ClaimWindowForGPUDevice(g_device, g_window)) {
    launcher::Log("SDL GPU: no swap chain (%s)", SDL_GetError());
    Shutdown();
    return false;
  }
  const char* name = SDL_GetStringProperty(SDL_GetGPUDeviceProperties(g_device), SDL_PROP_GPU_DEVICE_NAME_STRING, "?");
  launcher::Log("SDL GPU: %s, %s", SDL_GetGPUDeviceDriver(g_device), name);
  return true;
}

void Shutdown() {
  if (!g_device) return;
  SDL_WaitForGPUIdle(g_device);
  SDL_ReleaseWindowFromGPUDevice(g_device, g_window);
  SDL_DestroyGPUDevice(g_device);
  g_device = nullptr;
}

ID3D11Device* Device() { return reinterpret_cast<ID3D11Device*>(g_device); }
ID3D11DeviceContext* Context() { return reinterpret_cast<ID3D11DeviceContext*>(g_device); }

// SDL makes the swap chain again itself when the window's size changes or the system asks for it.
void Resize(int, int) {}
void RecreateSwapChain(const char*) {}

void BeginFrame(ImU32 clear_color) { g_clear = ImGui::ColorConvertU32ToFloat4(clear_color); }

void Present() {
  SDL_GPUCommandBuffer* commands = SDL_AcquireGPUCommandBuffer(g_device);
  if (!commands) {
    launcher::Log("SDL GPU: no command buffer (%s)", SDL_GetError());
    return;
  }
  // Prepared even when there is no picture to draw to (a hidden window): it uploads the fonts' texture, which ImGui
  // expects to be done with the frame that asked for it.
  ImDrawData* data = ImGui::GetDrawData();
  ImGui_ImplSDLGPU3_PrepareDrawData(data, commands);
  SDL_GPUTexture* screen = nullptr;
  if (!SDL_WaitAndAcquireGPUSwapchainTexture(commands, g_window, &screen, nullptr, nullptr)) {
    launcher::Log("SDL GPU: no swap chain texture (%s)", SDL_GetError());
  }
  if (screen) {
    SDL_GPUColorTargetInfo target = {};
    target.texture = screen;
    target.clear_color = {g_clear.x, g_clear.y, g_clear.z, g_clear.w};
    target.load_op = SDL_GPU_LOADOP_CLEAR;
    target.store_op = SDL_GPU_STOREOP_STORE;
    SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(commands, &target, 1, nullptr);
    ImGui_ImplSDLGPU3_RenderDrawData(data, commands, pass);
    SDL_EndGPURenderPass(pass);
  }
  if (!SDL_SubmitGPUCommandBuffer(commands)) launcher::Log("SDL GPU: the frame was not submitted (%s)", SDL_GetError());
  if (!screen) SDL_Delay(16);  // nothing waited for the display
}

ImTextureID CreateTexture(const uint8_t* rgba, int width, int height) {
  if (!g_device || width <= 0 || height <= 0) return ImTextureID_Invalid;
  SDL_GPUTexture* texture = launcher::gpu::MakeTexture(g_device, rgba, width, height);
  if (!texture) {
    launcher::Log("SDL GPU: no %dx%d texture (%s)", width, height, SDL_GetError());
    return ImTextureID_Invalid;
  }
  return ImTextureID(reinterpret_cast<uintptr_t>(texture));
}

void DestroyTexture(ImTextureID texture) {
  // SDL lets it go when the frames that draw it are done.
  if (g_device && texture != ImTextureID_Invalid) {
    SDL_ReleaseGPUTexture(g_device, reinterpret_cast<SDL_GPUTexture*>(uintptr_t(texture)));
  }
}

}  // namespace ui::gfx
