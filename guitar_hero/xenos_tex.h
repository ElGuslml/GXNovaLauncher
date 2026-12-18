// Xbox 360 texture dictionaries (.tex) written from PC textures: a GHWT:DE custom character's DDS (DXT1, DXT5,
// 32-bit) and PNG pictures, for WoR (wtde_import.cpp). GHWoRRecomp's Python prototype xtex.py, step by step:
//   - the layout rules are Xenia's, as the ReXGlue SDK has them (src/xenos/texture_layout.cpp: GetGuestTextureLayout,
//     GetPackedMipOffset, GetTiledOffset2D; Xenia is BSD), for 2D tiled textures with a packed mip tail;
//   - the dictionary's fields as GH Metallica's and WoR's own .tex have them (GHWoRRecomp's local_docs/124 "Step 1");
//   - KleitonMustaine's research (github.com/KleitonMustaine/Guitar-Hero-WoR-Character-conversion) established that a
//     custom's .tex holds a plain DDS per texture and that WoR needs them tiled with packed mips; this code is our own.
// A picture is compressed to DXT here (DXT5 where any texel is not opaque): every value in one order of operations,
// no eigen solver, so that it gives the prototype's bytes.

#pragma once

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace gh {

enum class TexFormat { kDxt1, kDxt5, kArgb, kRaw };

// One texture: its key, format, size and levels (the top first; each level's blocks in the DDS's byte order). kRaw: a
// texture of another dictionary as it is (its entry, D3D header and data: a format this code does not write, GH
// Aerosmith's DXN normal maps), no levels.
struct TexLevels {
  uint32_t key = 0;
  TexFormat format = TexFormat::kDxt1;
  int width = 0, height = 0;
  std::vector<std::vector<uint8_t>> levels;
  std::vector<uint8_t> raw_entry, raw_header, raw_data;  // kRaw's: 40, 0x34 bytes and its data
  size_t Bytes() const;
};
// A texture of a .tex dictionary as it is (kRaw), by its key; nullopt when it is not there.
std::optional<TexLevels> RawTexture(std::span<const uint8_t> tex, uint32_t key);

// A DDS (DXT1, DXT5 or 32-bit) as levels; nullopt with `error` set for another kind.
std::optional<TexLevels> ReadDds(std::span<const uint8_t> dds, std::string* error = nullptr);
// An RGBA picture (8 bits a channel, rows top first) as DXT levels: its box-filtered halves down to 4 texels on the
// short side, each compressed; DXT5 where any texel's alpha is under 255, else DXT1.
TexLevels PictureToDxt(std::span<const uint8_t> rgba, int width, int height);
// A PNG (stb_image) as an RGBA picture; nullopt when it cannot be read.
std::optional<std::vector<uint8_t>> DecodePng(std::span<const uint8_t> png, int& width, int& height);

// One .tex dictionary of the textures, each tiled with its mips packed (a texture of 16 texels or less on a side keeps
// its top level only, unpacked).
std::vector<uint8_t> XenosDictionary(const std::vector<TexLevels>& textures);

}  // namespace gh
