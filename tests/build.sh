#!/bin/bash
# Builds every test tool. Needs: cc, glslc (shaderc), libvulkan, libEGL + libGLESv2 headers.
set -e
cd "$(dirname "$0")"
spv() {  # header name, then "array-name:shader-file:target-env" items
	local out=$1; shift
	for item in "$@"; do
		IFS=: read -r name file env <<<"$item"
		printf 'static const uint32_t %s_spv[] =\n' "$name"
		glslc -O ${env:+--target-env=$env} -mfmt=c -o - "$file"
		printf ';\n'
	done > "$out"
}
cd hang
spv vkindirect_spv.h cs_count:shaders/cs_count.comp cs_add:shaders/cs_add.comp \
	cs_store:shaders/cs_store.comp cs_spin:shaders/cs_spin.comp
./build-vk.sh
cc -O2 -Wall -o vkindirect vkindirect.c -lvulkan
cc -O2 -Wall -o vkdispatchbench vkdispatchbench.c -lvulkan
cc -O2 -o hang hang.c -lEGL -lGLESv2
cd ../softfault
spv sf_spv.h sf:sf.comp:vulkan1.2
spv sfg_spv.h sfg_vert:sfg.vert:vulkan1.3 sfg_frag:sfg.frag:vulkan1.3
cc -O2 -Wall -o vksoftfault vksoftfault.c -lvulkan
cc -O2 -Wall -o vksoftfault-gfx vksoftfault-gfx.c -lvulkan
echo "built: hang/{hang,vkhang,vkindirect,vkdispatchbench} softfault/{vksoftfault,vksoftfault-gfx}"
