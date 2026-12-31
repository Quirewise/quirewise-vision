# Vision thresholds, confidence and the apply gate

Version 0.1.0 (ABI 1).  This file is the reference for Image and PDF scan
pipelines that consume `quirewise-vision` detection results.  It documents
the default thresholds, the confidence formulas and the exact boundary
between "data" and "may be applied".  Values are the frozen defaults of
`include/quirewise/vision/vision.h`; the behavioural tests are in
`tests/test_confidence.c` (skew/quad/blank/content-region boundaries) and
`tests/test_doc.c` (geometry and detections).

**Evidence status:** all calibration below is synthetic and self-authored.
No annotated real photographed or scanned corpus is included in this
release; confidence values are heuristic scores, not calibrated
probabilities. Real-scan thresholds remain unverified.

## 1. Apply gate (mandatory for every consumer)

A detection is *data only* unless `state == QWV_DETECTION_FOUND`.

```
status = qwv_<detector>(src, params, &r, options, &diagnostic);
if (status != QWV_OK) {
    /* error, cancellation or budget failure: keep the original, no apply */
} else if (r.state == QWV_DETECTION_FOUND) {
    /* snapshot for undo, then apply via ImgProc / PDF / Image */
} else {
    /* QWV_DETECTION_LOW_CONFIDENCE or QWV_DETECTION_NONE:
     * keep the original untouched; report the state; do not rotate, crop,
     * split, warp or delete a page.  LOW_CONFIDENCE is not an error. */
}
```

Invariants:

- Vision never modifies the source view and never deletes/splits pages or
  creates documents.  Pixel work is done by ImgProc or by the caller.
- `QWV_DETECTION_LOW_CONFIDENCE` still returns the estimator's data fields
  (angles, corners, fractions, readings) so a caller can display or log
  them, but those fields must not be applied to content.  Only `FOUND` is
  actionable.
- `QWV_DETECTION_NONE` means no usable candidate: no apply data.  For
  content region the ROI is zero when the state is not `FOUND`.
- Image/PDF must create an undo snapshot *before* applying a `FOUND`
  result and must keep the original on `LOW_CONFIDENCE`, `NONE`, error,
  cancellation or budget failure.
- For `qwv_detect_blank`, `is_blank == 1` is only set when the state is
  `FOUND`; a consumer may delete a page only on `FOUND && is_blank == 1`
  and after confirming the page has no other content.

## 2. Skew — `qwv_estimate_skew`

Defaults (`qwv_skew_params_init`): `polarity=AUTO`, `max_dimension=1200`,
`coarse_range_degrees=5.0`, `coarse_step_degrees=0.25`,
`fine_range_degrees=0.25`, `fine_step_degrees=0.05`,
`min_confidence=0.35`.

Order of gates:

1. Histogram percentiles `p5`/`p95` on the (optionally downscaled) gray
   source give `contrast = p95 - p5`.  `contrast < 8.0` (sample units)
   yields `state=NONE`, `confidence=0`, zero angles.  (A page whose ink
   covers less than ~5% of the area can therefore report `NONE`; this is a
   detection limitation and is safe because `NONE` is never applied.)
2. Ink pixels (dark/light/AUTO midpoint mask via ImgProc `qwimg_threshold`)
   `< 32` yields `state=NONE` with `ink_pixels` reported and zero angles.
3. Projection-profile focus over the coarse/fine angle sweep:
   `focus = best_score * hist_size / ink_count^2`,
   `confidence = clamp((focus - 1) / 2, 0, 1)`.
4. Peak-consistency penalty: if `|best_angle| > 0.08°` and
   `best_score < 1.005 * zero_score`, `confidence *= 0.2`.
5. Structure gate: if `best_score < 1.15 * mean(coarse scores over the
   whole sweep)`, `confidence *= 0.25`.  Pseudo-random speckle has a nearly
   flat score profile (peak/mean ≈ 1.00–1.03) and is damped below the
   default threshold instead of being reported as a confident skew.
6. `state = FOUND` iff `confidence >= min_confidence`, else
   `LOW_CONFIDENCE`.  `correction_angle_degrees = -baseline_angle_degrees`;
   both angles are data only unless `FOUND`.  The source is never rotated.

Notes: a clear synthetic text page at 3° yields `confidence` clamped to
1.0; an explicit threshold above the computed confidence turns the same
evidence into `LOW_CONFIDENCE` without changing the data.  Pseudo-random
binary speckle (10% dark pixels) previously produced `FOUND` at
`confidence ≈ 0.42`; gate 5 now yields `LOW_CONFIDENCE` (confidence
≈ 0.10) and only an explicitly lowered `min_confidence` (e.g. 0.0) makes
it `FOUND`.  Tests: `test_skew_confidence_boundary`.

## 3. Page quad — `qwv_detect_document_quad` / `qwv_find_quad`

Defaults (`qwv_quad_params_init`): `polarity=AUTO` (document quad),
`min_confidence=0.35`, `min_area_fraction=0.15`,
`max_line_rms_fraction=0.03` of `max(W,H)`, `min_side_points=8`.

Order of gates:

1. Otsu mask (ImgProc `qwimg_threshold`; Vision never reimplements Otsu)
   for the chosen polarity/auto polarity.
2. Boundary-line fit and four intersections.  Non-finite, out-of-range
   intersections, degenerate lines or too few side points produce
   `NONE`.
3. Area check: `area_fraction < 0.5 * min_area_fraction` yields `NONE`.
4. Confidence: `line_q = 1 - min(1, rms_norm / max_line_rms_fraction)`,
   `area_q = min(1, area_fraction / min_area_fraction)`,
   `confidence = 0.7 * line_q + 0.3 * area_q`.
5. Frame-like guard: when all four corners are within 3 px of the image
   frame and `area_fraction > 0.97`, `confidence *= 0.25` and the state is
   forced to `LOW_CONFIDENCE` regardless of the threshold (the full image
   frame is never a page-crop target).
6. `state = FOUND` iff `confidence >= min_confidence` and the frame-like
   guard does not fire; otherwise `LOW_CONFIDENCE`.
   Corners/homography/rectangle data are returned for `LOW_CONFIDENCE`
   as data only; the source is never warped or cropped.

Notes: a blank/uniform image yields `NONE` (not accepted); a bright page
on a dark background gives `FOUND`; raising `min_confidence` to 1.0 makes
a page with `confidence < 1` become `LOW_CONFIDENCE`; a bright region with
a 1-px dark border on a 240x180 canvas (`area_fraction = 0.971`) is
`LOW_CONFIDENCE` with `confidence = 0.25`.  Tests:
`test_quad_confidence_boundary`.

## 4. Blank page — `qwv_detect_blank`

Defaults (`qwv_blank_params_init`): `noise_contrast=8.0` (sample units),
`min_contrast=20.0`, `max_ink_fraction=0.02`, `min_confidence=0.5`.

Algorithm and states:

1. Histogram `p5`/`p95`; `contrast = p95 - p5`.
2. Near-uniform case (`contrast <= noise_contrast`): pixels inside the
   noise band do not count as ink.  The ink count is the number of pixels
   `<= floor(p95 - noise_contrast)`.  If none exist, the result is
   `FOUND`, `is_blank=1`, `confidence=1.0`, `dark_fraction=0`.
   If such ink exists (sparse ink can cover less than the 5% tail, so
   `p5/p95` alone cannot see it), `dark_fraction` is its fraction and the
   normal confidence rule below applies instead of declaring a blank.
3. Moderate low-contrast case (`noise_contrast < contrast <
   min_contrast`): `LOW_CONFIDENCE`, `is_blank=0`, `confidence=0`.
4. Otherwise `threshold = floor((p5 + p95) / 2)`; `dark_fraction` is the
   fraction of pixels `<= threshold`;
   `confidence = clamp(|dark_fraction - max_ink_fraction| /
   max_ink_fraction, 0, 1)`;
   `state = FOUND` iff `confidence >= min_confidence`, else
   `LOW_CONFIDENCE`.
5. `is_blank = 1` only when `state == FOUND` and `dark_fraction <=
   max_ink_fraction`; otherwise `is_blank = 0`.  A `LOW_CONFIDENCE` page
   is never auto-deleted.

Notes (safety fix 2026-12-31): previously `contrast <= noise_contrast`
returned `FOUND/is_blank=1` immediately, so a page with sparse ink
covering less than 5% of the area (e.g. 3.2% dark pixels, synthetic)
was reported as a high-confidence blank.  Step 2 now classifies that page
as `FOUND, is_blank=0` (220 dark pixels of 96x72 → `dark_fraction ≈
0.0318`, `confidence ≈ 0.59`); raising `min_confidence` to 0.9 turns the
same page into `LOW_CONFIDENCE, is_blank=0`.  Pages with ink within
`max_ink_fraction` (default 2%) still report `is_blank=1` by design; lower
`max_ink_fraction` or raise `min_confidence` if that is too permissive.
Noisy blank pages with contrast within `noise_contrast` remain
`FOUND/is_blank=1`.  Tests: `test_blank_confidence_boundary`.

## 5. Content region / crop precursor — `qwv_detect_content_region`

Defaults (`qwv_content_region_params_init`): `polarity=DARK`,
`border_peel_fraction=0.10` per side, `dark_line_fraction=0.90`,
`padding=0`, `min_width=16`, `min_height=16`,
`min_width_fraction=0.05`, `min_height_fraction=0.05`,
`min_confidence=0.0`.

Behaviour:

1. Otsu mask selection stays in ImgProc; Vision consumes the mask,
   peels full ink rows/columns, finds the ink bounding box, applies
   padding/clamping and the minimum-size policy.
2. No ink, or an ROI below the minimum width/height or fraction, yields
   `state=NONE`, `confidence=0`, zero ROI (`x=y=width=height=0`), and
   `ink_pixels=0`; nothing may be cropped.
3. A policy-valid ROI always has `confidence=1.0` and is `FOUND` when
   `min_confidence <= 1.0`.  Since `min_confidence` is validated to
   `[0, 1]`, `LOW_CONFIDENCE` is unreachable for this detector with valid
   parameters; the safety boundary is `NONE` (no ROI) versus `FOUND`.
   Values outside `[0, 1]` are `INVALID_ARGUMENT` (outputs untouched).
4. Vision never crops pixels or deletes pages; Image/PDF apply the ROI
   only on `FOUND` and only after creating an undo snapshot.

Tests: `test_content_region_boundary`.

## 6. Other detectors (summary)

| Detector | Defaults | FOUND gate |
|---|---|---|
| `qwv_detect_split` | `search_fraction=0.125`, `min_contrast=0.08`, `min_confidence=0.2` | `contrast >= min_contrast && confidence >= min_confidence`; otherwise `LOW_CONFIDENCE` (if `contrast > 0`) or `NONE`. `confidence = contrast/0.35` clamped. |
| `qwv_detect_black_border` | `max_fraction=0.10`, `dark_row_fraction=0.90`, `min_contrast=20.0` | `confidence >= 0.5` (`confidence = contrast/(2*min_contrast)` clamped); widths are data only, no cropping. |
| `qwv_assess_sharpness` | `min_mean_gradient=0.01` | mean gradient `>= min_mean_gradient`. |
| `qwv_assess_illumination` | `tile_size=64`, `shadow_ratio_threshold=0.20` | reports statistics; state `FOUND` for a valid assessment. |
| `qwv_estimate_dewarp` | `band_width=48`, `max_profile_height=1400`, `min_correlation=0.18`, `min_mean_quality=0.30`, `min_valid_fraction=0.60` | `FOUND` only when all quality gates pass and shift range `>= 2*profile_step`; otherwise `LOW_CONFIDENCE`/`NONE`; `column_shift` is zero unless `FOUND`. |

## 7. Change control

Threshold/default/formula changes in `vision.h`/`src/vision_doc.c` must
update this document, `docs/API.md`, `tests/test_confidence.c` (and
affected suites), and be re-validated by an independent review.  Trailing
edge cases (blank sparse-ink, skew noise, quad full-frame) are fixed by
the tests listed above; do not relax them to make a consumer pass.
