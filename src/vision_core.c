/* quirewise-vision core: version, diagnostics, options, scratch, budgets,
 * workspace ceilings, public ImgProc glue and parameter defaults. */

#include "vision_internal.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

static void *qwv_default_alloc(void *user, size_t bytes) {
    (void)user;
    return malloc(bytes);
}

static void qwv_default_free(void *user, void *ptr) {
    (void)user;
    free(ptr);
}

unsigned int qwv_version_number(void) {
    return (unsigned int)(QUIREWISE_VISION_VERSION_MAJOR * 10000u +
                          QUIREWISE_VISION_VERSION_MINOR * 100u +
                          QUIREWISE_VISION_VERSION_PATCH);
}

const char *qwvis_version_string(void) {
    return QUIREWISE_VISION_VERSION_STRING;
}

uint32_t qwvis_abi_version(void) {
    return QUIREWISE_VISION_ABI_VERSION;
}

const char *qwv_diagnostic_code_name(QwvDiagnosticCode code) {
    switch (code) {
    case QWV_DIAG_NONE: return "NONE";
    case QWV_DIAG_INVALID_ARGUMENT: return "INVALID_ARGUMENT";
    case QWV_DIAG_VIEW: return "VIEW";
    case QWV_DIAG_PARAM: return "PARAM";
    case QWV_DIAG_UNSUPPORTED: return "UNSUPPORTED";
    case QWV_DIAG_BUDGET: return "BUDGET";
    case QWV_DIAG_WORKSPACE: return "WORKSPACE";
    case QWV_DIAG_ALLOC: return "ALLOC";
    case QWV_DIAG_CANCELLED: return "CANCELLED";
    case QWV_DIAG_NONFINITE: return "NONFINITE";
    case QWV_DIAG_CAPACITY: return "CAPACITY";
    case QWV_DIAG_ALIAS: return "ALIAS";
    case QWV_DIAG_OVERFLOW: return "OVERFLOW";
    case QWV_DIAG_INTERNAL: return "INTERNAL";
    default: return "UNKNOWN";
    }
}

const char *qwv_operation_name(QwvOperation op) {
    switch (op) {
    case QWV_OP_NONE: return "NONE";
    case QWV_OP_SOBEL: return "SOBEL";
    case QWV_OP_SCHARR: return "SCHARR";
    case QWV_OP_CANNY: return "CANNY";
    case QWV_OP_CONNECTED_COMPONENTS: return "CONNECTED_COMPONENTS";
    case QWV_OP_FIND_CONTOURS: return "FIND_CONTOURS";
    case QWV_OP_APPROXIMATE_POLYGON: return "APPROXIMATE_POLYGON";
    case QWV_OP_CONVEX_HULL: return "CONVEX_HULL";
    case QWV_OP_BOUNDING_RECT: return "BOUNDING_RECT";
    case QWV_OP_DETECT_LINES: return "DETECT_LINES";
    case QWV_OP_FIND_QUAD: return "FIND_QUAD";
    case QWV_OP_DOCUMENT_QUAD: return "DOCUMENT_QUAD";
    case QWV_OP_ESTIMATE_SKEW: return "ESTIMATE_SKEW";
    case QWV_OP_DETECT_SPLIT: return "DETECT_SPLIT";
    case QWV_OP_DETECT_BLANK: return "DETECT_BLANK";
    case QWV_OP_DETECT_BLACK_BORDER: return "DETECT_BLACK_BORDER";
    case QWV_OP_ASSESS_SHARPNESS: return "ASSESS_SHARPNESS";
    case QWV_OP_ASSESS_ILLUMINATION: return "ASSESS_ILLUMINATION";
    case QWV_OP_ESTIMATE_DEWARP: return "ESTIMATE_DEWARP";
    case QWV_OP_HOMOGRAPHY_SOLVE: return "HOMOGRAPHY_SOLVE";
    case QWV_OP_DETECT_CONTENT_REGION: return "DETECT_CONTENT_REGION";
    default: return "UNKNOWN";
    }
}

const char *qwv_detection_state_name(QwvDetectionState state) {
    switch (state) {
    case QWV_DETECTION_NONE: return "NONE";
    case QWV_DETECTION_LOW_CONFIDENCE: return "LOW_CONFIDENCE";
    case QWV_DETECTION_FOUND: return "FOUND";
    default: return "UNKNOWN";
    }
}

void qwv_diagnostic_init(QwvDiagnostic *diag) {
    if (diag == NULL) return;
    memset(diag, 0, sizeof(*diag));
    diag->struct_size = sizeof(*diag);
    diag->status = QWV_OK;
    diag->code = QWV_DIAG_NONE;
    diag->operation = QWV_OP_NONE;
    diag->detail = "";
}

int qwv_diag_prepare(QwvDiagnostic *diag, QwvOperation op) {
    if (diag == NULL) return 1;
    if (diag->struct_size != 0 && diag->struct_size != sizeof(*diag)) return 0;
    memset(diag, 0, sizeof(*diag));
    diag->struct_size = sizeof(*diag);
    diag->status = QWV_OK;
    diag->code = QWV_DIAG_NONE;
    diag->operation = op;
    diag->detail = "";
    return 1;
}

QwvStatus qwv_fail(QwvDiagnostic *diag, QwvOperation op, QwvStatus status,
                   QwvDiagnosticCode code, uint64_t offset, uint64_t value,
                   uint64_t limit, uint64_t required, uint32_t loss,
                   const char *detail) {
    if (diag != NULL) {
        diag->status = status;
        diag->code = code;
        diag->operation = op;
        diag->offset = offset;
        diag->value = value;
        diag->limit = limit;
        diag->required_bytes = required;
        diag->loss_flags = loss;
        diag->detail = detail != NULL ? detail : "";
    }
    return status;
}

void qwv_succeed(QwvDiagnostic *diag, QwvOperation op, uint32_t loss) {
    if (diag != NULL) {
        diag->status = QWV_OK;
        diag->code = QWV_DIAG_NONE;
        diag->operation = op;
        diag->offset = 0;
        diag->value = 0;
        diag->limit = 0;
        diag->required_bytes = 0;
        diag->loss_flags = loss;
        diag->detail = "";
    }
}

QwvStatus qwv_resolve_opts(const QwiOptions *in, QwvOpts *out,
                           QwvDiagnostic *diag, QwvOperation op) {
    QwvOpts r;
    size_t max_pixels;
    size_t max_bytes;
    memset(&r, 0, sizeof(r));
    if (in != NULL) {
        if (in->struct_size != 0 && in->struct_size != sizeof(*in)) {
            return qwv_fail(diag, op, QWV_ERR_INVALID_ARGUMENT,
                            QWV_DIAG_INVALID_ARGUMENT, 0, 0, sizeof(*in), 0, 0,
                            "QwiOptions.struct_size is not 0 or sizeof");
        }
        if (in->allocator.struct_size != 0 &&
            in->allocator.struct_size != sizeof(QwiAllocator)) {
            return qwv_fail(diag, op, QWV_ERR_INVALID_ARGUMENT,
                            QWV_DIAG_INVALID_ARGUMENT, 0, 0,
                            sizeof(QwiAllocator), 0, 0,
                            "QwiAllocator.struct_size is not 0 or sizeof");
        }
        if ((in->allocator.alloc == NULL) != (in->allocator.free_fn == NULL)) {
            return qwv_fail(diag, op, QWV_ERR_INVALID_ARGUMENT,
                            QWV_DIAG_PARAM, 0, 0, 0, 0, 0,
                            "allocator needs both alloc and free_fn");
        }
        if ((in->workspace == NULL) != (in->workspace_bytes == 0u)) {
            return qwv_fail(diag, op, QWV_ERR_INVALID_ARGUMENT,
                            QWV_DIAG_PARAM, 0, 0, 0, 0, 0,
                            "workspace and workspace_bytes must be both set or both zero");
        }
        if (in->workspace != NULL &&
            (((uintptr_t)in->workspace) % (uintptr_t)8u) != 0u) {
            return qwv_fail(diag, op, QWV_ERR_INVALID_ARGUMENT,
                            QWV_DIAG_PARAM, 0, 0, 8, 0, 0,
                            "caller workspace must be 8-byte aligned");
        }
        max_pixels = in->max_pixels != 0u ? in->max_pixels
                                          : QWI_DEFAULT_MAX_PIXELS;
        max_bytes = in->max_bytes;
        r.max_workspace = in->max_workspace_bytes != 0u
                              ? in->max_workspace_bytes
                              : QWI_DEFAULT_MAX_WORKSPACE;
        r.workspace = in->workspace;
        r.workspace_bytes = in->workspace_bytes;
        if (in->allocator.alloc != NULL) {
            r.alloc = in->allocator.alloc;
            r.free_fn = in->allocator.free_fn;
            r.user = in->allocator.user;
        }
        r.cancel = in->cancel;
        r.cancel_ctx = in->cancel_context;
    } else {
        max_pixels = QWI_DEFAULT_MAX_PIXELS;
        max_bytes = 0u;
        r.max_workspace = QWI_DEFAULT_MAX_WORKSPACE;
    }
    if (max_bytes == 0u) {
        max_bytes = max_pixels > SIZE_MAX / 8u ? SIZE_MAX : max_pixels * 8u;
    }
    if (r.alloc == NULL) {
        r.alloc = qwv_default_alloc;
        r.free_fn = qwv_default_free;
        r.user = NULL;
    }
    r.max_pixels = max_pixels;
    r.max_bytes = max_bytes;
    *out = r;
    return QWV_OK;
}

QwvStatus qwv_validate_src(const QwiView *src, QwvDiagnostic *diag,
                           QwvOperation op) {
    if (src == NULL || !qwimg_view_is_valid(src)) {
        return qwv_fail(diag, op, QWV_ERR_INVALID_ARGUMENT, QWV_DIAG_VIEW, 0, 0,
                        0, 0, 0, "source is not a valid QwiView");
    }
    if (src->type != QWI_TYPE_U8 || src->channels != 1u ||
        src->alpha != QWI_ALPHA_NONE) {
        return qwv_fail(diag, op, QWV_ERR_UNSUPPORTED, QWV_DIAG_UNSUPPORTED, 0,
                        (uint64_t)src->type, QWI_TYPE_U8, 0, 0,
                        "Vision requires a U8 gray view (channels=1, alpha=NONE)");
    }
    return QWV_OK;
}

QwvStatus qwv_budget(const QwvOpts *opts, const QwiView *src, size_t required,
                     QwvDiagnostic *diag, QwvOperation op) {
    uint64_t pixels = 0;
    uint64_t total;
    if (src != NULL) {
        pixels = (uint64_t)src->width * (uint64_t)src->height;
        if (pixels > (uint64_t)opts->max_pixels) {
            return qwv_fail(diag, op, QWV_ERR_RESOURCE_LIMIT,
                            QWV_DIAG_BUDGET, 0, pixels,
                            (uint64_t)opts->max_pixels, 0, 0,
                            "source pixels exceed max_pixels");
        }
    }
    total = src != NULL ? (uint64_t)src->size : 0u;
    if ((uint64_t)required > UINT64_MAX - total) {
        return qwv_fail(diag, op, QWV_ERR_RESOURCE_LIMIT, QWV_DIAG_BUDGET, 0,
                        UINT64_MAX, (uint64_t)opts->max_bytes, 0, 0,
                        "byte accounting overflow");
    }
    total += (uint64_t)required;
    if (total > (uint64_t)opts->max_bytes) {
        return qwv_fail(diag, op, QWV_ERR_RESOURCE_LIMIT, QWV_DIAG_BUDGET, 0,
                        total, (uint64_t)opts->max_bytes, 0, 0,
                        "source+workspace bytes exceed max_bytes");
    }
    if ((uint64_t)required > (uint64_t)opts->max_workspace) {
        return qwv_fail(diag, op, QWV_ERR_RESOURCE_LIMIT, QWV_DIAG_BUDGET, 0,
                        (uint64_t)required, (uint64_t)opts->max_workspace, 0,
                        0, "workspace exceeds max_workspace_bytes");
    }
    return QWV_OK;
}

void *qwv_scratch_acquire(const QwvOpts *opts, size_t required, void **owned,
                          QwvDiagnostic *diag, QwvOperation op) {
    void *ptr;
    *owned = NULL;
    if (required == 0u) return NULL;
    if ((uint64_t)required > (uint64_t)opts->max_workspace) {
        qwv_fail(diag, op, QWV_ERR_RESOURCE_LIMIT, QWV_DIAG_BUDGET, 0,
                 (uint64_t)required, (uint64_t)opts->max_workspace, 0, 0,
                 "workspace exceeds max_workspace_bytes");
        return NULL;
    }
    if (opts->workspace != NULL) {
        if (opts->workspace_bytes < required) {
            qwv_fail(diag, op, QWV_ERR_WORKSPACE, QWV_DIAG_WORKSPACE, 0,
                     (uint64_t)opts->workspace_bytes, (uint64_t)required,
                     (uint64_t)required, 0,
                     "caller workspace is smaller than required");
            return NULL;
        }
        return opts->workspace;
    }
    ptr = opts->alloc(opts->user, required);
    if (ptr == NULL) {
        qwv_fail(diag, op, QWV_ERR_OUT_OF_MEMORY, QWV_DIAG_ALLOC, 0,
                 (uint64_t)required, 0, (uint64_t)required, 0,
                 "workspace allocation failed");
        return NULL;
    }
    *owned = ptr;
    return ptr;
}

void qwv_scratch_release(const QwvOpts *opts, void *owned) {
    if (owned != NULL) opts->free_fn(opts->user, owned);
}

int qwv_cancelled(const QwvOpts *opts) {
    return opts->cancel != NULL && opts->cancel(opts->cancel_ctx) != 0;
}

QwvStatus qwv_preflight_cancel(const QwvOpts *opts, QwvDiagnostic *diag,
                               QwvOperation op) {
    if (qwv_cancelled(opts)) {
        return qwv_fail(diag, op, QWV_ERR_CANCELLED, QWV_DIAG_CANCELLED, 0, 0, 0,
                        0, 0, "cancellation requested before processing");
    }
    return QWV_OK;
}

void qwv_zero_bytes(void *data, size_t bytes) {
    if (data != NULL && bytes != 0u) memset(data, 0, bytes);
}

int qwv_points_overlap(const void *a, size_t abytes, const void *b,
                       size_t bbytes) {
    uintptr_t a0;
    uintptr_t a1;
    uintptr_t b0;
    uintptr_t b1;
    if (a == NULL || b == NULL || abytes == 0u || bbytes == 0u) return 0;
    a0 = (uintptr_t)a;
    b0 = (uintptr_t)b;
    if (abytes > UINTPTR_MAX - a0 || bbytes > UINTPTR_MAX - b0) return 1;
    a1 = a0 + abytes;
    b1 = b0 + bbytes;
    return a0 < b1 && b0 < a1;
}

int qwv_finite(double x) {
    return isfinite(x);
}

QwvStatus qwv_imgproc_options(const QwvOpts *opts, void *reserved,
                              size_t reserved_bytes, QwiOptions *out) {
    memset(out, 0, sizeof(*out));
    out->struct_size = sizeof(*out);
    out->max_pixels = SIZE_MAX;
    out->max_bytes = SIZE_MAX;
    out->max_workspace_bytes = SIZE_MAX;
    if (reserved != NULL && reserved_bytes != 0u) {
        out->workspace = reserved;
        out->workspace_bytes = reserved_bytes;
    }
    out->allocator.struct_size = sizeof(QwiAllocator);
    out->allocator.alloc = opts->alloc;
    out->allocator.free_fn = opts->free_fn;
    out->allocator.user = opts->user;
    out->cancel = opts->cancel;
    out->cancel_context = opts->cancel_ctx;
    return QWV_OK;
}

QwvStatus qwv_histogram_u8(const QwiView *src, uint64_t bins[256],
                           const QwvOpts *opts, QwvDiagnostic *diag,
                           QwvOperation op) {
    QwiOptions io;
    QwiDiagnostic id;
    QwiStatus st;
    qwv_imgproc_options(opts, NULL, 0, &io);
    qwimg_diagnostic_init(&id);
    st = qwimg_enhance_histogram(src, bins, 256u, &io, &id);
    if (st != QWI_OK) {
        return qwv_fail(diag, op, st,
                        st == QWI_ERR_CANCELLED ? QWV_DIAG_CANCELLED :
                        st == QWI_ERR_OUT_OF_MEMORY ? QWV_DIAG_ALLOC :
                        st == QWI_ERR_RESOURCE_LIMIT ? QWV_DIAG_BUDGET :
                        QWV_DIAG_INTERNAL, 0, 0, 0, id.required_bytes, 0,
                        "ImgProc histogram failed");
    }
    return QWV_OK;
}

uint32_t qwv_percentile_from_hist(const uint64_t bins[256], uint64_t total,
                                  double percentile) {
    uint64_t target;
    uint64_t cumulative = 0;
    uint32_t v;
    if (total == 0u) return 0u;
    if (percentile <= 0.0) target = 1u;
    else target = (uint64_t)ceil(percentile * (double)total);
    if (target < 1u) target = 1u;
    if (target > total) target = total;
    for (v = 0; v < 256u; ++v) {
        cumulative += bins[v];
        if (cumulative >= target) return v;
    }
    return 255u;
}

QwvStatus qwv_threshold_fixed(const QwiView *src, uint8_t threshold,
                              QwiView *mask, const QwvOpts *opts,
                              void *nested_ws, size_t nested_bytes,
                              QwvDiagnostic *diag, QwvOperation op) {
    QwiThresholdParams tp;
    QwiOptions io;
    QwiDiagnostic id;
    QwiStatus st;
    memset(&tp, 0, sizeof(tp));
    tp.mode = QWI_THRESHOLD_FIXED;
    tp.threshold = (double)threshold;
    qwv_imgproc_options(opts, nested_ws, nested_bytes, &io);
    qwimg_diagnostic_init(&id);
    st = qwimg_threshold(src, mask, &tp, &io, &id);
    if (st != QWI_OK) {
        return qwv_fail(diag, op, st,
                        st == QWI_ERR_CANCELLED ? QWV_DIAG_CANCELLED :
                        QWV_DIAG_INTERNAL, 0, (uint64_t)threshold, 0,
                        id.required_bytes, 0, "ImgProc threshold failed");
    }
    return QWV_OK;
}

QwvStatus qwv_threshold_otsu(const QwiView *src, QwiView *mask,
                             const QwvOpts *opts, void *nested_ws,
                             size_t nested_bytes, QwvDiagnostic *diag,
                             QwvOperation op) {
    QwiThresholdParams tp;
    QwiOptions io;
    QwiDiagnostic id;
    QwiStatus st;
    memset(&tp, 0, sizeof(tp));
    tp.mode = QWI_THRESHOLD_OTSU;
    qwv_imgproc_options(opts, nested_ws, nested_bytes, &io);
    qwimg_diagnostic_init(&id);
    st = qwimg_threshold(src, mask, &tp, &io, &id);
    if (st != QWI_OK) {
        QwvDiagnosticCode code = QWV_DIAG_INTERNAL;
        if (st == QWI_ERR_CANCELLED) code = QWV_DIAG_CANCELLED;
        else if (st == QWI_ERR_RESOURCE_LIMIT) code = QWV_DIAG_BUDGET;
        else if (st == QWI_ERR_WORKSPACE) code = QWV_DIAG_WORKSPACE;
        return qwv_fail(diag, op, st, code, 0, 0, 0, id.required_bytes, 0,
                        "ImgProc Otsu threshold failed");
    }
    return QWV_OK;
}

QwvStatus qwv_scale_nearest(const QwiView *src, QwiView *dst,
                            const QwvOpts *opts, QwvDiagnostic *diag,
                            QwvOperation op) {
    QwiScaleParams sp;
    QwiOptions io;
    QwiDiagnostic id;
    QwiStatus st;
    sp.mode = QWI_SAMPLE_NEAREST;
    sp.edge = QWI_EDGE_CLAMP;
    qwv_imgproc_options(opts, NULL, 0, &io);
    qwimg_diagnostic_init(&id);
    st = qwimg_scale(src, dst, &sp, &io, &id);
    if (st != QWI_OK) {
        return qwv_fail(diag, op, st,
                        st == QWI_ERR_CANCELLED ? QWV_DIAG_CANCELLED :
                        st == QWI_ERR_RESOURCE_LIMIT ? QWV_DIAG_BUDGET :
                        QWV_DIAG_INTERNAL, 0, 0, 0, 0, 0,
                        "ImgProc nearest scaling failed");
    }
    return QWV_OK;
}

/* ---------------------------------------------------------------- params -- */
void qwv_canny_params_init(QwvCannyParams *p) {
    if (p == NULL) return;
    p->gaussian_radius = 1u;
    p->gaussian_sigma = 1.0;
    p->low_threshold = 0.03;
    p->high_threshold = 0.08;
}
void qwv_components_params_init(QwvComponentsParams *p) {
    if (p != NULL) p->connectivity = QWV_CONNECTIVITY_8;
}
void qwv_contour_params_init(QwvContourParams *p) {
    if (p != NULL) p->connectivity = QWV_CONNECTIVITY_8;
}
void qwv_polygon_params_init(QwvPolygonParams *p) {
    if (p != NULL) { p->closed = 1; p->epsilon = 1.0; }
}
void qwv_line_params_init(QwvLineParams *p) {
    if (p == NULL) return;
    p->theta_step_degrees = 1.0;
    p->rho_step = 1.0;
    p->min_votes = 20u;
    p->max_lines = 4u;
}
void qwv_quad_params_init(QwvQuadParams *p) {
    if (p == NULL) return;
    p->polarity = QWV_PAGE_POLARITY_AUTO;
    p->min_confidence = 0.35;
    p->min_area_fraction = 0.15;
    p->max_line_rms_fraction = 0.03;
    p->min_side_points = 8u;
}
void qwv_skew_params_init(QwvSkewParams *p) {
    if (p == NULL) return;
    p->polarity = QWV_INK_POLARITY_AUTO;
    p->max_dimension = 1200u;
    p->coarse_range_degrees = 5.0;
    p->coarse_step_degrees = 0.25;
    p->fine_range_degrees = 0.25;
    p->fine_step_degrees = 0.05;
    p->min_confidence = 0.35;
}
void qwv_split_params_init(QwvSplitParams *p) {
    if (p != NULL) {
        p->search_fraction = 0.125;
        p->min_contrast = 0.08;
        p->min_confidence = 0.2;
    }
}
void qwv_blank_params_init(QwvBlankParams *p) {
    if (p != NULL) {
        p->noise_contrast = 8.0;
        p->min_contrast = 20.0;
        p->max_ink_fraction = 0.02;
        p->min_confidence = 0.5;
    }
}
void qwv_border_params_init(QwvBorderParams *p) {
    if (p != NULL) {
        p->max_fraction = 0.10;
        p->dark_row_fraction = 0.90;
        p->min_contrast = 20.0;
    }
}
void qwv_sharpness_params_init(QwvSharpnessParams *p) {
    if (p != NULL) p->min_mean_gradient = 0.01;
}
void qwv_illumination_params_init(QwvIlluminationParams *p) {
    if (p != NULL) {
        p->tile_size = 64u;
        p->shadow_ratio_threshold = 0.20;
    }
}
void qwv_dewarp_params_init(QwvDewarpParams *p) {
    if (p != NULL) {
        p->band_width = 48u;
        p->max_profile_height = 1400u;
        p->min_correlation = 0.18;
        p->min_mean_quality = 0.30;
        p->min_valid_fraction = 0.60;
    }
}
void qwv_content_region_params_init(QwvContentRegionParams *p) {
    if (p != NULL) {
        p->polarity = QWV_INK_POLARITY_DARK;
        p->border_peel_fraction = 0.10;
        p->dark_line_fraction = 0.90;
        p->padding = 0u;
        p->min_width = 16u;
        p->min_height = 16u;
        p->min_width_fraction = 0.05;
        p->min_height_fraction = 0.05;
        p->min_confidence = 0.0;
    }
}

/* ------------------------------------------------------------- workspace -- */
static int qwv_ws_add(uint64_t *total, uint64_t add) {
    if (add > UINT64_MAX - *total) return 0;
    *total += add;
    return 1;
}

QwvStatus qwv_workspace_required(const QwvWorkspaceQuery *query,
                                 size_t *out_bytes, QwvDiagnostic *diag) {
    QwvOperation op;
    uint64_t total = 0;
    if (query == NULL || out_bytes == NULL) return QWV_ERR_INVALID_ARGUMENT;
    op = query->operation;
    if (!qwv_diag_prepare(diag, op)) return QWV_ERR_INVALID_ARGUMENT;
    switch (op) {
    case QWV_OP_SOBEL:
    case QWV_OP_SCHARR:
        if (query->width == 0u || query->height == 0u) return QWV_ERR_INVALID_ARGUMENT;
        total = (uint64_t)query->width * query->height * 4u + 64u;
        break;
    case QWV_OP_CANNY:
        if (query->width == 0u || query->height == 0u) return QWV_ERR_INVALID_ARGUMENT;
        total = (uint64_t)query->width * query->height * 24u + 64u;
        break;
    case QWV_OP_CONNECTED_COMPONENTS:
    case QWV_OP_FIND_CONTOURS:
        if (query->width == 0u || query->height == 0u) return QWV_ERR_INVALID_ARGUMENT;
        total = (uint64_t)query->width * query->height * 16u + 64u;
        break;
    case QWV_OP_APPROXIMATE_POLYGON:
        total = (uint64_t)query->point_count * 64u + 256u;
        break;
    case QWV_OP_CONVEX_HULL:
        total = (uint64_t)query->point_count * 48u + 128u;
        break;
    case QWV_OP_BOUNDING_RECT:
    case QWV_OP_DETECT_SPLIT:
    case QWV_OP_DETECT_BLANK:
    case QWV_OP_ASSESS_ILLUMINATION:
    case QWV_OP_HOMOGRAPHY_SOLVE:
        total = 0u;
        break;
    case QWV_OP_DETECT_LINES: {
        QwvLineParams p;
        double theta_count;
        double rho_count;
        uint64_t bins;
        if (query->width == 0u || query->height == 0u) return QWV_ERR_INVALID_ARGUMENT;
        if (query->params != NULL) p = *(const QwvLineParams *)query->params;
        else qwv_line_params_init(&p);
        if (!(p.theta_step_degrees >= 0.25) || p.theta_step_degrees > 10.0 ||
            !(p.rho_step > 0.0) || p.max_lines == 0u || p.max_lines > 64u) {
            return QWV_ERR_INVALID_ARGUMENT;
        }
        theta_count = ceil(180.0 / p.theta_step_degrees);
        rho_count = ceil(2.0 * hypot((double)query->width, (double)query->height) /
                         p.rho_step) + 2.0;
        if (theta_count <= 0.0 || rho_count <= 0.0) return QWV_ERR_INVALID_ARGUMENT;
        if (theta_count > 1.0e7 || rho_count > 1.0e7 ||
            theta_count * rho_count > 1.0e9) {
            return QWV_ERR_RESOURCE_LIMIT;
        }
        bins = (uint64_t)theta_count * (uint64_t)rho_count;
        if (!qwv_ws_add(&total, bins * 4u)) return QWV_ERR_OVERFLOW;
        if (!qwv_ws_add(&total, 4096u)) return QWV_ERR_OVERFLOW;
        break;
    }
    case QWV_OP_FIND_QUAD:
    case QWV_OP_DOCUMENT_QUAD: {
        uint64_t m;
        if (query->width == 0u || query->height == 0u) return QWV_ERR_INVALID_ARGUMENT;
        m = query->width > query->height ? query->width : query->height;
        if (!qwv_ws_add(&total, (uint64_t)16u * (2u * query->width + 2u * query->height))) return QWV_ERR_OVERFLOW;
        if (!qwv_ws_add(&total, 16u * m)) return QWV_ERR_OVERFLOW;
        if (!qwv_ws_add(&total, 4096u)) return QWV_ERR_OVERFLOW;
        if (op == QWV_OP_DOCUMENT_QUAD) {
            if (!qwv_ws_add(&total, (uint64_t)query->width * query->height)) return QWV_ERR_OVERFLOW;
            if (!qwv_ws_add(&total, 4096u)) return QWV_ERR_OVERFLOW;
        }
        break;
    }
    case QWV_OP_ESTIMATE_SKEW: {
        QwvSkewParams p;
        uint64_t step;
        uint64_t sw;
        uint64_t sh;
        uint64_t hist;
        double co;
        if (query->width == 0u || query->height == 0u) return QWV_ERR_INVALID_ARGUMENT;
        if (query->params != NULL) p = *(const QwvSkewParams *)query->params;
        else qwv_skew_params_init(&p);
        if (p.max_dimension == 0u) return QWV_ERR_INVALID_ARGUMENT;
        co = (double)(query->width > query->height ? query->width : query->height);
        step = co > (double)p.max_dimension
                   ? (uint64_t)ceil(co / (double)p.max_dimension)
                   : 1u;
        sw = ((uint64_t)query->width - 1u) / step + 1u;
        sh = ((uint64_t)query->height - 1u) / step + 1u;
        hist = (uint64_t)ceil(hypot((double)sw, (double)sh)) + 8u;
        if (!qwv_ws_add(&total, 2u * sw * sh)) return QWV_ERR_OVERFLOW;
        if (!qwv_ws_add(&total, hist * 4u)) return QWV_ERR_OVERFLOW;
        if (!qwv_ws_add(&total, 4096u)) return QWV_ERR_OVERFLOW;
        break;
    }
    case QWV_OP_DETECT_BLACK_BORDER:
        if (query->width == 0u || query->height == 0u) return QWV_ERR_INVALID_ARGUMENT;
        total = (uint64_t)query->width * query->height + 4096u;
        break;
    case QWV_OP_DETECT_CONTENT_REGION:
        if (query->width == 0u || query->height == 0u) return QWV_ERR_INVALID_ARGUMENT;
        total = (uint64_t)query->width * query->height + 4096u;
        if (total > UINT64_MAX - 64u) return QWV_ERR_OVERFLOW;
        break;
    case QWV_OP_ASSESS_SHARPNESS:
        if (query->width == 0u || query->height == 0u) return QWV_ERR_INVALID_ARGUMENT;
        total = (uint64_t)query->width * query->height * 16u + 64u;
        break;
    case QWV_OP_ESTIMATE_DEWARP: {
        QwvDewarpParams p;
        uint64_t ph;
        uint64_t step;
        uint64_t bands;
        if (query->width == 0u || query->height == 0u) return QWV_ERR_INVALID_ARGUMENT;
        if (query->params != NULL) p = *(const QwvDewarpParams *)query->params;
        else qwv_dewarp_params_init(&p);
        if (p.band_width == 0u || p.max_profile_height == 0u) return QWV_ERR_INVALID_ARGUMENT;
        bands = ((uint64_t)query->width - 1u) / p.band_width + 1u;
        step = query->height > p.max_profile_height
                   ? ((uint64_t)query->height + p.max_profile_height - 1u) /
                         p.max_profile_height
                   : 1u;
        ph = ((uint64_t)query->height - 1u) / step + 1u;
        if (!qwv_ws_add(&total, (uint64_t)query->width * query->height)) return QWV_ERR_OVERFLOW;
        if (bands > UINT64_MAX / ph / 2u) return QWV_ERR_OVERFLOW;
        if (!qwv_ws_add(&total, bands * ph * 2u)) return QWV_ERR_OVERFLOW;
        if (!qwv_ws_add(&total, bands * 64u)) return QWV_ERR_OVERFLOW;
        if (!qwv_ws_add(&total, 4096u)) return QWV_ERR_OVERFLOW;
        break;
    }
    default:
        return QWV_ERR_INVALID_ARGUMENT;
    }
    if (total != 0u) {
        if (total > (uint64_t)SIZE_MAX - 64u) return QWV_ERR_OVERFLOW;
        total = (total + 71u) & ~(uint64_t)7u; /* layout slack, 8-aligned */
        if (total > (uint64_t)SIZE_MAX) return QWV_ERR_OVERFLOW;
    }
    *out_bytes = (size_t)total;
    return QWV_OK;
}
