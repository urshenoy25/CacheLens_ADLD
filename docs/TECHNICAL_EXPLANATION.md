# CacheLens — Detailed Technical Explanation

This document explains every architectural decision, hardware customization, assembly kernel, C module, and benchmarking mechanism implemented in **CacheLens**.

---

## 1. Hardware-Driven Customization (Lenovo Yoga Pro 7 14IAH10)

Inspection of your system (`lscpu`, `/sys/devices/system/cpu/*/cache`, `/sys/devices/cpu_core/`) revealed a **3-tier hybrid Arrow Lake-H processor** (**Intel Core Ultra 9 285H**, 16 cores / 16 threads, no SMT):

| Cluster | Logical CPUs | Microarchitecture | Max Clock | L1d (per core) | L2 Cache | L3 (LLC) |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **P-Cores** | `cpu0`–`cpu5` (6 cores) | Lion Cove | 5.4 GHz | **48 KiB** | **3 MiB** (private) | **24 MiB** (shared) |
| **E-Cores** | `cpu6`–`cpu13` (8 cores) | Skymont | 4.5 GHz | 32 KiB | 4 MiB / 4-core cluster | 24 MiB (shared) |
| **LP E-Cores** | `cpu14`–`cpu15` (2 cores) | Skymont LP | 2.5 GHz | 32 KiB | 2 MiB (shared) | **None** |

### Why This Matters in Code
1. **Mandatory P-Core Pinning (`CPU 2`)**:
   If Linux migrates a benchmark thread from a 5.4 GHz P-core to a 2.5 GHz LP E-core (`cpu14`/`cpu15`), the thread loses 54% of its peak clock, drops from 48 KiB to 32 KiB L1d, and **loses the entire 24 MiB L3 cache**. Both `src/bench.c` (`sched_setaffinity`) and `scripts/run_benchmarks.sh` (`taskset -c 2`) pin runs to **CPU 2** (P-core).
2. **Hybrid PMU Routing in `src/bench.c`**:
   On Linux 7.0 + Arrow Lake, `/sys/devices/cpu_core/type` reports PMU type `4`. `src/bench.c` detects the pinned CPU's cluster and encodes `(uint64_t)pmu_type << 32` into `perf_event_attr.config` for `PERF_TYPE_HARDWARE` and `PERF_TYPE_HW_CACHE` so hardware counters bind cleanly to the `cpu_core` PMU (with fallback to generic config if needed).
3. **Cache-Boundary Test Resolutions**:
   With 32-bit RGBA (`4 bytes/pixel`, total `src + dst = 8 bytes/pixel`):
   - `64×64` = `32 KiB` → fits inside **48 KiB L1d**
   - `512×512` = `2 MiB` → overflows L1d, fits inside **3 MiB L2**
   - `1920×1080` = `15.82 MiB` → overflows L2, fits inside **24 MiB L3 (LLC)**
   - `3840×2160` (4K) = `63.28 MiB` → overflows **24 MiB L3** → hits DRAM
   - `7680×4320` (8K) = `253.13 MiB` → deep DRAM streaming (fits easily in your **32.0 GiB RAM**)
4. **256-Bit AVX2 Vectorization**:
   CPU flags confirm `sse2`, `ssse3`, `sse4_1`, `sse4_2`, `avx`, `avx2`, `fma`, `bmi2`, and `rdtscp`. All optimized kernels use **256-bit AVX2 (`ymm`)** registers.

---

## 2. System V AMD64 ABI, Stack Frames & Addressing Modes

Every assembly kernel in `asm/` exposes the identical C-callable signature defined in `include/cachelens.h`:

```c
uint64_t kernel(const uint8_t *src, uint8_t *dst, int width, int height, int stride);
```

### Register Mapping (System V AMD64 ABI)
- `rdi` = `src` pointer (64-byte aligned RGBA buffer)
- `rsi` = `dst` pointer (64-byte aligned RGBA buffer)
- `edx` = `width` (pixels, sign-extended via `movsxd`)
- `ecx` = `height` (rows, sign-extended via `movsxd`)
- `r8d` = `stride` (bytes per row, padded to a 64-byte cache-line multiple)
- `rax` = return value (`width * height` processed pixels, or `0` on invalid dimensions)

### Stack Frame Discipline & Alignment
1. **Standard Prologue/Epilogue**:
   Every kernel saves `rbp`, sets `mov rbp, rsp`, and pushes all callee-saved registers used (`rbx`, `r12`, `r13`, `r14`, `r15`).
2. **16-Byte & 64-Byte Alignment**:
   - In `gray_naive.asm`, `gray_simd.asm`: `push rbp` + 5 callee-saved pushes = 48 bytes (+ 8-byte return address = 56 bytes), followed by `sub rsp, 8` = 64 bytes → `rsp % 16 == 0`.
   - In `sobel_tiled.asm` and `blur_tiled.asm`, local L1d tile scratch buffers are allocated on the stack and aligned with `and rsp, -64` so every row of the scratch array starts on a **64-byte cache line** (allowing aligned `vmovdqa` stores/loads). The epilogue restores `lea rsp, [rbp - 40]` before popping `r15..rbx, rbp`.
3. **`vzeroupper`**:
   Every AVX2 kernel executes `vzeroupper` before returning so the C/GTK3 caller suffers zero AVX-to-SSE state transition stalls.

### x86-64 Addressing Modes
- **Base + Index × Scale + Displacement**:
  Used directly in pixel loops, e.g. `[r10 + rcx*4 + 0]` (Red), `[r10 + rcx*4 + 1]` (Green), `[r10 + rcx*4 + 2]` (Blue), `[r10 + rcx*4 + 3]` (Alpha), and `[r10 + rcx*8 + 32]` for 16-bit/channel horizontal sums in `blur_tiled.asm`.
- **RIP-Relative Addressing (`default rel`)**:
  All `.rodata` SIMD constants (`gray_weights`, `sobel_rgb_dup`, `blur_div9_magic`, etc.) are 32-byte aligned and loaded via `[rel symbol]`, making all ELF64 objects fully Position-Independent Executable (PIE) compatible on Ubuntu 26.04.

---

## 3. Assembly Kernels: Separating ILP from Cache Locality

### 3.1 Grayscale (`asm/gray_naive.asm` vs `asm/gray_simd.asm`)
- **Formula**: `Y = (77*R + 150*G + 29*B) >> 8`, Alpha preserved.
- **Why both traverse in row order**:
  Grayscale is a pure 1-to-1 streaming operation. Keeping both kernels in row order ensures their **L1D/LLC cache miss rates remain nearly identical**, isolating the speed-up due to **SIMD + ILP** alone.
- **How `gray_simd.asm` works (4× unrolled AVX2, 32 pixels / 128 bytes per loop)**:
  1. Loads 4 independent 32-byte vectors (`ymm0`, `ymm3`, `ymm6`, `ymm9` — 8 pixels each).
  2. Unpacks `uint8 → uint16` (`vpunpcklbw`/`vpunpckhbw`) into low/high pairs.
  3. Computes `77R + 150G` and `29B + 0A` in parallel via `vpmaddwd` (no overflow since `77+150+29 = 256` and all inputs are `0..255`).
  4. Sums the two partial products per pixel in linear pixel order using `vphaddd`.
  5. Shifts right by 8 (`vpsrld 8`), replicates `Y` into `[Y, Y, Y, 0]` (`vpshufb`), and ORs back the original Alpha byte (`vpand` + `vpor`).
  6. Handles `< 32`-pixel remainders with an 8-pixel AVX2 tail and scalar tail.

### 3.2 Sobel 3×3 Edge Detection (`asm/sobel_naive.asm` vs `asm/sobel_tiled.asm`)
- **Formula**: Luminance `L = (77R + 150G + 29B) >> 8`, `Gx = -p00 + p02 - 2p10 + 2p12 - p20 + p22`, `Gy = -p00 - 2p01 - p02 + p20 + 2p21 + p22`, `mag = min(255, |Gx| + |Gy|)`. 1-pixel border outputs `[0, 0, 0, A]`.
- **Why `sobel_naive.asm` is slow**:
  Outer loop iterates over `x` (columns), inner loop over `y` (rows). Each step jumps `stride` bytes (`15,360 B` at 4K, `30,720 B` at 8K), touching a brand-new cache line for 1 pixel and evicting adjacent columns before `x+1` runs. It also recomputes luminance 8 times per interior pixel.
- **How `sobel_tiled.asm` fixes both**:
  1. Tiles the interior `[1..width-2] × [1..height-2]` in **64×64 blocks**.
  2. **Pass A**: Converts the `(th+2)×(tw+2)` RGBA patch sequentially in row order via AVX2 into a 64-byte-aligned stack buffer `luma[66][80]` (**5,280 bytes**). Total active tile working set (`~17 KiB src + 5.2 KiB luma + 16 KiB dst ≈ 38 KiB`) fits inside the P-core's **48 KiB L1d**.
  3. **Pass B**: Reads `luma` rows `r-1, r, r+1` from L1d and computes 16 pixels at a time in `int16` AVX2 (`vpmovzxbw`, `vpsubw`, `vpsllw 1`, `vpabsw`, `vpackuswb` unsigned saturation clamp to 255). For full 64-pixel tiles, the `SOBEL_16PX` macro is unrolled **4×** (entire 64-pixel tile row per step).
  4. **Border pass**: Sets RGB=0 while preserving Alpha along the 1-pixel image perimeter.

### 3.3 Box Blur 3×3 (`asm/blur_naive.asm` vs `asm/blur_tiled.asm`)
- **Formula**: 3×3 RGB average (`sum / 9`), Alpha preserved; 1-pixel border copied from `src`.
- **Why `blur_naive.asm` is slow**:
  Column-major strided traversal plus 9×4 = 36 byte loads and three `div` instructions per pixel.
- **How `blur_tiled.asm` cuts memory traffic AND arithmetic**:
  1. Tiles the interior in **64×64 blocks**.
  2. **Pass 1 (Horizontal)**: Sequentially loads rows `ty-1 .. ty+th` and computes 3-tap horizontal sums `P[c-1] + P[c] + P[c+1]` (`uint16` per channel) using 4× unrolled AVX2 (`vpmovzxbw` + `vpaddw`), storing into a 64-byte-aligned stack buffer `hsum[66][64][4]` (**33,792 bytes ≈ 33 KiB**, fits inside **48 KiB L1d**).
  3. **Pass 2 (Vertical)**: Sums 3 rows of `hsum` directly from L1d (`vpaddw`) and performs **exact integer division by 9 without `div`** using `vpmulhuw` by magic constant `7282`:
     `floor((s * 7282) / 65536) == floor(s / 9)` is verified **100% exact** for every `0 <= s <= 2295`.
  4. Packs `uint16 → uint8` (`vpackuswb`), fixes AVX2 cross-lane qword ordering in one instruction (`vpermq ..., 0xD8`), blends original Alpha, and stores 32 pixels (128 bytes) per 4× unrolled iteration.

---

## 4. C Modules & Instrumentation Architecture

- **`include/cachelens.h`**: Shared types, hardware constants (`CL_DEFAULT_PIN_CORE=2`, `48 KiB / 3 MiB / 24 MiB`), and System V ABI declarations.
- **`src/image_io.c`**: Uses `stb_image.h` and `stb_image_write.h` to load/save PNG/JPG into **64-byte-aligned** RGBA buffers (`aligned_alloc(64, ...)` with stride padded to a 64-byte multiple). Includes deterministic synthetic pattern generation (`cl_image_generate_pattern`) and byte-exact verification (`cl_image_compare_exact`).
- **`src/ref_c.c`**: Clean C11 implementations (`gray_c_ref`, `sobel_c_ref`, `blur_c_ref`) compiled with `gcc -O3 -mavx2 -mfma`. Serves both as the **bit-exact correctness oracle** and as the **GCC `-O3` compiler auto-vectorization benchmark target**.
- **`asm/rdtsc.asm` + `src/bench.c`**:
  - Warm-up run (1×) followed by `N = 11` timed runs; median selected after `qsort`.
  - Timing brackets: `LFENCE; RDTSC` (`rdtsc_start`) before the kernel, `RDTSCP; LFENCE` (`rdtscp_end`) after the kernel so out-of-order execution on Lion Cove cannot reorder kernel instructions across the boundary.
  - `perf_event_open` opens per-run counters for instructions, L1D read accesses/misses, and LLC read accesses/misses on the `cpu_core` PMU, gracefully degrading with an actionable message if `kernel.perf_event_paranoid > 1`.
- **`src/log.c`**: Appends timestamped CSV telemetry rows to `results/benchmark_results.csv`.
- **`src/gui.c` & `src/main.c`**:
  - GUI mode (`./build/cachelens`): GTK3 side-by-side Before/After viewer, filter selector, live `Naive ASM` / `Tiled/SIMD ASM` / `GCC -O3 C` toggle, resolution presets (`64×64` up to `8K`), PNG/JPG open & save, and live telemetry panel.
  - CLI mode (`--verify`, `--bench`): Scriptable verification and sweeps.

---

## 5. Verification, Audit & Plotting Scripts (`scripts/`)

- **`scripts/run_benchmarks.sh`**: Runs `--verify`, then sweeps `64×64`, `512×512`, `1920×1080`, `3840×2160`, and `7680×4320` pinned to P-core `cpu2` and invokes `plot_results.py`.
- **`scripts/plot_results.py`**: Generates `cycles_per_pixel_vs_size.png`, `cache_miss_rate_vs_size.png`, and `speedup_comparison.png` with vertical boundary markers at **48 KiB (L1d)**, **3 MiB (L2)**, and **24 MiB (L3)**.
- **`scripts/verify_cachegrind.sh`**: Runs `valgrind --tool=cachegrind` configured with `--D1=49152,12,64 --LL=25165824,12,64` to cross-check hardware `perf` trends.
- **`scripts/inspect_disasm.sh`**: Runs `objdump -d -M intel` on `build/c_ref_c.o` and `build/asm_*.o` into `results/disassembly_comparison.txt`.
