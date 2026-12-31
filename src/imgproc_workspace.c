/* quirewise-imgproc workspace query: exact scratch bytes for every operation,
 * without allocating or touching image data. */

#include "imgproc_internal.h"

#include <string.h>

static QwiStatus ws_views(const QwiView *src, const QwiView *dst,
                          QwiDiagnostic *diag) {
    QwiStatus st = qwip_view_validate(src, "source", diag, QWI_OP_NONE);
    if (st != QWI_OK) return st;
    if (dst != NULL) {
        st = qwip_view_validate(dst, "destination", diag, QWI_OP_NONE);
        if (st != QWI_OK) return st;
    }
    return QWI_OK;
}

QwiStatus qwimg_workspace_required(QwiOperation operation, const QwiView *src,
                                 const QwiView *dst, const void *params,
                                 size_t *out_bytes) {
    QwiDiagnostic local;
    QwiDiagnostic *diag = &local;
    QwiStatus st;
    uint64_t bytes = 0u;
    if (out_bytes == NULL) return QWI_ERR_INVALID_ARGUMENT;
    qwimg_diagnostic_init(diag);
    if (!qwip_diag_prepare(diag, operation)) return QWI_ERR_INVALID_ARGUMENT;
    st = ws_views(src, dst, diag);
    if (st != QWI_OK) return st;
    switch (operation) {
    case QWI_OP_CROP:
    case QWI_OP_FLIP:
    case QWI_OP_ROTATE90:
        if (params == NULL) return QWI_ERR_INVALID_ARGUMENT;
        bytes = 0u;
        break;
    case QWI_OP_ROTATE:
    case QWI_OP_SCALE:
    case QWI_OP_AFFINE:
    case QWI_OP_PERSPECTIVE:
    case QWI_OP_REMAP:
    case QWI_OP_PYRAMID:
        if (params == NULL || dst == NULL) return QWI_ERR_INVALID_ARGUMENT;
        bytes = 0u;
        break;
    case QWI_OP_CONVOLVE:
    case QWI_OP_BOX:
    case QWI_OP_GAUSSIAN:
    case QWI_OP_BILATERAL:
    case QWI_OP_SHARPEN:
    case QWI_OP_LAPLACIAN:
        if (params == NULL) return QWI_ERR_INVALID_ARGUMENT;
        bytes = 0u;
        break;
    case QWI_OP_MEDIAN: {
        const QwiMedianParams *p = (const QwiMedianParams *)params;
        uint64_t area;
        if (p == NULL || p->radius > 63u) return QWI_ERR_INVALID_ARGUMENT;
        if (p->radius == 0u) {
            bytes = 0u;
        } else {
            area = (uint64_t)(2u * p->radius + 1u) *
                   (uint64_t)(2u * p->radius + 1u);
            if (area > (uint64_t)SIZE_MAX / sizeof(double)) {
                return QWI_ERR_OVERFLOW;
            }
            bytes = area * sizeof(double);
        }
        break;
    }
    case QWI_OP_BRIGHTNESS:
    case QWI_OP_CONTRAST:
    case QWI_OP_GAMMA:
    case QWI_OP_HISTOGRAM:
    case QWI_OP_ILLUMINATION:
        bytes = 0u;
        break;
    case QWI_OP_EQUALIZE: {
        size_t range;
        uint64_t color_channels;
        if (src->type == QWI_TYPE_F32) return QWI_ERR_UNSUPPORTED;
        range = src->type == QWI_TYPE_U8 ? 256u : 65536u;
        color_channels = (uint64_t)qwip_color_channels(src);
        bytes = (uint64_t)range *
                (sizeof(uint64_t) + color_channels * sizeof(double));
        break;
    }
    case QWI_OP_CLAHE: {
        const QwiClaheParams *p = (const QwiClaheParams *)params;
        uint64_t color_channels;
        uint64_t tiles;
        if (p == NULL || p->tile_columns == 0u || p->tile_columns > 16u ||
            p->tile_rows == 0u || p->tile_rows > 16u ||
            p->tile_columns > src->width || p->tile_rows > src->height) {
            return QWI_ERR_INVALID_ARGUMENT;
        }
        if (src->type == QWI_TYPE_F32) return QWI_ERR_UNSUPPORTED;
        tiles = (uint64_t)p->tile_columns * p->tile_rows;
        color_channels = (uint64_t)qwip_color_channels(src);
        if (tiles > UINT64_MAX / color_channels ||
            tiles * color_channels > UINT64_MAX / 256u) {
            return QWI_ERR_OVERFLOW;
        }
        bytes = tiles * color_channels * 256u * sizeof(double) +
                256u * sizeof(uint64_t);
        break;
    }
    case QWI_OP_THRESHOLD: {
        const QwiThresholdParams *p = (const QwiThresholdParams *)params;
        if (p == NULL) return QWI_ERR_INVALID_ARGUMENT;
        if (p->mode == QWI_THRESHOLD_ADAPTIVE_MEAN) {
            uint64_t w = (uint64_t)src->width + 1u;
            uint64_t h = (uint64_t)src->height + 1u;
            if (w > UINT64_MAX / h || w * h > UINT64_MAX / sizeof(double)) {
                return QWI_ERR_OVERFLOW;
            }
            bytes = w * h * sizeof(double);
        } else if (p->mode == QWI_THRESHOLD_OTSU) {
            bytes = (src->type == QWI_TYPE_U16 ? 65536u : 256u) *
                    sizeof(uint64_t);
        } else if (p->mode != QWI_THRESHOLD_FIXED) {
            return QWI_ERR_INVALID_ARGUMENT;
        }
        break;
    }
    case QWI_OP_MORPHOLOGY: {
        const QwiMorphParams *p = (const QwiMorphParams *)params;
        if (p == NULL || dst == NULL) return QWI_ERR_INVALID_ARGUMENT;
        if (p->op != QWI_MORPH_ERODE && p->op != QWI_MORPH_DILATE &&
            p->op != QWI_MORPH_GRADIENT) {
            bytes = (uint64_t)dst->width * dst->height * dst->channels *
                    (uint64_t)qwimg_type_size(dst->type);
        }
        break;
    }
    case QWI_OP_COMPOSITE_OVER:
        bytes = 0u;
        break;
    case QWI_OP_COMPOSITE_MASKED:
    case QWI_OP_COMPOSITE_FEATHER:
        if (params == NULL) return QWI_ERR_INVALID_ARGUMENT;
        bytes = src->type == QWI_TYPE_U8
                    ? (uint64_t)src->width * src->height * 4u
                    : 0u;
        break;
    case QWI_OP_REGION_REPLACE: {
        const QwiRegionReplaceParams *p = (const QwiRegionReplaceParams *)params;
        if (p == NULL || dst == NULL) return QWI_ERR_INVALID_ARGUMENT;
        if (dst->type == QWI_TYPE_U8) {
            bytes = (uint64_t)p->dst_rect.width * p->dst_rect.height *
                    dst->channels;
        }
        break;
    }
    case QWI_OP_SCAN_FLATTEN_ILLUMINATION: {
        QwiFlattenIlluminationParams p;
        if (!qwip_scan_flatten_params(
                (const QwiFlattenIlluminationParams *)params, &p)) {
            return QWI_ERR_INVALID_ARGUMENT;
        }
        bytes = qwip_scan_flatten_workspace(src->width, src->height, &p);
        if (bytes == SIZE_MAX) return QWI_ERR_OVERFLOW;
        break;
    }
    case QWI_OP_SCAN_ROTATE:
    case QWI_OP_SCAN_PERSPECTIVE:
        if (params == NULL || dst == NULL) return QWI_ERR_INVALID_ARGUMENT;
        bytes = 0u;
        break;
    case QWI_OP_SCAN_REMAP_COLUMNS: {
        const QwiScanColumnRemapParams *p =
            (const QwiScanColumnRemapParams *)params;
        if (p == NULL || p->column_dy == NULL || dst == NULL)
            return QWI_ERR_INVALID_ARGUMENT;
        bytes = 0u;
        break;
    }
    default:
        return QWI_ERR_INVALID_ARGUMENT;
    }
    if (bytes > (uint64_t)SIZE_MAX) return QWI_ERR_OVERFLOW;
    *out_bytes = (size_t)bytes;
    return QWI_OK;
}
