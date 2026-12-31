# Changelog

## 0.1.0 - confidence boundaries and safety fixes

- Before the first public release, renamed the public version helpers to
  `qwvis_version_string` and `qwvis_abi_version` so Vision can coexist in one
  link unit with the PDF SDK's `qwv_*` library. ABI 1, the other 41 public
  symbols and all behavior are unchanged.
- Added `docs/CAPABILITY-MATRIX.md` (capability matrix, synthetic sample
  matrix, error/tolerance matrix, validation status and the real-capture
  validation gap) and `docs/ERROR-MATRIX.md` (status codes, diagnostics,
  per-family failure conditions, failure-output semantics and caller
  actions). Documentation only; API/ABI unchanged.
- Blank detection safety fix: when p5/p95 report no contrast, pixels
  clearly below the noise band (`<= p95 - noise_contrast`) are now counted
  as sparse ink and go through the dark-fraction/confidence policy instead
  of being returned immediately as `FOUND/is_blank=1`.  A synthetic page
  with 3.2% dark pixels that was previously a high-confidence blank is now
  `FOUND, is_blank=0` (or `LOW_CONFIDENCE, is_blank=0` with a higher
  `min_confidence`); noisy/clean blank pages are unchanged.
- Skew confidence safety fix: a structure gate requires the projection peak
  to exceed the coarse-sweep mean score by 15%, otherwise confidence is
  damped by 0.25.  Pseudo-random speckle (previously `FOUND` at confidence
  ~0.42 with arbitrary angles) is now `LOW_CONFIDENCE` (~0.10) and only
  becomes `FOUND` when the caller explicitly lowers `min_confidence`.
- Added `tests/test_confidence.c` / `quirewise_vision_confidence_test`:
  strict `LOW_CONFIDENCE` and "no credible result is never applied"
  boundaries for skew, document quad, blank and content-region/crop, plus
  source-immutability checks.
- Added [docs/THRESHOLDS.md](docs/THRESHOLDS.md): default thresholds,
  confidence formulas, frame-like/blank/sparse-ink rules, the mandatory
  apply-only-on-FOUND gate and worked boundary examples for Image/PDF scan
  pipelines.  Public API/ABI unchanged.

## 0.1.0 - content region

- Updated ImgProc dependency calls and documentation to the renamed
  `qwimg_*` public C functions (ImgProc `0.1.0`, ABI 1).  Vision's own
  `qwv_*` API, ABI and behaviour are unchanged.
- Added `qwv_detect_content_region` (+ `QwvContentRegionParams/Result`,
  `qwv_content_region_params_init`, `QWV_OP_DETECT_CONTENT_REGION`) with
  legacy crop ROI parity, constant-page Otsu fallback guard, border peel,
  padding/min-size policy, budget/workspace/cancel/failure rules, and
  `quirewise_vision_region_test` (old crop vectors + constant 0/128/200/255).
- Existing operations and their defaults remain unchanged.
## 0.1.0

First independent release of `quirewise-vision`, ABI 1, package
`QuirewiseVision` (`Quirewise::Vision`), public header
`include/quirewise/vision/vision.h`.

### Added

- U8-gray `QwiView` input contract (ImgProc public types), A1 display
  coordinates, read-only source, caller-owned result arrays, `QwvDiagnostic`,
  `QwvDetectionState`, `QwvOperation`, parameter initialisers and
  `qwv_workspace_required`, reusing `QwiOptions` budgets/workspace/allocator/
  cancellation.
- Sobel/Scharr signed normalized derivatives through ImgProc
  `qwimg_filter_convolve` + bias-0.5 decode; Canny Gaussian blur through ImgProc
  with Vision non-maximum suppression and 8-connected hysteresis.
- Connected components (4/8 adjacency, hole analysis, labels/stats), outer
  contours (clockwise, pixel centres), RDP polygon approximation, convex hull,
  axis-aligned bounding rectangle, Hough lines, mask quad detection, minimal
  four-point homography solve and quad-to-homography helper.
- Document quad from Otsu mask (ImgProc threshold), skew angle estimation
  (baseline/correction), double-page split line, blank-page assessment,
  black-border detection, sharpness and illumination assessment, and
  curved-surface vertical deformation-field estimation (no pixel warping).
- Four CTest suites, installed-package C11/C++17 consumers, offline timing
  tool, English README/API/limits documentation.
