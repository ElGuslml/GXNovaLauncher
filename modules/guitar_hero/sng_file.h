// A .sng file: a Clone Hero song in one file (https://github.com/mdsitton/SngFileFormat), its song.ini's lines and its
// files, each read where it is (span_file.h).

#pragma once

#include <filesystem>
#include <map>
#include <optional>
#include <string>

#include "span_file.h"

namespace launcher {

struct SngFile {
  std::map<std::string, std::string> metadata;  // song.ini's: the keys in lower case
  std::map<std::string, FileSpan> files;        // by name, in lower case
};

// Nothing when it is damaged or not one.
std::optional<SngFile> ReadSng(const std::filesystem::path& path);

}  // namespace launcher
