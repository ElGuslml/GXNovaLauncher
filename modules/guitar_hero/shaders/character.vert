#version 450
// character_preview.cpp's HLSL (kShader) for SDL's GPU API. Compiled by build.sh.
layout(set = 1, binding = 0, row_major) uniform Frame {
  mat4 view_projection;
  vec4 light;     // xyz: towards the light
  vec4 material;  // x: cutoff, y: blended
};
layout(location = 0) in vec3 position;
layout(location = 1) in vec3 normal;
layout(location = 2) in vec2 uv;
layout(location = 0) out vec3 out_normal;
layout(location = 1) out vec2 out_uv;
void main() {
  gl_Position = vec4(position, 1.0) * view_projection;
  out_normal = normal;
  out_uv = uv;
}
