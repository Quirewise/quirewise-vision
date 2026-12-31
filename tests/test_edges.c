/* Edge tests: signed Sobel/Scharr on a step/extremes and Canny locality. */

#include "test_util.h"

static void test_sobel_scharr(void) {
    enum { W = 7, H = 5 };
    uint8_t img[W * H];
    uint8_t zeros[W * H], ones[W * H];
    uint8_t rgb[W * H * 3];
    float gx[W * H], gy[W * H], mag[W * H];
    float gx2[W * H], gy2[W * H];
    QwiView v, z, o;
    QwvGradientMap gm;
    QwvDiagnostic diag;
    uint32_t x, y;
    for (y = 0; y < H; ++y) {
        for (x = 0; x < W; ++x) {
            img[y * W + x] = x < 3u ? 0u : 255u;
            zeros[y * W + x] = 0u;
            ones[y * W + x] = 255u;
        }
    }
    test_view_init(&v, img, W, H);
    memset(&gm, 0, sizeof(gm));
    gm.gx = gx; gm.gy = gy; gm.magnitude = mag;
    qwv_diagnostic_init(&diag);
    CHECK(qwv_sobel(&v, &gm, NULL, &diag) == QWV_OK, "sobel step");
    CHECK(gm.width == W && gm.height == H, "gradient dimensions");
    for (y = 0; y < H; ++y) {
        for (x = 0; x < W; ++x) {
            double ex = (x == 2u || x == 3u) ? 0.5 : 0.0;
            CHECK(fabs((double)gx[y * W + x] - ex) < 1e-5,
                  "sobel Gx step value");
            CHECK(fabs((double)gy[y * W + x]) < 1e-5, "sobel Gy zero");
            CHECK(fabs((double)mag[y * W + x] - fabs(ex)) < 1e-5,
                  "sobel magnitude");
        }
    }
    /* Scharr uses the same normalized derivative scale. */
    gm.gx = gx2; gm.gy = gy2; gm.magnitude = NULL;
    CHECK(qwv_scharr(&v, &gm, NULL, &diag) == QWV_OK, "scharr step");
    for (y = 0; y < H; ++y) {
        for (x = 0; x < W; ++x) {
            double ex = (x == 2u || x == 3u) ? 0.5 : 0.0;
            CHECK(fabs((double)gx2[y * W + x] - ex) < 1e-5,
                  "scharr Gx step value");
            CHECK(fabs((double)gy2[y * W + x]) < 1e-5, "scharr Gy zero");
        }
    }
    /* All-zero and all-maximum inputs: no bias/clamp artefact. */
    test_view_init(&z, zeros, W, H);
    test_view_init(&o, ones, W, H);
    gm.gx = gx; gm.gy = gy; gm.magnitude = mag;
    CHECK(qwv_sobel(&z, &gm, NULL, &diag) == QWV_OK, "sobel zero image");
    {
        uint32_t i;
        for (i = 0; i < W * H; ++i) CHECK(fabs((double)gx[i]) < 1e-6 && fabs((double)gy[i]) < 1e-6, "zero image gradient zero");
    }
    CHECK(qwv_scharr(&o, &gm, NULL, &diag) == QWV_OK, "scharr one image");
    {
        uint32_t i;
        for (i = 0; i < W * H; ++i) CHECK(fabs((double)gx[i]) < 1e-6 && fabs((double)gy[i]) < 1e-6, "one image gradient zero");
    }
    /* Output overlap and invalid parameters. */
    gm.gx = (float *)img; gm.gy = gy; gm.magnitude = NULL;
    {
        QwiView bad;
        memset(rgb, 0, sizeof(rgb));
        CHECK(qwimg_view_init(&bad, rgb, W, H, 3u, QWI_TYPE_U8, QWI_ALPHA_NONE, 0u) == QWI_OK,
              "RGB view init for rejection test");
        CHECK(qwv_sobel(&bad, &gm, NULL, &diag) == QWV_ERR_UNSUPPORTED,
              "RGB view unsupported");
    }
    gm.gx = gx; gm.gy = gy; gm.magnitude = NULL;
    CHECK(qwv_sobel(&v, &gm, NULL, &diag) == QWV_OK, "sobel reset");
}

static void test_canny(void) {
    enum { W = 24, H = 20 };
    uint8_t img[W * H], out[W * H];
    uint8_t before[W * H];
    QwiView sv, ev;
    QwvCannyParams cp;
    QwvDiagnostic diag;
    uint32_t x, y;
    int edges = 0;
    for (y = 0; y < H; ++y) {
        for (x = 0; x < W; ++x) img[y * W + x] = 255u;
    }
    for (y = 6; y < 14; ++y) {
        for (x = 8; x < 15; ++x) img[y * W + x] = 0u;
    }
    memcpy(before, img, sizeof(img));
    test_view_init(&sv, img, W, H);
    test_view_init(&ev, out, W, H);
    qwv_diagnostic_init(&diag);
    qwv_canny_params_init(&cp);
    cp.gaussian_radius = 1u;
    cp.gaussian_sigma = 1.0;
    cp.low_threshold = 0.03;
    cp.high_threshold = 0.08;
    CHECK(qwv_canny(&sv, &ev, &cp, NULL, &diag) == QWV_OK, "canny");
    CHECK(memcmp(img, before, sizeof(img)) == 0, "canny leaves source unchanged");
    for (y = 0; y < H; ++y) {
        for (x = 0; x < W; ++x) {
            if (out[y * W + x] != 0u) {
                CHECK(out[y * W + x] == 255u, "canny output binary");
                edges++;
                CHECK(x >= 6u && x <= 16u && y >= 4u && y <= 15u,
                      "canny edge near rectangle boundary");
            }
        }
    }
    CHECK(edges >= 8, "canny produces a boundary chain");
    CHECK(out[0] == 0u && out[W * H - 1u] == 0u, "canny far background zero");
    /* Invalid parameters and overlap. */
    cp.high_threshold = 0.01;
    CHECK(qwv_canny(&sv, &ev, &cp, NULL, &diag) == QWV_ERR_INVALID_ARGUMENT,
          "canny high < low rejected");
    cp.high_threshold = 0.08;
    {
        QwiView same = sv;
        CHECK(qwv_canny(&sv, &same, &cp, NULL, &diag) == QWV_ERR_ALIAS,
              "canny overlap rejected");
    }
}

int main(void) {
    test_sobel_scharr();
    test_canny();
    return test_summary("vision_edges_test");
}
