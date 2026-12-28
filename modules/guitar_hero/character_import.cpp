// character_import.h. GH III's cast follows our build_gh3_cast.py
// (its prototype, checked in the game); character_import_test compares the two packs file by file.

#include "character_import.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <map>
#include <set>
#include <stdexcept>
#include <system_error>
#include <unordered_map>

#include "gh_formats.h"
#include "gh_models.h"
#include "gh_qb_files.h"
#include "hair_cloth.h"
#include "iso.h"
#include "highway_import.h"
#include "import_versions.h"
#include "song_import.h"
#include "venue_import.h"
#include "wtde_skin.h"
#include "xenos_tex.h"

namespace launcher {
namespace {

std::string Lower(std::string_view s) {
  std::string out(s);
  for (char& c : out) c = char(std::tolower(uint8_t(c)));
  std::replace(out.begin(), out.end(), '\\', '/');
  return out;
}

std::string Utf8(const std::filesystem::path& p) {
  const std::u8string u = p.u8string();
  return std::string(u.begin(), u.end());
}

// --- sources ----------------------------------------------------------------------------------------------------------

class Folder : public SourceFiles {
 public:
  explicit Folder(const std::filesystem::path& root) : root_(root) {
    // The game's DATA folder: at the root, or in an installed recomp's assets\.
    std::error_code ec;
    for (const std::filesystem::path& top : {root, root / "assets"}) {
      for (const auto& e : std::filesystem::directory_iterator(top, ec)) {
        if (e.is_directory(ec) && Lower(Utf8(e.path().filename())) == "data") data_ = e.path();
      }
      if (!data_.empty()) break;
    }
    if (data_.empty()) return;
    for (auto it = std::filesystem::recursive_directory_iterator(data_, ec);
         !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
      if (it->is_regular_file(ec)) {
        files_["data/" + Lower(Utf8(std::filesystem::relative(it->path(), data_, ec)))] = it->path();
      }
    }
  }
  bool Exists(std::string_view path) const override { return files_.count(Lower(path)) != 0; }
  std::optional<std::vector<uint8_t>> Read(std::string_view path) const override {
    auto it = files_.find(Lower(path));
    if (it == files_.end()) return std::nullopt;
    std::ifstream f(it->second, std::ios::binary);
    if (!f) return std::nullopt;
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
  }
  std::optional<std::vector<uint8_t>> ReadRange(std::string_view path, uint64_t offset, size_t size) const override {
    auto it = files_.find(Lower(path));
    if (it == files_.end()) return std::nullopt;
    std::ifstream f(it->second, std::ios::binary);
    std::vector<uint8_t> out(size);
    if (!f || !f.seekg(std::streamoff(offset)) || !f.read(reinterpret_cast<char*>(out.data()), std::streamsize(size))) {
      return std::nullopt;
    }
    return out;
  }
  std::string Describe() const override { return Utf8(root_); }

 private:
  std::filesystem::path root_, data_;
  std::unordered_map<std::string, std::filesystem::path> files_;
};

class Disc : public SourceFiles {
 public:
  explicit Disc(const std::filesystem::path& image) : path_(image) {
    if (iso::Read(image, image_) != iso::Status::kOk) return;
    for (size_t i = 0; i < image_.files.size(); ++i) files_[Lower(image_.files[i].path)] = i;
  }
  bool Exists(std::string_view path) const override { return files_.count(Lower(path)) != 0; }
  std::optional<std::vector<uint8_t>> Read(std::string_view path) const override {
    auto it = files_.find(Lower(path));
    std::vector<uint8_t> out;
    if (it == files_.end() || !iso::ReadFile(path_, image_.files[it->second], out)) return std::nullopt;
    return out;
  }
  std::optional<std::vector<uint8_t>> ReadRange(std::string_view path, uint64_t offset, size_t size) const override {
    auto it = files_.find(Lower(path));
    if (it == files_.end()) return std::nullopt;
    const iso::File& file = image_.files[it->second];
    if (offset + size > file.size) return std::nullopt;
    std::ifstream f(path_, std::ios::binary);
    std::vector<uint8_t> out(size);
    if (!f || !f.seekg(std::streamoff(file.offset + offset)) ||
        !f.read(reinterpret_cast<char*>(out.data()), std::streamsize(size))) {
      return std::nullopt;
    }
    return out;
  }
  std::string Describe() const override { return Utf8(path_); }

 private:
  std::filesystem::path path_;
  iso::Image image_;
  std::unordered_map<std::string, size_t> files_;
};

// A folder of mods (GHWT:DE's custom characters): every file by its path from the folder, listed.
class ModsFolder : public SourceFiles {
 public:
  explicit ModsFolder(const std::filesystem::path& root) : root_(root) {
    std::error_code ec;
    for (auto it = std::filesystem::recursive_directory_iterator(root, ec);
         !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
      if (it->is_regular_file(ec)) files_[Lower(Utf8(std::filesystem::relative(it->path(), root, ec)))] = it->path();
    }
  }
  bool Exists(std::string_view path) const override { return files_.count(Lower(path)) != 0; }
  std::optional<std::vector<uint8_t>> Read(std::string_view path) const override {
    auto it = files_.find(Lower(path));
    if (it == files_.end()) return std::nullopt;
    std::ifstream f(it->second, std::ios::binary);
    if (!f) return std::nullopt;
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
  }
  std::optional<std::vector<uint8_t>> ReadRange(std::string_view path, uint64_t offset, size_t size) const override {
    auto data = Read(path);
    if (!data || offset + size > data->size()) return std::nullopt;
    return std::vector<uint8_t>(data->begin() + std::ptrdiff_t(offset), data->begin() + std::ptrdiff_t(offset + size));
  }
  std::string Describe() const override { return Utf8(root_); }
  std::vector<std::string> List() const override {
    std::vector<std::string> out;
    for (const auto& [path, _] : files_) out.push_back(path);
    return out;
  }

 private:
  std::filesystem::path root_;
  std::map<std::string, std::filesystem::path> files_;
};

// --- GH III's cast (build_gh3_cast.py) --------------------------------------------------------------------------------

// WoR's presets a character can take its base ("like") from: its profile and its guitar / drummer skeletons' body
// (cas_pieces). The base gives the animation set (male / female), so only presets of the character's sex qualify; and
// only those every player has: a clone of an unlockable one stays out of the rocker list until that one is unlocked
// (GH3's Izzy, Slash, Morello and Ripper on Izzy's base were not listed, 2026-11-30).
struct WorPreset {
  const char* like;
  const char* body;
  bool female;
};
constexpr WorPreset kPresets[] = {
    {"GH_Rocker_Axel", "Axel_1", false},          {"GH_Rocker_Echo_Tesla", "2009_1", true},
    {"GH_Rocker_Austin_Tejas", "NewMale_1", false}, {"GH_Rocker_Casey", "Casey_1", true},
    {"GH_Rocker_Judy", "Judy_1", true},           {"GH_Rocker_Pandora", "Pandora_1", true},
    {"GH_Rocker_Lars", "Lars_1", false},          {"GH_Rocker_Johnny", "Johnny_1", false},
};

// GH III's playable characters: their paks' stem, their name, the twin in WoR when there is one.
struct Gh3Character {
  const char* who;
  const char* name;
  const char* twin;
  bool female;
};
constexpr Gh3Character kCast[] = {
    {"Axel", "Axel Steel", "GH_Rocker_Axel", false},
    {"Casey", "Casey Lynch", "GH_Rocker_Casey", true},
    {"Izzy", "Izzy Sparks", "GH_Rocker_Izzy", false},
    {"Johnny", "Johnny Napalm", "GH_Rocker_Johnny", false},
    {"Judy", "Judy Nails", "GH_Rocker_Judy", true},
    {"Lars", "Lars \xC3\x9Cmla\xC3\xBCt", "GH_Rocker_Lars", false},
    {"Midori", "Midori", nullptr, true},
    {"Xavier", "Xavier Stone", nullptr, false},
};
// The guests and the band: their pak, character id, name, outfit, GH III skeleton and sex. The band is GH III's
// singers, bassist and drummer, whom its menus never name: their paks and skeletons are those of the game's band_*
// profiles (models\Band\<pak>), the singers' skeleton 121 bones, the drummer's 100; a bone WoR has and they lack comes
// from the closest WoR preset (gh::BuildSkeleton).
struct Gh3Guest {
  const char* pak;
  const char* who;
  const char* name;
  int outfit;
  const char* skeleton;
  bool female = false;
  int colour = 1;                // its style (GH Aerosmith's looks by venue)
  const char* mesh = nullptr;    // its body's skin in the pak, when the pak holds others (Joe Perry's guitars)
};
constexpr Gh3Guest kGuests[] = {
    {"Slash_1", "Slash", "Slash", 1, "GH3_Guitarist_Slash"},
    {"Morello_1", "Morello", "Tom Morello", 1, "GH3_Guitarist_Morello"},
    {"RockGod_1", "RockGod", "God of Rock", 1, "GH3_Guitarist_RockGod"},
    {"Ripper_1", "Ripper", "Grim Ripper", 1, "GH3_Guitarist_Ripper"},
    {"Satan", "Lou", "Lou", 1, "GH3_Guitarist_Satan"},
    {"Satan_2", "Lou", "Lou", 2, "GH3_Guitarist_Satan"},
    {"Singer_Male", "SingerMale", "Male Singer", 1, "GH3_Singer_Male"},
    {"Singer_Female", "SingerFemale", "Female Singer", 1, "GH3_Singer_Female", true},
    {"Singer_Brett", "BretMichaels", "Bret Michaels", 1, "GH3_Singer_BretMichaels"},
    {"Bassist", "Bassist", "Bassist", 1, "GH3_Bassist"},
    {"Drummer", "Drummer", "Drummer", 1, "GH3_Drummer"},
};

// GH Aerosmith's: GH III's cast in 7 styles (Gustavo:
// styles 1-4 too, "puede haber personas que no tengan el GH3"), Lou in 4, then its own: Joe Perry, Brad Whitford, Tom
// Hamilton (each a style per venue era), DMC, Steven Tyler and Joey Kramer (band only, a look per venue), the rhythm
// guitarist and the generic band. Joe Perry's paks hold guitars beside his body: his skin by its mesh.
constexpr Gh3Guest kGhaGuests[] = {
    {"Satan", "Lou", "Lou", 1, "GH3_Guitarist_Satan"},
    {"Satan_color2", "Lou", "Lou", 1, "GH3_Guitarist_Satan", false, 2},
    {"Satan_color3", "Lou", "Lou", 1, "GH3_Guitarist_Satan", false, 3},
    {"Satan_color4", "Lou", "Lou", 1, "GH3_Guitarist_Satan", false, 4},
    {"Satan_2", "Lou", "Lou", 2, "GH3_Guitarist_Satan"},
    {"JoeP_1", "JoeP", "Joe Perry", 1, "GH3_Guitarist_JoeP", false, 1, "models\\guitarists\\JoePerry_1.skin"},
    {"JoeP_1_color2", "JoeP", "Joe Perry", 1, "GH3_Guitarist_JoeP", false, 2, "models\\guitarists\\JoePerry_nipmuc.skin"},
    {"JoeP_1_color3", "JoeP", "Joe Perry", 1, "GH3_Guitarist_JoeP", false, 3, "models\\guitarists\\JoePerry_maxkc.skin"},
    {"JoeP_1_color4", "JoeP", "Joe Perry", 1, "GH3_Guitarist_JoeP", false, 4, "models\\guitarists\\JoePerry_orpheum.skin"},
    {"JoeP_1_color5", "JoeP", "Joe Perry", 1, "GH3_Guitarist_JoeP", false, 5, "models\\guitarists\\JoePerry_Nine_Lives.skin"},
    {"JoeP_1_color6", "JoeP", "Joe Perry", 1, "GH3_Guitarist_JoeP", false, 6, "models\\guitarists\\JoePerry_JPPlay.skin"},
    {"JoeP_2", "JoeP", "Joe Perry", 2, "GH3_Guitarist_JoeP", false, 1, "models\\guitarists\\JoePerry_1.skin"},
    {"BradW", "BradW", "Brad Whitford", 1, "GH3_guitarist_BradW"},
    {"BradW_1_color2", "BradW", "Brad Whitford", 1, "GH3_guitarist_BradW", false, 2},
    {"BradW_1_color3", "BradW", "Brad Whitford", 1, "GH3_guitarist_BradW", false, 3},
    {"BradW_1_color4", "BradW", "Brad Whitford", 1, "GH3_guitarist_BradW", false, 4},
    {"BradW_1_color5", "BradW", "Brad Whitford", 1, "GH3_guitarist_BradW", false, 5},
    {"BradW_1_color6", "BradW", "Brad Whitford", 1, "GH3_guitarist_BradW", false, 6},
    {"TomH", "TomH", "Tom Hamilton", 1, "GH3_Bassist_TomH"},
    {"TomH_1_color2", "TomH", "Tom Hamilton", 1, "GH3_Bassist_TomH", false, 2},
    {"TomH_1_color3", "TomH", "Tom Hamilton", 1, "GH3_Bassist_TomH", false, 3},
    {"TomH_1_color4", "TomH", "Tom Hamilton", 1, "GH3_Bassist_TomH", false, 4},
    {"TomH_1_color5", "TomH", "Tom Hamilton", 1, "GH3_Bassist_TomH", false, 5},
    {"TomH_1_color6", "TomH", "Tom Hamilton", 1, "GH3_Bassist_TomH", false, 6},
    {"DMC_1", "DMC", "DMC", 1, "GH3_Guitarist_DMC"},
    {"Aero_Singer", "Steven", "Steven Tyler", 1, "GH3_Singer_StevenTyler"},
    {"Aero_Singer_Nipmuc", "Steven", "Steven Tyler", 1, "GH3_Singer_StevenTyler", false, 2},
    {"Aero_Singer_MaxKC", "Steven", "Steven Tyler", 1, "GH3_Singer_StevenTyler", false, 3},
    {"Aero_Singer_Orpheum", "Steven", "Steven Tyler", 1, "GH3_Singer_StevenTyler", false, 4},
    {"Aero_Singer_Nine_Lives", "Steven", "Steven Tyler", 1, "GH3_Singer_StevenTyler", false, 5},
    {"Aero_Singer_JPPlay", "Steven", "Steven Tyler", 1, "GH3_Singer_StevenTyler", false, 6},
    {"Aero_Drummer", "Joey", "Joey Kramer", 1, "GH3_Drummer_joeyK"},
    {"Aero_Drummer_Nipmuc", "Joey", "Joey Kramer", 1, "GH3_Drummer_joeyK", false, 2},
    {"Aero_Drummer_MaxKC", "Joey", "Joey Kramer", 1, "GH3_Drummer_joeyK", false, 3},
    {"Aero_Drummer_Orpheum", "Joey", "Joey Kramer", 1, "GH3_Drummer_joeyK", false, 4},
    {"Aero_Drummer_Nine_Lives", "Joey", "Joey Kramer", 1, "GH3_Drummer_joeyK", false, 5},
    {"Aero_Drummer_JPPlay", "Joey", "Joey Kramer", 1, "GH3_Drummer_joeyK", false, 6},
    {"Rhythm", "Rhythm", "Rhythm Guitarist", 1, "GH3_guitarist_rhythm"},
    {"Singer_Male", "SingerMale", "Male Singer", 1, "GH3_Singer_Male"},
    {"Singer_Female", "SingerFemale", "Female Singer", 1, "GH3_Singer_Female", true},
    {"Bassist", "Bassist", "Bassist", 1, "GH3_Bassist"},
    {"Drummer", "Drummer", "Drummer", 1, "GH3_Drummer"},
};

// A GH III-era game: GH III or GH Aerosmith (the same formats).
struct Gh3Game {
  const char* id;        // "gh3", "gha"
  const char* prefix;    // "GH3", "GHA": ids, paths
  const char* short_name;
  int styles;            // the cast's styles an outfit
  std::span<const Gh3Guest> guests;
};
constexpr Gh3Game kGh3Game{"gh3", "GH3", "GH III", 4, kGuests};
constexpr Gh3Game kGhaGame{"gha", "GHA", "GH Aerosmith", 7, kGhaGuests};

// The drum sticks' bones: Bone_Guitar_Body (left), Bone_Guitar_Fret_Pos (right).
constexpr uint32_t kStickLeft = 0x3BB7EE74, kStickRight = 0x00D7DF90;

constexpr const char* kPakDir = "DATA/COMPRESSED/PAK/";
constexpr const char* kZones = "DATA/COMPRESSED/ZONES/global.pak.xen";

struct Job {
  std::string pak;  // its path in the source
  std::string who, name, skeleton;
  const char* twin;
  bool female;
  int outfit, colour;
  std::string mesh;  // its body's skin, when its pak holds others
};

std::vector<Job> Gh3Jobs(const SourceFiles& files, const Gh3Game& game) {
  std::vector<Job> jobs;
  for (const Gh3Character& c : kCast) {
    for (int outfit = 1; outfit <= 2; ++outfit) {
      const std::string skeleton =
          std::string("GH3_Guitarist_") + c.who + (outfit == 1 ? "" : "_2");
      for (int colour = 1; colour <= game.styles; ++colour) {
        const std::string stem =
            std::string(c.who) + "_" + std::to_string(outfit) + (colour == 1 ? "" : "_color" + std::to_string(colour));
        const std::string pak = kPakDir + stem + ".pak.xen";
        if (files.Exists(pak)) jobs.push_back({pak, c.who, c.name, skeleton, c.twin, c.female, outfit, colour});
      }
    }
  }
  for (const Gh3Guest& g : game.guests) {
    const std::string pak = std::string(kPakDir) + g.pak + ".pak.xen";
    if (files.Exists(pak)) {
      jobs.push_back({pak, g.who, g.name, g.skeleton, nullptr, g.female, g.outfit, g.colour, g.mesh ? g.mesh : ""});
    }
  }
  return jobs;
}

// A character pak's skin (the one of `mesh` when given, else the last) and texture dictionary (the largest).
void SkinAndTex(const std::vector<uint8_t>& pak, std::vector<uint8_t>& skin, std::vector<uint8_t>& tex,
                const std::string& mesh = {}) {
  const uint32_t kSkin = gh::Key(".skin"), kTex = gh::Key(".tex");
  const uint32_t want = mesh.empty() ? 0 : gh::Key(mesh);
  bool named = false;
  for (const gh::PakEntry& e : gh::PakEntries(pak)) {
    if (e.kind == kSkin && !named) {
      skin.assign(pak.begin() + e.at, pak.begin() + e.at + e.size);
      named = want && e.full == want;
    }
    if (e.kind == kTex && e.size > tex.size()) tex.assign(pak.begin() + e.at, pak.begin() + e.at + e.size);
  }
}

double Distance(const gh::Skeleton& a, const gh::Skeleton& b) {
  const auto pa = gh::BindPositions(a), pb = gh::BindPositions(b);
  double sum = 0;
  int n = 0;
  for (uint32_t name : a.names) {
    auto ia = pa.find(name), ib = pb.find(name);
    if (ib == pb.end()) continue;
    double d = 0;
    for (int k = 0; k < 3; ++k) d += (ia->second[k] - ib->second[k]) * (ia->second[k] - ib->second[k]);
    sum += d;
    ++n;
  }
  return n ? sum / n : INFINITY;
}

std::string Fixed6(const std::array<double, 3>& v) {
  char s[96];
  std::snprintf(s, sizeof s, "%.6f,%.6f,%.6f", v[0], v[1], v[2]);
  return s;
}

std::string LowerAscii(std::string s) {
  for (char& c : s) c = char(std::tolower(uint8_t(c)));
  return s;
}

// `text` cut at each `separator`, empty pieces left out.
std::vector<std::string> Split(std::string_view text, char separator) {
  std::vector<std::string> out;
  size_t start = 0;
  while (start <= text.size()) {
    size_t end = text.find(separator, start);
    if (end == std::string_view::npos) end = text.size();
    if (end > start) out.emplace_back(text.substr(start, end - start));
    start = end + 1;
  }
  return out;
}

struct Failure : std::runtime_error {
  using std::runtime_error::runtime_error;
};

std::vector<uint8_t> ArchiveFile(const std::vector<gh::ArchiveReader>& archives, const std::string& path) {
  for (const gh::ArchiveReader& a : archives) {
    if (auto data = a.Read(path)) return *data;
  }
  throw Failure("WoR's " + path + " not found in its archives");
}

void WriteFile(const std::filesystem::path& path, std::string_view text) {
  std::ofstream f(path, std::ios::binary);
  f.write(text.data(), std::streamsize(text.size()));
  if (!f) throw Failure("cannot write " + Utf8(path));
}

// WoR's own skeletons the characters are built against: each preset's guitar and drummer skeleton, and the generic
// drummer's bind pose (the sticks' rule).
struct WorRefs {
  struct Reference {
    std::vector<uint8_t> guitar, drummer;
    gh::Skeleton skeleton;
  };
  std::map<std::string, Reference> presets;
  std::map<uint32_t, std::array<double, 3>> male;

  explicit WorRefs(const std::filesystem::path& wor_archives) {
    std::vector<gh::ArchiveReader> archives(2);
    if (!archives[0].Open(wor_archives / "cas_pieces.pak.xen", wor_archives / "cas_pieces.pab.xen") ||
        !archives[1].Open(wor_archives / "cas_globalarchive.pak.xen", wor_archives / "cas_globalarchive.pab.xen")) {
      throw Failure("WoR's cas_pieces / cas_globalarchive not found in " + Utf8(wor_archives));
    }
    for (const WorPreset& p : kPresets) {
      Reference r;
      r.guitar = ArchiveFile(archives, std::string("skeletons\\GH_Rocker_") + p.body + ".ske");
      r.drummer = ArchiveFile(archives, std::string("skeletons\\GH_Drummer_") + p.body + ".ske");
      r.skeleton = gh::ReadSkeleton(r.guitar);
      presets[p.like] = std::move(r);
    }
    male = gh::BindPositions(gh::ReadSkeleton(ArchiveFile(archives, "skeletons\\GH_Drummer_Male.ske")));
  }

  // The preset of the character's sex whose skeleton is closest (the first on a tie, in kPresets' order).
  std::string ClosestLike(const gh::Skeleton& s, bool female) const {
    std::string like;
    double best = INFINITY;
    for (const WorPreset& p : kPresets) {
      if (p.female != female) continue;
      const double d = Distance(s, presets.at(p.like).skeleton);
      if (like.empty() || d < best) {
        like = p.like;
        best = d;
      }
    }
    return like;
  }
};

// A character's WoR guitar and drummer skeletons (WoR's names, parents and instrument bones from its like body's,
// the rest where the character has them) and its drum sticks' offsets by the game's rule: the drummer skeleton's
// bones minus GH_Drummer_Male's, z negated.
struct Skeletons {
  std::vector<uint8_t> guitar, drummer;
  std::array<double, 3> left, right;
};
Skeletons BuildSkeletons(const WorRefs& refs, const std::string& like, const gh::Skeleton& character) {
  const WorRefs::Reference& ref = refs.presets.at(like);
  const std::set<uint32_t> inst = gh::InstrumentBones(ref.guitar, ref.drummer);
  Skeletons out;
  out.guitar = gh::BuildSkeleton(character, ref.guitar, inst);
  out.drummer = gh::BuildSkeleton(character, ref.drummer, inst);
  const auto ours = gh::BindPositions(gh::ReadSkeleton(out.drummer));
  for (int k = 0; k < 3; ++k) {
    const double flip = k == 2 ? -1.0 : 1.0;
    out.left[k] = (ours.at(kStickLeft)[k] - refs.male.at(kStickLeft)[k]) * flip;
    out.right[k] = (ours.at(kStickRight)[k] - refs.male.at(kStickRight)[k]) * flip;
  }
  return out;
}

// The pack's three files: pak\archive\cas_imported_<game>.pak.xen (the index), .pab.xen (written as the files
// come) and .txt (the definitions).
class PackWriter {
 public:
  PackWriter(const std::filesystem::path& out_dir, const std::string& game)
      : dir_(out_dir / "files" / "data" / "pak" / "archive"), stem_("cas_imported_" + game) {
    std::filesystem::create_directories(dir_);
    pab_.open(dir_ / (stem_ + ".pab.xen"), std::ios::binary);
    if (!pab_) throw Failure("cannot write " + Utf8(dir_ / (stem_ + ".pab.xen")));
    archive_ = std::make_unique<gh::ArchiveWriter>(pab_);
  }
  gh::ArchiveWriter& archive() { return *archive_; }
  std::string defs;

  // One block of the definitions: [character] or the instruments' [instrument] / [instrument_preset].
  void Define(const std::vector<std::pair<std::string, std::string>>& fields, const char* section = "character") {
    defs += std::string("[") + section + "]\n";
    for (const auto& [k, v] : fields) defs += k + "=" + v + "\n";
    defs += "\n";
  }

  uint64_t Finish() {
    pab_.close();
    if (!pab_) throw Failure("cannot write " + Utf8(dir_ / (stem_ + ".pab.xen")));
    const std::vector<uint8_t> index = archive_->Index();
    WriteFile(dir_ / (stem_ + ".pak.xen"), std::string_view(reinterpret_cast<const char*>(index.data()), index.size()));
    WriteFile(dir_ / (stem_ + ".txt"), defs);
    return archive_->data_size() + index.size() + defs.size();
  }

 private:
  std::filesystem::path dir_;
  std::string stem_;
  std::ofstream pab_;
  std::unique_ptr<gh::ArchiveWriter> archive_;
};

// --- the textures a look's materials name ------------------------------------------------------------------------------

// A look's skin may name textures its own .tex does not hold: its game's shared ones, which that game keeps loaded
// (DATA/COMPRESSED/PAK/global_model_tex, ZONES/global). GH Smash Hits' Mario Greendale wears its create-a-rocker male
// skin, whose normal map DC8B816A is in Smash Hits' global_model_tex but not in WoR's: WoR left that texture null and
// its light-volume pass read it, a crash at the main menu whenever he was in the band (GHWoRRecomp, 2026-12-08). Each
// look's .tex gets the textures neither it nor WoR's own resident dictionaries hold, from its game's shared ones; a
// texture found in none of them is noted (the launcher's log).
constexpr const char* kSharedTexturePaks[] = {"DATA/COMPRESSED/PAK/global_model_tex", "DATA/COMPRESSED/ZONES/global"};

std::string Hex8(uint32_t v) {
  char s[16];
  std::snprintf(s, sizeof s, "%08X", v);
  return s;
}

// A pak's .tex files, unwrapped: its own files, or its .pab's when it has one (the World Tour-era games' ZONES/global).
std::vector<std::vector<uint8_t>> PakTextures(std::span<const uint8_t> pak, const std::vector<uint8_t>* pab) {
  std::vector<std::vector<uint8_t>> out;
  const uint32_t kTex = gh::Key(".tex");
  if (pab) {
    for (const ghqb::Entry& e : ghqb::ReadSplitPak(pak, *pab)) {
      if (e.kind == kTex) out.push_back(gh::Unwrap(e.data));
    }
  } else {
    for (const gh::PakEntry& e : gh::PakEntries(pak)) {
      if (e.kind == kTex) out.push_back(gh::Unwrap(pak.subspan(e.at, e.size)));
    }
  }
  return out;
}

std::optional<std::vector<uint8_t>> ReadWhole(const std::filesystem::path& path) {
  std::ifstream f(path, std::ios::binary);
  if (!f) return std::nullopt;
  return std::vector<uint8_t>(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
}

class SharedTextures {
 public:
  // `wor_archives`: WoR's pak\archive (its resident dictionaries in ..\..\compressed).
  SharedTextures(const SourceFiles& files, const std::filesystem::path& wor_archives, ImportResult& result) {
    const std::filesystem::path compressed = wor_archives.parent_path().parent_path() / "compressed";
    for (const std::filesystem::path& pak :
         {compressed / "PAK" / "global_model_tex.pak.xen", compressed / "ZONES" / "global.pak.xen"}) {
      try {
        const auto raw = ReadWhole(pak);
        if (!raw) throw std::runtime_error("not found");
        for (const std::vector<uint8_t>& tex : PakTextures(gh::Inflate(*raw), nullptr)) {
          for (uint32_t key : gh::TexKeys(tex)) wor_.insert(key);
        }
      } catch (const std::runtime_error& e) {
        result.notes.push_back("WoR's " + Utf8(pak) + ": " + e.what() + " (its textures counted as missing)");
      }
    }
    for (const char* stem : kSharedTexturePaks) {
      try {
        const auto pak = files.Read(std::string(stem) + ".pak.xen");
        if (!pak) continue;
        const auto pab_raw = files.Read(std::string(stem) + ".pab.xen");
        const std::vector<uint8_t> pab = pab_raw ? gh::Inflate(*pab_raw) : std::vector<uint8_t>();
        for (std::vector<uint8_t>& tex : PakTextures(gh::Inflate(*pak), pab_raw ? &pab : nullptr)) {
          const std::vector<uint32_t> keys = gh::TexKeys(tex);
          for (uint32_t key : keys) where_.emplace(key, dicts_.size());
          dicts_.push_back(std::move(tex));
        }
      } catch (const std::runtime_error& e) {
        result.notes.push_back(std::string(stem) + ": " + e.what() + " (its shared textures not read)");
      }
    }
  }

  // `tex` with the textures `skin`'s materials name that neither it nor WoR's resident dictionaries hold, from the
  // game's shared ones; each one added, not added or found nowhere noted under `look`.
  std::vector<uint8_t> Complete(const std::string& look, std::span<const uint8_t> skin,
                                std::vector<uint8_t> tex, ImportResult& result) const {
    std::string added, failed, missing;
    try {
      const std::vector<uint32_t> own = gh::TexKeys(tex);
      for (uint32_t key : gh::SkinTextureKeys(skin)) {
        if (std::find(own.begin(), own.end(), key) != own.end() || wor_.count(key)) continue;
        auto it = where_.find(key);
        if (it == where_.end()) {
          missing += (missing.empty() ? "" : ", ") + Hex8(key);
          continue;
        }
        try {
          tex = gh::TexWithTexture(tex, dicts_[it->second], key);
          added += (added.empty() ? "" : ", ") + Hex8(key);
        } catch (const std::runtime_error& e) {
          failed += (failed.empty() ? "" : ", ") + Hex8(key) + " (" + e.what() + ")";
        }
      }
    } catch (const std::runtime_error& e) {
      result.notes.push_back(look + ": its materials' textures not checked: " + e.what());
    }
    if (!added.empty()) result.notes.push_back(look + ": its game's shared textures added to its .tex: " + added);
    if (!failed.empty()) result.notes.push_back(look + ": its game's shared textures not added: " + failed);
    if (!missing.empty()) {
      result.notes.push_back(look + ": textures its materials name found in neither its .tex, WoR's nor its game's "
                                    "shared ones (drawn without them): " + missing);
    }
    return tex;
  }

 private:
  std::set<uint32_t> wor_;                      // WoR's resident textures
  std::vector<std::vector<uint8_t>> dicts_;     // the game's shared dictionaries
  std::unordered_map<uint32_t, size_t> where_;  // a texture -> the first of them that holds it
};

std::vector<std::string> FitWtdeTextures(std::vector<gh::TexLevels>& textures, const std::set<uint32_t>& protect);

// A look's texture dictionary within CAS_Full_Body's budget (7,850 KB): as it is when
// under it, else every texture decoded and made DXT again with its mips (gh::PictureToDxt), then GHWT:DE's rule
// (FitWtdeTextures: the largest a level down until it fits). Two of GH Aerosmith's Steven Tyler looks (8,168 KB).
std::vector<uint8_t> TexWithinBudget(std::vector<uint8_t> tex, const std::string& what, ImportResult& result) {
  constexpr size_t kBudget = 7850 * 1024;
  if (tex.size() <= kBudget) return tex;
  std::vector<gh::TexLevels> textures;
  for (uint32_t key : gh::TexKeys(tex)) {
    const gh::Image image = gh::DecodeTexture(tex, key);
    if (image.rgba.empty() || image.width < 4 || image.height < 4) {
      // A format not decoded here (DXN normal maps): as it is.
      if (auto raw = gh::RawTexture(tex, key)) {
        textures.push_back(std::move(*raw));
      } else {
        result.notes.push_back(what + ": texture " + Hex8(key) + " not read (drawn without it)");
      }
      continue;
    }
    gh::TexLevels t = gh::PictureToDxt(image.rgba, image.width, image.height);
    t.key = key;
    textures.push_back(std::move(t));
  }
  std::vector<std::string> changed = FitWtdeTextures(textures, {});
  std::vector<uint8_t> out = gh::XenosDictionary(textures);
  // The whole file within it (its headers and pages too): the largest texture with levels to spare a level down more.
  while (out.size() > kBudget) {
    gh::TexLevels* best = nullptr;
    for (gh::TexLevels& t : textures) {
      if (t.levels.size() > 1 && (!best || t.Bytes() > best->Bytes())) best = &t;
    }
    if (!best) break;
    char text[96];
    std::snprintf(text, sizeof text, "%08X %dx%d->%dx%d", best->key, best->width, best->height,
                  std::max(best->width >> 1, 1), std::max(best->height >> 1, 1));
    changed.push_back(text);
    best->width = std::max(best->width >> 1, 1);
    best->height = std::max(best->height >> 1, 1);
    best->levels.erase(best->levels.begin());
    out = gh::XenosDictionary(textures);
  }
  std::string list;
  for (const std::string& c : changed) list += (list.empty() ? "" : ", ") + c;
  result.notes.push_back(what + ": textures over the budget (" + std::to_string(tex.size() / 1024) + " KB), now " +
                         std::to_string(out.size() / 1024) + " KB" + (list.empty() ? "" : ": " + list));
  return out;
}

ImportResult ImportGh3(const SourceFiles& files, const std::filesystem::path& wor_archives,
                       const std::filesystem::path& out_dir, const ImportTexts& texts,
                       const std::function<void(int, int)>& progress, const std::atomic<bool>* cancel,
                       const Gh3Game& game = kGh3Game) {
  ImportResult result;
  const std::string prefix = game.prefix, short_name = game.short_name, id = game.id;
  // The game's skeletons (zones\global), by their name's key.
  const auto zones = files.Read(kZones);
  if (!zones) throw Failure(short_name + "'s DATA/COMPRESSED/ZONES/global.pak.xen not found");
  std::vector<uint8_t> global = gh::Inflate(*zones);
  if (const auto pab = files.Read("DATA/COMPRESSED/ZONES/global.pab.xen")) {
    const std::vector<uint8_t> more = gh::Inflate(*pab);
    global.insert(global.end(), more.begin(), more.end());
  }
  std::unordered_map<uint32_t, std::vector<uint8_t>> gh3_skeletons;
  const uint32_t kSke = gh::Key(".ske");
  for (const gh::PakEntry& e : gh::PakEntries(global)) {
    if (e.kind == kSke && e.size >= 0x30) {
      gh3_skeletons[e.name].assign(global.begin() + e.at, global.begin() + e.at + e.size);
    }
  }
  const WorRefs refs(wor_archives);
  const SharedTextures shared(files, wor_archives, result);
  const std::vector<Job> jobs = Gh3Jobs(files, game);
  if (jobs.empty()) throw Failure("no " + short_name + " character found in " + files.Describe());
  PackWriter pack(out_dir, id);
  pack.defs = "# " + short_name + "'s cast, imported by the launcher from " + files.Describe() + "\n\n";
  struct Done {
    std::string rocker, drum, like;
    std::array<double, 3> left, right;
  };
  std::map<std::pair<std::string, int>, Done> skeletons_done;
  int done = 0;
  for (const Job& job : jobs) {
    if (cancel && cancel->load()) throw Failure("cancelled");
    if (progress) progress(done, int(jobs.size()));
    ++done;
    const std::string stem = std::filesystem::path(job.pak).filename().string();
    auto gsk = gh3_skeletons.find(gh::Key(job.skeleton));
    if (gsk == gh3_skeletons.end()) {
      result.skipped.push_back(stem + ": no " + short_name + " skeleton " + job.skeleton);
      continue;
    }
    const gh::Skeleton gskel = gh::ReadSkeleton(gsk->second);
    const std::string like =
        job.twin && refs.presets.count(job.twin) ? std::string(job.twin) : refs.ClosestLike(gskel, job.female);
    const std::string base = job.who + "_" + std::to_string(job.outfit) +
                             (job.colour == 1 ? "" : "_c" + std::to_string(job.colour));
    const auto pak = files.Read(job.pak);
    std::vector<uint8_t> skin, tex;
    if (pak) SkinAndTex(gh::Inflate(*pak), skin, tex, job.mesh);
    if (skin.empty() || tex.empty()) {
      result.skipped.push_back(stem + ": no skin or texture in its pak");
      continue;
    }
    std::vector<uint8_t> wor_skin;
    try {
      wor_skin = gh::Gh5SkinToWor(
          gh::Gh3SkinToGh5(skin, gskel, refs.presets.at(like).skeleton.names, gh::Key(base)));
    } catch (const std::runtime_error& e) {
      result.skipped.push_back(stem + ": " + e.what());
      continue;
    }
    const std::string mesh = "models\\" + prefix + "\\" + job.who + "\\" + base;
    pack.archive().Add(mesh + ".skin", wor_skin);
    pack.archive().Add(mesh + ".tex", TexWithinBudget(shared.Complete(prefix + "_" + base, wor_skin, std::move(tex), result),
                                                      prefix + "_" + base, result));
    const auto key = std::make_pair(job.who, job.outfit);
    if (!skeletons_done.count(key)) {
      const Skeletons sk = BuildSkeletons(refs, like, gskel);
      Done d;
      d.rocker = "skeletons\\" + prefix + "_Rocker_" + job.who + "_" + std::to_string(job.outfit);
      d.drum = "skeletons\\" + prefix + "_Drummer_" + job.who + "_" + std::to_string(job.outfit);
      pack.archive().Add(d.rocker + ".ske", sk.guitar);
      pack.archive().Add(d.drum + ".ske", sk.drummer);
      d.left = sk.left;
      d.right = sk.right;
      d.like = like;
      skeletons_done[key] = d;
    }
    const Done& d = skeletons_done[key];
    const std::string variant =
        texts.outfit + " " + std::to_string(job.outfit) +
        (job.colour == 1 ? "" : " \xC2\xB7 " + texts.style + " " + std::to_string(job.colour));
    const std::string who_lower = LowerAscii(job.who);
    pack.Define({{"id", prefix + "_" + base},
                 {"name", job.name + " (" + short_name + ", " + variant + ")"},
                 {"mesh", mesh},
                 {"body_skeleton", d.rocker},
                 {"body_skeleton2", d.drum},
                 {"skeleton_id", LowerAscii(prefix) + "_rocker_" + who_lower + "_" + std::to_string(job.outfit)},
                 {"stick_left", Fixed6(d.left)},
                 {"stick_right", Fixed6(d.right)},
                 {"like", d.like},
                 {"game", id},
                 {"group", who_lower},
                 {"group_name", job.name},
                 {"variant", variant}});
    ++result.characters;
  }
  if (progress) progress(done, int(jobs.size()));
  // Its guests in their songs of other games (Mods > Characters' guest row), by
  // WoR's name of the song: Tom Morello the guitarist of Rage Against The Machine's Killing In The Name (Smash Hits),
  // Bret Michaels the singer of Poison's Nothin' But A Good Time (Smash Hits) and Every Rose Has Its Thorn (Band Hero).
  struct Gh3GuestSong {
    const char* song;
    const char* look;
    const char* position;
  };
  static constexpr Gh3GuestSong kGh3GuestSongs[] = {
      {"dlc420", "GH3_Morello_1", "guitarist"},
      {"dlc429", "GH3_BretMichaels_1", "vocalist"},
      {"dlc616", "GH3_BretMichaels_1", "vocalist"},
  };
  // GH Aerosmith's band in WoR's Aerosmith songs (Back In The Saddle, Kings and Queens, Rag Doll, Love in an Elevator,
  // Livin' on the Edge) and Joe Perry in his Mercy: Joe the guitarist, Tom the bassist, Joey the drummer, Steven the
  // singer (Brad has no place: WoR's bands are four).
  struct Gh3BandSong {
    const char* song;
    const char* guitarist;
    const char* bassist;
    const char* drummer;
    const char* vocalist;
  };
  static constexpr Gh3BandSong kGhaBandSongs[] = {
      {"dlc401", "GHA_JoeP_1", "GHA_TomH_1", "GHA_Joey_1", "GHA_Steven_1"},
      {"dlc1084", "GHA_JoeP_1", "GHA_TomH_1", "GHA_Joey_1", "GHA_Steven_1"},
      {"dlc1226", "GHA_JoeP_1", "GHA_TomH_1", "GHA_Joey_1", "GHA_Steven_1"},
      {"dlc1227", "GHA_JoeP_1", "GHA_TomH_1", "GHA_Joey_1", "GHA_Steven_1"},
      {"dlc1228", "GHA_JoeP_1", "GHA_TomH_1", "GHA_Joey_1", "GHA_Steven_1"},
      {"dlc1064", "GHA_JoeP_1", "", "", ""},
  };
  auto converted = [&](const char* look) {
    return *look && pack.defs.find(std::string("id=") + look + "\n") != std::string::npos;
  };
  if (id == "gh3") {
    for (const Gh3GuestSong& g : kGh3GuestSongs) {
      if (!converted(g.look)) continue;
      std::vector<std::pair<std::string, std::string>> fields = {{"source_song", g.song}, {"song", g.song},
                                                                 {"band", "none"}};
      for (const char* position : {"guitarist", "bassist", "drummer", "vocalist"}) {
        fields.emplace_back(position, std::string_view(position) == g.position ? g.look : "");
      }
      fields.emplace_back("guest", "1");
      pack.Define(fields, "song");
    }
  } else {
    for (const Gh3BandSong& g : kGhaBandSongs) {
      std::vector<std::pair<std::string, std::string>> fields = {{"source_song", g.song}, {"song", g.song},
                                                                 {"band", "none"}};
      bool any = false;
      for (const auto& [position, look] : {std::pair{"guitarist", g.guitarist}, std::pair{"bassist", g.bassist},
                                           std::pair{"drummer", g.drummer}, std::pair{"vocalist", g.vocalist}}) {
        const bool here = converted(look);
        any = any || here;
        fields.emplace_back(position, here ? look : "");
      }
      if (!any) continue;
      fields.emplace_back("guest", "1");
      pack.Define(fields, "song");
    }
  }
  result.bytes = pack.Finish();
  if (result.characters == 0) throw Failure("no " + short_name + " character could be converted");
  return result;
}

// --- World Tour-era casts: GH Metallica's, GH Van Halen's --

// CAS_Full_Body's looks (scripts\create_a_rocker\car_rocker_full_body.qb): the mesh (models\talent\), its skeleton
// (skeletons\, the first entry of each mesh), the character, its name, the look (an outfit, or 0 for the zombie).
struct WtLook {
  const char* mesh;
  const char* skeleton;
  const char* who;
  const char* name;
  int look;
  bool female = false;  // its WoR base (ClosestLike) a woman's
};
constexpr WtLook kGhmLooks[] = {
    {"jameshetfield", "gh_rocker_male_james", "James", "James Hetfield", 1},
    {"jameshetfield_alt", "gh_rocker_male_james_alt", "James", "James Hetfield", 2},
    {"jameshetfield_zomb", "gh_rocker_male_james", "James", "James Hetfield", 0},
    {"kirkhammett", "gh_rocker_male_kirk", "Kirk", "Kirk Hammett", 1},
    {"kirkhammett_alt", "gh_rocker_male_kirk_alt", "Kirk", "Kirk Hammett", 2},
    {"kirkhammett_zomb", "gh_rocker_male_kirk_zomb", "Kirk", "Kirk Hammett", 0},
    {"robtrujillo", "gh_rocker_male_rob", "Rob", "Robert Trujillo", 1},
    {"robtrujillo_alt", "gh_rocker_male_rob_alt", "Rob", "Robert Trujillo", 2},
    {"robtrujillo_zomb", "gh_rocker_male_rob", "Rob", "Robert Trujillo", 0},
    {"larsulrich", "gh_rocker_male_larsulrich", "Lars", "Lars Ulrich", 1},
    {"larsulrich_alt", "gh_rocker_male_larsu_alt", "Lars", "Lars Ulrich", 2},
    {"larsulrich_zomb", "gh_rocker_male_larsulrich", "Lars", "Lars Ulrich", 0},
    {"lemmykilmister", "gh_rocker_male_lemmy", "Lemmy", "Lemmy", 1},
    {"kingdiamond", "gh_rocker_male_kingd", "KingDiamond", "King Diamond", 1},
    {"zachharmon", "gh_rocker_male_zachharmon", "Zach", "Zach Harmon", 1},
    {"zachharmon_alt", "gh_rocker_male_zachharmon", "Zach", "Zach Harmon", 2},
};
// GH Van Halen's: the four with their alternate looks. Left out: the drill looks (their drill's materials,
// D_N_S_4ChkBox / D_3ChkBox_Pass0 / Wibble_D_N_S, have no WoR, GH5 or Band Hero skin to take a template from) and
// Alex's robot (his own mesh and another skeleton).
constexpr WtLook kGhvhLooks[] = {
    {"eddie_van_halen", "gh_rocker_male_eddievh", "Eddie", "Eddie Van Halen", 1},
    {"eddie_van_halen_alt", "gh_rocker_male_eddiealt", "Eddie", "Eddie Van Halen", 2},
    {"alex_van_halen", "gh_rocker_male_alexvh", "Alex", "Alex Van Halen", 1},
    {"alex_van_halen_alt", "gh_rocker_male_alexalt", "Alex", "Alex Van Halen", 2},
    {"wolf_van_halen", "gh_rocker_male_wolfvh", "Wolf", "Wolf Van Halen", 1},
    {"wolf_van_halen_alt", "gh_rocker_male_wolfalt", "Wolf", "Wolf Van Halen", 2},
    {"david_lee_roth", "gh_rocker_male_dlr", "DLR", "David Lee Roth", 1},
    {"david_lee_roth_alt", "gh_rocker_male_dlralt", "DLR", "David Lee Roth", 2},
};
// GH Smash Hits' only full body (its rockers are create-a-rocker profiles): Mario
// Greendale, its own unlockable character (CAS_Full_Body FolkSpecial).
constexpr WtLook kGhshLooks[] = {
    {"m_folk_special", "gh_rocker_male_folk_special", "Mario", "Mario Greendale", 1},
};
// Guitar Hero World Tour's guests: the nine WoR and the
// other games lack (Skeleton and BoneMan_Female WoR has). World Tour writes 0x70-byte mesh records (gh_models.cpp's
// kRec70).
constexpr WtLook kGhwtLooks[] = {
    {"zakkwylde", "gh_rocker_male_zakk", "Zakk", "Zakk Wylde", 1},
    {"tednugent", "gh_rocker_male_ted", "Ted", "Ted Nugent", 1},
    {"ozzy", "gh_rocker_male_ozzy", "Ozzy", "Ozzy Osbourne", 1},
    {"billy", "gh_rocker_male_billy", "Billy", "Billy Corgan", 1},
    {"travisbarker", "gh_rocker_male_travis", "Travis", "Travis Barker", 1},
    {"sting", "gh_rocker_male_sting", "Sting", "Sting", 1},
    {"hayleywilliams", "gh_rocker_female_hayley", "Hayley", "Hayley Williams", 1, true},
    {"jimi", "gh_rocker_male_jimi", "Jimi", "Jimi Hendrix", 1},
    {"rockbot", "gh_rocker_male_rockbot", "Rockbot", "Rockubot", 1},
};
// A World Tour-era game's instrument part (a guitar's or a bass's body, neck, head, pickguard, bridge, knobs or
// pickups, each its own model rigid on Bone_Guitar_Body): its CAS array, its id, its model's path in the game's paks
// (without the extension), its body's inclusions ("array:id,id;...") and its bridge's string properties
// ("guitar_string_start=<global>:<field>=<value>,...|..."), as the definitions write them. And a preset: a whole
// instrument by its parts ("array:id;..."). Names and numbers of the game's own scripts (our gen_vh_table.py made
// these); the models come from the player's copy.
struct WtPart {
  const char* array;
  const char* id;
  const char* source;
  const char* include;
  const char* strings;
};
struct WtPreset {
  const char* id;
  const char* instrument;  // "guitar" or "bass"
  const char* name;
  const char* parts;
  // Its parts' colours ("array:material1=grey_4guitar,...;...") and create-a-part layers ("array>base|texture,flags,
  // color[,color];...", the textures by their names, WoR's form), as the game's own factory presets have them.
  const char* colors = "";
  const char* cap = "";
};
// An image a preset's cap names that WoR lacks: its name (WoR's form, the archive gets <name>.img) and, for a base
// texture, the part whose .tex holds it as <name>.dds ("" for a layer image, the game's own <name>.img).
struct WtImage {
  const char* name;
  const char* part;
};
// A song of the game with its band (GH Warriors of Rock's "auto-assign characters to their songs"): the game's song
// checksum's name, its title's and artist's localized-string keys (the same in the community's export of the songs),
// its band, the members as the importer's character ids, the vocalist's part when the singer plays guitar, the
// guitarist's instrument preset in that song ("" for the look's own).
struct WtSong {
  const char* song;
  uint32_t title, artist;
  const char* band;
  const char* guitarist;
  const char* bassist;
  const char* drummer;
  const char* vocalist;
  const char* vocalist_part;
  const char* guitarist_instrument;
  const char* bassist_instrument = "";
  const char* vocalist_instrument = "";   // a singer who plays a guitar (GH Metallica's James)
  bool guest = false;   // a guest artist's song (Mods > Characters' guest row, not the band's; GHWoRRecomp's 122)
  // WoR's name of the song (written as song=, which the game matches before the title and artist keys: a downloadable
  // song's keys are not in our tables), and what its singer plays when no
  // song of ours says it: 1 a guitar, 2 a bass (Lemmy).
  const char* wor_song = "";
  int singer_plays = 0;
};
// GH Van Halen's guitars and basses: 9 and 3.
constexpr WtPart kGhvhParts[] = {
    {"CAS_Guitar_Body", "Guitar_Body_VH1", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Body_Style_VH1", "CAS_Guitar_Pickguards:GTR_Pickguard_VH1;CAS_Guitar_Pickups:GTR_Pickup_Style_VH1;CAS_Guitar_Knobs:GTR_Knob_Type_VH1;cas_guitar_bridges:GTR_Hardware_VH1;CAS_Guitar_Neck:GTR_Neck_VH1;CAS_Guitar_Head:GTR_Headstock_VH1", ""},
    {"CAS_Guitar_Body", "Guitar_Body_VH2", "models\\CAR_Instruments\\Guitar\\VH\\Guitar_Body_Style_VH2", "CAS_Guitar_Pickguards:none;CAS_Guitar_Pickups:GTR_Pickup_Style_VH2;CAS_Guitar_Knobs:GTR_Knob_Type_VH2;cas_guitar_bridges:GTR_Hardware_VH2;CAS_Guitar_Neck:GTR_Neck_VH2;CAS_Guitar_Head:GTR_Headstock_VH2", ""},
    {"CAS_Guitar_Body", "Guitar_Body_VH4", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Body_Style_VH4", "CAS_Guitar_Pickguards:none;CAS_Guitar_Pickups:GTR_Pickup_Style_VH4;CAS_Guitar_Knobs:GTR_Knob_Type_VH4;cas_guitar_bridges:GTR_Hardware_VH4;CAS_Guitar_Neck:GTR_Neck_VH4;CAS_Guitar_Head:GTR_Headstock_VH4", ""},
    {"CAS_Guitar_Body", "Guitar_Body_VHShark", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Body_Style_VHShark", "CAS_Guitar_Pickguards:GTR_Pickguard_VHShark;CAS_Guitar_Pickups:GTR_Pickup_Style_VHShark;CAS_Guitar_Knobs:GTR_Knob_Type_VHShark;cas_guitar_bridges:GTR_Hardware_VHShark;CAS_Guitar_Neck:GTR_Neck_VHShark;CAS_Guitar_Head:GTR_Headstock_VHShark", ""},
    {"CAS_Guitar_Body", "Guitar_Body_VHFstrat", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Body_Style_VHFstrat", "CAS_Guitar_Pickguards:GTR_Pickguard_VHFstrat;CAS_Guitar_Pickups:GTR_Pickup_Style_VHFstrat;CAS_Guitar_Knobs:GTR_Knob_Type_VHFstrat;cas_guitar_bridges:GTR_Hardware_VHFstrat;CAS_Guitar_Neck:GTR_Neck_VHFstrat;CAS_Guitar_Head:GTR_Headstock_VHFstrat", ""},
    {"CAS_Guitar_Body", "Guitar_Body_VHWolf", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Body_Style_VHWolf", "CAS_Guitar_Pickguards:none;CAS_Guitar_Pickups:GTR_Pickup_Style_VHWolf;CAS_Guitar_Knobs:GTR_Knob_Type_VHWolf;cas_guitar_bridges:GTR_Hardware_VHWolf;CAS_Guitar_Neck:GTR_Neck_VHWolf;CAS_Guitar_Head:GTR_Headstock_VHWolf", ""},
    {"CAS_Guitar_Body", "Guitar_Body_VHBWolf", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Body_Style_VHBWolf", "CAS_Guitar_Pickguards:none;CAS_Guitar_Pickups:GTR_Pickup_Style_VHWolf;CAS_Guitar_Knobs:GTR_Knob_Type_VHWolf;cas_guitar_bridges:GTR_Hardware_VHWolf;CAS_Guitar_Neck:GTR_Neck_VHWolf;CAS_Guitar_Head:GTR_Headstock_VHBWolf", ""},
    {"CAS_Guitar_Body", "Guitar_Body_VHSWolf", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Body_Style_VHSWolf", "CAS_Guitar_Pickguards:none;CAS_Guitar_Pickups:GTR_Pickup_Style_VHWolf;CAS_Guitar_Knobs:GTR_Knob_Type_VHWolf;cas_guitar_bridges:GTR_Hardware_VHWolf;CAS_Guitar_Neck:GTR_Neck_VHWolf;CAS_Guitar_Head:GTR_Headstock_VHSWolf", ""},
    {"CAS_Guitar_Body", "Guitar_Body_VHDLR", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Body_Style_VHDLR", "CAS_Guitar_Pickguards:GTR_Pickguard_VHDLR;CAS_Guitar_Pickups:GTR_Pickup_Style_VHDLR;CAS_Guitar_Knobs:GTR_Knob_Type_VHDLR;cas_guitar_bridges:GTR_Hardware_VHDLR;CAS_Guitar_Neck:GTR_Neck_VHDLR;CAS_Guitar_Head:GTR_Headstock_VHDLR", ""},
    {"CAS_Guitar_Neck", "GTR_Neck_VH1", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Neck_VH1", "", ""},
    {"CAS_Guitar_Neck", "GTR_Neck_VH2", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Neck_VH2", "", ""},
    {"CAS_Guitar_Neck", "GTR_Neck_VH4", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Neck_VH4", "", ""},
    {"CAS_Guitar_Neck", "GTR_Neck_VHShark", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Neck_VHShark", "", ""},
    {"CAS_Guitar_Neck", "GTR_Neck_VHFstrat", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Neck_VHFstrat", "", ""},
    {"CAS_Guitar_Neck", "GTR_Neck_VHWolf", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Neck_VHWolf", "", ""},
    {"CAS_Guitar_Neck", "GTR_Neck_VHDLR", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Neck_VHDLR", "", ""},
    {"CAS_Guitar_Head", "GTR_Headstock_VH1", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Headstock_VH1", "", ""},
    {"CAS_Guitar_Head", "GTR_Headstock_VH2", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Headstock_VH2", "", ""},
    {"CAS_Guitar_Head", "GTR_Headstock_VH4", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Headstock_VH4", "", ""},
    {"CAS_Guitar_Head", "GTR_Headstock_VHShark", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Headstock_VHShark", "", ""},
    {"CAS_Guitar_Head", "GTR_Headstock_VHFstrat", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Headstock_VHFstrat", "", ""},
    {"CAS_Guitar_Head", "GTR_Headstock_VHWolf", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Headstock_VHWolf", "", ""},
    {"CAS_Guitar_Head", "GTR_Headstock_VHBWolf", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Headstock_VHBWolf", "", ""},
    {"CAS_Guitar_Head", "GTR_Headstock_VHSWolf", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Headstock_VHSWolf", "", ""},
    {"CAS_Guitar_Head", "GTR_Headstock_VHDLR", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Headstock_VHDLR", "", ""},
    {"CAS_Guitar_Pickguards", "GTR_Pickguard_VH1", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Pickguard_VH1", "", ""},
    {"CAS_Guitar_Pickguards", "GTR_Pickguard_VHFstrat", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Pickguard_VHFstrat", "", ""},
    {"CAS_Guitar_Pickguards", "GTR_Pickguard_VHShark", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Pickguard_VHShark", "", ""},
    {"CAS_Guitar_Pickguards", "GTR_Pickguard_VHDLR", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Pickguard_VHDLR", "", ""},
    {"cas_guitar_bridges", "GTR_Hardware_VH1", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Hardware_VH1", "", "guitar_string_start=gtr_hardware_vh1_string_start_properties:start_push_out_dist=0.021,start_spacing=0.01125,start_extend_left_dist=0.0485,start_move_up_dist=0.027,num_strings=6|guitar_string_end=gtr_hardware_vh1_string_end_properties:end_push_out_dist=0.012,end_spacing=0.008,end_extend_right=0.716,end_move_up_dist=0.018"},
    {"cas_guitar_bridges", "GTR_Hardware_VH2", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Hardware_VH2", "", "guitar_string_start=gtr_hardware_vh2_string_start_properties:start_push_out_dist=0.021,start_spacing=0.01125,start_extend_left_dist=0.0575,start_move_up_dist=0.027,num_strings=6|guitar_string_end=gtr_hardware_vh2_string_end_properties:end_push_out_dist=0.012,end_spacing=0.008,end_extend_right=0.716,end_move_up_dist=0.018"},
    {"cas_guitar_bridges", "GTR_Hardware_VH4", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Hardware_VH4", "", "guitar_string_start=gtr_hardware_vh4_string_start_properties:start_push_out_dist=0.021,start_spacing=0.0105,start_extend_left_dist=0.03,start_move_up_dist=0.027,num_strings=6|guitar_string_end=gtr_hardware_vh4_string_end_properties:end_push_out_dist=0.012,end_spacing=0.008,end_extend_right=0.716,end_move_up_dist=0.018"},
    {"cas_guitar_bridges", "GTR_Hardware_VHShark", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Hardware_VHShark", "", "guitar_string_start=gtr_hardware_vhshark_string_start_properties:start_push_out_dist=0.0221,start_spacing=0.01125,start_extend_left_dist=0.065,start_move_up_dist=0.027,num_strings=6|guitar_string_end=gtr_hardware_vhshark_string_end_properties:end_push_out_dist=0.012,end_spacing=0.008,end_extend_right=0.716,end_move_up_dist=0.018"},
    {"cas_guitar_bridges", "GTR_Hardware_VHFstrat", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Hardware_VHFstrat", "", "guitar_string_start=gtr_hardware_vhfstrat_string_start_properties:start_push_out_dist=0.021,start_spacing=0.01125,start_extend_left_dist=0.05,start_move_up_dist=0.027,num_strings=6|guitar_string_end=gtr_hardware_vhfstrat_string_end_properties:end_push_out_dist=0.012,end_spacing=0.008,end_extend_right=0.716,end_move_up_dist=0.018"},
    {"cas_guitar_bridges", "GTR_Hardware_VHWolf", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Hardware_VHWolf", "", "guitar_string_start=gtr_hardware_vhwolf_string_start_properties:start_push_out_dist=0.021,start_spacing=0.01125,start_extend_left_dist=0.07,start_move_up_dist=0.027,num_strings=6|guitar_string_end=gtr_hardware_vhwolf_string_end_properties:end_push_out_dist=0.012,end_spacing=0.008,end_extend_right=0.716,end_move_up_dist=0.018"},
    {"cas_guitar_bridges", "GTR_Hardware_VHDLR", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Hardware_VHDLR", "", "guitar_string_start=gtr_hardware_vhdlr_string_start_properties:start_push_out_dist=0.0221,start_spacing=0.01125,start_extend_left_dist=0.065,start_move_up_dist=0.027,num_strings=6|guitar_string_end=gtr_hardware_vhdlr_string_end_properties:end_push_out_dist=0.012,end_spacing=0.008,end_extend_right=0.716,end_move_up_dist=0.018"},
    {"CAS_Guitar_Knobs", "GTR_Knob_Type_VH1", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Knob_Type_VH1", "", ""},
    {"CAS_Guitar_Knobs", "GTR_Knob_Type_VH2", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Knob_Type_VH2", "", ""},
    {"CAS_Guitar_Knobs", "GTR_Knob_Type_VH4", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Knob_Type_VH4", "", ""},
    {"CAS_Guitar_Knobs", "GTR_Knob_Type_VHShark", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Knob_Type_VHShark", "", ""},
    {"CAS_Guitar_Knobs", "GTR_Knob_Type_VHFstrat", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Knob_Type_VHFstrat", "", ""},
    {"CAS_Guitar_Knobs", "GTR_Knob_Type_VHWolf", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Knob_Type_VHWolf", "", ""},
    {"CAS_Guitar_Knobs", "GTR_Knob_Type_VHDLR", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Knob_Type_VHDLR", "", ""},
    {"CAS_Guitar_Pickups", "GTR_Pickup_Style_VH1", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Pickup_Style_VH1", "", ""},
    {"CAS_Guitar_Pickups", "GTR_Pickup_Style_VH2", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Pickup_Style_VH2", "", ""},
    {"CAS_Guitar_Pickups", "GTR_Pickup_Style_VH4", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Pickup_Style_VH4", "", ""},
    {"CAS_Guitar_Pickups", "GTR_Pickup_Style_VHShark", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Pickup_Style_VHShark", "", ""},
    {"CAS_Guitar_Pickups", "GTR_Pickup_Style_VHFstrat", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Pickup_Style_VHFstrat", "", ""},
    {"CAS_Guitar_Pickups", "GTR_Pickup_Style_VHWolf", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Pickup_Style_VHWolf", "", ""},
    {"CAS_Guitar_Pickups", "GTR_Pickup_Style_VHDLR", "models\\CAR_Instruments\\Guitar\\VH\\GTR_Pickup_Style_VHDLR", "", ""},
    {"CAS_Bass_Body", "Bass_Body_Style_VHYStripe", "models\\CAR_Instruments\\Bass\\VH\\Bass_Body_Style_VHYstripe", "CAS_Bass_Neck:Bass_Neck_VHYStripe;CAS_Bass_Pickguards:Bass_Pickguard_VHYStripe;CAS_Bass_Pickups:Bass_Pickup_VHYStripe;CAS_Bass_Knobs:Bass_Knob_Type_VHYStripe;cas_bass_bridges:Bass_Hardware_VHYStripe;CAS_Bass_Head:Bass_Headstock_VHYStripe", ""},
    {"CAS_Bass_Body", "Bass_Body_Style_VHRed", "models\\CAR_Instruments\\Bass\\VH\\Bass_Body_Style_VHRed", "CAS_Bass_Neck:Bass_Neck_VHRed;CAS_Bass_Pickguards:Bass_Pickguard_VHRed;CAS_Bass_Pickups:Bass_Pickup_VHRed;CAS_Bass_Knobs:Bass_Knob_Type_VHRed;cas_bass_bridges:Bass_Hardware_VHRed;CAS_Bass_Head:Bass_Headstock_VHRed", ""},
    {"CAS_Bass_Body", "Bass_Body_Style_VHBlue", "models\\CAR_Instruments\\Bass\\VH\\Bass_Body_Style_VHBlue", "CAS_Bass_Neck:Bass_Neck_VHBlue;CAS_Bass_Pickguards:Bass_Pickguard_VHBlue;CAS_Bass_Pickups:Bass_Pickup_VHBlue;CAS_Bass_Knobs:Bass_Knob_Type_VHBlue;cas_bass_bridges:Bass_Hardware_VHBlue;CAS_Bass_Head:Bass_Headstock_VHBlue", ""},
    {"CAS_Bass_Neck", "Bass_Neck_VHYStripe", "models\\CAR_Instruments\\bass\\VH\\Bass_Neck_VHYstripe", "", ""},
    {"CAS_Bass_Neck", "Bass_Neck_VHRed", "models\\CAR_Instruments\\bass\\VH\\Bass_Neck_VHRed", "", ""},
    {"CAS_Bass_Neck", "Bass_Neck_VHBlue", "models\\CAR_Instruments\\bass\\VH\\Bass_Neck_VHBlue", "", ""},
    {"CAS_Bass_Head", "Bass_Headstock_VHYStripe", "models\\CAR_Instruments\\bass\\VH\\Bass_Headstock_VHYstripe", "", ""},
    {"CAS_Bass_Head", "Bass_Headstock_VHRed", "models\\CAR_Instruments\\bass\\VH\\Bass_Headstock_VHRed", "", ""},
    {"CAS_Bass_Head", "Bass_Headstock_VHBlue", "models\\CAR_Instruments\\bass\\VH\\Bass_Headstock_VHBlue", "", ""},
    {"CAS_Bass_Pickguards", "Bass_Pickguard_VHYStripe", "models\\CAR_Instruments\\bass\\VH\\Bass_Pickguard_VHYstripe", "", ""},
    {"CAS_Bass_Pickguards", "Bass_Pickguard_VHRed", "models\\CAR_Instruments\\bass\\VH\\Bass_Pickguard_VHRed", "", ""},
    {"CAS_Bass_Pickguards", "Bass_Pickguard_VHBlue", "models\\CAR_Instruments\\bass\\VH\\Bass_Pickguard_VHBlue", "", ""},
    {"cas_bass_bridges", "Bass_Hardware_VHYStripe", "models\\CAR_Instruments\\Bass\\VH\\Bass_Hardware_VHYstripe", "", "bass_string_start=Bass_Hardware_VHYstripe_String_Start:start_push_out_dist=0.05,start_spacing=0.0215,start_extend_left_dist=0.191,start_move_up_dist=0.027,num_strings=4"},
    {"cas_bass_bridges", "Bass_Hardware_VHRed", "models\\CAR_Instruments\\Bass\\VH\\Bass_Bridge_VHRed", "", "bass_string_start=Bass_Hardware_VHRed_String_Start:start_push_out_dist=0.05,start_spacing=0.0215,start_extend_left_dist=0.191,start_move_up_dist=0.027,num_strings=4"},
    {"cas_bass_bridges", "Bass_Hardware_VHBlue", "models\\CAR_Instruments\\Bass\\VH\\Bass_Bridge_VHBlue", "", "bass_string_start=Bass_Hardware_VHBlue_String_Start:start_push_out_dist=0.02,start_spacing=0.0215,start_extend_left_dist=0.191,start_move_up_dist=0.027,num_strings=4"},
    {"CAS_Bass_Knobs", "Bass_Knob_Type_VHYStripe", "models\\CAR_Instruments\\bass\\VH\\Bass_Knob_Type_VHYstripe", "", ""},
    {"CAS_Bass_Knobs", "Bass_Knob_Type_VHRed", "models\\CAR_Instruments\\bass\\VH\\Bass_Knob_Type_VHRed", "", ""},
    {"CAS_Bass_Knobs", "Bass_Knob_Type_VHBlue", "models\\CAR_Instruments\\bass\\VH\\Bass_Knob_Type_VHBlue", "", ""},
    {"CAS_Bass_Pickups", "Bass_Pickup_VHYStripe", "models\\CAR_Instruments\\Bass\\VH\\Bass_Pickup_VHYstripe", "", ""},
    {"CAS_Bass_Pickups", "Bass_Pickup_VHRed", "models\\CAR_Instruments\\Bass\\VH\\Bass_Pickup_VHRed", "", ""},
    {"CAS_Bass_Pickups", "Bass_Pickup_VHBlue", "models\\CAR_Instruments\\Bass\\VH\\Bass_Pickup_VHBlue", "", ""},
};
constexpr WtPreset kGhvhPresets[] = {
    {"VH_White_Frankenstrat", "guitar", "White Frankenstrat", "CAS_Guitar_Body:Guitar_Body_VH1;CAS_Guitar_Neck:GTR_Neck_VH1;CAS_Guitar_Head:GTR_Headstock_VH1;CAS_Guitar_Pickguards:GTR_Pickguard_VH1;cas_guitar_bridges:GTR_Hardware_VH1;CAS_Guitar_Knobs:GTR_Knob_Type_VH1;CAS_Guitar_Pickups:GTR_Pickup_Style_VH1"},
    {"VH_BlackAndYellow_Charvel", "guitar", "Black and Yellow Charvel", "CAS_Guitar_Body:Guitar_Body_VH2;CAS_Guitar_Neck:GTR_Neck_VH2;CAS_Guitar_Head:GTR_Headstock_VH2;CAS_Guitar_Pickguards:none;cas_guitar_bridges:GTR_Hardware_VH2;CAS_Guitar_Knobs:GTR_Knob_Type_VH2;CAS_Guitar_Pickups:GTR_Pickup_Style_VH2"},
    {"VH_Danelectro_Star", "guitar", "Danelectro Star", "CAS_Guitar_Body:Guitar_Body_VH4;CAS_Guitar_Neck:GTR_Neck_VH4;CAS_Guitar_Head:GTR_Headstock_VH4;CAS_Guitar_Pickguards:none;cas_guitar_bridges:GTR_Hardware_VH4;CAS_Guitar_Knobs:GTR_Knob_Type_VH4;CAS_Guitar_Pickups:GTR_Pickup_Style_VH4"},
    {"VH_IBanez_Destroyer", "guitar", "Ibanez Destroyer", "CAS_Guitar_Body:Guitar_Body_VHShark;CAS_Guitar_Neck:GTR_Neck_VHShark;CAS_Guitar_Head:GTR_Headstock_VHShark;CAS_Guitar_Pickguards:GTR_Pickguard_VHShark;cas_guitar_bridges:GTR_Hardware_VHShark;CAS_Guitar_Knobs:GTR_Knob_Type_VHShark;CAS_Guitar_Pickups:GTR_Pickup_Style_VHShark"},
    {"VH_Red_Frankenstrat", "guitar", "Red Frankenstrat", "CAS_Guitar_Body:Guitar_Body_VHFstrat;CAS_Guitar_Neck:GTR_Neck_VHFstrat;CAS_Guitar_Head:GTR_Headstock_VHFstrat;CAS_Guitar_Pickguards:GTR_Pickguard_VHFstrat;cas_guitar_bridges:GTR_Hardware_VHFstrat;CAS_Guitar_Knobs:GTR_Knob_Type_VHFstrat;CAS_Guitar_Pickups:GTR_Pickup_Style_VHFstrat"},
    {"VH_White_Wolfgang", "guitar", "White Wolfgang", "CAS_Guitar_Body:Guitar_Body_VHWolf;CAS_Guitar_Neck:GTR_Neck_VHWolf;CAS_Guitar_Head:GTR_Headstock_VHWolf;CAS_Guitar_Pickguards:none;cas_guitar_bridges:GTR_Hardware_VHWolf;CAS_Guitar_Knobs:GTR_Knob_Type_VHWolf;CAS_Guitar_Pickups:GTR_Pickup_Style_VHWolf"},
    {"VH_Black_Wolfgang", "guitar", "Black Wolfgang", "CAS_Guitar_Body:Guitar_Body_VHBWolf;CAS_Guitar_Neck:GTR_Neck_VHWolf;CAS_Guitar_Head:GTR_Headstock_VHBWolf;CAS_Guitar_Pickguards:none;cas_guitar_bridges:GTR_Hardware_VHWolf;CAS_Guitar_Knobs:GTR_Knob_Type_VHWolf;CAS_Guitar_Pickups:GTR_Pickup_Style_VHWolf"},
    {"VH_Sunburst_Wolfgang", "guitar", "Sunburst Wolfgang", "CAS_Guitar_Body:Guitar_Body_VHSWolf;CAS_Guitar_Neck:GTR_Neck_VHWolf;CAS_Guitar_Head:GTR_Headstock_VHSWolf;CAS_Guitar_Pickguards:none;cas_guitar_bridges:GTR_Hardware_VHWolf;CAS_Guitar_Knobs:GTR_Knob_Type_VHWolf;CAS_Guitar_Pickups:GTR_Pickup_Style_VHWolf"},
    {"VH_DLR_Acoustic", "guitar", "DLR Acoustic", "CAS_Guitar_Body:Guitar_Body_VHDLR;CAS_Guitar_Neck:GTR_Neck_VHDLR;CAS_Guitar_Head:GTR_Headstock_VHDLR;CAS_Guitar_Pickguards:GTR_Pickguard_VHDLR;cas_guitar_bridges:GTR_Hardware_VHDLR;CAS_Guitar_Knobs:GTR_Knob_Type_VHDLR;CAS_Guitar_Pickups:GTR_Pickup_Style_VHDLR"},
    {"VH_BlackAndYellow_Bass", "bass", "Black and Yellow Bass", "CAS_Bass_Body:Bass_Body_Style_VHYStripe;CAS_Bass_Neck:Bass_Neck_VHYStripe;CAS_Bass_Head:Bass_Headstock_VHYStripe;CAS_Bass_Pickguards:Bass_Pickguard_VHYStripe;cas_bass_bridges:Bass_Hardware_VHYStripe;CAS_Bass_Knobs:Bass_Knob_Type_VHYStripe;CAS_Bass_Pickups:Bass_Pickup_VHYStripe"},
    {"VH_Blue_Bass", "bass", "Blue Bass", "CAS_Bass_Body:Bass_Body_Style_VHBlue;CAS_Bass_Neck:Bass_Neck_VHBlue;CAS_Bass_Head:Bass_Headstock_VHBlue;CAS_Bass_Pickguards:Bass_Pickguard_VHBlue;cas_bass_bridges:Bass_Hardware_VHBlue;CAS_Bass_Knobs:Bass_Knob_Type_VHBlue;CAS_Bass_Pickups:Bass_Pickup_VHBlue"},
    {"VH_Red_Striped_Bass", "bass", "Red Striped Bass", "CAS_Bass_Body:Bass_Body_Style_VHRed;CAS_Bass_Neck:Bass_Neck_VHRed;CAS_Bass_Head:Bass_Headstock_VHRed;CAS_Bass_Pickguards:Bass_Pickguard_VHRed;cas_bass_bridges:Bass_Hardware_VHRed;CAS_Bass_Knobs:Bass_Knob_Type_VHRed;CAS_Bass_Pickups:Bass_Pickup_VHRed"},
};
constexpr WtSong kGhvhSongs[] = {
    {"ainttalkinboutlove", 0x6FFE6990, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_White_Frankenstrat"},
    {"andthecradlewillrock", 0x78552706, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_IBanez_Destroyer"},
    {"atomicpunk", 0xC0245A89, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_White_Frankenstrat"},
    {"beautifulgirls", 0x4AE75DD1, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_Black_Wolfgang"},
    {"cathedral", 0x42ABE1AA, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_White_Wolfgang"},
    {"dancethenightaway", 0xF11B84A4, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_White_Frankenstrat"},
    {"eruption", 0xDA0A143C, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_Red_Frankenstrat"},
    {"everybodywantssome", 0xA4ACDF05, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", ""},
    {"feelyourlovetonight", 0x66A9D874, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", ""},
    {"hangemhigh", 0xE2B717CC, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_White_Frankenstrat"},
    {"hearaboutitlater", 0xE6915EB7, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_Danelectro_Star"},
    {"hotforteacher", 0xEB593A63, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_Red_Frankenstrat"},
    {"icecreamman", 0x78734DEC, 0x7CD3EB96, "band_vanhalen_dlr_guitar", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "vocals_and_guitar", "VH_White_Frankenstrat", "", "VH_DLR_Acoustic"},
    {"imtheone", 0xA30F2180, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_White_Frankenstrat"},
    {"jamiescryin", 0xA7E11AEF, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_White_Frankenstrat"},
    {"jump", 0x3C1CDD4C, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_Sunburst_Wolfgang"},
    {"littleguitars", 0x587A2560, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_White_Wolfgang"},
    {"lossofcontrol", 0xBBEB3260, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_BlackAndYellow_Charvel"},
    {"meanstreet", 0x79652F39, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_White_Wolfgang"},
    {"panama", 0xA64EE7D6, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_Red_Frankenstrat"},
    {"prettywoman", 0xDAC06CC0, 0x7CD3EB96, "band_vanhalen_eddie_drill", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_BlackAndYellow_Charvel"},
    {"romeodelight", 0x864C8D2D, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_Danelectro_Star"},
    {"runningwiththedevil", 0x9E130ACB, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_White_Wolfgang"},
    {"somebodygetmeadoctor", 0xAC73780A, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_BlackAndYellow_Charvel"},
    {"sothisislove", 0xF1DA45E6, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_BlackAndYellow_Charvel"},
    {"spanishfly", 0x44BD6209, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_DLR_Acoustic"},
    {"unchained", 0x4EA09AB5, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_Black_Wolfgang"},
    {"youreallygotme", 0x1C64C470, 0x7CD3EB96, "band_vanhalen", "GHVH_Eddie_1", "GHVH_Wolf_1", "GHVH_Alex_1", "GHVH_DLR_1", "", "VH_IBanez_Destroyer"},
};
constexpr const char* kGhvhInstrumentPaks[] = {"DATA/PAK/CAS/cas_guitarpak.pak.xen", "DATA/PAK/CAS/cas_guitarpak_nh.pak.xen",
                                               "DATA/PAK/CAS/cas_basspak.pak.xen", "DATA/PAK/CAS/cas_basspak_nh.pak.xen"};
// GH Smash Hits' licensed guitars: PRS Custom 24, PRS SC 250, Schecter Series C,
// Ultra III and Devil Spine, every part of them (64: the rocker editor's create-a-guitar parts, alternate fretboards and
// knobs among them) and the five factory presets of its cas_preset_guitars with their finish and inlay layers, whose
// images WoR lacks (the finishes' trueskin images are in cas_guitarpak_finishes_0).
// Made by our build_sh_instruments.py --table.
constexpr WtPart kGhshParts[] = {
    {"CAS_Guitar_Body", "PRS_CUSTOM24_body", "models\\CAR_Instruments\\Guitar\\PRS\\GTR_prs_c24", "CAS_Guitar_Pickguards:None;CAS_Guitar_Pickups:PRS_CUSTOM24_pickup1,PRS_CUSTOM24_pickup2,PRS_CUSTOM24_pickup3,PRS_SC_250_pickup1,PRS_SC_250_pickup2,PRS_SC_250_pickup3;CAS_Guitar_Knobs:PRS_CUSTOM24_knobs,PRS_CUSTOM24_250_knobs;CAS_Guitar_Bridges:PRS_CUSTOM24_bridge,PRS_SC_250_bridge;CAS_Guitar_Head:PRS_CUSTOM24_Headstock,PRS_SC_250_Headstock;CAS_Guitar_Neck:PRS_CUSTOM24_Fretboard,PRS_CUSTOM24_Fretboard_Marble,PRS_CUSTOM24_Fretboard_Rosewood,PRS_CUSTOM24_Fretboard_Maple,PRS_CUSTOM24_Fretboard_Scratched,PRS_CUSTOM24_Fretboard_Miscellaneous", ""},
    {"CAS_Guitar_Body", "PRS_SC_250_Body", "models\\CAR_Instruments\\Guitar\\PRS\\GTR_prs_250", "CAS_Guitar_Pickguards:None;CAS_Guitar_Pickups:PRS_CUSTOM24_pickup1,PRS_CUSTOM24_pickup2,PRS_CUSTOM24_pickup3,PRS_SC_250_pickup1,PRS_SC_250_pickup2,PRS_SC_250_pickup3;CAS_Guitar_Knobs:PRS_SC_250_knobs,PRS_SC_250_C24_knobs;CAS_Guitar_Bridges:PRS_CUSTOM24_bridge,PRS_SC_250_bridge;CAS_Guitar_Head:PRS_CUSTOM24_Headstock,PRS_SC_250_Headstock;CAS_Guitar_Neck:PRS_SC_250_Fretboard,PRS_Fretboard_Marble,PRS_Fretboard_Rosewood,PRS_Fretboard_Maple,PRS_Fretboard_Scratched,PRS_Fretboard_Miscellaneous", ""},
    {"CAS_Guitar_Body", "SCHECTER_SERIEC_Body", "models\\CAR_Instruments\\Guitar\\Schecter\\GTR_sch_sc", "CAS_Guitar_Pickguards:None;CAS_Guitar_Pickups:SCHECTER_SERIEC_Pickup1,SCHECTER_SERIEC_Pickup2,SCHECTER_SERIEC_Pickup3,SCHECTER_ULTRA_III_Pickup1,SCHECTER_ULTRA_III_Pickup2,SCHECTER_ULTRA_III_Pickup3,SCHECTER_DEVIL_SPINE_Pickup1,SCHECTER_DEVIL_SPINE_Pickup2,SCHECTER_DEVIL_SPINE_Pickup3;CAS_Guitar_Knobs:SCHECTER_SERIEC_Knobs,SCHECTER_SERIEC_U3_Knobs,SCHECTER_SERIEC_DS_Knobs;CAS_Guitar_Bridges:SCHECTER_SERIEC_Bridge,SCHECTER_ULTRA_III_Bridge,SCHECTER_DEVIL_SPINE_Bridge;CAS_Guitar_Head:SCHECTER_SERIEC_Headstock,SCHECTER_ULTRA_III_Headstock,SCHECTER_DEVIL_SPINE_Headstock;CAS_Guitar_Neck:SCHECTER_SERIEC_Fretboard,SCHECTER_Fretboard_Ebony,SCHECTER_Fretboard_Rosewood,SCHECTER_Fretboard_Dragon,SCHECTER_Fretboard_Fence,SCHECTER_Fretboard_Scracthes", ""},
    {"CAS_Guitar_Body", "SCHECTER_ULTRA_III_Body", "models\\CAR_Instruments\\Guitar\\Schecter\\GTR_sch_u3", "CAS_Guitar_Pickguards:SCHECTER_ULTRA_III_Pickguard,None;CAS_Guitar_Pickups:SCHECTER_SERIEC_Pickup1,SCHECTER_SERIEC_Pickup2,SCHECTER_SERIEC_Pickup3,SCHECTER_ULTRA_III_Pickup1,SCHECTER_ULTRA_III_Pickup2,SCHECTER_ULTRA_III_Pickup3,SCHECTER_DEVIL_SPINE_Pickup1,SCHECTER_DEVIL_SPINE_Pickup2,SCHECTER_DEVIL_SPINE_Pickup3;CAS_Guitar_Knobs:SCHECTER_ULTRA_III_Knobs,SCHECTER_ULTRA_III_SC_Knobs,SCHECTER_ULTRA_III_DS_Knobs;CAS_Guitar_Bridges:SCHECTER_SERIEC_Bridge,SCHECTER_ULTRA_III_Bridge,SCHECTER_DEVIL_SPINE_Bridge;CAS_Guitar_Head:SCHECTER_SERIEC_Headstock,SCHECTER_ULTRA_III_Headstock,SCHECTER_DEVIL_SPINE_Headstock;CAS_Guitar_Neck:SCHECTER_ULTRA_III_Fretboard,SCHECTER_Fretboard_Ebony,SCHECTER_Fretboard_Rosewood,SCHECTER_Fretboard_Dragon,SCHECTER_Fretboard_Fence,SCHECTER_Fretboard_Scracthes", ""},
    {"CAS_Guitar_Body", "SCHECTER_DEVIL_SPINE_Body", "models\\CAR_Instruments\\Guitar\\Schecter\\GTR_sch_ds", "CAS_Guitar_Pickguards:None;CAS_Guitar_Pickups:SCHECTER_SERIEC_Pickup1,SCHECTER_SERIEC_Pickup2,SCHECTER_SERIEC_Pickup3,SCHECTER_ULTRA_III_Pickup1,SCHECTER_ULTRA_III_Pickup2,SCHECTER_ULTRA_III_Pickup3,SCHECTER_DEVIL_SPINE_Pickup1,SCHECTER_DEVIL_SPINE_Pickup2,SCHECTER_DEVIL_SPINE_Pickup3;CAS_Guitar_Knobs:SCHECTER_DEVIL_SPINE_Knobs,SCHECTER_DEVIL_SPINE_SC_Knobs,SCHECTER_DEVIL_SPINE_U3_Knobs;CAS_Guitar_Bridges:SCHECTER_SERIEC_Bridge,SCHECTER_ULTRA_III_Bridge,SCHECTER_DEVIL_SPINE_Bridge;CAS_Guitar_Head:SCHECTER_SERIEC_Headstock,SCHECTER_ULTRA_III_Headstock,SCHECTER_DEVIL_SPINE_Headstock;CAS_Guitar_Neck:SCHECTER_DEVIL_SPINE_Fretboard,SCHECTER_Fretboard_Ebony,SCHECTER_Fretboard_Rosewood,SCHECTER_Fretboard_Dragon,SCHECTER_Fretboard_Fence,SCHECTER_Fretboard_Scracthes", ""},
    {"CAS_Guitar_Neck", "PRS_CUSTOM24_Fretboard", "models\\CAR_Instruments\\Guitar\\PRS\\GTR_PRS_C24_Fretboard_24", "", ""},
    {"CAS_Guitar_Neck", "PRS_CUSTOM24_Fretboard_Marble", "models\\CAR_Instruments\\Guitar\\PRS\\GTR_PRS_Fretboard_marble_24", "", ""},
    {"CAS_Guitar_Neck", "PRS_CUSTOM24_Fretboard_Rosewood", "models\\CAR_Instruments\\Guitar\\PRS\\GTR_PRS_Fretboard_rosewood_24", "", ""},
    {"CAS_Guitar_Neck", "PRS_CUSTOM24_Fretboard_Maple", "models\\CAR_Instruments\\Guitar\\PRS\\GTR_PRS_Fretboard_maple_24", "", ""},
    {"CAS_Guitar_Neck", "PRS_CUSTOM24_Fretboard_Scratched", "models\\CAR_Instruments\\Guitar\\PRS\\GTR_PRS_Fretboard_scrat_24", "", ""},
    {"CAS_Guitar_Neck", "PRS_CUSTOM24_Fretboard_Miscellaneous", "models\\CAR_Instruments\\Guitar\\PRS\\GTR_PRS_Fretboard_misc_24", "", ""},
    {"CAS_Guitar_Neck", "PRS_SC_250_Fretboard", "models\\CAR_Instruments\\Guitar\\PRS\\GTR_prs_250_fretboard", "", ""},
    {"CAS_Guitar_Neck", "PRS_Fretboard_Marble", "models\\CAR_Instruments\\Guitar\\PRS\\GTR_PRS_Fretboard_marble", "", ""},
    {"CAS_Guitar_Neck", "PRS_Fretboard_Rosewood", "models\\CAR_Instruments\\Guitar\\PRS\\GTR_PRS_Fretboard_rosewood", "", ""},
    {"CAS_Guitar_Neck", "PRS_Fretboard_Maple", "models\\CAR_Instruments\\Guitar\\PRS\\GTR_PRS_Fretboard_maple", "", ""},
    {"CAS_Guitar_Neck", "PRS_Fretboard_Scratched", "models\\CAR_Instruments\\Guitar\\PRS\\GTR_PRS_Fretboard_scratched", "", ""},
    {"CAS_Guitar_Neck", "PRS_Fretboard_Miscellaneous", "models\\CAR_Instruments\\Guitar\\PRS\\GTR_PRS_Fretboard_misc", "", ""},
    {"CAS_Guitar_Neck", "SCHECTER_SERIEC_Fretboard", "models\\CAR_Instruments\\Guitar\\Schecter\\GTR_sch_sc_Fretboard", "", ""},
    {"CAS_Guitar_Neck", "SCHECTER_ULTRA_III_Fretboard", "models\\CAR_Instruments\\Guitar\\Schecter\\GTR_sch_u3_Fretboard", "", ""},
    {"CAS_Guitar_Neck", "SCHECTER_DEVIL_SPINE_Fretboard", "models\\CAR_Instruments\\Guitar\\Schecter\\GTR_sch_ds_Fretboard", "", ""},
    {"CAS_Guitar_Neck", "SCHECTER_Fretboard_Ebony", "models\\CAR_Instruments\\Guitar\\Schecter\\GTR_SCH_Fretboard_ebony", "", ""},
    {"CAS_Guitar_Neck", "SCHECTER_Fretboard_Rosewood", "models\\CAR_Instruments\\Guitar\\Schecter\\GTR_SCH_Fretboard_rosewood", "", ""},
    {"CAS_Guitar_Neck", "SCHECTER_Fretboard_Dragon", "models\\CAR_Instruments\\Guitar\\Schecter\\GTR_SCH_Fretboard_dragon", "", ""},
    {"CAS_Guitar_Neck", "SCHECTER_Fretboard_Fence", "models\\CAR_Instruments\\Guitar\\Schecter\\GTR_SCH_Fretboard_fence", "", ""},
    {"CAS_Guitar_Neck", "SCHECTER_Fretboard_Scracthes", "models\\CAR_Instruments\\Guitar\\Schecter\\GTR_SCH_Fretboard_scratches", "", ""},
    {"CAS_Guitar_Head", "PRS_CUSTOM24_Headstock", "models\\CAR_Instruments\\Guitar\\PRS\\GTR_prs_c24_Neckhead", "", ""},
    {"CAS_Guitar_Head", "PRS_SC_250_Headstock", "models\\CAR_Instruments\\Guitar\\PRS\\GTR_prs_250_Neckhead", "", ""},
    {"CAS_Guitar_Head", "SCHECTER_SERIEC_Headstock", "models\\CAR_Instruments\\Guitar\\Schecter\\GTR_sch_sc_Neckhead", "", ""},
    {"CAS_Guitar_Head", "SCHECTER_ULTRA_III_Headstock", "models\\CAR_Instruments\\Guitar\\Schecter\\GTR_sch_u3_Neckhead", "", ""},
    {"CAS_Guitar_Head", "SCHECTER_DEVIL_SPINE_Headstock", "models\\CAR_Instruments\\Guitar\\Schecter\\GTR_sch_ds_Neckhead", "", ""},
    {"CAS_Guitar_Pickguards", "SCHECTER_ULTRA_III_Pickguard", "models\\CAR_Instruments\\Guitar\\Schecter\\GTR_sch_u3_Pickguard", "", ""},
    {"cas_guitar_bridges", "PRS_CUSTOM24_bridge", "models\\CAR_Instruments\\Guitar\\PRS\\GTR_prs_c24_bridge", "", ""},
    {"cas_guitar_bridges", "PRS_SC_250_bridge", "models\\CAR_Instruments\\Guitar\\PRS\\GTR_prs_250_bridge", "", ""},
    {"cas_guitar_bridges", "SCHECTER_SERIEC_Bridge", "models\\CAR_Instruments\\Guitar\\Schecter\\GTR_sch_sc_Bridge", "", ""},
    {"cas_guitar_bridges", "SCHECTER_ULTRA_III_Bridge", "models\\CAR_Instruments\\Guitar\\Schecter\\GTR_sch_u3_Bridge", "", ""},
    {"cas_guitar_bridges", "SCHECTER_DEVIL_SPINE_Bridge", "models\\CAR_Instruments\\Guitar\\Schecter\\GTR_sch_ds_Bridge", "", ""},
    {"CAS_Guitar_Knobs", "PRS_CUSTOM24_knobs", "models\\CAR_Instruments\\Guitar\\PRS\\GTR_PRS_C24_Knob", "", ""},
    {"CAS_Guitar_Knobs", "PRS_SC_250_C24_knobs", "models\\CAR_Instruments\\Guitar\\PRS\\GTR_PRS_250_Knob_C24", "", ""},
    {"CAS_Guitar_Knobs", "PRS_CUSTOM24_250_knobs", "models\\CAR_Instruments\\Guitar\\PRS\\GTR_PRS_C24_Knob_250", "", ""},
    {"CAS_Guitar_Knobs", "PRS_SC_250_knobs", "models\\CAR_Instruments\\Guitar\\PRS\\GTR_PRS_250_Knob", "", ""},
    {"CAS_Guitar_Knobs", "SCHECTER_SERIEC_Knobs", "models\\CAR_Instruments\\Guitar\\Schecter\\GTR_sch_sc_Knob", "", ""},
    {"CAS_Guitar_Knobs", "SCHECTER_SERIEC_U3_Knobs", "models\\CAR_Instruments\\Guitar\\Schecter\\GTR_sch_sc_Knob_U3", "", ""},
    {"CAS_Guitar_Knobs", "SCHECTER_SERIEC_DS_Knobs", "models\\CAR_Instruments\\Guitar\\Schecter\\GTR_sch_sc_Knob_DS", "", ""},
    {"CAS_Guitar_Knobs", "SCHECTER_ULTRA_III_Knobs", "models\\CAR_Instruments\\Guitar\\Schecter\\GTR_sch_u3_Knob", "", ""},
    {"CAS_Guitar_Knobs", "SCHECTER_ULTRA_III_SC_Knobs", "models\\CAR_Instruments\\Guitar\\Schecter\\GTR_sch_u3_Knob_SC", "", ""},
    {"CAS_Guitar_Knobs", "SCHECTER_ULTRA_III_DS_Knobs", "models\\CAR_Instruments\\Guitar\\Schecter\\GTR_sch_u3_Knob_DS", "", ""},
    {"CAS_Guitar_Knobs", "SCHECTER_DEVIL_SPINE_Knobs", "models\\CAR_Instruments\\Guitar\\Schecter\\GTR_sch_ds_Knob", "", ""},
    {"CAS_Guitar_Knobs", "SCHECTER_DEVIL_SPINE_SC_Knobs", "models\\CAR_Instruments\\Guitar\\Schecter\\GTR_sch_ds_Knob_SC", "", ""},
    {"CAS_Guitar_Knobs", "SCHECTER_DEVIL_SPINE_U3_Knobs", "models\\CAR_Instruments\\Guitar\\Schecter\\GTR_sch_ds_Knob_U3", "", ""},
    {"CAS_Guitar_Pickups", "PRS_CUSTOM24_pickup1", "models\\CAR_Instruments\\Guitar\\PRS\\GTR_PRS_C24_Pickup_x1", "", ""},
    {"CAS_Guitar_Pickups", "PRS_CUSTOM24_pickup2", "models\\CAR_Instruments\\Guitar\\PRS\\GTR_prs_c24_pickup", "", ""},
    {"CAS_Guitar_Pickups", "PRS_CUSTOM24_pickup3", "models\\CAR_Instruments\\Guitar\\PRS\\GTR_PRS_C24_Pickup_x3", "", ""},
    {"CAS_Guitar_Pickups", "PRS_SC_250_pickup1", "models\\CAR_Instruments\\Guitar\\PRS\\GTR_PRS_250_Pickup_x1", "", ""},
    {"CAS_Guitar_Pickups", "PRS_SC_250_pickup2", "models\\CAR_Instruments\\Guitar\\PRS\\GTR_prs_250_pickup", "", ""},
    {"CAS_Guitar_Pickups", "PRS_SC_250_pickup3", "models\\CAR_Instruments\\Guitar\\PRS\\GTR_PRS_250_Pickup_x3", "", ""},
    {"CAS_Guitar_Pickups", "SCHECTER_SERIEC_Pickup1", "models\\CAR_Instruments\\Guitar\\Schecter\\GTR_SCH_SC_Pickup_x1", "", ""},
    {"CAS_Guitar_Pickups", "SCHECTER_SERIEC_Pickup2", "models\\CAR_Instruments\\Guitar\\Schecter\\GTR_sch_sc_Pickup", "", ""},
    {"CAS_Guitar_Pickups", "SCHECTER_SERIEC_Pickup3", "models\\CAR_Instruments\\Guitar\\Schecter\\GTR_SCH_SC_Pickup_x3", "", ""},
    {"CAS_Guitar_Pickups", "SCHECTER_ULTRA_III_Pickup1", "models\\CAR_Instruments\\Guitar\\Schecter\\GTR_SCH_U3_Pickup_x1", "", ""},
    {"CAS_Guitar_Pickups", "SCHECTER_ULTRA_III_Pickup2", "models\\CAR_Instruments\\Guitar\\Schecter\\GTR_SCH_U3_Pickup_x2", "", ""},
    {"CAS_Guitar_Pickups", "SCHECTER_ULTRA_III_Pickup3", "models\\CAR_Instruments\\Guitar\\Schecter\\GTR_sch_u3_Pickup", "", ""},
    {"CAS_Guitar_Pickups", "SCHECTER_DEVIL_SPINE_Pickup1", "models\\CAR_Instruments\\Guitar\\Schecter\\GTR_sch_ds_Pickup", "", ""},
    {"CAS_Guitar_Pickups", "SCHECTER_DEVIL_SPINE_Pickup2", "models\\CAR_Instruments\\Guitar\\Schecter\\GTR_SCH_DS_Pickup_x2", "", ""},
    {"CAS_Guitar_Pickups", "SCHECTER_DEVIL_SPINE_Pickup3", "models\\CAR_Instruments\\Guitar\\Schecter\\GTR_SCH_DS_Pickup_x3", "", ""},
};
constexpr WtPreset kGhshPresets[] = {
    {"GHSH_PRS_Custom24", "guitar", "PRS Custom 24", "CAS_Guitar_Body:PRS_CUSTOM24_body;CAS_Guitar_Neck:PRS_CUSTOM24_Fretboard;CAS_Guitar_Head:PRS_CUSTOM24_Headstock;CAS_Guitar_Pickguards:None;cas_guitar_bridges:PRS_CUSTOM24_bridge;CAS_Guitar_Knobs:PRS_CUSTOM24_knobs;CAS_Guitar_Pickups:PRS_CUSTOM24_pickup2", "", "CAS_Guitar_Body>tex\\models\\Car_Instruments\\Guitars\\prs\\GTR_prs_c24_D|tex\\models\\Car_Instruments\\Guitars\\prs\\GTR_prs_c24_trueskin_D,4;CAS_Guitar_Neck>tex\\models\\Car_Instruments\\Guitars\\PRS\\GTR_prs_c24_fretboard_24_D|tex\\models\\Characters\\Layers\\CAG\\GTR_prs_c24_inlay_D,4,grey_5;CAS_Guitar_Head>tex\\models\\CAR_Instruments\\Guitars\\PRS\\GTR_prs_c24_neckhead_D|tex\\models\\CAR_Instruments\\Guitars\\PRS\\GTR_prs_c24_neckhead_trueskin_D,4"},
    {"GHSH_PRS_SC250", "guitar", "PRS SC 250", "CAS_Guitar_Body:PRS_SC_250_Body;CAS_Guitar_Neck:PRS_SC_250_Fretboard;CAS_Guitar_Head:PRS_SC_250_Headstock;CAS_Guitar_Pickguards:None;cas_guitar_bridges:PRS_SC_250_bridge;CAS_Guitar_Knobs:PRS_SC_250_knobs;CAS_Guitar_Pickups:PRS_SC_250_pickup2", "", "CAS_Guitar_Body>tex\\models\\Car_Instruments\\Guitars\\prs\\GTR_prs_250_D|tex\\models\\Car_Instruments\\Guitars\\prs\\GTR_prs_250_trueskin_D,4;CAS_Guitar_Neck>tex\\models\\Car_Instruments\\Guitars\\PRS\\GTR_prs_250_fretboard_D|tex\\models\\Characters\\Layers\\CAG\\GTR_prs_250_inlay_D,4,grey_5;CAS_Guitar_Head>tex\\models\\CAR_Instruments\\Guitars\\PRS\\GTR_prs_250_neckhead_D|tex\\models\\CAR_Instruments\\Guitars\\PRS\\GTR_prs_250_neckhead_trueskin_D,4"},
    {"GHSH_Schecter_SeriesC", "guitar", "Schecter Series C", "CAS_Guitar_Body:SCHECTER_SERIEC_Body;CAS_Guitar_Neck:SCHECTER_SERIEC_Fretboard;CAS_Guitar_Head:SCHECTER_SERIEC_Headstock;CAS_Guitar_Pickguards:None;cas_guitar_bridges:SCHECTER_SERIEC_Bridge;CAS_Guitar_Knobs:SCHECTER_SERIEC_Knobs;CAS_Guitar_Pickups:SCHECTER_SERIEC_Pickup2", "", "CAS_Guitar_Body>tex\\models\\Car_Instruments\\Guitars\\SCHECTER\\GTR_sch_sc_D|tex\\models\\Car_Instruments\\Guitars\\SCHECTER\\GTR_sch_sc_trueskin_D,4;CAS_Guitar_Neck>tex\\models\\Car_Instruments\\Guitars\\SCHECTER\\GTR_sch_sc_fretboard_D|tex\\models\\Characters\\Layers\\CAG\\GTR_sch_sc_inlay_D,4,grey_5;CAS_Guitar_Head>tex\\models\\Car_Instruments\\Guitars\\schecter\\GTR_sch_sc_neckhead_D|tex\\models\\CAR_Instruments\\Guitars\\SCHECTER\\GTR_sch_sc_neckhead_trueskin_D,4"},
    {"GHSH_Schecter_UltraIII", "guitar", "Schecter Ultra III", "CAS_Guitar_Body:SCHECTER_ULTRA_III_Body;CAS_Guitar_Neck:SCHECTER_ULTRA_III_Fretboard;CAS_Guitar_Head:SCHECTER_ULTRA_III_Headstock;CAS_Guitar_Pickguards:SCHECTER_ULTRA_III_Pickguard;cas_guitar_bridges:SCHECTER_ULTRA_III_Bridge;CAS_Guitar_Knobs:SCHECTER_ULTRA_III_Knobs;CAS_Guitar_Pickups:SCHECTER_ULTRA_III_Pickup3", "", "CAS_Guitar_Body>tex\\models\\Car_Instruments\\Guitars\\SCHECTER\\GTR_sch_u3_D|tex\\models\\Car_Instruments\\Guitars\\SCHECTER\\GTR_sch_u3_trueskin_D,4;CAS_Guitar_Neck>tex\\models\\Car_Instruments\\Guitars\\SCHECTER\\GTR_sch_u3_fretboard_D|tex\\models\\Characters\\Layers\\CAG\\GTR_sch_u3_inlay_D,4,grey_5;CAS_Guitar_Head>tex\\models\\Car_Instruments\\Guitars\\schecter\\GTR_sch_u3_neckhead_D|tex\\models\\CAR_Instruments\\Guitars\\SCHECTER\\GTR_sch_u3_neckhead_trueskin_D,4"},
    {"GHSH_Schecter_DevilSpine", "guitar", "Schecter Devil Spine", "CAS_Guitar_Body:SCHECTER_DEVIL_SPINE_Body;CAS_Guitar_Neck:SCHECTER_DEVIL_SPINE_Fretboard;CAS_Guitar_Head:SCHECTER_DEVIL_SPINE_Headstock;CAS_Guitar_Pickguards:None;cas_guitar_bridges:SCHECTER_DEVIL_SPINE_Bridge;CAS_Guitar_Knobs:SCHECTER_DEVIL_SPINE_Knobs;CAS_Guitar_Pickups:SCHECTER_DEVIL_SPINE_Pickup1", "", "CAS_Guitar_Body>tex\\models\\Car_Instruments\\Guitars\\SCHECTER\\GTR_sch_ds_D|tex\\models\\Car_Instruments\\Guitars\\SCHECTER\\GTR_sch_ds_trueskin_D,4;CAS_Guitar_Neck>tex\\models\\Car_Instruments\\Guitars\\SCHECTER\\GTR_sch_ds_fretboard_D|tex\\models\\Characters\\Layers\\CAG\\GTR_sch_ds_Inlay_D,4,grey_5;CAS_Guitar_Head>tex\\models\\Car_Instruments\\Guitars\\schecter\\GTR_sch_ds_neckhead_D|tex\\models\\CAR_Instruments\\Guitars\\SCHECTER\\GTR_sch_ds_neckhead_trueskin_D,4"},
};
constexpr WtImage kGhshImages[] = {
    {"tex\\models\\Car_Instruments\\Guitars\\prs\\GTR_prs_c24_D", "models\\CAR_Instruments\\Guitar\\PRS\\GTR_prs_c24"},
    {"tex\\models\\Car_Instruments\\Guitars\\prs\\GTR_prs_c24_trueskin_D", ""},
    {"tex\\models\\Car_Instruments\\Guitars\\PRS\\GTR_prs_c24_fretboard_24_D", "models\\CAR_Instruments\\Guitar\\PRS\\GTR_PRS_C24_Fretboard_24"},
    {"tex\\models\\Characters\\Layers\\CAG\\GTR_prs_c24_inlay_D", ""},
    {"tex\\models\\CAR_Instruments\\Guitars\\PRS\\GTR_prs_c24_neckhead_D", "models\\CAR_Instruments\\Guitar\\PRS\\GTR_prs_c24_Neckhead"},
    {"tex\\models\\CAR_Instruments\\Guitars\\PRS\\GTR_prs_c24_neckhead_trueskin_D", ""},
    {"tex\\models\\Car_Instruments\\Guitars\\prs\\GTR_prs_250_D", "models\\CAR_Instruments\\Guitar\\PRS\\GTR_prs_250"},
    {"tex\\models\\Car_Instruments\\Guitars\\prs\\GTR_prs_250_trueskin_D", ""},
    {"tex\\models\\Car_Instruments\\Guitars\\PRS\\GTR_prs_250_fretboard_D", "models\\CAR_Instruments\\Guitar\\PRS\\GTR_prs_250_fretboard"},
    {"tex\\models\\Characters\\Layers\\CAG\\GTR_prs_250_inlay_D", ""},
    {"tex\\models\\CAR_Instruments\\Guitars\\PRS\\GTR_prs_250_neckhead_D", "models\\CAR_Instruments\\Guitar\\PRS\\GTR_prs_250_Neckhead"},
    {"tex\\models\\CAR_Instruments\\Guitars\\PRS\\GTR_prs_250_neckhead_trueskin_D", ""},
    {"tex\\models\\Car_Instruments\\Guitars\\SCHECTER\\GTR_sch_sc_D", "models\\CAR_Instruments\\Guitar\\Schecter\\GTR_sch_sc"},
    {"tex\\models\\Car_Instruments\\Guitars\\SCHECTER\\GTR_sch_sc_trueskin_D", ""},
    {"tex\\models\\Car_Instruments\\Guitars\\SCHECTER\\GTR_sch_sc_fretboard_D", "models\\CAR_Instruments\\Guitar\\Schecter\\GTR_sch_sc_Fretboard"},
    {"tex\\models\\Characters\\Layers\\CAG\\GTR_sch_sc_inlay_D", ""},
    {"tex\\models\\Car_Instruments\\Guitars\\schecter\\GTR_sch_sc_neckhead_D", "models\\CAR_Instruments\\Guitar\\Schecter\\GTR_sch_sc_Neckhead"},
    {"tex\\models\\CAR_Instruments\\Guitars\\SCHECTER\\GTR_sch_sc_neckhead_trueskin_D", ""},
    {"tex\\models\\Car_Instruments\\Guitars\\SCHECTER\\GTR_sch_u3_D", "models\\CAR_Instruments\\Guitar\\Schecter\\GTR_sch_u3"},
    {"tex\\models\\Car_Instruments\\Guitars\\SCHECTER\\GTR_sch_u3_trueskin_D", ""},
    {"tex\\models\\Car_Instruments\\Guitars\\SCHECTER\\GTR_sch_u3_fretboard_D", "models\\CAR_Instruments\\Guitar\\Schecter\\GTR_sch_u3_Fretboard"},
    {"tex\\models\\Characters\\Layers\\CAG\\GTR_sch_u3_inlay_D", ""},
    {"tex\\models\\Car_Instruments\\Guitars\\schecter\\GTR_sch_u3_neckhead_D", "models\\CAR_Instruments\\Guitar\\Schecter\\GTR_sch_u3_Neckhead"},
    {"tex\\models\\CAR_Instruments\\Guitars\\SCHECTER\\GTR_sch_u3_neckhead_trueskin_D", ""},
    {"tex\\models\\Car_Instruments\\Guitars\\SCHECTER\\GTR_sch_ds_D", "models\\CAR_Instruments\\Guitar\\Schecter\\GTR_sch_ds"},
    {"tex\\models\\Car_Instruments\\Guitars\\SCHECTER\\GTR_sch_ds_trueskin_D", ""},
    {"tex\\models\\Car_Instruments\\Guitars\\SCHECTER\\GTR_sch_ds_fretboard_D", "models\\CAR_Instruments\\Guitar\\Schecter\\GTR_sch_ds_Fretboard"},
    {"tex\\models\\Characters\\Layers\\CAG\\GTR_sch_ds_Inlay_D", ""},
    {"tex\\models\\Car_Instruments\\Guitars\\schecter\\GTR_sch_ds_neckhead_D", "models\\CAR_Instruments\\Guitar\\Schecter\\GTR_sch_ds_Neckhead"},
    {"tex\\models\\CAR_Instruments\\Guitars\\SCHECTER\\GTR_sch_ds_neckhead_trueskin_D", ""},
};
constexpr const char* kGhshInstrumentPaks[] = {"DATA/PAK/CAS/cas_guitarpak.pak.xen", "DATA/PAK/CAS/cas_guitarpak_nh.pak.xen",
                                               "DATA/PAK/CAS/cas_guitarpak_finishes_0.pak.xen"};

// A look's own guitar and bass presets, by its character (WtLook::who): "" for the game's default (WtGame).
struct WtLookInstruments {
  const char* who;
  const char* guitar;
  const char* bass;
};
// GH Metallica's band instruments: the 42 presets James, Kirk and Rob play in its
// songs and four of the profiles' own, with every part they name that WoR lacks (WoR's own parts by their id), their
// colours and the fretboards' inlays (cap) and the images those name that WoR lacks; its songs' band, each member's
// instrument in them.
// Made by our build_ghm_instruments.py --table.
constexpr WtPart kGhmParts[] = {
    {"CAS_Guitar_Body", "GTR1_ESP_Truckster_01", "models\\CAR_Instruments\\Guitar\\esp\\GTR1_ESP_Truckster_01", "CAS_Guitar_Pickguards:none;CAS_Guitar_Pickups:GTR1_ESP_EMG_Pkup_2;CAS_Guitar_Knobs:GTR1_ESP_Knob_10_03;cas_guitar_bridges:GTR1_ESP_Bridge_01", ""},
    {"CAS_Guitar_Body", "GTR2_ESP_Truckster_02", "models\\CAR_Instruments\\Guitar\\esp\\GTR2_ESP_Truckster_02", "CAS_Guitar_Pickguards:none;CAS_Guitar_Pickups:GTR1_ESP_EMG_Pkup_2;CAS_Guitar_Knobs:GTR1_ESP_Knob_10_03;cas_guitar_bridges:GTR1_ESP_Bridge_01", ""},
    {"CAS_Guitar_Body", "GTR5_Cliff_Burton", "models\\CAR_Instruments\\Guitar\\esp\\GTR5_Cliff_Burton", "CAS_Guitar_Pickguards:GTR5_Pickguard_01;CAS_Guitar_Pickups:GTR1_ESP_EMG_Pkup_2;CAS_Guitar_Knobs:GTR5_ESP_Knob_10_03,none;cas_guitar_bridges:GTR5_ESP_Bridge_05", ""},
    {"CAS_Guitar_Body", "GTR6_Iron_Cross", "models\\CAR_Instruments\\Guitar\\esp\\GTR6_Iron_Cross", "CAS_Guitar_Pickguards:GTR5_Pickguard_01;CAS_Guitar_Pickups:GTR6_Pkup_Worngold_2;CAS_Guitar_Knobs:GTR6_Knob_1_03;cas_guitar_bridges:GTR6_Bridge_03", ""},
    {"CAS_Guitar_Body", "GTR8_ESP_Spider", "models\\CAR_Instruments\\Guitar\\esp\\GTR8_ESP_Spider", "CAS_Guitar_Pickguards:none;CAS_Guitar_Pickups:GTR8_ESP_EMG_Pkup;CAS_Guitar_Knobs:GTR8_ESP_Knob_10_03,none;cas_guitar_bridges:GTR8_Bridge_FR", ""},
    {"CAS_Guitar_Body", "GTR10_Red_Eclipse", "models\\CAR_Instruments\\Guitar\\esp\\GTR10_Red_Eclipse", "CAS_Guitar_Pickguards:none;CAS_Guitar_Pickups:GTR6_Pkup_Worngold_2;CAS_Guitar_Knobs:GTR10_Knob1_03;cas_guitar_bridges:GTR10_Bridge_04;CAS_Guitar_Head:GTR10_Neckhead", ""},
    {"CAS_Guitar_Body", "GTR11_Midnight_Eclipse", "models\\CAR_Instruments\\Guitar\\esp\\GTR11_Midnight_Eclipse", "CAS_Guitar_Pickguards:none;CAS_Guitar_Pickups:GTR6_Pkup_Worngold_2;CAS_Guitar_Knobs:GTR11_Knob1_04;cas_guitar_bridges:GTR11_Bridge_06;CAS_Guitar_Head:GTR11_Neckhead", ""},
    {"CAS_Guitar_Body", "GTR12_Rat_Rod", "models\\CAR_Instruments\\Guitar\\esp\\GTR12_Rat_Rod", "CAS_Guitar_Pickups:GTR12_ESP_Pkup_2;CAS_Guitar_Knobs:GTR12_ESP_Knob_10_3,none;cas_guitar_bridges:GTR12_ESP_Bridge_12;CAS_Guitar_Head:GTR12_Neckhead12", ""},
    {"CAS_Guitar_Body", "GTR14_Tiger_Stripe", "models\\CAR_Instruments\\Guitar\\esp\\GTR14_Tiger_Stripe", "CAS_Guitar_Pickups:GTR14_Pkup_Worngold_14;CAS_Guitar_Knobs:GTR14_Knob1_04;cas_guitar_bridges:GTR14_Bridge_14;CAS_Guitar_Head:GTR14_Neckhead", ""},
    {"CAS_Guitar_Body", "GTR_31b_Grynch", "models\\CAR_Instruments\\Guitar\\esp\\GTR_31b_Grynch", "CAS_Guitar_Pickguards:none;CAS_Guitar_Pickups:GTR31b_Grynch_EMG;CAS_Guitar_Knobs:GTR_31B_KNOBS_VPR;cas_guitar_bridges:GTR31_Bridge_TMatic;CAS_Guitar_Head:GTR31b_NeckHead;CAS_Guitar_Neck:GTR_Fretboard_24", ""},
    {"CAS_Guitar_Body", "GTR33_ESP_KH2", "models\\CAR_Instruments\\Guitar\\esp\\GTR33_ESP_KH2", "CAS_Guitar_Pickguards:none;CAS_Guitar_Pickups:GTR33_Pickup_EMG,GTR33_Pickup_A,GTR33_Pickup_B,GTR33_Pickup_E,GTR33_Pickup_F,GTR33_Pickup_Gold;CAS_Guitar_Knobs:GTR33_Knobs_KH2,GTR_33_KNOBS_B,GTR_33_KNOBS_C,GTR_33_KNOBS_C,GTR_33_KNOBS_D,GTR_33_KNOBS_E;cas_guitar_bridges:GTR33_Bridge_FR;CAS_Guitar_Head:GTR33_NeckHead;CAS_Guitar_Neck:GTR33_FBoard_KH2Vint", ""},
    {"CAS_Guitar_Body", "GTR33_Boris", "models\\CAR_Instruments\\Guitar\\esp\\GTR33_Boris", "CAS_Guitar_Pickguards:none;CAS_Guitar_Pickups:GTR33_Pickup_BORIS;CAS_Guitar_Knobs:GTR33_Knobs_KH2;cas_guitar_bridges:GTR33_Brdg_StrgThru;CAS_Guitar_Head:GTR33D_NekHed;CAS_Guitar_Neck:GTR33D_FBoard_BRS", ""},
    {"CAS_Guitar_Body", "GTR33D_Bride", "models\\CAR_Instruments\\Guitar\\esp\\GTR33D_Bride", "CAS_Guitar_Pickguards:none;CAS_Guitar_Pickups:GTR33_Pickup_Bride;CAS_Guitar_Knobs:GTR33_Knobs_KH2;cas_guitar_bridges:GTR33_Hardware01Z;CAS_Guitar_Head:GTR33Brideshead;CAS_Guitar_Neck:GTR_FBoard_V1000", ""},
    {"CAS_Guitar_Body", "GTR33_Drac", "models\\CAR_Instruments\\Guitar\\esp\\GTR33D_Drac", "CAS_Guitar_Pickguards:none;CAS_Guitar_Pickups:GTR33_Pickup_Drac;CAS_Guitar_Knobs:GTR33_Knobs_KH2;cas_guitar_bridges:GTR33_Hardware01Z;CAS_Guitar_Head:GTR33_NekHed_Drac;CAS_Guitar_Neck:GTR33D_FBoard_BRS", ""},
    {"CAS_Guitar_Body", "GTR33_Mummy", "models\\CAR_Instruments\\Guitar\\esp\\GTR33_Mummy", "CAS_Guitar_Pickguards:none,GTR33_Switch01;CAS_Guitar_Pickups:GTR33_Pickup_MUM;CAS_Guitar_Knobs:GTR33_Knobs_KH2;cas_guitar_bridges:GTR33_Hardware01Z;CAS_Guitar_Head:GTR33_NekHed;CAS_Guitar_Neck:GTR33_FBoard_MUM", ""},
    {"CAS_Guitar_Body", "GTR33_ANNI", "models\\CAR_Instruments\\Guitar\\esp\\GTR33_ANNI", "CAS_Guitar_Pickguards:none;CAS_Guitar_Pickups:GTR33_EMG;CAS_Guitar_Knobs:GTR33_Knobs_KH2;cas_guitar_bridges:GTR33_Hardware01Z;CAS_Guitar_Head:GTR33D_NekHed;CAS_Guitar_Neck:GTR_Fretboard_24", ""},
    {"CAS_Guitar_Body", "GTR38_WAVE", "models\\CAR_Instruments\\Guitar\\ESP\\GTR38_WV", "CAS_Guitar_Pickguards:none;CAS_Guitar_Pickups:GTR38_Pickup;CAS_Guitar_Knobs:GTR37_Knobs01;cas_guitar_bridges:GTR37_Bridge;CAS_Guitar_Head:GTR38_Neckhead;CAS_Guitar_Neck:GTR_FBoard_22B", ""},
    {"CAS_Guitar_Body", "GTR12b_ESP_BC", "models\\CAR_Instruments\\Guitar\\ESP\\GTR12b_ESP_BC", "CAS_Guitar_Pickguards:GTR12b_ESP_PG;CAS_Guitar_Pickups:GTR12b_Pkup_EMG;CAS_Guitar_Knobs:GTR12b_Knob;cas_guitar_bridges:GTR12b_Bridge;CAS_Guitar_Head:GTR12b_Neckhead;CAS_Guitar_Neck:GTR_Fretboard_04", ""},
    {"CAS_Guitar_Body", "GTR12g_ESP_GR", "models\\CAR_Instruments\\Guitar\\ESP\\GTR12g_ESP_GR", "CAS_Guitar_Pickguards:none;CAS_Guitar_Pickups:GTR12b_Pkup_EMG;CAS_Guitar_Knobs:GTR12c_Knob;cas_guitar_bridges:GTR12c_Bridge;CAS_Guitar_Head:GTR12g_Neckhead;CAS_Guitar_Neck:GTR_Fretboard_01", ""},
    {"CAS_Guitar_Body", "GTR12D_ESP_CH", "models\\CAR_Instruments\\Guitar\\ESP\\GTR12D_ESP_CH", "CAS_Guitar_Pickguards:GTR12D_PG;CAS_Guitar_Pickups:GTR12b_Pkup_EMG;CAS_Guitar_Knobs:GTR12d_Knob;cas_guitar_bridges:GTR12D_Bridge;CAS_Guitar_Head:GTR12D_Neckhead;CAS_Guitar_Neck:GTR_Fretboard_04", ""},
    {"CAS_Guitar_Body", "GTR12E_ESP_FD", "models\\CAR_Instruments\\Guitar\\ESP\\GTR12E_ESP_FD", "CAS_Guitar_Pickguards:GTR12E_ESP_PG;CAS_Guitar_Pickups:GTR12e_Pkup_EMG;CAS_Guitar_Knobs:GTR12e_Knob;cas_guitar_bridges:GTR_Bridge12E;CAS_Guitar_Head:GTR12E_Neckhead;CAS_Guitar_Neck:GTR_Fretboard_04", ""},
    {"CAS_Guitar_Body", "gtr12H_esp_KEA", "models\\CAR_Instruments\\Guitar\\ESP\\gtr12H_esp_KEA", "CAS_Guitar_Pickguards:GTR12H_ESP_PG;CAS_Guitar_Pickups:GTR12b_Pkup_EMG;CAS_Guitar_Knobs:GTR12H_Knob;cas_guitar_bridges:GTR12H_Bridge;CAS_Guitar_Head:GTR12H_Neckhead;CAS_Guitar_Neck:GTR_Fretboard_04", ""},
    {"CAS_Guitar_Body", "GTR62b_ESP_Jack", "models\\CAR_Instruments\\Guitar\\ESP\\GTR62b_ESP_Jack", "CAS_Guitar_Pickguards:GTR62b_ESP_PG1;CAS_Guitar_Pickups:GTR60b_Pkup_EMG;CAS_Guitar_Knobs:GTR62b_Knob_Type01;cas_guitar_bridges:GTR_Hardware62;CAS_Guitar_Head:GTR62b_Neckhead;CAS_Guitar_Neck:GTR_Fretboard_24", ""},
    {"CAS_Guitar_Body", "GTR63_ESP_EX", "models\\CAR_Instruments\\Guitar\\ESP\\GTR63_ESP_EX", "CAS_Guitar_Pickguards:none;CAS_Guitar_Pickups:GTR60b_Pkup_EMG;CAS_Guitar_Knobs:GTR63_Knob_Type1;cas_guitar_bridges:GTR_Hardware63c;CAS_Guitar_Head:GTR63_Neckhead;CAS_Guitar_Neck:GTR_Fretboard_01", ""},
    {"CAS_Guitar_Body", "GTR63c_ESP_EX", "models\\CAR_Instruments\\Guitar\\ESP\\GTR63c_ESP_EX", "CAS_Guitar_Pickguards:none;CAS_Guitar_Pickups:GTR63c_Pkup_EMG;CAS_Guitar_Knobs:GTR63c_Knob_Type1;cas_guitar_bridges:GTR_Hardware63c;CAS_Guitar_Head:GTR63c_Neckhead;CAS_Guitar_Neck:GTR_Fretboard_01", ""},
    {"CAS_Guitar_Body", "GTR63d_ESP_EX", "models\\CAR_Instruments\\Guitar\\ESP\\GTR63d_ESP_EX", "CAS_Guitar_Pickguards:none;CAS_Guitar_Pickups:GTR60b_Pkup_EMG;CAS_Guitar_Knobs:GTR63_Knob_Type1;cas_guitar_bridges:GTR_Hardware63c;CAS_Guitar_Head:GTR63d_Neckhead;CAS_Guitar_Neck:GTR_Fretboard_01", ""},
    {"CAS_Guitar_Body", "GTR63e_ESP_EX", "models\\CAR_Instruments\\Guitar\\ESP\\GTR63e_ESP_EX", "CAS_Guitar_Pickguards:gtr63e_esp_pg1;CAS_Guitar_Pickups:GTR60b_Pkup_EMG;CAS_Guitar_Knobs:GTR63_Knob_Type1;cas_guitar_bridges:GTR_Hardware63c;CAS_Guitar_Head:GTR63e_Neckhead;CAS_Guitar_Neck:GTR_Fretboard_01", ""},
    {"CAS_Guitar_Body", "GTR63g_ESP_EX", "models\\CAR_Instruments\\Guitar\\ESP\\GTR63g_ESP_EX", "CAS_Guitar_Pickguards:none;CAS_Guitar_Pickups:GTR63c_Pkup_EMG;CAS_Guitar_Knobs:GTR63g_Knob_Type1;cas_guitar_bridges:GTR_Hardware63c;CAS_Guitar_Head:GTR63g_Neckhead;CAS_Guitar_Neck:GTR_Fretboard_01", ""},
    {"CAS_Guitar_Neck", "GTR_Fretboard24_01", "models\\CAR_Instruments\\Guitar\\ESP\\GTR_Fretboard24_01", "", ""},
    {"CAS_Guitar_Neck", "GTR_Fretboard_24", "models\\CAR_Instruments\\Guitar\\ESP\\GTR_FBoard_ESP_24Fret", "", ""},
    {"CAS_Guitar_Neck", "GTR_FBoard_V1000", "models\\CAR_Instruments\\Guitar\\ESP\\GTR_FBoard_V1000", "", ""},
    {"CAS_Guitar_Neck", "GTR31_FBoard_Gryn", "models\\CAR_Instruments\\Guitar\\ESP\\GTR31_FBoard_Gryn", "", ""},
    {"CAS_Guitar_Neck", "GTR33_FBoard_MUM", "models\\CAR_Instruments\\Guitar\\ESP\\GTR33_FBoard_MUM", "", ""},
    {"CAS_Guitar_Neck", "GTR33D_FBoard_BRS", "models\\CAR_Instruments\\Guitar\\ESP\\GTR33D_FBoard_BRS", "", ""},
    {"CAS_Guitar_Neck", "GTR_FBoard_22B", "models\\CAR_Instruments\\Guitar\\ESP\\GTR_FBoard_22B", "", ""},
    {"CAS_Guitar_Neck", "GTR33_FBoard_KH2Vint", "models\\CAR_Instruments\\Guitar\\ESP\\GTR33_FBoard_KH2Vint", "", ""},
    {"CAS_Guitar_Neck", "GTR33_FBoard_Drac", "models\\CAR_Instruments\\Guitar\\ESP\\GTR33_FBoard_Drac", "", ""},
    {"CAS_Guitar_Head", "GTR1_Neckhead_01", "models\\CAR_Instruments\\Guitar\\ESP\\GTR1_Neckhead_01", "", ""},
    {"CAS_Guitar_Head", "GTR2_Neckhead_02", "models\\CAR_Instruments\\Guitar\\ESP\\GTR2_Neckhead_02", "", ""},
    {"CAS_Guitar_Head", "GTR5_Neckhead", "models\\CAR_Instruments\\Guitar\\ESP\\GTR5_Neckhead", "", ""},
    {"CAS_Guitar_Head", "GTR6_Neckhead", "models\\CAR_Instruments\\Guitar\\ESP\\GTR6_Neckhead", "", ""},
    {"CAS_Guitar_Head", "GTR8_Neckhead", "models\\CAR_Instruments\\Guitar\\ESP\\GTR8_Neckhead", "", ""},
    {"CAS_Guitar_Head", "GTR10_Neckhead", "models\\CAR_Instruments\\Guitar\\ESP\\GTR10_Neckhead", "", ""},
    {"CAS_Guitar_Head", "GTR11_Neckhead", "models\\CAR_Instruments\\Guitar\\ESP\\GTR11_Neckhead", "", ""},
    {"CAS_Guitar_Head", "GTR12_Neckhead12", "models\\CAR_Instruments\\Guitar\\ESP\\GTR12_Neckhead12", "", ""},
    {"CAS_Guitar_Head", "GTR14_Neckhead", "models\\CAR_Instruments\\Guitar\\ESP\\GTR14_Neckhead", "", ""},
    {"CAS_Guitar_Head", "GTR31b_NeckHead", "models\\CAR_Instruments\\Guitar\\ESP\\GTR31b_Neckhead", "", ""},
    {"CAS_Guitar_Head", "GTR33_NekHed_Drac", "models\\CAR_Instruments\\Guitar\\ESP\\GTR33_NekHed_Drac", "", ""},
    {"CAS_Guitar_Head", "GTR33Brideshead", "models\\CAR_Instruments\\Guitar\\ESP\\GTR33Brideshead", "", ""},
    {"CAS_Guitar_Head", "GTR12b_Neckhead", "models\\CAR_Instruments\\Guitar\\ESP\\GTR12b_Neckhead", "", ""},
    {"CAS_Guitar_Head", "GTR12g_Neckhead", "models\\CAR_Instruments\\Guitar\\ESP\\GTR12g_Neckhead", "", ""},
    {"CAS_Guitar_Head", "GTR12D_Neckhead", "models\\CAR_Instruments\\Guitar\\ESP\\GTR12D_Neckhead", "", ""},
    {"CAS_Guitar_Head", "GTR12E_Neckhead", "models\\CAR_Instruments\\Guitar\\ESP\\GTR12E_Neckhead", "", ""},
    {"CAS_Guitar_Head", "GTR12H_Neckhead", "models\\CAR_Instruments\\Guitar\\ESP\\GTR12H_Neckhead", "", ""},
    {"CAS_Guitar_Head", "GTR62b_Neckhead", "models\\CAR_Instruments\\Guitar\\ESP\\GTR62b_Neckhead", "", ""},
    {"CAS_Guitar_Head", "GTR63c_Neckhead", "models\\CAR_Instruments\\Guitar\\ESP\\GTR63c_Neckhead", "", ""},
    {"CAS_Guitar_Head", "GTR63d_Neckhead", "models\\CAR_Instruments\\Guitar\\ESP\\GTR63d_Neckhead", "", ""},
    {"CAS_Guitar_Head", "GTR63e_Neckhead", "models\\CAR_Instruments\\Guitar\\ESP\\GTR63e_Neckhead", "", ""},
    {"CAS_Guitar_Head", "GTR63g_Neckhead", "models\\CAR_Instruments\\Guitar\\ESP\\GTR63g_Neckhead", "", ""},
    {"CAS_Guitar_Head", "GTR33_NeckHead", "models\\CAR_Instruments\\Guitar\\ESP\\GTR33_Neckhead", "", ""},
    {"CAS_Guitar_Head", "GTR33_NekHed", "models\\CAR_Instruments\\Guitar\\ESP\\GTR33_NekHed_MUM", "", ""},
    {"CAS_Guitar_Pickguards", "GTR12b_ESP_PG", "models\\CAR_Instruments\\Guitar\\ESP\\GTR12b_ESP_PG", "", ""},
    {"CAS_Guitar_Pickguards", "GTR12D_PG", "models\\CAR_Instruments\\Guitar\\ESP\\GTR12D_PG", "", ""},
    {"CAS_Guitar_Pickguards", "GTR12E_ESP_PG", "models\\CAR_Instruments\\Guitar\\ESP\\GTR12E_ESP_PG", "", ""},
    {"CAS_Guitar_Pickguards", "GTR12H_ESP_PG", "models\\CAR_Instruments\\Guitar\\ESP\\GTR12H_ESP_PG", "", ""},
    {"CAS_Guitar_Pickguards", "GTR62b_ESP_PG1", "models\\CAR_Instruments\\Guitar\\ESP\\GTR62b_ESP_PG1", "", ""},
    {"CAS_Guitar_Pickguards", "gtr63e_esp_pg1", "models\\CAR_Instruments\\Guitar\\ESP\\GTR63e_ESP_PG1", "", ""},
    {"cas_guitar_bridges", "GTR1_ESP_Bridge_01", "models\\CAR_Instruments\\Guitar\\ESP\\GTR1_ESP_Bridge_01", "", ""},
    {"cas_guitar_bridges", "GTR5_ESP_Bridge_05", "models\\CAR_Instruments\\Guitar\\ESP\\GTR5_ESP_Bridge_05", "", ""},
    {"cas_guitar_bridges", "GTR6_Bridge_03", "models\\CAR_Instruments\\Guitar\\ESP\\GTR6_Bridge_03", "", ""},
    {"cas_guitar_bridges", "GTR8_Bridge_FR", "models\\CAR_Instruments\\Guitar\\ESP\\GTR8_Bridge_FR", "", "guitar_string_start=ESP_KH_Spider_Bridge_String_Start:start_push_out_dist=0.0221,start_spacing=0.01125,start_extend_left_dist=0.038,start_move_up_dist=0.027"},
    {"cas_guitar_bridges", "GTR10_Bridge_04", "models\\CAR_Instruments\\Guitar\\ESP\\GTR10_Bridge_04", "", ""},
    {"cas_guitar_bridges", "GTR11_Bridge_06", "models\\CAR_Instruments\\Guitar\\ESP\\GTR11_Bridge_06", "", ""},
    {"cas_guitar_bridges", "GTR14_Bridge_14", "models\\CAR_Instruments\\Guitar\\ESP\\GTR14_Bridge_14", "", ""},
    {"cas_guitar_bridges", "GTR12b_Bridge", "models\\CAR_Instruments\\Guitar\\ESP\\GTR12b_Bridge", "", "guitar_string_start=GTR12b_Bridge_start_properties:start_push_out_dist=0.015,start_spacing=0.01125,start_extend_left_dist=0.047,start_move_up_dist=0.0275,num_strings=6|guitar_string_end=GTR12b_Bridge_end_properties:end_push_out_dist=0.013,end_spacing=0.008,end_extend_right=0.717,end_move_up_dist=0.018"},
    {"cas_guitar_bridges", "GTR12c_Bridge", "models\\CAR_Instruments\\Guitar\\ESP\\GTR12c_Bridge", "", "guitar_string_start=GTR12c_Bridge_start_properties:start_push_out_dist=0.022,start_spacing=0.01125,start_extend_left_dist=0.031,start_move_up_dist=0.0275,num_strings=6|guitar_string_end=GTR12c_Bridge_end_properties:end_push_out_dist=0.013,end_spacing=0.008,end_extend_right=0.717,end_move_up_dist=0.018"},
    {"cas_guitar_bridges", "GTR12D_Bridge", "models\\CAR_Instruments\\Guitar\\ESP\\GTR12D_Bridge", "", "guitar_string_start=GTR12D_Bridge_start_properties:start_push_out_dist=0.022,start_spacing=0.01125,start_extend_left_dist=0.037,start_move_up_dist=0.0275,num_strings=6|guitar_string_end=GTR12D_Bridge_end_properties:end_push_out_dist=0.013,end_spacing=0.008,end_extend_right=0.717,end_move_up_dist=0.018"},
    {"cas_guitar_bridges", "GTR_Bridge12E", "models\\CAR_Instruments\\Guitar\\ESP\\GTR_Bridge12E", "", "guitar_string_start=GTR_Bridge12E_start_properties:start_push_out_dist=0.022,start_spacing=0.01125,start_extend_left_dist=0.061,start_move_up_dist=0.0275,num_strings=6|guitar_string_end=GTR_Bridge12E_end_properties:end_push_out_dist=0.013,end_spacing=0.008,end_extend_right=0.717,end_move_up_dist=0.018"},
    {"cas_guitar_bridges", "GTR12H_Bridge", "models\\CAR_Instruments\\Guitar\\ESP\\GTR12H_Bridge", "", "guitar_string_start=GTR12H_Bridge_start_properties:start_push_out_dist=0.022,start_spacing=0.01125,start_extend_left_dist=0.042,start_move_up_dist=0.0275,num_strings=6|guitar_string_end=GTR12H_Bridge_end_properties:end_push_out_dist=0.013,end_spacing=0.008,end_extend_right=0.717,end_move_up_dist=0.018"},
    {"cas_guitar_bridges", "GTR12_ESP_Bridge_12", "models\\CAR_Instruments\\Guitar\\ESP\\GTR12_ESP_Bridge_12", "", "guitar_string_start=ESP_JH_RatRod_String_Start:start_push_out_dist=0.0221,start_spacing=0.01125,start_extend_left_dist=0.008,start_move_up_dist=0.027"},
    {"cas_guitar_bridges", "GTR31_Bridge_TMatic", "models\\CAR_Instruments\\Guitar\\ESP\\GTR31_Bridge_TMZ", "", ""},
    {"cas_guitar_bridges", "GTR33_Hardware01Z", "models\\CAR_Instruments\\Guitar\\ESP\\GTR33_Hardware01Z", "", ""},
    {"cas_guitar_bridges", "GTR33_Hardware02", "models\\CAR_Instruments\\Guitar\\ESP\\GTR33_Bridge_FR", "", ""},
    {"cas_guitar_bridges", "GTR33_Brdg_StrgThru", "models\\CAR_Instruments\\Guitar\\ESP\\GTR33_Brdg_ST", "", ""},
    {"cas_guitar_bridges", "GTR37_Bridge", "models\\CAR_Instruments\\Guitar\\ESP\\GTR37_Bridge", "", ""},
    {"cas_guitar_bridges", "GTR_Hardware62", "models\\CAR_Instruments\\Guitar\\ESP\\GTR_Hardware62", "", "guitar_string_start=GTR_Hardware60b_start_properties:start_push_out_dist=0.02065,start_spacing=0.01125,start_extend_left_dist=0.0312,start_move_up_dist=0.0275,num_strings=6|guitar_string_end=GTR_Hardware60b_end_properties:end_push_out_dist=0.013,end_spacing=0.008,end_extend_right=0.717,end_move_up_dist=0.018"},
    {"cas_guitar_bridges", "GTR_Hardware02b", "models\\CAR_Instruments\\Guitar\\ESP\\GTR33_Bridge_FR", "", ""},
    {"cas_guitar_bridges", "GTR_Hardware63c", "models\\CAR_Instruments\\Guitar\\ESP\\GTR_Hardware63c", "", "guitar_string_start=GTR_Hardware63c_start_properties:start_push_out_dist=0.02065,start_spacing=0.01125,start_extend_left_dist=0.0305,start_move_up_dist=0.0275,num_strings=6|guitar_string_end=GTR_Hardware63c_end_properties:end_push_out_dist=0.013,end_spacing=0.008,end_extend_right=0.717,end_move_up_dist=0.018"},
    {"CAS_Guitar_Knobs", "GTR1_ESP_Knob_10_03", "models\\CAR_Instruments\\Guitar\\ESP\\GTR1_ESP_Knob_10_03", "", ""},
    {"CAS_Guitar_Knobs", "GTR5_ESP_Knob_10_03", "models\\CAR_Instruments\\Guitar\\ESP\\GTR5_ESP_Knob_10_03", "", ""},
    {"CAS_Guitar_Knobs", "GTR6_Knob_1_03", "models\\CAR_Instruments\\Guitar\\ESP\\GTR6_Knob_1_03", "", ""},
    {"CAS_Guitar_Knobs", "GTR8_ESP_Knob_10_03", "models\\CAR_Instruments\\Guitar\\ESP\\GTR8_ESP_Knob_10_03", "", ""},
    {"CAS_Guitar_Knobs", "GTR10_Knob1_03", "models\\CAR_Instruments\\Guitar\\ESP\\GTR10_Knob1_03", "", ""},
    {"CAS_Guitar_Knobs", "GTR11_Knob1_04", "models\\CAR_Instruments\\Guitar\\ESP\\GTR11_Knob1_04", "", ""},
    {"CAS_Guitar_Knobs", "GTR12_ESP_Knob_10_3", "models\\CAR_Instruments\\Guitar\\ESP\\GTR12_ESP_Knob_10_3", "", ""},
    {"CAS_Guitar_Knobs", "GTR14_Knob1_04", "models\\CAR_Instruments\\Guitar\\ESP\\GTR14_Knob1_04", "", ""},
    {"CAS_Guitar_Knobs", "GTR12b_Knob", "models\\CAR_Instruments\\Guitar\\ESP\\GTR12b_Knob", "", ""},
    {"CAS_Guitar_Knobs", "GTR12c_Knob", "models\\CAR_Instruments\\Guitar\\ESP\\GTR12c_Knob", "", ""},
    {"CAS_Guitar_Knobs", "GTR12d_Knob", "models\\CAR_Instruments\\Guitar\\ESP\\GTR12d_Knob", "", ""},
    {"CAS_Guitar_Knobs", "GTR12e_Knob", "models\\CAR_Instruments\\Guitar\\ESP\\GTR12e_Knob", "", ""},
    {"CAS_Guitar_Knobs", "GTR12H_Knob", "models\\CAR_Instruments\\Guitar\\ESP\\GTR12H_Knob", "", ""},
    {"CAS_Guitar_Knobs", "GTR_31B_KNOBS_VPR", "models\\CAR_Instruments\\Guitar\\ESP\\GTR_31b_KNOBS_VPR", "", ""},
    {"CAS_Guitar_Knobs", "GTR33_Knobs_KH2", "models\\CAR_Instruments\\Guitar\\ESP\\GTR_33_KNOBS_KH2", "", ""},
    {"CAS_Guitar_Knobs", "GTR37_Knobs01", "models\\CAR_Instruments\\Guitar\\ESP\\GTR37_Knobs01", "", ""},
    {"CAS_Guitar_Knobs", "GTR62b_Knob_Type01", "models\\CAR_Instruments\\Guitar\\ESP\\GTR62b_Knob_Type01", "", ""},
    {"CAS_Guitar_Knobs", "GTR63_Knob_Type1", "models\\CAR_Instruments\\Guitar\\ESP\\GTR63_Knob_Type1", "", ""},
    {"CAS_Guitar_Knobs", "GTR63c_Knob_Type1", "models\\CAR_Instruments\\Guitar\\ESP\\GTR63c_Knob_Type1", "", ""},
    {"CAS_Guitar_Knobs", "GTR63g_Knob_Type1", "models\\CAR_Instruments\\Guitar\\ESP\\GTR63g_Knob_Type1", "", ""},
    {"CAS_Guitar_Pickups", "GTR6_Pkup_Worngold_2", "models\\CAR_Instruments\\Guitar\\esp\\GTR6_Pkup_Worngold_2", "", ""},
    {"CAS_Guitar_Pickups", "GTR8_ESP_EMG_Pkup", "models\\CAR_Instruments\\Guitar\\esp\\GTR8_ESP_EMG_Pkup", "", ""},
    {"CAS_Guitar_Pickups", "GTR12b_Pkup_EMG", "models\\CAR_Instruments\\Guitar\\esp\\GTR12b_Pkup_EMG", "", ""},
    {"CAS_Guitar_Pickups", "GTR12e_Pkup_EMG", "models\\CAR_Instruments\\Guitar\\esp\\GTR12e_Pkup_EMG", "", ""},
    {"CAS_Guitar_Pickups", "GTR12_ESP_Pkup_2", "models\\CAR_Instruments\\Guitar\\esp\\GTR12_ESP_Pkup_2", "", ""},
    {"CAS_Guitar_Pickups", "GTR14_Pkup_Worngold_14", "models\\CAR_Instruments\\Guitar\\esp\\GTR14_Pkup_Worngold_14", "", ""},
    {"CAS_Guitar_Pickups", "GTR60b_Pkup_EMG", "models\\CAR_Instruments\\Guitar\\esp\\GTR60b_Pkup_EMG", "", ""},
    {"CAS_Guitar_Pickups", "GTR63c_Pkup_EMG", "models\\CAR_Instruments\\Guitar\\esp\\GTR63c_Pkup_EMG", "", ""},
    {"CAS_Guitar_Pickups", "GTR31b_Grynch_EMG", "models\\CAR_Instruments\\Guitar\\esp\\GTR31b_Grynch_EMG", "", ""},
    {"CAS_Guitar_Pickups", "GTR33_Pickup_MUM", "models\\CAR_Instruments\\Guitar\\esp\\GTR33_Pickup_MUM", "", ""},
    {"CAS_Guitar_Pickups", "GTR33_Pickup_BORIS", "models\\CAR_Instruments\\Guitar\\esp\\GTR33_Pickup_BORIS", "", ""},
    {"CAS_Guitar_Pickups", "GTR33_Pickup_Drac", "models\\CAR_Instruments\\Guitar\\esp\\GTR33_Pickup_DRAC", "", ""},
    {"CAS_Guitar_Pickups", "GTR33_Pickup_Bride", "models\\CAR_Instruments\\Guitar\\esp\\GTR33_Pickup_Bride", "", ""},
    {"CAS_Guitar_Pickups", "GTR33_EMG", "models\\CAR_Instruments\\Guitar\\esp\\GTR33_Pickup_EMG", "", ""},
    {"CAS_Bass_Body", "Bass5_ESP_Clown_05", "models\\CAR_Instruments\\Bass\\ESP\\Bass5_ESP_Clown_05", "CAS_Bass_Neck:Bass_Fretboard_24c;CAS_Bass_Pickguards:none;CAS_Bass_Pickups:Bass5_Pkup_Type1_02;CAS_Bass_Knobs:Bass5_ESP_Knob_10_05;cas_bass_bridges:Bass5_Bridge_5str;CAS_Bass_Head:Bass5_Neckhead_05", ""},
    {"CAS_Bass_Body", "Bass1_ESP_Bluescale_01", "models\\CAR_Instruments\\Bass\\ESP\\Bass1_ESP_Bluescale_01", "CAS_Bass_Neck:Bass_Fretboard_24;CAS_Bass_Pickguards:none;CAS_Bass_Pickups:Bass_Pkup_Type1_Blk_2;CAS_Bass_Knobs:Bass1_ESP_Knob_10_04;cas_bass_bridges:Bass1_Bridge_5str_01;CAS_Bass_Head:Bass1_Neckhead_01", ""},
    {"CAS_Bass_Body", "Bass2_ESP_Army_02", "models\\CAR_Instruments\\Bass\\ESP\\Bass2_ESP_Army_02", "CAS_Bass_Neck:Bass_Fretboard_24;CAS_Bass_Pickguards:none;CAS_Bass_Pickups:Bass_Pkup_Type1_Blk_2;CAS_Bass_Knobs:Bass2_ESP_Knob_10_04;cas_bass_bridges:Bass1_Bridge_5str_01;CAS_Bass_Head:Bass2_Neckhead_02", ""},
    {"CAS_Bass_Body", "Bass3_ESP_Tiki_03", "models\\CAR_Instruments\\Bass\\ESP\\Bass3_ESP_Tiki_03", "CAS_Bass_Neck:Bass_Fretboard_24c;CAS_Bass_Pickguards:none;CAS_Bass_Pickups:Bass_Pkup_Type1_Blk_2;CAS_Bass_Knobs:Bass3_ESP_Knob_10_04;cas_bass_bridges:Bass1_Bridge_5str_01;CAS_Bass_Head:Bass3_Neckhead_03", ""},
    {"CAS_Bass_Body", "Bass4_ESP_Blueflame_04", "models\\CAR_Instruments\\Bass\\ESP\\Bass4_ESP_Blueflame_04", "CAS_Bass_Neck:Bass_Fretboard_24;CAS_Bass_Pickguards:none;CAS_Bass_Pickups:Bass_Pkup_Type1_Blk_2;CAS_Bass_Knobs:Bass4_ESP_Knob_10_04;cas_bass_bridges:Bass1_Bridge_5str_01;CAS_Bass_Head:Bass4_Neckhead_04", ""},
    {"CAS_Bass_Body", "Bass6_ESP_Jesus_06", "models\\CAR_Instruments\\Bass\\ESP\\Bass6_ESP_Jesus_06", "CAS_Bass_Neck:Bass_Fretboard_24;CAS_Bass_Pickguards:none;CAS_Bass_Pickups:Bass_Pkup_Type1_Blk_2;CAS_Bass_Knobs:Bass6_ESP_Knob_10_04;cas_bass_bridges:Bass1_Bridge_5str_01;CAS_Bass_Head:Bass6_Neckhead_06", ""},
    {"CAS_Bass_Body", "Bass7_ESP_Mexi_07", "models\\CAR_Instruments\\Bass\\ESP\\Bass7_ESP_Mexi_07", "CAS_Bass_Neck:Bass_Fretboard_24;CAS_Bass_Pickguards:none;CAS_Bass_Pickups:Bass_Pkup_Type1_Blk_2;CAS_Bass_Knobs:Bass7_ESP_Knob_10_04;cas_bass_bridges:Bass1_Bridge_5str_01;CAS_Bass_Head:Bass7_Neckhead_07", ""},
    {"CAS_Bass_Body", "Bass8_ESP_Grey_08", "models\\CAR_Instruments\\Bass\\ESP\\Bass8_ESP_Grey_08", "CAS_Bass_Neck:Bass_Fretboard_24;CAS_Bass_Pickguards:none;CAS_Bass_Pickups:Bass_Pkup_Type1_Blk_2;CAS_Bass_Knobs:Bass7_ESP_Knob_10_04;cas_bass_bridges:Bass1_Bridge_5str_01;CAS_Bass_Head:Bass8_Neckhead_08", ""},
    {"CAS_Bass_Body", "Bass10_ESP_Lowrider_10", "models\\CAR_Instruments\\Bass\\ESP\\Bass10_ESP_Lowrider_10", "CAS_Bass_Neck:Bass_Fretboard_22a,Bass_Fretboard_24;CAS_Bass_Pickguards:none;CAS_Bass_Pickups:Bass_Pkup_Type1_Blk_2;CAS_Bass_Knobs:Bass7_ESP_Knob_10_04;cas_bass_bridges:Bass1_Bridge_5str_01;CAS_Bass_Head:Bass10_Neckhead_10", ""},
    {"CAS_Bass_Body", "Bass11_ESP_Red_Tiger_11", "models\\CAR_Instruments\\Bass\\ESP\\Bass11_ESP_Red_Tiger_11", "CAS_Bass_Neck:Bass_Fretboard_22a,Bass_Fretboard_24;CAS_Bass_Pickguards:none;CAS_Bass_Pickups:Bass_Pkup_Type1_Blk_2;CAS_Bass_Knobs:Bass11_ESP_Knob_10_04;cas_bass_bridges:Bass1_Bridge_5str_01;CAS_Bass_Head:Bass11_Neckhead_11", ""},
    {"CAS_Bass_Body", "Bass12_ESP_Infection_12", "models\\CAR_Instruments\\Bass\\ESP\\Bass12_ESP_Infection_12", "CAS_Bass_Neck:Bass_Fretboard_24d;CAS_Bass_Pickguards:none;CAS_Bass_Pickups:Bass_Pkup_Type1_Blk_2;CAS_Bass_Knobs:Bass12_ESP_Knob_10_03;cas_bass_bridges:Bass1_Bridge_5str_01;CAS_Bass_Head:Bass12_Neckhead_12", ""},
    {"CAS_Bass_Body", "Bass13_Mean_Green", "models\\CAR_Instruments\\Bass\\ESP\\Bass13_Mean_Green", "CAS_Bass_Neck:Bass_Fretboard_22c;CAS_Bass_Pickguards:Bass13_Pickguard_01;CAS_Bass_Pickups:Bass13_Pkup_Type1_02;CAS_Bass_Knobs:Bass13_Knob9_03;cas_bass_bridges:Bass13_Bridge_4str;CAS_Bass_Head:Bass13_Neckhead", ""},
    {"CAS_Bass_Body", "Bass15_Custom_Lemmy", "models\\CAR_Instruments\\Bass\\ESP\\Bass15_Custom_Lemmy", "CAS_Bass_Neck:Bass_Fretboard_22b;CAS_Bass_Pickguards:Bass15_Pickguard_01;CAS_Bass_Pickups:Bass15_Pickup_01;CAS_Bass_Knobs:Bass15_Knob9_03;cas_bass_bridges:Bass15_Bridge_4str_03;CAS_Bass_Head:Bass15_Neckhead_01", ""},
    {"CAS_Bass_Body", "Bass16_ESP_Surveyor_02", "models\\CAR_Instruments\\Bass\\ESP\\Bass16_ESP_Surveyor_02", "CAS_Bass_Neck:Bass_Fretboard_22a;CAS_Bass_Pickguards:Bass16_Pickguard_01;CAS_Bass_Pickups:Bass_Pkup_Type1_Blk_2;CAS_Bass_Knobs:Bass16_ESP_Knob_10_03;cas_bass_bridges:Bass16_Bridge_4str_01;CAS_Bass_Head:Bass16_Neckhead_04", ""},
    {"CAS_Bass_Body", "Bass18_ESP_Scorched", "models\\CAR_Instruments\\Bass\\ESP\\Bass18_ESP_Scorched", "CAS_Bass_Neck:Bass_Fretboard_22a,Bass_Fretboard_22b,Bass_Fretboard_22c,Bass_Fretboard_22d,Bass_Fretboard_24,Bass_Fretboard_24b,Bass_Fretboard_24c,Bass_Fretboard_24d;CAS_Bass_Pickguards:none;CAS_Bass_Pickups:Bass_Pkup_Type1_Blk_2;CAS_Bass_Knobs:Bass18_ESP_Knob_10_04;cas_bass_bridges:Bass1_Bridge_5str_01;CAS_Bass_Head:Bass18_Neckhead_18", ""},
    {"CAS_Bass_Head", "Bass1_Neckhead_01", "models\\CAR_Instruments\\bass\\ESP\\Bass1_Neckhead_01", "", ""},
    {"CAS_Bass_Head", "Bass2_Neckhead_02", "models\\CAR_Instruments\\bass\\ESP\\Bass2_Neckhead_02", "", ""},
    {"CAS_Bass_Head", "Bass3_Neckhead_03", "models\\CAR_Instruments\\bass\\ESP\\Bass3_Neckhead_03", "", ""},
    {"CAS_Bass_Head", "Bass4_Neckhead_04", "models\\CAR_Instruments\\bass\\ESP\\Bass4_Neckhead_04", "", ""},
    {"CAS_Bass_Head", "Bass5_Neckhead_05", "models\\CAR_Instruments\\bass\\ESP\\Bass5_Neckhead_05", "", ""},
    {"CAS_Bass_Head", "Bass6_Neckhead_06", "models\\CAR_Instruments\\bass\\ESP\\Bass6_Neckhead_06", "", ""},
    {"CAS_Bass_Head", "Bass7_Neckhead_07", "models\\CAR_Instruments\\bass\\ESP\\Bass7_Neckhead_07", "", ""},
    {"CAS_Bass_Head", "Bass8_Neckhead_08", "models\\CAR_Instruments\\bass\\ESP\\Bass8_Neckhead_08", "", ""},
    {"CAS_Bass_Head", "Bass10_Neckhead_10", "models\\CAR_Instruments\\bass\\ESP\\Bass10_Neckhead_10", "", ""},
    {"CAS_Bass_Head", "Bass11_Neckhead_11", "models\\CAR_Instruments\\bass\\ESP\\Bass11_Neckhead_11", "", ""},
    {"CAS_Bass_Head", "Bass12_Neckhead_12", "models\\CAR_Instruments\\bass\\ESP\\Bass12_Neckhead_12", "", ""},
    {"CAS_Bass_Head", "Bass13_Neckhead", "models\\CAR_Instruments\\bass\\ESP\\Bass13_Neckhead", "", ""},
    {"CAS_Bass_Head", "Bass15_Neckhead_01", "models\\CAR_Instruments\\bass\\ESP\\Bass15_Neckhead_01", "", ""},
    {"CAS_Bass_Head", "Bass16_Neckhead_04", "models\\CAR_Instruments\\bass\\ESP\\Bass16_Neckhead_04", "", ""},
    {"CAS_Bass_Head", "Bass18_Neckhead_18", "models\\CAR_Instruments\\bass\\ESP\\Bass18_Neckhead_18", "", ""},
    {"CAS_Bass_Pickguards", "Bass15_Pickguard_01", "models\\CAR_Instruments\\bass\\ESP\\Bass15_Pickguard_01", "", ""},
    {"CAS_Bass_Pickguards", "Bass13_Pickguard_01", "models\\CAR_Instruments\\bass\\ESP\\Bass13_Pickguard_01", "", ""},
    {"cas_bass_bridges", "Bass1_Bridge_5str_01", "models\\CAR_Instruments\\Bass\\esp\\Bass1_Bridge_5str_01", "", "bass_string_start=Bass1_Bridge1_5str_start_properties:start_push_out_dist=0.027,start_spacing=0.0156,start_extend_left_dist=0.119,start_move_up_dist=0.03,num_strings=5|bass_string_end=Bass1_Bridge1_5str_end_properties:end_push_out_dist=0.015,end_spacing=0.0095,end_extend_right=0.809,end_move_up_dist=0.017"},
    {"cas_bass_bridges", "Bass5_Bridge_5str", "models\\CAR_Instruments\\Bass\\esp\\Bass5_Bridge_5str", "", "bass_string_start=Bass1_Bridge1_5str_start_properties:start_push_out_dist=0.027,start_spacing=0.0156,start_extend_left_dist=0.119,start_move_up_dist=0.03,num_strings=5|bass_string_end=Bass1_Bridge1_5str_end_properties:end_push_out_dist=0.015,end_spacing=0.0095,end_extend_right=0.809,end_move_up_dist=0.017"},
    {"cas_bass_bridges", "Bass15_Bridge_4str_03", "models\\CAR_Instruments\\Bass\\esp\\Bass15_Bridge_4str_03", "", "bass_string_start=Bass15_Bridge3_4str_start_properties:start_push_out_dist=0.027,start_spacing=0.0226,start_extend_left_dist=0.155,start_move_up_dist=0.035,num_strings=4|bass_string_end=Bass15_Bridge3_4str_end_properties:end_push_out_dist=0.015,end_spacing=0.0095,end_extend_right=0.809,end_move_up_dist=0.012"},
    {"cas_bass_bridges", "Bass16_Bridge_4str_01", "models\\CAR_Instruments\\Bass\\esp\\Bass16_Bridge_4str_01", "", "bass_string_start=Bass14_Bridge1_4str_start_properties:start_push_out_dist=0.027,start_spacing=0.0176,start_extend_left_dist=0.129,start_move_up_dist=0.025,num_strings=4|bass_string_end=Bass14_Bridge1_4str_end_properties:end_push_out_dist=0.015,end_spacing=0.0095,end_extend_right=0.809,end_move_up_dist=0.012"},
    {"CAS_Bass_Knobs", "Bass1_ESP_Knob_10_04", "models\\CAR_Instruments\\bass\\esp\\Bass1_ESP_Knob_10_04", "", ""},
    {"CAS_Bass_Knobs", "Bass2_ESP_Knob_10_04", "models\\CAR_Instruments\\bass\\esp\\Bass2_ESP_Knob_10_04", "", ""},
    {"CAS_Bass_Knobs", "Bass3_ESP_Knob_10_04", "models\\CAR_Instruments\\bass\\esp\\Bass3_ESP_Knob_10_04", "", ""},
    {"CAS_Bass_Knobs", "Bass4_ESP_Knob_10_04", "models\\CAR_Instruments\\bass\\esp\\Bass4_ESP_Knob_10_04", "", ""},
    {"CAS_Bass_Knobs", "Bass5_ESP_Knob_10_05", "models\\CAR_Instruments\\bass\\esp\\Bass5_ESP_Knob_10_05", "", ""},
    {"CAS_Bass_Knobs", "Bass6_ESP_Knob_10_04", "models\\CAR_Instruments\\bass\\esp\\Bass6_ESP_Knob_10_04", "", ""},
    {"CAS_Bass_Knobs", "Bass7_ESP_Knob_10_04", "models\\CAR_Instruments\\bass\\esp\\Bass7_ESP_Knob_10_04", "", ""},
    {"CAS_Bass_Knobs", "Bass11_ESP_Knob_10_04", "models\\CAR_Instruments\\bass\\esp\\Bass11_ESP_Knob_10_04", "", ""},
    {"CAS_Bass_Knobs", "Bass12_ESP_Knob_10_03", "models\\CAR_Instruments\\bass\\esp\\Bass12_ESP_Knob_10_03", "", ""},
    {"CAS_Bass_Knobs", "Bass13_Knob9_03", "models\\CAR_Instruments\\bass\\esp\\Bass13_Knob9_03", "", ""},
    {"CAS_Bass_Knobs", "Bass15_Knob9_03", "models\\CAR_Instruments\\bass\\esp\\Bass15_Knob9_03", "", ""},
    {"CAS_Bass_Knobs", "Bass16_ESP_Knob_10_03", "models\\CAR_Instruments\\bass\\esp\\Bass16_ESP_Knob_10_03", "", ""},
    {"CAS_Bass_Knobs", "Bass18_ESP_Knob_10_04", "models\\CAR_Instruments\\bass\\esp\\Bass18_ESP_Knob_10_04", "", ""},
    {"CAS_Bass_Pickups", "Bass5_Pkup_Type1_02", "models\\CAR_Instruments\\Bass\\ESP\\Bass5_Pkup_Type1_02", "", ""},
    {"CAS_Bass_Pickups", "Bass13_Pkup_Type1_02", "models\\CAR_Instruments\\Bass\\ESP\\Bass13_Pkup_Type1_02", "", ""},
    {"CAS_Bass_Pickups", "Bass15_Pickup_01", "models\\CAR_Instruments\\Bass\\ESP\\Bass15_Pickup_01", "", ""},
};
constexpr WtPreset kGhmPresets[] = {
    {"ESP_V_Kill_Em_All", "guitar", "ESP V Kill Em All", "CAS_Guitar_Body:gtr12H_esp_KEA;CAS_Guitar_Neck:GTR_Fretboard_04;CAS_Guitar_Head:GTR12H_Neckhead;CAS_Guitar_Pickguards:GTR12H_ESP_PG;cas_guitar_bridges:GTR12H_Bridge;CAS_Guitar_Knobs:GTR12H_Knob;CAS_Guitar_Pickups:GTR12b_Pkup_EMG", "", "CAS_Guitar_Neck>tex\\models\\Car_Instruments\\Guitars\\ESP\\gtr_fretboard_d4_01|tex\\models\\Characters\\Layers\\CAG\\ESP\\GTR60b_ESP_Inlay_01,36,grey_5"},
    {"ESP_KH_Spider", "guitar", "ESP KH Spider", "CAS_Guitar_Body:GTR8_ESP_Spider;CAS_Guitar_Neck:GTR_Fretboard_01;CAS_Guitar_Head:GTR8_Neckhead;CAS_Guitar_Pickguards:none;cas_guitar_bridges:GTR8_Bridge_FR;CAS_Guitar_Knobs:GTR8_ESP_Knob_10_03;CAS_Guitar_Pickups:GTR8_ESP_EMG_Pkup", "CAS_Guitar_Knobs:material1=grey_2guitar;CAS_Guitar_Pickups:material1=grey_2guitar", "CAS_Guitar_Neck>tex\\models\\Car_Instruments\\Guitars\\ESP\\gtr_fretboard_d_01|tex\\models\\Characters\\Layers\\CAG\\ESP\\GTR8_Inlay_Spider_D,36,grey_5"},
    {"MetallicaMeanGreen", "bass", "Mean Green", "CAS_Bass_Body:Bass13_Mean_Green;CAS_Bass_Neck:Bass_Fretboard_22c;CAS_Bass_Head:Bass13_Neckhead;CAS_Bass_Pickguards:Bass13_Pickguard_01;CAS_Bass_Pickups:Bass13_Pkup_Type1_02;cas_bass_bridges:Bass13_Bridge_4str;CAS_Bass_Knobs:Bass13_Knob9_03", "CAS_Bass_Pickups:material1=grey_2guitar", "CAS_Bass_Neck>tex\\models\\Car_Instruments\\Bass\\ESP\\bass_fretboard_22_d_04|tex\\models\\Characters\\Layers\\CAB\\ESP\\Bass_Fretboard_Inlay_05,4,grey_5guitar"},
    {"ESP_JH_IronCross", "guitar", "ESP JH Iron Cross", "CAS_Guitar_Body:GTR6_Iron_Cross;CAS_Guitar_Neck:GTR_Fretboard_04;CAS_Guitar_Head:GTR6_Neckhead;CAS_Guitar_Pickguards:GTR5_Pickguard_01;cas_guitar_bridges:GTR6_Bridge_03;CAS_Guitar_Knobs:GTR6_Knob_1_03;CAS_Guitar_Pickups:GTR6_Pkup_Worngold_2", "", "CAS_Guitar_Neck>tex\\models\\Car_Instruments\\Guitars\\ESP\\gtr_fretboard_d4_01|tex\\models\\Characters\\Layers\\CAG\\ESP\\22frt_LD_05,36,grey_4guitar"},
    {"ESP_KH2_Vintage", "guitar", "ESP KH2 Vintage", "CAS_Guitar_Body:GTR33_ESP_KH2;CAS_Guitar_Neck:GTR33_FBoard_KH2Vint;CAS_Guitar_Head:GTR33_NeckHead;CAS_Guitar_Pickguards:none;cas_guitar_bridges:GTR33_Hardware02;CAS_Guitar_Knobs:GTR33_Knobs_KH2;CAS_Guitar_Pickups:GTR33_EMG", "", ""},
    {"MetallicaBlueflame", "bass", "Blueflame", "CAS_Bass_Body:Bass4_ESP_Blueflame_04;CAS_Bass_Neck:Bass_Fretboard_22a;CAS_Bass_Head:Bass4_Neckhead_04;CAS_Bass_Pickguards:none;CAS_Bass_Pickups:Bass_Pkup_Type1_Blk_2;cas_bass_bridges:Bass1_Bridge_5str_01;CAS_Bass_Knobs:Bass4_ESP_Knob_10_04", "CAS_Bass_Head:material1=grey_5guitar;CAS_Bass_Pickups:material1=grey_2guitar;cas_bass_bridges:material1=grey_5guitar;CAS_Bass_Knobs:material1=grey_5guitar", "CAS_Bass_Neck>tex\\models\\Car_Instruments\\Bass\\ESP\\bass_fretboard_22_d_02|tex\\models\\Characters\\Layers\\CAB\\ESP\\Bass_Fretboard_Inlay_06,4,grey_5guitar"},
    {"ESP_Explorer_So_What", "guitar", "ESP Explorer So What", "CAS_Guitar_Body:GTR63_ESP_EX;CAS_Guitar_Neck:GTR_Fretboard_01;CAS_Guitar_Head:GTR63_Neckhead;CAS_Guitar_Pickguards:none;cas_guitar_bridges:GTR_Hardware63c;CAS_Guitar_Knobs:GTR63_Knob_Type1;CAS_Guitar_Pickups:GTR60b_Pkup_EMG", "", "CAS_Guitar_Neck>tex\\models\\Car_Instruments\\Guitars\\ESP\\gtr_fretboard_d_01|tex\\models\\Characters\\Layers\\CAG\\ESP\\GTR60b_ESP_Inlay_01,36,grey_5"},
    {"MetallicaArmy", "bass", "Army", "CAS_Bass_Body:Bass2_ESP_Army_02;CAS_Bass_Neck:Bass_Fretboard_24;CAS_Bass_Head:Bass2_Neckhead_02;CAS_Bass_Pickguards:none;CAS_Bass_Pickups:Bass_Pkup_Type1_Blk_2;cas_bass_bridges:Bass1_Bridge_5str_01;CAS_Bass_Knobs:Bass2_ESP_Knob_10_04", "CAS_Bass_Head:material1=grey_2guitar;CAS_Bass_Pickups:material1=grey_2guitar;cas_bass_bridges:material1=grey_2guitar;CAS_Bass_Knobs:material1=grey_2guitar", "CAS_Bass_Neck>tex\\models\\Car_Instruments\\Bass\\ESP\\bass_fretboard_24_d|tex\\models\\Characters\\Layers\\CAB\\ESP\\Bass_Fretboard_24_inlay_05,4,grey_4,grey_5guitar"},
    {"ESP_JH_Grey_Truckster", "guitar", "ESP JH Grey Truckster", "CAS_Guitar_Body:GTR1_ESP_Truckster_01;CAS_Guitar_Neck:GTR_Fretboard_03;CAS_Guitar_Head:GTR1_Neckhead_01;CAS_Guitar_Pickguards:none;cas_guitar_bridges:GTR1_ESP_Bridge_01;CAS_Guitar_Knobs:GTR1_ESP_Knob_10_03;CAS_Guitar_Pickups:GTR1_ESP_EMG_Pkup_2", "CAS_Guitar_Head:material1=grey_4guitar;cas_guitar_bridges:material1=grey_4guitar;CAS_Guitar_Knobs:material1=grey_4guitar", "CAS_Guitar_Neck>tex\\models\\Car_Instruments\\Guitars\\ESP\\gtr_fretboard_d3_01|tex\\models\\Characters\\Layers\\CAG\\ESP\\gtr1_esp_inlay_01,36,grey_4guitar"},
    {"MetallicaScorched", "bass", "Scorched", "CAS_Bass_Body:Bass18_ESP_Scorched;CAS_Bass_Neck:Bass_Fretboard_24c;CAS_Bass_Head:Bass18_Neckhead_18;CAS_Bass_Pickguards:none;CAS_Bass_Pickups:Bass_Pkup_Type1_Blk_2;cas_bass_bridges:Bass1_Bridge_5str_01;CAS_Bass_Knobs:Bass18_ESP_Knob_10_04", "CAS_Bass_Head:material1=grey_2guitar;CAS_Bass_Pickups:material1=grey_2guitar;cas_bass_bridges:material1=grey_2guitar;CAS_Bass_Knobs:material1=grey_2guitar", "CAS_Bass_Neck>tex\\models\\Car_Instruments\\Bass\\ESP\\bass_fretboard_24_d_03|tex\\models\\Characters\\Layers\\CAB\\ESP\\Bass_Fretboard_24_inlay_05,4,grey_4,grey_5guitar"},
    {"ESP_Explorer_Ken_Lawrence", "guitar", "ESP Explorer Ken Lawrence", "CAS_Guitar_Body:GTR63d_ESP_EX;CAS_Guitar_Neck:GTR_Fretboard_01;CAS_Guitar_Head:GTR63d_Neckhead;CAS_Guitar_Pickguards:none;cas_guitar_bridges:GTR_Hardware63c;CAS_Guitar_Knobs:GTR63_Knob_Type1;CAS_Guitar_Pickups:GTR60b_Pkup_EMG", "", "CAS_Guitar_Neck>tex\\models\\Car_Instruments\\Guitars\\ESP\\gtr_fretboard_d_01|tex\\models\\Characters\\Layers\\CAG\\ESP\\GTR63d_ESP_Inlay,36,grey_5"},
    {"ESP_Midnight_Eclipse", "guitar", "ESP Midnight Eclipse", "CAS_Guitar_Body:GTR11_Midnight_Eclipse;CAS_Guitar_Neck:GTR_Fretboard_04;CAS_Guitar_Head:GTR11_Neckhead;CAS_Guitar_Pickguards:none;cas_guitar_bridges:GTR11_Bridge_06;CAS_Guitar_Knobs:GTR11_Knob1_04;CAS_Guitar_Pickups:GTR6_Pkup_Worngold_2", "", "CAS_Guitar_Neck>tex\\models\\Car_Instruments\\Guitars\\ESP\\gtr_fretboard_d4_01|tex\\models\\Characters\\Layers\\CAG\\ESP\\GTR5_Inlay_Cliff_D,36,grey_5"},
    {"MetallicaLowrider", "bass", "Lowrider", "CAS_Bass_Body:Bass10_ESP_Lowrider_10;CAS_Bass_Neck:Bass_Fretboard_24;CAS_Bass_Head:Bass10_Neckhead_10;CAS_Bass_Pickguards:none;CAS_Bass_Pickups:Bass_Pkup_Type1_Blk_2;cas_bass_bridges:Bass1_Bridge_5str_01;CAS_Bass_Knobs:Bass7_ESP_Knob_10_04", "CAS_Bass_Pickups:material1=grey_2guitar;CAS_Bass_Knobs:material1=grey_2guitar", "CAS_Bass_Neck>tex\\models\\Car_Instruments\\Bass\\ESP\\bass_fretboard_24_d|tex\\models\\Characters\\Layers\\CAB\\ESP\\Bass_Fretboard_24_inlay_05,4,grey_5guitar"},
    {"ESP_KH_Mummy", "guitar", "ESP KH Mummy", "CAS_Guitar_Body:GTR33_Mummy;CAS_Guitar_Neck:GTR33_FBoard_MUM;CAS_Guitar_Head:GTR33_NekHed;CAS_Guitar_Pickguards:none;cas_guitar_bridges:GTR_Hardware02b;CAS_Guitar_Knobs:GTR33_Knobs_KH2;CAS_Guitar_Pickups:GTR33_Pickup_MUM", "", ""},
    {"ESP_JH_Black_Truckster", "guitar", "ESP JH Black Truckster", "CAS_Guitar_Body:GTR2_ESP_Truckster_02;CAS_Guitar_Neck:GTR_Fretboard_03;CAS_Guitar_Head:GTR2_Neckhead_02;CAS_Guitar_Pickguards:none;cas_guitar_bridges:GTR1_ESP_Bridge_01;CAS_Guitar_Knobs:GTR1_ESP_Knob_10_03;CAS_Guitar_Pickups:GTR1_ESP_EMG_Pkup_2", "cas_guitar_bridges:material1=grey_4guitar;CAS_Guitar_Knobs:material1=grey_4guitar", "CAS_Guitar_Neck>tex\\models\\Car_Instruments\\Guitars\\ESP\\gtr_fretboard_d3_01|tex\\models\\Characters\\Layers\\CAG\\ESP\\gtr1_esp_inlay_01,36,grey_4guitar"},
    {"ESP_JH_Grynch", "guitar", "ESP JH Grynch", "CAS_Guitar_Body:GTR_31b_Grynch;CAS_Guitar_Neck:GTR31_FBoard_Gryn;CAS_Guitar_Head:GTR31b_NeckHead;CAS_Guitar_Pickguards:none;cas_guitar_bridges:GTR31_Bridge_TMatic;CAS_Guitar_Knobs:GTR_31B_KNOBS_VPR;CAS_Guitar_Pickups:GTR31b_Grynch_EMG", "", ""},
    {"ESP_Tiger_Stripe_Eclipse", "guitar", "ESP Tiger Stripe Eclipse", "CAS_Guitar_Body:GTR14_Tiger_Stripe;CAS_Guitar_Neck:GTR_Fretboard_03;CAS_Guitar_Head:GTR14_Neckhead;CAS_Guitar_Pickguards:none;cas_guitar_bridges:GTR14_Bridge_14;CAS_Guitar_Knobs:GTR14_Knob1_04;CAS_Guitar_Pickups:GTR14_Pkup_Worngold_14", "", "CAS_Guitar_Neck>tex\\models\\Car_Instruments\\Guitars\\ESP\\gtr_fretboard_d3_01|tex\\models\\Characters\\Layers\\CAG\\ESP\\22frt_LD_08,36,grey_5"},
    {"MetallicaMexicali", "bass", "Mexicali", "CAS_Bass_Body:Bass7_ESP_Mexi_07;CAS_Bass_Neck:Bass_Fretboard_24;CAS_Bass_Head:Bass7_Neckhead_07;CAS_Bass_Pickguards:none;CAS_Bass_Pickups:Bass_Pkup_Type1_Blk_2;cas_bass_bridges:Bass1_Bridge_5str_01;CAS_Bass_Knobs:Bass7_ESP_Knob_10_04", "CAS_Bass_Head:material1=grey_2guitar;CAS_Bass_Pickups:material1=grey_2guitar;cas_bass_bridges:material1=grey_2guitar;CAS_Bass_Knobs:material1=grey_2guitar", "CAS_Bass_Neck>tex\\models\\Car_Instruments\\Bass\\ESP\\bass_fretboard_24_d|tex\\models\\Characters\\Layers\\CAB\\ESP\\Bass_Fretboard_24_inlay_05,4,grey_5guitar"},
    {"MetallicaRedTiger", "bass", "Red Tiger", "CAS_Bass_Body:Bass11_ESP_Red_Tiger_11;CAS_Bass_Neck:Bass_Fretboard_24;CAS_Bass_Head:Bass11_Neckhead_11;CAS_Bass_Pickguards:none;CAS_Bass_Pickups:Bass_Pkup_Type1_Blk_2;cas_bass_bridges:Bass1_Bridge_5str_01;CAS_Bass_Knobs:Bass11_ESP_Knob_10_04", "CAS_Bass_Pickups:material1=grey_2guitar;CAS_Bass_Knobs:material1=grey_2guitar", "CAS_Bass_Neck>tex\\models\\Car_Instruments\\Bass\\ESP\\bass_fretboard_24_d|tex\\models\\Characters\\Layers\\CAB\\ESP\\Bass_Fretboard_Clear,4,grey_4"},
    {"ESP_KH_Wavecaster", "guitar", "ESP KH Wavecaster", "CAS_Guitar_Body:GTR38_WAVE;CAS_Guitar_Neck:GTR_FBoard_22B;CAS_Guitar_Head:GTR38_Neckhead;CAS_Guitar_Pickguards:none;cas_guitar_bridges:GTR37_Bridge;CAS_Guitar_Knobs:GTR37_Knobs01;CAS_Guitar_Pickups:GTR38_Pickup", "", "CAS_Guitar_Neck>tex\\models\\Car_Instruments\\Guitars\\esp\\esp_fboard_22B_d|tex\\models\\Characters\\Layers\\CAG\\ESP\\ESP_FBrd_22_INLY_ESP,36"},
    {"ESP_V_GreenFlames", "guitar", "ESP V Green Flames", "CAS_Guitar_Body:GTR12g_ESP_GR;CAS_Guitar_Neck:GTR_Fretboard_01;CAS_Guitar_Head:GTR12g_Neckhead;CAS_Guitar_Pickguards:none;cas_guitar_bridges:GTR12c_Bridge;CAS_Guitar_Knobs:GTR12c_Knob;CAS_Guitar_Pickups:GTR12b_Pkup_EMG", "", "CAS_Guitar_Neck>tex\\models\\Car_Instruments\\Guitars\\ESP\\gtr_fretboard_d_01|tex\\models\\Characters\\Layers\\CAG\\ESP\\GTR60c_ESP_Inlay_01,36,grey_5"},
    {"MetallicaSacredBlue", "bass", "Sacred Blue", "CAS_Bass_Body:Bass6_ESP_Jesus_06;CAS_Bass_Neck:Bass_Fretboard_22a;CAS_Bass_Head:Bass6_Neckhead_06;CAS_Bass_Pickguards:none;CAS_Bass_Pickups:Bass_Pkup_Type1_Blk_2;cas_bass_bridges:Bass1_Bridge_5str_01;CAS_Bass_Knobs:Bass6_ESP_Knob_10_04", "CAS_Bass_Pickups:material1=grey_2guitar;cas_bass_bridges:material1=grey_5guitar;CAS_Bass_Knobs:material1=grey_2guitar", "CAS_Bass_Neck>tex\\models\\Car_Instruments\\Bass\\ESP\\bass_fretboard_22_d_02|tex\\models\\Characters\\Layers\\CAB\\ESP\\Bass_Fretboard_Inlay_02,4,grey_5guitar"},
    {"ESP_V_CherryRed", "guitar", "ESP V Cherry Red", "CAS_Guitar_Body:GTR12D_ESP_CH;CAS_Guitar_Neck:GTR_Fretboard_04;CAS_Guitar_Head:GTR12D_Neckhead;CAS_Guitar_Pickguards:GTR12D_PG;cas_guitar_bridges:GTR12D_Bridge;CAS_Guitar_Knobs:GTR12d_Knob;CAS_Guitar_Pickups:GTR12b_Pkup_EMG", "", "CAS_Guitar_Neck>tex\\models\\Car_Instruments\\Guitars\\ESP\\gtr_fretboard_d4_01|tex\\models\\Characters\\Layers\\CAG\\ESP\\GTR60b_ESP_Inlay_01,36,grey_5"},
    {"MetallicaBlueInfection", "bass", "Blue Infection", "CAS_Bass_Body:Bass12_ESP_Infection_12;CAS_Bass_Neck:Bass_Fretboard_24d;CAS_Bass_Head:Bass12_Neckhead_12;CAS_Bass_Pickguards:none;CAS_Bass_Pickups:Bass_Pkup_Type1_Blk_2;cas_bass_bridges:Bass1_Bridge_5str_01;CAS_Bass_Knobs:Bass12_ESP_Knob_10_03", "CAS_Bass_Head:material1=grey_2guitar;CAS_Bass_Pickups:material1=grey_2guitar;cas_bass_bridges:material1=grey_2guitar;CAS_Bass_Knobs:material1=grey_2guitar", ""},
    {"MetallicaTiki", "bass", "Tiki", "CAS_Bass_Body:Bass3_ESP_Tiki_03;CAS_Bass_Neck:Bass_Fretboard_24c;CAS_Bass_Head:Bass3_Neckhead_03;CAS_Bass_Pickguards:none;CAS_Bass_Pickups:Bass_Pkup_Type1_Blk_2;cas_bass_bridges:Bass1_Bridge_5str_01;CAS_Bass_Knobs:Bass3_ESP_Knob_10_04", "CAS_Bass_Head:material1=grey_2guitar;CAS_Bass_Pickups:material1=grey_2guitar;cas_bass_bridges:material1=grey_2guitar;CAS_Bass_Knobs:material1=grey_2guitar", "CAS_Bass_Neck>tex\\models\\Car_Instruments\\Bass\\ESP\\bass_fretboard_24_d_03|tex\\models\\Characters\\Layers\\CAB\\ESP\\Bass_Fretboard_24_inlay_05,4,grey_4,grey_5guitar"},
    {"ESP_Red_Eclipse", "guitar", "ESP Red Eclipse", "CAS_Guitar_Body:GTR10_Red_Eclipse;CAS_Guitar_Neck:GTR_Fretboard_01;CAS_Guitar_Head:GTR10_Neckhead;CAS_Guitar_Pickguards:none;cas_guitar_bridges:GTR10_Bridge_04;CAS_Guitar_Knobs:GTR10_Knob1_03;CAS_Guitar_Pickups:GTR6_Pkup_Worngold_2", "", "CAS_Guitar_Neck>tex\\models\\Car_Instruments\\Guitars\\ESP\\gtr_fretboard_d_01|tex\\models\\Characters\\Layers\\CAG\\ESP\\GTR5_Inlay_Cliff_D,36,grey_5"},
    {"MetallicaBluescale", "bass", "Bluescale", "CAS_Bass_Body:Bass1_ESP_Bluescale_01;CAS_Bass_Neck:Bass_Fretboard_24;CAS_Bass_Head:Bass1_Neckhead_01;CAS_Bass_Pickguards:none;CAS_Bass_Pickups:Bass_Pkup_Type1_Blk_2;cas_bass_bridges:Bass1_Bridge_5str_01;CAS_Bass_Knobs:Bass1_ESP_Knob_10_04", "CAS_Bass_Pickups:material1=grey_2guitar", "CAS_Bass_Neck>tex\\models\\Car_Instruments\\Bass\\ESP\\bass_fretboard_24_d|tex\\models\\Characters\\Layers\\CAB\\ESP\\Bass_Fretboard_24_inlay_05,4,grey_4,grey_5guitar"},
    {"ESP_JH_CliffBurton", "guitar", "ESP JH Cliff Burton", "CAS_Guitar_Body:GTR5_Cliff_Burton;CAS_Guitar_Neck:GTR_Fretboard_01;CAS_Guitar_Head:GTR5_Neckhead;CAS_Guitar_Pickguards:GTR5_Pickguard_01;cas_guitar_bridges:GTR5_ESP_Bridge_05;CAS_Guitar_Knobs:GTR5_ESP_Knob_10_03;CAS_Guitar_Pickups:GTR1_ESP_EMG_Pkup_2", "CAS_Guitar_Head:material1=Black_1guitar;cas_guitar_bridges:material1=Black_1guitar;CAS_Guitar_Knobs:material1=Black_1guitar;CAS_Guitar_Pickups:material1=Black_1guitar", "CAS_Guitar_Neck>tex\\models\\Car_Instruments\\Guitars\\ESP\\gtr_fretboard_d_01|tex\\models\\Characters\\Layers\\CAG\\ESP\\GTR5_Inlay_Cliff_D,36,grey_5"},
    {"ESP_KH_Boris", "guitar", "ESP KH Boris", "CAS_Guitar_Body:GTR33_Boris;CAS_Guitar_Neck:GTR33D_FBoard_BRS;CAS_Guitar_Head:GTR33D_NekHed;CAS_Guitar_Pickguards:none;cas_guitar_bridges:GTR33_Brdg_StrgThru;CAS_Guitar_Knobs:GTR33_Knobs_KH2;CAS_Guitar_Pickups:GTR33_Pickup_BORIS", "", ""},
    {"ESP_Explorer_Black_DiamondPlate", "guitar", "ESP Explorer Black Diamond Plate", "CAS_Guitar_Body:GTR63g_ESP_EX;CAS_Guitar_Neck:GTR_Fretboard_01;CAS_Guitar_Head:GTR63g_Neckhead;CAS_Guitar_Pickguards:none;cas_guitar_bridges:GTR_Hardware63c;CAS_Guitar_Knobs:GTR63g_Knob_Type1;CAS_Guitar_Pickups:GTR63c_Pkup_EMG", "CAS_Guitar_Knobs:material1=grey_2guitar", "CAS_Guitar_Neck>tex\\models\\Car_Instruments\\Guitars\\ESP\\gtr_fretboard_d_01|tex\\models\\Characters\\Layers\\CAG\\ESP\\22frt_LD_07,36,grey_5"},
    {"ESP_Alexi_Jackson_rhodes", "guitar", "ESP Alexi Jackson rhodes", "CAS_Guitar_Body:GTR62b_ESP_Jack;CAS_Guitar_Neck:GTR_Fretboard_24;CAS_Guitar_Head:GTR62b_Neckhead;CAS_Guitar_Pickguards:GTR62b_ESP_PG1;cas_guitar_bridges:GTR_Hardware62;CAS_Guitar_Knobs:GTR62b_Knob_Type01;CAS_Guitar_Pickups:GTR60b_Pkup_EMG", "", "CAS_Guitar_Neck>tex\\models\\Car_Instruments\\Guitars\\esp\\ESP_Fretboard_24frt|tex\\models\\Characters\\Layers\\CAG\\ESP\\24frt_LD_05,36"},
    {"MetallicaClown", "bass", "Clown", "CAS_Bass_Body:Bass5_ESP_Clown_05;CAS_Bass_Neck:Bass_Fretboard_24c;CAS_Bass_Head:Bass5_Neckhead_05;CAS_Bass_Pickguards:none;CAS_Bass_Pickups:Bass5_Pkup_Type1_02;cas_bass_bridges:Bass5_Bridge_5str;CAS_Bass_Knobs:Bass5_ESP_Knob_10_05", "CAS_Bass_Head:material1=grey_2guitar;CAS_Bass_Knobs:material1=grey_2guitar", "CAS_Bass_Neck>tex\\models\\Car_Instruments\\Bass\\ESP\\bass_fretboard_24_d_03|tex\\models\\Characters\\Layers\\CAB\\ESP\\Bass_Fretboard_24_inlay_05,4,grey_4,grey_5guitar"},
    {"ESP_Explorer_Rusty", "guitar", "ESP Explorer Rusty", "CAS_Guitar_Body:GTR63e_ESP_EX;CAS_Guitar_Neck:GTR_Fretboard_01;CAS_Guitar_Head:GTR63e_Neckhead;CAS_Guitar_Pickguards:gtr63e_esp_pg1;cas_guitar_bridges:GTR_Hardware63c;CAS_Guitar_Knobs:GTR63_Knob_Type1;CAS_Guitar_Pickups:GTR60b_Pkup_EMG", "", "CAS_Guitar_Neck>tex\\models\\Car_Instruments\\Guitars\\ESP\\gtr_fretboard_d_01|tex\\models\\Characters\\Layers\\CAG\\ESP\\GTR60b_ESP_Inlay_01,36,grey_5"},
    {"ESP_V_BlackCream", "guitar", "ESP V Black Cream", "CAS_Guitar_Body:GTR12b_ESP_BC;CAS_Guitar_Neck:GTR_Fretboard_04;CAS_Guitar_Head:GTR12b_Neckhead;CAS_Guitar_Pickguards:GTR12b_ESP_PG;cas_guitar_bridges:GTR12b_Bridge;CAS_Guitar_Knobs:GTR12b_Knob;CAS_Guitar_Pickups:GTR12b_Pkup_EMG", "", "CAS_Guitar_Neck>tex\\models\\Car_Instruments\\Guitars\\ESP\\gtr_fretboard_d4_01|tex\\models\\Characters\\Layers\\CAG\\ESP\\GTR60b_ESP_Inlay_01,36,grey_5"},
    {"MetallicaMagneticGrey", "bass", "Magnetic Grey", "CAS_Bass_Body:Bass8_ESP_Grey_08;CAS_Bass_Neck:Bass_Fretboard_24;CAS_Bass_Head:Bass8_Neckhead_08;CAS_Bass_Pickguards:none;CAS_Bass_Pickups:Bass_Pkup_Type1_Blk_2;cas_bass_bridges:Bass1_Bridge_5str_01;CAS_Bass_Knobs:Bass7_ESP_Knob_10_04", "CAS_Bass_Head:material1=grey_2guitar;CAS_Bass_Pickups:material1=grey_3guitar;cas_bass_bridges:material1=grey_2guitar;CAS_Bass_Knobs:material1=grey_2guitar", "CAS_Bass_Neck>tex\\models\\Car_Instruments\\Bass\\ESP\\bass_fretboard_24_d|tex\\models\\Characters\\Layers\\CAB\\ESP\\Bass_Fretboard_Clear,4,grey_4"},
    {"ESP_Explorer_DiamondPlate", "guitar", "ESP Explorer Diamond Plate", "CAS_Guitar_Body:GTR63c_ESP_EX;CAS_Guitar_Neck:GTR_Fretboard_01;CAS_Guitar_Head:GTR63c_Neckhead;CAS_Guitar_Pickguards:none;cas_guitar_bridges:GTR_Hardware63c;CAS_Guitar_Knobs:GTR63c_Knob_Type1;CAS_Guitar_Pickups:GTR63c_Pkup_EMG", "", "CAS_Guitar_Neck>tex\\models\\Car_Instruments\\Guitars\\ESP\\gtr_fretboard_d_01|tex\\models\\Characters\\Layers\\CAG\\ESP\\GTR63c_ESP_Inlay,36,grey_5"},
    {"ESP_V_FlyingDevil", "guitar", "ESP V Flying Devil", "CAS_Guitar_Body:GTR12E_ESP_FD;CAS_Guitar_Neck:GTR_Fretboard_04;CAS_Guitar_Head:GTR12E_Neckhead;CAS_Guitar_Pickguards:GTR12E_ESP_PG;cas_guitar_bridges:GTR_Bridge12E;CAS_Guitar_Knobs:GTR12e_Knob;CAS_Guitar_Pickups:GTR12e_Pkup_EMG", "", "CAS_Guitar_Neck>tex\\models\\Car_Instruments\\Guitars\\ESP\\gtr_fretboard_d4_01|tex\\models\\Characters\\Layers\\CAG\\ESP\\22frt_LD_06,36,grey_5"},
    {"MetallicaBlackPBass", "bass", "Black PBass", "CAS_Bass_Body:Bass16_ESP_Surveyor_02;CAS_Bass_Neck:Bass_Fretboard_22a;CAS_Bass_Head:Bass16_Neckhead_04;CAS_Bass_Pickguards:Bass16_Pickguard_01;CAS_Bass_Pickups:Bass_Pkup_Type1_Blk_2;cas_bass_bridges:Bass16_Bridge_4str_01;CAS_Bass_Knobs:Bass16_ESP_Knob_10_03", "CAS_Bass_Pickups:material1=grey_2guitar;cas_bass_bridges:material1=grey_2guitar", "CAS_Bass_Neck>tex\\models\\Car_Instruments\\Bass\\ESP\\bass_fretboard_22_d_02|tex\\models\\Characters\\Layers\\CAB\\ESP\\Bass_Fretboard_Inlay_06,4,grey_5guitar"},
    {"ESP_KH_Dracula", "guitar", "ESP KH Dracula", "CAS_Guitar_Body:GTR33_Drac;CAS_Guitar_Neck:GTR33_FBoard_Drac;CAS_Guitar_Head:GTR33_NekHed_Drac;CAS_Guitar_Pickguards:none;cas_guitar_bridges:GTR_Hardware02b;CAS_Guitar_Knobs:GTR33_Knobs_KH2;CAS_Guitar_Pickups:GTR33_Pickup_Drac", "", ""},
    {"ESP_KH_Anniversary", "guitar", "ESP KH Anniversary", "CAS_Guitar_Body:GTR33_ANNI;CAS_Guitar_Neck:GTR_Fretboard_24;CAS_Guitar_Head:GTR33D_NekHed;CAS_Guitar_Pickguards:none;cas_guitar_bridges:GTR33_Hardware01Z;CAS_Guitar_Knobs:GTR33_Knobs_KH2;CAS_Guitar_Pickups:GTR33_EMG", "CAS_Guitar_Head:material1=grey_2guitar;cas_guitar_bridges:material1=grey_2guitar", "CAS_Guitar_Neck>tex\\models\\Car_Instruments\\Guitars\\esp\\ESP_Fretboard_24frt|tex\\models\\Characters\\Layers\\CAG\\ESP\\ESP_FBrd_24_INLY_ANI,36"},
    {"ESP_JH_Rat_Rod", "guitar", "ESP JH Rat Rod", "CAS_Guitar_Body:GTR12_Rat_Rod;CAS_Guitar_Neck:GTR_Fretboard24_01;CAS_Guitar_Head:GTR12_Neckhead12;CAS_Guitar_Pickguards:none;cas_guitar_bridges:GTR12_ESP_Bridge_12;CAS_Guitar_Knobs:GTR12_ESP_Knob_10_3;CAS_Guitar_Pickups:GTR12_ESP_Pkup_2", "", "CAS_Guitar_Neck>tex\\models\\Car_Instruments\\Guitars\\esp\\gtr_fretboard24_d1_02|tex\\models\\Characters\\Layers\\CAG\\ESP\\24frt_LD_07,36"},
    {"ESP_KH_Bride", "guitar", "ESP KH Bride", "CAS_Guitar_Body:GTR33D_Bride;CAS_Guitar_Neck:GTR_FBoard_V1000;CAS_Guitar_Head:GTR33Brideshead;CAS_Guitar_Pickguards:none;cas_guitar_bridges:GTR33_Hardware01Z;CAS_Guitar_Knobs:GTR33_Knobs_KH2;CAS_Guitar_Pickups:GTR33_Pickup_Bride", "CAS_Guitar_Head:material1=grey_2guitar;cas_guitar_bridges:material1=grey_2guitar", "CAS_Guitar_Neck>tex\\models\\Car_Instruments\\Guitars\\esp\\ESP_Fretboard_24frt|tex\\models\\Characters\\Layers\\CAG\\ESP\\Bride_Inlay,36,grey_4guitar"},
    {"GHM_James_Truckster", "guitar", "ESP Truckster, James Hetfield", "CAS_Guitar_Body:GTR1_ESP_Truckster_01;CAS_Guitar_Neck:GTR_Fretboard_03;CAS_Guitar_Head:GTR1_Neckhead_01;CAS_Guitar_Pickguards:none;cas_guitar_bridges:GTR1_ESP_Bridge_01;CAS_Guitar_Knobs:GTR1_ESP_Knob_10_03;CAS_Guitar_Pickups:GTR1_ESP_EMG_Pkup_2", "", ""},
    {"GHM_Kirk_KH2", "guitar", "ESP KH-2, Kirk Hammett", "CAS_Guitar_Body:GTR33_ESP_KH2;CAS_Guitar_Neck:GTR33_FBoard_KH2Vint;CAS_Guitar_Head:GTR33_NeckHead;CAS_Guitar_Pickguards:none;cas_guitar_bridges:GTR33_Hardware02;CAS_Guitar_Knobs:GTR33_Knobs_KH2;CAS_Guitar_Pickups:GTR33_EMG", "", ""},
    {"GHM_Band_Surveyor", "bass", "ESP Surveyor, Metallica", "CAS_Bass_Body:Bass16_ESP_Surveyor_02;CAS_Bass_Neck:Bass_Fretboard_22a;CAS_Bass_Head:Bass16_Neckhead_04;CAS_Bass_Pickguards:Bass16_Pickguard_01;CAS_Bass_Pickups:Bass_Pkup_Type1_Blk_2;cas_bass_bridges:Bass16_Bridge_4str_01;CAS_Bass_Knobs:Bass16_ESP_Knob_10_03", "", ""},
    {"GHM_Lemmy_Bass", "bass", "Bass, Lemmy", "CAS_Bass_Body:Bass15_Custom_Lemmy;CAS_Bass_Neck:Bass_Fretboard_22b;CAS_Bass_Head:Bass15_Neckhead_01;CAS_Bass_Pickguards:Bass15_Pickguard_01;CAS_Bass_Pickups:Bass15_Pickup_01;cas_bass_bridges:Bass15_Bridge_4str_03;CAS_Bass_Knobs:Bass15_Knob9_03", "", ""},
};
constexpr WtImage kGhmImages[] = {
    {"tex\\models\\Characters\\Layers\\CAG\\ESP\\GTR60b_ESP_Inlay_01", ""},
    {"tex\\models\\Characters\\Layers\\CAG\\ESP\\GTR8_Inlay_Spider_D", ""},
    {"tex\\models\\Characters\\Layers\\CAG\\ESP\\22frt_LD_05", ""},
    {"tex\\models\\Characters\\Layers\\CAG\\ESP\\gtr1_esp_inlay_01", ""},
    {"tex\\models\\Characters\\Layers\\CAG\\ESP\\GTR63d_ESP_Inlay", ""},
    {"tex\\models\\Characters\\Layers\\CAG\\ESP\\GTR5_Inlay_Cliff_D", ""},
    {"tex\\models\\Characters\\Layers\\CAG\\ESP\\22frt_LD_08", ""},
    {"tex\\models\\Car_Instruments\\Guitars\\esp\\esp_fboard_22B_d", "models\\CAR_Instruments\\Guitar\\ESP\\GTR_FBoard_22B"},
    {"tex\\models\\Characters\\Layers\\CAG\\ESP\\ESP_FBrd_22_INLY_ESP", ""},
    {"tex\\models\\Characters\\Layers\\CAG\\ESP\\GTR60c_ESP_Inlay_01", ""},
    {"tex\\models\\Characters\\Layers\\CAG\\ESP\\22frt_LD_07", ""},
    {"tex\\models\\Car_Instruments\\Guitars\\esp\\ESP_Fretboard_24frt", "models\\CAR_Instruments\\Guitar\\ESP\\GTR_FBoard_ESP_24Fret"},
    {"tex\\models\\Characters\\Layers\\CAG\\ESP\\24frt_LD_05", ""},
    {"tex\\models\\Characters\\Layers\\CAG\\ESP\\GTR63c_ESP_Inlay", ""},
    {"tex\\models\\Characters\\Layers\\CAG\\ESP\\22frt_LD_06", ""},
    {"tex\\models\\Characters\\Layers\\CAG\\ESP\\ESP_FBrd_24_INLY_ANI", ""},
    {"tex\\models\\Characters\\Layers\\CAG\\ESP\\24frt_LD_07", ""},
    {"tex\\models\\Characters\\Layers\\CAG\\ESP\\Bride_Inlay", ""},
};
constexpr WtSong kGhmSongs[] = {
    {"aceofspades", 0x59773DDA, 0xBA3D637F, "Band_Lemmy", "", "", "", "GHM_Lemmy_1", "", "", "", "", true},
    {"allnightmarelong", 0x5EE0B5BA, 0x4B58F1D4, "band_metallica", "GHM_Kirk_1", "GHM_Rob_1", "GHM_Lars_1", "GHM_James_1", "", "ESP_V_FlyingDevil", "MetallicaMexicali", "ESP_Explorer_Rusty"},
    {"battery", 0x3A05DD00, 0x4B58F1D4, "band_metallica", "GHM_Kirk_1", "GHM_Rob_1", "GHM_Lars_1", "GHM_James_1", "", "ESP_KH_Spider", "MetallicaMeanGreen", "ESP_V_Kill_Em_All"},
    {"brokenbeatandscarred", 0x60BB303F, 0x4B58F1D4, "band_metallica", "GHM_Kirk_1", "GHM_Rob_1", "GHM_Lars_1", "GHM_James_1", "", "ESP_KH_Dracula", "MetallicaBlackPBass", "ESP_JH_Rat_Rod"},
    {"creepingdeath", 0xD2C706BE, 0x4B58F1D4, "band_metallica", "GHM_Kirk_1", "GHM_Rob_1", "GHM_Lars_1", "GHM_James_1", "", "ESP_KH2_Vintage", "MetallicaBlueflame", "ESP_JH_IronCross"},
    {"cyanide", 0x6525555E, 0x4B58F1D4, "band_metallica", "GHM_Kirk_1", "GHM_Rob_1", "GHM_Lars_1", "GHM_James_1", "", "ESP_KH_Bride", "MetallicaBlueflame", "ESP_JH_Black_Truckster"},
    {"disposeableheroes", 0xC8527DB3, 0x4B58F1D4, "band_metallica", "GHM_Kirk_1", "GHM_Rob_1", "GHM_Lars_1", "GHM_James_1", "", "ESP_KH2_Vintage", "MetallicaArmy", "ESP_Explorer_So_What"},
    {"dyerseve", 0x12A3F125, 0x4B58F1D4, "band_metallica", "GHM_Kirk_1", "GHM_Rob_1", "GHM_Lars_1", "GHM_James_1", "", "ESP_KH2_Vintage", "MetallicaScorched", "ESP_JH_Grey_Truckster"},
    {"entersandman", 0x5C5BAD2E, 0x4B58F1D4, "band_metallica", "GHM_Kirk_1", "GHM_Rob_1", "GHM_Lars_1", "GHM_James_1", "", "ESP_KH2_Vintage", "MetallicaArmy", "ESP_Explorer_Ken_Lawrence"},
    {"evil", 0x0ABD7744, 0x9653E084, "Band_KingDiamond", "", "", "", "GHM_KingDiamond_1", "", "", "", "", true},
    {"fadetoblack", 0x729E9363, 0x4B58F1D4, "band_metallica", "GHM_Kirk_1", "GHM_Rob_1", "GHM_Lars_1", "GHM_James_1", "", "ESP_Midnight_Eclipse", "MetallicaLowrider", "ESP_Explorer_Ken_Lawrence"},
    {"fightfirewithfire", 0xC688460C, 0x4B58F1D4, "band_metallica", "GHM_Kirk_1", "GHM_Rob_1", "GHM_Lars_1", "GHM_James_1", "", "ESP_KH_Mummy", "MetallicaScorched", "ESP_V_Kill_Em_All"},
    {"forwhomthebelltolls", 0x044C591B, 0x4B58F1D4, "band_metallica", "GHM_Kirk_1", "GHM_Rob_1", "GHM_Lars_1", "GHM_James_1", "", "ESP_KH2_Vintage", "MetallicaLowrider", "ESP_JH_Black_Truckster"},
    {"frantic", 0x8B6CF123, 0x4B58F1D4, "band_metallica", "GHM_Kirk_1", "GHM_Rob_1", "GHM_Lars_1", "GHM_James_1", "", "ESP_Tiger_Stripe_Eclipse", "MetallicaMexicali", "ESP_JH_Grynch"},
    {"fuel", 0x4870BDB1, 0x4B58F1D4, "band_metallica", "GHM_Kirk_1", "GHM_Rob_1", "GHM_Lars_1", "GHM_James_1", "", "ESP_KH_Mummy", "MetallicaRedTiger", "ESP_JH_IronCross"},
    {"hitthelights", 0x3118F3A9, 0x4B58F1D4, "band_metallica", "GHM_Kirk_1", "GHM_Rob_1", "GHM_Lars_1", "GHM_James_1", "", "ESP_KH_Wavecaster", "MetallicaScorched", "ESP_V_Kill_Em_All"},
    {"kingnothing", 0x2C15ACA9, 0x4B58F1D4, "band_metallica", "GHM_Kirk_1", "GHM_Rob_1", "GHM_Lars_1", "GHM_James_1", "", "ESP_KH_Mummy", "MetallicaSacredBlue", "ESP_V_GreenFlames"},
    {"masterofpuppets", 0xAA2A4580, 0x4B58F1D4, "band_metallica", "GHM_Kirk_1", "GHM_Rob_1", "GHM_Lars_1", "GHM_James_1", "", "ESP_V_CherryRed", "MetallicaArmy", "ESP_Explorer_Ken_Lawrence"},
    {"mercyfulfate", 0x9653E084, 0x4B58F1D4, "band_metallica", "GHM_Kirk_1", "GHM_Rob_1", "GHM_Lars_1", "GHM_James_1", "", "ESP_KH_Spider", "MetallicaBlueInfection", "ESP_JH_IronCross"},
    {"myapocalypse", 0x677994A6, 0x4B58F1D4, "band_metallica", "GHM_Kirk_1", "GHM_Rob_1", "GHM_Lars_1", "GHM_James_1", "", "ESP_KH_Dracula", "MetallicaMagneticGrey", "ESP_V_Kill_Em_All"},
    {"noleafclover", 0x5D547E22, 0x4B58F1D4, "band_metallica", "GHM_Kirk_1", "GHM_Rob_1", "GHM_Lars_1", "GHM_James_1", "", "ESP_Tiger_Stripe_Eclipse", "MetallicaTiki", "ESP_Explorer_Ken_Lawrence"},
    {"nothingelsematters", 0x518FC812, 0x4B58F1D4, "band_metallica", "GHM_Kirk_1", "GHM_Rob_1", "GHM_Lars_1", "GHM_James_1", "", "ESP_Red_Eclipse", "MetallicaBluescale", "ESP_Explorer_Ken_Lawrence"},
    {"one", 0xFC128186, 0x4B58F1D4, "band_metallica", "GHM_Kirk_1", "GHM_Rob_1", "GHM_Lars_1", "GHM_James_1", "", "ESP_KH2_Vintage", "MetallicaBlueInfection", "ESP_Explorer_Ken_Lawrence"},
    {"orion", 0x20D713D7, 0x4B58F1D4, "band_metallica", "GHM_Kirk_1", "GHM_Rob_1", "GHM_Lars_1", "GHM_James_1", "", "ESP_KH_Boris", "MetallicaBlueflame", "ESP_JH_CliffBurton"},
    {"sadbuttrue", 0xADA1AD1B, 0x4B58F1D4, "band_metallica", "GHM_Kirk_1", "GHM_Rob_1", "GHM_Lars_1", "GHM_James_1", "", "ESP_Alexi_Jackson_rhodes", "MetallicaClown", "ESP_Explorer_Black_DiamondPlate"},
    {"sanitarium", 0x58A9349D, 0x4B58F1D4, "band_metallica", "GHM_Kirk_1", "GHM_Rob_1", "GHM_Lars_1", "GHM_James_1", "", "ESP_Red_Eclipse", "MetallicaBluescale", "ESP_Explorer_Ken_Lawrence"},
    {"seekanddestroy", 0x95F3E276, 0x4B58F1D4, "band_metallica", "GHM_Kirk_1", "GHM_Rob_1", "GHM_Lars_1", "GHM_James_1", "", "ESP_V_BlackCream", "MetallicaMexicali", "ESP_Explorer_Rusty"},
    {"suicideandredemptionj", 0xF381C77A, 0x4B58F1D4, "band_metallica", "GHM_Kirk_1", "GHM_Rob_1", "GHM_Lars_1", "GHM_James_1", "", "ESP_KH_Anniversary", "MetallicaScorched", "ESP_Explorer_Ken_Lawrence"},
    {"suicideandredemptionk", 0x3F2BC7E4, 0x4B58F1D4, "band_metallica", "GHM_Kirk_1", "GHM_Rob_1", "GHM_Lars_1", "GHM_James_1", "", "ESP_KH_Anniversary", "MetallicaScorched", "ESP_Explorer_Ken_Lawrence"},
    {"thatwasjustyourlife", 0xF8DE7350, 0x4B58F1D4, "band_metallica", "GHM_Kirk_1", "GHM_Rob_1", "GHM_Lars_1", "GHM_James_1", "", "ESP_KH_Anniversary", "MetallicaMeanGreen", "ESP_JH_IronCross"},
    {"thedaythatnevercomes", 0xBD0CAC2C, 0x4B58F1D4, "band_metallica", "GHM_Kirk_1", "GHM_Rob_1", "GHM_Lars_1", "GHM_James_1", "", "ESP_V_CherryRed", "MetallicaBluescale", "ESP_JH_Black_Truckster"},
    {"thejudaskiss", 0x92C46FD5, 0x4B58F1D4, "band_metallica", "GHM_Kirk_1", "GHM_Rob_1", "GHM_Lars_1", "GHM_James_1", "", "ESP_KH_Anniversary", "MetallicaMagneticGrey", "ESP_JH_Rat_Rod"},
    {"thememoryremains", 0x9C509AD1, 0x4B58F1D4, "band_metallica", "GHM_Kirk_1", "GHM_Rob_1", "GHM_Lars_1", "GHM_James_1", "", "ESP_KH_Mummy", "MetallicaTiki", "ESP_JH_CliffBurton"},
    {"theshorteststraw", 0x484B7ACD, 0x4B58F1D4, "band_metallica", "GHM_Kirk_1", "GHM_Rob_1", "GHM_Lars_1", "GHM_James_1", "", "ESP_KH_Spider", "MetallicaMagneticGrey", "ESP_JH_IronCross"},
    {"thethingthat", 0x5B01626F, 0x4B58F1D4, "band_metallica", "GHM_Kirk_1", "GHM_Rob_1", "GHM_Lars_1", "GHM_James_1", "", "ESP_V_FlyingDevil", "MetallicaRedTiger", "ESP_Explorer_DiamondPlate"},
    {"theunforgiven", 0xB5DC0AC8, 0x4B58F1D4, "band_metallica", "GHM_Kirk_1", "GHM_Rob_1", "GHM_Lars_1", "GHM_James_1", "", "ESP_Red_Eclipse", "MetallicaSacredBlue", "ESP_Explorer_Ken_Lawrence"},
    {"theunforgiveniii", 0xA66E82F5, 0x4B58F1D4, "band_metallica", "GHM_Kirk_1", "GHM_Rob_1", "GHM_Lars_1", "GHM_James_1", "", "ESP_Midnight_Eclipse", "MetallicaSacredBlue", "ESP_Explorer_Ken_Lawrence"},
    {"whereverimayroam", 0xC4C7CE24, 0x4B58F1D4, "band_metallica", "GHM_Kirk_1", "GHM_Rob_1", "GHM_Lars_1", "GHM_James_1", "", "ESP_KH2_Vintage", "MetallicaBlackPBass", "ESP_Explorer_Rusty"},
    {"whiplash", 0x0982AE19, 0x4B58F1D4, "band_metallica", "GHM_Kirk_1", "GHM_Rob_1", "GHM_Lars_1", "GHM_James_1", "", "ESP_KH_Wavecaster", "MetallicaBlueInfection", "ESP_V_Kill_Em_All"},
    // Songs of other games by the same artists, by WoR's name only: Lemmy sings Motorhead's with his bass, as Ace of
    // Spades (World Tour's downloadable Jailbait, Iron Fist, Love Me Like A Reptile), but its Overkill without it (its
    // clips hold the microphone, and the bass floated beside him); Metallica plays World Tour's Trapped Under Ice (its
    // clips hold the microphone too: James without a guitar) and Death Magnetic's The End Of The Line (no clips of its
    // own: James with his).
    {"dlc301", 0, 0, "Band_Lemmy", "", "", "", "GHM_Lemmy_1", "", "", "", "", true, "dlc301", 0},
    {"dlc107", 0, 0, "Band_Lemmy", "", "", "", "GHM_Lemmy_1", "", "", "", "", true, "dlc107", 2},
    {"dlc108", 0, 0, "Band_Lemmy", "", "", "", "GHM_Lemmy_1", "", "", "", "", true, "dlc108", 2},
    {"dlc109", 0, 0, "Band_Lemmy", "", "", "", "GHM_Lemmy_1", "", "", "", "", true, "dlc109", 2},
    {"dlc329", 0, 0, "band_metallica", "GHM_Kirk_1", "GHM_Rob_1", "GHM_Lars_1", "GHM_James_1", "", "", "", "", false, "dlc329", 0},
    {"dlc17", 0, 0, "band_metallica", "GHM_Kirk_1", "GHM_Rob_1", "GHM_Lars_1", "GHM_James_1", "", "", "", "", false, "dlc17", 1},
};
constexpr WtLookInstruments kGhmLookInstruments[] = {
    {"James", "GHM_James_Truckster", "GHM_Band_Surveyor"},
    {"Kirk", "GHM_Kirk_KH2", "GHM_Band_Surveyor"},
    {"Rob", "GHM_James_Truckster", "GHM_Band_Surveyor"},
    {"Lemmy", "", "GHM_Lemmy_Bass"},
    {"KingDiamond", "", "GHM_Lemmy_Bass"},
};

// A drummer's own kits (GH Metallica's Lars Ulrich; GH Van Halen's Alex): each kit's model in the game's drums pak (its
// records on the sticks' bones left out: WoR draws the sticks as their own part), our id and path for it and the venues
// (imported venues' ids) where the game gave the drummer that kit; the game's ZONES/global where its drummer skeletons
// are, the looks that play it with the game's drummer skeleton of that look (whose kit bones, 114-125, are where the
// kit's pieces are modelled), and the game's setting that picks the kit elsewhere (none: the first). In the definitions
// each kit is a hidden CAS_Drums part and each of those looks names them (kit=, kit_skeleton=, kit_venues=,
// kit_choice=); the game gives the look its kit in the songs with the drummer's capture.
struct WtKitLook {
  const char* base;      // the look's file name part (Lars_1)
  const char* skeleton;  // the game's drummer skeleton with the kits' layout
};
struct WtKitModel {
  const char* source;
  const char* id;
  const char* mesh;
  const char* venues;    // "venue,venue" (the imported venues' ids), or ""
};
struct WtKit {
  const char* pak;
  std::span<const WtKitModel> models;
  const char* global_pak;
  const char* global_pab;
  std::span<const WtKitLook> looks;
  const char* choice = nullptr;  // the game's setting that picks the kit outside its venues
};
constexpr WtKitLook kGhmKitLooks[] = {{"Lars_1", "GH_Rocker_Male_LarsUlrich_Drummer"},
                                      {"Lars_2", "GH_Rocker_Male_LarsU_ALT_Drummer"},
                                      {"Lars_zomb", "GH_Rocker_Male_LarsUlrich_Drummer"}};
constexpr WtKitModel kGhmKitModels[] = {
    {"models\\talent\\lars_drumkit", "GHM_Lars_Drumkit", "models\\GHM\\Drums\\Lars_Drumkit", ""}};
constexpr WtKit kGhmKit{"DATA/PAK/CAS/cas_drumspak.pak.xen", kGhmKitModels, "DATA/COMPRESSED/ZONES/global.pak.xen",
                        "DATA/COMPRESSED/ZONES/global.pab.xen", kGhmKitLooks};
// GH Van Halen's Alex: five kits, one per venue (its venue_specific_instrument_data; Berlin names none); outside them
// the launcher's choice (imported_kit_ghvh, 1-5; Gustavo 2026-12-07).
constexpr WtKitLook kGhvhKitLooks[] = {{"Alex_1", "GH_Rocker_Male_AlexVH_Drummer"},
                                       {"Alex_2", "GH_Rocker_Male_AlexAlt_Drummer"}};
constexpr WtKitModel kGhvhKitModels[] = {
    {"models\\car_instruments\\drums\\vh_drumset01", "GHVH_VH_DrumSet01", "models\\GHVH\\Drums\\VH_DrumSet01",
     "load_z_Starwood"},
    {"models\\car_instruments\\drums\\vh_drumset02", "GHVH_VH_DrumSet02", "models\\GHVH\\Drums\\VH_DrumSet02",
     "load_z_frankenstrat,load_z_rome"},
    {"models\\car_instruments\\drums\\vh_drumset03", "GHVH_VH_DrumSet03", "models\\GHVH\\Drums\\VH_DrumSet03",
     "load_z_drum_kit,load_z_london"},
    {"models\\car_instruments\\drums\\vh_drumset04", "GHVH_VH_DrumSet04", "models\\GHVH\\Drums\\VH_DrumSet04",
     "load_z_la_block_party,load_z_paris"},
    {"models\\car_instruments\\drums\\vh_drumset05", "GHVH_VH_DrumSet05", "models\\GHVH\\Drums\\VH_DrumSet05",
     "load_z_s_stage"}};
constexpr WtKit kGhvhKit{"DATA/PAK/CAS/cas_drumspak.pak.xen", kGhvhKitModels, "DATA/COMPRESSED/ZONES/global.pak.xen",
                         "DATA/COMPRESSED/ZONES/global.pab.xen", kGhvhKitLooks, "imported_kit_ghvh"};
constexpr int kKitFirstBone = 114, kKitLastBone = 125;   // the drummer skeleton's kit pieces
const std::set<uint32_t> kStickBones = {112, 113};

// A prop a song's capture puts in a band member's hand, out of a look's own skin (GH Van Halen's EddieDrill: Eddie's
// drill in Intruder / (Oh) Pretty Woman, its three meshes rigid on bone_ik_hand_guitar_r, the band skeleton's bone 115,
// which the song's clips move). It becomes a hidden part of
// the microphone slot (CAS_Mic: WoR builds every guitarist and bassist with a microphone it keeps hidden), and a
// [song_prop] block names it for the song: the game gives it to whoever plays `part` there and shows it only while the
// prop's bone is within `distance` metres of `hand` during the song's clips (GHWoRRecomp's src/imported_scripts.cpp,
// imported_song_prop_*). No animation is changed.
struct WtProp {
  const char* skin;      // in cas_full_parts, without its extension
  uint32_t bone;         // its records: those rigid on this bone of the band skeleton
  const char* bone_name;
  const char* id;        // the CAS_Mic part's id
  const char* name;      // its name (in no menu)
  const char* song;      // WoR's name of the song
  const char* part;      // who holds it: the part they play
  const char* hand;      // the bone that holds it
  const char* distance;  // metres: held within it (the drill 0.19 from the right hand's target, 0.5-4 m elsewhere)
};
constexpr WtProp kGhvhDrill{"models\\talent\\eddiedrill", 115, "bone_ik_hand_guitar_r", "MIC_GHVH_Drill",
                            "Eddie's drill", "dlc482", "guitar", "bone_ik_hand_slave_r", "0.3"};

// A dictionary of `from`'s textures `keys` (those it holds), each decoded and compressed again (DXT, its mips packed:
// xenos_tex.h): a look's .tex shares the memory of its small textures between them (a texture of size 0 inside
// another's mips), so they cannot be copied out as they are. A texture that does not decode is noted under `what`.
std::vector<uint8_t> TexRecoded(std::span<const uint8_t> from, std::span<const uint32_t> keys, const std::string& what,
                                ImportResult& result) {
  const std::vector<uint32_t> held = gh::TexKeys(from);
  std::vector<gh::TexLevels> textures;
  for (uint32_t key : keys) {
    if (std::find(held.begin(), held.end(), key) == held.end()) continue;
    const gh::Image image = gh::DecodeTexture(from, key);
    if (image.rgba.empty() || image.width < 4 || image.height < 4) {
      result.notes.push_back(what + ": texture " + Hex8(key) + " not decoded (drawn without it)");
      continue;
    }
    gh::TexLevels t = gh::PictureToDxt(image.rgba, image.width, image.height);
    t.key = key;
    textures.push_back(std::move(t));
  }
  if (textures.empty()) throw Failure("none of its textures decoded");
  return gh::XenosDictionary(textures);
}

// A World Tour-era game: its id (SourceGames'), its short name in the characters' names, the prefix of its files and
// ids, its looks, whether its looks get moving hair (hair_cloth.h), its instruments (their parts, presets and paks)
// and the presets its characters play by default. Both keep their characters in the same two archives.
struct WtGame {
  const char* id;
  const char* title;
  const char* prefix;
  std::span<const WtLook> looks;
  bool hair;
  std::span<const WtPart> parts = {};
  std::span<const WtPreset> presets = {};
  std::span<const char* const> instrument_paks = {};
  const char* guitar = nullptr;  // every look's guitar preset
  const char* bass = nullptr;
  std::span<const WtSong> songs = {};
  const WtKit* kit = nullptr;
  std::span<const WtLookInstruments> look_instruments = {};
  std::span<const WtImage> images = {};
  const WtProp* prop = nullptr;
  bool hair_follows_head = false;  // its hair without walls on the torso (hair_cloth.h)
};
// World Tour's guests in its songs, by WoR's name (World Tour's songs are WoR's dlc251-dlc336): a singer who plays
// guitar (Zakk in Stillborn, Jimi, Billy) or bass (Sting) as the singer with that instrument; the duels' boss the
// guitarist.
constexpr WtSong kGhwtSongs[] = {
    {"crazytrain", 0, 0, "none", "GHWT_Zakk_1", "", "", "GHWT_Ozzy_1", "", "", "", "", true, "dlc263"},
    {"mrcrowley", 0, 0, "none", "GHWT_Zakk_1", "", "", "GHWT_Ozzy_1", "", "", "", "", true, "dlc292"},
    {"stillborn", 0, 0, "none", "", "", "", "GHWT_Zakk_1", "", "", "", "", true, "dlc319", 1},
    {"stranglehold", 0, 0, "none", "GHWT_Ted_1", "", "", "", "", "", "", "", true, "dlc320"},
    {"bossted", 0, 0, "none", "GHWT_Ted_1", "", "", "", "", "", "", "", true, "dlc260"},
    {"bosszakk", 0, 0, "none", "GHWT_Zakk_1", "", "", "", "", "", "", "", true, "dlc261"},
    {"dammit", 0, 0, "none", "", "", "GHWT_Travis_1", "", "", "", "", "", true, "dlc264"},
    {"demolitionman", 0, 0, "none", "", "", "", "GHWT_Sting_1", "", "", "", "", true, "dlc265", 2},
    {"miserybusiness", 0, 0, "none", "", "", "", "GHWT_Hayley_1", "", "", "", "", true, "dlc289"},
    {"purplehaze", 0, 0, "none", "", "", "", "GHWT_Jimi_1", "", "", "", "", true, "dlc306", 1},
    {"windcriesmary", 0, 0, "none", "", "", "", "GHWT_Jimi_1", "", "", "", "", true, "dlc335", 1},
    {"today", 0, 0, "none", "", "", "", "GHWT_Billy_1", "", "", "", "", true, "dlc326", 1},
};
constexpr WtGame kGhm{"ghm",     "GH Metallica",      "GHM",      kGhmLooks, true,     kGhmParts,
                      kGhmPresets, kGhvhInstrumentPaks, nullptr,    nullptr,   kGhmSongs, &kGhmKit,
                      kGhmLookInstruments, kGhmImages};
constexpr WtGame kGhvh{"ghvh",         "GH Van Halen",       "GHVH",
                       kGhvhLooks,     true,                 kGhvhParts,
                       kGhvhPresets,   kGhvhInstrumentPaks,  "VH_Red_Frankenstrat",
                       "VH_Blue_Bass", kGhvhSongs,           &kGhvhKit,
                       {},             {},                   &kGhvhDrill};
constexpr WtGame kGhsh{"ghsh",       "GH Smash Hits",     "GHSH",   kGhshLooks, true,    kGhshParts,
                       kGhshPresets, kGhshInstrumentPaks, nullptr, nullptr,   {},      nullptr,
                       {},           kGhshImages};
// Its singers turn their heads far (Ozzy's in Crazy Train and Mr. Crowley): their hair follows the head.
constexpr WtGame kGhwt{"ghwt",  "GH World Tour", "GHWT", kGhwtLooks, true, {}, {}, {}, nullptr, nullptr, kGhwtSongs,
                       nullptr, {},              {},     nullptr,    true};
constexpr const char* kWtParts = "DATA/PAK/CAS/cas_full_parts.pak.xen";
// A file only World Tour's disc has (its Ted Nugent duel): GH Metallica's, GH Van Halen's and Smash Hits' have the same
// character paks.
constexpr const char* kGhwtWitness = "DATA/COMPRESSED/SONGS/BossTed_song.pak.xen";
constexpr const char* kWtSkeletons = "DATA/COMPRESSED/PAK/global_rag_skel.pak.xen";

// A pak's files by their full path's key (the World Tour-era ones unwrapped).
std::unordered_map<uint32_t, std::vector<uint8_t>> PakFiles(const SourceFiles& files, const char* path) {
  const auto raw = files.Read(path);
  if (!raw) throw Failure(std::string(path) + " not found in " + files.Describe());
  const std::vector<uint8_t> pak = gh::Inflate(*raw);
  std::unordered_map<uint32_t, std::vector<uint8_t>> out;
  for (const gh::PakEntry& e : gh::PakEntries(pak)) {
    out[e.full] = gh::Unwrap(std::span<const uint8_t>(pak).subspan(e.at, e.size));
  }
  return out;
}

// A game's instruments converted (WtInstrumentToGh5 then Gh5SkinToWor; the .tex as it is): the archive's files, the
// definitions' [instrument] and [instrument_preset] sections, the presets whose every part came out.
struct WtInstruments {
  std::vector<std::pair<std::string, std::vector<uint8_t>>> files;
  std::vector<std::vector<std::pair<std::string, std::string>>> parts, presets;
  std::set<std::string> whole;
};

WtInstruments ConvertWtInstruments(const WtGame& game, const SourceFiles& files, ImportResult& result) {
  WtInstruments out;
  if (game.parts.empty()) return out;
  std::unordered_map<uint32_t, std::vector<uint8_t>> paks;
  for (const char* path : game.instrument_paks) {
    if (!files.Exists(path)) {
      result.skipped.push_back(std::string(path) + " not found: no instruments");
      return out;
    }
    for (auto& [key, data] : PakFiles(files, path)) paks.emplace(key, std::move(data));
  }
  std::set<std::string> converted, failed, seen;
  for (const WtPart& part : game.parts) {
    const std::string source = part.source;
    const std::string path =
        std::string("models\\") + game.prefix + "\\Instruments\\" + source.substr(source.find_last_of('\\') + 1);
    if (!seen.count(path)) {
      seen.insert(path);
      auto skin = paks.find(gh::Key(source + ".skin"));
      auto tex = paks.find(gh::Key(source + ".tex"));
      if (skin == paks.end() || tex == paks.end()) {
        result.skipped.push_back(source + ": its skin or texture not found");
        failed.insert(path);
      } else {
        try {
          out.files.emplace_back(path + ".skin", gh::Gh5SkinToWor(gh::WtInstrumentToGh5(skin->second)));
          out.files.emplace_back(path + ".tex", gh::WtInstrumentTex(tex->second));
        } catch (const std::runtime_error& e) {
          result.skipped.push_back(source + ": " + e.what());
          failed.insert(path);
        }
      }
    }
    if (failed.count(path)) continue;
    converted.insert(LowerAscii(part.id));
    std::vector<std::pair<std::string, std::string>> fields = {
        {"array", part.array}, {"id", part.id}, {"mesh", path}, {"game", game.id}};
    for (const std::string& line : Split(part.strings, '|')) {
      const size_t eq = line.find('=');
      if (eq != std::string::npos) fields.emplace_back(line.substr(0, eq), line.substr(eq + 1));
    }
    if (*part.include) fields.emplace_back("include", part.include);
    out.parts.push_back(std::move(fields));
    ++result.instruments;
  }
  // The images the presets' cap names that WoR lacks: a layer image as the game has it, a base texture made an image
  // from its part's .tex (gh::TexEntryToImg).
  for (const WtImage& image : game.images) {
    const std::string name = image.name;
    try {
      if (!*image.part) {
        auto img = paks.find(gh::Key(name + ".img"));
        if (img == paks.end()) throw Failure("not found");
        out.files.emplace_back(name + ".img", img->second);
      } else {
        auto tex = paks.find(gh::Key(std::string(image.part) + ".tex"));
        if (tex == paks.end()) throw Failure(std::string(image.part) + ".tex not found");
        out.files.emplace_back(name + ".img", gh::TexEntryToImg(tex->second, gh::Key(name + ".dds")));
      }
    } catch (const std::runtime_error& e) {
      result.skipped.push_back(name + ".img: " + e.what() + " (its inlay not drawn)");
    }
  }
  std::set<std::string> ours;
  for (const WtPart& part : game.parts) ours.insert(LowerAscii(part.id));
  for (const WtPreset& preset : game.presets) {
    // Whole when every part it names came out (a part the game's table lacks is WoR's own).
    bool whole = true;
    for (const std::string& p : Split(preset.parts, ';')) {
      const std::string id = LowerAscii(p.substr(p.find(':') + 1));
      if (id != "none" && ours.count(id) && !converted.count(id)) whole = false;
    }
    if (!whole) {
      result.skipped.push_back(std::string(preset.id) + ": a part missing");
      continue;
    }
    out.whole.insert(preset.id);
    out.presets.push_back({{"id", preset.id},
                           {"instrument", preset.instrument},
                           {"name", std::string(preset.name) + " (" + game.title + ")"},
                           {"parts", preset.parts}});
    if (*preset.colors) out.presets.back().emplace_back("colors", preset.colors);
    if (*preset.cap) out.presets.back().emplace_back("cap", preset.cap);
  }
  return out;
}

ImportResult ImportWt(const WtGame& game, const SourceFiles& files, const std::filesystem::path& wor_archives,
                      const std::filesystem::path& out_dir, const ImportTexts& texts,
                      const std::function<void(int, int)>& progress, const std::atomic<bool>* cancel,
                      const ImportWhat& what) {
  ImportResult result;
  const auto parts = PakFiles(files, kWtParts);
  const auto skeletons = PakFiles(files, kWtSkeletons);
  const WorRefs refs(wor_archives);
  const SharedTextures shared(files, wor_archives, result);
  PackWriter pack(out_dir, game.id);
  pack.defs = std::string("# ") + game.title + "'s characters, imported by the launcher from " + files.Describe() +
              "\n\n";
  const int total = what.characters ? int(game.looks.size()) : 0;
  int done = 0;
  const std::string prefix = game.prefix;
  // Its guitars and basses first (Mods > Import's Instruments tick): a look names its game's guitar and bass only when
  // they came out whole.
  WtInstruments instruments = what.instruments ? ConvertWtInstruments(game, files, result) : WtInstruments{};
  // A song's prop (Eddie's drill) with the instruments: its meshes and the materials they name, the textures they name
  // out of the look's .tex (and its game's shared ones), a hidden microphone part and the song's [song_prop].
  bool prop_made = false;
  if (const WtProp* prop = game.prop; prop && what.instruments) {
    try {
      auto skin = parts.find(gh::Key(std::string(prop->skin) + ".skin"));
      auto tex = parts.find(gh::Key(std::string(prop->skin) + ".tex"));
      if (skin == parts.end() || tex == parts.end()) throw Failure("its look's skin or texture not found");
      const std::vector<uint8_t> part =
          gh::Gh5SkinToWor(gh::WtInstrumentToGh5(gh::WtSkinOnlyRecords(skin->second, {prop->bone})));
      std::vector<uint8_t> own = TexRecoded(tex->second, gh::SkinTextureKeys(part), prop->id, result);
      own = shared.Complete(prop->id, part, std::move(own), result);
      const std::string path = std::string("models\\") + game.prefix + "\\Instruments\\" + prop->id;
      instruments.files.emplace_back(path + ".skin", part);
      instruments.files.emplace_back(path + ".tex", std::move(own));
      instruments.parts.push_back({{"array", "CAS_Mic"},
                                   {"id", prop->id},
                                   {"name", std::string(prop->name) + " (" + game.title + ")"},
                                   {"mesh", path},
                                   {"game", game.id},
                                   {"hidden", "1"}});
      prop_made = true;
    } catch (const std::runtime_error& e) {
      result.skipped.push_back(std::string(prop->id) + ": " + e.what() + " (its song plays without it)");
    }
  }
  const bool own_guitar = game.guitar && instruments.whole.count(game.guitar);
  const bool own_bass = game.bass && instruments.whole.count(game.bass);
  // A drummer's own kits (with the characters): each skin without the sticks, the game's drummer skeletons with their
  // layout. Without them the looks play WoR's kits.
  struct ConvertedKit {
    const WtKitModel* model;
    std::vector<uint8_t> skin, tex;
  };
  std::vector<ConvertedKit> kits;
  std::unordered_map<uint32_t, std::vector<uint8_t>> kit_skeletons;
  if (game.kit && what.characters) {
    try {
      const auto drums = PakFiles(files, game.kit->pak);
      const auto index = files.Read(game.kit->global_pak), pab = files.Read(game.kit->global_pab);
      if (!index || !pab) throw Failure("the drummer skeletons not found");
      for (const WtKitModel& m : game.kit->models) {
        auto skin = drums.find(gh::Key(std::string(m.source) + ".skin"));
        auto tex = drums.find(gh::Key(std::string(m.source) + ".tex"));
        if (skin == drums.end() || tex == drums.end()) {
          result.skipped.push_back(std::string(m.id) + ": its model not found");
          continue;
        }
        try {
          kits.push_back({&m, gh::Gh5SkinToWor(gh::WtInstrumentToGh5(gh::WtSkinWithoutRecords(skin->second,
                                                                                               kStickBones))),
                          tex->second});
        } catch (const std::runtime_error& e) {
          result.skipped.push_back(std::string(m.id) + ": " + e.what());
        }
      }
      for (ghqb::Entry& e : ghqb::ReadSplitPak(gh::Inflate(*index), gh::Inflate(*pab))) {
        if (e.kind == gh::Key(".ske")) kit_skeletons[e.full] = std::move(e.data);
      }
    } catch (const std::runtime_error& e) {
      result.skipped.push_back(std::string(game.title) + "'s kits: " + e.what());
      kits.clear();
    }
  }
  bool kit_used = false;
  for (const WtLook& look : what.characters ? std::span<const WtLook>(game.looks) : std::span<const WtLook>()) {
    if (cancel && cancel->load()) throw Failure("cancelled");
    if (progress) progress(done, total);
    ++done;
    auto sk = skeletons.find(gh::Key(std::string("skeletons\\") + look.skeleton + ".ske"));
    auto skin = parts.find(gh::Key(std::string("models\\talent\\") + look.mesh + ".skin"));
    auto tex = parts.find(gh::Key(std::string("models\\talent\\") + look.mesh + ".tex"));
    if (sk == skeletons.end() || skin == parts.end() || tex == parts.end()) {
      result.skipped.push_back(std::string(look.mesh) + ": its skin, texture or skeleton not found");
      continue;
    }
    const std::string base = std::string(look.who) + "_" + (look.look ? std::to_string(look.look) : "zomb");
    try {
      const gh::Skeleton skel = gh::ReadSkeleton(sk->second);
      const std::string like = refs.ClosestLike(skel, look.female);
      const std::vector<uint8_t> gh5_skin = gh::WtSkinToGh5(skin->second, gh::Key(base));
      std::vector<uint8_t> wor_skin = gh::Gh5SkinToWor(gh5_skin);
      const Skeletons built = BuildSkeletons(refs, like, skel);
      // Its hair and clothes: a cloth from its accessory chains; the skin gets a control node a piece only with one
      // (the nodes change no mesh or vertex).
      gh::HairCloth hair;
      if (game.hair) {
        hair = gh::MakeHairCloth(wor_skin, gh::ReadSkeleton(built.guitar), true, game.hair_follows_head, true);
        if (!hair.clt.empty()) {
          std::vector<uint8_t> nodes;
          for (uint32_t control : hair.controls) {
            const std::vector<uint8_t> node = gh::ClothControlNode(control);
            nodes.insert(nodes.end(), node.begin(), node.end());
          }
          wor_skin = gh::Gh5SkinToWor(gh5_skin, nodes);
        }
      }
      gh::HoldAccessoryBones(wor_skin, gh::ReadSkeleton(built.guitar));
      const std::string mesh = "models\\" + prefix + "\\" + look.who + "\\" + base;
      const std::string rocker = "skeletons\\" + prefix + "_Rocker_" + base,
                        drum = "skeletons\\" + prefix + "_Drummer_" + base;
      pack.archive().Add(mesh + ".skin", wor_skin);
      pack.archive().Add(mesh + ".tex", shared.Complete(prefix + "_" + base, wor_skin, tex->second, result));
      pack.archive().Add(rocker + ".ske", built.guitar);
      pack.archive().Add(drum + ".ske", built.drummer);
      if (!hair.clt.empty()) pack.archive().Add(mesh + ".clt", hair.clt);
      // The look's own kit: its drummer skeleton with the kit's layout.
      std::string kit_skeleton;
      for (const WtKitLook& k : !kits.empty() ? game.kit->looks : std::span<const WtKitLook>()) {
        auto own = kit_skeletons.find(gh::Key(k.skeleton));
        if (base != k.base || own == kit_skeletons.end()) continue;
        kit_skeleton = drum + "_Kit";
        pack.archive().Add(kit_skeleton + ".ske", gh::TakeKitBones(built.drummer, own->second, kKitFirstBone,
                                                                   kKitLastBone));
      }
      const std::string variant = look.look ? texts.outfit + " " + std::to_string(look.look) : texts.zombie;
      std::vector<std::pair<std::string, std::string>> fields = {
          {"id", prefix + "_" + base}};
      if (!kit_skeleton.empty()) {
        std::string ids, venues;
        for (const ConvertedKit& k : kits) {
          ids += (ids.empty() ? "" : ",") + std::string(k.model->id);
          std::string_view v = k.model->venues;
          while (!v.empty()) {
            const size_t comma = v.find(',');
            venues += (venues.empty() ? "" : ",") + std::string(v.substr(0, comma)) + "=" + k.model->id;
            v = comma == std::string_view::npos ? std::string_view() : v.substr(comma + 1);
          }
        }
        fields.insert(fields.end(), {{"kit", ids}, {"kit_skeleton", kit_skeleton}});
        if (!venues.empty()) fields.emplace_back("kit_venues", venues);
        if (game.kit->choice) fields.emplace_back("kit_choice", game.kit->choice);
        kit_used = true;
      }
      fields.insert(fields.end(), {
          {"name", std::string(look.name) + " (" + game.title + ", " + variant + ")"},
          {"mesh", mesh},
          {"body_skeleton", rocker},
          {"body_skeleton2", drum},
          {"skeleton_id", LowerAscii(prefix) + "_rocker_" + LowerAscii(base)},
          {"stick_left", Fixed6(built.left)},
          {"stick_right", Fixed6(built.right)},
          {"like", like}});
      // Its guitar and bass: the look's own presets, else the game's (each only when it came out whole).
      const char* guitar = own_guitar ? game.guitar : nullptr;
      const char* bass = own_bass ? game.bass : nullptr;
      for (const WtLookInstruments& li : game.look_instruments) {
        if (std::string(li.who) != look.who) continue;
        if (*li.guitar && instruments.whole.count(li.guitar)) guitar = li.guitar;
        if (*li.bass && instruments.whole.count(li.bass)) bass = li.bass;
      }
      if (guitar) fields.emplace_back("guitar", guitar);
      if (bass) fields.emplace_back("bass", bass);
      if (!hair.clt.empty()) {
        fields.insert(fields.end(), {{"cloth", mesh},
                                     {"cloth_coll_skeleton", gh::kHairCollisionSkeleton},
                                     {"cloth_coll_bones", hair.collision_bones}});
        ++result.with_hair;
      }
      // look: the game's own band in a song (1), its alternate band (2: GH Van Halen's retro looks, GH Metallica's
      // classic ones) or its zombie band, which the game's auto-assignment chooses among (ghwor_band_look_<game>).
      fields.insert(fields.end(), {{"game", game.id},
                                   {"group", LowerAscii(look.who)},
                                   {"group_name", look.name},
                                   {"variant", variant},
                                   {"look", look.look ? std::to_string(look.look) : "zombie"}});
      pack.Define(fields);
      ++result.characters;
    } catch (const std::runtime_error& e) {
      result.skipped.push_back(std::string(look.mesh) + ": " + e.what());
    }
  }
  for (const ConvertedKit& k : kit_used ? kits : std::vector<ConvertedKit>()) {
    pack.archive().Add(std::string(k.model->mesh) + ".skin", k.skin);
    pack.archive().Add(std::string(k.model->mesh) + ".tex", k.tex);
    pack.Define({{"array", "CAS_Drums"}, {"id", k.model->id}, {"mesh", k.model->mesh}, {"game", game.id},
                 {"hidden", "1"}},
                "instrument");
  }
  for (const auto& [path, data] : instruments.files) pack.archive().Add(path, data);
  for (const auto& fields : instruments.parts) pack.Define(fields, "instrument");
  for (const auto& fields : instruments.presets) pack.Define(fields, "instrument_preset");
  // The songs with a band: what the game's auto-assignment gives each part (the members only when imported here).
  for (const WtSong& song : what.characters ? game.songs : std::span<const WtSong>()) {
    char key[16];
    std::vector<std::pair<std::string, std::string>> fields = {{"source_song", song.song}};
    if (*song.wor_song) fields.emplace_back("song", song.wor_song);
    if (song.title && song.artist) {
      std::snprintf(key, sizeof key, "%08x", song.title);
      fields.emplace_back("title_key", key);
      std::snprintf(key, sizeof key, "%08x", song.artist);
      fields.emplace_back("artist_key", key);
    }
    fields.emplace_back("band", song.band);
    for (const auto& [position, id] : {std::pair{"guitarist", song.guitarist}, std::pair{"bassist", song.bassist},
                                       std::pair{"drummer", song.drummer}, std::pair{"vocalist", song.vocalist}}) {
      fields.emplace_back(position, id);
    }
    if (*song.vocalist_part) fields.emplace_back("vocalist_part", song.vocalist_part);
    if (song.guest) fields.emplace_back("guest", "1");
    if (song.singer_plays) fields.emplace_back("vocalist_guitar", "1");
    if (song.singer_plays == 2) fields.emplace_back("vocalist_bass", "1");
    for (const auto& [key, value] : {std::pair{"guitarist_instrument", song.guitarist_instrument},
                                     std::pair{"bassist_instrument", song.bassist_instrument},
                                     std::pair{"vocalist_instrument", song.vocalist_instrument}}) {
      if (*value && what.instruments) fields.emplace_back(key, value);
    }
    pack.Define(fields, "song");
  }
  if (prop_made) {
    const WtProp& prop = *game.prop;
    pack.Define({{"song", prop.song},
                 {"part", prop.part},
                 {"prop", prop.id},
                 {"bone", prop.bone_name},
                 {"hand", prop.hand},
                 {"distance", prop.distance},
                 {"game", game.id}},
                "song_prop");
  }
  if (progress) progress(done, total);
  result.bytes = pack.Finish();
  if (what.characters && result.characters == 0) {
    throw Failure(std::string("no ") + game.title + " character could be converted");
  }
  if (!what.characters && instruments.presets.empty()) {
    throw Failure(std::string("no ") + game.title + " instrument could be converted");
  }
  return result;
}

// --- GH5's and Band Hero's casts (build_gh5_cast.py) ------

// A look to import: its CAS_Full_Body entry, its skin's and texture's path in cas_pieces, its guitar skeleton (the
// drummer one is GH_Drummer_<the rest>), the character, its name and the look's name as keys of the game's texts (the
// GHRockers profile's fullname or a celebrity's look's; frontend_desc, 0 for a celebrity's: Outfit N), WoR's preset of
// the same character when there is one. The looks: every CAS_Full_Body mesh WoR does not have, or has as another model
// (its twin lacks some of the look's material names: an outfit WoR replaced), one per mesh. Names and numbers of the
// game's own scripts (build_gh5_cast.py made these); the models and the texts come from the player's copy.
// GH5's and Band Hero's guest artists' songs (Gustavo: the guest only, No Doubt whole):
// WoR's name of the song, its title and artist keys (WoR's gh5_0 / gh5_1_songlist_props, whose band field names the
// guest band the game never uses), our looks in the song's positions (its game's band; "" the player's), and whether
// the singer plays a guitar (the band's vocalist_has_guitar). Written as [song] blocks with guest=1.
struct GuestSong {
  const char* song;
  uint32_t title, artist;
  const char* band;
  const char* guitarist;
  const char* bassist;
  const char* drummer;
  const char* vocalist;
  bool vocalist_guitar;
};
constexpr GuestSong kGh5GuestSongs[] = {
    {"dlc535", 0xA035983B, 0x5A827F81, "Band_KurtCobain", "", "", "", "GH5_KurtCobain_Lefty", true},
    {"dlc546", 0xAAF106D1, 0xF2712353, "Band_Santana", "", "", "", "GH5_Santana_1", true},
    {"dlc548", 0x987F198D, 0x134D4360, "Band_ShirleyManson", "", "", "", "GH5_ShirleyManson", false},
    {"dlc550", 0x14B53D96, 0xB1AA12ED, "Band_MattBellamy", "", "", "", "GH5_M_Bellamy", true},
    {"dlc551", 0x740A8D19, 0x3A825A9B, "Band_JohnnyCash", "", "", "", "GH5_JohnnyCash_1", true},
    {"dlc560", 0x9C0AD8A3, 0x5A827F81, "Band_KurtCobain", "", "", "", "GH5_KurtCobain_Lefty", true},
    // The guests' songs of other games, by WoR's name only (Gustavo, 2026-12-16):
    // Kurt Cobain right-handed with his guitar (his left-handed strums are in his two GH5 song paks only): World Tour's
    // About A Girl, Smash Hits' Heart-Shaped Box, World Tour's six Nirvana downloads; Matt Bellamy in World Tour's
    // Assassin without a guitar (its clips hold the microphone; his word).
    {"dlc251", 0, 0, "Band_KurtCobain", "", "", "", "GH5_KurtCobain", true},
    {"dlc414", 0, 0, "Band_KurtCobain", "", "", "", "GH5_KurtCobain", true},
    {"dlc40", 0, 0, "Band_KurtCobain", "", "", "", "GH5_KurtCobain", true},
    {"dlc41", 0, 0, "Band_KurtCobain", "", "", "", "GH5_KurtCobain", true},
    {"dlc42", 0, 0, "Band_KurtCobain", "", "", "", "GH5_KurtCobain", true},
    {"dlc126", 0, 0, "Band_KurtCobain", "", "", "", "GH5_KurtCobain", true},
    {"dlc127", 0, 0, "Band_KurtCobain", "", "", "", "GH5_KurtCobain", true},
    {"dlc128", 0, 0, "Band_KurtCobain", "", "", "", "GH5_KurtCobain", true},
    {"dlc256", 0, 0, "Band_MattBellamy", "", "", "", "GH5_M_Bellamy", false},
};
constexpr GuestSong kBhGuestSongs[] = {
    {"dlc613", 0x458E0014, 0x83DBB173, "Band_NoDoubt_DontSpeak", "BH_TomDumont", "BH_TonyKanal", "BH_AdrianYoung",
     "BH_GwenStefani", false},
    {"dlc628", 0x607F3639, 0x83DBB173, "Band_NoDoubt_JustAGirl", "BH_TomDumont", "BH_TonyKanal", "BH_AdrianYoung",
     "BH_GwenStefani2", false},
    {"dlc637", 0x46BC20F3, 0x3A7CBE0E, "Band_TaylorSwift", "", "", "", "BH_TaylorSwift", false},
    {"dlc644", 0x5F376698, 0x3A7CBE0E, "Band_TaylorSwift2", "", "", "", "BH_TaylorSwift2", false},
    {"dlc650", 0x51A437E9, 0xB71B701F, "Band_AdamLevine", "", "", "", "BH_AdamLevine", false},
    {"dlc667", 0xECEEA413, 0x3A7CBE0E, "Band_TaylorSwift3", "", "", "", "BH_TaylorSwift", true},
    // The guests' songs of other games, by WoR's name only: No Doubt whole in
    // World Tour's Spiderwebs, GH5's Ex-Girlfriend and the download New; Adam Levine in Harder To Breathe and This Love,
    // Taylor Swift in Our Song (downloads), the singers without an instrument (their clips hold the microphone).
    {"dlc318", 0, 0, "Band_NoDoubt_DontSpeak", "BH_TomDumont", "BH_TonyKanal", "BH_AdrianYoung", "BH_GwenStefani", false},
    {"dlc521", 0, 0, "Band_NoDoubt_DontSpeak", "BH_TomDumont", "BH_TonyKanal", "BH_AdrianYoung", "BH_GwenStefani", false},
    {"dlc1036", 0, 0, "Band_NoDoubt_DontSpeak", "BH_TomDumont", "BH_TonyKanal", "BH_AdrianYoung", "BH_GwenStefani", false},
    {"dlc1037", 0, 0, "Band_AdamLevine", "", "", "", "BH_AdamLevine", false},
    {"dlc1218", 0, 0, "Band_AdamLevine", "", "", "", "BH_AdamLevine", false},
    {"dlc1038", 0, 0, "Band_TaylorSwift", "", "", "", "BH_TaylorSwift", false},
};

struct Gh5Look {
  const char* desc_id;
  const char* mesh;
  const char* skeleton;
  const char* who;
  uint32_t name;
  uint32_t look;
  const char* twin;
  bool female;
};
// Every full body of the game but its four that are not a rocker's outfit (FrankenRocker, Fool's Gold, the Skeleton, the
// female BoneMan). WoR kept 20 of these outfits, as models and textures of its own (Lars 3 and 4, Casey 3 and 4, Clive 2
// to 4, ...): GH5's are here too, as they looked there. Band Hero's table still leaves out what WoR has.
constexpr Gh5Look kGh5Looks[] = {
    {"Lars_1", "models/GH_Rockers/Lars/Lars_1", "GH_Rocker_Lars_1", "Lars", 0x9DD7644F, 0x512158C5, "GH_Rocker_Lars", false},
    {"Lars_2", "models/GH_Rockers/Lars/Lars_2", "GH_Rocker_Lars_2", "Lars", 0x9DD7644F, 0xD11011C3, "GH_Rocker_Lars", false},
    {"Lars_3", "models/GH_Rockers/Lars/Lars_3", "GH_Rocker_Lars_3", "Lars", 0x9DD7644F, 0xA395CB5D, "GH_Rocker_Lars", false},
    {"Lars_4", "models/GH_Rockers/Lars/Lars_4", "GH_Rocker_Lars_4", "Lars", 0x9DD7644F, 0x5BAD509A, "GH_Rocker_Lars", false},
    {"Casey_1", "models/GH_Rockers/Casey/Casey_1", "GH_Rocker_Casey_1", "Casey", 0xD88AEFC7, 0xFD0F76A3, "GH_Rocker_Casey", true},
    {"Casey_2", "models/GH_Rockers/Casey/Casey_2", "GH_Rocker_Casey_2", "Casey", 0xD88AEFC7, 0x8E5527AB, "GH_Rocker_Casey", true},
    {"Casey_3", "models/GH_Rockers/Casey/Casey_3", "GH_Rocker_Casey_3", "Casey", 0xD88AEFC7, 0xAB075347, "GH_Rocker_Casey", true},
    {"Casey_4", "models/GH_Rockers/Casey/Casey_4", "GH_Rocker_Casey_4", "Casey", 0xD88AEFC7, 0xB8A5A0CF, "GH_Rocker_Casey", true},
    {"Clive_1", "models/GH_Rockers/Clive/Clive_1", "GH_Rocker_Clive_1", "Clive", 0xCCB97235, 0x64D85C64, nullptr, false},
    {"Clive_2", "models/GH_Rockers/Clive/Clive_2", "GH_Rocker_Clive_2", "Clive", 0xCCB97235, 0x64CDA132, nullptr, false},
    {"Clive_3", "models/GH_Rockers/Clive/Clive_3", "GH_Rocker_Clive_3", "Clive", 0xCCB97235, 0xB2484B2B, nullptr, false},
    {"Clive_4", "models/GH_Rockers/Clive/Clive_4", "GH_Rocker_Clive_4", "Clive", 0xCCB97235, 0x5B7551C8, nullptr, false},
    {"Pandora_1", "models/GH_Rockers/Pandora/Pandora_1", "GH_Rocker_Pandora_1", "Pandora", 0xD26EBEF4, 0x90BDF944, "GH_Rocker_Pandora", true},
    {"Pandora_2", "models/GH_Rockers/Pandora/Pandora_2", "GH_Rocker_Pandora_2", "Pandora", 0xD26EBEF4, 0x6C3C0092, "GH_Rocker_Pandora", true},
    {"Pandora_3", "models/GH_Rockers/Pandora/Pandora_3", "GH_Rocker_Pandora_3", "Pandora", 0xD26EBEF4, 0x1E4B5EEE, "GH_Rocker_Pandora", true},
    {"Pandora_4", "models/GH_Rockers/Pandora/Pandora_4", "GH_Rocker_Pandora_4", "Pandora", 0xD26EBEF4, 0x65D372D7, "GH_Rocker_Pandora", true},
    {"Eddie_1", "models/GH_Rockers/Eddie/Eddie_1", "GH_Rocker_Eddie_1", "Eddie", 0x91C2E6B5, 0x24D4343D, nullptr, false},
    {"Eddie_2", "models/GH_Rockers/Eddie/Eddie_2", "GH_Rocker_Eddie_2", "Eddie", 0x91C2E6B5, 0x9EC204EE, nullptr, false},
    {"Eddie_3", "models/GH_Rockers/Eddie/Eddie_3", "GH_Rocker_Eddie_3", "Eddie", 0x91C2E6B5, 0xAF16C5E3, nullptr, false},
    {"Eddie_4", "models/GH_Rockers/Eddie/Eddie_4", "GH_Rocker_Eddie_4", "Eddie", 0x91C2E6B5, 0xF312CB64, nullptr, false},
    {"Axel_1", "models/GH_Rockers/Axel/Axel_1", "GH_Rocker_Axel_1", "Axel", 0x0539AF5A, 0xE9E3C0EC, "GH_Rocker_Axel", false},
    {"Axel_2", "models/GH_Rockers/Axel/Axel_2", "GH_Rocker_Axel_2", "Axel", 0x0539AF5A, 0xB4310579, "GH_Rocker_Axel", false},
    {"Axel_3", "models/GH_Rockers/Axel/Axel_3", "GH_Rocker_Axel_3", "Axel", 0x0539AF5A, 0xC49CCDA8, "GH_Rocker_Axel", false},
    {"Axel_4", "models/GH_Rockers/Axel/Axel_4", "GH_Rocker_Axel_4", "Axel", 0x0539AF5A, 0xB6AF61B2, "GH_Rocker_Axel", false},
    {"Judy_3", "models/GH_Rockers/Judy/Judy_3", "GH_Rocker_Judy_3", "Judy", 0xA9028C21, 0xABC3319A, "GH_Rocker_Judy", true},
    {"Judy_1", "models/GH_Rockers/Judy/Judy_1", "GH_Rocker_Judy_1", "Judy", 0xA9028C21, 0xC59FB258, "GH_Rocker_Judy", true},
    {"Judy_2", "models/GH_Rockers/Judy/Judy_2", "GH_Rocker_Judy_2", "Judy", 0xA9028C21, 0x662A5870, "GH_Rocker_Judy", true},
    {"Judy_4", "models/GH_Rockers/Judy/Judy_4", "GH_Rocker_Judy_4", "Judy", 0xA9028C21, 0x53281066, "GH_Rocker_Judy", true},
    {"Izzy_1", "models/GH_Rockers/Izzy/Izzy_1", "GH_Rocker_Izzy_1", "Izzy", 0x3BA5CBC5, 0x80C3CFB0, nullptr, false},
    {"Izzy_2", "models/GH_Rockers/Izzy/Izzy_2", "GH_Rocker_Izzy_2", "Izzy", 0x3BA5CBC5, 0x4528A892, nullptr, false},
    {"Izzy_3", "models/GH_Rockers/Izzy/Izzy_3", "GH_Rocker_Izzy_3", "Izzy", 0x3BA5CBC5, 0x1B097AA6, nullptr, false},
    {"Izzy_4", "models/GH_Rockers/Izzy/Izzy_4", "GH_Rocker_Izzy_4", "Izzy", 0x3BA5CBC5, 0x4A95DC5C, nullptr, false},
    {"Johnny_1", "models/GH_Rockers/Johnny/Johnny_1", "GH_Rocker_Johnny_1", "Johnny", 0x525FE42C, 0x5C59E748, "GH_Rocker_Johnny", false},
    {"Johnny_2", "models/GH_Rockers/Johnny/Johnny_2", "GH_Rocker_Johnny_2", "Johnny", 0x525FE42C, 0xE0314959, "GH_Rocker_Johnny", false},
    {"Johnny_3", "models/GH_Rockers/Johnny/Johnny_3", "GH_Rocker_Johnny_3", "Johnny", 0x525FE42C, 0xD985DE8E, "GH_Rocker_Johnny", false},
    {"Johnny_4", "models/GH_Rockers/Johnny/Johnny_4", "GH_Rocker_Johnny_4", "Johnny", 0x525FE42C, 0xB72F9DD8, "GH_Rocker_Johnny", false},
    {"JohnnyCash_1", "models/GH_Rockers/JohnnyCash/JohnnyCash_1", "GH_Rocker_JohnnyCash_1", "JohnnyCash", 0x3A825A9B, 0, nullptr, false},
    {"Santana_1", "models/GH_Rockers/Santana/Santana_1", "GH_Rocker_Santana_1", "Santana", 0xDBED6658, 0, nullptr, false},
    {"Matt_Bellamy", "models/GH_Rockers/MattBellamy/M_Bellamy", "GH_Rocker_M_Bellamy_1", "M_Bellamy", 0x0CCBF66E, 0, nullptr, false},
    {"KurtCobain", "models/GH_Rockers/KurtCobain/KurtCobain", "GH_Rocker_Kurt_1", "KurtCobain", 0xF3647AE9, 0, nullptr, false},
    {"ShirleyManson", "models/GH_Rockers/ShirleyManson/ShirleyManson", "GH_Rocker_ShirleyManson_1", "ShirleyManson", 0x99902597, 0, nullptr, true},
};
constexpr Gh5Look kBhLooks[] = {
    {"Quinton_1", "models/GH_Rockers/Quinton/Quinton_1", "GH_Rocker_Quinton_1", "Quinton", 0x960585A9, 0x3ADAC740, nullptr, false},
    {"Quinton_2", "models/GH_Rockers/Quinton/Quinton_2", "GH_Rocker_Quinton_2", "Quinton", 0x960585A9, 0xBE4E5FBC, nullptr, false},
    {"Quinton_3", "models/GH_Rockers/Quinton/Quinton_3", "GH_Rocker_Quinton_3", "Quinton", 0x960585A9, 0x4E531538, nullptr, false},
    {"Quinton_4", "models/GH_Rockers/Quinton/Quinton_4", "GH_Rocker_Quinton_4", "Quinton", 0x960585A9, 0x72AC64C4, nullptr, false},
    {"Casey_1", "models/GH_Rockers/Casey/Casey_5", "GH_Rocker_Casey_5", "Casey", 0xD88AEFC7, 0xE9EBE643, "GH_Rocker_Casey", true},
    {"Casey_3", "models/GH_Rockers/Casey/Casey_1", "GH_Rocker_Casey_1", "Casey", 0xD88AEFC7, 0xFD0F76A3, "GH_Rocker_Casey", true},
    {"Midori_1", "models/GH_Rockers/Midori/Midori_4", "GH_Rocker_Midori_4", "Midori", 0x4C47FB49, 0x148FB64A, nullptr, true},
    {"Midori_2", "models/GH_Rockers/Midori/Midori_3", "GH_Rocker_Midori_3", "Midori", 0x4C47FB49, 0x9C3FAB7A, nullptr, true},
    {"Midori_3", "models/GH_Rockers/Midori/Midori_2", "GH_Rocker_Midori_2", "Midori", 0x4C47FB49, 0xC21BD72E, nullptr, true},
    {"Midori_4", "models/GH_Rockers/Midori/Midori_1", "GH_Rocker_Midori_1", "Midori", 0x4C47FB49, 0x7CA653E4, nullptr, true},
    {"Clive_1", "models/GH_Rockers/Clive/Clive_5", "GH_Rocker_Clive_5", "Clive", 0xCCB97235, 0xE0CB62AD, nullptr, false},
    {"Clive_2", "models/GH_Rockers/Clive/Clive_1", "GH_Rocker_Clive_1", "Clive", 0xCCB97235, 0x64D85C64, nullptr, false},
    {"Pandora_1", "models/GH_Rockers/Pandora/Pandora_5", "GH_Rocker_Pandora_5", "Pandora", 0xD26EBEF4, 0x4B0B1164, "GH_Rocker_Pandora", true},
    {"Pandora_2", "models/GH_Rockers/Pandora/Pandora_1", "GH_Rocker_Pandora_1", "Pandora", 0xD26EBEF4, 0x90BDF944, "GH_Rocker_Pandora", true},
    {"Eddie_1", "models/GH_Rockers/Eddie/Eddie_5", "GH_Rocker_Eddie_5", "Eddie", 0x91C2E6B5, 0xB860F923, nullptr, false},
    {"Eddie_2", "models/GH_Rockers/Eddie/Eddie_1", "GH_Rocker_Eddie_1", "Eddie", 0x91C2E6B5, 0x24D4343D, nullptr, false},
    {"Axel_1", "models/GH_Rockers/Axel/Axel_5", "GH_Rocker_Axel_5", "Axel", 0x0539AF5A, 0x3C89212A, "GH_Rocker_Axel", false},
    {"Axel_2", "models/GH_Rockers/Axel/Axel_1", "GH_Rocker_Axel_1", "Axel", 0x0539AF5A, 0xE9E3C0EC, "GH_Rocker_Axel", false},
    {"Axel_3", "models/GH_Rockers/Axel/Axel_2", "GH_Rocker_Axel_2", "Axel", 0x0539AF5A, 0xB4310579, "GH_Rocker_Axel", false},
    {"Judy_1", "models/GH_Rockers/Judy/Judy_5", "GH_Rocker_Judy_5", "Judy", 0xA9028C21, 0x2D8B9794, "GH_Rocker_Judy", true},
    {"Judy_2", "models/GH_Rockers/Judy/Judy_3", "GH_Rocker_Judy_3", "Judy", 0xA9028C21, 0xC2D2C3C2, "GH_Rocker_Judy", true},
    {"Judy_3", "models/GH_Rockers/Judy/Judy_1", "GH_Rocker_Judy_1", "Judy", 0xA9028C21, 0xC59FB258, "GH_Rocker_Judy", true},
    {"Judy_4", "models/GH_Rockers/Judy/Judy_2", "GH_Rocker_Judy_2", "Judy", 0xA9028C21, 0x662A5870, "GH_Rocker_Judy", true},
    {"Izzy_1", "models/GH_Rockers/Izzy/Izzy_5", "GH_Rocker_Izzy_5", "Izzy", 0x3BA5CBC5, 0xAE759192, nullptr, false},
    {"Izzy_2", "models/GH_Rockers/Izzy/Izzy_1", "GH_Rocker_Izzy_1", "Izzy", 0x3BA5CBC5, 0x80C3CFB0, nullptr, false},
    {"Johnny_1", "models/GH_Rockers/Johnny/Johnny_5", "GH_Rocker_Johnny_5", "Johnny", 0x525FE42C, 0x2283435E, "GH_Rocker_Johnny", false},
    {"Johnny_2", "models/GH_Rockers/Johnny/Johnny_1", "GH_Rocker_Johnny_1", "Johnny", 0x525FE42C, 0xE0314959, "GH_Rocker_Johnny", false},
    {"AdamLevine", "models/GH_Rockers/AdamLevine/AdamLevine", "GH_Rocker_AdamLevine_1", "AdamLevine", 0x1198E746, 0, nullptr, false},
    {"TaylorSwift", "models/GH_Rockers/TaylorSwift/TaylorSwift", "GH_Rocker_TaylorSwift_1", "TaylorSwift", 0x3A7CBE0E, 0, nullptr, true},
    {"TaylorSwift2", "models/GH_Rockers/TaylorSwift/TaylorSwift2", "GH_Rocker_TaylorSwift_1", "TaylorSwift", 0x3A7CBE0E, 0, nullptr, true},
    {"GwenStefani", "models/GH_Rockers/GwenStefani/GwenStefani", "GH_Rocker_GwenStefani", "GwenStefani", 0x3CDEE9DE, 0, nullptr, true},
    {"GwenStefani2", "models/GH_Rockers/GwenStefani/GwenStefani2", "GH_Rocker_GwenStefani", "GwenStefani", 0x3CDEE9DE, 0, nullptr, true},
    {"TomDumont", "models/GH_Rockers/TomDumont/TomDumont", "GH_Rocker_TomDumont_1", "TomDumont", 0xE7C54951, 0, nullptr, false},
    {"TonyKanal", "models/GH_Rockers/TonyKanal/TonyKanal", "GH_Rocker_TonyKanal_1", "TonyKanal", 0x5CB56267, 0, nullptr, false},
    {"AdrianYoung", "models/GH_Rockers/AdrianYoung/AdrianYoung", "GH_Rocker_AdrianYoung_1", "AdrianYoung", 0x34C37D34, 0, nullptr, false},
    {"Vbot", "models/GH_Rockers/VBot/VBot", "GH_Rocker_Casey_5", "VBot", 0x24F300AB, 0, nullptr, true},
    {"Silhouette_Gold", "models/gh_rockers/silhouette_gold", "GH_Rocker_Male", "Silhouette_Gold", 0xA6B94703, 0, nullptr, false},
};
// What a look's CAS_Full_Body entry in its own game says that WoR's like body may say otherwise (GH5's and Band
// Hero's scripts\create_a_rocker\car_rocker_full_body.qb): large hands (Axel, Lars) and the heels' difference
// animation (diff_anim, GH_Rocker_<diff_anim>: WoR has every one, the highest as plat where these games say highplat).
// Written for every look, so the like's own never stays (Pandora's heels on Band Hero's Luna Bleue, none on Shirley
// Manson's). Not GH5's left-handed Kurt (KurtCobainLefty, lefty = 1): WoR plays a left-handed guitarist with strums it
// does not have (GH_Male_GL_*), and the character was not drawn (2026-12-02).
struct Gh5BodyFields {
  bool large_hands = false;
  const char* diff_anim = nullptr;
};
Gh5BodyFields BodyFields(bool bh, std::string_view desc) {
  struct Row {
    const char* desc;
    Gh5BodyFields fields;
  };
  static constexpr Row kGh5[] = {
      {"Lars_1", {true, nullptr}},  {"Lars_2", {true, nullptr}},
      {"Lars_3", {true, nullptr}},  {"Lars_4", {true, nullptr}},
      {"Casey_1", {false, "female_heels_high_d"}}, {"Casey_2", {false, "female_heels_plat_d"}},
      {"Pandora_1", {false, "female_heels_high_d"}}, {"Pandora_2", {false, "female_heels_high_d"}},
      {"Pandora_3", {false, "female_heels_plat_d"}}, {"Pandora_4", {false, "female_heels_plat_d"}},
      {"Axel_1", {true, nullptr}},  {"Axel_2", {true, nullptr}},
      {"Axel_3", {true, nullptr}},  {"Axel_4", {true, nullptr}},
      {"ShirleyManson", {false, "female_heels_high_d"}},
  };
  static constexpr Row kBh[] = {
      {"Casey_1", {false, "female_heels_high_d"}},  {"Casey_3", {false, "female_heels_high_d"}},
      {"Midori_1", {false, "female_heels_high_d"}}, {"Midori_3", {false, "female_heels_high_d"}},
      {"Pandora_1", {false, "female_heels_med_d"}}, {"Pandora_2", {false, "female_heels_high_d"}},
      {"Axel_1", {true, nullptr}},                  {"Axel_2", {true, nullptr}},
      {"Axel_3", {true, nullptr}},                  {"TaylorSwift", {false, "female_heels_med_d"}},
      {"TaylorSwift2", {false, "female_heels_med_d"}}, {"TonyKanal", {false, "female_heels_med_d"}},
      {"Vbot", {false, "female_heels_high_d"}},
  };
  for (const Row& r : bh ? std::span<const Row>(kBh) : std::span<const Row>(kGh5)) {
    if (desc == r.desc) return r.fields;
  }
  return {};
}

constexpr const char* kGh5Pieces = "DATA/pak/archive/cas_pieces";
constexpr const char* kGh5Global = "DATA/pak/archive/cas_globalarchive";
constexpr const char* kGh5RockerSkeletons = "DATA/compressed/PAK/global_rag_skel_boot.pak.xen";
constexpr const char* kGh5DrummerSkeletons = "DATA/compressed/ZONES/global.pak.xen";
// A look each game has and WoR does not: whether a folder or a disc image is that game.
constexpr const char* kGh5Witness = "models\\GH_Rockers\\KurtCobain\\KurtCobain.skin";
constexpr const char* kBhWitness = "models\\GH_Rockers\\TaylorSwift\\TaylorSwift.skin";

// A pak\archive\<name> archive of the source game (WoR's format: an index of 32-byte entries keyed by the file's full
// path, its .pab of CHNK chunks): each file read from its place, inflated.
class SourceArchive {
 public:
  SourceArchive(const SourceFiles& files, const std::string& stem) : files_(files), data_(stem + ".pab.xen") {
    if (auto index = files.Read(stem + ".pak.xen")) index_ = std::move(*index);
  }
  bool Has(uint32_t key) const { return Find(key) != SIZE_MAX; }
  // A file by its path's key, with its kind (the index's first word), as 90_cloth/arch.read reads it: a CHNK file
  // inflated to its size, another as it is.
  std::optional<std::vector<uint8_t>> ReadKey(uint32_t key, uint32_t* kind) const {
    const size_t i = Find(key);
    if (i == SIZE_MAX) return std::nullopt;
    auto raw = files_.ReadRange(data_, BE32(i + 4), BE32(i + 8));
    if (!raw) return std::nullopt;
    if (kind) *kind = BE32(i);
    if (raw->size() < 4 || std::memcmp(raw->data(), "CHNK", 4) != 0) return raw;
    std::vector<uint8_t> out = gh::Inflate(*raw);
    if (out.size() > BE32(i + 12)) out.resize(BE32(i + 12));
    return out;
  }
  std::optional<std::vector<uint8_t>> Read(std::string_view path) const {
    const size_t i = Find(gh::Key(path));
    if (i == SIZE_MAX) return std::nullopt;
    auto raw = files_.ReadRange(data_, BE32(i + 4), BE32(i + 8));
    if (!raw) return std::nullopt;
    std::vector<uint8_t> out = gh::Inflate(*raw);
    if (out.size() > BE32(i + 12)) out.resize(BE32(i + 12));
    return out;
  }

 private:
  uint32_t BE32(size_t at) const {
    return uint32_t(index_[at]) << 24 | uint32_t(index_[at + 1]) << 16 | uint32_t(index_[at + 2]) << 8 | index_[at + 3];
  }
  size_t Find(uint32_t key) const {
    for (size_t i = 0; i + 32 <= index_.size(); i += 32) {
      if (BE32(i) == 0) break;
      if (BE32(i + 16) == key) return i;
    }
    return SIZE_MAX;
  }
  const SourceFiles& files_;
  std::string data_;
  std::vector<uint8_t> index_;
};

// The game's texts in the launcher's language (DATA/compressed/PAK/qs.pak.xen, or qs_f / _g / _i / _s): lines
// `xxxxxxxx "\Ltext"` in UTF-16LE, read as the prototype reads them (the whole inflated pak), as UTF-8.
std::unordered_map<uint32_t, std::string> GameTexts(const SourceFiles& files, uint32_t language) {
  const char* suffix = language == 3 ? "_g" : language == 4 ? "_f" : language == 5 ? "_s" : language == 6 ? "_i" : "";
  auto raw = files.Read(std::string("DATA/compressed/PAK/qs") + suffix + ".pak.xen");
  if (!raw) raw = files.Read("DATA/compressed/PAK/qs.pak.xen");
  std::unordered_map<uint32_t, std::string> out;
  if (!raw) return out;
  const std::vector<uint8_t> pak = gh::Inflate(*raw);
  std::u16string t(pak.size() / 2, u'\0');
  for (size_t i = 0; i < t.size(); ++i) t[i] = char16_t(pak[2 * i] | pak[2 * i + 1] << 8);
  auto hex = [](char16_t c) { return (c >= u'0' && c <= u'9') || (c >= u'a' && c <= u'f'); };
  // Lines `key "text"`: a text starting with \L is a name the game does not translate (the characters' and venues'),
  // the others are translated (World Tour-era highways' "Rockets", "Speakers": Mods > Import's highways).
  for (size_t at = t.find(u" \""); at != std::u16string::npos; at = t.find(u" \"", at + 1)) {
    if (at < 8 || (at > 8 && t[at - 9] != u'\n' && t[at - 9] != u'\r' && t[at - 9] != 0xFEFF && t[at - 9] != 0)) {
      continue;
    }
    uint32_t key = 0;
    bool ok = true;
    for (size_t k = at - 8; k < at; ++k) {
      if (!hex(t[k])) ok = false;
      key = key << 4 | uint32_t(t[k] <= u'9' ? t[k] - u'0' : t[k] - u'a' + 10);
    }
    if (!ok) continue;
    const size_t start = at + 2 + (t.compare(at + 2, 2, u"\\L") == 0 ? 2 : 0);
    const size_t end = t.find(u'"', start);
    if (end == std::u16string::npos) continue;
    std::string text;
    for (size_t k = start; k < end; ++k) {
      uint32_t c = t[k];
      if (c >= 0xD800 && c < 0xDC00 && k + 1 < end && t[k + 1] >= 0xDC00 && t[k + 1] < 0xE000) {
        c = 0x10000 + ((c - 0xD800) << 10) + (t[k + 1] - 0xDC00);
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
    out.emplace(key, text);
  }
  return out;
}

// The drum sticks' offsets of a drummer skeleton by the game's rule: its bones minus GH_Drummer_Male's, z negated.
void StickOffsets(const WorRefs& refs, std::span<const uint8_t> drummer, std::array<double, 3>& left,
                  std::array<double, 3>& right) {
  const auto ours = gh::BindPositions(gh::ReadSkeleton(drummer));
  for (int k = 0; k < 3; ++k) {
    const double flip = k == 2 ? -1.0 : 1.0;
    left[k] = (ours.at(kStickLeft)[k] - refs.male.at(kStickLeft)[k]) * flip;
    right[k] = (ours.at(kStickRight)[k] - refs.male.at(kStickRight)[k]) * flip;
  }
}

// --- GH5's and Band Hero's guests' guitars and basses (build_gh5_instruments.py, step by step)
// -------------------------------------

// A guest's own instrument (Gustavo, 2026-12-08: only the guests' guitars and basses): our look ("" for a preset only
// a song plays), the guest's profile in the game's Preset_Musician_Profiles_Locked, guitar or bass, the preset's id
// and its name.
struct Gh5Guest {
  const char* look;
  const char* profile;
  const char* instrument;
  const char* preset;
  const char* name;
};
constexpr Gh5Guest kGh5Guests[] = {
    {"GH5_JohnnyCash_1", "GH_Rocker_JohnnyCash", "guitar", "GH5_JohnnyCash_Acoustic", "Johnny Cash's acoustic"},
    {"GH5_Santana_1", "GH_Rocker_Santana", "guitar", "GH5_Santana_PRS", "Carlos Santana's PRS"},
    {"GH5_M_Bellamy", "GH_Rocker_MattBellamy", "guitar", "GH5_MattBellamy_Manson", "Matt Bellamy's Manson"},
    {"GH5_KurtCobain", "GH_Rocker_KurtCobain", "guitar", "GH5_KurtCobain_Guitar", "Kurt Cobain's guitar"},
    {"GH5_ShirleyManson", "GH_Rocker_ShirleyManson", "guitar", "GH5_ShirleyManson_PRS", "Shirley Manson's PRS"},
};
constexpr Gh5Guest kBhGuests[] = {
    {"BH_TomDumont", "GH_Rocker_TomDumont", "guitar", "BH_TomDumont_Schecter", "Tom Dumont's Schecter"},
    {"", "GH_Rocker_TomDumont2", "guitar", "BH_TomDumont_Schecter2", "Tom Dumont's Schecter 2"},
    {"BH_TonyKanal", "GH_Rocker_TonyKanal", "bass", "BH_TonyKanal_Bass", "Tony Kanal's bass"},
    {"", "GH_Rocker_TonyKanal2", "bass", "BH_TonyKanal_Bass2", "Tony Kanal's bass 2"},
    {"BH_TaylorSwift", "GH_Rocker_TaylorSwift", "guitar", "BH_TaylorSwift_Taylor", "Taylor Swift's Taylor"},
    {"BH_TaylorSwift2", "GH_Rocker_TaylorSwift2", "guitar", "BH_TaylorSwift_Taylor2", "Taylor Swift's Taylor 2"},
    {"", "GH_Rocker_TaylorSwift3", "guitar", "BH_TaylorSwift_Taylor3", "Taylor Swift's Taylor 3"},
    {"BH_AdamLevine", "GH_Rocker_AdamLevine", "guitar", "BH_AdamLevine_PRS", "Adam Levine's PRS"},
};
// The guest songs whose band plays another preset than the look's own (Band_NoDoubt_DontSpeak's TomDumont2 and
// TonyKanal2; Band_NoDoubt_JustAGirl's TomDumont_CareerOnly, TomDumont2's parts; Band_TaylorSwift3's vocalist with her
// guitar). A singer who plays a guitar (vocalist_guitar) otherwise plays her look's own.
struct Gh5SongPreset {
  const char* song;
  const char* position;
  const char* preset;
};
constexpr Gh5SongPreset kBhSongPresets[] = {{"dlc613", "guitarist", "BH_TomDumont_Schecter2"},
                                            {"dlc613", "bassist", "BH_TonyKanal_Bass2"},
                                            {"dlc628", "guitarist", "BH_TomDumont_Schecter2"},
                                            {"dlc628", "bassist", "BH_TonyKanal_Bass"},
                                            {"dlc667", "vocalist", "BH_TaylorSwift_Taylor3"}};
// The instrument part arrays, as the definitions name them.
constexpr const char* kCasInstrumentArrays[] = {
    "CAS_Guitar_Body", "CAS_Guitar_Neck", "CAS_Guitar_Head", "CAS_Guitar_Pickguards", "CAS_Guitar_Bridges",
    "CAS_Guitar_Knobs", "CAS_Guitar_Pickups", "CAS_Guitar_Misc", "CAS_Bass_Body", "CAS_Bass_Neck", "CAS_Bass_Head",
    "CAS_Bass_Pickguards", "CAS_Bass_Bridges", "CAS_Bass_Knobs", "CAS_Bass_Pickups", "CAS_Bass_Misc"};

using QbValue = std::shared_ptr<qb::Value>;

// key_append: QBKey(a + b) from QBKey(a) (the keys are the CRC's running state).
uint32_t KeyAppend(uint32_t key, std::string_view more) {
  std::vector<uint8_t> b;
  for (char c : more) {
    c = c == '/' ? '\\' : c;
    b.push_back(uint8_t(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c));
  }
  return qb::Crc(b, key);
}

std::string KeyText(uint32_t k) {
  char t[16];
  std::snprintf(t, sizeof t, "#%08X", k);
  return t;
}

const qb::Comp* CompOf(const qb::Value& s, uint32_t name) {
  for (const qb::Comp& c : s.comps)
    if (c.name == name) return &c;
  return nullptr;
}

// qbtyped.text.
std::string ValueText(uint8_t type, const qb::Value& v) {
  char t[24];
  switch (type) {
    case 0x01:
      return std::to_string(int32_t(v.word));
    case 0x02:
      std::snprintf(t, sizeof t, "f:%08X", v.word);
      return t;
    case 0x03: {
      const std::string s(v.str.begin(), v.str.end());
      if (s.find('"') != std::string::npos || s.find('\n') != std::string::npos) throw Failure("a string with a quote");
      return "\"" + s + "\"";
    }
    case 0x0D:
    case 0x1A:
      return KeyText(v.word);
    case 0x1C:
      std::snprintf(t, sizeof t, "qs:%08X", v.word);
      return t;
    case 0x0A: {
      std::string out = "{";
      for (size_t i = 0; i < v.comps.size(); ++i) {
        const qb::Comp& c = v.comps[i];
        if (i) out += ",";
        out += c.name == 0 ? ValueText(c.type, *c.v) : KeyText(c.name) + "=" + ValueText(c.type, *c.v);
      }
      return out + "}";
    }
    case 0x0C: {
      std::string out = "[";
      for (size_t i = 0; i < v.elems.size(); ++i) out += (i ? "," : "") + ValueText(v.array_type, *v.elems[i]);
      return out + "]";
    }
  }
  std::snprintf(t, sizeof t, "%02X", type);
  throw Failure(std::string("a value of type ") + t + " in a descriptor");
}

// Source.expand: unnamed references to the game's globals (factored structs, node types) inlined, recursively.
QbValue ExpandRefs(const QbValue& v, uint8_t type, const ghqb::QbGlobals& g) {
  if (type == 0x0A) {
    auto out = std::make_shared<qb::Value>(*v);
    out->comps.clear();
    for (const qb::Comp& c : v->comps) {
      if (c.name == 0 && c.type == 0x1A) {
        uint8_t t = 0;
        const QbValue s = g.FirstData(c.v->word, &t);
        if (!s || t != 0x0A) throw Failure("an unnamed reference to a non-struct " + KeyText(c.v->word));
        const QbValue e = ExpandRefs(s, 0x0A, g);
        out->comps.insert(out->comps.end(), e->comps.begin(), e->comps.end());
      } else {
        out->comps.push_back({c.type, c.name, ExpandRefs(c.v, c.type, g)});
      }
    }
    return out;
  }
  if (type == 0x0C) {
    auto out = std::make_shared<qb::Value>(*v);
    for (QbValue& e : out->elems) e = ExpandRefs(e, v->array_type, g);
    return out;
  }
  return v;
}

// renamed: names the map gives another key.
QbValue Renamed(const QbValue& v, uint8_t type, const std::map<uint32_t, uint32_t>& m) {
  if (type == 0x0D) {
    auto it = m.find(v->word);
    if (it == m.end()) return v;
    auto out = std::make_shared<qb::Value>(*v);
    out->word = it->second;
    return out;
  }
  if (type == 0x0A) {
    auto out = std::make_shared<qb::Value>(*v);
    for (qb::Comp& c : out->comps) c.v = Renamed(c.v, c.type, m);
    return out;
  }
  if (type == 0x0C) {
    auto out = std::make_shared<qb::Value>(*v);
    for (QbValue& e : out->elems) e = Renamed(e, v->array_type, m);
    return out;
  }
  return v;
}

std::vector<QbValue> ArrayElems(const qb::Value& s, uint32_t name) {
  const qb::Comp* c = CompOf(s, name);
  return c && c->type == 0x0C ? c->v->elems : std::vector<QbValue>();
}

// placements.
std::vector<QbValue> Placements(const qb::Value& e) {
  const qb::Comp* nm = CompOf(e, gh::Key("node_meshes"));
  return nm && nm->type == 0x0A ? ArrayElems(*nm->v, gh::Key("placements")) : std::vector<QbValue>();
}

// meshes: the model paths' keys a part draws (its mesh, its placements' meshes), sorted.
std::vector<uint32_t> PartMeshes(const qb::Value& e) {
  std::set<uint32_t> out;
  if (const qb::Comp* m = CompOf(e, gh::Key("mesh"))) out.insert(m->v->word);
  for (const QbValue& p : Placements(e)) {
    for (const QbValue& x : ArrayElems(*p, gh::Key("meshes"))) {
      if (const qb::Comp* mm = CompOf(*x, gh::Key("mesh"))) out.insert(mm->v->word);
    }
  }
  return {out.begin(), out.end()};
}

std::vector<uint32_t> PlacementParents(const qb::Value& p) {
  std::vector<uint32_t> out;
  for (const QbValue& x : ArrayElems(p, gh::Key("parents"))) out.push_back(x->word);
  return out;
}

// textures: the keys of the texture names a descriptor or a cap names (base_tex, texture).
void TextureKeys(uint8_t type, const qb::Value& v, std::vector<uint32_t>& out) {
  if (type == 0x0A) {
    for (const qb::Comp& c : v.comps) {
      if ((c.name == gh::Key("base_tex") || c.name == gh::Key("texture")) && (c.type == 0x03 || c.type == 0x0D)) {
        if (c.type == 0x0D) {
          out.push_back(c.v->word);
        } else {
          std::string s(c.v->str.begin(), c.v->str.end());
          std::replace(s.begin(), s.end(), '/', '\\');
          const std::string low = LowerAscii(s);
          if (low.size() > 4 && (low.ends_with(".dds") || low.ends_with(".img"))) s = s.substr(0, s.rfind('.'));
          out.push_back(gh::Key(s));
        }
      } else {
        TextureKeys(c.type, *c.v, out);
      }
    }
  } else if (type == 0x0C) {
    for (const QbValue& e : v.elems) TextureKeys(v.array_type, *e, out);
  }
}
uint32_t TextureKeyOf(const qb::Comp& c) {
  qb::Value s;
  s.comps.push_back({c.type, gh::Key("texture"), c.v});
  std::vector<uint32_t> k;
  TextureKeys(0x0A, s, k);
  if (k.empty()) throw Failure("a cap's texture not understood");
  return k[0];
}

struct Gh5InstrumentPart {
  int array;   // in kCasInstrumentArrays
  uint32_t did;
  QbValue node;
};

class Gh5Instruments {
 public:
  Gh5Instruments(const SourceFiles& files, const std::filesystem::path& wor_archives, bool bh, uint32_t language)
      : bh_(bh), suffix_(bh ? "_BH" : "_GH5"), pieces_(files, kGh5Pieces), global_(files, kGh5Global) {
    auto qb = [](const std::vector<uint8_t>& index, const std::vector<uint8_t>& pab) {
      return ghqb::ReadQbPab(gh::Inflate(index), gh::Inflate(pab));
    };
    const auto index = files.Read("DATA/COMPRESSED/PAK/qb.pak.xen"), pab = files.Read("DATA/COMPRESSED/PAK/qb.pab.xen");
    if (!index || !pab) throw Failure("the game's qb.pak not found");
    src_ = qb(*index, *pab);
    const std::filesystem::path wor_pak = wor_archives.parent_path().parent_path() / "compressed" / "PAK";
    wor_ = qb(ReadWhole(wor_pak / "qb.pak.xen"), ReadWhole(wor_pak / "qb.pab.xen"));
    for (const char* name : {"cas_pieces", "cas_globalarchive"}) {
      const std::vector<uint8_t> idx = ReadWhole(wor_archives / (std::string(name) + ".pak.xen"));
      for (size_t i = 0; i + 32 <= idx.size(); i += 32) {
        if (gh::BE32(idx, i) == 0) break;
        wor_files_.insert(gh::BE32(idx, i + 16));
        if (gh::BE32(idx, i) == gh::Key(".last")) break;
      }
    }
    ById(src_, src_parts_);
    ById(wor_, wor_parts_);
    uint8_t t = 0;
    if (const QbValue v = src_.FirstData(gh::Key("Preset_Musician_Profiles_Locked"), &t); v && t == 0x0C) {
      for (const QbValue& p : v->elems) {
        if (const qb::Comp* n = CompOf(*p, gh::Key("name"))) profiles_[n->v->word] = p;   // the last of a name
      }
    }
    texts_ = GameTexts(files, language);
  }

  // The parts a guest's profile plays on that instrument, in its appearance's order.
  std::vector<Gh5InstrumentPart> Parts(const Gh5Guest& g) const {
    auto it = profiles_.find(gh::Key(g.profile));
    if (it == profiles_.end()) throw Failure(std::string("no profile ") + g.profile);
    const qb::Comp* app = CompOf(*it->second, gh::Key("appearance"));
    if (!app || app->type != 0x0A) throw Failure(std::string("no appearance in ") + g.profile);
    std::vector<Gh5InstrumentPart> out;
    const std::string prefix = std::string("cas_") + g.instrument;
    for (const qb::Comp& c : app->v->comps) {
      int a = -1;
      for (int i = 0; i < int(std::size(kCasInstrumentArrays)); ++i)
        if (gh::Key(kCasInstrumentArrays[i]) == c.name) a = i;
      if (c.type != 0x0A || a < 0 || !LowerAscii(kCasInstrumentArrays[a]).starts_with(prefix)) continue;
      const qb::Comp* d = CompOf(*c.v, gh::Key("desc_id"));
      if (d && d->v->word != gh::Key("none")) out.push_back({a, d->v->word, c.v});
    }
    return out;
  }

  // rename_map: the ids WoR has for another part (other models), ported under the game's suffix.
  void Renames(std::span<const Gh5Guest> guests) {
    for (const Gh5Guest& g : guests) {
      for (const Gh5InstrumentPart& p : Parts(g)) {
        auto w = wor_parts_.find({p.array, p.did});
        if (w != wor_parts_.end() && PartMeshes(*w->second) != PartMeshes(*Source(p))) {
          renames_[p.did] = KeyAppend(p.did, suffix_);
        }
      }
    }
  }

  // build: the definitions' blocks and the files, the presets written.
  struct Output {
    std::vector<std::pair<std::string, std::vector<std::pair<std::string, std::string>>>> blocks;
    std::vector<std::tuple<uint32_t, uint32_t, std::vector<uint8_t>>> files;   // full key, kind, bytes
    std::set<std::string> presets;
  };
  Output Build(std::span<const Gh5Guest> guests) {
    Renames(guests);
    uint8_t t = 0;
    const QbValue hero_cap = wor_.FirstData(gh::Key("car_rocker_guitars_factoredGlobal_81"), &t);
    if (!hero_cap || t != 0x0A) throw Failure("WoR's car_rocker_guitars_factoredGlobal_81 not found");
    const std::vector<qb::Comp> hero = ExpandRefs(hero_cap, 0x0A, wor_)->comps;
    Output out;
    std::set<std::pair<int, uint32_t>> seen_parts;
    std::set<uint32_t> globals_done;
    std::vector<uint32_t> mesh_keys, tex_keys;
    auto add_meshes = [&](const qb::Value& e) {
      for (uint32_t mk : PartMeshes(e))
        if (std::find(mesh_keys.begin(), mesh_keys.end(), mk) == mesh_keys.end()) mesh_keys.push_back(mk);
    };
    auto add_textures = [&](uint8_t type, const qb::Value& v) {
      std::vector<uint32_t> k;
      TextureKeys(type, v, k);
      for (uint32_t x : k)
        if (std::find(tex_keys.begin(), tex_keys.end(), x) == tex_keys.end()) tex_keys.push_back(x);
    };
    const uint32_t k_parents = gh::Key("parents");
    for (const Gh5Guest& g : guests) {
      const std::vector<Gh5InstrumentPart> parts = Parts(g);
      uint32_t body = 0;
      for (const Gh5InstrumentPart& p : parts)
        if (LowerAscii(kCasInstrumentArrays[p.array]).ends_with("_body")) body = p.did;
      if (!body) throw Failure(std::string("no body in ") + g.profile);
      for (const Gh5InstrumentPart& p : parts) {
        const uint32_t new_id = Renamed(p.did);
        if (!seen_parts.insert({p.array, new_id}).second) continue;
        const QbValue src = Source(p);
        const std::string an = kCasInstrumentArrays[p.array];
        auto w = wor_parts_.find({p.array, p.did});
        if (w != wor_parts_.end() && !renames_.count(p.did)) {
          // WoR's part: the new body added to its placements where they do not name it
          bool named = false;
          for (const QbValue& pl : Placements(*w->second)) {
            const auto par = PlacementParents(*pl);
            if (std::find(par.begin(), par.end(), body) != par.end()) named = true;
          }
          if (CompOf(*src, gh::Key("node_meshes")) && !named) {
            for (const QbValue& pl : Placements(*src)) {
              const auto par = PlacementParents(*pl);
              if (std::find(par.begin(), par.end(), body) == par.end()) continue;
              auto without = std::make_shared<qb::Value>(*pl);
              std::erase_if(without->comps, [&](const qb::Comp& c) { return c.name == k_parents; });
              const QbValue placed = ExpandRefs(without, 0x0A, src_);
              out.blocks.push_back({"instrument_parent",
                                    {{"array", an}, {"id", KeyText(p.did)}, {"parent", KeyText(body)},
                                     {"placement", ValueText(0x0A, *placed)}}});
              // the placement's meshes (meshes() of a struct holding only it)
              qb::Value holder, nm;
              auto arr = std::make_shared<qb::Value>();
              arr->array_type = 0x0A;
              arr->elems = {placed};
              nm.comps.push_back({0x0C, gh::Key("placements"), arr});
              holder.comps.push_back({0x0A, gh::Key("node_meshes"), std::make_shared<qb::Value>(nm)});
              add_meshes(holder);
            }
          }
          continue;
        }
        add_meshes(*src);
        add_textures(0x0A, *ExpandRefs(src, 0x0A, src_));
        std::vector<std::pair<std::string, std::string>> fields = {
            {"array", an}, {"id", KeyText(new_id)}, {"game", bh_ ? "bh" : "gh5"}};
        if (const qb::Comp* fd = CompOf(*src, gh::Key("frontend_desc")); fd && fd->type == 0x1C) {
          auto it = texts_.find(fd->v->word);
          if (it != texts_.end() && !it->second.empty()) fields.emplace_back("name", it->second);
        }
        if (const qb::Comp* m = CompOf(*src, gh::Key("mesh"))) fields.emplace_back("mesh", KeyText(m->v->word));
        fields.emplace_back("desc", Descriptor(src, hero));
        out.blocks.push_back({"instrument", std::move(fields)});
        // the string globals its bridge names that WoR lacks
        for (const qb::Comp& c : src->comps) {
          const bool string_key = c.name == gh::Key("guitar_string_start") || c.name == gh::Key("guitar_string_end") ||
                                  c.name == gh::Key("bass_string_start") || c.name == gh::Key("bass_string_end");
          if (!string_key || c.type != 0x0D || wor_.FirstData(c.v->word) || !globals_done.insert(c.v->word).second) {
            continue;
          }
          uint8_t gt = 0;
          const QbValue gv = src_.FirstData(c.v->word, &gt);
          if (!gv) throw Failure("the global " + KeyText(c.v->word) + " not found");
          out.blocks.push_back({"global", {{"name", KeyText(c.v->word)}, {"value", ValueText(gt, *ExpandRefs(gv, gt, src_))}}});
        }
      }
      // the preset: its parts, colours and cap (cap_line)
      std::vector<std::string> colors, cap;
      for (const Gh5InstrumentPart& p : parts) {
        const std::string an = kCasInstrumentArrays[p.array];
        if (const qb::Comp* cm = CompOf(*p.node, gh::Key("chosen_materials")); cm && cm->type == 0x0A) {
          std::string line = an + ":";
          for (size_t i = 0; i < cm->v->comps.size(); ++i) {
            line += (i ? "," : "") + KeyText(cm->v->comps[i].name) + "=" + KeyText(cm->v->comps[i].v->word);
          }
          colors.push_back(line);
        }
        for (const QbValue& L : ArrayElems(*p.node, gh::Key("cap"))) {
          const qb::Comp* base = CompOf(*L, gh::Key("base_tex"));
          if (!base) throw Failure("a cap without its base_tex");
          std::string entry = an + ">" + KeyText(TextureKeyOf(*base));
          for (const QbValue& pl : ArrayElems(*L, gh::Key("pre_layer"))) {
            const qb::Comp* tex = CompOf(*pl, gh::Key("texture"));
            if (!tex) throw Failure("a cap layer without its texture");
            const qb::Comp* flags = CompOf(*pl, gh::Key("flags"));
            entry += "|" + KeyText(TextureKeyOf(*tex)) + "," + (flags ? std::to_string(flags->v->word) : "");
            for (const qb::Comp& c : pl->comps)
              if (c.name == gh::Key("color")) entry += "," + KeyText(c.v->word);
          }
          cap.push_back(entry);
        }
      }
      for (const Gh5InstrumentPart& p : parts) add_textures(0x0A, *p.node);
      std::string part_list;
      for (const Gh5InstrumentPart& p : parts) {
        part_list += (part_list.empty() ? "" : ";") + std::string(kCasInstrumentArrays[p.array]) + ":" +
                     KeyText(Renamed(p.did));
      }
      std::vector<std::pair<std::string, std::string>> preset = {
          {"id", g.preset}, {"instrument", g.instrument}, {"name", g.name}, {"parts", part_list}};
      auto join = [](const std::vector<std::string>& v) {
        std::string s;
        for (size_t i = 0; i < v.size(); ++i) s += (i ? ";" : "") + v[i];
        return s;
      };
      if (!colors.empty()) preset.emplace_back("colors", join(colors));
      if (!cap.empty()) preset.emplace_back("cap", join(cap));
      out.blocks.push_back({"instrument_preset", std::move(preset)});
      out.presets.insert(g.preset);
    }
    // model_files, then the images
    for (uint32_t mk : mesh_keys) {
      if (wor_files_.count(KeyAppend(mk, ".skin"))) continue;
      for (const char* ext : {".skin", ".tex", ".qb"}) {
        const uint32_t full = KeyAppend(mk, ext);
        uint32_t kind = 0;
        auto data = pieces_.ReadKey(full, &kind);
        if (!data) data = global_.ReadKey(full, &kind);
        if (!data) {
          if (std::string_view(ext) == ".qb") continue;
          throw Failure("no " + KeyText(mk) + ext + " in the game's archives");
        }
        if (std::string_view(ext) == ".skin") *data = gh::BE32(*data, 0) == 0 ? gh::Gh5StaticToWor(*data) : gh::Gh5SkinToWor(*data);
        out.files.emplace_back(full, kind, std::move(*data));
      }
    }
    for (uint32_t tk : tex_keys) {
      const uint32_t full = KeyAppend(tk, ".img");
      if (wor_files_.count(full)) continue;
      uint32_t kind = 0;
      auto data = pieces_.ReadKey(full, &kind);
      if (!data) data = global_.ReadKey(full, &kind);
      if (!data) throw Failure("the image " + KeyText(tk) + ".img not in the game's archives");
      out.files.emplace_back(full, kind, std::move(*data));
    }
    return out;
  }

 private:
  static std::vector<uint8_t> ReadWhole(const std::filesystem::path& p) {
    std::ifstream in(p, std::ios::binary);
    if (!in) throw Failure("cannot read " + Utf8(p));
    return std::vector<uint8_t>(std::istreambuf_iterator<char>(in), {});
  }
  static void ById(const ghqb::QbGlobals& g, std::map<std::pair<int, uint32_t>, QbValue>& out) {
    for (int a = 0; a < int(std::size(kCasInstrumentArrays)); ++a) {
      uint8_t t = 0;
      const QbValue v = g.FirstData(gh::Key(kCasInstrumentArrays[a]), &t);
      if (!v || t != 0x0C || v->array_type != 0x0A) continue;
      for (const QbValue& e : v->elems) {
        if (const qb::Comp* d = CompOf(*e, gh::Key("desc_id"))) out[{a, d->v->word}] = e;   // the last of an id
      }
    }
  }
  QbValue Source(const Gh5InstrumentPart& p) const {
    auto it = src_parts_.find({p.array, p.did});
    if (it == src_parts_.end()) throw Failure("no part " + KeyText(p.did) + " in the game's arrays");
    return it->second;
  }
  uint32_t Renamed(uint32_t did) const {
    auto it = renames_.find(did);
    return it == renames_.end() ? did : it->second;
  }
  // descriptor.
  std::string Descriptor(const QbValue& src, const std::vector<qb::Comp>& hero) const {
    const QbValue e = launcher::Renamed(ExpandRefs(src, 0x0A, src_), 0x0A, renames_);
    qb::Value out;
    static const uint32_t kDrop[] = {gh::Key("desc_id"), gh::Key("frontend_desc"), gh::Key("mesh"), gh::Key("pak_num"),
                                     gh::Key("random_weight")};
    for (const qb::Comp& c0 : e->comps) {
      if (std::find(std::begin(kDrop), std::end(kDrop), c0.name) != std::end(kDrop)) continue;
      qb::Comp c = c0;
      if (c.name == gh::Key("cap_textures") && c.type == 0x0C) {
        auto arr = std::make_shared<qb::Value>(*c.v);
        for (QbValue& x : arr->elems) {
          auto entry = std::make_shared<qb::Value>(*x);
          std::erase_if(entry->comps, [](const qb::Comp& y) { return y.name == gh::Key("preset_layers"); });
          if (!CompOf(*entry, gh::Key("user_layer_settings"))) {
            entry->comps.insert(entry->comps.end(), hero.begin(), hero.end());
          }
          x = entry;
        }
        c.v = arr;
      }
      out.comps.push_back(c);
    }
    return ValueText(0x0A, out);
  }

  bool bh_;
  std::string suffix_;
  SourceArchive pieces_, global_;
  ghqb::QbGlobals src_, wor_;
  std::set<uint32_t> wor_files_;
  std::map<std::pair<int, uint32_t>, QbValue> src_parts_, wor_parts_;
  std::unordered_map<uint32_t, QbValue> profiles_;
  std::unordered_map<uint32_t, std::string> texts_;
  std::map<uint32_t, uint32_t> renames_;
};

constexpr std::string_view kLeftySuffix = "_Lefty";

ImportResult ImportGh5(SourceGame game, const SourceFiles& files, const std::filesystem::path& wor_archives,
                       const std::filesystem::path& out_dir, const ImportTexts& texts,
                       const std::function<void(int, int)>& progress, const std::atomic<bool>* cancel,
                       const ImportWhat& what) {
  const bool bh = game == SourceGame::kBh;
  // Its guests' guitars and basses, with Instruments ticked: all of them or the import fails.
  const std::span<const Gh5Guest> guests = bh ? std::span<const Gh5Guest>(kBhGuests) : std::span<const Gh5Guest>(kGh5Guests);
  Gh5Instruments::Output instruments;
  if (what.instruments) {
    try {
      instruments = Gh5Instruments(files, wor_archives, bh, texts.language).Build(guests);
    } catch (const std::runtime_error& e) {
      throw Failure(std::string("the guests' instruments: ") + e.what());
    }
  }
  auto look_preset = [&](std::string_view look_id) -> const Gh5Guest* {
    if (look_id.ends_with(kLeftySuffix)) look_id.remove_suffix(kLeftySuffix.size());   // the look it is of
    for (const Gh5Guest& g : guests)
      if (*g.look && look_id == g.look && instruments.presets.count(g.preset)) return &g;
    return nullptr;
  };
  const std::span<const Gh5Look> looks = bh ? std::span<const Gh5Look>(kBhLooks) : std::span<const Gh5Look>(kGh5Looks);
  const std::string id = bh ? "bh" : "gh5", prefix = bh ? "BH" : "GH5", title = bh ? "Band Hero" : "GH5";
  ImportResult result;
  const SourceArchive pieces(files, kGh5Pieces), global(files, kGh5Global);
  // The skeletons, by their name's key: the guitar ones complete, the drummer ones named GH_Drummer_<...>.
  std::unordered_map<uint32_t, std::vector<uint8_t>> skeletons;
  const uint32_t kSke = gh::Key(".ske");
  for (const char* path : {kGh5RockerSkeletons, kGh5DrummerSkeletons}) {
    const auto raw = files.Read(path);
    if (!raw) throw Failure(std::string(path) + " not found in " + files.Describe());
    const std::vector<uint8_t> pak = gh::Inflate(*raw);
    for (const gh::PakEntry& e : gh::PakEntries(pak)) {
      if (e.kind == kSke && e.size >= 0x3880 && e.at + e.size <= pak.size()) {
        skeletons.emplace(e.name, std::vector<uint8_t>(pak.begin() + e.at, pak.begin() + e.at + e.size));
      }
    }
  }
  const std::unordered_map<uint32_t, std::string> names = GameTexts(files, texts.language);
  auto text = [&](uint32_t key, const std::string& otherwise) {
    auto it = names.find(key);
    return it != names.end() ? it->second : otherwise;
  };
  const WorRefs refs(wor_archives);
  const SharedTextures shared(files, wor_archives, result);
  PackWriter pack(out_dir, id);
  pack.defs = "# " + title + "'s characters, imported by the launcher from " + files.Describe() + "\n\n";
  std::map<std::string, int> looks_of;  // a celebrity's looks so far: Outfit N
  int done = 0;
  for (const Gh5Look& look : what.characters ? looks : std::span<const Gh5Look>()) {
    if (cancel && cancel->load()) throw Failure("cancelled");
    if (progress) progress(done, int(looks.size()));
    ++done;
    const int number = ++looks_of[look.who];
    const Gh5BodyFields body = BodyFields(bh, look.desc_id);
    const std::string skeleton = look.skeleton;
    auto guitar = skeletons.find(gh::Key(skeleton));
    if (guitar == skeletons.end()) {
      result.skipped.push_back(std::string(look.desc_id) + ": no skeleton " + skeleton);
      continue;
    }
    const std::string source = look.mesh;
    std::string path = source;
    std::replace(path.begin(), path.end(), '/', '\\');
    auto skin = pieces.Read(path + ".skin");
    if (!skin) skin = global.Read(path + ".skin");
    auto tex = pieces.Read(path + ".tex");
    if (!tex) tex = global.Read(path + ".tex");
    if (!skin || !tex) {
      result.skipped.push_back(std::string(look.desc_id) + ": its skin or texture not found");
      continue;
    }
    try {
      const gh::Skeleton skel = gh::ReadSkeleton(guitar->second);
      const std::string like =
          look.twin && refs.presets.count(look.twin) ? std::string(look.twin) : refs.ClosestLike(skel, look.female);
      // The mic stand's height and angle as WoR's (GH5's Johnny Cash and Matt Bellamy sing while they play: their
      // stand is lower and tilted, and the hands' IK slaves hang from its mic, so in the band lobby, with no
      // instrument animated, their left hand reached for it; 2026-12-02, Gustavo's eye). Every other look's are
      // already WoR's.
      static constexpr const char* kMicStand[] = {"Bone_Mic_Adjust_Height", "Bone_Mic_Adjust_Angle"};
      std::vector<uint8_t> guitar_ske = guitar->second;
      gh::TakeLocalBones(guitar_ske, refs.presets.at(like).skeleton, kMicStand);
      std::vector<uint8_t> drummer;
      auto drum = skeletons.find(gh::Key("GH_Drummer_" + skeleton.substr(std::string("GH_Rocker_").size())));
      if (drum != skeletons.end()) {
        drummer = drum->second;
      } else {
        // A character who never drums in its game (Johnny Cash, Matt Bellamy): its guitar skeleton with the like's
        // drummer instrument bones, as the other games'.
        const WorRefs::Reference& ref = refs.presets.at(like);
        drummer = gh::BuildSkeleton(skel, ref.drummer, gh::InstrumentBones(ref.guitar, ref.drummer));
      }
      const std::string base = source.substr(source.rfind('/') + 1);
      const size_t slash = source.rfind('/');
      const std::string folder = source.substr(source.rfind('/', slash - 1) + 1, slash - source.rfind('/', slash - 1) - 1);
      const std::vector<uint8_t> g5 = gh::Gh5EyeCubeMaps(*skin);
      std::vector<uint8_t> wor_skin = gh::Gh5SkinToWor(g5);
      // Its hair and clothes: a control node a piece goes in the skin's padding before its first 4 KB boundary; the
      // hair alone when the clothes' pieces do not fit too, nothing when not even that.
      const int room = gh::Gh5NodeRoom(g5);
      gh::HairCloth hair = gh::MakeHairCloth(wor_skin, skel);
      if (int(hair.controls.size()) > room) hair = gh::MakeHairCloth(wor_skin, skel, false);
      if (int(hair.controls.size()) > room) hair = gh::HairCloth{};
      if (!hair.clt.empty()) {
        std::vector<uint8_t> nodes;
        for (uint32_t control : hair.controls) {
          const std::vector<uint8_t> node = gh::ClothControlNode(control);
          nodes.insert(nodes.end(), node.begin(), node.end());
        }
        wor_skin = gh::Gh5SkinToWor(g5, nodes);
      }
      const std::string mesh = "models\\" + prefix + "\\" + folder + "\\" + base;
      const std::string rocker = "skeletons\\" + prefix + "_Rocker_" + base,
                        drum_path = "skeletons\\" + prefix + "_Drummer_" + base;
      pack.archive().Add(mesh + ".skin", wor_skin);
      pack.archive().Add(mesh + ".tex", shared.Complete(prefix + "_" + base, wor_skin, *tex, result));
      pack.archive().Add(rocker + ".ske", guitar_ske);
      pack.archive().Add(drum_path + ".ske", drummer);
      if (!hair.clt.empty()) pack.archive().Add(mesh + ".clt", hair.clt);
      std::array<double, 3> left, right;
      StickOffsets(refs, drummer, left, right);
      const std::string name = text(look.name, look.who);
      const std::string variant = look.look ? text(look.look, base) : texts.outfit + " " + std::to_string(number);
      std::vector<std::pair<std::string, std::string>> fields = {
          {"id", prefix + "_" + base},
          {"name", name + " (" + title + ", " + variant + ")"},
          {"mesh", mesh},
          {"body_skeleton", rocker},
          {"body_skeleton2", drum_path},
          {"skeleton_id", LowerAscii(prefix) + "_rocker_" + LowerAscii(base)},
          {"stick_left", Fixed6(left)},
          {"stick_right", Fixed6(right)},
          {"like", like},
          {"large_hands", body.large_hands ? "1" : "0"},
          {"diff_anim", body.diff_anim ? body.diff_anim : "none"}};
      if (!hair.clt.empty()) {
        fields.insert(fields.end(), {{"cloth", mesh},
                                     {"cloth_coll_skeleton", gh::kHairCollisionSkeleton},
                                     {"cloth_coll_bones", hair.collision_bones}});
        ++result.with_hair;
      }
      if (const Gh5Guest* g = look_preset(prefix + "_" + base)) fields.emplace_back(g->instrument, g->preset);
      fields.insert(fields.end(),
                    {{"game", id}, {"group", LowerAscii(look.who)}, {"group_name", name}, {"variant", variant}});
      pack.Define(fields);
      // GH5's band plays Kurt Cobain left-handed in his songs (Band_KurtCobain's GH_Rocker_KurtCobain_Lefty, the same
      // model and skeleton with lefty = 1), and his songs' captures are left-handed:
      // the same look, lefty, in no menu (its GL strums are in his song paks only), his songs' singer (kGh5GuestSongs)
      // and gone with the look when the player switches it off (look_of).
      if (!bh && std::string_view(look.desc_id) == "KurtCobain") {
        auto lefty = fields;
        lefty[0].second += std::string(kLeftySuffix);
        lefty.insert(lefty.end(), {{"lefty", "1"}, {"song_only", "1"}, {"look_of", prefix + "_" + base}});
        // his own left-handed animations: GH5's lefty profile's win and lose, and before the song his intro (in his
        // song paks; WoR's guitarist idle is right-handed and its arms crossed with lefty's elbows)
        lefty.insert(lefty.end(), {{"intro_anims", "cobain_intro_01"},
                                   {"win_anims", "G_Lefty_win_waving"},
                                   {"lose_anims", "G_Lefty_Lose_Depressed"}});
        pack.Define(lefty);
      }
      ++result.characters;
    } catch (const std::runtime_error& e) {
      result.skipped.push_back(std::string(look.desc_id) + ": " + e.what());
    }
  }
  for (const auto& [full, kind, data] : instruments.files) pack.archive().AddKeyed(full, kind, data);
  for (const auto& [section, fields] : instruments.blocks) pack.Define(fields, section.c_str());
  result.instruments += int(instruments.presets.size());
  // Its guest artists' songs (Mods > Characters' guest row): the game gives them their guest while that row is on.
  for (const GuestSong& g : !what.characters ? std::span<const GuestSong>()
                            : game == SourceGame::kBh ? std::span<const GuestSong>(kBhGuestSongs)
                                                     : std::span<const GuestSong>(kGh5GuestSongs)) {
    char key[16];
    std::vector<std::pair<std::string, std::string>> fields = {{"source_song", g.song}, {"song", g.song}};
    if (g.title && g.artist) {   // the downloads' and other games' songs: by WoR's name only
      std::snprintf(key, sizeof key, "%08x", g.title);
      fields.emplace_back("title_key", key);
      std::snprintf(key, sizeof key, "%08x", g.artist);
      fields.emplace_back("artist_key", key);
    }
    fields.emplace_back("band", g.band);
    fields.insert(fields.end(), {{"guitarist", g.guitarist}, {"bassist", g.bassist}, {"drummer", g.drummer},
                                 {"vocalist", g.vocalist}, {"guest", "1"}});
    if (g.vocalist_guitar) fields.emplace_back("vocalist_guitar", "1");
    // the guest band's instruments: the song's own presets, else a singer with a guitar plays her look's
    bool vocalist = false;
    for (const Gh5SongPreset& sp : bh ? std::span(kBhSongPresets) : std::span<const Gh5SongPreset>()) {
      if (std::string_view(sp.song) != g.song || !instruments.presets.count(sp.preset)) continue;
      fields.emplace_back(std::string(sp.position) + "_instrument", sp.preset);
      vocalist |= std::string_view(sp.position) == "vocalist";
    }
    if (g.vocalist_guitar && !vocalist) {
      if (const Gh5Guest* lg = look_preset(g.vocalist)) fields.emplace_back("vocalist_instrument", lg->preset);
    }
    pack.Define(fields, "song");
  }
  if (progress) progress(done, int(looks.size()));
  result.bytes = pack.Finish();
  if (what.characters && result.characters == 0) throw Failure("no " + title + " character could be converted");
  return result;
}

// --- GHWT:DE's custom characters ---------------------------------
//
// Each mod of the chosen folder (a folder with a character.ini): its skins (character.ini's Mesh= lines, one WoR full
// body: wtde_skin.h), its textures (each .tex's DDS or PNG made Xenos: xenos_tex.h), its skeleton (its own, or WoR's
// GH_Rocker_Male / Female for the stock rig; a T-pose brought to WoR's A-pose) with WoR's instrument bones, the
// drummer's made from it, the closest WoR preset of its sex as its base, the drum sticks by the game's rule. A full
// body's files within WoR's budget for one (cas_budget_groups in car_budgets.qb): the skin simplified to a target, the
// textures reduced from the heaviest. Based on KleitonMustaine's research
// (github.com/KleitonMustaine/Guitar-Hero-WoR-Character-conversion); our own code.

constexpr size_t kWtdeTexBudget = 7850 * 1024;  // xen_tex_budget
constexpr size_t kWtdeSkinMax = 1200 * 1024;    // xen_skin_budget
constexpr int kWtdeTexTarget = 1024;            // the long side a texture is brought to first (WoR's own size)
constexpr int kWtdeTexFloor = 256;              // no texture below this to fit the budget
// The arm chains' roots: in a T-pose bind only these differ from WoR's A-pose.
constexpr const char* kArmRoots[] = {"Bone_Bicep_L",           "Bone_Bicep_R",           "Bone_Twist_Bicep_Top_L",
                                     "Bone_Twist_Bicep_Top_R", "Bone_Twist_Bicep_Mid_L", "Bone_Twist_Bicep_Mid_R"};

// character.ini: its sections (lower case), each its keys and values in order (several Mesh= lines kept).
std::map<std::string, std::vector<std::pair<std::string, std::string>>> ReadIni(std::span<const uint8_t> bytes) {
  std::string text(bytes.begin(), bytes.end());
  if (text.rfind("\xEF\xBB\xBF", 0) == 0) text.erase(0, 3);
  auto strip = [](std::string_view v) {
    size_t a = 0, b = v.size();
    while (a < b && std::isspace(uint8_t(v[a]))) ++a;
    while (b > a && std::isspace(uint8_t(v[b - 1]))) --b;
    return std::string(v.substr(a, b - a));
  };
  std::map<std::string, std::vector<std::pair<std::string, std::string>>> secs;
  std::vector<std::pair<std::string, std::string>>* cur = nullptr;
  size_t start = 0;
  while (start <= text.size()) {
    size_t end = text.find_first_of("\r\n", start);
    if (end == std::string::npos) end = text.size();
    const std::string line = strip(std::string_view(text).substr(start, end - start));
    start = end + 1;
    if (end < text.size() && text[end] == '\r' && end + 1 < text.size() && text[end + 1] == '\n') ++start;
    if (line.empty() || line[0] == ';' || line[0] == '#') continue;
    if (line.front() == '[' && line.back() == ']') {
      cur = &secs[LowerAscii(strip(std::string_view(line).substr(1, line.size() - 2)))];
      continue;
    }
    const size_t eq = line.find('=');
    if (eq != std::string::npos && cur) cur->push_back({strip(line.substr(0, eq)), strip(line.substr(eq + 1))});
  }
  return secs;
}

// Scale= (GHWT:DE adds it to the size: -0.5 is half, 0.25 a quarter larger; one value, or three when the axes differ,
// of which the first counts) as the game's `scale=`, 1.0 the model's own size. Nothing for none, or for that size;
// `bad` for a value that is no number or out of what the game takes (0.1 to 4).
std::string WtdeScale(const std::string& value, bool& bad) {
  bad = false;
  if (value.empty()) return {};
  char* end = nullptr;
  const double scale = 1.0 + std::strtod(value.c_str(), &end);
  if (end == value.c_str() || !std::isfinite(scale) || scale < 0.1 || scale > 4.0) {
    bad = true;
    return {};
  }
  char text[32];
  std::snprintf(text, sizeof text, "%.4f", scale);
  return std::string(text) == "1.0000" ? std::string() : std::string(text);
}

// DiffAnim= (World Tour's animations that raise a character on its heels or platforms: Male_Shoes_Med_D, _High_D,
// _HighPlat_D and Female_Heels_Med_D, _High_D, _HighPlat_D; GHWT:DE's guide writes the last Female_Shoes_HighPlat_D) as
// the game's `diff_anim=`, by WoR's names: highplat is plat there. "none" without one, so that the like body's heels
// (Pandora's) are not taken; `bad` for a name WoR has no animation for.
std::string WtdeHeels(const std::string& value, bool& bad) {
  bad = false;
  std::string name = LowerAscii(value);
  for (const char* prefix : {"gh_rocker_", "gh_drummer_"}) {
    if (name.rfind(prefix, 0) == 0) name.erase(0, std::strlen(prefix));
  }
  if (name.empty() || name == "none") return "none";
  for (const char* height : {"med", "high", "plat"}) {
    for (const char* kind : {"heels", "shoes"}) {
      for (const char* who : {"female", "male"}) {
        const std::string stem = std::string(who) + "_" + kind + "_";
        if (name != stem + height + "_d" && !(height[0] == 'p' && name == stem + "highplat_d")) continue;
        return std::string(who) + (who[0] == 'f' ? "_heels_" : "_shoes_") + height + "_d";
      }
    }
  }
  bad = true;
  return "none";
}

// A file the ini names (a game path, any slashes and case), by its base name anywhere in the mod's folder: the one
// nearest the mod's folder, then the first by name.
std::optional<std::string> FindModFile(const std::vector<std::string>& list, const std::string& mod_dir,
                                       std::string_view rel) {
  std::string want(rel);
  std::replace(want.begin(), want.end(), '\\', '/');
  want = LowerAscii(want.substr(want.find_last_of('/') == std::string::npos ? 0 : want.find_last_of('/') + 1));
  const std::string prefix = mod_dir.empty() ? "" : mod_dir + "/";
  std::optional<std::string> best;
  size_t best_depth = 0;
  for (const std::string& p : list) {
    if (p.rfind(prefix, 0) != 0) continue;
    const size_t slash = p.find_last_of('/');
    if (p.substr(slash == std::string::npos ? 0 : slash + 1) != want) continue;
    const size_t depth = size_t(std::count(p.begin() + std::ptrdiff_t(prefix.size()), p.end(), '/'));
    if (!best || depth < best_depth) {
      best = p;
      best_depth = depth;
    }
  }
  return best;
}

// The character's id: its name in title case, letters and digits only (ASCII), or "Custom".
std::string WtdeIdent(std::string_view name) {
  std::string out;
  bool after_letter = false;
  for (char ch : name) {
    const uint8_t c = uint8_t(ch);
    const bool letter = std::isalpha(c) && c < 0x80;
    if (letter) out += char(after_letter ? std::tolower(c) : std::toupper(c));
    else if (std::isdigit(c) && c < 0x80) out += ch;
    after_letter = letter;
  }
  return out.empty() ? "Custom" : out;
}

// The upper arm within 20 degrees of horizontal in the bind (WoR's and most customs' A-pose: 39-46 degrees).
bool WtdeTPose(const gh::Skeleton& s) {
  const std::vector<gh::Mat4> w = gh::Worlds(s);
  int forearm = -1, bicep = -1;
  for (int i = 0; i < s.count; ++i) {
    if (s.names[size_t(i)] == gh::Key("Bone_Forearm_L")) forearm = i;
    if (s.names[size_t(i)] == gh::Key("Bone_Bicep_L")) bicep = i;
  }
  if (forearm < 0 || bicep < 0) return false;
  double u[3];
  for (int k = 0; k < 3; ++k) u[k] = w[size_t(forearm)].m[3][k] - w[size_t(bicep)].m[3][k];
  return std::atan2(-u[1], std::hypot(u[0], u[2])) * 180.0 / 3.14159265358979323846 < 20;
}

// A T-pose skeleton with its arm roots in the reference's A-pose (their local rotations), and per bone the matrix
// moving a vertex from the old bind to the new.
gh::Skeleton WtdeAPose(const gh::Skeleton& skel, const gh::Skeleton& ref, std::vector<gh::Mat4>& rebind) {
  gh::Skeleton out = skel;
  for (const char* name : kArmRoots) {
    const uint32_t k = gh::Key(name);
    auto a = std::find(out.names.begin(), out.names.end(), k);
    auto b = std::find(ref.names.begin(), ref.names.end(), k);
    if (a != out.names.end() && b != ref.names.end()) {
      out.q[size_t(a - out.names.begin())] = ref.q[size_t(b - ref.names.begin())];
    }
  }
  const std::vector<gh::Mat4> w0 = gh::Worlds(skel), w1 = gh::Worlds(out);
  rebind.clear();
  for (size_t i = 0; i < w0.size(); ++i) rebind.push_back(w0[i].Inverse() * w1[i]);
  return out;
}

// Whether a DDS is a cube map (its caps' DDSCAPS2_CUBEMAP).
bool IsCubeMap(std::span<const uint8_t> dds) { return dds.size() >= 128 && (dds[113] & 0x02) != 0; }

// A custom's .tex: each texture's DDS or PNG as levels. Its cube maps go to `cubes` instead, by key: written as a flat
// texture, the game's cube slot reads none of it and the material draws white (the eyes of GH5's characters).
std::vector<gh::TexLevels> WtdeTextures(std::span<const uint8_t> tex, std::set<uint32_t>& cubes) {
  std::vector<gh::TexLevels> out;
  if (tex.size() < 12) throw Failure("a .tex too short");
  const uint16_t count = gh::BE16(tex, 6);
  const uint32_t meta = gh::BE32(tex, 8);
  for (uint32_t k = 0; k < count; ++k) {
    const size_t e = meta + 0x28 * size_t(k);
    if (e + 0x24 > tex.size()) throw Failure("a .tex's table past its end");
    const uint32_t key = gh::BE32(tex, e + 4), off = gh::BE32(tex, e + 0x1C), size = gh::BE32(tex, e + 0x20);
    if (size_t(off) + size > tex.size()) throw Failure("a texture past its .tex's end");
    const std::span<const uint8_t> data = tex.subspan(off, size);
    if (size >= 4 && std::memcmp(data.data(), "DDS ", 4) == 0) {
      if (IsCubeMap(data)) {
        cubes.insert(key);
        continue;
      }
      std::string why;
      auto t = gh::ReadDds(data, &why);
      if (!t) throw Failure("texture " + Hex8(key) + ": " + why);
      t->key = key;
      out.push_back(std::move(*t));
    } else if (size >= 8 && std::memcmp(data.data(), "\x89PNG\r\n\x1a\n", 8) == 0) {
      // A picture in place of a DDS (K-ON!'s): its levels made here and compressed to DXT.
      int w = 0, h = 0;
      auto rgba = gh::DecodePng(data, w, h);
      if (!rgba) throw Failure("texture " + Hex8(key) + ": a PNG not read");
      gh::TexLevels t = gh::PictureToDxt(*rgba, w, h);
      t.key = key;
      out.push_back(std::move(t));
    } else {
      throw Failure("texture " + Hex8(key) + ": neither a DDS nor a PNG");
    }
  }
  return out;
}

// Textures within the budget, only when over it: (1) every texture whose long side is over the target drops the
// levels above it at once (the DDS's own mips, nothing resampled); (2) while still over, the texture that weighs most
// drops one more level (never under the floor; the card meshes' textures, hair's alpha, only when nothing else can).
std::vector<std::string> FitWtdeTextures(std::vector<gh::TexLevels>& textures, const std::set<uint32_t>& protect) {
  auto total = [&] {
    size_t n = 0;
    for (const gh::TexLevels& t : textures) n += t.Bytes();
    return n;
  };
  auto drop = [](gh::TexLevels& t, size_t n) {
    if (t.levels.empty()) return;  // a texture kept as it is (kRaw)
    n = std::min(n, t.levels.size() - 1);
    t.width = std::max(t.width >> n, 1);
    t.height = std::max(t.height >> n, 1);
    t.levels.erase(t.levels.begin(), t.levels.begin() + std::ptrdiff_t(n));
  };
  std::vector<std::pair<int, int>> before;
  for (const gh::TexLevels& t : textures) before.push_back({t.width, t.height});
  if (total() <= kWtdeTexBudget) return {};
  for (gh::TexLevels& t : textures) {
    size_t n = 0;
    while ((std::max(t.width, t.height) >> n) > kWtdeTexTarget) ++n;
    drop(t, n);
  }
  while (total() > kWtdeTexBudget) {
    std::vector<size_t> cand, free;
    for (size_t i = 0; i < textures.size(); ++i) {
      const gh::TexLevels& t = textures[i];
      if (t.levels.size() > 1 && std::max(t.width, t.height) / 2 >= kWtdeTexFloor) {
        cand.push_back(i);
        if (!protect.count(t.key)) free.push_back(i);
      }
    }
    const std::vector<size_t>& from = free.empty() ? cand : free;
    if (from.empty()) break;
    size_t best = from[0];
    for (size_t i : from) {
      if (textures[i].Bytes() > textures[best].Bytes()) best = i;
    }
    drop(textures[best], 1);
  }
  std::vector<std::string> changed;
  for (size_t i = 0; i < textures.size(); ++i) {
    if (before[i] != std::make_pair(textures[i].width, textures[i].height)) {
      char text[96];
      std::snprintf(text, sizeof text, "%08X %dx%d->%dx%d", textures[i].key, before[i].first, before[i].second,
                    textures[i].width, textures[i].height);
      changed.push_back(text);
    }
  }
  return changed;
}

ImportResult ImportWtde(const SourceFiles& files, const std::filesystem::path& wor_archives,
                        const std::filesystem::path& out_dir, const std::function<void(int, int)>& progress,
                        const std::atomic<bool>* cancel) {
  ImportResult result;
  const std::vector<std::string> list = files.List();
  std::vector<std::string> inis;
  for (const std::string& p : list) {
    const size_t slash = p.find_last_of('/');
    if (p.substr(slash == std::string::npos ? 0 : slash + 1) == "character.ini") inis.push_back(p);
  }
  if (inis.empty()) throw Failure("no GHWT:DE character (a character.ini) found in " + files.Describe());
  const WorRefs refs(wor_archives);
  std::vector<gh::ArchiveReader> archives(2);
  if (!archives[0].Open(wor_archives / "cas_pieces.pak.xen", wor_archives / "cas_pieces.pab.xen") ||
      !archives[1].Open(wor_archives / "cas_globalarchive.pak.xen", wor_archives / "cas_globalarchive.pab.xen")) {
    throw Failure("WoR's cas_pieces / cas_globalarchive not found in " + Utf8(wor_archives));
  }
  PackWriter pack(out_dir, "ghwtde");
  pack.defs = "# GHWT:DE custom characters, imported by the launcher from " + files.Describe() + "\n\n";
  std::set<std::string> used;
  int done = 0;
  for (const std::string& ini_path : inis) {
    if (cancel && cancel->load()) throw Failure("cancelled");
    if (progress) progress(done, int(inis.size()));
    ++done;
    const size_t slash = ini_path.find_last_of('/');
    const std::string mod = slash == std::string::npos ? "" : ini_path.substr(0, slash);
    const std::string where = mod.empty() ? "character.ini" : mod;
    const char* stage = "ini";   // the step it is in, for Custom > Characters' reason (ImportResult::left_out)
    try {
      const auto ini_bytes = files.Read(ini_path);
      if (!ini_bytes) throw Failure("its character.ini not read");
      std::map<std::string, std::vector<std::string>> info;
      const auto secs = ReadIni(*ini_bytes);
      if (auto it = secs.find("characterinfo"); it != secs.end()) {
        for (const auto& [k, v] : it->second) info[LowerAscii(k)].push_back(v);
      }
      if (!info.count("name") || info["name"][0].empty()) throw Failure("no Name= in its character.ini");
      if (!info.count("mesh")) throw Failure("no Mesh= in its character.ini");
      const std::string name = info["name"][0];
      const bool female = info.count("gender") && !info["gender"][0].empty() &&
                          std::tolower(uint8_t(info["gender"][0][0])) == 'f';
      std::vector<std::vector<uint8_t>> skins, texs;
      stage = "skin";
      for (const std::string& m : info["mesh"]) {
        const auto skin_path = FindModFile(list, mod, m + ".xen");
        if (!skin_path) throw Failure("its skin " + m + " not found");
        skins.push_back(*files.Read(*skin_path));
        std::string base_name = m;
        std::replace(base_name.begin(), base_name.end(), '\\', '/');
        base_name = base_name.substr(base_name.find_last_of('/') == std::string::npos ? 0 : base_name.find_last_of('/') + 1);
        if (base_name.size() >= 5) base_name.resize(base_name.size() - 5);
        if (const auto tex_path = FindModFile(list, mod, base_name + ".tex.xen")) texs.push_back(*files.Read(*tex_path));
      }
      std::string who = WtdeIdent(name);
      for (int n = 2; used.count(who); ++n) who = WtdeIdent(name) + std::to_string(n);
      const std::string base = who + "_1";
      const bool custom = info.count("customskeleton") &&
                          (LowerAscii(info["customskeleton"][0]) == "true" || info["customskeleton"][0] == "1" ||
                           LowerAscii(info["customskeleton"][0]) == "yes");
      const std::vector<uint8_t> stock =
          ArchiveFile(archives, std::string("skeletons\\GH_Rocker_") + (female ? "Female" : "Male") + ".ske");
      std::vector<uint8_t> skel_bytes = stock;
      stage = "skeleton";
      if (custom) {
        if (!info.count("skeleton")) throw Failure("CustomSkeleton without Skeleton= in its character.ini");
        const auto ske_path = FindModFile(list, mod, info["skeleton"][0] + ".ske.xen");
        if (!ske_path) throw Failure("its skeleton " + info["skeleton"][0] + " not found");
        skel_bytes = *files.Read(*ske_path);
      }
      gh::Skeleton skel = gh::ReadSkeleton(skel_bytes);
      std::vector<gh::Mat4> rebind;
      const bool posed = WtdeTPose(skel);
      if (posed) skel = WtdeAPose(skel, gh::ReadSkeleton(stock), rebind);
      std::vector<std::span<const uint8_t>> spans(skins.begin(), skins.end());
      stage = "skin";
      std::vector<uint8_t> gh5_skin = gh::WtdeSkinsToGh5(spans, gh::Key(base), rebind, 1.0);
      std::vector<uint8_t> wor_skin = gh::Gh5SkinToWor(gh5_skin);
      double share = 1.0;  // of its triangles
      if (wor_skin.size() > kWtdeSkinMax) {
        // A target, not halves: the triangles' share that should fit (the file grows about linearly with them, less
        // its fixed part), simplified to it, measured, and aimed again a little lower until it fits.
        const double full = double(wor_skin.size());
        const double fixed = full - double(gh::WtdeMeshBytes(spans));
        double ratio = (double(kWtdeSkinMax) * 0.97 - fixed) / std::max(full - fixed, 1.0);
        for (int i = 0; i < 8; ++i) {
          share = ratio;
          gh5_skin = gh::WtdeSkinsToGh5(spans, gh::Key(base), rebind, ratio);
          wor_skin = gh::Gh5SkinToWor(gh5_skin);
          if (wor_skin.size() <= kWtdeSkinMax) break;
          ratio *= (double(kWtdeSkinMax) * 0.97 - fixed) / std::max(double(wor_skin.size()) - fixed, 1.0);
        }
        char text[160];
        std::snprintf(text, sizeof text, "skin %.0f -> %zu bytes (triangles x %.2f)", full, wor_skin.size(), ratio);
        result.notes.push_back(name + ": " + text);
        stage = "size";
        if (wor_skin.size() > kWtdeSkinMax) throw Failure("its skin still " + std::to_string(wor_skin.size()) + " bytes");
      }
      std::vector<gh::TexLevels> textures;
      std::set<uint32_t> seen, cubes;
      stage = "textures";
      for (const std::vector<uint8_t>& t : texs) {
        for (gh::TexLevels& tl : WtdeTextures(t, cubes)) {
          if (seen.insert(tl.key).second) textures.push_back(std::move(tl));
        }
      }
      if (!cubes.empty()) gh::UseWorCubeMap(wor_skin, cubes);
      // Its skin's textures in its own .tex: none of them (no .tex, or another's) leaves it out, as the game would draw
      // it without any; some missing may be the game's own (an eye's cube map), noted.
      {
        const std::vector<uint32_t> wanted = gh::SkinTextureKeys(wor_skin);
        size_t have = 0;
        for (uint32_t k : wanted) have += seen.count(k);
        if (!wanted.empty() && have == 0) {
          throw Failure(texs.empty() ? "its textures (.tex) not found" : "none of its skin's textures in its .tex");
        }
        if (have < wanted.size()) {
          result.notes.push_back(name + ": " + std::to_string(wanted.size() - have) + " of its skin's " +
                                 std::to_string(wanted.size()) + " textures not in its .tex");
        }
      }
      const std::vector<std::string> changed = FitWtdeTextures(textures, gh::WtdeCardTextures(spans));
      size_t total = 0;
      for (const gh::TexLevels& t : textures) total += t.Bytes();
      if (!changed.empty()) {
        std::string text;
        for (const std::string& c : changed) text += (text.empty() ? "" : ", ") + c;
        result.notes.push_back(name + ": textures " + text);
      }
      stage = "size";
      if (total > kWtdeTexBudget) throw Failure("its textures over the budget even at " + std::to_string(kWtdeTexFloor));
      stage = "skeleton";
      const std::string mesh = "models\\GHWTDE\\" + who + "\\" + base;
      const std::string like = refs.ClosestLike(skel, female);
      const WorRefs::Reference& ref = refs.presets.at(like);
      const std::set<uint32_t> inst = gh::InstrumentBones(ref.guitar, ref.drummer);
      // A custom's skeleton is WoR's own format, authored for this engine: its parents are kept but the instrument
      // bones' (Spongebob's face hangs from his chest; under WoR's Bone_Head his mouth swung with the head).
      std::set<uint32_t> own;
      for (uint32_t n : skel.names) {
        if (!inst.count(n)) own.insert(n);
      }
      const std::vector<uint8_t> guitar = gh::BuildSkeleton(skel, ref.guitar, inst, own);
      const std::vector<uint8_t> drummer = gh::BuildSkeleton(skel, ref.drummer, inst, own);
      std::array<double, 3> left, right;
      const auto ours = gh::BindPositions(gh::ReadSkeleton(drummer));
      for (int k = 0; k < 3; ++k) {
        const double flip = k == 2 ? -1.0 : 1.0;
        left[k] = (ours.at(kStickLeft)[k] - refs.male.at(kStickLeft)[k]) * flip;
        right[k] = (ours.at(kStickRight)[k] - refs.male.at(kStickRight)[k]) * flip;
      }
      const std::string rocker = "skeletons\\GHWTDE_Rocker_" + base, drum = "skeletons\\GHWTDE_Drummer_" + base;
      const std::vector<uint8_t> dictionary = gh::XenosDictionary(textures);
      // Its hair, found by its color (hair_find.h), made a cloth. Whatever goes wrong with it leaves the character with the
      // still hair it had.
      gh::HairCloth hair;
      std::string hair_note;
      try {
        const gh::Skeleton built = gh::ReadSkeleton(guitar);
        const auto picture = [&](uint32_t key) { return gh::DecodeTexture(dictionary, key); };
        gh::FoundHair found = gh::FindHair(wor_skin, built, picture);
        hair = gh::MakeFoundHairCloth(wor_skin, built, found);
        // The game finds a cloth's mesh by its material: one that another mesh has too gets its own.
        bool shared = false;
        for (size_t i = 0; i < found.materials.size() && !hair.clt.empty(); ++i) {
          shared |= !found.triangles[i].empty() &&
                    std::count(found.materials.begin(), found.materials.end(), found.materials[i]) > 1;
        }
        if (shared) {
          gh5_skin = gh::WtdeSkinsToGh5(spans, gh::Key(base), rebind, share, true);
          std::vector<uint8_t> apart = gh::Gh5SkinToWor(gh5_skin);
          if (apart.size() > kWtdeSkinMax) throw Failure("its hair shares a material and the skin has no room for another");
          wor_skin = std::move(apart);
          found = gh::FindHair(wor_skin, built, picture);
          hair = gh::MakeFoundHairCloth(wor_skin, built, found);
        }
        if (!hair.clt.empty()) wor_skin = gh::Gh5SkinToWor(gh5_skin, gh::HairControlNode());
        hair_note = hair.report;
      } catch (const std::runtime_error& e) {
        hair = {};
        hair_note = std::string("not made: ") + e.what();
      }
      result.notes.push_back(name + ": hair: " + hair_note);
      if (!hair.clt.empty()) {
        pack.archive().Add(mesh + ".clt", hair.clt);
        ++result.with_hair;
      }
      pack.archive().Add(mesh + ".skin", wor_skin);
      pack.archive().Add(mesh + ".tex", dictionary);
      pack.archive().Add(rocker + ".ske", guitar);
      pack.archive().Add(drum + ".ske", drummer);
      // Its size: the game scales the whole member (its appearance's Model_Scale).
      const std::string scale_line = info.count("scale") ? info["scale"][0] : std::string();
      bool bad_scale = false;
      const std::string scale = WtdeScale(scale_line, bad_scale);
      if (bad_scale) result.notes.push_back(name + ": Scale=" + scale_line + " not understood: its model's own size");
      if (!scale.empty()) result.notes.push_back(name + ": size x" + scale + " (Scale=" + scale_line + ")");
      // Its heels, or none: never the like body's.
      const std::string heels_line = info.count("diffanim") ? info["diffanim"][0] : std::string();
      bool bad_heels = false;
      const std::string heels = WtdeHeels(heels_line, bad_heels);
      if (bad_heels) result.notes.push_back(name + ": DiffAnim=" + heels_line + " not one of the game's: no heels");
      if (heels != "none") result.notes.push_back(name + ": heels " + heels + " (DiffAnim=" + heels_line + ")");
      std::vector<std::pair<std::string, std::string>> fields =
                  {{"id", "GHWTDE_" + base},
                   {"name", name + " (GHWT:DE)"},
                   {"mesh", mesh},
                   {"body_skeleton", rocker},
                   {"body_skeleton2", drum},
                   {"skeleton_id", "ghwtde_rocker_" + LowerAscii(base)},
                   {"stick_left", Fixed6(left)},
                   {"stick_right", Fixed6(right)},
                   {"like", like},
                   {"game", "ghwtde"},
                   {"group", LowerAscii(who)},
                   {"group_name", name},
                   {"diff_anim", heels}};
      if (!scale.empty()) fields.push_back({"scale", scale});
      if (!hair.clt.empty()) {
        fields.insert(fields.end(), {{"cloth", mesh},
                                     {"cloth_coll_skeleton", gh::kHairCollisionSkeleton},
                                     {"cloth_coll_bones", hair.collision_bones}});
      }
      pack.Define(fields);
      used.insert(who);
      // The folder it sits in under the chosen one (Custom > Characters' lists): a mod straight in it has none.
      if (const size_t first_slash = mod.find('/'); first_slash != std::string::npos) {
        result.folders.push_back({LowerAscii(who), mod.substr(0, first_slash)});
      }
      if (posed) result.notes.push_back(name + ": its T-pose arms brought to WoR's A-pose");
      ++result.characters;
    } catch (const std::runtime_error& e) {
      result.skipped.push_back(where + ": " + e.what());
      result.left_out.push_back({mod, stage, e.what()});
    }
  }
  if (progress) progress(done, int(inis.size()));
  result.bytes = pack.Finish();
  {
    std::string text = "# The mods the last import left out: folder, step, why (Custom > Characters reads it)\n";
    for (const ImportResult::LeftOut& l : result.left_out) text += l.folder + "\t" + l.kind + "\t" + l.reason + "\n";
    WriteFile(out_dir / "left_out.txt", text);
  }
  if (result.characters == 0) throw Failure("no GHWT:DE character could be converted");
  return result;
}

}  // namespace

std::map<std::string, ImportResult::LeftOut> ReadWtdeLeftOut(const std::filesystem::path& pack_dir) {
  std::map<std::string, ImportResult::LeftOut> out;
  std::ifstream f(pack_dir / "left_out.txt", std::ios::binary);
  std::string line;
  while (std::getline(f, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    if (line.empty() || line[0] == '#') continue;
    const size_t a = line.find('\t'), b = a == std::string::npos ? a : line.find('\t', a + 1);
    if (b == std::string::npos) continue;
    ImportResult::LeftOut l{line.substr(0, a), line.substr(a + 1, b - a - 1), line.substr(b + 1)};
    out[l.folder] = l;
  }
  return out;
}

std::vector<WtdeMod> ListWtdeMods(const SourceFiles& files) {
  std::vector<WtdeMod> out;
  std::set<std::string> used;
  for (const std::string& p : files.List()) {
    const size_t slash = p.find_last_of('/');
    if (p.substr(slash == std::string::npos ? 0 : slash + 1) != "character.ini") continue;
    WtdeMod mod;
    mod.folder = slash == std::string::npos ? "" : p.substr(0, slash);
    mod.name = mod.folder.substr(mod.folder.find_last_of('/') == std::string::npos ? 0 : mod.folder.find_last_of('/') + 1);
    const auto bytes = files.Read(p);
    if (!bytes) {
      mod.problem = true;
      out.push_back(std::move(mod));
      continue;
    }
    const auto secs = ReadIni(*bytes);
    auto first = [&](const char* section, const char* key) -> std::string {
      auto it = secs.find(section);
      if (it == secs.end()) return {};
      for (const auto& [k, v] : it->second) {
        if (LowerAscii(k) == key) return v;
      }
      return {};
    };
    const std::string name = first("characterinfo", "name");
    mod.author = first("modinfo", "author");
    mod.version = first("modinfo", "version");
    if (name.empty() || first("characterinfo", "mesh").empty()) {
      mod.problem = true;
      out.push_back(std::move(mod));
      continue;
    }
    mod.name = name;
    // ImportWtde's numbering: a namesake gets 2, 3... in the same order (a mod the import then leaves out still takes
    // its number here, so its namesakes after it may show as not imported).
    std::string who = WtdeIdent(name);
    for (int n = 2; used.count(who); ++n) who = WtdeIdent(name) + std::to_string(n);
    used.insert(who);
    mod.group = LowerAscii(who);
    out.push_back(std::move(mod));
  }
  return out;
}

std::unique_ptr<SourceFiles> FolderSource(const std::filesystem::path& root) { return std::make_unique<Folder>(root); }

std::unordered_map<uint32_t, std::string> ReadGameTexts(const SourceFiles& files, uint32_t language) {
  return GameTexts(files, language);
}

std::string PackFolderName(SourceGame game) {
  for (const SourceGameInfo& g : SourceGames()) {
    if (g.game == game) return std::string("imported-") + g.id;
  }
  return "imported";
}

std::filesystem::path DefinitionsPath(const std::filesystem::path& pack_dir, SourceGame game) {
  for (const SourceGameInfo& g : SourceGames()) {
    if (g.game == game) {
      return pack_dir / "files" / "data" / "pak" / "archive" / (std::string("cas_imported_") + g.id + ".txt");
    }
  }
  return {};
}

std::vector<ImportedLook> ReadImportedLooks(const std::filesystem::path& definitions) {
  std::vector<ImportedLook> out;
  std::ifstream f(definitions, std::ios::binary);
  std::string line;
  bool in_block = false;
  while (std::getline(f, line)) {
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
    if (line.empty() || line[0] == '#') continue;
    if (line == "[character]") {
      out.emplace_back();
      in_block = true;
      continue;
    }
    if (line.front() == '[') {   // another section ([instrument], [instrument_preset]): not a look
      in_block = false;
      continue;
    }
    const size_t eq = line.find('=');
    if (!in_block || eq == std::string::npos) continue;
    const std::string key = line.substr(0, eq), value = line.substr(eq + 1);
    ImportedLook& look = out.back();
    if (key == "id") look.id = value;
    if (key == "song_only" && value == "1") look.id.clear();   // in no menu: a look only its songs play
    if (key == "group") look.group = value;
    if (key == "group_name") look.group_name = value;
    if (key == "variant") look.variant = value;
    if (key == "mesh") look.mesh = value;
    if (key == "cloth") look.hair = !value.empty();
  }
  std::erase_if(out, [](const ImportedLook& l) { return l.id.empty(); });
  return out;
}

// A definitions file's blocks of one kind ([instrument_preset], [venue]): each a map of its lines.
std::vector<std::map<std::string, std::string>> ReadBlocks(const std::filesystem::path& file, std::string_view kind) {
  std::vector<std::map<std::string, std::string>> out;
  std::ifstream f(file, std::ios::binary);
  std::string line;
  bool in_block = false;
  while (std::getline(f, line)) {
    while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
    if (line.empty() || line[0] == '#') continue;
    if (line.front() == '[') {
      in_block = line.size() == kind.size() + 2 && line.compare(1, kind.size(), kind) == 0;
      if (in_block) out.emplace_back();
      continue;
    }
    const size_t eq = line.find('=');
    if (in_block && eq != std::string::npos) out.back()[line.substr(0, eq)] = line.substr(eq + 1);
  }
  return out;
}

std::vector<ImportedInstrument> ReadImportedInstruments(const std::filesystem::path& definitions) {
  std::vector<ImportedInstrument> out;
  for (auto& block : ReadBlocks(definitions, "instrument_preset")) {
    if (block["id"].empty()) continue;
    out.push_back({block["id"], block["name"].empty() ? block["id"] : block["name"], block["instrument"] == "bass"});
  }
  return out;
}

std::vector<ImportedVenue> ReadImportedVenues(const std::filesystem::path& mods_folder, std::string_view game_id) {
  std::vector<ImportedVenue> out;
  std::error_code ec;
  std::vector<std::filesystem::path> packs;
  for (const auto& entry : std::filesystem::directory_iterator(mods_folder, ec)) {
    if (entry.is_directory(ec)) packs.push_back(entry.path());
  }
  std::sort(packs.begin(), packs.end());
  const std::string file = "imported_venues_" + std::string(game_id) + ".txt";
  std::set<std::string> seen;  // a venue in two packs once (the game reads one of their files)
  for (const std::filesystem::path& pack : packs) {
    const std::filesystem::path definitions = pack / "files" / "data" / "zones" / file;
    if (!std::filesystem::exists(definitions, ec)) continue;
    for (auto& block : ReadBlocks(definitions, "venue")) {
      if (block["id"].empty() || !seen.insert(block["id"]).second) continue;
      out.push_back({block["id"], block["name"].empty() ? block["zone"] : block["name"], Utf8(pack.filename()),
                     block["encore"] != "0"});
    }
  }
  return out;
}
std::unique_ptr<SourceFiles> DiscSource(const std::filesystem::path& image) { return std::make_unique<Disc>(image); }
std::unique_ptr<SourceFiles> ModsFolderSource(const std::filesystem::path& root) {
  return std::make_unique<ModsFolder>(root);
}

const std::vector<SourceGameInfo>& SourceGames() {
  // GH Van Halen's band: off, its looks of the game's own songs, its young (retro) looks, its alternate band.
  static constexpr const char* kGhvhBand[] = {"off", "normal", "alternate"};
  // GH Metallica's: off, its looks of today, its 80s (ALT) looks, its zombie band.
  static constexpr const char* kGhmBand[] = {"off", "normal", "alternate", "zombie"};
  // GH Van Halen's Alex: his five kits (GH Van Halen's drum sets 1-5) outside its venues.
  static constexpr const char* kGhvhKits[] = {"1", "2", "3", "4", "5"};
  // Their guest artists in their songs (GH III's, GH Metallica's, GH5's, Band Hero's): off or on.
  static constexpr const char* kGuests[] = {"off", "on"};
  static const std::vector<SourceGameInfo> games = {
      {SourceGame::kGh3, "gh3", "Guitar Hero III: Legends of Rock", 0x415607F7, nullptr, {}, nullptr, nullptr, {},
       "imported_guests_gh3", kGuests},
      {SourceGame::kGhm, "ghm", "Guitar Hero: Metallica", 0x41560830, "imported_band_look_ghm", kGhmBand,
       "imported_venue_brightness_ghm", nullptr, {}, "imported_guests_ghm", kGuests},
      {SourceGame::kGh5, "gh5", "Guitar Hero 5", 0x41560840, nullptr, {}, "imported_venue_brightness_gh5", nullptr, {},
       "imported_guests_gh5", kGuests},
      {SourceGame::kBh, "bh", "Band Hero", 0x4156085C, nullptr, {}, "imported_venue_brightness_bh", nullptr, {},
       "imported_guests_bh", kGuests},
      {SourceGame::kGhvh, "ghvh", "Guitar Hero: Van Halen", 0x4156083D, "imported_band_look_ghvh", kGhvhBand,
       "imported_venue_brightness_ghvh", "imported_kit_ghvh", kGhvhKits},
      // Mario Greendale, its licensed guitars, venues, highways and songs.
      {SourceGame::kGhsh, "ghsh", "Guitar Hero: Smash Hits", 0x4156083E, nullptr, {}, "imported_venue_brightness_ghsh"},
      // Custom characters of Guitar Hero World Tour: Definitive Edition, from a folder of the player's mods.
      {SourceGame::kGhwtde, "ghwtde", "GHWT:DE custom characters", 0},
      // Guitar Hero World Tour's guests, from its disc image: no World Tour recomp.
      {SourceGame::kGhwt, "ghwt", "Guitar Hero World Tour", 0x4156081A, nullptr, {}, "imported_venue_brightness_ghwt",
       nullptr, {}, "imported_guests_ghwt", kGuests},
      // GH Aerosmith's cast and band: GH III's formats.
      {SourceGame::kGha, "gha", "Guitar Hero: Aerosmith", 0x41560819, nullptr, {}, nullptr, nullptr, {},
       "imported_guests_gha", kGuests},
  };
  return games;
}

bool HasGame(const SourceFiles& files, SourceGame game) {
  switch (game) {
    case SourceGame::kGh3:  // GH Aerosmith has Axel too: GH III by Slash, whom GH Aerosmith lacks
      return files.Exists(kZones) && files.Exists(std::string(kPakDir) + "Axel_1.pak.xen") &&
             files.Exists(std::string(kPakDir) + "Slash_1.pak.xen");
    case SourceGame::kGha:
      return files.Exists(kZones) && files.Exists(std::string(kPakDir) + "JoeP_1.pak.xen");
    case SourceGame::kGhm:
    case SourceGame::kGhvh:
    case SourceGame::kGhsh:
      return files.Exists(kWtParts) && files.Exists(kWtSkeletons) && !files.Exists(kGhwtWitness);
    case SourceGame::kGhwt:
      return files.Exists(kWtParts) && files.Exists(kWtSkeletons) && files.Exists(kGhwtWitness);
    case SourceGame::kGh5:
    case SourceGame::kBh:
      // The same archives as WoR's: told apart by a look only that game has.
      return files.Exists(kGh5RockerSkeletons) &&
             SourceArchive(files, kGh5Pieces).Has(gh::Key(game == SourceGame::kBh ? kBhWitness : kGh5Witness));
    case SourceGame::kGhwtde:
      for (const std::string& p : files.List()) {
        if (p == "character.ini" || (p.size() > 14 && p.compare(p.size() - 14, 14, "/character.ini") == 0)) return true;
      }
      return false;
  }
  return false;
}

ImportResult ImportCharacters(SourceGame game, const SourceFiles& files, const std::filesystem::path& wor_archives,
                              const std::filesystem::path& pack_dir, const ImportTexts& texts,
                              const std::function<void(int, int)>& progress, const std::atomic<bool>* cancel,
                              const ImportWhat& what) {
  ImportResult result;
  const SourceGameInfo* info = nullptr;
  for (const SourceGameInfo& g : SourceGames()) {
    if (g.game == game) info = &g;
  }
  if (!info) {
    result.error = "not a source game";
    return result;
  }
  // Written beside the pack, then put in its place once whole.
  const std::filesystem::path parent = pack_dir.parent_path();
  const std::filesystem::path work = parent / (".importing " + Utf8(pack_dir.filename()));
  const std::vector<std::filesystem::path> old_highways = ReadImportedHighways(pack_dir);
  std::error_code ec;
  std::filesystem::remove_all(work, ec);
  // Its songs (song_import.h) written beside the DLC folder (the game lists every folder in it), then put in their
  // place once whole, after the pack.
  const bool songs = what.songs && !what.songs_folder.empty() && SongCount(game) > 0;
  const std::filesystem::path songs_dir = songs ? what.songs_folder / SongFolderName(game) : std::filesystem::path();
  const std::filesystem::path songs_work =
      songs ? what.songs_folder.parent_path() / (".importing " + SongFolderName(game)) : std::filesystem::path();
  if (songs) std::filesystem::remove_all(songs_work, ec);
  bool write_pack = true;
  try {
    std::filesystem::create_directories(work);
    switch (game) {
      case SourceGame::kGh3:
        result = ImportGh3(files, wor_archives, work, texts, progress, cancel);
        break;
      case SourceGame::kGha: {
        // Its cast, then its four highways of its own (highway_import.h).
        const int highways = what.highways && !what.highway_folder.empty() ? HighwayCount(game) : 0;
        int looks = 0;
        if (what.characters) {
          result = ImportGh3(files, wor_archives, work, texts, [&](int done, int total) {
            looks = total;
            if (progress) progress(done, total + highways);
          }, cancel, kGhaGame);
        }
        if (highways) {
          ImportHighways(game, files, what.highway_folder, work, texts, result, [&](int done, int total) {
            if (progress) progress(looks + done, looks + total);
          }, cancel);
        }
        break;
      }
      case SourceGame::kGhm:
      case SourceGame::kGhvh:
      case SourceGame::kGhsh:
      case SourceGame::kGhwt: {
        // Its characters and instruments, then its venues (venue_import.h), then its highways (highway_import.h),
        // then its songs (song_import.h), one bar for all.
        const int venues = what.venues ? VenueCount(game) : 0;
        const int highways = what.highways && !what.highway_folder.empty() ? HighwayCount(game) : 0;
        const int song_count = songs ? SongCount(game) : 0;
        int looks = 0;
        if (what.characters || what.instruments) {
          result = ImportWt(
              game == SourceGame::kGhm    ? kGhm
              : game == SourceGame::kGhvh ? kGhvh
              : game == SourceGame::kGhwt ? kGhwt
                                          : kGhsh,
              files, wor_archives, work, texts,
              [&](int done, int total) {
                looks = total;
                if (progress) progress(done, total + venues + highways + song_count);
              },
              cancel, what);
        }
        if (venues) {
          // WoR's DATA folder (wor_archives is its pak\archive).
          ImportVenues(
              game, files, wor_archives.parent_path().parent_path(), work, texts, result,
              [&](int done, int total) {
                if (progress) progress(looks + done, looks + total + highways + song_count);
              },
              cancel);
        }
        if (highways) {
          ImportHighways(
              game, files, what.highway_folder, work, texts, result,
              [&](int done, int total) {
                if (progress) progress(looks + venues + done, looks + venues + total + song_count);
              },
              cancel);
        }
        if (song_count) {
          const SongImportResult s = ImportSongs(
              game, files, wor_archives.parent_path().parent_path(), songs_work, {},
              [&](int done, int total) {
                if (progress) progress(looks + venues + highways + done, looks + venues + highways + total);
              },
              cancel);
          result.songs = s.songs;
          for (const std::string& n : s.notes) result.notes.push_back(n);
        }
        // Only its songs ticked: the pack stays as it is.
        write_pack = what.characters || what.instruments || venues || highways;
        break;
      }
      case SourceGame::kGh5:
      case SourceGame::kBh: {
        // Its characters and its guests' instruments, then its venues (venue_import.h), then its songs
        // (song_import.h), one bar for all.
        const int venues = what.venues ? VenueCount(game) : 0;
        const int song_count = songs ? SongCount(game) : 0;
        int looks = 0;
        if (what.characters || what.instruments) {
          result = ImportGh5(
              game, files, wor_archives, work, texts,
              [&](int done, int total) {
                looks = total;
                if (progress) progress(done, total + venues + song_count);
              },
              cancel, what);
        }
        if (venues) {
          // WoR's DATA folder (wor_archives is its pak\archive).
          ImportVenues(
              game, files, wor_archives.parent_path().parent_path(), work, texts, result,
              [&](int done, int total) {
                if (progress) progress(looks + done, looks + total + song_count);
              },
              cancel);
        }
        if (song_count) {
          const SongImportResult s = ImportSongs(
              game, files, wor_archives.parent_path().parent_path(), songs_work, {},
              [&](int done, int total) {
                if (progress) progress(looks + venues + done, looks + venues + total);
              },
              cancel);
          result.songs = s.songs;
          for (const std::string& n : s.notes) result.notes.push_back(n);
        }
        // Only its songs ticked: the pack stays as it is.
        write_pack = what.characters || what.instruments || venues;
        break;
      }
      case SourceGame::kGhwtde:
        result = ImportWtde(files, wor_archives, work, progress, cancel);
        break;
    }
    if (write_pack) {
      // "characters", "characters and venues", "characters, venues and highways".
      std::vector<std::string> parts;
      if (result.characters > 0 || result.instruments > 0) parts.push_back("characters");
      if (result.venues > 0) parts.push_back("venues");
      if (result.highways > 0) parts.push_back("highways");
      if (parts.empty()) parts.push_back("characters");
      std::string what_name;
      for (size_t i = 0; i < parts.size(); ++i) {
        what_name += (i == 0 ? "" : i + 1 == parts.size() ? " and " : ", ") + parts[i];
      }
      std::string what_text = what_name;
      what_text[0] = char(std::toupper(static_cast<unsigned char>(what_text[0])));
      const std::string toml =
          game == SourceGame::kGhwtde
              ? std::string("format = 1\nid = \"imported-") + info->id + "\"\nname = \"" + info->name +
                    "\"\nversion = \"1\"\nauthor = \"RecompLauncher\"\n"
                    "description = \"Custom characters of Guitar Hero World Tour: Definitive Edition, imported from the "
                    "player's own mods.\"\ntitle_id = \"41560883\"\n"
              : std::string("format = 1\nid = \"imported-") + info->id + "\"\nname = \"" + info->name + ": " +
                    what_name + "\"\nversion = \"1\"\nauthor = \"RecompLauncher\"\n"
                    "description = \"" + what_text + " imported from the player's own copy of " + info->name +
                    ".\"\ntitle_id = \"41560883\"\n";
      WriteFile(work / "mod.toml", toml);
      // The importers' versions it was made with (import_versions.h): the kinds it brought.
      std::vector<ImportKind> kinds;
      if (result.characters > 0) kinds.push_back(ImportKind::kCharacters);
      if (result.instruments > 0) kinds.push_back(ImportKind::kInstruments);
      if (result.venues > 0) kinds.push_back(ImportKind::kVenues);
      if (result.highways > 0) kinds.push_back(ImportKind::kHighways);
      WriteImportVersions(work, game, kinds);
      // The old pack out of the way first (renamed, as mod_packs.cpp removes one), then the new one in its place.
      if (std::filesystem::exists(pack_dir)) {
        const std::filesystem::path old = parent / (".removing " + Utf8(pack_dir.filename()));
        std::filesystem::remove_all(old, ec);
        std::filesystem::rename(pack_dir, old);
        std::filesystem::remove_all(old, ec);
      }
      std::filesystem::rename(work, pack_dir);
    } else {
      std::filesystem::remove_all(work, ec);
    }
    if (songs) {
      // The old songs out of the way first, then the new ones in their place.
      if (std::filesystem::exists(songs_dir)) {
        const std::filesystem::path old = what.songs_folder.parent_path() / (".removing " + SongFolderName(game));
        std::filesystem::remove_all(old, ec);
        std::filesystem::rename(songs_dir, old);
        std::filesystem::remove_all(old, ec);
      }
      if (result.songs > 0) WriteImportVersions(songs_work, game, std::array{ImportKind::kSongs});
      std::filesystem::create_directories(what.songs_folder);
      std::filesystem::rename(songs_work, songs_dir);
    }
    result.ok = true;
    // The highways' pictures the pack had before and this import did not write again (another language's names,
    // the tick off) out of the gallery, but those another pack lists.
    RemoveHighwayPictures(old_highways, parent, pack_dir, result.highway_files);
  } catch (const std::exception& e) {
    result.ok = false;
    result.error = e.what();
    std::filesystem::remove_all(work, ec);
    if (songs) std::filesystem::remove_all(songs_work, ec);
    result.songs = 0;
    // The pictures this import wrote, but those the pack there had or another pack lists.
    RemoveHighwayPictures(result.highway_files, parent, pack_dir, old_highways);
    result.highway_files.clear();
    result.highways = 0;
  }
  return result;
}

}  // namespace launcher
