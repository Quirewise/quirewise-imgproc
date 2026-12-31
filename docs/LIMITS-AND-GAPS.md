# Quirewise Imgproc limits, gaps and unverified items

This file records the design boundaries that are intentionally not
implemented or not verified in 0.1.0. Unsupported inputs return a negative
status and never degrade silently.

## Ruled gaps

1. **Pixel depth coverage.** Pixel 1.0 public crop/composite/affine sampling is
   U8-only. U8 ImgProc paths delegate to `qwpixel_crop`, `qwpixel_composite`
   and `qwpixel_sample_affine` (including every U8 pyramid level and masked
   source blend). U16/F32 operations for which Pixel has no public entry
   (crop, sampling, composite, masked/feather) are implemented natively here
   with explicit normalized double arithmetic; no operation silently converts
   them to 8-bit. Pixel itself was not modified.
2. **Perspective / coordinate remap.** Pixel exposes affine sampling only.
   `qwimg_perspective` and `qwimg_remap` use ImgProc's generic coordinate sampler
   for all sample types including U8. U8 `rotate`, `scale`, `affine` and
   pyramid levels still delegate to Pixel. Affine-equivalent U8 perspective
   and remap cases are tested byte-for-byte equal to Pixel sampling.
3. **Color scope.** ImgProc calls Color's public `qwc_transfer_srgb_decode/
   encode` (and the other transfer primitives through `QwiTransferMode`).
   Gamma means these Color transfer functions, not an arbitrary power-law
   exponent. ImgProc does not implement ICC parsing, Lab/XYZ conversion or
   color-space kernels; no U16/F32 ICC conversion is offered. Color's U8 ICC
   status APIs remain available to callers outside ImgProc.
4. **Geometry perspective inverse.** Geometry has affine matrices but no 3x3
   homogeneous inverse. `qwimg_homography_inverse` implements only that local
   gap for perspective callers; affine construction/composition/inversion and
   point mapping use `qwg_matrix_*`.

## Intentional limitations

- Interleaved single-plane views only; no planar views, subsampling or
  channel swizzles. Gray+alpha (2 channels) is not a view type.
- Channels are 1, 3 or 4; RGBA requires an alpha mode. Archetype conversion and
  straight/premul conversion are not ImgProc operations.
- U16 and F32 AREA sampling is unsupported (Pixel AREA is U8 only).
- Perspective and remap support NEAREST/BILINEAR only; AREA is U8 affine/scale
  via Pixel only.
- F32 equalisation and CLAHE are unsupported; F32 histogram is bin-count based.
- Premultiplied RGBA illumination normalisation is unsupported.
- Arbitrary power-law gamma, ICC-native U16/F32 conversion and Lab/XYZ
  enhancement are not provided.
- The F32 sample domain is finite [0,1]; operations clamp outputs to [0,1].
  Negative or out-of-range F32 inputs are not rejected up front except by
  clamping and loss reporting on output.
- Filters process stored straight-alpha channels without premultiplication;
  callers that need premultiplied filtering must supply premultiplied views.
- In-place operation is forbidden for every operation; source/destination
  overlap and mask overlap return `QWI_ERR_ALIAS`.
- No hidden output allocation and no library-owned result images. The `levels`
  of a pyramid and every destination buffer are caller-provided.
- U8 Pixel-delegated paths report loss flags but `clipped_samples` stays 0
  because Pixel does not expose per-sample clamp counts.
- Cancellation granularity is one row/tile (or Pixel's documented row polls);
  a single row is not interrupted mid-row. Region replacement U8 cancellation
  is polled before and after the single Pixel crop row-copy loop's rows.
- Thread safety is by independent views/calls and absence of global mutable
  state; no concurrent stress test was run.

## Unverified / not run in this environment

- Linux and macOS builds/CTest, MSVC, clang, TSan/ASan/UBSan, 32-bit builds.
- Cross-compiler/cross-architecture byte-exactness of fractional double paths
  (bilinear/area, filters, CLAHE LUT interpolation, illumination). Exact
  integer copies, NEAREST sampling, classification and documented U8 Pixel
  delegation are platform-independent in construction.
- Official A3 performance thresholds, large-image (A3) regression and
  memory-pressure/failed-allocation injection beyond the single custom
  allocator-failure test. Only initial offline measurements are recorded.
- Check integration for `imgproc` with the production lock: this candidate is
  registered only in the local Check data/peer snapshot; production pins,
  locks and CURRENT were not modified.
- Release `build-all`/zip packaging for ImgProc is not part of this library's
  first delivery; install and installed-package C11/C++17 consumers are tested.
- Business consumption by Image, PDF and the SDKs is outside this library's scope.
