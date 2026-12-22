// Custom > Songs' scan window (GHWoRRecomp's local_docs/168): before converting, what changed in the player's folders,
// counted by reason and by folder (the chosen folders and the playlists in them), each with what converting it takes
// on this PC (clonehero_import.h's SurveyCloneHero and its rates). What is ticked is converted; what is not stays as it
// is and is offered again at the next scan. A folder or a playlist can be scanned alone, the same way.

#include "guitar_hero.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>

#include "game.h"
#include "launcher_log.h"
#include "ui/board.h"

namespace launcher {

namespace fs = std::filesystem;
using namespace ui;

namespace {

template <typename... Args>
std::string Text(const char* format, Args... args) {
  const int length = std::snprintf(nullptr, 0, format, args...);
  if (length <= 0) return {};
  std::string result(size_t(length), '\0');
  std::snprintf(result.data(), result.size() + 1, format, args...);
  return result;
}

fs::path PathOf(const std::string& utf8) { return fs::path(std::u8string(utf8.begin(), utf8.end())); }

// A time as the drummers' sheet says it.
std::string Eta(const GuitarHeroTexts& t, double seconds) {
  if (seconds < 60) return t.gen_under_min;
  if (seconds >= 3600) return Text(t.gen_hours, seconds / 3600);
  return Text(t.gen_minutes, std::max(1, int(std::lround(seconds / 60))));
}

bool Under(const std::wstring& folder, const std::wstring& root) {
  constexpr wchar_t kSeparator = wchar_t(std::filesystem::path::preferred_separator);
  return folder.size() >= root.size() && folder.compare(0, root.size(), root) == 0 &&
         (folder.size() == root.size() || root.back() == kSeparator || folder[root.size()] == kSeparator);
}

// Ticked by default: what the player expects a scan to do. A newer converter or measure of every song, and songs that
// could not be used, only when asked for (they are the costly bulk, or fail again).
bool OnByDefault(CloneHeroReason r) {
  return r == CloneHeroReason::kNew || r == CloneHeroReason::kChart || r == CloneHeroReason::kAudio ||
         r == CloneHeroReason::kGone;
}

}  // namespace

void GuitarHero::OpenRescan(fs::path only, std::vector<fs::path> under, std::set<std::string> ids, std::string subject) {
  if (songs_rescan_job_ || songs_job_ || songs_rescan_ || songs_analysis_ || own_.clonehero_folders.empty() ||
      app_.GameRunning()) {
    return;
  }
  if (songs_changes_job_) songs_changes_job_->cancel = true;
  auto job = std::make_unique<RescanJob>();
  job->only = std::move(only);
  job->under = std::move(under);
  job->ids = std::move(ids);
  job->subject = std::move(subject);
  // A folder or a playlist asked for: all of it ticked.
  const bool scoped = !job->only.empty() || !job->under.empty() || !job->ids.empty();
  for (size_t r = 0; r < size_t(CloneHeroReason::kCount); ++r) job->reason_on[r] = scoped || OnByDefault(CloneHeroReason(r));
  std::vector<fs::path> roots;
  for (const std::string& f : own_.clonehero_folders) roots.push_back(PathOf(f));
  job->result = std::async(std::launch::async, [raw = job.get(), roots, folder = CloneHeroFolder(exe_dir_)] {
    return SurveyCloneHero(roots, folder, raw->cancel, raw->only);
  });
  songs_rescan_job_ = std::move(job);
  Log("clone hero: comparing the folders with the library%s%s", songs_rescan_job_->subject.empty() ? "" : ": ",
      songs_rescan_job_->subject.c_str());
}

void GuitarHero::PollRescan() {
  RescanJob* job = songs_rescan_job_.get();
  if (!job || !job->result.valid() || job->result.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
  CloneHeroSurvey survey;
  try {
    survey = job->result.get();
  } catch (const std::exception& e) {
    survey.error = e.what();
  }
  // A playlist's: only the songs in it.
  if (!job->under.empty() || !job->ids.empty()) {
    std::vector<std::wstring> under;
    for (const fs::path& dir : job->under) under.push_back(CloneHeroFolderKey(dir));
    std::erase_if(survey.pending, [&](const CloneHeroPending& p) {
      if (!p.id.empty() && job->ids.count(p.id)) return false;
      const std::wstring key = CloneHeroFolderKey(p.folder);
      return std::none_of(under.begin(), under.end(), [&](const std::wstring& u) { return Under(key, u); });
    });
  }
  // The groups: each chosen folder, and the playlists (its first folders) in it.
  std::vector<fs::path> roots;
  for (const std::string& f : own_.clonehero_folders) roots.push_back(PathOf(f));
  const std::vector<std::string> root_names = CloneHeroRootNames(roots);
  std::map<std::string, int> by_name;
  for (const CloneHeroPending& p : survey.pending) {
    const CloneHeroPlace place = PlaceCloneHeroSong(p.folder, p.rock_band, roots);
    std::string name = place.root >= 0 ? root_names[size_t(place.root)] : std::string(gt().songs_no_playlist);
    if (!place.folders.empty()) name += "  \xE2\x80\xBA  " + place.folders.front();
    auto [it, fresh] = by_name.emplace(name, int(job->groups.size()));
    if (fresh) job->groups.push_back(name);
    job->group_of.push_back(it->second);
  }
  job->group_on.assign(job->groups.size(), true);
  Log("clone hero: %d songs found, %d with something to convert or take out (%s)", survey.songs, int(survey.pending.size()),
      survey.ok ? "compared" : survey.error.c_str());
  job->survey = std::move(survey);
}

void GuitarHero::DrawRescan() {
  if (!songs_rescan_job_) return;
  RescanJob& job = *songs_rescan_job_;
  constexpr const char* kPopup = "##song_rescan";
  const bool first = !job.opened;
  if (first) ImGui::OpenPopup(kPopup);
  const ImGuiViewport* viewport = ImGui::GetMainViewport();
  const CloneHeroSurvey* survey = job.survey ? &*job.survey : nullptr;
  const bool ready = survey && survey->ok && !job.cancel;
  const bool any = ready && !survey->pending.empty();
  ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
  ImGui::SetNextWindowSize(ImVec2(std::min(viewport->Size.x - Px(32), Px(any ? 900 : 620)),
                                  std::min(viewport->Size.y - Px(32), std::max(job.height, Px(210)))));
  ImGui::PushStyleColor(ImGuiCol_PopupBg, col::kCardRaised);
  ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, Hex(0x000000, 158));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, Px(18));
  if (ImGui::BeginPopupModal(kPopup, nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings)) {
    job.opened = true;
    constexpr Type kTitle{Font::kDisplayMedium, 28};
    constexpr Type kBody{Font::kUiRegular, 17};
    constexpr Type kSmall{Font::kUiRegular, 15};
    constexpr Type kHead{Font::kUiBold, 12, 0.08f};
    constexpr Type kName{Font::kUiSemiBold, 17};
    constexpr Type kCount{Font::kUiSemiBold, 15};
    constexpr ButtonSpec kGhost{ButtonKind::kGhost, {Font::kUiSemiBold, 16}, 42, 18, 10};
    constexpr ButtonSpec kPrimary{ButtonKind::kPrimary, {Font::kUiSemiBold, 16}, 42, 18, 10};
    const ImVec2 origin = ImGui::GetWindowPos();
    const float left = origin.x + Px(26), width = ImGui::GetWindowWidth() - Px(52);
    float y = origin.y + Px(22);
    DrawLabel(kTitle, ImVec2(left, y), col::kText, gt().rs_title);
    y += LineHeight(kTitle) + Px(4);
    if (!job.subject.empty()) {
      DrawLabel(kBody, ImVec2(left, y), col::kTextMuted, Ellipsize(kBody, job.subject, width));
      y += LineHeight(kBody);
    }
    y += Px(14);

    // What is converted with the ticks as they are: the songs, their time.
    constexpr size_t kReasons = size_t(CloneHeroReason::kCount);
    int chosen = 0;
    double chosen_seconds = 0;
    ImGuiID first_row = 0;
    if (any) {
      const std::vector<CloneHeroPending>& pending = survey->pending;
      int reason_n[kReasons] = {};
      double reason_s[kReasons] = {};
      std::vector<int> group_n(job.groups.size(), 0);
      std::vector<double> group_s(job.groups.size(), 0.0);
      for (size_t i = 0; i < pending.size(); ++i) {
        const size_t r = size_t(pending[i].reason);
        const size_t g = size_t(job.group_of[i]);
        if (job.group_on[g]) ++reason_n[r], reason_s[r] += pending[i].seconds;
        if (job.reason_on[r]) ++group_n[g], group_s[g] += pending[i].seconds;
        if (job.group_on[g] && job.reason_on[r]) ++chosen, chosen_seconds += pending[i].seconds;
      }
      int reason_all[kReasons] = {};
      for (const CloneHeroPending& p : pending) ++reason_all[size_t(p.reason)];

      // A row: its tick, its name and what it does, its songs and their time at the right.
      auto row = [&](ImGuiID id, float x, float w, bool& on, const std::string& name, const char* text, int songs,
                     double seconds, bool timed) {
        const float h = Px(text ? 58.0f : 44.0f);
        const ImRect r(ImVec2(x, y), ImVec2(x + w, y + h));
        const ItemState state = Item(id, r);
        if (!first_row) first_row = id;
        if (state.pressed) on = !on;
        DrawChoice(r, 12.0f, on || state.focused ? 2.0f : 1.0f, on, state.hovered);
        if (state.focused) FocusRing(r, 12.0f);
        const float icon_x = r.Min.x + Px(14), cy = r.GetCenter().y;
        if (on) {
          DrawIcon(Icon::kCheckCircle, ImVec2(icon_x, cy - Px(10)), 20.0f, col::kAccent, 1.9f);
        } else {
          ImGui::GetWindowDrawList()->AddCircle(ImVec2(icon_x + Px(10), cy), Px(8.5f), col::kTextDim, 0, Px(1.6f));
        }
        std::string right = CountText(gt().n_songs, songs);
        if (timed && songs) right += "  \xC2\xB7  " + Eta(gt(), seconds);
        const float right_w = MeasureText(kCount, right).x;
        LabelMid(kCount, r.Max.x - Px(14) - right_w, cy, on ? col::kText : col::kTextMuted, right);
        const float name_x = icon_x + Px(32), room = r.Max.x - Px(28) - right_w - name_x;
        if (text) {
          DrawLabel(kName, ImVec2(name_x, r.Min.y + Px(8)), on ? col::kText : col::kTextMuted, Ellipsize(kName, name, room));
          DrawLabel(kSmall, ImVec2(name_x, r.Min.y + Px(32)), col::kTextMuted, Ellipsize(kSmall, text, room));
        } else {
          LabelMid(kName, name_x, cy, on ? col::kText : col::kTextMuted, Ellipsize(kName, name, room));
        }
        y = r.Max.y + Px(8);
      };

      DrawLabel(kHead, ImVec2(left, y), col::kTextMuted, Upper(gt().rs_why));
      y += LineHeight(kHead) + Px(8);
      for (size_t r = 0; r < kReasons; ++r) {
        if (!reason_all[r]) continue;
        ImGui::PushID(int(r));
        row(ImGui::GetID("##reason"), left, width, job.reason_on[r], gt().rs_reason[r], gt().rs_reason_text[r],
            reason_n[r], reason_s[r], CloneHeroReason(r) != CloneHeroReason::kGone);
        ImGui::PopID();
      }
      // The folders: as many as fit, the rest scrolled.
      if (job.groups.size() > 1 || !job.subject.empty()) {
        y += Px(10);
        DrawLabel(kHead, ImVec2(left, y), col::kTextMuted, Upper(gt().rs_where));
        y += LineHeight(kHead) + Px(8);
        const float row_h = Px(44 + 8);
        const float foot = Px(16 + 22 * 2 + 18 + 42 + 24);
        const float room = std::max(row_h * 2.0f, viewport->Pos.y + viewport->Size.y - Px(16) - foot - y);
        const float list_h = std::min(row_h * float(job.groups.size()), room);
        BeginScroll("##rescan_groups", ImRect(ImVec2(left, y), ImVec2(left + width + Px(12), y + list_h)));
        const ImVec2 top = ImGui::GetCursorScreenPos();
        const float outer_y = y;
        y = top.y;
        std::vector<size_t> order(job.groups.size());
        for (size_t g = 0; g < order.size(); ++g) order[g] = g;
        std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return job.groups[a] < job.groups[b]; });
        for (const size_t g : order) {
          ImGui::PushID(int(g));
          bool on = job.group_on[g];
          row(ImGui::GetID("##group"), left, width, on, job.groups[g], nullptr, group_n[g], group_s[g], true);
          job.group_on[g] = on;
          ImGui::PopID();
        }
        ImGui::SetCursorScreenPos(top);
        ImGui::Dummy(ImVec2(width, y - top.y));
        EndScroll();
        y = outer_y + list_h + Px(8);
      }
      y += Px(8);
      DrawIcon(Icon::kInfo, ImVec2(left, y + Px(2)), 17.0f, col::kAccent, 1.9f);
      std::string note = chosen ? gt().rs_rest : gt().rs_nothing;
      if (!survey->rates_measured) note += " " + std::string(gt().rs_about);
      y += DrawParagraph(kSmall, ImVec2(left + Px(26), y), width - Px(26), 1.4f, col::kTextMuted, note) + Px(16);
    } else if (ready) {
      y += DrawParagraph(kBody, ImVec2(left, y), width, 1.4f, col::kText,
                         Text(gt().rs_up_to_date, std::to_string(survey->songs).c_str())) +
           Px(16);
    } else {
      std::string status = job.cancel ? gt().songs_cancelled : gt().rs_looking;
      if (survey && !job.cancel) status = Text(gt().songs_failed, survey->error.c_str());
      y += DrawParagraph(kBody, ImVec2(left, y), width, 1.25f, col::kText, status) + Px(16);
      if (!survey) {
        Progress(ImRect(ImVec2(left, y), ImVec2(left + width, y + Px(5))),
                 float(0.5 + 0.4 * std::sin(ImGui::GetTime() * 3)), col::kChip, col::kAccent);
      }
      y += Px(22);
    }

    // The foot: Cancel (or Close), and what is converted.
    const bool back = Button("##rescan_cancel", ImVec2(left, y), kGhost, any || !ready ? t_.cancel : t_.close);
    const ImGuiID back_id = ImGui::GetItemID();
    bool accepted = false;
    if (any) {
      std::string accept = CountText(gt().rs_convert, chosen);
      if (chosen && chosen_seconds >= 1) accept += "  \xC2\xB7  " + Eta(gt(), chosen_seconds);
      accepted = Button("##rescan_accept", ImVec2(left + width - ButtonWidth(kPrimary, accept), y), kPrimary, accept,
                        chosen > 0);
    }
    y += Px(42 + 24);
    job.height = y - origin.y;
    if (first) RequestFocus(back_id, true);
    if (ready && !job.focused) {
      RequestFocus(first_row ? first_row : back_id, true);
      job.focused = true;
    }

    const bool b = !first && (ButtonPressed(PadButton::kB) || ImGui::IsKeyPressed(ImGuiKey_Escape, false));
    bool close = back || b;
    if (accepted && chosen) {
      auto choice = std::make_shared<CloneHeroChoice>();
      const std::vector<CloneHeroPending>& pending = survey->pending;
      for (size_t i = 0; i < pending.size(); ++i) {
        if (job.reason_on[size_t(pending[i].reason)] && job.group_on[size_t(job.group_of[i])]) {
          choice->folders.insert(CloneHeroFolderKey(pending[i].folder));
        }
      }
      std::string reasons;
      for (size_t r = 0; r < kReasons; ++r) {
        if (job.reason_on[r]) reasons += std::string(reasons.empty() ? "" : ", ") + gt().rs_reason[r];
      }
      Log("clone hero: %d songs chosen to convert (%s), about %.0f s", chosen, reasons.c_str(), chosen_seconds);
      StartCloneHero(std::move(choice), job.only);
      close = true;
    }
    if (close) job.cancel = true;
    if (job.cancel && (!job.result.valid() ||
                       job.result.wait_for(std::chrono::seconds(0)) == std::future_status::ready)) {
      if (job.result.valid()) job.result.get();
      ImGui::CloseCurrentPopup();
      songs_rescan_job_.reset();
    }
    ImGui::EndPopup();
  }
  ImGui::PopStyleVar();
  ImGui::PopStyleColor(2);
}

}  // namespace launcher
