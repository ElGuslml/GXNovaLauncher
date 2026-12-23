// venue_wt.h's scenes and skins. Follows our wt_scene.py (is_wt, is_wt_skin, convert) and wt_skin.py (convert,
// prop_to_gh5) step by step, through the character converter's C++ (gh_models.h: ghm_to_wor.material / to_gh5,
// skin_gh5_to_wor.convert_material / convert). Checked byte for byte against the prototype on every World Tour-era .scn
// and .skin of GH Metallica's and GH Van Halen's zones (54 scenes, 140 skins, 2026-12-05).

#include <algorithm>
#include <bit>
#include <cstring>
#include <map>
#include <set>
#include <stdexcept>
#include <string>

#include "gh_formats.h"
#include "gh_models.h"
#include "venue_wt.h"

namespace launcher::venue_wt {
namespace {

[[noreturn]] void Fail(const std::string& what) { throw std::runtime_error("World Tour model: " + what); }

uint32_t W(Span b, size_t at) {
  if (at + 4 > b.size()) Fail("a read past the file's end");
  return gh::BE32(b, at);
}

uint16_t H(Span b, size_t at) {
  if (at + 2 > b.size()) Fail("a read past the file's end");
  return gh::BE16(b, at);
}

void PW(Bytes& b, size_t at, uint32_t v) {
  if (at + 4 > b.size()) Fail("a write past the data's end");
  gh::PutBE32(b, at, v);
}

void Append(Bytes& out, Span b) { out.insert(out.end(), b.begin(), b.end()); }

// The prototype's slice g[from:to]: clamped to the data, as Python's.
Span Slice(Span g, size_t from, size_t to) {
  from = std::min(from, g.size());
  to = std::min(std::max(to, from), g.size());
  return g.subspan(from, to - from);
}

// g.find(b"\x00\x0e\x00\x90", from): the scene header's record word (+0x30), anywhere after the materials.
size_t FindSceneWord(Span g, size_t from) {
  static const uint8_t kWord[4] = {0x00, 0x0E, 0x00, 0x90};
  if (from > g.size()) return std::string::npos;
  const auto it = std::search(g.begin() + from, g.end(), kWord, kWord + 4);
  return it == g.end() ? std::string::npos : size_t(it - g.begin());
}

// shift_format: WT's vertex format word -> WoR's: each 2-bit code of the high halfword `10` -> `01`.
uint32_t ShiftFormat(uint32_t fmt) { return ((fmt >> 16) >> 1) << 16 | (fmt & 0xFFFF); }

// --- scenes (wt_scene.py) ---------------------------------------------------------------------------------------------

// record: one WT static mesh record (0x90) in WoR's layout.
Bytes Record(Span r) {
  Bytes out(0x90, 0);
  std::memcpy(out.data(), r.data(), 0x14);  // the bounding sphere, the vertex stream's offset
  const uint32_t counts = W(r, 0x5C);
  const uint32_t icount = counts >> 16, vcount = counts & 0xFFFF;
  const uint32_t size = W(r, 0x1C);
  const uint32_t stride = vcount ? size / vcount : 0;
  if (vcount != 0 && size % vcount != 0) Fail("the vertex stream is not a whole number of vertices");
  if (vcount != 0 && W(r, 0x28) != 0x100 + stride) Fail("a record's +0x28 is not 0x100 + the stride");
  PW(out, 0x14, (stride << 24) | vcount);
  std::memcpy(out.data() + 0x20, r.data() + 0x20, 4);
  PW(out, 0x24, ShiftFormat(W(r, 0x24)));
  std::memcpy(out.data() + 0x30, r.data() + 0x2C, 0x24);  // index buffers, sizes, flags, the material
  PW(out, 0x54, 0xFFFFFFFF);
  PW(out, 0x58, 0xFFFFFFFF);
  std::memcpy(out.data() + 0x5C, r.data() + 0x58, 4);
  std::memcpy(out.data() + 0x64, r.data() + 0x84, 4);  // 4 (13 with a second index buffer)
  std::memcpy(out.data() + 0x68, r.data() + 0x7C, 4);  // -1
  PW(out, 0x78, icount);
  PW(out, 0x7C, vcount << 16);
  out[0x82] = 0xFF;  // as every WoR record
  return out;
}

// The jumbotron's screens (Gustavo, Dallas: the camera pictures much darker than the lit stage): their material is
// D_1VertexColorOnly as WoR's (the texture times the vertex color, white here, times one float4, 1, 1, 1, 1), the
// texture the jumbotron viewport's picture (GH Van Halen's tex\JumboTronScreen_D.dds, GH Metallica's
// tex\zones\Z_Justice\RMM_Jumbotron.dds): that float4's color times 2 (the prototype's WT_JUMBO_GAIN default).
constexpr uint32_t kJumbotronTextures[] = {0xA3BA10C0, 0x478C339A};
constexpr uint32_t kD1VertexColorOnly = 0x295D9C09;
constexpr float kJumbotronGain = 2.0f;

void AppendBEF(Bytes& out, float f) {
  uint32_t u;
  std::memcpy(&u, &f, 4);
  gh::AppendBE32(out, u);
}

Bytes JumbotronGain(Bytes e) {
  Bytes one4;
  for (int i = 0; i < 4; ++i) AppendBEF(one4, 1.0f);
  if (e.size() != 0xF0 || W(e, 0x70) != kD1VertexColorOnly) return e;
  const uint32_t tex = W(e, 0xE0);
  if (std::find(std::begin(kJumbotronTextures), std::end(kJumbotronTextures), tex) == std::end(kJumbotronTextures)) {
    return e;
  }
  if (!std::equal(one4.begin(), one4.end(), e.begin() + 0xD0)) return e;
  Bytes gain;
  for (float f : {kJumbotronGain, kJumbotronGain, kJumbotronGain, 1.0f}) AppendBEF(gain, f);
  std::copy(gain.begin(), gain.end(), e.begin() + 0xD0);
  return e;
}

// Paint the artists hid with an opacity of almost 0 (GH Metallica's Meadowlands: yellow squares over the stage's grates,
// 0.54, 0.54, 0.54, 0.001). WoR draws the stage's meshes again, added, in the spotlights' light, with the material's
// color and without its opacity, and the squares showed: their color made black, which adds nothing there. World Tour's
// engine draws that light on quads of its own. D_3ChkBox_Pass0 only: its one parameter is that color.
constexpr uint32_t kD3ChkBoxPass0 = 0xE0AB9772;
constexpr uint32_t kBlendModeBlend = 3;
constexpr float kHiddenOpacity = 1.0f / 255.0f;

Bytes HiddenPaint(Bytes e) {
  if (W(e, 0x70) != kD3ChkBoxPass0 || W(e, 0x80) != 1 || W(e, 0xA8) != kBlendModeBlend) return e;
  const size_t color = W(e, 0x84);
  if (color + 16 > e.size()) return e;
  const float opacity = std::bit_cast<float>(W(e, color + 12));
  if (!(opacity >= 0.0f && opacity <= kHiddenOpacity)) return e;
  std::fill_n(e.begin() + color, 12, uint8_t(0));
  return e;
}

// GH Smash Hits' scene templates WoR lacks or uses with other counts (wt_scene.GHSH_TEMPLATES): the parameters kept,
// and WoR's template in its place. D_LM (diffuse, a "shadow map" and a tiling parameter; not in WoR's MaterialLibrary)
// as WoR's D_3ChkBox_Pass0 with the colour only (every D_LM tiling is 1, 1, 1, 1); D_N_S_E_1 without its 5th parameter
// (m_emittanceIntensity, 0; WoR's has 5).
struct ShTemplate {
  uint32_t key;
  std::span<const int> keep;
  uint32_t wor;
};
constexpr int kKeepDLm[] = {0};
constexpr int kKeepDNSE1[] = {0, 1, 2, 3, 5};
constexpr ShTemplate kGhshTemplates[] = {{0xF7541074, kKeepDLm, 0xE0AB9772}, {0xBDD39A88, kKeepDNSE1, 0xBDD39A88}};

// material: a WT material entry in WoR's: GH Smash Hits' templates above, the parameter list WoR's where a character
// template's count differs, then GH5 -> WoR's rules, then the jumbotron's gain and the hidden paint.
Bytes SceneMaterial(Span e0) {
  Bytes sh;
  Span e = e0;
  for (const ShTemplate& t : kGhshTemplates) {
    if (W(e, 0x70) == t.key && W(e, 0x80) != t.keep.size()) {
      sh = gh::WtMaterialToGh5(e, t.keep);
      PW(sh, 0x70, t.wor);
      e = sh;
      break;
    }
  }
  const auto& chars = gh::WtCharacterTemplates();
  const auto it = chars.find(W(e, 0x70));
  Bytes m = it != chars.end() && W(e, 0x80) != it->second ? gh::WtMaterialToGh5(e) : Bytes(e.begin(), e.end());
  return HiddenPaint(JumbotronGain(gh::Gh5MaterialToWor(m)));
}

// --- skins (wt_skin.py) -----------------------------------------------------------------------------------------------

// materials: the WT material entries from 0x30 (each its size at +0x94) and where they end.
std::vector<Span> Materials(Span g, size_t* end) {
  const uint32_t nmat = H(g, 0x22);
  std::vector<Span> out;
  size_t a = 0x30;
  for (uint32_t i = 0; i < nmat; ++i) {
    const uint32_t size = W(g, a + 0x94);
    if (size < 0x74 || a + size > g.size()) Fail("a material's size not understood");
    out.push_back(g.subspan(a, size));
    a += size;
  }
  if (end) *end = a;
  return out;
}

// is_character: every material a character template the character converter maps (ghm_to_wor.PARAMS), or empty.
bool IsCharacter(Span g) {
  for (Span m : Materials(g, nullptr)) {
    const uint32_t t = W(m, 0x70);
    if (t && !gh::WtCharacterTemplates().count(t)) return false;
  }
  return true;
}

// SKIN_TEMPLATES: the character templates (ghm_to_wor.PARAMS) and the GH5 -> WoR rules' skin shaders.
bool IsSkinTemplate(uint32_t t) {
  return gh::WtCharacterTemplates().count(t) || gh::Gh5MaterialRuleTemplates().count(t);
}

// prop_material: a WT material entry in GH5's: a character template's parameter list mapped where its count differs
// (as the scenes'), the others as they are (the GH5 -> WoR step applies its own rules after).
Bytes PropMaterial(Span e) {
  const auto& chars = gh::WtCharacterTemplates();
  const auto it = chars.find(W(e, 0x70));
  if (it != chars.end() && W(e, 0x80) != it->second) return gh::WtMaterialToGh5(e);
  return Bytes(e.begin(), e.end());
}

void AppendLEF(Bytes& out, float f) {
  uint32_t u;
  std::memcpy(&u, &f, 4);
  for (int i = 0; i < 4; ++i) out.push_back(uint8_t(u >> (8 * i)));
}

// prop_to_gh5: ghm_to_wor.to_gh5 with stream A kept whole (its format shifted, its stride its own) unless the mesh's
// material is a character shader, the record's flags word and the scene node's name the source's.
Bytes PropToGh5(Span g) {
  size_t a = 0;
  const std::vector<Span> mats = Materials(g, &a);
  const uint32_t nmat = uint32_t(mats.size());
  Bytes matblock;
  std::map<uint32_t, uint32_t> mat_template;  // a material's name -> its template (the last of a name)
  for (Span m : mats) {
    Append(matblock, PropMaterial(m));
    mat_template[W(m, 0)] = W(m, 0x70);
  }
  const size_t at = FindSceneWord(g, a);
  if (at == std::string::npos || at < 0x30) Fail("no scene header");
  const size_t s0 = at - 0x30, base = s0 + 0x20;
  Bytes out(0x80, 0);
  for (size_t i = 4; i < 0x20; i += 4) PW(out, i, 0xFAAABACA);
  out.resize(0x90, 0);
  PW(out, 0x80, 0x04100000 | nmat);
  PW(out, 0x84, uint32_t(0x10 + matblock.size()));
  PW(out, 0x88, 0x10);
  PW(out, 0x8C, 0xFFFFFFFF);
  Append(out, matblock);
  const size_t s0n = gh::Align(out.size(), 0x80);
  out.resize(s0n, 0);
  const uint32_t n = W(g, s0 + 0x4C);
  const size_t rec0 = s0 + W(g, s0 + 0x80);
  if (W(g, s0 + 0x6C) != 1) Fail("a skin of " + std::to_string(W(g, s0 + 0x6C)) + " nodes");
  if (s0 + 0x90 > g.size()) Fail("a scene header past the file's end");
  Bytes hdr(g.begin() + s0, g.begin() + s0 + 0x90);
  PW(hdr, 0x64, 0);
  const size_t gnode = s0 + W(g, s0 + 0x70);
  Bytes node(0x60, 0);
  PW(node, 4, W(g, gnode + 4));
  PW(node, 0x10, 0xFFFFFFFF);
  PW(node, 0x14, 0xFFFFFFFF);
  if (gnode + 0x50 > g.size()) Fail("a scene node past the file's end");
  std::memcpy(node.data() + 0x40, g.data() + gnode + 0x40, 0x10);
  const size_t gsub = s0 + W(g, s0 + 0x74);
  if (gsub + 0x60 > g.size()) Fail("a scene's sub-header past the file's end");
  Bytes sub(g.begin() + gsub, g.begin() + gsub + 0x60);
  PW(sub, 0x4C, n);
  PW(sub, 0x5C, 0xDEADDEAD);
  Bytes scene = hdr;
  Append(scene, node);
  Append(scene, sub);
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
  for (uint32_t i = 0; i < n; ++i) gh::AppendBE32(scene, i);
  const size_t a50 = scene.size();
  scene.resize(scene.size() + 4 * size_t(n), 0xFF);
  PW(scene, 0x8C, uint32_t(a8c));
  PW(scene, 0x48, uint32_t(a48));
  PW(scene, 0x50, uint32_t(a50));
  const auto pad_to = [&](size_t x, uint8_t fill) {
    if (x > scene.size()) scene.resize(x, fill);
  };
  static const uint8_t kCafe[16] = {0xCA, 0xFE, 0xBA, 0xB4, 0xCA, 0xFE, 0xBA, 0xB4,
                                    0xCA, 0xFE, 0xBA, 0xB4, 0xCA, 0xFE, 0xBA, 0xB4};
  size_t prev = scene.size() - 0x20;
  for (uint32_t i = 0; i < n; ++i) {
    const size_t r = rec0 + 0x90 * size_t(i);
    const uint32_t A = W(g, r + 0x10), asize = W(g, r + 0x1C), fmt = W(g, r + 0x24), B = W(g, r + 0x2C),
                   bsize = W(g, r + 0x38), C = W(g, r + 0x7C);
    const uint32_t counts_word = W(g, r + 0x5C);
    const uint32_t ic = counts_word >> 16, vc = counts_word & 0xFFFF;
    if (vc == 0) Fail("a mesh without vertices");
    const uint32_t st = asize / vc;
    if (st * vc != asize) Fail("stream A is not a whole number of vertices");
    if (W(g, r + 0x28) != 0x100 + st) Fail("a record's +0x28 is not 0x100 + the stride");
    const Span B5 = Slice(g, base + B, base + B + bsize);
    Bytes A5;
    uint32_t fmt5, st5, desc;
    const auto tmpl = mat_template.find(W(g, r + 0x4C));
    if (tmpl != mat_template.end() && IsSkinTemplate(tmpl->second)) {
      // A character shader (The Forum's black truck: SkinShaderEnvMap_Mask): its first UV set and the colour, as the
      // character converter writes a skin's vertices (GH5's and WoR's skins: 000105EE / 000105FE with +0x28 0x111).
      const bool colour = (fmt & 0x10) != 0;
      const Span src = Slice(g, base + A, base + A + asize);
      const size_t uv = (colour ? 4 : 0) + ((fmt & 0x4000) ? 4 : 0);
      for (uint32_t j = 0; j < vc; ++j) {
        if (colour) Append(A5, Slice(src, size_t(st) * j, size_t(st) * j + 4));
        Append(A5, Slice(src, size_t(st) * j + uv, size_t(st) * j + uv + 4));
      }
      fmt5 = colour ? 0x000105FE : 0x000105EE;
      st5 = colour ? 8 : 4;
      desc = 0x111;
    } else {
      // The venues' shaders: every element kept, the format shifted; +0x28 0, as WT has no word for it (the scenes,
      // and 7 of GH5's 9 props of such formats).
      const Span src = Slice(g, base + A, base + A + asize);
      A5.assign(src.begin(), src.end());
      fmt5 = ShiftFormat(fmt);
      st5 = st;
      desc = 0;
    }
    const size_t p = base + C;
    if (p < 0x20 || p > g.size() || std::memcmp(g.data() + p - 0x20, kCafe, 16) != 0) {
      Fail("stream C without its header");
    }
    uint32_t counts[4];
    for (int k = 0; k < 4; ++k) counts[k] = W(g, p - 0x10 + 4 * k);
    // The positions' bounds as Python's min() / max() take them: from the first, a later one only when smaller /
    // larger.
    float lo[3] = {}, hi[3] = {};
    bool first = true;
    uint32_t total = 0;
    size_t q = p;
    while (total < vc) {
      const uint32_t cnt = W(g, q);
      if (W(g, q + 12) != 0xFACEF000) Fail("a skinning group's header");
      for (uint32_t j = 0; j < cnt; ++j) {
        const size_t v = q + 16 + 32 * size_t(j);
        if (v + 12 > g.size()) Fail("a read past the file's end");
        for (int k = 0; k < 3; ++k) {
          const float f = gh::BEF(g, v + 4 * k);
          if (first) {
            lo[k] = hi[k] = f;
          } else {
            if (f < lo[k]) lo[k] = f;
            if (f > hi[k]) hi[k] = f;
          }
        }
        first = false;
      }
      total += cnt;
      q += 16 + 32 * size_t(cnt);
    }
    if (first) Fail("a mesh without positions");
    const Span groups = Slice(g, p, q);
    Bytes bbox;
    for (int k = 0; k < 3; ++k) AppendLEF(bbox, lo[k]);
    AppendLEF(bbox, 1.0f);
    for (int k = 0; k < 3; ++k) AppendLEF(bbox, hi[k]);
    AppendLEF(bbox, 1.0f);
    const size_t aoff = gh::Align(prev, 0x20) + 0x20;
    pad_to(aoff, i == 0 ? 0xAA : 0xEE);
    Append(scene, bbox);
    Append(scene, A5);
    const size_t boff = aoff + A5.size() + 0x20;
    Append(scene, Bytes(bbox.rbegin(), bbox.rend()));
    Append(scene, B5);
    const size_t coff = gh::Align(boff + B5.size() + 0x20, 0x1000);
    pad_to(coff, 0xEE);
    for (int k = 0; k < 4; ++k) gh::AppendBE32(scene, 0xCAFEBAB4);
    for (int k = 0; k < 4; ++k) gh::AppendBE32(scene, counts[k]);
    Append(scene, groups);
    prev = scene.size() - 0x20;
    Bytes rec(0x90, 0);
    if (r + 0x10 > g.size()) Fail("a mesh record past the file's end");
    std::memcpy(rec.data(), g.data() + r, 0x10);
    PW(rec, 0x10, uint32_t(aoff));
    PW(rec, 0x14, 0xFFFFFFFF);
    PW(rec, 0x18, 0xFFFFFFFF);
    PW(rec, 0x1C, uint32_t(A5.size()));
    PW(rec, 0x24, fmt5);
    PW(rec, 0x28, desc);
    PW(rec, 0x2C, 0x100 + st5);
    PW(rec, 0x30, uint32_t(boff));
    PW(rec, 0x34, 0xFFFFFFFF);
    PW(rec, 0x38, 0xFFFFFFFF);
    PW(rec, 0x3C, uint32_t(B5.size()));
    PW(rec, 0x44, W(g, r + 0x40));
    PW(rec, 0x48, W(g, r + 0x44));
    PW(rec, 0x50, W(g, r + 0x4C));
    PW(rec, 0x58, 0xFF);
    PW(rec, 0x60, (ic << 16) | vc);
    PW(rec, 0x68, 0xFF000000);
    PW(rec, 0x6C, W(g, r + 0x68));
    PW(rec, 0x74, uint32_t(coff));
    PW(rec, 0x7C, 4);
    PW(rec, 0x88, 0xFFFFFFFF);
    std::memcpy(scene.data() + rec_at + 0x90 * size_t(i), rec.data(), 0x90);
  }
  Append(out, scene);
  for (uint32_t v : {0x021400FEu, 0u, 0x14u, 0u, 0u}) gh::AppendBE32(out, v);
  const uint32_t size = uint32_t(out.size() - 0x80 - 0x14);
  PW(out, 0, size);
  PW(out, s0n + 0x3C, size);
  return out;
}

// wt70.record_size: 0x70 or 0x90, the size for which every record's +0x28 is 0x100 + its stride (0 for neither).
size_t RecordSize(Span g, size_t s0) {
  const Span s = g.subspan(s0);
  const uint32_t nrec = W(s, 0x4C), rec0 = W(s, 0x80);
  for (const auto& [size, counts] : {std::pair<size_t, size_t>{0x90, 0x5C}, {0x70, 0x44}}) {
    bool ok = true;
    for (uint32_t i = 0; i < nrec && ok; ++i) {
      const size_t r = rec0 + size * size_t(i);
      if (r + size > s.size()) {
        ok = false;
        break;
      }
      const uint32_t vc = W(s, r + counts) & 0xFFFF;
      if (vc && (W(s, r + 0x1C) % vc || W(s, r + 0x28) != 0x100 + W(s, r + 0x1C) / vc)) ok = false;
    }
    if (ok) return size;
  }
  return 0;
}

}  // namespace

Bytes ToWt90(Span g, int* quads) {
  if (quads) *quads = -1;
  if (g.size() < 0x28) return Bytes(g.begin(), g.end());
  const size_t at = FindSceneWord(g, 0x20 + size_t(W(g, 0x24)));
  if (at == std::string::npos || at < 0x30) return Bytes(g.begin(), g.end());
  const size_t s0 = at - 0x30;
  if (RecordSize(g, s0) != 0x70) return Bytes(g.begin(), g.end());
  Bytes s(g.begin() + s0, g.end());
  const uint32_t nrec = W(s, 0x4C), rec0 = W(s, 0x80);
  std::vector<Bytes> recs;
  for (uint32_t i = 0; i < nrec; ++i) recs.emplace_back(s.begin() + rec0 + 0x70 * i, s.begin() + rec0 + 0x70 * (i + 1));
  s.resize(gh::Align(s.size(), 0x80), 0);
  const size_t new0 = s.size();
  int q = 0;
  for (const Bytes& r : recs) {
    // wt70.record90: WT 0x00-0x2B as they are, 0x2C-0x57 -> 0x44-0x6F, 0x5C-0x6F -> 0x7C-0x8F, the index buffer (+0x58)
    // -> +0x2C, then GH Van Halen's words: a second buffer -1, -1, the buffer's size (2 x icount), 0, 0x102 (one buffer).
    Bytes o(0x90, 0);
    std::copy(r.begin(), r.begin() + 0x2C, o.begin());
    std::copy(r.begin() + 0x2C, r.begin() + 0x58, o.begin() + 0x44);
    std::copy(r.begin() + 0x5C, r.begin() + 0x70, o.begin() + 0x7C);
    const uint32_t ic = W(r, 0x44) >> 16;
    PW(o, 0x2C, W(r, 0x58));
    PW(o, 0x30, 0xFFFFFFFF);
    PW(o, 0x34, 0xFFFFFFFF);
    PW(o, 0x38, 2 * ic);
    PW(o, 0x3C, 0);
    PW(o, 0x40, 0x102);
    q += W(r, 0x64) == 13 ? 1 : 0;
    Append(s, o);
  }
  PW(s, 0x80, uint32_t(new0));
  if (quads) *quads = q;
  Bytes out(g.begin(), g.begin() + s0);
  Append(out, s);
  return out;
}

bool IsWtScene(Span g) {
  static const uint8_t kFill[4] = {0xFA, 0xAA, 0xBA, 0xCA};
  return g.size() > 0x30 && gh::BE32(g, 0) == 0 && std::memcmp(g.data() + 4, kFill, 4) == 0 &&
         (gh::BE32(g, 0x20) >> 16) == 0x0410;
}

bool IsWtSkin(Span g) {
  static const uint8_t kFill[4] = {0xFA, 0xAA, 0xBA, 0xCA};
  return g.size() > 0x90 && std::memcmp(g.data() + 4, kFill, 4) == 0 && (gh::BE32(g, 0x20) >> 16) == 0x0410;
}

Bytes WtSceneToWor(Span g, int* records) {
  if (!IsWtScene(g)) Fail("not a World Tour scene");
  const uint32_t nmat = H(g, 0x22), mb = W(g, 0x24);
  size_t a = 0x30;
  Bytes mats;
  for (uint32_t i = 0; i < nmat; ++i) {
    const uint32_t size = W(g, a + 0x94);
    if (size < 0x74 || a + size > g.size()) Fail("a material's size not understood");
    Append(mats, SceneMaterial(g.subspan(a, size)));
    a += size;
  }
  if (a != 0x20 + size_t(mb)) Fail("materials do not fill their block");
  const size_t at = FindSceneWord(g, a);
  if (at == std::string::npos) Fail("no scene header");
  const size_t s0 = at - 0x30;
  const size_t new_mb = 0x10 + mats.size();
  const size_t s0n = gh::Align(0x80 + new_mb, 0x80);
  Bytes out(0x80, 0);
  std::memcpy(out.data() + 4, g.data() + 4, 0x1C);
  Bytes block(g.begin() + 0x20, g.begin() + 0x30);
  PW(block, 4, uint32_t(new_mb));
  Bytes scene(g.begin() + s0, g.end());
  PW(scene, 0x64, 0);
  // +0x78: GH5's and WoR's scenes point to an extra block there, WT's hold 0, which the loader (sub_82585628) would
  // take for the scene's own start (two divisions by its zero element size a scene): -1, none, as the character
  // converter's skins have it.
  if (W(scene, 0x78) == 0) PW(scene, 0x78, 0xFFFFFFFF);
  const uint32_t nrec = W(scene, 0x4C), rec0 = W(scene, 0x80);
  if (H(scene, 0x32) != 0x90) Fail("record size");
  for (uint32_t i = 0; i < nrec; ++i) {
    const size_t q = rec0 + 0x90 * size_t(i);
    if (q + 0x90 > scene.size()) Fail("a mesh record past the scene's end");
    const Bytes r = Record(Span(scene).subspan(q, 0x90));
    std::memcpy(scene.data() + q, r.data(), 0x90);
  }
  Append(out, block);
  Append(out, mats);
  out.resize(s0n, 0);
  Append(out, scene);
  out.resize(gh::Align(out.size(), 0x20), 0);
  PW(out, s0n + 0x3C, uint32_t(out.size() - 0x80));
  if (records) *records = int(nrec);
  return out;
}

Bytes WtZoneSkinToWor(Span g, bool* character) {
  if (IsCharacter(g)) {
    // The scene node's own name, as prop_to_gh5 keeps it.
    size_t end = 0;
    Materials(g, &end);
    const size_t at = FindSceneWord(g, end);
    if (at == std::string::npos || at < 0x30) Fail("no scene header");
    const size_t s0 = at - 0x30;
    const uint32_t node_key = W(g, s0 + W(g, s0 + 0x70) + 4);
    if (character) *character = true;
    return gh::Gh5SkinToWor(gh::WtSkinToGh5(g, node_key));
  }
  if (character) *character = false;
  return gh::Gh5SkinToWor(PropToGh5(g));
}

}  // namespace launcher::venue_wt
