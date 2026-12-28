#version 450

layout(location = 0) in vec2 in_uv;
layout(location = 1) in vec3 in_light;
layout(location = 2) in vec3 in_lightmap;
layout(location = 3) in vec2 in_uv2;
layout(location = 4) in vec3 in_world_pos;
layout(location = 5) in vec3 in_world_normal;

layout(push_constant) uniform PushConstants {
  mat4 transform;
  vec4 colour;
  vec4 flags;
  vec4 info;
  vec4 glow;  // mml_vTintColor: rgb glow denominator, a = 1 - tint alpha
} push;

layout(set = 0, binding = 0) uniform Frame {
  mat4 normals;
  mat4 world;
  vec4 light_pos[4];
  vec4 light_colour[4];
  vec4 ambient;
  vec4 sun_direction;
  vec4 sun_colour;
  vec4 lighting_flags;
  vec4 view_position;
  vec4 fog_colour;
  vec4 fog_params;
  vec4 falloff;
  vec4 material_flags;
  vec4 post_display;
  vec4 post_white;
} frame;

layout(set = 1, binding = 0) uniform sampler2D diffuse;
layout(set = 1, binding = 1) uniform sampler2D tint_mask;
layout(set = 1, binding = 2) uniform sampler2D lightmap;
layout(set = 1, binding = 3) uniform sampler2D normal_map;
layout(set = 1, binding = 4) uniform sampler2D specular_mask;

layout(location = 0) out vec4 out_colour;

void main() {
  vec3 base = push.colour.rgb;
  float out_alpha = push.colour.a;
  if (push.flags.y > 0.5) {
    // Sample with the hardware REPEAT address mode; do not wrap with fract()
    // in the shader: fract() is discontinuous at the 0/1 seam, so helper
    // invocations just outside a quad edge wrap across the seam and the
    // derivative explodes to the 1x1 mip, drawing a bright 1-pixel border
    // around additive glow cards (the faint square/cube around lanterns).
    vec4 texel = texture(diffuse, in_uv);
    // Alpha cutout, matching the software reference: only fully transparent
    // texels are dropped, so DXT5 diffuse maps with a zero alpha plane stay
    // visible while hair cards cut out.
    if (push.flags.w > 0.5 && texel.a <= 0.0) {
      discard;
    }
    out_alpha *= texel.a;
    vec3 tint = push.info.xyz;
    if (push.info.w > 1.5) {
      // Skin is painted inside the clothing atlas: the mask says how much of the
      // tint applies per texel, exactly as the software reference blends it.
      float weight = texture(tint_mask, in_uv).a;
      base = texel.rgb * (vec3(1.0) + (tint - vec3(1.0)) * weight);
    } else if (push.info.w > 0.5) {
      // Hair shells carry a mask, not a diffuse: brightness is the strand
      // detail and the tint supplies the hue.
      float luminance = dot(texel.rgb, vec3(0.299, 0.587, 0.114));
      base = tint * luminance;
    } else {
      base = texel.rgb * tint;
    }
  }

  vec3 shaded = base * in_light * in_lightmap;
  if (frame.lighting_flags.x > 0.5) {
    // Original Static1/Ch1 shading model (see DAODecomp shader dump):
    // baked room lightmap (rgb + alpha illumination mask), per-pixel normal
    // map, up to four point lights (three static + one dynamic, DAO's
    // cos^2(0.5*pi*d/reach) falloff), directional sun, ambient, and a
    // Blinn-Phong specular term shaped by mml_tSpecularMask (rgb colour,
    // alpha gloss exponent) and mml_vFalloffParams (grazing angle gain).
    vec3 N = in_world_normal;
    const float n_len = length(N);
    N = n_len > 1e-5 ? N / n_len : vec3(0.0, 1.0, 0.0);

    if (frame.material_flags.y > 0.5) {
      // Derive the tangent basis from screen-space derivatives so the same
      // path works for rigid level geometry and skinned actors without a
      // tangent vertex stream. Fall back to the geometric normal on
      // degenerate UV mappings.
      const vec3 dpdx = dFdx(in_world_pos);
      const vec3 dpdy = dFdy(in_world_pos);
      const vec2 duvdx = dFdx(in_uv);
      const vec2 duvdy = dFdy(in_uv);
      const float det = duvdx.x * duvdy.y - duvdx.y * duvdy.x;
      if (abs(det) > 1e-10) {
        vec3 T = (dpdx * duvdy.y - dpdy * duvdx.y) / det;
        vec3 B = (dpdy * duvdx.x - dpdx * duvdy.x) / det;
        T = T - N * dot(N, T);
        const float t_len = length(T);
        if (t_len > 1e-5) {
          T /= t_len;
        }
        B = B - N * dot(N, B) - T * dot(T, B);
        const float b_len = length(B);
        if (b_len > 1e-5) {
          B /= b_len;
        }
        const vec3 nm = texture(normal_map, in_uv).rgb * 2.0 - 1.0;
        const vec3 perturbed = nm.x * T + nm.y * B + nm.z * N;
        const float p_len = length(perturbed);
        if (p_len > 1e-5) {
          N = perturbed / p_len;
        }
      }
    }

    vec3 V = vec3(0.0, 0.0, 1.0);
    if (frame.view_position.w > 0.5) {
      const vec3 to_eye = frame.view_position.xyz - in_world_pos;
      const float eye_len = length(to_eye);
      if (eye_len > 1e-5) {
        V = to_eye / eye_len;
      }
    }

    float gloss = 1.0;
    vec3 spec_mask = vec3(0.0);
    const bool has_spec = frame.material_flags.z > 0.5;
    if (has_spec) {
      const vec4 mask = texture(specular_mask, in_uv);
      spec_mask = mask.rgb;
      gloss = mask.a * 255.0 + 1.0;
    }

    const int light_count = int(frame.lighting_flags.y + 0.5);
    vec3 accumulated = vec3(0.0);
    vec3 spec_accumulated = vec3(0.0);

    if (dot(frame.sun_colour.rgb, frame.sun_colour.rgb) > 1e-8) {
      const vec3 to_sun = -normalize(frame.sun_direction.xyz);
      const float ndl = max(0.0, dot(N, to_sun));
      accumulated += frame.sun_colour.rgb * ndl;
      if (has_spec) {
        const vec3 H = normalize(to_sun + V);
        spec_accumulated += frame.sun_colour.rgb *
                            pow(max(dot(N, H), 0.0), gloss);
      }
    }

    for (int index = 0; index < 4; ++index) {
      if (index >= light_count) {
        break;
      }
      const vec3 to_light = frame.light_pos[index].xyz - in_world_pos;
      const float distance = length(to_light);
      const float reach = max(frame.light_pos[index].w, 1e-4);
      if (distance >= reach) {
        continue;
      }
      // Exact DAO falloff (static1.psh / ch1.psh):
      // saturate(d/reach) -> fract(0.25*t+0.5) -> angle = 2*pi*f - pi -> cos^2.
      const float ratio = clamp(distance / reach, 0.0, 1.0);
      const float cosine = cos(0.5 * 3.14159265358979323846 * ratio);
      const float attenuation = cosine * cosine;
      const vec3 L = to_light / max(distance, 1e-5);
      const float ndl = max(0.0, dot(N, L));
      accumulated += frame.light_colour[index].rgb * (ndl * attenuation);
      if (has_spec) {
        const vec3 H = normalize(L + V);
        spec_accumulated += frame.light_colour[index].rgb *
                            (pow(max(dot(N, H), 0.0), gloss) * attenuation);
      }
    }

    const bool has_lightmap = frame.material_flags.x > 0.5;
    vec3 diffuse_light = accumulated + frame.ambient.rgb;
    float lightmap_alpha = 1.0;
    if (has_lightmap) {
      // Static1: baked RGB plus the real-time static-light sum masked by the
      // lightmap alpha (0.5-1 attenuation when unshadowed; the engine's shadow
      // partition term is folded to 1 here because we have no PSSM maps).
      const vec4 lm = texture(lightmap, in_uv2);
      lightmap_alpha = lm.a;
      diffuse_light = lm.rgb + lm.a * accumulated + frame.ambient.rgb;
    }

    vec3 specular = vec3(0.0);
    if (has_spec) {
      const float ndotv = clamp(dot(N, V), 0.0, 1.0);
      const float fresnel = 1.0 - ndotv;
      const float falloff_z = max(frame.falloff.z, 1e-4);
      const float t = clamp((fresnel - (1.0 - falloff_z)) / falloff_z, 0.0, 1.0);
      const float falloff_factor = t * t * (3.0 - 2.0 * t) * frame.falloff.w;
      const float lightmap_gain = has_lightmap ? max(lightmap_alpha, 0.2) : 1.0;
      // Static1 scales accumulated light specular by 3.0 before applying the
      // specular mask and the grazing-angle falloff.
      specular = spec_mask * spec_accumulated * lightmap_gain * 3.0 *
                 falloff_factor * frame.material_flags.w;
    }

    shaded = base * diffuse_light + specular;
    // Legacy fallback (post chain off): the old inline display transform.
    // With the HDR post chain active the composite pass applies exposure,
    // tonemap and the Video Gamma slider instead.
    if (frame.lighting_flags.w < 0.5) {
      shaded = pow(max(shaded, vec3(0.0)), vec3(1.0 / 1.35));
      shaded *= vec3(0.95, 1.0, 1.12);
      shaded = clamp((shaded - vec3(0.5)) * 1.06 + vec3(0.5), vec3(0.0), vec3(1.0));
    }
  }

  // Character material mml_vTintColor (ch1.psh c29 / face0.psh c48):
  // (1 - tint.a) * saturate(colour / (1 - tint.rgb)).
  const vec3 tint_denominator = max(vec3(1.0) - clamp(push.glow.rgb, vec3(0.0), vec3(0.98)),
                                    vec3(1.0e-5));
  shaded = clamp(shaded / tint_denominator, vec3(0.0), vec3(1.0)) *
           clamp(1.0 - push.glow.a, 0.0, 1.0);

  if (frame.lighting_flags.z > 0.5 && frame.view_position.w > 0.5) {
    const vec3 to_eye = frame.view_position.xyz - in_world_pos;
    const float distance = length(to_eye);
    const float factor = max(exp2(-(distance * distance) * frame.fog_params.y),
                             frame.fog_params.x);
    shaded = frame.fog_colour.rgb + factor * (shaded - frame.fog_colour.rgb);
  }

  // Unlit/legacy draws (fire cards, flat props, overlays drawn in-scene) are
  // authored in display space. When the HDR post chain is active, encode them
  // with the exact inverse of the composite display curve so the composite
  // reproduces their authored colour (and they still feed the bloom mask).
  if (frame.lighting_flags.x < 0.5 && frame.lighting_flags.w > 0.5) {
    vec3 c = shaded;
    c = c / max(frame.post_white.rgb, vec3(1.0e-4));
    c = (c - vec3(frame.post_display.w)) / max(frame.post_display.z, 1.0e-4) +
        vec3(frame.post_display.w);
    c = pow(max(c, vec3(0.0)), vec3(1.0 / max(frame.post_display.y, 1.0e-4)));
    c = c / max(frame.post_display.x, 1.0e-4);
    shaded = clamp(c, vec3(0.0), vec3(1.0));
    out_alpha = clamp(out_alpha, 0.0, 1.0);
  }

  // Locally additive particle cards (vfx0_addv.psh): the fragment's alpha is
  // clamped to the brightest colour channel and the additive blend state is
  // SRC_ALPHA/ONE, so near-black card texels (sun beams, dust, the white-RGB
  // dot_blur disc) fade out instead of painting their quad as a white square.
  if (frame.fog_params.w > 0.5) {
    out_alpha = min(out_alpha, max(max(shaded.r, shaded.g), shaded.b));
  }

  out_colour = vec4(shaded, out_alpha);
}
