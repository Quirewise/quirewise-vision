/* quirewise-vision gradients and Canny.  Convolution/Gaussian/blur are
 * delegated to ImgProc's public filters; Vision owns kernel choice, signed
 * decode, non-maximum suppression and hysteresis. */

#include "vision_internal.h"

#include <string.h>

QwvStatus qwv_gradient_impl(const QwiView *src, int scharr, float *gx,
                            float *gy, float *f32src, const QwvOpts *opts,
                            QwvDiagnostic *diag, QwvOperation op) {
    QwiView fsrcv;
    QwiView gxv;
    QwiView gyv;
    QwiConvolutionParams cp;
    QwiOptions io;
    QwiDiagnostic id;
    QwiStatus st;
    uint32_t x;
    uint32_t y;
    size_t i;
    double kx[9];
    double ky[9];
    if (scharr) {
        const double a = 3.0, b = 10.0;
        kx[0] = -a; kx[1] = 0.0; kx[2] = a;
        kx[3] = -b; kx[4] = 0.0; kx[5] = b;
        kx[6] = -a; kx[7] = 0.0; kx[8] = a;
        ky[0] = -a; ky[1] = -b; ky[2] = -a;
        ky[3] = 0.0; ky[4] = 0.0; ky[5] = 0.0;
        ky[6] = a; ky[7] = b; ky[8] = a;
    } else {
        const double a = 1.0, b = 2.0;
        kx[0] = -a; kx[1] = 0.0; kx[2] = a;
        kx[3] = -b; kx[4] = 0.0; kx[5] = b;
        kx[6] = -a; kx[7] = 0.0; kx[8] = a;
        ky[0] = -a; ky[1] = -b; ky[2] = -a;
        ky[3] = 0.0; ky[4] = 0.0; ky[5] = 0.0;
        ky[6] = a; ky[7] = b; ky[8] = a;
    }
    for (y = 0; y < src->height; ++y) {
        const uint8_t *srow = (const uint8_t *)src->data + (size_t)y * src->stride;
        if (qwv_cancelled(opts)) {
            return qwv_fail(diag, op, QWV_ERR_CANCELLED, QWV_DIAG_CANCELLED, 0, y, 0, 0, 0,
                            "cancellation requested during gradient conversion");
        }
        for (x = 0; x < src->width; ++x) {
            f32src[(size_t)y * src->width + x] = (float)srow[x] / 255.0f;
        }
    }
    if (qwimg_view_init(&fsrcv, f32src, src->width, src->height, 1u, QWI_TYPE_F32,
                      QWI_ALPHA_NONE, 0u) != QWI_OK ||
        qwimg_view_init(&gxv, gx, src->width, src->height, 1u, QWI_TYPE_F32,
                      QWI_ALPHA_NONE, 0u) != QWI_OK ||
        qwimg_view_init(&gyv, gy, src->width, src->height, 1u, QWI_TYPE_F32,
                      QWI_ALPHA_NONE, 0u) != QWI_OK) {
        return qwv_fail(diag, op, QWV_ERR_INTERNAL, QWV_DIAG_INTERNAL, 0, 0, 0, 0, 0,
                        "gradient views could not be initialised");
    }
    memset(&cp, 0, sizeof(cp));
    cp.width = 3u; cp.height = 3u; cp.anchor_x = 1u; cp.anchor_y = 1u;
    cp.divisor = scharr ? 32.0 : 8.0;
    cp.bias = 0.5;
    cp.border = QWI_BORDER_CLAMP;
    qwv_imgproc_options(opts, NULL, 0, &io);
    qwimg_diagnostic_init(&id);
    cp.kernel = kx;
    st = qwimg_filter_convolve(&fsrcv, &gxv, &cp, &io, &id);
    if (st != QWI_OK) {
        return qwv_fail(diag, op, st,
                        st == QWI_ERR_CANCELLED ? QWV_DIAG_CANCELLED :
                        QWV_DIAG_INTERNAL, 0, 0, 0, 0, 0,
                        "ImgProc Gx convolution failed");
    }
    qwimg_diagnostic_init(&id);
    cp.kernel = ky;
    st = qwimg_filter_convolve(&fsrcv, &gyv, &cp, &io, &id);
    if (st != QWI_OK) {
        return qwv_fail(diag, op, st,
                        st == QWI_ERR_CANCELLED ? QWV_DIAG_CANCELLED :
                        QWV_DIAG_INTERNAL, 0, 0, 0, 0, 0,
                        "ImgProc Gy convolution failed");
    }
    i = (size_t)src->width * src->height;
    for (size_t k = 0; k < i; ++k) {
        gx[k] -= 0.5f;
        gy[k] -= 0.5f;
    }
    return QWV_OK;
}

QwvStatus qwv_gradient_u8(const QwiView *src, int scharr, float *gx, float *gy,
                          const QwvOpts *opts, QwvDiagnostic *diag,
                          QwvOperation op) {
    QwvWorkspaceQuery q;
    QwvDiagnostic qd;
    size_t need = 0;
    size_t i;
    void *ws;
    void *owned = NULL;
    float *f32src;
    QwvStatus st;
    q.operation = op;
    q.width = src->width;
    q.height = src->height;
    q.point_count = 0u;
    q.params = NULL;
    qwv_diagnostic_init(&qd);
    st = qwv_workspace_required(&q, &need, &qd);
    if (st != QWV_OK) return qwv_fail(diag, op, st, QWV_DIAG_INTERNAL, 0, 0, 0, need, 0, "workspace query failed");
    st = qwv_budget(opts, src, need, diag, op);
    if (st != QWV_OK) return st;
    st = qwv_preflight_cancel(opts, diag, op);
    if (st != QWV_OK) return st;
    ws = qwv_scratch_acquire(opts, need, &owned, diag, op);
    if (ws == NULL) return diag != NULL ? diag->status : QWV_ERR_OUT_OF_MEMORY;
    f32src = (float *)ws;
    st = qwv_gradient_impl(src, scharr, gx, gy, f32src, opts, diag, op);
    if (st == QWV_OK) {
        i = (size_t)src->width * src->height;
        for (size_t k = 0; k < i; ++k) {
            /* decode already done in impl for caller arrays */
            (void)k;
        }
    }
    qwv_scratch_release(opts, owned);
    return st;
}

static QwvStatus qwv_gradient_public(const QwiView *src, QwvGradientMap *out,
                                     int scharr, const QwiOptions *options,
                                     QwvDiagnostic *diag, QwvOperation op) {
    QwvOpts opts;
    QwvStatus st;
    QwvWorkspaceQuery q;
    QwvDiagnostic qd;
    size_t need = 0;
    uint32_t x;
    uint32_t y;
    size_t i;
    size_t count;
    void *ws;
    void *owned = NULL;
    float *f32src;
    if (!qwv_diag_prepare(diag, op)) return QWV_ERR_INVALID_ARGUMENT;
    st = qwv_resolve_opts(options, &opts, diag, op);
    if (st != QWV_OK) return st;
    st = qwv_validate_src(src, diag, op);
    if (st != QWV_OK) return st;
    if (out == NULL || out->gx == NULL || out->gy == NULL) {
        return qwv_fail(diag, op, QWV_ERR_INVALID_ARGUMENT, QWV_DIAG_PARAM, 0, 0, 0, 0, 0,
                        "gradient gx and gy arrays are required");
    }
    count = (size_t)src->width * src->height;
    if (qwv_points_overlap(out->gx, count * sizeof(float), src->data, src->size) ||
        qwv_points_overlap(out->gy, count * sizeof(float), src->data, src->size) ||
        qwv_points_overlap(out->gx, count * sizeof(float), out->gy, count * sizeof(float)) ||
        (out->magnitude != NULL &&
         (qwv_points_overlap(out->magnitude, count * sizeof(float), src->data, src->size) ||
          qwv_points_overlap(out->magnitude, count * sizeof(float), out->gx, count * sizeof(float)) ||
          qwv_points_overlap(out->magnitude, count * sizeof(float), out->gy, count * sizeof(float))))) {
        return qwv_fail(diag, op, QWV_ERR_ALIAS, QWV_DIAG_ALIAS, 0, 0, 0, 0, 0,
                        "gradient output arrays overlap source or each other");
    }
    q.operation = op; q.width = src->width; q.height = src->height;
    q.point_count = 0u; q.params = NULL;
    qwv_diagnostic_init(&qd);
    st = qwv_workspace_required(&q, &need, &qd);
    if (st != QWV_OK) return qwv_fail(diag, op, QWV_ERR_INTERNAL, QWV_DIAG_INTERNAL, 0, 0, 0, 0, 0, "workspace query failed");
    st = qwv_budget(&opts, src, need, diag, op);
    if (st != QWV_OK) return st;
    st = qwv_preflight_cancel(&opts, diag, op);
    if (st != QWV_OK) return st;
    ws = qwv_scratch_acquire(&opts, need, &owned, diag, op);
    if (ws == NULL) return diag != NULL ? diag->status : QWV_ERR_OUT_OF_MEMORY;
    f32src = (float *)ws;
    st = qwv_gradient_impl(src, scharr, out->gx, out->gy, f32src, &opts, diag, op);
    if (st != QWV_OK) {
        qwv_zero_bytes(out->gx, count * sizeof(float));
        qwv_zero_bytes(out->gy, count * sizeof(float));
        if (out->magnitude != NULL) qwv_zero_bytes(out->magnitude, count * sizeof(float));
        qwv_scratch_release(&opts, owned);
        return st;
    }
    if (out->magnitude != NULL) {
        for (i = 0; i < count; ++i) {
            out->magnitude[i] = (float)hypot((double)out->gx[i], (double)out->gy[i]);
        }
    }
    out->width = src->width;
    out->height = src->height;
    qwv_scratch_release(&opts, owned);
    qwv_succeed(diag, op, QWI_LOSS_QUANTIZATION);
    (void)x; (void)y;
    return QWV_OK;
}

QwvStatus qwv_sobel(const QwiView *src, QwvGradientMap *out,
                    const QwiOptions *options, QwvDiagnostic *diag) {
    return qwv_gradient_public(src, out, 0, options, diag, QWV_OP_SOBEL);
}

QwvStatus qwv_scharr(const QwiView *src, QwvGradientMap *out,
                     const QwiOptions *options, QwvDiagnostic *diag) {
    return qwv_gradient_public(src, out, 1, options, diag, QWV_OP_SCHARR);
}

QwvStatus qwv_canny(const QwiView *src, QwiView *edges,
                    const QwvCannyParams *params, const QwiOptions *options,
                    QwvDiagnostic *diag) {
    QwvCannyParams p;
    QwvOpts opts;
    QwvStatus st;
    QwvWorkspaceQuery q;
    QwvDiagnostic qd;
    size_t need = 0;
    size_t count;
    void *ws;
    void *owned = NULL;
    float *f32src;
    float *gx;
    float *gy;
    float *mag;
    uint32_t *queue;
    uint8_t *blur;
    uint8_t *nms;
    QwiView blurv;
    QwiGaussianParams gp;
    QwiOptions io;
    QwiDiagnostic id;
    size_t i;
    uint32_t x, y;
    size_t head = 0, tail = 0;
    if (!qwv_diag_prepare(diag, QWV_OP_CANNY)) return QWV_ERR_INVALID_ARGUMENT;
    st = qwv_resolve_opts(options, &opts, diag, QWV_OP_CANNY);
    if (st != QWV_OK) return st;
    st = qwv_validate_src(src, diag, QWV_OP_CANNY);
    if (st != QWV_OK) return st;
    if (edges == NULL || !qwimg_view_is_valid(edges) || edges->type != QWI_TYPE_U8 ||
        edges->channels != 1u || edges->alpha != QWI_ALPHA_NONE ||
        edges->width != src->width || edges->height != src->height) {
        return qwv_fail(diag, QWV_OP_CANNY, QWV_ERR_INVALID_ARGUMENT, QWV_DIAG_VIEW, 0, 0, 0, 0, 0,
                        "Canny destination must be a same-size U8 gray view");
    }
    if (qwv_points_overlap(src->data, src->size, edges->data, edges->size)) {
        return qwv_fail(diag, QWV_OP_CANNY, QWV_ERR_ALIAS, QWV_DIAG_ALIAS, 0, 0, 0, 0, 0,
                        "Canny source and destination overlap");
    }
    if (params != NULL) p = *params; else qwv_canny_params_init(&p);
    if (p.gaussian_radius > 8u || !isfinite(p.gaussian_sigma) ||
        !(p.gaussian_sigma > 0.0) || !isfinite(p.low_threshold) ||
        !isfinite(p.high_threshold) || p.low_threshold < 0.0 ||
        p.high_threshold > 1.0 || p.low_threshold > p.high_threshold) {
        return qwv_fail(diag, QWV_OP_CANNY, QWV_ERR_INVALID_ARGUMENT, QWV_DIAG_PARAM, 0, 0, 0, 0, 0,
                        "Canny radius/sigma/thresholds are invalid");
    }
    q.operation = QWV_OP_CANNY; q.width = src->width; q.height = src->height;
    q.point_count = 0u; q.params = NULL;
    qwv_diagnostic_init(&qd);
    st = qwv_workspace_required(&q, &need, &qd);
    if (st != QWV_OK) return qwv_fail(diag, QWV_OP_CANNY, QWV_ERR_INTERNAL, QWV_DIAG_INTERNAL, 0, 0, 0, 0, 0, "workspace query failed");
    st = qwv_budget(&opts, src, need, diag, QWV_OP_CANNY);
    if (st != QWV_OK) return st;
    st = qwv_preflight_cancel(&opts, diag, QWV_OP_CANNY);
    if (st != QWV_OK) return st;
    ws = qwv_scratch_acquire(&opts, need, &owned, diag, QWV_OP_CANNY);
    if (ws == NULL) return diag != NULL ? diag->status : QWV_ERR_OUT_OF_MEMORY;
    count = (size_t)src->width * src->height;
    f32src = (float *)ws;
    gx = f32src + count;
    gy = gx + count;
    mag = gy + count;
    queue = (uint32_t *)(mag + count);
    blur = (uint8_t *)(queue + count);
    nms = blur + count;
    /* Gaussian blur U8 -> U8 via ImgProc. */
    if (qwimg_view_init(&blurv, blur, src->width, src->height, 1u, QWI_TYPE_U8,
                      QWI_ALPHA_NONE, 0u) != QWI_OK) {
        qwv_scratch_release(&opts, owned);
        return qwv_fail(diag, QWV_OP_CANNY, QWV_ERR_INTERNAL, QWV_DIAG_INTERNAL, 0, 0, 0, 0, 0, "blur view init failed");
    }
    gp.radius = p.gaussian_radius;
    gp.sigma = p.gaussian_sigma;
    gp.border = QWI_BORDER_CLAMP;
    qwv_imgproc_options(&opts, NULL, 0, &io);
    qwimg_diagnostic_init(&id);
    st = qwimg_filter_gaussian(src, &blurv, &gp, &io, &id);
    if (st != QWI_OK) {
        qwv_scratch_release(&opts, owned);
        return qwv_fail(diag, QWV_OP_CANNY,
                        st == QWI_ERR_CANCELLED ? QWV_ERR_CANCELLED : QWV_ERR_INTERNAL,
                        st == QWI_ERR_CANCELLED ? QWV_DIAG_CANCELLED : QWV_DIAG_INTERNAL,
                        0, 0, 0, 0, 0, "ImgProc Gaussian blur failed");
    }
    st = qwv_gradient_impl(&blurv, 0, gx, gy, f32src, &opts, diag, QWV_OP_CANNY);
    if (st != QWV_OK) {
        qwv_zero_bytes(edges->data, edges->size);
        qwv_scratch_release(&opts, owned);
        return st;
    }
    for (i = 0; i < count; ++i) mag[i] = (float)hypot((double)gx[i], (double)gy[i]);
    /* Non-maximum suppression. */
    for (y = 0; y < src->height; ++y) {
        if (qwv_cancelled(&opts)) {
            qwv_zero_bytes(edges->data, edges->size);
            qwv_scratch_release(&opts, owned);
            return qwv_fail(diag, QWV_OP_CANNY, QWV_ERR_CANCELLED, QWV_DIAG_CANCELLED, 0, y, 0, 0, 0,
                            "cancellation requested during Canny suppression");
        }
        for (x = 0; x < src->width; ++x) {
            size_t idx = (size_t)y * src->width + x;
            float m = mag[idx];
            uint8_t keep = 0;
            if (m >= (float)p.low_threshold) {
                double ax = fabs((double)gx[idx]);
                double ay = fabs((double)gy[idx]);
                uint32_t x1 = x, y1 = y, x2 = x, y2 = y;
                if (ax >= 2.414213562373095 * ay) {
                    x1 = x > 0 ? x - 1 : 0; x2 = x + 1 < src->width ? x + 1 : src->width - 1;
                } else if (ay >= 2.414213562373095 * ax) {
                    y1 = y > 0 ? y - 1 : 0; y2 = y + 1 < src->height ? y + 1 : src->height - 1;
                } else if (gx[idx] * gy[idx] > 0.0f) {
                    x1 = x > 0 ? x - 1 : 0; y1 = y > 0 ? y - 1 : 0;
                    x2 = x + 1 < src->width ? x + 1 : src->width - 1;
                    y2 = y + 1 < src->height ? y + 1 : src->height - 1;
                } else {
                    x1 = x > 0 ? x - 1 : 0; y1 = y + 1 < src->height ? y + 1 : src->height - 1;
                    x2 = x + 1 < src->width ? x + 1 : src->width - 1;
                    y2 = y > 0 ? y - 1 : 0;
                }
                if (m >= mag[(size_t)y1 * src->width + x1] &&
                    m >= mag[(size_t)y2 * src->width + x2]) keep = 1;
            }
            nms[idx] = keep ? (uint8_t)1u : (uint8_t)0u;
        }
    }
    /* Hysteresis: 8-connected BFS from strong maxima. */
    for (i = 0; i < count; ++i) {
        if (nms[i] && mag[i] >= (float)p.high_threshold) {
            nms[i] = 2u;
            queue[tail++] = (uint32_t)i;
        }
    }
    while (head < tail) {
        uint32_t idx = queue[head++];
        uint32_t cx = idx % src->width;
        uint32_t cy = idx / src->width;
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                int64_t nx = (int64_t)cx + dx;
                int64_t ny = (int64_t)cy + dy;
                size_t ni;
                if ((dx == 0 && dy == 0) || nx < 0 || ny < 0 ||
                    nx >= (int64_t)src->width || ny >= (int64_t)src->height) continue;
                ni = (size_t)ny * src->width + (size_t)nx;
                if (nms[ni] == 1u && mag[ni] >= (float)p.low_threshold) {
                    nms[ni] = 2u;
                    queue[tail++] = (uint32_t)ni;
                }
            }
        }
        if ((head & 0xFFFFu) == 0u && qwv_cancelled(&opts)) {
            qwv_zero_bytes(edges->data, edges->size);
            qwv_scratch_release(&opts, owned);
            return qwv_fail(diag, QWV_OP_CANNY, QWV_ERR_CANCELLED, QWV_DIAG_CANCELLED, 0, head, 0, 0, 0,
                            "cancellation requested during Canny hysteresis");
        }
    }
    /* Publish only at the end; source is never touched. */
    for (y = 0; y < edges->height; ++y) {
        uint8_t *row = (uint8_t *)edges->data + (size_t)y * edges->stride;
        for (x = 0; x < edges->width; ++x) {
            row[x] = nms[(size_t)y * src->width + x] == 2u ? 255u : 0u;
        }
    }
    qwv_scratch_release(&opts, owned);
    qwv_succeed(diag, QWV_OP_CANNY, QWV_LOSS_THRESHOLD | QWV_LOSS_QUANTIZATION);
    return QWV_OK;
}
