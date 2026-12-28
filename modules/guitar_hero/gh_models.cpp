// gh_models.h. Each function follows its Python twin (named in its comment), whose output was checked in the game;
// character_import_test compares the two.

#include "gh_models.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <limits>
#include <stdexcept>
#include <string>
#include <unordered_map>

#include "gh_formats.h"

// The same arithmetic as the prototype's (numpy, no fused multiply-add), so the files come out the same.
#pragma clang fp contract(off)

namespace gh {
namespace {

using Bytes = std::vector<uint8_t>;
using Span = std::span<const uint8_t>;

[[noreturn]] void Fail(const std::string& what) { throw std::runtime_error(what); }

uint32_t W(Span b, size_t at) {
  if (at + 4 > b.size()) Fail("a read past the file's end");
  return BE32(b, at);
}

std::string Hex8(uint32_t v) {
  char s[16];
  std::snprintf(s, sizeof s, "%08x", v);
  return s;
}

// qmat: a quaternion's rotation (column vectors).
void QuatMatrix(const std::array<double, 4>& q, double r[3][3]) {
  const double x = q[0], y = q[1], z = q[2], w = q[3];
  r[0][0] = 1 - 2 * (y * y + z * z);
  r[0][1] = 2 * (x * y - z * w);
  r[0][2] = 2 * (x * z + y * w);
  r[1][0] = 2 * (x * y + z * w);
  r[1][1] = 1 - 2 * (x * x + z * z);
  r[1][2] = 2 * (y * z - x * w);
  r[2][0] = 2 * (x * z - y * w);
  r[2][1] = 2 * (y * z + x * w);
  r[2][2] = 1 - 2 * (x * x + y * y);
}

// local_matrix: [[R, 0], [t, 1]].
Mat4 Local(const std::array<double, 4>& t, const std::array<double, 4>& q) {
  Mat4 m = Mat4::Identity();
  double r[3][3];
  QuatMatrix(q, r);
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j) m.m[i][j] = r[i][j];
  for (int j = 0; j < 3; ++j) m.m[3][j] = t[j];
  return m;
}

// mat_q: a rotation's quaternion (x, y, z, w), w >= 0.
std::array<double, 4> MatQuat(const Mat4& m) {
  const auto R = [&](int i, int j) { return m.m[i][j]; };
  const double t = R(0, 0) + R(1, 1) + R(2, 2);
  double x, y, z, w, s;
  if (t > 0) {
    s = std::sqrt(t + 1) * 2;
    w = s / 4;
    x = (R(2, 1) - R(1, 2)) / s;
    y = (R(0, 2) - R(2, 0)) / s;
    z = (R(1, 0) - R(0, 1)) / s;
  } else if (R(0, 0) > R(1, 1) && R(0, 0) > R(2, 2)) {
    s = std::sqrt(1 + R(0, 0) - R(1, 1) - R(2, 2)) * 2;
    w = (R(2, 1) - R(1, 2)) / s;
    x = s / 4;
    y = (R(0, 1) + R(1, 0)) / s;
    z = (R(0, 2) + R(2, 0)) / s;
  } else if (R(1, 1) > R(2, 2)) {
    s = std::sqrt(1 + R(1, 1) - R(0, 0) - R(2, 2)) * 2;
    w = (R(0, 2) - R(2, 0)) / s;
    x = (R(0, 1) + R(1, 0)) / s;
    y = s / 4;
    z = (R(1, 2) + R(2, 1)) / s;
  } else {
    s = std::sqrt(1 + R(2, 2) - R(0, 0) - R(1, 1)) * 2;
    w = (R(1, 0) - R(0, 1)) / s;
    x = (R(0, 2) + R(2, 0)) / s;
    y = (R(1, 2) + R(2, 1)) / s;
    z = s / 4;
  }
  if (w < 0) return {-x, -y, -z, -w};
  return {x, y, z, w};
}

std::unordered_map<uint32_t, int> IndexOf(const std::vector<uint32_t>& names) {
  std::unordered_map<uint32_t, int> idx;
  for (int i = 0; i < int(names.size()); ++i) idx[names[i]] = i;
  return idx;
}

// --- GH III's .skin (gh3_skin.py read_skin) -------------------------------------------------------------------------

struct Gh3Material {
  size_t at;
  uint32_t name, tmpl, nparam, ntex, size;
};
struct Gh3Group {
  uint32_t count;
  uint8_t bones[4];
};
struct Gh3Record {
  size_t at;
  uint32_t mat, fmt, icount, vcount, a, asize, b, c, astride;
  std::vector<Gh3Group> groups;
};
struct Gh3Skin {
  std::vector<Gh3Material> mats;
  size_t s0 = 0;
  std::vector<Gh3Record> recs;
};

Gh3Skin ReadGh3Skin(Span g) {
  Gh3Skin s;
  const uint32_t nmat = BE16(g, 0x22), mb = W(g, 0x24);
  size_t a = 0x30;
  for (uint32_t i = 0; i < nmat; ++i) {
    Gh3Material m{a, W(g, a), W(g, a + 0xA0), W(g, a + 0xB0), W(g, a + 0xB8), W(g, a + 0xA0 + 0x24)};
    if (m.size == 0) Fail("a material of size 0");
    s.mats.push_back(m);
    a += m.size;
  }
  if (a != 0x20 + size_t(mb)) Fail("the materials do not fill their block");
  // The scene: after a 16-byte marker, found by its record word 0x000E0090 within 0x80 bytes.
  static const uint8_t kWord[4] = {0x00, 0x0E, 0x00, 0x90};
  size_t at = std::string::npos;
  for (size_t p = a; p + 4 <= std::min(g.size(), a + 0x80); ++p) {
    if (std::memcmp(g.data() + p, kWord, 4) == 0) {
      at = p;
      break;
    }
  }
  if (at == std::string::npos || at < 0x30 || (at - 0x30) % 0x10 != 0) Fail("no scene header after the materials");
  s.s0 = at - 0x30;
  const size_t base = s.s0 + 0x20;
  const uint32_t nrec = W(g, s.s0 + 0x4C);
  const size_t r0 = s.s0 + W(g, s.s0 + 0x80);
  static const uint8_t kCafe[16] = {0xCA, 0xFE, 0xBA, 0xB4, 0xCA, 0xFE, 0xBA, 0xB4,
                                    0xCA, 0xFE, 0xBA, 0xB4, 0xCA, 0xFE, 0xBA, 0xB4};
  static const uint8_t kFace[8] = {0xFA, 0xCE, 0xF0, 0x00, 0xFA, 0xCE, 0xF0, 0x01};
  for (uint32_t i = 0; i < nrec; ++i) {
    const size_t r = r0 + 0x80 * size_t(i);
    const uint32_t cnt = W(g, r + 0x24);
    Gh3Record rec{r, W(g, r + 0x14), W(g, r + 0x1C), cnt >> 16, cnt & 0xFFFF, W(g, r + 0x40), W(g, r + 0x4C),
                  W(g, r + 0x5C), W(g, r + 0x60), 0, {}};
    size_t p = base + rec.c;
    if (p < 0x20 || p > g.size() || std::memcmp(g.data() + p - 0x20, kCafe, 16) != 0) {
      Fail("stream C without its header");
    }
    uint32_t total = 0;
    while (total < rec.vcount) {
      const uint32_t n = W(g, p);
      if (p + 16 > g.size() || std::memcmp(g.data() + p + 8, kFace, 8) != 0) Fail("a skinning group's header");
      Gh3Group grp{n, {g[p + 4], g[p + 5], g[p + 6], g[p + 7]}};
      rec.groups.push_back(grp);
      total += n;
      p += 16 + 32 * size_t(n);
      if (p > g.size()) Fail("a skinning group past the file's end");
    }
    if (total != rec.vcount) Fail("the groups do not hold the record's vertices");
    if (rec.vcount == 0 || rec.asize % rec.vcount != 0) Fail("stream A is not a whole number of vertices");
    rec.astride = rec.asize / rec.vcount;
    if (base + rec.b + 2 * size_t(rec.icount) > g.size() || base + rec.a + rec.asize > g.size()) {
      Fail("a stream past the file's end");
    }
    for (uint32_t k = 0; k < rec.icount; ++k) {
      const uint16_t x = BE16(g, base + rec.b + 2 * k);
      if (x != 0x7FFF && x >= rec.vcount) Fail("an index past the vertices");
    }
    s.recs.push_back(std::move(rec));
  }
  return s;
}

// --- materials (gh3_to_wor.py material, PARAMS) ---------------------------------------------------------------------

struct Gh3Template {
  uint32_t key;
  std::vector<int> keep;  // GH III's float4 parameters kept, in WoR's order
};
// The template's key is the QBKey of its name in FXFILES/MaterialLibrary (both games). GH III's "standard" templates
// lose parameters 0, 4, 5 and the last two: SkinShader's known 7 and exactly WoR's own counts for 96A8D9B5 / 9C2D3C81
// (10) and F650E1A3 (8). SkinShader_Pass2 and SkinShader_Pass1_Pass2 (Johnny's outfit 1; no WoR, GH5 or Band Hero
// skin uses them) are SkinShader with one or two more passes: the same parameters, a texture more and a texture matrix
// each.
const std::vector<Gh3Template>& Gh3Templates() {
  static const std::vector<Gh3Template> t = {
      {0x852105C8, {1, 2, 3, 6, 7, 8, 9}},                    // SkinShader
      {0xACD09A98, {1, 2, 3, 6, 7, 8, 9}},                    // SkinShader_VertexColor
      {0x6F3F03F3, {0, 1, 2, 3, 4, 5, 7, 8, 9, 10, 11, 12}},  // HairShader
      {0x96A8D9B5, {1, 2, 3, 6, 7, 8, 9, 10, 11, 12}},
      {0x9C2D3C81, {1, 2, 3, 6, 7, 8, 9, 10, 11, 12}},
      {0xF650E1A3, {1, 2, 3, 6, 7, 8, 9, 10}},
      {0xD7C965AE, {1, 2, 3, 6, 7, 8, 9}},                    // SkinShader_Pass2
      {0xDD4D7730, {1, 2, 3, 6, 7, 8, 9}},                    // SkinShader_Pass1_Pass2
      // SkinShader_Pass3 (GH Aerosmith's DMC and Joey Kramer: 13 parameters, 4 textures):
      // as SkinShader_Pass2 (SkinShader's seven, the passes' textures and matrices as they are).
      {0xA0CE5538, {1, 2, 3, 6, 7, 8, 9}},
      // GH III's male singer and Bret Michaels: twelve parameters and four
      // textures as SkinShader's with one more; WoR's version has SkinShader's seven (GH Metallica's rule, WtTemplates).
      {0x4EC03414, {1, 2, 3, 6, 7, 8, 9}},
  };
  return t;
}

Bytes ConvertGh3Material(Span g, const Gh3Material& m) {
  const Gh3Template* tmpl = nullptr;
  for (const Gh3Template& t : Gh3Templates()) {
    if (t.key == m.tmpl) tmpl = &t;
  }
  if (!tmpl) Fail("material template " + Hex8(m.tmpl) + " not mapped yet");
  const size_t a = m.at, h = a + 0xA0;
  const size_t poff = a + W(g, h + 0x14), toff = a + W(g, h + 0x1C);
  Bytes out(0xD0, 0);
  PutBE32(out, 0x00, m.name);
  PutBE32(out, 0x04, Key("gh3_material_" + Hex8(m.name)));  // the second key: our own
  if (h + 0x60 > g.size()) Fail("a material past the file's end");
  std::memcpy(out.data() + 0x70, g.data() + h, 0x60);
  // The float4 rows before the parameters (GH III: their count at +0xA8, their place at +0xAC; WoR: +0x78, 0xD0): the
  // texture matrices (two rows each) or HairShader's one row, as they are.
  const uint32_t has_block = W(g, h + 0x8);
  const size_t block_at = a + W(g, h + 0xC);
  if (has_block > 16 || block_at + 16 * size_t(has_block) > g.size()) Fail("a material's rows not understood");
  out.insert(out.end(), g.begin() + block_at, g.begin() + block_at + 16 * has_block);
  for (int i : tmpl->keep) {
    if (poff + 16 * size_t(i) + 16 > g.size()) Fail("a material's parameter past the file's end");
    out.insert(out.end(), g.begin() + poff + 16 * i, g.begin() + poff + 16 * i + 16);
  }
  const size_t tex_at = out.size();
  for (uint32_t i = 0; i < m.ntex; ++i) {
    if (toff + 4 * size_t(i) + 4 > g.size()) Fail("a material's texture past the file's end");
    out.insert(out.end(), g.begin() + toff + 4 * i, g.begin() + toff + 4 * i + 4);
  }
  out.resize(Align(out.size(), 16), 0);
  PutBE32(out, 0x78, has_block);
  PutBE32(out, 0x7C, 0xD0);
  PutBE32(out, 0x80, uint32_t(tmpl->keep.size()));
  PutBE32(out, 0x84, 0xD0 + 16 * has_block);
  PutBE32(out, 0x88, m.ntex);
  PutBE32(out, 0x8C, uint32_t(tex_at));
  PutBE32(out, 0x94, uint32_t(out.size()));
  PutBE32(out, 0xB4, uint32_t(out.size()));
  PutBE32(out, 0xA4, 0);  // GH III's +0x34 is a float there; WoR's an enum, 0 the usual
  return out;
}

// bone_map: GH III's bone index -> WoR's, by name; GH III's own bones to their nearest ancestor WoR has.
std::vector<uint8_t> BoneMap(const Skeleton& gh3, const std::vector<uint32_t>& wor_names) {
  const auto widx = IndexOf(wor_names), gidx = IndexOf(gh3.names);
  const std::unordered_map<uint32_t, uint32_t> special = {
      {Key("bone_guitar_neck"), Key("Bone_Guitar_Body")},
      {Key("BONE_GUITAR_STRUM_POS"), Key("Bone_Guitar_Body")},
  };
  std::vector<uint8_t> out;
  for (uint32_t name : gh3.names) {
    auto sp = special.find(name);
    uint32_t k = sp != special.end() ? sp->second : name;
    for (int guard = 0; !widx.count(k); ++guard) {
      auto it = gidx.find(k);
      if (it == gidx.end() || guard > 256) Fail("a GH III bone with no ancestor in WoR's skeleton");
      k = gh3.parents[it->second];
    }
    out.push_back(uint8_t(widx.at(k)));
  }
  return out;
}

void AppendBytes(Bytes& out, Span b) { out.insert(out.end(), b.begin(), b.end()); }
void AppendLEF(Bytes& out, float f) {
  uint32_t u;
  std::memcpy(&u, &f, 4);
  for (int i = 0; i < 4; ++i) out.push_back(uint8_t(u >> (8 * i)));
}

// --- the GH5 layout to WoR's (skin_gh5_to_wor.py) -------------------------------------------------------------------

constexpr size_t kHeaderOffsets[] = {0x48, 0x50, 0x74, 0x7C, 0x80, 0x8C};

Bytes ConvertRecord(Span g, size_t a) {
  if (a + 0x90 > g.size()) Fail("a mesh record past the file's end");
  const Span r = g.subspan(a, 0x90);
  Bytes out(0x90, 0);
  std::memcpy(out.data(), r.data(), 0x10);  // the sphere
  const uint32_t vb = BE32(r, 0x10), vsize = BE32(r, 0x1C);
  const uint32_t icount = BE16(r, 0x60), vcount = BE16(r, 0x62);
  if (vcount == 0 || vsize % vcount != 0) Fail("the first stream is not a whole number of vertices");
  PutBE32(out, 0x18, vb);
  PutBE32(out, 0x1C, ((vsize / vcount) << 24) | vcount);  // the first stream: its stride and the vertex count
  std::memcpy(out.data() + 0x20, r.data() + 0x20, 0x0C);
  PutBE32(out, 0x2C, 0x00FFEDBE);
  std::memcpy(out.data() + 0x30, r.data() + 0x30, 0x24);  // the index buffer, its size, flags, the material's key
  PutBE32(out, 0x54, 0xFFFFFFFF);
  PutBE32(out, 0x58, 0xFFFFFFFF);
  std::memcpy(out.data() + 0x5C, r.data() + 0x5C, 4);
  std::memcpy(out.data() + 0x64, r.data() + 0x7C, 4);  // 4
  std::memcpy(out.data() + 0x68, r.data() + 0x74, 4);  // the third stream's offset
  PutBE32(out, 0x78, icount);
  PutBE32(out, 0x7C, vcount << 16);
  out[0x82] = r[0x68];
  out[0x84] = r[0x6E];
  out[0x85] = r[0x6D];
  return out;
}

struct MaterialRule {
  uint32_t key, new_key;
  std::vector<int> drop_params, drop_tex;
};
// Templates whose layout differs between GH5 and WoR (found in the reference pairs, then in every GH5 / Band Hero skin
// with a WoR twin); the others are the same. GH III's and the World Tour-era converters
// emit none of the last four.
const std::vector<MaterialRule>& MaterialRules() {
  static const std::vector<MaterialRule> r = {
      {0xC6E2C13E, 0xC6E2C13E, {6, 7, 13, 14}, {}},
      {0x15DAE507, 0xCC4ABA54, {}, {4}},
      {0x628704FE, 0x628704FE, {6, 7, 13, 14}, {}},
      {0x87BAF27A, 0x87BAF27A, {6, 7, 13, 14}, {}},
      {0x652E79E8, 0x652E79E8, {6, 7, 13, 14}, {}},
      {0x97631405, 0x97631405, {3, 4, 12, 13}, {}},
  };
  return r;
}

Bytes ConvertMaterial(Span e) {
  const uint32_t tmpl = W(e, 0x70);
  const MaterialRule* rule = nullptr;
  for (const MaterialRule& r : MaterialRules()) {
    if (r.key == tmpl) rule = &r;
  }
  if (!rule) return Bytes(e.begin(), e.end());
  const uint32_t nparam = W(e, 0x80), poff = W(e, 0x84), ntex = W(e, 0x88), toff = W(e, 0x8C);
  Bytes out(e.begin(), e.begin() + poff);
  uint32_t kept_params = 0, kept_tex = 0;
  for (uint32_t i = 0; i < nparam; ++i) {
    if (std::find(rule->drop_params.begin(), rule->drop_params.end(), int(i)) != rule->drop_params.end()) continue;
    AppendBytes(out, e.subspan(poff + 16 * i, 16));
    ++kept_params;
  }
  for (uint32_t i = 0; i < ntex; ++i) {
    if (std::find(rule->drop_tex.begin(), rule->drop_tex.end(), int(i)) != rule->drop_tex.end()) continue;
    AppendBytes(out, e.subspan(toff + 4 * i, 4));
    ++kept_tex;
  }
  out.resize(Align(out.size(), 16), 0);
  PutBE32(out, 0x70, rule->new_key);
  PutBE32(out, 0x80, kept_params);
  PutBE32(out, 0x88, kept_tex);
  PutBE32(out, 0x8C, poff + 16 * kept_params);
  PutBE32(out, 0x94, uint32_t(out.size()));
  PutBE32(out, 0xB4, uint32_t(out.size()));
  return out;
}

Bytes ConvertScene(Span g, Span extra_nodes) {
  const uint32_t nrec = W(g, 0x4C), nnode = W(g, 0x6C), rec0 = W(g, 0x80);
  const size_t shift = extra_nodes.size();
  // The region that moves: from the end of GH5's node list up to the first record's third stream (4 KB aligned).
  const size_t nodes_end = W(g, 0x70) + 0x60 * size_t(nnode);
  const size_t stay_from = W(g, rec0 + 0x74);
  if (nodes_end > stay_from || stay_from > g.size() || shift > stay_from) Fail("a scene's layout not understood");
  Bytes out(g.begin(), g.begin() + nodes_end);
  AppendBytes(out, extra_nodes);
  AppendBytes(out, g.subspan(nodes_end, stay_from - nodes_end));
  // The moved region must still end before the data that stays: it pushes 0xEE padding past the boundary.
  for (size_t i = stay_from - shift; i < stay_from; ++i) {
    if (g[i] != 0xEE) Fail("no room for the extra nodes before the 4 KB boundary");
  }
  out.erase(out.begin() + stay_from, out.begin() + stay_from + shift);
  AppendBytes(out, g.subspan(stay_from));
  PutBE32(out, 0x6C, nnode + uint32_t(shift / 0x60));
  for (size_t f : kHeaderOffsets) PutBE32(out, f, W(g, f) + uint32_t(shift));
  const size_t sub = W(out, 0x74);
  PutBE32(out, sub, W(g, W(g, 0x74)) + uint32_t(shift));  // the sub-header's first word: the node list's size
  const size_t nrec0 = W(out, 0x80);
  for (uint32_t i = 0; i < nrec; ++i) {
    Bytes rec = ConvertRecord(g, rec0 + 0x90 * size_t(i));
    for (size_t f : {size_t(0x18), size_t(0x30)}) {  // offsets before the boundary moved with the region
      const uint32_t v = W(rec, f);
      if (v < stay_from) PutBE32(rec, f, v + uint32_t(shift));
    }
    if (nrec0 + 0x90 * size_t(i + 1) > out.size()) Fail("a mesh record past the scene's end");
    std::memcpy(out.data() + nrec0 + 0x90 * size_t(i), rec.data(), 0x90);
  }
  return out;
}

// --- the GH5 layout written (gh3_to_wor.to_gh5, ghm_to_wor.to_gh5) --------------------------------------------------

// A mesh as the GH5 layout holds it: its streams and its record's values.
struct Gh5Mesh {
  size_t record = 0;  // the source record: its first 16 bytes are the sphere
  Bytes a;            // stream A: the colour (when there is one) and the first UV set (two with two_uv)
  bool colour = false;
  bool two_uv = false;  // an instrument's chrome: the colour and two UV sets (WoR's GTR60_Neckhead's 000504FE)
  Bytes b;            // the triangle list
  uint32_t icount = 0, vcount = 0;
  uint32_t counts[4] = {};
  Bytes groups;       // stream C after its header
  float lo[3] = {}, hi[3] = {};
  uint32_t material = 0;
  uint32_t bones = 0;  // the record's +0x6C: 0x001E0000 | the highest bone << 8
};

// The skin in the GH5 layout: the materials, then the scene (the source scene's header at s0 with a node of our own,
// its sub-header, the records, the three arrays) and the meshes' streams, data offsets from the scene + 0x20.
Bytes BuildGh5Skin(Span g, size_t s0, const Bytes& matblock, uint32_t nmats, uint32_t node_key,
                   const std::vector<Gh5Mesh>& meshes) {
  Bytes out(0x80, 0);
  for (size_t i = 4; i < 0x20; i += 4) PutBE32(out, i, 0xFAAABACA);
  out.resize(0x90, 0);
  PutBE32(out, 0x80, 0x04100000 | nmats);
  PutBE32(out, 0x84, uint32_t(0x10 + matblock.size()));
  PutBE32(out, 0x88, 0x10);
  PutBE32(out, 0x8C, 0xFFFFFFFF);
  AppendBytes(out, matblock);
  const size_t s0n = Align(out.size(), 0x80);
  out.resize(s0n, 0);
  const size_t n = meshes.size();
  // The scene header, the node, the sub-header, a 0x20 block, the records, the three arrays.
  if (s0 + 0x90 > g.size()) Fail("a scene header past the file's end");
  Bytes scene(g.begin() + s0, g.begin() + s0 + 0x90);
  PutBE32(scene, 0x64, 0);
  Bytes node(0x60, 0);
  PutBE32(node, 4, node_key);
  PutBE32(node, 0x10, 0xFFFFFFFF);
  PutBE32(node, 0x14, 0xFFFFFFFF);
  const size_t gnode = s0 + W(g, s0 + 0x70), gsub = s0 + W(g, s0 + 0x74);
  if (gnode + 0x50 > g.size() || gsub + 0x60 > g.size()) Fail("a scene node past the file's end");
  std::memcpy(node.data() + 0x40, g.data() + gnode + 0x40, 0x10);
  Bytes sub(g.begin() + gsub, g.begin() + gsub + 0x60);
  PutBE32(sub, 0x4C, uint32_t(n));
  PutBE32(sub, 0x5C, 0xDEADDEAD);
  AppendBytes(scene, node);
  AppendBytes(scene, sub);
  scene.resize(scene.size() + 0x20, 0);
  PutBE32(scene, 0x6C, 1);
  PutBE32(scene, 0x70, 0x90);
  PutBE32(scene, 0x74, 0xF0);
  PutBE32(scene, 0x78, 0xFFFFFFFF);
  PutBE32(scene, 0x7C, 0x150);
  PutBE32(scene, 0x80, 0x170);
  PutBE32(scene, 0x4C, uint32_t(n));
  const size_t rec_at = scene.size();
  scene.resize(scene.size() + 0x90 * n, 0);
  const size_t a8c = scene.size();
  scene.resize(scene.size() + 4 * n, 0xEA);
  const size_t a48 = scene.size();
  for (size_t i = 0; i < n; ++i) AppendBE32(scene, uint32_t(i));
  const size_t a50 = scene.size();
  scene.resize(scene.size() + 4 * n, 0xFF);
  PutBE32(scene, 0x8C, uint32_t(a8c));
  PutBE32(scene, 0x48, uint32_t(a48));
  PutBE32(scene, 0x50, uint32_t(a50));
  const auto pad_to = [&](size_t x, uint8_t fill) {
    if (x > scene.size()) scene.resize(x, fill);
  };
  size_t prev = scene.size() - 0x20;
  for (size_t i = 0; i < n; ++i) {
    const Gh5Mesh& m = meshes[i];
    if (m.icount >= 0x10000) Fail("a mesh with too many triangles");
    Bytes bbox;
    for (int c = 0; c < 3; ++c) AppendLEF(bbox, m.lo[c]);
    AppendLEF(bbox, 1.0f);
    for (int c = 0; c < 3; ++c) AppendLEF(bbox, m.hi[c]);
    AppendLEF(bbox, 1.0f);
    const size_t nst = m.two_uv ? 12 : m.colour ? 8 : 4;
    const size_t aoff = Align(prev, 0x20) + 0x20;
    pad_to(aoff, i == 0 ? 0xAA : 0xEE);
    AppendBytes(scene, bbox);
    AppendBytes(scene, m.a);
    const size_t boff = aoff + m.a.size() + 0x20;
    AppendBytes(scene, Bytes(bbox.rbegin(), bbox.rend()));
    AppendBytes(scene, m.b);
    // The first mesh's third stream leaves room for 4 cloth control nodes (Gh5SkinToWor's extra nodes shift the
    // scene up to it; the boundary's own padding was too short for 3).
    const size_t coff = Align(boff + m.b.size() + 0x20 + (i == 0 ? 0x180 : 0), 0x1000);
    pad_to(coff, 0xEE);
    for (int k = 0; k < 4; ++k) AppendBE32(scene, 0xCAFEBAB4);
    for (int k = 0; k < 4; ++k) AppendBE32(scene, m.counts[k]);
    AppendBytes(scene, m.groups);
    prev = scene.size() - 0x20;
    Bytes rec(0x90, 0);
    std::memcpy(rec.data(), g.data() + m.record, 0x10);
    PutBE32(rec, 0x10, uint32_t(aoff));
    PutBE32(rec, 0x14, 0xFFFFFFFF);
    PutBE32(rec, 0x18, 0xFFFFFFFF);
    PutBE32(rec, 0x1C, uint32_t(m.a.size()));
    PutBE32(rec, 0x24, m.two_uv ? 0x000504FE : m.colour ? 0x000105FE : 0x000105EE);
    PutBE32(rec, 0x28, m.two_uv ? 0x2111 : 0x111);
    PutBE32(rec, 0x2C, uint32_t(0x100 + nst));
    PutBE32(rec, 0x30, uint32_t(boff));
    PutBE32(rec, 0x34, 0xFFFFFFFF);
    PutBE32(rec, 0x38, 0xFFFFFFFF);
    PutBE32(rec, 0x3C, uint32_t(m.b.size()));
    PutBE32(rec, 0x44, 0x102);
    PutBE32(rec, 0x48, 0x20040);
    PutBE32(rec, 0x50, m.material);
    PutBE32(rec, 0x58, 0xFF);
    PutBE32(rec, 0x60, (m.icount << 16) | m.vcount);
    PutBE32(rec, 0x68, 0xFF000000);
    PutBE32(rec, 0x6C, m.bones);
    PutBE32(rec, 0x74, uint32_t(coff));
    PutBE32(rec, 0x7C, 4);
    PutBE32(rec, 0x88, 0xFFFFFFFF);
    std::memcpy(scene.data() + rec_at + 0x90 * i, rec.data(), 0x90);
  }
  AppendBytes(out, scene);
  for (uint32_t v : {0x021400FEu, 0u, 0x14u, 0u, 0u}) AppendBE32(out, v);
  const uint32_t size = uint32_t(out.size() - 0x80 - 0x14);
  PutBE32(out, 0, size);
  PutBE32(out, s0n + 0x3C, size);
  return out;
}

// --- World Tour-era skins: GH Metallica's, GH Van Halen's (ghm_to_wor.py) --------------------------------------------

// World Tour-era template -> its float4 parameters kept, in WoR's order: the "standard" templates are GH III's without
// its first (debug) parameter; HairShader as GH III's.
const std::vector<std::pair<uint32_t, std::vector<int>>>& WtTemplates() {
  static const std::vector<std::pair<uint32_t, std::vector<int>>> t = {
      {0x852105C8, {0, 1, 2, 5, 6, 7, 8}},                    // SkinShader (11)
      {0xACD09A98, {0, 1, 2, 5, 6, 7, 8}},                    // SkinShader_VertexColor (11)
      {0x4EC03414, {0, 1, 2, 5, 6, 7, 8}},                    // (11, two matrix rows)
      {0xDB49C07A, {0, 1, 2, 5, 6, 7, 8}},                    // (11, 32 rows; no WoR skin uses it)
      {0x6F3F03F3, {0, 1, 2, 3, 4, 5, 7, 8, 9, 10, 11, 12}},  // HairShader (13)
      {0x96A8D9B5, {0, 1, 2, 5, 6, 7, 8, 9, 10, 11}},         // (14)
      {0x9C2D3C81, {0, 1, 2, 5, 6, 7, 8, 9, 10, 11}},         // (14)
      // SkinShaderEnvMap_Mask_VertexColor (GH Van Halen's Wolf, alternate look): GH5's list as it is; the GH5 -> WoR
      // step makes it SkinShaderEnvMap_Full_VertexColor without its fifth texture.
      {0x15DAE507, {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13}},
      // GH Van Halen's instruments' five templates: WoR's own instrument templates, the same parameter lists.
      {0x078B2497, {0, 1, 2, 3, 4, 5, 6, 7, 8}},
      {0x4D7335F8, {0, 1, 2, 3}},
      {0x67AA2AE2, {0, 1, 2, 3}},
      {0xF4E6DB51, {0, 1, 2, 3, 4}},
      {0xE0AB9772, {0}},
      // GH Metallica's instruments' other three: 97631405 with GH5's 14 parameters
      // (Gh5SkinToWor's rule then takes out 3, 4, 12 and 13, as for GH5's skins); 295D9C09 and 9893D156 one
      // parameter, as WoR's own skins that use them.
      {0x97631405, {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13}},
      {0x295D9C09, {0}},
      {0x9893D156, {0}},
      // D_N_S_4ChkBox (GH Van Halen's drum kits 1 and 4): four parameters, no rows and
      // four textures in GH Van Halen, GH Metallica and WoR alike.
      {0x1F7A935A, {0, 1, 2, 3}},
      // Wibble_D_N_S (Eddie Van Halen's drill): two parameters, eleven rows and
      // three textures in GH Van Halen and in WoR's own Z_GH6Intro alike.
      {0xB24EA1E3, {0, 1}},
  };
  return t;
}

// One World Tour-era material entry (GH5's layout: +0x78 its rows, +0x7C their place, +0x80 / +0x84 the parameters,
// +0x88 / +0x8C the textures, +0x94 / +0xB4 its size) with the parameters `keep` (their indexes, in that order).
Bytes ConvertWtMaterialKeeping(Span e, std::span<const int> keep) {
  const uint32_t tmpl = W(e, 0x70);
  const uint32_t rows = W(e, 0x78), roff = W(e, 0x7C), nparam = W(e, 0x80), poff = W(e, 0x84), ntex = W(e, 0x88),
                 toff = W(e, 0x8C);
  if (keep.empty() || *std::max_element(keep.begin(), keep.end()) >= int(nparam)) {
    Fail("material template " + Hex8(tmpl) + " with " + std::to_string(nparam) + " parameters");
  }
  if (rows > 64 || roff + 16 * size_t(rows) > e.size() || toff + 4 * size_t(ntex) > e.size()) {
    Fail("a material's layout not understood");
  }
  Bytes out(e.begin(), e.begin() + 0xD0);
  AppendBytes(out, e.subspan(roff, 16 * size_t(rows)));
  for (int i : keep) AppendBytes(out, e.subspan(poff + 16 * size_t(i), 16));
  const size_t tex_at = out.size();
  AppendBytes(out, e.subspan(toff, 4 * size_t(ntex)));
  out.resize(Align(out.size(), 16), 0);
  PutBE32(out, 0x7C, 0xD0);
  PutBE32(out, 0x80, uint32_t(keep.size()));
  PutBE32(out, 0x84, 0xD0 + 16 * rows);
  PutBE32(out, 0x8C, uint32_t(tex_at));
  PutBE32(out, 0x94, uint32_t(out.size()));
  PutBE32(out, 0xB4, uint32_t(out.size()));
  return out;
}

// The same with WoR's parameters for its template (ghm_to_wor.material).
Bytes ConvertWtMaterial(Span e) {
  const uint32_t tmpl = W(e, 0x70);
  const std::vector<int>* keep = nullptr;
  for (const auto& [key, k] : WtTemplates()) {
    if (key == tmpl) keep = &k;
  }
  if (!keep) Fail("material template " + Hex8(tmpl) + " not mapped yet");
  return ConvertWtMaterialKeeping(e, *keep);
}


}  // namespace

Mat4 Mat4::Identity() {
  Mat4 m;
  for (int i = 0; i < 4; ++i) m.m[i][i] = 1;
  return m;
}

Mat4 Mat4::operator*(const Mat4& b) const {
  Mat4 c;
  for (int i = 0; i < 4; ++i) {
    for (int j = 0; j < 4; ++j) {
      double s = 0;
      for (int k = 0; k < 4; ++k) s += m[i][k] * b.m[k][j];
      c.m[i][j] = s;
    }
  }
  return c;
}

Mat4 Mat4::Inverse() const {
  // LU with partial pivoting (the first largest pivot, as LAPACK's dgetf2), then the identity's columns solved.
  double a[4][4];
  std::memcpy(a, m, sizeof a);
  int perm[4] = {0, 1, 2, 3};
  for (int j = 0; j < 4; ++j) {
    int p = j;
    for (int i = j + 1; i < 4; ++i) {
      if (std::fabs(a[i][j]) > std::fabs(a[p][j])) p = i;
    }
    if (a[p][j] == 0) Fail("a bone's matrix cannot be inverted");
    if (p != j) {
      for (int k = 0; k < 4; ++k) std::swap(a[p][k], a[j][k]);
      std::swap(perm[p], perm[j]);
    }
    const double r = 1 / a[j][j];
    for (int i = j + 1; i < 4; ++i) a[i][j] *= r;
    for (int i = j + 1; i < 4; ++i) {
      for (int k = j + 1; k < 4; ++k) a[i][k] -= a[i][j] * a[j][k];
    }
  }
  Mat4 inv;
  for (int col = 0; col < 4; ++col) {
    double y[4];
    for (int i = 0; i < 4; ++i) y[i] = perm[i] == col ? 1 : 0;
    for (int i = 0; i < 4; ++i) {
      for (int k = 0; k < i; ++k) y[i] -= a[i][k] * y[k];
    }
    for (int i = 3; i >= 0; --i) {
      for (int k = i + 1; k < 4; ++k) y[i] -= a[i][k] * y[k];
      y[i] /= a[i][i];
    }
    for (int i = 0; i < 4; ++i) inv.m[i][col] = y[i];
  }
  return inv;
}

Skeleton ReadSkeleton(Span d) {
  Skeleton s;
  s.count = BE16(d, 6);
  for (int i = 0; i < 8; ++i) s.offsets[i] = W(d, 0x10 + 4 * i);
  for (int i = 0; i < s.count; ++i) {
    s.names.push_back(W(d, s.offsets[0] + 4 * i));
    s.parents.push_back(W(d, s.offsets[1] + 4 * i));
    std::array<double, 4> t, q;
    for (int k = 0; k < 4; ++k) {
      if (size_t(s.offsets[7]) + 16 * i + 16 > d.size() || size_t(s.offsets[6]) + 16 * i + 16 > d.size()) {
        Fail("a skeleton past the file's end");
      }
      t[k] = BEF(d, s.offsets[6] + 16 * i + 4 * k);
      q[k] = BEF(d, s.offsets[7] + 16 * i + 4 * k);
    }
    s.t.push_back(t);
    s.q.push_back(q);
  }
  return s;
}

std::vector<Mat4> Worlds(const Skeleton& s) {
  const auto idx = IndexOf(s.names);
  std::vector<Mat4> w(s.count);
  for (int i = 0; i < s.count; ++i) {
    const Mat4 l = Local(s.t[i], s.q[i]);
    auto it = idx.find(s.parents[i]);
    const int p = it == idx.end() ? -1 : it->second;
    if (p < 0 || p == i) {
      w[i] = l;
    } else {
      if (p > i) Fail("a bone before its parent");
      w[i] = l * w[p];
    }
  }
  return w;
}

std::map<uint32_t, std::array<double, 3>> BindPositions(const Skeleton& s) {
  const std::vector<Mat4> w = Worlds(s);
  std::map<uint32_t, std::array<double, 3>> out;
  for (int i = 0; i < s.count; ++i) out[s.names[i]] = {w[i].m[3][0], w[i].m[3][1], w[i].m[3][2]};
  return out;
}

std::set<uint32_t> InstrumentBones(Span guitar, Span drummer) {
  const Skeleton a = ReadSkeleton(guitar), b = ReadSkeleton(drummer);
  std::set<uint32_t> out;
  for (int i = 0; i < std::min(a.count, b.count); ++i) {
    double d = 0;
    for (int k = 0; k < 4; ++k) {
      d = std::max(d, std::fabs(a.t[i][k] - b.t[i][k]));
      d = std::max(d, std::fabs(a.q[i][k] - b.q[i][k]));
    }
    if (d > 1e-4) out.insert(a.names[i]);
  }
  return out;
}

int TakeLocalBones(std::vector<uint8_t>& skeleton, const Skeleton& reference, std::span<const char* const> bones) {
  const Skeleton own = ReadSkeleton(skeleton);
  const auto oidx = IndexOf(own.names), ridx = IndexOf(reference.names);
  int changed = 0;
  for (const char* bone : bones) {
    const auto o = oidx.find(Key(bone));
    const auto r = ridx.find(Key(bone));
    if (o == oidx.end() || r == ridx.end()) continue;
    double d = 0;
    for (int k = 0; k < 4; ++k) {
      d = std::max(d, std::fabs(own.t[o->second][k] - reference.t[r->second][k]));
      d = std::max(d, std::fabs(own.q[o->second][k] - reference.q[r->second][k]));
    }
    if (d <= 1e-4) continue;
    for (int k = 0; k < 4; ++k) {
      PutBEF(skeleton, own.offsets[6] + 16 * size_t(o->second) + 4 * k, float(reference.t[r->second][k]));
      PutBEF(skeleton, own.offsets[7] + 16 * size_t(o->second) + 4 * k, float(reference.q[r->second][k]));
    }
    ++changed;
  }
  return changed;
}

// WoR's 17 accessory bones (Bone_ACC_Head_01..09, _Torso_01..04, _Legs_01..04): the games of WoR's family hang
// their hair, coats and straps from them, each character's chains from its own bones (World Tour-era: the head, the
// jaw, the chest, a palm, a thigh), while many WoR skeletons park them all under the pelvis.
const std::set<uint32_t>& AccessoryBones() {
  static const std::set<uint32_t> keys = [] {
    std::set<uint32_t> k;
    for (int i = 1; i <= 9; ++i) k.insert(Key("Bone_ACC_Head_0" + std::to_string(i)));
    for (int i = 1; i <= 4; ++i) k.insert(Key("Bone_ACC_Torso_0" + std::to_string(i)));
    for (int i = 1; i <= 4; ++i) k.insert(Key("Bone_ACC_Legs_0" + std::to_string(i)));
    return k;
  }();
  return keys;
}

std::vector<uint8_t> BuildSkeleton(const Skeleton& gh3, Span reference, const std::set<uint32_t>& from_ref,
                                   const std::set<uint32_t>& keep_parents) {
  const Skeleton ref = ReadSkeleton(reference);
  const std::vector<Mat4> gw = Worlds(gh3);
  const auto gidx = IndexOf(gh3.names), ridx = IndexOf(ref.names);
  const int n = ref.count;
  std::vector<Mat4> w(n);
  Bytes out(reference.begin(), reference.end());
  for (int i = 0; i < n; ++i) {
    const uint32_t name = ref.names[i];
    uint32_t parent_name = ref.parents[i];
    // An accessory bone the character has keeps the character's parent (its hair follows its head, not the
    // reference's pelvis), where that parent comes before it in the reference's order.
    if (auto git = gidx.find(name);
        git != gidx.end() && (AccessoryBones().count(name) || keep_parents.count(name))) {
      const uint32_t own = gh3.parents[git->second];
      auto oit = ridx.find(own);
      if (own != parent_name && oit != ridx.end() && oit->second < i) {
        parent_name = own;
        if (ref.offsets[1] + 4 * size_t(i) + 4 > out.size()) Fail("a skeleton past the file's end");
        PutBE32(out, ref.offsets[1] + 4 * size_t(i), own);
      }
    }
    auto pit = ridx.find(parent_name);
    int p = pit == ridx.end() ? -1 : pit->second;
    if (p == i) p = -1;
    if (p > i) Fail("a bone before its parent");
    const Mat4 parent = p >= 0 ? w[p] : Mat4::Identity();
    auto git = gidx.find(name);
    if (git != gidx.end() && !from_ref.count(name)) {
      w[i] = gw[git->second];
    } else {  // WoR's own bone: its local transform from the reference
      w[i] = Local(ref.t[i], ref.q[i]) * parent;
    }
    const Mat4 l = w[i] * parent.Inverse();
    const std::array<double, 4> q = MatQuat(l);
    const Mat4 inv = w[i].Inverse();
    const size_t t_at = ref.offsets[6] + 16 * size_t(i), q_at = ref.offsets[7] + 16 * size_t(i);
    const size_t m_at = ref.offsets[5] + 64 * size_t(i);
    if (t_at + 16 > out.size() || q_at + 16 > out.size() || m_at + 64 > out.size()) {
      Fail("a skeleton past the file's end");
    }
    PutBEF(out, t_at, float(l.m[3][0]));
    PutBEF(out, t_at + 4, float(l.m[3][1]));
    PutBEF(out, t_at + 8, float(l.m[3][2]));
    PutBEF(out, t_at + 12, 1.0f);
    for (int k = 0; k < 4; ++k) PutBEF(out, q_at + 4 * k, float(q[k]));
    for (int r = 0; r < 4; ++r)
      for (int c = 0; c < 4; ++c) PutBEF(out, m_at + 16 * r + 4 * c, float(inv.m[r][c]));
  }
  return out;
}

std::vector<uint8_t> Gh3SkinToGh5(Span g, const Skeleton& gh3_skeleton, const std::vector<uint32_t>& wor_bones,
                                  uint32_t node_key, bool white_vertex_colour) {
  const Gh3Skin s = ReadGh3Skin(g);
  const size_t base = s.s0 + 0x20;
  const std::vector<uint8_t> bmap = BoneMap(gh3_skeleton, wor_bones);
  Bytes matblock;
  uint32_t nmats = 0;
  for (const Gh3Material& m : s.mats) {
    if (m.tmpl == 0) continue;
    AppendBytes(matblock, ConvertGh3Material(g, m));
    ++nmats;
  }
  std::vector<Gh5Mesh> meshes;
  for (const Gh3Record& r : s.recs) {
    Gh5Mesh m;
    m.record = r.at;
    m.vcount = r.vcount;
    m.material = r.mat;
    // Positions, groups and the bone remap.
    size_t p = base + r.c;
    for (int k = 0; k < 4; ++k) m.counts[k] = W(g, p - 0x10 + 4 * k);
    std::vector<int> classes;
    for (int k = 1; k <= 3; ++k) {
      if (m.counts[k] > 1u << 20) Fail("a skinning class count not understood");
      classes.insert(classes.end(), m.counts[k], k);
    }
    if (classes.size() != r.groups.size()) Fail("the skinning classes do not match the groups");
    for (int c = 0; c < 3; ++c) {
      m.lo[c] = std::numeric_limits<float>::infinity();
      m.hi[c] = -std::numeric_limits<float>::infinity();
    }
    uint32_t maxbone = 0;
    for (size_t gi = 0; gi < r.groups.size(); ++gi) {
      const Gh3Group& grp = r.groups[gi];
      const int k = classes[gi];
      uint8_t nb[4] = {grp.bones[0], grp.bones[1], grp.bones[2], grp.bones[3]};
      for (int j = 0; j < k; ++j) {
        if (grp.bones[j] >= bmap.size()) Fail("a vertex bound to a bone the skeleton lacks");
        nb[j] = bmap[grp.bones[j]];
        maxbone = std::max<uint32_t>(maxbone, nb[j]);
      }
      const Span verts = g.subspan(p + 16, 32 * size_t(grp.count));
      AppendBE32(m.groups, grp.count);
      m.groups.insert(m.groups.end(), nb, nb + 4);
      AppendBE32(m.groups, grp.count);
      AppendBE32(m.groups, 0xFACEF000);
      AppendBytes(m.groups, verts);
      for (uint32_t j = 0; j < grp.count; ++j) {
        for (int c = 0; c < 3; ++c) {
          const float v = BEF(verts, 32 * j + 4 * c);
          m.lo[c] = std::min(m.lo[c], v);
          m.hi[c] = std::max(m.hi[c], v);
        }
      }
      p += 16 + 32 * size_t(grp.count);
    }
    m.bones = 0x001E0000 | (maxbone << 8);
    // Stream A: the colour (if any) and the first UV set.
    const uint32_t st = r.astride;
    m.colour = (r.fmt & 0x10) != 0;
    const size_t nst = m.colour ? 8 : 4;
    if (st < nst) Fail("stream A narrower than its colour and UV");
    for (uint32_t j = 0; j < r.vcount; ++j) {
      const size_t at = base + r.a + st * size_t(j);
      if (m.colour && white_vertex_colour) {
        m.a.insert(m.a.end(), {0xFF, 0xFF, 0xFF, 0xFF});
        AppendBytes(m.a, g.subspan(at + 4, 4));
      } else {
        AppendBytes(m.a, g.subspan(at, nst));
      }
    }
    // Indices: strips to lists.
    std::vector<uint16_t> strip;
    uint32_t tris = 0;
    for (uint32_t k = 0; k <= r.icount; ++k) {
      const uint16_t x = k < r.icount ? BE16(g, base + r.b + 2 * k) : 0x7FFF;
      if (x != 0x7FFF) {
        strip.push_back(x);
        continue;
      }
      for (size_t t = 0; t + 2 < strip.size(); ++t) {
        const uint16_t t0 = strip[t], t1 = strip[t + 1], t2 = strip[t + 2];
        if (t0 == t1 || t1 == t2 || t0 == t2) continue;
        const uint16_t tri[3] = {t % 2 ? t1 : t0, t % 2 ? t0 : t1, t2};
        for (uint16_t v : tri) {
          m.b.push_back(uint8_t(v >> 8));
          m.b.push_back(uint8_t(v));
        }
        ++tris;
      }
      strip.clear();
    }
    m.icount = 3 * tris;
    meshes.push_back(std::move(m));
  }
  return BuildGh5Skin(g, s.s0, matblock, nmats, node_key, meshes);
}

namespace {

// A World Tour-era mesh record's fields: GH Metallica's, GH Van Halen's and Smash Hits' (2009) are 0x90 bytes; World
// Tour's own (2008) 0x70, its index stream's size not written (2 x the index count). Told apart by the scene's own
// stride: its records from +0x80 to the table at +0x8C (wt2008_to_gh5.py).
struct WtRecord {
  size_t size, A, asize, fmt, B, bsize, C, counts, mat, x68;  // bsize 0: none
};
constexpr WtRecord kRec90{0x90, 0x10, 0x1C, 0x24, 0x2C, 0x38, 0x7C, 0x5C, 0x4C, 0x68};
constexpr WtRecord kRec70{0x70, 0x10, 0x1C, 0x24, 0x58, 0, 0x5C, 0x44, 0x34, 0x50};

const WtRecord& RecordLayout(Span g, size_t s0) {
  const uint32_t n = std::max<uint32_t>(W(g, s0 + 0x4C), 1);
  return (W(g, s0 + 0x8C) - W(g, s0 + 0x80)) / n == 0x70 ? kRec70 : kRec90;
}

// WtSkinToGh5 and WtInstrumentToGh5: `instrument` keeps the source node's key, every record's vertex colours, and a
// chrome (4D7335F8) record's two UV sets (vh_to_wor.skinned).
Bytes WtToGh5(Span g, uint32_t node_key, bool instrument) {
  // The materials from 0x30 (the block's header at 0x20), each to WoR's parameters (an empty slot as it is).
  const uint32_t nmat = BE16(g, 0x22);
  Bytes matblock;
  size_t a = 0x30;
  for (uint32_t i = 0; i < nmat; ++i) {
    const uint32_t size = W(g, a + 0x94);
    if (size == 0 || a + size > g.size()) Fail("a material's size not understood");
    const Span e = g.subspan(a, size);
    if (W(e, 0x70)) {
      AppendBytes(matblock, ConvertWtMaterial(e));
    } else {
      AppendBytes(matblock, e);
    }
    a += size;
  }
  // The scene: found by its record word 0x000E0090 after the materials.
  static const uint8_t kWord[4] = {0x00, 0x0E, 0x00, 0x90};
  size_t at = std::string::npos;
  for (size_t p = a; p + 4 <= std::min(g.size(), a + 0x100); ++p) {
    if (std::memcmp(g.data() + p, kWord, 4) == 0) {
      at = p;
      break;
    }
  }
  if (at == std::string::npos || at < 0x30) Fail("no scene header after the materials");
  const size_t s0 = at - 0x30, base = s0 + 0x20;
  const uint32_t n = W(g, s0 + 0x4C);
  const size_t rec0 = s0 + W(g, s0 + 0x80);
  if (instrument) node_key = W(g, s0 + W(g, s0 + 0x70) + 4);
  static const uint8_t kCafe[16] = {0xCA, 0xFE, 0xBA, 0xB4, 0xCA, 0xFE, 0xBA, 0xB4,
                                    0xCA, 0xFE, 0xBA, 0xB4, 0xCA, 0xFE, 0xBA, 0xB4};
  // A material's template by its name (the source's entries from 0x30).
  auto template_of = [&](uint32_t name) {
    size_t e = 0x30;
    for (uint32_t k = 0; k < nmat; ++k) {
      if (W(g, e) == name) return W(g, e + 0x70);
      e += W(g, e + 0x94);
    }
    return 0u;
  };
  std::vector<Gh5Mesh> meshes;
  const WtRecord& L = RecordLayout(g, s0);
  for (uint32_t i = 0; i < n; ++i) {
    // The World Tour-era record: GH5's with one word less at +0x28 and three more at +0x6C (2009; World Tour's own
    // through kRec70).
    const size_t r = rec0 + L.size * size_t(i);
    Gh5Mesh m;
    m.record = r;
    const uint32_t A = W(g, r + L.A), asize = W(g, r + L.asize), fmt = W(g, r + L.fmt), B = W(g, r + L.B),
                   C = W(g, r + L.C), counts = W(g, r + L.counts);
    m.icount = counts >> 16;
    m.vcount = counts & 0xFFFF;
    const uint32_t bsize = L.bsize ? W(g, r + L.bsize) : 2 * m.icount;
    m.material = W(g, r + L.mat);
    m.bones = W(g, r + L.x68);
    if (m.vcount == 0 || asize % m.vcount != 0) Fail("stream A is not a whole number of vertices");
    const uint32_t st = asize / m.vcount;
    const bool src_colour = (fmt & 0x10) != 0;
    m.colour = src_colour;
    // Stream A: the colour (first, when there is one), a fourth word when fmt & 0x4000, then the UV sets (half2 each:
    // three with fmt's 0x2A0000, four with 0xAA0000): the first kept.
    const uint32_t uv = (src_colour ? 4u : 0u) + ((fmt & 0x4000) ? 4u : 0u);
    if (st < uv + 4 || base + A + asize > g.size()) Fail("stream A not understood");
    if (instrument) {
      int uv_sets = 0;
      for (int k = 0; k < 4; ++k) uv_sets += ((fmt >> (16 + 2 * k)) & 3) ? 1 : 0;
      // The vertex colours stay, white as they are: WoR's instrument shaders multiply by them, and without them (the
      // format WoR's own colourless parts have) GH Van Halen's guitars came out black, 2026-12-01.
      if (template_of(m.material) == 0x4D7335F8 && uv_sets >= 2) {
        if (!src_colour || st < uv + 8) Fail("a chrome mesh without its colour or its second UV set");
        m.two_uv = true;
      }
    }
    for (uint32_t j = 0; j < m.vcount; ++j) {
      const size_t v = base + A + st * size_t(j);
      if (m.colour) AppendBytes(m.a, g.subspan(v, 4));
      AppendBytes(m.a, g.subspan(v + uv, m.two_uv ? 8 : 4));
    }
    if (base + B + bsize > g.size() || bsize != 2 * m.icount) Fail("the index list not understood");
    AppendBytes(m.b, g.subspan(base + B, bsize));
    // Stream C: its header and its groups as they are, up to the vertices' end.
    const size_t p = base + C;
    if (p < 0x20 || p > g.size() || std::memcmp(g.data() + p - 0x20, kCafe, 16) != 0) {
      Fail("stream C without its header");
    }
    for (int k = 0; k < 4; ++k) m.counts[k] = W(g, p - 0x10 + 4 * k);
    for (int c = 0; c < 3; ++c) {
      m.lo[c] = std::numeric_limits<float>::infinity();
      m.hi[c] = -std::numeric_limits<float>::infinity();
    }
    size_t q = p;
    uint32_t total = 0;
    while (total < m.vcount) {
      const uint32_t cnt = W(g, q);
      if (W(g, q + 12) != 0xFACEF000 || q + 16 + 32 * size_t(cnt) > g.size()) Fail("a skinning group's header");
      for (uint32_t j = 0; j < cnt; ++j) {
        for (int c = 0; c < 3; ++c) {
          const float v = BEF(g, q + 16 + 32 * size_t(j) + 4 * c);
          m.lo[c] = std::min(m.lo[c], v);
          m.hi[c] = std::max(m.hi[c], v);
        }
      }
      total += cnt;
      q += 16 + 32 * size_t(cnt);
    }
    AppendBytes(m.groups, g.subspan(p, q - p));
    meshes.push_back(std::move(m));
  }
  return BuildGh5Skin(g, s0, matblock, nmat, node_key, meshes);
}

}  // namespace

std::vector<uint8_t> WtSkinToGh5(Span g, uint32_t node_key) { return WtToGh5(g, node_key, false); }

std::vector<uint8_t> WtInstrumentToGh5(Span g) { return WtToGh5(g, 0, true); }

std::vector<uint8_t> TexEntryToImg(Span tex, uint32_t key) {
  if (tex.size() < 16 || W(tex, 0) != 0xFACECAA7) Fail("not a texture dictionary");
  const uint32_t count = BE16(tex, 6), table = W(tex, 8);
  for (uint32_t n = 0; n < count; ++n) {
    const size_t e = table + size_t(n) * 40;
    if (e + 40 > tex.size()) Fail("a texture entry past the dictionary's end");
    if (W(tex, e + 4) != key) continue;
    const uint32_t header = W(tex, e + 28), size = W(tex, e + 32), data = W(tex, e + 36);
    if (size_t(header) + 0x34 > tex.size() || size_t(data) + size > tex.size()) Fail("a texture past the file's end");
    Bytes out(0x1000, 0);
    PutBE32(out, 0, 0x0A281100);
    std::memcpy(out.data() + 4, "emiT", 4);
    std::memcpy(out.data() + 8, tex.data() + e + 8, 0x10);
    PutBE32(out, 0x1C, 0x28);
    PutBE32(out, 0x20, size);
    std::memcpy(out.data() + 0x28, tex.data() + header, 0x34);
    out.insert(out.end(), tex.begin() + data, tex.begin() + data + size);
    return out;
  }
  Fail("no texture of that name in the dictionary");
  return {};
}

namespace {
// WtSkinWithoutRecords' and WtSkinOnlyRecords' record table: the records whose every skinning group's first bone is in
// `bones` (or that have none) kept (`keep_in`) or taken out, their streams left where they are.
Bytes WtSkinRecords(Span src, const std::set<uint32_t>& bones, bool keep_in) {
  Bytes g(src.begin(), src.end());
  const uint32_t nmat = BE16(g, 0x22);
  size_t a = 0x30;
  for (uint32_t i = 0; i < nmat; ++i) {
    const uint32_t size = W(g, a + 0x94);
    if (size == 0 || a + size > g.size()) Fail("a material's size not understood");
    a += size;
  }
  static const uint8_t kWord[4] = {0x00, 0x0E, 0x00, 0x90};
  const auto found = std::search(g.begin() + a, g.end(), kWord, kWord + 4);
  if (found == g.end() || size_t(found - g.begin()) < 0x30) Fail("no scene header after the materials");
  const size_t s0 = size_t(found - g.begin()) - 0x30, base = s0 + 0x20;
  const uint32_t n = W(g, s0 + 0x4C);
  const size_t rec0 = s0 + W(g, s0 + 0x80);
  const WtRecord& L = RecordLayout(g, s0);
  if (rec0 + L.size * size_t(n) > g.size()) Fail("a record table past the file's end");
  static const uint8_t kCafe[16] = {0xCA, 0xFE, 0xBA, 0xB4, 0xCA, 0xFE, 0xBA, 0xB4,
                                    0xCA, 0xFE, 0xBA, 0xB4, 0xCA, 0xFE, 0xBA, 0xB4};
  std::vector<Bytes> keep;
  for (uint32_t i = 0; i < n; ++i) {
    const size_t r = rec0 + L.size * size_t(i);
    const uint32_t C = W(g, r + L.C), vcount = W(g, r + L.counts) & 0xFFFF;
    bool all_in = true;
    if (C && base + C >= 0x20 && base + C <= g.size() &&
        std::memcmp(g.data() + base + C - 0x20, kCafe, 16) == 0) {
      size_t q = base + C;
      uint32_t total = 0;
      while (total < vcount) {
        if (q + 16 > g.size()) Fail("a skinning group past the file's end");
        const uint32_t count = W(g, q);
        if (count == 0) Fail("an empty skinning group");
        if (!bones.count(g[q + 4])) all_in = false;
        total += count;
        q += 16 + 32 * size_t(count);
      }
    }
    if (all_in == keep_in) keep.emplace_back(g.begin() + r, g.begin() + r + L.size);
  }
  for (size_t i = 0; i < keep.size(); ++i) std::copy(keep[i].begin(), keep[i].end(), g.begin() + rec0 + L.size * i);
  PutBE32(g, s0 + 0x4C, uint32_t(keep.size()));
  // The table after the records moved up with them: the stride stays what RecordLayout reads (nothing reads that table).
  if (!keep.empty()) PutBE32(g, s0 + 0x8C, W(g, s0 + 0x80) + uint32_t(L.size * keep.size()));
  return g;
}
}  // namespace

std::vector<uint8_t> WtSkinWithoutRecords(Span src, const std::set<uint32_t>& bones) {
  return WtSkinRecords(src, bones, false);
}

std::vector<uint8_t> WtSkinOnlyRecords(Span src, const std::set<uint32_t>& bones) {
  Bytes g = WtSkinRecords(src, bones, true);
  // The materials the records left name, the others out of the block (the scene is found after the materials by its
  // header word, and its offsets are its own, so it moves up with the rest of the file).
  const uint32_t nmat = BE16(g, 0x22);
  size_t a = 0x30;
  for (uint32_t i = 0; i < nmat; ++i) a += W(g, a + 0x94);
  static const uint8_t kWord[4] = {0x00, 0x0E, 0x00, 0x90};
  const auto found = std::search(g.begin() + a, g.end(), kWord, kWord + 4);
  if (found == g.end() || size_t(found - g.begin()) < 0x30) Fail("no scene header after the materials");
  const size_t s0 = size_t(found - g.begin()) - 0x30;
  const uint32_t n = W(g, s0 + 0x4C);
  if (n == 0) Fail("no mesh on those bones");
  const size_t rec0 = s0 + W(g, s0 + 0x80);
  const WtRecord& L = RecordLayout(g, s0);
  std::set<uint32_t> named;
  for (uint32_t i = 0; i < n; ++i) named.insert(W(g, rec0 + L.size * size_t(i) + L.mat));
  Bytes out(g.begin(), g.begin() + 0x30);
  uint32_t kept = 0;
  size_t e = 0x30;
  for (uint32_t i = 0; i < nmat; ++i) {
    const uint32_t size = W(g, e + 0x94);
    if (named.count(W(g, e))) {
      out.insert(out.end(), g.begin() + e, g.begin() + e + size);
      ++kept;
    }
    e += size;
  }
  if (kept != named.size()) Fail("a mesh's material not in the skin");
  out.insert(out.end(), g.begin() + a, g.end());
  out[0x22] = uint8_t(kept >> 8);
  out[0x23] = uint8_t(kept);
  return out;
}

std::vector<uint8_t> TakeKitBones(Span drummer, Span kit_bytes, int first, int last) {
  const Skeleton ours = ReadSkeleton(drummer), kit = ReadSkeleton(kit_bytes);
  if (last >= ours.count || last >= kit.count) Fail("a kit bone past a skeleton's bones");
  Bytes out(drummer.begin(), drummer.end());
  for (int i = first; i <= last; ++i) {
    if (ours.names[i] != kit.names[i]) Fail("a kit bone of another name");
    if (ours.parents[i] != ours.names[0] || kit.parents[i] != ours.names[0]) Fail("a kit bone not Control_Root's child");
    for (int k = 0; k < 4; ++k) {
      PutBEF(out, ours.offsets[6] + 16 * size_t(i) + 4 * k, float(kit.t[i][k]));
      PutBEF(out, ours.offsets[7] + 16 * size_t(i) + 4 * k, float(kit.q[i][k]));
    }
  }
  const std::vector<Mat4> w = Worlds(ReadSkeleton(out));
  for (int i = first; i <= last; ++i) {
    const Mat4 inv = w[i].Inverse();
    for (int r = 0; r < 4; ++r)
      for (int c = 0; c < 4; ++c) PutBEF(out, ours.offsets[5] + 64 * size_t(i) + 16 * r + 4 * c, float(inv.m[r][c]));
  }
  return out;
}

std::vector<uint8_t> WtInstrumentTex(Span tex) {
  std::vector<uint8_t> out(tex.begin(), tex.end());
  if (out.size() < 16 || W(out, 0) != 0xFACECAA7) throw std::runtime_error("not a texture dictionary");
  const uint32_t count = BE16(out, 6), table = W(out, 8);
  for (uint32_t n = 0; n < count; ++n) {
    const size_t entry = table + size_t(n) * 40;
    if (entry + 40 > out.size()) throw std::runtime_error("a texture entry past the dictionary's end");
    const size_t fetch = size_t(W(out, entry + 28)) + 28;   // the texture's header, its fetch constant at +28
    if (fetch + 24 > out.size()) throw std::runtime_error("a texture header past the dictionary's end");
    if ((W(out, fetch + 4) & 0x3F) != 3) continue;           // k_1_5_5_5
    const uint32_t d3 = W(out, fetch + 12);
    PutBE32(out, fetch + 12, (d3 & ~(7u << 10)) | (5u << 10));   // swizzle's alpha (bits 10-12) = constant 1
  }
  return out;
}

std::vector<uint32_t> SkinTextureKeys(Span skin) {
  if (skin.size() < 0x90) Fail("not a skin");
  std::vector<uint32_t> keys;
  const uint32_t count = BE16(skin, 0x82);
  size_t a = 0x90;
  for (uint32_t i = 0; i < count; ++i) {
    const uint32_t size = W(skin, a + 0x94);
    if (size == 0 || a + size > skin.size()) Fail("a material's size not understood");
    const uint32_t ntex = W(skin, a + 0x88), toff = W(skin, a + 0x8C);
    if (ntex > 64 || toff + 4 * size_t(ntex) > size) Fail("a material's textures not understood");
    for (uint32_t t = 0; t < ntex; ++t) {
      const uint32_t key = W(skin, a + toff + 4 * size_t(t));
      if (key && std::find(keys.begin(), keys.end(), key) == keys.end()) keys.push_back(key);
    }
    a += size;
  }
  return keys;
}

void UseWorCubeMap(std::vector<uint8_t>& skin, const std::set<uint32_t>& cubes) {
  if (skin.size() < 0x90) Fail("not a skin");
  const uint32_t count = BE16(skin, 0x82);
  size_t a = 0x90;
  for (uint32_t i = 0; i < count; ++i) {
    const uint32_t size = W(skin, a + 0x94);
    if (size == 0 || a + size > skin.size()) Fail("a material's size not understood");
    const uint32_t ntex = W(skin, a + 0x88), toff = W(skin, a + 0x8C);
    if (ntex > 64 || toff + 4 * size_t(ntex) > size) Fail("a material's textures not understood");
    for (uint32_t t = 0; t < ntex; ++t) {
      const size_t at = a + toff + 4 * size_t(t);
      if (cubes.count(W(skin, at))) PutBE32(skin, at, 0x7A3DD394);
    }
    a += size;
  }
}

std::vector<uint32_t> TexKeys(Span tex) {
  if (tex.size() < 16 || W(tex, 0) != 0xFACECAA7) Fail("not a texture dictionary");
  const uint32_t count = BE16(tex, 6), table = W(tex, 8);
  std::vector<uint32_t> keys;
  for (uint32_t n = 0; n < count; ++n) keys.push_back(W(tex, table + size_t(n) * 40 + 4));
  return keys;
}

std::vector<uint8_t> TexWithTexture(Span tex, Span from, uint32_t key) {
  constexpr size_t kEntry = 40, kHeader = 0x34, kPage = 0x1000;
  if (tex.size() < 0x1C || W(tex, 0) != 0xFACECAA7 || from.size() < 0x1C || W(from, 0) != 0xFACECAA7) {
    Fail("not a texture dictionary");
  }
  if (BE16(tex, 4) != BE16(from, 4)) Fail("texture dictionaries of two versions");
  // The texture to add: its entry, header and data (its mips inside the data).
  const uint32_t from_count = BE16(from, 6), from_table = W(from, 8);
  size_t source = SIZE_MAX;
  for (uint32_t n = 0; n < from_count && source == SIZE_MAX; ++n) {
    if (W(from, from_table + size_t(n) * kEntry + 4) == key) source = from_table + size_t(n) * kEntry;
  }
  if (source == SIZE_MAX) Fail("no texture " + Hex8(key) + " in the dictionary");
  const uint32_t src_header = W(from, source + 28), src_size = W(from, source + 32), src_data = W(from, source + 36),
                 src_mips = W(from, source + 24);
  if (src_size == 0 || size_t(src_data) + src_size > from.size() || size_t(src_header) + kHeader > from.size()) {
    Fail("texture " + Hex8(key) + " past its dictionary's end");
  }
  if (src_mips && (src_mips < src_data || src_mips >= src_data + src_size)) Fail("texture " + Hex8(key) + "'s mips outside its data");
  // Our dictionary's entries, headers and data (from the first 4 KB page after its headers to its end).
  const uint32_t count = BE16(tex, 6), table = W(tex, 8);
  const size_t old_base = Align(W(tex, 12), kPage);
  if (table + size_t(count) * kEntry > tex.size() || old_base > tex.size()) Fail("a texture dictionary's layout not understood");
  for (uint32_t n = 0; n < count; ++n) {
    const size_t e = table + size_t(n) * kEntry;
    const uint32_t mips = W(tex, e + 24), data = W(tex, e + 36);
    if (size_t(W(tex, e + 28)) + kHeader > tex.size() || data < old_base || (mips && mips < old_base)) {
      Fail("a texture dictionary's layout not understood");
    }
  }
  const uint32_t new_count = count + 1;
  uint32_t bits = 1;
  while ((1u << (bits - 1)) < new_count) ++bits;
  const size_t new_table = 0x38 + (size_t(12) << bits), headers = new_table + size_t(new_count) * kEntry,
               end = headers + size_t(new_count) * kHeader, new_base = Align(end, kPage);
  const size_t shift = new_base > old_base ? new_base - old_base : 0;
  const size_t base = old_base + shift;
  Bytes out(base, 0);
  PutBE32(out, 0, 0xFACECAA7);
  out[4] = tex[4];
  out[5] = tex[5];
  out[6] = uint8_t(new_count >> 8);
  out[7] = uint8_t(new_count);
  PutBE32(out, 8, uint32_t(new_table));
  PutBE32(out, 12, uint32_t(end));
  PutBE32(out, 16, 0xFFFFFFFF);
  PutBE32(out, 20, bits);
  PutBE32(out, 24, 0x1C);
  std::fill(out.begin() + 0x1C, out.begin() + new_table, uint8_t(0xEF));
  for (uint32_t n = 0; n < count; ++n) {
    const size_t e = table + size_t(n) * kEntry, o = new_table + size_t(n) * kEntry;
    std::memcpy(out.data() + o, tex.data() + e, kEntry);
    std::memcpy(out.data() + headers + size_t(n) * kHeader, tex.data() + W(tex, e + 28), kHeader);
    PutBE32(out, o + 28, uint32_t(headers + size_t(n) * kHeader));
    if (const uint32_t mips = W(tex, e + 24)) PutBE32(out, o + 24, uint32_t(mips + shift));
    PutBE32(out, o + 36, uint32_t(W(tex, e + 36) + shift));
  }
  out.insert(out.end(), tex.begin() + old_base, tex.end());
  // The added texture on the next page.
  const size_t at = Align(out.size(), kPage);
  out.resize(at, 0);
  out.insert(out.end(), from.begin() + src_data, from.begin() + src_data + src_size);
  out.resize(Align(out.size(), kPage), 0);
  const size_t o = new_table + size_t(count) * kEntry;
  std::memcpy(out.data() + o, from.data() + source, kEntry);
  std::memcpy(out.data() + headers + size_t(count) * kHeader, from.data() + src_header, kHeader);
  PutBE32(out, o + 28, uint32_t(headers + size_t(count) * kHeader));
  if (src_mips) PutBE32(out, o + 24, uint32_t(at + (src_mips - src_data)));
  PutBE32(out, o + 36, uint32_t(at));
  return out;
}

std::vector<uint8_t> Gh5MaterialToWor(Span material) { return ConvertMaterial(material); }

const std::map<uint32_t, uint32_t>& WtCharacterTemplates() {
  // Exactly ghm_to_wor.PARAMS's keys: WtTemplates' instrument templates (GH Van Halen's guitars, added for
  // WtInstrumentToGh5) are venue-like shaders to the venues' converter, never re-laid there.
  static const std::map<uint32_t, uint32_t> t = [] {
    static const uint32_t kCharacter[] = {0x852105C8, 0xACD09A98, 0x4EC03414, 0xDB49C07A,
                                          0x6F3F03F3, 0x96A8D9B5, 0x9C2D3C81, 0x15DAE507};
    std::map<uint32_t, uint32_t> m;
    for (const auto& [key, keep] : WtTemplates()) {
      if (std::find(std::begin(kCharacter), std::end(kCharacter), key) != std::end(kCharacter)) {
        m[key] = uint32_t(keep.size());
      }
    }
    return m;
  }();
  return t;
}

std::vector<uint8_t> WtMaterialToGh5(Span material) { return ConvertWtMaterial(material); }
std::vector<uint8_t> WtMaterialToGh5(Span material, std::span<const int> keep) {
  return ConvertWtMaterialKeeping(material, keep);
}

const std::set<uint32_t>& Gh5MaterialRuleTemplates() {
  static const std::set<uint32_t> t = [] {
    std::set<uint32_t> s;
    for (const MaterialRule& r : MaterialRules()) s.insert(r.key);
    return s;
  }();
  return t;
}

std::vector<uint8_t> Gh5SkinToWor(Span g, Span extra_nodes) {
  const uint32_t mb = W(g, 0x84);
  const size_t s0 = Align(0x80 + size_t(mb), 0x80);
  if (s0 > g.size()) Fail("a skin's materials past the file's end");
  Bytes mats;
  size_t a = 0x90;
  for (int i = 0; i < g[0x83]; ++i) {
    const uint32_t size = W(g, a + 0x94);
    if (size == 0 || a + size > g.size()) Fail("a material's size not understood");
    AppendBytes(mats, ConvertMaterial(g.subspan(a, size)));
    a += size;
  }
  if (a != 0x80 + size_t(mb)) Fail("the materials do not fill their block");
  const size_t new_mb = 0x10 + mats.size();
  const size_t s0n = Align(0x80 + new_mb, 0x80);
  Bytes head(g.begin(), g.begin() + 0x90);
  PutBE32(head, 0x84, uint32_t(new_mb));
  const uint32_t first = W(g, 0);
  if (first) PutBE32(head, 0, uint32_t(first - (s0 - s0n)));
  const uint8_t fill = 0x80 + mb < s0 ? g[0x80 + mb] : 0;
  Bytes scene = ConvertScene(g.subspan(s0), extra_nodes);
  if (first) PutBE32(scene, 0x3C, uint32_t(W(g, s0 + 0x3C) - (s0 - s0n)));  // the file's first word's size
  Bytes out = head;
  AppendBytes(out, mats);
  out.resize(out.size() + (s0n - 0x80 - new_mb), fill);
  AppendBytes(out, scene);
  out.resize(Align(out.size(), 0x20), 0);
  return out;
}

namespace {

// A float into IEEE half precision, rounded to the nearest even (Python's struct "e"); a value past its range fails.
uint16_t FloatToHalf(uint32_t x) {
  const uint32_t sign = (x >> 16) & 0x8000;
  uint32_t mant = x & 0x007FFFFF;
  const int exp = int((x >> 23) & 0xFF);
  if (exp == 0xFF) Fail("a vertex position not a number");
  const int e = exp - 127 + 15;
  if (e >= 0x1F) Fail("a vertex position past a half float's range");
  if (e <= 0) {
    if (exp == 0) return uint16_t(sign);
    const int shift = 14 - e;
    if (shift > 24) return uint16_t(sign);
    mant |= 0x00800000;
    uint32_t half = mant >> shift;
    const uint32_t rem = mant & ((1u << shift) - 1), halfway = 1u << (shift - 1);
    if (rem > halfway || (rem == halfway && (half & 1))) ++half;
    return uint16_t(sign | half);
  }
  uint32_t half = sign | (uint32_t(e) << 10) | (mant >> 13);
  const uint32_t rem = mant & 0x1FFF;
  if (rem > 0x1000 || (rem == 0x1000 && (half & 1))) ++half;
  if ((half & 0x7C00) == 0x7C00) Fail("a vertex position past a half float's range");
  return uint16_t(half);
}

}  // namespace

// static_gh5_to_wor.convert.
std::vector<uint8_t> Gh5StaticToWor(Span g) {
  if (g.size() < 0x90 || W(g, 0) != 0) Fail("not a static model");
  const uint32_t mb = W(g, 0x84);
  const size_t s0 = Align(0x80 + size_t(mb), 0x80);
  if (s0 + 0x84 > g.size()) Fail("a static model's scene past the file's end");
  Bytes mats;
  size_t a = 0x90;
  for (int i = 0; i < g[0x83]; ++i) {
    const uint32_t size = W(g, a + 0x94);
    if (size == 0 || a + size > g.size()) Fail("a material's size not understood");
    AppendBytes(mats, ConvertMaterial(g.subspan(a, size)));
    a += size;
  }
  if (a != 0x80 + size_t(mb)) Fail("the materials do not fill their block");
  const size_t new_mb = 0x10 + mats.size();
  const size_t s0n = Align(0x80 + new_mb, 0x80);
  Bytes head(g.begin(), g.begin() + 0x90);
  PutBE32(head, 0x84, uint32_t(new_mb));
  const uint8_t fill = 0x80 + mb < s0 ? g[0x80 + mb] : 0;
  const Span sc = g.subspan(s0);
  auto slice = [&](size_t from, size_t to) {   // the Python's sc[from:to]
    to = std::min(to, sc.size());
    return from < to ? sc.subspan(from, to - from) : Span();
  };
  const uint32_t nrec = W(sc, 0x4C), r0 = W(sc, 0x80);
  if (nrec == 0 || r0 + 0x90 * size_t(nrec) > sc.size()) Fail("a static model's records not understood");
  std::vector<Span> recs;
  for (uint32_t i = 0; i < nrec; ++i) recs.push_back(sc.subspan(r0 + 0x90 * i, 0x90));
  std::vector<uint32_t> order(nrec);
  for (uint32_t i = 0; i < nrec; ++i) order[i] = i;
  std::stable_sort(order.begin(), order.end(), [&](uint32_t x, uint32_t y) { return W(recs[x], 0x10) < W(recs[y], 0x10); });
  constexpr size_t D = 0x20;   // the records' offsets count from here
  const uint32_t first = W(recs[order[0]], 0x10);
  if (D + first > sc.size()) Fail("a static model's data not understood");
  Bytes out(sc.begin(), sc.begin() + D + first);
  const uint32_t pre = W(sc, 0x7C);
  if (pre + 12 > out.size()) Fail("a static model's header not understood");
  PutBE32(out, pre, 0x947D3610);
  PutBE32(out, pre + 4, 0xFFFFFFFF);
  PutBE32(out, pre + 8, 0);
  std::vector<Bytes> rec_out(nrec);
  for (size_t n = 0; n < order.size(); ++n) {
    const Span r = recs[order[n]];
    const uint32_t vb = W(r, 0x10), vsize = W(r, 0x1C), ib = W(r, 0x30), isize = W(r, 0x3C);
    const uint32_t icount = uint32_t(r[0x60]) << 8 | r[0x61], vcount = uint32_t(r[0x62]) << 8 | r[0x63];
    if (vcount == 0 || vsize % vcount || vsize / vcount < 16) Fail("a static model's vertices not understood");
    const uint32_t stride = vsize / vcount;
    Bytes rec(0x90, 0);
    std::copy(r.begin(), r.begin() + 0x14, rec.begin());
    PutBE32(rec, 0x14, ((stride - 4) << 24) | vcount);
    std::copy(r.begin() + 0x20, r.begin() + 0x24, rec.begin() + 0x20);
    PutBE32(rec, 0x24, W(r, 0x24) | 0x8001);
    std::copy(r.begin() + 0x28, r.begin() + 0x2C, rec.begin() + 0x28);
    std::copy(r.begin() + 0x30, r.begin() + 0x54, rec.begin() + 0x30);
    PutBE32(rec, 0x54, 0xFFFFFFFF);
    PutBE32(rec, 0x58, 0xFFFFFFFF);
    std::copy(r.begin() + 0x5C, r.begin() + 0x60, rec.begin() + 0x5C);
    std::copy(r.begin() + 0x7C, r.begin() + 0x80, rec.begin() + 0x64);
    PutBE32(rec, 0x68, 0xFFFFFFFF);
    PutBE32(rec, 0x78, icount);
    PutBE32(rec, 0x7C, vcount << 16);
    PutBE32(rec, 0x80, W(r, 0x68) >> 16);
    rec[0x85] = r[0x6D];
    rec[0x86] = r[0x6E];
    if (n) {
      // up to the indices' end rounded up to 0x10, + 0x20: the source's bytes after its indices, zeros past its gap
      const Span prev = recs[order[n - 1]];
      const size_t count = Align(out.size() - D, 0x10) - (out.size() - D) + 0x20;
      const size_t src_end = W(prev, 0x30) + size_t(W(prev, 0x3C));
      const Span gap = slice(D + src_end, D + std::min<size_t>(src_end + count, vb));
      AppendBytes(out, gap);
      out.resize(out.size() + (count - gap.size()), 0);
    }
    PutBE32(rec, 0x10, uint32_t(out.size() - D));
    if (D + size_t(vb) + vsize > sc.size()) Fail("a static model's vertices past its end");
    for (size_t at = D + vb; at < D + size_t(vb) + vsize; at += stride) {
      for (int c = 0; c < 3; ++c) {
        const uint16_t hf = FloatToHalf(W(sc, at + 4 * c));
        out.push_back(uint8_t(hf >> 8));
        out.push_back(uint8_t(hf));
      }
      out.push_back(0x3C);
      out.push_back(0x00);
      out.insert(out.end(), sc.begin() + at + 12, sc.begin() + at + stride);
    }
    AppendBytes(out, slice(D + vb + size_t(vsize), D + vb + size_t(vsize) + 0x20));
    PutBE32(rec, 0x30, uint32_t(out.size() - D));
    AppendBytes(out, slice(D + ib, D + size_t(ib) + isize));
    rec_out[order[n]] = std::move(rec);
  }
  for (uint32_t i = 0; i < nrec; ++i) std::copy(rec_out[i].begin(), rec_out[i].end(), out.begin() + r0 + 0x90 * i);
  const uint32_t q = W(sc, 0x78);
  out.resize(Align(out.size(), 0x80), 0);
  PutBE32(out, 0x78, uint32_t(out.size()));
  AppendBytes(out, slice(q, size_t(q) + 0x200));
  Bytes body = head;
  AppendBytes(body, mats);
  body.resize(body.size() + (s0n - 0x80 - new_mb), fill);
  AppendBytes(body, out);
  PutBE32(body, s0n + 0x3C, uint32_t(body.size() - 0x80));
  return body;
}

std::vector<uint8_t> Gh5EyeCubeMaps(Span g) {
  Bytes out(g.begin(), g.end());
  if (out.size() < 0x90) return out;
  size_t a = 0x90;
  const uint32_t count = uint32_t(out[0x82]) << 8 | out[0x83];
  for (uint32_t i = 0; i < count && a + 0xB8 <= out.size(); ++i) {
    const uint32_t size = W(out, a + 0x94);
    if (size == 0) break;
    const uint32_t tmpl = W(out, a + 0x70);
    if ((tmpl == 0x96A8D9B5 || tmpl == 0x9C2D3C81) && W(out, a + 0xA4) == 0 && W(out, a + 0x88) > 3) {
      const size_t t = a + W(out, a + 0x8C) + 12;
      if (t + 4 <= out.size() && W(out, t) == 0xDEC273CB) PutBE32(out, t, 0x7A3DD394);
    }
    a += size;
  }
  return out;
}

int Gh5NodeRoom(Span g) {
  const size_t s0 = Align(0x80 + size_t(W(g, 0x84)), 0x80);
  if (s0 + 0x84 > g.size()) Fail("a skin's scene past the file's end");
  const Span sc = g.subspan(s0);
  const size_t rec0 = W(sc, 0x80);
  if (rec0 + 0x78 > sc.size()) Fail("a mesh record past the scene's end");
  const size_t stay_from = W(sc, rec0 + 0x74);
  if (stay_from > sc.size()) Fail("a scene's layout not understood");
  size_t n = 0;
  while (n < stay_from && sc[stay_from - 1 - n] == 0xEE) ++n;
  return int(n / 0x60);
}

}  // namespace gh
