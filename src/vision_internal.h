#ifndef QUIREWISE_VISION_INTERNAL_H
#define QUIREWISE_VISION_INTERNAL_H

#include "quirewise/vision/vision.h"

#include <math.h>
#include <stddef.h>
#include <stdint.h>

#define QWV_NESTED_WORKSPACE ((size_t)4096u)

typedef struct QwvOpts {
    size_t max_pixels;
    size_t max_bytes;
    size_t max_workspace;
    void *workspace;
    size_t workspace_bytes;
    QwiAllocFn alloc;
    QwiFreeFn free_fn;
    void *user;
    QwiCancelFn cancel;
    void *cancel_ctx;
} QwvOpts;

int qwv_diag_prepare(QwvDiagnostic *diag, QwvOperation op);
QwvStatus qwv_fail(QwvDiagnostic *diag, QwvOperation op, QwvStatus status,
                   QwvDiagnosticCode code, uint64_t offset, uint64_t value,
                   uint64_t limit, uint64_t required, uint32_t loss,
                   const char *detail);
void qwv_succeed(QwvDiagnostic *diag, QwvOperation op, uint32_t loss);
QwvStatus qwv_resolve_opts(const QwiOptions *in, QwvOpts *out,
                           QwvDiagnostic *diag, QwvOperation op);
QwvStatus qwv_validate_src(const QwiView *src, QwvDiagnostic *diag,
                           QwvOperation op);
QwvStatus qwv_budget(const QwvOpts *opts, const QwiView *src, size_t required,
                     QwvDiagnostic *diag, QwvOperation op);
void *qwv_scratch_acquire(const QwvOpts *opts, size_t required, void **owned,
                          QwvDiagnostic *diag, QwvOperation op);
void qwv_scratch_release(const QwvOpts *opts, void *owned);
int qwv_cancelled(const QwvOpts *opts);
QwvStatus qwv_preflight_cancel(const QwvOpts *opts, QwvDiagnostic *diag,
                               QwvOperation op);
void qwv_zero_bytes(void *data, size_t bytes);
int qwv_points_overlap(const void *a, size_t abytes, const void *b,
                       size_t bbytes);
QwvStatus qwv_imgproc_options(const QwvOpts *opts, void *reserved,
                              size_t reserved_bytes, QwiOptions *out);

/* histogram/contrast helpers (use ImgProc public histogram/threshold) */
QwvStatus qwv_histogram_u8(const QwiView *src, uint64_t bins[256],
                           const QwvOpts *opts, QwvDiagnostic *diag,
                           QwvOperation op);
uint32_t qwv_percentile_from_hist(const uint64_t bins[256], uint64_t total,
                                  double percentile);
QwvStatus qwv_threshold_fixed(const QwiView *src, uint8_t threshold,
                              QwiView *mask, const QwvOpts *opts,
                              void *nested_ws, size_t nested_bytes,
                              QwvDiagnostic *diag, QwvOperation op);
QwvStatus qwv_threshold_otsu(const QwiView *src, QwiView *mask,
                             const QwvOpts *opts, void *nested_ws,
                             size_t nested_bytes, QwvDiagnostic *diag,
                             QwvOperation op);
QwvStatus qwv_scale_nearest(const QwiView *src, QwiView *dst,
                            const QwvOpts *opts, QwvDiagnostic *diag,
                            QwvOperation op);

/* gradient core used by edges and sharpness */
QwvStatus qwv_gradient_u8(const QwiView *src, int scharr, float *gx, float *gy,
                          const QwvOpts *opts, QwvDiagnostic *diag,
                          QwvOperation op);
QwvStatus qwv_gradient_impl(const QwiView *src, int scharr, float *gx,
                            float *gy, float *f32src, const QwvOpts *opts,
                            QwvDiagnostic *diag, QwvOperation op);

/* shape internals shared by contours/quads */
QwvStatus qwv_quad_from_mask(const QwiView *mask, const QwvQuadParams *params,
                             int invert, QwvQuadResult *result,
                             const QwvOpts *opts, void *quad_ws,
                             size_t quad_ws_bytes, QwvDiagnostic *diag);

/* finite helper */
int qwv_finite(double x);

#endif
