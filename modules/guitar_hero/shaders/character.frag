#version 450
layout(set = 3, binding = 0, row_major) uniform Frame {
  mat4 view_projection;
  vec4 light;
  vec4 material;
};
layout(set = 2, binding = 0) uniform sampler2D colour;
layout(location = 0) in vec3 normal;
layout(location = 1) in vec2 uv;
layout(location = 0) out vec4 target;
void main() {
  vec4 c = texture(colour, uv);
  if (c.a < material.x) discard;
  vec3 n = normalize(normal);
  if (!gl_FrontFacing) n = -n;
  float lit = 0.42 + 0.58 * clamp(dot(n, light.xyz), 0.0, 1.0);
  target = vec4(c.rgb * lit, material.y > 0.5 ? c.a : 1.0);
}
