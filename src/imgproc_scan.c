/* quirewise-imgproc append-only scan helpers: legacy illumination flatten,
 * fill-aware rotation/perspective sampling and streaming column remap.
 * These are U8 single-channel scan operations; existing APIs/defaults are
 * unchanged.  PIXEL_INDEX paths preserve the old Image scan helpers. */

#include "imgproc_internal.h"

#include <stdlib.h>
#include <string.h>

static int scan_u8_gray(const QwiView *view) {
    return view != NULL && view->type == QWI_TYPE_U8 &&
           view->channels == 1u && view->alpha == QWI_ALPHA_NONE;
}

static uint8_t scan_u8_at(const QwiView *view, uint32_t x, uint32_t y) {
    return ((const unsigned char *)view->data)[(size_t)y * view->stride + x];
}

static int scan_coords_valid(QwiScanCoordinateMode mode) {
    return mode == QWI_SCAN_COORDS_CONTINUOUS ||
           mode == QWI_SCAN_COORDS_PIXEL_INDEX;
}

static int scan_mode_valid(QwiSampleMode mode) {
    return mode == QWI_SAMPLE_NEAREST || mode == QWI_SAMPLE_BILINEAR;
}

static QwiStatus scan_require_u8_gray(const QwiView *src, QwiView *dst,
                                      QwiDiagnostic *diag, QwiOperation op) {
    if (!scan_u8_gray(src)) {
        return qwip_fail(diag, op, QWI_ERR_UNSUPPORTED, QWI_DIAG_UNSUPPORTED,
                         0, (uint64_t)src->type, 0, 0,
                         "scan helper requires a U8 single-channel alpha-NONE source");
    }
    if (!scan_u8_gray(dst)) {
        return qwip_fail(diag, op, QWI_ERR_UNSUPPORTED, QWI_DIAG_UNSUPPORTED,
                         0, (uint64_t)dst->type, 0, 0,
                         "scan helper requires a U8 single-channel alpha-NONE destination");
    }
    return QWI_OK;
}

/* ---------------------------------------------------------------- flatten -- */

static void scan_flatten_defaults(QwiFlattenIlluminationParams *p) {
    memset(p, 0, sizeof(*p));
    p->struct_size = sizeof(*p);
    p->tile_size = 64u;
    p->tile_percentile = 90u;
    p->target_floor = 128u;
    p->background_floor = 80u;
    p->smooth_radius = 1u;
}

int qwip_scan_flatten_params(const QwiFlattenIlluminationParams *in,
                             QwiFlattenIlluminationParams *out) {
    QwiFlattenIlluminationParams p;
    scan_flatten_defaults(&p);
    if (in != NULL) {
        if (in->struct_size != 0u && in->struct_size != sizeof(*in)) return 0;
        if (in->tile_size < 8u || in->tile_size > 512u) return 0;
        if (in->tile_percentile < 1u || in->tile_percentile > 100u) return 0;
        if (in->target_floor > 255u) return 0;
        if (in->background_floor < 1u || in->background_floor > 255u) return 0;
        if (in->smooth_radius > 4u) return 0;
        p.tile_size = in->tile_size;
        p.tile_percentile = in->tile_percentile;
        p.target_floor = in->target_floor;
        p.background_floor = in->background_floor;
        p.smooth_radius = in->smooth_radius;
    }
    *out = p;
    return 1;
}

size_t qwip_scan_flatten_workspace(uint32_t width, uint32_t height,
                                   const QwiFlattenIlluminationParams *p) {
    uint64_t gw, gh, cells;
    if (width == 0u || height == 0u || p == NULL || p->tile_size == 0u) return 0u;
    gw = ((uint64_t)width - 1u) / p->tile_size + 1u;
    gh = ((uint64_t)height - 1u) / p->tile_size + 1u;
    if (gw == 0u || gh == 0u || gw > UINT64_MAX / gh) return SIZE_MAX;
    cells = gw * gh;
    if (cells > (uint64_t)SIZE_MAX / 3u) return SIZE_MAX;
    return (size_t)(cells * 3u);
}

static int scan_cmp_u8(const void *a, const void *b) {
    unsigned x = *(const uint8_t *)a;
    unsigned y = *(const uint8_t *)b;
    return (x > y) - (x < y);
}

/* Exact unsigned floor(num/den) for small num and den <= 512 using
 * inv = floor(2^32 / den).  The approximation is never above the true
 * quotient and is at most one below it for the bounded numerators here, so one
 * correction step restores the exact integer result without a hardware idiv. */
static unsigned scan_div_floor_u32(unsigned num, unsigned den, uint64_t inv) {
    unsigned q = (unsigned)(((uint64_t)num * inv) >> 32);
    if ((uint64_t)(q + 1u) * (uint64_t)den <= (uint64_t)num) ++q;
    return q;
}

void qwimg_flatten_illumination_params_init(QwiFlattenIlluminationParams *params) {
    if (params != NULL) scan_flatten_defaults(params);
}

QwiStatus qwimg_flatten_illumination(const QwiView *src, QwiView *dst,
                                   const QwiFlattenIlluminationParams *params,
                                   const QwiOptions *options,
                                   QwiDiagnostic *diag) {
    QwipOpts opts;
    QwipStats stats;
    QwipScratch scratch;
    QwiFlattenIlluminationParams p;
    QwiStatus st;
    uint32_t gw, gh, gx, gy;
    uint64_t cells;
    size_t required;
    uint8_t *background;
    uint8_t *sorted;
    uint8_t *smoothed;
    unsigned target;
    uint32_t y;
    uint64_t inv_t;
    uint64_t div_inv[256];
    unsigned i;
    unsigned half_t;
    int wrote = 0;
    if (!qwip_diag_prepare(diag, QWI_OP_SCAN_FLATTEN_ILLUMINATION))
        return QWI_ERR_INVALID_ARGUMENT;
    st = qwip_resolve_options(options, &opts, diag,
                              QWI_OP_SCAN_FLATTEN_ILLUMINATION);
    if (st != QWI_OK) return st;
    st = qwip_check_pair(src, dst, QWI_OP_SCAN_FLATTEN_ILLUMINATION, diag);
    if (st != QWI_OK) return st;
    st = scan_require_u8_gray(src, dst, diag, QWI_OP_SCAN_FLATTEN_ILLUMINATION);
    if (st != QWI_OK) return st;
    if (src->width != dst->width || src->height != dst->height) {
        return qwip_fail(diag, QWI_OP_SCAN_FLATTEN_ILLUMINATION,
                         QWI_ERR_INVALID_ARGUMENT, QWI_DIAG_PARAM, 0,
                         (uint64_t)dst->width, (uint64_t)src->width, 0,
                         "flatten illumination requires equal source/destination dimensions");
    }
    if (!qwip_scan_flatten_params(params, &p)) {
        return qwip_fail(diag, QWI_OP_SCAN_FLATTEN_ILLUMINATION,
                         QWI_ERR_INVALID_ARGUMENT, QWI_DIAG_PARAM, 0, 0, 0, 0,
                         "flatten illumination parameters are invalid");
    }
    gw = (src->width - 1u) / p.tile_size + 1u;
    gh = (src->height - 1u) / p.tile_size + 1u;
    cells = (uint64_t)gw * (uint64_t)gh;
    required = qwip_scan_flatten_workspace(src->width, src->height, &p);
    if (required == SIZE_MAX) {
        return qwip_fail(diag, QWI_OP_SCAN_FLATTEN_ILLUMINATION,
                         QWI_ERR_OVERFLOW, QWI_DIAG_OVERFLOW, 0, cells, 0, 0,
                         "flatten illumination tile grid overflows size_t");
    }
    st = qwip_budget(&opts, src, dst, required, diag,
                     QWI_OP_SCAN_FLATTEN_ILLUMINATION);
    if (st != QWI_OK) return st;
    st = qwip_preflight_cancel(&opts, diag, QWI_OP_SCAN_FLATTEN_ILLUMINATION);
    if (st != QWI_OK) return st;
    st = qwip_scratch_acquire(&opts, required, &scratch, diag,
                              QWI_OP_SCAN_FLATTEN_ILLUMINATION);
    if (st != QWI_OK) return st;
    background = scratch.data;
    sorted = background + (size_t)cells;
    smoothed = sorted + (size_t)cells;

    for (gy = 0; gy < gh; ++gy) {
        uint32_t y0 = gy * p.tile_size;
        uint32_t y1 = y0 + p.tile_size;
        if (y1 > src->height) y1 = src->height;
        for (gx = 0; gx < gw; ++gx) {
            uint32_t x0 = gx * p.tile_size;
            uint32_t x1 = x0 + p.tile_size;
            uint64_t hist[256];
            uint64_t samples = 0;
            uint64_t rank;
            unsigned value;
            uint32_t x;
            unsigned r;
            memset(hist, 0, sizeof(hist));
            if (x1 > src->width) x1 = src->width;
            for (y = y0; y < y1; ++y) {
                const unsigned char *row = (const unsigned char *)src->data +
                                           (size_t)y * src->stride;
                for (x = x0; x < x1; ++x) {
                    ++hist[row[x]];
                    ++samples;
                }
            }
            rank = (samples * (uint64_t)p.tile_percentile + 99u) / 100u;
            if (rank == 0u) rank = 1u;
            for (r = 0; r < 255u; ++r) {
                if (rank <= hist[r]) break;
                rank -= hist[r];
            }
            value = r;
            background[(size_t)gy * gw + gx] = (uint8_t)value;
        }
    }
    memcpy(sorted, background, (size_t)cells);
    qsort(sorted, (size_t)cells, sizeof(*sorted), scan_cmp_u8);
    target = sorted[cells / 2u];
    if (target < p.target_floor) target = p.target_floor;

    {
        uint32_t r = p.smooth_radius;
        unsigned sum;
        unsigned n;
        int dy, dx;
        int yy, xx;
        for (gy = 0; gy < gh; ++gy) {
            for (gx = 0; gx < gw; ++gx) {
                sum = 0u;
                n = 0u;
                for (dy = -(int)r; dy <= (int)r; ++dy) {
                    yy = (int)gy + dy;
                    if (yy < 0 || (uint32_t)yy >= gh) continue;
                    for (dx = -(int)r; dx <= (int)r; ++dx) {
                        xx = (int)gx + dx;
                        if (xx < 0 || (uint32_t)xx >= gw) continue;
                        sum += background[(size_t)yy * gw + (uint32_t)xx];
                        ++n;
                    }
                }
                smoothed[(size_t)gy * gw + gx] =
                    (uint8_t)(n ? (sum + n / 2u) / n
                                : background[(size_t)gy * gw + gx]);
            }
        }
    }

    inv_t = UINT64_C(0x100000000) / (uint64_t)p.tile_size;
    half_t = p.tile_size / 2u;
    div_inv[0] = 0u;
    for (i = 1u; i < 256u; ++i) {
        div_inv[i] = UINT64_C(0x100000000) / (uint64_t)i;
    }
    for (y = 0; y < src->height; ++y) {
        uint32_t cell_y = y / p.tile_size;
        uint32_t next_y = cell_y + 1u < gh ? cell_y + 1u : cell_y;
        unsigned frac_y = y % p.tile_size;
        const unsigned char *srow;
        unsigned char *drow;
        if (cell_y + 1u >= gh) frac_y = 0u;
        if (qwip_cancel_requested(&opts)) {
            if (wrote) qwip_zero_view(dst);
            qwip_scratch_release(&opts, &scratch);
            return qwip_fail(diag, QWI_OP_SCAN_FLATTEN_ILLUMINATION,
                             QWI_ERR_CANCELLED, QWI_DIAG_CANCELLED, 0, y, 0, 0,
                             "cancellation requested during flatten illumination");
        }
        srow = (const unsigned char *)src->data + (size_t)y * src->stride;
        drow = (unsigned char *)dst->data + (size_t)y * dst->stride;
        for (gx = 0; gx < gw; ++gx) {
            uint32_t x0 = gx * p.tile_size;
            uint32_t x1 = x0 + p.tile_size;
            int last_col = gx + 1u >= gw;
            uint32_t next_x = last_col ? gx : gx + 1u;
            unsigned b00 = smoothed[(size_t)cell_y * gw + gx];
            unsigned b10 = smoothed[(size_t)cell_y * gw + next_x];
            unsigned b01 = smoothed[(size_t)next_y * gw + gx];
            unsigned b11 = smoothed[(size_t)next_y * gw + next_x];
            uint32_t x;
            if (x1 > src->width) x1 = src->width;
            for (x = x0; x < x1; ++x) {
                unsigned frac_x = last_col ? 0u : (unsigned)(x - x0);
                unsigned top = scan_div_floor_u32(
                    b00 * (p.tile_size - frac_x) + b10 * frac_x + half_t,
                    p.tile_size, inv_t);
                unsigned bottom = scan_div_floor_u32(
                    b01 * (p.tile_size - frac_x) + b11 * frac_x + half_t,
                    p.tile_size, inv_t);
                unsigned local_background = scan_div_floor_u32(
                    top * (p.tile_size - frac_y) + bottom * frac_y + half_t,
                    p.tile_size, inv_t);
                unsigned value;
                if (local_background < p.background_floor)
                    local_background = p.background_floor;
                value = scan_div_floor_u32(
                    (unsigned)srow[x] * target + local_background / 2u,
                    local_background, div_inv[local_background]);
                drow[x] = (uint8_t)(value > 255u ? 255u : value);
            }
        }
        wrote = 1;
    }
    qwip_scratch_release(&opts, &scratch);
    qwip_stats_init(&stats);
    qwip_succeed(diag, &stats);
    return QWI_OK;
}

/* ------------------------------------------------------------ sampling ---- */

/* Old index-coordinate bilinear (matches old scan_advanced_geometry.c). */
static uint8_t scan_sample_bilinear_index(const QwiView *src, double sx,
                                          double sy, uint8_t fill) {
    int x0, y0, ix, iy;
    double fx, fy, value = 0.0;
    if (sx < 0.0 || sy < 0.0 || sx > (double)src->width - 1.0 ||
        sy > (double)src->height - 1.0) return fill;
    x0 = (int)floor(sx);
    y0 = (int)floor(sy);
    fx = sx - (double)x0;
    fy = sy - (double)y0;
    for (iy = 0; iy <= 1; ++iy) {
        int yy = y0 + iy;
        double wy = iy ? fy : 1.0 - fy;
        if (yy < 0) yy = 0;
        if ((uint32_t)yy >= src->height) yy = (int)src->height - 1;
        for (ix = 0; ix <= 1; ++ix) {
            int xx = x0 + ix;
            double wx = ix ? fx : 1.0 - fx;
            if (xx < 0) xx = 0;
            if ((uint32_t)xx >= src->width) xx = (int)src->width - 1;
            value += (double)scan_u8_at(src, (uint32_t)xx, (uint32_t)yy) * wx * wy;
        }
    }
    return (uint8_t)(value + 0.5);
}

/* Continuous-centre sampling with fill outside [0,W)x[0,H). */
static uint8_t scan_sample_bilinear_continuous(const QwiView *src, double sx,
                                               double sy, uint8_t fill) {
    double fx, fy, value = 0.0;
    int64_t x0, y0;
    uint32_t xa, xb, ya, yb;
    double tx, ty;
    if (!(sx >= 0.0 && sx < (double)src->width && sy >= 0.0 &&
          sy < (double)src->height)) return fill;
    fx = sx - 0.5;
    fy = sy - 0.5;
    if (fx < 0.0) fx = 0.0;
    if (fx > (double)(src->width - 1u)) fx = (double)(src->width - 1u);
    if (fy < 0.0) fy = 0.0;
    if (fy > (double)(src->height - 1u)) fy = (double)(src->height - 1u);
    x0 = (int64_t)floor(fx);
    y0 = (int64_t)floor(fy);
    tx = fx - (double)x0;
    ty = fy - (double)y0;
    xa = x0 < 0 ? 0u : (x0 >= (int64_t)src->width ? src->width - 1u : (uint32_t)x0);
    xb = x0 + 1 < 0 ? 0u
                    : (x0 + 1 >= (int64_t)src->width ? src->width - 1u
                                                     : (uint32_t)(x0 + 1));
    ya = y0 < 0 ? 0u : (y0 >= (int64_t)src->height ? src->height - 1u : (uint32_t)y0);
    yb = y0 + 1 < 0 ? 0u
                    : (y0 + 1 >= (int64_t)src->height ? src->height - 1u
                                                       : (uint32_t)(y0 + 1));
    value = (double)scan_u8_at(src, xa, ya) * (1.0 - tx) * (1.0 - ty) +
            (double)scan_u8_at(src, xb, ya) * tx * (1.0 - ty) +
            (double)scan_u8_at(src, xa, yb) * (1.0 - tx) * ty +
            (double)scan_u8_at(src, xb, yb) * tx * ty;
    return (uint8_t)(value + 0.5);
}

static int scan_nearest_index(const QwiView *src, double sx, double sy,
                              QwiScanCoordinateMode coords, uint8_t fill,
                              uint8_t *out) {
    if (coords == QWI_SCAN_COORDS_PIXEL_INDEX) {
        int64_t ix, iy;
        if (!(sx >= -0.5 && sx < (double)src->width - 0.5 &&
              sy >= -0.5 && sy < (double)src->height - 0.5)) {
            *out = fill;
            return 1;
        }
        ix = (int64_t)floor(sx + 0.5);
        iy = (int64_t)floor(sy + 0.5);
        if (ix < 0) ix = 0;
        if (iy < 0) iy = 0;
        if (ix >= (int64_t)src->width) ix = (int64_t)src->width - 1;
        if (iy >= (int64_t)src->height) iy = (int64_t)src->height - 1;
        *out = scan_u8_at(src, (uint32_t)ix, (uint32_t)iy);
        return 1;
    }
    if (!(sx >= 0.0 && sx < (double)src->width && sy >= 0.0 &&
          sy < (double)src->height)) {
        *out = fill;
        return 1;
    }
    *out = scan_u8_at(src, (uint32_t)floor(sx), (uint32_t)floor(sy));
    return 1;
}

static uint8_t scan_sample_u8(const QwiView *src, double sx, double sy,
                              QwiSampleMode mode, QwiScanCoordinateMode coords,
                              uint8_t fill) {
    uint8_t value = fill;
    if (!isfinite(sx) || !isfinite(sy)) return fill;
    if (mode == QWI_SAMPLE_NEAREST) {
        (void)scan_nearest_index(src, sx, sy, coords, fill, &value);
        return value;
    }
    if (coords == QWI_SCAN_COORDS_PIXEL_INDEX)
        return scan_sample_bilinear_index(src, sx, sy, fill);
    return scan_sample_bilinear_continuous(src, sx, sy, fill);
}

/* --------------------------------------------------------------- rotate --- */

void qwimg_scan_rotate_params_init(QwiScanRotateParams *params) {
    if (params == NULL) return;
    memset(params, 0, sizeof(*params));
    params->struct_size = sizeof(*params);
    params->angle_degrees = 0.0;
    params->mode = QWI_SAMPLE_BILINEAR;
    params->coordinates = QWI_SCAN_COORDS_CONTINUOUS;
    params->fill_value = 255u;
}

QwiStatus qwimg_scan_rotate_bounds(uint32_t source_width, uint32_t source_height,
                                 double angle_degrees, uint32_t *out_width,
                                 uint32_t *out_height) {
    double radians, sine, cosine, cw, ch;
    uint32_t w, h;
    if (source_width == 0u || source_height == 0u ||
        source_width > QWI_MAX_DIMENSION || source_height > QWI_MAX_DIMENSION)
        return QWI_ERR_INVALID_ARGUMENT;
    if (out_width == NULL || out_height == NULL) return QWI_ERR_INVALID_ARGUMENT;
    if (!isfinite(angle_degrees)) return QWI_ERR_NONFINITE;
    radians = angle_degrees * (3.14159265358979323846 / 180.0);
    sine = sin(radians);
    cosine = cos(radians);
    cw = ceil((double)source_width * fabs(cosine) +
              (double)source_height * fabs(sine));
    ch = ceil((double)source_height * fabs(cosine) +
              (double)source_width * fabs(sine));
    if (!isfinite(cw) || !isfinite(ch) || cw > (double)UINT32_MAX ||
        ch > (double)UINT32_MAX) return QWI_ERR_OVERFLOW;
    w = (uint32_t)cw;
    h = (uint32_t)ch;
    if (w < source_width) w = source_width;
    if (h < source_height) h = source_height;
    *out_width = w;
    *out_height = h;
    return QWI_OK;
}

QwiStatus qwimg_scan_rotate_u8(const QwiView *src, QwiView *dst,
                             const QwiScanRotateParams *params,
                             const QwiOptions *options, QwiDiagnostic *diag) {
    QwipOpts opts;
    QwipStats stats;
    QwiStatus st;
    QwiScanRotateParams p;
    double angle, radians, sine, cosine;
    double scx, scy, dcx, dcy;
    uint32_t y, x;
    int wrote = 0;
    if (!qwip_diag_prepare(diag, QWI_OP_SCAN_ROTATE)) return QWI_ERR_INVALID_ARGUMENT;
    st = qwip_resolve_options(options, &opts, diag, QWI_OP_SCAN_ROTATE);
    if (st != QWI_OK) return st;
    st = qwip_check_pair(src, dst, QWI_OP_SCAN_ROTATE, diag);
    if (st != QWI_OK) return st;
    st = scan_require_u8_gray(src, dst, diag, QWI_OP_SCAN_ROTATE);
    if (st != QWI_OK) return st;
    if (params == NULL) {
        return qwip_fail(diag, QWI_OP_SCAN_ROTATE, QWI_ERR_INVALID_ARGUMENT,
                         QWI_DIAG_PARAM, 0, 0, 0, 0, "scan rotate params are NULL");
    }
    p = *params;
    if (p.struct_size != 0u && p.struct_size != sizeof(p)) {
        return qwip_fail(diag, QWI_OP_SCAN_ROTATE, QWI_ERR_INVALID_ARGUMENT,
                         QWI_DIAG_PARAM, 0, 0, sizeof(p), 0,
                         "scan rotate params.struct_size is invalid");
    }
    if (!isfinite(p.angle_degrees)) {
        return qwip_fail(diag, QWI_OP_SCAN_ROTATE, QWI_ERR_NONFINITE,
                         QWI_DIAG_NONFINITE, 0, 0, 0, 0,
                         "scan rotate angle must be finite");
    }
    if (!scan_mode_valid(p.mode) || !scan_coords_valid(p.coordinates)) {
        return qwip_fail(diag, QWI_OP_SCAN_ROTATE, QWI_ERR_INVALID_ARGUMENT,
                         QWI_DIAG_PARAM, 0, (uint64_t)p.mode, 0, 0,
                         "scan rotate mode/coordinates are invalid");
    }
    st = qwip_budget(&opts, src, dst, 0u, diag, QWI_OP_SCAN_ROTATE);
    if (st != QWI_OK) return st;
    st = qwip_preflight_cancel(&opts, diag, QWI_OP_SCAN_ROTATE);
    if (st != QWI_OK) return st;
    angle = p.angle_degrees;
    radians = angle * (3.14159265358979323846 / 180.0);
    sine = sin(radians);
    cosine = cos(radians);
    if (p.coordinates == QWI_SCAN_COORDS_PIXEL_INDEX) {
        scx = ((double)src->width - 1.0) * 0.5;
        scy = ((double)src->height - 1.0) * 0.5;
        dcx = ((double)dst->width - 1.0) * 0.5;
        dcy = ((double)dst->height - 1.0) * 0.5;
    } else {
        scx = (double)src->width * 0.5;
        scy = (double)src->height * 0.5;
        dcx = (double)dst->width * 0.5;
        dcy = (double)dst->height * 0.5;
    }
    for (y = 0; y < dst->height; ++y) {
        unsigned char *drow;
        if (qwip_cancel_requested(&opts)) {
            if (wrote) qwip_zero_view(dst);
            return qwip_fail(diag, QWI_OP_SCAN_ROTATE, QWI_ERR_CANCELLED,
                             QWI_DIAG_CANCELLED, 0, y, 0, 0,
                             "cancellation requested during scan rotate");
        }
        drow = (unsigned char *)dst->data + (size_t)y * dst->stride;
        for (x = 0; x < dst->width; ++x) {
            double dx = (p.coordinates == QWI_SCAN_COORDS_PIXEL_INDEX)
                            ? (double)x - dcx
                            : ((double)x + 0.5) - dcx;
            double dy = (p.coordinates == QWI_SCAN_COORDS_PIXEL_INDEX)
                            ? (double)y - dcy
                            : ((double)y + 0.5) - dcy;
            double sx = cosine * dx + sine * dy + scx;
            double sy = -sine * dx + cosine * dy + scy;
            drow[x] = scan_sample_u8(src, sx, sy, p.mode, p.coordinates,
                                     p.fill_value);
        }
        wrote = 1;
    }
    qwip_stats_init(&stats);
    if (p.mode == QWI_SAMPLE_BILINEAR) stats.loss_flags |= QWI_LOSS_INTERPOLATION |
                                                           QWI_LOSS_QUANTIZATION;
    qwip_succeed(diag, &stats);
    return QWI_OK;
}

/* ---------------------------------------------------------- perspective --- */

void qwimg_scan_perspective_params_init(QwiScanPerspectiveParams *params) {
    if (params == NULL) return;
    memset(params, 0, sizeof(*params));
    params->struct_size = sizeof(*params);
    params->H[0] = 1.0; params->H[4] = 1.0; params->H[8] = 1.0;
    params->mode = QWI_SAMPLE_BILINEAR;
    params->coordinates = QWI_SCAN_COORDS_CONTINUOUS;
    params->fill_value = 255u;
}

QwiStatus qwimg_scan_perspective_u8(const QwiView *src, QwiView *dst,
                                  const QwiScanPerspectiveParams *params,
                                  const QwiOptions *options,
                                  QwiDiagnostic *diag) {
    QwipOpts opts;
    QwipStats stats;
    QwiStatus st;
    QwiScanPerspectiveParams p;
    double det;
    uint32_t y, x;
    int wrote = 0;
    int i;
    if (!qwip_diag_prepare(diag, QWI_OP_SCAN_PERSPECTIVE))
        return QWI_ERR_INVALID_ARGUMENT;
    st = qwip_resolve_options(options, &opts, diag, QWI_OP_SCAN_PERSPECTIVE);
    if (st != QWI_OK) return st;
    st = qwip_check_pair(src, dst, QWI_OP_SCAN_PERSPECTIVE, diag);
    if (st != QWI_OK) return st;
    st = scan_require_u8_gray(src, dst, diag, QWI_OP_SCAN_PERSPECTIVE);
    if (st != QWI_OK) return st;
    if (params == NULL) {
        return qwip_fail(diag, QWI_OP_SCAN_PERSPECTIVE,
                         QWI_ERR_INVALID_ARGUMENT, QWI_DIAG_PARAM, 0, 0, 0, 0,
                         "scan perspective params are NULL");
    }
    p = *params;
    if (p.struct_size != 0u && p.struct_size != sizeof(p)) {
        return qwip_fail(diag, QWI_OP_SCAN_PERSPECTIVE,
                         QWI_ERR_INVALID_ARGUMENT, QWI_DIAG_PARAM, 0, 0,
                         sizeof(p), 0,
                         "scan perspective params.struct_size is invalid");
    }
    for (i = 0; i < 9; ++i) {
        if (!isfinite(p.H[i])) {
            return qwip_fail(diag, QWI_OP_SCAN_PERSPECTIVE,
                             QWI_ERR_NONFINITE, QWI_DIAG_NONFINITE,
                             (uint64_t)i, 0, 0, 0,
                             "scan perspective H has a non-finite entry");
        }
    }
    det = p.H[0] * (p.H[4] * p.H[8] - p.H[5] * p.H[7]) -
          p.H[1] * (p.H[3] * p.H[8] - p.H[5] * p.H[6]) +
          p.H[2] * (p.H[3] * p.H[7] - p.H[4] * p.H[6]);
    if (!isfinite(det) || det == 0.0) {
        return qwip_fail(diag, QWI_OP_SCAN_PERSPECTIVE,
                         QWI_ERR_INVALID_ARGUMENT, QWI_DIAG_PARAM, 0, 0, 0, 0,
                         "scan perspective homography is singular");
    }
    if (!scan_mode_valid(p.mode) || !scan_coords_valid(p.coordinates)) {
        return qwip_fail(diag, QWI_OP_SCAN_PERSPECTIVE,
                         QWI_ERR_INVALID_ARGUMENT, QWI_DIAG_PARAM, 0,
                         (uint64_t)p.mode, 0, 0,
                         "scan perspective mode/coordinates are invalid");
    }
    st = qwip_budget(&opts, src, dst, 0u, diag, QWI_OP_SCAN_PERSPECTIVE);
    if (st != QWI_OK) return st;
    st = qwip_preflight_cancel(&opts, diag, QWI_OP_SCAN_PERSPECTIVE);
    if (st != QWI_OK) return st;
    for (y = 0; y < dst->height; ++y) {
        unsigned char *drow;
        if (qwip_cancel_requested(&opts)) {
            if (wrote) qwip_zero_view(dst);
            return qwip_fail(diag, QWI_OP_SCAN_PERSPECTIVE,
                             QWI_ERR_CANCELLED, QWI_DIAG_CANCELLED, 0, y, 0, 0,
                             "cancellation requested during scan perspective");
        }
        drow = (unsigned char *)dst->data + (size_t)y * dst->stride;
        for (x = 0; x < dst->width; ++x) {
            double px = (p.coordinates == QWI_SCAN_COORDS_PIXEL_INDEX)
                            ? (double)x
                            : ((double)x + 0.5);
            double py = (p.coordinates == QWI_SCAN_COORDS_PIXEL_INDEX)
                            ? (double)y
                            : ((double)y + 0.5);
            double den = p.H[6] * px + p.H[7] * py + p.H[8];
            uint8_t value = p.fill_value;
            if (p.coordinates == QWI_SCAN_COORDS_PIXEL_INDEX) {
                if (fabs(den) < 1e-10) {
                    value = p.fill_value;
                } else {
                    double sx = (p.H[0] * px + p.H[1] * py + p.H[2]) / den;
                    double sy = (p.H[3] * px + p.H[4] * py + p.H[5]) / den;
                    value = scan_sample_u8(src, sx, sy, p.mode, p.coordinates,
                                           p.fill_value);
                }
            } else {
                if (!(den > 0.0) || !isfinite(den)) {
                    value = p.fill_value;
                } else {
                    double sx = (p.H[0] * px + p.H[1] * py + p.H[2]) / den;
                    double sy = (p.H[3] * px + p.H[4] * py + p.H[5]) / den;
                    value = scan_sample_u8(src, sx, sy, p.mode, p.coordinates,
                                           p.fill_value);
                }
            }
            drow[x] = value;
        }
        wrote = 1;
    }
    qwip_stats_init(&stats);
    if (p.mode == QWI_SAMPLE_BILINEAR) stats.loss_flags |= QWI_LOSS_INTERPOLATION |
                                                           QWI_LOSS_QUANTIZATION;
    qwip_succeed(diag, &stats);
    return QWI_OK;
}

/* ------------------------------------------------------- column remap ----- */

void qwimg_scan_column_remap_params_init(QwiScanColumnRemapParams *params) {
    if (params == NULL) return;
    memset(params, 0, sizeof(*params));
    params->struct_size = sizeof(*params);
    params->mode = QWI_SAMPLE_BILINEAR;
    params->coordinates = QWI_SCAN_COORDS_CONTINUOUS;
    params->fill_value = 255u;
}

QwiStatus qwimg_scan_remap_columns_u8(const QwiView *src, QwiView *dst,
                                    const QwiScanColumnRemapParams *params,
                                    const QwiOptions *options,
                                    QwiDiagnostic *diag) {
    QwipOpts opts;
    QwipStats stats;
    QwiStatus st;
    QwiScanColumnRemapParams p;
    uint64_t dy_bytes;
    uint32_t y, x;
    int wrote = 0;
    if (!qwip_diag_prepare(diag, QWI_OP_SCAN_REMAP_COLUMNS))
        return QWI_ERR_INVALID_ARGUMENT;
    st = qwip_resolve_options(options, &opts, diag, QWI_OP_SCAN_REMAP_COLUMNS);
    if (st != QWI_OK) return st;
    st = qwip_check_pair(src, dst, QWI_OP_SCAN_REMAP_COLUMNS, diag);
    if (st != QWI_OK) return st;
    st = scan_require_u8_gray(src, dst, diag, QWI_OP_SCAN_REMAP_COLUMNS);
    if (st != QWI_OK) return st;
    if (params == NULL || params->column_dy == NULL) {
        return qwip_fail(diag, QWI_OP_SCAN_REMAP_COLUMNS,
                         QWI_ERR_INVALID_ARGUMENT, QWI_DIAG_PARAM, 0, 0, 0, 0,
                         "column remap params/column_dy are NULL");
    }
    p = *params;
    if (p.struct_size != 0u && p.struct_size != sizeof(p)) {
        return qwip_fail(diag, QWI_OP_SCAN_REMAP_COLUMNS,
                         QWI_ERR_INVALID_ARGUMENT, QWI_DIAG_PARAM, 0, 0,
                         sizeof(p), 0,
                         "column remap params.struct_size is invalid");
    }
    if (src->width != dst->width || src->height != dst->height) {
        return qwip_fail(diag, QWI_OP_SCAN_REMAP_COLUMNS,
                         QWI_ERR_INVALID_ARGUMENT, QWI_DIAG_PARAM, 0,
                         (uint64_t)dst->width, (uint64_t)src->width, 0,
                         "column remap requires equal source/destination dimensions");
    }
    if (!scan_mode_valid(p.mode) || !scan_coords_valid(p.coordinates)) {
        return qwip_fail(diag, QWI_OP_SCAN_REMAP_COLUMNS,
                         QWI_ERR_INVALID_ARGUMENT, QWI_DIAG_PARAM, 0,
                         (uint64_t)p.mode, 0, 0,
                         "column remap mode/coordinates are invalid");
    }
    dy_bytes = (uint64_t)dst->width * sizeof(double);
    st = qwip_budget(&opts, src, dst, 0u, diag, QWI_OP_SCAN_REMAP_COLUMNS);
    if (st != QWI_OK) return st;
    if ((uint64_t)src->size + (uint64_t)dst->size > UINT64_MAX - dy_bytes ||
        (uint64_t)src->size + (uint64_t)dst->size + dy_bytes >
            (uint64_t)opts.max_bytes) {
        return qwip_fail(diag, QWI_OP_SCAN_REMAP_COLUMNS,
                         QWI_ERR_RESOURCE_LIMIT, QWI_DIAG_BUDGET, 0,
                         (uint64_t)src->size + (uint64_t)dst->size + dy_bytes,
                         (uint64_t)opts.max_bytes, 0,
                         "source+destination+column_dy bytes exceed max_bytes");
    }
    st = qwip_preflight_cancel(&opts, diag, QWI_OP_SCAN_REMAP_COLUMNS);
    if (st != QWI_OK) return st;
    for (x = 0; x < dst->width; ++x) {
        if (!isfinite(p.column_dy[x])) {
            return qwip_fail(diag, QWI_OP_SCAN_REMAP_COLUMNS,
                             QWI_ERR_NONFINITE, QWI_DIAG_NONFINITE,
                             (uint64_t)x * sizeof(double), 0, 0, 0,
                             "column_dy contains a non-finite value");
        }
    }
    for (y = 0; y < dst->height; ++y) {
        unsigned char *drow;
        const unsigned char *sbase = (const unsigned char *)src->data;
        size_t sstride = src->stride;
        if (qwip_cancel_requested(&opts)) {
            if (wrote) qwip_zero_view(dst);
            return qwip_fail(diag, QWI_OP_SCAN_REMAP_COLUMNS,
                             QWI_ERR_CANCELLED, QWI_DIAG_CANCELLED, 0, y, 0, 0,
                             "cancellation requested during column remap");
        }
        drow = (unsigned char *)dst->data + (size_t)y * dst->stride;
        if (p.mode == QWI_SAMPLE_BILINEAR &&
            p.coordinates == QWI_SCAN_COORDS_PIXEL_INDEX) {
            /* At integer source x, horizontal interpolation weight is exactly
             * zero, so bilinear index sampling is a vertical interpolation at
             * the same column (same result as scan_sample_bilinear_index). */
            double ylimit = (double)src->height - 1.0;
            for (x = 0; x < dst->width; ++x) {
                double sy = (double)y + p.column_dy[x];
                uint8_t value = p.fill_value;
                if (sy >= 0.0 && sy <= ylimit) {
                    uint32_t y0 = (uint32_t)sy;
                    uint32_t y1 = y0 + 1u < src->height ? y0 + 1u : y0;
                    double fy = sy - (double)y0;
                    double v = (double)sbase[(size_t)y0 * sstride + x] *
                                   (1.0 - fy) +
                               (double)sbase[(size_t)y1 * sstride + x] * fy;
                    value = (uint8_t)(v + 0.5);
                }
                drow[x] = value;
            }
        } else if (p.mode == QWI_SAMPLE_BILINEAR) {
            /* Continuous-centre sampling at integer output x has zero
             * horizontal weight too; only the vertical axis is interpolated. */
            double ylimit = (double)src->height;
            double ymax = (double)(src->height - 1u);
            for (x = 0; x < dst->width; ++x) {
                double sy = (double)y + 0.5 + p.column_dy[x];
                uint8_t value = p.fill_value;
                if (sy >= 0.0 && sy < ylimit) {
                    double fy = sy - 0.5;
                    uint32_t y0;
                    double ty;
                    uint32_t y1;
                    if (fy < 0.0) fy = 0.0;
                    if (fy > ymax) fy = ymax;
                    y0 = (uint32_t)fy;
                    ty = fy - (double)y0;
                    y1 = y0 + 1u < src->height ? y0 + 1u : y0;
                    {
                        double v = (double)sbase[(size_t)y0 * sstride + x] *
                                       (1.0 - ty) +
                                   (double)sbase[(size_t)y1 * sstride + x] * ty;
                        value = (uint8_t)(v + 0.5);
                    }
                }
                drow[x] = value;
            }
        } else {
            for (x = 0; x < dst->width; ++x) {
                double sx, sy;
                if (p.coordinates == QWI_SCAN_COORDS_PIXEL_INDEX) {
                    sx = (double)x;
                    sy = (double)y + p.column_dy[x];
                } else {
                    sx = (double)x + 0.5;
                    sy = (double)y + 0.5 + p.column_dy[x];
                }
                drow[x] = scan_sample_u8(src, sx, sy, p.mode, p.coordinates,
                                         p.fill_value);
            }
        }
        wrote = 1;
    }
    qwip_stats_init(&stats);
    if (p.mode == QWI_SAMPLE_BILINEAR) stats.loss_flags |= QWI_LOSS_INTERPOLATION |
                                                           QWI_LOSS_QUANTIZATION;
    qwip_succeed(diag, &stats);
    return QWI_OK;
}
