// GXNova's screens' pieces (board.h).

#include "ui/board.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <string>
#include <tuple>
#include <vector>

#include "ui/gfx.h"

namespace ui {
namespace {

ImDrawList* List() { return ImGui::GetWindowDrawList(); }

// The shadows drawn, by their size, corners and blur in pixels.
std::map<std::tuple<int, int, int, int>, ImTextureID> g_shadows;

// A rounded rectangle blurred (a Gaussian of `sigma` pixels) as a small picture, one texel for each `step` pixels,
// with three sigmas of room around it.
ImTextureID MakeShadow(float width, float height, float radius, float sigma, float step, float room) {
  const int w = std::max(4, int(std::ceil((width + room * 2.0f) / step)));
  const int h = std::max(4, int(std::ceil((height + room * 2.0f) / step)));
  std::vector<float> mask(size_t(w) * size_t(h));
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      // The distance to the rectangle's edge, at the texel's middle.
      const float px = std::abs((float(x) + 0.5f) * step - room - width * 0.5f) - (width * 0.5f - radius);
      const float py = std::abs((float(y) + 0.5f) * step - room - height * 0.5f) - (height * 0.5f - radius);
      const float out = std::hypot(std::max(px, 0.0f), std::max(py, 0.0f)) + std::min(std::max(px, py), 0.0f) - radius;
      mask[size_t(y) * size_t(w) + size_t(x)] = std::clamp(0.5f - out / step, 0.0f, 1.0f);
    }
  }
  const float s = sigma / step;
  const int reach = std::max(1, int(std::ceil(s * 3.0f)));
  std::vector<float> kernel(size_t(reach) + 1);
  float sum = 0.0f;
  for (int i = 0; i <= reach; ++i) {
    kernel[size_t(i)] = std::exp(-0.5f * float(i * i) / (s * s));
    sum += kernel[size_t(i)] * (i ? 2.0f : 1.0f);
  }
  for (float& k : kernel) k /= sum;
  auto blur = [&](bool rows) {
    std::vector<float> out(mask.size());
    for (int y = 0; y < h; ++y) {
      for (int x = 0; x < w; ++x) {
        float value = 0.0f;
        for (int i = -reach; i <= reach; ++i) {
          const int sx = rows ? x + i : x;
          const int sy = rows ? y : y + i;
          if (sx >= 0 && sy >= 0 && sx < w && sy < h) {
            value += mask[size_t(sy) * size_t(w) + size_t(sx)] * kernel[size_t(std::abs(i))];
          }
        }
        out[size_t(y) * size_t(w) + size_t(x)] = value;
      }
    }
    mask = std::move(out);
  };
  blur(true);
  blur(false);
  std::vector<uint8_t> pixels(mask.size() * 4, 255);
  for (size_t i = 0; i < mask.size(); ++i) {
    pixels[i * 4 + 3] = uint8_t(std::clamp(mask[i], 0.0f, 1.0f) * 255.0f + 0.5f);
  }
  return gfx::CreateTexture(pixels.data(), w, h);
}

struct KeyLooks {
  float disc;    // a face button's disc
  float letter;  // its letter
  float border;
  float box_font;  // a bumper's or a key's
  float box_pad_x, box_pad_y, box_radius;
};

KeyLooks LooksOf(KeyStyle style) {
  if (style == KeyStyle::kHint) return {36, 14, 2, 12, 7, 4, 7};
  if (style == KeyStyle::kBumper) return {36, 14, 2, 13, 9, 5, 8};
  return {44, 16, 2, 14, 11, 8, 9};
}

bool IsDisc(PadButton button) {
  return button <= PadButton::kY && CurrentGlyphStyle() != GlyphStyle::kKeyboard;
}

ImU32 KeyColor(PadButton button) {
  if (CurrentGlyphStyle() == GlyphStyle::kPlayStation) {
    constexpr ImU32 kColors[] = {Hex(0x7CB2E8), Hex(0xF07B6B), Hex(0xE6A4D7), Hex(0x5BC489)};
    return kColors[int(button)];
  }
  if (CurrentGlyphStyle() == GlyphStyle::kNintendo) return ink::kWhite;
  constexpr ImU32 kColors[] = {ink::kGreen, ink::kRed, ink::kBlue, ink::kYellow};
  return kColors[int(button)];
}

}  // namespace

Board::Board(ImVec2 size) : before_(Scale()) {
  const float scale = std::min(size.y / 1080.0f, size.x / 1920.0f);
  // In steps of 1/120: fonts and icons are drawn again only when it changes.
  SetScale(std::clamp(std::round(scale * 120.0f) / 120.0f, 0.4f, 4.0f));
}

Board::~Board() { SetScale(before_); }

ImRect BoardWindow(ImVec2 size) {
  const ImVec2 origin = ImGui::GetMainViewport()->Pos;
  return ImRect(origin, ImVec2(origin.x + size.x, origin.y + size.y));
}

void DrawShadow(const ImRect& rect, float rounding_dp, float dy_dp, float blur_dp, ImU32 color) {
  const float width = rect.GetWidth();
  const float height = rect.GetHeight();
  const float sigma = Px(blur_dp) * 0.5f;
  if (width <= 0.0f || height <= 0.0f || sigma <= 0.0f) return;
  const float radius = std::min(Radius(rounding_dp), std::min(width, height) * 0.5f);
  const float step = std::max(1.0f, sigma / 4.0f);
  const float room = sigma * 3.0f;
  auto key = std::make_tuple(int(width + 0.5f), int(height + 0.5f), int(radius + 0.5f), int(sigma * 10.0f));
  auto it = g_shadows.find(key);
  if (it == g_shadows.end()) {
    if (g_shadows.size() > 24) ReleaseShadows();
    it = g_shadows.emplace(key, MakeShadow(width, height, radius, sigma, step, room)).first;
  }
  if (it->second == ImTextureID_Invalid) return;
  // The picture's own size (whole texels), from the rectangle's corner less the room.
  const float w = std::max(4.0f, std::ceil((width + room * 2.0f) / step)) * step;
  const float h = std::max(4.0f, std::ceil((height + room * 2.0f) / step)) * step;
  const ImVec2 at(rect.Min.x - room, rect.Min.y - room + Px(dy_dp));
  List()->AddImage(it->second, at, ImVec2(at.x + w, at.y + h), ImVec2(0, 0), ImVec2(1, 1), color);
}

void ReleaseShadows() {
  for (auto& [key, texture] : g_shadows) gfx::DestroyTexture(texture);
  g_shadows.clear();
}

void FillGradient(const ImRect& rect, ImU32 from, ImU32 to, bool vertical) {
  if (vertical) {
    List()->AddRectFilledMultiColor(rect.Min, rect.Max, from, from, to, to);
  } else {
    List()->AddRectFilledMultiColor(rect.Min, rect.Max, from, to, to, from);
  }
}

float KeyWidth(PadButton button, KeyStyle style) {
  const KeyLooks looks = LooksOf(style);
  if (IsDisc(button)) return Px(looks.disc);
  const float box = MeasureText(Type{Font::kMonoBold, looks.box_font}, GlyphLabel(button)).x + Px(looks.box_pad_x * 2.0f + 3.0f);
  return std::max(box, style == KeyStyle::kHint || style == KeyStyle::kBumper ? Px(30.0f) : Px(looks.disc));
}

void DrawKey(PadButton button, float x, float center_y, KeyStyle style) {
  const KeyLooks looks = LooksOf(style);
  const bool on_accent = style == KeyStyle::kOnAccent;
  const ImU32 outline = Hex(0xF2EEE6, 128);
  if (IsDisc(button)) {
    const float r = Px(looks.disc) * 0.5f;
    const ImVec2 center(x + r, center_y);
    if (on_accent) {
      List()->AddCircleFilled(center, r, col::kOnAccent, 48);
    } else {
      List()->AddCircle(center, r - Px(looks.border) * 0.5f, outline, 48, Px(looks.border));
    }
    const ImU32 color = KeyColor(button);
    if (CurrentGlyphStyle() == GlyphStyle::kPlayStation) {
      constexpr Icon kIcons[] = {Icon::kPsCross, Icon::kPsCircle, Icon::kPsSquare, Icon::kPsTriangle};
      const float icon = looks.disc * 0.5f;
      DrawIcon(kIcons[int(button)], ImVec2(center.x - Px(icon) * 0.5f, center.y - Px(icon) * 0.5f), icon, color, 2.8f);
      return;
    }
    const Type type{Font::kUiExtraBold, looks.letter};
    const ImVec2 size = MeasureText(type, GlyphLabel(button));
    DrawLabel(type, ImVec2(center.x - size.x * 0.5f, center_y - size.y * 0.5f), color, GlyphLabel(button));
    return;
  }
  const Type type{Font::kMonoBold, looks.box_font};
  const ImVec2 text = MeasureText(type, GlyphLabel(button));
  const float width = KeyWidth(button, style);
  const float half = text.y * 0.5f + Px(looks.box_pad_y + 1.5f);
  ImRect box(ImVec2(x, center_y - half), ImVec2(x + width, center_y + half));
  if (on_accent) {
    FillRect(box, col::kOnAccent, looks.box_radius);
  } else {
    StrokeRect(box, Hex(0xF2EEE6, 102), looks.box_radius, 1.5f);
  }
  DrawLabel(type, ImVec2(x + (width - text.x) * 0.5f, center_y - text.y * 0.5f), on_accent ? col::kAccent : ink::kSoft,
            GlyphLabel(button));
}

float PillWidth(const PillSpec& spec, std::string_view label) {
  const Type type{spec.primary ? Font::kUiExtraBold : Font::kUiBold, spec.font};
  const KeyStyle style = spec.primary ? KeyStyle::kOnAccent : KeyStyle::kButton;
  const float text = MeasureText(type, label).x;
  if (spec.has_key) return Px(12.0f) + KeyWidth(spec.key, style) + Px(14.0f) + text + Px(spec.primary ? 32.0f : 30.0f);
  if (spec.icon != Icon::kNone) return Px(26.0f) + Px(spec.font + 3.0f) + Px(12.0f) + text + Px(30.0f);
  return Px(30.0f) + text + Px(30.0f);
}

ItemState PillButton(const char* id, ImVec2 pos, const PillSpec& spec, std::string_view label, bool enabled) {
  const ImRect r(pos, ImVec2(pos.x + PillWidth(spec, label), pos.y + Px(spec.height)));
  ItemState state = Item(id, r, enabled);
  const Type type{spec.primary ? Font::kUiExtraBold : Font::kUiBold, spec.font};
  const KeyStyle style = spec.primary ? KeyStyle::kOnAccent : KeyStyle::kButton;
  const float alpha = enabled ? 1.0f : 0.45f;
  if (spec.primary) {
    DrawShadow(r, kPill, 14.0f, 40.0f, Fade(col::kAccent, 0.4f * alpha));
    FillRect(r, Fade(state.hovered ? Brighten(col::kAccent) : col::kAccent, alpha), kPill);
  } else {
    FillRect(r, state.hovered ? Hex(0xFFFFFF, 26) : col::kGlassDark, kPill);
    StrokeRect(r, Hex(0xFFFFFF, state.hovered ? 115 : 64), kPill, 2.0f);
  }
  const ImU32 text = spec.primary ? col::kOnAccent : Fade(col::kText, alpha);
  float x = r.Min.x;
  if (spec.has_key) {
    x += Px(12.0f);
    DrawKey(spec.key, x, r.GetCenter().y, style);
    x += KeyWidth(spec.key, style) + Px(14.0f);
  } else if (spec.icon != Icon::kNone) {
    x += Px(26.0f);
    const float icon = spec.font + 3.0f;
    DrawIcon(spec.icon, ImVec2(x, r.GetCenter().y - Px(icon) * 0.5f), icon, text, 2.0f);
    x += Px(icon) + Px(12.0f);
  } else {
    x += Px(30.0f);
  }
  DrawLabel(type, ImVec2(x, r.Min.y), text, label, r.GetHeight());
  if (state.focused) {
    FocusHalo(r, kPill, 4.0f, 3.0f);
  } else if (spec.halo) {
    DrawHalo(r, kPill, 4.0f, 3.0f);
  }
  return state;
}

}  // namespace ui
