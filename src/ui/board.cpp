// GXNova's screens' pieces (board.h).

#include "ui/board.h"

#include <algorithm>
#include <cctype>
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

KeyLooks LooksOf(KeyStyle style, float disc) {
  KeyLooks looks = style == KeyStyle::kHint     ? KeyLooks{36, 14, 2, 12, 7, 4, 7}
                   : style == KeyStyle::kBumper ? KeyLooks{36, 14, 2, 13, 9, 5, 8}
                                                : KeyLooks{44, 16, 2, 14, 11, 8, 9};
  if (disc > 0.0f && disc != looks.disc) {
    looks.disc = disc;
    looks.letter = disc >= 40.0f ? 15.0f : 14.0f;
    if (style != KeyStyle::kHint) {
      looks.box_font = 13.0f;
      looks.box_pad_x = 9.0f;
      looks.box_pad_y = 6.0f;
    }
  }
  return looks;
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

void LabelMid(const Type& type, float x, float center_y, ImU32 color, std::string_view text) {
  DrawLabel(type, ImVec2(x, center_y - LineHeight(type) * 0.5f), color, text);
}

void LabelCenter(const Type& type, float center_x, float y, ImU32 color, std::string_view text) {
  DrawLabel(type, ImVec2(center_x - MeasureText(type, text).x * 0.5f, y), color, text);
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

float KeyWidth(PadButton button, KeyStyle style, float disc) {
  const KeyLooks looks = LooksOf(style, disc);
  if (IsDisc(button)) return Px(looks.disc);
  const float box = MeasureText(Type{Font::kMonoBold, looks.box_font}, GlyphLabel(button)).x + Px(looks.box_pad_x * 2.0f + 3.0f);
  return std::max(box, style == KeyStyle::kHint || style == KeyStyle::kBumper ? Px(30.0f) : Px(looks.disc));
}

void DrawKey(PadButton button, float x, float center_y, KeyStyle style, float disc) {
  const KeyLooks looks = LooksOf(style, disc);
  const bool on_accent = style == KeyStyle::kOnAccent;
  const bool off = style == KeyStyle::kOff;
  if (IsDisc(button)) {
    const float r = Px(looks.disc) * 0.5f;
    const ImVec2 center(x + r, center_y);
    if (on_accent || off) {
      List()->AddCircleFilled(center, r, on_accent ? col::kOnAccent : Hex(0xFFFFFF, 15), 48);
    } else {
      List()->AddCircle(center, r - Px(looks.border) * 0.5f, Hex(0xF2EEE6, 128), 48, Px(looks.border));
    }
    const ImU32 color = off ? ink::kWarmOff : KeyColor(button);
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
  const float width = KeyWidth(button, style, disc);
  const float half = text.y * 0.5f + Px(looks.box_pad_y + 1.5f);
  ImRect box(ImVec2(x, center_y - half), ImVec2(x + width, center_y + half));
  if (on_accent || off) {
    FillRect(box, on_accent ? col::kOnAccent : Hex(0xFFFFFF, 15), looks.box_radius);
  } else {
    StrokeRect(box, Hex(0xF2EEE6, 102), looks.box_radius, 1.5f);
  }
  DrawLabel(type, ImVec2(x + (width - text.x) * 0.5f, center_y - text.y * 0.5f),
            on_accent ? col::kAccent : off ? ink::kWarmOff : ink::kSoft, GlyphLabel(button));
}

float ArrowsWidth() { return Px(36.0f); }

void DrawArrows(float x, float center_y) {
  ImRect box(ImVec2(x, center_y - Px(16.0f)), ImVec2(x + ArrowsWidth(), center_y + Px(16.0f)));
  StrokeRect(box, Hex(0xF2EEE6, 128), 8.0f, 2.0f);
  DrawIcon(Icon::kChevronLeft, ImVec2(box.GetCenter().x - Px(13.0f), center_y - Px(7.0f)), 14.0f, ink::kSoft, 2.6f);
  DrawIcon(Icon::kChevronRight, ImVec2(box.GetCenter().x - Px(1.0f), center_y - Px(7.0f)), 14.0f, ink::kSoft, 2.6f);
}

void DrawUpDown(float x, float center_y) {
  ImRect box(ImVec2(x, center_y - Px(16.0f)), ImVec2(x + Px(32.0f), center_y + Px(16.0f)));
  StrokeRect(box, Hex(0xF2EEE6, 128), 8.0f, 2.0f);
  DrawIcon(Icon::kChevronUp, ImVec2(box.GetCenter().x - Px(6.5f), center_y - Px(11.0f)), 13.0f, ink::kSoft, 2.6f);
  DrawIcon(Icon::kChevronDown, ImVec2(box.GetCenter().x - Px(6.5f), center_y - Px(2.0f)), 13.0f, ink::kSoft, 2.6f);
}

void DrawPanel(const ImRect& rect, float rounding_dp) {
  FillRect(rect, col::kGlassPanel, rounding_dp);
  StrokeRect(rect, Hex(0xFFFFFF, 23), rounding_dp);
}

void DrawChoice(const ImRect& rect, float rounding_dp, float border_dp, bool on, bool hovered) {
  if (on) {
    FillRect(rect, col::kGlassDark, rounding_dp);
    FillRect(rect, Fade(col::kAccent, 0.12f), rounding_dp);
    StrokeRect(rect, col::kAccent, rounding_dp, border_dp);
    return;
  }
  FillRect(rect, col::kGlassPanel, rounding_dp);
  if (hovered) FillRect(rect, Hex(0xFFFFFF, 10), rounding_dp);
  StrokeRect(rect, Hex(0xFFFFFF, hovered ? 51 : 18), rounding_dp, border_dp);
}

PillSpec SoftPill(PadButton key) {
  PillSpec spec;
  spec.look = PillLook::kSoft;
  spec.height = 52.0f;
  spec.font = 17.0f;
  spec.disc = 36.0f;
  spec.gap = 10.0f;
  spec.pad = 22.0f;
  spec.has_key = true;
  spec.key = key;
  return spec;
}

PillSpec MainPill(PadButton key, float height, float font) {
  PillSpec spec = SoftPill(key);
  spec.look = PillLook::kPrimary;
  spec.height = height;
  spec.font = font;
  spec.disc = height >= 58.0f ? 40.0f : height >= 56.0f ? 38.0f : 36.0f;
  spec.pad = height >= 58.0f ? 26.0f : height >= 56.0f ? 24.0f : 22.0f;
  return spec;
}

namespace {

Type PillType(const PillSpec& spec) {
  return Type{spec.look == PillLook::kOutline || spec.look == PillLook::kSoft ? Font::kUiBold : Font::kUiExtraBold, spec.font};
}

// The label's left edge from the pill's.
float PillTextLeft(const PillSpec& spec) {
  if (spec.has_key) {
    return Px((spec.height - spec.disc) * 0.5f) + KeyWidth(spec.key, KeyStyle::kButton, spec.disc) + Px(spec.gap);
  }
  if (spec.icon != Icon::kNone) return Px(std::min(spec.pad, 26.0f)) + Px(spec.font + 2.0f) + Px(std::min(spec.gap, 12.0f));
  return Px(spec.pad);
}

}  // namespace

float PillWidth(const PillSpec& spec, std::string_view label) {
  return PillTextLeft(spec) + MeasureText(PillType(spec), label).x + Px(spec.pad);
}

ItemState PillButton(const char* id, ImVec2 pos, const PillSpec& spec, std::string_view label, bool enabled) {
  if (spec.look == PillLook::kDashed) enabled = false;
  const ImRect r(pos, ImVec2(pos.x + PillWidth(spec, label), pos.y + Px(spec.height)));
  ItemState state = Item(id, r, enabled);
  ImU32 text = col::kText;
  KeyStyle key = KeyStyle::kButton;
  switch (spec.look) {
    case PillLook::kPrimary:
      if (enabled) {
        if (spec.glow) DrawShadow(r, kPill, 14.0f, 40.0f, Fade(col::kAccent, 0.4f));
        FillRect(r, state.hovered ? Brighten(col::kAccent) : col::kAccent, kPill);
        text = col::kOnAccent;
        key = KeyStyle::kOnAccent;
      } else {
        FillRect(r, Hex(0xFFFFFF, 20), kPill);
        text = ink::kWarmOff;
        key = KeyStyle::kOff;
      }
      break;
    case PillLook::kOutline:
      FillRect(r, state.hovered ? Hex(0xFFFFFF, 26) : col::kGlassDark, kPill);
      StrokeRect(r, Hex(0xFFFFFF, state.hovered ? 115 : 64), kPill, 2.0f);
      break;
    case PillLook::kSoft:
      FillRect(r, Hex(0xFFFFFF, state.hovered ? 31 : 10), kPill);
      StrokeRect(r, Hex(0xFFFFFF, state.hovered ? 102 : 51), kPill);
      break;
    case PillLook::kDanger:
      if (state.hovered) FillRect(r, Fade(ink::kRed, 0.12f), kPill);
      StrokeRect(r, Fade(ink::kRed, 0.6f), kPill, 2.0f);
      text = ink::kRed;
      break;
    case PillLook::kDangerSolid:
      FillRect(r, state.hovered ? Brighten(Hex(0xD9473F)) : Hex(0xD9473F), kPill);
      text = Hex(0xFFFFFF);
      break;
    case PillLook::kDashed:
      DashedRect(r, Hex(0xFFFFFF, 46), spec.height * 0.5f, 6.0f, 4.0f);
      text = ink::kWarmOff;
      break;
  }
  if (!enabled && spec.look != PillLook::kPrimary && spec.look != PillLook::kDashed) {
    text = ink::kWarmOff;
    key = KeyStyle::kOff;
  }
  const float cy = r.GetCenter().y;
  if (spec.has_key) {
    DrawKey(spec.key, r.Min.x + Px((spec.height - spec.disc) * 0.5f), cy, key, spec.disc);
  } else if (spec.icon != Icon::kNone) {
    const float icon = spec.font + 2.0f;
    DrawIcon(spec.icon, ImVec2(r.Min.x + Px(std::min(spec.pad, 26.0f)), cy - Px(icon) * 0.5f), icon, text, 2.0f);
  }
  DrawLabel(PillType(spec), ImVec2(r.Min.x + PillTextLeft(spec), r.Min.y), text, label, r.GetHeight());
  const float ring = spec.height >= 60.0f ? 4.0f : 3.0f;
  if (state.focused) {
    FocusHalo(r, kPill, ring, 3.0f);
  } else if (spec.halo && enabled) {
    DrawHalo(r, kPill, ring, 3.0f);
  }
  return state;
}

float TextTabsHeight(float size) { return Px(18.0f) + LineHeight(Type{Font::kUiBold, size}); }

int TextTabs(const char* id, ImVec2 pos, float size, std::span<const Tab> tabs, int selected, float* end) {
  const Type on_type{Font::kUiExtraBold, size};
  const Type off_type{Font::kUiSemiBold, size};
  const Type count_type{Font::kUiSemiBold, 16};
  const float height = TextTabsHeight(size);
  const float text_h = LineHeight(on_type);
  int pressed = -1;
  float x = pos.x;
  ImGui::PushID(id);
  for (size_t i = 0; i < tabs.size(); ++i) {
    const bool on = int(i) == selected;
    const Type& type = on ? on_type : off_type;
    float width = MeasureText(type, tabs[i].label).x;
    const float label_width = width;
    if (!tabs[i].count.empty()) width += Px(8.0f) + MeasureText(count_type, tabs[i].count).x;
    ImRect r(ImVec2(x, pos.y), ImVec2(x + width, pos.y + height));
    ImGui::PushID(int(i));
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    ItemState state = Item("##tab", r);
    ImGui::PopItemFlag();
    ImGui::PopID();
    DrawLabel(type, ImVec2(x, pos.y + Px(6.0f)), on ? col::kText : state.hovered ? ink::kWarm : ink::kWarmNote, tabs[i].label);
    if (!tabs[i].count.empty()) {
      DrawLabel(count_type, ImVec2(x + label_width + Px(8.0f), pos.y + Px(7.0f)), ink::kWarmNote, tabs[i].count, text_h);
    }
    if (on) FillRect(ImRect(ImVec2(r.Min.x, r.Max.y - Px(4.0f)), r.Max), col::kAccent, 2.0f);
    if (state.pressed) pressed = int(i);
    x += width + Px(30.0f);
  }
  ImGui::PopID();
  if (end) *end = x - Px(30.0f);
  return pressed;
}

bool BoardField(const char* id, const ImRect& rect, std::string* value, size_t max_chars, std::string_view hint) {
  FieldLook look;
  look.type = Type{Font::kUiSemiBold, 20};
  look.radius = 14.0f;
  look.padding = 20.0f;
  look.border = 2.0f;
  look.fill = Hex(0xFFFFFF, 13);
  look.line = Hex(0xFFFFFF, 36);
  look.hovered = Hex(0xFFFFFF, 64);
  look.focused = col::kAccent;
  look.hint = ink::kWarmOff;
  return TextField(id, rect, value, max_chars, hint, &look);
}

float PanelNote(const ImRect& area, float y, Icon icon, ImU32 icon_color, ImU32 fill, ImU32 text_color,
                std::string_view text, bool draw) {
  constexpr Type kText{Font::kUiRegular, 17};
  const float text_x = area.Min.x + Px(18.0f) + Px(20.0f) + Px(12.0f);
  const float width = area.Max.x - Px(18.0f) - text_x;
  const float text_h = DrawParagraph(kText, ImVec2(0, 0), width, 1.4f, 0, text, false);
  const float h = text_h + Px(32.0f);
  if (draw) {
    FillRect(ImRect(ImVec2(area.Min.x, y), ImVec2(area.Max.x, y + h)), fill, 14.0f);
    DrawIcon(icon, ImVec2(area.Min.x + Px(18.0f), y + Px(16.0f) + Px(2.0f)), 20.0f, icon_color, 2.0f);
    DrawParagraph(kText, ImVec2(text_x, y + Px(16.0f)), width, 1.4f, text_color, text);
  }
  return h;
}

float PanelFact(const ImRect& area, float y, std::string_view name, std::string_view value, bool path) {
  constexpr Type kName{Font::kUiRegular, 18};
  constexpr Type kValue{Font::kUiBold, 18};
  constexpr Type kPath{Font::kMonoMedium, 15};
  const float h = Px(48.0f);
  const float cy = y + h * 0.5f;
  LabelMid(kName, area.Min.x, cy, ink::kWarmQuiet, name);
  const float room = area.GetWidth() - MeasureText(kName, name).x - Px(24.0f);
  std::string shown(value);
  const Type& type = path ? kPath : kValue;
  if (path) {
    // The path's end: "…\DLC\Packs\pack02".
    // The ellipsis is put in front of what is left, so each turn first sets it aside and then drops one
    // character of the path itself (dropping the ellipsis and putting it back never ended).
    constexpr char kEllipsis[] = "\xE2\x80\xA6";
    std::string rest(value);
    bool cut_any = false;
    while (!rest.empty() && MeasureText(type, cut_any ? kEllipsis + rest : rest).x > room) {
      size_t cut = 1;
      while (cut < rest.size() && (uint8_t(rest[cut]) & 0xC0) == 0x80) ++cut;
      rest.erase(0, cut);
      cut_any = true;
    }
    shown = cut_any ? kEllipsis + rest : rest;
  } else {
    shown = Ellipsize(type, shown, room);
  }
  LabelMid(type, area.Max.x - MeasureText(type, shown).x, cy, ink::kWhite, shown);
  FillRect(ImRect(ImVec2(area.Min.x, y + h - Snap(Px(1.0f))), ImVec2(area.Max.x, y + h)), Hex(0xFFFFFF, 20));
  return h;
}

GameBadgeLook GameBadgeOf(uint32_t title_id, std::string_view name) {
  switch (title_id) {
    case 0x41560883: return {"WOR", Hex(0xF26A2E), Hex(0x1A0E08)};
    case 0x41560840: return {"GH5", Hex(0x4F8FF0), Hex(0x0A1424)};
    case 0x4156085C: return {"BH", Hex(0xE3559C), Hex(0x24081A)};
    case 0x41560830: return {"MET", Hex(0xC9CDD2), Hex(0x15181C)};
    case 0x4156083D: return {"VH", Hex(0xF4C842), Hex(0x231A04)};
    case 0x415607F7: return {"GH3", Hex(0xE04A3A), Hex(0x240A08)};
    case 0x415608A8: return {"SH", Hex(0x55C08A), Hex(0x08201A)};
    default: break;
  }
  std::string letters;
  bool word = true;
  for (char c : name) {
    if (word && std::isalnum(uint8_t(c)) && letters.size() < 3) letters += char(std::toupper(uint8_t(c)));
    word = c == ' ' || c == ':' || c == '-';
  }
  if (letters.empty()) letters = "?";
  return {letters, Hex(0x8F96A0), Hex(0x14171B)};
}

void DrawGameBadge(const ImRect& rect, const GameBadgeLook& look, float rounding_dp) {
  FillRect(rect, look.fill, rounding_dp);
  const float size = std::clamp(rect.GetHeight() * 0.36f / Px(1.0f), 11.0f, 30.0f);
  const Type type{Font::kTitle, look.letters.size() > 2 ? size * 0.74f : size, -0.01f};
  const float w = MeasureText(type, look.letters).x;
  LabelMid(type, rect.GetCenter().x - w * 0.5f, rect.GetCenter().y, look.text, look.letters);
}

float OutlineChip(const Type& type, float x, float center_y, std::string_view text, ImU32 border, ImU32 color,
                  ImU32 fill, float pad_dp) {
  const float w = MeasureText(type, text).x + Px(pad_dp * 2.0f);
  const float h = LineHeight(type) + Px(8.0f);
  const ImRect r(ImVec2(x, center_y - h * 0.5f), ImVec2(x + w, center_y + h * 0.5f));
  if (fill) FillRect(r, fill, 5.0f);
  if (border) StrokeRect(r, border, 5.0f);
  LabelMid(type, x + Px(pad_dp), center_y, color, text);
  return w;
}

}  // namespace ui
