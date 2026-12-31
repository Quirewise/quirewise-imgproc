# Quirewise ImgProc capability, sample and error matrix

Version 0.1.0, ABI 1. This matrix records what `quirewise-imgproc`
(`qwimg_*`) provides to Image, Vision and PDF, the sample/error tolerances it
guarantees, and its failure contract. Normative contract:
`include/quirewise/imgproc/imgproc.h` + [API.md](API.md); limits/gaps:
[LIMITS-AND-GAPS.md](LIMITS-AND-GAPS.md); README carries the per-operation
applicability and numeric tables.

Ownership: ImgProc owns geometry, filters, enhancement, thresholding,
morphology, compositing/region replacement and the append-only U8 scan
helpers.  It delegates U8 crop/rotate90/scale/affine/pyramid/composite-over
and masked/feathered compositing math to the public Pixel package, and
uses Color's public sRGB transfer functions; it never reimplements those
kernels or parses ICC profiles.  Output views and buffers are caller-owned;
a borrowed workspace or the internal allocator supplies only scratch, which
is always released before return.

## 1. Capability matrix

Sample model: `QWI_TYPE_U8` (0..255), `QWI_TYPE_U16` (0..65535),
`QWI_TYPE_F32` (finite [0,1]).  Channels 1 (gray), 3 (RGB) or 4 (RGBA;
alpha `STRAIGHT` or `PREMULTIPLIED`); interleaved single-plane views only.
No operation silently converts a deeper sample to 8-bit.

| Group | APIs | Status / notes | Consumers |
|---|---|---|---|
| Geometry | `qwimg_crop`, `qwimg_flip`, `qwimg_rotate90`, `qwimg_rotate`, `qwimg_scale`, `qwimg_affine`, `qwimg_perspective`, `qwimg_remap`, `qwimg_thumbnail_pyramid`, `qwimg_pyramid_plan`, `qwimg_scale_size`, `qwimg_homography_inverse` | U8/U16/F32; exact copies for crop/flip/rotate90/nearest; U8 rotate/scale/affine/pyramid delegate to Pixel; perspective/remap use the generic sampler; U16/F32 AREA sampling unsupported. | Image, PDF, Vision (analysis downscale), SDK |
| Filters | `qwimg_filter_convolve`, `_box`, `_gaussian`, `_median`, `_bilateral`, `_sharpen`, `_laplacian` | U8/U16/F32, all stored channels filtered; premultiplied colour clamped to alpha; ZERO/CLAMP/REFLECT borders. | Image, Vision (Sobel/Scharr kernels, Gaussian blur) |
| Enhancement | `qwimg_enhance_brightness`, `_contrast`, `_gamma`, `_histogram`, `_equalize`, `_clahe`, `_illumination` | Brightness/contrast/gamma/histogram/illumination support U8/U16/F32; equalize/CLAHE U8/U16 (F32 unsupported); alpha copied, premul colour clamped; illumination uses Color sRGB transfer; premul RGBA illumination unsupported. | Image, Vision (threshold/histogram heuristics) |
| Threshold / morphology | `qwimg_threshold` (FIXED/OTSU/ADAPTIVE mean), `qwimg_morphology` | U8/U16/F32; scalar is gray value or BT.601 luma of colour; output 0/max; alpha copied; Otsu fixed-bin selection; constant image yields empty foreground. | Vision (masks), Image |
| Compositing / region | `qwimg_composite_over`, `_masked`, `_feather`, `qwimg_region_replace` | U8 (Pixel exact formulas), U16/F32 native normalized doubles; same type/channels/alpha as source; straight/premul preserved; masks exclude alpha; region replace lossless, unselected samples untouched. | Image (scan preview / masked edits), PDF |
| Scan helpers (append-only, U8 gray) | `qwimg_flatten_illumination`, `qwimg_scan_rotate_u8` + `qwimg_scan_rotate_bounds`, `qwimg_scan_perspective_u8`, `qwimg_scan_remap_columns_u8` (params initialisers included) | Illumination flatten (tiled), arbitrary-angle scan rotation (symmetric finite-angle bounds; 90/270 transpose paths blocked where required), perspective rectification and column remap for dewarp fields; old-vector parity pinned in tests. | Image and PDF scan workflows |
| Core / budgets | version/ABI/status/diagnostic names, `qwimg_view_init`, `qwimg_view_is_valid`, `qwimg_view_subview`, `qwimg_rect_is_valid`, `qwimg_options_init`, `qwimg_diagnostic_init`, `qwimg_workspace_required` | `QwiOptions` budgets/workspace/allocator/cancel; diagnostics with loss flags; see failure matrix below. | All consumers |

Explicitly not provided: ICC parsing/conversion, Lab/XYZ kernels, arbitrary
power-law gamma, channel swizzles/archetype conversion, planar views,
F32 equalization/CLAHE, premultiplied RGBA illumination, non-affine U8 AREA,
native-precision document edit/write-back (Image/PDF layers), Linux/MSVC/
sanitizer evidence in the current round.

## 2. Sample and tolerance matrix

All inputs are synthetic/hand-generated or frozen old-flow vectors; the
environment contains no real photographed/scanned corpus (external blocker
for scan accuracy, documented with Vision). Test counts below are from
the current input-lock build (7 suites, **3,905 checks**, all passing).

| Sample family | Where | Expectation / tolerance |
|---|---|---|
| Hand-computed geometry vectors (crop/flip/rotate90, rotations, scale, affine, perspective, remap, pyramid, homography inverse) | `quirewise_imgproc_geom_test` (2344 checks) | Exact copies/nearest integers; hand vectors exact; affine-equivalent U8 perspective/remap byte-equal to Pixel; four-rotation restoration; tile-with-halo; F32 fractional vectors 1e-6. |
| Filter kernels and borders | `quirewise_imgproc_filter_test` (165 checks) | Double accumulation, clamp [0,1], ZERO/CLAMP/REFLECT hand vectors; Gaussian normalized; median middle value; bilateral per-channel; premultiplied clamp. |
| Enhancement (brightness/contrast/gamma/histogram/equalize/CLAHE/illumination) | `quirewise_imgproc_enhance_test` (148 checks) | Hand vectors with round-half-up; constant-image invariants; sRGB transfer tests 2e-6; alpha copied; histograms exclude alpha. |
| Threshold/morphology | `quirewise_imgproc_binary_test` (162 checks) | Strict `>` comparison; fixed/mean/Otsu behaviour; output 0/max; alpha copied; colour uses BT.601 luma; ZERO border. |
| Compositing / region replacement | `quirewise_imgproc_composite_test` (148 checks) | U8 exact Pixel formula parity; U16/F32 1e-6 hand vectors; fully transparent source leaves destination bit-exact; masks/feather; region replace unselected samples untouched. |
| Scan helpers / old vectors | `quirewise_imgproc_scan_test` (836 checks) | `flatten` old-vector parity; rotate bounds and old-equality in the old-success domain; `scan_rotate_u8` 90/270 and general angles; perspective/remap vectors; curved dewarp remap with frozen old `dy[384]` (input-buffer hash pinned). |
| Contract/budget/workspace/cancel/alias | `quirewise_imgproc_core_test` (102 checks) | Preflight errors leave output untouched; post-start errors/cancel zero output; workspace requirement reported; alias rejected; source unchanged; loss flags. |

Known error bounds: U8/U16 fractional operations are deterministic per build
and input with round-half-up; exact integer/copy/nearest paths are
platform-independent.  F32 sRGB transfer tests allow 2e-6; F32 bilinear /
composite hand vectors allow 1e-6.  Cross-compiler bit-exactness of
fractional double paths is not claimed.

## 3. Error and failure matrix

Status codes (`QwiStatus`; all failures negative, success = 0):

| Code | Value | Conditions |
|---|---|---|
| `QWI_OK` | 0 | Success; loss flags/clipped counts reported in diagnostic. |
| `QWI_ERR_INVALID_ARGUMENT` | -1 | NULL required views/params/out; invalid view (type/channels/alpha/stride/size/overflow); bad `struct_size`; parameter/ROI/kernel/mask/level invalid; query misuse; non-finite prohibited inputs mapped per operation. |
| `QWI_ERR_OUT_OF_MEMORY` | -2 | Scratch/internal allocation failure (caller workspace not used or too small returns `WORKSPACE`). |
| `QWI_ERR_UNSUPPORTED` | -5 | Unsupported sample-type/operation combination (e.g. U16/F32 AREA; F32 equalize/CLAHE; premultiplied RGBA illumination; non-U8 scan helpers; unsupported morphology/alpha cases). |
| `QWI_ERR_NONFINITE` | -6 | Non-finite F32 inputs detected in pre-scan, or non-finite mapped coordinates/results. |
| `QWI_ERR_RESOURCE_LIMIT` | -11 | `max_pixels` (default 20,000,000), `max_bytes` (default 8×`max_pixels`) for source+dst+required workspace, `max_workspace_bytes` (default 16 MiB) exceeded — checked before allocation/writes; size/offset overflow. |
| `QWI_ERR_CANCELLED` | -12 | Cancel callback nonzero before processing (outputs untouched) or during work (outputs begun zeroed). |
| `QWI_ERR_INTERNAL` | -14 | Internal invariant/delegated-call failure. |
| `QWI_ERR_WORKSPACE` | -15 | Caller workspace missing or smaller than `qwimg_workspace_required` (requirement in diagnostic). |
| `QWI_ERR_ALIAS` | -16 | Source and destination (or mask/labels/levels/workspace arrays) overlap where in-place is not supported. |
| `QWI_ERR_OVERFLOW` | -17 | Arithmetic/offset overflow detected outside the budget path. |

Diagnostic codes: `QWI_DIAG_NONE`, `_INVALID_ARGUMENT`, `_VIEW`, `_TYPE`,
`_CHANNELS`, `_ALPHA`, `_STRIDE`, `_SIZE`, `_OVERFLOW`, `_ALIAS`, `_ROI`,
`_PARAM`, `_NONFINITE`, `_UNSUPPORTED`, `_BUDGET`, `_WORKSPACE`,
`_CANCELLED`, `_ALLOC`, `_INTERNAL`, `_LOSS`.  Success reports
`loss_flags` (`QUANTIZATION`, `CLIP`, `INTERPOLATION`, `THRESHOLD`,
`ALPHA`, `PREMUL_CLAMP`) and `clipped_samples` on native paths.

Failure-output semantics and ordering:

1. Preflight failures (view/parameter validation, unsupported combination,
   budget, overlap/alias, missing/too-small workspace, allocation failure,
   non-finite pre-scan, cancellation before processing) leave the
   destination (and histogram bins) untouched.
2. Once processing starts, any non-OK result (cancel, delegated allocation
   failure, non-finite mapped coordinate, internal failure) zeroes the
   destination view before returning and never reports success.
3. The source is never modified; caller outputs are caller-owned; scratch is
   released on both success and failure.
4. Cancellation is a borrowed `int (*)(void*)`; nonzero cancels; polled
   before processing and at least once per output row/tile (delegated Pixel
   calls poll per row).  Cancelled calls may be retried.
5. No global mutable state; independent calls on independent views may run
   concurrently; a view must not be read by one call and written by another.
6. Diagnostics are structured (`status`, `code`, `operation`, offset/value/
   limit, `required_bytes`, `loss_flags`, detail) and filled on failure;
   `QwiOptions`/`QwiDiagnostic` `struct_size` must be 0 or `sizeof`.

## 4. Integration and ownership boundaries

- **Vision** depends on ImgProc public APIs only: convolution (Sobel/Scharr
  kernels), Gaussian blur (Canny pre-blur), histogram, threshold masks,
  nearest downscale and scale/rotate helpers for analysis; scan flatten and
  perspective/remap are applied by Image/PDF after Vision returns geometry.
- **Image** owns orchestration, previews, undo/snapshots, document state and
  scan sequence; ImgProc owns pixel operations and U8 scan helpers; Vision
  owns detection.
- **PDF**: embedded-image rewrite, page rotation, scan deskew and reframe
  consume public ImgProc/Image/PDF APIs. The U8 scan helpers and compositing
  here are U8/storage-sample based; callers convert or select inputs through
  their public colour and image layers.
- Vision provides detection and geometry; Image and PDF apply pixel
  operations through ImgProc and Image public APIs. Real photographed and
  scanned corpora remain an external validation gap.

## 5. Change control

Changes to ownership, supported sample/alpha combinations, numeric
rounding, limits or failure-output semantics must update this matrix,
`docs/API.md`, `docs/LIMITS-AND-GAPS.md`, README, the header contract and
affected tests, and be re-validated by the independent reviewer.
