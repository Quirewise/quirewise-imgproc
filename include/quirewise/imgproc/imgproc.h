#ifndef QUIREWISE_IMGPROC_IMGPROC_H
#define QUIREWISE_IMGPROC_IMGPROC_H

/*
 * Quirewise ImgProc - document-independent image processing in pure C11.
 *
 * Version 0.1.0, ABI 1.  ImgProc owns whole-image and region neighbourhood
 * transforms.  It does not parse documents or image files and never includes
 * Image, PDF, SDK, Vision or codec headers.  The only dependencies are the
 * installed public interfaces of Quirewise Pixel, Geometry and Color:
 *
 *   - Crop, straight/premultiplied U8 alpha compositing (including a masked
 *     source passed on to qwpixel_composite), and U8 affine / scale / rotate /
 *     pyramid sampling delegate to qwpixel_crop, qwpixel_composite and
 *     qwpixel_sample_affine.  Those kernels are never reimplemented here.
 *   - Affine matrix construction, composition, inversion and point mapping use
 *     qwg_matrix_* from Geometry.  Perspective needs a 3x3 homogeneous inverse
 *     and homogeneous divide; those two small helpers live here because
 *     Geometry exposes only planar affine matrices (recorded gap).
 *   - Gamma/transfer and colour conversion use Color's public transfer
 *     primitives (qwc_transfer_*) and Color's U8 ICC status API only.  No
 *     gamma, transfer, ICC or colour-space kernel is reimplemented.
 *   - U16 and F32 operations that Pixel has no public U16/F32 entry for are
 *     implemented natively here with the same coordinate conventions.  No
 *     operation silently converts a deeper sample to 8-bit.
 *
 * ---------------------------------------------------------------------------
 * Sample model and views
 * ---------------------------------------------------------------------------
 * QwiView is a borrowed view of caller-owned storage.  Data is always
 * interleaved, row-major, top-down, in host byte order:
 *   - type U8:  one byte per sample, value in [0,255];
 *   - type U16: two bytes per sample, value in [0,65535];
 *   - type F32: IEEE-754 binary32 per sample, finite and in [0,1].
 * channels is 1 (gray), 3 (RGB) or 4 (RGBA).  RGBA requires alpha mode
 * STRAIGHT or PREMULTIPLIED; GRAY and RGB require NONE.  Premultiplied
 * samples are expected to be canonical (colour <= alpha); filters and
 * enhancement keep colour <= alpha after their result is formed, and
 * compositing clamps to the resulting alpha.
 *
 * width/height are in [1,32768].  stride is in bytes, >= width*channels*
 * sample_size, and must not overflow when multiplied by height.  For every
 * view, size must equal stride*height exactly; a view of a sub-rectangle uses
 * stride of the parent and size = stride*sub_height (see qwimg_view_subview).
 * Padding bytes are never read as samples and must be kept by the caller.
 * Views are borrowed for the call: ImgProc does not free, reallocate or
 * retain data.  Source bytes are never modified, including on failure.
 *
 * Pixels cover [x,x+1) x [y,y+1) with centre (x+0.5,y+0.5).  Positive angles
 * are clockwise in the stored top-down image.  A destination-to-source
 * mapping is always used for sampling: destination centre (x+0.5,y+0.5) is
 * mapped to a continuous source coordinate.  NEAREST uses floor(source), and
 * BILINEAR uses the same centre convention and edge replication/transparent
 * coverage rules as Pixel.  For U8 affine/scale/rotate/pyramid, Pixel is the
 * authority; its measured results and the canonical A1 nearest formula
 *   round_size = max(1, floor((dim*num + den/2)/den))
 *   nearest    = min(dim-1, floor((2*s+1)*dim/(2*scaled)))
 * are pinned by tests.  Perspective and coordinate remap use ImgProc's
 * generic coordinate sampler for every sample type (including U8) because
 * Pixel exposes only affine sampling; when a homography is affine its U8
 * nearest/bilinear result is tested byte-for-byte against Pixel.
 *
 * Filters, enhancement, thresholding and morphology that use floating
 * arithmetic work on normalized samples (U8/255, U16/65535, F32 as stored),
 * accumulate in double and quantize integers back with round-half-up.  F32
 * outputs are clamped to [0,1].  Arbitrary gamma exponents, ICC-native U16/
 * F32 conversion and general 3x3 Geometry transforms are not provided.
 *
 * ---------------------------------------------------------------------------
 * Result, failure and cancellation contract
 * ---------------------------------------------------------------------------
 * Every operation returns QWI_OK (0) or a negative QwiStatus; output views
 * are caller-owned and are the only pixel outputs (there is no hidden result
 * allocation).  Parameters are explicit structs; view and parameter
 * validation, overlap, budget and workspace checks happen before any write.
 * A failure in that preflight phase leaves the destination untouched.
 *
 * Source and destination must not overlap in memory (in-place is not
 * supported).  After processing starts, a non-OK result (allocation failure,
 * non-finite runtime value, delegated Pixel failure/cancel, cancellation or
 * internal error) zeroes the whole destination view before returning so that
 * no partial image is published; the source is never changed.  The library
 * never returns a success status for a cancelled call.
 *
 * Cancellation is int (*)(void *context), borrowed context, called on the
 * calling thread; return nonzero to cancel.  It is polled once before writing
 * and at least once per output row/tile (mode-specific loops poll per row).
 * A pre-start cancellation leaves the destination untouched; cancellation
 * after processing starts follows the zero-on-failure rule above.  Callers
 * may retry after CANCELLED.
 *
 * Working memory is allocated only when an operation needs it (median,
 * adaptive threshold integral image, Otsu/equalisation/CLAHE histogram or
 * LUT storage, morphology open/close/top-hat/black-hat temporary, U8 masked/
 * feathered/region-replacement temporary).  qwimg_workspace_required reports
 * the exact byte requirement without allocating.  QwiOptions can either use
 * the internal allocator (default C heap) or a caller-provided workspace of
 * at least that size.  A provided workspace is borrowed, never freed, and
 * must be 8-byte aligned when nonzero bytes are required.  Budgets:
 *   max_pixels (default 20,000,000) bounds width*height of each view;
 *   max_bytes  (default 8 * max_pixels) bounds
 *              source size + destination size + required workspace;
 *   max_workspace_bytes (default 16 MiB) bounds the workspace requirement.
 * Over-budget returns QWI_ERR_RESOURCE_LIMIT before allocation or writing.
 * Insufficient caller workspace returns QWI_ERR_WORKSPACE and reports the
 * requirement in the diagnostic.  Allocation failure returns OUT_OF_MEMORY.
 * The internal allocator is only called for scratch memory; it is always
 * released before the call returns, on success and on failure.
 *
 * QwiDiagnostic is optional (NULL is accepted).  On success status is OK,
 * code is NONE and loss_flags/clipped_samples describe the operation's
 * explicit losses.  On failure the diagnostic carries a code, operation,
 * offset/limit/value and a static detail string; detail is never heap data.
 * Loss flags are QWI_LOSS_QUANTIZATION (fractional arithmetic rounded to an
 * integer sample), QWI_LOSS_CLIP (an output sample was clamped), QWI_LOSS_
 * INTERPOLATION (resampling), QWI_LOSS_THRESHOLD (binarization), QWI_LOSS_
 * ALPHA (alpha compositing/premultiplication semantics), QWI_LOSS_PREMUL_
 * CLAMP (premultiplied colour clamped to alpha).  They are informational;
 * every operation's exact rules are documented on its declaration and in
 * docs/API.md.
 *
 * The library has no global mutable state; independent calls on independent
 * images may run concurrently.  A single view must not be read by one call
 * and written by another at the same time.
 */

#include <stddef.h>
#include <stdint.h>

#include <quirewise/geometry/geometry.h>

#ifdef __cplusplus
extern "C" {
#endif

#if defined(_WIN32)
#  if defined(QUIREWISE_IMGPROC_BUILDING_SHARED)
#    define QWI_API __declspec(dllexport)
#  elif defined(QUIREWISE_IMGPROC_SHARED)
#    define QWI_API __declspec(dllimport)
#  else
#    define QWI_API
#  endif
#elif defined(__GNUC__) || defined(__clang__)
#  define QWI_API __attribute__((visibility("default")))
#else
#  define QWI_API
#endif

#define QUIREWISE_IMGPROC_VERSION_MAJOR 0
#define QUIREWISE_IMGPROC_VERSION_MINOR 1
#define QUIREWISE_IMGPROC_VERSION_PATCH 0
#define QUIREWISE_IMGPROC_VERSION_STRING "0.1.0"
#define QUIREWISE_IMGPROC_ABI_VERSION 1u

#define QWI_MAX_DIMENSION ((uint32_t)32768u)
#define QWI_DEFAULT_MAX_PIXELS ((size_t)20000000u)
#define QWI_DEFAULT_MAX_BYTES ((size_t)160000000u)
#define QWI_DEFAULT_MAX_WORKSPACE ((size_t)16777216u)

/* ------------------------------------------------------------------------- */
/* Status, diagnostics, operation names and loss flags                       */
/* ------------------------------------------------------------------------- */

/* Values shared with Pixel/Color keep their negative meaning.  The extra
 * negative values are ImgProc-specific and never alias a success value. */
typedef enum QwiStatus {
    QWI_OK = 0,
    QWI_ERR_INVALID_ARGUMENT = -1,
    QWI_ERR_OUT_OF_MEMORY = -2,
    QWI_ERR_UNSUPPORTED = -5,
    QWI_ERR_NONFINITE = -6,
    QWI_ERR_RESOURCE_LIMIT = -11,
    QWI_ERR_CANCELLED = -12,
    QWI_ERR_INTERNAL = -14,
    QWI_ERR_WORKSPACE = -15,
    QWI_ERR_ALIAS = -16,
    QWI_ERR_OVERFLOW = -17
} QwiStatus;

typedef enum QwiDiagnosticCode {
    QWI_DIAG_NONE = 0,
    QWI_DIAG_INVALID_ARGUMENT = 1,
    QWI_DIAG_VIEW = 2,
    QWI_DIAG_TYPE = 3,
    QWI_DIAG_CHANNELS = 4,
    QWI_DIAG_ALPHA = 5,
    QWI_DIAG_STRIDE = 6,
    QWI_DIAG_SIZE = 7,
    QWI_DIAG_OVERFLOW = 8,
    QWI_DIAG_ALIAS = 9,
    QWI_DIAG_ROI = 10,
    QWI_DIAG_PARAM = 11,
    QWI_DIAG_NONFINITE = 12,
    QWI_DIAG_UNSUPPORTED = 13,
    QWI_DIAG_BUDGET = 14,
    QWI_DIAG_WORKSPACE = 15,
    QWI_DIAG_CANCELLED = 16,
    QWI_DIAG_ALLOC = 17,
    QWI_DIAG_INTERNAL = 18,
    QWI_DIAG_LOSS = 19
} QwiDiagnosticCode;

typedef enum QwiOperation {
    QWI_OP_NONE = 0,
    QWI_OP_CROP = 1,
    QWI_OP_FLIP = 2,
    QWI_OP_ROTATE90 = 3,
    QWI_OP_ROTATE = 4,
    QWI_OP_SCALE = 5,
    QWI_OP_AFFINE = 6,
    QWI_OP_PERSPECTIVE = 7,
    QWI_OP_REMAP = 8,
    QWI_OP_PYRAMID = 9,
    QWI_OP_CONVOLVE = 10,
    QWI_OP_BOX = 11,
    QWI_OP_GAUSSIAN = 12,
    QWI_OP_MEDIAN = 13,
    QWI_OP_BILATERAL = 14,
    QWI_OP_SHARPEN = 15,
    QWI_OP_LAPLACIAN = 16,
    QWI_OP_BRIGHTNESS = 17,
    QWI_OP_CONTRAST = 18,
    QWI_OP_GAMMA = 19,
    QWI_OP_HISTOGRAM = 20,
    QWI_OP_EQUALIZE = 21,
    QWI_OP_CLAHE = 22,
    QWI_OP_ILLUMINATION = 23,
    QWI_OP_THRESHOLD = 24,
    QWI_OP_MORPHOLOGY = 25,
    QWI_OP_COMPOSITE_OVER = 26,
    QWI_OP_COMPOSITE_MASKED = 27,
    QWI_OP_COMPOSITE_FEATHER = 28,
    QWI_OP_REGION_REPLACE = 29,
    QWI_OP_SCAN_FLATTEN_ILLUMINATION = 30,
    QWI_OP_SCAN_ROTATE = 31,
    QWI_OP_SCAN_PERSPECTIVE = 32,
    QWI_OP_SCAN_REMAP_COLUMNS = 33,
    QWI_OP_COUNT = 34
} QwiOperation;

#define QWI_LOSS_NONE ((uint32_t)0u)
#define QWI_LOSS_QUANTIZATION ((uint32_t)1u << 0)
#define QWI_LOSS_CLIP ((uint32_t)1u << 1)
#define QWI_LOSS_INTERPOLATION ((uint32_t)1u << 2)
#define QWI_LOSS_THRESHOLD ((uint32_t)1u << 3)
#define QWI_LOSS_ALPHA ((uint32_t)1u << 4)
#define QWI_LOSS_PREMUL_CLAMP ((uint32_t)1u << 5)

/* struct_size must be 0 or sizeof(QwiDiagnostic); qwimg_diagnostic_init fills it.
 * detail is a static string (never NULL after an ImgProc call). */
typedef struct QwiDiagnostic {
    size_t struct_size;
    QwiStatus status;
    QwiDiagnosticCode code;
    QwiOperation operation;
    uint32_t plane;
    uint32_t channel;
    uint64_t offset;
    uint64_t value;
    uint64_t limit;
    uint64_t required_bytes;
    uint32_t loss_flags;
    uint64_t clipped_samples;
    const char *detail;
} QwiDiagnostic;

/* ------------------------------------------------------------------------- */
/* Views, rectangles, sizes and options                                      */
/* ------------------------------------------------------------------------- */

typedef enum QwiSampleType {
    QWI_TYPE_U8 = 1,
    QWI_TYPE_U16 = 2,
    QWI_TYPE_F32 = 3
} QwiSampleType;

typedef enum QwiAlphaMode {
    QWI_ALPHA_NONE = 0,
    QWI_ALPHA_STRAIGHT = 1,
    QWI_ALPHA_PREMULTIPLIED = 2
} QwiAlphaMode;

typedef struct QwiView {
    void *data;          /* borrowed; row-major, top-down, interleaved */
    size_t stride;       /* bytes per row */
    size_t size;         /* must equal stride * height */
    uint32_t width;
    uint32_t height;
    uint32_t channels;   /* 1, 3 or 4 */
    QwiSampleType type;
    QwiAlphaMode alpha;
} QwiView;

typedef struct QwiRect {
    uint32_t x;
    uint32_t y;
    uint32_t width;
    uint32_t height;
} QwiRect;

typedef struct QwiSize {
    uint32_t width;
    uint32_t height;
} QwiSize;

typedef void *(*QwiAllocFn)(void *user, size_t bytes);
typedef void (*QwiFreeFn)(void *user, void *ptr);
typedef int (*QwiCancelFn)(void *context);

typedef struct QwiAllocator {
    size_t struct_size;
    QwiAllocFn alloc;
    QwiFreeFn free_fn;
    void *user;
} QwiAllocator;

/* Zero-initialised options select every default.  struct_size must be 0 or
 * sizeof(QwiOptions); qwimg_options_init fills it.  alloc/free_fn must both be
 * NULL (C heap) or both non-NULL.  workspace/workspace_bytes must both be zero
 * or both nonzero.  The workspace is borrowed scratch, not an output buffer. */
typedef struct QwiOptions {
    size_t struct_size;
    size_t max_pixels;
    size_t max_bytes;
    size_t max_workspace_bytes;
    void *workspace;
    size_t workspace_bytes;
    QwiAllocator allocator;
    QwiCancelFn cancel;
    void *cancel_context;
} QwiOptions;

QWI_API unsigned int qwimg_version_number(void);
QWI_API const char *qwimg_version_string(void);
QWI_API uint32_t qwimg_abi_version(void);
QWI_API const char *qwimg_status_name(QwiStatus status);
QWI_API const char *qwimg_diagnostic_code_name(QwiDiagnosticCode code);
QWI_API const char *qwimg_operation_name(QwiOperation operation);
QWI_API void qwimg_diagnostic_init(QwiDiagnostic *diagnostic);
QWI_API void qwimg_options_init(QwiOptions *options);

/* Boolean predicate: 1 when the view structure is internally valid (known
 * type, channels 1/3/4, type/alpha consistency, dimensions 1..32768, stride
 * >= tight row bytes, no 64-bit overflow, size == stride*height); 0 otherwise.
 * Does not inspect sample values or premultiplied invariants. */
QWI_API int qwimg_view_is_valid(const QwiView *view);
QWI_API size_t qwimg_type_size(QwiSampleType type);
QWI_API size_t qwimg_channels_for_alpha(uint32_t channels, QwiAlphaMode alpha);

/* Fill a view.  stride == 0 selects tight stride (width*channels*type_size).
 * On success *out is populated and its size is stride*height; on failure *out
 * is left unchanged.  data must be non-NULL. */
QWI_API QwiStatus qwimg_view_init(QwiView *out, void *data, uint32_t width,
                                uint32_t height, uint32_t channels,
                                QwiSampleType type, QwiAlphaMode alpha,
                                size_t stride);
/* Create a sub-rectangle view into base (same stride/type/channels/alpha).
 * The view data pointer is advanced to the sub-rectangle and size becomes
 * stride*height of the sub-rectangle.  On failure *out is unchanged. */
QWI_API QwiStatus qwimg_view_subview(const QwiView *base, uint32_t x, uint32_t y,
                                   uint32_t width, uint32_t height,
                                   QwiView *out);
QWI_API int qwimg_rect_is_valid(const QwiRect *rect, uint32_t width,
                              uint32_t height);

/* Exact workspace bytes for the operation and validated views/params.  This
 * does not allocate, write, or apply budgets.  params follows the operation
 * declaration: for CROP it is const QwiRect*, for FLIP const QwiFlipAxis*,
 * for ROTATE90 const int* (quarter turns); for EQUALIZE and HISTOGRAM it may
 * be NULL; for every other operation it points to that operation's params
 * struct.  On success *out_bytes is exact for the same views/params. */
QWI_API QwiStatus qwimg_workspace_required(QwiOperation operation,
                                         const QwiView *src,
                                         const QwiView *dst,
                                         const void *params,
                                         size_t *out_bytes);

/* ------------------------------------------------------------------------- */
/* Geometry                                                                   */
/* ------------------------------------------------------------------------- */

typedef enum QwiFlipAxis {
    QWI_FLIP_HORIZONTAL = 1,
    QWI_FLIP_VERTICAL = 2,
    QWI_FLIP_BOTH = 3
} QwiFlipAxis;

typedef enum QwiSampleMode {
    QWI_SAMPLE_NEAREST = 1,
    QWI_SAMPLE_BILINEAR = 2,
    QWI_SAMPLE_AREA = 3
} QwiSampleMode;

/* CLAMP and TRANSPARENT are the sampling edge modes.  REFLECT is half-sample
 * mirror without repeating the edge sample (index -1 -> 1, n -> n-2) and ZERO
 * supplies zero for every channel; REFLECT/ZERO are valid for neighbourhood
 * filters and morphology, not for geometry sampling. */
typedef enum QwiEdgeMode {
    QWI_EDGE_CLAMP = 1,
    QWI_EDGE_TRANSPARENT = 2,
    QWI_EDGE_REFLECT = 3,
    QWI_EDGE_ZERO = 4
} QwiEdgeMode;

typedef struct QwiRotateParams {
    double angle_degrees; /* positive clockwise in stored top-down image */
    QwiSampleMode mode;
    QwiEdgeMode edge;
} QwiRotateParams;

typedef struct QwiScaleParams {
    QwiSampleMode mode;
    QwiEdgeMode edge;
} QwiScaleParams;

/* dst_to_src uses Geometry's row-vector matrix convention:
 *   sx = a*dx + c*dy + e,  sy = b*dx + d*dy + f
 * for destination continuous centre (dx,dy) = (x+0.5,y+0.5). */
typedef struct QwiAffineParams {
    QwgMatrix dst_to_src;
    QwiSampleMode mode;
    QwiEdgeMode edge;
} QwiAffineParams;

/* Row-major 3x3 homography mapping destination continuous (x,y,1) to source
 * homogeneous (sx',sy',w'); source = (sx'/w', sy'/w').  Points with w' <= 0
 * are treated as outside the source (transparent/zero) regardless of edge. */
typedef struct QwiPerspectiveParams {
    double H[9];
    QwiSampleMode mode;
    QwiEdgeMode edge;
} QwiPerspectiveParams;

/* map_x/map_y hold dst->width * dst->height finite source continuous
 * coordinates in row-major destination order.  NEAREST/BILINEAR only. */
typedef struct QwiRemapParams {
    const double *map_x;
    const double *map_y;
    QwiSampleMode mode;
    QwiEdgeMode edge;
} QwiRemapParams;

typedef struct QwiPyramidParams {
    QwiSampleMode mode;
    QwiEdgeMode edge;
} QwiPyramidParams;

/* Copy src_rect of src into dst (dst dimensions must equal the rectangle).
 * Same type/channels/alpha required.  U8 uses qwpixel_crop; U16/F32 is a
 * native lossless copy.  dst row padding follows the underlying path: U8 crop
 * zeroes Pixel's destination row padding; U16/F32 copies active samples only. */
QWI_API QwiStatus qwimg_crop(const QwiView *src, QwiView *dst,
                           const QwiRect *src_rect, const QwiOptions *options,
                           QwiDiagnostic *diag);

/* Lossless flips; dst has the same dimensions and exact sample bytes. */
QWI_API QwiStatus qwimg_flip(const QwiView *src, QwiView *dst, QwiFlipAxis axis,
                           const QwiOptions *options, QwiDiagnostic *diag);

/* Lossless quarter turns.  Positive quarter_turns rotate clockwise in the
 * stored top-down image; any integer is accepted modulo 4.  For an odd number
 * of turns dst dimensions are src.height x src.width, otherwise equal to src.
 * Four applications restore every sample exactly. */
QWI_API QwiStatus qwimg_rotate90(const QwiView *src, QwiView *dst,
                               int quarter_turns, const QwiOptions *options,
                               QwiDiagnostic *diag);

/* Rotate around the centre of source and destination (continuous image centre
 * (W/2,H/2)); dst dimensions define the output range.  Positive angles are
 * clockwise in the stored top-down image.  U8 uses qwpixel_sample_affine for
 * NEAREST/BILINEAR/AREA.  U16/F32 use the native sampler for NEAREST/
 * BILINEAR; AREA is UNSUPPORTED for U16/F32. */
QWI_API QwiStatus qwimg_rotate(const QwiView *src, QwiView *dst,
                             const QwiRotateParams *params,
                             const QwiOptions *options, QwiDiagnostic *diag);

/* Scale source to destination dimensions.  U8 delegates to Pixel sampling;
 * U16/F32 use the native sampler; AREA is UNSUPPORTED for U16/F32. */
QWI_API QwiStatus qwimg_scale(const QwiView *src, QwiView *dst,
                            const QwiScaleParams *params,
                            const QwiOptions *options, QwiDiagnostic *diag);

/* Apply an explicit destination-to-source affine.  U8 delegates to
 * qwpixel_sample_affine (NEAREST/BILINEAR/AREA); U16/F32 native (NEAREST/
 * BILINEAR only).  Singular matrices are allowed (degenerate output is
 * defined by the sampler); non-finite matrix entries or mapped coordinates
 * are rejected. */
QWI_API QwiStatus qwimg_affine(const QwiView *src, QwiView *dst,
                             const QwiAffineParams *params,
                             const QwiOptions *options, QwiDiagnostic *diag);

/* Perspective/coordinate sampling.  The generic coordinate sampler is used
 * for every type (including U8), NEAREST/BILINEAR only. */
QWI_API QwiStatus qwimg_perspective(const QwiView *src, QwiView *dst,
                                  const QwiPerspectiveParams *params,
                                  const QwiOptions *options,
                                  QwiDiagnostic *diag);
QWI_API QwiStatus qwimg_remap(const QwiView *src, QwiView *dst,
                            const QwiRemapParams *params,
                            const QwiOptions *options, QwiDiagnostic *diag);

/* Local 3x3 homogeneous inverse for perspective callers (Geometry exposes
 * affine inverses only).  h and out are row-major 9-double arrays; out may
 * alias h.  A singular or non-finite matrix is INVALID_ARGUMENT/NONFINITE. */
QWI_API QwiStatus qwimg_homography_inverse(const double h[9], double out[9]);

/* Canonical rounded destination size:
 *   max(1, floor((dim*num + den/2)/den)) for dim>=1, num>=1, den>=1.
 * Returns INVALID_ARGUMENT for zero den or overflow of the 64-bit computation. */
QWI_API QwiStatus qwimg_scale_size(uint32_t dim, uint32_t num, uint32_t den,
                                 uint32_t *out);

/* Plan a thumbnail pyramid.  sizes[0] = {width,height}; each next level uses
 * qwimg_scale_size(previous,1,2) in both axes.  max_levels includes level 0 and
 * must be >= 1.  sizes may be NULL to query only; out_count is required. */
QWI_API QwiStatus qwimg_pyramid_plan(uint32_t width, uint32_t height,
                                   uint32_t max_levels, QwiSize *sizes,
                                   uint32_t *out_count);

/* Build level_count reduced levels into levels[0..level_count-1].  levels[i]
 * holds plan size i+1 and is produced from the previous stage (source for
 * level 0, levels[i-1] afterwards).  All level views must have the same
 * type/channels/alpha, the exact planned dimensions, and must not overlap the
 * source or each other.  U8 delegates each reduction to Pixel; U16/F32 use
 * the native sampler (NEAREST/BILINEAR; AREA U8 only). */
QWI_API QwiStatus qwimg_thumbnail_pyramid(const QwiView *src, QwiView *levels,
                                        uint32_t level_count,
                                        const QwiPyramidParams *params,
                                        const QwiOptions *options,
                                        QwiDiagnostic *diag);

/* ------------------------------------------------------------------------- */
/* Filters and neighbourhood operators                                        */
/* ------------------------------------------------------------------------- */

typedef enum QwiFilterBorder {
    QWI_BORDER_CLAMP = 1,
    QWI_BORDER_REFLECT = 2,
    QWI_BORDER_ZERO = 3
} QwiFilterBorder;

/* General convolution on normalized samples (all channels as stored).  For
 * output (x,y), kernel (kx,ky) samples source at
 *   (x + kx - anchor_x, y + ky - anchor_y).
 * Accumulation is double, row-major kernel order, out = bias + sum/divisor.
 * divisor == 0 selects sum(kernel) when |sum| > 1e-12, otherwise 1.0.
 * bias and kernel weights are in normalized sample units; the result is
 * clamped to [0,1] and quantized (U8/U16 round-half-up; F32 clamped).
 * kernel dimensions are 1..255 with width*height <= 4096, anchor inside. */
typedef struct QwiConvolutionParams {
    const double *kernel;
    uint32_t width;
    uint32_t height;
    uint32_t anchor_x;
    uint32_t anchor_y;
    double divisor;
    double bias;
    QwiFilterBorder border;
} QwiConvolutionParams;

/* Box mean over (2*radius_x+1)x(2*radius_y+1) normalized samples, centre
 * anchor, divisor = window area, bias 0.  Radius 0..63; area <= 4096. */
typedef struct QwiBoxParams {
    uint32_t radius_x;
    uint32_t radius_y;
    QwiFilterBorder border;
} QwiBoxParams;

/* Separable Gaussian window exp(-(d^2)/(2*sigma^2)), radius 0..64, normalized
 * by its total weight, centre anchor, border CLAMP/REFLECT/ZERO.  ZERO counts
 * outside samples as zero while keeping the full weight sum (edges darken). */
typedef struct QwiGaussianParams {
    uint32_t radius;
    double sigma;
    QwiFilterBorder border;
} QwiGaussianParams;

/* Per-channel median of the (2*radius+1)^2 window, radius 0..63.  The window
 * values are normalized doubles; the middle value of the odd window is
 * emitted.  Workspace = window_area*sizeof(double) when radius>0. */
typedef struct QwiMedianParams {
    uint32_t radius;
    QwiFilterBorder border;
} QwiMedianParams;

/* Per-channel bilateral filter using spatial sigma_space (pixels) and range
 * sigma_color (normalized units); weights are the product of both Gaussians.
 * All stored channels (including alpha) are filtered independently. */
typedef struct QwiBilateralParams {
    uint32_t radius;
    double sigma_space;
    double sigma_color;
    QwiFilterBorder border;
} QwiBilateralParams;

/* Sharpen: kernel center 1+4*amount, four axial neighbours -amount, divisor
 * 1, bias 0.  amount must be finite and >= 0 (0 copies exactly by identity). */
typedef struct QwiSharpenParams {
    double amount;
    QwiFilterBorder border;
} QwiSharpenParams;

typedef enum QwiLaplacianKind {
    QWI_LAPLACIAN_4 = 1,
    QWI_LAPLACIAN_8 = 2
} QwiLaplacianKind;

/* Laplacian: kind 4 uses 4 axial +1 and center -4; kind 8 uses 8 neighbours
 * +1 and center -8; divisor 1.  out = bias + scale*sum normalized, clamped. */
typedef struct QwiLaplacianParams {
    QwiLaplacianKind kind;
    double scale;
    double bias;
    QwiFilterBorder border;
} QwiLaplacianParams;

QWI_API QwiStatus qwimg_filter_convolve(const QwiView *src, QwiView *dst,
                                      const QwiConvolutionParams *params,
                                      const QwiOptions *options,
                                      QwiDiagnostic *diag);
QWI_API QwiStatus qwimg_filter_box(const QwiView *src, QwiView *dst,
                                 const QwiBoxParams *params,
                                 const QwiOptions *options, QwiDiagnostic *diag);
QWI_API QwiStatus qwimg_filter_gaussian(const QwiView *src, QwiView *dst,
                                      const QwiGaussianParams *params,
                                      const QwiOptions *options,
                                      QwiDiagnostic *diag);
QWI_API QwiStatus qwimg_filter_median(const QwiView *src, QwiView *dst,
                                    const QwiMedianParams *params,
                                    const QwiOptions *options,
                                    QwiDiagnostic *diag);
QWI_API QwiStatus qwimg_filter_bilateral(const QwiView *src, QwiView *dst,
                                       const QwiBilateralParams *params,
                                       const QwiOptions *options,
                                       QwiDiagnostic *diag);
QWI_API QwiStatus qwimg_filter_sharpen(const QwiView *src, QwiView *dst,
                                     const QwiSharpenParams *params,
                                     const QwiOptions *options,
                                     QwiDiagnostic *diag);
QWI_API QwiStatus qwimg_filter_laplacian(const QwiView *src, QwiView *dst,
                                       const QwiLaplacianParams *params,
                                       const QwiOptions *options,
                                       QwiDiagnostic *diag);

/* ------------------------------------------------------------------------- */
/* Enhancement                                                                */
/* ------------------------------------------------------------------------- */

/* Color-owned transfer functions.  Only sRGB decode/encode is used by
 * qwimg_enhance_gamma; PQ/HLG are exposed only where Color provides them.  No
 * arbitrary power-law exponent is implemented by ImgProc. */
typedef enum QwiTransferMode {
    QWI_TRANSFER_SRGB_DECODE = 1,
    QWI_TRANSFER_SRGB_ENCODE = 2,
    QWI_TRANSFER_PQ_EOTF = 3,
    QWI_TRANSFER_PQ_OETF = 4,
    QWI_TRANSFER_HLG_OETF = 5,
    QWI_TRANSFER_HLG_INVERSE_OETF = 6
} QwiTransferMode;

typedef struct QwiBrightnessParams {
    double amount; /* normalized additive offset, finite */
} QwiBrightnessParams;

/* out = (in - pivot) * factor + pivot, normalized.  factor finite >= 0;
 * pivot finite in [0,1] (typically 0.5). */
typedef struct QwiContrastParams {
    double factor;
    double pivot;
} QwiContrastParams;

/* Apply a Color transfer function to stored color samples.  U8/U16 samples
 * are normalized before the transfer and re-quantized after; F32 samples are
 * [0,1] and clamped.  Alpha is never changed.  sRGB is the only mode used by
 * the gamma convenience path; all six Color transfer modes are available. */
typedef struct QwiGammaParams {
    QwiTransferMode mode;
} QwiGammaParams;

/* Histogram of color channels (gray: 1; RGB/RGBA: R,G,B; alpha excluded).
 * bins[channel*bin_count + b] is filled.  For U8/U16 bin = floor(value *
 * bin_count / (max+1)); for F32 bin = min(bin_count-1, floor(value*bin_count)).
 * bin_count is 1..65536; counts fit in uint64_t.  u64 bins are caller-owned
 * output: validation failures leave them untouched; start/cancel/error after
 * processing starts zeroes the channel*bin_count entries. */
QWI_API QwiStatus qwimg_enhance_histogram(const QwiView *src, uint64_t *bins,
                                        uint32_t bin_count,
                                        const QwiOptions *options,
                                        QwiDiagnostic *diag);

/* Per-channel histogram equalisation.  U8/U16 only (F32 UNSUPPORTED):
 * bin = value, cdf over the full range, out = (cdf-cdf_min)/(N-cdf_min)
 * mapped to the sample range; constant images are unchanged.  Alpha is
 * preserved; premultiplied colour is clamped to alpha.  Workspace =
 * range*(sizeof(uint64_t)+color_channels*sizeof(double)) (range 256 or
 * 65536; color_channels is 1 for gray and 3 for RGB/RGBA). */
QWI_API QwiStatus qwimg_enhance_equalize(const QwiView *src, QwiView *dst,
                                       const QwiOptions *options,
                                       QwiDiagnostic *diag);

/* Contrast-limited adaptive histogram equalisation.  U8/U16 only (F32
 * UNSUPPORTED).  The image is divided into tile_columns x tile_rows equal
 * continuous tiles; each tile/channel uses 256 bins (U16: value>>8), clipped
 * at max(1, clip_limit * tile_pixels / 256) when clip_limit > 0 (0 disables
 * clipping), excess redistributed evenly, CDF LUT built, and LUTs bilinearly
 * interpolated at pixel centres between tile centres.  Alpha is preserved and
 * premultiplied colour is clamped to alpha.  Parameters: tile_columns/rows
 * 1..16, clip_limit finite >= 0.  Workspace = tiles*color_channels*256*
 * sizeof(double) + 256*sizeof(uint64_t). */
typedef struct QwiClaheParams {
    uint32_t tile_columns;
    uint32_t tile_rows;
    double clip_limit;
} QwiClaheParams;

/* Illumination normalisation using Color's sRGB transfer primitives.  The
 * stored samples are interpreted as sRGB-encoded colour; per color channel
 * linearly decoded values are averaged over a clamped (2*radius+1)^2 box and
 * divided by that local mean, then multiplied by target (normalized), clamped
 * and sRGB-encoded again.  Radius 1..64, target finite in (0,1].  Alpha is
 * preserved; premultiplied RGBA is UNSUPPORTED.  F32 is stored as sRGB-encoded
 * normalized samples. */
typedef struct QwiIlluminationParams {
    uint32_t radius;
    double target;
} QwiIlluminationParams;

QWI_API QwiStatus qwimg_enhance_brightness(const QwiView *src, QwiView *dst,
                                         const QwiBrightnessParams *params,
                                         const QwiOptions *options,
                                         QwiDiagnostic *diag);
QWI_API QwiStatus qwimg_enhance_contrast(const QwiView *src, QwiView *dst,
                                       const QwiContrastParams *params,
                                       const QwiOptions *options,
                                       QwiDiagnostic *diag);
QWI_API QwiStatus qwimg_enhance_gamma(const QwiView *src, QwiView *dst,
                                    const QwiGammaParams *params,
                                    const QwiOptions *options,
                                    QwiDiagnostic *diag);
QWI_API QwiStatus qwimg_enhance_clahe(const QwiView *src, QwiView *dst,
                                    const QwiClaheParams *params,
                                    const QwiOptions *options,
                                    QwiDiagnostic *diag);
QWI_API QwiStatus qwimg_enhance_illumination(const QwiView *src, QwiView *dst,
                                           const QwiIlluminationParams *params,
                                           const QwiOptions *options,
                                           QwiDiagnostic *diag);

/* ------------------------------------------------------------------------- */
/* Binary thresholding and morphology                                         */
/* ------------------------------------------------------------------------- */

typedef enum QwiThresholdMode {
    QWI_THRESHOLD_FIXED = 1,
    QWI_THRESHOLD_ADAPTIVE_MEAN = 2,
    QWI_THRESHOLD_OTSU = 3
} QwiThresholdMode;

/* Fixed: foreground when value > threshold (strict, so equality is
 * background).  Adaptive mean: threshold = local mean + offset, foreground
 * when value > that; the mean uses a clamped (2*radius+1)^2 box.  Otsu: the
 * between-class variance maximising histogram threshold; foreground when
 * value > threshold.  Values and thresholds are in native sample units
 * (U8 0..255, U16 0..65535, F32 0..1).  For RGB/RGBA the scalar is the
 * BT.601 luma 0.299R+0.587G+0.114B of stored normalized colour; gray uses
 * its sample.  Output is 0 or max (255/65535/1.0) for each color channel
 * (premultiplied RGBA uses alpha as the foreground value), alpha is copied
 * unchanged.  Threshold field must be finite and in range for FIXED; offset
 * finite for ADAPTIVE; radius 1..64 for ADAPTIVE.  Otsu/adaptive workspace:
 * 256/65536/256-bin histogram or (w+1)*(h+1)*8-byte integral image. */
typedef struct QwiThresholdParams {
    QwiThresholdMode mode;
    double threshold;
    uint32_t radius;
    double offset;
} QwiThresholdParams;

QWI_API QwiStatus qwimg_threshold(const QwiView *src, QwiView *dst,
                                const QwiThresholdParams *params,
                                const QwiOptions *options, QwiDiagnostic *diag);

typedef enum QwiMorphOp {
    QWI_MORPH_ERODE = 1,
    QWI_MORPH_DILATE = 2,
    QWI_MORPH_OPEN = 3,
    QWI_MORPH_CLOSE = 4,
    QWI_MORPH_GRADIENT = 5,
    QWI_MORPH_TOPHAT = 6,
    QWI_MORPH_BLACKHAT = 7
} QwiMorphOp;

/* Binary structure element.  When mask is NULL every element of the
 * width x height rectangle is included; otherwise mask[kx + ky*width] is
 * nonzero for included elements.  The anchor is the element position aligned
 * with the output pixel; neighbour = source(x + kx - anchor_x,
 * y + ky - anchor_y).  width/height 1..255 with area <= 4096, anchor inside,
 * at least one included element.  Edge CLAMP/REFLECT/ZERO only.
 *
 * Erode/dilate take the per-channel minimum/maximum of normalized samples.
 * Gradient = dilate - erode; open/close are the usual erosion/dilation
 * compositions; top-hat = src - open; black-hat = close - src (clamped to
 * [0,1]).  Alpha is preserved unchanged; premultiplied colour is clamped to
 * alpha.  Workspace is 0 for erode/dilate/gradient and
 * width*height*channels*sample_size bytes for open/close/top-hat/black-hat
 * (one tight temporary view). */
typedef struct QwiStructElem {
    uint32_t width;
    uint32_t height;
    uint32_t anchor_x;
    uint32_t anchor_y;
    const uint8_t *mask;
} QwiStructElem;

typedef struct QwiMorphParams {
    QwiMorphOp op;
    QwiStructElem elem;
    QwiEdgeMode edge;
} QwiMorphParams;

QWI_API QwiStatus qwimg_morphology(const QwiView *src, QwiView *dst,
                                 const QwiMorphParams *params,
                                 const QwiOptions *options, QwiDiagnostic *diag);

/* ------------------------------------------------------------------------- */
/* Compositing and region replacement                                         */
/* ------------------------------------------------------------------------- */

/* Source-over at destination offset (x,y); source pixels outside dst are
 * clipped and destination pixels outside the source rectangle are unchanged
 * bit-for-bit.  opacity is 0 (fully transparent skip) .. 255 (opaque).
 * src and dst must have the same type/channels/alpha (no format conversion);
 * alpha NONE sources are opaque per-pixel coverage.  U8 delegates the blend
 * to qwpixel_composite; U16/F32 use the equivalent normalized double
 * formulas with round-half-up.  Alpha mode semantics are preserved. */
typedef struct QwiCompositeParams {
    int32_t x;
    int32_t y;
    uint8_t opacity;
} QwiCompositeParams;

QWI_API QwiStatus qwimg_composite_over(const QwiView *src, QwiView *dst,
                                     const QwiCompositeParams *params,
                                     const QwiOptions *options,
                                     QwiDiagnostic *diag);

/* Masked source-over: mask is a one-channel (gray) view with src dimensions,
 * U8/U16/F32/NONE; mask value m scales the source coverage by m/max, then
 * opacity.  U8 uses a temporary masked source and qwpixel_composite (so the
 * blend kernel stays Pixel); U16/F32 use the normalized formula.  mask must
 * not overlap src or dst.  Workspace for U8 is a tight 4-byte-per-source-pixel
 * temporary (width*height*4); U16/F32 require no workspace. */
typedef struct QwiMaskCompositeParams {
    int32_t x;
    int32_t y;
    uint8_t opacity;
    const QwiView *mask;
} QwiMaskCompositeParams;

QWI_API QwiStatus qwimg_composite_masked(const QwiView *src, QwiView *dst,
                                       const QwiMaskCompositeParams *params,
                                       const QwiOptions *options,
                                       QwiDiagnostic *diag);

/* Feathered source-over: coverage is the product of linear ramps on the four
 * source borders; ramp(d,m) = 1 when m==0, else min(1, d/m) where d is the
 * distance in pixels from that border (d=0 at the outermost edge pixel).
 * left+right <= src.width and top+bottom <= src.height required. */
typedef struct QwiFeatherCompositeParams {
    int32_t x;
    int32_t y;
    uint8_t opacity;
    uint32_t left;
    uint32_t top;
    uint32_t right;
    uint32_t bottom;
} QwiFeatherCompositeParams;

QWI_API QwiStatus qwimg_composite_feather(const QwiView *src, QwiView *dst,
                                        const QwiFeatherCompositeParams *params,
                                        const QwiOptions *options,
                                        QwiDiagnostic *diag);

/* Replace dst_rect of dst with src_rect of src without blending.  Rectangle
 * dimensions must match, must lie fully inside their views and not overlap;
 * all samples are copied losslessly.  U8 uses qwpixel_crop into a temporary
 * tight rectangle (so unselected destination samples and padding remain
 * untouched); U16/F32 copy active samples directly.  Workspace for U8 is
 * width*height*channels*type_size of the rectangle. */
typedef struct QwiRegionReplaceParams {
    QwiRect src_rect;
    QwiRect dst_rect;
} QwiRegionReplaceParams;

QWI_API QwiStatus qwimg_region_replace(const QwiView *src, QwiView *dst,
                                     const QwiRegionReplaceParams *params,
                                     const QwiOptions *options,
                                     QwiDiagnostic *diag);

/* ------------------------------------------------------------------------- */
/* Append-only scan helpers                                                   */
/*                                                                           */
/* The existing geometry and enhancement entry points above keep their        */
/* defaults unchanged.  The following scan-specific variants are additive    */
/* and operate on U8 single-channel, alpha NONE views (the old Gray8 scan    */
/* domain); other formats return QWI_ERR_UNSUPPORTED.  They use the same     */
/* QwiOptions budgets/workspace/allocator/cancellation and failure rules as  */
/* the existing operations: preflight failures leave dst untouched, and any  */
/* non-OK result after processing starts zeroes dst.                         */
/* ------------------------------------------------------------------------- */

/* Legacy-compatible tiled illumination flattening.  Defaults reproduce the
 * old Image scan_tone policy byte-for-byte: tile_size=64, tile_percentile=90
 * (rank=ceil(percentile*samples/100)), target_floor=128, background_floor=80,
 * smooth_radius=1 (3x3), stored-domain integer gain with clamped 255. */
typedef struct QwiFlattenIlluminationParams {
    size_t struct_size;
    uint32_t tile_size;          /* default 64; 8..512 */
    uint32_t tile_percentile;    /* default 90; 1..100 */
    uint32_t target_floor;       /* default 128; 0..255 */
    uint32_t background_floor;   /* default 80; 1..255 */
    uint32_t smooth_radius;      /* default 1; 0..4 */
} QwiFlattenIlluminationParams;

QWI_API void qwimg_flatten_illumination_params_init(
    QwiFlattenIlluminationParams *params);
QWI_API QwiStatus qwimg_flatten_illumination(
    const QwiView *src, QwiView *dst,
    const QwiFlattenIlluminationParams *params,
    const QwiOptions *options, QwiDiagnostic *diag);

/* Coordinate convention for the scan geometry variants.  CONTINUOUS uses A1
 * display coordinates: destination pixel centres (x+0.5,y+0.5), image extent
 * [0,W]x[0,H].  PIXEL_INDEX uses integer destination coordinates/index
 * centres matching the old Image scan sampling helpers. */
typedef enum QwiScanCoordinateMode {
    QWI_SCAN_COORDS_CONTINUOUS = 1,
    QWI_SCAN_COORDS_PIXEL_INDEX = 2
} QwiScanCoordinateMode;

/* Fill-aware rotation for U8 gray.  Positive angle_degrees is CLOCKWISE in
 * stored top-down coordinates (same sign convention as qwimg_rotate).
 * CONTINUOUS rotates about (srcW/2,srcH/2)->(dstW/2,dstH/2); PIXEL_INDEX
 * rotates about ((srcW-1)/2,(srcH-1)/2)->((dstW-1)/2,(dstH-1)/2), matching
 * the historical scan rotation when the caller passes the clockwise
 * correction angle.  Samples outside the source (or with non-finite mapping)
 * receive fill_value.  NEAREST and BILINEAR are supported; AREA is not. */
typedef struct QwiScanRotateParams {
    size_t struct_size;
    double angle_degrees;        /* positive clockwise; finite */
    QwiSampleMode mode;          /* default BILINEAR; NEAREST allowed */
    QwiScanCoordinateMode coordinates; /* default CONTINUOUS */
    uint8_t fill_value;          /* default 255 */
} QwiScanRotateParams;

QWI_API void qwimg_scan_rotate_params_init(QwiScanRotateParams *params);

/* Symmetric rotated canvas bounds for a finite angle:
 *   outW=max(srcW,ceil(srcW*|cos|+srcH*|sin|)),
 *   outH=max(srcH,ceil(srcH*|cos|+srcW*|sin|)).
 * Outputs are untouched on failure.  The old scan helper used signed cosine
 * and only succeeded for the scan-domain vectors (|angle| < 90 degrees; the
 * non-square +/-5, +/-10, +/-35 and 90 cases are frozen and byte-matched by
 * qwimg_scan_rotate_u8 with PIXEL_INDEX).  For larger angles this API is the
 * deterministic symmetric extension, not an old-vector equality claim. */
QWI_API QwiStatus qwimg_scan_rotate_bounds(
    uint32_t source_width, uint32_t source_height, double angle_degrees,
    uint32_t *out_width, uint32_t *out_height);

QWI_API QwiStatus qwimg_scan_rotate_u8(
    const QwiView *src, QwiView *dst, const QwiScanRotateParams *params,
    const QwiOptions *options, QwiDiagnostic *diag);

/* Fill-aware perspective sampling for U8 gray.  H maps destination to source
 * in the selected coordinate convention.  CONTINUOUS uses destination centres
 * (x+0.5,y+0.5) and treats w<=0/non-finite as fill; PIXEL_INDEX uses integer
 * destination coordinates and the historical |w|<1e-10/outside check.  The
 * existing qwimg_perspective defaults (continuous, zero for w<=0) are unchanged. */
typedef struct QwiScanPerspectiveParams {
    size_t struct_size;
    double H[9];                 /* row-major; default identity */
    QwiSampleMode mode;          /* default BILINEAR; NEAREST allowed */
    QwiScanCoordinateMode coordinates; /* params_init default CONTINUOUS */
    uint8_t fill_value;          /* params_init default 255 */
} QwiScanPerspectiveParams;

QWI_API void qwimg_scan_perspective_params_init(
    QwiScanPerspectiveParams *params);
QWI_API QwiStatus qwimg_scan_perspective_u8(
    const QwiView *src, QwiView *dst,
    const QwiScanPerspectiveParams *params,
    const QwiOptions *options, QwiDiagnostic *diag);

/* Streaming per-column vertical remap for U8 gray.  column_dy is a borrowed
 * array of dst->width doubles; no W*H coordinate maps are built.  For each
 * destination column x and row y:
 *   CONTINUOUS: source = (x+0.5, y+0.5 + column_dy[x])
 *   PIXEL_INDEX: source = (x, y + column_dy[x])
 * Source and destination must have the same dimensions.  Outside samples
 * receive fill_value.  Workspace is zero; column_dy bytes are counted in
 * max_bytes in addition to source and destination. */
typedef struct QwiScanColumnRemapParams {
    size_t struct_size;
    const double *column_dy;     /* dst->width entries; borrowed */
    QwiSampleMode mode;          /* default BILINEAR; NEAREST allowed */
    QwiScanCoordinateMode coordinates; /* params_init default CONTINUOUS */
    uint8_t fill_value;          /* params_init default 255 */
} QwiScanColumnRemapParams;

QWI_API void qwimg_scan_column_remap_params_init(
    QwiScanColumnRemapParams *params);
QWI_API QwiStatus qwimg_scan_remap_columns_u8(
    const QwiView *src, QwiView *dst,
    const QwiScanColumnRemapParams *params,
    const QwiOptions *options, QwiDiagnostic *diag);

#ifdef __cplusplus
}
#endif

#endif /* QUIREWISE_IMGPROC_IMGPROC_H */
