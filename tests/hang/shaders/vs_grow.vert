#version 450
// Full-screen triangles with a per-triangle depth: every tile bins every triangle (PB growth).
void main() { int t = gl_VertexIndex / 3, k = gl_VertexIndex % 3; vec2 p = vec2((k << 1) & 2, k & 2);
  gl_Position = vec4(p * 2.0 - 1.0, fract(float(t) * 0.618) * 0.5, 1.0); }
