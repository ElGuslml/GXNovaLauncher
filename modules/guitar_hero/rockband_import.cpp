// rockband_import.h.

#include "rockband_import.h"

#include "platform.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <set>
#include <stdexcept>
#include <string_view>
#include <unordered_map>

namespace launcher {
namespace {

namespace fs = std::filesystem;
using Bytes = std::vector<uint8_t>;

uint32_t U32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }

std::string Lower(std::string s) {
  for (char& c : s) c = char(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

// --- the package (STFS; Free60's layout, as dlc.cpp's) -------------------------------------------------------------------

class Package {
 public:
  static constexpr uint32_t kBlock = 0x1000;
  static constexpr uint32_t kEnd = 0xFFFFFF;

  struct Entry {
    std::string path;  // in lower case, '/' between its folders
    RockBandFile file;
  };

  // False: not an STFS package.
  bool Open(const fs::path& path) {
    in_.open(path, std::ios::binary);
    std::array<uint8_t, 0x971A> h{};
    if (!in_.read(reinterpret_cast<char*>(h.data()), 4)) return false;
    if (std::memcmp(h.data(), "LIVE", 4) && std::memcmp(h.data(), "PIRS", 4) && std::memcmp(h.data(), "CON ", 4)) return false;
    if (!in_.read(reinterpret_cast<char*>(h.data()) + 4, std::streamsize(h.size() - 4))) return false;
    if (U32(&h[0x3A9]) != 0) return false;  // SVOD
    std::error_code ec;
    size_ = fs::file_size(path, ec);
    base_ = (uint64_t(U32(&h[0x340])) + kBlock - 1) & ~uint64_t(kBlock - 1);
    const uint8_t* volume = &h[0x379];
    read_only_ = volume[2] & 1;
    root_second_ = volume[2] & 2;
    tables_ = read_only_ ? 1 : 2;
    total_ = U32(volume + 0x1C);
    uint32_t block = uint32_t(volume[5] | volume[6] << 8 | volume[7] << 16);
    const uint32_t count = std::min<uint32_t>(uint32_t(volume[3] | volume[4] << 8), 1024);
    struct Raw {
      std::string name;
      uint16_t parent;
      bool folder;
      RockBandFile file;
    };
    std::vector<Raw> raw;
    for (uint32_t n = 0; n < count && block != kEnd; ++n) {
      std::array<uint8_t, kBlock> b{};
      if (!Read(BlockOffset(block), b.data(), b.size())) break;
      for (size_t i = 0; i < 64; ++i) {
        const uint8_t* e = &b[i * 64];
        if (!e[0]) break;
        Raw r;
        r.name = Lower(std::string(reinterpret_cast<const char*>(e), std::min<size_t>(e[40] & 0x3F, 40)));
        r.parent = uint16_t(e[50] << 8 | e[51]);
        r.folder = e[40] & 0x80;
        r.file = {uint32_t(e[47] | e[48] << 8 | e[49] << 16), U32(e + 52), (e[40] & 0x40) != 0, {}};
        raw.push_back(std::move(r));
      }
      block = Next(block);
    }
    for (const Raw& r : raw) {
      if (r.folder) continue;
      Entry e;
      e.path = r.name;
      e.file = r.file;
      uint16_t parent = r.parent;
      for (int depth = 0; parent < raw.size() && depth < 16; ++depth) {
        e.path = raw[parent].name + "/" + e.path;
        parent = raw[parent].parent;
      }
      entries.push_back(std::move(e));
    }
    return true;
  }

  // A file's bytes, at most `max`.
  Bytes ReadFile(const RockBandFile& f, size_t max) {
    Bytes out;
    for (const FilePart& p : Parts(f, max)) {
      const size_t at = out.size();
      out.resize(at + size_t(p.size));
      if (!Read(p.offset, out.data() + at, size_t(p.size))) throw std::runtime_error("the package is cut short");
    }
    return out;
  }

  // Where a file's bytes are in the package, the first `max` of them. Throws when its blocks do not hold it whole.
  std::vector<FilePart> Parts(const RockBandFile& f, uint64_t max = ~0ull) {
    std::vector<FilePart> out;
    uint64_t left = std::min<uint64_t>(f.size, max);
    if (left > size_) throw std::runtime_error("the package is damaged");
    uint32_t block = f.block;
    while (left) {
      if (block == kEnd) throw std::runtime_error("the package is damaged");
      const uint64_t offset = BlockOffset(block), n = std::min<uint64_t>(left, kBlock);
      if (offset + n > size_) throw std::runtime_error("the package is cut short");
      if (!out.empty() && out.back().offset + out.back().size == offset) {
        out.back().size += n;
      } else {
        out.push_back({offset, n});
      }
      left -= n;
      block = f.contiguous ? block + 1 : Next(block);
    }
    return out;
  }

  const Entry* Find(std::string_view path) const {
    for (const Entry& e : entries) {
      if (e.path == path) return &e;
    }
    return nullptr;
  }

  std::vector<Entry> entries;

 private:
  bool Read(uint64_t offset, void* out, size_t n) {
    in_.clear();
    in_.seekg(std::streamoff(offset));
    return bool(in_.read(static_cast<char*>(out), std::streamsize(n)));
  }

  uint64_t BlockOffset(uint64_t block) const {
    uint64_t span = 170, physical = block;
    for (int level = 0; level < 3; ++level) {
      physical += ((block + span) / span) * tables_;
      if (block < span) break;
      span *= 170;
    }
    return base_ + (physical << 12);
  }

  // The hash table of `level` that covers `block`, as a block of the file.
  uint64_t TableBlock(uint32_t block, int level) const {
    const uint64_t step0 = 170 + tables_, step1 = 28900 + 171 * tables_;
    if (level == 0) {
      if (block < 170) return 0;
      uint64_t t = (block / 170) * step0 + (block / 28900 + 1) * tables_;
      return block < 28900 ? t : t + tables_;
    }
    if (level == 1) return block < 28900 ? step0 : (block / 28900) * step1 + tables_;
    return step1;
  }

  const Bytes& Table(uint64_t offset) {
    auto [it, fresh] = cache_.try_emplace(offset);
    if (fresh) {
      it->second.assign(kBlock, 0xFF);  // unreadable: every chain ends
      Read(offset, it->second.data(), kBlock);
    }
    return it->second;
  }

  // The block after `block` in its file, by the hash tables. A package that can be written keeps two copies of each
  // table, and the one above says which is in use.
  uint32_t Next(uint32_t block) {
    uint64_t second = 0;
    if (!read_only_) {
      second = root_second_ ? kBlock : 0;
      auto in_use = [&](int level, uint32_t record) {
        const Bytes& t = Table(base_ + (TableBlock(block, level) << 12) + second);
        second = U32(&t[record * 24 + 20]) & 0x40000000 ? kBlock : 0;
      };
      if (total_ > 28900) in_use(2, (block / 28900) % 170);
      if (total_ > 170) in_use(1, (block / 170) % 170);
    }
    const Bytes& t = Table(base_ + (TableBlock(block, 0) << 12) + second);
    return U32(&t[(block % 170) * 24 + 20]) & 0xFFFFFF;
  }

  std::ifstream in_;
  uint64_t size_ = 0, base_ = 0;
  bool read_only_ = true, root_second_ = false;
  uint32_t tables_ = 1, total_ = 0;
  std::unordered_map<uint64_t, Bytes> cache_;
};

// --- songs.dta ---------------------------------------------------------------------------------------------------------

// A list of words and lists: (name "White Wedding") (song (pans (-1.0 1.0))).
struct Node {
  std::string word;
  std::vector<Node> items;
  bool list = false;

  // The list that begins with `key` among this one's; null when there is none.
  const Node* Find(std::string_view key) const {
    for (const Node& n : items) {
      if (n.list && !n.items.empty() && !n.items[0].list && n.items[0].word == key) return &n;
    }
    return nullptr;
  }
  // Its word number `i`, or empty.
  std::string Word(size_t i) const { return i < items.size() && !items[i].list ? items[i].word : std::string(); }
  // The word of the list that begins with `key`.
  std::string Value(std::string_view key) const {
    const Node* n = Find(key);
    return n ? n->Word(1) : std::string();
  }
};

Node ParseDta(std::string_view s) {
  std::vector<Node> open(1);
  open[0].list = true;
  auto close = [&] {
    Node n = std::move(open.back());
    open.pop_back();
    open.back().items.push_back(std::move(n));
  };
  for (size_t i = 0; i < s.size();) {
    const char c = s[i];
    if (uint8_t(c) <= ' ') {
      ++i;
    } else if (c == ';') {
      while (i < s.size() && s[i] != '\n') ++i;
    } else if (c == '(' || c == '{' || c == '[') {
      if (open.size() > 64) throw std::runtime_error("songs.dta");
      open.emplace_back();
      open.back().list = true;
      ++i;
    } else if (c == ')' || c == '}' || c == ']') {
      if (open.size() > 1) close();
      ++i;
    } else {
      Node n;
      if (c == '"' || c == '\'') {
        const size_t end = std::min(s.find(c, i + 1), s.size());
        n.word = std::string(s.substr(i + 1, end - i - 1));
        i = std::min(end + 1, s.size());
      } else {
        size_t end = i;
        while (end < s.size() && uint8_t(s[end]) > ' ' && !std::strchr("(){}[];\"", s[end])) ++end;
        n.word = std::string(s.substr(i, std::max<size_t>(end - i, 1)));
        i += n.word.size();
      }
      open.back().items.push_back(std::move(n));
    }
  }
  while (open.size() > 1) close();
  return std::move(open[0]);
}

// Text as UTF-8: UTF-8 or Windows-1252; songs.dta's \q is a quote.
std::string TextOf(std::string s) {
  for (size_t at; (at = s.find("\\q")) != std::string::npos;) s.replace(at, 2, "\"");
  if (s.size() > 2 && s.front() == '"' && s.back() == '"') s = s.substr(1, s.size() - 2);
  if (s.empty() || MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s.data(), int(s.size()), nullptr, 0) > 0) return s;
  std::wstring w(s.size(), L'\0');
  w.resize(size_t(MultiByteToWideChar(1252, 0, s.data(), int(s.size()), w.data(), int(w.size()))));
  std::string out(w.size() * 3, '\0');
  out.resize(size_t(WideCharToMultiByte(CP_UTF8, 0, w.data(), int(w.size()), out.data(), int(out.size()), nullptr, nullptr)));
  return out;
}

// Every number of a list: its words from the second, or the list that is the second.
std::vector<float> Numbers(const Node* n) {
  std::vector<float> out;
  if (!n) return out;
  const std::vector<Node>& items = n->items.size() > 1 && n->items[1].list ? n->items[1].items : n->items;
  for (size_t i = &items == &n->items ? 1 : 0; i < items.size(); ++i) {
    if (!items[i].list) out.push_back(float(std::atof(items[i].word.c_str())));
  }
  return out;
}

// songs.dta's difficulty numbers as Clone Hero's, 0 to 6 (Rock Band's own steps); -1 for none.
int Tier(const Node* rank, const char* part, const std::array<int, 6>& steps) {
  const int n = rank ? std::atoi(rank->Value(part).c_str()) : 0;
  if (n <= 0) return -1;
  return int(std::upper_bound(steps.begin(), steps.end(), n) - steps.begin());
}

std::string GameName(const std::string& origin) {
  static const std::map<std::string, std::string> kNames{{"rb1", "Rock Band"},
                                                         {"rb1_dlc", "Rock Band"},
                                                         {"rb2", "Rock Band 2"},
                                                         {"rb2_dlc", "Rock Band 2"},
                                                         {"rb3", "Rock Band 3"},
                                                         {"rb3_dlc", "Rock Band 3"},
                                                         {"lego", "LEGO Rock Band"},
                                                         {"greenday", "Green Day: Rock Band"},
                                                         {"gdrb", "Green Day: Rock Band"},
                                                         {"beatles", "The Beatles: Rock Band"},
                                                         {"tbrb", "The Beatles: Rock Band"}};
  const auto it = kNames.find(origin);
  return it == kNames.end() ? "Rock Band" : it->second;
}

std::string GenreName(const std::string& genre) {
  static const std::map<std::string, std::string> kNames{{"", "Rock"},
                                                         {"classicrock", "Classic Rock"},
                                                         {"poprock", "Pop-Rock"},
                                                         {"indierock", "Indie Rock"},
                                                         {"numetal", "Nu-Metal"},
                                                         {"new_wave", "New Wave"},
                                                         {"southernrock", "Southern Rock"},
                                                         {"hiphoprap", "Hip-Hop/Rap"},
                                                         {"popdanceelectronic", "Pop/Dance/Electronic"},
                                                         {"rbsoulfunk", "R&B/Soul/Funk"},
                                                         {"reggaeska", "Reggae/Ska"},
                                                         {"prog", "Progressive Rock"},
                                                         {"urban", "Urban"}};
  const auto it = kNames.find(genre);
  std::string s = it == kNames.end() ? genre : it->second;
  if (!s.empty()) s[0] = char(std::toupper(static_cast<unsigned char>(s[0])));
  return s;
}

// Where the song's channels play.
void Mix(const Node& song, RockBandSong& out) {
  const std::vector<float> pans = Numbers(song.Find("pans")), vols = Numbers(song.Find("vols"));
  auto channel = [&](int c) {
    const float pan = size_t(c) < pans.size() ? std::clamp(pans[size_t(c)], -1.0f, 1.0f) : 0.0f;
    const float gain = std::pow(10.0f, (size_t(c) < vols.size() ? std::clamp(vols[size_t(c)], -60.0f, 12.0f) : 0.0f) / 20.0f);
    const float angle = (pan + 1.0f) * 0.25f * 3.14159265f;
    return RockBandChannel{c, gain * std::cos(angle), gain * std::sin(angle)};
  };
  std::set<int> used;
  auto play = [&](const std::string& stem, const std::vector<int>& channels) {
    for (int c : channels) {
      if (c < 0 || c >= 16 || !used.insert(c).second) continue;
      const RockBandChannel m = channel(c);
      out.mixes[stem].push_back(m);
      if (stem != "crowd") out.mixes["preview"].push_back(m);
    }
  };
  auto whole = [](const std::vector<float>& v) {
    std::vector<int> r;
    for (float f : v) r.push_back(int(f));
    return r;
  };
  std::map<std::string, std::vector<int>> tracks;
  if (const Node* t = song.Find("tracks")) {
    const Node& list = t->items.size() > 1 && t->items[1].list && !t->items[1].items.empty() && t->items[1].items[0].list
                           ? t->items[1]
                           : *t;
    for (const Node& n : list.items) {
      if (n.list && !n.items.empty()) tracks[n.items[0].word] = whole(Numbers(&n));
    }
  }
  play("guitar", tracks["guitar"]);
  play("bass", tracks["bass"]);
  play("vocals", tracks["vocals"]);
  // The drums' mixes by how many channels they have: the whole kit (2), kick and kit (3), kick, snare and kit (4: one
  // each and two; 5: the snare two; 6: two each).
  const std::vector<int>& d = tracks["drum"];
  size_t kick = 0, snare = 0;
  if (d.size() == 3) kick = 1;
  if (d.size() == 4 || d.size() == 5) kick = 1, snare = d.size() - 3;
  if (d.size() >= 6) kick = 2, snare = 2;
  play("drums_1", {d.begin(), d.begin() + std::ptrdiff_t(kick)});
  play("drums_2", {d.begin() + std::ptrdiff_t(kick), d.begin() + std::ptrdiff_t(kick + snare)});
  play(kick ? "drums_3" : "drums_1", {d.begin() + std::ptrdiff_t(kick + snare), d.end()});
  play("crowd", whole(Numbers(song.Find("crowd_channels"))));
  std::vector<int> rest;  // the keys among them
  for (size_t c = 0; c < std::min<size_t>(std::max(pans.size(), vols.size()), 16); ++c) rest.push_back(int(c));
  play("song", rest);
}

// A song's file by its path in the package ("songs/whitewedding/whitewedding.mid").
using Finder = std::function<std::optional<RockBandFile>(const std::string& path)>;

// `path`: the package, or the loose songs.dta.
std::optional<RockBandSong> SongOf(const Node& n, const Finder& file, const fs::path& path) {
  const Node* song = n.Find("song");
  if (!n.list || !song || n.Word(0).empty()) return std::nullopt;
  std::string name = Lower(song->Value("name"));
  if (name.empty()) return std::nullopt;
  std::replace(name.begin(), name.end(), '\\', '/');
  RockBandSong out;
  out.package = path;
  out.key = n.Word(0);
  for (char& c : out.key) {
    if (uint8_t(c) <= ' ' || uint8_t(c) >= 0x7F || std::strchr("\\/:*?\"<>|=", c)) c = '_';
  }
  out.notes = file(name + ".mid");
  if (std::string midi = Lower(song->Value("midi_file")); !out.notes && !midi.empty()) out.notes = file(midi);
  out.audio = file(name + ".mogg");
  if (!out.audio) out.audio = file(name + ".ogg");
  const size_t slash = name.rfind('/');
  if (slash != std::string::npos) {
    const std::string gen = name.substr(0, slash) + "/gen" + name.substr(slash);
    out.picture = file(gen + "_keep.png_xbox");
    out.face = file(gen + ".milo_xbox");
  }

  const std::string origin = Lower(n.Value("game_origin"));
  out.game = GameName(origin);
  out.singer = Lower(n.Value("vocal_gender"));
  if (out.singer != "male" && out.singer != "female") out.singer.clear();
  auto set = [&](const char* key, std::string value) {
    if (!value.empty()) out.ini[key] = std::move(value);
  };
  set("name", TextOf(n.Value("name")));
  std::string artist = TextOf(n.Value("artist"));
  if (artist.empty() && (origin == "beatles" || origin == "tbrb")) artist = "The Beatles";
  set("artist", artist);
  set("album", TextOf(n.Value("album_name")));
  std::string year = n.Value("year_released");
  // "1970-01-01" is the Beatles packages' date when theirs was not known.
  if (year.empty() && n.Value("date_released") != "1970-01-01") year = n.Value("date_released").substr(0, 4);
  if (year.empty()) year = n.Value("date_recorded").substr(0, 4);
  set("year", year);
  set("genre", GenreName(Lower(n.Value("genre"))));
  set("charter", out.game);
  set("preview_start_time", n.Value("preview"));
  const Node* rank = n.Find("rank");
  auto tier = [&](const char* key, const char* part, const std::array<int, 6>& steps) {
    if (const int t = Tier(rank, part, steps); t >= 0) set(key, std::to_string(t));
  };
  tier("diff_guitar", "guitar", {139, 176, 221, 267, 333, 409});
  tier("diff_bass", "bass", {135, 181, 228, 293, 364, 436});
  tier("diff_drums", "drum", {124, 151, 178, 242, 345, 448});
  tier("diff_vocals", "vocals", {132, 175, 218, 279, 353, 427});
  tier("diff_band", "band", {165, 215, 243, 267, 292, 345});
  // Its notes by Rock Band's rules: the HOPOs' distance (in ticks, 480 a beat), and 103 a solo, never star power.
  const std::string hopo = song->Value("hopo_threshold");
  set("hopo_frequency", std::atoi(hopo.c_str()) > 0 ? hopo : "170");
  set("multiplier_note", "116");
  Mix(*song, out);
  return out;
}

Bytes ReadLoose(const fs::path& path, size_t max) {
  std::error_code ec;
  const uintmax_t size = fs::file_size(path, ec);
  std::ifstream in(path, std::ios::binary);
  if (ec || !in) throw std::runtime_error("could not be opened");
  Bytes out(size_t(std::min<uintmax_t>(size, max)));
  in.read(reinterpret_cast<char*>(out.data()), std::streamsize(out.size()));
  out.resize(size_t(in.gcount()));
  return out;
}

bool IsLoose(const fs::path& path) { return Lower(path.filename().string()) == "songs.dta"; }

// A loose songs.dta's files: its paths start at the folder its own songs folder is in; a songs.dta put elsewhere, beside
// the songs' folders or beside the files themselves.
Finder LooseFinder(const fs::path& dta) {
  return [folder = dta.parent_path()](const std::string& at) -> std::optional<RockBandFile> {
    if (at.empty() || at[0] == '/' || at.find("..") != std::string::npos || at.find(':') != std::string::npos) return std::nullopt;
    const size_t first = at.find('/'), last = at.rfind('/');
    std::vector<fs::path> places{folder.parent_path() / at};
    if (first != std::string::npos) places.push_back(folder / at.substr(first + 1));
    if (last != std::string::npos) places.push_back(folder / at.substr(last + 1));
    for (const fs::path& p : places) {
      std::error_code ec;
      if (!fs::is_regular_file(p, ec)) continue;
      RockBandFile f;
      f.loose = p;
      f.loose.make_preferred();
      return f;
    }
    return std::nullopt;
  };
}

Finder PackageFinder(const Package& package) {
  return [&package](const std::string& at) -> std::optional<RockBandFile> {
    const Package::Entry* e = package.Find(at);
    return e ? std::optional<RockBandFile>(e->file) : std::nullopt;
  };
}

// A file of a song, at most `max` bytes.
Bytes ReadSongFile(const RockBandSong& song, const RockBandFile& file, size_t max) {
  if (!file.loose.empty()) return ReadLoose(file.loose, max);
  Package package;
  if (!package.Open(song.package)) throw std::runtime_error("the package could not be opened");
  return package.ReadFile(file, max);
}

// Every song of a package, or of a loose songs.dta, in its order.
template <typename F>
void EachSong(const fs::path& path, F&& each) {
  constexpr size_t kMaxDta = size_t(16) << 20;
  Package package;
  Finder finder;
  Bytes dta;
  if (IsLoose(path)) {
    dta = ReadLoose(path, kMaxDta);
    finder = LooseFinder(path);
  } else {
    if (!package.Open(path)) return;
    if (const Package::Entry* e = package.Find("songs/songs.dta")) dta = package.ReadFile(e->file, kMaxDta);
    finder = PackageFinder(package);
  }
  const Node root = ParseDta(std::string_view(reinterpret_cast<const char*>(dta.data()), dta.size()));
  std::set<std::string> keys;
  for (const Node& n : root.items) {
    std::optional<RockBandSong> s = SongOf(n, finder, path);
    if (s && keys.insert(Lower(s->key)).second) each(std::move(*s));
  }
}

}  // namespace

std::vector<RockBandSong> ReadRockBandPackage(const fs::path& path) {
  std::vector<RockBandSong> out;
  try {
    EachSong(path, [&](RockBandSong s) {
      // A loose songs.dta may list songs whose files are not there.
      if (IsLoose(path) && !s.notes && !s.audio) return;
      out.push_back(std::move(s));
    });
  } catch (const std::exception&) {
    out.clear();
  }
  return out;
}

Bytes ReadRockBandNotes(const RockBandSong& song) {
  if (!song.notes) throw std::runtime_error("no .mid with the song");
  return ReadSongFile(song, *song.notes, size_t(64) << 20);
}

Bytes ReadRockBandFace(const RockBandSong& song) {
  try {
    if (song.face) return ReadSongFile(song, *song.face, size_t(16) << 20);
  } catch (const std::exception&) {
  }
  return {};
}

RockBandAudio FindRockBandAudio(const RockBandSong& song) {
  if (!song.audio) throw std::runtime_error("no .mogg with the song");
  const Bytes head = ReadSongFile(song, *song.audio, 8);
  if (head.size() < 8) throw std::runtime_error("its .mogg is empty");
  auto little = [&](size_t at) { return uint32_t(head[at] | head[at + 1] << 8 | head[at + 2] << 16) | uint32_t(head[at + 3]) << 24; };
  RockBandAudio out;
  uint64_t skip = 0;
  if (std::memcmp(head.data(), "OggS", 4) != 0) {  // an Ogg Vorbis with nothing before it
    if (little(0) != 10) {                         // 10: the Ogg Vorbis as it is
      out.encrypted = true;
      return out;
    }
    skip = little(4);
  }
  uint64_t size = song.audio->size;
  if (!song.audio->loose.empty()) {
    out.file = song.audio->loose;
    size = fs::file_size(out.file);
    out.parts.push_back({0, size});
  } else {
    out.file = song.package;
    Package package;
    if (!package.Open(song.package)) throw std::runtime_error("the package could not be opened");
    out.parts = package.Parts(*song.audio);
  }
  if (skip >= size) throw std::runtime_error("its .mogg is damaged");
  while (skip >= out.parts.front().size) {
    skip -= out.parts.front().size;
    out.parts.erase(out.parts.begin());
  }
  out.parts.front().offset += skip;
  out.parts.front().size -= skip;
  return out;
}

std::optional<Rgba> LoadRockBandPicture(const fs::path& path, const std::string& key) {
  try {
    std::optional<RockBandSong> song;
    EachSong(path, [&](RockBandSong s) {
      if (s.key == key) song = std::move(s);
    });
    if (!song || !song->picture) return std::nullopt;
    const Bytes b = ReadSongFile(*song, *song->picture, size_t(4) << 20);
    // Harmonix's picture: 32 bytes (the kind at 2: 8 DXT1, 24 DXT5; the size, little-endian, at 7), then its blocks,
    // their 16-bit words byte-swapped.
    if (b.size() < 32) return std::nullopt;
    const bool dxt5 = b[2] == 24;
    if (!dxt5 && b[2] != 8) return std::nullopt;
    const int width = b[7] | b[8] << 8, height = b[9] | b[10] << 8;
    const size_t block = dxt5 ? 16 : 8;
    if (width <= 0 || height <= 0 || width > 1024 || height > 1024 || width % 4 || height % 4 ||
        b.size() < 32 + size_t(width / 4) * size_t(height / 4) * block) {
      return std::nullopt;
    }
    Rgba out;
    out.width = width;
    out.height = height;
    out.pixels.assign(size_t(width) * size_t(height) * 4, 255);
    const uint8_t* p = b.data() + 32;
    for (int y = 0; y < height; y += 4) {
      for (int x = 0; x < width; x += 4, p += block) {
        const uint8_t* q = p + (dxt5 ? 8 : 0);  // the alpha is not looked at
        auto word = [&](size_t i) { return uint32_t(q[i] << 8 | q[i + 1]); };
        const uint32_t c0 = word(0), c1 = word(2);
        // Its two-bit numbers, the first pixel's lowest.
        const uint32_t bits = word(4) | word(6) << 16;
        int colors[4][3];
        auto rgb = [](uint32_t c, int* to) {
          to[0] = int((c >> 11 & 31) * 255 / 31);
          to[1] = int((c >> 5 & 63) * 255 / 63);
          to[2] = int((c & 31) * 255 / 31);
        };
        rgb(c0, colors[0]);
        rgb(c1, colors[1]);
        for (int i = 0; i < 3; ++i) {
          const int a = colors[0][i], z = colors[1][i];
          colors[2][i] = dxt5 || c0 > c1 ? (2 * a + z) / 3 : (a + z) / 2;
          colors[3][i] = dxt5 || c0 > c1 ? (a + 2 * z) / 3 : 0;
        }
        for (int i = 0; i < 16; ++i) {
          uint8_t* to = &out.pixels[(size_t(y + i / 4) * size_t(width) + size_t(x + i % 4)) * 4];
          for (int k = 0; k < 3; ++k) to[k] = uint8_t(colors[bits >> (2 * i) & 3][k]);
        }
      }
    }
    return out;
  } catch (const std::exception&) {
    return std::nullopt;
  }
}

}  // namespace launcher
