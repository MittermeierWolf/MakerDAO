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
layout(location = 11) in vec2 in_uv2;

layout(push_constant) uniform PushConstants {
  mat4 transform;  // view-projection (w carries view depth)
  vec4 colour;     // flat colour / tint
  vec4 flags;      // x: lit, y: textured, z: skinned
  vec4 info;       // reserved
  vec4 glow;       // mml_vTintColor: rgb glow denominator, a = tint alpha
} push;

layout(set = 0, binding = 0) uniform Frame {
  mat4 normals;        // rotation for shading normals (legacy path)
  mat4 world;          // model -> lighting space (z-up area for actors, render space for level)
  vec4 light_pos[4];   // xyz world position, w reach
  vec4 light_colour[4];
  vec4 ambient;
  vec4 sun_direction;
  vec4 sun_colour;
  vec4 lighting_flags;   // x: world_lit, y: light count, z: fog, w: reserved
  vec4 view_position;    // xyz camera in lighting space, w = valid
  vec4 fog_colour;
  vec4 fog_params;       // x: 1-fogCap, y: density squared
  vec4 falloff;          // mml_vFalloffParams
  vec4 material_flags;   // x: lightmap, y: normal map, z: spec mask, w: specular mult
  vec4 post_display;     // x: exposure, y: gamma exponent, z: contrast slope, w: pivot
  vec4 post_white;       // rgb: channel gains, w: saturation
  mat4 shadow_near;      // world -> near partition (u, v, depth, 1)
  mat4 shadow_far;       // world -> far partition (u, v, depth, 1)
  vec4 shadow_plane;     // xyz near-end plane normal (camera forward), w distance
  vec4 shadow_dir;       // xyz light travel direction (render), w: shadows active
  vec4 shadow_params;    // x: nearEnd - farEnd (c19.w)
  vec4 shadow_draw;      // x: receive runtime shadow
} frame;

layout(set = 2, binding = 0) readonly buffer Palette {
  mat4 bones[];
} palette;

layout(location = 0) out vec2 out_uv;
layout(location = 1) out vec3 out_light;
layout(location = 2) out vec3 out_lightmap;
layout(location = 3) out vec2 out_uv2;
layout(location = 4) out vec3 out_world_pos;
layout(location = 5) out vec3 out_world_normal;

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

  // Lighting-space position/normal (world for actors, render world for level
  // geometry which uses an identity frame.world and pre-converted room lights).
  out_world_pos = (frame.world * position).xyz;
  out_world_normal = mat3(frame.world) * normal;

  out_uv = in_uv;
  out_uv2 = in_uv2;
  out_lightmap = in_lightmap;

  if (frame.lighting_flags.x > 0.5) {
    // World lighting is evaluated per pixel in the fragment shader (Static1 /
    // Ch1 point lights, normal map, specular mask). The vertex path stays for
    // the legacy/unlit shader modes and the software parity tests.
    out_light = vec3(1.0);
  } else {
    // Guard the normalise: level meshes carry zero-length normals, and GLSL
    // normalize(vec3(0.0)) is NaN, which turned whole batches black. The CPU
    // reference leaves such normals untouched, so light becomes the ambient term.
    const vec3 transformed_normal = (frame.normals * vec4(normal, 0.0)).xyz;
    const float normal_length = length(transformed_normal);
    const vec3 view_normal =
        normal_length > 1e-5 ? transformed_normal / normal_length : vec3(0.0);
    const vec3 light_rgb = vec3(0.25 + 0.75 * max(0.0, view_normal.z));
    out_light = mix(vec3(1.0), light_rgb, push.flags.x);
  }
}
