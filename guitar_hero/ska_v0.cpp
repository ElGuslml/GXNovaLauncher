// ska_v0.h. The twin of GHWoRRecomp's local_docs/evidence/168_wt_ska/ska_convert.py, step for step.

#include "ska_v0.h"

#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <unordered_map>

namespace gh {
namespace {

using Bytes = std::vector<uint8_t>;
using Span = std::span<const uint8_t>;

uint32_t U32(Span b, size_t at) {
  if (at + 4 > b.size()) throw std::runtime_error("read past the end");
  return uint32_t(b[at]) << 24 | uint32_t(b[at + 1]) << 16 | uint32_t(b[at + 2]) << 8 | b[at + 3];
}
uint16_t U16(Span b, size_t at) {
  if (at + 2 > b.size()) throw std::runtime_error("read past the end");
  return uint16_t(b[at] << 8 | b[at + 1]);
}
void Put32(Bytes& b, size_t at, uint32_t v) {
  for (int i = 0; i < 4; ++i) b[at + i] = uint8_t(v >> (24 - 8 * i));
}
void Append16(Bytes& b, uint16_t v) {
  b.push_back(uint8_t(v >> 8));
  b.push_back(uint8_t(v));
}
void Append32(Bytes& b, uint32_t v) {
  for (int i = 0; i < 4; ++i) b.push_back(uint8_t(v >> (24 - 8 * i)));
}
size_t AlignUp(size_t n, size_t a) { return (n + a - 1) & ~(a - 1); }

struct Header {
  uint32_t flags = 0;
  float duration = 0;
  uint16_t bones = 0;
  uint32_t end = 0, q0 = 0, t0 = 0, qs = 0, ts = 0;
  std::vector<uint16_t> qsz, tsz;
};

Header Read(Span d) {
  Header h;
  h.flags = U32(d, 0x24);
  const uint32_t dur = U32(d, 0x28);
  std::memcpy(&h.duration, &dur, 4);
  h.bones = U16(d, 0x2C);
  h.end = U32(d, 0x74), h.q0 = U32(d, 0x78), h.t0 = U32(d, 0x7C), h.qs = U32(d, 0x80), h.ts = U32(d, 0x84);
  for (uint16_t i = 0; i < h.bones; ++i) {
    h.qsz.push_back(U16(d, h.qs + 2 * i));
    h.tsz.push_back(U16(d, h.ts + 2 * i));
  }
  return h;
}

struct RotKey {
  size_t offset;  // in its track
  uint16_t time;
  int16_t x, y, z;
};

// rot_keys
std::vector<RotKey> RotKeys(Span t, bool long_times) {
  std::vector<RotKey> keys;
  size_t at = 0;
  while (at < t.size()) {
    RotKey k{at, 0, 0, 0, 0};
    uint16_t f;
    if (long_times) {
      k.time = U16(t, at), f = U16(t, at + 2);
      at += 4;
    } else {
      const uint16_t w = U16(t, at);
      at += 2;
      f = w & 0xF800, k.time = w & 0x07FF;
    }
    if (!(f & 0x4000)) {
      k.x = int16_t(U16(t, at)), k.y = int16_t(U16(t, at + 2)), k.z = int16_t(U16(t, at + 4));
      at += 6;
    } else if (!(f & 0x3800)) {
      at += 2;  // the identity
    } else {
      int16_t* v[3] = {&k.x, &k.y, &k.z};
      static constexpr uint16_t kByte[3] = {0x2000, 0x1000, 0x0800};
      bool half = false;
      for (int c = 0; c < 3; ++c) {
        if (f & kByte[c]) {
          if (at >= t.size()) throw std::runtime_error("read past the end");
          *v[c] = t[at];
          ++at;
          half = !half;
        } else {
          if (half) ++at, half = false;
          *v[c] = int16_t(U16(t, at));
          at += 2;
        }
      }
      if (half) ++at;
    }
    keys.push_back(k);
  }
  if (at != t.size()) throw std::runtime_error("a rotation track's keys do not end with it");
  return keys;
}

}  // namespace

bool IsSkaV0(Span ska) { return ska.size() >= 0x100 && U32(ska, 8) == 0; }

std::vector<uint8_t> SkaV0To1F4(Span d, std::string* error) {
  try {
    if (!IsSkaV0(d)) throw std::runtime_error("not a version-0 .ska");
    const Header h = Read(d);
    const size_t nb = h.bones;
    if (h.flags >> 24 == 0x16) {  // a pose: as it is but its version
      Bytes out(d.begin(), d.end());
      Put32(out, 8, 0x1F4);
      if (U32(d, 0x1C) == 0xFFFFFFFFu) Put32(out, 0x1C, 0);
      return out;
    }
    const bool long_times = (h.flags & 0x100) != 0;
    // The rotations: 8 bytes a key (time in 60ths, x, y, z), each track padded to 16 bytes.
    Bytes rot;
    std::unordered_map<uint32_t, uint32_t> where;  // a key's offset in the old rotation data -> in the new
    std::vector<uint16_t> qsz;
    size_t at = h.q0;
    for (size_t i = 0; i < nb; ++i) {
      if (at + h.qsz[i] > d.size()) throw std::runtime_error("read past the end");
      const std::vector<RotKey> keys = RotKeys(d.subspan(at, h.qsz[i]), long_times);
      const uint32_t start = uint32_t(at - h.q0);
      const uint32_t first = uint32_t(rot.size());
      for (const RotKey& k : keys) {
        where[start + uint32_t(k.offset)] = uint32_t(rot.size());
        Append16(rot, k.time);
        Append16(rot, uint16_t(k.x));
        Append16(rot, uint16_t(k.y));
        Append16(rot, uint16_t(k.z));
      }
      where.emplace(start, first);
      qsz.push_back(uint16_t(8 * keys.size()));
      while (rot.size() % 16) Append16(rot, 0xDEAD);
      at += h.qsz[i];
    }
    // The translations: 16 bytes a key (time in 60ths as a float, x, y, z as they are).
    Bytes trans;
    std::vector<uint16_t> tsz;
    at = h.t0;
    bool first = true;
    for (size_t i = 0; i < nb; ++i) {
      if (at + h.tsz[i] > d.size()) throw std::runtime_error("read past the end");
      const Span t = d.subspan(at, h.tsz[i]);
      size_t p = 0;
      size_t count = 0;
      while (p < t.size()) {
        const uint32_t w = U32(t, p);
        p += 4;
        if (first && count == 0) p += 12;
        const uint32_t time = w & 0x40000000u ? (w >> 24) & 0x3F : (w >> 8) & 0xFFFF;
        const float tf = float(time);
        uint32_t bits;
        std::memcpy(&bits, &tf, 4);
        Append32(trans, bits);
        if (p + 12 > t.size()) throw std::runtime_error("read past the end");
        trans.insert(trans.end(), t.begin() + p, t.begin() + p + 12);
        p += 12;
        ++count;
      }
      if (p != t.size()) throw std::runtime_error("a translation track's keys do not end with it");
      if (h.tsz[i]) first = false;
      tsz.push_back(uint16_t(16 * count));
      at += h.tsz[i];
    }
    const size_t q0 = 0x100;
    const size_t t0 = AlignUp(q0 + rot.size(), 0x20);
    const size_t qs = AlignUp(t0 + trans.size(), 0x20);
    const size_t ts = qs + std::max<size_t>(0x100, AlignUp(nb * 2, 0x10));
    const size_t tail_old = h.ts + AlignUp(nb * 2, 8);
    const size_t tail_new = ts + AlignUp(nb * 2, 8);
    const int64_t shift = int64_t(tail_new) - int64_t(tail_old);
    Bytes out(d.begin(), d.begin() + 0x100);
    out.insert(out.end(), rot.begin(), rot.end());
    out.resize(t0, 0);
    out.insert(out.end(), trans.begin(), trans.end());
    out.resize(qs, 0);
    for (const uint16_t s : qsz) Append16(out, s);
    out.resize(ts, 0);
    for (const uint16_t s : tsz) Append16(out, s);
    out.resize(tail_new, 0);
    if (tail_old < d.size()) out.insert(out.end(), d.begin() + tail_old, d.end());  // a short last table: none
    Put32(out, 0, uint32_t(out.size()));
    Put32(out, 8, 0x1F4);
    for (const size_t p : {size_t(0x0C), size_t(0x18), size_t(0x74)}) {
      const uint32_t v = U32(d, p);
      if (v != 0xFFFFFFFFu) Put32(out, p, uint32_t(int64_t(v) + shift));
    }
    if (U32(d, 0x1C) == 0xFFFFFFFFu) Put32(out, 0x1C, 0);
    // As AddyMills's and the official conversions write it: 0x96 the new format, 0x80 (version 0's compressed keys)
    // gone, 0x08 with 0x02, 0x40 past 10 s, 0x1000 set, 0x0800 gone.
    uint32_t b1 = (h.flags >> 16) & 0xFF;
    b1 = (b1 & 0x3F) | (b1 & 0x02 ? 0x08 : 0) | (h.duration > 10.0f ? 0x40 : 0);
    Put32(out, 0x24, 0x96000000u | b1 << 16 | (h.flags & 0xF7FF) | 0x1000);
    Put32(out, 0x78, uint32_t(q0));
    Put32(out, 0x7C, uint32_t(t0));
    Put32(out, 0x80, uint32_t(qs));
    Put32(out, 0x84, uint32_t(ts));
    // The chunks' rotation offsets (each bone's key at each chunk's start).
    const uint32_t list = U32(d, 0x0C);
    if (list != 0xFFFFFFFFu) {
      const uint32_t chunks = U32(d, list) / 4;
      for (uint32_t k = 0; k < chunks; ++k) {
        const size_t arr = list + U32(d, list + 4 * k);
        for (size_t i = 0; i < nb; ++i) {
          const uint32_t v = U32(d, arr + 4 * i);
          if (v == 0xFFFFFFFFu) continue;
          const auto it = where.find(v);
          if (it == where.end()) throw std::runtime_error("a chunk names no key");
          Put32(out, size_t(int64_t(arr) + shift) + 4 * i, it->second);
        }
      }
    }
    return out;
  } catch (const std::exception& e) {
    if (error) *error = e.what();
    return {};
  }
}

}  // namespace gh
