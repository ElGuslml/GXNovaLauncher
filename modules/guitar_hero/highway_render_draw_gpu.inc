// Renderer's calls that draw, on POSIX systems (highway_render_gpu.inc).

bool Renderer::Prepare(ID3D11Device* device, ID3D11DeviceContext*) {
  if (gpu_) return !gpu_->failed;
  gpu_ = std::make_unique<Gpu>();
  gpu_->device = reinterpret_cast<SDL_GPUDevice*>(device);
  bool ok = gpu_->Create();
  for (size_t i = 0; ok && i < std::size(kTextureNames); ++i) {
    const Image& image = images_[i];
    // Smaller copies where the game's file has them: the others are seen with their grain, as in the game.
    gpu_->textures.push_back(gpu::MakeTexture(gpu_->device, image.rgba.data(), image.width, image.height, 1, image.mips));
    ok = gpu_->textures.back() != nullptr;
  }
  if (ok) {
    const Image& n = images_.back();
    gpu_->noise = gpu::MakeTexture(gpu_->device, n.rgba.data(), n.width, n.height, n.depth);
    ok = gpu_->noise != nullptr;
  }
  gpu_->failed = !ok;
  if (!ok) Log("highway preview: not made on this graphics card: %s", SDL_GetError());
  return ok;
}

ID3D11ShaderResourceView* Renderer::DrawScene(ID3D11Device* device, ID3D11DeviceContext* context, int width, int height,
                                              const Scene& scene, ID3D11ShaderResourceView* picture,
                                              const std::array<float, 3>& back, ID3D11ShaderResourceView* under) {
  if (!device || !Ready() || scene.vertices.empty() || !Prepare(device, context)) return nullptr;
  Gpu& g = *gpu_;
  const uint32_t scene_count = uint32_t(scene.vertices.size()), count = scene_count + 6;  // six more for `under`
  if (!g.Size(width, height) || !g.Room(count)) return nullptr;
  auto* mapped = static_cast<Vertex*>(SDL_MapGPUTransferBuffer(g.device, g.transfer, true));
  if (!mapped) return nullptr;
  std::copy(scene.vertices.begin(), scene.vertices.end(), mapped);
  const float w = float(width), h = float(height);
  const Vertex whole[6] = {{0, 0, 0, 0, 1, 1, 1, 1}, {0, h, 0, 1, 1, 1, 1, 1}, {w, h, 1, 1, 1, 1, 1, 1},
                           {0, 0, 0, 0, 1, 1, 1, 1}, {w, h, 1, 1, 1, 1, 1, 1}, {w, 0, 1, 0, 1, 1, 1, 1}};
  std::copy(std::begin(whole), std::end(whole), mapped + scene_count);
  SDL_UnmapGPUTransferBuffer(g.device, g.transfer);
  SDL_GPUCommandBuffer* commands = SDL_AcquireGPUCommandBuffer(g.device);
  if (!commands) return nullptr;
  SDL_GPUCopyPass* copy = SDL_BeginGPUCopyPass(commands);
  const SDL_GPUTransferBufferLocation from = {g.transfer, 0};
  const SDL_GPUBufferRegion to = {g.vertices, 0, count * uint32_t(sizeof(Vertex))};
  SDL_UploadToGPUBuffer(copy, &from, &to, true);
  SDL_EndGPUCopyPass(copy);

  SDL_GPUColorTargetInfo target = {};
  target.texture = g.picture;
  target.clear_color = {back[0], back[1], back[2], 1.0f};
  target.load_op = SDL_GPU_LOADOP_CLEAR;
  target.store_op = SDL_GPU_STOREOP_STORE;
  target.cycle = true;
  SDL_GPURenderPass* pass = SDL_BeginGPURenderPass(commands, &target, 1, nullptr);
  const SDL_GPUBufferBinding vertices = {g.vertices, 0};
  SDL_BindGPUVertexBuffers(pass, 0, &vertices, 1);
  struct Constants {
    std::array<std::array<float, 4>, 3> color;
    float target[4];
  } constants = {};
  constants.target[0] = 2.0f / w;
  constants.target[1] = 2.0f / h;
  const auto draw = [&](Shade shade, int blend, const std::array<std::array<float, 4>, 3>& color,
                        const std::array<SDL_GPUTexture*, 3>& textures, uint32_t first, uint32_t vertex_count) {
    constants.color = color;
    SDL_BindGPUGraphicsPipeline(pass, g.pipelines[size_t(shade)][blend]);
    SDL_PushGPUVertexUniformData(commands, 0, &constants, sizeof(constants));
    SDL_PushGPUFragmentUniformData(commands, 0, &constants, sizeof(constants));
    const SDL_GPUTextureSamplerBinding bindings[4] = {
        {textures[0], g.samplers[shade == Shade::kSurface ? 1 : 0]},
        {textures[1], g.samplers[0]},
        {textures[2], g.samplers[0]},
        {g.noise, g.samplers[1]}};
    SDL_BindGPUFragmentSamplers(pass, 0, bindings, 4);
    SDL_DrawGPUPrimitives(pass, vertex_count, 1, first, 0);
  };
  if (under) {
    draw(Shade::kSprite, 2, {{{1, 1, 1, 1}, {1, 1, 1, 1}, {1, 1, 1, 1}}},
         {reinterpret_cast<SDL_GPUTexture*>(under), g.blank, g.blank}, scene_count, 6);
  }
  for (const Batch& b : scene.batches) {
    std::array<SDL_GPUTexture*, 3> textures = {g.blank, g.blank, g.blank};
    for (size_t i = 0; i < 3; ++i) {
      if (b.texture[i] >= 0) textures[i] = g.textures[size_t(b.texture[i])];
    }
    if (b.shade == Shade::kSurface && picture) textures[0] = reinterpret_cast<SDL_GPUTexture*>(picture);
    draw(b.shade, b.add ? 1 : 0, b.color, textures, b.first, b.count);
  }
  SDL_EndGPURenderPass(pass);
  // Before the frame's own command buffer, which draws the picture.
  return SDL_SubmitGPUCommandBuffer(commands) ? reinterpret_cast<ID3D11ShaderResourceView*>(g.picture) : nullptr;
}
