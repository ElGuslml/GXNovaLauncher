// A part of a picture scaled to a size (picture.cpp in this folder), for the background too (ui/backdrop.cpp).

#pragma once

#include <optional>
#include <string_view>

#include "picture.h"

namespace launcher {

// An image file in memory (JPEG, PNG, BMP, GIF: what stb_image reads), of any size.
std::optional<Rgba> DecodeAnyPicture(std::string_view file);
// `width` x `height` pixels from the part of `from` at (x, y), `part_width` x `part_height`, with a bicubic filter as
// wide as the reduction.
Rgba ScalePart(const Rgba& from, int x, int y, int part_width, int part_height, int width, int height);

}  // namespace launcher
