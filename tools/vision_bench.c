/* Offline initial timing tool for Quirewise Vision; no formal A3 thresholds. */
#include "quirewise/vision/vision.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#endif

static uint64_t now_ns(void) {
#ifdef _WIN32
    LARGE_INTEGER f, c;
    QueryPerformanceFrequency(&f); QueryPerformanceCounter(&c);
    return (uint64_t)((double)c.QuadPart * 1e9 / (double)f.QuadPart);
#else
    return 0;
#endif
}
static uint64_t peak_ws(void) {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS p; memset(&p, 0, sizeof(p));
    if (GetProcessMemoryInfo(GetCurrentProcess(), &p, sizeof(p))) return (uint64_t)p.PeakWorkingSetSize;
#endif
    return 0;
}
static void emit(const char *name, uint32_t w, uint32_t h, uint64_t ns, size_t ws) {
    printf("{\"case\":\"%s\",\"width\":%u,\"height\":%u,\"elapsed_ns\":%llu,\"workspace_bytes\":%llu,\"peak_working_set_bytes\":%llu}\n",
           name, (unsigned)w, (unsigned)h, (unsigned long long)ns,
           (unsigned long long)ws, (unsigned long long)peak_ws());
}
static uint64_t ws_query(QwvOperation op, uint32_t w, uint32_t h, const void *params) {
    QwvWorkspaceQuery q; size_t n = 0; QwvDiagnostic d;
    q.operation = op; q.width = w; q.height = h; q.point_count = 0; q.params = params;
    qwv_diagnostic_init(&d);
    if (qwv_workspace_required(&q, &n, &d) != QWV_OK) return 0u;
    return (uint64_t)n;
}
int main(void) {
    enum { W = 384, H = 288 };
    uint8_t *img = (uint8_t *)malloc((size_t)W * H);
    uint8_t *mask = (uint8_t *)malloc((size_t)W * H);
    uint8_t *edges = (uint8_t *)malloc((size_t)W * H);
    double *shift = (double *)malloc((size_t)W * sizeof(double));
    float *gx = (float *)malloc((size_t)W * H * sizeof(float));
    float *gy = (float *)malloc((size_t)W * H * sizeof(float));
    QwiView v, ev, mv;
    QwvDiagnostic d;
    QwvGradientMap gm;
    QwvComponentsParams cp;
    QwvComponentsResult cr;
    QwvQuadParams qp;
    QwvQuadResult qr;
    QwvSkewParams sp;
    QwvSkewResult sr;
    QwvDewarpParams dp;
    QwvDewarpResult dr;
    QwvCannyParams canp;
    uint32_t x, y;
    uint64_t t0, t1;
    if (!img || !mask || !edges || !shift || !gx || !gy) return 2;
    for (y = 0; y < H; ++y) for (x = 0; x < W; ++x) {
        double vv = 255.0;
        if (x > 60 && x < W - 60 && y > 50 && y < H - 50) vv = 230.0;
        if (((y % 24) >= 8 && (y % 24) < 11) && x > 80 && x < W - 80) vv = 20.0;
        img[(size_t)y * W + x] = (uint8_t)vv;
        mask[(size_t)y * W + x] = ((x > 60 && x < W - 60 && y > 50 && y < H - 50)) ? 1u : 0u;
    }
    qwimg_view_init(&v, img, W, H, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE, 0u);
    qwimg_view_init(&ev, edges, W, H, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE, 0u);
    qwimg_view_init(&mv, mask, W, H, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE, 0u);
    qwv_diagnostic_init(&d);
    gm.gx = gx; gm.gy = gy; gm.magnitude = NULL;
    t0 = now_ns(); qwv_sobel(&v, &gm, NULL, &d); t1 = now_ns();
    emit("sobel_u8", W, H, t1 - t0, ws_query(QWV_OP_SOBEL, W, H, NULL));
    t0 = now_ns(); qwv_canny(&v, &ev, NULL, NULL, &d); t1 = now_ns();
    emit("canny_u8", W, H, t1 - t0, ws_query(QWV_OP_CANNY, W, H, NULL));
    qwv_components_params_init(&cp);
    t0 = now_ns(); qwv_connected_components(&mv, &cp, NULL, NULL, 0u, &cr, NULL, &d); t1 = now_ns();
    emit("components_u8", W, H, t1 - t0, ws_query(QWV_OP_CONNECTED_COMPONENTS, W, H, &cp));
    qwv_quad_params_init(&qp);
    t0 = now_ns(); qwv_detect_document_quad(&v, &qp, &qr, NULL, &d); t1 = now_ns();
    emit("document_quad", W, H, t1 - t0, ws_query(QWV_OP_DOCUMENT_QUAD, W, H, &qp));
    qwv_skew_params_init(&sp);
    t0 = now_ns(); qwv_estimate_skew(&v, &sp, &sr, NULL, &d); t1 = now_ns();
    emit("skew", W, H, t1 - t0, ws_query(QWV_OP_ESTIMATE_SKEW, W, H, &sp));
    qwv_dewarp_params_init(&dp);
    t0 = now_ns(); qwv_estimate_dewarp(&v, &dp, shift, W, &dr, NULL, &d); t1 = now_ns();
    emit("dewarp_field", W, H, t1 - t0, ws_query(QWV_OP_ESTIMATE_DEWARP, W, H, &dp));
    (void)canp;
    free(img); free(mask); free(edges); free(shift); free(gx); free(gy);
    return 0;
}
