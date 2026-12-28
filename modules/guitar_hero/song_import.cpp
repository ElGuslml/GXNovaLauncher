// song_import.h. Follows our ghm_package.py and ghm_song.py, and build_mocap_test.py (with ghm_fixes.py, ska19a.py and
// fsb.py, gh5_song.py, build_package.py), step by step; each function names its Python twin.
// 118_ghm_songs/compare_song_packs.py compares the two folders file by file.

#include "song_import.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <future>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <thread>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "gh_formats.h"
#include "ska_v0.h"
#include "gh_models.h"
#include "gh_qb_files.h"
#include "qb_script.h"
#include "venue_wt.h"

#pragma clang fp contract(off)

namespace launcher {
namespace {

using Bytes = std::vector<uint8_t>;
using Span = std::span<const uint8_t>;
using ValuePtr = std::shared_ptr<qb::Value>;
using ghqb::Entry;
using ghqb::OutItem;
using ghqb::QbGlobals;
using ghqb::QbItem;

struct Failure : std::runtime_error {
  using std::runtime_error::runtime_error;
};

// --- the recipe (song_recipes.inc) ------------------------------------------------------------------------------------

struct GhmSong {
  const char* dlc;   // WoR's name (dlc351)
  const char* key;   // GH Metallica's song key (aceofspades)
  const char* stem;  // its disc files' stem (AceOfSpades)
};
struct KeyName {
  uint32_t key;
  const char* name;
};
#include "song_recipes.inc"
#include "song_recipes_ghvh.inc"
#include "song_recipes_ghsh.inc"
#include "song_recipes_gh5.inc"
#include "song_recipes_ghwt.inc"
#include "song_recipes_anims.inc"

// --- small helpers ----------------------------------------------------------------------------------------------------

// A name's key as the Python's qbasm.qbkey (lower case, '/' as '\'); a text's key from its Latin-1 bytes.
uint32_t K(std::string_view s) { return qb::Key(s); }

std::string Hex8(uint32_t v) {
  char s[16];
  std::snprintf(s, sizeof s, "%08X", v);
  return s;
}

uint32_t W(Span b, size_t at) {
  if (at > b.size() || b.size() - at < 4) throw Failure("a read past a file's end");
  return gh::BE32(b, at);
}
uint16_t H(Span b, size_t at) {
  if (at > b.size() || b.size() - at < 2) throw Failure("a read past a file's end");
  return gh::BE16(b, at);
}
float F(Span b, size_t at) {
  const uint32_t u = W(b, at);
  float f;
  std::memcpy(&f, &u, 4);
  return f;
}
void Put32(Bytes& b, size_t at, uint32_t v) {
  if (at > b.size() || b.size() - at < 4) throw Failure("a write past a file's end");
  gh::PutBE32(b, at, v);
}
void Put16(Bytes& b, size_t at, uint32_t v) {
  if (v > 0xFFFF) throw Failure("a 16-bit field out of range");
  if (at > b.size() || b.size() - at < 2) throw Failure("a write past a file's end");
  b[at] = uint8_t(v >> 8);
  b[at + 1] = uint8_t(v);
}
void A32(Bytes& b, uint32_t v) { gh::AppendBE32(b, v); }
void A16(Bytes& b, uint32_t v) {
  if (v > 0xFFFF) throw Failure("a 16-bit field out of range");
  b.push_back(uint8_t(v >> 8));
  b.push_back(uint8_t(v));
}
void A8(Bytes& b, uint32_t v) {
  if (v > 0xFF) throw Failure("an 8-bit field out of range");
  b.push_back(uint8_t(v));
}
void Append(Bytes& out, Span b) { out.insert(out.end(), b.begin(), b.end()); }

std::string Lower(std::string_view s) {
  std::string out(s);
  for (char& c : out) c = char(std::tolower(static_cast<unsigned char>(c)));
  return out;
}

// UTF-16 texts (the .qs files): the Python's str.
using U16 = std::u16string;

U16 FromAscii(std::string_view s) { return U16(s.begin(), s.end()); }

// A text's Latin-1 bytes (qbasm.qbkey encodes with latin-1; a character past it would fail there).
std::string Latin1(const U16& t) {
  std::string out;
  for (char16_t c : t) {
    if (c > 0xFF) throw Failure("a text's key of a character past Latin-1");
    out += char(c);
  }
  return out;
}

Bytes Utf16(const U16& t, bool big_endian) {
  Bytes out;
  out.reserve(t.size() * 2);
  for (char16_t c : t) {
    if (big_endian) {
      out.push_back(uint8_t(c >> 8));
      out.push_back(uint8_t(c));
    } else {
      out.push_back(uint8_t(c));
      out.push_back(uint8_t(c >> 8));
    }
  }
  return out;
}

// ghm_song.qs_key: the CRC of the text in UTF-16LE without the final inversion.
uint32_t QsKey(const U16& text) { return qb::Crc(Utf16(text, false)); }

bool IsSpace16(char16_t c) {
  // str.strip()'s whitespace (the characters the texts can hold).
  return c == u' ' || c == u'\t' || c == u'\n' || c == u'\r' || c == 0x0B || c == 0x0C || c == 0x1C || c == 0x1D ||
         c == 0x1E || c == 0x1F || c == 0x85 || c == 0xA0 || c == 0x1680 || (c >= 0x2000 && c <= 0x200A) ||
         c == 0x2028 || c == 0x2029 || c == 0x202F || c == 0x205F || c == 0x3000;
}
U16 Strip(const U16& t) {
  size_t a = 0, b = t.size();
  while (a < b && IsSpace16(t[a])) ++a;
  while (b > a && IsSpace16(t[b - 1])) --b;
  return t.substr(a, b - a);
}
bool StartsWith(const U16& t, const char16_t* p) { return t.rfind(p, 0) == 0; }

// The bytes as UTF-16LE (bytes.decode("utf-16-le"): a lone surrogate or an odd byte fails there).
U16 DecodeUtf16Le(Span b) {
  if (b.size() % 2) throw Failure("a text file of an odd size");
  U16 t(b.size() / 2, u'\0');
  for (size_t i = 0; i < t.size(); ++i) t[i] = char16_t(b[2 * i] | b[2 * i + 1] << 8);
  for (size_t i = 0; i < t.size(); ++i) {
    if (t[i] >= 0xD800 && t[i] < 0xDC00) {
      if (i + 1 >= t.size() || t[i + 1] < 0xDC00 || t[i + 1] >= 0xE000) throw Failure("a text with a lone surrogate");
      ++i;
    } else if (t[i] >= 0xDC00 && t[i] < 0xE000) {
      throw Failure("a text with a lone surrogate");
    }
  }
  return t;
}

// An ordered {key: text} (the Python's dict: insertion order, a later value of a key in the first one's place).
struct Texts {
  std::vector<std::pair<uint32_t, U16>> list;
  std::unordered_map<uint32_t, size_t> at;
  void Set(uint32_t k, U16 v) {
    auto it = at.find(k);
    if (it != at.end()) {
      list[it->second].second = std::move(v);
    } else {
      at[k] = list.size();
      list.emplace_back(k, std::move(v));
    }
  }
  const U16* Get(uint32_t k) const {
    auto it = at.find(k);
    return it == at.end() ? nullptr : &list[it->second].second;
  }
};

bool IsHex16(char16_t c) { return (c >= u'0' && c <= u'9') || (c >= u'a' && c <= u'f') || (c >= u'A' && c <= u'F'); }

// ghm_song.qs_texts: a .qs file's lines `xxxxxxxx "text"` -> {key: text}.
Texts QsTexts(Span qs) {
  if (qs.size() >= 2 && qs[0] == 0xFF && qs[1] == 0xFE) qs = qs.subspan(2);
  const U16 all = DecodeUtf16Le(qs);
  Texts out;
  size_t start = 0;
  while (start <= all.size()) {
    size_t end = all.find(u'\n', start);
    if (end == U16::npos) end = all.size();
    U16 line = all.substr(start, end - start);
    while (!line.empty() && line.back() == u'\r') line.pop_back();
    if (line.size() > 10 && line[8] == u' ' && line[9] == u'"') {
      // int(line[:8], 16): hex digits (with an optional sign or underscores the Python would take; none in the files)
      uint32_t k = 0;
      bool ok = true;
      for (int i = 0; i < 8; ++i) {
        if (!IsHex16(line[i])) ok = false;
        const char16_t c = line[i];
        k = k << 4 | uint32_t(c <= u'9' ? c - u'0' : (c | 0x20) - u'a' + 10);
      }
      if (!ok) throw Failure("a .qs line whose key is not hex");
      out.Set(k, line.back() == u'"' ? line.substr(10, line.size() - 11) : line.substr(10));
    }
    if (end == all.size()) break;
    start = end + 1;
  }
  return out;
}

// qstext.build: a game's English texts (qs.pak.xen), the first of a key kept, an optional \L dropped.
std::unordered_map<uint32_t, U16> GameTexts16(Span pak) {
  std::unordered_map<uint32_t, U16> out;
  for (const Entry& e : ghqb::ReadPak(pak, false)) {
    U16 t;
    bool found = false;
    for (int be = 0; be < 2 && !found; ++be) {
      // raw.decode(enc, "ignore"): an odd byte left out; surrogates kept as they come (the regex works on them).
      t.assign(e.data.size() / 2, u'\0');
      for (size_t i = 0; i < t.size(); ++i) {
        t[i] = be ? char16_t(e.data[2 * i] << 8 | e.data[2 * i + 1]) : char16_t(e.data[2 * i] | e.data[2 * i + 1] << 8);
      }
      // "ignore" drops lone surrogates.
      U16 clean;
      for (size_t i = 0; i < t.size(); ++i) {
        const char16_t c = t[i];
        if (c >= 0xD800 && c < 0xDC00) {
          if (i + 1 < t.size() && t[i + 1] >= 0xDC00 && t[i + 1] < 0xE000) {
            clean += c;
            clean += t[++i];
          }
        } else if (!(c >= 0xDC00 && c < 0xE000)) {
          clean += c;
        }
      }
      t = std::move(clean);
      size_t from = 0;
      while (from < t.size() && t[from] == 0xFEFF) ++from;
      t = t.substr(from);
      // re.findall(r'([0-9a-fA-F]{8}) "(?:\\L)?([^"\r\n]*)"', t): left to right, without overlaps.
      size_t i = 0;
      std::vector<std::pair<uint32_t, U16>> got;
      while (i + 11 <= t.size()) {
        bool hex = true;
        for (int k = 0; k < 8 && hex; ++k) hex = IsHex16(t[i + k]);
        if (!hex || t[i + 8] != u' ' || t[i + 9] != u'"') {
          ++i;
          continue;
        }
        auto close_at = [&](size_t s) -> size_t {
          size_t j = s;
          while (j < t.size() && t[j] != u'"' && t[j] != u'\r' && t[j] != u'\n') ++j;
          return j < t.size() && t[j] == u'"' ? j : U16::npos;
        };
        size_t s = i + 10, end = U16::npos;
        // The optional \L is greedy: taken when the rest still matches, else the text starts at once.
        if (s + 1 < t.size() && t[s] == u'\\' && t[s + 1] == u'L') {
          end = close_at(s + 2);
          if (end != U16::npos) s += 2;
        }
        if (end == U16::npos) end = close_at(s);
        if (end == U16::npos) {
          ++i;
          continue;
        }
        uint32_t k = 0;
        for (int d = 0; d < 8; ++d) {
          const char16_t c = t[i + d];
          k = k << 4 | uint32_t(c <= u'9' ? c - u'0' : (c | 0x20) - u'a' + 10);
        }
        got.emplace_back(k, t.substr(s, end - s));
        i = end + 1;
      }
      if (!got.empty()) {
        found = true;
        for (auto& [k, s2] : got) out.emplace(k, std::move(s2));
      }
    }
  }
  return out;
}

// bp.qs_file: "﻿" + `%08x "%s"\n` lines + "\n\n", UTF-16LE.
Bytes QsFile(const std::vector<std::pair<uint32_t, U16>>& lines) {
  U16 t = u"﻿";
  for (const auto& [k, s] : lines) {
    char h[16];
    std::snprintf(h, sizeof h, "%08x", k);
    t += FromAscii(h) + u" \"" + s + u"\"\n";
  }
  t += u"\n\n";
  return Utf16(t, false);
}

// --- paks and QB values -----------------------------------------------------------------------------------------------

const uint32_t kQb = gh::Key(".qb"), kSka = gh::Key(".ska"), kPerf = gh::Key(".perf"), kNote = gh::Key(".note"),
               kQs = gh::Key(".qs");

// An entry as the Python's pak.entries gives it (each its own file, up to ".last").
std::vector<Entry> Entries(Span pak) { return ghqb::ReadPak(pak, false); }

// build_mocap_test.file_of: the first entry with that full key's file.
const Bytes* FileOf(const std::vector<Entry>& es, uint32_t full) {
  for (const Entry& e : es) {
    if (e.full == full) return &e.data;
  }
  return nullptr;
}

// build_mocap_test.qb_items: the file's key from its first item, its items.
uint32_t FileKey(Span fb) { return W(fb, 0x1C + 8); }
std::vector<QbItem> Items(Span fb) { return ghqb::QbItems(fb, FileKey(fb)); }

ValuePtr Decode(Span fb, const QbItem& it) { return qb::DecodeValue(fb, it.type, it.word); }

bool IsWord(uint8_t type, const qb::Value& v) {
  return type != 0x03 && type != 0x05 && type != 0x06 && type != 0x0A && type != 0x0C && !v.ref;
}

// The first component of that name (build_mocap_test's field()), or null.
const qb::Comp* First(const std::vector<qb::Comp>& comps, uint32_t name) {
  for (const qb::Comp& c : comps) {
    if (c.name == name) return &c;
  }
  return nullptr;
}
// The last (the Python's {name: value} dictionaries).
const qb::Comp* Last(const std::vector<qb::Comp>& comps, uint32_t name) {
  const qb::Comp* out = nullptr;
  for (const qb::Comp& c : comps) {
    if (c.name == name) out = &c;
  }
  return out;
}
// A component's value as an int (the Python's isinstance(v, int)), or nullopt.
std::optional<uint32_t> WordOf(const qb::Comp* c) {
  if (!c || !c->v || !IsWord(c->type, *c->v)) return std::nullopt;
  return c->v->word;
}

ValuePtr WordV(uint32_t w) {
  auto v = std::make_shared<qb::Value>();
  v->word = w;
  return v;
}
ValuePtr StructV(std::vector<qb::Comp> comps) {
  auto v = std::make_shared<qb::Value>();
  v->comps = std::move(comps);
  return v;
}
ValuePtr ArrayV(uint8_t type, std::vector<ValuePtr> elems, std::optional<uint32_t> extra = std::nullopt) {
  auto v = std::make_shared<qb::Value>();
  v->array_type = type;
  v->elems = std::move(elems);
  v->extra = extra;
  return v;
}
ValuePtr WordsV(uint8_t type, const std::vector<uint32_t>& words) {
  std::vector<ValuePtr> e;
  for (uint32_t w : words) e.push_back(WordV(w));
  return ArrayV(type, std::move(e));
}
qb::Comp C(uint8_t type, uint32_t name, ValuePtr v) { return {type, name, std::move(v)}; }

Bytes MakeQb(uint32_t key, std::vector<OutItem> items) { return ghqb::QbFile(key, items); }
OutItem Item(uint32_t key, uint8_t type, ValuePtr v) {
  OutItem o;
  o.key = key;
  o.type = type;
  o.value = std::move(v);
  return o;
}

Entry MakeEntry(uint32_t kind, uint32_t full, uint32_t name, Bytes data, uint32_t w3 = 0) {
  Entry e;
  e.kind = kind;
  e.full = full;
  e.name = name;
  e.w3 = w3;
  e.data = std::move(data);
  return e;
}

// A Python value of a QB file as a key, for its parameters' comparison (build_mocap_test.params_of: words compared by
// value, whatever their type).
std::string Canon(uint8_t type, const ValuePtr& v) {
  if (!v) return "n";
  if (IsWord(type, *v)) return "w" + std::to_string(v->word);
  std::string s = "t" + std::to_string(type) + (v->ref ? "r" : "") + "s" + std::string(v->str.begin(), v->str.end());
  for (uint32_t w : v->words) s += "," + std::to_string(w);
  s += "{";
  for (const qb::Comp& c : v->comps) s += std::to_string(c.name) + ":" + Canon(c.type, c.v) + ";";
  s += "}[" + std::to_string(v->array_type) + "/" + std::to_string(v->array_f3) + "/" +
       (v->extra ? std::to_string(*v->extra) : "-") + ":";
  for (const ValuePtr& e : v->elems) s += Canon(v->array_type, e) + ";";
  return s + "]";
}

// --- the game's files -------------------------------------------------------------------------------------------------

Bytes ReadSource(const SourceFiles& files, const std::string& path) {
  auto d = files.Read(path);
  if (!d) throw Failure(path + " not found in " + files.Describe());
  return std::move(*d);
}
Bytes ReadFileBytes(const std::filesystem::path& p) {
  std::ifstream f(p, std::ios::binary);
  if (!f) throw Failure("not found: " + p.string());
  return Bytes((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
}

// A game's globals as 108_song_import/qbitems.Game reads its qb.pab: every .qb file of at least 0x30 bytes with the
// file's own key (from its first item), the .pab's offsets absolute or from the index as more files' sizes agree.
QbGlobals ReadGlobals(Span index, Span pab) {
  struct Ix {
    size_t pos, off, size;
  };
  std::vector<Ix> es;
  for (const auto& [i, kind] : [&] {
         std::vector<std::pair<size_t, uint32_t>> v;
         for (size_t i = 0; i + 32 <= index.size(); i += 32) {
           const uint32_t kind = W(index, i);
           if (kind == ghqb::kLast || kind == 0) break;
           v.emplace_back(i, kind);
         }
         return v;
       }()) {
    if (kind == kQb) es.push_back({i, W(index, i + 4), W(index, i + 8)});
  }
  QbGlobals g;
  if (es.empty()) return g;
  size_t base = SIZE_MAX;
  for (const Ix& e : es) base = std::min(base, e.pos + e.off);
  auto head = [&](size_t at, const Ix& e) {
    return at + 8 <= pab.size() && W(pab, at) == 0 && W(pab, at + 4) == e.size;
  };
  int rel = 0, abs = 0;
  for (const Ix& e : es) {
    rel += head(e.pos + e.off - base, e);
    abs += head(e.off, e);
  }
  for (const Ix& e : es) {
    const size_t at = rel > abs ? e.pos + e.off - base : e.off;
    if (at >= pab.size()) continue;
    const size_t n = std::min(e.size, pab.size() - at);
    if (n < 0x30) continue;
    Bytes fb(pab.begin() + at, pab.begin() + at + n);
    const uint32_t fk = W(fb, 0x1C + 8);
    g.AddFile(fk, std::move(fb));
  }
  return g;
}

struct GameData {
  QbGlobals g;
  std::unordered_map<uint32_t, U16> texts;  // English (qstext)
};

// --- ghm_song: the chart ----------------------------------------------------------------------------------------------

struct Section {
  std::string type;
  uint32_t size = 0;
  Bytes data;
  uint32_t n = 0;
};
using Sections = std::map<std::string, Section>;

// ghm_song.mid_arrays, by key: the .mid.qb's items, the last of a name winning (the Python's dict by name).
class Mid {
 public:
  explicit Mid(Span m) : m_(m.begin(), m.end()) {
    for (const QbItem& it : Items(m_)) by_[it.key] = it;
  }
  ValuePtr Get(uint32_t key, uint8_t* type = nullptr) const {
    auto it = by_.find(key);
    if (it == by_.end()) return nullptr;
    if (type) *type = it->second.type;
    return Decode(m_, it->second);
  }
  // _list: an array's elements, or none.
  std::vector<ValuePtr> List(const std::string& name) const {
    uint8_t ty = 0;
    ValuePtr v = Get(K(name), &ty);
    if (!v || ty != 0x0C) return {};
    // A struct's wide text (04) is at its word in the file: its bytes put in `str`, as a narrow one's.
    for (const ValuePtr& e : v->elems) {
      if (!e) continue;
      for (qb::Comp& c : e->comps) {
        if (c.type != 0x04 || !c.v) continue;
        for (size_t at = c.v->word; at + 2 <= m_.size() && (m_[at] || m_[at + 1]); at += 2) {
          c.v->str.push_back(m_[at]);
          c.v->str.push_back(m_[at + 1]);
        }
      }
    }
    return v->elems;
  }
  std::vector<uint32_t> Words(const std::string& name) const {
    std::vector<uint32_t> out;
    for (const ValuePtr& e : List(name)) out.push_back(e->word);
    return out;
  }
  // _rows: an array of arrays -> their words.
  std::vector<std::vector<uint32_t>> Rows(const std::string& name) const {
    std::vector<std::vector<uint32_t>> out;
    for (const ValuePtr& e : List(name)) {
      std::vector<uint32_t> r;
      for (const ValuePtr& x : e->elems) r.push_back(x->word);
      out.push_back(std::move(r));
    }
    return out;
  }
  const Bytes& bytes() const { return m_; }

 private:
  Bytes m_;
  std::unordered_map<uint32_t, QbItem> by_;
};

constexpr const char* kParts[3][2] = {{"guitar", ""}, {"bass", "rhythm_"}, {"drums", "drum_"}};
constexpr const char* kDiffs[] = {"easy", "medium", "hard", "expert"};

struct Note {
  uint32_t t, length, bits, accent;
};

// ghm_song.instrument: green's accent in byte 2's 0x80, the other four frets' in byte 3's low nibble. A second note
// at the same time is dropped on guitar and bass; on drums it stays when its frets differ (the cymbal's kick).
std::vector<Note> Instrument(const std::vector<uint32_t>& words, bool drums) {
  if (words.size() % 2) throw Failure("an instrument array of an odd length");
  std::vector<Note> out;
  for (size_t i = 0; i < words.size(); i += 2) {
    const uint32_t t = words[i], w = words[i + 1];
    const uint32_t b2 = (w >> 16) & 0xFF, b3 = (w >> 24) & 0xFF;
    const uint32_t bits = (b2 & 0x7F) | ((b3 & 0x20) << 1);
    const uint32_t accent = ((b3 & 0xF) << 1) | (b2 >> 7);
    if (!out.empty() && out.back().t == t && (!drums || out.back().bits == bits)) continue;
    out.push_back({t, w & 0xFFFF, bits, accent});
  }
  return out;
}

// A text written in place (a string where Activision's songs have a key): GHWT:DE's song compilers.
std::optional<U16> InPlace(const qb::Comp* c) {
  if (!c || !c->v || (c->type != 0x03 && c->type != 0x04)) return std::nullopt;
  U16 t;
  if (c->type == 0x04) {  // Mid::List
    for (size_t i = 0; i + 1 < c->v->str.size(); i += 2) t.push_back(char16_t(c->v->str[i] << 8 | c->v->str[i + 1]));
    return t;
  }
  for (const auto ch : c->v->str)
    if (ch) t.push_back(char16_t(uint8_t(ch)));
  return t;
}

U16 Lyric(const U16& text) { return StartsWith(text, u"\\L") ? text.substr(2) : text; }

Bytes TextField(uint32_t t, const U16& text, size_t bytes) {
  Bytes out;
  A32(out, t);
  Bytes s = Utf16(text, true);
  if (s.size() > bytes) s.resize(bytes);
  s.resize(bytes, 0);
  Append(out, s);
  return out;
}

void Put(Sections& sec, const std::string& name, const std::string& type, uint32_t size,
         const std::vector<Bytes>& elems) {
  Section s;
  s.type = type;
  s.size = size;
  for (const Bytes& e : elems) Append(s.data, e);
  s.n = uint32_t(elems.size());
  sec[name] = std::move(s);
}

std::vector<Bytes> Split(const Bytes& data, size_t size) {
  std::vector<Bytes> out;
  for (size_t i = 0; i < data.size(); i += size) out.emplace_back(data.begin() + i, data.begin() + std::min(data.size(), i + size));
  return out;
}

// ghm_song.vocal_star_rule.
std::vector<Bytes> VocalStarRule(const Sections& sec) {
  const Bytes& phd = sec.at("vocalphrase").data;
  const Bytes& vod = sec.at("vocals").data;
  std::vector<uint32_t> ph;
  for (size_t i = 0; i < phd.size(); i += 4) ph.push_back(W(phd, i));
  struct V {
    uint32_t t, l;
  };
  std::vector<V> vo;
  for (size_t i = 0; i < vod.size(); i += 7) vo.push_back({W(vod, i), H(vod, i + 4)});
  std::vector<Bytes> out;
  int sung = 0;
  const int first = 3, every = 6, tail = 100;
  for (size_t i = 0; i < ph.size(); ++i) {
    const uint32_t start = ph[i];
    const bool has_next = i + 1 < ph.size();
    const uint32_t nxt = has_next ? ph[i + 1] : 0;
    std::vector<V> notes;
    for (const V& v : vo) {
      if (v.t >= start && (!has_next || v.t < nxt)) notes.push_back(v);
    }
    if (notes.empty()) continue;
    if (sung >= first && (sung - first) % every == 0) {
      const int64_t st = notes.front().t;
      int64_t end = 0;
      for (const V& v : notes) end = std::max<int64_t>(end, int64_t(v.t) + v.l);
      end += tail;
      if (has_next) end = std::min<int64_t>(end, int64_t(nxt) - 1);
      Bytes e;
      A32(e, uint32_t(st));
      const int64_t len = std::min<int64_t>(end - st, 0xFFFF);
      if (len < 0) throw Failure("a vocal star power of a negative length");
      A16(e, uint32_t(len));
      out.push_back(std::move(e));
    }
    ++sung;
  }
  return out;
}

// ghm_song._note_from_mid: every section of WoR's .note.
Sections NoteFromMid(const Mid& a, const std::string& key, const Texts& texts, const Texts* section_texts,
                     bool star_from_expert) {
  Sections sec;
  for (const auto& part : kParts) {
    const std::string p = part[0], pre = part[1];
    for (const char* d : kDiffs) {
      const std::vector<Note> notes = Instrument(a.Words(key + "_song_" + pre + d), p == "drums");
      std::vector<Bytes> el;
      for (const Note& n : notes) {
        Bytes e;
        A32(e, n.t);
        A16(e, n.length);
        A8(e, n.bits);
        A8(e, n.accent);
        el.push_back(std::move(e));
      }
      Put(sec, p + d + "instrument", "gh5_instrument_note", 8, el);
      // ghm_song: the difficulty's own, else expert's; GH Van Halen's every difficulty expert's (AddyMills's export).
      auto star = star_from_expert ? decltype(a.Rows(key)){} : a.Rows(key + "_" + pre + d + "_star");
      if (star.empty()) star = a.Rows(key + "_" + pre + "expert" + "_star");
      el.clear();
      for (const auto& r : star) {
        if (r.size() < 2) throw Failure("a star power row too short");
        Bytes e;
        A32(e, r[0]);
        A16(e, r[1]);
        el.push_back(std::move(e));
      }
      Put(sec, p + d + "starpower", "gh5_star_note", 6, el);
      if (p != "drums") {
        el.clear();
        for (const auto& r : a.Rows(key + "_" + pre + d + "_tapping")) {
          if (r.size() < 2) throw Failure("a tapping row too short");
          Bytes e;
          A32(e, r[0]);
          A32(e, r[1]);
          el.push_back(std::move(e));
        }
        Put(sec, p + d + "tapping", "gh5_tapping_note", 8, el);
      }
    }
  }
  for (const char* d : kDiffs) {
    std::vector<Bytes> el;
    for (const auto& r : a.Rows(key + "_" + d + "_drumfill")) {
      if (r.size() < 2) throw Failure("a drum fill row too short");
      // ghm_song.drumfill: a start before 0 (GH Van Halen's Cathedral, Spanish Fly) becomes 0 and moves the end too.
      const bool before = r[0] >= 0x80000000u;
      Bytes e;
      A32(e, before ? 0 : r[0]);
      A32(e, before ? r[1] + r[0] : r[1]);
      el.push_back(std::move(e));
    }
    Put(sec, std::string(d) + "drumfill", "gh5_drumfill_note", 8, el);
  }
  {
    std::vector<Bytes> el;
    for (uint32_t t : a.Words(key + "_fretbars")) {
      Bytes e;
      A32(e, t);
      el.push_back(std::move(e));
    }
    Put(sec, "fretbar", "gh5_fretbar_note", 4, el);
  }
  {
    std::vector<Bytes> el;
    for (const auto& r : a.Rows(key + "_timesig")) {
      if (r.size() < 3) throw Failure("a time signature row too short");
      Bytes e;
      A32(e, r[0]);
      A8(e, r[1]);
      A8(e, r[2]);
      el.push_back(std::move(e));
    }
    Put(sec, "timesig", "gh5_timesig_note", 6, el);
  }
  const uint32_t kHold = K("time"), kText = K("marker");
  {
    std::unordered_map<uint32_t, U16> names_of;
    if (section_texts) {
      for (const auto& [k, t] : section_texts->list) {
        names_of[K(key + "_guitar_markers_text_" + Lower(Hex8(K(Latin1(t)))))] = t;
      }
    }
    std::vector<Bytes> el;
    for (const ValuePtr& s : a.List(key + "_guitar_markers")) {
      const qb::Comp* tc = Last(s->comps, kText);
      U16 text;
      if (auto t = InPlace(tc)) {
        text = *t;
      } else if (auto w = WordOf(tc)) {
        auto it = names_of.find(*w);
        if (it != names_of.end()) text = it->second;
      }
      text = Strip(text);
      if (!text.empty() && !StartsWith(text, u"\\")) text = u"\\u[m]" + text;
      const auto hold = WordOf(Last(s->comps, kHold));
      if (!hold) throw Failure("a guitar marker without a time");
      Bytes e;
      A32(e, *hold);
      A32(e, text.empty() ? 0 : QsKey(text));
      el.push_back(std::move(e));
    }
    Put(sec, "guitarmarkers", "gh5_marker_note", 8, el);
  }
  {
    const auto v = a.Words(key + "_song_vocals");
    std::vector<Bytes> el;
    for (size_t i = 0; i < v.size(); i += 3) {
      if (i + 2 >= v.size()) throw Failure("a vocals array of a length not a multiple of 3");
      Bytes e;
      A32(e, v[i]);
      A16(e, std::min<uint32_t>(v[i + 1], 0xFFFF));  // World Tour's dlc24 has one of 381 s
      A8(e, v[i + 2]);
      el.push_back(std::move(e));
    }
    Put(sec, "vocals", "gh5_vocal_note", 7, el);
  }
  {
    const auto ph = a.Words(key + "_vocals_phrases");
    std::vector<Bytes> el;
    for (size_t i = 0; i < ph.size(); i += 2) {
      Bytes e;
      A32(e, ph[i]);
      el.push_back(std::move(e));
    }
    Put(sec, "vocalphrase", "gh5_vocal_phrase", 4, el);
  }
  {
    std::vector<Bytes> el;
    for (const ValuePtr& s : a.List(key + "_lyrics")) {
      U16 text;
      if (auto t = InPlace(Last(s->comps, K("text")))) {
        text = *t;
      } else if (auto w = WordOf(Last(s->comps, K("text")))) {
        if (const U16* t = texts.Get(*w)) text = *t;
      } else if (Last(s->comps, K("text"))) {
        throw Failure("a lyric whose text is not a key");
      }
      const auto hold = WordOf(Last(s->comps, kHold));
      if (!hold) throw Failure("a lyric without a time");
      el.push_back(TextField(*hold, Lyric(text), 64));
    }
    Put(sec, "vocallyrics", "gh5_vocal_lyric", 68, el);
  }
  Put(sec, "vocalstarpower", "gh5_star_note", 6, {});
  {
    std::vector<Bytes> el;
    for (const auto& r : a.Rows(key + "_vocals_freeform")) {
      if (r.size() < 3) throw Failure("a freeform row too short");
      Bytes e;
      A32(e, r[0]);
      A32(e, r[1]);
      A16(e, r[2] & 0xFFFF);
      el.push_back(std::move(e));
    }
    Put(sec, "vocalfreeform", "gh5_vocal_freeform_note", 10, el);
  }
  {
    std::vector<Bytes> el;
    for (const ValuePtr& s : a.List(key + "_vocals_markers")) {
      U16 text;
      if (auto t = InPlace(Last(s->comps, kText))) {
        text = *t;
      } else if (auto w = WordOf(Last(s->comps, kText))) {
        if (const U16* t = texts.Get(*w)) text = *t;
      }
      const auto hold = WordOf(Last(s->comps, kHold));
      if (!hold) throw Failure("a vocal marker without a time");
      el.push_back(TextField(*hold, Lyric(text), 256));
    }
    Put(sec, "vocalsmarkers", "gh5_vocal_marker_note", 260, el);
  }
  Put(sec, "bandmoment", "gh5_band_moment_note", 8, {});
  return sec;
}

// What GHWT:DE's song compilers write where a song has nothing: vocals of one note whose lyric is "NO LYRICS", star
// power over no note at all, a drum fill that never ends.
void DropStandIns(Sections& sec) {
  auto clear = [&](const char* name) {
    Section& s = sec.at(name);
    s.data.clear();
    s.n = 0;
  };
  if (sec.at("vocals").n <= 1) {
    for (const char* name : {"vocals", "vocalphrase", "vocallyrics", "vocalstarpower", "vocalfreeform", "vocalsmarkers"})
      clear(name);
  }
  uint32_t end = 0;
  const Section& bars = sec.at("fretbar");
  for (size_t i = 0; i + 4 <= bars.data.size(); i += 4) end = std::max(end, W(bars.data, i));
  for (const auto& part : kParts) {
    for (const char* d : kDiffs) {
      const Section& notes = sec.at(std::string(part[0]) + d + "instrument");
      Section& star = sec.at(std::string(part[0]) + d + "starpower");
      Bytes kept;
      for (const Bytes& e : Split(star.data, star.size)) {
        const uint32_t from = W(e, 0), to = from + H(e, 4);
        bool any = false;
        for (size_t i = 0; i + 8 <= notes.data.size() && !any; i += 8) {
          const uint32_t t = W(notes.data, i);
          any = t >= from && t < to;
        }
        if (any) Append(kept, e);
      }
      star.n = uint32_t(kept.size() / star.size);
      star.data = std::move(kept);
    }
  }
  for (const char* d : kDiffs) {
    Section& fill = sec.at(std::string(d) + "drumfill");
    Bytes kept;
    for (Bytes& e : Split(fill.data, fill.size)) {
      if (end && W(e, 0) >= end) continue;
      if (end && W(e, 4) > end) Put32(e, 4, end);
      Append(kept, e);
    }
    fill.n = uint32_t(kept.size() / fill.size);
    fill.data = std::move(kept);
  }
}

// ghm_song.note_from_mid: the official import's table applied, or the vocal star power by rule.
Sections NoteSections(const Mid& a, const std::string& key, const std::string& dlc, const Texts& texts,
                      const Texts* section_texts, const OfficialSong* fix, bool star_from_expert) {
  Sections sec = NoteFromMid(a, key, texts, section_texts, star_from_expert);
  if (!fix || (fix->whole.empty() && fix->notes.empty() && fix->texts.empty())) {
    const std::vector<Bytes> el = VocalStarRule(sec);
    Section& s = sec["vocalstarpower"];
    s.data.clear();
    for (const Bytes& e : el) Append(s.data, e);
    s.n = uint32_t(el.size());
    return sec;
  }
  // The disc's lyric syllables and vocal marker lines (before the table), the pieces' sources: each element's text up
  // to its first NUL (ghm_song.decode_elem).
  std::map<char, std::vector<U16>> disc;
  for (const auto& [source, name] : {std::pair<char, const char*>{'l', "vocallyrics"}, {'m', "vocalsmarkers"}}) {
    const Section& s = sec.at(name);
    for (const Bytes& e : Split(s.data, s.size)) {
      U16 t;
      for (size_t i = 4; i + 1 < e.size(); i += 2) {
        const char16_t c = char16_t((e[i] << 8) | e[i + 1]);
        if (c == 0) break;
        t.push_back(c);
      }
      disc[source].push_back(std::move(t));
    }
  }
  for (const OfficialSong::Text& tx : fix->texts) {
    Section& s = sec.at(tx.section);
    const size_t field = s.size - 4;
    std::vector<Bytes> el;
    for (const OfficialSong::TextRow& row : tx.rows) {
      if (row.copies) {
        const size_t begin = size_t(row.from) * s.size, end = begin + size_t(row.copies) * s.size;
        if (end > s.data.size()) throw Failure("an official text's copy past the section's elements");
        for (size_t at = begin; at < end; at += s.size) el.emplace_back(s.data.begin() + at, s.data.begin() + at + s.size);
        continue;
      }
      U16 text;
      for (const OfficialSong::Piece& p : row.pieces) {
        if (p.source == 'p') {
          text.push_back(char16_t(p.index));
          continue;
        }
        const bool turned = p.source == 'L' || p.source == 'M';
        const std::vector<U16>& from = disc.at(turned ? char(p.source + 32) : p.source);
        if (p.index >= from.size()) throw Failure("an official text piece past the disc's elements");
        const U16& whole = from[p.index];
        if (p.start > p.end || p.end > whole.size()) throw Failure("an official text piece past its element's text");
        U16 piece = whole.substr(p.start, p.end - p.start);
        if (turned && !piece.empty()) piece[0] ^= 0x20;
        text += piece;
      }
      el.push_back(TextField(row.time, text, field));
    }
    s.data.clear();
    for (const Bytes& e : el) Append(s.data, e);
    s.n = uint32_t(el.size());
  }
  for (const OfficialSong::Whole& w : fix->whole) {
    Section& s = sec.at(w.section);
    if (w.data.size() % s.size) throw Failure("an official section of a size not its elements'");
    s.data = w.data;
    s.n = uint32_t(w.data.size() / s.size);
  }
  for (const OfficialSong::Notes& n : fix->notes) {
    Section& s = sec.at(n.section);
    std::vector<Bytes> gone = Split(n.remove, s.size);
    std::vector<Bytes> el;
    for (Bytes& e : Split(s.data, s.size)) {
      if (std::find(gone.begin(), gone.end(), e) == gone.end()) el.push_back(std::move(e));
    }
    for (Bytes& e : Split(n.add, s.size)) el.push_back(std::move(e));
    std::stable_sort(el.begin(), el.end(), [](const Bytes& x, const Bytes& y) { return W(x, 0) < W(y, 0); });
    s.data.clear();
    for (const Bytes& e : el) Append(s.data, e);
    s.n = uint32_t(el.size());
  }
  return sec;
}

// ghm_song.NOTE_ORDER.
constexpr const char* kNoteOrder[] = {
    "drumshardstarpower", "bassmediumstarpower", "vocalsmarkers", "drumsexpertstarpower", "guitarhardinstrument",
    "guitarhardtapping", "mediumdrumfill", "guitarmediumtapping", "guitarexperttapping", "basshardstarpower",
    "vocalstarpower", "vocalphrase", "guitarhardstarpower", "guitarmarkers", "fretbar", "vocals", "harddrumfill",
    "drumseasyinstrument", "guitareasytapping", "guitarmediumstarpower", "basseasyinstrument", "guitarexpertinstrument",
    "guitarexpertstarpower", "drumsexpertinstrument", "bassmediumtapping", "vocalfreeform", "basseasystarpower",
    "drumsmediuminstrument", "basshardinstrument", "vocallyrics", "timesig", "basseasytapping", "drumseasystarpower",
    "bassmediuminstrument", "guitarmediuminstrument", "bassexperttapping", "drumsmediumstarpower", "easydrumfill",
    "bandmoment", "bassexpertinstrument", "drumshardinstrument", "expertdrumfill", "basshardtapping",
    "bassexpertstarpower", "guitareasystarpower", "guitareasyinstrument"};

// ghm_song.note_file.
Bytes NoteFile(const std::string& dlc, const Sections& sec) {
  Bytes out;
  A32(out, 0x40A000D2);
  A32(out, K(dlc));
  A32(out, uint32_t(std::size(kNoteOrder)));
  A32(out, K("note"));
  out.resize(out.size() + 12, 0);
  for (const char* name : kNoteOrder) {
    const Section& s = sec.at(name);
    A32(out, K(name));
    A32(out, s.n);
    A32(out, K(s.type));
    A32(out, s.size);
    Append(out, s.data);
  }
  return out;
}

constexpr const char* kMidItems[] = {"_anim_notes", "_anim", "_drums_notes", "_scripts", "_cameras_notes",
                                     "_cameras", "_performance", "_crowd_notes", "_crowd", "_lightshow_notes",
                                     "_lightshow", "_facial"};
constexpr const char* kLangs[5][2] = {{"en", ""}, {"fr", "_f"}, {"it", "_i"}, {"de", "_g"}, {"es", "_s"}};

U16 SectionName(const U16& text) {
  const U16 t = Strip(text);
  return StartsWith(t, u"\\") ? t : u"\\u[m]" + t;
}

struct Row {
  uint32_t key;
  U16 by_lang[5];  // kLangs' order
};

using Translations = std::array<const Texts*, 5>;  // per language, the song's section names (null: none)

const U16& Translated(const Translations& tr, int lang, uint32_t k, const U16& en) {
  if (tr[lang]) {
    if (const U16* t = tr[lang]->Get(k)) return *t;
  }
  return en;
}

void SortRows(std::vector<Row>& rows) {
  std::stable_sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.by_lang[0] < b.by_lang[0]; });
}

// ghm_song.localized.
std::vector<Row> Localized(const Texts* section_texts, const Translations& tr) {
  std::vector<Row> rows;
  if (!section_texts) return rows;
  for (const auto& [k, en] : section_texts->list) {
    Row r;
    const U16 name = SectionName(en);
    r.key = QsKey(name);
    for (int l = 0; l < 5; ++l) r.by_lang[l] = l == 0 ? name : SectionName(Translated(tr, l, k, en));
    rows.push_back(std::move(r));
  }
  SortRows(rows);
  return rows;
}

// ghm_song.marker_rows.
std::vector<Row> MarkerRows(std::vector<Row> rows, const Sections& sec, const Texts* section_texts,
                            const Translations& tr) {
  std::unordered_set<uint32_t> have;
  for (const Row& r : rows) have.insert(r.key);
  const Section& gm = sec.at("guitarmarkers");
  std::set<uint32_t> want;
  for (size_t i = 0; i < gm.data.size(); i += gm.size) {
    const uint32_t k = W(gm.data, i + 4);
    if (k && !have.count(k)) want.insert(k);
  }
  std::vector<Row> extra;
  std::unordered_set<uint32_t> replaced;
  auto form = [](int f, const U16& t) -> U16 {
    if (f == 0) return u"\\u[m] " + Strip(t);
    if (f == 1) return u"\\u[m]" + t;
    return t;
  };
  if (section_texts) {
    for (const auto& [k, en] : section_texts->list) {
      for (int f = 0; f < 3; ++f) {
        const uint32_t q = QsKey(form(f, en));
        if (want.count(q)) {
          want.erase(q);
          replaced.insert(QsKey(SectionName(en)));
          Row r;
          r.key = q;
          for (int l = 0; l < 5; ++l) r.by_lang[l] = l == 0 ? form(f, en) : form(f, Translated(tr, l, k, en));
          extra.push_back(std::move(r));
        }
      }
    }
  }
  if (!want.empty()) {
    std::string s;
    for (uint32_t k : want) s += (s.empty() ? "" : ", ") + Hex8(k);
    throw Failure("guitar markers without a text: " + s);
  }
  std::vector<Row> out;
  for (Row& r : rows) {
    if (!replaced.count(r.key)) out.push_back(std::move(r));
  }
  for (Row& r : extra) out.push_back(std::move(r));
  SortRows(out);
  return out;
}

// ghm_song.rebuild_drum_layer (GH Smash Hits): <song>_drums_notes' upper layer (notes
// 73-85, the drummer's limbs) should be its lower layer (60-72, the kit's hits) + 13 at the same time, as Activision
// and AddyMills rebuilt it; the disc's is incomplete in most songs (Beast and the Harlot: the drummer at half speed).
// Where fewer than 90 % of the lower notes have their + 13, the upper layer is made again: each lower note's word with
// its note + 13 (the same length and velocity), before it at the same time; other notes as they are. Null: as it is.
ValuePtr RebuiltDrumLayer(const ValuePtr& v) {
  if (!v || v->elems.size() < 2) return nullptr;
  std::vector<std::pair<uint32_t, uint32_t>> pairs;
  for (size_t i = 0; i + 1 < v->elems.size(); i += 2) pairs.emplace_back(v->elems[i]->word, v->elems[i + 1]->word);
  auto note = [](uint32_t w) { return (w >> 16) & 0xFF; };
  std::set<std::pair<uint32_t, uint32_t>> have;
  for (const auto& [t, w] : pairs) have.insert({t, note(w)});
  size_t lower = 0, covered = 0;
  for (const auto& [t, w] : pairs) {
    if (note(w) < 60 || note(w) > 72) continue;
    ++lower;
    covered += have.count({t, note(w) + 13});
  }
  if (!lower || double(covered) >= 0.9 * double(lower)) return nullptr;
  std::vector<ValuePtr> elems;
  for (const auto& [t, w] : pairs) {
    const uint32_t n = note(w);
    if (n >= 73 && n <= 85) continue;
    if (n >= 60 && n <= 72) {
      elems.push_back(WordV(t));
      elems.push_back(WordV((w & 0xFF00FFFFu) | ((n + 13) << 16)));
    }
    elems.push_back(WordV(t));
    elems.push_back(WordV(w));
  }
  auto out = std::make_shared<qb::Value>(*v);
  out->elems = std::move(elems);
  return out;
}

// ghm_song.mid_qb. rebuild_drums: the drummer's layer of _drums_notes made again where it is incomplete
// (RebuiltDrumLayer; GH Smash Hits).
Bytes MidQb(const Mid& a, const std::string& key, const std::string& dlc, const std::vector<Row>& rows,
            bool rebuild_drums) {
  std::vector<OutItem> items;
  for (const char* suf : kMidItems) {
    uint8_t ty = 0;
    ValuePtr v = a.Get(K(key + suf), &ty);
    if (!v) {
      ty = 0x0C;
      v = ArrayV(0, {}, 0u);
    }
    // An event whose time is an empty array (some songs' first _lightshow event): the game reads it as a number and
    // crashes as the song starts.
    if (ty == 0x0C && v->array_type == 0x0A) {
      for (const ValuePtr& ev : v->elems) {
        if (!ev) continue;
        for (qb::Comp& c : ev->comps) {
          if (c.name == K("time") && c.type == 0x0C && c.v && c.v->elems.empty()) c = C(0x01, K("time"), WordV(0));
        }
      }
    }
    if (rebuild_drums && std::string_view(suf) == "_drums_notes") {
      if (ValuePtr r = RebuiltDrumLayer(v)) v = std::move(r);
    }
    items.push_back(Item(K(dlc + suf), ty, v));
  }
  std::vector<uint32_t> keys;
  for (const Row& r : rows) keys.push_back(r.key);
  items.push_back(Item(K(dlc + "_localized_strings"), 0x0C, WordsV(0x1C, keys)));
  return MakeQb(K("songs\\" + dlc + ".mid.qb"), items);
}

// ghm_song.qs_files: English ends with two empty lines, the others with one.
std::array<Bytes, 5> QsFiles(const std::vector<Row>& rows) {
  std::array<Bytes, 5> out;
  for (int l = 0; l < 5; ++l) {
    std::vector<std::pair<uint32_t, U16>> lines;
    for (const Row& r : rows) lines.emplace_back(r.key, r.by_lang[l]);
    Bytes d = QsFile(lines);
    if (l != 0) d.resize(d.size() - 2);
    out[l] = std::move(d);
  }
  return out;
}

// gh5_song.key_map and swap_words.
constexpr const char* kSuffixes[] = {"_song_scripts", "_scriptevents", "_anim_notes", "_anim", "_drums_notes",
                                     "_scripts", "_cameras_notes", "_cameras", "_performance", "_crowd_notes", "_crowd",
                                     "_lightshow_notes", "_lightshow", "_facial", "_localized_strings",
                                     "_song_startup"};
constexpr const char* kPrefixes[] = {"car_male_anim_struct_", "car_male_alt_anim_struct_", "car_female_anim_struct_",
                                     "car_female_alt_anim_struct_"};

std::string ReplaceAll(std::string s, const std::string& from, const std::string& to) {
  if (from.empty()) return s;
  for (size_t at = s.find(from); at != std::string::npos; at = s.find(from, at + to.size())) s.replace(at, from.size(), to);
  return s;
}

std::unordered_map<uint32_t, uint32_t> KeyMap(const std::string& internal, const std::string& dlc) {
  std::vector<std::string> strings{internal};
  for (const char* x : kSuffixes) strings.push_back(internal + x);
  for (const char* x : kPrefixes) strings.push_back(x + internal);
  for (const char* x : {".mid.qb", ".mid.qs", ".note", ".perf", ".perf.xml.qb", "_song_scripts.qb"}) {
    strings.push_back("songs/" + internal + x);
  }
  std::unordered_map<uint32_t, uint32_t> m;
  for (const std::string& s : strings) m[K(s)] = K(ReplaceAll(s, internal, dlc));
  return m;
}

Bytes SwapWords(Span data, const std::unordered_map<uint32_t, uint32_t>& m) {
  Bytes b(data.begin(), data.end());
  for (size_t at = 0; at + 4 <= b.size(); at += 4) {
    auto it = m.find(gh::BE32(b, at));
    if (it != m.end()) gh::PutBE32(b, at, it->second);
  }
  return b;
}

// ghm_song.song_scripts.
Bytes SongScripts(Span data, const std::string& key, const std::string& dlc) {
  auto m = KeyMap(key, dlc);
  for (const char* sex : {"male", "female"}) {
    m[K(std::string("car_") + sex + "_anim_struct_" + key + "_alt")] =
        K(std::string("car_") + sex + "_anim_struct_" + dlc + "_alt");
  }
  Bytes out = SwapWords(data, m);
  if (out.size() < 0x1C) throw Failure("a song scripts file too short");
  Bytes head(20, 0);
  gh::PutBE32(head, 0, 0x1C000000);
  gh::PutBE32(head, 8, uint32_t(out.size() - 0x1C));
  Bytes r(out.begin(), out.begin() + 8);
  Append(r, head);
  r.insert(r.end(), out.begin() + 0x1C, out.end());
  return r;
}

// ghm_song.perf_xml.
Bytes PerfXml(const std::string& dlc, const std::vector<ValuePtr>& events = {}) {
  return MakeQb(K("songs\\" + dlc + ".perf.xml.qb"), {Item(K(dlc + "_scriptevents"), 0x0C, ArrayV(0x0A, events))});
}

bool InSet(uint32_t n, std::initializer_list<uint32_t> s) { return std::find(s.begin(), s.end(), n) != s.end(); }
// 33-36 are the solo cameras (cameras_solo: solo_guitar, solo_vocal, solo_drum, solo_bass), the same in WoR's map as in
// GH Metallica's and GH Van Halen's: Solo_Guitar_Body / _Neck locked to the guitarist's Bone_Guitar_Body. Activision's
// GH Metallica import took them for moments and wrote a stand-in there, so the shots fixed to the guitar never showed
// and a member's mocap camera stood in their place (the camera under the drum kit).
// Our own notes for the cameras of GH Metallica's round stage (SideCameraNotes): five shots of each of its four sides.
// Past a MIDI file's last note (127), so no disc has them.
constexpr uint32_t kSideCameraFirst = 128, kSideShots = 5, kSideCameraEnd = kSideCameraFirst + 4 * kSideShots;
bool AutocutKeep(uint32_t n) {
  return (n >= 8 && n < 32) || (n >= 33 && n < 37) || (n >= kSideCameraFirst && n < kSideCameraEnd) ||
         InSet(n, {38, 43, 45, 46, 48, 57, 60, 74, 75});
}
bool MomentNote(uint32_t n) { return (n >= 3 && n < 7) || (n >= 90 && n < 100); }
constexpr uint32_t kStandIns[] = {15, 60, 61, 10, 13, 8};

int64_t FrameMs(int64_t t) {
  const int64_t f = (t * 30) / 1000;  // t * 30 // 1000 (times are positive)
  return int64_t(double(f * 1000) / 30.0 + 0.5);
}

struct Cam {
  uint32_t t, length, note;
};

// ghm_song.autocut. Notes the autocut never keeps are left out before the frames are taken: GH Smash Hits' camera
// track has a note 110 (and 111-124) beside nearly every cut, at the same time, which sorted after the shot's note
// won the frame and dropped the cut. GH Metallica's and GH Van Halen's such notes never
// share a frame with a shot, so their cuts are the same.
std::vector<Cam> Autocut(std::vector<Cam> notes) {
  std::erase_if(notes, [](const Cam& c) { return !AutocutKeep(c.note) && !MomentNote(c.note); });
  std::sort(notes.begin(), notes.end(), [](const Cam& a, const Cam& b) {
    return std::tie(a.t, a.length, a.note) < std::tie(b.t, b.length, b.note);
  });
  std::map<int64_t, std::pair<uint32_t, uint32_t>> at;
  for (const Cam& c : notes) at[FrameMs(c.t)] = {c.length, c.note};
  struct Cut {
    int64_t t, length;
    uint32_t n;
  };
  std::vector<Cut> cuts;
  size_t si = 0;
  for (const auto& [t, ln] : at) {
    auto [length, n] = ln;
    if (MomentNote(n)) {
      const std::optional<uint32_t> prev = cuts.empty() ? std::nullopt : std::optional<uint32_t>(cuts.back().n);
      n = kStandIns[si % std::size(kStandIns)];
      ++si;
      if (prev && n == *prev) {
        n = kStandIns[si % std::size(kStandIns)];
        ++si;
      }
    } else if (!AutocutKeep(n)) {
      continue;
    }
    cuts.push_back({t, length, n});
  }
  std::vector<Cam> out;
  for (size_t i = 0; i < cuts.size(); ++i) {
    const int64_t l = i + 1 < cuts.size() ? cuts[i + 1].t - cuts[i].t : FrameMs(cuts[i].length);
    out.push_back({uint32_t(cuts[i].t), uint32_t(std::min<int64_t>(l, 0xFFFF)), cuts[i].n});
  }
  return out;
}

// The camera notes of GH Metallica's songs in the round (its Forum's and Meadowlands' stage has four sides, each with its
// own cameras: cameras_Side_A to _D; Battery, Creeping Death, For Whom The Bell Tolls, Master of Puppets, Seek & Destroy,
// The Unforgiven) as notes of our own, kSideCameraFirst + 5 * side + shot: the game's map has other shots under some of
// the disc's numbers (57, the front of the stage; 60, across it; 62 to 69), and nothing under the rest. The game's side
// takes ours to the round stage's own cameras, or to a fixed shot in a venue without one. Not to the member's close-up of
// every venue: it stands at a distance from where the member starts, and in these songs the capture moves the band from
// the middle of the stage, so the camera ended on the member (Kirk's neck over the whole screen in The Unforgiven).
// By the disc's own map (CameraCuts_NoteMapping), a note without a side's camera as it is.
std::unordered_map<uint32_t, uint32_t> SideCameraNotes(const QbGlobals& disc) {
  // In the order the game's side reads them (GHWoRRecomp's imported_round_camera).
  const uint32_t shots[kSideShots] = {K("Singer_CU"), K("Guitarist_CU"), K("Bassist_CU"), K("mid"), K("audience")};
  const std::string sides = "cameras_Side_";
  std::unordered_map<uint32_t, uint32_t> out;
  const ValuePtr map = disc.FirstData(K("CameraCuts_NoteMapping"));
  for (const ValuePtr& e : map ? map->elems : std::vector<ValuePtr>()) {
    const qb::Comp* p = e && !e->ref ? Last(e->comps, K("params")) : nullptr;
    const auto note = e && !e->ref ? WordOf(Last(e->comps, K("MidiNote"))) : std::nullopt;
    if (!note || !p || !p->v || p->v->ref) continue;
    const qb::Comp* prefix = Last(p->v->comps, K("prefix"));  // a string
    const auto name = WordOf(Last(p->v->comps, K("name")));
    if (!prefix || !prefix->v) continue;
    const std::string array(prefix->v->str.begin(), prefix->v->str.end());
    if (array.rfind(sides, 0) != 0 || array.size() <= sides.size()) continue;
    const uint32_t side = uint32_t(array[sides.size()]) - 'A';
    if (side >= 4) continue;
    for (uint32_t shot = 0; shot < kSideShots; ++shot)
      if (name == shots[shot]) out[*note] = kSideCameraFirst + kSideShots * side + shot;
  }
  return out;
}

const uint32_t kCamNote = K("gh5_camera_note"), kActorLoops = K("gh5_actor_loops");
const uint32_t kActorLoopLists = K("gh6_actor_loops");

// ghm_song._actor_loops.
Bytes ActorLoops(const std::string& sex) {
  std::vector<uint32_t> w;
  auto member = [&](const char* pak, const char* st) {
    for (uint32_t x : {K(pak), K(st), K("guitarist_finger_anims_car_" + sex), K("fret_anims_rocker"),
                       K("CAR_" + sex + "_normal"), K("facial_anims_" + sex + "_rocker")}) {
      w.push_back(x);
    }
  };
  for (size_t i = 0; i < 3; ++i) {
    member(i < 2 ? "l_guit_jeffs_lowkey_anims" : "l_sing_jeffs_lowkey_anims",
           i < 2 ? "L_GUIT_JeffS_Lowkey_anims_set" : "L_SING_JeffS_Lowkey_anims_set");
  }
  member("l_guit_jeffs_lowkey_anims", "L_GUIT_JeffS_Lowkey_anims_set");
  for (uint32_t x : {K("L_DRUM_Loops_Standard_anims"), 0xFD6E3D97u, K("facial_anims_" + sex + "_rocker")}) w.push_back(x);
  Bytes out;
  for (uint32_t x : w) A32(out, x);
  return out;
}

// The record of Warriors of Rock's own songs: the animations to load for each of the band (guitarist, bassist, singer,
// second guitarist, drummer), fifty names at most; a loop, then its cameras'. The song's band_playloop events play them.
constexpr size_t kListedLoops = 50;  // the names a member has room for
int LoopCameras(size_t who) { return who == 2 ? 2 : 3; }  // the singer's loops have two
Bytes ActorLoopLists(const std::string& sex, const std::array<std::array<std::vector<std::string>, 2>, 3>& loops) {
  Bytes out;
  for (size_t who = 0; who < 5; ++who) {
    std::vector<uint32_t> names;
    if (who < 3) {
      const int cameras = LoopCameras(who);
      for (const std::string& loop : loops[who][sex == "female" ? 1 : 0]) {
        if (names.size() + 1 + size_t(cameras) > kListedLoops) break;
        names.push_back(K(loop));
        for (int c = 1; c <= cameras; ++c) names.push_back(K(loop + "_c0" + std::to_string(c)));
      }
    }
    names.resize(kListedLoops, 0);
    for (uint32_t n : names) A32(out, n);
  }
  return out;
}

void AppendCam(Bytes& out, const Cam& c) {
  A32(out, c.t);
  A16(out, c.length);
  A8(out, c.note);
}

// ghm_song.song_anim_structs (GH Smash Hits): the disc song scripts'
// car_<sex>_anim_struct_<key> as sex -> member -> field -> its word. Its members (guitar, Bass, Vocals, drum) name
// GH5-family loop sets WoR has.
using AnimStructs = std::map<std::string, std::map<uint32_t, std::map<uint32_t, uint32_t>>>;
AnimStructs SongAnimStructs(const Bytes& scripts, const std::string& key) {
  AnimStructs out;
  const std::vector<QbItem> items = Items(scripts);
  for (const char* sex : {"male", "female"}) {
    for (const QbItem& it : items) {
      if (it.key != K(std::string("car_") + sex + "_anim_struct_" + key) || it.type != 0x0A) continue;
      const ValuePtr v = Decode(scripts, it);
      auto& members = out[sex];
      members.clear();
      for (const qb::Comp& m : v ? v->comps : std::vector<qb::Comp>()) {
        auto& fields = members[m.name];
        for (const qb::Comp& f : m.v ? m.v->comps : std::vector<qb::Comp>()) fields[f.name] = f.v ? f.v->word : 0;
      }
    }
  }
  return out;
}

// ghm_song.perf_file. structs (SongAnimStructs; GH Smash Hits): the guitar, bass and vocals members take the song's
// own sets (pak, anim_set and the anim fields it names; the rest stays ActorLoops'), plain and _alt alike.
// `side_notes`: SideCameraNotes.
Bytes PerfFile(const Mid& a, const std::string& key, const std::string& dlc, const AnimStructs* structs,
               const std::unordered_map<uint32_t, uint32_t>& side_notes) {
  const auto v = a.Words(key + "_cameras_notes");
  std::vector<Cam> notes;
  for (size_t i = 0; i + 1 < v.size(); i += 2) notes.push_back({v[i], v[i + 1] & 0xFFFF, (v[i + 1] >> 16) & 0xFF});
  if (v.size() % 2) throw Failure("a camera notes array of an odd length");
  for (Cam& c : notes)
    if (const auto it = side_notes.find(c.note); it != side_notes.end()) c.note = it->second;
  const std::vector<Cam> cuts = Autocut(notes);
  Bytes out;
  for (uint32_t x : {0x40A001A3u, K(dlc), 6u, K("perf"), 0x0930B9AEu, 0x6Cu, 0u}) A32(out, x);
  A32(out, K("autocutcameras"));
  A32(out, uint32_t(cuts.size()));
  A32(out, kCamNote);
  for (const Cam& c : cuts) AppendCam(out, c);
  A32(out, K("momentcameras"));
  A32(out, 0);
  A32(out, kCamNote);
  for (auto [sex, alt] : {std::pair{"female", ""}, std::pair{"female", "alt_"}, std::pair{"male", ""},
                          std::pair{"male", "alt_"}}) {
    A32(out, K(std::string("car_") + sex + "_" + alt + "anim_struct_" + dlc));
    A32(out, 1);
    A32(out, kActorLoops);
    Bytes rec = ActorLoops(sex);
    if (structs) {
      static const char* const kFields[] = {"pak", "anim_set", "finger_anims", "fret_anims", "strum_anims",
                                            "facial_anims"};
      static const std::pair<const char*, int> kSlots[] = {{"guitar", 0}, {"bass", 6}, {"vocals", 12}};
      auto s = structs->find(sex);
      for (const auto& [mem, at] : kSlots) {
        if (s == structs->end()) break;
        auto m = s->second.find(K(mem));
        if (m == s->second.end()) continue;
        auto set = m->second.find(K("anim_set"));
        if (set == m->second.end() || !set->second) continue;
        for (int i = 0; i < 6; ++i) {
          auto f = m->second.find(K(kFields[i]));
          if (f == m->second.end()) continue;
          for (int b = 0; b < 4; ++b) rec[size_t(at + i) * 4 + b] = uint8_t(f->second >> (24 - 8 * b));
        }
      }
    }
    Append(out, rec);
  }
  return out;
}

// --- the anims (ska19a.py, build_mocap_test.drum_to_wor) --------------------------------------------------------------

struct RotKey {
  uint32_t t;
  double q[4];
};
struct TransKey {
  double t;  // a float32's value
  double v[3];
};
struct SkaKeys {
  int bones = 0;
  std::map<int, std::vector<RotKey>> rot;
  std::map<int, std::vector<TransKey>> trans;
  std::map<int, size_t> qoff, toff;
};

// ska19a.read.
SkaKeys ReadSkaKeys(Span d) {
  SkaKeys a;
  const int nb = H(d, 0x2C);
  a.bones = nb;
  const uint32_t q0 = W(d, 0x78), t0 = W(d, 0x7C), qs = W(d, 0x80), ts = W(d, 0x84);
  std::vector<uint16_t> qsz(nb), tsz(nb);
  for (int i = 0; i < nb; ++i) qsz[i] = H(d, qs + 2 * size_t(i));
  for (int i = 0; i < nb; ++i) tsz[i] = H(d, ts + 2 * size_t(i));
  size_t at = q0;
  for (int i = 0; i < nb; ++i) {
    if (!qsz[i]) continue;
    a.qoff[i] = at;
    auto& keys = a.rot[i];
    for (size_t j = 0; j < qsz[i] / 8u; ++j) {
      const size_t k = at + 8 * j;
      RotKey r;
      r.t = H(d, k);
      const double x = int16_t(H(d, k + 2)) / 32767.0, y = int16_t(H(d, k + 4)) / 32767.0,
                   z = int16_t(H(d, k + 6)) / 32767.0;
      r.q[0] = x;
      r.q[1] = y;
      r.q[2] = z;
      r.q[3] = std::sqrt(std::max(0.0, 1.0 - x * x - y * y - z * z));
      keys.push_back(r);
    }
    at += (size_t(qsz[i]) + 15) & ~size_t(15);
  }
  at = t0;
  for (int i = 0; i < nb; ++i) {
    if (!tsz[i]) continue;
    a.toff[i] = at;
    auto& keys = a.trans[i];
    for (size_t j = 0; j < tsz[i] / 16u; ++j) {
      const size_t k = at + 16 * j;
      keys.push_back({double(F(d, k)), {double(F(d, k + 4)), double(F(d, k + 8)), double(F(d, k + 12))}});
    }
    at += tsz[i];
  }
  return a;
}

// ska19a.at_time: linear between keys, rotations nlerp.
std::array<double, 4> AtTime(const std::vector<RotKey>& keys, double t) {
  auto get = [](const RotKey& k) { return std::array<double, 4>{k.q[0], k.q[1], k.q[2], k.q[3]}; };
  if (t <= keys.front().t) return get(keys.front());
  for (size_t i = 0; i + 1 < keys.size(); ++i) {
    const double ta = keys[i].t, tb = keys[i + 1].t;
    if (ta <= t && t <= tb) {
      const double f = tb == ta ? 0.0 : (t - ta) / (tb - ta);
      auto a = get(keys[i]), b = get(keys[i + 1]);
      double dot = 0;
      for (int k = 0; k < 4; ++k) dot += a[k] * b[k];
      if (dot < 0)
        for (double& x : b) x = -x;
      std::array<double, 4> v;
      for (int k = 0; k < 4; ++k) v[k] = a[k] + (b[k] - a[k]) * f;
      double s = 0;
      for (double x : v) s += x * x;
      double n = std::sqrt(s);
      if (n == 0) n = 1.0;
      for (double& x : v) x /= n;
      return v;
    }
  }
  return get(keys.back());
}
std::array<double, 3> AtTime(const std::vector<TransKey>& keys, double t) {
  auto get = [](const TransKey& k) { return std::array<double, 3>{k.v[0], k.v[1], k.v[2]}; };
  if (t <= keys.front().t) return get(keys.front());
  for (size_t i = 0; i + 1 < keys.size(); ++i) {
    const double ta = keys[i].t, tb = keys[i + 1].t;
    if (ta <= t && t <= tb) {
      const double f = tb == ta ? 0.0 : (t - ta) / (tb - ta);
      std::array<double, 3> v;
      for (int k = 0; k < 3; ++k) v[k] = keys[i].v[k] + (keys[i + 1].v[k] - keys[i].v[k]) * f;
      return v;
    }
  }
  return get(keys.back());
}

using M3 = std::array<std::array<double, 3>, 3>;

// gh3_to_wor.qmat.
M3 QMat(const std::array<double, 4>& q) {
  const double x = q[0], y = q[1], z = q[2], w = q[3];
  return {{{1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)},
           {2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)},
           {2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)}}};
}
M3 Mul(const M3& a, const M3& b) {
  M3 r{};
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j) r[i][j] = a[i][0] * b[0][j] + a[i][1] * b[1][j] + a[i][2] * b[2][j];
  return r;
}
// A row vector times a matrix.
std::array<double, 3> RowMul(const std::array<double, 3>& v, const M3& m) {
  std::array<double, 3> r;
  for (int j = 0; j < 3; ++j) r[j] = v[0] * m[0][j] + v[1] * m[1][j] + v[2] * m[2][j];
  return r;
}
// gh3_to_wor.mat_q.
std::array<double, 4> MatQ(const M3& R) {
  const double t = R[0][0] + R[1][1] + R[2][2];
  double s, w, x, y, z;
  if (t > 0) {
    s = std::sqrt(t + 1) * 2;
    w = s / 4;
    x = (R[2][1] - R[1][2]) / s;
    y = (R[0][2] - R[2][0]) / s;
    z = (R[1][0] - R[0][1]) / s;
  } else if (R[0][0] > R[1][1] && R[0][0] > R[2][2]) {
    s = std::sqrt(1 + R[0][0] - R[1][1] - R[2][2]) * 2;
    w = (R[2][1] - R[1][2]) / s;
    x = s / 4;
    y = (R[0][1] + R[1][0]) / s;
    z = (R[0][2] + R[2][0]) / s;
  } else if (R[1][1] > R[2][2]) {
    s = std::sqrt(1 + R[1][1] - R[0][0] - R[2][2]) * 2;
    w = (R[0][2] - R[2][0]) / s;
    x = (R[0][1] + R[1][0]) / s;
    y = s / 4;
    z = (R[1][2] + R[2][1]) / s;
  } else {
    s = std::sqrt(1 + R[2][2] - R[0][0] - R[1][1]) * 2;
    w = (R[1][0] - R[0][1]) / s;
    x = (R[0][2] + R[2][0]) / s;
    y = (R[1][2] + R[2][1]) / s;
    z = s / 4;
  }
  std::array<double, 4> q{x, y, z, w};
  if (w < 0)
    for (double& c : q) c = -c;
  return q;
}

constexpr int kSticks[2][2] = {{112, 126}, {113, 127}};

struct DrumBinds {
  std::map<int, std::array<double, 3>> wt, wor;
};

void PutF32(Bytes& b, size_t at, double x) {
  const float f = float(x);
  if (std::isinf(f) && !std::isinf(x)) throw Failure("a float too large to pack");
  uint32_t u;
  std::memcpy(&u, &f, 4);
  Put32(b, at, u);
}

// A drummer's capture made on a World Tour-era drummer skeleton, for WoR's (build_mocap_test.drum_to_wor). There the
// sticks are the root's and the hands' targets hang from them; in WoR the targets are the root's, the hands follow
// them and the sticks hang from the hands. So a target's keys are its place in the world and a stick's its place under
// the hand: in place, at the keys' own times, where the two have the same number. Where one has fewer, each gets the
// times it moves at in WoR: in World Tour's captures the target stands still on its stick with two keys, and WoR's
// drummer kept his hands where they began; in a few of GH Metallica's it is the stick, which left the hand. nullopt
// without the four tracks.
std::optional<Bytes> DrumToWor(Span d, const DrumBinds& binds) {
  const SkaKeys a = ReadSkaKeys(d);
  for (const auto& s : kSticks)
    for (int b : s)
      if (!a.rot.count(b) || !a.trans.count(b)) return std::nullopt;
  Bytes out(d.begin(), d.end());
  auto put_q = [](Bytes& to, size_t at, uint32_t t, std::array<double, 4> q) {
    if (q[3] < 0)
      for (double& c : q) c = -c;
    int v[3];
    for (int k = 0; k < 3; ++k) v[k] = int(std::max(-32767.0, std::min(32767.0, std::nearbyint(q[k] * 32767))));
    Put16(to, at, t);
    Put16(to, at + 2, uint16_t(int16_t(v[0])));
    Put16(to, at + 4, uint16_t(int16_t(v[1])));
    Put16(to, at + 6, uint16_t(int16_t(v[2])));
  };
  auto put_t = [](Bytes& to, size_t at, double t, const std::array<double, 3>& v) {
    PutF32(to, at, t);
    for (int c = 0; c < 3; ++c) PutF32(to, at + 4 + 4 * c, v[c]);
  };
  std::map<int, Bytes> rot, trans;  // the tracks with other keys than the file's
  for (const auto& s : kSticks) {
    const int stick = s[0], slave = s[1];
    const auto& st_rot = a.rot.at(stick);
    const auto& st_tr = a.trans.at(stick);
    const auto& sl_rot = a.rot.at(slave);
    const auto& sl_tr = a.trans.at(slave);
    const auto& wt_stick = binds.wt.at(stick);
    const auto& wt_slave = binds.wt.at(slave);
    const auto& wor_slave = binds.wor.at(slave);
    const auto& wor_stick = binds.wor.at(stick);
    auto target_q = [&](double t) { return MatQ(Mul(QMat(AtTime(sl_rot, t)), QMat(AtTime(st_rot, t)))); };
    auto target_t = [&](double t) {
      const auto on_stick = AtTime(sl_tr, t), tr = AtTime(st_tr, t);
      std::array<double, 3> base;
      for (int c = 0; c < 3; ++c) base[c] = wt_slave[c] + on_stick[c];
      auto pos = RowMul(base, QMat(AtTime(st_rot, t)));
      for (int c = 0; c < 3; ++c) pos[c] = pos[c] + (wt_stick[c] + tr[c]) - wor_slave[c];
      return pos;
    };
    auto stick_q = [&](double t) {
      const auto qs = AtTime(sl_rot, t);
      return std::array<double, 4>{-qs[0], -qs[1], -qs[2], qs[3]};
    };
    auto stick_t = [&](double t) {
      const auto tr = AtTime(sl_tr, t);
      std::array<double, 3> ts;
      for (int c = 0; c < 3; ++c) ts[c] = -(wt_slave[c] + tr[c]);
      const M3 m = QMat(AtTime(sl_rot, t));
      M3 mt;
      for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c) mt[r][c] = m[c][r];
      auto local = RowMul(ts, mt);
      for (int c = 0; c < 3; ++c) local[c] -= wor_stick[c];
      return local;
    };
    if (sl_rot.size() != st_rot.size() || sl_tr.size() != st_tr.size() || sl_rot.size() != sl_tr.size()) {
      std::set<double> on_stick, all;  // the times the target moves on its stick, and those either moves
      for (const RotKey& k : sl_rot) on_stick.insert(k.t);
      const std::set<double> stick_turns = on_stick;
      for (const TransKey& k : sl_tr) on_stick.insert(k.t);
      all = on_stick;
      for (const RotKey& k : st_rot) all.insert(k.t);
      std::set<uint32_t> turns;
      for (double t : all) turns.insert(uint32_t(std::lround(t)));
      for (const TransKey& k : st_tr) all.insert(k.t);
      if (all.size() * 16 <= 0xFFFF) {
        Bytes& target_rot = rot[slave] = Bytes(turns.size() * 8);
        Bytes& target_trans = trans[slave] = Bytes(all.size() * 16);
        Bytes& stick_rot = rot[stick] = Bytes(stick_turns.size() * 8);
        Bytes& stick_trans = trans[stick] = Bytes(on_stick.size() * 16);
        size_t at = 0;
        for (uint32_t t : turns) put_q(target_rot, std::exchange(at, at + 8), t, target_q(t));
        at = 0;
        for (double t : all) put_t(target_trans, std::exchange(at, at + 16), t, target_t(t));
        at = 0;
        for (double t : stick_turns) put_q(stick_rot, std::exchange(at, at + 8), uint32_t(t), stick_q(t));
        at = 0;
        for (double t : on_stick) put_t(stick_trans, std::exchange(at, at + 16), t, stick_t(t));
        continue;
      }
    }
    for (size_t j = 0; j < sl_rot.size(); ++j) put_q(out, a.qoff.at(slave) + 8 * j, sl_rot[j].t, target_q(sl_rot[j].t));
    for (size_t j = 0; j < sl_tr.size(); ++j) put_t(out, a.toff.at(slave) + 16 * j, sl_tr[j].t, target_t(sl_tr[j].t));
    for (size_t j = 0; j < st_rot.size(); ++j) put_q(out, a.qoff.at(stick) + 8 * j, st_rot[j].t, stick_q(st_rot[j].t));
    for (size_t j = 0; j < st_tr.size(); ++j) put_t(out, a.toff.at(stick) + 16 * j, st_tr[j].t, stick_t(st_tr[j].t));
  }
  if (!rot.empty()) return venue_wt::WithTracks(out, rot, trans);
  return out;
}

// --- build_mocap_test: the song pak with the capture ------------------------------------------------------------------

const uint32_t kAnims = K("anims"), kNone = K("none"), kDrummer = K("drummer"), kScr = K("scr"), kTime = K("time"),
               kParams = K("params");

// A name's key with `tail` after it, from the name's own key.
uint32_t KeyWith(uint32_t key, std::string_view tail) {
  for (const char c : tail) {
    key ^= uint8_t(c);
    for (int i = 0; i < 8; ++i) key = key & 1 ? key >> 1 ^ 0xEDB88320u : key >> 1;
  }
  return key;
}

// The song scripts' clips: {clip: [(member, anim)]} of the anims that are names (drummer_anims, band_anims, the
// clips' members of scriptevents_with_clips).
struct ClipMember {
  uint32_t member, anim;
  uint8_t type;
};
std::vector<std::pair<uint32_t, std::vector<ClipMember>>> ClipAnims(Span scripts) {
  std::vector<std::pair<uint32_t, std::vector<ClipMember>>> out;
  for (const QbItem& it : Items(scripts)) {
    if (it.type != 0x0A) continue;
    const ValuePtr v = Decode(scripts, it);
    for (const qb::Comp& c : v->comps) {
      if (c.name == kAnims && c.type == 0x0A) {
        std::vector<ClipMember> ms;
        for (const qb::Comp& m : c.v->comps) ms.push_back({m.name, IsWord(m.type, *m.v) ? m.v->word : 0, m.type});
        out.emplace_back(it.key, std::move(ms));
      }
    }
  }
  return out;
}

// build_mocap_test.drummer_anims.
std::set<uint32_t> DrummerAnims(Span scripts) {
  std::set<uint32_t> out;
  for (const auto& [clip, ms] : ClipAnims(scripts))
    for (const ClipMember& m : ms)
      if (m.type == 0x0D && m.member == kDrummer && m.anim != kNone) out.insert(m.anim);
  return out;
}

// build_mocap_test.band_anims: {anim: its member}, the first member kept.
std::unordered_map<uint32_t, uint32_t> BandAnims(Span scripts) {
  std::unordered_map<uint32_t, uint32_t> out;
  for (const auto& [clip, ms] : ClipAnims(scripts))
    for (const ClipMember& m : ms)
      if (m.type == 0x0D && m.member != kDrummer) out.emplace(m.anim, m.member);
  return out;
}

// build_mocap_test.singer_plays_guitar.
bool SingerPlaysGuitar(Span scripts) {
  for (const QbItem& it : Items(scripts)) {
    if (it.type != 0x0A) continue;
    const ValuePtr v = Decode(scripts, it);
    for (const qb::Comp& c : v->comps) {
      if (c.name != K("arms") || c.type != 0x0A) continue;
      for (const qb::Comp& m : c.v->comps) {
        if (m.name == K("vocalist") && m.type == 0x0A) {
          for (const qb::Comp& f : m.v->comps) {
            if ((f.name == K("chord") || f.name == K("fret")) && WordOf(&f) == K("on")) return true;
          }
        }
      }
    }
  }
  return false;
}

// build_mocap_test.singer_plays_bass.
bool SingerPlaysBass(Span scripts) {
  const uint32_t bass[] = {K("CAR_Male_Bass_Strums"), K("CAR_Female_Bass_Strums"), K("CAR_Male_Bass"),
                           K("CAR_Female_Bass")};
  for (const QbItem& it : Items(scripts)) {
    if (it.type != 0x0A) continue;
    const ValuePtr v = Decode(scripts, it);
    for (const qb::Comp& c : v->comps) {
      if (c.name == K("rhythm") && c.type == 0x0A) {
        for (const qb::Comp& f : c.v->comps) {
          const auto w = WordOf(&f);
          if (f.name == K("strum_anims") && w && std::find(std::begin(bass), std::end(bass), *w) != std::end(bass)) {
            return true;
          }
        }
      }
    }
  }
  return false;
}

// GH Metallica's singers who play (James, Lemmy) sing in captures whose left hand holds its fingers open: with a clip's
// `chord` on the game adds its poses of a hand on the neck, one a note of the part he plays (SingerFingers). WoR has no
// such layer: `chord` puts a pose of its own of the whole hand, made for another place of the palm, and with the hand
// where the capture has it the thumb came out through the neck. The poses are added here to the anims and those clips
// get `chord` off, which leaves the fingers to the anim. The anims every clip of the song uses so, by the singer only.
std::set<uint32_t> SingerChordAnims(Span scripts) {
  std::set<uint32_t> with, without;
  for (const QbItem& it : Items(scripts)) {
    if (it.type != 0x0A) continue;
    const ValuePtr v = Decode(scripts, it);
    const qb::Value* anims = nullptr;
    bool chord = false, slave = false;
    for (const qb::Comp& c : v->comps) {
      if (c.type != 0x0A || !c.v) continue;
      if (c.name == kAnims) anims = c.v.get();
      if (c.name != K("arms")) continue;
      for (const qb::Comp& m : c.v->comps) {
        if (m.name != K("vocalist") || m.type != 0x0A) continue;
        for (const qb::Comp& f : m.v->comps) {
          if (f.name == K("chord")) chord = WordOf(&f) == K("on");
          if (f.name == K("ik_targetl")) slave = WordOf(&f) == K("slave");
        }
      }
    }
    if (!anims) continue;
    for (const qb::Comp& m : anims->comps) {
      const auto anim = WordOf(&m);
      if (!anim || *anim == kNone) continue;
      (m.name == K("vocalist") && chord && slave ? with : without).insert(*anim);
    }
  }
  for (uint32_t a : without) with.erase(a);
  return with;
}

// The song scripts with `chord` off for the singer in the clips of `anims`.
Bytes SingerChordsOff(Span scripts, const std::set<uint32_t>& anims) {
  const uint32_t fk = FileKey(scripts);
  std::vector<OutItem> items = ghqb::ReadQbItems(scripts, fk);
  for (OutItem& it : items) {
    if (it.type != 0x0A) continue;
    bool ours = false;
    for (const qb::Comp& c : it.value->comps) {
      if (c.name != kAnims || c.type != 0x0A) continue;
      for (const qb::Comp& m : c.v->comps) {
        const auto anim = WordOf(&m);
        ours = ours || (m.name == K("vocalist") && anim && anims.count(*anim));
      }
    }
    if (!ours) continue;
    std::vector<qb::Comp> clip = it.value->comps;
    for (qb::Comp& c : clip) {
      if (c.name != K("arms") || c.type != 0x0A) continue;
      std::vector<qb::Comp> arms = c.v->comps;
      for (qb::Comp& m : arms) {
        if (m.name != K("vocalist") || m.type != 0x0A) continue;
        std::vector<qb::Comp> fields = m.v->comps;
        for (qb::Comp& f : fields)
          if (f.name == K("chord")) f = C(f.type, f.name, WordV(K("off")));
        m = C(m.type, m.name, StructV(std::move(fields)));
      }
      c = C(c.type, c.name, StructV(std::move(arms)));
    }
    it.value = StructV(std::move(clip));
  }
  return MakeQb(fk, items);
}

// build_mocap_test.anim_frames: each anim's length in frames, by its name (the last of a name).
std::unordered_map<uint32_t, int> AnimFrames(const std::vector<Entry>& anims) {
  std::unordered_map<uint32_t, int> out;
  for (const Entry& e : anims) {
    if (e.kind == kSka) out[e.name] = venue_wt::SkaFrames(e.data);
  }
  return out;
}

// GH Metallica's kit notes that move a cymbal or the hi-hat (build_mocap_test.KIT_NOTES).
constexpr uint32_t kKitNotes[] = {78, 79, 80, 81, 82, 84, 85};

ValuePtr EventV(uint32_t time, uint32_t scr, ValuePtr params) {
  std::vector<qb::Comp> c{C(0x01, kTime, WordV(time)), C(0x0D, kScr, WordV(scr))};
  if (params) c.push_back(C(0x0A, kParams, std::move(params)));
  return StructV(std::move(c));
}

// build_mocap_test.ghm_kit_events.
std::vector<ValuePtr> KitEvents(const std::vector<Entry>& disc, const std::string& stem) {
  const Bytes* mid = FileOf(disc, K("songs\\" + Lower(stem) + ".mid.qb"));
  if (!mid) return {};
  const uint32_t want = K(Lower(stem) + "_drums_notes");
  std::vector<ValuePtr> events;
  for (const QbItem& it : Items(*mid)) {
    if (it.key != want) continue;
    const ValuePtr v = Decode(*mid, it);
    const auto& el = v->elems;
    for (size_t i = 0; i + 1 < el.size(); i += 2) {
      const uint32_t t = el[i]->word, w = el[i + 1]->word;
      const uint32_t note = (w >> 16) & 0xFF;
      if (std::find(std::begin(kKitNotes), std::end(kKitNotes), note) != std::end(kKitNotes)) {
        events.push_back(EventV(t, K("imported_kit_note"), StructV({C(0x01, K("note"), WordV(note))})));
      }
    }
    break;
  }
  return events;
}

// A .perf's camera sections: {key: notes} up to the first other section.
struct PerfCams {
  std::map<uint32_t, std::vector<Cam>> notes;
  std::map<uint32_t, std::pair<size_t, uint32_t>> where;  // key -> (section's place, count)
};
PerfCams ReadPerfCams(Span d) {
  PerfCams p;
  const uint32_t count = W(d, 8);
  size_t at = 0x1C;
  for (uint32_t i = 0; i < count; ++i) {
    const uint32_t key = W(d, at), n = W(d, at + 4), ty = W(d, at + 8);
    if (ty != kCamNote) break;
    std::vector<Cam> v;
    for (uint32_t j = 0; j < n; ++j) {
      const size_t k = at + 12 + 7 * size_t(j);
      if (k + 7 > d.size()) throw Failure("a .perf past its end");
      v.push_back({W(d, k), H(d, k + 4), d[k + 6]});
    }
    p.notes[key] = std::move(v);
    p.where[key] = {at, n};
    at += 12 + 7 * size_t(n);
  }
  return p;
}

// build_mocap_test.perf_cut_times.
std::vector<uint32_t> PerfCutTimes(Span d) {
  const PerfCams p = ReadPerfCams(d);
  std::vector<Cam> autos, mom;
  if (auto it = p.notes.find(K("autocutcameras")); it != p.notes.end()) autos = it->second;
  if (auto it = p.notes.find(K("momentcameras")); it != p.notes.end()) {
    for (const Cam& m : it->second)
      if ((m.note >= 3 && m.note <= 6) || (m.note >= 90 && m.note <= 99)) mom.push_back(m);
  }
  std::vector<uint32_t> cuts;
  size_t ai = 0, mi = 0;
  while (ai < autos.size()) {
    if (mi < mom.size() && mom[mi].t <= autos[ai].t) {
      const int64_t t = mom[mi].t, length = mom[mi].length;
      cuts.push_back(uint32_t(t));
      ++mi;
      while (ai < autos.size() && int64_t(autos[ai].t) < t + length - 100) ++ai;
    } else {
      cuts.push_back(autos[ai].t);
      ++ai;
    }
  }
  return cuts;
}

// build_mocap_test.moments_to_next_cut.
std::vector<Cam> MomentsToNextCut(const std::vector<uint32_t>& autos, const std::vector<Cam>& moments) {
  std::vector<Cam> out;
  size_t ai = 0;
  for (size_t mi = 0; mi < moments.size(); ++mi) {
    const int64_t t = moments[mi].t;
    int64_t length = moments[mi].length;
    const int64_t end = t + length - 100;
    while (ai < autos.size() && int64_t(autos[ai]) < end) ++ai;
    std::optional<int64_t> nxt;
    if (ai < autos.size()) nxt = autos[ai];
    if (mi + 1 < moments.size() && (!nxt || int64_t(moments[mi + 1].t) <= *nxt)) nxt = moments[mi + 1].t;
    if (nxt && *nxt > t + length) length = std::min<int64_t>(*nxt - t, 0xFFFF);
    out.push_back({uint32_t(t), uint32_t(length), moments[mi].note});
  }
  return out;
}

// build_mocap_test.perf_with_moments: (the .perf entry's full key, the new .perf), or nullopt.
std::optional<std::pair<uint32_t, Bytes>> PerfWithMoments(const std::vector<Entry>& song, const std::string& dlc) {
  const Entry* pe = nullptr;
  for (const Entry& e : song)
    if (e.kind == kPerf) {
      pe = &e;
      break;
    }
  if (!pe) return std::nullopt;
  const Bytes& d = pe->data;
  const PerfCams p = ReadPerfCams(d);
  auto mw = p.where.find(K("momentcameras"));
  if (mw == p.where.end()) return std::nullopt;
  const Bytes* mid = FileOf(song, K("songs\\" + dlc + ".mid.qb"));
  if (!mid) throw Failure("the song pak without its .mid.qb");
  ValuePtr cam;
  int found = 0;
  for (const QbItem& it : Items(*mid)) {
    if (it.key == K(dlc + "_cameras_notes")) {
      cam = Decode(*mid, it);
      ++found;
    }
  }
  if (found != 1) throw Failure("the .mid.qb's camera notes not found once");
  std::vector<Cam> moments;
  const auto& el = cam->elems;
  for (size_t i = 0; i + 1 < el.size() + 1 && i < el.size(); i += 2) {
    if (i + 1 >= el.size()) throw Failure("a camera notes array of an odd length");
    const uint32_t w = el[i + 1]->word, n = (w >> 16) & 0xFF;
    if ((n >= 3 && n <= 6) || (n >= 90 && n <= 99)) moments.push_back({el[i]->word, w & 0xFFFF, n});
  }
  auto by = [](const Cam& a, const Cam& b) { return std::tie(a.t, a.length, a.note) < std::tie(b.t, b.length, b.note); };
  std::sort(moments.begin(), moments.end(), by);
  std::vector<uint32_t> autos;
  if (auto it = p.notes.find(K("autocutcameras")); it != p.notes.end())
    for (const Cam& c : it->second) autos.push_back(c.t);
  std::vector<Cam> snapped;
  for (const Cam& m : moments) {
    int64_t near = m.t;
    if (!autos.empty()) {
      near = autos[0];
      for (uint32_t x : autos)
        if (std::llabs(int64_t(x) - m.t) < std::llabs(near - int64_t(m.t))) near = x;
    }
    snapped.push_back({std::llabs(near - int64_t(m.t)) <= 100 ? uint32_t(near) : m.t, m.length, m.note});
  }
  std::sort(snapped.begin(), snapped.end(), by);
  const std::vector<Cam> mom = MomentsToNextCut(autos, snapped);
  const auto [sec, n] = mw->second;
  Bytes out(d.begin(), d.begin() + sec);
  A32(out, K("momentcameras"));
  A32(out, uint32_t(mom.size()));
  A32(out, kCamNote);
  for (const Cam& c : mom) AppendCam(out, c);
  out.insert(out.end(), d.begin() + sec + 12 + 7 * size_t(n), d.end());
  return std::pair{pe->full, std::move(out)};
}

// build_mocap_test.one_pulse_a_shot.
std::vector<ValuePtr> OnePulseAShot(const std::vector<ValuePtr>& events, const std::vector<uint32_t>& cuts) {
  std::vector<ValuePtr> kept;
  std::set<int64_t> shots;
  const uint32_t pulse = K("CameraCutsEffect_FOVPulse");
  for (const ValuePtr& ev : events) {
    if (WordOf(First(ev->comps, kScr)) == pulse) {
      const uint32_t t = WordOf(First(ev->comps, kTime)).value_or(0);
      const int64_t shot = int64_t(std::upper_bound(cuts.begin(), cuts.end(), t) - cuts.begin()) - 1;
      if (shots.count(shot)) continue;
      shots.insert(shot);
    }
    kept.push_back(ev);
  }
  return kept;
}

// build_mocap_test.scriptevents_with_clips: the new .perf.xml.qb; `round_flags` set when GH Metallica's
// ChangeNodeFlag events were carried.
// `own_scripts`: the performance's events that call the song's own scripts carried too (World Tour's Crazy Train,
// Mr. Crowley and Misery Business: their faces and moments).
Bytes ScripteventsWithClips(const std::vector<Entry>& song, const std::string& dlc,
                            const std::unordered_map<uint32_t, int>& frames, const std::vector<ValuePtr>& kit_events,
                            const std::vector<uint32_t>* cuts, bool& round_flags, bool own_scripts = false) {
  const Bytes* perf_xml = FileOf(song, K("songs\\" + dlc + ".perf.xml.qb"));
  const Bytes* mid = FileOf(song, K("songs\\" + dlc + ".mid.qb"));
  const Bytes* scripts = FileOf(song, K("songs\\" + dlc + "_song_scripts.qb"));
  if (!perf_xml || !mid || !scripts) throw Failure("the song pak lacks a file the clips need");
  const uint32_t fk = FileKey(*perf_xml);
  ValuePtr events;
  uint32_t ev_key = 0;
  int found = 0;
  for (const QbItem& it : Items(*perf_xml)) {
    if (it.key == K(dlc + "_scriptevents")) {
      events = Decode(*perf_xml, it);
      ev_key = it.key;
      ++found;
    }
  }
  if (found != 1) throw Failure("the scriptevents not found once");
  ValuePtr performance;
  found = 0;
  std::vector<QbItem> mid_items = Items(*mid);
  for (const QbItem& it : mid_items) {
    if (it.key == K(dlc + "_performance")) {
      performance = Decode(*mid, it);
      ++found;
    }
  }
  if (found != 1) throw Failure("the performance not found once");
  std::unordered_map<uint32_t, std::vector<std::pair<uint32_t, uint32_t>>> clip_members;
  for (const auto& [clip, ms] : ClipAnims(*scripts)) {
    std::vector<std::pair<uint32_t, uint32_t>> v;
    for (const ClipMember& m : ms)
      if (m.type == 0x0D && m.anim != kNone) v.emplace_back(m.member, m.anim);
    clip_members[clip] = std::move(v);  // the last struct of a name with anims
  }
  auto scr_of = [](const ValuePtr& ev) { return WordOf(First(ev->comps, kScr)); };
  auto time_of = [](const ValuePtr& ev) { return WordOf(First(ev->comps, kTime)); };
  std::vector<ValuePtr> out, loops;
  for (const ValuePtr& ev : events->elems) {
    if (scr_of(ev) == K("band_playloop")) {
      loops.push_back(ev);
    } else {
      out.push_back(ev);
    }
  }
  auto params_of = [](const ValuePtr& ev) -> std::string {
    const qb::Comp* p = First(ev->comps, kParams);
    if (!p || !p->v) return "";
    std::vector<std::string> parts;
    for (const qb::Comp& c : p->v->comps) parts.push_back(std::to_string(c.name) + "=" + Canon(c.type, c.v));
    std::sort(parts.begin(), parts.end());
    std::string s;
    for (const std::string& x : parts) s += x + ";";
    return s;
  };
  std::map<std::pair<uint32_t, std::string>, std::vector<uint32_t>> have_near;
  for (const ValuePtr& ev : events->elems) {
    have_near[{scr_of(ev).value_or(0), params_of(ev)}].push_back(time_of(ev).value_or(0));
  }
  auto imported_has = [&](const ValuePtr& ev) {
    auto it = have_near.find({scr_of(ev).value_or(0), params_of(ev)});
    if (it == have_near.end()) return false;
    const int64_t t = time_of(ev).value_or(0);
    auto& times = it->second;
    for (size_t i = 0; i < times.size(); ++i) {
      if (std::llabs(int64_t(times[i]) - t) <= 300) {
        times.erase(times.begin() + i);
        return true;
      }
    }
    return false;
  };
  std::vector<ValuePtr> lightshow;
  for (const QbItem& it : mid_items) {
    if (it.key == K(dlc + "_lightshow")) {
      if (it.type == 0x0C) lightshow = Decode(*mid, it)->elems;
      break;
    }
  }
  // The hands' events too: GH Van Halen's and GH Metallica's performance moves a
  // member's left hand between the capture's target and the guitar's during a clip, with the fret and chord layers,
  // and hides or shows a mic stand.
  const uint32_t extra_kinds[] = {K("Band_ChangeFacialAnims"), K("SetSongHandCamParams"), K("Band_PlayFacialAnim"),
                                  K("LightShow_SetTime"), K("Band_SetIKChainTarget"), K("Band_EnableAutoFret"),
                                  K("Band_DisableAutoFret"), K("Band_EnableAutoChords"), K("Band_DisableAutoChords"),
                                  K("Band_HideMic"), K("Band_ShowMic")};
  // The band's own: back to their loops (the discs cut many a clip there, seconds after its start), the loops' tempo, a
  // mic stand, the hands, the place. The game's scripts of these names are the discs'. One for nobody of the band (a
  // typo of the disc's: "Volcalist") is left out.
  const uint32_t band_kinds[] = {K("Band_PlayIdle"), K("Band_ForceAllToIdle"), K("Band_SetAnimTempo"),
                                 K("Band_HideMic_Stand"), K("Band_ShowMic_Stand"), K("Band_EnableAutoStrums"),
                                 K("Band_DisableAutoStrums"), K("Band_SetIKChain"), K("Band_MoveToNode"),
                                 K("Band_PlayRockinFacialAnim")};
  const uint32_t band[] = {K("guitarist"), K("bassist"), K("vocalist"), K("drummer")};
  const auto of_band = [&](const ValuePtr& ev) {
    const qb::Comp* p = First(ev->comps, kParams);
    const auto name = p && p->v ? WordOf(Last(p->v->comps, K("name"))) : std::nullopt;
    return !name || std::find(std::begin(band), std::end(band), *name) != std::end(band);
  };
  std::set<uint32_t> own;
  if (own_scripts) {
    for (const QbItem& it : Items(*scripts)) own.insert(it.key);
  }
  std::vector<ValuePtr> all = performance->elems;
  all.insert(all.end(), lightshow.begin(), lightshow.end());
  for (const ValuePtr& ev : all) {
    const auto scr = scr_of(ev);
    const auto time = time_of(ev);
    if (scr && (std::find(std::begin(extra_kinds), std::end(extra_kinds), *scr) != std::end(extra_kinds) ||
                (std::find(std::begin(band_kinds), std::end(band_kinds), *scr) != std::end(band_kinds) && of_band(ev)) ||
                own.count(*scr)) &&
        !imported_has(ev)) {
      out.push_back(ev);
    } else if (scr == K("ChangeNodeFlag")) {
      const qb::Comp* p = First(ev->comps, kParams);
      if (!p || !p->v || p->v->comps.size() != 2) throw Failure("a ChangeNodeFlag without its two parameters");
      const qb::Comp& flag = p->v->comps[0];
      const qb::Comp& value = p->v->comps[1];
      out.push_back(EventV(time.value_or(0), K("imported_round_node_flag"),
                           StructV({C(0x0D, K("flag"), flag.v), C(0x01, K("value"), value.v)})));
      round_flags = true;
    }
  }
  std::map<uint32_t, std::vector<std::array<int64_t, 2>>> spans;
  for (const ValuePtr& ev : performance->elems) {
    const auto scr = scr_of(ev);
    if (scr == K("CameraCutsEffect_FOVPulse") || scr == K("Spit_Vocalist_Small")) {
      if (!imported_has(ev)) out.push_back(ev);
    } else if (scr == K("Band_PlayClip")) {
      const qb::Comp* pc = First(ev->comps, kParams);
      if (!pc || !pc->v) throw Failure("a Band_PlayClip without parameters");
      const auto& pp = pc->v->comps;
      const uint32_t clip = WordOf(Last(pp, K("clip"))).value_or(0);
      const qb::Comp* sf = Last(pp, K("startframe"));
      const int64_t startframe = sf ? int64_t(int32_t(sf->v->word)) : 0;
      const auto mit = clip_members.find(clip);
      static const std::vector<std::pair<uint32_t, uint32_t>> kNoMembers;
      const auto& members = mit != clip_members.end() ? mit->second : kNoMembers;
      int64_t endframe;
      if (const qb::Comp* ef = Last(pp, K("endframe"))) {
        endframe = int64_t(int32_t(ef->v->word));
      } else {
        endframe = 0;
        bool any = false;
        for (const auto& [m, an] : members) {
          auto f = frames.find(an);
          const int64_t x = f != frames.end() ? f->second : 0;
          endframe = any ? std::max(endframe, x) : x;
          any = true;
        }
      }
      if (startframe < 0 || endframe < 0) throw Failure("a clip's frames out of range");
      const uint32_t time = time_of(ev).value_or(0);
      float one = 1.0f;
      uint32_t one_bits;
      std::memcpy(&one_bits, &one, 4);
      out.push_back(EventV(time, K("Band_PlayClip"),
                           StructV({C(0x0D, K("clip"), WordV(clip)), C(0x01, K("startframe"), WordV(uint32_t(startframe))),
                                    C(0x01, K("endframe"), WordV(uint32_t(endframe))),
                                    C(0x02, K("timefactor"), WordV(one_bits))})));
      for (const auto& [m, an] : members) {
        const int64_t d = std::max<int64_t>(0, endframe - startframe) * 1000;
        spans[m].push_back({time, time + (d >= 0 ? d / 30 : -((-d + 29) / 30))});
      }
    }
  }
  for (auto& [m, sp] : spans) {
    std::sort(sp.begin(), sp.end());
    for (size_t i = 0; i + 1 < sp.size(); ++i) sp[i][1] = std::min(sp[i][1], sp[i + 1][0]);
  }
  for (const ValuePtr& ev : loops) {
    const qb::Comp* p = First(ev->comps, kParams);
    std::optional<uint32_t> m;
    if (p && p->v) m = WordOf(Last(p->v->comps, K("name")));
    const int64_t t = time_of(ev).value_or(0);
    bool in_clip = false;
    if (m) {
      auto it = spans.find(*m);
      if (it != spans.end())
        for (const auto& s : it->second)
          if (s[0] <= t && t < s[1]) in_clip = true;
    }
    if (!in_clip) out.push_back(ev);
  }
  out.insert(out.end(), kit_events.begin(), kit_events.end());
  std::stable_sort(out.begin(), out.end(),
                   [&](const ValuePtr& a, const ValuePtr& b) { return time_of(a).value_or(0) < time_of(b).value_or(0); });
  if (cuts) out = OnePulseAShot(out, *cuts);
  auto arr = std::make_shared<qb::Value>(*events);
  arr->elems = std::move(out);
  return MakeQb(fk, {Item(ev_key, 0x0C, arr)});
}

// GH Metallica's band profiles -> the skeleton their default look plays on (build_mocap_test.GHM_PROFILE_SKELETONS).
constexpr std::pair<const char*, const char*> kProfileSkeletons[] = {
    {"james", "gh_rocker_male_james"},         {"kirk", "gh_rocker_male_kirk"},
    {"rob", "gh_rocker_male_rob"},             {"lemmy", "gh_rocker_male_lemmy"},
    {"kingdiamond", "gh_rocker_male_kingd"},   {"kingdiamond_2", "gh_rocker_male_kingd"}};

// The song's entry of GH Metallica's permanent_songlist_props (the last of that name), or null.
ValuePtr SongProps(const QbGlobals& g, uint32_t song) {
  const ValuePtr props = g.FirstData(K("permanent_songlist_props"));
  if (!props) throw Failure("GH Metallica's permanent_songlist_props not found");
  ValuePtr found;
  for (const qb::Comp& c : props->comps)
    if (c.name == song) found = c.v;
  return found;
}

// The shared state of one import: the games' globals, skeletons, the drum binds, the anim paks.
// World Tour's animations (.ska version 0, which WoR does not read: its songs' clips, faces and loops came out
// distorted) as version 0x1F4, each in place (ska_v0.h). One that cannot be converted throws, or with `broken` is taken
// out, its names there.
void SkaV0ToCurrent(std::vector<Entry>& entries, std::set<uint32_t>* broken = nullptr) {
  for (Entry& e : entries) {
    if (e.kind != kSka || !gh::IsSkaV0(e.data)) continue;
    std::string error;
    Bytes out = gh::SkaV0To1F4(e.data, &error);
    if (out.empty() && !broken) throw Failure("an animation (" + Hex8(e.full) + ") not converted: " + error);
    if (out.empty()) broken->insert({e.full, e.name});
    e.data = std::move(out);
  }
  if (broken) std::erase_if(entries, [](const Entry& e) { return e.kind == kSka && e.data.empty(); });
}

// The song's own scripts its scriptevents call that WoR's g_valid_script_events lacks (World Tour's Crazy Train,
// Mr. Crowley and Misery Business run scripts of their _song_scripts.qb: CrazyTrain_Facial_01, ...): the game drops a
// scriptevent not in that list, so songs.txt names them (event:#key) and the game adds them at its start
// (src/imported_characters.cpp, as El Noa Noa's BandManager_ShowInstrument).
std::vector<uint32_t> OwnScriptEvents(const std::vector<Entry>& song, const std::string& dlc, const QbGlobals& wor) {
  std::vector<uint32_t> out;
  const Bytes* perf_xml = FileOf(song, K("songs\\" + dlc + ".perf.xml.qb"));
  const Bytes* scripts = FileOf(song, K("songs\\" + dlc + "_song_scripts.qb"));
  if (!perf_xml || !scripts) return out;
  std::set<uint32_t> own, valid;
  for (const QbItem& it : Items(*scripts)) own.insert(it.key);
  if (const ValuePtr v = wor.FirstData(K("g_valid_script_events"))) {
    for (const ValuePtr& e : v->elems)
      if (e) valid.insert(e->word);
  }
  for (const QbItem& it : Items(*perf_xml)) {
    if (it.key != K(dlc + "_scriptevents")) continue;
    const ValuePtr events = Decode(*perf_xml, it);
    for (const ValuePtr& ev : events ? events->elems : std::vector<ValuePtr>()) {
      if (!ev) continue;
      const auto scr = WordOf(Last(ev->comps, K("scr")));
      if (scr && own.count(*scr) && !valid.count(*scr) && std::find(out.begin(), out.end(), *scr) == out.end()) {
        out.push_back(*scr);
      }
    }
  }
  return out;
}

// The drummer's sticks' binds: World Tour's (GH Metallica's too) and WoR's, from his skeleton (GH_Drummer_Axel_1).
DrumBinds DrumBindsOf(const Bytes& drummer) {
  DrumBinds binds;
  const gh::Skeleton wd = gh::ReadSkeleton(drummer);
  constexpr int kDrumBones[] = {112, 113, 126, 127};
  for (int i = 0; i < 4; ++i) {
    const int b = kDrumBones[i];
    std::array<double, 3> wt;
    for (int c = 0; c < 3; ++c) {
      float f;
      std::memcpy(&f, &kWtDrumBinds[i][c], 4);
      wt[c] = f;
    }
    binds.wt[b] = wt;
    binds.wor[b] = {wd.t[b][0], wd.t[b][1], wd.t[b][2]};
  }
  return binds;
}

// GH Metallica's tables of the left hand's poses, a chord's anim by its buttons: the usual one and Metallica's own.
constexpr const char* kFingerTables[] = {"guitarist_finger_anims_car_male", "guitarist_finger_anims_L"};

struct Shared {
  const SourceFiles* files = nullptr;
  QbGlobals ghm, wor;
  std::unordered_map<uint32_t, U16> wor_texts;
  std::map<std::string, Bytes> ghm_skeletons;  // by name (global_rag_skel)
  Bytes wor_axel;                               // GH_Rocker_Axel_1.ske
  venue_wt::MicRotations mic_rotations;
  std::map<uint32_t, venue_wt::FingerPose> finger_poses;  // GH Metallica's of the left hand, by anim (SingerFingers)
  DrumBinds drum;
  std::map<std::string, venue_wt::MicShift> shifts;
  std::map<std::string, std::vector<Entry>> paks;  // inflated GH Metallica paks of DATA/COMPRESSED/PAK, read once
  std::unordered_map<uint32_t, std::string> anim_paks, loop_names;
  std::span<const KeyName> clip_paks;              // ClipAnim's: anim -> its pak
  std::unordered_map<uint32_t, Entry> clip_anims;  // read so far
  bool band_loops = true;  // the band loop sets the songs name (build_mocap_test.band_loops; not GH Smash Hits')
  bool ska_v0 = false;     // World Tour's animations (version 0) made 0x1F4 as they are read (SkaV0ToCurrent)

  const std::vector<Entry>& Pak(const std::string& name) {
    auto it = paks.find(name);
    if (it != paks.end()) return it->second;
    std::vector<Entry> e = Entries(gh::Inflate(ReadSource(*files, "DATA/COMPRESSED/PAK/" + name)));
    if (ska_v0) SkaV0ToCurrent(e);
    return paks[name] = std::move(e);
  }
  // An animation a song's clips or drummer events name and its own pak does not hold, from the disc pak that holds it
  // (kGhmClipPaks, ...); null when the table does not have it.
  const Entry* ClipAnim(uint32_t key) {
    auto it = clip_anims.find(key);
    if (it != clip_anims.end()) return &it->second;
    const char* pak = nullptr;
    for (const KeyName& k : clip_paks)
      if (k.key == key) pak = k.name;
    if (!pak || !files) return nullptr;
    std::set<uint32_t> want;
    for (const KeyName& k : clip_paks)
      if (std::string_view(k.name) == pak) want.insert(k.key);
    std::vector<Entry> all = Entries(gh::Inflate(ReadSource(*files, std::string("DATA/COMPRESSED/") + pak)));
    std::erase_if(all, [&](const Entry& e) { return e.kind != kSka || !want.count(e.name); });
    if (ska_v0) SkaV0ToCurrent(all);
    for (Entry& e : all) clip_anims.emplace(e.name, std::move(e));
    it = clip_anims.find(key);
    return it != clip_anims.end() ? &it->second : nullptr;
  }
  const venue_wt::MicShift& Shift(const std::string& skeleton) {
    auto it = shifts.find(skeleton);
    if (it != shifts.end()) return it->second;
    auto sk = ghm_skeletons.find(skeleton);
    if (sk == ghm_skeletons.end()) throw Failure("GH Metallica's skeleton " + skeleton + " not found");
    return shifts[skeleton] = venue_wt::MicShiftFrom(sk->second, wor_axel);
  }
};

// build_mocap_test.member_shifts: {member: the skeleton of GH Metallica's band the song's band gives it, or ""}.
std::unordered_map<uint32_t, std::string> MemberSkeletons(Shared& sh, const std::string& stem) {
  std::unordered_map<uint32_t, std::string> out{{K("guitarist"), ""}, {K("bassist"), ""}, {K("vocalist"), ""}};
  std::optional<uint32_t> band;
  const ValuePtr props = sh.ghm.FirstData(K("permanent_songlist_props"));
  if (!props) return out;  // a song from outside its game's disc (WtSongConverter)
  for (const qb::Comp& c : props->comps) {
    if (c.name == K(Lower(stem)) && c.v) band = WordOf(Last(c.v->comps, K("band")));
  }
  if (!band) return out;
  uint8_t ty = 0;
  const ValuePtr v = sh.ghm.FirstData(*band, &ty);
  if (!v) return out;
  for (const qb::Comp& m : v->comps) {
    const auto pid = WordOf(&m);
    if (!out.count(m.name) || !pid) continue;
    out[m.name].clear();
    for (const auto& [profile, s] : kProfileSkeletons)
      if (K(profile) == *pid) out[m.name] = s;
  }
  return out;
}

// {member: its mic chain shift}.
std::unordered_map<uint32_t, venue_wt::MicShift> MemberShifts(Shared& sh, const std::string& stem) {
  std::unordered_map<uint32_t, venue_wt::MicShift> out;
  for (const auto& [member, skeleton] : MemberSkeletons(sh, stem)) {
    out[member] = skeleton.empty() ? venue_wt::MicShift{} : sh.Shift(skeleton);
  }
  return out;
}

// The loop paks' names (kLoopPaks) by their keys; null for another pak.
const char* LoopPakName(uint32_t pak) {
  static const std::unordered_map<uint32_t, const char*> names = [] {
    std::unordered_map<uint32_t, const char*> m;
    for (const char* p : kLoopPaks) m[K(p)] = p;
    return m;
  }();
  const auto it = names.find(pak);
  return it != names.end() ? it->second : nullptr;
}
// The loop pak whose set `set` is, by its name; 0 for a set of another pak (a song's own capture's).
uint32_t LoopPakOfSet(uint32_t set) {
  static const std::unordered_map<uint32_t, uint32_t> paks = [] {
    std::unordered_map<uint32_t, uint32_t> m;
    for (const char* p : kLoopPaks) m[K(std::string(p) + "_set")] = K(p);
    return m;
  }();
  const auto it = paks.find(set);
  return it != paks.end() ? it->second : 0;
}

// GH Metallica's female Hit The Lights struct names a set it never defines (build_mocap_test.SET_TYPOS).
const std::pair<uint32_t, uint32_t> kSetTypos[] = {
    {K("l_sing_james_fourhorse_set"), K("L_SING_James_FourHorse_anims_set")}};

struct LoopAnim {
  Bytes data;
  Entry entry;  // its pak entry (data empty)
  uint32_t member;
};
struct BandLoops {
  Bytes scripts;
  std::map<uint32_t, ValuePtr> sets;                       // set key -> its struct
  std::map<uint32_t, LoopAnim> anims;                      // anim key -> (bytes, entry, member)
  std::vector<std::pair<std::string, std::vector<std::pair<uint32_t, uint32_t>>>> galt;  // sex -> [(member, set)]
  // The members whose set has a loop pak of its own (kLoopPaks): (sex, member) -> the pak. GameLoops brings them.
  std::map<std::pair<std::string, uint32_t>, uint32_t> paks;
};

std::optional<uint32_t> GaltGet(const std::vector<std::pair<uint32_t, uint32_t>>& mems, uint32_t mem) {
  for (const auto& [m, s] : mems)
    if (m == mem) return s;
  return std::nullopt;
}

// build_mocap_test.band_loops.
std::optional<BandLoops> BandLoopsOf(Shared& sh, const std::vector<Entry>& song, const std::vector<Entry>& disc,
                                     const std::string& dlc, const std::string& stem) {
  const Bytes* gsc = FileOf(disc, K("songs\\" + stem + "_song_scripts.qb"));
  if (!gsc) throw Failure("GH Metallica's song scripts of " + stem + " not found");
  const std::vector<QbItem> gitems = Items(*gsc);
  BandLoops r;
  for (const char* sex : {"male", "female"}) {
    const QbItem* hit = nullptr;
    for (const QbItem& it : gitems)
      if (!hit && it.key == K(std::string("car_") + sex + "_anim_struct_" + stem + "_alt")) hit = &it;
    for (const QbItem& it : gitems)
      if (!hit && it.key == K(std::string("car_") + sex + "_anim_struct_" + stem)) hit = &it;
    if (!hit) continue;
    const ValuePtr v = Decode(*gsc, *hit);
    std::vector<std::pair<uint32_t, uint32_t>> mems;
    for (const qb::Comp& m : v->comps) {
      for (const qb::Comp& f : m.v->comps) {
        if (f.name == K("anim_set")) {
          uint32_t y = f.v->word;
          for (const auto& [from, to] : kSetTypos)
            if (y == from) y = to;
          // A song with a capture pak names no loop pak: the capture's has its band's loops too, the same files.
          if (const uint32_t pak = LoopPakOfSet(y); pak && m.name != K("drum")) r.paks[{sex, m.name}] = pak;
          bool set = false;
          for (auto& [mm, ss] : mems)
            if (mm == m.name) {
              ss = y;
              set = true;
            }
          if (!set) mems.emplace_back(m.name, y);
        }
      }
    }
    r.galt.emplace_back(sex, std::move(mems));
  }
  for (auto& [sex, mems] : r.galt) {
    for (auto& [mem, s] : mems) {
      if (!sh.ghm.FirstData(s)) {
        r.paks.erase({sex, mem});
        continue;
      }
      if (sh.wor.FirstData(s) || r.paks.count({sex, mem})) continue;
      const ValuePtr val = sh.ghm.FirstData(s);
      r.sets[s] = val;
      std::set<uint32_t> names;
      std::function<void(const qb::Value&, bool)> walk = [&](const qb::Value& x, bool is_struct) {
        if (is_struct) {
          for (const qb::Comp& c : x.comps)
            if (c.v) walk(*c.v, c.type == 0x0A && !c.v->ref);
          return;
        }
        // an array: its names, or its arrays and structs walked
        for (const ValuePtr& e : x.elems) {
          if (!e) continue;
          if (x.array_type == 0x0A) {
            walk(*e, true);
          } else if (x.array_type == 0x0C) {
            walk(*e, false);
          } else if (IsWord(x.array_type, *e)) {
            names.insert(e->word);
          }
        }
      };
      // The Python walks a struct's components' values (any kind) and an array's elements; only structs and arrays
      // go deeper, an array's ints become names.
      std::function<void(uint8_t, const qb::Value&)> walk2 = [&](uint8_t type, const qb::Value& x) {
        if (type == 0x0A && !x.ref) {
          for (const qb::Comp& c : x.comps)
            if (c.v) walk2(c.type, *c.v);
        } else if (type == 0x0C) {
          for (const ValuePtr& e : x.elems) {
            if (!e) continue;
            if (IsWord(x.array_type, *e)) {
              names.insert(e->word);
            } else {
              walk2(x.array_type, *e);
            }
          }
        }
      };
      (void)walk;
      walk2(0x0A, *val);
      for (uint32_t a : names) {
        auto p = sh.anim_paks.find(a);
        if (p == sh.anim_paks.end()) continue;
        const std::vector<Entry>& pk = sh.Pak(p->second);
        for (const Entry& e : pk) {
          if (e.kind == kSka && e.name == a) {
            LoopAnim la;
            la.data = e.data;
            la.entry = e;
            la.entry.data.clear();
            la.member = mem;
            r.anims[a] = std::move(la);
            break;
          }
        }
      }
    }
  }
  // the song's own structs (the import's) with GH Metallica's sets
  const Bytes* sc = FileOf(song, K("songs\\" + dlc + "_song_scripts.qb"));
  if (!sc) throw Failure("the song pak without its song scripts");
  const uint32_t fk = FileKey(*sc);
  std::vector<OutItem> items = ghqb::ReadQbItems(*sc, fk);
  for (OutItem& it : items) {
    for (const auto& [sex, mems] : r.galt) {
      if (it.key != K("car_" + sex + "_anim_struct_" + dlc) || it.type != 0x0A) continue;
      std::vector<qb::Comp> members = it.value->comps;
      std::set<uint32_t> have;
      for (const qb::Comp& m : members) have.insert(m.name);
      for (qb::Comp& m : members) {
        const auto s = GaltGet(mems, m.name);
        if (!s || !r.sets.count(*s)) continue;
        std::vector<qb::Comp> fields;
        bool has_set = false;
        for (const qb::Comp& f : m.v->comps) {
          if (f.name == K("pak")) continue;
          if (f.name == K("anim_set")) {
            fields.push_back(C(f.type, f.name, WordV(*s)));
            has_set = true;
          } else {
            fields.push_back(f);
          }
        }
        if (!has_set) fields.push_back(C(0x0D, K("anim_set"), WordV(*s)));
        m = C(m.type, m.name, StructV(std::move(fields)));
      }
      for (const auto& [mem, s] : mems) {
        if (!have.count(mem) && r.sets.count(s)) {
          members.push_back(C(0x0A, mem, StructV({C(0x0D, K("anim_set"), WordV(s))})));
        }
      }
      it.value = StructV(std::move(members));
    }
  }
  r.scripts = MakeQb(fk, items);
  return r;
}

// The words of a loop set, for loops.txt.
constexpr const char* kLoopSetWords[] = {"stance_a", "stance_b", "stance_c", "stance_d", "stance_e", "stance_f",
                                         "stance_g", "idle",     "bad",      "good",     "normal",   "fast",
                                         "med",      "slow"};

// build_mocap_test.PERF_MEMBERS.
constexpr std::pair<const char*, int> kPerfMembers[] = {{"guitar", 0}, {"bass", 24}, {"vocals", 48}, {"rhythm", 72},
                                                         {"drum", 96}};

// build_mocap_test.perf_with_loops.
Bytes PerfWithLoops(Span d, const std::string& dlc, const BandLoops& bl) {
  Bytes out(d.begin(), d.end());
  std::unordered_map<uint32_t, const std::vector<std::pair<uint32_t, uint32_t>>*> want;
  std::unordered_map<uint32_t, std::string> sexes;
  for (const auto& [sex, mems] : bl.galt) {
    for (const uint32_t record : {K("car_" + sex + "_anim_struct_" + dlc), K("car_" + sex + "_alt_anim_struct_" + dlc)}) {
      want[record] = &mems;
      sexes[record] = sex;
    }
  }
  const uint32_t count = W(d, 8);
  size_t at = 0x1C;
  for (uint32_t i = 0; i < count; ++i) {
    const uint32_t key = W(d, at), n = W(d, at + 4), ty = W(d, at + 8);
    size_t size;
    if (ty == kCamNote) {
      size = 7;
    } else if (ty == kActorLoops) {
      size = 0x6C;
    } else {
      break;
    }
    if (ty == kActorLoops) {
      auto it = want.find(key);
      if (it != want.end()) {
        for (const auto& [mem, off] : kPerfMembers) {
          const auto s = GaltGet(*it->second, K(mem));
          if (s && bl.sets.count(*s)) Put32(out, at + 12 + off + 4, *s);
          const auto pak = bl.paks.find({sexes[key], K(mem)});
          if (!s || pak == bl.paks.end()) continue;
          Put32(out, at + 12 + off, pak->second);
          Put32(out, at + 12 + off + 4, *s);
        }
      }
    }
    at += 12 + n * size;
  }
  return out;
}

const uint32_t kLoopMembers[][2] = {{K("guitar"), K("guitarist")},
                                    {K("bass"), K("bassist")},
                                    {K("vocals"), K("vocalist")},
                                    {K("rhythm"), K("vocalist")}};

// build_mocap_test.merged_song_pak: the song pak with the capture's anims (the mic chain and the drummer's sticks made
// for WoR's skeletons), the clips in its scriptevents, the moments in its .perf, the band's loops.
// The fingers of a GH Metallica singer who plays, as that game moves them (its BandManager): each note of his part puts
// the hand in the pose of its buttons ("green", "green_red", ...), by the table the song's animations name for him.
// James plays the song's third guitar track (`aux`), Lemmy the bass's.
struct SingerFingers {
  const venue_wt::FingerPose* rest = nullptr;
  std::vector<std::pair<int64_t, const venue_wt::FingerPose*>> notes;  // by time, ms
};
SingerFingers FingersOf(const Shared& sh, const std::vector<Entry>& disc, const std::string& stem, bool bass) {
  SingerFingers out;
  uint32_t table = K(kFingerTables[0]);
  if (const Bytes* scripts = FileOf(disc, K("songs\\" + stem + "_song_scripts.qb"))) {
    const std::vector<QbItem> items = Items(*scripts);
    ValuePtr anims;
    for (const char* suffix : {"_alt", ""})  // the band's own, as BandLoopsOf
      for (const QbItem& it : items)
        if (!anims && it.type == 0x0A && it.key == K("car_male_anim_struct_" + stem + suffix)) anims = Decode(*scripts, it);
    const qb::Comp* part = anims ? First(anims->comps, bass ? K("bass") : K("rhythm")) : nullptr;
    if (anims && !part) part = First(anims->comps, K("guitar"));
    if (part && part->type == 0x0A) {
      const auto named = WordOf(First(part->v->comps, K("finger_anims")));
      for (const char* t : kFingerTables)
        if (named == K(t)) table = *named;
    }
  }
  const ValuePtr poses = sh.ghm.FirstData(table);
  if (!poses) return out;
  const auto pose = [&](uint32_t chord) -> const venue_wt::FingerPose* {
    const auto anim = WordOf(First(poses->comps, chord));
    const auto it = anim ? sh.finger_poses.find(*anim) : sh.finger_poses.end();
    return it != sh.finger_poses.end() ? &it->second : nullptr;
  };
  out.rest = pose(K("track_none"));
  const Bytes* mid = FileOf(disc, K("songs\\" + Lower(stem) + ".mid.qb"));
  if (!mid) return out;
  const uint32_t want = K(Lower(stem) + (bass ? "_song_rhythm_expert" : "_song_aux_expert"));
  for (const QbItem& it : Items(*mid)) {
    if (it.key != want) continue;
    const ValuePtr v = Decode(*mid, it);
    for (size_t i = 0; i + 1 < v->elems.size(); i += 2) {
      const uint32_t buttons = (v->elems[i + 1]->word >> 16) & 0x3F;
      std::string chord;
      int n = 0;
      for (const auto& [bit, name] : {std::pair{0, "green"}, {1, "red"}, {2, "yellow"}, {3, "blue"}, {4, "orange"}, {5, "white"}})
        if (buttons >> bit & 1 && n++ < 4) chord += (chord.empty() ? "" : "_") + std::string(name);
      // Buttons the table has no pose for leave the hand as it is.
      if (const auto* p = chord.empty() ? nullptr : pose(K(chord))) out.notes.emplace_back(v->elems[i]->word, p);
    }
    break;
  }
  std::stable_sort(out.notes.begin(), out.notes.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
  return out;
}

// The singer's clips as the song plays them: the anim, its first and last frame (30 a second) and when.
struct SingerClip {
  uint32_t anim = 0;
  int64_t time = 0, until = 0, first = 0, last = 0;
};
std::vector<SingerClip> SingerClips(Span perf_xml, const std::string& dlc, Span scripts) {
  std::unordered_map<uint32_t, uint32_t> singer;
  for (const auto& [clip, ms] : ClipAnims(scripts))
    for (const ClipMember& m : ms)
      if (m.type == 0x0D && m.member == K("vocalist") && m.anim != kNone) singer[clip] = m.anim;
  std::vector<SingerClip> out;
  for (const QbItem& it : Items(perf_xml)) {
    if (it.key != K(dlc + "_scriptevents")) continue;
    for (const ValuePtr& ev : Decode(perf_xml, it)->elems) {
      if (WordOf(First(ev->comps, kScr)) != K("Band_PlayClip")) continue;
      const qb::Comp* params = First(ev->comps, kParams);
      const auto time = WordOf(First(ev->comps, kTime));
      if (!params || !params->v || !time) continue;
      const auto clip = singer.find(WordOf(First(params->v->comps, K("clip"))).value_or(0));
      if (clip == singer.end()) continue;
      const auto first = WordOf(First(params->v->comps, K("startframe"))), last = WordOf(First(params->v->comps, K("endframe")));
      out.push_back({clip->second, *time, INT64_MAX, first.value_or(0), last ? int64_t(*last) : INT64_MAX});
    }
  }
  std::stable_sort(out.begin(), out.end(), [](const SingerClip& a, const SingerClip& b) { return a.time < b.time; });
  for (size_t i = 0; i + 1 < out.size(); ++i) out[i].until = out[i + 1].time;
  return out;
}

// The poses along an anim of `ticks` (60 a second), from the notes of the times its clips play each part of it. A part
// that two clips play at different times has the first one's.
std::pair<const venue_wt::FingerPose*, std::vector<venue_wt::FingerChange>> FingerChanges(
    const SingerFingers& f, const std::vector<SingerClip>& clips, uint32_t anim, int ticks) {
  std::vector<const venue_wt::FingerPose*> at(size_t(std::max(ticks, 0)) + 1, nullptr);
  for (const SingerClip& c : clips) {
    if (c.anim != anim) continue;
    size_t note = 0;
    for (int64_t t = std::max<int64_t>(c.first * 2, 0); t < int64_t(at.size()) && t / 2 <= c.last; ++t) {
      const double ms = double(c.time) + double(t - c.first * 2) * 1000.0 / 60.0;
      if (ms >= double(c.until)) break;
      while (note < f.notes.size() && double(f.notes[note].first) <= ms) ++note;
      if (!at[size_t(t)]) at[size_t(t)] = note ? f.notes[note - 1].second : f.rest;
    }
  }
  const auto begin = std::find_if(at.begin(), at.end(), [](const auto* p) { return p != nullptr; });
  const venue_wt::FingerPose* now = begin != at.end() ? *begin : f.rest;
  std::pair<const venue_wt::FingerPose*, std::vector<venue_wt::FingerChange>> out{now, {}};
  for (size_t t = 0; t < at.size(); ++t) {
    if (!at[t] || at[t] == now) continue;
    now = at[t];
    out.second.push_back({int(t), now});
  }
  return out;
}

struct Merged {
  Bytes pak;
  int ska = 0;
  bool kit = false, round_flags = false;
  bool singer_plays = false;  // SingerPlaysGuitar, read before SingerChordsOff
};
Merged MergedSongPak(Shared& sh, const Bytes& song_pak, const Bytes& anims_pak, const std::vector<Entry>& disc,
                     const std::string& dlc, const std::string& stem,
                     std::map<uint32_t, ValuePtr>& sets_out) {
  Merged result;
  const std::vector<Entry> song = Entries(song_pak);
  const std::vector<Entry> anims = Entries(anims_pak);
  std::unordered_map<uint32_t, Bytes> replace;  // by full key (the song's entries)
  std::unordered_map<uint32_t, Bytes> shifted;  // by name (the anims' entries)
  const Bytes* scripts = FileOf(song, K("songs\\" + dlc + "_song_scripts.qb"));
  if (!scripts) throw Failure("the song pak without its song scripts");
  const std::set<uint32_t> drums = DrummerAnims(*scripts);
  const std::vector<ValuePtr> kit = drums.empty() ? std::vector<ValuePtr>{} : KitEvents(disc, stem);
  std::optional<std::vector<uint32_t>> cuts;
  if (auto perf = PerfWithMoments(song, dlc)) {
    cuts = PerfCutTimes(perf->second);
    replace[perf->first] = std::move(perf->second);
  } else {
    for (const Entry& e : song)
      if (e.kind == kPerf) {
        cuts = PerfCutTimes(e.data);
        break;
      }
  }
  replace[K("songs\\" + dlc + ".perf.xml.qb")] =
      ScripteventsWithClips(song, dlc, AnimFrames(anims), kit, cuts ? &*cuts : nullptr, result.round_flags, sh.ska_v0);
  result.kit = !kit.empty();
  {  // the mic chain
    const auto shifts = MemberShifts(sh, stem);
    const auto band = BandAnims(*scripts);
    for (const Entry& e : anims) {
      if (e.kind != kSka) continue;
      auto b = band.find(e.name);
      if (b == band.end()) continue;
      auto s = shifts.find(b->second);
      if (s == shifts.end() || s->second.empty()) continue;
      Bytes d = e.data;
      if (auto with_chain = venue_wt::MicTracks(d, sh.mic_rotations)) d = std::move(*with_chain);
      shifted[e.name] = venue_wt::ShiftMicChain(d, s->second);
    }
  }
  std::set<uint32_t> singer_hands;
  if (!sh.finger_poses.empty()) {  // the fingers of a singer who plays
    const std::set<uint32_t> want = SingerChordAnims(*scripts);
    const SingerFingers fingers = want.empty() ? SingerFingers{} : FingersOf(sh, disc, stem, SingerPlaysBass(*scripts));
    const std::vector<SingerClip> clips = SingerClips(replace.at(K("songs\\" + dlc + ".perf.xml.qb")), dlc, *scripts);
    for (const Entry& e : anims) {
      if (e.kind != kSka || !want.count(e.name) || !fingers.rest) continue;
      const auto before = shifted.find(e.name);
      const Bytes& data = before != shifted.end() ? before->second : e.data;
      const auto [first, changes] = FingerChanges(fingers, clips, e.name, venue_wt::SkaFrames(data) * 2);
      auto d = venue_wt::AddFingerPoses(data, *first, changes);
      if (!d) continue;
      shifted[e.name] = std::move(*d);
      singer_hands.insert(e.name);
    }
  }
  for (const Entry& e : anims) {  // the drummer's sticks
    if (e.kind != kSka || !drums.count(e.name)) continue;
    if (auto d = DrumToWor(e.data, sh.drum)) shifted[e.name] = std::move(*d);
  }
  std::vector<std::pair<Entry, Bytes>> loop_entries;
  std::optional<BandLoops> got;
  if (sh.band_loops) {
    got = BandLoopsOf(sh, song, disc, dlc, stem);
  }
  if (got) {
    if (!got->scripts.empty()) replace[K("songs\\" + dlc + "_song_scripts.qb")] = got->scripts;
    for (const auto& [k, v] : got->sets) sets_out[k] = v;
    for (const Entry& pe : song) {
      if (pe.kind != kPerf || got->galt.empty()) continue;
      auto cur = replace.find(pe.full);
      const Bytes& d = cur != replace.end() ? cur->second : pe.data;
      replace[pe.full] = PerfWithLoops(d, dlc, *got);
      break;
    }
    const auto shifts = MemberShifts(sh, stem);
    for (auto& [key, la] : got->anims) {  // sorted by key (std::map)
      Bytes data = la.data;
      if (la.member == K("drum")) {
        if (auto d = DrumToWor(data, sh.drum)) data = std::move(*d);
      } else {
        uint32_t member = 0;
        for (const auto& lm : kLoopMembers)
          if (lm[0] == la.member) member = lm[1];
        auto s = shifts.find(member);
        if (s != shifts.end() && !s->second.empty()) {
          if (auto with_chain = venue_wt::MicTracks(data, sh.mic_rotations)) data = std::move(*with_chain);
          data = venue_wt::ShiftMicChain(data, s->second);
        }
      }
      shifted[key] = data;
      loop_entries.emplace_back(la.entry, data);
    }
  }
  {
    const uint32_t key = K("songs\\" + dlc + "_song_scripts.qb");
    const auto now = replace.find(key);
    const Bytes& last = now != replace.end() ? now->second : *scripts;
    result.singer_plays = SingerPlaysGuitar(last);
    if (!singer_hands.empty()) replace[key] = SingerChordsOff(Bytes(last), singer_hands);
  }
  std::vector<Entry> entries;
  std::set<std::pair<uint32_t, uint32_t>> seen;
  std::optional<uint32_t> w3;
  for (int src = 0; src < 2; ++src) {
    for (const Entry& e : src == 0 ? song : anims) {
      if (!w3) w3 = e.w3;
      if (!seen.insert({e.kind, e.full}).second) continue;
      Entry o = e;
      if (src == 0) {
        auto r = replace.find(e.full);
        if (r != replace.end()) o.data = r->second;
      } else {
        auto s = shifted.find(e.name);
        if (s != shifted.end()) o.data = s->second;
      }
      o.w3 = *w3;
      entries.push_back(std::move(o));
    }
  }
  for (auto& [e, data] : loop_entries) {
    if (!seen.insert({e.kind, e.full}).second) continue;
    Entry o = e;
    o.kind = kSka;
    o.data = data;
    o.w3 = w3.value_or(0);
    entries.push_back(std::move(o));
  }
  for (const Entry& e : entries) result.ska += e.kind == kSka;
  result.pak = ghqb::WritePak(entries);
  return result;
}

// ghm_package.anims_pak: the disc song pak's anims and the capture pak's, as one pak.
Bytes AnimsPak(const std::vector<Entry>& disc, const std::vector<Entry>* mocap) {
  std::vector<Entry> out;
  std::set<uint32_t> seen;
  for (int s = 0; s < 2; ++s) {
    const std::vector<Entry>* src = s == 0 ? &disc : mocap;
    if (!src) continue;
    for (const Entry& e : *src) {
      if (e.kind != kSka || !seen.insert(e.full).second) continue;
      Entry o = e;
      o.w3 = 0;
      out.push_back(std::move(o));
    }
  }
  return ghqb::WritePak(out);
}

// gh5_song.convert: a GH5 / Band Hero song pak (inflated) -> the import's b<dlc>_song.pak.xen. GH5's song paks are
// already the GH5 / WoR engine's (the chart, the scripts, the capture and its clips in WoR's format), so only the
// names change, as Activision's imports did: the index's keys (the .qs, .note and .perf by the songs/<dlc> paths, the
// rest through the key map), the keys inside the .qb and .note files at each word, and inside the .perf at any byte
// (packed records), its words 0x10-0x1B the gh5_actor_loops section's header. The pak is written as it is, in place.
Bytes RenamedSongPak(Bytes b, const std::string& internal, const std::string& dlc) {
  const auto m = KeyMap(Lower(internal), dlc);
  auto mapped = [&](uint32_t k) {
    auto it = m.find(k);
    return it == m.end() ? k : it->second;
  };
  const uint32_t kQsPath = K("songs/" + dlc + ".mid.qs"), kNotePath = K("songs/" + dlc + ".note"),
                 kPerfPath = K("songs/" + dlc + ".perf");
  for (size_t i = 0; i + 32 <= b.size(); i += 32) {
    const uint32_t kind = gh::BE32(b, i), off = gh::BE32(b, i + 4), size = gh::BE32(b, i + 8);
    if (kind == 0) break;
    bool is_qs = false;
    for (const char* ext : {".qs.en", ".qs.fr", ".qs.it", ".qs.de", ".qs.es"}) is_qs |= kind == gh::Key(ext);
    const uint32_t full = gh::BE32(b, i + 16);
    gh::PutBE32(b, i + 16, is_qs ? kQsPath : kind == kNote ? kNotePath : kind == kPerf ? kPerfPath : mapped(full));
    gh::PutBE32(b, i + 20, mapped(gh::BE32(b, i + 20)));
    gh::PutBE32(b, i + 12, mapped(gh::BE32(b, i + 12)));
    if (kind == ghqb::kLast) break;
    const size_t a = i + off;
    if (a > b.size() || size > b.size() - a) throw Failure("a song pak's file past its end");
    if (kind == kQb || kind == kNote) {
      for (size_t at = a; at + 4 <= a + size; at += 4) gh::PutBE32(b, at, mapped(gh::BE32(b, at)));
    } else if (kind == kPerf) {
      // at every byte, each word read after the ones before it were changed (the Python's swap_words(step=1))
      for (size_t at = a; at + 4 <= a + size; ++at) {
        const uint32_t w = gh::BE32(b, at);
        const uint32_t n = mapped(w);
        if (n != w) gh::PutBE32(b, at, n);
      }
      if (size < 0x1C) throw Failure("a .perf too short");
      gh::PutBE32(b, a + 0x10, 0x0930B9AE);  // gh5_actor_loops
      gh::PutBE32(b, a + 0x14, 0x6C);
      gh::PutBE32(b, a + 0x18, 0);
    }
  }
  return b;
}

// Band Hero keeps some of a song's clip animations out of its song pak, in "moment" loop paks it loads with the song
// (DATA/COMPRESSED/PAK/L_<part>_Moment_<song>_anims.pak.xen: No Doubt's Don't Speak and Just A Girl, e.g. the
// guitarist's G_DontSpeak_01-03, which walk him to the stage's other side). WoR has no such paks, so a clip naming one
// of those animations left its member where he stood (Don't Speak's guitarist on the bassist's spot). Their animations
// go into the song pak.
Bytes WithMomentAnims(Bytes pak, const SourceFiles& files, const std::string& stem) {
  std::vector<Entry> extra;
  for (const char* part : {"GUIT", "BASS", "SING", "DRUM"}) {
    const std::string path = std::string("DATA/COMPRESSED/PAK/L_") + part + "_Moment_" + stem + "_anims.pak.xen";
    if (!files.Exists(path)) continue;
    for (Entry& e : Entries(gh::Inflate(ReadSource(files, path))))
      if (e.kind == kSka) extra.push_back(std::move(e));
  }
  if (extra.empty()) return pak;
  std::vector<Entry> entries = Entries(pak);
  if (entries.empty()) throw Failure("an empty song pak");
  std::set<uint32_t> have;
  for (const Entry& e : entries)
    if (e.kind == kSka) have.insert(e.full);
  for (Entry& e : extra) {
    if (!have.insert(e.full).second) continue;
    e.w3 = entries[0].w3;  // the song pak's asset context
    entries.push_back(std::move(e));
  }
  return ghqb::WritePak(entries);
}

// arms/stand_shift.py: the guest songs' clip animations made on
// GH5's guitar singer's mic stand (Bone_Mic_Adjust_Height at x 1.1587, Bone_Mic_Adjust_Angle at 0.3507, 0.0147:
// Johnny Cash's own skeleton) and played on WoR's (1.3709; 0.0574, 0): the two bones' translation tracks (a 0x1F4
// .ska's translations are deltas on the bind) get the difference, so the slave hand targets hanging from the mic land
// on the capture's palms (the singer's strumming arm stretched out otherwise). kGuitarSingerStand names them.
Bytes GuitarSingerStand(Bytes b, const std::string& dlc) {
  std::vector<uint32_t> anims;
  for (const SongAnim& a : kGuitarSingerStand)
    if (dlc == a.dlc) anims.push_back(a.anim);
  if (anims.empty()) return b;
  const double kHeight[3] = {double(1.1587f) - double(1.3709f), 0.0, 0.0};
  const double kAngle[3] = {double(0.3507f) - double(0.0574f), double(0.0147f), 0.0};
  auto f = [&](size_t at) {
    const uint32_t w = gh::BE32(b, at);
    float v;
    std::memcpy(&v, &w, 4);
    return v;
  };
  int shifted = 0;
  for (size_t i = 0; i + 32 <= b.size(); i += 32) {
    const uint32_t kind = gh::BE32(b, i);
    if (kind == 0 || kind == ghqb::kLast) break;
    if (kind != kSka || std::find(anims.begin(), anims.end(), gh::BE32(b, i + 20)) == anims.end()) continue;
    const size_t a = i + gh::BE32(b, i + 4), size = gh::BE32(b, i + 8);
    if (size < 0x88 || a + size > b.size()) throw Failure("a guest song's animation not understood");
    const uint32_t nb = uint32_t(b[a + 0x2C]) << 8 | b[a + 0x2D];
    const size_t t0 = gh::BE32(b, a + 0x7C), ts = gh::BE32(b, a + 0x84);
    size_t at = a + t0;
    for (uint32_t k = 0; k < nb; ++k) {
      const size_t tsz = size_t(b[a + ts + 2 * k]) << 8 | b[a + ts + 2 * k + 1];
      if (k == 123 || k == 124) {
        if (!tsz) throw Failure("a guest song's animation without its mic stand's track");
        const double* d = k == 123 ? kHeight : kAngle;
        for (size_t key = at; key + 16 <= at + tsz; key += 16) {
          for (int c = 0; c < 3; ++c) {
            const float v = float(double(f(key + 4 + 4 * c)) + d[c]);
            uint32_t w;
            std::memcpy(&w, &v, 4);
            gh::PutBE32(b, key + 4 + 4 * c, w);
          }
        }
      }
      at += tsz;
    }
    ++shifted;
  }
  if (shifted != int(anims.size())) throw Failure("a guest song's animation to put on GH5's mic stand not found");
  return b;
}

// ghm_song.song_pak: the disc's song pak -> the import's b<dlc>_song.pak.xen (without the disc pak's anims).
struct SongTexts {
  std::array<std::unordered_map<std::string, Texts>, 5> by_lang;  // kLangs' order: song key -> section names
};

// song_sets, rebuild_drums: GH Smash Hits': the .perf's anim structs from the song's
// own loop sets, and the drummer's animation layer made again where the disc's is incomplete (RebuiltDrumLayer).
Bytes SongPak(const std::vector<Entry>& disc, const std::string& key, const std::string& dlc, const SongTexts& st,
              const OfficialSong* fix, bool star_from_expert, bool song_sets, bool rebuild_drums,
              const std::unordered_map<uint32_t, uint32_t>& side_notes,
              const std::function<void(Sections&)>& edit = {}) {
  const Bytes* m = FileOf(disc, K("songs\\" + key + ".mid.qb"));
  if (!m) throw Failure("the disc's songs\\" + key + ".mid.qb not found");
  const Mid a(*m);
  Bytes qs;
  const Bytes* scripts = nullptr;
  for (const Entry& e : disc) {
    if (e.kind == kQs) qs = e.data;
    if (e.full == K("songs\\" + key + "_song_scripts.qb")) scripts = &e.data;
  }
  if (!scripts) throw Failure("the disc's song scripts of " + key + " not found");
  const Texts texts = qs.empty() ? Texts{} : QsTexts(qs);
  auto texts_of = [&](int l) -> const Texts* {
    auto it = st.by_lang[l].find(key);
    return it == st.by_lang[l].end() ? nullptr : &it->second;
  };
  const Texts* en = texts_of(0);
  Translations tr{};
  for (int l = 0; l < 5; ++l) tr[l] = texts_of(l);
  Sections sec = NoteSections(a, key, dlc, texts, en, fix, star_from_expert);
  if (edit) edit(sec);
  std::vector<Row> rows = Localized(en, tr);
  rows = MarkerRows(std::move(rows), sec, en, tr);
  std::vector<Entry> entries;
  const uint32_t kd = K(dlc);
  entries.push_back(MakeEntry(kQb, K("songs\\" + dlc + ".mid.qb"), kd, MidQb(a, key, dlc, rows, rebuild_drums)));
  entries.push_back(MakeEntry(kNote, K("songs/" + dlc + ".note"), kd, NoteFile(dlc, sec)));
  const auto qsf = QsFiles(rows);
  for (int l = 0; l < 5; ++l) {
    entries.push_back(MakeEntry(gh::Key(std::string(".qs.") + kLangs[l][0]), K("songs/" + dlc + ".mid.qs"), kd, qsf[l]));
  }
  entries.push_back(MakeEntry(kQb, K("songs\\" + dlc + "_song_scripts.qb"), K(dlc + "_song_scripts"),
                              SongScripts(*scripts, key, dlc)));
  entries.push_back(MakeEntry(kQb, K("songs\\" + dlc + ".perf.xml.qb"), kd, PerfXml(dlc)));
  const AnimStructs structs = song_sets ? SongAnimStructs(*scripts, key) : AnimStructs{};
  entries.push_back(MakeEntry(kPerf, K("songs/" + dlc + ".perf"), kd,
                              PerfFile(a, key, dlc, song_sets ? &structs : nullptr, side_notes)));
  return ghqb::WritePak(entries);
}

// ghm_song.song_texts: every song's section names from the game's qs<lang>.pak.xen.
SongTexts ReadSongTexts(const SourceFiles& files, std::span<const GhmSong> songs) {
  SongTexts st;
  std::unordered_map<uint32_t, std::string> by_full;
  for (const GhmSong& s : songs) by_full[K(std::string("songs/") + s.key + ".mid_text.qs")] = s.key;
  for (int l = 0; l < 5; ++l) {
    const Bytes pak = gh::Inflate(ReadSource(files, std::string("DATA/COMPRESSED/PAK/qs") + kLangs[l][1] + ".pak.xen"));
    for (const Entry& e : Entries(pak)) {
      auto it = by_full.find(e.full);
      if (it != by_full.end()) st.by_lang[l][it->second] = QsTexts(e.data);
    }
  }
  return st;
}

// --- 108_song_import/fsb.py: the banks re-keyed ------------------------------------------------------------------------

std::vector<uint8_t> FsbKey(std::string_view stem) {
  const std::string n = Lower(stem);
  const size_t L = n.size();
  auto crc = [](char c) { return qb::Key(std::string_view(&c, 1)); };
  uint32_t x = 0xFFFFFFFF;
  std::string enc;
  for (size_t i = 0; i < 32; ++i) {
    x ^= crc(n[i % L]);
    enc += n[x % L];
  }
  std::vector<uint8_t> k;
  for (size_t i = 0; i < 31; ++i) {
    x ^= crc(enc[i]);
    x >>= (i & 3);
    const uint8_t b = uint8_t(x & 0xFF);
    if (b == 0) break;
    k.push_back(b);
  }
  return k;
}

uint8_t Rev(uint8_t b) {
  uint8_t r = 0;
  for (int i = 0; i < 8; ++i)
    if (b & (1 << i)) r |= uint8_t(1 << (7 - i));
  return r;
}

Bytes Rekey(Span data, std::string_view from, std::string_view to) {
  const auto k1 = FsbKey(from), k2 = FsbKey(to);
  if (k1.empty() || k2.empty()) throw Failure("a bank's key of no bytes");
  uint8_t rev[256];
  for (int i = 0; i < 256; ++i) rev[i] = Rev(uint8_t(i));
  Bytes out(data.size());
  for (size_t i = 0; i < data.size(); ++i) {
    const uint8_t plain = rev[data[i]] ^ k1[i % k1.size()];
    if (i < 4 && plain != "FSB4"[i]) throw Failure("a bank that is not FSB4 once decrypted");
    out[i] = rev[plain ^ k2[i % k2.size()]];
  }
  return out;
}

// --- ghm_package: the folder ------------------------------------------------------------------------------------------

constexpr const char* kWorProps[] = {"gh4_1_songlist_props", "gh4_songlist_props", "gh4_2_songlist_props",
                                     "gh4_3_songlist_props", "gh4_dlc_songlist_props", "gh5_0_songlist_props",
                                     "gh5_1_songlist_props", "gh5_dlc_songlist_props", "download_songlist_props",
                                     "gh6_songlist_props"};

// ghm_package.wor_band: the band WoR's disc gives the song, or none.
std::optional<uint32_t> WorBand(const QbGlobals& w, const std::string& dlc) {
  for (const char* name : kWorProps) {
    uint8_t ty = 0;
    const ValuePtr v = w.FirstData(K(name), &ty);
    if (!v || ty != 0x0A) continue;
    for (const qb::Comp& c : v->comps) {
      if (c.name == K(dlc) && c.type == 0x0A && c.v && !c.v->ref) return WordOf(Last(c.v->comps, K("band")));
    }
  }
  return std::nullopt;
}

// ghm_package.mocap_paks: the song's capture pak's file name (permanent_songlist_props' mocap_anim_pak).
std::optional<std::string> MocapPak(const QbGlobals& g, const std::string& key) {
  const ValuePtr c = SongProps(g, K(key));
  if (!c) return std::nullopt;
  const qb::Comp* p = Last(c->comps, K("mocap_anim_pak"));
  if (!p || p->type != 0x03) return std::nullopt;
  std::string s(p->v->str.begin(), p->v->str.end());
  const size_t slash = s.find_last_of("/\\");
  if (slash != std::string::npos) s = s.substr(slash + 1);
  return s + ".xen";
}

// bp.package_key.
uint32_t PackageKey(std::string_view display) {
  std::string n;
  for (char c : Lower(display)) n += (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') ? c : '_';
  return K(n.substr(0, 42));
}

// The games whose songs come in: their songs, the band loop sets' anims and
// names, the package's folder and cdl number, WoR's list of their songs, and the source's own rules.
struct SongSource {
  SourceGame game;
  std::span<const GhmSong> songs;
  std::span<const KeyName> loop_anim_paks, loop_names;
  const char* display;
  uint32_t cdl;
  const char* songlist;
  bool star_from_expert;   // every difficulty's star power expert's (GH Van Halen's, as AddyMills's export)
  bool global_clips;       // the songs' clips are the game's globals (GH Metallica's guest songs', GH Van Halen's),
                           // copied into the song scripts
  bool band_skeletons;     // GH Metallica's band skeletons (the mic chain's shift) and its permanent anims
  const OfficialTable& (*table)();
  // GH Smash Hits': the .perf's anim structs from each song's own loop sets, no band
  // loop sets, the drummer's animation layer made again where the disc's is incomplete.
  bool song_sets = false;
  bool band_loops = true;
  bool rebuild_drums = false;
  // GH5's and Band Hero's: the disc's song paks are the GH5 / WoR engine's, renamed
  // only (RenamedSongPak); no chart, capture or loop work.
  bool renamed = false;
  // Guitar Hero World Tour's: its animations are .ska version 0 (SkaV0ToCurrent).
  bool ska_v0 = false;
};
const OfficialTable& NoOfficialTable() {
  static const OfficialTable t;
  return t;
}
const SongSource kSongSources[] = {
    {SourceGame::kGhm, kGhmSongs, kGhmLoopAnimPaks, kGhmLoopNames, "imported-songs-ghm", 2108070, "gh4_1_songlist",
     false, true, true, &GhmOfficialTable},
    {SourceGame::kGhvh, kGhvhSongs, kGhvhLoopAnimPaks, kGhvhLoopNames, "imported-songs-ghvh", 2108071,
     "gh4_3_songlist", true, true, false, &GhvhOfficialTable},
    {SourceGame::kGhsh, kGhshSongs, {}, {}, "imported-songs-ghsh", 2108072, "gh4_2_songlist", false, true, false,
     &GhshOfficialTable, true, false, true},
    {SourceGame::kGh5, kGh5Songs, {}, {}, "imported-songs-gh5", 2108073, "gh5_0_songlist", false, false, false,
     &NoOfficialTable, false, false, false, true},
    {SourceGame::kBh, kBhSongs, {}, {}, "imported-songs-bh", 2108074, "gh5_1_songlist", false, false, false,
     &NoOfficialTable, false, false, false, true},
    // Guitar Hero World Tour's: Smash Hits' way (its clips the game's globals, the
    // .perf's anim structs from each song's own loop sets, no band loop sets; its drummer's layer complete), its
    // animations made 0x1F4.
    {SourceGame::kGhwt, kGhwtSongs, {}, {}, "imported-songs-ghwt", 2108075, "gh4_songlist", false, true, false,
     &NoOfficialTable, true, false, false, false, true},
};
std::span<const KeyName> ClipPaksOf(SourceGame game) {
  switch (game) {
    case SourceGame::kGhm: return kGhmClipPaks;
    case SourceGame::kGhvh: return kGhvhClipPaks;
    case SourceGame::kGhsh: return kGhshClipPaks;
    case SourceGame::kGhwt: return kGhwtClipPaks;
    case SourceGame::kGh5: return kGh5ClipPaks;
    case SourceGame::kBh: return kBhClipPaks;
    default: return {};
  }
}
const SongSource* SourceOf(SourceGame game) {
  for (const SongSource& s : kSongSources)
    if (s.game == game) return &s;
  return nullptr;
}

// ghm_package.with_global_clips: each clip the song's performance plays (Band_PlayClip's clip), copied from the
// game's globals into the song pak's <dlc>_song_scripts.qb (GH Van Halen keeps its clips there, GH Metallica those of
// the songs of other bands; Metallica's own are in the song's scripts).
Bytes WithGlobalClips(const Bytes& song_pak, const std::string& dlc, const QbGlobals& g, int& added) {
  std::vector<Entry> song = Entries(song_pak);
  const Bytes* m = FileOf(song, K("songs\\" + dlc + ".mid.qb"));
  if (!m) throw Failure("the song pak without its .mid.qb");
  std::vector<uint32_t> clips;
  for (const QbItem& it : Items(*m)) {
    if (it.key != K(dlc + "_performance") || it.type != 0x0C) continue;
    const ValuePtr perf = Decode(*m, it);
    for (const ValuePtr& ev : perf ? perf->elems : std::vector<ValuePtr>()) {
      if (!ev || ev->ref) continue;
      if (WordOf(Last(ev->comps, K("scr"))) != K("Band_PlayClip")) continue;
      const qb::Comp* p = Last(ev->comps, K("params"));
      if (!p || !p->v) continue;
      const auto clip = WordOf(Last(p->v->comps, K("clip")));
      if (clip && std::find(clips.begin(), clips.end(), *clip) == clips.end()) clips.push_back(*clip);
    }
  }
  added = 0;
  const uint32_t full = K("songs\\" + dlc + "_song_scripts.qb");
  for (Entry& e : song) {
    if (e.full != full || e.kind != kQb) continue;
    const uint32_t fk = FileKey(e.data);
    std::vector<OutItem> items = ghqb::ReadQbItems(e.data, fk);
    std::set<uint32_t> have;
    for (const OutItem& it : items) have.insert(it.key);
    for (uint32_t c : clips) {
      uint8_t ty = 0;
      const ValuePtr v = have.count(c) ? nullptr : g.FirstData(c, &ty);
      if (!v || ty != 0x0A) continue;
      items.push_back(Item(c, 0x0A, v));
      ++added;
    }
    if (added) e.data = MakeQb(fk, items);
    break;
  }
  return added ? ghqb::WritePak(song) : song_pak;
}

// ghm_package.singer_has_guitar: the game's song names its vocalist among its parts_with_mic (GH Van Halen's Ice
// Cream Man: David Lee Roth with an acoustic).
bool SingerAtMicWithInstrument(const QbGlobals& g, const std::string& key) {
  const ValuePtr c = SongProps(g, K(key));
  if (!c) return false;
  const qb::Comp* p = Last(c->comps, K("parts_with_mic"));
  if (!p || p->type != 0x0C || !p->v) return false;
  for (const ValuePtr& e : p->v->elems)
    if (e && e->word == K("vocalist")) return true;
  return false;
}

// The drummer's capture of a song whose disc plays it with Band_PlaysimpleAnim events (GH Metallica's guest songs and 20
// of World Tour's: <Song>_D_01, _02, ... of 70 s, or a fill) and not with clips: WoR has no such event, so its drummer
// played the engine's hits. Each becomes a clip of its own, as Lars's (Band_PlayClip on {anims = {drummer = ...}}), in
// the song's performance and scripts; one a clip of the band plays at the same time (World Tour's Float On) goes.
Bytes WithDrummerClips(const Bytes& song_pak, const std::string& dlc, int& made) {
  made = 0;
  std::vector<Entry> song = Entries(song_pak);
  const uint32_t mid = K("songs\\" + dlc + ".mid.qb"), scripts = K("songs\\" + dlc + "_song_scripts.qb");
  std::vector<uint32_t> anims;
  std::unordered_map<uint32_t, uint32_t> clips;  // the song's clips with the drummer: his anim
  if (const Bytes* d = FileOf(song, scripts)) {
    for (const auto& [clip, members] : ClipAnims(*d))
      for (const ClipMember& m : members)
        if (m.type == 0x0D && m.member == kDrummer && m.anim != kNone) clips[clip] = m.anim;
  }
  for (Entry& e : song) {
    if (e.kind != kQb || e.full != mid) continue;
    const uint32_t fk = FileKey(e.data);
    std::vector<OutItem> items = ghqb::ReadQbItems(e.data, fk);
    for (OutItem& it : items) {
      if (it.key != K(dlc + "_performance") || it.type != 0x0C || !it.value) continue;
      auto events = std::make_shared<qb::Value>(*it.value);
      auto param = [](const ValuePtr& ev, const char* name) -> std::optional<uint32_t> {
        const qb::Comp* p = Last(ev->comps, K("params"));
        return p && p->v ? WordOf(Last(p->v->comps, K(name))) : std::nullopt;
      };
      std::set<std::pair<uint32_t, uint32_t>> in_clips;  // (time, the drummer's anim) of the band's clips
      for (const ValuePtr& ev : events->elems) {
        if (!ev || ev->ref || WordOf(Last(ev->comps, K("scr"))) != K("Band_PlayClip")) continue;
        const auto c = clips.find(param(ev, "clip").value_or(0));
        if (c != clips.end()) in_clips.insert({WordOf(Last(ev->comps, K("time"))).value_or(0), c->second});
      }
      std::vector<ValuePtr> left;
      for (const ValuePtr& ev : events->elems) {
        const auto anim = ev && !ev->ref && WordOf(Last(ev->comps, K("scr"))) == K("Band_PlaysimpleAnim") &&
                                  param(ev, "name") == kDrummer
                              ? param(ev, "anim")
                              : std::nullopt;
        if (!anim || *anim == kNone) {
          left.push_back(ev);
          continue;
        }
        ++made;
        const uint32_t time = WordOf(Last(ev->comps, K("time"))).value_or(0);
        if (in_clips.count({time, *anim})) continue;
        left.push_back(EventV(time, K("Band_PlayClip"),
                              StructV({C(0x0D, K("clip"), WordV(KeyWith(*anim, "_drummer_clip"))),
                                       C(0x01, K("startframe"), WordV(0))})));
        if (std::find(anims.begin(), anims.end(), *anim) == anims.end()) anims.push_back(*anim);
      }
      events->elems = std::move(left);
      it.value = events;
    }
    if (made) e.data = MakeQb(fk, items);
    break;
  }
  if (!made) return song_pak;
  for (Entry& e : song) {
    if (e.kind != kQb || e.full != scripts) continue;
    const uint32_t fk = FileKey(e.data);
    std::vector<OutItem> items = ghqb::ReadQbItems(e.data, fk);
    for (const uint32_t a : anims) {
      const uint32_t names[] = {kDrummer, K("vocalist"), K("bassist"), K("guitarist")};
      std::vector<qb::Comp> members;
      for (const uint32_t m : names) members.push_back(C(0x0D, m, WordV(m == kDrummer ? a : kNone)));
      items.push_back(Item(KeyWith(a, "_drummer_clip"), 0x0A,
                           StructV({C(0x0A, K("startnodes"), StructV({C(0x0D, kDrummer, WordV(K("drummer_start")))})),
                                    C(0x0A, kAnims, StructV(std::move(members)))})));
    }
    e.data = MakeQb(fk, items);
    return ghqb::WritePak(song);
  }
  throw Failure("the song pak without its song scripts");
}

// The animations the clips a song plays name (their members' and their cameras') that neither its pak nor `mocap`
// holds, from the disc paks that do: GH Metallica's permanent animations, the drummers' captures, a clip shared with
// another song. `events`: the array of the song's events the clips are played from.
std::vector<Entry> MissingClipAnims(Shared& sh, const std::vector<Entry>& song, const std::string& dlc,
                                    const std::string& events, const std::vector<Entry>& disc,
                                    const std::vector<Entry>* mocap) {
  std::vector<Entry> out;
  if (sh.clip_paks.empty()) return out;
  std::set<uint32_t> played, have;
  for (const std::vector<Entry>* src : std::initializer_list<const std::vector<Entry>*>{&song, &disc, mocap}) {
    if (!src) continue;
    for (const Entry& e : *src)
      if (e.kind == kSka) have.insert({e.full, e.name});
  }
  for (const Entry& e : song) {
    if (e.kind != kQb) continue;
    for (const QbItem& it : Items(e.data)) {
      if (it.key != K(dlc + events) || it.type != 0x0C) continue;
      const ValuePtr list = Decode(e.data, it);
      for (const ValuePtr& ev : list ? list->elems : std::vector<ValuePtr>()) {
        if (!ev || ev->ref || WordOf(Last(ev->comps, K("scr"))) != K("Band_PlayClip")) continue;
        const qb::Comp* p = Last(ev->comps, K("params"));
        if (const auto clip = p && p->v ? WordOf(Last(p->v->comps, K("clip"))) : std::nullopt) played.insert(*clip);
      }
    }
  }
  std::function<void(uint8_t, const ValuePtr&)> walk = [&](uint8_t type, const ValuePtr& v) {
    if (!v || v->ref) return;
    if (type == 0x0D) {
      if (have.count(v->word)) return;
      if (const Entry* e = sh.ClipAnim(v->word)) {
        have.insert({e->full, e->name});
        out.push_back(*e);
      }
    } else if (type == 0x0A) {
      for (const qb::Comp& c : v->comps) walk(c.type, c.v);
    } else if (type == 0x0C) {
      for (const ValuePtr& e : v->elems) walk(v->array_type, e);
    }
  };
  for (const Entry& e : song) {  // the clips: in the song's scripts, GH5's and Band Hero's in its .perf.xml.qb
    if (e.kind != kQb) continue;
    for (const QbItem& it : Items(e.data))
      if (it.type == 0x0A && played.count(it.key)) walk(0x0A, Decode(e.data, it));
  }
  return out;
}

void WriteFile(const std::filesystem::path& p, Span d, uint64_t& bytes) {
  std::ofstream f(p, std::ios::binary);
  f.write(reinterpret_cast<const char*>(d.data()), std::streamsize(d.size()));
  if (!f) throw Failure("not written: " + p.string());
  bytes += d.size();
}

std::string LoopName(const Shared& sh, uint32_t k) {
  auto it = sh.loop_names.find(k);
  return it != sh.loop_names.end() && K(it->second) == k ? it->second : "#" + Hex8(k);
}

// build_mocap_test.loops_txt.
std::string LoopsTxt(const Shared& sh, const std::map<uint32_t, ValuePtr>& sets) {
  std::string out =
      "# The loop sets the songs' anim structs name: globals of the game's, made at its start.\n";
  std::function<void(uint8_t, const qb::Value&, const std::string&)> walk = [&](uint8_t type, const qb::Value& v,
                                                                                 const std::string& path) {
    if (type == 0x0A && !v.ref) {
      for (const qb::Comp& c : v.comps) walk(c.type, *c.v, path + "." + LoopName(sh, c.name));
    } else if (type == 0x0C && v.array_type == 0x0D) {
      std::string line = path.substr(1) + " =";
      std::string names;
      for (size_t i = 0; i < v.elems.size(); ++i) names += (i ? " " : "") + LoopName(sh, v.elems[i]->word);
      out += path.substr(1) + " = " + names + "\n";
    } else {
      throw Failure("a loop set's leaf that is not an array of names: " + path.substr(1));
    }
  };
  for (const auto& [k, v] : sets) walk(0x0A, *v, "." + LoopName(sh, k));
  return out;
}

// --- each game's loops, with names of their own -----------------------------------------------------------------------

// WoR kept many of the older games' body loops under the names they had, made again: another length, another motion. The
// songs of a disc play their own game's: each loop set a song names comes from the disc's loop pak (kLoopPaks) into one
// archive of the game's folder (loops/data/pak/archive/anim_loops_<game>.pak.xen, in the layout of WoR's anim_loops),
// its loops, their cameras (_c01 to _c03), the set and its list renamed with the game's tag (_ghm), so nothing of WoR's
// is touched and two games never share a name. Another game's version of a loop is another loop: the discs' differ too.
// A loop identical to WoR's keeps WoR's name and stays out. loops.txt gives the game the sets and the lists.
struct GameLoops {
  struct Set {
    uint32_t set = 0, list = 0;                      // what the .perf names
    std::vector<uint32_t> names;                     // the list: the loops and their cameras, by their names here
    std::unordered_map<uint32_t, uint32_t> renamed;  // a loop's name on the disc -> here
  };

  Shared& sh;
  const std::string tag;
  const std::filesystem::path path;  // the archive's, without ".pak.xen"
  std::ofstream pab;
  std::unique_ptr<gh::ArchiveWriter> archive;
  gh::ArchiveReader wor_loops;
  std::unordered_map<uint32_t, Bytes> wor_permanent;
  std::map<std::tuple<uint32_t, uint32_t, std::string>, std::optional<Set>> brought;
  std::map<std::pair<uint32_t, std::string>, uint32_t> anims;  // (the disc's name, the skeleton) -> the name here
  std::map<uint32_t, ValuePtr> sets;
  std::map<uint32_t, std::vector<uint32_t>> lists;
  std::map<std::vector<uint32_t>, uint32_t> own_lists;  // a song's own list: its names -> its key
  std::optional<std::vector<Entry>> permanent;          // the disc's permanent animations (band_playloop's)
  std::set<uint32_t> in_archive;  // the disc's names of the loops the last song (Song) plays from the archive
  uint64_t bytes = 0;

  GameLoops(Shared& shared, const std::string& game, const std::filesystem::path& wor_data,
            const std::filesystem::path& out_dir)
      : sh(shared), tag("_" + game), path(out_dir / "loops" / "data" / "pak" / "archive" / ("anim_loops_" + game)) {
    const std::filesystem::path archives = wor_data / "pak" / "archive";
    if (!wor_loops.Open(archives / "anim_loops.pak.xen", archives / "anim_loops.pab.xen"))
      throw Failure("WoR's anim_loops archive not found");
    for (Entry& e : Entries(gh::Inflate(ReadFileBytes(wor_data / "compressed" / "PAK" / "perm_anims.pak.xen"))))
      if (e.kind == kSka) wor_permanent[e.name] = std::move(e.data);
    for (const char* w : kLoopSetWords) sh.loop_names.try_emplace(K(w), w);
  }

  static uint32_t Camera(uint32_t anim, int i) { return i ? KeyWith(anim, "_c0" + std::to_string(i)) : anim; }
  static std::string SkeletonTag(const std::string& skeleton) {
    return skeleton.empty() ? "" : skeleton.substr(skeleton.find_last_of('_'));
  }
  std::optional<Bytes> WorAnim(uint32_t key) const {
    if (const auto it = wor_permanent.find(key); it != wor_permanent.end()) return it->second;
    return wor_loops.ReadKey(key);
  }
  // The key of the name `key` with `tail` after it, known to loops.txt when `key`'s name is.
  uint32_t Named(uint32_t key, const std::string& tail) {
    const uint32_t made = KeyWith(key, tail);
    if (const auto it = sh.loop_names.find(key); it != sh.loop_names.end()) {
      const std::string name = it->second + tail;
      sh.loop_names.try_emplace(made, name);
    }
    return made;
  }

  void Put(uint32_t key, const Bytes& data) {
    if (!archive) {
      std::error_code ec;
      std::filesystem::create_directories(path.parent_path(), ec);
      pab.open(path.string() + ".pab.xen", std::ios::binary);
      if (!pab) throw Failure("not written: " + path.string() + ".pab.xen");
      archive = std::make_unique<gh::ArchiveWriter>(pab);
    }
    archive->AddKeyed(key, kSka, data);
  }

  // A loop of `from` and its cameras into the archive, played on `skeleton` (GH Metallica's band's: the mic chain made
  // for WoR's); its name here, its names put in `list`. Nothing when `from` does not hold it.
  std::optional<uint32_t> Anim(uint32_t anim, const std::vector<Entry>& from, const std::string& skeleton,
                               std::vector<uint32_t>& list) {
    std::array<const Entry*, 4> group{};
    for (const Entry& e : from)
      for (int i = 0; i < 4; ++i)
        if (e.kind == kSka && !group[i] && e.name == Camera(anim, i)) group[i] = &e;
    if (!group[0]) return std::nullopt;
    const auto [it, fresh] = anims.try_emplace({anim, skeleton}, 0);
    if (fresh) {
      bool same = skeleton.empty();
      for (int i = 0; i < 4 && same; ++i) {
        const auto theirs = WorAnim(Camera(anim, i));
        same = theirs ? group[i] && *theirs == group[i]->data : !group[i];
      }
      it->second = same ? anim : Named(anim, tag + SkeletonTag(skeleton));
      for (int i = 0; i < 4 && !same; ++i) {
        if (!group[i]) continue;
        if (i || skeleton.empty()) {
          Put(Camera(it->second, i), group[i]->data);
          continue;
        }
        Bytes d = group[i]->data;
        if (auto with_chain = venue_wt::MicTracks(d, sh.mic_rotations)) d = std::move(*with_chain);
        Put(it->second, venue_wt::ShiftMicChain(d, sh.Shift(skeleton)));
      }
    }
    for (int i = 0; i < 4; ++i)
      if (const uint32_t k = Camera(it->second, i); group[i] && std::find(list.begin(), list.end(), k) == list.end())
        list.push_back(k);
    return it->second;
  }

  static ValuePtr Renamed(uint8_t type, const ValuePtr& v, const std::unordered_map<uint32_t, uint32_t>& to) {
    if (!v || v->ref) return v;
    auto out = std::make_shared<qb::Value>(*v);
    if (type == 0x0A) {
      for (qb::Comp& c : out->comps) c.v = Renamed(c.type, c.v, to);
    } else if (type == 0x0C) {
      for (ValuePtr& e : out->elems) e = Renamed(v->array_type, e, to);
    } else if (type == 0x0D) {
      if (const auto it = to.find(v->word); it != to.end()) out->word = it->second;
    }
    return out;
  }
  static void Names(uint8_t type, const ValuePtr& v, std::vector<uint32_t>& out) {
    if (!v || v->ref) return;
    if (type == 0x0A) {
      for (const qb::Comp& c : v->comps) Names(c.type, c.v, out);
    } else if (type == 0x0C) {
      for (const ValuePtr& e : v->elems) Names(v->array_type, e, out);
    } else if (type == 0x0D && std::find(out.begin(), out.end(), v->word) == out.end()) {
      out.push_back(v->word);
    }
  }

  // The set `set` of the disc's loop pak `pak`, played on `skeleton`; null when the disc has no such pak or set.
  const Set* Bring(uint32_t pak, uint32_t set, const std::string& skeleton) {
    const auto [it, fresh] = brought.try_emplace({pak, set, skeleton});
    if (!fresh) return it->second ? &*it->second : nullptr;
    const char* name = LoopPakName(pak);
    const ValuePtr value = sh.ghm.FirstOfType(set, 0x0A);
    const std::string file = std::string("DATA/COMPRESSED/PAK/") + (name ? name : "") + ".pak.xen";
    if (!name || !value || !sh.files->Exists(file)) return nullptr;
    std::vector<Entry> from = Entries(gh::Inflate(ReadSource(*sh.files, file)));
    if (sh.ska_v0) SkaV0ToCurrent(from);
    Set s;
    std::vector<uint32_t> loops;
    Names(0x0A, value, loops);
    for (const uint32_t a : loops)
      if (const auto here = Anim(a, from, skeleton, s.names)) s.renamed[a] = *here;
    if (s.names.empty()) return nullptr;  // its loops are in another pak: a capture's (BandLoopsOf)
    const bool same = std::all_of(s.renamed.begin(), s.renamed.end(), [](const auto& r) { return r.first == r.second; });
    const ValuePtr theirs = sh.wor.FirstOfType(set, 0x0A);
    const std::string tail = tag + SkeletonTag(skeleton);
    sh.loop_names.try_emplace(pak, name);
    if (K(std::string(name) + "_set") == set) sh.loop_names.try_emplace(set, std::string(name) + "_set");
    if (same && theirs && Canon(0x0A, theirs) == Canon(0x0A, value) && WorList(pak)) {
      s.set = set;
      s.list = pak;
    } else {
      s.set = Named(set, tail);
      s.list = Named(pak, tail);
      sets[s.set] = Renamed(0x0A, value, s.renamed);
      lists[s.list] = s.names;
    }
    it->second = std::move(s);
    return &*it->second;
  }
  bool WorList(uint32_t pak) const {
    const ValuePtr all = sh.wor.FirstOfType(K("g_gh5_anim_sets"), 0x0A);
    return all && Last(all->comps, pak);
  }

  // A song's .perf and its band_playloop events with the names here. `skeletons`: the members' (MemberSkeletons);
  // `singer`: 1 when the singer plays a guitar, 2 a bass: he is stored as that part and plays the rhythm's loops, so
  // that part's list has them too. `own_sets`: the sets the song pak brings itself (BandLoopsOf).
  void Song(std::vector<Entry>& song, const std::string& dlc, const std::unordered_map<uint32_t, std::string>& skeletons,
            int singer, const std::map<uint32_t, ValuePtr>& own_sets) {
    Entry* perf = nullptr;
    Entry* xml = nullptr;
    for (Entry& e : song) {
      if (e.kind == kPerf && !perf) perf = &e;
      if (e.kind == kQb && e.full == K("songs\\" + dlc + ".perf.xml.qb")) xml = &e;
    }
    in_archive.clear();
    if (!perf) return;
    // The loops an event gives a member for a man or a woman, in place of the set's.
    std::map<std::pair<int, uint32_t>, std::vector<uint32_t>> events;  // (0 male / 1 female, member) -> loops
    const uint32_t sexes[] = {K("male"), K("female")};
    for (const QbItem& it : xml ? Items(xml->data) : std::vector<QbItem>()) {
      if (it.key != K(dlc + "_scriptevents") || it.type != 0x0C) continue;
      const ValuePtr all = Decode(xml->data, it);
      for (const ValuePtr& ev : all ? all->elems : std::vector<ValuePtr>()) {
        if (!ev || ev->ref || WordOf(Last(ev->comps, K("scr"))) != K("band_playloop")) continue;
        const qb::Comp* p = Last(ev->comps, K("params"));
        const auto who = p && p->v ? WordOf(Last(p->v->comps, K("name"))) : std::nullopt;
        for (int x = 0; who && x < 2; ++x)
          if (const auto loop = WordOf(Last(p->v->comps, sexes[x]))) events[{x, *who}].push_back(*loop);
      }
    }
    std::array<std::unordered_map<uint32_t, uint32_t>, 2> event_names;
    Bytes& d = perf->data;
    std::vector<std::pair<size_t, bool>> records;  // where each one's loops are, a woman's
    size_t at = 0x1C;
    for (uint32_t i = 0, count = W(d, 8); i < count; ++i) {
      const uint32_t record = W(d, at), n = W(d, at + 4), type = W(d, at + 8);
      if (type == kActorLoops) {
        const bool female = record == K("car_female_anim_struct_" + dlc) || record == K("car_female_alt_anim_struct_" + dlc);
        for (uint32_t j = 0; j < n; ++j) records.emplace_back(at + 12 + size_t(j) * 0x6C, female);
      } else if (type != kCamNote) {
        break;
      }
      at += 12 + size_t(n) * (type == kActorLoops ? 0x6C : 7);
    }
    // Every record's sets first: an event's loop can be of another one's (a song's with a set for its own band).
    std::vector<std::array<const Set*, 4>> got;
    for (const auto& [where, female] : records) got.push_back(Members(d, where, skeletons, own_sets));
    for (size_t r = 0; r < records.size(); ++r)
      MemberLists(d, records[r].first, got[r], got, singer, events, records[r].second, event_names[records[r].second]);
    // In place: a component's name and its value come together.
    for (size_t w = 0; xml && w + 8 <= xml->data.size(); w += 4) {
      for (int x = 0; x < 2; ++x) {
        if (gh::BE32(xml->data, w) != sexes[x]) continue;
        const auto it = event_names[x].find(gh::BE32(xml->data, w + 4));
        if (it != event_names[x].end()) gh::PutBE32(xml->data, w + 4, it->second);
      }
    }
  }

  // A record's members with the disc's sets; the ones brought.
  std::array<const Set*, 4> Members(Bytes& d, size_t at, const std::unordered_map<uint32_t, std::string>& skeletons,
                                    const std::map<uint32_t, ValuePtr>& own_sets) {
    std::array<const Set*, 4> got{};
    for (int m = 0; m < 4; ++m) {
      const size_t member = at + size_t(m) * 24;
      const uint32_t set = W(d, member + 4);
      const auto skeleton = skeletons.find(kLoopMembers[m][1]);
      std::string on = skeleton != skeletons.end() ? skeleton->second : "";
      if (!on.empty() && sh.Shift(on).empty()) on.clear();
      if (own_sets.count(set)) continue;
      got[m] = Bring(W(d, member), set, on);
      if (got[m]) {
        Put32(d, member, got[m]->list);
        Put32(d, member + 4, got[m]->set);
        for (const auto& [loop, here] : got[m]->renamed)
          for (int c = 0; c < 4; ++c) in_archive.insert(Camera(loop, c));
      } else if (!sh.wor.FirstData(set) || !WorList(W(d, member))) {
        Fallback(d, member, m == 2 ? "L_SING_JeffS_LowKey_anims" : "L_GUIT_JeffS_LowKey_anims");
      }
    }
    {  // the drummer's: WoR's own hits need WoR's list (Band Hero's two songs of No Doubt name a pak of their clips)
      const size_t member = at + 96;
      if (!own_sets.count(W(d, member + 4)) && !sh.wor.FirstData(W(d, member + 4)))
        Fallback(d, member, "L_DRUM_Loops_Standard_anims");
      if (!WorList(W(d, member))) Put32(d, member, K("L_DRUM_Loops_Standard_anims"));
    }
    return got;
  }

  // The lists of a record whose members load more than their sets' loops. `all_got`: every record's sets.
  void MemberLists(Bytes& d, size_t at, const std::array<const Set*, 4>& got,
                   const std::vector<std::array<const Set*, 4>>& all_got, int singer,
                   const std::map<std::pair<int, uint32_t>, std::vector<uint32_t>>& events, bool female,
                   std::unordered_map<uint32_t, uint32_t>& event_names) {
    for (int m = 0; m < 3; ++m) {
      std::vector<uint32_t> names = got[m] ? got[m]->names : std::vector<uint32_t>();
      if (names.empty()) {  // WoR's own list, or a set the song pak brings
        const ValuePtr all = sh.wor.FirstOfType(K("g_gh5_anim_sets"), 0x0A);
        if (const qb::Comp* c = all ? Last(all->comps, W(d, at + size_t(m) * 24)) : nullptr; c && c->v) {
          for (const ValuePtr& e : c->v->elems)
            if (e) names.push_back(e->word);
        }
      }
      const size_t set_names = names.size();
      auto add = [&](uint32_t k) {
        if (std::find(names.begin(), names.end(), k) == names.end()) names.push_back(k);
      };
      if (got[3] && singer == m + 1)
        for (const uint32_t k : got[3]->names) add(k);
      const auto ev = events.find({female ? 1 : 0, kLoopMembers[m][1]});
      for (const uint32_t loop : ev != events.end() ? ev->second : std::vector<uint32_t>()) {
        std::optional<uint32_t> here;
        const auto find = [&](const std::array<const Set*, 4>& in) {
          for (int o = 0; o < 4 && !here; ++o) {
            const Set* s = in[size_t(o + m) % 4];
            if (!s) continue;
            const auto r = s->renamed.find(loop);
            if (r == s->renamed.end()) continue;
            here = r->second;
            for (int c = 0; c < 4; ++c)
              if (const uint32_t k = Camera(*here, c); std::find(s->names.begin(), s->names.end(), k) != s->names.end()) add(k);
          }
        };
        find(got);
        for (const auto& other : all_got) find(other);
        if (!here) {
          std::vector<uint32_t> more;
          here = Anim(loop, Permanent(), "", more);
          if (here && *here != loop)
            for (const uint32_t k : more) add(k);
        }
        if (here && *here != loop) event_names[loop] = *here;
      }
      if (names.size() == set_names) continue;
      const auto [it, fresh] = own_lists.try_emplace(names, 0);
      if (fresh) {
        const std::string name = "imported_loops" + tag + "_" + std::to_string(own_lists.size());
        it->second = K(name);
        sh.loop_names[it->second] = name;
        lists[it->second] = names;
      }
      Put32(d, at + size_t(m) * 24, it->second);
    }
  }
  static void Fallback(Bytes& d, size_t member, const char* pak) {
    Put32(d, member, K(pak));
    Put32(d, member + 4, K(std::string(pak) + "_set"));
  }
  const std::vector<Entry>& Permanent() {
    if (!permanent) {
      permanent.emplace();
      for (const char* name : {"DATA/COMPRESSED/PAK/perm_anims.pak.xen", "DATA/COMPRESSED/PAK/perm_anims_in_game.pak.xen"}) {
        if (!sh.files->Exists(name)) continue;
        for (Entry& e : Entries(gh::Inflate(ReadSource(*sh.files, name))))
          if (e.kind == kSka) permanent->push_back(std::move(e));
      }
      if (sh.ska_v0) SkaV0ToCurrent(*permanent);
    }
    return *permanent;
  }

  // The archive's index, once every song is made; how many animations it holds.
  size_t Finish() {
    if (!archive) return 0;
    const Bytes index = archive->Index();
    WriteFile(path.string() + ".pak.xen", index, bytes);
    pab.close();
    if (!pab) throw Failure("not written: " + path.string() + ".pab.xen");
    bytes += archive->data_size();
    return archive->count();
  }

  std::string ListsTxt() const {
    std::string out = lists.empty() ? "" : "# The animations each set needs: the game loads a member's with the song.\n";
    for (const auto& [list, names] : lists) {
      out += LoopName(sh, list) + " =";
      for (const uint32_t n : names) out += " " + LoopName(sh, n);
      out += "\n";
    }
    return out;
  }
};

// The words a song pak's scripts and events hold, without its charts.
bool NamesAnims(const Entry& e, const std::string& dlc) { return e.kind == kQb && e.full != K("songs\\" + dlc + ".mid.qb"); }

// A song pak's animations that are not needed there: the loops the song plays from the archive now (a capture's pak has
// its band's), and those named as WoR's permanent ones, which are always loaded: one no clip names (GH Metallica's and
// GH Van Halen's kit hits, GH_Drum_*) goes, one a clip does (World Tour's SING_Jeff_Lowkey_*) and is not WoR's takes the
// game's tag, its cameras with it. `named`: names the band's own sets use.
void WithoutNameClashes(std::vector<Entry>& song, const std::string& dlc, const GameLoops& loops,
                        const std::set<uint32_t>& named) {
  std::set<uint32_t> words = named, clash;
  for (const Entry& e : song) {
    if (NamesAnims(e, dlc))
      for (size_t at = 0; at + 4 <= e.data.size(); at += 4) words.insert(gh::BE32(e.data, at));
  }
  std::erase_if(song, [&](const Entry& e) {
    if (e.kind != kSka) return false;
    if (loops.in_archive.count(e.name) && !words.count(e.name)) return true;
    const auto theirs = loops.wor_permanent.find(e.name);
    if (theirs == loops.wor_permanent.end()) return false;
    if (!words.count(e.name)) return true;
    if (theirs->second != e.data && !named.count(e.name)) clash.insert(e.name);
    return false;
  });
  if (clash.empty()) return;
  std::unordered_map<uint32_t, uint32_t> to;
  for (const uint32_t k : clash)
    for (int i = 1; i < 4; ++i)
      if (const uint32_t c = GameLoops::Camera(k, i); clash.count(c)) to[c] = GameLoops::Camera(KeyWith(k, loops.tag), i);
  for (const uint32_t k : clash) to.try_emplace(k, KeyWith(k, loops.tag));
  for (Entry& e : song) {
    if (NamesAnims(e, dlc)) e.data = SwapWords(e.data, to);
    if (e.kind != kSka) continue;
    const auto it = to.find(e.name);
    if (it == to.end()) continue;
    if (e.full == e.name) e.full = it->second;
    e.name = it->second;
  }
}

// The cameras of the clips a song plays whose animation is nowhere, on the disc neither (Smash Hits' and GH5's name some
// they never had): `none`, which the game takes as no camera at that place, so the cut goes to another one instead of a
// camera that never moves. How many.
int WithoutLostCameras(std::vector<Entry>& song, const std::string& dlc, const GameLoops& loops) {
  std::set<uint32_t> have;
  for (const Entry& e : song)
    if (e.kind == kSka) have.insert({e.full, e.name});
  std::unordered_map<uint32_t, uint32_t> lost;
  const uint32_t lists[] = {K("cameras"), K("vocalist_cameras"), K("bassist_cameras"), K("guitarist_cameras"),
                            K("secondary_cameras")};
  for (const Entry& e : song) {
    if (!NamesAnims(e, dlc)) continue;
    for (const QbItem& it : Items(e.data)) {
      if (it.type != 0x0A) continue;
      const ValuePtr clip = Decode(e.data, it);
      for (const qb::Comp& c : clip ? clip->comps : std::vector<qb::Comp>()) {
        if (c.type != 0x0C || !c.v || std::find(std::begin(lists), std::end(lists), c.name) == std::end(lists)) continue;
        for (const ValuePtr& camera : c.v->elems) {
          const auto anim = camera ? WordOf(Last(camera->comps, K("anim"))) : std::nullopt;
          if (anim && *anim != kNone && !have.count(*anim) && !loops.wor_permanent.count(*anim)) lost[*anim] = kNone;
        }
      }
    }
  }
  if (lost.empty()) return 0;
  for (Entry& e : song)
    if (NamesAnims(e, dlc)) e.data = SwapWords(e.data, lost);
  return int(lost.size());
}

// The cuts to a clip's camera (the .perf's moment notes) at the clip's own time, as on the disc: a cut's time is taken to
// a whole frame, up to 33 ms before its clip, and until the clip starts its camera is where the last one left it, so the
// cut began with a flash of another place. How many moved.
int CutsWithTheirClips(std::vector<Entry>& song, const std::string& dlc) {
  constexpr uint32_t kNear = 150;  // ms: GH World Tour's Aggro has its first cut 133 ms before the clip
  Entry* perf = nullptr;
  std::unordered_map<uint32_t, uint32_t> clips;       // a clip -> the places its cameras fill, a bit each
  std::vector<std::pair<uint32_t, uint32_t>> plays;   // time -> the clip
  const std::pair<uint32_t, uint32_t> lists[] = {{K("cameras"), 0}, {K("vocalist_cameras"), 0},
                                                 {K("bassist_cameras"), 3}, {K("guitarist_cameras"), 6},
                                                 {K("secondary_cameras"), 9}};
  for (Entry& e : song) {
    if (e.kind == kPerf && !perf) perf = &e;
    if (!NamesAnims(e, dlc)) continue;
    for (const QbItem& it : Items(e.data)) {
      if (it.type == 0x0C && it.key == K(dlc + "_scriptevents")) {
        const ValuePtr all = Decode(e.data, it);
        for (const ValuePtr& ev : all ? all->elems : std::vector<ValuePtr>()) {
          if (!ev || ev->ref || WordOf(Last(ev->comps, kScr)) != K("band_playclip")) continue;
          const qb::Comp* p = Last(ev->comps, K("params"));
          const auto clip = p && p->v ? WordOf(Last(p->v->comps, K("clip"))) : std::nullopt;
          if (clip) plays.emplace_back(WordOf(Last(ev->comps, kTime)).value_or(0), *clip);
        }
      }
      if (it.type != 0x0A) continue;
      const ValuePtr clip = Decode(e.data, it);
      for (const qb::Comp& c : clip ? clip->comps : std::vector<qb::Comp>()) {
        const auto list = std::find_if(std::begin(lists), std::end(lists), [&](const auto& l) { return l.first == c.name; });
        if (c.type != 0x0C || !c.v || list == std::end(lists)) continue;
        for (uint32_t i = 0; i < c.v->elems.size(); ++i) {
          const ValuePtr& camera = c.v->elems[i];
          if (!camera || camera->ref) continue;
          const uint32_t place = WordOf(Last(camera->comps, K("slot"))).value_or(list->second + i);
          if (place < 10) clips[it.key] |= 1u << place;
        }
      }
    }
  }
  if (!perf || plays.empty()) return 0;
  PerfCams cams = ReadPerfCams(perf->data);
  std::vector<Cam>& moments = cams.notes[K("momentcameras")];
  std::map<uint32_t, uint32_t> moved;  // a cut's time -> its clip's
  for (const Cam& m : moments) {
    const uint32_t place = m.note >= 3 && m.note <= 6 ? m.note - 3 : m.note >= 90 && m.note <= 99 ? m.note - 90 : 10;
    std::optional<uint32_t> at;
    for (const auto& [time, clip] : plays) {
      if (time < m.t || time > m.t + kNear) continue;
      if (const auto c = clips.find(clip); c == clips.end() || !(c->second >> place & 1)) continue;
      at = std::min(at.value_or(time), time);
    }
    if (at && *at > m.t) moved[m.t] = *at;
  }
  // Only where nothing else is cut to in between, and the cut keeps a length.
  const char* const sections[] = {"autocutcameras", "momentcameras"};
  for (const char* section : sections)
    for (const Cam& c : cams.notes[K(section)])
      std::erase_if(moved, [&](const auto& m) {
        return (c.t > m.first && c.t <= m.second) || (c.t == m.first && c.length <= m.second - m.first);
      });
  if (moved.empty()) return 0;
  for (const char* section : sections) {
    size_t at = cams.where[K(section)].first + 12;
    for (Cam c : cams.notes[K(section)]) {
      const auto end = moved.find(c.t + c.length);
      if (end != moved.end()) c.length = std::min<uint32_t>(c.length + end->second - end->first, 0xFFFF);
      if (const auto start = moved.find(c.t); start != moved.end()) {
        c.length -= start->second - start->first;
        c.t = start->second;
      }
      Bytes cut;
      AppendCam(cut, c);
      std::copy(cut.begin(), cut.end(), perf->data.begin() + at);
      at += cut.size();
    }
  }
  return int(moved.size());
}

// The song pak with the entries `song`: in place when only their names and words changed (GH5's and Band Hero's paks
// stay as their discs have them), written again otherwise.
Bytes SongPakOf(Bytes pak, const std::vector<Entry>& song) {
  size_t i = 0;
  bool same = true;
  for (; same && 32 * i + 32 <= pak.size(); ++i) {
    const uint32_t kind = gh::BE32(pak, 32 * i);
    if (kind == ghqb::kLast || kind == 0) break;
    same = i < song.size() && kind == song[i].kind && gh::BE32(pak, 32 * i + 8) == song[i].data.size();
  }
  if (!same || i != song.size()) return ghqb::WritePak(song);
  for (i = 0; i < song.size(); ++i) {
    gh::PutBE32(pak, 32 * i + 16, song[i].full);
    gh::PutBE32(pak, 32 * i + 20, song[i].name);
    std::copy(song[i].data.begin(), song[i].data.end(), pak.begin() + 32 * i + gh::BE32(pak, 32 * i + 4));
  }
  return pak;
}

// ghm_package.song_entry: WoR's entry with the table's fields (GH Van Halen's: AddyMills's duration and difficulty
// ratings in place of WoR's placeholders, Unchained's overall_song_volume) and without its dropped keys.
ValuePtr EntryWithFields(const ValuePtr& entry, const OfficialSong* fix) {
  if (!fix || (fix->props.empty() && fix->drop.empty())) return entry;
  std::vector<std::pair<uint32_t, uint32_t>> props;
  for (const auto& [name, value] : fix->props) props.emplace_back(K(name), value);
  std::vector<qb::Comp> comps;
  for (const qb::Comp& c : entry->comps) {
    if (std::find(fix->drop.begin(), fix->drop.end(), c.name) != fix->drop.end()) continue;
    auto it = std::find_if(props.begin(), props.end(), [&](const auto& p) { return p.first == c.name; });
    if (it != props.end()) {
      comps.push_back(C(c.type, c.name, WordV(it->second)));
      props.erase(it);
    } else {
      comps.push_back(c);
    }
  }
  for (const auto& [name, value] : props) comps.push_back(C(0x01, name, WordV(value)));
  return StructV(std::move(comps));
}

}  // namespace

int SongCount(SourceGame game) {
  const SongSource* src = SourceOf(game);
  return src ? int(src->songs.size()) : 0;
}

std::string SongFolderName(SourceGame game) {
  for (const SourceGameInfo& g : SourceGames())
    if (g.game == game) return std::string("imported-songs-") + g.id;
  return "imported-songs";
}

SongImportResult ImportSongs(SourceGame game, const SourceFiles& files, const std::filesystem::path& wor_data,
                             const std::filesystem::path& out_dir, const std::set<std::string>& only, const std::function<void(int, int)>& progress,
                             const std::atomic<bool>* cancel) {
  SongImportResult result;
  const SongSource* src = SourceOf(game);
  if (!src) return result;
  Shared sh;
  sh.files = &files;
  {
    const Bytes index = ReadSource(files, "DATA/COMPRESSED/PAK/qb.pak.xen");
    const Bytes pab = ReadSource(files, "DATA/COMPRESSED/PAK/qb.pab.xen");
    sh.ghm = ReadGlobals(gh::Inflate(index), gh::Inflate(pab));
  }
  {
    const Bytes index = ReadFileBytes(wor_data / "compressed" / "PAK" / "qb.pak.xen");
    const Bytes pab = ReadFileBytes(wor_data / "compressed" / "PAK" / "qb.pab.xen");
    sh.wor = ReadGlobals(gh::Inflate(index), gh::Inflate(pab));
    sh.wor_texts = GameTexts16(gh::Inflate(ReadFileBytes(wor_data / "compressed" / "PAK" / "qs.pak.xen")));
  }
  if (!src->renamed) {  // GH Metallica's band skeletons, WoR's Axel, the mic chain's bind rotations
    const Bytes pak = gh::Inflate(ReadSource(files, "DATA/COMPRESSED/PAK/global_rag_skel.pak.xen"));
    for (const auto& [profile, skel] : src->band_skeletons ? std::span(kProfileSkeletons)
                                                           : std::span<const std::pair<const char*, const char*>>()) {
      const uint32_t want = gh::Key(std::string("skeletons\\") + skel + ".ske");
      for (const gh::PakEntry& e : gh::PakEntries(pak)) {
        if (e.full == want) sh.ghm_skeletons[skel] = gh::Unwrap(Span(pak).subspan(e.at, e.size));
      }
    }
    gh::ArchiveReader a;
    const std::filesystem::path archives = wor_data / "pak" / "archive";
    std::optional<Bytes> axel, drummer;
    for (const auto& name : {"cas_pieces", "cas_globalarchive"}) {
      if (!a.Open(archives / (std::string(name) + ".pak.xen"), archives / (std::string(name) + ".pab.xen"))) continue;
      if (!axel)
        if (auto d = a.Read("skeletons\\GH_Rocker_Axel_1.ske")) axel = std::move(*d);
      if (!drummer)
        if (auto d = a.Read("skeletons\\GH_Drummer_Axel_1.ske")) drummer = std::move(*d);
    }
    if (!axel || !drummer) throw Failure("WoR's Axel skeletons not found");
    sh.wor_axel = std::move(*axel);
    sh.drum = DrumBindsOf(*drummer);
    // GSB_S_Metallica_NoTempo_01_short (the mic chain's bind rotations) in the permanent anims; GH Van Halen's band
    // skeletons have WoR's mic chain (no shift: none needed)
    if (src->band_skeletons) {
      const std::vector<Entry>& perm = sh.Pak("perm_anims_in_game.pak.xen");
      const Bytes* gsb = nullptr;
      for (const Entry& e : perm)
        if (e.kind == kSka && e.full == gh::Key("GSB_S_Metallica_NoTempo_01_short")) gsb = &e.data;
      if (!gsb) throw Failure("GH Metallica's GSB_S_Metallica_NoTempo_01_short not found");
      sh.mic_rotations = venue_wt::MicBindRotations(*gsb);
      std::set<uint32_t> poses;
      for (const char* table : kFingerTables)
        if (const ValuePtr v = sh.ghm.FirstData(K(table)))
          for (const qb::Comp& c : v->comps) poses.insert(WordOf(&c).value_or(kNone));
      for (const Entry& e : sh.Pak("perm_anims.pak.xen"))
        if (e.kind == kSka && poses.count(e.name)) sh.finger_poses[e.name] = venue_wt::LeftFingerPose(e.data);
    }
  }
  sh.band_loops = src->band_loops;
  sh.ska_v0 = src->ska_v0;
  sh.clip_paks = ClipPaksOf(game);
  for (const KeyName& k : src->loop_anim_paks) sh.anim_paks[k.key] = k.name;
  for (const KeyName& k : src->loop_names) sh.loop_names[k.key] = k.name;
  const SongTexts st = src->renamed ? SongTexts{} : ReadSongTexts(files, src->songs);

  std::error_code ec;
  std::filesystem::create_directories(out_dir, ec);
  const auto side_notes = SideCameraNotes(sh.ghm);
  GameLoops loops(sh, SongFolderName(game).substr(std::string_view("imported-songs-").size()), wor_data, out_dir);
  std::vector<const GhmSong*> songs;
  for (const GhmSong& s : src->songs)
    if (only.empty() || only.count(s.dlc)) songs.push_back(&s);
  struct RowOut {
    std::string dlc;
    ValuePtr entry;
  };
  std::vector<RowOut> rows;
  Texts qtexts;
  std::vector<uint32_t> numbers;
  std::vector<std::string> notes;
  std::map<uint32_t, ValuePtr> loop_sets;
  const uint32_t props_key = K(std::string(src->songlist) + "_props");
  const ValuePtr wor_props = sh.wor.FirstData(props_key);
  if (!wor_props) throw Failure(std::string("WoR's ") + src->songlist + "_props not found");
  int done = 0;
  for (const GhmSong* s : songs) {
    if (cancel && cancel->load()) throw Failure("cancelled");
    const std::string dlc = s->dlc, key = s->key, stem = s->stem;
    const OfficialSong* fix = nullptr;
    for (const auto& [d, o] : src->table())
      if (d == dlc) fix = &o;
    const size_t loops_before = loop_sets.size();
    int drummer_clips = 0;
    Merged merged;
    if (src->renamed) {
      merged.pak = GuitarSingerStand(
          RenamedSongPak(gh::Inflate(ReadSource(files, "DATA/COMPRESSED/SONGS/" + stem + "_song.pak.xen")), stem, dlc),
          dlc);
      merged.pak = WithMomentAnims(std::move(merged.pak), files, stem);
      std::vector<Entry> all = Entries(merged.pak);
      std::vector<Entry> more = MissingClipAnims(sh, all, dlc, "_scriptevents", {}, nullptr);
      if (!more.empty()) {
        for (Entry& e : more) {
          e.w3 = all[0].w3;  // the song pak's asset context
          all.push_back(std::move(e));
        }
        merged.pak = ghqb::WritePak(all);
      }
      for (const Entry& e : Entries(merged.pak)) merged.ska += e.kind == kSka;
    } else {
      std::vector<Entry> disc = Entries(gh::Inflate(ReadSource(files, "DATA/COMPRESSED/SONGS/" + stem + "_song.pak.xen")));
      if (src->ska_v0) SkaV0ToCurrent(disc);
      const auto mocap_name = MocapPak(sh.ghm, key);
      const std::vector<Entry>* mocap = mocap_name ? &sh.Pak(*mocap_name) : nullptr;
      Bytes song = SongPak(disc, key, dlc, st, fix, src->star_from_expert, src->song_sets, src->rebuild_drums,
                           side_notes);
      if (src->global_clips) {
        int clips = 0;
        song = WithGlobalClips(song, dlc, sh.ghm, clips);
      }
      song = WithDrummerClips(song, dlc, drummer_clips);
      for (Entry& e : MissingClipAnims(sh, Entries(song), dlc, "_performance", disc, mocap)) disc.push_back(std::move(e));
      merged = MergedSongPak(sh, song, AnimsPak(disc, mocap), disc, dlc, stem, loop_sets);
      if (mocap_name) sh.paks.erase(*mocap_name);  // a song's own capture: not needed again
    }
    std::vector<Entry> inflated = Entries(merged.pak);
    const Bytes* scripts = FileOf(inflated, K("songs\\" + dlc + "_song_scripts.qb"));
    if (!scripts) throw Failure("the merged song pak without its song scripts");
    std::vector<std::string> words;
    if (merged.singer_plays || (src->global_clips && SingerAtMicWithInstrument(sh.ghm, key))) {
      words.push_back("vocalist_guitar");
      if (SingerPlaysBass(*scripts)) words.push_back("vocalist_bass");
    }
    // GH5's and Band Hero's songs with a band of their own are the guests' (Band_JohnnyCash, ...): the game plays their
    // clips while that game's guests are on (GHWoRRecomp's src/imported_characters.cpp g_guest_songs), otherwise as
    // WoR plays them.
    if (!src->renamed && WorBand(sh.wor, dlc)) words.push_back("default_band");
    // Lars's and Alex's captures, on their own kits; another band's drummer (WithDrummerClips) hits the standard one.
    if (!drummer_clips && !DrummerAnims(*scripts).empty()) words.push_back("drummer_capture");
    if (merged.kit) words.push_back("kit_notes");
    if (merged.round_flags) words.push_back("round_flags");
    for (const uint32_t e : OwnScriptEvents(inflated, dlc, sh.wor)) words.push_back("event:#" + Hex8(e));
    if (!words.empty()) {
      std::string n = dlc;
      for (const std::string& w : words) n += " " + w;
      notes.push_back(n);
    }
    const auto word = [&](const char* w) { return std::find(words.begin(), words.end(), w) != words.end(); };
    loops.Song(inflated, dlc, src->band_skeletons ? MemberSkeletons(sh, stem) : std::unordered_map<uint32_t, std::string>{},
               word("vocalist_bass") ? 2 : word("vocalist_guitar") ? 1 : 0, loop_sets);
    std::vector<uint32_t> band_names;
    for (const auto& [set, v] : loop_sets) GameLoops::Names(0x0A, v, band_names);
    WithoutNameClashes(inflated, dlc, loops, {band_names.begin(), band_names.end()});
    WithoutLostCameras(inflated, dlc, loops);
    CutsWithTheirClips(inflated, dlc);
    merged.pak = SongPakOf(std::move(merged.pak), inflated);
    merged.ska = int(std::count_if(inflated.begin(), inflated.end(), [](const Entry& e) { return e.kind == kSka; }));
    WriteFile(out_dir / ("b" + dlc + "_song.pak.xen"), merged.pak, result.bytes);
    for (const char* part : {"1", "2", "3", "preview"}) {
      const Bytes bank = ReadSource(files, "DATA/MUSIC/" + key + "_" + part + ".fsb.xen");
      WriteFile(out_dir / ("a" + dlc + "_" + part + ".fsb.xen"),
                Rekey(bank, key + "_" + part, dlc + "_" + part), result.bytes);
    }
    const qb::Comp* entry = nullptr;
    for (const qb::Comp& c : wor_props->comps)
      if (c.name == K(dlc)) {
        entry = &c;
        break;
      }
    if (!entry || !entry->v) throw Failure("WoR's list has no entry for " + dlc);
    rows.push_back({dlc, EntryWithFields(entry->v, fix)});
    for (const qb::Comp& c : entry->v->comps) {
      if (c.type == 0x1C) {
        auto t = sh.wor_texts.find(c.v->word);
        if (t != sh.wor_texts.end()) qtexts.Set(c.v->word, t->second);
      }
    }
    numbers.push_back(uint32_t(std::stoul(dlc.substr(3))));
    char note[160];
    std::snprintf(note, sizeof note, "%s %s: song pak %.1f MB, %d anims, %zu loop sets", dlc.c_str(), stem.c_str(),
                  merged.pak.size() / 1e6, merged.ska, loop_sets.size() - loops_before);
    result.notes.push_back(note);
    ++result.songs;
    if (progress) progress(++done, int(songs.size()));
  }
  const uint32_t pkg = PackageKey(src->display);
  const std::string stem = "cdl" + std::to_string(src->cdl);
  const uint32_t base = K(stem + "_text");
  {  // the text pak
    std::vector<uint32_t> names;
    std::vector<qb::Comp> props;
    for (const RowOut& r : rows) {
      names.push_back(K(r.dlc));
      props.push_back(C(0x0A, K(r.dlc), r.entry));
    }
    const Bytes qb = MakeQb(base, {Item(K(src->songlist), 0x0C, WordsV(0x0D, names)),
                                   Item(props_key, 0x0A, StructV(props))});
    std::vector<std::pair<uint32_t, U16>> lines = qtexts.list;
    std::stable_sort(lines.begin(), lines.end(), [](const auto& a, const auto& b) { return a.second < b.second; });
    const Bytes qs = QsFile(lines);
    std::vector<Entry> te{MakeEntry(kQb, base, K("download_songlist"), qb)};
    const char* langs[] = {".qs.en", ".qs.fr", ".qs.it", ".qs.de", ".qs.es"};
    for (int i = 0; i < 5; ++i) te.push_back(MakeEntry(gh::Key(langs[i]), base + 1 + uint32_t(i), K("download_songlist"), qs));
    const std::pair<const char*, uint32_t> empty_qs[] = {{".qs.en", 0x8B6E4D98}, {".qs.fr", 0xB4424214},
                                                         {".qs.it", 0xDAB9FBEE}, {".qs.de", 0x05A7A551},
                                                         {".qs.es", 0xE8682141}};
    const Bytes empty = Utf16(u"﻿\n\n", false);
    for (const auto& [ext, full] : empty_qs) te.push_back(MakeEntry(gh::Key(ext), full, 0x0179EAC5, empty));
    WriteFile(out_dir / (stem + "_text.pak.xen"), ghqb::WritePak(te), result.bytes);
  }
  {  // the empty QB file, loops.txt, the manifest, songs.txt
    Bytes stem_qb;
    for (uint32_t x : {0u, 0x1Cu, 0x1C000000u, 0u, 0u, 0u, 0u}) A32(stem_qb, x);
    WriteFile(out_dir / (stem + ".pak.xen"), ghqb::WritePak({MakeEntry(kQb, 0xB1392214, 0x0179EAC5, stem_qb)}),
              result.bytes);
    const size_t held = loops.Finish();
    result.bytes += loops.bytes;
    char note[160];
    std::snprintf(note, sizeof note, "%zu animations in the loop archive (%.1f MB), %zu sets, %zu lists", held,
                  loops.bytes / 1e6, loops.sets.size(), loops.lists.size());
    result.notes.push_back(note);
    loop_sets.insert(loops.sets.begin(), loops.sets.end());
    const std::string loops_txt = LoopsTxt(sh, loop_sets) + loops.ListsTxt();
    WriteFile(out_dir / "loops.txt", Span(reinterpret_cast<const uint8_t*>(loops_txt.data()), loops_txt.size()),
              result.bytes);
    const auto [manifest_name, manifest] = SongFolderManifest(src->display, stem, numbers);
    WriteFile(out_dir / manifest_name, manifest, result.bytes);
    std::string text = "# Imported songs' notes for the game.\n";
    for (const std::string& n : notes) text += n + "\n";
    WriteFile(out_dir / "songs.txt", Span(reinterpret_cast<const uint8_t*>(text.data()), text.size()), result.bytes);
  }
  result.loop_sets = int(loop_sets.size());
  return result;
}

std::pair<std::string, std::vector<uint8_t>> SongFolderManifest(std::string_view display, std::string_view stem,
                                                                const std::vector<uint32_t>& numbers) {
  const uint32_t pkg = PackageKey(display);
  char hex[16];
  std::snprintf(hex, sizeof hex, "%x", pkg);
  const std::string name = std::string("cmanifest_") + hex;
  const uint32_t mkey = K(name + ".qb");
  std::vector<qb::Comp> m{C(0x0C, K("package_name_checksums"), WordsV(0x0D, {pkg})),
                          C(0x0D, K("format"), WordV(K("gh6_dlc"))),
                          C(0x03, K("song_pak_stem"), [&] {
                            auto v = std::make_shared<qb::Value>();
                            v->str.assign(stem.begin(), stem.end());
                            return v;
                          }()),
                          C(0x0C, K("songs"), WordsV(0x01, numbers))};
  const Bytes qb = MakeQb(mkey, {Item(0xE57C7C6D, 0x01, WordV(2)), Item(0x53A97911, 0x01, WordV(0)),
                                 Item(K("dlc_manifest"), 0x0C, ArrayV(0x0A, {StructV(m)}))});
  return {name + ".pak.xen", ghqb::WritePak({MakeEntry(kQb, mkey, 0xB2A7DF81, qb)})};
}

#include "song_official.inc"
#include "song_official_ghvh.inc"
#include "song_official_ghsh.inc"
#include "song_official_ghwt_dlc.inc"

// --- a song in World Tour's format from outside its disc ---------------------------------------------------------------

namespace {

// A section's name in kLangs' languages, without its "\u[m]".
using SectionLabel = std::array<U16, 5>;

U16 PlainSection(const U16& text) {
  U16 t = Strip(text);
  if (StartsWith(t, u"\\u[m]")) return Strip(t.substr(5));
  return t;
}

// Every section name of the disc's own songs, once each by its English one.
std::vector<SectionLabel> GameSectionLabels(const std::filesystem::path& wor_data) {
  std::vector<std::filesystem::path> paks;
  std::error_code ec;
  for (const auto& f : std::filesystem::directory_iterator(wor_data / "compressed" / "SONGS", ec)) {
    if (Lower(f.path().filename().string()).ends_with("_song.pak.xen")) paks.push_back(f.path());
  }
  std::sort(paks.begin(), paks.end());
  std::vector<std::vector<SectionLabel>> found(paks.size());
  std::atomic<size_t> next{0};
  auto read = [&] {
    for (size_t i; (i = next++) < paks.size();) {
      try {
        std::array<Texts, 5> t;
        for (const Entry& e : Entries(gh::Inflate(ReadFileBytes(paks[i])))) {
          for (int l = 0; l < 5; ++l)
            if (e.kind == gh::Key(std::string(".qs.") + kLangs[l][0])) t[l] = QsTexts(e.data);
        }
        for (const auto& [k, en] : t[0].list) {
          SectionLabel label;
          for (int l = 0; l < 5; ++l) {
            const U16* x = t[l].Get(k);
            label[l] = PlainSection(x ? *x : en);
          }
          if (!label[0].empty()) found[i].push_back(std::move(label));
        }
      } catch (const std::exception&) {  // a pak of another kind: its names are not there
      }
    }
  };
  std::vector<std::future<void>> workers;
  for (unsigned i = 0; i < std::clamp(std::thread::hardware_concurrency() / 2, 1u, 6u); ++i) {
    workers.push_back(std::async(std::launch::async, read));
  }
  for (auto& w : workers) w.get();
  std::vector<SectionLabel> out;
  std::unordered_set<std::u16string> have;
  for (auto& list : found)
    for (SectionLabel& l : list)
      if (have.insert(l[0]).second) out.push_back(std::move(l));
  return out;
}

// Without the clips neither the song nor the game has: World Tour's downloads name clips of its own disc, and a member
// whose clip is missing would stand still; so he keeps his loops, as Activision's own conversion left him.
// `broken`: animations taken out of the song; the clips and the faces that name one go too.
Bytes WithoutLostClips(const Bytes& song_pak, const std::string& name, const QbGlobals& wor,
                       const std::set<uint32_t>& broken, int& kept, int& lost) {
  auto names_broken = [&](auto&& self, const ValuePtr& v) -> bool {
    if (!v || broken.empty()) return false;
    if (broken.count(v->word)) return true;
    for (const qb::Comp& c : v->comps)
      if (self(self, c.v)) return true;
    for (const ValuePtr& e : v->elems)
      if (self(self, e)) return true;
    return false;
  };
  std::vector<Entry> song = Entries(song_pak);
  const Bytes* scripts = FileOf(song, K("songs\\" + name + "_song_scripts.qb"));
  if (!scripts) throw Failure("the song pak without its song scripts");
  std::set<uint32_t> own;
  for (const QbItem& it : Items(*scripts)) {
    if (broken.empty() || it.type != 0x0A || !names_broken(names_broken, Decode(*scripts, it))) own.insert(it.key);
  }
  kept = lost = 0;
  for (Entry& e : song) {
    if (e.kind != kQb || e.full != K("songs\\" + name + ".mid.qb")) continue;
    const uint32_t fk = FileKey(e.data);
    std::vector<OutItem> items = ghqb::ReadQbItems(e.data, fk);
    for (OutItem& it : items) {
      if (it.key == K(name + "_facial") && it.type == 0x0C && it.value && !broken.empty()) {
        auto left = std::make_shared<qb::Value>(*it.value);
        std::erase_if(left->elems, [&](const ValuePtr& ev) { return names_broken(names_broken, ev); });
        it.value = left->elems.empty() ? ArrayV(0, {}, 0u) : ValuePtr(std::move(left));
      }
      if (it.key != K(name + "_performance") || it.type != 0x0C || !it.value) continue;
      auto left = std::make_shared<qb::Value>(*it.value);
      std::erase_if(left->elems, [&](const ValuePtr& ev) {
        if (!ev) return true;
        const auto scr = WordOf(Last(ev->comps, K("scr")));
        if (!scr) return true;  // a stand-in (GHSDK's)
        if (*scr != K("Band_PlayClip")) return names_broken(names_broken, ev);
        const qb::Comp* p = Last(ev->comps, K("params"));
        const auto clip = p && p->v ? WordOf(Last(p->v->comps, K("clip"))) : std::nullopt;
        const bool there = clip && (own.count(*clip) || wor.Has(*clip));
        ++(there ? kept : lost);
        return !there;
      });
      if (left->elems.empty()) {
        it.value = ArrayV(0, {}, 0u);
      } else {
        it.value = std::move(left);
      }
    }
    e.data = MakeQb(fk, items);
  }
  return ghqb::WritePak(song);
}

// The loop sets the game lacks (World Tour's guests', GHWT:DE's own) in the .perf's structs: without one a member stands
// in his bind pose. The game's own low-key sets, as Activision's conversion of the downloads has them.
void KnownLoops(std::vector<Entry>& song, const QbGlobals& wor) {
  static constexpr const char* kFallback[3][2] = {
      {"L_GUIT_JeffS_LowKey_anims", "L_GUIT_JeffS_Lowkey_anims_set"},
      {"L_GUIT_JeffS_LowKey_anims", "L_GUIT_JeffS_Lowkey_anims_set"},
      {"L_SING_JeffS_LowKey_anims", "L_SING_JeffS_Lowkey_anims_set"}};
  for (Entry& e : song) {
    if (e.kind != kPerf) continue;
    size_t at = 0x1C;
    for (uint32_t i = 0, n = W(e.data, 8); i < n; ++i) {
      const uint32_t count = W(e.data, at + 4), type = W(e.data, at + 8);
      if (type == kActorLoops) {
        for (uint32_t j = 0; j < count; ++j) {
          for (int m = 0; m < 3; ++m) {
            const size_t member = at + 12 + size_t(j) * 0x6C + size_t(m) * 24;
            const uint32_t set = W(e.data, member + 4);
            if (!set || wor.FirstData(set)) continue;
            Put32(e.data, member, K(kFallback[m][0]));
            Put32(e.data, member + 4, K(kFallback[m][1]));
          }
        }
      } else if (type != kCamNote) {
        break;
      }
      at += 12 + size_t(count) * (type == kActorLoops ? 0x6C : 7);
    }
  }
}

// The animations of the game's own loops (pak/archive/anim_loops), by name: their sizes. A song's .perf lists those it
// plays and the game loads them from there.
using LoopArchive = std::unordered_map<uint32_t, uint32_t>;
LoopArchive ReadLoopArchive(const std::filesystem::path& wor_data) {
  LoopArchive out;
  const Bytes index = gh::Inflate(ReadFileBytes(wor_data / "pak" / "archive" / "anim_loops.pak.xen"));
  for (size_t i = 0; i + 32 <= index.size(); i += 32) {
    const uint32_t kind = W(index, i);
    if (kind == ghqb::kLast || kind == 0) break;
    if (kind == kSka) out[W(index, i + 16)] = W(index, i + 8);
  }
  return out;
}

// The band's loops as a song made by the community plays them: its band_playloop events name loops of every game, and
// Warriors of Rock has most of them. Those it has are listed in the .perf for the game to load, as its own songs do; an
// event of another gets one of the game's, and a member without an event at the start one from there on.
struct BandLists {
  std::array<std::array<std::vector<uint32_t>, 2>, 3> loops;  // the guitarist's, the bassist's, the singer's; a man's, a woman's
  std::array<size_t, 2> bytes{};
  int kept = 0, replaced = 0;
};
// A man's and a woman's loops hold 5.5 MB at most in the game's own songs.
constexpr size_t kLoopBytes = 5'500'000;
constexpr const char* kStockLoops[3][2] = {{"guit_jeff_lowkey_100_01", "guit_jeff_lowkey_100_f_01"},
                                           {"guit_jeff_lowkey_100_02", "guit_jeff_lowkey_100_f_02"},
                                           {"sing_jeff_lowkey_100_01", "sing_jeff_lowkey_100_f_01"}};

// Whether `loop` is, or now is, in a member's list.
bool ListLoop(BandLists& lists, size_t who, size_t sex, uint32_t loop, const LoopArchive& archive) {
  std::vector<uint32_t>& list = lists.loops[who][sex];
  if (std::find(list.begin(), list.end(), loop) != list.end()) return true;
  const auto it = archive.find(loop);
  if (it == archive.end()) return false;
  const size_t cameras = size_t(LoopCameras(who));
  size_t bytes = it->second;
  for (size_t c = 1; c <= cameras; ++c) {
    const auto camera = archive.find(KeyWith(loop, "_c0" + std::to_string(c)));
    if (camera != archive.end()) bytes += camera->second;
  }
  if ((list.size() + 1) * (1 + cameras) > kListedLoops || lists.bytes[sex] + bytes > kLoopBytes) return false;
  lists.bytes[sex] += bytes;
  list.push_back(loop);
  return true;
}

// The song's own events as Warriors of Rock's songs have theirs (ScripteventsWithClips leaves some out, as Activision's
// conversions do): the loops, the returns to them, and each clip's own speed. `song`: the merged pak's entries, its
// scriptevents and its scripts changed. Empty lists: it plays no loop of its own.
BandLists LiveEvents(std::vector<Entry>& song, const std::string& name, const QbGlobals& wor, const LoopArchive& archive) {
  BandLists lists;
  Entry *perf_xml = nullptr, *scripts = nullptr;
  const Bytes* mid = nullptr;
  for (Entry& e : song) {
    if (e.kind != kQb) continue;
    if (e.full == K("songs\\" + name + ".perf.xml.qb")) perf_xml = &e;
    if (e.full == K("songs\\" + name + "_song_scripts.qb")) scripts = &e;
    if (e.full == K("songs\\" + name + ".mid.qb")) mid = &e.data;
  }
  if (!perf_xml || !scripts || !mid) return lists;
  const uint32_t fk = FileKey(perf_xml->data);
  std::vector<OutItem> items = ghqb::ReadQbItems(perf_xml->data, fk);
  OutItem* live = nullptr;
  for (OutItem& it : items)
    if (it.key == K(name + "_scriptevents") && it.type == 0x0C && it.value) live = &it;
  ValuePtr performance;
  for (const QbItem& it : Items(*mid))
    if (it.key == K(name + "_performance") && it.type == 0x0C) performance = Decode(*mid, it);
  if (!live || !performance) return lists;

  auto scr_of = [](const ValuePtr& ev) { return WordOf(First(ev->comps, kScr)).value_or(0); };
  auto time_of = [](const ValuePtr& ev) { return WordOf(First(ev->comps, kTime)).value_or(0); };
  auto params_of = [](const ValuePtr& ev) -> const qb::Value* {
    const qb::Comp* p = First(ev->comps, kParams);
    return p && p->v ? p->v.get() : nullptr;
  };
  auto word = [&](const ValuePtr& ev, const char* key) {
    const qb::Value* p = params_of(ev);
    return p ? WordOf(Last(p->comps, K(key))).value_or(0) : 0;
  };
  const uint32_t kLoop = K("band_playloop"), kIdle = K("Band_PlayIdle"), kClip = K("Band_PlayClip");
  const uint32_t kWho[] = {K("guitarist"), K("bassist"), K("vocalist")};
  float one = 1.0f;
  uint32_t one_bits;
  std::memcpy(&one_bits, &one, 4);

  std::vector<ValuePtr> rest = live->value->elems;  // those the merger made, not yet placed
  std::vector<ValuePtr> out;
  std::array<bool, 3> from_start{};
  std::map<uint32_t, std::set<std::array<uint32_t, 3>>> clip_uses;  // a clip's frames and speeds
  for (const ValuePtr& ev : performance->elems) {
    if (!ev) continue;
    const uint32_t scr = scr_of(ev), time = time_of(ev);
    if (scr == kLoop) {
      const size_t who = size_t(std::find(std::begin(kWho), std::end(kWho), word(ev, "name")) - std::begin(kWho));
      if (who >= 3) continue;  // the drummer plays his notes
      std::array<uint32_t, 2> loop{word(ev, "male"), word(ev, "female")};
      bool own = true;
      for (size_t sex = 0; sex < 2; ++sex) {
        if (ListLoop(lists, who, sex, loop[sex], archive)) continue;
        own = false;
        const auto& list = lists.loops[who][sex];
        loop[sex] = list.empty() ? K(kStockLoops[who][sex]) : list.front();
        if (list.empty()) ListLoop(lists, who, sex, loop[sex], archive);
      }
      ++(own ? lists.kept : lists.replaced);
      if (time == 0) from_start[who] = true;
      out.push_back(EventV(time, kLoop,
                           StructV({C(0x0D, K("name"), WordV(kWho[who])), C(0x0D, K("male"), WordV(loop[0])),
                                    C(0x0D, K("female"), WordV(loop[1])),
                                    C(0x01, K("start_frame"), WordV(own ? word(ev, "startframe") : 0))})));
    } else if (scr == kIdle) {
      out.push_back(ev);
    } else {
      const auto same = std::find_if(rest.begin(), rest.end(), [&](const ValuePtr& r) {
        return r && scr_of(r) == scr && time_of(r) == time &&
               (scr == kClip ? word(r, "clip") == word(ev, "clip") : word(r, "name") == word(ev, "name"));
      });
      if (same == rest.end()) continue;  // one the game has no script for
      if (scr == kClip) {
        uint32_t speed = one_bits;
        const qb::Value* p = params_of(ev);
        if (const qb::Comp* f = p ? Last(p->comps, K("timefactor")) : nullptr; f && f->type == 0x02 && f->v) {
          float x;
          std::memcpy(&x, &f->v->word, 4);
          if (x >= 0.25f && x <= 4.0f) speed = f->v->word;
        }
        const std::array<uint32_t, 3> use{word(*same, "startframe"), word(*same, "endframe"), speed};
        clip_uses[word(ev, "clip")].insert(use);
        out.push_back(EventV(time, kClip,
                             StructV({C(0x0D, K("clip"), WordV(word(ev, "clip"))), C(0x01, K("startframe"), WordV(use[0])),
                                      C(0x01, K("endframe"), WordV(use[1])), C(0x02, K("timefactor"), WordV(speed))})));
      } else {
        out.push_back(*same);
      }
      rest.erase(same);
    }
  }
  const bool loops = lists.kept + lists.replaced > 0;
  std::vector<ValuePtr> first;
  for (size_t who = 0; loops && who < 3; ++who) {
    if (from_start[who]) continue;
    std::array<uint32_t, 2> loop{};
    for (size_t sex = 0; sex < 2; ++sex) {
      if (lists.loops[who][sex].empty()) ListLoop(lists, who, sex, K(kStockLoops[who][sex]), archive);
      loop[sex] = lists.loops[who][sex].empty() ? K(kStockLoops[who][sex]) : lists.loops[who][sex].front();
    }
    first.push_back(EventV(0, kLoop, StructV({C(0x0D, K("name"), WordV(kWho[who])), C(0x0D, K("male"), WordV(loop[0])),
                                              C(0x0D, K("female"), WordV(loop[1])), C(0x01, K("start_frame"), WordV(0))})));
  }
  out.insert(out.begin(), first.begin(), first.end());
  out.insert(out.end(), rest.begin(), rest.end());
  std::stable_sort(out.begin(), out.end(), [&](const ValuePtr& a, const ValuePtr& b) { return time_of(a) < time_of(b); });
  if (!out.empty()) {
    auto all = std::make_shared<qb::Value>(*live->value);
    all->elems = std::move(out);
    all->array_type = 0x0A;
    live->value = std::move(all);
    perf_xml->data = MakeQb(fk, items);
  }

  // A clip's characters say its frames and its speed too, as the game's own do: those of its one event.
  const uint32_t sk = FileKey(scripts->data);
  std::vector<OutItem> own = ghqb::ReadQbItems(scripts->data, sk);
  bool changed = false;
  for (OutItem& it : own) {
    const auto use = clip_uses.find(it.key);
    if (it.type != 0x0A || !it.value || use == clip_uses.end() || use->second.size() != 1) continue;
    const std::array<uint32_t, 3>& u = *use->second.begin();
    auto clip = std::make_shared<qb::Value>(*it.value);
    for (qb::Comp& c : clip->comps) {
      if (c.name != K("characters") || c.type != 0x0C || !c.v) continue;
      auto characters = std::make_shared<qb::Value>(*c.v);
      for (ValuePtr& member : characters->elems) {
        if (!member) continue;
        auto fields = std::make_shared<qb::Value>(*member);
        for (qb::Comp& f : fields->comps) {
          if (f.name == K("startframe")) f = C(0x01, f.name, WordV(u[0]));
          if (f.name == K("endframe")) f = C(0x01, f.name, WordV(u[1]));
          if (f.name == K("timefactor")) f = C(0x02, f.name, WordV(u[2]));
        }
        member = std::move(fields);
        changed = true;
      }
      c.v = std::move(characters);
    }
    it.value = std::move(clip);
  }
  if (changed) scripts->data = MakeQb(sk, own);
  return lists;
}

// The .perf's band records as lists of loops (ActorLoopLists).
void PerfWithLists(std::vector<Entry>& song, const std::string& name, const BandLists& lists) {
  for (Entry& e : song) {
    if (e.kind != kPerf) continue;
    Bytes out(e.data.begin(), e.data.begin() + 0x1C);
    size_t at = 0x1C;
    for (uint32_t i = 0, n = W(e.data, 8); i < n; ++i) {
      const uint32_t key = W(e.data, at), count = W(e.data, at + 4), type = W(e.data, at + 8);
      if (type != kActorLoops && type != kCamNote) return;  // not one of ours
      const size_t size = 12 + size_t(count) * (type == kActorLoops ? 0x6C : 7);
      if (type == kActorLoops) {
        const size_t sex = key == K("car_female_anim_struct_" + name) || key == K("car_female_alt_anim_struct_" + name);
        A32(out, key);
        A32(out, 1);
        A32(out, kActorLoopLists);
        for (size_t who = 0; who < 5; ++who) {
          std::vector<uint32_t> names;
          for (const uint32_t loop : who < 3 ? lists.loops[who][sex] : std::vector<uint32_t>()) {
            names.push_back(loop);
            for (int c = 1; c <= LoopCameras(who); ++c) names.push_back(KeyWith(loop, "_c0" + std::to_string(c)));
          }
          names.resize(kListedLoops, 0);
          for (const uint32_t x : names) A32(out, x);
        }
      } else {
        out.insert(out.end(), e.data.begin() + at, e.data.begin() + at + size);
      }
      at += size;
    }
    out.insert(out.end(), e.data.begin() + at, e.data.end());
    e.data = std::move(out);
  }
}

}  // namespace

struct WtSongConverter::Impl {
  Shared shared;
  LoopArchive loops;
  std::vector<SectionLabel> labels;
  std::unordered_map<uint32_t, size_t> by_text;  // the key a .note names each by -> its place in labels
};

WtSongConverter::WtSongConverter(const std::filesystem::path& wor_data) : impl_(std::make_unique<Impl>()) {
  Shared& sh = impl_->shared;
  sh.wor = ReadGlobals(gh::Inflate(ReadFileBytes(wor_data / "compressed" / "PAK" / "qb.pak.xen")),
                       gh::Inflate(ReadFileBytes(wor_data / "compressed" / "PAK" / "qb.pab.xen")));
  sh.band_loops = false;
  sh.ska_v0 = true;
  {  // for the songs with GH Metallica's drummer: his sticks' tracks are World Tour's
    const std::filesystem::path archives = wor_data / "pak" / "archive";
    gh::ArchiveReader a;
    std::optional<Bytes> drummer;
    for (const char* name : {"cas_pieces", "cas_globalarchive"}) {
      if (drummer || !a.Open(archives / (std::string(name) + ".pak.xen"), archives / (std::string(name) + ".pab.xen"))) continue;
      if (auto d = a.Read("skeletons\\GH_Drummer_Axel_1.ske")) drummer = std::move(*d);
    }
    if (!drummer) throw Failure("WoR's drummer skeleton not found");
    sh.drum = DrumBindsOf(*drummer);
  }
  impl_->loops = ReadLoopArchive(wor_data);
  impl_->labels = GameSectionLabels(wor_data);
  std::unordered_set<std::u16string> have;
  for (const SectionLabel& l : impl_->labels) have.insert(l[0]);
  for (const char16_t* t : kWtSectionLabels) {
    if (!have.insert(t).second) continue;
    SectionLabel l;
    l.fill(t);
    impl_->labels.push_back(std::move(l));
  }
  for (size_t i = 0; i < impl_->labels.size(); ++i) {
    const U16& t = impl_->labels[i][0];
    for (const U16& form : {u"\\u[m]" + t, u"\\u[m] " + t, t}) impl_->by_text.emplace(QsKey(form), i);
  }
}

WtSongConverter::~WtSongConverter() = default;

namespace {

// The entry of the community song's own file `file` ("<key>.mid.qb"): under Activision's name (songs\<file>), else
// without the folder, else with that name in the entry's other field. Null when there is none.
Entry* OwnFile(std::vector<Entry>& disc, const std::string& file) {
  const uint32_t full = K("songs\\" + file), bare = K(file);
  for (Entry& e : disc)
    if (e.full == full) return &e;
  for (Entry& e : disc)
    if (e.kind == kQb && (e.full == bare || e.name == full)) return &e;
  return nullptr;
}

// Its notes and scripts under Activision's names. A few songs have no scripts: an item nothing asks for stands in, as
// a script file is not read empty.
void WithOwnFiles(std::vector<Entry>& disc, const std::string& key) {
  const std::string mid = key + ".mid.qb", scripts = key + "_song_scripts.qb";
  if (Entry* e = OwnFile(disc, mid)) e->full = K("songs\\" + mid);
  const uint32_t full = K("songs\\" + scripts);
  if (Entry* e = OwnFile(disc, scripts)) {
    e->full = full;
  } else {
    disc.push_back(MakeEntry(kQb, full, K(key + "_song_scripts"),
                             MakeQb(full, {Item(K(key + "_no_song_scripts"), 0x01, WordV(0))})));
  }
}

}  // namespace

bool WtSongConverter::HasSong(std::span<const uint8_t> pak, const std::string& key) {
  std::vector<Entry> entries = Entries(gh::Inflate(pak));
  return OwnFile(entries, key + ".mid.qb") != nullptr;
}

WtSongPak WtSongConverter::Convert(std::span<const uint8_t> pak, const WtSong& song) const {
  WtSongPak result;
  Shared& sh = impl_->shared;  // read only: neither a disc's paks nor its loop sets are asked for
  const std::string& key = song.key;
  const std::string& name = song.name;
  std::vector<Entry> disc = Entries(gh::Inflate(pak));
  std::set<uint32_t> broken;  // of a community song: one bad animation does not leave the song out
  const size_t files = disc.size();
  SkaV0ToCurrent(disc, song.custom ? &broken : nullptr);
  result.lost_anims = int(files - disc.size());
  if (song.custom) WithOwnFiles(disc, key);
  const Bytes* mid = FileOf(disc, K("songs\\" + key + ".mid.qb"));
  if (!mid) throw Failure("the song pak has no songs\\" + key + ".mid.qb");

  // Its section names: the package's own, the markers' texts written in place, and the game's for a marker that only
  // has its name's key (the songs sold one by one came without their names).
  SongTexts st;
  std::array<Texts, 5> names;
  for (int l = 0; l < 5; ++l)
    if (!song.section_names[l].empty()) names[l] = QsTexts(song.section_names[l]);
  {
    const Mid a(*mid);
    std::unordered_set<uint32_t> known;
    auto marker_key = [&](const U16& t) { return K(key + "_guitar_markers_text_" + Lower(Hex8(K(Latin1(t))))); };
    for (const auto& [k, t] : names[0].list) known.insert(marker_key(t));
    std::unordered_map<uint32_t, const SectionLabel*> by_key;
    for (const ValuePtr& s : a.List(key + "_guitar_markers")) {
      const qb::Comp* tc = Last(s->comps, K("marker"));
      if (const auto t = InPlace(tc)) {
        const U16 plain = PlainSection(*t);
        const SectionLabel* same = nullptr;
        for (const SectionLabel& l : impl_->labels)
          if (l[0] == plain) same = &l;
        const uint32_t k = QsKey(*t);
        for (int l = 0; l < 5; ++l) names[l].Set(k, same && l ? same->at(size_t(l)) : *t);
      } else if (const auto w = WordOf(tc); w && !known.count(*w)) {
        if (by_key.empty())
          for (const SectionLabel& l : impl_->labels) by_key.emplace(marker_key(l[0]), &l);
        const auto it = by_key.find(*w);
        if (it == by_key.end()) continue;
        for (int l = 0; l < 5; ++l) names[l].Set(*w, it->second->at(size_t(l)));
      }
    }
    // The markers the official package names otherwise.
    std::vector<uint32_t> theirs;
    auto take = [&](const std::string& section, const Bytes& data) {
      if (section != "guitarmarkers") return;
      for (size_t i = 0; i + 8 <= data.size(); i += 8) theirs.push_back(W(data, i + 4));
    };
    for (const auto& w : song.official ? song.official->whole : std::vector<OfficialSong::Whole>()) take(w.section, w.data);
    for (const auto& n : song.official ? song.official->notes : std::vector<OfficialSong::Notes>()) take(n.section, n.add);
    std::unordered_set<uint32_t> have;
    for (const auto& [k, t] : names[0].list) {
      for (const U16& form : {u"\\u[m]" + t, u"\\u[m] " + Strip(t), t}) have.insert(QsKey(form));
    }
    for (const uint32_t k : theirs) {
      const auto it = impl_->by_text.find(k);
      if (!have.insert(k).second || it == impl_->by_text.end()) continue;
      for (int l = 0; l < 5; ++l) names[l].Set(k, impl_->labels[it->second][size_t(l)]);
    }
  }
  for (int l = 0; l < 5; ++l)
    if (!names[l].list.empty()) st.by_lang[l][key] = names[l];

  auto edit = [&](Sections& sec) {
    if (song.custom) {
      DropStandIns(sec);
      for (const auto& part : kParts) {
        for (const char* d : kDiffs) {
          const std::string of = std::string(part[0]) + d;
          // A difficulty the song lacks plays its Expert, as the player's other songs (on the drums without the second
          // pedal).
          const std::string expert = std::string(part[0]) + "expert";
          if (!sec.at(of + "instrument").n && sec.at(expert + "instrument").n) {
            for (const char* s : {"instrument", "starpower", "tapping"}) {
              const auto from = sec.find(expert + s);
              if (from != sec.end() && sec.count(of + s)) sec[of + s] = from->second;
            }
            Section& s = sec.at(of + "instrument");
            for (size_t i = 6; std::string_view(part[0]) == "drums" && i < s.data.size(); i += s.size) s.data[i] &= 0xBF;
          }
          std::map<std::string, CustomSection> own;
          for (const char* s : {"instrument", "starpower", "tapping"}) {
            if (const auto it = sec.find(of + s); it != sec.end()) own[of + s] = {it->second.type, it->second.size, it->second.data};
          }
          const size_t cut = CapNotes(own, of);
          result.notes_cut += cut;
          if (!cut) continue;
          for (auto& [n, c] : own) {
            Section& s = sec.at(n);
            s.data = std::move(c.data);
            s.n = s.size ? uint32_t(s.data.size() / s.size) : 0;
          }
        }
      }
    }
    {  // A section without a name crashes the game as the song loads: a marker nothing names is left out.
      Section& marks = sec.at("guitarmarkers");
      Bytes named;
      for (size_t i = 0; i + 8 <= marks.data.size(); i += 8) {
        if (W(marks.data, i + 4)) named.insert(named.end(), marks.data.begin() + i, marks.data.begin() + i + 8);
      }
      marks.data = std::move(named);
      marks.n = uint32_t(marks.data.size() / 8);
    }
    for (const auto& [section, s] : sec) result.counts[section] = s.n;
    if (song.custom) {
      for (const auto& [section, s] : sec) result.sections[section] = {s.type, s.size, s.data};
    }
    for (const auto& part : kParts) {
      const Section& s = sec.at(std::string(part[0]) + "expertinstrument");
      for (size_t i = 0; i + 8 <= s.data.size(); i += 8) {
        result.last_ms = std::max(result.last_ms, W(s.data, i) + H(s.data, i + 4));
      }
    }
    const Section& drums = sec.at("drumsexpertinstrument");
    for (size_t i = 0; i + 8 <= drums.data.size() && !result.second_pedal; i += 8) {
      result.second_pedal = (drums.data[i + 6] & 0x60) == 0x40;
    }
  };
  Bytes out = SongPak(disc, key, name, st, song.official, false, true, false, {}, edit);
  int added = 0;
  out = WithGlobalClips(out, name, sh.wor, added);
  out = WithoutLostClips(out, name, sh.wor, broken, result.clips, result.lost_clips);
  std::vector<Entry> entries = Entries(out);
  KnownLoops(entries, sh.wor);
  // Only the animations something names: the faces' and the clips' that stayed.
  std::unordered_set<uint32_t> named;
  for (const Entry& e : entries) {
    if (e.kind != kQb) continue;
    for (size_t i = 0; i + 4 <= e.data.size(); i += 4) named.insert(gh::BE32(e.data, i));
  }
  std::erase_if(disc, [&](const Entry& e) { return e.kind == kSka && !named.count(e.full) && !named.count(e.name); });
  mid = FileOf(disc, K("songs\\" + key + ".mid.qb"));  // the files after an animation taken out have moved
  std::map<uint32_t, ValuePtr> no_sets;
  Merged merged = MergedSongPak(sh, ghqb::WritePak(entries), AnimsPak(disc, nullptr), disc, name, key, no_sets);
  result.anims = merged.ska;
  if (song.custom) {
    std::vector<Entry> made = Entries(merged.pak);
    const BandLists lists = LiveEvents(made, name, sh.wor, impl_->loops);
    result.loops = lists.kept;
    result.other_loops = lists.replaced;
    if (lists.kept + lists.replaced) PerfWithLists(made, name, lists);
    merged.pak = ghqb::WritePak(made);
    // What it brings of its own, for the show of a song that brings none.
    for (const char* track : {"anim", "drums", "crowd", "lightshow"}) result.tracks[track] = {};
    result.tracks["cameras"] = Mid(*mid).Words(key + "_cameras_notes");
    Texts texts;
    for (const Entry& e : made) {
      if (e.kind == K(".qs.en")) texts = QsTexts(e.data);
      if (e.kind != kQb || e.full != K("songs\\" + name + ".mid.qb")) continue;
      for (const QbItem& it : Items(e.data)) {
        for (auto& [track, words] : result.tracks) {
          if (it.key != K(name + "_" + track + "_notes") || it.type != 0x0C) continue;
          for (const ValuePtr& v : Decode(e.data, it)->elems) words.push_back(v ? v->word : 0);
        }
      }
    }
    const Bytes& marks = result.sections["guitarmarkers"].data;
    for (size_t i = 0; i + 8 <= marks.size(); i += 8) {
      if (const U16* t = texts.Get(W(marks, i + 4))) result.section_names.emplace_back(W(marks, i), PlainSection(*t));
    }
  }
  result.own_events = OwnScriptEvents(Entries(merged.pak), name, sh.wor);
  result.pak = std::move(merged.pak);
  return result;
}

// --- a song of the player's own ---------------------------------------------------------------------------------------

namespace {

// The sections' types, for those a custom song leaves out.
CustomSection EmptySection(const std::string& name) {
  auto ends = [&](std::string_view t) { return name.size() >= t.size() && name.compare(name.size() - t.size(), t.size(), t) == 0; };
  if (ends("instrument")) return {"gh5_instrument_note", 8, {}};
  if (ends("starpower")) return {"gh5_star_note", 6, {}};
  if (ends("tapping")) return {"gh5_tapping_note", 8, {}};
  if (ends("drumfill")) return {"gh5_drumfill_note", 8, {}};
  if (name == "fretbar") return {"gh5_fretbar_note", 4, {}};
  if (name == "timesig") return {"gh5_timesig_note", 6, {}};
  if (name == "guitarmarkers") return {"gh5_marker_note", 8, {}};
  if (name == "vocals") return {"gh5_vocal_note", 7, {}};
  if (name == "vocalphrase") return {"gh5_vocal_phrase", 4, {}};
  if (name == "vocallyrics") return {"gh5_vocal_lyric", 68, {}};
  if (name == "vocalfreeform") return {"gh5_vocal_freeform_note", 10, {}};
  if (name == "vocalsmarkers") return {"gh5_vocal_marker_note", 260, {}};
  return {"gh5_band_moment_note", 8, {}};  // bandmoment
}

}  // namespace

std::vector<uint8_t> SongBankKey(std::string_view name) { return FsbKey(name); }

uint32_t CustomMarkerKey(const std::u16string& name) { return QsKey(SectionName(name)); }

size_t CapNotes(std::map<std::string, CustomSection>& sections, const std::string& key,
                std::map<std::string, CustomSection>* whole) {
  const auto notes = sections.find(key + "instrument");
  if (notes == sections.end() || !notes->second.size) return 0;
  CustomSection& n = notes->second;
  const size_t count = n.data.size() / n.size;
  if (count <= kMaxTrackNotes) return 0;
  if (whole) {
    for (const char* part : {"instrument", "starpower", "tapping"}) {
      if (const auto it = sections.find(key + part); it != sections.end()) (*whole)[it->first] = it->second;
    }
  }
  const uint32_t last = gh::BE32(n.data, (kMaxTrackNotes - 1) * n.size);
  n.data.resize(kMaxTrackNotes * n.size);
  for (const char* other : {"starpower", "tapping"}) {
    const auto it = sections.find(key + other);
    if (it == sections.end() || !it->second.size) continue;
    CustomSection& s = it->second;
    std::vector<uint8_t> kept;
    for (size_t at = 0; at + s.size <= s.data.size(); at += s.size) {
      if (gh::BE32(s.data, at) <= last) kept.insert(kept.end(), s.data.begin() + at, s.data.begin() + at + s.size);
    }
    s.data = std::move(kept);
  }
  return count - kMaxTrackNotes;
}

Bytes CustomSongPak(const CustomSong& song) {
  Sections sec;
  for (const char* name : kNoteOrder) {
    auto it = song.sections.find(name);
    const CustomSection c = it == song.sections.end() ? EmptySection(name) : it->second;
    Section s;
    s.type = c.type;
    s.size = c.size;
    s.data = c.data;
    s.n = c.size ? uint32_t(c.data.size() / c.size) : 0;
    sec[name] = std::move(s);
  }
  // The singer's star power where the chart says none: by the imported songs' rule.
  if (sec.at("vocals").n && !sec.at("vocalstarpower").n) {
    Put(sec, "vocalstarpower", "gh5_star_note", 6, VocalStarRule(sec));
  }
  // A text for every marker's own spelling: a marker whose key no .qs has crashes the game at the song's load.
  std::vector<Row> rows;
  std::unordered_set<uint32_t> have;
  for (const std::u16string& name : song.section_names) {
    Row r;
    const U16 text = SectionName(name);
    r.key = QsKey(text);
    if (!have.insert(r.key).second) continue;
    for (U16& t : r.by_lang) t = text;
    rows.push_back(std::move(r));
  }
  SortRows(rows);

  std::vector<OutItem> items;
  // The faces of those who sing: each animation at its time, as the disc's songs play theirs.
  auto face = [&](size_t i) { return K(song.id + "_face_" + std::to_string(i + 1)); };
  std::vector<std::pair<const FaceClip*, const char*>> clips;
  for (const auto& [who, name] : {std::pair{3, "vocalist"}, {0, "guitarist"}, {1, "bassist"}, {2, "drummer"}}) {
    for (const FaceClip& f : song.faces[size_t(who)]) clips.emplace_back(&f, name);
  }
  std::stable_sort(clips.begin(), clips.end(), [](const auto& a, const auto& b) { return a.first->start_ms < b.first->start_ms; });
  std::vector<ValuePtr> faces;
  for (size_t i = 0; i < clips.size(); ++i) {
    faces.push_back(StructV({C(0x01, K("time"), WordV(clips[i].first->start_ms)),
                             C(0x0D, K("scr"), WordV(K("band_playfacialanim"))),
                             C(0x0A, K("params"), StructV({C(0x0D, K("name"), WordV(K(clips[i].second))),
                                                           C(0x0D, K("anim"), WordV(face(i)))}))}));
  }
  for (const char* suf : kMidItems) {
    const std::string_view s = suf;
    const std::vector<uint32_t>* track = s == "_anim_notes"        ? &song.show.hands
                                         : s == "_drums_notes"     ? &song.show.drums
                                         : s == "_crowd_notes"     ? &song.show.crowd
                                         : s == "_lightshow_notes" ? &song.show.lights
                                                                   : nullptr;
    if (s == "_facial" && !faces.empty()) {
      items.push_back(Item(K(song.id + suf), 0x0C, ArrayV(0x0A, faces)));
    } else if (track && !track->empty()) {
      items.push_back(Item(K(song.id + suf), 0x0C, WordsV(0x01, *track)));
    } else {
      items.push_back(Item(K(song.id + suf), 0x0C, ArrayV(0, {}, 0u)));
    }
  }
  std::vector<uint32_t> keys;
  for (const Row& r : rows) keys.push_back(r.key);
  items.push_back(Item(K(song.id + "_localized_strings"), 0x0C, WordsV(0x1C, keys)));

  Bytes perf;
  for (uint32_t x : {0x40A001A3u, K(song.id), 6u, K("perf"), 0x0930B9AEu, 0x6Cu, 0u}) A32(perf, x);
  A32(perf, K("autocutcameras"));
  A32(perf, uint32_t(song.show.cuts.size()));
  A32(perf, kCamNote);
  for (const StageShow::Cut& c : song.show.cuts) AppendCam(perf, {c.t, c.length, c.shot});
  A32(perf, K("momentcameras"));
  A32(perf, 0);
  A32(perf, kCamNote);
  for (auto [sex, alt] : {std::pair{"female", ""}, std::pair{"female", "alt_"}, std::pair{"male", ""},
                          std::pair{"male", "alt_"}}) {
    A32(perf, K(std::string("car_") + sex + "_" + alt + "anim_struct_" + song.id));
    A32(perf, 1);
    const bool lists = !song.show.loops[0][0].empty();
    A32(perf, lists ? kActorLoopLists : kActorLoops);
    Append(perf, lists ? ActorLoopLists(sex, song.show.loops) : ActorLoops(sex));
  }
  std::vector<ValuePtr> events;
  for (const ShowEvent& e : song.show.events) {
    std::vector<qb::Comp> params;
    for (const ShowEvent::Param& p : e.params) {
      uint32_t bits;
      std::memcpy(&bits, &p.number, 4);
      if (p.text) {
        auto text = std::make_shared<qb::Value>();
        text->str.assign(p.name.begin(), p.name.end());
        params.push_back(C(0x03, K(p.key), std::move(text)));
        continue;
      }
      params.push_back(p.name.empty() ? C(0x02, K(p.key), WordV(bits)) : C(0x0D, K(p.key), WordV(K(p.name))));
    }
    events.push_back(StructV({C(0x01, K("time"), WordV(e.t)), C(0x0D, K("scr"), WordV(K(e.script))),
                              C(0x0A, K("params"), StructV(std::move(params)))}));
  }

  const uint32_t name = K(song.id);
  const std::string mid = "songs\\" + song.id + ".mid.qb";
  std::vector<Entry> out;
  out.push_back(MakeEntry(K(".qb"), K(mid), name, MakeQb(K(mid), items)));
  out.push_back(MakeEntry(K(".note"), K("songs/" + song.id + ".note"), name, NoteFile(song.id, sec)));
  std::array<Bytes, 5> qs = QsFiles(rows);
  for (int l = 0; l < 5; ++l) {
    out.push_back(MakeEntry(K(std::string(".qs.") + kLangs[l][0]), K("songs/" + song.id + ".mid.qs"), name,
                            std::move(qs[size_t(l)])));
  }
  out.push_back(MakeEntry(K(".qb"), K("songs\\" + song.id + ".perf.xml.qb"), name, PerfXml(song.id, events)));
  out.push_back(MakeEntry(K(".perf"), K("songs/" + song.id + ".perf"), name, std::move(perf)));
  for (size_t i = 0; i < clips.size(); ++i) out.push_back(MakeEntry(kSka, face(i), face(i), clips[i].first->ska));
  return ghqb::WritePak(out);
}

// --- the imported songs listed (DLC > Import) ------------------------------------------------------------------------

namespace {

// A .qs file's lines (`xxxxxxxx "text"`, UTF-16LE with its mark) as UTF-8, by key.
std::map<uint32_t, std::string> QsLines(Span b) {
  std::map<uint32_t, std::string> out;
  std::u16string t(b.size() / 2, u'\0');
  for (size_t i = 0; i < t.size(); ++i) t[i] = char16_t(b[2 * i] | b[2 * i + 1] << 8);
  size_t at = 0;
  while (at < t.size()) {
    size_t end = t.find(u'\n', at);
    if (end == std::u16string::npos) end = t.size();
    std::u16string line = t.substr(at, end - at);
    at = end + 1;
    if (!line.empty() && line[0] == 0xFEFF) line.erase(0, 1);
    if (line.size() < 11 || line[8] != u' ' || line[9] != u'"') continue;
    uint32_t key = 0;
    bool ok = true;
    for (size_t k = 0; k < 8; ++k) {
      const char16_t c = line[k];
      const int v = c >= u'0' && c <= u'9' ? c - u'0' : c >= u'a' && c <= u'f' ? c - u'a' + 10
                    : c >= u'A' && c <= u'F' ? c - u'A' + 10 : -1;
      if (v < 0) ok = false;
      key = key << 4 | uint32_t(v < 0 ? 0 : v);
    }
    const size_t close = line.rfind(u'"');
    if (!ok || close <= 10) continue;
    size_t start = 10;
    if (line.compare(start, 2, u"\\L") == 0) start += 2;
    std::string text;
    for (size_t k = start; k < close; ++k) {
      uint32_t c = line[k];
      if (c >= 0xD800 && c < 0xDC00 && k + 1 < close && line[k + 1] >= 0xDC00 && line[k + 1] < 0xE000) {
        c = 0x10000 + ((c - 0xD800) << 10) + (line[k + 1] - 0xDC00);
        ++k;
      }
      if (c < 0x80) {
        text += char(c);
      } else if (c < 0x800) {
        text += char(0xC0 | c >> 6);
        text += char(0x80 | (c & 0x3F));
      } else if (c < 0x10000) {
        text += char(0xE0 | c >> 12);
        text += char(0x80 | (c >> 6 & 0x3F));
        text += char(0x80 | (c & 0x3F));
      } else {
        text += char(0xF0 | c >> 18);
        text += char(0x80 | (c >> 12 & 0x3F));
        text += char(0x80 | (c >> 6 & 0x3F));
        text += char(0x80 | (c & 0x3F));
      }
    }
    out[key] = std::move(text);
  }
  return out;
}

// The first `size` bytes of a file (fewer when it is shorter).
Bytes ReadHead(const std::filesystem::path& p, size_t size) {
  std::ifstream f(p, std::ios::binary);
  Bytes b(size);
  f.read(reinterpret_cast<char*>(b.data()), std::streamsize(size));
  b.resize(size_t(std::max<std::streamsize>(0, f.gcount())));
  return b;
}

// A bank's length in seconds: its first sample's in the FSB4 header, decrypted with its name's key.
int BankSeconds(const std::filesystem::path& bank, std::string_view stem) {
  const Bytes head = ReadHead(bank, 128);
  const auto key = FsbKey(stem);
  if (head.size() < 104 || key.empty()) return 0;
  Bytes plain(head.size());
  for (size_t i = 0; i < head.size(); ++i) plain[i] = Rev(head[i]) ^ key[i % key.size()];
  if (std::memcmp(plain.data(), "FSB4", 4) != 0) return 0;
  auto le = [&](size_t o) { return uint32_t(plain[o]) | uint32_t(plain[o + 1]) << 8 | uint32_t(plain[o + 2]) << 16 |
                                   uint32_t(plain[o + 3]) << 24; };
  const uint32_t samples = le(48 + 32), rate = le(48 + 52);
  return rate ? int((uint64_t(samples) + rate / 2) / rate) : 0;
}

// A song pak's index holds an animation (.ska).
bool PakHasAnims(const std::filesystem::path& pak) {
  const Bytes head = ReadHead(pak, 256 * 1024);
  for (size_t at = 0; at + 32 <= head.size(); at += 32) {
    const uint32_t kind = W(head, at);
    if (kind == ghqb::kLast) break;
    if (kind == kSka) return true;
  }
  return false;
}

}  // namespace

std::vector<ImportedSong> ReadImportedSongs(const std::filesystem::path& folder, uint32_t language) {
  std::vector<ImportedSong> out;
  std::error_code ec;
  std::filesystem::path text_pak;
  for (const auto& entry : std::filesystem::directory_iterator(folder, ec)) {
    const std::wstring name = entry.path().filename().wstring();
    if (name.rfind(L"cdl", 0) == 0 && name.size() > 18 && name.find(L"_text.pak.xen") == name.size() - 13) {
      text_pak = entry.path();
    }
  }
  if (text_pak.empty()) return out;
  try {
    const std::vector<Entry> entries = ghqb::ReadPak(ReadFileBytes(text_pak), false);
    const char* own = language == 3 ? ".qs.de" : language == 4 ? ".qs.fr" : language == 5 ? ".qs.es"
                      : language == 6 ? ".qs.it" : ".qs.en";
    std::map<uint32_t, std::string> texts, english;
    std::vector<ghqb::OutItem> items;
    for (const Entry& e : entries) {
      if (e.kind == kQb && items.empty()) items = ghqb::ReadQbItems(e.data, e.full);
      if (e.kind == gh::Key(own) && texts.empty() && e.data.size() > 16) texts = QsLines(e.data);
      if (e.kind == gh::Key(".qs.en") && english.empty() && e.data.size() > 16) english = QsLines(e.data);
    }
    auto text_of = [&](uint32_t key) {
      auto it = texts.find(key);
      if (it != texts.end() && !it->second.empty()) return it->second;
      it = english.find(key);
      return it != english.end() ? it->second : std::string();
    };
    for (const ghqb::OutItem& item : items) {
      if (item.type != 0x0A || !item.value) continue;
      for (const qb::Comp& c : item.value->comps) {
        if (c.type != 0x0A || !c.v) continue;
        ImportedSong song;
        int duration = 0;
        for (const qb::Comp& f : c.v->comps) {
          if (!f.v) continue;
          if (f.name == K("name") && f.type == 0x03) song.dlc.assign(f.v->str.begin(), f.v->str.end());
          if (f.name == K("title") && f.type == 0x1C) song.title = text_of(f.v->word);
          if (f.name == K("artist") && f.type == 0x1C) song.artist = text_of(f.v->word);
          if (f.name == K("year") && f.type == 0x01) song.year = int(f.v->word);
          if (f.name == K("duration") && f.type == 0x01) duration = int(f.v->word);
        }
        while (!song.dlc.empty() && song.dlc.back() == '\0') song.dlc.pop_back();
        if (song.dlc.empty()) continue;
        song.seconds = duration > 0 ? duration : BankSeconds(folder / ("a" + song.dlc + "_1.fsb.xen"), song.dlc + "_1");
        song.mocap = PakHasAnims(folder / ("b" + song.dlc + "_song.pak.xen"));
        if (song.title.empty()) song.title = song.dlc;
        out.push_back(std::move(song));
      }
      if (!out.empty()) break;
    }
  } catch (const std::exception&) {
    out.clear();
  }
  return out;
}

}  // namespace launcher
