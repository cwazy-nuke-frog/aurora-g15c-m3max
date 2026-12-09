#!/bin/bash
# Compute-kill diagnosis on kernel 7.3.0-1-16 (patch 0017: aurora-g15/compute dump and
# compute_reseed). Run on a CLEAN boot (hang_kills 0). Breaks the GPU on purpose (one compute
# hang): reboot afterwards unless step 6 repairs it. Run from the desktop is fine: every step is
# a single contained job; nothing broad runs.
#
# Usage: compute-kill-diag.sh            -> results in tests/hang/killdiag-<date>/
set -u
here=$(cd "$(dirname "$0")" && pwd)
out=$here/killdiag-$(date +%m%d-%H%M)
mkdir -p "$out"
D=/sys/kernel/debug/aurora-g15
since=$(date '+%Y-%m-%d %H:%M:%S')
unset VK_DRIVER_FILES HK_G15_QUALIFY

stats() { sudo cat $D/stats | grep -oE "recoveries [0-9]+|hang_kills [0-9]+|failstops [0-9]+" | tr '\n' ' '; }
dump() { sudo cat $D/compute > "$out/$1.txt"; echo "dump $1  ($(stats))"; }
probe() {  # the patterns that break after a kill; each prints one line
	VKI_PRE=1 VKI_PRE_GROUPS=1 VKI_SHADER=add "$here/vkindirect" direct 1000 1 1 64 1 1
	VKI_SHADER=add "$here/vkindirect" direct 12 1 1 1024 1 1
}

if [ ! -r $D/compute ] && ! sudo test -r $D/compute; then
	echo "no $D/compute: not kernel 1-16?" >&2; exit 2
fi
k=$(sudo cat $D/stats | grep -oE "hang_kills [0-9]+" | cut -d' ' -f2)
if [ "${k:-1}" != 0 ]; then echo "hang_kills=$k: reboot first (needs a clean GPU)" >&2; exit 2; fi

{
echo "== 0 clean idle"; dump 0-clean
echo "== 1 normal compute"; VKI_SHADER=count "$here/vkindirect" direct 1000 1 1 64 1 1; dump 1-after-normal
echo "== 2 baseline probe (should pass)"; probe; dump 2-after-probe
echo "== 3 one compute hang (firmware compute kill)"; timeout 60 "$here/hang" compute 2>&1 | tail -2; sleep 1; dump 3-after-kill
echo "== 4 probe in the broken state (expected LOST)"; probe; dump 4-after-broken-probe
echo "== 5 re-seed the compute pool allocator"; echo 1 | sudo tee $D/compute_reseed >/dev/null && echo "reseed ok" || echo "reseed refused"; dump 5-after-reseed
echo "== 6 probe after re-seed"; probe; probe; dump 6-after-reseed-probe
echo "== kernel log"; journalctl -k --since "$since" -o cat | grep -E "compute hang|made no progress|hung submission|GPU timeout|recovered:|re-seeded|fail-stop|rejecting" | head -40
} 2>&1 | tee "$out/log.txt"
echo "results: $out"
