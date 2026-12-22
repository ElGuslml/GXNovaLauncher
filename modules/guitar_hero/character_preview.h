// A character's look drawn in 3D (Custom > Characters' preview, GHWoRRecomp 2026-12-10): its skin and textures read from
// an imported pack's archive (the files the game draws), in the skin's bind pose, turned around its upright axis.
//
// The skin is Warriors of Rock's (gh_models.h): its materials, each mesh's first stream (colour and the first UV set,
// half floats), its indices (16-bit lists) and its third stream (the CPU skinning's groups: a position and a packed
// normal per vertex, in the bind pose). Meshes are drawn in the file's order with depth written, as the game draws a
// skin; a translucent material (blend not 0) blended by its alpha, an opaque one tested against its cutoff. Lit by one
// light from the front and above.

#pragma once

#include <cstdint>
#include <filesystem>
#include <future>
#include <map>
#include <memory>
#include <string>
#include <vector>

// Direct3D's on Windows; on macOS (character_preview_mac.mm) the Metal device, its queue and a texture under these
// names, as ui::gfx gives and takes them.
struct ID3D11Device;
struct ID3D11DeviceContext;
struct ID3D11ShaderResourceView;

namespace launcher {

// A look read from its pack, ready for the GPU.
struct PreviewModel {
  struct Mesh {
    std::vector<float> vertices;  // x, y, z, nx, ny, nz, u, v
    std::vector<uint32_t> indices;
    uint32_t texture = 0;         // the colour texture's key (0: none)
    bool blended = false;
    float cutoff = 0.0f;
  };
  struct Texture {
    std::vector<uint8_t> rgba;
    int width = 0, height = 0;
  };
  std::vector<Mesh> meshes;
  std::map<uint32_t, Texture> textures;
  float lo[3] = {0, 0, 0}, hi[3] = {0, 0, 0};
  std::string error;  // empty when read
};

// `mesh` as the definitions name it (models\GHWTDE\X\X_1): its .skin and .tex from the archive `pak` / `pab`.
PreviewModel LoadPreviewModel(const std::filesystem::path& pak, const std::filesystem::path& pab, const std::string& mesh);

// The camera and the light of a look between `lo` and `hi`: a row-major matrix for row vectors (Direct3D's clip space,
// which is Metal's too), and the direction towards the light.
struct PreviewCamera {
  float view_projection[16];
  float light[4];
};
PreviewCamera CameraFor(const float lo[3], const float hi[3], int width, int height, float yaw, float pitch);

// The preview: the look shown is read on a thread of its own, put on the GPU when ready and drawn into a texture of its
// own each frame it is asked for. Every call on the UI thread.
class CharacterPreview {
 public:
  CharacterPreview();
  ~CharacterPreview();
  CharacterPreview(const CharacterPreview&) = delete;
  CharacterPreview& operator=(const CharacterPreview&) = delete;

  // The look to show (the same key again: nothing); an empty key shows nothing.
  void Show(const std::string& key, const std::filesystem::path& pak, const std::filesystem::path& pab,
            const std::string& mesh);
  const std::string& key() const { return key_; }
  // Reading the look, or it read and not yet on the GPU.
  bool Loading() const { return loading_.valid(); }
  // Why the look could not be read (empty otherwise).
  const std::string& error() const { return error_; }
  bool Ready() const { return gpu_ != nullptr; }

  // Draws the look into a `width` x `height` picture (pixels) over `clear` (RGBA, 0-1), turned by `yaw` radians around
  // its upright axis and looked at from `pitch` radians above; its view, or null when nothing is ready.
  ID3D11ShaderResourceView* Draw(ID3D11Device* device, ID3D11DeviceContext* context, int width, int height, float yaw,
                                 float pitch, const float clear[4]);
  // Everything on the GPU let go (the launcher's device going away).
  void Release();

 private:
  struct Gpu;
  void Upload(ID3D11Device* device, PreviewModel model);
  void ReleaseLook();

  std::string key_;
  std::string error_;
  std::future<PreviewModel> loading_;
  std::unique_ptr<Gpu> gpu_;
  struct Target;
  std::unique_ptr<Target> target_;
  struct Pipeline;
  std::unique_ptr<Pipeline> pipeline_;
};

}  // namespace launcher
