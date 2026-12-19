#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT_DIR"

BIN="./build/cachelens"
CSV="results/benchmark_results.csv"

if [[ ! -x "$BIN" ]]; then
    echo "Building CacheLens..."
    make all
fi

echo "=== Step 1: Bit-exact kernel verification ==="
taskset -c 2 "$BIN" --verify

PARANOID=$(cat /proc/sys/kernel/perf_event_paranoid 2>/dev/null || echo "unknown")
if [[ "$PARANOID" -gt 1 ]] 2>/dev/null; then
    echo ""
    echo "NOTE: kernel.perf_event_paranoid=$PARANOID (> 1)."
    echo "RDTSCP cycles will be measured accurately, but hardware L1D/LLC perf counters"
    echo "require: sudo sysctl -w kernel.perf_event_paranoid=1"
    echo ""
fi

mkdir -p results
rm -f "$CSV"

echo "=== Step 2: Cache-hierarchy sweep pinned to P-Core CPU 2 (Intel Core Ultra 9 285H) ==="
echo "Sizes: 64x64 (L1d), 512x512 (L2), 1920x1080 (L3), 3840x2160 (4K DRAM), 7680x4320 (8K DRAM)"
echo ""

for spec in "64x64:11" "512x512:11" "1920x1080:11" "3840x2160:11" "7680x4320:5"; do
    size="${spec%%:*}"
    runs="${spec##*:}"
    echo "--- Sweeping $size ($runs timed runs + 1 warmup) ---"
    taskset -c 2 "$BIN" --bench --filter all --mode all --size "$size" --runs "$runs" --cpu 2 --csv "$CSV"
    echo ""
done

echo "=== Step 3: Generating plots with matplotlib ==="
python3 scripts/plot_results.py "$CSV"
echo "Done. CSV saved to $CSV and plots saved under results/."
