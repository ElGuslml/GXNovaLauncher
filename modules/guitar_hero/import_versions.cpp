// import_versions.h

#include "import_versions.h"

#include <algorithm>
#include <cstdlib>
#include <fstream>
#include <sstream>

namespace launcher {

namespace {

// Each change that needs a new import: the game, the kind and the version it brought. Version 1 is every importer as
// GXNova 4.0.0 shipped it (GHWoR: Ultimate Edition 2.0.0).
struct Bump {
  SourceGame game;
  ImportKind kind;
  int version;
};
constexpr Bump kBumps[] = {
    // Eddie's drill in Intruder / (Oh) Pretty Woman as a microphone part for whoever plays guitar, its [song_prop].
    {SourceGame::kGhvh, ImportKind::kInstruments, 2},
    // The hair no longer hangs from bones that some singers' animations throw off the head (Ozzy's in Crazy Train, a
    // singer's in Tuesday's Gone), and a beard (Zakk Wylde's) or a dreadlock (Rob Trujillo's) is held where it touches
    // the face. World Tour's 2 and 3 were steps on the way, never released.
    {SourceGame::kGhwt, ImportKind::kCharacters, 4},
    {SourceGame::kGhm, ImportKind::kCharacters, 3},
    // The stage's spotlights and the band's shadows, which the venues of World Tour's era were imported without.
    {SourceGame::kGhwt, ImportKind::kVenues, 2},
    {SourceGame::kGhm, ImportKind::kVenues, 2},
    {SourceGame::kGhvh, ImportKind::kVenues, 2},
    {SourceGame::kGhsh, ImportKind::kVenues, 2},
};

}  // namespace

const char* ImportKindName(ImportKind kind) {
  switch (kind) {
    case ImportKind::kCharacters: return "characters";
    case ImportKind::kInstruments: return "instruments";
    case ImportKind::kVenues: return "venues";
    case ImportKind::kHighways: return "highways";
    case ImportKind::kSongs: return "songs";
  }
  return "";
}

int ImporterVersion(SourceGame game, ImportKind kind) {
  int version = 1;
  for (const Bump& b : kBumps) {
    if (b.game == game && b.kind == kind) version = std::max(version, b.version);
  }
  return version;
}

void WriteImportVersions(const std::filesystem::path& folder, SourceGame game, std::span<const ImportKind> kinds) {
  if (kinds.empty()) return;
  std::ofstream f(folder / kImportVersionsFile, std::ios::binary | std::ios::trunc);
  f << "# What this launcher's importers' versions were when it was imported (GXNova; DLC > Import says when a newer one\n"
       "# has something for it).\n";
  for (ImportKind kind : kinds) f << ImportKindName(kind) << "=" << ImporterVersion(game, kind) << "\n";
}

std::map<std::string, int> ReadImportVersions(const std::filesystem::path& folder) {
  std::map<std::string, int> out;
  std::ifstream f(folder / kImportVersionsFile, std::ios::binary);
  if (!f) return out;
  std::string line;
  while (std::getline(f, line)) {
    if (!line.empty() && line.back() == '\r') line.pop_back();
    const size_t eq = line.find('=');
    if (line.empty() || line[0] == '#' || eq == std::string::npos) continue;
    const int version = std::atoi(line.c_str() + eq + 1);
    if (version > 0) out[line.substr(0, eq)] = version;
  }
  return out;
}

bool ImportOutdated(const std::map<std::string, int>& recorded, SourceGame game, ImportKind kind) {
  const auto it = recorded.find(ImportKindName(kind));
  return (it == recorded.end() ? 1 : it->second) < ImporterVersion(game, kind);
}

}  // namespace launcher
