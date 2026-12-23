// GH World Tour's downloaded songs as the official "Guitar Hero World Tour DLC Patch" has them (the six by Jimi Hendrix
// as the community's "Hendrix Pack for WoR"): numbers only, written by our gen_ghwt_dlc.py into
// song_official_ghwt_dlc.bin. A lyric syllable or vocal marker line is pieces of the player's own song's.
//   u16 songs, each: u16 its number (dlc<N>), u8 sections, each: u8 its place in kNoteOrder, u8 kind
//     kind 0, the whole section: count, its elements
//     kind 1, a part of it: count, the elements to take away; count, those to add
//     kind 2, texts: count, each: u8 pieces, its time, each piece: u8 'l', 'm', 'L', 'M' or 'p', index, start, end;
//             or u8 255, the first and how many of the section's own elements stay as they are
//   An element: its time as the difference to the one before it (zigzag), then its other bytes as they are. Counts,
//   times, indexes: 7 bits a byte, the low ones first.
constexpr uint8_t kGhwtDlcOfficial[] = {
#embed "song_official_ghwt_dlc.bin"
};

const OfficialTable& GhwtDlcOfficialTable() {
  static const OfficialTable table = [] {
    static const std::map<std::string, uint32_t> kSizes = {
        {"vocalstarpower", 6}, {"bandmoment", 8}, {"vocals", 7},  {"vocalphrase", 4}, {"vocalfreeform", 10},
        {"guitarmarkers", 8},  {"fretbar", 4},    {"timesig", 6}};
    const Span b(kGhwtDlcOfficial);
    size_t at = 0;
    auto byte = [&]() -> uint32_t {
      if (at >= b.size()) throw Failure("the downloaded songs' table cut short");
      return b[at++];
    };
    auto number = [&] {
      uint32_t v = 0;
      for (int shift = 0;; shift += 7) {
        const uint32_t x = byte();
        v |= (x & 0x7F) << shift;
        if (x < 0x80) return v;
      }
    };
    auto word = [&] {
      const uint32_t high = byte();
      return high << 8 | byte();
    };
    auto time = [&](uint32_t& t) {
      const uint32_t z = number();
      t += (z >> 1) ^ (0u - (z & 1));
    };
    auto elements = [&](uint32_t size) {
      Bytes out;
      uint32_t t = 0;
      for (uint32_t n = number(); n; --n) {
        time(t);
        A32(out, t);
        for (uint32_t i = 4; i < size; ++i) out.push_back(uint8_t(byte()));
      }
      return out;
    };
    OfficialTable out;
    for (uint32_t songs = word(); songs; --songs) {
      OfficialSong s;
      const std::string dlc = "dlc" + std::to_string(word());
      for (uint32_t sections = byte(); sections; --sections) {
        const uint32_t place = byte(), kind = byte();
        if (place >= std::size(kNoteOrder)) throw Failure("the downloaded songs' table is not one");
        const std::string section = kNoteOrder[place];
        const auto known = kSizes.find(section);
        const uint32_t size = known != kSizes.end() ? known->second : section.ends_with("starpower") ? 6 : 8;
        if (kind == 0) {
          s.whole.push_back({section, elements(size)});
        } else if (kind == 1) {
          Bytes gone = elements(size);
          s.notes.push_back({section, std::move(gone), elements(size)});
        } else {
          OfficialSong::Text text{section, {}};
          uint32_t t = 0;
          for (uint32_t n = number(); n; --n) {
            uint32_t pieces = byte();
            if (pieces == 255) {
              OfficialSong::TextRow row{};
              row.from = uint16_t(number());
              row.copies = uint16_t(number());
              text.rows.push_back(std::move(row));
              continue;
            }
            time(t);
            OfficialSong::TextRow row{t, {}};
            for (; pieces; --pieces) {
              OfficialSong::Piece p{};
              p.source = char(byte());
              p.index = uint16_t(number());
              p.start = uint16_t(number());
              p.end = uint16_t(number());
              row.pieces.push_back(p);
            }
            text.rows.push_back(std::move(row));
          }
          s.texts.push_back(std::move(text));
        }
      }
      out.emplace_back(dlc, std::move(s));
    }
    return out;
  }();
  return table;
}

// The downloaded songs' section names that none of the disc's own songs has: short labels.
constexpr const char16_t* kWtSectionLabels[] = {
#include "song_labels_ghwt_dlc.inc"
};
