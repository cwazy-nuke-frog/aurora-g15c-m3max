#!/bin/bash
# drain-cap-test.sh: the 2026-12-04 Witcher 3 fail-stop shape, with the PB growth cap on.
# A hang with big renders queued behind it: the recovery drain runs them and they need more PB than
# the cap. Without a cap this drain grows the PB to the 4095-block maximum and fail-stops (Witcher).
# With g15_pb_refuse_above=CAP the drain must be refused at the cap, partial-render and finish.
# Run from a TTY (Ctrl+Alt+F3) with no games running: a failure fail-stops the GPU until reboot.
# Env: CAP (3584), N (3 rounds), TRIS (90000 per grow render, ~3600 blocks each at 2048^2).
set -u
cd "$(dirname "$0")"
[ "$(uname -r)" = 7.3.0-1-14-ARCH ] || { echo "needs kernel 7.3.0-1-14-ARCH, running $(uname -r)"; exit 2; }
[ -n "${WAYLAND_DISPLAY:-}" ] && [ -z "${FORCE:-}" ] && { echo "run from a TTY (FORCE=1 to override)"; exit 2; }
CAP=${CAP:-3584} N=${N:-3} TRIS=${TRIS:-90000}
PARAM=/sys/module/aurora/parameters/g15_pb_refuse_above
STATS=/sys/kernel/debug/aurora-g15/stats
LOG=results-draincap-$(date +%m%d-%H%M).log
sudo true || exit 2
trap 'echo 0 | sudo tee $PARAM >/dev/null' EXIT
echo "$CAP" | sudo tee "$PARAM" >/dev/null
stats() { sudo grep -E '^(pb|failstops|jobs)' "$STATS" | tr '\n' ' '; echo; }
t0=$(date '+%F %T')
echo "cap $(cat $PARAM), $N rounds of frag + grow-queued (GROW_TRIS=$TRIS)" | tee -a "$LOG"
echo "start: $(stats)" | tee -a "$LOG"
for i in $(seq 1 "$N"); do
	echo "== round $i" | tee -a "$LOG"
	timeout 60 ./hang frag 2>&1 | tail -2 | tee -a "$LOG"
	GROW_SIZE=2048 GROW_TRIS=$TRIS timeout 90 ./hang grow-queued 2>&1 | tail -3 | tee -a "$LOG"
	echo "exit ${PIPESTATUS[0]}; $(stats)" | tee -a "$LOG"
	sleep 2
done
echo "== bystander: a normal render after all rounds" | tee -a "$LOG"
timeout 30 ./hang ok 2>&1 | tail -2 | tee -a "$LOG"; ok=${PIPESTATUS[0]}
echo "end: $(stats)" | tee -a "$LOG"
echo "-- kernel (no +10 growth lines):" >> "$LOG"
journalctl -k --since "$t0" -o cat | grep -iE 'g15|aurora' | grep -vE 'position [0-9]+: \+10 blocks' >> "$LOG"
k=$(journalctl -k --since "$t0" -o cat)
fs=$(grep -c 'fail-stop' <<<"$k"); dt=$(grep -c 'drain stalled\|not drained' <<<"$k")
drained=$(grep -c 'answered .* PB growth request(s) during the drain' <<<"$k")
end=$(stats); [[ $end =~ refused\ ([0-9]+) ]] && ref=${BASH_REMATCH[1]} || ref=?
start=$(grep '^start:' "$LOG" | tail -1); [[ $start =~ refused\ ([0-9]+) ]] && ref0=${BASH_REMATCH[1]} || ref0=0
echo "fail-stops $fs, drain stalls $dt, drains that grew $drained, refusals $(( ref - ref0 )), bystander exit $ok" | tee -a "$LOG"
if (( fs == 0 && dt == 0 && ok == 0 && ref - ref0 > 0 && drained > 0 )); then v=PASS
elif (( fs > 0 || dt > 0 )); then v=FAIL
else v="UNCLEAR (cap or drain growth not exercised)"; fi
echo "VERDICT: $v (log $LOG)" | tee -a "$LOG"
