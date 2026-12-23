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
  vec4 glow;       // mml_vTintColor: rgb glow denominator, a = tint alpha
} push;

layout(set = 0, binding = 0) uniform Frame {
  mat4 normals;        // rotation for shading normals
  mat4 world;          // model -> world (z-up) for room character lights
  vec4 light_pos[3];   // xyz world position, w reach
  vec4 light_colour[3];
  vec4 ambient;
  vec4 sun_direction;
  vec4 sun_colour;
  vec4 lighting_flags; // x: world_lit, y: light count
} frame;

layout(set = 2, binding = 0) readonly buffer Palette {
  mat4 bones[];
} palette;

layout(location = 0) out vec2 out_uv;
layout(location = 1) out vec3 out_light;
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

  vec3 light_rgb = vec3(1.0);
  if (frame.lighting_flags.x > 0.5) {
    // Room character lights (``_lc.mmh``): three static point lights plus
    // ambient/sun in world space, matching the software backend.
    const vec4 world_position = frame.world * position;
    const vec3 world_normal_raw = mat3(frame.world) * normal;
    const float world_normal_length = length(world_normal_raw);
    const vec3 world_normal = world_normal_length > 1e-5
                                ? world_normal_raw / world_normal_length
                                : vec3(0.0);
    vec3 accum = frame.ambient.rgb;
    if (dot(frame.sun_colour.rgb, frame.sun_colour.rgb) > 1e-8) {
      const vec3 sun_dir = -normalize(frame.sun_direction.xyz);
      accum += frame.sun_colour.rgb * max(0.0, dot(world_normal, sun_dir));
    }
    const int light_count = int(frame.lighting_flags.y + 0.5);
    for (int index = 0; index < 3; ++index) {
      if (index >= light_count) {
        break;
      }
      const vec3 to_light = frame.light_pos[index].xyz - world_position.xyz;
      const float distance = length(to_light);
      const float reach = max(frame.light_pos[index].w, 1e-4);
      if (distance >= reach) {
        continue;
      }
      // Exact DAO shader falloff (ch1.psh / face0.psh):
      // saturate(d/reach) -> fract(0.25*t+0.5) -> angle = 2*pi*f - pi -> cos^2.
      const float ratio = clamp(distance / reach, 0.0, 1.0);
      const float cosine = cos(0.5 * 3.14159265358979323846 * ratio);
      const float attenuation = cosine * cosine;
      const float ndl = max(0.0, dot(world_normal, to_light / max(distance, 1e-5)));
      accum += frame.light_colour[index].rgb * (ndl * attenuation);
    }
    light_rgb = accum;
  } else {
    // Guard the normalise: level meshes carry zero-length normals, and GLSL
    // normalize(vec3(0.0)) is NaN, which turned whole batches black. The CPU
    // reference leaves such normals untouched, so light becomes the ambient term.
    const vec3 transformed_normal = (frame.normals * vec4(normal, 0.0)).xyz;
    const float normal_length = length(transformed_normal);
    const vec3 view_normal =
        normal_length > 1e-5 ? transformed_normal / normal_length : vec3(0.0);
    light_rgb = vec3(0.25 + 0.75 * max(0.0, view_normal.z));
  }
  out_light = mix(vec3(1.0), light_rgb, push.flags.x);
  out_uv = in_uv;
  out_lightmap = in_lightmap;
}
