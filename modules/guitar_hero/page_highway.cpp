// The Mods tab's Highway section (launcher 3.30, Gustavo's "mods-galeria" mockup; game::kHighwayPreview): the preview of
// the note highway at the rows' right, drawn from the installed game's own textures (no file of the game is shipped),
// and the gallery of the player's pictures over it: All (Original, Random and the folder's pictures), Favorites (Random
// among them and the favorites) and Recent, a tall preview of the picture in focus, A uses it, X marks a favorite, Y
// gives it its own darkening, LB / RB change the list, B closes it unchanged. highway.h reads the textures and the
// pictures.

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <string>
#include <string_view>
#include <vector>

#include <SDL3/SDL_dialog.h>
#include <imgui_internal.h>

#include "guitar_hero.h"
#include "game.h"
#include "highway.h"
#include "pages.h"
#include "ui/backdrop.h"
#include "ui/board.h"
#include "ui/gfx.h"

namespace launcher {

using namespace ui;

namespace {

// A row with several values of the game's (game::kChoices) by its cvar: its value's text, or "".
std::string ChoiceValue(const Options& o, const char* cvar) {
  if (!cvar) return {};
  for (size_t i = 0; i < game::kChoices.size(); ++i) {
    const game::Choice& choice = game::kChoices[i];
    if (std::string_view(choice.cvar) == cvar) {
      return choice.values[size_t(std::clamp(o.choices[i], 0, int(choice.values.size()) - 1))];
    }
  }
  return {};
}

double Percent(const Options& o, const char* cvar) {
  const std::string value = ChoiceValue(o, cvar);
  return value.empty() ? 1.0 : std::atof(value.c_str()) / 100.0;
}

// A favorite's star: five points around a pentagon.
void DrawStar(ImVec2 center, float radius, ImU32 color) {
  ImDrawList* draw = ImGui::GetWindowDrawList();
  ImVec2 outer[5], inner[5];
  for (int i = 0; i < 5; ++i) {
    const float a = -1.5707964f + float(i) * 1.2566371f;
    const float b = a + 0.62831855f;
    outer[i] = ImVec2(center.x + std::cos(a) * radius, center.y + std::sin(a) * radius);
    inner[i] = ImVec2(center.x + std::cos(b) * radius * 0.45f, center.y + std::sin(b) * radius * 0.45f);
  }
  for (int i = 0; i < 5; ++i) draw->AddTriangleFilled(outer[i], inner[i], inner[(i + 4) % 5], color);
  draw->AddConvexPolyFilled(inner, 5, color);
}

constexpr ImU32 kStarColor = IM_COL32(245, 197, 66, 255);

// A darkening's name: Off, Automatic, a percent.
std::string DimName(const Texts& t, const GuitarHeroTexts& own, std::string_view value) {
  if (value.empty() || value == "off") return t.off;
  if (value == "auto") return own.highway_dim_auto;
  return std::string(value) + " %";
}

// The gallery's tiles: "" Original, kHighwayRandom Random, or a picture's name.
std::vector<std::string> Tiles(const GuitarHeroOptions& own, const highway::Pictures& pictures, int filter) {
  std::vector<std::string> tiles;
  const auto& list = pictures.List();
  if (filter == 0) {
    tiles.push_back("");
    tiles.push_back(kHighwayRandom);
    for (const highway::Picture& p : list) {
      if (!IsHighwayHidden(own, p.name)) tiles.push_back(p.name);
    }
  } else if (filter == 1) {
    bool any = false;
    for (const highway::Picture& p : list) {
      if (IsHighwayFavorite(own, p.name) && !IsHighwayHidden(own, p.name)) {
        if (!any) tiles.push_back(kHighwayRandom);
        any = true;
        tiles.push_back(p.name);
      }
    }
  } else {
    for (const std::string& name : own.highway_recent) {
      const int at = pictures.Find(name);
      if (at >= 0 && !IsHighwayHidden(own, name)) tiles.push_back(list[size_t(at)].name);
    }
  }
  return tiles;
}

int FavoriteCount(const GuitarHeroOptions& own, const highway::Pictures& pictures) {
  int count = 0;
  for (const highway::Picture& p : pictures.List()) count += IsHighwayFavorite(own, p.name) ? 1 : 0;
  return count;
}

}  // namespace

std::string GuitarHero::HighwayImageLabel() const {
  const std::string& image = own_.highway_image;
  if (image.empty()) return gt().highway_original;
  if (image == kHighwayRandom) return gt().highway_random;
  // GXNova: as the gallery names it (no extension, an imported one's game apart).
  if (!app_.old_pages_) {
    std::string name = image;
    if (const size_t dot = name.rfind('.'); dot != std::string::npos) name = name.substr(0, dot);
    if (const size_t dash = name.find(" - "); dash != std::string::npos && name.rfind("GH ", 0) == 0) {
      name = name.substr(dash + 3);
    }
    return name;
  }
  return image;
}

highway::Look GuitarHero::HighwayLook(std::string_view picture) const {
  const Options& o = settings_.o;
  const game::HighwayGallery& g = game::kHighwayGallery;
  highway::Look look;
  look.scale = Percent(o, g.scale_cvar);
  look.length = Percent(o, g.length_cvar);
  if (g.width_cvar) look.width = Percent(o, g.width_cvar);
  look.perspective = Percent(o, g.perspective_cvar);
  if (g.keep_speed_cvar) {
    for (size_t i = 0; i < game::kToggles.size(); ++i) {
      if (std::string_view(game::kToggles[i].cvar) == g.keep_speed_cvar) look.keep_speed = o.toggles[i];
    }
  }
  look.opacity = float(Percent(o, g.opacity_cvar));
  look.dark = g.style_cvar && g.dark_style && ChoiceValue(o, g.style_cvar) == g.dark_style;
  if (!picture.empty() && highway_pictures_) {
    const int at = highway_pictures_->Find(picture);
    const float luminance = at >= 0 ? highway_pictures_->List()[size_t(at)].luminance : 0.0f;
    std::string dim = HighwayImageDim(own_, picture);
    if (dim.empty()) dim = own_.highway_dim;
    look.brightness = highway::Brightness(dim, luminance);
  }
  return look;
}

void GuitarHero::OpenHighwayGallery() {
  gallery_ = HighwayGalleryState{.rect = gallery_.rect};
  gallery_.open = true;
  // On the picture in use, in the list that has it.
  gallery_.focus = own_.highway_image;
  gallery_.focus_valid = true;
  gallery_.filter = own_.highway_image == kHighwayRandom && own_.highway_random_favorites ? 1 : 0;
  if (highway_pictures_ && gallery_.filter == 1 && Tiles(own_, *highway_pictures_, 1).empty()) gallery_.filter = 0;
}

void GuitarHero::ChooseHighwayFolder() {
  // As the DLC folder's: the dialog answers on a thread of its own, PollHighwayFolder takes the folder.
  auto* holder = new std::shared_ptr<DialogResult>(highway_dialog_);
  std::error_code ec;
  std::filesystem::create_directories(highway::PathFromUtf8(own_.highway_folder), ec);
  SDL_ShowOpenFolderDialog(
      [](void* userdata, const char* const* folders, int) {
        auto* result = static_cast<std::shared_ptr<DialogResult>*>(userdata);
        if (folders && folders[0]) {
          std::lock_guard lock((*result)->mutex);
          (*result)->path = folders[0];
        }
        delete result;
      },
      holder, window_, own_.highway_folder.empty() ? nullptr : own_.highway_folder.c_str(), false);
}

void GuitarHero::PollHighwayFolder() {
  std::optional<std::string> chosen;
  {
    std::lock_guard lock(highway_dialog_->mutex);
    chosen.swap(highway_dialog_->path);
  }
  if (chosen && !chosen->empty() && *chosen != own_.highway_folder) {
    own_.highway_folder = *chosen;
    // A picture of the other folder is not in this one: the game's own until one is chosen (Random stays).
    if (own_.highway_image != kHighwayRandom) own_.highway_image.clear();
    Changed();
  }
}

void GuitarHero::HighwayFolderMenuWindow() {
  // As the selectors' list (ChoiceList): a card under the row's right side, the controller's focus on its first item,
  // up and down move, A or a click picks, B, Escape or a click outside closes it.
  constexpr const char* kPopup = "##highway_folder_menu";
  if (!folder_menu_.open) return;
  if (!folder_menu_.opened) ImGui::OpenPopup(kPopup);
  const float row_height = Px(46.0f);
  const float padding = Px(6.0f);
  const ImVec2 size(Px(300.0f), padding * 2.0f + row_height * 2.0f);
  ImVec2 pos(folder_menu_.anchor.Max.x - size.x, folder_menu_.anchor.Max.y + Px(6.0f));
  ImGuiViewport* viewport = ImGui::GetMainViewport();
  const float bottom = viewport->Pos.y + viewport->Size.y - Snap(Px(52.0f));
  if (pos.y + size.y > bottom) pos.y = folder_menu_.anchor.Min.y - Px(6.0f) - size.y;
  ImGui::SetNextWindowPos(Snap(pos));
  ImGui::SetNextWindowSize(size);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 0.0f);
  if (!ImGui::BeginPopup(kPopup, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground)) {
    ImGui::PopStyleVar(4);
    if (folder_menu_.opened) folder_menu_ = HighwayFolderMenu{};  // closed by a click outside it
    return;
  }
  const bool first = !folder_menu_.opened;
  folder_menu_.opened = true;
  const ImVec2 origin = ImGui::GetWindowPos();
  ImRect card(origin, ImVec2(origin.x + size.x, origin.y + size.y));
  FillRect(card, col::kCardRaised, 12.0f);
  StrokeRect(card, col::kHairline, 12.0f);
  constexpr Type kItem{Font::kSemiBold, 15};
  const char* labels[2] = {gt().highway_folder_open, gt().highway_folder_change};
  const Icon icons[2] = {Icon::kFolder, Icon::kPencil};
  int picked = -1;
  for (int i = 0; i < 2; ++i) {
    ImRect r(ImVec2(card.Min.x + padding, card.Min.y + padding + row_height * float(i)),
             ImVec2(card.Max.x - padding, card.Min.y + padding + row_height * float(i + 1)));
    if (first && i == 0) ImGui::SetKeyboardFocusHere();
    ImGui::PushID(i);
    ItemState state = Item("##folder_item", r);
    ImGui::PopID();
    if (state.focused || state.hovered) {
      FillRect(r, state.focused ? Fade(col::kAccent, 0.16f) : Fade(col::kFocus, 0.06f), 8.0f);
    }
    DrawIcon(icons[i], ImVec2(r.Min.x + Px(14.0f), r.GetCenter().y - Px(9.0f)), 18.0f,
             state.focused ? col::kText : col::kTextMuted, 1.9f);
    DrawLabel(kItem, ImVec2(r.Min.x + Px(44.0f), r.Min.y), state.focused || state.hovered ? col::kText : col::kTextSoft,
              Ellipsize(kItem, labels[i], r.GetWidth() - Px(54.0f)), r.GetHeight());
    if (state.pressed) picked = i;
  }
  const bool cancel = !first && (ImGui::IsKeyPressed(ImGuiKey_Escape, false) ||
                                 ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false));
  if (picked >= 0 || cancel) {
    folder_menu_ = HighwayFolderMenu{};
    ImGui::CloseCurrentPopup();
    if (picked == 0) {
      // Made first: the default folder does not exist until a picture goes in.
      std::error_code ec;
      const std::filesystem::path folder = highway::PathFromUtf8(own_.highway_folder);
      std::filesystem::create_directories(folder, ec);
      OpenFolder(folder);
    } else if (picked == 1) {
      ChooseHighwayFolder();
    }
    if (settings_row_focus_) RequestFocus(settings_row_focus_, gamepad_used_ || SDL_HasGamepad());
  }
  ImGui::EndPopup();
  ImGui::PopStyleVar(4);
}

void GuitarHero::HighwayPrepare() {
  if (!highway_game_) {
    highway_game_ = std::make_unique<highway::GameTextures>();
    const std::filesystem::path files = GameFilesFolder(exe_dir_);
    if (!files.empty()) {
      const game::HighwayAssets& a = game::kHighwayAssets;
      highway_game_->Load(files / a.pak, a.highway_pak ? files / a.highway_pak : std::filesystem::path{});
      if (game::kHighwayScene.drawn) {
        highway_scene_ = std::make_unique<highway::Renderer>();
        highway_scene_->Load(files / a.pak);
      }
    }
  }
  if (!highway_pictures_) highway_pictures_ = std::make_unique<highway::Pictures>();
  highway_game_->Update();
  // The player's pictures where the game reads them (launcher 3.39); otherwise the game's own highway only.
  if (kHighwayPictures) {
    PollHighwayFolder();
    HighwayFolderMenuWindow();
    highway_pictures_->Refresh(own_.highway_folder);
    highway_pictures_->Update();
  }
}

void GuitarHero::DrawHighway(const ImRect& area, const highway::Texture* texture, const highway::Look& look,
                             float rounding_dp) {
  DrawHighway(area, texture, look, Gems().ColorsOf(own_.gem_colors), ImGui::GetTime(), rounding_dp);
}

void GuitarHero::DrawHighway(const ImRect& area, const highway::Texture* texture, const highway::Look& look,
                             const gem_colors::Colors& colors, double time, float rounding_dp) {
  if (!highway_scene_ || highway_scene_->Failed()) {
    highway::Draw(area, *highway_game_, texture, look, ImGui::GetTime());
    return;
  }
  const auto on = [this](const char* cvar) {
    for (size_t i = 0; cvar && i < game::kToggles.size(); ++i) {
      if (std::string_view(game::kToggles[i].cvar) == cvar) return bool(settings_.o.toggles[i]);
    }
    return true;
  };
  constexpr game::HighwayScene s = game::kHighwayScene;
  const highway::Effects effects{on(s.hit_cvar), on(s.star_power_cvar), on(s.sustain_cvar), on(s.open_note_cvar)};
  constexpr std::array<float, 3> kBack{0.071f, 0.071f, 0.078f};  // a neutral dark
  const ImVec2 min = Snap(area.Min), max = Snap(area.Max);
  ID3D11ShaderResourceView* picture = highway_scene_->Draw(
      gfx::Device(), gfx::Context(), int(max.x - min.x), int(max.y - min.y), look, colors, effects,
      texture ? reinterpret_cast<ID3D11ShaderResourceView*>(texture->id) : nullptr, kBack, time);
  if (picture) {
    ImGui::GetWindowDrawList()->AddImageRounded(ImTextureID(picture), min, max, ImVec2(0, 0), ImVec2(1, 1), IM_COL32_WHITE,
                                                Px(rounding_dp));
  } else {
    FillRect(area, ImGui::ColorConvertFloat4ToU32(ImVec4(kBack[0], kBack[1], kBack[2], 1.0f)), rounding_dp);
  }
}

void GuitarHero::HighwayPanel(const ImRect& rect) {
  Options& o = settings_.o;
  HighwayPrepare();
  // GXNova's Customize > Highway: its own preview card (the gallery is Module::BoardOverlay's).
  if (!app_.old_pages_) {
    HighwayPreviewBoard(rect);
    return;
  }

  // The card: the preview's, or the gallery's (HighwayGalleryWindow draws over it).
  const ImRect card(rect.Min, ImVec2(rect.Max.x, std::min(rect.Max.y, rect.Min.y + Px(500.0f))));
  gallery_.rect = card;
  FillRect(card, col::kCard, 18.0f);
  StrokeRect(card, col::kHairline, 18.0f);
  if (gallery_.open) {
    HighwayGalleryWindow();
    return;
  }
  constexpr Type kHead{Font::kSemiBold, 14};
  constexpr Type kBadge{Font::kSemiBold, 12};
  constexpr Type kCaption{Font::kRegular, 14};
  constexpr Type kNote{Font::kRegular, 13};
  const float pad = Px(16.0f);
  float y = card.Min.y + pad;
  DrawLabel(kHead, ImVec2(card.Min.x + pad, y), col::kText, gt().preview_title, Px(24.0f));
  if (!game::kHighwayScene.drawn) {
    const float x = card.Min.x + pad + MeasureText(kHead, gt().preview_title).x + Px(8.0f);
    const float w = MeasureText(kBadge, gt().preview_badge).x + Px(16.0f);
    ImRect badge(ImVec2(x, y), ImVec2(x + w, y + Px(24.0f)));
    FillRect(badge, col::kChip, 12.0f);
    DrawLabel(kBadge, ImVec2(x + Px(8.0f), y), col::kTextMuted, gt().preview_badge, Px(24.0f));
  }
  const float caption_height = LineHeight(kCaption) + Px(6.0f) + LineHeight(kNote);
  ImRect area(ImVec2(card.Min.x + pad, y + Px(36.0f)), ImVec2(card.Max.x - pad, card.Max.y - pad - caption_height - Px(14.0f)));
  // The picture shown: the one chosen, or with Random each of its pool's for 3 seconds.
  std::string picture = kHighwayPictures ? own_.highway_image : std::string();
  if (picture == kHighwayRandom) {
    std::vector<std::string> pool;
    for (const highway::Picture& p : highway_pictures_->List()) {
      if (!p.unreadable && !p.no_preview && !IsHighwayHidden(own_, p.name) &&
          (!own_.highway_random_favorites || IsHighwayFavorite(own_, p.name))) {
        pool.push_back(p.name);
      }
    }
    if (pool.empty() && own_.highway_random_favorites) {
      for (const highway::Picture& p : highway_pictures_->List()) {
        if (!p.unreadable && !p.no_preview && !IsHighwayHidden(own_, p.name)) pool.push_back(p.name);
      }
    }
    picture = pool.empty() ? std::string() : pool[size_t(ImGui::GetTime() / 3.0) % pool.size()];
  } else if (!picture.empty() && (highway_pictures_->Find(picture) < 0 || IsHighwayHidden(own_, picture))) {
    picture.clear();  // not in the folder: the game shows its own
  }
  const highway::Texture* texture = picture.empty() ? nullptr : highway_pictures_->Large(picture);
  if (highway_game_->Failed() || GameFilesFolder(exe_dir_).empty()) {
    DrawParagraph(kCaption, ImVec2(area.Min.x, area.GetCenter().y - Px(10.0f)), area.GetWidth(), 1.4f, col::kTextMuted,
                  gt().preview_no_game);
  } else if (!picture.empty() && !texture) {
    // The picture still being read: the highway's place empty for these frames.
    DrawHighway(area, nullptr, HighwayLook({}), 10.0f);
  } else {
    DrawHighway(area, texture, HighwayLook(picture), 10.0f);
  }
  // The caption: the picture and the shape's rows, then the note.
  y = area.Max.y + Px(14.0f);
  const game::GameTexts& own = game::GameTextsFor(language_);
  std::string caption = kHighwayPictures ? HighwayImageLabel() : std::string();
  for (size_t i = 0; i < game::kChoices.size(); ++i) {
    if (game::kChoices[i].group != game::ToggleGroup::kModsHighway) continue;
    if (!caption.empty()) caption += " \xC2\xB7 ";
    caption += own.choices[i * 2];
    caption += " ";
    caption += ChoiceValue(o, game::kChoices[i].cvar) + game::kChoices[i].suffix;
  }
  DrawLabel(kCaption, ImVec2(card.Min.x + pad, y), col::kTextSoft, Ellipsize(kCaption, caption, card.GetWidth() - pad * 2));
  DrawLabel(kNote, ImVec2(card.Min.x + pad, y + LineHeight(kCaption) + Px(6.0f)), col::kTextDim,
            Ellipsize(kNote, game::kHighwayScene.drawn ? gt().gx_preview_note : gt().preview_note, card.GetWidth() - pad * 2));
}

void GuitarHero::HighwayGalleryWindow() {
  constexpr const char* kPopup = "##highway_gallery";
  if (!gallery_.opened) ImGui::OpenPopup(kPopup);
  const ImRect card = gallery_.rect;
  ImGui::SetNextWindowPos(card.Min);
  ImGui::SetNextWindowSize(card.GetSize());
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 0.0f);
  if (!ImGui::BeginPopup(kPopup, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground)) {
    ImGui::PopStyleVar(4);
    if (gallery_.opened) gallery_ = HighwayGalleryState{.rect = gallery_.rect};  // closed by a click outside it
    return;
  }
  const bool first = !gallery_.opened;
  gallery_.opened = true;
  bool close = false;
  constexpr Type kTitle{Font::kDisplayMedium, 26, 0.015f};
  constexpr Type kSmall{Font::kRegular, 13};
  constexpr Type kChipText{Font::kSemiBold, 13};
  constexpr Type kInfo{Font::kRegular, 14};
  constexpr Type kInfoBold{Font::kSemiBold, 14};
  const float pad = Px(20.0f);
  highway::Pictures& pictures = *highway_pictures_;
  const auto& list = pictures.List();
  const int favorites = FavoriteCount(own_, pictures);

  // LB / RB: the list; the focus on its first tile (or the one in use).
  if (!first) {
    int filter = gallery_.filter;
    if (ButtonPressed(PadButton::kLB)) filter = (filter + 2) % 3;
    if (ButtonPressed(PadButton::kRB)) filter = (filter + 1) % 3;
    if (filter != gallery_.filter) {
      gallery_.filter = filter;
      gallery_.refocus = true;
    }
  }
  std::vector<std::string> tiles = Tiles(own_, pictures, gallery_.filter);

  // The title, and the focus's place (Favorites: how many).
  float y = card.Min.y + Px(18.0f);
  DrawLabel(kTitle, ImVec2(card.Min.x + pad, y), col::kText, Title(gt().gallery_title));
  {
    char text[64];
    if (gallery_.filter == 1) {
      std::snprintf(text, sizeof(text), gt().gallery_count_favorites, favorites);
    } else {
      std::snprintf(text, sizeof(text), gt().gallery_position, gallery_.position, int(tiles.size()));
    }
    std::string shown = gallery_.filter == 1 || !tiles.empty() ? std::string(text) : std::string();
    DrawLabel(kSmall, ImVec2(card.Max.x - pad - MeasureText(kSmall, shown).x, y + Px(8.0f)), col::kTextMuted, shown);
  }
  y += LineHeight(kTitle) + Px(8.0f);
  // The lists as chips (the mouse's; LB / RB the controller's), the order at the right.
  {
    char all[48], fav[48];
    std::snprintf(all, sizeof(all), gt().gallery_count_all, int(list.size()));
    std::snprintf(fav, sizeof(fav), gt().gallery_count_favorites, favorites);
    const char* labels[3] = {all, fav, gt().gallery_recent};
    float x = card.Min.x + pad;
    const float h = Px(30.0f);
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    for (int i = 0; i < 3; ++i) {
      const float w = MeasureText(kChipText, labels[i]).x + Px(32.0f);
      ImRect chip(ImVec2(x, y), ImVec2(x + w, y + h));
      ImGui::PushID(i);
      ItemState state = Item("##filter", chip);
      ImGui::PopID();
      const bool on = gallery_.filter == i;
      FillRect(chip, on ? col::kChip : (state.hovered ? Fade(col::kFocus, 0.06f) : 0), 15.0f);
      StrokeRect(chip, on ? col::kAccent : col::kHairline, 15.0f, on ? 1.5f : 1.0f);
      DrawLabel(kChipText, ImVec2(chip.Min.x + Px(16.0f), chip.Min.y), on ? col::kText : col::kTextMuted, labels[i], h);
      if (state.pressed && !on) {
        gallery_.filter = i;
        gallery_.refocus = true;
        tiles = Tiles(own_, pictures, i);
      }
      x = chip.Max.x + Px(8.0f);
    }
    ImGui::PopItemFlag();
    DrawLabel(kSmall, ImVec2(card.Max.x - pad - MeasureText(kSmall, gt().gallery_by_name).x, y), col::kTextMuted,
              gt().gallery_by_name, h);
    y += h + Px(16.0f);
  }

  // The body: the tall preview at the left, the tiles at its right, the line about the focus under them.
  const float info_height = LineHeight(kInfo) + Px(16.0f);
  ImRect body(ImVec2(card.Min.x + pad, y), ImVec2(card.Max.x - pad, card.Max.y - info_height - Px(8.0f)));
  const float preview_width = std::min(Px(150.0f), body.GetWidth() * 0.32f);
  ImRect preview(body.Min, ImVec2(body.Min.x + preview_width, body.Max.y));
  ImRect grid(ImVec2(preview.Max.x + Px(20.0f), body.Min.y), body.Max);

  // The tile the preview and the line show: the mouse's while it moves over one, else the focus.
  const std::string* shown = nullptr;
  std::string focus_now;
  bool focus_found = false;
  if (tiles.empty()) {
    // An empty list: what to do.
    const char* title = gallery_.filter == 1 ? gt().gallery_no_favorites_title
                        : gallery_.filter == 2 ? gt().gallery_no_recent_title
                                               : gt().gallery_empty_title;
    const char* text = gallery_.filter == 1 ? gt().gallery_no_favorites
                       : gallery_.filter == 2 ? gt().gallery_no_recent
                                              : gt().gallery_empty;
    constexpr Type kEmptyTitle{Font::kDisplayMedium, 22};
    constexpr Type kEmptyText{Font::kRegular, 15};
    float ey = body.Min.y + Px(40.0f);
    const float ex = body.Min.x + Px(8.0f), ew = body.GetWidth() - Px(16.0f);
    ey += DrawParagraph(kEmptyTitle, ImVec2(ex, ey), ew, 1.2f, col::kText, title) + Px(8.0f);
    ey += DrawParagraph(kEmptyText, ImVec2(ex, ey), ew, 1.5f, col::kTextMuted, text) + Px(20.0f);
    ButtonSpec spec{ButtonKind::kGhost, Type{Font::kSemiBold, 14}, 40, 18, 10};
    const char* label = gallery_.filter == 0 ? gt().gallery_open_folder : t_.see_all;
    if (Button("##gallery_empty", ImVec2(ex, ey), spec, label)) {
      if (gallery_.filter == 0) {
        std::error_code ec;
        std::filesystem::create_directories(highway::PathFromUtf8(own_.highway_folder), ec);
        OpenFolder(highway::PathFromUtf8(own_.highway_folder));
      } else {
        gallery_.filter = 0;
        gallery_.refocus = true;
      }
    }
    if (first || gallery_.refocus) {
      RequestFocus(ImGui::GetItemID(), gamepad_used_ || SDL_HasGamepad());
      gallery_.refocus = false;
    }
    gallery_.position = 0;
  } else {
    BeginScroll("##gallery_tiles", grid);
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    const float gap = Px(12.0f);
    const float avail = grid.GetWidth() - Px(14.0f);
    const int columns = std::max(1, int((avail + gap) / (Px(52.0f) + gap)));
    const float tile_w = std::floor((avail - gap * float(columns - 1)) / float(columns));
    const float tile_h = tile_w * 1.9f;
    // The focus: kept on its tile, else the one in use, else the first.
    std::string want = gallery_.focus;
    if (gallery_.refocus || !gallery_.focus_valid ||
        std::find(tiles.begin(), tiles.end(), want) == tiles.end()) {
      want = std::find(tiles.begin(), tiles.end(), own_.highway_image) != tiles.end() ? own_.highway_image : tiles.front();
    }
    const bool give_focus = first || gallery_.refocus;
    gallery_.refocus = false;
    const highway::Texture& original = highway_game_->Get(highway::Part::kHighway);
    std::string hovered;
    bool any_hovered = false;
    for (size_t i = 0; i < tiles.size(); ++i) {
      const std::string& tile = tiles[i];
      const int column = int(i) % columns, row = int(i) / columns;
      ImRect r(ImVec2(origin.x + float(column) * (tile_w + gap), origin.y + float(row) * (tile_h + gap + Px(6.0f))),
               ImVec2(origin.x + float(column) * (tile_w + gap) + tile_w,
                      origin.y + float(row) * (tile_h + gap + Px(6.0f)) + tile_h));
      ImGui::PushID(int(i));
      if (give_focus && tile == want) ImGui::SetKeyboardFocusHere();
      ItemState state = Item("##tile", r);
      ImGui::PopID();
      const int at = tile.empty() || tile == kHighwayRandom ? -1 : pictures.Find(tile);
      const highway::Picture* picture = at >= 0 ? &list[size_t(at)] : nullptr;
      // Its face.
      if (tile.empty()) {
        if (original.id) DrawRoundedTexture(original.id, r, 8.0f);
        else FillRect(r, col::kChip, 8.0f);
      } else if (tile == kHighwayRandom) {
        FillRect(r, Fade(col::kFocus, 0.03f), 8.0f);
        DashedRect(r, col::kDashed, 8.0f);
        DrawIcon(Icon::kRefresh, ImVec2(r.GetCenter().x - Px(9.0f), r.GetCenter().y - Px(9.0f)), 18.0f, col::kTextMuted);
      } else if (picture && picture->thumbnail.id) {
        DrawRoundedTexture(picture->thumbnail.id, r, 8.0f);
      } else {
        FillRect(r, col::kChip, 8.0f);
        if (picture && picture->no_preview) {
          constexpr Type kTga{Font::kSemiBold, 12};
          DrawLabel(kTga, ImVec2(r.GetCenter().x - MeasureText(kTga, "TGA").x * 0.5f, r.GetCenter().y - Px(8.0f)),
                    col::kTextMuted, "TGA");
        }
      }
      if (picture && picture->unreadable) {
        StrokeRect(r, col::kError, 8.0f, 2.0f);
        DrawIcon(Icon::kAlert, ImVec2(r.GetCenter().x - Px(9.0f), r.GetCenter().y - Px(9.0f)), 18.0f, col::kError);
      }
      if (picture && IsHighwayFavorite(own_, tile)) {
        DrawStar(ImVec2(r.Max.x - Px(11.0f), r.Min.y + Px(11.0f)), Px(7.0f), kStarColor);
      }
      // Its own darkening: a half-dark disc at the top left.
      if (picture && !HighwayImageDim(own_, tile).empty()) {
        ImDrawList* draw = ImGui::GetWindowDrawList();
        const ImVec2 c(r.Min.x + Px(11.0f), r.Min.y + Px(11.0f));
        draw->AddCircleFilled(c, Px(6.5f), IM_COL32(0, 0, 0, 200), 16);
        draw->PathArcTo(c, Px(5.0f), -1.5707964f, 1.5707964f, 12);
        draw->PathFillConvex(IM_COL32(255, 255, 255, 230));
        draw->AddCircle(c, Px(5.0f), IM_COL32(255, 255, 255, 230), 16, Px(1.2f));
      }
      // In use: a bar under it.
      const bool in_use = tile == own_.highway_image &&
                          (tile != kHighwayRandom || own_.highway_random_favorites == (gallery_.filter == 1));
      if (in_use) {
        const float bw = std::min(tile_w * 0.45f, Px(24.0f));
        FillRect(ImRect(ImVec2(r.GetCenter().x - bw * 0.5f, r.Max.y + Px(5.0f)),
                        ImVec2(r.GetCenter().x + bw * 0.5f, r.Max.y + Px(8.0f))),
                 col::kAccent, 1.5f);
      }
      if (state.focused) {
        StrokeRect(ImRect(ImVec2(r.Min.x - Px(3.0f), r.Min.y - Px(3.0f)), ImVec2(r.Max.x + Px(3.0f), r.Max.y + Px(3.0f))),
                   col::kFocus, 10.0f, 2.0f);
        focus_now = tile;
        focus_found = true;
      } else if (state.hovered) {
        StrokeRect(r, Fade(col::kFocus, 0.5f), 8.0f, 1.0f);
      }
      if (state.hovered) {
        hovered = tile;
        any_hovered = true;
      }
      // A or a click: use it (not a file that cannot be read).
      if (state.pressed && !(picture && picture->unreadable)) {
        if (tile == kHighwayRandom) {
          own_.highway_random_favorites = gallery_.filter == 1;
        } else if (!tile.empty()) {
          AddHighwayRecent(own_, tile);
        }
        own_.highway_image = tile;
        close = true;
        Changed();
      }
    }
    ImGui::Dummy(ImVec2(grid.GetWidth() - Px(14.0f),
                        float((int(tiles.size()) + columns - 1) / columns) * (tile_h + gap + Px(6.0f))));
    EndScroll();
    if (focus_found) {
      gallery_.focus = focus_now;
      gallery_.focus_valid = true;
    }
    gallery_.hovered = hovered;
    // The mouse's tile while the controller's focus does not show.
    gallery_.hovered_valid = any_hovered && !GImGui->NavCursorVisible;
    shown = gallery_.hovered_valid ? &gallery_.hovered : gallery_.focus_valid ? &gallery_.focus : nullptr;
    // The place shown in the title: that tile's, else the one in use.
    const std::string& place = shown ? *shown : own_.highway_image;
    const auto it = std::find(tiles.begin(), tiles.end(), place);
    gallery_.position = it == tiles.end() ? 0 : int(it - tiles.begin()) + 1;
  }

  // The tall preview of that tile.
  {
    FillRect(preview, IM_COL32(12, 10, 11, 255), 10.0f);
    std::string picture;
    if (shown && *shown == kHighwayRandom) {
      // Random: each picture of its pool for 3 seconds.
      std::vector<std::string> pool;
      for (const highway::Picture& p : list) {
        if (!p.unreadable && !p.no_preview && (gallery_.filter != 1 || IsHighwayFavorite(own_, p.name))) {
          pool.push_back(p.name);
        }
      }
      if (!pool.empty()) picture = pool[size_t(ImGui::GetTime() / 3.0) % pool.size()];
    } else if (shown) {
      picture = *shown;
    }
    const highway::Texture* texture = picture.empty() ? nullptr : pictures.Large(picture);
    if (highway_game_->Ready()) {
      ImGui::GetWindowDrawList()->PushClipRect(preview.Min, preview.Max, true);
      DrawHighway(preview, texture, HighwayLook(texture ? std::string_view(picture) : std::string_view()), 10.0f);
      ImGui::GetWindowDrawList()->PopClipRect();
    }
    StrokeRect(preview, col::kHairline, 10.0f);
  }

  // The line about it: its name, size, favorite and darkening; or what Original and Random are.
  if (shown) {
    const float iy = card.Max.y - info_height - Px(4.0f);
    std::string name, rest;
    ImU32 rest_color = col::kTextMuted;
    if (shown->empty()) {
      name = gt().highway_original;
      rest = std::string(" \xC2\xB7 ") + gt().gallery_original;
    } else if (*shown == kHighwayRandom) {
      name = gt().highway_random;
      rest = std::string(" \xC2\xB7 ") + (gallery_.filter == 1 ? gt().gallery_random_favorites : gt().gallery_random_all);
    } else {
      name = *shown;
      const int at = pictures.Find(*shown);
      const highway::Picture* p = at >= 0 ? &list[size_t(at)] : nullptr;
      if (p && p->unreadable) {
        rest = std::string(" \xC2\xB7 ") + gt().gallery_unreadable;
        rest_color = col::kError;
      } else if (p && p->no_preview) {
        rest = std::string(" \xC2\xB7 ") + gt().gallery_no_preview;
      } else {
        if (p && p->width) rest += " \xC2\xB7 " + std::to_string(p->width) + " \xC3\x97 " + std::to_string(p->height);
        if (IsHighwayFavorite(own_, *shown)) rest += std::string(" \xC2\xB7 ") + gt().gallery_favorite;
        const std::string own_dim = HighwayImageDim(own_, *shown);
        char dim[96];
        std::snprintf(dim, sizeof(dim), gt().gallery_dim,
                      own_dim.empty() ? (std::string(gt().gallery_dim_as_all) + " (" + DimName(t_, gt(), own_.highway_dim) + ")").c_str()
                                      : DimName(t_, gt(), own_dim).c_str());
        rest += std::string(" \xC2\xB7 ") + dim;
      }
    }
    const float x = card.Min.x + pad;
    const float max = card.GetWidth() - pad * 2;
    const std::string name_shown = Ellipsize(kInfoBold, name, max * 0.5f);
    DrawLabel(kInfoBold, ImVec2(x, iy), col::kText, name_shown, info_height);
    const float nx = x + MeasureText(kInfoBold, name_shown).x;
    DrawLabel(kInfo, ImVec2(nx, iy), rest_color, Ellipsize(kInfo, rest, x + max - nx), info_height);
  }

  // X: a favorite; Y: its own darkening (as every picture's, off, automatic, 90 % to 40 %); B: closed unchanged.
  if (!first && shown) {
    const std::string tile = *shown;
    const bool picture = !tile.empty() && tile != kHighwayRandom && pictures.Find(tile) >= 0;
    if (picture && ButtonPressed(PadButton::kX)) {
      ToggleHighwayFavorite(own_, tile);
      Changed();
    }
    if (picture && ButtonPressed(PadButton::kY)) {
      const std::string current = HighwayImageDim(own_, tile);
      std::vector<std::string> cycle = {""};
      for (const char* value : kHighwayDims) cycle.push_back(value);
      auto it = std::find(cycle.begin(), cycle.end(), current);
      const size_t next = it == cycle.end() ? 0 : (size_t(it - cycle.begin()) + 1) % cycle.size();
      SetHighwayImageDim(own_, tile, cycle[next]);
      Changed();
    }
  }
  if (!first && (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false))) {
    close = true;
  }
  if (close) {
    gallery_ = HighwayGalleryState{.rect = gallery_.rect};
    ImGui::CloseCurrentPopup();
    // Back on the Image row.
    if (settings_row_focus_) RequestFocus(settings_row_focus_, gamepad_used_ || SDL_HasGamepad());
  }
  ImGui::EndPopup();
  ImGui::PopStyleVar(4);
}

namespace {

// A picture's file name as the gallery shows it: no extension, and an imported one's game apart ("GH Van Halen - Rock.png":
// "Rock", "VAN HALEN").
void SplitPictureName(const std::string& file, std::string& name, std::string& game) {
  name = file;
  game.clear();
  if (const size_t dot = name.rfind('.'); dot != std::string::npos) name = name.substr(0, dot);
  if (const size_t dash = name.find(" - "); dash != std::string::npos && name.rfind("GH ", 0) == 0) {
    game = name.substr(3, dash - 3);
    name = name.substr(dash + 3);
  }
}

// A chip on a picture: dark glass, mono capitals.
float PictureChip(float x, float cy, std::string_view text, ImU32 fill, ImU32 color) {
  constexpr Type kChip{Font::kMonoBold, 11, 0.12f};
  const std::string upper = Upper(text);
  const float w = MeasureText(kChip, upper).x + Px(14.0f);
  const float h = LineHeight(kChip) + Px(6.0f);
  FillRect(ImRect(ImVec2(x, cy - h * 0.5f), ImVec2(x + w, cy + h * 0.5f)), fill, 6.0f);
  LabelMid(kChip, x + Px(7.0f), cy, color, upper);
  return w;
}

}  // namespace

std::string GuitarHero::ShownHighwayPicture() const {
  std::string picture = kHighwayPictures ? own_.highway_image : std::string();
  if (picture == kHighwayRandom) {
    std::vector<std::string> pool;
    for (const highway::Picture& p : highway_pictures_->List()) {
      if (!p.unreadable && !p.no_preview && !IsHighwayHidden(own_, p.name) &&
          (!own_.highway_random_favorites || IsHighwayFavorite(own_, p.name))) {
        pool.push_back(p.name);
      }
    }
    picture = pool.empty() ? std::string() : pool[size_t(ImGui::GetTime() / 3.0) % pool.size()];
  } else if (!picture.empty() && (highway_pictures_->Find(picture) < 0 || IsHighwayHidden(own_, picture))) {
    picture.clear();
  }
  return picture;
}

void GuitarHero::HighwayPreviewBoard(const ImRect& rect) {
  // The card: the highway, "PREVIEW" (the approximation says so) and the picture's name above, the note under it.
  FillRect(rect, Hex(0x0B0807, 200), 22.0f);
  StrokeRect(rect, Hex(0xFFFFFF, 22), 22.0f);
  const ImRect area(ImVec2(rect.Min.x + Px(20.0f), rect.Min.y + Px(56.0f)), ImVec2(rect.Max.x - Px(20.0f), rect.Max.y - Px(game::kHighwayScene.drawn ? 42.0f : 8.0f)));
  const std::string picture = ShownHighwayPicture();
  const highway::Texture* texture = picture.empty() ? nullptr : highway_pictures_->Large(picture);
  ImDrawList* draw = ImGui::GetWindowDrawList();
  if (highway_game_->Failed() || GameFilesFolder(exe_dir_).empty()) {
    DrawParagraph(Type{Font::kUiRegular, 18}, ImVec2(area.Min.x + Px(20.0f), area.GetCenter().y - Px(10.0f)),
                  area.GetWidth() - Px(40.0f), 1.4f, ink::kWarmQuiet, gt().preview_no_game);
  } else {
    draw->PushClipRect(area.Min, area.Max, true);
    DrawHighway(area, texture, HighwayLook(texture ? std::string_view(picture) : std::string_view()), 14.0f);
    draw->PopClipRect();
  }
  PictureChip(rect.Min.x + Px(20.0f), rect.Min.y + Px(32.0f),
              game::kHighwayScene.drawn ? gt().preview_title : gt().gx_preview_kicker, Hex(0x000000, 150), ink::kWhite);
  {
    std::string name, game;
    if (own_.highway_image.empty() || !kHighwayPictures) {
      name = gt().highway_original;
    } else if (own_.highway_image == kHighwayRandom) {
      name = gt().highway_random;
    } else {
      SplitPictureName(own_.highway_image, name, game);
    }
    constexpr Type kChip{Font::kMonoBold, 11, 0.12f};
    const float w = MeasureText(kChip, Upper(name)).x + Px(14.0f);
    PictureChip(rect.Max.x - Px(20.0f) - w, rect.Min.y + Px(32.0f), name, Hex(0x000000, 150), ink::kWhite);
  }
  LabelMid(Type{Font::kUiRegular, 14}, rect.Min.x + Px(20.0f), rect.Max.y - Px(22.0f), ink::kWarmNote, gt().gx_preview_note);
}

bool GuitarHero::BoardOverlay(Page page, const ImRect& area) {
  if (page != Page::kModsHighway || (!gallery_.open && !gems_.open)) return false;
  HighwayPrepare();
  if (gems_.open) {
    GemColorsBoard(area);
  } else {
    HighwayGalleryBoard(area);
  }
  return true;
}

void GuitarHero::HighwayGalleryBoard(const ImRect& area) {
  constexpr const char* kPopup = "##highway_gallery_board";
  if (!gallery_.opened) ImGui::OpenPopup(kPopup);
  ImGui::SetNextWindowPos(area.Min);
  ImGui::SetNextWindowSize(area.GetSize());
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_PopupBorderSize, 0.0f);
  if (!ImGui::BeginPopup(kPopup, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBackground)) {
    ImGui::PopStyleVar(4);
    if (gallery_.opened) gallery_ = HighwayGalleryState{.rect = gallery_.rect};  // closed by a click outside it
    return;
  }
  ImGuiContext& g = *GImGui;
  ImDrawList* draw = ImGui::GetWindowDrawList();
  const bool first = !gallery_.opened;
  gallery_.opened = true;
  bool close = false;
  highway::Pictures& pictures = *highway_pictures_;
  const auto& list = pictures.List();
  const int favorites = FavoriteCount(own_, pictures);
  if (!first) {
    int filter = gallery_.filter;
    if (ButtonPressed(PadButton::kLB)) filter = (filter + 2) % 3;
    if (ButtonPressed(PadButton::kRB)) filter = (filter + 1) % 3;
    if (filter != gallery_.filter) {
      gallery_.filter = filter;
      gallery_.refocus = true;
    }
  }
  std::vector<std::string> tiles = Tiles(own_, pictures, gallery_.filter);
  const ImRect panel(ImVec2(area.Max.x - Px(508.0f), area.Min.y), area.Max);
  const float grid_right = panel.Min.x - Px(30.0f);

  // "HIGHWAY › IMAGE", "Gallery", and the lists in a pill: LB All · Favorites · Recent RB.
  constexpr Type kKicker{Font::kMonoBold, 13, 0.16f};
  constexpr Type kTitle{Font::kTitle, 44, -0.02f};
  DrawLabel(kKicker, ImVec2(area.Min.x, area.Min.y + Px(6.0f)), col::kAccent, Upper(gt().gx_gallery_kicker));
  DrawLabel(kTitle, ImVec2(area.Min.x, area.Min.y + Px(30.0f)), col::kText, gt().gx_gallery_title, Px(44.0f * 1.1f));
  {
    int recent = 0;
    for (const std::string& name : own_.highway_recent) recent += pictures.Find(name) >= 0 && !IsHighwayHidden(own_, name);
    int all = 2;
    for (const highway::Picture& p : list) all += IsHighwayHidden(own_, p.name) ? 0 : 1;
    const std::string labels[3] = {gt().gx_gallery_all, gt().gx_gallery_favorites, gt().gx_gallery_recent};
    const int counts[3] = {all, favorites, recent};
    constexpr Type kTab{Font::kUiSemiBold, 18};
    constexpr Type kTabOn{Font::kUiBold, 18};
    constexpr Type kCount{Font::kMono, 13};
    const float lb = KeyWidth(PadButton::kLB, KeyStyle::kBumper), rb = KeyWidth(PadButton::kRB, KeyStyle::kBumper);
    float widths[3];
    float total = Px(12.0f) + lb + Px(8.0f) + rb + Px(12.0f);
    for (int i = 0; i < 3; ++i) {
      widths[i] = MeasureText(i == gallery_.filter ? kTabOn : kTab, labels[i]).x + Px(10.0f) +
                  MeasureText(kCount, std::to_string(counts[i])).x + Px(36.0f);
      total += widths[i] + Px(4.0f);
    }
    const float cy = area.Min.y + Px(52.0f);
    const ImRect pill(ImVec2(grid_right - total, cy - Px(28.0f)), ImVec2(grid_right, cy + Px(28.0f)));
    FillRect(pill, Hex(0xFFFFFF, 12), kPill);
    StrokeRect(pill, Hex(0xFFFFFF, 20), kPill);
    float x = pill.Min.x + Px(12.0f);
    DrawKey(PadButton::kLB, x, cy, KeyStyle::kBumper);
    x += lb + Px(8.0f);
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    for (int i = 0; i < 3; ++i) {
      const ImRect tab(ImVec2(x, cy - Px(22.0f)), ImVec2(x + widths[i], cy + Px(22.0f)));
      ImGui::PushID(i);
      const ItemState state = Item("##list", tab);
      ImGui::PopID();
      const bool on = gallery_.filter == i;
      if (on) {
        FillRect(tab, ink::kWhite, kPill);
      } else if (state.hovered) {
        FillRect(tab, Hex(0xFFFFFF, 20), kPill);
      }
      LabelMid(on ? kTabOn : kTab, tab.Min.x + Px(18.0f), cy, on ? ink::kOnWhite : ink::kTab, labels[i]);
      LabelMid(kCount, tab.Min.x + Px(18.0f) + MeasureText(on ? kTabOn : kTab, labels[i]).x + Px(10.0f), cy + Px(1.0f),
               on ? Hex(0x0A1018, 160) : ink::kWarmOff, std::to_string(counts[i]));
      if (state.pressed && !on) {
        gallery_.filter = i;
        gallery_.refocus = true;
        tiles = Tiles(own_, pictures, i);
      }
      x = tab.Max.x + Px(4.0f);
    }
    ImGui::PopItemFlag();
    DrawKey(PadButton::kRB, x + Px(4.0f), cy, KeyStyle::kBumper);
  }

  // The tiles: six a row, each its picture (Original's the game's own highway, Random a shuffle), its name, a star for a
  // favorite, "IN USE" on the one in use, an imported one's game.
  const float foot_h = Px(40.0f);
  const ImRect grid(ImVec2(area.Min.x, area.Min.y + Px(98.0f)), ImVec2(grid_right + Px(12.0f), area.Max.y - foot_h));
  const std::string* shown = nullptr;
  if (tiles.empty()) {
    const char* title = gallery_.filter == 1 ? gt().gallery_no_favorites_title
                        : gallery_.filter == 2 ? gt().gallery_no_recent_title
                                               : gt().gallery_empty_title;
    const char* text = gallery_.filter == 1 ? gt().gallery_no_favorites
                       : gallery_.filter == 2 ? gt().gallery_no_recent
                                              : gt().gallery_empty;
    float ey = grid.Min.y + Px(40.0f);
    ey += DrawParagraph(Type{Font::kUiBold, 24}, ImVec2(grid.Min.x, ey), grid.GetWidth(), 1.2f, col::kText, title) + Px(8.0f);
    ey += DrawParagraph(Type{Font::kUiRegular, 18}, ImVec2(grid.Min.x, ey), grid.GetWidth(), 1.45f, ink::kWarmQuiet, text) +
          Px(22.0f);
    PillSpec spec = SoftPill(PadButton::kA);
    spec.has_key = false;
    spec.height = 46.0f;
    spec.font = 17.0f;
    spec.pad = 22.0f;
    const char* label = gallery_.filter == 0 ? gt().gallery_open_folder : t_.see_all;
    if (PillButton("##gallery_empty", ImVec2(grid.Min.x, ey), spec, label).pressed) {
      if (gallery_.filter == 0) {
        std::error_code ec;
        std::filesystem::create_directories(highway::PathFromUtf8(own_.highway_folder), ec);
        OpenFolder(highway::PathFromUtf8(own_.highway_folder));
      } else {
        gallery_.filter = 0;
        gallery_.refocus = true;
      }
    }
    if (first || gallery_.refocus) {
      RequestFocus(ImGui::GetItemID(), gamepad_used_ || SDL_HasGamepad());
      gallery_.refocus = false;
    }
  } else {
    BeginScroll("##gallery_board_tiles", grid);
    const ImVec2 origin = ImGui::GetCursorScreenPos();
    // As many columns as tiles about 140 dp wide fit (a wide window has more, not wider ones), each picture as tall as
    // a highway's strip (the design's 122 x 200), so that the pictures are not stretched.
    const float gap = Px(14.0f);
    const float avail = grid_right - grid.Min.x - Px(2.0f);
    const int kColumns = std::max(3, int((avail + gap) / (Px(140.0f) + gap)));
    const float tile_w = std::floor((avail - gap * float(kColumns - 1)) / float(kColumns));
    const float pic_h = std::floor((tile_w - Px(16.0f)) * 1.64f);
    const float tile_h = pic_h + Px(54.0f);
    std::string want = gallery_.focus;
    if (gallery_.refocus || !gallery_.focus_valid || std::find(tiles.begin(), tiles.end(), want) == tiles.end()) {
      want = std::find(tiles.begin(), tiles.end(), own_.highway_image) != tiles.end() ? own_.highway_image : tiles.front();
    }
    const bool give_focus = first || gallery_.refocus;
    gallery_.refocus = false;
    const highway::Texture& original = highway_game_->Get(highway::Part::kHighway);
    std::string focus_now, hovered;
    bool focus_found = false, any_hovered = false;
    for (size_t i = 0; i < tiles.size(); ++i) {
      const std::string& tile = tiles[i];
      const int column = int(i) % kColumns, row = int(i) / kColumns;
      const ImRect r(ImVec2(origin.x + Px(1.0f) + float(column) * (tile_w + gap), origin.y + Px(4.0f) + float(row) * (tile_h + gap)),
                     ImVec2(origin.x + Px(1.0f) + float(column) * (tile_w + gap) + tile_w,
                            origin.y + Px(4.0f) + float(row) * (tile_h + gap) + tile_h));
      ImGui::PushID(int(i));
      if (give_focus && tile == want) ImGui::SetKeyboardFocusHere();
      const ItemState state = Item("##tile", r);
      ImGui::PopID();
      const int at = tile.empty() || tile == kHighwayRandom ? -1 : pictures.Find(tile);
      const highway::Picture* picture = at >= 0 ? &list[size_t(at)] : nullptr;
      ImDrawList* draw = ImGui::GetWindowDrawList();  // the tiles' list: clipped with them
      const bool in_use = tile == own_.highway_image &&
                          (tile != kHighwayRandom || own_.highway_random_favorites == (gallery_.filter == 1));
      FillRect(r, Hex(0xFFFFFF, state.focused || state.hovered ? 14 : 8), 14.0f);
      if (in_use) {
        StrokeRect(r, col::kAccent, 14.0f, 2.0f);
      } else if (state.focused) {
        StrokeRect(r, Hex(0xFFFFFF, 220), 14.0f, 2.0f);
      }
      if (state.focused && in_use) {
        StrokeRect(ImRect(ImVec2(r.Min.x - Px(4.0f), r.Min.y - Px(4.0f)), ImVec2(r.Max.x + Px(4.0f), r.Max.y + Px(4.0f))),
                   Hex(0xFFFFFF, 200), 17.0f, 2.0f);
      }
      const ImRect pic(ImVec2(r.Min.x + Px(8.0f), r.Min.y + Px(8.0f)), ImVec2(r.Max.x - Px(8.0f), r.Min.y + Px(8.0f) + pic_h));
      std::string name, game;
      if (tile.empty()) {
        name = gt().highway_original;
        if (original.id) DrawRoundedTexture(original.id, pic, 10.0f);
        else FillRect(pic, Hex(0x2A1C14), 10.0f);
      } else if (tile == kHighwayRandom) {
        name = gt().highway_random;
        FillRect(pic, Hex(0x1C1210), 10.0f);
        DrawIconSvg("gx_shuffle",
                    "<path d='M2 18h1.4c1.3 0 2.5-.6 3.3-1.7l6.1-8.6c.7-1.1 2-1.7 3.3-1.7H22'/><path d='m18 2 4 4-4 4'/>"
                    "<path d='M2 6h1.9c1.5 0 2.9.9 3.6 2.2'/><path d='M22 18h-5.9c-1.3 0-2.6-.7-3.3-1.8l-.5-.8'/>"
                    "<path d='m18 14 4 4-4 4'/>",
                    ImVec2(pic.GetCenter().x - Px(20.0f), pic.GetCenter().y - Px(20.0f)), 40.0f, col::kAccent, 2.0f);
      } else {
        SplitPictureName(tile, name, game);
        if (picture && picture->thumbnail.id) {
          DrawRoundedTexture(picture->thumbnail.id, pic, 10.0f);
        } else {
          FillRect(pic, Hex(0xFFFFFF, 18), 10.0f);
          if (picture && picture->no_preview) {
            LabelMid(Type{Font::kMonoBold, 14}, pic.GetCenter().x - Px(14.0f), pic.GetCenter().y, ink::kWarmQuiet, "TGA");
          }
        }
        if (picture && picture->unreadable) {
          StrokeRect(pic, ink::kRed, 10.0f, 2.0f);
          DrawIcon(Icon::kAlert, ImVec2(pic.GetCenter().x - Px(11.0f), pic.GetCenter().y - Px(11.0f)), 22.0f, ink::kRed);
        }
        if (!game.empty()) PictureChip(pic.Min.x + Px(8.0f), pic.Min.y + Px(16.0f), game, Hex(0x000000, 170), ink::kYellow);
        if (IsHighwayFavorite(own_, tile)) {
          const ImVec2 c(pic.Max.x - Px(16.0f), pic.Min.y + Px(16.0f));
          draw->AddCircleFilled(c, Px(13.0f), Hex(0x000000, 170), 24);
          DrawStar(c, Px(8.0f), kStarColor);
        }
        if (!HighwayImageDim(own_, tile).empty()) {
          const ImVec2 c(pic.Min.x + Px(16.0f), pic.Max.y - Px(16.0f) - (in_use ? Px(26.0f) : 0.0f));
          draw->AddCircleFilled(c, Px(7.5f), IM_COL32(0, 0, 0, 200), 16);
          draw->PathArcTo(c, Px(6.0f), -1.5707964f, 1.5707964f, 12);
          draw->PathFillConvex(IM_COL32(255, 255, 255, 230));
        }
      }
      if (in_use) PictureChip(pic.Min.x + Px(8.0f), pic.Max.y - Px(16.0f), gt().gx_in_use, col::kAccent, col::kOnAccent);
      constexpr Type kName{Font::kUiSemiBold, 16};
      LabelMid(kName, r.Min.x + Px(10.0f), pic.Max.y + Px(22.0f), col::kText, Ellipsize(kName, name, r.GetWidth() - Px(16.0f)));
      if (state.focused) {
        focus_now = tile;
        focus_found = true;
      }
      if (state.hovered) {
        hovered = tile;
        any_hovered = true;
      }
      if (state.pressed && !(picture && picture->unreadable)) {
        if (tile == kHighwayRandom) {
          own_.highway_random_favorites = gallery_.filter == 1;
        } else if (!tile.empty()) {
          AddHighwayRecent(own_, tile);
        }
        own_.highway_image = tile;
        close = true;
        Changed();
      }
    }
    ImGui::SetCursorScreenPos(origin);
    ImGui::Dummy(ImVec2(grid_right - grid.Min.x, float((int(tiles.size()) + kColumns - 1) / kColumns) * (tile_h + gap) + Px(10.0f)));
    FadeScrollEnd(grid, grid);
    EndScroll();
    if (focus_found) {
      gallery_.focus = focus_now;
      gallery_.focus_valid = true;
    }
    gallery_.hovered = hovered;
    gallery_.hovered_valid = any_hovered && !g.NavCursorVisible;
    shown = gallery_.hovered_valid ? &gallery_.hovered : gallery_.focus_valid ? &gallery_.focus : nullptr;
  }
  LabelMid(Type{Font::kUiRegular, 16}, area.Min.x + Px(6.0f), area.Max.y - foot_h * 0.5f, ink::kWarmNote,
           Ellipsize(Type{Font::kUiRegular, 16}, gt().gx_gallery_foot, grid_right - area.Min.x));

  // The panel: the picture and the highway with it, its name and star, where it comes from, its own darkening; the keys.
  ui::DrawPanel(panel, 24.0f);
  const ImRect inner(ImVec2(panel.Min.x + Px(28.0f), panel.Min.y + Px(28.0f)), ImVec2(panel.Max.x - Px(28.0f), panel.Max.y - Px(26.0f)));
  const std::string tile = shown ? *shown : own_.highway_image;
  const bool is_picture = !tile.empty() && tile != kHighwayRandom && pictures.Find(tile) >= 0;
  {
    const float h = Px(400.0f);
    const float w = (inner.GetWidth() - Px(16.0f)) * 0.5f;
    const ImRect left(ImVec2(inner.Min.x, inner.Min.y), ImVec2(inner.Min.x + w, inner.Min.y + h));
    const ImRect right(ImVec2(left.Max.x + Px(16.0f), inner.Min.y), ImVec2(inner.Max.x, inner.Min.y + h));
    std::string shown_picture;
    if (tile == kHighwayRandom) {
      std::vector<std::string> pool;
      for (const highway::Picture& p : list) {
        if (!p.unreadable && !p.no_preview && !IsHighwayHidden(own_, p.name) &&
            (gallery_.filter != 1 || IsHighwayFavorite(own_, p.name))) {
          pool.push_back(p.name);
        }
      }
      if (!pool.empty()) shown_picture = pool[size_t(ImGui::GetTime() / 3.0) % pool.size()];
    } else if (is_picture) {
      shown_picture = tile;
    }
    const highway::Texture* texture = shown_picture.empty() ? nullptr : pictures.Large(shown_picture);
    FillRect(left, Hex(0x140E0C), 12.0f);
    if (texture && texture->id) {
      DrawRoundedTexture(texture->id, left, 12.0f);
    } else if (tile.empty()) {
      const highway::Texture& original = highway_game_->Get(highway::Part::kHighway);
      if (original.id) DrawRoundedTexture(original.id, left, 12.0f);
    }
    FillRect(right, Hex(0x140E0C), 12.0f);
    if (highway_game_->Ready()) {
      draw->PushClipRect(right.Min, right.Max, true);
      DrawHighway(right, texture, HighwayLook(texture ? std::string_view(shown_picture) : std::string_view()), 12.0f);
      draw->PopClipRect();
    }
    PictureChip(left.Min.x + Px(10.0f), left.Min.y + Px(20.0f), gt().gx_gallery_picture, Hex(0x000000, 160), ink::kWhite);
    PictureChip(right.Min.x + Px(10.0f), right.Min.y + Px(20.0f), gt().gx_gallery_on_highway, Hex(0x000000, 160), ink::kWhite);
    float y = left.Max.y + Px(24.0f);
    std::string name, game;
    if (tile.empty()) {
      name = gt().highway_original;
    } else if (tile == kHighwayRandom) {
      name = gt().highway_random;
    } else {
      SplitPictureName(tile, name, game);
    }
    constexpr Type kName{Font::kTitle, 34, -0.01f};
    const std::string name_shown = Ellipsize(kName, name, inner.GetWidth() - Px(40.0f));
    DrawLabel(kName, ImVec2(inner.Min.x, y), col::kText, name_shown);
    if (is_picture && IsHighwayFavorite(own_, tile)) {
      DrawStar(ImVec2(inner.Min.x + MeasureText(kName, name_shown).x + Px(18.0f), y + LineHeight(kName) * 0.55f), Px(9.0f),
               kStarColor);
    }
    y += LineHeight(kName) + Px(4.0f);
    std::string source = tile.empty() ? gt().gallery_original
                         : tile == kHighwayRandom ? (gallery_.filter == 1 ? gt().gallery_random_favorites : gt().gallery_random_all)
                         : game.empty()        ? std::string(gt().gx_gallery_your_folder)
                         : game == "World Tour" ? std::string("Guitar Hero World Tour")
                                                : std::string("Guitar Hero: ") + game;
    DrawLabel(Type{Font::kUiRegular, 17}, ImVec2(inner.Min.x, y), ink::kWarmQuiet,
              Ellipsize(Type{Font::kUiRegular, 17}, source, inner.GetWidth()));
    y += Px(36.0f);
    if (is_picture) {
      const std::string own_dim = HighwayImageDim(own_, tile);
      const std::string value = own_dim.empty() ? std::string(gt().gallery_dim_as_all) + " (" + DimName(t_, gt(), own_.highway_dim) + ")"
                                                : DimName(t_, gt(), own_dim);
      PanelFact(inner, y, gt().gx_gallery_own_dim, value);
    }
  }
  // The keys: A use, X favorite, Y darkening, B close; each a click too.
  {
    const float top = inner.Max.y - Px(96.0f);
    FillRect(ImRect(ImVec2(inner.Min.x, top - Px(14.0f)), ImVec2(inner.Max.x, top - Px(14.0f) + Snap(Px(1.0f)))), Hex(0xFFFFFF, 20));
    constexpr Type kKey{Font::kUiSemiBold, 18};
    const bool favorite = is_picture && IsHighwayFavorite(own_, tile);
    struct KeyLine {
      PadButton key;
      const char* label;
      bool enabled;
    };
    const KeyLine keys[4] = {{PadButton::kA, gt().hint_use, !tile.empty() || tiles.size() > 0},
                             {PadButton::kX, favorite ? gt().gx_unfavorite : gt().gx_favorite, is_picture},
                             {PadButton::kY, gt().hint_dim, is_picture},
                             {PadButton::kB, t_.close, true}};
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    for (int k = 0; k < 4; ++k) {
      const float x = inner.Min.x + (k % 2 ? inner.GetWidth() * 0.5f : 0.0f);
      const float cy = top + Px(16.0f) + float(k / 2) * Px(48.0f);
      const float w = KeyWidth(keys[k].key, KeyStyle::kHint, 30.0f) + Px(12.0f) + MeasureText(kKey, keys[k].label).x;
      const ImRect hit(ImVec2(x - Px(4.0f), cy - Px(19.0f)), ImVec2(x + w + Px(6.0f), cy + Px(19.0f)));
      ImGui::PushID(k);
      const ItemState state = Item("##key", hit, keys[k].enabled);
      ImGui::PopID();
      if (state.hovered) FillRect(hit, Hex(0xFFFFFF, 10), 10.0f);
      DrawKey(keys[k].key, x, cy, keys[k].enabled ? KeyStyle::kHint : KeyStyle::kOff, 30.0f);
      LabelMid(kKey, x + KeyWidth(keys[k].key, KeyStyle::kHint, 30.0f) + Px(12.0f), cy,
               keys[k].enabled ? col::kText : ink::kWarmOff, keys[k].label);
      if (state.pressed) {
        if (k == 0 && shown) {
          if (tile == kHighwayRandom) {
            own_.highway_random_favorites = gallery_.filter == 1;
          } else if (!tile.empty()) {
            AddHighwayRecent(own_, tile);
          }
          own_.highway_image = tile;
          Changed();
          close = true;
        } else if (k == 1) {
          ToggleHighwayFavorite(own_, tile);
          Changed();
        } else if (k == 2) {
          const std::string current = HighwayImageDim(own_, tile);
          std::vector<std::string> cycle = {""};
          for (const char* value : kHighwayDims) cycle.push_back(value);
          auto it = std::find(cycle.begin(), cycle.end(), current);
          SetHighwayImageDim(own_, tile, cycle[it == cycle.end() ? 0 : (size_t(it - cycle.begin()) + 1) % cycle.size()]);
          Changed();
        } else if (k == 3) {
          close = true;
        }
      }
    }
    ImGui::PopItemFlag();
  }

  // X: a favorite; Y: its own darkening; B: closed unchanged.
  if (!first && shown && is_picture) {
    if (ButtonPressed(PadButton::kX)) {
      ToggleHighwayFavorite(own_, tile);
      Changed();
    }
    if (ButtonPressed(PadButton::kY)) {
      const std::string current = HighwayImageDim(own_, tile);
      std::vector<std::string> cycle = {""};
      for (const char* value : kHighwayDims) cycle.push_back(value);
      auto it = std::find(cycle.begin(), cycle.end(), current);
      SetHighwayImageDim(own_, tile, cycle[it == cycle.end() ? 0 : (size_t(it - cycle.begin()) + 1) % cycle.size()]);
      Changed();
    }
  }
  if (!first && (ImGui::IsKeyPressed(ImGuiKey_Escape, false) || ImGui::IsKeyPressed(ImGuiKey_GamepadFaceRight, false))) {
    close = true;
  }
  if (close) {
    gallery_ = HighwayGalleryState{.rect = gallery_.rect};
    ImGui::CloseCurrentPopup();
    if (settings_row_focus_) RequestFocus(settings_row_focus_, gamepad_used_ || SDL_HasGamepad());
  }
  ImGui::EndPopup();
  ImGui::PopStyleVar(4);
}

}  // namespace launcher
