// A GHWT:DE custom character's skins (the PC World Tour layout) in the GH5 layout, for Gh5SkinToWor (gh_models.h):
// GHWoRRecomp's Python prototype wtde_skin.py and meshsimplify.py, step by step (local_docs/124). Based on
// KleitonMustaine's research (github.com/KleitonMustaine/Guitar-Hero-WoR-Character-conversion): the PC skin is
// big-endian with the 360 World Tour material block at 0x20, 112-byte mesh records and 56-byte float vertices; this code
// is our own. Too large meshes are simplified with meshoptimizer (MIT, thirdparty/meshoptimizer). Errors are thrown as
// std::runtime_error.

#pragma once

#include <array>
#include <cstdint>
#include <set>
#include <span>
#include <vector>

#include "gh_models.h"

namespace gh {

// One mesh of a PC skin: its record's fields, its skinning groups (4 bone indices, the vertices: 14 values each,
// position, normal, tangent, bitangent as columns of three vec4 rows, then the weights w0, w1), the vertices' colour
// and first UV set, its triangle list.
struct WtdeMesh {
  std::array<uint8_t, 16> sphere{};
  uint32_t material = 0;
  uint32_t counts[4] = {};  // stream C's header: 0, then the 1-, 2- and 3-bone groups
  struct Group {
    std::array<uint8_t, 4> bones{};
    std::vector<std::array<double, 14>> verts;
  };
  std::vector<Group> groups;
  std::vector<std::array<uint8_t, 4>> colour;
  std::vector<std::array<double, 2>> uv;
  std::vector<uint32_t> indices;
  size_t vcount = 0;
};
struct WtdeSkin {
  std::vector<std::vector<uint8_t>> mats;  // the material entries as they are
  size_t scene = 0;                        // the scene's offset
  std::vector<WtdeMesh> meshes;
};
WtdeSkin ReadWtdeSkin(std::span<const uint8_t> skin);

// What a skin's meshes take in a GH5-layout file: 40 bytes a vertex, 2 an index (the rest of the file is its fixed
// part), for the import's aim at a size.
size_t WtdeMeshBytes(const std::vector<std::span<const uint8_t>>& skins);
// The texture keys of the materials of card meshes (hair: a translucent material, or a mesh of many small pieces):
// their textures are reduced last.
std::set<uint32_t> WtdeCardTextures(const std::vector<std::span<const uint8_t>>& skins);

// One GH5-layout skin of a character's PC skins (character.ini's Mesh= lines, the first's scene header): their
// materials joined (one entry a checksum, WoR's parameters), their meshes after each other with `ratio` of their
// triangles (below 1: simplified; a card mesh card by card), translucent meshes last with their cards from the inside
// out and their blend 3 written as 9 (local_docs/124 "Dante's hair"); `rebind`, when not empty, per bone the matrix
// moving a vertex from the bind its skin was made in to the skeleton's (a T-pose brought to the A-pose).
std::vector<uint8_t> WtdeSkinsToGh5(const std::vector<std::span<const uint8_t>>& skins, uint32_t node_key,
                                    const std::vector<Mat4>& rebind, double ratio);

}  // namespace gh
