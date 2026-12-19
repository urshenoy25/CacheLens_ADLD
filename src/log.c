#include "cachelens.h"

#include <errno.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

static void ensure_parent_dir(const char *path) {
    char buf[512];
    size_t i = 0;
    for (; path[i] && i < sizeof(buf) - 1; i++) {
        buf[i] = path[i];
        if (path[i] == '/' && i > 0) {
            buf[i] = '\0';
            (void)mkdir(buf, 0755);
            buf[i] = '/';
        }
    }
}

int cl_log_csv(const char *csv_path, const cl_bench_result_t *res) {
    if (!csv_path || !res) {
        return -1;
    }

    ensure_parent_dir(csv_path);

    int needs_header = 0;
    struct stat st;
    if (stat(csv_path, &st) != 0 || st.st_size == 0) {
        needs_header = 1;
    }

    FILE *fp = fopen(csv_path, "a");
    if (!fp) {
        fprintf(stderr, "Failed to open CSV '%s': %s\n", csv_path, strerror(errno));
        return -1;
    }

    if (needs_header) {
        fprintf(fp,
                "timestamp,cpu_id,filter,mode,width,height,pixels,working_set_kb,"
                "cache_tier,runs,median_cycles,min_cycles,max_cycles,cycles_per_pixel,"
                "wall_ms,instructions,ipc,l1d_loads,l1d_misses,l1d_miss_rate,"
                "llc_loads,llc_misses,llc_miss_rate,speedup_vs_naive,perf_available\n");
    }

    char ts[32];
    time_t now = time(NULL);
    struct tm tm_now;
    localtime_r(&now, &tm_now);
    strftime(ts, sizeof(ts), "%Y-%m-%dT%H:%M:%S", &tm_now);

    uint64_t pixels = (uint64_t)res->width * (uint64_t)res->height;
    /* Total working set = src RGBA + dst RGBA */
    double ws_kb = ((double)pixels * 8.0) / 1024.0;

    fprintf(fp,
            "%s,%d,%s,%s,%d,%d,%llu,%.2f,%s,%d,%llu,%llu,%llu,%.4f,%.4f,"
            "%llu,%.4f,%llu,%llu,%.6f,%llu,%llu,%.6f,%.4f,%d\n",
            ts,
            res->pinned_cpu,
            cl_filter_name(res->filter),
            cl_mode_name(res->mode),
            res->width,
            res->height,
            (unsigned long long)pixels,
            ws_kb,
            res->cache_tier ? res->cache_tier : "Unknown",
            res->runs,
            (unsigned long long)res->median_cycles,
            (unsigned long long)res->min_cycles,
            (unsigned long long)res->max_cycles,
            res->cycles_per_pixel,
            res->wall_ms,
            (unsigned long long)res->instructions,
            res->ipc,
            (unsigned long long)res->l1d_loads,
            (unsigned long long)res->l1d_misses,
            res->l1d_miss_rate,
            (unsigned long long)res->llc_loads,
            (unsigned long long)res->llc_misses,
            res->llc_miss_rate,
            res->speedup_vs_naive,
            res->perf_available);

    fclose(fp);
    return 0;
}
