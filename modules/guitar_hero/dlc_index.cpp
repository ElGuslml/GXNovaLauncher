// The content index of every package: see dlc_index.h.

#include "dlc_index.h"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstdio>
#include <fstream>
#include <memory>
#include <stdexcept>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

#include "dlc.h"
#include "game.h"
#include "gh_formats.h"
#include "gh_qb_files.h"
#include "qb_script.h"
#include "setlists.h"

namespace launcher {

namespace {

namespace fs = std::filesystem;
using Bytes = std::vector<uint8_t>;
using Span = std::span<const uint8_t>;
using ValuePtr = std::shared_ptr<qb::Value>;

// The text paks' languages, in the order the game's own write them, and the empty .qs files every gh6_dlc text pak
// carries (WoR's own and the community's), named 0179EAC5.
constexpr const char* kLangs[] = {".qs.en", ".qs.fr", ".qs.it", ".qs.de", ".qs.es"};
constexpr uint32_t kEmptyQs[] = {0x8B6E4D98, 0xB4424214, 0xDAB9FBEE, 0x05A7A551, 0xE8682141};
constexpr uint8_t kArray = 0x0C, kStruct = 0x0A, kName = 0x0D, kInt = 0x01, kString = 0x03, kLocalized = 0x1C,
                  kScript = 0x07;
constexpr size_t kMaxIndexBytes = size_t(16) << 20;  // a package's index file read at most this much

uint32_t K(std::string_view s) { return gh::Key(s); }

std::string U8(const fs::path& p) {
  const std::u8string s = p.u8string();
  return std::string(s.begin(), s.end());
}

// cdl<N>.pak.xen or cdl<N>_text.pak.xen (lower case): N, else -1.
long long IndexNumber(const std::string& name) {
  if (name.rfind("cdl", 0) != 0) return -1;
  size_t i = 3;
  long long n = 0;
  while (i < name.size() && std::isdigit(uint8_t(name[i]))) {
    n = n * 10 + (name[i] - '0');
    if (n > (1ll << 40)) return -1;
    ++i;
  }
  if (i == 3) return -1;
  const std::string_view rest = std::string_view(name).substr(i);
  return rest == ".pak.xen" || rest == "_text.pak.xen" ? n : -1;
}

struct Index {
  long long number = 0;
  std::string source;
  std::vector<Bytes> paks;  // inflated
};

// A .qs file's lines `xxxxxxxx "text"` (UTF-16LE, a BOM first).
void ReadQs(Span b, std::unordered_map<uint32_t, std::u16string>& out) {
  std::u16string all;
  all.reserve(b.size() / 2);
  for (size_t at = 0; at + 1 < b.size(); at += 2) all.push_back(char16_t(b[at] | b[at + 1] << 8));
  size_t start = !all.empty() && all[0] == 0xFEFF ? 1 : 0;
  while (start < all.size()) {
    size_t end = all.find(u'\n', start);
    if (end == std::u16string::npos) end = all.size();
    std::u16string line = all.substr(start, end - start);
    while (!line.empty() && line.back() == u'\r') line.pop_back();
    if (line.size() >= 11 && line[8] == u' ' && line[9] == u'"' && line.back() == u'"') {
      uint32_t k = 0;
      bool ok = true;
      for (int i = 0; i < 8; ++i) {
        const char16_t c = line[i];
        if (c >= u'0' && c <= u'9') {
          k = k << 4 | uint32_t(c - u'0');
        } else if ((c | 0x20) >= u'a' && (c | 0x20) <= u'f') {
          k = k << 4 | uint32_t((c | 0x20) - u'a' + 10);
        } else {
          ok = false;
        }
      }
      if (ok) out[k] = line.substr(10, line.size() - 11);
    }
    start = end + 1;
  }
}

// "﻿" + `%08x "%s"\n` lines + "\n\n", UTF-16LE (the games' own .qs files).
Bytes QsFile(const std::vector<std::pair<uint32_t, std::u16string>>& lines) {
  std::u16string t = u"﻿";
  for (const auto& [k, s] : lines) {
    char h[16];
    std::snprintf(h, sizeof h, "%08x", k);
    for (const char* p = h; *p; ++p) t.push_back(char16_t(*p));
    t += u" \"";
    t += s;
    t += u"\"\n";
  }
  t += u"\n\n";
  Bytes out;
  out.reserve(t.size() * 2);
  for (char16_t c : t) {
    out.push_back(uint8_t(c));
    out.push_back(uint8_t(c >> 8));
  }
  return out;
}

// A value as it is written: two values are the same when these bytes are.
Bytes Encoded(uint8_t type, const qb::Value& v) {
  Bytes o;
  const uint32_t word = qb::EncodeData(o, type, v);
  gh::AppendBE32(o, word);
  return o;
}

// The localized strings a value names (type 1C).
void UsedTexts(uint8_t type, const qb::Value& v, std::unordered_set<uint32_t>& used) {
  if (type == kLocalized) {
    used.insert(v.word);
  } else if (type == kStruct || v.ref) {
    for (const qb::Comp& c : v.comps) {
      if (c.v) UsedTexts(c.type, *c.v, used);
    }
  } else if (type == kArray) {
    for (const ValuePtr& e : v.elems) {
      if (e) UsedTexts(v.array_type, *e, used);
    }
  }
}

ValuePtr Word(uint32_t word) {
  auto v = std::make_shared<qb::Value>();
  v->word = word;
  return v;
}

ValuePtr NamesArray(uint8_t f3, const std::vector<uint32_t>& names) {
  auto v = std::make_shared<qb::Value>();
  v->array_type = kName;
  v->array_f3 = f3;
  for (uint32_t n : names) v->elems.push_back(Word(n));
  if (names.empty()) v->extra = 0;
  return v;
}

ghqb::Entry MakeEntry(uint32_t kind, uint32_t full, uint32_t name, Bytes data) {
  ghqb::Entry e;
  e.kind = kind;
  e.full = full;
  e.name = name;
  e.data = std::move(data);
  return e;
}

// What the folder was made of: the format, the disc's scripts and each source's index files (size, time).
std::string Fingerprint(const std::vector<fs::path>& sources, const fs::path& pab, const fs::path& exe_dir) {
  std::string out = "# The launcher's content index of every package: its sources.\n";
  out += "format 3\n";  // 2: songlist_sources.txt; 3: the player's sources
  auto stamp = [&out](const fs::path& p) {
    std::error_code ec;
    const uintmax_t size = fs::file_size(p, ec);
    const auto time = int64_t(fs::last_write_time(p, ec).time_since_epoch().count());
    out += U8(p) + "|" + std::to_string(size) + "|" + std::to_string(time) + "\n";
  };
  stamp(pab);
  if (game::kSetlistManager) {
    stamp(SetlistSourcesFile(exe_dir));
    stamp(SetlistSongsFile(exe_dir));
  }
  for (const fs::path& source : sources) {
    std::error_code ec;
    if (fs::is_directory(source, ec)) {
      std::vector<fs::path> files;
      for (const auto& entry : fs::directory_iterator(source, ec)) {
        std::string name = U8(entry.path().filename());
        std::transform(name.begin(), name.end(), name.begin(), [](char c) { return char(std::tolower(uint8_t(c))); });
        if (IndexNumber(name) >= 0) files.push_back(entry.path());
      }
      std::sort(files.begin(), files.end());
      for (const fs::path& f : files) stamp(f);
    } else {
      stamp(source);
    }
  }
  return out;
}

std::string ReadText(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  return std::string((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

Bytes ReadBytes(const fs::path& p) {
  std::ifstream in(p, std::ios::binary);
  if (!in) throw std::runtime_error("not found: " + U8(p));
  return Bytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
}

void WriteFile(const fs::path& p, Span data) {
  std::ofstream out(p, std::ios::binary | std::ios::trunc);
  out.write(reinterpret_cast<const char*>(data.data()), std::streamsize(data.size()));
  if (!out) throw std::runtime_error("not written: " + U8(p));
}

void RemoveFolder(const fs::path& folder) {
  std::error_code ec;
  fs::remove_all(folder, ec);
}

}  // namespace

DlcIndexResult BuildDlcIndex(const fs::path& exe_dir, const fs::path& game_data) {
  const auto started = std::chrono::steady_clock::now();
  DlcIndexResult result;
  const fs::path folder = DlcFolder(exe_dir) / kDlcIndexFolder;
  auto finish = [&](DlcIndexResult::State state, std::string summary) {
    result.state = state;
    result.summary = std::move(summary);
    result.seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - started).count();
    if (state != DlcIndexResult::State::kWritten && state != DlcIndexResult::State::kUnchanged) RemoveFolder(folder);
    return result;
  };
  try {
    const fs::path pak_dir = game_data / "data" / "compressed" / "PAK";
    const std::vector<fs::path> sources = GameContentSources(exe_dir);
    const std::string fingerprint = Fingerprint(sources, pak_dir / "qb.pab.xen", exe_dir);
    {
      std::error_code ec;
      const bool complete = fs::exists(folder / "sources.txt", ec) &&
                            fs::exists(folder / ("cdl" + std::to_string(kDlcIndexNumber) + "_text.pak.xen"), ec);
      if (complete && ReadText(folder / "sources.txt") == fingerprint) {
        return finish(DlcIndexResult::State::kUnchanged, "unchanged (the packages' indexes are the same)");
      }
    }

    // Every index of the sources, lowest number first: a later one wins.
    std::vector<Index> indexes;
    for (const fs::path& source : sources) {
      std::vector<RootFile> files;
      std::string name;
      if (!ReadRootFiles(
              source, [](const std::string& n) { return IndexNumber(n) >= 0; }, kMaxIndexBytes, files, &name)) {
        continue;
      }
      for (RootFile& f : files) {
        const long long number = IndexNumber(f.name);
        auto it = std::find_if(indexes.begin(), indexes.end(),
                               [&](const Index& x) { return x.number == number && x.source == name; });
        if (it == indexes.end()) {
          indexes.push_back({number, name, {}});
          it = indexes.end() - 1;
        }
        it->paks.push_back(gh::Inflate(f.data));
      }
    }
    std::sort(indexes.begin(), indexes.end(), [](const Index& a, const Index& b) {
      return a.number != b.number ? a.number < b.number : a.source < b.source;
    });
    result.indexes = int(indexes.size());
    for (const Index& ix : indexes) {
      if (ix.number >= kDlcIndexNumber) {
        result.notes.push_back("a package's index is numbered " + std::to_string(ix.number) + " (" + ix.source +
                               "), not below ours: the game may load it instead");
      }
    }
    // One index alone needs merging with nothing, but for the songs the player moved to other sources.
    const Setlists setlists = game::kSetlistManager ? LoadSetlists(exe_dir) : Setlists{};
    if (indexes.empty() || (indexes.size() < 2 && setlists.songs.empty())) {
      return finish(DlcIndexResult::State::kNone,
                    std::to_string(indexes.size()) + " package index: nothing to merge (the game loads it)");
    }

    // The disc's song lists: each source of gh_songlist names its list and its props.
    const ghqb::QbGlobals disc =
        ghqb::ReadQbPab(gh::Inflate(ReadBytes(pak_dir / "qb.pak.xen")), gh::Inflate(ReadBytes(pak_dir / "qb.pab.xen")));
    const uint32_t gh_songlist = K("gh_songlist");
    std::unordered_set<uint32_t> list_keys, props_keys;
    auto add_sources = [&](const qb::Value& sources_value) {
      for (const ValuePtr& s : sources_value.elems) {
        if (!s) continue;
        for (const qb::Comp& c : s->comps) {
          if (c.type != kName || !c.v) continue;
          if (c.name == K("list")) list_keys.insert(c.v->word);
          if (c.name == K("props")) props_keys.insert(c.v->word);
        }
      }
    };
    // A source's crc and the values of its we pass on (its name's text and its icon), by the source's crc.
    struct SourceLook {
      uint32_t desc = 0, icon = 0;
    };
    auto source_looks = [](const qb::Value& sources_value) {
      std::vector<std::pair<uint32_t, SourceLook>> out;
      for (const ValuePtr& s : sources_value.elems) {
        if (!s) continue;
        uint32_t crc = 0;
        SourceLook look;
        for (const qb::Comp& c : s->comps) {
          if (!c.v) continue;
          if (c.type == kName && c.name == K("crc")) crc = c.v->word;
          if (c.type == kLocalized && c.name == K("frontend_desc")) look.desc = c.v->word;
          if (c.type == kName && c.name == K("icon")) look.icon = c.v->word;
        }
        if (crc) out.emplace_back(crc, look);
      }
      return out;
    };
    std::unordered_map<uint32_t, SourceLook> disc_looks;
    if (const ValuePtr v = disc.FirstOfType(gh_songlist, kArray)) {
      add_sources(*v);
      for (const auto& [crc, look] : source_looks(*v)) disc_looks[crc] = look;
    }
    if (list_keys.empty()) {
      return finish(DlcIndexResult::State::kFailed, "the game's gh_songlist not found in " + U8(pak_dir));
    }

    struct List {
      uint8_t f3 = 0;
      std::vector<uint32_t> names;
      std::unordered_set<uint32_t> seen;
    };
    struct Props {
      std::vector<uint32_t> order;
      std::unordered_map<uint32_t, qb::Comp> songs;
    };
    std::vector<uint32_t> list_order, props_order, item_order, file_order;
    std::unordered_map<uint32_t, List> lists;
    std::unordered_map<uint32_t, Props> props;
    std::unordered_map<uint32_t, ghqb::OutItem> items;
    std::unordered_map<uint32_t, ghqb::Entry> files;
    std::unordered_map<uint32_t, std::u16string> texts[std::size(kLangs)];
    // What the packages' gh_songlist change of the disc's sources (the later index winning), as found.
    std::vector<uint32_t> look_order;
    std::unordered_map<uint32_t, SourceLook> looks;
    int new_sources = 0;
    const uint32_t kQb = gh::Key(".qb");
    uint32_t lang_kinds[std::size(kLangs)];
    for (size_t l = 0; l < std::size(kLangs); ++l) lang_kinds[l] = gh::Key(kLangs[l]);

    for (const Index& ix : indexes) {
      for (const Bytes& pak : ix.paks) {
        for (const ghqb::Entry& e : ghqb::ReadPak(pak, false)) {
          if (e.kind == ghqb::kLast) continue;
          const auto lang = std::find(std::begin(lang_kinds), std::end(lang_kinds), e.kind);
          if (lang != std::end(lang_kinds)) {
            ReadQs(e.data, texts[lang - std::begin(lang_kinds)]);
            continue;
          }
          if (e.kind != kQb) {
            if (!files.count(e.kind)) file_order.push_back(e.kind);
            files[e.kind] = e;
            continue;
          }
          if (e.data.size() < 0x28) continue;  // the empty QB file
          for (ghqb::OutItem& it : ghqb::ReadQbItems(e.data, gh::BE32(e.data, 0x24))) {
            // gh_songlist itself is left out (loading it would drop the sources the game adds at the start); a disc
            // source's name and icon it changes go to songlist_sources.txt (GHWoRRecomp's src/song_sources.cpp).
            if (it.key == gh_songlist) {
              if (it.type != kArray || !it.value) continue;
              for (const auto& [crc, look] : source_looks(*it.value)) {
                const auto d = disc_looks.find(crc);
                if (d == disc_looks.end()) {
                  ++new_sources;
                  continue;
                }
                SourceLook change;
                if (look.desc && look.desc != d->second.desc) change.desc = look.desc;
                if (look.icon && look.icon != d->second.icon) change.icon = look.icon;
                if (!change.desc && !change.icon) continue;
                if (!looks.count(crc)) look_order.push_back(crc);
                SourceLook& l = looks[crc];
                if (change.desc) l.desc = change.desc;
                if (change.icon) l.icon = change.icon;
              }
              continue;
            }
            if (it.type == kArray && it.value && it.value->array_type == kName && list_keys.count(it.key)) {
              auto [l, first] = lists.try_emplace(it.key);
              if (first) {
                list_order.push_back(it.key);
                l->second.f3 = it.value->array_f3;
                if (const ValuePtr base = disc.FirstOfType(it.key, kArray)) {
                  for (const ValuePtr& n : base->elems) {
                    if (n && l->second.seen.insert(n->word).second) l->second.names.push_back(n->word);
                  }
                }
              }
              for (const ValuePtr& n : it.value->elems) {
                if (n && l->second.seen.insert(n->word).second) l->second.names.push_back(n->word);
              }
              continue;
            }
            if (it.type == kStruct && it.value && props_keys.count(it.key)) {
              auto [p, first] = props.try_emplace(it.key);
              auto add = [&p = p->second](const qb::Comp& c) {
                if (!p.songs.count(c.name)) p.order.push_back(c.name);
                p.songs[c.name] = c;
              };
              if (first) {
                props_order.push_back(it.key);
                if (const ValuePtr base = disc.FirstOfType(it.key, kStruct)) {
                  for (const qb::Comp& c : base->comps) add(c);
                }
              }
              for (const qb::Comp& c : it.value->comps) add(c);
              continue;
            }
            if (!items.count(it.key)) item_order.push_back(it.key);
            items[it.key] = std::move(it);
          }
        }
      }
    }
    if (new_sources) {
      result.notes.push_back(std::to_string(new_sources) +
                             " song list source(s) of a package's gh_songlist not on the disc: left out");
    }

    // The songs the player moved (setlists.h): out of the downloaded songs' list and props, into their source's.
    struct Moved {
      uint32_t crc = 0;
      List list;
      Props props;
    };
    std::vector<Moved> moved;
    if (const auto l = lists.find(K(kSetlistsFrom)); l != lists.end() && !setlists.songs.empty()) {
      if (const auto q = props.find(K(kSetlistsFromProps)); q != props.end()) {
        for (uint32_t crc : setlists.Used()) {
          Moved m{.crc = crc};
          m.list.f3 = l->second.f3;
          for (uint32_t song : l->second.names) {
            const auto it = setlists.songs.find(song);
            const auto props_of = q->second.songs.find(song);
            if (it == setlists.songs.end() || it->second != crc || props_of == q->second.songs.end()) continue;
            m.list.names.push_back(song);
            m.props.order.push_back(song);
            m.props.songs[song] = props_of->second;
          }
          if (m.list.names.empty()) continue;
          std::erase_if(l->second.names, [&m](uint32_t song) { return m.props.songs.count(song) != 0; });
          std::erase_if(q->second.order, [&m](uint32_t song) { return m.props.songs.count(song) != 0; });
          moved.push_back(std::move(m));
        }
      }
    }

    // The items: a list or props that comes out as the disc's is not written.
    std::vector<ghqb::OutItem> out;
    int as_disc = 0;
    size_t songs = 0;
    for (uint32_t key : list_order) {
      const List& l = lists[key];
      ValuePtr v = NamesArray(l.f3, l.names);
      if (const ValuePtr base = disc.FirstOfType(key, kArray); base && Encoded(kArray, *base) == Encoded(kArray, *v)) {
        ++as_disc;
        continue;
      }
      out.push_back({key, kArray, v, {}});
    }
    for (uint32_t key : props_order) {
      const Props& p = props[key];
      auto v = std::make_shared<qb::Value>();
      for (uint32_t song : p.order) v->comps.push_back(p.songs.at(song));
      if (const ValuePtr base = disc.FirstOfType(key, kStruct); base && Encoded(kStruct, *base) == Encoded(kStruct, *v)) {
        ++as_disc;
        continue;
      }
      songs += v->comps.size();
      out.push_back({key, kStruct, v, {}});
    }
    size_t songs_moved = 0;
    for (const Moved& m : moved) {
      auto v = std::make_shared<qb::Value>();
      for (uint32_t song : m.props.order) v->comps.push_back(m.props.songs.at(song));
      songs += v->comps.size();
      songs_moved += v->comps.size();
      out.push_back({K(SetlistListName(m.crc)), kArray, NamesArray(m.list.f3, m.list.names), {}});
      out.push_back({K(SetlistPropsName(m.crc)), kStruct, v, {}});
    }
    for (uint32_t key : item_order) out.push_back(std::move(items[key]));
    std::unordered_set<uint32_t> used;
    for (const ghqb::OutItem& it : out) {
      if (it.type != kScript && it.value) UsedTexts(it.type, *it.value, used);
    }
    std::string sources_file =
        "# The song list's sources as the packages' gh_songlist name them: <crc> frontend_desc=<qs key> icon=<key>\n"
        "# (hex). Written by the launcher's content index; read by src/song_sources.cpp.\n";
    for (uint32_t crc : look_order) {
      const SourceLook& l = looks[crc];
      char line[96];
      std::snprintf(line, sizeof line, "%08x frontend_desc=%08x icon=%08x\n", crc, l.desc, l.icon);
      sources_file += line;
      if (l.desc) used.insert(l.desc);
    }
    if (!moved.empty()) {
      sources_file +=
          "# The player's own (the launcher's Setlist Manager): source <crc> list=<key> props=<key> icon=<key or 0> name=<text>\n";
      for (const Moved& m : moved) {
        const Setlists::Source& s = setlists.sources.at(m.crc);
        char line[96];
        std::snprintf(line, sizeof line, "source %08x list=%08x props=%08x icon=%08x name=", m.crc, K(SetlistListName(m.crc)),
                      K(SetlistPropsName(m.crc)), s.icon);
        sources_file += line + s.name + "\n";
      }
      result.notes.push_back(std::to_string(songs_moved) + " downloaded songs in " + std::to_string(moved.size()) +
                             " sources of the player's");
    }

    // The text pak, the index pak and the manifest.
    const std::string stem = "cdl" + std::to_string(kDlcIndexNumber);
    const uint32_t base = K(stem + "_text");
    std::vector<ghqb::Entry> text_entries;
    text_entries.push_back(MakeEntry(kQb, base, K("download_songlist"), ghqb::QbFile(base, out)));
    size_t text_lines = 0;
    for (size_t l = 0; l < std::size(kLangs); ++l) {
      std::vector<std::pair<uint32_t, std::u16string>> lines;
      for (const auto& [k, s] : texts[l]) {
        if (used.count(k)) lines.emplace_back(k, s);
      }
      std::sort(lines.begin(), lines.end());
      text_lines = std::max(text_lines, lines.size());
      text_entries.push_back(MakeEntry(lang_kinds[l], base + 1 + uint32_t(l), K("download_songlist"), QsFile(lines)));
    }
    for (size_t l = 0; l < std::size(kLangs); ++l) {
      text_entries.push_back(MakeEntry(lang_kinds[l], kEmptyQs[l], 0x0179EAC5, QsFile({})));
    }
    // One file of each other kind (the official packs' .stat, 105 KB each: the game loads the newest index's only).
    for (uint32_t kind : file_order) text_entries.push_back(files[kind]);
    const Bytes text_pak = ghqb::WritePak(text_entries);
    result.bytes = text_pak.size();

    Bytes empty_qb;
    for (uint32_t w : {0u, 0x1Cu, 0x1C000000u, 0u, 0u, 0u, 0u}) gh::AppendBE32(empty_qb, w);
    const Bytes index_pak = ghqb::WritePak({MakeEntry(kQb, 0xB1392214, 0x0179EAC5, empty_qb)});

    std::string key_name = kDlcIndexFolder;
    for (char& c : key_name) c = std::isalnum(uint8_t(c)) ? char(std::tolower(uint8_t(c))) : '_';
    const uint32_t package = K(key_name.substr(0, 42));
    char manifest_name[64];
    std::snprintf(manifest_name, sizeof manifest_name, "cmanifest_%x", package);
    const uint32_t manifest_key = K(std::string(manifest_name) + ".qb");
    auto manifest = std::make_shared<qb::Value>();
    {
      auto stem_value = std::make_shared<qb::Value>();
      stem_value->str.assign(stem.begin(), stem.end());
      auto songs_value = std::make_shared<qb::Value>();
      songs_value->array_type = kInt;
      songs_value->extra = 0;
      auto entry = std::make_shared<qb::Value>();
      entry->comps = {{kArray, K("package_name_checksums"), NamesArray(0, {package})},
                      {kName, K("format"), Word(K("gh6_dlc"))},
                      {kString, K("song_pak_stem"), stem_value},
                      {kArray, K("songs"), songs_value}};
      manifest->array_type = kStruct;
      manifest->elems = {entry};
    }
    const Bytes manifest_qb = ghqb::QbFile(manifest_key, {{0xE57C7C6D, kInt, Word(2), {}},
                                                         {0x53A97911, kInt, Word(0), {}},
                                                         {K("dlc_manifest"), kArray, manifest, {}}});
    const Bytes manifest_pak = ghqb::WritePak({MakeEntry(kQb, manifest_key, 0xB2A7DF81, manifest_qb)});

    char summary[256];
    std::snprintf(summary, sizeof summary,
                  "%d package indexes merged: %zu items (%zu songs' props), %d lists as the disc's left out, %zu texts "
                  "a language, the text pak %zu KB",
                  result.indexes, out.size(), songs, as_disc, text_lines, text_pak.size() >> 10);
    if (text_pak.size() + index_pak.size() > kDlcIndexMaxBytes) {
      return finish(DlcIndexResult::State::kTooLarge,
                    std::string(summary) + ": past the game's room for it (" + std::to_string(kDlcIndexMaxBytes >> 10) +
                        " KB), not written (the game loads the highest package's)");
    }
    RemoveFolder(folder);
    fs::create_directories(folder);
    WriteFile(folder / (stem + ".pak.xen"), index_pak);
    WriteFile(folder / (stem + "_text.pak.xen"), text_pak);
    WriteFile(folder / (std::string(manifest_name) + ".pak.xen"), manifest_pak);
    if (!look_order.empty() || !moved.empty()) {
      WriteFile(folder / "songlist_sources.txt",
                Span(reinterpret_cast<const uint8_t*>(sources_file.data()), sources_file.size()));
    }
    WriteFile(folder / "sources.txt", Span(reinterpret_cast<const uint8_t*>(fingerprint.data()), fingerprint.size()));
    return finish(DlcIndexResult::State::kWritten, summary);
  } catch (const std::exception& e) {
    return finish(DlcIndexResult::State::kFailed, std::string("not made: ") + e.what());
  }
}

}  // namespace launcher
