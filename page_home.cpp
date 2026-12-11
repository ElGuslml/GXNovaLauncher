// GXNova's Home (Gustavo's redesign of 2026-12-11, WoR-Inicio): the game's name and Play over its picture, and the
// achievements, the screen and a new version in cards at the bottom. On the 1920 x 1080 board (ui/board.h).

#include <algorithm>
#include <cstdio>
#include <functional>
#include <iterator>
#include <string>
#include <vector>

#include "app.h"
#include "game.h"
#include "pages.h"
#include "ui/board.h"

namespace launcher {

using namespace ui;

namespace {

constexpr float kMargin = 120.0f;
// The cards: their size and the space between them (dp), their text's types.
constexpr float kCardWidth = 544.0f;
constexpr float kCardHeight = 116.0f;
constexpr float kCardGap = 24.0f;
constexpr Type kLabel{Font::kMono, 14, 0.14f};
constexpr Type kValue{Font::kUiBold, 24};
constexpr Type kSub{Font::kUiRegular, 16};

std::string SizeText(Size size) { return std::to_string(size.first) + " × " + std::to_string(size.second); }

// A release's number, without its tag's v.
std::string Number(const Release& release) {
  const std::string& tag = release.tag;
  return tag.size() > 1 && (tag[0] == 'v' || tag[0] == 'V') ? tag.substr(1) : tag;
}

std::string Megabytes(uint64_t bytes) {
  char text[32];
  std::snprintf(text, sizeof(text), "%.1f MB", double(bytes) / (1024.0 * 1024.0));
  return text;
}

ImRect CardRect(const ImRect& window, int index) {
  const float x = window.Min.x + Px(kMargin) + float(index) * Px(kCardWidth + kCardGap);
  const float y = window.Max.y - Px(1080.0f - 852.0f);
  return ImRect(ImVec2(x, y), ImVec2(x + Px(kCardWidth), y + Px(kCardHeight)));
}

// A card's panel and its icon; its text's area (the card's height).
ImRect DrawCard(const ImRect& r, Icon icon, ImU32 color, float tint, const ItemState& state) {
  FillRect(r, col::kGlassCard, 20.0f);
  if (state.hovered) FillRect(r, Hex(0xFFFFFF, 13), 20.0f);
  StrokeRect(r, Hex(0xFFFFFF, state.hovered ? 64 : 23), 20.0f);
  const float cy = r.GetCenter().y;
  ImRect tile(ImVec2(r.Min.x + Px(29.0f), cy - Px(28.0f)), ImVec2(r.Min.x + Px(85.0f), cy + Px(28.0f)));
  FillRect(tile, Fade(color, tint), 16.0f);
  DrawIcon(icon, ImVec2(tile.Min.x + Px(14.0f), tile.Min.y + Px(14.0f)), 28.0f, color, 1.8f);
  if (state.focused) FocusHalo(r, 20.0f, 4.0f, 3.0f);
  return ImRect(ImVec2(r.Min.x + Px(107.0f), r.Min.y), ImVec2(r.Max.x - Px(29.0f), r.Max.y));
}

// A card's label, its value and a bar.
void CardWithBar(const ImRect& area, std::string_view label, const Type& type, std::string_view value, float fraction,
                 ImU32 color) {
  const float label_h = LineHeight(kLabel);
  const float value_h = LineHeight(kValue);
  float y = area.GetCenter().y - (label_h + Px(6.0f) + value_h + Px(12.0f)) * 0.5f;
  DrawLabel(kLabel, ImVec2(area.Min.x, y), ink::kLabel, label);
  y += label_h + Px(6.0f);
  DrawLabel(type, ImVec2(area.Min.x, y), ink::kWhite, Ellipsize(type, value, area.GetWidth()), value_h);
  y += value_h + Px(6.0f);
  ImRect bar(ImVec2(area.Min.x, y), ImVec2(area.Max.x, y + Px(6.0f)));
  FillRect(bar, Hex(0xFFFFFF, 26), 3.0f);
  if (fraction > 0.0f) {
    const float w = std::max(bar.GetHeight(), bar.GetWidth() * std::min(fraction, 1.0f));
    FillRect(ImRect(bar.Min, ImVec2(bar.Min.x + w, bar.Max.y)), color, 3.0f);
  }
}

// A card's label (with a badge after it), its value and a second line. Where the second line is drawn.
ImVec2 CardWithLine(const ImRect& area, std::string_view label, std::string_view value, std::string_view line,
                    ImU32 line_color, const char* badge) {
  constexpr Type kBadge{Font::kUiExtraBold, 12, 0.08f};
  const float label_h = LineHeight(kLabel);
  const float value_h = LineHeight(kValue);
  float y = area.GetCenter().y - (label_h + Px(12.0f) + value_h + LineHeight(kSub)) * 0.5f;
  DrawLabel(kLabel, ImVec2(area.Min.x, y), ink::kLabel, label);
  if (badge) {
    const float x = area.Min.x + MeasureText(kLabel, label).x + Px(10.0f);
    const float half = (LineHeight(kBadge) + Px(4.0f)) * 0.5f;
    const float cy = y + label_h * 0.5f;
    ImRect r(ImVec2(x, cy - half), ImVec2(x + MeasureText(kBadge, badge).x + Px(18.0f), cy + half));
    FillRect(r, ink::kYellow, kPill);
    DrawLabel(kBadge, ImVec2(r.Min.x + Px(9.0f), r.Min.y), col::kOnAccent, badge, r.GetHeight());
  }
  y += label_h + Px(6.0f);
  DrawLabel(kValue, ImVec2(area.Min.x, y), ink::kWhite, Ellipsize(kValue, value, area.GetWidth()));
  y += value_h + Px(6.0f);
  DrawLabel(kSub, ImVec2(area.Min.x, y), line_color, Ellipsize(kSub, line, area.GetWidth()));
  return ImVec2(area.Min.x, y);
}

}  // namespace

void App::HomePage(ImVec2 size) {
  Board board(size);
  const ImRect window = BoardWindow(size);
  const ImGuiContext& g = *GImGui;
  const ImGuiID focused_before = g.NavCursorVisible ? g.NavId : 0;
  const Options& o = settings_.o;
  const float left = window.Min.x + Px(kMargin);
  // A dialog or "Starting the game…" over it: they have the footer.
  const bool covered = confirm_.open || game_running_;
  bool ask_quit = false;
  Background(size, 0.0f);

  // The name, from the top: the series in the accent, the title on two lines at most.
  float y = window.Min.y + Px(232.0f);
  {
    constexpr Type kKicker{Font::kUiBold, 22, 0.42f};
    DrawLabel(kKicker, ImVec2(left, y), col::kAccent, Upper(game::kArtKicker));
    y += LineHeight(kKicker) + Px(18.0f);
    Type title{Font::kTitle, 118, -0.025f};
    const float width = Px(1000.0f);
    while (title.size > 60.0f && DrawParagraph(title, ImVec2(0, 0), width, 0.98f, 0, game::kArtTitle, false) >
                                     Px(title.size * 0.98f * 2.5f)) {
      title.size -= 6.0f;
    }
    y += DrawParagraph(title, ImVec2(left, y), width, 0.98f, col::kText, game::kArtTitle) + Px(30.0f);
  }

  // The versions: the game's, and what draws it.
  {
    constexpr Type kMeta{Font::kMonoMedium, 15, 0.08f};
    const std::string version = std::string("v") + kVersion;
    const char* drawn_by = o.native   ? "NATIVEXRENDERER \xC2\xB7 VULKAN"
                           : o.vulkan ? "XENOS \xC2\xB7 VULKAN"
                                      : "XENOS \xC2\xB7 DIRECT3D 12";
    const float h = LineHeight(kMeta);
    DrawLabel(kMeta, ImVec2(left, y), ink::kQuiet, version);
    const float x = left + MeasureText(kMeta, version).x + Px(14.0f);
    ImGui::GetWindowDrawList()->AddCircleFilled(ImVec2(x + Px(2.0f), y + h * 0.5f), Px(2.0f), Hex(0x5E6E79), 12);
    DrawLabel(kMeta, ImVec2(x + Px(18.0f), y), ink::kQuiet, drawn_by);
    y += h + Px(18.0f);
  }

  // The time played with this profile.
  {
    constexpr Type kTime{Font::kUiSemiBold, 24};
    std::string played;
    for (const ProfileGame& profile_game : profile_games_) {
      if (profile_game.current && profile_game.playtime.seconds > 0) {
        char text[96];
        std::snprintf(text, sizeof(text), t_.hours_played, HoursText(profile_game.playtime.seconds).c_str());
        played = text;
      }
    }
    if (played.empty() && !profile_games_loading_.valid()) played = t_.no_session;
    const float h = LineHeight(kTime);
    if (!played.empty()) {
      DrawIcon(Icon::kTimer, ImVec2(left, y + h * 0.5f - Px(12.0f)), 24.0f, ink::kQuiet, 2.0f);
      DrawLabel(kTime, ImVec2(left + Px(36.0f), y), ink::kSoft, played);
    }
    y += h + Px(44.0f);
  }

  // Play, the page's first focus, and Quit beside it.
  ImGuiID play_id = 0;
  {
    constexpr Type kPlay{Font::kUiExtraBold, 34};
    const float width = Px(16.0f + 64.0f + 22.0f) + MeasureText(kPlay, t_.nav_play).x + Px(52.0f);
    ImRect r(ImVec2(left, y), ImVec2(left + width, y + Px(96.0f)));
    ItemState state = Item("##play", r);
    play_id = ImGui::GetItemID();
    page_focus_ = play_id;
    ImGui::SetItemDefaultFocus();
    DrawShadow(r, kPill, 18.0f, 60.0f, Fade(col::kAccent, 0.45f));
    // Its ring: with the focus, and while nothing shows it (Enter plays).
    if (state.focused) {
      FocusHalo(r, kPill, 5.0f, 4.0f);
    } else if (!g.NavCursorVisible || covered) {
      DrawHalo(r, kPill, 5.0f, 4.0f);
    }
    FillRect(r, state.hovered ? Brighten(col::kAccent) : col::kAccent, kPill);
    const ImVec2 disc(r.Min.x + Px(48.0f), r.GetCenter().y);
    ImGui::GetWindowDrawList()->AddCircleFilled(disc, Px(32.0f), col::kOnAccent, 64);
    DrawIcon(Icon::kPlay, ImVec2(disc.x - Px(13.0f), disc.y - Px(13.0f)), 26.0f, col::kAccent, 0.0f, true);
    DrawLabel(kPlay, ImVec2(r.Min.x + Px(102.0f), r.Min.y), col::kOnAccent, t_.nav_play, r.GetHeight());
    if (state.pressed) result_ = Result::kPlay;

    PillSpec quit;
    quit.height = 60.0f;
    quit.font = 20.0f;
    quit.icon = Icon::kExit;
    ask_quit = PillButton("##quit", ImVec2(r.Max.x + Px(28.0f), r.GetCenter().y - Px(30.0f)), quit, t_.quit).pressed;
  }

  // The cards, from the bottom.
  int cards = 0;
  // The achievements (their page and the settings' are not redrawn yet: the cards open nothing until then).
  {
    const ImRect r = CardRect(window, cards++);
    ItemState state;
    if (old_pages_) {
      state = Item("##achievements", r);
      if (state.pressed) Navigate(Page::kAchievements, PressedByNav());
    }
    char text[96] = "\xE2\x80\xA6";
    float fraction = 0.0f;
    if (achievements_ && !achievements_->items.empty()) {
      std::snprintf(text, sizeof(text), t_.home_achievements, achievements_->unlocked,
                    int(achievements_->items.size()), int(achievements_->gamerscore));
      fraction = float(achievements_->unlocked) / float(achievements_->items.size());
    }
    CardWithBar(DrawCard(r, Icon::kCup, col::kAccent, 0.14f, state), Upper(t_.nav_achievements), kValue, text, fraction,
                col::kAccent);
  }
  // The screen: its size and frame rate; what enlarges or smooths the image, and V-Sync.
  {
    const ImRect r = CardRect(window, cards++);
    ItemState state;
    if (old_pages_) {
      state = Item("##display", r);
      if (state.pressed) Navigate(Page::kDisplay, PressedByNav());
    }
    std::string screen = SizeText(settings_.OutputSize());
    if (*game::kFrameRateCvar) {
      for (const game::FrameRate& rate : game::kFrameRates) {
        if (rate.value == o.frame_rate) {
          screen += " \xC2\xB7 ";
          screen += rate.fps == 0 ? std::string(t_.framerate_unlimited) : std::to_string(rate.fps) + " FPS";
        }
      }
    }
    std::string image;
    if (o.native && o.upscaler != kUpscaleOff) {
      const char* const upscalers[] = {"", "FSR 1", "NIS", "FSR 3.1", "DLSS"};
      const char* const qualities[] = {t_.quality_native,      t_.quality_ultra,       t_.quality_quality,
                                       t_.quality_balanced,    t_.quality_performance, t_.quality_ultra_performance};
      static_assert(std::size(upscalers) == kUpscalerCount && std::size(qualities) == kUpscaleQualityCount);
      image = o.upscaler == kUpscaleDlss && o.upscale_quality == kQualityNative
                  ? std::string("DLAA")
                  : std::string(upscalers[o.upscaler]) + " " + qualities[o.upscale_quality];
    } else if (o.native && o.native_aa != kAaOff) {
      image = o.native_aa == kFxaa ? "FXAA" : "SMAA";
    }
    if (!image.empty()) image += " \xC2\xB7 ";
    image += o.vsync ? t_.vsync_on : t_.vsync_off;
    CardWithLine(DrawCard(r, Icon::kMonitor, ink::kCyan, 0.1f, state), Upper(t_.home_display), screen, image,
                 ink::kQuiet, nullptr);
  }
  // A new version, while there is one: pressed (or Y), it is downloaded and installed, and the launcher opens again
  // in it.
  const Release* newer = update_url_.empty() ? nullptr : NewerRelease();
  const Update::Progress progress = update_.Get();
  const bool updating = progress.state == Update::State::kDownloading || progress.state == Update::State::kVerifying ||
                        progress.state == Update::State::kInstalling || progress.state == Update::State::kDone;
  bool start_update = false;
  if (newer) {
    const ImRect r = CardRect(window, cards++);
    ItemState state = Item("##update", r, !updating);
    const ImRect area = DrawCard(r, Icon::kDownload, ink::kYellow, 0.12f, state);
    const std::string label = Upper(t_.hint_update);
    char value[160];
    std::snprintf(value, sizeof(value), t_.home_update_ready, Number(*newer).c_str());
    if (updating) {
      float fraction = 1.0f;
      if (progress.state == Update::State::kDownloading) {
        std::snprintf(value, sizeof(value), t_.update_downloading, Megabytes(progress.done).c_str(),
                      Megabytes(progress.total).c_str());
        fraction = progress.total ? float(double(progress.done) / double(progress.total)) : 0.0f;
      } else {
        std::snprintf(value, sizeof(value), "%s",
                      progress.state == Update::State::kVerifying ? t_.update_verifying : t_.update_installing);
      }
      CardWithBar(area, label, Type{Font::kUiBold, 20}, value, fraction, ink::kYellow);
    } else if (progress.state == Update::State::kFailed) {
      std::string reason = progress.error;
      char text[512];
      if (progress.problem == Update::Problem::kNoChecksum) {
        reason = t_.update_no_checksum;
      } else if (progress.problem == Update::Problem::kChecksumMismatch) {
        reason = t_.update_checksum_mismatch;
      } else if (progress.problem == Update::Problem::kInUse) {
        std::snprintf(text, sizeof(text), t_.update_in_use, progress.detail.c_str());
        reason = text;
      }
      std::snprintf(text, sizeof(text), t_.update_failed, reason.c_str());
      CardWithLine(area, label, value, text, ink::kRed, nullptr);
    } else {
      // The button named in the line by its letter; a PlayStation controller's triangle by its mark.
      const bool mark = !*GlyphLabel(PadButton::kY);
      char text[160];
      std::snprintf(text, sizeof(text), t_.home_update_press, mark ? "\x01" : GlyphLabel(PadButton::kY));
      const std::string line = text;
      const size_t at = mark ? line.find('\x01') : std::string::npos;
      if (at == std::string::npos) {
        CardWithLine(area, label, value, line, ink::kQuiet, t_.home_new);
      } else {
        const std::string before = line.substr(0, at);
        ImVec2 p = CardWithLine(area, label, value, before, ink::kQuiet, t_.home_new);
        p.x += MeasureText(kSub, before).x;
        DrawIcon(Icon::kPsTriangle, ImVec2(p.x, p.y + (LineHeight(kSub) - Px(18.0f)) * 0.5f), 18.0f, Hex(0x5BC489),
                 2.6f);
        DrawLabel(kSub, ImVec2(p.x + Px(18.0f), p.y), ink::kQuiet, line.substr(at + 1));
      }
    }
    const bool popup = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId);
    start_update = !updating && (state.pressed || (!popup && !covered && ButtonPressed(PadButton::kY)));
  }

  TopBar(window);
  HomeNotice(window);

  if (!covered) {
    std::vector<Hint> hints = {{HintKey::kA, t_.hint_select}, {HintKey::kBumpers, t_.hint_sections}};
    if (newer) hints.push_back({HintKey::kY, t_.update_button});
    hints.push_back({HintKey::kB, t_.quit});
    const BarPress press = BottomBar(window, hints, kMargin, 36.0f, true);
    if (press.pressed) {
      switch (press.key) {
        case HintKey::kA:  // what has the focus, as the button would
          ImGui::ActivateItemByID(focused_before ? focused_before : play_id);
          break;
        case HintKey::kLB:
          NextTab(-1);
          break;
        case HintKey::kRB:
          NextTab(1);
          break;
        case HintKey::kY:
          start_update = newer && !updating;
          break;
        case HintKey::kB:
          ask_quit = true;
          break;
        default:
          break;
      }
    }
  }
  if (start_update) {
    update_.Start(*newer, exe_dir_);
  }
  if (ask_quit) {
    AskQuit();
  }
}

void App::HomeNotice(const ImRect& window) {
  // What the player has to know, over the name, until its cross: the game did not start or closed with an error, the
  // saves were copied, the launcher was just updated.
  std::string title;
  std::string line;  // a smaller second line
  bool error = false;
  bool logs = false;
  std::function<void()> forget;
  char text[256];
  if (!start_error_.empty()) {
    title = start_error_;
    line = start_error_code_;
    error = true;
    forget = [this] { start_error_.clear(); };
  } else if (game_exit_code_ != 0) {
    // A crash's code (0xC0000005) in hexadecimal, a small one as it is.
    char code[16];
    std::snprintf(code, sizeof(code), game_exit_code_ < 0x10000 ? "%u" : "0x%08X", game_exit_code_);
    std::snprintf(text, sizeof(text), t_.game_closed_error, code);
    title = text;
    error = logs = true;
    forget = [this] { game_exit_code_ = 0; };
  } else if (!profile_notice_.empty()) {
    title = profile_notice_;
    error = profile_notice_error_;
    forget = [this] { profile_notice_.clear(); };
  } else if (!updated_from_.empty()) {
    std::snprintf(text, sizeof(text), t_.updated_to, kVersion);
    title = text;
    forget = [this] { updated_from_.clear(); };
  } else {
    return;
  }
  constexpr Type kTitle{Font::kUiExtraBold, 19};
  constexpr Type kLine{Font::kMono, 14};
  constexpr Type kLink{Font::kUiBold, 16};
  const float x = window.Min.x + Px(kMargin);
  const float y = window.Min.y + Px(128.0f);
  const float width = Px(860.0f);
  const float link_width = logs ? MeasureText(kLink, t_.open_logs).x : 0.0f;
  const float text_x = x + Px(22.0f + 40.0f + 18.0f);
  const float text_width = width - Px(22.0f + 40.0f + 18.0f) - Px(18.0f + 40.0f + 22.0f) - (logs ? link_width + Px(18.0f) : 0.0f);
  const float title_height = DrawParagraph(kTitle, ImVec2(0, 0), text_width, 1.366f, 0, title, false);
  const float lines = title_height + (line.empty() ? 0.0f : Px(4.0f) + LineHeight(kLine));
  ImRect r(ImVec2(x, y), ImVec2(x + width, y + std::max(Px(40.0f), lines) + Px(34.0f)));
  const ImU32 mark = error ? ink::kRed : ink::kGreen;
  const ImU32 title_color = error ? Hex(0xFFD1CE) : Hex(0xD3F5E3);
  DrawShadow(r, 18.0f, 16.0f, 40.0f, Hex(0x000000, 102));
  FillRect(r, error ? Hex(0x460C0A, 235) : Hex(0x0B2A1B, 235), 18.0f);
  StrokeRect(r, Fade(mark, 0.6f), 18.0f);
  const float cy = r.GetCenter().y;
  const ImVec2 disc(x + Px(42.0f), cy);
  ImDrawList* draw = ImGui::GetWindowDrawList();
  draw->AddCircleFilled(disc, Px(20.0f), Fade(mark, 0.2f), 40);
  DrawIcon(error ? Icon::kWarning : Icon::kCheck, ImVec2(disc.x - Px(10.0f), cy - Px(10.0f)), 20.0f, mark, 2.0f);
  const float text_y = cy - lines * 0.5f;
  DrawParagraph(kTitle, ImVec2(text_x, text_y), text_width, 1.366f, title_color, title);
  if (!line.empty()) {
    DrawLabel(kLine, ImVec2(text_x, text_y + title_height + Px(4.0f)), Hex(0xE2B5B1), line);
  }
  ImRect close(ImVec2(r.Max.x - Px(62.0f), cy - Px(20.0f)), ImVec2(r.Max.x - Px(22.0f), cy + Px(20.0f)));
  if (logs) {
    const float link_x = close.Min.x - Px(18.0f) - link_width;
    ImRect link(ImVec2(link_x, cy - Px(16.0f)), ImVec2(link_x + link_width, cy + Px(16.0f)));
    ItemState state = Item("##logs", link);
    DrawLabel(kLink, link.Min, state.hovered ? Hex(0xFFE3E1) : Hex(0xFFB3AE), t_.open_logs, link.GetHeight());
    if (state.focused) FocusHalo(link, 8.0f, 3.0f, 3.0f);
    if (state.pressed) OpenFolder(exe_dir_ / L"logs");
  }
  ItemState state = Item("##close_notice", close);
  if (state.hovered) draw->AddCircleFilled(close.GetCenter(), Px(20.0f), Hex(0xFFFFFF, 26), 40);
  draw->AddCircle(close.GetCenter(), Px(19.5f), Hex(0xFFFFFF, 51), 40, std::max(1.0f, Px(1.0f)));
  DrawIcon(Icon::kClose, ImVec2(close.GetCenter().x - Px(9.0f), cy - Px(9.0f)), 18.0f, title_color, 1.8f);
  if (state.focused) FocusHalo(close, kPill, 3.0f, 3.0f);
  if (state.pressed) {
    forget();
    RequestFocus(page_focus_, PressedByNav());
  }
}

}  // namespace launcher
