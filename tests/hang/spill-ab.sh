#!/bin/bash
# A/B of the Mesa 0002 G15C cluster spill and the groups-mode indirect launch, same machine,
# same boot. Variants (all but "sys" are the dev build of the same 0001+0002 code plus the
# DEV-ONLY switches): sys = installed driver, dev = dev default, nospill = HK_DEV_NO_SPILL=1,
# helperind = HK_DEV_NO_GROUPS_INDIRECT=1, neither = both switches. Interleaved rounds after a
# warm-up so DVFS ramps hit every variant alike. Output: one line per workload and variant,
# median over rounds of the per-run median us/dispatch (wall and GPU).
set -u
here=$(cd "$(dirname "$0")" && pwd)
B=$here/vkdispatchbench
DEV=${DEV_ICD:-$HOME/Work/aurora-gpu/mesa-dev-build/src/asahi/vulkan/asahi_devenv_icd.aarch64.json}
ROUNDS=${ROUNDS:-5}
N=${N:-2000}
out=$here/spillab-$(date +%m%d-%H%M)
mkdir -p "$out"
unset HK_G15_QUALIFY

run() {  # variant mode n g l barrier
	local v=$1; shift
	case $v in
	sys) env -u VK_DRIVER_FILES "$B" "$@" 9 ;;
	dev) VK_DRIVER_FILES=$DEV "$B" "$@" 9 ;;
	nospill) VK_DRIVER_FILES=$DEV HK_DEV_NO_SPILL=1 "$B" "$@" 9 ;;
	helperind) VK_DRIVER_FILES=$DEV HK_DEV_NO_GROUPS_INDIRECT=1 "$B" "$@" 9 ;;
	neither) VK_DRIVER_FILES=$DEV HK_DEV_NO_SPILL=1 HK_DEV_NO_GROUPS_INDIRECT=1 "$B" "$@" 9 ;;
	esac
}

workloads=(
	"direct $N 1 64 1"
	"direct $N 1 64 0"
	"direct $N 16 64 1"
	"direct $N 64 64 1"
	"indirect $N 1 64 1"
	"indirect $N 16 64 1"
	"indirect $N 64 64 1"
)
variants_for() { case $1 in indirect*) echo "sys dev nospill helperind neither" ;; *) echo "sys dev nospill" ;; esac; }

echo "warm-up"; VKI_SHADER=spin "$here/vkindirect" direct 54000 1 1 64 1 1 >/dev/null
for r in $(seq "$ROUNDS"); do
	for wl in "${workloads[@]}"; do
		for v in $(variants_for "$wl"); do
			line=$(run $v $wl) || { echo "FAIL r$r [$v] $wl: $line"; exit 1; }
			echo "$r|$v|$wl|$line" >> "$out/raw.txt"
		done
	done
	echo "round $r done"
done
python3 -I - "$out/raw.txt" <<'EOF' | tee "$out/summary.txt"
import sys, re, statistics
rows = {}
for l in open(sys.argv[1]):
    r, v, wl, line = l.rstrip("\n").split("|", 3)
    w = re.search(r"= +([0-9.]+) us/dispatch", line); g = re.search(r"gpu median .*?= +([0-9.]+) us/dispatch", line)
    rows.setdefault((wl, v), []).append((float(w.group(1)), float(g.group(1)) if g else None))
order = ["sys", "dev", "nospill", "helperind", "neither"]
cur = None
for (wl, v) in sorted(rows, key=lambda k: (k[0], order.index(k[1]))):
    if wl != cur:
        print(f"\n{wl}"); cur = wl
    ws = [x[0] for x in rows[(wl, v)]]; gs = [x[1] for x in rows[(wl, v)] if x[1] is not None]
    gm = statistics.median(gs) if gs else float("nan")
    print(f"  {v:10s} wall {statistics.median(ws):7.3f} us/dispatch (range {min(ws):.3f}-{max(ws):.3f})   gpu {gm:7.3f} us/dispatch")
EOF
echo "results: $out"
