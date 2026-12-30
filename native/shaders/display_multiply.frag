#version 450

// Multiply-blend overlay pass used by the animated title screen (cloud shadow,
// vignette and warm overlay gradients). The texture stores a white-matte
// multiply factor; push.colour.a is the animated global strength.
layout(location = 0) in vec2 in_uv;

layout(push_constant) uniform PushConstants {
  mat4 transform;
  vec4 colour;
  vec4 flags;
  vec4 info;
  vec4 glow;
} push;

layout(set = 1, binding = 0) uniform sampler2D diffuse;

layout(location = 0) out vec4 out_colour;

void main() {
  vec3 factor = texture(diffuse, in_uv).rgb;
  vec3 result = mix(vec3(1.0), factor, clamp(push.colour.a, 0.0, 1.0));
  out_colour = vec4(result, 1.0);
}
