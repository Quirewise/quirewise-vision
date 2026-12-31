# Vision limits, gaps and unverified items

This file records the design boundaries that are intentionally not
implemented or not verified in 0.1.0. Unsupported inputs return a negative
status and never degrade silently.

## Design decisions

1. **Four-point homography**: Geometry has no public 4-point solver and
   ImgProc exposes only the inverse. Vision therefore provides the minimal
   local `qwv_homography_solve`/`qwv_quad_homography` solver for quad and
   perspective parameters and reprojection. It is not a general matrix
   library. Degenerate (collinear, coincident or near-singular) inputs are
   rejected. Geometry does not export a four-point homography API.
2. **Otsu/thresholding**: Vision does not reimplement Otsu selection. Document
   quad uses the public `qwimg_threshold` OTSU mask; skew, blank and border
   analysis use `qwimg_enhance_histogram` statistics (contrast, percentiles
   and ink fraction) and a fixed midpoint passed to `qwimg_threshold` where a
   binary mask is needed. ImgProc does not expose a separate threshold-value
   API.
3. **Sobel/Scharr**: constructed 3x3 kernels are applied through ImgProc
   `qwimg_filter_convolve` with bias 0.5 and decoded by subtracting 0.5.
   Kernel normalization (/8 Sobel, /32 Scharr), Gx increasing right and Gy
   increasing down, CLAMP border and the nominal [-0.5,0.5] range are part of
   the contract. For valid U8 normalized samples the maximum unbiased
   response is 0.5, so the bias mapping cannot saturate. Tests cover 0/255
   constant images and step responses.
4. **Input and output model**: U8 gray straight input, read-only source, plain
   data/confidence/state outputs, low confidence never applied, and
   detection/correction separation. Corners are ordered TL, TR, BR, BL.
   Vision does not modify pages, delete pages or apply geometry.

## Recorded public capability gaps

- Geometry: no public four-point homography solve or general 3x3 projective
  transform beyond Vision's local solver.
- ImgProc: no public "return threshold value" API; Vision uses masks and
  histograms as above. There are no dedicated Sobel/Scharr/Canny primitives
  in ImgProc; Vision constructs the kernels and Canny post-processing, while
  convolution, Gaussian blur, thresholding, histogram and scale reuse public
  ImgProc APIs.
- Real photographed/scanned labeled corpus: not included in this release.
  Only self-authored synthetic images with construction-derived labels were
  used; real-scan accuracy is unverified.

## Limits of this release

- Input is U8 gray only (1 channel, alpha NONE); no RGB/RGBA/U16/F32, no
  document I/O, and no file or page model.
- Low-confidence or absent results return data only. Consumers must require
  `state == QWV_DETECTION_FOUND` before applying geometry.
- Contours: outer contours of foreground components only; holes are reported
  by `qwv_connected_components`; contour/result `hole_count` is 0. Points are
  boundary pixel centres.
- Hough returns infinite lines (rho/theta) by accumulator peak voting; no
  segment endpoints, probabilistic sampling, or theta beyond [0,180); default
  step is 1 degree and 1 pixel.
- Quad detection is line-fit boundary scanning of a filled region (largest,
  top-bottom and left-right extents). It assumes a single dominant page-like
  quadrilateral and can return LOW_CONFIDENCE/NONE for frames, blanks,
  complex layouts or very low contrast. Document quad uses the ImgProc Otsu
  mask and supports bright or dark page polarity (AUTO tries both).
- Skew uses projection-profile heuristics, nearest downsampling to a
  configurable maximum dimension and a histogram midpoint threshold. It
  reports baseline and correction angles but never rotates pixels. Confidence
  is a profile-focus heuristic, not a calibrated probability.
- Dewarp estimates a vertical shift field per column from band ink-profile
  correlation, median smoothing and linear detrending. It is not a general
  2D mesh or curved-surface model; horizontal distortion, large curvature or
  no text/ink yields LOW_CONFIDENCE/NONE. Column shifts are zero unless state
  is FOUND.
- Blank detection is histogram contrast/ink-fraction based; low-contrast
  pages return LOW_CONFIDENCE with `is_blank=0` and are never auto-deleted.
  Black-border detection reports peeled full rows/columns only; it does not
  crop.
- Sharpness p95 is a 256-bin histogram estimate, not exact order statistics.
  Illumination tiles use p90 of ImgProc histograms.
- Content region follows the documented crop policy (dark ink by default;
  border peel, ink bounding box, padding and minimum size). It returns a
  pixel ROI only and never crops or deletes. Constant pages use an explicit
  guard matching the documented Otsu fallback. Its confidence is fixed 1.0
  for a valid legacy-policy ROI. No reduced-analysis ROI mapping is defined
  in v1; Image requires full-resolution detection for crop, perspective,
  split and dewarp.
- Skew detection needs enough ink contrast and coverage: a page whose ink
  occupies less than about 5% of the area can report contrast 0 and `NONE`
  (never applied). Sparse-ink pages are not auto-rotated and are not falsely
  reported as FOUND. The FOUND/LOW_CONFIDENCE/NONE gates and worked
  boundaries for skew, quad, blank and content region are in
  [THRESHOLDS.md](THRESHOLDS.md) and exercised by `tests/test_confidence.c`.

## Unverified items

- An annotated real photographed/scanned corpus is not included.
- A truly isolated held-out validation set is not part of this release.
- MSVC, clang, sanitizer and 32-bit builds are outside this release's test
  matrix.
- No formal performance thresholds are claimed.
