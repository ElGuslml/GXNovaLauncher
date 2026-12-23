// The highway's scene on the GPU on macOS (highway_render.h): highway_render.cpp's Direct3D half, with Metal. The same
// materials: a change to one's shaders is a change to the other's.

#include "highway_render.h"

#import <Metal/Metal.h>

#include <algorithm>
#include <cstring>

#include "launcher_log.h"

namespace launcher::highway {

namespace {

constexpr const char* kShader = R"(
#include <metal_stdlib>
using namespace metal;
struct Draw {
  float4 c0, c1, c2;
  float4 target;  // xy: 2 / its size
};
struct In {
  packed_float2 position;
  packed_float2 uv;
  packed_float4 color;
};
struct Out {
  float4 position [[position]];
  float2 uv;
  float4 color;
};
vertex Out highway_vertex(uint id [[vertex_id]], const device In* vertices [[buffer(0)]],
                          constant Draw& d [[buffer(1)]]) {
  float2 position = float2(vertices[id].position);
  Out o;
  o.position = float4(position.x * d.target.x - 1.0, 1.0 - position.y * d.target.y, 0.0, 1.0);
  o.uv = float2(vertices[id].uv);
  o.color = float4(vertices[id].color);
  return o;
}

fragment float4 sprite(Out i [[stage_in]], constant Draw& d [[buffer(1)]], texture2d<float> t0 [[texture(0)]],
                       sampler clamped [[sampler(0)]]) {
  return t0.sample(clamped, i.uv) * d.c0 * i.color;
}

static float4 over(float4 a, float4 b, float4 c, float4 color) {
  return float4(mix(mix(a.rgb, b.rgb, b.a), c.rgb, c.a), a.a + b.a + c.a) * color;
}
fragment float4 three_pass(Out i [[stage_in]], constant Draw& d [[buffer(1)]], texture2d<float> t0 [[texture(0)]],
                           texture2d<float> t1 [[texture(1)]], texture2d<float> t2 [[texture(2)]],
                           sampler clamped [[sampler(0)]]) {
  return over(t0.sample(clamped, i.uv) * d.c0, t1.sample(clamped, i.uv) * d.c1, t2.sample(clamped, i.uv) * d.c2,
              i.color);
}
// A star's: two sheets and a cap of one picture.
fragment float4 star(Out i [[stage_in]], constant Draw& d [[buffer(1)]], texture2d<float> t0 [[texture(0)]],
                     texture2d<float> t1 [[texture(1)]], texture2d<float> t2 [[texture(2)]],
                     sampler clamped [[sampler(0)]]) {
  return over(t0.sample(clamped, i.uv) * d.c0, t1.sample(clamped, i.uv) * d.c1,
              t2.sample(clamped, (i.uv - d.c2.xy) * d.c2.zw), i.color);
}
// The surface: its texture's alpha is not used.
fragment float4 surface(Out i [[stage_in]], texture2d<float> t0 [[texture(0)]], sampler wrapped [[sampler(1)]]) {
  return float4(t0.sample(wrapped, i.uv).rgb * i.color.rgb, i.color.a);
}
// A held sustain's: across it from its middle (0) to its edges (1).
fragment float4 glow(Out i [[stage_in]]) {
  float a = saturate((1.0 - abs(i.uv.x)) * 1.3333);
  return float4(i.color.rgb, a * a * i.color.a);
}
// c1: the noise's speed; c2: how far it bends the picture, how much it lights it, and the time.
fragment float4 fire(Out i [[stage_in]], constant Draw& d [[buffer(1)]], texture2d<float> t0 [[texture(0)]],
                     texture3d<float> noise [[texture(3)]], sampler clamped [[sampler(0)]],
                     sampler wrapped [[sampler(1)]]) {
  float n = 2.0 * noise.sample(wrapped, fract(d.c2.w * d.c1.xyz) + float3(i.uv.x, i.uv.y * 0.6, 0.0)).x;
  float4 r = t0.sample(clamped, i.uv + (n - 1.0) * d.c2.xy) * d.c0 * i.color;
  return r * float4(float3(1.0 + (n - 2.0) * d.c2.z), saturate(n));
}
)";

constexpr MTLPixelFormat kColour = MTLPixelFormatRGBA8Unorm;

enum Blend { kBlended, kAdded, kReplaced };

struct Constants {
  std::array<std::array<float, 4>, 3> color;
  float target[4];
};
static_assert(sizeof(Constants) == 64 && sizeof(Vertex) == 32);

id<MTLTexture> TextureFrom(ID3D11ShaderResourceView* view) { return (__bridge id<MTLTexture>)(void*)view; }

}  // namespace

struct Renderer::Gpu {
  bool failed = false;
  id<MTLRenderPipelineState> pipelines[6][2];  // Shade's order; blended, added
  id<MTLRenderPipelineState> replaced;         // a sprite over everything (`under`)
  id<MTLSamplerState> samplers[2];
  std::vector<id<MTLTexture>> textures;
  id<MTLTexture> noise;
  id<MTLTexture> blank;  // clear, for a pass without a texture
  id<MTLTexture> picture;
  int width = 0, height = 0;
  bool mips = false;  // the textures' smaller copies still to be made

  static id<MTLTexture> Texture2DFrom(id<MTLDevice> device, const uint8_t* rgba, int width, int height, bool mips) {
    if (width <= 0 || height <= 0) return nil;
    MTLTextureDescriptor* desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:kColour
                                                                                    width:NSUInteger(width)
                                                                                   height:NSUInteger(height)
                                                                                mipmapped:mips];
    id<MTLTexture> texture = [device newTextureWithDescriptor:desc];
    [texture replaceRegion:MTLRegionMake2D(0, 0, NSUInteger(width), NSUInteger(height))
               mipmapLevel:0
                 withBytes:rgba
               bytesPerRow:NSUInteger(width) * 4];
    return texture;
  }

  static id<MTLTexture> VolumeFrom(id<MTLDevice> device, const std::vector<uint8_t>& values, int width, int height,
                                   int depth) {
    if (width <= 0 || height <= 0 || depth <= 0) return nil;
    MTLTextureDescriptor* desc = [MTLTextureDescriptor new];
    desc.textureType = MTLTextureType3D;
    desc.pixelFormat = MTLPixelFormatR8Unorm;
    desc.width = NSUInteger(width);
    desc.height = NSUInteger(height);
    desc.depth = NSUInteger(depth);
    id<MTLTexture> texture = [device newTextureWithDescriptor:desc];
    [texture replaceRegion:MTLRegionMake3D(0, 0, 0, desc.width, desc.height, desc.depth)
               mipmapLevel:0
                     slice:0
                 withBytes:values.data()
               bytesPerRow:desc.width
             bytesPerImage:desc.width * desc.height];
    return texture;
  }

  bool Create(id<MTLDevice> device) {
    NSError* error = nil;
    id<MTLLibrary> library = [device newLibraryWithSource:@(kShader) options:nil error:&error];
    if (!library) {
      Log("highway preview: the shaders not compiled: %s", error.localizedDescription.UTF8String);
      return false;
    }
    MTLRenderPipelineDescriptor* desc = [MTLRenderPipelineDescriptor new];
    desc.vertexFunction = [library newFunctionWithName:@"highway_vertex"];
    MTLRenderPipelineColorAttachmentDescriptor* target = desc.colorAttachments[0];
    target.pixelFormat = kColour;
    // The picture stays opaque.
    target.writeMask = MTLColorWriteMaskRed | MTLColorWriteMaskGreen | MTLColorWriteMaskBlue;
    target.sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
    auto make = [&](const char* entry, Blend blend) {
      desc.fragmentFunction = [library newFunctionWithName:@(entry)];
      target.blendingEnabled = blend != kReplaced;
      target.destinationRGBBlendFactor = blend == kBlended ? MTLBlendFactorOneMinusSourceAlpha : MTLBlendFactorOne;
      id<MTLRenderPipelineState> pipeline = [device newRenderPipelineStateWithDescriptor:desc error:&error];
      if (!pipeline) Log("highway preview: no pipeline for %s: %s", entry, error.localizedDescription.UTF8String);
      return pipeline;
    };
    constexpr const char* kEntries[6] = {"sprite", "three_pass", "star", "surface", "glow", "fire"};  // Shade's order
    for (int i = 0; i < 6; ++i) {
      for (int blend = 0; blend < 2; ++blend) {
        if (!(pipelines[i][blend] = make(kEntries[i], Blend(blend)))) return false;
      }
    }
    if (!(replaced = make("sprite", kReplaced))) return false;
    for (int i = 0; i < 2; ++i) {
      MTLSamplerDescriptor* sampler = [MTLSamplerDescriptor new];
      sampler.minFilter = sampler.magFilter = MTLSamplerMinMagFilterLinear;
      sampler.mipFilter = MTLSamplerMipFilterLinear;
      sampler.maxAnisotropy = i ? 8 : 1;
      sampler.sAddressMode = sampler.tAddressMode = sampler.rAddressMode =
          i ? MTLSamplerAddressModeRepeat : MTLSamplerAddressModeClampToEdge;
      if (!(samplers[i] = [device newSamplerStateWithDescriptor:sampler])) return false;
    }
    const uint8_t clear[4] = {0, 0, 0, 0};
    blank = Texture2DFrom(device, clear, 1, 1, false);
    return blank != nil;
  }

  bool Size(id<MTLDevice> device, int w, int h) {
    if (picture && width == w && height == h) return true;
    width = w;
    height = h;
    MTLTextureDescriptor* desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:kColour
                                                                                    width:NSUInteger(w)
                                                                                   height:NSUInteger(h)
                                                                                mipmapped:NO];
    desc.storageMode = MTLStorageModePrivate;
    desc.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
    picture = [device newTextureWithDescriptor:desc];
    return picture != nil;
  }
};

Renderer::Renderer() = default;

Renderer::~Renderer() {
  if (thread_.joinable()) thread_.join();
}

void Renderer::Release() { gpu_.reset(); }

bool Renderer::Failed() const {
  std::lock_guard lock(mutex_);
  return (done_ && !ok_) || (gpu_ && gpu_->failed);
}

bool Renderer::Prepare(ID3D11Device* opaque_device, ID3D11DeviceContext*) {
  if (gpu_) return !gpu_->failed;
  id<MTLDevice> device = (__bridge id<MTLDevice>)(void*)opaque_device;
  gpu_ = std::make_unique<Gpu>();
  bool ok = gpu_->Create(device);
  // The noise is the last of the images (Load).
  for (size_t i = 0; ok && i + 1 < images_.size(); ++i) {
    const Image& image = images_[i];
    // Smaller copies where the game's file has them: the others are seen with their grain, as in the game.
    gpu_->textures.push_back(Gpu::Texture2DFrom(device, image.rgba.data(), image.width, image.height, image.mips));
    gpu_->mips |= image.mips;
    ok = gpu_->textures.back() != nil;
  }
  if (ok) {
    const Image& n = images_.back();
    gpu_->noise = Gpu::VolumeFrom(device, n.rgba, n.width, n.height, n.depth);
    ok = gpu_->noise != nil;
  }
  gpu_->failed = !ok;
  if (!ok) Log("highway preview: not made on this graphics card");
  return ok;
}

ID3D11ShaderResourceView* Renderer::DrawScene(ID3D11Device* opaque_device, ID3D11DeviceContext* context, int width,
                                              int height, const Scene& scene, ID3D11ShaderResourceView* picture,
                                              const std::array<float, 3>& back, ID3D11ShaderResourceView* under) {
  if (!opaque_device || !context || !Ready() || scene.vertices.empty()) return nullptr;
  @autoreleasepool {
    if (!Prepare(opaque_device, context)) return nullptr;
    id<MTLDevice> device = (__bridge id<MTLDevice>)(void*)opaque_device;
    id<MTLCommandQueue> queue = (__bridge id<MTLCommandQueue>)(void*)context;
    Gpu& g = *gpu_;
    if (!g.Size(device, width, height)) return nullptr;
    // A buffer a frame: the GPU may still read the last one's.
    const float w = float(width), h = float(height);
    const Vertex whole[6] = {{0, 0, 0, 0, 1, 1, 1, 1}, {0, h, 0, 1, 1, 1, 1, 1}, {w, h, 1, 1, 1, 1, 1, 1},
                             {0, 0, 0, 0, 1, 1, 1, 1}, {w, h, 1, 1, 1, 1, 1, 1}, {w, 0, 1, 0, 1, 1, 1, 1}};
    const size_t bytes = scene.vertices.size() * sizeof(Vertex);
    id<MTLBuffer> vertices = [device newBufferWithLength:bytes + sizeof(whole) options:MTLResourceStorageModeShared];
    if (!vertices) return nullptr;
    std::memcpy(vertices.contents, scene.vertices.data(), bytes);
    std::memcpy(static_cast<char*>(vertices.contents) + bytes, whole, sizeof(whole));  // for `under`

    id<MTLCommandBuffer> commands = [queue commandBuffer];
    if (g.mips) {
      id<MTLBlitCommandEncoder> mips = [commands blitCommandEncoder];
      for (id<MTLTexture> texture : g.textures) {
        if (texture.mipmapLevelCount > 1) [mips generateMipmapsForTexture:texture];
      }
      [mips endEncoding];
      g.mips = false;
    }
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor new];
    pass.colorAttachments[0].texture = g.picture;
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].storeAction = MTLStoreActionStore;
    pass.colorAttachments[0].clearColor = MTLClearColorMake(back[0], back[1], back[2], 1.0);
    id<MTLRenderCommandEncoder> encoder = [commands renderCommandEncoderWithDescriptor:pass];
    [encoder setCullMode:MTLCullModeNone];
    [encoder setVertexBuffer:vertices offset:0 atIndex:0];
    [encoder setFragmentSamplerState:g.samplers[0] atIndex:0];
    [encoder setFragmentSamplerState:g.samplers[1] atIndex:1];
    [encoder setFragmentTexture:g.noise atIndex:3];
    Constants constants = {};
    constants.target[0] = 2.0f / w;
    constants.target[1] = 2.0f / h;
    auto draw = [&](id<MTLRenderPipelineState> pipeline, const std::array<std::array<float, 4>, 3>& color, size_t first,
                    size_t count) {
      constants.color = color;
      [encoder setRenderPipelineState:pipeline];
      [encoder setVertexBytes:&constants length:sizeof(constants) atIndex:1];
      [encoder setFragmentBytes:&constants length:sizeof(constants) atIndex:1];
      [encoder drawPrimitives:MTLPrimitiveTypeTriangle vertexStart:first vertexCount:count];
    };
    if (under) {
      [encoder setFragmentTexture:TextureFrom(under) atIndex:0];
      draw(g.replaced, {{{1, 1, 1, 1}, {1, 1, 1, 1}, {1, 1, 1, 1}}}, scene.vertices.size(), 6);
    }
    for (const Batch& b : scene.batches) {
      if (!b.count) continue;
      for (size_t i = 0; i < 3; ++i) {
        id<MTLTexture> texture = b.texture[i] >= 0 ? g.textures[size_t(b.texture[i])] : g.blank;
        if (i == 0 && b.shade == Shade::kSurface && picture) texture = TextureFrom(picture);
        [encoder setFragmentTexture:texture atIndex:i];
      }
      draw(g.pipelines[size_t(b.shade)][b.add ? kAdded : kBlended], b.color, b.first, b.count);
    }
    [encoder endEncoding];
    [commands commit];  // before the launcher's own frame, on the same queue
    return (ID3D11ShaderResourceView*)(__bridge void*)g.picture;
  }
}

}  // namespace launcher::highway
