#!/bin/bash
# Patch 0012 experiment (kernel 7.3.0-1-11): which delay around a G15 recovery keeps the
# vk-grow-queued-load bystander alive? Each config sets the runtime switches in
# /sys/module/aurora/parameters, forces one recovery with the new settings (not counted),
# then runs `run.sh N vk-grow-queued-load`. Run it from a TTY, then reboot from the TTY.
#   usage: settle-matrix.sh [N per config, default 20]
set -u
here=$(cd "$(dirname "$0")" && pwd)
N=${1:-20}
P=/sys/module/aurora/parameters
V=$here/vkhang
out=$here/matrix-$(date +%m%d-%H%M).log

[[ -e $P/g15_diag_settle_us ]] || { echo "not on a 0012 kernel (no $P/g15_diag_settle_us)" >&2; exit 2; }
if [[ -n ${WAYLAND_DISPLAY:-} && ${FORCE:-} != 1 ]]; then
  echo "Run this from a TTY, or FORCE=1." >&2; exit 2
fi
sudo -v || exit 2

set_cfg() {  # dump settle_at settle_us late_us
  echo "$1" | sudo tee $P/g15_diag_pb_dump >/dev/null
  echo "$2" | sudo tee $P/g15_diag_settle_at >/dev/null
  echo "$3" | sudo tee $P/g15_diag_settle_us >/dev/null
  echo "$4" | sudo tee $P/g15_diag_late_us >/dev/null
}

# name dump settle_at settle_us late_us. Fix candidates first; the configs expected to
# fail (late check without a settle, then the 1-9 baseline) last, so their leftovers
# cannot spoil a candidate.
configs=(
  "C-settle-before-reinit 8 2 3000 0"
  "B-settle-at-hang       8 1 3000 0"
  "D-settle-after-reinit  8 4 3000 0"
  "E-late-check-only      8 0 0 3000"
  "A-baseline-1-9-timing  8 0 0 0"
)

echo "settle matrix, $N runs per config, kernel $(uname -r), $(date)" | tee "$out"
for cfg in "${configs[@]}"; do
  read -r name dump at us late <<<"$cfg"
  set_cfg "$dump" "$at" "$us" "$late"
  echo "== $name: pb_dump=$dump settle_at=$at settle_us=$us late_us=$late" | tee -a "$out"
  echo "   marker $(date +%H:%M:%S.%N | cut -c1-12)" | tee -a "$out"
  timeout 60 "$V" frag >/dev/null 2>&1  # one recovery with the new settings, not counted
  sleep 1
  res=$("$here/run.sh" "$N" vk-grow-queued-load 2>&1 | tail -4)
  echo "$res" | sed 's/^/   /' | tee -a "$out"
  sleep 2
done
set_cfg 8 0 0 0
echo "done $(date +%H:%M:%S); switches back to the defaults. Summary: $out" | tee -a "$out"
echo "Now reboot from this TTY (systemctl reboot); do not switch back to Hyprland first."
