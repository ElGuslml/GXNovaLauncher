// Textures and buffers with SDL's GPU API, filled from memory: the interface's (gfx.cpp) and the 3D previews'.

#pragma once

#include <SDL3/SDL_gpu.h>

#include <cstdint>
#include <cstring>

namespace launcher::gpu {

// `size` bytes in a transfer buffer handed to `copy`, which records the copy. False when the device could not.
template <typename Copy>
bool Upload(SDL_GPUDevice* device, const void* data, uint32_t size, bool mips, SDL_GPUTexture* texture, Copy&& copy) {
  SDL_GPUTransferBufferCreateInfo room = {};
  room.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
  room.size = size;
  SDL_GPUTransferBuffer* transfer = SDL_CreateGPUTransferBuffer(device, &room);
  if (!transfer) return false;
  bool ok = false;
  if (void* mapped = SDL_MapGPUTransferBuffer(device, transfer, false)) {
    std::memcpy(mapped, data, size);
    SDL_UnmapGPUTransferBuffer(device, transfer);
    if (SDL_GPUCommandBuffer* commands = SDL_AcquireGPUCommandBuffer(device)) {
      SDL_GPUCopyPass* pass = SDL_BeginGPUCopyPass(commands);
      copy(pass, transfer);
      SDL_EndGPUCopyPass(pass);
      if (mips) SDL_GenerateMipmapsForGPUTexture(commands, texture);
      ok = SDL_SubmitGPUCommandBuffer(commands);
    }
  }
  SDL_ReleaseGPUTransferBuffer(device, transfer);
  return ok;
}

// RGBA pixels, or with `depth` over 1 a volume of single bytes; null when it could not be made (SDL_GetError).
inline SDL_GPUTexture* MakeTexture(SDL_GPUDevice* device, const uint8_t* pixels, int width, int height, int depth = 1,
                                   bool mips = false) {
  const bool volume = depth > 1;
  SDL_GPUTextureCreateInfo info = {};
  info.type = volume ? SDL_GPU_TEXTURETYPE_3D : SDL_GPU_TEXTURETYPE_2D;
  info.format = volume ? SDL_GPU_TEXTUREFORMAT_R8_UNORM : SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
  info.usage = SDL_GPU_TEXTUREUSAGE_SAMPLER | (mips ? SDL_GPU_TEXTUREUSAGE_COLOR_TARGET : 0);
  info.width = uint32_t(width);
  info.height = uint32_t(height);
  info.layer_count_or_depth = uint32_t(depth);
  info.num_levels = 1;
  if (mips) {
    for (int side = width > height ? width : height; side > 1; side /= 2) ++info.num_levels;
  }
  SDL_GPUTexture* texture = SDL_CreateGPUTexture(device, &info);
  if (!texture) return nullptr;
  const uint32_t size = uint32_t(width) * uint32_t(height) * uint32_t(depth) * (volume ? 1 : 4);
  const bool ok = Upload(device, pixels, size, info.num_levels > 1, texture,
                         [&](SDL_GPUCopyPass* pass, SDL_GPUTransferBuffer* transfer) {
                           SDL_GPUTextureTransferInfo from = {};
                           from.transfer_buffer = transfer;
                           SDL_GPUTextureRegion to = {};
                           to.texture = texture;
                           to.w = info.width;
                           to.h = info.height;
                           to.d = info.layer_count_or_depth;
                           SDL_UploadToGPUTexture(pass, &from, &to, false);
                         });
  if (ok) return texture;
  SDL_ReleaseGPUTexture(device, texture);
  return nullptr;
}

inline SDL_GPUBuffer* MakeBuffer(SDL_GPUDevice* device, SDL_GPUBufferUsageFlags usage, const void* data, uint32_t size) {
  SDL_GPUBufferCreateInfo info = {};
  info.usage = usage;
  info.size = size;
  SDL_GPUBuffer* buffer = SDL_CreateGPUBuffer(device, &info);
  if (!buffer) return nullptr;
  const bool ok = Upload(device, data, size, false, nullptr, [&](SDL_GPUCopyPass* pass, SDL_GPUTransferBuffer* transfer) {
    const SDL_GPUTransferBufferLocation from = {transfer, 0};
    const SDL_GPUBufferRegion to = {buffer, 0, size};
    SDL_UploadToGPUBuffer(pass, &from, &to, false);
  });
  if (ok) return buffer;
  SDL_ReleaseGPUBuffer(device, buffer);
  return nullptr;
}

// A SPIR-V program whose entry is "main".
template <size_t kWords>
SDL_GPUShader* MakeShader(SDL_GPUDevice* device, const uint32_t (&words)[kWords], SDL_GPUShaderStage stage,
                          uint32_t samplers) {
  SDL_GPUShaderCreateInfo info = {};
  info.code = reinterpret_cast<const Uint8*>(words);
  info.code_size = kWords * sizeof(uint32_t);
  info.entrypoint = "main";
  info.format = SDL_GPU_SHADERFORMAT_SPIRV;
  info.stage = stage;
  info.num_samplers = samplers;
  info.num_uniform_buffers = 1;
  return SDL_CreateGPUShader(device, &info);
}

inline SDL_GPUSampler* MakeSampler(SDL_GPUDevice* device, bool wrapped) {
  SDL_GPUSamplerCreateInfo info = {};
  info.min_filter = info.mag_filter = SDL_GPU_FILTER_LINEAR;
  info.mipmap_mode = SDL_GPU_SAMPLERMIPMAPMODE_LINEAR;
  info.address_mode_u = info.address_mode_v = info.address_mode_w =
      wrapped ? SDL_GPU_SAMPLERADDRESSMODE_REPEAT : SDL_GPU_SAMPLERADDRESSMODE_CLAMP_TO_EDGE;
  info.enable_anisotropy = wrapped;
  info.max_anisotropy = 8.0f;
  info.max_lod = 1000.0f;
  return SDL_CreateGPUSampler(device, &info);
}

// Straight alpha over (or `add`ed to) what is there, whose own alpha stays.
inline SDL_GPUColorTargetBlendState Blend(bool add) {
  SDL_GPUColorTargetBlendState blend = {};
  blend.enable_blend = true;
  blend.src_color_blendfactor = SDL_GPU_BLENDFACTOR_SRC_ALPHA;
  blend.dst_color_blendfactor = add ? SDL_GPU_BLENDFACTOR_ONE : SDL_GPU_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
  blend.color_blend_op = SDL_GPU_BLENDOP_ADD;
  blend.src_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ZERO;
  blend.dst_alpha_blendfactor = SDL_GPU_BLENDFACTOR_ONE;
  blend.alpha_blend_op = SDL_GPU_BLENDOP_ADD;
  return blend;
}

}  // namespace launcher::gpu
