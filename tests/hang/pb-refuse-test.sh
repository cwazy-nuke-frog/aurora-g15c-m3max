#!/bin/bash
# pb-refuse-test.sh: does the G15 firmware survive an explicit PB growth refusal below the maximum?
# (gpu-parity-plan.md P0.2, kernel patch 0015 g15_pb_refuse_above, kernel 7.3.0-1-14.)
# Run from a TTY (Ctrl+Alt+F3), NOT from the desktop: if the answer is "stall", the GPU fail-stops
# and every GPU client dies until reboot.
#
#   1. small grow render (fits the initial PB): baseline
#   2. big grow render, no cap: the render itself is fine (~1100 blocks, below the 3072 firmware max)
#   3. the same big render with growth refused at CAP blocks
# Verdict PARTIAL: step 3 finished with the right pixel and refusals counted, no timeout:
#   the firmware partial-renders when refused -> the cap fix is safe.
# Verdict STALL: step 3 timed out / recovered / fail-stopped: a refusal leaves the TA stalled.
# Env: CAP (512), BIG_TRIS (34000), SIZE (2048). Log: results-pbrefuse-<time>.log here.
set -u
cd "$(dirname "$0")"
[ "$(uname -r)" = 7.3.0-1-14-ARCH ] || { echo "needs kernel 7.3.0-1-14-ARCH (has 0015), running $(uname -r)"; exit 2; }
[ -n "${WAYLAND_DISPLAY:-}" ] && [ -z "${FORCE:-}" ] && { echo "run from a TTY (FORCE=1 to override)"; exit 2; }
CAP=${CAP:-512} BIG=${BIG_TRIS:-34000} SIZE=${SIZE:-2048}
PARAM=/sys/module/aurora/parameters/g15_pb_refuse_above
STATS=/sys/kernel/debug/aurora-g15/stats
LOG=results-pbrefuse-$(date +%m%d-%H%M).log
sudo true || exit 2
setcap() { echo "$1" | sudo tee "$PARAM" >/dev/null; }
trap 'setcap 0' EXIT
pb() { sudo grep -E '^(pb|failstops)' "$STATS" | tr '\n' ' '; echo; }
step() {  # name tris cap
	local t0; t0=$(date '+%F %T')
	setcap "$3"
	echo "== $1: GROW_TRIS=$2 cap=$3 (param now $(cat $PARAM))" | tee -a "$LOG"
	echo "before: $(pb)" | tee -a "$LOG"
	GROW_TRIS=$2 GROW_SIZE=$SIZE timeout 30 ./hang grow 2>&1 | tee -a "$LOG"
	echo "exit ${PIPESTATUS[0]}" | tee -a "$LOG"
	echo "after: $(pb)" | tee -a "$LOG"
	journalctl -k --since "$t0" -o cat | grep -iE 'g15|aurora' | grep -vE 'PB growth request [0-9]+ ctx [0-9]+ position [0-9]+: \+10' | tail -15 | tee -a "$LOG"
	setcap 0
	sleep 1
}
step "1 baseline" 4096 0
step "2 big, no cap" "$BIG" 0
step "3 big, refused at $CAP" "$BIG" "$CAP"
s3=$(awk '/^== 3/{p=1} p' "$LOG")
r=($(grep -oE 'refused [0-9]+' <<<"$s3" | awk '{print $2}'))
refusals=$(( ${r[1]:-0} - ${r[0]:-0} ))
echo "step 3 refusals: $refusals" | tee -a "$LOG"
if grep -q 'fail-stop\|GPU timeout\|recovery' <<<"$s3"; then v=STALL
elif (( refusals == 0 )); then v="UNCLEAR (no refusal: raise BIG_TRIS or lower CAP)"
elif grep -q 'pixel 0,255,0,255' <<<"$s3"; then v=PARTIAL
else v=UNCLEAR; fi
echo "VERDICT: $v (log $LOG)" | tee -a "$LOG"
