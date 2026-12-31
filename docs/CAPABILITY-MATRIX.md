# Quirewise Vision capability and sample/error matrix

Version 0.1.0, ABI 1. This matrix records what `quirewise-vision` owns, the
synthetic samples and error tolerances behind it, and the boundaries Image
and PDF scan pipelines must respect. Normative contract:
`include/quirewise/vision/vision.h` + [API.md](API.md); strict confidence
gates: [THRESHOLDS.md](THRESHOLDS.md); error codes:
[ERROR-MATRIX.md](ERROR-MATRIX.md); limits: [LIMITS-AND-GAPS.md](LIMITS-AND-GAPS.md).

Input contract: a caller-owned `QwiView` of **U8 gray** samples
(`channels=1`, `alpha=NONE`, arbitrary stride, dimensions 1..32768), display
coordinates (pixel centre `(i+0.5, j+0.5)`, y down).  Vision never writes
the source, never allocates caller outputs, never crops/warps/rotates pixels
and never deletes pages.  Detections are **data**; only
`state == QWV_DETECTION_FOUND` may be applied by a consumer.

## 1. Capability matrix

### 1.1 Gradients and edges

| API | Output | Status / notes | Tests |
|---|---|---|---|
| `qwv_sobel` | `QwvGradientMap` F32 Gx, Gy, magnitude | Normalized derivative units `[-0.5, 0.5]`; kernels /8; Gx right-positive, Gy down-positive; CLAMP border; uses ImgProc convolution. | `quirewise_vision_edges_test` |
| `qwv_scharr` | F32 gradient map | Kernels /32; same conventions. | same |
| `qwv_canny` | caller U8 edges (0/255) | ImgProc Gaussian + Sobel, Vision 4-sector NMS and 8-connected hysteresis; thresholds in same normalized magnitude units (defaults 0.03/0.08); clamped neighbours at border. | same |

### 1.2 Regions and shapes

| API | Capability | Status / boundaries | Tests |
|---|---|---|---|
| `qwv_connected_components` | 4/8-connected components on a binary U8 mask, labels/stats/holes | Labels 1..N row-major; hole count via opposite connectivity; capacity failure `RESOURCE_LIMIT` with no writes. | `quirewise_vision_shape_test` |
| `qwv_find_contours` | Outer contour per foreground component, clockwise, pixel centres | Holes not returned as contours in 0.1.0 (use CC); query mode; capacity failure no writes. | same |
| `qwv_approximate_polygon` | RDP closed/open polygon | Closed keeps ≥3 vertices unless <3 input; epsilon in pixels; query mode. | same |
| `qwv_convex_hull` | Monotone-chain convex hull | Clockwise, collinear interiors removed, lexicographically smallest first; query mode. | same |
| `qwv_bounding_rect` | Axis-aligned bounding rectangle | Finite point set (degenerate allowed). | same |
| `qwv_detect_lines` | Hough lines | Infinite lines, theta/rho voting, ±2-bin suppression, `min_votes`/`max_lines`; no segment grouping. | same |
| `qwv_find_quad` | Quad from binary mask | Boundary-line fit + four intersections; TL/TR/BR/BL; confidence/RMS/area; frame-like/low-confidence never `FOUND`. | same |
| `qwv_homography_solve` | 4-point homography (dst→src), H[9], H[8]=1 | Local 8×8 solver for the Geometry gap; collinear/singular rejected. | same |
| `qwv_quad_homography` | Canonical rect → quad corners | For ImgProc perspective/remap. | same |

### 1.3 Document analysis

| API | Capability | Status / boundaries | Tests |
|---|---|---|---|
| `qwv_detect_document_quad` | Page quad from U8 gray (Otsu mask by ImgProc, AUTO/LIGHT/DARK polarity) | Boundaries inside canvas; frame-like near-full-image never `FOUND`; blank never `FOUND`; low confidence data only. | `quirewise_vision_doc_test`, `quirewise_vision_confidence_test` |
| `qwv_estimate_skew` | Baseline + correction angle | Projection profile over coarse ±5° (0.25° step) and fine ±0.25° (0.05° step), optional nearest downscale to `max_dimension` (1200); contrast <8 or ink <32 → `NONE`; structure gate damps flat profiles (speckle) to `LOW_CONFIDENCE`; never rotates. | same |
| `qwv_detect_split` | Double-page split line | Darkest central column band; `split_x` continuous; threshold/confidence gates; never splits pages. | `quirewise_vision_doc_test` |
| `qwv_detect_blank` | Blank/non-blank assessment | Histogram contrast + sparse-ink-aware confidence; high-confidence blank only with `FOUND && is_blank==1`; moderate low contrast → `LOW_CONFIDENCE, is_blank=0`; never deletes. | `quirewise_vision_doc_test`, `quirewise_vision_confidence_test` |
| `qwv_detect_black_border` | Dark border widths (top/bottom/left/right) | Peels full dark rows/columns up to `max_fraction`; widths only, no cropping. | `quirewise_vision_doc_test` |
| `qwv_assess_sharpness` | Sobel mean/p95 gradient | `FOUND` iff mean ≥ `min_mean_gradient`; informational. | same |
| `qwv_assess_illumination` | Tile-based background/shadow statistics | ImgProc histogram p90 per tile; `uniformity`, `shadow_fraction`; informational. | same |
| `qwv_estimate_dewarp` | Vertical column-shift field (band-correlation, median smooth, detrend) | Not a general 2D mesh; `column_shift` zero unless `FOUND`; remapping is ImgProc's job. | same |
| `qwv_detect_content_region` | Legacy-compatible crop precursor ROI | Otsu mask (ImgProc), border peel, ink bbox, padding/min-size; half-open ROI only; `NONE` + zero ROI when no credible content; never crops. | `quirewise_vision_region_test`, `quirewise_vision_confidence_test` |

### 1.4 Core, budgets and ownership

| Capability | Status | Tests |
|---|---|---|
| Version/ABI/name/diagnostic helpers, `qwv_*_params_init` | yes | `quirewise_vision_core_test` |
| `qwv_workspace_required` exact/upper-bound scratch query (no allocation) | yes | same |
| `QwiOptions` budgets (`max_pixels` 20M, `max_bytes` 8×pixels, `max_workspace_bytes` 16 MiB), optional caller workspace, optional allocator, non-zero cancel callback | yes | same + per-suite |
| Pre-start failures leave caller outputs untouched; post-start errors/cancel zero outputs begun; source never written; cancel/error retriable | yes | core + per-suite |
| Diagnostic `status/code/operation/offset/value/limit/required_bytes/loss_flags/detail` | yes | same |

Explicitly not provided: AI/OCR, full-precision pixel warping/cropping,
page deletion, colour conversion, input other than U8 gray, guaranteed
calibrated probabilities, real-scan calibration.

## 2. Sample matrix (synthetic; no real photographs/scans available)

All samples are self-authored synthetic inputs; no annotated real
photographed or scanned corpus is included, and no accuracy claim is made on
real scans. Legacy crop/Otsu vectors and the 384×288 curved-grid dewarp vector
are covered by the test fixtures.

| Sample family | Where exercised | Expected / tolerance (thresholds in THRESHOLDS.md) |
|---|---|---|
| Tilted parallel lines (−3°, 0°, +2°, 3°) | `test_doc.c`, `test_confidence.c` | `FOUND`, baseline within 0.5°, correction = −baseline; blank/low-contrast/<32-ink → `NONE`; pseudo-random speckle → `LOW_CONFIDENCE`. |
| Bright page on dark background with "text" | `test_doc.c`, `test_confidence.c` | Document quad `FOUND`, corners within 2.0 px of the drawn page; blank/uniform never `FOUND`; frame-like near-full image `LOW_CONFIDENCE`. |
| Wobbly page / clean page | `test_confidence.c` | Wobbly `FOUND` with confidence <1; raising `min_confidence` → `LOW_CONFIDENCE` with corners kept as data; clean page bounded confidence. |
| Two-page gutter (dark columns 44..48) | `test_doc.c` | `split_x` in [43,49], `FOUND`; white → not `FOUND`. |
| Blank white / text bars / noise 120..130 / 220 dark pixels (3.18%) | `test_doc.c`, `test_confidence.c` | White → `FOUND, is_blank=1, conf=1`; text bars → `FOUND, is_blank=0`; moderate low contrast → `LOW_CONFIDENCE, is_blank=0`; noisy blank within noise band → blank; sparse-ink page → `FOUND, is_blank=0` (or `LOW` at higher threshold), never `is_blank=1`. |
| 5-px black border frame | `test_doc.c` | Widths 4..6 px each side, `FOUND`; white → zero widths. |
| Sharp checkerboard vs smooth ramp | `test_doc.c` | Sharp mean gradient > 4× smooth; `min_mean_gradient=0.01` gate. |
| Gradient illumination vs flat | `test_doc.c` | bg_min/bg_max/uniformity/shadow expectations; informational. |
| Curved-grid bars, old dy[384] vector | `test_doc.c`, `test_region.c` | Dewarp `FOUND` with shift range >2 px; straight bars not `FOUND`; column_shift zero unless `FOUND`. |
| Binary masks (rect, ring, diagonal pixels, empty) | `test_shape.c` | Exact labels/counts/bbox/holes; contour ordering; RDP/hull exact; Hough line y=12.5, 90°±2°, rho ±2 px, votes ≥6; homography reprojection <1e-6; mask quad corners within 1.5 px. |
| Legacy crop vectors (32×32, 41×37; constants 0/128/200/255) | `test_region.c` | ROI/bytes match old crop policy; 0 → 26×26/edge cases; 128/200/255 → `NONE` (no ink); source unchanged. |
| Confidence boundary samples | `test_confidence.c` | See §3 and THRESHOLDS.md: blank sparse-ink, speckle skew, frame-like quad, min_confidence/ROI/zero-ROI boundaries. |
| Micro/step/extreme edge samples | `test_edges.c` | Sobel/Scharr step 0.5 / extreme values within 1e-5; constant 0/255 gradient <1e-6; Canny rectangle edges only near boundary. |
| Budget/workspace/cancel/alias samples | `test_core.c` + per suite | Over-budget `RESOURCE_LIMIT` before allocation; too-small workspace `WORKSPACE`; pre-start cancel `CANCELLED`; in-place `ALIAS`; outputs untouched on preflight, zeroed after start; source byte-identical. |

Check counts at the current HEAD: core 27, edges 344, shape 74, doc 67,
region 49, confidence 64 = **625 checks**, 6 CTest suites.

## 3. Error/tolerance matrix (summary; full codes in ERROR-MATRIX.md)

| Condition | Status / diagnostic | Outputs / source |
|---|---|---|
| Invalid params/result/view; bad `struct_size` | `QWV_ERR_INVALID_ARGUMENT` (`QWV_DIAG_INVALID_ARGUMENT`/`PARAM`/`VIEW`) | untouched before start; source unchanged. |
| Non-U8-gray source (wrong type/channels/alpha) | `QWV_ERR_UNSUPPORTED` (`QWV_DIAG_UNSUPPORTED`) | untouched. |
| Budget/workspace/overflow | `QWV_ERR_RESOURCE_LIMIT` (`BUDGET`/`OVERFLOW`) | before allocation/writes; untouched. |
| Caller workspace too small/missing | `QWV_ERR_WORKSPACE` | untouched. |
| In-place/alias (src/dst/labels/mask overlap) | `QWV_ERR_ALIAS` | untouched. |
| Capacity too small for caller arrays | `QWV_ERR_RESOURCE_LIMIT` / `QWV_DIAG_CAPACITY` | untouched. |
| Non-finite F32 inputs/outputs | `QWV_ERR_NONFINITE` | untouched/pre-start; zeroed after start. |
| Allocation failure | `QWV_ERR_OUT_OF_MEMORY` (`ALLOC`) | untouched/zeroed per preflight/start rule. |
| Cancellation before start / after start | `QWV_ERR_CANCELLED` (`CANCELLED`) | pre-start untouched; post-start zeroed; never success; retriable. |
| Internal invariant failure | `QWV_ERR_INTERNAL` (`INTERNAL`) | zeroed; no success. |
| Detection not found / low confidence | **not an error**: `QWV_OK` with `state=NONE`/`LOW_CONFIDENCE` | data only; consumers must not apply; source unchanged. |

Error bounds: exact vectors are integer/exact-copy; F32 sRGB transfer tests
allow 2e-6; F32 bilinear/composite hand vectors allow 1e-6; skew baseline
tolerance 0.5°; document-quad corner tolerance 2.0 px; mask-quad 1.5 px;
homography reprojection 1e-6.  Confidence is a heuristic, not a calibrated
probability.

## 4. Validation status

The included CTest suites exercise synthetic inputs and documented boundary
cases. They cover known angles, page quads, curved dewarp fields, gutter
splits, blank/contrast cases, shape operations, confidence boundaries and
failure-atomicity rules. Detection and pixel correction are separate:
Vision returns data only, and a consumer must require
`state == QWV_DETECTION_FOUND` before applying geometry.

No annotated real photographed or scanned corpus is part of this release,
so accuracy on real scans is not claimed. A truly isolated held-out
validation set is also outside this release. Real captured pages remain an
explicit validation gap; see [LIMITS-AND-GAPS.md](LIMITS-AND-GAPS.md).

## 5. Change control

Any capability, default threshold, confidence formula or error-code change
must update this matrix, `ERROR-MATRIX.md`, `THRESHOLDS.md`, `API.md`, the
header contract and the affected tests, and be re-validated by the
independent reviewer.
