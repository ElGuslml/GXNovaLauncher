// gh_import: the DLC page (Import, the DLC folder and the merged content index) from the command line. The same importers
// (modules/guitar_hero/character_import.h), the same folders, and the pack switched on as the launcher does.

#include "character_import.h"
#include "dlc.h"
#include "dlc_index.h"
#include "import_versions.h"
#include "iso.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

// The importers' pictures and inflating; the launcher's window has this in a file of its own.
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Weverything"
#endif
#define STB_IMAGE_IMPLEMENTATION
#include <stb_image.h>
#if defined(__clang__)
#pragma clang diagnostic pop
#endif

namespace fs = std::filesystem;
using namespace launcher;

namespace {

int Usage() {
  std::printf(
      "Usage: gh_import <disc image or game folder> --game-data <folder> --userdata <folder> [options]\n"
      "       gh_import --dlc <folder> --game-data <folder> --userdata <folder>\n"
      "       gh_import --index --game-data <folder> --userdata <folder>\n"
      "\n"
      "  --game-data <folder>  Warriors of Rock's own files (the folder with default.xex)\n"
      "  --userdata <folder>   the userdata folder next to the game's program\n"
      "  --game <id>           the game to import, when it is not told apart by itself\n"
      "  --only <kinds>        characters,instruments,venues,highways,songs (default: all)\n"
      "  --language <id>       the names' language: 1 English, 3 German, 4 French, 5 Spanish, 6 Italian\n"
      "  --dlc <folder>        the folder of Xbox 360 DLC packages, which the game reads where they are\n"
      "  --index               make the songs' index again (after a change of the imports or the DLC by hand)\n"
      "  --check               only say which game it is\n"
      "\n"
      "Games:");
  for (const SourceGameInfo& g : SourceGames()) {
    if (g.game != SourceGame::kGhwtde) std::printf(" %s", g.id);
  }
  std::printf("\n");
  return 2;
}

// Adds the pack to Mods/enabled.txt, a folder a line, unless it is there.
bool SwitchOn(const fs::path& mods, const std::string& pack) {
  const fs::path list = mods / "enabled.txt";
  std::string text;
  if (std::ifstream in(list, std::ios::binary); in) {
    for (std::string line; std::getline(in, line);) {
      while (!line.empty() && (line.back() == '\r' || line.back() == ' ')) line.pop_back();
      if (line == pack) return true;
      text += line + "\n";
    }
    if (in.bad()) return false;
  }
  text += pack + "\n";
  const fs::path written = mods / "enabled.txt.tmp";
  {
    std::ofstream out(written, std::ios::binary | std::ios::trunc);
    out << text;
    out.close();
    if (!out) return false;
  }
  std::error_code ec;
  fs::rename(written, list, ec);
  return !ec;
}

// The game loads one content index only, so every import's and package's songs go into one (dlc_index.h). The launcher
// does it at each Play; here, after each change.
bool MakeIndex(const fs::path& exe_dir, const fs::path& game_data) {
  const DlcIndexResult r = BuildDlcIndex(exe_dir, game_data);
  std::printf("Songs' index: %s\n", r.summary.c_str());
  for (const std::string& note : r.notes) std::printf("  %s\n", note.c_str());
  return r.state != DlcIndexResult::State::kFailed && r.state != DlcIndexResult::State::kTooLarge;
}

int ChooseDlc(const fs::path& exe_dir, const fs::path& folder) {
  std::error_code ec;
  if (!fs::is_directory(folder, ec)) {
    std::fprintf(stderr, "%s is not a folder\n", folder.c_str());
    return 1;
  }
  SetDlcLibraryFolder(exe_dir, fs::canonical(folder));
  const DlcLibrary library = ScanDlcLibrary(exe_dir);
  for (const LibraryDlc& p : library.packages) {
    std::printf("  %s %s%s\n", p.on ? "on " : "off", p.display_name.c_str(),
                !p.fits ? " (the game does not read it)" : p.covered ? " (its songs are imported already)" : "");
  }
  std::printf("%zu packages\n", library.packages.size());
  return library.packages.empty() ? 1 : 0;
}

}  // namespace

int main(int argc, char** argv) {
  fs::path source, game_data, userdata, dlc;
  std::string game_id, only;
  ImportTexts texts;
  bool check = false, index = false;
  for (int i = 1; i < argc; ++i) {
    const std::string a = argv[i];
    const bool more = i + 1 < argc;
    if (a == "--game-data" && more) game_data = argv[++i];
    else if (a == "--userdata" && more) userdata = argv[++i];
    else if (a == "--game" && more) game_id = argv[++i];
    else if (a == "--only" && more) only = argv[++i];
    else if (a == "--language" && more) texts.language = uint32_t(std::strtoul(argv[++i], nullptr, 10));
    else if (a == "--check") check = true;
    else if (a == "--dlc" && more) dlc = argv[++i];
    else if (a == "--index") index = true;
    else if (a.rfind("--", 0) != 0 && source.empty()) source = a;
    else return Usage();
  }
  std::error_code ec;
  if (!userdata.empty()) {
    userdata = fs::absolute(userdata, ec);
    if (!userdata.has_filename()) userdata = userdata.parent_path();
    if (userdata.filename() != "userdata") {
      std::fprintf(stderr, "--userdata is the folder named userdata next to the game's program\n");
      return 1;
    }
  }
  const fs::path exe_dir = userdata.parent_path();
  if (index || !dlc.empty()) {
    if (!source.empty() || game_data.empty() || userdata.empty()) return Usage();
    if (!dlc.empty()) {
      if (const int failed = ChooseDlc(exe_dir, dlc)) return failed;
    }
    return MakeIndex(exe_dir, game_data) ? 0 : 1;
  }
  if (source.empty() || (!check && (game_data.empty() || userdata.empty()))) return Usage();

  ImportWhat what;
  if (!only.empty()) {
    what.characters = what.instruments = what.venues = what.highways = what.songs = false;
    for (size_t at = 0; at <= only.size();) {
      const size_t end = std::min(only.find(',', at), only.size());
      const std::string kind = only.substr(at, end - at);
      if (kind == "characters") what.characters = true;
      else if (kind == "instruments") what.instruments = true;
      else if (kind == "venues") what.venues = true;
      else if (kind == "highways") what.highways = true;
      else if (kind == "songs") what.songs = true;
      else return Usage();
      at = end + 1;
    }
  }

  if (!fs::exists(source, ec)) {
    std::fprintf(stderr, "%s does not exist\n", source.c_str());
    return 1;
  }
  const auto files = fs::is_regular_file(source, ec) ? DiscSource(source) : FolderSource(source);
  // The games of one engine hold the same files (GH Metallica, Van Halen and Smash Hits): the executable's title ID
  // tells them apart. Without a known one (another region's), the files alone.
  uint32_t title_id = 0;
  if (files) {
    if (const auto xex = files->Read("default.xex")) title_id = iso::XexTitleId(*xex);
  }
  bool known = false;
  for (const SourceGameInfo& g : SourceGames()) known |= title_id && g.title_id == title_id;
  std::vector<const SourceGameInfo*> found;
  for (const SourceGameInfo& g : SourceGames()) {
    if (g.game == SourceGame::kGhwtde) continue;  // a folder of mods, not a game
    if (known && g.title_id != title_id) continue;
    if ((game_id.empty() || game_id == g.id) && files && HasGame(*files, g.game)) found.push_back(&g);
  }
  for (const SourceGameInfo* g : found) std::printf("%s (%s), title ID %08X\n", g->name, g->id, title_id);
  if (found.empty()) {
    std::fprintf(stderr, "%s is none of the games this imports (an Xbox 360 disc image, or its files)\n", source.c_str());
    return 1;
  }
  if (check) return 0;
  if (found.size() > 1) {
    std::fprintf(stderr, "It looks like more than one game: choose it with --game\n");
    return 1;
  }

  const SourceGameInfo& info = *found.front();
  const fs::path archives = game_data / "data" / "pak" / "archive";
  if (!fs::is_directory(archives, ec)) {
    std::fprintf(stderr, "%s is not there: --game-data is not Warriors of Rock's folder\n", archives.c_str());
    return 1;
  }
  const fs::path mods = userdata / "Mods", pack = PackFolderName(info.game);
  what.highway_folder = userdata / "Highways";
  what.songs_folder = userdata / "0000000000000000" / "41560883" / "00000002";
  fs::create_directories(mods, ec);

  const auto start = std::chrono::steady_clock::now();
  const ImportResult r = ImportCharacters(
      info.game, *files, archives, mods / pack, texts,
      [last = -1](int done, int total) mutable {
        const int percent = total ? done * 100 / total : 0;
        if (percent / 5 != last / 5 || last < 0) std::printf("  %d %%\n", percent), std::fflush(stdout);
        last = percent;
      },
      nullptr, what);
  const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
  for (const std::string& s : r.skipped) std::printf("  left out: %s\n", s.c_str());
  if (!r.ok) {
    std::fprintf(stderr, "Not imported after %.0f s: %s\n", seconds, r.error.c_str());
    return 1;
  }
  std::printf("Imported in %.0f s: %d characters, %d instrument parts, %d venues, %d highways, %d songs (%.0f MB)\n",
              seconds, r.characters, r.instruments, r.venues, r.highways, r.songs, double(r.bytes) / 1e6);
  if (fs::is_directory(mods / pack / "files", ec) && !SwitchOn(mods, pack.string())) {
    std::fprintf(stderr, "Imported, but Mods/enabled.txt could not be written: the pack is off\n");
    return 1;
  }
  return MakeIndex(exe_dir, game_data) ? 0 : 1;
}
