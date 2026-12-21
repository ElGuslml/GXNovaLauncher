#pragma once

#include <atomic>
#include <cstddef>
#include <memory>
#include <span>
#include <string>

namespace launcher {

// Spleeter's input and output are channel-major [2, 1, frames, bins] magnitude spectra.
class DrumAi {
 public:
  static constexpr size_t kFrames = 512;
  static constexpr size_t kBins = 1024;
  static constexpr size_t kSamples = 2 * kFrames * kBins;

  explicit DrumAi(bool prefer_directml = true, int cpu_threads = 1);
  ~DrumAi();

  // Availability is checked lazily, since a library can already have all its records or drum stems.
  bool Available(std::string& error);
  bool UsesGpu();
  bool Separate(std::span<const float, kSamples> input, std::span<float, kSamples> output,
                const std::atomic<bool>* cancel, std::string& error);

 private:
  struct Runtime;
  std::unique_ptr<Runtime> runtime_;
};

// The graphics card the AI would run on, by its name ("" when there is none).
std::string DrumAiAdapter();

}  // namespace launcher
