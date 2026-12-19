# CacheLens: Cache-Aware Image Processing & Benchmark Suite in x86-64 Assembly

**CacheLens** is an ADLD PBL project demonstrating how memory access order, cache tiling, SIMD vectorization (AVX2), and instruction-level parallelism (ILP) affect image processing performance on modern x86-64 processors.

Customized for **Lenovo Yoga Pro 7 14IAH10 — Intel Core Ultra 9 285H (Arrow Lake-H, 32 GiB RAM, Ubuntu 26.04.1 LTS)**:
- **P-Core Pinning (`CPU 2`)**: Lion Cove (`48 KiB L1d`, `3 MiB L2`, `24 MiB shared L3`), avoiding migration to Skymont E-cores or L3-less LP E-cores.
- **3 Filters × 3 Implementations**: Grayscale, Sobel 3×3 Edge Detection, and Box Blur 3×3 in:
  1. `naive_asm` (NASM scalar; Sobel & Blur traverse column-by-column)
  2. `tiled_simd_asm` (NASM 64×64 cache-tiled, separable Blur, 4× unrolled 256-bit AVX2)
  3. `gcc_O3_c` (C reference oracle & `gcc -O3 -mavx2` comparison baseline)
- **Dual Interface**: Interactive **GTK3 GUI** + scriptable **CLI benchmark & verification suite**.
- **Hardware Telemetry**: `LFENCE; RDTSC` / `RDTSCP; LFENCE` cycle counts + hybrid PMU `perf_event_open` counters (`instructions`, `L1D`, `LLC` misses).

---

## Quick Start

### 1. Install Missing Dependencies & Enable Perf Counters
`gcc`, `make`, `gtk+-3.0`, `gdb`, `objdump`, `perf`, and `python3-matplotlib` are already installed. Install `nasm` and `valgrind`, and allow user-space hardware counters:

```bash
sudo apt update && sudo apt install -y nasm valgrind
sudo sysctl -w kernel.perf_event_paranoid=1
```

*(Optional for lowest jitter during benchmarks:)*
```bash
sudo cpupower frequency-set -g performance 2>/dev/null || true
```

### 2. Build & Verify Bit-Exact Output
```bash
make all
make verify
```

### 3. Launch the GTK3 GUI
```bash
taskset -c 2 ./build/cachelens
```

### 4. Run Full Cache-Hierarchy Benchmark Sweep & Generate Graphs
```bash
make bench
```
Outputs:
- `results/benchmark_results.csv`
- `results/cycles_per_pixel_vs_size.png`
- `results/cache_miss_rate_vs_size.png`
- `results/speedup_comparison.png`

### 5. Cross-Check with Cachegrind & Inspect Disassembly
```bash
make cachegrind
make disasm
```

---

## Project Layout

- `include/cachelens.h`, `include/stb_image.h`, `include/stb_image_write.h` — Shared ABI/hardware profile & single-header image I/O
- `asm/` — Hand-written x86-64 NASM kernels (`rdtsc.asm`, `gray_naive.asm`, `gray_simd.asm`, `sobel_naive.asm`, `sobel_tiled.asm`, `blur_naive.asm`, `blur_tiled.asm`)
- `src/` — C controller, GTK3 GUI, benchmark harness, CSV logger, and `-O3` C reference (`main.c`, `gui.c`, `image_io.c`, `bench.c`, `log.c`, `ref_c.c`)
- `scripts/` — Benchmark sweep, `matplotlib` plotter, Valgrind Cachegrind script, and `objdump` disassembly audit
- `docs/PROJECT_WORKFLOW.md` — Hardware-customized phase-by-phase workflow
- `docs/TECHNICAL_EXPLANATION.md` — Deep-dive technical documentation covering ABI, stack frames, addressing modes, ILP, AVX2, and cache math
