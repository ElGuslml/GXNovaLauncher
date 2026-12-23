// The downloaded World Tour songs' charts: see dlc_charts.h.

#include "dlc_charts.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <fstream>
#include <future>
#include <map>
#include <mutex>
#include <stdexcept>
#include <string_view>
#include <thread>
#include <unordered_map>
#include <utility>

#include "gh_formats.h"
#include "gh_qb_files.h"
#include "song_import.h"

namespace launcher {

namespace {

namespace fs = std::filesystem;
using Bytes = std::vector<uint8_t>;

constexpr size_t kMaxPakBytes = size_t(64) << 20;
constexpr char kListFile[] = "charts.txt";
// The songs whose chart is in the community's pack.
constexpr const char* kHendrix[] = {"dlc22", "dlc23", "dlc24", "dlc92", "dlc96", "dlc97"};

std::string U8(const fs::path& p) {
  const std::u8string s = p.u8string();
  return std::string(s.begin(), s.end());
}

fs::path ChartsFolder(const fs::path& exe_dir) { return DlcFolder(exe_dir) / kDlcChartsFolder; }
std::string ChartFile(const std::string& song) { return "b" + song + "_song.pak.xen"; }

// World Tour's downloaded songs, with what the official charts have otherwise.
const std::unordered_map<std::string_view, const OfficialSong*>& Songs() {
  static const auto songs = [] {
    std::unordered_map<std::string_view, const OfficialSong*> out;
    for (const auto& [name, official] : GhwtDlcOfficialTable()) out.emplace(name, &official);
    return out;
  }();
  return songs;
}

// The song a file is of, `head` and `tail` around its name; empty when it is not one of World Tour's downloaded.
std::string SongOf(std::string_view file, std::string_view head, std::string_view tail) {
  if (file.size() <= head.size() + tail.size() || !file.starts_with(head) || !file.ends_with(tail)) return {};
  const std::string_view name = file.substr(head.size(), file.size() - head.size() - tail.size());
  return Songs().count(name) ? std::string(name) : std::string();
}
std::string MusicOf(std::string_view file) { return SongOf(file, "a", "_1.fsb.xen"); }
std::string ChartOf(std::string_view file) { return SongOf(file, "b", "_song.pak.xen"); }
std::string OriginalOf(std::string_view file) {
  std::string song = SongOf(file, "a", "_s.pak.xen");
  return song.empty() ? SongOf(file, "a", "_song.pak.xen") : song;
}

// A package's text pak with its songs' section names (adl<N>_t[_<language>].pak, adl<N>_text[_<language>].pak): the
// language's place in WtSong::section_names, else -1.
int SectionNamesOf(std::string_view file) {
  constexpr std::string_view kEnd = ".pak.xen";
  if (!file.starts_with("adl") || !file.ends_with(kEnd)) return -1;
  file.remove_suffix(kEnd.size());
  file.remove_prefix(3);
  size_t digits = 0;
  while (digits < file.size() && std::isdigit(uint8_t(file[digits]))) ++digits;
  if (!digits) return -1;
  file.remove_prefix(digits);
  if (file.starts_with("_text")) {
    file.remove_prefix(5);
  } else if (file.starts_with("_t")) {
    file.remove_prefix(2);
  } else {
    return -1;
  }
  constexpr std::string_view kLanguages[] = {"", "_f", "_i", "_g", "_s"};
  const auto at = std::find(std::begin(kLanguages), std::end(kLanguages), file);
  return at == std::end(kLanguages) ? -1 : int(at - std::begin(kLanguages));
}

// The names of the files at the root of a package or a folder; none when it cannot be read.
std::vector<std::string> RootNames(const fs::path& source, std::string* name = nullptr) {
  std::vector<std::string> names;
  std::vector<RootFile> none;
  ReadRootFiles(
      source,
      [&names](const std::string& n) {
        names.push_back(n);
        return false;
      },
      0, none, name);
  return names;
}

// charts.txt: "<song>=<version>" a line.
std::map<std::string, int> ReadList(const fs::path& folder) {
  std::map<std::string, int> out;
  std::ifstream in(folder / kListFile, std::ios::binary);
  std::string line;
  while (std::getline(in, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    const size_t eq = line.find('=');
    if (line.empty() || line[0] == '#' || eq == std::string::npos) continue;
    out[line.substr(0, eq)] = std::atoi(line.c_str() + eq + 1);
  }
  return out;
}

void WriteFile(const fs::path& p, const void* data, size_t size) {
  std::ofstream out(p, std::ios::binary | std::ios::trunc);
  out.write(static_cast<const char*>(data), std::streamsize(size));
  out.close();
  if (!out) throw std::runtime_error("not written: " + U8(p));
}

// The folder's list and its manifest, of the songs in `list` whose chart is there; the folder gone when there is none.
void WriteFolder(const fs::path& folder, std::map<std::string, int> list) {
  std::error_code ec;
  std::erase_if(list, [&](const auto& s) { return !fs::exists(folder / ChartFile(s.first), ec); });
  if (list.empty()) {
    fs::remove_all(folder, ec);
    return;
  }
  std::vector<uint32_t> numbers;
  std::string text = "# Guitar Hero World Tour's downloaded songs converted by the launcher, and by which version.\n";
  for (const auto& [name, version] : list) {
    numbers.push_back(uint32_t(std::atoi(name.c_str() + 3)));
    text += name + "=" + std::to_string(version) + "\n";
  }
  std::sort(numbers.begin(), numbers.end());
  const auto [name, manifest] = SongFolderManifest(kDlcChartsFolder, "cdl0", numbers);
  WriteFile(folder / name, manifest.data(), manifest.size());
  WriteFile(folder / kListFile, text.data(), text.size());
}

}  // namespace

int DlcChartsSurvey::Hendrix() const {
  return int(std::count_if(missing.begin(), missing.end(), [](const DlcChartSong& s) { return s.hendrix; }));
}

DlcChartsSurvey SurveyDlcCharts(const fs::path& exe_dir, const DlcLibrary& library) {
  const auto started = std::chrono::steady_clock::now();
  DlcChartsSurvey out;
  std::set<std::string> charts;  // official, or another's: in what the game reads
  std::map<std::string, DlcChartSong> songs;
  for (const fs::path& source : GameContentSources(exe_dir)) {
    std::string package;
    std::set<std::string> music, originals;
    for (const std::string& file : RootNames(source, &package)) {
      if (std::string s = ChartOf(file); !s.empty()) charts.insert(std::move(s));
      if (std::string s = MusicOf(file); !s.empty()) music.insert(std::move(s));
      if (std::string s = OriginalOf(file); !s.empty()) originals.insert(std::move(s));
    }
    for (const std::string& s : originals) {
      if (!music.count(s) || songs.count(s)) continue;
      const bool hendrix = std::find(std::begin(kHendrix), std::end(kHendrix), s) != std::end(kHendrix);
      songs[s] = {s, source, package, hendrix};
    }
  }
  // Ours: out where an official one is; an old one is made again.
  const fs::path folder = ChartsFolder(exe_dir);
  std::map<std::string, int> ours = ReadList(folder);
  std::error_code ec;
  for (auto it = ours.begin(); it != ours.end();) {
    if (charts.count(it->first) && (fs::remove(folder / ChartFile(it->first), ec) || !ec)) {
      out.dropped.push_back(it->first);
      it = ours.erase(it);
      continue;
    }
    if (it->second >= kDlcChartsVersion && fs::exists(folder / ChartFile(it->first), ec)) out.made.push_back(it->first);
    ++it;
  }
  if (!out.dropped.empty()) WriteFolder(folder, ours);
  for (auto& [name, song] : songs) {
    if (charts.count(name) || std::find(out.made.begin(), out.made.end(), name) != out.made.end()) continue;
    out.missing.push_back(std::move(song));
  }
  std::sort(out.missing.begin(), out.missing.end(), [](const DlcChartSong& a, const DlcChartSong& b) {
    return std::atoi(a.name.c_str() + 3) < std::atoi(b.name.c_str() + 3);
  });
  // The charts the player has, turned off.
  if (!out.missing.empty()) {
    std::set<std::string> missing;
    for (const DlcChartSong& s : out.missing) missing.insert(s.name);
    auto look = [&](const fs::path& source, DlcChartsOff off) {
      std::set<std::string> has;
      for (const std::string& file : RootNames(source)) {
        if (std::string s = ChartOf(file); missing.count(s)) has.insert(std::move(s));
      }
      off.songs = int(has.size());
      if (off.songs) out.off.push_back(std::move(off));
    };
    for (const LibraryDlc& p : library.packages) {
      if (!p.on && p.copy_folder.empty()) look(p.path, {p.display_name, p.relative, {}, 0});
    }
    for (const auto& entry : fs::directory_iterator(DisabledDlcFolder(exe_dir), ec)) {
      std::error_code dir_ec;
      if (!entry.is_directory(dir_ec)) continue;
      const std::string name = U8(entry.path().filename());
      look(entry.path(), {name, {}, name, 0});
    }
  }
  out.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
  return out;
}

DlcChartsResult MakeDlcCharts(const fs::path& exe_dir, const fs::path& game_data, const std::vector<DlcChartSong>& songs,
                              const std::function<void(int)>& progress, const std::atomic<bool>* cancel) {
  const auto started = std::chrono::steady_clock::now();
  DlcChartsResult out;
  auto stopped = [&] { return cancel && cancel->load(); };
  try {
    // Each source once: its songs' charts and their section names (a song's own package first, then the others').
    std::map<fs::path, std::vector<const DlcChartSong*>> by_source;
    for (const DlcChartSong& s : songs) by_source[s.source].push_back(&s);
    std::unordered_map<uint32_t, std::string> names_of;
    for (const DlcChartSong& s : songs) names_of[gh::Key("songs\\" + s.name + ".mid_text.qs")] = s.name;
    struct Work {
      WtSong song;
      Bytes pak;
    };
    std::map<std::string, Work> work;
    std::map<std::string, std::array<Bytes, 5>> elsewhere;
    const uint32_t kQs = gh::Key(".qs");
    for (const auto& [source, here] : by_source) {
      if (stopped()) break;
      std::vector<RootFile> files;
      ReadRootFiles(
          source,
          [&](const std::string& n) {
            const std::string song = OriginalOf(n);
            return SectionNamesOf(n) >= 0 ||
                   std::any_of(here.begin(), here.end(), [&](const DlcChartSong* s) { return s->name == song; });
          },
          kMaxPakBytes, files);
      for (const DlcChartSong* s : here) {
        Work& w = work[s->name];
        w.song.key = w.song.name = s->name;
        w.song.official = Songs().at(s->name);
        for (RootFile& f : files) {
          if (OriginalOf(f.name) == s->name) w.pak = std::move(f.data);
        }
      }
      for (const RootFile& f : files) {
        const int language = SectionNamesOf(f.name);
        if (language < 0) continue;
        try {
          for (ghqb::Entry& e : ghqb::ReadPak(gh::Inflate(f.data))) {
            const auto name = e.kind == kQs ? names_of.find(e.full) : names_of.end();
            if (name == names_of.end()) continue;
            const bool own = std::any_of(here.begin(), here.end(), [&](const DlcChartSong* s) { return s->name == name->second; });
            Bytes& to = own ? work[name->second].song.section_names[size_t(language)]
                            : elsewhere[name->second][size_t(language)];
            if (to.empty()) to = std::move(e.data);
          }
        } catch (const std::exception&) {
          // A text pak of another kind: the converter finds the names among the game's.
        }
      }
    }
    for (auto& [name, w] : work) {
      const auto it = elsewhere.find(name);
      if (it == elsewhere.end()) continue;
      for (size_t l = 0; l < 5; ++l) {
        if (w.song.section_names[l].empty()) w.song.section_names[l] = std::move(it->second[l]);
      }
    }

    const fs::path folder = ChartsFolder(exe_dir);
    std::map<std::string, int> list = ReadList(folder);
    if (!stopped()) {
      const WtSongConverter converter(game_data / "data");
      fs::create_directories(folder);
      std::vector<Work*> queue;
      for (auto& [name, w] : work) queue.push_back(&w);
      std::atomic<size_t> next{0};
      std::atomic<int> done{0};
      std::mutex mutex;
      auto run = [&] {
        for (size_t i; !stopped() && (i = next++) < queue.size();) {
          Work& w = *queue[i];
          const std::string& name = w.song.name;
          std::string why;
          size_t bytes = 0;
          try {
            if (w.pak.empty()) throw std::runtime_error("its package's chart not read");
            const WtSongPak made = converter.Convert(w.pak, w.song);
            bytes = made.pak.size();
            // Written aside and then put in place: a chart is there whole or not at all.
            const fs::path file = folder / ChartFile(name), part = folder / (ChartFile(name) + ".part");
            WriteFile(part, made.pak.data(), made.pak.size());
            fs::rename(part, file);
          } catch (const std::exception& e) {
            why = e.what();
          }
          Bytes().swap(w.pak);
          {
            std::lock_guard lock(mutex);
            if (why.empty()) {
              out.made.push_back(name);
              out.bytes += bytes;
              list[name] = kDlcChartsVersion;
            } else {
              out.failed.push_back(name + ": " + why);
            }
          }
          if (progress) progress(++done);
        }
      };
      // Half the PC's threads: the launcher goes on.
      const size_t threads = std::min<size_t>(std::clamp<size_t>(std::thread::hardware_concurrency() / 2, 1, 6), queue.size());
      std::vector<std::future<void>> workers;
      for (size_t t = 0; t < threads; ++t) workers.push_back(std::async(std::launch::async, run));
      for (auto& w : workers) w.get();
      std::error_code ec;
      for (const Work* w : queue) fs::remove(folder / (ChartFile(w->song.name) + ".part"), ec);
      WriteFolder(folder, list);
    }
  } catch (const std::exception& e) {
    out.error = e.what();
  }
  out.cancelled = stopped();
  std::sort(out.made.begin(), out.made.end());
  std::sort(out.failed.begin(), out.failed.end());
  out.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
  return out;
}

bool RemoveDlcCharts(const fs::path& exe_dir) {
  std::error_code ec;
  fs::remove_all(ChartsFolder(exe_dir), ec);
  return !ec;
}

}  // namespace launcher
