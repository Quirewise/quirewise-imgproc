/* quirewise-imgproc compositing: source-over, masked/feathered source-over
 * and region replacement.  U8 delegates blending/cropping to Pixel; U16/F32
 * use the equivalent normalized double formulas. */

#include "imgproc_internal.h"

#include <stdlib.h>
#include <string.h>

static QwiStatus comp_prepare(const QwiView *src, QwiView *dst,
                              QwiOperation op, const QwiOptions *options,
                              QwiDiagnostic *diag, QwipOpts *opts) {
    QwiStatus st;
    if (!qwip_diag_prepare(diag, op)) return QWI_ERR_INVALID_ARGUMENT;
    st = qwip_resolve_options(options, opts, diag, op);
    if (st != QWI_OK) return st;
    st = qwip_check_pair(src, dst, op, diag);
    if (st != QWI_OK) return st;
    return QWI_OK;
}

static QwiStatus comp_finite(const QwiView *src, const QwiView *mask,
                             const QwipOpts *opts, QwiDiagnostic *diag,
                             QwiOperation op) {
    QwiStatus st = qwip_check_finite_input(src, opts, diag, op, "source");
    if (st != QWI_OK) return st;
    if (mask != NULL) {
        st = qwip_check_finite_input(mask, opts, diag, op, "mask");
        if (st != QWI_OK) return st;
    }
    return QWI_OK;
}

static double ramp_weight(uint32_t d, uint32_t margin) {
    if (margin == 0u) return 1.0;
    if (d >= margin) return 1.0;
    return (double)d / (double)margin;
}

static double feather_weight(uint32_t sx, uint32_t sy, uint32_t w,
                             uint32_t h, const QwiFeatherCompositeParams *p) {
    double a = ramp_weight(sx, p->left);
    double b = ramp_weight(w - 1u - sx, p->right);
    double c = ramp_weight(sy, p->top);
    double d = ramp_weight(h - 1u - sy, p->bottom);
    return a * b * c * d;
}

static uint8_t quant_u8(double v) {
    double q = floor(qwip_clamp01(v) * 255.0 + 0.5);
    return (uint8_t)q;
}

/* ---------------------------------------------------------------------- */
/* Generic U16/F32 compositing                                             */
/* ---------------------------------------------------------------------- */

static uint32_t comp_src_weight_u8_mask(const QwiView *mask, uint32_t x,
                                        uint32_t y, QwipStats *stats) {
    double m = qwip_read_norm(mask, x, y, 0u);
    if (mask->type == QWI_TYPE_F32 && (m < 0.0 || m > 1.0)) {
        if (m < 0.0) m = 0.0;
        if (m > 1.0) m = 1.0;
        stats->clipped++;
        stats->loss_flags |= QWI_LOSS_CLIP;
    }
    return (uint32_t)(floor(m * 255.0 + 0.5));
}

static double comp_mask_weight(const QwiView *mask, uint32_t x, uint32_t y,
                               QwipStats *stats) {
    double m = qwip_read_norm(mask, x, y, 0u);
    if (mask->type == QWI_TYPE_F32 && (m < 0.0 || m > 1.0)) {
        if (m < 0.0) m = 0.0;
        if (m > 1.0) m = 1.0;
        stats->clipped++;
        stats->loss_flags |= QWI_LOSS_CLIP;
    }
    return m;
}

static QwiStatus comp_generic(const QwiView *src, QwiView *dst,
                              int32_t ox, int32_t oy, uint8_t opacity,
                              const QwiView *mask, int feather,
                              const QwiFeatherCompositeParams *fp,
                              const QwipOpts *opts, QwipStats *stats,
                              QwiDiagnostic *diag, QwiOperation op) {
    int64_t x1;
    int64_t dy;
    int64_t dx;
    uint32_t color_channels = (uint32_t)qwip_color_channels(src);
    int alpha = src->channels == 4u;
    int premul = src->channels == 4u && src->alpha == QWI_ALPHA_PREMULTIPLIED;
    if (opacity == 0u) return QWI_OK;
    x1 = (int64_t)ox + (int64_t)src->width;
    {
        int64_t lx = ox > 0 ? (int64_t)ox : 0;
        int64_t ly = oy > 0 ? (int64_t)oy : 0;
        int64_t rx = x1 < (int64_t)dst->width ? x1 : (int64_t)dst->width;
        int64_t by = (int64_t)oy + (int64_t)src->height;
        if (by > (int64_t)dst->height) by = (int64_t)dst->height;
        if (rx <= lx || by <= ly) return QWI_OK;
        for (dy = ly; dy < by; ++dy) {
            if (qwip_cancel_requested(opts)) {
                qwip_zero_view(dst);
                return qwip_fail(diag, op, QWI_ERR_CANCELLED,
                                 QWI_DIAG_CANCELLED, 0, (uint64_t)dy, 0, 0,
                                 "cancellation requested during compositing");
            }
            for (dx = lx; dx < rx; ++dx) {
                uint32_t sx = (uint32_t)(dx - ox);
                uint32_t sy = (uint32_t)(dy - oy);
                uint32_t c;
                double w = (double)opacity / 255.0;
                double s[4] = {0.0, 0.0, 0.0, 0.0};
                double d[4] = {0.0, 0.0, 0.0, 0.0};
                double values[4] = {0.0, 0.0, 0.0, 0.0};
                if (mask != NULL) {
                    w *= comp_mask_weight(mask, sx, sy, stats);
                } else if (feather) {
                    w *= feather_weight(sx, sy, src->width, src->height, fp);
                }
                if (!(w > 0.0)) continue;
                if (w > 1.0) w = 1.0;
                for (c = 0; c < src->channels; ++c) {
                    s[c] = qwip_read_norm(src, sx, sy, c);
                    d[c] = qwip_read_norm(dst, (uint32_t)dx, (uint32_t)dy, c);
                }
                if (!alpha) {
                    for (c = 0; c < color_channels; ++c) {
                        values[c] = d[c] * (1.0 - w) + s[c] * w;
                    }
                } else if (!premul) {
                    double a_eff = s[3] * w;
                    double a_d = d[3];
                    double a_out;
                    if (a_eff == 0.0) continue;
                    a_out = a_eff + a_d * (1.0 - a_eff);
                    for (c = 0; c < 3u; ++c) {
                        values[c] = a_out > 0.0
                                        ? (s[c] * a_eff +
                                           d[c] * a_d * (1.0 - a_eff)) /
                                              a_out
                                        : 0.0;
                    }
                    values[3] = a_out;
                } else {
                    double a_eff = s[3] * w;
                    double a_d = d[3];
                    double a_out = a_eff + a_d * (1.0 - a_eff);
                    if (a_eff == 0.0) continue;
                    for (c = 0; c < 3u; ++c) {
                        values[c] = s[c] * w + d[c] * (1.0 - a_eff);
                    }
                    values[3] = a_out;
                }
                qwip_emit_pixel(dst, (uint32_t)dx, (uint32_t)dy, values, stats);
            }
        }
    }
    return QWI_OK;
}

/* ---------------------------------------------------------------------- */
/* U8 Pixel-delegated paths                                                */
/* ---------------------------------------------------------------------- */

static QwiStatus comp_u8_over(const QwiView *src, QwiView *dst,
                              const QwiCompositeParams *params,
                              const QwipOpts *opts, QwipStats *stats,
                              QwiDiagnostic *diag) {
    QwPixelImage simg;
    QwPixelImage dimg;
    QwPixelCompositeOptions copt;
    QwPixelStatus ps;
    if (!qwip_to_pixel_image(src, &simg) || !qwip_to_pixel_image(dst, &dimg)) {
        return qwip_fail(diag, QWI_OP_COMPOSITE_OVER, QWI_ERR_UNSUPPORTED,
                         QWI_DIAG_UNSUPPORTED, 0, 0, 0, 0,
                         "U8 compositing requires a Pixel format");
    }
    memset(&copt, 0, sizeof(copt));
    copt.struct_size = sizeof(copt);
    copt.opacity = params->opacity;
    copt.cancel = opts->cancel;
    copt.cancel_context = opts->cancel_ctx;
    ps = qwpixel_composite(&dimg, &simg, params->x, params->y, &copt);
    if (ps != QW_PIXEL_OK) {
        QwiStatus st = qwip_status_from_pixel(ps);
        QwiDiagnosticCode code = QWI_DIAG_INTERNAL;
        const char *detail = "delegated qwpixel_composite failed";
        if (ps == QW_PIXEL_ERR_CANCELLED) {
            code = QWI_DIAG_CANCELLED;
            detail = "cancellation requested during Pixel compositing";
        } else if (ps == QW_PIXEL_ERR_INVALID_ARGUMENT) {
            code = QWI_DIAG_PARAM;
        } else if (ps == QW_PIXEL_ERR_UNSUPPORTED) {
            code = QWI_DIAG_UNSUPPORTED;
        }
        qwip_zero_view(dst);
        return qwip_fail(diag, QWI_OP_COMPOSITE_OVER, st, code, 0,
                         (uint64_t)ps, 0, 0, detail);
    }
    stats->loss_flags |= QWI_LOSS_ALPHA | QWI_LOSS_QUANTIZATION;
    return QWI_OK;
}

static QwiStatus comp_u8_masked(const QwiView *src, QwiView *dst,
                                int32_t ox, int32_t oy, uint8_t opacity,
                                const QwiView *mask, int feather,
                                const QwiFeatherCompositeParams *fp,
                                const QwipOpts *opts, QwipStats *stats,
                                QwiDiagnostic *diag, QwiOperation op) {
    QwipScratch scratch;
    QwiStatus st;
    QwPixelImage simg;
    QwPixelImage dimg;
    QwPixelImage timg;
    QwPixelCompositeOptions copt;
    QwPixelStatus ps;
    size_t temp_bytes;
    uint32_t x;
    uint32_t y;
    int src_has_alpha = src->channels == 4u;
    int premul = src->channels == 4u &&
                 src->alpha == QWI_ALPHA_PREMULTIPLIED;
    QwPixelFormat tformat = src_has_alpha
                                ? (premul ? QW_PIXEL_RGBA32_PREMUL
                                          : QW_PIXEL_RGBA32)
                                : QW_PIXEL_RGBA32;
    uint64_t pixels = (uint64_t)src->width * (uint64_t)src->height;
    if (pixels > (uint64_t)SIZE_MAX / 4u) {
        return qwip_fail(diag, op, QWI_ERR_OVERFLOW, QWI_DIAG_OVERFLOW, 0, 0,
                         0, 0, "U8 masked temporary overflows size_t");
    }
    temp_bytes = (size_t)pixels * 4u;
    st = qwip_scratch_acquire(opts, temp_bytes, &scratch, diag, op);
    if (st != QWI_OK) return st;
    if (!qwip_to_pixel_image(src, &simg) || !qwip_to_pixel_image(dst, &dimg)) {
        qwip_scratch_release(opts, &scratch);
        return qwip_fail(diag, op, QWI_ERR_UNSUPPORTED, QWI_DIAG_UNSUPPORTED,
                         0, 0, 0, 0, "U8 compositing requires a Pixel format");
    }
    memset(&timg, 0, sizeof(timg));
    timg.pixels = (uint8_t *)scratch.data;
    timg.stride = (size_t)src->width * 4u;
    timg.size = timg.stride * (size_t)src->height;
    timg.width = src->width;
    timg.height = src->height;
    timg.format = tformat;
    if (!src_has_alpha) {
        ps = qwpixel_convert(&simg, &timg);
        if (ps != QW_PIXEL_OK) {
            qwip_scratch_release(opts, &scratch);
            qwip_zero_view(dst);
            return qwip_fail(diag, op, qwip_status_from_pixel(ps),
                             QWI_DIAG_INTERNAL, 0, (uint64_t)ps, 0, 0,
                             "qwpixel_convert to RGBA temporary failed");
        }
    } else {
        size_t row_bytes = (size_t)src->width * 4u;
        for (y = 0; y < src->height; ++y) {
            const unsigned char *srow = (const unsigned char *)src->data +
                                        (size_t)y * src->stride;
            unsigned char *trow = (unsigned char *)scratch.data +
                                  (size_t)y * timg.stride;
            memcpy(trow, srow, row_bytes);
        }
    }
    for (y = 0; y < src->height; ++y) {
        unsigned char *trow = (unsigned char *)scratch.data +
                              (size_t)y * timg.stride;
        if (qwip_cancel_requested(opts)) {
            qwip_scratch_release(opts, &scratch);
            qwip_zero_view(dst);
            return qwip_fail(diag, op, QWI_ERR_CANCELLED, QWI_DIAG_CANCELLED,
                             0, y, 0, 0,
                             "cancellation requested while building masked source");
        }
        for (x = 0; x < src->width; ++x) {
            unsigned char *p = trow + (size_t)x * 4u;
            double w = (double)opacity / 255.0;
            uint32_t m8 = 255u;
            double weight;
            if (mask != NULL) {
                m8 = comp_src_weight_u8_mask(mask, x, y, stats);
                w *= (double)m8 / 255.0;
            } else if (feather) {
                w *= feather_weight(x, y, src->width, src->height, fp);
            }
            weight = w;
            if (weight > 1.0) weight = 1.0;
            if (!src_has_alpha) {
                p[3] = quant_u8(weight);
            } else if (!premul) {
                p[3] = quant_u8(((double)p[3] / 255.0) * weight);
            } else {
                uint8_t a = quant_u8(((double)p[3] / 255.0) * weight);
                uint8_t r = quant_u8(((double)p[0] / 255.0) * weight);
                uint8_t g = quant_u8(((double)p[1] / 255.0) * weight);
                uint8_t b = quant_u8(((double)p[2] / 255.0) * weight);
                if (r > a) r = a;
                if (g > a) g = a;
                if (b > a) b = a;
                p[0] = r;
                p[1] = g;
                p[2] = b;
                p[3] = a;
            }
        }
    }
    memset(&copt, 0, sizeof(copt));
    copt.struct_size = sizeof(copt);
    copt.opacity = 255u;
    copt.cancel = opts->cancel;
    copt.cancel_context = opts->cancel_ctx;
    ps = qwpixel_composite(&dimg, &timg, ox, oy, &copt);
    qwip_scratch_release(opts, &scratch);
    if (ps != QW_PIXEL_OK) {
        QwiStatus pst = qwip_status_from_pixel(ps);
        QwiDiagnosticCode code = QWI_DIAG_INTERNAL;
        if (ps == QW_PIXEL_ERR_CANCELLED) code = QWI_DIAG_CANCELLED;
        else if (ps == QW_PIXEL_ERR_INVALID_ARGUMENT) code = QWI_DIAG_PARAM;
        else if (ps == QW_PIXEL_ERR_UNSUPPORTED) code = QWI_DIAG_UNSUPPORTED;
        qwip_zero_view(dst);
        return qwip_fail(diag, op, pst, code, 0, (uint64_t)ps, 0, 0,
                         "qwpixel_composite failed on masked/feathered source");
    }
    stats->loss_flags |= QWI_LOSS_ALPHA | QWI_LOSS_QUANTIZATION;
    return QWI_OK;
}

static QwiStatus comp_over(const QwiView *src, QwiView *dst,
                           const QwipOpts *opts, int32_t ox, int32_t oy,
                           uint8_t opacity, const QwiView *mask, int feather,
                           const QwiFeatherCompositeParams *fp,
                           QwipStats *stats, QwiDiagnostic *diag,
                           QwiOperation op) {
    if (src->type == QWI_TYPE_U8) {
        if (feather || mask != NULL) {
            return comp_u8_masked(src, dst, ox, oy, opacity, mask, feather,
                                  fp, opts, stats, diag, op);
        }
        {
            QwiCompositeParams p;
            p.x = ox;
            p.y = oy;
            p.opacity = opacity;
            return comp_u8_over(src, dst, &p, opts, stats, diag);
        }
    }
    stats->loss_flags |= QWI_LOSS_ALPHA;
    return comp_generic(src, dst, ox, oy, opacity, mask, feather, fp, opts,
                        stats, diag, op);
}

/* ---------------------------------------------------------------------- */
/* Public entry points                                                     */
/* ---------------------------------------------------------------------- */

QwiStatus qwimg_composite_over(const QwiView *src, QwiView *dst,
                             const QwiCompositeParams *params,
                             const QwiOptions *options, QwiDiagnostic *diag) {
    QwipOpts opts;
    QwipStats stats;
    QwiStatus st;
    if (!qwip_diag_prepare(diag, QWI_OP_COMPOSITE_OVER)) return QWI_ERR_INVALID_ARGUMENT;
    st = comp_prepare(src, dst, QWI_OP_COMPOSITE_OVER, options, diag, &opts);
    if (st != QWI_OK) return st;
    if (params == NULL) {
        return qwip_fail(diag, QWI_OP_COMPOSITE_OVER, QWI_ERR_INVALID_ARGUMENT,
                         QWI_DIAG_PARAM, 0, 0, 0, 0,
                         "composite params are NULL");
    }
    qwip_stats_init(&stats);
    st = qwip_budget(&opts, src, dst, 0u, diag, QWI_OP_COMPOSITE_OVER);
    if (st != QWI_OK) return st;
    st = comp_finite(src, NULL, &opts, diag, QWI_OP_COMPOSITE_OVER);
    if (st != QWI_OK) return st;
    st = qwip_preflight_cancel(&opts, diag, QWI_OP_COMPOSITE_OVER);
    if (st != QWI_OK) return st;
    if (params->opacity == 0u) {
        qwip_succeed(diag, &stats);
        return QWI_OK;
    }
    st = comp_over(src, dst, &opts, params->x, params->y, params->opacity,
                   NULL, 0, NULL, &stats, diag, QWI_OP_COMPOSITE_OVER);
    if (st != QWI_OK) return st;
    qwip_succeed(diag, &stats);
    return QWI_OK;
}

static QwiStatus comp_validate_mask(const QwiView *mask, const QwiView *src,
                                    const QwiView *dst, QwiDiagnostic *diag,
                                    QwiOperation op) {
    QwiStatus st;
    st = qwip_view_validate(mask, "mask", diag, op);
    if (st != QWI_OK) return st;
    if (mask->channels != 1u || mask->alpha != QWI_ALPHA_NONE) {
        return qwip_fail(diag, op, QWI_ERR_INVALID_ARGUMENT,
                         QWI_DIAG_PARAM, 0, (uint64_t)mask->channels, 1, 0,
                         "mask must be a single-channel view with alpha NONE");
    }
    if (mask->width != src->width || mask->height != src->height) {
        return qwip_fail(diag, op, QWI_ERR_INVALID_ARGUMENT, QWI_DIAG_VIEW, 0,
                         (uint64_t)mask->width, (uint64_t)src->width, 0,
                         "mask dimensions must equal source dimensions");
    }
    if (qwip_overlap(mask, src) || qwip_overlap(mask, dst)) {
        return qwip_fail(diag, op, QWI_ERR_ALIAS, QWI_DIAG_ALIAS, 0, 0, 0, 0,
                         "mask must not overlap source or destination");
    }
    return QWI_OK;
}

QwiStatus qwimg_composite_masked(const QwiView *src, QwiView *dst,
                               const QwiMaskCompositeParams *params,
                               const QwiOptions *options,
                               QwiDiagnostic *diag) {
    QwipOpts opts;
    QwipStats stats;
    QwiStatus st;
    size_t required = 0u;
    uint64_t pixels;
    if (!qwip_diag_prepare(diag, QWI_OP_COMPOSITE_MASKED)) return QWI_ERR_INVALID_ARGUMENT;
    st = comp_prepare(src, dst, QWI_OP_COMPOSITE_MASKED, options, diag, &opts);
    if (st != QWI_OK) return st;
    if (params == NULL) {
        return qwip_fail(diag, QWI_OP_COMPOSITE_MASKED, QWI_ERR_INVALID_ARGUMENT,
                         QWI_DIAG_PARAM, 0, 0, 0, 0,
                         "masked composite params are NULL");
    }
    st = comp_validate_mask(params->mask, src, dst, diag,
                            QWI_OP_COMPOSITE_MASKED);
    if (st != QWI_OK) return st;
    pixels = (uint64_t)src->width * (uint64_t)src->height;
    if (src->type == QWI_TYPE_U8) {
        if (pixels > (uint64_t)SIZE_MAX / 4u) {
            return qwip_fail(diag, QWI_OP_COMPOSITE_MASKED, QWI_ERR_OVERFLOW,
                             QWI_DIAG_OVERFLOW, 0, 0, 0, 0,
                             "masked composite temporary overflows size_t");
        }
        required = (size_t)pixels * 4u;
    }
    qwip_stats_init(&stats);
    st = qwip_budget(&opts, src, dst, required, diag,
                     QWI_OP_COMPOSITE_MASKED);
    if (st != QWI_OK) return st;
    st = comp_finite(src, params->mask, &opts, diag,
                     QWI_OP_COMPOSITE_MASKED);
    if (st != QWI_OK) return st;
    st = qwip_preflight_cancel(&opts, diag, QWI_OP_COMPOSITE_MASKED);
    if (st != QWI_OK) return st;
    if (params->opacity == 0u) {
        qwip_succeed(diag, &stats);
        return QWI_OK;
    }
    st = comp_over(src, dst, &opts, params->x, params->y, params->opacity,
                   params->mask, 0, NULL, &stats, diag,
                   QWI_OP_COMPOSITE_MASKED);
    if (st != QWI_OK) return st;
    qwip_succeed(diag, &stats);
    return QWI_OK;
}

QwiStatus qwimg_composite_feather(const QwiView *src, QwiView *dst,
                                const QwiFeatherCompositeParams *params,
                                const QwiOptions *options,
                                QwiDiagnostic *diag) {
    QwipOpts opts;
    QwipStats stats;
    QwiStatus st;
    size_t required = 0u;
    uint64_t pixels;
    if (!qwip_diag_prepare(diag, QWI_OP_COMPOSITE_FEATHER)) return QWI_ERR_INVALID_ARGUMENT;
    st = comp_prepare(src, dst, QWI_OP_COMPOSITE_FEATHER, options, diag,
                      &opts);
    if (st != QWI_OK) return st;
    if (params == NULL ||
        (uint64_t)params->left + params->right > src->width ||
        (uint64_t)params->top + params->bottom > src->height) {
        return qwip_fail(diag, QWI_OP_COMPOSITE_FEATHER, QWI_ERR_INVALID_ARGUMENT,
                         QWI_DIAG_PARAM, 0, 0, 0, 0,
                         "feather margins are NULL or exceed source dimensions");
    }
    pixels = (uint64_t)src->width * (uint64_t)src->height;
    if (src->type == QWI_TYPE_U8) {
        if (pixels > (uint64_t)SIZE_MAX / 4u) {
            return qwip_fail(diag, QWI_OP_COMPOSITE_FEATHER, QWI_ERR_OVERFLOW,
                             QWI_DIAG_OVERFLOW, 0, 0, 0, 0,
                             "feather composite temporary overflows size_t");
        }
        required = (size_t)pixels * 4u;
    }
    qwip_stats_init(&stats);
    st = qwip_budget(&opts, src, dst, required, diag,
                     QWI_OP_COMPOSITE_FEATHER);
    if (st != QWI_OK) return st;
    st = comp_finite(src, NULL, &opts, diag, QWI_OP_COMPOSITE_FEATHER);
    if (st != QWI_OK) return st;
    st = qwip_preflight_cancel(&opts, diag, QWI_OP_COMPOSITE_FEATHER);
    if (st != QWI_OK) return st;
    if (params->opacity == 0u) {
        qwip_succeed(diag, &stats);
        return QWI_OK;
    }
    st = comp_over(src, dst, &opts, params->x, params->y, params->opacity,
                   NULL, 1, params, &stats, diag,
                   QWI_OP_COMPOSITE_FEATHER);
    if (st != QWI_OK) return st;
    qwip_succeed(diag, &stats);
    return QWI_OK;
}

QwiStatus qwimg_region_replace(const QwiView *src, QwiView *dst,
                             const QwiRegionReplaceParams *params,
                             const QwiOptions *options, QwiDiagnostic *diag) {
    QwipOpts opts;
    QwipStats stats;
    QwiStatus st;
    size_t row_bytes;
    size_t temp_bytes;
    uint32_t y;
    if (!qwip_diag_prepare(diag, QWI_OP_REGION_REPLACE)) return QWI_ERR_INVALID_ARGUMENT;
    st = comp_prepare(src, dst, QWI_OP_REGION_REPLACE, options, diag, &opts);
    if (st != QWI_OK) return st;
    if (params == NULL ||
        !qwimg_rect_is_valid(&params->src_rect, src->width, src->height) ||
        !qwimg_rect_is_valid(&params->dst_rect, dst->width, dst->height) ||
        params->src_rect.width != params->dst_rect.width ||
        params->src_rect.height != params->dst_rect.height) {
        return qwip_fail(diag, QWI_OP_REGION_REPLACE, QWI_ERR_INVALID_ARGUMENT,
                         QWI_DIAG_ROI, 0, 0, 0, 0,
                         "region rectangles must be valid, equal-sized and inside their views");
    }
    qwip_stats_init(&stats);
    row_bytes = (size_t)params->dst_rect.width * (size_t)dst->channels *
                qwimg_type_size(dst->type);
    if (dst->type == QWI_TYPE_U8) {
        uint64_t pixels = (uint64_t)params->dst_rect.width *
                          (uint64_t)params->dst_rect.height;
        if (pixels > (uint64_t)SIZE_MAX / (dst->channels * 1u)) {
            return qwip_fail(diag, QWI_OP_REGION_REPLACE, QWI_ERR_OVERFLOW,
                             QWI_DIAG_OVERFLOW, 0, 0, 0, 0,
                             "region replace temporary overflows size_t");
        }
        temp_bytes = (size_t)pixels * (size_t)dst->channels;
        st = qwip_budget(&opts, src, dst, temp_bytes, diag,
                         QWI_OP_REGION_REPLACE);
        if (st != QWI_OK) return st;
    } else {
        temp_bytes = 0u;
        st = qwip_budget(&opts, src, dst, 0u, diag, QWI_OP_REGION_REPLACE);
        if (st != QWI_OK) return st;
    }
    st = qwip_check_finite_input(src, &opts, diag, QWI_OP_REGION_REPLACE,
                                 "source");
    if (st != QWI_OK) return st;
    st = qwip_preflight_cancel(&opts, diag, QWI_OP_REGION_REPLACE);
    if (st != QWI_OK) return st;
    if (dst->type == QWI_TYPE_U8) {
        QwipScratch scratch;
        QwPixelImage simg;
        QwPixelImage timg;
        QwPixelStatus ps;
        st = qwip_scratch_acquire(&opts, temp_bytes, &scratch, diag,
                                  QWI_OP_REGION_REPLACE);
        if (st != QWI_OK) return st;
        if (!qwip_to_pixel_image(src, &simg)) {
            qwip_scratch_release(&opts, &scratch);
            return qwip_fail(diag, QWI_OP_REGION_REPLACE, QWI_ERR_UNSUPPORTED,
                             QWI_DIAG_UNSUPPORTED, 0, 0, 0, 0,
                             "U8 region replacement requires a Pixel format");
        }
        memset(&timg, 0, sizeof(timg));
        timg.pixels = (uint8_t *)scratch.data;
        timg.stride = row_bytes;
        timg.size = row_bytes * params->dst_rect.height;
        timg.width = params->dst_rect.width;
        timg.height = params->dst_rect.height;
        if (!qwip_pixel_format_for(dst, &timg.format)) {
            qwip_scratch_release(&opts, &scratch);
            return qwip_fail(diag, QWI_OP_REGION_REPLACE, QWI_ERR_UNSUPPORTED,
                             QWI_DIAG_UNSUPPORTED, 0, 0, 0, 0,
                             "U8 region replacement requires a Pixel format");
        }
        ps = qwpixel_crop(&simg, &timg, (int32_t)params->src_rect.x,
                          (int32_t)params->src_rect.y,
                          params->src_rect.width, params->src_rect.height);
        if (ps != QW_PIXEL_OK) {
            qwip_scratch_release(&opts, &scratch);
            qwip_zero_view(dst);
            return qwip_fail(diag, QWI_OP_REGION_REPLACE,
                             qwip_status_from_pixel(ps), QWI_DIAG_INTERNAL, 0,
                             (uint64_t)ps, 0, 0, "qwpixel_crop failed");
        }
        for (y = 0; y < params->dst_rect.height; ++y) {
            unsigned char *drow = (unsigned char *)dst->data +
                                  (size_t)(params->dst_rect.y + y) * dst->stride;
            if (qwip_cancel_requested(&opts)) {
                qwip_scratch_release(&opts, &scratch);
                qwip_zero_view(dst);
                return qwip_fail(diag, QWI_OP_REGION_REPLACE,
                                 QWI_ERR_CANCELLED, QWI_DIAG_CANCELLED, 0, y,
                                 0, 0,
                                 "cancellation requested during region replacement");
            }
            memcpy(drow + (size_t)params->dst_rect.x * qwip_pixel_bytes(dst),
                   scratch.data + (size_t)y * row_bytes, row_bytes);
        }
        qwip_scratch_release(&opts, &scratch);
        qwip_succeed(diag, &stats);
        return QWI_OK;
    }
    for (y = 0; y < params->dst_rect.height; ++y) {
        const unsigned char *srow = (const unsigned char *)src->data +
                                    (size_t)(params->src_rect.y + y) * src->stride;
        unsigned char *drow;
        if (qwip_cancel_requested(&opts)) {
            if (y > 0u) qwip_zero_view(dst);
            return qwip_fail(diag, QWI_OP_REGION_REPLACE, QWI_ERR_CANCELLED,
                             QWI_DIAG_CANCELLED, 0, y, 0, 0,
                             "cancellation requested during region replacement");
        }
        drow = (unsigned char *)dst->data +
               (size_t)(params->dst_rect.y + y) * dst->stride;
        memcpy(drow + (size_t)params->dst_rect.x * qwip_pixel_bytes(dst),
               srow + (size_t)params->src_rect.x * qwip_pixel_bytes(src),
               row_bytes);
    }
    qwip_succeed(diag, &stats);
    return QWI_OK;
}
