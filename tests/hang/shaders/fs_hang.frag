#version 450
// u is 0 at run time: the compiler can't prove the loop ends or drop it.
layout(push_constant) uniform P { int u; } pc;
layout(location = 0) out vec4 c;
void main() { float a = 0.0; while (pc.u == 0) { a += 1.0; if (a < 0.0) break; } c = vec4(a); }
