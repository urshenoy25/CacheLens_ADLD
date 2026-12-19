#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT_DIR"

if ! command -v valgrind >/dev/null 2>&1; then
    echo "ERROR: valgrind is not installed. Run: sudo apt install -y nasm valgrind"
    exit 1
fi

BIN="./build/cachelens"
OUT="results/cachegrind_summary.txt"
mkdir -p results

if [[ ! -x "$BIN" ]]; then
    make all
fi

echo "CacheLens Valgrind Cachegrind Verification (Simulated P-Core: 48K L1d, 24M LL)" > "$OUT"
echo "================================================================================" >> "$OUT"

for size in "512x512" "1920x1080"; do
    for filter in "gray" "sobel" "blur"; do
        for mode in "naive" "tiled"; do
            echo "Running cachegrind: $filter / $mode @ $size ..."
            cg_file="/tmp/cachegrind_${filter}_${mode}_${size}.out"
            valgrind --tool=cachegrind \
                --I1=32768,8,64 \
                --D1=49152,12,64 \
                --LL=25165824,12,64 \
                --cachegrind-out-file="$cg_file" \
                "$BIN" --bench --filter "$filter" --mode "$mode" --size "$size" --runs 1 --no-csv >/dev/null 2>&1
            echo "" >> "$OUT"
            echo ">>> $filter | $mode | $size" >> "$OUT"
            cg_annotate "$cg_file" | head -n 30 >> "$OUT"
            rm -f "$cg_file"
        done
    done
done

echo "Cachegrind summary saved to $OUT"
