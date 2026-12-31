/* Vision content-region tests: legacy crop ROI byte-parity, padding/min-size,
 * polarity, constant-page guard, budget/cancel/workspace and source safety. */

#include "test_util.h"

static uint64_t fnv1a64(const uint8_t *p, size_t n) {
    uint64_t h = UINT64_C(0xcbf29ce484222325);
    size_t i;
    for (i = 0; i < n; ++i) {
        h ^= p[i];
        h *= UINT64_C(0x100000001b3);
    }
    return h;
}

static int crop_fnw(const uint8_t *src, uint32_t w, uint32_t h, uint32_t x,
                    uint32_t y, uint32_t cw, uint32_t ch, uint64_t *out_hash) {
    QwiView sv, dv;
    QwiRect r;
    QwiDiagnostic dg;
    uint8_t *out = (uint8_t *)malloc((size_t)cw * ch);
    if (!out) return 0;
    qwimg_diagnostic_init(&dg);
    if (qwimg_view_init(&sv, (void *)src, w, h, 1u, QWI_TYPE_U8,
                      QWI_ALPHA_NONE, 0u) != QWI_OK ||
        qwimg_view_init(&dv, out, cw, ch, 1u, QWI_TYPE_U8,
                      QWI_ALPHA_NONE, 0u) != QWI_OK) {
        free(out);
        return 0;
    }
    r.x = x; r.y = y; r.width = cw; r.height = ch;
    if (qwimg_crop(&sv, &dv, &r, NULL, &dg) != QWI_OK) {
        free(out);
        return 0;
    }
    *out_hash = fnv1a64(out, (size_t)cw * ch);
    free(out);
    return 1;
}

static void test_legacy_crop_vectors(void) {
    QwiView v;
    QwvDiagnostic diag;
    QwvContentRegionParams p;
    QwvContentRegionResult r;
    uint64_t hash = 0;
    uint32_t x, y;
    qwv_diagnostic_init(&diag);
    qwv_content_region_params_init(&p);
    CHECK(p.polarity == QWV_INK_POLARITY_DARK &&
              p.border_peel_fraction == 0.10 &&
              p.dark_line_fraction == 0.90 && p.padding == 0u &&
              p.min_width == 16u && p.min_height == 16u &&
              p.min_width_fraction == 0.05 && p.min_height_fraction == 0.05 &&
              p.min_confidence == 0.0, "content region defaults");

    {
        uint8_t img[32 * 32], copy[32 * 32];
        for (y = 0; y < 32u; ++y)
            for (x = 0; x < 32u; ++x)
                img[y * 32u + x] = (y >= 8u && y < 24u && x >= 8u && x < 24u)
                                       ? 0u : 255u;
        memcpy(copy, img, sizeof(img));
        test_view_init(&v, img, 32u, 32u);
        memset(&r, 0xA5, sizeof(r));
        p.padding = 2u;
        CHECK(qwv_detect_content_region(&v, &p, &r, NULL, &diag) == QWV_OK,
              "32 crop detect");
        CHECK(r.state == QWV_DETECTION_FOUND && r.x == 6u && r.y == 6u &&
                  r.width == 20u && r.height == 20u,
              "32 crop ROI old vector");
        CHECK(memcmp(img, copy, sizeof(img)) == 0, "32 crop source unchanged");
        CHECK(crop_fnw(img, 32u, 32u, r.x, r.y, r.width, r.height, &hash) &&
                  hash == UINT64_C(0x3ee47fc5a8805bd5),
              "32 crop old bytes");
        CHECK(qwv_detect_content_region(&v, NULL, &r, NULL, &diag) == QWV_OK &&
                  r.state == QWV_DETECTION_FOUND && r.x == 8u && r.y == 8u &&
                  r.width == 16u && r.height == 16u,
              "default params use zero padding");
    }
    {
        uint32_t w = 41u, h = 37u;
        uint8_t img[41 * 37];
        for (y = 0; y < h; ++y) {
            for (x = 0; x < w; ++x) {
                uint8_t val = 255u;
                if (x < 2u || y < 2u || x >= w - 2u || y >= h - 2u) val = 0u;
                else if (x >= 12u && x < 29u && y >= 10u && y < 25u) val = 0u;
                img[y * w + x] = val;
            }
        }
        test_view_init(&v, img, w, h);
        p.padding = 3u;
        memset(&r, 0xA5, sizeof(r));
        CHECK(qwv_detect_content_region(&v, &p, &r, NULL, &diag) == QWV_OK,
              "border crop detect");
        CHECK(r.state == QWV_DETECTION_FOUND && r.x == 9u && r.y == 7u &&
                  r.width == 23u && r.height == 21u,
              "border crop ROI old vector");
        CHECK(crop_fnw(img, w, h, r.x, r.y, r.width, r.height, &hash) &&
                  hash == UINT64_C(0x5a9f8ccfb8d17def),
              "border crop old bytes");
    }
}

static void test_noop_constant_and_polarity(void) {
    QwiView v;
    QwvDiagnostic diag;
    QwvContentRegionParams p;
    QwvContentRegionResult r;
    uint32_t x, y;
    qwv_diagnostic_init(&diag);
    qwv_content_region_params_init(&p);
    {
        static const uint8_t vals[4] = {0u, 128u, 200u, 255u};
        size_t vi;
        for (vi = 0; vi < sizeof(vals) / sizeof(vals[0]); ++vi) {
            uint8_t img[32 * 32];
            uint64_t hash = 0;
            memset(img, (int)vals[vi], sizeof(img));
            test_view_init(&v, img, 32u, 32u);
            memset(&r, 0xA5, sizeof(r));
            CHECK(qwv_detect_content_region(&v, &p, &r, NULL, &diag) == QWV_OK,
                  "constant crop detect");
            if (vals[vi] == 0u) {
                CHECK(r.state == QWV_DETECTION_FOUND && r.x == 3u && r.y == 3u &&
                          r.width == 26u && r.height == 26u,
                      "constant 0 old crop ROI");
                CHECK(crop_fnw(img, 32u, 32u, r.x, r.y, r.width, r.height, &hash) &&
                          hash == UINT64_C(0xab8159dec3ea6075),
                      "constant 0 old crop bytes");
            } else {
                CHECK(r.state == QWV_DETECTION_NONE && r.width == 0u &&
                          r.height == 0u,
                      "constant bright old crop NONE");
            }
        }
    }
    {
        uint8_t img[24 * 24];
        memset(img, 255, sizeof(img));
        test_view_init(&v, img, 24u, 24u);
        memset(&r, 0xA5, sizeof(r));
        CHECK(qwv_detect_content_region(&v, &p, &r, NULL, &diag) == QWV_OK &&
                  r.state == QWV_DETECTION_NONE && r.width == 0u &&
                  r.height == 0u && r.ink_pixels == 0u,
              "constant white none");
    }
    {
        uint8_t img[24 * 24];
        memset(img, 255, sizeof(img));
        for (y = 8u; y < 12u; ++y)
            for (x = 8u; x < 12u; ++x) img[y * 24u + x] = 0u;
        test_view_init(&v, img, 24u, 24u);
        CHECK(qwv_detect_content_region(&v, &p, &r, NULL, &diag) == QWV_OK &&
                  r.state == QWV_DETECTION_NONE,
              "small legacy ROI rejected");
        p.min_width = 4u; p.min_height = 4u;
        CHECK(qwv_detect_content_region(&v, &p, &r, NULL, &diag) == QWV_OK &&
                  r.state == QWV_DETECTION_FOUND && r.x == 8u && r.y == 8u &&
                  r.width == 4u && r.height == 4u,
              "explicit small min accepted");
        qwv_content_region_params_init(&p);
    }
    {
        uint8_t img[32 * 32];
        memset(img, 0, sizeof(img));
        for (y = 8u; y < 24u; ++y)
            for (x = 8u; x < 24u; ++x) img[y * 32u + x] = 255u;
        test_view_init(&v, img, 32u, 32u);
        p.polarity = QWV_INK_POLARITY_LIGHT;
        CHECK(qwv_detect_content_region(&v, &p, &r, NULL, &diag) == QWV_OK &&
                  r.state == QWV_DETECTION_FOUND && r.x == 8u && r.y == 8u &&
                  r.width == 16u && r.height == 16u,
              "light ink ROI");
        p.polarity = QWV_INK_POLARITY_AUTO;
        CHECK(qwv_detect_content_region(&v, &p, &r, NULL, &diag) == QWV_OK &&
                  r.state == QWV_DETECTION_FOUND && r.x == 8u && r.y == 8u &&
                  r.width == 16u && r.height == 16u,
              "auto light minority ROI");
    }
}

typedef struct RegionCancel { int calls; int at; } RegionCancel;
static int region_cancel_cb(void *ctx) {
    RegionCancel *s = (RegionCancel *)ctx;
    s->calls++;
    return s->at > 0 && s->calls >= s->at;
}

static void test_errors_workspace_cancel(void) {
    uint8_t img[32 * 32];
    uint8_t u16[32 * 32 * 2];
    QwiView v, v16;
    QwvDiagnostic diag;
    QwvContentRegionParams p;
    QwvContentRegionResult r, sentinel;
    QwvWorkspaceQuery q;
    QwvOperation op = QWV_OP_DETECT_CONTENT_REGION;
    size_t need = 0;
    QwiOptions opts;
    RegionCancel cs;
    uint32_t x, y;
    qwv_diagnostic_init(&diag);
    qwv_content_region_params_init(&p);
    for (y = 0; y < 32u; ++y)
        for (x = 0; x < 32u; ++x)
            img[y * 32u + x] = (x >= 8u && x < 24u && y >= 8u && y < 24u)
                                   ? 0u : 255u;
    test_view_init(&v, img, 32u, 32u);
    memset(&sentinel, 0xA5, sizeof(sentinel));
    r = sentinel;
    CHECK(qwv_detect_content_region(&v, NULL, NULL, NULL, &diag) ==
              QWV_ERR_INVALID_ARGUMENT, "null result rejected");
    p.border_peel_fraction = 0.5;
    r = sentinel;
    CHECK(qwv_detect_content_region(&v, &p, &r, NULL, &diag) ==
              QWV_ERR_INVALID_ARGUMENT && r.x == sentinel.x && r.width == sentinel.width,
          "invalid param leaves result untouched");
    qwv_content_region_params_init(&p);
    p.dark_line_fraction = 0.0;
    CHECK(qwv_detect_content_region(&v, &p, &r, NULL, &diag) ==
              QWV_ERR_INVALID_ARGUMENT, "zero dark line rejected");
    qwv_content_region_params_init(&p);
    p.min_confidence = 1.5;
    CHECK(qwv_detect_content_region(&v, &p, &r, NULL, &diag) ==
              QWV_ERR_INVALID_ARGUMENT, "bad min confidence rejected");
    qwv_content_region_params_init(&p);
    CHECK(qwv_detect_content_region(&v, &p, &r, NULL, &diag) == QWV_OK &&
              r.state == QWV_DETECTION_FOUND && r.confidence == 1.0,
          "valid content confidence");
    memset(u16, 0, sizeof(u16));
    CHECK(qwimg_view_init(&v16, u16, 32u, 32u, 1u, QWI_TYPE_U16,
                        QWI_ALPHA_NONE, 0u) == QWI_OK, "u16 view");
    CHECK(qwv_detect_content_region(&v16, NULL, &r, NULL, &diag) ==
              QWV_ERR_UNSUPPORTED, "u16 rejected");

    memset(&q, 0, sizeof(q));
    q.operation = op; q.width = 32u; q.height = 32u; q.params = &p;
    CHECK(qwv_workspace_required(&q, &need, &diag) == QWV_OK &&
              need >= 32u * 32u + 4096u, "content workspace");
    CHECK(strcmp(qwv_operation_name(op), "DETECT_CONTENT_REGION") == 0,
          "content operation name");
    qwimg_options_init(&opts);
    opts.max_bytes = 1u;
    r = sentinel;
    CHECK(qwv_detect_content_region(&v, &p, &r, &opts, &diag) ==
              QWV_ERR_RESOURCE_LIMIT, "content budget");
    CHECK(r.x == sentinel.x && r.width == sentinel.width,
          "budget leaves result untouched");
    qwimg_options_init(&opts);
    opts.max_workspace_bytes = 32u;
    CHECK(qwv_detect_content_region(&v, &p, &r, &opts, &diag) ==
              QWV_ERR_RESOURCE_LIMIT, "content workspace budget");
    qwimg_options_init(&opts);
    cs.calls = 0; cs.at = 1;
    opts.cancel = region_cancel_cb; opts.cancel_context = &cs;
    r = sentinel;
    CHECK(qwv_detect_content_region(&v, &p, &r, &opts, &diag) ==
              QWV_ERR_CANCELLED && cs.calls == 1, "content pre-cancel");
    CHECK(r.x == sentinel.x && r.width == sentinel.width,
          "pre-cancel result untouched");
    cs.calls = 0; cs.at = 2;
    r = sentinel;
    CHECK(qwv_detect_content_region(&v, &p, &r, &opts, &diag) ==
              QWV_ERR_CANCELLED, "content nested cancel");
    CHECK(r.width == 0u && r.height == 0u && r.ink_pixels == 0u,
          "post-start cancel zeroes result");
    (void)u16;
}

int main(void) {
    test_legacy_crop_vectors();
    test_noop_constant_and_polarity();
    test_errors_workspace_cancel();
    return test_summary("vision_region_test");
}
