#include "cachelens.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_usage(const char *prog) {
    printf(
        "CacheLens — Cache-Aware Image Processing & Benchmark Suite (%s)\n\n"
        "Usage:\n"
        "  %s [image.png|jpg]                 Launch GTK3 GUI\n"
        "  %s --verify                        Verify bit-exact match of all ASM kernels vs GCC -O3 C\n"
        "  %s --bench [options]               Run CLI benchmark mode\n\n"
        "CLI Benchmark Options:\n"
        "  --filter <gray|sobel|blur|all>     Filter to run (default: all)\n"
        "  --mode   <naive|tiled|c|all>       Kernel variant (default: all)\n"
        "  --size   <WxH>                     Generate synthetic pattern of WxH (default: 512x512)\n"
        "  --input  <path>                    Load PNG/JPG instead of synthetic image\n"
        "  --output <path>                    Save last processed image to PNG/JPG\n"
        "  --runs   <N>                       Timed iterations after 1 warm-up (default: %d)\n"
        "  --cpu    <id>                      Pin thread to logical CPU (default: %d = P-core)\n"
        "  --csv    <path>                    Append results to CSV (default: results/benchmark_results.csv)\n"
        "  --no-csv                           Do not write CSV\n",
        CL_TARGET_CPU_NAME, prog, prog, prog,
        CL_DEFAULT_BENCH_RUNS, CL_DEFAULT_PIN_CORE
    );
}

static int parse_filter(const char *s, cl_filter_t *out, int *run_all) {
    *run_all = 0;
    if (strcmp(s, "all") == 0) { *run_all = 1; return 0; }
    if (strcmp(s, "gray") == 0 || strcmp(s, "grayscale") == 0) { *out = CL_FILTER_GRAYSCALE; return 0; }
    if (strcmp(s, "sobel") == 0) { *out = CL_FILTER_SOBEL; return 0; }
    if (strcmp(s, "blur") == 0 || strcmp(s, "box_blur") == 0) { *out = CL_FILTER_BLUR; return 0; }
    return -1;
}

static int parse_mode(const char *s, cl_mode_t *out, int *run_all) {
    *run_all = 0;
    if (strcmp(s, "all") == 0) { *run_all = 1; return 0; }
    if (strcmp(s, "naive") == 0) { *out = CL_MODE_NAIVE; return 0; }
    if (strcmp(s, "tiled") == 0 || strcmp(s, "simd") == 0) { *out = CL_MODE_TILED; return 0; }
    if (strcmp(s, "c") == 0 || strcmp(s, "ref") == 0) { *out = CL_MODE_C_REF; return 0; }
    return -1;
}

static void print_result_row(const cl_bench_result_t *r) {
    printf("%-10s | %-14s | %4dx%-4d | %-20s | %11llu cyc | %6.3f c/px | %6.2fx | IPC %5.2f | L1D %5.2f%% | LLC %5.2f%%\n",
           cl_filter_name(r->filter),
           cl_mode_name(r->mode),
           r->width, r->height,
           r->cache_tier,
           (unsigned long long)r->median_cycles,
           r->cycles_per_pixel,
           r->speedup_vs_naive,
           r->ipc,
           r->l1d_miss_rate * 100.0,
           r->llc_miss_rate * 100.0);
}

int main(int argc, char **argv) {
    int bench_mode = 0;
    int verify_mode = 0;
    cl_filter_t filter = CL_FILTER_GRAYSCALE;
    cl_mode_t mode = CL_MODE_NAIVE;
    int all_filters = 1;
    int all_modes = 1;
    int width = 512, height = 512;
    int runs = CL_DEFAULT_BENCH_RUNS;
    int pin_cpu = CL_DEFAULT_PIN_CORE;
    int write_csv = 1;
    const char *input_path = NULL;
    const char *output_path = NULL;
    const char *csv_path = "results/benchmark_results.csv";

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--help") == 0 || strcmp(argv[i], "-h") == 0) {
            print_usage(argv[0]);
            return 0;
        } else if (strcmp(argv[i], "--verify") == 0) {
            verify_mode = 1;
        } else if (strcmp(argv[i], "--bench") == 0) {
            bench_mode = 1;
        } else if (strcmp(argv[i], "--filter") == 0 && i + 1 < argc) {
            if (parse_filter(argv[++i], &filter, &all_filters) != 0) {
                fprintf(stderr, "Unknown filter: %s\n", argv[i]);
                return 1;
            }
        } else if (strcmp(argv[i], "--mode") == 0 && i + 1 < argc) {
            if (parse_mode(argv[++i], &mode, &all_modes) != 0) {
                fprintf(stderr, "Unknown mode: %s\n", argv[i]);
                return 1;
            }
        } else if (strcmp(argv[i], "--size") == 0 && i + 1 < argc) {
            if (sscanf(argv[++i], "%dx%d", &width, &height) != 2 || width <= 0 || height <= 0) {
                fprintf(stderr, "Invalid --size format (use WxH): %s\n", argv[i]);
                return 1;
            }
        } else if (strcmp(argv[i], "--input") == 0 && i + 1 < argc) {
            input_path = argv[++i];
        } else if (strcmp(argv[i], "--output") == 0 && i + 1 < argc) {
            output_path = argv[++i];
        } else if (strcmp(argv[i], "--runs") == 0 && i + 1 < argc) {
            runs = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--cpu") == 0 && i + 1 < argc) {
            pin_cpu = atoi(argv[++i]);
        } else if (strcmp(argv[i], "--csv") == 0 && i + 1 < argc) {
            csv_path = argv[++i];
        } else if (strcmp(argv[i], "--no-csv") == 0) {
            write_csv = 0;
        } else if (argv[i][0] != '-' && !input_path) {
            input_path = argv[i];
        } else {
            fprintf(stderr, "Unrecognized argument: %s\n", argv[i]);
            print_usage(argv[0]);
            return 1;
        }
    }

    if (verify_mode) {
        printf("Verifying all x86-64 NASM kernels against GCC -O3 C reference...\n");
        int failures = cl_verify_all_kernels(1);
        if (failures == 0) {
            printf("ALL KERNEL VERIFICATIONS PASSED (bit-exact RGBA output).\n");
            return 0;
        }
        fprintf(stderr, "VERIFICATION FAILED (%d mismatches).\n", failures);
        return 1;
    }

    if (!bench_mode) {
        return cl_gui_run(argc, argv, input_path);
    }

    cl_image_t src, dst;
    if (input_path) {
        if (cl_image_load(input_path, &src) != 0) {
            fprintf(stderr, "Failed to load input image: %s\n", input_path);
            return 1;
        }
    } else {
        if (cl_image_generate_pattern(&src, width, height) != 0) {
            fprintf(stderr, "Failed to allocate synthetic image %dx%d\n", width, height);
            return 1;
        }
    }

    if (cl_image_alloc(&dst, src.width, src.height) != 0) {
        fprintf(stderr, "Failed to allocate destination image %dx%d\n", src.width, src.height);
        cl_image_free(&src);
        return 1;
    }

    printf("CacheLens CLI Benchmark | CPU=%s | Pinned=cpu%d | Size=%dx%d | Runs=%d\n",
           CL_TARGET_CPU_NAME, pin_cpu, src.width, src.height, runs);
    printf("-------------------------------------------------------------------------------------------------------------------------------\n");

    int f_start = all_filters ? 0 : (int)filter;
    int f_end   = all_filters ? (CL_FILTER_COUNT - 1) : (int)filter;
    int m_start = all_modes ? 0 : (int)mode;
    int m_end   = all_modes ? (CL_MODE_COUNT - 1) : (int)mode;

    int printed_perf_note = 0;

    for (int f = f_start; f <= f_end; f++) {
        uint64_t naive_cycles = 0;
        for (int m = m_start; m <= m_end; m++) {
            cl_bench_result_t res;
            if (cl_bench_run((cl_filter_t)f, (cl_mode_t)m, &src, &dst,
                             runs, pin_cpu, &res) != 0) {
                fprintf(stderr, "Benchmark failed for %s / %s\n",
                        cl_filter_name((cl_filter_t)f), cl_mode_name((cl_mode_t)m));
                continue;
            }
            if (!printed_perf_note) {
                printf("Telemetry: %s\n\n", res.perf_status);
                printed_perf_note = 1;
            }
            if (m == CL_MODE_NAIVE) {
                naive_cycles = res.median_cycles;
                res.speedup_vs_naive = 1.0;
            } else if (naive_cycles > 0 && res.median_cycles > 0) {
                res.speedup_vs_naive = (double)naive_cycles / (double)res.median_cycles;
            }

            print_result_row(&res);

            if (write_csv) {
                (void)cl_log_csv(csv_path, &res);
            }
        }
    }

    if (output_path) {
        if (cl_image_save(output_path, &dst) == 0) {
            printf("\nSaved output image to %s\n", output_path);
        } else {
            fprintf(stderr, "\nFailed to save output image to %s\n", output_path);
        }
    }

    cl_image_free(&src);
    cl_image_free(&dst);
    return 0;
}
