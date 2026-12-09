#!/bin/bash
# Verifies patch 0020 (kernel 7.3.0-1-19): after a compute kill the firmware has the GPU rebuild
# the compute pool from the pool table, reading the manager's +0x44 entries. Before 0020 that was
# 64 entries (8 pools: 8192 pages) and large workgroups hung until reboot; with 0020 it is 176
# (all 22 pools) and the pool must come back with 22528 pages (+0x2c = 0x5800).
#
# Rounds (default 3) of: [round 3: one render hang first, the 12-04 shape] one compute hang
# (default host deadlines: the +0x1c kill), one normal compute job, pool check, probes.
# Run on a CLEAN boot (recoveries 0, hang_kills 0). Exit 0 only if every check passed.
set -u
here=$(cd "$(dirname "$0")" && pwd)
out=$here/fixverify-$(date +%m%d-%H%M)
mkdir -p "$out"
D=/sys/kernel/debug/aurora-g15
since=$(date '+%Y-%m-%d %H:%M:%S')
unset VK_DRIVER_FILES HK_G15_QUALIFY
ROUNDS=${ROUNDS:-3}
fail=0

stats() { sudo cat $D/stats | grep -oE "recoveries [0-9]+|hang_kills [0-9]+|failstops [0-9]+" | tr '\n' ' '; }
word() { grep -A$2 '^manager' "$out/$1.txt" | tail -1 | awk -v c=$3 '{print $c}'; }  # dump, line, column
dump() {
	sudo cat $D/compute > "$out/$1.txt"
	echo "dump $1  ($(stats))  free(+0x2c)=0x$(word $1 2 5) entries(+0x44)=0x$(word $1 3 3) flag(+0x30)=$(word $1 2 6)"
}
check_pool() {  # the pool after the firmware's rebuild must hold every page again
	local v; v=$(word $1 2 5)
	if [ "$v" = 00005800 ]; then echo "   POOL OK: 22528 pages"; else echo "   POOL BAD: +0x2c=0x$v (8192 = 0x00002000 is the bug)"; fail=1; fi
}
probe() {  # every line must say OK
	local n=$1 line
	{
		VKI_PRE=1 VKI_PRE_GROUPS=1 VKI_SHADER=add "$here/vkindirect" direct 1000 1 1 64 1 1
		VKI_SHADER=add "$here/vkindirect" indirect 11 1 1 1 1 1
		VKI_SHADER=add "$here/vkindirect" direct 12 1 1 1024 1 1
		VKI_SHADER=store "$here/vkindirect" direct 64 1 1 1024 1 1
		VKI_SHADER=spin "$here/vkindirect" direct 64 1 1 1024 1 1
		VKI_SHADER=count "$here/vkindirect" indirect 256 1 1 256 1 1
	} > "$out/probe-$n.txt" 2>&1
	sed 's/^/   /' "$out/probe-$n.txt"
	while read -r line; do
		case "$line" in *" -> OK"*) ;; *) echo "   PROBE FAIL: $line"; fail=1 ;; esac
	done < <(grep -- " -> " "$out/probe-$n.txt")
	[ "$(grep -c -- ' -> ' "$out/probe-$n.txt")" = 6 ] || { echo "   PROBE FAIL: missing results"; fail=1; }
}

if ! sudo test -r $D/compute; then echo "no $D/compute (needs the 0017 dump)" >&2; exit 2; fi
r=$(sudo cat $D/stats | grep -oE "recoveries [0-9]+" | cut -d' ' -f2)
k=$(sudo cat $D/stats | grep -oE "hang_kills [0-9]+" | cut -d' ' -f2)
if [ "${k:-1}" != 0 ] || [ "${r:-1}" != 0 ]; then echo "recoveries=$r hang_kills=$k: reboot first" >&2; exit 2; fi

{
echo "== kernel $(uname -r)"
echo "== 0 clean idle"; dump 0-clean
e=$(word 0-clean 3 3)
if [ "$e" = 000000b0 ]; then echo "   entries OK: 176"; else echo "   ENTRIES BAD: +0x44=0x$e (want 0xb0: is 0020 in this kernel?)"; fail=1; fi
echo "== 1 baseline probes (clean GPU)"; probe 1; dump 1-baseline
for n in $(seq "$ROUNDS"); do
	echo "== round $n"
	if [ "$n" = 3 ]; then
		echo "-- render hang first (halt/resume recovery), the 12-04 shape"
		timeout 60 "$here/hang" frag 2>&1 | tail -1 | sed 's/^/   /'; sleep 1
	fi
	echo "-- compute hang (host kill)"
	timeout 60 "$here/hang" compute 2>&1 | tail -1 | sed 's/^/   /'; sleep 1
	dump r$n-after-kill
	echo "-- one normal compute job (the firmware rebuilds the pool here)"
	VKI_SHADER=add "$here/vkindirect" direct 4 1 1 64 1 1 | sed 's/^/   /'
	dump r$n-after-job; check_pool r$n-after-job
	echo "-- probes"; probe r$n; dump r$n-after-probes
done
echo "== stats: $(stats)"
k=$(sudo cat $D/stats | grep -oE "hang_kills [0-9]+" | cut -d' ' -f2)
f=$(sudo cat $D/stats | grep -oE "failstops [0-9]+" | cut -d' ' -f2)
[ "$k" = "$ROUNDS" ] || { echo "   expected $ROUNDS compute kills, saw $k"; fail=1; }
[ "$f" = 0 ] || { echo "   FAIL-STOP seen"; fail=1; }
echo "== kernel log"; journalctl -k --since "$since" -o short-precise > "$out/kernel.log"
grep -E "compute hang|made no progress|hung|GPU timeout|recovered:|fail-stop|rejecting|hang request" "$out/kernel.log" | cut -c8- | head -40
if [ $fail = 0 ]; then echo "== RESULT: PASS"; else echo "== RESULT: FAIL"; fi
echo $fail > "$out/fail"
} 2>&1 | tee "$out/log.txt"
echo "results: $out"
exit "$(cat "$out/fail")"
