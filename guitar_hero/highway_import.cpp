// highway_import.h. The highways' list is each game's CAS_Highways_List (its qb.pab): the pak a highway is in, its
// texture's key and its name's text key, taken from the retail discs (GHWoRRecomp's
// local_docs/evidence/100_highways/gen_table.py); the pictures themselves are decoded from the player's files. Every
// highway is a 512 x 1024 DXT1 texture, opaque, drawn upright as the player sees it on the highway (the far end at the
// top), as the gallery's pictures are.

#include "highway_import.h"

#include <algorithm>
#include <cctype>
#include <cwctype>
#include <fstream>
#include <iterator>
#include <set>
#include <stdexcept>
#include <string>
#include <unordered_map>

#include "gh_formats.h"

namespace launcher {

namespace {

struct Highway {
  const char* pak;      // DATA/COMPRESSED/PAK/<pak>.pak.xen
  uint32_t texture;     // its texture's key in the pak's .tex
  uint32_t name;        // its name's text key (frontend_desc)
  bool world_tour;      // one of World Tour's, in GH Metallica and GH Van Halen alike (the same pixels)
  // A World Tour picture another game names otherwise (GH Smash Hits' "Tribal" is World Tour's "Rock"): World Tour's
  // English name, as GH Metallica's import writes it, so the gallery has it once.
  const char* world_tour_name = nullptr;
  // After its name: World Tour's own pictures GH Metallica / GH Van Halen file under the same names with other pixels
  // (their "GH World Tour - Punk" is another picture than World Tour's Punk).
  const char* suffix = nullptr;
};

// gen_table.py's output.
constexpr Highway kGhm[] = {
    {"highway_casey", 0x5999EC30, 0xDBE68323, true},
    {"highway_johnny", 0xF51D15EB, 0xC9E47D7E, true},
    {"highway_axel", 0xED67BBE0, 0x355B4E5C, true},
    {"highway_izzy", 0x1F4F0A99, 0x957AA1CF, true},
    {"highway_lars", 0x2C8153F7, 0xA5109883, true},
    {"highway_judy", 0xA177C495, 0x095E8089, true},
    {"highway_midori", 0x7A991572, 0x0EC9C808, true},
    {"highway_winston", 0xAB17610B, 0x105DB5EE, true},
    {"highway_stanger", 0xF5A4C1D0, 0xEA2C3D40, false},
    {"highway_lightning", 0x048C05B5, 0x5F48B8AF, false},
    {"highway_justice", 0xE75CFDD0, 0xA945757A, false},
    {"highway_puppets", 0x6E89ED96, 0xAA2A4580, false},
    {"highway_skulllogo", 0xABD315A3, 0x3F8A2035, false},
    {"highway_rob", 0xD6E8A2AF, 0xB4A76161, false},
    {"highway_kirk", 0x077A0FD4, 0x25EE9361, false},
    {"highway_larsu", 0xFAA9A123, 0x4163804C, false},
    {"highway_alt_james", 0x1EEF748E, 0xC1DA8E57, false},
    {"highway_alt_lars", 0xF27067A4, 0x4A36C65F, false},
    {"highway_alt_kirk", 0x9BCAFC99, 0x2EBBD572, false},
    {"highway_alt_rob", 0xB8D5A1EF, 0x937A57FC, false},
    {"highway_zombie_james", 0x994F7C88, 0xD31CE86C, false},
    {"highway_zombie_lars", 0x0123661E, 0x74D8161B, false},
    {"highway_zombie_kirk", 0x2AD83A3D, 0x10550536, false},
    {"highway_zombie_rob", 0x7632C650, 0x51827B69, false},
    {"highway_zach", 0x063CA5B1, 0x222D298A, false},
    {"highway_lemmy", 0x55176FC2, 0x89859EED, false},
    {"highway_king", 0xBB0C5E6C, 0x650C27C4, false},
    {"highway_black", 0x6510609D, 0x67EA72EE, true},
};
constexpr Highway kGhvh[] = {
    {"highway_casey", 0x5999EC30, 0xDBE68323, true},
    {"highway_johnny", 0xF51D15EB, 0xC9E47D7E, true},
    {"highway_axel", 0xED67BBE0, 0x355B4E5C, true},
    {"highway_izzy", 0x1F4F0A99, 0x957AA1CF, true},
    {"highway_lars", 0x2C8153F7, 0xA5109883, true},
    {"highway_judy", 0xA177C495, 0x095E8089, true},
    {"highway_midori", 0x7A991572, 0x0EC9C808, true},
    {"highway_winston", 0xAB17610B, 0x105DB5EE, true},
    {"highway_Alex_Van_Halen", 0xAC3BE752, 0xEBC2D90B, false},
    {"highway_Alex_Van_Halen2", 0xEB9B9D82, 0x70409561, false},
    {"highway_Alex_Van_Halen3", 0xD6FBB432, 0xBDC0FAF8, false},
    {"highway_Eddie_Van_Halen", 0x6C828DC4, 0xFD869F0B, false},
    {"highway_Eddie_Van_Halen2", 0x2B22F714, 0x30C9AC56, false},
    {"highway_Eddie_Van_Halen3", 0x1642DEA4, 0x087DB590, false},
    {"highway_Wolf_Van_Halen", 0xB8D99E55, 0xE5CFE2D7, false},
    {"highway_Wolf_Van_Halen2", 0xFF79E485, 0x86F26F09, false},
    {"highway_Wolf_Van_Halen3", 0xC219CD35, 0x29E8751C, false},
    {"highway_David_Lee_Roth", 0x1B62CD93, 0xA27C50DC, false},
    {"highway_David_Lee_Roth2", 0x5CC2B743, 0x68C00C8F, false},
    {"highway_David_Lee_Roth3", 0x61A29EF3, 0xE8A5176A, false},
    {"highway_black", 0x6510609D, 0x67EA72EE, true},
};

// GH Smash Hits' (GHWoRRecomp's local_docs/evidence/123_smash_hits/step1/gen_highways.py): 17 of its own and six of
// World Tour's under other names (its "Pop", "Glam", "Goth" and "Punk" are other pictures than World Tour's).
constexpr Highway kGhsh[] = {
    {"highway_amazon", 0x21A4E909, 0x25366231, false},
    {"highway_canyon", 0x3C3D5E06, 0x8C857C22, false},
    {"highway_icecap", 0x5807C851, 0x75B60C41, false},
    {"highway_greatwall", 0x4F56098F, 0xE2121460, false},
    {"highway_london", 0x202C5275, 0x5F90C2A5, false},
    {"highway_sphinx", 0x7D333E0B, 0x296CA2A6, false},
    {"highway_atlantis", 0xC6960F47, 0x6402CEBA, false},
    {"highway_quebec", 0x153CF900, 0xAC8B5EF4, false},
    {"highway_axel", 0xED67BBE0, 0x355B4E5C, true, "Metal"},
    {"highway_pop", 0xF7008834, 0x0EC9C808, false},
    {"highway_glam", 0x5DDE6FF7, 0x957AA1CF, false},
    {"highway_goth", 0x185EDDAE, 0x095E8089, false},
    {"highway_punk", 0x187ED2CB, 0xC9E47D7E, false},
    {"highway_tribal", 0x5999EC30, 0x89A1AC4A, true, "Rock"},
    {"highway_Flames", 0x5F53B140, 0x306E5EDB, false},
    {"highway_chains", 0x1F4F0A99, 0xEDB64CA6, true, "Glam"},
    {"highway_stars", 0x7A991572, 0x60C0AB75, true, "Pop"},
    {"highway_antiheroes", 0xF51D15EB, 0xFEB472AA, true, "Punk"},
    {"highway_spider", 0xA177C495, 0x74B6DE6D, true, "Goth"},
    {"highway_purplespider", 0xD9ED86CE, 0xFEBFEA0F, false},
    {"highway_grim", 0xEB7E0431, 0x6912EACB, false},
    {"highway_rockgod", 0x4EAF26A5, 0xB59468B2, false},
    {"highway_greenrockgod", 0xB8452F8D, 0x9EB93B71, false},
};

// Guitar Hero World Tour's (GHWoRRecomp's local_docs/evidence/168_wt_highways/gen_wt_highways.py): Rock, Metal and
// Black Metal are the pictures GH Metallica / GH Van Halen import as World Tour's; World Tour's own Punk, Glam, Goth,
// Pop and Clive Winston get " (2008)" after their names (Gustavo, 2026-12-17); its guests', Skeleton's and Rockubot's
// are new.
constexpr Highway kGhwt[] = {
    {"highway_casey", 0x5999EC30, 0xDBE68323, true, "Rock"},
    {"highway_johnny", 0xF51D15EB, 0xC9E47D7E, false, nullptr, " (2008)"},
    {"highway_axel", 0xED67BBE0, 0x355B4E5C, true, "Metal"},
    {"highway_izzy", 0x1F4F0A99, 0x957AA1CF, false, nullptr, " (2008)"},
    {"highway_lars", 0x2C8153F7, 0xA5109883, true, "Black Metal"},
    {"highway_judy", 0xA177C495, 0x095E8089, false, nullptr, " (2008)"},
    {"highway_midori", 0x7A991572, 0x0EC9C808, false, nullptr, " (2008)"},
    {"highway_barker", 0x9064E47F, 0x47B25033, false},
    {"highway_corgan", 0xEE2FB913, 0x86E5E72B, false},
    {"highway_hendrix", 0xD702FA72, 0x57FEF50B, false},
    {"highway_nugent", 0x7888FD67, 0xF25755CF, false},
    {"highway_sting", 0x3FB12791, 0xB254A71A, false},
    {"highway_winston", 0xAB17610B, 0xCCB97235, false, nullptr, " (2008)"},
    {"highway_wylde", 0xAD43D01A, 0x98FDBFD6, false},
    {"highway_skeleton", 0x6581720B, 0x998B2C00, false},
    {"highway_rockbot", 0xFD76517D, 0x3AB7A665, false},
};

// GH Aerosmith's four of its own (Gustavo, 2026-12-17; its other ten are GH III's: local_docs/evidence/168_aerosmith/
// highways.txt): each in its character's pak (models/guitarists/<x>_highway.tex), named as the character.
constexpr Highway kGha[] = {
    {"JoeP_1", 0xC72FEC05, 0, false, "Joe Perry"},
    {"BradW", 0x67FC7120, 0, false, "Brad Whitford"},
    {"TomH", 0xFD524335, 0, false, "Tom Hamilton"},
    {"DMC_1", 0x0587B7E8, 0, false, "DMC"},
};

std::span<const Highway> HighwaysOf(SourceGame game) {
  switch (game) {
    case SourceGame::kGhm:
      return kGhm;
    case SourceGame::kGhvh:
      return kGhvh;
    case SourceGame::kGhsh:
      return kGhsh;
    case SourceGame::kGhwt:
      return kGhwt;
    case SourceGame::kGha:
      return kGha;
    default:
      return {};
  }
}

// The pictures' names start with their game: short, as the gallery's tiles show them.
const char* LabelOf(SourceGame game, bool world_tour) {
  if (world_tour || game == SourceGame::kGhwt) return "GH World Tour";
  if (game == SourceGame::kGha) return "GH Aerosmith";
  return game == SourceGame::kGhm ? "GH Metallica" : game == SourceGame::kGhsh ? "GH Smash Hits" : "GH Van Halen";
}

std::string Utf8(const std::filesystem::path& p) {
  const std::u8string u = p.u8string();
  return std::string(u.begin(), u.end());
}

std::filesystem::path FromUtf8(const std::string& s) {
  return std::filesystem::path(std::u8string(reinterpret_cast<const char8_t*>(s.data()), s.size()));
}

// A name Windows takes as a file's: no <>:"/\|?* or control characters, no dot or space at the end.
std::string FileSafe(std::string name) {
  for (char& c : name) {
    if (static_cast<unsigned char>(c) < 32 || std::string_view("<>:\"/\\|?*").find(c) != std::string_view::npos) c = ' ';
  }
  while (!name.empty() && (name.back() == ' ' || name.back() == '.')) name.pop_back();
  return name;
}

// The pak's name read as words: "highway_Wolf_Van_Halen2" -> "Wolf Van Halen2" (a name the texts do not have).
std::string NameFromPak(std::string_view pak) {
  std::string s(pak.substr(pak.rfind("highway_") == 0 ? 8 : 0));
  std::replace(s.begin(), s.end(), '_', ' ');
  if (!s.empty()) s[0] = char(std::toupper(static_cast<unsigned char>(s[0])));
  return s;
}

constexpr const char* kList = "highways.txt";

}  // namespace

int HighwayCount(SourceGame game) { return int(HighwaysOf(game).size()); }

void ImportHighways(SourceGame game, const SourceFiles& files, const std::filesystem::path& folder,
                    const std::filesystem::path& work, const ImportTexts& texts, ImportResult& result,
                    const std::function<void(int, int)>& progress, const std::atomic<bool>* cancel) {
  const std::span<const Highway> list = HighwaysOf(game);
  if (list.empty()) return;
  std::filesystem::create_directories(folder);
  const std::filesystem::path where = std::filesystem::absolute(folder);
  const std::unordered_map<uint32_t, std::string> names = ReadGameTexts(files, texts.language);
  // World Tour's by their English names, which both games give alike (GH Van Halen's Spanish says "Gótico" where GH
  // Metallica's keeps "Goth"): one picture each whichever game wrote it.
  const std::unordered_map<uint32_t, std::string> english =
      texts.language == 1 ? std::unordered_map<uint32_t, std::string>{} : ReadGameTexts(files, 1);
  std::set<std::string> used;  // the names given, in lower case
  std::string listed = std::string("# The Highway gallery's pictures this pack's import wrote (Mods > Import's "
                                   "Highways)\n");
  int done = 0;
  for (const Highway& h : list) {
    if (cancel && cancel->load()) throw std::runtime_error("cancelled");
    if (progress) progress(done, int(list.size()));
    ++done;
    const auto raw = files.Read(std::string("DATA/COMPRESSED/PAK/") + h.pak + ".pak.xen");
    if (!raw) {
      result.skipped.push_back(std::string(h.pak) + ": not found");
      continue;
    }
    const std::vector<uint8_t> pak = gh::Inflate(*raw);
    gh::Image image;
    for (const gh::PakEntry& e : gh::PakEntries(pak)) {
      if (e.size < 16 || e.at + e.size > pak.size() || gh::BE32(pak, e.at) != 0xFACECAA7) continue;
      image = gh::DecodeTexture(std::span<const uint8_t>(pak).subspan(e.at, e.size), h.texture);
      if (!image.rgba.empty()) break;
    }
    if (image.rgba.empty()) {
      result.skipped.push_back(std::string(h.pak) + ": its texture not found or not decoded");
      continue;
    }
    const auto& texts_of = h.world_tour && texts.language != 1 ? english : names;
    const auto text = texts_of.find(h.name);
    std::string name = FileSafe(h.world_tour_name                                        ? h.world_tour_name
                                : text != texts_of.end() && !text->second.empty() ? text->second
                                                                                   : NameFromPak(h.pak));
    if (name.empty()) name = NameFromPak(h.pak);
    if (h.suffix) name += h.suffix;
    std::string file = std::string(LabelOf(game, h.world_tour)) + " - " + name;
    // Two of the game's highways named alike get a number.
    for (int n = 2;; ++n) {
      std::string lower = file;
      std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return char(std::tolower(c)); });
      if (used.insert(lower).second) break;
      file = std::string(LabelOf(game, h.world_tour)) + " - " + name + " " + std::to_string(n);
    }
    const std::vector<uint8_t> png = gh::EncodePng(image, /*opaque=*/true);
    if (png.empty()) {
      result.skipped.push_back(std::string(h.pak) + ": not encoded");
      continue;
    }
    const std::filesystem::path path = where / FromUtf8(file + ".png");
    {
      std::ofstream out(path, std::ios::binary);
      out.write(reinterpret_cast<const char*>(png.data()), std::streamsize(png.size()));
      if (!out) throw std::runtime_error("cannot write " + Utf8(path));
    }
    result.highway_files.push_back(path);
    ++result.highways;
    listed += Utf8(path) + "\n";
  }
  if (progress) progress(done, int(list.size()));
  std::ofstream out(work / kList, std::ios::binary);
  out.write(listed.data(), std::streamsize(listed.size()));
  if (!out) throw std::runtime_error("cannot write " + Utf8(work / kList));
}

std::vector<std::filesystem::path> ReadImportedHighways(const std::filesystem::path& pack_dir) {
  std::vector<std::filesystem::path> out;
  std::ifstream f(pack_dir / kList, std::ios::binary);
  std::string line;
  while (std::getline(f, line)) {
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
    if (line.empty() || line[0] == '#') continue;
    out.push_back(FromUtf8(line));
  }
  return out;
}

int RemoveHighwayPictures(const std::vector<std::filesystem::path>& pictures, const std::filesystem::path& mods_folder,
                          const std::filesystem::path& except_pack, const std::vector<std::filesystem::path>& keep) {
  auto same = [](const std::filesystem::path& a, const std::filesystem::path& b) {
    std::error_code ec;
    if (std::filesystem::exists(a, ec) && std::filesystem::exists(b, ec)) return std::filesystem::equivalent(a, b, ec);
    std::wstring x = a.lexically_normal().wstring(), y = b.lexically_normal().wstring();
    std::transform(x.begin(), x.end(), x.begin(), ::towlower);
    std::transform(y.begin(), y.end(), y.begin(), ::towlower);
    return x == y;
  };
  // What every other pack lists (GH Metallica's and GH Van Halen's share World Tour's).
  std::vector<std::filesystem::path> others = keep;
  std::error_code ec;
  for (const auto& entry : std::filesystem::directory_iterator(mods_folder, ec)) {
    if (!entry.is_directory(ec) || same(entry.path(), except_pack)) continue;
    const std::wstring folder = entry.path().filename().wstring();
    if (!folder.empty() && folder[0] == L'.') continue;  // a pack being written or removed
    for (std::filesystem::path& p : ReadImportedHighways(entry.path())) others.push_back(std::move(p));
  }
  int removed = 0;
  for (const std::filesystem::path& picture : pictures) {
    if (std::any_of(others.begin(), others.end(), [&](const std::filesystem::path& o) { return same(o, picture); })) {
      continue;
    }
    if (std::filesystem::remove(picture, ec)) ++removed;
  }
  return removed;
}

}  // namespace launcher
