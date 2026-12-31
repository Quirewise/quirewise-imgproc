/* ImgProc append-only scan API tests: old-vector byte parity (flat, rotate,
 * perspective, column remap), modes/fill, budgets/workspace/cancel/failure,
 * and existing-default independence. */

#include "test_util.h"
#include "scan_old_dy_384.h"

static uint64_t fnv1a64(const uint8_t *p, size_t n) {
    uint64_t h = UINT64_C(0xcbf29ce484222325);
    size_t i;
    for (i = 0; i < n; ++i) {
        h ^= p[i];
        h *= UINT64_C(0x100000001b3);
    }
    return h;
}

static void make_tone_gradient(uint8_t *img, uint32_t w, uint32_t h,
                               int with_text) {
    uint32_t x, y;
    for (y = 0; y < h; ++y) {
        for (x = 0; x < w; ++x) {
            unsigned v = 55u + (unsigned)((x * 150u) / (w > 1 ? w - 1 : 1)) +
                         (unsigned)((y * 35u) / (h > 1 ? h - 1 : 1));
            img[(size_t)y * w + x] = (uint8_t)(v > 255u ? 255u : v);
        }
    }
    if (with_text) {
        uint32_t k;
        for (k = 0; k < 8u; ++k) {
            uint32_t y0 = 8u + k * (h > 20 ? (h - 16u) / 9u : 1u);
            for (y = y0; y < y0 + 2u && y < h; ++y)
                for (x = 6u; x + 6u < w; ++x)
                    if (x % 11u != 3u) img[(size_t)y * w + x] = 0u;
        }
    }
}

static void make_pattern(uint8_t *img, uint32_t w, uint32_t h, int kind) {
    uint32_t x, y;
    for (y = 0; y < h; ++y) {
        for (x = 0; x < w; ++x) {
            unsigned v;
            if (kind == 0) {
                v = (unsigned)((x * 7u + y * 5u + ((x ^ y) & 31u)) & 255u);
            } else if (kind == 1) {
                v = ((x / 3u + y / 3u) & 1u) ? 240u : 20u;
            } else {
                v = (unsigned)((x * 9u + y * 3u) % 251u);
            }
            img[(size_t)y * w + x] = (uint8_t)v;
        }
    }
}

static void make_curved_384(uint8_t *img, uint32_t w, uint32_t h) {
    uint32_t x, k;
    memset(img, 255, (size_t)w * h);
    for (x = 8u; x + 8u < w; ++x) {
        double dx = ((double)x - (double)w * 0.5) / ((double)w * 0.5);
        double bend = 8.0 * (dx * dx - 0.35);
        for (k = 0u; k < 7u; ++k) {
            double yc = 24.0 + (double)k * 20.0 + bend;
            int yy;
            for (yy = -2; yy <= 2; ++yy) {
                int py = (int)floor(yc + 0.5) + yy;
                if (py >= 0 && py < (int)h) img[(size_t)py * w + x] = 0u;
            }
        }
    }
}

static QwiStatus flatten(const QwiView *src, QwiView *dst,
                         const QwiFlattenIlluminationParams *params,
                         const QwiOptions *opts, QwiDiagnostic *diag) {
    return qwimg_flatten_illumination(src, dst, params, opts, diag);
}

static void test_defaults_and_workspace(void) {
    QwiFlattenIlluminationParams fp;
    QwiScanRotateParams rp;
    QwiScanPerspectiveParams pp;
    QwiScanColumnRemapParams cp;
    QwiDiagnostic diag;
    qwimg_diagnostic_init(&diag);
    qwimg_flatten_illumination_params_init(&fp);
    CHECK(fp.struct_size == sizeof(fp) && fp.tile_size == 64u &&
              fp.tile_percentile == 90u && fp.target_floor == 128u &&
              fp.background_floor == 80u && fp.smooth_radius == 1u,
          "flatten defaults");
    qwimg_scan_rotate_params_init(&rp);
    CHECK(rp.struct_size == sizeof(rp) && rp.angle_degrees == 0.0 &&
              rp.mode == QWI_SAMPLE_BILINEAR &&
              rp.coordinates == QWI_SCAN_COORDS_CONTINUOUS &&
              rp.fill_value == 255u, "rotate defaults");
    qwimg_scan_perspective_params_init(&pp);
    CHECK(pp.struct_size == sizeof(pp) && pp.H[0] == 1.0 &&
              pp.H[4] == 1.0 && pp.H[8] == 1.0 && pp.H[1] == 0.0 &&
              pp.mode == QWI_SAMPLE_BILINEAR &&
              pp.coordinates == QWI_SCAN_COORDS_CONTINUOUS &&
              pp.fill_value == 255u, "perspective defaults");
    qwimg_scan_column_remap_params_init(&cp);
    CHECK(cp.struct_size == sizeof(cp) && cp.column_dy == NULL &&
              cp.mode == QWI_SAMPLE_BILINEAR &&
              cp.coordinates == QWI_SCAN_COORDS_CONTINUOUS &&
              cp.fill_value == 255u, "column remap defaults");

    {
        uint8_t a[65 * 67], b[65 * 67];
        QwiView sv, dv;
        size_t need = 0;
        memset(a, 1, sizeof(a));
        CHECK(qwimg_view_init(&sv, a, 65u, 67u, 1u, QWI_TYPE_U8,
                            QWI_ALPHA_NONE, 0u) == QWI_OK, "65 view");
        CHECK(qwimg_view_init(&dv, b, 65u, 67u, 1u, QWI_TYPE_U8,
                            QWI_ALPHA_NONE, 0u) == QWI_OK, "67 view");
        CHECK(qwimg_workspace_required(QWI_OP_SCAN_FLATTEN_ILLUMINATION, &sv,
                                     &dv, NULL, &need) == QWI_OK &&
                  need == 12u, "flatten default workspace 2x2");
        CHECK(qwimg_workspace_required(QWI_OP_SCAN_ROTATE, &sv, &dv, &rp,
                                     &need) == QWI_OK && need == 0u,
              "rotate workspace zero");
        CHECK(qwimg_workspace_required(QWI_OP_SCAN_PERSPECTIVE, &sv, &dv, &pp,
                                     &need) == QWI_OK && need == 0u,
              "perspective workspace zero");
        CHECK(qwimg_workspace_required(QWI_OP_SCAN_REMAP_COLUMNS, &sv, &dv,
                                     &cp, &need) == QWI_ERR_INVALID_ARGUMENT,
              "column remap workspace requires dy");
        cp.column_dy = (const double *)a;
        CHECK(qwimg_workspace_required(QWI_OP_SCAN_REMAP_COLUMNS, &sv, &dv,
                                     &cp, &need) == QWI_OK && need == 0u,
              "column remap workspace zero with dy");
        cp.column_dy = NULL;
        {
            QwiFlattenIlluminationParams bad = fp;
            bad.tile_size = 0u;
            CHECK(qwimg_workspace_required(QWI_OP_SCAN_FLATTEN_ILLUMINATION, &sv,
                                         &dv, &bad, &need) ==
                      QWI_ERR_INVALID_ARGUMENT,
                  "invalid flatten params workspace");
        }
    }
    CHECK(strcmp(qwimg_operation_name(QWI_OP_SCAN_FLATTEN_ILLUMINATION),
                 "SCAN_FLATTEN_ILLUMINATION") == 0 &&
              strcmp(qwimg_operation_name(QWI_OP_SCAN_ROTATE),
                     "SCAN_ROTATE") == 0 &&
              strcmp(qwimg_operation_name(QWI_OP_SCAN_PERSPECTIVE),
                     "SCAN_PERSPECTIVE") == 0 &&
              strcmp(qwimg_operation_name(QWI_OP_SCAN_REMAP_COLUMNS),
                     "SCAN_REMAP_COLUMNS") == 0,
          "scan operation names");
}

static void test_flatten_vectors(void) {
    uint8_t src[512 * 512], dst[512 * 512];
    QwiView sv, dv;
    QwiDiagnostic diag;
    QwiFlattenIlluminationParams p;
    qwimg_diagnostic_init(&diag);
    qwimg_flatten_illumination_params_init(&p);
    {
        uint8_t a[64], b[64];
        size_t i;
        CHECK(qwimg_view_init(&sv, a, 8u, 8u, 1u, QWI_TYPE_U8,
                            QWI_ALPHA_NONE, 0u) == QWI_OK &&
                  qwimg_view_init(&dv, b, 8u, 8u, 1u, QWI_TYPE_U8,
                                QWI_ALPHA_NONE, 0u) == QWI_OK,
              "uniform views");
        memset(a, 200, sizeof(a));
        CHECK(flatten(&sv, &dv, NULL, NULL, &diag) == QWI_OK, "uniform 200");
        for (i = 0; i < sizeof(a); ++i) CHECK(b[i] == 200u, "uniform 200 value");
        memset(a, 64, sizeof(a));
        CHECK(flatten(&sv, &dv, NULL, NULL, &diag) == QWI_OK, "uniform 64");
        for (i = 0; i < sizeof(a); ++i) CHECK(b[i] == 102u, "uniform 64 value");
    }
    {
        uint32_t w = 65u, h = 67u;
        make_tone_gradient(src, w, h, 0);
        CHECK(qwimg_view_init(&sv, src, w, h, 1u, QWI_TYPE_U8,
                            QWI_ALPHA_NONE, 0u) == QWI_OK &&
                  qwimg_view_init(&dv, dst, w, h, 1u, QWI_TYPE_U8,
                                QWI_ALPHA_NONE, 0u) == QWI_OK,
              "gradient views");
        CHECK(flatten(&sv, &dv, &p, NULL, &diag) == QWI_OK, "flatten 65x67");
        CHECK(fnv1a64(dst, (size_t)w * h) ==
                  UINT64_C(0x03a73dce1fa02f9d), "flatten 65x67 old bytes");
    }
    {
        uint32_t w = 97u, h = 83u;
        make_tone_gradient(src, w, h, 1);
        CHECK(qwimg_view_init(&sv, src, w, h, 1u, QWI_TYPE_U8,
                            QWI_ALPHA_NONE, 0u) == QWI_OK &&
                  qwimg_view_init(&dv, dst, w, h, 1u, QWI_TYPE_U8,
                                QWI_ALPHA_NONE, 0u) == QWI_OK,
              "text views");
        CHECK(flatten(&sv, &dv, &p, NULL, &diag) == QWI_OK, "flatten 97x83");
        CHECK(fnv1a64(dst, (size_t)w * h) ==
                  UINT64_C(0xe28a968028aa5ec7), "flatten 97x83 old bytes");
    }
    {
        uint32_t w = 512u, h = 512u;
        make_tone_gradient(src, w, h, 1);
        CHECK(qwimg_view_init(&sv, src, w, h, 1u, QWI_TYPE_U8,
                            QWI_ALPHA_NONE, 0u) == QWI_OK &&
                  qwimg_view_init(&dv, dst, w, h, 1u, QWI_TYPE_U8,
                                QWI_ALPHA_NONE, 0u) == QWI_OK,
              "512 views");
        CHECK(flatten(&sv, &dv, &p, NULL, &diag) == QWI_OK, "flatten 512");
        CHECK(fnv1a64(dst, (size_t)w * h) ==
                  UINT64_C(0x855fbdc75ee0afa2), "flatten 512 old bytes");
    }
}

static void test_rotate_vectors(void) {
    uint8_t src[33 * 25], dst[35 * 28];
    QwiView sv, dv;
    QwiDiagnostic diag;
    QwiScanRotateParams p;
    uint32_t ow = 0, oh = 0;
    qwimg_diagnostic_init(&diag);
    qwimg_scan_rotate_params_init(&p);
    p.coordinates = QWI_SCAN_COORDS_PIXEL_INDEX;
    p.mode = QWI_SAMPLE_BILINEAR;
    p.fill_value = 255u;

    CHECK(qwimg_scan_rotate_bounds(32u, 24u, -3.0, &ow, &oh) == QWI_OK &&
              ow == 34u && oh == 26u, "rotate bounds 32x24 -3");
    make_pattern(src, 32u, 24u, 0);
    CHECK(qwimg_view_init(&sv, src, 32u, 24u, 1u, QWI_TYPE_U8,
                        QWI_ALPHA_NONE, 0u) == QWI_OK &&
              qwimg_view_init(&dv, dst, ow, oh, 1u, QWI_TYPE_U8,
                            QWI_ALPHA_NONE, 0u) == QWI_OK,
          "rotate 32 views");
    p.angle_degrees = -3.0;
    CHECK(qwimg_scan_rotate_u8(&sv, &dv, &p, NULL, &diag) == QWI_OK,
          "rotate 32 helper");
    CHECK(fnv1a64(dst, (size_t)ow * oh) ==
              UINT64_C(0x14aaf5a01fed2b2a), "rotate 32 old bytes");

    CHECK(qwimg_scan_rotate_bounds(33u, 25u, 4.0, &ow, &oh) == QWI_OK &&
              ow == 35u && oh == 28u, "rotate bounds 33x25 +4");
    make_pattern(src, 33u, 25u, 1);
    CHECK(qwimg_view_init(&sv, src, 33u, 25u, 1u, QWI_TYPE_U8,
                        QWI_ALPHA_NONE, 0u) == QWI_OK &&
              qwimg_view_init(&dv, dst, ow, oh, 1u, QWI_TYPE_U8,
                            QWI_ALPHA_NONE, 0u) == QWI_OK,
          "rotate 33 views");
    p.angle_degrees = 4.0;
    CHECK(qwimg_scan_rotate_u8(&sv, &dv, &p, NULL, &diag) == QWI_OK,
          "rotate 33 helper");
    CHECK(fnv1a64(dst, (size_t)ow * oh) ==
              UINT64_C(0xeab832cc505e71c2), "rotate 33 old bytes");
}

static void test_rotate_modes_and_errors(void) {
    uint8_t src[8 * 6], dst[8 * 6], before[8 * 6];
    uint8_t u16[8 * 6 * 2];
    QwiView sv, dv, bad;
    QwiDiagnostic diag;
    QwiScanRotateParams p;
    QwiOptions opts;
    int i;
    qwimg_diagnostic_init(&diag);
    qwimg_scan_rotate_params_init(&p);
    make_pattern(src, 8u, 6u, 0);
    memset(dst, 0xA5, sizeof(dst));
    memcpy(before, dst, sizeof(dst));
    CHECK(qwimg_view_init(&sv, src, 8u, 6u, 1u, QWI_TYPE_U8,
                        QWI_ALPHA_NONE, 0u) == QWI_OK &&
              qwimg_view_init(&dv, dst, 8u, 6u, 1u, QWI_TYPE_U8,
                            QWI_ALPHA_NONE, 0u) == QWI_OK,
          "mode views");

    p.angle_degrees = 0.0;
    p.coordinates = QWI_SCAN_COORDS_CONTINUOUS;
    p.mode = QWI_SAMPLE_BILINEAR;
    p.fill_value = 77u;
    CHECK(qwimg_scan_rotate_u8(&sv, &dv, &p, NULL, &diag) == QWI_OK &&
              memcmp(dst, src, sizeof(src)) == 0,
          "continuous identity rotate");
    memset(dst, 0xA5, sizeof(dst));
    p.coordinates = QWI_SCAN_COORDS_PIXEL_INDEX;
    p.mode = QWI_SAMPLE_NEAREST;
    CHECK(qwimg_scan_rotate_u8(&sv, &dv, &p, NULL, &diag) == QWI_OK &&
              memcmp(dst, src, sizeof(src)) == 0,
          "index nearest identity rotate");
    memset(dst, 0xA5, sizeof(dst));

    p.coordinates = QWI_SCAN_COORDS_CONTINUOUS;
    p.mode = QWI_SAMPLE_BILINEAR;
    p.fill_value = 17u;
    p.angle_degrees = 45.0;
    CHECK(qwimg_scan_rotate_u8(&sv, &dv, &p, NULL, &diag) == QWI_OK,
          "rotate 45 fill");
    {
        int fill_seen = 0;
        for (i = 0; i < (int)sizeof(dst); ++i)
            if (dst[i] == 17u) fill_seen = 1;
        CHECK(fill_seen == 1, "rotate fill value seen");
    }
    memset(dst, 0xA5, sizeof(dst));

    p.mode = QWI_SAMPLE_AREA;
    CHECK(qwimg_scan_rotate_u8(&sv, &dv, &p, NULL, &diag) ==
              QWI_ERR_INVALID_ARGUMENT, "rotate AREA rejected");
    p.mode = QWI_SAMPLE_BILINEAR;
    p.angle_degrees = NAN;
    CHECK(qwimg_scan_rotate_u8(&sv, &dv, &p, NULL, &diag) ==
              QWI_ERR_NONFINITE, "rotate nonfinite angle");
    p.angle_degrees = 0.0;
    CHECK(qwimg_scan_rotate_u8(&sv, &sv, &p, NULL, &diag) == QWI_ERR_ALIAS,
          "rotate alias rejected");
    CHECK(memcmp(dst, before, sizeof(dst)) == 0, "rotate errors untouched");

    qwimg_options_init(&opts);
    opts.max_bytes = 1u;
    CHECK(qwimg_scan_rotate_u8(&sv, &dv, &p, &opts, &diag) ==
              QWI_ERR_RESOURCE_LIMIT, "rotate budget rejected");
    CHECK(memcmp(dst, before, sizeof(dst)) == 0, "budget leaves dst");

    /* Non-U8 view: unsupported. */
    memset(u16, 0, sizeof(u16));
    {
        uint8_t u16_dst[8 * 6 * 2];
        QwiView bad_dst;
        CHECK(qwimg_view_init(&bad, u16, 8u, 6u, 1u, QWI_TYPE_U16,
                            QWI_ALPHA_NONE, 0u) == QWI_OK &&
                  qwimg_view_init(&bad_dst, u16_dst, 8u, 6u, 1u, QWI_TYPE_U16,
                                QWI_ALPHA_NONE, 0u) == QWI_OK,
              "u16 views");
        CHECK(qwimg_scan_rotate_u8(&bad, &bad_dst, &p, NULL, &diag) ==
                  QWI_ERR_UNSUPPORTED, "u16 rotate rejected");
    }
}

typedef struct ScanCancel {
    int calls;
    int cancel_at;
} ScanCancel;

static int scan_cancel_cb(void *ctx) {
    ScanCancel *s = (ScanCancel *)ctx;
    s->calls++;
    return s->cancel_at > 0 && s->calls >= s->cancel_at;
}

static void *scan_fail_alloc(void *user, size_t bytes) {
    (void)user;
    (void)bytes;
    return NULL;
}

static void scan_free_cb(void *user, void *ptr) {
    (void)user;
    free(ptr);
}

static QwiAllocator scan_failing_allocator(void) {
    QwiAllocator a;
    a.struct_size = sizeof(a);
    a.alloc = scan_fail_alloc;
    a.free_fn = scan_free_cb;
    return a;
}

static void test_perspective_vectors(void) {
    uint8_t src[32 * 24], dst[28 * 21];
    QwiView sv, dv;
    QwiDiagnostic diag;
    QwiScanPerspectiveParams p;
    static const double H[9] = {
        0.89701104613385318, -0.046491228070175424, 3.0,
        0.064977257959714083, 0.88333333333333341, 2.0,
        -0.0022742040285899947, 0.0017543859649122875, 1.0};
    qwimg_diagnostic_init(&diag);
    qwimg_scan_perspective_params_init(&p);
    for (int i = 0; i < 9; ++i) p.H[i] = H[i];
    p.coordinates = QWI_SCAN_COORDS_PIXEL_INDEX;
    p.mode = QWI_SAMPLE_BILINEAR;
    p.fill_value = 255u;
    make_pattern(src, 32u, 24u, 2);
    CHECK(qwimg_view_init(&sv, src, 32u, 24u, 1u, QWI_TYPE_U8,
                        QWI_ALPHA_NONE, 0u) == QWI_OK &&
              qwimg_view_init(&dv, dst, 28u, 21u, 1u, QWI_TYPE_U8,
                            QWI_ALPHA_NONE, 0u) == QWI_OK,
          "perspective views");
    CHECK(qwimg_scan_perspective_u8(&sv, &dv, &p, NULL, &diag) == QWI_OK,
          "perspective helper");
    CHECK(fnv1a64(dst, (size_t)28 * 21) ==
              UINT64_C(0xc6927f5d8e4bfbc3), "perspective old bytes");
}

static void test_perspective_modes_errors(void) {
    uint8_t src[8 * 6], dst[8 * 6], before[8 * 6];
    QwiView sv, dv;
    QwiDiagnostic diag;
    QwiScanPerspectiveParams p;
    QwiOptions opts;
    qwimg_diagnostic_init(&diag);
    qwimg_scan_perspective_params_init(&p);
    make_pattern(src, 8u, 6u, 2);
    memset(dst, 0xA5, sizeof(dst));
    memcpy(before, dst, sizeof(dst));
    CHECK(qwimg_view_init(&sv, src, 8u, 6u, 1u, QWI_TYPE_U8,
                        QWI_ALPHA_NONE, 0u) == QWI_OK &&
              qwimg_view_init(&dv, dst, 8u, 6u, 1u, QWI_TYPE_U8,
                            QWI_ALPHA_NONE, 0u) == QWI_OK,
          "persp mode views");
    CHECK(qwimg_scan_perspective_u8(&sv, &dv, &p, NULL, &diag) == QWI_OK &&
              memcmp(dst, src, sizeof(src)) == 0,
          "perspective continuous identity");
    memset(dst, 0xA5, sizeof(dst));
    p.coordinates = QWI_SCAN_COORDS_PIXEL_INDEX;
    p.mode = QWI_SAMPLE_NEAREST;
    CHECK(qwimg_scan_perspective_u8(&sv, &dv, &p, NULL, &diag) == QWI_OK &&
              memcmp(dst, src, sizeof(src)) == 0,
          "perspective index nearest identity");
    memset(dst, 0xA5, sizeof(dst));
    p.coordinates = QWI_SCAN_COORDS_CONTINUOUS;
    p.mode = QWI_SAMPLE_BILINEAR;
    p.H[2] = 1000.0;
    p.fill_value = 77u;
    CHECK(qwimg_scan_perspective_u8(&sv, &dv, &p, NULL, &diag) == QWI_OK,
          "perspective far mapping fill");
    {
        int i, all_fill = 1;
        for (i = 0; i < (int)sizeof(dst); ++i)
            if (dst[i] != 77u) all_fill = 0;
        CHECK(all_fill == 1, "perspective fill all");
    }
    memset(dst, 0xA5, sizeof(dst));
    p.H[2] = 0.0;
    p.H[0] = p.H[1] = p.H[3] = p.H[4] = p.H[6] = p.H[7] = p.H[8] = 0.0;
    CHECK(qwimg_scan_perspective_u8(&sv, &dv, &p, NULL, &diag) ==
              QWI_ERR_INVALID_ARGUMENT, "perspective singular");
    p.H[0] = NAN;
    CHECK(qwimg_scan_perspective_u8(&sv, &dv, &p, NULL, &diag) ==
              QWI_ERR_NONFINITE, "perspective nonfinite");
    CHECK(memcmp(dst, before, sizeof(dst)) == 0, "perspective errors untouched");
    qwimg_scan_perspective_params_init(&p);
    qwimg_options_init(&opts);
    opts.max_bytes = 1u;
    CHECK(qwimg_scan_perspective_u8(&sv, &dv, &p, &opts, &diag) ==
              QWI_ERR_RESOURCE_LIMIT, "perspective budget");
}

static void test_column_vectors_and_errors(void) {
    uint8_t src[240 * 180], dst[240 * 180], before[240 * 180];
    double dy[240];
    int shifts[5] = {0, 2, -1, 1, 3};
    QwiView sv, dv;
    QwiDiagnostic diag;
    QwiScanColumnRemapParams p;
    QwiOptions opts;
    uint32_t x;
    qwimg_diagnostic_init(&diag);
    qwimg_scan_column_remap_params_init(&p);
    make_pattern(src, 240u, 180u, 0);
    for (x = 0; x < 240u; ++x) {
        double pos = ((double)x + 0.5) / 48.0 - 0.5;
        int left = (int)floor(pos);
        double frac = pos - (double)left;
        int right = left + 1;
        if (left < 0) left = 0;
        if (right < 0) right = 0;
        if (left >= 5) left = 4;
        if (right >= 5) right = 4;
        dy[x] = (double)shifts[left] * (1.0 - frac) +
                (double)shifts[right] * frac;
    }
    p.column_dy = dy;
    p.coordinates = QWI_SCAN_COORDS_PIXEL_INDEX;
    p.mode = QWI_SAMPLE_BILINEAR;
    p.fill_value = 255u;
    CHECK(qwimg_view_init(&sv, src, 240u, 180u, 1u, QWI_TYPE_U8,
                        QWI_ALPHA_NONE, 0u) == QWI_OK &&
              qwimg_view_init(&dv, dst, 240u, 180u, 1u, QWI_TYPE_U8,
                            QWI_ALPHA_NONE, 0u) == QWI_OK,
          "column views");
    CHECK(qwimg_scan_remap_columns_u8(&sv, &dv, &p, NULL, &diag) == QWI_OK,
          "column helper");
    CHECK(fnv1a64(dst, (size_t)240 * 180) ==
              UINT64_C(0x04aeb281b86ae1ea), "column old bytes");

    /* odd size identity, zero dy, both conventions + NEAREST */
    {
        uint8_t a[31 * 17], b[31 * 17];
        double z[31];
        QwiView os, od;
        uint32_t i;
        make_pattern(a, 31u, 17u, 0);
        for (i = 0; i < 31u; ++i) z[i] = 0.0;
        p.column_dy = z;
        CHECK(qwimg_view_init(&os, a, 31u, 17u, 1u, QWI_TYPE_U8,
                            QWI_ALPHA_NONE, 0u) == QWI_OK &&
                  qwimg_view_init(&od, b, 31u, 17u, 1u, QWI_TYPE_U8,
                                QWI_ALPHA_NONE, 0u) == QWI_OK,
              "odd views");
        p.coordinates = QWI_SCAN_COORDS_PIXEL_INDEX;
        CHECK(qwimg_scan_remap_columns_u8(&os, &od, &p, NULL, &diag) == QWI_OK &&
                  memcmp(a, b, sizeof(a)) == 0, "odd index identity");
        p.coordinates = QWI_SCAN_COORDS_CONTINUOUS;
        CHECK(qwimg_scan_remap_columns_u8(&os, &od, &p, NULL, &diag) == QWI_OK &&
                  memcmp(a, b, sizeof(a)) == 0, "odd continuous identity");
        p.mode = QWI_SAMPLE_NEAREST;
        CHECK(qwimg_scan_remap_columns_u8(&os, &od, &p, NULL, &diag) == QWI_OK &&
                  memcmp(a, b, sizeof(a)) == 0, "odd nearest identity");
    }
    /* fill and budget/errors on the 240x180 case */
    memset(dst, 0xA5, sizeof(dst));
    memcpy(before, dst, sizeof(dst));
    {
        double huge[240];
        uint32_t i;
        for (i = 0; i < 240u; ++i) huge[i] = 1000.0;
        p.column_dy = huge;
        p.coordinates = QWI_SCAN_COORDS_PIXEL_INDEX;
        p.mode = QWI_SAMPLE_BILINEAR;
        p.fill_value = 77u;
        CHECK(qwimg_scan_remap_columns_u8(&sv, &dv, &p, NULL, &diag) == QWI_OK,
              "column fill");
        for (i = 0; i < sizeof(dst); ++i)
            if (dst[i] != 77u) break;
        CHECK(i == sizeof(dst), "column fill all");
        huge[0] = NAN;
        memset(dst, 0xA5, sizeof(dst));
        CHECK(qwimg_scan_remap_columns_u8(&sv, &dv, &p, NULL, &diag) ==
                  QWI_ERR_NONFINITE, "column nonfinite dy");
        CHECK(memcmp(dst, before, sizeof(dst)) == 0,
              "column nonfinite untouched");
    }
    p.column_dy = dy;
    p.fill_value = 255u;
    qwimg_options_init(&opts);
    {
        size_t base = (size_t)240 * 180 * 2u;
        opts.max_bytes = base + (size_t)240 * sizeof(double) - 1u;
        CHECK(qwimg_scan_remap_columns_u8(&sv, &dv, &p, &opts, &diag) ==
                  QWI_ERR_RESOURCE_LIMIT, "column dy bytes budget");
        CHECK(memcmp(dst, before, sizeof(dst)) == 0,
              "column budget leaves dst");
        opts.max_bytes = base + (size_t)240 * sizeof(double);
        CHECK(qwimg_scan_remap_columns_u8(&sv, &dv, &p, &opts, &diag) == QWI_OK,
              "column exact dy budget ok");
    }
}

static void test_cancel_and_alloc(void) {
    uint8_t src[16 * 12], dst[16 * 12], before[16 * 12];
    double dy[16];
    QwiView sv, dv;
    QwiDiagnostic diag;
    QwiOptions opts;
    ScanCancel cs;
    QwiScanRotateParams rp;
    QwiScanColumnRemapParams cp;
    QwiFlattenIlluminationParams fp;
    uint32_t i;
    qwimg_diagnostic_init(&diag);
    memset(src, 100, sizeof(src));
    memset(dst, 0xA5, sizeof(dst));
    memcpy(before, dst, sizeof(dst));
    for (i = 0; i < 16u; ++i) dy[i] = 0.0;
    CHECK(qwimg_view_init(&sv, src, 16u, 12u, 1u, QWI_TYPE_U8,
                        QWI_ALPHA_NONE, 0u) == QWI_OK &&
              qwimg_view_init(&dv, dst, 16u, 12u, 1u, QWI_TYPE_U8,
                            QWI_ALPHA_NONE, 0u) == QWI_OK,
          "cancel views");
    qwimg_scan_rotate_params_init(&rp);
    qwimg_scan_column_remap_params_init(&cp);
    cp.column_dy = dy;
    qwimg_flatten_illumination_params_init(&fp);
    qwimg_options_init(&opts);

    /* pre-start cancel: untouched */
    cs.calls = 0; cs.cancel_at = 1; opts.cancel = scan_cancel_cb; opts.cancel_context = &cs;
    CHECK(qwimg_flatten_illumination(&sv, &dv, &fp, &opts, &diag) ==
              QWI_ERR_CANCELLED && cs.calls == 1, "flatten pre-cancel");
    CHECK(memcmp(dst, before, sizeof(dst)) == 0, "flatten pre-cancel untouched");
    /* mid-run cancel: zeroed */
    cs.calls = 0; cs.cancel_at = 3;
    CHECK(qwimg_flatten_illumination(&sv, &dv, &fp, &opts, &diag) ==
              QWI_ERR_CANCELLED && cs.calls == 3, "flatten mid-cancel");
    for (i = 0; i < sizeof(dst); ++i) CHECK(dst[i] == 0u, "flatten zeroed");

    memset(dst, 0xA5, sizeof(dst));
    cs.calls = 0; cs.cancel_at = 1;
    CHECK(qwimg_scan_rotate_u8(&sv, &dv, &rp, &opts, &diag) ==
              QWI_ERR_CANCELLED && memcmp(dst, before, sizeof(dst)) == 0,
          "rotate pre-cancel untouched");
    cs.calls = 0; cs.cancel_at = 3;
    CHECK(qwimg_scan_rotate_u8(&sv, &dv, &rp, &opts, &diag) ==
              QWI_ERR_CANCELLED, "rotate mid-cancel");
    for (i = 0; i < sizeof(dst); ++i) CHECK(dst[i] == 0u, "rotate zeroed");

    memset(dst, 0xA5, sizeof(dst));
    cs.calls = 0; cs.cancel_at = 3;
    CHECK(qwimg_scan_remap_columns_u8(&sv, &dv, &cp, &opts, &diag) ==
              QWI_ERR_CANCELLED, "column mid-cancel");
    for (i = 0; i < sizeof(dst); ++i) CHECK(dst[i] == 0u, "column zeroed");
    opts.cancel = NULL; opts.cancel_context = NULL;

    /* insufficient caller workspace for flatten (16x12 => 3 bytes) */
    {
        uint64_t ws[1];
        memset(dst, 0xA5, sizeof(dst));
        opts.workspace = ws;
        opts.workspace_bytes = sizeof(ws);
        CHECK(qwimg_flatten_illumination(&sv, &dv, &fp, &opts, &diag) == QWI_OK,
              "workspace 8 bytes enough for 3 required");
        opts.workspace_bytes = 1u;
        CHECK(qwimg_flatten_illumination(&sv, &dv, &fp, &opts, &diag) ==
                  QWI_ERR_WORKSPACE, "workspace too small");
    }
}

static void test_flatten_errors(void) {
    uint8_t src[16 * 12], dst[16 * 12], before[16 * 12];
    uint8_t rgb[16 * 12 * 3];
    uint16_t u16[16 * 12];
    QwiView sv, dv, bad;
    QwiDiagnostic diag;
    QwiFlattenIlluminationParams p;
    QwiOptions opts;
    qwimg_diagnostic_init(&diag);
    qwimg_flatten_illumination_params_init(&p);
    memset(src, 200, sizeof(src));
    memset(dst, 0xA5, sizeof(dst));
    memcpy(before, dst, sizeof(dst));
    CHECK(qwimg_view_init(&sv, src, 16u, 12u, 1u, QWI_TYPE_U8,
                        QWI_ALPHA_NONE, 0u) == QWI_OK &&
              qwimg_view_init(&dv, dst, 16u, 12u, 1u, QWI_TYPE_U8,
                            QWI_ALPHA_NONE, 0u) == QWI_OK,
          "flatten error views");
    p.tile_size = 0u;
    CHECK(qwimg_flatten_illumination(&sv, &dv, &p, NULL, &diag) ==
              QWI_ERR_INVALID_ARGUMENT, "flatten invalid params");
    qwimg_flatten_illumination_params_init(&p);
    p.tile_size = 7u;
    CHECK(qwimg_flatten_illumination(&sv, &dv, &p, NULL, &diag) ==
              QWI_ERR_INVALID_ARGUMENT, "flatten tile too small");
    qwimg_flatten_illumination_params_init(&p);
    qwimg_options_init(&opts);
    opts.allocator = scan_failing_allocator();
    CHECK(qwimg_flatten_illumination(&sv, &dv, &p, &opts, &diag) ==
              QWI_ERR_OUT_OF_MEMORY, "flatten allocator failure");
    CHECK(memcmp(dst, before, sizeof(dst)) == 0,
          "flatten allocator failure untouched");
    qwimg_options_init(&opts);
    memset(rgb, 0, sizeof(rgb));
    CHECK(qwimg_view_init(&bad, rgb, 16u, 12u, 3u, QWI_TYPE_U8,
                        QWI_ALPHA_NONE, 0u) == QWI_OK,
          "rgb views");
    {
        uint8_t rgb2[16 * 12 * 3];
        QwiView bad_dst2;
        CHECK(qwimg_view_init(&bad_dst2, rgb2, 16u, 12u, 3u, QWI_TYPE_U8,
                            QWI_ALPHA_NONE, 0u) == QWI_OK,
              "rgb dst view");
        CHECK(qwimg_flatten_illumination(&bad, &bad_dst2, &p, NULL, &diag) ==
                  QWI_ERR_UNSUPPORTED, "rgb flatten rejected");
    }
    memset(u16, 0, sizeof(u16));
    {
        uint16_t u16dst[16 * 12];
        QwiView s16, d16;
        CHECK(qwimg_view_init(&s16, u16, 16u, 12u, 1u, QWI_TYPE_U16,
                            QWI_ALPHA_NONE, 0u) == QWI_OK &&
                  qwimg_view_init(&d16, u16dst, 16u, 12u, 1u, QWI_TYPE_U16,
                                QWI_ALPHA_NONE, 0u) == QWI_OK,
              "u16 flatten views");
        CHECK(qwimg_flatten_illumination(&s16, &d16, &p, NULL, &diag) ==
                  QWI_ERR_UNSUPPORTED, "u16 flatten rejected");
    }
}

static void test_d8_followup(void) {
    uint8_t src[384 * 288], dst[384 * 288];
    QwiView sv, dv;
    QwiDiagnostic diag;
    QwiScanColumnRemapParams cp;
    QwiScanRotateParams rp;
    uint32_t ow = 0, oh = 0;
    qwimg_diagnostic_init(&diag);
    /* Even/partial tile grids: frozen old flatten bytes (D8.3). */
    {
        static const struct { uint32_t w, h; uint64_t hash; } cases[3] = {
            {130u, 120u, UINT64_C(0x0a3f7074472d707c)},
            {300u, 200u, UINT64_C(0x4c7a58fcbdb711fb)},
            {321u, 193u, UINT64_C(0x84538ea6a05ad9cc)}};
        size_t i;
        for (i = 0; i < 3u; ++i) {
            make_tone_gradient(src, cases[i].w, cases[i].h, 1);
            CHECK(qwimg_view_init(&sv, src, cases[i].w, cases[i].h, 1u,
                                QWI_TYPE_U8, QWI_ALPHA_NONE, 0u) == QWI_OK &&
                      qwimg_view_init(&dv, dst, cases[i].w, cases[i].h, 1u,
                                    QWI_TYPE_U8, QWI_ALPHA_NONE, 0u) == QWI_OK,
                  "even tile flatten views");
            CHECK(qwimg_flatten_illumination(&sv, &dv, NULL, NULL, &diag) == QWI_OK,
                  "even tile flatten");
            CHECK(fnv1a64(dst, (size_t)cases[i].w * cases[i].h) == cases[i].hash,
                  "even tile flatten old bytes");
        }
    }
    /* Old per-column dy[384] remap vector (D8.2), not just band shifts. */
    make_curved_384(src, 384u, 288u);
    CHECK(qwimg_view_init(&sv, src, 384u, 288u, 1u, QWI_TYPE_U8,
                        QWI_ALPHA_NONE, 0u) == QWI_OK &&
              qwimg_view_init(&dv, dst, 384u, 288u, 1u, QWI_TYPE_U8,
                            QWI_ALPHA_NONE, 0u) == QWI_OK,
          "old dy views");
    qwimg_scan_column_remap_params_init(&cp);
    cp.column_dy = scan_old_dy_384;
    cp.coordinates = QWI_SCAN_COORDS_PIXEL_INDEX;
    cp.mode = QWI_SAMPLE_BILINEAR;
    cp.fill_value = 255u;
    CHECK(qwimg_scan_remap_columns_u8(&sv, &dv, &cp, NULL, &diag) == QWI_OK,
          "old per-column dy remap");
    CHECK(fnv1a64(dst, (size_t)384 * 288) == UINT64_C(0x5bddb71e20b8ed55),
          "old per-column dy old bytes");

    /* Signed/unsigned cos canvas bounds: old-success vector domain. */
    CHECK(qwimg_scan_rotate_bounds(48u, 32u, -35.0, &ow, &oh) == QWI_OK &&
              ow == 58u && oh == 54u, "bounds 48x32 -35");
    CHECK(qwimg_scan_rotate_bounds(48u, 32u, -10.0, &ow, &oh) == QWI_OK &&
              ow == 53u && oh == 40u, "bounds 48x32 -10");
    CHECK(qwimg_scan_rotate_bounds(48u, 32u, -5.0, &ow, &oh) == QWI_OK &&
              ow == 51u && oh == 37u, "bounds 48x32 -5");
    CHECK(qwimg_scan_rotate_bounds(48u, 32u, 5.0, &ow, &oh) == QWI_OK &&
              ow == 51u && oh == 37u, "bounds 48x32 +5");
    CHECK(qwimg_scan_rotate_bounds(48u, 32u, 10.0, &ow, &oh) == QWI_OK &&
              ow == 53u && oh == 40u, "bounds 48x32 +10");
    CHECK(qwimg_scan_rotate_bounds(48u, 32u, 35.0, &ow, &oh) == QWI_OK &&
              ow == 58u && oh == 54u, "bounds 48x32 +35");
    CHECK(qwimg_scan_rotate_bounds(48u, 32u, 90.0, &ow, &oh) == QWI_OK &&
              ow == 48u && oh == 48u, "bounds 48x32 90");
    CHECK(qwimg_scan_rotate_bounds(48u, 32u, 135.0, &ow, &oh) == QWI_OK &&
              ow == 57u && oh == 57u, "bounds 45-degree symmetric domain");

    /* Old rotation output vectors at non-square sizes (±5/±10/±35/90). */
    {
        static const struct { double old_angle; uint32_t ow, oh; uint64_t hash; } rc[7] = {
            {-35.0, 58u, 54u, UINT64_C(0x760f101fb7ee0117)},
            {-10.0, 53u, 40u, UINT64_C(0xf5e413f98d5eaf18)},
            {-5.0, 51u, 37u, UINT64_C(0x12258e75239e1314)},
            {5.0, 51u, 37u, UINT64_C(0x2a83b310144f5618)},
            {10.0, 53u, 40u, UINT64_C(0x865ffd1d1051f361)},
            {35.0, 58u, 54u, UINT64_C(0x4797f0ba6ea767c9)},
            {90.0, 48u, 48u, UINT64_C(0x6ede03cb4f880c22)}};
        size_t i;
        make_pattern(src, 48u, 32u, 0);
        for (i = 0; i < 7u; ++i) {
            CHECK(qwimg_view_init(&sv, src, 48u, 32u, 1u, QWI_TYPE_U8,
                                QWI_ALPHA_NONE, 0u) == QWI_OK &&
                      qwimg_view_init(&dv, dst, rc[i].ow, rc[i].oh, 1u,
                                    QWI_TYPE_U8, QWI_ALPHA_NONE, 0u) == QWI_OK,
                  "rotation vector views");
            qwimg_scan_rotate_params_init(&rp);
            rp.angle_degrees = -rc[i].old_angle;
            rp.coordinates = QWI_SCAN_COORDS_PIXEL_INDEX;
            rp.fill_value = 255u;
            CHECK(qwimg_scan_rotate_u8(&sv, &dv, &rp, NULL, &diag) == QWI_OK,
                  "rotation old-angle vector");
            CHECK(fnv1a64(dst, (size_t)rc[i].ow * rc[i].oh) == rc[i].hash,
                  "rotation old-angle bytes");
        }
    }
}

int main(void) {
    test_defaults_and_workspace();
    test_flatten_vectors();
    test_rotate_vectors();
    test_rotate_modes_and_errors();
    test_perspective_vectors();
    test_perspective_modes_errors();
    test_column_vectors_and_errors();
    test_cancel_and_alloc();
    test_flatten_errors();
    test_d8_followup();
    return test_summary("imgproc_scan_test");
}
