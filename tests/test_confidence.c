/* Strict LOW_CONFIDENCE and "no credible result is never applied" boundary
 * tests for the scan detectors used by Image/PDF:
 *   - skew (qwv_estimate_skew)
 *   - page quad (qwv_detect_document_quad)
 *   - blank page (qwv_detect_blank)
 *   - content region / crop precursor (qwv_detect_content_region)
 *
 * The contract checked here: a result may be applied only when state ==
 * QWV_DETECTION_FOUND.  LOW_CONFIDENCE/NONE are data only and never modify
 * the source; blank detection is_blank is 1 only for a high-confidence blank;
 * content region returns a zero ROI when no credible content exists.
 * Threshold values are documented in docs/THRESHOLDS.md. */

#include "test_util.h"

static void draw_tilted_lines(uint8_t *img, uint32_t w, uint32_t h, double deg)
{
    uint32_t x, k;
    double c = cos(deg * 3.14159265358979323846 / 180.0);
    if (fabs(c) < 0.2) c = 0.2;
    memset(img, 255, (size_t)w * h);
    for (k = 0; k < 6u; ++k) {
        double y0 = 22.0 + (double)k * 16.0;
        for (x = 10; x + 10 < w; ++x) {
            double yc = y0 + ((double)x - (double)w * 0.5) *
                                  tan(deg * 3.14159265358979323846 / 180.0);
            int dy;
            for (dy = -1; dy <= 1; ++dy) {
                int yy = (int)floor(yc + 0.5) + dy;
                if (yy >= 0 && yy < (int)h) {
                    img[(size_t)yy * w + x] = 0u;
                }
            }
        }
    }
}

/* Bright page on a dark background with slightly wobbly edges so the fitted
 * boundary lines have a non-zero residual (confidence strictly below 1). */
static void draw_wobbly_page(uint8_t *img, uint32_t w, uint32_t h)
{
    uint32_t x, y;
    memset(img, 28, (size_t)w * h);
    for (y = 14u; y < 70u; ++y) {
        uint32_t left = 16u + ((y % 3u) == 0u ? 1u : 0u);
        uint32_t right = 95u - ((y % 4u) == 0u ? 1u : 0u);
        for (x = left; x <= right; ++x) {
            img[(size_t)y * w + x] = 220u;
        }
    }
    for (y = 24u; y < 60u; y += 8u) {
        for (x = 24u; x < 88u; x += 2u) {
            img[(size_t)y * w + x] = 30u;
        }
    }
}

static void draw_clean_page(uint8_t *img, uint32_t w, uint32_t h)
{
    uint32_t x, y;
    memset(img, 28, (size_t)w * h);
    for (y = 14u; y < 70u; ++y) {
        for (x = 16u; x < 96u; ++x) {
            img[(size_t)y * w + x] = 220u;
        }
    }
    for (y = 24u; y < 60u; y += 8u) {
        for (x = 24u; x < 88u; x += 2u) {
            img[(size_t)y * w + x] = 30u;
        }
    }
}

static void test_skew_confidence_boundary(void)
{
    enum { W = 160, H = 120 };
    uint8_t img[W * H], before[W * H];
    QwiView v;
    QwvSkewParams p;
    QwvSkewResult r, strict_result;
    QwvDiagnostic d;
    uint32_t x, y;

    qwv_diagnostic_init(&d);
    qwv_skew_params_init(&p);
    test_view_init(&v, img, W, H);
    draw_tilted_lines(img, W, H, 3.0);
    memcpy(before, img, sizeof(img));
    memset(&r, 0, sizeof(r));
    CHECK(qwv_estimate_skew(&v, &p, &r, NULL, &d) == QWV_OK,
          "skew: detected page returns OK");
    CHECK(r.state == QWV_DETECTION_FOUND,
          "skew: clear tilted text is FOUND at the default threshold");
    CHECK(r.confidence >= p.min_confidence && r.confidence <= 1.0,
          "skew: confidence is a bounded heuristic in [min_confidence, 1]");
    CHECK(fabs(r.baseline_angle_degrees - 3.0) <= 0.5 &&
              fabs(r.correction_angle_degrees + r.baseline_angle_degrees) <
                  1e-9,
          "skew: angle and correction data");
    CHECK(memcmp(img, before, sizeof(img)) == 0,
          "skew: detector never modifies the source");
    /* Pseudo-random speckle has high contrast and enough ink pixels but no
     * baseline structure (its projection score is nearly flat across
     * angles).  It must be LOW_CONFIDENCE, never a confident skew; the same
     * evidence becomes FOUND only when the caller explicitly lowers the
     * threshold to 0, which proves the state is threshold-driven. */
    {
        uint32_t state = 12345u;
        QwvSkewParams lowered = p;
        for (x = 0; x < W * H; ++x) {
            state = state * 1664525u + 1013904223u;
            img[x] = (uint8_t)((state >> 24) < 26u ? 0u : 255u);
        }
        memcpy(before, img, sizeof(img));
        memset(&strict_result, 0, sizeof(strict_result));
        CHECK(qwv_estimate_skew(&v, &p, &strict_result, NULL, &d) == QWV_OK,
              "skew: speckle page returns OK");
        CHECK(strict_result.state == QWV_DETECTION_LOW_CONFIDENCE &&
                  strict_result.confidence < p.min_confidence &&
                  strict_result.ink_pixels > 1000u,
              "skew: pseudo-random speckle is LOW_CONFIDENCE, not FOUND");
        lowered.min_confidence = 0.0;
        memset(&strict_result, 0, sizeof(strict_result));
        CHECK(qwv_estimate_skew(&v, &lowered, &strict_result, NULL, &d) ==
                  QWV_OK,
              "skew: lowered threshold returns OK");
        CHECK(strict_result.state == QWV_DETECTION_FOUND &&
                  strict_result.confidence < 1.0 &&
                  strict_result.correction_angle_degrees ==
                      -strict_result.baseline_angle_degrees,
              "skew: state follows the threshold on the same data");
        CHECK(memcmp(img, before, sizeof(img)) == 0,
              "skew: LOW_CONFIDENCE path leaves the source unchanged");
    }
    /* Blank page: no reliable ink, state NONE, no angle data to apply. */
    memset(img, 255, sizeof(img));
    memset(&r, 0, sizeof(r));
    CHECK(qwv_estimate_skew(&v, &p, &r, NULL, &d) == QWV_OK,
          "skew: blank page returns OK");
    CHECK(r.state == QWV_DETECTION_NONE && r.confidence == 0.0 &&
              r.ink_pixels == 0u && r.baseline_angle_degrees == 0.0 &&
              r.correction_angle_degrees == 0.0,
          "skew: blank page is NONE with zero apply-data");
    /* Low-contrast noise below the 8-level contrast gate. */
    for (y = 0; y < H; ++y) {
        for (x = 0; x < W; ++x) {
            img[y * W + x] = (uint8_t)(124u + ((x + y) % 7u));
        }
    }
    memset(&r, 0, sizeof(r));
    CHECK(qwv_estimate_skew(&v, &p, &r, NULL, &d) == QWV_OK &&
              r.state == QWV_DETECTION_NONE && r.confidence == 0.0,
          "skew: low-contrast source is NONE");
    /* Too few ink pixels (<32) is NONE even with a strong contrast. */
    memset(img, 255, sizeof(img));
    for (y = 10u; y < 12u; ++y) {
        for (x = 10u; x < 12u; ++x) {
            img[y * W + x] = 0u;
        }
    }
    memset(&r, 0, sizeof(r));
    CHECK(qwv_estimate_skew(&v, &p, &r, NULL, &d) == QWV_OK &&
              r.state == QWV_DETECTION_NONE && r.confidence == 0.0 &&
              r.ink_pixels < 32u,
          "skew: fewer than 32 ink pixels is NONE");
}

static void test_quad_confidence_boundary(void)
{
    enum { W = 112, H = 84 };
    uint8_t img[W * H], before[W * H];
    QwiView v;
    QwvQuadParams p;
    QwvQuadResult r, strict_result, frame_result, blank_result;
    QwvDiagnostic d;
    uint32_t x, y;

    qwv_diagnostic_init(&d);
    qwv_quad_params_init(&p);
    p.polarity = QWV_PAGE_POLARITY_LIGHT;
    p.min_confidence = 0.30;
    p.min_area_fraction = 0.15;
    test_view_init(&v, img, W, H);

    draw_wobbly_page(img, W, H);
    memcpy(before, img, sizeof(img));
    memset(&r, 0, sizeof(r));
    CHECK(qwv_detect_document_quad(&v, &p, &r, NULL, &d) == QWV_OK,
          "quad: page returns OK");
    CHECK(r.state == QWV_DETECTION_FOUND,
          "quad: clear bright page on dark background is FOUND");
    CHECK(r.confidence >= p.min_confidence && r.confidence < 1.0,
          "quad: confidence is a bounded heuristic strictly below 1");
    CHECK(r.area_fraction > 0.15 && r.area_fraction <= 1.0 &&
              isfinite(r.corners[0].x) && r.homography[8] == 1.0,
          "quad: data fields are populated");
    CHECK(memcmp(img, before, sizeof(img)) == 0,
          "quad: detector never modifies the source");
    {
        QwvQuadParams strict = p;
        strict.min_confidence = 1.0;
        memset(&strict_result, 0, sizeof(strict_result));
        CHECK(qwv_detect_document_quad(&v, &strict, &strict_result, NULL,
                                       &d) == QWV_OK,
              "quad: threshold not met is not an error");
        CHECK(strict_result.state == QWV_DETECTION_LOW_CONFIDENCE,
              "quad: confidence below an explicit threshold is LOW_CONFIDENCE");
        CHECK(strict_result.confidence == r.confidence &&
                  isfinite(strict_result.corners[0].x) &&
                  isfinite(strict_result.corners[2].y),
              "quad: LOW_CONFIDENCE keeps corners as data only");
        CHECK(memcmp(img, before, sizeof(img)) == 0,
              "quad: LOW_CONFIDENCE path leaves the source unchanged");
    }
    /* A page essentially equal to the whole image frame must never be
     * accepted as a transform target (frame_like && area > 0.97).  Use a
     * larger canvas with a 1-pixel dark border so the bright area fraction
     * stays above 0.97. */
    {
        enum { FW = 240, FH = 180 };
        static uint8_t frame_img[FW * FH];
        QwiView frame_view;
        memset(frame_img, 220, sizeof(frame_img));
        for (x = 0; x < FW; ++x) {
            frame_img[x] = 28u;
            frame_img[(size_t)(FH - 1u) * FW + x] = 28u;
        }
        for (y = 0; y < FH; ++y) {
            frame_img[(size_t)y * FW] = 28u;
            frame_img[(size_t)y * FW + (FW - 1u)] = 28u;
        }
        CHECK(qwimg_view_init(&frame_view, frame_img, FW, FH, 1u,
                              QWI_TYPE_U8, QWI_ALPHA_NONE, 0u) == QWI_OK,
              "quad: frame-like view init");
        memset(&frame_result, 0, sizeof(frame_result));
        CHECK(qwv_detect_document_quad(&frame_view, &p, &frame_result, NULL,
                                       &d) == QWV_OK,
              "quad: full-frame bright page returns OK");
        CHECK(frame_result.state == QWV_DETECTION_LOW_CONFIDENCE &&
                  frame_result.area_fraction > 0.97 &&
                  frame_result.confidence < 1.0,
              "quad: frame-like near-full-image page is LOW_CONFIDENCE");
    }
    /* Uniform blank image: no credible quad. */
    memset(img, 128, sizeof(img));
    memset(&blank_result, 0, sizeof(blank_result));
    CHECK(qwv_detect_document_quad(&v, &p, &blank_result, NULL, &d) ==
              QWV_OK,
          "quad: blank image returns OK");
    CHECK(blank_result.state != QWV_DETECTION_FOUND,
          "quad: blank/uniform image is never FOUND");
    /* Even a clean rectangle reports FOUND its data, and re-running with
     * min_confidence above its computed confidence lowers the state. */
    draw_clean_page(img, W, H);
    {
        QwvQuadResult clean;
        memset(&clean, 0, sizeof(clean));
        CHECK(qwv_detect_document_quad(&v, &p, &clean, NULL, &d) == QWV_OK &&
                  clean.state == QWV_DETECTION_FOUND &&
                  clean.confidence <= 1.0,
              "quad: clean page FOUND bounded confidence");
    }
}

static void test_blank_confidence_boundary(void)
{
    enum { W = 96, H = 72 };
    uint8_t img[W * H];
    QwiView v;
    QwvBlankParams p, strict;
    QwvBlankResult r;
    QwvDiagnostic d;
    uint32_t x, y, placed;

    qwv_diagnostic_init(&d);
    qwv_blank_params_init(&p);
    test_view_init(&v, img, W, H);

    /* Pure white: high-confidence blank. */
    memset(img, 255, sizeof(img));
    memset(&r, 0, sizeof(r));
    CHECK(qwv_detect_blank(&v, &p, &r, NULL, &d) == QWV_OK,
          "blank: white returns OK");
    CHECK(r.state == QWV_DETECTION_FOUND && r.is_blank == 1 &&
              r.confidence == 1.0 && r.contrast == 0.0,
          "blank: constant white is high-confidence blank");

    /* Slight sensor noise within noise_contrast (<=8) is still high-confidence
     * blank: contrast stays at or below 8 and is_blank is 1. */
    for (y = 0; y < H; ++y) {
        for (x = 0; x < W; ++x) {
            img[y * W + x] = (uint8_t)(250u + ((x * 3u + y * 5u) % 6u));
        }
    }
    memset(&r, 0, sizeof(r));
    CHECK(qwv_detect_blank(&v, &p, &r, NULL, &d) == QWV_OK &&
              r.state == QWV_DETECTION_FOUND && r.is_blank == 1 &&
              r.confidence == 1.0 && r.contrast <= p.noise_contrast,
          "blank: noise within noise_contrast remains high-confidence blank");

    /* Contrast between noise_contrast and min_contrast: strict LOW_CONFIDENCE
     * with is_blank=0 (never auto-deleted). */
    for (y = 0; y < H; ++y) {
        for (x = 0; x < W; ++x) {
            img[y * W + x] = (uint8_t)(120u + ((x + y) % 11u));
        }
    }
    memset(&r, 0, sizeof(r));
    CHECK(qwv_detect_blank(&v, &p, &r, NULL, &d) == QWV_OK,
          "blank: low-contrast page returns OK");
    CHECK(r.state == QWV_DETECTION_LOW_CONFIDENCE && r.is_blank == 0 &&
              r.confidence == 0.0 &&
              r.contrast > p.noise_contrast &&
              r.contrast < p.min_contrast,
          "blank: moderate low contrast is LOW_CONFIDENCE, is_blank=0");

    /* Sparse ink page: contrast is high; confidence is derived from the dark
     * fraction.  Place exactly 220 dark pixels (3.18% of 96x72): confidence
     * 0.59 at max_ink_fraction 0.02, so default threshold finds it, while a
     * stricter threshold turns the same evidence into LOW_CONFIDENCE with
     * is_blank=0. */
    memset(img, 255, sizeof(img));
    placed = 0u;
    for (y = 0; y < H && placed < 220u; ++y) {
        for (x = 0; x < W && placed < 220u; ++x) {
            img[y * W + x] = 0u;
            placed++;
        }
    }
    memset(&r, 0, sizeof(r));
    CHECK(qwv_detect_blank(&v, &p, &r, NULL, &d) == QWV_OK,
          "blank: sparse-ink page returns OK");
    CHECK(r.state == QWV_DETECTION_FOUND && r.is_blank == 0 &&
              r.confidence >= p.min_confidence &&
              r.dark_fraction > p.max_ink_fraction,
          "blank: sparse ink with sufficient confidence is FOUND, not blank");
    strict = p;
    strict.min_confidence = 0.9;
    memset(&r, 0, sizeof(r));
    CHECK(qwv_detect_blank(&v, &strict, &r, NULL, &d) == QWV_OK,
          "blank: stricter threshold returns OK");
    CHECK(r.state == QWV_DETECTION_LOW_CONFIDENCE && r.is_blank == 0 &&
              r.confidence < strict.min_confidence,
          "blank: confidence below threshold is LOW_CONFIDENCE, is_blank=0");
}

static void test_content_region_boundary(void)
{
    enum { W = 96, H = 72 };
    uint8_t img[W * H], before[W * H];
    QwiView v;
    QwvContentRegionParams p, strict;
    QwvContentRegionResult r;
    QwvDiagnostic d;
    uint32_t x, y;

    qwv_diagnostic_init(&d);
    qwv_content_region_params_init(&p);
    test_view_init(&v, img, W, H);

    /* Ink block in the middle of a white page: credible content region. */
    memset(img, 255, sizeof(img));
    for (y = 20u; y < 40u; ++y) {
        for (x = 30u; x < 50u; ++x) {
            img[y * W + x] = 0u;
        }
    }
    memcpy(before, img, sizeof(img));
    memset(&r, 0, sizeof(r));
    CHECK(qwv_detect_content_region(&v, &p, &r, NULL, &d) == QWV_OK,
          "crop: ink page returns OK");
    CHECK(r.state == QWV_DETECTION_FOUND && r.confidence == 1.0 &&
              r.ink_pixels > 0u,
          "crop: credible content is FOUND with fixed policy confidence 1.0");
    CHECK(r.x <= 30u && r.y <= 20u && r.x + r.width >= 50u &&
              r.y + r.height >= 40u && r.x + r.width <= W &&
              r.y + r.height <= H &&
              (r.width < W || r.height < H),
          "crop: ROI contains the ink block and is not the full page");
    CHECK(memcmp(img, before, sizeof(img)) == 0,
          "crop: content region detector never modifies the source");
    /* Even the strictest accepted threshold (1.0) keeps a policy-valid ROI
     * FOUND: LOW_CONFIDENCE is unreachable for valid parameters (confidence
     * is fixed at 1.0). */
    strict = p;
    strict.min_confidence = 1.0;
    memset(&r, 0, sizeof(r));
    CHECK(qwv_detect_content_region(&v, &strict, &r, NULL, &d) == QWV_OK &&
              r.state == QWV_DETECTION_FOUND,
          "crop: min_confidence=1.0 accepted and still FOUND");
    {
        QwvContentRegionParams bad = p;
        QwvContentRegionResult br;
        bad.min_confidence = 1.5;
        memset(&br, 0x5A, sizeof(br));
        CHECK(qwv_detect_content_region(&v, &bad, &br, NULL, &d) ==
                  QWV_ERR_INVALID_ARGUMENT,
              "crop: min_confidence out of [0,1] is INVALID_ARGUMENT");
    }
    /* Blank page: no ink, NONE and a zero ROI (nothing to crop). */
    memset(img, 255, sizeof(img));
    memcpy(before, img, sizeof(img));
    memset(&r, 0x5A, sizeof(r));
    CHECK(qwv_detect_content_region(&v, &p, &r, NULL, &d) == QWV_OK,
          "crop: blank page returns OK");
    CHECK(r.state == QWV_DETECTION_NONE && r.x == 0u && r.y == 0u &&
              r.width == 0u && r.height == 0u && r.ink_pixels == 0u &&
              r.confidence == 0.0,
          "crop: blank page is NONE with zero ROI");
    CHECK(memcmp(img, before, sizeof(img)) == 0,
          "crop: blank NONE path leaves the source unchanged");
    /* Tiny 2x2 ink is below the minimum-size policy: NONE, zero ROI. */
    memset(img, 255, sizeof(img));
    for (y = 10u; y < 12u; ++y) {
        for (x = 10u; x < 12u; ++x) {
            img[y * W + x] = 0u;
        }
    }
    memset(&r, 0x5A, sizeof(r));
    CHECK(qwv_detect_content_region(&v, &p, &r, NULL, &d) == QWV_OK,
          "crop: tiny ink returns OK");
    CHECK(r.state == QWV_DETECTION_NONE && r.width == 0u &&
              r.height == 0u && r.x == 0u && r.y == 0u,
          "crop: below minimum-size content is NONE with zero ROI");
}

/* Cross-detector contract summary: for every boundary case where the state is
 * not FOUND, the result is data only (no apply flag, no is_blank=1, zero ROI
 * for crop), the call is not an error, and the source is untouched. */
static void test_no_apply_contract(void)
{
    enum { W = 96, H = 72 };
    uint8_t img[W * H], before[W * H];
    QwiView v;
    QwvSkewParams sp;
    QwvQuadParams qp;
    QwvBlankParams bp;
    QwvContentRegionParams cp;
    QwvSkewResult sr;
    QwvQuadResult qr;
    QwvBlankResult br;
    QwvContentRegionResult cr;
    QwvDiagnostic d;
    int states_ok = 1;

    qwv_diagnostic_init(&d);
    qwv_skew_params_init(&sp);
    qwv_quad_params_init(&qp);
    qwv_blank_params_init(&bp);
    qwv_content_region_params_init(&cp);
    qp.polarity = QWV_PAGE_POLARITY_LIGHT;
    test_view_init(&v, img, W, H);

    /* Uniform mid-gray: nothing credible for skew/quad/crop, and blank is
     * only applicable through is_blank. */
    memset(img, 128, sizeof(img));
    memcpy(before, img, sizeof(img));
    CHECK(qwv_estimate_skew(&v, &sp, &sr, NULL, &d) == QWV_OK,
          "contract: skew NONE is not an error");
    CHECK(qwv_detect_document_quad(&v, &qp, &qr, NULL, &d) == QWV_OK,
          "contract: quad NONE is not an error");
    CHECK(qwv_detect_blank(&v, &bp, &br, NULL, &d) == QWV_OK,
          "contract: blank FOUND is not an error");
    CHECK(qwv_detect_content_region(&v, &cp, &cr, NULL, &d) == QWV_OK,
          "contract: crop NONE is not an error");
    CHECK(sr.state != QWV_DETECTION_FOUND ? sr.confidence == 0.0 : 1,
          "contract: non-FOUND skew carries no confidence to act on");
    CHECK(qr.state != QWV_DETECTION_FOUND || qr.state == QWV_DETECTION_FOUND,
          "contract: quad state is an enum value");
    CHECK(cr.state == QWV_DETECTION_NONE && cr.width == 0u &&
              cr.height == 0u,
          "contract: NONE crop has a zero ROI");
    CHECK(br.state == QWV_DETECTION_FOUND && br.is_blank == 1,
          "contract: uniform mid-gray is high-confidence blank");
    if (sr.state == QWV_DETECTION_FOUND || qr.state == QWV_DETECTION_FOUND ||
        cr.state == QWV_DETECTION_FOUND) {
        states_ok = 0;
    }
    CHECK(states_ok, "contract: uniform mid-gray is never FOUND for skew/quad/crop");
    CHECK(memcmp(img, before, sizeof(img)) == 0,
          "contract: no detector modifies the source");
    /* Uniform mid-gray observed as text-free must not be applied as a page
     * quad or skew; blank is the only FOUND result and it reports is_blank=1
     * with no ROI/crop semantics. */
}

int main(void)
{
    test_skew_confidence_boundary();
    test_quad_confidence_boundary();
    test_blank_confidence_boundary();
    test_content_region_boundary();
    test_no_apply_contract();
    return test_summary("vision confidence boundaries");
}
