/* Geometry tests: canonical sizes, lossless copies/rotations, sampling modes,
 * Pixel delegation equivalence, perspective/remap equivalence and tiling. */

#include "test_util.h"

#include <quirewise/pixel/pixel.h>
#include <limits.h>

static void u8_view(QwiView *v, void *data, uint32_t w, uint32_t h,
                    uint32_t ch, QwiAlphaMode a) {
    CHECK(qwimg_view_init(v, data, w, h, ch, QWI_TYPE_U8, a, 0u) == QWI_OK,
          "u8 view init");
}
static void u16_view(QwiView *v, void *data, uint32_t w, uint32_t h,
                     uint32_t ch, QwiAlphaMode a) {
    CHECK(qwimg_view_init(v, data, w, h, ch, QWI_TYPE_U16, a, 0u) == QWI_OK,
          "u16 view init");
}
static void f32_view(QwiView *v, void *data, uint32_t w, uint32_t h,
                     uint32_t ch, QwiAlphaMode a) {
    CHECK(qwimg_view_init(v, data, w, h, ch, QWI_TYPE_F32, a, 0u) == QWI_OK,
          "f32 view init");
}

static void test_sizes(void) {
    uint32_t out = 0;
    QwiSize sizes[8];
    uint32_t count = 0;
    CHECK(qwimg_scale_size(24u, 5u, 7u, &out) == QWI_OK && out == 17u,
          "24*5/7 canonical round");
    CHECK(qwimg_scale_size(10u, 1u, 2u, &out) == QWI_OK && out == 5u,
          "10/2");
    CHECK(qwimg_scale_size(5u, 1u, 2u, &out) == QWI_OK && out == 3u,
          "ceil half 5");
    CHECK(qwimg_scale_size(2u, 1u, 2u, &out) == QWI_OK && out == 1u,
          "ceil half 2");
    CHECK(qwimg_scale_size(1u, 1u, 2u, &out) == QWI_OK && out == 1u,
          "minimum 1");
    CHECK(qwimg_scale_size(3u, 1u, 2u, &out) == QWI_OK && out == 2u,
          "ceil half 3");
    CHECK(qwimg_scale_size(1u, 1u, 0u, &out) == QWI_ERR_INVALID_ARGUMENT,
          "zero denominator rejected");
    CHECK(qwimg_scale_size(UINT32_MAX, UINT32_MAX, 1u, &out) ==
              QWI_ERR_OVERFLOW,
          "64-bit overflow rejected");
    CHECK(qwimg_pyramid_plan(5u, 3u, 4u, sizes, &count) == QWI_OK &&
              count == 4u,
          "pyramid plan count");
    CHECK(sizes[0].width == 5u && sizes[0].height == 3u &&
              sizes[1].width == 3u && sizes[1].height == 2u &&
              sizes[2].width == 2u && sizes[2].height == 1u &&
              sizes[3].width == 1u && sizes[3].height == 1u,
          "pyramid plan dimensions");
    CHECK(qwimg_pyramid_plan(5u, 3u, 8u, sizes, &count) == QWI_OK &&
              count == 4u,
          "pyramid plan stops at 1x1");
    CHECK(qwimg_pyramid_plan(5u, 3u, 0u, sizes, &count) ==
              QWI_ERR_INVALID_ARGUMENT,
          "pyramid zero levels rejected");
}

static void test_crop(void) {
    uint8_t src_data[12];
    uint8_t dst_data[4];
    uint8_t ref[4];
    uint8_t u16_src[24];
    uint8_t f32_src[16];
    uint8_t f32_dst[8];
    float *fs;
    float *fd;
    QwiView src, dst;
    QwiRect r;
    QwiDiagnostic diag;
    int i;
    QwPixelImage simg, dimg;
    uint16_t v16;
    for (i = 0; i < 12; ++i) src_data[i] = (uint8_t)i;
    memset(dst_data, 0xA5, sizeof(dst_data));
    u8_view(&src, src_data, 4u, 3u, 1u, QWI_ALPHA_NONE);
    u8_view(&dst, dst_data, 2u, 2u, 1u, QWI_ALPHA_NONE);
    r.x = 1u; r.y = 1u; r.width = 2u; r.height = 2u;
    qwimg_diagnostic_init(&diag);
    CHECK(qwimg_crop(&src, &dst, &r, NULL, &diag) == QWI_OK, "U8 crop ok");
    CHECK(dst_data[0] == 5u && dst_data[1] == 6u && dst_data[2] == 9u &&
              dst_data[3] == 10u,
          "U8 crop hand values");
    CHECK(diag.loss_flags == 0u, "crop lossless");
    u8_view(&src, src_data, 4u, 3u, 1u, QWI_ALPHA_NONE);
    u8_view(&dst, ref, 2u, 2u, 1u, QWI_ALPHA_NONE);
    memset(&simg, 0, sizeof(simg));
    memset(&dimg, 0, sizeof(dimg));
    simg.pixels = src_data; simg.stride = 4u; simg.size = 12u;
    simg.width = 4u; simg.height = 3u; simg.format = QW_PIXEL_GRAY8;
    dimg.pixels = ref; dimg.stride = 2u; dimg.size = 4u;
    dimg.width = 2u; dimg.height = 2u; dimg.format = QW_PIXEL_GRAY8;
    CHECK(qwpixel_crop(&simg, &dimg, 1, 1, 2u, 2u) == QW_PIXEL_OK,
          "Pixel crop reference");
    CHECK(memcmp(dst_data, ref, 4u) == 0, "U8 crop equals Pixel crop");
    r.x = 3u;
    CHECK(qwimg_crop(&src, &dst, &r, NULL, &diag) == QWI_ERR_INVALID_ARGUMENT,
          "crop out of bounds rejected");
    /* U16 crop with guard bytes after destination. */
    memset(u16_src, 0, sizeof(u16_src));
    for (i = 0; i < 12; ++i) {
        uint16_t x = (uint16_t)(i * 1000 + 7);
        memcpy(u16_src + i * 2u, &x, 2u);
    }
    u16_view(&src, u16_src, 4u, 3u, 1u, QWI_ALPHA_NONE);
    {
        struct { uint8_t data[8]; uint8_t guard[8]; } u16dst;
        memset(&u16dst, 0xCC, sizeof(u16dst));
        u16_view(&dst, u16dst.data, 2u, 2u, 1u, QWI_ALPHA_NONE);
        r.x = 1u; r.y = 1u; r.width = 2u; r.height = 2u;
        CHECK(qwimg_crop(&src, &dst, &r, NULL, &diag) == QWI_OK,
              "U16 crop ok");
        memcpy(&v16, u16dst.data + 0, 2u); CHECK(v16 == 5007u, "U16 crop [0]");
        memcpy(&v16, u16dst.data + 2, 2u); CHECK(v16 == 6007u, "U16 crop [1]");
        memcpy(&v16, u16dst.data + 4, 2u); CHECK(v16 == 9007u, "U16 crop [2]");
        memcpy(&v16, u16dst.data + 6, 2u); CHECK(v16 == 10007u, "U16 crop [3]");
        for (i = 0; i < 8; ++i) CHECK(u16dst.guard[i] == 0xCCu, "U16 guard");
    }
    /* F32 crop exact bit copy. */
    fs = (float *)(void *)f32_src;
    fd = (float *)(void *)f32_dst;
    for (i = 0; i < 4; ++i) fs[i] = (float)(i + 1) / 8.0f;
    f32_view(&src, f32_src, 2u, 2u, 1u, QWI_ALPHA_NONE);
    f32_view(&dst, f32_dst, 1u, 2u, 1u, QWI_ALPHA_NONE);
    r.x = 1u; r.y = 0u; r.width = 1u; r.height = 2u;
    CHECK(qwimg_crop(&src, &dst, &r, NULL, &diag) == QWI_OK, "F32 crop");
    CHECK(fd[0] == 0.25f && fd[1] == 0.5f, "F32 crop values");
}

static void test_flip_rotate90(void) {
    uint8_t src[6] = {1, 2, 3, 4, 5, 6};
    uint8_t dst[6];
    uint8_t ref[6];
    QwiView sv, dv;
    QwiDiagnostic diag;
    int i;
    u8_view(&sv, src, 3u, 2u, 1u, QWI_ALPHA_NONE);
    u8_view(&dv, dst, 3u, 2u, 1u, QWI_ALPHA_NONE);
    qwimg_diagnostic_init(&diag);
    CHECK(qwimg_flip(&sv, &dv, QWI_FLIP_HORIZONTAL, NULL, &diag) == QWI_OK,
          "flip horizontal");
    memcpy(ref, dst, 6u);
    CHECK(ref[0] == 3u && ref[1] == 2u && ref[2] == 1u && ref[3] == 6u &&
              ref[4] == 5u && ref[5] == 4u,
          "flip horizontal values");
    CHECK(qwimg_flip(&sv, &dv, QWI_FLIP_VERTICAL, NULL, &diag) == QWI_OK,
          "flip vertical");
    memcpy(ref, dst, 6u);
    CHECK(ref[0] == 4u && ref[1] == 5u && ref[2] == 6u && ref[3] == 1u &&
              ref[4] == 2u && ref[5] == 3u,
          "flip vertical values");
    CHECK(qwimg_flip(&sv, &dv, QWI_FLIP_BOTH, NULL, &diag) == QWI_OK,
          "flip both");
    memcpy(ref, dst, 6u);
    CHECK(ref[0] == 6u && ref[1] == 5u && ref[2] == 4u && ref[3] == 3u &&
              ref[4] == 2u && ref[5] == 1u,
          "flip both values");
    CHECK(qwimg_flip(&sv, &dv, (QwiFlipAxis)99, NULL, &diag) ==
              QWI_ERR_INVALID_ARGUMENT,
          "unknown flip axis rejected");
    /* Rotate 90: 3x2 -> 2x3 = [[4,1],[5,2],[6,3]]. */
    u8_view(&dv, dst, 2u, 3u, 1u, QWI_ALPHA_NONE);
    CHECK(qwimg_rotate90(&sv, &dv, 1, NULL, &diag) == QWI_OK, "rotate90 cw");
    memcpy(ref, dst, 6u);
    CHECK(ref[0] == 4u && ref[1] == 1u && ref[2] == 5u && ref[3] == 2u &&
              ref[4] == 6u && ref[5] == 3u,
          "rotate90 cw values");
    u8_view(&dv, dst, 3u, 2u, 1u, QWI_ALPHA_NONE);
    CHECK(qwimg_rotate90(&sv, &dv, 2, NULL, &diag) == QWI_OK, "rotate90 twice");
    memcpy(ref, dst, 6u);
    CHECK(ref[0] == 6u && ref[1] == 5u && ref[2] == 4u && ref[3] == 3u &&
              ref[4] == 2u && ref[5] == 1u,
          "rotate90 twice values");
    u8_view(&dv, dst, 2u, 3u, 1u, QWI_ALPHA_NONE);
    CHECK(qwimg_rotate90(&sv, &dv, 3, NULL, &diag) == QWI_OK, "rotate90 ccw");
    memcpy(ref, dst, 6u);
    CHECK(ref[0] == 3u && ref[1] == 6u && ref[2] == 2u && ref[3] == 5u &&
              ref[4] == 1u && ref[5] == 4u,
          "rotate90 ccw values");
    CHECK(qwimg_rotate90(&sv, &dv, -1, NULL, &diag) == QWI_OK, "rotate90 -1");
    CHECK(memcmp(dst, ref, 6u) == 0, "rotate90 -1 equals 3 turns");
    {
        uint8_t a[16], b[16];
        QwiView va, vb;
        int turns;
        for (i = 0; i < 16; ++i) a[i] = (uint8_t)(i * 11u + 1u);
        for (i = 0; i < 16; ++i) b[i] = 0u;
        u8_view(&va, a, 4u, 4u, 1u, QWI_ALPHA_NONE);
        for (turns = 0; turns < 4; ++turns) {
            u8_view(&vb, b, 4u, 4u, 1u, QWI_ALPHA_NONE);
            CHECK(qwimg_rotate90(&va, &vb, 1, NULL, &diag) == QWI_OK,
                  "four rotations step");
            memcpy(a, b, 16u);
        }
        CHECK(memcmp(a, b, 16u) == 0, "four rotations return same buffer");
    }
    {
        uint8_t orig[16], p1[16], p2[16];
        QwiView v0, v1, v2;
        for (i = 0; i < 16; ++i) orig[i] = (uint8_t)(i * 11u + 1u);
        u8_view(&v0, orig, 4u, 4u, 1u, QWI_ALPHA_NONE);
        u8_view(&v1, p1, 4u, 4u, 1u, QWI_ALPHA_NONE);
        u8_view(&v2, p2, 4u, 4u, 1u, QWI_ALPHA_NONE);
        CHECK(qwimg_rotate90(&v0, &v1, 1, NULL, &diag) == QWI_OK &&
                  qwimg_rotate90(&v1, &v2, 1, NULL, &diag) == QWI_OK &&
                  qwimg_rotate90(&v2, &v1, 1, NULL, &diag) == QWI_OK &&
                  qwimg_rotate90(&v1, &v2, 1, NULL, &diag) == QWI_OK,
              "rotate90 four calls");
        CHECK(memcmp(p2, orig, 16u) == 0, "rotate90^4 exact restore");
    }
    {
        uint8_t rgba[16], out[16];
        QwiView va, vb;
        for (i = 0; i < 16; ++i) rgba[i] = (uint8_t)(i * 9u + 4u);
        u8_view(&va, rgba, 2u, 2u, 4u, QWI_ALPHA_STRAIGHT);
        u8_view(&vb, out, 2u, 2u, 4u, QWI_ALPHA_STRAIGHT);
        CHECK(qwimg_rotate90(&va, &vb, 2, NULL, &diag) == QWI_OK,
              "RGBA rotate90");
        CHECK(out[0] == rgba[12] && out[3] == rgba[15] && out[4] == rgba[8],
              "RGBA samples copied exactly");
    }
}

static void test_rotate90_specialized_paths(void) {
    static const struct {
        QwiSampleType type;
        uint32_t channels;
        QwiAlphaMode alpha;
    } formats[9] = {
        { QWI_TYPE_U8, 1u, QWI_ALPHA_NONE },
        { QWI_TYPE_U8, 3u, QWI_ALPHA_NONE },
        { QWI_TYPE_U8, 4u, QWI_ALPHA_STRAIGHT },
        { QWI_TYPE_U16, 1u, QWI_ALPHA_NONE },
        { QWI_TYPE_U16, 3u, QWI_ALPHA_NONE },
        { QWI_TYPE_U16, 4u, QWI_ALPHA_PREMULTIPLIED },
        { QWI_TYPE_F32, 1u, QWI_ALPHA_NONE },
        { QWI_TYPE_F32, 3u, QWI_ALPHA_NONE },
        { QWI_TYPE_F32, 4u, QWI_ALPHA_STRAIGHT }
    };
    const uint32_t width = 5u;
    const uint32_t height = 3u;
    const size_t src_pad = 5u;
    const size_t dst_pad = 7u;
    uint8_t srcbuf[512];
    uint8_t dstbuf[512];
    uint8_t tight[512];
    uint8_t original[512];
    uint8_t current[512];
    uint8_t next[512];
    uint8_t identity[512];
    QwiView src, dst;
    QwiDiagnostic diag;
    size_t f;
    uint32_t i;
    for (i = 0u; i < sizeof(srcbuf); ++i) {
        srcbuf[i] = (uint8_t)(i * 37u + 11u);
        dstbuf[i] = 0xA5u;
    }
    for (f = 0u; f < sizeof(formats) / sizeof(formats[0]); ++f) {
        size_t pb = qwimg_type_size(formats[f].type) * formats[f].channels;
        size_t src_stride = (size_t)width * pb + src_pad;
        size_t tight_bytes = (size_t)width * (size_t)height * pb;
        int turns;
        CHECK(pb == 1u || pb == 2u || pb == 3u || pb == 4u || pb == 6u ||
                  pb == 8u || pb == 12u || pb == 16u,
              "rotate90 test pixel width covered");
        CHECK(qwimg_view_init(&src, srcbuf, width, height,
                             formats[f].channels, formats[f].type,
                             formats[f].alpha, src_stride) == QWI_OK,
              "rotate90 padded source view");
        for (turns = 0; turns < 4; ++turns) {
            uint32_t dw = (turns & 1) != 0 ? height : width;
            uint32_t dh = (turns & 1) != 0 ? width : height;
            size_t dst_stride = (size_t)dw * pb + dst_pad;
            uint32_t dx;
            uint32_t dy;
            memset(dstbuf, 0xA5, sizeof(dstbuf));
            CHECK(qwimg_view_init(&dst, dstbuf, dw, dh,
                                 formats[f].channels, formats[f].type,
                                 formats[f].alpha, dst_stride) == QWI_OK,
                  "rotate90 padded destination view");
            qwimg_diagnostic_init(&diag);
            CHECK(qwimg_rotate90(&src, &dst, turns, NULL, &diag) == QWI_OK,
                  "rotate90 typed padded success");
            CHECK(diag.loss_flags == 0u, "rotate90 lossless diagnostic");
            for (dy = 0u; dy < dh; ++dy) {
                for (dx = 0u; dx < dw; ++dx) {
                    uint32_t sx;
                    uint32_t sy;
                    if (turns == 0) {
                        sx = dx; sy = dy;
                    } else if (turns == 1) {
                        sx = dy; sy = height - 1u - dx;
                    } else if (turns == 2) {
                        sx = width - 1u - dx; sy = height - 1u - dy;
                    } else {
                        sx = width - 1u - dy; sy = dx;
                    }
                    CHECK(memcmp(dstbuf + (size_t)dy * dst_stride +
                                     (size_t)dx * pb,
                                 srcbuf + (size_t)sy * src_stride +
                                     (size_t)sx * pb,
                                 pb) == 0,
                          "rotate90 typed pixel equals reference");
                }
                for (i = (uint32_t)((size_t)dw * pb);
                     i < (uint32_t)dst_stride; ++i) {
                    CHECK(dstbuf[(size_t)dy * dst_stride + i] == 0xA5u,
                          "rotate90 leaves destination row padding untouched");
                }
            }
        }
        /* Four quarter turns restore the exact active samples for every
         * supported type/channel/alpha combination. */
        for (i = 0u; i < (uint32_t)tight_bytes; ++i) {
            uint32_t sy = i / (width * (uint32_t)pb);
            uint32_t sx = (i % (width * (uint32_t)pb)) / (uint32_t)pb;
            uint32_t within = (i % (uint32_t)pb);
            tight[i] = srcbuf[(size_t)sy * src_stride + (size_t)sx * pb +
                              within];
        }
        memcpy(original, tight, tight_bytes);
        memcpy(current, tight, tight_bytes);
        memcpy(identity, tight, tight_bytes);
        for (turns = 0; turns < 4; ++turns) {
            uint32_t cw = (turns & 1) != 0 ? height : width;
            uint32_t ch = (turns & 1) != 0 ? width : height;
            uint32_t nw = (turns & 1) != 0 ? width : height;
            uint32_t nh = (turns & 1) != 0 ? height : width;
            CHECK(qwimg_view_init(&src, current, cw, ch,
                                 formats[f].channels, formats[f].type,
                                 formats[f].alpha, 0u) == QWI_OK &&
                      qwimg_view_init(&dst, next, nw, nh,
                                      formats[f].channels, formats[f].type,
                                      formats[f].alpha, 0u) == QWI_OK,
                  "rotate90 four-turn views");
            CHECK(qwimg_rotate90(&src, &dst, 1, NULL, &diag) == QWI_OK,
                  "rotate90 four-turn step");
            memcpy(current, next, tight_bytes);
        }
        CHECK(memcmp(current, original, tight_bytes) == 0,
              "rotate90 four turns restore exact samples");
        /* INT_MIN modulo 4 is a lossless identity for the same dimensions. */
        CHECK(qwimg_view_init(&src, identity, width, height,
                             formats[f].channels, formats[f].type,
                             formats[f].alpha, 0u) == QWI_OK &&
                  qwimg_view_init(&dst, next, width, height,
                                  formats[f].channels, formats[f].type,
                                  formats[f].alpha, 0u) == QWI_OK,
              "rotate90 INT_MIN views");
        memset(next, 0x5A, sizeof(next));
        CHECK(qwimg_rotate90(&src, &dst, INT_MIN, NULL, &diag) == QWI_OK,
              "rotate90 INT_MIN identity succeeds");
        CHECK(memcmp(next, identity, tight_bytes) == 0,
              "rotate90 INT_MIN copies exact samples");
    }
    (void)tight;
}

typedef struct RotateCancelState {
    int calls;
    int cancel_on_call;
} RotateCancelState;

static int rotate_cancel_cb(void *user) {
    RotateCancelState *state = (RotateCancelState *)user;
    state->calls++;
    return state->cancel_on_call > 0 &&
           state->calls >= state->cancel_on_call;
}

static void test_rotate90_contract(void) {
    uint8_t srcbuf[4u * 3u * 4u];
    uint8_t dstbuf[4u * 4u * 4u];
    QwiView src, dst;
    QwiOptions opts;
    QwiDiagnostic diag;
    RotateCancelState cs;
    uint32_t i;
    for (i = 0u; i < sizeof(srcbuf); ++i) {
        srcbuf[i] = (uint8_t)(i * 29u + 3u);
    }
    CHECK(qwimg_view_init(&src, srcbuf, 4u, 3u, 4u, QWI_TYPE_U8,
                         QWI_ALPHA_STRAIGHT, 0u) == QWI_OK,
          "rotate90 contract source");
    /* Pre-start cancellation leaves the destination untouched. */
    memset(dstbuf, 0xA5, sizeof(dstbuf));
    CHECK(qwimg_view_init(&dst, dstbuf, 3u, 4u, 4u, QWI_TYPE_U8,
                         QWI_ALPHA_STRAIGHT, 0u) == QWI_OK,
          "rotate90 contract destination");
    qwimg_options_init(&opts);
    cs.calls = 0;
    cs.cancel_on_call = 1;
    opts.cancel = rotate_cancel_cb;
    opts.cancel_context = &cs;
    qwimg_diagnostic_init(&diag);
    CHECK(qwimg_rotate90(&src, &dst, 1, &opts, &diag) == QWI_ERR_CANCELLED,
          "rotate90 pre-start cancel");
    CHECK(diag.code == QWI_DIAG_CANCELLED,
          "rotate90 pre-start cancel diagnostic");
    for (i = 0u; i < sizeof(dstbuf); ++i) {
        CHECK(dstbuf[i] == 0xA5u, "rotate90 pre-start cancel preserves dst");
    }
    /* After one row is written, cancellation zeroes the entire destination. */
    memset(dstbuf, 0xA5, sizeof(dstbuf));
    cs.calls = 0;
    cs.cancel_on_call = 3; /* preflight, row 0, then cancel at row 1 */
    qwimg_diagnostic_init(&diag);
    CHECK(qwimg_rotate90(&src, &dst, 1, &opts, &diag) == QWI_ERR_CANCELLED,
          "rotate90 mid-run cancel");
    CHECK(diag.code == QWI_DIAG_CANCELLED,
          "rotate90 mid-run cancel diagnostic");
    for (i = 0u; i < dst.size; ++i) {
        CHECK(dstbuf[i] == 0u, "rotate90 mid-run cancel zeroes destination");
    }
    CHECK(qwimg_rotate90(&src, &dst, 1, NULL, &diag) == QWI_OK,
          "rotate90 retry after cancel succeeds");
    /* Budget gates run before any write. */
    memset(dstbuf, 0xA5, sizeof(dstbuf));
    qwimg_options_init(&opts);
    opts.max_pixels = 11u;
    qwimg_diagnostic_init(&diag);
    CHECK(qwimg_rotate90(&src, &dst, 1, &opts, &diag) ==
              QWI_ERR_RESOURCE_LIMIT,
          "rotate90 max_pixels budget rejected");
    for (i = 0u; i < sizeof(dstbuf); ++i) {
        CHECK(dstbuf[i] == 0xA5u, "rotate90 pixel budget preserves dst");
    }
    qwimg_options_init(&opts);
    opts.max_bytes = src.size + dst.size - 1u;
    qwimg_diagnostic_init(&diag);
    CHECK(qwimg_rotate90(&src, &dst, 1, &opts, &diag) ==
              QWI_ERR_RESOURCE_LIMIT,
          "rotate90 max_bytes budget rejected");
    for (i = 0u; i < sizeof(dstbuf); ++i) {
        CHECK(dstbuf[i] == 0xA5u, "rotate90 byte budget preserves dst");
    }
    /* Odd turns require swapped dimensions; failure is pre-write. */
    CHECK(qwimg_view_init(&dst, dstbuf, 4u, 4u, 4u, QWI_TYPE_U8,
                         QWI_ALPHA_STRAIGHT, 0u) == QWI_OK,
          "rotate90 wrong-dimension destination");
    memset(dstbuf, 0xA5, sizeof(dstbuf));
    qwimg_diagnostic_init(&diag);
    CHECK(qwimg_rotate90(&src, &dst, 1, NULL, &diag) ==
              QWI_ERR_INVALID_ARGUMENT,
          "rotate90 odd turn dimension mismatch rejected");
    for (i = 0u; i < sizeof(dstbuf); ++i) {
        CHECK(dstbuf[i] == 0xA5u, "rotate90 dimension failure preserves dst");
    }
    /* In-place overlap is rejected before writing. */
    CHECK(qwimg_view_init(&dst, srcbuf, 4u, 3u, 4u, QWI_TYPE_U8,
                         QWI_ALPHA_STRAIGHT, 0u) == QWI_OK,
          "rotate90 alias destination");
    {
        uint8_t before[sizeof(srcbuf)];
        memcpy(before, srcbuf, sizeof(srcbuf));
        qwimg_diagnostic_init(&diag);
        CHECK(qwimg_rotate90(&src, &dst, 2, NULL, &diag) == QWI_ERR_ALIAS,
              "rotate90 alias rejected");
        CHECK(memcmp(before, srcbuf, sizeof(srcbuf)) == 0,
              "rotate90 alias preserves source");
    }
}

static void test_scale_modes(void) {
    uint8_t src_data[16];
    uint8_t dst_data[16];
    uint8_t ref_data[16];
    QwiView src, dst;
    QwiScaleParams sp;
    QwiDiagnostic diag;
    QwPixelImage simg, dimg;
    QwPixelAffine aff;
    QwPixelSampleOptions popts;
    int i;
    float fsrc[4] = {0.1f, 0.2f, 0.3f, 0.4f};
    float fdst[1] = {0.0f};
    float *fp;
    uint16_t usrc[4] = {1000u, 2000u, 3000u, 4000u};
    uint16_t udst[1] = {0u};
    for (i = 0; i < 16; ++i) src_data[i] = (uint8_t)((i % 4u) + 10u * (i / 4u));
    u8_view(&src, src_data, 4u, 4u, 1u, QWI_ALPHA_NONE);
    u8_view(&dst, dst_data, 2u, 2u, 1u, QWI_ALPHA_NONE);
    sp.mode = QWI_SAMPLE_NEAREST;
    sp.edge = QWI_EDGE_CLAMP;
    qwimg_diagnostic_init(&diag);
    CHECK(qwimg_scale(&src, &dst, &sp, NULL, &diag) == QWI_OK, "scale nearest");
    CHECK(dst_data[0] == 11u && dst_data[1] == 13u && dst_data[2] == 31u &&
              dst_data[3] == 33u,
          "scale nearest canonical samples");
    CHECK(diag.loss_flags == 0u, "nearest exact no loss flags");
    memset(&simg, 0, sizeof(simg));
    memset(&dimg, 0, sizeof(dimg));
    simg.pixels = src_data; simg.stride = 4u; simg.size = 16u;
    simg.width = 4u; simg.height = 4u; simg.format = QW_PIXEL_GRAY8;
    dimg.pixels = ref_data; dimg.stride = 2u; dimg.size = 4u;
    dimg.width = 2u; dimg.height = 2u; dimg.format = QW_PIXEL_GRAY8;
    aff.m00 = 2.0; aff.m01 = 0.0; aff.m02 = 0.0;
    aff.m10 = 0.0; aff.m11 = 2.0; aff.m12 = 0.0;
    memset(&popts, 0, sizeof(popts));
    popts.struct_size = sizeof(popts);
    popts.mode = QW_PIXEL_SAMPLE_NEAREST;
    popts.edge = QW_PIXEL_EDGE_CLAMP;
    CHECK(qwpixel_sample_affine(&simg, &dimg, &aff, &popts) == QW_PIXEL_OK,
          "Pixel direct nearest");
    CHECK(memcmp(dst_data, ref_data, 4u) == 0, "scale equals Pixel");
    /* Bilinear hand vector: 2x2 -> 1x1 at source centre gives 25. */
    {
        uint8_t s2[4] = {10, 20, 30, 40};
        uint8_t d1[1] = {0};
        QwiView vs, vd;
        u8_view(&vs, s2, 2u, 2u, 1u, QWI_ALPHA_NONE);
        u8_view(&vd, d1, 1u, 1u, 1u, QWI_ALPHA_NONE);
        sp.mode = QWI_SAMPLE_BILINEAR;
        CHECK(qwimg_scale(&vs, &vd, &sp, NULL, &diag) == QWI_OK,
              "bilinear 1x1");
        CHECK(d1[0] == 25u, "bilinear hand 25");
        CHECK((diag.loss_flags & QWI_LOSS_INTERPOLATION) != 0u &&
                  (diag.loss_flags & QWI_LOSS_QUANTIZATION) != 0u,
              "bilinear loss flags");
    }
    /* AREA U8: 4x4 -> 2x2 block means 5.5,7.5,25.5,27.5 -> 6,8,26,28. */
    {
        uint8_t d2[4] = {0};
        QwiView vd;
        u8_view(&vd, d2, 2u, 2u, 1u, QWI_ALPHA_NONE);
        sp.mode = QWI_SAMPLE_AREA;
        CHECK(qwimg_scale(&src, &vd, &sp, NULL, &diag) == QWI_OK,
              "AREA scale U8");
        CHECK(d2[0] == 6u && d2[1] == 8u && d2[2] == 26u && d2[3] == 28u,
              "AREA hand block means");
    }
    /* U16 bilinear and nearest. */
    u16_view(&src, usrc, 2u, 2u, 1u, QWI_ALPHA_NONE);
    u16_view(&dst, udst, 1u, 1u, 1u, QWI_ALPHA_NONE);
    sp.mode = QWI_SAMPLE_BILINEAR;
    CHECK(qwimg_scale(&src, &dst, &sp, NULL, &diag) == QWI_OK, "U16 bilinear");
    CHECK(udst[0] == 2500u, "U16 bilinear hand 2500");
    /* F32 bilinear. */
    f32_view(&src, fsrc, 2u, 2u, 1u, QWI_ALPHA_NONE);
    f32_view(&dst, fdst, 1u, 1u, 1u, QWI_ALPHA_NONE);
    sp.mode = QWI_SAMPLE_BILINEAR;
    CHECK(qwimg_scale(&src, &dst, &sp, NULL, &diag) == QWI_OK, "F32 bilinear");
    fp = fdst;
    CHECK(close_enough((double)fp[0], 0.25, 1e-6), "F32 bilinear hand 0.25");
    /* U16 AREA is unsupported. */
    u16_view(&src, usrc, 2u, 2u, 1u, QWI_ALPHA_NONE);
    u16_view(&dst, udst, 1u, 1u, 1u, QWI_ALPHA_NONE);
    sp.mode = QWI_SAMPLE_AREA;
    CHECK(qwimg_scale(&src, &dst, &sp, NULL, &diag) == QWI_ERR_UNSUPPORTED,
          "U16 AREA unsupported");
    sp.edge = QWI_EDGE_REFLECT;
    sp.mode = QWI_SAMPLE_BILINEAR;
    CHECK(qwimg_scale(&src, &dst, &sp, NULL, &diag) ==
              QWI_ERR_INVALID_ARGUMENT,
          "REFLECT invalid for sampling");
}

static void test_affine_rotate_perspective(void) {
    uint8_t src_data[16];
    uint8_t dst_data[9];
    uint8_t ref_data[9];
    double mx[9];
    double my[9];
    QwiView src, dst;
    QwiAffineParams ap;
    QwiPerspectiveParams pp;
    QwiRemapParams rp;
    QwiRotateParams rotp;
    QwiDiagnostic diag;
    QwgMatrix m;
    QwgMatrix mt;
    QwgMatrix tmp;
    int i;
    for (i = 0; i < 16; ++i) src_data[i] = (uint8_t)(i * 7u + 2u);
    u8_view(&src, src_data, 4u, 4u, 1u, QWI_ALPHA_NONE);
    u8_view(&dst, dst_data, 3u, 3u, 1u, QWI_ALPHA_NONE);
    memset(&diag, 0, sizeof(diag));
    qwimg_diagnostic_init(&diag);
    m = qwg_matrix_scale(1.125, 0.875);
    mt = qwg_matrix_translate(0.3, -0.2);
    CHECK(qwg_matrix_multiply(&mt, &m, &tmp) == QWG_OK, "geometry multiply");
    m = tmp;
    ap.dst_to_src = m;
    ap.mode = QWI_SAMPLE_NEAREST;
    ap.edge = QWI_EDGE_CLAMP;
    CHECK(qwimg_affine(&src, &dst, &ap, NULL, &diag) == QWI_OK,
          "affine U8 nearest");
    memcpy(ref_data, dst_data, 9u);
    /* Same affine as a homography. */
    pp.H[0] = m.a; pp.H[1] = m.c; pp.H[2] = m.e;
    pp.H[3] = m.b; pp.H[4] = m.d; pp.H[5] = m.f;
    pp.H[6] = 0.0; pp.H[7] = 0.0; pp.H[8] = 1.0;
    pp.mode = QWI_SAMPLE_NEAREST;
    pp.edge = QWI_EDGE_CLAMP;
    CHECK(qwimg_perspective(&src, &dst, &pp, NULL, &diag) == QWI_OK,
          "perspective affine nearest");
    CHECK(memcmp(dst_data, ref_data, 9u) == 0,
          "perspective affine nearest equals Pixel affine");
    /* Bilinear equivalence, including transparent edges. */
    ap.mode = QWI_SAMPLE_BILINEAR;
    ap.edge = QWI_EDGE_TRANSPARENT;
    CHECK(qwimg_affine(&src, &dst, &ap, NULL, &diag) == QWI_OK,
          "affine U8 bilinear");
    memcpy(ref_data, dst_data, 9u);
    pp.mode = QWI_SAMPLE_BILINEAR;
    pp.edge = QWI_EDGE_TRANSPARENT;
    CHECK(qwimg_perspective(&src, &dst, &pp, NULL, &diag) == QWI_OK,
          "perspective affine bilinear");
    CHECK(memcmp(dst_data, ref_data, 9u) == 0,
          "perspective affine bilinear equals Pixel affine");
    /* Remap with coordinates computed independently by Geometry. */
    for (i = 0; i < 9; ++i) {
        QwgPoint p;
        double dx = (double)(i % 3) + 0.5;
        double dy = (double)(i / 3) + 0.5;
        CHECK(qwg_matrix_apply_point(&m, dx, dy, &p) == QWG_OK,
              "geometry point for remap");
        mx[i] = p.x;
        my[i] = p.y;
    }
    rp.map_x = mx;
    rp.map_y = my;
    rp.mode = QWI_SAMPLE_BILINEAR;
    rp.edge = QWI_EDGE_TRANSPARENT;
    CHECK(qwimg_remap(&src, &dst, &rp, NULL, &diag) == QWI_OK,
          "remap affine bilinear");
    CHECK(memcmp(dst_data, ref_data, 9u) == 0,
          "remap affine bilinear equals Pixel affine");
    rp.mode = QWI_SAMPLE_NEAREST;
    ap.mode = QWI_SAMPLE_NEAREST;
    ap.edge = QWI_EDGE_CLAMP;
    CHECK(qwimg_affine(&src, &dst, &ap, NULL, &diag) == QWI_OK,
          "affine nearest again");
    memcpy(ref_data, dst_data, 9u);
    CHECK(qwimg_remap(&src, &dst, &rp, NULL, &diag) == QWI_OK,
          "remap nearest");
    CHECK(memcmp(dst_data, ref_data, 9u) == 0,
          "remap nearest equals Pixel affine");
    /* Perspective w<=0 maps to zero. */
    {
        uint8_t s4[4] = {10, 20, 30, 40};
        uint8_t d3[3] = {0xAA, 0xAA, 0xAA};
        QwiView vs, vd;
        u8_view(&vs, s4, 4u, 1u, 1u, QWI_ALPHA_NONE);
        u8_view(&vd, d3, 3u, 1u, 1u, QWI_ALPHA_NONE);
        memset(&pp, 0, sizeof(pp));
        pp.H[0] = 1.0; pp.H[4] = 1.0; pp.H[8] = 1.0; pp.H[6] = -0.5;
        pp.mode = QWI_SAMPLE_NEAREST;
        pp.edge = QWI_EDGE_CLAMP;
        CHECK(qwimg_perspective(&vs, &vd, &pp, NULL, &diag) == QWI_OK,
              "perspective w<=0");
        CHECK(d3[0] == 10u && d3[1] == 40u && d3[2] == 0u,
              "perspective w<=0 values");
        pp.mode = QWI_SAMPLE_BILINEAR;
        memset(d3, 0xAA, sizeof(d3));
        CHECK(qwimg_perspective(&vs, &vd, &pp, NULL, &diag) == QWI_OK,
              "perspective w<=0 bilinear");
        CHECK(d3[0] == 12u && d3[1] == 40u && d3[2] == 0u,
              "perspective w<=0 bilinear values");
    }
    /* Homography inverse. */
    {
        double h[9] = {2, 0, 1, 0, 3, 2, 0, 0, 1};
        double inv[9];
        double prod[9];
        int r, c, k;
        CHECK(qwimg_homography_inverse(h, inv) == QWI_OK, "homography inverse");
        for (r = 0; r < 3; ++r) {
            for (c = 0; c < 3; ++c) {
                double sum = 0.0;
                for (k = 0; k < 3; ++k) sum += h[r * 3 + k] * inv[k * 3 + c];
                prod[r * 3 + c] = sum;
            }
        }
        CHECK(close_enough(prod[0], 1.0, 1e-12) &&
                  close_enough(prod[1], 0.0, 1e-12) &&
                  close_enough(prod[2], 0.0, 1e-12) &&
                  close_enough(prod[4], 1.0, 1e-12) &&
                  close_enough(prod[8], 1.0, 1e-12),
              "homography inverse product");
        {
            double singular[9] = {1, 0, 0, 0, 0, 0, 0, 0, 1};
            CHECK(qwimg_homography_inverse(singular, inv) ==
                      QWI_ERR_INVALID_ARGUMENT,
                  "singular homography rejected");
        }
    }
    /* Singular affine: all destination samples map to source pixel (0,0). */
    {
        uint8_t s[16], d[9];
        QwiView vs, vd;
        for (i = 0; i < 16; ++i) s[i] = (uint8_t)(100u + i);
        memset(d, 0xEE, sizeof(d));
        u8_view(&vs, s, 4u, 4u, 1u, QWI_ALPHA_NONE);
        u8_view(&vd, d, 3u, 3u, 1u, QWI_ALPHA_NONE);
        ap.dst_to_src = qwg_matrix_scale(0.0, 0.0);
        ap.mode = QWI_SAMPLE_NEAREST;
        ap.edge = QWI_EDGE_CLAMP;
        CHECK(qwimg_affine(&vs, &vd, &ap, NULL, &diag) == QWI_OK,
              "singular affine nearest");
        for (i = 0; i < 9; ++i) CHECK(d[i] == 100u, "singular affine constant");
        ap.mode = QWI_SAMPLE_BILINEAR;
        CHECK(qwimg_affine(&vs, &vd, &ap, NULL, &diag) == QWI_OK,
              "singular affine bilinear");
        for (i = 0; i < 9; ++i) CHECK(d[i] == 100u,
                                      "singular bilinear constant");
    }
    /* U8 rotate 90 clockwise with destination dimensions swapped equals
       rotate90. */
    {
        uint8_t s[6] = {1, 2, 3, 4, 5, 6};
        uint8_t d[6];
        uint8_t r[6];
        QwiView vs, vd, vr;
        u8_view(&vs, s, 3u, 2u, 1u, QWI_ALPHA_NONE);
        u8_view(&vd, d, 2u, 3u, 1u, QWI_ALPHA_NONE);
        u8_view(&vr, r, 2u, 3u, 1u, QWI_ALPHA_NONE);
        rotp.angle_degrees = 90.0;
        rotp.mode = QWI_SAMPLE_NEAREST;
        rotp.edge = QWI_EDGE_CLAMP;
        CHECK(qwimg_rotate(&vs, &vd, &rotp, NULL, &diag) == QWI_OK,
              "rotate 90");
        CHECK(qwimg_rotate90(&vs, &vr, 1, NULL, &diag) == QWI_OK,
              "rotate90 reference");
        CHECK(memcmp(d, r, 6u) == 0, "rotate 90 equals rotate90");
        memset(d, 0, sizeof(d));
        rotp.angle_degrees = -90.0;
        CHECK(qwimg_rotate(&vs, &vd, &rotp, NULL, &diag) == QWI_OK,
              "rotate -90");
        CHECK(qwimg_rotate90(&vs, &vr, 3, NULL, &diag) == QWI_OK,
              "rotate90 -1 reference");
        CHECK(memcmp(d, r, 6u) == 0, "rotate -90 equals 3 turns");
    }
    /* Remap non-finite coordinates and transparent/clamp edges. */
    {
        uint8_t s[4] = {10, 20, 30, 40};
        uint8_t d[2] = {0};
        double bx[2] = {-1.0, 1.0};
        double by[2] = {0.25, 1.0};
        QwiView vs, vd;
        u8_view(&vs, s, 2u, 2u, 1u, QWI_ALPHA_NONE);
        u8_view(&vd, d, 2u, 1u, 1u, QWI_ALPHA_NONE);
        rp.map_x = bx; rp.map_y = by;
        rp.mode = QWI_SAMPLE_NEAREST;
        rp.edge = QWI_EDGE_TRANSPARENT;
        CHECK(qwimg_remap(&vs, &vd, &rp, NULL, &diag) == QWI_OK,
              "remap transparent");
        CHECK(d[0] == 0u && d[1] == 40u, "remap transparent values");
        rp.edge = QWI_EDGE_CLAMP;
        CHECK(qwimg_remap(&vs, &vd, &rp, NULL, &diag) == QWI_OK,
              "remap clamp");
        CHECK(d[0] == 10u && d[1] == 40u, "remap clamp values");
        bx[0] = NAN;
        memset(d, 0xA5, sizeof(d));
        CHECK(qwimg_remap(&vs, &vd, &rp, NULL, &diag) == QWI_ERR_NONFINITE,
              "remap non-finite map rejected");
        CHECK(d[0] == 0xA5u && d[1] == 0xA5u, "remap error untouched");
        rp.map_x = NULL;
        CHECK(qwimg_remap(&vs, &vd, &rp, NULL, &diag) ==
                  QWI_ERR_INVALID_ARGUMENT,
              "remap NULL map rejected");
    }
}

static void test_pyramid_and_tiling(void) {
    uint8_t src_data[15];
    uint8_t l1[6], l2[2], l3[1];
    uint8_t r1[6], r2[2], r3[1];
    QwiView src, levels[3], refs[3];
    QwiPyramidParams pp;
    QwiDiagnostic diag;
    QwiSize plan[4];
    uint32_t count = 0;
    QwiScaleParams sp;
    int i;
    for (i = 0; i < 15; ++i) src_data[i] = (uint8_t)(i * 5u + 3u);
    u8_view(&src, src_data, 5u, 3u, 1u, QWI_ALPHA_NONE);
    u8_view(&levels[0], l1, 3u, 2u, 1u, QWI_ALPHA_NONE);
    u8_view(&levels[1], l2, 2u, 1u, 1u, QWI_ALPHA_NONE);
    u8_view(&levels[2], l3, 1u, 1u, 1u, QWI_ALPHA_NONE);
    u8_view(&refs[0], r1, 3u, 2u, 1u, QWI_ALPHA_NONE);
    u8_view(&refs[1], r2, 2u, 1u, 1u, QWI_ALPHA_NONE);
    u8_view(&refs[2], r3, 1u, 1u, 1u, QWI_ALPHA_NONE);
    pp.mode = QWI_SAMPLE_BILINEAR;
    pp.edge = QWI_EDGE_CLAMP;
    qwimg_diagnostic_init(&diag);
    CHECK(qwimg_pyramid_plan(5u, 3u, 4u, plan, &count) == QWI_OK &&
              count == 4u,
          "pyramid plan for build");
    CHECK(qwimg_thumbnail_pyramid(&src, levels, 3u, &pp, NULL, &diag) == QWI_OK,
          "pyramid build U8");
    sp.mode = pp.mode; sp.edge = pp.edge;
    CHECK(qwimg_scale(&src, &refs[0], &sp, NULL, &diag) == QWI_OK &&
              qwimg_scale(&refs[0], &refs[1], &sp, NULL, &diag) == QWI_OK &&
              qwimg_scale(&refs[1], &refs[2], &sp, NULL, &diag) == QWI_OK,
          "sequential scale reference");
    CHECK(memcmp(l1, r1, 6u) == 0 && memcmp(l2, r2, 2u) == 0 &&
              memcmp(l3, r3, 1u) == 0,
          "pyramid levels equal sequential Pixel scales");
    /* U16 pyramid nearest matches sequential native scale. */
    {
        uint16_t s16[15], a16[6], b16[2], c16[1];
        uint16_t ra16[6], rb16[2], rc16[1];
        QwiView vs, lv[3], rv[3];
        for (i = 0; i < 15; ++i) s16[i] = (uint16_t)(i * 3000u + 17u);
        u16_view(&vs, s16, 5u, 3u, 1u, QWI_ALPHA_NONE);
        u16_view(&lv[0], a16, 3u, 2u, 1u, QWI_ALPHA_NONE);
        u16_view(&lv[1], b16, 2u, 1u, 1u, QWI_ALPHA_NONE);
        u16_view(&lv[2], c16, 1u, 1u, 1u, QWI_ALPHA_NONE);
        u16_view(&rv[0], ra16, 3u, 2u, 1u, QWI_ALPHA_NONE);
        u16_view(&rv[1], rb16, 2u, 1u, 1u, QWI_ALPHA_NONE);
        u16_view(&rv[2], rc16, 1u, 1u, 1u, QWI_ALPHA_NONE);
        pp.mode = QWI_SAMPLE_NEAREST;
        CHECK(qwimg_thumbnail_pyramid(&vs, lv, 3u, &pp, NULL, &diag) == QWI_OK,
              "pyramid build U16");
        sp.mode = pp.mode; sp.edge = pp.edge;
        CHECK(qwimg_scale(&vs, &rv[0], &sp, NULL, &diag) == QWI_OK &&
                  qwimg_scale(&rv[0], &rv[1], &sp, NULL, &diag) == QWI_OK &&
                  qwimg_scale(&rv[1], &rv[2], &sp, NULL, &diag) == QWI_OK,
              "U16 sequential reference");
        CHECK(memcmp(a16, ra16, sizeof(a16)) == 0 &&
                  memcmp(b16, rb16, sizeof(b16)) == 0 &&
                  memcmp(c16, rc16, sizeof(c16)) == 0,
              "U16 pyramid equals sequential scales");
        lv[0].width = 2u;
        CHECK(qwimg_thumbnail_pyramid(&vs, lv, 3u, &pp, NULL, &diag) ==
                  QWI_ERR_INVALID_ARGUMENT,
              "pyramid bad dimensions rejected");
    }
    /* Tiling: a destination sub-rectangle sampled with an adjusted affine
       equals the corresponding region of the full output. */
    {
        uint8_t s[256], full[64], tile[16];
        QwiView vs, vf, vt;
        QwiAffineParams ap;
        QwgMatrix fullm, t1, tilem;
        int x, y;
        for (i = 0; i < 256; ++i) s[i] = (uint8_t)(i * 13u + 7u);
        u8_view(&vs, s, 16u, 16u, 1u, QWI_ALPHA_NONE);
        u8_view(&vf, full, 8u, 8u, 1u, QWI_ALPHA_NONE);
        u8_view(&vt, tile, 4u, 4u, 1u, QWI_ALPHA_NONE);
        fullm = qwg_matrix_scale(2.0, 2.0);
        ap.dst_to_src = fullm;
        ap.mode = QWI_SAMPLE_BILINEAR;
        ap.edge = QWI_EDGE_CLAMP;
        CHECK(qwimg_affine(&vs, &vf, &ap, NULL, &diag) == QWI_OK,
              "full affine tile reference");
        t1 = qwg_matrix_translate(2.0, 2.0);
        CHECK(qwg_matrix_multiply(&t1, &fullm, &tilem) == QWG_OK,
              "tile matrix compose");
        ap.dst_to_src = tilem;
        CHECK(qwimg_affine(&vs, &vt, &ap, NULL, &diag) == QWI_OK,
              "tile affine");
        for (y = 0; y < 4; ++y) {
            for (x = 0; x < 4; ++x) {
                CHECK(tile[y * 4 + x] == full[(y + 2) * 8 + (x + 2)],
                      "tile matches full output");
            }
        }
        /* U16 tile too (native sampler). */
        {
            uint16_t s16[256], f16[64], t16[16];
            QwiView a, b, c;
            for (i = 0; i < 256; ++i) s16[i] = (uint16_t)(i * 257u + 1u);
            u16_view(&a, s16, 16u, 16u, 1u, QWI_ALPHA_NONE);
            u16_view(&b, f16, 8u, 8u, 1u, QWI_ALPHA_NONE);
            u16_view(&c, t16, 4u, 4u, 1u, QWI_ALPHA_NONE);
            ap.dst_to_src = fullm;
            CHECK(qwimg_affine(&a, &b, &ap, NULL, &diag) == QWI_OK,
                  "full U16 affine tile reference");
            ap.dst_to_src = tilem;
            CHECK(qwimg_affine(&a, &c, &ap, NULL, &diag) == QWI_OK,
                  "tile U16 affine");
            for (y = 0; y < 4; ++y) {
                for (x = 0; x < 4; ++x) {
                    CHECK(t16[y * 4 + x] == f16[(y + 2) * 8 + (x + 2)],
                          "U16 tile matches full output");
                }
            }
        }
    }
}

int main(void) {
    test_sizes();
    test_crop();
    test_flip_rotate90();
    test_rotate90_specialized_paths();
    test_rotate90_contract();
    test_scale_modes();
    test_affine_rotate_perspective();
    test_pyramid_and_tiling();
    return test_summary("geom_test");
}
