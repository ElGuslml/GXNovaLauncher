// The highway's scene on the GPU (highway_render.h): its textures from the game's pak, its materials' math as HLSL, and
// a picture of its own that the page shows.
//
// The materials are the engine's templates (their pixel shaders, read): ImmediateMode_AlphaFade_UI (a texture times a
// colour), its _3Pass (three textures, each over the last by its alpha), Highway_UI, WhammyBar_UI's glow and Fire_UI (a
// hammer-on's halo, stirred by a volume of noise). The game draws them into 8 bits a channel, so a colour above 1 only
// counts inside one draw; so does this.

#include "highway_render.h"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifdef _WIN32
#include <windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#else
#include "posix/gpu_upload.h"
#endif

#include <algorithm>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>

#include "gh_formats.h"
#include "launcher_log.h"

namespace launcher::highway {

namespace {

// The textures by their names in the game's files (tex\models\highway\<name>.dds), in highway_scene.cpp's order (Tex).
constexpr const char* kTextureNames[] = {
    "Highway_Guitar_01", "string", "sidebar02", "FretBar_Small01_DNC", "FretBar_Med01_DNC", "FretBar_large01_DNC",
    "NB_Cup1_Base_01", "NB_Cup2_Base_01", "NB_Cup3_Base_01", "nb_Cup1_Hook_01", "nb_Cup2_Hook_01", "nb_Cup3_Hook_01",
    "NB_Cup1_Ring_01", "NB_Cup2_Ring_01", "NB_Cup3_Ring_01", "NB_Cup1_Ring_02", "NB_Cup2_Ring_02", "NB_Cup3_Ring_02",
    "NB_Cup1_Base_02", "NB_Cup2_Base_02", "NB_Cup3_Base_02", "NB_Cup1_Base_GLOW_02", "NB_Cup2_Base_GLOW_02",
    "NB_Cup3_Base_GLOW_02", "nb_cap1_base_01", "nb_cap2_base_01", "nb_cap3_base_01", "nb_cap1_collar_01",
    "nb_cap2_collar_01", "nb_cap3_collar_01", "nb_cap1_glow_cm0_01", "nb_cap2_glow_cm0_01", "nb_cap3_glow_cm0_01",
    "NowBar_Neck", "button_grey_Base01", "button_grey_Collar01", "Button_grey_Cap01", "Button_grey_highlight_Anim02",
    "Button_Grey_Hammer_Halo01", "button_grey_Collar_Ctrhu01", "star_grey_base01", "star_grey_collar01",
    "star_grey_cap01", "Star_Grey_Highlight01", "Button_open_note_Base01", "Button_open_note_Collar01",
    "Button_Open_Note_highlight01", "WhammyBAR_Grey", "WhammyBAR_Grey_wide", "Note_Hit01", "Whammy_hold_01",
    "lil_Spark", "Kick_hit_particle01", "Kick_hit_particle04", "sidebar01_glow02",
};
constexpr const char* kNoiseName = "noise_32x32x32";

uint32_t TextureKey(const char* name) { return gh::Key(std::string("tex\\models\\highway\\") + name + ".dds"); }

#ifdef _WIN32
constexpr char kShader[] = R"(
cbuffer Draw : register(b0) {
  float4 c0, c1, c2;
  float4 target;  // xy: 2 / its size
};
struct In { float2 position : POSITION; float2 uv : TEXCOORD; float4 color : COLOR; };
struct Out { float4 position : SV_Position; float2 uv : TEXCOORD; float4 color : COLOR; };
Out vs(In i) {
  Out o;
  o.position = float4(i.position.x * target.x - 1.0, 1.0 - i.position.y * target.y, 0.0, 1.0);
  o.uv = i.uv;
  o.color = i.color;
  return o;
}
Texture2D t0 : register(t0);
Texture2D t1 : register(t1);
Texture2D t2 : register(t2);
Texture3D noise : register(t3);
SamplerState clamped : register(s0);
SamplerState wrapped : register(s1);

float4 sprite(Out i) : SV_Target { return t0.Sample(clamped, i.uv) * c0 * i.color; }

float4 over(float4 a, float4 b, float4 c, float4 color) {
  float4 r;
  r.rgb = lerp(lerp(a.rgb, b.rgb, b.a), c.rgb, c.a);
  r.a = a.a + b.a + c.a;
  return r * color;
}
float4 three_pass(Out i) : SV_Target {
  return over(t0.Sample(clamped, i.uv) * c0, t1.Sample(clamped, i.uv) * c1, t2.Sample(clamped, i.uv) * c2, i.color);
}
// A star's: two sheets and a cap of one picture.
float4 star(Out i) : SV_Target {
  return over(t0.Sample(clamped, i.uv) * c0, t1.Sample(clamped, i.uv) * c1,
              t2.Sample(clamped, (i.uv - c2.xy) * c2.zw), i.color);
}
// The surface: its texture's alpha is not used.
float4 surface(Out i) : SV_Target { return float4(t0.Sample(wrapped, i.uv).rgb * i.color.rgb, i.color.a); }
// A held sustain's: across it from its middle (0) to its edges (1).
float4 glow(Out i) : SV_Target {
  float a = saturate((1.0 - abs(i.uv.x)) * 1.3333);
  return float4(i.color.rgb, a * a * i.color.a);
}
// c1: the noise's speed; c2: how far it bends the picture, how much it lights it, and the time.
float4 fire(Out i) : SV_Target {
  float n = 2.0 * noise.Sample(wrapped, frac(c2.w * c1.xyz) + float3(i.uv.x, i.uv.y * 0.6, 0.0)).x;
  float4 r = t0.Sample(clamped, i.uv + (n - 1.0) * c2.xy) * c0 * i.color;
  return r * float4(1.0 + (n - 2.0) * c2.zzz, saturate(n));
}
)";

template <typename T>
void SafeRelease(T*& p) {
  if (p) {
    p->Release();
    p = nullptr;
  }
}
#endif

}  // namespace

#ifdef _WIN32
struct Renderer::Gpu {
  bool failed = false;
  ID3D11VertexShader* vs = nullptr;
  ID3D11PixelShader* ps[6] = {};
  ID3D11InputLayout* layout = nullptr;
  ID3D11Buffer* constants = nullptr;
  ID3D11Buffer* vertices = nullptr;
  UINT room = 0;  // vertices the buffer has room for
  ID3D11SamplerState* samplers[2] = {};
  ID3D11BlendState* blends[3] = {};  // blended, added, replaced
  ID3D11DepthStencilState* depth = nullptr;
  ID3D11RasterizerState* raster = nullptr;
  std::vector<ID3D11ShaderResourceView*> textures;
  ID3D11ShaderResourceView* noise = nullptr;
  ID3D11ShaderResourceView* blank = nullptr;  // clear, for a pass without a texture
  int width = 0, height = 0;
  ID3D11Texture2D* picture = nullptr;
  ID3D11RenderTargetView* target = nullptr;
  ID3D11ShaderResourceView* view = nullptr;

  void ReleaseTarget() {
    SafeRelease(target);
    SafeRelease(view);
    SafeRelease(picture);
  }
  ~Gpu() {
    ReleaseTarget();
    SafeRelease(vs);
    for (auto& p : ps) SafeRelease(p);
    SafeRelease(layout);
    SafeRelease(constants);
    SafeRelease(vertices);
    for (auto& s : samplers) SafeRelease(s);
    for (auto& b : blends) SafeRelease(b);
    SafeRelease(depth);
    SafeRelease(raster);
    for (auto& t : textures) SafeRelease(t);
    SafeRelease(noise);
    SafeRelease(blank);
  }

  bool Create(ID3D11Device* device) {
    auto compile = [](const char* entry, const char* profile) {
      ID3DBlob *code = nullptr, *errors = nullptr;
      if (FAILED(D3DCompile(kShader, sizeof(kShader) - 1, "highway_render", nullptr, nullptr, entry, profile,
                            D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, &code, &errors))) {
        Log("highway preview: the %s shader not compiled: %s", entry,
            errors ? static_cast<const char*>(errors->GetBufferPointer()) : "?");
      }
      SafeRelease(errors);
      return code;
    };
    ID3DBlob* code = compile("vs", "vs_4_0");
    if (!code) return false;
    const D3D11_INPUT_ELEMENT_DESC elements[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 8, D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"COLOR", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 16, D3D11_INPUT_PER_VERTEX_DATA, 0}};
    bool ok = SUCCEEDED(device->CreateVertexShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &vs)) &&
              SUCCEEDED(device->CreateInputLayout(elements, 3, code->GetBufferPointer(), code->GetBufferSize(), &layout));
    SafeRelease(code);
    constexpr const char* kEntries[6] = {"sprite", "three_pass", "star", "surface", "glow", "fire"};  // Shade's order
    for (int i = 0; ok && i < 6; ++i) {
      code = compile(kEntries[i], "ps_4_0");
      ok = code && SUCCEEDED(device->CreatePixelShader(code->GetBufferPointer(), code->GetBufferSize(), nullptr, &ps[i]));
      SafeRelease(code);
    }
    D3D11_BUFFER_DESC cb = {};
    cb.ByteWidth = 64;
    cb.Usage = D3D11_USAGE_DEFAULT;
    cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    ok = ok && SUCCEEDED(device->CreateBuffer(&cb, nullptr, &constants));
    for (int i = 0; ok && i < 2; ++i) {
      D3D11_SAMPLER_DESC sd = {};
      sd.Filter = i ? D3D11_FILTER_ANISOTROPIC : D3D11_FILTER_MIN_MAG_MIP_LINEAR;
      sd.MaxAnisotropy = 8;
      sd.AddressU = sd.AddressV = sd.AddressW = i ? D3D11_TEXTURE_ADDRESS_WRAP : D3D11_TEXTURE_ADDRESS_CLAMP;
      sd.ComparisonFunc = D3D11_COMPARISON_NEVER;
      sd.MaxLOD = D3D11_FLOAT32_MAX;
      ok = SUCCEEDED(device->CreateSamplerState(&sd, &samplers[i]));
    }
    for (int i = 0; ok && i < 3; ++i) {
      D3D11_BLEND_DESC bd = {};
      auto& t = bd.RenderTarget[0];
      t.BlendEnable = i < 2;
      t.SrcBlend = D3D11_BLEND_SRC_ALPHA;
      t.DestBlend = i == 0 ? D3D11_BLEND_INV_SRC_ALPHA : D3D11_BLEND_ONE;
      t.SrcBlendAlpha = D3D11_BLEND_ZERO;
      t.DestBlendAlpha = D3D11_BLEND_ONE;
      t.BlendOp = t.BlendOpAlpha = D3D11_BLEND_OP_ADD;
      t.RenderTargetWriteMask = 7;  // the picture stays opaque
      ok = SUCCEEDED(device->CreateBlendState(&bd, &blends[i]));
    }
    D3D11_DEPTH_STENCIL_DESC dd = {};
    ok = ok && SUCCEEDED(device->CreateDepthStencilState(&dd, &depth));
    D3D11_RASTERIZER_DESC rd = {};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    ok = ok && SUCCEEDED(device->CreateRasterizerState(&rd, &raster));
    const uint8_t clear[4] = {0, 0, 0, 0};
    blank = Texture2DFrom(device, nullptr, clear, 1, 1, false);
    return ok && blank;
  }

  static ID3D11ShaderResourceView* Texture2DFrom(ID3D11Device* device, ID3D11DeviceContext* context,
                                                 const uint8_t* rgba, int width, int height, bool mips) {
    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width = UINT(width);
    desc.Height = UINT(height);
    desc.MipLevels = mips ? 0 : 1;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = mips ? D3D11_USAGE_DEFAULT : D3D11_USAGE_IMMUTABLE;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | (mips ? D3D11_BIND_RENDER_TARGET : 0);
    desc.MiscFlags = mips ? D3D11_RESOURCE_MISC_GENERATE_MIPS : 0;
    const D3D11_SUBRESOURCE_DATA data = {rgba, UINT(width) * 4, 0};
    ID3D11Texture2D* texture = nullptr;
    if (FAILED(device->CreateTexture2D(&desc, mips ? nullptr : &data, &texture))) return nullptr;
    if (mips) context->UpdateSubresource(texture, 0, nullptr, rgba, UINT(width) * 4, 0);
    ID3D11ShaderResourceView* view = nullptr;
    if (SUCCEEDED(device->CreateShaderResourceView(texture, nullptr, &view)) && mips) context->GenerateMips(view);
    texture->Release();
    return view;
  }

  static ID3D11ShaderResourceView* VolumeFrom(ID3D11Device* device, const std::vector<uint8_t>& values, int width,
                                              int height, int depth) {
    D3D11_TEXTURE3D_DESC desc = {};
    desc.Width = UINT(width);
    desc.Height = UINT(height);
    desc.Depth = UINT(depth);
    desc.MipLevels = 1;
    desc.Format = DXGI_FORMAT_R8_UNORM;
    desc.Usage = D3D11_USAGE_IMMUTABLE;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    const D3D11_SUBRESOURCE_DATA data = {values.data(), UINT(width), UINT(width * height)};
    ID3D11Texture3D* texture = nullptr;
    if (FAILED(device->CreateTexture3D(&desc, &data, &texture))) return nullptr;
    ID3D11ShaderResourceView* view = nullptr;
    device->CreateShaderResourceView(texture, nullptr, &view);
    texture->Release();
    return view;
  }

  bool Size(ID3D11Device* device, int w, int h) {
    if (view && width == w && height == h) return true;
    ReleaseTarget();
    width = w;
    height = h;
    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width = UINT(w);
    desc.Height = UINT(h);
    desc.MipLevels = desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;
    return SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &picture)) &&
           SUCCEEDED(device->CreateRenderTargetView(picture, nullptr, &target)) &&
           SUCCEEDED(device->CreateShaderResourceView(picture, nullptr, &view));
  }
};
#else
namespace shaders {
#include "shaders/preview_shaders.inc"
}  // namespace shaders

#include "highway_render_gpu.inc"
#endif

Renderer::Renderer() = default;

Renderer::~Renderer() {
  if (thread_.joinable()) thread_.join();
}

void Renderer::Release() { gpu_.reset(); }

void Renderer::Load(const std::filesystem::path& pak) {
  if (started_) return;
  started_ = true;
  thread_ = std::thread([this, pak] {
    std::vector<Image> images(std::size(kTextureNames) + 1);
    std::string missing;
    std::ifstream file(pak, std::ios::binary);
    const std::vector<uint8_t> raw((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());
    const std::vector<uint8_t> data = raw.empty() ? raw : gh::Inflate(raw);
    std::span<const uint8_t> dictionary;
    for (const gh::PakEntry& e : gh::PakEntries(data)) {
      if (e.full == game::kHighwayAssets.dictionary && e.at + e.size <= data.size()) {
        dictionary = std::span(data).subspan(e.at, e.size);
      }
    }
    for (size_t i = 0; i < std::size(kTextureNames) && !dictionary.empty(); ++i) {
      gh::Image image = gh::DecodeTexture(dictionary, TextureKey(kTextureNames[i]));
      if (image.rgba.empty()) missing += std::string(" ") + kTextureNames[i];
      images[i] = {std::move(image.rgba), image.width, image.height, 1, image.mips};
    }
    if (!dictionary.empty()) {
      gh::Volume noise = gh::DecodeVolume(dictionary, TextureKey(kNoiseName));
      if (noise.values.empty()) missing += std::string(" ") + kNoiseName;
      images.back() = {std::move(noise.values), noise.width, noise.height, noise.depth, false};
    }
    const bool ok = !dictionary.empty() && missing.empty();
    if (!ok) Log("highway preview: %s", dictionary.empty() ? "the game's textures not read" : ("without" + missing).c_str());
    std::lock_guard lock(mutex_);
    images_ = std::move(images);
    ok_ = ok;
    done_ = true;
  });
}

bool Renderer::Ready() const {
  std::lock_guard lock(mutex_);
  return done_ && ok_;
}

bool Renderer::Failed() const {
  std::lock_guard lock(mutex_);
  return (done_ && !ok_) || (gpu_ && gpu_->failed);
}

#ifdef _WIN32
bool Renderer::Prepare(ID3D11Device* device, ID3D11DeviceContext* context) {
  if (gpu_) return !gpu_->failed;
  gpu_ = std::make_unique<Gpu>();
  bool ok = gpu_->Create(device);
  for (size_t i = 0; ok && i < std::size(kTextureNames); ++i) {
    const Image& image = images_[i];
    // Smaller copies where the game's file has them: the others are seen with their grain, as in the game.
    gpu_->textures.push_back(
        Gpu::Texture2DFrom(device, context, image.rgba.data(), image.width, image.height, image.mips));
    ok = gpu_->textures.back() != nullptr;
  }
  if (ok) {
    const Image& n = images_.back();
    gpu_->noise = Gpu::VolumeFrom(device, n.rgba, n.width, n.height, n.depth);
    ok = gpu_->noise != nullptr;
  }
  gpu_->failed = !ok;
  if (!ok) Log("highway preview: not made on this graphics card");
  return ok;
}
#endif

ID3D11ShaderResourceView* Renderer::Draw(ID3D11Device* device, ID3D11DeviceContext* context, int width, int height,
                                         const Look& look, const Colors& colors, const Effects& effects,
                                         ID3D11ShaderResourceView* picture, const std::array<float, 3>& back,
                                         double time) {
  if (width <= 0 || height <= 0) return nullptr;
  // The bottom of the game's screen, as much of it for one look as for another, so that a smaller or longer highway is
  // seen smaller or longer: `kShown` of its lines hold the largest scale. More of them only for a length that ends
  // higher, and in a narrow place for the near end's width at the largest scale and width; a tall one cuts its sides.
  // `close`: only as many as hold the highway.
  const double kShown = look.close ? 0.0 : 560.0, kLargest = look.close ? 1.0 : 1.2;
  const game::HighwayAssets& a = game::kHighwayAssets;
  const Shape& shape = ShapeFor(look);
  const double anchor = a.scale_anchor > 0.0f ? a.scale_anchor : a.playline;
  const double scale = std::max(1.0, look.scale);
  const double far_end = anchor + (a.playline - anchor) * scale - shape.height * scale;
  const double grows = (a.bottom_width - shape.top_width) * kLargest / shape.height;
  const double near_end = a.bottom_width * kLargest * kLargest + grows * (720.0 - a.playline) + 84.0 * kLargest;
  const double needed = std::max(720.0 - (far_end - 60.0), near_end * height / width);
  const double shown = width > height ? std::clamp(needed, kShown, 720.0) : 560.0;
  // A small one at twice its size, for the textures without smaller copies.
  const int times = double(height) < shown * 0.9 ? 2 : 1;
  width *= times;
  height *= times;
  View view;
  view.width = float(width);
  view.height = float(height);
  view.center = view.width * 0.5f;
  view.top = float(720.0 - shown);
  view.zoom = float(view.height / shown);
  BuildScene(scene_, view, look, colors, effects, time);
  return DrawScene(device, context, width, height, scene_, picture, back);
}

#ifdef _WIN32
ID3D11ShaderResourceView* Renderer::DrawScene(ID3D11Device* device, ID3D11DeviceContext* context, int width, int height,
                                              const Scene& scene, ID3D11ShaderResourceView* picture,
                                              const std::array<float, 3>& back, ID3D11ShaderResourceView* under) {
  if (!device || !context || !Ready() || scene.vertices.empty() || !Prepare(device, context)) return nullptr;
  Gpu& g = *gpu_;
  if (!g.Size(device, width, height)) return nullptr;
  const UINT count = UINT(scene.vertices.size()) + 6;  // six more for `under`
  if (count > g.room) {
    SafeRelease(g.vertices);
    D3D11_BUFFER_DESC desc = {};
    desc.ByteWidth = (count + count / 2) * UINT(sizeof(Vertex));
    desc.Usage = D3D11_USAGE_DYNAMIC;
    desc.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    desc.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
    g.room = 0;
    if (FAILED(device->CreateBuffer(&desc, nullptr, &g.vertices))) return nullptr;
    g.room = count + count / 2;
  }
  D3D11_MAPPED_SUBRESOURCE mapped = {};
  if (FAILED(context->Map(g.vertices, 0, D3D11_MAP_WRITE_DISCARD, 0, &mapped))) return nullptr;
  std::memcpy(mapped.pData, scene.vertices.data(), scene.vertices.size() * sizeof(Vertex));
  const float w = float(width), h = float(height);
  const Vertex whole[6] = {{0, 0, 0, 0, 1, 1, 1, 1}, {0, h, 0, 1, 1, 1, 1, 1}, {w, h, 1, 1, 1, 1, 1, 1},
                           {0, 0, 0, 0, 1, 1, 1, 1}, {w, h, 1, 1, 1, 1, 1, 1}, {w, 0, 1, 0, 1, 1, 1, 1}};
  std::memcpy(static_cast<Vertex*>(mapped.pData) + scene.vertices.size(), whole, sizeof(whole));
  context->Unmap(g.vertices, 0);

  context->OMSetRenderTargets(1, &g.target, nullptr);
  const float clear[4] = {back[0], back[1], back[2], 1.0f};
  context->ClearRenderTargetView(g.target, clear);
  const D3D11_VIEWPORT viewport = {0, 0, w, h, 0.0f, 1.0f};
  context->RSSetViewports(1, &viewport);
  context->RSSetState(g.raster);
  context->OMSetDepthStencilState(g.depth, 0);
  const UINT stride = sizeof(Vertex), offset = 0;
  context->IASetInputLayout(g.layout);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->IASetVertexBuffers(0, 1, &g.vertices, &stride, &offset);
  context->VSSetShader(g.vs, nullptr, 0);
  context->VSSetConstantBuffers(0, 1, &g.constants);
  context->PSSetConstantBuffers(0, 1, &g.constants);
  context->PSSetSamplers(0, 2, g.samplers);
  struct Constants {
    std::array<std::array<float, 4>, 3> color;
    float target[4];
  } constants = {};
  constants.target[0] = 2.0f / w;
  constants.target[1] = 2.0f / h;
  auto draw = [&](Shade shade, ID3D11BlendState* blend, const std::array<std::array<float, 4>, 3>& color,
                  ID3D11ShaderResourceView* const (&views)[4], UINT first, UINT vertices) {
    constants.color = color;
    context->UpdateSubresource(g.constants, 0, nullptr, &constants, 0, 0);
    context->PSSetShader(g.ps[size_t(shade)], nullptr, 0);
    context->PSSetShaderResources(0, 4, views);
    const float factor[4] = {};
    context->OMSetBlendState(blend, factor, 0xFFFFFFFF);
    context->Draw(vertices, first);
  };
  if (under) {
    ID3D11ShaderResourceView* const views[4] = {under, g.blank, g.blank, g.noise};
    draw(Shade::kSprite, g.blends[2], {{{1, 1, 1, 1}, {1, 1, 1, 1}, {1, 1, 1, 1}}}, views,
         UINT(scene.vertices.size()), 6);
  }
  for (const Batch& b : scene.batches) {
    ID3D11ShaderResourceView* views[4] = {g.blank, g.blank, g.blank, g.noise};
    for (int i = 0; i < 3; ++i) {
      if (b.texture[size_t(i)] >= 0) views[i] = g.textures[size_t(b.texture[size_t(i)])];
    }
    if (b.shade == Shade::kSurface && picture) views[0] = picture;
    draw(b.shade, g.blends[b.add ? 1 : 0], b.color, views, b.first, b.count);
  }
  ID3D11ShaderResourceView* const none[4] = {};
  context->PSSetShaderResources(0, 4, none);
  context->OMSetRenderTargets(0, nullptr, nullptr);
  return g.view;
}
#else
#include "highway_render_draw_gpu.inc"
#endif

}  // namespace launcher::highway
