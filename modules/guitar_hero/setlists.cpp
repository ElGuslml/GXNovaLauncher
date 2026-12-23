// The Setlist Manager's lists: see setlists.h.

#include "setlists.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

#include "gh_formats.h"
#include "gh_qb_files.h"
#include "qb_script.h"

namespace launcher {

namespace {

namespace fs = std::filesystem;

constexpr uint8_t kArray = 0x0C, kStruct = 0x0A, kName = 0x0D, kString = 0x03;
constexpr size_t kMaxIndexBytes = size_t(16) << 20;  // a package's index file read at most this much

std::string U8(const fs::path& p) {
  const std::u8string s = p.u8string();
  return std::string(s.begin(), s.end());
}

std::string Lower(std::string s) {
  for (char& c : s) c = char(std::tolower(uint8_t(c)));
  return s;
}

bool Hex(std::string s, uint32_t& out) {
  while (!s.empty() && std::isspace(uint8_t(s.back()))) s.pop_back();
  if (s.starts_with("0x") || s.starts_with("0X")) s.erase(0, 2);
  if (s.empty() || s.size() > 8) return false;
  char* end = nullptr;
  out = uint32_t(std::strtoul(s.c_str(), &end, 16));
  return end && !*end;
}

// A file's lines cut at their tabs; the comments left out.
std::vector<std::vector<std::string>> ReadTabs(const fs::path& path) {
  std::vector<std::vector<std::string>> out;
  std::ifstream in(path, std::ios::binary);
  std::string line;
  while (std::getline(in, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty() || line[0] == '#') continue;
    std::vector<std::string>& fields = out.emplace_back();
    for (size_t a = 0; a <= line.size();) {
      const size_t b = std::min(line.find('\t', a), line.size());
      fields.push_back(line.substr(a, b - a));
      a = b + 1;
    }
  }
  return out;
}

// Written whole beside the file, then in its place.
bool Replace(const fs::path& path, const std::string& text) {
  fs::path fresh = path;
  fresh += ".new";
  std::error_code ec;
  {
    std::ofstream out(fresh, std::ios::binary | std::ios::trunc);
    out.write(text.data(), std::streamsize(text.size()));
    out.close();
    if (!out) {
      fs::remove(fresh, ec);
      return false;
    }
  }
  fs::rename(fresh, path, ec);
  if (!ec) return true;
  fs::remove(fresh, ec);
  return false;
}

// cdl<N>_text.pak.xen, which has the song lists.
bool IsTextIndex(std::string_view name) {
  constexpr std::string_view kEnd = "_text.pak.xen";
  if (!name.starts_with("cdl") || !name.ends_with(kEnd) || name.size() == 3 + kEnd.size()) return false;
  name = name.substr(3, name.size() - 3 - kEnd.size());
  return std::all_of(name.begin(), name.end(), [](char c) { return std::isdigit(uint8_t(c)); });
}

}  // namespace

std::span<const SetlistPreset> SetlistPresets() {
  static constexpr SetlistPreset kPresets[] = {
      {0x4156FFFEu, "Guitar Hero", nullptr},
      {0x415607E7u, "Guitar Hero II", nullptr},
      {0x4156FFFDu, "Guitar Hero Encore: Rocks the 80s", nullptr},
      {0x415607F7u, "Guitar Hero III: Legends of Rock", nullptr},
      {0x41560819u, "Guitar Hero: Aerosmith", nullptr},
      {0x4156081Au, "Guitar Hero World Tour", "icon_ghwt"},
      {0x4156FFF5u, "Guitar Hero: Metallica", "icon_ghm"},
      {0x4156FFF4u, "Guitar Hero Smash Hits", "icon_ghsh"},
      {0x41560840u, "Guitar Hero 5", "icon_gh5"},
      {0x4156FFF6u, "Guitar Hero: Van Halen", "icon_ghvh"},
      {0x4156FFFCu, "Guitar Hero 6 Prototype", nullptr},
      {0x41560883u, "Guitar Hero: Warriors of Rock", "icon_gh6"},
      {0x4156FFFAu, "Guitar Hero: On Tour", nullptr},
      {0x4156FFF9u, "Guitar Hero On Tour: Decades", nullptr},
      {0x4156FFF8u, "Guitar Hero On Tour: Modern Hits", nullptr},
      {0x4156FFF7u, "Band Hero", "icon_bh"},
      {0x4156FFFBu, "Band Hero 2", "icon_bh"},
      {0x4156FFF3u, "DJ Hero", nullptr},
      {0x4156FFF2u, "DJ Hero 2", nullptr},
      {0x4156FFFFu, "Customs", nullptr},
  };
  return kPresets;
}

std::vector<uint32_t> Setlists::Used() const {
  std::unordered_set<uint32_t> with_songs;
  for (const auto& [song, crc] : songs) with_songs.insert(crc);
  std::vector<uint32_t> out;
  for (const SetlistPreset& p : SetlistPresets()) {
    if (with_songs.erase(p.crc)) out.push_back(p.crc);
  }
  for (const auto& [crc, source] : sources) {
    if (with_songs.erase(crc)) out.push_back(crc);
  }
  return out;
}

void Setlists::Assign(std::span<const uint32_t> keys, const SetlistPreset& preset) {
  if (keys.empty()) return;
  sources[preset.crc] = {preset.name, preset.icon ? gh::Key(preset.icon) : 0};
  for (uint32_t key : keys) songs[key] = preset.crc;
  DropEmpty();
}

void Setlists::PutBack(std::span<const uint32_t> keys) {
  for (uint32_t key : keys) songs.erase(key);
  DropEmpty();
}

void Setlists::DropEmpty() {
  const std::vector<uint32_t> used = Used();
  std::erase_if(sources, [&](const auto& s) { return std::find(used.begin(), used.end(), s.first) == used.end(); });
}

void Setlists::Remove(uint32_t crc) {
  sources.erase(crc);
  std::erase_if(songs, [crc](const auto& s) { return s.second == crc; });
}

std::string SetlistListName(uint32_t crc) {
  char name[48];
  std::snprintf(name, sizeof name, "custom_src_%08x_songlist", crc);
  return name;
}
std::string SetlistPropsName(uint32_t crc) {
  char name[48];
  std::snprintf(name, sizeof name, "custom_src_%08x_props", crc);
  return name;
}

fs::path SetlistsFolder(const fs::path& exe_dir) { return DlcFolder(exe_dir).parent_path() / "custom-sources"; }
fs::path SetlistSourcesFile(const fs::path& exe_dir) { return SetlistsFolder(exe_dir) / "custom_sources.txt"; }
fs::path SetlistSongsFile(const fs::path& exe_dir) { return SetlistsFolder(exe_dir) / "custom_source_songs.txt"; }

Setlists LoadSetlists(const fs::path& exe_dir) {
  Setlists out;
  for (const std::vector<std::string>& f : ReadTabs(SetlistSourcesFile(exe_dir))) {
    uint32_t crc = 0, icon = 0;
    if (f.size() < 5 || !Hex(f[0], crc) || !crc || f[4].empty()) continue;
    Hex(f[3], icon);
    out.sources[crc] = {f[4], icon};
  }
  // A song of a source the first file does not name has no heading to go under: left where it was.
  for (const std::vector<std::string>& f : ReadTabs(SetlistSongsFile(exe_dir))) {
    uint32_t crc = 0, song = 0;
    if (f.size() < 2 || !Hex(f[0], crc) || !Hex(f[1], song) || !song || !out.sources.count(crc)) continue;
    out.songs[song] = crc;
  }
  return out;
}

bool SaveSetlists(const fs::path& exe_dir, const Setlists& lists, std::string* error) {
  const fs::path folder = SetlistsFolder(exe_dir);
  std::error_code ec;
  fs::create_directories(folder, ec);
  char line[160];
  std::string sources = "# The song list's sources the player made (the launcher's DLC > Setlist Manager): crc, list, props, icon, name.\n";
  for (uint32_t crc : lists.Used()) {
    const auto it = lists.sources.find(crc);
    if (it == lists.sources.end()) continue;
    std::snprintf(line, sizeof line, "%08X\t%s\t%s\t%08X\t", crc, SetlistListName(crc).c_str(), SetlistPropsName(crc).c_str(),
                  it->second.icon);
    sources += line + it->second.name + "\n";
  }
  std::string songs = "# The songs of each source of custom_sources.txt: the source's crc, the song's key.\n";
  for (const auto& [song, crc] : lists.songs) {
    std::snprintf(line, sizeof line, "%08X\t%08X\n", crc, song);
    songs += line;
  }
  // The songs last: with only the first file written, a source without songs is not shown.
  for (const auto& [path, text] : {std::pair{SetlistSourcesFile(exe_dir), &sources}, std::pair{SetlistSongsFile(exe_dir), &songs}}) {
    if (Replace(path, *text)) continue;
    if (error) *error = "not written: " + U8(path);
    return false;
  }
  return true;
}

SetlistSurvey SurveySetlists(const fs::path& exe_dir, const DlcLibrary& library) {
  const auto started = std::chrono::steady_clock::now();
  SetlistSurvey out;
  // The library's packages by where the game reads them: the package, or the copy extracted by an earlier launcher.
  std::map<fs::path, const LibraryDlc*> known;
  for (const LibraryDlc& p : library.packages) {
    known[p.copy_folder.empty() ? p.path
                                : DlcFolder(exe_dir) / fs::path(std::u8string(p.copy_folder.begin(), p.copy_folder.end()))] = &p;
  }
  struct Content {
    SetlistPackage package;
    std::vector<std::string> music;  // the names of the songs whose music it has
  };
  std::vector<Content> contents;
  std::unordered_set<uint32_t> movable;
  std::unordered_map<std::string, std::vector<uint32_t>> keys_of;  // a song's name: its keys in the props
  const uint32_t from = gh::Key(kSetlistsFrom), from_props = gh::Key(kSetlistsFromProps), name_key = gh::Key("name");
  for (const fs::path& source : GameContentSources(exe_dir)) {
    Content c;
    std::vector<RootFile> files;
    const bool ok = ReadRootFiles(
        source,
        [&c](const std::string& n) {
          constexpr std::string_view kMusic = "_1.fsb.xen";
          if (n.size() > 1 + kMusic.size() && n[0] == 'a' && n.ends_with(kMusic)) {
            c.music.push_back(n.substr(1, n.size() - 1 - kMusic.size()));
          }
          return IsTextIndex(n);
        },
        kMaxIndexBytes, files, &c.package.name);
    if (!ok) continue;
    ++out.read;
    for (const RootFile& f : files) {
      // One broken index leaves the others.
      try {
        const std::vector<uint8_t> pak = gh::Inflate(f.data);
        for (const ghqb::Entry& e : ghqb::ReadPak(pak, false)) {
          if (e.kind != gh::Key(".qb") || e.data.size() < 0x28) continue;
          for (const ghqb::OutItem& it : ghqb::ReadQbItems(e.data, gh::BE32(e.data, 0x24))) {
            if (!it.value) continue;
            if (it.key == from && it.type == kArray && it.value->array_type == kName) {
              for (const auto& song : it.value->elems) {
                if (song) movable.insert(song->word);
              }
            } else if (it.key == from_props && it.type == kStruct) {
              for (const qb::Comp& song : it.value->comps) {
                if (song.type != kStruct || !song.v) continue;
                for (const qb::Comp& field : song.v->comps) {
                  if (field.name != name_key || field.type != kString || !field.v) continue;
                  std::vector<uint32_t>& keys = keys_of[Lower(std::string(field.v->str.begin(), field.v->str.end()))];
                  if (std::find(keys.begin(), keys.end(), song.name) == keys.end()) keys.push_back(song.name);
                }
              }
            }
          }
        }
      } catch (const std::exception&) {
      }
    }
    if (const auto it = known.find(source); it != known.end()) {
      c.package.path = it->second->relative;
      c.package.name = it->second->display_name;
    } else {
      c.package.path = U8(source.filename());
      c.package.installed = true;
    }
    if (!c.music.empty()) contents.push_back(std::move(c));
  }
  std::unordered_set<uint32_t> seen;
  for (Content& c : contents) {
    for (const std::string& name : c.music) {
      const auto it = keys_of.find(name);
      if (it == keys_of.end()) continue;
      for (uint32_t key : it->second) {
        if (movable.count(key)) c.package.songs.push_back(key);
      }
    }
    if (c.package.songs.empty()) continue;
    seen.insert(c.package.songs.begin(), c.package.songs.end());
    out.packages.push_back(std::move(c.package));
  }
  out.songs = int(seen.size());
  out.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
  return out;
}

}  // namespace launcher
