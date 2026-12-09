#!/bin/bash
# Kernel 7.3.0-1-20 (patch 0021): a hang with no firmware event whose kill does not end it must
# recover through the host halt request, not fail-stop (2026-12-06 Witcher 3: a tiler stalled on
# refused PB growth took the desktop down).
#
# Reproduction without a game: the compute deadline is raised to 30 s, so a compute hang reaches
# the 5 s host deadline; g15_diag_force_fragment_kill=1 makes that deadline arm the fragment
# request, which cannot end a compute; after its 2 s budget the kernel must send the host halt,
# recover (the hang client gets a lost device), and keep every other client: an okloop bystander
# runs through each hang. Rounds (default 3), then pool, probes and a normal render.
# Run on a CLEAN boot. If the firmware does not halt, the old fail-stop happens: reboot.
set -u
here=$(cd "$(dirname "$0")" && pwd)
out=$here/hosthalt-$(date +%m%d-%H%M)
mkdir -p "$out"
D=/sys/kernel/debug/aurora-g15
P=/sys/module/aurora/parameters
since=$(date '+%Y-%m-%d %H:%M:%S')
unset VK_DRIVER_FILES HK_G15_QUALIFY
ROUNDS=${ROUNDS:-3}
fail=0

stat() { sudo cat $D/stats | grep -oE "$1 [0-9]+" | head -1 | cut -d' ' -f2; }
stats() { echo "recoveries $(stat recoveries) hang_kills $(stat hang_kills) host_halts $(stat host_halts) failstops $(stat failstops)"; }
pool() { sudo cat $D/compute | grep -A2 '^manager' | tail -1 | awk '{print $5}'; }
restore() {
	echo 0 | sudo tee $P/g15_diag_force_fragment_kill >/dev/null
	echo 0 | sudo tee $P/g15_diag_compute_deadline_ms >/dev/null
}
trap restore EXIT

[ -w $P/g15_diag_force_fragment_kill ] || sudo test -w $P/g15_diag_force_fragment_kill ||
	{ echo "no g15_diag_force_fragment_kill: not kernel 1-20" >&2; exit 2; }
[ "$(stat recoveries)" = 0 ] && [ "$(stat hang_kills)" = 0 ] && [ "$(stat failstops)" = 0 ] ||
	{ echo "not a clean boot ($(stats)): reboot first" >&2; exit 2; }

{
echo "== kernel $(uname -r)  start: $(stats)"
echo 30000 | sudo tee $P/g15_diag_compute_deadline_ms >/dev/null
echo 1 | sudo tee $P/g15_diag_force_fragment_kill >/dev/null
for n in $(seq "$ROUNDS"); do
	echo "== round $n"
	h0=$(stat host_halts); r0=$(stat recoveries)
	t0=$(date +%s.%N)
	timeout 60 "$here/hang" compute > "$out/hang-$n.txt" 2>&1 &
	hp=$!
	sleep 4  # the bystander (~4 s of renders) spans the deadline (5 s) and the host halt (~7 s)
	"$here/hang" okloop > "$out/bystander-$n.txt" 2>&1 &
	by=$!
	wait $hp
	echo "   hang returned after $(echo "$(date +%s.%N) - $t0" | bc) s: $(tail -1 "$out/hang-$n.txt")"
	wait $by; bx=$?; echo "   bystander: exit $bx $(tail -1 "$out/bystander-$n.txt")"
	[ $bx = 0 ] || { echo "   FAIL: bystander lost"; fail=1; }
	sleep 1
	echo "   $(stats)"
	[ "$(stat host_halts)" = $((h0 + 1)) ] || { echo "   FAIL: no host halt"; fail=1; }
	[ "$(stat recoveries)" = $((r0 + 1)) ] || { echo "   FAIL: no recovery"; fail=1; }
	[ "$(stat failstops)" = 0 ] || { echo "   FAIL: fail-stop"; fail=1; break; }
done
restore
echo "== after: one compute job, pool, probes, a normal render"
VKI_SHADER=add "$here/vkindirect" direct 4 1 1 64 1 1
p=$(pool); echo "   pool +0x2c = 0x$p"; [ "$p" = 00005800 ] || { echo "   FAIL: pool"; fail=1; }
for c in "direct 1000 1 1 64 1 1" "indirect 11 1 1 1 1 1" "direct 12 1 1 1024 1 1"; do
	r=$(VKI_SHADER=add "$here/vkindirect" $c); echo "   $r"; case "$r" in *" -> OK"*) ;; *) fail=1 ;; esac
done
r=$("$here/hang" ok 2>&1 | tail -1); echo "   render: $r"; "$here/hang" ok >/dev/null 2>&1 || { echo "   FAIL: render"; fail=1; }
echo "== end: $(stats)"
echo "== kernel log"; journalctl -k --since "$since" -o short-precise > "$out/kernel.log"
grep -E "host halt|hung|GPU timeout|recovered:|fail-stop|did not halt|recovery (error|halted|resumed)" "$out/kernel.log" | cut -c8- | head -40
if [ $fail = 0 ]; then echo "== RESULT: PASS"; else echo "== RESULT: FAIL"; fi
echo $fail > "$out/fail"
} 2>&1 | tee "$out/log.txt"
echo "results: $out"
exit "$(cat "$out/fail")"
