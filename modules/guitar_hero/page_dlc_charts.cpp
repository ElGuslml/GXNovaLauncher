// The downloaded World Tour songs' charts (game::kDlcCharts, dlc_charts.h) on the screen: a window that says how many of
// the player's songs lack their notes and which package has them, with the three things to do: put the package in the DLC
// folder and look again (or turn it on, when it is there and off), convert the songs from their own packages, or neither
// for now. It opens by itself once for each song that lacks them, after the DLC folder is read; the DLC page's notice
// opens it at any time. What the player accepted to convert is converted again without asking when it has to be (a newer
// converter, the official package gone).

#include "guitar_hero.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "game.h"
#include "install.h"
#include "launcher_log.h"
#include "ui/board.h"

namespace launcher {

using namespace ui;

namespace {

// About what a converted song takes (158 songs: 411 MB).
constexpr double kSongMb = 2.6;

template <typename... Args>
std::string Text(const char* format, Args... args) {
  const int length = std::snprintf(nullptr, 0, format, args...);
  if (length <= 0) return {};
  std::string result(size_t(length), '\0');
  std::snprintf(result.data(), result.size() + 1, format, args...);
  return result;
}

std::string U8(const std::filesystem::path& p) {
  const std::u8string s = p.u8string();
  return std::string(s.begin(), s.end());
}

bool Has(const std::vector<std::string>& list, const std::string& name) {
  return std::find(list.begin(), list.end(), name) != list.end();
}
void Add(std::vector<std::string>& list, const std::string& name) {
  if (!Has(list, name)) list.push_back(name);
}

}  // namespace

void GuitarHero::DlcRead() {
  setlists_stale_ = true;
  if (!game::kDlcCharts || !app_.dlc_library_) return;
  if (charts_looking_.valid() || charts_job_) {
    charts_again_ = true;  // looked at again after it
    return;
  }
  charts_looking_ = std::async(std::launch::async, SurveyDlcCharts, exe_dir_, *app_.dlc_library_);
}

void GuitarHero::StartCharts(std::vector<DlcChartSong> songs, bool quiet) {
  if (charts_job_ || songs.empty()) return;
  Log("DLC charts: converting %d World Tour songs%s", int(songs.size()), quiet ? " (accepted before)" : "");
  charts_job_ = std::make_unique<ChartsJob>();
  charts_job_->total = int(songs.size());
  charts_job_->quiet = quiet;
  charts_job_->result = std::async(std::launch::async, [job = charts_job_.get(), songs = std::move(songs), exe = exe_dir_] {
    return MakeDlcCharts(
        exe, GameDataRoot(exe), songs,
        [job](int done) {
          // From several threads: the highest stays.
          int seen = job->done.load();
          while (seen < done && !job->done.compare_exchange_weak(seen, done)) {
          }
        },
        &job->cancel);
  });
}

void GuitarHero::PollDlcCharts() {
  if (charts_looking_.valid() && charts_looking_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    try {
      charts_ = charts_looking_.get();
      Log("DLC charts: %d World Tour songs without their notes, %d converted by the launcher (%.2f s)",
          int(charts_->missing.size()), int(charts_->made.size()), charts_->seconds);
      if (!charts_->dropped.empty()) {
        Log("DLC charts: the official notes of %d songs are there: the launcher's deleted", int(charts_->dropped.size()));
      }
    } catch (const std::exception& e) {
      Log("DLC charts: not looked at: %s", e.what());
      charts_.reset();
    }
    if (charts_again_) {
      charts_again_ = false;
      DlcRead();
    } else if (charts_) {
      // Accepted before: made again. New ones: offered, once each.
      std::vector<DlcChartSong> accepted;
      bool fresh = false;
      for (const DlcChartSong& s : charts_->missing) {
        if (Has(own_.dlc_charts, s.name)) {
          accepted.push_back(s);
        } else if (!Has(own_.dlc_charts_later, s.name)) {
          fresh = true;
        }
      }
      if (!accepted.empty()) StartCharts(std::move(accepted), true);
      if (fresh && !charts_offered_) charts_window_.wanted = charts_offered_ = true;
    }
  }
  if (charts_job_ && charts_job_->result.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    DlcChartsResult r = charts_job_->result.get();
    Log("DLC charts: %d songs converted, %d not, %.1f MB in %.1f s%s%s%s", int(r.made.size()), int(r.failed.size()),
        double(r.bytes) / 1e6, r.seconds, r.cancelled ? ", cancelled" : "", r.error.empty() ? "" : ": ", r.error.c_str());
    for (const std::string& f : r.failed) Log("DLC charts: not converted: %s", f.c_str());
    for (const std::string& name : r.made) {
      Add(own_.dlc_charts, name);
      std::erase(own_.dlc_charts_later, name);
    }
    // One that could not be made is not tried by itself again.
    for (const std::string& f : r.failed) {
      const std::string name = f.substr(0, f.find(':'));
      std::erase(own_.dlc_charts, name);
      Add(own_.dlc_charts_later, name);
    }
    Changed();
    const bool quiet = charts_job_->quiet;
    charts_job_.reset();
    if (!quiet && !r.cancelled) charts_window_.result = std::move(r);
    charts_again_ = false;
    DlcRead();
  }
}

std::optional<DlcNotice> GuitarHero::DlcPageNotice() const {
  if (!game::kDlcCharts || !charts_) return {};
  if (charts_job_) {
    return DlcNotice{gt().dc_working, Text(gt().dc_progress, charts_job_->done.load(), charts_job_->total), {}, {}, true};
  }
  if (!charts_->missing.empty()) {
    return DlcNotice{CountText(gt().dc_card_missing, int(charts_->missing.size())), gt().dc_card_missing_text,
                     gt().dc_card_open, gt().dc_text, true};
  }
  if (!charts_->made.empty()) {
    return DlcNotice{CountText(gt().dc_card_made, int(charts_->made.size())), gt().dc_card_made_text, gt().dc_remove,
                     gt().dc_card_made_more, false};
  }
  return {};
}

void GuitarHero::DlcPageNoticePressed() {
  if (!charts_ || charts_job_ || charts_looking_.valid()) return;
  if (!charts_->missing.empty()) {
    charts_window_.wanted = true;
    return;
  }
  AskConfirm(gt().dc_remove_title, gt().dc_remove_text, gt().dc_remove, [this] {
    const bool removed = RemoveDlcCharts(exe_dir_);
    Log("DLC charts: the launcher's %s", removed ? "deleted" : "not deleted (a file in use?)");
    if (removed) {
      // Not offered at once again: the page's notice stays.
      for (const std::string& name : own_.dlc_charts) Add(own_.dlc_charts_later, name);
      own_.dlc_charts.clear();
      Changed();
    }
    DlcRead();
  });
}

void GuitarHero::DrawDlcCharts() {
  ChartsWindow& w = charts_window_;
  constexpr const char* kPopup = "##dlc_charts";
  if (!w.open) {
    // By itself only over a page at rest.
    if (!w.wanted || !charts_ || app_.installing_ || app_.GameRunning() || app_.confirm_.open || app_.info_.open ||
        app_.text_sheet_.open || songs_analysis_ || songs_rescan_job_ ||
        ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId)) {
      return;
    }
    w = ChartsWindow{};
    w.open = true;
    ImGui::OpenPopup(kPopup);
  }
  const ImGuiViewport* viewport = ImGui::GetMainViewport();
  ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
  ImGui::SetNextWindowSize(ImVec2(std::min(viewport->Size.x - Px(32), Px(820)),
                                  std::min(viewport->Size.y - Px(32), std::max(w.height, Px(210)))));
  ImGui::PushStyleColor(ImGuiCol_PopupBg, col::kCardRaised);
  ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, Hex(0x000000, 158));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, Px(18));
  if (ImGui::BeginPopupModal(kPopup, nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings)) {
    constexpr Type kTitle{Font::kDisplayMedium, 28};
    constexpr Type kBody{Font::kUiRegular, 17};
    constexpr Type kSmall{Font::kUiRegular, 15};
    constexpr Type kName{Font::kUiSemiBold, 17};
    constexpr ButtonSpec kGhost{ButtonKind::kGhost, {Font::kUiSemiBold, 16}, 42, 18, 10};
    constexpr ButtonSpec kPrimary{ButtonKind::kPrimary, {Font::kUiSemiBold, 16}, 42, 18, 10};
    const ImVec2 origin = ImGui::GetWindowPos();
    const float left = origin.x + Px(26), width = ImGui::GetWindowWidth() - Px(52), right = left + width;
    float y = origin.y + Px(22);
    // What it shows: the conversion, its result, the folder being looked at, nothing left to do, or the choice.
    const bool working = charts_job_ != nullptr;
    const bool looking = !working && (charts_looking_.valid() || app_.dlc_scan_.valid() || app_.dlc_listing_.valid());
    const int missing = charts_ ? int(charts_->missing.size()) : 0;
    enum class Step { kWorking, kResult, kLooking, kReady, kChoice };
    const Step step = working              ? Step::kWorking
                      : w.result           ? Step::kResult
                      : looking || !charts_ ? Step::kLooking
                      : missing == 0       ? Step::kReady
                                           : Step::kChoice;
    const bool changed = int(step) != w.step;
    w.step = int(step);
    std::string title;
    switch (step) {
      case Step::kWorking: title = gt().dc_working; break;
      case Step::kResult: title = w.result->made.empty() ? gt().dc_none_made : CountText(gt().dc_done, int(w.result->made.size())); break;
      case Step::kLooking: title = gt().dc_looking; break;
      case Step::kReady: title = gt().dc_ready; break;
      case Step::kChoice: title = CountText(gt().dc_title, missing); break;
    }
    y += DrawParagraph(kTitle, ImVec2(left, y), width, 1.2f, col::kText, title) + Px(14);

    const bool b = w.opened && (ButtonPressed(PadButton::kB) || ImGui::IsKeyPressed(ImGuiKey_Escape, false));
    bool close = false;
    ImGuiID focus = 0;
    // The foot's buttons: one at the left, the others at the right, the main one last.
    auto left_button = [&](const char* id, const char* label) {
      const bool pressed = Button(id, ImVec2(left, y), kGhost, label);
      focus = ImGui::GetItemID();
      return pressed;
    };
    switch (step) {
      case Step::kWorking: {
        const int done = charts_job_->done.load(), total = std::max(1, charts_job_->total);
        y += DrawParagraph(kBody, ImVec2(left, y), width, 1.4f, col::kTextMuted, Text(gt().dc_progress, done, total)) + Px(12);
        Progress(ImRect(ImVec2(left, y), ImVec2(right, y + Px(5))), float(done) / float(total), col::kChip, col::kAccent);
        y += Px(24);
        if ((left_button("##dc_cancel", t_.cancel) || b) && !charts_job_->cancel) {
          Log("DLC charts: cancelled");
          charts_job_->cancel = true;
        }
        break;
      }
      case Step::kResult: {
        const DlcChartsResult& r = *w.result;
        std::string text = r.made.empty() ? std::string() : std::string(gt().dc_done_text);
        if (!r.failed.empty()) text += (text.empty() ? "" : " ") + CountText(gt().dc_failed, int(r.failed.size()));
        if (!r.error.empty()) text += (text.empty() ? "" : " ") + Text(gt().dc_error, r.error.c_str());
        y += DrawParagraph(kBody, ImVec2(left, y), width, 1.4f, col::kTextMuted, text) + Px(20);
        close = left_button("##dc_close", t_.close) || b;
        break;
      }
      case Step::kLooking: {
        Progress(ImRect(ImVec2(left, y), ImVec2(right, y + Px(5))),
                 float(0.5 + 0.4 * std::sin(ImGui::GetTime() * 3)), col::kChip, col::kAccent);
        y += Px(24);
        close = left_button("##dc_close", t_.close) || b;
        break;
      }
      case Step::kReady: {
        y += DrawParagraph(kBody, ImVec2(left, y), width, 1.4f, col::kTextMuted, gt().dc_ready_text) + Px(20);
        close = left_button("##dc_close", t_.close) || b;
        break;
      }
      case Step::kChoice: {
        y += DrawParagraph(kBody, ImVec2(left, y), width, 1.4f, col::kText, gt().dc_text) + Px(16);
        // The packages that have them, and how the player's are.
        const int hendrix = charts_->Hendrix();
        const DlcChartsOff* off = nullptr;
        auto package = [&](const char* name, const char* who, int songs, bool of_hendrix) {
          if (!songs) return;
          const DlcChartsOff* here = nullptr;
          for (const DlcChartsOff& o : charts_->off) {
            if ((o.name == kDlcChartsHendrixPackage) == of_hendrix) here = &o;
          }
          if (here) off = here;
          const ImRect r(ImVec2(left, y), ImVec2(right, y + Px(62)));
          DrawChoice(r, 12.0f, 1.0f, false, false);
          const float cy = r.GetCenter().y;
          DrawIcon(here ? Icon::kInfo : Icon::kAlert, ImVec2(r.Min.x + Px(16), cy - Px(10)), 20.0f, col::kAccent, 1.9f);
          const float x = r.Min.x + Px(50), room = r.Max.x - Px(16) - x;
          DrawLabel(kName, ImVec2(x, r.Min.y + Px(9)), col::kText, Ellipsize(kName, here ? here->name : name, room));
          const std::string sub = std::string(who) + "  \xC2\xB7  " + CountText(gt().n_songs, songs) + "  \xC2\xB7  " +
                                  (here ? gt().dc_is_off : gt().dc_not_there);
          DrawLabel(kSmall, ImVec2(x, r.Min.y + Px(34)), col::kTextMuted, Ellipsize(kSmall, sub, room));
          y = r.Max.y + Px(8);
        };
        package(kDlcChartsPackage, gt().dc_from_activision, missing - hendrix, false);
        package(kDlcChartsHendrixPackage, gt().dc_from_community, hendrix, true);
        y += Px(8);
        if (w.asked) {
          DrawIcon(Icon::kAlert, ImVec2(left, y + Px(2)), 17.0f, col::kAccent, 1.9f);
          y += DrawParagraph(kSmall, ImVec2(left + Px(26), y), width - Px(26), 1.4f, col::kText, gt().dc_still) + Px(8);
        }
        DrawIcon(Icon::kInfo, ImVec2(left, y + Px(2)), 17.0f, col::kAccent, 1.9f);
        const std::string mb = std::to_string(std::max(1, int(missing * kSongMb + 0.5)));
        y += DrawParagraph(kSmall, ImVec2(left + Px(26), y), width - Px(26), 1.4f, col::kTextMuted,
                           Text(gt().dc_choice, mb.c_str())) +
             Px(6);
        const std::filesystem::path folder = app_.dlc_library_ ? app_.dlc_library_->folder : std::filesystem::path();
        if (!folder.empty()) {
          if (Link("##dc_folder", ImVec2(left + Px(26), y), Ellipsize(kSmall, U8(folder), width - Px(26)), 15.0f)) OpenFolder(folder);
          y += LineHeight(kSmall) + Px(4);
        }
        y += Px(18);
        const bool later = left_button("##dc_later", gt().dc_later) || b;
        const std::string convert = CountText(gt().dc_convert, missing);
        const char* second = off ? gt().dc_turn_on : gt().dc_again;
        float x = right - ButtonWidth(kPrimary, convert);
        const bool accepted = Button("##dc_convert", ImVec2(x, y), kPrimary, convert);
        focus = ImGui::GetItemID();
        x -= Px(12) + ButtonWidth(kGhost, second);
        const bool other = Button("##dc_second", ImVec2(x, y), kGhost, second);
        if (accepted) {
          StartCharts(charts_->missing, false);
        } else if (other && off) {
          // The player's own package, on.
          for (const DlcChartsOff& o : charts_->off) {
            Log("DLC charts: %s turned on (%d songs)", o.name.c_str(), o.songs);
            if (!o.folder.empty()) {
              SetDlcOn(exe_dir_, o.folder, true);
            } else if (app_.dlc_library_) {
              for (size_t i = 0; i < app_.dlc_library_->packages.size(); ++i) {
                if (app_.dlc_library_->packages[i].relative == o.relative) SetLibraryDlcOn(exe_dir_, *app_.dlc_library_, i, true);
              }
            }
          }
          w.asked = false;
          app_.ListDlc();
          app_.ReadDlcLibrary();
        } else if (other) {
          w.asked = true;
          app_.ListDlc();
          app_.ReadDlcLibrary();
        } else if (later) {
          for (const DlcChartSong& s : charts_->missing) Add(own_.dlc_charts_later, s.name);
          Changed();
          close = true;
        }
        break;
      }
    }
    y += Px(42 + 24);
    w.height = y - origin.y;
    if ((changed || !w.opened) && focus) RequestFocus(focus, true);
    w.opened = true;
    if (close) {
      ImGui::CloseCurrentPopup();
      w = ChartsWindow{};
    }
    ImGui::EndPopup();
  } else {
    w = ChartsWindow{};  // closed by something else
  }
  ImGui::PopStyleVar();
  ImGui::PopStyleColor(2);
}

}  // namespace launcher
