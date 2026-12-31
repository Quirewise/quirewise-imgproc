/* Filter tests: hand-computed convolution, borders, sharpen/Laplacian,
 * median, bilateral, Gaussian, U16/F32 applicability and tile-with-halo. */

#include "test_util.h"

#include "quirewise/pixel/pixel.h"

static void mk_u8(QwiView *v, void *data, uint32_t w, uint32_t h, uint32_t ch,
                  QwiAlphaMode a) {
    CHECK(qwimg_view_init(v, data, w, h, ch, QWI_TYPE_U8, a, 0u) == QWI_OK,
          "u8 view");
}
static void mk_u16(QwiView *v, void *data, uint32_t w, uint32_t h, uint32_t ch,
                   QwiAlphaMode a) {
    CHECK(qwimg_view_init(v, data, w, h, ch, QWI_TYPE_U16, a, 0u) == QWI_OK,
          "u16 view");
}
static void mk_f32(QwiView *v, void *data, uint32_t w, uint32_t h, uint32_t ch,
                   QwiAlphaMode a) {
    CHECK(qwimg_view_init(v, data, w, h, ch, QWI_TYPE_F32, a, 0u) == QWI_OK,
          "f32 view");
}

static void test_convolution_and_borders(void) {
    uint8_t src_data[9];
    uint8_t dst_data[9];
    uint8_t asrc[5] = {10, 20, 30, 40, 50};
    uint8_t adst[5];
    uint8_t two[4] = {255, 255, 255, 255};
    uint8_t out4[4];
    uint16_t u16src[4] = {65535, 65535, 65535, 65535};
    uint16_t u16dst[4];
    float fsrc[4] = {1.0f, 1.0f, 1.0f, 1.0f};
    float fdst[4] = {0};
    QwiView src, dst;
    QwiConvolutionParams cp;
    QwiFilterBorder borders[3] = {QWI_BORDER_CLAMP, QWI_BORDER_ZERO,
                                  QWI_BORDER_REFLECT};
    const uint8_t expected_clamp[9] = {2, 3, 4, 4, 5, 6, 6, 7, 8};
    const uint8_t expected_zero[9] = {1, 2, 2, 3, 5, 4, 3, 4, 3};
    const uint8_t expected_reflect[9] = {4, 4, 4, 5, 5, 5, 6, 6, 6};
    const uint8_t *expected[3] = {expected_clamp, expected_zero,
                                 expected_reflect};
    double kernel[9];
    QwiDiagnostic diag;
    int i;
    int b;
    for (i = 0; i < 9; ++i) kernel[i] = 1.0;
    for (i = 0; i < 9; ++i) src_data[i] = (uint8_t)(i + 1);
    mk_u8(&src, src_data, 3u, 3u, 1u, QWI_ALPHA_NONE);
    mk_u8(&dst, dst_data, 3u, 3u, 1u, QWI_ALPHA_NONE);
    qwimg_diagnostic_init(&diag);
    cp.kernel = kernel; cp.width = 3u; cp.height = 3u;
    cp.anchor_x = 1u; cp.anchor_y = 1u; cp.divisor = 0.0; cp.bias = 0.0;
    for (b = 0; b < 3; ++b) {
        cp.border = borders[b];
        CHECK(qwimg_filter_convolve(&src, &dst, &cp, NULL, &diag) == QWI_OK,
              "3x3 all-ones convolution");
        CHECK(memcmp(dst_data, expected[b], 9u) == 0,
              "convolution border hand values");
    }
    CHECK((diag.loss_flags & QWI_LOSS_QUANTIZATION) != 0u,
          "integer convolution reports quantization");
    /* Asymmetric origin: width 2 kernel [0,1], anchor (0,0) shifts left. */
    {
        double k2[2] = {0.0, 1.0};
        QwiView vs, vd;
        mk_u8(&vs, asrc, 5u, 1u, 1u, QWI_ALPHA_NONE);
        mk_u8(&vd, adst, 5u, 1u, 1u, QWI_ALPHA_NONE);
        cp.kernel = k2; cp.width = 2u; cp.height = 1u;
        cp.anchor_x = 0u; cp.anchor_y = 0u; cp.divisor = 1.0;
        cp.border = QWI_BORDER_CLAMP;
        CHECK(qwimg_filter_convolve(&vs, &vd, &cp, NULL, &diag) == QWI_OK,
              "asymmetric kernel origin");
        CHECK(adst[0] == 20u && adst[1] == 30u && adst[2] == 40u &&
                  adst[3] == 50u && adst[4] == 50u,
              "asymmetric origin shifts sample");
    }
    /* Bias and explicit divisor. */
    {
        QwiView vs, vd;
        uint8_t s[4] = {0, 0, 0, 0};
        uint8_t d[4];
        double k1[1] = {1.0};
        mk_u8(&vs, s, 2u, 2u, 1u, QWI_ALPHA_NONE);
        mk_u8(&vd, d, 2u, 2u, 1u, QWI_ALPHA_NONE);
        cp.kernel = k1; cp.width = 1u; cp.height = 1u;
        cp.anchor_x = 0u; cp.anchor_y = 0u; cp.divisor = 1.0; cp.bias = 0.5;
        cp.border = QWI_BORDER_CLAMP;
        CHECK(qwimg_filter_convolve(&vs, &vd, &cp, NULL, &diag) == QWI_OK,
              "bias convolution");
        for (i = 0; i < 4; ++i) CHECK(d[i] == 128u, "bias 0.5 -> 128");
    }
    /* ZERO border on 2x2 opaque pixels: 4/9 * 255 = 113.333 -> 113. */
    mk_u8(&src, two, 2u, 2u, 1u, QWI_ALPHA_NONE);
    mk_u8(&dst, out4, 2u, 2u, 1u, QWI_ALPHA_NONE);
    cp.kernel = kernel; cp.width = 3u; cp.height = 3u;
    cp.anchor_x = 1u; cp.anchor_y = 1u; cp.divisor = 0.0; cp.bias = 0.0;
    cp.border = QWI_BORDER_ZERO;
    CHECK(qwimg_filter_convolve(&src, &dst, &cp, NULL, &diag) == QWI_OK,
          "zero border 2x2");
    for (i = 0; i < 4; ++i) CHECK(out4[i] == 113u, "zero border 113");
    cp.border = QWI_BORDER_CLAMP;
    CHECK(qwimg_filter_convolve(&src, &dst, &cp, NULL, &diag) == QWI_OK,
          "clamp border 2x2");
    for (i = 0; i < 4; ++i) CHECK(out4[i] == 255u, "clamp border 255");
    /* U16 ZERO border: 4/9*65535 = 29126.666 -> 29127. */
    mk_u16(&src, u16src, 2u, 2u, 1u, QWI_ALPHA_NONE);
    mk_u16(&dst, u16dst, 2u, 2u, 1u, QWI_ALPHA_NONE);
    cp.border = QWI_BORDER_ZERO;
    CHECK(qwimg_filter_convolve(&src, &dst, &cp, NULL, &diag) == QWI_OK,
          "U16 zero border");
    for (i = 0; i < 4; ++i) CHECK(u16dst[i] == 29127u, "U16 zero 29127");
    /* F32 ZERO border: 4/9. */
    mk_f32(&src, fsrc, 2u, 2u, 1u, QWI_ALPHA_NONE);
    mk_f32(&dst, fdst, 2u, 2u, 1u, QWI_ALPHA_NONE);
    CHECK(qwimg_filter_convolve(&src, &dst, &cp, NULL, &diag) == QWI_OK,
          "F32 zero border");
    for (i = 0; i < 4; ++i) CHECK(close_enough(fdst[i], 4.0 / 9.0, 1e-6),
                                  "F32 zero 4/9");
    /* Invalid parameters. */
    cp.kernel = NULL;
    CHECK(qwimg_filter_convolve(&src, &dst, &cp, NULL, &diag) ==
              QWI_ERR_INVALID_ARGUMENT,
          "NULL kernel rejected");
    cp.kernel = kernel;
    cp.width = 3u; cp.height = 3u; cp.anchor_x = 3u;
    CHECK(qwimg_filter_convolve(&src, &dst, &cp, NULL, &diag) ==
              QWI_ERR_INVALID_ARGUMENT,
          "anchor outside kernel rejected");
    cp.anchor_x = 1u;
    kernel[0] = NAN;
    CHECK(qwimg_filter_convolve(&src, &dst, &cp, NULL, &diag) ==
              QWI_ERR_NONFINITE,
          "non-finite kernel rejected");
}

static void test_box_gaussian_sharpen_laplacian(void) {
    uint8_t src_data[9];
    uint8_t dst_data[9];
    uint8_t u16s[18];
    uint16_t u16out[9];
    float fs[9], fo[9];
    QwiView src, dst;
    QwiBoxParams bp;
    QwiGaussianParams gp;
    QwiSharpenParams shp;
    QwiLaplacianParams lp;
    QwiDiagnostic diag;
    const uint8_t box_clamp[9] = {2, 3, 4, 4, 5, 6, 6, 7, 8};
    const uint8_t box_zero[9] = {1, 2, 2, 3, 5, 4, 3, 4, 3};
    const uint8_t box_reflect[9] = {4, 4, 4, 5, 5, 5, 6, 6, 6};
    const uint8_t sharp_exp[9] = {0, 0, 1, 3, 5, 7, 9, 11, 13};
    const uint8_t lap4_exp[9] = {132, 131, 130, 129, 128, 127, 126, 125, 124};
    const uint8_t lap8_exp[9] = {12, 9, 6, 3, 0, 0, 0, 0, 0};
    const uint16_t u16_exp[9] = {2334, 3001, 3668, 4334, 5001, 5668,
                                 6334, 7001, 7668};
    const float f32_exp[9] = {0.233333333f, 0.3f, 0.366666667f,
                              0.433333333f, 0.5f, 0.566666667f,
                              0.633333333f, 0.7f, 0.766666667f};
    int i;
    for (i = 0; i < 9; ++i) src_data[i] = (uint8_t)(i + 1);
    mk_u8(&src, src_data, 3u, 3u, 1u, QWI_ALPHA_NONE);
    mk_u8(&dst, dst_data, 3u, 3u, 1u, QWI_ALPHA_NONE);
    qwimg_diagnostic_init(&diag);
    bp.radius_x = 1u; bp.radius_y = 1u;
    bp.border = QWI_BORDER_CLAMP;
    CHECK(qwimg_filter_box(&src, &dst, &bp, NULL, &diag) == QWI_OK, "box clamp");
    CHECK(memcmp(dst_data, box_clamp, 9u) == 0, "box clamp hand values");
    bp.border = QWI_BORDER_ZERO;
    CHECK(qwimg_filter_box(&src, &dst, &bp, NULL, &diag) == QWI_OK, "box zero");
    CHECK(memcmp(dst_data, box_zero, 9u) == 0, "box zero hand values");
    bp.border = QWI_BORDER_REFLECT;
    CHECK(qwimg_filter_box(&src, &dst, &bp, NULL, &diag) == QWI_OK,
          "box reflect");
    CHECK(memcmp(dst_data, box_reflect, 9u) == 0,
          "box reflect hand values");
    bp.border = QWI_BORDER_CLAMP;
    bp.radius_x = 2u; bp.radius_y = 2u;
    CHECK(qwimg_filter_box(&src, &dst, &bp, NULL, &diag) == QWI_OK,
          "box radius 2");
    bp.radius_x = 64u;
    CHECK(qwimg_filter_box(&src, &dst, &bp, NULL, &diag) ==
              QWI_ERR_INVALID_ARGUMENT,
          "box radius above 63 rejected");
    gp.radius = 1u; gp.sigma = 1.0; gp.border = QWI_BORDER_CLAMP;
    CHECK(qwimg_filter_gaussian(&src, &dst, &gp, NULL, &diag) == QWI_OK,
          "gaussian");
    CHECK(memcmp(dst_data, box_clamp, 9u) == 0,
          "gaussian sigma1 hand values");
    gp.sigma = 0.0;
    CHECK(qwimg_filter_gaussian(&src, &dst, &gp, NULL, &diag) ==
              QWI_ERR_INVALID_ARGUMENT,
          "gaussian sigma 0 rejected");
    shp.amount = 1.0; shp.border = QWI_BORDER_CLAMP;
    CHECK(qwimg_filter_sharpen(&src, &dst, &shp, NULL, &diag) == QWI_OK,
          "sharpen");
    CHECK(memcmp(dst_data, sharp_exp, 9u) == 0, "sharpen hand values");
    shp.amount = 0.0;
    CHECK(qwimg_filter_sharpen(&src, &dst, &shp, NULL, &diag) == QWI_OK &&
              memcmp(dst_data, src_data, 9u) == 0,
          "sharpen zero is identity");
    shp.amount = -1.0;
    CHECK(qwimg_filter_sharpen(&src, &dst, &shp, NULL, &diag) ==
              QWI_ERR_INVALID_ARGUMENT,
          "negative sharpen rejected");
    lp.kind = QWI_LAPLACIAN_4; lp.scale = 1.0; lp.bias = 0.5;
    lp.border = QWI_BORDER_CLAMP;
    CHECK(qwimg_filter_laplacian(&src, &dst, &lp, NULL, &diag) == QWI_OK,
          "laplacian4");
    CHECK(memcmp(dst_data, lap4_exp, 9u) == 0, "laplacian4 hand values");
    lp.kind = QWI_LAPLACIAN_8; lp.scale = 1.0; lp.bias = 0.0;
    CHECK(qwimg_filter_laplacian(&src, &dst, &lp, NULL, &diag) == QWI_OK,
          "laplacian8");
    CHECK(memcmp(dst_data, lap8_exp, 9u) == 0, "laplacian8 hand values");
    /* U16 and F32 box window. */
    for (i = 0; i < 9; ++i) {
        uint16_t v = (uint16_t)((i + 1) * 1000 + 1);
        memcpy(u16s + i * 2u, &v, 2u);
    }
    mk_u16(&src, u16s, 3u, 3u, 1u, QWI_ALPHA_NONE);
    mk_u16(&dst, u16out, 3u, 3u, 1u, QWI_ALPHA_NONE);
    bp.radius_x = 1u; bp.radius_y = 1u; bp.border = QWI_BORDER_CLAMP;
    CHECK(qwimg_filter_box(&src, &dst, &bp, NULL, &diag) == QWI_OK, "U16 box");
    for (i = 0; i < 9; ++i) CHECK(u16out[i] == u16_exp[i], "U16 box values");
    for (i = 0; i < 9; ++i) fs[i] = (float)(i + 1) / 10.0f;
    mk_f32(&src, fs, 3u, 3u, 1u, QWI_ALPHA_NONE);
    mk_f32(&dst, fo, 3u, 3u, 1u, QWI_ALPHA_NONE);
    CHECK(qwimg_filter_box(&src, &dst, &bp, NULL, &diag) == QWI_OK, "F32 box");
    for (i = 0; i < 9; ++i) {
        CHECK(close_enough((double)fo[i], (double)f32_exp[i], 1e-6),
              "F32 box values");
    }
}

static void test_median_bilateral(void) {
    uint8_t src_data[9];
    uint8_t dst_data[9];
    uint8_t u16bytes[18];
    uint16_t u16out[9];
    float fs[9], fo[9];
    QwiView src, dst;
    QwiMedianParams mp;
    QwiBilateralParams bil;
    QwiDiagnostic diag;
    size_t need = 0;
    const uint8_t med_exp[9] = {2, 3, 3, 4, 5, 6, 7, 7, 8};
    const uint8_t bil_exp[9] = {2, 3, 4, 4, 5, 6, 6, 7, 8};
    int i;
    for (i = 0; i < 9; ++i) src_data[i] = (uint8_t)(i + 1);
    mk_u8(&src, src_data, 3u, 3u, 1u, QWI_ALPHA_NONE);
    mk_u8(&dst, dst_data, 3u, 3u, 1u, QWI_ALPHA_NONE);
    qwimg_diagnostic_init(&diag);
    mp.radius = 1u; mp.border = QWI_BORDER_CLAMP;
    CHECK(qwimg_workspace_required(QWI_OP_MEDIAN, &src, &dst, &mp, &need) ==
              QWI_OK && need == 9u * sizeof(double),
          "median workspace query");
    CHECK(qwimg_filter_median(&src, &dst, &mp, NULL, &diag) == QWI_OK,
          "median clamp");
    CHECK(memcmp(dst_data, med_exp, 9u) == 0, "median hand values");
    mp.radius = 0u;
    CHECK(qwimg_filter_median(&src, &dst, &mp, NULL, &diag) == QWI_OK &&
              memcmp(dst_data, src_data, 9u) == 0,
          "median radius 0 identity");
    bil.radius = 1u; bil.sigma_space = 1.0; bil.sigma_color = 32.0 / 255.0;
    bil.border = QWI_BORDER_CLAMP;
    CHECK(qwimg_filter_bilateral(&src, &dst, &bil, NULL, &diag) == QWI_OK,
          "bilateral");
    CHECK(memcmp(dst_data, bil_exp, 9u) == 0, "bilateral hand values");
    bil.sigma_color = 0.0;
    CHECK(qwimg_filter_bilateral(&src, &dst, &bil, NULL, &diag) ==
              QWI_ERR_INVALID_ARGUMENT,
          "bilateral sigma_color 0 rejected");
    /* U16 median scaled pattern; F32 median normalized pattern. */
    for (i = 0; i < 9; ++i) {
        uint16_t v = (uint16_t)((i + 1) * 1000);
        memcpy(u16bytes + i * 2u, &v, 2u);
    }
    mk_u16(&src, u16bytes, 3u, 3u, 1u, QWI_ALPHA_NONE);
    mk_u16(&dst, u16out, 3u, 3u, 1u, QWI_ALPHA_NONE);
    mp.radius = 1u; mp.border = QWI_BORDER_CLAMP;
    CHECK(qwimg_filter_median(&src, &dst, &mp, NULL, &diag) == QWI_OK,
          "U16 median");
    for (i = 0; i < 9; ++i) {
        CHECK(u16out[i] == (uint16_t)(med_exp[i] * 1000),
              "U16 median values");
    }
    for (i = 0; i < 9; ++i) fs[i] = (float)(i + 1) / 10.0f;
    mk_f32(&src, fs, 3u, 3u, 1u, QWI_ALPHA_NONE);
    mk_f32(&dst, fo, 3u, 3u, 1u, QWI_ALPHA_NONE);
    CHECK(qwimg_filter_median(&src, &dst, &mp, NULL, &diag) == QWI_OK,
          "F32 median");
    for (i = 0; i < 9; ++i) {
        CHECK(close_enough((double)fo[i], (double)med_exp[i] / 10.0, 1e-6),
              "F32 median values");
    }
    /* F32 bilateral finite result for a flat image. */
    {
        float flat[4] = {0.5f, 0.5f, 0.5f, 0.5f};
        float flat_out[4] = {0, 0, 0, 0};
        QwiView a, b;
        mk_f32(&a, flat, 2u, 2u, 1u, QWI_ALPHA_NONE);
        mk_f32(&b, flat_out, 2u, 2u, 1u, QWI_ALPHA_NONE);
        bil.radius = 1u; bil.sigma_space = 1.0; bil.sigma_color = 0.1;
        bil.border = QWI_BORDER_CLAMP;
        CHECK(qwimg_filter_bilateral(&a, &b, &bil, NULL, &diag) == QWI_OK,
              "F32 bilateral");
        for (i = 0; i < 4; ++i) CHECK(close_enough((double)flat_out[i], 0.5, 1e-6),
                                      "F32 bilateral flat");
    }
}

static void test_tile_with_halo(void) {
    uint8_t src_data[144];
    uint8_t full1[144];
    uint8_t full2[144];
    uint8_t tile_src1[16];
    uint8_t tile_out1[16];
    uint8_t tile_src2[64];
    uint8_t tile_out2[64];
    QwiView vs, vf, vtile;
    QwiBoxParams bp;
    QwiDiagnostic diag;
    int x;
    int y;
    int i;
    qwimg_diagnostic_init(&diag);
    for (i = 0; i < 144; ++i) src_data[i] = (uint8_t)(i * 5u + 1u);
    mk_u8(&vs, src_data, 12u, 12u, 1u, QWI_ALPHA_NONE);
    mk_u8(&vf, full1, 12u, 12u, 1u, QWI_ALPHA_NONE);
    bp.radius_x = 1u; bp.radius_y = 1u; bp.border = QWI_BORDER_CLAMP;
    CHECK(qwimg_filter_box(&vs, &vf, &bp, NULL, &diag) == QWI_OK,
          "full radius-1 reference");
    mk_u8(&vf, full2, 12u, 12u, 1u, QWI_ALPHA_NONE);
    bp.radius_x = 2u; bp.radius_y = 2u;
    CHECK(qwimg_filter_box(&vs, &vf, &bp, NULL, &diag) == QWI_OK,
          "full radius-2 reference");
    /* Radius 1: 4x4 tile at (2,2); central 2x2 matches full at (3..4). */
    for (y = 0; y < 4; ++y) {
        for (x = 0; x < 4; ++x) {
            tile_src1[y * 4 + x] = src_data[(y + 2) * 12 + (x + 2)];
        }
    }
    {
        QwiView ts;
        mk_u8(&ts, tile_src1, 4u, 4u, 1u, QWI_ALPHA_NONE);
        mk_u8(&vtile, tile_out1, 4u, 4u, 1u, QWI_ALPHA_NONE);
        bp.radius_x = 1u; bp.radius_y = 1u;
        CHECK(qwimg_filter_box(&ts, &vtile, &bp, NULL, &diag) == QWI_OK,
              "tile box with halo");
        for (y = 1; y <= 2; ++y) {
            for (x = 1; x <= 2; ++x) {
                CHECK(tile_out1[y * 4 + x] ==
                          full1[(y + 2) * 12 + (x + 2)],
                      "tile central output matches full output");
            }
        }
    }
    /* Radius 2: 8x8 tile at (2,2); central 4x4 matches full at (4..7). */
    for (y = 0; y < 8; ++y) {
        for (x = 0; x < 8; ++x) {
            tile_src2[y * 8 + x] = src_data[(y + 2) * 12 + (x + 2)];
        }
    }
    {
        QwiView ts, tf;
        mk_u8(&ts, tile_src2, 8u, 8u, 1u, QWI_ALPHA_NONE);
        mk_u8(&tf, tile_out2, 8u, 8u, 1u, QWI_ALPHA_NONE);
        bp.radius_x = 2u; bp.radius_y = 2u;
        CHECK(qwimg_filter_box(&ts, &tf, &bp, NULL, &diag) == QWI_OK,
              "halo-2 tile");
        for (y = 2; y <= 5; ++y) {
            for (x = 2; x <= 5; ++x) {
                CHECK(tile_out2[y * 8 + x] ==
                          full2[(y + 2) * 12 + (x + 2)],
                      "halo-2 central output matches full output");
            }
        }
    }
}

int main(void) {
    test_convolution_and_borders();
    test_box_gaussian_sharpen_laplacian();
    test_median_bilateral();
    test_tile_with_halo();
    return test_summary("filter_test");
}
