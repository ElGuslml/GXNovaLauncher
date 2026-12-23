// The note highway drawn as Guitar Hero 5's engine draws it (Guitar Hero 5, Band Hero, Warriors of Rock): the Highway
// page's preview for a game whose profile asks for it (game::kHighwayScene). The others keep highway::Draw.
//
// The scene is the game's own, read from its scripts and data and checked against captures of its frames: every sprite
// in its place, size, order and blending in the game's 1280 x 720 space, with the materials' math as HLSL. The textures
// come from the installed game's files. A loop of notes is played without a miss, so that the buttons, the flames, the
// sparks, the sustains and Star Power are seen, each effect with its switch.

#pragma once

#include <array>
#include <condition_variable>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <thread>
#include <vector>

#include "gem_color_profile.h"
#include "highway.h"

// Direct3D's on Windows; on macOS (highway_render_mac.mm) the Metal device, its queue and a texture under these names,
// as ui::gfx gives and takes them.
struct ID3D11Device;
struct ID3D11DeviceContext;
struct ID3D11ShaderResourceView;

namespace launcher::highway {

// The colours of the notes, the buttons and the effects, resolved from a profile (gem_color_profile.h): the game's for
// one that changes nothing.
using gem_colors::Color;
using gem_colors::Colors;

// The effects the player can switch off.
struct Effects {
  bool hit = true;         // the flame and the sparks of a hit
  bool star_power = true;  // the same in Star Power
  bool sustain = true;     // a held note's sparks, and a held open note's wave
  bool open_note = true;   // an open note's wave on its hit
};

// What is drawn: triangles in the target's pixels, and how. Made by the scene, drawn by the renderer (and read by the
// check against the game's frames).
struct Vertex {
  float x, y;
  float u, v;
  float r, g, b, a;
};
enum class Shade : uint8_t { kSprite, kThreePass, kStar, kSurface, kGlow, kFire };
struct Batch {
  Shade shade = Shade::kSprite;
  bool add = false;                       // added, or blended by its alpha
  std::array<int16_t, 3> texture{-1, -1, -1};
  std::array<std::array<float, 4>, 3> color{};
  uint32_t first = 0, count = 0;
};
struct Scene {
  std::vector<Vertex> vertices;
  std::vector<Batch> batches;
};

// Where the game's screen goes in the target: its x = 640 at `center`, its y = `top` at the target's top.
struct View {
  float width = 1280.0f, height = 720.0f;  // the target's pixels
  float center = 640.0f;
  float top = 0.0f;
  float zoom = 1.0f;  // pixels a unit
};

// The loop's length, seconds.
constexpr double kSceneLoop = 16.0;
// The scene at `time` (seconds, any), with the texture's place along the highway `scroll` (in textures; the loop's own
// when negative).
void BuildScene(Scene& out, const View& view, const Look& look, const Colors& colors, const Effects& effects,
                double time, double scroll = -1.0);

class Renderer {
 public:
  Renderer();
  ~Renderer();
  Renderer(const Renderer&) = delete;
  Renderer& operator=(const Renderer&) = delete;

  // Starts reading the textures once, on a thread of its own: `pak`, game::kHighwayAssets.pak in the game's files.
  void Load(const std::filesystem::path& pak);
  bool Ready() const;   // the textures read
  bool Failed() const;  // or not readable

  // The highway drawn for a place of `width` x `height` pixels over `back` (RGB, 0-1), with `picture` in place of the
  // game's surface when given; its view, or null when nothing is ready. The view lasts until the next call, so one place
  // a frame. On the UI thread.
  ID3D11ShaderResourceView* Draw(ID3D11Device* device, ID3D11DeviceContext* context, int width, int height,
                                 const Look& look, const Colors& colors, const Effects& effects,
                                 ID3D11ShaderResourceView* picture, const std::array<float, 3>& back, double time);
  // The same for a scene already made, over what `under` holds when given (the check against the game's frames).
  ID3D11ShaderResourceView* DrawScene(ID3D11Device* device, ID3D11DeviceContext* context, int width, int height,
                                      const Scene& scene, ID3D11ShaderResourceView* picture,
                                      const std::array<float, 3>& back, ID3D11ShaderResourceView* under = nullptr);
  void Release();

 private:
  struct Gpu;
  struct Image {
    std::vector<uint8_t> rgba;
    int width = 0, height = 0, depth = 1;
    bool mips = false;
  };
  bool Prepare(ID3D11Device* device, ID3D11DeviceContext* context);

  std::thread thread_;
  mutable std::mutex mutex_;
  bool started_ = false;
  bool done_ = false;  // under mutex_, with the next two
  bool ok_ = false;
  std::vector<Image> images_;
  std::unique_ptr<Gpu> gpu_;
  Scene scene_;
};

}  // namespace launcher::highway
