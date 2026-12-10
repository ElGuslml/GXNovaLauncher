// GHWT:DE custom characters' skins to the GH5 layout (wtde_skin.h): GHWoRRecomp's wtde_skin.py and meshsimplify.py,
// step by step, so that both give the same bytes (local_docs/124 "The port").

#include "wtde_skin.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <numeric>
#include <stdexcept>
#include <string>

#include "gh_formats.h"
#include "meshoptimizer.h"

// No fused multiply-add: every value as the prototype computes it.
#pragma clang fp contract(off)

namespace gh {
namespace {

using Bytes = std::vector<uint8_t>;
using Span = std::span<const uint8_t>;

[[noreturn]] void Fail(const std::string& why) { throw std::runtime_error(why); }

uint32_t W(Span b, size_t at) {
  if (at + 4 > b.size()) Fail("a skin read past its end");
  return BE32(b, at);
}
uint16_t H(Span b, size_t at) {
  if (at + 2 > b.size()) Fail("a skin read past its end");
  return BE16(b, at);
}
float F(Span b, size_t at) {
  if (at + 4 > b.size()) Fail("a skin read past its end");
  return BEF(b, at);
}
void PW(Bytes& b, size_t at, uint32_t v) { PutBE32(b, at, v); }
void Append32(Bytes& b, uint32_t v) { AppendBE32(b, v); }
void Append16(Bytes& b, uint16_t v) {
  b.push_back(uint8_t(v >> 8));
  b.push_back(uint8_t(v));
}
void AppendF(Bytes& b, float v) {
  uint32_t u;
  std::memcpy(&u, &v, 4);
  Append32(b, u);
}
void AppendFLe(Bytes& b, float v) {
  uint8_t u[4];
  std::memcpy(u, &v, 4);
  b.insert(b.end(), u, u + 4);
}

// A double as IEEE half, rounded to nearest even (numpy's float64 -> float16).
uint16_t Half(double v) {
  uint16_t sign = std::signbit(v) ? 0x8000 : 0;
  double a = std::fabs(v);
  if (std::isnan(a)) return sign | 0x7E00;
  if (a == 0) return sign;
  if (a < std::ldexp(1.0, -14)) {  // subnormal: units of 2^-24
    const double m = std::nearbyint(std::ldexp(a, 24));
    return sign | uint16_t(m);  // 1024 is the smallest normal's bits
  }
  int ex;
  std::frexp(a, &ex);
  int e = ex - 1;  // a in [2^e, 2^(e+1))
  double man = std::nearbyint(std::ldexp(a, 10 - e));  // [1024, 2048]
  if (man == 2048) {
    man = 1024;
    ++e;
  }
  if (e > 15) return sign | 0x7C00;
  return sign | uint16_t(((e + 15) << 10) | (int(man) - 1024));
}

double Norm3(double x, double y, double z) { return std::sqrt(x * x + y * y + z * z); }

// wtde_skin.pack1110: a unit vector as GH5's packed word (x 11, y 11, z 10 bits, signed).
uint32_t Pack1110(double x, double y, double z) {
  const double n = Norm3(x, y, z);
  if (n > 1e-8) {
    x = x / n;
    y = y / n;
    z = z / n;
  } else {
    x = 0;
    y = 1;
    z = 0;
  }
  const uint32_t px = uint32_t(int64_t(std::nearbyint(std::clamp(x, -1.0, 1.0) * 1023))) & 0x7FF;
  const uint32_t py = uint32_t(int64_t(std::nearbyint(std::clamp(y, -1.0, 1.0) * 1023))) & 0x7FF;
  const uint32_t pz = uint32_t(int64_t(std::nearbyint(std::clamp(z, -1.0, 1.0) * 511))) & 0x3FF;
  return px | (py << 11) | (pz << 22);
}

uint16_t U16w(double w) { return uint16_t(std::clamp<int64_t>(int64_t(std::nearbyint(w * 65535)), 0, 65535)); }

size_t AlignUp(size_t x, size_t n) { return (x + n - 1) & ~(n - 1); }

// --- meshoptimizer (meshsimplify.py) --------------------------------------------------------------------------------

std::vector<int> Classes(const WtdeMesh& m) {
  std::vector<int> c;
  for (int k = 1; k <= 3; ++k) c.insert(c.end(), m.counts[k], k);
  return c;
}

// Each triangle's connected piece (shared vertex indices): the union's root of its first corner.
std::vector<uint32_t> Pieces(const WtdeMesh& m) {
  std::vector<uint32_t> par(m.vcount);
  std::iota(par.begin(), par.end(), 0u);
  auto find = [&](uint32_t x) {
    while (par[x] != x) {
      par[x] = par[par[x]];
      x = par[x];
    }
    return x;
  };
  const size_t nt = m.indices.size() / 3;
  for (size_t t = 0; t < nt; ++t) {
    const uint32_t ra = find(m.indices[3 * t]), rb = find(m.indices[3 * t + 1]), rc = find(m.indices[3 * t + 2]);
    par[rb] = ra;
    par[rc] = ra;
  }
  std::vector<uint32_t> piece(nt);
  for (size_t t = 0; t < nt; ++t) piece[t] = find(m.indices[3 * t]);
  return piece;
}

bool IsCards(const WtdeMesh& m, uint32_t blend) {
  if (blend) return true;
  // the pieces of the vertices the triangles use (the roots after every union)
  std::vector<uint32_t> par(m.vcount);
  std::iota(par.begin(), par.end(), 0u);
  auto find = [&](uint32_t x) {
    while (par[x] != x) {
      par[x] = par[par[x]];
      x = par[x];
    }
    return x;
  };
  for (size_t t = 0; t < m.indices.size() / 3; ++t) {
    const uint32_t ra = find(m.indices[3 * t]), rb = find(m.indices[3 * t + 1]), rc = find(m.indices[3 * t + 2]);
    par[rb] = ra;
    par[rc] = ra;
  }
  std::set<uint32_t> roots;
  for (uint32_t i : m.indices) roots.insert(find(i));
  return roots.size() * 8 >= m.indices.size() / 3;
}

void Arrays(const WtdeMesh& m, std::vector<float>& pos, std::vector<float>& attr) {
  pos.clear();
  attr.clear();
  size_t v = 0;
  for (const WtdeMesh::Group& g : m.groups) {
    for (const auto& c : g.verts) {
      pos.insert(pos.end(), {float(c[0]), float(c[4]), float(c[8])});
      attr.insert(attr.end(), {float(c[1]), float(c[5]), float(c[9]), float(m.uv[v][0]), float(m.uv[v][1])});
      ++v;
    }
  }
}

std::vector<uint32_t> Simplify(const std::vector<uint32_t>& idx, const std::vector<float>& pos,
                               const std::vector<float>& attr, size_t target) {
  static const float kWeights[5] = {0.5f, 0.5f, 0.5f, 1.0f, 1.0f};
  std::vector<uint32_t> out(idx.size());
  float err = 0;
  const size_t got =
      meshopt_simplifyWithAttributes(out.data(), idx.data(), idx.size(), pos.data(), pos.size() / 3, 12, attr.data(),
                                     20, kWeights, 5, nullptr, target, 1.0f, 0, &err);
  out.resize(got);
  return out;
}

// The mesh with only the vertices `out` uses, in their old order (the groups keep their bone sets).
WtdeMesh Compact(const WtdeMesh& m, const std::vector<uint32_t>& out) {
  std::vector<char> used(m.vcount, 0);
  for (uint32_t i : out) used[i] = 1;
  std::vector<uint32_t> remap(m.vcount);
  uint32_t n = 0;
  for (size_t i = 0; i < m.vcount; ++i) {
    remap[i] = n;
    n += used[i] ? 1 : 0;
  }
  WtdeMesh r;
  r.sphere = m.sphere;
  r.material = m.material;
  const std::vector<int> classes = Classes(m);
  size_t at = 0;
  for (size_t g = 0; g < m.groups.size(); ++g) {
    WtdeMesh::Group kept;
    kept.bones = m.groups[g].bones;
    for (size_t j = 0; j < m.groups[g].verts.size(); ++j) {
      if (used[at + j]) kept.verts.push_back(m.groups[g].verts[j]);
    }
    if (!kept.verts.empty()) {
      r.groups.push_back(std::move(kept));
      ++r.counts[classes[g]];
    }
    at += m.groups[g].verts.size();
  }
  for (size_t i = 0; i < m.vcount; ++i) {
    if (used[i]) {
      r.colour.push_back(m.colour[i]);
      r.uv.push_back(m.uv[i]);
    }
  }
  for (uint32_t i : out) r.indices.push_back(remap[i]);
  r.vcount = n;
  return r;
}

WtdeMesh SimplifyCards(const WtdeMesh& m, double ratio) {
  if (ratio >= 1) return m;
  const std::vector<uint32_t> piece = Pieces(m);
  std::vector<float> pos, attr;
  Arrays(m, pos, attr);
  std::vector<uint32_t> ids(piece);
  std::sort(ids.begin(), ids.end());
  ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
  std::vector<std::vector<uint32_t>> tris(ids.size());
  for (size_t t = 0; t < piece.size(); ++t) {
    const size_t p = size_t(std::lower_bound(ids.begin(), ids.end(), piece[t]) - ids.begin());
    tris[p].insert(tris[p].end(), m.indices.begin() + 3 * t, m.indices.begin() + 3 * t + 3);
  }
  std::vector<uint32_t> out;
  for (const std::vector<uint32_t>& tri : tris) {
    const size_t target = size_t(std::max<int64_t>(2, int64_t(double(tri.size() / 3) * ratio))) * 3;
    if (target >= tri.size()) {
      out.insert(out.end(), tri.begin(), tri.end());
      continue;
    }
    const std::vector<uint32_t> got = Simplify(tri, pos, attr, target);
    const std::vector<uint32_t>& use = got.empty() ? tri : got;
    out.insert(out.end(), use.begin(), use.end());
  }
  return Compact(m, out);
}

WtdeMesh SimplifyMesh(const WtdeMesh& m, double ratio) {
  const size_t ic = m.indices.size();
  if (ratio >= 1 || ic < 300) return m;
  std::vector<float> pos, attr;
  Arrays(m, pos, attr);
  const size_t target = size_t(std::max<int64_t>(3, int64_t(double(ic) * ratio) / 3 * 3));
  return Compact(m, Simplify(m.indices, pos, attr, target));
}

// wtde_skin._inside_out: the cards by their mean distance from the middle of the mesh's box, nearest first, each
// card's triangles together.
WtdeMesh InsideOut(const WtdeMesh& m) {
  const std::vector<uint32_t> piece = Pieces(m);
  std::vector<float> pos32, attr;
  Arrays(m, pos32, attr);
  const size_t n = pos32.size() / 3;
  double lo[3], hi[3];
  for (int k = 0; k < 3; ++k) {
    lo[k] = INFINITY;
    hi[k] = -INFINITY;
  }
  for (size_t v = 0; v < n; ++v) {
    for (int k = 0; k < 3; ++k) {
      lo[k] = std::min(lo[k], double(pos32[3 * v + k]));
      hi[k] = std::max(hi[k], double(pos32[3 * v + k]));
    }
  }
  double c[3];
  for (int k = 0; k < 3; ++k) c[k] = (lo[k] + hi[k]) / 2;
  const size_t nt = piece.size();
  std::vector<uint32_t> ids(piece);
  std::sort(ids.begin(), ids.end());
  ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
  std::vector<size_t> inv(nt);
  std::vector<double> sum(ids.size(), 0.0), count(ids.size(), 0.0);
  for (size_t t = 0; t < nt; ++t) {
    double d[3];
    for (int k = 0; k < 3; ++k) {
      const double a = pos32[3 * m.indices[3 * t] + k], b = pos32[3 * m.indices[3 * t + 1] + k],
                   e = pos32[3 * m.indices[3 * t + 2] + k];
      d[k] = ((a + b) + e) / 3 - c[k];
    }
    const double dist = std::sqrt((d[0] * d[0] + d[1] * d[1]) + d[2] * d[2]);
    inv[t] = size_t(std::lower_bound(ids.begin(), ids.end(), piece[t]) - ids.begin());
    sum[inv[t]] += dist;
    count[inv[t]] += 1;
  }
  std::vector<double> mean(ids.size());
  for (size_t i = 0; i < ids.size(); ++i) mean[i] = sum[i] / count[i];
  std::vector<size_t> by_mean(ids.size());
  std::iota(by_mean.begin(), by_mean.end(), size_t(0));
  std::stable_sort(by_mean.begin(), by_mean.end(), [&](size_t a, size_t b) { return mean[a] < mean[b]; });
  std::vector<size_t> rank(ids.size());
  for (size_t r = 0; r < by_mean.size(); ++r) rank[by_mean[r]] = r;
  std::vector<size_t> order(nt);
  std::iota(order.begin(), order.end(), size_t(0));
  std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) { return rank[inv[a]] < rank[inv[b]]; });
  WtdeMesh r = m;
  r.indices.clear();
  for (size_t t : order) r.indices.insert(r.indices.end(), m.indices.begin() + 3 * t, m.indices.begin() + 3 * t + 3);
  return r;
}

// --- the GH5 layout (wtde_skin.stream_c, to_gh5) ------------------------------------------------------------------

std::array<double, 14> Rebind(const std::array<double, 14>& c, const std::array<uint8_t, 4>& bones, int k,
                              const std::vector<Mat4>& M) {
  const double w0 = c[12], w1 = c[13];
  double ws[3];
  int nw;
  if (k == 1) {
    ws[0] = 1.0;
    nw = 1;
  } else if (k == 2) {
    ws[0] = w0 / std::max(w0 + w1, 1e-6);
    ws[1] = 1 - w0 / std::max(w0 + w1, 1e-6);
    nw = 2;
  } else {
    ws[0] = w0;
    ws[1] = w1;
    ws[2] = 1 - w0 - w1;
    nw = 3;
  }
  const double p[4] = {c[0], c[4], c[8], 1.0};
  double vecs[3][3];
  for (int j = 0; j < 3; ++j) {
    vecs[j][0] = c[1 + j];
    vecs[j][1] = c[5 + j];
    vecs[j][2] = c[9 + j];
  }
  double P[4] = {0, 0, 0, 0};
  double V[3][3] = {};
  for (int i = 0; i < nw; ++i) {
    if (bones[size_t(i)] >= M.size()) Fail("a vertex's bone past the skeleton's");
    const Mat4& m = M[bones[size_t(i)]];
    const double w = ws[i];
    for (int col = 0; col < 4; ++col) {
      P[col] += w * (((p[0] * m.m[0][col] + p[1] * m.m[1][col]) + p[2] * m.m[2][col]) + p[3] * m.m[3][col]);
    }
    for (int j = 0; j < 3; ++j) {
      for (int col = 0; col < 3; ++col) {
        V[j][col] += w * ((vecs[j][0] * m.m[0][col] + vecs[j][1] * m.m[1][col]) + vecs[j][2] * m.m[2][col]);
      }
    }
  }
  std::array<double, 14> out = c;
  out[0] = P[0];
  out[4] = P[1];
  out[8] = P[2];
  for (int j = 0; j < 3; ++j) {
    const double n = std::max(Norm3(V[j][0], V[j][1], V[j][2]), 1e-9);
    out[1 + j] = V[j][0] / n;
    out[5 + j] = V[j][1] / n;
    out[9 + j] = V[j][2] / n;
  }
  return out;
}

// Stream C's groups (headers and 32-byte vertices), the positions' box, the highest bone.
Bytes StreamC(const WtdeMesh& m, const std::vector<Mat4>& M, double lo[3], double hi[3], uint32_t& maxbone) {
  const std::vector<int> classes = Classes(m);
  if (classes.size() != m.groups.size()) Fail("a mesh's group counts");
  Bytes out;
  maxbone = 0;
  for (int k = 0; k < 3; ++k) {
    lo[k] = INFINITY;
    hi[k] = -INFINITY;
  }
  for (size_t g = 0; g < m.groups.size(); ++g) {
    const WtdeMesh::Group& grp = m.groups[g];
    const int k = classes[g];
    const uint32_t cnt = uint32_t(grp.verts.size());
    for (int i = 0; i < k; ++i) maxbone = std::max<uint32_t>(maxbone, grp.bones[size_t(i)]);
    Append32(out, cnt);
    out.insert(out.end(), grp.bones.begin(), grp.bones.end());
    Append32(out, cnt);
    Append32(out, 0xFACEF000);
    for (const std::array<double, 14>& c0 : grp.verts) {
      const std::array<double, 14> c = M.empty() ? c0 : Rebind(c0, grp.bones, k, M);
      const double w0 = c[12], w1 = c[13];
      uint16_t ws[2];
      if (k == 1) {
        ws[0] = ws[1] = 0x7FFF;  // unread (GH Metallica's one-bone vertices hold this)
      } else if (k == 2) {
        const uint16_t a = U16w(w0 / std::max(w0 + w1, 1e-6));
        ws[0] = uint16_t(65535 - a);
        ws[1] = a;
      } else {
        ws[0] = U16w(w1);
        ws[1] = U16w(w0);
      }
      AppendF(out, float(c[0]));
      AppendF(out, float(c[4]));
      AppendF(out, float(c[8]));
      Append16(out, ws[0]);
      Append16(out, ws[1]);
      Append32(out, Pack1110(c[1], c[5], c[9]));
      Append32(out, Pack1110(c[2], c[6], c[10]));
      Append32(out, Pack1110(c[3], c[7], c[11]));
      Append32(out, 0xBAADF00D);
      const double p[3] = {c[0], c[4], c[8]};
      for (int i = 0; i < 3; ++i) {
        lo[i] = std::min(lo[i], p[i]);
        hi[i] = std::max(hi[i], p[i]);
      }
    }
  }
  return out;
}

struct Parts {
  std::vector<WtdeSkin> skins;
  std::vector<Bytes> mats;  // joined, one entry a checksum
  std::vector<WtdeMesh> meshes;
};
Parts Join(const std::vector<Span>& skins) {
  Parts p;
  std::set<uint32_t> seen;
  for (Span d : skins) {
    p.skins.push_back(ReadWtdeSkin(d));
    for (const Bytes& m : p.skins.back().mats) {
      if (seen.insert(BE32(m, 0)).second) p.mats.push_back(m);
    }
    for (const WtdeMesh& m : p.skins.back().meshes) p.meshes.push_back(m);
  }
  return p;
}

uint32_t BlendOf(const std::vector<Bytes>& mats, uint32_t material) {
  for (const Bytes& e : mats) {
    if (BE32(e, 0) == material) return e.size() >= 0xAC ? BE32(e, 0xA8) : 0;
  }
  return 0;
}

}  // namespace

WtdeSkin ReadWtdeSkin(Span d) {
  static const uint8_t kHeader[4] = {0xFA, 0xAA, 0xBA, 0xCA};
  if (d.size() < 0x30) Fail("a skin too short");
  for (size_t i = 4; i < 0x20; i += 4) {
    if (std::memcmp(d.data() + i, kHeader, 4) != 0) Fail("no FAAABACA header");
  }
  WtdeSkin s;
  const uint16_t nmat = H(d, 0x22);
  size_t a = 0x30;
  for (int i = 0; i < nmat; ++i) {
    const uint32_t size = W(d, a + 0x94);
    if (size < 0xB0 || a + size > d.size()) Fail("a material past the skin's end");
    s.mats.emplace_back(d.begin() + a, d.begin() + a + size);
    a += AlignUp(size, 16);
  }
  static const uint8_t kScene[4] = {0x00, 0x0E, 0x00, 0x90};
  auto it = std::search(d.begin() + std::min(a, d.size()), d.end(), kScene, kScene + 4);
  if (it == d.end() || size_t(it - d.begin()) < 0x30) Fail("no scene header");
  const size_t sc = size_t(it - d.begin()) - 0x30;
  s.scene = sc;
  const size_t rec0 = sc + W(d, sc + 0x80);
  const uint32_t nmesh = W(d, sc + 0x4C);
  if (nmesh > 4096) Fail("a skin's mesh count not understood");
  for (uint32_t i = 0; i < nmesh; ++i) {
    const size_t r = rec0 + 112 * size_t(i);
    WtdeMesh m;
    if (r + 112 > d.size()) Fail("a mesh record past the skin's end");
    std::memcpy(m.sphere.data(), d.data() + r, 16);
    const uint32_t uv_off = W(d, r + 0x10);
    const uint8_t stride = d[r + 0x2B];
    m.material = W(d, r + 0x34);
    const uint16_t icount = H(d, r + 0x44), vcount = H(d, r + 0x46);
    const uint32_t face_off = W(d, r + 0x58), vert_off = W(d, r + 0x5C), face_type = W(d, r + 0x64);
    if (face_type != 4) Fail("mesh " + std::to_string(i) + ": face type " + std::to_string(face_type) + " (not lists)");
    size_t v = sc + vert_off;
    for (size_t k = 0; k < 4; ++k) {
      if (W(d, v + 4 * k) != 0xCAFEBAB4) Fail("mesh " + std::to_string(i) + ": no stream C header");
    }
    for (int k = 0; k < 4; ++k) m.counts[k] = W(d, v + 16 + 4 * size_t(k));
    size_t q = v + 32, total = 0;
    while (total < vcount) {
      const uint32_t cnt = W(d, q);
      WtdeMesh::Group g;
      std::memcpy(g.bones.data(), d.data() + q + 4, 4);
      if (W(d, q + 8) != cnt || W(d, q + 12) != 0xFACEF000 || cnt == 0) {
        Fail("mesh " + std::to_string(i) + ": a group's header");
      }
      for (uint32_t j = 0; j < cnt; ++j) {
        std::array<double, 14> c;
        for (int k = 0; k < 14; ++k) c[size_t(k)] = F(d, q + 16 + 56 * size_t(j) + 4 * size_t(k));
        g.verts.push_back(c);
      }
      total += cnt;
      q += 16 + 56 * size_t(cnt);
      m.groups.push_back(std::move(g));
    }
    if (total != vcount || m.groups.size() != size_t(m.counts[1]) + m.counts[2] + m.counts[3]) {
      Fail("mesh " + std::to_string(i) + ": group counts");
    }
    m.vcount = vcount;
    const size_t u = sc + uv_off + 0x20;
    for (size_t j = 0; j < vcount; ++j) {
      const size_t at = u + size_t(stride) * j;
      if (at + 12 > d.size()) Fail("a mesh's vertex colours past the skin's end");
      m.colour.push_back({d[at], d[at + 1], d[at + 2], d[at + 3]});
      m.uv.push_back({double(F(d, at + 4)), double(F(d, at + 8))});
    }
    for (size_t j = 0; j < icount; ++j) {
      m.indices.push_back(H(d, sc + face_off + 0x20 + 2 * j));
      if (m.indices.back() >= vcount) Fail("mesh " + std::to_string(i) + ": an index past its vertices");
    }
    if (icount % 3) Fail("mesh " + std::to_string(i) + ": not a triangle list");
    s.meshes.push_back(std::move(m));
  }
  return s;
}

size_t WtdeMeshBytes(const std::vector<Span>& skins) {
  size_t n = 0;
  for (Span d : skins) {
    for (const WtdeMesh& m : ReadWtdeSkin(d).meshes) n += m.vcount * 40 + m.indices.size() * 2;
  }
  return n;
}

std::set<uint32_t> WtdeCardTextures(const std::vector<Span>& skins) {
  std::set<uint32_t> keys;
  for (Span d : skins) {
    const WtdeSkin s = ReadWtdeSkin(d);
    for (const WtdeMesh& m : s.meshes) {
      for (const Bytes& e : s.mats) {
        if (BE32(e, 0) != m.material) continue;
        if (IsCards(m, BE32(e, 0xA8))) {
          const uint32_t n = BE32(e, 0x88), at = BE32(e, 0x8C);
          for (uint32_t i = 0; i < n; ++i) keys.insert(W(e, at + 4 * size_t(i)));
        }
        break;
      }
    }
  }
  return keys;
}

std::vector<uint8_t> WtdeSkinsToGh5(const std::vector<Span>& skins, uint32_t node_key, const std::vector<Mat4>& rebind,
                                    double ratio) {
  if (skins.empty()) Fail("no skin");
  Parts p = Join(skins);
  std::vector<uint32_t> blends;
  for (const WtdeMesh& m : p.meshes) blends.push_back(BlendOf(p.mats, m.material));
  if (ratio < 1) {
    for (size_t i = 0; i < p.meshes.size(); ++i) {
      p.meshes[i] = IsCards(p.meshes[i], blends[i]) ? SimplifyCards(p.meshes[i], ratio) : SimplifyMesh(p.meshes[i], ratio);
    }
  }
  // Translucent meshes last, their cards from the inside out; their blend 3 materials as 9 (local_docs/124).
  std::vector<WtdeMesh> ordered;
  std::set<uint32_t> hair;
  for (size_t i = 0; i < p.meshes.size(); ++i) {
    if (!blends[i]) ordered.push_back(p.meshes[i]);
  }
  for (size_t i = 0; i < p.meshes.size(); ++i) {
    if (blends[i]) {
      ordered.push_back(InsideOut(p.meshes[i]));
      if (blends[i] == 3) hair.insert(p.meshes[i].material);
    }
  }
  for (Bytes& e : p.mats) {
    if (hair.count(BE32(e, 0))) PW(e, 0xA8, 9);
  }
  const Span d = skins[0];
  const size_t s0 = p.skins[0].scene;
  Bytes matblock;
  for (const Bytes& e : p.mats) {
    const Bytes m = WtMaterialToGh5(e);
    matblock.insert(matblock.end(), m.begin(), m.end());
  }
  Bytes out(0x80, 0);
  for (size_t i = 4; i < 0x20; i += 4) PW(out, i, 0xFAAABACA);
  out.resize(0x90, 0);
  PW(out, 0x80, 0x04100000 | uint32_t(p.mats.size()));
  PW(out, 0x84, 0x10 + uint32_t(matblock.size()));
  PW(out, 0x88, 0x10);
  PW(out, 0x8C, 0xFFFFFFFF);
  out.insert(out.end(), matblock.begin(), matblock.end());
  const size_t s0n = AlignUp(out.size(), 0x80);
  out.resize(s0n, 0);
  const uint32_t n = uint32_t(ordered.size());
  if (s0 + 0x90 > d.size()) Fail("a scene header past the skin's end");
  Bytes scene(d.begin() + s0, d.begin() + s0 + 0x90);
  PW(scene, 0x64, 0);
  Bytes node(0x60, 0);
  PW(node, 4, node_key);
  PW(node, 0x10, 0xFFFFFFFF);
  PW(node, 0x14, 0xFFFFFFFF);
  const size_t gnode = s0 + W(d, s0 + 0x70);
  if (gnode + 0x50 > d.size()) Fail("a node past the skin's end");
  std::copy(d.begin() + gnode + 0x40, d.begin() + gnode + 0x50, node.begin() + 0x40);
  const size_t sub_at = s0 + W(d, s0 + 0x74);
  if (sub_at + 0x60 > d.size()) Fail("a sub-header past the skin's end");
  Bytes sub(d.begin() + sub_at, d.begin() + sub_at + 0x60);
  PW(sub, 0x4C, n);
  PW(sub, 0x5C, 0xDEADDEAD);
  scene.insert(scene.end(), node.begin(), node.end());
  scene.insert(scene.end(), sub.begin(), sub.end());
  scene.resize(scene.size() + 0x20, 0);
  PW(scene, 0x6C, 1);
  PW(scene, 0x70, 0x90);
  PW(scene, 0x74, 0xF0);
  PW(scene, 0x78, 0xFFFFFFFF);
  PW(scene, 0x7C, 0x150);
  PW(scene, 0x80, 0x170);
  PW(scene, 0x4C, n);
  const size_t rec_at = scene.size();
  scene.resize(scene.size() + 0x90 * size_t(n), 0);
  const size_t a8c = scene.size();
  scene.resize(scene.size() + 4 * size_t(n), 0xEA);
  const size_t a48 = scene.size();
  for (uint32_t i = 0; i < n; ++i) Append32(scene, i);
  const size_t a50 = scene.size();
  scene.resize(scene.size() + 4 * size_t(n), 0xFF);
  PW(scene, 0x8C, uint32_t(a8c));
  PW(scene, 0x48, uint32_t(a48));
  PW(scene, 0x50, uint32_t(a50));
  size_t prev = scene.size() - 0x20;
  for (uint32_t i = 0; i < n; ++i) {
    const WtdeMesh& m = ordered[i];
    const size_t vc = m.vcount, ic = m.indices.size();
    double lo[3], hi[3];
    uint32_t maxbone = 0;
    const Bytes C = StreamC(m, rebind, lo, hi, maxbone);
    Bytes A;
    for (size_t j = 0; j < vc; ++j) {
      A.insert(A.end(), m.colour[j].begin(), m.colour[j].end());
      Append16(A, Half(m.uv[j][0]));
      Append16(A, Half(m.uv[j][1]));
    }
    Bytes B;
    for (uint32_t x : m.indices) Append16(B, uint16_t(x));
    Bytes bbox;
    for (int k = 0; k < 3; ++k) AppendFLe(bbox, float(lo[k]));
    AppendFLe(bbox, 1.0f);
    for (int k = 0; k < 3; ++k) AppendFLe(bbox, float(hi[k]));
    AppendFLe(bbox, 1.0f);
    const size_t Aoff = AlignUp(prev, 0x20) + 0x20;
    if (Aoff < scene.size()) Fail("a mesh's streams overlap");
    scene.resize(Aoff, i == 0 ? 0xAA : 0xEE);
    scene.insert(scene.end(), bbox.begin(), bbox.end());
    scene.insert(scene.end(), A.begin(), A.end());
    const size_t Boff = Aoff + A.size() + 0x20;
    scene.insert(scene.end(), bbox.rbegin(), bbox.rend());
    scene.insert(scene.end(), B.begin(), B.end());
    const size_t Coff = AlignUp(Boff + B.size() + 0x20 + (i == 0 ? 0x180 : 0), 0x1000);  // room for cloth nodes
    scene.resize(Coff, 0xEE);
    for (int k = 0; k < 4; ++k) Append32(scene, 0xCAFEBAB4);
    for (int k = 0; k < 4; ++k) Append32(scene, m.counts[k]);
    scene.insert(scene.end(), C.begin(), C.end());
    prev = scene.size() - 0x20;
    Bytes rec(0x90, 0);
    std::copy(m.sphere.begin(), m.sphere.end(), rec.begin());
    PW(rec, 0x10, uint32_t(Aoff));
    PW(rec, 0x14, 0xFFFFFFFF);
    PW(rec, 0x18, 0xFFFFFFFF);
    PW(rec, 0x1C, uint32_t(A.size()));
    PW(rec, 0x24, 0x000105FE);
    PW(rec, 0x28, 0x111);
    PW(rec, 0x2C, 0x108);
    PW(rec, 0x30, uint32_t(Boff));
    PW(rec, 0x34, 0xFFFFFFFF);
    PW(rec, 0x38, 0xFFFFFFFF);
    PW(rec, 0x3C, uint32_t(B.size()));
    PW(rec, 0x44, 0x102);
    PW(rec, 0x48, 0x20040);
    PW(rec, 0x50, m.material);
    PW(rec, 0x58, 0xFF);
    PW(rec, 0x60, (uint32_t(ic) << 16) | uint32_t(vc));
    PW(rec, 0x68, 0xFF000000);
    PW(rec, 0x6C, 0x001E0000 | (maxbone << 8));
    PW(rec, 0x74, uint32_t(Coff));
    PW(rec, 0x7C, 4);
    PW(rec, 0x88, 0xFFFFFFFF);
    std::copy(rec.begin(), rec.end(), scene.begin() + rec_at + 0x90 * size_t(i));
  }
  out.insert(out.end(), scene.begin(), scene.end());
  for (uint32_t w : {0x021400FEu, 0u, 0x14u, 0u, 0u}) Append32(out, w);
  const uint32_t size = uint32_t(out.size() - 0x80 - 0x14);
  PW(out, 0, size);
  PW(out, s0n + 0x3C, size);
  return out;
}

}  // namespace gh
