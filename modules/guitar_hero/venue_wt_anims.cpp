// venue_wt.h, the animations: GH Metallica's band animations made to play on WoR's skeletons. Each function follows its
// Python twin (ghm_fixes.py, the .ska reader ska19a.py), named in
// its comment; the output is the prototype's byte for byte. The reads are checked (a read past the file's end throws,
// as the prototype's struct.unpack_from raises), and the arithmetic is the prototype's: a float32 read into a double,
// the sums in double, the result rounded to float32 to nearest.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iterator>
#include <set>
#include <stdexcept>
#include <string>

#include "gh_formats.h"
#include "gh_models.h"
#include "venue_wt.h"

#pragma clang fp contract(off)

namespace launcher::venue_wt {
namespace {

[[noreturn]] void Fail(const std::string& what) { throw std::runtime_error("venue_wt anims: " + what); }

// struct.unpack_from's checks: a read past the end fails.
uint32_t U32(Span b, size_t at) {
  if (at > b.size() || b.size() - at < 4) Fail("a read past the file's end");
  return gh::BE32(b, at);
}
uint16_t U16(Span b, size_t at) {
  if (at > b.size() || b.size() - at < 2) Fail("a read past the file's end");
  return gh::BE16(b, at);
}
int16_t S16(Span b, size_t at) { return int16_t(U16(b, at)); }
float F32(Span b, size_t at) {
  const uint32_t v = U32(b, at);
  float f;
  std::memcpy(&f, &v, 4);
  return f;
}

// struct.pack_into's checks: a write past the end fails, a value outside the field's range fails.
void Put32(Bytes& b, size_t at, int64_t v) {
  if (v < 0 || v > 0xFFFFFFFFll) Fail("a 32-bit field out of range");
  if (at > b.size() || b.size() - at < 4) Fail("a write past the file's end");
  gh::PutBE32(b, at, uint32_t(v));
}
void Put16(Bytes& b, size_t at, int64_t v) {
  if (v < 0 || v > 0xFFFF) Fail("a 16-bit field out of range");
  if (at > b.size() || b.size() - at < 2) Fail("a write past the file's end");
  b[at] = uint8_t(v >> 8);
  b[at + 1] = uint8_t(v);
}
void AppendU16(Bytes& b, int64_t v) {
  if (v < 0 || v > 0xFFFF) Fail("a 16-bit field out of range");
  b.push_back(uint8_t(v >> 8));
  b.push_back(uint8_t(v));
}
void AppendS16(Bytes& b, int16_t v) {
  b.push_back(uint8_t(uint16_t(v) >> 8));
  b.push_back(uint8_t(v));
}
void AppendF32(Bytes& b, float f) {
  uint32_t u;
  std::memcpy(&u, &f, 4);
  gh::AppendBE32(b, u);
}

// A double packed as a big-endian float32 (PyFloat_Pack4: rounded to nearest; a finite value too large for a float
// fails).
void PutF32(Bytes& b, size_t at, double x) {
  const float y = float(x);
  if (std::isinf(y) && !std::isinf(x)) Fail("a float too large to pack");
  uint32_t u;
  std::memcpy(&u, &y, 4);
  Put32(b, at, u);
}
// A float32 read into a double and packed back: the same bits, a signalling NaN made quiet as the conversions do.
void PutF32Same(Bytes& b, size_t at, float f) {
  uint32_t u;
  std::memcpy(&u, &f, 4);
  if ((u & 0x7F800000u) == 0x7F800000u && (u & 0x007FFFFFu) && !(u & 0x00400000u)) u |= 0x00400000u;
  Put32(b, at, u);
}

// Python's round() of a float to an integer: half to even (float_round_impl), then int().
int RoundToInt(double x) {
  if (!std::isfinite(x)) Fail("a duration that is not a number");
  double r = std::round(x);
  if (std::fabs(x - r) == 0.5) r = 2.0 * std::round(x / 2.0);
  if (r < double(INT32_MIN) || r > double(INT32_MAX)) Fail("a duration out of range");
  return int(r);
}

constexpr int kMicChain[] = {122, 123, 124, 125};
constexpr int kHandTargets[] = {126, 127};

bool InMicChain(int b) { return b >= kMicChain[0] && b <= kMicChain[3]; }

// ska19a.read: the parts of a 0x19A .ska the fixes use. Each bone's rotation track (8-byte keys) at qoff, 16-byte
// aligned one after another from q0; its translation track (16-byte keys) at toff, one after another from t0; a bone
// without a track has size 0 (no entry in the prototype's dicts).
struct Ska {
  double duration = 0;
  int bones = 0, nq = 0, nt = 0;
  uint32_t q0 = 0, t0 = 0, qs = 0, ts = 0;
  std::vector<uint16_t> qsz, tsz;
  std::vector<uint32_t> qoff, toff;  // valid where the size is not 0
  bool HasRot(int b) const { return b >= 0 && b < bones && qsz[b] != 0; }
  bool HasTrans(int b) const { return b >= 0 && b < bones && tsz[b] != 0; }
};

Ska ReadSka(Span d) {
  Ska a;
  U32(d, 0x24);  // the flags, read as the prototype reads them
  a.duration = double(F32(d, 0x28));
  a.bones = U16(d, 0x2C);
  a.nq = U16(d, 0x2E);
  a.nt = U16(d, 0x70);
  a.q0 = U32(d, 0x78);
  a.t0 = U32(d, 0x7C);
  a.qs = U32(d, 0x80);
  a.ts = U32(d, 0x84);
  const int nb = a.bones;
  a.qsz.resize(nb);
  a.tsz.resize(nb);
  a.qoff.assign(nb, 0);
  a.toff.assign(nb, 0);
  for (int i = 0; i < nb; ++i) a.qsz[i] = U16(d, size_t(a.qs) + 2 * i);
  for (int i = 0; i < nb; ++i) a.tsz[i] = U16(d, size_t(a.ts) + 2 * i);
  size_t at = a.q0;
  for (int i = 0; i < nb; ++i) {
    if (!a.qsz[i]) continue;
    a.qoff[i] = uint32_t(at);
    // The prototype reads every key (8 bytes each): a track past the end fails there.
    if (a.qsz[i] >= 8) U32(d, at + 8 * (a.qsz[i] / 8 - 1) + 4);
    at += (size_t(a.qsz[i]) + 15) & ~size_t(15);
  }
  at = a.t0;
  for (int i = 0; i < nb; ++i) {
    if (!a.tsz[i]) continue;
    a.toff[i] = uint32_t(at);
    if (a.tsz[i] >= 16) U32(d, at + 16 * (a.tsz[i] / 16 - 1) + 12);
    at += a.tsz[i];
  }
  return a;
}

// A rotation key's quaternion (x, y, z, w): w is not in the file, and never negative.
std::array<double, 4> RotKey(Span d, size_t at) {
  std::array<double, 4> q;
  for (int c = 0; c < 3; ++c) q[c] = S16(d, at + 2 + 2 * c) / 32767.0;
  q[3] = std::sqrt(std::max(0.0, 1.0 - q[0] * q[0] - q[1] * q[1] - q[2] * q[2]));
  return q;
}
// A track's rotation at a time, between its two keys.
std::array<double, 4> RotAt(const std::vector<std::pair<int, std::array<double, 4>>>& keys, int t) {
  if (t <= keys.front().first) return keys.front().second;
  if (t >= keys.back().first) return keys.back().second;
  const auto hi = std::upper_bound(keys.begin(), keys.end(), t, [](int v, const auto& k) { return v < k.first; });
  const auto lo = hi - 1;
  const double f = double(t - lo->first) / double(hi->first - lo->first);
  double dot = 0, length = 0;
  for (int c = 0; c < 4; ++c) dot += lo->second[c] * hi->second[c];
  std::array<double, 4> q;
  for (int c = 0; c < 4; ++c) {
    q[c] = lo->second[c] * (1 - f) + (dot < 0 ? -1.0 : 1.0) * hi->second[c] * f;
    length += q[c] * q[c];
  }
  length = std::sqrt(length);
  if (length < 1e-6) return lo->second;
  for (double& v : q) v /= length;
  return q;
}

// d[from:to] as Python slices it (clamped to the bytes there are).
void AppendSlice(Bytes& out, Span d, size_t from, size_t to) {
  from = std::min(from, d.size());
  to = std::min(std::max(to, from), d.size());
  out.insert(out.end(), d.begin() + from, d.begin() + to);
}

}  // namespace

// ghm_fixes.ska_frames.
int SkaFrames(Span ska) { return RoundToInt(double(F32(ska, 0x28)) * 30); }

// ghm_fixes._mic_bind_rotations.
MicRotations MicBindRotations(Span gsb) {
  const Ska a = ReadSka(gsb);
  MicRotations out;
  for (int b : kMicChain) {
    if (!a.HasRot(b)) Fail("GSB_S_Metallica_NoTempo_01_short without the mic chain's rotation " + std::to_string(b));
    const size_t at = size_t(a.qoff[b]) + 2;
    out[b] = {S16(gsb, at), S16(gsb, at + 2), S16(gsb, at + 4)};
  }
  return out;
}

// ghm_fixes.mic_shift (gh3_to_wor.read_ske's translations: float32 values, the difference in double).
MicShift MicShiftFrom(Span ghm_james_ske, Span wor_axel_1_ske) {
  const gh::Skeleton g = gh::ReadSkeleton(ghm_james_ske);
  const gh::Skeleton w = gh::ReadSkeleton(wor_axel_1_ske);
  MicShift out;
  for (int b : kMicChain) {
    if (b >= g.count || b >= w.count) Fail("a skeleton without the mic chain");
    if (g.names[b] != w.names[b]) Fail("the two skeletons name the mic chain's bones differently");
    std::array<double, 3> s;
    double m = 0;
    for (int k = 0; k < 3; ++k) {
      s[k] = g.t[b][k] - w.t[b][k];
      m = std::max(m, std::fabs(s[k]));
    }
    if (m > 1e-5) out[b] = s;
  }
  return out;
}

// ghm_fixes.mic_tracks.
std::optional<Bytes> MicTracks(Span d, const MicRotations& rotations) {
  const Ska a = ReadSka(d);
  for (int b : kMicChain)
    if (a.HasRot(b)) return std::nullopt;
  for (int b : kHandTargets)
    if (!a.HasTrans(b)) return std::nullopt;
  const int nb = a.bones;
  const int end = RoundToInt(a.duration * 60);

  // The rotations: each bone's track (16-byte aligned) in bone order, the new ones in their place.
  Bytes rot_block;
  std::vector<int64_t> new_rel(nb, -1), old_rel(nb, -1);
  std::vector<uint16_t> qsz = a.qsz;
  for (int b = 0; b < nb; ++b) {
    if (a.qsz[b]) {
      old_rel[b] = int64_t(a.qoff[b]) - int64_t(a.q0);
      new_rel[b] = int64_t(rot_block.size());
      AppendSlice(rot_block, d, a.qoff[b], size_t(a.qoff[b]) + a.qsz[b]);
    } else if (InMicChain(b)) {
      new_rel[b] = int64_t(rot_block.size());
      const auto it = rotations.find(b);
      if (it == rotations.end()) Fail("no bind rotation for the mic chain's bone " + std::to_string(b));
      for (int key = 0; key < 2; ++key) {
        AppendU16(rot_block, key == 0 ? 0 : end);
        for (int k = 0; k < 3; ++k) AppendS16(rot_block, it->second[k]);
      }
      qsz[b] = 16;
    } else {
      continue;
    }
    rot_block.resize(gh::Align(rot_block.size(), 16), 0);
  }
  const size_t t0 = gh::Align(size_t(a.q0) + rot_block.size(), 0x80);

  // The translations: each bone's track in bone order, the new ones (a zero delta) in their place.
  Bytes trans_block;
  std::vector<uint16_t> tsz = a.tsz;
  for (int b = 0; b < nb; ++b) {
    if (a.tsz[b]) {
      AppendSlice(trans_block, d, a.toff[b], size_t(a.toff[b]) + a.tsz[b]);
    } else if (InMicChain(b)) {
      for (float v : {0.0f, 0.0f, 0.0f, 0.0f, float(end), 0.0f, 0.0f, 0.0f}) AppendF32(trans_block, v);
      tsz[b] = 32;
    }
  }
  const size_t qs = gh::Align(t0 + trans_block.size(), 0x100);

  // The tail (the sizes, the mask, the chunk tables) moved as a whole.
  const uint32_t h3 = U32(d, 0x0C), h6 = U32(d, 0x18);
  Bytes tail;
  AppendSlice(tail, d, a.qs, d.size());
  const int64_t shift = int64_t(qs) - int64_t(a.qs);
  for (int b = 0; b < nb; ++b) Put16(tail, 2 * size_t(b), qsz[b]);
  const int64_t ts_rel = int64_t(a.ts) - int64_t(a.qs);
  if (ts_rel < 0) Fail("translation sizes before the rotation sizes");
  for (int b = 0; b < nb; ++b) Put16(tail, size_t(ts_rel) + 2 * size_t(b), tsz[b]);
  const int64_t m = int64_t(h6) - int64_t(a.qs) + 4;
  if (m < 0) Fail("the bone mask before the tail");
  uint32_t words[4];
  for (int i = 0; i < 4; ++i) words[i] = U32(tail, size_t(m) + 4 * i);
  for (int b : kMicChain) words[b / 32] |= 1u << (b % 32);
  for (int i = 0; i < 4; ++i) Put32(tail, size_t(m) + 4 * i, words[i]);

  std::vector<uint32_t> lst;
  if (h3 != 0xFFFFFFFFu) {  // a short animation has no seek tables
    // The tables' offsets, from h3, end at 0xFFFFFFFF or where the first table begins (GH Metallica's band loops,
    // Guit_Kirk_FourHorse_*: 20 offsets, the first table right after them, no end mark).
    const int64_t start = int64_t(h3) - int64_t(a.qs);
    if (start < 0) Fail("the seek tables before the tail");
    int64_t at = start;
    const int64_t first = U32(tail, size_t(at));
    while (at < start + first && U32(tail, size_t(at)) != 0xFFFFFFFFu) {
      lst.push_back(U32(tail, size_t(at)));
      at += 4;
    }
  }
  for (uint32_t o : lst) {
    const int64_t base = int64_t(h3) - int64_t(a.qs) + o;
    std::vector<int64_t> ent(nb);
    for (int b = 0; b < nb; ++b) ent[b] = U32(tail, size_t(base) + 4 * size_t(b));
    for (int b = 0; b < nb; ++b) {
      if (old_rel[b] >= 0 && ent[b] != 0xFFFFFFFFll) {
        ent[b] = ent[b] - old_rel[b] + new_rel[b];
      } else if (InMicChain(b)) {
        ent[b] = new_rel[b];
      }
    }
    for (int b = 0; b < nb; ++b) Put32(tail, size_t(base) + 4 * size_t(b), ent[b]);
  }

  Bytes out;
  AppendSlice(out, d, 0, a.q0);
  out.insert(out.end(), rot_block.begin(), rot_block.end());
  if (out.size() > t0) Fail("the rotations past the translations");
  out.resize(t0, 0);
  out.insert(out.end(), trans_block.begin(), trans_block.end());
  if (out.size() > qs) Fail("the translations past the tail");
  out.resize(qs, 0);
  out.insert(out.end(), tail.begin(), tail.end());
  Put32(out, 0x00, int64_t(out.size()));
  Put32(out, 0x0C, h3 != 0xFFFFFFFFu ? int64_t(h3) + shift : int64_t(h3));
  Put32(out, 0x18, int64_t(h6) + shift);
  Put16(out, 0x2E, a.nq + 2 * int64_t(std::size(kMicChain)));
  Put16(out, 0x70, a.nt + 2 * int64_t(std::size(kMicChain)));
  Put32(out, 0x78, a.q0);
  Put32(out, 0x7C, int64_t(t0));
  Put32(out, 0x80, int64_t(a.qs) + shift);
  Put32(out, 0x84, int64_t(a.ts) + shift);
  return out;
}

// ghm_fixes.shift_mic_chain.
Bytes ShiftMicChain(Span d, const MicShift& shift, int* done, int* missing) {
  const Ska a = ReadSka(d);
  Bytes out(d.begin(), d.end());
  int n_done = 0, n_missing = 0;
  for (const auto& [b, s] : shift) {
    if (!a.HasTrans(b)) {
      ++n_missing;
      continue;
    }
    const size_t at = a.toff[b];
    for (size_t j = 0; j < a.tsz[b] / 16u; ++j) {
      const size_t k = at + 16 * j;
      const float t = F32(out, k);
      const double x = double(F32(out, k + 4)), y = double(F32(out, k + 8)), z = double(F32(out, k + 12));
      PutF32Same(out, k, t);
      PutF32(out, k + 4, x + s[0]);
      PutF32(out, k + 8, y + s[1]);
      PutF32(out, k + 12, z + s[2]);
    }
    ++n_done;
  }
  if (done) *done = n_done;
  if (missing) *missing = n_missing;
  return out;
}

// ghm_fixes.encore_mic_shift.
std::optional<Bytes> EncoreMicShift(Span d, const MicRotations& rotations, const MicShift& shift, bool* tracks) {
  if (tracks) *tracks = false;
  if (U32(d, 8) != 0x19A || U16(d, 0x2C) != 128) return std::nullopt;
  std::optional<Bytes> with_chain = MicTracks(d, rotations);
  if (tracks) *tracks = with_chain.has_value();
  return ShiftMicChain(with_chain ? Span(*with_chain) : d, shift);
}

// The left hand's index, middle, ring and little fingers and the thumb: three bones each (every rocker's skeleton has
// the same 128 bones).
constexpr int kLeftFingers[] = {33, 34, 35, 39, 40, 41, 45, 46, 47, 51, 52, 53, 57, 58, 59};

FingerPose LeftFingerPose(Span d) {
  const Ska a = ReadSka(d);
  if (a.bones != 128) Fail("a hand's pose without 128 bones");
  FingerPose out;
  for (int b : kLeftFingers) {
    std::array<double, 4> q;
    if (a.duration == 0) {
      for (int c = 0; c < 4; ++c) q[c] = double(F32(d, size_t(a.q0) + 16 * size_t(b) + 4 * c));
    } else {
      if (!a.HasRot(b)) Fail("a hand's anim without a finger's track");
      q = RotKey(d, a.qoff[b]);
    }
    const double length = std::sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2] + q[3] * q[3]);
    if (std::fabs(length - 1.0) > 0.01) Fail("a pose's rotation that is not one");
    out[b] = q;
  }
  return out;
}

Bytes WithTracks(Span d, const std::map<int, Bytes>& rot, const std::map<int, Bytes>& trans) {
  const Ska a = ReadSka(d);
  const int nb = a.bones;
  for (const auto& [b, t] : rot)
    if (!a.HasRot(b) || t.empty() || t.size() > 0xFFFF) Fail("a rotation track that cannot take the other's place");
  for (const auto& [b, t] : trans)
    if (!a.HasTrans(b) || t.empty() || t.size() > 0xFFFF) Fail("a translation track that cannot take the other's place");
  int64_t key_delta = 0, trans_delta = 0;

  // As MicTracks writes it: the rotations, the translations and the tail one behind the other, the sizes and the seek
  // tables (they are the rotations'; a new track's: its key at or before the table's time).
  Bytes rot_block;
  std::vector<int64_t> new_rel(nb, -1), old_rel(nb, -1);
  std::vector<uint16_t> qsz = a.qsz;
  for (int b = 0; b < nb; ++b) {
    if (!a.qsz[b]) continue;
    old_rel[b] = int64_t(a.qoff[b]) - int64_t(a.q0);
    new_rel[b] = int64_t(rot_block.size());
    if (const auto t = rot.find(b); t != rot.end()) {
      rot_block.insert(rot_block.end(), t->second.begin(), t->second.end());
      key_delta += int64_t(t->second.size() / 8) - int64_t(a.qsz[b] / 8u);
      qsz[b] = uint16_t(t->second.size());
    } else {
      AppendSlice(rot_block, d, a.qoff[b], size_t(a.qoff[b]) + a.qsz[b]);
    }
    rot_block.resize(gh::Align(rot_block.size(), 16), 0);
  }
  const size_t t0 = gh::Align(size_t(a.q0) + rot_block.size(), 0x80);
  Bytes trans_block;
  std::vector<uint16_t> tsz = a.tsz;
  for (int b = 0; b < nb; ++b) {
    if (!a.tsz[b]) continue;
    if (const auto t = trans.find(b); t != trans.end()) {
      trans_block.insert(trans_block.end(), t->second.begin(), t->second.end());
      trans_delta += int64_t(t->second.size() / 16) - int64_t(a.tsz[b] / 16u);
      tsz[b] = uint16_t(t->second.size());
    } else {
      AppendSlice(trans_block, d, a.toff[b], size_t(a.toff[b]) + a.tsz[b]);
    }
  }
  const size_t qs = gh::Align(t0 + trans_block.size(), 0x100);
  const uint32_t h3 = U32(d, 0x0C), h6 = U32(d, 0x18);
  const int64_t shift = int64_t(qs) - int64_t(a.qs);
  Bytes tail;
  AppendSlice(tail, d, a.qs, d.size());
  for (int b = 0; b < nb; ++b) Put16(tail, 2 * size_t(b), qsz[b]);
  if (a.ts < a.qs) Fail("translation sizes before the rotation sizes");
  for (int b = 0; b < nb; ++b) Put16(tail, size_t(a.ts - a.qs) + 2 * size_t(b), tsz[b]);
  if (h3 != 0xFFFFFFFFu) {
    const int64_t start = int64_t(h3) - int64_t(a.qs);
    if (start < 0) Fail("the seek tables before the tail");
    std::vector<uint32_t> lst;
    int64_t at = start;
    const int64_t first_table = U32(tail, size_t(at));
    while (at < start + first_table && U32(tail, size_t(at)) != 0xFFFFFFFFu) {
      lst.push_back(U32(tail, size_t(at)));
      at += 4;
    }
    for (size_t i = 0; i < lst.size(); ++i) {
      const size_t base = size_t(start) + lst[i];
      const double cut = a.duration * 60.0 * double(i) / double(lst.size());
      for (int b = 0; b < nb; ++b) {
        const uint32_t ent = U32(tail, base + 4 * size_t(b));
        if (old_rel[b] < 0 || ent == 0xFFFFFFFFu) continue;
        int64_t to = int64_t(ent) - old_rel[b] + new_rel[b];
        if (const auto t = rot.find(b); t != rot.end()) {
          size_t k = 0;
          while ((k + 1) * 8 < t->second.size() && double(U16(t->second, (k + 1) * 8)) <= cut) ++k;
          to = new_rel[b] + 8 * int64_t(k);
        }
        Put32(tail, base + 4 * size_t(b), to);
      }
    }
  }
  Bytes out;
  AppendSlice(out, d, 0, a.q0);
  out.insert(out.end(), rot_block.begin(), rot_block.end());
  out.resize(t0, 0);
  out.insert(out.end(), trans_block.begin(), trans_block.end());
  out.resize(qs, 0);
  out.insert(out.end(), tail.begin(), tail.end());
  Put32(out, 0x00, int64_t(out.size()));
  if (h3 != 0xFFFFFFFFu) Put32(out, 0x0C, int64_t(h3) + shift);
  Put32(out, 0x18, int64_t(h6) + shift);
  Put16(out, 0x2E, (a.nq + key_delta) & 0xFFFF);
  Put16(out, 0x70, (a.nt + trans_delta) & 0xFFFF);
  Put32(out, 0x7C, int64_t(t0));
  Put32(out, 0x80, int64_t(qs));
  Put32(out, 0x84, int64_t(a.ts) + shift);
  return out;
}

std::optional<Bytes> AddFingerPoses(Span d, const FingerPose& first, const std::vector<FingerChange>& changes) {
  if (U32(d, 8) != 0x19A || U16(d, 0x2C) != 128) return std::nullopt;
  const Ska a = ReadSka(d);
  for (int b : kLeftFingers)
    if (!a.HasRot(b)) return std::nullopt;

  // The fingers' new tracks: the anim's key times and the poses', each key the anim's rotation with the pose's added.
  constexpr int kBlend = 3;  // GH Metallica's chord_blend_time, 0.05 s
  using Keys = std::vector<std::pair<int, std::array<double, 4>>>;
  std::map<int, Bytes> tracks;
  for (int b : kLeftFingers) {
    Keys base;
    for (size_t j = 0; j < a.qsz[b] / 8u; ++j) {
      const size_t at = size_t(a.qoff[b]) + 8 * j;
      base.emplace_back(U16(d, at), RotKey(d, at));
    }
    const int end = base.back().first;
    Keys pose = {{0, first.at(b)}};
    for (const FingerChange& c : changes) {
      if (c.tick >= end) break;
      const int tick = std::max(c.tick, 0);
      const std::array<double, 4> now = RotAt(pose, tick);
      while (!pose.empty() && pose.back().first >= tick) pose.pop_back();
      pose.emplace_back(tick, now);
      pose.emplace_back(tick + kBlend, c.pose->at(b));
    }
    std::set<int> ticks;
    for (const auto& [t, q] : base) ticks.insert(t);
    for (const auto& [t, q] : pose)
      if (t < end) ticks.insert(t);
    std::vector<std::pair<int, std::array<int16_t, 3>>> keys;
    for (int t : ticks) {
      const std::array<double, 4> r = RotAt(base, t), q = RotAt(pose, t);
      const double x = r[3] * q[0] + r[0] * q[3] + r[1] * q[2] - r[2] * q[1];
      const double y = r[3] * q[1] - r[0] * q[2] + r[1] * q[3] + r[2] * q[0];
      const double z = r[3] * q[2] + r[0] * q[1] - r[1] * q[0] + r[2] * q[3];
      const double w = r[3] * q[3] - r[0] * q[0] - r[1] * q[1] - r[2] * q[2];
      // A key has no w: the file's is never negative.
      const double s = (w < 0 ? -1.0 : 1.0) / std::sqrt(x * x + y * y + z * z + w * w);
      const auto pack = [&](double v) { return int16_t(std::lround(v * s * 32767.0)); };
      const std::array<int16_t, 3> v = {pack(x), pack(y), pack(z)};
      // Inside a stretch that does not move, only its two ends.
      if (keys.size() >= 2 && keys.back().second == v && keys[keys.size() - 2].second == v) {
        keys.back().first = t;
      } else {
        keys.emplace_back(t, v);
      }
    }
    if (keys.size() * 8 > 0xFFFF) return std::nullopt;
    Bytes& track = tracks[b];
    for (const auto& [t, v] : keys) {
      AppendU16(track, t);
      for (int16_t c : v) AppendS16(track, c);
    }
  }

  return WithTracks(d, tracks, {});
}

}  // namespace launcher::venue_wt
