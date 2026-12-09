#!/bin/bash
# Patch 0014 check (kernel 7.3.0-1-13): the re-initialization waits a minimum gap after the
# recovery drain. W = the fix on (default 5000 us), A0 = the wait off (the 1-9/1-11 baseline, expected
# to fail), W2 = the fix on again right after A0's damage. Each config forces one recovery
# with its settings (not counted), then runs `run.sh N vk-grow-queued-load`. Run it from a
# TTY, then reboot from the TTY.   usage: verify-0014.sh [N for W, default 30]
set -u
here=$(cd "$(dirname "$0")" && pwd)
N=${1:-30}
P=/sys/module/aurora/parameters
V=$here/vkhang
out=$here/verify0014-$(date +%m%d-%H%M).log

[[ -e $P/g15_reinit_gap_us ]] || { echo "not on a 0014 kernel (no $P/g15_reinit_gap_us)" >&2; exit 2; }
if [[ -n ${WAYLAND_DISPLAY:-} && ${FORCE:-} != 1 ]]; then
  echo "Run this from a TTY, or FORCE=1." >&2; exit 2
fi
sudo -v || exit 2

set_wait() { echo "$1" | sudo tee $P/g15_reinit_gap_us >/dev/null; }
for s in g15_diag_settle_at g15_diag_settle_us g15_diag_late_us; do echo 0 | sudo tee $P/$s >/dev/null; done
echo 8 | sudo tee $P/g15_diag_pb_dump >/dev/null

configs=("W-gap-on 5000 $N" "A0-gap-off 0 20" "W2-gap-on-again 5000 10")
echo "0014 verification, kernel $(uname -r), $(date)" | tee "$out"
for cfg in "${configs[@]}"; do
  read -r name max n <<<"$cfg"
  set_wait "$max"
  echo "== $name: g15_reinit_gap_us=$max, $n runs" | tee -a "$out"
  echo "   marker $(date +%H:%M:%S.%N | cut -c1-12)" | tee -a "$out"
  timeout 60 "$V" frag >/dev/null 2>&1  # one recovery with the new setting, not counted
  sleep 1
  res=$("$here/run.sh" "$n" vk-grow-queued-load 2>&1 | tail -4)
  echo "$res" | sed 's/^/   /' | tee -a "$out"
  m=$(date +%H%M); while [[ $(date +%H%M) == "$m" ]]; do sleep 1; done  # run.sh names its log by the minute
done
set_wait 5000
echo "done $(date +%H:%M:%S); the gap is back on (5000 us). Summary: $out" | tee -a "$out"
echo "Now reboot from this TTY (systemctl reboot); do not switch back to Hyprland first."
