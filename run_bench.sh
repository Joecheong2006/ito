#!/usr/bin/env bash
# Full ito benchmark run on macOS.  Usage: ./run_bench.sh
set -euo pipefail

B=./build/bench/bin/ito_bench   # adjust to your Release binary
REST=120                        # seconds between groups (fanless Air: don't shorten)
MACHINE=mac

# Keep the Mac awake (no display/idle/system sleep) for the whole run.
if [[ -z "${ITO_CAFFEINATED:-}" ]]; then
  ITO_CAFFEINATED=1 exec caffeinate -dims "$0" "$@"
fi

[[ -x "$B" ]] || { echo "No binary at $B"; exit 1; }

# Refuse to run anything but a Release build (main() prints the warning).
if "$B" --benchmark_list_tests 2>&1 >/dev/null | grep -q "WARNING: ito_bench"; then
  echo "ito_bench is not a Release build. Rebuild first."; exit 1
fi

if pmset -g batt | grep -q "AC Power"; then
  POWER=ac
else
  echo "On battery. Plug in first."; exit 1
fi

OUT="results/${MACHINE}_$(date +%Y%m%d_%H%M)"
mkdir -p "$OUT"

OPTS=(--benchmark_repetitions=5
      --benchmark_report_aggregates_only=true
      --benchmark_out_format=json
      "--benchmark_context=machine=$MACHINE,power=$POWER")

names=(serial parallel chunk uneven scaling jobs)
filters=('BM_(Serial|SerialLambda|ItersSerial)/'
         'BM_(ItersParallel|ParallelForIndex|ParallelForRange)/'
         'BM_ChunkSweep/'
         'BM_Uneven/'
         'BM_Scaling/'
         'BM_(ThreadPerJob|Async|PoolSubmit|PoolEnqueue)')

echo "Close other apps and leave the machine idle. Results -> $OUT"
for i in "${!names[@]}"; do
  n=${names[$i]}
  echo "== [$((i+1))/${#names[@]}] $n  $(date +%H:%M:%S)"
  "$B" "--benchmark_filter=${filters[$i]}" "${OPTS[@]}" "--benchmark_out=$OUT/$n.json"
  if (( i < ${#names[@]} - 1 )); then
    echo "resting ${REST}s"; sleep "$REST"
  fi
done
echo "Done: $OUT"
