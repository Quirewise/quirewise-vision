/* Shape tests: connected components/holes, contours, RDP, hull, bbox,
 * Hough lines, four-point homography and mask quad detection. */

#include "test_util.h"

static void test_components_and_contours(void) {
    uint8_t diag_img[9] = {0, 0, 0, 0, 1, 0, 0, 0, 1}; /* (1,1),(2,2) */
    uint8_t ring[25] = {
        0, 0, 0, 0, 0,
        0, 1, 1, 1, 0,
        0, 1, 0, 1, 0,
        0, 1, 1, 1, 0,
        0, 0, 0, 0, 0};
    uint8_t filled[16] = {
        0, 0, 0, 0,
        0, 1, 1, 0,
        0, 1, 1, 0,
        0, 0, 0, 0};
    uint8_t empty[9] = {0};
    uint32_t labels[25];
    QwvComponentInfo comps[8];
    QwvComponentsResult cr;
    QwvContour contours[4];
    QwvPoint pts[16];
    QwvContoursResult ctr;
    QwvComponentsParams cp;
    QwvContourParams ctp;
    QwiView sv;
    QwvDiagnostic diag;
    uint32_t i;
    qwv_diagnostic_init(&diag);
    qwv_components_params_init(&cp);
    qwv_contour_params_init(&ctp);
    /* Diagonal pair: 8-connectivity joins, 4-connectivity separates. */
    test_view_init(&sv, diag_img, 3u, 3u);
    cp.connectivity = QWV_CONNECTIVITY_8;
    memset(labels, 0, sizeof(labels));
    memset(&cr, 0, sizeof(cr));
    CHECK(qwv_connected_components(&sv, &cp, labels, comps, 8u, &cr, NULL, &diag) == QWV_OK,
          "CC 8 diagonal");
    CHECK(cr.component_count == 1u && cr.hole_count == 0u && cr.max_label == 1u,
          "CC 8 diagonal joins");
    CHECK(labels[4] == 1u && labels[8] == 1u && comps[0].pixel_count == 2u,
          "CC 8 labels/pixels");
    cp.connectivity = QWV_CONNECTIVITY_4;
    memset(labels, 0, sizeof(labels));
    CHECK(qwv_connected_components(&sv, &cp, labels, comps, 8u, &cr, NULL, &diag) == QWV_OK,
          "CC 4 diagonal");
    CHECK(cr.component_count == 2u && labels[4] == 1u && labels[8] == 2u,
          "CC 4 diagonal separates");
    /* Ring: one component, one hole, 8 pixels, bbox 1,1,3x3. */
    test_view_init(&sv, ring, 5u, 5u);
    cp.connectivity = QWV_CONNECTIVITY_8;
    memset(labels, 0, sizeof(labels));
    memset(comps, 0, sizeof(comps));
    CHECK(qwv_connected_components(&sv, &cp, labels, comps, 8u, &cr, NULL, &diag) == QWV_OK,
          "CC ring 8");
    CHECK(cr.component_count == 1u && cr.hole_count == 1u,
          "ring component/hole counts");
    CHECK(comps[0].pixel_count == 8u && comps[0].x == 1u && comps[0].y == 1u &&
              comps[0].width == 3u && comps[0].height == 3u && comps[0].hole_count == 1u,
          "ring component stats");
    cp.connectivity = QWV_CONNECTIVITY_4;
    CHECK(qwv_connected_components(&sv, &cp, NULL, NULL, 0u, &cr, NULL, &diag) == QWV_OK,
          "CC ring 4 no labels");
    CHECK(cr.component_count == 1u && cr.hole_count == 1u, "ring 4 counts");
    /* Capacity failure leaves result untouched. */
    {
        QwvComponentsResult sentinel;
        memset(&sentinel, 0x5A, sizeof(sentinel));
        cr = sentinel;
        CHECK(qwv_connected_components(&sv, &cp, NULL, comps, 0u, &cr, NULL, &diag) ==
                  QWV_ERR_RESOURCE_LIMIT,
              "CC capacity failure");
        CHECK(memcmp(&cr, &sentinel, sizeof(cr)) == 0, "CC capacity leaves result untouched");
    }
    /* Empty foreground. */
    test_view_init(&sv, empty, 3u, 3u);
    CHECK(qwv_connected_components(&sv, &cp, NULL, NULL, 0u, &cr, NULL, &diag) == QWV_OK,
          "CC empty");
    CHECK(cr.component_count == 0u && cr.hole_count == 0u, "CC empty counts");
    /* Contours on a 2x2 filled block: one closed 4-point contour, clockwise
       from the top-left pixel centre. */
    test_view_init(&sv, filled, 4u, 4u);
    memset(&ctr, 0, sizeof(ctr));
    CHECK(qwv_find_contours(&sv, &ctp, NULL, 0u, NULL, 0u, &ctr, NULL, &diag) == QWV_OK,
          "contours query");
    CHECK(ctr.contour_count == 1u && ctr.point_count == 4u, "contours query counts");
    memset(pts, 0, sizeof(pts));
    memset(contours, 0, sizeof(contours));
    CHECK(qwv_find_contours(&sv, &ctp, pts, 16u, contours, 4u, &ctr, NULL, &diag) == QWV_OK,
          "contours write");
    CHECK(ctr.contour_count == 1u && ctr.point_count == 4u && contours[0].label == 1u &&
              contours[0].point_start == 0u && contours[0].point_count == 4u,
          "contour metadata");
    {
        const double ex[4] = {1.5, 2.5, 2.5, 1.5};
        const double ey[4] = {1.5, 1.5, 2.5, 2.5};
        for (i = 0; i < 4u; ++i) {
            CHECK(fabs(pts[i].x - ex[i]) < 1e-9 && fabs(pts[i].y - ey[i]) < 1e-9,
                  "contour clockwise order");
        }
    }
    /* Ring outer contour has 8 points and starts top-left. */
    test_view_init(&sv, ring, 5u, 5u);
    CHECK(qwv_find_contours(&sv, &ctp, NULL, 0u, NULL, 0u, &ctr, NULL, &diag) == QWV_OK,
          "ring contours query");
    CHECK(ctr.contour_count == 1u && ctr.point_count == 8u, "ring contour point count");
    CHECK(qwv_find_contours(&sv, &ctp, pts, 16u, contours, 4u, &ctr, NULL, &diag) == QWV_OK,
          "ring contours write");
    CHECK(fabs(pts[0].x - 1.5) < 1e-9 && fabs(pts[0].y - 1.5) < 1e-9,
          "ring contour starts top-left");
    /* Capacity failure does not write caller output. */
    {
        QwvPoint before_pts[2];
        QwvContour before_c[1];
        memset(pts, 0x11, sizeof(pts));
        memcpy(before_pts, pts, sizeof(before_pts));
        memset(contours, 0x22, sizeof(contours));
        memcpy(before_c, contours, sizeof(before_c));
        CHECK(qwv_find_contours(&sv, &ctp, pts, 2u, contours, 1u, &ctr, NULL, &diag) ==
                  QWV_ERR_RESOURCE_LIMIT,
              "contour capacity failure");
        CHECK(memcmp(pts, before_pts, sizeof(before_pts)) == 0 &&
                  memcmp(contours, before_c, sizeof(before_c)) == 0,
              "contour capacity leaves outputs untouched");
    }
}

static void test_polygon_hull_bbox(void) {
    QwvPoint square[8] = {{0, 0}, {1, 0}, {2, 0}, {2, 1}, {2, 2}, {1, 2}, {0, 2}, {0, 1}};
    QwvPoint line[5] = {{0, 0}, {1, 0}, {2, 0}, {3, 0}, {4, 0}};
    QwvPoint out[16];
    uint32_t on = 0;
    QwvPolygonParams pp;
    QwvPoint hull_in[5] = {{1, 1}, {2, 0}, {0, 2}, {2, 2}, {0, 0}};
    QwvPoint hull_out[8];
    uint32_t hn = 0;
    QwvRect rect;
    QwvDiagnostic diag;
    uint32_t i;
    qwv_diagnostic_init(&diag);
    qwv_polygon_params_init(&pp);
    pp.closed = 1;
    pp.epsilon = 0.1;
    CHECK(qwv_approximate_polygon(square, 8u, &pp, NULL, 0u, &on, NULL, &diag) == QWV_OK,
          "RDP square query");
    CHECK(on == 4u, "RDP square count 4");
    CHECK(qwv_approximate_polygon(square, 8u, &pp, out, 16u, &on, NULL, &diag) == QWV_OK,
          "RDP square write");
    CHECK(on == 4u, "RDP square output count");
    for (i = 0; i < on; ++i) {
        CHECK((out[i].x == 0.0 || out[i].x == 2.0) && (out[i].y == 0.0 || out[i].y == 2.0),
              "RDP keeps square corners");
    }
    pp.closed = 0;
    CHECK(qwv_approximate_polygon(line, 5u, &pp, out, 16u, &on, NULL, &diag) == QWV_OK,
          "RDP open line");
    CHECK(on == 2u && out[0].x == 0.0 && out[1].x == 4.0, "RDP collinear keeps endpoints");
    CHECK(qwv_approximate_polygon(square, 8u, &pp, out, 1u, &on, NULL, &diag) ==
              QWV_ERR_RESOURCE_LIMIT,
          "RDP capacity failure");
    CHECK(qwv_convex_hull(hull_in, 5u, NULL, 0u, &hn, NULL, &diag) == QWV_OK && hn == 4u,
          "hull query");
    CHECK(qwv_convex_hull(hull_in, 5u, hull_out, 8u, &hn, NULL, &diag) == QWV_OK,
          "hull write");
    {
        const double ex[4] = {0, 2, 2, 0};
        const double ey[4] = {0, 0, 2, 2};
        for (i = 0; i < 4u; ++i) {
            CHECK(fabs(hull_out[i].x - ex[i]) < 1e-9 && fabs(hull_out[i].y - ey[i]) < 1e-9,
                  "hull clockwise order from leftmost");
        }
    }
    {
        QwvPoint tri[3] = {{0, 0}, {3, 1}, {1, 3}};
        CHECK(qwv_bounding_rect(tri, 3u, &rect, NULL, &diag) == QWV_OK, "bbox");
        CHECK(rect.x == 0.0 && rect.y == 0.0 && rect.width == 3.0 && rect.height == 3.0,
              "bbox values");
    }
}

static void test_lines_homography_quad(void) {
    uint8_t mask[24 * 24];
    uint8_t quad_mask[64 * 64];
    QwiView mv;
    QwvLineParams lp;
    QwvLine lines[2];
    QwvLinesResult lr;
    QwvPoint dst[4] = {{0, 0}, {100, 0}, {100, 50}, {0, 50}};
    QwvPoint src[4] = {{10, 10}, {90, 15}, {95, 60}, {5, 55}};
    double H[9];
    QwvQuadParams qp;
    QwvQuadResult qr;
    QwvDiagnostic diag;
    uint32_t x, y;
    qwv_diagnostic_init(&diag);
    memset(mask, 0, sizeof(mask));
    for (x = 4; x < 20; ++x) mask[12 * 24 + x] = 1u;
    test_view_init(&mv, mask, 24u, 24u);
    qwv_line_params_init(&lp);
    lp.theta_step_degrees = 1.0;
    lp.rho_step = 0.5;
    lp.min_votes = 6u;
    lp.max_lines = 1u;
    CHECK(qwv_detect_lines(&mv, &lp, lines, 2u, &lr, NULL, &diag) == QWV_OK, "Hough lines");
    CHECK(lr.line_count == 1u && lr.foreground_pixels == 16u, "Hough one line/16 pixels");
    if (lr.line_count) {
        double deg = lines[0].theta_radians * 180.0 / 3.14159265358979323846;
        CHECK(fabs(deg - 90.0) <= 2.0, "Hough line angle ~90");
        CHECK(fabs(lines[0].rho - 12.5) <= 2.0, "Hough line rho ~12.5");
        CHECK(lines[0].votes >= 6u, "Hough votes");
    }
    CHECK(qwv_homography_solve(dst, src, H, NULL, &diag) == QWV_OK, "homography solve");
    for (y = 0; y < 4; ++y) {
        double u = (H[0] * dst[y].x + H[1] * dst[y].y + H[2]) /
                   (H[6] * dst[y].x + H[7] * dst[y].y + H[8]);
        double v = (H[3] * dst[y].x + H[4] * dst[y].y + H[5]) /
                   (H[6] * dst[y].x + H[7] * dst[y].y + H[8]);
        CHECK(fabs(u - src[y].x) < 1e-6 && fabs(v - src[y].y) < 1e-6,
              "homography reprojection");
    }
    {
        QwvPoint bad[4] = {{0, 0}, {1, 1}, {2, 2}, {3, 3}};
        CHECK(qwv_homography_solve(dst, bad, H, NULL, &diag) == QWV_ERR_INVALID_ARGUMENT,
              "collinear homography rejected");
    }
    /* Mask quad: filled axis-aligned rectangle x=10..49, y=12..49. */
    memset(quad_mask, 0, sizeof(quad_mask));
    for (y = 12; y < 50; ++y) for (x = 10; x < 50; ++x) quad_mask[y * 64 + x] = 255u;
    test_view_init(&mv, quad_mask, 64u, 64u);
    qwv_quad_params_init(&qp);
    memset(&qr, 0, sizeof(qr));
    CHECK(qwv_find_quad(&mv, &qp, &qr, NULL, &diag) == QWV_OK, "find quad");
    CHECK(qr.state == QWV_DETECTION_FOUND, "mask quad found");
    CHECK(fabs(qr.corners[0].x - 10.5) <= 1.5 && fabs(qr.corners[0].y - 12.5) <= 1.5 &&
              fabs(qr.corners[1].x - 49.5) <= 1.5 && fabs(qr.corners[1].y - 12.5) <= 1.5 &&
              fabs(qr.corners[2].x - 49.5) <= 1.5 && fabs(qr.corners[2].y - 49.5) <= 1.5 &&
              fabs(qr.corners[3].x - 10.5) <= 1.5 && fabs(qr.corners[3].y - 49.5) <= 1.5,
          "mask quad corners TL/TR/BR/BL");
    CHECK(qr.homography[8] == 1.0, "quad homography normalised");
    {
        double h2[9];
        CHECK(qwv_quad_homography(&qr, h2, NULL, &diag) == QWV_OK, "quad homography helper");
        CHECK(fabs(h2[0] - qr.homography[0]) < 1e-9 && fabs(h2[2] - qr.homography[2]) < 1e-9,
              "quad homography matches");
    }
    {
        uint8_t blank[64 * 64];
        memset(blank, 0, sizeof(blank));
        test_view_init(&mv, blank, 64u, 64u);
        CHECK(qwv_find_quad(&mv, &qp, &qr, NULL, &diag) == QWV_OK, "find quad blank");
        CHECK(qr.state == QWV_DETECTION_NONE, "blank mask no quad");
    }
}

int main(void) {
    test_components_and_contours();
    test_polygon_hull_bbox();
    test_lines_homography_quad();
    return test_summary("vision_shape_test");
}
