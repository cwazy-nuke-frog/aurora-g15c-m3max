#!/bin/bash
# Threshold sweep (kernel 7.3.0-1-12): how long a gap between a recovery's drain and the
# re-initialization prevents the duplicate-page corruption? Uses the runtime diagnostic delay
# at point 2 (after the drain, before the rewrite); 0013's stamp wait is switched off (it
# never waited). Each gap forces one recovery with its setting (not counted), then runs
# `run.sh N vk-grow-queued-load`. Run it from a TTY, then reboot from the TTY.
#   usage: gap-sweep.sh [N per gap, default 20] [gaps in us, default 2000 1000 500 250]
set -u
here=$(cd "$(dirname "$0")" && pwd)
N=${1:-20}; shift || true
gaps=("$@"); (( ${#gaps[@]} )) || gaps=(2000 1000 500 250)
P=/sys/module/aurora/parameters
V=$here/vkhang
out=$here/gapsweep-$(date +%m%d-%H%M).log

[[ -e $P/g15_diag_settle_us ]] || { echo "no $P/g15_diag_settle_us on this kernel" >&2; exit 2; }
if [[ -n ${WAYLAND_DISPLAY:-} && ${FORCE:-} != 1 ]]; then
  echo "Run this from a TTY, or FORCE=1." >&2; exit 2
fi
sudo -v || exit 2
w() { echo "$2" | sudo tee "$P/$1" >/dev/null; }
w g15_reinit_release_max_us 0
w g15_diag_late_us 0
w g15_diag_pb_dump 8
w g15_diag_settle_at 2

echo "gap sweep, $N runs per gap, kernel $(uname -r), $(date)" | tee "$out"
for g in "${gaps[@]}"; do
  w g15_diag_settle_us "$g"
  m=$(date +%H%M); while [[ $(date +%H%M) == "$m" && -e $here/results-$(date +%m%d-%H%M).log ]]; do sleep 1; done
  echo "== gap ${g} us" | tee -a "$out"
  echo "   marker $(date +%H:%M:%S.%N | cut -c1-12)" | tee -a "$out"
  timeout 60 "$V" frag >/dev/null 2>&1  # one recovery with the new gap, not counted
  sleep 1
  res=$("$here/run.sh" "$N" vk-grow-queued-load 2>&1 | tail -4)
  echo "$res" | sed 's/^/   /' | tee -a "$out"
done
w g15_diag_settle_us 0; w g15_diag_settle_at 0; w g15_reinit_release_max_us 20000
echo "done $(date +%H:%M:%S); switches back to the defaults. Summary: $out" | tee -a "$out"
echo "Now reboot from this TTY (systemctl reboot); do not switch back to Hyprland first."
