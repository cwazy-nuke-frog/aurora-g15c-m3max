#version 450
// Many small overlapping triangles: tiler work that fits the initial PB (as hang.c vs_heavy).
void main() { int t = gl_VertexIndex / 3, k = gl_VertexIndex % 3; float a = float(t) * 0.618;
  vec2 c = fract(vec2(a, a * 1.37)) * 2.0 - 1.0; vec2 o = vec2(k == 1 ? 0.3 : 0.0, k == 2 ? 0.3 : 0.0);
  gl_Position = vec4(c + o - 0.15, 0.0, 1.0); }
