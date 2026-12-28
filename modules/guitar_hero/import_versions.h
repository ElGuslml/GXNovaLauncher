// The importers' versions (Gustavo, 2026-12-20: "hay que versionar los
// importadores de cada uno de los juegos, así cuando haya cambios el usuario sepa que hay y tiene que reimportar"): a
// number per source game and kind (characters, instruments, venues, highways, songs), raised with each change of an
// importer that what was imported before only gets by importing again. What an import writes records the numbers it was
// made with, in kImportVersionsFile beside the pack's mod.toml and in the imported songs' folder; one without a record
// (made before this) counts as version 1. DLC > Import, the DLC tab and its Import section mark a game with a kind
// below its number.
//
// Raise a kind here (kBumps, import_versions.cpp) in the change that needs it, with what it brings the player (ImportNews
// and its text: PLAY's notice says it, page_import_notice.cpp), and say in CHANGELOG.md to import that game's kind again.

#pragma once

#include <filesystem>
#include <map>
#include <span>
#include <string>

#include "character_import.h"

namespace launcher {

enum class ImportKind { kCharacters, kInstruments, kVenues, kHighways, kSongs };
// The kind's name in the record and in the Import page's kinds ("characters", ...).
const char* ImportKindName(ImportKind kind);

int ImporterVersion(SourceGame game, ImportKind kind);

// What a kind's last change brings, for PLAY's notice (GuitarHeroTexts::in_news, in this order).
enum class ImportNews { kNone, kDrill, kHair, kModSize, kStageLights, kGuestShows, kRoundCameras, kGh5Outfits, kLongHair, kEyes, kCount };
ImportNews NewsOf(SourceGame game, ImportKind kind);

constexpr const char* kImportVersionsFile = "import_versions.txt";
// The record of what was just imported into `folder` (a pack's or the songs'): each kind at its version now.
void WriteImportVersions(const std::filesystem::path& folder, SourceGame game, std::span<const ImportKind> kinds);
// A folder's record: kind name -> version; empty when it has none.
std::map<std::string, int> ReadImportVersions(const std::filesystem::path& folder);
// Whether `recorded` (ReadImportVersions) has `kind` below its version now (1 when it is not in the record).
bool ImportOutdated(const std::map<std::string, int>& recorded, SourceGame game, ImportKind kind);

}  // namespace launcher
