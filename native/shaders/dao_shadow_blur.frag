#version 450

// Retail shadow-map Gaussian filter (TwoPassBlurShadows): 7 samples at offsets
// 0, +-2, +-3, +-4 * (factor / windowWidth) along one axis, coverage squared
// and normalised by 1/7; the depth channel is passed through unchanged.

layout(location = 0) in vec2 in_uv;

layout(push_constant) uniform ShadowBlurPush {
  vec4 dir_step;  // xy: axis step in UV (blurWidth / mapSize on one axis)
  vec4 b;
  vec4 c;
} push;

layout(set = 0, binding = 0) uniform sampler2D source;

layout(location = 0) out vec4 out_colour;

void main() {
  const vec4 center = texture(source, in_uv);
  float coverage = center.g;
  for (int index = 2; index <= 4; ++index) {
    const vec2 offset = push.dir_step.xy * float(index);
    coverage += texture(source, in_uv + offset).g;
    coverage += texture(source, in_uv - offset).g;
  }
  const float blurred = clamp((coverage * coverage) * (1.0 / 7.0), 0.0, 1.0);
  out_colour = vec4(center.r, blurred, 0.0, 0.0);
}
