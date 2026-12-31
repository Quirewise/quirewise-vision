# quirewise-vision

Document-independent image analysis and detection for Quirewise in ISO C11.

- **Version** 0.1.0 · **ABI** 1 · **License** Apache-2.0
- **Public header** `include/quirewise/vision/vision.h` (the only installed header)
- **CMake package** `QuirewiseVision` / target `Quirewise::Vision`
- **Dependencies** installed public `QuirewiseImgproc` 0.1 (and its public Pixel/Geometry/Color dependencies), libc/libm. No Image, PDF, SDK, Vision or codec dependency; no Image/ImgProc private headers.
- **Libraries** static `libquirewise_vision.a` and shared `quirewise_vision`.

Vision takes a caller-owned `QwiView` (ImgProc public type) containing U8 gray samples (one channel, alpha NONE, arbitrary stride, dimensions 1..32768), and returns plain data in the A1 display coordinate system: pixel `(i,j)` has centre `(i+0.5,j+0.5)`, origin top-left, x right, y down. Vision **never modifies the source**, never creates a document or page, and has no pixel rectification API. Low-confidence/absent detections are data only: consumers must require `QWV_DETECTION_FOUND` before applying anything; Vision never deletes a page. Detection and correction are separate: Vision outputs angles, corners, homography parameters and a vertical deformation field; pixel warping/cropping belongs to ImgProc and orchestration to Image/PDF.

## Build, test, install

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON \
  -DCMAKE_PREFIX_PATH=/prefix/with/installed/ImgtProc-and-dependencies
cmake --build build
ctest --test-dir build --output-on-failure
cmake --install build --prefix /some/empty/prefix
```

`QUIREWISE_VISION_BUILD_SHARED=ON` builds the shared library. Installed consumers use `find_package(QuirewiseVision 0.1 CONFIG REQUIRED)` and link `Quirewise::Vision`. `examples/c_consumer` and `examples/cpp_consumer` are empty-directory installed-package consumers (C11 and C++17).

## API groups

| Group | Public entry points |
|---|---|
| Gradients/edges | `qwv_sobel`, `qwv_scharr`, `qwv_canny` |
| Regions/shapes | `qwv_connected_components`, `qwv_find_contours`, `qwv_approximate_polygon`, `qwv_convex_hull`, `qwv_bounding_rect`, `qwv_detect_lines`, `qwv_find_quad`, `qwv_homography_solve`, `qwv_quad_homography` |
| Document analysis | `qwv_detect_document_quad`, `qwv_estimate_skew`, `qwv_detect_split`, `qwv_detect_blank`, `qwv_detect_black_border`, `qwv_assess_sharpness`, `qwv_assess_illumination`, `qwv_estimate_dewarp` |
| Core | version/ABI/name/diagnostic helpers, `qwv_*_params_init`, `qwv_workspace_required` |

The two version helpers use the distinct symbols `qwvis_version_string` and
`qwvis_abi_version`, so Vision can be linked in the same process as the PDF
SDK's `qwv_*` library without duplicate symbols. All other public Vision
symbols keep the `qwv_` prefix.

Full types, formulas, coordinate/sorting conventions and limitations are the normative contract in [include/quirewise/vision/vision.h](../include/quirewise/vision/vision.h) and [docs/API.md](docs/API.md); default thresholds, confidence formulas and the mandatory "apply only on FOUND" gate for Image/PDF scan pipelines are in [docs/THRESHOLDS.md](docs/THRESHOLDS.md); capability/sample/error matrices are in [docs/CAPABILITY-MATRIX.md](docs/CAPABILITY-MATRIX.md) and [docs/ERROR-MATRIX.md](docs/ERROR-MATRIX.md); limits/gaps are in [docs/LIMITS-AND-GAPS.md](docs/LIMITS-AND-GAPS.md).

## Reuse and boundaries

- ImgProc public `qwimg_filter_convolve` is used for Sobel/Scharr kernels (vision constructs the 3x3 kernels; bias 0.5 maps signed normalized derivatives, then Vision subtracts 0.5).
- ImgProc public `qwimg_filter_gaussian` is used for Canny pre-blur; Vision owns non-maximum suppression and 8-connected hysteresis. Canny thresholds use the same normalized gradient magnitude units as Sobel.
- ImgProc public `qwimg_threshold` (OTSU/FIXED) supplies binary masks; Vision never implements an Otsu selection kernel. ImgProc `qwimg_enhance_histogram` supplies histogram statistics for contrast/blank/border/illumination/skew threshold heuristics. `qwimg_scale` supplies nearest analysis downsampling for skew.
- The minimal local four-point homography solver (`qwv_homography_solve`) is the only Geometry ownership gap; it is used for quad/perspective parameters and reprojection, not as a general matrix library.
- No ImgProc/Geometry/Pixel kernel or private header is copied.

## Resource, diagnostics, cancellation

Vision reuses `QwiOptions` (budgets, optional 8-byte-aligned caller workspace, optional allocator, borrowed nonzero-cancel callback). Defaults follow ImgProc: `max_pixels` 20,000,000; `max_bytes` 8*max_pixels; `max_workspace_bytes` 16 MiB. `qwv_workspace_required` returns Vision's required scratch (a layout-safe upper bound, including alignment/layout slack and, for document quad, reserved nested ImgProc threshold scratch) without allocating. `max_bytes` bounds source active bytes + required workspace; caller-owned result arrays are not charged. Internal scratch is always released before return; a provided workspace is never freed. Validation/budget/capacity/overlap/pre-start cancellation failures leave caller outputs untouched; post-start errors/cancellation zero the outputs that were begun and never report success. Source bytes are never written.

`QwvDiagnostic` records status, Vision operation/stage code, offset/value/limit, required bytes, loss flags (`QUANTIZATION`, `THRESHOLD`, `DOWNSAMPLE`, `APPROXIMATION`) and static detail. Detection state is `NONE`/`LOW_CONFIDENCE`/`FOUND`; low confidence is not an error. Invalid/aligned failure outputs are covered by tests.

## Tests and limitations

CTest suites: core (contract/workspace/budget/cancel), edges (signed Sobel/Scharr step/extreme, Canny locality), shape (4/8 CC and holes, contours, RDP, hull, bbox, Hough, homography, quads), document (known skew, split gutter, blank/low-contrast, black border, sharpness, illumination, curved dewarp field, document quad, source immutability), region (legacy crop ROI/bytes incl. constant 0/128/200/255 and Otsu fallback guard), confidence (strict LOW_CONFIDENCE and no-apply boundaries for skew/quad/blank/content region, including pseudo-random speckle skew, frame-like quad, sparse-ink blank and zero-ROI crop). A truly isolated held-out test set was not part of this release and remains an open validation gap.

Known limits: no annotated real photographed or scanned corpus is included, so accuracy on real scans is not claimed; MSVC, clang, sanitizer and 32-bit builds are outside this release's test matrix; no formal performance thresholds are claimed; contours return outer contours only (holes reported by CC); Hough is infinite-line voting (no segment grouping); skew/Canny/quad values depend on documented thresholds and parameters. See [docs/LIMITS-AND-GAPS.md](docs/LIMITS-AND-GAPS.md).

## License

Quirewise Vision is licensed under [Apache-2.0](LICENSE). See
[NOTICE](NOTICE).
