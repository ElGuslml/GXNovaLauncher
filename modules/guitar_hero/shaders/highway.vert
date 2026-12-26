#version 450
// highway_render.cpp's HLSL (kShader) for SDL's GPU API. Compiled by build.sh.
layout(set = 1, binding = 0) uniform Draw {
  vec4 c0, c1, c2;
  vec4 target_size;  // xy: 2 / its size
};
layout(location = 0) in vec2 position;
layout(location = 1) in vec2 uv;
layout(location = 2) in vec4 color;
layout(location = 0) out vec2 out_uv;
layout(location = 1) out vec4 out_color;
void main() {
  gl_Position = vec4(position.x * target_size.x - 1.0, 1.0 - position.y * target_size.y, 0.0, 1.0);
  out_uv = uv;
  out_color = color;
}
