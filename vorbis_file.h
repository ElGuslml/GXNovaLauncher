// An Ogg Vorbis file opened for stb_vorbis (vorbis.cpp): a file of its own, or parts of a bigger one read as one (a
// song's audio inside a Rock Band package, rockband_import.h).

#pragma once

#include <cstdint>
#include <filesystem>
#include <vector>

struct stb_vorbis;

namespace launcher {

// A part of a file: where it starts and its length, in bytes.
struct FilePart {
  uint64_t offset = 0, size = 0;
};

// The decoder of `path`'s parts, in their order (none: the whole file); null when it is not Ogg Vorbis. Closed with
// stb_vorbis_close.
stb_vorbis* OpenVorbis(const std::filesystem::path& path, const std::vector<FilePart>& parts = {});

}  // namespace launcher
