// The highway's drawing on POSIX systems, with SDL's GPU API (highway_render.cpp includes it in Direct3D's place;
// gfx.h's pointers are SDL's there, posix/gfx.cpp).

struct Renderer::Gpu {
  bool failed = false;
  SDL_GPUDevice* device = nullptr;
  SDL_GPUGraphicsPipeline* pipelines[6][3] = {};  // by Shade; blended, added, replaced (the sprite's only)
  SDL_GPUSampler* samplers[2] = {};               // clamped, wrapped
  std::vector<SDL_GPUTexture*> textures;
  SDL_GPUTexture* noise = nullptr;
  SDL_GPUTexture* blank = nullptr;  // clear, for a pass without a texture
  SDL_GPUBuffer* vertices = nullptr;
  SDL_GPUTransferBuffer* transfer = nullptr;
  uint32_t room = 0;  // vertices the buffers have room for
  int width = 0, height = 0;
  SDL_GPUTexture* picture = nullptr;

  ~Gpu() {
    for (auto& shade : pipelines) {
      for (SDL_GPUGraphicsPipeline* pipeline : shade) SDL_ReleaseGPUGraphicsPipeline(device, pipeline);
    }
    for (SDL_GPUSampler* sampler : samplers) SDL_ReleaseGPUSampler(device, sampler);
    for (SDL_GPUTexture* texture : textures) SDL_ReleaseGPUTexture(device, texture);
    for (SDL_GPUTexture* texture : {noise, blank, picture}) SDL_ReleaseGPUTexture(device, texture);
    SDL_ReleaseGPUBuffer(device, vertices);
    SDL_ReleaseGPUTransferBuffer(device, transfer);
  }

  bool Create() {
    SDL_GPUShader* vertex = gpu::MakeShader(device, shaders::kHighwayVertex, SDL_GPU_SHADERSTAGE_VERTEX, 0);
    constexpr SDL_GPUShaderStage kStage = SDL_GPU_SHADERSTAGE_FRAGMENT;
    SDL_GPUShader* const fragments[6] = {gpu::MakeShader(device, shaders::kHighwayFragment0, kStage, 4),
                                         gpu::MakeShader(device, shaders::kHighwayFragment1, kStage, 4),
                                         gpu::MakeShader(device, shaders::kHighwayFragment2, kStage, 4),
                                         gpu::MakeShader(device, shaders::kHighwayFragment3, kStage, 4),
                                         gpu::MakeShader(device, shaders::kHighwayFragment4, kStage, 4),
                                         gpu::MakeShader(device, shaders::kHighwayFragment5, kStage, 4)};
    const SDL_GPUVertexBufferDescription buffer = {0, uint32_t(sizeof(Vertex)), SDL_GPU_VERTEXINPUTRATE_VERTEX, 0};
    const SDL_GPUVertexAttribute attributes[] = {{0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, 0},
                                                 {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, 8},
                                                 {2, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT4, 16}};
    bool ok = vertex != nullptr;
    for (size_t shade = 0; ok && shade < 6; ++shade) {
      for (int blend = 0; ok && blend < (shade ? 2 : 3); ++blend) {
        SDL_GPUColorTargetDescription target = {};
        target.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
        if (blend < 2) target.blend_state = gpu::Blend(blend == 1);
        target.blend_state.enable_color_write_mask = true;  // the picture stays opaque
        target.blend_state.color_write_mask =
            SDL_GPU_COLORCOMPONENT_R | SDL_GPU_COLORCOMPONENT_G | SDL_GPU_COLORCOMPONENT_B;
        SDL_GPUGraphicsPipelineCreateInfo info = {};
        info.vertex_shader = vertex;
        info.fragment_shader = fragments[shade];
        info.vertex_input_state = {&buffer, 1, attributes, 3};
        info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
        info.target_info.color_target_descriptions = &target;
        info.target_info.num_color_targets = 1;
        pipelines[shade][blend] = fragments[shade] ? SDL_CreateGPUGraphicsPipeline(device, &info) : nullptr;
        ok = pipelines[shade][blend] != nullptr;
      }
    }
    SDL_ReleaseGPUShader(device, vertex);
    for (SDL_GPUShader* fragment : fragments) SDL_ReleaseGPUShader(device, fragment);
    for (int i = 0; i < 2; ++i) samplers[i] = gpu::MakeSampler(device, i == 1);
    const uint8_t clear[4] = {0, 0, 0, 0};
    blank = gpu::MakeTexture(device, clear, 1, 1);
    return ok && samplers[0] && samplers[1] && blank;
  }

  bool Size(int w, int h) {
    if (picture && width == w && height == h) return true;
    SDL_ReleaseGPUTexture(device, picture);
    width = w;
    height = h;
    SDL_GPUTextureCreateInfo info = {};
    info.type = SDL_GPU_TEXTURETYPE_2D;
    info.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    info.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
    info.width = uint32_t(w);
    info.height = uint32_t(h);
    info.layer_count_or_depth = info.num_levels = 1;
    picture = SDL_CreateGPUTexture(device, &info);
    return picture != nullptr;
  }

  bool Room(uint32_t count) {
    if (count <= room) return true;
    SDL_ReleaseGPUBuffer(device, vertices);
    SDL_ReleaseGPUTransferBuffer(device, transfer);
    room = count + count / 2;
    SDL_GPUBufferCreateInfo buffer = {};
    buffer.usage = SDL_GPU_BUFFERUSAGE_VERTEX;
    buffer.size = room * uint32_t(sizeof(Vertex));
    vertices = SDL_CreateGPUBuffer(device, &buffer);
    SDL_GPUTransferBufferCreateInfo upload = {};
    upload.usage = SDL_GPU_TRANSFERBUFFERUSAGE_UPLOAD;
    upload.size = buffer.size;
    transfer = SDL_CreateGPUTransferBuffer(device, &upload);
    if (vertices && transfer) return true;
    room = 0;
    return false;
  }
};
