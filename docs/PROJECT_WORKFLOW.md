# CacheLens — Project Workflow (Customized for Lenovo Yoga Pro 7 14IAH10)

## 1. Target Hardware & OS Profile

All kernel parameters, cache-boundary test sizes, thread-pinning targets, and `perf_event_open` PMU configurations in this project are customized for your exact laptop configuration:

| Parameter | Measured Laptop Specification | Impact on CacheLens Design |
| :--- | :--- | :--- |
| **Model** | Lenovo Yoga Pro 7 14IAH10 | Thermal/power-aware benchmarking via P-core pinning & performance governor |
| **CPU** | Intel Core Ultra 9 285H (Arrow Lake-H, 16 cores / 16 threads, no SMT) | Hybrid 3-tier topology (6 P-cores + 8 E-cores + 2 LP E-cores) |
| **P-cores (`cpu0`–`cpu5`)** | Lion Cove, up to 5.4 GHz, **48 KiB L1d**, **3 MiB L2**, **24 MiB L3 (LLC)** | `taskset -c 2` & `sched_setaffinity()` pin all runs to **CPU 2** (P-core) |
| **E-cores (`cpu6`–`cpu13`)** | Skymont, up to 4.5 GHz, **32 KiB L1d**, **4 MiB L2 / cluster**, **24 MiB L3** | Used for optional P-core vs E-core architectural comparison |
| **LP E-cores (`cpu14`–`cpu15`)** | Skymont LP, up to 2.5 GHz, **32 KiB L1d**, **2 MiB L2**, **No L3** | Must NOT be scheduled on during benchmarks (pinning prevents migration) |
| **ISA Extensions** | SSE2, SSSE3, SSE4.1, SSE4.2, AVX, **AVX2**, FMA, BMI2, **RDTSCP** | Optimized kernels use **256-bit AVX2** (`ymm`) + 4× unrolling + `RDTSCP`/`LFENCE` |
| **RAM** | 32.0 GiB | Easily holds 8K RGBA buffers (`7680×4320×4` = 126.56 MiB src + 126.56 MiB dst) |
| **OS & Kernel** | Ubuntu 26.04.1 LTS (64-bit), Linux `7.0.0-48-generic`, Wayland / GNOME 50 | GTK3 works natively via Wayland/XWayland; requires `perf_event_paranoid <= 1` for HW counters |
| **Toolchain Status** | `gcc` 15.2.0, `make` 4.4.1, `gtk+-3.0` 3.24.52, `gdb` 17.1, `objdump` 2.46, `perf` 7.0.14, `python3` 3.14.4 (`matplotlib` 3.10.7) | `nasm` and `valgrind` must be installed (`sudo apt install -y nasm valgrind`) |

---

## 2. Cache-Boundary Calibration (285H P-Core Hierarchy)

For 32-bit RGBA buffers (`4 bytes/pixel`, total `src + dst = 8 bytes/pixel`):

| Test Resolution | Pixels | Single Buffer Size | Total (`src + dst`) | Cache Residency on P-Core (CPU 2) |
| :--- | :--- | :--- | :--- | :--- |
| **64 × 64** (Tile / L1 check) | 4,096 | 16 KiB | 32 KiB | **Fits inside 48 KiB L1d** |
| **512 × 512** | 262,144 | 1.00 MiB | 2.00 MiB | Overflows L1d (48 KiB), **fits in 3 MiB L2** |
| **1920 × 1080** (1080p) | 2,073,600 | 7.91 MiB | 15.82 MiB | Overflows L2 (3 MiB), **fits in 24 MiB L3 (LLC)** |
| **3840 × 2160** (4K) | 8,294,400 | 31.64 MiB | 63.28 MiB | **Overflows 24 MiB L3 (LLC)** → DRAM |
| **7680 × 4320** (8K) | 33,177,600 | 126.56 MiB | 253.13 MiB | Deep DRAM streaming benchmark |

Why **64 × 64** tiling fits cleanly:
- One 64×64 RGBA tile of input = `64 × 64 × 4 = 16 KiB`.
- Even with Sobel's 1-pixel halo (`66 × 66 × 4 = 17.0 KiB`) + output tile (`16 KiB`), the active working set is `~33 KiB`, fitting safely inside the **48 KiB L1d** of CPU 2 (with room left for stack variables and code).
- For separable 3×3 Box Blur, the intermediate horizontal-sum scratch buffer (`64 × 66 × 8 bytes` for 4× uint16 sums/pixel) is `~33.8 KiB` → fits in L1d / stays hot across the vertical pass!

---

## 3. End-to-End Project Workflow

### Phase 1: Environment & Project Scaffold
1. Install missing packages (`nasm`, `valgrind`) and enable user-space perf counters (`kernel.perf_event_paranoid=1`).
2. Vendor `stb_image.h` and `stb_image_write.h` into `include/`.
3. Establish directory layout (`include/`, `src/`, `asm/`, `scripts/`, `results/`, `docs/`) and unified `Makefile`.

### Phase 2: C Reference & Correctness Oracle (`src/ref_c.c`, `src/image_io.c`)
1. Implement 64-byte aligned RGBA image loading/saving and deterministic synthetic image generation (patterns with sharp edges, gradients, and high-frequency detail for Sobel/Blur).
2. Implement clean `-O3` C reference functions for Grayscale, Sobel 3×3, and Box Blur 3×3.
3. Add a byte-for-byte verification runner (`--verify`) ensuring every NASM kernel (naive and tiled/SIMD) matches the C reference exactly.

### Phase 3: x86-64 NASM Assembly Kernels (`asm/`)
All kernels obey the **System V AMD64 ABI**:
- Arguments: `rdi = src`, `rsi = dst`, `edx = width`, `ecx = height`, `r8d = stride` (bytes per row).
- Return value: `rax = processed pixel count` (or `0` on invalid dimensions).
- Standard stack frame (`push rbp; mov rbp, rsp`), callee-saved registers (`rbx, r12–r15`) preserved, 16-byte stack alignment maintained.
1. `rdtsc.asm`: `rdtsc_start()` (`LFENCE; RDTSC`) and `rdtscp_end()` (`RDTSCP; LFENCE`).
2. `gray_naive.asm` & `gray_simd.asm`: Streaming scalar vs 4× unrolled AVX2 (`vpmovzxbw` / `vpmaddwd` / `vpackusdw` / `vpackuswb` for exact `(77R + 150G + 29B) >> 8`). Isolates **ILP + SIMD** from cache effects.
3. `sobel_naive.asm` & `sobel_tiled.asm`: Column-major strided scalar vs 64×64 row-tiled, 4× unrolled SSE2/AVX2 Sobel 3×3 (`|Gx| + |Gy|` clamped to 255). Demonstrates **L1/L2/L3 cache locality + SIMD**.
4. `blur_naive.asm` & `blur_tiled.asm`: Column-major strided scalar vs 64×64 tiled separable horizontal-then-vertical 3×3 Box Blur (exact integer sum + multiply-shift `/9`). Demonstrates **algorithmic reduction + cache tiling**.

### Phase 4: Benchmark Harness, Hybrid PMU Instrumentation & CSV Logger (`src/bench.c`, `src/log.c`)
1. Pin execution to **P-core CPU 2** via `sched_setaffinity()`.
2. Configure `perf_event_open()` for hybrid Intel Arrow Lake `cpu_core` PMU (`type=4` / `PERF_TYPE_HW_CACHE` with `cpu_core` extended type): L1D read loads & misses, LLC read loads & misses, cycles, instructions. Gracefully degrade with clear warning if `perf_event_paranoid > 1`.
3. Execute 1 warm-up run + `N = 11` timed runs; take the **median** cycle count and counter values.
4. Append structured rows to `results/benchmark_results.csv`.

### Phase 5: GTK3 GUI + CLI Benchmark Controller (`src/main.c`, `src/gui.c`)
1. Build a responsive GTK3 interface displaying:
   - Image loader (PNG/JPG) + quick-generate buttons for `512×512`, `1080p`, `4K`, `8K`
   - Filter selector (`Grayscale`, `Sobel Edge`, `Box Blur 3×3`)
   - Live mode toggle (`Naive ASM` vs `Tiled/SIMD ASM` vs `GCC -O3 C`)
   - Side-by-side Before / After scaled image previews + Save Output button
   - Live Benchmark Results panel: Total Cycles, Cycles/Pixel, IPC, L1D Misses & Miss Rate, LLC Misses & Miss Rate, Speed-up over Naive, and Cache Residency Tier indicator (`L1d / L2 / L3 / DRAM`).
2. Provide `--bench` CLI mode for automated sweeps across all filters, modes, and resolutions.

### Phase 6: Verification, Disassembly Audit & Visualization (`scripts/`)
1. Run `cachelens --verify` to prove bit-exact output across all kernels.
2. Run `scripts/run_benchmarks.sh` under `taskset -c 2` (and `performance` governor) to populate `results/benchmark_results.csv`.
3. Run `scripts/verify_cachegrind.sh` (`valgrind --tool=cachegrind`) to cross-validate `perf` miss trends.
4. Run `scripts/inspect_disasm.sh` (`objdump -d -M intel`) to compare hand-written NASM against `gcc -O3`.
5. Run `scripts/plot_results.py` to generate graphs showing cycles/pixel, miss rate step-ups at 48 KiB / 3 MiB / 24 MiB, and ASM vs GCC `-O3` speed-ups.
