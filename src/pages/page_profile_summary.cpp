// The profile's page (GXNova's redesign, WoR-Perfil-Resumen and WoR-Perfil-MisJuegos): the profile at the left (its
// avatar, name, motto and level); at the right its two sections, LB and RB between them: the summary (the totals over
// every game, the week's activity, the recent achievements; the showcase at the left) or the games (a row each: its
// icon, playtime and achievements, and Play or its launcher).

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <iterator>
#include <string>
#include <vector>

#include "app.h"
#include "game.h"
#include "pages.h"
#include "profile_art.h"
#include "ui/backdrop.h"
#include "ui/board.h"

namespace launcher {

using namespace ui;

namespace {

constexpr uint64_t kUnixEpoch = 116'444'736'000'000'000ULL;  // 1970-01-01 as a FILETIME

// How much of a game (or of all of them) is done: its achievements unlocked, in percent.
int Percent(int unlocked, int total) { return total > 0 ? int(std::lround(double(unlocked) * 100.0 / double(total))) : 0; }

// The unlocked achievements of every game, newest first: (game, achievement).
std::vector<std::pair<size_t, size_t>> Recent(const std::vector<App::ProfileGame>& games) {
  std::vector<std::pair<size_t, size_t>> recent;
  for (size_t g = 0; g < games.size(); ++g) {
    if (!games[g].achievements) continue;
    for (size_t i = 0; i < games[g].achievements->items.size(); ++i) {
      if (games[g].achievements->items[i].unlocked) recent.emplace_back(g, i);
    }
  }
  std::sort(recent.begin(), recent.end(), [&games](const auto& a, const auto& b) {
    return games[a.first].achievements->items[a.second].unlocked > games[b.first].achievements->items[b.second].unlocked;
  });
  return recent;
}

constexpr Type kSmallCaps{Font::kMonoBold, 12, 0.16f};

void DrawBar(const ImRect& bar, float fraction, ImU32 color) {
  FillRect(bar, Hex(0xFFFFFF, 31), 4.0f);
  if (fraction > 0.0f) {
    const float w = std::max(bar.GetHeight(), bar.GetWidth() * std::min(fraction, 1.0f));
    FillRect(ImRect(bar.Min, ImVec2(bar.Min.x + w, bar.Max.y)), color, 4.0f);
  }
}

}  // namespace

ImRect App::ProfileAside(const ImRect& window, bool showcase) {
  const profiles::Profile* profile = store_.Current();
  const ImRect aside(ImVec2(window.Min.x + Px(72.0f), window.Min.y + Px(150.0f)),
                     ImVec2(window.Min.x + Px(472.0f), window.Max.y - Px(90.0f)));
  const ImRect section(ImVec2(window.Min.x + Px(512.0f), aside.Min.y), ImVec2(window.Max.x - Px(72.0f), aside.Max.y));
  if (!profile) return section;
  DrawPanel(aside);
  const float cx = aside.GetCenter().x;
  const float inner = aside.GetWidth() - Px(62.0f);
  const float left = aside.Min.x + Px(31.0f);

  // Who it is: the avatar, the name, the motto, the level.
  float y = aside.Min.y + Px(33.0f);
  DrawAvatar(ImVec2(cx - Px(78.0f), y), 156.0f, profile->avatar, AvatarTexture(*profile), profile->color);
  y += Px(156.0f + 18.0f);
  constexpr Type kName{Font::kTitle, 34};
  constexpr Type kMotto{Font::kUiRegular, 17};
  constexpr Type kLevel{Font::kUiBold, 16};
  constexpr Type kXp{Font::kUiSemiBold, 16};
  LabelCenter(kName, cx, y, col::kText, Ellipsize(kName, profile->name, inner));
  y += LineHeight(kName) + Px(6.0f);
  if (!profile->motto.empty()) {
    LabelCenter(kMotto, cx, y, ink::kWarmQuiet, Ellipsize(kMotto, profile->motto, inner));
    y += LineHeight(kMotto);
  }
  y += Px(22.0f);
  {
    const ProfileTotals totals = Totals();
    char level[48];
    std::snprintf(level, sizeof(level), t_.level, totals.Level());
    DrawLabel(kLevel, ImVec2(left, y), col::kText, level);
    const std::string xp = std::to_string(totals.gamerscore % 100) + " / 100 XP";
    DrawLabel(kXp, ImVec2(left + inner - MeasureText(kXp, xp).x, y), ink::kWarmNote, xp);
    y += LineHeight(kLevel) + Px(8.0f);
    DrawBar(ImRect(ImVec2(left, y), ImVec2(left + inner, y + Px(8.0f))), float(totals.gamerscore % 100) / 100.0f, col::kAccent);
    y += Px(8.0f + 22.0f);
  }
  PillSpec edit = SoftPill(PadButton::kX);
  if (page_ == Page::kProfileGame) {
    // X is the list's filter there.
    edit.has_key = false;
    edit.icon = Icon::kPencil;
  }
  if (PillButton("##profile_edit", ImVec2(cx - PillWidth(edit, t_.edit_profile) * 0.5f, y), edit, t_.edit_profile,
                 !store_.read_only)
          .pressed) {
    OpenProfileEdit();
  }
  const ImGuiID edit_id = ImGui::GetItemID();
  if (!page_focus_) page_focus_ = edit_id;

  const float foot = aside.Max.y - Px(29.0f);
  if (!showcase) {
    // At its foot: the launchers share it.
    constexpr Type kNote{Font::kUiRegular, 14};
    const float width = inner - Px(28.0f);
    const float h = DrawParagraph(kNote, ImVec2(0, 0), width, 1.45f, 0, t_.profiles_shared, false);
    DrawIcon(Icon::kInfo, ImVec2(left, foot - h + Px(1.0f)), 18.0f, ink::kWarmNote, 2.0f);
    DrawParagraph(kNote, ImVec2(left + Px(28.0f), foot - h), width, 1.45f, ink::kWarmNote, t_.profiles_shared);
    return section;
  }

  // Or the showcase: up to three pinned achievements, what is left of the three as dashed places.
  struct Pinned {
    ProfileGame* game;
    size_t index;
  };
  std::vector<Pinned> pinned;
  for (const std::string& entry : profile->showcase) {
    unsigned title = 0, id = 0;
    if (std::sscanf(entry.c_str(), "%x:%u", &title, &id) != 2) continue;
    for (ProfileGame& game : profile_games_) {
      if (game.info.title_id != title || !game.achievements) continue;
      for (size_t i = 0; i < game.achievements->items.size(); ++i) {
        if (game.achievements->items[i].id == id && pinned.size() < profiles::kShowcaseMax) pinned.push_back({&game, i});
      }
    }
  }
  constexpr Type kNote{Font::kUiRegular, 14};
  constexpr Type kPinName{Font::kUiBold, 13};
  const float width = Px(312.0f);
  const float x = cx - width * 0.5f;
  const float note_h = DrawParagraph(kNote, ImVec2(0, 0), width, 1.45f, 0, t_.showcase_empty, false);
  float names_h = Px(13.0f) * 1.25f;
  for (const Pinned& pin : pinned) {
    const float h = DrawParagraph(kPinName, ImVec2(0, 0), Px(104.0f), 1.25f, 0, pin.game->achievements->items[pin.index].label, false);
    names_h = std::max(names_h, std::min(h, Px(13.0f) * 1.25f * 2.0f));
  }
  const float note_y = foot - note_h;
  const float row_y = note_y - Px(14.0f) - names_h - Px(8.0f + 72.0f);
  constexpr Type kEdit{Font::kUiBold, 15};
  const float head_h = LineHeight(kEdit);
  const float head_y = row_y - Px(16.0f) - head_h;
  FillRect(ImRect(ImVec2(x, head_y - Px(23.0f)), ImVec2(x + width, head_y - Px(23.0f) + Snap(Px(1.0f)))), Hex(0xFFFFFF, 20));
  DrawLabel(kSmallCaps, ImVec2(x, head_y), ink::kWarmNote, Upper(t_.showcase), head_h);
  if (!profile_games_.empty()) {
    const float edit_width = MeasureText(kEdit, t_.edit).x;
    const ImRect link(ImVec2(x + width - edit_width, head_y), ImVec2(x + width, head_y + head_h));
    ItemState state = Item("##showcase_edit", link);
    const ImU32 color = state.hovered ? Brighten(col::kAccent) : col::kAccent;
    DrawLabel(kEdit, link.Min, color, t_.edit);
    FillRect(ImRect(ImVec2(link.Min.x, link.Max.y - Px(3.0f)), ImVec2(link.Max.x, link.Max.y - Px(3.0f) + std::max(1.0f, Snap(Px(1.5f))))), color);
    if (state.focused) FocusHalo(ImRect(ImVec2(link.Min.x - Px(6.0f), link.Min.y), ImVec2(link.Max.x + Px(6.0f), link.Max.y)), 8.0f, 3.0f, 3.0f);
    if (state.pressed) {
      profile_game_ = 0;
      for (size_t n = 0; n < profile_games_.size(); ++n) {
        if (profile_games_[n].current) profile_game_ = n;
      }
      profile_game_filter_ = 0;
      Navigate(Page::kProfileGame, PressedByNav());
    }
  }
  for (size_t n = 0; n < profiles::kShowcaseMax; ++n) {
    const float slot = x + Px(104.0f) * float(n);
    const float middle = slot + Px(52.0f);
    const ImRect icon(ImVec2(middle - Px(36.0f), row_y), ImVec2(middle + Px(36.0f), row_y + Px(72.0f)));
    const float name_y = icon.Max.y + Px(8.0f);
    if (n < pinned.size()) {
      DrawAchievementIcon(ProfileGameIcon(*pinned[n].game, pinned[n].index), icon, true, false, 14.0f);
      ImGui::PushClipRect(ImVec2(slot, name_y), ImVec2(slot + Px(104.0f), name_y + names_h), true);
      DrawParagraph(kPinName, ImVec2(slot, name_y), Px(104.0f), 1.25f, col::kText,
                    pinned[n].game->achievements->items[pinned[n].index].label, true, 0.5f);
      ImGui::PopClipRect();
    } else {
      DashedRect(icon, Hex(0xFFFFFF, 56), 14.0f, 6.0f, 4.0f, 2.0f);
      DrawIcon(Icon::kPlus, ImVec2(middle - Px(11.0f), icon.GetCenter().y - Px(11.0f)), 22.0f, ink::kWarmOff, 2.0f);
      LabelCenter(Type{Font::kUiRegular, 13}, middle, name_y, ink::kWarmOff, t_.showcase_free);
    }
  }
  DrawParagraph(kNote, ImVec2(x, note_y), width, 1.45f, ink::kWarmNote, t_.showcase_empty);
  return section;
}

void App::ProfilePage(const ImRect& window) {
  if (!store_.Current()) {
    Navigate(Page::kPlay, false);
    return;
  }
  if (!store_.read_only && !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId) && Pressed(PadButton::kX)) {
    OpenProfileEdit();
    return;
  }
  const ImRect section = ProfileAside(window, profile_tab_ == 0);

  // The title, and the two sections in a pill at the right.
  constexpr Type kTitle{Font::kTitle, 40, -0.02f};
  const float head = Px(58.0f);
  DrawLabel(kTitle, section.Min, col::kText, t_.your_profile, head);
  {
    constexpr Type kOn{Font::kUiExtraBold, 17};
    constexpr Type kOff{Font::kUiSemiBold, 17};
    const char* tabs[] = {t_.profile_tab_summary, t_.profile_tab_games};
    const float lb = KeyWidth(PadButton::kLB, KeyStyle::kHint);
    const float rb = KeyWidth(PadButton::kRB, KeyStyle::kHint);
    float widths[2];
    float width = Px(6.0f + 6.0f) + lb + Px(6.0f + 4.0f) + Px(4.0f) + Px(4.0f + 6.0f) + rb + Px(6.0f + 6.0f);
    for (int i = 0; i < 2; ++i) {
      widths[i] = MeasureText(i == profile_tab_ ? kOn : kOff, tabs[i]).x + Px(44.0f);
      width += widths[i];
    }
    const ImRect pill(ImVec2(section.Max.x - width, section.Min.y), ImVec2(section.Max.x, section.Min.y + head));
    const float cy = pill.GetCenter().y;
    FillRect(pill, col::kGlassPanel, kPill);
    StrokeRect(pill, Hex(0xFFFFFF, 23), kPill);
    float x = pill.Min.x + Px(12.0f);
    DrawKey(PadButton::kLB, x, cy, KeyStyle::kHint);
    x += lb + Px(10.0f);
    for (int i = 0; i < 2; ++i) {
      const ImRect tab(ImVec2(x, cy - Px(23.0f)), ImVec2(x + widths[i], cy + Px(23.0f)));
      ImGui::PushID(i);
      ImGui::PushItemFlag(ImGuiItemFlags_NoNav, true);
      ItemState state = Item("##profile_section", tab);
      ImGui::PopItemFlag();
      ImGui::PopID();
      const bool on = profile_tab_ == i;
      if (on) {
        FillRect(tab, ink::kWhite, kPill);
      } else if (state.hovered) {
        FillRect(tab, Hex(0xFFFFFF, 20), kPill);
      }
      LabelMid(on ? kOn : kOff, tab.Min.x + Px(22.0f), cy, on ? ink::kOnWhite : ink::kWarm, tabs[i]);
      if (state.pressed) profile_tab_ = i;
      x = tab.Max.x + Px(4.0f);
    }
    DrawKey(PadButton::kRB, x + Px(6.0f), cy, KeyStyle::kHint);
  }

  const ImRect body(ImVec2(section.Min.x, section.Min.y + head), section.Max);
  if (profile_tab_ == 0) {
    ProfileSummary(body);
  } else {
    ProfileGames(window, body);
  }
}

void App::ProfileSummary(const ImRect& body) {
  const ProfileTotals totals = Totals();
  const ProfileActivity& activity = profile_activity_;
  ImDrawList* draw = ImGui::GetWindowDrawList();
  const float gap = Px(16.0f);

  // The totals over every game, a panel each.
  const float stats_y = body.Min.y + Px(24.0f);
  const float stats_h = Px(132.0f);
  {
    char achievements[96], hours_in[64], completed[64], streak[96];
    std::snprintf(achievements, sizeof(achievements), t_.strip_achievements, totals.unlocked, totals.total);
    std::snprintf(hours_in, sizeof(hours_in), activity.played == 1 ? t_.stat_hours_in_one : t_.stat_hours_in, activity.played);
    std::snprintf(completed, sizeof(completed), t_.strip_completed, Percent(totals.unlocked, totals.total));
    std::snprintf(streak, sizeof(streak), t_.strip_streak, DaysText(activity.streak).c_str());
    struct Stat {
      Icon icon;
      const char* label;
      std::string value;
    };
    const Stat stats[] = {
        {Icon::kCup, t_.nav_achievements, achievements},
        {Icon::kGamerscore, "Gamerscore", std::to_string(totals.gamerscore) + " / " + std::to_string(totals.total_gamerscore) + " G"},
        {Icon::kClock, t_.stat_hours_short, HoursText(activity.seconds) + " " + hours_in},
        {Icon::kCheckCircle, t_.stat_progress, completed},
        {Icon::kFire, t_.stat_streak_short, streak},
    };
    constexpr Type kLabel{Font::kUiRegular, 14};
    constexpr Type kValue{Font::kUiExtraBold, 22};
    const float width = (body.GetWidth() - gap * 4.0f) / 5.0f;
    for (size_t i = 0; i < std::size(stats); ++i) {
      const float x = body.Min.x + (width + gap) * float(i);
      const ImRect panel(ImVec2(x, stats_y), ImVec2(x + width, stats_y + stats_h));
      DrawPanel(panel);
      const float left = panel.Min.x + Px(23.0f);
      const float inner = width - Px(46.0f);
      float y = panel.GetCenter().y - (Px(22.0f + 10.0f) + LineHeight(kValue)) * 0.5f;
      DrawIcon(stats[i].icon, ImVec2(left, y), 22.0f, col::kAccent, 1.8f);
      LabelMid(kLabel, left + Px(32.0f), y + Px(11.0f), ink::kWarmQuiet, Ellipsize(kLabel, stats[i].label, inner - Px(32.0f)));
      y += Px(32.0f);
      // A longer value (another language's) smaller, rather than cut.
      Type value = kValue;
      while (value.size > 15.0f && MeasureText(value, stats[i].value).x > inner) value.size -= 1.0f;
      DrawLabel(value, ImVec2(left, y), col::kText, Ellipsize(value, stats[i].value, inner), LineHeight(kValue));
    }
  }

  const float top = stats_y + stats_h + gap;
  const float half = (body.GetWidth() - gap) * 0.5f;

  // The week: its hours; a bar a day, Monday first, today in the accent, the days to come dashed.
  {
    const ImRect panel(ImVec2(body.Min.x, top), ImVec2(body.Min.x + half, body.Max.y));
    DrawPanel(panel);
    const float left = panel.Min.x + Px(27.0f);
    const float right = panel.Max.x - Px(27.0f);
    const float y = panel.Min.y + Px(25.0f);
    constexpr Type kTotal{Font::kUiBold, 17};
    const float head_h = LineHeight(kTotal);
    DrawLabel(kSmallCaps, ImVec2(left, y), ink::kWarmNote, Upper(t_.weekly_activity), head_h);
    char total[96];
    std::snprintf(total, sizeof(total), t_.week_total, DurationText(activity.week_seconds).c_str());
    DrawLabel(kTotal, ImVec2(right - MeasureText(kTotal, total).x, y), col::kText, total);

    const std::vector<std::string> names = SplitNames(t_.weekdays, 7);
    constexpr Type kDay{Font::kUiBold, 15};
    constexpr Type kHours{Font::kUiRegular, 13};
    constexpr Type kToday{Font::kMonoBold, 10, 0.1f};
    const float foot = panel.Max.y - Px(25.0f);
    const float day_y = foot - LineHeight(kToday) - Px(8.0f) - LineHeight(kDay);
    const float bars_bottom = day_y - Px(8.0f);
    const float room = bars_bottom - (y + head_h + Px(28.0f)) - Px(8.0f) - LineHeight(kHours);
    const float tallest = std::min(room, Px(300.0f));
    int64_t most = 1;
    for (int64_t seconds : activity.week) most = std::max(most, seconds);
    const float slot = (right - left - Px(10.0f) * 6.0f) / 7.0f;
    for (int i = 0; i < 7; ++i) {
      const float cx = left + (slot + Px(10.0f)) * float(i) + slot * 0.5f;
      const bool today = i == activity.today;
      const bool later = i > activity.today;
      const int64_t seconds = activity.week[i];
      float bar_top;
      if (later) {
        bar_top = bars_bottom - Px(8.0f);
        DashedRect(ImRect(ImVec2(cx - Px(23.0f), bar_top), ImVec2(cx + Px(23.0f), bars_bottom)), Hex(0xFFFFFF, 51), 4.0f, 4.0f, 3.0f, 1.5f);
      } else {
        const float bar = seconds > 0 ? std::max(Px(10.0f), tallest * float(double(seconds) / double(most))) : Px(6.0f);
        bar_top = bars_bottom - bar;
        FillRect(ImRect(ImVec2(cx - Px(23.0f), bar_top), ImVec2(cx + Px(23.0f), bars_bottom)),
                 today ? col::kAccent : Hex(0xF4EEE8, 71), seconds > 0 ? 10.0f : 3.0f);
        LabelCenter(kHours, cx, bar_top - Px(8.0f) - LineHeight(kHours), ink::kWarmQuiet,
                    seconds > 0 ? HoursText(seconds) : std::string("\xE2\x80\x94"));
      }
      LabelCenter(kDay, cx, day_y, today ? col::kText : later ? Hex(0x6F6560) : ink::kWarmQuiet, names[size_t(i)]);
      if (today) LabelCenter(kToday, cx, foot - LineHeight(kToday), col::kAccent, Upper(t_.today));
    }
  }

  // The recent achievements, as many as fit.
  {
    const ImRect panel(ImVec2(body.Max.x - half, top), body.Max);
    DrawPanel(panel);
    const float left = panel.Min.x + Px(27.0f);
    const float right = panel.Max.x - Px(27.0f);
    float y = panel.Min.y + Px(25.0f);
    DrawLabel(kSmallCaps, ImVec2(left, y), ink::kWarmNote, Upper(t_.recent_achievements));
    y += LineHeight(kSmallCaps) + Px(8.0f);
    constexpr Type kName{Font::kUiBold, 17};
    constexpr Type kGame{Font::kUiRegular, 14};
    constexpr Type kScore{Font::kUiExtraBold, 16};
    const std::vector<std::pair<size_t, size_t>> list = Recent(profile_games_);
    if (list.empty()) {
      DrawParagraph(Type{Font::kUiRegular, 16}, ImVec2(left, y + Px(8.0f)), right - left, 1.5f, ink::kWarmNote, t_.recent_empty);
    }
    const float row_h = Px(77.0f);
    for (const auto& [g, i] : list) {
      if (y + row_h > panel.Max.y - Px(12.0f)) break;
      ProfileGame& game = profile_games_[g];
      const Achievement& a = game.achievements->items[i];
      const float cy = y + Px(38.0f);
      const ImRect icon(ImVec2(left, cy - Px(26.0f)), ImVec2(left + Px(52.0f), cy + Px(26.0f)));
      DrawAchievementIcon(ProfileGameIcon(game, i), icon, true, false, 10.0f);
      const std::string score = std::to_string(a.gamerscore) + " G";
      const float score_w = MeasureText(kScore, score).x;
      LabelMid(kScore, right - score_w, cy, col::kAccent, score);
      const float tx = icon.Max.x + Px(16.0f);
      const float tw = right - score_w - Px(16.0f) - tx;
      const float ty = cy - (LineHeight(kName) + Px(3.0f) + LineHeight(kGame)) * 0.5f;
      DrawLabel(kName, ImVec2(tx, ty), col::kText, Ellipsize(kName, a.label, tw));
      const std::string when = WhenText(int64_t((std::max(a.unlocked, kUnixEpoch) - kUnixEpoch) / 10'000'000ULL));
      DrawLabel(kGame, ImVec2(tx, ty + LineHeight(kName) + Px(3.0f)), ink::kWarmNote,
                Ellipsize(kGame, game.info.name + " \xC2\xB7 " + when, tw));
      y += row_h;
      draw->AddRectFilled(ImVec2(left, y - Snap(Px(1.0f))), ImVec2(right, y), Hex(0xFFFFFF, 18));
    }
  }
}

void App::ProfileGames(const ImRect& window, const ImRect& body) {
  constexpr Type kHint{Font::kUiRegular, 17};
  float y = body.Min.y + Px(14.0f);
  DrawLabel(kHint, ImVec2(body.Min.x, y), ink::kWarmQuiet, profile_games_.empty() ? t_.games_hint : t_.games_opened);
  y += LineHeight(kHint) + Px(20.0f);
  if (profile_games_.empty()) {
    return;
  }
  // A card a game, scrolling when they do not fit; its buttons the controller's stops.
  constexpr Type kName{Font::kUiExtraBold, 21};
  constexpr Type kSub{Font::kUiRegular, 15};
  constexpr Type kTag{Font::kMonoBold, 11, 0.1f};
  constexpr Type kStat{Font::kUiBold, 15};
  constexpr Type kScore{Font::kUiRegular, 14};
  const float margin = Px(6.0f);  // the focus's halo inside the scrolling region
  const ImRect area(ImVec2(body.Min.x - margin, y - margin), ImVec2(body.Max.x + margin + Px(8.0f), body.Max.y));
  BeginScroll("##profile_games", area);
  const ImVec2 corner = ImGui::GetCursorScreenPos();
  const ImVec2 origin(corner.x + margin, corner.y + margin);
  const float width = body.GetWidth();
  const float height = Px(140.0f);
  const float step = height + Px(14.0f);
  PillSpec see;
  see.look = PillLook::kSoft;
  see.height = 46.0f;
  see.font = 15.0f;
  see.pad = 18.0f;
  PillSpec open = see;
  PillSpec play = see;
  play.look = PillLook::kPrimary;
  play.pad = 20.0f;
  PillSpec away = see;
  away.look = PillLook::kDashed;
  // The buttons' block as wide on every row, so that the columns line up.
  float widest = 0.0f;
  for (const ProfileGame& game : profile_games_) {
    widest = std::max(widest, game.current     ? PillWidth(play, t_.play_game)
                              : CanPlay(game) ? PillWidth(open, t_.open_its_launcher)
                                              : PillWidth(away, t_.not_installed));
  }
  const float block = PillWidth(see, t_.see_achievements) + Px(10.0f) + widest;
  ImGuiContext& g = *GImGui;
  for (size_t n = 0; n < profile_games_.size(); ++n) {
    ProfileGame& game = profile_games_[n];
    const Achievements* list = game.achievements ? &*game.achievements : nullptr;
    const bool can = CanPlay(game);
    const ImRect card(ImVec2(origin.x, origin.y + step * float(n)), ImVec2(origin.x + width, origin.y + step * float(n) + height));
    ImGui::PushID(int(n));
    const ImGuiID see_id = ImGui::GetID("##see");
    const ImGuiID play_id = ImGui::GetID("##play");
    // In the accent: the one with the focus; without it, this launcher's game.
    const bool focused = g.NavCursorVisible && (g.NavId == see_id || g.NavId == play_id);
    const bool any = g.NavCursorVisible && profile_games_focused_;
    DrawChoice(card, 22.0f, 2.0f, focused || (!any && game.current));
    const float cy = card.GetCenter().y;
    float x = card.Min.x + Px(26.0f);
    GameTile(ImVec2(x, cy - Px(42.0f)), 84.0f, game);
    x += Px(84.0f + 22.0f);

    // The buttons: its achievements, and Play (this game), its launcher, or that it is not on this PC.
    float bx = card.Max.x - Px(26.0f);
    const PillSpec& action = game.current ? play : can ? open : away;
    const char* action_text = game.current ? t_.play_game : can ? t_.open_its_launcher : t_.not_installed;
    bx -= PillWidth(action, action_text);
    const bool act = PillButton("##play", ImVec2(bx, cy - Px(23.0f)), action, action_text, can).pressed;
    if (game.current) page_focus_ = play_id;
    bx -= Px(10.0f) + PillWidth(see, t_.see_achievements);
    const bool look = PillButton("##see", ImVec2(bx, cy - Px(23.0f)), see, t_.see_achievements, list != nullptr).pressed;
    ImGui::PopID();

    // Its achievements: how many, the bar, the gamerscore.
    const float column = card.Max.x - Px(26.0f) - block - Px(22.0f) - Px(280.0f);
    {
      const int unlocked = list ? list->unlocked : 0;
      const int total = list ? int(list->items.size()) : 0;
      const int percent = Percent(unlocked, total);
      const float h = LineHeight(kStat) + Px(8.0f + 8.0f + 8.0f) + LineHeight(kScore);
      float ly = cy - h * 0.5f;
      const std::string count = std::string(t_.nav_achievements) + " " + (list ? std::to_string(unlocked) + " / " + std::to_string(total) : "\xE2\x80\x94");
      const std::string percent_text = std::to_string(percent) + " %";
      DrawLabel(kStat, ImVec2(column, ly), col::kText, count);
      DrawLabel(kStat, ImVec2(column + Px(280.0f) - MeasureText(kStat, percent_text).x, ly), ink::kWarmQuiet, percent_text);
      ly += LineHeight(kStat) + Px(8.0f);
      const uint32_t rgb = game.info.accent;
      const ImU32 accent = rgb ? IM_COL32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, 0xFF) : col::kAccent;
      DrawBar(ImRect(ImVec2(column, ly), ImVec2(column + Px(280.0f), ly + Px(8.0f))), float(percent) / 100.0f, game.current ? col::kAccent : accent);
      ly += Px(16.0f);
      DrawLabel(kScore, ImVec2(column, ly), ink::kWarmNote,
                std::to_string(list ? list->gamerscore : 0) + " / " + std::to_string(list ? list->total_gamerscore : 0) + " G");
    }

    // Its name, and its playtime.
    {
      const float tw = column - Px(22.0f) - x;
      const float tag_w = game.current ? Px(12.0f + 16.0f) + MeasureText(kTag, Upper(t_.this_launcher)).x : 0.0f;
      const float ty = cy - (LineHeight(kName) + Px(6.0f) + LineHeight(kSub)) * 0.5f;
      const std::string name = Ellipsize(kName, game.info.name, tw - tag_w);
      DrawLabel(kName, ImVec2(x, ty), col::kText, name);
      if (game.current) {
        const std::string tag = Upper(t_.this_launcher);
        const float tx = x + MeasureText(kName, name).x + Px(12.0f);
        const float half = (LineHeight(kTag) + Px(6.0f)) * 0.5f;
        const float middle = ty + LineHeight(kName) * 0.5f;
        FillRect(ImRect(ImVec2(tx, middle - half), ImVec2(tx + Px(16.0f) + MeasureText(kTag, tag).x, middle + half)), col::kAccent, 6.0f);
        LabelMid(kTag, tx + Px(8.0f), middle, col::kOnAccent, tag);
      }
      char hours[64], last[96];
      std::snprintf(hours, sizeof(hours), t_.hours_played, HoursText(game.playtime.seconds).c_str());
      std::snprintf(last, sizeof(last), t_.last_seen, WhenText(game.LastSeen()).c_str());
      DrawLabel(kSub, ImVec2(x, ty + LineHeight(kName) + Px(6.0f)), ink::kWarmQuiet,
                Ellipsize(kSub, std::string(hours) + " \xC2\xB7 " + last, tw));
    }
    if (!can) FillRect(card, Fade(col::kBackground, 0.3f), 22.0f);
    if (act) PlayProfileGame(game);
    if (look) {
      profile_game_ = n;
      profile_game_filter_ = 0;
      Navigate(Page::kProfileGame, PressedByNav());
    }
  }
  // Whether one of the cards has the focus, for the next frame.
  profile_games_focused_ = false;
  for (size_t n = 0; n < profile_games_.size(); ++n) {
    ImGui::PushID(int(n));
    if (g.NavId == ImGui::GetID("##see") || g.NavId == ImGui::GetID("##play")) profile_games_focused_ = true;
    ImGui::PopID();
  }
  ImGui::SetCursorScreenPos(corner);
  ImGui::Dummy(ImVec2(width, step * float(profile_games_.size()) + margin));
  FadeScrollEnd(window, area);
  EndScroll();
}

}  // namespace launcher
