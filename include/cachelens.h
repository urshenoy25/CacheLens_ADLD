#ifndef CACHELENS_H
#define CACHELENS_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Hardware profile customized for Lenovo Yoga Pro 7 14IAH10
 * CPU: Intel Core Ultra 9 285H (Arrow Lake-H)
 *   - P-cores (CPUs 0-5): Lion Cove, 48 KiB L1d, 3 MiB L2, 24 MiB shared L3
 *   - E-cores (CPUs 6-13): Skymont, 32 KiB L1d, 4 MiB L2/cluster, 24 MiB L3
 *   - LP-E cores (CPUs 14-15): Skymont LP, 32 KiB L1d, 2 MiB L2, NO L3
 */
#define CL_TARGET_CPU_NAME      "Intel Core Ultra 9 285H (Arrow Lake-H)"
#define CL_DEFAULT_PIN_CORE     2           /* P-core 2 (5.4 GHz max, 48K L1d, 3M L2, 24M L3) */
#define CL_PCORE_L1D_BYTES      (48ULL * 1024ULL)
#define CL_PCORE_L2_BYTES       (3ULL * 1024ULL * 1024ULL)
#define CL_LLC_BYTES            (24ULL * 1024ULL * 1024ULL)
#define CL_CACHE_LINE_BYTES     64
#define CL_TILE_SIZE            64          /* 64x64 tile: 16 KiB RGBA input fits in 48 KiB L1d */
#define CL_DEFAULT_BENCH_RUNS   11          /* 1 warm-up + 11 timed runs, median reported */

typedef enum {
    CL_FILTER_GRAYSCALE = 0,
    CL_FILTER_SOBEL     = 1,
    CL_FILTER_BLUR      = 2,
    CL_FILTER_COUNT     = 3
} cl_filter_t;

typedef enum {
    CL_MODE_NAIVE = 0,
    CL_MODE_TILED = 1,
    CL_MODE_C_REF = 2,
    CL_MODE_COUNT = 3
} cl_mode_t;

typedef struct {
    uint8_t *data;      /* 64-byte aligned 32-bit RGBA buffer (R,G,B,A byte order) */
    int      width;
    int      height;
    int      stride;    /* Bytes per row (64-byte aligned for whole cache lines) */
    size_t   size_bytes;
} cl_image_t;

typedef struct {
    cl_filter_t filter;
    cl_mode_t   mode;
    int         width;
    int         height;
    int         runs;
    int         pinned_cpu;

    uint64_t    median_cycles;
    uint64_t    min_cycles;
    uint64_t    max_cycles;
    double      cycles_per_pixel;
    double      wall_ms;

    uint64_t    instructions;
    double      ipc;

    uint64_t    l1d_loads;
    uint64_t    l1d_misses;
    double      l1d_miss_rate;

    uint64_t    llc_loads;
    uint64_t    llc_misses;
    double      llc_miss_rate;

    int         perf_available;
    double      speedup_vs_naive;
    const char *cache_tier;
    char        perf_status[128];
} cl_bench_result_t;

typedef uint64_t (*cl_kernel_fn)(const uint8_t *src, uint8_t *dst,
                                 int width, int height, int stride);

/* Assembly timing helpers (asm/rdtsc.asm) */
uint64_t rdtsc_start(void);
uint64_t rdtscp_end(void);

/* Assembly image kernels (System V AMD64 ABI: rdi, rsi, edx, ecx, r8d -> rax) */
uint64_t gray_naive(const uint8_t *src, uint8_t *dst, int width, int height, int stride);
uint64_t gray_simd(const uint8_t *src, uint8_t *dst, int width, int height, int stride);
uint64_t sobel_naive(const uint8_t *src, uint8_t *dst, int width, int height, int stride);
uint64_t sobel_tiled(const uint8_t *src, uint8_t *dst, int width, int height, int stride);
uint64_t blur_naive(const uint8_t *src, uint8_t *dst, int width, int height, int stride);
uint64_t blur_tiled(const uint8_t *src, uint8_t *dst, int width, int height, int stride);

/* GCC -O3 C reference implementations (src/ref_c.c) */
uint64_t gray_c_ref(const uint8_t *src, uint8_t *dst, int width, int height, int stride);
uint64_t sobel_c_ref(const uint8_t *src, uint8_t *dst, int width, int height, int stride);
uint64_t blur_c_ref(const uint8_t *src, uint8_t *dst, int width, int height, int stride);

/* Image I/O & synthetic test patterns (src/image_io.c) */
int  cl_image_alloc(cl_image_t *img, int width, int height);
void cl_image_free(cl_image_t *img);
int  cl_image_load(const char *path, cl_image_t *out);
int  cl_image_save(const char *path, const cl_image_t *img);
int  cl_image_generate_pattern(cl_image_t *out, int width, int height);
int  cl_image_compare_exact(const cl_image_t *a, const cl_image_t *b,
                            int *first_x, int *first_y, int *first_ch);

/* Benchmark harness & hardware detection (src/bench.c) */
const char *cl_filter_name(cl_filter_t filter);
const char *cl_mode_name(cl_mode_t mode);
const char *cl_classify_cache_tier(int width, int height);
cl_kernel_fn cl_select_kernel(cl_filter_t filter, cl_mode_t mode);
int  cl_pin_to_cpu(int cpu_id);
int  cl_bench_run(cl_filter_t filter, cl_mode_t mode,
                  const cl_image_t *src, cl_image_t *dst,
                  int runs, int pin_cpu, cl_bench_result_t *out);
int  cl_verify_all_kernels(int verbose);

/* CSV logger (src/log.c) */
int  cl_log_csv(const char *csv_path, const cl_bench_result_t *res);

/* GTK3 GUI (src/gui.c) */
int  cl_gui_run(int argc, char **argv, const char *initial_image_path);

#ifdef __cplusplus
}
#endif

#endif /* CACHELENS_H */
