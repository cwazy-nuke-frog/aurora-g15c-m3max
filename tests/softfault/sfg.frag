#version 450
// mode 0 = the fragment shader reads the raw address; 2 = writes 0xdeadbeef then reads it;
// 1 = passes on the vertex shader's value.
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference_uvec2 : require
layout(buffer_reference, std430, buffer_reference_align = 4) buffer P { uint v[]; };
layout(push_constant) uniform PC { uvec2 addr; uint mode; } pc;
layout(location = 0) flat in uint vval;
layout(location = 0) out uint o;
void main() {
  P p = P(pc.addr);
  if (pc.mode == 2u && gl_FragCoord.x < 1.0 && gl_FragCoord.y < 1.0) {
    p.v[0] = 0xdeadbeefu;
    memoryBarrierBuffer();
  }
  o = pc.mode == 1u ? vval : p.v[0];
}
