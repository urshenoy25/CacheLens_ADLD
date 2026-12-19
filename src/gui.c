#include "cachelens.h"

#include <gtk/gtk.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
    GtkWidget *window;
    GtkWidget *combo_filter;
    GtkWidget *combo_preset;
    GtkWidget *radio_naive;
    GtkWidget *radio_tiled;
    GtkWidget *radio_cref;
    GtkWidget *btn_open;
    GtkWidget *btn_run;
    GtkWidget *btn_save;
    GtkWidget *chk_log_csv;

    GtkWidget *img_before;
    GtkWidget *img_after;
    GtkWidget *lbl_before_info;
    GtkWidget *lbl_after_info;

    GtkWidget *lbl_hw_banner;
    GtkWidget *lbl_cycles;
    GtkWidget *lbl_cpp;
    GtkWidget *lbl_wall;
    GtkWidget *lbl_speedup;
    GtkWidget *lbl_ipc;
    GtkWidget *lbl_l1d;
    GtkWidget *lbl_llc;
    GtkWidget *lbl_tier;
    GtkWidget *lbl_perf_status;

    cl_image_t src;
    cl_image_t dst;
    int        has_src;
    int        has_dst;
    char       current_source_name[256];
} gui_state_t;

static GdkPixbuf *make_preview_pixbuf(const cl_image_t *img, int max_w, int max_h) {
    if (!img || !img->data || img->width <= 0 || img->height <= 0) {
        return NULL;
    }

    GdkPixbuf *full = gdk_pixbuf_new_from_data(
        img->data,
        GDK_COLORSPACE_RGB,
        TRUE,
        8,
        img->width,
        img->height,
        img->stride,
        NULL,
        NULL
    );
    if (!full) {
        return NULL;
    }

    double sx = (double)max_w / (double)img->width;
    double sy = (double)max_h / (double)img->height;
    double scale = (sx < sy) ? sx : sy;
    if (scale > 1.0) {
        scale = 1.0;
    }

    int target_w = (int)(img->width * scale);
    int target_h = (int)(img->height * scale);
    if (target_w < 1) target_w = 1;
    if (target_h < 1) target_h = 1;

    GdkPixbuf *scaled = gdk_pixbuf_scale_simple(full, target_w, target_h, GDK_INTERP_BILINEAR);
    g_object_unref(full);
    return scaled;
}

static void refresh_before_preview(gui_state_t *st) {
    if (!st->has_src) return;
    GdkPixbuf *pb = make_preview_pixbuf(&st->src, 520, 420);
    if (pb) {
        gtk_image_set_from_pixbuf(GTK_IMAGE(st->img_before), pb);
        g_object_unref(pb);
    }
    char buf[384];
    double mb = ((double)st->src.width * (double)st->src.height * 4.0) / (1024.0 * 1024.0);
    snprintf(buf, sizeof(buf), "Before (%s): %dx%d | %.2f MiB RGBA | stride=%d B",
             st->current_source_name, st->src.width, st->src.height, mb, st->src.stride);
    gtk_label_set_text(GTK_LABEL(st->lbl_before_info), buf);
}

static void refresh_after_preview(gui_state_t *st, cl_filter_t filter, cl_mode_t mode) {
    if (!st->has_dst) return;
    GdkPixbuf *pb = make_preview_pixbuf(&st->dst, 520, 420);
    if (pb) {
        gtk_image_set_from_pixbuf(GTK_IMAGE(st->img_after), pb);
        g_object_unref(pb);
    }
    char buf[256];
    snprintf(buf, sizeof(buf), "After: %s [%s]",
             cl_filter_name(filter), cl_mode_name(mode));
    gtk_label_set_text(GTK_LABEL(st->lbl_after_info), buf);
}

static cl_filter_t get_selected_filter(gui_state_t *st) {
    int idx = gtk_combo_box_get_active(GTK_COMBO_BOX(st->combo_filter));
    if (idx < 0 || idx >= CL_FILTER_COUNT) return CL_FILTER_GRAYSCALE;
    return (cl_filter_t)idx;
}

static cl_mode_t get_selected_mode(gui_state_t *st) {
    if (gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(st->radio_tiled))) {
        return CL_MODE_TILED;
    }
    if (gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(st->radio_cref))) {
        return CL_MODE_C_REF;
    }
    return CL_MODE_NAIVE;
}

static void run_active_benchmark(gui_state_t *st) {
    if (!st->has_src) return;

    if (!st->has_dst || st->dst.width != st->src.width || st->dst.height != st->src.height) {
        cl_image_free(&st->dst);
        if (cl_image_alloc(&st->dst, st->src.width, st->src.height) != 0) {
            return;
        }
        st->has_dst = 1;
    }

    cl_filter_t filter = get_selected_filter(st);
    cl_mode_t mode = get_selected_mode(st);

    /* For 8K images, use 5 timed runs in GUI so interaction remains snappy; 11 otherwise */
    int runs = ((uint64_t)st->src.width * (uint64_t)st->src.height > 10000000ULL) ? 5 : CL_DEFAULT_BENCH_RUNS;

    cl_bench_result_t res;
    if (cl_bench_run(filter, mode, &st->src, &st->dst, runs, CL_DEFAULT_PIN_CORE, &res) != 0) {
        return;
    }

    /* Measure naive counterpart for live speed-up comparison when running Tiled or GCC -O3 */
    if (mode != CL_MODE_NAIVE) {
        cl_image_t tmp_dst;
        cl_bench_result_t naive_res;
        if (cl_image_alloc(&tmp_dst, st->src.width, st->src.height) == 0) {
            if (cl_bench_run(filter, CL_MODE_NAIVE, &st->src, &tmp_dst,
                             runs, CL_DEFAULT_PIN_CORE, &naive_res) == 0 &&
                res.median_cycles > 0) {
                res.speedup_vs_naive = (double)naive_res.median_cycles / (double)res.median_cycles;
            }
            cl_image_free(&tmp_dst);
        }
    } else {
        res.speedup_vs_naive = 1.0;
    }

    if (gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(st->chk_log_csv))) {
        (void)cl_log_csv("results/benchmark_results.csv", &res);
    }

    refresh_after_preview(st, filter, mode);

    char buf[256];
    snprintf(buf, sizeof(buf), "Median Cycles: %llu  (min %llu / max %llu, %d runs)",
             (unsigned long long)res.median_cycles,
             (unsigned long long)res.min_cycles,
             (unsigned long long)res.max_cycles,
             res.runs);
    gtk_label_set_text(GTK_LABEL(st->lbl_cycles), buf);

    snprintf(buf, sizeof(buf), "Cycles / Pixel: %.3f", res.cycles_per_pixel);
    gtk_label_set_text(GTK_LABEL(st->lbl_cpp), buf);

    snprintf(buf, sizeof(buf), "Wall Time: %.3f ms", res.wall_ms);
    gtk_label_set_text(GTK_LABEL(st->lbl_wall), buf);

    snprintf(buf, sizeof(buf), "Speed-up vs Naive ASM: %.2fx", res.speedup_vs_naive);
    gtk_label_set_text(GTK_LABEL(st->lbl_speedup), buf);

    if (res.perf_available && res.instructions > 0) {
        snprintf(buf, sizeof(buf), "Instructions: %llu  |  IPC: %.3f",
                 (unsigned long long)res.instructions, res.ipc);
    } else {
        snprintf(buf, sizeof(buf), "Instructions / IPC: N/A (perf counter restricted)");
    }
    gtk_label_set_text(GTK_LABEL(st->lbl_ipc), buf);

    if (res.perf_available && res.l1d_loads > 0) {
        snprintf(buf, sizeof(buf), "L1D Misses: %llu / %llu  (%.2f%%)",
                 (unsigned long long)res.l1d_misses,
                 (unsigned long long)res.l1d_loads,
                 res.l1d_miss_rate * 100.0);
    } else {
        snprintf(buf, sizeof(buf), "L1D Misses: N/A");
    }
    gtk_label_set_text(GTK_LABEL(st->lbl_l1d), buf);

    if (res.perf_available && res.llc_loads > 0) {
        snprintf(buf, sizeof(buf), "LLC Misses: %llu / %llu  (%.2f%%)",
                 (unsigned long long)res.llc_misses,
                 (unsigned long long)res.llc_loads,
                 res.llc_miss_rate * 100.0);
    } else {
        snprintf(buf, sizeof(buf), "LLC Misses: N/A");
    }
    gtk_label_set_text(GTK_LABEL(st->lbl_llc), buf);

    double ws_kb = ((double)res.width * (double)res.height * 8.0) / 1024.0;
    snprintf(buf, sizeof(buf), "Working Set (src+dst): %.1f KiB  ->  %s",
             ws_kb, res.cache_tier);
    gtk_label_set_text(GTK_LABEL(st->lbl_tier), buf);
    gtk_label_set_text(GTK_LABEL(st->lbl_perf_status), res.perf_status);
}

static void on_run_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn;
    run_active_benchmark((gui_state_t *)user_data);
}

static void on_mode_toggled(GtkToggleButton *btn, gpointer user_data) {
    if (gtk_toggle_button_get_active(btn)) {
        run_active_benchmark((gui_state_t *)user_data);
    }
}

static void on_filter_changed(GtkComboBox *box, gpointer user_data) {
    (void)box;
    run_active_benchmark((gui_state_t *)user_data);
}

static void on_preset_changed(GtkComboBox *box, gpointer user_data) {
    gui_state_t *st = (gui_state_t *)user_data;
    int idx = gtk_combo_box_get_active(box);
    static const int widths[]  = { 64, 512, 1920, 3840, 7680 };
    static const int heights[] = { 64, 512, 1080, 2160, 4320 };
    if (idx < 0 || idx > 4) return;

    cl_image_free(&st->src);
    cl_image_free(&st->dst);
    st->has_src = 0;
    st->has_dst = 0;

    if (cl_image_generate_pattern(&st->src, widths[idx], heights[idx]) == 0) {
        st->has_src = 1;
        snprintf(st->current_source_name, sizeof(st->current_source_name),
                 "Synthetic %dx%d", widths[idx], heights[idx]);
        refresh_before_preview(st);
        run_active_benchmark(st);
    }
}

static void on_open_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn;
    gui_state_t *st = (gui_state_t *)user_data;

    GtkWidget *dialog = gtk_file_chooser_dialog_new(
        "Open Image (PNG / JPG)",
        GTK_WINDOW(st->window),
        GTK_FILE_CHOOSER_ACTION_OPEN,
        "_Cancel", GTK_RESPONSE_CANCEL,
        "_Open", GTK_RESPONSE_ACCEPT,
        NULL
    );

    GtkFileFilter *flt = gtk_file_filter_new();
    gtk_file_filter_set_name(flt, "Images (PNG, JPG)");
    gtk_file_filter_add_pattern(flt, "*.png");
    gtk_file_filter_add_pattern(flt, "*.PNG");
    gtk_file_filter_add_pattern(flt, "*.jpg");
    gtk_file_filter_add_pattern(flt, "*.jpeg");
    gtk_file_filter_add_pattern(flt, "*.JPG");
    gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(dialog), flt);

    if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT) {
        char *filename = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dialog));
        cl_image_t loaded;
        if (cl_image_load(filename, &loaded) == 0) {
            cl_image_free(&st->src);
            cl_image_free(&st->dst);
            st->src = loaded;
            st->has_src = 1;
            st->has_dst = 0;
            const char *base = strrchr(filename, '/');
            snprintf(st->current_source_name, sizeof(st->current_source_name),
                     "%s", base ? (base + 1) : filename);
            refresh_before_preview(st);
            run_active_benchmark(st);
        }
        g_free(filename);
    }
    gtk_widget_destroy(dialog);
}

static void on_save_clicked(GtkButton *btn, gpointer user_data) {
    (void)btn;
    gui_state_t *st = (gui_state_t *)user_data;
    if (!st->has_dst) return;

    GtkWidget *dialog = gtk_file_chooser_dialog_new(
        "Save Filtered Image",
        GTK_WINDOW(st->window),
        GTK_FILE_CHOOSER_ACTION_SAVE,
        "_Cancel", GTK_RESPONSE_CANCEL,
        "_Save", GTK_RESPONSE_ACCEPT,
        NULL
    );
    gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(dialog), TRUE);
    gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(dialog), "cachelens_output.png");

    if (gtk_dialog_run(GTK_DIALOG(dialog)) == GTK_RESPONSE_ACCEPT) {
        char *filename = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(dialog));
        (void)cl_image_save(filename, &st->dst);
        g_free(filename);
    }
    gtk_widget_destroy(dialog);
}

int cl_gui_run(int argc, char **argv, const char *initial_image_path) {
    gtk_init(&argc, &argv);

    gui_state_t st;
    memset(&st, 0, sizeof(st));

    st.window = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(st.window),
                         "CacheLens — x86-64 Assembly Cache-Aware Image Benchmark");
    gtk_window_set_default_size(GTK_WINDOW(st.window), 1180, 760);
    g_signal_connect(st.window, "destroy", G_CALLBACK(gtk_main_quit), NULL);

    GtkWidget *root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 8);
    gtk_container_set_border_width(GTK_CONTAINER(root), 10);
    gtk_container_add(GTK_CONTAINER(st.window), root);

    /* Hardware banner */
    st.lbl_hw_banner = gtk_label_new(
        "Target: Intel Core Ultra 9 285H (Arrow Lake) | Pinned Core: CPU 2 "
        "(Lion Cove P-Core: 48 KiB L1d, 3 MiB L2, 24 MiB Shared L3)");
    gtk_widget_set_halign(st.lbl_hw_banner, GTK_ALIGN_START);
    gtk_box_pack_start(GTK_BOX(root), st.lbl_hw_banner, FALSE, FALSE, 2);

    /* Controls toolbar */
    GtkWidget *ctrl = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_box_pack_start(GTK_BOX(root), ctrl, FALSE, FALSE, 4);

    st.btn_open = gtk_button_new_with_label("Open PNG/JPG...");
    gtk_box_pack_start(GTK_BOX(ctrl), st.btn_open, FALSE, FALSE, 0);

    st.combo_preset = gtk_combo_box_text_new();
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(st.combo_preset), "Synthetic 64x64 (L1d)");
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(st.combo_preset), "Synthetic 512x512 (L2)");
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(st.combo_preset), "Synthetic 1920x1080 (L3)");
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(st.combo_preset), "Synthetic 3840x2160 (4K DRAM)");
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(st.combo_preset), "Synthetic 7680x4320 (8K DRAM)");
    gtk_combo_box_set_active(GTK_COMBO_BOX(st.combo_preset), 1);
    gtk_box_pack_start(GTK_BOX(ctrl), st.combo_preset, FALSE, FALSE, 0);

    st.combo_filter = gtk_combo_box_text_new();
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(st.combo_filter), "Grayscale (ILP + AVX2)");
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(st.combo_filter), "Sobel Edge 3x3 (Cache + AVX2)");
    gtk_combo_box_text_append_text(GTK_COMBO_BOX_TEXT(st.combo_filter), "Box Blur 3x3 (Separable + Tiled)");
    gtk_combo_box_set_active(GTK_COMBO_BOX(st.combo_filter), 1);
    gtk_box_pack_start(GTK_BOX(ctrl), st.combo_filter, FALSE, FALSE, 0);

    st.radio_naive = gtk_radio_button_new_with_label(NULL, "Naive ASM");
    st.radio_tiled = gtk_radio_button_new_with_label_from_widget(
        GTK_RADIO_BUTTON(st.radio_naive), "Tiled/SIMD ASM");
    st.radio_cref = gtk_radio_button_new_with_label_from_widget(
        GTK_RADIO_BUTTON(st.radio_naive), "GCC -O3 C");
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(st.radio_tiled), TRUE);
    gtk_box_pack_start(GTK_BOX(ctrl), st.radio_naive, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(ctrl), st.radio_tiled, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(ctrl), st.radio_cref, FALSE, FALSE, 0);

    st.chk_log_csv = gtk_check_button_new_with_label("Log CSV");
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(st.chk_log_csv), TRUE);
    gtk_box_pack_start(GTK_BOX(ctrl), st.chk_log_csv, FALSE, FALSE, 0);

    st.btn_run = gtk_button_new_with_label("Re-run Benchmark");
    gtk_box_pack_start(GTK_BOX(ctrl), st.btn_run, FALSE, FALSE, 0);

    st.btn_save = gtk_button_new_with_label("Save Output...");
    gtk_box_pack_start(GTK_BOX(ctrl), st.btn_save, FALSE, FALSE, 0);

    /* Side-by-side image previews */
    GtkWidget *preview_row = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 12);
    gtk_box_pack_start(GTK_BOX(root), preview_row, TRUE, TRUE, 4);

    GtkWidget *left_frame = gtk_frame_new("Input Image");
    GtkWidget *left_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_container_set_border_width(GTK_CONTAINER(left_box), 6);
    st.img_before = gtk_image_new();
    st.lbl_before_info = gtk_label_new("Before");
    gtk_box_pack_start(GTK_BOX(left_box), st.img_before, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(left_box), st.lbl_before_info, FALSE, FALSE, 2);
    gtk_container_add(GTK_CONTAINER(left_frame), left_box);
    gtk_box_pack_start(GTK_BOX(preview_row), left_frame, TRUE, TRUE, 0);

    GtkWidget *right_frame = gtk_frame_new("Processed Output");
    GtkWidget *right_box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_container_set_border_width(GTK_CONTAINER(right_box), 6);
    st.img_after = gtk_image_new();
    st.lbl_after_info = gtk_label_new("After");
    gtk_box_pack_start(GTK_BOX(right_box), st.img_after, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(right_box), st.lbl_after_info, FALSE, FALSE, 2);
    gtk_container_add(GTK_CONTAINER(right_frame), right_box);
    gtk_box_pack_start(GTK_BOX(preview_row), right_frame, TRUE, TRUE, 0);

    /* Benchmark results panel */
    GtkWidget *res_frame = gtk_frame_new("Benchmark Telemetry (RDTSCP + perf_event_open)");
    GtkWidget *res_grid = gtk_grid_new();
    gtk_container_set_border_width(GTK_CONTAINER(res_grid), 8);
    gtk_grid_set_column_spacing(GTK_GRID(res_grid), 24);
    gtk_grid_set_row_spacing(GTK_GRID(res_grid), 6);
    gtk_container_add(GTK_CONTAINER(res_frame), res_grid);
    gtk_box_pack_start(GTK_BOX(root), res_frame, FALSE, FALSE, 4);

    st.lbl_cycles      = gtk_label_new("Median Cycles: -");
    st.lbl_cpp         = gtk_label_new("Cycles / Pixel: -");
    st.lbl_wall        = gtk_label_new("Wall Time: -");
    st.lbl_speedup     = gtk_label_new("Speed-up vs Naive ASM: -");
    st.lbl_ipc         = gtk_label_new("IPC: -");
    st.lbl_l1d         = gtk_label_new("L1D Misses: -");
    st.lbl_llc         = gtk_label_new("LLC Misses: -");
    st.lbl_tier        = gtk_label_new("Cache Tier: -");
    st.lbl_perf_status = gtk_label_new("Perf Status: -");

    GtkWidget *labels[9] = {
        st.lbl_cycles, st.lbl_cpp, st.lbl_wall,
        st.lbl_speedup, st.lbl_ipc, st.lbl_l1d,
        st.lbl_llc, st.lbl_tier, st.lbl_perf_status
    };
    for (int i = 0; i < 9; i++) {
        gtk_widget_set_halign(labels[i], GTK_ALIGN_START);
        gtk_grid_attach(GTK_GRID(res_grid), labels[i], i % 3, i / 3, 1, 1);
    }

    /* Load initial image or default 512x512 synthetic test pattern */
    if (initial_image_path && cl_image_load(initial_image_path, &st.src) == 0) {
        st.has_src = 1;
        snprintf(st.current_source_name, sizeof(st.current_source_name), "%s", initial_image_path);
    } else if (cl_image_generate_pattern(&st.src, 512, 512) == 0) {
        st.has_src = 1;
        snprintf(st.current_source_name, sizeof(st.current_source_name), "Synthetic 512x512");
    }

    /* Connect signals after initial setup */
    g_signal_connect(st.btn_open, "clicked", G_CALLBACK(on_open_clicked), &st);
    g_signal_connect(st.btn_run, "clicked", G_CALLBACK(on_run_clicked), &st);
    g_signal_connect(st.btn_save, "clicked", G_CALLBACK(on_save_clicked), &st);
    g_signal_connect(st.combo_filter, "changed", G_CALLBACK(on_filter_changed), &st);
    g_signal_connect(st.combo_preset, "changed", G_CALLBACK(on_preset_changed), &st);
    g_signal_connect(st.radio_naive, "toggled", G_CALLBACK(on_mode_toggled), &st);
    g_signal_connect(st.radio_tiled, "toggled", G_CALLBACK(on_mode_toggled), &st);
    g_signal_connect(st.radio_cref,  "toggled", G_CALLBACK(on_mode_toggled), &st);

    refresh_before_preview(&st);
    run_active_benchmark(&st);

    gtk_widget_show_all(st.window);
    gtk_main();

    cl_image_free(&st.src);
    cl_image_free(&st.dst);
    return 0;
}
