// The drummers of the songs without a drum chart (GHWoRRecomp's local_docs/148 and 159): the sheet that adds a folder
// (what it holds, then how its drummers are animated) or animates those of songs already in the library, and the queue
// that does it in the background, kept between launches.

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

std::string Utf8(const fs::path& path) {
  const std::u8string s = path.u8string();
  return std::string(s.begin(), s.end());
}

int RemainingSeconds(const DrumQueue& queue) {
  return std::accumulate(queue.pending.begin(), queue.pending.end(), 0,
                         [](int total, const DrumCandidate& job) { return total + job.seconds; });
}

// Whether `choice` hears `song`: those without hits, and with `again` those an earlier detector or the other method
// made (the AI's never by the method without it).
bool Wanted(const DrumCandidate& song, CloneHeroDrums choice, bool again) {
  if (choice == CloneHeroDrums::kNone) return false;
  if (!song.record) return true;
  if (!again || (choice == CloneHeroDrums::kPlain && song.method == "ai" && !song.stem)) return false;
  return song.failed || !song.Matches(choice);
}

int CountWanted(const SongAnalysis& report, CloneHeroDrums choice, bool again) {
  return int(std::count_if(report.candidates.begin(), report.candidates.end(),
                           [&](const DrumCandidate& song) { return Wanted(song, choice, again); }));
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

bool GuitarHero::BeginSongAnalysis() {
  if (songs_analysis_ || songs_job_ || songs_rescan_ || app_.GameRunning()) return false;
  songs_analysis_ = std::make_unique<AnalysisJob>();
  songs_analysis_->rates = drum_rates_ ? *drum_rates_ : ReadDrumRates(CloneHeroFolder(exe_dir_));
  if (generation_job_) generation_job_->cancel = true;
  if (songs_changes_job_) songs_changes_job_->cancel = true;
  return true;
}

void GuitarHero::AddSongFolder(fs::path scope) {
  if (!BeginSongAnalysis()) return;
  songs_analysis_->scope = std::move(scope);
  songs_analysis_->adding = true;
}

void GuitarHero::AnimateDrummers(std::set<std::string> ids, std::string subject) {
  if (!BeginSongAnalysis()) return;
  songs_analysis_->ids = std::move(ids);
  songs_analysis_->subject = std::move(subject);
  songs_analysis_->step = 1;
}

void GuitarHero::PollDrumSpeed() {
  if (drum_speed_) {
    if (!songs_analysis_ || songs_analysis_->cancel) drum_speed_->cancel = true;
    if (drum_speed_->result.wait_for(std::chrono::seconds(0)) != std::future_status::ready) return;
    const DrumRates rates = drum_speed_->result.get();
    if (rates.measured || !drum_speed_->cancel) {
      Log("drum speed: %s: %.4f s a second of audio, the AI %.4f on the %s%s%s", rates.measured ? "measured" : "not measured",
          rates.plain, rates.ai, rates.gpu ? "graphics card" : "processor", rates.ai_error.empty() ? "" : ", unavailable: ",
          rates.ai_error.c_str());
      drum_rates_ = rates;
    }
    drum_speed_.reset();
    return;
  }
  AnalysisJob* job = songs_analysis_.get();
  if (!job || job->speed_asked || job->cancel || !job->report || !job->report->scan.ok || job->report->candidates.empty() ||
      (drum_rates_ && drum_rates_->measured)) {
    return;
  }
  job->speed_asked = true;
  drum_speed_ = std::make_unique<DrumSpeedJob>();
  drum_speed_->result = std::async(std::launch::async, [speed = drum_speed_.get(), folder = CloneHeroFolder(exe_dir_),
                                                        samples = job->report->samples] {
    return MeasureDrumRates(folder, samples, speed->cancel);
  });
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
  if (generation_queue_.pending.empty() && generation_queue_.done > 0) {
    generation_finished_ = true;
    generation_finished_seen_ = false;
    Log("custom songs: drum animation: %d songs done, %d failed", generation_queue_.done, generation_queue_.failed);
  }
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
  PollDrumSpeed();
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
    StartCloneHero(std::move(songs_rescan_choice_), std::move(songs_rescan_only_));
  }
  if (songs_job_) return;
  if (songs_analysis_) {
    AnalysisJob* job = songs_analysis_.get();
    if (job->result.valid()) {
      if (job->result.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
        job->report = job->result.get();
        Log("custom songs: analysis: %d songs, %d left out, %d charted, %d stems, %d records, in %.1f s",
            job->report->scan.songs, job->report->scan.left_out, job->report->charted, job->report->stems,
            job->report->records, std::chrono::duration<double>(std::chrono::steady_clock::now() - job->start).count());
      }
      return;
    }
    if (job->report || job->cancel || playing || importing) return;
    std::vector<fs::path> roots;
    for (const auto& root : own_.clonehero_folders) roots.emplace_back(std::u8string(root.begin(), root.end()));
    ReserveCloneHeroIds(GameFilesFolder(exe_dir_));
    job->start = std::chrono::steady_clock::now();
    job->result = std::async(std::launch::async, [job, folder, roots = std::move(roots)] {
      if (!job->adding) return AnalyzeCloneHeroLibrary(folder, job->ids, job->cancel);
      return AnalyzeCloneHeroFolder(roots, folder, job->scope,
                                    [job](int done, int total) {
                                      job->total = total;
                                      int last = job->done;
                                      while (done > last && !job->done.compare_exchange_weak(last, done)) {}
                                    }, job->cancel);
    });
    return;
  }
  if (generation_hold_ || generation_queue_.paused || generation_queue_.pending.empty()) return;
  if (playing || importing || drum_speed_) return;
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

void GuitarHero::QueueSongGeneration(const SongAnalysis& analysis, CloneHeroDrums choice, bool again) {
  if (choice == CloneHeroDrums::kNone) return;
  const fs::path folder = CloneHeroFolder(exe_dir_);
  DrumQueue next = generation_queue_.pending.empty() ? DrumQueue{} : generation_queue_;
  if (next.pending.empty()) {
    next.choice = choice;
    const DrumRates rates = drum_rates_ ? *drum_rates_ : ReadDrumRates(folder);
    next.rate = choice == CloneHeroDrums::kAi ? rates.ai : rates.plain;
  }
  std::unordered_map<std::string, const CloneHeroSong*> imported;
  for (const auto& song : songs_library_.songs) imported.emplace(song.id, &song);
  // The songs chosen, then the queue without them and with them at its end: one pass each (a pass a song was 12 s of
  // frozen page at 100,000 songs).
  std::vector<const DrumCandidate*> chosen;
  std::unordered_set<std::string> ids;
  for (const DrumCandidate& song : analysis.candidates) {
    if (!Wanted(song, choice, again)) continue;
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
    generation_finished_ = false;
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

float GuitarHero::DrawSongGeneration(float left, float right, float y, std::vector<ImGuiID>& buttons) {
  const bool pending = !generation_queue_.pending.empty();
  if (!pending && !generation_finished_ && generation_error_.empty()) return 0.0f;
  generation_finished_seen_ = generation_finished_seen_ || !pending;
  constexpr Type kState{Font::kUiRegular, 17};
  const int total = generation_queue_.done + int(generation_queue_.pending.size());
  const int done = generation_job_ ? generation_job_->done.load() : generation_queue_.done;
  const int failed = generation_job_ ? generation_job_->failed.load() : generation_queue_.failed;
  const bool paused = generation_queue_.paused || generation_hold_ || (pending && !generation_job_);
  const double rate = generation_job_ ? generation_job_->rate.load() : generation_queue_.rate;
  const int seconds = generation_job_ ? generation_job_->remaining.load() : RemainingSeconds(generation_queue_);

  const float height = Px(38.0f), center = y + height * 0.5f;
  float limit = right;
  if (pending) {
    PillSpec spec = SoftPill(PadButton::kA);
    spec.has_key = false;
    spec.height = 36.0f;
    spec.font = 15.0f;
    spec.pad = 16.0f;
    const bool resume = generation_hold_ || generation_queue_.paused;
    const char* pause = resume ? gt().gen_resume : gt().gen_pause;
    limit -= PillWidth(spec, t_.cancel);
    const ImVec2 cancel_at(limit, center - Px(18.0f));
    limit -= Px(8.0f) + PillWidth(spec, pause);
    const bool toggled = PillButton("##gen_pause", ImVec2(limit, center - Px(18.0f)), spec, pause).pressed;
    buttons.push_back(ImGui::GetItemID());
    const bool cancelled = PillButton("##gen_cancel", cancel_at, spec, t_.cancel).pressed;
    buttons.push_back(ImGui::GetItemID());
    if (toggled) ChangeSongGeneration(!resume, false);
    if (cancelled) {
      AskConfirm(gt().gen_title, gt().gen_cancel_confirm, gt().gen_cancel_action, [this] { ChangeSongGeneration(false, true); });
    }
    limit -= Px(18.0f);
  }
  std::string status;
  if (!generation_error_.empty()) {
    status = Text(gt().songs_failed, generation_error_.c_str());
  } else if (pending) {
    status = Text(gt().gen_progress, done, total) + " \xC2\xB7 " + (paused ? std::string(gt().gen_paused) : Eta(gt(), seconds * rate, done < 5));
  } else {
    status = CountText(gt().n_finished, done - failed);
  }
  if (failed) status += " \xC2\xB7 " + CountText(gt().n_failed, failed);
  const bool bad = !generation_error_.empty();
  DrawIcon(bad ? Icon::kAlert : pending ? Icon::kSparkles : Icon::kCheck, ImVec2(left, center - Px(9.0f)), 18.0f,
           bad ? ink::kRed : pending ? col::kAccent : ink::kGreen, 1.9f);
  status = Ellipsize(kState, status, limit - left - Px(28.0f) - (pending ? Px(140.0f) : 0.0f));
  LabelMid(kState, left + Px(28.0f), center, bad ? ink::kRed : ink::kWarm, status);
  if (pending) {
    const float x = left + Px(28.0f) + MeasureText(kState, status).x + Px(18.0f);
    const ImRect bar(ImVec2(x, center - Px(2.0f)), ImVec2(std::max(x, limit), center + Px(2.0f)));
    FillRect(bar, Hex(0xFFFFFF, 30), 2.0f);
    const float fraction = total ? float(done) / float(total) : 0.0f;
    FillRect(ImRect(bar.Min, ImVec2(bar.Min.x + bar.GetWidth() * fraction, bar.Max.y)), col::kAccent, 2.0f);
  }
  return height;
}

// The drummer's step: what is missing, which songs, and the choices with what each costs.
void GuitarHero::SongAnalysisStep(AnalysisJob& job, float left, float width, float& y) {
  const SongAnalysis& report = *job.report;
  constexpr Type kBody{Font::kUiRegular, 17};
  constexpr Type kSmall{Font::kUiRegular, 15};
  constexpr Type kName{Font::kUiBold, 19};
  constexpr Type kTime{Font::kUiSemiBold, 16};
  constexpr Type kBadge{Font::kUiBold, 11, 0.06f};
  const DrumRates& rates = drum_rates_ ? *drum_rates_ : job.rates;
  const bool measuring = !rates.measured && (drum_speed_ || !job.speed_asked);
  const bool ai = rates.ai_error.empty();
  const bool single = job.ids.size() == 1;

  const int missing = CountWanted(report, CloneHeroDrums::kAi, false);
  const int older = int(std::count_if(report.candidates.begin(), report.candidates.end(), [](const DrumCandidate& song) {
    return song.record && song.method == "ai" && !song.stem && !song.Matches(CloneHeroDrums::kAi);
  }));
  auto line = [&](const std::string& text, ImU32 color) {
    y += DrawParagraph(kBody, ImVec2(left, y), width, 1.4f, color, text) + Px(8.0f);
  };
  if (missing) line(CountText(gt().n_silent, missing), col::kText);
  if (!job.adding && older) line(CountText(gt().n_older, older), col::kText);
  line(gt().gen_what, col::kTextMuted);
  y += Px(6.0f);

  // Which songs: only the missing ones, or the earlier ones too. One choice only when there is nothing else.
  const int more = std::max(CountWanted(report, CloneHeroDrums::kAi, true), CountWanted(report, CloneHeroDrums::kPlain, true));
  if (job.adding) job.again = false;
  else if (single || !missing) job.again = true;
  if (!job.adding && !single && missing && more > missing) {
    float x = left;
    for (int i = 0; i < 2; ++i) {
      const bool on = job.again == (i == 1);
      const std::string label = Text(i ? gt().gen_scope_again : gt().gen_scope_missing, std::to_string(i ? more : missing).c_str());
      const ImRect r(ImVec2(x, y), ImVec2(x + MeasureText(kTime, label).x + Px(36.0f), y + Px(38.0f)));
      ImGui::PushID(i);
      const ItemState state = Item("##scope", r);
      ImGui::PopID();
      DrawChoice(r, 19.0f, on || state.focused ? 2.0f : 1.0f, on, state.hovered);
      if (state.focused) FocusRing(r, 19.0f);
      LabelMid(kTime, r.Min.x + Px(18.0f), r.GetCenter().y, on ? col::kText : col::kTextMuted, label);
      if (state.pressed) job.again = i == 1;
      x = r.Max.x + Px(10.0f);
    }
    y += Px(38.0f + 16.0f);
  }

  struct Card {
    CloneHeroDrums choice;
    const char *name, *text;
    int count = 0;
    double seconds = 0;  // to hear them
  };
  std::vector<Card> cards{{CloneHeroDrums::kAi, gt().gen_ai, gt().gen_ai_text}, {CloneHeroDrums::kPlain, gt().gen_plain, gt().gen_plain_text}};
  if (job.adding) cards.push_back({CloneHeroDrums::kNone, gt().gen_none, gt().gen_none_text});
  for (Card& card : cards) {
    for (const DrumCandidate& song : report.candidates) {
      if (!Wanted(song, card.choice, job.again)) continue;
      ++card.count;
      card.seconds += song.seconds * (song.stem || card.choice == CloneHeroDrums::kPlain ? rates.plain : rates.ai);
    }
  }
  // The AI, unless this PC would be at it for long on its processor.
  const bool recommend_ai = ai && cards[0].count && (rates.gpu || cards[0].seconds < 1800.0);
  const CloneHeroDrums recommended = recommend_ai ? CloneHeroDrums::kAi : CloneHeroDrums::kPlain;
  if (!job.chosen) job.choice = recommended;
  if (job.choice == CloneHeroDrums::kAi && !ai) job.choice = CloneHeroDrums::kPlain;

  const float gap = Px(12.0f), pad = Px(16.0f);
  const float card_w = (width - gap * float(cards.size() - 1)) / float(cards.size());
  float text_h = 0.0f;
  for (const Card& card : cards) text_h = std::max(text_h, DrawParagraph(kSmall, ImVec2(0, 0), card_w - pad * 2.0f, 1.4f, 0, card.text, false));
  const float badge_h = Px(22.0f);
  const float card_h = pad + badge_h + Px(6.0f) + LineHeight(kName) + Px(8.0f) + text_h + Px(14.0f) + LineHeight(kTime) + LineHeight(kSmall) + pad;
  for (size_t i = 0; i < cards.size(); ++i) {
    const Card& card = cards[i];
    const bool none = card.choice == CloneHeroDrums::kNone;
    const bool enabled = none || (card.count && (card.choice != CloneHeroDrums::kAi || ai));
    const bool on = job.choice == card.choice && enabled;
    const ImRect r(ImVec2(left + (card_w + gap) * float(i), y), ImVec2(left + (card_w + gap) * float(i) + card_w, y + card_h));
    ImGui::PushID(int(card.choice));
    const ItemState state = Item("##choice", r, enabled);
    const ImGuiID id = ImGui::GetItemID();
    ImGui::PopID();
    if (on && !job.step_shown) {
      RequestFocus(id, true);
      job.step_shown = true;
    }
    if (state.pressed) job.choice = card.choice, job.chosen = true;
    DrawChoice(r, 14.0f, on ? 2.0f : 1.0f, on, state.hovered);
    if (state.focused) FocusRing(r, 14.0f);
    const float x = r.Min.x + pad;
    float cy = r.Min.y + pad;
    DrawIcon(on ? Icon::kCheckCircle : none ? Icon::kClock : card.choice == CloneHeroDrums::kAi ? Icon::kSparkles : Icon::kDrum,
             ImVec2(x, cy), 20.0f, on ? col::kAccent : col::kTextMuted, 1.9f);
    if (!none && card.choice == recommended && enabled) {
      const std::string badge = Upper(gt().gen_recommended);
      const float w = MeasureText(kBadge, badge).x + Px(16.0f);
      const ImRect b(ImVec2(r.Max.x - pad - w, cy), ImVec2(r.Max.x - pad, cy + badge_h));
      FillRect(b, Fade(col::kAccent, 0.2f), 11.0f);
      LabelMid(kBadge, b.Min.x + Px(8.0f), b.GetCenter().y, col::kAccent, badge);
    }
    cy += badge_h + Px(6.0f);
    DrawLabel(kName, ImVec2(x, cy), enabled ? col::kText : col::kTextDim, card.name);
    cy += LineHeight(kName) + Px(8.0f);
    DrawParagraph(kSmall, ImVec2(x, cy), card_w - pad * 2.0f, 1.4f, enabled ? col::kTextMuted : col::kTextDim, card.text);
    cy += text_h + Px(14.0f);
    if (none) continue;
    const bool is_ai = card.choice == CloneHeroDrums::kAi;
    const std::string time = is_ai && !ai ? gt().gen_ai_unavailable : !card.count ? gt().gen_made
                             : measuring ? gt().gen_measuring : Eta(gt(), card.seconds, true);
    DrawLabel(kTime, ImVec2(x, cy), enabled ? col::kText : col::kTextDim, Ellipsize(kTime, time, card_w - pad * 2.0f));
    cy += LineHeight(kTime);
    if (enabled && !measuring) {
      DrawLabel(kSmall, ImVec2(x, cy), col::kTextMuted,
                Ellipsize(kSmall, is_ai && rates.gpu ? gt().gen_on_gpu : gt().gen_on_cpu, card_w - pad * 2.0f));
    }
  }
  y += card_h + Px(16.0f);
  if (!ai) line(Text(gt().gen_ai_reason, rates.ai_error.c_str()), col::kTextMuted);
  if (job.choice != CloneHeroDrums::kNone) {
    DrawIcon(Icon::kInfo, ImVec2(left, y + Px(2.0f)), 17.0f, col::kAccent, 1.9f);
    y += DrawParagraph(kSmall, ImVec2(left + Px(26.0f), y), width - Px(26.0f), 1.4f, col::kTextMuted, gt().gen_background) + Px(8.0f);
  }
}

void GuitarHero::DrawSongAnalysis() {
  if (!songs_analysis_) return;
  AnalysisJob& job = *songs_analysis_;
  constexpr const char* kPopup = "##song_analysis";
  const bool first = !job.opened;
  if (first) ImGui::OpenPopup(kPopup);
  const ImGuiViewport* viewport = ImGui::GetMainViewport();
  const SongAnalysis* report = job.report ? &*job.report : nullptr;
  const bool ready = report && report->scan.ok && !job.cancel;
  const int silent = ready ? CountWanted(*report, CloneHeroDrums::kAi, false) : 0;
  ImGui::SetNextWindowPos(viewport->GetCenter(), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
  ImGui::SetNextWindowSize(ImVec2(std::min(viewport->Size.x - Px(32), Px(ready && job.step == 1 ? 900 : 620)),
                                  std::min(viewport->Size.y - Px(32), std::max(job.height, Px(210)))));
  ImGui::PushStyleColor(ImGuiCol_PopupBg, col::kCardRaised);
  ImGui::PushStyleColor(ImGuiCol_ModalWindowDimBg, Hex(0x000000, 158));
  ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, Px(18));
  if (ImGui::BeginPopupModal(kPopup, nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings)) {
    job.opened = true;
    constexpr Type kTitle{Font::kDisplayMedium, 28};
    constexpr Type kBody{Font::kUiRegular, 17};
    constexpr ButtonSpec kGhost{ButtonKind::kGhost, {Font::kUiSemiBold, 16}, 42, 18, 10};
    constexpr ButtonSpec kPrimary{ButtonKind::kPrimary, {Font::kUiSemiBold, 16}, 42, 18, 10};
    const ImVec2 origin = ImGui::GetWindowPos();
    const float left = origin.x + Px(26), width = ImGui::GetWindowWidth() - Px(52);
    float y = origin.y + Px(22);
    const bool drummer = job.step == 1;
    DrawLabel(kTitle, ImVec2(left, y), col::kText, drummer ? gt().gen_title : gt().gen_add);
    y += LineHeight(kTitle) + Px(4);
    const std::string subject = job.adding ? Utf8(job.scope) : job.subject;
    if (!subject.empty()) {
      DrawLabel(kBody, ImVec2(left, y), col::kTextMuted, Ellipsize(kBody, subject, width));
      y += LineHeight(kBody);
    }
    y += Px(14);

    // Whether the songs of the sheet leave anything to do for a drummer.
    const bool nothing = ready && !job.adding && !CountWanted(*report, CloneHeroDrums::kAi, true);
    if (ready && drummer && !nothing) {
      SongAnalysisStep(job, left, width, y);
    } else if (ready && drummer) {
      y += DrawParagraph(kBody, ImVec2(left, y), width, 1.4f, col::kText, std::string(gt().gen_made) + ".") + Px(14);
    } else if (ready) {
      // What the folder holds, a line each.
      auto row = [&](Icon icon, ImU32 color, const std::string& text) {
        DrawIcon(icon, ImVec2(left, y + Px(2)), 20, color, 1.9f);
        y += DrawParagraph(kBody, ImVec2(left + Px(32), y), width - Px(32), 1.35f, col::kText, text) + Px(10);
      };
      int duplicates = 0, left_out = 0;
      for (const auto& [reason, count] : report->exclusions) (reason == "duplicate" ? duplicates : left_out) += count;
      if (report->scan.songs) row(Icon::kCheckCircle, col::kAccent, CountText(gt().n_found, report->scan.songs));
      else row(Icon::kInfo, col::kTextMuted, duplicates || left_out ? gt().songs_list_nothing : gt().songs_none);
      if (report->charted) row(Icon::kDrum, col::kTextMuted, CountText(gt().n_found_drums, report->charted));
      if (silent) row(Icon::kSparkles, col::kTextMuted, CountText(gt().n_found_silent, silent));
      if (duplicates) row(Icon::kDisc, col::kTextMuted, CountText(gt().n_found_duplicates, duplicates));
      if (left_out) row(Icon::kAlert, col::kTextMuted, CountText(gt().n_found_left_out, left_out));
      y += Px(6);
    } else {
      std::string status = job.cancel ? gt().songs_cancelled : gt().gen_analyzing;
      if (report && !job.cancel) status = Text(gt().songs_failed, report->scan.error.c_str());
      if (!report && !job.cancel && job.total && job.done < job.total)
        status = Text(gt().gen_analyzing_counts, job.done.load(), job.total.load());
      y += DrawParagraph(kBody, ImVec2(left, y), width, 1.25f, col::kText, status) + Px(16);
      const float fraction = job.total ? float(job.done) / float(job.total) : float(0.5 + 0.4 * std::sin(ImGui::GetTime() * 3));
      if (!report) Progress(ImRect(ImVec2(left, y), ImVec2(left + width, y + Px(5))), fraction, col::kChip, col::kAccent);
      y += Px(22);
    }

    // The foot: Cancel or Back, and what comes next.
    const bool can_back = ready && drummer && job.adding;
    const bool back = Button("##analysis_cancel", ImVec2(left, y), kGhost, can_back ? gt().gen_back : t_.cancel);
    const ImGuiID back_id = ImGui::GetItemID();
    const bool next_step = ready && !drummer && silent > 0;
    const bool usable = ready && (job.adding ? report->scan.songs > 0
                                             : !nothing && CountWanted(*report, job.choice, job.again) > 0);
    bool accepted = false;
    ImGuiID accept_id = 0;
    if (usable) {
      const std::string accept = next_step ? std::string(gt().gen_next)
                                 : job.adding ? CountText(gt().n_add_songs, report->scan.songs) : std::string(gt().gen_start);
      accepted = Button("##analysis_accept", ImVec2(left + width - ButtonWidth(kPrimary, accept), y), kPrimary, accept);
      accept_id = ImGui::GetItemID();
    }
    y += Px(42 + 24);
    job.height = y - origin.y;
    if (first) RequestFocus(back_id, true);
    if (ready && !job.step_shown && (!drummer || nothing)) {
      RequestFocus(accept_id ? accept_id : back_id, true);
      job.step_shown = true;
    }

    const bool b = !first && (ButtonPressed(PadButton::kB) || ImGui::IsKeyPressed(ImGuiKey_Escape, false));
    bool close = false;
    if (back || b) {
      if (can_back) job.step = 0, job.step_shown = false;
      else close = true;
    } else if (accepted && next_step) {
      job.step = 1;
      job.step_shown = false;
    } else if (accepted) {
      const CloneHeroDrums choice = drummer ? job.choice : CloneHeroDrums::kNone;
      Log("custom songs: %s, the drummers: %s%s", job.adding ? "the folder added" : "chosen",
          choice == CloneHeroDrums::kNone ? "not now" : choice == CloneHeroDrums::kAi ? "with the AI" : "without the AI",
          job.again ? ", the earlier ones too" : "");
      if (job.adding) {
        songs_add_root_ = job.scope;
        songs_after_scan_ = std::move(job.report);
        songs_after_scan_choice_ = choice;
        StartCloneHero();
      } else {
        if (!songs_read_) ReadCloneHero();
        QueueSongGeneration(*report, choice, job.again);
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
