#version 450

layout(location = 0) in vec3 in_position;
layout(location = 1) in vec3 in_normal;
layout(location = 2) in vec2 in_uv;
layout(location = 3) in uvec4 in_bones;
layout(location = 4) in vec4 in_weights;
layout(location = 5) in vec4 in_model0;  // per-instance model matrix
layout(location = 6) in vec4 in_model1;
layout(location = 7) in vec4 in_model2;
layout(location = 8) in vec4 in_model3;
layout(location = 9) in uint in_palette_base;
layout(location = 10) in vec3 in_lightmap;

layout(push_constant) uniform PushConstants {
  mat4 transform;  // view-projection (w carries view depth)
  vec4 colour;     // flat colour / tint
  vec4 flags;      // x: lit, y: textured, z: skinned
  vec4 info;       // reserved
} push;

layout(set = 0, binding = 0) uniform Frame {
  mat4 normals;    // rotation for shading normals
} frame;

layout(set = 2, binding = 0) readonly buffer Palette {
  mat4 bones[];
} palette;

layout(location = 0) out vec2 out_uv;
layout(location = 1) out float out_light;
layout(location = 2) out vec3 out_lightmap;

void main() {
  vec4 position = vec4(in_position, 1.0);
  vec3 normal = in_normal;
  if (push.flags.z > 0.5) {
    vec4 blended = vec4(0.0);
    vec3 blended_normal = vec3(0.0);
    // No renormalisation: the CPU reference accumulates weighted positions.
    for (int influence = 0; influence < 4; ++influence) {
      const float weight = in_weights[influence];
      if (weight > 0.0) {
        const mat4 bone = palette.bones[in_palette_base + in_bones[influence]];
        blended += weight * (bone * vec4(in_position, 1.0));
        blended_normal += weight * mat3(bone) * in_normal;
      }
    }
    position = blended;
    normal = blended_normal;
  }

  const mat4 model = mat4(in_model0, in_model1, in_model2, in_model3);
  gl_Position = push.transform * (model * position);

  // Guard the normalise: level meshes carry zero-length normals, and GLSL
  // normalize(vec3(0.0)) is NaN, which turned whole batches black. The CPU
  // reference leaves such normals untouched, so light becomes the ambient term.
  const vec3 transformed_normal = (frame.normals * vec4(normal, 0.0)).xyz;
  const float normal_length = length(transformed_normal);
  const vec3 view_normal = normal_length > 1e-5 ? transformed_normal / normal_length : vec3(0.0);
  out_light = mix(1.0, 0.25 + 0.75 * max(0.0, view_normal.z), push.flags.x);
  out_uv = in_uv;
  out_lightmap = in_lightmap;
}
