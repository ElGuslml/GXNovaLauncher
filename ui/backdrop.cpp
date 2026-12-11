// GXNova's background (backdrop.h).

#include "ui/backdrop.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <wincodec.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <future>
#include <string_view>
#include <vector>

#include "resources.h"
#include "ui/board.h"
#include "ui/gfx.h"

namespace ui {
namespace {

// The picture's part that stays in view when the window's shape cuts it: its right edge, a little above its middle.
constexpr float kAnchorX = 1.0f;
constexpr float kAnchorY = 0.4f;
// The widest window it covers.
constexpr float kWidest = 2.6f;
constexpr double kFadeSeconds = 0.25;

struct Pixels {
  std::vector<uint8_t> rgba;
  int width = 0, height = 0;    // what was asked for
  float aspect = 0.0f;          // the picture's own
};

ImTextureID g_texture = ImTextureID_Invalid;
int g_width = 0, g_height = 0;
float g_aspect = 0.0f;  // the picture's, once read
std::future<Pixels> g_loading;
double g_shown_at = -1.0;  // when the first one was ready
bool g_failed = false;

template <typename T>
void Free(T*& object) {
  if (object) object->Release();
  object = nullptr;
}

// The picture cut to the window's shape and scaled to `width` x `height` pixels (0 high: its own shape).
Pixels Read(std::string_view file, int width, int height) {
  Pixels out;
  const bool com = SUCCEEDED(CoInitializeEx(nullptr, COINIT_MULTITHREADED));
  IWICImagingFactory* factory = nullptr;
  IWICStream* stream = nullptr;
  IWICBitmapDecoder* decoder = nullptr;
  IWICBitmapFrameDecode* frame = nullptr;
  IWICBitmapClipper* clipper = nullptr;
  IWICBitmapScaler* scaler = nullptr;
  IWICFormatConverter* converter = nullptr;
  UINT w = 0, h = 0;
  if (SUCCEEDED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&factory))) &&
      SUCCEEDED(factory->CreateStream(&stream)) &&
      SUCCEEDED(stream->InitializeFromMemory(reinterpret_cast<BYTE*>(const_cast<char*>(file.data())), DWORD(file.size()))) &&
      SUCCEEDED(factory->CreateDecoderFromStream(stream, nullptr, WICDecodeMetadataCacheOnDemand, &decoder)) &&
      SUCCEEDED(decoder->GetFrame(0, &frame)) && SUCCEEDED(frame->GetSize(&w, &h)) && w && h) {
    out.aspect = float(w) / float(h);
    if (height > 0 && float(width) / float(height) > kWidest) width = int(float(height) * out.aspect + 0.5f);
    const double scale = std::max(double(width) / double(w), double(height) / double(h));
    const UINT cut_w = std::min(w, UINT(double(width) / scale + 0.5));
    const UINT cut_h = std::min(h, UINT(double(height) / scale + 0.5));
    WICRect cut{INT(float(w - cut_w) * kAnchorX), INT(float(h - cut_h) * kAnchorY), INT(cut_w), INT(cut_h)};
    if (SUCCEEDED(factory->CreateBitmapClipper(&clipper)) && SUCCEEDED(clipper->Initialize(frame, &cut)) &&
        SUCCEEDED(factory->CreateBitmapScaler(&scaler)) &&
        SUCCEEDED(scaler->Initialize(clipper, UINT(width), UINT(height), WICBitmapInterpolationModeHighQualityCubic)) &&
        SUCCEEDED(factory->CreateFormatConverter(&converter)) &&
        SUCCEEDED(converter->Initialize(scaler, GUID_WICPixelFormat32bppRGBA, WICBitmapDitherTypeNone, nullptr, 0.0,
                                        WICBitmapPaletteTypeCustom))) {
      out.rgba.resize(size_t(width) * size_t(height) * 4);
      if (SUCCEEDED(converter->CopyPixels(nullptr, UINT(width) * 4, UINT(out.rgba.size()), out.rgba.data()))) {
        out.width = width;
        out.height = height;
      }
    }
  }
  Free(converter);
  Free(scaler);
  Free(clipper);
  Free(frame);
  Free(decoder);
  Free(stream);
  Free(factory);
  if (com) CoUninitialize();
  return out;
}

}  // namespace

bool DrawBackdrop(const ImRect& window, float alpha) {
  static const std::string_view file = Resource(IDR_ART_PICTURE);
  const int width = int(window.GetWidth());
  const int height = int(window.GetHeight());
  if (file.empty() || g_failed) return false;
  if (width <= 0 || height <= 0) return true;
  // Read: the picture at the size asked for then.
  static int asked_width = 0, asked_height = 0;
  if (g_loading.valid() && g_loading.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    Pixels pixels = g_loading.get();
    if (pixels.width <= 0) {
      g_failed = g_texture == ImTextureID_Invalid;
      return !g_failed;
    }
    gfx::DestroyTexture(g_texture);
    g_texture = gfx::CreateTexture(pixels.rgba.data(), pixels.width, pixels.height);
    g_width = asked_width;
    g_height = asked_height;
    g_aspect = pixels.aspect;
    if (g_shown_at < 0.0) g_shown_at = ImGui::GetTime();
  }
  if (!g_loading.valid() && (g_texture == ImTextureID_Invalid || g_width != width || g_height != height)) {
    asked_width = width;
    asked_height = height;
    g_loading = std::async(std::launch::async, [width, height] { return Read(file, width, height); });
  }
  if (g_texture == ImTextureID_Invalid) return true;
  float shown = alpha;
  if (MotionEnabled()) {
    shown *= float(std::clamp((ImGui::GetTime() - g_shown_at) / kFadeSeconds, 0.0, 1.0));
  }
  ImRect rect = window;
  if (window.GetWidth() / window.GetHeight() > kWidest) {
    rect.Min.x = window.Max.x - window.GetHeight() * g_aspect;
  }
  ImGui::GetWindowDrawList()->AddImage(g_texture, rect.Min, rect.Max, ImVec2(0, 0), ImVec2(1, 1),
                                       Fade(IM_COL32_WHITE, shown));
  if (rect.Min.x > window.Min.x) {
    FillGradient(ImRect(rect.Min, ImVec2(rect.Min.x + rect.GetWidth() * 0.35f, rect.Max.y)), col::kBackground,
                 Fade(col::kBackground, 0.0f), false);
  }
  return true;
}

bool BackdropBusy() {
  return g_loading.valid() || (g_shown_at >= 0.0 && ImGui::GetTime() - g_shown_at < kFadeSeconds + 0.1);
}

void ReleaseBackdrop() {
  if (g_loading.valid()) g_loading.wait();
  gfx::DestroyTexture(g_texture);
  g_texture = ImTextureID_Invalid;
}

}  // namespace ui
