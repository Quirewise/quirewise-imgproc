#ifndef QUIREWISE_IMGPROC_INTERNAL_H
#define QUIREWISE_IMGPROC_INTERNAL_H

#include "quirewise/imgproc/imgproc.h"

#include <quirewise/color/color.h>
#include <quirewise/pixel/pixel.h>

#include <math.h>
#include <stddef.h>
#include <stdint.h>

#define QWIP_LOCAL_INVALID (-1)
#define QWIP_LOCAL_UNSUPPORTED (-2)

typedef struct QwipOpts {
    size_t max_pixels;
    size_t max_bytes;
    size_t max_workspace;
    void *workspace;
    size_t workspace_bytes;
    QwiAllocFn alloc;
    QwiFreeFn free_fn;
    void *user;
    QwiCancelFn cancel;
    void *cancel_ctx;
} QwipOpts;

typedef struct QwipStats {
    uint32_t loss_flags;
    uint64_t clipped;
} QwipStats;

typedef struct QwipScratch {
    unsigned char *data;
    void *owned;
    size_t bytes;
} QwipScratch;

/* core */
int qwip_diag_prepare(QwiDiagnostic *diag, QwiOperation op);
QwiStatus qwip_fail(QwiDiagnostic *diag, QwiOperation op, QwiStatus status,
                    QwiDiagnosticCode code, uint64_t offset, uint64_t value,
                    uint64_t limit, uint64_t required, const char *detail);
void qwip_succeed(QwiDiagnostic *diag, QwipStats *stats);
QwiStatus qwip_resolve_options(const QwiOptions *in, QwipOpts *out,
                               QwiDiagnostic *diag, QwiOperation op);
QwiStatus qwip_view_validate(const QwiView *view, const char *name,
                             QwiDiagnostic *diag, QwiOperation op);
int qwip_same_format(const QwiView *a, const QwiView *b);
int qwip_overlap(const QwiView *a, const QwiView *b);
QwiStatus qwip_budget(const QwipOpts *opts, const QwiView *src,
                      const QwiView *dst, size_t required,
                      QwiDiagnostic *diag, QwiOperation op);
QwiStatus qwip_scratch_acquire(const QwipOpts *opts, size_t required,
                               QwipScratch *out, QwiDiagnostic *diag,
                               QwiOperation op);
void qwip_scratch_release(const QwipOpts *opts, QwipScratch *scratch);
int qwip_cancel_requested(const QwipOpts *opts);
QwiStatus qwip_preflight_cancel(const QwipOpts *opts, QwiDiagnostic *diag,
                                QwiOperation op);
void qwip_zero_view(QwiView *view);
QwiStatus qwip_check_finite_input(const QwiView *view, const QwipOpts *opts,
                                  QwiDiagnostic *diag, QwiOperation op,
                                  const char *name);
QwiStatus qwip_status_from_pixel(QwPixelStatus status);

size_t qwip_row_active_bytes(const QwiView *view);
size_t qwip_pixel_bytes(const QwiView *view);
double qwip_read_norm(const QwiView *view, uint32_t x, uint32_t y,
                      uint32_t channel);
float qwip_read_f32(const QwiView *view, uint32_t x, uint32_t y,
                    uint32_t channel);
void qwip_write_raw_pixel(QwiView *dst, uint32_t x, uint32_t y,
                          const uint8_t *pixel);
void qwip_copy_raw_pixel(const QwiView *src, uint32_t sx, uint32_t sy,
                         QwiView *dst, uint32_t dx, uint32_t dy);
double qwip_clamp01(double value);
int qwip_is_integer(const QwiView *view);
double qwip_max_for_type(QwiSampleType type);
QwiStatus qwip_check_pair(const QwiView *src, QwiView *dst, QwiOperation op,
                          QwiDiagnostic *diag);

/* stats/output */
void qwip_stats_init(QwipStats *stats);
void qwip_emit_pixel(QwiView *dst, uint32_t x, uint32_t y,
                     const double values[4], QwipStats *stats);
void qwip_emit_pixel_q(QwiView *dst, uint32_t x, uint32_t y,
                       const double values[4], QwipStats *stats,
                       int quantize_flag);

/* sampling/mapping */
int qwip_filter_index(QwiEdgeMode edge, int64_t v, uint32_t dim);
int qwip_pixel_format_for(const QwiView *view, QwPixelFormat *format);
int qwip_to_pixel_image(const QwiView *view, QwPixelImage *image);
QwPixelAffine qwip_matrix_to_pixel_affine(const QwgMatrix *m);
int qwip_matrix_finite(const QwgMatrix *m);
int qwip_sampling_edge_valid(QwiEdgeMode edge);
int qwip_filter_border_valid(QwiFilterBorder border);
QwiStatus qwip_generic_sample_bilinear(const QwiView *src, double sx,
                                       double sy, QwiEdgeMode edge,
                                       double values[4], QwipStats *stats);

/* geometry internals */
QwiStatus qwip_geom_native_affine(const QwiView *src, QwiView *dst,
                                  const QwgMatrix *matrix, QwiSampleMode mode,
                                  QwiEdgeMode edge, const QwipOpts *opts,
                                  QwipStats *stats, QwiDiagnostic *diag,
                                  QwiOperation op);
QwiStatus qwip_geom_pixel_affine(const QwiView *src, QwiView *dst,
                                 const QwgMatrix *matrix, QwiSampleMode mode,
                                 QwiEdgeMode edge, const QwipOpts *opts,
                                 QwiDiagnostic *diag, QwiOperation op,
                                 QwipStats *stats);

/* scan helper internals */
int qwip_scan_flatten_params(const QwiFlattenIlluminationParams *in,
                             QwiFlattenIlluminationParams *out);
size_t qwip_scan_flatten_workspace(uint32_t width, uint32_t height,
                                   const QwiFlattenIlluminationParams *p);

/* filter internals */
QwiStatus qwip_convolution_apply(const QwiView *src, QwiView *dst,
                                 const double *kernel, uint32_t kw,
                                 uint32_t kh, uint32_t ax, uint32_t ay,
                                 double divisor, double bias,
                                 QwiFilterBorder border, const QwipOpts *opts,
                                 QwipStats *stats, QwiDiagnostic *diag,
                                 QwiOperation op);

/* enhancement internals */
QwiStatus qwip_transfer_apply(double input, QwiTransferMode mode,
                              double *output);
int qwip_color_channels(const QwiView *view);
int qwip_is_premultiplied_rgba(const QwiView *view);

#endif /* QUIREWISE_IMGPROC_INTERNAL_H */
