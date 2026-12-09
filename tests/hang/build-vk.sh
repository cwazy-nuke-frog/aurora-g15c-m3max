#!/bin/bash
# Builds vkhang: SPIR-V via glslc into vkhang_spv.h, then the program.
set -e
cd "$(dirname "$0")"
{
  for s in vs_tri.vert vs_heavy.vert vs_grow.vert fs_ok.frag fs_hang.frag; do
    n=${s%.*}
    printf 'static const uint32_t %s_spv[] =\n' "$n"
    glslc -O -mfmt=c -o - "shaders/$s"
    printf ';\n'
  done
} > vkhang_spv.h
cc -O2 -Wall -o vkhang vkhang.c -lvulkan
