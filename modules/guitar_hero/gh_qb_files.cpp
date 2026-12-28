// gh_qb_files.h. Moved from venue_import.cpp as it was (its Python twins named there).

#include "gh_qb_files.h"

#include <algorithm>
#include <cstdio>
#include <set>
#include <stdexcept>
#include <string>

namespace launcher::ghqb {
namespace {

struct Failure : std::runtime_error {
  using std::runtime_error::runtime_error;
};

std::string Hex8(uint32_t v) {
  char s[16];
  std::snprintf(s, sizeof s, "%08X", v);
  return s;
}

uint32_t W(Span b, size_t at) {
  if (at + 4 > b.size()) throw Failure("a read past a file's end");
  return gh::BE32(b, at);
}
void PW(Bytes& b, size_t at, uint32_t v) { gh::PutBE32(b, at, v); }
void Append(Bytes& out, Span b) { out.insert(out.end(), b.begin(), b.end()); }

// The CRC-32 zlib computes (the scripts' checksum in a QB file we write).
uint32_t Crc32(Span b) { return ~qb::Crc(b); }

}  // namespace

// --- paks -------------------------------------------------------------------------------------------------------------

constexpr uint32_t kNamedFlag = 0x20;
constexpr size_t kNameSize = 160;

// Whether the entry at `i` has its file's name after it, a text filled up with zeros (some of World Tour's downloaded
// songs). The flag alone does not say it: entries of WoR's own paks have it too, and the next one right after.
bool NameFollows(Span b, size_t i) {
  if (!(W(b, i + 28) & kNamedFlag) || i + 32 + kNameSize > b.size()) return false;
  const Span name = b.subspan(i + 32, kNameSize);
  size_t n = 0;
  while (n < name.size() && name[n] >= 0x20 && name[n] < 0x7F) ++n;
  return n >= 4 && n < name.size() && name[n] == 0;
}

// The entries up to ".last", each with its file; `data` of a full path that comes twice is the last one's (the
// Python's dictionary by full key); with `last_data` false, each its own (the WoR zones the crowd's sounds come
// from, read entry by entry).
std::vector<Entry> ReadPak(Span b, bool last_data) {
  std::vector<Entry> out;
  std::unordered_map<uint32_t, size_t> last;
  for (size_t i = 0, next = 0; i + 32 <= b.size(); i = next) {
    const uint32_t kind = W(b, i);
    if (kind == kLast || kind == 0) break;
    const bool named = NameFollows(b, i);
    next = i + 32 + (named ? kNameSize : 0);
    const size_t at = i + W(b, i + 4), size = W(b, i + 8);
    if (at + size > b.size()) throw Failure("a pak's file past its end");
    Entry e;
    e.kind = kind;
    e.w3 = W(b, i + 12);
    e.full = W(b, i + 16);
    e.name = W(b, i + 20);
    e.parent = W(b, i + 24);
    e.flags = W(b, i + 28) & ~(named ? kNamedFlag : 0);  // WritePak writes no names
    e.data.assign(b.begin() + at, b.begin() + at + size);
    last[e.full] = out.size();
    out.push_back(std::move(e));
  }
  if (!last_data) return out;
  for (Entry& e : out) {
    const size_t l = last[e.full];
    if (&out[l] != &e) e.data = out[l].data;
  }
  return out;
}

// Each file at the alignment WoR's zone paks use: the zone's marker, .tex, .skin, .scn, .img at 0x1000; .ska and
// .hkc at 0x80; the rest at 0x20.
size_t AlignOf(uint32_t kind) {
  static const std::set<uint32_t> k4096 = {gh::Key(".tex"), gh::Key(".skin"), gh::Key(".scn"), gh::Key(".img"),
                                           0x43904241};
  static const std::set<uint32_t> k128 = {gh::Key(".ska"), gh::Key(".hkc")};
  if (k4096.count(kind)) return 0x1000;
  if (k128.count(kind)) return 0x80;
  return 0x20;
}

// The pak (gh5_zone_to_wor.write_pak): the index (32 bytes an entry, offsets from the entry, a .last entry) padded to
// 0x1000, then the files; the end padded to 0x1000 with 0xAB after the .last file.
Bytes WritePak(const std::vector<Entry>& entries, uint32_t page_kind) {
  const size_t n = entries.size() + 1;
  const size_t index_size = gh::Align(32 * n, 0x1000);
  size_t at = index_size;
  std::vector<size_t> places;
  for (const Entry& e : entries) {
    at = gh::Align(at, page_kind && e.kind == page_kind ? 0x1000 : AlignOf(e.kind));
    places.push_back(at);
    at += e.data.size();
  }
  const size_t last_at = gh::Align(at, 0x20);
  const size_t total = gh::Align(last_at + 4, 0x1000);
  Bytes out(total, 0);
  for (size_t i = 0; i < entries.size(); ++i) {
    const Entry& e = entries[i];
    const uint32_t words[8] = {e.kind, uint32_t(places[i] - 32 * i), uint32_t(e.data.size()), e.w3, e.full, e.name,
                               e.parent, e.flags};
    for (int k = 0; k < 8; ++k) PW(out, 32 * i + 4 * k, words[k]);
    std::copy(e.data.begin(), e.data.end(), out.begin() + places[i]);
  }
  const size_t i = entries.size();
  const uint32_t words[8] = {kLast, uint32_t(last_at - 32 * i), 4, entries.empty() ? 0 : entries[0].w3,
                             0x897ABB4A, 0x6AF98ED1, 0, 0};
  for (int k = 0; k < 8; ++k) PW(out, 32 * i + 4 * k, words[k]);
  for (size_t a = last_at; a < last_at + 4; ++a) out[a] = 0xAB;
  for (size_t a = gh::Align(last_at + 4, 0x10); a < total; ++a) out[a] = 0xAB;
  return out;
}


// --- QB files ---------------------------------------------------------------------------------------------------------

std::vector<QbItem> QbItems(Span fb, uint32_t file_key) {
  std::vector<QbItem> out;
  size_t at = 0x1C;
  while (at + 20 <= fb.size()) {
    const uint32_t w0 = W(fb, at);
    if ((w0 & 0xFFFF00FF) == 0x00200000 && W(fb, at + 8) == file_key) {
      out.push_back({W(fb, at + 4), uint8_t((w0 >> 8) & 0xFF), W(fb, at + 12), at});
      at += 20;
    } else {
      at += 4;
    }
  }
  return out;
}

// A script item's body: [checksum][size][size stored][LZSS data or the body].
Bytes ScriptBody(Span fb, uint32_t word, uint32_t* usize_out, uint32_t* csize_out) {
  const uint32_t usize = W(fb, word + 4), csize = W(fb, word + 8);
  if (word + 12 + size_t(csize) > fb.size()) throw Failure("a script past its file's end");
  const Span raw = fb.subspan(word + 12, csize);
  if (usize_out) *usize_out = usize;
  if (csize_out) *csize_out = csize;
  if (csize < usize) return qb::Lzss(raw, usize);
  return Bytes(raw.begin(), raw.begin() + std::min<size_t>(usize, raw.size()));
}

std::shared_ptr<qb::Value> QbGlobals::FirstOfType(uint32_t key, uint8_t type) const {
  auto it = items_.find(key);
  if (it == items_.end()) return nullptr;
  for (const Ref& r : it->second) {
    if (r.item.type == type) return qb::DecodeValue(files_[r.file], r.item.type, r.item.word);
  }
  return nullptr;
}

std::shared_ptr<qb::Value> QbGlobals::FirstData(uint32_t key, uint8_t* type) const {
  auto it = items_.find(key);
  if (it == items_.end()) return nullptr;
  for (const Ref& r : it->second) {
    if (r.item.type == 0x07) continue;
    if (type) *type = r.item.type;
    return qb::DecodeValue(files_[r.file], r.item.type, r.item.word);
  }
  return nullptr;
}

std::shared_ptr<qb::Value> QbGlobals::Value(uint32_t key) const {
  const Ref& r = First(key);
  if (r.item.type == 0x07) throw Failure("a script read as a value");
  return qb::DecodeValue(files_[r.file], r.item.type, r.item.word);
}

std::optional<Bytes> QbGlobals::Script(uint32_t key) const {
  auto it = items_.find(key);
  if (it == items_.end()) return std::nullopt;
  for (const Ref& r : it->second) {
    if (r.item.type == 0x07) return ScriptBody(files_[r.file], r.item.word);
  }
  return std::nullopt;
}

const QbGlobals::Ref& QbGlobals::First(uint32_t key) const {
  auto it = items_.find(key);
  if (it == items_.end()) throw Failure("a global not found: " + Hex8(key));
  return it->second.front();
}

// The game's qb.pab: qb.pak's index of .qb files. Their offsets are absolute in the .pab in WoR, GH5 and Band Hero;
// from each entry in the World Tour-era games, the .pab after an index area of the smallest one. The convention under
// which more files start with a QB header (0x1C at +8) is taken (qbglob.Game).
QbGlobals ReadQbPab(Span index, Span pab) {
  QbGlobals g;
  const uint32_t kQb = gh::Key(".qb");
  struct Ix {
    size_t pos, off, size;
    uint32_t full;
  };
  std::vector<Ix> qbs;
  for (size_t i = 0; i + 32 <= index.size(); i += 32) {
    const uint32_t kind = W(index, i);
    if (kind == kLast || kind == 0) break;
    if (kind == kQb) qbs.push_back({i, W(index, i + 4), W(index, i + 8), W(index, i + 16)});
  }
  if (qbs.empty()) return g;
  size_t base = SIZE_MAX;
  for (const Ix& e : qbs) base = std::min(base, e.pos + e.off);
  auto header_at = [&](size_t at) { return at + 8 < pab.size() && pab[at + 8] == 0x1C; };
  int rel = 0, abs = 0;
  for (const Ix& e : qbs) {
    rel += header_at(e.pos + e.off - base);
    abs += header_at(e.off);
  }
  const bool use_rel = rel > abs;
  for (const Ix& e : qbs) {
    const size_t at = use_rel ? e.pos + e.off - base : e.off;
    if (at + e.size > pab.size()) throw Failure("qb.pak names a file past qb.pab's end");
    g.AddFile(e.full, Bytes(pab.begin() + at, pab.begin() + at + e.size));
  }
  return g;
}

// A pak whose files are in its .pab (the World Tour-era games' ZONES/global: each entry's offset from the smallest
// one, as zone_extras.global_entries reads it): the entries up to ".last", each with its own file.
std::vector<Entry> ReadSplitPak(Span index, Span pab) {
  struct Ix {
    Entry e;
    size_t at, size;
  };
  std::vector<Ix> ix;
  for (size_t i = 0; i + 32 <= index.size(); i += 32) {
    const uint32_t kind = W(index, i);
    if (kind == kLast) break;
    Ix x;
    x.e.kind = kind;
    x.at = i + W(index, i + 4);
    x.size = W(index, i + 8);
    x.e.w3 = W(index, i + 12);
    x.e.full = W(index, i + 16);
    x.e.name = W(index, i + 20);
    x.e.parent = W(index, i + 24);
    x.e.flags = W(index, i + 28);
    ix.push_back(std::move(x));
    if (kind == 0) break;
  }
  size_t base = SIZE_MAX;
  for (const Ix& x : ix) base = std::min(base, x.at);
  std::vector<Entry> out;
  for (Ix& x : ix) {
    const size_t at = x.at - base;
    if (at + x.size > pab.size()) throw Failure("a pak's file past its .pab's end");
    x.e.data.assign(pab.begin() + at, pab.begin() + at + x.size);
    out.push_back(std::move(x.e));
  }
  return out;
}

// A QB data file as the zones' own (gh5_zone_to_wor.qb_file): a 0x1C-byte header (0, size, 0x1C000000, 0,
// size - 0x1C, 0, 0), then each item followed at once by its value (a script: [checksum, size, size, body]).
Bytes QbFile(uint32_t file_key, const std::vector<OutItem>& items) {
  Bytes o(0x1C, 0);
  auto align = [&] {
    while (o.size() % 4) o.push_back(0);
  };
  for (const OutItem& it : items) {
    align();
    const size_t at = o.size();
    o.resize(o.size() + 20, 0);
    uint32_t word;
    uint8_t ty = it.type;
    if (ty == 0x07) {
      word = uint32_t(o.size());
      gh::AppendBE32(o, Crc32(it.body));
      gh::AppendBE32(o, uint32_t(it.body.size()));
      gh::AppendBE32(o, uint32_t(it.body.size()));
      Append(o, it.body);
    } else {
      word = qb::EncodeData(o, ty, *it.value);
    }
    PW(o, at, 0x00200000u | (uint32_t(ty) << 8));
    PW(o, at + 4, it.key);
    PW(o, at + 8, file_key);
    PW(o, at + 12, word);
    PW(o, at + 16, 0);
  }
  align();
  PW(o, 4, uint32_t(o.size()));
  PW(o, 8, 0x1C000000);
  PW(o, 16, uint32_t(o.size() - 0x1C));
  return o;
}

// A QB file's items as the Python's rename_zone.read_qb: each value decoded, each script's body.
std::vector<OutItem> ReadQbItems(Span d, uint32_t file_key) {
  std::vector<OutItem> out;
  for (const QbItem& it : QbItems(d, file_key)) {
    OutItem o;
    o.key = it.key;
    o.type = it.type;
    if (it.type == 0x07) {
      o.body = ScriptBody(d, it.word);
    } else {
      o.value = qb::DecodeValue(d, it.type, it.word);
    }
    out.push_back(std::move(o));
  }
  return out;
}

}  // namespace launcher::ghqb
