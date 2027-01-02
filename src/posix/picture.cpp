// Pictures from files on POSIX systems (picture.h), read by stb_image: JPEG, PNG, BMP and GIF.

#include "picture.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>

#include "picture_scale.h"
#include "stb_image.h"
#define STB_IMAGE_WRITE_STATIC
#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

namespace launcher {
namespace {

constexpr int kLargestIcon = 1024;

std::string ReadWhole(const std::filesystem::path& path) {
  std::ifstream file(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
}

std::optional<Rgba> Small(std::optional<Rgba> picture) {
  if (picture && (picture->width > kLargestIcon || picture->height > kLargestIcon)) return std::nullopt;
  return picture;
}

// One axis' weights: for each pixel out, its first pixel in and what each counts.
struct Weights {
  struct Pixel {
    int first = 0;
    std::vector<float> weights;
  };
  std::vector<Pixel> pixels;

  Weights(int from, int to) : pixels(size_t(to)) {
    const float scale = float(from) / float(to);
    const float wide = std::max(scale, 1.0f);  // the filter covers what a pixel out takes the place of
    for (int i = 0; i < to; ++i) {
      const float centre = (float(i) + 0.5f) * scale - 0.5f;
      const int first = int(std::floor(centre - 2.0f * wide)) + 1, last = int(std::ceil(centre + 2.0f * wide)) - 1;
      Pixel& p = pixels[size_t(i)];
      p.first = std::clamp(first, 0, from - 1);
      p.weights.assign(size_t(std::clamp(last, 0, from - 1) - p.first + 1), 0.0f);
      float sum = 0.0f;
      for (int at = first; at <= last; ++at) {
        const float d = std::abs(float(at) - centre) / wide;
        const float w = d < 1.0f ? (1.5f * d - 2.5f) * d * d + 1.0f : d < 2.0f ? ((-0.5f * d + 2.5f) * d - 4.0f) * d + 2.0f : 0.0f;
        p.weights[size_t(std::clamp(at, 0, from - 1) - p.first)] += w;
        sum += w;
      }
      for (float& w : p.weights) w /= sum;
    }
  }
};

}  // namespace

std::optional<Rgba> DecodeAnyPicture(std::string_view file) {
  int width = 0, height = 0, channels = 0;
  if (file.empty()) return std::nullopt;
  stbi_uc* pixels = stbi_load_from_memory(reinterpret_cast<const stbi_uc*>(file.data()), int(file.size()), &width, &height,
                                          &channels, 4);
  if (!pixels) return std::nullopt;
  Rgba picture;
  picture.width = width;
  picture.height = height;
  picture.pixels.assign(pixels, pixels + size_t(width) * size_t(height) * 4);
  stbi_image_free(pixels);
  return picture;
}

Rgba ScalePart(const Rgba& from, int x, int y, int part_width, int part_height, int width, int height) {
  Rgba out;
  out.width = width;
  out.height = height;
  out.pixels.resize(size_t(width) * size_t(height) * 4);
  const Weights across(part_width, width), down(part_height, height);
  // The rows first, with the colours times their alpha: a clear pixel's colour does not count.
  std::vector<float> rows(size_t(width) * size_t(part_height) * 4);
  for (int row = 0; row < part_height; ++row) {
    const uint8_t* line = &from.pixels[(size_t(y + row) * size_t(from.width) + size_t(x)) * 4];
    for (int i = 0; i < width; ++i) {
      const auto& p = across.pixels[size_t(i)];
      float* to = &rows[(size_t(row) * size_t(width) + size_t(i)) * 4];
      for (size_t k = 0; k < p.weights.size(); ++k) {
        const uint8_t* c = line + (size_t(p.first) + k) * 4;
        const float alpha = float(c[3]) * p.weights[k];
        for (int n = 0; n < 3; ++n) to[n] += float(c[n]) * alpha;
        to[3] += alpha;
      }
    }
  }
  std::vector<float> sums(size_t(width) * 4);
  for (int row = 0; row < height; ++row) {
    const auto& p = down.pixels[size_t(row)];
    std::fill(sums.begin(), sums.end(), 0.0f);
    for (size_t k = 0; k < p.weights.size(); ++k) {
      const float* line = &rows[(size_t(p.first) + k) * size_t(width) * 4];
      for (size_t i = 0; i < sums.size(); ++i) sums[i] += line[i] * p.weights[k];
    }
    uint8_t* to = &out.pixels[size_t(row) * size_t(width) * 4];
    for (size_t i = 0; i < sums.size(); i += 4) {
      const float alpha = sums[i + 3];
      for (size_t n = 0; n < 3; ++n) {
        to[i + n] = alpha > 0.5f ? uint8_t(std::clamp(sums[i + n] / alpha, 0.0f, 255.0f) + 0.5f) : 0;
      }
      to[i + 3] = uint8_t(std::clamp(alpha, 0.0f, 255.0f) + 0.5f);
    }
  }
  return out;
}

std::optional<Rgba> DecodePicture(const std::vector<uint8_t>& file) {
  return Small(DecodeAnyPicture({reinterpret_cast<const char*>(file.data()), file.size()}));
}

std::optional<Rgba> LoadPicture(const std::filesystem::path& path) { return Small(DecodeAnyPicture(ReadWhole(path))); }

std::optional<Rgba> LoadSquarePicture(const std::filesystem::path& path, int size) {
  const std::optional<Rgba> whole = DecodeAnyPicture(ReadWhole(path));
  if (!whole) return std::nullopt;
  const int side = std::min(whole->width, whole->height);
  return ScalePart(*whole, (whole->width - side) / 2, (whole->height - side) / 2, side, side, size, size);
}

std::optional<Rgba> LoadStretchedPicture(const std::filesystem::path& path, int width, int height, int* file_width,
                                         int* file_height) {
  const std::optional<Rgba> whole = DecodeAnyPicture(ReadWhole(path));
  if (!whole) return std::nullopt;
  if (file_width) *file_width = whole->width;
  if (file_height) *file_height = whole->height;
  return ScalePart(*whole, 0, 0, whole->width, whole->height, width, height);
}

void Flatten(Rgba& picture, uint32_t background) {
  const int under[3] = {int(background >> 16 & 0xFF), int(background >> 8 & 0xFF), int(background & 0xFF)};
  for (size_t i = 0; i + 3 < picture.pixels.size(); i += 4) {
    const int a = picture.pixels[i + 3];
    if (a == 255) continue;
    for (size_t c = 0; c < 3; ++c) {
      picture.pixels[i + c] = uint8_t((picture.pixels[i + c] * a + under[c] * (255 - a) + 127) / 255);
    }
    picture.pixels[i + 3] = 255;
  }
}

std::optional<Rgba> StretchPicture(const Rgba& picture, int width, int height) {
  if (picture.width <= 0 || picture.height <= 0 || width <= 0 || height <= 0) return std::nullopt;
  if (picture.width == width && picture.height == height) return picture;
  return ScalePart(picture, 0, 0, picture.width, picture.height, width, height);
}

namespace {

// The picture turned as EXIF's orientation (1-8) says it is seen.
Rgba Turned(Rgba picture, int orientation) {
  if (orientation <= 1 || orientation > 8) return picture;
  const int w = picture.width;
  const int h = picture.height;
  const bool across = orientation >= 5;  // its rows are the picture's columns
  Rgba out;
  out.width = across ? h : w;
  out.height = across ? w : h;
  out.pixels.resize(picture.pixels.size());
  for (int y = 0; y < out.height; ++y) {
    for (int x = 0; x < out.width; ++x) {
      int sx = across ? y : x;
      int sy = across ? x : y;
      if (orientation == 2 || orientation == 3 || orientation == 7 || orientation == 8) sx = w - 1 - sx;
      if (orientation == 3 || orientation == 4 || orientation == 6 || orientation == 7) sy = h - 1 - sy;
      std::memcpy(&out.pixels[(size_t(y) * size_t(out.width) + size_t(x)) * 4],
                  &picture.pixels[(size_t(sy) * size_t(w) + size_t(sx)) * 4], 4);
    }
  }
  return out;
}

// A photo's EXIF orientation (a JPEG's; other formats': 1), which stb_image does not read: the tag 0x112 of the first
// directory in the APP1 segment.
int OrientationOf(std::string_view file) {
  const auto byte = [&](size_t at) { return at < file.size() ? uint32_t(uint8_t(file[at])) : 0u; };
  if (byte(0) != 0xFF || byte(1) != 0xD8) return 1;
  for (size_t at = 2; at + 4 <= file.size() && byte(at) == 0xFF;) {
    const uint32_t marker = byte(at + 1), length = byte(at + 2) << 8 | byte(at + 3);
    if (marker == 0xDA || length < 2) break;  // the picture itself
    if (marker == 0xE1 && file.substr(at + 4, 6) == std::string_view("Exif\0\0", 6)) {
      const size_t tiff = at + 10, end = std::min(file.size(), at + 2 + length);
      const bool little = byte(tiff) == 'I';
      const auto word = [&](size_t i) { return little ? byte(i) | byte(i + 1) << 8 : byte(i) << 8 | byte(i + 1); };
      const auto dword = [&](size_t i) { return little ? word(i) | word(i + 2) << 16 : word(i) << 16 | word(i + 2); };
      const size_t directory = tiff + dword(tiff + 4);
      for (uint32_t i = 0; directory < end && i < word(directory); ++i) {
        const size_t entry = directory + 2 + size_t(i) * 12;
        if (entry + 12 > end) break;
        if (word(entry) == 0x112 && word(entry + 2) == 3) return int(word(entry + 8));
      }
      return 1;
    }
    at += 2 + size_t(length);
  }
  return 1;
}

}  // namespace

std::optional<Rgba> LoadUprightPicture(const std::filesystem::path& path, int max_width, int max_height,
                                       uint32_t background) {
  return DecodeUprightPicture(ReadWhole(path), max_width, max_height, background);
}

std::optional<Rgba> DecodeUprightPicture(std::string_view file, int max_width, int max_height, uint32_t background) {
  std::optional<Rgba> picture = DecodeAnyPicture(file);
  if (!picture) return std::nullopt;
  const int orientation = OrientationOf(file);
  if (orientation >= 5 && orientation <= 8) std::swap(max_width, max_height);  // the limits are of it as it is seen
  const double w = picture->width, h = picture->height;
  const double scale = std::min({1.0, double(max_width) / w, double(max_height) / h});
  picture = StretchPicture(*picture, std::max(1, int(w * scale + 0.5)), std::max(1, int(h * scale + 0.5)));
  if (!picture) return std::nullopt;
  Flatten(*picture, background);
  return Turned(std::move(*picture), orientation);
}

bool SaveJpeg(const std::filesystem::path& path, const Rgba& picture) {
  if (picture.width <= 0 || picture.height <= 0) return false;
  std::filesystem::path temporary = path;
  temporary += ".tmp";
  return stbi_write_jpg(temporary.c_str(), picture.width, picture.height, 4, picture.pixels.data(), 95) &&
         MoveFileExW(temporary, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}

bool SavePng(const std::filesystem::path& path, const Rgba& picture) {
  std::filesystem::path temporary = path;
  temporary += ".tmp";
  return stbi_write_png(temporary.c_str(), picture.width, picture.height, 4, picture.pixels.data(), picture.width * 4) &&
         MoveFileExW(temporary, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}

}  // namespace launcher
