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
    vec4 texel = texture(diffuse, fract(in_uv));
    // Alpha cutout, matching the software reference: only fully transparent
    // texels are dropped, so DXT5 diffuse maps with a zero alpha plane stay
    // visible while hair cards cut out.
    if (push.flags.w > 0.5 && texel.a <= 0.0) {
      discard;
    }
    vec3 tint = push.info.xyz;
    if (push.info.w > 0.5) {
      // Hair shells carry a mask, not a diffuse: brightness is the strand
      // detail and the tint supplies the hue.
      float luminance = dot(texel.rgb, vec3(0.299, 0.587, 0.114));
      base = tint * luminance;
    } else {
      base = texel.rgb * tint;
    }
  }
  out_colour = vec4(base * in_light, 1.0);
}
