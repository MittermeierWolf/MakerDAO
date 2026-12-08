#version 450

layout(location = 0) in vec2 in_uv;
layout(location = 1) in float in_light;

layout(push_constant) uniform PushConstants {
  mat4 transform;
  vec4 colour;
  vec4 flags;
  vec4 info;
} push;

layout(set = 1, binding = 0) uniform sampler2D diffuse;

layout(location = 0) out vec4 out_colour;

void main() {
  vec3 base = push.colour.rgb;
  if (push.flags.y > 0.5) {
    base = texture(diffuse, fract(in_uv)).rgb;
  }
  out_colour = vec4(base * in_light, 1.0);
}
