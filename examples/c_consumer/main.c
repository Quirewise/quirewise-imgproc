/* Installed-package C11 consumer for Quirewise Imgproc.
 *
 * Built in an empty directory with only find_package(QuirewiseImgproc CONFIG)
 * against an installed prefix; includes only <quirewise/imgproc/imgproc.h>. */

#include <quirewise/imgproc/imgproc.h>

#include <stdint.h>
#include <stdio.h>
#include <string.h>

static int failures = 0;

#define CHECK(cond, msg)                                                     \
    do {                                                                     \
        if (!(cond)) {                                                       \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, msg);    \
            ++failures;                                                      \
        }                                                                    \
    } while (0)

int main(void) {
    uint8_t src[9] = {1, 2, 3, 4, 5, 6, 7, 8, 9};
    uint8_t out[9] = {0};
    QwiView sv, dv;
    QwiBoxParams bp;
    QwiThresholdParams tp;
    QwiDiagnostic diag;
    size_t workspace = 0;

    qwimg_diagnostic_init(&diag);
    CHECK(qwimg_version_number() == 100u && qwimg_abi_version() == 1u,
          "version/ABI");
    CHECK(qwimg_view_init(&sv, src, 3u, 3u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE,
                        0u) == QWI_OK,
          "source view");
    CHECK(qwimg_view_init(&dv, out, 3u, 3u, 1u, QWI_TYPE_U8, QWI_ALPHA_NONE,
                        0u) == QWI_OK,
          "destination view");
    bp.radius_x = 1u;
    bp.radius_y = 1u;
    bp.border = QWI_BORDER_CLAMP;
    CHECK(qwimg_filter_box(&sv, &dv, &bp, NULL, &diag) == QWI_OK,
          "box filter");
    CHECK(out[0] == 2u && out[4] == 5u && out[8] == 8u, "box values");
    CHECK(qwimg_workspace_required(QWI_OP_BOX, &sv, &dv, &bp, &workspace) ==
              QWI_OK && workspace == 0u,
          "box workspace");
    tp.mode = QWI_THRESHOLD_OTSU;
    tp.threshold = 0.0;
    tp.radius = 0u;
    tp.offset = 0.0;
    CHECK(qwimg_workspace_required(QWI_OP_THRESHOLD, &sv, &dv, &tp,
                                 &workspace) == QWI_OK &&
              workspace == 256u * sizeof(uint64_t),
          "Otsu workspace");
    CHECK(qwimg_threshold(&sv, &dv, &tp, NULL, &diag) == QWI_OK,
          "Otsu threshold");
    CHECK(out[0] == 0u && out[3] == 0u && out[4] == 255u && out[5] == 255u &&
              out[8] == 255u,
          "Otsu values");
    {
        uint8_t csrc[4] = {200, 0, 0, 0};
        uint8_t cdst[4] = {10, 20, 30, 40};
        uint8_t maskv[4] = {255, 255, 255, 255};
        QwiView cs, cd, mask;
        QwiMaskCompositeParams cm;
        CHECK(qwimg_view_init(&cs, csrc, 2u, 2u, 1u, QWI_TYPE_U8,
                            QWI_ALPHA_NONE, 0u) == QWI_OK &&
                  qwimg_view_init(&cd, cdst, 2u, 2u, 1u, QWI_TYPE_U8,
                                QWI_ALPHA_NONE, 0u) == QWI_OK &&
                  qwimg_view_init(&mask, maskv, 2u, 2u, 1u, QWI_TYPE_U8,
                                QWI_ALPHA_NONE, 0u) == QWI_OK,
              "masked composite views");
        cm.x = 0;
        cm.y = 0;
        cm.opacity = 255u;
        cm.mask = &mask;
        CHECK(qwimg_composite_masked(&cs, &cd, &cm, NULL, &diag) == QWI_OK,
              "masked composite");
        CHECK(cdst[0] == 200u && cdst[1] == 0u && cdst[2] == 0u &&
                  cdst[3] == 0u,
              "masked composite values");
    }
    {
        uint8_t fsrc[4] = {64, 64, 64, 64};
        uint8_t fdst[4] = {0};
        QwiView fs, fd;
        QwiFlattenIlluminationParams fp;
        QwiScanRotateParams rp;
        size_t need = 0;
        CHECK(qwimg_view_init(&fs, fsrc, 2u, 2u, 1u, QWI_TYPE_U8,
                            QWI_ALPHA_NONE, 0u) == QWI_OK &&
                  qwimg_view_init(&fd, fdst, 2u, 2u, 1u, QWI_TYPE_U8,
                                QWI_ALPHA_NONE, 0u) == QWI_OK,
              "scan views");
        qwimg_flatten_illumination_params_init(&fp);
        CHECK(qwimg_workspace_required(QWI_OP_SCAN_FLATTEN_ILLUMINATION, &fs,
                                     &fd, &fp, &need) == QWI_OK &&
                  need == 3u,
              "flatten workspace");
        CHECK(qwimg_flatten_illumination(&fs, &fd, &fp, NULL, &diag) ==
                  QWI_OK && fdst[0] == 102u && fdst[3] == 102u,
              "flatten old vector");
        qwimg_scan_rotate_params_init(&rp);
        rp.coordinates = QWI_SCAN_COORDS_PIXEL_INDEX;
        CHECK(qwimg_scan_rotate_u8(&fs, &fd, &rp, NULL, &diag) == QWI_OK &&
                  fdst[0] == 64u,
              "scan rotate identity");
    }
    if (failures != 0) {
        fprintf(stderr, "imgproc C consumer: %d failure(s)\n", failures);
        return 1;
    }
    printf("quirewise-imgproc C consumer: %s abi=%u\n",
           qwimg_version_string(), (unsigned)qwimg_abi_version());
    printf("imgproc C consumer passed\n");
    return 0;
}
