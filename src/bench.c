#define _GNU_SOURCE
#include "cachelens.h"

#include <errno.h>
#include <linux/perf_event.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

typedef struct {
    uint64_t cycles;
    double   wall_ms;
    uint64_t instructions;
    uint64_t l1d_loads;
    uint64_t l1d_misses;
    uint64_t llc_loads;
    uint64_t llc_misses;
} run_sample_t;

static int cmp_sample_cycles(const void *a, const void *b) {
    const run_sample_t *sa = (const run_sample_t *)a;
    const run_sample_t *sb = (const run_sample_t *)b;
    if (sa->cycles < sb->cycles) return -1;
    if (sa->cycles > sb->cycles) return 1;
    return 0;
}

const char *cl_filter_name(cl_filter_t filter) {
    switch (filter) {
        case CL_FILTER_GRAYSCALE: return "grayscale";
        case CL_FILTER_SOBEL:     return "sobel";
        case CL_FILTER_BLUR:      return "box_blur";
        default:                  return "unknown";
    }
}

const char *cl_mode_name(cl_mode_t mode) {
    switch (mode) {
        case CL_MODE_NAIVE: return "naive_asm";
        case CL_MODE_TILED: return "tiled_simd_asm";
        case CL_MODE_C_REF: return "gcc_O3_c";
        default:            return "unknown";
    }
}

const char *cl_classify_cache_tier(int width, int height) {
    uint64_t ws_bytes = (uint64_t)width * (uint64_t)height * 8ULL; /* src + dst RGBA */
    if (ws_bytes <= CL_PCORE_L1D_BYTES) {
        return "L1d (<=48 KiB)";
    } else if (ws_bytes <= CL_PCORE_L2_BYTES) {
        return "L2 (<=3 MiB)";
    } else if (ws_bytes <= CL_LLC_BYTES) {
        return "L3 / LLC (<=24 MiB)";
    }
    return "DRAM (>24 MiB LLC)";
}

cl_kernel_fn cl_select_kernel(cl_filter_t filter, cl_mode_t mode) {
    switch (filter) {
        case CL_FILTER_GRAYSCALE:
            if (mode == CL_MODE_NAIVE) return gray_naive;
            if (mode == CL_MODE_TILED) return gray_simd;
            return gray_c_ref;
        case CL_FILTER_SOBEL:
            if (mode == CL_MODE_NAIVE) return sobel_naive;
            if (mode == CL_MODE_TILED) return sobel_tiled;
            return sobel_c_ref;
        case CL_FILTER_BLUR:
            if (mode == CL_MODE_NAIVE) return blur_naive;
            if (mode == CL_MODE_TILED) return blur_tiled;
            return blur_c_ref;
        default:
            return NULL;
    }
}

int cl_pin_to_cpu(int cpu_id) {
    if (cpu_id < 0) {
        return -1;
    }
    cpu_set_t cpuset;
    CPU_ZERO(&cpuset);
    CPU_SET(cpu_id, &cpuset);
    if (sched_setaffinity(0, sizeof(cpuset), &cpuset) != 0) {
        return -1;
    }
    return 0;
}

static int read_sysfs_int(const char *path) {
    FILE *fp = fopen(path, "r");
    if (!fp) return -1;
    int val = -1;
    if (fscanf(fp, "%d", &val) != 1) val = -1;
    fclose(fp);
    return val;
}

static int detect_pmu_type_for_cpu(int cpu_id) {
    /* On Intel Core Ultra 9 285H: CPUs 0-5 are P-cores (cpu_core), 6-13 are E-cores (cpu_atom) */
    if (cpu_id >= 0 && cpu_id <= 5) {
        int t = read_sysfs_int("/sys/devices/cpu_core/type");
        if (t > 0) return t;
    } else if (cpu_id >= 6) {
        int t = read_sysfs_int("/sys/devices/cpu_atom/type");
        if (t > 0) return t;
    }
    return -1;
}

static long sys_perf_event_open(struct perf_event_attr *hw_event, pid_t pid,
                                int cpu, int group_fd, unsigned long flags) {
    return syscall(__NR_perf_event_open, hw_event, pid, cpu, group_fd, flags);
}

static int open_perf_counter(uint32_t type, uint64_t config, int pmu_type, int group_fd) {
    struct perf_event_attr pe;
    memset(&pe, 0, sizeof(pe));
    pe.type = type;
    pe.size = sizeof(pe);
    pe.disabled = 1;
    pe.exclude_kernel = 1;
    pe.exclude_hv = 1;

    /* Try hybrid PMU extended type encoding first (bits 32..63) */
    if (pmu_type > 0) {
        pe.config = config | ((uint64_t)pmu_type << 32);
        long fd = sys_perf_event_open(&pe, 0, -1, group_fd, 0);
        if (fd >= 0) {
            return (int)fd;
        }
    }

    pe.config = config;
    long fd = sys_perf_event_open(&pe, 0, -1, group_fd, 0);
    return (fd >= 0) ? (int)fd : -1;
}

static uint64_t read_perf_fd(int fd) {
    if (fd < 0) return 0;
    uint64_t val = 0;
    if (read(fd, &val, sizeof(val)) != sizeof(val)) {
        return 0;
    }
    return val;
}

static uint64_t make_hw_cache_cfg(uint64_t cache_id, uint64_t op_id, uint64_t result_id) {
    return cache_id | (op_id << 8) | (result_id << 16);
}

int cl_bench_run(cl_filter_t filter, cl_mode_t mode,
                 const cl_image_t *src, cl_image_t *dst,
                 int runs, int pin_cpu, cl_bench_result_t *out) {
    if (!src || !dst || !src->data || !dst->data || !out) {
        return -1;
    }
    if (src->width != dst->width || src->height != dst->height) {
        return -1;
    }

    cl_kernel_fn fn = cl_select_kernel(filter, mode);
    if (!fn) {
        return -1;
    }

    if (runs <= 0) {
        runs = CL_DEFAULT_BENCH_RUNS;
    }

    memset(out, 0, sizeof(*out));
    out->filter = filter;
    out->mode = mode;
    out->width = src->width;
    out->height = src->height;
    out->runs = runs;
    out->pinned_cpu = pin_cpu;
    out->cache_tier = cl_classify_cache_tier(src->width, src->height);

    if (pin_cpu >= 0) {
        if (cl_pin_to_cpu(pin_cpu) != 0) {
            out->pinned_cpu = sched_getcpu();
        }
    } else {
        out->pinned_cpu = sched_getcpu();
    }

    int pmu_type = detect_pmu_type_for_cpu(out->pinned_cpu);

    /* Open perf counters independently so unsupported LLC/L1 counters do not fail others */
    int fd_instr = open_perf_counter(PERF_TYPE_HARDWARE, PERF_COUNT_HW_INSTRUCTIONS, pmu_type, -1);
    int fd_l1_ld = open_perf_counter(
        PERF_TYPE_HW_CACHE,
        make_hw_cache_cfg(PERF_COUNT_HW_CACHE_L1D, PERF_COUNT_HW_CACHE_OP_READ, PERF_COUNT_HW_CACHE_RESULT_ACCESS),
        pmu_type, -1);
    int fd_l1_ms = open_perf_counter(
        PERF_TYPE_HW_CACHE,
        make_hw_cache_cfg(PERF_COUNT_HW_CACHE_L1D, PERF_COUNT_HW_CACHE_OP_READ, PERF_COUNT_HW_CACHE_RESULT_MISS),
        pmu_type, -1);
    int fd_ll_ld = open_perf_counter(
        PERF_TYPE_HW_CACHE,
        make_hw_cache_cfg(PERF_COUNT_HW_CACHE_LL, PERF_COUNT_HW_CACHE_OP_READ, PERF_COUNT_HW_CACHE_RESULT_ACCESS),
        pmu_type, -1);
    int fd_ll_ms = open_perf_counter(
        PERF_TYPE_HW_CACHE,
        make_hw_cache_cfg(PERF_COUNT_HW_CACHE_LL, PERF_COUNT_HW_CACHE_OP_READ, PERF_COUNT_HW_CACHE_RESULT_MISS),
        pmu_type, -1);

    int fds[5] = { fd_instr, fd_l1_ld, fd_l1_ms, fd_ll_ld, fd_ll_ms };
    int any_perf = (fd_instr >= 0 || fd_l1_ms >= 0 || fd_ll_ms >= 0);

    if (any_perf) {
        out->perf_available = 1;
        snprintf(out->perf_status, sizeof(out->perf_status),
                 "HW PMU active (cpu%d, type=%d)", out->pinned_cpu, pmu_type);
    } else {
        int paranoid = read_sysfs_int("/proc/sys/kernel/perf_event_paranoid");
        out->perf_available = 0;
        snprintf(out->perf_status, sizeof(out->perf_status),
                 "perf unavailable (paranoid=%d; run: sudo sysctl -w kernel.perf_event_paranoid=1)",
                 paranoid);
    }

    run_sample_t *samples = (run_sample_t *)calloc((size_t)runs, sizeof(run_sample_t));
    if (!samples) {
        for (int i = 0; i < 5; i++) if (fds[i] >= 0) close(fds[i]);
        return -1;
    }

    /* Warm-up run (discarded from statistics) */
    (void)fn(src->data, dst->data, src->width, src->height, src->stride);

    for (int r = 0; r < runs; r++) {
        for (int i = 0; i < 5; i++) {
            if (fds[i] >= 0) {
                ioctl(fds[i], PERF_EVENT_IOC_RESET, 0);
                ioctl(fds[i], PERF_EVENT_IOC_ENABLE, 0);
            }
        }

        struct timespec t0, t1;
        clock_gettime(CLOCK_MONOTONIC, &t0);
        uint64_t c0 = rdtsc_start();

        (void)fn(src->data, dst->data, src->width, src->height, src->stride);

        uint64_t c1 = rdtscp_end();
        clock_gettime(CLOCK_MONOTONIC, &t1);

        for (int i = 0; i < 5; i++) {
            if (fds[i] >= 0) {
                ioctl(fds[i], PERF_EVENT_IOC_DISABLE, 0);
            }
        }

        samples[r].cycles = (c1 >= c0) ? (c1 - c0) : 0;
        samples[r].wall_ms = ((double)(t1.tv_sec - t0.tv_sec) * 1e3) +
                             ((double)(t1.tv_nsec - t0.tv_nsec) * 1e-6);
        samples[r].instructions = read_perf_fd(fd_instr);
        samples[r].l1d_loads    = read_perf_fd(fd_l1_ld);
        samples[r].l1d_misses   = read_perf_fd(fd_l1_ms);
        samples[r].llc_loads    = read_perf_fd(fd_ll_ld);
        samples[r].llc_misses   = read_perf_fd(fd_ll_ms);
    }

    for (int i = 0; i < 5; i++) {
        if (fds[i] >= 0) close(fds[i]);
    }

    qsort(samples, (size_t)runs, sizeof(run_sample_t), cmp_sample_cycles);

    const run_sample_t *med = &samples[runs / 2];
    double total_pixels = (double)src->width * (double)src->height;

    out->min_cycles       = samples[0].cycles;
    out->max_cycles       = samples[runs - 1].cycles;
    out->median_cycles    = med->cycles;
    out->cycles_per_pixel = total_pixels > 0.0 ? ((double)med->cycles / total_pixels) : 0.0;
    out->wall_ms          = med->wall_ms;

    out->instructions     = med->instructions;
    out->ipc              = (med->cycles > 0 && med->instructions > 0)
                                ? ((double)med->instructions / (double)med->cycles)
                                : 0.0;

    out->l1d_loads        = med->l1d_loads;
    out->l1d_misses       = med->l1d_misses;
    out->l1d_miss_rate    = (med->l1d_loads > 0)
                                ? ((double)med->l1d_misses / (double)med->l1d_loads)
                                : 0.0;

    out->llc_loads        = med->llc_loads;
    out->llc_misses       = med->llc_misses;
    out->llc_miss_rate    = (med->llc_loads > 0)
                                ? ((double)med->llc_misses / (double)med->llc_loads)
                                : 0.0;
    out->speedup_vs_naive = 1.0;

    free(samples);
    return 0;
}

int cl_verify_all_kernels(int verbose) {
    const int widths[]  = { 17, 63, 64, 137, 512 };
    const int heights[] = { 15, 63, 64, 91,  512 };
    const int n_sizes = 5;
    int failures = 0;

    for (int s = 0; s < n_sizes; s++) {
        int w = widths[s];
        int h = heights[s];
        cl_image_t src, ref, out_naive, out_tiled;

        if (cl_image_generate_pattern(&src, w, h) != 0 ||
            cl_image_alloc(&ref, w, h) != 0 ||
            cl_image_alloc(&out_naive, w, h) != 0 ||
            cl_image_alloc(&out_tiled, w, h) != 0) {
            fprintf(stderr, "Verification allocation failed for %dx%d\n", w, h);
            return -1;
        }

        for (int f = 0; f < CL_FILTER_COUNT; f++) {
            cl_filter_t filt = (cl_filter_t)f;
            cl_kernel_fn fn_ref   = cl_select_kernel(filt, CL_MODE_C_REF);
            cl_kernel_fn fn_naive = cl_select_kernel(filt, CL_MODE_NAIVE);
            cl_kernel_fn fn_tiled = cl_select_kernel(filt, CL_MODE_TILED);

            fn_ref(src.data, ref.data, w, h, src.stride);
            fn_naive(src.data, out_naive.data, w, h, src.stride);
            fn_tiled(src.data, out_tiled.data, w, h, src.stride);

            int fx = 0, fy = 0, fc = 0;
            int cmp_n = cl_image_compare_exact(&ref, &out_naive, &fx, &fy, &fc);
            if (cmp_n != 0) {
                fprintf(stderr, "FAIL: %s naive_asm vs c_ref at %dx%d (x=%d,y=%d,ch=%d)\n",
                        cl_filter_name(filt), w, h, fx, fy, fc);
                failures++;
            } else if (verbose) {
                printf("PASS: %-10s %-14s %4dx%-4d exact match\n",
                       cl_filter_name(filt), "naive_asm", w, h);
            }

            int cmp_t = cl_image_compare_exact(&ref, &out_tiled, &fx, &fy, &fc);
            if (cmp_t != 0) {
                fprintf(stderr, "FAIL: %s tiled_simd_asm vs c_ref at %dx%d (x=%d,y=%d,ch=%d)\n",
                        cl_filter_name(filt), w, h, fx, fy, fc);
                failures++;
            } else if (verbose) {
                printf("PASS: %-10s %-14s %4dx%-4d exact match\n",
                       cl_filter_name(filt), "tiled_simd_asm", w, h);
            }
        }

        cl_image_free(&src);
        cl_image_free(&ref);
        cl_image_free(&out_naive);
        cl_image_free(&out_tiled);
    }

    return failures;
}
