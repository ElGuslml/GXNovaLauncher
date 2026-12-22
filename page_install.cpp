// The first run (GXNova's redesign, WoR-Instalar-1 to -4): Welcome, Choose your ISO (and its checking, valid and
// invalid states), the extraction, Ready, each a column over the game's picture with the steps in the top bar. The
// launcher opens on them while the game's files are missing (GameInstalled); the ISO is checked and extracted by
// install.cpp, off the UI thread.

#include <SDL3/SDL_dialog.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>

#include "app.h"
#include "game.h"
#include "pages.h"
#include "ui/board.h"

namespace launcher {

using namespace ui;

namespace {

std::string Format(const char* format, const std::string& a, const std::string& b = {}) {
  char text[1024];
  std::snprintf(text, sizeof(text), format, a.c_str(), b.c_str());
  return text;
}

std::string Utf8(const std::filesystem::path& path) {
  std::u8string text = path.u8string();
  return std::string(text.begin(), text.end());
}

constexpr Type kKicker{Font::kMonoBold, 13, 0.16f};
constexpr Type kTitle{Font::kTitle, 58, -0.025f};
constexpr Type kLead{Font::kUiRegular, 22};
constexpr Type kNote{Font::kUiRegular, 17};

// A turning ring, `size` dp wide, its line `width` dp.
void Spinner(ImVec2 center, float size, float width) {
  constexpr float kPi = 3.14159265f;
  ImDrawList* draw = ImGui::GetWindowDrawList();
  const float radius = Px(size - width) * 0.5f;
  draw->AddCircle(center, radius, Hex(0xFFFFFF, 36), 64, Px(width));
  const float start = float(std::fmod(ImGui::GetTime() / 0.9, 1.0)) * kPi * 2.0f - kPi * 0.75f;
  draw->PathArcTo(center, radius, start, start + kPi * 0.5f, 24);
  draw->PathStroke(col::kAccent, ImDrawFlags_None, Px(width));
}

// A filled circle with a check, `size` dp.
void CheckDisc(ImVec2 center, float size) {
  ImGui::GetWindowDrawList()->AddCircleFilled(center, Px(size * 0.5f), ink::kGreen, 48);
  const float icon = size * 0.5f;
  DrawIcon(Icon::kCheck, ImVec2(center.x - Px(icon * 0.5f), center.y - Px(icon * 0.5f)), icon, Hex(0x06210F), 3.0f);
}

}  // namespace

std::string App::Gigabytes(uint64_t bytes) const {
  char text[32];
  std::snprintf(text, sizeof(text), "%.1f", double(bytes) / (1024.0 * 1024.0 * 1024.0));
  std::string out = text;
  std::replace(out.begin(), out.end(), '.', t_.decimal_separator[0]);
  return out;
}

void App::ChooseIso(const std::string& path) {
  if (iso_check_.valid()) {
    return;  // one check at a time
  }
  install_error_.clear();
  iso_.reset();
  std::filesystem::path file(std::u8string(reinterpret_cast<const char8_t*>(path.data()), path.size()));
  iso_pending_ = Utf8(file.filename());
  iso_check_ = std::async(std::launch::async, CheckIso, file);
}

void App::BrowseIso() {
  // SDL keeps the filters until the dialog answers.
  static SDL_DialogFileFilter filters[1];
  filters[0] = {t_.iso_filter, "iso"};
  // The dialog answers on a thread of its own, maybe after this App is gone: the callback holds the result
  // through a shared pointer of its own, and PollInstall takes the path on the UI thread.
  auto* holder = new std::shared_ptr<DialogResult>(dialog_);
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

void App::PollInstall() {
  {
    std::optional<std::string> chosen;
    {
      std::lock_guard lock(dialog_->mutex);
      chosen.swap(dialog_->path);
    }
    if (chosen && install_step_ == InstallStep::kChooseIso) {
      ChooseIso(*chosen);
    }
  }
  if (iso_check_.valid() && iso_check_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    iso_ = iso_check_.get();
    step_changed_ = true;  // the focus moves to Extract, or to Choose another file
  }
  // The extraction's speed, smoothed, for the time left.
  Extraction::Progress progress = extraction_.Get();
  if (progress.state == Extraction::State::kRunning) {
    auto now = std::chrono::steady_clock::now();
    double seconds = std::chrono::duration<double>(now - rate_time_).count();
    if (rate_time_ == std::chrono::steady_clock::time_point{}) {
      rate_time_ = now;
      rate_done_ = progress.done;
    } else if (seconds >= 0.5) {
      double rate = double(progress.done - rate_done_) / seconds;
      rate_ = rate_ > 0.0 ? rate_ * 0.7 + rate * 0.3 : rate;
      rate_time_ = now;
      rate_done_ = progress.done;
    }
  }
}

void App::InstallBar(const ImRect& window) {
  const float cy = window.Min.y + Px(76.0f);
  // The game's name as the launcher's.
  const float left = window.Min.x + Px(72.0f);
  {
    const ImVec2 mark(left + Px(24.0f), cy);
    ImGui::GetWindowDrawList()->AddCircleFilled(mark, Px(24.0f), col::kAccent, 48);
    DrawIcon(Icon::kFire, ImVec2(mark.x - Px(12.0f), cy - Px(12.0f)), 24.0f, col::kOnAccent, 2.0f);
    constexpr Type kName{Font::kTitle, 15};
    constexpr Type kWord{Font::kMono, 11, 0.14f};
    const float h = Px(15.0f * 1.15f) + Px(11.0f * 1.15f);
    DrawLabel(kName, ImVec2(left + Px(60.0f), cy - h * 0.5f), col::kText, game::kArtTitle, Px(15.0f * 1.15f));
    DrawLabel(kWord, ImVec2(left + Px(60.0f), cy - h * 0.5f + Px(15.0f * 1.15f)), ink::kWarmNote, "LAUNCHER", Px(11.0f * 1.15f));
  }
  const float support_left = SupportButton(window.Max.x - Px(72.0f), cy);

  // The steps, between the name and Support: done (a check), the current one (light, the accent under it), to come.
  const char* names[] = {t_.step_welcome, t_.step_iso, t_.step_install, t_.step_done};
  const int current = int(install_step_);
  constexpr Type kOn{Font::kUiExtraBold, 17};
  constexpr Type kOff{Font::kUiSemiBold, 17};
  constexpr Type kNumber{Font::kUiExtraBold, 17};
  float width = 0.0f;
  for (int i = 0; i < 4; ++i) {
    width += Px(40.0f + 12.0f) + MeasureText(i == current ? kOn : kOff, names[i]).x;
    if (i < 3) width += Px(16.0f + 48.0f + 16.0f);
  }
  const float name_right = left + Px(60.0f) + MeasureText(Type{Font::kTitle, 15}, game::kArtTitle).x;
  float x = std::max(name_right + Px(40.0f), (name_right + support_left - width) * 0.5f);
  ImDrawList* draw = ImGui::GetWindowDrawList();
  for (int i = 0; i < 4; ++i) {
    const bool done = i < current;
    const bool now = i == current;
    const float step_left = x;
    const ImVec2 center(x + Px(20.0f), cy);
    char number[4];
    std::snprintf(number, sizeof(number), "%d", i + 1);
    if (done) {
      CheckDisc(center, 40.0f);
    } else if (now) {
      draw->AddCircleFilled(center, Px(20.0f), col::kText, 48);
      LabelCenter(kNumber, center.x, cy - LineHeight(kNumber) * 0.5f, ink::kOnWhite, number);
    } else {
      draw->AddCircle(center, Px(19.0f), Hex(0xF2EEE6, 77), 48, Px(2.0f));
      LabelCenter(Type{Font::kUiBold, 17}, center.x, cy - LineHeight(kNumber) * 0.5f, ink::kWarmNote, number);
    }
    x += Px(40.0f + 12.0f);
    const Type& type = now ? kOn : kOff;
    LabelMid(type, x, cy, now ? col::kText : done ? ink::kWarm : ink::kWarmNote, names[i]);
    x += MeasureText(type, names[i]).x;
    if (now) FillRect(ImRect(ImVec2(step_left, cy + Px(34.0f)), ImVec2(x, cy + Px(38.0f))), col::kAccent, 2.0f);
    if (i < 3) {
      x += Px(16.0f);
      FillRect(ImRect(ImVec2(x, cy - Px(1.0f)), ImVec2(x + Px(48.0f), cy + Px(1.0f))), done ? ink::kGreen : Hex(0xF2EEE6, 51));
      x += Px(48.0f + 16.0f);
    }
  }
}

void App::InstallScreen(ImVec2 size) {
  PollInstall();
  Board board(size);
  const ImRect window = BoardWindow(size);
  Background(size, 0.0f);
  InstallBar(window);

  const float x = window.Min.x + Px(120.0f);
  const float width = Px(750.0f);
  float y = window.Min.y + Px(196.0f);
  const bool popup = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId);
  const bool back_pressed = !popup && Pressed(PadButton::kB);
  const bool x_pressed = !popup && Pressed(PadButton::kX);
  // The footer's A, or Enter while nothing shows the focus: the step's main button.
  const bool a_hint = HintClicked(HintKey::kA) ||
                      (!popup && !GImGui->NavCursorVisible &&
                       (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadEnter, false)));
  // The step's main button gets the focus when the step appears (the controller starts there).
  // (Through RequestFocus: it waits until A or Enter, still down on the button that changed the step, is up.)
  auto default_focus = [this] {
    ImGui::SetItemDefaultFocus();
    if (step_changed_) {
      RequestFocus(ImGui::GetItemID(), gamepad_used_ || SDL_HasGamepad());
      step_changed_ = false;
    }
  };
  // The kicker, the title and the line under it.
  auto heading = [&](const std::string& kicker, const char* title, const std::string& lead, ImU32 title_color) {
    if (!kicker.empty()) {
      DrawLabel(kKicker, ImVec2(x, y), col::kAccent, Upper(kicker));
      y += LineHeight(kKicker) + Px(10.0f);
    }
    y += DrawParagraph(kTitle, ImVec2(x, y), width + Px(80.0f), 1.08f, title_color, title);
    y += Px(18.0f);
    y += DrawParagraph(kLead, ImVec2(x, y), width, 1.5f, Hex(0xD8CEC8), lead);
  };
  // A note with the info icon.
  auto note = [&](const char* text) {
    const float h = DrawParagraph(kNote, ImVec2(0, 0), width - Px(32.0f), 1.45f, 0, text, false);
    DrawIcon(Icon::kInfo, ImVec2(x, y + Px(3.0f)), 20.0f, ink::kWarmNote, 2.0f);
    DrawParagraph(kNote, ImVec2(x + Px(32.0f), y), width - Px(32.0f), 1.45f, ink::kWarmNote, text);
    y += h;
  };
  // The screen's main button (with its halo while nothing shows the focus) and the outlined one beside it.
  PillSpec main;
  main.look = PillLook::kPrimary;
  main.font = 22.0f;
  main.pad = 32.0f;
  main.glow = true;
  main.has_key = true;
  main.key = PadButton::kA;
  main.halo = !GImGui->NavCursorVisible;
  PillSpec second;
  second.has_key = true;
  second.key = PadButton::kB;
  auto hairline = [&](float at) { FillRect(ImRect(ImVec2(x, at), ImVec2(x + width, at + Snap(Px(1.0f)))), Hex(0xFFFFFF, 20)); };

  switch (install_step_) {
    case InstallStep::kWelcome: {
      // The game's own welcome (game.cpp), or the launcher's.
      const game::GameTexts& own = game::GameTextsFor(language_);
      heading(t_.first_start, own.welcome_title ? own.welcome_title : t_.welcome_title,
              own.welcome_text ? own.welcome_text : t_.welcome_text, col::kText);
      y += Px(18.0f);
      // What it needs: the ISO, where it goes, the space.
      const uint64_t free = FreeSpace(AssetsFolder(exe_dir_).parent_path());
      const bool enough = free >= game::kInstalledBytes;
      constexpr Type kFactTitle{Font::kUiExtraBold, 20};
      constexpr Type kFactText{Font::kUiRegular, 17};
      constexpr Type kFree{Font::kUiBold, 16};
      hairline(y);
      auto fact = [&](Icon icon, const char* title, const std::string& text, const std::string& mono, const char* status) {
        const float tx = x + Px(70.0f);
        const float tw = x + width - tx;
        const float top = y + Px(17.0f);
        const ImRect tile(ImVec2(x, top), ImVec2(x + Px(52.0f), top + Px(52.0f)));
        FillRect(tile, Fade(col::kAccent, 0.14f), 14.0f);
        DrawIcon(icon, ImVec2(tile.Min.x + Px(13.0f), tile.Min.y + Px(13.0f)), 26.0f, col::kAccent, 1.8f);
        float ty = top;
        DrawLabel(kFactTitle, ImVec2(tx, ty), col::kText, Ellipsize(kFactTitle, title, tw));
        ty += LineHeight(kFactTitle) + Px(4.0f);
        // A program's name in the mono type, where the line has it.
        const size_t at = mono.empty() ? std::string::npos : text.find(mono);
        if (at == std::string::npos) {
          ty += DrawParagraph(kFactText, ImVec2(tx, ty), tw, 1.45f, ink::kWarm, text);
        } else {
          constexpr Type kMono{Font::kMonoMedium, 15};
          const std::string before = text.substr(0, at);
          float lx = tx;
          DrawLabel(kFactText, ImVec2(lx, ty), ink::kWarm, before, Px(17.0f * 1.45f));
          lx += MeasureText(kFactText, before).x;
          DrawLabel(kMono, ImVec2(lx, ty), ink::kWarm, mono, Px(17.0f * 1.45f));
          lx += MeasureText(kMono, mono).x;
          DrawLabel(kFactText, ImVec2(lx, ty), ink::kWarm, text.substr(at + mono.size()), Px(17.0f * 1.45f));
          ty += Px(17.0f * 1.45f);
        }
        if (status) {
          const ImU32 color = enough ? ink::kGreen : ink::kRed;
          ty += Px(4.0f);
          ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(tx + Px(4.0f), ty + LineHeight(kFree) * 0.5f), Px(4.0f), color, 16);
          DrawLabel(kFree, ImVec2(tx + Px(16.0f), ty), color, status);
          ty += LineHeight(kFree);
        }
        y = std::max(ty, tile.Max.y) + Px(16.0f);
        hairline(y);
      };
      fact(Icon::kDisc, t_.need_iso, Format(t_.need_iso_hint, game::kName), "", nullptr);
      fact(Icon::kFolder, t_.install_here, Format(t_.install_here_hint, game::kRecompExecutable), game::kRecompExecutable, nullptr);
      const std::string space = Format(t_.space_free, Gigabytes(free));
      fact(Icon::kDrive, t_.need_space, Format(t_.space_needed, Gigabytes(game::kInstalledBytes)), "", space.c_str());
      y += Px(22.0f);
      note(t_.own_copy);
      y += Px(30.0f);
      const bool start = PillButton("##start", ImVec2(x, y), main, t_.start).pressed;
      default_focus();
      if (start || a_hint) SetStep(InstallStep::kChooseIso);
      second.key = PadButton::kB;
      if (PillButton("##quit", ImVec2(x + PillWidth(main, t_.start) + Px(18.0f), y), second, t_.quit).pressed || back_pressed) {
        AskQuit();
      }
      break;
    }

    case InstallStep::kChooseIso: {
      const bool checking = iso_check_.valid();
      const bool valid = !checking && iso_ && iso_->result == IsoCheck::Result::kValid;
      const bool invalid = !checking && iso_ && !valid;
      char kicker[48];
      std::snprintf(kicker, sizeof(kicker), t_.step_of, 2, 4);
      heading(kicker, t_.choose_title, Format(t_.choose_text, game::kName), col::kText);
      y += Px(26.0f);
      bool browse_pressed = x_pressed;

      // The drop zone, with Browse in it: the main action while there is no file, an outline once there is a good one.
      {
        constexpr Type kDrop{Font::kUiBold, 20};
        const float inner = Px(64.0f + 16.0f) + LineHeight(kDrop) + Px(16.0f + 52.0f);
        const ImRect zone(ImVec2(x, y), ImVec2(x + width, y + inner + Px(64.0f)));
        FillRect(zone, Hex(0x060202, 115), 22.0f);
        DashedRect(zone, invalid ? Fade(ink::kRed, 0.6f) : valid ? Fade(ink::kGreen, 0.5f) : Hex(0xF2EEE6, 89), 22.0f, 7.0f, 5.0f, 2.0f);
        const float cx = zone.GetCenter().x;
        float zy = zone.Min.y + Px(32.0f);
        ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(cx, zy + Px(32.0f)), Px(32.0f), Fade(col::kAccent, 0.14f), 48);
        DrawIcon(Icon::kUpload, ImVec2(cx - Px(15.0f), zy + Px(17.0f)), 30.0f, col::kAccent, 1.8f);
        zy += Px(64.0f + 16.0f);
        LabelCenter(kDrop, cx, zy, col::kText, t_.drop_here);
        zy += LineHeight(kDrop) + Px(16.0f);
        PillSpec browse = valid ? SoftPill(PadButton::kX) : MainPill(PadButton::kA, 52.0f, 18.0f);
        if (valid) {
          browse.look = PillLook::kOutline;
          browse.font = 18.0f;
          browse.disc = 34.0f;
          browse.pad = 24.0f;
        }
        browse.disc = 34.0f;
        browse.has_key = !checking;
        browse.pad = 24.0f;
        if (PillButton("##browse", ImVec2(cx - PillWidth(browse, t_.browse_file) * 0.5f, zy), browse, t_.browse_file, !checking).pressed) {
          browse_pressed = true;
        }
        if (!iso_ && !checking) {
          default_focus();
          if (a_hint) browse_pressed = true;
        }
        y = zone.Max.y + Px(16.0f);
      }

      // The file: being checked, valid, or why it cannot be used.
      constexpr Type kFile{Font::kMonoBold, 16};
      constexpr Type kSub{Font::kUiRegular, 16};
      if (checking || valid) {
        const float h = Px(36.0f) + LineHeight(kFile) + Px(4.0f) + LineHeight(kSub);
        const ImRect card(ImVec2(x, y), ImVec2(x + width, y + h));
        DrawPanel(card);
        if (valid) StrokeRect(card, Fade(ink::kGreen, 0.45f), 22.0f);
        const ImVec2 icon(card.Min.x + Px(45.0f), card.GetCenter().y);
        if (checking) {
          Spinner(icon, 44.0f, 4.0f);
        } else {
          CheckDisc(icon, 44.0f);
        }
        const float tx = card.Min.x + Px(85.0f);
        const float tw = card.Max.x - Px(23.0f) - tx;
        const float ty = card.Min.y + Px(18.0f);
        DrawLabel(kFile, ImVec2(tx, ty), col::kText, Ellipsize(kFile, checking ? iso_pending_ : Utf8(iso_->path.filename()), tw));
        const std::string sub = checking ? std::string(t_.checking_iso)
                                         : std::string(t_.iso_valid) + " \xC2\xB7 " + Format(t_.iso_detail, game::kName, game::kRegion) +
                                               " \xC2\xB7 " + Gigabytes(iso_->file_size) + " GB";
        DrawLabel(kSub, ImVec2(tx, ty + LineHeight(kFile) + Px(4.0f)), checking ? ink::kWarm : Hex(0xA5E8C4), Ellipsize(kSub, sub, tw));
        y = card.Max.y;
      } else if (invalid) {
        // Why, the file and what was found in it; another try (the main action).
        const char* error_title = t_.wrong_game_title;
        std::string error_text = Format(t_.wrong_game_text, game::kName);
        std::string detected;
        switch (iso_->result) {
          case IsoCheck::Result::kOtherVersion: {
            error_title = t_.wrong_version_title;
            error_text = Format(t_.wrong_version_text, game::kName, game::kRegion);
            char crc[16];
            std::snprintf(crc, sizeof(crc), "%08X", iso_->crc);
            detected = Format("%s \xC2\xB7 CRC %s", game::kName, crc);
            break;
          }
          case IsoCheck::Result::kOtherGame: {
            char id[32];
            std::snprintf(id, sizeof(id), "Title ID %08X", iso_->title_id);
            detected = id;
            break;
          }
          case IsoCheck::Result::kNoExecutable:
            detected = t_.detected_no_xex;
            break;
          case IsoCheck::Result::kNotXbox:
            detected = t_.detected_none;
            break;
          default:
            error_title = t_.unreadable_title;
            error_text = t_.unreadable_text;
            detected = t_.detected_none;
            break;
        }
        constexpr Type kErrorTitle{Font::kUiExtraBold, 20};
        constexpr Type kText{Font::kUiRegular, 16};
        constexpr Type kTerm{Font::kUiRegular, 15};
        constexpr Type kValue{Font::kMono, 14};
        const float tx = x + Px(85.0f);
        const float tw = x + width - Px(23.0f) - tx;
        const float text_h = DrawParagraph(kText, ImVec2(0, 0), tw, 1.45f, 0, error_text, false);
        const float row = LineHeight(kTerm);
        const float h = Px(40.0f) + LineHeight(kErrorTitle) + Px(8.0f) + text_h + Px(12.0f) + row * 2.0f + Px(6.0f) + Px(14.0f + 46.0f);
        const ImRect card(ImVec2(x, y), ImVec2(x + width, y + h));
        FillRect(card, Hex(0x3C0A08, 153), 22.0f);
        StrokeRect(card, Fade(ink::kRed, 0.55f), 22.0f);
        const ImVec2 icon(card.Min.x + Px(45.0f), card.Min.y + Px(43.0f));
        ImGui::GetWindowDrawList()->AddCircleFilled(icon, Px(22.0f), Fade(ink::kRed, 0.18f), 48);
        DrawIcon(Icon::kWarning, ImVec2(icon.x - Px(11.0f), icon.y - Px(11.0f)), 22.0f, ink::kRed, 2.0f);
        float ty = card.Min.y + Px(20.0f);
        DrawLabel(kErrorTitle, ImVec2(tx, ty), Hex(0xFFB3AE), Ellipsize(kErrorTitle, error_title, tw));
        ty += LineHeight(kErrorTitle) + Px(8.0f);
        ty += DrawParagraph(kText, ImVec2(tx, ty), tw, 1.45f, Hex(0xE2D8D2), error_text) + Px(12.0f);
        const float value_x = tx + Px(164.0f);
        DrawLabel(kTerm, ImVec2(tx, ty), ink::kWarmNote, t_.file_label);
        DrawLabel(kValue, ImVec2(value_x, ty), col::kText, Ellipsize(kValue, Utf8(iso_->path.filename()), tw - Px(164.0f)), row);
        ty += row + Px(6.0f);
        DrawLabel(kTerm, ImVec2(tx, ty), ink::kWarmNote, t_.detected_label);
        DrawLabel(kValue, ImVec2(value_x, ty), col::kText, Ellipsize(kValue, detected, tw - Px(164.0f)), row);
        ty += row + Px(14.0f);
        PillSpec other = MainPill(PadButton::kA, 46.0f, 16.0f);
        other.disc = 30.0f;
        other.pad = 20.0f;
        if (PillButton("##other", ImVec2(tx, ty), other, t_.choose_other).pressed || a_hint) {
          browse_pressed = true;
        }
        default_focus();
        y = card.Max.y;
      }
      if (!install_error_.empty()) {
        constexpr Type kError{Font::kUiBold, 17};
        y += Px(14.0f);
        DrawIcon(Icon::kWarning, ImVec2(x, y + LineHeight(kError) * 0.5f - Px(10.0f)), 20.0f, ink::kRed, 2.0f);
        DrawLabel(kError, ImVec2(x + Px(30.0f), y), ink::kRed, Ellipsize(kError, install_error_, width - Px(30.0f)));
        y += LineHeight(kError);
      }
      if (browse_pressed && !checking) {
        BrowseIso();
      }

      // Extract and install: the main action once the file is valid; grey before.
      y += Px(26.0f);
      main.halo = main.halo && valid;
      const bool extract = PillButton("##extract", ImVec2(x, y), main, t_.extract, valid).pressed;
      if (valid) {
        default_focus();
      }
      if (extract || (a_hint && valid)) {
        uint64_t free = FreeSpace(AssetsFolder(exe_dir_).parent_path());
        uint64_t needed = iso_->image.total_bytes + 64ull * 1024 * 1024;
        if (free && free < needed) {
          install_error_ = Format(t_.no_space, Gigabytes(needed), Gigabytes(free));
        } else {
          install_error_.clear();
          rate_ = 0.0;
          rate_time_ = {};
          extraction_.Start(iso_->path, iso_->image, AssetsFolder(exe_dir_));
          SetStep(InstallStep::kExtracting);
        }
      }
      if (PillButton("##back", ImVec2(x + PillWidth(main, t_.extract) + Px(18.0f), y), second, t_.back).pressed || back_pressed) {
        SetStep(InstallStep::kWelcome);
      }
      break;
    }

    case InstallStep::kExtracting: {
      Extraction::Progress progress = extraction_.Get();
      const bool done = progress.state == Extraction::State::kDone;
      const bool failed = progress.state == Extraction::State::kFailed;
      // While it runs, the game's own words (game.cpp) if it has them.
      const game::GameTexts& own = game::GameTextsFor(language_);
      const char* extracting_title = own.extracting_title ? own.extracting_title : t_.extracting_title;
      const char* extracting_text = own.extracting_text ? own.extracting_text : t_.extracting_text;
      const char* title = done ? t_.extracted_title : failed ? t_.extract_failed_title : extracting_title;
      const char* text = done ? t_.extracted_text : failed ? t_.extract_failed_hint : extracting_text;
      char kicker[48];
      std::snprintf(kicker, sizeof(kicker), t_.step_of, 3, 4);
      heading(kicker, title, text, failed ? Hex(0xFF8A84) : col::kText);
      y += Px(30.0f);

      // A panel: the percentage and the time left, the bar, the file being written (or what went wrong), the ISO.
      constexpr Type kPercent{Font::kTitle, 84};
      constexpr Type kTime{Font::kUiSemiBold, 18};
      constexpr Type kPath{Font::kMono, 14};
      constexpr Type kLine{Font::kUiRegular, 16};
      const float rows = Px(22.0f) + LineHeight(kLine) * (failed ? 3.0f : 2.0f) + Px(12.0f) * (failed ? 2.0f : 1.0f);
      const ImRect card(ImVec2(x, y), ImVec2(x + width, y + Px(62.0f) + Px(84.0f) + Px(22.0f + 14.0f) + rows));
      DrawPanel(card);
      const float cx = card.Min.x + Px(31.0f);
      const float cw = card.GetWidth() - Px(62.0f);
      float cy = card.Min.y + Px(31.0f);
      const float fraction = progress.total ? float(double(progress.done) / double(progress.total)) : 0.0f;
      const int percent = done ? 100 : std::min(99, int(fraction * 100.0f));
      char percent_text[16];
      std::snprintf(percent_text, sizeof(percent_text), "%d %%", percent);
      DrawLabel(kPercent, ImVec2(cx, cy), failed ? Hex(0xFF8A84) : col::kText, percent_text, Px(84.0f));
      std::string left = "\xE2\x80\x94";
      if (rate_ > 1.0 && progress.total > progress.done) {
        const int seconds = int(double(progress.total - progress.done) / rate_ + 0.5);
        char mmss[16];
        std::snprintf(mmss, sizeof(mmss), "%02d:%02d", seconds / 60, seconds % 60);
        left = mmss;
      }
      const std::string eta = done ? std::string(t_.finished) : failed ? std::string(t_.stopped) : Format(t_.time_left, left);
      // On the percentage's baseline.
      const float baseline = cy + Px(84.0f) * 0.5f + Px(84.0f) * (0.995f - 1.24f * 0.5f);
      DrawLabel(kTime, ImVec2(cx + cw - MeasureText(kTime, eta).x, baseline - Px(18.0f) * 1.066f), ink::kWarm, eta, Px(18.0f) * 1.366f);
      cy += Px(84.0f + 22.0f);
      const ImRect bar(ImVec2(cx, cy), ImVec2(cx + cw, cy + Px(14.0f)));
      FillRect(bar, Hex(0xFFFFFF, 31), 7.0f);
      const float shown = done ? 1.0f : fraction;
      if (shown > 0.0f) {
        FillRect(ImRect(bar.Min, ImVec2(bar.Min.x + std::max(bar.GetHeight(), bar.GetWidth() * shown), bar.Max.y)),
                 failed ? ink::kRed : col::kAccent, 7.0f);
      }
      cy += Px(14.0f + 22.0f);
      auto line = [&](Icon icon, ImU32 icon_color, const Type& type, ImU32 color, const std::string& value, float stroke) {
        const float h = LineHeight(kLine);
        DrawIcon(icon, ImVec2(cx, cy + h * 0.5f - Px(9.0f)), 18.0f, icon_color, stroke);
        DrawLabel(type, ImVec2(cx + Px(30.0f), cy), color, Ellipsize(type, value, cw - Px(30.0f)), h);
        cy += h + Px(12.0f);
      };
      constexpr char kSeparator = char(std::filesystem::path::preferred_separator);
      std::string folder = Utf8(AssetsFolder(exe_dir_).parent_path().filename()) + kSeparator;
      std::string file = progress.current;
      std::replace(file.begin(), file.end(), '/', kSeparator);
      const std::string path = failed && !progress.error_path.empty() ? progress.error_path
                               : done || file.empty()                 ? folder + "assets"
                                                                      : folder + "assets" + kSeparator + file;
      line(Icon::kFolder, ink::kWarmNote, kPath, col::kText, path, 1.8f);
      if (failed) line(Icon::kWarning, ink::kRed, kLine, Hex(0xFFB3AE), progress.error, 2.0f);
      line(Icon::kCheck, ink::kGreen, kLine, Hex(0xA5E8C4), t_.iso_ok, 3.0f);
      y = card.Max.y + Px(26.0f);

      if (done) {
        const bool next = PillButton("##continue", ImVec2(x, y), main, t_.continue_label).pressed;
        default_focus();
        if (next || a_hint) SetStep(InstallStep::kDone);
        if (!achievements_requested_) {
          LoadAchievements();  // the game can write their list now
        }
      } else if (failed) {
        if (PillButton("##back", ImVec2(x, y), second, t_.back).pressed || back_pressed) {
          SetStep(InstallStep::kChooseIso);
        }
        default_focus();
      } else {
        PillSpec cancel = second;
        cancel.look = PillLook::kDanger;
        if (PillButton("##cancel", ImVec2(x, y), cancel, t_.cancel_install).pressed || back_pressed) {
          extraction_.Cancel();
          SetStep(InstallStep::kChooseIso);
        }
      }
      break;
    }

    case InstallStep::kDone: {
      // The game's own words (game.cpp), or the launcher's: a check, the title, its line; deleting the ISO.
      const game::GameTexts& own = game::GameTextsFor(language_);
      y = window.Min.y + Px(220.0f);
      const ImVec2 check(x + Px(48.0f), y + Px(48.0f));
      ImGui::GetWindowDrawList()->AddCircleFilled(check, Px(58.0f), Fade(ink::kGreen, 0.15f), 64);
      CheckDisc(check, 96.0f);
      y += Px(96.0f + 30.0f);
      heading("", own.done_title ? own.done_title : t_.done_title, own.done_text ? own.done_text : t_.done_text, col::kText);
      y += Px(22.0f);
      note(t_.delete_iso);
      y += Px(34.0f);
      const bool play = PillButton("##play", ImVec2(x, y), main, t_.nav_play).pressed;
      default_focus();
      if (play || a_hint) {
        // Without a profile yet, the launcher first asks for one (page_profile.cpp); then Play. The first run ends
        // either way: left on, this screen stayed in front of "Compiling shaders", whose poll then never ran (the
        // game started at a later click, even Review settings', and a second Play waited for the first compile).
        if (profiles::Load().Current()) {
          result_ = Result::kPlay;
        }
        installing_ = false;
      }
      second.key = PadButton::kX;
      if (PillButton("##review", ImVec2(x + PillWidth(main, t_.nav_play) + Px(18.0f), y), second, t_.review_settings).pressed ||
          x_pressed) {
        installing_ = false;
        // The settings are not redrawn yet: Home until they are.
        Navigate(Page::kDisplay, false);
      }
      break;
    }
  }

  PageBar(window, 72.0f, 30.0f, false);
}

}  // namespace launcher
