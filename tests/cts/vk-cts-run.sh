#!/bin/bash
# Run a Vulkan CTS case list in parallel against a chosen driver, resuming after crashes.
#
# Usage: vk-cts-run.sh NAME CASELIST [JOBS]
#   NAME      output folder name under ~/Work/aurora-gpu/cts-results/
#   CASELIST  file with one dEQP-VK test name per line
#   JOBS      parallel deqp-vk processes (default 6)
# Environment passes through: VK_DRIVER_FILES (dev driver), HK_G15_QUALIFY, etc.
# Output: results.txt ("<status> <test>" per line) and summary.txt in the output folder.
set -u
NAME=$1 LIST=$2 JOBS=${3:-6}
BUILD=${CTS_BUILD:-$HOME/Work/aurora-gpu/vk-cts-build}/external/vulkancts/modules/vulkan
OUT=${CTS_RESULTS:-$HOME/Work/aurora-gpu/cts-results}/$NAME
mkdir -p "$OUT/chunks" && rm -f "$OUT"/chunks/* "$OUT"/results.txt
grep -E '^dEQP-VK\.' "$LIST" | split -n r/"$JOBS" - "$OUT/chunks/list."

run_chunk() {
	local list=$1 todo=$1.todo res=$1.res
	cp "$list" "$todo"; : > "$res"
	while [ -s "$todo" ]; do
		(cd "$BUILD" && timeout 600 ./deqp-vk --deqp-caselist-file="$todo" \
			--deqp-log-images=disable --deqp-log-shader-sources=disable \
			--deqp-log-filename="$list.qpa" --deqp-surface-type=pbuffer 2>&1) |
			awk '/^Test case .dEQP-VK/ { name=$3; gsub(/[\047.]+$/, "", name); gsub(/^\047/, "", name) }
			     /^  [A-Z][A-Za-z]+ \(/ {
			       if (name != "") { print $1, name; name="" } }
			     END { if (name != "") print "Crash", name }' >> "$res"
		# Drop every case that has a result; if none progressed, stop.
		local before after
		before=$(wc -l < "$todo")
		grep -vxFf <(awk '{print $2}' "$res") "$todo" > "$todo.new"; mv "$todo.new" "$todo"
		after=$(wc -l < "$todo")
		[ "$after" -lt "$before" ] || { sed 's/^/Missing /' "$todo" >> "$res"; break; }
	done
}
export -f run_chunk
export BUILD
ls "$OUT"/chunks/list.* | grep -vE '\.(todo|res|qpa)' | xargs -P "$JOBS" -I{} bash -c 'run_chunk {}'
cat "$OUT"/chunks/*.res | sort -k2 > "$OUT/results.txt"
{ echo "$NAME  $(date '+%F %T')  HK_G15_QUALIFY=${HK_G15_QUALIFY-}  driver=${VK_DRIVER_FILES:-system}"
  awk '{print $1}' "$OUT/results.txt" | sort | uniq -c | sort -rn
  echo "-- not passing:"; grep -vE '^(Pass|NotSupported|QualityWarning|CompatibilityWarning) ' "$OUT/results.txt" | head -50
} > "$OUT/summary.txt"
cat "$OUT/summary.txt"
