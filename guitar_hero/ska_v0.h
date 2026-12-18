// World Tour's animations (.ska version 0) as Warriors of Rock plays them (version 0x1F4; GHWoRRecomp's local_docs/168,
// step 1). WoR reads only 0x1F4: World Tour's songs, zones and loop paks played as they are come out distorted. Each
// version-0 key becomes one 0x1F4 key with the same values, and the layout around them is rebuilt. The C++ twin of
// local_docs/evidence/168_wt_ska/ska_convert.py, checked against its output on all 5,707 version-0 animations of the disc,
// and byte for byte against AddyMills's and the official conversions wherever their keys are the disc's (996 of 996).
//
// Version 0 (our own reading of the files):
//   - the header is 0x1F4's (0x00 size, 0x08 version, 0x0C the chunks' list, 0x18 the bone block, 0x24 flags,
//     0x28 duration, 0x2C bones, 0x74 the end block, 0x78 rotations, 0x7C translations, 0x80 / 0x84 their sizes);
//   - a rotation key's time word carries flags in its top 5 bits (a word of their own after the time in a long
//     animation, header flag 0x100): 0x4000 a compressed key, then 0x2000 / 0x1000 / 0x0800 x / y / z as one unsigned
//     byte (two such bytes share a word, a lone one is padded); 0x4000 alone the identity, one word;
//   - a translation key is a word and x, y, z as floats: 0x40 in its top byte the time in that byte's low 6 bits, else
//     the time in bits 8-23; the first track with keys has 12 zero bytes after its first word;
//   - a pose (flags 0x16......) is laid out as in 0x1F4: only its version changes.

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace gh {

// Whether `ska` is a version-0 animation.
bool IsSkaV0(std::span<const uint8_t> ska);
// The animation as version 0x1F4; empty with `error` when it cannot be read.
std::vector<uint8_t> SkaV0To1F4(std::span<const uint8_t> ska, std::string* error = nullptr);

}  // namespace gh
