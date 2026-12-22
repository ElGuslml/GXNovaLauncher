// Pictures from files for the profiles (Windows Imaging Component; macOS: ImageIO, picture_mac.mm): a photo cropped to a square, PNG files, and the
// games' icons.

#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string_view>
#include <vector>

namespace launcher {

// RGBA pixels, straight alpha.
struct Rgba {
  std::vector<uint8_t> pixels;
  int width = 0;
  int height = 0;
};

// Any image Windows reads (JPEG, PNG, BMP, GIF, TIFF, HEIC where installed), cropped to its centered square and
// scaled to `size` x `size`; nullopt if it cannot be read.
std::optional<Rgba> LoadSquarePicture(const std::filesystem::path& path, int size);
// The picture as a PNG file, written whole.
bool SavePng(const std::filesystem::path& path, const Rgba& picture);
// An image file in memory (a PNG), or a file, as it is (at most 1024 x 1024); nullopt if it cannot be read.
std::optional<Rgba> DecodePicture(const std::vector<uint8_t>& file);
std::optional<Rgba> LoadPicture(const std::filesystem::path& path);
// Any image Windows reads stretched to `width` x `height` (launcher 3.30: the note highway's pictures, which the game
// stretches over the highway); the file's own size in `file_width` and `file_height`. nullopt if it cannot be read.
std::optional<Rgba> LoadStretchedPicture(const std::filesystem::path& path, int width, int height, int* file_width,
                                         int* file_height);

#ifndef _WIN32
// The background's (ui/backdrop.cpp; on Windows it reads it itself): an image file's size; and the image cut to the
// shape of `width` x `height`, the part kept at the fractions `anchor_x`, `anchor_y` of what is cut, scaled to it.
bool PictureSize(std::string_view file, int* width, int* height);
std::optional<Rgba> DecodeCoverPicture(std::string_view file, int width, int height, float anchor_x, float anchor_y);
#endif

}  // namespace launcher
