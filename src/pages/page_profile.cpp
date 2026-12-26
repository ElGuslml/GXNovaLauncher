// The profiles in the launcher (app.h, profile_store.h): the first profile's dialog when the store has none, and this
// installation's saves from before the profiles copied into the current profile, with a dialog when the profile
// already has saves of the game (GXNova's redesign: WoR-Perfil-PrimerPerfil and WoR-Perfil-Migracion); what the profile
// pages draw with (the avatars, their pickers).

#include "app.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#ifdef _WIN32
#define SECURITY_WIN32
#include <security.h>
#else
#include <pwd.h>
#include <unistd.h>
#endif

#include <SDL3/SDL_dialog.h>

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>

#include "game.h"
#include "launcher_log.h"
#include "launcher_version.h"
#include "pages.h"
#include "profile_art.h"
#include "ui/board.h"
#include "ui/gfx.h"

namespace launcher {

using namespace ui;

namespace {

// A photo's side in pixels, in the profile's folder (avatar.png).
constexpr int kPhotoSize = 256;

std::string ToUtf8(std::wstring_view text) {
  if (text.empty()) {
    return {};
  }
  int size = WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), nullptr, 0, nullptr, nullptr);
  std::string out(size_t(size), '\0');
  WideCharToMultiByte(CP_UTF8, 0, text.data(), int(text.size()), out.data(), size, nullptr, nullptr);
  return out;
}

std::string PathUtf8(const std::filesystem::path& path) {
  std::u8string text = path.u8string();
  return std::string(reinterpret_cast<const char*>(text.data()), text.size());
}

// The Windows user's name for the first profile: the display name ("Gustavo Garcia"), else the account's.
#ifdef _WIN32
std::string WindowsUserName() {
  wchar_t name[256];
  ULONG size = ULONG(std::size(name));
  if (GetUserNameExW(NameDisplay, name, &size) && size > 0 && name[0]) {
    return ToUtf8(name);
  }
  DWORD account = DWORD(std::size(name));
  if (GetUserNameW(name, &account) && name[0]) {
    return ToUtf8(name);
  }
  return {};
}
#else
std::string WindowsUserName() {
  const passwd* user = getpwuid(getuid());
  if (!user) return {};
  // The whole name, before the first comma (the rest is an address), or else the account's.
  const std::string name = user->pw_gecos ? std::string(user->pw_gecos).substr(0, std::string(user->pw_gecos).find(',')) : "";
  return !name.empty() ? name : user->pw_name ? user->pw_name : "";
}
#endif

// A dialog's card, `height` pixels high, 150 dp from the window's top (or centred, when it is too tall for that).
ImRect DialogCard(const ImRect& window, float width_dp, float height, float top_dp) {
  const float half = Px(width_dp) * 0.5f;
  const float top = std::min(Px(top_dp), std::max(0.0f, (window.GetHeight() - height) * 0.5f));
  ImRect card(Snap(ImVec2(window.GetCenter().x - half, window.Min.y + top)),
              Snap(ImVec2(window.GetCenter().x + half, window.Min.y + top + height)));
  DrawShadow(card, 28.0f, 40.0f, 120.0f, Hex(0x000000, 179));
  FillRect(card, Hex(0x0F0C0D, 247), 28.0f);
  StrokeRect(card, Hex(0xFFFFFF, 31), 28.0f);
  return card;
}

// An avatar tile's measures (dp), by its disc.
struct TileLook {
  float pad, gap, font, radius, between;
};
TileLook LookOf(float disc) { return disc >= 90.0f ? TileLook{10, 8, 14, 20, 14} : TileLook{8, 6, 13, 18, 12}; }

}  // namespace

ImU32 ProfileColor(int index) {
  uint32_t rgb = profiles::kColors[size_t(std::clamp(index, 0, int(profiles::kColors.size()) - 1))];
  return IM_COL32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, 0xFF);
}

std::vector<std::string> SplitNames(const char* list, size_t count) {
  std::vector<std::string> names;
  std::string text = list;
  size_t at = 0;
  while (names.size() < count) {
    size_t comma = text.find(',', at);
    names.push_back(text.substr(at, comma == std::string::npos ? std::string::npos : comma - at));
    if (comma == std::string::npos) break;
    at = comma + 1;
  }
  names.resize(count);
  return names;
}

std::string Capitalized(std::string text) {
  if (!text.empty()) text[0] = char(std::toupper(static_cast<unsigned char>(text[0])));
  return text;
}

void DrawAvatarDisc(const ImRect& disc, std::string_view avatar, ImTextureID photo, ImU32 ring, float ring_dp) {
  ImDrawList* draw = ImGui::GetWindowDrawList();
  const ImVec2 center = disc.GetCenter();
  const float radius = disc.GetWidth() * 0.5f;
  const uint32_t back = profiles::kAvatarDisc;
  draw->AddCircleFilled(center, radius, IM_COL32((back >> 16) & 0xFF, (back >> 8) & 0xFF, back & 0xFF, 0xFF), 96);
  const float inset = Px(ring_dp);
  if (avatar == profiles::kPhoto && photo != ImTextureID_Invalid) {
    DrawTexture(photo, ImRect(ImVec2(disc.Min.x + inset, disc.Min.y + inset), ImVec2(disc.Max.x - inset, disc.Max.y - inset)), true);
  } else {
    const profiles::Avatar* known = profiles::FindAvatar(avatar);
    if (!known && avatar != profiles::kPhoto) known = &profiles::kAvatars[0];
    const float side = disc.GetWidth() * 0.78f;
    const ImRect art(ImVec2(center.x - side * 0.5f, center.y - side * 0.5f), ImVec2(center.x + side * 0.5f, center.y + side * 0.5f));
    DrawSvg(known ? known->key : "photo", known ? known->body : profiles::kPhotoPlaceholder, 64.0f, art, false);
  }
  draw->AddCircle(center, radius - inset * 0.5f, ring, 96, inset);
}

void FieldLabel(ImVec2 pos, float width, std::string_view title, std::string_view count) {
  constexpr Type kTitle{Font::kUiBold, 16};
  constexpr Type kOptional{Font::kUiMedium, 16};
  constexpr Type kCount{Font::kMono, 14};
  // What is in parentheses ("(optional)") is written faint.
  const size_t paren = title.find(" (");
  const std::string_view word = title.substr(0, paren);
  DrawLabel(kTitle, pos, col::kText, word);
  if (paren != std::string_view::npos) {
    DrawLabel(kOptional, ImVec2(pos.x + MeasureText(kTitle, word).x, pos.y), ink::kWarmNote, title.substr(paren));
  }
  if (!count.empty()) {
    DrawLabel(kCount, ImVec2(pos.x + width - MeasureText(kCount, count).x, pos.y), ink::kWarmNote, count, LineHeight(kTitle));
  }
}

float AvatarPickerHeight(float disc) {
  const TileLook look = LookOf(disc);
  return Px(6.0f + look.pad * 2.0f + disc + look.gap) + LineHeight(Type{Font::kUiBold, look.font});
}

int AvatarPicker(const char* id, ImVec2 pos, float disc, int selected, ImTextureID photo, const Texts& t) {
  int pressed = -1;
  ImDrawList* draw = ImGui::GetWindowDrawList();
  const TileLook look = LookOf(disc);
  const Type name_type{Font::kUiBold, look.font};
  const float width = Px(disc + look.pad * 2.0f + 6.0f);
  const float height = AvatarPickerHeight(disc);
  const std::vector<std::string> names = SplitNames(t.avatar_names, profiles::kAvatars.size());
  ImGui::PushID(id);
  for (size_t i = 0; i <= profiles::kAvatars.size(); ++i) {
    const bool is_photo = i == profiles::kAvatars.size();
    const float x = pos.x + float(i) * (width + Px(look.between));
    const ImRect tile(ImVec2(x, pos.y), ImVec2(x + width, pos.y + height));
    ImGui::PushID(int(i));
    ItemState state = Item("##avatar", tile);
    ImGui::PopID();
    const bool on = is_photo ? selected < 0 : selected == int(i);
    FillRect(tile, on ? Fade(col::kAccent, 0.12f) : Hex(0xFFFFFF, state.hovered ? 23 : 10), look.radius);
    if (on) StrokeRect(tile, col::kAccent, look.radius, 3.0f);
    const float cx = tile.GetCenter().x;
    const ImRect circle(ImVec2(cx - Px(disc * 0.5f), tile.Min.y + Px(3.0f + look.pad)),
                        ImVec2(cx + Px(disc * 0.5f), tile.Min.y + Px(3.0f + look.pad + disc)));
    if (!is_photo) {
      DrawAvatarDisc(circle, profiles::kAvatars[i].key, ImTextureID_Invalid, Hex(0x383130), 3.0f);
    } else if (photo != ImTextureID_Invalid) {
      DrawAvatarDisc(circle, profiles::kPhoto, photo, Hex(0x383130), 3.0f);
    } else {
      DashedRect(circle, Hex(0xFFFFFF, state.hovered ? 128 : 77), disc * 0.5f, 5.0f, 4.0f, 2.0f);
      const float icon = disc >= 90.0f ? 34.0f : 28.0f;
      DrawIcon(Icon::kCamera, ImVec2(cx - Px(icon * 0.5f), circle.GetCenter().y - Px(icon * 0.5f)), icon, ink::kWarm, 1.8f);
    }
    // The name, smaller where it does not fit (another language's "Upload a photo").
    const std::string name = is_photo ? std::string(t.profile_photo) : names[i];
    Type type = name_type;
    while (type.size > 10.0f && MeasureText(type, name).x > width - Px(8.0f)) type.size -= 1.0f;
    const std::string shown = Ellipsize(type, name, width - Px(8.0f));
    DrawLabel(type, ImVec2(cx - MeasureText(type, shown).x * 0.5f, circle.Max.y + Px(look.gap)), col::kText, shown, LineHeight(name_type));
    if (state.focused) FocusHalo(tile, look.radius, 3.0f, 3.0f);
    if (state.pressed) pressed = int(i);
  }
  ImGui::PopID();
  (void)draw;
  return pressed;
}

int ColorPicker(const char* id, ImVec2 pos, float size, float gap, int selected) {
  int pressed = -1;
  ImDrawList* draw = ImGui::GetWindowDrawList();
  const float side = Px(size);
  ImGui::PushID(id);
  for (size_t i = 0; i < profiles::kColors.size(); ++i) {
    const float x = pos.x + float(i) * (side + Px(gap));
    const ImRect r(ImVec2(x, pos.y), ImVec2(x + side, pos.y + side));
    ImGui::PushID(int(i));
    ItemState state = Item("##color", r);
    ImGui::PopID();
    const ImU32 color = state.hovered ? Brighten(ProfileColor(int(i))) : ProfileColor(int(i));
    // A disc in a ring of its color, the chosen one's ring light.
    draw->AddCircleFilled(r.GetCenter(), side * 0.5f, selected == int(i) ? col::kText : color, 64);
    draw->AddCircleFilled(r.GetCenter(), side * 0.5f - Px(4.0f), Hex(0x0A0504), 64);
    draw->AddCircleFilled(r.GetCenter(), side * 0.5f - Px(7.0f), color, 64);
    if (state.focused) FocusHalo(r, kPill, 3.0f, 3.0f);
    if (state.pressed) pressed = int(i);
  }
  ImGui::PopID();
  return pressed;
}

void App::LoadProfiles() {
  store_ = profiles::Load();
  if (store_.read_only) {
    // A newer launcher's store: this one only reads it (the game still runs with its current profile).
    profile_notice_ = t_.profiles_newer;
    profile_notice_error_ = true;
    return;
  }
  if (!store_.Current()) {
    OpenCreateProfile(true);
    return;
  }
  RegisterThisGame();
  CheckMigration();
  LoadProfileGames();
}

void App::CheckMigration() {
  const profiles::Profile* profile = store_.Current();
  std::filesystem::path user_data = GameUserDataFolder(exe_dir_);
  if (profile && profiles::IsMigrated(user_data, store_)) {
    // Migrated by a launcher from before: its unlock files left behind are set aside (profile_store.h).
    if (int renamed = profiles::SetAsideOldUnlocks(user_data); renamed > 0) {
      Log("achievements: %d unlock file(s) of before the profiles set aside (.migrated)", renamed);
    }
    return;
  }
  if (!profile || store_.read_only) {
    return;
  }
  legacy_ = profiles::FindLegacy(user_data);
  if (legacy_.empty()) {
    return;
  }
  if (profiles::ProfileHasDataOf(*profile, legacy_)) {
    profile_dialog_ = ProfileDialog::kConflict;
    profile_dialog_opened_ = false;
    return;
  }
  RunMigration(profiles::Keep::kInstallation);
}

void App::RunMigration(profiles::Keep keep) {
  const profiles::Profile* profile = store_.Current();
  if (!profile) {
    return;
  }
  char note[1024];
  std::snprintf(note, sizeof(note), t_.saves_moved_note, PathUtf8(profile->folder).c_str());
  profiles::MigrationResult result =
      profiles::Migrate(GameUserDataFolder(exe_dir_), legacy_, *profile, keep, store_, note);
  char text[512];
  if (result.ok) {
    std::snprintf(text, sizeof(text), t_.migrated, game::kName);
    profile_notice_error_ = false;
  } else {
    std::snprintf(text, sizeof(text), t_.migrate_error, result.error.c_str());
    profile_notice_error_ = true;
  }
  profile_notice_ = text;
  // The unlocks are the profile's now.
  LoadAchievements();
  LoadProfileGames();
}

void App::OpenCreateProfile(bool first) {
  profile_dialog_ = ProfileDialog::kCreate;
  profile_dialog_opened_ = false;
  profile_first_ = first;
  new_name_ = first ? profiles::Clip(profiles::Trim(WindowsUserName()), profiles::kNameMax) : std::string();
  new_avatar_ = 0;
  new_color_ = 0;
  SetPhoto(std::nullopt);
  profile_error_.clear();
}

void App::BrowsePhoto() {
  static SDL_DialogFileFilter filters[1];
  filters[0] = {"JPG, PNG", "jpg;jpeg;png;bmp;gif;webp;heic"};
  auto* holder = new std::shared_ptr<DialogResult>(photo_dialog_);
  SDL_ShowOpenFileDialog(
      [](void* userdata, const char* const* files, int) {
        auto* result = static_cast<std::shared_ptr<DialogResult>*>(userdata);
        if (files && files[0]) {
          std::lock_guard lock((*result)->mutex);
          (*result)->path = files[0];
        }
        delete result;
      },
      holder, window_, filters, 1, nullptr, false);
}

void App::PollPhoto() {
  // The edit page takes the dialog's answer when it is open (page_profile_edit.cpp).
  if (profile_dialog_ != ProfileDialog::kCreate) {
    return;
  }
  std::optional<std::string> chosen;
  {
    std::lock_guard lock(photo_dialog_->mutex);
    chosen.swap(photo_dialog_->path);
  }
  if (!chosen) {
    return;
  }
  std::u8string path8(chosen->begin(), chosen->end());
  std::optional<Rgba> photo = LoadSquarePicture(std::filesystem::path(path8), kPhotoSize);
  if (!photo) {
    profile_error_ = t_.profile_photo_error;
    return;
  }
  profile_error_.clear();
  SetPhoto(std::move(photo));
  new_avatar_ = -1;
}

void App::SetPhoto(std::optional<Rgba> photo) {
  if (new_photo_texture_ != ImTextureID_Invalid) {
    gfx::DestroyTexture(new_photo_texture_);
    new_photo_texture_ = ImTextureID_Invalid;
  }
  new_photo_ = std::move(photo);
  if (new_photo_) {
    new_photo_texture_ = gfx::CreateTexture(new_photo_->pixels.data(), new_photo_->width, new_photo_->height);
  }
}

void App::DrawAvatar(ImVec2 pos, float size, std::string_view avatar, ImTextureID photo, int color) {
  DrawAvatarDisc(ImRect(pos, ImVec2(pos.x + Px(size), pos.y + Px(size))), avatar, photo, ProfileColor(color),
                 size >= 120.0f ? 6.0f : size >= 80.0f ? 4.0f : 3.0f);
}

void App::ProfileDialogs(ImVec2 size) {
  PollPhoto();
  if (profile_dialog_ == ProfileDialog::kNone) {
    return;
  }
  constexpr const char* kPopup = "##profiles";
  if (!profile_dialog_opened_) {
    ImGui::OpenPopup(kPopup);
  }
  ImGui::SetNextWindowPos(ImGui::GetMainViewport()->Pos);
  ImGui::SetNextWindowSize(size);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
  ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, IM_COL32(0, 0, 0, 0));
  if (ImGui::BeginPopupModal(kPopup, nullptr,
                             ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                 ImGuiWindowFlags_NoBackground)) {
    Board board(size);
    const ImRect window = BoardWindow(size);
    FillRect(window, col::kVeil);
    const std::vector<Hint> hints = PageHints();
    const BarPress press = BottomBar(window, hints, 72.0f, 30.0f, false);
    const bool accept = press.pressed && press.key == HintKey::kA;
    if (profile_dialog_ == ProfileDialog::kCreate) {
      CreateProfileCard(window, accept);
    } else if (profile_dialog_ == ProfileDialog::kConflict) {
      ConflictCard(window, accept);
    }
    profile_dialog_opened_ = true;
    if (profile_dialog_ == ProfileDialog::kNone) {
      profile_dialog_opened_ = false;
      ImGui::CloseCurrentPopup();
    }
    ImGui::EndPopup();
  }
  ImGui::PopStyleColor();
  ImGui::PopStyleVar(3);
}

void App::CreateProfileCard(const ImRect& window, bool accept) {
  // The first profile: the chosen avatar beside the title and what a profile keeps; the name; the avatars and the photo;
  // the colors; Create. It cannot be put off: the game needs one.
  constexpr Type kTitle{Font::kTitle, 36, -0.02f};
  constexpr Type kSubtitle{Font::kUiRegular, 18};
  constexpr Type kLabel{Font::kUiBold, 16};
  constexpr float kWidth = 980.0f;
  constexpr float kPadding = 49.0f;
  constexpr float kDisc = 76.0f;
  const float inner = Px(kWidth - kPadding * 2.0f);
  const float text_width = inner - Px(84.0f + 22.0f);
  const float subtitle_h = DrawParagraph(kSubtitle, ImVec2(0, 0), text_width, 1.45f, 0, t_.profile_create_text, false);
  const float header = std::max(Px(84.0f), LineHeight(kTitle) + Px(8.0f) + subtitle_h);
  const float label = LineHeight(kLabel);
  const float height = Px(43.0f) + header + Px(28.0f) + label + Px(10.0f + 60.0f + 22.0f) + label + Px(10.0f) +
                       AvatarPickerHeight(kDisc) + Px(22.0f) + label + Px(10.0f + 54.0f + 30.0f + 58.0f + 39.0f);
  const ImRect card = DialogCard(window, kWidth, height, 150.0f);
  const float x = card.Min.x + Px(kPadding);
  float y = card.Min.y + Px(43.0f);

  std::string_view avatar = new_avatar_ < 0 ? profiles::kPhoto : std::string_view(profiles::kAvatars[size_t(new_avatar_)].key);
  DrawAvatar(ImVec2(x, y + (header - Px(84.0f)) * 0.5f), 84.0f, avatar, new_photo_texture_, new_color_);
  const float text_x = x + Px(84.0f + 22.0f);
  const float text_y = y + (header - (LineHeight(kTitle) + Px(8.0f) + subtitle_h)) * 0.5f;
  DrawLabel(kTitle, ImVec2(text_x, text_y), col::kText, t_.profile_create_title);
  DrawParagraph(kSubtitle, ImVec2(text_x, text_y + LineHeight(kTitle) + Px(8.0f)), text_width, 1.45f, ink::kWarm, t_.profile_create_text);
  y += header + Px(28.0f);

  // The name, with its count of characters.
  char count[16];
  std::snprintf(count, sizeof(count), "%zu / %zu", profiles::CountChars(new_name_), profiles::kNameMax);
  FieldLabel(ImVec2(x, y), inner, t_.profile_name, count);
  y += label + Px(10.0f);
  if (!profile_dialog_opened_) {
    ImGui::SetKeyboardFocusHere();
  }
  BoardField("##profile_name", ImRect(ImVec2(x, y), ImVec2(x + inner, y + Px(60.0f))), &new_name_, profiles::kNameMax,
             t_.profile_name_hint);
  y += Px(60.0f + 22.0f);

  // The avatars, and the photo.
  DrawLabel(kLabel, ImVec2(x, y), col::kText, t_.profile_avatar);
  y += label + Px(10.0f);
  const int avatar_pressed = AvatarPicker("##avatars", ImVec2(x, y), kDisc, new_avatar_, new_photo_texture_, t_);
  if (avatar_pressed >= 0) {
    if (avatar_pressed < int(profiles::kAvatars.size())) {
      new_avatar_ = avatar_pressed;
    } else if (new_photo_ && new_avatar_ >= 0) {
      new_avatar_ = -1;
    } else {
      BrowsePhoto();
    }
  }
  y += AvatarPickerHeight(kDisc) + Px(22.0f);

  // The profile's color.
  DrawLabel(kLabel, ImVec2(x, y), col::kText, t_.profile_color);
  y += label + Px(10.0f);
  if (int color = ColorPicker("##colors", ImVec2(x, y), 54.0f, 14.0f, new_color_); color >= 0) {
    new_color_ = color;
  }
  y += Px(54.0f + 30.0f);

  // Create; beside it, what is missing or what went wrong.
  const std::string name = profiles::Trim(new_name_);
  const PillSpec create = MainPill(PadButton::kA, 58.0f, 19.0f);
  const bool pressed = PillButton("##create_profile", ImVec2(x, y), create, t_.profile_create, !name.empty()).pressed;
  const float note_x = x + PillWidth(create, t_.profile_create) + Px(20.0f);
  const float note_w = x + inner - note_x;
  if (name.empty()) {
    LabelMid(Type{Font::kUiRegular, 16}, note_x, y + Px(29.0f), ink::kYellow, Ellipsize(Type{Font::kUiRegular, 16}, t_.name_needed, note_w));
  } else if (!profile_error_.empty()) {
    constexpr Type kError{Font::kUiBold, 15};
    DrawIcon(Icon::kWarning, ImVec2(note_x, y + Px(20.0f)), 18.0f, ink::kRed, 2.0f);
    LabelMid(kError, note_x + Px(26.0f), y + Px(29.0f), ink::kRed, Ellipsize(kError, profile_error_, note_w - Px(26.0f)));
  }
  if (pressed || (accept && !name.empty())) {
    std::string avatar_key = new_avatar_ < 0 ? std::string(profiles::kPhoto) : profiles::kAvatars[size_t(new_avatar_)].key;
    profiles::Profile* profile = profiles::Create(store_, name, avatar_key, new_color_, RECOMP_LAUNCHER_VERSION_STR);
    if (!profile) {
      char text[256];
      std::snprintf(text, sizeof(text), t_.profile_save_error, PathUtf8(store_.root).c_str());
      profile_error_ = text;
    } else {
      if (new_avatar_ < 0 && new_photo_ && !SavePng(profile->folder / L"avatar.png", *new_photo_)) {
        profile->avatar = profiles::kAvatars[0].key;
        profiles::SaveProfile(store_, *profile);
      }
      profile_dialog_ = ProfileDialog::kNone;
      SetPhoto(std::nullopt);
      RegisterThisGame();
      CheckMigration();
      // The new profile is the current one: the pages are its.
      LoadAchievements();
      LoadProfileGames();
    }
  }
}

void App::ConflictCard(const ImRect& window, bool accept) {
  // This installation's saves and the profile's: which to keep.
  constexpr Type kTitle{Font::kTitle, 32, -0.02f};
  constexpr Type kText{Font::kUiRegular, 18};
  constexpr Type kName{Font::kUiExtraBold, 20};
  constexpr Type kSub{Font::kUiRegular, 15};
  constexpr Type kNote{Font::kUiRegular, 14};
  constexpr float kWidth = 900.0f;
  constexpr float kPadding = 49.0f;
  const float inner = Px(kWidth - kPadding * 2.0f);
  char title[256], of_profile[256];
  std::snprintf(title, sizeof(title), t_.migrate_conflict_title, game::kName);
  const profiles::Profile* profile = store_.Current();
  std::snprintf(of_profile, sizeof(of_profile), t_.migrate_profile_text, profile ? profile->name.c_str() : "");
  const char* names[] = {t_.migrate_keep_installation, t_.migrate_keep_profile};
  const char* texts[] = {t_.migrate_installation_text, of_profile};
  const float title_h = DrawParagraph(kTitle, ImVec2(0, 0), inner, 1.2f, 0, title, false);
  const float text_h = DrawParagraph(kText, ImVec2(0, 0), inner, 1.5f, 0, t_.migrate_conflict_text, false);
  const float tile_w = (inner - Px(16.0f)) * 0.5f;
  const float tile_inner = tile_w - Px(54.0f);
  float sub_h = 0.0f;
  for (const char* text : texts) sub_h = std::max(sub_h, DrawParagraph(kSub, ImVec2(0, 0), tile_inner, 1.4f, 0, text, false));
  const float tile_h = Px(25.0f + 46.0f + 14.0f) + LineHeight(kName) + Px(8.0f) + sub_h + Px(25.0f);
  const float height = Px(45.0f) + title_h + Px(14.0f) + text_h + Px(28.0f) + tile_h + Px(20.0f) + LineHeight(kNote) + Px(41.0f);
  const ImRect card = DialogCard(window, kWidth, height, 250.0f);
  const float x = card.Min.x + Px(kPadding);
  float y = card.Min.y + Px(45.0f);
  y += DrawParagraph(kTitle, ImVec2(x, y), inner, 1.2f, col::kText, title) + Px(14.0f);
  y += DrawParagraph(kText, ImVec2(x, y), inner, 1.5f, ink::kWarm, t_.migrate_conflict_text) + Px(28.0f);
  ImGuiContext& g = *GImGui;
  int chosen = -1;
  for (int i = 0; i < 2; ++i) {
    const float tx = x + float(i) * (tile_w + Px(16.0f));
    const ImRect tile(ImVec2(tx, y), ImVec2(tx + tile_w, y + tile_h));
    if (!profile_dialog_opened_ && i == 0) {
      ImGui::SetKeyboardFocusHere();
    }
    ImGui::PushID(i);
    ItemState state = Item("##keep", tile);
    const ImGuiID id = ImGui::GetItemID();
    ImGui::PopID();
    const bool focused = g.NavId == id;
    // In the accent: the one with the focus, or under the mouse.
    const bool on = g.NavCursorVisible ? focused : state.hovered || (focused && !ImGui::IsAnyItemHovered());
    if (on) {
      FillRect(tile, Fade(col::kAccent, 0.12f), 20.0f);
      StrokeRect(tile, col::kAccent, 20.0f, 3.0f);
    } else {
      FillRect(tile, Hex(0xFFFFFF, 8), 20.0f);
      StrokeRect(tile, Hex(0xFFFFFF, 26), 20.0f, 3.0f);
    }
    const ImRect box(ImVec2(tx + Px(27.0f), y + Px(25.0f)), ImVec2(tx + Px(73.0f), y + Px(71.0f)));
    FillRect(box, Hex(0xFFFFFF, 18), 12.0f);
    DrawIcon(Icon::kFolder, ImVec2(box.Min.x + Px(11.0f), box.Min.y + Px(11.0f)), 24.0f, on ? col::kAccent : ink::kWarm, 1.8f);
    float ty = box.Max.y + Px(14.0f);
    DrawLabel(kName, ImVec2(box.Min.x, ty), col::kText, Ellipsize(kName, names[i], tile_inner));
    ty += LineHeight(kName) + Px(8.0f);
    DrawParagraph(kSub, ImVec2(box.Min.x, ty), tile_inner, 1.4f, ink::kWarmQuiet, texts[i]);
    if (state.pressed || (accept && focused)) chosen = i;
  }
  y += tile_h + Px(20.0f);
  // Where what is replaced goes: the folder in the mono type.
  {
    const std::string note = t_.migrate_backups_note;
    const size_t at = note.find("backups\\");
    const std::string before = note.substr(0, at);
    DrawLabel(kNote, ImVec2(x, y), ink::kWarmNote, before);
    if (at != std::string::npos) {
      constexpr Type kFolder{Font::kMono, 13};
      float nx = x + MeasureText(kNote, before).x;
      DrawLabel(kFolder, ImVec2(nx, y), ink::kWarmNote, "backups\\", LineHeight(kNote));
      nx += MeasureText(kFolder, "backups\\").x;
      DrawLabel(kNote, ImVec2(nx, y), ink::kWarmNote, note.substr(at + 8));
    }
  }
  if (chosen >= 0) {
    profile_dialog_ = ProfileDialog::kNone;
    RunMigration(chosen == 1 ? profiles::Keep::kProfile : profiles::Keep::kInstallation);
  }
}

}  // namespace launcher
