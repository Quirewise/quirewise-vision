# Quirewise Vision error and failure matrix

Version 0.1.0, ABI 1.  Companion to
[CAPABILITY-MATRIX.md](CAPABILITY-MATRIX.md), [THRESHOLDS.md](THRESHOLDS.md)
and `include/quirewise/vision/vision.h`.  Vision reuses ImgProc's
`QwiOptions`/`QwiStatus` codes; aliases (`QWV_*`) exist in `vision.h`.
Every status-returning function returns `QWV_OK` (0) on success and a
negative code on failure.  **Detection state is not an error**:
`QWV_DETECTION_NONE` and `QWV_DETECTION_LOW_CONFIDENCE` are successful
(`QWV_OK`) results that carry data only and must not be applied.

## 1. Status codes

| Code | Value | Meaning in Vision |
|---|---|---|
| `QWV_OK` | 0 | Success (including non-FOUND detections). |
| `QWV_ERR_INVALID_ARGUMENT` | -1 | NULL required output/parameter/view helper misuse; invalid `struct_size`; out-of-range parameter; non-finite parameter where prohibited. |
| `QWV_ERR_OUT_OF_MEMORY` | -2 | Scratch/internal allocation failure. |
| `QWV_ERR_UNSUPPORTED` | -5 | Source is not U8 gray (`channels=1`, `alpha=NONE`), or an operation/sample-type combination the detector does not support. |
| `QWV_ERR_NONFINITE` | -6 | Non-finite coordinate/point/homography input or computed non-finite result where rejected. |
| `QWV_ERR_RESOURCE_LIMIT` | -11 | `max_pixels` / `max_bytes` / `max_workspace_bytes` budget exceeded (before allocation), caller array capacity too small, or size/workspace arithmetic overflow. |
| `QWV_ERR_CANCELLED` | -12 | Nonzero cancel callback before or during work. |
| `QWV_ERR_INTERNAL` | -14 | Internal invariant/allocation fallback failure. |
| `QWV_ERR_WORKSPACE` | -15 | Caller workspace missing/too small (requirement reported in diagnostic). |
| `QWV_ERR_ALIAS` | -16 | Overlapping source/destination/labels/mask/workspace where in-place is unsupported. |
| `QWV_ERR_OVERFLOW` | -17 | Size/offsets overflow detected (also reported as RESOURCE_LIMIT in budget checks). |

## 2. Diagnostic codes (`QwvDiagnostic.code`)

`QWV_DIAG_NONE`, `_INVALID_ARGUMENT`, `_VIEW`, `_PARAM`, `_UNSUPPORTED`,
`_BUDGET`, `_WORKSPACE`, `_ALLOC`, `_CANCELLED`, `_NONFINITE`, `_CAPACITY`,
`_ALIAS`, `_OVERFLOW`, `_INTERNAL`.  Every failure fills status, code,
operation, offset/value/limit/required_bytes/loss_flags/detail where
applicable; success reports operation and `loss_flags`
(`QUANTIZATION`, `THRESHOLD`, `DOWNSAMPLE`, `APPROXIMATION`).  Diagnostic is
optional (NULL accepted) except where an API documents that the caller
supplies it; it never substitutes for the returned status.

## 3. Common failure conditions by API family

All image-detector APIs (`qwv_sobel`, `qwv_scharr`, `qwv_canny`,
`qwv_connected_components`, `qwv_find_contours`, `qwv_detect_lines`,
`qwv_find_quad`, `qwv_detect_document_quad`, `qwv_estimate_skew`,
`qwv_detect_split`, `qwv_detect_blank`, `qwv_detect_black_border`,
`qwv_assess_sharpness`, `qwv_assess_illumination`, `qwv_estimate_dewarp`,
`qwv_detect_content_region`) share:

- `INVALID_ARGUMENT`: NULL required result/params-out; invalid parameter
  range or `struct_size`; invalid options `struct_size`.  (Parameter
  defaults apply when params is NULL; default initialisers are available
  for every params type.)
- `UNSUPPORTED`: source not U8 gray; type/alpha/channel mismatch for output
  views where the API requires same-type buffers (e.g. Canny edges).
- `RESOURCE_LIMIT`: source pixels > `max_pixels`; source+workspace bytes >
  `max_bytes`; required scratch > `max_workspace_bytes`; caller array
  capacity too small (for result arrays, with `QWV_DIAG_CAPACITY`); size
  arithmetic overflow.
- `WORKSPACE`: provided caller workspace smaller than required.
- `ALIAS`: output/overlay arrays/views overlapping the source.
- `CANCELLED`: cancel callback nonzero before work (outputs untouched) or
  during work (outputs begun are zeroed; never success).
- `OUT_OF_MEMORY` / `INTERNAL`: allocation/internal failures.

Shape/point APIs (`qwv_approximate_polygon`, `qwv_convex_hull`,
`qwv_bounding_rect`, `qwv_homography_solve`, `qwv_quad_homography`):

- `INVALID_ARGUMENT` for NULL required pointers, count/params violations,
  bad `struct_size`, wrong query/capacity combination.
- `NONFINITE` for non-finite point coordinates/homography; collinear,
  coincident or singular systems → `INVALID_ARGUMENT`/`NONFINITE` as
  documented by the API.
- `RESOURCE_LIMIT` for capacity too small (query mode returns the required
  count without writes); `WORKSPACE`/`CANCELLED` where the API accepts
  options.

Query helpers: `qwv_diagnostics_init`, `qwv_*_params_init`,
`qwv_workspace_required` — `INVALID_ARGUMENT` for NULL required outputs,
NULL/unknown operation or negative dimensions; `qwv_workspace_required`
reports required bytes without allocating.

Detection-state results: no error for `NONE`/`LOW_CONFIDENCE`.  For
clarity: `qwv_detect_blank` with `LOW_CONFIDENCE` returns `is_blank=0`;
`qwv_detect_content_region` with `NONE` returns a zero ROI; `qwv_estimate_skew`
with `NONE` returns zero confidence/angles; `qwv_find_quad` /
`qwv_detect_document_quad` with `LOW_CONFIDENCE` return the candidate
corners/homography as data only; `qwv_estimate_dewarp` zeroes
`column_shift` unless `FOUND`.

## 4. Failure-output semantics and ordering

1. **Preflight** (view/parameter validation, type support, budget,
   workspace, alias, capacity, non-finite pre-scan, pre-start cancel): the
   call fails before writing any caller output; result arrays/views remain
   untouched; the source is never modified.
2. **After processing starts**: any non-OK result (including cancellation,
   allocation failure in a delegated call, non-finite mapped coordinate)
   zeroes the output(s) already begun and never reports success.  A caller
   must not publish partial outputs.
3. Source bytes are read-only on every path (success, LOW/NONE, error,
   cancellation).
4. Preflight failures are checked before allocation/work where possible;
   budget failures return `RESOURCE_LIMIT` before allocation; caller
   workspace requirements are reported in the diagnostic.
5. Cancelled/failed calls may be retried by the caller; no global state is
   retained between calls.  Independent calls on independent views may run
   concurrently; a view must not be read by one call and written by another.

## 5. Failure → caller action (Image/PDF scan chains)

| Result | Action |
|---|---|
| `status != QWV_OK` | keep original; map `RESOURCE_LIMIT`/`CANCELLED` to retry/backoff or reduced preview; `INVALID_ARGUMENT` indicates caller bug; `UNSUPPORTED` indicates source not U8 gray (convert via ImgProc/Color before Vision); never apply partial data. |
| `status == OK`, `state == FOUND` | eligible to apply after undo snapshot; caller still validates dimension/ROI/physical constraints and records diagnostic/loss flags. |
| `status == OK`, `state == LOW_CONFIDENCE` or `NONE` | not applied; keep original; report state/diagnostic; LOW_CONFIDENCE is not an error; no automatic page deletion. |

## 6. Tests

`quirewise_vision_core_test` covers contract/workspace/budget/cancel/alias
paths; each detector suite covers its parameter, budget, workspace,
cancellation, capacity and source-immutability failures; the confidence
boundary suite (`tests/test_confidence.c`) covers non-FOUND states and
"data only" invariants.  See `CAPABILITY-MATRIX.md` §2 for the sample and
tolerance matrix and `THRESHOLDS.md` for the apply gate.
