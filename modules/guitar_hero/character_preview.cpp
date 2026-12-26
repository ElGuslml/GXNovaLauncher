// A character's look drawn in 3D (character_preview.h).

#include "character_preview.h"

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
#include <chrono>
#include <cmath>
#include <span>
#include <thread>
#include <cstring>
#include <stdexcept>
#include <utility>

#include "gh_formats.h"
#include "gh_models.h"
#include "launcher_log.h"

namespace launcher {

namespace {

using Span = std::span<const uint8_t>;

struct Bad : std::runtime_error {
  using std::runtime_error::runtime_error;
};

uint32_t W(Span b, size_t at) {
  if (at + 4 > b.size()) throw Bad("the skin ends too soon");
  return gh::BE32(b, at);
}
uint16_t H(Span b, size_t at) {
  if (at + 2 > b.size()) throw Bad("the skin ends too soon");
  return gh::BE16(b, at);
}
float F(Span b, size_t at) {
  if (at + 4 > b.size()) throw Bad("the skin ends too soon");
  return gh::BEF(b, at);
}

float HalfToFloat(uint16_t h) {
  const uint32_t sign = uint32_t(h >> 15) << 31;
  const int exp = (h >> 10) & 0x1F;
  const uint32_t mant = h & 0x3FF;
  float out;
  if (exp == 0) {
    out = std::ldexp(float(mant), -24);
  } else if (exp == 31) {
    out = mant ? NAN : INFINITY;
  } else {
    out = std::ldexp(float(mant | 0x400), exp - 25);
  }
  return sign ? -out : out;
}

// GH5's / WoR's packed normal: x in bits 0-10, y in 11-21 (signed, / 1023), z in 22-31 (signed, / 511).
void UnpackNormal(uint32_t v, float n[3]) {
  auto s = [](uint32_t bits, int width) {
    const int32_t x = int32_t(bits << (32 - width)) >> (32 - width);
    return float(x);
  };
  n[0] = s(v & 0x7FF, 11) / 1023.0f;
  n[1] = s((v >> 11) & 0x7FF, 11) / 1023.0f;
  n[2] = s((v >> 22) & 0x3FF, 10) / 511.0f;
  const float len = std::sqrt(n[0] * n[0] + n[1] * n[1] + n[2] * n[2]);
  if (len > 1e-6f) {
    for (int k = 0; k < 3; ++k) n[k] /= len;
  } else {
    n[0] = 0, n[1] = 1, n[2] = 0;
  }
}

// A normal map's look: blue on average, red and green near the middle.
bool LooksLikeNormalMap(const PreviewModel::Texture& t) {
  if (t.rgba.empty()) return false;
  double r = 0, g = 0, b = 0;
  size_t count = 0;
  const size_t pixels = t.rgba.size() / 4;
  const size_t step = std::max<size_t>(1, pixels / 4096);
  for (size_t i = 0; i < pixels; i += step) {
    r += t.rgba[i * 4], g += t.rgba[i * 4 + 1], b += t.rgba[i * 4 + 2];
    ++count;
  }
  r /= double(count), g /= double(count), b /= double(count);
  return b > 170 && std::abs(r - 128) < 45 && std::abs(g - 128) < 45;
}

struct Material {
  std::vector<uint32_t> textures;
  bool blended = false;
  float cutoff = 0.0f;
};

void ReadSkin(Span skin, Span tex, PreviewModel& model) {
  if (skin.size() < 0x90) throw Bad("not a skin");
  // The materials: their textures, blend and cutoff.
  std::map<uint32_t, Material> materials;
  const uint32_t mb = W(skin, 0x84);
  size_t a = 0x90;
  for (uint32_t i = 0, count = H(skin, 0x82); i < count; ++i) {
    const uint32_t size = W(skin, a + 0x94);
    if (size < 0xC0 || a + size > skin.size()) throw Bad("a material's size not understood");
    Material m;
    const uint32_t ntex = W(skin, a + 0x88), toff = W(skin, a + 0x8C);
    if (ntex > 64 || toff + 4 * size_t(ntex) > size) throw Bad("a material's textures not understood");
    for (uint32_t t = 0; t < ntex; ++t) m.textures.push_back(W(skin, a + toff + 4 * size_t(t)));
    m.blended = W(skin, a + 0xA8) != 0;
    m.cutoff = float(W(skin, a + 0xB8) >> 24) / 255.0f;
    materials[W(skin, a)] = std::move(m);
    a += size;
  }
  // Each material's colour texture: its first that is not a normal map (decoded once each).
  auto texture = [&](uint32_t key) -> const PreviewModel::Texture* {
    auto it = model.textures.find(key);
    if (it == model.textures.end()) {
      PreviewModel::Texture t;
      if (!tex.empty()) {
        gh::Image image = gh::DecodeTexture(tex, key);
        t.rgba = std::move(image.rgba);
        t.width = image.width;
        t.height = image.height;
      }
      it = model.textures.emplace(key, std::move(t)).first;
    }
    return it->second.rgba.empty() ? nullptr : &it->second;
  };
  std::map<uint32_t, uint32_t> colour_of;
  for (const auto& [key, m] : materials) {
    uint32_t chosen = 0;
    for (uint32_t t : m.textures) {
      const PreviewModel::Texture* image = texture(t);
      if (!image) continue;
      if (!chosen) chosen = t;
      if (!LooksLikeNormalMap(*image)) {
        chosen = t;
        break;
      }
    }
    colour_of[key] = chosen;
  }

  // The meshes: 0x90-byte records after the scene's header.
  const size_t s0 = gh::Align(0x80 + size_t(mb), 0x80);
  const size_t base = s0 + 0x20;
  const uint32_t n = W(skin, s0 + 0x4C);
  const size_t r0 = s0 + W(skin, s0 + 0x80);
  if (n > 4096) throw Bad("too many meshes");
  for (int k = 0; k < 3; ++k) model.lo[k] = INFINITY, model.hi[k] = -INFINITY;
  for (uint32_t i = 0; i < n; ++i) {
    const size_t r = r0 + 0x90 * size_t(i);
    const uint32_t A = W(skin, r + 0x18), s1 = W(skin, r + 0x1C);
    const uint32_t stride = s1 >> 24, vc = s1 & 0xFFFFFF;
    const uint32_t B = W(skin, r + 0x30), ic = W(skin, r + 0x78), C = W(skin, r + 0x68);
    const uint32_t material = W(skin, r + 0x50);
    if (!vc || !ic || stride < 4) continue;
    PreviewModel::Mesh mesh;
    mesh.vertices.resize(size_t(vc) * 8);
    // The third stream's groups: a position and a normal per vertex, in the vertices' order.
    size_t p = base + C;
    uint32_t done = 0;
    while (done < vc) {
      const uint32_t cnt = W(skin, p);
      if (W(skin, p + 12) != 0xFACEF000 || cnt == 0 || done + cnt > vc) throw Bad("a mesh's vertex groups not understood");
      for (uint32_t j = 0; j < cnt; ++j) {
        const size_t at = p + 16 + 32 * size_t(j);
        float* v = &mesh.vertices[size_t(done + j) * 8];
        v[0] = F(skin, at), v[1] = F(skin, at + 4), v[2] = F(skin, at + 8);
        UnpackNormal(W(skin, at + 16), v + 3);
        for (int k = 0; k < 3; ++k) {
          model.lo[k] = std::min(model.lo[k], v[k]);
          model.hi[k] = std::max(model.hi[k], v[k]);
        }
      }
      done += cnt;
      p += 16 + 32 * size_t(cnt);
    }
    // The first stream: the colour (4 bytes) then the first UV set, two half floats.
    const size_t uv_at = stride >= 8 ? 4 : 0;
    for (uint32_t j = 0; j < vc; ++j) {
      const size_t at = base + A + size_t(stride) * j + uv_at;
      mesh.vertices[size_t(j) * 8 + 6] = HalfToFloat(H(skin, at));
      mesh.vertices[size_t(j) * 8 + 7] = HalfToFloat(H(skin, at + 2));
    }
    mesh.indices.resize(ic);
    for (uint32_t j = 0; j < ic; ++j) {
      mesh.indices[j] = H(skin, base + B + 2 * size_t(j));
      if (mesh.indices[j] >= vc) throw Bad("an index past a mesh's vertices");
    }
    mesh.indices.resize(ic - ic % 3);
    if (auto it = materials.find(material); it != materials.end()) {
      mesh.texture = colour_of[material];
      mesh.blended = it->second.blended;
      mesh.cutoff = it->second.cutoff;
    }
    model.meshes.push_back(std::move(mesh));
  }
  if (model.meshes.empty()) throw Bad("no mesh");
  // The textures no mesh draws let go.
  std::erase_if(model.textures, [&](const auto& entry) {
    return std::none_of(model.meshes.begin(), model.meshes.end(),
                        [&](const PreviewModel::Mesh& m) { return m.texture == entry.first; });
  });
}

// --- Matrices: row vectors (v * M), as the shaders read them (row_major) ---

struct Mat {
  float m[4][4] = {};
};
Mat Mul(const Mat& a, const Mat& b) {
  Mat r;
  for (int i = 0; i < 4; ++i)
    for (int j = 0; j < 4; ++j)
      for (int k = 0; k < 4; ++k) r.m[i][j] += a.m[i][k] * b.m[k][j];
  return r;
}
void Normalize(float v[3]) {
  const float len = std::sqrt(v[0] * v[0] + v[1] * v[1] + v[2] * v[2]);
  if (len > 1e-8f) v[0] /= len, v[1] /= len, v[2] /= len;
}
void Cross(const float a[3], const float b[3], float out[3]) {
  out[0] = a[1] * b[2] - a[2] * b[1];
  out[1] = a[2] * b[0] - a[0] * b[2];
  out[2] = a[0] * b[1] - a[1] * b[0];
}
float Dot(const float a[3], const float b[3]) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }

Mat LookAt(const float eye[3], const float at[3], const float up[3]) {
  float z[3] = {eye[0] - at[0], eye[1] - at[1], eye[2] - at[2]};
  Normalize(z);
  float x[3];
  Cross(up, z, x);
  Normalize(x);
  float y[3];
  Cross(z, x, y);
  Mat v;
  for (int k = 0; k < 3; ++k) {
    v.m[k][0] = x[k];
    v.m[k][1] = y[k];
    v.m[k][2] = z[k];
  }
  v.m[3][0] = -Dot(x, eye);
  v.m[3][1] = -Dot(y, eye);
  v.m[3][2] = -Dot(z, eye);
  v.m[3][3] = 1.0f;
  return v;
}

Mat Perspective(float fov_y, float aspect, float zn, float zf) {
  const float ys = 1.0f / std::tan(fov_y * 0.5f), xs = ys / aspect;
  Mat p;
  p.m[0][0] = xs;
  p.m[1][1] = ys;
  p.m[2][2] = zf / (zn - zf);
  p.m[2][3] = -1.0f;
  p.m[3][2] = zn * zf / (zn - zf);
  return p;
}

// What the shaders are given: the view, the light, and each mesh's cutoff and blending.
struct Constants {
  float view_projection[16];
  float light[4];
  float material[4];
};

// The look whose corners are `lo` and `hi` in a picture of `width` x `height`, turned by `yaw` and seen from `pitch`.
Constants ViewOf(const float (&lo)[3], const float (&hi)[3], int width, int height, float yaw, float pitch) {
  // The camera: around the look's upright axis (y), its whole height in view.
  const float centre[3] = {(lo[0] + hi[0]) * 0.5f, (lo[1] + hi[1]) * 0.5f,
                           (lo[2] + hi[2]) * 0.5f};
  const float tall = std::max(0.1f, hi[1] - lo[1]);
  const float wide = 0.5f * std::sqrt((hi[0] - lo[0]) * (hi[0] - lo[0]) +
                                      (hi[2] - lo[2]) * (hi[2] - lo[2]));
  const float fov = 0.52f;  // about 30 degrees
  const float aspect = float(width) / float(height);
  const float distance =
      std::max(tall * 0.54f / std::tan(fov * 0.5f), wide / (std::tan(fov * 0.5f) * aspect)) + wide;
  const float eye[3] = {centre[0] + std::sin(yaw) * std::cos(pitch) * distance, centre[1] + std::sin(pitch) * distance,
                        centre[2] + std::cos(yaw) * std::cos(pitch) * distance};
  const float up[3] = {0, 1, 0};
  const Mat view_projection = Mul(LookAt(eye, centre, up), Perspective(fov, aspect, distance * 0.05f, distance * 4.0f));
  // The light from the viewer's side, above and to the left.
  float to_eye[3] = {eye[0] - centre[0], 0.0f, eye[2] - centre[2]};
  Normalize(to_eye);
  float left[3];
  Cross(up, to_eye, left);
  float light[3] = {to_eye[0] - left[0] * 0.45f, 0.65f, to_eye[2] - left[2] * 0.45f};
  Normalize(light);
  Constants constants = {};
  std::memcpy(constants.view_projection, view_projection.m, sizeof(constants.view_projection));
  constants.light[0] = light[0], constants.light[1] = light[1], constants.light[2] = light[2];
  return constants;
}

#ifdef _WIN32
constexpr char kShader[] = R"(
#pragma pack_matrix(row_major)
cbuffer Frame : register(b0) {
  float4x4 view_projection;
  float4 light;      // xyz: towards the light
  float4 material;   // x: cutoff, y: blended
};
struct In { float3 position : POSITION; float3 normal : NORMAL; float2 uv : TEXCOORD; };
struct Out { float4 position : SV_Position; float3 normal : NORMAL; float2 uv : TEXCOORD; };
Out vs(In i) {
  Out o;
  o.position = mul(float4(i.position, 1.0), view_projection);
  o.normal = i.normal;
  o.uv = i.uv;
  return o;
}
Texture2D colour : register(t0);
SamplerState linear_wrap : register(s0);
float4 ps(Out i, bool front : SV_IsFrontFace) : SV_Target {
  float4 c = colour.Sample(linear_wrap, i.uv);
  if (c.a < material.x) discard;
  float3 n = normalize(i.normal);
  if (!front) n = -n;
  float lit = 0.42 + 0.58 * saturate(dot(n, light.xyz));
  return float4(c.rgb * lit, material.y > 0.5 ? c.a : 1.0);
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

PreviewModel LoadPreviewModel(const std::filesystem::path& pak, const std::filesystem::path& pab, const std::string& mesh) {
  PreviewModel model;
  gh::ArchiveReader archive;
  if (!archive.Open(pak, pab)) {
    model.error = "the pack's archive not read";
    return model;
  }
  const auto skin = archive.Read(mesh + ".skin");
  if (!skin) {
    model.error = "its skin is not in the pack";
    return model;
  }
  const auto tex = archive.Read(mesh + ".tex");
  try {
    ReadSkin(*skin, tex ? Span(*tex) : Span(), model);
  } catch (const std::exception& e) {
    model = PreviewModel{};
    model.error = e.what();
  }
  return model;
}

#ifdef _WIN32
struct CharacterPreview::Gpu {
  struct Mesh {
    ID3D11Buffer* vertices = nullptr;
    ID3D11Buffer* indices = nullptr;
    UINT count = 0;
    uint32_t texture = 0;
    bool blended = false;
    float cutoff = 0.0f;
  };
  std::vector<Mesh> meshes;
  std::map<uint32_t, ID3D11ShaderResourceView*> textures;
  float lo[3] = {}, hi[3] = {};
  ~Gpu() {
    for (Mesh& m : meshes) {
      SafeRelease(m.vertices);
      SafeRelease(m.indices);
    }
    for (auto& [key, view] : textures) SafeRelease(view);
  }
};

struct CharacterPreview::Target {
  int width = 0, height = 0;
  UINT samples = 1;
  ID3D11Texture2D* colour = nullptr;  // multisampled, or the picture itself with one sample
  ID3D11RenderTargetView* colour_view = nullptr;
  ID3D11Texture2D* depth = nullptr;
  ID3D11DepthStencilView* depth_view = nullptr;
  ID3D11Texture2D* picture = nullptr;
  ID3D11ShaderResourceView* picture_view = nullptr;
  ~Target() {
    SafeRelease(colour_view);
    SafeRelease(depth_view);
    SafeRelease(picture_view);
    if (picture == colour) picture = nullptr;
    SafeRelease(colour);
    SafeRelease(depth);
    SafeRelease(picture);
  }
};

struct CharacterPreview::Pipeline {
  ID3D11VertexShader* vs = nullptr;
  ID3D11PixelShader* ps = nullptr;
  ID3D11InputLayout* layout = nullptr;
  ID3D11Buffer* constants = nullptr;
  ID3D11SamplerState* sampler = nullptr;
  ID3D11BlendState* opaque = nullptr;
  ID3D11BlendState* blended = nullptr;
  ID3D11DepthStencilState* depth = nullptr;
  ID3D11RasterizerState* raster = nullptr;
  ID3D11ShaderResourceView* white = nullptr;
  bool failed = false;
  ~Pipeline() {
    SafeRelease(vs);
    SafeRelease(ps);
    SafeRelease(layout);
    SafeRelease(constants);
    SafeRelease(sampler);
    SafeRelease(opaque);
    SafeRelease(blended);
    SafeRelease(depth);
    SafeRelease(raster);
    SafeRelease(white);
  }
  bool Create(ID3D11Device* device) {
    ID3DBlob* vs_code = nullptr;
    ID3DBlob* ps_code = nullptr;
    ID3DBlob* errors = nullptr;
    auto compile = [&](const char* entry, const char* profile, ID3DBlob** code) {
      const HRESULT hr = D3DCompile(kShader, sizeof(kShader) - 1, "character_preview", nullptr, nullptr, entry, profile,
                                    D3DCOMPILE_OPTIMIZATION_LEVEL3, 0, code, &errors);
      if (FAILED(hr)) {
        Log("character preview: the %s shader not compiled: %s", entry,
            errors ? static_cast<const char*>(errors->GetBufferPointer()) : "?");
      }
      SafeRelease(errors);
      return SUCCEEDED(hr);
    };
    bool ok = compile("vs", "vs_4_0", &vs_code) && compile("ps", "ps_4_0", &ps_code);
    if (ok) {
      ok = SUCCEEDED(device->CreateVertexShader(vs_code->GetBufferPointer(), vs_code->GetBufferSize(), nullptr, &vs)) &&
           SUCCEEDED(device->CreatePixelShader(ps_code->GetBufferPointer(), ps_code->GetBufferSize(), nullptr, &ps));
    }
    if (ok) {
      const D3D11_INPUT_ELEMENT_DESC elements[] = {
          {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 0, D3D11_INPUT_PER_VERTEX_DATA, 0},
          {"NORMAL", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0, 12, D3D11_INPUT_PER_VERTEX_DATA, 0},
          {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 24, D3D11_INPUT_PER_VERTEX_DATA, 0}};
      ok = SUCCEEDED(device->CreateInputLayout(elements, 3, vs_code->GetBufferPointer(), vs_code->GetBufferSize(), &layout));
    }
    SafeRelease(vs_code);
    SafeRelease(ps_code);
    if (!ok) return false;
    D3D11_BUFFER_DESC cb = {};
    cb.ByteWidth = 96;
    cb.Usage = D3D11_USAGE_DEFAULT;
    cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    D3D11_SAMPLER_DESC sd = {};
    sd.Filter = D3D11_FILTER_ANISOTROPIC;
    sd.MaxAnisotropy = 8;
    sd.AddressU = sd.AddressV = sd.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
    sd.MaxLOD = D3D11_FLOAT32_MAX;
    D3D11_BLEND_DESC bd = {};
    bd.RenderTarget[0].RenderTargetWriteMask = D3D11_COLOR_WRITE_ENABLE_ALL;
    D3D11_BLEND_DESC bb = bd;
    bb.RenderTarget[0].BlendEnable = TRUE;
    bb.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
    bb.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    bb.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
    bb.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ZERO;
    bb.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
    bb.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
    D3D11_DEPTH_STENCIL_DESC dd = {};
    dd.DepthEnable = TRUE;
    dd.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    dd.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
    D3D11_RASTERIZER_DESC rd = {};
    rd.FillMode = D3D11_FILL_SOLID;
    rd.CullMode = D3D11_CULL_NONE;
    rd.FrontCounterClockwise = TRUE;  // the games' winding: the side a normal points to is counter-clockwise
    rd.DepthClipEnable = TRUE;
    rd.MultisampleEnable = TRUE;
    rd.AntialiasedLineEnable = FALSE;
    const uint32_t white_pixel = 0xFFFFFFFF;
    D3D11_TEXTURE2D_DESC wd = {};
    wd.Width = wd.Height = 1;
    wd.MipLevels = wd.ArraySize = 1;
    wd.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    wd.SampleDesc.Count = 1;
    wd.Usage = D3D11_USAGE_IMMUTABLE;
    wd.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    D3D11_SUBRESOURCE_DATA wdata = {&white_pixel, 4, 0};
    ID3D11Texture2D* white_texture = nullptr;
    ok = SUCCEEDED(device->CreateBuffer(&cb, nullptr, &constants)) &&
         SUCCEEDED(device->CreateSamplerState(&sd, &sampler)) && SUCCEEDED(device->CreateBlendState(&bd, &opaque)) &&
         SUCCEEDED(device->CreateBlendState(&bb, &blended)) && SUCCEEDED(device->CreateDepthStencilState(&dd, &depth)) &&
         SUCCEEDED(device->CreateRasterizerState(&rd, &raster)) &&
         SUCCEEDED(device->CreateTexture2D(&wd, &wdata, &white_texture)) &&
         SUCCEEDED(device->CreateShaderResourceView(white_texture, nullptr, &white));
    SafeRelease(white_texture);
    return ok;
  }
};
#else
namespace shaders {
#include "shaders/preview_shaders.inc"
}  // namespace shaders

#include "character_preview_gpu.inc"
#endif

CharacterPreview::CharacterPreview() = default;
CharacterPreview::~CharacterPreview() {
  if (loading_.valid()) loading_.wait();
  Release();
}

void CharacterPreview::Show(const std::string& key, const std::filesystem::path& pak, const std::filesystem::path& pab,
                            const std::string& mesh) {
  if (key == key_) return;
  key_ = key;
  error_.clear();
  gpu_.reset();
  // A look still being read is let finish on its own (its result dropped): std::future's destructor would wait.
  if (loading_.valid()) {
    auto old = std::make_shared<std::future<PreviewModel>>(std::move(loading_));
    std::thread([old] { old->wait(); }).detach();
  }
  if (key.empty()) return;
  loading_ = std::async(std::launch::async, [pak, pab, mesh] { return LoadPreviewModel(pak, pab, mesh); });
}

#ifdef _WIN32
void CharacterPreview::Upload(ID3D11Device* device, PreviewModel model) {
  if (!model.error.empty()) {
    error_ = model.error;
    Log("character preview: %s not shown: %s", key_.c_str(), error_.c_str());
    return;
  }
  auto gpu = std::make_unique<Gpu>();
  std::copy(std::begin(model.lo), std::end(model.lo), gpu->lo);
  std::copy(std::begin(model.hi), std::end(model.hi), gpu->hi);
  // The textures, with their mips made by the GPU.
  for (auto& [key, t] : model.textures) {
    if (t.rgba.empty()) continue;
    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width = UINT(t.width);
    desc.Height = UINT(t.height);
    desc.MipLevels = 0;
    desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = 1;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET;
    desc.MiscFlags = D3D11_RESOURCE_MISC_GENERATE_MIPS;
    ID3D11Texture2D* texture = nullptr;
    ID3D11ShaderResourceView* view = nullptr;
    if (FAILED(device->CreateTexture2D(&desc, nullptr, &texture))) continue;
    ID3D11DeviceContext* context = nullptr;
    device->GetImmediateContext(&context);
    context->UpdateSubresource(texture, 0, nullptr, t.rgba.data(), UINT(t.width) * 4, 0);
    if (SUCCEEDED(device->CreateShaderResourceView(texture, nullptr, &view))) {
      context->GenerateMips(view);
      gpu->textures[key] = view;
    }
    context->Release();
    texture->Release();
  }
  size_t triangles = 0;
  for (const PreviewModel::Mesh& m : model.meshes) {
    Gpu::Mesh mesh;
    D3D11_BUFFER_DESC vb = {};
    vb.ByteWidth = UINT(m.vertices.size() * sizeof(float));
    vb.Usage = D3D11_USAGE_IMMUTABLE;
    vb.BindFlags = D3D11_BIND_VERTEX_BUFFER;
    D3D11_SUBRESOURCE_DATA vdata = {m.vertices.data(), 0, 0};
    D3D11_BUFFER_DESC ib = {};
    ib.ByteWidth = UINT(m.indices.size() * sizeof(uint32_t));
    ib.Usage = D3D11_USAGE_IMMUTABLE;
    ib.BindFlags = D3D11_BIND_INDEX_BUFFER;
    D3D11_SUBRESOURCE_DATA idata = {m.indices.data(), 0, 0};
    if (m.indices.empty() || FAILED(device->CreateBuffer(&vb, &vdata, &mesh.vertices)) ||
        FAILED(device->CreateBuffer(&ib, &idata, &mesh.indices))) {
      SafeRelease(mesh.vertices);
      continue;
    }
    mesh.count = UINT(m.indices.size());
    mesh.texture = m.texture;
    mesh.blended = m.blended;
    mesh.cutoff = m.cutoff;
    triangles += m.indices.size() / 3;
    gpu->meshes.push_back(mesh);
  }
  Log("character preview: %s: %zu meshes, %zu triangles, %zu textures", key_.c_str(), gpu->meshes.size(), triangles,
      gpu->textures.size());
  gpu_ = std::move(gpu);
}

ID3D11ShaderResourceView* CharacterPreview::Draw(ID3D11Device* device, ID3D11DeviceContext* context, int width,
                                                 int height, float yaw, float pitch, const float clear[4]) {
  if (!device || !context || width <= 0 || height <= 0) return nullptr;
  if (loading_.valid() && loading_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    Upload(device, loading_.get());
  }
  if (!gpu_) return nullptr;
  if (!pipeline_) {
    pipeline_ = std::make_unique<Pipeline>();
    pipeline_->failed = !pipeline_->Create(device);
  }
  if (pipeline_->failed) return nullptr;
  // The picture's targets, made again at another size.
  if (!target_ || target_->width != width || target_->height != height) {
    target_.reset();
    auto t = std::make_unique<Target>();
    t->width = width;
    t->height = height;
    UINT quality = 0;
    t->samples = SUCCEEDED(device->CheckMultisampleQualityLevels(DXGI_FORMAT_R8G8B8A8_UNORM, 4, &quality)) && quality
                     ? 4
                     : 1;
    D3D11_TEXTURE2D_DESC desc = {};
    desc.Width = UINT(width);
    desc.Height = UINT(height);
    desc.MipLevels = desc.ArraySize = 1;
    desc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    desc.SampleDesc.Count = t->samples;
    desc.Usage = D3D11_USAGE_DEFAULT;
    desc.BindFlags = D3D11_BIND_RENDER_TARGET | (t->samples == 1 ? D3D11_BIND_SHADER_RESOURCE : 0);
    bool ok = SUCCEEDED(device->CreateTexture2D(&desc, nullptr, &t->colour)) &&
              SUCCEEDED(device->CreateRenderTargetView(t->colour, nullptr, &t->colour_view));
    if (ok && t->samples > 1) {
      D3D11_TEXTURE2D_DESC pd = desc;
      pd.SampleDesc.Count = 1;
      pd.BindFlags = D3D11_BIND_SHADER_RESOURCE;
      ok = SUCCEEDED(device->CreateTexture2D(&pd, nullptr, &t->picture));
    } else if (ok) {
      t->picture = t->colour;
    }
    ok = ok && SUCCEEDED(device->CreateShaderResourceView(t->picture, nullptr, &t->picture_view));
    D3D11_TEXTURE2D_DESC dd = desc;
    dd.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
    dd.BindFlags = D3D11_BIND_DEPTH_STENCIL;
    ok = ok && SUCCEEDED(device->CreateTexture2D(&dd, nullptr, &t->depth)) &&
         SUCCEEDED(device->CreateDepthStencilView(t->depth, nullptr, &t->depth_view));
    if (!ok) return nullptr;
    target_ = std::move(t);
  }
  Target& t = *target_;
  context->OMSetRenderTargets(1, &t.colour_view, t.depth_view);
  context->ClearRenderTargetView(t.colour_view, clear);
  context->ClearDepthStencilView(t.depth_view, D3D11_CLEAR_DEPTH, 1.0f, 0);
  D3D11_VIEWPORT viewport = {0, 0, float(width), float(height), 0.0f, 1.0f};
  context->RSSetViewports(1, &viewport);

  Pipeline& p = *pipeline_;
  context->IASetInputLayout(p.layout);
  context->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  context->VSSetShader(p.vs, nullptr, 0);
  context->PSSetShader(p.ps, nullptr, 0);
  context->VSSetConstantBuffers(0, 1, &p.constants);
  context->PSSetConstantBuffers(0, 1, &p.constants);
  context->PSSetSamplers(0, 1, &p.sampler);
  context->OMSetDepthStencilState(p.depth, 0);
  context->RSSetState(p.raster);
  Constants constants = ViewOf(gpu_->lo, gpu_->hi, width, height, yaw, pitch);
  // In the file's order, as the game draws a skin (the converter puts translucent meshes last).
  for (const Gpu::Mesh& m : gpu_->meshes) {
    constants.material[0] = m.cutoff;
    constants.material[1] = m.blended ? 1.0f : 0.0f;
    constants.material[2] = constants.material[3] = 0.0f;
    context->UpdateSubresource(p.constants, 0, nullptr, &constants, 0, 0);
    auto it = gpu_->textures.find(m.texture);
    ID3D11ShaderResourceView* view = it != gpu_->textures.end() ? it->second : p.white;
    context->PSSetShaderResources(0, 1, &view);
    const float factor[4] = {0, 0, 0, 0};
    context->OMSetBlendState(m.blended ? p.blended : p.opaque, factor, 0xFFFFFFFF);
    const UINT stride = 32, offset = 0;
    context->IASetVertexBuffers(0, 1, &m.vertices, &stride, &offset);
    context->IASetIndexBuffer(m.indices, DXGI_FORMAT_R32_UINT, 0);
    context->DrawIndexed(m.count, 0, 0);
  }
  ID3D11ShaderResourceView* none = nullptr;
  context->PSSetShaderResources(0, 1, &none);
  context->OMSetRenderTargets(0, nullptr, nullptr);
  if (t.samples > 1) context->ResolveSubresource(t.picture, 0, t.colour, 0, DXGI_FORMAT_R8G8B8A8_UNORM);
  return t.picture_view;
}
#endif

void CharacterPreview::Release() {
  gpu_.reset();
  target_.reset();
  pipeline_.reset();
}

}  // namespace launcher
