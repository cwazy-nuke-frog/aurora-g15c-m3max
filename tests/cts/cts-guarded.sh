#!/bin/bash
# Run vk-cts-run.sh but stop every deqp-vk at the first GPU timeout or hang kill in the kernel
# log, so one hang cannot snowball into a fail-stop (12-04 20:41: 567 timeouts on a GPU left
# broken by a compute kill ended in "GPU unusable until reboot").
# Usage: cts-guarded.sh NAME CASELIST [JOBS]   (environment passes through)
here=$(cd "$(dirname "$0")" && pwd)
since=$(date '+%Y-%m-%d %H:%M:%S')
"$here/vk-cts-run.sh" "$@" &
run=$!
while kill -0 "$run" 2>/dev/null; do
	if journalctl -k --since "$since" -o cat 2>/dev/null |
		grep -qE "GPU timeout|made no progress|fail-stop|rejecting"; then
		echo "GUARD: GPU timeout/kill seen, stopping the run" >&2
		pkill -f deqp-vk; kill "$run" 2>/dev/null; sleep 1; pkill -9 -f deqp-vk
		journalctl -k --since "$since" -o cat | grep -E "GPU timeout|made no progress|owner=|rejecting" | head -5 >&2
		exit 3
	fi
	sleep 0.5
done
wait "$run"
