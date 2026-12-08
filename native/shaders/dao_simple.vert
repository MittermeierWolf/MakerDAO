#version 450

layout(location = 0) in vec3 in_position;
layout(location = 1) in vec3 in_normal;
layout(location = 2) in vec2 in_uv;

layout(push_constant) uniform PushConstants {
  mat4 transform;  // view-projection (w carries view depth)
  vec4 colour;     // flat colour / tint
  vec4 flags;      // x: lit, y: textured
} push;

layout(set = 0, binding = 0) uniform Frame {
  mat4 normals;    // rotation for shading normals
} frame;

layout(location = 0) out vec2 out_uv;
layout(location = 1) out float out_light;

void main() {
  gl_Position = push.transform * vec4(in_position, 1.0);

  vec3 normal = normalize((frame.normals * vec4(in_normal, 0.0)).xyz);
  out_light = mix(1.0, 0.25 + 0.75 * max(0.0, normal.z), push.flags.x);
  out_uv = in_uv;
}
