// The importers' archive and QB file helpers (venue_import.cpp, song_import.cpp): an inflated pak's entries read and
// written whole, the items of QB data files, a game's globals over its qb.pab. Each follows its Python twin in
// GHWoRRecomp's local_docs/evidence (95_gh5_venues/gh5_zone_to_wor.py's write_pak and qb_file, qbglob.Game,
// 102_ghvh_venues/rename_zone.read_qb), named in its comment: the launcher's packs are the prototypes' byte for byte.
// Errors are thrown as std::runtime_error.

#pragma once

#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <unordered_map>
#include <vector>

#include "gh_formats.h"
#include "qb_script.h"

namespace launcher::ghqb {

using Bytes = std::vector<uint8_t>;
using Span = std::span<const uint8_t>;

// --- paks -------------------------------------------------------------------------------------------------------------

// An inflated pak's entry with every word of its index (gh::PakEntry has the ones the characters need).
struct Entry {
  uint32_t kind = 0, w3 = 0, full = 0, name = 0, parent = 0, flags = 0;
  Bytes data;
};

inline const uint32_t kLast = gh::Key(".last");

// The entries up to ".last", each with its file; `data` of a full path that comes twice is the last one's (the
// Python's dictionary by full key); with `last_data` false, each its own (the WoR zones the crowd's sounds come
// from, read entry by entry).
std::vector<Entry> ReadPak(Span b, bool last_data = true);
// Each file at the alignment WoR's zone paks use: the zone's marker, .tex, .skin, .scn, .img at 0x1000; .ska and
// .hkc at 0x80; the rest at 0x20.
size_t AlignOf(uint32_t kind);
// The pak (gh5_zone_to_wor.write_pak): the index (32 bytes an entry, offsets from the entry, a .last entry) padded to
// 0x1000, then the files; the end padded to 0x1000 with 0xAB after the .last file. `page_kind`: one more kind aligned
// at 0x1000 (GH Smash Hits' light housings' .mdl in its venues, as convert_ghsh.add_housings writes them).
Bytes WritePak(const std::vector<Entry>& entries, uint32_t page_kind = 0);
// A pak whose files are in its .pab (the World Tour-era games' ZONES/global: each entry's offset from the smallest
// one, as zone_extras.global_entries reads it): the entries up to ".last", each with its own file.
std::vector<Entry> ReadSplitPak(Span index, Span pab);

// --- QB files ---------------------------------------------------------------------------------------------------------

// An item of a QB file: [00 20 TT 00][name][file key][value or its offset from the file's start][next].
struct QbItem {
  uint32_t key = 0;
  uint8_t type = 0;
  uint32_t word = 0;
  size_t at = 0;
};
std::vector<QbItem> QbItems(Span fb, uint32_t file_key);
// A script item's body: [checksum][size][size stored][LZSS data or the body].
Bytes ScriptBody(Span fb, uint32_t word, uint32_t* usize_out = nullptr, uint32_t* csize_out = nullptr);

// A game's globals over some QB files (qbglob.Game, zoneqb.FileGame): every item by its name, in the files' order.
class QbGlobals {
 public:
  void AddFile(uint32_t full, Bytes data) {
    const size_t fi = files_.size();
    files_.push_back(std::move(data));
    for (const QbItem& it : QbItems(files_.back(), full)) {
      auto& list = items_[it.key];
      if (list.empty()) order_.push_back(it.key);
      list.push_back({fi, it});
    }
  }
  bool Has(uint32_t key) const { return items_.count(key) != 0; }
  // The first item of that name and type's value, or null.
  std::shared_ptr<qb::Value> FirstOfType(uint32_t key, uint8_t type) const;
  // The first item of that name that is not a script, its type in `type` (108_song_import/qbitems.Game.value), or
  // null.
  std::shared_ptr<qb::Value> FirstData(uint32_t key, uint8_t* type = nullptr) const;
  const std::vector<uint32_t>& order() const { return order_; }
  uint8_t TypeOf(uint32_t key) const { return First(key).item.type; }
  // The first item's value (its[0]).
  std::shared_ptr<qb::Value> Value(uint32_t key) const;
  // The first script of that name's body, or nullopt.
  std::optional<Bytes> Script(uint32_t key) const;

 private:
  struct Ref {
    size_t file;
    QbItem item;
  };
  const Ref& First(uint32_t key) const;
  std::vector<Bytes> files_;
  std::unordered_map<uint32_t, std::vector<Ref>> items_;
  std::vector<uint32_t> order_;
};

// The game's qb.pab: qb.pak's index of .qb files. Their offsets are absolute in the .pab in WoR, GH5 and Band Hero;
// from each entry in the World Tour-era games, the .pab after an index area of the smallest one. The convention under
// which more files start with a QB header (0x1C at +8) is taken (qbglob.Game).
QbGlobals ReadQbPab(Span index, Span pab);

// An item to write: a value of `type`, or a script's body.
struct OutItem {
  uint32_t key = 0;
  uint8_t type = 0;  // 7: a script
  std::shared_ptr<qb::Value> value;
  Bytes body;
};

// A QB data file as the zones' own (gh5_zone_to_wor.qb_file): a 0x1C-byte header (0, size, 0x1C000000, 0,
// size - 0x1C, 0, 0), then each item followed at once by its value (a script: [checksum, size, size, body]).
Bytes QbFile(uint32_t file_key, const std::vector<OutItem>& items);
// A QB file's items as the Python's rename_zone.read_qb: each value decoded, each script's body.
std::vector<OutItem> ReadQbItems(Span d, uint32_t file_key);

}  // namespace launcher::ghqb
