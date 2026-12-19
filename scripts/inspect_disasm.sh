#!/usr/bin/env bash
set -euo pipefail

ROOT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT_DIR"

mkdir -p results
OUT="results/disassembly_comparison.txt"

if [[ ! -f build/c_ref_c.o ]]; then
    make c-check
fi

{
    echo "CacheLens Disassembly Audit: GCC -O3 vs Hand-Written NASM (Intel syntax)"
    echo "========================================================================"
    echo ""
    echo "### 1. GCC -O3 C Reference (build/c_ref_c.o) ###"
    objdump -d -M intel build/c_ref_c.o
    for obj in build/asm_*.o; do
        if [[ -f "$obj" ]]; then
            echo ""
            echo "### 2. NASM Kernel ($obj) ###"
            objdump -d -M intel "$obj"
        fi
    done
} > "$OUT"

echo "Disassembly saved to $OUT"
