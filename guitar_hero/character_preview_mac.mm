// A character's look drawn in 3D on macOS (character_preview.h): character_preview.cpp's Direct3D half, with Metal.

#include "character_preview.h"

#import <Metal/Metal.h>

#include <algorithm>
#include <chrono>
#include <cstring>

#include "launcher_log.h"

namespace launcher {

namespace {

constexpr const char* kShader = R"(
#include <metal_stdlib>
using namespace metal;
struct Frame {
  float4x4 view_projection;  // its columns are the matrix's rows: a row vector times it
  float4 light;              // xyz: towards the light
  float4 material;           // x: cutoff, y: blended
};
struct In {
  packed_float3 position;
  packed_float3 normal;
  packed_float2 uv;
};
struct Out {
  float4 position [[position]];
  float3 normal;
  float2 uv;
};
vertex Out preview_vertex(uint id [[vertex_id]], const device In* vertices [[buffer(0)]],
                          constant Frame& frame [[buffer(1)]]) {
  Out o;
  o.position = frame.view_projection * float4(float3(vertices[id].position), 1.0);
  o.normal = float3(vertices[id].normal);
  o.uv = float2(vertices[id].uv);
  return o;
}
fragment float4 preview_fragment(Out i [[stage_in]], bool front [[front_facing]], constant Frame& frame [[buffer(1)]],
                                 texture2d<float> colour [[texture(0)]], sampler wrap [[sampler(0)]]) {
  float4 c = colour.sample(wrap, i.uv);
  if (c.a < frame.material.x) discard_fragment();
  float3 n = normalize(i.normal);
  if (!front) n = -n;
  float lit = 0.42 + 0.58 * saturate(dot(n, frame.light.xyz));
  return float4(c.rgb * lit, frame.material.y > 0.5 ? c.a : 1.0);
}
)";

constexpr NSUInteger kSamples = 4;  // every Mac's GPU has them
constexpr MTLPixelFormat kColour = MTLPixelFormatRGBA8Unorm;
constexpr MTLPixelFormat kDepth = MTLPixelFormatDepth32Float;

struct Constants {
  float view_projection[16];
  float light[4];
  float material[4];
};

}  // namespace

struct CharacterPreview::Gpu {
  struct Mesh {
    id<MTLBuffer> vertices;
    id<MTLBuffer> indices;
    NSUInteger count = 0;
    uint32_t texture = 0;
    bool blended = false;
    float cutoff = 0.0f;
  };
  std::vector<Mesh> meshes;
  std::map<uint32_t, id<MTLTexture>> textures;
  float lo[3] = {}, hi[3] = {};
};

struct CharacterPreview::Target {
  int width = 0, height = 0;
  id<MTLTexture> colour;
  id<MTLTexture> depth;
  id<MTLTexture> picture;
};

struct CharacterPreview::Pipeline {
  id<MTLRenderPipelineState> opaque;
  id<MTLRenderPipelineState> blended;
  id<MTLDepthStencilState> depth;
  id<MTLSamplerState> sampler;
  id<MTLTexture> white;
  bool failed = false;

  bool Create(id<MTLDevice> device) {
    NSError* error = nil;
    id<MTLLibrary> library = [device newLibraryWithSource:@(kShader) options:nil error:&error];
    if (!library) {
      Log("character preview: the shaders not compiled: %s", error.localizedDescription.UTF8String);
      return false;
    }
    MTLRenderPipelineDescriptor* desc = [MTLRenderPipelineDescriptor new];
    desc.vertexFunction = [library newFunctionWithName:@"preview_vertex"];
    desc.fragmentFunction = [library newFunctionWithName:@"preview_fragment"];
    desc.rasterSampleCount = kSamples;
    desc.colorAttachments[0].pixelFormat = kColour;
    desc.depthAttachmentPixelFormat = kDepth;
    opaque = [device newRenderPipelineStateWithDescriptor:desc error:&error];
    MTLRenderPipelineColorAttachmentDescriptor* blend = desc.colorAttachments[0];
    blend.blendingEnabled = YES;
    blend.sourceRGBBlendFactor = MTLBlendFactorSourceAlpha;
    blend.destinationRGBBlendFactor = MTLBlendFactorOneMinusSourceAlpha;
    blend.sourceAlphaBlendFactor = MTLBlendFactorZero;
    blend.destinationAlphaBlendFactor = MTLBlendFactorOne;
    blended = [device newRenderPipelineStateWithDescriptor:desc error:&error];
    if (!opaque || !blended) {
      Log("character preview: no pipeline: %s", error.localizedDescription.UTF8String);
      return false;
    }
    MTLDepthStencilDescriptor* test = [MTLDepthStencilDescriptor new];
    test.depthCompareFunction = MTLCompareFunctionLessEqual;
    test.depthWriteEnabled = YES;
    depth = [device newDepthStencilStateWithDescriptor:test];
    MTLSamplerDescriptor* wrap = [MTLSamplerDescriptor new];
    wrap.minFilter = wrap.magFilter = MTLSamplerMinMagFilterLinear;
    wrap.mipFilter = MTLSamplerMipFilterLinear;
    wrap.maxAnisotropy = 8;
    wrap.sAddressMode = wrap.tAddressMode = MTLSamplerAddressModeRepeat;
    sampler = [device newSamplerStateWithDescriptor:wrap];
    MTLTextureDescriptor* one = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:kColour width:1 height:1 mipmapped:NO];
    white = [device newTextureWithDescriptor:one];
    const uint32_t pixel = 0xFFFFFFFF;
    [white replaceRegion:MTLRegionMake2D(0, 0, 1, 1) mipmapLevel:0 withBytes:&pixel bytesPerRow:4];
    return depth && sampler && white;
  }
};

CharacterPreview::CharacterPreview() = default;
CharacterPreview::~CharacterPreview() {
  if (loading_.valid()) loading_.wait();
  Release();
}

void CharacterPreview::ReleaseLook() { gpu_.reset(); }

void CharacterPreview::Upload(ID3D11Device* opaque_device, PreviewModel model) {
  if (!model.error.empty()) {
    error_ = model.error;
    Log("character preview: %s not shown: %s", key_.c_str(), error_.c_str());
    return;
  }
  id<MTLDevice> device = (__bridge id<MTLDevice>)(void*)opaque_device;
  auto gpu = std::make_unique<Gpu>();
  std::copy(std::begin(model.lo), std::end(model.lo), gpu->lo);
  std::copy(std::begin(model.hi), std::end(model.hi), gpu->hi);
  for (auto& [key, t] : model.textures) {
    if (t.rgba.empty()) continue;
    MTLTextureDescriptor* desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:kColour
                                                                                    width:NSUInteger(t.width)
                                                                                   height:NSUInteger(t.height)
                                                                                mipmapped:YES];
    id<MTLTexture> texture = [device newTextureWithDescriptor:desc];
    if (!texture) continue;
    [texture replaceRegion:MTLRegionMake2D(0, 0, NSUInteger(t.width), NSUInteger(t.height))
               mipmapLevel:0
                 withBytes:t.rgba.data()
               bytesPerRow:NSUInteger(t.width) * 4];
    gpu->textures[key] = texture;
  }
  size_t triangles = 0;
  for (const PreviewModel::Mesh& m : model.meshes) {
    if (m.indices.empty() || m.vertices.empty()) continue;
    Gpu::Mesh mesh;
    mesh.vertices = [device newBufferWithBytes:m.vertices.data()
                                        length:m.vertices.size() * sizeof(float)
                                       options:MTLResourceStorageModeShared];
    mesh.indices = [device newBufferWithBytes:m.indices.data()
                                       length:m.indices.size() * sizeof(uint32_t)
                                      options:MTLResourceStorageModeShared];
    if (!mesh.vertices || !mesh.indices) continue;
    mesh.count = m.indices.size();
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

ID3D11ShaderResourceView* CharacterPreview::Draw(ID3D11Device* opaque_device, ID3D11DeviceContext* context, int width,
                                                 int height, float yaw, float pitch, const float clear[4]) {
  if (!opaque_device || !context || width <= 0 || height <= 0) return nullptr;
  @autoreleasepool {
    id<MTLDevice> device = (__bridge id<MTLDevice>)(void*)opaque_device;
    id<MTLCommandQueue> queue = (__bridge id<MTLCommandQueue>)(void*)context;
    bool uploaded = false;
    if (loading_.valid() && loading_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
      Upload(opaque_device, loading_.get());
      uploaded = gpu_ != nullptr;
    }
    if (!gpu_) return nullptr;
    if (!pipeline_) {
      pipeline_ = std::make_unique<Pipeline>();
      pipeline_->failed = !pipeline_->Create(device);
    }
    if (pipeline_->failed) return nullptr;
    // The picture's targets, made again at another size.
    if (!target_ || target_->width != width || target_->height != height) {
      auto t = std::make_unique<Target>();
      t->width = width;
      t->height = height;
      MTLTextureDescriptor* desc = [MTLTextureDescriptor texture2DDescriptorWithPixelFormat:kColour
                                                                                      width:NSUInteger(width)
                                                                                     height:NSUInteger(height)
                                                                                  mipmapped:NO];
      desc.storageMode = MTLStorageModePrivate;
      desc.usage = MTLTextureUsageRenderTarget | MTLTextureUsageShaderRead;
      t->picture = [device newTextureWithDescriptor:desc];
      desc.textureType = MTLTextureType2DMultisample;
      desc.sampleCount = kSamples;
      desc.usage = MTLTextureUsageRenderTarget;
      // Only in the GPU's tiles: they go with the pass.
      if ([device supportsFamily:MTLGPUFamilyApple1]) desc.storageMode = MTLStorageModeMemoryless;
      t->colour = [device newTextureWithDescriptor:desc];
      desc.pixelFormat = kDepth;
      t->depth = [device newTextureWithDescriptor:desc];
      if (!t->picture || !t->colour || !t->depth) return nullptr;
      target_ = std::move(t);
    }
    Target& t = *target_;
    id<MTLCommandBuffer> commands = [queue commandBuffer];
    if (uploaded && !gpu_->textures.empty()) {
      id<MTLBlitCommandEncoder> mips = [commands blitCommandEncoder];
      for (auto& [key, texture] : gpu_->textures) {
        if (texture.mipmapLevelCount > 1) [mips generateMipmapsForTexture:texture];
      }
      [mips endEncoding];
    }
    MTLRenderPassDescriptor* pass = [MTLRenderPassDescriptor new];
    pass.colorAttachments[0].texture = t.colour;
    pass.colorAttachments[0].resolveTexture = t.picture;
    pass.colorAttachments[0].loadAction = MTLLoadActionClear;
    pass.colorAttachments[0].storeAction = MTLStoreActionMultisampleResolve;
    pass.colorAttachments[0].clearColor = MTLClearColorMake(clear[0], clear[1], clear[2], clear[3]);
    pass.depthAttachment.texture = t.depth;
    pass.depthAttachment.loadAction = MTLLoadActionClear;
    pass.depthAttachment.storeAction = MTLStoreActionDontCare;
    pass.depthAttachment.clearDepth = 1.0;
    id<MTLRenderCommandEncoder> encoder = [commands renderCommandEncoderWithDescriptor:pass];
    [encoder setDepthStencilState:pipeline_->depth];
    [encoder setCullMode:MTLCullModeNone];
    [encoder setFrontFacingWinding:MTLWindingCounterClockwise];  // the games': the side a normal points to
    [encoder setFragmentSamplerState:pipeline_->sampler atIndex:0];
    const PreviewCamera camera = CameraFor(gpu_->lo, gpu_->hi, width, height, yaw, pitch);
    Constants constants = {};
    std::memcpy(constants.view_projection, camera.view_projection, sizeof(constants.view_projection));
    std::memcpy(constants.light, camera.light, sizeof(constants.light));
    // In the file's order, as the game draws a skin (the converter puts translucent meshes last).
    for (const Gpu::Mesh& m : gpu_->meshes) {
      constants.material[0] = m.cutoff;
      constants.material[1] = m.blended ? 1.0f : 0.0f;
      auto it = gpu_->textures.find(m.texture);
      [encoder setRenderPipelineState:m.blended ? pipeline_->blended : pipeline_->opaque];
      [encoder setVertexBuffer:m.vertices offset:0 atIndex:0];
      [encoder setVertexBytes:&constants length:sizeof(constants) atIndex:1];
      [encoder setFragmentBytes:&constants length:sizeof(constants) atIndex:1];
      [encoder setFragmentTexture:it != gpu_->textures.end() ? it->second : pipeline_->white atIndex:0];
      [encoder drawIndexedPrimitives:MTLPrimitiveTypeTriangle
                          indexCount:m.count
                           indexType:MTLIndexTypeUInt32
                         indexBuffer:m.indices
                   indexBufferOffset:0];
    }
    [encoder endEncoding];
    [commands commit];  // before the launcher's own frame, on the same queue
    return (ID3D11ShaderResourceView*)(__bridge void*)t.picture;
  }
}

void CharacterPreview::Release() {
  gpu_.reset();
  target_.reset();
  pipeline_.reset();
}

}  // namespace launcher
