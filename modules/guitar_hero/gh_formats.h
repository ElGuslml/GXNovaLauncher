// Neversoft's Guitar Hero files the characters' importer reads and writes (character_import.cpp): name keys, the
// packed archives of GH III / World Tour-era and GH5-era games (.pak.xen, .pab.xen, CHNK chunks of raw deflate) and
// Warriors of Rock's archive of our own. Our own reading of the formats; nothing of the
// games is in the launcher.

#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <ostream>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace gh {

// A name's key in the files: the CRC-32 of its lower-case bytes without the final inversion.
uint32_t Key(std::string_view name);

// Big-endian reads and writes (the files' order).
uint32_t BE32(std::span<const uint8_t> b, size_t at);
uint16_t BE16(std::span<const uint8_t> b, size_t at);
float BEF(std::span<const uint8_t> b, size_t at);
void PutBE32(std::vector<uint8_t>& b, size_t at, uint32_t v);
void AppendBE32(std::vector<uint8_t>& b, uint32_t v);
void PutBEF(std::vector<uint8_t>& b, size_t at, float v);
inline size_t Align(size_t x, size_t n) { return (x + n - 1) & ~(n - 1); }

// A pak's contents inflated: CHNK chunks one after another, or the whole file in raw deflate (GH III's), or the
// bytes as they are when neither.
std::vector<uint8_t> Inflate(std::span<const uint8_t> data);
// A raw deflate stream inflated; empty when it is damaged.
std::vector<uint8_t> InflateRaw(std::span<const uint8_t> data);
// Raw deflate (stb_image_write's compressor), for our archive's chunks.
std::vector<uint8_t> Deflate(std::span<const uint8_t> data);
// A World Tour-era file's own wrapping undone: "GZ" (its size at 4, raw deflate from 0x10: GH Metallica's skins and
// textures) or "LZSS" (its size at 4, Okumura's LZSS from 8, a 4 KB window: its skeletons); else the bytes as they
// are.
std::vector<uint8_t> Unwrap(std::span<const uint8_t> data);

// A texture of a .tex dictionary (FACECAA7, a version and a count of 16 bits each, the table's offset; 40-byte
// entries: the key at +4, the D3D header's offset at +28, the data's size at +32 and offset at +36; the Xenos fetch
// constant 28 bytes into that header) by its key, as RGBA (mip 0): untiled as Xenia's texture_util::GetTiledOffset2D
// does, DXT1/3/5, 8888, 8_8 and 8 decoded, then swizzled; empty when it is not there or another format (the launcher's
// highway preview, and Mods > Import's highways, highway_import.h).
struct Image {
  std::vector<uint8_t> rgba;
  int width = 0;
  int height = 0;
  bool mips = false;  // the file has smaller copies of it too
};
Image DecodeTexture(std::span<const uint8_t> texture, uint32_t key);
// Decode the Xbox 360 disc's full-screen background art (UI_IMAGES/LOADING/ingame_loading.img.xen) from an extracted
// game `assets/data` directory as RGBA (equivalent to PS3 XMB PIC1.PNG); returns an empty Image if absent or unreadable.
Image LoadDiscBackgroundImage(const std::filesystem::path& assets_data_dir);
// Extract the official Xbox 360 NXE dashboard background (`nxebg.jpg`) from `assets/nxeart` (PIRS/STFS container —
// the exact Xbox 360 equivalent of PS3 XMB PIC1.PNG). Returns raw JPEG bytes, or empty if absent.
std::vector<uint8_t> LoadNxeBackgroundJpeg(const std::filesystem::path& assets_dir);
// A volume of one channel of 8 bits from the same dictionary (the engine's noise), by rows and then layers; empty when it
// is not there or another kind.
struct Volume {
  std::vector<uint8_t> values;
  int width = 0;
  int height = 0;
  int depth = 0;
};
Volume DecodeVolume(std::span<const uint8_t> texture, uint32_t key);
// The picture as a PNG file in memory (stb_image_write's), without its alpha when `opaque`; empty if it fails.
std::vector<uint8_t> EncodePng(const Image& image, bool opaque);

// An inflated pak's 32-byte entries, up to ".last": their kind (the extension's key), their file's place (from the
// entry's own place) and size, their full path's key (models\talent\name.skin) and their short name's key.
struct PakEntry {
  uint32_t kind = 0;
  size_t at = 0;
  size_t size = 0;
  uint32_t full = 0;
  uint32_t name = 0;
};
std::vector<PakEntry> PakEntries(std::span<const uint8_t> pak);

// Warriors of Rock's archives (pak\archive\<name>.pak.xen, an index of 32-byte entries keyed by the file's full path,
// and its .pab.xen of CHNK chunks): a file by its path, inflated; empty when not there.
class ArchiveReader {
 public:
  bool Open(const std::filesystem::path& index, const std::filesystem::path& data);
  std::optional<std::vector<uint8_t>> Read(std::string_view path) const;
  // The same by its path's key (anim_loops' files: the animation's name's).
  std::optional<std::vector<uint8_t>> ReadKey(uint32_t full) const;

 private:
  std::vector<uint8_t> index_;
  std::filesystem::path data_;
};

// Our archive in WoR's format, as cas_pieces is laid out: each file in CHNK chunks of 512 KB, raw deflate, each
// chunk 0x80 bytes of header and padded to 0x800 (the .pab, written to `data` as the files come); the index's entries
// in the files' order, ".last", then zeros to 4 KB.
class ArchiveWriter {
 public:
  explicit ArchiveWriter(std::ostream& data) : data_(data) {}
  void Add(std::string_view path, std::span<const uint8_t> file);
  // A file by its path's key and its kind's key (a GH5 body's node array: a .qb path, the kind .mqb).
  void AddKeyed(uint32_t full, uint32_t kind, std::span<const uint8_t> file);
  std::vector<uint8_t> Index() const;
  size_t count() const { return entries_.size() / 32; }
  uint64_t data_size() const { return size_; }

 private:
  std::vector<uint8_t> entries_;  // 32 bytes each
  std::ostream& data_;
  uint64_t size_ = 0;
};

}  // namespace gh
