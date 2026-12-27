// venue_import.h. Follows our gh5_zone_to_wor.py and its modules
// (zone_extras.py, snp_bake.py, luts.py, encore_bank.py, convert_gh5_all.py) and the World Tour-era games' steps
// (102_ghvh_venues: wt_cameras.py, wt_particles.py, rename_zone.py, convert_ghvh.py; 104_ghm_venues: ghm_fixes.py,
// convert_ghm.py; GH Smash Hits' 123_smash_hits/venues/convert_ghsh.py), step by step; compare_venue_packs.py compares
// the two packs file by file.

#include "venue_import.h"

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <iterator>
#include <map>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

#include "gh_formats.h"
#include "gh_models.h"
#include "gh_qb_files.h"
#include "qb_script.h"
#include "venue_wt.h"
#include "ska_v0.h"

namespace launcher {
namespace {

using Bytes = std::vector<uint8_t>;
using Span = std::span<const uint8_t>;

// --- the recipes (venue_recipes.inc) ----------------------------------------------------------------------------------

// What the converter does to a global it copies (zone_extras.extras), in this order: wt_particles.fix_definition
// (a lit particle without a lightgroup: none), ghm_fixes.definition_group (the group none made imported_none),
// ghm_fixes.wor_look (WoR's namesake's colour, size and burn), ghm_fixes.near_fade (WoR's near fade), the World Tour
// creation parameters' names, SkeletonAssetContext = the zone.
enum : uint8_t {
  kFixContext = 1,
  kFixDefinition = 2,
  kFixGroup = 4,
  kFixWorLook = 8,
  kFixNearFade = 16,
  kFixCreation = 32,
};
// A global or script the zone needs that WoR lacks, as zone_extras.extras gives it: `key` the item written, taken from
// `from` 'S' the source game's global `source_key`, 'T' WoR's own global, 'X' the source game's script, 'B' the stub
// `stub`; `fixes` (kFix*), `wor_key` WoR's global of the same name (wor_look's and near_fade's), 0 when none.
struct VenueExtra {
  uint32_t key;
  char from;
  uint32_t source_key;
  uint8_t fixes;
  const char* stub;
  uint32_t wor_key;
};
// A skin of the zone that one of WoR's zones has its own copy of (re-exported for WoR: the crowd's), by its full
// path's key, and that zone's file; `wor_full` the WoR skin put in its place (GH Van Halen's and GH Metallica's crowd
// peds: wt_scene.wor_peds), 0 for WoR's copy of the same file.
struct WorSkin {
  uint32_t full;
  const char* zone_file;
  uint32_t wor_full;
};
struct KeyPair {
  uint32_t from, to;
};
struct VenueRecipe {
  const char* id;        // the game's LevelZones entry (load_z_cairo): imported_venues_off's
  const char* zone;      // Z_Cairo: its pak, its globals' prefix
  uint32_t title;        // its name's key in the game's texts
  bool title_in_wor;     // WoR's texts have that key too (the game shows its own)
  bool visualizer;       // its screens show the visualizer in its own game
  const char* tone_map;  // its color grading's LUT (tex\LUTs\<name>.dds), or none
  std::span<const VenueExtra> extras;
  std::span<const char* const> fx;      // the source game's particle definitions its scripts name (GP_FX_...)
  std::span<const uint32_t> skeletons;  // the source's global .ske its objects name that WoR lacks (name keys)
  std::span<const uint32_t> images;     // the source's global .img its particles name that WoR lacks (name keys)
  std::span<const WorSkin> wor_skins;
  const char* out_zone;                 // the zone's name in WoR when it is another (rename_zone), else null
  std::span<const uint32_t> leave_out;  // the zone's files left out (full keys: GH Metallica's tutorials and guest)
  std::span<const KeyPair> rename;      // rename_zone.key_map, when out_zone
};
// WoR's crowd sounds of a venue size (ghm_fixes.wor_crowd_sounds): each sample's name key in WoR's zone, and the key
// it is written under (0: its own).
struct CrowdSound {
  uint32_t wor_name;
  uint32_t out_key;
};
struct CrowdSet {
  const char* size;
  const char* wor_zone_file;
  std::span<const CrowdSound> sounds;
};

#include "venue_recipes.inc"

std::span<const VenueRecipe> Recipes(SourceGame game) {
  if (game == SourceGame::kGh5) return k_gh5_venues;
  if (game == SourceGame::kBh) return k_bh_venues;
  if (game == SourceGame::kGhm) return k_ghm_venues;
  if (game == SourceGame::kGhvh) return k_ghvh_venues;
  if (game == SourceGame::kGhsh) return k_ghsh_venues;
  if (game == SourceGame::kGhwt) return k_ghwt_venues;
  return {};
}

struct Failure : std::runtime_error {
  using std::runtime_error::runtime_error;
};

std::string Lower(std::string_view s) {
  std::string out(s);
  for (char& c : out) c = char(std::tolower(static_cast<unsigned char>(c)));
  return out;
}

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
void PF(Bytes& b, size_t at, double v) { gh::PutBEF(b, at, float(v)); }
void Append(Bytes& out, Span b) { out.insert(out.end(), b.begin(), b.end()); }


// The archive and QB file helpers shared with the songs' importer (gh_qb_files.h).
using ghqb::AlignOf;
using ghqb::Entry;
using ghqb::OutItem;
using ghqb::QbFile;
using ghqb::QbGlobals;
using ghqb::QbItem;
using ghqb::QbItems;
using ghqb::ReadPak;
using ghqb::ReadQbItems;
using ghqb::ReadQbPab;
using ghqb::ReadSplitPak;
using ghqb::ScriptBody;
using ghqb::WritePak;

// --- static scenes ----------------------------------------------------------------------------------------------------

// A static scene's 0x90 mesh record, GH5 -> WoR (scn_record.py's rule): the first stream stays in slot 1 (+0x10),
// +0x14 = stride << 24 | vertex count, (index count, vertex count) from +0x60 to +0x78 / +0x7C, +0x7C -> +0x64,
// +0x74 -> +0x68, flag bytes +0x68 / +0x6E / +0x6D -> +0x82 / +0x84 / +0x85, +0x54 / +0x58 = -1.
Bytes ConvertStaticRecord(Span r) {
  Bytes out(0x90, 0);
  std::copy(r.begin(), r.begin() + 0x14, out.begin());
  const uint32_t icount = gh::BE16(r, 0x60), vcount = gh::BE16(r, 0x62);
  const uint32_t size = W(r, 0x1C);
  if (vcount && size % vcount) throw Failure("a scene's first stream is not a whole number of vertices");
  const uint32_t stride = vcount ? size / vcount : 0;
  PW(out, 0x14, (stride << 24) | vcount);
  std::copy(r.begin() + 0x20, r.begin() + 0x2C, out.begin() + 0x20);
  std::copy(r.begin() + 0x30, r.begin() + 0x54, out.begin() + 0x30);
  PW(out, 0x54, 0xFFFFFFFF);
  PW(out, 0x58, 0xFFFFFFFF);
  std::copy(r.begin() + 0x5C, r.begin() + 0x60, out.begin() + 0x5C);
  std::copy(r.begin() + 0x7C, r.begin() + 0x80, out.begin() + 0x64);
  std::copy(r.begin() + 0x74, r.begin() + 0x78, out.begin() + 0x68);
  PW(out, 0x78, icount);
  PW(out, 0x7C, vcount << 16);
  out[0x82] = r[0x68];
  out[0x84] = r[0x6E];
  out[0x85] = r[0x6D];
  return out;
}

// A .scn: the materials (gh::Gh5MaterialToWor) and the records converted; the scene's offsets are relative to its
// start, so a material block of another size only moves it.
Bytes ConvertScene(Span g) {
  if (g.size() < 0x90) throw Failure("a scene too small");
  const uint32_t mb = W(g, 0x84);
  const size_t s0 = gh::Align(0x80 + size_t(mb), 0x80);
  const int nmat = g[0x83] | (g[0x82] << 8);
  Bytes mats;
  size_t a = 0x90;
  for (int i = 0; i < nmat; ++i) {
    const uint32_t size = W(g, a + 0x94);
    if (size == 0 || a + size > g.size()) throw Failure("a scene's material not understood");
    Append(mats, gh::Gh5MaterialToWor(g.subspan(a, size)));
    a += size;
  }
  if (a != 0x80 + size_t(mb) || s0 > g.size()) throw Failure("a scene's materials do not fill their block");
  const size_t new_mb = 0x10 + mats.size();
  const size_t s0n = gh::Align(0x80 + new_mb, 0x80);
  Bytes out(g.begin(), g.begin() + 0x90);
  PW(out, 0x84, uint32_t(new_mb));
  const uint8_t fill = s0 > 0x80 + mb ? g[0x80 + mb] : 0;
  Append(out, mats);
  out.insert(out.end(), s0n - 0x80 - new_mb, fill);
  const size_t scene_at = out.size();
  Append(out, g.subspan(s0));
  Span scene(out.data() + scene_at, out.size() - scene_at);
  const uint32_t nrec = W(scene, 0x4C), rec0 = W(scene, 0x80);
  if (gh::BE16(scene, 0x32) != 0x90) throw Failure("a scene's record size not understood");
  for (uint32_t i = 0; i < nrec; ++i) {
    const size_t at = scene_at + rec0 + 0x90 * size_t(i);
    if (at + 0x90 > out.size()) throw Failure("a scene's records past its end");
    const Bytes rec = ConvertStaticRecord(Span(out.data() + at, 0x90));
    std::copy(rec.begin(), rec.end(), out.begin() + at);
  }
  out.resize(gh::Align(out.size(), 0x20), 0);
  return out;
}


std::string Source(Span body) {
  std::string text, error;
  if (!qb::Source(body, text, &error)) throw Failure("a script not read: " + error);
  return text;
}
std::optional<Bytes> Compile(std::string_view text) {
  Bytes body;
  if (!qb::Compile(text, body)) return std::nullopt;
  return body;
}

// GH5's and Band Hero's <zone>_sfx_Get_Venue_Size returns the venue's size as a string (struct{VenueSize=
// "Medium_EXT"}); WoR's switches want a checksum, so every venue took the MD_INT crowd samples it lacks. The file
// (scripts only) written again with the size as a checksum, its scripts uncompressed, and the size; nullopt when not
// that file. GH Metallica's crowd script plays the Ice Cave (its script says Cave) as Large_EXT, and GH Smash Hits'
// London (its script says LONDON: its own crowd events) is played as Medium_INT: written so
// (gh5_zone_to_wor.VENUE_SIZE_AS_SOURCE).
std::optional<std::pair<Bytes, std::string>> FixVenueSize(Span d, uint32_t file_key, const std::string& zone,
                                                          const std::string& game_id) {
  const uint32_t want = gh::Key(zone + "_sfx_Get_Venue_Size");
  std::vector<OutItem> items;
  bool found = false;
  for (const QbItem& it : QbItems(d, file_key)) {
    if (it.type != 0x07) return std::nullopt;
    OutItem o;
    o.key = it.key;
    o.type = 0x07;
    o.body = ScriptBody(d, it.word);
    found |= it.key == want;
    items.push_back(std::move(o));
  }
  if (!found) return std::nullopt;
  std::string chosen;
  for (OutItem& it : items) {
    if (it.key != want) continue;
    // VenueSize = "<word>" (the Python's regular expression on its text; the name written #XXXXXXXX here).
    const std::string text = Source(it.body);
    const std::string name = "#" + Hex8(gh::Key("VenueSize"));
    std::optional<std::string> size;
    for (size_t p = text.find(name); p != std::string::npos && !size; p = text.find(name, p + 1)) {
      size_t at = p + name.size();
      while (at < text.size() && std::isspace(static_cast<unsigned char>(text[at]))) ++at;
      if (at >= text.size() || text[at] != '=') continue;
      ++at;
      while (at < text.size() && std::isspace(static_cast<unsigned char>(text[at]))) ++at;
      if (at >= text.size() || text[at] != '"') continue;
      size_t end = at + 1;
      while (end < text.size() && (std::isalnum(static_cast<unsigned char>(text[end])) || text[end] == '_')) ++end;
      if (end == at + 1 || end >= text.size() || text[end] != '"') continue;
      size = text.substr(at + 1, end - at - 1);
    }
    if (!size) return std::nullopt;  // already a checksum (or another form): left as it is
    if (game_id == "ghm" && Lower(zone) == "z_icecave") size = "Large_EXT";
    if (game_id == "ghsh" && Lower(zone) == "z_london") size = "Medium_INT";
    auto body = Compile("\nreturn struct{VenueSize=" + *size + "}\nendscript");
    if (!body) return std::nullopt;
    it.body = std::move(*body);
    chosen = *size;
  }
  return std::make_pair(QbFile(file_key, items), chosen);
}

// --- LZSS (the games' own: a 4096-byte ring of spaces written from 4078, flag bytes LSB first, 1 a literal) -----------

// Compressed with the fewest bits (9 a literal, 17 a match of 3-18 bytes in the last 4078 bytes of the ring, its
// initial spaces included), as gh5_zone_to_wor.lzss_compress: at most the game's own size.
Bytes LzssCompress(Span data) {
  constexpr size_t base = 4078;
  Bytes full(base, ' ');
  Append(full, data);
  const size_t n = full.size();
  std::vector<std::pair<size_t, size_t>> longest(n, {0, 0});
  for (size_t i = base; i < n; ++i) {
    size_t best_len = 0, best_at = 0;
    const size_t limit = std::min<size_t>(18, n - i);
    if (limit >= 3) {
      const size_t start = i >= base ? i - base : 0;
      for (size_t j = start; j + 3 <= i + 2 && j < i; ++j) {
        if (full[j] != full[i] || full[j + 1] != full[i + 1] || full[j + 2] != full[i + 2]) continue;
        size_t k = 3;
        while (k < limit && full[j + k] == full[i + k]) ++k;
        if (k >= best_len) {
          best_len = k;
          best_at = j;
          if (k == limit) break;
        }
      }
    }
    longest[i] = {best_len, best_at};
  }
  std::vector<size_t> cost(n + 1, 0), choice(n + 1, 0);
  for (size_t i = n; i-- > base;) {
    cost[i] = cost[i + 1] + 9;
    choice[i] = 0;
    for (size_t length = 3; length <= longest[i].first; ++length) {
      const size_t c = cost[i + length] + 17;
      if (c < cost[i]) {
        cost[i] = c;
        choice[i] = length;
      }
    }
  }
  Bytes out;
  size_t i = base;
  while (i < n) {
    const size_t flag_at = out.size();
    out.push_back(0);
    uint8_t flags = 0;
    for (int bit = 0; bit < 8; ++bit) {
      if (i >= n) break;
      const size_t length = choice[i];
      if (length) {
        const size_t pos = longest[i].second & 4095;
        out.push_back(uint8_t(pos & 0xFF));
        out.push_back(uint8_t(((pos >> 4) & 0xF0) | (length - 3)));
        i += length;
      } else {
        flags |= uint8_t(1 << bit);
        out.push_back(full[i]);
        ++i;
      }
    }
    out[flag_at] = flags;
  }
  return out;
}

// The game's own decoder (sub_824819F8): it reads the compressed stream to its end, whatever size the item gives.
Bytes GameLzss(Span src) {
  uint8_t window[4096];
  std::memset(window, ' ', sizeof window);
  size_t r = 4078, i = 0;
  uint32_t flags = 0;
  Bytes out;
  const size_t n = src.size();
  while (true) {
    flags >>= 1;
    if (!(flags & 0x100)) {
      if (i >= n) break;
      flags = src[i++] | 0xFF00u;
    }
    if (flags & 1) {
      if (i >= n) break;
      const uint8_t c = src[i++];
      out.push_back(c);
      window[r] = c;
      r = (r + 1) & 4095;
    } else {
      if (i + 1 >= n) break;
      const uint8_t lo = src[i], hi = src[i + 1];
      i += 2;
      const size_t pos = lo | ((hi & 0xF0) << 4);
      for (int k = 0; k < (hi & 0x0F) + 3; ++k) {
        const uint8_t c = window[(pos + k) & 4095];
        out.push_back(c);
        window[r] = c;
        r = (r + 1) & 4095;
      }
    }
  }
  return out;
}

// `data` compressed into exactly `size` bytes: after it, literals of `pad` (endscript) in the last flag byte's free
// bits and in further groups (gh5_zone_to_wor.lzss_padded). nullopt when it does not fit.
std::optional<Bytes> LzssPadded(Span data, size_t size, uint8_t pad = 0x24) {
  Bytes c = LzssCompress(data);
  if (c.size() > size) return std::nullopt;
  size_t i = 0, used = 0;
  std::optional<size_t> last_flag;
  while (i < c.size()) {
    last_flag = i;
    const uint8_t f = c[i++];
    used = 0;
    for (int bit = 0; bit < 8; ++bit) {
      if (i >= c.size()) break;
      ++used;
      i += (f >> bit) & 1 ? 1 : 2;
    }
  }
  if (last_flag && used < 8) {
    for (size_t bit = used; bit < 8; ++bit) {
      if (c.size() >= size) break;
      c[*last_flag] |= uint8_t(1 << bit);
      c.push_back(pad);
    }
  }
  while (c.size() < size) {
    c.push_back(0xFF);
    for (int k = 0; k < 8; ++k) {
      if (c.size() >= size) break;
      c.push_back(pad);
    }
  }
  return c;
}

// --- the scripts' rewrites: the godrays at WoR's scale, the zone's own particle definitions -----------------------------

// The Python's text of a float (qbasm.f32_text): the fewest %g digits that read back to the same bits, as a double.
double PythonFloat(uint32_t bits) {
  float f;
  std::memcpy(&f, &bits, 4);
  char s[64];
  for (int p = 1; p < 10; ++p) {
    std::snprintf(s, sizeof s, "%.*g", p, double(f));
    const float back = std::strtof(s, nullptr);
    uint32_t b;
    std::memcpy(&b, &back, 4);
    if (b == bits) return std::strtod(s, nullptr);
  }
  return double(f);
}

// x as a float32 with its 16 low bits 0 (7 bits of mantissa): its bytes compress.
uint32_t RoundBits(double x) {
  const float f = float(x);
  uint32_t w;
  std::memcpy(&w, &f, 4);
  return (w + 0x8000) & 0xFFFF0000;
}

std::string FloatText(uint32_t bits) {
  float f;
  std::memcpy(&f, &bits, 4);
  char s[64];
  for (int p = 1; p < 10; ++p) {
    std::snprintf(s, sizeof s, "%.*g", p, double(f));
    const float back = std::strtof(s, nullptr);
    uint32_t b;
    std::memcpy(&b, &back, 4);
    if (b == bits) {
      std::string t = s;
      if (t.find_first_of(".en") == std::string::npos) t += ".0";
      return t;
    }
  }
  return "f'" + Hex8(bits) + "'";
}

// The bits of a float word of the compiler's text (FloatText's forms), or nullopt.
std::optional<uint32_t> ParseFloatWord(std::string_view w) {
  if (w.size() == 11 && w.substr(0, 2) == "f'" && w.back() == '\'') {
    return uint32_t(std::stoul(std::string(w.substr(2, 8)), nullptr, 16));
  }
  const std::string s(w);
  char* end = nullptr;
  const float f = std::strtof(s.c_str(), &end);
  if (end != s.c_str() + s.size()) return std::nullopt;
  uint32_t b;
  std::memcpy(&b, &f, 4);
  return b;
}

constexpr double kGodrayIntensityScale = 1.0 / 3.0;
constexpr double kGodrayRangeScale = 0.27;
constexpr double kGodrayIntensityMax = 3.0;

// GH5's and Band Hero's godrays at WoR's scale (gh5_zone_to_wor._godray_text): in each struct literal of a line that
// is a godray turned on, colormodulate's color excess folded into its intensity, the intensity x 1/3 (at most 3), the
// range x 0.27. The compiler's text names every key #XXXXXXXX.
std::string GodrayText(const std::string& text) {
  static const std::string type_godray = "#" + Hex8(gh::Key("type")) + "=#" + Hex8(gh::Key("godray"));
  static const std::string on_1 = "#" + Hex8(gh::Key("on")) + "=1";
  static const std::string color = "#" + Hex8(gh::Key("colormodulate")) + "=[f:";
  static const std::string range = "#" + Hex8(gh::Key("range")) + "=";
  std::string out;
  size_t pos = 0;
  while (true) {
    size_t p = text.find("struct{", pos);
    size_t last = std::string::npos;
    while (p != std::string::npos) {
      size_t line_end = text.find('\n', p);
      if (line_end == std::string::npos) line_end = text.size();
      const size_t brace = text.rfind('}', line_end - 1);
      if (brace != std::string::npos && brace >= p + 7) {
        last = brace;
        break;
      }
      p = text.find("struct{", p + 1);
    }
    if (p == std::string::npos) break;
    out += text.substr(pos, p - pos);
    std::string s = text.substr(p, last + 1 - p);
    if (s.find(type_godray) != std::string::npos && s.find(on_1) != std::string::npos) {
      std::string t;
      size_t at = 0;
      for (size_t c = s.find(color); c != std::string::npos; c = s.find(color, at)) {
        const size_t close = s.find(']', c + color.size());
        if (close == std::string::npos) break;
        std::vector<double> v;
        bool ok = true;
        const std::string list = s.substr(c + color.size(), close - c - color.size());
        size_t a = 0;
        while (a <= list.size()) {
          size_t comma = list.find(',', a);
          if (comma == std::string::npos) comma = list.size();
          auto bits = ParseFloatWord(std::string_view(list).substr(a, comma - a));
          if (!bits) ok = false;
          else v.push_back(PythonFloat(*bits));
          a = comma + 1;
        }
        t += s.substr(at, c - at);
        if (!ok || v.size() < 4) {
          t += s.substr(c, close + 1 - c);
        } else {
          const double k = std::max({v[0], v[1], v[2]});
          if (k > 1) v = {v[0] / k, v[1] / k, v[2] / k, v[3] * k};
          v[3] = std::min(v[3] * kGodrayIntensityScale, kGodrayIntensityMax);
          std::string vals;
          for (size_t i = 0; i < v.size(); ++i) vals += (i ? "," : "") + FloatText(RoundBits(v[i]));
          t += color + vals + "]";
        }
        at = close + 1;
      }
      t += s.substr(at);
      s = std::move(t);
      t.clear();
      at = 0;
      for (size_t c = s.find(range); c != std::string::npos; c = s.find(range, at)) {
        size_t e = c + range.size();
        while (e < s.size() && (std::isdigit(static_cast<unsigned char>(s[e])) || std::strchr(".e+-", s[e]))) ++e;
        t += s.substr(at, c - at);
        auto bits = e > c + range.size() ? ParseFloatWord(std::string_view(s).substr(c + range.size(), e - c -
                                                                                     range.size()))
                                         : std::nullopt;
        if (bits) {
          t += range + FloatText(RoundBits(PythonFloat(*bits) * kGodrayRangeScale));
        } else {
          t += s.substr(c, e - c);
        }
        at = e;
      }
      t += s.substr(at);
      s = std::move(t);
    }
    out += s;
    pos = last + 1;
  }
  out += text.substr(pos);
  return out;
}

// Each $GP_FX_... of the zone's own game (`fx`: its key -> the key of <name>_<game>) pointed at the converter's copy
// of the source's definition (gh5_zone_to_wor.fx_text_fn).
std::string FxText(const std::string& text, const std::unordered_map<uint32_t, uint32_t>& fx) {
  std::string out;
  size_t pos = 0;
  for (size_t p = text.find("$#", pos); p != std::string::npos; p = text.find("$#", pos)) {
    if (p + 10 > text.size()) break;
    const std::string hex = text.substr(p + 2, 8);
    bool ok = std::all_of(hex.begin(), hex.end(), [](char c) { return std::isxdigit(static_cast<unsigned char>(c)); });
    if (ok && p + 10 < text.size() && (std::isalnum(static_cast<unsigned char>(text[p + 10])) || text[p + 10] == '_')) {
      ok = false;
    }
    auto it = ok ? fx.find(uint32_t(std::stoul(hex, nullptr, 16))) : fx.end();
    out += text.substr(pos, p - pos);
    if (it != fx.end()) {
      out += "$#" + Hex8(it->second);
    } else {
      out += text.substr(p, 10);
    }
    pos = p + 10;
  }
  out += text.substr(pos);
  return out;
}

// The zone's QB file with each script's text changed by `text_fn` (it keeps the bytecode's size). The scripts' LZSS
// streams are written again in their own room, so the file's layout stays as it is; a script where that cannot be done
// exactly is left as it is (gh5_zone_to_wor.rewrite_scripts). Returns how many were changed.
template <typename Fn>
int RewriteScripts(Bytes& d, uint32_t file_key, Fn text_fn, std::vector<std::string>& left) {
  const Bytes in = d;
  int changed = 0;
  for (const QbItem& it : QbItems(in, file_key)) {
    if (it.type != 0x07) continue;
    uint32_t usize = 0, csize = 0;
    const Bytes body = ScriptBody(in, it.word, &usize, &csize);
    std::string text;
    if (!qb::Source(body, text)) continue;
    const std::string new_text = text_fn(text);
    if (new_text == text) continue;
    const auto new_body = Compile(new_text);
    if (!new_body) {
      left.push_back(Hex8(it.key) + " (not compiled)");
      continue;
    }
    const auto again = Compile(text);
    if (!again || *again != body || new_body->size() != body.size()) {
      left.push_back(Hex8(it.key) + " (not a byte-for-byte compile)");
      continue;
    }
    Bytes new_raw;
    if (usize == csize) {
      new_raw = *new_body;
    } else {
      auto packed = LzssPadded(*new_body, csize);
      if (!packed) {
        left.push_back(Hex8(it.key) + " (compressed again, over its room)");
        continue;
      }
      const Bytes decoded = GameLzss(*packed);
      bool ok = decoded.size() >= new_body->size() &&
                std::equal(new_body->begin(), new_body->end(), decoded.begin()) &&
                std::all_of(decoded.begin() + new_body->size(), decoded.end(), [](uint8_t c) { return c == 0x24; });
      if (!ok) {
        left.push_back(Hex8(it.key) + " (not decompressed back)");
        continue;
      }
      PW(d, it.word + 4, uint32_t(decoded.size()));
      new_raw = std::move(*packed);
    }
    std::copy(new_raw.begin(), new_raw.end(), d.begin() + it.word + 12);
    ++changed;
  }
  return changed;
}

// --- LUTs (luts.py) ---------------------------------------------------------------------------------------------------

const uint32_t kTex = gh::Key(".tex");

bool IsDictionary(Span d) { return d.size() >= 12 && W(d, 0) == 0xFACECAA7; }

// (the dictionary, its texture's entry offset) of `key` in any .tex dictionary of an inflated pak's entries.
std::optional<std::pair<const Bytes*, size_t>> FindTexture(const std::vector<Entry>& pak, uint32_t key) {
  for (const Entry& e : pak) {
    if (e.kind != kTex || !IsDictionary(e.data)) continue;
    const size_t count = gh::BE16(e.data, 6), table = W(e.data, 8);
    for (size_t n = 0; n < count; ++n) {
      if (W(e.data, table + 40 * n + 4) == key) return std::make_pair(&e.data, table + 40 * n);
    }
  }
  return std::nullopt;
}

// A .tex dictionary holding one texture of another (luts.one_texture_dictionary).
Bytes OneTextureDictionary(const Bytes& d, size_t at) {
  Bytes ent(d.begin() + at, d.begin() + at + 40);
  const uint32_t hdr_at = W(ent, 28), size = W(ent, 32), data_at = W(ent, 36);
  if (size_t(hdr_at) + 0x34 > d.size() || size_t(data_at) + size > d.size()) throw Failure("a LUT past its file");
  constexpr uint32_t table = 0x50, hdr = 0x78;
  PW(ent, 24, 0x1000 + size);
  PW(ent, 28, hdr);
  PW(ent, 32, size);
  PW(ent, 36, 0x1000);
  Bytes out(0x1000 + ((size + 0xFFF) & ~0xFFFu), 0);
  PW(out, 0, 0xFACECAA7);
  out[4] = 0x01;
  out[5] = 0x1C;
  out[6] = 0;
  out[7] = 1;
  PW(out, 8, table);
  PW(out, 12, hdr + 0x34);
  PW(out, 16, 0xFFFFFFFF);
  PW(out, 20, 1);
  PW(out, 24, 0x1C);
  std::fill(out.begin() + 0x1C, out.begin() + table, 0xEF);
  std::copy(ent.begin(), ent.end(), out.begin() + table);
  std::copy(d.begin() + hdr_at, d.begin() + hdr_at + 0x34, out.begin() + hdr);
  std::copy(d.begin() + data_at, d.begin() + data_at + size, out.begin() + 0x1000);
  return out;
}

// A zone's .tex dictionary with every LUT WoR's z_in_game also has renamed (luts.rename_shared_luts): a tone map set
// to lut_default while such a zone was loaded found the zone's copy and kept it once the zone was gone.
int RenameSharedLuts(Bytes& d, const std::string& zone, const std::unordered_map<uint32_t, std::string>& shared) {
  if (!IsDictionary(d)) return 0;
  const size_t count = gh::BE16(d, 6), table = W(d, 8);
  int renamed = 0;
  for (size_t n = 0; n < count; ++n) {
    auto it = shared.find(W(d, table + 40 * n + 4));
    if (it == shared.end()) continue;
    std::string base = it->second.substr(it->second.rfind('\\') + 1);
    base = base.substr(0, base.size() - 4);
    PW(d, table + 40 * n + 4, gh::Key("tex\\LUTs\\" + base + "_" + Lower(zone) + "_own.dds"));
    ++renamed;
  }
  return renamed;
}

// --- the lighting snapshots (snp_bake.py) -----------------------------------------------------------------------------

using Fields = std::unordered_map<uint32_t, std::pair<uint8_t, std::shared_ptr<qb::Value>>>;

double Bits(uint32_t w) {
  float f;
  std::memcpy(&f, &w, 4);
  return double(f);
}
double F32(double x) { return double(float(x)); }
uint32_t K(const char* name) { return gh::Key(name); }

// A field as a float (snp_bake.fval): a float, or an int (signed); nullopt otherwise.
std::optional<double> FVal(const Fields& e, const char* name) {
  auto it = e.find(K(name));
  if (it == e.end()) return std::nullopt;
  const uint8_t t = it->second.first;
  const uint32_t x = it->second.second->word;
  if (t == 2) return Bits(x);
  if (t == 1) return double(int32_t(x));
  return std::nullopt;
}
double FVal(const Fields& e, const char* name, double dflt) { return FVal(e, name).value_or(dflt); }

// A pair's, vector's or array's floats (snp_bake.vec / node_floats).
std::optional<std::vector<double>> Vec(const std::pair<uint8_t, std::shared_ptr<qb::Value>>& f) {
  const uint8_t t = f.first;
  const qb::Value& v = *f.second;
  std::vector<double> out;
  if (t == 5 || t == 6) {
    for (size_t i = 1; i < v.words.size(); ++i) out.push_back(Bits(v.words[i]));
    return out;
  }
  if (t == 0x0C) {
    for (const auto& el : v.elems) out.push_back(Bits(el->word));
    return out;
  }
  return std::nullopt;
}
std::optional<std::vector<double>> NodeVec(const Fields* node, const char* name) {
  if (!node) return std::nullopt;
  auto it = node->find(K(name));
  if (it == node->end()) return std::nullopt;
  return Vec(it->second);
}
// A node's scalar (snp_bake.node_floats on a float or an int: the int unsigned there).
std::optional<double> NodeScalar(const Fields* node, const char* name) {
  if (!node) return std::nullopt;
  auto it = node->find(K(name));
  if (it == node->end()) return std::nullopt;
  if (it->second.first == 2) return Bits(it->second.second->word);
  if (it->second.first == 1) return double(it->second.second->word);
  return std::nullopt;
}

Bytes Header(uint32_t key, bool light, const std::vector<double>* pos, const std::vector<double>* quat) {
  Bytes r(0x60, 0);
  PW(r, 0, 0x4BE5E3A5);
  PW(r, 4, key);
  PW(r, 0x14, light ? 9 : 10);
  PW(r, 0x20, light ? 0x259AE4CE : 0x7166A8B8);
  if (pos) {
    if (pos->size() < 3 || !quat || quat->size() < 4) throw Failure("a light's place not understood");
    for (int i = 0; i < 3; ++i) PF(r, 0x30 + 4 * i, (*pos)[i]);
    PF(r, 0x3C, 1.0);
    for (int i = 0; i < 4; ++i) PF(r, 0x40 + 4 * i, (*quat)[i]);
    r[0x50] = 1;
    r[0x51] = 1;
  }
  return r;
}

double Color(double c) {
  const double inv255 = F32(1.0 / 255.0);
  return F32(F32(c) * inv255);
}

Bytes LightRecord(const Fields& e, const Fields* node) {
  const uint32_t key = e.at(K("lightchecksum")).second->word;
  Bytes r;
  if (node) {
    auto pos = NodeVec(node, "Pos");
    auto quat = NodeVec(node, "rotationquat");
    std::vector<double> q = quat && quat->size() >= 4 ? std::vector<double>(quat->begin(), quat->begin() + 4)
                                                      : std::vector<double>{0, 0, 0, 1};
    if (!pos) throw Failure("a light's node without Pos");
    r = Header(key, true, &*pos, &q);
  } else {
    r = Header(key, true, nullptr, nullptr);
  }
  auto nd = [&](const char* n, double dflt) { return NodeScalar(node, n).value_or(dflt); };
  Bytes p(0x30, 0);
  const char* cols[3] = {"r", "g", "b"};
  for (int i = 0; i < 3; ++i) {
    auto c = FVal(e, cols[i]);
    PF(p, 4 * i, c ? Color(*c) : 0.0);
  }
  PF(p, 0x0C, 1.0);
  PF(p, 0x10, FVal(e, "intensity", nd("intensity", 0.0)));
  PF(p, 0x14, FVal(e, "specularintensity", nd("specularintensity", 0.0)));
  PF(p, 0x18, 1.0);
  PF(p, 0x1C, FVal(e, "attenstart", nd("attenstart", 0.0)));
  PF(p, 0x20, FVal(e, "attenend", nd("attenend", 0.0)));
  PF(p, 0x24, FVal(e, "hotspot", nd("hotspot", 0.0)));
  PF(p, 0x28, FVal(e, "field", nd("field", 0.26)));
  PF(p, 0x2C, 0.0);
  Append(r, p);
  return r;
}

// A housing (snp_bake.housing_record). The World Tour-era snapshots carry only the cone's density, radii, range and
// colours: an entry without the kind of cone, projector or smoke takes its node's (any game, as the Python); a flat
// cone (volume2d) of GH Metallica or GH Van Halen made soft-edged (wt_particles.fix_housing's rule).
// `wt`: the World Tour era's projectors too. projectorintensity and hotspotintensity are GH5's fields: before it the
// projector's colour was the whole light, 1.0 (GH5's own value for nearly every one); projectorshadow is the node's. With
// 0 and no shadow, as they were baked at first, those venues had no light from the spots on the stage and no shadow of
// the band, which WoR draws with that light. A projector without a range or a radius stays at 0: those games draw each
// one's light on the floor its cone reaches, and such a cone reaches none (GH Metallica skips it), but WoR draws it over
// the whole stage, which The Forum's strobe turned white. `floor_light`: how strong that light is on the stage's floor
// (StageLight), which is hotspotintensity; projectorintensity is the same light on the band.
Bytes HousingRecord(Fields e, const Fields* node, bool wt, double floor_light) {
  const uint32_t key = e.at(K("housingchecksum")).second->word;
  if (node) {
    for (const char* name : {"lightvolumetype", "projectortype"}) {
      auto it = node->find(K(name));
      if (!e.count(K(name)) && it != node->end()) e[K(name)] = it->second;
    }
    auto take_switch = [&](const char* to, const char* from) {
      auto it = node->find(K(from));
      if (e.count(K(to)) || it == node->end()) return;
      const uint8_t t = it->second.first;
      const uint32_t v = it->second.second->word;
      auto on = std::make_shared<qb::Value>();
      on->word = (t == 13 && v == K("true")) || (t == 1 && v) ? 1 : 0;
      e[K(to)] = {1, on};
    };
    take_switch("smoke", "smokeeffect");
    if (wt) take_switch("projectorshadow", "projectorshadow");
  }
  if (wt) {
    auto it = e.find(K("lightvolumetype"));
    if ((it == e.end() ? 0xE3E7F336u : it->second.second->word) == K("volume2d")) {
      auto soft = std::make_shared<qb::Value>();
      soft->word = K("volume2dsoftedge");
      e[K("lightvolumetype")] = {13, soft};
    }
  }
  auto field = [&](const char* n) -> const std::pair<uint8_t, std::shared_ptr<qb::Value>>* {
    auto it = e.find(K(n));
    return it == e.end() ? nullptr : &it->second;
  };
  std::optional<std::vector<double>> pos, q;
  if (auto f = field("Pos")) pos = Vec(*f);
  if (auto f = field("Quat")) q = Vec(*f);
  if (q && q->size() == 3) {
    const double w = 1.0 - ((*q)[0] * (*q)[0] + (*q)[1] * (*q)[1] + (*q)[2] * (*q)[2]);
    q->push_back(w > 0 ? std::sqrt(w) : 0.0);
  }
  Bytes r = pos ? Header(key, false, &*pos, q ? &*q : nullptr) : Header(key, false, nullptr, nullptr);
  Bytes p(0xD8 - 0x60, 0);
  auto put4 = [&](size_t at, double a, double b, double c, double d) {
    PF(p, at, a);
    PF(p, at + 4, b);
    PF(p, at + 8, c);
    PF(p, at + 12, d);
  };
  put4(0x00, 1, 1, 0, 0);
  put4(0x20, 1, 1, 0, 0);
  auto uv = [&](const char* name, size_t at, std::vector<double> dflt) {
    std::vector<double> v = dflt;
    if (auto f = field(name)) {
      auto got = Vec(*f);
      if (!got || got->size() < 2) throw Failure("a housing's uv not understood");
      v = *got;
    }
    PF(p, at, v[0]);
    PF(p, at + 4, v[1]);
  };
  uv("lightvolumepatternuvscale", 0x00, {1.0, 1.0});
  uv("lightvolumepatternuvoffset", 0x10, {0.0, 0.0});
  uv("lightprojectorpatternuvscale", 0x20, {1.0, 1.0});
  uv("lightprojectorpatternuvoffset", 0x28, {0.0, 0.0});
  if (auto f = field("lightvolumeshadowambientcolor")) {
    auto v = Vec(*f).value_or(std::vector<double>{});
    v.resize(std::max<size_t>(v.size(), 4), 0.0);
    put4(0x30, v[0], v[1], v[2], v[3]);
  }
  PF(p, 0x40, FVal(e, "volumedensity", 0.0));
  const double projector = wt && FVal(e, "range", 0.0) > 0.0 && FVal(e, "endradius", 0.0) > 0.0 ? 1.0 : 0.0;
  PF(p, 0x44, FVal(e, "hotspotintensity", projector * floor_light));
  PF(p, 0x48, FVal(e, "projectorintensity", projector));
  PF(p, 0x4C, FVal(e, "lightprojectorpatternuvrotation", 0.0));
  PF(p, 0x50, FVal(e, "startradius", 0.0));
  PF(p, 0x54, FVal(e, "endradius", 0.0));
  PF(p, 0x58, FVal(e, "range", 0.0));
  uint32_t flags = 0x20;
  if (field("flarealpha")) {
    PF(p, 0x5C, FVal(e, "flarealpha", 0.0));
    flags |= 0x08;
  }
  auto byte = [&](const char* name) -> uint8_t {
    auto v = FVal(e, name);
    if (!v) return 0;
    if (*v >= 255.0) return 255;
    return uint8_t(std::max(0, int(*v)));
  };
  p[0x60] = byte("volumecolorred");
  p[0x61] = byte("volumecolorgreen");
  p[0x62] = byte("volumecolorblue");
  p[0x63] = 255;
  p[0x64] = byte("projectorcolorred");
  p[0x65] = byte("projectorcolorgreen");
  p[0x66] = byte("projectorcolorblue");
  p[0x67] = 255;
  auto word = [&](const char* name, uint32_t dflt) {
    auto f = field(name);
    return f ? f->second->word : dflt;
  };
  PW(p, 0x68, word("lightvolumetype", 0xE3E7F336));
  PW(p, 0x6C, word("projectortype", 0x806FFF30));
  PW(p, 0x70, 0x1CA1FF20);
  const std::pair<const char*, uint32_t> bits[] = {{"shadow", 0x01}, {"projectorshadow", 0x02}, {"smoke", 0x04}};
  for (const auto& [name, bit] : bits) {
    auto v = FVal(e, name);
    if (v) flags = *v != 0 ? (flags | bit) : (flags & ~bit);
  }
  PW(p, 0x74, flags);
  Append(r, p);
  return r;
}

Fields FieldsOf(const std::vector<qb::Comp>& comps) {
  Fields d;
  for (const qb::Comp& c : comps) d[c.name] = {c.type, c.v};
  return d;
}

// --- the spotlights on the stage's floor --------------------------------------------------------------------------------

// A texture's average color, 0 to 1 a channel, from its largest level (DXT1, DXT3 or DXT5); nullopt for another format.
std::optional<std::array<double, 3>> AverageColor(const std::vector<Entry>& pak, uint32_t key) {
  const auto found = FindTexture(pak, key);
  if (!found) return std::nullopt;
  const Bytes& d = *found->first;
  const size_t at = found->second, header = W(d, at + 28), data = W(d, at + 36);
  const uint32_t format = W(d, header + 0x20) & 0x3F;  // the D3D fetch constant's
  if (format != 0x12 && format != 0x13 && format != 0x14) return std::nullopt;
  const size_t block = format == 0x12 ? 8 : 16, color = block - 8;
  auto blocks = [](size_t texels) { return (texels + 127) / 128 * 32; };  // a level is stored in tiles of 32 blocks
  const size_t level = blocks(gh::BE16(d, at + 8)) * blocks(gh::BE16(d, at + 10)) * block;
  const size_t count = std::min<size_t>(level, W(d, at + 32)) / block, step = std::max<size_t>(1, count / 4096);
  if (!count || data + count * block > d.size()) return std::nullopt;
  std::array<double, 3> sum{};
  size_t texels = 0;
  for (size_t i = 0; i < count; i += step) {
    const size_t b = data + i * block + color;
    const uint32_t c[2] = {gh::BE16(d, b), gh::BE16(d, b + 2)};
    const uint32_t index = gh::BE16(d, b + 4) | uint32_t(gh::BE16(d, b + 6)) << 16;
    const bool four = block == 16 || c[0] > c[1];
    double p[4][3];
    for (int k = 0; k < 2; ++k) {
      p[k][0] = (c[k] >> 11) / 31.0;
      p[k][1] = (c[k] >> 5 & 63) / 63.0;
      p[k][2] = (c[k] & 31) / 31.0;
    }
    for (int k = 0; k < 3; ++k) {
      p[2][k] = four ? (2 * p[0][k] + p[1][k]) / 3 : (p[0][k] + p[1][k]) / 2;
      p[3][k] = four ? (p[0][k] + 2 * p[1][k]) / 3 : 0.0;
    }
    for (int t = 0; t < 16; ++t) {
      for (int k = 0; k < 3; ++k) sum[k] += p[index >> (2 * t) & 3][k];
    }
    texels += 16;
  }
  for (double& v : sum) v /= double(texels);
  return sum;
}

// How strong a World Tour era venue's spotlights are on its stage, for WoR's hotspotintensity. Those games add a light's
// color on the floor as it is (a quad of its own); WoR draws the stage's meshes again, added, in 4 x the light's color x
// the floor's texture x its material's color. The same over a floor of a quarter's brightness, and up to 4 times as much
// over a light one: Heilm's Keep's white tiles burned. So: 1 / (4 x the floor's average brightness), never above 1 (a
// dark floor stays as it was). The stage's meshes are the objects whose node has the render method stage (or stage2),
// each weighed by its size; 1 when nothing can be measured.
double StageLight(const QbGlobals& zq, const std::string& zone, const std::vector<Entry>& pak) {
  constexpr double kGain = 4.0;
  constexpr uint32_t kNormalMapFirst = 0x4D7335F8;  // D_N_S_1SeperateChnl
  const uint32_t k_scn = gh::Key(".scn"), k_name = K("name"), k_method = K("rendermethod");
  std::set<uint32_t> stage;
  for (const char* suffix : {"_NodeArray", "_gfx_NodeArray", "_lfx_NodeArray"}) {
    const uint32_t key = gh::Key(zone + suffix);
    if (!zq.Has(key) || zq.TypeOf(key) != 0x0C) continue;
    const auto nodes = zq.Value(key);
    if (nodes->array_type != 0x0A) continue;
    for (const auto& node : nodes->elems) {
      uint32_t name = 0, method = 0;
      for (const qb::Comp& c : node->comps) {
        if (c.name == k_name) name = c.v->word;
        if (c.name == k_method) method = c.v->word;
      }
      if (method == K("stage") || method == K("stage2")) stage.insert(name);
    }
  }
  if (stage.empty()) return 1.0;
  double sum = 0.0, weight = 0.0;
  for (const Entry& e : pak) {
    if (e.kind != k_scn || e.data.size() < 0x120) continue;
    try {
      const Span d = e.data;
      const size_t at = 0x80 + ((size_t(W(d, 0x84)) + 0x7F) & ~size_t(0x7F));
      if (at + 0xA0 > d.size()) continue;
      const Span s = d.subspan(at);
      std::map<uint32_t, size_t> materials;
      for (size_t i = 0, m = 0x90; i < gh::BE16(d, 0x82); ++i, m += W(d, m + 0x94)) materials[W(d, m)] = m;
      size_t group = 0;  // an object without geometry (flag 0x20) has no group
      for (size_t i = 0; i < W(s, 0x6C); ++i) {
        const size_t object = W(s, 0x70) + 96 * i;
        if (W(s, object + 8) & 0x20) continue;
        const size_t g = W(s, 0x74) + 0x60 * group++;
        if (!stage.count(W(s, object + 4))) continue;
        for (size_t j = W(s, g + 0x48), end = j + W(s, g + 0x4C); j < end; ++j) {
          const size_t mesh = W(s, 0x80) + 0x90 * j;
          const auto it = materials.find(W(s, mesh + 0x50));
          if (it == materials.end()) continue;
          const size_t m = it->second;
          // Its first texture (m_sampPass0Diffuse), the second where the first is the normal map.
          const size_t slot = W(d, m + 0x70) == kNormalMapFirst ? 1 : 0;
          if (W(d, m + 0x88) <= slot) continue;
          const auto texture = AverageColor(pak, W(d, m + W(d, m + 0x8C) + 4 * slot));
          if (!texture) continue;
          // Its color (m_psPass0MaterialColor): the first parameter, after the shine's and the bumps', a number each.
          size_t color = m + W(d, m + 0x84), left = W(d, m + 0x80);
          while (left && !W(d, color + 4) && !W(d, color + 8) && !W(d, color + 12)) color += 16, --left;
          double level = 0.0;
          for (size_t c = 0; c < 3; ++c) {
            level = std::max(level, (*texture)[c] * (left ? std::bit_cast<float>(W(d, color + 4 * c)) : 1.0f));
          }
          const double radius = std::bit_cast<float>(W(s, mesh + 12));
          if (!(level >= 0.0 && level <= 8.0 && radius > 0.0 && radius < 1000.0)) continue;
          sum += level * radius * radius;
          weight += radius * radius;
        }
      }
    } catch (const Failure&) {
      return 1.0;  // a scene of another kind
    }
  }
  return weight > 0.0 && sum > 0.0 ? std::min(1.0, weight / (kGain * sum)) : 1.0;
}

// The zone's .snp from its QB snapshots and light nodes, or nullopt when it has no snapshots.
std::optional<Bytes> BakeSnp(const QbGlobals& zq, const std::string& zone, bool wt, double floor_light) {
  const uint32_t k_snaps = gh::Key(zone + "_snapshots");
  if (!zq.Has(k_snaps) || zq.TypeOf(k_snaps) != 0x0A) return std::nullopt;
  const uint32_t k_names = gh::Key(zone + "_snapshot_names");
  if (!zq.Has(k_names)) return std::nullopt;
  // Every struct global of the zone's files (a snapshot entry's unnamed $ components name them).
  std::unordered_map<uint32_t, std::shared_ptr<qb::Value>> structs;
  for (uint32_t k : zq.order()) {
    if (zq.TypeOf(k) == 0x0A) structs[k] = zq.Value(k);
  }
  std::function<Fields(const std::vector<qb::Comp>&, int)> flat = [&](const std::vector<qb::Comp>& comps, int depth) {
    Fields d;
    for (const qb::Comp& c : comps) {
      if (c.name == 0 && c.type == 0x1A && depth < 8) {
        auto it = structs.find(c.v->word);
        if (it != structs.end()) {
          for (auto& [kk, vv] : flat(it->second->comps, depth + 1)) d.emplace(kk, vv);
        }
      }
    }
    for (const qb::Comp& c : comps) {
      if (!(c.name == 0 && c.type == 0x1A)) d[c.name] = {c.type, c.v};
    }
    return d;
  };
  std::unordered_map<uint32_t, std::vector<Fields>> byname;
  const auto snapshots = zq.Value(k_snaps);
  for (const qb::Comp& c : snapshots->comps) {
    std::vector<Fields> list;
    for (const auto& st : c.v->elems) list.push_back(flat(st->comps, 0));
    byname[c.name] = std::move(list);
  }
  // The light nodes by name, from the zone's node arrays in their files' order (a later one wins).
  const std::set<uint32_t> arrays = {gh::Key(zone + "_NodeArray"), gh::Key(zone + "_gfx_NodeArray"),
                                     gh::Key(zone + "_lfx_NodeArray")};
  std::unordered_map<uint32_t, Fields> nodes;
  const uint32_t k_name = K("name");
  for (uint32_t k : zq.order()) {
    if (!arrays.count(k) || zq.TypeOf(k) != 0x0C) continue;
    auto arr = zq.Value(k);
    if (arr->array_type != 0x0A) continue;
    for (const auto& st : arr->elems) {
      Fields d = FieldsOf(st->comps);
      auto it = d.find(k_name);
      if (it != d.end()) nodes[it->second.second->word] = std::move(d);
    }
  }
  std::vector<std::string> order;
  auto names_value = zq.Value(k_names);
  for (const auto& el : names_value->elems) order.emplace_back(el->str.begin(), el->str.end());
  std::vector<std::pair<std::string, std::vector<Bytes>>> snaps;
  const uint32_t k_light = K("lightchecksum"), k_housing = K("housingchecksum");
  for (const std::string& nm : order) {
    std::vector<Bytes> recs;
    auto it = byname.find(gh::Key(nm));
    if (it != byname.end()) {
      for (const Fields& e : it->second) {
        if (e.count(k_light)) {
          auto n = nodes.find(e.at(k_light).second->word);
          recs.push_back(LightRecord(e, n == nodes.end() ? nullptr : &n->second));
        } else if (e.count(k_housing)) {
          auto n = nodes.find(e.at(k_housing).second->word);
          recs.push_back(HousingRecord(e, n == nodes.end() ? nullptr : &n->second, wt, floor_light));
        }
      }
    }
    snaps.emplace_back(nm, std::move(recs));
  }
  const size_t n = snaps.size();
  const size_t base = (0x14 + 4 * (n + 1) + 15) & ~size_t(15);
  Bytes body;
  std::vector<uint32_t> offs;
  auto pad16 = [](Bytes& b) { b.resize((b.size() + 15) & ~size_t(15), 0); };
  for (auto& [nm, recs] : snaps) {
    offs.push_back(uint32_t((body.size() + 15) & ~size_t(15)));
    Bytes s;
    gh::AppendBE32(s, 0x3F830E42);
    gh::AppendBE32(s, gh::Key(nm));
    gh::AppendBE32(s, uint32_t(recs.size()));
    gh::AppendBE32(s, 0);
    size_t at = 0;
    for (const Bytes& r : recs) {
      at = (at + 15) & ~size_t(15);
      gh::AppendBE32(s, uint32_t(at));
      at += r.size();
    }
    pad16(s);
    for (const Bytes& r : recs) {
      pad16(s);
      Append(s, r);
    }
    pad16(body);
    Append(body, s);
  }
  if (body.size() % 16 == 0) body.resize(body.size() + 8, 0);
  offs.push_back(uint32_t(body.size()));
  Bytes out(base, 0);
  PW(out, 0, 0xFE17E481);
  PW(out, 4, uint32_t(n));
  for (size_t i = 0; i < offs.size(); ++i) PW(out, 0x14 + 4 * i, offs[i]);
  Append(out, body);
  Bytes sec(0x300, 0);
  PW(sec, 0, 0x300);
  PW(sec, 8, 0xEFDC8FD7);
  Append(out, sec);
  out.resize(out.size() + 8, 0);
  uint32_t at = 0;
  for (auto& [nm, recs] : snaps) {
    gh::AppendBE32(out, at);
    at += uint32_t(nm.size() + 1);
  }
  for (auto& [nm, recs] : snaps) {
    out.insert(out.end(), nm.begin(), nm.end());
    out.push_back(0);
  }
  return out;
}

// --- the encores' sounds (encore_bank.py) -----------------------------------------------------------------------------

uint32_t LE32(Span b, size_t at) {
  if (at + 4 > b.size()) throw Failure("a read past a bank's header");
  return uint32_t(b[at]) | uint32_t(b[at + 1]) << 8 | uint32_t(b[at + 2]) << 16 | uint32_t(b[at + 3]) << 24;
}
void AppendLE32(Bytes& b, uint32_t v) {
  for (int i = 0; i < 4; ++i) b.push_back(uint8_t(v >> (8 * i)));
}

// The venues' "<zone>_encore" streams of the game's bank `path` (FSB4, not encrypted: GH5's and Band Hero's
// sixchannelfiles, GH Metallica's streamall) as a bank of their own and its index; the names of the streams it holds
// (lower case), none when the game has none of them. `renamed`: a stream (lower case) written under another name (a
// renamed zone's: its index key and its sample's name, convert_ghsh.rename_encore_stream).
std::vector<std::string> WriteEncoreBank(const SourceFiles& files, const std::string& path, const std::string& game_id,
                                         const std::vector<std::string>& zones, const std::filesystem::path& out_dir,
                                         uint64_t& bytes, const std::map<std::string, std::string>& renamed = {}) {
  auto head = files.ReadRange(path, 0, 48);
  if (!head || head->size() < 48 || std::memcmp(head->data(), "FSB4", 4) != 0) return {};
  const uint32_t n = LE32(*head, 4), shdr = LE32(*head, 8);
  auto sh = files.ReadRange(path, 48, shdr);
  if (!sh || sh->size() < shdr) return {};
  struct Sample {
    std::string name;
    Bytes header;
    uint64_t at;
    uint32_t size;
  };
  std::vector<Sample> samples;
  size_t at = 0;
  uint64_t data_at = 48 + uint64_t(shdr);
  for (uint32_t i = 0; i < n; ++i) {
    if (at + 40 > sh->size()) throw Failure("the encores' bank's headers not understood");
    const uint16_t size = uint16_t((*sh)[at] | (*sh)[at + 1] << 8);
    if (size < 40 || at + size > sh->size()) throw Failure("the encores' bank's headers not understood");
    std::string name;
    for (size_t k = at + 2; k < at + 32 && (*sh)[k]; ++k) name += char((*sh)[k]);
    const uint32_t comp = LE32(*sh, at + 36);
    samples.push_back({name, Bytes(sh->begin() + at, sh->begin() + at + size), data_at, comp});
    at += size;
    data_at += comp;
  }
  auto stream_key = [](const std::string& name) { return gh::Key(name.substr(0, name.find('.'))); };
  std::set<uint32_t> want;
  for (const std::string& z : zones) want.insert(gh::Key(Lower(z) + "_encore"));
  std::vector<const Sample*> chosen;
  for (const Sample& s : samples) {
    if (want.count(stream_key(s.name))) chosen.push_back(&s);
  }
  if (chosen.empty()) return {};
  // A renamed stream: its sample's name (the header's 30 bytes from +2, zeros after it) and so its key.
  std::vector<std::string> out_names;
  std::vector<uint32_t> out_keys;
  Bytes headers;
  for (const Sample* s : chosen) {
    const std::string stem = Lower(s->name.substr(0, s->name.find('.')));
    auto r = renamed.find(stem);
    Bytes h = s->header;
    std::string name = s->name;
    out_keys.push_back(r != renamed.end() ? gh::Key(r->second) : stream_key(s->name));
    if (r != renamed.end() && Lower(s->name) == stem + ".xma") {
      name = r->second + ".xma";
      if (name.size() >= 30) throw Failure("a renamed encore's name too long");
      std::fill(h.begin() + 2, h.begin() + 32, uint8_t(0));
      std::copy(name.begin(), name.end(), h.begin() + 2);
    }
    out_names.push_back(name);
    Append(headers, h);
  }
  size_t padded = headers.size();
  while ((48 + padded) % 32) ++padded;
  uint32_t datasize = 0;
  for (const Sample* s : chosen) datasize += s->size;
  Bytes fsb(head->begin(), head->begin() + 4);
  AppendLE32(fsb, uint32_t(chosen.size()));
  AppendLE32(fsb, uint32_t(padded));
  AppendLE32(fsb, datasize);
  AppendLE32(fsb, LE32(*head, 16));
  AppendLE32(fsb, LE32(*head, 20));
  fsb.insert(fsb.end(), head->begin() + 24, head->begin() + 48);
  Append(fsb, headers);
  fsb.resize(fsb.size() + (padded - headers.size()), 0);
  for (const Sample* s : chosen) {
    auto data = files.ReadRange(path, s->at, s->size);
    if (!data || data->size() != s->size) throw Failure("an encore's sound not read");
    Append(fsb, *data);
  }
  std::vector<std::pair<uint32_t, uint32_t>> entries;
  for (size_t i = 0; i < chosen.size(); ++i) entries.push_back({out_keys[i], uint32_t(i)});
  std::sort(entries.begin(), entries.end());
  Bytes dat;
  gh::AppendBE32(dat, uint32_t(chosen.size()));
  gh::AppendBE32(dat, uint32_t(fsb.size()));
  for (auto& [k, i] : entries) {
    gh::AppendBE32(dat, k);
    gh::AppendBE32(dat, i);
    for (int z = 0; z < 3; ++z) gh::AppendBE32(dat, 0);
  }
  const std::filesystem::path dir = out_dir / "files" / "data" / "streams";
  std::filesystem::create_directories(dir);
  for (auto& [name, data] : {std::pair<std::string, const Bytes*>{".fsb.xen", &fsb}, {".dat.xen", &dat}}) {
    std::ofstream f(dir / ("imported_encores_" + game_id + name), std::ios::binary);
    f.write(reinterpret_cast<const char*>(data->data()), std::streamsize(data->size()));
    if (!f) throw Failure("the encores' bank not written");
    bytes += data->size();
  }
  std::vector<std::string> names;
  for (size_t i = 0; i < chosen.size(); ++i) {
    auto r = renamed.find(Lower(chosen[i]->name.substr(0, chosen[i]->name.find('.'))));
    names.push_back(r != renamed.end() ? r->second : Lower(out_names[i].substr(0, out_names[i].find('.'))));
  }
  return names;
}

// --- the World Tour-era steps on QB values (wt_cameras.py, wt_particles.py, ghm_fixes.py, rename_zone.py) -------------

using ValuePtr = std::shared_ptr<qb::Value>;

// A component's value as the Python reads it into an int: not a string, vector, struct, array or a reference's struct.
bool IsWord(uint8_t type, const qb::Value& v) {
  return type != 0x03 && type != 0x05 && type != 0x06 && type != 0x0A && type != 0x0C && !v.ref;
}
const qb::Comp* FirstComp(const std::vector<qb::Comp>& comps, uint32_t name) {
  for (const qb::Comp& c : comps) {
    if (c.name == name) return &c;
  }
  return nullptr;
}
// The last component of that name (the Python's {name: ...} dictionaries).
const qb::Comp* LastComp(const std::vector<qb::Comp>& comps, uint32_t name) {
  const qb::Comp* out = nullptr;
  for (const qb::Comp& c : comps) {
    if (c.name == name) out = &c;
  }
  return out;
}
bool WordIs(const qb::Comp* c, uint32_t w) { return c && c->v && IsWord(c->type, *c->v) && c->v->word == w; }
ValuePtr WordValue(uint32_t w) {
  auto v = std::make_shared<qb::Value>();
  v->word = w;
  return v;
}
ValuePtr StructValue(std::vector<qb::Comp> comps) {
  auto v = std::make_shared<qb::Value>();
  v->comps = std::move(comps);
  return v;
}
// Two values the same (the Python's ==: the same kind, the same contents).
bool SameValue(uint8_t ta, const ValuePtr& a, uint8_t tb, const ValuePtr& b) {
  if (!a || !b) return !a && !b;
  if (IsWord(ta, *a) != IsWord(tb, *b)) return false;
  if (IsWord(ta, *a)) return a->word == b->word;
  if (a->ref != b->ref || a->str != b->str || a->words != b->words || a->comps.size() != b->comps.size() ||
      a->array_type != b->array_type || a->array_f3 != b->array_f3 || a->extra != b->extra ||
      a->elems.size() != b->elems.size()) {
    return false;
  }
  for (size_t i = 0; i < a->comps.size(); ++i) {
    const qb::Comp& x = a->comps[i];
    const qb::Comp& y = b->comps[i];
    if (x.type != y.type || x.name != y.name || !SameValue(x.type, x.v, y.type, y.v)) return false;
  }
  for (size_t i = 0; i < a->elems.size(); ++i) {
    if (!SameValue(a->array_type, a->elems[i], b->array_type, b->elems[i])) return false;
  }
  return true;
}


// Each value of a QB file through `fn` (a script as it is); the file written again when `fn` counted a change.
template <typename Fn>
bool RewriteValues(Bytes& d, uint32_t file_key, Fn fn) {
  std::vector<OutItem> items = ReadQbItems(d, file_key);
  int count = 0;
  for (OutItem& it : items) {
    if (it.type != 0x07) it.value = fn(it.type, it.value, count);
  }
  if (!count) return false;
  d = QbFile(file_key, items);
  return true;
}

const uint32_t kKeyName = gh::Key("name"), kKeyClass = gh::Key("class"), kKeyQuickmaterial = gh::Key("quickmaterial"),
               kKeyLightgroup = gh::Key("lightgroup"), kKeyNone = gh::Key("none"),
               kKeyBlendmode = gh::Key("blendmode"), kKeyDiffusetexture = gh::Key("diffusetexture"),
               kKeyScr = gh::Key("scr"), kKeyParams = gh::Key("params");

// GH Van Halen's Solo_Guitar_Neck camera placed as WoR's (wt_cameras.fix_cameras): its pos, quat and fov written in
// place (the file's layout stays) where a camera array's entry is that shot, locked to the guitarist's
// Bone_Guitar_Body. Whether it changed.
bool FixCameras(Bytes& d, uint32_t file_key) {
  const Bytes in = d;
  auto w = [&](size_t a) -> std::optional<uint32_t> {
    if (a + 4 > in.size()) return std::nullopt;
    return gh::BE32(in, a);
  };
  struct C {
    uint8_t type;
    uint32_t name, word;
    size_t at;
  };
  // A struct's components at s, or nullopt.
  auto comps = [&](size_t s) -> std::optional<std::vector<C>> {
    if (w(s) != 0x100u) return std::nullopt;
    std::vector<C> out;
    uint32_t c = *w(s + 4);
    for (int guard = 0; c; ++guard) {
      if (guard > 100000 || size_t(c) + 16 > in.size() || in[c] != 0 || in[c + 1] != 1) return std::nullopt;
      out.push_back({in[c + 2], *w(c + 4), *w(c + 8), c});
      c = *w(c + 12);
    }
    return out;
  };
  auto by = [](const std::vector<C>& cs, uint32_t name) -> const C* {
    const C* out = nullptr;
    for (const C& c : cs) {
      if (c.name == name) out = &c;
    }
    return out;
  };
  static const uint32_t k_lockto = gh::Key("lockto"), k_bone = gh::Key("locktobone"), k_pos = gh::Key("pos"),
                        k_quat = gh::Key("quat"), k_fov = gh::Key("fov"), k_guitarist = gh::Key("guitarist"),
                        k_body = gh::Key("bone_guitar_body"), k_neck = gh::Key("solo_guitar_neck");
  const uint32_t pos[3] = {0x3F62EDDD, 0x3DFCCD11, 0x3CD06DD7};
  const uint32_t quat[3] = {0xBE969707, 0xBF1E47CB, 0x3EE214CE};
  const uint32_t fov = 0x42280000;
  bool changed = false;
  size_t at = 0x1C;
  while (at + 20 <= in.size()) {
    const uint32_t w0 = *w(at);
    if ((w0 & 0xFFFF00FF) != 0x00200000 || *w(at + 8) != file_key) {
      at += 4;
      continue;
    }
    const uint32_t word = *w(at + 12);
    at += 20;
    if (((w0 >> 8) & 0xFF) != 0x0C) continue;
    std::vector<size_t> structs;
    if (size_t(word) + 12 <= in.size() && in[word] == 0 && in[word + 1] == 1 && in[word + 2] == 0x0A) {
      const uint32_t n = *w(word + 4), first = *w(word + 8);
      if (n == 1) structs.push_back(first);
      for (uint32_t j = 0; n > 1 && j < n; ++j) {
        auto s = w(first + 4 * size_t(j));
        if (!s) break;
        structs.push_back(*s);
      }
    }
    for (size_t s : structs) {
      auto cs = comps(s);
      if (!cs || cs->empty()) continue;
      const C* name = by(*cs, kKeyName);
      const C* params = by(*cs, kKeyParams);
      if (!name || name->word != k_neck || !params || params->type != 0x0A) continue;
      auto ps = comps(params->word);
      if (!ps) continue;
      const C* lockto = by(*ps, k_lockto);
      const C* bone = by(*ps, k_bone);
      if (!lockto || lockto->word != k_guitarist || !bone || bone->word != k_body) continue;
      const C* p = by(*ps, k_pos);
      const C* q = by(*ps, k_quat);
      const C* f = by(*ps, k_fov);
      if (!p || !q || !f || p->type != 0x06 || q->type != 0x06 || f->type != 0x02) continue;
      if (size_t(p->word) + 16 > d.size() || size_t(q->word) + 16 > d.size()) continue;
      for (int i = 0; i < 3; ++i) {
        changed |= gh::BE32(d, p->word + 4 + 4 * i) != pos[i];
        PW(d, p->word + 4 + 4 * i, pos[i]);
        changed |= gh::BE32(d, q->word + 4 + 4 * i) != quat[i];
        PW(d, q->word + 4 + 4 * i, quat[i]);
      }
      changed |= gh::BE32(d, f->at + 8) != fov;
      PW(d, f->at + 8, fov);
    }
  }
  return changed;
}

// A quickmaterial lit ("lighting" in it) without a lightgroup given lightgroup=none (wt_particles.fix_material: WoR
// reads a missing one as every light group); nullptr when unchanged.
ValuePtr FixMaterial(const qb::Comp& q) {
  if (q.type != 0x0A || !q.v) return nullptr;
  static const uint32_t k_lighting = gh::Key("lighting");
  bool lit = false;
  for (const qb::Comp& c : q.v->comps) lit |= c.type == 0x0D && c.name == 0 && c.v->word == k_lighting;
  if (!lit || FirstComp(q.v->comps, kKeyLightgroup)) return nullptr;
  std::vector<qb::Comp> comps = q.v->comps;
  comps.push_back({0x0D, kKeyLightgroup, WordValue(kKeyNone)});
  return StructValue(std::move(comps));
}

// A particle node's smoke: its quickmaterial blended with one of the smoke textures (wt_particles._is_smoke).
bool IsSmoke(const std::vector<qb::Comp>& fields) {
  static const std::set<uint32_t> textures = {gh::Key("TA_smoke01"), gh::Key("TA_smoke_02"),
                                              gh::Key("PH_Smoke_SinglePuff_Blend_02")};
  static const uint32_t k_blend = gh::Key("blend");
  const qb::Comp* q = FirstComp(fields, kKeyQuickmaterial);
  if (!q || q->type != 0x0A) return false;
  const qb::Comp* tex = FirstComp(q->v->comps, kKeyDiffusetexture);
  const qb::Comp* blend = FirstComp(q->v->comps, kKeyBlendmode);
  return tex && IsWord(tex->type, *tex->v) && textures.count(tex->v->word) && WordIs(blend, k_blend);
}

// World Tour's burn in WoR's terms (wt_particles.wt_burn_per_vertex; read from both engines' code): both draw a burning
// particle premultiplied (One, InvSrcAlpha) with the _burn1 shader; World Tour's gives alpha x (1 - burnvalue), WoR's
// alpha x (1 - burnvalue x z), z per vertex from the particle's `burnpervertex` keys, zero-filled when it names none.
// World Tour never names them, so each of its burns was a plain alpha blend that covered what was behind it. A particle
// with burn and no burnpervertex gets WoR's usual [1.0, 1.0, 1.0, 1.0] at the end of its fields. nullopt when
// unchanged.
std::optional<std::vector<qb::Comp>> BurnPerVertex(const std::vector<qb::Comp>& fields) {
  static const uint32_t k_bpv = gh::Key("burnpervertex"), k_burn = gh::Key("burn");
  if (FirstComp(fields, k_bpv)) return std::nullopt;
  const qb::Comp* q = FirstComp(fields, kKeyQuickmaterial);
  if (!q || q->type != 0x0A || !q->v) return std::nullopt;
  bool burn = false;
  for (const qb::Comp& c : q->v->comps) burn |= c.type == 0x0D && c.name == 0 && c.v && c.v->word == k_burn;
  if (!burn) return std::nullopt;
  auto arr = std::make_shared<qb::Value>();
  arr->array_type = 0x02;
  for (int i = 0; i < 4; ++i) arr->elems.push_back(WordValue(0x3F800000));  // 1.0
  std::vector<qb::Comp> out = fields;
  out.push_back({0x0C, k_bpv, arr});
  return out;
}

// A light housing's node that names a pattern for its beam or its projector and not the pattern's scale: 1, 1, where
// World Tour's era starts it from. WoR starts from 0 and reads one texel of the pattern, a corner's, so the beam was as
// good as black; only a light in the snapshots gets a scale from them (The Forum's three turning ones, which its encore
// makes, are in none). True when it added one.
bool PatternScale(std::vector<qb::Comp>& fields) {
  static const std::pair<uint32_t, uint32_t> patterns[] = {
      {gh::Key("volume2dpatterntexture"), gh::Key("lightvolumepatternuvscale")},
      {gh::Key("projectorpatterntexture"), gh::Key("lightprojectorpatternuvscale")}};
  bool added = false;
  for (const auto& [texture, scale] : patterns) {
    const qb::Comp* c = LastComp(fields, texture);
    if (!c || !IsWord(c->type, *c->v) || c->v->word == kKeyNone || LastComp(fields, scale)) continue;
    auto one = std::make_shared<qb::Value>();
    one->words = {0x00010000, 0x3F800000, 0x3F800000};  // a pair: its header, 1.0, 1.0
    fields.push_back({0x05, scale, one});
    added = true;
  }
  return added;
}

// One node of a World Tour-era zone's node array (wt_particles.fix_node): a light housing's flat cone made soft-edged
// and its patterns' scale; a particle's material lit by none, GH Metallica's smoke burning half as much, the smoke's
// alpha halved. nullopt when unchanged (a smoke's burn value and colour count as changed, as the Python's).
std::optional<std::vector<qb::Comp>> FixNode(const std::vector<qb::Comp>& fields, bool halve_burn,
                                             bool burn_per_vertex) {
  static const uint32_t k_gameobject = gh::Key("gameobject"), k_particleobject = gh::Key("particleobject"),
                        k_type = gh::Key("type"), k_volumetype = gh::Key("lightvolumetype"),
                        k_volume2d = gh::Key("volume2d"), k_softedge = gh::Key("volume2dsoftedge"),
                        k_burnvalue = gh::Key("burnvalue"), k_color = gh::Key("color");
  static const std::set<uint32_t> housings = {gh::Key("GO_LightHousing01"), gh::Key("GO_LightHousing02"),
                                              gh::Key("GO_LightHousing02_Small01"),
                                              gh::Key("GO_LightHousing02_SmallFlare01")};
  const qb::Comp* cls = LastComp(fields, kKeyClass);
  std::vector<qb::Comp> out;
  bool changed = false;
  if (WordIs(cls, k_gameobject)) {
    const qb::Comp* type = LastComp(fields, k_type);
    if (!type || !IsWord(type->type, *type->v) || !housings.count(type->v->word)) return std::nullopt;
    for (const qb::Comp& c : fields) {
      qb::Comp o = c;
      if (c.name == k_volumetype && WordIs(&c, k_volume2d)) {
        o.v = WordValue(k_softedge);
        changed = true;
      }
      out.push_back(std::move(o));
    }
    if (PatternScale(out)) changed = true;
    if (!changed) return std::nullopt;
    return out;
  }
  if (!WordIs(cls, k_particleobject)) return std::nullopt;
  const bool smoke = IsSmoke(fields);
  for (const qb::Comp& c : fields) {
    qb::Comp o = c;
    if (c.name == kKeyQuickmaterial) {
      if (ValuePtr q = FixMaterial(o)) {
        o.v = q;
        changed = true;
      }
      if (halve_burn && smoke && o.type == 0x0A) {
        auto nv = std::make_shared<qb::Value>(*o.v);
        for (qb::Comp& cc : nv->comps) {
          if (cc.name != k_burnvalue || cc.type != 0x02) continue;
          float f;
          const uint32_t bits = cc.v->word;
          std::memcpy(&f, &bits, 4);
          const float g = float(double(f) * 0.5);
          uint32_t gb;
          std::memcpy(&gb, &g, 4);
          cc.v = WordValue(gb);
          changed = true;
        }
        o.v = nv;
      }
    }
    if (c.name == k_color && c.type == 0x01 && smoke) {
      const uint32_t cw = c.v->word;
      const int a = std::max(1, std::min(255, int(std::nearbyint(double(cw & 0xFF) * 0.5))));
      o.v = WordValue((cw & 0xFFFFFF00u) | uint32_t(a));
      changed = true;
    }
    out.push_back(std::move(o));
  }
  if (burn_per_vertex) {  // World Tour's engine's burn (BurnPerVertex)
    if (auto b = BurnPerVertex(out)) {
      out = std::move(*b);
      changed = true;
    }
  }
  if (!changed) return std::nullopt;
  return out;
}

ValuePtr FixNqbWalk(uint8_t type, const ValuePtr& v, bool halve_burn, bool burn_per_vertex, int& count) {
  if (type == 0x0A) {
    auto fixed = FixNode(v->comps, halve_burn, burn_per_vertex);
    if (fixed) ++count;
    const std::vector<qb::Comp>& fields = fixed ? *fixed : v->comps;
    auto out = std::make_shared<qb::Value>(*v);
    out->comps.clear();
    for (const qb::Comp& c : fields) out->comps.push_back({c.type, c.name, FixNqbWalk(c.type, c.v, halve_burn, burn_per_vertex, count)});
    return out;
  }
  if (type == 0x0C) {
    auto out = std::make_shared<qb::Value>(*v);
    for (auto& e : out->elems) e = FixNqbWalk(v->array_type, e, halve_burn, burn_per_vertex, count);
    return out;
  }
  return v;
}

// The light group None a real group, imported_none (ghm_fixes: in GH Metallica and GH Van Halen it lights only its own
// group's geometry, in WoR everything). A quickmaterial's lightgroup none: GH Metallica's only when it burns, GH Van
// Halen's always (ghm_fixes._material_group).
ValuePtr MaterialGroup(const qb::Comp& q, bool ghm, int& count) {
  static const uint32_t k_burn = gh::Key("burn"), k_imported_none = gh::Key("imported_none");
  if (q.type != 0x0A || !q.v) return q.v;
  if (ghm) {
    bool burns = false;
    for (const qb::Comp& c : q.v->comps) burns |= c.type == 0x0D && c.name == 0 && c.v->word == k_burn;
    if (!burns) return q.v;
  }
  auto out = std::make_shared<qb::Value>(*q.v);
  for (qb::Comp& c : out->comps) {
    if (c.type == 0x0D && c.name == kKeyLightgroup && c.v->word == kKeyNone) {
      c.v = WordValue(k_imported_none);
      ++count;
    }
  }
  return out;
}

ValuePtr NoneGroupWalk(uint8_t type, const ValuePtr& v, bool ghm, bool missing_group, int& count) {
  static const uint32_t k_imported_none = gh::Key("imported_none"), k_particleobject = gh::Key("particleobject"),
                        k_levellight = gh::Key("LevelLight");
  static const std::set<uint32_t> classes = {gh::Key("levelgeometry"), gh::Key("LevelObject"), gh::Key("LevelLight")};
  static const std::set<uint32_t> fields = {kKeyLightgroup, gh::Key("LightGroup2"), gh::Key("LightGroup3"),
                                            gh::Key("LightGroup4")};
  if (type == 0x0A) {
    const qb::Comp* cls = FirstComp(v->comps, kKeyClass);
    const bool word_cls = cls && IsWord(cls->type, *cls->v);
    auto out = std::make_shared<qb::Value>(*v);
    if (word_cls && classes.count(cls->v->word)) {
      for (qb::Comp& c : out->comps) {
        if (c.type == 0x0D && fields.count(c.name) && c.v->word == kKeyNone) {
          c.v = WordValue(k_imported_none);
          ++count;
        }
      }
      // World Tour's objects without a lightgroup are of the group None there; in WoR a missing one gets no light
      // (Times Square's falling ball black, its 8 light constants at 0; ghm_fixes._none_group): they join
      // imported_none. GH Metallica's and GH Van Halen's too, the same engine (section 17).
      if (missing_group && cls->v->word != k_levellight && !FirstComp(out->comps, kKeyLightgroup)) {
        out->comps.push_back({0x0D, kKeyLightgroup, WordValue(k_imported_none)});
        ++count;
      }
      return out;
    }
    if (word_cls && cls->v->word == k_particleobject) {
      for (qb::Comp& c : out->comps) {
        if (c.name == kKeyQuickmaterial) c.v = MaterialGroup(c, ghm, count);
      }
      return out;
    }
    for (qb::Comp& c : out->comps) c.v = NoneGroupWalk(c.type, c.v, ghm, missing_group, count);
    return out;
  }
  if (type == 0x0C) {
    auto out = std::make_shared<qb::Value>(*v);
    for (auto& e : out->elems) e = NoneGroupWalk(v->array_type, e, ghm, missing_group, count);
    return out;
  }
  return v;
}

// --- a particle definition copied into the zone (zone_extras.extras' fixes, in kFix* order) ---------------------------

// A struct with every component named quickmaterial given `q`.
ValuePtr WithQuickmaterial(const ValuePtr& v, const ValuePtr& q) {
  auto out = std::make_shared<qb::Value>(*v);
  for (qb::Comp& c : out->comps) {
    if (c.name == kKeyQuickmaterial) c.v = q;
  }
  return out;
}
// The first quickmaterial that is a struct (ghm_fixes._quickmaterial).
const qb::Comp* QuickMaterial(const ValuePtr& v) {
  if (!v) return nullptr;
  for (const qb::Comp& c : v->comps) {
    if (c.name == kKeyQuickmaterial && c.type == 0x0A) return &c;
  }
  return nullptr;
}

// wt_particles.fix_definition: each quickmaterial lit without a lightgroup given none.
ValuePtr FixDefinition(const ValuePtr& v) {
  auto out = std::make_shared<qb::Value>(*v);
  for (qb::Comp& c : out->comps) {
    if (c.name != kKeyQuickmaterial) continue;
    if (ValuePtr q = FixMaterial(c)) c.v = q;
  }
  return out;
}
// ghm_fixes.definition_group.
ValuePtr DefinitionGroup(const ValuePtr& v, bool ghm) {
  int count = 0;
  auto out = std::make_shared<qb::Value>(*v);
  for (qb::Comp& c : out->comps) {
    if (c.name == kKeyQuickmaterial) c.v = MaterialGroup(c, ghm, count);
  }
  return out;
}
// ghm_fixes._with: the components named `key` replaced by `comp` (appended when none; removed when comp is null).
std::vector<qb::Comp> WithComp(const std::vector<qb::Comp>& fields, uint32_t key, const qb::Comp* comp) {
  std::vector<qb::Comp> out;
  bool done = false;
  for (const qb::Comp& f : fields) {
    if (f.name == key) {
      done = true;
      if (comp) out.push_back(*comp);
    } else {
      out.push_back(f);
    }
  }
  if (!done && comp) out.push_back(*comp);
  return out;
}
// ghm_fixes.wor_look: WoR's namesake's colour, sizerange and burnvalue when both are additive with the same texture.
// `wor` WoR's value when it is a struct, else null.
ValuePtr WorLook(const ValuePtr& v, const ValuePtr& wor) {
  static const uint32_t k_add = gh::Key("add"), k_color = gh::Key("color"), k_sizerange = gh::Key("sizerange"),
                        k_burnvalue = gh::Key("burnvalue");
  if (!wor) return v;
  const qb::Comp* q = QuickMaterial(v);
  const qb::Comp* wq = QuickMaterial(wor);
  if (!q || !wq) return v;
  if (!WordIs(FirstComp(q->v->comps, kKeyBlendmode), k_add) || !WordIs(FirstComp(wq->v->comps, kKeyBlendmode), k_add)) {
    return v;
  }
  const qb::Comp* t = FirstComp(q->v->comps, kKeyDiffusetexture);
  const qb::Comp* wt = FirstComp(wq->v->comps, kKeyDiffusetexture);
  if (!t != !wt || (t && !SameValue(t->type, t->v, wt->type, wt->v))) return v;
  std::vector<qb::Comp> fields = v->comps;
  for (uint32_t key : {k_color, k_sizerange}) {
    if (const qb::Comp* c = LastComp(wor->comps, key)) fields = WithComp(fields, key, c);
  }
  const ValuePtr q2 = StructValue(WithComp(q->v->comps, k_burnvalue, LastComp(wq->v->comps, k_burnvalue)));
  for (qb::Comp& c : fields) {
    if (c.name == kKeyQuickmaterial) c.v = q2;
  }
  return StructValue(std::move(fields));
}
// ghm_fixes.near_fade: WoR's namesake's fadeoutnearplane / fadeoutdistance (`wor_given`: it has one; `wor` its value
// when a struct), or, without a namesake, 2 / 1 for an additive definition of 5 m or more.
ValuePtr NearFade(const ValuePtr& v, bool wor_given, const ValuePtr& wor) {
  static const uint32_t k_near = gh::Key("fadeoutnearplane"), k_dist = gh::Key("fadeoutdistance"),
                        k_add = gh::Key("add"), k_sizerange = gh::Key("sizerange");
  const qb::Comp* q = QuickMaterial(v);
  if (!q) return v;
  for (const qb::Comp& c : q->v->comps) {
    if (c.name == k_near || c.name == k_dist) return v;
  }
  std::vector<qb::Comp> fade;
  if (wor_given) {
    const qb::Comp* wq = QuickMaterial(wor);
    if (wq) {
      for (const qb::Comp& c : wq->v->comps) {
        if (c.name == k_near || c.name == k_dist) fade.push_back(c);
      }
    }
    if (fade.size() != 2) return v;
  } else {
    bool additive = false;
    for (const qb::Comp& c : q->v->comps) additive |= c.type == 0x0D && c.name == kKeyBlendmode && c.v->word == k_add;
    double size = 0.0;
    for (const qb::Comp& c : v->comps) {
      if (c.name != k_sizerange || c.type != 0x0C || c.v->array_type != 5) continue;
      double m = -INFINITY;
      for (const auto& e : c.v->elems) {
        if (e->words.size() >= 3) m = std::max({m, Bits(e->words[1]), Bits(e->words[2])});
      }
      size = c.v->elems.empty() ? 0.0 : m;
      break;
    }
    if (!additive || size < 5.0) return v;
    fade.push_back({0x02, k_near, WordValue(0x40000000)});  // 2.0
    fade.push_back({0x02, k_dist, WordValue(0x3F800000)});  // 1.0
  }
  std::vector<qb::Comp> qc = q->v->comps;
  qc.insert(qc.end(), fade.begin(), fade.end());
  return WithQuickmaterial(v, StructValue(std::move(qc)));
}
// World Tour's object creation parameters in WoR's names (tree -> staticanimtree, AnimTargets ->
// animnodeiddeclaration, composite_type=AnimPassGameObject added).
ValuePtr Creation(const ValuePtr& v) {
  static const uint32_t k_tree = gh::Key("tree"), k_targets = gh::Key("AnimTargets"),
                        k_static = gh::Key("staticanimtree"), k_decl = gh::Key("animnodeiddeclaration"),
                        k_ctype = gh::Key("composite_type"), k_pass = gh::Key("AnimPassGameObject");
  auto out = std::make_shared<qb::Value>(*v);
  bool has = false;
  for (qb::Comp& c : out->comps) {
    if (c.name == k_tree) c.name = k_static;
    else if (c.name == k_targets) c.name = k_decl;
    has |= c.name == k_ctype;
  }
  if (!has) out->comps.push_back({0x0D, k_ctype, WordValue(k_pass)});
  return out;
}

// --- GH Metallica's encore (ghm_fixes: leave_out_transition_objects, band_clips) ---------------------------------------

// A transition table's entry that plays an animation on a left-out object (Transition_PlayAnim, params.obj) runs
// `noop` instead.
ValuePtr LeaveOutWalk(uint8_t type, const ValuePtr& v, uint32_t object, uint32_t noop, int& count) {
  static const uint32_t k_play = gh::Key("Transition_PlayAnim"), k_obj = gh::Key("obj");
  if (type == 0x0A) {
    const qb::Comp* scr = FirstComp(v->comps, kKeyScr);
    const qb::Comp* params = FirstComp(v->comps, kKeyParams);
    const qb::Comp* obj = params && params->type == 0x0A ? FirstComp(params->v->comps, k_obj) : nullptr;
    auto out = std::make_shared<qb::Value>(*v);
    if (WordIs(scr, k_play) && WordIs(obj, object)) {
      ++count;
      for (qb::Comp& c : out->comps) {
        if (c.name == kKeyScr) c.v = WordValue(noop);
      }
      return out;
    }
    for (qb::Comp& c : out->comps) c.v = LeaveOutWalk(c.type, c.v, object, noop, count);
    return out;
  }
  if (type == 0x0C) {
    auto out = std::make_shared<qb::Value>(*v);
    for (auto& e : out->elems) e = LeaveOutWalk(v->array_type, e, object, noop, count);
    return out;
  }
  return v;
}

const char* const kRoles[] = {"guitarist", "bassist", "vocalist", "drummer"};

// The clips of a zone's QB file: name -> [(role index, anim key)], in the order first met.
using Clips = std::vector<std::pair<std::string, std::vector<std::pair<int, uint32_t>>>>;

std::vector<std::pair<int, uint32_t>>* FindClip(Clips& clips, const std::string& name) {
  for (auto& [n, members] : clips) {
    if (n == name) return &members;
  }
  return nullptr;
}

// GH Metallica's old-format clip (anims = {guitarist = ...}): [(role, anim)] (ghm_fixes.old_clip).
std::vector<std::pair<int, uint32_t>> OldClip(const QbGlobals& source, const char* name) {
  std::vector<std::pair<int, uint32_t>> out;
  ValuePtr v = source.FirstOfType(gh::Key(name), 0x0A);
  if (!v) throw Failure(std::string("GH Metallica's ") + name + " not found");
  const qb::Comp* anims = FirstComp(v->comps, gh::Key("anims"));
  if (!anims || anims->type != 0x0A) throw Failure(std::string("GH Metallica's ") + name + " not understood");
  for (int r = 0; r < 4; ++r) {
    if (const qb::Comp* c = LastComp(anims->v->comps, gh::Key(kRoles[r]))) out.push_back({r, c->v->word});
  }
  return out;
}

// ghm_fixes._clip_steps: Band_PlayClip of GH Metallica's old clip and Meadowlands' Transition_PlaySimpleAnim steps
// made clips of the zone's in WoR's format, called with imported_clip.
ValuePtr ClipSteps(uint8_t type, const ValuePtr& v, const std::string& zone, Clips& clips, int& count,
                   const QbGlobals& source) {
  static const uint32_t k_band = gh::Key("Band_PlayClip"), k_simple = gh::Key("Transition_PlaySimpleAnim"),
                        k_clip = gh::Key("clip"), k_imported = gh::Key("imported_clip"), k_anim = gh::Key("anim"),
                        k_null = gh::Key("nullscript");
  static const char* const old_clips[] = {"Song_Loading_Metallica", "Song_Loading_Metallica_Forum"};
  if (type == 0x0A) {
    const qb::Comp* scr = FirstComp(v->comps, kKeyScr);
    const qb::Comp* params = FirstComp(v->comps, kKeyParams);
    static const std::vector<qb::Comp> none;
    const std::vector<qb::Comp>& pf = params && params->type == 0x0A ? params->v->comps : none;
    if (WordIs(scr, k_band)) {
      const qb::Comp* clip = FirstComp(pf, k_clip);
      const char* src = nullptr;
      for (const char* n : old_clips) {
        if (WordIs(clip, gh::Key(n))) src = n;
      }
      if (src) {
        // The Forum's: James hands his guitar to the guest the converter leaves out: the common clip's singer.
        src = old_clips[0];
        const std::string name = zone + "_imported_" + src;
        if (!FindClip(clips, name)) clips.push_back({name, OldClip(source, src)});
        ++count;
        std::vector<qb::Comp> np;
        for (const qb::Comp& c : pf) np.push_back(c.name == k_clip ? qb::Comp{c.type, c.name, WordValue(gh::Key(name))} : c);
        np.push_back({0x0D, 0, WordValue(k_imported)});
        const ValuePtr new_params = StructValue(std::move(np));
        auto out = std::make_shared<qb::Value>(*v);
        for (qb::Comp& c : out->comps) {
          if (c.name == kKeyParams) c.v = new_params;
        }
        return out;
      }
    }
    if (WordIs(scr, k_simple)) {
      const qb::Comp* role = FirstComp(pf, kKeyName);
      const qb::Comp* anim = FirstComp(pf, k_anim);
      int r = -1;
      for (int i = 0; i < 4; ++i) {
        if (WordIs(role, gh::Key(kRoles[i]))) r = i;
      }
      if (r >= 0 && anim) {
        const std::string name = zone + "_imported_Encore_Reactions";
        ++count;
        auto* members = FindClip(clips, name);
        const bool first = !members;
        if (first) {
          clips.push_back({name, {}});
          members = &clips.back().second;
        }
        members->push_back({r, anim->v->word});
        auto out = std::make_shared<qb::Value>(*v);
        if (first) {
          const ValuePtr new_params =
              StructValue({{0x0D, k_clip, WordValue(gh::Key(name))}, {0x0D, 0, WordValue(k_imported)}});
          for (qb::Comp& c : out->comps) {
            if (c.name == kKeyScr) c.v = WordValue(k_band);
            if (c.name == kKeyParams) c.v = new_params;
          }
        } else {
          for (qb::Comp& c : out->comps) {
            if (c.name == kKeyScr) c.v = WordValue(k_null);
          }
        }
        return out;
      }
    }
    auto out = std::make_shared<qb::Value>(*v);
    for (qb::Comp& c : out->comps) c.v = ClipSteps(c.type, c.v, zone, clips, count, source);
    return out;
  }
  if (type == 0x0C) {
    auto out = std::make_shared<qb::Value>(*v);
    for (auto& e : out->elems) e = ClipSteps(v->array_type, e, zone, clips, count, source);
    return out;
  }
  return v;
}

// A clip in WoR's format (ghm_fixes.clip_struct): each member from its own start node, the hands following the
// animation.
ValuePtr ClipStruct(const std::vector<std::pair<int, uint32_t>>& members,
                    const std::function<int(uint32_t)>& frames_of) {
  std::string chars;
  for (const auto& [r, anim] : members) {
    if (!chars.empty()) chars += ",";
    const std::string role = kRoles[r];
    chars += "{name=" + role + ",startnode=\"" + role + "_start\",anim=#" + Hex8(anim) +
             ",startframe=0,endframe=" + std::to_string(frames_of(anim)) +
             ",timefactor=1,ik_targetl=slave,ik_targetr=slave,strum=false,fret=false,chord=false}";
  }
  return qb::ParseStructText("{CharFlags=[n:NSBSafe],characters=[t:" + chars + "],Commands=[x00:]}");
}

// The zone's QB file with GH Metallica's band clips in WoR's format (ghm_fixes.band_clips); the clips, none when the
// file has no such step.
Clips BandClips(Bytes& d, uint32_t file_key, const std::string& zone, const QbGlobals& source,
                const std::function<int(uint32_t)>& frames_of) {
  std::vector<OutItem> items = ReadQbItems(d, file_key);
  Clips clips;
  int count = 0;
  for (OutItem& it : items) {
    if (it.type != 0x07) it.value = ClipSteps(it.type, it.value, zone, clips, count, source);
  }
  if (!count) return {};
  for (const auto& [name, members] : clips) {
    OutItem o;
    o.key = gh::Key(name);
    o.type = 0x0A;
    o.value = ClipStruct(members, frames_of);
    items.push_back(std::move(o));
  }
  d = QbFile(file_key, items);
  return clips;
}

// --- a zone's other name (rename_zone.rename: GH Van Halen's Berlin is z_paris, as Band Hero's Paris) -----------------

ValuePtr MapValue(uint8_t type, const ValuePtr& v, const std::unordered_map<uint32_t, uint32_t>& m) {
  auto get = [&](uint32_t k) {
    auto it = m.find(k);
    return it == m.end() ? k : it->second;
  };
  if ((type == 0x0D || type == 0x1A) && !v->ref) {
    auto it = m.find(v->word);
    return it == m.end() ? v : WordValue(it->second);
  }
  if (type == 0x0A || (v->ref && type != 0x0C)) {
    auto out = std::make_shared<qb::Value>(*v);
    for (qb::Comp& c : out->comps) {
      c.name = get(c.name);
      c.v = MapValue(c.type, c.v, m);
    }
    return out;
  }
  if (type == 0x0C) {
    auto out = std::make_shared<qb::Value>(*v);
    for (auto& e : out->elems) e = MapValue(v->array_type, e, m);
    return out;
  }
  return v;
}

// Every key of the map in the zone's entries (their full, name, parent and w3: the zone's asset context), its QB and
// NQB files (items, names and references in their values, name tokens and struct literals in their scripts; written
// again item by item) and the aligned words of its other files.
void RenameZone(std::vector<Entry>& out, std::span<const KeyPair> pairs) {
  std::unordered_map<uint32_t, uint32_t> m;
  for (const KeyPair& p : pairs) m[p.from] = p.to;
  auto get = [&](uint32_t k) {
    auto it = m.find(k);
    return it == m.end() ? k : it->second;
  };
  const std::function<std::optional<uint32_t>(uint32_t)> map = [&](uint32_t k) -> std::optional<uint32_t> {
    auto it = m.find(k);
    if (it == m.end()) return std::nullopt;
    return it->second;
  };
  const uint32_t kQb = gh::Key(".qb"), kNqb = gh::Key(".nqb");
  for (Entry& e : out) {
    if (e.kind == kQb || e.kind == kNqb) {
      std::vector<OutItem> items = ReadQbItems(e.data, e.full);
      for (OutItem& it : items) {
        it.key = get(it.key);
        if (it.type == 0x07) {
          qb::MapScriptKeys(it.body, map);
        } else {
          it.value = MapValue(it.type, it.value, m);
        }
      }
      e.data = QbFile(get(e.full), items);
    } else {
      for (size_t a = 0; a + 3 < e.data.size(); a += 4) {
        auto it = m.find(gh::BE32(e.data, a));
        if (it != m.end()) PW(e.data, a, it->second);
      }
    }
    e.full = get(e.full);
    e.name = get(e.name);
    e.parent = get(e.parent);
    e.w3 = get(e.w3);
  }
}

// --- WoR's crowd sounds (ghm_fixes.wor_crowd_sounds) -------------------------------------------------------------------

// heap_zones (31 MB + 900 KB, and the 4 MiB the game adds: ghwor_zone_heap_extra_mb) less the 50 KB
// memory_create_zone_maps keeps free and 512 KB of margin: a zone pak past it crashed the boot; the game leaves out a
// pak that does not fit.
constexpr size_t kZonePakMax = 31 * 1024 * 1024 + 900 * 1024 + 4 * 1024 * 1024 - 50 * 1024 - 512 * 1024;

// The WoR set a zone's size picks (as audio_crowd_setup_based_on_zone names its events), or null.
const CrowdSet* CrowdSetFor(const std::string& size) {
  auto find = [](const char* name) -> const CrowdSet* {
    for (const CrowdSet& c : k_crowd_sets) {
      if (std::strcmp(c.size, name) == 0) return &c;
    }
    return nullptr;
  };
  if (size.empty()) return find("Medium_EXT");
  if (const CrowdSet* c = find(size.c_str())) return c;
  if (size == "Large_INT" || size == "Small_EXT") return nullptr;
  return find("Medium_INT");
}

// --- one venue (gh5_zone_to_wor.convert) ------------------------------------------------------------------------------

std::vector<Entry> ReadSourcePak(const SourceFiles& files, const std::string& path) {
  auto raw = files.Read(path);
  if (!raw) throw Failure(path + " not found in " + files.Describe());
  return ReadPak(gh::Inflate(*raw));
}

std::vector<Entry> ReadFilePak(const std::filesystem::path& path, bool last_data = true) {
  std::ifstream f(path, std::ios::binary);
  if (!f) throw Failure("WoR's " + path.filename().string() + " not found");
  const Bytes raw((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
  return ReadPak(gh::Inflate(raw), last_data);
}

// What every venue of a game shares: the source's globals and global.pak's skeletons and particle textures, WoR's
// z_in_game (its LUTs), the skins WoR has its own copy of; for GH Metallica its band's animations and mic chain.
struct Shared {
  QbGlobals source;
  std::unique_ptr<QbGlobals> wor;  // read when a recipe takes one of WoR's globals
  std::unordered_map<uint32_t, Entry> source_skeletons, source_images;  // by name key
  std::vector<Entry> wor_in_game, source_in_game;
  std::unordered_map<uint32_t, std::string> shared_luts;  // LUTs WoR's z_in_game has: key -> path
  // WoR's copy of a skin, and its texture dictionary when WoR's zone has it (the skin's parent entry), by the key the
  // recipe names (the skin's own full path's, or WoR's ped put in its place).
  std::unordered_map<uint32_t, std::pair<Bytes, std::optional<Bytes>>> wor_skins;
  // GH Metallica's perm_anims_in_game (its band's clips loaded at its boot), by full path key; the mic chain's bind
  // rotations and the shift from its band's skeleton to WoR's (ghm_fixes: mic_tracks, encore_mic_shift).
  std::unordered_map<uint32_t, Entry> perm_anims;
  venue_wt::MicRotations mic_rotations;
  venue_wt::MicShift mic_shift;
  // GH Smash Hits' light housings WoR lacks (k_ghsh_housings): their .tex and .mdl from its ZONES/global, by full path.
  std::unordered_map<uint32_t, Entry> source_housings;
  // WoR's zones the crowd's sounds come from (ghm_fixes.wor_crowd_sounds), read the first time one is needed, each
  // entry with its own file.
  std::filesystem::path wor_zones;
  mutable std::map<std::string, std::vector<Entry>> crowd_zones;
  const std::vector<Entry>& CrowdZone(const std::string& file) const {
    auto it = crowd_zones.find(file);
    if (it == crowd_zones.end()) it = crowd_zones.emplace(file, ReadFilePak(wor_zones / file, false)).first;
    return it->second;
  }
};

void Insert(std::vector<Entry>& out, size_t at, Entry e) { out.insert(out.begin() + ptrdiff_t(at), std::move(e)); }

size_t FirstOf(const std::vector<Entry>& out, uint32_t kind) {
  for (size_t i = 0; i < out.size(); ++i) {
    if (out[i].kind == kind) return i;
  }
  throw Failure("a zone without a .qb file");
}
size_t AfterLastOf(const std::vector<Entry>& out, uint32_t kind) {
  for (size_t i = out.size(); i-- > 0;) {
    if (out[i].kind == kind) return i + 1;
  }
  throw Failure("a zone without a .qb file");
}

struct VenueOut {
  Bytes pak;
  std::string zone;  // its name in WoR (the source's, or rename_zone's)
  std::string tone_map;
  bool encore_stage = false;  // encore=1: a stage the encore changes (HasEncoreStage)
  bool encore_post2 = false;  // encore_flag=LS_ENCORE_POST2 (NamesPost2)
  std::vector<std::string> notes;  // the log
};

bool HasWord(const std::vector<Entry>& es, uint32_t kind, uint32_t k) {
  const uint8_t word[4] = {uint8_t(k >> 24), uint8_t(k >> 16), uint8_t(k >> 8), uint8_t(k)};
  for (const Entry& e : es) {
    if (e.kind == kind && std::search(e.data.begin(), e.data.end(), word, word + 4) != e.data.end()) return true;
  }
  return false;
}

// Whether the encore changes the zone's stage: one of its .nqb files names a LevelObject flag of the encore
// (LS_ENCORE_PRE / POST / POST2, as words anywhere in the file, as ghm_fixes.has_encore_stage). The game lists such a
// venue twice in its venue menu, normal and encore (src/imported_scripts.cpp); Band Hero's Award Show,
// Easter Island and Paris have none.
bool HasEncoreStage(const std::vector<Entry>& es) {
  const uint32_t kNqb = gh::Key(".nqb");
  for (const char* flag : {"LS_ENCORE_PRE", "LS_ENCORE_POST", "LS_ENCORE_POST2"}) {
    if (HasWord(es, kNqb, gh::Key(flag))) return true;
  }
  return false;
}

// Whether the encore's stage is GH Metallica's LS_ENCORE_POST2 (Tushino's orchestra: one of its .nqb files names the
// flag, ghm_fixes.encore_flag): encore_flag= in the definitions, the flag the game makes for it.
bool NamesPost2(const std::vector<Entry>& es) { return HasWord(es, gh::Key(".nqb"), gh::Key("LS_ENCORE_POST2")); }

// --- GH Smash Hits' own rules (convert_ghsh.py) ----------

// Whether a value has a component named `name` anywhere in it.
bool HasCompNamed(uint8_t type, const ValuePtr& v, uint32_t name) {
  if (!v) return false;
  if (type == 0x0A) {
    for (const qb::Comp& c : v->comps) {
      if (c.name == name || HasCompNamed(c.type, c.v, name)) return true;
    }
  }
  if (type == 0x0C) {
    for (const ValuePtr& e : v->elems) {
      if (HasCompNamed(v->array_type, e, name)) return true;
    }
  }
  return false;
}

// Whether GH Smash Hits' encore changes the stage (convert_ghsh.encore_changes_stage): it builds its encore stages by
// script, not on the encore's progress flags, so <zone>_Encore_Transition with a script table (a step's scr) does
// (Atlantis' and Quebec's are empty).
bool EncoreByScript(const QbGlobals& zq, const std::string& zone) {
  const uint32_t key = gh::Key(zone + "_Encore_Transition");
  if (!zq.Has(key)) return false;
  return HasCompNamed(zq.TypeOf(key), zq.Value(key), gh::Key("scr"));
}

// A particle material blended with a full burn as WoR's additive one (convert_ghsh.full_burn_as_add): blendmode = blend,
// burn and a burnvalue of 0.99 or more become blendmode = add, the burn and its value left out. In World Tour's engine a
// burn of 1 is the whole blend additive; WoR draws a burn One / InvSrcAlpha with the texture's alpha kept, so Atlantis'
// star flares (a DXT1 texture without alpha) covered the sky with black squares.
ValuePtr FullBurnMaterial(uint8_t type, const ValuePtr& q, int& count) {
  static const uint32_t k_blend = gh::Key("blend"), k_add = gh::Key("add"), k_burn = gh::Key("burn"),
                        k_burnvalue = gh::Key("burnvalue");
  if (type != 0x0A || !q) return q;
  float bv = 0.0f;
  for (const qb::Comp& c : q->comps) {
    if (c.name == k_burnvalue && c.type == 0x02) {
      const uint32_t bits = c.v->word;
      std::memcpy(&bv, &bits, 4);
      break;
    }
  }
  bool blend = false, burn = false;
  for (const qb::Comp& c : q->comps) {
    blend |= c.name == kKeyBlendmode && WordIs(&c, k_blend);
    burn |= c.name == 0 && WordIs(&c, k_burn);
  }
  if (!blend || !burn || !(double(bv) >= 0.99)) return q;
  ++count;
  auto out = std::make_shared<qb::Value>(*q);
  out->comps.clear();
  for (const qb::Comp& c : q->comps) {
    if ((c.name == 0 && WordIs(&c, k_burn)) || c.name == k_burnvalue) continue;
    qb::Comp o = c;
    if (c.name == kKeyBlendmode) o.v = WordValue(k_add);
    out->comps.push_back(std::move(o));
  }
  return out;
}
ValuePtr FullBurnWalk(uint8_t type, const ValuePtr& v, int& count) {
  if (!v) return v;
  if (type == 0x0A) {
    auto out = std::make_shared<qb::Value>(*v);
    for (qb::Comp& c : out->comps) {
      c.v = c.name == kKeyQuickmaterial ? FullBurnMaterial(c.type, c.v, count) : FullBurnWalk(c.type, c.v, count);
    }
    return out;
  }
  if (type == 0x0C) {
    auto out = std::make_shared<qb::Value>(*v);
    for (auto& e : out->elems) e = FullBurnWalk(v->array_type, e, count);
    return out;
  }
  return v;
}

// The zone's object profiles of the light group None in imported_none (convert_ghsh.profiles_none_group): a top-level
// struct with an object_type, as NoneGroupWalk puts the lights, geometry and lit particles of the group None. Amazon's
// encore snake (a character shader, lit only by its light group) was black with None.
ValuePtr ProfileNoneGroup(uint8_t type, const ValuePtr& v, int& count) {
  static const uint32_t k_object_type = gh::Key("object_type"), k_imported_none = gh::Key("imported_none");
  if (type != 0x0A || !v || !FirstComp(v->comps, k_object_type)) return v;
  auto out = std::make_shared<qb::Value>(*v);
  bool changed = false;
  for (qb::Comp& c : out->comps) {
    if (c.name == kKeyLightgroup && WordIs(&c, kKeyNone)) {
      c.v = WordValue(k_imported_none);
      changed = true;
    }
  }
  if (!changed) return v;
  ++count;
  return out;
}

// The words a value's structs give `type` (convert_ghsh.housing_types: arrays walked, a struct's own components only).
void TypeWords(uint8_t type, const ValuePtr& v, std::set<uint32_t>& out) {
  static const uint32_t k_type = gh::Key("type");
  if (!v) return;
  if (type == 0x0C) {
    for (const ValuePtr& e : v->elems) TypeWords(v->array_type, e, out);
  } else if (type == 0x0A) {
    for (const qb::Comp& c : v->comps) {
      if (c.name == k_type && c.v && IsWord(c.type, *c.v)) out.insert(c.v->word);
    }
  }
}

void ReplaceAll(std::string& s, const std::string& from, const std::string& to) {
  if (from.empty()) return;
  for (size_t p = s.find(from); p != std::string::npos; p = s.find(from, p + to.size())) s.replace(p, from.size(), to);
}

// A statement as qb::Source writes it in a script's text (its line, without the indentation), so a plain search finds
// it where the Python's regular expression did.
std::string StatementText(const std::string& statement) {
  auto body = Compile("\n" + statement + "\nendscript");
  if (!body) throw Failure("a statement not compiled: " + statement);
  std::string t = Source(*body);
  const size_t a = t.find_first_not_of(" \t\r\n");
  const size_t b = t.rfind("endscript");
  if (a == std::string::npos || b == std::string::npos || b <= a) throw Failure("a statement not read: " + statement);
  t = t.substr(a, b - a);
  while (!t.empty() && std::isspace(static_cast<unsigned char>(t.back()))) t.pop_back();
  return t;
}

VenueOut ConvertVenue(const VenueRecipe& rc, const std::string& game_id, Span src, const Shared& sh) {
  VenueOut result;
  // GH Smash Hits: GH Metallica's engine, a later build (its engine's rules: ghm_like), without GH Metallica's own
  // zones' steps (the Forum's guest, the band's encore clips).
  // Guitar Hero World Tour: Smash Hits' rules (its convert_ghwt.py is convert_ghsh.py's
  // copy), its 0x70-byte mesh records re-laid first (venue_wt::ToWt90), its animations (version 0) made 0x1F4.
  const bool ghwt = game_id == "ghwt";
  const bool ghm = game_id == "ghm", ghsh = game_id == "ghsh" || ghwt, ghm_like = ghm || ghsh,
             wt = ghm_like || game_id == "ghvh";
  // GH Metallica's particle rules (the burn halved; the lit particles of the light group None into imported_none only
  // when they burn) for GH Metallica and Smash Hits; World Tour's as GH Van Halen's (the burn as it is, every lit
  // particle into imported_none: its converter's ghm_fixes.GAME is neither "ghm" nor "ghsh").
  const bool burn_rule = ghm_like && !ghwt;
  // World Tour's engine's two rules: a burning particle gets
  // burnpervertex, an object without a light group joins imported_none; World Tour, GH Metallica, GH Van Halen (Smash
  // Hits later). GH Metallica's halved smoke burn was a no-op without burnpervertex: only Smash Hits keeps it.
  const bool wt_rules = ghwt || ghm || game_id == "ghvh";
  const bool halve_burn = game_id == "ghsh";
  const std::string zone = rc.zone, zl = Lower(zone);
  const std::vector<Entry> es = ReadPak(src);
  const uint32_t kQb = gh::Key(".qb"), kNqb = gh::Key(".nqb"), kScn = gh::Key(".scn"), kSkin = gh::Key(".skin"),
                 kHkc = gh::Key(".hkc"), kSka = gh::Key(".ska"), kWav = gh::Key(".wav"), kSnp = gh::Key(".snp");
  // Each file by its full path's key (the Python's `data`: a path that comes twice, its last copy).
  std::unordered_map<uint32_t, const Bytes*> data;
  for (const Entry& e : es) data[e.full] = &e.data;
  // GH Van Halen's and GH Metallica's crowd peds: WoR's own in their place (wt_scene.wor_peds).
  std::unordered_map<uint32_t, uint32_t> substitutes;
  for (const WorSkin& s : rc.wor_skins) {
    if (s.wor_full) substitutes[s.full] = s.wor_full;
  }
  // A skin whose copy is WoR's takes WoR's texture dictionary too (the parent entry, re-exported with it).
  std::unordered_map<uint32_t, const Bytes*> replaced_tex;
  for (const Entry& e : es) {
    if (e.kind != kSkin) continue;
    auto sub = substitutes.find(e.full);
    auto it = sh.wor_skins.find(sub == substitutes.end() ? e.full : sub->second);
    if (it != sh.wor_skins.end() && it->second.second) replaced_tex[e.parent] = &*it->second.second;
  }
  // The zone's own globals (its .qb and .nqb files), for the lights.
  QbGlobals zq;
  for (const Entry& e : es) {
    if (e.kind == kQb || e.kind == kNqb) zq.AddFile(e.full, e.data);
  }
  std::unordered_map<uint32_t, uint32_t> fx;
  for (const char* name : rc.fx) fx[gh::Key(name)] = gh::Key(std::string(name) + "_" + game_id);
  const uint32_t snp_qb = gh::Key("zones\\" + zl + "\\" + zl + "_snp.qb");
  const std::set<uint32_t> leave(rc.leave_out.begin(), rc.leave_out.end());
  // The Forum's encore guest, Zach Harmon, left out (GH Metallica; his Create read a null pointer in WoR): his
  // SafeCreate names a node no zone has, and the transition entry that plays his animation runs the zone's empty
  // z_forum_Encore_Setup.
  std::string guest_line, nobody_line;
  if (ghm) {
    guest_line = StatementText("SafeCreate struct{nodename=z_Forum_TRG_Zach}");
    nobody_line = StatementText("SafeCreate struct{nodename=z_Forum_TRG_Left}");
  }
  const uint32_t k_guest = gh::Key("z_Forum_TRG_Zach"), k_noop = gh::Key("z_forum_Encore_Setup");
  // An animation's length in frames: the zone's, else GH Metallica's perm_anims_in_game's.
  const std::function<int(uint32_t)> frames_of = [&](uint32_t a) {
    if (auto it = data.find(a); it != data.end()) return venue_wt::SkaFrames(*it->second);
    if (auto it = sh.perm_anims.find(a); it != sh.perm_anims.end()) return venue_wt::SkaFrames(it->second.data);
    return 0;
  };
  std::vector<Entry> out;
  int scenes = 0, wt_scenes = 0, own_skins = 0, peds = 0, wt_skins = 0, skins = 0, rewritten = 0, luts_renamed = 0,
      sounds_left = 0, files_left = 0, cameras = 0, nodes = 0, groups = 0, mic_tracks = 0, guest_steps = 0;
  std::vector<std::string> left;
  std::string size_name;
  bool sized = false;
  std::vector<uint32_t> clip_anims;  // the band's encore clips' animations (ghm_fixes.band_clips), in order
  std::unordered_map<uint32_t, std::set<int>> clip_roles;  // each one's roles
  std::vector<std::string> clip_names;
  for (const Entry& e0 : es) {
    // GH Van Halen's and GH Metallica's zones carry crowd sounds in World Tour's raw XMA under WoR's names (a song
    // crashed when one played): left out, WoR's own play.
    if (wt && e0.kind == kWav) {
      ++sounds_left;
      continue;
    }
    if (leave.count(e0.full)) {  // GH Metallica's tutorial screens and The Forum's guest
      ++files_left;
      continue;
    }
    if (e0.full == snp_qb) continue;  // WoR's lightshow reads only the baked .snp
    Entry e = e0;
    if (e.kind == kScn) {
      if (venue_wt::IsWtScene(e.data)) {
        e.data = venue_wt::WtSceneToWor(ghwt ? venue_wt::ToWt90(e.data) : e.data);
        ++wt_scenes;
      } else {
        e.data = ConvertScene(e.data);
        ++scenes;
      }
    } else if (e.kind == kSkin) {
      auto sub = substitutes.find(e.full);
      auto it = sh.wor_skins.find(e.full);
      if (sub != substitutes.end()) {
        auto ped = sh.wor_skins.find(sub->second);
        if (ped == sh.wor_skins.end()) throw Failure("WoR's ped " + Hex8(sub->second) + " not found");
        e.data = ped->second.first;
        ++peds;
      } else if (it != sh.wor_skins.end()) {
        e.data = it->second.first;
        ++own_skins;
      } else if (ghm_like && venue_wt::IsWtSkin(e.data)) {
        // GH Metallica's, GH Smash Hits' and World Tour's encore props
        e.data = venue_wt::WtZoneSkinToWor(ghwt ? venue_wt::ToWt90(e.data) : e.data);
        ++wt_skins;
      } else {
        e.data = gh::Gh5SkinToWor(e.data);
        ++skins;
      }
    } else if (e.kind == kSka && ghwt && gh::IsSkaV0(e.data)) {
      std::string error;
      e.data = gh::SkaV0To1F4(e.data, &error);
      if (e.data.empty()) throw Failure("an animation (" + Hex8(e.full) + ") not converted: " + error);
    } else if (e.kind == kSka && ghm) {
      // The zone's own band animations (Meadowlands' reactions): the mic chain's bind tracks, so the hand IK targets
      // stay where the hands are. (The Python's rule is GH Metallica's engine's, but GH Smash Hits' zones have no
      // animation of WoR's 128 bones: its props' only.)
      if (e.data.size() >= 0x2E && W(e.data, 8) == 0x19A && gh::BE16(e.data, 0x2C) == 128) {
        if (auto fixed = venue_wt::MicTracks(e.data, sh.mic_rotations)) {
          e.data = std::move(*fixed);
          ++mic_tracks;
        }
      }
    } else if (e.kind == kHkc) {
      e.data = {0xAD, 0xDE, 0xAD, 0xDE};
    } else if (e.kind == kQb) {
      // GH Van Halen's Solo_Guitar_Neck camera placed as WoR's.
      if (wt && FixCameras(e.data, e.full)) ++cameras;
      if (auto fixed = FixVenueSize(e.data, e.full, zone, game_id)) {
        e.data = std::move(fixed->first);
        if (!sized) size_name = fixed->second;
        sized = true;
      }
      rewritten += RewriteScripts(
          e.data, e.full,
          [&](const std::string& t) {
            std::string s = FxText(GodrayText(t), fx);
            if (ghm) ReplaceAll(s, guest_line, nobody_line);
            return s;
          },
          left);
      if (ghm) {
        RewriteValues(e.data, e.full, [&](uint8_t type, const ValuePtr& v, int& count) {
          const int before = count;
          ValuePtr r = LeaveOutWalk(type, v, k_guest, k_noop, count);
          guest_steps += count - before;
          return r;
        });
        // The band's encore clips in WoR's format, the hands following the animation.
        const Clips clips = BandClips(e.data, e.full, zl, sh.source, frames_of);
        for (const auto& [name, members] : clips) {
          clip_names.push_back(name);
          std::vector<uint32_t> fresh;
          for (const auto& [r, a] : members) {
            if (std::find(clip_anims.begin(), clip_anims.end(), a) == clip_anims.end()) fresh.push_back(a);
          }
          clip_anims.insert(clip_anims.end(), fresh.begin(), fresh.end());
          for (const auto& [r, a] : members) clip_roles[a].insert(r);
        }
      }
    } else if (e.kind == kNqb && wt) {
      // The particle nodes read as in their game, then the light group None a real group.
      RewriteValues(e.data, e.full, [&](uint8_t type, const ValuePtr& v, int& count) {
        const int before = count;
        ValuePtr r = FixNqbWalk(type, v, halve_burn, wt_rules, count);
        nodes += count - before;
        return r;
      });
      RewriteValues(e.data, e.full, [&](uint8_t type, const ValuePtr& v, int& count) {
        const int before = count;
        ValuePtr r = NoneGroupWalk(type, v, burn_rule, wt_rules, count);
        groups += count - before;
        return r;
      });
    } else if (e.kind == kTex && replaced_tex.count(e.full)) {
      e.data = *replaced_tex.at(e.full);
    } else if (e.kind == kTex) {
      luts_renamed += RenameSharedLuts(e.data, zone, sh.shared_luts);
    }
    out.push_back(std::move(e));
  }
  const uint32_t w3 = out.empty() ? 0 : out[0].w3;
  // The venue's color grading: its LUT, in a dictionary of its own when neither WoR's z_in_game nor the zone has it.
  if (rc.tone_map) {
    const uint32_t key = gh::Key(rc.tone_map);
    if (FindTexture(sh.wor_in_game, key) || FindTexture(es, key)) {
      result.tone_map = rc.tone_map;
    } else if (auto found = FindTexture(sh.source_in_game, key)) {
      Entry lut;
      lut.kind = kTex;
      lut.full = gh::Key("zones\\" + zl + "\\" + zl + "_imported_lut.tex");
      lut.name = gh::Key(zl + "_imported_lut");
      lut.w3 = w3;
      lut.data = OneTextureDictionary(*found->first, found->second);
      Insert(out, FirstOf(out, kQb), std::move(lut));
      result.tone_map = rc.tone_map;
    } else {
      result.notes.push_back(std::string("its LUT not found: ") + rc.tone_map);
    }
  }
  // GH Metallica's band encore anims on WoR's skeletons: the guitarist's, bassist's and vocalist's get the mic chain's
  // tracks when they have none and GH Metallica's band's lengths (ghm_fixes.encore_mic_shift); the drummer's are left
  // as they are (World Tour's drummer layout).
  int shifted = 0, given_tracks = 0, drummer_left = 0;
  auto encore_band_anim = [&](uint32_t a, Bytes d) -> Bytes {
    auto it = clip_roles.find(a);
    if (it == clip_roles.end() || it->second.empty()) return d;
    for (int r : it->second) {
      if (r > 2) {
        ++drummer_left;
        return d;
      }
    }
    bool tracks = false;
    auto got = venue_wt::EncoreMicShift(d, sh.mic_rotations, sh.mic_shift, &tracks);
    if (!got) return d;
    ++shifted;
    given_tracks += tracks ? 1 : 0;
    return std::move(*got);
  };
  for (Entry& o : out) {
    if (o.kind == kSka && clip_roles.count(o.name)) o.data = encore_band_anim(o.name, std::move(o.data));
  }
  // The band clips' animations the zone lacks (GH Metallica's GSB_*_Metallica_NoTempo_01_short, in its
  // perm_anims_in_game), before the zone's .qb files (each inserted at the same place: the last first).
  if (!clip_anims.empty()) {
    const size_t at = FirstOf(out, kQb);
    for (uint32_t a : clip_anims) {
      if (data.count(a)) continue;
      auto pe = sh.perm_anims.find(a);
      if (pe == sh.perm_anims.end()) {
        result.notes.push_back("a band clip animation not found: " + Hex8(a));
        continue;
      }
      Entry s;
      s.kind = kSka;
      s.full = pe->second.full;
      s.name = pe->second.name;
      s.flags = pe->second.flags;
      s.w3 = w3;
      s.data = encore_band_anim(a, pe->second.data);
      Insert(out, at, std::move(s));
    }
  }
  // The skeletons its objects name and WoR's global.pak lacks, then the particle textures, before its .qb files (each
  // inserted at the same place: the last first, as the Python's).
  if (!rc.skeletons.empty()) {
    const size_t at = FirstOf(out, kQb);
    for (uint32_t k : rc.skeletons) {
      auto it = sh.source_skeletons.find(k);
      if (it == sh.source_skeletons.end()) {
        result.notes.push_back("a skeleton not found: " + Hex8(k));
        continue;
      }
      Entry s = it->second;
      s.parent = 0;
      s.w3 = w3;
      Insert(out, at, std::move(s));
    }
  }
  if (!rc.images.empty()) {
    const size_t at = FirstOf(out, kQb);
    for (uint32_t k : rc.images) {
      auto it = sh.source_images.find(k);
      if (it == sh.source_images.end()) {
        result.notes.push_back("a particle texture not found: " + Hex8(k));
        continue;
      }
      Entry s = it->second;
      s.parent = 0;
      s.w3 = w3;
      Insert(out, at, std::move(s));
    }
  }
  // <zone>_2D_crowd_models (from the game's <zone>_crowd_models) and the globals and scripts the zone needs that WoR
  // lacks, in a QB file of the zone's.
  std::vector<OutItem> items;
  const uint32_t crowd = gh::Key(zone + "_crowd_models");
  if (sh.source.Has(crowd)) {
    OutItem it;
    it.key = gh::Key(zone + "_2D_crowd_models");
    it.type = sh.source.TypeOf(crowd);
    it.value = sh.source.Value(crowd);
    items.push_back(std::move(it));
  }
  const uint32_t k_ctx = gh::Key("SkeletonAssetContext");
  for (const VenueExtra& x : rc.extras) {
    OutItem it;
    it.key = x.key;
    if (x.from == 'X') {
      auto body = sh.source.Script(x.source_key);
      if (!body) {
        result.notes.push_back("a script not found: " + Hex8(x.source_key));
        continue;
      }
      it.type = 0x07;
      it.body = std::move(*body);
    } else if (x.from == 'B') {
      auto body = Compile(x.stub);
      if (!body) throw Failure("a stub not compiled");
      it.type = 0x07;
      it.body = std::move(*body);
    } else {
      const QbGlobals* g = x.from == 'T' ? sh.wor.get() : &sh.source;
      if (!g || !g->Has(x.source_key) || g->TypeOf(x.source_key) == 0x07) {
        result.notes.push_back("a global not found: " + Hex8(x.source_key));
        continue;
      }
      it.type = g->TypeOf(x.source_key);
      ValuePtr v = g->Value(x.source_key);
      // WoR's namesake (wor_look's and near_fade's): its value when a struct.
      ValuePtr wor;
      if (x.wor_key && sh.wor && sh.wor->Has(x.wor_key) && sh.wor->TypeOf(x.wor_key) == 0x0A) {
        wor = sh.wor->Value(x.wor_key);
      }
      if (x.fixes & kFixDefinition) v = FixDefinition(v);
      if (wt_rules && (x.fixes & kFixDefinition) && v->comps.size()) {  // World Tour's engine's burn (BurnPerVertex)
        if (auto b = BurnPerVertex(v->comps)) v = StructValue(std::move(*b));
      }
      if (x.fixes & kFixGroup) v = DefinitionGroup(v, burn_rule);
      if (x.fixes & kFixWorLook) v = WorLook(v, wor);
      if (x.fixes & kFixNearFade) v = NearFade(v, x.wor_key != 0, wor);
      if (x.fixes & kFixCreation) v = Creation(v);
      if (x.fixes & kFixContext) {
        auto copy = std::make_shared<qb::Value>(*v);
        copy->comps.push_back({0x0D, k_ctx, WordValue(gh::Key(zl))});
        v = copy;
      }
      it.value = v;
    }
    items.push_back(std::move(it));
  }
  // The band moments' cameras (Moment01-10, each on moment_cam_lock_target_NN, the clip's camera animation): Band
  // Hero's Mall has no <zone>_cameras_moments, and WoR's cut of a moment in a zone without one showed a still shot from
  // the floor, so a WoR song's moments (Bohemian Rhapsody's faces) were lost there. WoR's own default_cameras_moments
  // under the zone's name (gh5_zone_to_wor.crowd_qb's moments).
  {
    const uint32_t k_moments = gh::Key(zone + "_cameras_moments");
    const uint8_t word[4] = {uint8_t(k_moments >> 24), uint8_t(k_moments >> 16), uint8_t(k_moments >> 8),
                             uint8_t(k_moments)};
    bool has_moments = false;
    for (const Entry& e : out) {
      if (e.kind == kQb && std::search(e.data.begin(), e.data.end(), word, word + 4) != e.data.end()) {
        has_moments = true;
        break;
      }
    }
    const uint32_t k_default = gh::Key("default_cameras_moments");
    if (!has_moments) {
      if (!sh.wor || !sh.wor->Has(k_default)) throw Failure("WoR's default_cameras_moments not found");
      OutItem it;
      it.key = k_moments;
      it.type = sh.wor->TypeOf(k_default);
      it.value = sh.wor->Value(k_default);
      items.push_back(std::move(it));
    }
  }
  if (!items.empty()) {
    Entry q;
    q.kind = kQb;
    q.full = gh::Key("zones\\" + zl + "\\" + zl + "_imported.qb");
    q.name = gh::Key(zl + "_imported");
    q.w3 = w3;
    q.data = QbFile(q.full, items);
    Insert(out, AfterLastOf(out, kQb), std::move(q));
  }
  // The lighting snapshots baked for WoR, after the .qb files as in WoR's zones.
  const double floor_light = wt ? StageLight(zq, zone, out) : 1.0;
  if (auto snp = BakeSnp(zq, zone, wt, floor_light)) {
    Entry s;
    s.kind = kSnp;
    s.full = gh::Key("zones\\" + zl + "\\" + zl + "_snp.snp");
    s.name = gh::Key(zl + "_snp");
    s.w3 = w3;
    s.data = std::move(*snp);
    Insert(out, AfterLastOf(out, kQb), std::move(s));
  } else {
    result.notes.push_back("no lighting snapshots");
  }
  // GH Van Halen's Berlin is z_paris, as Band Hero's Paris, and GH Smash Hits' London z_london, as GH Van Halen's:
  // renamed (rename_zone.rename).
  result.zone = zone;
  if (rc.out_zone) {
    RenameZone(out, rc.rename);
    result.zone = rc.out_zone;
    result.notes.push_back(zone + " renamed " + rc.out_zone);
  }
  // GH Smash Hits' own rules (convert_ghsh.py), in its order: the full burns made additive, the object profiles of the
  // group None in imported_none, the light housings WoR lacks.
  int burns = 0, profiles = 0;
  std::vector<std::string> housings;
  if (ghsh) {
    for (Entry& o : out) {
      if (o.kind != kQb && o.kind != kNqb) continue;
      RewriteValues(o.data, o.full, [&](uint8_t type, const ValuePtr& v, int& count) {
        const int before = count;
        ValuePtr r = FullBurnWalk(type, v, count);
        burns += count - before;
        return r;
      });
    }
    for (Entry& o : out) {
      if (o.kind != kQb) continue;
      RewriteValues(o.data, o.full, [&](uint8_t type, const ValuePtr& v, int& count) {
        const int before = count;
        ValuePtr r = ProfileNoneGroup(type, v, count);
        profiles += count - before;
        return r;
      });
    }
    // The housing types the zone's nodes name (convert_ghsh.add_housings): Smash Hits' model (a World Tour scene,
    // converted) and texture of each one WoR's global.pak lacks, into the zone in the global asset context (w3 0), as
    // WoR's global.pak has its own; a missing one left the light without its model (a null read at the zone's start).
    std::set<uint32_t> types;
    for (const Entry& o : out) {
      if (o.kind != kQb && o.kind != kNqb) continue;
      for (const OutItem& it : ReadQbItems(o.data, o.full)) {
        if (it.type != 0x07) TypeWords(it.type, it.value, types);
      }
    }
    const uint32_t kMdl = gh::Key(".mdl");
    for (const char* t : ghwt ? std::span<const char* const>(k_ghwt_housings)
                              : std::span<const char* const>(k_ghsh_housings)) {  // sorted by name, as the Python's
      if (!types.count(gh::Key(t))) continue;
      std::vector<Entry> files;
      for (const char* ext : {".tex", ".mdl"}) {
        const std::string path = std::string("models\\lighthousings\\") + t + "\\" + t + ext;
        auto it = sh.source_housings.find(gh::Key(path));
        if (it == sh.source_housings.end()) break;
        Entry f = it->second;
        f.kind = gh::Key(ext);
        f.w3 = 0;
        if (f.kind == kMdl) f.data = venue_wt::WtSceneToWor(ghwt ? venue_wt::ToWt90(f.data) : f.data);
        files.push_back(std::move(f));
      }
      if (files.size() != 2) {
        result.notes.push_back(std::string("a light housing not found: ") + t);
        continue;
      }
      out.insert(out.begin() + std::min<ptrdiff_t>(1, ptrdiff_t(out.size())), files.begin(), files.end());
      housings.push_back(t);
    }
  }
  const uint32_t page_kind = ghsh ? gh::Key(".mdl") : 0;
  result.pak = WritePak(out, page_kind);
  // WoR's crowd sounds of the zone's size (ghm_fixes.wor_crowd_sounds): applause, claps and swells the World Tour games'
  // zones carry in their own format. Left out when the zone would not fit the game's zone slot.
  std::string crowd_note;
  const std::string stem = Lower(result.zone);
  if (wt && stem != "z_studio2" && stem != "z_soundcheck2") {
    if (const CrowdSet* set = CrowdSetFor(size_name)) {
      std::vector<Entry> sounds;
      size_t next = 0;
      for (const Entry& w : sh.CrowdZone(set->wor_zone_file)) {
        if (next == set->sounds.size()) break;
        if (w.kind != kWav || w.name != set->sounds[next].wor_name) continue;
        Entry s = w;
        if (const uint32_t k = set->sounds[next].out_key) s.full = s.name = k;
        s.w3 = out.empty() ? 0 : out[0].w3;
        sounds.push_back(std::move(s));
        ++next;
      }
      if (next != set->sounds.size()) throw Failure(std::string("WoR's crowd sounds not found in ") + set->wor_zone_file);
      std::vector<Entry> with = out;
      size_t at = 0;
      for (size_t i = 0; i < with.size(); ++i) {
        if (with[i].kind == kQb || with[i].kind == kSnp) at = i + 1;
      }
      with.insert(with.begin() + ptrdiff_t(at), sounds.begin(), sounds.end());
      Bytes p = WritePak(with, page_kind);
      const std::string size_text = size_name.empty() ? "no size: Medium_EXT" : size_name;
      if (gh::Align(p.size(), 4096) <= kZonePakMax) {
        result.pak = std::move(p);
        out = std::move(with);
        crowd_note = "WoR's crowd sounds added (" + size_text + "): " + std::to_string(sounds.size());
      } else {
        crowd_note = "WoR's crowd sounds left out (" + size_text + "): over the zone slot";
      }
    }
  }
  result.encore_stage = HasEncoreStage(out) || (ghsh && EncoreByScript(zq, zone));
  result.encore_post2 = NamesPost2(out);
  char line[512];
  std::snprintf(line, sizeof line,
                "%d scenes (%d World Tour's), %d skins (%d WoR's own, %d WoR's peds, %d World Tour props), %d scripts "
                "rewritten, %d LUTs renamed, %zu globals added",
                scenes + wt_scenes, wt_scenes, skins + own_skins + peds + wt_skins, own_skins, peds, wt_skins, rewritten,
                luts_renamed, items.size());
  result.notes.insert(result.notes.begin(), line);
  if (wt) {
    std::snprintf(line, sizeof line,
                  "World Tour: %d sounds and %d files left out, %d cameras placed, %d particle nodes, %d light groups",
                  sounds_left, files_left, cameras, nodes, groups);
    result.notes.push_back(line);
  }
  if (ghm) {
    std::snprintf(line, sizeof line,
                  "GH Metallica: %d anims given the mic chain's tracks, %zu encore clips (%zu anims; %d shifted, %d "
                  "given tracks first, %d drummer's left), %d guest steps made empty",
                  mic_tracks, clip_names.size(), clip_anims.size(), shifted, given_tracks, drummer_left, guest_steps);
    result.notes.push_back(line);
  }
  if (ghsh) {
    std::string h;
    for (const std::string& t : housings) h += (h.empty() ? "" : ", ") + t;
    std::snprintf(line, sizeof line,
                  "GH Smash Hits: %d particle materials of a full burn as additive, %d object profiles of the group "
                  "None in imported_none, light housings added: %s",
                  burns, profiles, h.empty() ? "none" : h.c_str());
    result.notes.push_back(line);
  }
  if (!crowd_note.empty()) result.notes.push_back(crowd_note);
  for (const std::string& l : left) result.notes.push_back("a script left as it is: " + l);
  return result;
}

}  // namespace

int VenueCount(SourceGame game) { return int(Recipes(game).size()); }

void ImportVenues(SourceGame game, const SourceFiles& files, const std::filesystem::path& wor_data,
                  const std::filesystem::path& out_dir, const ImportTexts& texts, ImportResult& result,
                  const std::function<void(int, int)>& progress, const std::atomic<bool>* cancel) {
  const std::span<const VenueRecipe> recipes = Recipes(game);
  if (recipes.empty()) return;
  // World Tour as GH Smash Hits (its converter is Smash Hits' copy), but its housings,
  // its jumbotron texture and no saturation.
  const bool ghwt = game == SourceGame::kGhwt;
  const bool ghm = game == SourceGame::kGhm, ghsh = game == SourceGame::kGhsh || ghwt;
  const bool wt = ghm || ghsh || game == SourceGame::kGhvh;
  const std::string game_id = game == SourceGame::kBh ? "bh"
                              : ghm                   ? "ghm"
                              : ghwt                  ? "ghwt"
                              : ghsh                  ? "ghsh"
                              : wt                    ? "ghvh"
                                                      : "gh5";
  const std::filesystem::path wor_zones = wor_data / "compressed" / "ZONES";
  const int total = int(recipes.size());
  if (progress) progress(0, total);
  Shared sh;
  sh.wor_zones = wor_zones;
  {
    auto index = files.Read("DATA/compressed/PAK/qb.pak.xen");
    auto pab = files.Read("DATA/compressed/PAK/qb.pab.xen");
    if (!index || !pab) throw Failure("qb.pak / qb.pab not found in " + files.Describe());
    sh.source = ReadQbPab(gh::Inflate(*index), gh::Inflate(*pab));
  }
  // WoR's own globals: the ones a recipe takes, and the namesakes wor_look and near_fade read.
  // WoR's globals: a recipe's, and default_cameras_moments for a zone without its own moments' cameras (found only
  // once the zone is read).
  bool need_wor = true, need_source_lut = false;
  for (const VenueRecipe& rc : recipes) {
    need_source_lut |= rc.tone_map != nullptr;
    for (const VenueExtra& x : rc.extras) {
      need_wor |= x.from == 'T' || (x.wor_key && (x.fixes & (kFixWorLook | kFixNearFade)));
    }
  }
  if (need_wor) {
    std::ifstream fi(wor_data / "compressed" / "PAK" / "qb.pak.xen", std::ios::binary);
    std::ifstream fp(wor_data / "compressed" / "PAK" / "qb.pab.xen", std::ios::binary);
    const Bytes i((std::istreambuf_iterator<char>(fi)), std::istreambuf_iterator<char>());
    const Bytes p((std::istreambuf_iterator<char>(fp)), std::istreambuf_iterator<char>());
    if (i.empty() || p.empty()) throw Failure("WoR's qb.pak / qb.pab not found");
    sh.wor = std::make_unique<QbGlobals>(ReadQbPab(gh::Inflate(i), gh::Inflate(p)));
  }
  // The source's global zone: one pak in GH5 and Band Hero, an index and its .pab in the World Tour-era games.
  const uint32_t kSke = gh::Key(".ske"), kImg = gh::Key(".img"), kSka = gh::Key(".ska");
  std::vector<Entry> global;
  if (wt && files.Exists("DATA/COMPRESSED/ZONES/global.pab.xen")) {
    auto index = files.Read("DATA/COMPRESSED/ZONES/global.pak.xen");
    auto pab = files.Read("DATA/COMPRESSED/ZONES/global.pab.xen");
    if (!index || !pab) throw Failure("global.pak / global.pab not found in " + files.Describe());
    global = ReadSplitPak(gh::Inflate(*index), gh::Inflate(*pab));
  } else {
    global = ReadSourcePak(files, "DATA/compressed/ZONES/global.pak.xen");
  }
  std::set<uint32_t> housing_files;
  if (ghsh) {
    for (const char* t : ghwt ? std::span<const char* const>(k_ghwt_housings)
                              : std::span<const char* const>(k_ghsh_housings)) {
      for (const char* ext : {".tex", ".mdl"}) {
        housing_files.insert(gh::Key(std::string("models\\lighthousings\\") + t + "\\" + t + ext));
      }
    }
  }
  for (Entry& e : global) {
    if (e.kind == kSke) sh.source_skeletons[e.name] = e;
    if (e.kind == kImg) sh.source_images[e.name] = e;
    if (housing_files.count(e.full)) sh.source_housings[e.full] = e;
  }
  global.clear();
  if (need_source_lut) sh.source_in_game = ReadSourcePak(files, "DATA/compressed/ZONES/z_in_game.pak.xen");
  sh.wor_in_game = ReadFilePak(wor_zones / "z_in_game.pak.xen");
  // Every LUT path the games' Venue_ScreenFX name, WoR's default and GH5's others (luts._known_luts).
  for (const char* n : k_known_luts) {
    if (FindTexture(sh.wor_in_game, gh::Key(n))) sh.shared_luts[gh::Key(n)] = n;
  }
  // GH Metallica's band: its perm_anims_in_game, the mic chain's bind rotations (GSB_S_Metallica_NoTempo_01_short) and
  // the shift from James's skeleton to WoR's GH_Rocker_Axel_1.
  if (ghm) {
    for (Entry& e : ReadSourcePak(files, "DATA/COMPRESSED/PAK/perm_anims_in_game.pak.xen")) {
      if (e.kind == kSka) sh.perm_anims[e.full] = std::move(e);
    }
    auto gsb = sh.perm_anims.find(gh::Key("GSB_S_Metallica_NoTempo_01_short"));
    if (gsb == sh.perm_anims.end()) throw Failure("GH Metallica's GSB_S_Metallica_NoTempo_01_short not found");
    sh.mic_rotations = venue_wt::MicBindRotations(gsb->second.data);
    std::optional<Bytes> james;
    {
      auto raw = files.Read("DATA/COMPRESSED/PAK/global_rag_skel.pak.xen");
      if (!raw) throw Failure("global_rag_skel not found in " + files.Describe());
      const Bytes pak = gh::Inflate(*raw);
      const uint32_t want = gh::Key("skeletons\\gh_rocker_male_james.ske");
      for (const gh::PakEntry& e : gh::PakEntries(pak)) {
        if (e.full == want) james = gh::Unwrap(Span(pak).subspan(e.at, e.size));
      }
    }
    if (!james) throw Failure("GH Metallica's James skeleton not found");
    std::optional<Bytes> axel;
    const std::filesystem::path archives = wor_data / "pak" / "archive";
    for (const char* name : {"cas_pieces", "cas_globalarchive"}) {
      gh::ArchiveReader a;
      if (axel || !a.Open(archives / (std::string(name) + ".pak.xen"), archives / (std::string(name) + ".pab.xen"))) {
        continue;
      }
      if (auto d = a.Read("skeletons\\GH_Rocker_Axel_1.ske")) axel = std::move(*d);
    }
    if (!axel) throw Failure("WoR's GH_Rocker_Axel_1 skeleton not found");
    sh.mic_shift = venue_wt::MicShiftFrom(*james, *axel);
  }
  // WoR's own copies of the crowd's skins (the zone's own, or WoR's peds put in place of the World Tour games'), each
  // of WoR's zones read once.
  {
    std::map<std::string, std::set<uint32_t>> by_file;
    for (const VenueRecipe& rc : recipes) {
      for (const WorSkin& s : rc.wor_skins) by_file[s.zone_file].insert(s.wor_full ? s.wor_full : s.full);
    }
    const uint32_t kSkin = gh::Key(".skin");
    for (const auto& [file, fulls] : by_file) {
      if (cancel && cancel->load()) throw Failure("cancelled");
      const std::vector<Entry> pak = ReadFilePak(wor_zones / file);
      std::unordered_map<uint32_t, const Entry*> by_full;
      for (const Entry& e : pak) by_full[e.full] = &e;
      for (const Entry& e : pak) {
        if (e.kind != kSkin || !fulls.count(e.full) || sh.wor_skins.count(e.full)) continue;
        auto parent = by_full.find(e.parent);
        std::optional<Bytes> tex;
        if (parent != by_full.end()) tex = parent->second->data;
        sh.wor_skins[e.full] = {by_full.at(e.full)->data, std::move(tex)};
      }
    }
  }
  const std::unordered_map<uint32_t, std::string> names = ReadGameTexts(files, texts.language);
  const std::filesystem::path zones_dir = out_dir / "files" / "data" / "zones";
  std::filesystem::create_directories(zones_dir);
  // GH Metallica's, GH Smash Hits' and GH Van Halen's jumbotron texture (each game's
  // jumbotron_viewport_params.textureasset): a zone whose pak holds it gets jumbotron= (the game's
  // imported_venue_jumbotrons).
  const char* jumbotron = ghm    ? "tex\\zones\\Z_Justice\\RMM_Jumbotron.dds"
                          : ghwt ? "tex\\zones\\Metalfest\\JG_MF_TVScreen_D.dds"
                          : ghsh ? "tex\\zones\\Z_Amazon\\RMM_Jumbotron.dds"
                          : wt   ? "tex\\JumboTronScreen_D.dds"
                                 : nullptr;
  struct Written {
    const VenueRecipe* rc;
    std::string zone, tone_map;
    bool encore_stage, encore_post2, jumbotron;
  };
  std::vector<Written> written;
  int done = 0;
  for (const VenueRecipe& rc : recipes) {
    if (cancel && cancel->load()) throw Failure("cancelled");
    if (progress) progress(done, total);
    ++done;
    const std::string path = std::string("DATA/compressed/ZONES/") + rc.zone + ".pak.xen";
    auto raw = files.Read(path);
    if (!raw) {
      result.skipped.push_back(std::string(rc.zone) + ": not in the game's files");
      continue;
    }
    VenueOut v;
    try {
      v = ConvertVenue(rc, game_id, gh::Inflate(*raw), sh);
    } catch (const std::exception& e) {
      result.skipped.push_back(std::string(rc.zone) + ": " + e.what());
      continue;
    }
    std::ofstream f(zones_dir / (v.zone + ".pak.xen"), std::ios::binary);
    f.write(reinterpret_cast<const char*>(v.pak.data()), std::streamsize(v.pak.size()));
    if (!f) throw Failure(v.zone + " not written");
    result.bytes += v.pak.size();
    for (const std::string& n : v.notes) result.notes.push_back(v.zone + ": " + n);
    bool has_jumbotron = false;
    if (jumbotron) {
      const uint32_t k = gh::Key(jumbotron);
      const uint8_t word[4] = {uint8_t(k >> 24), uint8_t(k >> 16), uint8_t(k >> 8), uint8_t(k)};
      has_jumbotron = std::search(v.pak.begin(), v.pak.end(), word, word + 4) != v.pak.end();
    }
    written.push_back({&rc, v.zone, v.tone_map, v.encore_stage, v.encore_post2, has_jumbotron});
  }
  if (progress) progress(total, total);
  // The encores' sounds (GH5's and Band Hero's sixchannelfiles, GH Metallica's and GH Smash Hits' streamall; GH Van
  // Halen's encores have none), each by its zone's name in its own game, a renamed zone's stream under the zone's new
  // name (convert_ghsh.rename_encore_stream); then the definitions.
  std::vector<std::string> zones;
  std::map<std::string, std::string> renamed;
  for (const Written& w : written) {
    zones.push_back(w.rc->zone);
    if (w.rc->out_zone) renamed[Lower(w.rc->zone) + "_encore"] = Lower(w.rc->out_zone) + "_encore";
  }
  const char* bank = ghm || ghsh ? "DATA/STREAMS/streamall.fsb.xen"
                     : wt        ? nullptr
                                 : "DATA/streams/sixchannelfiles.fsb.xen";
  const std::vector<std::string> streams =
      bank ? WriteEncoreBank(files, bank, game_id, zones, out_dir, result.bytes, renamed) : std::vector<std::string>{};
  const std::set<std::string> with_stream(streams.begin(), streams.end());
  std::string defs = "# " + game_id + "'s venues, imported by the launcher from " + files.Describe() + "\n";
  for (const Written& w : written) {
    const VenueRecipe& rc = *w.rc;
    auto name = names.find(rc.title);
    defs += "\n[venue]\nid=" + std::string(rc.id) + "\nzone=" + w.zone + "\n";
    if (with_stream.count(Lower(w.zone) + "_encore")) {
      defs += "encore_stream=1\n";
      ++result.encores;
    }
    defs += "name=" + (name != names.end() ? name->second : w.zone) + "\n";
    if (rc.title_in_wor) defs += "title_qs=" + Hex8(rc.title) + "\n";
    defs += "game=" + game_id + "\n";
    if (wt) {
      // 6 peds in every crowd: WoR's own 6-ped config. Their look: the screen at 0.6 saturation (their
      // Default_TOD_Manager's), which their lightshows' coloured ambient lights were made for, and no tone map LUT.
      // World Tour has no saturation of its own (its Default_TOD_Manager none).
      defs += ghwt ? "crowd_config=crowd_config_nojiggle_1536_xenon\ntone_map=none\n"
                   : "crowd_config=crowd_config_nojiggle_1536_xenon\nsaturation=0.6\ntone_map=none\n";
    } else {
      defs += "crowd_config=crowd_config_nojiggle_2x_1536_xenon\n";
    }
    // GH Metallica's stages in the round (their LevelZones' in_the_round): its six round songs play on them there.
    if (ghm && (Lower(w.zone) == "z_meadowlands" || Lower(w.zone) == "z_forum")) defs += "in_the_round=1\n";
    if (rc.visualizer) defs += "visualizer=1\n";
    if (!w.tone_map.empty()) defs += "tone_map=" + w.tone_map + "\n";
    if (w.jumbotron) defs += std::string("jumbotron=") + jumbotron + "\n";
    defs += std::string("encore=") + (w.encore_stage ? "1" : "0") + "\n";
    if ((ghm || ghsh) && w.encore_post2) defs += "encore_flag=LS_ENCORE_POST2\n";
    ++result.venues;
  }
  std::ofstream f(zones_dir / ("imported_venues_" + game_id + ".txt"), std::ios::binary);
  f << defs;
  if (!f) throw Failure("the venues' definitions not written");
  result.bytes += defs.size();
}

}  // namespace launcher
