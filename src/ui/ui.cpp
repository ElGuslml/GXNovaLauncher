// The launcher's look (ui.h).

#include "ui/ui.h"

#include "game.h"

#include "resources.h"
#include "ui/board.h"
#include "ui/gfx.h"
#include "ui/keyboard.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <map>
#include <string>
#include <utility>
#include <tuple>
#include <vector>

#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#endif
#define NANOSVG_IMPLEMENTATION
#include "nanosvg.h"
#define NANOSVGRAST_IMPLEMENTATION
#include "nanosvgrast.h"
#if defined(__clang__)
#pragma clang diagnostic pop
#endif

namespace ui {
namespace {

float g_scale = 1.0f;
bool g_capture_first = false;
ImGuiID g_first_item = 0;
ImGuiID g_focus_request = 0;
bool g_focus_request_show = false;
int g_focus_request_frames = 0;  // frames since asked: a request whose item never shows is dropped
ImFont* g_fonts[int(Font::kCount)] = {};
NSVGrasterizer* g_rasterizer = nullptr;

ImFont* FontOf(const Type& type) { return g_fonts[int(type.font)]; }

// A font's vertical metrics, in em. `file_height` is the embedded file's ascent minus its descent: ImGui sizes a font
// by it, so a CSS font size of 1 em is that many pixels for ImGui. `ascent` and `height` are the mockup's: the line box
// of "line-height: normal" and the baseline in it, as the browser laid the mockup out with Google Fonts' files.
// Source Sans 3: Adobe's static files have 1000 and -326 of 1000 units, Google Fonts' 1024 and -400. Oswald: 1193 and
// -289 in both.
struct Metrics {
  float file_height;
  float ascent;
  float height;
};
constexpr Metrics kSourceSans{1.326f, 1.024f, 1.424f};
constexpr Metrics kOswald{1.482f, 1.193f, 1.482f};
// GXNova's: Google Fonts' files, static instances of the variable ones.
constexpr Metrics kManrope{1.366f, 1.066f, 1.366f};
constexpr Metrics kJetBrainsMono{1.32f, 1.02f, 1.32f};
constexpr Metrics kUnbounded{1.24f, 0.995f, 1.24f};
const Metrics& MetricsOf(const Type& type) {
  if (type.font >= Font::kTitle) return kUnbounded;
  if (type.font >= Font::kMono) return kJetBrainsMono;
  if (type.font >= Font::kUiRegular) return kManrope;
  return type.font >= Font::kDisplayMedium ? kOswald : kSourceSans;
}
float FontPixels(const Type& type) { return Px(type.size) * MetricsOf(type).file_height; }

// The paths of each icon, in a 24-unit box (the mockup's, which follow Lucide's style; drawn here
// from scratch where the mockup had none: the mouse and the keyboard).
constexpr const char* kIconBodies[int(Icon::kCount)] = {
    /* kNone */ "",
    /* kPlay */ "<path d='M7 4l13 8-13 8z'/>",
    /* kTrophy */
    "<path d='M8 21h8'/><path d='M12 17v4'/><path d='M7 4h10v5a5 5 0 0 1-10 0z'/>"
    "<path d='M17 6h3v1a4 4 0 0 1-3.5 4'/><path d='M7 6H4v1a4 4 0 0 0 3.5 4'/>",
    /* kGamepad */
    "<rect x='2' y='6' width='20' height='12' rx='6'/><path d='M6 12h4'/><path d='M8 10v4'/>"
    "<path d='M15 11h.01'/><path d='M18 13h.01'/>",
    /* kSliders */
    "<path d='M4 6h9'/><path d='M19 6h1'/><path d='M4 12h3'/><path d='M13 12h7'/><path d='M4 18h11'/>"
    "<circle cx='16' cy='6' r='2.5'/><circle cx='10' cy='12' r='2.5'/><circle cx='18' cy='18' r='2.5'/>",
    /* kRefresh */ "<path d='M20 12a8 8 0 1 1-2.4-5.7'/><path d='M20 4v5h-5'/>",
    /* kReset */ "<path d='M4 12a8 8 0 1 0 2.4-5.7'/><path d='M4 4v5h5'/>",
    /* kHeart */ "<path d='M12 20.5s-8-4.6-8-10.6A4.4 4.4 0 0 1 12 7.3a4.4 4.4 0 0 1 8 2.6c0 6-8 10.6-8 10.6z'/>",
    /* kBrand */ launcher::game::kBrandIcon,
    /* kCheck */ "<path d='M5 12l5 5 9-10'/>",
    /* kArrowRight */ "<path d='M5 12h14'/><path d='M13 6l6 6-6 6'/>",
    /* kArrowLeft */ "<path d='M19 12H5'/><path d='M11 6l-6 6 6 6'/>",
    /* kArrowUp */ "<path d='M12 19V5'/><path d='M6 11l6-6 6 6'/>",
    /* kArrowDown */ "<path d='M12 5v14'/><path d='M6 13l6 6 6-6'/>",
    /* kChevronDown */ "<path d='M6 9l6 6 6-6'/>",
    /* kLock */ "<rect x='5' y='11' width='14' height='10' rx='2'/><path d='M8 11V8a4 4 0 0 1 8 0v3'/>",
    /* kLogOut */ "<path d='M9 20H6a2 2 0 0 1-2-2V6a2 2 0 0 1 2-2h3'/><path d='M16 16l4-4-4-4'/><path d='M20 12H9'/>",
    /* kDisc */ "<circle cx='12' cy='12' r='9'/><circle cx='12' cy='12' r='2.5'/>",
    /* kFolder */ "<path d='M3 7a2 2 0 0 1 2-2h4l2 2h8a2 2 0 0 1 2 2v8a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2z'/>",
    /* kDrive */ "<rect x='3' y='13' width='18' height='7' rx='2'/><path d='M5 13l2-8h10l2 8'/><path d='M17 16.5h.01'/>",
    /* kUpload */ "<path d='M12 15V3'/><path d='M7 8l5-5 5 5'/><path d='M4 15v4a2 2 0 0 0 2 2h12a2 2 0 0 0 2-2v-4'/>",
    /* kAlert */ "<circle cx='12' cy='12' r='9'/><path d='M12 7v6'/><path d='M12 16.5h.01'/>",
    /* kMouse */ "<rect x='6' y='3' width='12' height='18' rx='6'/><path d='M12 7v4'/>",
    /* kKeyboard */
    "<rect x='2' y='6' width='20' height='12' rx='2'/><path d='M6 10h.01'/><path d='M10 10h.01'/>"
    "<path d='M14 10h.01'/><path d='M18 10h.01'/><path d='M7 14h10'/>",
    /* kPsCross */ "<path d='M6.5 6.5l11 11'/><path d='M17.5 6.5l-11 11'/>",
    /* kPsCircle */ "<circle cx='12' cy='12' r='6.5'/>",
    /* kPsSquare */ "<rect x='6' y='6' width='12' height='12' rx='1'/>",
    /* kPsTriangle */ "<path d='M12 5.5l7 12.5H5z'/>",
    /* kPackage */
    "<path d='M12 3l8.5 4.5v9L12 21l-8.5-4.5v-9z'/><path d='M3.5 7.5L12 12l8.5-4.5'/><path d='M12 12v9'/>"
    "<path d='M7.8 5.3l8.5 4.6'/>",
    /* kTrash */
    "<path d='M4 7h16'/><path d='M10 11v6'/><path d='M14 11v6'/><path d='M6 7l1 12a2 2 0 0 0 2 2h6a2 2 0 0 0 2-2l1-12'/>"
    "<path d='M9 7V4h6v3'/>",
    /* kGuitar: the 2026-10-28 mockup's, a guitar tilted 40 degrees */
    "<g transform='rotate(40 12 12)'><path d='M11 13C10.4 11.6 9.6 10.2 8.6 10.4C7.4 10.6 7.6 12.6 7.9 14.2C8.1 15.4 6.6 16.6 "
    "6.7 19C6.8 21.6 9.2 23.4 12 23.4S17.3 21.8 17.3 19.2C17.3 16.8 15.9 15.8 16.1 14.6C16.3 13.4 16.6 11.9 15.6 11.6C14.6 "
    "11.3 13.6 12.4 13 13.2M11 13V6.5M13 13.2V6.5M11 6.5V1.7Q11 1 11.7 1.1L13.3 1.6Q14 1.9 13.8 2.6L13 6.5M11 2.6H9.8M11 "
    "4H9.8M11 5.4H9.8M10.2 16.2h3.6M10.2 18.4h3.6'/></g>",
    /* kDrum */
    "<ellipse cx='12' cy='9' rx='8' ry='3'/><path d='M4 9v7c0 1.7 3.6 3 8 3s8-1.3 8-3V9'/><path d='M3 2l7 6'/>"
    "<path d='M21 2l-7 6'/>",
    /* kCamera */
    "<path d='M4 8h3l2-3h6l2 3h3v11H4z'/><circle cx='12' cy='13' r='3.5'/>",
    /* kClose */
    "<path d='M6 6l12 12'/><path d='M18 6L6 18'/>",
    /* kChevronUp */
    "<path d='M7 15l5-5 5 5'/>",
    /* kPencil */
    "<path d='M4 20h4L19 9l-4-4L4 16z'/><path d='M13.5 6.5l4 4'/>",
    /* kPin */
    "<path d='M9 4h6l-1 6 3 3v2H7v-2l3-3z'/><path d='M12 15v6'/>",
    /* kInfo */
    "<circle cx='12' cy='12' r='9'/><path d='M12 11v6'/><path d='M12 7.5v.5'/>",
    /* kPlus */
    "<path d='M12 5v14'/><path d='M5 12h14'/>",
    /* kClock */
    "<circle cx='12' cy='12' r='9'/><path d='M12 7v5l3 2'/>",
    /* kFlame */
    "<path d='M12 3c1 3 4 5 5 8a5.5 5.5 0 1 1-11 1c0-2 1-3.5 2-4.5 0 2 1 3 2 3-1-3 1-5.5 2-7.5z'/>",
    /* kChevronRight */ "<path d='M9 6l6 6-6 6'/>",
    /* kChevronLeft */ "<path d='M15 6l-6 6 6 6'/>",
    /* kMicrophone */
    "<rect x='9' y='2' width='6' height='12' rx='3'/><path d='M5 10v1a7 7 0 0 0 14 0v-1'/><path d='M12 18v4'/>"
    "<path d='M8 22h8'/>",
    /* kList */
    "<path d='M9 6h11'/><path d='M9 12h11'/><path d='M9 18h11'/><path d='M4 6h.5'/><path d='M4 12h.5'/>"
    "<path d='M4 18h.5'/>",
    /* kListPlus */
    "<path d='M3 6h14'/><path d='M3 12h9'/><path d='M3 18h7'/><path d='M18 13v8'/><path d='M14 17h8'/>",
    /* kCup */
    "<path d='M6 9H4.5a2.5 2.5 0 0 1 0-5H6'/><path d='M18 9h1.5a2.5 2.5 0 0 0 0-5H18'/><path d='M4 22h16'/>"
    "<path d='M10 14.66V17c0 .55-.47.98-.97 1.21C7.85 18.75 7 20.24 7 22'/>"
    "<path d='M14 14.66V17c0 .55.47.98.97 1.21C16.15 18.75 17 20.24 17 22'/><path d='M18 2H6v7a6 6 0 0 0 12 0V2Z'/>",
    /* kMonitor */ "<rect x='2' y='3' width='20' height='14' rx='2'/><path d='M8 21h8'/><path d='M12 17v4'/>",
    /* kDownload */
    "<path d='M21 15v4a2 2 0 0 1-2 2H5a2 2 0 0 1-2-2v-4'/><path d='M7 10l5 5 5-5'/><path d='M12 15V3'/>",
    /* kHeartOpen */
    "<path d='M19 14c1.49-1.46 3-3.21 3-5.5A5.5 5.5 0 0 0 16.5 3c-1.76 0-3 .5-4.5 2-1.5-1.5-2.74-2-4.5-2A5.5 5.5 0 0 0 2 "
    "8.5c0 2.3 1.5 4.05 3 5.5l7 7Z'/>",
    /* kExit */ "<path d='M9 21H5a2 2 0 0 1-2-2V5a2 2 0 0 1 2-2h4'/><path d='M16 17l5-5-5-5'/><path d='M21 12H9'/>",
    /* kWarning */
    "<path d='M21.73 18l-8-14a2 2 0 0 0-3.48 0l-8 14A2 2 0 0 0 4 21h16a2 2 0 0 0 1.73-3'/><path d='M12 9v4'/>"
    "<path d='M12 17h.01'/>",
    /* kTimer */ "<circle cx='12' cy='12' r='9'/><path d='M12 7v5l3.5 2'/>",
    /* kGlobe */
    "<circle cx='12' cy='12' r='9'/><path d='M3 12h18'/><path d='M12 3a14 14 0 0 1 0 18a14 14 0 0 1 0-18z'/>",
    /* kStar */
    "<path d='M12 2l3.09 6.26L22 9.27l-5 4.87 1.18 6.88L12 17.77l-6.18 3.25L7 14.14 2 9.27l6.91-1.01z'/>",
    /* kGamerscore */ "<circle cx='12' cy='12' r='10'/><path d='M15 9.5a3.5 3.5 0 1 0 0 5V12h-2.5'/>",
    /* kCheckCircle */ "<path d='M21.801 10A10 10 0 1 1 17 3.335'/><path d='M9 11l3 3L22 4'/>",
    /* kFire */
    "<path d='M8.5 14.5A2.5 2.5 0 0 0 11 12c0-1.38-.5-2-1-3-1.072-2.143-.224-4.054 2-6 .5 2.5 2 4.9 4 6.5 2 1.6 3 3.5 3 "
    "5.5a7 7 0 1 1-14 0c0-1.153.433-2.294 1-3a2.5 2.5 0 0 0 2.5 2.5z'/>",
    /* kSlidersH */
    "<path d='M21 4h-7'/><path d='M10 4H3'/><path d='M21 12h-9'/><path d='M8 12H3'/><path d='M21 20h-5'/>"
    "<path d='M12 20H3'/><path d='M14 2v4'/><path d='M8 10v4'/><path d='M16 18v4'/>",
    /* kImage */
    "<rect x='3' y='3' width='18' height='18' rx='2'/><circle cx='9' cy='9' r='2'/>"
    "<path d='M21 15l-3.086-3.086a2 2 0 0 0-2.828 0L6 21'/>",
    /* kSparkles */
    "<path d='M9.937 15.5A2 2 0 0 0 8.5 14.063l-6.135-1.582a.5.5 0 0 1 0-.962L8.5 9.936A2 2 0 0 0 9.937 8.5l1.582-6.135"
    "a.5.5 0 0 1 .963 0L14.063 8.5A2 2 0 0 0 15.5 9.937l6.135 1.581a.5.5 0 0 1 0 .964L15.5 14.063a2 2 0 0 0-1.437 "
    "1.437l-1.582 6.135a.5.5 0 0 1-.963 0z'/>",
    /* kSpeaker */
    "<path d='M11 4.702a.705.705 0 0 0-1.203-.498L6.413 7.587A1.4 1.4 0 0 1 5.416 8H3a1 1 0 0 0-1 1v6a1 1 0 0 0 1 1h2.416"
    "a1.4 1.4 0 0 1 .997.413l3.383 3.384A.705.705 0 0 0 11 19.298z'/><path d='M16 9a5 5 0 0 1 0 6'/>"
    "<path d='M19.364 18.364a9 9 0 0 0 0-12.728'/>",
    /* kHighway */
    "<path d='M8 3L4 21'/><path d='M16 3l4 18'/><path d='M12 4v3M12 11v3M12 18v2'/>",
    /* kBolt */
    "<path d='M13 2L4 14h7l-1 8 9-12h-7z'/>",
    /* kVenue */
    "<path d='M3 10l9-6 9 6'/><path d='M5 10v10h14V10'/><path d='M10 20v-5h4v5'/>",
};

struct Picture {
  ImTextureID texture = ImTextureID_Invalid;
  int width = 0;
  int height = 0;
};

// Icons by (icon, pixel size, stroke in hundredths, filled).
std::map<std::tuple<int, int, int, bool>, Picture> g_icons;
// SVG pictures (avatars) by (key, pixel size).
std::map<std::pair<std::string, int>, Picture> g_svgs;
// Stroke icons given by their SVG (other games' marks) by (key, pixel size, stroke in hundredths).
std::map<std::tuple<std::string, int, int>, Picture> g_svg_icons;

struct ArtCache {
  Picture picture;
  std::chrono::steady_clock::time_point drawn_at;
};
ArtCache g_art[int(Art::kCount)];

// Rasterizes SVG text into a width x height picture: scaled by `scale`, moved by (tx, ty) pixels.
Picture Rasterize(std::string svg, int width, int height, float scale, float tx, float ty) {
  Picture picture;
  if (width <= 0 || height <= 0) {
    return picture;
  }
  if (!g_rasterizer) {
    g_rasterizer = nsvgCreateRasterizer();
  }
  NSVGimage* image = nsvgParse(svg.data(), "px", 96.0f);
  if (!image) {
    return picture;
  }
  std::vector<uint8_t> pixels(size_t(width) * size_t(height) * 4);
  nsvgRasterize(g_rasterizer, image, tx, ty, scale, pixels.data(), width, height, width * 4);
  nsvgDelete(image);
  picture.texture = gfx::CreateTexture(pixels.data(), width, height);
  picture.width = width;
  picture.height = height;
  return picture;
}

void Release(Picture& picture) {
  gfx::DestroyTexture(picture.texture);
  picture = {};
}

// Decodes the UTF-8 character at `s`; returns its length.
int NextChar(const char* s, const char* end, unsigned int* c) { return ImTextCharFromUtf8(c, s, end); }

ImDrawList* List() { return ImGui::GetWindowDrawList(); }

}  // namespace

ImU32 Fade(ImU32 color, float alpha) {
  uint32_t a = (color >> IM_COL32_A_SHIFT) & 0xFF;
  a = uint32_t(std::clamp(float(a) * alpha, 0.0f, 255.0f) + 0.5f);
  return (color & ~IM_COL32_A_MASK) | (a << IM_COL32_A_SHIFT);
}

ImU32 Brighten(ImU32 color) {
  auto channel = [&](int shift) {
    uint32_t v = (color >> shift) & 0xFF;
    return std::min<uint32_t>(255, uint32_t(float(v) * 1.15f + 0.5f)) << shift;
  };
  return (color & IM_COL32_A_MASK) | channel(IM_COL32_R_SHIFT) | channel(IM_COL32_G_SHIFT) |
         channel(IM_COL32_B_SHIFT);
}

void SetScale(float pixels_per_dp) { g_scale = pixels_per_dp; }
float Scale() { return g_scale; }

float Radius(float dp) { return Px(dp * col::kRoundness); }

std::string_view Resource(int id) {
  // The launcher's own (gxnova.dll), whatever program opened it.
  static const HMODULE module = [] {
    HMODULE own = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&Resource), &own);
    return own;
  }();
  HRSRC info = FindResourceW(module, MAKEINTRESOURCEW(id), MAKEINTRESOURCEW(10));  // RT_RCDATA
  if (!info) {
    return {};
  }
  HGLOBAL data = LoadResource(module, info);
  const void* bytes = data ? LockResource(data) : nullptr;
  return bytes ? std::string_view(static_cast<const char*>(bytes), SizeofResource(module, info))
               : std::string_view();
}

// --- Type ---

// A font of Windows (C:\Windows\Fonts), mapped into memory for the program's life: only the pages ImGui reads
// are loaded. Empty if it is not there.
std::string_view MapWindowsFont(const wchar_t* name) {
  wchar_t path[MAX_PATH];
  UINT length = GetWindowsDirectoryW(path, MAX_PATH);
  if (length == 0 || length + 8 + wcslen(name) >= MAX_PATH) {
    return {};
  }
  wcscat_s(path, L"\\Fonts\\");
  wcscat_s(path, name);
  HANDLE file = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
  if (file == INVALID_HANDLE_VALUE) {
    return {};
  }
  LARGE_INTEGER size = {};
  HANDLE mapping = GetFileSizeEx(file, &size) ? CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr) : nullptr;
  CloseHandle(file);
  const void* view = mapping ? MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0) : nullptr;
  if (mapping) {
    CloseHandle(mapping);  // the view keeps it
  }
  return view ? std::string_view(static_cast<const char*>(view), size_t(size.QuadPart)) : std::string_view();
}

// Windows' fonts for the scripts Source Sans 3 does not have, which the names of the game's languages (game.h, in
// their own words) use: merged after it into each font, in this order.
std::vector<std::string_view> FallbackFonts() {
  bool han = false, kana = false, hangul = false, cyrillic = false;
  bool traditional = false, simplified = false;
  for (const launcher::game::Language& language : launcher::game::kLanguages) {
    traditional = traditional || language.id == 8;
    simplified = simplified || language.id == 10;
    for (const char* s = language.name; *s;) {
      unsigned int c;
      s += NextChar(s, nullptr, &c);
      han = han || (c >= 0x4E00 && c <= 0x9FFF);
      kana = kana || (c >= 0x3040 && c <= 0x30FF);
      hangul = hangul || (c >= 0xAC00 && c <= 0xD7AF) || (c >= 0x1100 && c <= 0x11FF) || (c >= 0x3130 && c <= 0x318F);
      cyrillic = cyrillic || (c >= 0x0400 && c <= 0x04FF);
    }
  }
  std::vector<std::string_view> fonts;
  auto add = [&](std::initializer_list<const wchar_t*> names) {
    for (const wchar_t* name : names) {
      if (std::string_view font = MapWindowsFont(name); !font.empty()) {
        fonts.push_back(font);
        return;
      }
    }
  };
  if (kana || (han && !traditional && !simplified)) add({L"YuGothM.ttc", L"msgothic.ttc"});
  if (han && traditional) add({L"msjh.ttc", L"mingliu.ttc"});
  if (han && simplified) add({L"msyh.ttc", L"simsun.ttc"});
  if (hangul) add({L"malgun.ttf", L"gulim.ttc"});
  if (cyrillic) add({L"segoeui.ttf", L"arial.ttf"});
  return fonts;
}

bool LoadFonts() {
  ImGuiIO& io = ImGui::GetIO();
  constexpr int kIds[int(Font::kCount)] = {IDR_FONT_REGULAR,         IDR_FONT_MEDIUM,
                                           IDR_FONT_SEMIBOLD,        IDR_FONT_BOLD,
                                           IDR_FONT_DISPLAY_MEDIUM,  IDR_FONT_DISPLAY_SEMIBOLD,
                                           IDR_FONT_DISPLAY_BOLD,    IDR_FONT_UI_REGULAR,
                                           IDR_FONT_UI_MEDIUM,       IDR_FONT_UI_SEMIBOLD,
                                           IDR_FONT_UI_BOLD,         IDR_FONT_UI_EXTRABOLD,
                                           IDR_FONT_MONO,            IDR_FONT_MONO_MEDIUM,
                                           IDR_FONT_MONO_BOLD,       IDR_FONT_TITLE};
  constexpr const char* kNames[int(Font::kCount)] = {"Source Sans 3 Regular", "Source Sans 3 Medium",
                                                     "Source Sans 3 SemiBold", "Source Sans 3 Bold",
                                                     "Oswald Medium",          "Oswald SemiBold",
                                                     "Oswald Bold",            "Manrope Regular",
                                                     "Manrope Medium",         "Manrope SemiBold",
                                                     "Manrope Bold",           "Manrope ExtraBold",
                                                     "JetBrains Mono Regular", "JetBrains Mono Medium",
                                                     "JetBrains Mono Bold",    "Unbounded ExtraBold"};
  for (int i = 0; i < int(Font::kCount); ++i) {
    std::string_view data = Resource(kIds[i]);
    if (data.empty()) {
      return false;
    }
    ImFontConfig config;
    config.FontDataOwnedByAtlas = false;  // the resource stays mapped
    // ImGui sizes a font by its ascent minus its descent (Metrics::file_height, FontPixels). (A negative size
    // would map the em square, but ImGui 1.92 then scales glyph advances by a negative factor.)
    config.SizePixels = 16.0f;
    std::snprintf(config.Name, sizeof(config.Name), "%s", kNames[i]);
    g_fonts[i] = io.Fonts->AddFontFromMemoryTTF(const_cast<char*>(data.data()), int(data.size()), 0.0f, &config);
    if (!g_fonts[i]) {
      return false;
    }
    static const std::vector<std::string_view> fallbacks = FallbackFonts();
    for (std::string_view fallback : fallbacks) {
      ImFontConfig merge;
      merge.MergeMode = true;
      merge.DstFont = g_fonts[i];
      merge.FontDataOwnedByAtlas = false;  // mapped for the program's life
      io.Fonts->AddFontFromMemoryTTF(const_cast<char*>(fallback.data()), int(fallback.size()), 0.0f, &merge);
    }
  }
  return true;
}

float LineHeight(const Type& type) { return Px(type.size) * MetricsOf(type).height; }

ImVec2 MeasureText(const Type& type, std::string_view text) {
  float size = Px(type.size);
  ImVec2 extent = FontOf(type)->CalcTextSizeA(FontPixels(type), FLT_MAX, 0.0f, text.data(), text.data() + text.size());
  if (type.tracking != 0.0f) {
    int count = 0;
    for (const char* s = text.data(); s < text.data() + text.size();) {
      unsigned int c;
      s += NextChar(s, text.data() + text.size(), &c);
      ++count;
    }
    extent.x += float(count) * type.tracking * size;
  }
  return {extent.x, LineHeight(type)};
}

void DrawLabel(const Type& type, ImVec2 pos, ImU32 color, std::string_view text, float line_height) {
  if (text.empty()) {
    return;
  }
  ImFont* font = FontOf(type);
  float size = Px(type.size);
  float pixels = FontPixels(type);
  // CSS puts the baseline at the top of the line box, plus half the leading, plus the ascent; ImGui puts it at the
  // top plus its baked (rounded) ascent.
  const Metrics& metrics = MetricsOf(type);
  float box = line_height > 0.0f ? line_height : LineHeight(type);
  float baseline = pos.y + (box - size * metrics.height) * 0.5f + size * metrics.ascent;
  ImVec2 at = Snap(ImVec2(pos.x, baseline - font->GetFontBaked(pixels)->Ascent));
  const char* begin = text.data();
  const char* end = begin + text.size();
  if (type.tracking == 0.0f) {
    List()->AddText(font, pixels, at, color, begin, end);
    return;
  }
  float spacing = type.tracking * size;
  for (const char* s = begin; s < end;) {
    unsigned int c;
    int length = NextChar(s, end, &c);
    List()->AddText(font, pixels, Snap(at), color, s, s + length);
    at.x += font->CalcTextSizeA(pixels, FLT_MAX, 0.0f, s, s + length).x + spacing;
    s += length;
  }
}

float DrawParagraph(const Type& type, ImVec2 pos, float width, float line_height, ImU32 color,
                      std::string_view text, bool draw, float align) {
  ImFont* font = FontOf(type);
  float size = Px(type.size);
  float step = line_height * size;
  const char* s = text.data();
  const char* end = s + text.size();
  float y = pos.y;
  while (s < end) {
    const char* line_end = font->CalcWordWrapPosition(FontPixels(type), s, end, width);
    if (line_end <= s) {
      line_end = s + 1;
    }
    const char* newline = std::find(s, line_end, '\n');
    if (newline < line_end) {
      line_end = newline;
    }
    if (draw) {
      std::string_view line(s, size_t(line_end - s));
      while (!line.empty() && line.back() == ' ') {
        line.remove_suffix(1);
      }
      float x = pos.x + (align > 0.0f ? (width - MeasureText(type, line).x) * align : 0.0f);
      DrawLabel(type, {x, y}, color, line, step);
    }
    y += step;
    s = line_end;
    if (s < end && *s == '\n') {
      ++s;
    } else {
      while (s < end && *s == ' ') {
        ++s;
      }
    }
  }
  return y - pos.y;
}

std::string Upper(std::string_view text) {
  if (text.empty()) {
    return {};
  }
  int length = MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0);
  std::wstring wide(size_t(std::max(length, 0)), L'\0');
  MultiByteToWideChar(CP_UTF8, 0, text.data(), int(text.size()), wide.data(), length);
  // Windows' own mapping, which knows the accented letters ("é" -> "É").
  CharUpperBuffW(wide.data(), DWORD(wide.size()));
  int bytes = WideCharToMultiByte(CP_UTF8, 0, wide.data(), int(wide.size()), nullptr, 0, nullptr, nullptr);
  std::string upper(size_t(std::max(bytes, 0)), '\0');
  WideCharToMultiByte(CP_UTF8, 0, wide.data(), int(wide.size()), upper.data(), bytes, nullptr, nullptr);
  return upper;
}

std::string Title(std::string_view text) { return launcher::game::kUppercaseTitles ? Upper(text) : std::string(text); }

std::string Ellipsize(const Type& type, std::string_view text, float width) {
  if (MeasureText(type, text).x <= width) {
    return std::string(text);
  }
  std::string cut(text);
  while (!cut.empty()) {
    // Drop one whole UTF-8 character.
    size_t back = cut.size() - 1;
    while (back > 0 && (static_cast<unsigned char>(cut[back]) & 0xC0) == 0x80) {
      --back;
    }
    cut.resize(back);
    while (!cut.empty() && cut.back() == ' ') {
      cut.pop_back();
    }
    if (MeasureText(type, cut + "\xE2\x80\xA6").x <= width) {
      break;
    }
  }
  return cut + "\xE2\x80\xA6";
}

// --- Pictures ---

void DrawIcon(Icon icon, ImVec2 pos, float size, ImU32 color, float stroke, bool filled) {
  if (icon == Icon::kNone || icon >= Icon::kCount) {
    return;
  }
  int pixels = std::max(1, int(Snap(Px(size))));
  auto key = std::make_tuple(int(icon), pixels, int(stroke * 100.0f + 0.5f), filled);
  auto it = g_icons.find(key);
  if (it == g_icons.end()) {
    char header[256];
    if (filled) {
      std::snprintf(header, sizeof(header),
                    "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' fill='#FFFFFF' stroke='none'>");
    } else {
      std::snprintf(header, sizeof(header),
                    "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' fill='none' stroke='#FFFFFF' "
                    "stroke-width='%g' stroke-linecap='round' stroke-linejoin='round'>",
                    double(stroke));
    }
    std::string svg = std::string(header) + kIconBodies[int(icon)] + "</svg>";
    it = g_icons.emplace(key, Rasterize(std::move(svg), pixels, pixels, float(pixels) / 24.0f, 0, 0)).first;
  }
  if (it->second.texture == ImTextureID_Invalid) {
    return;
  }
  ImVec2 at = Snap(pos);
  List()->AddImage(it->second.texture, at, ImVec2(at.x + float(pixels), at.y + float(pixels)), ImVec2(0, 0),
                   ImVec2(1, 1), color);
}

// The art's size in its own units: its SVG's viewBox, read once.
static ImVec2 ArtSize(Art art, int id) {
  static ImVec2 sizes[int(Art::kCount)] = {};
  ImVec2& size = sizes[int(art)];
  if (size.x <= 0.0f || size.y <= 0.0f) {
    std::string svg(Resource(id));
    if (NSVGimage* image = nsvgParse(svg.data(), "px", 96.0f)) {
      size = ImVec2(image->width, image->height);
      nsvgDelete(image);
    }
    if (size.x <= 0.0f || size.y <= 0.0f) {
      size = ImVec2(1000.0f, 480.0f);
    }
  }
  return size;
}

static Picture g_custom_bg = {};
static std::vector<uint8_t> g_custom_bg_rgba;
static int g_custom_bg_w = 0;
static int g_custom_bg_h = 0;

void SetBackgroundImage(const uint8_t* rgba, int width, int height) {
  Release(g_custom_bg);
  g_custom_bg_rgba.clear();
  g_custom_bg_w = 0;
  g_custom_bg_h = 0;
  if (!rgba || width <= 0 || height <= 0) {
    return;
  }
  const size_t bytes = size_t(width) * size_t(height) * 4u;
  g_custom_bg_rgba.assign(rgba, rgba + bytes);
  g_custom_bg_w = width;
  g_custom_bg_h = height;
}

void ClearBackgroundImage() {
  Release(g_custom_bg);
  g_custom_bg_rgba.clear();
  g_custom_bg_w = 0;
  g_custom_bg_h = 0;
}

void DrawArt(Art art, const ImRect& rect, ImVec2 anchor, float rounding, ImDrawFlags corners, float alpha) {
  constexpr int kIds[int(Art::kCount)] = {IDR_ART_BACKGROUND};
  int width = int(Snap(rect.GetWidth()));
  int height = int(Snap(rect.GetHeight()));
  if (width <= 0 || height <= 0 || alpha <= 0.0f) {
    return;
  }
  if (art == Art::kBackground && !g_custom_bg_rgba.empty() && g_custom_bg_w > 0 && g_custom_bg_h > 0) {
    if (g_custom_bg.texture == ImTextureID_Invalid) {
      g_custom_bg.texture = gfx::CreateTexture(g_custom_bg_rgba.data(), g_custom_bg_w, g_custom_bg_h);
      g_custom_bg.width = g_custom_bg_w;
      g_custom_bg.height = g_custom_bg_h;
    }
  }
  if (art == Art::kBackground && g_custom_bg.texture != ImTextureID_Invalid && g_custom_bg.width > 0 &&
      g_custom_bg.height > 0) {
    // Cover-fit UV crop around `anchor` (0..1 per axis), matching the SVG slice behavior.
    const float src_aspect = float(g_custom_bg.width) / float(g_custom_bg.height);
    const float dst_aspect = float(width) / float(height);
    ImVec2 uv0(0.0f, 0.0f);
    ImVec2 uv1(1.0f, 1.0f);
    if (src_aspect > dst_aspect) {
      const float visible_u = dst_aspect / src_aspect;
      uv0.x = (1.0f - visible_u) * anchor.x;
      uv1.x = uv0.x + visible_u;
    } else if (dst_aspect > src_aspect) {
      const float visible_v = src_aspect / dst_aspect;
      uv0.y = (1.0f - visible_v) * anchor.y;
      uv1.y = uv0.y + visible_v;
    }
    ImVec2 a = Snap(rect.Min);
    ImVec2 b = Snap(rect.Max);
    ImU32 tint = Fade(IM_COL32_WHITE, alpha);
    if (rounding > 0.0f) {
      List()->AddImageRounded(g_custom_bg.texture, a, b, uv0, uv1, tint, Radius(rounding), corners);
    } else {
      List()->AddImage(g_custom_bg.texture, a, b, uv0, uv1, tint);
    }
    return;
  }
  ArtCache& cache = g_art[int(art)];
  auto now = std::chrono::steady_clock::now();
  // While the window is being resized, the last picture stretches; it is drawn again at most 10 times a
  // second.
  if ((cache.picture.width != width || cache.picture.height != height) &&
      (cache.picture.texture == ImTextureID_Invalid || now - cache.drawn_at > std::chrono::milliseconds(100))) {
    Release(cache.picture);
    ImVec2 view = ArtSize(art, kIds[int(art)]);
    float vw = view.x;
    float vh = view.y;
    float scale = std::max(float(width) / vw, float(height) / vh);
    float tx = (float(width) - vw * scale) * anchor.x;
    float ty = (float(height) - vh * scale) * anchor.y;
    cache.picture = Rasterize(std::string(Resource(kIds[int(art)])), width, height, scale, tx, ty);
    cache.drawn_at = now;
  }
  if (cache.picture.texture == ImTextureID_Invalid) {
    return;
  }
  ImVec2 a = Snap(rect.Min);
  ImVec2 b = Snap(rect.Max);
  ImU32 tint = Fade(IM_COL32_WHITE, alpha);
  if (rounding > 0.0f) {
    List()->AddImageRounded(cache.picture.texture, a, b, ImVec2(0, 0), ImVec2(1, 1), tint, Radius(rounding), corners);
  } else {
    List()->AddImage(cache.picture.texture, a, b, ImVec2(0, 0), ImVec2(1, 1), tint);
  }
}

void DrawSvg(std::string_view key, std::string_view body, float view, const ImRect& rect, bool circle) {
  int pixels = std::max(1, int(Snap(std::min(rect.GetWidth(), rect.GetHeight()))));
  auto cache_key = std::make_pair(std::string(key), pixels);
  auto it = g_svgs.find(cache_key);
  if (it == g_svgs.end()) {
    char header[160];
    std::snprintf(header, sizeof(header), "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 %g %g'>",
                  double(view), double(view));
    std::string svg = std::string(header) + std::string(body) + "</svg>";
    it = g_svgs.emplace(cache_key, Rasterize(std::move(svg), pixels, pixels, float(pixels) / view, 0, 0)).first;
  }
  DrawTexture(it->second.texture, ImRect(rect.Min, ImVec2(rect.Min.x + float(pixels), rect.Min.y + float(pixels))),
              circle);
}

void DrawIconSvg(std::string_view key, std::string_view body, ImVec2 pos, float size, ImU32 color, float stroke) {
  int pixels = std::max(1, int(Snap(Px(size))));
  auto cache_key = std::make_tuple(std::string(key), pixels, int(stroke * 100.0f + 0.5f));
  auto it = g_svg_icons.find(cache_key);
  if (it == g_svg_icons.end()) {
    char header[256];
    std::snprintf(header, sizeof(header),
                  "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 24 24' fill='none' stroke='#FFFFFF' "
                  "stroke-width='%g' stroke-linecap='round' stroke-linejoin='round'>",
                  double(stroke));
    std::string svg = std::string(header) + std::string(body) + "</svg>";
    it = g_svg_icons.emplace(cache_key, Rasterize(std::move(svg), pixels, pixels, float(pixels) / 24.0f, 0, 0)).first;
  }
  if (it->second.texture == ImTextureID_Invalid) {
    return;
  }
  ImVec2 at = Snap(pos);
  List()->AddImage(it->second.texture, at, ImVec2(at.x + float(pixels), at.y + float(pixels)), ImVec2(0, 0),
                   ImVec2(1, 1), color);
}

void Ring(ImVec2 center, float radius_dp, float thickness_dp, float fraction, ImU32 track, ImU32 fill) {
  constexpr float kPi = 3.14159265f;
  float radius = Px(radius_dp);
  float thickness = Px(thickness_dp);
  ImDrawList* draw = List();
  draw->PathArcTo(center, radius, 0.0f, 2.0f * kPi, 64);
  draw->PathStroke(track, ImDrawFlags_Closed, thickness);
  fraction = std::clamp(fraction, 0.0f, 1.0f);
  if (fraction > 0.0f) {
    float start = -0.5f * kPi;
    draw->PathArcTo(center, radius, start, start + 2.0f * kPi * fraction, std::max(8, int(64.0f * fraction)));
    draw->PathStroke(fill, ImDrawFlags_None, thickness);
  }
}

void DrawTexture(ImTextureID texture, const ImRect& rect, bool circle) {
  if (texture == ImTextureID_Invalid) {
    return;
  }
  ImVec2 a = Snap(rect.Min);
  ImVec2 b = Snap(rect.Max);
  if (circle) {
    List()->AddImageRounded(texture, a, b, ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE, (b.x - a.x) * 0.5f);
  } else {
    List()->AddImage(texture, a, b);
  }
}

void DrawRoundedTexture(ImTextureID texture, const ImRect& rect, float rounding_dp) {
  if (texture == ImTextureID_Invalid) {
    return;
  }
  List()->AddImageRounded(texture, Snap(rect.Min), Snap(rect.Max), ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE,
                          Radius(rounding_dp));
}

namespace {

struct FieldLimit {
  size_t max_chars;
};

// Keeps a field's text within its characters as it is typed or pasted.
int LimitField(ImGuiInputTextCallbackData* data) {
  const size_t max_chars = static_cast<FieldLimit*>(data->UserData)->max_chars;
  size_t chars = 0;
  for (int i = 0; i < data->BufTextLen; ++i) {
    if ((static_cast<unsigned char>(data->Buf[i]) & 0xC0) != 0x80) {
      if (chars == max_chars) {
        data->DeleteChars(i, data->BufTextLen - i);
        break;
      }
      ++chars;
    }
  }
  return 0;
}

}  // namespace

bool TextField(const char* id, const ImRect& rect, std::string* value, size_t max_chars, std::string_view hint,
               const FieldLook* look) {
  static const FieldLook kPlain;
  const FieldLook& style = look ? *look : kPlain;
  const Type& kType = style.type;
  ImGuiID item = ImGui::GetID(id);
  // Taken with a controller (A on the field with the focus, or while it is typed in): the on-screen keyboard
  // (keyboard.h). What Done typed there is written here as typing writes it.
  if (!KeyboardOpen() && ((GImGui->NavId == item && GImGui->NavCursorVisible) || GImGui->ActiveId == item) &&
      ImGui::IsKeyPressed(ImGuiKey_GamepadFaceDown, false)) {
    OpenKeyboard(item, hint, {}, *value, max_chars);
  }
  const bool typed = TakeKeyboardText(item, value);
  bool active = ImGui::GetActiveID() == item;
  bool hovered = ImGui::IsMouseHoveringRect(rect.Min, rect.Max);
  // Launcher 3.18: 12 dp corners; being typed in (or focused) it shows the focus's outline, not the accent.
  FillRect(rect, style.fill, style.radius);
  StrokeRect(rect, hovered && !active ? style.hovered : style.line, style.radius, style.border);

  // Dear ImGui's own field, without its frame, over the text's line.
  ImFont* font = FontOf(kType);
  float pixels = FontPixels(kType);
  float padding_x = Px(style.padding);
  ImGui::PushFont(font, pixels);
  float frame_height = ImGui::GetFrameHeight();
  ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(0.0f, ImGui::GetStyle().FramePadding.y));
  ImGui::PushStyleColor(ImGuiCol_FrameBg, IM_COL32(0, 0, 0, 0));
  ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, IM_COL32(0, 0, 0, 0));
  ImGui::PushStyleColor(ImGuiCol_FrameBgActive, IM_COL32(0, 0, 0, 0));
  ImGui::PushStyleColor(ImGuiCol_Text, col::kText);
  ImGui::PushStyleColor(ImGuiCol_TextDisabled, style.hint);
  ImGui::PushStyleColor(ImGuiCol_TextSelectedBg, Fade(col::kAccent, 0.35f));
  ImGui::PushStyleColor(ImGuiCol_NavCursor, IM_COL32(0, 0, 0, 0));
  ImGui::SetCursorScreenPos(Snap(ImVec2(rect.Min.x + padding_x, rect.Min.y + (rect.GetHeight() - frame_height) * 0.5f)));
  ImGui::SetNextItemWidth(rect.GetWidth() - padding_x * 2.0f);
  char buffer[256];
  std::snprintf(buffer, sizeof(buffer), "%s", value->c_str());
  FieldLimit limit{max_chars};
  std::string hint_text(hint);
  bool changed = ImGui::InputTextWithHint(id, hint_text.c_str(), buffer, sizeof(buffer),
                                          ImGuiInputTextFlags_CallbackEdit, LimitField, &limit);
  // A focus asked for this field (RequestFocus, from a column's up and down): given as Item() does; the field is an
  // item of Dear ImGui's own, which that does not see.
  if (g_focus_request == item && (GImGui->ActiveId == 0 || GImGui->ActiveId == item)) {
    g_focus_request = 0;
    ImGui::SetFocusID(item, ImGui::GetCurrentWindow());
    if (g_focus_request_show) ImGui::SetNavCursorVisible(true);
    ImGui::ScrollToBringRectIntoView(ImGui::GetCurrentWindow(), rect);
  }
  bool focused = ImGui::IsItemFocused() && GImGui->NavCursorVisible;
  ImGui::PopStyleColor(7);
  ImGui::PopStyleVar();
  ImGui::PopFont();
  if (focused || active) {
    if (style.focused) {
      StrokeRect(rect, style.focused, style.radius, style.border);
    } else {
      FocusRow(rect, style.radius);
    }
  }
  if (changed) {
    *value = buffer;
  }
  return changed || typed;
}

void ReleasePictures() {
  Release(g_custom_bg);
  for (auto& [key, picture] : g_icons) {
    Release(picture);
  }
  g_icons.clear();
  for (auto& [key, picture] : g_svgs) {
    Release(picture);
  }
  g_svgs.clear();
  for (auto& [key, picture] : g_svg_icons) {
    Release(picture);
  }
  g_svg_icons.clear();
  ReleaseShadows();
  for (ArtCache& art : g_art) {
    Release(art.picture);
  }
}

// --- Items ---

ItemState Item(ImGuiID id, const ImRect& rect, bool enabled) {
  ItemState state;
  if (!enabled) {
    ImGui::ItemAdd(rect, 0);
    return state;
  }
  ImGuiContext& g = *GImGui;
  // A mouse-only item (NoNav) is no page's first control.
  if (g_capture_first && !g_first_item && !(g.CurrentItemFlags & ImGuiItemFlags_NoNav)) {
    g_first_item = id;
  }
  bool visible = ImGui::ItemAdd(rect, id);
  // The focus asked for this item: given now, with its window and its rectangle (ImGui moves the controller's focus
  // from that rectangle), and scrolled into view. Not while another item is held active (A still down on the tab or
  // the device that asked): ImGui would keep the focus there.
  if (g_focus_request == id && (g.ActiveId == 0 || g.ActiveId == id)) {
    g_focus_request = 0;
    ImGui::SetFocusID(id, ImGui::GetCurrentWindow());
    if (g_focus_request_show) {
      ImGui::SetNavCursorVisible(true);
    }
    ImGui::ScrollToBringRectIntoView(ImGui::GetCurrentWindow(), rect);
  }
  if (!visible) {
    return state;
  }
  state.pressed = ImGui::ButtonBehavior(rect, id, &state.hovered, &state.held);
  // Only A (or Enter, Space, the mouse) presses an item: ImGui's navigation also activates the item in focus with Y
  // (Triangle, its "input") and X (Square), which are the pages' own shortcuts (Y on Play opens Donate, not PLAY).
  if (state.pressed && (ImGui::IsKeyDown(ImGuiKey_GamepadFaceUp) || ImGui::IsKeyDown(ImGuiKey_GamepadFaceLeft)) &&
      !ImGui::IsKeyDown(ImGuiKey_GamepadFaceDown)) {
    state.pressed = false;
  }
  state.focused = g.NavId == id && g.NavCursorVisible && g.NavWindow &&
                  (g.NavWindow == ImGui::GetCurrentWindow() || g.NavWindow->RootWindow == ImGui::GetCurrentWindow()->RootWindow);
  if (state.hovered) {
    ImGui::SetMouseCursor(ImGuiMouseCursor_Hand);
  }
  return state;
}

ItemState Item(const char* id, const ImRect& rect, bool enabled) { return Item(ImGui::GetID(id), rect, enabled); }

bool AnyGamepadButtonDown() {
  for (int key = ImGuiKey_GamepadStart; key <= ImGuiKey_GamepadR3; ++key) {
    // Not the triggers: they press nothing here, and a guitar's tilt rests on one, past ImGui's threshold, which held
    // the controller locked for good after a button was assigned on it.
    if (key != ImGuiKey_GamepadL2 && key != ImGuiKey_GamepadR2 && ImGui::IsKeyDown(ImGuiKey(key))) {
      return true;
    }
  }
  return false;
}

void RequestFocus(ImGuiID id, bool show) {
  g_focus_request = id;
  g_focus_request_show = show;
  g_focus_request_frames = 0;
}

bool FocusRequested() { return g_focus_request != 0; }

ImGuiID PendingFocus() { return g_focus_request; }

bool PressedByNav() {
  return !ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !ImGui::IsMouseReleased(ImGuiMouseButton_Left);
}

void CaptureFirstItem() {
  // Dropped when its item has not shown for a few frames (not counting the frames A is held).
  if (g_focus_request && GImGui->ActiveId == 0 && ++g_focus_request_frames > 3) {
    g_focus_request = 0;
  }
  g_capture_first = true;
  g_first_item = 0;
}

ImGuiID CapturedFirstItem() {
  g_capture_first = false;
  return g_first_item;
}

// --- The focus frame and the motion ---

namespace {

// Where the focus outline goes this frame (the line's middle), reported by the item in focus.
struct FocusReport {
  bool valid = false;
  ImGuiID id = 0;
  ImRect rect;
  float rounding = 0.0f;
  ImVec4 clip;
  float thickness = 0.0f;  // pixels
  float gap = 0.0f;        // pixels of the window's color inside the line (FocusHalo)
};
FocusReport g_focus_now;

// What was drawn: the outline slides from there when another item takes the focus.
struct FocusDrawn {
  bool shown = false;
  ImGuiID id = 0;
  ImRect rect;
  float rounding = 0.0f;
  ImVec4 clip;
  double at = 0.0;
};
FocusDrawn g_focus_drawn;
// The slide: from where, since when.
bool g_sliding = false;
ImRect g_slide_from;
float g_slide_from_rounding = 0.0f;
ImVec4 g_slide_from_clip;
double g_slide_start = 0.0;
double g_fade_start = -1.0;

constexpr double kSlideSeconds = 0.12;
constexpr double kFadeSeconds = 0.16;

float EaseOut(float t) {
  t = std::clamp(t, 0.0f, 1.0f);
  float u = 1.0f - t;
  return 1.0f - u * u * u;
}

ImRect Lerp(const ImRect& a, const ImRect& b, float t) {
  return ImRect(ImVec2(a.Min.x + (b.Min.x - a.Min.x) * t, a.Min.y + (b.Min.y - a.Min.y) * t),
                ImVec2(a.Max.x + (b.Max.x - a.Max.x) * t, a.Max.y + (b.Max.y - a.Max.y) * t));
}

void ReportFocus(const ImRect& line, float rounding, float thickness, float gap = 0.0f) {
  ImDrawList* list = List();
  g_focus_now = {true, GImGui->NavId, line, rounding,
                 ImVec4(list->GetClipRectMin().x, list->GetClipRectMin().y, list->GetClipRectMax().x,
                        list->GetClipRectMax().y),
                 thickness, gap};
}

float FocusThickness() { return std::max(1.0f, Snap(Px(2.0f))); }

// A halo's line, its middle `line`: the dark gap inside it, then the light ring.
void PaintHalo(ImDrawList* list, const ImRect& line, float rounding, float thickness, float gap) {
  const float in = (thickness + gap) * 0.5f;
  list->AddRect(ImVec2(line.Min.x + in, line.Min.y + in), ImVec2(line.Max.x - in, line.Max.y - in), col::kBackground,
                std::max(0.0f, rounding - in), 0, gap + 1.0f);
  list->AddRect(line.Min, line.Max, Fade(col::kText, 0.9f), rounding, 0, thickness);
}

}  // namespace

bool MotionEnabled() {
  // Read again every second: the setting can change while the launcher runs.
  static BOOL enabled = TRUE;
  static double read_at = -10.0;
  double now = ImGui::GetTime();
  if (now - read_at > 1.0) {
    read_at = now;
    BOOL value = TRUE;
    enabled = SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &value, 0) ? value : TRUE;
  }
  return enabled != FALSE;
}

void FocusRing(const ImRect& rect, float rounding) {
  // "outline: 2px solid; outline-offset: 3px": the line's middle 4 dp out, its corners the item's plus that.
  float offset = Px(4.0f);
  ReportFocus(ImRect(ImVec2(rect.Min.x - offset, rect.Min.y - offset), ImVec2(rect.Max.x + offset, rect.Max.y + offset)),
              Radius(rounding) + offset, FocusThickness());
}

void FocusHalo(const ImRect& rect, float rounding, float gap, float width) {
  float thickness = std::max(1.0f, Px(width));
  float out = Px(gap) + thickness * 0.5f;
  float radius = std::min(Radius(rounding), std::min(rect.GetWidth(), rect.GetHeight()) * 0.5f);
  ReportFocus(ImRect(ImVec2(rect.Min.x - out, rect.Min.y - out), ImVec2(rect.Max.x + out, rect.Max.y + out)),
              radius + out, thickness, Px(gap));
}

void DrawHalo(const ImRect& rect, float rounding, float gap, float width) {
  float thickness = std::max(1.0f, Px(width));
  float out = Px(gap) + thickness * 0.5f;
  float radius = std::min(Radius(rounding), std::min(rect.GetWidth(), rect.GetHeight()) * 0.5f);
  PaintHalo(List(), ImRect(ImVec2(rect.Min.x - out, rect.Min.y - out), ImVec2(rect.Max.x + out, rect.Max.y + out)),
            radius + out, thickness, Px(gap));
}

namespace {
ImGuiID g_editing_row = 0;  // the row a controller is changing (RowEditing)
}  // namespace

bool RowEditing(ImGuiID id) {
  ImGuiContext& g = *GImGui;
  if (g_editing_row && g.NavId != g_editing_row) g_editing_row = 0;  // the focus left it (a click elsewhere)
  return id && g_editing_row == id;
}

void SetRowEditing(ImGuiID id) { g_editing_row = id; }

bool AnyRowEditing() { return RowEditing(g_editing_row); }

ImGuiID EditingRowId() { return g_editing_row; }

int EditingStep(ImGuiID id) {
  ImGuiContext& g = *GImGui;
  if (!RowEditing(id) || !g.NavMoveSubmitted) return 0;
  const int step = g.NavMoveDir == ImGuiDir_Left ? -1 : g.NavMoveDir == ImGuiDir_Right ? 1 : 0;
  ImGui::NavMoveRequestCancel();
  return step;
}

void FocusRow(const ImRect& rect, float rounding) {
  // "outline-offset: -2px" and a white fill at 6 %: the line inside the row's edge.
  FillRect(rect, Fade(col::kFocus, 0.06f), rounding);
  float inset = Px(1.0f);
  ReportFocus(ImRect(ImVec2(rect.Min.x + inset, rect.Min.y + inset), ImVec2(rect.Max.x - inset, rect.Max.y - inset)),
              std::max(0.0f, Radius(rounding) - inset), FocusThickness());
}

void DropFocus() { g_focus_now.valid = false; }

void DrawFocusFrame() {
  double now = ImGui::GetTime();
  if (!g_focus_now.valid) {
    g_focus_drawn.shown = false;
    g_sliding = false;
    return;
  }
  FocusReport target = g_focus_now;
  g_focus_now.valid = false;
  // Another item took the focus while the outline showed (a moment ago): it slides from where it was.
  if (g_focus_drawn.shown && target.id != g_focus_drawn.id && now - g_focus_drawn.at < 0.25 && MotionEnabled()) {
    g_sliding = true;
    g_slide_from = g_focus_drawn.rect;
    g_slide_from_rounding = g_focus_drawn.rounding;
    g_slide_from_clip = g_focus_drawn.clip;
    g_slide_start = now;
  }
  ImRect rect = target.rect;
  float rounding = target.rounding;
  ImVec4 clip = target.clip;
  if (g_sliding) {
    float t = float((now - g_slide_start) / kSlideSeconds);
    if (t >= 1.0f) {
      g_sliding = false;
    } else {
      float e = EaseOut(t);
      rect = Lerp(g_slide_from, target.rect, e);
      rounding = g_slide_from_rounding + (target.rounding - g_slide_from_rounding) * e;
      // Both places' clipping while it moves between them (the header and a list).
      clip = ImVec4(std::min(clip.x, g_slide_from_clip.x), std::min(clip.y, g_slide_from_clip.y),
                    std::max(clip.z, g_slide_from_clip.z), std::max(clip.w, g_slide_from_clip.w));
    }
  }
  ImDrawList* list = ImGui::GetForegroundDrawList();
  list->PushClipRect(ImVec2(clip.x, clip.y), ImVec2(clip.z, clip.w), false);
  if (target.gap > 0.0f) {
    PaintHalo(list, rect, rounding, target.thickness, target.gap);
  } else {
    list->AddRect(Snap(rect.Min), Snap(rect.Max), col::kFocus, rounding, 0, target.thickness);
  }
  list->PopClipRect();
  // Where it is now: another move during the slide starts from here.
  g_focus_drawn = {true, target.id, rect, rounding, clip, now};
}

void StartFade() {
  g_fade_start = MotionEnabled() ? ImGui::GetTime() : -1.0;
}

void DrawFade(const ImRect& rect, ImU32 color) {
  if (g_fade_start < 0.0) {
    return;
  }
  float t = float((ImGui::GetTime() - g_fade_start) / kFadeSeconds);
  if (t >= 1.0f) {
    g_fade_start = -1.0;
    return;
  }
  ImDrawList* list = ImGui::GetForegroundDrawList();
  list->PushClipRect(rect.Min, rect.Max, false);
  list->AddRectFilled(rect.Min, rect.Max, Fade(color, 1.0f - EaseOut(t)));
  list->PopClipRect();
}

bool Animating() { return g_sliding || g_fade_start >= 0.0; }

// --- Shapes ---

void FillRect(const ImRect& rect, ImU32 color, float rounding_dp, ImDrawFlags corners) {
  List()->AddRectFilled(Snap(rect.Min), Snap(rect.Max), color, Radius(rounding_dp), corners);
}

void StrokeRect(const ImRect& rect, ImU32 color, float rounding_dp, float thickness_dp) {
  // ImGui strokes on the rectangle's edge: inset by half the thickness, as a CSS border is drawn inside.
  float t = std::max(1.0f, Snap(Px(thickness_dp)));
  ImVec2 a = Snap(rect.Min);
  ImVec2 b = Snap(rect.Max);
  float h = t * 0.5f - 0.5f;
  List()->AddRect(ImVec2(a.x + h, a.y + h), ImVec2(b.x - h - 1.0f, b.y - h - 1.0f), color,
                  std::max(0.0f, Radius(rounding_dp) - h), 0, t);
}

void DashedRect(const ImRect& rect, ImU32 color, float rounding_dp, float dash_dp, float gap_dp, float thickness_dp) {
  ImDrawList* list = List();
  ImVec2 a = Snap(rect.Min);
  ImVec2 b = Snap(rect.Max);
  a.x += 0.5f;
  a.y += 0.5f;
  b.x -= 0.5f;
  b.y -= 0.5f;
  list->PathRect(a, b, Radius(rounding_dp));
  std::vector<ImVec2> points(list->_Path.begin(), list->_Path.end());
  list->PathClear();
  if (points.size() < 2) {
    return;
  }
  points.push_back(points.front());
  float dash = Px(dash_dp);
  float gap = Px(gap_dp);
  float period = dash + gap;
  float travelled = 0.0f;
  float thickness = std::max(1.0f, Snap(Px(thickness_dp)));
  for (size_t i = 0; i + 1 < points.size(); ++i) {
    ImVec2 p = points[i];
    ImVec2 q = points[i + 1];
    float length = std::sqrt((q.x - p.x) * (q.x - p.x) + (q.y - p.y) * (q.y - p.y));
    float t = 0.0f;
    while (t < length) {
      float phase = std::fmod(travelled + t, period);
      float run = phase < dash ? std::min(dash - phase, length - t) : std::min(period - phase, length - t);
      if (phase < dash) {
        ImVec2 from(p.x + (q.x - p.x) * t / length, p.y + (q.y - p.y) * t / length);
        ImVec2 to(p.x + (q.x - p.x) * (t + run) / length, p.y + (q.y - p.y) * (t + run) / length);
        list->AddLine(from, to, color, thickness);
      }
      t += std::max(run, 0.01f);
    }
    travelled += length;
  }
}

// --- The controller's buttons ---

namespace {

GlyphStyle g_glyph_style = GlyphStyle::kXbox;
const char* g_view_label = "View";

const char* GlyphText(PadButton button) {
  int i = int(button);
  switch (g_glyph_style) {
    case GlyphStyle::kKeyboard: {
      static constexpr const char* kKeys[] = {"Enter", "Esc", "F", "R", "Q", "E", "P", "Z", "C", "Enter"};
      return kKeys[i];
    }
    case GlyphStyle::kPlayStation: {
      static constexpr const char* kNames[] = {"", "", "", "", "L1", "R1", "", "L2", "R2", "Options"};
      return button == PadButton::kView ? g_view_label : kNames[i];
    }
    case GlyphStyle::kNintendo: {
      // By position: the bottom button is B on a Switch controller, the right one A.
      static constexpr const char* kNames[] = {"B", "A", "Y", "X", "L", "R", "â", "ZL", "ZR", "+"};
      return kNames[i];
    }
    case GlyphStyle::kXbox:
      break;
  }
  static constexpr const char* kNames[] = {"A", "B", "X", "Y", "LB", "RB", "", "LT", "RT", "Start"};
  return button == PadButton::kView ? g_view_label : kNames[i];
}

bool IsFaceButton(PadButton button) { return button <= PadButton::kY; }

Type GlyphType(float size) { return Type{Font::kBold, std::round(size * 0.46f)}; }

}  // namespace

void SetGlyphStyle(GlyphStyle style, const char* view) {
  g_glyph_style = style;
  g_view_label = view;
}

GlyphStyle CurrentGlyphStyle() { return g_glyph_style; }

const char* GlyphLabel(PadButton button) { return GlyphText(button); }

float GlyphWidth(PadButton button, float size) {
  if (IsFaceButton(button) && g_glyph_style != GlyphStyle::kKeyboard) {
    return Px(size);
  }
  return std::max(Px(size), MeasureText(GlyphType(size), GlyphText(button)).x + Px(size * 0.6f));
}

void DrawGlyph(PadButton button, ImVec2 pos, float size, bool on_accent) {
  ImRect r(pos, ImVec2(pos.x + GlyphWidth(button, size), pos.y + Px(size)));
  Type type = GlyphType(size);
  const char* text = GlyphText(button);
  auto label = [&](ImU32 color) {
    DrawLabel(type, ImVec2(r.GetCenter().x - MeasureText(type, text).x * 0.5f, r.Min.y), color, text, r.GetHeight());
  };
  if (g_glyph_style == GlyphStyle::kKeyboard) {
    // A key cap.
    FillRect(r, on_accent ? col::kGlyphOnAccent : Hex(0xFFFFFF, 31), size * 0.25f);
    StrokeRect(r, on_accent ? col::kGlyphOnAccent : Hex(0xFFFFFF, 77), size * 0.25f);
    label(on_accent ? col::kAccent : col::kText);
    return;
  }
  if (!IsFaceButton(button)) {
    // A bumper or View: a pill (launcher 3.18: on the chips' grey, written muted).
    FillRect(r, on_accent ? col::kGlyphOnAccent : col::kChip, size * 0.5f);
    label(on_accent ? col::kAccent : col::kTextMuted);
    return;
  }
  int i = int(button);
  ImVec2 center = r.GetCenter();
  float radius = r.GetHeight() * 0.5f;
  ImDrawList* draw = ImGui::GetWindowDrawList();
  // Launcher 3.18: every face button on a dark disc, its symbol or letter in its color (the mockup's quieter hints).
  const ImU32 disc = on_accent ? col::kGlyphOnAccent : col::kChip;
  if (g_glyph_style == GlyphStyle::kPlayStation) {
    static constexpr Icon kIcons[] = {Icon::kPsCross, Icon::kPsCircle, Icon::kPsSquare, Icon::kPsTriangle};
    static constexpr ImU32 kColors[] = {Hex(0x7CB2E8), Hex(0xF07B6B), Hex(0xE6A4D7), Hex(0x5BC489)};
    draw->AddCircleFilled(center, radius, disc, 32);
    float icon = size * 0.52f;
    DrawIcon(kIcons[i], ImVec2(center.x - Px(icon) * 0.5f, center.y - Px(icon) * 0.5f), icon, kColors[i],
             size >= 24.0f ? 2.4f : 2.8f);
    return;
  }
  if (g_glyph_style == GlyphStyle::kNintendo) {
    draw->AddCircleFilled(center, radius, disc, 32);
    label(on_accent ? col::kAccent : col::kText);
    return;
  }
  // An Xbox controller's: the letter in its button's color.
  const ImU32 colors[] = {col::kGlyphA, col::kGlyphB, col::kGlyphX, col::kGlyphY};
  draw->AddCircleFilled(center, radius, disc, 32);
  label(colors[i]);
}

bool ButtonPressed(PadButton button) {
  static constexpr ImGuiKey kPad[] = {ImGuiKey_GamepadFaceDown, ImGuiKey_GamepadFaceRight, ImGuiKey_GamepadFaceLeft,
                                      ImGuiKey_GamepadFaceUp,   ImGuiKey_GamepadL1,        ImGuiKey_GamepadR1,
                                      ImGuiKey_GamepadBack,     ImGuiKey_GamepadL2,        ImGuiKey_GamepadR2,
                                      ImGuiKey_GamepadStart};
  static constexpr ImGuiKey kKeys[] = {ImGuiKey_Enter, ImGuiKey_Escape, ImGuiKey_F, ImGuiKey_R, ImGuiKey_Q,
                                       ImGuiKey_E,     ImGuiKey_P,      ImGuiKey_Z, ImGuiKey_C,
                                       ImGuiKey_Enter};
  int i = int(button);
  if (ImGui::IsKeyPressed(kPad[i], false)) {
    return true;
  }
  if (ImGui::GetIO().WantTextInput && button != PadButton::kB) {
    return false;
  }
  return ImGui::IsKeyPressed(kKeys[i], false);
}

// --- Widgets ---

namespace {

struct ButtonColors {
  ImU32 background;
  ImU32 border;  // 0: none
  ImU32 text;
  ImU32 icon;
};

ButtonColors ColorsOf(ButtonKind kind) {
  switch (kind) {
    case ButtonKind::kPrimary:
      return {col::kAccent, 0, col::kOnAccent, col::kOnAccent};
    case ButtonKind::kGhost:
      return {0, col::kOutline, col::kTextSoft, col::kTextMuted};
    case ButtonKind::kDanger:
      return {0, Fade(col::kError, 0.55f), col::kError, col::kError};
    case ButtonKind::kDonate:
      // Launcher 3.18: an outline in the donate color and its heart, the label as a ghost button's.
      return {0, Fade(col::kDonate, 0.5f), col::kTextSoft, col::kDonate};
    case ButtonKind::kDisabled:
      return {col::kChip, 0, col::kTextDim, col::kTextDim};
  }
  return {};
}

}  // namespace

float ButtonWidth(const ButtonSpec& spec, std::string_view label) {
  float width = Px(spec.padding) * 2.0f + MeasureText(spec.type, label).x;
  if (spec.icon != Icon::kNone) {
    width += Px(spec.icon_size) + (label.empty() ? 0.0f : Px(spec.gap));
  }
  return width;
}

bool Button(const char* id, ImVec2 pos, const ButtonSpec& spec, std::string_view label, bool enabled, float width) {
  if (width <= 0.0f) {
    width = ButtonWidth(spec, label);
  }
  ImRect rect(pos, ImVec2(pos.x + width, pos.y + Px(spec.height)));
  ItemState state = Item(id, rect, enabled && spec.kind != ButtonKind::kDisabled);
  ButtonColors c = ColorsOf(enabled ? spec.kind : ButtonKind::kDisabled);
  if (state.hovered) {
    c = {Brighten(c.background), c.border ? Brighten(c.border) : 0, Brighten(c.text), Brighten(c.icon)};
  }
  if (c.background) {
    FillRect(rect, c.background, spec.radius);
  }
  if (c.border) {
    StrokeRect(rect, c.border, spec.radius);
  }
  float content = MeasureText(spec.type, label).x;
  if (spec.icon != Icon::kNone) {
    content += Px(spec.icon_size) + (label.empty() ? 0.0f : Px(spec.gap));
  }
  float x = rect.Min.x + (width - content) * 0.5f;
  float icon_y = rect.Min.y + (rect.GetHeight() - Px(spec.icon_size)) * 0.5f;
  if (spec.icon != Icon::kNone && !spec.icon_after) {
    DrawIcon(spec.icon, ImVec2(x, icon_y), spec.icon_size, c.icon, spec.icon_stroke, spec.icon_filled);
    x += Px(spec.icon_size) + Px(spec.gap);
  }
  DrawLabel(spec.type, ImVec2(x, rect.Min.y), c.text, label, rect.GetHeight());
  if (spec.icon != Icon::kNone && spec.icon_after) {
    x += MeasureText(spec.type, label).x + Px(spec.gap);
    DrawIcon(spec.icon, ImVec2(x, icon_y), spec.icon_size, c.icon, spec.icon_stroke, spec.icon_filled);
  }
  if (state.focused) {
    FocusRing(rect, spec.radius);
  }
  return state.pressed;
}

void DrawToggle(ImVec2 pos, bool value, bool enabled, bool mixed, bool hovered) {
  // The mockup's ".sw": 52 x 30, a 1 dp border; off a grey track and a dim knob at the left, on the accent with a dark
  // knob at the right; mixed a muted knob in the middle; disabled the card's color and a darker knob.
  ImRect rect(pos, ImVec2(pos.x + Px(52.0f), pos.y + Px(30.0f)));
  bool on = value && !mixed && enabled;
  ImU32 track = !enabled ? col::kCard : on ? col::kAccent : col::kChip;
  ImU32 border = !enabled ? col::kHairline : on ? col::kAccent : col::kOutline;
  ImU32 knob = !enabled ? Hex(0x3A3A41) : on ? col::kOnAccent : mixed ? col::kTextMuted : col::kTextDim;
  if (hovered && enabled) {
    track = Brighten(track);
  }
  // GXNova: mixed is the accent dimmed with a light knob in the middle holding a dash.
  if (mixed && enabled) {
    track = Fade(col::kAccent, hovered ? 0.55f : 0.45f);
    border = Fade(col::kAccent, 0.6f);
  }
  FillRect(rect, track, 15.0f);
  StrokeRect(rect, border, 15.0f);
  float knob_x = mixed && enabled ? rect.Min.x + Px(16.0f) : on ? rect.Min.x + Px(27.0f) : rect.Min.x + Px(5.0f);
  if (mixed && enabled) knob = Hex(0xF2EEE6);
  FillRect(ImRect(ImVec2(knob_x, rect.Min.y + Px(5.0f)), ImVec2(knob_x + Px(20.0f), rect.Min.y + Px(25.0f))), knob, 10.0f);
  if (mixed && enabled) {
    FillRect(ImRect(ImVec2(knob_x + Px(5.0f), rect.Min.y + Px(14.0f)), ImVec2(knob_x + Px(15.0f), rect.Min.y + Px(16.0f))),
             Fade(col::kAccent, 0.9f), 1.0f);
  }
}

bool ArrowButton(const char* id, ImVec2 pos, bool left, bool active) {
  ImRect rect(pos, ImVec2(pos.x + Px(28.0f), pos.y + Px(28.0f)));
  ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
  ItemState state = Item(id, rect);
  ImGui::PopItemFlag();
  if (state.hovered) FillRect(rect, Fade(col::kFocus, 0.08f), 14.0f);
  // While the row is changing (A), the arrows in the accent: left and right step it.
  DrawIcon(left ? Icon::kChevronLeft : Icon::kChevronRight, ImVec2(pos.x + Px(2.0f), pos.y + Px(2.0f)), 24.0f,
           active ? col::kAccent : state.hovered ? col::kText : col::kTextSoft, active ? 2.4f : 1.9f);
  return state.pressed;
}

bool Toggle(const char* id, ImVec2 pos, bool* value, bool enabled, bool mixed, bool navigable) {
  ImRect rect(pos, ImVec2(pos.x + Px(52.0f), pos.y + Px(30.0f)));
  if (!navigable) ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
  ItemState state = Item(id, rect, enabled);
  if (!navigable) ImGui::PopItemFlag();
  if (state.pressed) {
    *value = mixed ? true : !*value;
  }
  DrawToggle(pos, *value, enabled, mixed && !state.pressed, state.hovered);
  if (state.focused) {
    FocusRing(rect, 15.0f);
  }
  return state.pressed;
}

float ChipWidth(std::string_view text) {
  constexpr Type kChipText{Font::kSemiBold, 12};
  return MeasureText(kChipText, text).x + Px(20.0f);
}

void DrawChip(ImVec2 pos, std::string_view text, bool warning) {
  // The mockup's ".chip-s": 24 dp high, 10 dp of padding, round ends, on the chips' grey.
  constexpr Type kChipText{Font::kSemiBold, 12};
  ImRect r(ImVec2(pos.x, pos.y - Px(12.0f)), ImVec2(pos.x + ChipWidth(text), pos.y + Px(12.0f)));
  FillRect(r, col::kChip, 12.0f);
  DrawLabel(kChipText, ImVec2(r.Min.x + Px(10.0f), r.Min.y), warning ? col::kGlyphY : col::kTextMuted, text,
            r.GetHeight());
}

bool Link(const char* id, ImVec2 pos, std::string_view label, float size) {
  Type type{Font::kSemiBold, size};
  ImVec2 text = MeasureText(type, label);
  float arrow = size * 0.95f;
  ImRect rect(pos, ImVec2(pos.x + text.x + Px(4.0f) + Px(arrow), pos.y + text.y));
  ItemState state = Item(id, rect, true);
  // Launcher 3.18: links written soft, not in the accent (the accent is for the main action).
  ImU32 color = state.hovered ? col::kText : col::kTextSoft;
  DrawLabel(type, pos, color, label);
  DrawIcon(Icon::kArrowRight, ImVec2(pos.x + text.x + Px(4.0f), pos.y + (text.y - Px(arrow)) * 0.5f + Px(0.5f)),
           arrow, color, 2.2f);
  if (state.focused) {
    // A link has no box of its own: the ring a little away from its words.
    ImRect ring = rect;
    ring.Expand(ImVec2(Px(6.0f), Px(4.0f)));
    FocusRing(ring, 8.0f);
  }
  return state.pressed;
}

void Progress(const ImRect& rect, float fraction, ImU32 track, ImU32 fill) {
  float radius = rect.GetHeight() * 0.5f / Scale();
  FillRect(rect, track, radius);
  fraction = std::clamp(fraction, 0.0f, 1.0f);
  if (fraction > 0.0f) {
    // overflow: hidden with a rounded track: the fill's left corners are rounded, its right edge straight.
    ImRect bar(rect.Min, ImVec2(rect.Min.x + rect.GetWidth() * fraction, rect.Max.y));
    FillRect(bar, fill, radius, fraction >= 0.999f ? 0 : ImDrawFlags_RoundCornersLeft);
  }
}

void BeginScroll(const char* id, const ImRect& rect) {
  ImGui::SetCursorScreenPos(rect.Min);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
  ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
  // Launcher 3.18: a slim bar (the mockup's 4 dp thumb on a faint track), wider under the mouse's reach.
  ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, Px(8.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarRounding, Px(4.0f));
  ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarPadding, Px(2.0f));
  ImGui::PushStyleColor(ImGuiCol_ScrollbarBg, ImGui::ColorConvertU32ToFloat4(Fade(col::kHairline, 0.6f)));
  ImGui::PushStyleColor(ImGuiCol_ScrollbarGrab, ImGui::ColorConvertU32ToFloat4(Fade(col::kTextDim, 0.7f)));
  ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabHovered, ImGui::ColorConvertU32ToFloat4(col::kTextMuted));
  ImGui::PushStyleColor(ImGuiCol_ScrollbarGrabActive, ImGui::ColorConvertU32ToFloat4(col::kTextSoft));
  ImGui::BeginChild(id, rect.GetSize(), ImGuiChildFlags_NavFlattened, ImGuiWindowFlags_NoBackground);
}

void EndScroll() {
  ImGui::EndChild();
  ImGui::PopStyleColor(4);
  ImGui::PopStyleVar(5);
}

}  // namespace ui
