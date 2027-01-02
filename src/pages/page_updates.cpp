// Settings > Updates (launcher 3.30, Gustavo's "mods-galeria" mockup; the Updates tab of the 2026-10-28 mockup before):
// the installed version with the launcher's and the last check, a card with the state and the button that checks or
// installs the new version (with its progress), checking when the launcher opens, betas, and the release notes
// (Markdown from GitHub, its headings as colored tags) in the info sheet with the link to every version on GitHub. The
// updater is updater.h.

#ifndef _WIN32
#include <windows.h>  // localtime_s (posix/)
#endif
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <ctime>
#include <string>
#include <string_view>
#include <vector>

#include <imgui_internal.h>

#include "app.h"
#include "game.h"
#include "launcher_log.h"
#include "pages.h"
#include "ui/board.h"

namespace launcher {

using namespace ui;

namespace {

// Markdown's inline marks taken out: **bold**, *italic*, __bold__, `code`, [text](url) -> text, ![image](url) ->
// nothing, HTML tags (<img ...>, which GitHub's editor inserts for an uploaded picture; <br>, <p>) -> nothing. A single
// "_" stays (file names have them).
std::string PlainInline(std::string_view text) {
  std::string out;
  for (size_t i = 0; i < text.size();) {
    char c = text[i];
    if (c == '<' && i + 1 < text.size() &&
        (std::isalpha(static_cast<unsigned char>(text[i + 1])) || text[i + 1] == '/' || text[i + 1] == '!')) {
      size_t close = text.find('>', i);
      if (close != std::string_view::npos) {
        i = close + 1;
        continue;
      }
    }
    if (c == '_' && i + 1 < text.size() && text[i + 1] == '_') {
      i += 2;
      continue;
    }
    if (c == '*') {
      ++i;
      continue;
    }
    if (c == '`') {
      ++i;
      continue;
    }
    if (c == '!' && i + 1 < text.size() && text[i + 1] == '[') {
      size_t close = text.find("](", i);
      size_t end = close == std::string_view::npos ? close : text.find(')', close);
      if (end != std::string_view::npos) {
        i = end + 1;
        continue;
      }
    }
    if (c == '[') {
      size_t close = text.find("](", i);
      size_t end = close == std::string_view::npos ? close : text.find(')', close);
      if (end != std::string_view::npos) {
        out.append(text.substr(i + 1, close - i - 1));
        i = end + 1;
        continue;
      }
    }
    out += c;
    ++i;
  }
  return out;
}

std::string_view Trim(std::string_view text) {
  while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) text.remove_prefix(1);
  while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r')) text.remove_suffix(1);
  return text;
}

// "- item", "* item", "1. item": the item's text, or npos.
size_t ListMarker(std::string_view line) {
  if (line.size() >= 2 && (line[0] == '-' || line[0] == '*' || line[0] == '+') && line[1] == ' ') return 2;
  size_t digits = 0;
  while (digits < line.size() && digits < 3 && line[digits] >= '0' && line[digits] <= '9') ++digits;
  if (digits && digits + 1 < line.size() && (line[digits] == '.' || line[digits] == ')') && line[digits + 1] == ' ') {
    return digits + 2;
  }
  return std::string_view::npos;
}

// "2026-10-25T18:03:00Z" as the language's date.
std::string PublishedDate(const std::string& iso, uint32_t language) {
  std::tm utc = {};
  if (sscanf_s(iso.c_str(), "%d-%d-%dT%d:%d:%d", &utc.tm_year, &utc.tm_mon, &utc.tm_mday, &utc.tm_hour,
                  &utc.tm_min, &utc.tm_sec) != 6) {
    return iso.substr(0, 10);
  }
  utc.tm_year -= 1900;
  utc.tm_mon -= 1;
  std::time_t seconds = _mkgmtime(&utc);
  constexpr uint64_t kUnixEpoch = 116'444'736'000'000'000ULL;
  return FormatDate(uint64_t(seconds) * 10'000'000ULL + kUnixEpoch, language);
}

std::string Megabytes(uint64_t bytes) {
  char text[32];
  std::snprintf(text, sizeof(text), "%.1f", double(bytes) / (1024.0 * 1024.0));
  return text;
}

}  // namespace

std::string App::LastCheckedText() const {
  int64_t when = settings_.o.last_update_check;
  if (when <= 0) return t_.never;
  constexpr uint64_t kUnixEpoch = 116'444'736'000'000'000ULL;
  std::string date = FormatDate(uint64_t(when) * 10'000'000ULL + kUnixEpoch, language_);
  std::time_t seconds = std::time_t(when);
  std::tm local = {};
  if (localtime_s(&local, &seconds) == 0) {
    char time_text[16];
    std::snprintf(time_text, sizeof(time_text), " %02d:%02d", local.tm_hour, local.tm_min);
    date += time_text;
  }
  return date;
}

float App::ReleaseNotes(const std::string& markdown, ImVec2 pos, float width, bool draw) {
  constexpr Type kText{Font::kRegular, 15};
  constexpr Type kTag{Font::kBold, 12, 0.08f};
  constexpr float kLine = 1.45f;
  // Each heading is a tag in a color of its own (the mockup's "New", "Improvements", "Fixes"), its items' bullets in it.
  const ImU32 kColors[] = {col::kAccent, col::kGlyphX, col::kError, col::kGlyphY};
  int section = -1;
  float y = pos.y;
  std::string paragraph;
  int item_level = -1;  // the list item being gathered, or -1 for a paragraph
  bool quote = false;
  bool any = false;
  auto color = [&] { return section < 0 ? col::kAccent : kColors[section % 4]; };
  auto flush = [&] {
    if (paragraph.empty()) return;
    std::string text = PlainInline(paragraph);
    float indent = item_level >= 0 ? Px(18.0f) * float(item_level + 1) : quote ? Px(14.0f) : 0.0f;
    float height = DrawParagraph(kText, ImVec2(pos.x + indent, y), width - indent, kLine, col::kTextSoft, text, draw);
    if (draw && item_level >= 0) {
      float dot = Px(5.0f);
      ImVec2 center(pos.x + indent - Px(10.0f), y + Px(kText.size) * kLine * 0.5f);
      ImGui::GetWindowDrawList()->AddCircleFilled(center, dot * 0.5f, item_level ? col::kTextDim : color());
    }
    if (draw && quote) {
      FillRect(ImRect(ImVec2(pos.x, y + Px(2.0f)), ImVec2(pos.x + Px(3.0f), y + height - Px(2.0f))), col::kOutline, 1.5f);
    }
    y += height + Px(8.0f);
    paragraph.clear();
    any = true;
  };
  size_t start = 0;
  while (start <= markdown.size()) {
    size_t end = markdown.find('\n', start);
    std::string_view raw(markdown.data() + start, (end == std::string::npos ? markdown.size() : end) - start);
    start = end == std::string::npos ? markdown.size() + 1 : end + 1;
    size_t indent = 0;
    while (indent < raw.size() && (raw[indent] == ' ' || raw[indent] == '\t')) ++indent;
    std::string_view line = Trim(raw);
    // A line of HTML tags only (a picture, <p align="center">): nothing to read, a break between paragraphs.
    if (!line.empty() && line[0] == '<' && Trim(PlainInline(line)).empty()) line = {};
    if (line.empty()) {
      flush();
      item_level = -1;
      quote = false;
      continue;
    }
    if (line[0] == '#') {
      flush();
      item_level = -1;
      quote = false;
      while (!line.empty() && line[0] == '#') line.remove_prefix(1);
      std::string heading = Upper(PlainInline(Trim(line)));
      ++section;
      if (any) y += Px(10.0f);
      float tag_width = std::min(MeasureText(kTag, heading).x + Px(18.0f), width);
      ImRect tag(ImVec2(pos.x, y), ImVec2(pos.x + tag_width, y + LineHeight(kTag) + Px(6.0f)));
      if (draw) {
        FillRect(tag, Fade(color(), 0.16f), 4.0f);
        DrawLabel(kTag, ImVec2(tag.Min.x + Px(9.0f), tag.Min.y), color(), Ellipsize(kTag, heading, tag_width - Px(18.0f)),
                  tag.GetHeight());
      }
      y = tag.Max.y + Px(10.0f);
      any = true;
      continue;
    }
    if (line[0] == '>') {
      line.remove_prefix(1);
      line = Trim(line);
      if (line.rfind("[!", 0) == 0) continue;  // GitHub's "> [!IMPORTANT]" marker
      if (!quote) {
        flush();
        quote = true;
        item_level = -1;
      }
      if (!paragraph.empty()) paragraph += ' ';
      paragraph.append(line);
      continue;
    }
    if (size_t marker = ListMarker(line); marker != std::string_view::npos) {
      flush();
      quote = false;
      item_level = std::min<int>(int(indent / 2), 3);
      paragraph.append(line.substr(marker));
      continue;
    }
    if (quote) {
      flush();
      quote = false;
    }
    if (!paragraph.empty()) paragraph += ' ';
    paragraph.append(line);
  }
  flush();
  return y - pos.y;
}

float App::ReleaseNotesSheet(ImVec2 pos, float width, bool draw) {
  // The info sheet's release notes (launcher 3.30): what is new since the installed version (a newer beta's only for a
  // player who asks for betas), or the installed version's, each version's title before its notes; then the link to
  // every version on GitHub.
  const Options& o = settings_.o;
  const Version running = Version::Parse(kVersion);
  constexpr Type kText{Font::kRegular, 15};
  constexpr Type kSection{Font::kSemiBold, 14};
  std::vector<const Release*> shown;
  if (updates_ && updates_->ok) {
    for (const Release& release : updates_->releases) {
      if (running < release.version && (o.beta_updates || !release.prerelease)) shown.push_back(&release);
    }
    if (shown.empty()) {
      if (const Release* installed = updates_->Of(running)) shown.push_back(installed);
    }
  }
  float y = pos.y;
  if (shown.empty()) {
    y += DrawParagraph(kText, ImVec2(pos.x, y), width, 1.5f, col::kTextMuted,
                       update_url_.empty()        ? t_.updates_off
                       : update_check_.valid()    ? t_.checking_updates
                                                  : t_.release_notes_none,
                       draw);
  }
  for (const Release* release : shown) {
    char title[96];
    std::snprintf(title, sizeof(title), running < release->version ? t_.whats_new : t_.release_notes,
                  release->tag.c_str());
    if (y > pos.y) y += Px(18.0f);
    std::string meta = std::string(title) + " \xC2\xB7 " + PublishedDate(release->published, language_);
    if (draw) DrawLabel(kSection, ImVec2(pos.x, y), col::kTextMuted, Ellipsize(kSection, meta, width));
    y += LineHeight(kSection) + Px(12.0f);
    y += ReleaseNotes(release->notes, ImVec2(pos.x, y), width, draw);
  }
  if (!update_url_.empty()) {
    y += Px(14.0f);
    if (draw && Link("##history", ImVec2(pos.x, y), t_.full_history, 15)) {
      AskOpenUrl(game::kReleasesPage);
    }
    y += Px(24.0f);
  }
  return y - pos.y;
}

void App::UpdatesCategory(const ImRect& rect) {
  // Settings > Updates (launcher 3.30, Gustavo's "mods-galeria" mockup; the Updates tab of 3.18 before): the version
  // with the launcher's and the last check, a card with the state and its button (check, or update to the new version,
  // with its progress), then the switches and the release notes' row, which opens them in the info sheet (Y too).
  Options& o = settings_.o;
  ImGuiContext& g = *GImGui;
  bool changed = false;
  const bool checking = update_check_.valid();
  const Update::Progress progress = update_.Get();
  const bool updating = progress.state == Update::State::kDownloading || progress.state == Update::State::kVerifying ||
                        progress.state == Update::State::kInstalling || progress.state == Update::State::kDone;
  const Release* newer = NewerRelease();
  const bool off = update_url_.empty();
  const float x = rect.Min.x;
  const float width = rect.GetWidth();
  float y = rect.Min.y + Px(12.0f);
  constexpr Type kVersionType{Font::kDisplaySemiBold, 30, 0.015f};
  constexpr Type kSmall{Font::kRegular, 14};
  constexpr Type kCardTitle{Font::kSemiBold, 17};
  constexpr Type kLabel{Font::kMedium, 18};
  constexpr Type kValue{Font::kSemiBold, 16};
  std::vector<std::array<ImGuiID, 2>> ids;

  // The version.
  {
    char version[64];
    std::snprintf(version, sizeof(version), t_.version, kVersion);
    const float h = LineHeight(kVersionType);
    DrawIcon(Icon::kRefresh, ImVec2(x, y + (h - Px(22.0f)) * 0.5f), 22.0f, col::kTextMuted, 1.9f);
    DrawLabel(kVersionType, ImVec2(x + Px(38.0f), y), col::kText, Ellipsize(kVersionType, version, width - Px(38.0f)));
    y += h + Px(4.0f);
    char line[192];
    std::snprintf(line, sizeof(line), t_.updates_last_check, kLauncherVersion,
                  o.last_update_check > 0 ? LastCheckedText().c_str() : t_.never);
    DrawLabel(kSmall, ImVec2(x, y), col::kTextMuted, Ellipsize(kSmall, line, width));
    y += LineHeight(kSmall) + Px(22.0f);
  }

  // The card: the state at the left, its button at the right; the progress or why it failed under them.
  {
    bool failed_check = updates_ && !updates_->ok && !checking;
    bool failed_update = progress.state == Update::State::kFailed;
    std::string title = t_.updates_title;  // not checked yet
    std::string sub = t_.check_on_start_hint;
    ImU32 sub_color = col::kTextMuted;
    Icon icon = Icon::kRefresh;
    ImU32 ink = col::kTextMuted;
    if (off) {
      title = t_.updates_title;
      sub = t_.updates_off;
    } else if (checking) {
      title = t_.updates_checking_title;
      sub = t_.updates_checking_sub;
      icon = Icon::kNone;
    } else if (newer) {
      std::string number = newer->tag.size() > 1 && (newer->tag[0] == 'v' || newer->tag[0] == 'V') ? newer->tag.substr(1)
                                                                                                    : newer->tag;
      char text[128];
      std::snprintf(text, sizeof(text), t_.update_available_title, number.c_str());
      title = text;
      char published[160];
      std::snprintf(published, sizeof(published), t_.update_published, PublishedDate(newer->published, language_).c_str(),
                    Megabytes(newer->asset_size).c_str());
      sub = published;
      ink = col::kAccent;
    } else if (failed_check) {
      title = t_.updates_failed_title;
      char text[512];
      if (updates_->rate_limited) {
        std::snprintf(text, sizeof(text), "%s", t_.check_rate_limited);
      } else {
        std::snprintf(text, sizeof(text), t_.check_failed, updates_->error.c_str());
      }
      sub = text;
      sub_color = col::kError;
      icon = Icon::kAlert;
      ink = col::kError;
    } else if (updates_) {
      title = t_.all_up_to_date;
      sub = t_.up_to_date;
      icon = Icon::kCheck;
      ink = col::kSuccess;
    }
    // The button: Update (with A's glyph), Check again or Check for updates; none without releases.
    constexpr Type kButton{Font::kDisplaySemiBold, 24, 0.02f};
    const char* label = newer ? t_.update_button : updates_ ? t_.check_again : t_.check_updates;
    const bool enabled = !off && !checking && !updating;
    constexpr float kGlyph = 24.0f;
    const float glyph = GlyphWidth(PadButton::kA, kGlyph);
    const float button_width = off ? 0.0f : Px(18.0f) + glyph + Px(12.0f) + MeasureText(kButton, label).x + Px(24.0f);
    const float text_left = x + Px(20.0f) + Px(22.0f) + Px(14.0f);
    const float text_width = width - (text_left - x) - button_width - Px(40.0f);
    // The card's height: its two lines, the progress under them while it updates.
    float status_height = 0.0f;
    char status[512] = "";
    if (updating || failed_update) {
      if (failed_update) {
        char reason[384];
        switch (progress.problem) {
          case Update::Problem::kNoChecksum:
            std::snprintf(reason, sizeof(reason), "%s", t_.update_no_checksum);
            break;
          case Update::Problem::kChecksumMismatch:
            std::snprintf(reason, sizeof(reason), "%s", t_.update_checksum_mismatch);
            break;
          case Update::Problem::kInUse:
            std::snprintf(reason, sizeof(reason), t_.update_in_use, progress.detail.c_str());
            break;
          default:
            std::snprintf(reason, sizeof(reason), "%s", progress.error.c_str());
            break;
        }
        std::snprintf(status, sizeof(status), t_.update_failed, reason);
        status_height = DrawParagraph(kSmall, ImVec2(0, 0), width - Px(40.0f), 1.4f, 0, status, false) + Px(12.0f);
      } else {
        if (progress.state == Update::State::kDownloading) {
          std::snprintf(status, sizeof(status), t_.update_downloading, Megabytes(progress.done).c_str(),
                        Megabytes(progress.total).c_str());
        } else {
          std::snprintf(status, sizeof(status), "%s",
                        progress.state == Update::State::kVerifying ? t_.update_verifying : t_.update_installing);
        }
        status_height = LineHeight(kSmall) + Px(8.0f) + Px(6.0f) + Px(12.0f);
      }
    }
    const float sub_height = DrawParagraph(kSmall, ImVec2(0, 0), text_width, 1.4f, 0, sub, false);
    const float lines = LineHeight(kCardTitle) + Px(4.0f) + sub_height;
    const float inner = std::max(lines, off ? 0.0f : Px(60.0f));
    ImRect card(ImVec2(x, y), ImVec2(x + width, y + Px(20.0f) * 2 + inner + status_height));
    FillRect(card, col::kCard, 14.0f);
    StrokeRect(card, col::kHairline, 14.0f);
    const float top = card.Min.y + Px(20.0f) + (inner - lines) * 0.5f;
    if (checking) {
      ImDrawList* draw = ImGui::GetWindowDrawList();
      ImVec2 c(x + Px(20.0f) + Px(11.0f), top + LineHeight(kCardTitle) * 0.5f);
      float start = float(ImGui::GetTime()) * 5.0f;
      draw->PathArcTo(c, Px(9.0f), start, start + 4.7f, 32);
      draw->PathStroke(col::kAccent, ImDrawFlags_None, Px(2.2f));
    } else {
      DrawIcon(newer ? Icon::kRefresh : icon, ImVec2(x + Px(20.0f), top + (LineHeight(kCardTitle) - Px(22.0f)) * 0.5f),
               22.0f, ink, 2.0f);
    }
    DrawLabel(kCardTitle, ImVec2(text_left, top), col::kText, Ellipsize(kCardTitle, title, text_width));
    DrawParagraph(kSmall, ImVec2(text_left, top + LineHeight(kCardTitle) + Px(4.0f)), text_width, 1.4f, sub_color, sub);
    if (!off) {
      ImRect button(ImVec2(card.Max.x - Px(20.0f) - button_width, card.Min.y + Px(20.0f) + (inner - Px(60.0f)) * 0.5f),
                    ImVec2(card.Max.x - Px(20.0f), card.Min.y + Px(20.0f) + (inner - Px(60.0f)) * 0.5f + Px(60.0f)));
      ItemState state = Item("##update_button", button, enabled);
      const bool primary = newer != nullptr;
      if (!enabled) {
        FillRect(button, col::kChip, 12.0f);
        DrawLabel(kButton, ImVec2(button.GetCenter().x - MeasureText(kButton, label).x * 0.5f, button.Min.y),
                  col::kTextDim, label, button.GetHeight());
      } else {
        if (primary) {
          FillRect(button, state.hovered ? Brighten(col::kAccent) : col::kAccent, 12.0f);
        } else {
          FillRect(button, state.hovered ? Fade(col::kFocus, 0.06f) : col::kGhostFill, 12.0f);
          StrokeRect(button, col::kGhostBorder, 12.0f);
        }
        DrawGlyph(PadButton::kA, ImVec2(button.Min.x + Px(18.0f), button.GetCenter().y - Px(kGlyph) * 0.5f), kGlyph,
                  primary);
        DrawLabel(kButton, ImVec2(button.Min.x + Px(18.0f) + glyph + Px(12.0f), button.Min.y),
                  primary ? col::kOnAccent : col::kText, label, button.GetHeight());
      }
      if (state.focused) FocusRing(button, 12.0f);
      const ImGuiID id = ImGui::GetItemID();
      ids.push_back({id, id});
      if (state.pressed) {
        if (newer) {
          update_target_ = newer->tag;
          update_.Start(*newer, exe_dir_);
        } else {
          CheckForUpdatesNow();
        }
      }
    }
    if (status_height > 0.0f) {
      const float sy = card.Max.y - Px(20.0f) - status_height + Px(12.0f);
      if (failed_update) {
        DrawParagraph(kSmall, ImVec2(x + Px(20.0f), sy), width - Px(40.0f), 1.4f, col::kError, status);
      } else {
        DrawLabel(kSmall, ImVec2(x + Px(20.0f), sy), col::kTextMuted, Ellipsize(kSmall, status, width - Px(40.0f)));
        float fraction = progress.state == Update::State::kDownloading && progress.total
                             ? float(double(progress.done) / double(progress.total))
                             : 1.0f;
        const float py = sy + LineHeight(kSmall) + Px(8.0f);
        Progress(ImRect(ImVec2(x + Px(20.0f), py), ImVec2(x + width - Px(20.0f), py + Px(6.0f))), fraction, col::kChip,
                 col::kAccent);
      }
    }
    y = card.Max.y + Px(12.0f);
  }

  // The rows: checking when the launcher opens, betas (switches: A flips one, a click on its switch), the release notes
  // (A, a click or Y opens them).
  auto row_frame = [&](const char* id, ItemState& state) {
    ImRect row(ImVec2(x, y), ImVec2(x + width, y + Px(52.0f)));
    state = Item(id, row);
    if (state.focused) {
      FocusRow(row, 12.0f);
    } else {
      if (state.hovered) FillRect(row, Fade(col::kFocus, 0.03f), 8.0f);
      FillRect(ImRect(ImVec2(row.Min.x + Px(20.0f), row.Max.y - Snap(Px(1.0f))), row.Max), col::kHairline);
    }
    const ImGuiID item = ImGui::GetItemID();
    ids.push_back({item, item});
    return row;
  };
  if (!off) {
    auto switch_row = [&](const char* id, const char* label, bool& value) {
      ItemState state;
      ImRect row = row_frame(id, state);
      const ImVec2 toggle(row.Max.x - Px(20.0f) - Px(52.0f), row.GetCenter().y - Px(15.0f));
      const ImRect toggle_hit(ImVec2(toggle.x - Px(8.0f), toggle.y - Px(8.0f)),
                              ImVec2(toggle.x + Px(60.0f), toggle.y + Px(38.0f)));
      if (state.pressed && (PressedByNav() || toggle_hit.Contains(ImGui::GetIO().MouseClickedPos[0]))) {
        value = !value;
        changed = true;
      }
      DrawLabel(kLabel, ImVec2(row.Min.x + Px(20.0f), row.Min.y), state.focused ? col::kText : col::kTextSoft,
                Ellipsize(kLabel, label, row.GetWidth() - Px(112.0f)), row.GetHeight());
      DrawToggle(toggle, value, true, false, state.hovered && toggle_hit.Contains(ImGui::GetIO().MousePos));
      y = row.Max.y;
    };
    switch_row("##check_on_start", t_.check_on_start, o.check_updates);
    switch_row("##beta_updates", t_.beta_updates, o.beta_updates);
  }
  {
    ItemState state;
    ImRect row = row_frame("##release_notes", state);
    DrawLabel(kLabel, ImVec2(row.Min.x + Px(20.0f), row.Min.y), state.focused ? col::kText : col::kTextSoft,
              t_.release_notes_title, row.GetHeight());
    DrawLabel(kValue, ImVec2(row.Max.x - Px(20.0f) - MeasureText(kValue, t_.see_all).x, row.Min.y), col::kText,
              t_.see_all, row.GetHeight());
    if (state.pressed) {
      OpenInfo(t_.updates_title, t_.release_notes_title, "");
      info_.release_notes = true;
    }
    y = row.Max.y;
  }
  // The controller: up and down between them, left back to the categories (and B), right from a category onto the
  // first.
  ColumnNav(ids);
  for (const auto& id : ids) {
    if (g.NavId == id[0] && g.NavMoveSubmitted && g.NavMoveDir == ImGuiDir_Left) {
      RequestFocus(category_focus_);
      ImGui::NavMoveRequestCancel();
    }
  }
  if (!ids.empty()) {
    page_focus_ = ids.front()[0];
    settings_row_focus_ = ids.front()[0];
    if (std::any_of(ids.begin(), ids.end(), [&](const auto& id) { return id[0] == g.NavId; })) {
      back_focus_ = category_focus_;
    }
  }
  // Y: the release notes.
  const bool popup = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId);
  if (!popup && ButtonPressed(PadButton::kY)) {
    OpenInfo(t_.updates_title, t_.release_notes_title, "");
    info_.release_notes = true;
  }
  if (changed) Changed();
}

}  // namespace launcher

namespace launcher {

using namespace ui;

void App::UpdatesBoard(const ImRect& window, const ImRect& column, const ImRect& panel) {
  // GXNova's Settings > Updates (Gustavo's 2026-12-11 design, WoR-Ajustes-Actualizaciones): the installed version and
  // the last check in two cards, a card with the state and its buttons (the new version, up to date, downloading, an
  // error), the preferences, and the new version's notes in the panel (Y opens them whole).
  (void)window;
  Options& o = settings_.o;
  ImGuiContext& g = *GImGui;
  bool changed = false;
  const bool checking = update_check_.valid();
  const Update::Progress progress = update_.Get();
  const bool updating = progress.state == Update::State::kDownloading || progress.state == Update::State::kVerifying ||
                        progress.state == Update::State::kInstalling || progress.state == Update::State::kDone;
  const bool failed_update = progress.state == Update::State::kFailed;
  const bool failed_check = updates_ && !updates_->ok && !checking;
  const Release* newer = NewerRelease();
  const bool off = update_url_.empty();
  const bool popup = ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId) || confirm_.open || info_.open;
  constexpr Type kSmallCaps{Font::kMono, 12, 0.16f};
  constexpr ImU32 kPanelText = Hex(0xD8CEC8);
  std::vector<std::array<ImGuiID, 2>> ids;
  auto open_notes = [&] {
    OpenInfo(t_.updates_title, t_.release_notes_title, "");
    info_.release_notes = true;
  };
  auto version_of = [](const std::string& tag) { return tag.empty() || tag[0] == 'v' || tag[0] == 'V' ? tag : "v" + tag; };

  // The whole column scrolls (Gustavo, 2026-12-17: the versions' list had its own small scroll under the rest): the
  // cards, the preferences and the versions, the bar at the right of the column. `list` is the column's content,
  // moving with the scroll.
  BeginScroll("##updates_column", ImRect(column.Min, ImVec2(column.Max.x + Px(16.0f), column.Max.y)));
  ImDrawList* draw = ImGui::GetWindowDrawList();
  const ImVec2 origin = ImGui::GetCursorScreenPos();
  const ImRect list(origin, ImVec2(origin.x + column.GetWidth(), origin.y + column.GetHeight()));

  // --- The two cards: the installed version, the last check ("Today, 01:58") ---
  float y = list.Min.y + Px(26.0f);
  {
    const float w = (list.GetWidth() - Px(16.0f)) * 0.5f;
    std::string last = t_.never;
    if (o.last_update_check > 0) {
      last = LastCheckedText();
      std::time_t then = std::time_t(o.last_update_check);
      std::time_t now = std::time(nullptr);
      std::tm a = {}, b = {};
      if (localtime_s(&a, &then) == 0 && localtime_s(&b, &now) == 0 && a.tm_year == b.tm_year && a.tm_yday == b.tm_yday) {
        char time_text[16];
        std::snprintf(time_text, sizeof(time_text), "%02d:%02d", a.tm_hour, a.tm_min);
        char today[64];
        std::snprintf(today, sizeof(today), t_.today_at, time_text);
        last = today;
      }
    }
    const std::string values[] = {"v" + std::string(kVersion), last};
    const char* labels[] = {t_.installed_version, t_.last_search};
    for (int c = 0; c < 2; ++c) {
      const ImRect card(ImVec2(list.Min.x + (w + Px(16.0f)) * float(c), y), ImVec2(list.Min.x + (w + Px(16.0f)) * float(c) + w, y + Px(88.0f)));
      FillRect(card, Hex(0x100706, 179), 16.0f);
      StrokeRect(card, Hex(0xFFFFFF, 20), 16.0f);
      constexpr Type kValue{Font::kUiBold, 24};
      const float block = LineHeight(kSmallCaps) + Px(6.0f) + LineHeight(kValue);
      const float top = card.GetCenter().y - block * 0.5f;
      DrawLabel(kSmallCaps, ImVec2(card.Min.x + Px(24.0f), top), ink::kWarmNote, Upper(labels[c]));
      DrawLabel(kValue, ImVec2(card.Min.x + Px(24.0f), top + LineHeight(kSmallCaps) + Px(6.0f)), col::kText,
                Ellipsize(kValue, values[c], card.GetWidth() - Px(48.0f)));
    }
    y += Px(88.0f + 16.0f);
  }

  // --- The state's card ---
  {
    enum class Look { kNew, kOk, kBusy, kError, kQuiet };
    Look look = Look::kQuiet;
    std::string kicker = Upper(t_.not_checked_kicker);
    std::string title = t_.updates_title;
    std::string sub = t_.check_on_start_hint;
    std::string details;  // an error's whole text (See details)
    Icon icon = Icon::kRefresh;
    float fraction = -1.0f;  // a progress bar instead of the buttons
    char text[512];
    if (off) {
      sub = t_.updates_off;
    } else if (updating) {
      look = Look::kBusy;
      icon = Icon::kDownload;
      const int percent = progress.total ? int(100.0 * double(progress.done) / double(progress.total)) : 100;
      if (progress.state == Update::State::kDownloading) {
        std::snprintf(text, sizeof(text), t_.downloading_kicker, percent);
        kicker = Upper(text);
      } else {
        kicker = Upper(progress.state == Update::State::kVerifying ? t_.update_verifying : t_.update_installing);
      }
      const std::string target = !update_target_.empty() ? update_target_ : newer ? newer->tag : std::string();
      std::snprintf(text, sizeof(text), t_.downloading_title, version_of(target).c_str());
      title = text;
      sub = t_.downloading_sub;
      fraction = progress.state == Update::State::kDownloading && progress.total ? float(percent) / 100.0f : 1.0f;
    } else if (checking) {
      look = Look::kBusy;
      icon = Icon::kNone;
      kicker = Upper(t_.checking_kicker);
      title = t_.updates_checking_title;
      sub = t_.updates_checking_sub;
    } else if (failed_update) {
      look = Look::kError;
      icon = Icon::kAlert;
      kicker = Upper(t_.error_kicker);
      title = t_.update_failed_title;
      switch (progress.problem) {
        case Update::Problem::kNoChecksum:
          details = t_.update_no_checksum;
          break;
        case Update::Problem::kChecksumMismatch:
          details = t_.update_checksum_mismatch;
          break;
        case Update::Problem::kInUse:
          std::snprintf(text, sizeof(text), t_.update_in_use, progress.detail.c_str());
          details = text;
          break;
        default:
          details = progress.error;
          break;
      }
      sub = details;
    } else if (newer) {
      look = Look::kNew;
      icon = Icon::kDownload;
      kicker = Upper(t_.new_version_kicker);
      std::snprintf(text, sizeof(text), t_.ready_to_install, version_of(newer->tag).c_str());
      title = text;
      sub = t_.install_keeps;
    } else if (failed_check) {
      look = Look::kError;
      icon = Icon::kAlert;
      kicker = Upper(t_.error_kicker);
      title = t_.updates_failed_title;
      if (updates_->rate_limited) {
        details = t_.check_rate_limited;
      } else {
        std::snprintf(text, sizeof(text), t_.check_failed, updates_->error.c_str());
        details = text;
      }
      sub = details;
    } else if (updates_) {
      look = Look::kOk;
      icon = Icon::kCheck;
      kicker = Upper(t_.up_to_date_kicker);
      title = t_.latest_title;
      std::snprintf(text, sizeof(text), t_.latest_sub, ("v" + std::string(kVersion)).c_str());
      sub = text;
    }
    const bool error = look == Look::kError;
    const ImU32 tone = error ? ink::kRed : col::kAccent;
    const ImRect card(ImVec2(list.Min.x, y), ImVec2(list.Max.x, y + Px(262.0f)));
    DrawShadow(card, 22.0f, 14.0f, 40.0f, Fade(tone, error ? 0.12f : 0.15f));
    FillRect(card, Fade(tone, error ? 0.1f : 0.12f), 22.0f);
    StrokeRect(card, tone, 22.0f, 2.0f);
    // The disc, the kicker, the title and its line.
    constexpr Type kKicker{Font::kMonoBold, 13, 0.16f};
    constexpr Type kTitle{Font::kTitle, 28};
    constexpr Type kSub{Font::kUiRegular, 18};
    const float text_x = card.Min.x + Px(34.0f + 72.0f + 24.0f);
    const float text_w = card.Max.x - Px(34.0f) - text_x;
    const std::string sub_shown = Ellipsize(kSub, sub, text_w);
    const float block = LineHeight(kKicker) + Px(6.0f) + LineHeight(kTitle) + Px(6.0f) + LineHeight(kSub);
    const float content = std::max(Px(72.0f), block) + Px(22.0f) + Px(60.0f);
    const float top = card.GetCenter().y - content * 0.5f;
    const float head_cy = top + std::max(Px(72.0f), block) * 0.5f;
    const ImVec2 disc(card.Min.x + Px(34.0f + 36.0f), head_cy);
    const ImU32 disc_fill = look == Look::kNew    ? col::kAccent
                            : look == Look::kOk    ? Fade(ink::kGreen, 0.18f)
                            : look == Look::kError ? Fade(ink::kRed, 0.18f)
                                                   : Hex(0xFFFFFF, 26);
    const ImU32 icon_color = look == Look::kNew ? col::kOnAccent : look == Look::kOk ? ink::kGreen : look == Look::kError ? ink::kRed : col::kText;
    draw->AddCircleFilled(disc, Px(36.0f), disc_fill, 64);
    if (icon == Icon::kNone) {
      const float start = float(ImGui::GetTime()) * 5.0f;
      draw->PathArcTo(disc, Px(14.0f), start, start + 4.7f, 32);
      draw->PathStroke(col::kAccent, ImDrawFlags_None, Px(3.0f));
    } else {
      DrawIcon(icon, ImVec2(disc.x - Px(16.0f), disc.y - Px(16.0f)), 32.0f, icon_color, 2.2f);
    }
    float ty = head_cy - block * 0.5f;
    DrawLabel(kKicker, ImVec2(text_x, ty), look == Look::kOk ? ink::kGreen : tone, Ellipsize(kKicker, kicker, text_w));
    ty += LineHeight(kKicker) + Px(6.0f);
    DrawLabel(kTitle, ImVec2(text_x, ty), col::kText, Ellipsize(kTitle, title, text_w));
    ty += LineHeight(kTitle) + Px(6.0f);
    DrawLabel(kSub, ImVec2(text_x, ty), kPanelText, sub_shown);
    // The buttons (or the progress and Cancel).
    const float by = top + std::max(Px(72.0f), block) + Px(22.0f);
    float bx = card.Min.x + Px(34.0f);
    std::array<ImGuiID, 2> button_ids = {0, 0};
    PillSpec main = MainPill(PadButton::kA, 60.0f, 20.0f);
    PillSpec second = SoftPill(PadButton::kY);
    second.height = 60.0f;
    second.font = 19.0f;
    if (fraction >= 0.0f) {
      PillSpec cancel = SoftPill(PadButton::kB);
      cancel.height = 60.0f;
      cancel.font = 19.0f;
      const bool can_cancel = progress.state == Update::State::kDownloading;
      const float cw = can_cancel ? PillWidth(cancel, t_.cancel) : 0.0f;
      const ImRect track(ImVec2(bx, by + Px(24.0f)), ImVec2(card.Max.x - Px(34.0f) - (cw > 0 ? cw + Px(20.0f) : 0.0f), by + Px(36.0f)));
      FillRect(track, Hex(0xFFFFFF, 36), 6.0f);
      FillRect(ImRect(track.Min, ImVec2(track.Min.x + track.GetWidth() * std::clamp(fraction, 0.0f, 1.0f), track.Max.y)),
               col::kAccent, 6.0f);
      if (can_cancel) {
        const ItemState state = PillButton("##cancel_update", ImVec2(card.Max.x - Px(34.0f) - cw, by), cancel, t_.cancel);
        button_ids = {ImGui::GetItemID(), ImGui::GetItemID()};
        // B cancels here (the app then only puts the focus on this button, not back to Home).
        if (state.pressed || (!popup && ButtonPressed(PadButton::kB))) update_.Cancel();
        back_focus_ = button_ids[0];
      }
    } else if (!off && !checking) {
      const char* label = error ? t_.retry : newer ? t_.update_now : t_.check_now;
      const ItemState state = PillButton("##update_main", ImVec2(bx, by), main, label);
      button_ids[0] = ImGui::GetItemID();
      button_ids[1] = button_ids[0];
      if (state.pressed) {
        if ((failed_update || !error) && newer) {
          update_target_ = newer->tag;
          update_.Start(*newer, exe_dir_);
        } else {
          CheckForUpdatesNow();
        }
      }
      bx += PillWidth(main, label) + Px(14.0f);
      const char* second_label = error ? t_.see_details : t_.release_notes_title;
      if (!(look == Look::kQuiet && !updates_)) {
        if (PillButton("##update_second", ImVec2(bx, by), second, second_label).pressed) {
          if (error) {
            OpenInfo(Upper(t_.error_kicker), title, details);
          } else {
            open_notes();
          }
        }
        button_ids[1] = ImGui::GetItemID();
      }
      // Y: the release notes, or an error's details.
      if (!popup && ButtonPressed(PadButton::kY)) {
        if (error) {
          OpenInfo(Upper(t_.error_kicker), title, details);
        } else {
          open_notes();
        }
      }
    }
    if (button_ids[0]) {
      ids.push_back(button_ids);
      page_focus_ = button_ids[0];
    }
    y = card.Max.y;
  }

  // --- The preferences ---
  constexpr Type kGroup{Font::kMonoBold, 13, 0.16f};
  y += Px(24.0f);
  DrawLabel(kGroup, ImVec2(list.Min.x + Px(20.0f), y), ink::kWarmNote, Upper(t_.preferences));
  y += LineHeight(kGroup) + Px(8.0f);
  constexpr Type kLabel{Font::kUiSemiBold, 20};
  constexpr Type kValue{Font::kUiSemiBold, 18};
  auto row_frame = [&](const char* id, ItemState& state) {
    const ImRect r(ImVec2(list.Min.x, y), ImVec2(list.Max.x, y + Px(62.0f)));
    state = Item(id, r);
    if (state.focused) {
      FillRect(r, Fade(col::kAccent, 0.14f), 14.0f);
      StrokeRect(r, col::kAccent, 14.0f, 2.0f);
    } else if (state.hovered) {
      FillRect(r, Hex(0xFFFFFF, 8), 14.0f);
    }
    ids.push_back({ImGui::GetItemID(), ImGui::GetItemID()});
    if (!page_focus_) page_focus_ = ImGui::GetItemID();
    y = r.Max.y + Px(4.0f);
    return r;
  };
  if (!off) {
    auto switch_row = [&](const char* id, const char* label, bool& value) {
      ItemState state;
      const ImRect r = row_frame(id, state);
      const float cy = r.GetCenter().y;
      if (state.pressed) {
        value = !value;
        changed = true;
      }
      // The switch: on the accent, its knob dark at the right; off on grey, its knob light at the left.
      const ImRect sw(ImVec2(r.Max.x - Px(20.0f) - Px(52.0f), cy - Px(15.0f)), ImVec2(r.Max.x - Px(20.0f), cy + Px(15.0f)));
      FillRect(sw, value ? col::kAccent : Hex(0xFFFFFF, 41), kPill);
      draw->AddCircleFilled(ImVec2(value ? sw.Max.x - Px(15.0f) : sw.Min.x + Px(15.0f), cy), Px(11.0f),
                            value ? col::kOnAccent : ink::kWarm, 32);
      const char* shown = value ? t_.on : t_.off;
      const float vx = sw.Min.x - Px(12.0f) - MeasureText(kValue, shown).x;
      LabelMid(kValue, vx, cy, ink::kWarm, shown);
      LabelMid(kLabel, r.Min.x + Px(20.0f), cy, state.focused ? col::kText : Hex(0xE9E1DC),
               Ellipsize(kLabel, label, vx - Px(24.0f) - r.Min.x - Px(20.0f)));
    };
    switch_row("##check_on_start", t_.check_on_start, o.check_updates);
    switch_row("##beta_updates", t_.beta_updates, o.beta_updates);
  }
  {
    ItemState state;
    const ImRect r = row_frame("##release_notes", state);
    const float cy = r.GetCenter().y;
    constexpr Type kOpen{Font::kUiRegular, 17};
    const float cx = r.Max.x - Px(20.0f) - Px(16.0f);
    DrawIcon(Icon::kChevronRight, ImVec2(cx, cy - Px(8.0f)), 16.0f, ink::kWarm, 2.2f);
    const float vx = cx - Px(10.0f) - MeasureText(kOpen, t_.open_whats_new).x;
    LabelMid(kOpen, vx, cy, ink::kWarm, t_.open_whats_new);
    LabelMid(kLabel, r.Min.x + Px(20.0f), cy, state.focused ? col::kText : Hex(0xE9E1DC), t_.release_notes_title);
    if (state.pressed) open_notes();
  }

  // --- The versions (launcher next, GHWoRRecomp 2026-12-17): any of them installed, an older one too ---
  const Release* chosen_version = nullptr;
  if (!off) {
    const std::vector<const Release*> offered = OfferedReleases();
    const Version running = Version::Parse(kVersion);
    y += Px(18.0f);
    constexpr Type kGroupType{Font::kMonoBold, 13, 0.16f};
    DrawLabel(kGroupType, ImVec2(list.Min.x + Px(20.0f), y), ink::kWarmNote, Upper(t_.versions_group));
    y += LineHeight(kGroupType) + Px(8.0f);
    if (offered.empty()) {
      y += Px(4.0f) + DrawParagraph(Type{Font::kUiRegular, 18}, ImVec2(list.Min.x + Px(20.0f), y + Px(4.0f)),
                                    list.GetWidth() - Px(40.0f), 1.4f, ink::kWarmQuiet,
                                    checking ? t_.checking_updates : t_.versions_none);
    } else {
      // The newest stable one, marked.
      const Release* latest_stable = nullptr;
      for (const Release* release : offered) {
        if (!release->prerelease && !latest_stable) latest_stable = release;
      }
      float ry = y + Px(2.0f);
      const bool mouse_moved = ImGui::GetIO().MouseDelta.x != 0.0f || ImGui::GetIO().MouseDelta.y != 0.0f;
      const Release* install = nullptr;
      constexpr Type kChip{Font::kMonoBold, 11, 0.1f};
      constexpr Type kName{Font::kUiSemiBold, 19};
      constexpr Type kDate{Font::kUiRegular, 15};
      for (const Release* release : offered) {
        const bool installed = release->version == running;
        const ImRect r(ImVec2(list.Min.x + Px(2.0f), ry), ImVec2(list.Max.x - Px(2.0f), ry + Px(62.0f)));
        ImGui::PushID(release->tag.c_str());
        const ItemState state = Item("##version", r, !updating);
        const ImGuiID id = ImGui::GetItemID();
        ImGui::PopID();
        if (!updating) ids.push_back({id, id});
        if (g.NavId == id || (state.hovered && mouse_moved)) versions_chosen_ = release->tag;
        const bool on = versions_chosen_ == release->tag;
        if (state.focused) {
          FillRect(r, Fade(col::kAccent, 0.14f), 14.0f);
          StrokeRect(r, col::kAccent, 14.0f, 2.0f);
        } else if (on || state.hovered) {
          FillRect(r, Hex(0xFFFFFF, on ? 14 : 8), 14.0f);
        }
        const float cy = r.GetCenter().y;
        // The version, its chips, its date under it; at the right what A does.
        const float top = cy - (LineHeight(kName) + Px(2.0f) + LineHeight(kDate)) * 0.5f;
        const float x = r.Min.x + Px(20.0f);
        const std::string name = version_of(release->tag);
        DrawLabel(kName, ImVec2(x, top), on || state.focused ? col::kText : Hex(0xE9E1DC), name);
        float cx = x + MeasureText(kName, name).x + Px(12.0f);
        const float chip_cy = top + LineHeight(kName) * 0.5f;
        const ImU32 kind_color = release->prerelease ? ink::kYellow : ink::kGreen;
        cx += OutlineChip(kChip, cx, chip_cy, Upper(release->prerelease ? t_.version_beta : t_.version_stable),
                          kind_color, kind_color) + Px(8.0f);
        if (release == latest_stable) {
          OutlineChip(kChip, cx, chip_cy, Upper(t_.version_latest_stable), col::kAccent, col::kAccent);
        }
        DrawLabel(kDate, ImVec2(x, top + LineHeight(kName) + Px(2.0f)), ink::kWarmQuiet,
                  PublishedDate(release->published, language_));
        const char* action = installed ? t_.version_installed
                             : release->version < running ? t_.version_go_back
                                                         : t_.version_install;
        const float ax = r.Max.x - Px(20.0f) - MeasureText(kValue, action).x;
        LabelMid(kValue, ax, cy, installed ? ink::kGreen : ink::kWarm, action);
        if (state.pressed && !installed) install = release;
        ry = r.Max.y + Px(4.0f);
      }
      y = ry;
      for (const Release* release : offered) {
        if (release->tag == versions_chosen_) chosen_version = release;
      }
      if (install) InstallRelease(*install);
    }
  }
  // The column's height for its scroll, then out of it.
  ImGui::SetCursorScreenPos(origin);
  ImGui::Dummy(ImVec2(1.0f, y - origin.y + Px(24.0f)));
  EndScroll();
  draw = ImGui::GetWindowDrawList();
  ColumnNav(ids);

  // --- The panel: what the new version brings (or the installed one's notes) ---
  DrawPanel(panel, 24.0f);
  {
    const ImRect inner(ImVec2(panel.Min.x + Px(36.0f), panel.Min.y + Px(36.0f)),
                       ImVec2(panel.Max.x - Px(36.0f), panel.Max.y - Px(30.0f)));
    const Version running = Version::Parse(kVersion);
    const Release* shown = chosen_version ? chosen_version : newer;
    if (!shown && updates_ && updates_->ok) shown = updates_->Of(running);
    constexpr Type kKicker{Font::kMonoBold, 13, 0.16f};
    constexpr Type kTitle{Font::kTitle, 30, -0.01f};
    constexpr Type kDesc{Font::kUiRegular, 20};
    constexpr Type kItem{Font::kUiRegular, 18};
    constexpr Type kTag{Font::kMonoBold, 11, 0.1f};
    float py = inner.Min.y;
    // "WHAT'S NEW · v1.2.1": the words in capitals, the version as it is written.
    std::string kicker = t_.whats_new_kicker;
    const size_t mark = kicker.find("%s");
    const std::string version = shown ? version_of(shown->tag) : "v" + std::string(kVersion);
    kicker = mark == std::string::npos ? Upper(kicker)
                                       : Upper(kicker.substr(0, mark)) + version + Upper(kicker.substr(mark + 2));
    DrawLabel(kKicker, ImVec2(inner.Min.x, py), col::kAccent, kicker);
    py += LineHeight(kKicker) + Px(12.0f);
    py += DrawParagraph(kTitle, ImVec2(inner.Min.x, py), inner.GetWidth(), 1.2f, col::kText, t_.whats_new_title);
    py += Px(14.0f);
    const float foot = inner.Max.y - Px(30.0f) - Px(18.0f);
    if (!shown) {
      DrawParagraph(kDesc, ImVec2(inner.Min.x, py), inner.GetWidth(), 1.45f, kPanelText,
                    off ? t_.updates_off : checking ? t_.checking_updates : t_.release_notes_none);
    } else {
      // The notes: their first line as the summary, then each heading a tag in a color of its own and its items.
      const ImU32 kTags[] = {Hex(0x7BD88F), Hex(0x6AA9F5), Hex(0xF5CF5B), col::kAccent};
      ImGui::PushClipRect(ImVec2(inner.Min.x - Px(2.0f), py), ImVec2(inner.Max.x + Px(2.0f), foot - Px(8.0f)), true);
      int section = -1;
      bool summary = false;
      std::string_view notes = shown->notes;
      size_t start = 0;
      while (start < notes.size() && py < foot) {
        size_t end = notes.find('\n', start);
        std::string_view line = Trim(notes.substr(start, (end == std::string_view::npos ? notes.size() : end) - start));
        start = end == std::string_view::npos ? notes.size() : end + 1;
        if (line.empty() || line[0] == '>' || (line[0] == '<' && Trim(PlainInline(line)).empty())) continue;
        if (line[0] == '#') {
          while (!line.empty() && line[0] == '#') line.remove_prefix(1);
          ++section;
          const std::string tag = Upper(PlainInline(Trim(line)));
          py += Px(section ? 14.0f : 6.0f);
          const float w = MeasureText(kTag, tag).x + Px(14.0f);
          const ImRect r(ImVec2(inner.Min.x, py), ImVec2(inner.Min.x + w, py + LineHeight(kTag) + Px(6.0f)));
          FillRect(r, kTags[section % 4], 6.0f);
          LabelMid(kTag, r.Min.x + Px(7.0f), r.GetCenter().y, Hex(0x1A0703), tag);
          py = r.Max.y + Px(10.0f);
          continue;
        }
        if (!summary) {
          summary = true;
          py += DrawParagraph(kDesc, ImVec2(inner.Min.x, py), inner.GetWidth(), 1.45f, kPanelText, PlainInline(line));
          py += Px(14.0f);
          continue;
        }
        size_t marker = ListMarker(line);
        const bool item = marker != std::string_view::npos;
        const std::string text = PlainInline(item ? line.substr(marker) : line);
        const float indent = item ? Px(18.0f) : 0.0f;
        if (item) draw->AddCircleFilled(ImVec2(inner.Min.x + Px(5.0f), py + Px(18.0f) * 0.7f), Px(3.0f),
                                        section >= 0 ? kTags[section % 4] : col::kAccent, 12);
        py += DrawParagraph(kItem, ImVec2(inner.Min.x + indent, py), inner.GetWidth() - indent, 1.4f, Hex(0xE9E1DC), text);
        py += Px(8.0f);
      }
      ImGui::PopClipRect();
      if (py >= foot - Px(8.0f)) {
        FillGradient(ImRect(ImVec2(panel.Min.x + Px(1.0f), foot - Px(70.0f)), ImVec2(panel.Max.x - Px(1.0f), foot - Px(8.0f))),
                     Fade(col::kGlassPanel, 0.0f), col::kGlassPanel, true);
      }
    }
    // "Y See the full notes".
    FillRect(ImRect(ImVec2(inner.Min.x, foot), ImVec2(inner.Max.x, foot + Snap(Px(1.0f)))), Hex(0xFFFFFF, 20));
    const float cy = inner.Max.y - Px(15.0f);
    constexpr Type kFoot{Font::kUiSemiBold, 17};
    const float key = KeyWidth(PadButton::kY, KeyStyle::kHint, 30.0f);
    const float w = key + Px(10.0f) + MeasureText(kFoot, t_.full_notes).x;
    const ImRect hit(ImVec2(inner.Min.x - Px(4.0f), cy - Px(19.0f)), ImVec2(inner.Min.x + w + Px(6.0f), cy + Px(19.0f)));
    ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
    const ItemState state = Item("##full_notes", hit);
    ImGui::PopItemFlag();
    if (state.hovered) FillRect(hit, Hex(0xFFFFFF, 10), 10.0f);
    DrawKey(PadButton::kY, inner.Min.x, cy, KeyStyle::kHint, 30.0f);
    LabelMid(kFoot, inner.Min.x + key + Px(10.0f), cy, kPanelText, t_.full_notes);
    if (state.pressed) open_notes();
    // Y with no button for it in the card (checking, off): the notes too.
    if (!popup && (off || checking) && ButtonPressed(PadButton::kY)) open_notes();
  }
  (void)g;
  if (changed) Changed();
}

std::vector<const Release*> App::OfferedReleases() const {
  // Every release with its archive, newest first; betas only for a player who asks for them (the installed one always).
  std::vector<const Release*> offered;
  if (!updates_ || !updates_->ok) return offered;
  const Version running = Version::Parse(kVersion);
  for (const Release& release : updates_->releases) {
    if (release.asset_url.empty()) continue;
    if (release.prerelease && !settings_.o.beta_updates && !(release.version == running)) continue;
    offered.push_back(&release);
  }
  return offered;
}

void App::InstallRelease(const Release& release) {
  // Launcher next (GHWoRRecomp 2026-12-17): another version from Settings > Updates' list, asked first. An older one
  // may not read what a newer one wrote (imported content, new settings), so the saves are backed up before it
  // (Settings > Saves, "before changing version"); the settings files and the user data are kept as in any update.
  const Update::State state = update_.Get().state;
  if (state == Update::State::kDownloading || state == Update::State::kVerifying ||
      state == Update::State::kInstalling || state == Update::State::kDone || game_running_) {
    return;
  }
  const Version running = Version::Parse(kVersion);
  const bool older = release.version < running;
  const std::string target = release.tag.empty() || release.tag[0] == 'v' || release.tag[0] == 'V' ? release.tag
                                                                                                    : "v" + release.tag;
  const std::string current = "v" + std::string(kVersion);
  char title[256];
  std::snprintf(title, sizeof(title), older ? t_.version_older_title : t_.version_newer_title, target.c_str());
  char text[2048];
  std::snprintf(text, sizeof(text), older ? t_.version_older_text : t_.version_newer_text, target.c_str(),
                current.c_str());
  const Release chosen = release;
  AskConfirm(title, text, older ? t_.version_go_back : t_.version_install, [this, chosen, older] {
    if (older) {
      const saves::Made made = saves::MakeBackup(SavesLocation(), saves::Kind::kBeforeVersion, kVersion,
                                                 settings_.o.save_backups_kept);
      Log("saves' backup before changing version: %d%s%s", int(made.result), made.error.empty() ? "" : ": ",
          made.error.c_str());
      backups_loaded_ = false;
    }
    Log("Settings > Updates: installing %s in place of %s", chosen.tag.c_str(), kVersion);
    update_target_ = chosen.tag;
    update_.Start(chosen, exe_dir_);
  }, older ? Icon::kWarning : Icon::kDownload);
}

}  // namespace launcher
