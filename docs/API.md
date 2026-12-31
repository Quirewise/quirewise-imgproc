# Quirewise Imgproc 0.1.0 API contract

The public contract is the installed header
`<quirewise/imgproc/imgproc.h>`. This document is the normative summary of the
per-operation rules. All views are validated as described in the README;
source and destination must have the same sample type, channel count and alpha
mode for every two-view operation, must not overlap, and must have the stated
dimensions. All operations return `QwiStatus`; the destination (and the
histogram `bins` output) follow the failure/cancellation rules in the README.

## Common types and entry points

- `QwiView`: `data`, `stride` (bytes), `size` (= stride*height), `width`,
  `height`, `channels` (1/3/4), `type` (`QWI_TYPE_U8/U16/F32`), `alpha`
  (`NONE/STRAIGHT/PREMULTIPLIED`).
- `QwiRect`: `x,y,width,height` in pixels; a valid rectangle has nonzero
  dimensions and lies completely inside its view.
- `QwiOptions`: budgets, optional caller workspace, optional allocator and
  cancellation. `qwimg_options_init()` and `qwimg_resolve_options()` defaults are
  described in the header.
- `QwiDiagnostic`: status, code, operation, offset/value/limit, required
  workspace bytes, loss flags and clipped-sample count, static detail.
- `qwimg_workspace_required(operation, src, dst, params, &bytes)` returns the
  exact scratch bytes for the same views/params. Its `params` type is the
  operation's parameter struct; for `CROP` it is `const QwiRect *`, for `FLIP`
  `const QwiFlipAxis *`, for `ROTATE90` `const int *`, and it may be NULL only
  for `EQUALIZE` and `HISTOGRAM`.

## Geometry

All sampling uses destination continuous centre `(x+0.5,y+0.5)` mapped to a
source continuous coordinate. NEAREST uses `floor`; BILINEAR samples at pixel
centres and replicates edge neighbours. TRANSPARENT point samples outside
`[0,W)x[0,H)` produce transparent/zero output and count in total weight, as in
Pixel. CLAMP clamps the mapped point/kernel neighbours to the edge. REFLECT and
ZERO are filter/morphology border modes, not geometry edge modes.

- **`qwimg_crop`** — `dst` dimensions must equal `src_rect`; ROI must be inside
  `src`; same format. U8 calls `qwpixel_crop`; U16/F32 copy active samples
  losslessly. Loss: none.
- **`qwimg_flip`** — same dimensions; HORIZONTAL (`sx=W-1-x`), VERTICAL
  (`sy=H-1-y`) or BOTH. Raw sample copy, lossless. Cancellation polled per row.
- **`qwimg_rotate90`** — `quarter_turns` modulo 4; positive rotates clockwise in
  stored top-down coordinates. Odd turns require destination `src.height x
  src.width`, even turns require equal dimensions. Exact copy. Mapping for
  output `(x,y)`: t=0 `(x,y)`; t=1 `(y,H-1-x)`; t=2 `(W-1-x,H-1-y)`;
  t=3 `(W-1-y,x)`. Four applications restore every sample.
- **`qwimg_rotate`** — `angle_degrees` finite; positive clockwise in stored
  top-down coordinates. Rotation is about continuous image centres
  `(srcW/2,srcH/2)` and `(dstW/2,dstH/2)`. Destination dimensions define the
  output range. U8: Pixel sampling with `dst->src = T(-dst_centre) *
  R(-angle) * T(src_centre)` for NEAREST/BILINEAR/AREA. U16/F32: native
  sampler, NEAREST/BILINEAR only.
- **`qwimg_scale`** — destination dimensions define output; mapping
  `sx = (x+0.5)*srcW/dstW`, `sy = (y+0.5)*srcH/dstH`. U8 delegates to Pixel
  (NEAREST/BILINEAR/AREA); U16/F32 native (NEAREST/BILINEAR).
- **`qwimg_affine`** — `dst_to_src` is a Geometry row-vector matrix:
  `sx=a*dx+c*dy+e`, `sy=b*dx+d*dy+f`. Finite entries required; singular
  matrices are allowed. U8 delegates to Pixel; U16/F32 native. NEAREST/
  BILINEAR/AREA (AREA U8 only). A destination point mapping outside finite
  range is NONFINITE.
- **`qwimg_perspective`** — row-major 3x3 `H`; source homogeneous coordinate is
  `(H0*x+H1*y+H2, H3*x+H4*y+H5, H6*x+H7*y+H8)` with destination centre
  `(x+0.5,y+0.5)`; source = numerator / w. Non-singular finite H required.
  Points with `w <= 0` or non-finite w/numerator are written as **zero pixels
  regardless of edge** (outside the projective domain). NEAREST/BILINEAR only.
  Generic sampler for all sample types; when H is affine its U8 output is
  tested byte-for-byte against Pixel affine sampling.
- **`qwimg_remap`** — `map_x/map_y` are `dstW*dstH` finite continuous source
  coordinates in row-major destination order. NEAREST/BILINEAR only; CLAMP or
  TRANSPARENT edges. Non-finite map entries are rejected before writing.
- **`qwimg_homography_inverse`** — local 3x3 homogeneous inverse for perspective
  callers; singular returns INVALID_ARGUMENT, non-finite returns NONFINITE.
- **`qwimg_scale_size`** — `max(1, floor((dim*num + den/2)/den))`, 64-bit checked.
- **`qwimg_pyramid_plan`** — sizes[0] = {width,height}; each next size uses
  `qwimg_scale_size(prev,1,2)`; stops at 1x1. `max_levels` 1..65.
- **`qwimg_thumbnail_pyramid`** — `levels[0..count-1]` are destination views for
  plan levels 1..count (the source is level 0 and is not an output). Level i is
  produced from the previous stage (source for level 0, levels[i-1] later).
  `count` 1..64; exact planned dimensions, same format, no overlaps. U8 calls
  Pixel sampling per level; U16/F32 native. NEAREST/BILINEAR (AREA U8 only).

Geometry loss flags: NEAREST has none; BILINEAR/AREA add INTERPOLATION and, for
integer output, QUANTIZATION. Output clamping adds CLIP. U8 Pixel-delegated
paths report flags but no per-sample clip counts.

## Filters

All filters take same-dimension source/destination, process every stored
channel (gray, RGB, RGBA color and alpha) as normalized samples, accumulate in
double and emit clamped samples. Filters do not premultiply straight alpha;
premultiplied colour is clamped to alpha after output. Border modes: CLAMP,
REFLECT (`-1->1`, `n->n-2`, 1-pixel images clamp), ZERO (outside sample value
0 while the kernel's full normalization is retained). Results clamp to [0,1];
U8/U16 quantize round-half-up; F32 is clamped. `QUANTIZATION` is reported for
integer outputs; `CLIP` and clipped counts are reported on saturation. Radius
0 (identity cases) performs an exact raw copy without setting loss flags;
other filters report QUANTIZATION for integer output.

- **`qwimg_filter_convolve`** — kernel width/height 1..255, area <= 4096, finite
  weights, anchor inside. For output `(x,y)` and kernel `(kx,ky)`:
  `sample = source(x+kx-anchor_x, y+ky-anchor_y)`. Accumulation is row-major
  kernel order. `out = clamp(bias + sum/divisor)`. `divisor==0` selects the
  kernel sum when `|sum|>1e-12`, else 1.0; explicit non-finite/zero divisor is
  invalid/forced 1; `bias` is normalized and added after division.
- **`qwimg_filter_box`** — rectangle `(2*rx+1)x(2*ry+1)`, anchor at the centre,
  divisor = window area, radius 0..63, area <=4096. Both radii zero is exact
  identity.
- **`qwimg_filter_gaussian`** — separable Gaussian weights
  `exp(-d^2/(2*sigma^2))` for `d=-r..r`, normalized by squared weight sum,
  centre anchor, radius 0..64, sigma finite >0. Radius 0 is exact identity.
- **`qwimg_filter_median`** — per-channel median of the odd
  `(2*r+1)^2` window, radius 0..63; window fill with border mapping; the
  middle normalized value is emitted. Workspace = window_area*sizeof(double)
  for radius>0; radius 0 is exact identity.
- **`qwimg_filter_bilateral`** — per-channel independent bilateral:
  `wt = exp(-(dx^2+dy^2)/(2*sigma_space^2)) *
  exp(-(v-center)^2/(2*sigma_color^2))`. sigma_space/color finite >0; radius
  0..63. Radius 0 is exact identity.
- **`qwimg_filter_sharpen`** — 3x3 kernel center `1+4*amount`, four axial
  neighbours `-amount`, divisor 1, bias 0, amount finite >=0. Zero amount is
  exact identity.
- **`qwimg_filter_laplacian`** — kind 4 `[[0,1,0],[1,-4,1],[0,1,0]]` or kind 8
  all-ones-8 `[[1,1,1],[1,-8,1],[1,1,1]]` scaled by `scale`, divisor 1,
  `bias` added; clamped [0,1] (so negative values saturate to 0).

## Enhancement

Alpha is never changed by enhancement; color channels are processed and
premultiplied color is clamped to alpha after the result is formed.

- **`qwimg_enhance_brightness`** — `out = in + amount` (normalized); amount
  finite. Clamps to [0,1]; reports CLIP/clipped count.
- **`qwimg_enhance_contrast`** — `out = (in - pivot)*factor + pivot`; factor
  finite >=0, pivot finite in [0,1]. Clamps.
- **`qwimg_enhance_gamma`** — applies a Color transfer primitive to normalized
  color samples: SRGB_DECODE/ENCODE, PQ_EOTF/OETF, HLG_OETF/INVERSE_OETF.
  U8/U16 are normalized and re-quantized; F32 stays normalized and clamped.
  This is sRGB/Color transfer, not an arbitrary power-law exponent.
- **`qwimg_enhance_histogram`** — color channels only (gray 1, RGB/RGBA 3; alpha
  excluded). `bins[channel*bin_count + bin]`; `bin_count` 1..65536. U8/U16:
  `bin = floor(value * bin_count / (max+1))`; F32:
  `bin = min(bin_count-1, floor(value*bin_count))`. F32 inputs >1 or <0 are
  clamped into the extreme bin and counted as CLIP. Integer histograms with
  `bin_count` below 2^bits report QUANTIZATION; F32 histograms report
  QUANTIZATION. Validation/pre-start cancellation leaves `bins` untouched;
  cancellation/error after zeroing it zeroes all channel*bin_count entries.
- **`qwimg_enhance_equalize`** — U8/U16 only (F32 UNSUPPORTED). Per color
  channel, full-range histogram (`range=256` or 65536); let `cdf_min` be the
  first nonzero CDF and `N=width*height`. LUT: if `N==cdf_min` (constant
  channel) identity `b/(range-1)`; else `cdf<=cdf_min` -> 0, otherwise
  `(cdf-cdf_min)/(N-cdf_min)`. The lowest occupied bin maps to 0 and the
  highest to full scale; constant images are unchanged. Workspace =
  `range*(sizeof(uint64_t)+color_channels*sizeof(double))`.
- **`qwimg_enhance_clahe`** — U8/U16 only. `tile_columns/tile_rows` 1..16 and
  not greater than source dimensions; `clip_limit` finite >=0. Equal-width
  continuous tiles; pixel tile span uses `ceil(k*dim/tiles)` boundaries; U8
  bin = value, U16 bin = value>>8 (256 bins). If `clip_limit>0`, clip limit =
  `max(1, floor(clip_limit*tile_pixels/256))`, excess redistributed evenly
  (`base` to all, one extra to the first `rem` bins). LUT follows the same
  cdf_min rule as equalisation with `b/255` identity for constant tiles. Output
  bilinearly interpolates the four nearest tile LUTs at pixel centres between
  tile centres `(k+0.5)*dim/tiles`, with clamped tile indices. Workspace =
  `tiles*color_channels*256*sizeof(double)+256*sizeof(uint64_t)`.
- **`qwimg_enhance_illumination`** — radius 1..64, target finite in (0,1].
  Premultiplied RGBA UNSUPPORTED. Stored color samples are treated as
  sRGB-encoded; Color's `qwc_transfer_srgb_decode` converts each channel to
  linear, a clamped `(2r+1)^2` box average is computed, gain = target/mean
  (mean floored at 1e-9), center*gain is clamped to [0,1] and encoded with
  `qwc_transfer_srgb_encode`. The same transform applies to gray. Alpha is
  copied. F32 samples use the same encoded normalized convention.

## Thresholding and morphology

- **`qwimg_threshold`** — modes FIXED, ADAPTIVE_MEAN, OTSU. Scalar value is the
  stored gray value or BT.601 luma `0.299R+0.587G+0.114B` of stored normalized
  color, converted to native sample units. Foreground iff scalar >
  threshold. FIXED: threshold finite in [0,maxval]. ADAPTIVE_MEAN: radius
  1..64, offset finite; threshold = clamped box mean + offset; integral-image
  workspace `(W+1)*(H+1)*sizeof(double)`. OTSU: 256/65536 bins for U8/U16,
  256 bins over [0,1] for F32; maximises between-class variance; threshold is
  the upper boundary of the selected bin minus a tiny epsilon; if no split
  exists (constant image) the threshold is above the only occupied bin, so all
  pixels are background. Output: 0 or maximum sample value per color channel
  (premultiplied RGBA foreground value = alpha), alpha copied unchanged. Loss
  flag THRESHOLD; no QUANTIZATION flag for these exact 0/max outputs.
- **`qwimg_morphology`** — operations ERODE, DILATE, OPEN, CLOSE, GRADIENT,
  TOPHAT, BLACKHAT. Structure element: width/height 1..255, area <=4096,
  anchor inside, at least one included element; `mask==NULL` means all
  elements included, otherwise nonzero mask entries are included. Output
  `(x,y)` compares `source(x+kx-anchor_x, y+ky-anchor_y)`; edges CLAMP,
  REFLECT or ZERO (in-bounds only). Erode/dilate are per-channel min/max of
  normalized samples. Gradient = dilate - erode. Open = dilate(erode(src));
  close = erode(dilate(src)); top-hat = clamp(src - open); black-hat =
  clamp(close - src). Alpha is copied unchanged; premultiplied color is
  clamped to alpha. Workspace is 0 for erode/dilate/gradient and
  `width*height*channels*sample_size` for the other four. Integer outputs report
  QUANTIZATION; clamping reports CLIP.

## Compositing and region replacement

Source and destination must have the same type, channels and alpha mode; no
format conversion is performed. `x,y` are the destination position of the
source top-left (int32, clipped). Destination pixels outside the source
rectangle are unchanged bit-for-bit. `opacity` is 0 (fully transparent no-op)
..255 (opaque). Loss flags include ALPHA; integer output reports QUANTIZATION;
clamping/premul clamps report CLIP / PREMUL_CLAMP and native clip counts.

- **`qwimg_composite_over`** — U8 calls `qwpixel_composite` with the given
  offset/opacity. U16/F32 normalized formulas: non-alpha sources use coverage
  `w=opacity/255` and `out = dst*(1-w)+src*w`; straight RGBA uses effective
  source alpha `a=sA*w`, `outA=a+dA*(1-a)`, `outC=(sC*a + dC*dA*(1-a))/outA`;
  premultiplied RGBA uses `outP=sP*w + dP*(1-sA*w)`, `outA=sA*w +
  dA*(1-sA*w)` clamped to outA. Effective source alpha 0 leaves the destination
  pixel bit-exact.
- **`qwimg_composite_masked`** — mask is a single-channel (gray) U8/U16/F32 view
  with source dimensions and no overlap with src/dst. Mask weight is the
  normalized mask value; effective weight = opacity/255 * mask weight. U8:
  a tight 4-byte-per-pixel temporary is built (RGBA32 straight, RGBA32_PREMUL,
  or RGBA32 from Pixel conversion for non-alpha sources), alpha/colour scaled
  by weight (premul colour and alpha both scaled) and Pixel composites the
  temporary. The mask is quantized into 8-bit alpha for U8. U16/F32: generic
  formula with weight. Workspace: U8 = width*height*4; U16/F32 = 0.
- **`qwimg_composite_feather`** — coverage = product of four border ramps.
  `ramp(d,m)=1` for m==0 else `min(1,d/m)`, where d is distance in pixels from
  that border (0 at the outer edge pixel). Requirement `left+right <= width`,
  `top+bottom <= height`. Effective weight = opacity/255 * ramp product.
  Same delegation/workspace rules as masked compositing.
- **`qwimg_region_replace`** — copy `src_rect` into `dst_rect`; rectangles must
  be valid, equal-sized and inside their views. No blending, lossless.
  U8: qwpixel_crop into a tight temporary rectangle then copy active sample
  bytes into the destination, leaving all unselected samples and all
  destination padding untouched. U16/F32: direct active-byte row copy.
  Workspace U8 = rect width*height*channels; U16/F32 = 0. Cancel is polled per
  row; pre-start cancel leaves dst untouched, later cancel zeroes dst.

## Append-only scan helpers

These additive APIs are U8 single-channel, alpha NONE only (the old Gray8 scan
domain); other formats return `UNSUPPORTED`. They use the same `QwiOptions`
budgets, workspace, allocator, diagnostics, cancellation and failure rules as
the operations above. Existing geometry/enhancement defaults are unchanged.

- **`qwimg_flatten_illumination`** (`QwiFlattenIlluminationParams`):
  legacy-compatible tiled illumination flattening, out-of-place. Defaults are
  `tile_size=64`, `tile_percentile=90` (rank `ceil(p*samples/100)`),
  `target_floor=128`, `background_floor=80`, `smooth_radius=1` (3x3). Per tile
  the p90 background is selected, the target is the median tile background
  clamped to at least `target_floor`, tile backgrounds are neighbourhood
  averaged with round-half-up, bilinearly interpolated at the tile boundaries
  (last-cell fraction 0), floored by `background_floor`, then the stored sample
  is multiplied by `target/background` with half-up integer rounding and
  clamped to 255. Defaults reproduce the old Image `scan_tone` vectors
  byte-for-byte. Source and destination must have equal dimensions and not
  overlap. Workspace is `3 * grid_width * grid_height` bytes
  (`ceil(width/tile_size) * ceil(height/tile_size)`); it is reported by
  `qwimg_workspace_required(QWI_OP_SCAN_FLATTEN_ILLUMINATION, ...)`.
- **`qwimg_scan_rotate_bounds` / `qwimg_scan_rotate_u8`**
  (`QwiScanRotateParams`): fill-aware rotation for U8 gray. `angle_degrees`
  is positive clockwise (as `qwimg_rotate`); `mode` is NEAREST or BILINEAR
  (`AREA` rejected); `coordinates` is `QWI_SCAN_COORDS_CONTINUOUS` (A1
  centres/extent) or `QWI_SCAN_COORDS_PIXEL_INDEX` (old scan index centres).
  PIXEL_INDEX uses centres `((W-1)/2,(H-1)/2)` and the old canvas bounds
  helper; CONTINUOUS uses `(W/2,H/2)`. Samples outside the source (or
  non-finite mappings) receive `fill_value` (default 255). NEAREST is an
  explicit option only; BILINEAR remains the default. `qwimg_scan_rotate_bounds`
  computes `max(srcW,ceil(srcW*|cos|+srcH*|sin|))` etc and leaves outputs
  untouched on failure.
- **`qwimg_scan_perspective_u8`** (`QwiScanPerspectiveParams`): H maps
  destination to source in the selected coordinate convention; default
  identity, BILINEAR, CONTINUOUS, fill 255. CONTINUOUS uses destination centres
  and fill for `w<=0`/non-finite/outside; PIXEL_INDEX uses integer destination
  coordinates and the old `fabs(w)<1e-10`/outside fill rule. Singular or
  non-finite H is rejected. Existing `qwimg_perspective` (continuous, zero for
  `w<=0`) is unchanged.
- **`qwimg_scan_remap_columns_u8`** (`QwiScanColumnRemapParams`): streaming
  per-column vertical remap with a borrowed `column_dy` array of
  `dst->width` doubles; no `W*H` coordinate maps are built. Source/destination
  must have equal dimensions. CONTINUOUS maps `(x+0.5,y+0.5)` to
  `(x+0.5,y+0.5+dy[x])`; PIXEL_INDEX maps `(x,y)` to `(x,y+dy[x])`; outside
  samples receive `fill_value`. Workspace is zero; `dst->width*sizeof(double)`
  for the borrowed dy input is charged to `max_bytes` in addition to source
  and destination. Non-finite dy is rejected before writes. The sample loops
  poll cancel per row; pre-start failure leaves dst untouched and post-start
  failure/cancel zeroes dst.
Scan-API defaults and bounds clarification (D9): `qwimg_scan_rotate_params_init`,
`qwimg_scan_perspective_params_init` and `qwimg_scan_column_remap_params_init`
set BILINEAR, CONTINUOUS, fill_value=255; perspective H is identity; column
remap `column_dy` is NULL (rejected until set). `qwimg_scan_rotate_bounds`
supports finite angles with the symmetric `|cos|` formula above. The old helper
used signed cosine and only succeeded in the scan-domain vectors (non-square
48x32 at +/-5, +/-10, +/-35 and 90 degrees are frozen and matched by the
PIXEL_INDEX path; old 135/180 attempts failed); larger angles are a
deterministic symmetric extension, not an old-vector equality claim.
