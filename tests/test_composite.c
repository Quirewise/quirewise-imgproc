/* Compositing tests: U8 Pixel delegation, U16/F32 normalized formulas,
 * masked/feathered overlays, region replacement, alpha/premul preservation. */

#include "test_util.h"

#include <quirewise/pixel/pixel.h>

static void mk(QwiView *v, void *data, uint32_t w, uint32_t h, uint32_t ch,
               QwiSampleType type, QwiAlphaMode a) {
    CHECK(qwimg_view_init(v, data, w, h, ch, type, a, 0u) == QWI_OK,
          "view init");
}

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

static void test_u8_over_delegation(void) {
    uint8_t src[16] = {200, 100, 50, 255, 10, 20, 30, 128,
                       40, 50, 60, 0, 70, 80, 90, 64};
    uint8_t dst[16] = {0, 0, 0, 255, 100, 100, 100, 255,
                       200, 200, 200, 255, 50, 50, 50, 255};
    uint8_t got[16];
    uint8_t ref[16];
    uint8_t rgb_src[12] = {200, 100, 50, 10, 20, 30, 40, 50, 60, 70, 80, 90};
    uint8_t rgb_dst[27];
    uint8_t rgb_got[27];
    uint8_t rgb_ref[27];
    uint8_t prem_src[16] = {100, 50, 25, 200, 10, 20, 30, 128,
                            40, 50, 60, 0, 70, 80, 90, 64};
    uint8_t prem_dst[16];
    uint8_t prem_got[16];
    uint8_t prem_ref[16];
    QwiView vs, vd;
    QwiCompositeParams cp;
    QwiDiagnostic diag;
    QwPixelImage simg, dimg;
    QwPixelCompositeOptions po;
    int i;
    qwimg_diagnostic_init(&diag);
    memcpy(got, dst, sizeof(dst));
    mk(&vs, src, 2u, 2u, 4u, QWI_TYPE_U8, QWI_ALPHA_STRAIGHT);
    mk(&vd, got, 2u, 2u, 4u, QWI_TYPE_U8, QWI_ALPHA_STRAIGHT);
    cp.x = 0; cp.y = 0; cp.opacity = 255u;
    CHECK(qwimg_composite_over(&vs, &vd, &cp, NULL, &diag) == QWI_OK,
          "U8 RGBA over");
    memset(&simg, 0, sizeof(simg));
    memset(&dimg, 0, sizeof(dimg));
    simg.pixels = src; simg.stride = 8u; simg.size = 16u;
    simg.width = 2u; simg.height = 2u; simg.format = QW_PIXEL_RGBA32;
    dimg.pixels = ref; dimg.stride = 8u; dimg.size = 16u;
    dimg.width = 2u; dimg.height = 2u; dimg.format = QW_PIXEL_RGBA32;
    memcpy(ref, dst, sizeof(ref));
    memset(&po, 0, sizeof(po));
    po.struct_size = sizeof(po);
    po.opacity = 255u;
    CHECK(qwpixel_composite(&dimg, &simg, 0, 0, &po) == QW_PIXEL_OK,
          "Pixel composite reference");
    CHECK(memcmp(got, ref, 16u) == 0, "U8 over equals Pixel composite");
    /* Hand vector: opaque source replaces, transparent source leaves dst. */
    CHECK(got[0] == 200u && got[1] == 100u && got[2] == 50u && got[3] == 255u,
          "opaque source over writes source");
    CHECK(got[8] == 200u && got[9] == 200u && got[10] == 200u &&
              got[11] == 255u,
          "alpha-zero source leaves destination");
    /* RGB source over RGB destination at clipped offset. */
    for (i = 0; i < 27; ++i) rgb_dst[i] = (uint8_t)(i * 3u);
    memcpy(rgb_got, rgb_dst, sizeof(rgb_got));
    mk(&vs, rgb_src, 2u, 2u, 3u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    mk(&vd, rgb_got, 3u, 3u, 3u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    cp.x = 2; cp.y = 2; cp.opacity = 255u;
    CHECK(qwimg_composite_over(&vs, &vd, &cp, NULL, &diag) == QWI_OK,
          "U8 RGB over clipped");
    memset(&simg, 0, sizeof(simg));
    memset(&dimg, 0, sizeof(dimg));
    simg.pixels = rgb_src; simg.stride = 6u; simg.size = 12u;
    simg.width = 2u; simg.height = 2u; simg.format = QW_PIXEL_RGB24;
    dimg.pixels = rgb_ref; dimg.stride = 9u; dimg.size = 27u;
    dimg.width = 3u; dimg.height = 3u; dimg.format = QW_PIXEL_RGB24;
    memcpy(rgb_ref, rgb_dst, sizeof(rgb_ref));
    CHECK(qwpixel_composite(&dimg, &simg, 2, 2, &po) == QW_PIXEL_OK,
          "Pixel RGB composite reference");
    CHECK(memcmp(rgb_got, rgb_ref, 27u) == 0,
          "clipped RGB over equals Pixel");
    CHECK(rgb_got[0] == rgb_dst[0] && rgb_got[8] == rgb_dst[8],
          "unselected RGB pixels unchanged");
    /* RGBA premultiplied over with a non-default opacity. */
    for (i = 0; i < 16; ++i) prem_dst[i] = (uint8_t)(255u - i * 7u);
    memcpy(prem_got, prem_dst, sizeof(prem_got));
    mk(&vs, prem_src, 2u, 2u, 4u, QWI_TYPE_U8, QWI_ALPHA_PREMULTIPLIED);
    mk(&vd, prem_got, 2u, 2u, 4u, QWI_TYPE_U8, QWI_ALPHA_PREMULTIPLIED);
    cp.x = 0; cp.y = 0; cp.opacity = 200u;
    CHECK(qwimg_composite_over(&vs, &vd, &cp, NULL, &diag) == QWI_OK,
          "U8 premul over");
    memset(&simg, 0, sizeof(simg));
    memset(&dimg, 0, sizeof(dimg));
    simg.pixels = prem_src; simg.stride = 8u; simg.size = 16u;
    simg.width = 2u; simg.height = 2u; simg.format = QW_PIXEL_RGBA32_PREMUL;
    dimg.pixels = prem_ref; dimg.stride = 8u; dimg.size = 16u;
    dimg.width = 2u; dimg.height = 2u; dimg.format = QW_PIXEL_RGBA32_PREMUL;
    memcpy(prem_ref, prem_dst, sizeof(prem_ref));
    po.opacity = 200u;
    CHECK(qwpixel_composite(&dimg, &simg, 0, 0, &po) == QW_PIXEL_OK,
          "Pixel premul composite reference");
    CHECK(memcmp(prem_got, prem_ref, 16u) == 0,
          "U8 premul over equals Pixel");
    /* Opacity 0 is fully transparent and does not call/alter dst. */
    memcpy(ref, got, 16u);
    cp.opacity = 0u;
    CHECK(qwimg_composite_over(&vs, &vd, &cp, NULL, &diag) == QWI_OK,
          "opacity zero returns OK");
    CHECK(memcmp(got, ref, 16u) == 0, "opacity zero leaves dst unchanged");
}

static void test_masked_and_feather_u8(void) {
    uint8_t s_gray[1] = {200};
    uint8_t d_gray[1] = {100};
    uint8_t m0[1] = {0};
    uint8_t m128[1] = {128};
    uint8_t m255[1] = {255};
    uint8_t s_rgba[4] = {200, 100, 50, 128};
    uint8_t d_rgba[4] = {20, 40, 60, 255};
    uint8_t got[4];
    uint8_t fe_src[16];
    uint8_t fe_dst[16];
    uint8_t fe6_src[6];
    uint8_t fe6_dst[6];
    QwiView vs, vd, vm;
    QwiMaskCompositeParams mp;
    QwiFeatherCompositeParams fp;
    QwiDiagnostic diag;
    size_t need = 0;
    int i;
    qwimg_diagnostic_init(&diag);
    mk(&vs, s_gray, 1u, 1u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    mk(&vd, d_gray, 1u, 1u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    mk(&vm, m128, 1u, 1u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    mp.x = 0; mp.y = 0; mp.opacity = 255u; mp.mask = &vm;
    CHECK(qwimg_workspace_required(QWI_OP_COMPOSITE_MASKED, &vs, &vd, &mp,
                                 &need) == QWI_OK && need == 4u,
          "masked U8 workspace query");
    CHECK(qwimg_composite_masked(&vs, &vd, &mp, NULL, &diag) == QWI_OK,
          "masked gray U8");
    CHECK(d_gray[0] == 150u, "masked gray hand value 150");
    d_gray[0] = 100u;
    mk(&vm, m0, 1u, 1u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    CHECK(qwimg_composite_masked(&vs, &vd, &mp, NULL, &diag) == QWI_OK,
          "masked gray mask 0");
    CHECK(d_gray[0] == 100u, "mask 0 leaves dst unchanged");
    mk(&vm, m255, 1u, 1u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    CHECK(qwimg_composite_masked(&vs, &vd, &mp, NULL, &diag) == QWI_OK,
          "masked gray mask 255");
    CHECK(d_gray[0] == 200u, "mask 255 replaces");
    /* Straight RGBA masked: effective alpha round(128*128/255)=64;
       expected Pixel over opaque dst = (65,55,57,255). */
    memcpy(got, d_rgba, 4u);
    mk(&vs, s_rgba, 1u, 1u, 4u, QWI_TYPE_U8, QWI_ALPHA_STRAIGHT);
    mk(&vd, got, 1u, 1u, 4u, QWI_TYPE_U8, QWI_ALPHA_STRAIGHT);
    mk(&vm, m128, 1u, 1u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    mp.opacity = 255u; mp.mask = &vm;
    CHECK(qwimg_composite_masked(&vs, &vd, &mp, NULL, &diag) == QWI_OK,
          "masked RGBA straight");
    CHECK(got[0] == 65u && got[1] == 55u && got[2] == 57u && got[3] == 255u,
          "masked RGBA hand values");
    /* Feather margin 1 on a 4x4 flat source over zero destination: edge
       samples remain zero; inner 2x2 becomes the source. */
    for (i = 0; i < 16; ++i) {
        fe_src[i] = 200u;
        fe_dst[i] = 0u;
    }
    mk(&vs, fe_src, 4u, 4u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    mk(&vd, fe_dst, 4u, 4u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    fp.x = 0; fp.y = 0; fp.opacity = 255u;
    fp.left = 1u; fp.top = 1u; fp.right = 1u; fp.bottom = 1u;
    CHECK(qwimg_workspace_required(QWI_OP_COMPOSITE_FEATHER, &vs, &vd, &fp,
                                 &need) == QWI_OK && need == 16u * 4u,
          "feather U8 workspace query");
    CHECK(qwimg_composite_feather(&vs, &vd, &fp, NULL, &diag) == QWI_OK,
          "feather U8");
    for (i = 0; i < 16; ++i) {
        int x = i % 4;
        int y = i / 4;
        int inner = (x == 1 || x == 2) && (y == 1 || y == 2);
        CHECK(fe_dst[i] == (inner ? 200u : 0u), "feather margin 1 values");
    }
    /* Feather with margin 2: 1D ramp [0, 0.5, 1, 1, 0.5, 0]. */
    for (i = 0; i < 6; ++i) {
        fe6_src[i] = 255u;
        fe6_dst[i] = 0u;
    }
    mk(&vs, fe6_src, 6u, 1u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    mk(&vd, fe6_dst, 6u, 1u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    fp.left = 2u; fp.right = 2u; fp.top = 0u; fp.bottom = 0u;
    CHECK(qwimg_composite_feather(&vs, &vd, &fp, NULL, &diag) == QWI_OK,
          "feather margin 2");
    {
        const uint8_t exp[6] = {0, 128, 255, 255, 128, 0};
        CHECK(memcmp(fe6_dst, exp, 6u) == 0, "feather ramp hand values");
    }
    /* Mask must be single channel, same size, and non-overlapping. */
    mk(&vm, m128, 2u, 1u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    mp.mask = &vm;
    mk(&vs, s_gray, 1u, 1u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    mk(&vd, d_gray, 1u, 1u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    CHECK(qwimg_composite_masked(&vs, &vd, &mp, NULL, &diag) ==
              QWI_ERR_INVALID_ARGUMENT,
          "mask dimension mismatch rejected");
}

static void test_generic_u16_f32_and_region(void) {
    uint16_t s16[4] = {65535, 0, 0, 32768};
    uint16_t d16[4] = {0, 0, 65535, 65535};
    uint16_t rgb_s16[3] = {65535, 65535, 65535};
    uint16_t rgb_d16[3] = {0, 0, 0};
    uint16_t mask16v[1] = {32768};
    uint16_t mask_dst[1] = {0};
    uint16_t feather_s16[6], feather_d16[6];
    float sf[4] = {1.0f, 0.0f, 0.0f, 0.5f};
    float df[4] = {0.0f, 0.0f, 1.0f, 1.0f};
    float prem_sf[4] = {0.25f, 0.0f, 0.0f, 0.5f};
    float prem_df[4] = {0.0f, 0.0f, 0.5f, 1.0f};
    float noalpha_sf[1] = {1.0f};
    float noalpha_df[1] = {0.0f};
    float ffe_sf[6], ffe_df[6];
    QwiView vs, vd, vm;
    QwiCompositeParams cp;
    QwiMaskCompositeParams mp;
    QwiFeatherCompositeParams fp;
    QwiDiagnostic diag;
    CancelState cs;
    QwiOptions opts;
    size_t need = 0;
    int i;
    qwimg_diagnostic_init(&diag);
    cp.x = 0; cp.y = 0; cp.opacity = 255u;
    mk(&vs, s16, 1u, 1u, 4u, QWI_TYPE_U16, QWI_ALPHA_STRAIGHT);
    mk(&vd, d16, 1u, 1u, 4u, QWI_TYPE_U16, QWI_ALPHA_STRAIGHT);
    CHECK(qwimg_composite_over(&vs, &vd, &cp, NULL, &diag) == QWI_OK,
          "U16 straight over");
    CHECK(d16[0] == 32768u && d16[1] == 0u && d16[2] == 32767u &&
              d16[3] == 65535u,
          "U16 straight over hand values");
    mk(&vs, rgb_s16, 1u, 1u, 3u, QWI_TYPE_U16, QWI_ALPHA_NONE);
    mk(&vd, rgb_d16, 1u, 1u, 3u, QWI_TYPE_U16, QWI_ALPHA_NONE);
    cp.opacity = 128u;
    CHECK(qwimg_composite_over(&vs, &vd, &cp, NULL, &diag) == QWI_OK,
          "U16 RGB opacity 128");
    CHECK(rgb_d16[0] == 32896u && rgb_d16[1] == 32896u &&
              rgb_d16[2] == 32896u,
          "U16 opacity blend hand values");
    mk(&vs, sf, 1u, 1u, 4u, QWI_TYPE_F32, QWI_ALPHA_STRAIGHT);
    mk(&vd, df, 1u, 1u, 4u, QWI_TYPE_F32, QWI_ALPHA_STRAIGHT);
    cp.opacity = 255u;
    CHECK(qwimg_composite_over(&vs, &vd, &cp, NULL, &diag) == QWI_OK,
          "F32 straight over");
    CHECK(close_enough((double)df[0], 0.5, 1e-6) &&
              close_enough((double)df[1], 0.0, 1e-6) &&
              close_enough((double)df[2], 0.5, 1e-6) &&
              close_enough((double)df[3], 1.0, 1e-6),
          "F32 straight over hand values");
    mk(&vs, prem_sf, 1u, 1u, 4u, QWI_TYPE_F32, QWI_ALPHA_PREMULTIPLIED);
    mk(&vd, prem_df, 1u, 1u, 4u, QWI_TYPE_F32, QWI_ALPHA_PREMULTIPLIED);
    CHECK(qwimg_composite_over(&vs, &vd, &cp, NULL, &diag) == QWI_OK,
          "F32 premul over");
    CHECK(close_enough((double)prem_df[0], 0.25, 1e-6) &&
              close_enough((double)prem_df[1], 0.0, 1e-6) &&
              close_enough((double)prem_df[2], 0.25, 1e-6) &&
              close_enough((double)prem_df[3], 1.0, 1e-6),
          "F32 premul over hand values");
    mk(&vs, noalpha_sf, 1u, 1u, 1u, QWI_TYPE_F32, QWI_ALPHA_NONE);
    mk(&vd, noalpha_df, 1u, 1u, 1u, QWI_TYPE_F32, QWI_ALPHA_NONE);
    cp.opacity = 128u;
    CHECK(qwimg_composite_over(&vs, &vd, &cp, NULL, &diag) == QWI_OK,
          "F32 no-alpha opacity");
    CHECK(close_enough((double)noalpha_df[0], 128.0 / 255.0, 1e-6),
          "F32 opacity hand value");
    /* U16 masked hand value: 65535 * 32768/65535 = 32768. */
    {
        uint16_t one16[1] = {65535};
        mk(&vs, one16, 1u, 1u, 1u, QWI_TYPE_U16, QWI_ALPHA_NONE);
    }
    mk(&vd, mask_dst, 1u, 1u, 1u, QWI_TYPE_U16, QWI_ALPHA_NONE);
    mk(&vm, mask16v, 1u, 1u, 1u, QWI_TYPE_U16, QWI_ALPHA_NONE);
    cp.x = 0; cp.y = 0; cp.opacity = 255u;
    mp.x = 0; mp.y = 0; mp.opacity = 255u; mp.mask = &vm;
    CHECK(qwimg_workspace_required(QWI_OP_COMPOSITE_MASKED, &vs, &vd, &mp,
                                 &need) == QWI_OK && need == 0u,
          "workspace query accepts U16 masked");
    CHECK(qwimg_composite_masked(&vs, &vd, &mp, NULL, &diag) == QWI_OK,
          "U16 masked");
    CHECK(mask_dst[0] == 32768u, "U16 masked hand value");
    /* Feather U16 margin 2: [0,32768,65535,65535,32768,0]. */
    for (i = 0; i < 6; ++i) {
        feather_s16[i] = 65535u;
        feather_d16[i] = 0u;
    }
    mk(&vs, feather_s16, 6u, 1u, 1u, QWI_TYPE_U16, QWI_ALPHA_NONE);
    mk(&vd, feather_d16, 6u, 1u, 1u, QWI_TYPE_U16, QWI_ALPHA_NONE);
    fp.x = 0; fp.y = 0; fp.opacity = 255u;
    fp.left = 2u; fp.right = 2u; fp.top = 0u; fp.bottom = 0u;
    CHECK(qwimg_composite_feather(&vs, &vd, &fp, NULL, &diag) == QWI_OK,
          "U16 feather");
    {
        const uint16_t exp[6] = {0, 32768, 65535, 65535, 32768, 0};
        CHECK(memcmp(feather_d16, exp, sizeof(exp)) == 0,
              "U16 feather hand values");
    }
    /* F32 feather. */
    for (i = 0; i < 6; ++i) {
        ffe_sf[i] = 1.0f;
        ffe_df[i] = 0.0f;
    }
    mk(&vs, ffe_sf, 6u, 1u, 1u, QWI_TYPE_F32, QWI_ALPHA_NONE);
    mk(&vd, ffe_df, 6u, 1u, 1u, QWI_TYPE_F32, QWI_ALPHA_NONE);
    CHECK(qwimg_composite_feather(&vs, &vd, &fp, NULL, &diag) == QWI_OK,
          "F32 feather");
    {
        const float exp[6] = {0.0f, 0.5f, 1.0f, 1.0f, 0.5f, 0.0f};
        for (i = 0; i < 6; ++i) {
            CHECK(close_enough((double)ffe_df[i], (double)exp[i], 1e-6),
                  "F32 feather hand values");
        }
    }
    /* Region replacement U8 with padded destination stride. */
    {
        uint8_t src[16], dst[24], before[24];
        QwiView rsrc, rdst;
        QwiRegionReplaceParams rp;
        size_t need_region = 0;
        for (i = 0; i < 16; ++i) src[i] = (uint8_t)(i * 9u + 3u);
        for (i = 0; i < 24; ++i) {
            if ((i % 6) < 4) dst[i] = (uint8_t)(i + 1u);
            else dst[i] = 0xAA;
        }
        memcpy(before, dst, sizeof(dst));
        CHECK(qwimg_view_init(&rsrc, src, 4u, 4u, 1u, QWI_TYPE_U8,
                            QWI_ALPHA_NONE, 0u) == QWI_OK &&
                  qwimg_view_init(&rdst, dst, 4u, 4u, 1u, QWI_TYPE_U8,
                                QWI_ALPHA_NONE, 6u) == QWI_OK,
              "padded region views");
        rp.src_rect.x = 2u; rp.src_rect.y = 0u;
        rp.src_rect.width = 2u; rp.src_rect.height = 2u;
        rp.dst_rect.x = 1u; rp.dst_rect.y = 1u;
        rp.dst_rect.width = 2u; rp.dst_rect.height = 2u;
        CHECK(qwimg_workspace_required(QWI_OP_REGION_REPLACE, &rsrc, &rdst,
                                     &rp, &need_region) == QWI_OK &&
                  need_region == 4u,
              "region replace U8 workspace");
        CHECK(qwimg_region_replace(&rsrc, &rdst, &rp, NULL, &diag) == QWI_OK,
              "region replace U8");
        for (i = 0; i < 4; ++i) {
            int row = i / 2;
            int col = i % 2;
            CHECK(dst[(row + 1) * 6 + (col + 1)] ==
                      src[row * 4 + (col + 2)],
                  "replaced rectangle content");
        }
        for (i = 0; i < 24; ++i) {
            int x = i % 6;
            int y = i / 6;
            int in_rect = (x >= 1 && x <= 2 && y >= 1 && y <= 2);
            if (!in_rect) CHECK(dst[i] == before[i],
                                "unselected/padding bytes preserved");
        }
        rp.dst_rect.x = 3u;
        CHECK(qwimg_region_replace(&rsrc, &rdst, &rp, NULL, &diag) ==
                  QWI_ERR_INVALID_ARGUMENT,
              "region rect out of bounds rejected");
        CHECK(qwimg_region_replace(&rdst, &rdst, &rp, NULL, &diag) ==
                  QWI_ERR_ALIAS,
              "region source/destination overlap rejected");
    }
    /* U16 region replace preserves samples outside the rectangle. */
    {
        uint16_t src[9], dst[9], before[9];
        QwiView rsrc, rdst;
        QwiRegionReplaceParams rp;
        size_t need_region = 99u;
        for (i = 0; i < 9; ++i) {
            src[i] = (uint16_t)(i * 1000u + 11u);
            dst[i] = (uint16_t)(i * 2000u + 7u);
        }
        memcpy(before, dst, sizeof(dst));
        mk(&rsrc, src, 3u, 3u, 1u, QWI_TYPE_U16, QWI_ALPHA_NONE);
        mk(&rdst, dst, 3u, 3u, 1u, QWI_TYPE_U16, QWI_ALPHA_NONE);
        rp.src_rect.x = 1u; rp.src_rect.y = 0u;
        rp.src_rect.width = 2u; rp.src_rect.height = 2u;
        rp.dst_rect.x = 0u; rp.dst_rect.y = 1u;
        rp.dst_rect.width = 2u; rp.dst_rect.height = 2u;
        CHECK(qwimg_workspace_required(QWI_OP_REGION_REPLACE, &rsrc, &rdst,
                                     &rp, &need_region) == QWI_OK &&
                  need_region == 0u,
              "U16 region workspace zero");
        CHECK(qwimg_region_replace(&rsrc, &rdst, &rp, NULL, &diag) == QWI_OK,
              "U16 region replace");
        CHECK(dst[3] == src[1] && dst[4] == src[2] &&
                  dst[6] == src[4] && dst[7] == src[5],
              "U16 replaced rectangle");
        CHECK(dst[0] == before[0] && dst[1] == before[1] &&
                  dst[2] == before[2] && dst[5] == before[5] &&
                  dst[8] == before[8],
              "U16 unselected samples preserved");
    }
    /* Cancellation on U16 compositing: pre-start untouched; later zeroed. */
    {
        uint16_t src[4] = {100, 200, 300, 400};
        uint16_t dst[4] = {10, 20, 30, 40};
        uint16_t dst_before[4];
        QwiView a, b;
        QwiCompositeParams c;
        memcpy(dst_before, dst, sizeof(dst));
        mk(&a, src, 2u, 2u, 1u, QWI_TYPE_U16, QWI_ALPHA_NONE);
        mk(&b, dst, 2u, 2u, 1u, QWI_TYPE_U16, QWI_ALPHA_NONE);
        c.x = 0; c.y = 0; c.opacity = 255u;
        cs.calls = 0; cs.cancel_on_call = 1;
        qwimg_options_init(&opts);
        opts.cancel = cancel_cb; opts.cancel_context = &cs;
        CHECK(qwimg_composite_over(&a, &b, &c, &opts, &diag) ==
                  QWI_ERR_CANCELLED,
              "composite preflight cancel");
        CHECK(memcmp(dst, dst_before, sizeof(dst)) == 0,
              "composite pre-cancel leaves dst");
        cs.calls = 0; cs.cancel_on_call = 2;
        qwimg_options_init(&opts);
        opts.cancel = cancel_cb; opts.cancel_context = &cs;
        CHECK(qwimg_composite_over(&a, &b, &c, &opts, &diag) ==
                  QWI_ERR_CANCELLED,
              "composite mid cancel");
        for (i = 0; i < 4; ++i) CHECK(dst[i] == 0u,
                                      "composite cancel zeroes dst");
    }
}

int main(void) {
    test_u8_over_delegation();
    test_masked_and_feather_u8();
    test_generic_u16_f32_and_region();
    return test_summary("composite_test");
}
