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
  vec4 bloom;      // x: glow intensity (da_bloom GlowIntensity 0.25),
                   // y: menu backdrop blur radius (render pixels, 0 = off)
  vec4 white;      // rgb: channel gains, w: saturation
} pc;

layout(location = 0) out vec4 out_colour;

const vec2 kBlurOffsets[16] = vec2[16](
    vec2(1.0, 0.0), vec2(-1.0, 0.0), vec2(0.0, 1.0), vec2(0.0, -1.0),
    vec2(0.7071, 0.7071), vec2(-0.7071, 0.7071), vec2(0.7071, -0.7071),
    vec2(-0.7071, -0.7071), vec2(2.0, 1.0), vec2(-2.0, 1.0), vec2(2.0, -1.0),
    vec2(-2.0, -1.0), vec2(1.0, 2.0), vec2(-1.0, 2.0), vec2(1.0, -2.0),
    vec2(-1.0, -2.0));

void main() {
  vec3 c;
  if (pc.bloom.y > 0.5) {
    // Inventory/menu backdrop: blur the HDR scene behind the sharp overlay
    // pass. 3-ring 25-tap Gaussian whose radius scales with the render size.
    const vec2 step_uv = pc.bloom.y / vec2(textureSize(scene_tex, 0));
    c = max(texture(scene_tex, in_uv).rgb, vec3(0.0)) * 0.20;
    for (int index = 0; index < 8; ++index) {
      c += max(texture(scene_tex, in_uv + kBlurOffsets[index] * step_uv).rgb, vec3(0.0)) * 0.06;
    }
    for (int index = 8; index < 16; ++index) {
      c += max(texture(scene_tex, in_uv + kBlurOffsets[index] * step_uv).rgb, vec3(0.0)) * 0.03;
    }
    c /= 0.92;
  } else {
    c = max(texture(scene_tex, in_uv).rgb, vec3(0.0));
  }
  const vec3 bloom = texture(bloom_tex, in_uv).rgb;
  c = c * pc.display_a.x + bloom * pc.bloom.x;
  c = pow(max(c, vec3(0.0)), vec3(pc.display_a.y));
  c = (c - vec3(pc.display_a.w)) * pc.display_a.z + vec3(pc.display_a.w);
  c = max(c, vec3(0.0)) * pc.white.rgb;
  const float luma = dot(c, vec3(0.2125, 0.7154, 0.0721));
  c = mix(vec3(luma), c, pc.white.w);
  out_colour = vec4(clamp(c, vec3(0.0), vec3(1.0)), 1.0);
}
