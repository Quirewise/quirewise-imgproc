/* Core contract tests: views, diagnostics, budgets, workspace, allocator,
 * cancellation, failure atomicity, F32 finiteness and unsupported combos. */

#include "test_util.h"

typedef struct CancelState {
    int calls;
    int cancel_on_call;
} CancelState;

static int cancel_cb(void *ctx) {
    CancelState *s = (CancelState *)ctx;
    s->calls++;
    if (s->cancel_on_call > 0 && s->calls >= s->cancel_on_call) return 1;
    return 0;
}

typedef struct AllocState {
    int allocs;
    int frees;
    int fail;
} AllocState;

static void *test_alloc(void *user, size_t bytes) {
    AllocState *s = (AllocState *)user;
    s->allocs++;
    if (s->fail) return NULL;
    return malloc(bytes);
}

static void test_free(void *user, void *ptr) {
    AllocState *s = (AllocState *)user;
    s->frees++;
    free(ptr);
}

static void test_version_and_names(void) {
    CHECK(qwimg_version_number() == 100u, "version number 0.1.0");
    CHECK(strcmp(qwimg_version_string(), "0.1.0") == 0, "version string");
    CHECK(qwimg_abi_version() == 1u, "abi 1");
    CHECK(strcmp(qwimg_status_name(QWI_OK), "OK") == 0, "status OK");
    CHECK(strcmp(qwimg_status_name(QWI_ERR_CANCELLED), "CANCELLED") == 0,
          "status CANCELLED");
    CHECK(strcmp(qwimg_status_name(QWI_ERR_WORKSPACE), "WORKSPACE") == 0,
          "status WORKSPACE");
    CHECK(strcmp(qwimg_status_name((QwiStatus)-999), "UNKNOWN") == 0,
          "unknown status");
    CHECK(strcmp(qwimg_operation_name(QWI_OP_CLAHE), "CLAHE") == 0,
          "operation name");
    CHECK(strcmp(qwimg_diagnostic_code_name(QWI_DIAG_BUDGET), "BUDGET") == 0,
          "diag code name");
    CHECK(qwimg_type_size(QWI_TYPE_U8) == 1u &&
              qwimg_type_size(QWI_TYPE_U16) == 2u &&
              qwimg_type_size(QWI_TYPE_F32) == 4u,
          "type sizes");
    CHECK(qwimg_channels_for_alpha(4u, QWI_ALPHA_STRAIGHT) == 4u &&
              qwimg_channels_for_alpha(4u, QWI_ALPHA_NONE) == 0u &&
              qwimg_channels_for_alpha(3u, QWI_ALPHA_PREMULTIPLIED) == 0u,
          "alpha mode consistency helper");
}

static void test_views(void) {
    uint8_t buf[64];
    uint16_t buf16[32];
    QwiView v;
    QwiView sub;
    QwiView bad;
    memset(buf, 0x5A, sizeof(buf));
    memset(buf16, 0, sizeof(buf16));
    CHECK(qwimg_view_init(&v, buf, 4u, 2u, 4u, QWI_TYPE_U8, QWI_ALPHA_STRAIGHT,
                        0u) == QWI_OK,
          "view init tight RGBA");
    CHECK(v.stride == 16u && v.size == 32u && qwimg_view_is_valid(&v) == 1,
          "tight stride/size");
    CHECK(qwimg_view_init(&v, buf, 4u, 2u, 4u, QWI_TYPE_U8, QWI_ALPHA_STRAIGHT,
                        20u) == QWI_OK &&
              v.size == 40u,
          "view init padded stride");
    CHECK(qwimg_view_init(&v, buf, 4u, 2u, 4u, QWI_TYPE_U8, QWI_ALPHA_STRAIGHT,
                        15u) == QWI_ERR_INVALID_ARGUMENT,
          "stride smaller than row rejected");
    CHECK(qwimg_view_init(&v, buf, 4u, 2u, 2u, QWI_TYPE_U8, QWI_ALPHA_NONE,
                        0u) == QWI_ERR_INVALID_ARGUMENT,
          "2 channels rejected");
    CHECK(qwimg_view_init(&v, buf, 4u, 2u, 4u, QWI_TYPE_U8, QWI_ALPHA_NONE,
                        0u) == QWI_ERR_INVALID_ARGUMENT,
          "RGBA requires alpha mode");
    CHECK(qwimg_view_init(&v, buf, 4u, 2u, 3u, QWI_TYPE_U8, QWI_ALPHA_STRAIGHT,
                        0u) == QWI_ERR_INVALID_ARGUMENT,
          "RGB rejects alpha mode");
    CHECK(qwimg_view_init(&v, buf, 0u, 2u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE,
                        0u) == QWI_ERR_INVALID_ARGUMENT,
          "zero width rejected");
    CHECK(qwimg_view_init(&v, buf, 32769u, 1u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE,
                        0u) == QWI_ERR_INVALID_ARGUMENT,
          "dimension over max rejected");
    CHECK(qwimg_view_init(&v, buf, 4u, 2u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE,
                        SIZE_MAX) == QWI_ERR_OVERFLOW,
          "overflowing stride rejected");
    CHECK(qwimg_view_init(&v, buf, 4u, 2u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE,
                        8u) == QWI_OK,
          "gray view");
    v.size -= 1u;
    CHECK(qwimg_view_is_valid(&v) == 0, "size mismatch invalid");
    CHECK(qwimg_view_subview(&v, 1u, 0u, 2u, 2u, &sub) ==
              QWI_ERR_INVALID_ARGUMENT,
          "subview on invalid base rejected");
    CHECK(qwimg_view_init(&v, buf, 4u, 2u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE,
                        8u) == QWI_OK,
          "gray view again");
    CHECK(qwimg_view_subview(&v, 1u, 1u, 2u, 1u, &sub) == QWI_OK,
          "subview ok");
    CHECK(sub.data == (void *)(buf + 8 + 1) && sub.stride == 8u &&
              sub.size == 8u && sub.width == 2u && sub.height == 1u,
          "subview geometry");
    CHECK(qwimg_view_subview(&v, 3u, 1u, 2u, 1u, &sub) ==
              QWI_ERR_INVALID_ARGUMENT,
          "subview out of bounds");
    CHECK(qwimg_view_init(&v, buf16, 4u, 2u, 4u, QWI_TYPE_U16,
                        QWI_ALPHA_PREMULTIPLIED, 0u) == QWI_OK &&
              v.stride == 32u && v.size == 64u,
          "U16 RGBA view");
    CHECK(qwimg_rect_is_valid(NULL, 4u, 4u) == 0, "NULL rect invalid");
    {
        QwiRect r = {1u, 1u, 2u, 2u};
        CHECK(qwimg_rect_is_valid(&r, 4u, 4u) == 1, "rect valid");
        r.x = 3u;
        CHECK(qwimg_rect_is_valid(&r, 4u, 4u) == 0, "rect overflow invalid");
    }
    memset(&bad, 0, sizeof(bad));
    bad.data = buf;
    bad.width = 1u;
    bad.height = 1u;
    bad.channels = 1u;
    bad.type = (QwiSampleType)99;
    bad.alpha = QWI_ALPHA_NONE;
    CHECK(qwimg_view_is_valid(&bad) == 0, "unknown sample type invalid");
    CHECK(qwimg_view_subview(NULL, 0u, 0u, 1u, 1u, &sub) ==
              QWI_ERR_INVALID_ARGUMENT,
          "NULL base subview rejected");
}

static void test_budget_workspace_allocator_and_cancel(void) {
    uint8_t src_data[64];
    uint8_t dst_data[64];
    uint8_t dst_copy[64];
    QwiView src;
    QwiView dst;
    QwiView mask;
    uint8_t mask_data[16];
    QwiOptions opts;
    QwiDiagnostic diag;
    QwiBoxParams bp;
    size_t need = 0;
    CancelState cs;
    AllocState as;
    QwiMedianParams median;
    double tiny_ws[1];
    int i;
    for (i = 0; i < 64; ++i) src_data[i] = (uint8_t)(i * 3u + 1u);
    memset(dst_data, 0xA5, sizeof(dst_data));
    memset(mask_data, 0xFF, sizeof(mask_data));
    CHECK(qwimg_view_init(&src, src_data, 4u, 4u, 1u, QWI_TYPE_U8,
                        QWI_ALPHA_NONE, 0u) == QWI_OK,
          "src view");
    CHECK(qwimg_view_init(&dst, dst_data, 4u, 4u, 1u, QWI_TYPE_U8,
                        QWI_ALPHA_NONE, 0u) == QWI_OK,
          "dst view");
    CHECK(qwimg_view_init(&mask, mask_data, 4u, 4u, 1u, QWI_TYPE_U8,
                        QWI_ALPHA_NONE, 0u) == QWI_OK,
          "mask view");
    qwimg_options_init(&opts);
    qwimg_diagnostic_init(&diag);
    bp.radius_x = 1u;
    bp.radius_y = 1u;
    bp.border = QWI_BORDER_CLAMP;
    memcpy(dst_copy, dst_data, sizeof(dst_data));
    opts.max_pixels = 8u;
    CHECK(qwimg_filter_box(&src, &dst, &bp, &opts, &diag) ==
              QWI_ERR_RESOURCE_LIMIT,
          "pixel budget refused");
    CHECK(diag.code == QWI_DIAG_BUDGET, "pixel budget diagnostic");
    CHECK(memcmp(dst_data, dst_copy, sizeof(dst_data)) == 0,
          "budget failure leaves dst untouched");
    qwimg_options_init(&opts);
    opts.max_bytes = 8u;
    CHECK(qwimg_filter_box(&src, &dst, &bp, &opts, &diag) ==
              QWI_ERR_RESOURCE_LIMIT,
          "byte budget refused");
    CHECK(memcmp(dst_data, dst_copy, sizeof(dst_data)) == 0,
          "byte budget leaves dst untouched");
    qwimg_options_init(&opts);
    median.radius = 1u;
    median.border = QWI_BORDER_CLAMP;
    CHECK(qwimg_workspace_required(QWI_OP_MEDIAN, &src, &dst, &median, &need) ==
              QWI_OK,
          "median workspace query");
    CHECK(need == 9u * sizeof(double), "median workspace exact");
    opts.workspace = tiny_ws;
    opts.workspace_bytes = 8u;
    CHECK(qwimg_filter_median(&src, &dst, &median, &opts, &diag) ==
              QWI_ERR_WORKSPACE,
          "too-small caller workspace rejected");
    CHECK(diag.code == QWI_DIAG_WORKSPACE &&
              diag.required_bytes == 9u * sizeof(double),
          "workspace diagnostic exact");
    CHECK(memcmp(dst_data, dst_copy, sizeof(dst_data)) == 0,
          "workspace failure leaves dst untouched");
    qwimg_options_init(&opts);
    opts.max_workspace_bytes = 16u;
    CHECK(qwimg_filter_median(&src, &dst, &median, &opts, &diag) ==
              QWI_ERR_RESOURCE_LIMIT,
          "workspace budget refused");
    CHECK(memcmp(dst_data, dst_copy, sizeof(dst_data)) == 0,
          "workspace budget leaves dst untouched");
    /* Caller workspace path: 8-byte aligned buffer, enough bytes. */
    {
        double ws[9];
        qwimg_options_init(&opts);
        opts.workspace = ws;
        opts.workspace_bytes = sizeof(ws);
        CHECK(qwimg_filter_median(&src, &dst, &median, &opts, &diag) == QWI_OK,
              "median with caller workspace");
    }
    /* Allocator path and failure. */
    memset(&as, 0, sizeof(as));
    qwimg_options_init(&opts);
    opts.allocator.struct_size = sizeof(QwiAllocator);
    opts.allocator.alloc = test_alloc;
    opts.allocator.free_fn = test_free;
    opts.allocator.user = &as;
    memset(dst_data, 0xA5, sizeof(dst_data));
    memcpy(dst_copy, dst_data, sizeof(dst_data));
    CHECK(qwimg_filter_median(&src, &dst, &median, &opts, &diag) == QWI_OK,
          "median with custom allocator");
    CHECK(as.allocs == 1 && as.frees == 1, "scratch allocation balanced");
    memcpy(dst_copy, dst_data, sizeof(dst_data));
    as.fail = 1;
    as.allocs = 0;
    as.frees = 0;
    CHECK(qwimg_filter_median(&src, &dst, &median, &opts, &diag) ==
              QWI_ERR_OUT_OF_MEMORY,
          "allocator failure surfaces OUT_OF_MEMORY");
    CHECK(diag.code == QWI_DIAG_ALLOC, "allocation diagnostic");
    CHECK(memcmp(dst_data, dst_copy, sizeof(dst_data)) == 0,
          "allocation failure leaves dst untouched");
    CHECK(as.allocs == 1 && as.frees == 0, "failed allocation not freed");
    /* Overlap rejection. */
    qwimg_options_init(&opts);
    CHECK(qwimg_filter_box(&src, &src, &bp, &opts, &diag) == QWI_ERR_ALIAS,
          "overlap rejected");
    CHECK(diag.code == QWI_DIAG_ALIAS, "alias diagnostic");
    /* Pre-start cancellation: always cancelled -> untouched. */
    cs.calls = 0;
    cs.cancel_on_call = 1;
    qwimg_options_init(&opts);
    opts.cancel = cancel_cb;
    opts.cancel_context = &cs;
    memset(dst_data, 0xA5, sizeof(dst_data));
    memcpy(dst_copy, dst_data, sizeof(dst_data));
    CHECK(qwimg_filter_box(&src, &dst, &bp, &opts, &diag) == QWI_ERR_CANCELLED,
          "preflight cancel returns CANCELLED");
    CHECK(diag.code == QWI_DIAG_CANCELLED, "cancel diagnostic");
    CHECK(memcmp(dst_data, dst_copy, sizeof(dst_data)) == 0,
          "pre-start cancel leaves dst untouched");
    /* Cancel after processing began: rows already written -> dst zeroed. */
    cs.calls = 0;
    cs.cancel_on_call = 3; /* preflight, row0, row1(cancel) */
    qwimg_options_init(&opts);
    opts.cancel = cancel_cb;
    opts.cancel_context = &cs;
    CHECK(qwimg_filter_box(&src, &dst, &bp, &opts, &diag) == QWI_ERR_CANCELLED,
          "mid-run cancel returns CANCELLED");
    for (i = 0; i < 16; ++i) {
        CHECK(dst_data[i] == 0u, "mid-run cancel zeroes destination");
    }
    /* Retry after cancel succeeds. */
    qwimg_options_init(&opts);
    cs.calls = 0;
    cs.cancel_on_call = 0;
    CHECK(qwimg_filter_box(&src, &dst, &bp, &opts, &diag) == QWI_OK,
          "retry after cancel succeeds");
    CHECK(diag.status == QWI_OK && diag.code == QWI_DIAG_NONE,
          "success diagnostic");
    /* Masked composite workspace query for U8. */
    {
        QwiMaskCompositeParams mpar;
        mpar.x = 0;
        mpar.y = 0;
        mpar.opacity = 255u;
        mpar.mask = &mask;
        CHECK(qwimg_workspace_required(QWI_OP_COMPOSITE_MASKED, &src, &dst,
                                     &mpar, &need) == QWI_OK &&
                  need == 64u,
              "masked composite workspace");
    }
    qwimg_options_init(NULL);
    (void)bp;
}

static void test_finiteness_and_unsupported(void) {
    uint8_t u16_data[8];
    uint8_t dst16[8];
    uint8_t f32_data[16];
    uint8_t f32_dst[16];
    uint8_t f32_before[16];
    QwiView src;
    QwiView dst;
    QwiScaleParams sp;
    QwiBoxParams bp;
    QwiThresholdParams tp;
    QwiCompositeParams cp;
    QwiDiagnostic diag;
    float *f;
    uint16_t *w;
    qwimg_diagnostic_init(&diag);
    w = (uint16_t *)(void *)u16_data;
    w[0] = 1; w[1] = 2; w[2] = 3; w[3] = 4;
    memset(dst16, 0xCC, sizeof(dst16));
    CHECK(qwimg_view_init(&src, u16_data, 2u, 2u, 1u, QWI_TYPE_U16,
                        QWI_ALPHA_NONE, 0u) == QWI_OK &&
              qwimg_view_init(&dst, dst16, 2u, 2u, 1u, QWI_TYPE_U16,
                            QWI_ALPHA_NONE, 0u) == QWI_OK,
          "u16 views");
    sp.mode = QWI_SAMPLE_AREA;
    sp.edge = QWI_EDGE_CLAMP;
    CHECK(qwimg_scale(&src, &dst, &sp, NULL, &diag) == QWI_ERR_UNSUPPORTED,
          "U16 AREA unsupported");
    CHECK(diag.code == QWI_DIAG_UNSUPPORTED, "U16 AREA diagnostic");
    {
        int i;
        for (i = 0; i < 8; ++i) CHECK(dst16[i] == 0xCCu, "U16 untouched");
    }
    f = (float *)(void *)f32_data;
    f[0] = 0.1f; f[1] = 0.2f; f[2] = 0.3f; f[3] = 0.4f;
    memset(f32_dst, 0xA5, sizeof(f32_dst));
    CHECK(qwimg_view_init(&src, f32_data, 2u, 2u, 1u, QWI_TYPE_F32,
                        QWI_ALPHA_NONE, 0u) == QWI_OK &&
              qwimg_view_init(&dst, f32_dst, 2u, 2u, 1u, QWI_TYPE_F32,
                            QWI_ALPHA_NONE, 0u) == QWI_OK,
          "f32 views");
    memcpy(f32_before, f32_dst, sizeof(f32_dst));
    bp.radius_x = 1u;
    bp.radius_y = 1u;
    bp.border = QWI_BORDER_CLAMP;
    f[1] = NAN;
    CHECK(qwimg_filter_box(&src, &dst, &bp, NULL, &diag) == QWI_ERR_NONFINITE,
          "NaN input rejected");
    CHECK(diag.code == QWI_DIAG_NONFINITE, "NaN diagnostic");
    CHECK(memcmp(f32_dst, f32_before, sizeof(f32_dst)) == 0,
          "NaN failure leaves dst untouched");
    f[1] = INFINITY;
    CHECK(qwimg_filter_box(&src, &dst, &bp, NULL, &diag) == QWI_ERR_NONFINITE,
          "Inf input rejected");
    f[1] = 0.2f;
    tp.mode = QWI_THRESHOLD_FIXED;
    tp.threshold = 0.15;
    tp.radius = 0u;
    tp.offset = 0.0;
    tp.mode = QWI_THRESHOLD_OTSU;
    tp.threshold = 0.0;
    tp.radius = 0u;
    tp.offset = 0.0;
    CHECK(qwimg_threshold(&src, &dst, &tp, NULL, &diag) == QWI_OK,
          "F32 Otsu supported");
    CHECK(qwimg_enhance_equalize(&src, &dst, NULL, &diag) == QWI_ERR_UNSUPPORTED,
          "F32 equalize unsupported");
    /* Premultiplied RGBA illumination unsupported. */
    {
        uint8_t rgba_src[16];
        uint8_t rgba_dst[16];
        QwiView ps, pd;
        QwiIlluminationParams ip;
        memset(rgba_src, 0, sizeof(rgba_src));
        memset(rgba_dst, 0, sizeof(rgba_dst));
        CHECK(qwimg_view_init(&ps, rgba_src, 2u, 2u, 4u, QWI_TYPE_U8,
                            QWI_ALPHA_PREMULTIPLIED, 0u) == QWI_OK,
              "premul view");
        CHECK(qwimg_view_init(&pd, rgba_dst, 2u, 2u, 4u, QWI_TYPE_U8,
                            QWI_ALPHA_PREMULTIPLIED, 0u) == QWI_OK,
              "premul view 2");
        ip.radius = 1u;
        ip.target = 0.5;
        qwimg_diagnostic_init(&diag);
        CHECK(qwimg_enhance_illumination(&ps, &pd, &ip, NULL, &diag) ==
                  QWI_ERR_UNSUPPORTED,
              "premultiplied illumination unsupported");
    }
    (void)cp;
    (void)tp;
}

int main(void) {
    test_version_and_names();
    test_views();
    test_budget_workspace_allocator_and_cancel();
    test_finiteness_and_unsupported();
    return test_summary("core_test");
}
