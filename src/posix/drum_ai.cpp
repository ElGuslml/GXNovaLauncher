// The drum charts' AI on POSIX systems (drum_ai.h): it is not there yet (drum_ai.cpp takes ONNX Runtime's Windows DLLs
// and DirectML), so the songs get the charts made without it, as on a Windows installation without those files.

#include "drum_ai.h"

namespace launcher {

struct DrumAi::Runtime {};

DrumAi::DrumAi(bool, int) {}
DrumAi::~DrumAi() = default;

bool DrumAi::Available(std::string& error) {
  error = "not available on this system";
  return false;
}
bool DrumAi::UsesGpu() { return false; }
bool DrumAi::Separate(std::span<const float, kSamples>, std::span<float, kSamples>, const std::atomic<bool>*,
                      std::string& error) {
  return Available(error);
}

std::string DrumAiAdapter() { return "none"; }

}  // namespace launcher
