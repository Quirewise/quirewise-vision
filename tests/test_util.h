#ifndef QUIREWISE_VISION_TEST_UTIL_H
#define QUIREWISE_VISION_TEST_UTIL_H

#include "quirewise/vision/vision.h"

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

static inline int test_summary(const char *name) {
    if (g_failures != 0) {
        fprintf(stderr, "%s: %d of %d check(s) failed\n", name, g_failures,
                g_checks);
        return 1;
    }
    printf("%s: %d check(s) passed\n", name, g_checks);
    return 0;
}

static inline int test_field(double v) {
    return isfinite(v);
}

static inline void test_view_init(QwiView *v, uint8_t *data, uint32_t w,
                                  uint32_t h) {
    CHECK(qwimg_view_init(v, data, w, h, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE, 0u) ==
              QWI_OK,
          "u8 gray view init");
}

#endif
