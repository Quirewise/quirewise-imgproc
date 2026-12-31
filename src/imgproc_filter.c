/* quirewise-imgproc filters: convolution, box, Gaussian, median, bilateral,
 * sharpen and Laplacian.  All arithmetic is normalized double; alpha channels
 * are filtered as stored and premultiplied colour is clamped to alpha on
 * output. */

#include "imgproc_internal.h"

#include <stdlib.h>
#include <string.h>

static QwiEdgeMode filter_edge(QwiFilterBorder border) {
    switch (border) {
    case QWI_BORDER_REFLECT: return QWI_EDGE_REFLECT;
    case QWI_BORDER_ZERO: return QWI_EDGE_ZERO;
    default: return QWI_EDGE_CLAMP;
    }
}

static QwiStatus filter_prepare(const QwiView *src, QwiView *dst,
                                QwiOperation op, const QwiOptions *options,
                                QwiDiagnostic *diag, QwipOpts *opts,
                                QwipStats *stats) {
    QwiStatus st;
    if (!qwip_diag_prepare(diag, op)) return QWI_ERR_INVALID_ARGUMENT;
    st = qwip_resolve_options(options, opts, diag, op);
    if (st != QWI_OK) return st;
    st = qwip_check_pair(src, dst, op, diag);
    if (st != QWI_OK) return st;
    if (src->width != dst->width || src->height != dst->height) {
        return qwip_fail(diag, op, QWI_ERR_INVALID_ARGUMENT, QWI_DIAG_PARAM,
                         0, 0, 0, 0,
                         "filter source and destination dimensions must match");
    }
    qwip_stats_init(stats);
    return QWI_OK;
}

static QwiStatus filter_start(const QwiView *src, QwiView *dst,
                              const QwipOpts *opts, size_t required,
                              QwiDiagnostic *diag, QwiOperation op) {
    QwiStatus st;
    st = qwip_budget(opts, src, dst, required, diag, op);
    if (st != QWI_OK) return st;
    st = qwip_check_finite_input(src, opts, diag, op, "source");
    if (st != QWI_OK) return st;
    return qwip_preflight_cancel(opts, diag, op);
}

static QwiStatus filter_cancel(QwiView *dst, uint32_t y, QwiDiagnostic *diag,
                               QwiOperation op, const char *what) {
    if (y > 0u) qwip_zero_view(dst);
    return qwip_fail(diag, op, QWI_ERR_CANCELLED, QWI_DIAG_CANCELLED, 0, y, 0,
                     0, what);
}

static QwiStatus filter_copy_identity(const QwiView *src, QwiView *dst,
                                      const QwipOpts *opts, QwipStats *stats,
                                      QwiDiagnostic *diag, QwiOperation op) {
    uint32_t x;
    uint32_t y;
    for (y = 0; y < dst->height; ++y) {
        if (qwip_cancel_requested(opts)) {
            return filter_cancel(dst, y, diag, op,
                                 "cancellation requested during filter copy");
        }
        for (x = 0; x < dst->width; ++x) {
            qwip_copy_raw_pixel(src, x, y, dst, x, y);
        }
    }
    qwip_succeed(diag, stats);
    return QWI_OK;
}

QwiStatus qwip_convolution_apply(const QwiView *src, QwiView *dst,
                                 const double *kernel, uint32_t kw,
                                 uint32_t kh, uint32_t ax, uint32_t ay,
                                 double divisor, double bias,
                                 QwiFilterBorder border, const QwipOpts *opts,
                                 QwipStats *stats, QwiDiagnostic *diag,
                                 QwiOperation op) {
    QwiEdgeMode edge = filter_edge(border);
    uint32_t x;
    uint32_t y;
    for (y = 0; y < dst->height; ++y) {
        if (qwip_cancel_requested(opts)) {
            return filter_cancel(dst, y, diag, op,
                                 "cancellation requested during convolution");
        }
        for (x = 0; x < dst->width; ++x) {
            double values[4] = {0.0, 0.0, 0.0, 0.0};
            uint32_t c;
            for (c = 0; c < dst->channels; ++c) {
                double sum = 0.0;
                uint32_t ky;
                for (ky = 0; ky < kh; ++ky) {
                    int sy = qwip_filter_index(edge,
                                               (int64_t)y + (int64_t)ky -
                                                   (int64_t)ay,
                                               src->height);
                    if (sy < 0) continue;
                    {
                        uint32_t kx;
                        for (kx = 0; kx < kw; ++kx) {
                            int sx = qwip_filter_index(
                                edge, (int64_t)x + (int64_t)kx - (int64_t)ax,
                                src->width);
                            if (sx < 0) continue;
                            sum += kernel[(size_t)ky * kw + kx] *
                                   qwip_read_norm(src, (uint32_t)sx,
                                                  (uint32_t)sy, c);
                        }
                    }
                }
                values[c] = bias + sum / divisor;
            }
            qwip_emit_pixel(dst, x, y, values, stats);
        }
    }
    return QWI_OK;
}

QwiStatus qwimg_filter_convolve(const QwiView *src, QwiView *dst,
                              const QwiConvolutionParams *params,
                              const QwiOptions *options,
                              QwiDiagnostic *diag) {
    QwipOpts opts;
    QwipStats stats;
    QwiStatus st;
    double divisor;
    double ksum = 0.0;
    uint64_t area;
    uint32_t i;
    if (!qwip_diag_prepare(diag, QWI_OP_CONVOLVE)) return QWI_ERR_INVALID_ARGUMENT;
    st = filter_prepare(src, dst, QWI_OP_CONVOLVE, options, diag, &opts, &stats);
    if (st != QWI_OK) return st;
    if (params == NULL || params->kernel == NULL || params->width == 0u ||
        params->height == 0u || params->width > 255u || params->height > 255u ||
        params->anchor_x >= params->width || params->anchor_y >= params->height ||
        !qwip_filter_border_valid(params->border)) {
        return qwip_fail(diag, QWI_OP_CONVOLVE, QWI_ERR_INVALID_ARGUMENT,
                         QWI_DIAG_PARAM, 0, 0, 0, 0,
                         "convolution kernel dimensions/anchor/border are invalid");
    }
    area = (uint64_t)params->width * params->height;
    if (area > 4096u) {
        return qwip_fail(diag, QWI_OP_CONVOLVE, QWI_ERR_RESOURCE_LIMIT,
                         QWI_DIAG_PARAM, 0, area, 4096, 0,
                         "convolution kernel area exceeds 4096");
    }
    for (i = 0; i < (uint32_t)area; ++i) {
        if (!isfinite(params->kernel[i])) {
            return qwip_fail(diag, QWI_OP_CONVOLVE, QWI_ERR_NONFINITE,
                             QWI_DIAG_NONFINITE, (uint64_t)i, 0, 0, 0,
                             "convolution kernel has a non-finite weight");
        }
        ksum += params->kernel[i];
    }
    if (!isfinite(ksum)) {
        return qwip_fail(diag, QWI_OP_CONVOLVE, QWI_ERR_NONFINITE,
                         QWI_DIAG_NONFINITE, 0, 0, 0, 0,
                         "convolution kernel sum is not finite");
    }
    if (!isfinite(params->divisor) || !isfinite(params->bias)) {
        return qwip_fail(diag, QWI_OP_CONVOLVE, QWI_ERR_NONFINITE,
                         QWI_DIAG_NONFINITE, 0, 0, 0, 0,
                         "convolution divisor and bias must be finite");
    }
    if (params->divisor == 0.0) {
        divisor = fabs(ksum) > 1e-12 ? ksum : 1.0;
    } else {
        divisor = params->divisor;
    }
    if (divisor == 0.0) divisor = 1.0;
    st = filter_start(src, dst, &opts, 0u, diag, QWI_OP_CONVOLVE);
    if (st != QWI_OK) return st;
    st = qwip_convolution_apply(src, dst, params->kernel, params->width,
                                params->height, params->anchor_x,
                                params->anchor_y, divisor, params->bias,
                                params->border, &opts, &stats, diag,
                                QWI_OP_CONVOLVE);
    if (st != QWI_OK) return st;
    qwip_succeed(diag, &stats);
    return QWI_OK;
}

QwiStatus qwimg_filter_box(const QwiView *src, QwiView *dst,
                         const QwiBoxParams *params,
                         const QwiOptions *options, QwiDiagnostic *diag) {
    QwipOpts opts;
    QwipStats stats;
    QwiStatus st;
    QwiEdgeMode edge;
    uint32_t x;
    uint32_t y;
    uint64_t area;
    if (!qwip_diag_prepare(diag, QWI_OP_BOX)) return QWI_ERR_INVALID_ARGUMENT;
    st = filter_prepare(src, dst, QWI_OP_BOX, options, diag, &opts, &stats);
    if (st != QWI_OK) return st;
    if (params == NULL || params->radius_x > 63u || params->radius_y > 63u ||
        !qwip_filter_border_valid(params->border)) {
        return qwip_fail(diag, QWI_OP_BOX, QWI_ERR_INVALID_ARGUMENT,
                         QWI_DIAG_PARAM, 0, 0, 0, 0,
                         "box radius/border are invalid");
    }
    area = (uint64_t)(2u * params->radius_x + 1u) *
           (uint64_t)(2u * params->radius_y + 1u);
    if (area > 4096u) {
        return qwip_fail(diag, QWI_OP_BOX, QWI_ERR_RESOURCE_LIMIT,
                         QWI_DIAG_PARAM, 0, area, 4096, 0,
                         "box window area exceeds 4096");
    }
    st = filter_start(src, dst, &opts, 0u, diag, QWI_OP_BOX);
    if (st != QWI_OK) return st;
    if (params->radius_x == 0u && params->radius_y == 0u) {
        return filter_copy_identity(src, dst, &opts, &stats, diag, QWI_OP_BOX);
    }
    edge = filter_edge(params->border);
    for (y = 0; y < dst->height; ++y) {
        if (qwip_cancel_requested(&opts)) {
            return filter_cancel(dst, y, diag, QWI_OP_BOX,
                                 "cancellation requested during box filter");
        }
        for (x = 0; x < dst->width; ++x) {
            double values[4] = {0.0, 0.0, 0.0, 0.0};
            uint32_t c;
            for (c = 0; c < dst->channels; ++c) {
                double sum = 0.0;
                int64_t dy;
                for (dy = -(int64_t)params->radius_y;
                     dy <= (int64_t)params->radius_y; ++dy) {
                    int sy = qwip_filter_index(edge, (int64_t)y + dy,
                                               src->height);
                    if (sy < 0) continue;
                    {
                        int64_t dx;
                        for (dx = -(int64_t)params->radius_x;
                             dx <= (int64_t)params->radius_x; ++dx) {
                            int sx = qwip_filter_index(edge, (int64_t)x + dx,
                                                       src->width);
                            if (sx < 0) continue;
                            sum += qwip_read_norm(src, (uint32_t)sx,
                                                  (uint32_t)sy, c);
                        }
                    }
                }
                values[c] = sum / (double)area;
            }
            qwip_emit_pixel(dst, x, y, values, &stats);
        }
    }
    qwip_succeed(diag, &stats);
    return QWI_OK;
}

QwiStatus qwimg_filter_gaussian(const QwiView *src, QwiView *dst,
                              const QwiGaussianParams *params,
                              const QwiOptions *options,
                              QwiDiagnostic *diag) {
    QwipOpts opts;
    QwipStats stats;
    QwiStatus st;
    QwiEdgeMode edge;
    double w[129];
    double wsum = 0.0;
    double divisor;
    int r;
    int k;
    uint32_t x;
    uint32_t y;
    if (!qwip_diag_prepare(diag, QWI_OP_GAUSSIAN)) return QWI_ERR_INVALID_ARGUMENT;
    st = filter_prepare(src, dst, QWI_OP_GAUSSIAN, options, diag, &opts, &stats);
    if (st != QWI_OK) return st;
    if (params == NULL || params->radius > 64u ||
        !isfinite(params->sigma) || !(params->sigma > 0.0) ||
        !qwip_filter_border_valid(params->border)) {
        return qwip_fail(diag, QWI_OP_GAUSSIAN, QWI_ERR_INVALID_ARGUMENT,
                         QWI_DIAG_PARAM, 0, 0, 0, 0,
                         "gaussian radius/sigma/border are invalid");
    }
    st = filter_start(src, dst, &opts, 0u, diag, QWI_OP_GAUSSIAN);
    if (st != QWI_OK) return st;
    if (params->radius == 0u) {
        return filter_copy_identity(src, dst, &opts, &stats, diag,
                                    QWI_OP_GAUSSIAN);
    }
    r = (int)params->radius;
    for (k = -r; k <= r; ++k) {
        w[k + r] = exp(-((double)k * (double)k) /
                       (2.0 * params->sigma * params->sigma));
        wsum += w[k + r];
    }
    divisor = wsum * wsum;
    if (!isfinite(divisor) || !(divisor > 0.0)) {
        return qwip_fail(diag, QWI_OP_GAUSSIAN, QWI_ERR_NONFINITE,
                         QWI_DIAG_NONFINITE, 0, 0, 0, 0,
                         "gaussian weight sum is invalid");
    }
    edge = filter_edge(params->border);
    for (y = 0; y < dst->height; ++y) {
        if (qwip_cancel_requested(&opts)) {
            return filter_cancel(dst, y, diag, QWI_OP_GAUSSIAN,
                                 "cancellation requested during Gaussian filter");
        }
        for (x = 0; x < dst->width; ++x) {
            double values[4] = {0.0, 0.0, 0.0, 0.0};
            uint32_t c;
            for (c = 0; c < dst->channels; ++c) {
                double sum = 0.0;
                int dy;
                for (dy = -r; dy <= r; ++dy) {
                    int sy = qwip_filter_index(edge, (int64_t)y + dy,
                                               src->height);
                    if (sy < 0) continue;
                    {
                        int dx;
                        for (dx = -r; dx <= r; ++dx) {
                            int sx = qwip_filter_index(edge, (int64_t)x + dx,
                                                       src->width);
                            if (sx < 0) continue;
                            sum += w[dy + r] * w[dx + r] *
                                   qwip_read_norm(src, (uint32_t)sx,
                                                  (uint32_t)sy, c);
                        }
                    }
                }
                values[c] = sum / divisor;
            }
            qwip_emit_pixel(dst, x, y, values, &stats);
        }
    }
    qwip_succeed(diag, &stats);
    return QWI_OK;
}

static int median_compare(const void *a, const void *b) {
    double x = *(const double *)a;
    double y = *(const double *)b;
    return (x < y) ? -1 : ((x > y) ? 1 : 0);
}

QwiStatus qwimg_filter_median(const QwiView *src, QwiView *dst,
                            const QwiMedianParams *params,
                            const QwiOptions *options, QwiDiagnostic *diag) {
    QwipOpts opts;
    QwipStats stats;
    QwiStatus st;
    QwipScratch scratch;
    double *window;
    size_t area;
    QwiEdgeMode edge;
    uint32_t x;
    uint32_t y;
    if (!qwip_diag_prepare(diag, QWI_OP_MEDIAN)) return QWI_ERR_INVALID_ARGUMENT;
    st = filter_prepare(src, dst, QWI_OP_MEDIAN, options, diag, &opts, &stats);
    if (st != QWI_OK) return st;
    if (params == NULL || params->radius > 63u ||
        !qwip_filter_border_valid(params->border)) {
        return qwip_fail(diag, QWI_OP_MEDIAN, QWI_ERR_INVALID_ARGUMENT,
                         QWI_DIAG_PARAM, 0, 0, 0, 0,
                         "median radius/border are invalid");
    }
    if (params->radius == 0u) {
        st = filter_start(src, dst, &opts, 0u, diag, QWI_OP_MEDIAN);
        if (st != QWI_OK) return st;
        return filter_copy_identity(src, dst, &opts, &stats, diag,
                                    QWI_OP_MEDIAN);
    }
    area = (size_t)(2u * params->radius + 1u) *
           (size_t)(2u * params->radius + 1u);
    if (area > SIZE_MAX / sizeof(double)) {
        return qwip_fail(diag, QWI_OP_MEDIAN, QWI_ERR_OVERFLOW,
                         QWI_DIAG_OVERFLOW, 0, 0, 0, 0,
                         "median window byte count overflows");
    }
    st = filter_start(src, dst, &opts, area * sizeof(double), diag,
                      QWI_OP_MEDIAN);
    if (st != QWI_OK) return st;
    st = qwip_scratch_acquire(&opts, area * sizeof(double), &scratch, diag,
                              QWI_OP_MEDIAN);
    if (st != QWI_OK) return st;
    window = (double *)scratch.data;
    edge = filter_edge(params->border);
    for (y = 0; y < dst->height; ++y) {
        if (qwip_cancel_requested(&opts)) {
            qwip_scratch_release(&opts, &scratch);
            return filter_cancel(dst, y, diag, QWI_OP_MEDIAN,
                                 "cancellation requested during median filter");
        }
        for (x = 0; x < dst->width; ++x) {
            double values[4] = {0.0, 0.0, 0.0, 0.0};
            uint32_t c;
            for (c = 0; c < dst->channels; ++c) {
                size_t n = 0u;
                int64_t dy;
                for (dy = -(int64_t)params->radius;
                     dy <= (int64_t)params->radius; ++dy) {
                    int sy = qwip_filter_index(edge, (int64_t)y + dy,
                                               src->height);
                    {
                        int64_t dx;
                        for (dx = -(int64_t)params->radius;
                             dx <= (int64_t)params->radius; ++dx) {
                            int sx = qwip_filter_index(edge, (int64_t)x + dx,
                                                       src->width);
                            double v = 0.0;
                            if (sy >= 0 && sx >= 0) {
                                v = qwip_read_norm(src, (uint32_t)sx,
                                                   (uint32_t)sy, c);
                            }
                            window[n++] = v;
                        }
                    }
                }
                qsort(window, area, sizeof(double), median_compare);
                values[c] = window[area / 2u];
            }
            qwip_emit_pixel(dst, x, y, values, &stats);
        }
    }
    qwip_scratch_release(&opts, &scratch);
    qwip_succeed(diag, &stats);
    return QWI_OK;
}

QwiStatus qwimg_filter_bilateral(const QwiView *src, QwiView *dst,
                               const QwiBilateralParams *params,
                               const QwiOptions *options,
                               QwiDiagnostic *diag) {
    QwipOpts opts;
    QwipStats stats;
    QwiStatus st;
    QwiEdgeMode edge;
    uint32_t x;
    uint32_t y;
    if (!qwip_diag_prepare(diag, QWI_OP_BILATERAL)) return QWI_ERR_INVALID_ARGUMENT;
    st = filter_prepare(src, dst, QWI_OP_BILATERAL, options, diag, &opts, &stats);
    if (st != QWI_OK) return st;
    if (params == NULL || params->radius > 63u ||
        !isfinite(params->sigma_space) || !(params->sigma_space > 0.0) ||
        !isfinite(params->sigma_color) || !(params->sigma_color > 0.0) ||
        !qwip_filter_border_valid(params->border)) {
        return qwip_fail(diag, QWI_OP_BILATERAL, QWI_ERR_INVALID_ARGUMENT,
                         QWI_DIAG_PARAM, 0, 0, 0, 0,
                         "bilateral radius/sigmas/border are invalid");
    }
    st = filter_start(src, dst, &opts, 0u, diag, QWI_OP_BILATERAL);
    if (st != QWI_OK) return st;
    if (params->radius == 0u) {
        return filter_copy_identity(src, dst, &opts, &stats, diag,
                                    QWI_OP_BILATERAL);
    }
    edge = filter_edge(params->border);
    for (y = 0; y < dst->height; ++y) {
        if (qwip_cancel_requested(&opts)) {
            return filter_cancel(dst, y, diag, QWI_OP_BILATERAL,
                                 "cancellation requested during bilateral filter");
        }
        for (x = 0; x < dst->width; ++x) {
            double values[4] = {0.0, 0.0, 0.0, 0.0};
            uint32_t c;
            for (c = 0; c < dst->channels; ++c) {
                double center = qwip_read_norm(src, x, y, c);
                double wsum = 0.0;
                double vsum = 0.0;
                int64_t dy;
                for (dy = -(int64_t)params->radius;
                     dy <= (int64_t)params->radius; ++dy) {
                    int sy = qwip_filter_index(edge, (int64_t)y + dy,
                                               src->height);
                    if (sy < 0) continue;
                    {
                        int64_t dx;
                        for (dx = -(int64_t)params->radius;
                             dx <= (int64_t)params->radius; ++dx) {
                            int sx = qwip_filter_index(edge, (int64_t)x + dx,
                                                       src->width);
                            double v;
                            double ds;
                            double dr;
                            double wt;
                            if (sx < 0) continue;
                            v = qwip_read_norm(src, (uint32_t)sx,
                                               (uint32_t)sy, c);
                            ds = (double)(dx * dx + dy * dy);
                            dr = v - center;
                            wt = exp(-ds / (2.0 * params->sigma_space *
                                            params->sigma_space));
                            wt *= exp(-(dr * dr) /
                                      (2.0 * params->sigma_color *
                                       params->sigma_color));
                            wsum += wt;
                            vsum += wt * v;
                        }
                    }
                }
                values[c] = wsum > 0.0 ? vsum / wsum : center;
            }
            qwip_emit_pixel(dst, x, y, values, &stats);
        }
    }
    qwip_succeed(diag, &stats);
    return QWI_OK;
}

QwiStatus qwimg_filter_sharpen(const QwiView *src, QwiView *dst,
                             const QwiSharpenParams *params,
                             const QwiOptions *options, QwiDiagnostic *diag) {
    QwipOpts opts;
    QwipStats stats;
    QwiStatus st;
    double kernel[9];
    if (!qwip_diag_prepare(diag, QWI_OP_SHARPEN)) return QWI_ERR_INVALID_ARGUMENT;
    st = filter_prepare(src, dst, QWI_OP_SHARPEN, options, diag, &opts, &stats);
    if (st != QWI_OK) return st;
    if (params == NULL || !isfinite(params->amount) ||
        params->amount < 0.0 || !qwip_filter_border_valid(params->border)) {
        return qwip_fail(diag, QWI_OP_SHARPEN, QWI_ERR_INVALID_ARGUMENT,
                         QWI_DIAG_PARAM, 0, 0, 0, 0,
                         "sharpen amount/border are invalid");
    }
    st = filter_start(src, dst, &opts, 0u, diag, QWI_OP_SHARPEN);
    if (st != QWI_OK) return st;
    if (params->amount == 0.0) {
        return filter_copy_identity(src, dst, &opts, &stats, diag,
                                    QWI_OP_SHARPEN);
    }
    kernel[0] = 0.0; kernel[1] = -params->amount; kernel[2] = 0.0;
    kernel[3] = -params->amount; kernel[4] = 1.0 + 4.0 * params->amount;
    kernel[5] = -params->amount;
    kernel[6] = 0.0; kernel[7] = -params->amount; kernel[8] = 0.0;
    st = qwip_convolution_apply(src, dst, kernel, 3u, 3u, 1u, 1u, 1.0, 0.0,
                                params->border, &opts, &stats, diag,
                                QWI_OP_SHARPEN);
    if (st != QWI_OK) return st;
    qwip_succeed(diag, &stats);
    return QWI_OK;
}

QwiStatus qwimg_filter_laplacian(const QwiView *src, QwiView *dst,
                               const QwiLaplacianParams *params,
                               const QwiOptions *options,
                               QwiDiagnostic *diag) {
    QwipOpts opts;
    QwipStats stats;
    QwiStatus st;
    double kernel[9];
    if (!qwip_diag_prepare(diag, QWI_OP_LAPLACIAN)) return QWI_ERR_INVALID_ARGUMENT;
    st = filter_prepare(src, dst, QWI_OP_LAPLACIAN, options, diag, &opts,
                        &stats);
    if (st != QWI_OK) return st;
    if (params == NULL ||
        (params->kind != QWI_LAPLACIAN_4 && params->kind != QWI_LAPLACIAN_8) ||
        !isfinite(params->scale) || !isfinite(params->bias) ||
        !qwip_filter_border_valid(params->border)) {
        return qwip_fail(diag, QWI_OP_LAPLACIAN, QWI_ERR_INVALID_ARGUMENT,
                         QWI_DIAG_PARAM, 0, 0, 0, 0,
                         "laplacian kind/scale/bias/border are invalid");
    }
    st = filter_start(src, dst, &opts, 0u, diag, QWI_OP_LAPLACIAN);
    if (st != QWI_OK) return st;
    if (params->kind == QWI_LAPLACIAN_4) {
        kernel[0] = 0.0; kernel[1] = 1.0; kernel[2] = 0.0;
        kernel[3] = 1.0; kernel[4] = -4.0; kernel[5] = 1.0;
        kernel[6] = 0.0; kernel[7] = 1.0; kernel[8] = 0.0;
    } else {
        kernel[0] = 1.0; kernel[1] = 1.0; kernel[2] = 1.0;
        kernel[3] = 1.0; kernel[4] = -8.0; kernel[5] = 1.0;
        kernel[6] = 1.0; kernel[7] = 1.0; kernel[8] = 1.0;
    }
    {
        int i;
        for (i = 0; i < 9; ++i) kernel[i] *= params->scale;
    }
    st = qwip_convolution_apply(src, dst, kernel, 3u, 3u, 1u, 1u, 1.0,
                                params->bias, params->border, &opts, &stats,
                                diag, QWI_OP_LAPLACIAN);
    if (st != QWI_OK) return st;
    qwip_succeed(diag, &stats);
    return QWI_OK;
}
