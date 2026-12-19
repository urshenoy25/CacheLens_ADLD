#!/usr/bin/env python3
"""Prepare composite high-DPI figures tailored to the RVCE A2 poster layout."""

from pathlib import Path
import matplotlib.pyplot as plt
import matplotlib.patches as patches
from PIL import Image

ROOT = Path(__file__).resolve().parent.parent
ASSETS = Path(__file__).resolve().parent / "assets"
ASSETS.mkdir(parents=True, exist_ok=True)


def make_methodology_composite():
    """
    Target slot: inner_w (~7.65 in) x meth_h (9.75 in), aspect ~0.785.
    Stacks:
      1. System Architecture diagram (report/figures/architecture_diagram.png)
      2. Kernel Optimization & Memory Access Pattern diagram (drawn cleanly)
      3. Cache Hierarchy vs Working Set diagram (report/figures/cache_hierarchy_285h.png)
    """
    fig = plt.figure(figsize=(7.65, 9.75), dpi=220, facecolor="white")

    # Top: architecture_diagram.png
    ax_arch = fig.add_axes([0.01, 0.62, 0.98, 0.37])
    arch_img = Image.open(ROOT / "report/figures/architecture_diagram.png")
    ax_arch.imshow(arch_img)
    ax_arch.axis("off")

    # Middle: Kernel Access & Optimization Pipeline
    ax_mid = fig.add_axes([0.02, 0.33, 0.96, 0.27])
    ax_mid.set_xlim(0, 10)
    ax_mid.set_ylim(0, 4.2)
    ax_mid.axis("off")

    ax_mid.text(
        5.0, 3.98,
        "Kernel Execution & Cache-Optimization Strategy (x86-64 NASM)",
        ha="center", va="top", fontsize=10.5, fontweight="bold", color="#1B365D"
    )

    # Left box: Naive Scalar ASM
    naive_box = patches.FancyBboxPatch(
        (0.15, 0.25), 4.55, 3.35,
        boxstyle="round,pad=0.12,rounding_size=0.15",
        facecolor="#FFF4F2", edgecolor="#C0392B", linewidth=1.4
    )
    ax_mid.add_patch(naive_box)
    ax_mid.text(2.42, 3.38, "1. Naive Scalar ASM (*_naive.asm)",
                ha="center", va="top", fontsize=9.2, fontweight="bold", color="#922B21")
    naive_lines = [
        "• Column-major outer loop (x), row inner loop (y)",
        "• Stride = width × 4 B (up to 30.7 KiB/step at 8K)",
        "• Evicts 64 B cache lines before reuse",
        "• 1 pixel/iter scalar ALU + high L1D/LLC misses",
        "• Baseline (1.0×) for isolating memory + SIMD gains"
    ]
    for i, line in enumerate(naive_lines):
        ax_mid.text(0.32, 2.88 - i * 0.54, line, ha="left", va="top", fontsize=7.8, color="#222222")

    # Right box: Tiled AVX2 ASM
    tiled_box = patches.FancyBboxPatch(
        (5.30, 0.25), 4.55, 3.35,
        boxstyle="round,pad=0.12,rounding_size=0.15",
        facecolor="#F0FAF4", edgecolor="#1E8449", linewidth=1.4
    )
    ax_mid.add_patch(tiled_box)
    ax_mid.text(7.57, 3.38, "2. Cache-Tiled AVX2 ASM (*_tiled.asm)",
                ha="center", va="top", fontsize=9.2, fontweight="bold", color="#145A32")
    tiled_lines = [
        "• 64×64 pixel tiles (~16 KiB src) fit in 48 KiB L1d",
        "• Row-major sequential streaming + hw prefetcher",
        "• 256-bit AVX2 (8 pixels/vec) + 4× ILP unrolling",
        "• Separable Box Blur (H-pass + V-pass, 6 vs 9 ops)",
        "• Exact /9 via vpmulhw (0x38E4) + bit-exact verify"
    ]
    for i, line in enumerate(tiled_lines):
        ax_mid.text(5.47, 2.88 - i * 0.54, line, ha="left", va="top", fontsize=7.8, color="#222222")

    # Arrow between boxes
    ax_mid.annotate(
        "", xy=(5.24, 1.95), xytext=(4.76, 1.95),
        arrowprops=dict(arrowstyle="->", lw=2.0, color="#1B365D")
    )

    # Bottom: cache_hierarchy_285h.png
    ax_cache = fig.add_axes([0.02, 0.01, 0.96, 0.30])
    cache_img = Image.open(ROOT / "report/figures/cache_hierarchy_285h.png")
    ax_cache.imshow(cache_img)
    ax_cache.axis("off")

    out = ASSETS / "methodology_poster.png"
    fig.savefig(out, dpi=220, facecolor="white")
    plt.close(fig)
    print(f"Saved {out}")


def make_results_plots_composite():
    """
    Target slot: inner_w (~7.65 in) x plot_h (3.55 in), aspect ~2.15.
    Stacks cycles_per_pixel_vs_size.png and speedup_comparison.png cleanly.
    """
    fig = plt.figure(figsize=(7.65, 3.55), dpi=260, facecolor="white")

    ax1 = fig.add_axes([0.01, 0.505, 0.98, 0.485])
    img1 = Image.open(ROOT / "results/cycles_per_pixel_vs_size.png")
    ax1.imshow(img1)
    ax1.axis("off")

    ax2 = fig.add_axes([0.01, 0.01, 0.98, 0.485])
    img2 = Image.open(ROOT / "results/speedup_comparison.png")
    ax2.imshow(img2)
    ax2.axis("off")

    out = ASSETS / "results_plots_combined.png"
    fig.savefig(out, dpi=260, facecolor="white")
    plt.close(fig)
    print(f"Saved {out}")


def make_secondary_miss_chart():
    """
    Target slot: right_blk_w (~3.21 in) x 3.95 in, aspect ~0.81.
    Compact, high-legibility 8K/4K/1080p L1D & LLC miss-rate summary from CSV.
    """
    import csv
    csv_path = ROOT / "results/benchmark_results.csv"
    rows = []
    with open(csv_path, newline="", encoding="utf-8") as f:
        for r in csv.DictReader(f):
            rows.append(r)

    # Pick first occurrence of each (filter, mode, width)
    lookup = {}
    for r in rows:
        key = (r["filter"], r["mode"], int(r["width"]))
        if key not in lookup:
            lookup[key] = r

    sizes = [512, 1920, 3840, 7680]
    labels = ["512²", "1080p", "4K", "8K"]
    x = range(len(sizes))

    fig, (ax1, ax2) = plt.subplots(2, 1, figsize=(3.4, 4.1), dpi=240, facecolor="white")
    fig.subplots_adjust(left=0.18, right=0.96, top=0.91, bottom=0.10, hspace=0.40)

    # Top: Sobel L1D Miss Rate (%)
    for mode, lbl, col, mk in [
        ("naive_asm", "Naive ASM", "#C0392B", "o"),
        ("tiled_simd_asm", "Tiled AVX2", "#1F618D", "s"),
    ]:
        vals = [float(lookup[("sobel", mode, w)]["l1d_miss_rate"]) * 100 for w in sizes]
        ax1.plot(x, vals, marker=mk, linewidth=1.8, markersize=4.5, label=lbl, color=col)
    ax1.set_title("Sobel L1D Miss Rate (%)", fontsize=8.8, fontweight="bold", color="#1B365D")
    ax1.set_xticks(list(x))
    ax1.set_xticklabels(labels, fontsize=7.5)
    ax1.tick_params(axis="y", labelsize=7.5)
    ax1.grid(True, linestyle=":", alpha=0.6)
    ax1.legend(fontsize=7.0, loc="upper left", frameon=True)

    # Bottom: Sobel LLC Miss Rate (%)
    for mode, lbl, col, mk in [
        ("naive_asm", "Naive ASM", "#C0392B", "o"),
        ("tiled_simd_asm", "Tiled AVX2", "#1F618D", "s"),
        ("gcc_O3_c", "GCC -O3 C", "#1E8449", "^"),
    ]:
        vals = [float(lookup[("sobel", mode, w)]["llc_miss_rate"]) * 100 for w in sizes]
        ax2.plot(x, vals, marker=mk, linewidth=1.8, markersize=4.5, label=lbl, color=col)
    ax2.set_title("Sobel LLC Miss Rate (%)", fontsize=8.8, fontweight="bold", color="#1B365D")
    ax2.set_xticks(list(x))
    ax2.set_xticklabels(labels, fontsize=7.5)
    ax2.tick_params(axis="y", labelsize=7.5)
    ax2.grid(True, linestyle=":", alpha=0.6)
    ax2.legend(fontsize=6.8, loc="upper left", frameon=True)

    out = ASSETS / "miss_rate_summary.png"
    fig.savefig(out, dpi=240, facecolor="white")
    plt.close(fig)
    print(f"Saved {out}")


if __name__ == "__main__":
    make_methodology_composite()
    make_results_plots_composite()
    make_secondary_miss_chart()
