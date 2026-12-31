// Installed-package C++17 consumer for Quirewise Imgproc.
// Uses only <quirewise/imgproc/imgproc.h> from an installed prefix.

#include <quirewise/imgproc/imgproc.h>

#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iostream>

namespace {
int failures = 0;

void check(bool cond, const char *msg) {
    if (!cond) {
        std::cerr << "FAIL: " << msg << "\n";
        ++failures;
    }
}
} // namespace

int main() {
    std::array<std::uint8_t, 9> src{1, 2, 3, 4, 5, 6, 7, 8, 9};
    std::array<std::uint8_t, 9> dst{};
    QwiView sv{};
    QwiView dv{};
    QwiBrightnessParams bp{0.1};
    QwiDiagnostic diag{};
    qwimg_diagnostic_init(&diag);
    check(qwimg_abi_version() == 1u, "abi 1");
    check(qwimg_view_init(&sv, src.data(), 3, 3, 1, QWI_TYPE_U8,
                        QWI_ALPHA_NONE, 0) == QWI_OK,
          "source view");
    check(qwimg_view_init(&dv, dst.data(), 3, 3, 1, QWI_TYPE_U8,
                        QWI_ALPHA_NONE, 0) == QWI_OK,
          "destination view");
    check(qwimg_enhance_brightness(&sv, &dv, &bp, nullptr, &diag) == QWI_OK,
          "brightness");
    check(dst[0] == 27u && dst[8] == 35u, "brightness values");

    // A 2x2 U16 image scaled to 1x1 with bilinear sampling gives 2500.
    std::array<std::uint16_t, 4> s16{1000, 2000, 3000, 4000};
    std::array<std::uint16_t, 1> d16{};
    QwiView v16s{}, v16d{};
    QwiScaleParams sp{QWI_SAMPLE_BILINEAR, QWI_EDGE_CLAMP};
    check(qwimg_view_init(&v16s, s16.data(), 2, 2, 1, QWI_TYPE_U16,
                        QWI_ALPHA_NONE, 0) == QWI_OK &&
              qwimg_view_init(&v16d, d16.data(), 1, 1, 1, QWI_TYPE_U16,
                            QWI_ALPHA_NONE, 0) == QWI_OK,
          "U16 views");
    check(qwimg_scale(&v16s, &v16d, &sp, nullptr, &diag) == QWI_OK,
          "U16 bilinear scale");
    check(d16[0] == 2500u, "U16 bilinear value");

    // Float bilinear with the same geometry.
    std::array<float, 4> sf{0.1f, 0.2f, 0.3f, 0.4f};
    std::array<float, 1> df{};
    QwiView vfs{}, vfd{};
    check(qwimg_view_init(&vfs, sf.data(), 2, 2, 1, QWI_TYPE_F32,
                        QWI_ALPHA_NONE, 0) == QWI_OK &&
              qwimg_view_init(&vfd, df.data(), 1, 1, 1, QWI_TYPE_F32,
                            QWI_ALPHA_NONE, 0) == QWI_OK,
          "F32 views");
    check(qwimg_scale(&vfs, &vfd, &sp, nullptr, &diag) == QWI_OK,
          "F32 bilinear scale");
    check(std::fabs(static_cast<double>(df[0]) - 0.25) < 1e-6,
          "F32 bilinear value");

    // Perspective identity is accepted for U8.
    std::array<std::uint8_t, 4> psrc{10, 20, 30, 40};
    std::array<std::uint8_t, 4> pdst{};
    QwiView pvs{}, pvd{};
    QwiPerspectiveParams pp{{1, 0, 0, 0, 1, 0, 0, 0, 1},
                           QWI_SAMPLE_NEAREST, QWI_EDGE_CLAMP};
    check(qwimg_view_init(&pvs, psrc.data(), 2, 2, 1, QWI_TYPE_U8,
                        QWI_ALPHA_NONE, 0) == QWI_OK &&
              qwimg_view_init(&pvd, pdst.data(), 2, 2, 1, QWI_TYPE_U8,
                            QWI_ALPHA_NONE, 0) == QWI_OK,
          "perspective views");
    check(qwimg_perspective(&pvs, &pvd, &pp, nullptr, &diag) == QWI_OK,
          "perspective identity");
    check(std::memcmp(psrc.data(), pdst.data(), 4) == 0,
          "perspective identity copies");

    if (failures != 0) {
        std::cerr << "imgproc C++ consumer: " << failures << " failure(s)\n";
        return 1;
    }
    std::cout << "quirewise-imgproc C++ consumer: " << qwimg_version_string()
              << " abi=" << qwimg_abi_version() << "\n";
    std::cout << "imgproc C++ consumer passed\n";
    return 0;
}
