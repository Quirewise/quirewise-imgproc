#ifndef QUIREWISE_IMGPROC_TEST_UTIL_H
#define QUIREWISE_IMGPROC_TEST_UTIL_H

#include "quirewise/imgproc/imgproc.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int g_failures = 0;
static int g_checks = 0;

#define CHECK(cond, msg)                                                     \
    do {                                                                     \
        ++g_checks;                                                          \
        if (!(cond)) {                                                       \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, msg);    \
            ++g_failures;                                                    \
        }                                                                    \
    } while (0)

static int test_summary(const char *name) {
    if (g_failures != 0) {
        fprintf(stderr, "%s: %d of %d check(s) failed\n", name, g_failures,
                g_checks);
        return 1;
    }
    printf("%s: %d check(s) passed\n", name, g_checks);
    return 0;
}

static inline int close_enough(double a, double b, double eps) {
    return fabs(a - b) <= eps;
}

static inline void fill_u8_pattern(uint8_t *p, size_t n, unsigned seed) {
    size_t i;
    for (i = 0; i < n; ++i) {
        p[i] = (uint8_t)((i * 7u + seed * 13u + 3u) & 0xFFu);
    }
}

#endif
