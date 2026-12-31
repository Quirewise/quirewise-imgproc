/* Binary threshold and morphology tests: fixed/adaptive/Otsu, equality,
 * empty foreground, structure elements/anchors, alpha handling, U16/F32. */

#include "test_util.h"

static void mk(QwiView *v, void *data, uint32_t w, uint32_t h, uint32_t ch,
               QwiSampleType type, QwiAlphaMode a) {
    CHECK(qwimg_view_init(v, data, w, h, ch, type, a, 0u) == QWI_OK,
          "view init");
}

static void test_threshold_modes(void) {
    uint8_t g[5] = {0, 127, 128, 129, 255};
    uint8_t gd[5] = {0};
    uint8_t rgb[9] = {255, 0, 0, 0, 255, 0, 0, 0, 255};
    uint8_t rd[9] = {0};
    uint8_t uniform[9] = {50, 50, 50, 50, 50, 50, 50, 50, 50};
    uint8_t ud[9] = {0};
    uint8_t bim[8] = {0, 0, 0, 0, 255, 255, 255, 255};
    uint8_t bd[8] = {0};
    uint8_t four[4] = {10, 20, 30, 40};
    uint8_t fourd[4] = {0};
    uint8_t cent[9] = {0, 0, 0, 0, 100, 0, 0, 0, 0};
    uint8_t centd[9] = {0};
    uint8_t u16b[8], u16d[8];
    uint16_t u16v[4] = {0, 32768, 32769, 65535};
    uint16_t u16o[4] = {0};
    float fsrc[4] = {0.0f, 0.5f, 0.5001f, 1.0f};
    float fdst[4] = {0};
    uint8_t alpha_src[8] = {100, 100, 100, 255, 100, 100, 100, 0};
    uint8_t alpha_dst[8] = {0};
    uint8_t prem_src[4] = {100, 100, 100, 128};
    uint8_t prem_dst[4] = {0};
    QwiView vs, vd;
    QwiThresholdParams tp;
    QwiDiagnostic diag;
    size_t need = 0;
    int i;
    qwimg_diagnostic_init(&diag);
    mk(&vs, g, 5u, 1u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    mk(&vd, gd, 5u, 1u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    tp.mode = QWI_THRESHOLD_FIXED; tp.threshold = 128.0;
    tp.radius = 0u; tp.offset = 0.0;
    CHECK(qwimg_threshold(&vs, &vd, &tp, NULL, &diag) == QWI_OK,
          "fixed threshold");
    CHECK(gd[0] == 0u && gd[1] == 0u && gd[2] == 0u && gd[3] == 255u &&
              gd[4] == 255u,
          "fixed threshold equality is background");
    CHECK((diag.loss_flags & QWI_LOSS_THRESHOLD) != 0u,
          "threshold loss flag");
    tp.threshold = 256.0;
    CHECK(qwimg_threshold(&vs, &vd, &tp, NULL, &diag) ==
              QWI_ERR_INVALID_ARGUMENT,
          "out-of-range threshold rejected");
    /* RGB uses BT.601 luma: red 76.245, green 149.685, blue 29.07. */
    mk(&vs, rgb, 3u, 1u, 3u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    mk(&vd, rd, 3u, 1u, 3u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    tp.threshold = 100.0;
    CHECK(qwimg_threshold(&vs, &vd, &tp, NULL, &diag) == QWI_OK, "RGB threshold");
    CHECK(rd[0] == 0u && rd[4] == 255u && rd[8] == 0u,
          "RGB threshold via luma");
    /* Adaptive mean: only the center of a single impulse survives. */
    mk(&vs, cent, 3u, 3u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    mk(&vd, centd, 3u, 3u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    tp.mode = QWI_THRESHOLD_ADAPTIVE_MEAN; tp.radius = 1u; tp.offset = 0.0;
    CHECK(qwimg_workspace_required(QWI_OP_THRESHOLD, &vs, &vd, &tp, &need) ==
              QWI_OK && need == 16u * sizeof(double),
          "adaptive threshold workspace query");
    CHECK(qwimg_threshold(&vs, &vd, &tp, NULL, &diag) == QWI_OK,
          "adaptive threshold");
    CHECK(centd[4] == 255u, "adaptive center foreground");
    for (i = 0; i < 9; ++i) {
        if (i != 4) CHECK(centd[i] == 0u, "adaptive neighbors background");
    }
    /* Uniform image: equality with the mean is background; negative offset
       makes it foreground. */
    mk(&vs, uniform, 3u, 3u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    mk(&vd, ud, 3u, 3u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    CHECK(qwimg_threshold(&vs, &vd, &tp, NULL, &diag) == QWI_OK,
          "adaptive uniform");
    for (i = 0; i < 9; ++i) CHECK(ud[i] == 0u, "adaptive uniform empty foreground");
    tp.offset = -10.0;
    CHECK(qwimg_threshold(&vs, &vd, &tp, NULL, &diag) == QWI_OK,
          "adaptive negative offset");
    for (i = 0; i < 9; ++i) CHECK(ud[i] == 255u, "adaptive negative offset all foreground");
    tp.radius = 0u;
    CHECK(qwimg_threshold(&vs, &vd, &tp, NULL, &diag) ==
              QWI_ERR_INVALID_ARGUMENT,
          "adaptive radius 0 rejected");
    /* Otsu: bimodal 0/255 separated. */
    mk(&vs, bim, 4u, 2u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    mk(&vd, bd, 4u, 2u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    tp.mode = QWI_THRESHOLD_OTSU; tp.radius = 0u; tp.offset = 0.0;
    CHECK(qwimg_workspace_required(QWI_OP_THRESHOLD, &vs, &vd, &tp, &need) ==
              QWI_OK && need == 256u * sizeof(uint64_t),
          "Otsu workspace query");
    CHECK(qwimg_threshold(&vs, &vd, &tp, NULL, &diag) == QWI_OK, "Otsu bimodal");
    CHECK(memcmp(bd, bim, 8u) == 0, "Otsu bimodal separates 0/255");
    /* Otsu constant image -> all background. */
    mk(&vs, uniform, 3u, 3u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    mk(&vd, ud, 3u, 3u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    CHECK(qwimg_threshold(&vs, &vd, &tp, NULL, &diag) == QWI_OK, "Otsu constant");
    for (i = 0; i < 9; ++i) CHECK(ud[i] == 0u, "Otsu constant empty foreground");
    /* Otsu four levels: 10,20,30,40 -> threshold between 20 and 30. */
    mk(&vs, four, 4u, 1u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    mk(&vd, fourd, 4u, 1u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    CHECK(qwimg_threshold(&vs, &vd, &tp, NULL, &diag) == QWI_OK, "Otsu four");
    CHECK(fourd[0] == 0u && fourd[1] == 0u && fourd[2] == 255u &&
              fourd[3] == 255u,
          "Otsu four-level split");
    /* U16 fixed threshold. */
    for (i = 0; i < 4; ++i) memcpy(u16b + i * 2u, &u16v[i], 2u);
    mk(&vs, u16b, 4u, 1u, 1u, QWI_TYPE_U16, QWI_ALPHA_NONE);
    mk(&vd, u16d, 4u, 1u, 1u, QWI_TYPE_U16, QWI_ALPHA_NONE);
    tp.mode = QWI_THRESHOLD_FIXED; tp.threshold = 32768.0;
    CHECK(qwimg_threshold(&vs, &vd, &tp, NULL, &diag) == QWI_OK, "U16 threshold");
    for (i = 0; i < 4; ++i) memcpy(&u16o[i], u16d + i * 2u, 2u);
    CHECK(u16o[0] == 0u && u16o[1] == 0u && u16o[2] == 65535u &&
              u16o[3] == 65535u,
          "U16 threshold values");
    /* F32 fixed threshold. */
    mk(&vs, fsrc, 4u, 1u, 1u, QWI_TYPE_F32, QWI_ALPHA_NONE);
    mk(&vd, fdst, 4u, 1u, 1u, QWI_TYPE_F32, QWI_ALPHA_NONE);
    tp.mode = QWI_THRESHOLD_FIXED; tp.threshold = 0.5;
    CHECK(qwimg_threshold(&vs, &vd, &tp, NULL, &diag) == QWI_OK, "F32 threshold");
    CHECK(fdst[0] == 0.0f && fdst[1] == 0.0f && fdst[2] == 1.0f &&
              fdst[3] == 1.0f,
          "F32 threshold values");
    /* RGBA alpha preserved (straight) and premultiplied foreground = alpha. */
    mk(&vs, alpha_src, 2u, 1u, 4u, QWI_TYPE_U8, QWI_ALPHA_STRAIGHT);
    mk(&vd, alpha_dst, 2u, 1u, 4u, QWI_TYPE_U8, QWI_ALPHA_STRAIGHT);
    tp.mode = QWI_THRESHOLD_FIXED; tp.threshold = 50.0;
    CHECK(qwimg_threshold(&vs, &vd, &tp, NULL, &diag) == QWI_OK, "RGBA threshold");
    CHECK(alpha_dst[0] == 255u && alpha_dst[3] == 255u &&
              alpha_dst[4] == 255u && alpha_dst[7] == 0u,
          "RGBA threshold preserves alpha");
    mk(&vs, prem_src, 1u, 1u, 4u, QWI_TYPE_U8, QWI_ALPHA_PREMULTIPLIED);
    mk(&vd, prem_dst, 1u, 1u, 4u, QWI_TYPE_U8, QWI_ALPHA_PREMULTIPLIED);
    tp.threshold = 50.0;
    CHECK(qwimg_threshold(&vs, &vd, &tp, NULL, &diag) == QWI_OK,
          "premul threshold");
    CHECK(prem_dst[0] == 128u && prem_dst[1] == 128u && prem_dst[2] == 128u &&
              prem_dst[3] == 128u,
          "premul foreground equals alpha");
    tp.mode = (QwiThresholdMode)99;
    CHECK(qwimg_threshold(&vs, &vd, &tp, NULL, &diag) ==
              QWI_ERR_INVALID_ARGUMENT,
          "invalid threshold mode rejected");
}

static void test_morphology(void) {
    uint8_t plus[9] = {0, 0, 0, 0, 255, 0, 0, 0, 0};
    uint8_t out[9];
    uint8_t ones[9];
    uint8_t cross[9] = {0, 1, 0, 1, 1, 1, 0, 1, 0};
    const uint8_t dil_exp[9] = {0, 255, 0, 255, 255, 255, 0, 255, 0};
    const uint8_t close_exp[9] = {0, 0, 0, 0, 255, 0, 0, 0, 0};
    uint8_t row[3] = {10, 20, 30};
    uint8_t rowout[3];
    uint8_t u16b[4], u16out[4];
    uint16_t u16v[2] = {1000, 5000};
    uint16_t u16o[2];
    float fv[2] = {0.2f, 0.8f};
    float fo[2];
    uint8_t rgba[16];
    uint8_t rgba_out[16];
    QwiView vs, vd;
    QwiMorphParams mp;
    QwiDiagnostic diag;
    size_t need = 0;
    int i;
    qwimg_diagnostic_init(&diag);
    mp.op = QWI_MORPH_ERODE;
    mp.elem.width = 3u; mp.elem.height = 3u;
    mp.elem.anchor_x = 1u; mp.elem.anchor_y = 1u;
    mp.elem.mask = cross;
    mp.edge = QWI_EDGE_ZERO;
    mk(&vs, plus, 3u, 3u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    mk(&vd, out, 3u, 3u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    CHECK(qwimg_morphology(&vs, &vd, &mp, NULL, &diag) == QWI_OK, "erode cross");
    for (i = 0; i < 9; ++i) CHECK(out[i] == 0u, "erode cross all zero");
    mp.op = QWI_MORPH_DILATE;
    CHECK(qwimg_morphology(&vs, &vd, &mp, NULL, &diag) == QWI_OK, "dilate cross");
    CHECK(memcmp(out, dil_exp, 9u) == 0, "dilate cross values");
    mp.op = QWI_MORPH_OPEN;
    CHECK(qwimg_workspace_required(QWI_OP_MORPHOLOGY, &vs, &vd, &mp, &need) ==
              QWI_OK && need == 9u,
          "morphology open workspace query");
    CHECK(qwimg_morphology(&vs, &vd, &mp, NULL, &diag) == QWI_OK, "open cross");
    for (i = 0; i < 9; ++i) CHECK(out[i] == 0u, "open cross all zero");
    mp.op = QWI_MORPH_CLOSE;
    CHECK(qwimg_morphology(&vs, &vd, &mp, NULL, &diag) == QWI_OK, "close cross");
    CHECK(memcmp(out, close_exp, 9u) == 0, "close cross values");
    mp.op = QWI_MORPH_GRADIENT;
    {
        size_t zero_need = 7u;
        CHECK(qwimg_workspace_required(QWI_OP_MORPHOLOGY, &vs, &vd, &mp,
                                     &zero_need) == QWI_OK && zero_need == 0u,
              "morphology gradient workspace zero");
    }
    CHECK(qwimg_morphology(&vs, &vd, &mp, NULL, &diag) == QWI_OK,
          "gradient cross");
    CHECK(memcmp(out, dil_exp, 9u) == 0, "gradient cross equals dilate");
    mp.op = QWI_MORPH_TOPHAT;
    CHECK(qwimg_morphology(&vs, &vd, &mp, NULL, &diag) == QWI_OK, "top-hat");
    CHECK(memcmp(out, plus, 9u) == 0, "top-hat of impulse equals source");
    mp.op = QWI_MORPH_BLACKHAT;
    CHECK(qwimg_morphology(&vs, &vd, &mp, NULL, &diag) == QWI_OK, "black-hat");
    for (i = 0; i < 9; ++i) CHECK(out[i] == 0u, "black-hat is zero");
    /* All-ones rectangle (mask NULL), anchor behavior with width 2. */
    for (i = 0; i < 9; ++i) ones[i] = 255u;
    mk(&vs, ones, 3u, 3u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    mp.op = QWI_MORPH_ERODE; mp.elem.mask = NULL; mp.elem.width = 3u;
    mp.elem.height = 3u; mp.elem.anchor_x = 1u; mp.elem.anchor_y = 1u;
    mp.edge = QWI_EDGE_CLAMP;
    CHECK(qwimg_morphology(&vs, &vd, &mp, NULL, &diag) == QWI_OK,
          "erode uniform clamp");
    for (i = 0; i < 9; ++i) CHECK(out[i] == 255u, "uniform erode stays 255");
    /* Anchor test: 2x1 element anchor (1,0), ZERO. */
    mk(&vs, row, 3u, 1u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    mk(&vd, rowout, 3u, 1u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE);
    mp.elem.width = 2u; mp.elem.height = 1u;
    mp.elem.anchor_x = 1u; mp.elem.anchor_y = 0u; mp.elem.mask = NULL;
    mp.edge = QWI_EDGE_ZERO;
    mp.op = QWI_MORPH_DILATE;
    CHECK(qwimg_morphology(&vs, &vd, &mp, NULL, &diag) == QWI_OK,
          "dilate anchored 2x1");
    CHECK(rowout[0] == 10u && rowout[1] == 20u && rowout[2] == 30u,
          "2x1 anchor dilate values");
    mp.op = QWI_MORPH_ERODE;
    CHECK(qwimg_morphology(&vs, &vd, &mp, NULL, &diag) == QWI_OK,
          "erode anchored 2x1");
    CHECK(rowout[0] == 0u && rowout[1] == 10u && rowout[2] == 20u,
          "2x1 anchor erode values");
    /* U16 and F32 dilation of two samples with 1x2 structure element. */
    for (i = 0; i < 2; ++i) memcpy(u16b + i * 2u, &u16v[i], 2u);
    mk(&vs, u16b, 2u, 1u, 1u, QWI_TYPE_U16, QWI_ALPHA_NONE);
    mk(&vd, u16out, 2u, 1u, 1u, QWI_TYPE_U16, QWI_ALPHA_NONE);
    mp.elem.width = 2u; mp.elem.height = 1u;
    mp.elem.anchor_x = 0u; mp.elem.anchor_y = 0u; mp.elem.mask = NULL;
    mp.op = QWI_MORPH_DILATE;
    CHECK(qwimg_morphology(&vs, &vd, &mp, NULL, &diag) == QWI_OK,
          "U16 dilate");
    memcpy(&u16o[0], u16out, 2u); memcpy(&u16o[1], u16out + 2u, 2u);
    CHECK(u16o[0] == 5000u && u16o[1] == 5000u, "U16 dilate values");
    mk(&vs, fv, 2u, 1u, 1u, QWI_TYPE_F32, QWI_ALPHA_NONE);
    mk(&vd, fo, 2u, 1u, 1u, QWI_TYPE_F32, QWI_ALPHA_NONE);
    CHECK(qwimg_morphology(&vs, &vd, &mp, NULL, &diag) == QWI_OK,
          "F32 dilate");
    CHECK(fo[0] == 0.8f && fo[1] == 0.8f, "F32 dilate values");
    mp.op = QWI_MORPH_ERODE;
    CHECK(qwimg_morphology(&vs, &vd, &mp, NULL, &diag) == QWI_OK,
          "F32 erode");
    CHECK(close_enough((double)fo[0], 0.2, 1e-6) &&
              close_enough((double)fo[1], 0.0, 1e-6),
          "F32 erode values");
    /* RGBA straight: alpha preserved through dilation. */
    for (i = 0; i < 4; ++i) {
        rgba[i * 4 + 0] = (uint8_t)(i * 50u);
        rgba[i * 4 + 1] = (uint8_t)(i * 50u + 10u);
        rgba[i * 4 + 2] = (uint8_t)(i * 50u + 20u);
        rgba[i * 4 + 3] = (uint8_t)(10u + i * 20u);
    }
    mk(&vs, rgba, 2u, 2u, 4u, QWI_TYPE_U8, QWI_ALPHA_STRAIGHT);
    mk(&vd, rgba_out, 2u, 2u, 4u, QWI_TYPE_U8, QWI_ALPHA_STRAIGHT);
    mp.op = QWI_MORPH_DILATE;
    mp.elem.width = 3u; mp.elem.height = 3u;
    mp.elem.anchor_x = 1u; mp.elem.anchor_y = 1u; mp.elem.mask = NULL;
    mp.edge = QWI_EDGE_CLAMP;
    CHECK(qwimg_morphology(&vs, &vd, &mp, NULL, &diag) == QWI_OK,
          "RGBA dilate");
    for (i = 0; i < 4; ++i) {
        CHECK(rgba_out[i * 4 + 3] == rgba[i * 4 + 3],
              "RGBA morphology preserves alpha");
    }
    mp.elem.anchor_x = 3u;
    CHECK(qwimg_morphology(&vs, &vd, &mp, NULL, &diag) ==
              QWI_ERR_INVALID_ARGUMENT,
          "anchor outside structure element rejected");
    {
        uint8_t empty_mask[9];
        memset(empty_mask, 0, sizeof(empty_mask));
        mp.elem.anchor_x = 1u;
        mp.elem.mask = empty_mask;
        CHECK(qwimg_morphology(&vs, &vd, &mp, NULL, &diag) ==
                  QWI_ERR_INVALID_ARGUMENT,
              "empty structure element rejected");
    }
    (void)close_exp;
    (void)dil_exp;
}

int main(void) {
    test_threshold_modes();
    test_morphology();
    return test_summary("binary_test");
}
