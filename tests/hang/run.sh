#!/bin/bash
# run.sh [N] [case...]  - GPU hang containment suite (plan Layer 3).
# Cases: frag compute frag-load double vert queued vert-queued repeat repeat-load grow-queued
#        vk-frag vk-frag-load vk-grow-queued vk-grow-queued-load (Vulkan through hk: vkhang.c, built by build-vk.sh).
# vk-grow-queued-load: vk-grow-queued beside a Vulkan bystander (the 11-24 19:42 Hyprland kill, from a TTY).
# Any MMU fault during a run fails it: these hangs are timeouts, so a fault means the failed
# client's next job ran after its recovery (the same-pass publish leak fixed by 0009).
# grow-queued: the 11-23 fail-stop (PB growth during the recovery drain); fixed by 0007 (7.3.0-1-6+), fail-stops on older kernels.
# Default cases: see below, N=20 each.
# Pass per run: only the test process sees the reset, no fail-stop, `hang ok` works after.
# A fail-stop kills the desktop: run from a TTY (Ctrl+Alt+F3). Stops at the first fail-stop.
set -u
here=$(cd "$(dirname "$0")" && pwd)
H=$here/hang
export HANG_NEXT_FRAME=1  # hang modes render one more frame, as an app would, before judging GL reset reporting
N=${1:-20}; shift || true
cases=("$@"); (( ${#cases[@]} )) || cases=(frag compute frag-load double vert queued vert-queued grow-queued vk-frag vk-frag-load vk-grow-queued vk-grow-queued-load)  # repeat: name it; it can kill Hyprland
log=$here/results-$(date +%m%d-%H%M).log
stats=/sys/kernel/debug/aurora-g15/stats
[[ -x $H ]] || cc -O2 -o "$H" "$here/hang.c" -lEGL -lGLESv2 || exit 2
V=$here/vkhang
[[ -x $V ]] || "$here/build-vk.sh" || exit 2
if [[ -n ${WAYLAND_DISPLAY:-} && ${FORCE:-} != 1 ]]; then
  echo "Run this from a TTY (a fail-stop kills the desktop), or FORCE=1." >&2; exit 2
fi

since=$(date '+%Y-%m-%d %H:%M:%S')
failstopped() { journalctl -k --since "$since" -o cat | grep -q "GPU unusable until reboot"; }

one() {  # one run of a case; prints PASS/FAIL line
  case $1 in
    frag|compute|vert|queued|vert-queued|repeat) timeout 60 "$H" "$1" ;;
    frag-load)  # a second client keeps rendering through the hang
      ( for _ in $(seq 400); do "$H" ok >/dev/null || exit 1; done ) & bg=$!
      timeout 60 "$H" frag; r=$?
      wait $bg || { echo "  background client broke"; r=1; }
      return $r ;;
    repeat-load)  # repeat beside a long-lived innocent client, which must keep working
      timeout 60 "$H" okloop > "$here/.okloop" 2>&1 & bg=$!
      sleep 0.5; timeout 60 "$H" repeat; r=$?
      wait $bg || { cat "$here/.okloop"; echo "  bystander broke"; r=1; }
      grep okloop: "$here/.okloop"
      return $r ;;
    grow-queued)  # renders needing PB growth published behind a hang (11-23 candidate).
      # A plain hang first: its recovery resets the PB to the initial blocks, so the grow
      # renders behind the second hang must ask for growth during that recovery's drain.
      timeout 60 "$H" frag >/dev/null
      GROW_SIZE=4096 GROW_TRIS=512 timeout 60 "$H" grow-queued; return ;;
    vk-frag)  # Vulkan (hk) fragment hang
      timeout 60 "$V" frag ;;
    vk-frag-load)  # Vulkan hang beside a Vulkan bystander, which must keep working
      timeout 60 "$V" okloop > "$here/.vkokloop" 2>&1 & bg=$!
      sleep 0.5; timeout 60 "$V" frag; r=$?
      wait $bg || { cat "$here/.vkokloop"; echo "  bystander broke"; r=1; }
      grep okloop: "$here/.vkokloop"
      return $r ;;
    vk-grow-queued)  # grow-queued through hk; a plain hang first resets the PB
      timeout 60 "$V" frag >/dev/null
      timeout 60 "$V" grow-queued; return ;;
    vk-grow-queued-load)  # vk-grow-queued beside a Vulkan bystander, which must keep working
      timeout 60 "$V" okloop > "$here/.vkokloop" 2>&1 & bg=$!
      sleep 0.5; timeout 60 "$V" frag >/dev/null
      timeout 60 "$V" grow-queued; r=$?
      wait $bg || { cat "$here/.vkokloop"; echo "  bystander broke"; r=1; }
      grep okloop: "$here/.vkokloop"
      return $r ;;
    double)  # two hangs back to back
      timeout 60 "$H" frag & a=$!
      sleep 0.3; timeout 60 "$H" compute; r=$?
      wait $a || r=1; return $r ;;
  esac
}

# A hang run passes when the kernel ended every hang process's job (log line names it).
contained() {  # $1 = test output; every "pid=N" in it must have a kernel end line
  local pids pid ok=0
  pids=$(grep -vE '^(vk)?hang okloop:' <<<"$1" | grep -o 'pid=[0-9]*' | cut -d= -f2)  # bystander is not a hang
  [[ -n $pids ]] || return 1
  for pid in $pids; do
    journalctl -k --since "$since" -o cat \
      | grep -E "(recovered: ctx [0-9]+|hung submission of ctx [0-9]+) \((vk)?hang\[$pid\]\)" -q || ok=1
  done
  return $ok
}

faults() { journalctl -k --since "$since" -o cat | grep -c "G15: fault bank"; }

pass=0 fail=0 unreported=0
for c in "${cases[@]}"; do
  for i in $(seq "$N"); do
    f0=$(faults)
    out=$(one "$c" 2>&1); r=$?
    if failstopped; then
      echo "$c #$i: FAIL-STOP. Kernel log:" | tee -a "$log"
      journalctl -k --since "$since" -o short-monotonic | grep aurora | tail -60 >> "$log"
      echo "stopped; log: $log"; exit 1
    fi
    grep -qE "no reset reported to GL|no device loss reported" <<<"$out" && ((unreported++))
    if contained "$out"; then r=0; else r=1; out+=$'\n  FAIL: kernel did not end the hang'; fi
    [[ $c == frag-load && $out == *"background client broke"* ]] && r=1
    [[ $c == *-load && $c != frag-load && $out == *"bystander broke"* ]] && r=1
    (( $(faults) > f0 )) && { r=1; out+=$'\n  FAIL: GPU fault during the run (a failed client\'s job ran after its recovery?)'; }
    "$H" ok >/dev/null 2>&1 || { r=1; out+=$'\n  FAIL: GPU broken afterwards'; }
    if (( r == 0 )); then ((pass++)); s=PASS; else ((fail++)); s=FAIL; fi
    printf '%s #%d: %s\n%s\n' "$c" "$i" "$s" "$out" >> "$log"
    printf '%-10s #%-3d %s\n' "$c" "$i" "$s"
  done
done
echo "pass $pass fail $fail (hang runs the app was not told about: $unreported)" | tee -a "$log"
sudo cat "$stats" 2>/dev/null | grep -E "recoveries|failstops" | tee -a "$log"
echo "log: $log"
