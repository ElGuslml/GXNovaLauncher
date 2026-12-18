// Xbox 360 texture dictionaries from PC textures (xenos_tex.h): GHWoRRecomp's xtex.py, step by step, so that both
// give the same bytes (local_docs/124 "The port").

#include "xenos_tex.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <stdexcept>

#include <stb_image.h>

// No fused multiply-add: every value as the prototype's numpy computes it.
#pragma clang fp contract(off)

namespace gh {
namespace {

using Bytes = std::vector<uint8_t>;

// (format, bytes per block, block width, the entry's bits per texel, the entry's code, the fetch constant's endian,
// its dword 3 (swizzle)), as xtex.FORMATS.
struct Format {
  uint32_t xenos;
  int bpb, block;
  uint32_t bits, code, endian, dword3;
};
const Format& Of(TexFormat f) {
  static const Format dxt1{18, 8, 4, 4, 1, 1, 0xD10}, dxt5{20, 16, 4, 8, 5, 1, 0xD10}, argb{6, 4, 1, 32, 0x20, 2, 0xC14};
  return f == TexFormat::kDxt1 ? dxt1 : f == TexFormat::kDxt5 ? dxt5 : argb;
}

int64_t Up(int64_t x, int64_t n) { return (x + n - 1) / n * n; }
int Log2Ceil(int64_t x) {
  int n = 0;
  while ((int64_t(1) << n) < x) ++n;
  return x > 1 ? n : 0;
}
int Log2Floor(int64_t x) {
  int n = -1;
  while (x) {
    x >>= 1;
    ++n;
  }
  return n;
}
int64_t NextPow2(int64_t x) { return int64_t(1) << Log2Ceil(x); }

// GetTiledOffset2D: a block's byte offset in a tiled level of `pitch` blocks.
int64_t TiledOffset(int64_t x, int64_t y, int64_t pitch, int l2) {
  pitch = Up(pitch, 32);
  const int64_t macro = ((x >> 5) + (y >> 5) * (pitch >> 5)) << (l2 + 7);
  const int64_t micro = ((x & 7) + ((y & 0xE) << 2)) << l2;
  const int64_t off = macro + ((micro & ~int64_t(0xF)) << 1) + (micro & 0xF) + ((y & 1) << 4);
  return ((off & ~int64_t(0x1FF)) << 3) + ((y & 16) << 7) + ((off & 0x1C0) << 2) +
         (((((y & 8) >> 2) + (x >> 3)) & 3) << 6) + (off & 0x3F);
}

int PackedLevel(int w, int h) {
  const int s = Log2Ceil(std::min(w, h));
  return s > 4 ? s - 4 : 0;
}

// GetPackedMipOffset (2D): a level's place in the packed tail, in blocks; false when the level is not packed.
bool PackedOffset(int w, int h, int mip, int block, int64_t& bx, int64_t& by) {
  const int lw = Log2Ceil(w), lh = Log2Ceil(h);
  const int ls = std::min(lw, lh);
  if (ls > 4 + mip) return false;
  const int base = ls > 4 ? ls - 4 : 0;
  const int pm = mip - base;
  int64_t x, y;
  if (pm < 3) {
    if (lw > lh) {
      x = 0;
      y = 16 >> pm;
    } else {
      x = 16 >> pm;
      y = 0;
    }
  } else if (lw > lh) {
    x = (int64_t(1) << (lw - base)) >> (pm - 2);
    y = 0;
  } else {
    x = 0;
    y = (int64_t(1) << (lh - base)) >> (pm - 2);
  }
  bx = x / block;
  by = y / block;
  return true;
}

int64_t UpperBound(int64_t right, int64_t bottom, int64_t pitch, int l2) {
  if (!right || !bottom) return 0;
  const int64_t ub = TiledOffset((right - 1) & ~int64_t(31), (bottom - 1) & ~int64_t(31), pitch, l2);
  return ub + (l2 == 0 ? 0xA00 : l2 == 1 ? 0xC00 : (int64_t(0x400) << l2));
}

struct Mip {
  int64_t offset = 0, pitch = 0, x = 0, y = 0;
};
struct Layout {
  int64_t base_stride = 0, base_pitch = 0, base_x = 0, base_y = 0, extent = 0;
  std::vector<Mip> mips;  // by level (0 unused)
};

// xtex.layout: the base level's stride and pitch, every mip level's place, the mips' extent.
Layout MakeLayout(int w, int h, TexFormat fmt, int levels, bool packed) {
  const Format& f = Of(fmt);
  const int l2 = Log2Floor(f.bpb);
  const int max_level = levels - 1;
  const int pl = packed ? PackedLevel(w, h) : 99;
  Layout out;
  out.base_pitch = Up(Up(w, 32) / f.block, 32);
  const int64_t base_rows = Up(Up(h, f.block) / f.block, 32);
  out.base_stride = Up(out.base_pitch * f.bpb * base_rows, 4096);
  out.mips.resize(size_t(std::max(levels, 1)));
  auto packed_at = [&](int mip, int64_t& x, int64_t& y) {
    if (!PackedOffset(w, h, mip, f.block, x, y)) throw std::runtime_error("a texture's mip outside its packed tail");
  };
  if (pl == 0) {
    const int64_t pitch = Up(Up(NextPow2(w), f.block) / f.block, 32);
    int64_t xe = 0, ye = 0;
    for (int sub = 1; sub <= max_level; ++sub) {
      int64_t px, py;
      packed_at(sub, px, py);
      out.mips[sub] = {0, pitch, px, py};
      xe = std::max(xe, px + Up(std::max(w >> sub, 1), f.block) / f.block);
      ye = std::max(ye, py + Up(std::max(h >> sub, 1), f.block) / f.block);
    }
    packed_at(0, out.base_x, out.base_y);
    out.extent = max_level ? UpperBound(xe, ye, pitch, l2) : 0;
    return out;
  }
  std::vector<std::pair<int64_t, int64_t>> stored(size_t(std::max(levels, 1)));
  int64_t offset = 0;
  for (int level = 1; level <= std::min(max_level, pl); ++level) {
    const int64_t pitch = Up(Up(std::max(NextPow2(w) >> level, int64_t(1)), f.block) / f.block, 32);
    const int64_t rows = Up(Up(std::max(NextPow2(h) >> level, int64_t(1)), f.block) / f.block, 32);
    const int64_t stride = Up(pitch * f.bpb * rows, 4096);
    int64_t xe = 0, ye = 0;
    if (level == pl) {
      for (int sub = pl; sub <= max_level; ++sub) {
        int64_t px, py;
        packed_at(sub, px, py);
        xe = std::max(xe, px + Up(std::max(w >> sub, 1), f.block) / f.block);
        ye = std::max(ye, py + Up(std::max(h >> sub, 1), f.block) / f.block);
      }
    } else {
      xe = Up(std::max(w >> level, 1), f.block) / f.block;
      ye = Up(std::max(h >> level, 1), f.block) / f.block;
    }
    out.extent = std::max(out.extent, offset + UpperBound(xe, ye, pitch, l2));
    stored[level] = {offset, pitch};
    offset += stride;
  }
  for (int level = 1; level <= max_level; ++level) {
    if (pl && level >= pl) {
      int64_t px, py;
      packed_at(level, px, py);
      out.mips[level] = {stored[pl].first, stored[pl].second, px, py};
    } else {
      out.mips[level] = {stored[level].first, stored[level].second, 0, 0};
    }
  }
  return out;
}

// The block bytes as the fetch constant's endian reads them: 8in16 (DXT) or 8in32 (A8R8G8B8).
Bytes SwapEndian(std::span<const uint8_t> blocks, TexFormat fmt) {
  Bytes out(blocks.begin(), blocks.end());
  const size_t unit = Of(fmt).endian == 1 ? 2 : 4;
  for (size_t i = 0; i + unit <= out.size(); i += unit) std::reverse(out.begin() + i, out.begin() + i + unit);
  return out;
}

void TileLevel(Bytes& dst, int64_t at, std::span<const uint8_t> level, int lw, int lh, TexFormat fmt, int64_t pitch,
               int64_t px, int64_t py) {
  const Format& f = Of(fmt);
  const int l2 = Log2Floor(f.bpb);
  const int64_t bw = Up(lw, f.block) / f.block, bh = Up(lh, f.block) / f.block;
  if (size_t(bw * bh * f.bpb) > level.size()) throw std::runtime_error("a texture level shorter than its size");
  const Bytes src = SwapEndian(level, fmt);
  for (int64_t by = 0; by < bh; ++by) {
    for (int64_t bx = 0; bx < bw; ++bx) {
      const int64_t o = at + TiledOffset(bx + px, by + py, pitch, l2);
      const int64_t s = (by * bw + bx) * f.bpb;
      if (o < 0 || size_t(o + f.bpb) > dst.size()) throw std::runtime_error("a texture's block outside its data");
      std::memcpy(dst.data() + o, src.data() + s, size_t(f.bpb));
    }
  }
}

struct Encoded {
  Bytes data;
  int64_t base_stride = 0;
  std::array<uint32_t, 6> fetch{};
  uint32_t word5 = 0;
};

// xtex.encode.
Encoded Encode(const TexLevels& t) {
  const bool packed = std::min(t.width, t.height) > 16;
  const int levels = packed ? int(t.levels.size()) : 1;
  const Layout lay = MakeLayout(t.width, t.height, t.format, levels, packed);
  const int64_t size = lay.base_stride + (levels > 1 ? lay.extent : 0);
  Encoded e;
  e.data.assign(size_t(Up(size, 4096)), 0);
  TileLevel(e.data, 0, t.levels[0], t.width, t.height, t.format, lay.base_pitch, lay.base_x, lay.base_y);
  for (int level = 1; level < levels; ++level) {
    const Mip& m = lay.mips[level];
    TileLevel(e.data, lay.base_stride + m.offset, t.levels[level], std::max(t.width >> level, 1),
              std::max(t.height >> level, 1), t.format, m.pitch, m.x, m.y);
  }
  const Format& f = Of(t.format);
  const uint32_t pitch32 = uint32_t(Up(t.width, 32) / 32);
  e.fetch = {0x80000002u | (pitch32 << 22), f.xenos | (f.endian << 6),
             uint32_t(t.width - 1) | (uint32_t(t.height - 1) << 13), f.dword3, uint32_t(levels - 1) << 6,
             packed ? 0xA00u : 0x200u};
  e.word5 = (uint32_t(levels) << 24) | (f.bits << 16) | (f.code << 8);
  e.base_stride = lay.base_stride;
  return e;
}

void Put32(Bytes& b, size_t at, uint32_t v) {
  b[at] = uint8_t(v >> 24);
  b[at + 1] = uint8_t(v >> 16);
  b[at + 2] = uint8_t(v >> 8);
  b[at + 3] = uint8_t(v);
}

// --- pictures to DXT (xtex.mip_chain, _blocks, compress) -----------------------------------------------------------

struct Picture {
  int w = 0, h = 0;
  std::vector<double> px;  // RGBA, rows top first
};

std::vector<Picture> MipChain(Picture top) {
  std::vector<Picture> out;
  out.push_back(std::move(top));
  while (std::min(out.back().w, out.back().h) > 4) {
    const Picture& a = out.back();
    Picture b;
    b.w = a.w / 2;
    b.h = a.h / 2;
    b.px.resize(size_t(b.w) * b.h * 4);
    for (int y = 0; y < b.h; ++y) {
      for (int x = 0; x < b.w; ++x) {
        for (int c = 0; c < 4; ++c) {
          auto at = [&](int yy, int xx) { return a.px[(size_t(yy) * a.w + xx) * 4 + c]; };
          b.px[(size_t(y) * b.w + x) * 4 + c] =
              (((at(2 * y, 2 * x) + at(2 * y + 1, 2 * x)) + at(2 * y, 2 * x + 1)) + at(2 * y + 1, 2 * x + 1)) / 4;
        }
      }
    }
    out.push_back(std::move(b));
  }
  return out;
}

uint32_t To565(const double c[3]) {
  uint32_t v[3];
  for (int i = 0; i < 3; ++i) v[i] = uint32_t(std::clamp(std::nearbyint(c[i]), 0.0, 255.0));
  return ((v[0] * 31 + 127) / 255 << 11) | ((v[1] * 63 + 127) / 255 << 5) | ((v[2] * 31 + 127) / 255);
}
void From565(uint32_t v, double out[3]) {
  out[0] = double((v >> 11) & 31) * 255 / 31;
  out[1] = double((v >> 5) & 63) * 255 / 63;
  out[2] = double(v & 31) * 255 / 31;
}

// One 4x4 block (texels row by row, RGBA) as DXT1 or DXT5 bytes (the DDS's order).
void CompressBlock(const double tex[16][4], bool dxt5, uint8_t* out) {
  double acc[3] = {0, 0, 0};
  for (int k = 0; k < 16; ++k)
    for (int c = 0; c < 3; ++c) acc[c] = acc[c] + tex[k][c];
  double mean[3], d[16][3];
  for (int c = 0; c < 3; ++c) mean[c] = acc[c] / 16;
  for (int k = 0; k < 16; ++k)
    for (int c = 0; c < 3; ++c) d[k][c] = tex[k][c] - mean[c];
  double cov[3][3];
  for (int i = 0; i < 3; ++i) {
    for (int j = 0; j < 3; ++j) {
      double s = 0;
      for (int k = 0; k < 16; ++k) s = s + d[k][i] * d[k][j];
      cov[i][j] = s;
    }
  }
  double axis[3] = {1, 1, 1};
  for (int it = 0; it < 8; ++it) {
    double v[3];
    for (int r = 0; r < 3; ++r) v[r] = (cov[r][0] * axis[0] + cov[r][1] * axis[1]) + cov[r][2] * axis[2];
    const double n = std::sqrt((v[0] * v[0] + v[1] * v[1]) + v[2] * v[2]);
    for (int r = 0; r < 3; ++r) axis[r] = n > 0 ? v[r] / n : 0.0;
  }
  double tmin = 0, tmax = 0;
  for (int k = 0; k < 16; ++k) {
    const double t = (d[k][0] * axis[0] + d[k][1] * axis[1]) + d[k][2] * axis[2];
    if (k == 0 || t < tmin) tmin = t;
    if (k == 0 || t > tmax) tmax = t;
  }
  double lo[3], hi[3];
  for (int c = 0; c < 3; ++c) {
    lo[c] = mean[c] + axis[c] * tmin;
    hi[c] = mean[c] + axis[c] * tmax;
  }
  uint32_t c0 = To565(hi), c1 = To565(lo);
  if (c0 < c1) std::swap(c0, c1);
  if (c0 == c1) {
    if (c0 < 0xFFFF) ++c0;
    if (c0 == c1) c1 = (c1 - 1) & 0xFFFF;
  }
  double pal[4][3];
  From565(c0, pal[0]);
  From565(c1, pal[1]);
  for (int c = 0; c < 3; ++c) {
    pal[2][c] = (2 * pal[0][c] + pal[1][c]) / 3;
    pal[3][c] = (pal[0][c] + 2 * pal[1][c]) / 3;
  }
  uint32_t bits = 0;
  for (int k = 0; k < 16; ++k) {
    int best = 0;
    double best_e = 0;
    for (int p = 0; p < 4; ++p) {
      const double e0 = tex[k][0] - pal[p][0], e1 = tex[k][1] - pal[p][1], e2 = tex[k][2] - pal[p][2];
      const double e = (e0 * e0 + e1 * e1) + e2 * e2;
      if (p == 0 || e < best_e) {
        best = p;
        best_e = e;
      }
    }
    bits |= uint32_t(best) << (2 * k);
  }
  uint8_t colour[8] = {uint8_t(c0 & 255), uint8_t(c0 >> 8), uint8_t(c1 & 255), uint8_t(c1 >> 8),
                       uint8_t(bits), uint8_t(bits >> 8), uint8_t(bits >> 16), uint8_t(bits >> 24)};
  if (!dxt5) {
    std::memcpy(out, colour, 8);
    return;
  }
  double a[16];
  double a0 = -1, a1 = 256;
  for (int k = 0; k < 16; ++k) {
    a[k] = std::clamp(std::nearbyint(tex[k][3]), 0.0, 255.0);
    a0 = std::max(a0, a[k]);
    a1 = std::min(a1, a[k]);
  }
  if (a0 == a1) a1 = std::max(a0 - 1, 0.0);
  if (a0 == a1) a0 = a0 + 1;
  double apal[8] = {a0, a1};
  for (int i = 0; i < 6; ++i) apal[2 + i] = ((6 - i) * a0 + (i + 1) * a1) / 7;
  uint64_t abits = 0;
  for (int k = 0; k < 16; ++k) {
    int best = 0;
    double best_e = 0;
    for (int p = 0; p < 8; ++p) {
      const double e = std::fabs(a[k] - apal[p]);
      if (p == 0 || e < best_e) {
        best = p;
        best_e = e;
      }
    }
    abits |= uint64_t(best) << (3 * k);
  }
  out[0] = uint8_t(int(a0));
  out[1] = uint8_t(int(a1));
  for (int k = 0; k < 6; ++k) out[2 + k] = uint8_t(abits >> (8 * k));
  std::memcpy(out + 8, colour, 8);
}

Bytes Compress(const Picture& p, bool dxt5) {
  const int bw = int(Up(p.w, 4) / 4), bh = int(Up(p.h, 4) / 4);
  const int bpb = dxt5 ? 16 : 8;
  Bytes out(size_t(bw) * bh * bpb);
  double tex[16][4];
  for (int by = 0; by < bh; ++by) {
    for (int bx = 0; bx < bw; ++bx) {
      for (int ty = 0; ty < 4; ++ty) {
        for (int tx = 0; tx < 4; ++tx) {
          // the picture padded at its edges (np.pad's "edge")
          const int y = std::min(by * 4 + ty, p.h - 1), x = std::min(bx * 4 + tx, p.w - 1);
          for (int c = 0; c < 4; ++c) tex[ty * 4 + tx][c] = p.px[(size_t(y) * p.w + x) * 4 + c];
        }
      }
      CompressBlock(tex, dxt5, out.data() + (size_t(by) * bw + bx) * bpb);
    }
  }
  return out;
}

}  // namespace

size_t TexLevels::Bytes() const {
  size_t n = raw_data.size();
  for (const auto& l : levels) n += l.size();
  return n;
}

std::optional<TexLevels> RawTexture(std::span<const uint8_t> tex, uint32_t key) {
  auto be32 = [&](size_t at) {
    return uint32_t(tex[at]) << 24 | uint32_t(tex[at + 1]) << 16 | uint32_t(tex[at + 2]) << 8 | tex[at + 3];
  };
  if (tex.size() < 16 || be32(0) != 0xFACECAA7) return std::nullopt;
  const uint32_t count = uint32_t(tex[6]) << 8 | tex[7], table = be32(8);
  for (uint32_t n = 0; n < count; ++n) {
    const size_t at = table + size_t(n) * 40;
    if (at + 40 > tex.size() || be32(at + 4) != key) continue;
    const uint32_t header = be32(at + 28), size = be32(at + 32), data = be32(at + 36);
    if (header + 0x34 > tex.size() || data + uint64_t(size) > tex.size()) return std::nullopt;
    TexLevels t;
    t.key = key;
    t.format = TexFormat::kRaw;
    t.raw_entry.assign(tex.begin() + at, tex.begin() + at + 40);
    t.raw_header.assign(tex.begin() + header, tex.begin() + header + 0x34);
    t.raw_data.assign(tex.begin() + data, tex.begin() + data + size);
    const uint32_t d2 = be32(header + 28 + 8);
    t.width = int(d2 & 0x1FFF) + 1;
    t.height = int((d2 >> 13) & 0x1FFF) + 1;
    return t;
  }
  return std::nullopt;
}

std::optional<TexLevels> ReadDds(std::span<const uint8_t> d, std::string* error) {
  auto fail = [&](const std::string& why) -> std::optional<TexLevels> {
    if (error) *error = why;
    return std::nullopt;
  };
  if (d.size() < 128 || std::memcmp(d.data(), "DDS ", 4) != 0) return fail("not a DDS");
  auto le32 = [&](size_t at) {
    return uint32_t(d[at]) | (uint32_t(d[at + 1]) << 8) | (uint32_t(d[at + 2]) << 16) | (uint32_t(d[at + 3]) << 24);
  };
  TexLevels t;
  t.height = int(le32(12));
  t.width = int(le32(16));
  const int mips = int(std::max<uint32_t>(1, le32(28)));
  const uint32_t pf_flags = le32(80), bits = le32(88);
  const uint32_t masks[3] = {le32(92), le32(96), le32(100)};
  if (pf_flags & 4) {
    if (std::memcmp(d.data() + 84, "DXT1", 4) == 0) {
      t.format = TexFormat::kDxt1;
    } else if (std::memcmp(d.data() + 84, "DXT5", 4) == 0) {
      t.format = TexFormat::kDxt5;
    } else {
      return fail("a DDS of kind " + std::string(reinterpret_cast<const char*>(d.data() + 84), 4) + " not handled");
    }
  } else if (bits == 32) {
    t.format = TexFormat::kArgb;
  } else {
    return fail("a DDS of " + std::to_string(bits) + " bits per texel not handled");
  }
  if (t.width <= 0 || t.height <= 0 || t.width > 16384 || t.height > 16384) return fail("a DDS's size not understood");
  const Format& f = Of(t.format);
  size_t at = 128;
  for (int i = 0; i < mips; ++i) {
    const int lw = std::max(t.width >> i, 1), lh = std::max(t.height >> i, 1);
    const size_t size = size_t(Up(lw, f.block) / f.block) * size_t(Up(lh, f.block) / f.block) * size_t(f.bpb);
    if (at + size > d.size()) break;
    Bytes lv(d.begin() + at, d.begin() + at + size);
    if (t.format == TexFormat::kArgb) {
      // Little-endian B, G, R, A in memory (the usual masks) -> A8R8G8B8 as the 360 reads it (8in32).
      const bool rgba = masks[0] == 0xFF && masks[1] == 0xFF00 && masks[2] == 0xFF0000;
      for (size_t p = 0; p + 4 <= lv.size(); p += 4) {
        if (rgba) std::swap(lv[p], lv[p + 2]);
        if (!(pf_flags & 1)) lv[p + 3] = 255;
      }
    }
    t.levels.push_back(std::move(lv));
    at += size;
  }
  if (t.levels.empty()) return fail("a DDS shorter than its top level");
  return t;
}

TexLevels PictureToDxt(std::span<const uint8_t> rgba, int width, int height) {
  Picture top;
  top.w = width;
  top.h = height;
  top.px.resize(size_t(width) * height * 4);
  bool opaque = true;
  for (size_t i = 0; i < top.px.size(); ++i) {
    top.px[i] = rgba[i];
    if (i % 4 == 3 && rgba[i] < 255) opaque = false;
  }
  TexLevels t;
  t.format = opaque ? TexFormat::kDxt1 : TexFormat::kDxt5;
  t.width = width;
  t.height = height;
  for (const Picture& level : MipChain(std::move(top))) t.levels.push_back(Compress(level, !opaque));
  return t;
}

std::optional<std::vector<uint8_t>> DecodePng(std::span<const uint8_t> png, int& width, int& height) {
  int channels = 0;
  stbi_uc* px = stbi_load_from_memory(png.data(), int(png.size()), &width, &height, &channels, 4);
  if (!px) return std::nullopt;
  std::vector<uint8_t> out(px, px + size_t(width) * height * 4);
  stbi_image_free(px);
  return out;
}

std::vector<uint8_t> XenosDictionary(const std::vector<TexLevels>& textures) {
  const int n = int(textures.size());
  const int bits = std::max(1, Log2Ceil(2 * int64_t(n)));
  const size_t table = 0x1C + 28 + 12 * (size_t(1) << bits);
  const size_t hdrs = table + 40 * size_t(n);
  const size_t end = hdrs + 0x34 * size_t(n);
  Bytes out(size_t(Up(int64_t(end), 4096)), 0);
  Put32(out, 0, 0xFACECAA7);
  out[4] = 0x01;
  out[5] = 0x1C;
  out[6] = uint8_t(n >> 8);
  out[7] = uint8_t(n);
  Put32(out, 8, uint32_t(table));
  Put32(out, 12, uint32_t(end));
  Put32(out, 16, 0xFFFFFFFF);
  Put32(out, 20, uint32_t(bits));
  Put32(out, 24, 0x1C);
  std::fill(out.begin() + 0x1C, out.begin() + table, 0xEF);
  for (int i = 0; i < n; ++i) {
    const TexLevels& t = textures[size_t(i)];
    if (t.format == TexFormat::kRaw) {
      // As it is: its data at a page of its own, its entry's data words moved with it, its header copied.
      out.resize(size_t(Up(int64_t(out.size()), 4096)), 0);
      const size_t at = out.size();
      out.insert(out.end(), t.raw_data.begin(), t.raw_data.end());
      out.resize(size_t(Up(int64_t(out.size()), 4096)), 0);
      const size_t hdr = hdrs + 0x34 * size_t(i);
      const size_t ent = table + 40 * size_t(i);
      auto word = [&](size_t k) {
        return uint32_t(t.raw_entry[4 * k]) << 24 | uint32_t(t.raw_entry[4 * k + 1]) << 16 |
               uint32_t(t.raw_entry[4 * k + 2]) << 8 | t.raw_entry[4 * k + 3];
      };
      for (int k = 0; k < 6; ++k) Put32(out, ent + 4 * size_t(k), word(size_t(k)));
      Put32(out, ent + 24, uint32_t(at + (word(6) - word(9))));
      Put32(out, ent + 28, uint32_t(hdr));
      Put32(out, ent + 32, uint32_t(t.raw_data.size()));
      Put32(out, ent + 36, uint32_t(at));
      std::copy(t.raw_header.begin(), t.raw_header.end(), out.begin() + std::ptrdiff_t(hdr));
      continue;
    }
    const Encoded e = Encode(t);
    const size_t at = out.size();
    out.insert(out.end(), e.data.begin(), e.data.end());
    const size_t hdr = hdrs + 0x34 * size_t(i);
    const size_t ent = table + 40 * size_t(i);
    const uint32_t words[10] = {0x0A280200,
                                t.key,
                                (uint32_t(t.width) << 16) | uint32_t(t.height),
                                0x10000u | uint32_t(t.width),
                                (uint32_t(t.height) << 16) | 1u,
                                e.word5,
                                uint32_t(at + size_t(e.base_stride)),
                                uint32_t(hdr),
                                uint32_t(e.data.size()),
                                uint32_t(at)};
    for (int k = 0; k < 10; ++k) Put32(out, ent + 4 * size_t(k), words[k]);
    const uint32_t head[7] = {0x00200003, 1, 0, 0, 0, 0xFFFF0000, 0xFFFF0000};
    for (int k = 0; k < 7; ++k) Put32(out, hdr + 4 * size_t(k), head[k]);
    for (int k = 0; k < 6; ++k) Put32(out, hdr + 28 + 4 * size_t(k), e.fetch[size_t(k)]);
  }
  return out;
}

}  // namespace gh
