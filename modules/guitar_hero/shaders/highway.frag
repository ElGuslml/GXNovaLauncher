#version 450
// SHADE: highway_render.h's Shade, one program each (build.sh). A texture is bound with the sampler its shade asks for:
// the surface's and the noise wrapped, the others clamped.
layout(set = 3, binding = 0) uniform Draw {
  vec4 c0, c1, c2;
  vec4 target_size;
};
layout(set = 2, binding = 0) uniform sampler2D t0;
layout(set = 2, binding = 1) uniform sampler2D t1;
layout(set = 2, binding = 2) uniform sampler2D t2;
layout(set = 2, binding = 3) uniform sampler3D noise;
layout(location = 0) in vec2 uv;
layout(location = 1) in vec4 color;
layout(location = 0) out vec4 target;

vec4 over(vec4 a, vec4 b, vec4 c) {
  return vec4(mix(mix(a.rgb, b.rgb, b.a), c.rgb, c.a), a.a + b.a + c.a) * color;
}

void main() {
#if SHADE == 0  // sprite
  target = texture(t0, uv) * c0 * color;
#elif SHADE == 1  // three_pass
  target = over(texture(t0, uv) * c0, texture(t1, uv) * c1, texture(t2, uv) * c2);
#elif SHADE == 2  // star: two sheets and a cap of one picture
  target = over(texture(t0, uv) * c0, texture(t1, uv) * c1, texture(t2, (uv - c2.xy) * c2.zw));
#elif SHADE == 3  // surface: its texture's alpha is not used
  target = vec4(texture(t0, uv).rgb * color.rgb, color.a);
#elif SHADE == 4  // glow: a held sustain's, across it from its middle (0) to its edges (1)
  float a = clamp((1.0 - abs(uv.x)) * 1.3333, 0.0, 1.0);
  target = vec4(color.rgb, a * a * color.a);
#else  // fire: c1 the noise's speed; c2 how far it bends the picture, how much it lights it, and the time
  float n = 2.0 * texture(noise, fract(c2.w * c1.xyz) + vec3(uv.x, uv.y * 0.6, 0.0)).x;
  vec4 r = texture(t0, uv + (n - 1.0) * c2.xy) * c0 * color;
  target = r * vec4(1.0 + (n - 2.0) * c2.zzz, clamp(n, 0.0, 1.0));
#endif
}
