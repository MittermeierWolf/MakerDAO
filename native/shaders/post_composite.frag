#version 450

// Final composite: HDR scene + blurred bloom, then the display transform
// (exposure, Video Gamma exponent, contrast curve, warm white balance) that
// replaces the old inline grade. Parameters are calibrated against the retail
// still and can be overridden with DAO_POST_* env switches.
layout(location = 0) in vec2 in_uv;
layout(set = 0, binding = 0) uniform sampler2D scene_tex;
layout(set = 0, binding = 1) uniform sampler2D bloom_tex;
layout(push_constant) uniform PostParams {
  vec4 display_a;  // x: exposure, y: gamma exponent, z: contrast slope, w: pivot
  vec4 bloom;      // x: glow intensity (da_bloom GlowIntensity 0.25)
  vec4 white;      // rgb: channel gains, w: saturation
} pc;

layout(location = 0) out vec4 out_colour;

void main() {
  vec3 c = max(texture(scene_tex, in_uv).rgb, vec3(0.0));
  const vec3 bloom = texture(bloom_tex, in_uv).rgb;
  c = c * pc.display_a.x + bloom * pc.bloom.x;
  c = pow(max(c, vec3(0.0)), vec3(pc.display_a.y));
  c = (c - vec3(pc.display_a.w)) * pc.display_a.z + vec3(pc.display_a.w);
  c = max(c, vec3(0.0)) * pc.white.rgb;
  const float luma = dot(c, vec3(0.2125, 0.7154, 0.0721));
  c = mix(vec3(luma), c, pc.white.w);
  out_colour = vec4(clamp(c, vec3(0.0), vec3(1.0)), 1.0);
}
