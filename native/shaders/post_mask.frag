#version 450

// Bloom mask/downsample pass (da_bloom.ffx: 2x downsample, desaturate,
// brightness/contrast mask). Samples the resolved HDR scene with a 2x2 box.
layout(location = 0) in vec2 in_uv;
layout(set = 0, binding = 0) uniform sampler2D scene_tex;
layout(push_constant) uniform PostParams {
  vec4 mask_params;  // x: brightness threshold, y: contrast slope, z/w unused
  vec4 unused;
} pc;

layout(location = 0) out vec4 out_colour;

void main() {
  const vec2 texel = 1.0 / vec2(textureSize(scene_tex, 0));
  vec3 c = 0.25 * (texture(scene_tex, in_uv + texel * vec2(-0.5, -0.5)).rgb +
                   texture(scene_tex, in_uv + texel * vec2(0.5, -0.5)).rgb +
                   texture(scene_tex, in_uv + texel * vec2(-0.5, 0.5)).rgb +
                   texture(scene_tex, in_uv + texel * vec2(0.5, 0.5)).rgb);
  // illuminationmask.psh luminance weights (0.2125, 0.7154, 0.0721).
  const float luma = dot(c, vec3(0.2125, 0.7154, 0.0721));
  const float mask = clamp((luma - pc.mask_params.x) * pc.mask_params.y, 0.0, 1.0);
  out_colour = vec4(max(c, vec3(0.0)) * mask, 1.0);
}
