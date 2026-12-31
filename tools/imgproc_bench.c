/* Offline benchmark for Quirewise Imgproc.
 *
 * Records cold first-iteration time, p50/p95/max per-operation time, throughput,
 * required temporary bytes and peak process working set.  Not part of the
 * library or its tests; the formal A3 thresholds are set separately. */

#include "quirewise/imgproc/imgproc.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#include <psapi.h>
#else
#include <time.h>
#endif

typedef struct BenchAlloc {
    size_t current;
    size_t peak;
    size_t calls;
} BenchAlloc;

static uint64_t now_ns(void) {
#ifdef _WIN32
    LARGE_INTEGER freq;
    LARGE_INTEGER counter;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&counter);
    return (uint64_t)((double)counter.QuadPart * 1e9 / (double)freq.QuadPart);
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000000ull + (uint64_t)ts.tv_nsec;
#endif
}

static void *bench_alloc(void *user, size_t bytes) {
    BenchAlloc *b = (BenchAlloc *)user;
    size_t *header = (size_t *)malloc(bytes + sizeof(size_t));
    if (header == NULL) return NULL;
    header[0] = bytes;
    b->current += bytes;
    if (b->current > b->peak) b->peak = b->current;
    b->calls++;
    return (void *)(header + 1);
}

static void bench_free(void *user, void *ptr) {
    BenchAlloc *b = (BenchAlloc *)user;
    size_t *header;
    if (ptr == NULL) return;
    header = ((size_t *)ptr) - 1;
    b->current -= header[0];
    free(header);
}

static uint64_t peak_working_set(void) {
#ifdef _WIN32
    PROCESS_MEMORY_COUNTERS pmc;
    memset(&pmc, 0, sizeof(pmc));
    if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc))) {
        return (uint64_t)pmc.PeakWorkingSetSize;
    }
#endif
    return 0;
}

static int cmp_u64(const void *a, const void *b) {
    uint64_t x = *(const uint64_t *)a;
    uint64_t y = *(const uint64_t *)b;
    return (x < y) ? -1 : ((x > y) ? 1 : 0);
}

static uint64_t pick_pct(const uint64_t *t, int n, double p) {
    int idx = (int)floor((double)(n - 1) * p + 0.5);
    if (idx < 0) idx = 0;
    if (idx >= n) idx = n - 1;
    return t[idx];
}

typedef QwiStatus (*RunFn)(void *ctx, const QwiOptions *opts,
                           QwiDiagnostic *diag);

static void print_result(const char *name, uint32_t w, uint32_t h,
                         uint32_t channels, const char *type, int iterations,
                         const uint64_t *times, size_t workspace_required,
                         size_t peak_workspace, uint64_t peak_ws) {
    uint64_t sorted[64];
    uint64_t first;
    uint64_t p50;
    uint64_t p95;
    uint64_t maxv;
    double mpx;
    int i;
    if (iterations > 64) iterations = 64;
    for (i = 0; i < iterations; ++i) sorted[i] = times[i];
    qsort(sorted, (size_t)iterations, sizeof(uint64_t), cmp_u64);
    first = times[0];
    p50 = pick_pct(sorted, iterations, 0.50);
    p95 = pick_pct(sorted, iterations, 0.95);
    maxv = sorted[iterations - 1];
    mpx = p50 > 0u
              ? ((double)w * (double)h / 1e6) / ((double)p50 / 1e9)
              : 0.0;
    printf("{\"case\":\"%s\",\"width\":%u,\"height\":%u,\"channels\":%u,"
           "\"type\":\"%s\",\"iterations\":%d,\"first_ns\":%llu,"
           "\"p50_ns\":%llu,\"p95_ns\":%llu,\"max_ns\":%llu,"
           "\"mpx_per_s\":%.3f,\"workspace_required\":%llu,"
           "\"peak_workspace_bytes\":%llu,\"peak_working_set_bytes\":%llu}\n",
           name, (unsigned)w, (unsigned)h, (unsigned)channels, type, iterations,
           (unsigned long long)first, (unsigned long long)p50,
           (unsigned long long)p95, (unsigned long long)maxv, mpx,
           (unsigned long long)workspace_required,
           (unsigned long long)peak_workspace,
           (unsigned long long)peak_ws);
}

static QwiStatus run_box(void *ctx, const QwiOptions *opts,
                         QwiDiagnostic *diag) {
    const QwiView *src = &((const QwiView *)ctx)[0];
    QwiView *dst = &((QwiView *)ctx)[1];
    QwiBoxParams bp;
    bp.radius_x = 2u; bp.radius_y = 2u; bp.border = QWI_BORDER_CLAMP;
    return qwimg_filter_box(src, dst, &bp, opts, diag);
}

static QwiStatus run_median(void *ctx, const QwiOptions *opts,
                            QwiDiagnostic *diag) {
    const QwiView *src = &((const QwiView *)ctx)[0];
    QwiView *dst = &((QwiView *)ctx)[1];
    QwiMedianParams mp;
    mp.radius = 1u; mp.border = QWI_BORDER_CLAMP;
    return qwimg_filter_median(src, dst, &mp, opts, diag);
}

static QwiStatus run_gauss(void *ctx, const QwiOptions *opts,
                           QwiDiagnostic *diag) {
    const QwiView *src = &((const QwiView *)ctx)[0];
    QwiView *dst = &((QwiView *)ctx)[1];
    QwiGaussianParams gp;
    gp.radius = 2u; gp.sigma = 1.5; gp.border = QWI_BORDER_CLAMP;
    return qwimg_filter_gaussian(src, dst, &gp, opts, diag);
}

static QwiStatus run_affine(void *ctx, const QwiOptions *opts,
                            QwiDiagnostic *diag) {
    const QwiView *src = &((const QwiView *)ctx)[0];
    QwiView *dst = &((QwiView *)ctx)[1];
    QwiAffineParams ap;
    ap.dst_to_src = qwg_matrix_scale(1.125, 0.875);
    ap.mode = QWI_SAMPLE_BILINEAR;
    ap.edge = QWI_EDGE_CLAMP;
    return qwimg_affine(src, dst, &ap, opts, diag);
}

static QwiStatus run_perspective(void *ctx, const QwiOptions *opts,
                                 QwiDiagnostic *diag) {
    const QwiView *src = &((const QwiView *)ctx)[0];
    QwiView *dst = &((QwiView *)ctx)[1];
    QwiPerspectiveParams pp;
    memset(&pp, 0, sizeof(pp));
    pp.H[0] = 1.05; pp.H[2] = 0.5;
    pp.H[4] = 0.95; pp.H[5] = 0.25;
    pp.H[8] = 1.0; pp.H[6] = 0.0005; pp.H[7] = -0.0003;
    pp.mode = QWI_SAMPLE_BILINEAR;
    pp.edge = QWI_EDGE_CLAMP;
    return qwimg_perspective(src, dst, &pp, opts, diag);
}

static QwiStatus run_clahe(void *ctx, const QwiOptions *opts,
                           QwiDiagnostic *diag) {
    const QwiView *src = &((const QwiView *)ctx)[0];
    QwiView *dst = &((QwiView *)ctx)[1];
    QwiClaheParams cp;
    cp.tile_columns = 8u; cp.tile_rows = 8u; cp.clip_limit = 2.0;
    return qwimg_enhance_clahe(src, dst, &cp, opts, diag);
}

static QwiStatus run_adaptive(void *ctx, const QwiOptions *opts,
                              QwiDiagnostic *diag) {
    const QwiView *src = &((const QwiView *)ctx)[0];
    QwiView *dst = &((QwiView *)ctx)[1];
    QwiThresholdParams tp;
    tp.mode = QWI_THRESHOLD_ADAPTIVE_MEAN;
    tp.threshold = 0.0; tp.radius = 5u; tp.offset = -2.0;
    return qwimg_threshold(src, dst, &tp, opts, diag);
}

static QwiStatus run_composite(void *ctx, const QwiOptions *opts,
                               QwiDiagnostic *diag) {
    const QwiView *src = &((const QwiView *)ctx)[0];
    QwiView *dst = &((QwiView *)ctx)[1];
    QwiCompositeParams cp;
    cp.x = 3; cp.y = 5; cp.opacity = 200u;
    return qwimg_composite_over(src, dst, &cp, opts, diag);
}

static QwiStatus run_morph(void *ctx, const QwiOptions *opts,
                           QwiDiagnostic *diag) {
    const QwiView *src = &((const QwiView *)ctx)[0];
    QwiView *dst = &((QwiView *)ctx)[1];
    QwiMorphParams mp;
    mp.op = QWI_MORPH_OPEN;
    mp.elem.width = 3u; mp.elem.height = 3u;
    mp.elem.anchor_x = 1u; mp.elem.anchor_y = 1u;
    mp.elem.mask = NULL;
    mp.edge = QWI_EDGE_CLAMP;
    return qwimg_morphology(src, dst, &mp, opts, diag);
}

static QwiStatus run_cold(void *ctx, const QwiOptions *opts,
                          QwiDiagnostic *diag) {
    const QwiView *src = &((const QwiView *)ctx)[0];
    QwiView *dst = &((QwiView *)ctx)[1];
    QwiBrightnessParams bp;
    bp.amount = 0.05;
    return qwimg_enhance_brightness(src, dst, &bp, opts, diag);
}

typedef struct CaseDef {
    const char *name;
    uint32_t w;
    uint32_t h;
    uint32_t channels;
    QwiSampleType type;
    QwiAlphaMode alpha;
    QwiOperation op;
    RunFn run;
    int iterations;
} CaseDef;

static int run_case(const CaseDef *def, int iterations) {
    uint8_t *src_data = NULL;
    uint8_t *dst_data = NULL;
    QwiView views[2];
    QwiOptions opts;
    QwiDiagnostic diag;
    BenchAlloc ba;
    uint64_t times[64];
    size_t tsize = qwimg_type_size(def->type);
    size_t src_bytes = (size_t)def->w * def->h * def->channels * tsize;
    size_t dst_bytes = src_bytes;
    size_t workspace = 0;
    void *params = NULL;
    QwiBoxParams bp;
    QwiMedianParams mp;
    QwiGaussianParams gp;
    QwiAffineParams ap;
    QwiPerspectiveParams pp;
    QwiClaheParams cp;
    QwiThresholdParams tp;
    QwiCompositeParams comp;
    QwiMorphParams morph;
    QwiBrightnessParams bright;
    int i;
    if (iterations > 64) iterations = 64;
    if (iterations < 1) iterations = 1;
    src_data = (uint8_t *)malloc(src_bytes);
    dst_data = (uint8_t *)calloc(dst_bytes, 1u);
    if (src_data == NULL || dst_data == NULL) {
        free(src_data); free(dst_data);
        return 2;
    }
    if (def->type == QWI_TYPE_U8) {
        for (i = 0; i < (int)src_bytes; ++i) src_data[i] = (uint8_t)(i * 13u + 7u);
    } else if (def->type == QWI_TYPE_U16) {
        for (i = 0; i < (int)(src_bytes / 2u); ++i) {
            uint16_t v = (uint16_t)(i * 37u + 11u);
            memcpy(src_data + i * 2, &v, 2u);
        }
    }
    memset(views, 0, sizeof(views));
    if (qwimg_view_init(&views[0], src_data, def->w, def->h, def->channels,
                      def->type, def->alpha, 0u) != QWI_OK ||
        qwimg_view_init(&views[1], dst_data, def->w, def->h, def->channels,
                      def->type, def->alpha, 0u) != QWI_OK) {
        free(src_data); free(dst_data);
        return 2;
    }
    {
        switch (def->op) {
        case QWI_OP_BOX:
            bp.radius_x = 2u; bp.radius_y = 2u; bp.border = QWI_BORDER_CLAMP;
            params = &bp; break;
        case QWI_OP_MEDIAN:
            mp.radius = 1u; mp.border = QWI_BORDER_CLAMP;
            params = &mp; break;
        case QWI_OP_GAUSSIAN:
            gp.radius = 2u; gp.sigma = 1.5; gp.border = QWI_BORDER_CLAMP;
            params = &gp; break;
        case QWI_OP_AFFINE:
            ap.dst_to_src = qwg_matrix_scale(1.125, 0.875);
            ap.mode = QWI_SAMPLE_BILINEAR; ap.edge = QWI_EDGE_CLAMP;
            params = &ap; break;
        case QWI_OP_PERSPECTIVE:
            memset(&pp, 0, sizeof(pp));
            pp.H[0] = 1.05; pp.H[2] = 0.5; pp.H[4] = 0.95; pp.H[5] = 0.25;
            pp.H[8] = 1.0; pp.H[6] = 0.0005; pp.H[7] = -0.0003;
            pp.mode = QWI_SAMPLE_BILINEAR; pp.edge = QWI_EDGE_CLAMP;
            params = &pp; break;
        case QWI_OP_CLAHE:
            cp.tile_columns = 8u; cp.tile_rows = 8u; cp.clip_limit = 2.0;
            params = &cp; break;
        case QWI_OP_THRESHOLD:
            tp.mode = QWI_THRESHOLD_ADAPTIVE_MEAN;
            tp.threshold = 0.0; tp.radius = 5u; tp.offset = -2.0;
            params = &tp; break;
        case QWI_OP_COMPOSITE_OVER:
            comp.x = 3; comp.y = 5; comp.opacity = 200u;
            params = &comp; break;
        case QWI_OP_MORPHOLOGY:
            morph.op = QWI_MORPH_OPEN;
            morph.elem.width = 3u; morph.elem.height = 3u;
            morph.elem.anchor_x = 1u; morph.elem.anchor_y = 1u;
            morph.elem.mask = NULL; morph.edge = QWI_EDGE_CLAMP;
            params = &morph; break;
        case QWI_OP_BRIGHTNESS:
            bright.amount = 0.05; params = &bright; break;
        default: break;
        }
    }
    (void)qwimg_workspace_required(def->op, &views[0], &views[1], params,
                                 &workspace);
    memset(&ba, 0, sizeof(ba));
    qwimg_options_init(&opts);
    opts.allocator.struct_size = sizeof(QwiAllocator);
    opts.allocator.alloc = bench_alloc;
    opts.allocator.free_fn = bench_free;
    opts.allocator.user = &ba;
    opts.max_bytes = (size_t)1u << 30;
    qwimg_diagnostic_init(&diag);
    {
        void *ctx = views;
        for (i = 0; i < iterations; ++i) {
            uint64_t t0;
            uint64_t t1;
            QwiStatus st;
            t0 = now_ns();
            st = def->run(ctx, &opts, &diag);
            t1 = now_ns();
            if (st != QWI_OK) {
                fprintf(stderr, "bench %s failed: %s (%s)\n", def->name,
                        qwimg_status_name(st), diag.detail);
                free(src_data); free(dst_data);
                return 1;
            }
            times[i] = t1 - t0;
        }
    }
    print_result(def->name, def->w, def->h, def->channels,
                 def->type == QWI_TYPE_U8 ? "u8" :
                 (def->type == QWI_TYPE_U16 ? "u16" : "f32"),
                 iterations, times, workspace, ba.peak, peak_working_set());
    free(src_data);
    free(dst_data);
    return 0;
}

static const CaseDef CASES[] = {
    {"cold_u8_64", 64, 64, 1, QWI_TYPE_U8, QWI_ALPHA_NONE,
     QWI_OP_BRIGHTNESS, run_cold, 1},
    {"box_u8_512", 512, 512, 1, QWI_TYPE_U8, QWI_ALPHA_NONE,
     QWI_OP_BOX, run_box, 5},
    {"median_u8_256", 256, 256, 1, QWI_TYPE_U8, QWI_ALPHA_NONE,
     QWI_OP_MEDIAN, run_median, 3},
    {"gauss_u8_512", 512, 512, 1, QWI_TYPE_U8, QWI_ALPHA_NONE,
     QWI_OP_GAUSSIAN, run_gauss, 5},
    {"affine_u8_512", 512, 512, 1, QWI_TYPE_U8, QWI_ALPHA_NONE,
     QWI_OP_AFFINE, run_affine, 5},
    {"perspective_u8_256", 256, 256, 1, QWI_TYPE_U8, QWI_ALPHA_NONE,
     QWI_OP_PERSPECTIVE, run_perspective, 3},
    {"clahe_u8_256", 256, 256, 1, QWI_TYPE_U8, QWI_ALPHA_NONE,
     QWI_OP_CLAHE, run_clahe, 3},
    {"adaptive_u8_256", 256, 256, 1, QWI_TYPE_U8, QWI_ALPHA_NONE,
     QWI_OP_THRESHOLD, run_adaptive, 3},
    {"composite_u8_512", 512, 512, 4, QWI_TYPE_U8, QWI_ALPHA_STRAIGHT,
     QWI_OP_COMPOSITE_OVER, run_composite, 5},
    {"morph_u8_256", 256, 256, 1, QWI_TYPE_U8, QWI_ALPHA_NONE,
     QWI_OP_MORPHOLOGY, run_morph, 3},
};

int main(int argc, char **argv) {
    size_t n = sizeof(CASES) / sizeof(CASES[0]);
    size_t i;
    if (argc >= 2 && strcmp(argv[1], "--list") == 0) {
        for (i = 0; i < n; ++i) printf("%s\n", CASES[i].name);
        return 0;
    }
    if (argc >= 2) {
        const char *want = argv[1];
        int iterations = argc >= 3 ? atoi(argv[2]) : 0;
        for (i = 0; i < n; ++i) {
            if (strcmp(CASES[i].name, want) == 0) {
                return run_case(&CASES[i], iterations > 0 ? iterations
                                                           : CASES[i].iterations);
            }
        }
        fprintf(stderr, "unknown case: %s\n", want);
        return 2;
    }
    for (i = 0; i < n; ++i) {
        int rc = run_case(&CASES[i], CASES[i].iterations);
        if (rc != 0) return rc;
    }
    return 0;
}
