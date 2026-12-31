# Changelog

## 0.1.0 - scan helpers and public capability matrices

- Added `docs/CAPABILITY-MATRIX.md`: capability, sample/tolerance and
  error/failure matrices, consumer/ownership boundaries, integration notes
  and current test counts (7 suites, 3,905 checks). Documentation only;
  API/ABI unchanged.
- **Breaking symbol rename before publication:** every public C function now
  uses the `qwimg_*` prefix instead of `qwi_*` (for example
  `qwimg_rotate90`, `qwimg_view_init`, `qwimg_status_name`).  This prevents
  duplicate linker symbols when ImgProc is statically linked with the Image
  SDK or other Quirewise libraries (`qwi_abi_version`, `qwi_crop`,
  `qwi_rotate`, `qwi_scale`, `qwi_status_name`, `qwi_version_string` before
  the rename).  Signatures, behaviour, public types/enums, package version
  `0.1.0` and ABI version 1 are unchanged. This is the first public release,
  so no compatibility aliases are provided for the earlier pre-release names.
- Sped up `qwimg_rotate90` with dedicated 90/180/270 row kernels dispatched
  once per row by pixel width (1/2/3/4/6/8/12/16 bytes), replacing the
  per-pixel generic copy call; 90/270 also use a blocked transpose so
  gathered source columns and destination rows stay cache-resident.  Direct
  kernel benchmarks (median of three alternating rounds, 512/1024/2048
  square RGBA32) are 8.0-13.6x faster for 90/270 degrees and 7.7-12.3x
  faster for 180 degrees than the previous implementation; every supported
  pixel width is at least 1.4x faster at 512.  Results, arbitrary-integer
  modulo-4 turns, four-turn identity, padding, budgets, cancellation and
  error behaviour are unchanged.  The geometry test now covers all nine
  type/channel/alpha combinations, padded strides, four-turn identity,
  `INT_MIN`, pre-start/mid-run cancellation, budgets, wrong dimensions and
  overlap rejection.
- Reduced flatten-illumination and column-remap overhead without changing
  results: flatten now iterates tile columns directly and uses exact reciprocal
  division for its bounded integer interpolation/normalization; bilinear
  column remap has a vertical-only fast path for both pixel-index and
  continuous coordinates (integer output x has zero horizontal interpolation
  weight).  Old vectors remain byte-identical; the 512x512 flatten and
  240x180 column-remap repeated Windows measurements are below the old helper
  reference and within the 2x soft observation bound.
- Added `qwimg_flatten_illumination` (+ params init, `QWI_OP_SCAN_FLATTEN_ILLUMINATION`)
  with legacy-compatible tiled p90 illumination flattening, exact default old
  vectors, caller workspace/allocator/options and U8-gray validation.
- Added `qwimg_scan_rotate_params_init`, `qwimg_scan_rotate_bounds`,
  `qwimg_scan_rotate_u8`, `qwimg_scan_perspective_params_init`,
  `qwimg_scan_perspective_u8`, `qwimg_scan_column_remap_params_init` and
  `qwimg_scan_remap_columns_u8` (+ appended operation values): U8-gray fill-aware
  rotation/perspective with A1 continuous or old index coordinates, and a
  streaming per-column vertical remap that never builds a W*H map.
- Existing APIs, defaults, enum values and the installed consumer surface are
  unchanged; `quirewise_imgproc_scan_test` covers old-vector byte parity
  (flatten, rotation, perspective, column remap), identity/fill/NEAREST modes,
  workspace/budget/allocator/cancellation failures and source immutability.

## 0.1.0

First independent release of `quirewise-imgproc`, ABI 1, package
`QuirewiseImgproc` (`Quirewise::Imgproc`), public header
`include/quirewise/imgproc/imgproc.h`.

### Added

- Pure C11 pixel views (`QwiView`), ROI rectangles, sample types U8/U16/F32,
  gray/RGB/RGBA with straight/premultiplied alpha, arbitrary stride, view and
  subview validation with 64-bit size/overflow checks.
- Resource and control contract: budgets, optional caller workspace, optional
  allocator, per-row cancellation, structured diagnostics, loss flags,
  exact `qwimg_workspace_required`, no in-place operation, preflight-failure
  atomicity and zeroed destination on post-start failure/cancellation.
- Geometry: lossless U8/U16/F32 crop/flip/right-angle rotation; arbitrary
  rotation, scale, affine, perspective, coordinate remap and thumbnail pyramid;
  canonical `qwimg_scale_size`, `qwimg_pyramid_plan`, local 3x3 homography inverse.
  U8 crop/scale/rotate/affine/pyramid use Pixel's public entry points; U16/F32
  use native normalized arithmetic; perspective/remap use the generic
  coordinate sampler for all types with Pixel-equivalent affine tests.
- Filters: general convolution (kernel origin, auto/explicit divisor, bias),
  box mean, separable Gaussian, median, bilateral, sharpen and 4/8-neighbour
  Laplacian with CLAMP/REFLECT/ZERO borders, double accumulation and explicit
  saturation loss reporting.
- Enhancement: brightness, contrast, Color-based sRGB/PQ/HLG transfer
  (gamma), U8/U16/F32-compatible histogram analysis (alpha excluded), U8/U16
  histogram equalisation, CLAHE with clipping/redistribution/bilinear tile
  interpolation and Color-sRGB illumination normalisation.
- Binary/morphology: fixed, adaptive mean and Otsu thresholds with strict
  greater-than comparison and empty-foreground constant-image convention;
  erode/dilate/open/close/gradient/top-hat/black-hat with arbitrary structure
  elements, anchors and CLAMP/REFLECT/ZERO borders.
- Compositing: U8 Pixel-delegated source-over and masked/feathered source-over
  (blend stays in `qwpixel_composite`), native U16/F32 equivalents, mask and
  feather coverage, region replacement preserving unselected samples and
  padding, straight/premultiplied alpha semantics and reduced-colour clamping.
- CTest suites for core contracts, geometry, filters, enhancement,
  threshold/morphology and compositing with hand/independently computed vectors,
  Pixel cross-checks, affine-equivalence, four-rotation and halo-tile tests.
- Installed-package C11/C++17 consumers, offline benchmark tool, English
  README/API/limits documentation.
