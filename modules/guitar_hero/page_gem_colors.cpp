// Customize > Highway > Note colors (game::HighwayScene's colors_cvar): the profiles of the notes' colours over the rows
// and the panel, as the gallery, with the highway drawn in the colours of the one in focus. The list: the game's own, the
// player's (gem_profiles.h) and the sets of the disc; A uses one, X edits it (a copy of one that is not the player's), Y
// duplicates it, the View button deletes it. The editor: what has a colour at the left, the part's hue, saturation and
// brightness under the highway; LB / RB the part, X the game's colour, the View button its code, Y saves the profile: it
// asks its name (with a controller, on the on-screen keyboard), and the profile saved is the one in use. Until then the
// changes are a draft's, and leaving with some asks first. Both have a button back to Highway's rows at their top.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <format>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include <imgui_internal.h>

#include "board_widgets.h"
#include "game.h"
#include "guitar_hero.h"
#include "highway.h"
#include "ui/backdrop.h"
#include "ui/board.h"

namespace launcher {

using namespace ui;
using gem_colors::Color;
using gem_colors::Profile;

namespace {

// --- What has a colour ---

enum Entry : int { kLaneEntries = gem_colors::kLanes, kStarEdge = kLaneEntries, kStarPower, kFlame, kFlamePower, kSparks, kEntries };
// A lane's parts; the others have one.
enum Part : int { kNote, kRim, kButton, kButtonLit, kParts };
int PartsOf(int entry) { return entry < kLaneEntries ? kParts : 1; }

// The preview's stretch of the loop that shows an entry (highway_render.h, kSceneLoop): from, and how long.
constexpr std::array<double, 2> kStretch[kEntries] = {{0, 8},  {0, 8},  {0, 8},  {0, 8}, {0, 8}, {5, 3},
                                                      {7.5, 4}, {12, 4}, {0, 4}, {12, 4}, {0, 4}};

Color ColorOf(const Profile& p, int entry, int part) {
  if (entry < kLaneEntries) {
    const gem_colors::LaneChoice& lane = p.lanes[size_t(entry)];
    if (part == kNote) return lane.gem;
    if (part == kRim) return lane.rim;
    const gem_colors::Colors c = gem_colors::Resolve(p);
    return part == kButton ? c.button[size_t(entry)] : c.lit[size_t(entry)];
  }
  switch (entry) {
    case kStarEdge: return p.star;
    case kStarPower: return p.star_power;
    case kFlame: return p.flame;
    case kFlamePower: return p.flame_star_power;
    default: return p.sparks;
  }
}

void SetColor(Profile& p, int entry, int part, const Color& c) {
  if (entry < kLaneEntries) {
    gem_colors::LaneChoice& lane = p.lanes[size_t(entry)];
    if (part == kNote) {
      lane.gem = c;
    } else if (part == kRim) {
      lane.rim = c;
    } else {
      // A button with a colour of its own; lit, twice as bright until it has another.
      if (lane.follows) {
        lane.button = ColorOf(p, entry, kButton);
        lane.lit = gem_colors::Times(lane.button, 2.0f);
        lane.follows = false;
      }
      if (part == kButtonLit) {
        lane.lit = c;
      } else {
        if (gem_colors::Same(lane.lit, gem_colors::Times(lane.button, 2.0f))) lane.lit = gem_colors::Times(c, 2.0f);
        lane.button = c;
      }
    }
    return;
  }
  Color* colors[] = {&p.star, &p.star_power, &p.flame, &p.flame_star_power, &p.sparks};
  *colors[entry - kStarEdge] = c;
}

// The game's colour again; a button's, its note's.
void ResetColor(Profile& p, int entry, int part) {
  static const Profile game;
  if (entry < kLaneEntries && part >= kButton) {
    p.lanes[size_t(entry)].follows = true;
    return;
  }
  SetColor(p, entry, part, ColorOf(game, entry, part));
}

bool IsGameColor(const Profile& p, int entry, int part) {
  static const Profile game;
  if (entry < kLaneEntries && part >= kButton) return p.lanes[size_t(entry)].follows;
  return gem_colors::Same(ColorOf(p, entry, part), ColorOf(game, entry, part));
}

// --- Hue (0-1), saturation (0-1) and brightness (its largest component, above 1 a glow) ---

struct Hsv {
  float h = 0, s = 0, v = 0;
};
Hsv ToHsv(const Color& c, float hue_of_grey) {
  Hsv out;
  out.v = std::max({c.r, c.g, c.b});
  const float least = std::min({c.r, c.g, c.b}), span = out.v - least;
  out.s = out.v > 0.0f ? span / out.v : 0.0f;
  out.h = hue_of_grey;
  if (span > 0.0001f) {
    const float h = out.v == c.r ? (c.g - c.b) / span : out.v == c.g ? 2.0f + (c.b - c.r) / span : 4.0f + (c.r - c.g) / span;
    out.h = h / 6.0f - std::floor(h / 6.0f);
  }
  return out;
}
Color FromHsv(const Hsv& c, float alpha) {
  float r, g, b;
  ImGui::ColorConvertHSVtoRGB(c.h, c.s, 1.0f, r, g, b);
  return {r * c.v, g * c.v, b * c.v, alpha};
}

// As the screen shows it.
ImU32 OnScreen(const Color& c) {
  const auto byte = [](float v) { return int(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f)); };
  return IM_COL32(byte(c.r), byte(c.g), byte(c.b), 255);
}

// How far above what a code can say.
float Glow(const Color& c) { return std::max({1.0f, c.r, c.g, c.b}); }

// Without its glow, so that the code and the hue say the same.
Color WithoutGlow(const Color& c) { return gem_colors::WithAlpha(gem_colors::Times(c, 1.0f / Glow(c)), 1.0f); }

std::string HexOf(const Color& c) {
  const ImU32 shown = OnScreen(WithoutGlow(c));
  return std::format("#{:02X}{:02X}{:02X}", shown & 0xFF, shown >> 8 & 0xFF, shown >> 16 & 0xFF);
}

std::optional<Color> FromHex(std::string_view text) {
  while (!text.empty() && (text.front() == ' ' || text.front() == '#')) text.remove_prefix(1);
  while (!text.empty() && text.back() == ' ') text.remove_suffix(1);
  if (text.size() != 6) return std::nullopt;
  uint32_t v = 0;
  for (const char ch : text) {
    const int digit = ch >= '0' && ch <= '9' ? ch - '0' : ch >= 'a' && ch <= 'f' ? ch - 'a' + 10 : ch >= 'A' && ch <= 'F' ? ch - 'A' + 10 : -1;
    if (digit < 0) return std::nullopt;
    v = v << 4 | uint32_t(digit);
  }
  return Color{float(v >> 16) / 255.0f, float(v >> 8 & 0xFF) / 255.0f, float(v & 0xFF) / 255.0f, 1.0f};
}

// --- Pieces ---

// A colour as a gem: its rim around it.
void Swatch(ImVec2 center, float radius, const Color& inside, const Color& rim) {
  ImDrawList* draw = ImGui::GetWindowDrawList();
  draw->AddCircleFilled(center, radius, OnScreen(rim), 32);
  draw->AddCircleFilled(center, radius * 0.74f, OnScreen(inside), 32);
  draw->AddCircle(center, radius, Hex(0x000000, 120), 32, Px(1.0f));
}

// The step the controller or the keyboard's arrows ask of a focused slider: held, larger ones.
int SliderStep(ImGuiID id) {
  static double since = 0.0;
  static double last = 0.0;
  ImGuiContext& g = *GImGui;
  if (g.NavId != id || !g.NavMoveSubmitted || (g.NavMoveDir != ImGuiDir_Left && g.NavMoveDir != ImGuiDir_Right)) return 0;
  const int way = g.NavMoveDir == ImGuiDir_Left ? -1 : 1;
  ImGui::NavMoveRequestCancel();
  const double now = ImGui::GetTime();
  if (now - last > 0.3) since = now;
  last = now;
  return way * (now - since > 1.6 ? 5 : now - since > 0.7 ? 2 : 1);
}

struct SliderResult {
  bool focused = false;
  bool changed = false;
};
// A slider: its name, its track (a strip of `colors`) and its value. `value` 0-1; the controller's step `step`.
SliderResult Slider(const char* id, const ImRect& r, std::string_view name, std::span<const ImU32> colors, float* value,
                    float step, bool wraps, const std::string& shown, ImU32 knob, bool take_focus) {
  constexpr Type kName{Font::kUiSemiBold, 17};
  constexpr Type kValue{Font::kMonoBold, 15};
  SliderResult out;
  const float cy = r.GetCenter().y;
  const ImRect track(ImVec2(r.Min.x + Px(150.0f), cy - Px(9.0f)), ImVec2(r.Max.x - Px(94.0f), cy + Px(9.0f)));
  const ImGuiID item = ImGui::GetID(id);
  if (take_focus) RequestFocus(item);
  const ItemState state = Item(item, r);
  out.focused = state.focused;
  float v = *value;
  const ImGuiIO& io = ImGui::GetIO();
  if (state.held && ImGui::IsMouseDown(ImGuiMouseButton_Left) && io.MouseClickedPos[0].x > track.Min.x - Px(14.0f) &&
      io.MouseClickedPos[0].x < track.Max.x + Px(14.0f)) {
    v = std::clamp((io.MousePos.x - track.Min.x) / track.GetWidth(), 0.0f, wraps ? 0.9999f : 1.0f);
  }
  if (const int steps = SliderStep(item)) {
    // On the step's own grid, so that the way back passes the same colours.
    v = (std::round(v / step) + float(steps)) * step;
    v = wraps ? v - std::floor(v) : std::clamp(v, 0.0f, 1.0f);
  }
  out.changed = std::abs(v - *value) > 0.00001f;
  *value = v;
  board_widgets::RowLook(r, state.focused, state.hovered);
  LabelMid(kName, r.Min.x + Px(16.0f), cy, col::kText, Ellipsize(kName, name, Px(126.0f)));
  const size_t parts = colors.size() - 1;
  for (size_t i = 0; i < parts; ++i) {
    const float x0 = track.Min.x + track.GetWidth() * float(i) / float(parts);
    const float x1 = track.Min.x + track.GetWidth() * float(i + 1) / float(parts);
    FillGradient(ImRect(ImVec2(x0, track.Min.y), ImVec2(x1, track.Max.y)), colors[i], colors[i + 1], false);
  }
  StrokeRect(track, Hex(0x000000, 130), 0.0f);
  const ImVec2 at(track.Min.x + track.GetWidth() * std::clamp(v, 0.0f, 1.0f), cy);
  ImDrawList* draw = ImGui::GetWindowDrawList();
  draw->AddCircleFilled(at, Px(14.0f), Hex(0x000000, 110), 32);
  draw->AddCircleFilled(at, Px(12.5f), IM_COL32_WHITE, 32);
  draw->AddCircleFilled(at, Px(9.5f), knob, 32);
  LabelMid(kValue, r.Max.x - Px(16.0f) - MeasureText(kValue, shown).x, cy, ink::kWarm, shown);
  return out;
}

// A key and its word, a click too: whether it was asked for, by its button (`listen`) or the mouse.
bool KeyWord(const char* id, PadButton key, float x, float cy, std::string_view label, bool enabled, bool listen) {
  constexpr Type kKey{Font::kUiSemiBold, 18};
  const float disc = 30.0f, key_w = KeyWidth(key, KeyStyle::kHint, disc);
  const float w = key_w + Px(12.0f) + MeasureText(kKey, label).x;
  const ImRect hit(ImVec2(x - Px(4.0f), cy - Px(19.0f)), ImVec2(x + w + Px(6.0f), cy + Px(19.0f)));
  ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
  const ItemState state = Item(id, hit, enabled);
  ImGui::PopItemFlag();
  if (state.hovered) FillRect(hit, Hex(0xFFFFFF, 10), 10.0f);
  DrawKey(key, x, cy, enabled ? KeyStyle::kHint : KeyStyle::kOff, disc);
  LabelMid(kKey, x + key_w + Px(12.0f), cy, enabled ? col::kText : ink::kWarmOff, label);
  return enabled && (state.pressed || (listen && ButtonPressed(key)));
}

void Chip(float right, float cy, std::string_view text) {
  constexpr Type kChip{Font::kMonoBold, 11, 0.12f};
  const std::string upper = Upper(text);
  const float w = MeasureText(kChip, upper).x + Px(16.0f), h = LineHeight(kChip) + Px(8.0f);
  FillRect(ImRect(ImVec2(right - w, cy - h * 0.5f), ImVec2(right, cy + h * 0.5f)), col::kAccent, 6.0f);
  LabelMid(kChip, right - w + Px(8.0f), cy, col::kOnAccent, upper);
}

}  // namespace

// --- The module's ---

GemProfiles& GuitarHero::Gems() {
  if (!gem_profiles_) gem_profiles_ = std::make_unique<GemProfiles>();
  if (gems_frame_ == ImGui::GetFrameCount()) return *gem_profiles_;  // looked at once a frame
  gems_frame_ = ImGui::GetFrameCount();
  const std::filesystem::path files = GameFilesFolder(exe_dir_);
  gem_profiles_->Update(GameUserDataFolder(exe_dir_) / gem_colors::kFolder,
                        files.empty() || !game::kHighwayScene.scripts ? std::filesystem::path() : files / game::kHighwayScene.scripts);
  return *gem_profiles_;
}

std::string GuitarHero::GemColorsName(std::string_view value) {
  if (const gem_colors::PresetSet* set = gem_colors::FindPreset(value)) {
    return gt().gc_preset[size_t(set - std::begin(gem_colors::kPresets))];
  }
  const GemProfiles::Entry* e = value.empty() ? nullptr : Gems().Find(value);
  return e ? e->profile.name : std::string(gt().highway_original);
}

void GuitarHero::OpenGemColors() {
  gems_ = GemColorsState{};
  gems_.open = true;
  gems_.focus = Gems().Find(own_.gem_colors) ? own_.gem_colors : std::string();
}

void GuitarHero::UseGemColors(const std::string& value) {
  if (own_.gem_colors == value) return;
  own_.gem_colors = value;
  Changed();
}

void GuitarHero::EditGemColors(const std::string& value) {
  GemProfiles& profiles = Gems();
  const GemProfiles::Entry* e = profiles.Find(value);
  if (!e) return;
  gems_.draft = e->profile;
  gems_.is_new = e->kind != GemProfiles::Kind::kOwn;
  if (gems_.is_new) {
    // The game's and the disc's stay as they are: a copy, once it is saved.
    gems_.draft.name = profiles.FreeName(value.empty() ? std::string(gt().gc_default_name) : GemColorsName(value));
  }
  gems_.focus = value;
  gems_.changed = false;
  gems_.editing = true;
  gems_.entry = gems_.part = 0;
  gems_.hue_of = -1;
  gems_.refocus = true;
  gems_.error.clear();
}

void GuitarHero::CloseGemColors() {
  gems_ = GemColorsState{};
  if (settings_row_focus_) RequestFocus(settings_row_focus_, gamepad_used_ || SDL_HasGamepad());
}

void GuitarHero::LeaveGemColorsEditor(bool to_rows) {
  const auto leave = [this, to_rows] {
    if (to_rows) {
      CloseGemColors();
      return;
    }
    gems_.editing = false;
    gems_.changed = false;
    gems_.refocus = true;
    gems_.error.clear();
  };
  if (!gems_.changed) {
    leave();
    return;
  }
  char text[256];
  std::snprintf(text, sizeof(text), gt().gc_leave_text, gems_.draft.name.c_str());
  AskConfirm(gt().gc_leave_title, text, gt().gc_leave, leave);
  app_.confirm_.cancel_label = gt().gc_stay;
}

void GuitarHero::SaveGemColors() {
  OpenTextSheet(gt().gc_title, gt().gc_save, gt().gc_save_text, gems_.draft.name, gt().gc_default_name, gem_colors::kNameLength,
                [this](const std::string& text) -> std::string {
                  const size_t from = text.find_first_not_of(' ');
                  if (from == std::string::npos) return gt().gc_name_error;
                  Profile profile = gems_.draft;
                  profile.name = text.substr(from, text.find_last_not_of(' ') - from + 1);
                  const GemProfiles::Entry* mine = gems_.is_new ? nullptr : Gems().Find(gems_.focus);
                  if (Gems().NameTaken(profile.name, mine ? mine->value : std::string())) return gt().gc_name_used;
                  const std::string value = mine ? Gems().Save(gems_.focus, profile) : Gems().Add(profile);
                  if (value.empty()) return gt().gc_save_error;
                  UseGemColors(value);  // made to be played with
                  CloseGemColors();
                  return {};
                });
}

void GuitarHero::GemColorsBoard(const ImRect& area) {
  constexpr const char* kPopup = "##gem_colors";
  // Under a sheet or a question of the launcher's, whose window closes this one: drawn as it was, and opened again
  // after it.
  if (app_.text_sheet_.open || app_.confirm_.open) {
    gems_.opened = false;
    gems_.refocus = true;
    ImGui::SetCursorScreenPos(area.Min);
    ImGui::BeginChild("##gem_colors_under", area.GetSize(), ImGuiChildFlags_None,
                      ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoInputs);
    GemColorsWindow(area, false);
    ImGui::EndChild();
    return;
  }
  if (!gems_.opened) ImGui::OpenPopup(kPopup);
  ImGui::SetNextWindowPos(area.Min);
  ImGui::SetNextWindowSize(area.GetSize());
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 0.0f);
  ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, IM_COL32(0, 0, 0, 0));
  // A modal: B goes back a step here, where it would close a popup.
  if (ImGui::BeginPopupModal(kPopup, nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                                  ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground)) {
    const bool first = !gems_.opened;
    gems_.opened = true;
    if (first) gems_.refocus = true;
    bool close = GemColorsWindow(area, !first);
    // A click outside it, as the gallery's.
    if (!first && ImGui::IsMouseClicked(ImGuiMouseButton_Left) && !area.Contains(ImGui::GetMousePos())) close = true;
    if (close && gems_.editing) {
      LeaveGemColorsEditor(true);
    } else if (close) {
      CloseGemColors();
    }
    if (!gems_.open) ImGui::CloseCurrentPopup();
    ImGui::EndPopup();
  }
  ImGui::PopStyleColor();
  ImGui::PopStyleVar(4);
}

bool GuitarHero::GemColorsWindow(const ImRect& area, bool input) {
  // The profile being edited gone from the folder: what is on screen becomes a new one.
  if (gems_.editing && !gems_.is_new && !Gems().Find(gems_.focus)) {
    gems_.is_new = gems_.changed = true;
    gems_.focus.clear();
  }
  constexpr Type kKicker{Font::kMonoBold, 13, 0.16f};
  constexpr Type kTitle{Font::kTitle, 44, -0.02f};
  bool to_rows = false;
  const float list_right = area.Min.x + std::min(Px(600.0f), area.GetWidth() * 0.42f);
  // The way back to the rows, from the list and from the editor, and where this is.
  {
    PillSpec spec = SoftPill(PadButton::kB);
    spec.has_key = false;
    spec.icon = Icon::kChevronLeft;
    spec.height = 36.0f;
    spec.font = 16.0f;
    spec.gap = 8.0f;
    spec.pad = 18.0f;
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    if (PillButton("##gem_rows", area.Min, spec, gt().gc_to_rows).pressed) to_rows = true;
    ImGui::PopItemFlag();
    if (gems_.editing) {
      LabelMid(kKicker, area.Min.x + PillWidth(spec, gt().gc_to_rows) + Px(16.0f), area.Min.y + Px(18.0f), col::kAccent,
               Upper(gt().gc_kicker_edit));
    }
  }
  const std::string title = gems_.editing ? gems_.draft.name : std::string(gt().gc_title);
  DrawLabel(kTitle, ImVec2(area.Min.x, area.Min.y + Px(46.0f)), col::kText, Ellipsize(kTitle, title, list_right - area.Min.x),
            Px(44.0f * 1.1f));
  const ImRect list(ImVec2(area.Min.x, area.Min.y + Px(110.0f)), ImVec2(list_right, area.Max.y - Px(40.0f)));
  const ImRect panel(ImVec2(list_right + Px(30.0f), area.Min.y), area.Max);
  ui::DrawPanel(panel, 24.0f);
  const ImRect inner(ImVec2(panel.Min.x + Px(24.0f), panel.Min.y + Px(24.0f)), ImVec2(panel.Max.x - Px(24.0f), panel.Max.y - Px(20.0f)));
  constexpr Type kFoot{Font::kUiRegular, 16};
  float foot_x = area.Min.x + Px(6.0f);
  const float foot_y = area.Max.y - Px(20.0f);
  const bool unsaved = gems_.error.empty() && gems_.editing && gems_.changed;
  if (unsaved) {
    ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(foot_x + Px(5.0f), foot_y), Px(5.0f), col::kAccent, 24);
    foot_x += Px(20.0f);
  }
  LabelMid(kFoot, foot_x, foot_y, !gems_.error.empty() ? ink::kRed : unsaved ? col::kText : ink::kWarmNote,
           Ellipsize(kFoot, !gems_.error.empty() ? gems_.error : std::string(unsaved ? gt().gc_unsaved : gt().gc_foot), list_right - foot_x));
  const bool close = gems_.editing ? GemColorsEditor(list, inner, input) : GemColorsList(list, inner, input);
  return close || (to_rows && input);
}

void GuitarHero::GemColorsPreview(const ImRect& rect, const gem_colors::Colors& colors, int entry) {
  FillRect(rect, Hex(0x140E0C), 14.0f);
  if (highway_game_->Failed() || GameFilesFolder(exe_dir_).empty()) {
    DrawParagraph(Type{Font::kUiRegular, 18}, ImVec2(rect.Min.x + Px(20.0f), rect.GetCenter().y - Px(12.0f)),
                  rect.GetWidth() - Px(40.0f), 1.4f, ink::kWarmQuiet, gt().preview_no_game);
    return;
  }
  const std::string picture = ShownHighwayPicture();
  const highway::Texture* texture = picture.empty() ? nullptr : highway_pictures_->Large(picture);
  double time = ImGui::GetTime();
  if (entry >= 0) time = kStretch[entry][0] + std::fmod(time, kStretch[entry][1]);
  highway::Look look = HighwayLook(texture ? std::string_view(picture) : std::string_view());
  look.scale = 1.0;  // the notes large, however small the player's highway is
  look.close = true;
  DrawHighway(rect, texture, look, colors, time, 14.0f);
}

bool GuitarHero::GemColorsList(const ImRect& list, const ImRect& inner, bool input) {
  GemProfiles& profiles = Gems();
  bool close = false;
  std::string use, edit;
  bool any_use = false, any_edit = false;

  // --- The rows: the game's, the player's, a new one, the disc's.
  BeginScroll("##gem_profiles", list);
  {
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float left = origin.x + Px(4.0f), right = list.Max.x - Px(14.0f);
    float y = origin.y + Px(4.0f);
    constexpr float kRow = 72.0f, kGap = 8.0f;
    constexpr Type kName{Font::kUiSemiBold, 20};
    constexpr Type kSub{Font::kUiRegular, 15};
    constexpr Type kGroup{Font::kMono, 12, 0.16f};
    const auto group = [&](const char* text) {
      y += Px(14.0f);
      DrawLabel(kGroup, ImVec2(left + Px(6.0f), y), ink::kWarmNote, Upper(text));
      y += LineHeight(kGroup) + Px(10.0f);
    };
    const auto new_row = [&] {
      const ImRect r(ImVec2(left, y), ImVec2(right, y + Px(kRow)));
      const ItemState state = Item("##new_profile", r);
      if (!state.focused) DashedRect(r, col::kDashed, 14.0f);
      board_widgets::RowLook(r, state.focused, state.hovered);
      DrawIcon(Icon::kPlus, ImVec2(r.Min.x + Px(20.0f), r.GetCenter().y - Px(11.0f)), 22.0f, col::kAccent, 2.0f);
      DrawLabel(kName, ImVec2(r.Min.x + Px(58.0f), r.Min.y + Px(11.0f)), col::kText, gt().gc_new);
      DrawLabel(kSub, ImVec2(r.Min.x + Px(58.0f), r.Min.y + Px(39.0f)), ink::kWarmQuiet,
                Ellipsize(kSub, gt().gc_new_sub, r.GetWidth() - Px(74.0f)));
      if (state.pressed) any_edit = true, edit.clear();
      y += Px(kRow + kGap);
    };
    const std::vector<GemProfiles::Entry> entries = profiles.List();
    GemProfiles::Kind before = GemProfiles::Kind::kGame;
    bool new_drawn = false;
    for (size_t i = 0; i < entries.size(); ++i) {
      const GemProfiles::Entry& e = entries[i];
      if (e.kind == GemProfiles::Kind::kOwn && before != e.kind) group(gt().gc_group_own);
      if (e.kind == GemProfiles::Kind::kPreset && !new_drawn) {
        new_row();
        new_drawn = true;
        group(gt().gc_group_disc);
      }
      before = e.kind;
      const ImRect r(ImVec2(left, y), ImVec2(right, y + Px(kRow)));
      ImGui::PushID(e.value.c_str());
      const ImGuiID id = ImGui::GetID("##profile");
      if (gems_.refocus && e.value == gems_.focus && input) {
        RequestFocus(id, gamepad_used_ || SDL_HasGamepad());
        gems_.refocus = false;
      }
      const ItemState state = Item(id, r);
      ImGui::PopID();
      const bool shown = e.value == gems_.focus;
      // Not the first row's, which a window that opens is given until the chosen one has it.
      if ((state.focused && !gems_.refocus && !FocusRequested()) || state.pressed) gems_.focus = e.value;
      board_widgets::RowLook(r, e.value == gems_.focus, state.hovered, false, state.focused);
      const bool in_use = e.value == own_.gem_colors;
      const std::string name = GemColorsName(e.value);
      const float text_w = r.GetWidth() - Px(238.0f);
      DrawLabel(kName, ImVec2(r.Min.x + Px(18.0f), r.Min.y + Px(11.0f)), col::kText, Ellipsize(kName, name, text_w));
      const char* sub = e.kind == GemProfiles::Kind::kGame ? gt().gc_kind_game
                        : e.kind == GemProfiles::Kind::kOwn ? gt().gc_kind_own
                                                            : gt().gc_kind_disc;
      DrawLabel(kSub, ImVec2(r.Min.x + Px(18.0f), r.Min.y + Px(39.0f)), in_use ? col::kAccent : ink::kWarmQuiet,
                Ellipsize(kSub, in_use ? gt().gx_in_use : sub, text_w));
      for (size_t lane = 0; lane < gem_colors::kLanes; ++lane) {
        Swatch(ImVec2(r.Max.x - Px(28.0f) - Px(33.0f) * float(gem_colors::kLanes - 1 - lane), r.GetCenter().y), Px(14.0f),
               e.profile.lanes[lane].gem, e.profile.lanes[lane].rim);
      }
      // A uses it; a click shows it, and another uses it.
      if (state.pressed && (PressedByNav() || shown)) any_use = true, use = e.value;
      y += Px(kRow + kGap);
    }
    if (!new_drawn) new_row();
    if (profiles.ReadingSets()) {
      DrawLabel(kSub, ImVec2(left + Px(6.0f), y + Px(6.0f)), ink::kWarmNote, gt().gc_reading);
      y += Px(34.0f);
    }
    ImGui::SetCursorScreenPos(origin);
    ImGui::Dummy(ImVec2(right - origin.x, y - origin.y + Px(10.0f)));
    FadeScrollEnd(list, list);
  }
  EndScroll();

  // --- The panel: the highway with the one in focus, its name, its keys.
  const GemProfiles::Entry* found = profiles.Find(gems_.focus);
  if (!found) {
    gems_.focus.clear();
    found = profiles.Find("");
  }
  const std::string focus = gems_.focus;
  const bool own = found && found->kind == GemProfiles::Kind::kOwn;
  const float keys_top = inner.Max.y - Px(100.0f);
  const float text_top = keys_top - Px(100.0f);
  GemColorsPreview(ImRect(inner.Min, ImVec2(inner.Max.x, text_top - Px(20.0f))), profiles.ColorsOf(focus), -1);
  constexpr Type kTitle{Font::kTitle, 34, -0.01f};
  constexpr Type kText{Font::kUiRegular, 17};
  DrawLabel(kTitle, ImVec2(inner.Min.x, text_top), col::kText, Ellipsize(kTitle, GemColorsName(focus), inner.GetWidth() - Px(110.0f)));
  if (focus == own_.gem_colors) Chip(inner.Max.x, text_top + LineHeight(kTitle) * 0.5f, gt().gx_in_use);
  DrawLabel(kText, ImVec2(inner.Min.x, text_top + LineHeight(kTitle) + Px(4.0f)), ink::kWarmQuiet,
            Ellipsize(kText, own ? gt().gc_own_text : focus.empty() ? gt().gc_game_text : gt().gc_disc_text, inner.GetWidth()));
  FillRect(ImRect(ImVec2(inner.Min.x, keys_top - Px(10.0f)), ImVec2(inner.Max.x, keys_top - Px(10.0f) + Snap(Px(1.0f)))), Hex(0xFFFFFF, 20));
  const float third = inner.GetWidth() / 3.0f, row1 = keys_top + Px(22.0f), row2 = row1 + Px(48.0f);
  if (KeyWord("##use", PadButton::kA, inner.Min.x, row1, gt().hint_use, true, false)) any_use = true, use = focus;
  if (KeyWord("##edit", PadButton::kX, inner.Min.x + third, row1, own ? gt().gc_edit : gt().gc_edit_copy, true, input)) any_edit = true, edit = focus;
  if (KeyWord("##copy", PadButton::kY, inner.Min.x + third * 2.0f, row1, gt().gc_duplicate, own, input)) {
    Profile copy = found->profile;
    const std::string added = profiles.Add(std::move(copy));
    if (added.empty()) {
      gems_.error = gt().gc_save_error;
    } else {
      gems_.focus = added;
      gems_.refocus = true;
    }
  } else if (KeyWord("##delete", PadButton::kView, inner.Min.x, row2, gt().gc_delete, own, input)) {
    char text[256];
    std::snprintf(text, sizeof(text), gt().gc_delete_text, found->profile.name.c_str());
    AskConfirm(gt().gc_delete_title, text, gt().gc_delete,
               [this, focus] {
                 if (!Gems().Remove(focus)) {
                   gems_.error = gt().gc_save_error;
                   return;
                 }
                 if (own_.gem_colors == focus) UseGemColors("");
                 gems_.focus.clear();
               });
  }
  // The folder: the mouse's, and the way to other players' profiles.
  {
    PillSpec spec = SoftPill(PadButton::kA);
    spec.has_key = false;
    spec.icon = Icon::kFolder;
    spec.height = 40.0f;
    spec.font = 16.0f;
    spec.pad = 20.0f;
    const float w = PillWidth(spec, gt().gallery_open_folder);
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    if (PillButton("##gem_folder", ImVec2(inner.Max.x - w, row2 - Px(20.0f)), spec, gt().gallery_open_folder).pressed) {
      const std::filesystem::path folder = GameUserDataFolder(exe_dir_) / gem_colors::kFolder;
      std::error_code ec;
      std::filesystem::create_directories(folder, ec);
      OpenFolder(folder);
    }
    ImGui::PopItemFlag();
  }
  if (KeyWord("##close", PadButton::kB, inner.Min.x + third, row2, t_.close, true, input)) close = true;
  if (any_edit) {
    EditGemColors(edit);
  } else if (any_use) {
    UseGemColors(use);
    // As the gallery: chosen with the controller, back to the rows; with the mouse it stays, to look at others.
    if (PressedByNav()) close = true;
  }
  return close && input;
}

bool GuitarHero::GemColorsEditor(const ImRect& list, const ImRect& inner, bool input) {
  Profile& profile = gems_.draft;
  bool back = false;

  // --- What has a colour, and its colours.
  ImGuiID entry_id = 0;
  bool to_sliders = false;
  BeginScroll("##gem_entries", list);
  {
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float left = origin.x + Px(4.0f), right = list.Max.x - Px(14.0f);
    float y = origin.y + Px(4.0f);
    constexpr float kRow = 54.0f, kGap = 5.0f;
    constexpr Type kName{Font::kUiSemiBold, 19};
    for (int i = 0; i < kEntries; ++i) {
      if (i == kStarEdge || i == kFlame) y += Px(12.0f);
      const ImRect r(ImVec2(left, y), ImVec2(right, y + Px(kRow)));
      ImGui::PushID(i);
      const ImGuiID id = ImGui::GetID("##entry");
      if (gems_.refocus && i == gems_.entry && input) {
        RequestFocus(id, gamepad_used_ || SDL_HasGamepad());
        gems_.refocus = false;
      }
      const ItemState state = Item(id, r);
      ImGui::PopID();
      if ((state.focused || state.pressed) && i != gems_.entry) {
        gems_.entry = i;
        gems_.part = 0;
      }
      if (state.pressed && PressedByNav()) to_sliders = true;
      if (i == gems_.entry) entry_id = id;
      board_widgets::RowLook(r, i == gems_.entry, state.hovered, false, state.focused);
      const float cy = r.GetCenter().y;
      LabelMid(kName, r.Min.x + Px(18.0f), cy, col::kText, Ellipsize(kName, gt().gc_entry[i], r.GetWidth() - Px(150.0f)));
      if (i < kLaneEntries) {
        Swatch(ImVec2(r.Max.x - Px(66.0f), cy), Px(15.0f), profile.lanes[size_t(i)].gem, profile.lanes[size_t(i)].rim);
        Swatch(ImVec2(r.Max.x - Px(28.0f), cy), Px(15.0f), Color{0.07f, 0.07f, 0.08f}, ColorOf(profile, i, kButton));
      } else {
        const Color c = ColorOf(profile, i, 0);
        Swatch(ImVec2(r.Max.x - Px(28.0f), cy), Px(15.0f), c, c);
      }
      y += Px(kRow + kGap);
    }
    ImGui::SetCursorScreenPos(origin);
    ImGui::Dummy(ImVec2(right - origin.x, y - origin.y + Px(10.0f)));
    FadeScrollEnd(list, list);
  }
  EndScroll();
  const int entry = gems_.entry, parts = PartsOf(entry);

  // --- The panel, from its foot up: the keys, the three sliders, the parts; the highway above them.
  const float keys_y = inner.Max.y - Px(26.0f);
  const float sliders_top = keys_y - Px(42.0f) - Px(58.0f) * 3.0f;
  const float parts_y = sliders_top - Px(34.0f);
  GemColorsPreview(ImRect(inner.Min, ImVec2(inner.Max.x, parts_y - Px(42.0f))), gem_colors::Resolve(profile), entry);

  // The parts in a pill between LB and RB, or what the entry is; the colour's code at the right.
  if (input && parts > 1) {
    if (ButtonPressed(PadButton::kLB)) gems_.part = (gems_.part + parts - 1) % parts;
    if (ButtonPressed(PadButton::kRB)) gems_.part = (gems_.part + 1) % parts;
  }
  float x = inner.Min.x;
  if (parts > 1) {
    constexpr Type kTab{Font::kUiSemiBold, 17};
    DrawKey(PadButton::kLB, x, parts_y, KeyStyle::kBumper);
    x += KeyWidth(PadButton::kLB, KeyStyle::kBumper) + Px(8.0f);
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    for (int i = 0; i < parts; ++i) {
      const ImRect tab(ImVec2(x, parts_y - Px(20.0f)), ImVec2(x + MeasureText(kTab, gt().gc_part[i]).x + Px(32.0f), parts_y + Px(20.0f)));
      ImGui::PushID(i);
      const ItemState state = Item("##part", tab);
      ImGui::PopID();
      if (state.pressed) gems_.part = i;
      const bool on = gems_.part == i;
      if (on) FillRect(tab, ink::kWhite, kPill);
      else if (state.hovered) FillRect(tab, Hex(0xFFFFFF, 20), kPill);
      LabelMid(kTab, tab.Min.x + Px(16.0f), parts_y, on ? ink::kOnWhite : ink::kTab, gt().gc_part[i]);
      x = tab.Max.x + Px(4.0f);
    }
    ImGui::PopItemFlag();
    DrawKey(PadButton::kRB, x + Px(4.0f), parts_y, KeyStyle::kBumper);
    x += KeyWidth(PadButton::kRB, KeyStyle::kBumper) + Px(20.0f);
  }
  const int part = gems_.part = std::clamp(gems_.part, 0, parts - 1);
  const Color color = ColorOf(profile, entry, part);
  {
    constexpr Type kCode{Font::kMonoBold, 16};
    constexpr Type kNote{Font::kUiRegular, 16};
    const std::string code = HexOf(color);
    const float code_w = MeasureText(kCode, code).x;
    LabelMid(kCode, inner.Max.x - code_w, parts_y, ink::kWarm, code);
    const Color shown = WithoutGlow(color);
    Swatch(ImVec2(inner.Max.x - code_w - Px(26.0f), parts_y), Px(14.0f), shown, shown);
    const char* note = parts == 1 ? gt().gc_entry_text[entry - kStarEdge]
                       : part >= kButton && profile.lanes[size_t(entry)].follows ? gt().gc_follows
                                                                                 : "";
    LabelMid(kNote, x, parts_y, ink::kWarmQuiet, Ellipsize(kNote, note, inner.Max.x - code_w - Px(56.0f) - x));
  }

  // The sliders. The hue stays while a colour passes through grey or black.
  const int of = entry * kParts + part;
  if (gems_.hue_of != of) {
    gems_.hue_of = of;
    gems_.hue = ToHsv(color, 0.0f).h;
    gems_.saturation = ToHsv(color, 0.0f).s;
  }
  Hsv hsv = ToHsv(color, gems_.hue);
  if (std::abs(hsv.h - gems_.hue) < 0.003f) hsv.h = gems_.hue;
  if (hsv.v <= 0.0001f || std::abs(hsv.s - gems_.saturation) < 0.003f) hsv.s = gems_.saturation;
  constexpr float kFull = 2.5f;  // the brightness slider's end; a colour brighter than it keeps its own until moved
  std::array<ImU32, 13> hues;
  for (size_t i = 0; i < hues.size(); ++i) hues[i] = OnScreen(FromHsv({float(i) / 12.0f, 1, 1}, 1));
  const ImU32 saturations[2] = {OnScreen(FromHsv({hsv.h, 0, 1}, 1)), OnScreen(FromHsv({hsv.h, 1, 1}, 1))};
  std::array<ImU32, 6> brightnesses;  // white where the screen has no more
  for (size_t i = 0; i < brightnesses.size(); ++i) {
    const float v = kFull * float(i) / float(brightnesses.size() - 1);
    brightnesses[i] = OnScreen(gem_colors::Mix(FromHsv({hsv.h, hsv.s, std::min(v, 1.0f)}, 1), {1, 1, 1}, std::max(0.0f, v - 1.0f) * 0.4f));
  }
  const auto place = [&](int i) {
    const float top = sliders_top + Px(58.0f) * float(i);
    return ImRect(ImVec2(inner.Min.x, top), ImVec2(inner.Max.x, top + Px(52.0f)));
  };
  float bright = hsv.v / kFull;
  const ImU32 knob = OnScreen(WithoutGlow(color));
  const SliderResult h = Slider("##hue", place(0), gt().gc_hue, hues, &hsv.h, 1.0f / 120.0f, true,
                                std::format("{}\xC2\xB0", int(std::lround(hsv.h * 360.0f)) % 360), OnScreen(FromHsv({hsv.h, 1, 1}, 1)), to_sliders);
  const SliderResult s = Slider("##saturation", place(1), gt().gc_saturation, saturations, &hsv.s, 0.02f, false,
                                std::format("{} %", int(std::lround(hsv.s * 100.0f))), knob, false);
  const SliderResult v = Slider("##brightness", place(2), gt().gc_brightness, brightnesses, &bright, 0.02f, false,
                                std::format("{} %", int(std::lround(hsv.v * 100.0f))), knob, false);
  if (v.changed) hsv.v = bright * kFull;
  if (h.changed || s.changed || v.changed) {
    gems_.hue = hsv.h;
    gems_.saturation = hsv.s;
    SetColor(profile, entry, part, FromHsv(hsv, color.a));
    gems_.changed = true;
  }

  // --- The keys: Save first, as the panel's main button.
  const auto width_of = [](PadButton key, std::string_view label) {
    return KeyWidth(key, KeyStyle::kHint, 30.0f) + Px(12.0f) + MeasureText(Type{Font::kUiSemiBold, 18}, label).x + Px(30.0f);
  };
  float key_x = inner.Min.x;
  {
    const PillSpec spec = MainPill(PadButton::kY);
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    const bool pressed = PillButton("##save", ImVec2(key_x, keys_y - Px(26.0f)), spec, gt().gc_save).pressed;
    ImGui::PopItemFlag();
    if (pressed || (input && ButtonPressed(PadButton::kY))) SaveGemColors();
    key_x += PillWidth(spec, gt().gc_save) + Px(32.0f);
  }
  const char* reset = part >= kButton ? gt().gc_as_note : gt().gc_game_color;
  if (KeyWord("##reset", PadButton::kX, key_x, keys_y, reset, !IsGameColor(profile, entry, part), input)) {
    ResetColor(profile, entry, part);
    gems_.hue_of = -1;
    gems_.changed = true;
  }
  key_x += width_of(PadButton::kX, reset);
  if (KeyWord("##code", PadButton::kView, key_x, keys_y, gt().gc_code, true, input)) {
    OpenTextSheet(gt().gc_title, gt().gc_code, gt().gc_code_text, HexOf(color), "#FF8800", 7,
                  [this, entry, part](const std::string& text) -> std::string {
                    const std::optional<Color> typed = FromHex(text);
                    if (!typed) return gt().gc_code_error;
                    // Its glow stays: a code has none.
                    const Color before = ColorOf(gems_.draft, entry, part);
                    SetColor(gems_.draft, entry, part, gem_colors::WithAlpha(gem_colors::Times(*typed, Glow(before)), before.a));
                    gems_.hue_of = -1;
                    gems_.changed = true;
                    return {};
                  });
  }
  key_x += width_of(PadButton::kView, gt().gc_code);
  if (KeyWord("##back", PadButton::kB, key_x, keys_y, t_.hint_back, true, false)) back = true;
  // B: from the sliders to what they change, and from there to the profiles. The focus is the last frame's: ImGui's own
  // cancel has taken it by now.
  if (input && ButtonPressed(PadButton::kB)) {
    if (gems_.in_sliders && entry_id) RequestFocus(entry_id);
    else back = true;
    gems_.in_sliders = false;
  } else {
    gems_.in_sliders = h.focused || s.focused || v.focused;
  }
  if (back) LeaveGemColorsEditor(false);
  return false;
}

}  // namespace launcher
