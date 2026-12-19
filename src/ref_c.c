#include "cachelens.h"

#include <stdlib.h>

static inline uint8_t calc_luma(const uint8_t *px) {
    return (uint8_t)((77U * px[0] + 150U * px[1] + 29U * px[2]) >> 8);
}

uint64_t gray_c_ref(const uint8_t *src, uint8_t *dst,
                    int width, int height, int stride) {
    if (!src || !dst || width <= 0 || height <= 0) {
        return 0;
    }

    for (int y = 0; y < height; y++) {
        const uint8_t *srow = src + (size_t)y * stride;
        uint8_t *drow = dst + (size_t)y * stride;
        for (int x = 0; x < width; x++) {
            uint8_t luma = calc_luma(&srow[x * 4]);
            drow[x * 4 + 0] = luma;
            drow[x * 4 + 1] = luma;
            drow[x * 4 + 2] = luma;
            drow[x * 4 + 3] = srow[x * 4 + 3];
        }
    }
    return (uint64_t)width * (uint64_t)height;
}

uint64_t sobel_c_ref(const uint8_t *src, uint8_t *dst,
                     int width, int height, int stride) {
    if (!src || !dst || width <= 0 || height <= 0) {
        return 0;
    }

    for (int y = 0; y < height; y++) {
        const uint8_t *srow = src + (size_t)y * stride;
        uint8_t *drow = dst + (size_t)y * stride;

        for (int x = 0; x < width; x++) {
            if (x == 0 || x == width - 1 || y == 0 || y == height - 1) {
                drow[x * 4 + 0] = 0;
                drow[x * 4 + 1] = 0;
                drow[x * 4 + 2] = 0;
                drow[x * 4 + 3] = srow[x * 4 + 3];
                continue;
            }

            const uint8_t *r0 = src + (size_t)(y - 1) * stride;
            const uint8_t *r1 = srow;
            const uint8_t *r2 = src + (size_t)(y + 1) * stride;

            int p00 = calc_luma(&r0[(x - 1) * 4]);
            int p01 = calc_luma(&r0[(x + 0) * 4]);
            int p02 = calc_luma(&r0[(x + 1) * 4]);
            int p10 = calc_luma(&r1[(x - 1) * 4]);
            int p12 = calc_luma(&r1[(x + 1) * 4]);
            int p20 = calc_luma(&r2[(x - 1) * 4]);
            int p21 = calc_luma(&r2[(x + 0) * 4]);
            int p22 = calc_luma(&r2[(x + 1) * 4]);

            int gx = -p00 + p02 - 2 * p10 + 2 * p12 - p20 + p22;
            int gy = -p00 - 2 * p01 - p02 + p20 + 2 * p21 + p22;
            int mag = abs(gx) + abs(gy);
            if (mag > 255) {
                mag = 255;
            }

            drow[x * 4 + 0] = (uint8_t)mag;
            drow[x * 4 + 1] = (uint8_t)mag;
            drow[x * 4 + 2] = (uint8_t)mag;
            drow[x * 4 + 3] = r1[x * 4 + 3];
        }
    }
    return (uint64_t)width * (uint64_t)height;
}

uint64_t blur_c_ref(const uint8_t *src, uint8_t *dst,
                    int width, int height, int stride) {
    if (!src || !dst || width <= 0 || height <= 0) {
        return 0;
    }

    for (int y = 0; y < height; y++) {
        const uint8_t *srow = src + (size_t)y * stride;
        uint8_t *drow = dst + (size_t)y * stride;

        for (int x = 0; x < width; x++) {
            if (x == 0 || x == width - 1 || y == 0 || y == height - 1) {
                drow[x * 4 + 0] = srow[x * 4 + 0];
                drow[x * 4 + 1] = srow[x * 4 + 1];
                drow[x * 4 + 2] = srow[x * 4 + 2];
                drow[x * 4 + 3] = srow[x * 4 + 3];
                continue;
            }

            const uint8_t *r0 = src + (size_t)(y - 1) * stride;
            const uint8_t *r1 = srow;
            const uint8_t *r2 = src + (size_t)(y + 1) * stride;

            uint32_t sum_r = 0, sum_g = 0, sum_b = 0;
            for (int dx = -1; dx <= 1; dx++) {
                int off = (x + dx) * 4;
                sum_r += r0[off + 0] + r1[off + 0] + r2[off + 0];
                sum_g += r0[off + 1] + r1[off + 1] + r2[off + 1];
                sum_b += r0[off + 2] + r1[off + 2] + r2[off + 2];
            }

            drow[x * 4 + 0] = (uint8_t)(sum_r / 9U);
            drow[x * 4 + 1] = (uint8_t)(sum_g / 9U);
            drow[x * 4 + 2] = (uint8_t)(sum_b / 9U);
            drow[x * 4 + 3] = r1[x * 4 + 3];
        }
    }
    return (uint64_t)width * (uint64_t)height;
}
