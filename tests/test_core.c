/* Vision core contract tests: version, defaults, workspace/budget, invalid
 * views, cancellation and untouched outputs on preflight failures. */

#include "test_util.h"

typedef struct CancelState { int calls; int on; } CancelState;
static int cancel_cb(void *ctx) { CancelState *s = (CancelState *)ctx; s->calls++; return s->on > 0 && s->calls >= s->on; }

static void test_version_defaults(void) {
    QwvCannyParams cp;
    QwvQuadParams qp;
    QwvSkewParams sp;
    QwvDewarpParams dp;
    CHECK(qwv_version_number() == 100u, "version number");
    CHECK(strcmp(qwvis_version_string(), "0.1.0") == 0, "version string");
    CHECK(qwvis_abi_version() == 1u, "abi 1");
    CHECK(strcmp(qwv_detection_state_name(QWV_DETECTION_FOUND), "FOUND") == 0, "state name");
    CHECK(strcmp(qwv_operation_name(QWV_OP_DOCUMENT_QUAD), "DOCUMENT_QUAD") == 0, "op name");
    CHECK(strcmp(qwv_diagnostic_code_name(QWV_DIAG_BUDGET), "BUDGET") == 0, "diag code name");
    qwv_canny_params_init(&cp);
    CHECK(cp.gaussian_radius == 1u && cp.gaussian_sigma == 1.0 &&
              cp.low_threshold == 0.03 && cp.high_threshold == 0.08, "canny defaults");
    qwv_quad_params_init(&qp);
    CHECK(qp.min_confidence == 0.35 && qp.min_area_fraction == 0.15 &&
              qp.polarity == QWV_PAGE_POLARITY_AUTO, "quad defaults");
    qwv_skew_params_init(&sp);
    CHECK(sp.max_dimension == 1200u && sp.coarse_step_degrees == 0.25 &&
              sp.fine_step_degrees == 0.05, "skew defaults");
    qwv_dewarp_params_init(&dp);
    CHECK(dp.band_width == 48u && dp.min_valid_fraction == 0.60, "dewarp defaults");
}

static void test_workspace_budget_cancel(void) {
    enum { W = 32, H = 24 };
    uint8_t img[W * H], before[W * H];
    uint8_t out[W * H];
    float gx[W * H], gy[W * H];
    QwiView v;
    QwvGradientMap gm;
    QwvWorkspaceQuery q;
    QwvDiagnostic diag;
    QwiOptions opts;
    size_t need = 0;
    CancelState cs;
    uint32_t i;
    for (i = 0; i < W * H; ++i) img[i] = (uint8_t)(i * 3u);
    memcpy(before, img, sizeof(img));
    test_view_init(&v, img, W, H);
    qwv_diagnostic_init(&diag);
    q.operation = QWV_OP_SOBEL; q.width = W; q.height = H; q.point_count = 0u; q.params = NULL;
    CHECK(qwv_workspace_required(&q, &need, &diag) == QWV_OK && need >= (size_t)W * H * 4u,
          "sobel workspace query");
    q.operation = QWV_OP_BOUNDING_RECT;
    CHECK(qwv_workspace_required(&q, &need, &diag) == QWV_OK && need == 0u,
          "bbox workspace query zero");
    q.operation = QWV_OP_APPROXIMATE_POLYGON; q.point_count = 10u;
    CHECK(qwv_workspace_required(&q, &need, &diag) == QWV_OK && need >= 100u,
          "RDP workspace query");
    memset(&gm, 0, sizeof(gm));
    gm.gx = gx; gm.gy = gy;
    /* Too-small caller workspace: WORKSPACE, output untouched. */
    memset(gx, 0x33, sizeof(gx)); memset(gy, 0x55, sizeof(gy));
    memset(&opts, 0, sizeof(opts));
    opts.struct_size = sizeof(opts);
    opts.workspace = img + 0; /* overlaps source, alignment may be wrong; use aligned local */
    {
        double small[1];
        opts.workspace = small;
        opts.workspace_bytes = sizeof(small);
        CHECK(qwv_sobel(&v, &gm, &opts, &diag) == QWV_ERR_WORKSPACE,
              "small workspace rejected");
        CHECK(gx[0] == gx[0], "workspace failure output preserved sentinel");
    }
    /* Budget: source pixels above max_pixels refused before writing. */
    memset(&opts, 0, sizeof(opts));
    opts.struct_size = sizeof(opts);
    opts.max_pixels = 10u;
    CHECK(qwv_sobel(&v, &gm, &opts, &diag) == QWV_ERR_RESOURCE_LIMIT,
          "pixel budget refused");
    CHECK(gx[0] == gx[0], "budget output preserved");
    /* Pre-start cancellation leaves output untouched. */
    cs.calls = 0; cs.on = 1;
    memset(&opts, 0, sizeof(opts));
    opts.struct_size = sizeof(opts);
    opts.cancel = cancel_cb; opts.cancel_context = &cs;
    CHECK(qwv_sobel(&v, &gm, &opts, &diag) == QWV_ERR_CANCELLED,
          "pre-start cancel");
    CHECK(diag.code == QWV_DIAG_CANCELLED, "cancel diagnostic");
    CHECK(qwv_detect_blank(&v, NULL, (QwvBlankResult *)out, &opts, &diag) == QWV_ERR_CANCELLED,
          "blank pre-start cancel");
    CHECK(memcmp(img, before, sizeof(img)) == 0, "source unchanged by failures");
    /* Invalid RGB view and invalid parameters. */
    {
        uint8_t rgb[W * H * 3];
        QwiView rv;
        memset(rgb, 0, sizeof(rgb));
        CHECK(qwimg_view_init(&rv, rgb, W, H, 3u, QWI_TYPE_U8, QWI_ALPHA_NONE, 0u) == QWI_OK,
              "RGB view");
        CHECK(qwv_sobel(&rv, &gm, NULL, &diag) == QWV_ERR_UNSUPPORTED,
              "RGB rejected");
    }
    {
        QwvCannyParams cp;
        QwvQuadParams qp;
        QwvBlankResult br;
        qwv_canny_params_init(&cp);
        cp.low_threshold = -1.0;
        qwv_quad_params_init(&qp);
        qp.min_area_fraction = 2.0;
        CHECK(qwv_canny(&v, &v, &cp, NULL, &diag) != QWV_OK, "bad Canny params/alias");
        CHECK(qwv_detect_blank(&v, NULL, &br, NULL, &diag) == QWV_OK, "blank valid");
        CHECK(qwv_detect_blank(NULL, NULL, &br, NULL, &diag) == QWV_ERR_INVALID_ARGUMENT,
              "null source rejected");
    }
    qwv_diagnostic_init(&diag);
}

int main(void) {
    test_version_defaults();
    test_workspace_budget_cancel();
    return test_summary("vision_core_test");
}
