#version 450

// Separable Gaussian blur pass (da_bloom.ffx GaussianBlur: 5-tap, sigma 1,
// fBlurWidth 2). Direction and width come from the push constants.
layout(location = 0) in vec2 in_uv;
layout(set = 0, binding = 0) uniform sampler2D source_tex;
layout(push_constant) uniform PostParams {
  vec4 blur_params;  // xy: direction, z: blur width, w unused
  vec4 unused;
} pc;

layout(location = 0) out vec4 out_colour;

void main() {
  const vec2 texel = 1.0 / vec2(textureSize(source_tex, 0));
  const vec2 step_uv = pc.blur_params.xy * texel * pc.blur_params.z;
  vec3 c = texture(source_tex, in_uv).rgb * 0.38774;
  c += (texture(source_tex, in_uv + step_uv).rgb +
        texture(source_tex, in_uv - step_uv).rgb) * 0.24477;
  c += (texture(source_tex, in_uv + step_uv * 2.0).rgb +
        texture(source_tex, in_uv - step_uv * 2.0).rgb) * 0.06136;
  out_colour = vec4(c, 1.0);
}
