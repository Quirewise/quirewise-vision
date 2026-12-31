/* Installed-package C11 consumer for Quirewise Vision.
 * Includes only <quirewise/vision/vision.h> and uses the installed target. */

#include <quirewise/vision/vision.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static int failures = 0;
#define CHECK(cond, msg) do { if (!(cond)) { fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, msg); ++failures; } } while (0)

int main(void) {
    enum { W = 32, H = 24 };
    uint8_t img[W * H];
    uint8_t ring[5 * 5] = {0,0,0,0,0, 0,1,1,1,0, 0,1,0,1,0, 0,1,1,1,0, 0,0,0,0,0};
    uint8_t mask[W * H];
    QwiView v, mv;
    QwvDiagnostic d;
    QwvGradientMap gm;
    float gx[W * H], gy[W * H];
    QwvComponentsResult cr;
    QwvComponentsParams cp;
    QwvBlankParams bp;
    QwvBlankResult br;
    QwvDewarpResult dr;
    double shifts[W];
    uint32_t i;
    qwv_diagnostic_init(&d);
    CHECK(qwv_version_number() == 100u && qwvis_abi_version() == 1u, "version/ABI");
    for (i = 0; i < W * H; ++i) img[i] = 255u;
    for (i = 0; i < 64u; ++i) img[(size_t)(i / 8u + 4u) * W + (i % 8u) + 4u] = 0u;
    CHECK(qwimg_view_init(&v, img, W, H, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE, 0u) == QWI_OK, "view");
    gm.gx = gx; gm.gy = gy; gm.magnitude = NULL;
    CHECK(qwv_sobel(&v, &gm, NULL, &d) == QWV_OK, "sobel");
    CHECK(gm.width == W && gm.height == H, "gradient dims");
    memset(mask, 0, sizeof(mask));
    for (i = 0; i < W * H; ++i) mask[i] = img[i] < 128u ? 1u : 0u;
    CHECK(qwimg_view_init(&mv, ring, 5u, 5u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE, 0u) == QWI_OK, "ring view");
    qwv_components_params_init(&cp);
    memset(&cr, 0, sizeof(cr));
    CHECK(qwv_connected_components(&mv, &cp, NULL, NULL, 0u, &cr, NULL, &d) == QWV_OK, "components");
    CHECK(cr.component_count == 1u && cr.hole_count == 1u, "ring component/hole");
    qwv_blank_params_init(&bp);
    memset(&br, 0, sizeof(br));
    CHECK(qwv_detect_blank(&v, &bp, &br, NULL, &d) == QWV_OK, "blank");
    CHECK(br.state != QWV_DETECTION_FOUND || br.is_blank == 0, "page not blank");
    CHECK(qwv_estimate_dewarp(&v, NULL, shifts, W, &dr, NULL, &d) == QWV_OK, "dewarp estimation");
    if (failures) { fprintf(stderr, "vision C consumer: %d failure(s)\n", failures); return 1; }
    printf("quirewise-vision C consumer: %s abi=%u\n", qwvis_version_string(), (unsigned)qwvis_abi_version());
    printf("vision C consumer passed\n");
    return 0;
}
