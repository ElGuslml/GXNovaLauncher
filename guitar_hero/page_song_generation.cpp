// The custom songs' analysis sheet and the durable generation queue.

#include "guitar_hero.h"
#include "install.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <numeric>
#include <unordered_map>
#include <unordered_set>

#include "game.h"
#include "launcher_log.h"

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

void CenteredLabel(Type type, float x, float center, ImU32 color, const std::string& label) {
  DrawLabel(type, ImVec2(x, center - LineHeight(type) / 2), color, label);
}

int RemainingSeconds(const DrumQueue& queue) {
  return std::accumulate(queue.pending.begin(), queue.pending.end(), 0,
                         [](int total, const DrumCandidate& job) { return total + job.seconds; });
}

bool Selected(const DrumCandidate& song, CloneHeroDrums choice, bool again, bool adding) {
  return choice != CloneHeroDrums::kNone &&
         ((!song.record && (!song.failed || !adding)) || (again && (song.failed || !song.Matches(choice))));
}

std::string Eta(const GuitarHeroTexts& t, double seconds, bool range) {
  if (seconds < 60) return t.gen_under_min;
  if (seconds >= 3600) {
    const double hours = seconds / 3600;
    if (range) return Text(t.gen_hour_range, int(std::max(1.0, std::floor(hours * 0.8))),
                           int(std::max(2.0, std::ceil(hours * 1.25))));
    return Text(t.gen_hours, hours);
  }
  const int minutes = std::max(1, int(std::lround(seconds / 60)));
  if (range && minutes >= 3)
    return Text(t.gen_min_range, std::max(1, int(std::floor(minutes * 0.8))), int(std::ceil(minutes * 1.25)));
  return Text(t.gen_minutes, minutes);
}

}  // namespace

void GuitarHero::BeginSongAnalysis(fs::path scope, bool adding) {
  if (songs_analysis_ || songs_job_ || songs_rescan_ || app_.GameRunning()) return;
  songs_analysis_ = std::make_unique<AnalysisJob>();
  songs_analysis_->scope = std::move(scope);
  songs_analysis_->adding = adding;
  if (generation_job_) generation_job_->cancel = true;
}

void GuitarHero::FinishSongGeneration() {
  if (!generation_job_) return;
  generation_job_->cancel = true;
  try {
    generation_job_->result.get();
    generation_queue_ = std::move(generation_job_->queue);
  } catch (const std::exception& e) {
    generation_hold_ = true;
    generation_error_ = e.what();
    Log("custom songs: generation stopped: %s", e.what());
    try {
      generation_queue_ = ReadDrumQueue(CloneHeroFolder(exe_dir_));
    } catch (const std::exception&) {
    }
  }
  generation_job_.reset();
  generation_seen_done_ = generation_queue_.done;
  ReadCloneHero();
}

void GuitarHero::PollSongGeneration() {
  if (!game::kCharacterImport || !game::kHasModPacks) return;
  const fs::path folder = CloneHeroFolder(exe_dir_);
  if (!generation_read_) {
    generation_read_ = true;
    try {
      generation_queue_ = ReadDrumQueue(folder);
    } catch (const std::exception& e) {
      generation_hold_ = true;
      generation_error_ = e.what();
    }
  }
  TakeCloneHeroRead();
  const bool playing = app_.GameRunning() || app_.play_after_mod_packs_ || app_.preparing_ ||
                       app_.result() == App::Result::kPlay;
  const bool importing = CharacterImportRunning() || mod_pack_adding_.valid();
  if (generation_job_) {
    if (playing || importing || songs_job_ || songs_rescan_ || songs_analysis_) generation_job_->cancel = true;
    if (generation_job_->result.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
      FinishSongGeneration();
    } else {
      // The songs finished meanwhile: read again when the generation has written the library (at most every 15 s), on
      // a thread (100,000 songs: 0.5 s to read), one read at a time.
      const auto now = std::chrono::steady_clock::now();
      if (generation_seen_done_ != generation_job_->done && now >= generation_refresh_ && !songs_reading_.valid()) {
        generation_refresh_ = now + std::chrono::seconds(1);
        std::error_code ec;
        const auto written = fs::last_write_time(folder / L"library.txt", ec);
        if (!ec && written != generation_library_time_) {
          generation_library_time_ = written;
          generation_seen_done_ = generation_job_->done;
          if (page_ == Page::kCustomSongs || page_ == Page::kDlcCustomSongs) ReadCloneHeroLater();
          else songs_read_ = false;
        }
      }
      return;
    }
  }
  if ((playing || importing) && !songs_analysis_) return;
  if (!playing && !importing && !songs_job_ && songs_rescan_) {
    songs_rescan_ = false;
    StartCloneHero();
  }
  if (songs_job_) return;
  if (songs_analysis_) {
    AnalysisJob* job = songs_analysis_.get();
    if (job->result.valid()) {
      if (job->result.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        job->report = job->result.get();
        Log("custom songs: analysis: %d songs, %d left out, %d charted, %d stems, %d records",
            job->report->scan.songs, job->report->scan.left_out, job->report->charted, job->report->stems,
            job->report->records);
      }
      return;
    }
    if (job->report || job->cancel || playing || importing) return;
    std::vector<fs::path> roots;
    for (const auto& root : own_.clonehero_folders) roots.emplace_back(std::u8string(root.begin(), root.end()));
    if (job->adding) roots.push_back(job->scope);
    ReserveCloneHeroIds(GameFilesFolder(exe_dir_));
    job->result = std::async(std::launch::async, [job, folder, roots = std::move(roots)] {
      return AnalyzeCloneHero(roots, folder, job->scope, !job->adding,
                              [job](int done, int total) {
                                job->total = total;
                                int last = job->done;
                                while (done > last && !job->done.compare_exchange_weak(last, done)) {}
                              }, job->cancel);
    });
    return;
  }
  if (generation_hold_ || generation_queue_.paused || generation_queue_.pending.empty()) return;
  if (playing || importing) return;
  auto running = std::make_unique<GenerationJob>();
  running->queue = generation_queue_;
  running->done = running->queue.done;
  running->failed = running->queue.failed;
  running->remaining = RemainingSeconds(running->queue);
  running->rate = running->queue.rate;
  GenerationJob* job = running.get();
  job->result = std::async(std::launch::async, [job, folder] {
    GenerateDrumQueue(folder, job->queue, job->cancel, [job](int done, int failed, int seconds, double rate) {
      job->remaining = seconds;
      job->failed = failed;
      job->rate = rate;
      job->done = done;
    });
  });
  generation_job_ = std::move(running);
}

void GuitarHero::QueueSongGeneration(const SongAnalysis& analysis, CloneHeroDrums choice, bool again, bool adding) {
  if (choice == CloneHeroDrums::kNone) return;
  const fs::path folder = CloneHeroFolder(exe_dir_);
  DrumQueue next = generation_queue_.pending.empty() ? DrumQueue{} : generation_queue_;
  if (next.pending.empty()) {
    next.choice = choice;
    next.rate = choice == CloneHeroDrums::kAi ? analysis.ai_rate : analysis.plain_rate;
  }
  std::unordered_map<std::string, const CloneHeroSong*> imported;
  for (const auto& song : songs_library_.songs) imported.emplace(song.id, &song);
  // The songs chosen, then the queue without them and with them at its end: one pass each (a pass a song was 12 s of
  // frozen page at 100,000 songs).
  std::vector<const DrumCandidate*> chosen;
  std::unordered_set<std::string> ids;
  for (const DrumCandidate& song : analysis.candidates) {
    if (!Selected(song, choice, again, adding)) continue;
    const auto it = imported.find(song.id);
    if (it == imported.end() || it->second->folder != song.folder) continue;
    if (ids.insert(song.id).second) chosen.push_back(&song);
  }
  std::erase_if(next.pending, [&](const DrumCandidate& old) { return ids.count(old.id) > 0; });
  for (const DrumCandidate* song : chosen) {
    next.pending.push_back(*song);
    next.pending.back().choice = choice;
  }
  if (next.pending.empty()) return;
  try {
    SaveDrumQueue(folder, next);
    generation_queue_ = std::move(next);
    generation_error_.clear();
    generation_hold_ = false;
  } catch (const std::exception& e) {
    generation_error_ = e.what();
    Log("custom songs: could not save the generation queue: %s", e.what());
  }
}

void GuitarHero::ForgetSongGeneration(const fs::path& root) {
  FinishSongGeneration();
  if (generation_queue_.pending.empty()) return;
  DrumQueue next = generation_queue_;
  std::erase_if(next.pending, [&](const DrumCandidate& song) {
    return root.empty() || PlaceCloneHeroSong(song.folder, false, {root}).root >= 0;
  });
  try {
    SaveDrumQueue(CloneHeroFolder(exe_dir_), next);
    generation_queue_ = std::move(next);
  } catch (const std::exception& e) {
    generation_hold_ = true;
    generation_error_ = e.what();
  }
}

void GuitarHero::ChangeSongGeneration(bool paused, bool cancel) {
  FinishSongGeneration();
  DrumQueue next = generation_queue_;
  next.paused = paused;
  if (cancel) {
    next.pending.clear();
    next.cancelled = true;
  }
  try {
    SaveDrumQueue(CloneHeroFolder(exe_dir_), next);
    generation_queue_ = std::move(next);
    generation_error_.clear();
    generation_hold_ = false;
  } catch (const std::exception& e) {
    generation_hold_ = true;
    generation_error_ = e.what();
  }
}

void GuitarHero::DrawSongGeneration(const ImRect& area, std::vector<ImGuiID>& buttons) {
  if (generation_queue_.choice == CloneHeroDrums::kNone && generation_error_.empty()) return;
  constexpr Type kSmall{Font::kUiRegular, 16};
  constexpr ButtonSpec kButton{ButtonKind::kGhost, {Font::kUiSemiBold, 15}, 33, 12, 8};
  const bool pending = !generation_queue_.pending.empty();
  const int total = generation_queue_.done + int(generation_queue_.pending.size());
  const int done = generation_job_ ? generation_job_->done.load() : generation_queue_.done;
  const int failed = generation_job_ ? generation_job_->failed.load() : generation_queue_.failed;
  const bool paused = generation_queue_.paused || generation_hold_ || (pending && !generation_job_);
  const double rate = generation_job_ ? generation_job_->rate.load() : generation_queue_.rate;
  const int seconds = generation_job_ ? generation_job_->remaining.load() : RemainingSeconds(generation_queue_);

  FillRect(area, col::kCard, 12);
  float right = area.Max.x - Px(15);
  const float y = area.Min.y + Px(10);
  if (pending) {
    right -= ButtonWidth(kButton, t_.cancel);
    if (Button("##gen_cancel", ImVec2(right, y), kButton, t_.cancel)) {
      AskConfirm(gt().gen_title, gt().gen_cancel_confirm, gt().gen_cancel_action, [this] { ChangeSongGeneration(false, true); });
    }
    const ImGuiID cancel = ImGui::GetItemID();
    const bool resume = generation_hold_ || generation_queue_.paused;
    const char* label = resume ? gt().gen_resume : gt().gen_pause;
    right -= Px(8) + ButtonWidth(kButton, label);
    if (Button("##gen_pause", ImVec2(right, y), kButton, label)) ChangeSongGeneration(!resume, false);
    buttons.push_back(ImGui::GetItemID());
    buttons.push_back(cancel);
  }
  std::string status = Text(gt().gen_progress, done, total);
  if (pending && paused) status += "  ·  " + std::string(gt().gen_paused);
  else if (pending) status += "  ·  " + Eta(gt(), seconds * rate, done < 5);
  else if (generation_queue_.cancelled) status += "  ·  " + std::string(gt().gen_cancelled);
  if (failed) status += "  ·  " + CountText(gt().n_failed, failed);
  if (!generation_error_.empty()) status = Text(gt().songs_failed, generation_error_.c_str());
  const float left = area.Min.x + Px(15);
  DrawLabel(kSmall, ImVec2(left, y + Px(6)), generation_error_.empty() ? col::kText : col::kError,
            Ellipsize(kSmall, status, right - left - Px(10)));
  Progress(ImRect(ImVec2(left, area.Max.y - Px(11)), ImVec2(area.Max.x - Px(15), area.Max.y - Px(7))),
           total ? float(done) / total : 0, col::kChip, col::kAccent);
}

void GuitarHero::DrawSongAnalysis() {
  if (!songs_analysis_) return;
  AnalysisJob& job = *songs_analysis_;
  constexpr const char* kPopup = "##song_analysis";
  const bool first = !job.opened;
  if (first) ImGui::OpenPopup(kPopup);
  const ImGuiViewport* viewport = ImGui::GetMainViewport();
  ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
  ImGui::SetNextWindowSize(ImVec2(std::min(viewport->Size.x - Px(32), Px(700)),
                                std::min(viewport->Size.y - Px(50), Px(610))));
  ImGui::PushStyleColor(ImGuiCol_PopupBg, col::kCardRaised);
  ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, Hex(0x000000, 158));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, Px(18));
  if (ImGui::BeginPopupModal(kPopup, nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings)) {
    job.opened = true;
    constexpr Type kTitle{Font::kDisplayMedium, 28};
    constexpr Type kText{Font::kUiRegular, 17};
    constexpr Type kChoice{Font::kUiSemiBold, 17};
    constexpr ButtonSpec kGhost{ButtonKind::kGhost, {Font::kUiSemiBold, 16}, 40, 16, 10};
    constexpr ButtonSpec kPrimary{ButtonKind::kPrimary, {Font::kUiSemiBold, 16}, 40, 16, 10};
    const ImVec2 origin = ImGui::GetWindowPos();
    const float left = origin.x + Px(24), width = ImGui::GetWindowWidth() - Px(48);
    float y = origin.y + Px(22);
    DrawLabel(kTitle, ImVec2(left, y), col::kText, job.adding ? gt().gen_add : gt().gen_title);
    y += LineHeight(kTitle) + Px(14);
    const float footer = origin.y + ImGui::GetWindowHeight() - Px(57);
    const SongAnalysis* report = job.report ? &*job.report : nullptr;
    const bool ready = report && report->scan.ok && !job.cancel;
    if (ready) {
      BeginScroll("##analysis_body", ImRect(ImVec2(left, y), ImVec2(left + width, footer - Px(8))));
      const ImVec2 at = ImGui::GetCursorScreenPos();
      float row = at.y;
      const float body = width - Px(12);
      auto line = [&](const std::string& value, ImU32 color = col::kText) {
        row += DrawParagraph(kText, ImVec2(at.x, row), body, 1.25f, color, value) + Px(6);
      };
      line(Text(gt().gen_counts, CountText(gt().n_songs, report->scan.songs).c_str(),
                CountText(gt().n_excluded, report->scan.left_out).c_str(),
                CountText(gt().n_drum_charts, report->charted).c_str(), CountText(gt().n_drum_stems, report->stems).c_str(),
                CountText(gt().n_generated, report->records).c_str()));
      if (!report->exclusions.empty()) {
        std::string reasons;
        for (const auto& [reason, count] : report->exclusions) {
          const char* label = reason == "duplicate" ? gt().songs_reason_duplicate :
                              reason == "encrypted" ? gt().songs_reason_encrypted :
                              reason == "sng" ? gt().songs_reason_sng :
                              reason == "part" ? gt().songs_reason_part :
                              reason == "audio" ? gt().songs_reason_audio :
                              reason == "format" ? gt().songs_reason_audio_bad : gt().songs_reason_chart;
          if (!reasons.empty()) reasons += " · ";
          reasons += std::to_string(count) + " × " + label;
        }
        line(reasons, col::kTextMuted);
      }
      float check_x = at.x;
      std::string_view always = gt().gen_always;
      while (!always.empty()) {
        const size_t split = always.find('|');
        const std::string_view item = always.substr(0, split);
        const float item_width = Px(24) + MeasureText(kText, item).x;
        if (check_x > at.x && check_x + item_width > at.x + body) {
          check_x = at.x;
          row += LineHeight(kText) + Px(5);
        }
        DrawIcon(Icon::kCheck, ImVec2(check_x, row + Px(2)), 15, col::kAccent);
        DrawLabel(kText, ImVec2(check_x + Px(20), row), col::kText, item);
        check_x += item_width + Px(9);
        if (split == std::string_view::npos) break;
        always.remove_prefix(split + 1);
      }
      row += LineHeight(kText) + Px(11);
      if (!job.adding) {
        const char* policy = job.again ? gt().gen_again : gt().gen_missing;
        if (Button("##gen_policy", ImVec2(at.x, row), kGhost, policy)) job.again = !job.again;
        row += Px(48);
      }
      for (const CloneHeroDrums method : {CloneHeroDrums::kNone, CloneHeroDrums::kPlain, CloneHeroDrums::kAi}) {
        int seconds = 0, count = 0;
        double predicted = 0;
        for (const DrumCandidate& song : report->candidates) {
          if (!Selected(song, method, job.again, job.adding)) continue;
          ++count;
          seconds += song.seconds;
          predicted += song.seconds * (song.stem || method == CloneHeroDrums::kPlain ? report->plain_rate : report->ai_rate);
        }
        const bool available = method != CloneHeroDrums::kAi || report->ai_error.empty();
        const char* label = method == CloneHeroDrums::kNone ? gt().gen_none : method == CloneHeroDrums::kPlain ? gt().gen_plain :
                             report->gpu ? gt().gen_gpu : gt().gen_cpu;
        const ImRect choice(ImVec2(at.x, row), ImVec2(at.x + body, row + Px(39)));
        ImGui::PushID(int(method));
        ImGui::BeginDisabled(!available);
        const ItemState item = Item("##method", choice);
        if (item.pressed) job.choice = method;
        if (job.choice == method || item.hovered || item.focused) {
          FillRect(choice, Fade(col::kAccent, job.choice == method ? 0.22f : 0.10f), 8);
          StrokeRect(choice, Fade(col::kAccent, item.focused ? 1.0f : 0.45f), 8);
        }
        DrawIcon(job.choice == method ? Icon::kCheckCircle : Icon::kDisc,
                 choice.Min + ImVec2(Px(10), Px(10)), 18, col::kAccent);
        CenteredLabel(kChoice, choice.Min.x + Px(37), choice.GetCenter().y, available ? col::kText : col::kTextDim, label);
        const std::string estimate = !available ? gt().gen_ai_unavailable : method == CloneHeroDrums::kNone ?
            gt().gen_immediate : Text(gt().gen_estimate, CountText(gt().n_songs, count).c_str(), (seconds + 59) / 60, count ?
            Eta(gt(), predicted, true).c_str() : gt().gen_immediate);
        CenteredLabel(kText, choice.Max.x - Px(12) - MeasureText(kText, estimate).x, choice.GetCenter().y,
                 col::kTextMuted, estimate);
        ImGui::EndDisabled();
        ImGui::PopID();
        row += Px(45);
      }
      line(gt().gen_stems, col::kTextMuted);
      if (!report->ai_error.empty()) line(Text(gt().gen_ai_reason, report->ai_error.c_str()), col::kTextMuted);
      ImGui::SetCursorScreenPos(at);
      ImGui::Dummy(ImVec2(body, row - at.y));
      EndScroll();
    } else {
      std::string status = job.cancel ? gt().songs_cancelled : gt().gen_analyzing;
      if (report && !job.cancel) status = Text(gt().songs_failed, report->scan.error.c_str());
      if (!report && !job.cancel && job.total && job.done < job.total)
        status = Text(gt().gen_analyzing_counts, job.done.load(), job.total.load());
      DrawParagraph(kText, ImVec2(left, y), width, 1.25f, col::kText, status);
      const float fraction = job.total && job.done < job.total ? float(job.done) / job.total :
                             float(0.55 + 0.35 * std::sin(ImGui::GetTime() * 4));
      if (!report) Progress(ImRect(ImVec2(left, y + Px(39)), ImVec2(left + width, y + Px(44))),
                            fraction, col::kChip, col::kAccent);
    }

    bool close = Button("##analysis_cancel", ImVec2(left, footer), kGhost, t_.cancel);
    if (first) RequestFocus(ImGui::GetItemID(), true);
    close = close || (!first && (ButtonPressed(PadButton::kB) || ImGui::IsKeyPressed(ImGuiKey_Escape, false)));
    const char* accept = job.adding ? gt().gen_import : gt().gen_generate;
    const float right = left + width - ButtonWidth(kPrimary, accept);
    if (ready && Button("##analysis_accept", ImVec2(right, footer), kPrimary, accept)) {
      if (job.adding) {
        songs_add_root_ = job.scope;
        songs_after_scan_ = std::move(job.report);
        songs_after_scan_choice_ = job.choice;
        StartCloneHero();
      } else {
        if (!songs_read_) ReadCloneHero();
        QueueSongGeneration(*report, job.choice, job.again, false);
      }
      close = true;
    }
    if (close) job.cancel = true;
    if (job.cancel && !job.result.valid()) {
      ImGui::CloseCurrentPopup();
      songs_analysis_.reset();
    }
    ImGui::EndPopup();
  }
  ImGui::PopStyleVar();
  ImGui::PopStyleColor(2);
}

}  // namespace launcher
