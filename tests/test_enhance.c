/* Enhancement tests: hand/independently computed brightness, contrast,
 * Color transfers, histograms, equalisation, CLAHE, illumination and alpha. */

#include "test_util.h"

#include <quirewise/color/color.h>

static void mk(QwiView *v, void *data, uint32_t w, uint32_t h, uint32_t ch,
               QwiSampleType type, QwiAlphaMode a) {
    CHECK(qwimg_view_init(v, data, w, h, ch, type, a, 0u) == QWI_OK,
          "view init");
}

static void test_brightness_contrast_gamma(void) {
    uint8_t src[5] = {10, 100, 200, 250, 0};
    uint8_t dst[5] = {0};
    uint8_t gsrc[6] = {0, 10, 64, 128, 200, 255};
    uint8_t gdst[6] = {0};
    uint8_t csrc[5] = {0, 64, 128, 192, 255};
    uint8_t cdst[5] = {0};
    uint8_t rgba[8] = {100, 150, 200, 128, 10, 20, 30, 0};
    uint8_t rdst[8] = {0};
    uint8_t prem[4] = {100, 50, 0, 100};
    uint8_t pdst[4] = {0};
    float fsrc[4] = {0.0f, 0.0031308f, 0.214041f, 1.0f};
    float fdst[4] = {0};
    QwiView vs, vd;
    QwiBrightnessParams bp;
    QwiContrastParams cp;
    QwiGammaParams gp;
    QwiDiagnostic diag;
    const uint8_t bexp[5] = {36, 126, 226, 255, 26};
    const uint8_t cexp[5] = {0, 0, 129, 255, 255};
    const uint8_t gexp[6] = {0, 1, 13, 55, 147, 255};
    const float fexp[4] = {0.0f, 0.040449936f, 0.499999848f, 1.0f};
    const uint8_t rexp[8] = {151, 201, 251, 128, 61, 71, 81, 0};
    int i;
    qwimg_diagnostic_init(&diag);
    mk(&vs, src, 5u, 1u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    mk(&vd, dst, 5u, 1u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    bp.amount = 0.1;
    CHECK(qwimg_enhance_brightness(&vs, &vd, &bp, NULL, &diag) == QWI_OK,
          "brightness");
    CHECK(memcmp(dst, bexp, 5u) == 0, "brightness hand values");
    CHECK(diag.clipped_samples == 1u &&
              (diag.loss_flags & QWI_LOSS_CLIP) != 0u,
          "brightness clip report");
    /* Brightness on RGBA straight: alpha copied, RGB offset in normalized. */
    mk(&vs, rgba, 2u, 1u, 4u, QWI_TYPE_U8, QWI_ALPHA_STRAIGHT);
    mk(&vd, rdst, 2u, 1u, 4u, QWI_TYPE_U8, QWI_ALPHA_STRAIGHT);
    bp.amount = 0.2;
    CHECK(qwimg_enhance_brightness(&vs, &vd, &bp, NULL, &diag) == QWI_OK,
          "brightness RGBA");
    CHECK(memcmp(rdst, rexp, 8u) == 0, "brightness RGBA values/alpha");
    /* Premultiplied RGBA: colour clamped to alpha, alpha preserved. */
    mk(&vs, prem, 1u, 1u, 4u, QWI_TYPE_U8, QWI_ALPHA_PREMULTIPLIED);
    mk(&vd, pdst, 1u, 1u, 4u, QWI_TYPE_U8, QWI_ALPHA_PREMULTIPLIED);
    qwimg_diagnostic_init(&diag);
    bp.amount = 0.5;
    CHECK(qwimg_enhance_brightness(&vs, &vd, &bp, NULL, &diag) == QWI_OK,
          "brightness premultiplied");
    CHECK(pdst[0] == 100u && pdst[1] == 100u && pdst[2] == 100u &&
              pdst[3] == 100u,
          "premultiplied colour clamped to alpha");
    CHECK((diag.loss_flags & QWI_LOSS_PREMUL_CLAMP) != 0u,
          "premul clamp loss flag");
    /* Contrast. */
    mk(&vs, csrc, 5u, 1u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    mk(&vd, cdst, 5u, 1u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    cp.factor = 2.0; cp.pivot = 0.5;
    CHECK(qwimg_enhance_contrast(&vs, &vd, &cp, NULL, &diag) == QWI_OK,
          "contrast");
    CHECK(memcmp(cdst, cexp, 5u) == 0, "contrast hand values");
    cp.factor = -1.0;
    CHECK(qwimg_enhance_contrast(&vs, &vd, &cp, NULL, &diag) ==
              QWI_ERR_INVALID_ARGUMENT,
          "negative contrast factor rejected");
    /* sRGB decode via Color. */
    mk(&vs, gsrc, 6u, 1u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    mk(&vd, gdst, 6u, 1u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    gp.mode = QWI_TRANSFER_SRGB_DECODE;
    CHECK(qwimg_enhance_gamma(&vs, &vd, &gp, NULL, &diag) == QWI_OK,
          "gamma sRGB decode U8");
    CHECK(memcmp(gdst, gexp, 6u) == 0, "sRGB decode hand values");
    /* F32 sRGB encode. */
    mk(&vs, fsrc, 4u, 1u, 1u, QWI_TYPE_F32, QWI_ALPHA_NONE);
    mk(&vd, fdst, 4u, 1u, 1u, QWI_TYPE_F32, QWI_ALPHA_NONE);
    gp.mode = QWI_TRANSFER_SRGB_ENCODE;
    CHECK(qwimg_enhance_gamma(&vs, &vd, &gp, NULL, &diag) == QWI_OK,
          "gamma sRGB encode F32");
    for (i = 0; i < 4; ++i) {
        double ref = 0.0;
        CHECK(close_enough((double)fdst[i], (double)fexp[i], 2e-6),
              "sRGB encode independent values");
        if (i == 2) {
            CHECK(qwc_transfer_srgb_encode((double)fsrc[i], &ref) == QWC_OK,
                  "Color encode direct");
            CHECK(close_enough((double)fdst[i], ref, 5e-7),
                  "ImgProc gamma matches Color primitive");
        }
    }
    gp.mode = (QwiTransferMode)99;
    CHECK(qwimg_enhance_gamma(&vs, &vd, &gp, NULL, &diag) ==
              QWI_ERR_INVALID_ARGUMENT,
          "invalid transfer mode rejected");
    bp.amount = NAN;
    mk(&vs, src, 5u, 1u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    mk(&vd, dst, 5u, 1u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    CHECK(qwimg_enhance_brightness(&vs, &vd, &bp, NULL, &diag) ==
              QWI_ERR_NONFINITE,
          "non-finite brightness rejected");
}

static void test_histogram(void) {
    uint8_t src[6] = {0, 0, 1, 1, 1, 255};
    uint8_t rgb[6] = {10, 20, 30, 10, 40, 30};
    uint8_t rgba[8] = {10, 20, 30, 255, 10, 40, 30, 0};
    uint8_t u16b[8];
    uint16_t u16v[3] = {0, 65535, 65535};
    float fv[4] = {0.0f, 0.24f, 0.26f, 1.0f};
    uint64_t bins[256];
    uint64_t *big;
    uint64_t fb[4];
    QwiView vs;
    QwiDiagnostic diag;
    int i;
    size_t need = 0;
    qwimg_diagnostic_init(&diag);
    mk(&vs, src, 3u, 2u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    memset(bins, 0xAA, sizeof(bins));
    CHECK(qwimg_enhance_histogram(&vs, bins, 256u, NULL, &diag) == QWI_OK,
          "U8 gray histogram");
    CHECK(bins[0] == 2u && bins[1] == 3u && bins[255] == 1u &&
              bins[2] == 0u,
          "U8 gray histogram counts");
    {
        uint64_t total = 0;
        for (i = 0; i < 256; ++i) total += bins[i];
        CHECK(total == 6u, "histogram sum");
    }
    mk(&vs, rgb, 2u, 1u, 3u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    {
        uint64_t *rgb_bins =
            (uint64_t *)calloc(3u * 256u, sizeof(uint64_t));
        CHECK(rgb_bins != NULL, "RGB histogram buffer");
        if (rgb_bins == NULL) return;
        CHECK(qwimg_enhance_histogram(&vs, rgb_bins, 256u, NULL, &diag) ==
                  QWI_OK,
              "U8 RGB histogram");
        CHECK(rgb_bins[10] == 2u && rgb_bins[256 + 20] == 1u &&
                  rgb_bins[256 + 40] == 1u && rgb_bins[512 + 30] == 2u,
              "RGB histogram channels");
        free(rgb_bins);
    }
    mk(&vs, rgba, 2u, 1u, 4u, QWI_TYPE_U8, QWI_ALPHA_STRAIGHT);
    {
        uint64_t *rbins = (uint64_t *)malloc(3u * 256u * sizeof(uint64_t));
        uint64_t rsum = 0;
        uint64_t gsum = 0;
        uint64_t bsum = 0;
        CHECK(rbins != NULL, "RGBA histogram buffer");
        if (rbins != NULL) {
            CHECK(qwimg_enhance_histogram(&vs, rbins, 256u, NULL, &diag) ==
                      QWI_OK,
                  "RGBA histogram");
            for (i = 0; i < 256; ++i) {
                rsum += rbins[i];
                gsum += rbins[256 + i];
                bsum += rbins[512 + i];
            }
            CHECK(rsum == 2u && gsum == 2u && bsum == 2u,
                  "alpha excluded from RGBA histogram");
            free(rbins);
        }
    }
    /* U16 full histogram. */
    for (i = 0; i < 3; ++i) memcpy(u16b + i * 2u, &u16v[i], 2u);
    mk(&vs, u16b, 3u, 1u, 1u, QWI_TYPE_U16, QWI_ALPHA_NONE);
    big = (uint64_t *)calloc(65536u, sizeof(uint64_t));
    CHECK(big != NULL, "U16 histogram buffer");
    if (big != NULL) {
        CHECK(qwimg_enhance_histogram(&vs, big, 65536u, NULL, &diag) ==
                  QWI_OK,
              "U16 histogram");
        CHECK(big[0] == 1u && big[65535] == 2u, "U16 histogram counts");
        free(big);
    }
    /* F32 4-bin histogram: 0.0,0.24 -> bin0; 0.26 -> bin1; 1.0 -> bin3. */
    mk(&vs, fv, 4u, 1u, 1u, QWI_TYPE_F32, QWI_ALPHA_NONE);
    memset(fb, 0, sizeof(fb));
    CHECK(qwimg_enhance_histogram(&vs, fb, 4u, NULL, &diag) == QWI_OK,
          "F32 histogram");
    CHECK(fb[0] == 2u && fb[1] == 1u && fb[2] == 0u && fb[3] == 1u,
          "F32 histogram bins");
    CHECK(diag.clipped_samples == 0u, "1.0 is not clipped in histogram");
    CHECK(qwimg_workspace_required(QWI_OP_EQUALIZE, &vs, &vs, NULL, &need) ==
              QWI_ERR_UNSUPPORTED,
          "workspace query reports F32 equalize unsupported");
    CHECK(qwimg_enhance_histogram(&vs, NULL, 4u, NULL, &diag) ==
              QWI_ERR_INVALID_ARGUMENT,
          "NULL histogram bins rejected");
}

static void test_equalize(void) {
    uint8_t src[4] = {0, 64, 128, 255};
    uint8_t dst[4] = {0};
    uint8_t cst[4] = {100, 100, 100, 100};
    uint8_t cdst[4] = {0};
    uint8_t low[4] = {100, 150, 100, 150};
    uint8_t ldst[4] = {0};
    uint8_t rgb[12] = {0, 0, 0, 64, 64, 64, 128, 128, 128, 255, 255, 255};
    uint8_t rdst[12] = {0};
    uint8_t rgba[16] = {0, 0, 0, 255, 64, 64, 64, 128, 128, 128, 128, 64,
                        255, 255, 255, 0};
    uint8_t radst[16] = {0};
    uint8_t u16s[8], u16d[8];
    uint16_t u16v[4] = {0, 16384, 32768, 65535};
    QwiView vs, vd;
    QwiDiagnostic diag;
    size_t need = 0;
    int i;
    for (i = 0; i < 4; ++i) memcpy(u16s + i * 2u, &u16v[i], 2u);
    qwimg_diagnostic_init(&diag);
    mk(&vs, src, 2u, 2u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    mk(&vd, dst, 2u, 2u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    CHECK(qwimg_workspace_required(QWI_OP_EQUALIZE, &vs, &vd, NULL, &need) ==
              QWI_OK && need == 256u * (sizeof(uint64_t) + sizeof(double)),
          "U8 gray equalize workspace query");
    CHECK(qwimg_enhance_equalize(&vs, &vd, NULL, &diag) == QWI_OK,
          "U8 equalize");
    CHECK(dst[0] == 0u && dst[1] == 85u && dst[2] == 170u && dst[3] == 255u,
          "equalize hand values");
    mk(&vs, cst, 2u, 2u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    mk(&vd, cdst, 2u, 2u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    CHECK(qwimg_enhance_equalize(&vs, &vd, NULL, &diag) == QWI_OK,
          "constant image equalize");
    CHECK(memcmp(cdst, cst, 4u) == 0, "constant image unchanged");
    mk(&vs, low, 2u, 2u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    mk(&vd, ldst, 2u, 2u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    CHECK(qwimg_enhance_equalize(&vs, &vd, NULL, &diag) == QWI_OK,
          "low-range equalize");
    CHECK(ldst[0] == 0u && ldst[1] == 255u && ldst[2] == 0u &&
              ldst[3] == 255u,
          "equalize maps lowest/highest occupied to 0/255");
    mk(&vs, rgb, 4u, 1u, 3u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    mk(&vd, rdst, 4u, 1u, 3u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    CHECK(qwimg_workspace_required(QWI_OP_EQUALIZE, &vs, &vd, NULL, &need) ==
              QWI_OK && need == 256u * (8u + 3u * 8u),
          "RGB equalize workspace query");
    CHECK(qwimg_enhance_equalize(&vs, &vd, NULL, &diag) == QWI_OK,
          "RGB equalize");
    for (i = 0; i < 4; ++i) {
        const uint8_t eqv[4] = {0, 85, 170, 255};
        CHECK(rdst[i * 3 + 0] == eqv[i] && rdst[i * 3 + 1] == eqv[i] &&
                  rdst[i * 3 + 2] == eqv[i],
              "RGB equalize channel values");
    }
    mk(&vs, rgba, 4u, 1u, 4u, QWI_TYPE_U8, QWI_ALPHA_STRAIGHT);
    mk(&vd, radst, 4u, 1u, 4u, QWI_TYPE_U8, QWI_ALPHA_STRAIGHT);
    CHECK(qwimg_enhance_equalize(&vs, &vd, NULL, &diag) == QWI_OK,
          "RGBA equalize");
    CHECK(radst[0] == 0u && radst[4] == 85u && radst[8] == 170u &&
              radst[12] == 255u,
          "RGBA equalized gray values");
    CHECK(radst[3] == 255u && radst[7] == 128u && radst[11] == 64u &&
              radst[15] == 0u,
          "RGBA alpha preserved");
    mk(&vs, u16s, 2u, 2u, 1u, QWI_TYPE_U16, QWI_ALPHA_NONE);
    mk(&vd, (void *)u16d, 2u, 2u, 1u, QWI_TYPE_U16, QWI_ALPHA_NONE);
    CHECK(qwimg_enhance_equalize(&vs, &vd, NULL, &diag) == QWI_OK,
          "U16 equalize");
    {
        uint16_t v0, v1, v2, v3;
        memcpy(&v0, u16d + 0, 2u);
        memcpy(&v1, u16d + 2, 2u);
        memcpy(&v2, u16d + 4, 2u);
        memcpy(&v3, u16d + 6, 2u);
        CHECK(v0 == 0u && v1 == 21845u && v2 == 43690u && v3 == 65535u,
              "U16 equalize hand values");
    }
}

static void test_clahe_and_illumination(void) {
    uint8_t img[16] = {0, 64, 128, 192, 32, 96, 160, 224,
                       64, 128, 192, 255, 16, 80, 144, 208};
    uint8_t dst[16] = {0};
    uint8_t constimg[16];
    uint8_t cdst[16] = {0};
    const uint8_t exp[16] = {0, 128, 64, 170, 64, 175, 112, 234,
                             106, 191, 143, 255, 0, 128, 64, 170};
    uint8_t rgba[16] = {0, 0, 0, 255, 64, 64, 64, 128, 128, 128, 128, 64,
                        255, 255, 255, 0};
    uint8_t radst[16] = {0};
    uint8_t ill_src[4] = {20, 40, 60, 80};
    uint8_t ill_dst[4] = {0};
    uint8_t flat[4] = {40, 40, 40, 40};
    uint8_t flat_dst[4] = {0};
    float fillsrc[4] = {0.5f, 0.5f, 0.5f, 0.5f};
    float filldst[4] = {0};
    QwiView vs, vd;
    QwiClaheParams cp;
    QwiIlluminationParams ip;
    QwiDiagnostic diag;
    size_t need = 0;
    int i;
    qwimg_diagnostic_init(&diag);
    mk(&vs, img, 4u, 4u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    mk(&vd, dst, 4u, 4u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    cp.tile_columns = 2u; cp.tile_rows = 2u; cp.clip_limit = 0.0;
    CHECK(qwimg_workspace_required(QWI_OP_CLAHE, &vs, &vd, &cp, &need) ==
              QWI_OK && need == 4u * 256u * sizeof(double) +
                                    256u * sizeof(uint64_t),
          "CLAHE workspace query");
    CHECK(qwimg_enhance_clahe(&vs, &vd, &cp, NULL, &diag) == QWI_OK,
          "CLAHE U8");
    CHECK(memcmp(dst, exp, 16u) == 0, "CLAHE independent values");
    for (i = 0; i < 16; ++i) constimg[i] = 100u;
    mk(&vs, constimg, 4u, 4u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    mk(&vd, cdst, 4u, 4u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    CHECK(qwimg_enhance_clahe(&vs, &vd, &cp, NULL, &diag) == QWI_OK,
          "CLAHE constant image");
    for (i = 0; i < 16; ++i) CHECK(cdst[i] == 100u, "CLAHE constant stays 100");
    cp.clip_limit = 1.0;
    mk(&vs, img, 4u, 4u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    mk(&vd, dst, 4u, 4u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    CHECK(qwimg_enhance_clahe(&vs, &vd, &cp, NULL, &diag) == QWI_OK,
          "CLAHE clipped");
    cp.clip_limit = -1.0;
    CHECK(qwimg_enhance_clahe(&vs, &vd, &cp, NULL, &diag) ==
              QWI_ERR_INVALID_ARGUMENT,
          "negative CLAHE clip rejected");
    cp.tile_columns = 0u; cp.clip_limit = 0.0;
    CHECK(qwimg_enhance_clahe(&vs, &vd, &cp, NULL, &diag) ==
              QWI_ERR_INVALID_ARGUMENT,
          "zero CLAHE tiles rejected");
    /* RGBA straight: alpha preserved. */
    cp.tile_columns = 2u; cp.tile_rows = 2u; cp.clip_limit = 0.0;
    mk(&vs, rgba, 4u, 1u, 4u, QWI_TYPE_U8, QWI_ALPHA_STRAIGHT);
    mk(&vd, radst, 4u, 1u, 4u, QWI_TYPE_U8, QWI_ALPHA_STRAIGHT);
    cp.tile_columns = 2u; cp.tile_rows = 1u;
    {
        uint8_t src4[16];
        uint8_t out4[16] = {0};
        for (i = 0; i < 4; ++i) {
            src4[i * 4 + 0] = (uint8_t)(i * 64u);
            src4[i * 4 + 1] = (uint8_t)(i * 64u);
            src4[i * 4 + 2] = (uint8_t)(i * 64u);
            src4[i * 4 + 3] = (uint8_t)(255u - i * 50u);
        }
        mk(&vs, src4, 4u, 1u, 4u, QWI_TYPE_U8, QWI_ALPHA_STRAIGHT);
        mk(&vd, out4, 4u, 1u, 4u, QWI_TYPE_U8, QWI_ALPHA_STRAIGHT);
        CHECK(qwimg_enhance_clahe(&vs, &vd, &cp, NULL, &diag) == QWI_OK,
              "CLAHE RGBA");
        for (i = 0; i < 4; ++i) {
            CHECK(out4[i * 4 + 3] == (uint8_t)(255u - i * 50u),
                  "CLAHE alpha preserved");
        }
    }
    /* Illumination normalisation: independent expected values. */
    mk(&vs, ill_src, 2u, 2u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    mk(&vd, ill_dst, 2u, 2u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    ip.radius = 1u; ip.target = 0.5;
    CHECK(qwimg_enhance_illumination(&vs, &vd, &ip, NULL, &diag) == QWI_OK,
          "illumination gradient");
    {
        const uint8_t iexp[4] = {101, 152, 194, 229};
        for (i = 0; i < 4; ++i) {
            CHECK(abs((int)ill_dst[i] - (int)iexp[i]) <= 1,
                  "illumination independent value");
        }
    }
    mk(&vs, flat, 2u, 2u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    mk(&vd, flat_dst, 2u, 2u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    CHECK(qwimg_enhance_illumination(&vs, &vd, &ip, NULL, &diag) == QWI_OK,
          "illumination flat");
    for (i = 0; i < 4; ++i) CHECK(flat_dst[i] == 188u,
                                  "illumination flat expected 188");
    ip.radius = 0u;
    CHECK(qwimg_enhance_illumination(&vs, &vd, &ip, NULL, &diag) ==
              QWI_ERR_INVALID_ARGUMENT,
          "illumination radius 0 rejected");
    /* F32 illumination (samples are encoded [0,1]). */
    mk(&vs, fillsrc, 2u, 2u, 1u, QWI_TYPE_F32, QWI_ALPHA_NONE);
    mk(&vd, filldst, 2u, 2u, 1u, QWI_TYPE_F32, QWI_ALPHA_NONE);
    ip.radius = 1u; ip.target = 0.5;
    CHECK(qwimg_enhance_illumination(&vs, &vd, &ip, NULL, &diag) == QWI_OK,
          "illumination F32");
    /* Constant 0.5 encoded -> linear ~0.214 -> target 0.5 -> encoded 0.73536. */
    for (i = 0; i < 4; ++i) CHECK(close_enough((double)filldst[i], 0.735357, 2e-4),
                                  "illumination F32 expected");
    (void)radst;
}

int main(void) {
    test_brightness_contrast_gamma();
    test_histogram();
    test_equalize();
    test_clahe_and_illumination();
    return test_summary("enhance_test");
}
