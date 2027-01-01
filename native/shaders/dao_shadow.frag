#version 450

layout(location = 0) in float in_depth;
layout(location = 1) in vec2 in_uv;

layout(push_constant) uniform PushConstants {
  mat4 transform;
  vec4 colour;
  vec4 flags;
  vec4 info;
  vec4 glow;
} push;

layout(set = 0, binding = 0) uniform sampler2D diffuse;

layout(location = 0) out vec4 out_colour;

void main() {
  if (push.flags.w > 0.5) {
    if (texture(diffuse, in_uv).a <= 0.0) {
      discard;
    }
  }
  // R16G16_UNORM: r = linear light-space depth, g = coverage (clear = 1, a
  // caster writes 0 so the blur pass can smooth partially covered borders).
  out_colour = vec4(in_depth, 0.0, 0.0, 0.0);
}
