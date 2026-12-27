// gh_formats.h. The layouts are those of our Python prototype (pak.py, build_archive.py, build_test_pack.py), which
// these follow.

#include "gh_formats.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <fstream>

// stb_image's zlib decoder is compiled in zip.cpp; stb_image_write here, static, only its compressor used.
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#define STBI_WRITE_NO_STDIO
#if defined(__clang__)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#pragma clang diagnostic ignored "-Wmissing-field-initializers"
#pragma clang diagnostic ignored "-Wsign-compare"
#endif
#include <stb_image_write.h>
#if defined(__clang__)
#pragma clang diagnostic pop
#endif

#include <stb_image.h>

namespace gh {
namespace {

const uint32_t* CrcTable() {
  static const auto table = [] {
    std::vector<uint32_t> t(256);
    for (uint32_t i = 0; i < 256; ++i) {
      uint32_t c = i;
      for (int k = 0; k < 8; ++k) c = (c & 1) ? (c >> 1) ^ 0xEDB88320u : c >> 1;
      t[i] = c;
    }
    return t;
  }();
  return table.data();
}

constexpr size_t kChunk = 0x80000;
constexpr uint32_t kLastWords[2] = {0x897ABB4A, 0x6AF98ED1};  // ".last"'s two words, as cas_pieces.pak has them

}  // namespace

std::vector<uint8_t> InflateRaw(std::span<const uint8_t> data) {
  int length = 0;
  char* out = stbi_zlib_decode_noheader_malloc(reinterpret_cast<const char*>(data.data()), int(data.size()), &length);
  if (!out) return {};
  std::vector<uint8_t> v(reinterpret_cast<uint8_t*>(out), reinterpret_cast<uint8_t*>(out) + length);
  std::free(out);
  return v;
}

uint32_t Key(std::string_view name) {
  const uint32_t* t = CrcTable();
  uint32_t crc = 0xFFFFFFFF;
  for (char c : name) {
    const uint8_t b = uint8_t(c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c);
    crc = t[(crc ^ b) & 0xFF] ^ (crc >> 8);
  }
  return crc;
}

uint32_t BE32(std::span<const uint8_t> b, size_t at) {
  if (at + 4 > b.size()) return 0;
  return uint32_t(b[at]) << 24 | uint32_t(b[at + 1]) << 16 | uint32_t(b[at + 2]) << 8 | b[at + 3];
}
uint16_t BE16(std::span<const uint8_t> b, size_t at) {
  if (at + 2 > b.size()) return 0;
  return uint16_t(b[at] << 8 | b[at + 1]);
}
float BEF(std::span<const uint8_t> b, size_t at) {
  const uint32_t v = BE32(b, at);
  float f;
  std::memcpy(&f, &v, 4);
  return f;
}
void PutBE32(std::vector<uint8_t>& b, size_t at, uint32_t v) {
  for (int i = 0; i < 4; ++i) b[at + i] = uint8_t(v >> (8 * (3 - i)));
}
void AppendBE32(std::vector<uint8_t>& b, uint32_t v) {
  for (int i = 3; i >= 0; --i) b.push_back(uint8_t(v >> (8 * i)));
}
void PutBEF(std::vector<uint8_t>& b, size_t at, float v) {
  uint32_t u;
  std::memcpy(&u, &v, 4);
  PutBE32(b, at, u);
}

std::vector<uint8_t> Inflate(std::span<const uint8_t> data) {
  if (data.size() < 4 || std::memcmp(data.data(), "CHNK", 4) != 0) {
    std::vector<uint8_t> out = InflateRaw(data);
    if (out.size() > data.size()) return out;
    return std::vector<uint8_t>(data.begin(), data.end());
  }
  std::vector<uint8_t> out;
  size_t at = 0;
  while (at + 32 <= data.size() && std::memcmp(data.data() + at, "CHNK", 4) == 0) {
    const uint32_t header = BE32(data, at + 4), size = BE32(data, at + 8), next = BE32(data, at + 12);
    if (at + header + size > data.size()) break;
    const std::vector<uint8_t> part = InflateRaw(data.subspan(at + header, size));
    out.insert(out.end(), part.begin(), part.end());
    if (next == 0 || next == 0xFFFFFFFF) break;
    at += next;
  }
  return out;
}

std::vector<uint8_t> Deflate(std::span<const uint8_t> data) {
  int length = 0;
  unsigned char* z =
      stbi_zlib_compress(const_cast<unsigned char*>(data.data()), int(data.size()), &length, /*quality=*/8);
  if (!z) return {};
  // zlib's 2-byte header and 4-byte Adler-32 off: raw deflate, as the games' chunks hold.
  std::vector<uint8_t> out;
  if (length > 6) out.assign(z + 2, z + length - 4);
  STBIW_FREE(z);
  return out;
}

std::vector<uint8_t> Unwrap(std::span<const uint8_t> data) {
  if (data.size() >= 0x10 && data[0] == 'G' && data[1] == 'Z') {
    return InflateRaw(data.subspan(0x10));
  }
  if (data.size() >= 8 && std::memcmp(data.data(), "LZSS", 4) == 0) {
    const size_t size = BE32(data, 4);
    std::vector<uint8_t> out;
    out.reserve(size);
    // The window starts filled with spaces, as the game's own LZSS decoder fills it (Okumura's LZSS): a reference into
    // it before 4078 bytes are written reads 0x20.
    uint8_t window[4096];
    std::memset(window, 0x20, sizeof(window));
    size_t r = 4096 - 18, i = 8;
    uint32_t flags = 0;
    while (out.size() < size && i < data.size()) {
      flags >>= 1;
      if (!(flags & 0x100)) {
        flags = data[i++] | 0xFF00;
        if (i >= data.size()) break;
      }
      if (flags & 1) {
        const uint8_t c = data[i++];
        out.push_back(c);
        window[r] = c;
        r = (r + 1) & 4095;
      } else {
        if (i + 1 >= data.size()) break;
        const uint8_t lo = data[i], hi = data[i + 1];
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
    out.resize(std::min(out.size(), size));
    return out;
  }
  return std::vector<uint8_t>(data.begin(), data.end());
}

std::vector<PakEntry> PakEntries(std::span<const uint8_t> pak) {
  std::vector<PakEntry> out;
  const uint32_t last = Key(".last");
  for (size_t i = 0; i + 32 <= pak.size(); i += 32) {
    const uint32_t kind = BE32(pak, i);
    PakEntry e;
    e.kind = kind;
    e.at = i + BE32(pak, i + 4);
    e.size = BE32(pak, i + 8);
    e.full = BE32(pak, i + 16);
    e.name = BE32(pak, i + 20);
    if (kind == last || kind == 0) break;
    if (e.at + e.size <= pak.size()) out.push_back(e);
  }
  return out;
}

bool ArchiveReader::Open(const std::filesystem::path& index, const std::filesystem::path& data) {
  std::ifstream f(index, std::ios::binary);
  if (!f) return false;
  index_.assign(std::istreambuf_iterator<char>(f), std::istreambuf_iterator<char>());
  data_ = data;
  return !index_.empty() && std::filesystem::exists(data_);
}

std::optional<std::vector<uint8_t>> ArchiveReader::Read(std::string_view path) const { return ReadKey(Key(path)); }

std::optional<std::vector<uint8_t>> ArchiveReader::ReadKey(uint32_t want) const {
  for (size_t i = 0; i + 32 <= index_.size(); i += 32) {
    if (BE32(index_, i + 16) != want) continue;
    const uint32_t off = BE32(index_, i + 4), size = BE32(index_, i + 8), full = BE32(index_, i + 12);
    std::ifstream f(data_, std::ios::binary);
    std::vector<uint8_t> raw(size);
    if (!f.seekg(off) || !f.read(reinterpret_cast<char*>(raw.data()), size)) return std::nullopt;
    std::vector<uint8_t> out = Inflate(raw);
    if (out.size() > full) out.resize(full);
    return out;
  }
  return std::nullopt;
}

void ArchiveWriter::Add(std::string_view path, std::span<const uint8_t> file) {
  // The extension with its dot, as the games key a file's kind.
  const size_t dot = path.find_last_of('.');
  const size_t slash = path.find_last_of("\\/");
  const std::string_view ext =
      dot != std::string_view::npos && (slash == std::string_view::npos || dot > slash) ? path.substr(dot) : "";
  AddKeyed(Key(path), Key(ext), file);
}

void ArchiveWriter::AddKeyed(uint32_t full, uint32_t kind, std::span<const uint8_t> file) {
  struct Part {
    std::vector<uint8_t> z;
    size_t size, place;
  };
  std::vector<Part> parts;
  for (size_t place = 0; place < file.size(); place += kChunk) {
    const auto piece = file.subspan(place, std::min(kChunk, file.size() - place));
    parts.push_back({Deflate(piece), piece.size(), place});
  }
  std::vector<size_t> disks;
  for (const Part& p : parts) disks.push_back(Align(0x80 + p.z.size(), 0x800));
  const uint64_t off = size_;
  std::vector<uint8_t> blob;
  for (size_t i = 0; i < parts.size(); ++i) {
    const bool last = i + 1 == parts.size();
    const size_t h = blob.size();
    blob.resize(h + 0x80, 0);
    std::memcpy(blob.data() + h, "CHNK", 4);
    PutBE32(blob, h + 4, 0x80);
    PutBE32(blob, h + 8, uint32_t(parts[i].z.size()));
    PutBE32(blob, h + 12, last ? 0xFFFFFFFF : uint32_t(disks[i]));
    PutBE32(blob, h + 16, last ? 0 : uint32_t(disks[i + 1]));
    PutBE32(blob, h + 20, uint32_t(parts[i].size));
    PutBE32(blob, h + 24, uint32_t(parts[i].place));
    blob.insert(blob.end(), parts[i].z.begin(), parts[i].z.end());
    blob.resize(Align(blob.size(), 0x800), 0);
  }
  data_.write(reinterpret_cast<const char*>(blob.data()), std::streamsize(blob.size()));
  size_ += blob.size();
  const size_t e = entries_.size();
  entries_.resize(e + 32, 0);
  PutBE32(entries_, e, kind);
  PutBE32(entries_, e + 4, uint32_t(off));
  PutBE32(entries_, e + 8, uint32_t(blob.size()));
  PutBE32(entries_, e + 12, uint32_t(file.size()));
  PutBE32(entries_, e + 16, full);
  PutBE32(entries_, e + 20, uint32_t(parts.size()));
  PutBE32(entries_, e + 24, uint32_t(parts.size() > 1 ? disks[0] : blob.size()));
  PutBE32(entries_, e + 28, 0x200);
}

std::vector<uint8_t> ArchiveWriter::Index() const {
  std::vector<uint8_t> idx = entries_;
  const size_t e = idx.size();
  idx.resize(e + 32, 0);
  PutBE32(idx, e, Key(".last"));
  PutBE32(idx, e + 4, uint32_t(size_));
  PutBE32(idx, e + 16, kLastWords[0]);
  PutBE32(idx, e + 20, kLastWords[1]);
  idx.resize(Align(idx.size(), 0x1000), 0);
  return idx;
}


namespace {

uint32_t P32(const uint8_t* p) { return uint32_t(p[0]) << 24 | uint32_t(p[1]) << 16 | uint32_t(p[2]) << 8 | p[3]; }
uint16_t P16(const uint8_t* p) { return uint16_t(p[0] << 8 | p[1]); }

uint32_t TiledOffset2D(uint32_t x, uint32_t y, uint32_t pitch, uint32_t bpb_log2) {
  pitch = (pitch + 31) & ~31u;
  const uint32_t macro = ((x >> 5) + (y >> 5) * (pitch >> 5)) << (bpb_log2 + 7);
  const uint32_t micro = ((x & 7) + ((y & 0xE) << 2)) << bpb_log2;
  const uint32_t offset = macro + ((micro & ~0xFu) << 1) + (micro & 0xF) + ((y & 1) << 4);
  return ((offset & ~0x1FFu) << 3) + ((y & 16) << 7) + ((offset & 0x1C0) << 2) +
         (((((y & 8) >> 2) + (x >> 3)) & 3) << 6) + (offset & 0x3F);
}

// The same of a volume of one byte a value, `x`, `y` and `z` under 32 (Xenia's texture_util::GetTiledOffset3D).
uint32_t TiledOffset3D(uint32_t x, uint32_t y, uint32_t z, uint32_t pitch, uint32_t height) {
  const uint32_t macro = ((x >> 5) + ((y >> 4) + (z >> 2) * (height >> 4)) * (pitch >> 5)) << 7;
  const uint32_t micro = (x & 7) + ((y & 6) << 2);
  const uint32_t outer = ((y >> 3) + (z >> 2)) & 1;
  const uint32_t bank = outer + ((((x >> 3) + (outer << 1)) & 3) << 1);
  const uint32_t offset = ((macro + (micro & ~15u)) << 1) + (micro & 15) + ((z & 3) << 6) + ((y & 1) << 4);
  uint32_t address = ((bank & 1) << 3) + ((offset >> 6) & 7);
  address = (address << 3) + (bank & ~1u);
  address = (address << 2) + (offset & ~511u);
  return (address << 3) + (offset & 63);
}

void Color565(uint16_t v, uint8_t* rgb) {
  rgb[0] = uint8_t(((v >> 11) & 31) * 255 / 31);
  rgb[1] = uint8_t(((v >> 5) & 63) * 255 / 63);
  rgb[2] = uint8_t((v & 31) * 255 / 31);
}

}  // namespace

Image DecodeTexture(std::span<const uint8_t> texture, uint32_t key) {
  const uint8_t* tex = texture.data();
  const size_t tex_size = texture.size();
  Image image;
  if (tex_size < 16 || P32(tex) != 0xFACECAA7) return image;
  const uint32_t count = P16(tex + 6), table = P32(tex + 8);
  for (uint32_t n = 0; n < count; ++n) {
    const size_t at = table + size_t(n) * 40;
    if (at + 40 > tex_size || P32(tex + at + 4) != key) continue;
    const uint32_t header = P32(tex + at + 28), data_at = P32(tex + at + 36);
    uint32_t size = P32(tex + at + 32);
    if (header + 28 + 24 > tex_size || data_at + uint64_t(size) > tex_size) return image;
    // A texture of size 0 has no memory of its own: a look's dictionary puts a small one inside another's mips (GH Van
    // Halen's drill bit, 47ACCD2D in eddiedrill.tex), so its blocks are read up to the file's end.
    if (size == 0) size = uint32_t(tex_size - data_at);
    const uint8_t* fetch = tex + header + 28;
    const uint32_t d0 = P32(fetch), d1 = P32(fetch + 4), d2 = P32(fetch + 8), d3 = P32(fetch + 12);
    const bool tiled = (d0 >> 31) & 1;
    const uint32_t pitch_texels = ((d0 >> 22) & 0x1FF) * 32;
    const uint32_t format = d1 & 0x3F, endian = (d1 >> 6) & 3;
    const int w = int(d2 & 0x1FFF) + 1, h = int((d2 >> 13) & 0x1FFF) + 1;
    const uint32_t swizzle = (d3 >> 1) & 0xFFF;
    int block = 1, bpb = 0;
    switch (format) {
      case 18: block = 4, bpb = 8; break;   // DXT1
      case 19:                               // DXT2/3
      case 20: block = 4, bpb = 16; break;  // DXT4/5
      case 6: bpb = 4; break;               // 8_8_8_8
      case 10: bpb = 2; break;              // 8_8
      case 2: bpb = 1; break;               // 8
      default: return image;
    }
    const uint32_t log2 = bpb == 1 ? 0 : bpb == 2 ? 1 : bpb == 4 ? 2 : bpb == 8 ? 3 : 4;
    const int bw = (w + block - 1) / block, bh = (h + block - 1) / block;
    const uint32_t pitch = std::max<uint32_t>(1, pitch_texels / uint32_t(block));
    const uint8_t* data = tex + data_at;
    // A picture of 16 texels or less on a side lies in its tile where the smaller copies would (the fetch constant's
    // packed_mips; Xenia's texture_util::GetPackedMipOffset): 16 texels in, across its short side.
    int in_x = 0, in_y = 0;
    if (tiled && (P32(fetch + 20) >> 11 & 1) && std::min(w, h) <= 16) (w > h ? in_y : in_x) = 16 / block;
    image.width = w;
    image.height = h;
    image.mips = (P32(fetch + 16) >> 6 & 15) != 0;
    image.rgba.assign(size_t(w) * h * 4, 0);
    uint8_t b[16];
    for (int by = 0; by < bh; ++by) {
      for (int bx = 0; bx < bw; ++bx) {
        const uint32_t off = tiled ? TiledOffset2D(uint32_t(bx + in_x), uint32_t(by + in_y), pitch, log2)
                                   : (uint32_t(by) * pitch + uint32_t(bx)) * uint32_t(bpb);
        if (off + uint32_t(bpb) > size) continue;
        std::memcpy(b, data + off, size_t(bpb));
        if (endian == 1) {
          for (int i = 0; i + 1 < bpb; i += 2) std::swap(b[i], b[i + 1]);
        } else if (endian == 2) {
          for (int i = 0; i + 3 < bpb; i += 4) std::swap(b[i], b[i + 3]), std::swap(b[i + 1], b[i + 2]);
        } else if (endian == 3) {
          for (int i = 0; i + 3 < bpb; i += 4) std::swap(b[i], b[i + 2]), std::swap(b[i + 1], b[i + 3]);
        }
        auto put = [&](int x, int y, const uint8_t* c) {
          if (x < w && y < h) std::memcpy(&image.rgba[(size_t(y) * w + x) * 4], c, 4);
        };
        if (block == 1) {
          uint8_t c[4] = {0, 0, 0, 255};
          for (int i = 0; i < bpb; ++i) c[i] = b[i];
          put(bx, by, c);
          continue;
        }
        const uint8_t* color = bpb == 16 ? b + 8 : b;
        const uint16_t c0 = uint16_t(color[0] | color[1] << 8), c1 = uint16_t(color[2] | color[3] << 8);
        const uint32_t bits = uint32_t(color[4]) | uint32_t(color[5]) << 8 | uint32_t(color[6]) << 16 |
                              uint32_t(color[7]) << 24;
        uint8_t palette[4][4];
        Color565(c0, palette[0]);
        Color565(c1, palette[1]);
        const bool four = c0 > c1 || bpb == 16;
        for (int k = 0; k < 3; ++k) {
          palette[2][k] = uint8_t(four ? (2 * palette[0][k] + palette[1][k]) / 3 : (palette[0][k] + palette[1][k]) / 2);
          palette[3][k] = uint8_t(four ? (palette[0][k] + 2 * palette[1][k]) / 3 : 0);
        }
        palette[0][3] = palette[1][3] = palette[2][3] = 255;
        palette[3][3] = four ? 255 : 0;
        uint8_t alphas[8];
        uint64_t alpha_bits = 0;
        if (format == 20) {
          alphas[0] = b[0];
          alphas[1] = b[1];
          for (int i = 0; i < 6; ++i) alpha_bits |= uint64_t(b[2 + i]) << (8 * i);
          if (b[0] > b[1]) {
            for (int i = 0; i < 6; ++i) alphas[2 + i] = uint8_t(((6 - i) * b[0] + (i + 1) * b[1]) / 7);
          } else {
            for (int i = 0; i < 4; ++i) alphas[2 + i] = uint8_t(((4 - i) * b[0] + (i + 1) * b[1]) / 5);
            alphas[6] = 0;
            alphas[7] = 255;
          }
        } else if (format == 19) {
          for (int i = 0; i < 8; ++i) alpha_bits |= uint64_t(b[i]) << (8 * i);
        }
        for (int k = 0; k < 16; ++k) {
          uint8_t c[4];
          std::memcpy(c, palette[(bits >> (2 * k)) & 3], 4);
          if (format == 20) c[3] = alphas[(alpha_bits >> (3 * k)) & 7];
          if (format == 19) c[3] = uint8_t(((alpha_bits >> (4 * k)) & 15) * 17);
          put(bx * 4 + k % 4, by * 4 + k / 4, c);
        }
      }
    }
    // The fetch constant's swizzle: each of RGBA from X, Y, Z, W, 0 or 1.
    if (swizzle != 0x688) {  // 0x688 = XYZW
      for (size_t i = 0; i < image.rgba.size(); i += 4) {
        const uint8_t in[6] = {image.rgba[i], image.rgba[i + 1], image.rgba[i + 2], image.rgba[i + 3], 0, 255};
        for (int c = 0; c < 4; ++c) {
          const uint32_t from = (swizzle >> (3 * c)) & 7;
          image.rgba[i + c] = in[from < 6 ? from : 4];
        }
      }
    }
    return image;
  }
  return image;
}

Volume DecodeVolume(std::span<const uint8_t> texture, uint32_t key) {
  const uint8_t* tex = texture.data();
  Volume volume;
  if (texture.size() < 16 || P32(tex) != 0xFACECAA7) return volume;
  const uint32_t count = P16(tex + 6), table = P32(tex + 8);
  for (uint32_t n = 0; n < count; ++n) {
    const size_t at = table + size_t(n) * 40;
    if (at + 40 > texture.size() || P32(tex + at + 4) != key) continue;
    const uint32_t header = P32(tex + at + 28), size = P32(tex + at + 32), data_at = P32(tex + at + 36);
    if (header + 28 + 24 > texture.size() || data_at + uint64_t(size) > texture.size()) return volume;
    const uint32_t d0 = P32(tex + header + 28), d1 = P32(tex + header + 32), d2 = P32(tex + header + 36);
    // The format 8, tiled, a volume of at most 32 a side.
    const uint32_t w = (d2 & 0x7FF) + 1, h = ((d2 >> 11) & 0x7FF) + 1, d = (d2 >> 22) + 1;
    if ((d1 & 0x3F) != 2 || !(d0 >> 31) || w > 32 || h > 32 || d > 32) return volume;
    volume.width = int(w);
    volume.height = int(h);
    volume.depth = int(d);
    volume.values.reserve(size_t(w) * h * d);
    for (uint32_t z = 0; z < d; ++z) {
      for (uint32_t y = 0; y < h; ++y) {
        for (uint32_t x = 0; x < w; ++x) {
          const uint32_t from = TiledOffset3D(x, y, z, 32, 32);
          volume.values.push_back(from < size ? tex[data_at + from] : 0);
        }
      }
    }
    return volume;
  }
  return volume;
}


Image LoadDiscBackgroundImage(const std::filesystem::path& assets_data_dir) {
  static constexpr const char* kCandidates[] = {
      "compressed/UI_IMAGES/LOADING/ingame_loading.img.xen",
      "UI_IMAGES/LOADING/ingame_loading.img.xen",
  };
  for (const char* rel : kCandidates) {
    std::error_code ec;
    const std::filesystem::path path = assets_data_dir / rel;
    if (!std::filesystem::is_regular_file(path, ec)) continue;
    std::ifstream in(path, std::ios::binary | std::ios::ate);
    if (!in) continue;
    const auto sz = in.tellg();
    if (sz <= 16) continue;
    std::vector<uint8_t> raw(static_cast<size_t>(sz));
    in.seekg(0);
    if (!in.read(reinterpret_cast<char*>(raw.data()), sz)) continue;
    const std::vector<uint8_t> data = Inflate(raw);
    if (data.size() < 48) continue;
    if (P32(data.data()) == 0xFACECAA7) {
      const uint32_t count = P16(data.data() + 6);
      const uint32_t table = P32(data.data() + 8);
      if (count == 0 || table + 40 > data.size()) continue;
      const uint32_t first_key = P32(data.data() + table + 4);
      Image img = DecodeTexture(data, first_key);
      if (!img.rgba.empty() && img.width > 0 && img.height > 0) return img;
    } else if (P32(data.data()) == 0x0A281100 && data.size() > 0x1000) {
      // Standalone Xbox 360 .img.xen (0x0A281100): Xenos D3D header at +0x28, tiled pixel data at +0x1000.
      const uint32_t hdr_off = P32(data.data() + 0x1C);
      const uint32_t pix_size = P32(data.data() + 0x20);
      const uint32_t pix_off = 0x1000;
      if (hdr_off + 52 > data.size() || pix_off + pix_size > data.size()) continue;
      constexpr uint32_t kPrefix = 56;
      std::vector<uint8_t> wrapped(kPrefix + data.size(), 0);
      PutBE32(wrapped, 0, 0xFACECAA7);
      PutBE32(wrapped, 4, 0x011C0001);  // version=0x011C, count=1
      PutBE32(wrapped, 8, 16);          // table offset = 16
      PutBE32(wrapped, 16 + 4, 1);      // key = 1
      PutBE32(wrapped, 16 + 28, kPrefix + hdr_off);
      PutBE32(wrapped, 16 + 32, pix_size);
      PutBE32(wrapped, 16 + 36, kPrefix + pix_off);
      std::memcpy(wrapped.data() + kPrefix, data.data(), data.size());
      Image img = DecodeTexture(wrapped, 1);
      if (!img.rgba.empty() && img.width > 0 && img.height > 0) return img;
    }
  }
  return {};
}

std::vector<uint8_t> LoadNxeBackgroundJpeg(const std::filesystem::path& assets_dir) {
  std::error_code ec;
  const std::filesystem::path path = assets_dir / "nxeart";
  if (!std::filesystem::is_regular_file(path, ec)) return {};
  std::ifstream in(path, std::ios::binary | std::ios::ate);
  if (!in) return {};
  const auto sz = in.tellg();
  if (sz < 0xD000) return {};
  std::vector<uint8_t> buf(static_cast<size_t>(sz));
  in.seekg(0);
  if (!in.read(reinterpret_cast<char*>(buf.data()), sz)) return {};
  if (std::memcmp(buf.data(), "PIRS", 4) != 0 && std::memcmp(buf.data(), "LIVE", 4) != 0 &&
      std::memcmp(buf.data(), "CON ", 4) != 0) {
    return {};
  }
  // Standard STFS read-only (PIRS/LIVE) data block offset: header 0xC000 + L0 hash table every 170 blocks
  // (+ L1 hash table every 28,900 blocks; nxeart is ~450 blocks).
  auto block_off = [](uint32_t b) -> size_t {
    const uint32_t l0 = b / 170u;
    const uint32_t extra = (b >= 170u ? 1u : 0u);
    return 0xC000u + size_t(b + l0 + extra) * 0x1000u;
  };
  const size_t ft_off = block_off(0);
  if (ft_off + 0x1000u > buf.size()) return {};
  for (size_t i = 0; i + 64 <= 0x1000u; i += 64) {
    const uint8_t* ent = buf.data() + ft_off + i;
    if (ent[0] == 0) break;
    std::string name(reinterpret_cast<const char*>(ent), strnlen(reinterpret_cast<const char*>(ent), 40));
    if (name != "nxebg.jpg") continue;
    const uint32_t start_blk = uint32_t(ent[47]) | (uint32_t(ent[48]) << 8) | (uint32_t(ent[49]) << 16);
    const uint32_t fsize = P32(ent + 52);
    if (fsize == 0 || fsize > buf.size()) return {};
    std::vector<uint8_t> out;
    out.reserve(fsize);
    const uint32_t n_blks = (fsize + 0xFFFu) / 0x1000u;
    for (uint32_t k = 0; k < n_blks; ++k) {
      const size_t off = block_off(start_blk + k);
      if (off + 0x1000u > buf.size()) return {};
      const size_t take = std::min<size_t>(0x1000u, fsize - out.size());
      out.insert(out.end(), buf.data() + off, buf.data() + off + take);
    }
    return out;
  }
  return {};
}

std::vector<uint8_t> EncodePng(const Image& image, bool opaque) {
  if (image.width <= 0 || image.height <= 0 || image.rgba.size() < size_t(image.width) * image.height * 4) return {};
  std::vector<uint8_t> rgb;
  const uint8_t* pixels = image.rgba.data();
  int channels = 4;
  if (opaque) {
    rgb.resize(size_t(image.width) * image.height * 3);
    for (size_t p = 0, q = 0; q < rgb.size(); p += 4, q += 3) {
      rgb[q] = image.rgba[p];
      rgb[q + 1] = image.rgba[p + 1];
      rgb[q + 2] = image.rgba[p + 2];
    }
    pixels = rgb.data();
    channels = 3;
  }
  int length = 0;
  unsigned char* png = stbi_write_png_to_mem(pixels, image.width * channels, image.width, image.height, channels, &length);
  if (!png) return {};
  std::vector<uint8_t> out(png, png + length);
  STBIW_FREE(png);
  return out;
}

}  // namespace gh
