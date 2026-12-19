#include "cachelens.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define STB_IMAGE_IMPLEMENTATION
#include "stb_image.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

static int align_up_64(int val) {
    return (val + 63) & ~63;
}

int cl_image_alloc(cl_image_t *img, int width, int height) {
    if (!img || width <= 0 || height <= 0) {
        return -1;
    }
    memset(img, 0, sizeof(*img));

    /* Pad row stride to 64-byte cache line multiple for clean SIMD/cache alignment */
    int stride = align_up_64(width * 4);
    size_t total = (size_t)stride * (size_t)height;
    /* Round total allocation to 64-byte multiple as required by aligned_alloc */
    size_t alloc_size = (total + 63) & ~(size_t)63;

    uint8_t *buf = (uint8_t *)aligned_alloc(CL_CACHE_LINE_BYTES, alloc_size);
    if (!buf) {
        return -1;
    }
    memset(buf, 0, alloc_size);

    img->data = buf;
    img->width = width;
    img->height = height;
    img->stride = stride;
    img->size_bytes = total;
    return 0;
}

void cl_image_free(cl_image_t *img) {
    if (!img) {
        return;
    }
    free(img->data);
    memset(img, 0, sizeof(*img));
}

int cl_image_load(const char *path, cl_image_t *out) {
    if (!path || !out) {
        return -1;
    }
    int w = 0, h = 0, comp = 0;
    uint8_t *raw = stbi_load(path, &w, &h, &comp, 4); /* Force 32-bit RGBA */
    if (!raw) {
        return -1;
    }

    if (cl_image_alloc(out, w, h) != 0) {
        stbi_image_free(raw);
        return -1;
    }

    size_t row_bytes = (size_t)w * 4;
    for (int y = 0; y < h; y++) {
        memcpy(out->data + (size_t)y * out->stride,
               raw + (size_t)y * row_bytes,
               row_bytes);
    }

    stbi_image_free(raw);
    return 0;
}

int cl_image_save(const char *path, const cl_image_t *img) {
    if (!path || !img || !img->data || img->width <= 0 || img->height <= 0) {
        return -1;
    }

    /* Pack tightly without stride padding for stbi_write */
    size_t row_bytes = (size_t)img->width * 4;
    uint8_t *packed = (uint8_t *)malloc(row_bytes * (size_t)img->height);
    if (!packed) {
        return -1;
    }
    for (int y = 0; y < img->height; y++) {
        memcpy(packed + (size_t)y * row_bytes,
               img->data + (size_t)y * img->stride,
               row_bytes);
    }

    const char *ext = strrchr(path, '.');
    int ok = 0;
    if (ext && (strcmp(ext, ".jpg") == 0 || strcmp(ext, ".jpeg") == 0 ||
                strcmp(ext, ".JPG") == 0 || strcmp(ext, ".JPEG") == 0)) {
        ok = stbi_write_jpg(path, img->width, img->height, 4, packed, 95);
    } else {
        ok = stbi_write_png(path, img->width, img->height, 4, packed, (int)row_bytes);
    }

    free(packed);
    return ok ? 0 : -1;
}

int cl_image_generate_pattern(cl_image_t *out, int width, int height) {
    if (cl_image_alloc(out, width, height) != 0) {
        return -1;
    }

    /*
     * Deterministic rich synthetic test pattern:
     * combines smooth gradients, sharp checkerboard edges, concentric rings,
     * and non-trivial alpha values to thoroughly exercise Grayscale, Sobel, and Blur.
     */
    double cx = width * 0.5;
    double cy = height * 0.5;
    double max_r = hypot(cx, cy);
    if (max_r < 1.0) max_r = 1.0;

    for (int y = 0; y < height; y++) {
        uint8_t *row = out->data + (size_t)y * out->stride;
        for (int x = 0; x < width; x++) {
            uint8_t r = (uint8_t)((x * 255) / (width > 1 ? width - 1 : 1));
            uint8_t g = (uint8_t)((y * 255) / (height > 1 ? height - 1 : 1));
            uint8_t b = (uint8_t)(((x ^ y) * 17) & 0xFF);

            /* High-contrast geometric shapes for Sobel edges */
            int checker = ((x >> 5) + (y >> 5)) & 1;
            double dist = hypot(x - cx, y - cy) / max_r;
            if (dist > 0.22 && dist < 0.36) {
                r = checker ? 245 : 20;
                g = checker ? 210 : 35;
                b = checker ? 40 : 220;
            } else if ((x > width / 6 && x < width / 3) &&
                       (y > height / 6 && y < height / 2)) {
                r = 250;
                g = 70;
                b = 60;
            }

            row[x * 4 + 0] = r;
            row[x * 4 + 1] = g;
            row[x * 4 + 2] = b;
            row[x * 4 + 3] = (uint8_t)(200 + ((x + y) % 56));
        }
    }
    return 0;
}

int cl_image_compare_exact(const cl_image_t *a, const cl_image_t *b,
                            int *first_x, int *first_y, int *first_ch) {
    if (!a || !b || !a->data || !b->data) {
        return -1;
    }
    if (a->width != b->width || a->height != b->height) {
        return -1;
    }

    for (int y = 0; y < a->height; y++) {
        const uint8_t *ra = a->data + (size_t)y * a->stride;
        const uint8_t *rb = b->data + (size_t)y * b->stride;
        for (int x = 0; x < a->width; x++) {
            for (int c = 0; c < 4; c++) {
                if (ra[x * 4 + c] != rb[x * 4 + c]) {
                    if (first_x) *first_x = x;
                    if (first_y) *first_y = y;
                    if (first_ch) *first_ch = c;
                    return 1;
                }
            }
        }
    }
    return 0;
}
