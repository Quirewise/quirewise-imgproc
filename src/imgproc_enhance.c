/* quirewise-imgproc enhancement: brightness, contrast, Color transfers,
 * histogram, equalisation, CLAHE and illumination normalisation.  Alpha is
 * copied unchanged; colour channels are processed as stored. */

#include "imgproc_internal.h"

#include <stdlib.h>
#include <string.h>

static QwiStatus enhance_prepare(const QwiView *src, QwiView *dst,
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
                         "enhancement source and destination dimensions must match");
    }
    qwip_stats_init(stats);
    return QWI_OK;
}

static QwiStatus enhance_start(const QwiView *src, QwiView *dst,
                               const QwipOpts *opts, size_t required,
                               QwiDiagnostic *diag, QwiOperation op) {
    QwiStatus st;
    st = qwip_budget(opts, src, dst, required, diag, op);
    if (st != QWI_OK) return st;
    st = qwip_check_finite_input(src, opts, diag, op, "source");
    if (st != QWI_OK) return st;
    return qwip_preflight_cancel(opts, diag, op);
}

static QwiStatus enhance_cancel(QwiView *dst, const QwiView *src,
                                const QwipOpts *opts, QwiDiagnostic *diag,
                                QwiOperation op, uint32_t y, int wrote) {
    (void)src;
    (void)opts;
    if (wrote) qwip_zero_view(dst);
    return qwip_fail(diag, op, QWI_ERR_CANCELLED, QWI_DIAG_CANCELLED, 0, y, 0,
                     0, "cancellation requested during enhancement");
}

static QwiStatus enhance_apply_map(const QwiView *src, QwiView *dst,
                                   const QwipOpts *opts, QwipStats *stats,
                                   QwiDiagnostic *diag, QwiOperation op,
                                   int mode, const QwiBrightnessParams *bp,
                                   const QwiContrastParams *cp,
                                   const QwiGammaParams *gp) {
    uint32_t x;
    uint32_t y;
    uint32_t c;
    uint32_t color_channels = (uint32_t)qwip_color_channels(src);
    for (y = 0; y < dst->height; ++y) {
        if (qwip_cancel_requested(opts)) {
            return enhance_cancel(dst, src, opts, diag, op, y, y > 0u);
        }
        for (x = 0; x < dst->width; ++x) {
            double values[4] = {0.0, 0.0, 0.0, 0.0};
            if (src->channels == 4u) values[3] = qwip_read_norm(src, x, y, 3u);
            for (c = 0; c < color_channels; ++c) {
                double v = qwip_read_norm(src, x, y, c);
                if (mode == 0) {
                    v = v + bp->amount;
                } else if (mode == 1) {
                    v = (v - cp->pivot) * cp->factor + cp->pivot;
                } else {
                    double t;
                    QwiStatus ts = qwip_transfer_apply(v, gp->mode, &t);
                    if (ts != QWI_OK) {
                        qwip_zero_view(dst);
                        return qwip_fail(diag, op, ts, QWI_DIAG_INTERNAL, 0,
                                         (uint64_t)gp->mode, 0, 0,
                                         "Color transfer primitive rejected a sample");
                    }
                    v = t;
                }
                values[c] = v;
            }
            qwip_emit_pixel(dst, x, y, values, stats);
        }
    }
    qwip_succeed(diag, stats);
    return QWI_OK;
}

QwiStatus qwimg_enhance_brightness(const QwiView *src, QwiView *dst,
                                 const QwiBrightnessParams *params,
                                 const QwiOptions *options,
                                 QwiDiagnostic *diag) {
    QwipOpts opts;
    QwipStats stats;
    QwiStatus st;
    if (!qwip_diag_prepare(diag, QWI_OP_BRIGHTNESS)) return QWI_ERR_INVALID_ARGUMENT;
    st = enhance_prepare(src, dst, QWI_OP_BRIGHTNESS, options, diag, &opts,
                         &stats);
    if (st != QWI_OK) return st;
    if (params == NULL || !isfinite(params->amount)) {
        return qwip_fail(diag, QWI_OP_BRIGHTNESS, QWI_ERR_NONFINITE,
                         QWI_DIAG_PARAM, 0, 0, 0, 0,
                         "brightness amount must be finite");
    }
    st = enhance_start(src, dst, &opts, 0u, diag, QWI_OP_BRIGHTNESS);
    if (st != QWI_OK) return st;
    return enhance_apply_map(src, dst, &opts, &stats, diag, QWI_OP_BRIGHTNESS,
                             0, params, NULL, NULL);
}

QwiStatus qwimg_enhance_contrast(const QwiView *src, QwiView *dst,
                               const QwiContrastParams *params,
                               const QwiOptions *options,
                               QwiDiagnostic *diag) {
    QwipOpts opts;
    QwipStats stats;
    QwiStatus st;
    if (!qwip_diag_prepare(diag, QWI_OP_CONTRAST)) return QWI_ERR_INVALID_ARGUMENT;
    st = enhance_prepare(src, dst, QWI_OP_CONTRAST, options, diag, &opts,
                         &stats);
    if (st != QWI_OK) return st;
    if (params == NULL || !isfinite(params->factor) || params->factor < 0.0 ||
        !isfinite(params->pivot) || params->pivot < 0.0 || params->pivot > 1.0) {
        return qwip_fail(diag, QWI_OP_CONTRAST, QWI_ERR_INVALID_ARGUMENT,
                         QWI_DIAG_PARAM, 0, 0, 0, 0,
                         "contrast factor/pivot are invalid");
    }
    st = enhance_start(src, dst, &opts, 0u, diag, QWI_OP_CONTRAST);
    if (st != QWI_OK) return st;
    return enhance_apply_map(src, dst, &opts, &stats, diag, QWI_OP_CONTRAST,
                             1, NULL, params, NULL);
}

QwiStatus qwimg_enhance_gamma(const QwiView *src, QwiView *dst,
                            const QwiGammaParams *params,
                            const QwiOptions *options, QwiDiagnostic *diag) {
    QwipOpts opts;
    QwipStats stats;
    QwiStatus st;
    if (!qwip_diag_prepare(diag, QWI_OP_GAMMA)) return QWI_ERR_INVALID_ARGUMENT;
    st = enhance_prepare(src, dst, QWI_OP_GAMMA, options, diag, &opts, &stats);
    if (st != QWI_OK) return st;
    if (params == NULL || params->mode < QWI_TRANSFER_SRGB_DECODE ||
        params->mode > QWI_TRANSFER_HLG_INVERSE_OETF) {
        return qwip_fail(diag, QWI_OP_GAMMA, QWI_ERR_INVALID_ARGUMENT,
                         QWI_DIAG_PARAM, 0, 0, 0, 0,
                         "gamma transfer mode is invalid");
    }
    st = enhance_start(src, dst, &opts, 0u, diag, QWI_OP_GAMMA);
    if (st != QWI_OK) return st;
    return enhance_apply_map(src, dst, &opts, &stats, diag, QWI_OP_GAMMA, 2,
                             NULL, NULL, params);
}

QwiStatus qwimg_enhance_histogram(const QwiView *src, uint64_t *bins,
                                uint32_t bin_count, const QwiOptions *options,
                                QwiDiagnostic *diag) {
    QwipOpts opts;
    QwipStats stats;
    QwiStatus st;
    uint32_t color_channels;
    uint64_t total_bins;
    uint32_t x;
    uint32_t y;
    uint32_t c;
    if (!qwip_diag_prepare(diag, QWI_OP_HISTOGRAM)) return QWI_ERR_INVALID_ARGUMENT;
    st = qwip_resolve_options(options, &opts, diag, QWI_OP_HISTOGRAM);
    if (st != QWI_OK) return st;
    st = qwip_view_validate(src, "source", diag, QWI_OP_HISTOGRAM);
    if (st != QWI_OK) return st;
    if (bins == NULL || bin_count == 0u || bin_count > 65536u) {
        return qwip_fail(diag, QWI_OP_HISTOGRAM, QWI_ERR_INVALID_ARGUMENT,
                         QWI_DIAG_PARAM, 0, (uint64_t)bin_count, 65536, 0,
                         "histogram bins must be non-NULL and bin_count 1..65536");
    }
    color_channels = (uint32_t)qwip_color_channels(src);
    total_bins = (uint64_t)color_channels * (uint64_t)bin_count;
    if (total_bins > (uint64_t)SIZE_MAX / sizeof(uint64_t)) {
        return qwip_fail(diag, QWI_OP_HISTOGRAM, QWI_ERR_OVERFLOW,
                         QWI_DIAG_OVERFLOW, 0, total_bins, 0, 0,
                         "histogram bin count overflows size_t");
    }
    qwip_stats_init(&stats);
    st = qwip_budget(&opts, src, NULL, 0u, diag, QWI_OP_HISTOGRAM);
    if (st != QWI_OK) return st;
    st = qwip_check_finite_input(src, &opts, diag, QWI_OP_HISTOGRAM, "source");
    if (st != QWI_OK) return st;
    st = qwip_preflight_cancel(&opts, diag, QWI_OP_HISTOGRAM);
    if (st != QWI_OK) return st;
    memset(bins, 0, (size_t)total_bins * sizeof(uint64_t));
    for (y = 0; y < src->height; ++y) {
        const unsigned char *row = (const unsigned char *)src->data +
                                   (size_t)y * src->stride;
        if (qwip_cancel_requested(&opts)) {
            memset(bins, 0, (size_t)total_bins * sizeof(uint64_t));
            return qwip_fail(diag, QWI_OP_HISTOGRAM, QWI_ERR_CANCELLED,
                             QWI_DIAG_CANCELLED, 0, y, 0, 0,
                             "cancellation requested during histogram");
        }
        for (x = 0; x < src->width; ++x) {
            for (c = 0; c < color_channels; ++c) {
                uint64_t bin;
                if (src->type == QWI_TYPE_U8) {
                    uint8_t v = row[((size_t)x * src->channels + c)];
                    bin = ((uint64_t)v * bin_count) / 256u;
                } else if (src->type == QWI_TYPE_U16) {
                    uint16_t v;
                    memcpy(&v, row + ((size_t)x * src->channels + c) * 2u, 2u);
                    bin = ((uint64_t)v * bin_count) / 65536u;
                } else {
                    float f;
                    memcpy(&f, row + ((size_t)x * src->channels + c) * 4u, 4u);
                    if (!(f > 0.0f)) {
                        bin = 0u;
                        if ((double)f < 0.0) {
                            stats.clipped++;
                            stats.loss_flags |= QWI_LOSS_CLIP;
                        }
                    }
                    else if ((double)f > 1.0) {
                        bin = bin_count - 1u;
                        stats.clipped++;
                        stats.loss_flags |= QWI_LOSS_CLIP;
                    } else if ((double)f == 1.0) {
                        bin = bin_count - 1u;
                    } else {
                        bin = (uint64_t)floor((double)f * bin_count);
                        if (bin >= bin_count) bin = bin_count - 1u;
                    }
                }
                bins[(uint64_t)c * bin_count + bin]++;
            }
        }
    }
    if (src->type == QWI_TYPE_U8 && bin_count != 256u) {
        stats.loss_flags |= QWI_LOSS_QUANTIZATION;
    }
    if (src->type == QWI_TYPE_U16 && bin_count != 65536u) {
        stats.loss_flags |= QWI_LOSS_QUANTIZATION;
    }
    if (src->type == QWI_TYPE_F32) stats.loss_flags |= QWI_LOSS_QUANTIZATION;
    qwip_succeed(diag, &stats);
    return QWI_OK;
}

QwiStatus qwimg_enhance_equalize(const QwiView *src, QwiView *dst,
                               const QwiOptions *options, QwiDiagnostic *diag) {
    QwipOpts opts;
    QwipStats stats;
    QwiStatus st;
    QwipScratch scratch;
    size_t range;
    size_t color_channels;
    size_t workspace;
    uint64_t *hist;
    double *lut;
    uint32_t x;
    uint32_t y;
    uint32_t c;
    if (!qwip_diag_prepare(diag, QWI_OP_EQUALIZE)) return QWI_ERR_INVALID_ARGUMENT;
    st = enhance_prepare(src, dst, QWI_OP_EQUALIZE, options, diag, &opts, &stats);
    if (st != QWI_OK) return st;
    if (src->type == QWI_TYPE_F32) {
        return qwip_fail(diag, QWI_OP_EQUALIZE, QWI_ERR_UNSUPPORTED,
                         QWI_DIAG_UNSUPPORTED, 0, 0, 0, 0,
                         "histogram equalisation supports U8/U16 samples only");
    }
    range = src->type == QWI_TYPE_U8 ? 256u : 65536u;
    color_channels = (size_t)qwip_color_channels(src);
    workspace = range * (sizeof(uint64_t) + color_channels * sizeof(double));
    st = enhance_start(src, dst, &opts, workspace, diag, QWI_OP_EQUALIZE);
    if (st != QWI_OK) return st;
    st = qwip_scratch_acquire(&opts, workspace, &scratch, diag,
                              QWI_OP_EQUALIZE);
    if (st != QWI_OK) return st;
    hist = (uint64_t *)scratch.data;
    lut = (double *)(scratch.data + range * sizeof(uint64_t));
    for (c = 0; c < color_channels; ++c) {
        uint64_t cdf = 0;
        uint64_t cdf_min = 0;
        int seen = 0;
        size_t b;
        memset(hist, 0, range * sizeof(uint64_t));
        for (y = 0; y < src->height; ++y) {
            const unsigned char *row = (const unsigned char *)src->data +
                                       (size_t)y * src->stride;
            if (qwip_cancel_requested(&opts)) {
                qwip_scratch_release(&opts, &scratch);
                return qwip_fail(diag, QWI_OP_EQUALIZE, QWI_ERR_CANCELLED,
                                 QWI_DIAG_CANCELLED, 0, y, 0, 0,
                                 "cancellation requested while building equalisation histogram");
            }
            for (x = 0; x < src->width; ++x) {
                size_t idx;
                if (src->type == QWI_TYPE_U8) {
                    idx = row[(size_t)x * src->channels + c];
                } else {
                    uint16_t v;
                    memcpy(&v, row + ((size_t)x * src->channels + c) * 2u, 2u);
                    idx = (size_t)v;
                }
                hist[idx]++;
            }
        }
        for (b = 0; b < range; ++b) {
            cdf += hist[b];
            if (!seen && hist[b] != 0) {
                seen = 1;
                cdf_min = cdf;
            }
            if ((uint64_t)src->width * src->height == cdf_min) {
                lut[c * range + b] = (double)b / (double)(range - 1u);
            } else if (cdf <= cdf_min) {
                lut[c * range + b] = 0.0;
            } else {
                lut[c * range + b] =
                    (double)(cdf - cdf_min) /
                    (double)((uint64_t)src->width * src->height - cdf_min);
            }
        }
    }
    for (y = 0; y < dst->height; ++y) {
        if (qwip_cancel_requested(&opts)) {
            qwip_scratch_release(&opts, &scratch);
            return enhance_cancel(dst, src, &opts, diag, QWI_OP_EQUALIZE, y,
                                  y > 0u);
        }
        for (x = 0; x < dst->width; ++x) {
            double values[4] = {0.0, 0.0, 0.0, 0.0};
            if (src->channels == 4u) values[3] = qwip_read_norm(src, x, y, 3u);
            for (c = 0; c < (uint32_t)color_channels; ++c) {
                size_t idx;
                if (src->type == QWI_TYPE_U8) {
                    const unsigned char *row = (const unsigned char *)src->data +
                                               (size_t)y * src->stride;
                    idx = row[(size_t)x * src->channels + c];
                } else {
                    const unsigned char *row = (const unsigned char *)src->data +
                                               (size_t)y * src->stride;
                    uint16_t v;
                    memcpy(&v, row + ((size_t)x * src->channels + c) * 2u, 2u);
                    idx = (size_t)v;
                }
                values[c] = lut[(size_t)c * range + idx];
            }
            qwip_emit_pixel(dst, x, y, values, &stats);
        }
    }
    qwip_scratch_release(&opts, &scratch);
    qwip_succeed(diag, &stats);
    return QWI_OK;
}

QwiStatus qwimg_enhance_clahe(const QwiView *src, QwiView *dst,
                            const QwiClaheParams *params,
                            const QwiOptions *options, QwiDiagnostic *diag) {
    QwipOpts opts;
    QwipStats stats;
    QwiStatus st;
    QwipScratch scratch;
    size_t color_channels;
    size_t tiles;
    size_t workspace;
    size_t lut_count;
    double *luts;
    uint64_t *hist;
    uint32_t tx;
    uint32_t ty;
    uint32_t c;
    uint32_t x;
    uint32_t y;
    if (!qwip_diag_prepare(diag, QWI_OP_CLAHE)) return QWI_ERR_INVALID_ARGUMENT;
    st = enhance_prepare(src, dst, QWI_OP_CLAHE, options, diag, &opts, &stats);
    if (st != QWI_OK) return st;
    if (params == NULL || params->tile_columns == 0u ||
        params->tile_columns > 16u || params->tile_rows == 0u ||
        params->tile_rows > 16u || !isfinite(params->clip_limit) ||
        params->clip_limit < 0.0 ||
        params->tile_columns > src->width || params->tile_rows > src->height) {
        return qwip_fail(diag, QWI_OP_CLAHE, QWI_ERR_INVALID_ARGUMENT,
                         QWI_DIAG_PARAM, 0, 0, 0, 0,
                         "CLAHE tile grid/clip_limit are invalid");
    }
    if (src->type == QWI_TYPE_F32) {
        return qwip_fail(diag, QWI_OP_CLAHE, QWI_ERR_UNSUPPORTED,
                         QWI_DIAG_UNSUPPORTED, 0, 0, 0, 0,
                         "CLAHE supports U8/U16 samples only");
    }
    color_channels = (size_t)qwip_color_channels(src);
    tiles = (size_t)params->tile_columns * params->tile_rows;
    lut_count = tiles * color_channels * 256u;
    workspace = lut_count * sizeof(double) + 256u * sizeof(uint64_t);
    st = enhance_start(src, dst, &opts, workspace, diag, QWI_OP_CLAHE);
    if (st != QWI_OK) return st;
    st = qwip_scratch_acquire(&opts, workspace, &scratch, diag, QWI_OP_CLAHE);
    if (st != QWI_OK) return st;
    luts = (double *)scratch.data;
    hist = (uint64_t *)(scratch.data + lut_count * sizeof(double));
    for (c = 0; c < color_channels; ++c) {
        for (ty = 0; ty < params->tile_rows; ++ty) {
            uint32_t y0 = (uint32_t)(((uint64_t)ty * src->height +
                                      params->tile_rows - 1u) /
                                     params->tile_rows);
            uint32_t y1 = (uint32_t)(((uint64_t)(ty + 1u) * src->height +
                                      params->tile_rows - 1u) /
                                     params->tile_rows);
            for (tx = 0; tx < params->tile_columns; ++tx) {
                uint32_t x0 = (uint32_t)(((uint64_t)tx * src->width +
                                          params->tile_columns - 1u) /
                                         params->tile_columns);
                uint32_t x1 = (uint32_t)(((uint64_t)(tx + 1u) * src->width +
                                          params->tile_columns - 1u) /
                                         params->tile_columns);
                uint64_t tile_pixels = (uint64_t)(x1 - x0) * (y1 - y0);
                uint64_t clip = 0;
                uint64_t excess = 0;
                uint64_t cdf = 0;
                uint64_t cdf_min = 0;
                int seen = 0;
                double *lut = luts + (((size_t)c * params->tile_rows + ty) *
                                          params->tile_columns + tx) *
                                         256u;
                uint32_t b;
                memset(hist, 0, 256u * sizeof(uint64_t));
                for (y = y0; y < y1; ++y) {
                    const unsigned char *row = (const unsigned char *)src->data +
                                               (size_t)y * src->stride;
                    for (x = x0; x < x1; ++x) {
                        uint32_t bin;
                        if (src->type == QWI_TYPE_U8) {
                            bin = row[(size_t)x * src->channels + c];
                        } else {
                            uint16_t v;
                            memcpy(&v, row + ((size_t)x * src->channels + c) * 2u, 2u);
                            bin = (uint32_t)(v >> 8);
                        }
                        hist[bin]++;
                    }
                }
                if (params->clip_limit > 0.0) {
                    double raw = params->clip_limit * (double)tile_pixels / 256.0;
                    if (raw >= (double)tile_pixels) {
                        clip = tile_pixels;
                    } else {
                        clip = (uint64_t)floor(raw);
                        if (clip < 1u) clip = 1u;
                    }
                    for (b = 0; b < 256u; ++b) {
                        if (hist[b] > clip) {
                            excess += hist[b] - clip;
                            hist[b] = clip;
                        }
                    }
                    {
                        uint64_t base = excess / 256u;
                        uint64_t rem = excess % 256u;
                        for (b = 0; b < 256u; ++b) {
                            hist[b] += base + (b < rem ? 1u : 0u);
                        }
                    }
                }
                for (b = 0; b < 256u; ++b) {
                    cdf += hist[b];
                    if (!seen && hist[b] != 0) {
                        seen = 1;
                        cdf_min = cdf;
                    }
                    if (tile_pixels == cdf_min) {
                        lut[b] = (double)b / 255.0;
                    } else if (cdf <= cdf_min) {
                        lut[b] = 0.0;
                    } else {
                        lut[b] = (double)(cdf - cdf_min) /
                                 (double)(tile_pixels - cdf_min);
                    }
                }
            }
        }
    }
    for (y = 0; y < dst->height; ++y) {
        double gy;
        uint32_t ty0;
        uint32_t ty1;
        double wy;
        if (qwip_cancel_requested(&opts)) {
            qwip_scratch_release(&opts, &scratch);
            return enhance_cancel(dst, src, &opts, diag, QWI_OP_CLAHE, y,
                                  y > 0u);
        }
        gy = ((double)y + 0.5) * (double)params->tile_rows /
                 (double)dst->height - 0.5;
        if (gy < 0.0) gy = 0.0;
        ty0 = (uint32_t)floor(gy);
        if (ty0 >= params->tile_rows - 1u) {
            ty0 = params->tile_rows - 1u;
            ty1 = ty0;
            wy = 0.0;
        } else {
            ty1 = ty0 + 1u;
            wy = gy - (double)ty0;
        }
        for (x = 0; x < dst->width; ++x) {
            double gx = ((double)x + 0.5) * (double)params->tile_columns /
                            (double)dst->width - 0.5;
            uint32_t tx0;
            uint32_t tx1;
            double wx;
            double values[4] = {0.0, 0.0, 0.0, 0.0};
            if (src->channels == 4u) values[3] = qwip_read_norm(src, x, y, 3u);
            if (gx < 0.0) gx = 0.0;
            tx0 = (uint32_t)floor(gx);
            if (tx0 >= params->tile_columns - 1u) {
                tx0 = params->tile_columns - 1u;
                tx1 = tx0;
                wx = 0.0;
            } else {
                tx1 = tx0 + 1u;
                wx = gx - (double)tx0;
            }
            for (c = 0; c < (uint32_t)color_channels; ++c) {
                uint32_t bin;
                const double *l00;
                const double *l10;
                const double *l01;
                const double *l11;
                double top;
                double bottom;
                if (src->type == QWI_TYPE_U8) {
                    const unsigned char *row = (const unsigned char *)src->data +
                                               (size_t)y * src->stride;
                    bin = row[(size_t)x * src->channels + c];
                } else {
                    const unsigned char *row = (const unsigned char *)src->data +
                                               (size_t)y * src->stride;
                    uint16_t v;
                    memcpy(&v, row + ((size_t)x * src->channels + c) * 2u, 2u);
                    bin = (uint32_t)(v >> 8);
                }
                l00 = luts + (((size_t)c * params->tile_rows + ty0) *
                                  params->tile_columns + tx0) * 256u;
                l10 = luts + (((size_t)c * params->tile_rows + ty0) *
                                  params->tile_columns + tx1) * 256u;
                l01 = luts + (((size_t)c * params->tile_rows + ty1) *
                                  params->tile_columns + tx0) * 256u;
                l11 = luts + (((size_t)c * params->tile_rows + ty1) *
                                  params->tile_columns + tx1) * 256u;
                top = l00[bin] * (1.0 - wx) + l10[bin] * wx;
                bottom = l01[bin] * (1.0 - wx) + l11[bin] * wx;
                values[c] = top * (1.0 - wy) + bottom * wy;
            }
            qwip_emit_pixel(dst, x, y, values, &stats);
        }
    }
    qwip_scratch_release(&opts, &scratch);
    qwip_succeed(diag, &stats);
    return QWI_OK;
}

QwiStatus qwimg_enhance_illumination(const QwiView *src, QwiView *dst,
                                   const QwiIlluminationParams *params,
                                   const QwiOptions *options,
                                   QwiDiagnostic *diag) {
    QwipOpts opts;
    QwipStats stats;
    QwiStatus st;
    uint32_t x;
    uint32_t y;
    uint32_t c;
    uint32_t color_channels;
    int r;
    int dy;
    int dx;
    uint64_t count;
    if (!qwip_diag_prepare(diag, QWI_OP_ILLUMINATION)) return QWI_ERR_INVALID_ARGUMENT;
    st = enhance_prepare(src, dst, QWI_OP_ILLUMINATION, options, diag, &opts,
                         &stats);
    if (st != QWI_OK) return st;
    if (params == NULL || params->radius == 0u || params->radius > 64u ||
        !isfinite(params->target) || !(params->target > 0.0) ||
        params->target > 1.0) {
        return qwip_fail(diag, QWI_OP_ILLUMINATION, QWI_ERR_INVALID_ARGUMENT,
                         QWI_DIAG_PARAM, 0, 0, 0, 0,
                         "illumination radius/target are invalid");
    }
    if (src->channels == 4u && src->alpha == QWI_ALPHA_PREMULTIPLIED) {
        return qwip_fail(diag, QWI_OP_ILLUMINATION, QWI_ERR_UNSUPPORTED,
                         QWI_DIAG_UNSUPPORTED, 0, 0, 0, 0,
                         "illumination normalisation does not accept premultiplied RGBA");
    }
    color_channels = (uint32_t)qwip_color_channels(src);
    st = enhance_start(src, dst, &opts, 0u, diag, QWI_OP_ILLUMINATION);
    if (st != QWI_OK) return st;
    r = (int)params->radius;
    count = (uint64_t)(2 * r + 1) * (uint64_t)(2 * r + 1);
    for (y = 0; y < dst->height; ++y) {
        if (qwip_cancel_requested(&opts)) {
            return enhance_cancel(dst, src, &opts, diag, QWI_OP_ILLUMINATION,
                                  y, y > 0u);
        }
        for (x = 0; x < dst->width; ++x) {
            double values[4] = {0.0, 0.0, 0.0, 0.0};
            double sum[4] = {0.0, 0.0, 0.0, 0.0};
            double center[4] = {0.0, 0.0, 0.0, 0.0};
            if (src->channels == 4u) values[3] = qwip_read_norm(src, x, y, 3u);
            for (c = 0; c < color_channels; ++c) {
                double t;
                QwiStatus ts = qwip_transfer_apply(
                    qwip_read_norm(src, x, y, c), QWI_TRANSFER_SRGB_DECODE, &t);
                if (ts != QWI_OK) {
                    qwip_zero_view(dst);
                    return qwip_fail(diag, QWI_OP_ILLUMINATION, ts,
                                     QWI_DIAG_INTERNAL, 0, 0, 0, 0,
                                     "Color sRGB decode failed");
                }
                center[c] = t;
            }
            for (dy = -r; dy <= r; ++dy) {
                int sy = qwip_filter_index(QWI_EDGE_CLAMP, (int64_t)y + dy,
                                           src->height);
                for (dx = -r; dx <= r; ++dx) {
                    int sx = qwip_filter_index(QWI_EDGE_CLAMP,
                                               (int64_t)x + dx, src->width);
                    for (c = 0; c < color_channels; ++c) {
                        double t;
                        QwiStatus ts = qwip_transfer_apply(
                            qwip_read_norm(src, (uint32_t)sx, (uint32_t)sy, c),
                            QWI_TRANSFER_SRGB_DECODE, &t);
                        if (ts != QWI_OK) {
                            qwip_zero_view(dst);
                            return qwip_fail(diag, QWI_OP_ILLUMINATION, ts,
                                             QWI_DIAG_INTERNAL, 0, 0, 0, 0,
                                             "Color sRGB decode failed");
                        }
                        sum[c] += t;
                    }
                }
            }
            for (c = 0; c < color_channels; ++c) {
                double mean = sum[c] / (double)count;
                double gain;
                double out_lin;
                double out_enc;
                QwiStatus ts;
                if (!(mean > 1e-9)) mean = 1e-9;
                gain = params->target / mean;
                out_lin = qwip_clamp01(center[c] * gain);
                ts = qwip_transfer_apply(out_lin, QWI_TRANSFER_SRGB_ENCODE,
                                         &out_enc);
                if (ts != QWI_OK) {
                    qwip_zero_view(dst);
                    return qwip_fail(diag, QWI_OP_ILLUMINATION, ts,
                                     QWI_DIAG_INTERNAL, 0, 0, 0, 0,
                                     "Color sRGB encode failed");
                }
                values[c] = out_enc;
            }
            qwip_emit_pixel(dst, x, y, values, &stats);
        }
    }
    qwip_succeed(diag, &stats);
    return QWI_OK;
}
