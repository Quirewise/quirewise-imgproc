# quirewise-imgproc

Document-independent image processing for Quirewise in ISO C11: geometry
(crop, flip, right-angle and arbitrary rotation, scale, affine, perspective,
coordinate remap and thumbnail pyramids), neighbourhood filters, enhancement,
thresholding/morphology and compositing.

- **Version**: 0.1.0 · **ABI**: 1 · **License**: Apache-2.0
- **Public header**: `include/quirewise/imgproc/imgproc.h` (the only installed
  header; it includes only standard headers and the installed Geometry header
  for `QwgMatrix`)
- **CMake package**: `QuirewiseImgproc` / target `Quirewise::Imgproc`
- **Libraries**: static `libquirewise_imgproc.a` and shared
  `quirewise_imgproc` (`libquirewise_imgproc.dll` / `.so` / `.dylib`)
- **Dependencies**: installed public packages `QuirewisePixel` (1.0),
  `QuirewiseGeometry` (0.1) and `QuirewiseColor` (0.1), plus libc/libm. No
  Image, PDF, SDK, Vision, codec, format or private-header dependency.
- **Public symbol prefix**: all public C functions use `qwimg_*` (for example
  `qwimg_rotate90`), deliberately distinct from the `qwi_*` names used by
  other Quirewise libraries so static links do not produce duplicate symbols.

This library has no document model, file I/O, codecs, ICC engine, fonts or
renderer. It sees only un-oriented pixel views; format libraries remain
responsible for tags, orientation and endianness.

## Build, test and install

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON \
  -DCMAKE_PREFIX_PATH=/some/prefix/with/installed/dependencies
cmake --build build
ctest --test-dir build --output-on-failure
cmake --install build --prefix /some/empty/prefix
```

`QUIREWISE_IMGPROC_BUILD_SHARED=ON` builds the shared library; tests and
examples run against either variant. `QUIREWISE_IMGPROC_BUILD_BENCH` builds the
offline timing tool. Installed consumers use:

```cmake
find_package(QuirewiseImgproc 0.1 CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE Quirewise::Imgproc)
```

`examples/c_consumer` and `examples/cpp_consumer` are installed-package C11 and
C++17 consumers. Each has its own `CMakeLists.txt` with only
`find_package(QuirewiseImgproc ...)` and no source-tree fallback. Build them in
empty directories with `-DCMAKE_PREFIX_PATH=<install-prefix>`.

## Sample model

`QwiView` is a borrowed view of caller-owned, interleaved, row-major,
top-down samples in host byte order:

| Type | Sample | Value domain | Bytes |
|---|---|---|---:|
| `QWI_TYPE_U8` | unsigned 8-bit | 0..255 | 1 |
| `QWI_TYPE_U16` | unsigned 16-bit | 0..65535 | 2 |
| `QWI_TYPE_F32` | IEEE-754 binary32 | finite, [0,1] | 4 |

`channels` is 1 (gray), 3 (RGB) or 4 (RGBA). RGBA requires alpha mode
`QWI_ALPHA_STRAIGHT` or `QWI_ALPHA_PREMULTIPLIED`; GRAY/RGB require
`QWI_ALPHA_NONE`. `width`/`height` are 1..32768; `stride` is bytes and at
least `width*channels*sample_size`; `size` must equal `stride*height`. Row
padding is never interpreted as samples. A sub-rectangle is a `QwiView` made
with `qwimg_view_subview()` (or manually with the same rules); operations address
whole views and rectangles/offsets in their parameter structs.

Pixels cover `[x,x+1) x [y,y+1)` with centre `(x+0.5,y+0.5)`. Geometry uses a
destination-to-source mapping of destination continuous centres. Sampling is
NEAREST (`floor(source)`) or BILINEAR (centre convention, edge replication or
transparent coverage as in Pixel). U8 geometry delegation and coordinate
formulas are pinned by tests; `qwimg_scale_size()` implements the A1 canonical
rounded destination `max(1, floor((dim*num + den/2)/den))`.

U16/F32 arithmetic is normalized to [0,1] (`U8/255`, `U16/65535`, F32 stored
value), accumulated in double, clamped and converted back; U8/U16 use
round-half-up. F32 inputs must be finite. **No operation silently converts a
deeper sample to 8-bit.**

## What is reused (and what is native)

ImgProc composes existing public primitives and implements the
whole-image and neighbourhood transforms owned by this library:

- **Pixel** (`QuirewisePixel`, installed public header/entry points):
  - U8 `qwimg_crop` calls `qwpixel_crop`.
  - U8 `qwimg_composite_over` calls `qwpixel_composite`.
  - U8 `qwimg_composite_masked` / `qwimg_composite_feather` build a temporary
    masked/feathered source (RGBA32 or RGBA32_PREMUL) and call
    `qwpixel_composite`; the Porter-Duff blend stays in Pixel.
  - U8 `qwimg_rotate` / `qwimg_scale` / `qwimg_affine` / each
    `qwimg_thumbnail_pyramid` level call `qwpixel_sample_affine` for NEAREST,
    BILINEAR and AREA.
  - U8 `qwimg_region_replace` calls `qwpixel_crop` into a tight temporary
    rectangle and copies only active samples into the destination, preserving
    every unselected sample and padding byte.
- **Geometry** (`QuirewiseGeometry`): `qwg_matrix_translate/scale/rotate/
  multiply/apply_point` build and apply the rotation/scale/affine matrices;
  `qwg_matrix_apply_point` maps remap coordinates in tests. Perspective is not
  affine: `qwimg_homography_inverse()` is the small 3x3 homogeneous inverse kept
  locally for perspective (recorded Geometry gap).
- **Color** (`QuirewiseColor`): `qwimg_enhance_gamma` and
  `qwimg_enhance_illumination` call `qwc_transfer_srgb_decode/encode` (and the
  other Color transfer primitives through the six-mode enum). ImgProc does not
  implement arbitrary gamma exponents, ICC parsing or colour-space kernels.
- **Native ImgProc**: U16/F32 geometry/compositing, generic coordinate
  sampling for perspective/remap (needed because Pixel only exposes affine
  sampling), filters, enhancement histogram/equalisation/CLAHE, thresholding
  and morphology. Pixel has no public U16/F32 or non-affine sampling entry;
  those are implemented here with explicit documented formulas and are never
  routed through RGBA8.

Design boundaries and known gaps are recorded in
`docs/LIMITS-AND-GAPS.md`.

## API groups

Everything is declared in `include/quirewise/imgproc/imgproc.h`; full parameter
and formula details are in [docs/API.md](docs/API.md); capability,
sample/tolerance and error matrices are in
[docs/CAPABILITY-MATRIX.md](docs/CAPABILITY-MATRIX.md).

| Group | Operations |
|---|---|
| Geometry | `qwimg_crop`, `qwimg_flip`, `qwimg_rotate90`, `qwimg_rotate`, `qwimg_scale`, `qwimg_affine`, `qwimg_perspective`, `qwimg_remap`, `qwimg_thumbnail_pyramid`, `qwimg_pyramid_plan`, `qwimg_scale_size`, `qwimg_homography_inverse` |
| Filters | `qwimg_filter_convolve`, `qwimg_filter_box`, `qwimg_filter_gaussian`, `qwimg_filter_median`, `qwimg_filter_bilateral`, `qwimg_filter_sharpen`, `qwimg_filter_laplacian` |
| Enhancement | `qwimg_enhance_brightness`, `qwimg_enhance_contrast`, `qwimg_enhance_gamma`, `qwimg_enhance_histogram`, `qwimg_enhance_equalize`, `qwimg_enhance_clahe`, `qwimg_enhance_illumination` |
| Threshold/morphology | `qwimg_threshold`, `qwimg_morphology` |
| Compositing | `qwimg_composite_over`, `qwimg_composite_masked`, `qwimg_composite_feather`, `qwimg_region_replace` |
| Scan helpers (append-only, U8 gray) | `qwimg_flatten_illumination`, `qwimg_scan_rotate_u8`/`qwimg_scan_rotate_bounds`, `qwimg_scan_perspective_u8`, `qwimg_scan_remap_columns_u8` (params initialisers included) |
| Core | version/ABI/status/diagnostic names, `qwimg_view_init`, `qwimg_view_is_valid`, `qwimg_view_subview`, `qwimg_rect_is_valid`, `qwimg_options_init`, `qwimg_diagnostic_init`, `qwimg_workspace_required` |

### Applicability summary

| Operation | U8 | U16 | F32 | Gray/RGB/RGBA | Alpha observations |
|---|---|---|---|---|---|
| crop/flip/rotate90 | yes (crop via Pixel) | yes | yes | yes | exact sample copy |
| rotate/scale/affine | yes (Pixel) | native | native | yes | alpha filtered/converted by Pixel for U8; native U16/F32 follows same straight/premul convention |
| perspective/remap | generic sampler | generic sampler | generic sampler | yes | same centre and alpha rules; U8 affine-equivalent cases byte-equal Pixel |
| pyramid | yes (Pixel per level) | native | native | yes | NEAREST/BILINEAR; AREA U8 only |
| convolution/box/Gaussian/median/bilateral/sharpen/Laplacian | yes | yes | yes | yes | all stored channels filtered; premultiplied colour clamped to alpha; ZERO border applies to alpha too |
| brightness/contrast/gamma | yes | yes | yes | yes | colour channels only; alpha copied exactly; premul colour clamped to alpha |
| histogram | yes | yes | yes (bin count arbitrary) | yes | color channels only; alpha excluded |
| equalize/CLAHE | yes | yes | UNSUPPORTED | yes | color channels only; alpha copied; premul colour clamped |
| illumination | yes | yes | yes | yes (premul RGBA UNSUPPORTED) | sRGB transfer via Color; alpha copied |
| threshold | yes | yes | yes | yes | scalar is stored value (gray) or BT.601 luma of stored colour; output 0/max; alpha copied; premul foreground = alpha |
| morphology | yes | yes | yes | yes | color channels; alpha copied; premul colour clamped; ZERO border valid |
| composite over/masked/feather | yes (Pixel) | native | native | same type/channels/alpha as source | straight/premul preserved; mask excludes alpha; U8 masked temporary is 8-bit |
| region replace | yes (Pixel crop) | native | native | yes | lossless; unselected samples/padding untouched |

Unsupported combinations return `QWI_ERR_UNSUPPORTED`; for example U16/F32 AREA
sampling, F32 equalisation/CLAHE and premultiplied RGBA illumination. They are
never silently downgraded.

## Ownership, workspace, budgets, failure and cancellation

- Output views and their buffers are caller-owned. The library never allocates
  an output image and never retains a view after the call. `workspace` in
  `QwiOptions` is borrowed scratch; the internal allocator (default C heap) is
  used only for scratch and is always released before returning, on both
  success and failure. `qwimg_workspace_required()` reports the exact scratch
  bytes without allocating; an 8-byte-aligned caller buffer of at least that
  size can replace internal allocation.
- Budgets: `max_pixels` (default 20,000,000) bounds `width*height` of each view;
  `max_bytes` (default 8*max_pixels) bounds `source size + destination size +
  required workspace`; `max_workspace_bytes` (default 16 MiB) bounds scratch.
  Over-budget calls fail with `QWI_ERR_RESOURCE_LIMIT` before allocation/writes.
  A caller workspace that is too small returns `QWI_ERR_WORKSPACE` with the
  requirement in the diagnostic.
- `src` and `dst` must not overlap; in-place operation is not supported and
  returns `QWI_ERR_ALIAS`. Masks must not overlap source or destination.
  Mip levels must not overlap the source or each other.
- Preflight failures (view/parameter validation, unsupported combinations,
  budget, overlap, missing/too-small workspace, allocation failure, non-finite
  F32 pre-scan, cancellation before processing) leave the destination
  untouched. Once processing starts, any non-OK result (including
  cancellation, allocation failure during a delegated call, or a non-finite
  mapped coordinate) zeroes the destination view before returning. The source
  is never modified. `qwimg_enhance_histogram` follows the same rule for the
  caller's `bins` output: validation/pre-start cancel leaves it untouched; a
  later cancel/error zeroes the channel*bin_count entries.
- Cancellation is `int (*)(void *context)`, borrowed context, called on the
  calling thread, nonzero = cancel. It is polled before processing and at
  least once per output row/tile; delegated Pixel calls use Pixel's own row
  polls. Pre-start cancellation returns `QWI_ERR_CANCELLED` without writes;
  later cancellation zeroes the destination. Cancelled calls can be retried.
- Every failure sets a structured `QwiDiagnostic` (status, code, operation,
  offset/value/limit, required bytes, static detail). Success reports
  `loss_flags` and `clipped_samples`. Loss flags are `QUANTIZATION`, `CLIP`,
  `INTERPOLATION`, `THRESHOLD`, `ALPHA` and `PREMUL_CLAMP`. The Pixel-delegated
  U8 paths report their loss flags but cannot report per-sample clipped counts
  (those counts are 0 for delegated Pixel work); native paths count clamps.
- `QwiOptions`/`QwiDiagnostic` accept `struct_size == 0` or `sizeof`; use
  `qwimg_options_init` / `qwimg_diagnostic_init`. A bad `struct_size` is rejected.
- No global mutable state; independent calls on independent views may run
  concurrently. A view must not be read by one call and written by another.

## Numeric contract

- U8/U16 integer outputs use round-half-up on normalized double arithmetic.
  Sampling NEAREST and lossless copies are exact sample copies.
- Filters: double accumulation in row-major kernel order; result clamped to
  [0,1]; `ZERO` border treats outside samples as zero while keeping the full
  normalization (edges darken); `CLAMP` replicates edge samples; `REFLECT` is
  half-sample mirror without repeating the edge sample (-1 -> 1, n -> n-2).
  Convolution kernel origin = `(anchor_x, anchor_y)`; for output `(x,y)` and
  kernel `(kx,ky)` the sample is `(x+kx-anchor_x, y+ky-anchor_y)`. `divisor==0`
  selects the kernel sum (or 1 if its absolute value is <=1e-12); `bias` is
  added after division. Gaussian weights are normalized by their total sum.
  Median uses the odd window's middle value. Bilateral is per-channel with
  independent spatial and range weights (sigma_color in normalized units).
- Equalisation/CLAHE use 256/65536 bins for U8/U16 (CLAHE always 256 bins;
  U16 uses `value>>8`). Standard CDF mapping maps the lowest occupied bin to 0
  and the highest to full scale; a constant image is unchanged. CLAHE clips
  the histogram at `max(1, floor(clip_limit * tile_pixels / 256))` when
  `clip_limit>0`, redistributes excess evenly, and bilinearly interpolates tile
  LUTs at pixel centres between tile centres.
- Threshold comparison is strict `value > threshold`; equality is background.
  Fixed thresholds are in native sample units. Adaptive mean uses a clamped
  box mean plus offset. Otsu maximises between-class variance over the
  histogram and uses the upper boundary of the selected bin; a constant image
  produces an empty foreground. RGB/RGBA thresholding uses BT.601 luma of the
  stored normalized colour.
- Illumination normalisation interprets stored samples as sRGB-encoded,
  decodes colour channels with `qwc_transfer_srgb_decode`, averages linear
  values over a clamped box, multiplies by `target/mean`, clamps and encodes
  with `qwc_transfer_srgb_encode`.
- Compositing: U8 is delegated to Pixel's exact integer formulas. U16/F32 use
  double normalized equivalents: straight alpha source-over preserves straight
  semantics; premultiplied uses stored premultiplied colour with alpha output
  and clamps colour to alpha. A fully transparent effective source leaves
  destination samples bit-exact. U8 masks/feathers are quantized to 8-bit
  alpha before Pixel compositing; U16/F32 masks are normalized doubles.
- Known error bounds: U8/U16 fractional operations are deterministic for a
  given build/input with round-half-up; expected independent vectors are exact
  integer bytes. F32 transfer tests allow 2e-6 (Color sRGB encode/decode) and
  F32 bilinear/composite hand vectors allow 1e-6. Cross-compiler bit-exactness
  of fractional double paths is not claimed; exact integer/copy/nearest paths
  are platform-independent.

## Tests and limitations

Six CTest suites cover core/resource contracts, geometry, filters,
enhancement, threshold/morphology and compositing. They include hand-computed
or independently generated vectors, Pixel cross-checks for U8 delegation,
affine-equivalent perspective/remap equality with Pixel, four-rotation
restoration, tile-with-halo checks, budget, workspace, allocator, cancellation,
non-finite and failure-atomicity tests.

Limitations and unverified items (no claim of support): native-precision
editing/write-back, packed bit containers, arbitrary gamma exponents, ICC
colour conversion in ImgProc, F32 equalisation/CLAHE, premultiplied RGBA
illumination, non-affine U8 AREA sampling, negative/out-of-[0,1] F32 samples,
MSVC/TSan/ASan runs, and cross-architecture bit-exactness of fractional double
paths. See [docs/LIMITS-AND-GAPS.md](docs/LIMITS-AND-GAPS.md).

## License

Quirewise ImgProc is licensed under [Apache-2.0](LICENSE). See
[NOTICE](NOTICE).
