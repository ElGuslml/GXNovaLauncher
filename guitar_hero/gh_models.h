// Characters' skeletons and meshes between Guitar Hero games (character_import.cpp): GH III's .skin to the GH5 layout
// and the GH5 layout to Warriors of Rock's, a WoR skeleton (.ske) for another game's character. Our own reading of the
// formats (GHWoRRecomp's local_docs/87, "Step 1" to "Step 3"; its Python prototype gh3_to_wor.py, gh3_skin.py and
// skin_gh5_to_wor.py, which these follow step by step). Errors are thrown as std::runtime_error.

#pragma once

#include <array>
#include <cstdint>
#include <map>
#include <set>
#include <span>
#include <vector>

namespace gh {

// A 4x4 matrix in the games' row-vector convention (the translation in the last row).
struct Mat4 {
  double m[4][4] = {};
  static Mat4 Identity();
  Mat4 operator*(const Mat4& b) const;
  Mat4 Inverse() const;  // LU with partial pivoting
};

// A .ske: its bones' name keys, their parents' (by name; the root its own or none), and each bone's local
// translation and rotation (a quaternion x, y, z, w) as the file holds them.
struct Skeleton {
  int count = 0;
  uint32_t offsets[8] = {};
  std::vector<uint32_t> names, parents;
  std::vector<std::array<double, 4>> t, q;
};
Skeleton ReadSkeleton(std::span<const uint8_t> ske);
// Each bone's bind pose in the world (parents first, as the files order them).
std::vector<Mat4> Worlds(const Skeleton& s);
// The bones' bind positions by name.
std::map<uint32_t, std::array<double, 3>> BindPositions(const Skeleton& s);

// `skeleton` (a .ske's bytes) with the named bones' local translation and rotation taken from `reference` (a
// skeleton of the same family, the bones by name) where they differ; every other byte as it is. The count changed.
int TakeLocalBones(std::vector<uint8_t>& skeleton, const Skeleton& reference, std::span<const char* const> bones);

// WoR's 17 accessory bones' name keys (Bone_ACC_Head_01..09, _Torso_01..04, _Legs_01..04).
const std::set<uint32_t>& AccessoryBones();

// The bones a game's guitar and drummer skeletons of one character place differently (the instrument, the mic, IK).
std::set<uint32_t> InstrumentBones(std::span<const uint8_t> guitar, std::span<const uint8_t> drummer);
// A WoR skeleton for another game's character: the reference's (WoR's own skeleton of a character) names, parents
// and the bones the character lacks or `from_ref` names; every other bone where the character has it in the world.
// An accessory bone (Bone_ACC_*) the character has keeps the character's own parent, and so does a bone in
// `keep_parents` (a GHWT:DE custom's, whose skeleton is WoR's own format: Spongebob's face hangs from his chest).
std::vector<uint8_t> BuildSkeleton(const Skeleton& character, std::span<const uint8_t> reference,
                                   const std::set<uint32_t>& from_ref, const std::set<uint32_t>& keep_parents = {});

// GH III's character .skin in the GH5 layout: its materials mapped to WoR's templates, its vertices' bones to the
// WoR skeleton's (`wor_bones`, by name), its strips to triangle lists; `node_key` the scene node's name.
// `white_vertex_colour`: GH III's baked shading in the vertex colours made white (WoR's shaders multiply it).
std::vector<uint8_t> Gh3SkinToGh5(std::span<const uint8_t> skin, const Skeleton& gh3_skeleton,
                                  const std::vector<uint32_t>& wor_bones, uint32_t node_key,
                                  bool white_vertex_colour = true);
// A World Tour-era character .skin (GH Metallica's, unwrapped: its materials at 0x20) in the GH5 layout: its materials
// with WoR's parameters, its records in GH5's layout, stream A to the colour and the first UV set; the skinning groups
// (the band skeleton's 128 bones, in WoR's order) and the triangle lists as they are; `node_key` the node's name.
std::vector<uint8_t> WtSkinToGh5(std::span<const uint8_t> skin, uint32_t node_key);
// A World Tour-era instrument part (GH Van Halen's: every vertex rigid on Bone_Guitar_Body) in the GH5 layout, as
// WoR's own skinned instrument parts: the source node's key, the vertex colours kept (WoR's instrument shaders multiply
// by them), a chrome (4D7335F8) record's two UV sets too (GHWoRRecomp's local_docs/94, vh_to_wor.skinned).
std::vector<uint8_t> WtInstrumentToGh5(std::span<const uint8_t> part);
// A World Tour-era skin with the mesh records whose every skinning group's first bone is in `bones` (or that have
// none) taken out of its record table, their streams left where they are, unreferenced: Lars Ulrich's kit without
// his sticks, which WoR draws as their own part (GHWoRRecomp's local_docs/114, kit_to_wor.without_records).
std::vector<uint8_t> WtSkinWithoutRecords(std::span<const uint8_t> skin, const std::set<uint32_t>& bones);
// The opposite: only the mesh records whose every skinning group's first bone is in `bones`, and only the materials
// they name (the others taken out of the material block, the rest of the file moved up as it is): Eddie Van Halen's
// drill out of GH Van Halen's EddieDrill skin, its three meshes rigid on bone_ik_hand_guitar_r (GHWoRRecomp's
// local_docs/164 section 3, local_docs/182). Throws when no record is left.
std::vector<uint8_t> WtSkinOnlyRecords(std::span<const uint8_t> skin, const std::set<uint32_t>& bones);
// `drummer` (a WoR drummer .ske) with the local translation and rotation of bones [first, last] (Control_Root's
// children, the same names in both) as `kit` has them, and their inverse world matrices made again: a drummer at his
// own kit's layout (kit_to_wor.kit_skeleton).
std::vector<uint8_t> TakeKitBones(std::span<const uint8_t> drummer, std::span<const uint8_t> kit, int first, int last);
// The texture of a .tex dictionary whose entry has the name key `key` as a standalone .img, as WoR's create-a-part
// composer reads its layer and base images: the entry's header (0x0A281100, the same size and format words, the texture
// header at 0x28, the data's size), the texture header as the .tex has it, zeros to 0x1000, the data. WoR's own .img
// files differ from that only in a tag word and the mip address word, which the loader fills in (GHWoRRecomp's
// local_docs/121, tex_to_img.py: 379 of WoR's 407 pairs).
std::vector<uint8_t> TexEntryToImg(std::span<const uint8_t> tex, uint32_t key);
// A World Tour-era instrument part's .tex as WoR's instruments have theirs: each 1_5_5_5 texture (the painted
// diffuse) read with its alpha a constant 1 (the fetch constant's swizzle 0x60A -> 0xA0A, as all 631 of WoR's), since
// WoR's instrument shaders use that alpha and GH Van Halen's 1-bit alpha is mostly 0 (a black guitar otherwise).
std::vector<uint8_t> WtInstrumentTex(std::span<const uint8_t> tex);
// The texture keys a WoR-layout .skin's materials name (Gh5SkinToWor's output: the materials from 0x90, their count
// at 0x82, each its size at +0x94 and its textures' keys at +0x8C, their count at +0x88), each once, in the
// materials' order; 0 left out.
std::vector<uint32_t> SkinTextureKeys(std::span<const uint8_t> skin);
// The texture keys of a .tex dictionary, in its table's order.
std::vector<uint32_t> TexKeys(std::span<const uint8_t> tex);
// `tex` with the texture `key` of the dictionary `from` (the same version) added after its own, the dictionary laid
// out again as the games lay theirs: the header (FACECAA7, version, count, the table's offset, the headers' end,
// FFFFFFFF, the runtime hash's size in bits for that count, 0x1C), that hash (0x1C + 12 << bits bytes of 0xEF), the
// 40-byte entries (+24 the mips' offset, +28 the texture header's, +32 the data's size, +36 its offset), the 0x34-byte
// texture headers, the data from the next 4 KB page (moved down by whole pages when the headers grew past their first
// page, each entry's offsets with it), the added texture's data (its mips inside it) on the next page after, the file
// padded to a page. Throws when the texture is not there or its mips are outside its data.
std::vector<uint8_t> TexWithTexture(std::span<const uint8_t> tex, std::span<const uint8_t> from, uint32_t key);
// The World Tour-era character templates (the prototype's ghm_to_wor.PARAMS: SkinShader, HairShader, the eyes' ...;
// not the instrument templates WtInstrumentToGh5 also maps) and how many float4 parameters WoR's version of each has.
// The venues' converter (venue_wt_models.cpp) tells a character's material from a venue's by these, and re-lays a
// material only where its count differs.
const std::map<uint32_t, uint32_t>& WtCharacterTemplates();
// One World Tour-era material entry (GH5's layout, from its start) with WoR's float4 parameters (ghm_to_wor.material):
// WtSkinToGh5's and WtInstrumentToGh5's own step, for the venues' scenes and props. Throws for a template it does not
// map (one of WtCharacterTemplates or GH Van Halen's instrument templates).
std::vector<uint8_t> WtMaterialToGh5(std::span<const uint8_t> material);
// The same with the parameters `keep` (their indexes, in that order) whatever its template (GH Smash Hits' scene
// templates WoR uses with fewer parameters: venue_wt_models.cpp).
std::vector<uint8_t> WtMaterialToGh5(std::span<const uint8_t> material, std::span<const int> keep);
// The templates Gh5MaterialToWor re-lays (skin_gh5_to_wor.MATERIAL_RULES's keys): character shaders too.
const std::set<uint32_t>& Gh5MaterialRuleTemplates();
// A .skin in the GH5 layout (GH5's, Band Hero's, Gh3SkinToGh5's or WtSkinToGh5's) in WoR's; `extra_nodes` WoR node
// records (0x60 each) after the skin's own (a cloth's control nodes).
std::vector<uint8_t> Gh5SkinToWor(std::span<const uint8_t> skin, std::span<const uint8_t> extra_nodes = {});
// A GH5 / Band Hero static model (an instrument's part: word 0 is 0, no skinning) in WoR's static layout: the
// materials as Gh5SkinToWor's, each vertex's position 3 x float32 -> 4 x float16 (x, y, z, 1.0), the stride 4
// smaller, the format | 0x8001, the data laid out again (GHWoRRecomp's local_docs/126 "C"; Panchovix's appendix B,
// read for the facts). Throws std::runtime_error when the file is not one.
std::vector<uint8_t> Gh5StaticToWor(std::span<const uint8_t> model);
// One material of a GH5-layout file (a .skin's or a static scene's .scn) in WoR's layout (the two templates whose
// parameters differ re-laid; the others as they are): Gh5SkinToWor's, for the venues' scenes (venue_import.cpp).
std::vector<uint8_t> Gh5MaterialToWor(std::span<const uint8_t> material);
// GH5's and Band Hero's own skins, before Gh5SkinToWor: an opaque eye material (96A8D9B5, 9C2D3C81) whose fourth
// texture, its cube slot, is DEC273CB takes WoR's cube map 7A3DD394, as WoR's re-exported Eddie_1 does (Panchovix's
// finding: the eyes draw white otherwise; GHWoRRecomp's local_docs/95). The same size.
std::vector<uint8_t> Gh5EyeCubeMaps(std::span<const uint8_t> skin);
// How many 0x60-byte nodes (a cloth's control nodes) Gh5SkinToWor can insert in a GH5-layout skin: the 0xEE padding
// before its first record's third stream, a 4 KB boundary the data before it moves down to.
int Gh5NodeRoom(std::span<const uint8_t> skin);

}  // namespace gh
