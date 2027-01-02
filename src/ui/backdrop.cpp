// GXNova's background (backdrop.h).

#include "ui/backdrop.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifdef _WIN32
#include <windows.h>
#include <wincodec.h>
#else
#include "posix/picture_scale.h"
#endif

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <fstream>
#include <future>
#include <iterator>
#include <memory>
#include <optional>
#include <string_view>
#include <vector>

#include "resources.h"
#include "ui/board.h"
#include "ui/gfx.h"

namespace ui {
namespace {

// The game's picture's part that stays in view when the window's shape cuts it: its right edge, a little above its
// middle.
constexpr float kAnchorX = 1.0f;
constexpr float kAnchorY = 0.4f;
// The widest window it covers.
constexpr float kWidest = 2.6f;
constexpr double kFadeSeconds = 0.25;
// The blurred picture's height in texels, and its blur: 30 pixels of 1080.
constexpr int kBlurredHeight = 180;
constexpr float kBlurSigma = 30.0f * float(kBlurredHeight) / 1080.0f;

// What the threads read: the game's picture, or the player's file (SetBackdrop), and its part that stays in view.
struct Source {
  std::string_view file;
  std::shared_ptr<const std::vector<char>> own;  // keeps `file`
  float anchor_x = kAnchorX, anchor_y = kAnchorY;
};

struct Pixels {
  std::vector<uint8_t> rgba;
  int width = 0, height = 0;
  float aspect = 0.0f;  // the picture's own
};

// A picture being read, and the one shown meanwhile.
struct Slot {
  ImTextureID texture = ImTextureID_Invalid;
  int width = 0, height = 0;  // the window it was made for
  float aspect = 0.0f;
  std::future<Pixels> loading;
  int asked_width = 0, asked_height = 0;
  int source = 0, asked_source = 0;  // g_source_number when it was made, and asked for
  double shown_at = -1.0;  // when the first one was ready
  bool failed = false;
};
Slot g_sharp;
Slot g_blurred;
// The player's picture, if there is one, and how many times it changed.
std::optional<Source> g_own;
int g_source_number = 0;
// WaitForBackdrop had it ready before the window was shown: no fading in.
bool g_ready_at_start = false;

#ifdef _WIN32
template <typename T>
void Free(T*& object) {
  if (object) object->Release();
  object = nullptr;
}

// The picture cut to the shape of `width` x `height` and scaled to it; with `whole`, in a window too wide for it, whole
// at that height.
Pixels Read(const Source& source, int width, int height, bool whole) {
  const std::string_view file = source.file;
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
    if (whole && float(width) / float(height) > kWidest) width = int(float(height) * out.aspect + 0.5f);
    const double scale = std::max(double(width) / double(w), double(height) / double(h));
    const UINT cut_w = std::min(w, UINT(double(width) / scale + 0.5));
    const UINT cut_h = std::min(h, UINT(double(height) / scale + 0.5));
    WICRect cut{INT(float(w - cut_w) * source.anchor_x), INT(float(h - cut_h) * source.anchor_y), INT(cut_w), INT(cut_h)};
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
#else
// The picture cut to the shape of `width` x `height` and scaled to it; with `whole`, in a window too wide for it, whole
// at that height.
Pixels Read(const Source& source, int width, int height, bool whole) {
  Pixels out;
  const std::optional<launcher::Rgba> picture = launcher::DecodeAnyPicture(source.file);
  if (!picture) return out;
  const int w = picture->width, h = picture->height;
  out.aspect = float(w) / float(h);
  if (whole && float(width) / float(height) > kWidest) width = int(float(height) * out.aspect + 0.5f);
  const double scale = std::max(double(width) / double(w), double(height) / double(h));
  const int cut_w = std::min(w, int(double(width) / scale + 0.5));
  const int cut_h = std::min(h, int(double(height) / scale + 0.5));
  launcher::Rgba scaled = launcher::ScalePart(*picture, int(float(w - cut_w) * source.anchor_x),
                                              int(float(h - cut_h) * source.anchor_y), cut_w, cut_h, width, height);
  out.rgba = std::move(scaled.pixels);
  out.width = width;
  out.height = height;
  return out;
}
#endif

// CSS "blur(30px) brightness(0.3) saturate(1.2)", then half of the window's color over it.
Pixels ReadBlurred(const Source& source, int width) {
  Pixels out = Read(source, width, kBlurredHeight, false);
  if (out.width <= 0) return out;
  const int w = out.width;
  const int h = out.height;
  std::vector<float> image(size_t(w) * size_t(h) * 3);
  for (size_t i = 0; i < size_t(w) * size_t(h); ++i) {
    for (size_t c = 0; c < 3; ++c) image[i * 3 + c] = float(out.rgba[i * 4 + c]);
  }
  const int reach = int(std::ceil(kBlurSigma * 3.0f));
  std::vector<float> kernel(size_t(reach) + 1);
  float sum = 0.0f;
  for (int i = 0; i <= reach; ++i) {
    kernel[size_t(i)] = std::exp(-0.5f * float(i * i) / (kBlurSigma * kBlurSigma));
    sum += kernel[size_t(i)] * (i ? 2.0f : 1.0f);
  }
  for (float& k : kernel) k /= sum;
  for (bool rows : {true, false}) {
    std::vector<float> blurred(image.size());
    for (int y = 0; y < h; ++y) {
      for (int x = 0; x < w; ++x) {
        float total[3] = {};
        for (int i = -reach; i <= reach; ++i) {
          const int sx = rows ? std::clamp(x + i, 0, w - 1) : x;
          const int sy = rows ? y : std::clamp(y + i, 0, h - 1);
          const float* from = &image[(size_t(sy) * size_t(w) + size_t(sx)) * 3];
          for (int c = 0; c < 3; ++c) total[c] += from[c] * kernel[size_t(std::abs(i))];
        }
        for (size_t c = 0; c < 3; ++c) blurred[(size_t(y) * size_t(w) + size_t(x)) * 3 + c] = total[c];
      }
    }
    image = std::move(blurred);
  }
  constexpr float kS = 1.2f;
  constexpr float kMatrix[3][3] = {{0.213f + 0.787f * kS, 0.715f - 0.715f * kS, 0.072f - 0.072f * kS},
                                   {0.213f - 0.213f * kS, 0.715f + 0.285f * kS, 0.072f - 0.072f * kS},
                                   {0.213f - 0.213f * kS, 0.715f - 0.715f * kS, 0.072f + 0.928f * kS}};
  const float over[3] = {float((col::kBackground >> IM_COL32_R_SHIFT) & 0xFF), float((col::kBackground >> IM_COL32_G_SHIFT) & 0xFF),
                         float((col::kBackground >> IM_COL32_B_SHIFT) & 0xFF)};
  for (size_t i = 0; i < size_t(w) * size_t(h); ++i) {
    const float* p = &image[i * 3];
    for (size_t c = 0; c < 3; ++c) {
      const float v = (kMatrix[c][0] * p[0] + kMatrix[c][1] * p[1] + kMatrix[c][2] * p[2]) * 0.3f;
      out.rgba[i * 4 + c] = uint8_t(std::clamp(v * 0.5f + over[c] * 0.5f, 0.0f, 255.0f) + 0.5f);
    }
    out.rgba[i * 4 + 3] = 255;
  }
  return out;
}

// The player's picture, else the game's (its file empty: the game has none).
Source Current() {
  return g_own ? *g_own : Source{GameBackdropFile(), nullptr, kAnchorX, kAnchorY};
}

// Takes a picture that was read; asks for one of the window's size when the one shown is another's, or another picture.
// False when the game has none, or it cannot be read.
bool Update(Slot& slot, int width, int height, Pixels (*read)(const Source&, int, int)) {
  if (slot.failed || Current().file.empty()) return false;
  if (slot.loading.valid() && slot.loading.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    Pixels pixels = slot.loading.get();
    if (pixels.width > 0) {
      gfx::DestroyTexture(slot.texture);
      slot.texture = gfx::CreateTexture(pixels.rgba.data(), pixels.width, pixels.height);
      slot.width = slot.asked_width;
      slot.height = slot.asked_height;
      slot.source = slot.asked_source;
      slot.aspect = pixels.aspect;
      if (slot.shown_at < 0.0) slot.shown_at = g_ready_at_start ? -1e9 : ImGui::GetTime();
    } else if (slot.asked_source == g_source_number) {
      if (g_own) {
        SetBackdrop({});  // the player's cannot be read: the game's
        return true;
      }
      slot.failed = slot.texture == ImTextureID_Invalid;
      return !slot.failed;
    }
  }
  if (!slot.loading.valid() && width > 0 && height > 0 &&
      (slot.texture == ImTextureID_Invalid || slot.width != width || slot.height != height ||
       slot.source != g_source_number)) {
    slot.asked_width = width;
    slot.asked_height = height;
    slot.asked_source = g_source_number;
    slot.loading = std::async(std::launch::async, read, Current(), width, height);
  }
  return true;
}

// Its width in steps, so that a window being resized does not ask for one after another.
int BlurredWidth(float width, float height) {
  return std::max(64, int(std::round(float(kBlurredHeight) * width / height / 16.0f)) * 16);
}

float FadeIn(const Slot& slot) {
  if (!MotionEnabled()) return 1.0f;
  return float(std::clamp((ImGui::GetTime() - slot.shown_at) / kFadeSeconds, 0.0, 1.0));
}

}  // namespace

std::string_view GameBackdropFile() {
  static const std::string_view file = Resource(IDR_ART_PICTURE);
  return file;
}

void SetBackdrop(const std::filesystem::path& file, float focus_x, float focus_y) {
  std::shared_ptr<std::vector<char>> bytes;
  if (!file.empty()) {
    std::ifstream in(file, std::ios::binary);
    if (in) bytes = std::make_shared<std::vector<char>>(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
  }
  if (!bytes || bytes->empty()) {
    if (!g_own) return;
    g_own.reset();
  } else {
    const std::string_view view(bytes->data(), bytes->size());
    g_own = Source{view, std::move(bytes), std::clamp(focus_x, 0.0f, 1.0f), std::clamp(focus_y, 0.0f, 1.0f)};
  }
  ++g_source_number;
  g_sharp.failed = g_blurred.failed = false;
}

bool DrawBackdrop(const ImRect& window, float alpha) {
  if (!Update(g_sharp, int(window.GetWidth()), int(window.GetHeight()),
              [](const Source& source, int width, int height) { return Read(source, width, height, true); })) {
    return false;
  }
  if (g_sharp.texture == ImTextureID_Invalid) return true;
  ImRect rect = window;
  if (window.GetWidth() / window.GetHeight() > kWidest) {
    rect.Min.x = window.Max.x - window.GetHeight() * g_sharp.aspect;
  }
  ImGui::GetWindowDrawList()->AddImage(g_sharp.texture, rect.Min, rect.Max, ImVec2(0, 0), ImVec2(1, 1),
                                       Fade(IM_COL32_WHITE, alpha * FadeIn(g_sharp)));
  if (rect.Min.x > window.Min.x) {
    FillGradient(ImRect(rect.Min, ImVec2(rect.Min.x + rect.GetWidth() * 0.35f, rect.Max.y)), col::kBackground,
                 Fade(col::kBackground, 0.0f), false);
  }
  return true;
}

namespace {
bool UpdateBlurred(const ImRect& window) {
  const int width = BlurredWidth(window.GetWidth(), window.GetHeight());
  return Update(g_blurred, width, kBlurredHeight, [](const Source& source, int w, int) { return ReadBlurred(source, w); });
}
}  // namespace

void PrepareBlurredBackdrop(const ImRect& window) { UpdateBlurred(window); }

bool DrawBlurredBackdrop(const ImRect& window) {
  if (!UpdateBlurred(window)) return false;
  if (g_blurred.texture != ImTextureID_Invalid) {
    ImGui::GetWindowDrawList()->AddImage(g_blurred.texture, window.Min, window.Max, ImVec2(0, 0), ImVec2(1, 1),
                                         Fade(IM_COL32_WHITE, FadeIn(g_blurred)));
  }
  return true;
}

void FillWithBackdrop(const ImRect& window, const ImRect& rect, float rounding_dp) {
  if (g_blurred.texture == ImTextureID_Invalid) {
    FillRect(rect, col::kBackground, rounding_dp);
    return;
  }
  const auto uv = [&](ImVec2 p) {
    return ImVec2((p.x - window.Min.x) / window.GetWidth(), (p.y - window.Min.y) / window.GetHeight());
  };
  ImGui::GetWindowDrawList()->AddImageRounded(g_blurred.texture, rect.Min, rect.Max, uv(rect.Min), uv(rect.Max),
                                              IM_COL32_WHITE, Radius(rounding_dp));
}

void FadeIntoBackdrop(const ImRect& window, const ImRect& strip) {
  if (g_blurred.texture == ImTextureID_Invalid) {
    FillGradient(strip, Fade(col::kBackground, 0.0f), col::kBackground, true);
    return;
  }
  const auto uv = [&](ImVec2 p) {
    return ImVec2((p.x - window.Min.x) / window.GetWidth(), (p.y - window.Min.y) / window.GetHeight());
  };
  const ImVec2 corners[] = {strip.Min, ImVec2(strip.Max.x, strip.Min.y), strip.Max, ImVec2(strip.Min.x, strip.Max.y)};
  ImDrawList* draw = ImGui::GetWindowDrawList();
  draw->PushTexture(g_blurred.texture);
  draw->PrimReserve(6, 4);
  const ImDrawIdx first = ImDrawIdx(draw->_VtxCurrentIdx);
  for (int i : {0, 1, 2, 0, 2, 3}) draw->PrimWriteIdx(ImDrawIdx(first + i));
  for (int i = 0; i < 4; ++i) draw->PrimWriteVtx(corners[i], uv(corners[i]), Fade(IM_COL32_WHITE, i < 2 ? 0.0f : 1.0f));
  draw->PopTexture();
}

void FadeScrollEnd(const ImRect& window, const ImRect& area) {
  // Less as the end comes near, so that the last row is not covered.
  const float left = ImGui::GetScrollMaxY() - ImGui::GetScrollY();
  if (left < 1.0f) return;
  const float height = std::min(Px(90.0f), left);
  FadeIntoBackdrop(window, ImRect(ImVec2(area.Min.x, area.Max.y - height), ImVec2(area.Max.x - Px(10.0f), area.Max.y)));
}

void PrefetchBackdrop(int width, int height) {
  const Source source = Current();
  if (width <= 0 || height <= 0 || source.file.empty()) return;
  if (!g_sharp.loading.valid() && g_sharp.texture == ImTextureID_Invalid) {
    g_sharp.asked_width = width;
    g_sharp.asked_height = height;
    g_sharp.asked_source = g_source_number;
    g_sharp.loading = std::async(std::launch::async, [source, width, height] { return Read(source, width, height, true); });
  }
  if (!g_blurred.loading.valid() && g_blurred.texture == ImTextureID_Invalid) {
    const int blurred = BlurredWidth(float(width), float(height));
    g_blurred.asked_width = blurred;
    g_blurred.asked_height = kBlurredHeight;
    g_blurred.asked_source = g_source_number;
    g_blurred.loading = std::async(std::launch::async, [source, blurred] { return ReadBlurred(source, blurred); });
  }
}

void WaitForBackdrop(int timeout_ms) {
  const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeout_ms);
  bool ready = g_sharp.loading.valid();
  for (Slot* slot : {&g_sharp, &g_blurred}) {
    if (slot->loading.valid()) ready = slot->loading.wait_until(until) == std::future_status::ready && ready;
  }
  g_ready_at_start = ready;
}

bool BackdropBusy() {
  for (const Slot* slot : {&g_sharp, &g_blurred}) {
    if (slot->loading.valid()) return true;
    if (slot->shown_at >= 0.0 && ImGui::GetTime() - slot->shown_at < kFadeSeconds + 0.1) return true;
  }
  return false;
}

void ReleaseBackdrop() {
  for (Slot* slot : {&g_sharp, &g_blurred}) {
    if (slot->loading.valid()) slot->loading.wait();
    gfx::DestroyTexture(slot->texture);
    slot->texture = ImTextureID_Invalid;
  }
}

}  // namespace ui
