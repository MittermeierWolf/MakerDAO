#version 450

// Shadow-map caster pass (retail: shadowvertexshader / shadowpixelshader).
// Push transform is light_view_projection * world for this draw; the skinning
// palette comes from descriptor set 1 (palette_layout_).
layout(location = 0) in vec3 in_position;
layout(location = 2) in vec2 in_uv;
layout(location = 3) in uvec4 in_bones;
layout(location = 4) in vec4 in_weights;
layout(location = 9) in uint in_palette_base;

layout(push_constant) uniform PushConstants {
  mat4 transform;
  vec4 colour;
  vec4 flags;  // x: lit, y: textured, z: skinned, w: alpha test
  vec4 info;
  vec4 glow;
} push;

layout(set = 1, binding = 0) readonly buffer Palette {
  mat4 bones[];
} palette;

layout(location = 0) out float out_depth;
layout(location = 1) out vec2 out_uv;

void main() {
  vec4 position = vec4(in_position, 1.0);
  if (push.flags.z > 0.5) {
    vec4 blended = vec4(0.0);
    for (int influence = 0; influence < 4; ++influence) {
      const float weight = in_weights[influence];
      if (weight > 0.0) {
        const mat4 bone = palette.bones[in_palette_base + in_bones[influence]];
        blended += weight * (bone * vec4(in_position, 1.0));
      }
    }
    position = blended;
  }
  gl_Position = push.transform * position;
  out_depth = gl_Position.z;
  out_uv = in_uv;
}
