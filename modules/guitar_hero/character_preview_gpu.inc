// The preview's drawing on POSIX systems, with SDL's GPU API (character_preview.cpp includes it in Direct3D's place;
// gfx.h's pointers are SDL's there, posix/gfx.cpp).

struct CharacterPreview::Gpu {
  struct Mesh {
    SDL_GPUBuffer* vertices = nullptr;
    SDL_GPUBuffer* indices = nullptr;
    uint32_t count = 0;
    uint32_t texture = 0;
    bool blended = false;
    float cutoff = 0.0f;
  };
  SDL_GPUDevice* device = nullptr;
  std::vector<Mesh> meshes;
  std::map<uint32_t, SDL_GPUTexture*> textures;
  float lo[3] = {}, hi[3] = {};
  ~Gpu() {
    for (Mesh& m : meshes) {
      SDL_ReleaseGPUBuffer(device, m.vertices);
      SDL_ReleaseGPUBuffer(device, m.indices);
    }
    for (auto& [key, texture] : textures) SDL_ReleaseGPUTexture(device, texture);
  }
};

struct CharacterPreview::Target {
  SDL_GPUDevice* device = nullptr;
  int width = 0, height = 0;
  SDL_GPUTexture* colour = nullptr;  // multisampled
  SDL_GPUTexture* depth = nullptr;
  SDL_GPUTexture* picture = nullptr;
  ~Target() {
    for (SDL_GPUTexture* texture : {colour, depth, picture}) {
      if (texture) SDL_ReleaseGPUTexture(device, texture);
    }
  }
  bool Create() {
    // Every Vulkan device draws four samples a pixel in these formats.
    SDL_GPUTextureCreateInfo info = {};
    info.type = SDL_GPU_TEXTURETYPE_2D;
    info.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    info.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET;
    info.width = uint32_t(width);
    info.height = uint32_t(height);
    info.layer_count_or_depth = info.num_levels = 1;
    info.sample_count = SDL_GPU_SAMPLECOUNT_4;
    colour = SDL_CreateGPUTexture(device, &info);
    info.format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT;
    info.usage = SDL_GPU_TEXTUREUSAGE_DEPTH_STENCIL_TARGET;
    depth = SDL_CreateGPUTexture(device, &info);
    info.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
    info.usage = SDL_GPU_TEXTUREUSAGE_COLOR_TARGET | SDL_GPU_TEXTUREUSAGE_SAMPLER;
    info.sample_count = SDL_GPU_SAMPLECOUNT_1;
    picture = SDL_CreateGPUTexture(device, &info);
    return colour && depth && picture;
  }
};

struct CharacterPreview::Pipeline {
  SDL_GPUDevice* device = nullptr;
  SDL_GPUGraphicsPipeline* pipelines[2] = {};  // opaque, blended
  SDL_GPUSampler* sampler = nullptr;
  SDL_GPUTexture* white = nullptr;
  bool failed = false;
  ~Pipeline() {
    for (SDL_GPUGraphicsPipeline* pipeline : pipelines) SDL_ReleaseGPUGraphicsPipeline(device, pipeline);
    SDL_ReleaseGPUSampler(device, sampler);
    SDL_ReleaseGPUTexture(device, white);
  }
  bool Create() {
    SDL_GPUShader* vertex = gpu::MakeShader(device, shaders::kCharacterVertex, SDL_GPU_SHADERSTAGE_VERTEX, 0);
    SDL_GPUShader* fragment = gpu::MakeShader(device, shaders::kCharacterFragment, SDL_GPU_SHADERSTAGE_FRAGMENT, 1);
    const SDL_GPUVertexBufferDescription buffer = {0, 32, SDL_GPU_VERTEXINPUTRATE_VERTEX, 0};
    const SDL_GPUVertexAttribute attributes[] = {{0, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, 0},
                                                 {1, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT3, 12},
                                                 {2, 0, SDL_GPU_VERTEXELEMENTFORMAT_FLOAT2, 24}};
    for (int blended = 0; vertex && fragment && blended < 2; ++blended) {
      SDL_GPUColorTargetDescription target = {};
      target.format = SDL_GPU_TEXTUREFORMAT_R8G8B8A8_UNORM;
      if (blended) target.blend_state = gpu::Blend(false);
      SDL_GPUGraphicsPipelineCreateInfo info = {};
      info.vertex_shader = vertex;
      info.fragment_shader = fragment;
      info.vertex_input_state = {&buffer, 1, attributes, 3};
      info.primitive_type = SDL_GPU_PRIMITIVETYPE_TRIANGLELIST;
      info.rasterizer_state.cull_mode = SDL_GPU_CULLMODE_NONE;
      // The games' winding: the side a normal points to is counter-clockwise.
      info.rasterizer_state.front_face = SDL_GPU_FRONTFACE_COUNTER_CLOCKWISE;
      info.rasterizer_state.enable_depth_clip = true;
      info.multisample_state.sample_count = SDL_GPU_SAMPLECOUNT_4;
      info.depth_stencil_state.compare_op = SDL_GPU_COMPAREOP_LESS_OR_EQUAL;
      info.depth_stencil_state.enable_depth_test = true;
      info.depth_stencil_state.enable_depth_write = true;
      info.target_info.color_target_descriptions = &target;
      info.target_info.num_color_targets = 1;
      info.target_info.depth_stencil_format = SDL_GPU_TEXTUREFORMAT_D32_FLOAT;
      info.target_info.has_depth_stencil_target = true;
      pipelines[blended] = SDL_CreateGPUGraphicsPipeline(device, &info);
    }
    SDL_ReleaseGPUShader(device, vertex);
    SDL_ReleaseGPUShader(device, fragment);
    sampler = gpu::MakeSampler(device, true);
    const uint8_t white_pixel[4] = {255, 255, 255, 255};
    white = gpu::MakeTexture(device, white_pixel, 1, 1);
    const bool ok = pipelines[0] && pipelines[1] && sampler && white;
    if (!ok) Log("character preview: not made on this graphics card: %s", SDL_GetError());
    return ok;
  }
};

void CharacterPreview::Upload(ID3D11Device* device_in, PreviewModel model) {
  auto* device = reinterpret_cast<SDL_GPUDevice*>(device_in);
  if (!model.error.empty()) {
    error_ = model.error;
    Log("character preview: %s not shown: %s", key_.c_str(), error_.c_str());
    return;
  }
  auto gpu = std::make_unique<Gpu>();
  gpu->device = device;
  std::copy(std::begin(model.lo), std::end(model.lo), gpu->lo);
  std::copy(std::begin(model.hi), std::end(model.hi), gpu->hi);
  for (auto& [key, t] : model.textures) {
    if (t.rgba.empty()) continue;
    if (SDL_GPUTexture* texture = gpu::MakeTexture(device, t.rgba.data(), t.width, t.height, 1, true)) {
      gpu->textures[key] = texture;
    }
  }
  size_t triangles = 0;
  for (const PreviewModel::Mesh& m : model.meshes) {
    if (m.indices.empty()) continue;
    Gpu::Mesh mesh;
    mesh.vertices = gpu::MakeBuffer(device, SDL_GPU_BUFFERUSAGE_VERTEX, m.vertices.data(),
                                    uint32_t(m.vertices.size() * sizeof(float)));
    mesh.indices = gpu::MakeBuffer(device, SDL_GPU_BUFFERUSAGE_INDEX, m.indices.data(),
                                   uint32_t(m.indices.size() * sizeof(uint32_t)));
    if (!mesh.vertices || !mesh.indices) {
      SDL_ReleaseGPUBuffer(device, mesh.vertices);
      SDL_ReleaseGPUBuffer(device, mesh.indices);
      continue;
    }
    mesh.count = uint32_t(m.indices.size());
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

ID3D11ShaderResourceView* CharacterPreview::Draw(ID3D11Device* device_in, ID3D11DeviceContext*, int width, int height,
                                                 float yaw, float pitch, const float clear[4]) {
  auto* device = reinterpret_cast<SDL_GPUDevice*>(device_in);
  if (!device || width <= 0 || height <= 0) return nullptr;
  if (loading_.valid() && loading_.wait_for(std::chrono::seconds(0)) == std::future_status::ready) {
    Upload(device_in, loading_.get());
  }
  if (!gpu_) return nullptr;
  if (!pipeline_) {
    pipeline_ = std::make_unique<Pipeline>();
    pipeline_->device = device;
    pipeline_->failed = !pipeline_->Create();
  }
  if (pipeline_->failed) return nullptr;
  if (!target_ || target_->width != width || target_->height != height) {
    target_ = std::make_unique<Target>();
    target_->device = device;
    target_->width = width;
    target_->height = height;
    if (!target_->Create()) {
      target_.reset();
      return nullptr;
    }
  }
  SDL_GPUCommandBuffer* commands = SDL_AcquireGPUCommandBuffer(device);
  if (!commands) return nullptr;
  SDL_GPUColorTargetInfo colour = {};
  colour.texture = target_->colour;
  colour.clear_color = {clear[0], clear[1], clear[2], clear[3]};
  colour.load_op = SDL_GPU_LOADOP_CLEAR;
  colour.store_op = SDL_GPU_STOREOP_RESOLVE;
  colour.resolve_texture = target_->picture;
  colour.cycle = colour.cycle_resolve_texture = true;
  SDL_GPUDepthStencilTargetInfo depth = {};
  depth.texture = target_->depth;
  depth.clear_depth = 1.0f;
  depth.load_op = SDL_GPU_LOADOP_CLEAR;
  depth.store_op = SDL_GPU_STOREOP_DONT_CARE;
  depth.stencil_load_op = SDL_GPU_LOADOP_DONT_CARE;
  depth.stencil_store_op = SDL_GPU_STOREOP_DONT_CARE;
  depth.cycle = true;
  SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(commands, &colour, 1, &depth);
  Constants constants = ViewOf(gpu_->lo, gpu_->hi, width, height, yaw, pitch);
  // In the file's order, as the game draws a skin (the converter puts translucent meshes last).
  for (const Gpu::Mesh& m : gpu_->meshes) {
    constants.material[0] = m.cutoff;
    constants.material[1] = m.blended ? 1.0f : 0.0f;
    SDL_BindGPUGraphicsPipeline(pass, pipeline_->pipelines[m.blended ? 1 : 0]);
    SDL_PushGPUVertexUniformData(commands, 0, &constants, sizeof(constants));
    SDL_PushGPUFragmentUniformData(commands, 0, &constants, sizeof(constants));
    const auto it = gpu_->textures.find(m.texture);
    const SDL_GPUTextureSamplerBinding texture = {it != gpu_->textures.end() ? it->second : pipeline_->white,
                                                  pipeline_->sampler};
    SDL_BindGPUFragmentSamplers(pass, 0, &texture, 1);
    const SDL_GPUBufferBinding vertices = {m.vertices, 0}, indices = {m.indices, 0};
    SDL_BindGPUVertexBuffers(pass, 0, &vertices, 1);
    SDL_BindGPUIndexBuffer(pass, &indices, SDL_GPU_INDEXELEMENTSIZE_32BIT);
    SDL_DrawGPUIndexedPrimitives(pass, m.count, 1, 0, 0, 0);
  }
  SDL_EndGPURenderPass(pass);
  // Before the frame's own command buffer, which draws the picture.
  return SDL_SubmitGPUCommandBuffer(commands) ? reinterpret_cast<ID3D11ShaderResourceView*>(target_->picture) : nullptr;
}
