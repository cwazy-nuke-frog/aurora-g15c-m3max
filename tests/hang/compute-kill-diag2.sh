#!/bin/bash
# Compute-kill diagnosis 2 on kernel 7.3.0-1-16 (aurora-g15/compute dump). Reproduces the
# 12-04 broken state (a render-hang recovery, then a compute kill) with a dump after every step.
# No re-seed. Run on a CLEAN boot (hang_kills 0 and recoveries 0); reboot afterwards.
set -u
here=$(cd "$(dirname "$0")" && pwd)
out=$here/killdiag2-$(date +%m%d-%H%M)
mkdir -p "$out"
D=/sys/kernel/debug/aurora-g15
since=$(date '+%Y-%m-%d %H:%M:%S')
unset VK_DRIVER_FILES HK_G15_QUALIFY

stats() { sudo cat $D/stats | grep -oE "recoveries [0-9]+|hang_kills [0-9]+|failstops [0-9]+" | tr '\n' ' '; }
dump() { sudo cat $D/compute > "$out/$1.txt"; echo "dump $1  ($(stats))"; }
probe() {
	VKI_PRE=1 VKI_PRE_GROUPS=1 VKI_SHADER=add "$here/vkindirect" direct 1000 1 1 64 1 1
	VKI_SHADER=add "$here/vkindirect" indirect 11 1 1 1 1 1
	VKI_SHADER=add "$here/vkindirect" direct 12 1 1 1024 1 1
}

r=$(sudo cat $D/stats | grep -oE "recoveries [0-9]+" | cut -d' ' -f2)
k=$(sudo cat $D/stats | grep -oE "hang_kills [0-9]+" | cut -d' ' -f2)
if [ "${k:-1}" != 0 ] || [ "${r:-1}" != 0 ]; then echo "recoveries=$r hang_kills=$k: reboot first" >&2; exit 2; fi

{
echo "== 0 clean idle"; dump 0-clean
echo "== 1 baseline probe"; probe; dump 1-after-probe
echo "== 2 one render hang (halt/resume recovery)"; timeout 60 "$here/hang" frag 2>&1 | tail -1; sleep 1; dump 2-after-frag
echo "== 3 probe after the render recovery"; probe; dump 3-after-frag-probe
echo "== 4 one compute hang (firmware compute kill)"; timeout 60 "$here/hang" compute 2>&1 | tail -1; sleep 1; dump 4-after-kill
echo "== 5 one normal compute job"; VKI_SHADER=add "$here/vkindirect" direct 4 1 1 64 1 1; dump 5-after-one-job
echo "== 6 probe after the kill"; probe; dump 6-after-kill-probe
echo "== 7 probe again"; probe; dump 7-after-kill-probe2
echo "== kernel log"; journalctl -k --since "$since" -o cat | grep -E "compute hang|made no progress|hung submission|GPU timeout|recovered:|fail-stop|rejecting|allocators" | head -40
} 2>&1 | tee "$out/log.txt"
echo "results: $out"
