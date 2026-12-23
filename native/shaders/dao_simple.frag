#version 450

layout(location = 0) in vec2 in_uv;
layout(location = 1) in vec3 in_light;
layout(location = 2) in vec3 in_lightmap;

layout(push_constant) uniform PushConstants {
  mat4 transform;
  vec4 colour;
  vec4 flags;
  vec4 info;
  vec4 glow;  // mml_vTintColor: rgb glow denominator, a = 1 - tint alpha
} push;

layout(set = 1, binding = 0) uniform sampler2D diffuse;
layout(set = 1, binding = 1) uniform sampler2D tint_mask;

layout(location = 0) out vec4 out_colour;

void main() {
  vec3 base = push.colour.rgb;
  float out_alpha = push.colour.a;
  if (push.flags.y > 0.5) {
    vec4 texel = texture(diffuse, fract(in_uv));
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
      float weight = texture(tint_mask, fract(in_uv)).a;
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
  // Character material mml_vTintColor (ch1.psh c29 / face0.psh c48):
  // (1 - tint.a) * saturate(colour / (1 - tint.rgb)).
  const vec3 tint_denominator = max(vec3(1.0) - clamp(push.glow.rgb, vec3(0.0), vec3(0.98)),
                                    vec3(1.0e-5));
  shaded = clamp(shaded / tint_denominator, vec3(0.0), vec3(1.0)) *
           clamp(1.0 - push.glow.a, 0.0, 1.0);
  out_colour = vec4(shaded, out_alpha);
}
