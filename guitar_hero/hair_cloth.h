// An imported character's moving hair: a Warriors of Rock cloth file (.clt) made from the character's own converted
// skin and skeleton (character_import.cpp). Our own design (GHWoRRecomp's local_docs/93; its Python prototype
// hair_clt.py, which this follows step by step, and the .clt format in local_docs/90). Errors are thrown as
// std::runtime_error.

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

#include "gh_models.h"

namespace gh {

// A skin's cloth control node (0x60 bytes): one per cloth piece, as WoR's skins with cloth have (Gh5SkinToWor's
// extra nodes); `control` the piece's control key (Control_Hair, Control_Torso, Control_Leg).
std::vector<uint8_t> ClothControlNode(uint32_t control);
std::vector<uint8_t> HairControlNode();

// The capsules the cloth collides with (the definitions' cloth_coll_skeleton).
extern const char* const kHairCollisionSkeleton;

struct HairCloth {
  std::vector<uint8_t> clt;      // empty: nothing of the character moves
  std::string report;
  std::vector<uint32_t> controls;  // the pieces' control keys, in the file's order (the skin's nodes)
  std::string collision_bones;     // the definitions' cloth_coll_bones: "Control_Hair:Bone_Head,...;Control_Torso:..."
};
// The .clt for a WoR skin (its meshes in the order the converted skin has them) and its guitar skeleton: up to three
// pieces. Control_Hair over the vertices weighted to the accessory bones whose chains hang from the head; with
// `clothes`, Control_Torso and Control_Leg over the chains hanging from the torso and from the legs that carry
// clothes (30 vertices at least, a quarter of them at 0.5 or more on the chain). Particles from the vertices every
// 2.5 cm, pinned on the scalp (hair) or where the vertex is mostly on the body (clothes); edges to their neighbours;
// a wall box a free particle; each vertex wrapped on its 3 nearest particles. A mesh moves with one piece only.
HairCloth MakeHairCloth(std::span<const uint8_t> wor_skin, const Skeleton& skeleton, bool clothes = true);

}  // namespace gh
