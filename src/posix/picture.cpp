// Pictures from files on POSIX systems (picture.h), read by stb_image: JPEG, PNG, BMP and GIF.

#include "picture.h"

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <fstream>
#include <iterator>
#include <string>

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

bool SavePng(const std::filesystem::path& path, const Rgba& picture) {
  std::filesystem::path temporary = path;
  temporary += ".tmp";
  return stbi_write_png(temporary.c_str(), picture.width, picture.height, 4, picture.pixels.data(), picture.width * 4) &&
         MoveFileExW(temporary, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}

}  // namespace launcher
