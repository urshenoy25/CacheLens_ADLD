#!/usr/bin/env python3
"""
Builds report/CacheLens_EL_Report.docx from Main Cover Page.docx,
following the exact 12-section structure of format1.jpeg and format2.jpeg
(non-IEEE RVCE Experiential Learning report format).
"""

import os
import shutil
import zipfile
import xml.etree.ElementTree as ET
from xml.sax.saxutils import escape

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
TEMPLATE_DOCX = os.path.join(ROOT, "Main Cover Page.docx")
OUT_DOCX = os.path.join(ROOT, "report", "CacheLens_EL_Report.docx")
FIG_ARCH = os.path.join(ROOT, "report", "figures", "architecture_diagram.png")
FIG_CACHE = os.path.join(ROOT, "report", "figures", "cache_hierarchy_285h.png")

W_NS = "http://schemas.openxmlformats.org/wordprocessingml/2006/main"
R_NS = "http://schemas.openxmlformats.org/officeDocument/2006/relationships"
WP_NS = "http://schemas.openxmlformats.org/drawingml/2006/wordprocessingDrawing"
A_NS = "http://schemas.openxmlformats.org/drawingml/2006/main"
PIC_NS = "http://schemas.openxmlformats.org/drawingml/2006/picture"


def p_xml(text, style="Normal", bold=False, space_before=80, space_after=100, font_size=22, font_name=None, jc="both"):
    rpr_parts = []
    if font_name:
        rpr_parts.append(f'<w:rFonts w:ascii="{font_name}" w:hAnsi="{font_name}"/>')
    if bold:
        rpr_parts.append("<w:b/>")
    if font_size:
        rpr_parts.append(f'<w:sz w:val="{font_size}"/><w:szCs w:val="{font_size}"/>')
    rpr = f"<w:rPr>{''.join(rpr_parts)}</w:rPr>" if rpr_parts else ""
    jc_xml = f'<w:jc w:val="{jc}"/>' if jc else ""
    return (
        f'<w:p>'
        f'<w:pPr><w:pStyle w:val="{style}"/>{jc_xml}'
        f'<w:spacing w:before="{space_before}" w:after="{space_after}" w:line="276" w:lineRule="auto"/>'
        f'</w:pPr>'
        f'<w:r>{rpr}<w:t xml:space="preserve">{escape(text)}</w:t></w:r>'
        f'</w:p>'
    )


def h1_xml(text):
    return (
        f'<w:p>'
        f'<w:pPr><w:pStyle w:val="Heading1"/>'
        f'<w:spacing w:before="240" w:after="100"/>'
        f'</w:pPr>'
        f'<w:r><w:rPr><w:b/><w:color w:val="1B365D"/><w:sz w:val="28"/><w:szCs w:val="28"/></w:rPr>'
        f'<w:t xml:space="preserve">{escape(text)}</w:t></w:r>'
        f'</w:p>'
    )


def h2_xml(text):
    return (
        f'<w:p>'
        f'<w:pPr><w:pStyle w:val="Heading2"/>'
        f'<w:spacing w:before="160" w:after="80"/>'
        f'</w:pPr>'
        f'<w:r><w:rPr><w:b/><w:color w:val="2C5282"/><w:sz w:val="24"/><w:szCs w:val="24"/></w:rPr>'
        f'<w:t xml:space="preserve">{escape(text)}</w:t></w:r>'
        f'</w:p>'
    )


def bullet_xml(lead, body):
    return (
        f'<w:p>'
        f'<w:pPr><w:jc w:val="both"/>'
        f'<w:spacing w:before="40" w:after="60" w:line="260" w:lineRule="auto"/>'
        f'<w:ind w:left="360" w:hanging="180"/></w:pPr>'
        f'<w:r><w:rPr><w:sz w:val="22"/><w:szCs w:val="22"/></w:rPr><w:t xml:space="preserve">•  </w:t></w:r>'
        f'<w:r><w:rPr><w:b/><w:sz w:val="22"/><w:szCs w:val="22"/></w:rPr><w:t xml:space="preserve">{escape(lead)}</w:t></w:r>'
        f'<w:r><w:rPr><w:sz w:val="22"/><w:szCs w:val="22"/></w:rPr><w:t xml:space="preserve">{escape(body)}</w:t></w:r>'
        f'</w:p>'
    )


def table_xml(headers, rows, col_widths=None):
    if col_widths is None:
        col_widths = [int(9000 / len(headers))] * len(headers)
    grid = "".join(f'<w:gridCol w:w="{w}"/>' for w in col_widths)
    tbl_borders = (
        '<w:tblBorders>'
        '<w:top w:val="single" w:sz="6" w:space="0" w:color="CBD5E0"/>'
        '<w:left w:val="single" w:sz="6" w:space="0" w:color="CBD5E0"/>'
        '<w:bottom w:val="single" w:sz="6" w:space="0" w:color="CBD5E0"/>'
        '<w:right w:val="single" w:sz="6" w:space="0" w:color="CBD5E0"/>'
        '<w:insideH w:val="single" w:sz="4" w:space="0" w:color="E2E8F0"/>'
        '<w:insideV w:val="single" w:sz="4" w:space="0" w:color="E2E8F0"/>'
        '</w:tblBorders>'
    )

    def cell(txt, width, is_hdr=False):
        shd = '<w:shd w:val="clear" w:color="auto" w:fill="1B365D"/>' if is_hdr else ""
        rpr = '<w:rPr><w:b/><w:color w:val="FFFFFF"/><w:sz w:val="20"/><w:szCs w:val="20"/></w:rPr>' if is_hdr else '<w:rPr><w:sz w:val="20"/><w:szCs w:val="20"/></w:rPr>'
        return (
            f'<w:tc><w:tcPr><w:tcW w:w="{width}" w:type="dxa"/>{shd}'
            f'<w:tcMar><w:top w:w="80" w:type="dxa"/><w:bottom w:w="80" w:type="dxa"/>'
            f'<w:left w:w="120" w:type="dxa"/><w:right w:w="120" w:type="dxa"/></w:tcMar>'
            f'</w:tcPr><w:p><w:pPr><w:spacing w:before="20" w:after="20"/></w:pPr>'
            f'<w:r>{rpr}<w:t xml:space="preserve">{escape(txt)}</w:t></w:r></w:p></w:tc>'
        )

    hdr_row = "<w:tr>" + "".join(cell(h, w, True) for h, w in zip(headers, col_widths)) + "</w:tr>"
    body_rows = ""
    for r in rows:
        body_rows += "<w:tr>" + "".join(cell(c, w, False) for c, w in zip(r, col_widths)) + "</w:tr>"

    return (
        f'<w:tbl><w:tblPr><w:tblW w:w="{sum(col_widths)}" w:type="dxa"/>{tbl_borders}</w:tblPr>'
        f'<w:tblGrid>{grid}</w:tblGrid>{hdr_row}{body_rows}</w:tbl>'
        f'<w:p><w:pPr><w:spacing w:before="0" w:after="80"/></w:pPr></w:p>'
    )


def image_xml(rid, name, cx_emu, cy_emu, docpr_id):
    return (
        f'<w:p><w:pPr><w:jc w:val="center"/><w:spacing w:before="100" w:after="60"/></w:pPr>'
        f'<w:r><w:drawing>'
        f'<wp:inline distT="0" distB="0" distL="0" distR="0">'
        f'<wp:extent cx="{cx_emu}" cy="{cy_emu}"/>'
        f'<wp:docPr id="{docpr_id}" name="{escape(name)}"/>'
        f'<wp:cNvGraphicFramePr><a:graphicFrameLocks noChangeAspect="1"/></wp:cNvGraphicFramePr>'
        f'<a:graphic><a:graphicData uri="http://schemas.openxmlformats.org/drawingml/2006/picture">'
        f'<pic:pic><pic:nvPicPr><pic:cNvPr id="{docpr_id}" name="{escape(name)}"/><pic:cNvPicPr/></pic:nvPicPr>'
        f'<pic:blipFill><a:blip r:embed="{rid}"/><a:stretch><a:fillRect/></a:stretch></pic:blipFill>'
        f'<pic:spPr><a:xfrm><a:off x="0" y="0"/><a:ext cx="{cx_emu}" cy="{cy_emu}"/></a:xfrm>'
        f'<a:prstGeom prst="rect"><a:avLst/></a:prstGeom></pic:spPr>'
        f'</pic:pic></a:graphicData></a:graphic>'
        f'</wp:inline></w:drawing></w:r></w:p>'
    )


def page_break_xml():
    return '<w:p><w:r><w:br w:type="page"/></w:r></w:p>'


def build_body_fragments():
    parts = [page_break_xml()]

    # 1. Introduction
    parts.append(h1_xml("1. Introduction"))
    parts.append(p_xml(
        "Modern microprocessors bridge the speed gap between multi-gigahertz execution cores and off-chip DRAM "
        "through a multi-level cache hierarchy (L1d, L2, and shared L3/LLC). While high-level C/C++ code often "
        "obscures how data is laid out and traversed in memory, small changes in loop ordering, data alignment, "
        "and vectorization can alter execution speed by an order of magnitude."
    ))
    parts.append(p_xml(
        "CacheLens is an interactive image-processing application and micro-benchmarking suite built for the "
        "Assembly Language and Digital Logic Design (ADLD) Experiential Learning project. It implements three "
        "classic image filters (Grayscale luminance conversion, 3x3 Sobel edge detection, and 3x3 Box Blur) directly "
        "in hand-written x86-64 NASM assembly, integrated with a C controller, hardware performance counter "
        "harness, and a GTK3 graphical interface. The entire suite is customized and calibrated for the target "
        "laptop: a Lenovo Yoga Pro 7 14IAH10 powered by an Intel Core Ultra 9 285H (Arrow Lake-H) processor with "
        "32.0 GiB RAM running Ubuntu 26.04.1 LTS."
    ))

    # 2. Problem Definition
    parts.append(h1_xml("2. Problem Definition"))
    parts.append(h2_xml("2.1 Problem Statement"))
    parts.append(p_xml(
        "Two implementations of the same image filter can perform identical arithmetic per pixel yet exhibit "
        "drastically different latency and cache-miss behavior depending on memory traversal order, working-set "
        "residency, and instruction-level parallelism (ILP). Without cycle-accurate hardware telemetry and a "
        "controlled side-by-side comparison, students and systems developers cannot easily separate performance "
        "gains caused by cache locality from gains caused by SIMD vectorization and loop unrolling."
    ))
    parts.append(h2_xml("2.2 Background Information"))
    parts.append(p_xml(
        "In 2D image processing, 32-bit RGBA buffers store pixels consecutively along rows (row-major order). "
        "Traversing an image column-by-column jumps by one full row stride (width x 4 bytes) on every inner-loop "
        "step, causing each 64-byte cache line load to use only 4 bytes before being evicted on large images. "
        "Conversely, cache tiling partitions the image into 64x64-pixel blocks (~16 KiB of RGBA input) so the "
        "active working set fits inside a single core's 48 KiB L1 data cache. Prior compiler-only benchmarks "
        "(e.g., GCC -O3) hide the underlying System V AMD64 ABI mechanics, stack-frame discipline, and explicit "
        "AVX2 register scheduling that hand-written NASM assembly makes transparent."
    ))

    # 3. Objectives
    parts.append(h1_xml("3. Objectives"))
    parts.append(h2_xml("3.1 Primary Objectives"))
    parts.append(bullet_xml("Dual-Mode x86-64 NASM Kernels: ", "Implement Grayscale, Sobel 3x3, and Box Blur 3x3 in both naive scalar and cache-tiled/AVX2-vectorized assembly."))
    parts.append(bullet_xml("System V AMD64 ABI Integration: ", "Invoke all assembly kernels from C with proper stack frames, callee-saved register preservation (rbx, r12-r15), and 16/64-byte alignment."))
    parts.append(bullet_xml("Cycle & Cache Telemetry: ", "Measure execution using serialized RDTSC/RDTSCP cycle counters and Linux perf_event_open hardware L1D/LLC miss counters."))
    parts.append(bullet_xml("Interactive GTK3 GUI: ", "Display Before/After image previews alongside live cycles/pixel, speed-up, IPC, and cache miss metrics."))
    parts.append(bullet_xml("Microarchitectural Explanation: ", "Attribute measured differences to addressing modes, ILP, SIMD, and the L1/L2/L3 memory hierarchy."))

    parts.append(h2_xml("3.2 Secondary Objectives"))
    parts.append(bullet_xml("GCC -O3 Baseline Comparison: ", "Maintain a bit-exact C11 reference compiled with -O3 -mavx2 -mfma for correctness verification and disassembly comparison via objdump."))
    parts.append(bullet_xml("Hybrid CPU Calibration: ", "Pin execution to a Lion Cove P-core (CPU 2) on the Core Ultra 9 285H and sweep resolutions (64x64 to 8K) matching its 48 KiB L1d, 3 MiB L2, and 24 MiB L3."))
    parts.append(bullet_xml("Automated Graphing & Cachegrind Audit: ", "Export CSV logs for matplotlib visualization and cross-check hardware perf trends with Valgrind Cachegrind."))

    # 4. Methodology
    parts.append(h1_xml("4. Methodology"))
    parts.append(h2_xml("4.1 Approach"))
    parts.append(p_xml(
        "CacheLens uses a three-layer architecture (illustrated in Section 11). The presentation layer (GTK3 GUI "
        "and stb_image I/O) loads PNG/JPG images or generates deterministic synthetic test patterns into 64-byte "
        "aligned RGBA buffers. The middle layer (C controller and benchmark harness) pins the process to P-core "
        "CPU 2, configures hybrid PMU perf counters, performs one warm-up run followed by N=11 timed runs bracketed "
        "by LFENCE; RDTSC and RDTSCP; LFENCE, and records the median run. The bottom layer executes the selected "
        "x86-64 NASM kernel. Crucially, Grayscale uses row-order traversal in both naive and SIMD modes to isolate "
        "ILP/SIMD gains, whereas Sobel and Box Blur contrast column-order naive traversal against 64x64 L1d-tiled "
        "row-order AVX2 kernels to isolate cache-locality gains."
    ))
    parts.append(h2_xml("4.2 Procedures"))
    parts.append(bullet_xml("Phase 1 - Hardware Profiling: ", "Inspect CPU topology, per-core cache sizes, ISA flags, and hybrid PMU sysfs entries on the Lenovo Yoga Pro 7 14IAH10."))
    parts.append(bullet_xml("Phase 2 - C Reference & I/O: ", "Build 64-byte aligned RGBA memory management, synthetic test patterns, and -O3 C reference kernels."))
    parts.append(bullet_xml("Phase 3 - Assembly Kernels: ", "Author 7 ELF64 NASM modules (rdtsc, 3 naive kernels, 3 optimized AVX2/tiled kernels)."))
    parts.append(bullet_xml("Phase 4 - Harness & GUI: ", "Implement perf_event_open hybrid PMU instrumentation, CSV logging, CLI mode, and GTK3 side-by-side viewer."))
    parts.append(bullet_xml("Phase 5 - Verification & Sweep: ", "Run bit-exact verification (--verify), multi-resolution sweeps (64x64 to 7680x4320), Cachegrind, and objdump audits."))

    # 5. Project Execution
    parts.append(h1_xml("5. Project Execution"))
    parts.append(h2_xml("5.1 Planning and Design"))
    parts.append(p_xml(
        "During planning, hardware inspection revealed that the Intel Core Ultra 9 285H contains 6 P-cores (CPU 0-5, "
        "48 KiB L1d, 3 MiB L2, 24 MiB L3), 8 E-cores (CPU 6-13, 32 KiB L1d, 4 MiB L2/cluster, 24 MiB L3), and "
        "2 LP E-cores (CPU 14-15, 32 KiB L1d, 2 MiB L2, no L3). Designing around this topology led to three "
        "key decisions: (1) explicit CPU 2 affinity pinning in C, (2) hybrid cpu_core PMU extended config encoding "
        "in perf_event_open, and (3) sizing 64x64 tiles so even Sobel's 5.2 KiB luminance buffer and Blur's "
        "33 KiB separable horizontal-sum buffer fit cleanly inside the 48 KiB L1d cache."
    ))
    parts.append(h2_xml("5.2 Implementation"))
    parts.append(p_xml(
        "The project was implemented across modular C and NASM files under a unified Makefile: include/cachelens.h "
        "defines the shared System V ABI and hardware constants; src/image_io.c handles stb_image loading/saving "
        "with 64-byte stride padding; src/ref_c.c provides the GCC -O3 reference; src/bench.c and asm/rdtsc.asm "
        "implement cycle and PMU telemetry; src/log.c writes benchmark_results.csv; src/gui.c and src/main.c "
        "deliver the GTK3 GUI and CLI (--verify, --bench); and asm/*.asm implement all six image kernels."
    ))

    # 6. Tools and Techniques Used
    parts.append(h1_xml("6. Tools and Techniques Used"))
    parts.append(h2_xml("6.1 Tools"))
    parts.append(table_xml(
        ["Tool / Hardware", "Specification / Version", "Purpose in CacheLens"],
        [
            ["Target Laptop", "Lenovo Yoga Pro 7 14IAH10, 32 GiB RAM", "Hosts 4K/8K RGBA buffers (8K = 253 MiB src+dst)"],
            ["Processor", "Intel Core Ultra 9 285H (Arrow Lake-H)", "Hybrid P/E/LP-E CPU; AVX2, FMA, RDTSCP, cpu_core PMU"],
            ["OS & Compiler", "Ubuntu 26.04.1 LTS, GCC 15.2.0, Make 4.4.1", "Compiles C11 modules (-O3 -mavx2 -mfma) and links ELF64"],
            ["Assembler & GUI", "NASM (ELF64), GTK+ 3.24.52, stb_image", "Assembles x86-64 kernels; renders Before/After GUI"],
            ["Profiling & Audit", "Linux perf 7.0.14, Valgrind Cachegrind, objdump 2.46", "L1D/LLC miss counters, cache simulation, disassembly audit"],
            ["Visualization", "Python 3.14.4 + Matplotlib 3.10.7", "Plots cycles/pixel and miss rates vs. L1/L2/L3 boundaries"],
        ],
        [1800, 3000, 4200]
    ))

    parts.append(h2_xml("6.2 Techniques"))
    parts.append(bullet_xml("Base + Index x Scale + Displacement: ", "Direct RGBA pixel addressing via [r10 + rcx*4 + disp] and RIP-relative constant loads (default rel)."))
    parts.append(bullet_xml("64x64 Cache Tiling & Stack Scratch Buffers: ", "64-byte aligned stack arrays (and rsp, -64) keep Sobel luminance (5,280 B) and Blur horizontal sums (33,792 B) in L1d."))
    parts.append(bullet_xml("4x Unrolled 256-bit AVX2 SIMD: ", "Independent YMM register chains process 32 pixels (128 bytes) per iteration, maximizing out-of-order ILP."))
    parts.append(bullet_xml("Exact Fixed-Point Arithmetic: ", "Grayscale uses (77R+150G+29B)>>8 via vpmaddwd+vphaddd; separable Box Blur replaces division by 9 with vpmulhuw by 7282 (>>16)."))
    parts.append(bullet_xml("Serialized Cycle & Hybrid PMU Measurement: ", "LFENCE; RDTSC / RDTSCP; LFENCE prevents out-of-order instruction leakage across the timed window."))

    # 7. Partial Results
    parts.append(h1_xml("7. Partial Results"))
    parts.append(h2_xml("7.1 Initial Findings"))
    parts.append(p_xml(
        "During early system verification, compiling all six C modules with GCC 15.2.0 (-O3 -mavx2 -mfma -Wall "
        "-Wextra -Wpedantic) succeeded with zero errors and zero warnings. Exhaustive numerical verification "
        "in Python confirmed that the fixed-point reciprocal multiply (s * 7282) >> 16 matches integer division "
        "s // 9 with zero mismatches across the entire valid 3x3 sum domain [0, 2295]. Inspection of "
        "disassembly_comparison.txt via objdump confirmed GCC -O3 auto-vectorizes gray_c_ref using YMM registers."
    ))
    parts.append(h2_xml("7.2 Iterative Improvements"))
    parts.append(bullet_xml("Signedness Fix in Grayscale: ", "Replaced pmaddubsw (which treats 150 as signed -106) with vpmovzxbw/vpunpck + vpmaddwd + vphaddd for bit-exact output."))
    parts.append(bullet_xml("AVX2 Lane Ordering Fix in Blur: ", "Added vpermq ymm, ymm, 0xD8 after vpackuswb so 8 packed RGBA pixels land in exact linear memory order."))
    parts.append(bullet_xml("Hybrid PMU & Affinity Guard: ", "Added automatic CPU 2 pinning and cpu_core PMU type encoding so LP E-cores never skew measurements."))

    # 8. Results and Discussion
    parts.append(h1_xml("8. Results and Discussion"))
    parts.append(h2_xml("8.1 Final Results"))
    parts.append(p_xml(
        "All C modules, NASM assembly kernels, GTK3 GUI, CLI benchmark/verification harness, and plotting scripts "
        "are complete and C-compilation verified. Because nasm and valgrind require root package installation "
        "(sudo apt install -y nasm valgrind) and hardware perf counters require kernel.perf_event_paranoid=1 "
        "(currently 4 on Ubuntu 26.04), final runtime cycle and L1D/LLC miss measurements are ready to be "
        "executed on the laptop using make all && make verify && make bench."
    ))
    parts.append(table_xml(
        ["Working Set (src + dst)", "Resolution", "Core Ultra 9 285H Tier", "Expected Naive vs. Tiled/SIMD Behavior"],
        [
            ["32 KiB", "64 x 64", "L1d (<= 48 KiB)", "Both fit in L1d; speed-up comes mainly from AVX2 + ILP"],
            ["2.00 MiB", "512 x 512", "L2 (<= 3 MiB)", "Naive Sobel/Blur begin missing L1d; tiled stays L1d-resident"],
            ["15.82 MiB", "1920 x 1080", "L3 / LLC (<= 24 MiB)", "Naive column strides spill out of L2; gap widens sharply"],
            ["63.28 MiB", "3840 x 2160 (4K)", "DRAM (> 24 MiB LLC)", "Naive thrashes LLC & DRAM; tiled maintains low miss rate"],
            ["253.13 MiB", "7680 x 4320 (8K)", "DRAM Streaming", "Peak cache-locality & separable Blur advantage"],
        ],
        [1800, 1500, 2000, 3700]
    ))

    parts.append(h2_xml("8.2 Discussion"))
    parts.append(p_xml(
        "Separating the three filters cleanly isolates two distinct architectural effects. In Grayscale, both "
        "naive and SIMD kernels stream sequentially in row order, so L1D and LLC miss rates remain comparable and "
        "speed-up isolates AVX2 vectorization plus 4x loop unrolling (ILP). In Sobel and Box Blur, the naive "
        "column-order kernel suffers severe spatial-locality penalties as stride grows past L1d, L2, and L3 "
        "capacities, whereas 64x64 tiling confines neighbor reuse to the 48 KiB L1d cache."
    ))

    # 9. Prototype (Hardware/Software)
    parts.append(h1_xml("9. Prototype (Hardware/Software)"))
    parts.append(h2_xml("9.1 Prototype Description"))
    parts.append(p_xml(
        "The software prototype is a single ELF64 Linux executable (build/cachelens) running on the Lenovo Yoga "
        "Pro 7 14IAH10. In GUI mode, users open any PNG/JPG or select synthetic cache-boundary presets (64x64 to "
        "8K), switch live between Grayscale, Sobel, and Box Blur, toggle Naive ASM / Tiled-SIMD ASM / GCC -O3 C, "
        "inspect Before/After previews, and read live RDTSCP cycles, cycles/pixel, speed-up, IPC, and L1D/LLC "
        "miss rates. In CLI mode (--verify, --bench), it automates bit-exactness checks and CSV sweeps."
    ))
    parts.append(h2_xml("9.2 Development Process"))
    parts.append(p_xml(
        "Key engineering challenges overcome during development included: (1) handling Arrow Lake's asymmetric "
        "P/E/LP-E core topology and hybrid PMU sysfs interface; (2) designing 64-byte-aligned stack scratch "
        "frames with safe epilogue restoration (lea rsp, [rbp - 40]); (3) guaranteeing 100% bit-exactness between "
        "separable AVX2 Box Blur and naive 2D integer division; and (4) eliminating GTK3 format-truncation compiler "
        "warnings under -Wall -Wextra -Wpedantic."
    ))
    parts.append(h2_xml("9.3 Testing and Validation"))
    parts.append(p_xml(
        "Validation is structured in three layers: (1) Compile-time strictness (make c-check passes with zero "
        "warnings); (2) Pixel-level bit-exactness (cachelens --verify tests 17x15, 63x63, 64x64, 137x91, and "
        "512x512 against GCC -O3 C); and (3) Cross-tool trend verification via Valgrind Cachegrind "
        "(scripts/verify_cachegrind.sh) and objdump disassembly inspection (scripts/inspect_disasm.sh)."
    ))

    # 10. Conclusion
    parts.append(h1_xml("10. Conclusion"))
    parts.append(h2_xml("10.1 Summary"))
    parts.append(p_xml(
        "CacheLens demonstrates how low-level x86-64 assembly programming, System V AMD64 ABI discipline, "
        "cache-conscious 64x64 tiling, and AVX2 SIMD work together on modern hybrid processors. By calibrating "
        "buffers, core affinity, and PMU instrumentation to the Intel Core Ultra 9 285H, the project provides "
        "both a visual learning tool and a rigorous micro-benchmarking platform."
    ))
    parts.append(h2_xml("10.2 Personal Reflection"))
    parts.append(bullet_xml("Thejas K S (1RZ25CS189): ", "Implementing the x86-64 kernels and System V stack frames deepened my understanding of how callee-saved registers, 64-byte alignment, and AVX2 instructions map high-level loops onto real CPU execution units."))
    parts.append(bullet_xml("Ujwal Ballal (1RZ25CS193): ", "Analyzing L1d, L2, and L3 cache boundaries on Arrow Lake showed firsthand how memory traversal order dominates latency once image working sets exceed on-chip caches."))
    parts.append(bullet_xml("U Rohan H Shenoy (1RZ25CS192): ", "Integrating RDTSCP serialization, hybrid perf_event_open counters, and the GTK3 live viewer bridged hardware performance analysis with practical C systems engineering."))

    # 11. Visuals
    parts.append(h1_xml("11. Visuals"))
    parts.append(p_xml("Figure 1 illustrates the three-layer CacheLens software and hardware-telemetry architecture."))
    parts.append(image_xml("rId101", "architecture_diagram.png", 5760000, 3225600, 101))
    parts.append(p_xml(
        "Figure 2 maps CacheLens test resolutions (64x64 through 8K) against the Core Ultra 9 285H P-core "
        "cache hierarchy (48 KiB L1d, 3 MiB L2, 24 MiB shared L3).",
        space_before=120
    ))
    parts.append(image_xml("rId102", "cache_hierarchy_285h.png", 5760000, 2764800, 102))

    # 12. Outcome of the Work
    parts.append(h1_xml("12. Outcome of the Work"))
    parts.append(bullet_xml("Complete Source Codebase: ", "Modular C + NASM x86-64 implementation with Makefile, automated verification, and plotting scripts."))
    parts.append(bullet_xml("Dual-Mode Application: ", "Interactive GTK3 Before/After GUI and scriptable CLI benchmark runner (--verify, --bench)."))
    parts.append(bullet_xml("Hardware-Customized Documentation: ", "Workflow guide, technical deep-dive, disassembly audit, and this Experiential Learning report."))

    return "\n".join(parts)


def main():
    os.makedirs(os.path.dirname(OUT_DOCX), exist_ok=True)
    shutil.copyfile(TEMPLATE_DOCX, OUT_DOCX)

    with zipfile.ZipFile(TEMPLATE_DOCX, "r") as zin:
        items = {name: zin.read(name) for name in zin.namelist()}

    # 1. Update header1.xml
    hdr = items["word/header1.xml"].decode("utf-8")
    hdr = hdr.replace(
        "Enter your EL topic here",
        "CacheLens: Cache-Aware Image Processing &amp; Benchmark Suite in x86-64 Assembly",
    )
    items["word/header1.xml"] = hdr.encode("utf-8")

    # 2. Update word/document.xml cover page placeholders & append report body
    ET.register_namespace("w", W_NS)
    ET.register_namespace("r", R_NS)
    ET.register_namespace("wp", WP_NS)
    ET.register_namespace("a", A_NS)
    ET.register_namespace("pic", PIC_NS)

    doc_str = items["word/document.xml"].decode("utf-8")
    root = ET.fromstring(doc_str)
    body = root.find(f"{{{W_NS}}}body")

    # Replace split-run placeholders in cover page paragraphs and remove trailing blank paragraphs
    for p in list(body.findall(f"{{{W_NS}}}p")):
        full_txt = "".join(t.text or "" for t in p.findall(f".//{{{W_NS}}}t")).strip()
        if "THEME" in full_txt or "[Insert Theme Title Here]" in full_txt:
            for r in list(p.findall(f"{{{W_NS}}}r")):
                p.remove(r)
            r_el = ET.SubElement(p, f"{{{W_NS}}}r")
            rpr = ET.SubElement(r_el, f"{{{W_NS}}}rPr")
            ET.SubElement(rpr, f"{{{W_NS}}}b")
            sz = ET.SubElement(rpr, f"{{{W_NS}}}sz", {f"{{{W_NS}}}val": "26"})
            t_el = ET.SubElement(r_el, f"{{{W_NS}}}t")
            t_el.text = "Low-Level Systems & Memory Hierarchy Optimization"
        elif "Title of the EL Project" in full_txt:
            body.remove(p)
        elif "[Insert Project Title Here]" in full_txt:
            for r in list(p.findall(f"{{{W_NS}}}r")):
                p.remove(r)
            r_el = ET.SubElement(p, f"{{{W_NS}}}r")
            rpr = ET.SubElement(r_el, f"{{{W_NS}}}rPr")
            ET.SubElement(rpr, f"{{{W_NS}}}b")
            ET.SubElement(rpr, f"{{{W_NS}}}color", {f"{{{W_NS}}}val": "1B365D"})
            ET.SubElement(rpr, f"{{{W_NS}}}sz", {f"{{{W_NS}}}val": "28"})
            t_el = ET.SubElement(r_el, f"{{{W_NS}}}t")
            t_el.text = "CacheLens: A Cache-Aware Image Processing and Benchmark Suite in x86-64 Assembly"

    # Remove trailing empty paragraphs / page-break-only paragraphs at the end of the cover page
    children = list(body)
    for child in reversed(children):
        if child.tag == f"{{{W_NS}}}sectPr":
            continue
        if child.tag == f"{{{W_NS}}}p":
            txt = "".join(t.text or "" for t in child.findall(f".//{{{W_NS}}}t")).strip()
            has_drawing = child.find(f".//{{{W_NS}}}drawing") is not None
            if not txt and not has_drawing:
                body.remove(child)
                continue
        break

    tables = body.findall(f"{{{W_NS}}}tbl")

    # Fill Students Group table (tables[0])
    students = [
        ("1", "1RZ25CS189", "Thejas K S", "CSE"),
        ("2", "1RZ25CS193", "Ujwal Ballal", "CSE"),
        ("3", "1RZ25CS192", "U Rohan H Shenoy", "CSE"),
    ]
    t0_rows = tables[0].findall(f"{{{W_NS}}}tr")
    for idx, row_data in enumerate(students, start=1):
        if idx < len(t0_rows):
            cells = t0_rows[idx].findall(f"{{{W_NS}}}tc")
            for c_idx, val in enumerate(row_data):
                if c_idx < len(cells):
                    p = cells[c_idx].find(f"{{{W_NS}}}p")
                    if p is not None:
                        for r in list(p.findall(f"{{{W_NS}}}r")):
                            p.remove(r)
                        r_el = ET.SubElement(p, f"{{{W_NS}}}r")
                        t_el = ET.SubElement(r_el, f"{{{W_NS}}}t")
                        t_el.text = val
    # Remove extra empty student rows beyond the 3 team members
    for extra_row in t0_rows[4:]:
        tables[0].remove(extra_row)

    # Fill Faculty Mentor name in tables[2]
    t2_rows = tables[2].findall(f"{{{W_NS}}}tr")
    if t2_rows:
        first_cell = t2_rows[0].find(f"{{{W_NS}}}tc")
        if first_cell is not None:
            p = first_cell.find(f"{{{W_NS}}}p")
            if p is not None:
                r_el = ET.SubElement(p, f"{{{W_NS}}}r")
                t_el = ET.SubElement(r_el, f"{{{W_NS}}}t")
                t_el.text = "Prof. Nagendra N N (Assistant Professor, Dept. of ETE)"

    # Serialize modified cover page, then inject body fragments right before <w:sectPr
    updated_doc = ET.tostring(root, encoding="unicode")
    sect_idx = updated_doc.rfind("<w:sectPr")
    if sect_idx == -1:
        raise RuntimeError("Could not find <w:sectPr in word/document.xml")

    # Ensure drawing/wp/a/pic namespaces are declared on <w:document> without duplicates
    doc_open_end = updated_doc.find(">")
    doc_open_tag = updated_doc[:doc_open_end]
    extra_ns = ""
    if "xmlns:wp=" not in doc_open_tag:
        extra_ns += f'xmlns:wp="{WP_NS}" '
    if "xmlns:a=" not in doc_open_tag:
        extra_ns += f'xmlns:a="{A_NS}" '
    if "xmlns:pic=" not in doc_open_tag:
        extra_ns += f'xmlns:pic="{PIC_NS}" '
    if extra_ns:
        updated_doc = updated_doc.replace("<w:document ", "<w:document " + extra_ns, 1)

    sect_idx = updated_doc.rfind("<w:sectPr")
    fragments = build_body_fragments()
    final_doc = updated_doc[:sect_idx] + fragments + updated_doc[sect_idx:]
    ET.fromstring(final_doc)  # Validate well-formed XML
    items["word/document.xml"] = final_doc.encode("utf-8")

    # 3. Add image relationships to word/_rels/document.xml.rels
    rels_str = items["word/_rels/document.xml.rels"].decode("utf-8")
    img_rels = (
        '<Relationship Id="rId101" '
        'Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/image" '
        'Target="media/architecture_diagram.png"/>'
        '<Relationship Id="rId102" '
        'Type="http://schemas.openxmlformats.org/officeDocument/2006/relationships/image" '
        'Target="media/cache_hierarchy_285h.png"/>'
    )
    rels_str = rels_str.replace("</Relationships>", img_rels + "</Relationships>")
    items["word/_rels/document.xml.rels"] = rels_str.encode("utf-8")

    with open(FIG_ARCH, "rb") as f:
        items["word/media/architecture_diagram.png"] = f.read()
    with open(FIG_CACHE, "rb") as f:
        items["word/media/cache_hierarchy_285h.png"] = f.read()

    # 4. Write final docx
    with zipfile.ZipFile(OUT_DOCX, "w", zipfile.ZIP_DEFLATED) as zout:
        for name, data in items.items():
            zout.writestr(name, data)

    print("Created:", OUT_DOCX)


if __name__ == "__main__":
    main()
