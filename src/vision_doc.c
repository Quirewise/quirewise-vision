/* quirewise-vision document analysis: quad, skew, split, blank, border,
 * sharpness, illumination and curved-surface deformation field estimation.
 * Vision only returns data; no source pixel is ever modified. */

#include "vision_internal.h"

#include <stdlib.h>
#include <string.h>

static size_t qwv_align8_doc(size_t v) { return (v + 7u) & ~(size_t)7u; }

static QwvStatus qwv_get_hist(const QwiView *src, const QwvOpts *opts,
                              uint64_t bins[256], QwvDiagnostic *diag,
                              QwvOperation op) {
    memset(bins, 0, 256u * sizeof(uint64_t));
    return qwv_histogram_u8(src, bins, opts, diag, op);
}

static QwvStatus qwv_make_fixed_mask(const QwiView *src, uint8_t threshold,
                                     uint8_t *mask_data, QwiView *mask,
                                     const QwvOpts *opts, QwvDiagnostic *diag,
                                     QwvOperation op) {
    if (qwimg_view_init(mask, mask_data, src->width, src->height, 1u,
                      QWI_TYPE_U8, QWI_ALPHA_NONE, 0u) != QWI_OK) {
        return qwv_fail(diag, op, QWV_ERR_INTERNAL, QWV_DIAG_INTERNAL, 0, 0, 0, 0, 0,
                        "mask view initialisation failed");
    }
    return qwv_threshold_fixed(src, threshold, mask, opts, NULL, 0u, diag, op);
}

static QwvStatus qwv_query_need(QwvOperation op, uint32_t w, uint32_t h,
                                uint32_t points, const void *params,
                                size_t *need, QwvDiagnostic *diag) {
    QwvWorkspaceQuery q;
    QwvDiagnostic qd;
    QwvStatus st;
    q.operation = op; q.width = w; q.height = h; q.point_count = points; q.params = params;
    qwv_diagnostic_init(&qd);
    st = qwv_workspace_required(&q, need, &qd);
    if (st != QWV_OK) {
        return qwv_fail(diag, op, st, QWV_DIAG_INTERNAL, 0, 0, 0, 0, 0,
                        "workspace query failed");
    }
    return QWV_OK;
}

/* --------------------------------------------------------- document quad -- */
QwvStatus qwv_detect_document_quad(const QwiView *src,
                                   const QwvQuadParams *params,
                                   QwvQuadResult *result,
                                   const QwiOptions *options,
                                   QwvDiagnostic *diag) {
    QwvQuadParams p;
    QwvOpts opts;
    QwvStatus st;
    size_t need = 0, wh, mask_bytes, quad_bytes;
    void *ws, *owned = NULL;
    uint8_t *mask_data;
    void *quad_ws, *nested;
    QwiView maskv;
    QwvQuadResult best, cand;
    int have = 0;
    int try_light, try_dark;
    if (!qwv_diag_prepare(diag, QWV_OP_DOCUMENT_QUAD)) return QWV_ERR_INVALID_ARGUMENT;
    st = qwv_resolve_opts(options, &opts, diag, QWV_OP_DOCUMENT_QUAD);
    if (st != QWV_OK) return st;
    st = qwv_validate_src(src, diag, QWV_OP_DOCUMENT_QUAD);
    if (st != QWV_OK) return st;
    if (result == NULL) return qwv_fail(diag, QWV_OP_DOCUMENT_QUAD, QWV_ERR_INVALID_ARGUMENT, QWV_DIAG_PARAM, 0, 0, 0, 0, 0, "quad result is required");
    if (params != NULL) p = *params; else qwv_quad_params_init(&p);
    if (!isfinite(p.min_confidence) || p.min_confidence < 0.0 || p.min_confidence > 1.0 ||
        !isfinite(p.min_area_fraction) || p.min_area_fraction < 0.0 || p.min_area_fraction > 1.0 ||
        !isfinite(p.max_line_rms_fraction) || p.max_line_rms_fraction <= 0.0 ||
        p.min_side_points == 0u) {
        return qwv_fail(diag, QWV_OP_DOCUMENT_QUAD, QWV_ERR_INVALID_ARGUMENT, QWV_DIAG_PARAM, 0, 0, 0, 0, 0, "quad parameters are invalid");
    }
    st = qwv_query_need(QWV_OP_DOCUMENT_QUAD, src->width, src->height, 0u, &p, &need, diag);
    if (st != QWV_OK) return st;
    st = qwv_budget(&opts, src, need, diag, QWV_OP_DOCUMENT_QUAD);
    if (st != QWV_OK) return st;
    st = qwv_preflight_cancel(&opts, diag, QWV_OP_DOCUMENT_QUAD);
    if (st != QWV_OK) return st;
    ws = qwv_scratch_acquire(&opts, need, &owned, diag, QWV_OP_DOCUMENT_QUAD);
    if (ws == NULL) return diag != NULL ? diag->status : QWV_ERR_OUT_OF_MEMORY;
    wh = (size_t)src->width * src->height;
    mask_data = (uint8_t *)ws;
    mask_bytes = qwv_align8_doc(wh);
    quad_ws = (uint8_t *)ws + mask_bytes;
    quad_bytes = need - 4096u - mask_bytes;
    nested = (uint8_t *)ws + need - 4096u;
    if (quad_bytes < 16u * (2u * src->width + 2u * src->height) + 16u * (src->width > src->height ? src->width : src->height)) {
        qwv_scratch_release(&opts, owned);
        return qwv_fail(diag, QWV_OP_DOCUMENT_QUAD, QWV_ERR_INTERNAL, QWV_DIAG_INTERNAL, 0, 0, 0, need, 0, "document quad workspace layout failed");
    }
    if (qwimg_view_init(&maskv, mask_data, src->width, src->height, 1u, QWI_TYPE_U8,
                      QWI_ALPHA_NONE, 0u) != QWI_OK) {
        qwv_scratch_release(&opts, owned);
        return qwv_fail(diag, QWV_OP_DOCUMENT_QUAD, QWV_ERR_INTERNAL, QWV_DIAG_INTERNAL, 0, 0, 0, 0, 0, "mask view init failed");
    }
    /* Otsu selection itself stays in ImgProc; Vision consumes the mask. */
    st = qwv_threshold_otsu(src, &maskv, &opts, nested, 4096u, diag, QWV_OP_DOCUMENT_QUAD);
    if (st != QWV_OK) {
        qwv_scratch_release(&opts, owned);
        return st;
    }
    try_light = p.polarity == QWV_PAGE_POLARITY_AUTO || p.polarity == QWV_PAGE_POLARITY_LIGHT;
    try_dark = p.polarity == QWV_PAGE_POLARITY_AUTO || p.polarity == QWV_PAGE_POLARITY_DARK;
    memset(&best, 0, sizeof(best));
    best.state = QWV_DETECTION_NONE;
    if (try_light) {
        memset(&cand, 0, sizeof(cand));
        st = qwv_quad_from_mask(&maskv, &p, 0, &cand, &opts, quad_ws, quad_bytes, diag);
        if (st != QWV_OK) { qwv_scratch_release(&opts, owned); return st; }
        best = cand; have = 1;
    }
    if (try_dark) {
        memset(&cand, 0, sizeof(cand));
        st = qwv_quad_from_mask(&maskv, &p, 1, &cand, &opts, quad_ws, quad_bytes, diag);
        if (st != QWV_OK) { qwv_scratch_release(&opts, owned); return st; }
        if (!have || (int)cand.state > (int)best.state ||
            ((int)cand.state == (int)best.state && cand.confidence > best.confidence)) {
            best = cand;
            have = 1;
        }
    }
    *result = best;
    qwv_scratch_release(&opts, owned);
    qwv_succeed(diag, QWV_OP_DOCUMENT_QUAD, QWV_LOSS_THRESHOLD);
    return QWV_OK;
}

/* --------------------------------------------------------------- skew ---- */
static double qwv_proj_score(const uint8_t *mask, uint32_t w, uint32_t h,
                             int ink_dark, double angle, uint32_t *hist,
                             uint32_t hist_size) {
    double rad = angle * (3.14159265358979323846 / 180.0);
    double sine = sin(rad), cosine = cos(rad);
    double cx = (double)w * 0.5, cy = (double)h * 0.5;
    uint32_t x, y;
    uint64_t score = 0;
    memset(hist, 0, (size_t)hist_size * sizeof(uint32_t));
    for (y = 0; y < h; ++y) {
        const uint8_t *row = mask + (size_t)y * w;
        for (x = 0; x < w; ++x) {
            int is_ink = ink_dark ? (row[x] == 0u) : (row[x] != 0u);
            double yy;
            long bin;
            if (!is_ink) continue;
            yy = ((double)y + 0.5 - cy) * cosine - ((double)x + 0.5 - cx) * sine + cy;
            bin = (long)floor(yy + 0.5);
            if (bin < 0) bin = 0;
            if ((uint32_t)bin >= hist_size) bin = (long)hist_size - 1;
            hist[bin]++;
        }
    }
    for (x = 0; x < hist_size; ++x) score += (uint64_t)hist[x] * hist[x];
    return (double)score;
}

QwvStatus qwv_estimate_skew(const QwiView *src, const QwvSkewParams *params,
                            QwvSkewResult *result, const QwiOptions *options,
                            QwvDiagnostic *diag) {
    QwvSkewParams p;
    QwvOpts opts;
    QwvStatus st;
    size_t need = 0;
    void *ws, *owned = NULL;
    uint64_t bins[256];
    uint32_t sw, sh, step, hist_size;
    uint8_t *small_data, *mask_data;
    QwiView smallv, maskv;
    uint32_t x, y;
    uint64_t total_px, p5, p95, dark_px = 0, ink_count = 0;
    double mean = 0.0, contrast, threshold_d;
    int ink_dark;
    double best_angle = 0.0, best_score = 0.0, zero_score = 0.0, focus, conf;
    double coarse_sum = 0.0, mean_score;
    int coarse_count = 0;
    uint32_t *hist;
    int ncoarse, k;
    if (!qwv_diag_prepare(diag, QWV_OP_ESTIMATE_SKEW)) return QWV_ERR_INVALID_ARGUMENT;
    st = qwv_resolve_opts(options, &opts, diag, QWV_OP_ESTIMATE_SKEW);
    if (st != QWV_OK) return st;
    st = qwv_validate_src(src, diag, QWV_OP_ESTIMATE_SKEW);
    if (st != QWV_OK) return st;
    if (result == NULL || params == NULL) {
        /* defaults are allowed for params; result required */
    }
    if (result == NULL) return qwv_fail(diag, QWV_OP_ESTIMATE_SKEW, QWV_ERR_INVALID_ARGUMENT, QWV_DIAG_PARAM, 0, 0, 0, 0, 0, "skew result is required");
    if (params != NULL) p = *params; else qwv_skew_params_init(&p);
    if (p.max_dimension == 0u || p.max_dimension > 8192u ||
        !(p.coarse_step_degrees > 0.0) || !(p.coarse_range_degrees >= 0.0) ||
        !(p.coarse_range_degrees <= 45.0) || !(p.fine_step_degrees > 0.0) ||
        !(p.fine_range_degrees >= 0.0) || !(p.fine_range_degrees <= 10.0)) {
        return qwv_fail(diag, QWV_OP_ESTIMATE_SKEW, QWV_ERR_INVALID_ARGUMENT, QWV_DIAG_PARAM, 0, 0, 0, 0, 0, "skew parameters are invalid");
    }
    st = qwv_query_need(QWV_OP_ESTIMATE_SKEW, src->width, src->height, 0u, &p, &need, diag);
    if (st != QWV_OK) return st;
    st = qwv_budget(&opts, src, need, diag, QWV_OP_ESTIMATE_SKEW);
    if (st != QWV_OK) return st;
    st = qwv_preflight_cancel(&opts, diag, QWV_OP_ESTIMATE_SKEW);
    if (st != QWV_OK) return st;
    ws = qwv_scratch_acquire(&opts, need, &owned, diag, QWV_OP_ESTIMATE_SKEW);
    if (ws == NULL) return diag != NULL ? diag->status : QWV_ERR_OUT_OF_MEMORY;
    step = 1u;
    {
        uint32_t md = src->width > src->height ? src->width : src->height;
        if (md > p.max_dimension) step = (md + p.max_dimension - 1u) / p.max_dimension;
    }
    sw = (src->width - 1u) / step + 1u;
    sh = (src->height - 1u) / step + 1u;
    small_data = (uint8_t *)ws;
    mask_data = small_data + (size_t)sw * sh;
    hist_size = (uint32_t)ceil(hypot((double)sw, (double)sh)) + 8u;
    {
        size_t off = qwv_align8_doc(2u * (size_t)sw * sh);
        hist = (uint32_t *)((uint8_t *)ws + off);
    }
    memset(&bins, 0, sizeof(bins));
    memset(&maskv, 0, sizeof(maskv));
    if (qwimg_view_init(&smallv, small_data, sw, sh, 1u, QWI_TYPE_U8,
                      QWI_ALPHA_NONE, 0u) != QWI_OK) {
        qwv_scratch_release(&opts, owned);
        return qwv_fail(diag, QWV_OP_ESTIMATE_SKEW, QWV_ERR_INTERNAL, QWV_DIAG_INTERNAL, 0, 0, 0, 0, 0, "small view init failed");
    }
    if (step == 1u) {
        for (y = 0; y < sh; ++y) {
            memcpy(small_data + (size_t)y * sw,
                   (const uint8_t *)src->data + (size_t)y * src->stride, sw);
        }
    } else {
        st = qwv_scale_nearest(src, &smallv, &opts, diag, QWV_OP_ESTIMATE_SKEW);
        if (st != QWV_OK) { qwv_scratch_release(&opts, owned); return st; }
    }
    st = qwv_get_hist(&smallv, &opts, bins, diag, QWV_OP_ESTIMATE_SKEW);
    if (st != QWV_OK) { qwv_scratch_release(&opts, owned); return st; }
    total_px = (uint64_t)sw * sh;
    p5 = qwv_percentile_from_hist(bins, total_px, 0.05);
    p95 = qwv_percentile_from_hist(bins, total_px, 0.95);
    contrast = (double)p95 - (double)p5;
    for (k = 0; k < 256; ++k) { mean += (double)k * (double)bins[k]; dark_px += bins[k]; }
    mean /= (double)(total_px ? total_px : 1u);
    if (contrast < 8.0) {
        memset(result, 0, sizeof(*result));
        result->state = QWV_DETECTION_NONE;
        qwv_scratch_release(&opts, owned);
        qwv_succeed(diag, QWV_OP_ESTIMATE_SKEW, QWV_LOSS_THRESHOLD | QWV_LOSS_DOWNSAMPLE);
        return QWV_OK;
    }
    if (p.polarity == QWV_INK_POLARITY_DARK) ink_dark = 1;
    else if (p.polarity == QWV_INK_POLARITY_LIGHT) ink_dark = 0;
    else ink_dark = mean >= 128.0 ? 1 : 0;
    threshold_d = ((double)p5 + (double)p95) * 0.5;
    if (threshold_d < 0.0) threshold_d = 0.0;
    if (threshold_d > 254.0) threshold_d = 254.0;
    st = qwv_make_fixed_mask(&smallv, (uint8_t)floor(threshold_d + 0.5), mask_data, &maskv, &opts, diag, QWV_OP_ESTIMATE_SKEW);
    if (st != QWV_OK) { qwv_scratch_release(&opts, owned); return st; }
    for (y = 0; y < sh; ++y) {
        for (x = 0; x < sw; ++x) {
            int is_ink = ink_dark ? (mask_data[(size_t)y * sw + x] == 0u) : (mask_data[(size_t)y * sw + x] != 0u);
            if (is_ink) ink_count++;
        }
    }
    if (ink_count < 32u) {
        memset(result, 0, sizeof(*result));
        result->state = QWV_DETECTION_NONE;
        result->ink_pixels = ink_count;
        qwv_scratch_release(&opts, owned);
        qwv_succeed(diag, QWV_OP_ESTIMATE_SKEW, QWV_LOSS_THRESHOLD | QWV_LOSS_DOWNSAMPLE);
        return QWV_OK;
    }
    zero_score = qwv_proj_score(mask_data, sw, sh, ink_dark, 0.0, hist, hist_size);
    best_score = zero_score;
    best_angle = 0.0;
    ncoarse = (int)floor(p.coarse_range_degrees / p.coarse_step_degrees + 0.5);
    if (ncoarse < 0) ncoarse = 0;
    if (ncoarse > 180) ncoarse = 180;
    for (k = -ncoarse; k <= ncoarse; ++k) {
        double angle = (double)k * p.coarse_step_degrees;
        double score;
        if (qwv_cancelled(&opts)) { qwv_scratch_release(&opts, owned); return qwv_fail(diag, QWV_OP_ESTIMATE_SKEW, QWV_ERR_CANCELLED, QWV_DIAG_CANCELLED, 0, k, 0, 0, 0, "cancellation requested during skew search"); }
        score = qwv_proj_score(mask_data, sw, sh, ink_dark, angle, hist, hist_size);
        coarse_sum += score; coarse_count++;
        if (score > best_score) { best_score = score; best_angle = angle; }
    }
    {
        int nfine = (int)floor(p.fine_range_degrees / p.fine_step_degrees + 0.5);
        double center = best_angle;
        if (nfine > 200) nfine = 200;
        for (k = -nfine; k <= nfine; ++k) {
            double angle = center + (double)k * p.fine_step_degrees;
            double score;
            if (score = qwv_proj_score(mask_data, sw, sh, ink_dark, angle, hist, hist_size), score > best_score) {
                best_score = score; best_angle = angle;
            }
        }
    }
    focus = best_score * (double)hist_size / ((double)ink_count * (double)ink_count);
    conf = (focus - 1.0) / 2.0;
    if (conf < 0.0) conf = 0.0;
    if (conf > 1.0) conf = 1.0;
    if (fabs(best_angle) > 0.08 && best_score < zero_score * 1.005) conf *= 0.2;
    /* Structure gate: real text baselines give a projection peak clearly
     * above the mean score over the coarse angle sweep.  Pseudo-random
     * speckle has a nearly flat score profile and must not be reported as a
     * confident skew; damp it to LOW_CONFIDENCE. */
    mean_score =
        coarse_count > 0 ? coarse_sum / (double)coarse_count : zero_score;
    if (best_score < mean_score * 1.15) conf *= 0.25;
    result->ink_pixels = ink_count;
    result->baseline_angle_degrees = best_angle;
    result->correction_angle_degrees = -best_angle;
    result->confidence = conf;
    result->state = (conf >= p.min_confidence) ? QWV_DETECTION_FOUND : QWV_DETECTION_LOW_CONFIDENCE;
    qwv_scratch_release(&opts, owned);
    qwv_succeed(diag, QWV_OP_ESTIMATE_SKEW, QWV_LOSS_THRESHOLD | QWV_LOSS_DOWNSAMPLE);
    (void)dark_px;
    return QWV_OK;
}

/* -------------------------------------------------------------- split ---- */
QwvStatus qwv_detect_split(const QwiView *src, const QwvSplitParams *params,
                          QwvSplitResult *result, const QwiOptions *options,
                          QwvDiagnostic *diag) {
    QwvSplitParams p;
    QwvOpts opts;
    QwvStatus st;
    uint32_t x, y;
    uint32_t center, radius, start, end, best_x = 0;
    uint64_t best_dark = 0, sum_dark = 0, count_cols = 0;
    double contrast, conf;
    if (!qwv_diag_prepare(diag, QWV_OP_DETECT_SPLIT)) return QWV_ERR_INVALID_ARGUMENT;
    st = qwv_resolve_opts(options, &opts, diag, QWV_OP_DETECT_SPLIT);
    if (st != QWV_OK) return st;
    st = qwv_validate_src(src, diag, QWV_OP_DETECT_SPLIT);
    if (st != QWV_OK) return st;
    if (result == NULL) return qwv_fail(diag, QWV_OP_DETECT_SPLIT, QWV_ERR_INVALID_ARGUMENT, QWV_DIAG_PARAM, 0, 0, 0, 0, 0, "split result is required");
    if (params != NULL) p = *params; else qwv_split_params_init(&p);
    if (!(p.search_fraction >= 0.02) || p.search_fraction > 0.45 ||
        !(p.min_contrast >= 0.0) || !(p.min_confidence >= 0.0 && p.min_confidence <= 1.0)) {
        return qwv_fail(diag, QWV_OP_DETECT_SPLIT, QWV_ERR_INVALID_ARGUMENT, QWV_DIAG_PARAM, 0, 0, 0, 0, 0, "split parameters are invalid");
    }
    st = qwv_budget(&opts, src, 0u, diag, QWV_OP_DETECT_SPLIT);
    if (st != QWV_OK) return st;
    st = qwv_preflight_cancel(&opts, diag, QWV_OP_DETECT_SPLIT);
    if (st != QWV_OK) return st;
    center = src->width / 2u;
    radius = (uint32_t)floor(p.search_fraction * (double)src->width);
    if (radius < 1u) radius = 1u;
    start = center > radius ? center - radius : 0u;
    end = center + radius;
    if (end >= src->width) end = src->width - 1u;
    if (start > end) start = end;
    for (x = start; x <= end; ++x) {
        uint64_t dark = 0;
        if (qwv_cancelled(&opts)) return qwv_fail(diag, QWV_OP_DETECT_SPLIT, QWV_ERR_CANCELLED, QWV_DIAG_CANCELLED, 0, x, 0, 0, 0, "cancellation requested during split scan");
        for (y = 0; y < src->height; ++y) dark += 255u - ((const uint8_t *)src->data)[(size_t)y * src->stride + x];
        if (dark > best_dark || count_cols == 0u) { best_dark = dark; best_x = x; }
        sum_dark += dark;
        count_cols++;
    }
    {
        double denom = (double)src->height * 255.0;
        double best_norm = (double)best_dark / denom;
        double avg_norm = count_cols ? (double)sum_dark / (double)count_cols / denom : 0.0;
        contrast = best_norm - avg_norm;
    }
    conf = contrast / 0.35;
    if (conf < 0.0) conf = 0.0;
    if (conf > 1.0) conf = 1.0;
    result->split_x = (double)best_x;
    result->contrast = contrast;
    result->confidence = conf;
    if (contrast >= p.min_contrast && conf >= p.min_confidence) result->state = QWV_DETECTION_FOUND;
    else result->state = contrast > 0.0 ? QWV_DETECTION_LOW_CONFIDENCE : QWV_DETECTION_NONE;
    qwv_succeed(diag, QWV_OP_DETECT_SPLIT, 0u);
    return QWV_OK;
}

/* -------------------------------------------------------------- blank ---- */
QwvStatus qwv_detect_blank(const QwiView *src, const QwvBlankParams *params,
                           QwvBlankResult *result, const QwiOptions *options,
                           QwvDiagnostic *diag) {
    QwvBlankParams p;
    QwvOpts opts;
    QwvStatus st;
    uint64_t bins[256];
    uint64_t total, p5, p95, dark = 0, k;
    double contrast, dark_fraction, conf;
    uint32_t threshold;
    if (!qwv_diag_prepare(diag, QWV_OP_DETECT_BLANK)) return QWV_ERR_INVALID_ARGUMENT;
    st = qwv_resolve_opts(options, &opts, diag, QWV_OP_DETECT_BLANK);
    if (st != QWV_OK) return st;
    st = qwv_validate_src(src, diag, QWV_OP_DETECT_BLANK);
    if (st != QWV_OK) return st;
    if (result == NULL) return qwv_fail(diag, QWV_OP_DETECT_BLANK, QWV_ERR_INVALID_ARGUMENT, QWV_DIAG_PARAM, 0, 0, 0, 0, 0, "blank result is required");
    if (params != NULL) p = *params; else qwv_blank_params_init(&p);
    if (!(p.noise_contrast >= 0.0) || !(p.min_contrast >= p.noise_contrast) ||
        !(p.max_ink_fraction > 0.0 && p.max_ink_fraction <= 1.0) ||
        !(p.min_confidence >= 0.0 && p.min_confidence <= 1.0)) {
        return qwv_fail(diag, QWV_OP_DETECT_BLANK, QWV_ERR_INVALID_ARGUMENT, QWV_DIAG_PARAM, 0, 0, 0, 0, 0, "blank parameters are invalid");
    }
    st = qwv_budget(&opts, src, 0u, diag, QWV_OP_DETECT_BLANK);
    if (st != QWV_OK) return st;
    st = qwv_preflight_cancel(&opts, diag, QWV_OP_DETECT_BLANK);
    if (st != QWV_OK) return st;
    st = qwv_get_hist(src, &opts, bins, diag, QWV_OP_DETECT_BLANK);
    if (st != QWV_OK) return st;
    total = (uint64_t)src->width * src->height;
    p5 = qwv_percentile_from_hist(bins, total, 0.05);
    p95 = qwv_percentile_from_hist(bins, total, 0.95);
    contrast = (double)p95 - (double)p5;
    memset(result, 0, sizeof(*result));
    result->contrast = contrast;
    if (contrast <= p.noise_contrast) {
        /* Percentiles report a near-uniform page.  Pixels inside the noise
         * band do not count as ink, but pixels clearly below it do: sparse
         * ink can cover less than the 5% tail and would otherwise be
         * invisible to p5/p95 and misclassified as a high-confidence blank
         * (auto-deletable). */
        double floor_v = (double)p95 - p.noise_contrast;
        uint32_t ink_limit;
        if (floor_v <= 0.0) {
            ink_limit = 0u;
        } else if (floor_v >= 255.0) {
            ink_limit = 255u;
        } else {
            ink_limit = (uint32_t)floor(floor_v);
        }
        for (k = 0; k <= ink_limit; ++k) dark += bins[k];
        dark_fraction = total ? (double)dark / (double)total : 0.0;
        result->dark_fraction = dark_fraction;
        if (dark == 0u) {
            result->state = QWV_DETECTION_FOUND;
            result->is_blank = 1;
            result->dark_fraction = 0.0;
            result->confidence = 1.0;
            qwv_succeed(diag, QWV_OP_DETECT_BLANK, 0u);
            return QWV_OK;
        }
    } else {
        threshold = (uint32_t)floor(((double)p5 + (double)p95) * 0.5);
        if (threshold > 255u) threshold = 255u;
        for (k = 0; k <= threshold; ++k) dark += bins[k];
        dark_fraction = total ? (double)dark / (double)total : 0.0;
        result->dark_fraction = dark_fraction;
        if (contrast < p.min_contrast) {
            result->state = QWV_DETECTION_LOW_CONFIDENCE;
            result->is_blank = 0;
            result->confidence = 0.0;
            qwv_succeed(diag, QWV_OP_DETECT_BLANK, QWV_LOSS_THRESHOLD);
            return QWV_OK;
        }
    }
    conf = fabs(dark_fraction - p.max_ink_fraction) / p.max_ink_fraction;
    if (conf > 1.0) conf = 1.0;
    result->confidence = conf;
    result->state = (conf >= p.min_confidence) ? QWV_DETECTION_FOUND : QWV_DETECTION_LOW_CONFIDENCE;
    result->is_blank = (result->state == QWV_DETECTION_FOUND && dark_fraction <= p.max_ink_fraction) ? 1 : 0;
    qwv_succeed(diag, QWV_OP_DETECT_BLANK, QWV_LOSS_THRESHOLD);
    return QWV_OK;
}

/* -------------------------------------------------------------- border --- */
QwvStatus qwv_detect_black_border(const QwiView *src,
                                  const QwvBorderParams *params,
                                  QwvBorderResult *result,
                                  const QwiOptions *options,
                                  QwvDiagnostic *diag) {
    QwvBorderParams p;
    QwvOpts opts;
    QwvStatus st;
    size_t need = 0;
    void *ws, *owned = NULL;
    uint64_t bins[256];
    uint64_t total, p5, p95, k;
    double contrast, threshold_d, conf;
    uint8_t *mask_data;
    QwiView maskv;
    uint32_t limit_y, limit_x, top = 0, bottom = 0, left = 0, right = 0;
    if (!qwv_diag_prepare(diag, QWV_OP_DETECT_BLACK_BORDER)) return QWV_ERR_INVALID_ARGUMENT;
    st = qwv_resolve_opts(options, &opts, diag, QWV_OP_DETECT_BLACK_BORDER);
    if (st != QWV_OK) return st;
    st = qwv_validate_src(src, diag, QWV_OP_DETECT_BLACK_BORDER);
    if (st != QWV_OK) return st;
    if (result == NULL) return qwv_fail(diag, QWV_OP_DETECT_BLACK_BORDER, QWV_ERR_INVALID_ARGUMENT, QWV_DIAG_PARAM, 0, 0, 0, 0, 0, "border result is required");
    if (params != NULL) p = *params; else qwv_border_params_init(&p);
    if (!(p.max_fraction >= 0.0 && p.max_fraction <= 0.45) ||
        !(p.dark_row_fraction > 0.0 && p.dark_row_fraction <= 1.0) ||
        !(p.min_contrast >= 0.0)) {
        return qwv_fail(diag, QWV_OP_DETECT_BLACK_BORDER, QWV_ERR_INVALID_ARGUMENT, QWV_DIAG_PARAM, 0, 0, 0, 0, 0, "border parameters are invalid");
    }
    st = qwv_query_need(QWV_OP_DETECT_BLACK_BORDER, src->width, src->height, 0u, &p, &need, diag);
    if (st != QWV_OK) return st;
    st = qwv_budget(&opts, src, need, diag, QWV_OP_DETECT_BLACK_BORDER);
    if (st != QWV_OK) return st;
    st = qwv_preflight_cancel(&opts, diag, QWV_OP_DETECT_BLACK_BORDER);
    if (st != QWV_OK) return st;
    st = qwv_get_hist(src, &opts, bins, diag, QWV_OP_DETECT_BLACK_BORDER);
    if (st != QWV_OK) return st;
    total = (uint64_t)src->width * src->height;
    p5 = qwv_percentile_from_hist(bins, total, 0.05);
    p95 = qwv_percentile_from_hist(bins, total, 0.95);
    contrast = (double)p95 - (double)p5;
    memset(result, 0, sizeof(*result));
    result->contrast = contrast;
    if (contrast < p.min_contrast) {
        result->state = QWV_DETECTION_LOW_CONFIDENCE;
        result->confidence = 0.0;
        qwv_succeed(diag, QWV_OP_DETECT_BLACK_BORDER, QWV_LOSS_THRESHOLD);
        return QWV_OK;
    }
    ws = qwv_scratch_acquire(&opts, need, &owned, diag, QWV_OP_DETECT_BLACK_BORDER);
    if (ws == NULL) return diag != NULL ? diag->status : QWV_ERR_OUT_OF_MEMORY;
    mask_data = (uint8_t *)ws;
    threshold_d = ((double)p5 + (double)p95) * 0.5;
    if (threshold_d < 0.0) threshold_d = 0.0;
    if (threshold_d > 254.0) threshold_d = 254.0;
    st = qwv_make_fixed_mask(src, (uint8_t)floor(threshold_d + 0.5), mask_data, &maskv, &opts, diag, QWV_OP_DETECT_BLACK_BORDER);
    if (st != QWV_OK) { qwv_scratch_release(&opts, owned); return st; }
    limit_y = (uint32_t)floor(p.max_fraction * (double)src->height);
    limit_x = (uint32_t)floor(p.max_fraction * (double)src->width);
    while (top < limit_y && top + 1u < src->height) {
        uint32_t x, dark = 0;
        const uint8_t *row = mask_data + (size_t)top * src->width;
        for (x = 0; x < src->width; ++x) if (row[x] == 0u) dark++;
        if ((double)dark + 1e-12 < p.dark_row_fraction * (double)src->width) break;
        top++;
    }
    while (bottom < limit_y && top + bottom + 1u < src->height) {
        uint32_t x, dark = 0;
        const uint8_t *row = mask_data + (size_t)(src->height - 1u - bottom) * src->width;
        for (x = 0; x < src->width; ++x) if (row[x] == 0u) dark++;
        if ((double)dark + 1e-12 < p.dark_row_fraction * (double)src->width) break;
        bottom++;
    }
    while (left < limit_x && left + 1u < src->width) {
        uint32_t y, dark = 0, n = src->height - top - bottom;
        for (y = top; y < src->height - bottom; ++y) if (mask_data[(size_t)y * src->width + left] == 0u) dark++;
        if ((double)dark + 1e-12 < p.dark_row_fraction * (double)n) break;
        left++;
    }
    while (right < limit_x && left + right + 1u < src->width) {
        uint32_t y, dark = 0, n = src->height - top - bottom;
        for (y = top; y < src->height - bottom; ++y) if (mask_data[(size_t)y * src->width + (src->width - 1u - right)] == 0u) dark++;
        if ((double)dark + 1e-12 < p.dark_row_fraction * (double)n) break;
        right++;
    }
    conf = contrast / (2.0 * p.min_contrast);
    if (conf > 1.0) conf = 1.0;
    if (conf < 0.0) conf = 0.0;
    result->top = top; result->bottom = bottom; result->left = left; result->right = right;
    result->confidence = conf;
    result->state = (conf >= 0.5) ? QWV_DETECTION_FOUND : QWV_DETECTION_LOW_CONFIDENCE;
    qwv_scratch_release(&opts, owned);
    qwv_succeed(diag, QWV_OP_DETECT_BLACK_BORDER, QWV_LOSS_THRESHOLD);
    (void)k;
    return QWV_OK;
}

/* ------------------------------------------------------ content region --- */
QwvStatus qwv_detect_content_region(const QwiView *src,
                                    const QwvContentRegionParams *params,
                                    QwvContentRegionResult *result,
                                    const QwiOptions *options,
                                    QwvDiagnostic *diag) {
    QwvContentRegionParams p;
    QwvContentRegionResult zero;
    QwvOpts opts;
    QwvStatus st;
    size_t need = 0, wh, mask_bytes;
    void *ws = NULL, *owned = NULL, *nested;
    uint8_t *mask_data;
    QwiView maskv;
    uint32_t x, y;
    uint32_t roi_x0 = 0, roi_y0 = 0, roi_x1, roi_y1;
    uint32_t limit_x, limit_y, peeled;
    uint32_t min_x, min_y, max_x, max_y;
    uint64_t dark_count = 0, bright_count = 0;
    uint64_t ink_count;
    uint64_t minx, miny, maxx, maxy, out_w, out_h;
    int has_ink = 0;
    int ink_dark = 1;
    int constant = 1;
    uint8_t first_value;
    memset(&zero, 0, sizeof(zero));
    if (!qwv_diag_prepare(diag, QWV_OP_DETECT_CONTENT_REGION))
        return QWV_ERR_INVALID_ARGUMENT;
    st = qwv_resolve_opts(options, &opts, diag, QWV_OP_DETECT_CONTENT_REGION);
    if (st != QWV_OK) return st;
    st = qwv_validate_src(src, diag, QWV_OP_DETECT_CONTENT_REGION);
    if (st != QWV_OK) return st;
    if (result == NULL) {
        return qwv_fail(diag, QWV_OP_DETECT_CONTENT_REGION,
                        QWV_ERR_INVALID_ARGUMENT, QWV_DIAG_PARAM,
                        0, 0, 0, 0, 0, "content region result is required");
    }
    if (params != NULL) p = *params; else qwv_content_region_params_init(&p);
    if ((p.polarity != QWV_INK_POLARITY_AUTO &&
         p.polarity != QWV_INK_POLARITY_DARK &&
         p.polarity != QWV_INK_POLARITY_LIGHT) ||
        !isfinite(p.border_peel_fraction) || p.border_peel_fraction < 0.0 ||
        p.border_peel_fraction > 0.25 ||
        !isfinite(p.dark_line_fraction) || p.dark_line_fraction <= 0.0 ||
        p.dark_line_fraction > 1.0 ||
        !isfinite(p.min_width_fraction) || p.min_width_fraction < 0.0 ||
        p.min_width_fraction > 1.0 ||
        !isfinite(p.min_height_fraction) || p.min_height_fraction < 0.0 ||
        p.min_height_fraction > 1.0 ||
        !isfinite(p.min_confidence) || p.min_confidence < 0.0 ||
        p.min_confidence > 1.0) {
        return qwv_fail(diag, QWV_OP_DETECT_CONTENT_REGION,
                        QWV_ERR_INVALID_ARGUMENT, QWV_DIAG_PARAM,
                        0, 0, 0, 0, 0, "content region parameters are invalid");
    }
    st = qwv_query_need(QWV_OP_DETECT_CONTENT_REGION, src->width, src->height,
                        0u, &p, &need, diag);
    if (st != QWV_OK) return st;
    st = qwv_budget(&opts, src, need, diag, QWV_OP_DETECT_CONTENT_REGION);
    if (st != QWV_OK) return st;
    st = qwv_preflight_cancel(&opts, diag, QWV_OP_DETECT_CONTENT_REGION);
    if (st != QWV_OK) return st;
    ws = qwv_scratch_acquire(&opts, need, &owned, diag,
                             QWV_OP_DETECT_CONTENT_REGION);
    if (ws == NULL)
        return diag != NULL ? diag->status : QWV_ERR_OUT_OF_MEMORY;
    wh = (size_t)src->width * src->height;
    mask_bytes = qwv_align8_doc(wh);
    if (mask_bytes + 4096u > need) {
        qwv_scratch_release(&opts, owned);
        *result = zero;
        return qwv_fail(diag, QWV_OP_DETECT_CONTENT_REGION,
                        QWV_ERR_INTERNAL, QWV_DIAG_INTERNAL, 0, 0, 0, need, 0,
                        "content region workspace layout failed");
    }
    mask_data = (uint8_t *)ws;
    nested = (uint8_t *)ws + need - 4096u;
    if (qwimg_view_init(&maskv, mask_data, src->width, src->height, 1u,
                      QWI_TYPE_U8, QWI_ALPHA_NONE, 0u) != QWI_OK) {
        qwv_scratch_release(&opts, owned);
        *result = zero;
        return qwv_fail(diag, QWV_OP_DETECT_CONTENT_REGION,
                        QWV_ERR_INTERNAL, QWV_DIAG_INTERNAL, 0, 0, 0, 0, 0,
                        "content region mask view init failed");
    }
    st = qwv_threshold_otsu(src, &maskv, &opts, nested, 4096u, diag,
                            QWV_OP_DETECT_CONTENT_REGION);
    if (st != QWV_OK) {
        qwv_scratch_release(&opts, owned);
        *result = zero;
        return st;
    }
    first_value = ((const uint8_t *)src->data)[0];
    for (y = 0; y < src->height; ++y) {
        const uint8_t *srow = (const uint8_t *)src->data + (size_t)y * src->stride;
        const uint8_t *mrow = mask_data + (size_t)y * src->width;
        for (x = 0; x < src->width; ++x) {
            if (srow[x] != first_value) constant = 0;
            if (mrow[x] == 0u) ++dark_count; else ++bright_count;
        }
    }
    if (constant) {
        /* Old Otsu fallback treats a constant page as all-ink only for value
         * zero under dark polarity; constant brighter pages have no dark ink.
         * Keep that legacy behavior instead of treating an all-zero OTSU mask
         * as dark ink unconditionally. */
        if (first_value == 0u &&
            (p.polarity == QWV_INK_POLARITY_DARK ||
             p.polarity == QWV_INK_POLARITY_AUTO)) {
            ink_dark = 1;
        } else {
            *result = zero;
            qwv_scratch_release(&opts, owned);
            qwv_succeed(diag, QWV_OP_DETECT_CONTENT_REGION, QWV_LOSS_THRESHOLD);
            return QWV_OK;
        }
    } else if (p.polarity == QWV_INK_POLARITY_DARK) {
        ink_dark = 1;
    } else if (p.polarity == QWV_INK_POLARITY_LIGHT) {
        ink_dark = 0;
    } else {
        ink_dark = dark_count <= bright_count ? 1 : 0;
    }

    roi_x1 = src->width;
    roi_y1 = src->height;
    limit_y = (uint32_t)floor(p.border_peel_fraction * (double)src->height);
    limit_x = (uint32_t)floor(p.border_peel_fraction * (double)src->width);
    peeled = 0;
    while (roi_y0 + 1u < roi_y1 && peeled < limit_y) {
        ink_count = 0;
        for (x = roi_x0; x < roi_x1; ++x) {
            uint8_t m = mask_data[(size_t)roi_y0 * src->width + x];
            if (ink_dark ? (m == 0u) : (m != 0u)) ++ink_count;
        }
        if ((double)ink_count <
            p.dark_line_fraction * (double)(roi_x1 - roi_x0) - 1e-12) break;
        ++roi_y0; ++peeled;
    }
    peeled = 0;
    while (roi_y0 + 1u < roi_y1 && peeled < limit_y) {
        ink_count = 0;
        for (x = roi_x0; x < roi_x1; ++x) {
            uint8_t m = mask_data[(size_t)(roi_y1 - 1u) * src->width + x];
            if (ink_dark ? (m == 0u) : (m != 0u)) ++ink_count;
        }
        if ((double)ink_count <
            p.dark_line_fraction * (double)(roi_x1 - roi_x0) - 1e-12) break;
        --roi_y1; ++peeled;
    }
    peeled = 0;
    while (roi_x0 + 1u < roi_x1 && peeled < limit_x) {
        ink_count = 0;
        for (y = roi_y0; y < roi_y1; ++y) {
            uint8_t m = mask_data[(size_t)y * src->width + roi_x0];
            if (ink_dark ? (m == 0u) : (m != 0u)) ++ink_count;
        }
        if ((double)ink_count <
            p.dark_line_fraction * (double)(roi_y1 - roi_y0) - 1e-12) break;
        ++roi_x0; ++peeled;
    }
    peeled = 0;
    while (roi_x0 + 1u < roi_x1 && peeled < limit_x) {
        ink_count = 0;
        for (y = roi_y0; y < roi_y1; ++y) {
            uint8_t m = mask_data[(size_t)y * src->width + (roi_x1 - 1u)];
            if (ink_dark ? (m == 0u) : (m != 0u)) ++ink_count;
        }
        if ((double)ink_count <
            p.dark_line_fraction * (double)(roi_y1 - roi_y0) - 1e-12) break;
        --roi_x1; ++peeled;
    }

    min_x = src->width;
    min_y = src->height;
    max_x = max_y = 0u;
    for (y = roi_y0; y < roi_y1; ++y) {
        for (x = roi_x0; x < roi_x1; ++x) {
            uint8_t m = mask_data[(size_t)y * src->width + x];
            if (ink_dark ? (m == 0u) : (m != 0u)) {
                if (x < min_x) min_x = x;
                if (x > max_x) max_x = x;
                if (y < min_y) min_y = y;
                if (y > max_y) max_y = y;
                has_ink = 1;
            }
        }
    }
    if (!has_ink) {
        *result = zero;
        qwv_scratch_release(&opts, owned);
        qwv_succeed(diag, QWV_OP_DETECT_CONTENT_REGION, QWV_LOSS_THRESHOLD);
        return QWV_OK;
    }
    minx = min_x;
    miny = min_y;
    maxx = max_x;
    maxy = max_y;
    if ((uint64_t)p.padding > minx) minx = 0u; else minx -= p.padding;
    if ((uint64_t)p.padding > miny) miny = 0u; else miny -= p.padding;
    if ((uint64_t)p.padding >= (uint64_t)(src->width - 1u) - maxx)
        maxx = src->width - 1u;
    else
        maxx += p.padding;
    if ((uint64_t)p.padding >= (uint64_t)(src->height - 1u) - maxy)
        maxy = src->height - 1u;
    else
        maxy += p.padding;
    out_w = maxx - minx + 1u;
    out_h = maxy - miny + 1u;
    if (out_w < p.min_width || out_h < p.min_height ||
        (double)out_w < (double)src->width * p.min_width_fraction ||
        (double)out_h < (double)src->height * p.min_height_fraction) {
        *result = zero;
        qwv_scratch_release(&opts, owned);
        qwv_succeed(diag, QWV_OP_DETECT_CONTENT_REGION, QWV_LOSS_THRESHOLD);
        return QWV_OK;
    }
    ink_count = 0;
    for (y = (uint32_t)miny; y <= (uint32_t)maxy; ++y) {
        for (x = (uint32_t)minx; x <= (uint32_t)maxx; ++x) {
            uint8_t m = mask_data[(size_t)y * src->width + x];
            if (ink_dark ? (m == 0u) : (m != 0u)) ++ink_count;
        }
    }
    memset(result, 0, sizeof(*result));
    result->x = (uint32_t)minx;
    result->y = (uint32_t)miny;
    result->width = (uint32_t)out_w;
    result->height = (uint32_t)out_h;
    result->ink_pixels = ink_count;
    result->confidence = 1.0;
    result->state = p.min_confidence <= result->confidence
                        ? QWV_DETECTION_FOUND
                        : QWV_DETECTION_LOW_CONFIDENCE;
    qwv_scratch_release(&opts, owned);
    qwv_succeed(diag, QWV_OP_DETECT_CONTENT_REGION, QWV_LOSS_THRESHOLD);
    return QWV_OK;
}

/* ----------------------------------------------------------- sharpness --- */
QwvStatus qwv_assess_sharpness(const QwiView *src,
                               const QwvSharpnessParams *params,
                               QwvSharpnessResult *result,
                               const QwiOptions *options,
                               QwvDiagnostic *diag) {
    QwvSharpnessParams p;
    QwvOpts opts;
    QwvStatus st;
    size_t need = 0, count, i;
    void *ws, *owned = NULL;
    float *f32src, *gx, *gy;
    uint32_t hist[256];
    double sum = 0.0, best;
    uint32_t x, y;
    if (!qwv_diag_prepare(diag, QWV_OP_ASSESS_SHARPNESS)) return QWV_ERR_INVALID_ARGUMENT;
    st = qwv_resolve_opts(options, &opts, diag, QWV_OP_ASSESS_SHARPNESS);
    if (st != QWV_OK) return st;
    st = qwv_validate_src(src, diag, QWV_OP_ASSESS_SHARPNESS);
    if (st != QWV_OK) return st;
    if (result == NULL) return qwv_fail(diag, QWV_OP_ASSESS_SHARPNESS, QWV_ERR_INVALID_ARGUMENT, QWV_DIAG_PARAM, 0, 0, 0, 0, 0, "sharpness result is required");
    if (params != NULL) p = *params; else qwv_sharpness_params_init(&p);
    if (!isfinite(p.min_mean_gradient) || p.min_mean_gradient < 0.0) {
        return qwv_fail(diag, QWV_OP_ASSESS_SHARPNESS, QWV_ERR_INVALID_ARGUMENT, QWV_DIAG_PARAM, 0, 0, 0, 0, 0, "sharpness threshold is invalid");
    }
    st = qwv_query_need(QWV_OP_ASSESS_SHARPNESS, src->width, src->height, 0u, &p, &need, diag);
    if (st != QWV_OK) return st;
    st = qwv_budget(&opts, src, need, diag, QWV_OP_ASSESS_SHARPNESS);
    if (st != QWV_OK) return st;
    st = qwv_preflight_cancel(&opts, diag, QWV_OP_ASSESS_SHARPNESS);
    if (st != QWV_OK) return st;
    ws = qwv_scratch_acquire(&opts, need, &owned, diag, QWV_OP_ASSESS_SHARPNESS);
    if (ws == NULL) return diag != NULL ? diag->status : QWV_ERR_OUT_OF_MEMORY;
    count = (size_t)src->width * src->height;
    f32src = (float *)ws;
    gx = f32src + count;
    gy = gx + count;
    st = qwv_gradient_impl(src, 0, gx, gy, f32src, &opts, diag, QWV_OP_ASSESS_SHARPNESS);
    if (st != QWV_OK) { qwv_scratch_release(&opts, owned); return st; }
    memset(hist, 0, sizeof(hist));
    for (i = 0; i < count; ++i) {
        double m = hypot((double)gx[i], (double)gy[i]);
        uint32_t bin = (uint32_t)floor(fmin(1.0, m / 0.7071067811865476) * 255.0);
        if (bin > 255u) bin = 255u;
        hist[bin]++;
        sum += m;
    }
    /* 95th percentile histogram approximation. */
    {
        uint64_t cumulative = 0;
        uint64_t target = (uint64_t)ceil(0.95 * (double)count);
        uint32_t b;
        best = 0.0;
        for (b = 0; b < 256u; ++b) {
            cumulative += hist[b];
            if (cumulative >= target) { best = ((double)b + 0.5) * 0.7071067811865476 / 255.0; break; }
        }
    }
    memset(result, 0, sizeof(*result));
    result->mean_gradient = sum / (double)count;
    result->p95_gradient = best;
    result->confidence = p.min_mean_gradient > 0.0
                             ? fmin(1.0, result->mean_gradient / (2.0 * p.min_mean_gradient))
                             : 1.0;
    result->state = result->mean_gradient >= p.min_mean_gradient ? QWV_DETECTION_FOUND : QWV_DETECTION_LOW_CONFIDENCE;
    qwv_scratch_release(&opts, owned);
    qwv_succeed(diag, QWV_OP_ASSESS_SHARPNESS, QWV_LOSS_QUANTIZATION);
    (void)x; (void)y;
    return QWV_OK;
}

/* --------------------------------------------------------- illumination -- */
QwvStatus qwv_assess_illumination(const QwiView *src,
                                  const QwvIlluminationParams *params,
                                  QwvIlluminationResult *result,
                                  const QwiOptions *options,
                                  QwvDiagnostic *diag) {
    QwvIlluminationParams p;
    QwvOpts opts;
    QwvStatus st;
    uint32_t x0, y0, tiles = 0, shadow = 0;
    double minv = 256.0, maxv = -1.0, sumv = 0.0;
    uint64_t bins[256];
    if (!qwv_diag_prepare(diag, QWV_OP_ASSESS_ILLUMINATION)) return QWV_ERR_INVALID_ARGUMENT;
    st = qwv_resolve_opts(options, &opts, diag, QWV_OP_ASSESS_ILLUMINATION);
    if (st != QWV_OK) return st;
    st = qwv_validate_src(src, diag, QWV_OP_ASSESS_ILLUMINATION);
    if (st != QWV_OK) return st;
    if (result == NULL) return qwv_fail(diag, QWV_OP_ASSESS_ILLUMINATION, QWV_ERR_INVALID_ARGUMENT, QWV_DIAG_PARAM, 0, 0, 0, 0, 0, "illumination result is required");
    if (params != NULL) p = *params; else qwv_illumination_params_init(&p);
    if (p.tile_size < 8u || p.tile_size > 512u ||
        !(p.shadow_ratio_threshold >= 0.0 && p.shadow_ratio_threshold <= 1.0)) {
        return qwv_fail(diag, QWV_OP_ASSESS_ILLUMINATION, QWV_ERR_INVALID_ARGUMENT, QWV_DIAG_PARAM, 0, 0, 0, 0, 0, "illumination parameters are invalid");
    }
    st = qwv_budget(&opts, src, 0u, diag, QWV_OP_ASSESS_ILLUMINATION);
    if (st != QWV_OK) return st;
    st = qwv_preflight_cancel(&opts, diag, QWV_OP_ASSESS_ILLUMINATION);
    if (st != QWV_OK) return st;
    for (y0 = 0; y0 < src->height; y0 += p.tile_size) {
        uint32_t th = p.tile_size;
        if (y0 + th > src->height) th = src->height - y0;
        for (x0 = 0; x0 < src->width; x0 += p.tile_size) {
            uint32_t tw = p.tile_size;
            QwiView tile;
            uint64_t tp;
            double bg;
            if (x0 + tw > src->width) tw = src->width - x0;
            if (qwv_cancelled(&opts)) return qwv_fail(diag, QWV_OP_ASSESS_ILLUMINATION, QWV_ERR_CANCELLED, QWV_DIAG_CANCELLED, 0, tiles, 0, 0, 0, "cancellation requested during illumination assessment");
            if (qwimg_view_subview(src, x0, y0, tw, th, &tile) != QWI_OK) {
                return qwv_fail(diag, QWV_OP_ASSESS_ILLUMINATION, QWV_ERR_INTERNAL, QWV_DIAG_INTERNAL, 0, 0, 0, 0, 0, "tile subview failed");
            }
            st = qwv_get_hist(&tile, &opts, bins, diag, QWV_OP_ASSESS_ILLUMINATION);
            if (st != QWV_OK) return st;
            tp = (uint64_t)tw * th;
            bg = (double)qwv_percentile_from_hist(bins, tp, 0.90);
            if (bg < minv) minv = bg;
            if (bg > maxv) maxv = bg;
            sumv += bg;
            tiles++;
        }
    }
    if (tiles == 0u) {
        return qwv_fail(diag, QWV_OP_ASSESS_ILLUMINATION, QWV_ERR_INTERNAL, QWV_DIAG_INTERNAL, 0, 0, 0, 0, 0, "no illumination tiles");
    }
    memset(result, 0, sizeof(*result));
    result->background_min = minv;
    result->background_max = maxv;
    result->background_mean = sumv / (double)tiles;
    result->uniformity = maxv > 0.0 ? 1.0 - (maxv - minv) / maxv : 1.0;
    if (result->uniformity < 0.0) result->uniformity = 0.0;
    result->tile_count = tiles;
    for (y0 = 0; y0 < src->height; y0 += p.tile_size) {
        uint32_t th = p.tile_size;
        if (y0 + th > src->height) th = src->height - y0;
        for (x0 = 0; x0 < src->width; x0 += p.tile_size) {
            uint32_t tw = p.tile_size;
            QwiView tile;
            uint64_t tp;
            double bg;
            if (x0 + tw > src->width) tw = src->width - x0;
            if (qwimg_view_subview(src, x0, y0, tw, th, &tile) != QWI_OK) continue;
            st = qwv_get_hist(&tile, &opts, bins, diag, QWV_OP_ASSESS_ILLUMINATION);
            if (st != QWV_OK) return st;
            tp = (uint64_t)tw * th;
            bg = (double)qwv_percentile_from_hist(bins, tp, 0.90);
            if (bg < p.shadow_ratio_threshold * maxv) shadow++;
        }
    }
    result->shadow_fraction = (double)shadow / (double)tiles;
    result->state = QWV_DETECTION_FOUND;
    qwv_succeed(diag, QWV_OP_ASSESS_ILLUMINATION, 0u);
    return QWV_OK;
}

/* ------------------------------------------------------------- dewarp ---- */
static double qwv_profile_corr(const uint16_t *a, const uint16_t *b,
                               uint32_t len, int shift) {
    uint32_t start_a = shift < 0 ? (uint32_t)(-shift) : 0u;
    uint32_t start_b = shift > 0 ? (uint32_t)shift : 0u;
    uint32_t count = len - (uint32_t)(shift < 0 ? -shift : shift);
    double sa = 0, sb = 0, saa = 0, sbb = 0, sab = 0;
    uint32_t i;
    if (count < len / 2u) return -1.0;
    for (i = 0; i < count; ++i) {
        double va = a[start_a + i], vb = b[start_b + i];
        sa += va; sb += vb; saa += va * va; sbb += vb * vb; sab += va * vb;
    }
    {
        double n = (double)count;
        double cov = sab - sa * sb / n;
        double vaa = saa - sa * sa / n;
        double vbb = sbb - sb * sb / n;
        if (vaa <= 1e-9 || vbb <= 1e-9) return -1.0;
        return cov / sqrt(vaa * vbb);
    }
}

static int qwv_cmp_int(const void *a, const void *b) {
    double x = *(const double *)a, y = *(const double *)b;
    return (x > y) - (x < y);
}

QwvStatus qwv_estimate_dewarp(
    const QwiView *src, const QwvDewarpParams *params,
    double *column_shift, uint32_t column_capacity, QwvDewarpResult *result,
    const QwiOptions *options, QwvDiagnostic *diag) {
    QwvDewarpParams p;
    QwvOpts opts;
    QwvStatus st;
    size_t need = 0;
    void *ws, *owned = NULL;
    uint64_t bins[256];
    uint64_t total_px, p5, p95, max_mass = 0, valid_count = 0;
    double contrast, threshold_d, total_quality = 0.0;
    uint32_t bands, band, profile_step, profile_height, max_shift;
    uint32_t reference_band = 0;
    uint8_t *mask_data;
    QwiView maskv;
    uint16_t *profiles;
    uint64_t *masses;
    double *shifts, *smooth, *ordered;
    uint8_t *valid;
    size_t off;
    uint32_t x, y;
    double min_shift = 0, max_shift_found = 0;
    int found_shift = 0;
    if (!qwv_diag_prepare(diag, QWV_OP_ESTIMATE_DEWARP)) return QWV_ERR_INVALID_ARGUMENT;
    st = qwv_resolve_opts(options, &opts, diag, QWV_OP_ESTIMATE_DEWARP);
    if (st != QWV_OK) return st;
    st = qwv_validate_src(src, diag, QWV_OP_ESTIMATE_DEWARP);
    if (st != QWV_OK) return st;
    if (result == NULL || column_shift == NULL || column_capacity < src->width) {
        return qwv_fail(diag, QWV_OP_ESTIMATE_DEWARP, QWV_ERR_INVALID_ARGUMENT, QWV_DIAG_PARAM, 0, column_capacity, src->width, 0, 0, "dewarp result and a width-sized column_shift buffer are required");
    }
    if (params != NULL) p = *params; else qwv_dewarp_params_init(&p);
    if (p.band_width < 8u || p.band_width > 256u || p.max_profile_height < 64u ||
        p.max_profile_height > 8192u || !isfinite(p.min_correlation) ||
        !isfinite(p.min_mean_quality) || !(p.min_valid_fraction > 0.0 && p.min_valid_fraction <= 1.0)) {
        return qwv_fail(diag, QWV_OP_ESTIMATE_DEWARP, QWV_ERR_INVALID_ARGUMENT, QWV_DIAG_PARAM, 0, 0, 0, 0, 0, "dewarp parameters are invalid");
    }
    st = qwv_query_need(QWV_OP_ESTIMATE_DEWARP, src->width, src->height, 0u, &p, &need, diag);
    if (st != QWV_OK) return st;
    st = qwv_budget(&opts, src, need, diag, QWV_OP_ESTIMATE_DEWARP);
    if (st != QWV_OK) return st;
    st = qwv_preflight_cancel(&opts, diag, QWV_OP_ESTIMATE_DEWARP);
    if (st != QWV_OK) return st;
    ws = qwv_scratch_acquire(&opts, need, &owned, diag, QWV_OP_ESTIMATE_DEWARP);
    if (ws == NULL) return diag != NULL ? diag->status : QWV_ERR_OUT_OF_MEMORY;
    memset(result, 0, sizeof(*result));
    bands = (src->width - 1u) / p.band_width + 1u;
    profile_step = src->height > p.max_profile_height
                       ? (src->height + p.max_profile_height - 1u) / p.max_profile_height : 1u;
    profile_height = (src->height - 1u) / profile_step + 1u;
    max_shift = profile_height / 10u;
    if (max_shift > 48u) max_shift = 48u;
    memset(column_shift, 0, (size_t)src->width * sizeof(double));
    if (bands < 5u || max_shift < 2u) {
        result->band_count = bands; result->band_width = p.band_width; result->profile_height = profile_height;
        result->state = QWV_DETECTION_NONE;
        qwv_scratch_release(&opts, owned);
        qwv_succeed(diag, QWV_OP_ESTIMATE_DEWARP, QWV_LOSS_THRESHOLD);
        return QWV_OK;
    }
    total_px = (uint64_t)src->width * src->height;
    st = qwv_get_hist(src, &opts, bins, diag, QWV_OP_ESTIMATE_DEWARP);
    if (st != QWV_OK) { qwv_scratch_release(&opts, owned); return st; }
    p5 = qwv_percentile_from_hist(bins, total_px, 0.05);
    p95 = qwv_percentile_from_hist(bins, total_px, 0.95);
    contrast = (double)p95 - (double)p5;
    if (contrast < 16.0) {
        result->band_count = bands; result->band_width = p.band_width; result->profile_height = profile_height;
        result->state = QWV_DETECTION_NONE;
        qwv_scratch_release(&opts, owned);
        qwv_succeed(diag, QWV_OP_ESTIMATE_DEWARP, QWV_LOSS_THRESHOLD);
        return QWV_OK;
    }
    mask_data = (uint8_t *)ws;
    off = qwv_align8_doc((size_t)src->width * src->height);
    profiles = (uint16_t *)((uint8_t *)ws + off);
    off = qwv_align8_doc(off + (size_t)bands * profile_height * sizeof(uint16_t));
    masses = (uint64_t *)((uint8_t *)ws + off);
    off = qwv_align8_doc(off + (size_t)bands * sizeof(uint64_t));
    shifts = (double *)((uint8_t *)ws + off);
    off = qwv_align8_doc(off + (size_t)bands * sizeof(double));
    smooth = (double *)((uint8_t *)ws + off);
    off = qwv_align8_doc(off + (size_t)bands * sizeof(double));
    ordered = (double *)((uint8_t *)ws + off);
    off = qwv_align8_doc(off + (size_t)bands * sizeof(double));
    valid = (uint8_t *)((uint8_t *)ws + off);
    if (off + bands > need) {
        qwv_scratch_release(&opts, owned);
        return qwv_fail(diag, QWV_OP_ESTIMATE_DEWARP, QWV_ERR_INTERNAL, QWV_DIAG_INTERNAL, 0, 0, 0, need, 0, "dewarp workspace layout failed");
    }
    threshold_d = ((double)p5 + (double)p95) * 0.5;
    if (threshold_d > 254.0) threshold_d = 254.0;
    st = qwv_make_fixed_mask(src, (uint8_t)floor(threshold_d + 0.5), mask_data, &maskv, &opts, diag, QWV_OP_ESTIMATE_DEWARP);
    if (st != QWV_OK) { qwv_scratch_release(&opts, owned); return st; }
    memset(masses, 0, (size_t)bands * sizeof(uint64_t));
    memset(valid, 0, bands);
    memset(shifts, 0, (size_t)bands * sizeof(double));
    for (band = 0; band < bands; ++band) {
        uint32_t x0 = band * p.band_width, x1 = x0 + p.band_width;
        uint32_t py;
        if (x1 > src->width) x1 = src->width;
        if (qwv_cancelled(&opts)) { qwv_scratch_release(&opts, owned); return qwv_fail(diag, QWV_OP_ESTIMATE_DEWARP, QWV_ERR_CANCELLED, QWV_DIAG_CANCELLED, 0, band, 0, 0, 0, "cancellation requested during dewarp profiles"); }
        for (py = 0; py < profile_height; ++py) {
            uint32_t pyy = py * profile_step;
            uint16_t ink = 0;
            if (pyy >= src->height) pyy = src->height - 1u;
            for (x = x0; x < x1; ++x) if (mask_data[(size_t)pyy * src->width + x] == 0u) ink++;
            profiles[(size_t)band * profile_height + py] = ink;
            masses[band] += ink;
        }
        if (masses[band] > max_mass) { max_mass = masses[band]; reference_band = band; }
    }
    if (max_mass == 0u) {
        result->band_count = bands; result->band_width = p.band_width; result->profile_height = profile_height;
        result->state = QWV_DETECTION_NONE;
        qwv_scratch_release(&opts, owned);
        qwv_succeed(diag, QWV_OP_ESTIMATE_DEWARP, QWV_LOSS_THRESHOLD);
        return QWV_OK;
    }
    {
        const uint16_t *reference = profiles + (size_t)reference_band * profile_height;
        for (band = 0; band < bands; ++band) {
            const uint16_t *candidate = profiles + (size_t)band * profile_height;
            double zero, best = -1.0;
            int best_s = 0, sh;
            if (masses[band] < max_mass / 10u) continue;
            zero = qwv_profile_corr(reference, candidate, profile_height, 0);
            for (sh = -(int)max_shift; sh <= (int)max_shift; ++sh) {
                double sc = qwv_profile_corr(reference, candidate, profile_height, sh);
                if (sc > best) { best = sc; best_s = sh; }
            }
            if (best < p.min_correlation || (best_s != 0 && best < zero + 0.015)) continue;
            shifts[band] = (double)(best_s * (int)profile_step);
            valid[band] = 1;
            total_quality += best;
            valid_count++;
        }
    }
    result->band_count = bands; result->band_width = p.band_width; result->profile_height = profile_height;
    if (valid_count < (uint64_t)ceil(p.min_valid_fraction * (double)bands) ||
        valid_count == 0u || total_quality / (double)valid_count < p.min_mean_quality) {
        result->state = valid_count > 0u ? QWV_DETECTION_LOW_CONFIDENCE : QWV_DETECTION_NONE;
        result->mean_quality = valid_count ? total_quality / (double)valid_count : 0.0;
        qwv_scratch_release(&opts, owned);
        qwv_succeed(diag, QWV_OP_ESTIMATE_DEWARP, QWV_LOSS_THRESHOLD);
        return QWV_OK;
    }
    /* Median smooth (window +/-2, or +/-1 for fewer than 9 bands) then
     * remove the linear component. */
    {
    uint32_t half = bands >= 9u ? 2u : 1u;
    for (band = 0; band < bands; ++band) {
        uint32_t lo = band > half ? band - half : 0u, hi = band + half < bands ? band + half : bands - 1u;
        uint32_t n = 0, j;
        for (j = lo; j <= hi; ++j) if (valid[j]) ordered[n++] = shifts[j];
        if (n) { qsort(ordered, n, sizeof(double), qwv_cmp_int); smooth[band] = ordered[n / 2u]; }
        else smooth[band] = 0.0;
    }
    }
    {
        double sx = 0, sy = 0, sxx = 0, sxy = 0, slope, offset;
        uint32_t used = 0;
        for (band = 0; band < bands; ++band) {
            if (!valid[band]) continue;
            sx += band; sy += smooth[band]; sxx += (double)band * band; sxy += (double)band * smooth[band]; used++;
        }
        if (used < 3u) { qwv_scratch_release(&opts, owned); return qwv_fail(diag, QWV_OP_ESTIMATE_DEWARP, QWV_ERR_INTERNAL, QWV_DIAG_INTERNAL, 0, 0, 0, 0, 0, "dewarp linear fit failed"); }
        {
            double den = (double)used * sxx - sx * sx;
            slope = fabs(den) > 1e-9 ? ((double)used * sxy - sx * sy) / den : 0.0;
            offset = (sy - slope * sx) / (double)used;
        }
        for (band = 0; band < bands; ++band) {
            shifts[band] = smooth[band] - (slope * band + offset);
            if (valid[band]) {
                if (!found_shift) { min_shift = max_shift_found = shifts[band]; found_shift = 1; }
                else { if (shifts[band] < min_shift) min_shift = shifts[band]; if (shifts[band] > max_shift_found) max_shift_found = shifts[band]; }
            }
        }
    }
    result->mean_quality = total_quality / (double)valid_count;
    result->min_shift = min_shift;
    result->max_shift = max_shift_found;
    if (!found_shift || max_shift_found - min_shift < (double)(2u * profile_step)) {
        result->state = QWV_DETECTION_LOW_CONFIDENCE;
        qwv_scratch_release(&opts, owned);
        qwv_succeed(diag, QWV_OP_ESTIMATE_DEWARP, QWV_LOSS_THRESHOLD);
        return QWV_OK;
    }
    for (x = 0; x < src->width; ++x) {
        double pos = ((double)x + 0.5) / (double)p.band_width - 0.5;
        int left = (int)floor(pos), right;
        double frac = pos - (double)left;
        if (left < 0) { left = 0; frac = 0.0; }
        if (left >= (int)bands - 1) { left = (int)bands - 1; frac = 0.0; }
        right = left + 1; if (right >= (int)bands) right = (int)bands - 1;
        column_shift[x] = shifts[left] * (1.0 - frac) + shifts[right] * frac;
    }
    result->state = QWV_DETECTION_FOUND;
    qwv_scratch_release(&opts, owned);
    qwv_succeed(diag, QWV_OP_ESTIMATE_DEWARP, QWV_LOSS_THRESHOLD);
    (void)y;
    return QWV_OK;
}
