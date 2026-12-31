# Quirewise Vision 0.1.0 API contract

Normative declarations and full comments are in
`include/quirewise/vision/vision.h`. This file summarises operation semantics.

## Input, coordinates, ownership

- Input: `QwiView` (ImgProc public header) with `type=QWI_TYPE_U8`,
  `channels=1`, `alpha=QWI_ALPHA_NONE`, valid stride/size, dims 1..32768.
  Source bytes are never modified.
- Display coordinates: pixel `(i,j)` centre `(i+0.5,j+0.5)`, origin top-left,
  x right, y down. Contours are boundary pixel centres; bounding rects and
  quad corners use the same continuous coordinates; pixel regions are
  half-open `[x,x+1) x [y,y+1)`. Preview scale remapping is the caller's
  responsibility; Vision only reports data for the view it received.
- Outputs are caller-owned arrays/structs; Vision retains nothing. Callers
  must not overlap source and output arrays (ALIAS).
- Result state `QWV_DETECTION_NONE`, `QWV_DETECTION_LOW_CONFIDENCE`,
  `QWV_DETECTION_FOUND`. Consumers must require `FOUND` before applying data;
  Vision never modifies source/page and never deletes pages.
- `QwiOptions` (budgets/workspace/allocator/cancel) is reused. Required scratch
  comes from `qwv_workspace_required` (see README); failures/cancel follow the
  preflight-untouched, post-start-zero rule. Source pixels are never written.
- `QwvDiagnostic` is optional; success reports informational loss flags.

## Gradients and edges

- Kernel Gx: Sobel `[-1,0,1;-2,0,2;-1,0,1]` / 8; Scharr
  `[-3,0,3;-10,0,10;-3,0,3]` / 32. Gy is the transpose (positive downward).
  Gx positive when samples increase rightward. Border CLAMP. Values are
  normalized derivatives; for U8, range [-0.5,0.5] (a 0->1 normalized step
  gives +/-0.5; a one-code-per-pixel U8 ramp gives 1/255). Convolution is done
  by ImgProc `qwimg_filter_convolve` on normalized samples with bias 0.5; Vision
  subtracts 0.5. The mapping is exact for U8: maximum unbiased ±0.5 maps to
  [0,1] without saturation. `magnitude = sqrt(gx^2+gy^2)`.
- Canny: Gaussian blur via `qwimg_filter_gaussian` (U8, CLAMP, default radius 1
  sigma 1), Sobel gradients via ImgProc convolution, Vision 4-sector
  non-maximum suppression using clamped neighbours, 8-connected hysteresis.
  Thresholds are in the same normalized magnitude units; low/high must be in
  [0,1], low<=high. Output edges is caller-owned U8 gray same dimensions,
  255/0 at centres. `QWV_LOSS_THRESHOLD|QUANTIZATION`.

## Regions and shapes

- Connected components: binary input (0 background, nonzero foreground);
  foreground adjacency 4 or 8, background/hole adjacency the opposite. Labels
  1..N in scan order, 0 background. Components report label, bbox
  (x,y,width,height), pixel_count, hole_count. A hole is an enclosed
  background component attributed to the first adjacent foreground label in
  scan order. `components` capacity insufficient returns RESOURCE_LIMIT with
  result untouched; labels/components are optional (NULL) for counts.
  Workspace is sufficient for internal labels/bg/queue; canonical tests cover
  diagonal 4/8 behavior, ring holes, empty foreground and capacity failure.
- Contours: outer contour of each foreground component. Output points are
  boundary pixel centres, clockwise in stored top-down coords, starting at the
  topmost then leftmost boundary pixel; closed implicitly, first point not
  repeated. Holes are not separate contours; contour/result hole_count is 0
  (use connected components for holes). Query mode: points==NULL and
  contours==NULL fills counts. Otherwise capacity must cover exact counts.
- RDP: closed (duplicate endpoint) or open polyline; epsilon pixels; output
  keeps endpoints and corners above epsilon. out==NULL queries count.
- Convex hull: monotone chain, collinear interior removed, clockwise in
  top-down coords, start lexicographically smallest point, no repeated first
  point; out==NULL queries count.
- Bounding rect: axis-aligned min/max of finite points.
- Hough lines: binary mask nonzero pixels at centres; rho =
  x*cos(theta)+y*sin(theta), theta [0,180), theta step/rho step from params;
  greedy peak selection with ±2-bin suppression; output normal theta/rho,
  point on line (rho cos, rho sin), direction (-sin, cos), votes. lines
  capacity must be >= max_lines (or lines==NULL count-only). Does not fit
  segments.
- `qwv_find_quad`: binary mask; largest/whole foreground extents per column
  and row (top/bottom/left/right) fitted by trimmed least squares, half-split
  line choice; intersections give TL,TR,BR,BL; validates finite, bounds,
  area, line RMS; result includes canonical-rect-to-source H, rect dims from
  mean edge lengths, confidence, RMS, area fraction. Frame-like or
  low-confidence candidates are never FOUND.
- `qwv_detect_document_quad`: U8 gray; Otsu mask from ImgProc `qwimg_threshold`
  (not Vision), page polarity bright/dark/auto, then same quad logic;
  confidence/state as above. Low-confidence/absent returns data only and never
  modifies source/page.
- `qwv_homography_solve(dst,src,out)`: row-major H[9], H[8]=1, maps dst->src;
  8x8 Gaussian elimination; collinear/coincident/singular => INVALID_ARGUMENT;
  non-finite => NONFINITE. `qwv_quad_homography` maps
  (0,0),(W,0),(W,H),(0,H) to quad corners.

## Document analysis

- `qwv_estimate_skew`: optional nearest downscale (`qwimg_scale`) to
  max_dimension (default 1200); ImgProc histogram gives p5/p95, contrast and
  mean; dark/light/auto ink from fixed midpoint mask via `qwimg_threshold`;
  projection-profile score over coarse (-range..range, default step .25°,
  range 5°) and fine (default ±.25° step .05°) searches. Returns
  baseline_angle_degrees (positive when baselines descend right) and
  correction_angle_degrees = -baseline (ImgProc clockwise rotation to level),
  confidence from profile focus, state FOUND/LOW/NONE. Ink <32, contrast <8
  or blank yields NONE.  A peak-consistency penalty and a structure gate
  (peak must exceed the coarse-sweep mean by 15%) keep pseudo-random
  speckle from being FOUND.  No pixels are rotated.  Defaults and formulas:
  [THRESHOLDS.md](THRESHOLDS.md).
- `qwv_detect_split`: darkest column in central ±search_fraction*width band;
  split_x is continuous boundary x (left [0,split_x), right [split_x,width)).
  Contrast = dark column normalized darkness minus band average; confidence
  = contrast/0.35 clamped; FOUND iff contrast>=min_contrast and
  confidence>=min_confidence. Never splits pixels/pages.
- `qwv_detect_blank`: ImgProc histogram p5/p95. var contrast = p95-p5.
  contrast<=noise_contrast: pixels inside the noise band are not ink; if
  no pixel lies at or below `p95-noise_contrast` the result is
  high-confidence blank (dark_fraction 0, confidence 1); otherwise the
  sparse ink enters the dark-fraction/confidence policy below instead of
  being called blank. noise<contrast<min_contrast => LOW_CONFIDENCE,
  is_blank=0. Otherwise dark fraction below midpoint; confidence =
  |dark_fraction-max_ink_fraction|/max_ink_fraction; state FOUND iff
  >=min_confidence; is_blank only if FOUND and dark<=max_ink_fraction.
  Defaults and worked boundaries: [THRESHOLDS.md](THRESHOLDS.md).
- `qwv_detect_black_border`: histogram contrast must reach min_contrast, then
  ImgProc fixed-midpoint mask; peel full rows/columns from top/bottom/left/
  right while dark fraction >= dark_row_fraction, capped at max_fraction per
  side; confidence=contrast/(2*min_contrast) clamped; state FOUND iff >=0.5.
  Reports widths only, no cropping.
- `qwv_assess_sharpness`: Sobel gradient statistics over immutably read
  source; mean and histogram-estimated p95; state FOUND iff mean >=
  min_mean_gradient; confidence=min(1, mean/(2*min)).
- `qwv_assess_illumination`: tile_size (default 64) subviews; per-tile ImgProc
  histogram p90; reports min/max/mean background, uniformity
  = 1-(max-min)/max, shadow_fraction for tiles below
  shadow_ratio_threshold*max, tile_count. state FOUND.
- `qwv_estimate_dewarp`: band_width (default 48) ink profiles of a fixed
  histogram-midpoint mask; profile rows sampled at step for height<=1400;
  max shift min(48, profile_height/10); Pearson correlation with highest-mass
  reference band; valid if >=min_correlation and (zero shift or improvement
  >=.015); requires valid fraction >= min_valid_fraction, mean quality >=
  min_mean_quality; median smooth over ±2 bands (±1 for <9 bands), remove
  linear trend; profile_step-scaled shifts; vertical shift range must be >=
  2*profile_step else LOW_CONFIDENCE. Output column_shift[x] (zero unless
  FOUND) where remapping source y = y + shift[x]; consumer applies via
  ImgProc, Vision does not warp. band_count/band_width/profile_height/
  mean_quality/min_shift/max_shift reported.

- `qwv_detect_content_region`: legacy-compatible content-region detection
  (old Image crop policy).  Defaults: dark ink, border peel 0.10 per side while
  a row/column is >=0.90 ink, padding 0, min 16 px and 5% of each source
  dimension.  Otsu mask selection stays in ImgProc; Vision consumes the mask,
  handles a constant-page guard matching the old Otsu fallback (all-0 page is
  all ink, brighter constant pages have no ink under dark polarity), peels
  borders, finds the ink bbox, applies padding/clamping (including arbitrary
  padding values), and returns a half-open pixel ROI.  It never crops pixels or
  deletes pages.  State is FOUND/NONE (LOW_CONFIDENCE only if a future
  min_confidence >0 is configured below the fixed valid-policy confidence 1.0);
  a genuinely absent/constant-bright result is NONE.  Workspace is
  width*height + 4096 bytes (plus layout slack) with Otsu nested scratch.
