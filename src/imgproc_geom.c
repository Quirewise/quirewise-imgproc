/* quirewise-imgproc geometry: lossless copies, affine/scale/rotate/pyramid
 * sampling (Pixel for U8; native U16/F32), perspective and coordinate remap
 * (native generic coordinate sampler for all types). */

#include "imgproc_internal.h"

#include <stdlib.h>
#include <string.h>

static int geom_mode_valid(QwiSampleMode mode) {
    return mode == QWI_SAMPLE_NEAREST || mode == QWI_SAMPLE_BILINEAR ||
           mode == QWI_SAMPLE_AREA;
}

static void geom_zero_pixel(QwiView *dst, uint32_t x, uint32_t y) {
    unsigned char *row = (unsigned char *)dst->data + (size_t)y * dst->stride;
    memset(row + (size_t)x * qwip_pixel_bytes(dst), 0, qwip_pixel_bytes(dst));
}

static QwiStatus geom_matrix_check_dst(const QwgMatrix *m, const QwiView *dst,
                                       QwiDiagnostic *diag, QwiOperation op) {
    static const double xs[5] = {0.0, 1.0, 0.0, 1.0, 0.5};
    static const double ys[5] = {0.0, 0.0, 1.0, 1.0, 0.5};
    uint32_t i;
    for (i = 0; i < 5u; ++i) {
        QwgPoint p;
        QwgStatus gs;
        double dx = xs[i] * (double)dst->width;
        double dy = ys[i] * (double)dst->height;
        gs = qwg_matrix_apply_point(m, dx, dy, &p);
        if (gs != QWG_OK || !isfinite(p.x) || !isfinite(p.y)) {
            return qwip_fail(diag, op, QWI_ERR_NONFINITE, QWI_DIAG_NONFINITE,
                             0, (uint64_t)i, 0, 0,
                             "affine maps a destination point outside the finite range");
        }
    }
    return QWI_OK;
}

/* Nearest sample of src at continuous coordinate; raw samples are copied. */
static QwiStatus geom_nearest_copy(const QwiView *src, QwiView *dst,
                                   uint32_t dx, uint32_t dy, double sx,
                                   double sy, QwiEdgeMode edge) {
    uint32_t ix;
    uint32_t iy;
    int inside;
    if (!isfinite(sx) || !isfinite(sy)) return QWI_ERR_NONFINITE;
    inside = sx >= 0.0 && sx < (double)src->width && sy >= 0.0 &&
             sy < (double)src->height;
    if (!inside) {
        if (edge == QWI_EDGE_TRANSPARENT) {
            geom_zero_pixel(dst, dx, dy);
            return QWI_OK;
        }
        if (sx <= 0.0) {
            ix = 0u;
        } else if (sx >= (double)src->width) {
            ix = src->width - 1u;
        } else {
            ix = (uint32_t)sx;
        }
        if (sy <= 0.0) {
            iy = 0u;
        } else if (sy >= (double)src->height) {
            iy = src->height - 1u;
        } else {
            iy = (uint32_t)sy;
        }
    } else {
        ix = (uint32_t)sx;
        iy = (uint32_t)sy;
    }
    qwip_copy_raw_pixel(src, ix, iy, dst, dx, dy);
    return QWI_OK;
}

QwiStatus qwip_generic_sample_bilinear(const QwiView *src, double sx,
                                       double sy, QwiEdgeMode edge,
                                       double values[4], QwipStats *stats) {
    double fx;
    double fy;
    double tx;
    double ty;
    int64_t x0;
    int64_t y0;
    uint32_t xa;
    uint32_t xb;
    uint32_t ya;
    uint32_t yb;
    double csum[4] = {0.0, 0.0, 0.0, 0.0};
    double asum = 0.0;
    uint32_t c;
    int alpha = src->channels == 4u;
    if (!isfinite(sx) || !isfinite(sy)) return QWI_ERR_NONFINITE;
    if (edge == QWI_EDGE_TRANSPARENT) {
        if (!(sx >= 0.0 && sx < (double)src->width && sy >= 0.0 &&
              sy < (double)src->height)) {
            for (c = 0; c < 4u; ++c) values[c] = 0.0;
            stats->loss_flags |= QWI_LOSS_INTERPOLATION;
            return QWI_OK;
        }
        fx = sx - 0.5;
        fy = sy - 0.5;
    } else {
        fx = sx - 0.5;
        fy = sy - 0.5;
        if (fx < 0.0) fx = 0.0;
        if (fx > (double)(src->width - 1u)) fx = (double)(src->width - 1u);
        if (fy < 0.0) fy = 0.0;
        if (fy > (double)(src->height - 1u)) fy = (double)(src->height - 1u);
    }
    x0 = (int64_t)floor(fx);
    y0 = (int64_t)floor(fy);
    tx = fx - (double)x0;
    ty = fy - (double)y0;
    xa = x0 < 0 ? 0u : (x0 >= (int64_t)src->width
                            ? src->width - 1u
                            : (uint32_t)x0);
    xb = x0 + 1 < 0 ? 0u
                    : (x0 + 1 >= (int64_t)src->width
                           ? src->width - 1u
                           : (uint32_t)(x0 + 1));
    ya = y0 < 0 ? 0u : (y0 >= (int64_t)src->height
                            ? src->height - 1u
                            : (uint32_t)y0);
    yb = y0 + 1 < 0 ? 0u
                    : (y0 + 1 >= (int64_t)src->height
                           ? src->height - 1u
                           : (uint32_t)(y0 + 1));
    {
        uint32_t i;
        double w[4];
        uint32_t px[4];
        uint32_t py[4];
        px[0] = xa; px[1] = xb; px[2] = xa; px[3] = xb;
        py[0] = ya; py[1] = ya; py[2] = yb; py[3] = yb;
        w[0] = (1.0 - tx) * (1.0 - ty);
        w[1] = tx * (1.0 - ty);
        w[2] = (1.0 - tx) * ty;
        w[3] = tx * ty;
        for (i = 0; i < 4u; ++i) {
            double a = 1.0;
            double weight = w[i];
            if (alpha) {
                a = qwip_read_norm(src, px[i], py[i], 3u);
                asum += weight * a;
            } else {
                asum += weight;
            }
            for (c = 0; c < src->channels; ++c) {
                double v = qwip_read_norm(src, px[i], py[i], c);
                if (alpha && src->alpha == QWI_ALPHA_STRAIGHT) v *= a;
                csum[c] += weight * v;
            }
        }
    }
    for (c = 0; c < src->channels; ++c) {
        if (alpha && c == 3u) {
            values[c] = asum;
        } else if (alpha && src->alpha == QWI_ALPHA_PREMULTIPLIED) {
            values[c] = csum[c];
        } else {
            values[c] = asum > 0.0 ? csum[c] / asum : 0.0;
        }
    }
    if (!alpha) {
        values[3] = 0.0;
        for (c = 0; c < 4u; ++c) {
            if (c >= src->channels) values[c] = 0.0;
        }
    }
    stats->loss_flags |= QWI_LOSS_INTERPOLATION;
    return QWI_OK;
}

static QwiStatus geom_sample_one(const QwiView *src, QwiView *dst, uint32_t dx,
                                 uint32_t dy, double sx, double sy,
                                 QwiSampleMode mode, QwiEdgeMode edge,
                                 QwipStats *stats) {
    if (mode == QWI_SAMPLE_NEAREST) {
        return geom_nearest_copy(src, dst, dx, dy, sx, sy, edge);
    }
    {
        double values[4] = {0.0, 0.0, 0.0, 0.0};
        QwiStatus st = qwip_generic_sample_bilinear(src, sx, sy, edge, values,
                                                    stats);
        if (st != QWI_OK) return st;
        qwip_emit_pixel(dst, dx, dy, values, stats);
        return QWI_OK;
    }
}

QwiStatus qwip_geom_pixel_affine(const QwiView *src, QwiView *dst,
                                 const QwgMatrix *matrix, QwiSampleMode mode,
                                 QwiEdgeMode edge, const QwipOpts *opts,
                                 QwiDiagnostic *diag, QwiOperation op,
                                 QwipStats *stats) {
    QwPixelImage simg;
    QwPixelImage dimg;
    QwPixelAffine aff;
    QwPixelSampleOptions popts;
    QwPixelStatus ps;
    QwPixelSampleMode pmode;
    if (!qwip_to_pixel_image(src, &simg) ||
        !qwip_to_pixel_image(dst, &dimg)) {
        return qwip_fail(diag, op, QWI_ERR_UNSUPPORTED, QWI_DIAG_UNSUPPORTED,
                         0, 0, 0, 0, "Pixel delegation requires an 8-bit Pixel format");
    }
    aff = qwip_matrix_to_pixel_affine(matrix);
    memset(&popts, 0, sizeof(popts));
    popts.struct_size = sizeof(popts);
    if (mode == QWI_SAMPLE_NEAREST) {
        pmode = QW_PIXEL_SAMPLE_NEAREST;
    } else if (mode == QWI_SAMPLE_BILINEAR) {
        pmode = QW_PIXEL_SAMPLE_BILINEAR;
    } else {
        pmode = QW_PIXEL_SAMPLE_AREA;
    }
    popts.mode = pmode;
    popts.edge = edge == QWI_EDGE_TRANSPARENT ? QW_PIXEL_EDGE_TRANSPARENT
                                              : QW_PIXEL_EDGE_CLAMP;
    popts.max_pixels = opts->max_pixels;
    popts.max_bytes = opts->max_bytes;
    popts.cancel = opts->cancel;
    popts.cancel_context = opts->cancel_ctx;
    ps = qwpixel_sample_affine(&simg, &dimg, &aff, &popts);
    if (ps != QW_PIXEL_OK) {
        QwiStatus st = qwip_status_from_pixel(ps);
        QwiDiagnosticCode code = QWI_DIAG_INTERNAL;
        const char *detail = "delegated qwpixel_sample_affine failed";
        if (ps == QW_PIXEL_ERR_CANCELLED) {
            code = QWI_DIAG_CANCELLED;
            detail = "cancellation requested during Pixel sampling";
        } else if (ps == QW_PIXEL_ERR_RESOURCE_LIMIT) {
            code = QWI_DIAG_BUDGET;
            detail = "Pixel sampling rejected the destination budget";
        } else if (ps == QW_PIXEL_ERR_UNSUPPORTED) {
            code = QWI_DIAG_UNSUPPORTED;
            detail = "Pixel sampling reports an unsupported combination";
        } else if (ps == QW_PIXEL_ERR_INVALID_ARGUMENT) {
            code = QWI_DIAG_PARAM;
            detail = "Pixel sampling rejected an argument";
        }
        qwip_zero_view(dst);
        return qwip_fail(diag, op, st, code, 0, (uint64_t)ps, 0, 0, detail);
    }
    if (mode != QWI_SAMPLE_NEAREST) {
        stats->loss_flags |= QWI_LOSS_INTERPOLATION;
        if (dst->type != QWI_TYPE_F32) stats->loss_flags |= QWI_LOSS_QUANTIZATION;
    }
    return QWI_OK;
}

QwiStatus qwip_geom_native_affine(const QwiView *src, QwiView *dst,
                                  const QwgMatrix *matrix, QwiSampleMode mode,
                                  QwiEdgeMode edge, const QwipOpts *opts,
                                  QwipStats *stats, QwiDiagnostic *diag,
                                  QwiOperation op) {
    uint32_t x;
    uint32_t y;
    int wrote = 0;
    (void)opts;
    if (mode == QWI_SAMPLE_AREA) {
        return qwip_fail(diag, op, QWI_ERR_UNSUPPORTED, QWI_DIAG_UNSUPPORTED,
                         0, (uint64_t)mode, 0, 0,
                         "AREA sampling is supported for U8 Pixel sampling only");
    }
    for (y = 0; y < dst->height; ++y) {
        if (qwip_cancel_requested(opts)) {
            if (wrote) qwip_zero_view(dst);
            return qwip_fail(diag, op, QWI_ERR_CANCELLED, QWI_DIAG_CANCELLED,
                             0, y, 0, 0,
                             "cancellation requested during sampling");
        }
        for (x = 0; x < dst->width; ++x) {
            QwgPoint p;
            QwgStatus gs;
            QwiStatus st;
            gs = qwg_matrix_apply_point(matrix, (double)x + 0.5,
                                        (double)y + 0.5, &p);
            if (gs != QWG_OK || !isfinite(p.x) || !isfinite(p.y)) {
                if (wrote) qwip_zero_view(dst);
                return qwip_fail(diag, op, QWI_ERR_NONFINITE,
                                 QWI_DIAG_NONFINITE,
                                 (uint64_t)y * dst->stride +
                                     (uint64_t)x * qwip_pixel_bytes(dst),
                                 0, 0, 0,
                                 "affine mapped a pixel outside the finite range");
            }
            st = geom_sample_one(src, dst, x, y, p.x, p.y, mode, edge, stats);
            if (st != QWI_OK) {
                if (wrote) qwip_zero_view(dst);
                return qwip_fail(diag, op, st, QWI_DIAG_NONFINITE,
                                 (uint64_t)y * dst->stride, 0, 0, 0,
                                 "affine sampled a non-finite coordinate");
            }
            wrote = 1;
        }
    }
    return QWI_OK;
}

static QwiStatus geom_validate_sampling(const QwiView *src,
                                        QwiSampleMode mode, QwiEdgeMode edge,
                                        QwiDiagnostic *diag, QwiOperation op) {
    if (!geom_mode_valid(mode)) {
        return qwip_fail(diag, op, QWI_ERR_INVALID_ARGUMENT, QWI_DIAG_PARAM,
                         0, (uint64_t)mode, 3, 0,
                         "sampling mode must be NEAREST, BILINEAR or AREA");
    }
    if (!qwip_sampling_edge_valid(edge)) {
        return qwip_fail(diag, op, QWI_ERR_INVALID_ARGUMENT, QWI_DIAG_PARAM,
                         0, (uint64_t)edge, 2, 0,
                         "sampling edge must be CLAMP or TRANSPARENT");
    }
    if (src->type != QWI_TYPE_U8 && mode == QWI_SAMPLE_AREA) {
        return qwip_fail(diag, op, QWI_ERR_UNSUPPORTED, QWI_DIAG_UNSUPPORTED,
                         0, (uint64_t)src->type, 0, 0,
                         "AREA sampling is only defined for U8 via Pixel");
    }
    return QWI_OK;
}

static QwiStatus geom_preflight(const QwiView *src, QwiView *dst,
                                const QwipOpts *opts, QwiDiagnostic *diag,
                                QwiOperation op) {
    QwiStatus st;
    st = qwip_budget(opts, src, dst, 0u, diag, op);
    if (st != QWI_OK) return st;
    st = qwip_check_finite_input(src, opts, diag, op, "source");
    if (st != QWI_OK) return st;
    return qwip_preflight_cancel(opts, diag, op);
}

static QwiStatus geom_apply_matrix(const QwiView *src, QwiView *dst,
                                   const QwgMatrix *matrix, QwiSampleMode mode,
                                   QwiEdgeMode edge, const QwipOpts *opts,
                                   QwipStats *stats, QwiDiagnostic *diag,
                                   QwiOperation op) {
    QwiStatus st;
    if (!qwip_matrix_finite(matrix)) {
        return qwip_fail(diag, op, QWI_ERR_NONFINITE, QWI_DIAG_NONFINITE, 0,
                         0, 0, 0, "affine matrix has a non-finite entry");
    }
    st = geom_matrix_check_dst(matrix, dst, diag, op);
    if (st != QWI_OK) return st;
    if (src->type == QWI_TYPE_U8) {
        return qwip_geom_pixel_affine(src, dst, matrix, mode, edge, opts, diag,
                                      op, stats);
    }
    return qwip_geom_native_affine(src, dst, matrix, mode, edge, opts, stats,
                                   diag, op);
}

QwiStatus qwimg_crop(const QwiView *src, QwiView *dst,
                   const QwiRect *src_rect, const QwiOptions *options,
                   QwiDiagnostic *diag) {
    QwipOpts opts;
    QwipStats stats;
    QwiStatus st;
    uint32_t x;
    uint32_t y;
    if (!qwip_diag_prepare(diag, QWI_OP_CROP)) return QWI_ERR_INVALID_ARGUMENT;
    st = qwip_resolve_options(options, &opts, diag, QWI_OP_CROP);
    if (st != QWI_OK) return st;
    st = qwip_check_pair(src, dst, QWI_OP_CROP, diag);
    if (st != QWI_OK) return st;
    if (src_rect == NULL || !qwimg_rect_is_valid(src_rect, src->width, src->height)) {
        return qwip_fail(diag, QWI_OP_CROP, QWI_ERR_INVALID_ARGUMENT,
                         QWI_DIAG_ROI, 0, 0, 0, 0,
                         "crop rectangle is out of bounds or empty");
    }
    if (dst->width != src_rect->width || dst->height != src_rect->height) {
        return qwip_fail(diag, QWI_OP_CROP, QWI_ERR_INVALID_ARGUMENT,
                         QWI_DIAG_ROI, 0, (uint64_t)dst->width,
                         (uint64_t)src_rect->width, 0,
                         "crop destination dimensions must equal the rectangle");
    }
    qwip_stats_init(&stats);
    st = geom_preflight(src, dst, &opts, diag, QWI_OP_CROP);
    if (st != QWI_OK) return st;
    if (src->type == QWI_TYPE_U8) {
        QwPixelImage simg;
        QwPixelImage dimg;
        QwPixelStatus ps;
        if (!qwip_to_pixel_image(src, &simg) || !qwip_to_pixel_image(dst, &dimg)) {
            return qwip_fail(diag, QWI_OP_CROP, QWI_ERR_UNSUPPORTED,
                             QWI_DIAG_UNSUPPORTED, 0, 0, 0, 0,
                             "crop U8 delegation requires a Pixel format");
        }
        ps = qwpixel_crop(&simg, &dimg, (int32_t)src_rect->x,
                          (int32_t)src_rect->y, src_rect->width,
                          src_rect->height);
        if (ps != QW_PIXEL_OK) {
            QwiStatus pst = qwip_status_from_pixel(ps);
            qwip_zero_view(dst);
            return qwip_fail(diag, QWI_OP_CROP, pst, QWI_DIAG_INTERNAL, 0,
                             (uint64_t)ps, 0, 0, "qwpixel_crop failed");
        }
        qwip_succeed(diag, &stats);
        return QWI_OK;
    }
    for (y = 0; y < dst->height; ++y) {
        if (qwip_cancel_requested(&opts)) {
            if (y > 0u) qwip_zero_view(dst);
            return qwip_fail(diag, QWI_OP_CROP, QWI_ERR_CANCELLED,
                             QWI_DIAG_CANCELLED, 0, y, 0, 0,
                             "cancellation requested during crop");
        }
        for (x = 0; x < dst->width; ++x) {
            qwip_copy_raw_pixel(src, src_rect->x + x, src_rect->y + y, dst, x, y);
        }
    }
    qwip_succeed(diag, &stats);
    return QWI_OK;
}

QwiStatus qwimg_flip(const QwiView *src, QwiView *dst, QwiFlipAxis axis,
                   const QwiOptions *options, QwiDiagnostic *diag) {
    QwipOpts opts;
    QwipStats stats;
    QwiStatus st;
    uint32_t x;
    uint32_t y;
    if (!qwip_diag_prepare(diag, QWI_OP_FLIP)) return QWI_ERR_INVALID_ARGUMENT;
    st = qwip_resolve_options(options, &opts, diag, QWI_OP_FLIP);
    if (st != QWI_OK) return st;
    st = qwip_check_pair(src, dst, QWI_OP_FLIP, diag);
    if (st != QWI_OK) return st;
    if (axis != QWI_FLIP_HORIZONTAL && axis != QWI_FLIP_VERTICAL &&
        axis != QWI_FLIP_BOTH) {
        return qwip_fail(diag, QWI_OP_FLIP, QWI_ERR_INVALID_ARGUMENT,
                         QWI_DIAG_PARAM, 0, (uint64_t)axis, 3, 0,
                         "unknown flip axis");
    }
    if (src->width != dst->width || src->height != dst->height) {
        return qwip_fail(diag, QWI_OP_FLIP, QWI_ERR_INVALID_ARGUMENT,
                         QWI_DIAG_PARAM, 0, 0, 0, 0,
                         "flip source and destination dimensions must match");
    }
    qwip_stats_init(&stats);
    st = geom_preflight(src, dst, &opts, diag, QWI_OP_FLIP);
    if (st != QWI_OK) return st;
    for (y = 0; y < dst->height; ++y) {
        if (qwip_cancel_requested(&opts)) {
            if (y > 0u) qwip_zero_view(dst);
            return qwip_fail(diag, QWI_OP_FLIP, QWI_ERR_CANCELLED,
                             QWI_DIAG_CANCELLED, 0, y, 0, 0,
                             "cancellation requested during flip");
        }
        for (x = 0; x < dst->width; ++x) {
            uint32_t sx = (axis == QWI_FLIP_HORIZONTAL ||
                           axis == QWI_FLIP_BOTH)
                              ? src->width - 1u - x
                              : x;
            uint32_t sy = (axis == QWI_FLIP_VERTICAL ||
                           axis == QWI_FLIP_BOTH)
                              ? src->height - 1u - y
                              : y;
            qwip_copy_raw_pixel(src, sx, sy, dst, x, y);
        }
    }
    qwip_succeed(diag, &stats);
    return QWI_OK;
}

/* Quarter-turn row kernels.  qwimg_rotate90 is a lossless raw-sample copy, so
 * dispatch once per row on the pixel byte width instead of paying the generic
 * qwip_copy_raw_pixel call and per-pixel pixel-size lookup for every sample.
 * The cases cover every valid (sample type, channel count) pair: U8
 * 1/3/4 bytes, U16 2/6/8 bytes and F32 4/12/16 bytes. */
#define QWIP_ROTATE90_CASE(N, BODY) \
    case (N):                       \
        BODY                        \
        break

static void geom_rotate90_reverse_pixels(unsigned char *dst_row,
                                         const unsigned char *src_row,
                                         uint32_t width, size_t pixel_bytes) {
    uint32_t x;
#define QWIP_REVERSE_BODY(N)                                                   \
    for (x = 0; x < width; ++x) {                                              \
        memcpy(dst_row + (size_t)x * (N),                                      \
               src_row + (size_t)(width - 1u - x) * (N), (N));                 \
    }
    switch (pixel_bytes) {
        QWIP_ROTATE90_CASE(1u, QWIP_REVERSE_BODY(1u));
        QWIP_ROTATE90_CASE(2u, QWIP_REVERSE_BODY(2u));
        QWIP_ROTATE90_CASE(3u, QWIP_REVERSE_BODY(3u));
        QWIP_ROTATE90_CASE(4u, QWIP_REVERSE_BODY(4u));
        QWIP_ROTATE90_CASE(6u, QWIP_REVERSE_BODY(6u));
        QWIP_ROTATE90_CASE(8u, QWIP_REVERSE_BODY(8u));
        QWIP_ROTATE90_CASE(12u, QWIP_REVERSE_BODY(12u));
        QWIP_ROTATE90_CASE(16u, QWIP_REVERSE_BODY(16u));
    default:
        for (x = 0; x < width; ++x) {
            memcpy(dst_row + (size_t)x * pixel_bytes,
                   src_row + (size_t)(width - 1u - x) * pixel_bytes,
                   pixel_bytes);
        }
        break;
    }
#undef QWIP_REVERSE_BODY
}

static void geom_rotate90_gather_forward(unsigned char *dst_row,
                                         const unsigned char *src_column,
                                         size_t row_stride, uint32_t count,
                                         size_t pixel_bytes) {
    uint32_t x;
#define QWIP_GATHER_FORWARD_BODY(N)                                            \
    for (x = 0; x < count; ++x) {                                              \
        memcpy(dst_row + (size_t)x * (N),                                      \
               src_column + (size_t)x * row_stride, (N));                      \
    }
    switch (pixel_bytes) {
        QWIP_ROTATE90_CASE(1u, QWIP_GATHER_FORWARD_BODY(1u));
        QWIP_ROTATE90_CASE(2u, QWIP_GATHER_FORWARD_BODY(2u));
        QWIP_ROTATE90_CASE(3u, QWIP_GATHER_FORWARD_BODY(3u));
        QWIP_ROTATE90_CASE(4u, QWIP_GATHER_FORWARD_BODY(4u));
        QWIP_ROTATE90_CASE(6u, QWIP_GATHER_FORWARD_BODY(6u));
        QWIP_ROTATE90_CASE(8u, QWIP_GATHER_FORWARD_BODY(8u));
        QWIP_ROTATE90_CASE(12u, QWIP_GATHER_FORWARD_BODY(12u));
        QWIP_ROTATE90_CASE(16u, QWIP_GATHER_FORWARD_BODY(16u));
    default:
        for (x = 0; x < count; ++x) {
            memcpy(dst_row + (size_t)x * pixel_bytes,
                   src_column + (size_t)x * row_stride, pixel_bytes);
        }
        break;
    }
#undef QWIP_GATHER_FORWARD_BODY
}

static void geom_rotate90_gather_backward(unsigned char *dst_row,
                                          const unsigned char *src_column,
                                          size_t row_stride, uint32_t count,
                                          size_t pixel_bytes) {
    uint32_t x;
#define QWIP_GATHER_BACKWARD_BODY(N)                                           \
    for (x = 0; x < count; ++x) {                                              \
        memcpy(dst_row + (size_t)x * (N),                                      \
               src_column - (size_t)x * row_stride, (N));                     \
    }
    switch (pixel_bytes) {
        QWIP_ROTATE90_CASE(1u, QWIP_GATHER_BACKWARD_BODY(1u));
        QWIP_ROTATE90_CASE(2u, QWIP_GATHER_BACKWARD_BODY(2u));
        QWIP_ROTATE90_CASE(3u, QWIP_GATHER_BACKWARD_BODY(3u));
        QWIP_ROTATE90_CASE(4u, QWIP_GATHER_BACKWARD_BODY(4u));
        QWIP_ROTATE90_CASE(6u, QWIP_GATHER_BACKWARD_BODY(6u));
        QWIP_ROTATE90_CASE(8u, QWIP_GATHER_BACKWARD_BODY(8u));
        QWIP_ROTATE90_CASE(12u, QWIP_GATHER_BACKWARD_BODY(12u));
        QWIP_ROTATE90_CASE(16u, QWIP_GATHER_BACKWARD_BODY(16u));
    default:
        for (x = 0; x < count; ++x) {
            memcpy(dst_row + (size_t)x * pixel_bytes,
                   src_column - (size_t)x * row_stride, pixel_bytes);
        }
        break;
    }
#undef QWIP_GATHER_BACKWARD_BODY
}

#undef QWIP_ROTATE90_CASE

QwiStatus qwimg_rotate90(const QwiView *src, QwiView *dst,
                       int quarter_turns, const QwiOptions *options,
                       QwiDiagnostic *diag) {
    QwipOpts opts;
    QwipStats stats;
    QwiStatus st;
    int turns;
    size_t pixel_bytes;
    uint32_t tile;
    uint32_t y;
    if (!qwip_diag_prepare(diag, QWI_OP_ROTATE90)) return QWI_ERR_INVALID_ARGUMENT;
    st = qwip_resolve_options(options, &opts, diag, QWI_OP_ROTATE90);
    if (st != QWI_OK) return st;
    st = qwip_check_pair(src, dst, QWI_OP_ROTATE90, diag);
    if (st != QWI_OK) return st;
    turns = quarter_turns % 4;
    if (turns < 0) turns += 4;
    if ((turns & 1) != 0) {
        if (dst->width != src->height || dst->height != src->width) {
            return qwip_fail(diag, QWI_OP_ROTATE90, QWI_ERR_INVALID_ARGUMENT,
                             QWI_DIAG_PARAM, 0, (uint64_t)dst->width,
                             (uint64_t)src->height, 0,
                             "odd quarter turns require swapped destination dimensions");
        }
    } else if (dst->width != src->width || dst->height != src->height) {
        return qwip_fail(diag, QWI_OP_ROTATE90, QWI_ERR_INVALID_ARGUMENT,
                         QWI_DIAG_PARAM, 0, (uint64_t)dst->width,
                         (uint64_t)src->width, 0,
                         "even quarter turns require matching dimensions");
    }
    qwip_stats_init(&stats);
    st = geom_preflight(src, dst, &opts, diag, QWI_OP_ROTATE90);
    if (st != QWI_OK) return st;
    pixel_bytes = qwip_pixel_bytes(src);
    if (turns == 1 || turns == 3) {
        /* 90/270 CW: blocked transpose.  A tile keeps both the gathered
         * source columns and the scattered destination rows in cache; each
         * tile row still polls cancellation and uses the specialized gather. */
        uint32_t x0;
        uint32_t x1;
        uint32_t y0;
        uint32_t y1;
        tile = pixel_bytes <= 4u ? 32u : 16u;
        for (y0 = 0u; y0 < dst->height; y0 += tile) {
            y1 = y0 + tile;
            if (y1 > dst->height) y1 = dst->height;
            for (x0 = 0u; x0 < dst->width; x0 += tile) {
                x1 = x0 + tile;
                if (x1 > dst->width) x1 = dst->width;
                for (y = y0; y < y1; ++y) {
                    unsigned char *dst_row =
                        (unsigned char *)dst->data + (size_t)y * dst->stride;
                    if (qwip_cancel_requested(&opts)) {
                        if (y0 > 0u || x0 > 0u || y > y0) {
                            qwip_zero_view(dst);
                        }
                        return qwip_fail(
                            diag, QWI_OP_ROTATE90, QWI_ERR_CANCELLED,
                            QWI_DIAG_CANCELLED, 0, y, 0, 0,
                            "cancellation requested during rotate90");
                    }
                    if (turns == 1) {
                        /* dst(x,y) <- src(y, height-1-x), x in [x0,x1). */
                        const unsigned char *src_column =
                            (const unsigned char *)src->data +
                            (size_t)(src->height - 1u - x0) * src->stride +
                            (size_t)y * pixel_bytes;
                        geom_rotate90_gather_backward(
                            dst_row + (size_t)x0 * pixel_bytes, src_column,
                            src->stride, x1 - x0, pixel_bytes);
                    } else {
                        /* dst(x,y) <- src(width-1-y, x), x in [x0,x1). */
                        const unsigned char *src_column =
                            (const unsigned char *)src->data +
                            (size_t)x0 * src->stride +
                            (size_t)(src->width - 1u - y) * pixel_bytes;
                        geom_rotate90_gather_forward(
                            dst_row + (size_t)x0 * pixel_bytes, src_column,
                            src->stride, x1 - x0, pixel_bytes);
                    }
                }
            }
        }
    } else {
        for (y = 0; y < dst->height; ++y) {
            unsigned char *dst_row =
                (unsigned char *)dst->data + (size_t)y * dst->stride;
            if (qwip_cancel_requested(&opts)) {
                if (y > 0u) qwip_zero_view(dst);
                return qwip_fail(diag, QWI_OP_ROTATE90, QWI_ERR_CANCELLED,
                                 QWI_DIAG_CANCELLED, 0, y, 0, 0,
                                 "cancellation requested during rotate90");
            }
            if (turns == 0) {
                /* Identity: one contiguous active-row copy; padding is untouched. */
                memcpy(dst_row,
                       (const unsigned char *)src->data +
                           (size_t)y * src->stride,
                       (size_t)src->width * pixel_bytes);
            } else {
                /* 180: copy each source row in reverse pixel order. */
                const unsigned char *src_row =
                    (const unsigned char *)src->data +
                    (size_t)(src->height - 1u - y) * src->stride;
                geom_rotate90_reverse_pixels(dst_row, src_row, src->width,
                                             pixel_bytes);
            }
        }
    }
    qwip_succeed(diag, &stats);
    return QWI_OK;
}

QwiStatus qwimg_rotate(const QwiView *src, QwiView *dst,
                     const QwiRotateParams *params, const QwiOptions *options,
                     QwiDiagnostic *diag) {
    QwipOpts opts;
    QwipStats stats;
    QwiStatus st;
    QwgMatrix m;
    QwgMatrix r;
    QwgMatrix t;
    QwgMatrix tmp;
    double angle;
    if (!qwip_diag_prepare(diag, QWI_OP_ROTATE)) return QWI_ERR_INVALID_ARGUMENT;
    st = qwip_resolve_options(options, &opts, diag, QWI_OP_ROTATE);
    if (st != QWI_OK) return st;
    st = qwip_check_pair(src, dst, QWI_OP_ROTATE, diag);
    if (st != QWI_OK) return st;
    if (params == NULL) {
        return qwip_fail(diag, QWI_OP_ROTATE, QWI_ERR_INVALID_ARGUMENT,
                         QWI_DIAG_PARAM, 0, 0, 0, 0, "rotate params are NULL");
    }
    angle = params->angle_degrees;
    if (!isfinite(angle)) {
        return qwip_fail(diag, QWI_OP_ROTATE, QWI_ERR_NONFINITE,
                         QWI_DIAG_NONFINITE, 0, 0, 0, 0,
                         "rotate angle must be finite");
    }
    st = geom_validate_sampling(src, params->mode, params->edge, diag,
                                QWI_OP_ROTATE);
    if (st != QWI_OK) return st;
    /* dst -> src: subtract dst centre, rotate by -angle, add src centre. */
    m = qwg_matrix_translate(-(double)dst->width / 2.0,
                             -(double)dst->height / 2.0);
    r = qwg_matrix_rotate(-angle);
    t = qwg_matrix_translate((double)src->width / 2.0,
                             (double)src->height / 2.0);
    if (qwg_matrix_multiply(&m, &r, &tmp) != QWG_OK ||
        qwg_matrix_multiply(&tmp, &t, &m) != QWG_OK) {
        return qwip_fail(diag, QWI_OP_ROTATE, QWI_ERR_NONFINITE,
                         QWI_DIAG_NONFINITE, 0, 0, 0, 0,
                         "rotate matrix composition failed");
    }
    qwip_stats_init(&stats);
    st = geom_preflight(src, dst, &opts, diag, QWI_OP_ROTATE);
    if (st != QWI_OK) return st;
    st = geom_apply_matrix(src, dst, &m, params->mode, params->edge, &opts,
                           &stats, diag, QWI_OP_ROTATE);
    if (st != QWI_OK) return st;
    qwip_succeed(diag, &stats);
    return QWI_OK;
}

QwiStatus qwimg_scale(const QwiView *src, QwiView *dst,
                    const QwiScaleParams *params, const QwiOptions *options,
                    QwiDiagnostic *diag) {
    QwipOpts opts;
    QwipStats stats;
    QwiStatus st;
    QwgMatrix m;
    if (!qwip_diag_prepare(diag, QWI_OP_SCALE)) return QWI_ERR_INVALID_ARGUMENT;
    st = qwip_resolve_options(options, &opts, diag, QWI_OP_SCALE);
    if (st != QWI_OK) return st;
    st = qwip_check_pair(src, dst, QWI_OP_SCALE, diag);
    if (st != QWI_OK) return st;
    if (params == NULL) {
        return qwip_fail(diag, QWI_OP_SCALE, QWI_ERR_INVALID_ARGUMENT,
                         QWI_DIAG_PARAM, 0, 0, 0, 0, "scale params are NULL");
    }
    st = geom_validate_sampling(src, params->mode, params->edge, diag,
                                QWI_OP_SCALE);
    if (st != QWI_OK) return st;
    m = qwg_matrix_scale((double)src->width / (double)dst->width,
                         (double)src->height / (double)dst->height);
    qwip_stats_init(&stats);
    st = geom_preflight(src, dst, &opts, diag, QWI_OP_SCALE);
    if (st != QWI_OK) return st;
    st = geom_apply_matrix(src, dst, &m, params->mode, params->edge, &opts,
                           &stats, diag, QWI_OP_SCALE);
    if (st != QWI_OK) return st;
    qwip_succeed(diag, &stats);
    return QWI_OK;
}

QwiStatus qwimg_affine(const QwiView *src, QwiView *dst,
                     const QwiAffineParams *params, const QwiOptions *options,
                     QwiDiagnostic *diag) {
    QwipOpts opts;
    QwipStats stats;
    QwiStatus st;
    if (!qwip_diag_prepare(diag, QWI_OP_AFFINE)) return QWI_ERR_INVALID_ARGUMENT;
    st = qwip_resolve_options(options, &opts, diag, QWI_OP_AFFINE);
    if (st != QWI_OK) return st;
    st = qwip_check_pair(src, dst, QWI_OP_AFFINE, diag);
    if (st != QWI_OK) return st;
    if (params == NULL) {
        return qwip_fail(diag, QWI_OP_AFFINE, QWI_ERR_INVALID_ARGUMENT,
                         QWI_DIAG_PARAM, 0, 0, 0, 0, "affine params are NULL");
    }
    st = geom_validate_sampling(src, params->mode, params->edge, diag,
                                QWI_OP_AFFINE);
    if (st != QWI_OK) return st;
    qwip_stats_init(&stats);
    st = geom_preflight(src, dst, &opts, diag, QWI_OP_AFFINE);
    if (st != QWI_OK) return st;
    st = geom_apply_matrix(src, dst, &params->dst_to_src, params->mode,
                           params->edge, &opts, &stats, diag, QWI_OP_AFFINE);
    if (st != QWI_OK) return st;
    qwip_succeed(diag, &stats);
    return QWI_OK;
}

static QwiStatus geom_sample_perspective_step(QwiStatus st, QwiView *dst,
                                              QwiDiagnostic *diag,
                                              QwiOperation op, int wrote) {
    if (st != QWI_OK) {
        if (wrote) qwip_zero_view(dst);
        return qwip_fail(diag, op, st, QWI_DIAG_NONFINITE, 0, 0, 0, 0,
                         "coordinate sampling produced a non-finite value");
    }
    return QWI_OK;
}

QwiStatus qwimg_perspective(const QwiView *src, QwiView *dst,
                          const QwiPerspectiveParams *params,
                          const QwiOptions *options, QwiDiagnostic *diag) {
    QwipOpts opts;
    QwipStats stats;
    QwiStatus st;
    uint32_t x;
    uint32_t y;
    int wrote = 0;
    int i;
    double det;
    if (!qwip_diag_prepare(diag, QWI_OP_PERSPECTIVE)) return QWI_ERR_INVALID_ARGUMENT;
    st = qwip_resolve_options(options, &opts, diag, QWI_OP_PERSPECTIVE);
    if (st != QWI_OK) return st;
    st = qwip_check_pair(src, dst, QWI_OP_PERSPECTIVE, diag);
    if (st != QWI_OK) return st;
    if (params == NULL) {
        return qwip_fail(diag, QWI_OP_PERSPECTIVE, QWI_ERR_INVALID_ARGUMENT,
                         QWI_DIAG_PARAM, 0, 0, 0, 0, "perspective params are NULL");
    }
    for (i = 0; i < 9; ++i) {
        if (!isfinite(params->H[i])) {
            return qwip_fail(diag, QWI_OP_PERSPECTIVE, QWI_ERR_NONFINITE,
                             QWI_DIAG_NONFINITE, (uint64_t)i, 0, 0, 0,
                             "homography has a non-finite entry");
        }
    }
    det = params->H[0] * (params->H[4] * params->H[8] -
                          params->H[5] * params->H[7]) -
          params->H[1] * (params->H[3] * params->H[8] -
                          params->H[5] * params->H[6]) +
          params->H[2] * (params->H[3] * params->H[7] -
                          params->H[4] * params->H[6]);
    if (!isfinite(det) || det == 0.0) {
        return qwip_fail(diag, QWI_OP_PERSPECTIVE, QWI_ERR_INVALID_ARGUMENT,
                         QWI_DIAG_PARAM, 0, 0, 0, 0,
                         "homography is singular");
    }
    if (params->mode != QWI_SAMPLE_NEAREST && params->mode != QWI_SAMPLE_BILINEAR) {
        return qwip_fail(diag, QWI_OP_PERSPECTIVE, QWI_ERR_UNSUPPORTED,
                         QWI_DIAG_UNSUPPORTED, 0, (uint64_t)params->mode, 2, 0,
                         "perspective supports NEAREST and BILINEAR only");
    }
    if (!qwip_sampling_edge_valid(params->edge)) {
        return qwip_fail(diag, QWI_OP_PERSPECTIVE, QWI_ERR_INVALID_ARGUMENT,
                         QWI_DIAG_PARAM, 0, (uint64_t)params->edge, 2, 0,
                         "sampling edge must be CLAMP or TRANSPARENT");
    }
    qwip_stats_init(&stats);
    st = geom_preflight(src, dst, &opts, diag, QWI_OP_PERSPECTIVE);
    if (st != QWI_OK) return st;
    if (params->mode == QWI_SAMPLE_BILINEAR) {
        stats.loss_flags |= QWI_LOSS_INTERPOLATION;
        if (dst->type != QWI_TYPE_F32) stats.loss_flags |= QWI_LOSS_QUANTIZATION;
    }
    for (y = 0; y < dst->height; ++y) {
        if (qwip_cancel_requested(&opts)) {
            if (wrote) qwip_zero_view(dst);
            return qwip_fail(diag, QWI_OP_PERSPECTIVE, QWI_ERR_CANCELLED,
                             QWI_DIAG_CANCELLED, 0, y, 0, 0,
                             "cancellation requested during perspective");
        }
        for (x = 0; x < dst->width; ++x) {
            double px = (double)x + 0.5;
            double py = (double)y + 0.5;
            double w = params->H[6] * px + params->H[7] * py + params->H[8];
            double nx = params->H[0] * px + params->H[1] * py + params->H[2];
            double ny = params->H[3] * px + params->H[4] * py + params->H[5];
            double sx;
            double sy;
            if (!(w > 0.0) || !isfinite(w) || !isfinite(nx) || !isfinite(ny)) {
                geom_zero_pixel(dst, x, y);
                wrote = 1;
                continue;
            }
            sx = nx / w;
            sy = ny / w;
            if (!isfinite(sx) || !isfinite(sy)) {
                st = geom_sample_perspective_step(QWI_ERR_NONFINITE, dst, diag,
                                                  QWI_OP_PERSPECTIVE, wrote);
                if (st != QWI_OK) return st;
                continue;
            }
            st = geom_sample_one(src, dst, x, y, sx, sy, params->mode,
                                 params->edge, &stats);
            if (st != QWI_OK) {
                st = geom_sample_perspective_step(st, dst, diag,
                                                  QWI_OP_PERSPECTIVE, wrote);
                if (st != QWI_OK) return st;
            }
            wrote = 1;
        }
    }
    qwip_succeed(diag, &stats);
    return QWI_OK;
}

QwiStatus qwimg_remap(const QwiView *src, QwiView *dst,
                    const QwiRemapParams *params, const QwiOptions *options,
                    QwiDiagnostic *diag) {
    QwipOpts opts;
    QwipStats stats;
    QwiStatus st;
    uint64_t count;
    uint64_t i;
    uint32_t x;
    uint32_t y;
    int wrote = 0;
    if (!qwip_diag_prepare(diag, QWI_OP_REMAP)) return QWI_ERR_INVALID_ARGUMENT;
    st = qwip_resolve_options(options, &opts, diag, QWI_OP_REMAP);
    if (st != QWI_OK) return st;
    st = qwip_check_pair(src, dst, QWI_OP_REMAP, diag);
    if (st != QWI_OK) return st;
    if (params == NULL || params->map_x == NULL || params->map_y == NULL) {
        return qwip_fail(diag, QWI_OP_REMAP, QWI_ERR_INVALID_ARGUMENT,
                         QWI_DIAG_PARAM, 0, 0, 0, 0,
                         "remap coordinate maps must be non-NULL");
    }
    if (params->mode != QWI_SAMPLE_NEAREST && params->mode != QWI_SAMPLE_BILINEAR) {
        return qwip_fail(diag, QWI_OP_REMAP, QWI_ERR_UNSUPPORTED,
                         QWI_DIAG_UNSUPPORTED, 0, (uint64_t)params->mode, 2, 0,
                         "remap supports NEAREST and BILINEAR only");
    }
    if (!qwip_sampling_edge_valid(params->edge)) {
        return qwip_fail(diag, QWI_OP_REMAP, QWI_ERR_INVALID_ARGUMENT,
                         QWI_DIAG_PARAM, 0, (uint64_t)params->edge, 2, 0,
                         "sampling edge must be CLAMP or TRANSPARENT");
    }
    count = (uint64_t)dst->width * (uint64_t)dst->height;
    if (count > (uint64_t)SIZE_MAX / sizeof(double)) {
        return qwip_fail(diag, QWI_OP_REMAP, QWI_ERR_OVERFLOW,
                         QWI_DIAG_OVERFLOW, 0, count, 0, 0,
                         "remap map element count overflows size_t");
    }
    if (qwip_cancel_requested(&opts)) {
        return qwip_fail(diag, QWI_OP_REMAP, QWI_ERR_CANCELLED,
                         QWI_DIAG_CANCELLED, 0, 0, 0, 0,
                         "cancellation requested before remap validation");
    }
    for (i = 0; i < count; ++i) {
        if (!isfinite(params->map_x[i]) || !isfinite(params->map_y[i])) {
            return qwip_fail(diag, QWI_OP_REMAP, QWI_ERR_NONFINITE,
                             QWI_DIAG_NONFINITE, i * 2u, 0, 0, 0,
                             "remap map contains a non-finite coordinate");
        }
    }
    qwip_stats_init(&stats);
    st = geom_preflight(src, dst, &opts, diag, QWI_OP_REMAP);
    if (st != QWI_OK) return st;
    if (params->mode == QWI_SAMPLE_BILINEAR) {
        stats.loss_flags |= QWI_LOSS_INTERPOLATION;
        if (dst->type != QWI_TYPE_F32) stats.loss_flags |= QWI_LOSS_QUANTIZATION;
    }
    for (y = 0; y < dst->height; ++y) {
        if (qwip_cancel_requested(&opts)) {
            if (wrote) qwip_zero_view(dst);
            return qwip_fail(diag, QWI_OP_REMAP, QWI_ERR_CANCELLED,
                             QWI_DIAG_CANCELLED, 0, y, 0, 0,
                             "cancellation requested during remap");
        }
        for (x = 0; x < dst->width; ++x) {
            uint64_t idx = (uint64_t)y * dst->width + x;
            st = geom_sample_one(src, dst, x, y, params->map_x[idx],
                                 params->map_y[idx], params->mode,
                                 params->edge, &stats);
            if (st != QWI_OK) {
                if (wrote) qwip_zero_view(dst);
                return qwip_fail(diag, QWI_OP_REMAP, st, QWI_DIAG_NONFINITE,
                                 idx * 2u, 0, 0, 0,
                                 "remap produced a non-finite sample coordinate");
            }
            wrote = 1;
        }
    }
    qwip_succeed(diag, &stats);
    return QWI_OK;
}

QwiStatus qwimg_homography_inverse(const double h[9], double out[9]) {
    double a;
    double b;
    double c;
    double d;
    double e;
    double f;
    double g;
    double hh;
    double i;
    double det;
    double inv;
    int k;
    if (h == NULL || out == NULL) return QWI_ERR_INVALID_ARGUMENT;
    for (k = 0; k < 9; ++k) {
        if (!isfinite(h[k])) return QWI_ERR_NONFINITE;
    }
    a = h[0]; b = h[1]; c = h[2];
    d = h[3]; e = h[4]; f = h[5];
    g = h[6]; hh = h[7]; i = h[8];
    det = a * (e * i - f * hh) - b * (d * i - f * g) +
          c * (d * hh - e * g);
    if (!isfinite(det)) return QWI_ERR_NONFINITE;
    if (det == 0.0) return QWI_ERR_INVALID_ARGUMENT;
    inv = 1.0 / det;
    out[0] = (e * i - f * hh) * inv;
    out[1] = (c * hh - b * i) * inv;
    out[2] = (b * f - c * e) * inv;
    out[3] = (f * g - d * i) * inv;
    out[4] = (a * i - c * g) * inv;
    out[5] = (c * d - a * f) * inv;
    out[6] = (d * hh - e * g) * inv;
    out[7] = (b * g - a * hh) * inv;
    out[8] = (a * e - b * d) * inv;
    for (k = 0; k < 9; ++k) {
        if (!isfinite(out[k])) return QWI_ERR_NONFINITE;
    }
    return QWI_OK;
}

QwiStatus qwimg_scale_size(uint32_t dim, uint32_t num, uint32_t den,
                         uint32_t *out) {
    uint64_t product;
    uint64_t rounded;
    uint64_t scaled;
    if (out == NULL || dim == 0u || num == 0u || den == 0u) {
        return QWI_ERR_INVALID_ARGUMENT;
    }
    if ((uint64_t)dim * (uint64_t)num > UINT64_MAX - (uint64_t)(den / 2u)) {
        return QWI_ERR_OVERFLOW;
    }
    product = (uint64_t)dim * (uint64_t)num + (uint64_t)(den / 2u);
    rounded = product / (uint64_t)den;
    scaled = rounded < 1u ? 1u : rounded;
    if (scaled > (uint64_t)UINT32_MAX) return QWI_ERR_OVERFLOW;
    *out = (uint32_t)scaled;
    return QWI_OK;
}

QwiStatus qwimg_pyramid_plan(uint32_t width, uint32_t height,
                           uint32_t max_levels, QwiSize *sizes,
                           uint32_t *out_count) {
    QwiSize tmp[66];
    uint32_t n = 1u;
    uint32_t w = width;
    uint32_t h = height;
    if (out_count == NULL || width == 0u || height == 0u ||
        width > QWI_MAX_DIMENSION || height > QWI_MAX_DIMENSION ||
        max_levels == 0u || max_levels > 65u) {
        return QWI_ERR_INVALID_ARGUMENT;
    }
    tmp[0].width = width;
    tmp[0].height = height;
    while (n < max_levels && (w > 1u || h > 1u)) {
        uint32_t nw;
        uint32_t nh;
        if (qwimg_scale_size(w, 1u, 2u, &nw) != QWI_OK ||
            qwimg_scale_size(h, 1u, 2u, &nh) != QWI_OK) {
            return QWI_ERR_OVERFLOW;
        }
        w = nw;
        h = nh;
        tmp[n].width = w;
        tmp[n].height = h;
        ++n;
    }
    if (sizes != NULL) {
        uint32_t i;
        for (i = 0; i < n; ++i) sizes[i] = tmp[i];
    }
    *out_count = n;
    return QWI_OK;
}

QwiStatus qwimg_thumbnail_pyramid(const QwiView *src, QwiView *levels,
                                uint32_t level_count,
                                const QwiPyramidParams *params,
                                const QwiOptions *options,
                                QwiDiagnostic *diag) {
    QwipOpts opts;
    QwipStats stats;
    QwiStatus st;
    QwiSize plan[65];
    uint32_t count = 0u;
    uint32_t i;
    uint32_t j;
    const QwiView *prev = src;
    uint64_t total;
    if (!qwip_diag_prepare(diag, QWI_OP_PYRAMID)) return QWI_ERR_INVALID_ARGUMENT;
    st = qwip_resolve_options(options, &opts, diag, QWI_OP_PYRAMID);
    if (st != QWI_OK) return st;
    st = qwip_view_validate(src, "source", diag, QWI_OP_PYRAMID);
    if (st != QWI_OK) return st;
    if (params == NULL || levels == NULL || level_count == 0u ||
        level_count > 64u) {
        return qwip_fail(diag, QWI_OP_PYRAMID, QWI_ERR_INVALID_ARGUMENT,
                         QWI_DIAG_PARAM, 0, (uint64_t)level_count, 64, 0,
                         "pyramid requires params, levels and 1..64 reduced levels");
    }
    st = geom_validate_sampling(src, params->mode, params->edge, diag,
                                QWI_OP_PYRAMID);
    if (st != QWI_OK) return st;
    if (qwimg_pyramid_plan(src->width, src->height, level_count + 1u, plan,
                         &count) != QWI_OK || count != level_count + 1u) {
        return qwip_fail(diag, QWI_OP_PYRAMID, QWI_ERR_INTERNAL,
                         QWI_DIAG_INTERNAL, 0, 0, 0, 0,
                         "pyramid planning failed");
    }
    total = (uint64_t)src->size;
    for (i = 0; i < level_count; ++i) {
        QwiView *lv = &levels[i];
        st = qwip_view_validate(lv, "pyramid level", diag, QWI_OP_PYRAMID);
        if (st != QWI_OK) return st;
        if (!qwip_same_format(src, lv)) {
            return qwip_fail(diag, QWI_OP_PYRAMID, QWI_ERR_UNSUPPORTED,
                             QWI_DIAG_UNSUPPORTED, 0, (uint64_t)lv->type,
                             (uint64_t)src->type, 0,
                             "all pyramid levels must match src type, channels and alpha mode");
        }
        if (lv->width != plan[i + 1u].width ||
            lv->height != plan[i + 1u].height) {
            return qwip_fail(diag, QWI_OP_PYRAMID, QWI_ERR_INVALID_ARGUMENT,
                             QWI_DIAG_PARAM, 0, (uint64_t)lv->width,
                             (uint64_t)plan[i + 1u].width, 0,
                             "pyramid level dimensions do not match the canonical plan");
        }
        if (qwip_overlap(src, lv)) {
            return qwip_fail(diag, QWI_OP_PYRAMID, QWI_ERR_ALIAS,
                             QWI_DIAG_ALIAS, 0, 0, 0, 0,
                             "pyramid level overlaps the source");
        }
        for (j = 0; j < i; ++j) {
            if (qwip_overlap(lv, &levels[j])) {
                return qwip_fail(diag, QWI_OP_PYRAMID, QWI_ERR_ALIAS,
                                 QWI_DIAG_ALIAS, 0, 0, 0, 0,
                                 "pyramid levels overlap each other");
            }
        }
        if ((uint64_t)lv->width * lv->height > (uint64_t)opts.max_pixels) {
            return qwip_fail(diag, QWI_OP_PYRAMID, QWI_ERR_RESOURCE_LIMIT,
                             QWI_DIAG_BUDGET, 0,
                             (uint64_t)lv->width * lv->height,
                             (uint64_t)opts.max_pixels, 0,
                             "pyramid level pixels exceed max_pixels");
        }
        if ((uint64_t)lv->size > UINT64_MAX - total) {
            return qwip_fail(diag, QWI_OP_PYRAMID, QWI_ERR_RESOURCE_LIMIT,
                             QWI_DIAG_BUDGET, 0, UINT64_MAX,
                             (uint64_t)opts.max_bytes, 0,
                             "pyramid byte budget overflows");
        }
        total += (uint64_t)lv->size;
    }
    if ((uint64_t)src->width * src->height > (uint64_t)opts.max_pixels) {
        return qwip_fail(diag, QWI_OP_PYRAMID, QWI_ERR_RESOURCE_LIMIT,
                         QWI_DIAG_BUDGET, 0,
                         (uint64_t)src->width * src->height,
                         (uint64_t)opts.max_pixels, 0,
                         "pyramid source pixels exceed max_pixels");
    }
    if (total > (uint64_t)opts.max_bytes) {
        return qwip_fail(diag, QWI_OP_PYRAMID, QWI_ERR_RESOURCE_LIMIT,
                         QWI_DIAG_BUDGET, 0, total,
                         (uint64_t)opts.max_bytes, 0,
                         "pyramid source+levels bytes exceed max_bytes");
    }
    qwip_stats_init(&stats);
    st = qwip_check_finite_input(src, &opts, diag, QWI_OP_PYRAMID, "source");
    if (st != QWI_OK) return st;
    st = qwip_preflight_cancel(&opts, diag, QWI_OP_PYRAMID);
    if (st != QWI_OK) return st;
    prev = src;
    for (i = 0; i < level_count; ++i) {
        QwgMatrix m = qwg_matrix_scale((double)prev->width / (double)levels[i].width,
                                       (double)prev->height / (double)levels[i].height);
        st = geom_apply_matrix(prev, &levels[i], &m, params->mode,
                               params->edge, &opts, &stats, diag,
                               QWI_OP_PYRAMID);
        if (st != QWI_OK) {
            for (j = 0; j < level_count; ++j) qwip_zero_view(&levels[j]);
            return st;
        }
        prev = &levels[i];
    }
    qwip_succeed(diag, &stats);
    return QWI_OK;
}
