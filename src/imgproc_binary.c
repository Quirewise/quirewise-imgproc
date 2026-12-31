/* quirewise-imgproc binary thresholding and morphology. */

#include "imgproc_internal.h"

#include <stdlib.h>
#include <string.h>

static double binary_max(const QwiView *view) {
    return qwip_max_for_type(view->type);
}

static double binary_luma_units(const QwiView *src, uint32_t x, uint32_t y,
                                double maxv) {
    if (src->channels == 1u) {
        return qwip_read_norm(src, x, y, 0u) * maxv;
    }
    {
        double r = qwip_read_norm(src, x, y, 0u);
        double g = qwip_read_norm(src, x, y, 1u);
        double b = qwip_read_norm(src, x, y, 2u);
        return (0.299 * r + 0.587 * g + 0.114 * b) * maxv;
    }
}

static void binary_emit(QwiView *dst, uint32_t x, uint32_t y, int foreground,
                        const QwiView *src, QwipStats *stats) {
    double values[4] = {0.0, 0.0, 0.0, 0.0};
    uint32_t c;
    uint32_t color_channels = (uint32_t)qwip_color_channels(dst);
    double alpha = 1.0;
    if (dst->channels == 4u) alpha = qwip_read_norm(src, x, y, 3u);
    if (foreground) {
        for (c = 0; c < color_channels; ++c) {
            values[c] = (dst->channels == 4u &&
                         dst->alpha == QWI_ALPHA_PREMULTIPLIED)
                            ? alpha
                            : 1.0;
        }
    }
    if (dst->channels == 4u) values[3] = alpha;
    qwip_emit_pixel_q(dst, x, y, values, stats, 0);
}

static QwiStatus threshold_prepare(const QwiView *src, QwiView *dst,
                                   const QwiThresholdParams *params,
                                   const QwiOptions *options,
                                   QwiDiagnostic *diag, QwipOpts *opts,
                                   QwipStats *stats) {
    QwiStatus st;
    if (!qwip_diag_prepare(diag, QWI_OP_THRESHOLD)) return QWI_ERR_INVALID_ARGUMENT;
    st = qwip_resolve_options(options, opts, diag, QWI_OP_THRESHOLD);
    if (st != QWI_OK) return st;
    st = qwip_check_pair(src, dst, QWI_OP_THRESHOLD, diag);
    if (st != QWI_OK) return st;
    if (src->width != dst->width || src->height != dst->height) {
        return qwip_fail(diag, QWI_OP_THRESHOLD, QWI_ERR_INVALID_ARGUMENT,
                         QWI_DIAG_PARAM, 0, 0, 0, 0,
                         "threshold source and destination dimensions must match");
    }
    if (params == NULL ||
        (params->mode != QWI_THRESHOLD_FIXED &&
         params->mode != QWI_THRESHOLD_ADAPTIVE_MEAN &&
         params->mode != QWI_THRESHOLD_OTSU)) {
        return qwip_fail(diag, QWI_OP_THRESHOLD, QWI_ERR_INVALID_ARGUMENT,
                         QWI_DIAG_PARAM, 0, 0, 0, 0,
                         "threshold mode is invalid");
    }
    {
        double maxv = binary_max(src);
        if (params->mode == QWI_THRESHOLD_FIXED) {
            if (!isfinite(params->threshold) || params->threshold < 0.0 ||
                params->threshold > maxv) {
                return qwip_fail(diag, QWI_OP_THRESHOLD, QWI_ERR_INVALID_ARGUMENT,
                                 QWI_DIAG_PARAM, 0, 0, 0, 0,
                                 "fixed threshold must be finite and in sample range");
            }
        } else if (params->mode == QWI_THRESHOLD_ADAPTIVE_MEAN) {
            if (params->radius == 0u || params->radius > 64u ||
                !isfinite(params->offset)) {
                return qwip_fail(diag, QWI_OP_THRESHOLD, QWI_ERR_INVALID_ARGUMENT,
                                 QWI_DIAG_PARAM, 0, 0, 0, 0,
                                 "adaptive radius/offset are invalid");
            }
        }
    }
    qwip_stats_init(stats);
    return QWI_OK;
}

static QwiStatus threshold_start(const QwiView *src, QwiView *dst,
                                 const QwipOpts *opts, size_t required,
                                 QwiDiagnostic *diag) {
    QwiStatus st;
    st = qwip_budget(opts, src, dst, required, diag, QWI_OP_THRESHOLD);
    if (st != QWI_OK) return st;
    st = qwip_check_finite_input(src, opts, diag, QWI_OP_THRESHOLD, "source");
    if (st != QWI_OK) return st;
    return qwip_preflight_cancel(opts, diag, QWI_OP_THRESHOLD);
}

QwiStatus qwimg_threshold(const QwiView *src, QwiView *dst,
                        const QwiThresholdParams *params,
                        const QwiOptions *options, QwiDiagnostic *diag) {
    QwipOpts opts;
    QwipStats stats;
    QwiStatus st;
    double maxv;
    double threshold = 0.0;
    double *integral = NULL;
    uint64_t *hist = NULL;
    QwipScratch scratch;
    size_t required = 0u;
    uint32_t bins = 0u;
    uint32_t x;
    uint32_t y;
    if (!qwip_diag_prepare(diag, QWI_OP_THRESHOLD)) return QWI_ERR_INVALID_ARGUMENT;
    st = threshold_prepare(src, dst, params, options, diag, &opts, &stats);
    if (st != QWI_OK) return st;
    maxv = binary_max(src);
    memset(&scratch, 0, sizeof(scratch));
    if (params->mode == QWI_THRESHOLD_ADAPTIVE_MEAN) {
        uint64_t w = (uint64_t)src->width + 1u;
        uint64_t h = (uint64_t)src->height + 1u;
        if (w > UINT64_MAX / h || w * h > UINT64_MAX / sizeof(double)) {
            return qwip_fail(diag, QWI_OP_THRESHOLD, QWI_ERR_OVERFLOW,
                             QWI_DIAG_OVERFLOW, 0, 0, 0, 0,
                             "adaptive integral image byte count overflows");
        }
        required = (size_t)(w * h * sizeof(double));
    } else if (params->mode == QWI_THRESHOLD_OTSU) {
        bins = src->type == QWI_TYPE_U8 ? 256u
                                        : (src->type == QWI_TYPE_U16 ? 65536u
                                                                     : 256u);
        required = (size_t)bins * sizeof(uint64_t);
    }
    st = threshold_start(src, dst, &opts, required, diag);
    if (st != QWI_OK) return st;
    if (required != 0u) {
        st = qwip_scratch_acquire(&opts, required, &scratch, diag,
                                  QWI_OP_THRESHOLD);
        if (st != QWI_OK) return st;
    }
    if (params->mode == QWI_THRESHOLD_FIXED) {
        threshold = params->threshold;
    } else if (params->mode == QWI_THRESHOLD_ADAPTIVE_MEAN) {
        uint64_t w = (uint64_t)src->width + 1u;
        integral = (double *)scratch.data;
        memset(integral, 0, required);
        for (y = 0; y < src->height; ++y) {
            double row_sum = 0.0;
            double above;
            if (qwip_cancel_requested(&opts)) {
                qwip_scratch_release(&opts, &scratch);
                qwip_zero_view(dst);
                return qwip_fail(diag, QWI_OP_THRESHOLD, QWI_ERR_CANCELLED,
                                 QWI_DIAG_CANCELLED, 0, y, 0, 0,
                                 "cancellation requested while building adaptive integral image");
            }
            for (x = 0; x < src->width; ++x) {
                double luma = binary_luma_units(src, x, y, maxv);
                row_sum += luma;
                above = integral[(uint64_t)y * w + (x + 1u)];
                integral[(uint64_t)(y + 1u) * w + (x + 1u)] =
                    row_sum + above;
            }
        }
        for (y = 0; y < dst->height; ++y) {
            if (qwip_cancel_requested(&opts)) {
                qwip_scratch_release(&opts, &scratch);
                qwip_zero_view(dst);
                return qwip_fail(diag, QWI_OP_THRESHOLD, QWI_ERR_CANCELLED,
                                 QWI_DIAG_CANCELLED, 0, y, 0, 0,
                                 "cancellation requested during adaptive threshold");
            }
            for (x = 0; x < dst->width; ++x) {
                int64_t x0 = (int64_t)x - (int64_t)params->radius;
                int64_t x1 = (int64_t)x + (int64_t)params->radius;
                int64_t y0 = (int64_t)y - (int64_t)params->radius;
                int64_t y1 = (int64_t)y + (int64_t)params->radius;
                double sum;
                double mean;
                double luma;
                if (x0 < 0) x0 = 0;
                if (y0 < 0) y0 = 0;
                if (x1 >= (int64_t)src->width) x1 = (int64_t)src->width - 1;
                if (y1 >= (int64_t)src->height) y1 = (int64_t)src->height - 1;
                sum = integral[(uint64_t)(y1 + 1) * w + (uint64_t)(x1 + 1)] -
                      integral[(uint64_t)y0 * w + (uint64_t)(x1 + 1)] -
                      integral[(uint64_t)(y1 + 1) * w + (uint64_t)x0] +
                      integral[(uint64_t)y0 * w + (uint64_t)x0];
                mean = sum / (double)((x1 - x0 + 1) * (y1 - y0 + 1));
                threshold = mean + params->offset;
                luma = binary_luma_units(src, x, y, maxv);
                binary_emit(dst, x, y, luma > threshold, src, &stats);
            }
        }
        stats.loss_flags |= QWI_LOSS_THRESHOLD;
        qwip_scratch_release(&opts, &scratch);
        qwip_succeed(diag, &stats);
        return QWI_OK;
    } else if (params->mode == QWI_THRESHOLD_OTSU) {
        uint64_t total = (uint64_t)src->width * src->height;
        uint64_t total_sum = 0;
        uint64_t best_t = 0;
        double best_var = -1.0;
        int have_candidate = 0;
        uint64_t sum_b = 0;
        uint64_t w_b = 0;
        int fallback = 0;
        uint32_t b;
        uint32_t first_bin = 0;
        int found_bin = 0;
        hist = (uint64_t *)scratch.data;
        memset(hist, 0, required);
        for (y = 0; y < src->height; ++y) {
            if (qwip_cancel_requested(&opts)) {
                qwip_scratch_release(&opts, &scratch);
                qwip_zero_view(dst);
                return qwip_fail(diag, QWI_OP_THRESHOLD, QWI_ERR_CANCELLED,
                                 QWI_DIAG_CANCELLED, 0, y, 0, 0,
                                 "cancellation requested while building Otsu histogram");
            }
            for (x = 0; x < src->width; ++x) {
                double luma = binary_luma_units(src, x, y, maxv);
                uint32_t bin;
                if (src->type == QWI_TYPE_F32) {
                    bin = luma <= 0.0 ? 0u
                          : (luma >= 1.0 ? 255u
                                        : (uint32_t)floor(luma * 256.0));
                    if (bin > 255u) bin = 255u;
                } else {
                    bin = (uint32_t)floor(luma);
                    if (bin >= bins) bin = bins - 1u;
                }
                if (!found_bin) {
                    found_bin = 1;
                    first_bin = bin;
                }
                hist[bin]++;
            }
        }
        for (b = 0; b < bins; ++b) total_sum += (uint64_t)b * hist[b];
        for (b = 0; b + 1u < bins; ++b) {
            uint64_t wf;
            double mb;
            double mf;
            double var;
            w_b += hist[b];
            sum_b += (uint64_t)b * hist[b];
            if (w_b == 0) continue;
            wf = total - w_b;
            if (wf == 0) break;
            mb = (double)sum_b / (double)w_b;
            mf = (double)(total_sum - sum_b) / (double)wf;
            var = (double)w_b * (double)wf * (mb - mf) * (mb - mf);
            if (var > best_var) {
                best_var = var;
                best_t = b;
                have_candidate = 1;
            }
        }
        if (!have_candidate) {
            fallback = 1;
            best_t = first_bin;
        }
        if (src->type == QWI_TYPE_F32) {
            threshold = ((double)best_t + 1.0) / 256.0;
            threshold += fallback ? 1e-12 : -1e-12;
        } else {
            threshold = (double)best_t + 1.0;
            threshold += fallback ? 1e-9 : -1e-9;
        }
        for (y = 0; y < dst->height; ++y) {
            if (qwip_cancel_requested(&opts)) {
                qwip_scratch_release(&opts, &scratch);
                qwip_zero_view(dst);
                return qwip_fail(diag, QWI_OP_THRESHOLD, QWI_ERR_CANCELLED,
                                 QWI_DIAG_CANCELLED, 0, y, 0, 0,
                                 "cancellation requested during Otsu threshold");
            }
            for (x = 0; x < dst->width; ++x) {
                double luma = binary_luma_units(src, x, y, maxv);
                binary_emit(dst, x, y, luma > threshold, src, &stats);
            }
        }
        stats.loss_flags |= QWI_LOSS_THRESHOLD;
        qwip_scratch_release(&opts, &scratch);
        qwip_succeed(diag, &stats);
        return QWI_OK;
    }
    for (y = 0; y < dst->height; ++y) {
        if (qwip_cancel_requested(&opts)) {
            if (y > 0u) qwip_zero_view(dst);
            return qwip_fail(diag, QWI_OP_THRESHOLD, QWI_ERR_CANCELLED,
                             QWI_DIAG_CANCELLED, 0, y, 0, 0,
                             "cancellation requested during fixed threshold");
        }
        for (x = 0; x < dst->width; ++x) {
            double luma = binary_luma_units(src, x, y, maxv);
            binary_emit(dst, x, y, luma > threshold, src, &stats);
        }
    }
    stats.loss_flags |= QWI_LOSS_THRESHOLD;
    qwip_succeed(diag, &stats);
    return QWI_OK;
}

static QwiStatus morph_pass(const QwiView *src, QwiView *dst,
                            const QwiMorphParams *params, int dilate,
                            const QwipOpts *opts, QwipStats *stats,
                            QwiDiagnostic *diag, QwiOperation op) {
    QwiEdgeMode edge = params->edge;
    uint32_t x;
    uint32_t y;
    uint32_t c;
    uint32_t color_channels = (uint32_t)qwip_color_channels(dst);
    for (y = 0; y < dst->height; ++y) {
        if (qwip_cancel_requested(opts)) {
            qwip_zero_view(dst);
            return qwip_fail(diag, op, QWI_ERR_CANCELLED, QWI_DIAG_CANCELLED,
                             0, y, 0, 0,
                             "cancellation requested during morphology");
        }
        for (x = 0; x < dst->width; ++x) {
            double values[4] = {0.0, 0.0, 0.0, 0.0};
            if (dst->channels == 4u) {
                values[3] = qwip_read_norm(src, x, y, 3u);
            }
            for (c = 0; c < color_channels; ++c) {
                double best = dilate ? 0.0 : 1.0;
                uint32_t ky;
                for (ky = 0; ky < params->elem.height; ++ky) {
                    int sy = qwip_filter_index(
                        edge, (int64_t)y + (int64_t)ky -
                                  (int64_t)params->elem.anchor_y,
                        src->height);
                    uint32_t kx;
                    for (kx = 0; kx < params->elem.width; ++kx) {
                        uint32_t included = 1u;
                        double v;
                        if (params->elem.mask != NULL) {
                            included = params->elem.mask[
                                (size_t)ky * params->elem.width + kx] != 0u;
                        }
                        if (!included) continue;
                        if (sy < 0) {
                            if (dilate) {
                                if (0.0 > best) best = 0.0;
                            } else if (0.0 < best) {
                                best = 0.0;
                            }
                            continue;
                        }
                        {
                            int sx = qwip_filter_index(
                                edge, (int64_t)x + (int64_t)kx -
                                          (int64_t)params->elem.anchor_x,
                                src->width);
                            if (sx < 0) {
                                v = 0.0;
                            } else {
                                v = qwip_read_norm(src, (uint32_t)sx,
                                                   (uint32_t)sy, c);
                            }
                        }
                        if (dilate) {
                            if (v > best) best = v;
                        } else {
                            if (v < best) best = v;
                        }
                    }
                }
                values[c] = best;
            }
            qwip_emit_pixel(dst, x, y, values, stats);
        }
    }
    return QWI_OK;
}

static QwiStatus morph_validate(const QwiView *src, QwiView *dst,
                                const QwiMorphParams *params,
                                QwiDiagnostic *diag) {
    uint64_t area;
    uint32_t i;
    uint32_t included = 0u;
    if (params == NULL) {
        return qwip_fail(diag, QWI_OP_MORPHOLOGY, QWI_ERR_INVALID_ARGUMENT,
                         QWI_DIAG_PARAM, 0, 0, 0, 0,
                         "morphology params are NULL");
    }
    if (params->op < QWI_MORPH_ERODE || params->op > QWI_MORPH_BLACKHAT ||
        (params->edge != QWI_EDGE_CLAMP && params->edge != QWI_EDGE_REFLECT &&
         params->edge != QWI_EDGE_ZERO)) {
        return qwip_fail(diag, QWI_OP_MORPHOLOGY, QWI_ERR_INVALID_ARGUMENT,
                         QWI_DIAG_PARAM, 0, 0, 0, 0,
                         "morphology op/edge are invalid");
    }
    if (params->elem.width == 0u || params->elem.height == 0u ||
        params->elem.width > 255u || params->elem.height > 255u ||
        params->elem.anchor_x >= params->elem.width ||
        params->elem.anchor_y >= params->elem.height) {
        return qwip_fail(diag, QWI_OP_MORPHOLOGY, QWI_ERR_INVALID_ARGUMENT,
                         QWI_DIAG_PARAM, 0, 0, 0, 0,
                         "structure element dimensions/anchor are invalid");
    }
    area = (uint64_t)params->elem.width * params->elem.height;
    if (area > 4096u) {
        return qwip_fail(diag, QWI_OP_MORPHOLOGY, QWI_ERR_RESOURCE_LIMIT,
                         QWI_DIAG_PARAM, 0, area, 4096, 0,
                         "structure element area exceeds 4096");
    }
    if (params->elem.mask == NULL) {
        included = 1u;
    } else {
        for (i = 0; i < (uint32_t)area; ++i) {
            if (params->elem.mask[i] != 0u) {
                included = 1u;
                break;
            }
        }
    }
    if (included == 0u) {
        return qwip_fail(diag, QWI_OP_MORPHOLOGY, QWI_ERR_INVALID_ARGUMENT,
                         QWI_DIAG_PARAM, 0, 0, 0, 0,
                         "structure element has no included element");
    }
    if (src->width != dst->width || src->height != dst->height) {
        return qwip_fail(diag, QWI_OP_MORPHOLOGY, QWI_ERR_INVALID_ARGUMENT,
                         QWI_DIAG_PARAM, 0, 0, 0, 0,
                         "morphology source and destination dimensions must match");
    }
    return QWI_OK;
}

QwiStatus qwimg_morphology(const QwiView *src, QwiView *dst,
                         const QwiMorphParams *params,
                         const QwiOptions *options, QwiDiagnostic *diag) {
    QwipOpts opts;
    QwipStats stats;
    QwiStatus st;
    QwipScratch scratch;
    uint32_t x;
    uint32_t y;
    uint32_t c;
    size_t temp_bytes;
    int needs_temp;
    if (!qwip_diag_prepare(diag, QWI_OP_MORPHOLOGY)) return QWI_ERR_INVALID_ARGUMENT;
    st = qwip_resolve_options(options, &opts, diag, QWI_OP_MORPHOLOGY);
    if (st != QWI_OK) return st;
    st = qwip_check_pair(src, dst, QWI_OP_MORPHOLOGY, diag);
    if (st != QWI_OK) return st;
    st = morph_validate(src, dst, params, diag);
    if (st != QWI_OK) return st;
    needs_temp = params->op != QWI_MORPH_ERODE &&
                 params->op != QWI_MORPH_DILATE &&
                 params->op != QWI_MORPH_GRADIENT;
    temp_bytes = (size_t)dst->width * (size_t)dst->height *
                 (size_t)dst->channels * qwimg_type_size(dst->type);
    st = qwip_budget(&opts, src, dst, needs_temp ? temp_bytes : 0u, diag,
                     QWI_OP_MORPHOLOGY);
    if (st != QWI_OK) return st;
    st = qwip_check_finite_input(src, &opts, diag, QWI_OP_MORPHOLOGY, "source");
    if (st != QWI_OK) return st;
    st = qwip_preflight_cancel(&opts, diag, QWI_OP_MORPHOLOGY);
    if (st != QWI_OK) return st;
    qwip_stats_init(&stats);
    memset(&scratch, 0, sizeof(scratch));
    if (needs_temp) {
        st = qwip_scratch_acquire(&opts, temp_bytes, &scratch, diag,
                                  QWI_OP_MORPHOLOGY);
        if (st != QWI_OK) return st;
    }
    if (params->op == QWI_MORPH_ERODE || params->op == QWI_MORPH_DILATE) {
        st = morph_pass(src, dst, params, params->op == QWI_MORPH_DILATE,
                        &opts, &stats, diag, QWI_OP_MORPHOLOGY);
        if (st != QWI_OK) {
            qwip_scratch_release(&opts, &scratch);
            return st;
        }
    } else if (params->op == QWI_MORPH_GRADIENT) {
        uint32_t color_channels = (uint32_t)qwip_color_channels(dst);
        for (y = 0; y < dst->height; ++y) {
            if (qwip_cancel_requested(&opts)) {
                qwip_zero_view(dst);
                return qwip_fail(diag, QWI_OP_MORPHOLOGY, QWI_ERR_CANCELLED,
                                 QWI_DIAG_CANCELLED, 0, y, 0, 0,
                                 "cancellation requested during morphological gradient");
            }
            for (x = 0; x < dst->width; ++x) {
                double values[4] = {0.0, 0.0, 0.0, 0.0};
                if (dst->channels == 4u) {
                    values[3] = qwip_read_norm(src, x, y, 3u);
                }
                for (c = 0; c < color_channels; ++c) {
                    double lo = 1.0;
                    double hi = 0.0;
                    uint32_t ky;
                    for (ky = 0; ky < params->elem.height; ++ky) {
                        int sy = qwip_filter_index(
                            params->edge,
                            (int64_t)y + (int64_t)ky -
                                (int64_t)params->elem.anchor_y,
                            src->height);
                        uint32_t kx;
                        for (kx = 0; kx < params->elem.width; ++kx) {
                            uint32_t included = 1u;
                            int sx;
                            double v;
                            if (params->elem.mask != NULL) {
                                included = params->elem.mask[
                                    (size_t)ky * params->elem.width + kx] != 0u;
                            }
                            if (!included) continue;
                            if (sy < 0) {
                                v = 0.0;
                            } else {
                                sx = qwip_filter_index(
                                    params->edge,
                                    (int64_t)x + (int64_t)kx -
                                        (int64_t)params->elem.anchor_x,
                                    src->width);
                                v = sx < 0 ? 0.0
                                           : qwip_read_norm(src, (uint32_t)sx,
                                                            (uint32_t)sy, c);
                            }
                            if (v < lo) lo = v;
                            if (v > hi) hi = v;
                        }
                    }
                    values[c] = hi - lo;
                }
                qwip_emit_pixel(dst, x, y, values, &stats);
            }
        }
    } else {
        QwiView temp;
        size_t temp_row = (size_t)dst->width * dst->channels *
                          qwimg_type_size(dst->type);
        memset(&temp, 0, sizeof(temp));
        temp.data = scratch.data;
        temp.stride = temp_row;
        temp.size = temp_bytes;
        temp.width = dst->width;
        temp.height = dst->height;
        temp.channels = dst->channels;
        temp.type = dst->type;
        temp.alpha = dst->alpha;
        if (params->op == QWI_MORPH_OPEN) {
            st = morph_pass(src, &temp, params, 0, &opts, &stats, diag,
                            QWI_OP_MORPHOLOGY);
            if (st == QWI_OK) {
                st = morph_pass(&temp, dst, params, 1, &opts, &stats, diag,
                                QWI_OP_MORPHOLOGY);
            }
        } else if (params->op == QWI_MORPH_CLOSE) {
            st = morph_pass(src, &temp, params, 1, &opts, &stats, diag,
                            QWI_OP_MORPHOLOGY);
            if (st == QWI_OK) {
                st = morph_pass(&temp, dst, params, 0, &opts, &stats, diag,
                                QWI_OP_MORPHOLOGY);
            }
        } else if (params->op == QWI_MORPH_TOPHAT) {
            st = morph_pass(src, &temp, params, 0, &opts, &stats, diag,
                            QWI_OP_MORPHOLOGY);
            if (st == QWI_OK) {
                st = morph_pass(&temp, dst, params, 1, &opts, &stats, diag,
                                QWI_OP_MORPHOLOGY);
            }
            if (st == QWI_OK) {
                uint32_t color_channels = (uint32_t)qwip_color_channels(dst);
                for (y = 0; y < dst->height; ++y) {
                    if (qwip_cancel_requested(&opts)) {
                        qwip_zero_view(dst);
                        st = qwip_fail(diag, QWI_OP_MORPHOLOGY,
                                       QWI_ERR_CANCELLED, QWI_DIAG_CANCELLED,
                                       0, y, 0, 0,
                                       "cancellation requested during top-hat");
                        break;
                    }
                    for (x = 0; x < dst->width; ++x) {
                        double values[4] = {0.0, 0.0, 0.0, 0.0};
                        if (dst->channels == 4u) {
                            values[3] = qwip_read_norm(src, x, y, 3u);
                        }
                        for (c = 0; c < color_channels; ++c) {
                            double s = qwip_read_norm(src, x, y, c);
                            double o = qwip_read_norm(dst, x, y, c);
                            double v = s - o;
                            if (v < 0.0) {
                                v = 0.0;
                                stats.clipped++;
                                stats.loss_flags |= QWI_LOSS_CLIP;
                            }
                            values[c] = v;
                        }
                        qwip_emit_pixel(dst, x, y, values, &stats);
                    }
                }
            }
        } else { /* black-hat */
            st = morph_pass(src, &temp, params, 1, &opts, &stats, diag,
                            QWI_OP_MORPHOLOGY);
            if (st == QWI_OK) {
                st = morph_pass(&temp, dst, params, 0, &opts, &stats, diag,
                                QWI_OP_MORPHOLOGY);
            }
            if (st == QWI_OK) {
                uint32_t color_channels = (uint32_t)qwip_color_channels(dst);
                for (y = 0; y < dst->height; ++y) {
                    if (qwip_cancel_requested(&opts)) {
                        qwip_zero_view(dst);
                        st = qwip_fail(diag, QWI_OP_MORPHOLOGY,
                                       QWI_ERR_CANCELLED, QWI_DIAG_CANCELLED,
                                       0, y, 0, 0,
                                       "cancellation requested during black-hat");
                        break;
                    }
                    for (x = 0; x < dst->width; ++x) {
                        double values[4] = {0.0, 0.0, 0.0, 0.0};
                        if (dst->channels == 4u) {
                            values[3] = qwip_read_norm(src, x, y, 3u);
                        }
                        for (c = 0; c < color_channels; ++c) {
                            double s = qwip_read_norm(src, x, y, c);
                            double cl = qwip_read_norm(dst, x, y, c);
                            double v = cl - s;
                            if (v < 0.0) {
                                v = 0.0;
                                stats.clipped++;
                                stats.loss_flags |= QWI_LOSS_CLIP;
                            }
                            values[c] = v;
                        }
                        qwip_emit_pixel(dst, x, y, values, &stats);
                    }
                }
            }
        }
        if (st != QWI_OK) {
            qwip_zero_view(dst);
            qwip_scratch_release(&opts, &scratch);
            return st;
        }
    }
    qwip_scratch_release(&opts, &scratch);
    qwip_succeed(diag, &stats);
    return QWI_OK;
}
