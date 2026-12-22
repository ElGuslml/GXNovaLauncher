// Editing the current profile, or creating another (GXNova's redesign, WoR-Perfil-Editar): a preview at the left as the
// launchers show the profile, the form at the right (the name, the motto, the avatar or a photo, the ring's color);
// editing also deletes it (to the Recycle Bin, with its saves; not the last profile, which says why under its button).

#include <algorithm>
#include <cstdio>
#include <string>

#include "app.h"
#include "launcher_version.h"
#include "pages.h"
#include "profile_art.h"
#include "ui/board.h"
#include "ui/gfx.h"

namespace launcher {

using namespace ui;

namespace {

std::string Utf8(const std::filesystem::path& path) {
  std::u8string text = path.u8string();
  return std::string(text.begin(), text.end());
}

}  // namespace

void App::OpenProfileEdit() {
  const profiles::Profile* profile = store_.Current();
  if (!profile || store_.read_only) {
    return;
  }
  edit_back_ = page_ == Page::kProfile ? Page::kProfile : Page::kProfiles;
  edit_id_ = profile->id;
  edit_name_ = profile->name;
  edit_motto_ = profile->motto;
  edit_avatar_ = profile->avatar == profiles::kPhoto ? -1 : 0;
  for (size_t i = 0; i < profiles::kAvatars.size(); ++i) {
    if (profile->avatar == profiles::kAvatars[i].key) edit_avatar_ = int(i);
  }
  edit_color_ = profile->color;
  edit_photo_.reset();
  if (edit_photo_texture_ != ImTextureID_Invalid) {
    gfx::DestroyTexture(edit_photo_texture_);
    edit_photo_texture_ = ImTextureID_Invalid;
  }
  edit_delete_armed_ = false;
  edit_message_.clear();
  Navigate(Page::kProfileEdit, true);  // the controller on its first control (the avatars: the fields type)
}

void App::OpenProfileCreate() {
  if (store_.read_only) {
    return;
  }
  edit_back_ = page_ == Page::kProfile ? Page::kProfile : Page::kProfiles;
  edit_id_.clear();
  edit_name_.clear();
  edit_motto_.clear();
  edit_avatar_ = int(profiles::kAvatars.size()) - 1;
  edit_color_ = int(store_.profiles.size() % profiles::kColors.size());
  edit_photo_.reset();
  if (edit_photo_texture_ != ImTextureID_Invalid) {
    gfx::DestroyTexture(edit_photo_texture_);
    edit_photo_texture_ = ImTextureID_Invalid;
  }
  edit_delete_armed_ = false;
  edit_message_.clear();
  Navigate(Page::kProfileEdit, true);
}

void App::ProfileEditPage(const ImRect& window) {
  bool creating = edit_id_.empty();
  profiles::Profile* profile = creating ? nullptr : store_.Find(store_.current);
  if ((!creating && !profile) || store_.read_only) {
    Navigate(store_.Current() ? Page::kProfiles : Page::kPlay, false);
    return;
  }
  // Another profile became the current one while editing: edit that one.
  if (!creating && profile->id != edit_id_) {
    OpenProfileEdit();
    return;
  }
  // A photo chosen with the file dialog (page_profile.cpp's BrowsePhoto shares its result); the create dialog's while
  // it is open over this page.
  if (profile_dialog_ != ProfileDialog::kCreate) {
    std::optional<std::string> chosen;
    {
      std::lock_guard lock(photo_dialog_->mutex);
      chosen.swap(photo_dialog_->path);
    }
    if (chosen) {
      std::u8string path8(chosen->begin(), chosen->end());
      if (std::optional<Rgba> photo = LoadSquarePicture(std::filesystem::path(path8), 256)) {
        if (edit_photo_texture_ != ImTextureID_Invalid) gfx::DestroyTexture(edit_photo_texture_);
        edit_photo_ = std::move(photo);
        edit_photo_texture_ = gfx::CreateTexture(edit_photo_->pixels.data(), edit_photo_->width, edit_photo_->height);
        edit_avatar_ = -1;
        edit_message_.clear();
      } else {
        edit_message_ = t_.profile_photo_error;
        edit_message_error_ = true;
      }
    }
  }
  ImTextureID photo = edit_photo_texture_ != ImTextureID_Invalid ? edit_photo_texture_
                      : profile                                  ? AvatarTexture(*profile)
                                                                 : ImTextureID_Invalid;
  bool has_photo = photo != ImTextureID_Invalid;
  std::string avatar_key =
      edit_avatar_ < 0 ? std::string(profiles::kPhoto) : std::string(profiles::kAvatars[size_t(edit_avatar_)].key);
  std::string name = profiles::Trim(edit_name_);

  ImDrawList* draw = ImGui::GetWindowDrawList();
  // The preview: the avatar, the name and the motto (placeholders while creating), the level.
  const ImRect aside(ImVec2(window.Min.x + Px(72.0f), window.Min.y + Px(150.0f)),
                     ImVec2(window.Min.x + Px(472.0f), window.Max.y - Px(90.0f)));
  {
    DrawPanel(aside);
    const float cx = aside.GetCenter().x;
    const float inner = aside.GetWidth() - Px(62.0f);
    constexpr Type kCaps{Font::kMonoBold, 12, 0.16f};
    constexpr Type kName{Font::kTitle, 32};
    constexpr Type kMotto{Font::kUiRegular, 17};
    constexpr Type kLevel{Font::kUiBold, 15};
    constexpr Type kNote{Font::kUiRegular, 15};
    float y = aside.Min.y + Px(41.0f);
    LabelCenter(kCaps, cx, y, ink::kWarmNote, Upper(t_.profile_preview));
    y += LineHeight(kCaps) + Px(26.0f);
    DrawAvatar(ImVec2(cx - Px(78.0f), y), 156.0f, avatar_key, photo, edit_color_);
    y += Px(156.0f + 18.0f);
    LabelCenter(kName, cx, y, name.empty() ? ink::kWarmOff : col::kText,
                Ellipsize(kName, name.empty() ? std::string(t_.your_name) : name, inner));
    y += LineHeight(kName) + Px(6.0f);
    const std::string motto = creating && edit_motto_.empty() ? std::string(t_.new_profile_sub) : edit_motto_;
    if (!motto.empty()) {
      LabelCenter(kMotto, cx, y, ink::kWarmQuiet, Ellipsize(kMotto, motto, inner));
      y += LineHeight(kMotto);
    }
    y += Px(14.0f);
    char level[48];
    std::snprintf(level, sizeof(level), t_.level, creating ? 1 : Totals().Level());
    const float half = (MeasureText(kLevel, level).x + Px(28.0f)) * 0.5f;
    const ImRect pill(ImVec2(cx - half, y), ImVec2(cx + half, y + LineHeight(kLevel) + Px(12.0f)));
    FillRect(pill, Hex(0xFFFFFF, 20), kPill);
    DrawLabel(kLevel, ImVec2(pill.Min.x + Px(14.0f), pill.Min.y), col::kText, level, pill.GetHeight());
    LabelCenter(kNote, cx, aside.Max.y - Px(29.0f) - LineHeight(kNote), ink::kWarmNote, Ellipsize(kNote, t_.profile_preview_note, inner));
  }

  // The form: the title, the name and the motto side by side, the avatars, the ring's color.
  const float left = window.Min.x + Px(512.0f);
  const float right = window.Max.x - Px(72.0f);
  const float bottom = aside.Max.y;
  constexpr Type kTitle{Font::kTitle, 40, -0.02f};
  constexpr Type kLabel{Font::kUiBold, 16};
  constexpr Type kNote{Font::kUiRegular, 14};
  float y = aside.Min.y;
  DrawLabel(kTitle, ImVec2(left, y), col::kText, creating ? t_.create_profile : t_.edit_profile);
  y += LineHeight(kTitle) + Px(26.0f);
  {
    const float gap = Px(22.0f);
    const float half = (right - left - gap) * 0.5f;
    auto field = [&](float x, const char* title, std::string* value, size_t max, const char* hint, const char* id) {
      char count[16];
      std::snprintf(count, sizeof(count), "%zu / %zu", profiles::CountChars(*value), max);
      FieldLabel(ImVec2(x, y), half, title, count);
      const float fy = y + LineHeight(kLabel) + Px(10.0f);
      BoardField(id, ImRect(ImVec2(x, fy), ImVec2(x + half, fy + Px(64.0f))), value, max, hint);
    };
    field(left, t_.profile_name, &edit_name_, profiles::kNameMax, t_.profile_name_hint, "##edit_name");
    field(left + half + gap, t_.motto_label, &edit_motto_, profiles::kMottoMax, t_.motto_hint, "##edit_motto");
    y += LineHeight(kLabel) + Px(10.0f + 64.0f + 28.0f);
  }
  DrawLabel(kLabel, ImVec2(left, y), col::kText, t_.profile_avatar);
  y += LineHeight(kLabel) + Px(12.0f);
  {
    const int pressed = AvatarPicker("##edit_avatars", ImVec2(left, y), 96.0f, edit_avatar_, has_photo ? photo : ImTextureID_Invalid, t_);
    if (pressed >= 0) {
      if (pressed < int(profiles::kAvatars.size())) {
        edit_avatar_ = pressed;
      } else if (has_photo && edit_avatar_ >= 0) {
        edit_avatar_ = -1;
      } else {
        BrowsePhoto();
      }
    }
    y += AvatarPickerHeight(96.0f) + Px(10.0f);
  }
  if (!edit_message_.empty()) {
    constexpr Type kMessage{Font::kUiBold, 16};
    const ImU32 color = edit_message_error_ ? ink::kRed : ink::kGreen;
    DrawIcon(edit_message_error_ ? Icon::kWarning : Icon::kCheck, ImVec2(left, y + LineHeight(kMessage) * 0.5f - Px(9.0f)), 18.0f, color, 2.0f);
    DrawLabel(kMessage, ImVec2(left + Px(28.0f), y), color, Ellipsize(kMessage, edit_message_, right - left - Px(28.0f)));
    y += LineHeight(kMessage) + Px(10.0f);
  }
  DrawLabel(kNote, ImVec2(left, y), ink::kWarmNote, t_.photo_formats);
  y += LineHeight(kNote) + Px(26.0f);
  DrawLabel(kLabel, ImVec2(left, y), col::kText, t_.ring_color);
  y += LineHeight(kLabel) + Px(12.0f);
  if (int color = ColorPicker("##edit_colors", ImVec2(left, y), 56.0f, 16.0f, edit_color_); color >= 0) {
    edit_color_ = color;
  }

  // The foot: Save (or Create, the main action) and Cancel; Delete at the right while editing.
  float foot = bottom - Px(102.0f);
  draw->AddRectFilled(ImVec2(left, foot), ImVec2(right, foot + Snap(Px(1.0f))), Hex(0xFFFFFF, 20));
  foot += Px(23.0f);
  const PillSpec save = MainPill(PadButton::kA, 56.0f, 18.0f);
  const char* save_label = creating ? t_.create_profile : t_.save;
  const bool save_pressed = PillButton("##save_profile", ImVec2(left, foot), save, save_label, !name.empty()).pressed;
  // The footer's Save does it too.
  if (save_pressed || (HintClicked(HintKey::kA) && !name.empty())) {
    if (creating) {
      profiles::Profile* created = profiles::Create(store_, name, avatar_key == profiles::kPhoto ? std::string(profiles::kAvatars[0].key) : avatar_key,
                                                    edit_color_, RECOMP_LAUNCHER_VERSION_STR);
      if (!created) {
        char text[256];
        std::snprintf(text, sizeof(text), t_.profile_save_error, Utf8(store_.root).c_str());
        edit_message_ = text;
        edit_message_error_ = true;
      } else {
        created->motto = profiles::Clip(profiles::Trim(edit_motto_), profiles::kMottoMax);
        if (edit_avatar_ < 0 && edit_photo_ && SavePng(created->folder / L"avatar.png", *edit_photo_)) {
          created->avatar = profiles::kPhoto;
        }
        profiles::SaveProfile(store_, *created);
        profiles_selected_ = created->id;
        RegisterThisGame();
        CheckMigration();
        // The new profile is the current one: the pages are its.
        LoadAchievements();
        LoadProfileGames();
        Navigate(Page::kProfiles, false);
        return;
      }
    } else {
      profile->name = profiles::Clip(name, profiles::kNameMax);
      profile->motto = profiles::Clip(profiles::Trim(edit_motto_), profiles::kMottoMax);
      profile->color = edit_color_;
      bool photo_saved = true;
      if (edit_avatar_ < 0 && edit_photo_) {
        photo_saved = SavePng(profile->folder / L"avatar.png", *edit_photo_);
        ForgetAvatar(profile->id);
      }
      profile->avatar = edit_avatar_ < 0 && photo_saved && (edit_photo_ || has_photo)
                            ? std::string(profiles::kPhoto)
                            : (edit_avatar_ < 0 ? std::string(profiles::kAvatars[0].key) : avatar_key);
      if (profiles::SaveProfile(store_, *profile)) {
        edit_photo_.reset();
        Navigate(edit_back_, PressedByNav());
        return;
      }
      char text[256];
      std::snprintf(text, sizeof(text), t_.profile_save_error, "profile.toml");
      edit_message_ = text;
      edit_message_error_ = true;
    }
  }
  const PillSpec cancel = SoftPill(PadButton::kB);
  if (PillButton("##cancel_profile", ImVec2(left + PillWidth(save, save_label) + Px(14.0f), foot + Px(2.0f)), cancel, t_.cancel).pressed) {
    Navigate(edit_back_, PressedByNav());
    return;
  }
  if (name.empty()) {
    DrawLabel(Type{Font::kUiRegular, 15}, ImVec2(left, foot + Px(56.0f + 6.0f)), ink::kYellow, t_.name_needed);
  }
  if (!creating) {
    // Delete: pressed twice; never the last profile.
    const bool last = store_.profiles.size() < 2;
    PillSpec del;
    del.look = last ? PillLook::kDashed : edit_delete_armed_ ? PillLook::kDangerSolid : PillLook::kDanger;
    del.height = 52.0f;
    del.font = 16.0f;
    del.gap = 10.0f;
    del.pad = 20.0f;
    del.icon = Icon::kTrash;
    const char* del_text = edit_delete_armed_ && !last ? t_.delete_again : t_.delete_profile;
    if (PillButton("##delete_profile", ImVec2(right - PillWidth(del, del_text), foot), del, del_text, !last).pressed) {
      if (!edit_delete_armed_) {
        edit_delete_armed_ = true;
      } else {
        std::string id = profile->id;
        ForgetAvatar(id);
        if (profiles::Delete(store_, id, RECOMP_LAUNCHER_VERSION_STR)) {
          edit_delete_armed_ = false;
          LoadAchievements();
          LoadProfileGames();
          Navigate(Page::kProfiles, false);
          return;
        }
        edit_message_ = t_.delete_failed;
        edit_message_error_ = true;
        edit_delete_armed_ = false;
      }
    }
    const char* why = last ? t_.delete_last_profile : t_.delete_note;
    DrawLabel(kNote, ImVec2(right - MeasureText(kNote, why).x, foot + Px(52.0f + 8.0f)), ink::kWarmNote, why);
  }
}

}  // namespace launcher
