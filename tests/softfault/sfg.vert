#version 450
// Full-screen triangle; mode 1 = the vertex shader reads the raw address.
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference_uvec2 : require
layout(buffer_reference, std430, buffer_reference_align = 4) buffer P { uint v[]; };
layout(push_constant) uniform PC { uvec2 addr; uint mode; } pc;
layout(location = 0) flat out uint vval;
void main() {
  vec2 p = vec2((gl_VertexIndex << 1) & 2, gl_VertexIndex & 2);
  gl_Position = vec4(p * 2.0 - 1.0, 0.0, 1.0);
  vval = pc.mode == 1u ? P(pc.addr).v[0] : 0x7777u;
}
