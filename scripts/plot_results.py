#!/usr/bin/env python3
"""
Generate CacheLens benchmark plots from results/benchmark_results.csv.
Annotated with Intel Core Ultra 9 285H P-core cache boundaries:
  - L1d: 48 KiB
  - L2 : 3 MiB
  - L3 : 24 MiB
"""

import csv
import os
import sys
from collections import defaultdict

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt


L1D_KB = 48.0
L2_KB = 3.0 * 1024.0
L3_KB = 24.0 * 1024.0

MODE_LABELS = {
    "naive_asm": "Naive ASM (scalar)",
    "tiled_simd_asm": "Tiled/SIMD ASM (AVX2)",
    "gcc_O3_c": "GCC -O3 C Reference",
}
MODE_COLORS = {
    "naive_asm": "#d62728",
    "tiled_simd_asm": "#1f77b4",
    "gcc_O3_c": "#2ca02c",
}
MODE_MARKERS = {
    "naive_asm": "o",
    "tiled_simd_asm": "s",
    "gcc_O3_c": "^",
}
FILTER_TITLES = {
    "grayscale": "Grayscale (ILP + AVX2)",
    "sobel": "Sobel 3x3 Edge (Cache Tiling + AVX2)",
    "box_blur": "Box Blur 3x3 (Separable + Cache Tiling)",
}


def load_rows(csv_path):
    rows = []
    with open(csv_path, "r", newline="") as f:
        reader = csv.DictReader(f)
        for r in reader:
            rows.append({
                "filter": r["filter"],
                "mode": r["mode"],
                "width": int(r["width"]),
                "height": int(r["height"]),
                "ws_kb": float(r["working_set_kb"]),
                "cpp": float(r["cycles_per_pixel"]),
                "l1d_miss_pct": float(r["l1d_miss_rate"]) * 100.0,
                "llc_miss_pct": float(r["llc_miss_rate"]) * 100.0,
                "speedup": float(r["speedup_vs_naive"]),
                "perf_avail": int(r["perf_available"]),
            })
    return rows


def add_cache_lines(ax):
    for kb, label, color in [
        (L1D_KB, "L1d (48 KiB)", "#555555"),
        (L2_KB, "L2 (3 MiB)", "#777777"),
        (L3_KB, "L3 (24 MiB)", "#999999"),
    ]:
        ax.axvline(kb, color=color, linestyle="--", linewidth=1.0, alpha=0.8)
        ax.text(
            kb * 1.08,
            0.94,
            label,
            transform=ax.get_xaxis_transform(),
            rotation=90,
            va="top",
            ha="left",
            fontsize=8,
            color="#333333",
        )


def plot_cycles_per_pixel(rows, out_dir):
    filters = ["grayscale", "sobel", "box_blur"]
    fig, axes = plt.subplots(1, 3, figsize=(16, 5), dpi=150)

    for ax, flt in zip(axes, filters):
        grouped = defaultdict(list)
        for r in rows:
            if r["filter"] == flt:
                grouped[r["mode"]].append(r)

        for mode in ["naive_asm", "gcc_O3_c", "tiled_simd_asm"]:
            pts = sorted(grouped.get(mode, []), key=lambda x: x["ws_kb"])
            if not pts:
                continue
            xs = [p["ws_kb"] for p in pts]
            ys = [p["cpp"] for p in pts]
            ax.plot(
                xs, ys,
                marker=MODE_MARKERS[mode],
                color=MODE_COLORS[mode],
                linewidth=2.0,
                label=MODE_LABELS[mode],
            )

        ax.set_xscale("log")
        ax.set_title(FILTER_TITLES.get(flt, flt), fontsize=11, fontweight="bold")
        ax.set_xlabel("Working Set Size (src + dst RGBA, KiB, log scale)")
        ax.set_ylabel("Median Cycles / Pixel")
        ax.grid(True, which="both", linestyle=":", alpha=0.5)
        add_cache_lines(ax)
        ax.legend(loc="lower right", fontsize=8)

    fig.suptitle(
        "CacheLens: Cycles/Pixel vs Working Set (Intel Core Ultra 9 285H, P-Core CPU 2)",
        fontsize=13,
        fontweight="bold",
    )
    fig.tight_layout(rect=[0, 0, 1, 0.94])
    fig.savefig(os.path.join(out_dir, "cycles_per_pixel_vs_size.png"))
    plt.close(fig)


def plot_miss_rates(rows, out_dir):
    if not any(r["perf_avail"] == 1 for r in rows):
        print("Skipping cache miss rate plot (perf_available == 0 in CSV; enable kernel.perf_event_paranoid=1).")
        return

    filters = ["grayscale", "sobel", "box_blur"]
    fig, axes = plt.subplots(2, 3, figsize=(16, 9), dpi=150)

    for col, flt in enumerate(filters):
        for row_idx, (metric, ylabel) in enumerate([
            ("l1d_miss_pct", "L1D Read Miss Rate (%)"),
            ("llc_miss_pct", "LLC Read Miss Rate (%)"),
        ]):
            ax = axes[row_idx][col]
            grouped = defaultdict(list)
            for r in rows:
                if r["filter"] == flt and r["perf_avail"] == 1:
                    grouped[r["mode"]].append(r)

            for mode in ["naive_asm", "gcc_O3_c", "tiled_simd_asm"]:
                pts = sorted(grouped.get(mode, []), key=lambda x: x["ws_kb"])
                if not pts:
                    continue
                ax.plot(
                    [p["ws_kb"] for p in pts],
                    [p[metric] for p in pts],
                    marker=MODE_MARKERS[mode],
                    color=MODE_COLORS[mode],
                    linewidth=2.0,
                    label=MODE_LABELS[mode],
                )

            ax.set_xscale("log")
            ax.set_title(f"{FILTER_TITLES[flt]}", fontsize=10, fontweight="bold")
            ax.set_xlabel("Working Set (KiB, log scale)")
            ax.set_ylabel(ylabel)
            ax.grid(True, which="both", linestyle=":", alpha=0.5)
            add_cache_lines(ax)
            ax.legend(loc="best", fontsize=8)

    fig.suptitle(
        "CacheLens: Hardware L1D & LLC Miss Rates vs Working Set (Core Ultra 9 285H)",
        fontsize=13,
        fontweight="bold",
    )
    fig.tight_layout(rect=[0, 0, 1, 0.95])
    fig.savefig(os.path.join(out_dir, "cache_miss_rate_vs_size.png"))
    plt.close(fig)


def plot_speedups(rows, out_dir):
    filters = ["grayscale", "sobel", "box_blur"]
    sizes = sorted({(r["width"], r["height"], r["ws_kb"]) for r in rows}, key=lambda x: x[2])
    size_labels = [f"{w}x{h}" for w, h, _ in sizes]

    fig, axes = plt.subplots(1, 3, figsize=(16, 5), dpi=150)
    x = list(range(len(sizes)))
    width = 0.35

    for ax, flt in zip(axes, filters):
        lookup = {(r["width"], r["height"], r["mode"]): r["speedup"] for r in rows if r["filter"] == flt}
        tiled_vals = [lookup.get((w, h, "tiled_simd_asm"), 0.0) for w, h, _ in sizes]
        cref_vals = [lookup.get((w, h, "gcc_O3_c"), 0.0) for w, h, _ in sizes]

        bars1 = ax.bar([i - width / 2 for i in x], tiled_vals, width, label="Tiled/SIMD ASM", color="#1f77b4")
        bars2 = ax.bar([i + width / 2 for i in x], cref_vals, width, label="GCC -O3 C", color="#2ca02c")

        for b in list(bars1) + list(bars2):
            h_val = b.get_height()
            if h_val > 0:
                ax.text(b.get_x() + b.get_width() / 2, h_val + 0.1, f"{h_val:.1f}x",
                        ha="center", va="bottom", fontsize=7.5)

        ax.axhline(1.0, color="#d62728", linestyle="--", linewidth=1.0, label="Naive ASM baseline (1.0x)")
        ax.set_xticks(x)
        ax.set_xticklabels(size_labels, rotation=20, ha="right", fontsize=8)
        ax.set_title(FILTER_TITLES[flt], fontsize=11, fontweight="bold")
        ax.set_ylabel("Speed-up over Naive ASM")
        ax.grid(True, axis="y", linestyle=":", alpha=0.5)
        ax.legend(loc="upper left", fontsize=8)

    fig.suptitle(
        "CacheLens: Speed-up Over Naive Column-Order Scalar ASM",
        fontsize=13,
        fontweight="bold",
    )
    fig.tight_layout(rect=[0, 0, 1, 0.94])
    fig.savefig(os.path.join(out_dir, "speedup_comparison.png"))
    plt.close(fig)


def main():
    csv_path = sys.argv[1] if len(sys.argv) > 1 else "results/benchmark_results.csv"
    if not os.path.exists(csv_path):
        print(f"CSV not found: {csv_path}")
        sys.exit(1)

    rows = load_rows(csv_path)
    if not rows:
        print("CSV is empty.")
        sys.exit(1)

    out_dir = os.path.dirname(csv_path) or "results"
    os.makedirs(out_dir, exist_ok=True)

    plot_cycles_per_pixel(rows, out_dir)
    plot_miss_rates(rows, out_dir)
    plot_speedups(rows, out_dir)
    print(f"Plots written to {out_dir}/")


if __name__ == "__main__":
    main()
