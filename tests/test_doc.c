/* Document analysis tests: synthetic known skew, page quad, split, blank,
 * black border, sharpness, illumination and curved deformation field. */

#include "test_util.h"

static void draw_tilted_lines(uint8_t *img, uint32_t w, uint32_t h, double deg) {
    uint32_t x, k;
    double c = cos(deg * 3.14159265358979323846 / 180.0);
    if (fabs(c) < 0.2) c = 0.2;
    memset(img, 255, (size_t)w * h);
    for (k = 0; k < 6u; ++k) {
        double y0 = 22.0 + (double)k * 16.0;
        for (x = 10; x + 10 < w; ++x) {
            double yc = y0 + ((double)x - (double)w * 0.5) * tan(deg * 3.14159265358979323846 / 180.0);
            int dy;
            for (dy = -1; dy <= 1; ++dy) {
                int yy = (int)floor(yc + 0.5) + dy;
                if (yy >= 0 && yy < (int)h) img[(size_t)yy * w + x] = 0u;
            }
        }
    }
}

static void test_skew(void) {
    const double angles[3] = {-3.0, 0.0, 2.0};
    enum { W = 160, H = 120 };
    uint8_t img[W * H], before[W * H];
    QwiView v;
    QwvSkewParams p;
    QwvSkewResult r, r2;
    QwvDiagnostic d;
    int a;
    qwv_diagnostic_init(&d);
    qwv_skew_params_init(&p);
    test_view_init(&v, img, W, H);
    for (a = 0; a < 3; ++a) {
        draw_tilted_lines(img, W, H, angles[a]);
        memcpy(before, img, sizeof(img));
        memset(&r, 0, sizeof(r));
        CHECK(qwv_estimate_skew(&v, &p, &r, NULL, &d) == QWV_OK, "skew estimate");
        CHECK(memcmp(img, before, sizeof(img)) == 0, "skew leaves source unchanged");
        CHECK(r.state == QWV_DETECTION_FOUND, "skew found on tilted text");
        CHECK(fabs(r.baseline_angle_degrees - angles[a]) <= 0.5,
              "skew baseline within 0.5 deg");
        CHECK(fabs(r.correction_angle_degrees + r.baseline_angle_degrees) < 1e-9,
              "skew correction is negative baseline");
        CHECK(r.ink_pixels > 100u, "skew ink pixels");
    }
    /* Blank image: no reliable ink, no angle applied. */
    memset(img, 255, sizeof(img));
    CHECK(qwv_estimate_skew(&v, &p, &r2, NULL, &d) == QWV_OK, "skew blank");
    CHECK(r2.state != QWV_DETECTION_FOUND && r2.confidence == 0.0,
          "skew blank not found");
}

static void test_blank_split_border(void) {
    enum { W = 96, H = 72 };
    uint8_t img[W * H], before[W * H];
    QwiView v;
    QwvBlankParams bp;
    QwvSplitParams sp;
    QwvBorderParams brp;
    QwvBlankResult br;
    QwvSplitResult sr;
    QwvBorderResult bord;
    QwvDiagnostic d;
    uint32_t x, y;
    qwv_diagnostic_init(&d);
    qwv_blank_params_init(&bp);
    qwv_split_params_init(&sp);
    qwv_border_params_init(&brp);
    test_view_init(&v, img, W, H);
    /* Blank white. */
    memset(img, 255, sizeof(img));
    memcpy(before, img, sizeof(img));
    CHECK(qwv_detect_blank(&v, &bp, &br, NULL, &d) == QWV_OK, "blank white");
    CHECK(br.state == QWV_DETECTION_FOUND && br.is_blank == 1, "white is blank");
    CHECK(qwv_detect_split(&v, &sp, &sr, NULL, &d) == QWV_OK, "split white");
    CHECK(sr.state != QWV_DETECTION_FOUND, "white has no split");
    CHECK(qwv_detect_black_border(&v, &brp, &bord, NULL, &d) == QWV_OK, "border white");
    CHECK(bord.top == 0u && bord.bottom == 0u && bord.left == 0u && bord.right == 0u,
          "white has no black border");
    CHECK(memcmp(img, before, sizeof(img)) == 0, "blank/split/border source unchanged");
    /* Dark text-like bars. */
    memset(img, 255, sizeof(img));
    for (y = 15; y < 55; y += 5) for (x = 12; x < 84; x += 1) img[y * W + x] = 0u;
    CHECK(qwv_detect_blank(&v, &bp, &br, NULL, &d) == QWV_OK, "blank text");
    CHECK(br.state == QWV_DETECTION_FOUND && br.is_blank == 0, "text page not blank");
    /* Low-contrast noisy page: not auto-deleted. */
    memset(img, 125, sizeof(img));
    for (y = 0; y < H; ++y) for (x = 0; x < W; ++x) img[y * W + x] = (uint8_t)(120u + ((x + y) % 11u));
    CHECK(qwv_detect_blank(&v, &bp, &br, NULL, &d) == QWV_OK, "blank low contrast");
    CHECK(br.is_blank == 0 && br.state != QWV_DETECTION_FOUND, "low contrast not auto-blank");
    /* Two pages with a dark gutter around x=44..48. */
    memset(img, 255, sizeof(img));
    for (y = 0; y < H; ++y) for (x = 44; x <= 48; ++x) img[y * W + x] = 0u;
    CHECK(qwv_detect_split(&v, &sp, &sr, NULL, &d) == QWV_OK, "split gutter");
    CHECK(sr.state == QWV_DETECTION_FOUND, "gutter found");
    CHECK(sr.split_x >= 43.0 && sr.split_x <= 49.0, "gutter split location");
    /* Black border 5 pixels on each side. */
    memset(img, 255, sizeof(img));
    for (y = 0; y < H; ++y) for (x = 0; x < W; ++x) {
        if (x < 5 || y < 5 || x >= W - 5 || y >= H - 5) img[y * W + x] = 0u;
    }
    CHECK(qwv_detect_black_border(&v, &brp, &bord, NULL, &d) == QWV_OK, "black border");
    CHECK(bord.state == QWV_DETECTION_FOUND, "black border found");
    CHECK(bord.top >= 4u && bord.top <= 6u && bord.bottom >= 4u && bord.bottom <= 6u &&
              bord.left >= 4u && bord.left <= 6u && bord.right >= 4u && bord.right <= 6u,
          "black border widths ~5");
}

static void test_document_quad(void) {
    enum { W = 112, H = 84 };
    uint8_t img[W * H], before[W * H];
    QwiView v;
    QwvQuadParams p;
    QwvQuadResult r;
    QwvDiagnostic d;
    uint32_t x, y;
    qwv_diagnostic_init(&d);
    qwv_quad_params_init(&p);
    p.polarity = QWV_PAGE_POLARITY_LIGHT;
    p.min_confidence = 0.30;
    p.min_area_fraction = 0.15;
    test_view_init(&v, img, W, H);
    memset(img, 28, sizeof(img));
    for (y = 14; y < 70; ++y) {
        for (x = 16; x < 96; ++x) img[y * W + x] = 220u;
    }
    /* Add dark "text" inside the page, not touching its boundary. */
    for (y = 24; y < 60; y += 8) for (x = 24; x < 88; x += 2) img[y * W + x] = 30u;
    memcpy(before, img, sizeof(img));
    memset(&r, 0, sizeof(r));
    CHECK(qwv_detect_document_quad(&v, &p, &r, NULL, &d) == QWV_OK, "document quad");
    CHECK(memcmp(img, before, sizeof(img)) == 0, "document quad leaves source unchanged");
    CHECK(r.state == QWV_DETECTION_FOUND, "document quad found");
    CHECK(fabs(r.corners[0].x - 16.5) <= 2.0 && fabs(r.corners[0].y - 14.5) <= 2.0 &&
              fabs(r.corners[1].x - 95.5) <= 2.0 && fabs(r.corners[1].y - 14.5) <= 2.0 &&
              fabs(r.corners[2].x - 95.5) <= 2.0 && fabs(r.corners[2].y - 69.5) <= 2.0 &&
              fabs(r.corners[3].x - 16.5) <= 2.0 && fabs(r.corners[3].y - 69.5) <= 2.0,
          "document quad corners");
    CHECK(r.homography[8] == 1.0, "document quad homography normalised");
    /* Blank frame: no confident page quad. */
    memset(img, 128, sizeof(img));
    memset(&r, 0, sizeof(r));
    CHECK(qwv_detect_document_quad(&v, &p, &r, NULL, &d) == QWV_OK, "document quad blank");
    CHECK(r.state != QWV_DETECTION_FOUND, "blank frame not accepted");
}

static void test_sharpness_illumination(void) {
    enum { W = 96, H = 96 };
    uint8_t sharp[W * H], smooth[W * H], grad[W * H];
    QwiView v;
    QwvSharpnessParams sp;
    QwvSharpnessResult sr, sr2;
    QwvIlluminationParams ip;
    QwvIlluminationResult ir, ir2;
    QwvDiagnostic d;
    uint32_t x, y;
    qwv_diagnostic_init(&d);
    qwv_sharpness_params_init(&sp);
    qwv_illumination_params_init(&ip);
    ip.tile_size = 32u;
    ip.shadow_ratio_threshold = 0.45;
    for (y = 0; y < H; ++y) for (x = 0; x < W; ++x) {
        sharp[y * W + x] = (((x / 4u) + (y / 4u)) & 1u) ? 255u : 0u;
        smooth[y * W + x] = (uint8_t)((x * 255u) / (W - 1u));
        grad[y * W + x] = (uint8_t)(20u + (x * 200u) / (W - 1u));
    }
    test_view_init(&v, sharp, W, H);
    CHECK(qwv_assess_sharpness(&v, &sp, &sr, NULL, &d) == QWV_OK, "sharpness sharp");
    CHECK(sr.state == QWV_DETECTION_FOUND && sr.mean_gradient > 0.05, "sharp gradient high");
    test_view_init(&v, smooth, W, H);
    CHECK(qwv_assess_sharpness(&v, &sp, &sr2, NULL, &d) == QWV_OK, "sharpness smooth");
    CHECK(sr.mean_gradient > sr2.mean_gradient * 4.0, "sharp > smooth gradient");
    test_view_init(&v, grad, W, H);
    CHECK(qwv_assess_illumination(&v, &ip, &ir, NULL, &d) == QWV_OK, "illumination gradient");
    CHECK(ir.background_min < 100.0 && ir.background_max > 180.0, "illumination bg range");
    CHECK(ir.uniformity < 0.95, "illumination nonuniform");
    CHECK(ir.shadow_fraction > 0.0, "illumination shadow tiles");
    memset(grad, 200, sizeof(grad));
    CHECK(qwv_assess_illumination(&v, &ip, &ir2, NULL, &d) == QWV_OK, "illumination flat");
    CHECK(ir2.uniformity > 0.99 && ir2.shadow_fraction == 0.0, "illumination flat uniform");
}

static void test_dewarp_field(void) {
    enum { W = 240, H = 180 };
    uint8_t img[W * H];
    QwiView v;
    QwvDewarpParams p;
    QwvDewarpResult r;
    double shift[W];
    QwvDiagnostic d;
    uint32_t x, y, k;
    qwv_diagnostic_init(&d);
    qwv_dewarp_params_init(&p);
    p.band_width = 48u;
    /* Straight text bars. */
    memset(img, 255, sizeof(img));
    for (k = 0; k < 7u; ++k) {
        uint32_t y0 = 24u + k * 20u;
        if (y0 + 2u >= H) break;
        for (x = 8; x + 8 < W; ++x) for (y = 0; y < 3u; ++y) img[(y0 + y) * W + x] = 0u;
    }
    test_view_init(&v, img, W, H);
    CHECK(qwv_estimate_dewarp(&v, &p, shift, W, &r, NULL, &d) == QWV_OK, "dewarp straight");
    CHECK(r.state != QWV_DETECTION_FOUND, "straight image has no curvature field");
    /* Curved bars: per-column vertical displacement of a smooth bend. */
    memset(img, 255, sizeof(img));
    for (x = 8; x + 8 < W; ++x) {
        double dx = ((double)x - (double)W * 0.5) / ((double)W * 0.5);
        double bend = 18.0 * (dx * dx - 0.35);
        for (k = 0; k < 7u; ++k) {
            double yc = 24.0 + (double)k * 20.0 + bend;
            int yy;
            for (yy = -1; yy <= 1; ++yy) {
                int py = (int)floor(yc + 0.5) + yy;
                if (py >= 0 && py < (int)H) img[(size_t)py * W + x] = 0u;
            }
        }
    }
    test_view_init(&v, img, W, H);
    CHECK(qwv_estimate_dewarp(&v, &p, shift, W, &r, NULL, &d) == QWV_OK, "dewarp curved");
    CHECK(r.state == QWV_DETECTION_FOUND, "curved field found");
    CHECK(r.max_shift - r.min_shift > 2.0, "curved field has variation");
}

int main(void) {
    test_skew();
    test_blank_split_border();
    test_document_quad();
    test_sharpness_illumination();
    test_dewarp_field();
    return test_summary("vision_doc_test");
}
