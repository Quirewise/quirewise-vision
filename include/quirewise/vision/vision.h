#ifndef QUIREWISE_VISION_VISION_H
#define QUIREWISE_VISION_VISION_H

/*
 * Quirewise Vision - document-independent image analysis and detection in
 * pure C11.
 *
 * Version 0.1.0, ABI 1.  Vision consumes a caller-owned U8 grayscale
 * QwiView (ImgProc public type, one channel, alpha NONE) and returns plain
 * data in the A1 display coordinate system: pixel (i,j) has centre
 * (i+0.5,j+0.5), origin top-left, x to the right, y down.  It never modifies
 * the source view or any document/page; it has no document types, no I/O and
 * no pixel-rectification API.  A low-confidence or absent detection is data
 * only: consumers must require QWV_DETECTION_FOUND before applying anything,
 * and Vision never deletes a page.  Detection and pixel correction are
 * strictly separate: deformation estimation returns angles/corners/homography
 * parameters/displacement fields; applying them to pixels belongs to ImgProc
 * and image/PDF orchestration.
 *
 * Dependencies: only the installed public QuirewiseImgproc interface (plus
 * its public Pixel/Geometry/Color dependencies), libc/libm.  Vision calls
 * ImgProc's public qwimg_filter_convolve, qwimg_filter_gaussian, qwimg_threshold,
 * qwimg_enhance_histogram and qwimg_scale for convolution, blurring, binary masks,
 * histogram statistics and analysis downsampling.  No ImgProc/Geometry/Pixel
 * kernel or private header is copied.  Canny non-maximum suppression and
 * hysteresis are Vision-owned post-processing of ImgProc gradients.  The
 * local four-point homography solver is the minimal Geometry ownership gap
 * recorded in docs/LIMITS-AND-GAPS.md; it is used only for quad perspective
 * parameters/reprojection and is not a general matrix library.
 *
 * Resource contract (same meaning as ImgProc): QwiOptions carries budgets,
 * optional 8-byte-aligned caller workspace, optional allocator and a borrowed
 * cancellation callback (nonzero cancels).  QwiOptions fields have their
 * ImgProc defaults when zero: max_pixels 20,000,000; max_bytes 8*max_pixels;
 * max_workspace_bytes 16 MiB.  Vision charges source active bytes + its
 * required workspace (and reserved nested ImgProc scratch) to max_bytes; the
 * caller-owned result arrays are not charged.  qwv_workspace_required reports
 * Vision's exact scratch bytes for the same width/height/point count/params
 * without allocating.  A provided caller workspace is borrowed and never
 * freed; internal scratch is allocated through the allocator (default C heap)
 * and always released before return.  Validation, budget, overlap, capacity
 * and pre-start cancellation failures leave caller outputs untouched.  Once
 * an operation has started, cancellation or a runtime error zeroes the
 * caller output it had begun to fill and never reports success.  Source bytes
 * are never written.  All size arithmetic is 64-bit checked.
 *
 * Output ownership: every result array is caller-owned; Vision retains no
 * pointer after return.  Callers must not overlap source and output arrays.
 * QwvDiagnostic is optional (NULL accepted); detail is static.  QwvStatus is
 * QwiStatus (same numeric taxonomy as ImgProc); QwvDiagnosticCode and
 * QwvOperation are Vision-specific.  Loss flags are informational:
 * THRESHOLD (a binary mask or threshold statistic was used), DOWNSAMPLE
 * (analysis used a reduced view), APPROXIMATION (polygon simplification) and
 * QUANTIZATION (integer result or bin).  Low confidence is not an error.
 */

#include <stddef.h>
#include <stdint.h>

#include <quirewise/imgproc/imgproc.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32)
#  if defined(QUIREWISE_VISION_BUILDING_SHARED)
#    define QWV_API __declspec(dllexport)
#  elif defined(QUIREWISE_VISION_SHARED)
#    define QWV_API __declspec(dllimport)
#  else
#    define QWV_API
#  endif
#elif defined(__GNUC__) || defined(__clang__)
#  define QWV_API __attribute__((visibility("default")))
#else
#  define QWV_API
#endif

#define QUIREWISE_VISION_VERSION_MAJOR 0
#define QUIREWISE_VISION_VERSION_MINOR 1
#define QUIREWISE_VISION_VERSION_PATCH 0
#define QUIREWISE_VISION_VERSION_STRING "0.1.0"
#define QUIREWISE_VISION_ABI_VERSION 1u

typedef QwiStatus QwvStatus;
#define QWV_OK QWI_OK
#define QWV_ERR_INVALID_ARGUMENT QWI_ERR_INVALID_ARGUMENT
#define QWV_ERR_OUT_OF_MEMORY QWI_ERR_OUT_OF_MEMORY
#define QWV_ERR_UNSUPPORTED QWI_ERR_UNSUPPORTED
#define QWV_ERR_NONFINITE QWI_ERR_NONFINITE
#define QWV_ERR_RESOURCE_LIMIT QWI_ERR_RESOURCE_LIMIT
#define QWV_ERR_CANCELLED QWI_ERR_CANCELLED
#define QWV_ERR_INTERNAL QWI_ERR_INTERNAL
#define QWV_ERR_WORKSPACE QWI_ERR_WORKSPACE
#define QWV_ERR_ALIAS QWI_ERR_ALIAS
#define QWV_ERR_OVERFLOW QWI_ERR_OVERFLOW

typedef enum QwvOperation {
    QWV_OP_NONE = 0,
    QWV_OP_SOBEL = 1,
    QWV_OP_SCHARR = 2,
    QWV_OP_CANNY = 3,
    QWV_OP_CONNECTED_COMPONENTS = 4,
    QWV_OP_FIND_CONTOURS = 5,
    QWV_OP_APPROXIMATE_POLYGON = 6,
    QWV_OP_CONVEX_HULL = 7,
    QWV_OP_BOUNDING_RECT = 8,
    QWV_OP_DETECT_LINES = 9,
    QWV_OP_FIND_QUAD = 10,
    QWV_OP_DOCUMENT_QUAD = 11,
    QWV_OP_ESTIMATE_SKEW = 12,
    QWV_OP_DETECT_SPLIT = 13,
    QWV_OP_DETECT_BLANK = 14,
    QWV_OP_DETECT_BLACK_BORDER = 15,
    QWV_OP_ASSESS_SHARPNESS = 16,
    QWV_OP_ASSESS_ILLUMINATION = 17,
    QWV_OP_ESTIMATE_DEWARP = 18,
    QWV_OP_HOMOGRAPHY_SOLVE = 19,
    QWV_OP_DETECT_CONTENT_REGION = 20,
    QWV_OP_COUNT = 21
} QwvOperation;

typedef enum QwvDiagnosticCode {
    QWV_DIAG_NONE = 0,
    QWV_DIAG_INVALID_ARGUMENT = 1,
    QWV_DIAG_VIEW = 2,
    QWV_DIAG_PARAM = 3,
    QWV_DIAG_UNSUPPORTED = 4,
    QWV_DIAG_BUDGET = 5,
    QWV_DIAG_WORKSPACE = 6,
    QWV_DIAG_ALLOC = 7,
    QWV_DIAG_CANCELLED = 8,
    QWV_DIAG_NONFINITE = 9,
    QWV_DIAG_CAPACITY = 10,
    QWV_DIAG_ALIAS = 11,
    QWV_DIAG_OVERFLOW = 12,
    QWV_DIAG_INTERNAL = 13
} QwvDiagnosticCode;

#define QWV_LOSS_NONE ((uint32_t)0u)
#define QWV_LOSS_QUANTIZATION ((uint32_t)1u << 0)
#define QWV_LOSS_THRESHOLD ((uint32_t)1u << 3)
#define QWV_LOSS_DOWNSAMPLE ((uint32_t)1u << 8)
#define QWV_LOSS_APPROXIMATION ((uint32_t)1u << 9)

typedef struct QwvDiagnostic {
    size_t struct_size;
    QwvStatus status;
    QwvDiagnosticCode code;
    QwvOperation operation;
    uint64_t offset;
    uint64_t value;
    uint64_t limit;
    uint64_t required_bytes;
    uint32_t loss_flags;
    const char *detail;
} QwvDiagnostic;

typedef enum QwvDetectionState {
    QWV_DETECTION_NONE = 0,
    QWV_DETECTION_LOW_CONFIDENCE = 1,
    QWV_DETECTION_FOUND = 2
} QwvDetectionState;

typedef enum QwvConnectivity {
    QWV_CONNECTIVITY_4 = 4,
    QWV_CONNECTIVITY_8 = 8
} QwvConnectivity;

typedef enum QwvPagePolarity {
    QWV_PAGE_POLARITY_AUTO = 0,
    QWV_PAGE_POLARITY_LIGHT = 1,
    QWV_PAGE_POLARITY_DARK = 2
} QwvPagePolarity;

typedef enum QwvInkPolarity {
    QWV_INK_POLARITY_AUTO = 0,
    QWV_INK_POLARITY_DARK = 1,
    QWV_INK_POLARITY_LIGHT = 2
} QwvInkPolarity;

typedef struct QwvPoint {
    double x;
    double y;
} QwvPoint;

typedef struct QwvRect {
    double x;
    double y;
    double width;
    double height;
} QwvRect;

typedef struct QwvLine {
    double rho;
    double theta_radians; /* normal angle; direction=(-sin,cos) */
    double point_x;       /* a point on the line (closest to origin) */
    double point_y;
    double direction_x;
    double direction_y;
    uint32_t votes;
} QwvLine;

typedef struct QwvGradientMap {
    float *gx;          /* required, width*height, normalized derivative */
    float *gy;          /* required, width*height */
    float *magnitude;   /* optional, width*height; sqrt(gx^2+gy^2) */
    uint32_t width;
    uint32_t height;
} QwvGradientMap;

typedef struct QwvCannyParams {
    uint32_t gaussian_radius; /* default 1; 0..8 */
    double gaussian_sigma;    /* default 1.0; >0 */
    double low_threshold;     /* default 0.03, normalized gradient magnitude */
    double high_threshold;    /* default 0.08, >= low */
} QwvCannyParams;

typedef struct QwvComponentsParams {
    QwvConnectivity connectivity; /* default QWV_CONNECTIVITY_8 */
} QwvComponentsParams;

typedef struct QwvComponentInfo {
    uint32_t label;        /* 1..component_count in scan order */
    uint32_t x;            /* top-left pixel x */
    uint32_t y;
    uint32_t width;
    uint32_t height;
    uint64_t pixel_count;
    uint32_t hole_count;   /* enclosed background components attributed */
} QwvComponentInfo;

typedef struct QwvComponentsResult {
    uint32_t component_count;
    uint32_t hole_count;
    uint32_t max_label;
} QwvComponentsResult;

typedef struct QwvContourParams {
    QwvConnectivity connectivity; /* default 8; components use this adjacency */
} QwvContourParams;

typedef struct QwvContour {
    uint32_t label;
    uint32_t point_start;
    uint32_t point_count;
    uint32_t hole_count; /* always 0 in 0.1.0; use qwv_connected_components for holes */
    uint32_t is_hole;    /* always 0 in 0.1.0 (outer contours only) */
} QwvContour;

typedef struct QwvContoursResult {
    uint32_t contour_count;
    uint32_t point_count;
    uint32_t hole_count;
} QwvContoursResult;

typedef struct QwvPolygonParams {
    int closed;         /* default 1 */
    double epsilon;     /* default 1.0, pixels */
} QwvPolygonParams;

typedef struct QwvLineParams {
    double theta_step_degrees; /* default 1.0; 0.25..10 */
    double rho_step;           /* default 1.0 pixel; >0 */
    uint32_t min_votes;        /* default 20 */
    uint32_t max_lines;        /* default 4; 1..64 */
} QwvLineParams;

typedef struct QwvLinesResult {
    uint32_t line_count;
    uint32_t foreground_pixels;
} QwvLinesResult;

typedef struct QwvQuadParams {
    QwvPagePolarity polarity;   /* default AUTO (document quad only) */
    double min_confidence;      /* default 0.35 */
    double min_area_fraction;   /* default 0.15 of image area */
    double max_line_rms_fraction; /* default 0.03 of max(W,H) */
    uint32_t min_side_points;   /* default 8 */
} QwvQuadParams;

typedef struct QwvQuadResult {
    QwvDetectionState state;
    QwvPoint corners[4];        /* TL, TR, BR, BL in display coordinates */
    double homography[9];       /* maps canonical rect -> source corners */
    uint32_t rect_width;
    uint32_t rect_height;
    double confidence;
    double line_rms;
    double area_fraction;
} QwvQuadResult;

typedef struct QwvSkewParams {
    QwvInkPolarity polarity;     /* default AUTO */
    uint32_t max_dimension;      /* default 1200 */
    double coarse_range_degrees; /* default 5.0 */
    double coarse_step_degrees;  /* default 0.25 */
    double fine_range_degrees;   /* default 0.25 */
    double fine_step_degrees;    /* default 0.05 */
    double min_confidence;       /* default 0.35 */
} QwvSkewParams;

typedef struct QwvSkewResult {
    QwvDetectionState state;
    double baseline_angle_degrees;   /* positive: baseline descends right */
    double correction_angle_degrees; /* -baseline; ImgProc clockwise rotate */
    double confidence;
    uint64_t ink_pixels;
} QwvSkewResult;

typedef struct QwvSplitParams {
    double search_fraction; /* default 0.125 of width around center */
    double min_contrast;    /* default 0.08 normalized darkness difference */
    double min_confidence;  /* default 0.2 */
} QwvSplitParams;

typedef struct QwvSplitResult {
    QwvDetectionState state;
    double split_x;         /* continuous boundary x in [0,width] */
    double confidence;
    double contrast;
} QwvSplitResult;

typedef struct QwvBlankParams {
    double noise_contrast;   /* default 8.0 sample units */
    double min_contrast;     /* default 20.0 */
    double max_ink_fraction; /* default 0.02 */
    double min_confidence;   /* default 0.5 */
} QwvBlankParams;

typedef struct QwvBlankResult {
    QwvDetectionState state;
    int is_blank;            /* 1 only for high-confidence blank */
    double contrast;
    double dark_fraction;
    double confidence;
} QwvBlankResult;

typedef struct QwvBorderParams {
    double max_fraction;      /* default 0.10 per side */
    double dark_row_fraction; /* default 0.90 */
    double min_contrast;      /* default 20.0 */
} QwvBorderParams;

typedef struct QwvBorderResult {
    QwvDetectionState state;
    uint32_t top;
    uint32_t bottom;
    uint32_t left;
    uint32_t right;
    double contrast;
    double confidence;
} QwvBorderResult;

typedef struct QwvSharpnessParams {
    double min_mean_gradient; /* default 0.01 normalized derivative units */
} QwvSharpnessParams;

typedef struct QwvSharpnessResult {
    QwvDetectionState state;
    double mean_gradient;
    double p95_gradient;
    double confidence;
} QwvSharpnessResult;

typedef struct QwvIlluminationParams {
    uint32_t tile_size;          /* default 64; 8..512 */
    double shadow_ratio_threshold; /* default 0.20 */
} QwvIlluminationParams;

typedef struct QwvIlluminationResult {
    QwvDetectionState state;
    double background_min;
    double background_max;
    double background_mean;
    double uniformity;       /* 1 - (max-min)/max, 0..1 */
    double shadow_fraction;  /* fraction of tiles below threshold*max */
    uint32_t tile_count;
} QwvIlluminationResult;

typedef struct QwvDewarpParams {
    uint32_t band_width;        /* default 48; 8..256 */
    uint32_t max_profile_height;/* default 1400; 64..8192 */
    double min_correlation;     /* default 0.18 */
    double min_mean_quality;    /* default 0.30 */
    double min_valid_fraction;  /* default 0.60 */
} QwvDewarpParams;

typedef struct QwvDewarpResult {
    QwvDetectionState state;
    uint32_t band_count;
    uint32_t band_width;
    uint32_t profile_height;
    double mean_quality;
    double min_shift;
    double max_shift;
} QwvDewarpResult;

/* Legacy-compatible content region detection (old Image scan crop policy).
 * Adds the ink bounding box/padding/min-size policy missing from the border
 * API.  The default parameters reproduce the old crop policy: dark ink,
 * border peel 10% per side while a row/column is >=90% ink, padding 0,
 * minimum 16 px and 5% of each source dimension.  Otsu selection remains in
 * ImgProc; Vision only consumes the mask.  The result is a half-open pixel
 * ROI; Vision never crops pixels or deletes pages. */
typedef struct QwvContentRegionParams {
    QwvInkPolarity polarity;          /* default DARK; AUTO/LIGHT supported */
    double border_peel_fraction;      /* default 0.10; 0..0.25 per side */
    double dark_line_fraction;        /* default 0.90; (0,1] ink fraction */
    uint32_t padding;                 /* default 0; added around ink bbox */
    uint32_t min_width;               /* default 16 */
    uint32_t min_height;              /* default 16 */
    double min_width_fraction;        /* default 0.05 of source width */
    double min_height_fraction;       /* default 0.05 of source height */
    double min_confidence;            /* default 0.0 (disabled); 0..1 */
} QwvContentRegionParams;

typedef struct QwvContentRegionResult {
    QwvDetectionState state;          /* FOUND, LOW_CONFIDENCE or NONE */
    uint32_t x, y, width, height;     /* half-open ROI in source pixels */
    uint64_t ink_pixels;              /* ink pixels inside the final ROI */
    double confidence;                /* 1.0 for a valid legacy-policy ROI */
} QwvContentRegionResult;

/* Version, ABI, names and diagnostics. */
QWV_API unsigned int qwv_version_number(void);
QWV_API const char *qwvis_version_string(void);
QWV_API uint32_t qwvis_abi_version(void);
QWV_API const char *qwv_diagnostic_code_name(QwvDiagnosticCode code);
QWV_API const char *qwv_operation_name(QwvOperation operation);
QWV_API const char *qwv_detection_state_name(QwvDetectionState state);
QWV_API void qwv_diagnostic_init(QwvDiagnostic *diagnostic);

/* Parameter defaults; all functions accept NULL params as those defaults. */
QWV_API void qwv_canny_params_init(QwvCannyParams *params);
QWV_API void qwv_components_params_init(QwvComponentsParams *params);
QWV_API void qwv_contour_params_init(QwvContourParams *params);
QWV_API void qwv_polygon_params_init(QwvPolygonParams *params);
QWV_API void qwv_line_params_init(QwvLineParams *params);
QWV_API void qwv_quad_params_init(QwvQuadParams *params);
QWV_API void qwv_skew_params_init(QwvSkewParams *params);
QWV_API void qwv_split_params_init(QwvSplitParams *params);
QWV_API void qwv_blank_params_init(QwvBlankParams *params);
QWV_API void qwv_border_params_init(QwvBorderParams *params);
QWV_API void qwv_sharpness_params_init(QwvSharpnessParams *params);
QWV_API void qwv_illumination_params_init(QwvIlluminationParams *params);
QWV_API void qwv_dewarp_params_init(QwvDewarpParams *params);
QWV_API void qwv_content_region_params_init(QwvContentRegionParams *params);

typedef struct QwvWorkspaceQuery {
    QwvOperation operation;
    uint32_t width;
    uint32_t height;
    uint32_t point_count; /* only for point-list operations */
    const void *params;   /* operation params, may be NULL for defaults */
} QwvWorkspaceQuery;

QWV_API QwvStatus qwv_workspace_required(const QwvWorkspaceQuery *query,
                                         size_t *out_bytes,
                                         QwvDiagnostic *diag);

/* Gradient and edges.  Input is U8 gray.  Kernels:
 *   Sobel Gx = [[-1,0,1],[-2,0,2],[-1,0,1]] / 8; Gy is the transparent;
 *   Scharr Gx = [[-3,0,3],[-10,0,10],[-3,0,3]] / 32; Gy transpose.
 * Gx is positive for values increasing to the right, Gy positive for values
 * increasing downward.  Output is normalized derivative units in [-0.5,0.5]:
 * a normalized 0->1 step gives +/-0.5 and the maximum possible response for
 * U8 samples is 0.5 (a U8 code ramp of one per pixel is a normalized slope of
 * 1/255 and gives 1/255).  The bias-0.5 mapping is exact for valid U8
 * normalized samples and cannot saturate.
 * Border is CLAMP.  Magnitude = sqrt(gx^2+gy^2).  ImgProc convolution is
 * called with bias 0.5 to keep values in [0,1]; Vision decodes by subtracting
 * 0.5.  That mapping is exact for U8 normalized samples; with a valid U8
 * source the intermediate never clips (the maximum unbiased value is +/-0.5).
 */
QWV_API QwvStatus qwv_sobel(const QwiView *src, QwvGradientMap *out,
                            const QwiOptions *options, QwvDiagnostic *diag);
QWV_API QwvStatus qwv_scharr(const QwiView *src, QwvGradientMap *out,
                             const QwiOptions *options, QwvDiagnostic *diag);

/* Canny: Gaussian blur via ImgProc, Sobel via ImgProc convolution, then
 * Vision 4-sector non-maximum suppression and 8-connected hysteresis from
 * high to low thresholds.  Thresholds use the same normalized gradient
 * magnitude units as qwv_sobel.  edges is a caller-owned U8 gray view with
 * the same dimensions; it receives 0/255 at pixel centres.  NMS uses clamped
 * neighbours at the image border.  A source edge pixel is 255 iff its
 * magnitude >= high, or >= low and connected (8-neighbour) to a >= high
 * pixel.  low/high must be finite in [0,1] and low <= high (defaults 0.03/
 * 0.08).  The source is never changed. */
QWV_API QwvStatus qwv_canny(const QwiView *src, QwiView *edges,
                            const QwvCannyParams *params,
                            const QwiOptions *options, QwvDiagnostic *diag);

/* Connected components on a binary U8 mask (0 background, nonzero foreground).
 * Foreground uses params->connectivity (4 or 8); background/holes use the
 * opposite connectivity.  Labels are 1..N in row-major first-pixel scan
 * order, 0 background.  labels (optional) has width*height uint32 entries;
 * components (optional) receives up to component_capacity QwvComponentInfo.
 * result always receives counts on success.  If components is non-NULL and
 * capacity is too small, or labels overlaps src, RESOURCE_LIMIT/ALIAS is
 * returned and no caller output is changed.  A component's hole_count counts
 * enclosed background components attributed to the first adjacent foreground
 * label encountered in scan order. */
QWV_API QwvStatus qwv_connected_components(
    const QwiView *src, const QwvComponentsParams *params, uint32_t *labels,
    QwvComponentInfo *components, uint32_t component_capacity,
    QwvComponentsResult *result, const QwiOptions *options,
    QwvDiagnostic *diag);

/* Outer contour of each foreground component, ordered clockwise in stored
 * top-down display coordinates, starting at the topmost (then leftmost)
 * boundary pixel centre, closed implicitly (first point is not repeated).
 * Points are pixel centres (i+0.5,j+0.5).  Holes are not returned as separate
 * contours in 0.1.0; contour/result hole_count is 0 here (use
 * qwv_connected_components for holes).  Query
 * mode: points==NULL and contours==NULL fills result counts and returns OK.
 * Otherwise capacities must cover the exact counts; capacity failure returns
 * RESOURCE_LIMIT without changing caller arrays/result. */
QWV_API QwvStatus qwv_find_contours(
    const QwiView *src, const QwvContourParams *params, QwvPoint *points,
    uint32_t point_capacity, QwvContour *contours,
    uint32_t contour_capacity, QwvContoursResult *result,
    const QwiOptions *options, QwvDiagnostic *diag);

/* Ramer-Douglas-Peucker on a closed or open polygon.  Open input keeps both
 * endpoints; closed input keeps at least 3 vertices unless fewer than 3
 * input points.  epsilon is in pixels.  out==NULL queries the required
 * count via out_count.  Caller workspace is exact per point count. */
QWV_API QwvStatus qwv_approximate_polygon(
    const QwvPoint *points, uint32_t count, const QwvPolygonParams *params,
    QwvPoint *out, uint32_t capacity, uint32_t *out_count,
    const QwiOptions *options, QwvDiagnostic *diag);

/* Monotone-chain convex hull with collinear interior points removed.
 * Output is clockwise in stored top-down coordinates, starting at the
 * lexicographically smallest (x, then y) input point, without repeating the
 * first point.  out==NULL queries count. */
QWV_API QwvStatus qwv_convex_hull(const QwvPoint *points, uint32_t count,
                                  QwvPoint *out, uint32_t capacity,
                                  uint32_t *out_count,
                                  const QwiOptions *options,
                                  QwvDiagnostic *diag);

/* Axis-aligned bounding rectangle of a finite point set (width/height may be
 * zero for degenerate input). */
QWV_API QwvStatus qwv_bounding_rect(const QwvPoint *points, uint32_t count,
                                    QwvRect *out, const QwiOptions *options,
                                    QwvDiagnostic *diag);

/* Hough lines on a binary U8 mask (nonzero foreground) at pixel centres.
 * Normal form rho = x*cos(theta) + y*sin(theta); theta in [0,180) degrees
 * stepped by theta_step_degrees; rho in [-D,D] sampled at rho_step, where D
 * is the image diagonal.  Peaks are selected greedily with theta +/-2 bins
 * and rho +/-2 bin suppression until max_lines or min_votes.  lines must
 * have capacity >= params->max_lines (or use NULL only for count query with
 * lines==NULL; result still reports survivors).  Line direction is
 * (-sin(theta), cos(theta)), point is (rho*cos, rho*sin). */
QWV_API QwvStatus qwv_detect_lines(const QwiView *src,
                                   const QwvLineParams *params,
                                   QwvLine *lines, uint32_t line_capacity,
                                   QwvLinesResult *result,
                                   const QwiOptions *options,
                                   QwvDiagnostic *diag);

/* Generic quadrilateral from a binary U8 mask: the largest foreground
 * component's top/bottom/left/right boundary points are fitted by robust
 * lines; intersections give TL,TR,BR,BL.  The result also carries a
 * canonical-rectangle-to-source homography, rect dimensions from mean edge
 * lengths, confidence, RMS and area fraction.  State is NONE when no valid
 * quad fits, LOW_CONFIDENCE when a candidate fails params->min_confidence or
 * essentially equals the image frame, FOUND otherwise. */
QWV_API QwvStatus qwv_find_quad(const QwiView *mask,
                                const QwvQuadParams *params,
                                QwvQuadResult *result,
                                const QwiOptions *options,
                                QwvDiagnostic *diag);

/* Document page quad from a U8 grayscale image.  Otsu binarization is done by
 * ImgProc qwimg_threshold (never reimplemented in Vision); the resulting mask
 * is scanned for the page boundary, optionally inverted by polarity (AUTO
 * tries bright and dark page).  Low-confidence results still return data but
 * state != FOUND; consumers must not apply them and no page is deleted. */
QWV_API QwvStatus qwv_detect_document_quad(
    const QwiView *src, const QwvQuadParams *params, QwvQuadResult *result,
    const QwiOptions *options, QwvDiagnostic *diag);

/* Four-point homography: H maps dst[0..3] to src[0..3] in display
 * coordinates, row-major H[9], H[8]=1.  This is the minimal local 8x8
 * Gaussian-elimination helper allowed for the Geometry gap; collinear or
 * coincident points and singular systems return INVALID_ARGUMENT/NONFINITE.
 * qwv_quad_homography uses the quad's rect dims: (0,0),(W,0),(W,H),(0,H) ->
 * corners[0..3], suitable as dst->src for ImgProc qwimg_perspective. */
QWV_API QwvStatus qwv_homography_solve(const QwvPoint dst[4],
                                       const QwvPoint src[4], double out[9],
                                       const QwiOptions *options,
                                       QwvDiagnostic *diag);
QWV_API QwvStatus qwv_quad_homography(const QwvQuadResult *quad,
                                      double out[9],
                                      const QwiOptions *options,
                                      QwvDiagnostic *diag);

/* Document analysis.  These are detection/estimation only; none writes the
 * source or a page.  Low-confidence/absent results are data with state !=
 * FOUND and must not be applied. */

/* Skew: Gaussian-free projection profile of ink pixels after optional
 * nearest downsampling (ImgProc qwimg_scale) to max_dimension.  The ink mask
 * comes from ImgProc qwimg_threshold using a fixed threshold selected from an
 * ImgProc histogram (dark or light ink), never from a Vision Otsu kernel.
 * Coarse/fine profile search as documented in docs/API.md.  baseline_angle_
 * degrees is positive when text baselines descend to the right in stored
 * top-down coordinates; correction_angle_degrees = -baseline is the ImgProc
 * clockwise rotation that levels them.  A projection peak that is not
 * clearly above the angular-sweep average (e.g. pseudo-random speckle) is
 * damped to LOW_CONFIDENCE; only state == FOUND may be applied (see
 * docs/THRESHOLDS.md). */
QWV_API QwvStatus qwv_estimate_skew(const QwiView *src,
                                    const QwvSkewParams *params,
                                    QwvSkewResult *result,
                                    const QwiOptions *options,
                                    QwvDiagnostic *diag);

/* Double-page split line: darkest ink column in the central search band
 * (+/-search_fraction*width around width/2).  split_x is the continuous
 * boundary x in [0,width] between columns [0,split_x) and [split_x,width).
 * Low-confidence/absent returns data only; Vision never splits pixels/pages. */
QWV_API QwvStatus qwv_detect_split(const QwiView *src,
                                  const QwvSplitParams *params,
                                  QwvSplitResult *result,
                                  const QwiOptions *options,
                                  QwvDiagnostic *diag);

/* Content region (legacy crop precursor): returns a pixel ROI only.
 * Otsu/mask work is done by ImgProc; the default policy matches the old
 * Image crop vectors (border peel, ink bbox, padding, min-size).  Low
 * confidence/absent results are data only; consumers must not crop on
 * state != FOUND.  Vision never modifies the source or deletes a page. */
QWV_API QwvStatus qwv_detect_content_region(
    const QwiView *src, const QwvContentRegionParams *params,
    QwvContentRegionResult *result, const QwiOptions *options,
    QwvDiagnostic *diag);

/* Blank-page assessment from the ImgProc histogram: contrast (p95-p5) and
 * dark fraction below the midpoint.  Uniform low-contrast images can be
 * high-confidence blank; moderately low contrast returns LOW_CONFIDENCE with
 * is_blank=0 so a consumer can never auto-delete a questionable page.
 * When p5/p95 report no contrast, pixels clearly below the noise band still
 * count as sparse ink and are classified by dark fraction/confidence
 * instead of being reported as a high-confidence blank.  is_blank is 1 only
 * for FOUND with dark_fraction <= max_ink_fraction. */
QWV_API QwvStatus qwv_detect_blank(const QwiView *src,
                                   const QwvBlankParams *params,
                                   QwvBlankResult *result,
                                   const QwiOptions *options,
                                   QwvDiagnostic *diag);

/* Black-border detection: peel rows/columns that are at least
 * dark_row_fraction dark, up to max_fraction per side, using an ImgProc
 * threshold mask.  Reports top/bottom/left/right widths; no cropping. */
QWV_API QwvStatus qwv_detect_black_border(const QwiView *src,
                                          const QwvBorderParams *params,
                                          QwvBorderResult *result,
                                          const QwiOptions *options,
                                          QwvDiagnostic *diag);

/* Sharpness: Sobel gradient magnitude statistics.  High-contrast blur has a
 * lower mean/p95 than a sharp edge; state is FOUND when mean >= min. */
QWV_API QwvStatus qwv_assess_sharpness(const QwiView *src,
                                       const QwvSharpnessParams *params,
                                       QwvSharpnessResult *result,
                                       const QwiOptions *options,
                                       QwvDiagnostic *diag);

/* Illumination: per-tile p90 background from ImgProc histograms on subviews,
 * compared across the tile grid.  Reports background min/max/mean,
 * uniformity = 1-(max-min)/max, shadow fraction, tile count. */
QWV_API QwvStatus qwv_assess_illumination(
    const QwiView *src, const QwvIlluminationParams *params,
    QwvIlluminationResult *result, const QwiOptions *options,
    QwvDiagnostic *diag);

/* Curved-surface deformation field estimation (no pixel warping).  Band ink
 * profiles are correlated against the highest-mass reference band; shifts
 * are median-smoothed over neighboring bands (+/-2, or +/-1 for fewer than
 * 9 bands) and linearly detrended.  column_shift
 * receives width non-negative/negative vertical shifts (source y = y +
 * shift[x] when a consumer later remaps; field is zero unless state==FOUND).
 * Output column_shift is caller-owned and must have capacity >= width.
 * Pixel remapping/rectification is ImgProc's job, not Vision's. */
QWV_API QwvStatus qwv_estimate_dewarp(
    const QwiView *src, const QwvDewarpParams *params,
    double *column_shift, uint32_t column_capacity, QwvDewarpResult *result,
    const QwiOptions *options, QwvDiagnostic *diag);

#ifdef __cplusplus
}
#endif

#endif /* QUIREWISE_VISION_VISION_H */
