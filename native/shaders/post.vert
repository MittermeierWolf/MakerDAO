#version 450

// Fullscreen triangle for the post-processing passes. Positive-height viewport:
// NDC (-1, -1) is the top-left texel, matching the scene target's row order.
layout(location = 0) out vec2 out_uv;

void main() {
  const vec2 pos = vec2(gl_VertexIndex == 1 ? 3.0 : -1.0,
                        gl_VertexIndex == 2 ? 3.0 : -1.0);
  out_uv = (pos + 1.0) * 0.5;
  gl_Position = vec4(pos, 0.0, 1.0);
}
