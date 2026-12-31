/* quirewise-imgproc core: version, views, options, diagnostics, scratch,
 * budgets, cancellation and shared sample/output helpers. */

#include "imgproc_internal.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

unsigned int qwimg_version_number(void) {
    return (unsigned int)(QUIREWISE_IMGPROC_VERSION_MAJOR * 10000u +
                          QUIREWISE_IMGPROC_VERSION_MINOR * 100u +
                          QUIREWISE_IMGPROC_VERSION_PATCH);
}

const char *qwimg_version_string(void) {
    return QUIREWISE_IMGPROC_VERSION_STRING;
}

uint32_t qwimg_abi_version(void) {
    return QUIREWISE_IMGPROC_ABI_VERSION;
}

const char *qwimg_status_name(QwiStatus status) {
    switch (status) {
    case QWI_OK: return "OK";
    case QWI_ERR_INVALID_ARGUMENT: return "INVALID_ARGUMENT";
    case QWI_ERR_OUT_OF_MEMORY: return "OUT_OF_MEMORY";
    case QWI_ERR_UNSUPPORTED: return "UNSUPPORTED";
    case QWI_ERR_NONFINITE: return "NONFINITE";
    case QWI_ERR_RESOURCE_LIMIT: return "RESOURCE_LIMIT";
    case QWI_ERR_CANCELLED: return "CANCELLED";
    case QWI_ERR_INTERNAL: return "INTERNAL";
    case QWI_ERR_WORKSPACE: return "WORKSPACE";
    case QWI_ERR_ALIAS: return "ALIAS";
    case QWI_ERR_OVERFLOW: return "OVERFLOW";
    default: return "UNKNOWN";
    }
}

const char *qwimg_diagnostic_code_name(QwiDiagnosticCode code) {
    switch (code) {
    case QWI_DIAG_NONE: return "NONE";
    case QWI_DIAG_INVALID_ARGUMENT: return "INVALID_ARGUMENT";
    case QWI_DIAG_VIEW: return "VIEW";
    case QWI_DIAG_TYPE: return "TYPE";
    case QWI_DIAG_CHANNELS: return "CHANNELS";
    case QWI_DIAG_ALPHA: return "ALPHA";
    case QWI_DIAG_STRIDE: return "STRIDE";
    case QWI_DIAG_SIZE: return "SIZE";
    case QWI_DIAG_OVERFLOW: return "OVERFLOW";
    case QWI_DIAG_ALIAS: return "ALIAS";
    case QWI_DIAG_ROI: return "ROI";
    case QWI_DIAG_PARAM: return "PARAM";
    case QWI_DIAG_NONFINITE: return "NONFINITE";
    case QWI_DIAG_UNSUPPORTED: return "UNSUPPORTED";
    case QWI_DIAG_BUDGET: return "BUDGET";
    case QWI_DIAG_WORKSPACE: return "WORKSPACE";
    case QWI_DIAG_CANCELLED: return "CANCELLED";
    case QWI_DIAG_ALLOC: return "ALLOC";
    case QWI_DIAG_INTERNAL: return "INTERNAL";
    case QWI_DIAG_LOSS: return "LOSS";
    default: return "UNKNOWN";
    }
}

const char *qwimg_operation_name(QwiOperation operation) {
    switch (operation) {
    case QWI_OP_NONE: return "NONE";
    case QWI_OP_CROP: return "CROP";
    case QWI_OP_FLIP: return "FLIP";
    case QWI_OP_ROTATE90: return "ROTATE90";
    case QWI_OP_ROTATE: return "ROTATE";
    case QWI_OP_SCALE: return "SCALE";
    case QWI_OP_AFFINE: return "AFFINE";
    case QWI_OP_PERSPECTIVE: return "PERSPECTIVE";
    case QWI_OP_REMAP: return "REMAP";
    case QWI_OP_PYRAMID: return "PYRAMID";
    case QWI_OP_CONVOLVE: return "CONVOLVE";
    case QWI_OP_BOX: return "BOX";
    case QWI_OP_GAUSSIAN: return "GAUSSIAN";
    case QWI_OP_MEDIAN: return "MEDIAN";
    case QWI_OP_BILATERAL: return "BILATERAL";
    case QWI_OP_SHARPEN: return "SHARPEN";
    case QWI_OP_LAPLACIAN: return "LAPLACIAN";
    case QWI_OP_BRIGHTNESS: return "BRIGHTNESS";
    case QWI_OP_CONTRAST: return "CONTRAST";
    case QWI_OP_GAMMA: return "GAMMA";
    case QWI_OP_HISTOGRAM: return "HISTOGRAM";
    case QWI_OP_EQUALIZE: return "EQUALIZE";
    case QWI_OP_CLAHE: return "CLAHE";
    case QWI_OP_ILLUMINATION: return "ILLUMINATION";
    case QWI_OP_THRESHOLD: return "THRESHOLD";
    case QWI_OP_MORPHOLOGY: return "MORPHOLOGY";
    case QWI_OP_COMPOSITE_OVER: return "COMPOSITE_OVER";
    case QWI_OP_COMPOSITE_MASKED: return "COMPOSITE_MASKED";
    case QWI_OP_COMPOSITE_FEATHER: return "COMPOSITE_FEATHER";
    case QWI_OP_REGION_REPLACE: return "REGION_REPLACE";
    case QWI_OP_SCAN_FLATTEN_ILLUMINATION: return "SCAN_FLATTEN_ILLUMINATION";
    case QWI_OP_SCAN_ROTATE: return "SCAN_ROTATE";
    case QWI_OP_SCAN_PERSPECTIVE: return "SCAN_PERSPECTIVE";
    case QWI_OP_SCAN_REMAP_COLUMNS: return "SCAN_REMAP_COLUMNS";
    default: return "UNKNOWN";
    }
}

void qwimg_diagnostic_init(QwiDiagnostic *diagnostic) {
    if (diagnostic == NULL) return;
    memset(diagnostic, 0, sizeof(*diagnostic));
    diagnostic->struct_size = sizeof(*diagnostic);
    diagnostic->status = QWI_OK;
    diagnostic->code = QWI_DIAG_NONE;
    diagnostic->operation = QWI_OP_NONE;
    diagnostic->detail = "";
}

void qwimg_options_init(QwiOptions *options) {
    if (options == NULL) return;
    memset(options, 0, sizeof(*options));
    options->struct_size = sizeof(*options);
    options->max_pixels = 0;
    options->max_bytes = 0;
    options->max_workspace_bytes = 0;
    options->allocator.struct_size = sizeof(QwiAllocator);
}

size_t qwimg_type_size(QwiSampleType type) {
    switch (type) {
    case QWI_TYPE_U8: return 1u;
    case QWI_TYPE_U16: return 2u;
    case QWI_TYPE_F32: return 4u;
    default: return 0u;
    }
}

size_t qwimg_channels_for_alpha(uint32_t channels, QwiAlphaMode alpha) {
    if (channels == 1u || channels == 3u) {
        return alpha == QWI_ALPHA_NONE ? (size_t)channels : 0u;
    }
    if (channels == 4u) {
        return (alpha == QWI_ALPHA_STRAIGHT ||
                alpha == QWI_ALPHA_PREMULTIPLIED) ? 4u : 0u;
    }
    return 0u;
}

int qwip_diag_prepare(QwiDiagnostic *diag, QwiOperation op) {
    if (diag == NULL) return 1;
    if (diag->struct_size != 0 && diag->struct_size != sizeof(*diag)) {
        return 0;
    }
    memset(diag, 0, sizeof(*diag));
    diag->struct_size = sizeof(*diag);
    diag->status = QWI_OK;
    diag->code = QWI_DIAG_NONE;
    diag->operation = op;
    diag->detail = "";
    return 1;
}

QwiStatus qwip_fail(QwiDiagnostic *diag, QwiOperation op, QwiStatus status,
                    QwiDiagnosticCode code, uint64_t offset, uint64_t value,
                    uint64_t limit, uint64_t required, const char *detail) {
    if (diag != NULL) {
        diag->status = status;
        diag->code = code;
        diag->operation = op;
        diag->offset = offset;
        diag->value = value;
        diag->limit = limit;
        diag->required_bytes = required;
        diag->loss_flags = 0u;
        diag->clipped_samples = 0;
        diag->detail = detail != NULL ? detail : "";
    }
    return status;
}

void qwip_succeed(QwiDiagnostic *diag, QwipStats *stats) {
    if (diag != NULL) {
        diag->status = QWI_OK;
        diag->code = QWI_DIAG_NONE;
        diag->loss_flags = stats != NULL ? stats->loss_flags : 0u;
        diag->clipped_samples = stats != NULL ? stats->clipped : 0;
        diag->offset = 0;
        diag->value = 0;
        diag->limit = 0;
        diag->required_bytes = 0;
        diag->detail = "";
    }
}

static void *qwip_default_alloc(void *user, size_t bytes) {
    (void)user;
    return malloc(bytes);
}

static void qwip_default_free(void *user, void *ptr) {
    (void)user;
    free(ptr);
}

QwiStatus qwip_resolve_options(const QwiOptions *in, QwipOpts *out,
                               QwiDiagnostic *diag, QwiOperation op) {
    size_t max_pixels;
    size_t max_bytes;
    size_t max_workspace;
    QwipOpts r;
    memset(&r, 0, sizeof(r));
    if (in != NULL) {
        if (in->struct_size != 0 && in->struct_size != sizeof(*in)) {
            return qwip_fail(diag, op, QWI_ERR_INVALID_ARGUMENT,
                             QWI_DIAG_INVALID_ARGUMENT, 0, 0, sizeof(*in), 0,
                             "QwiOptions.struct_size is not 0 or sizeof");
        }
        if (in->allocator.struct_size != 0 &&
            in->allocator.struct_size != sizeof(QwiAllocator)) {
            return qwip_fail(diag, op, QWI_ERR_INVALID_ARGUMENT,
                             QWI_DIAG_INVALID_ARGUMENT, 0, 0,
                             sizeof(QwiAllocator), 0,
                             "QwiAllocator.struct_size is not 0 or sizeof");
        }
        if ((in->allocator.alloc == NULL) != (in->allocator.free_fn == NULL)) {
            return qwip_fail(diag, op, QWI_ERR_INVALID_ARGUMENT,
                             QWI_DIAG_PARAM, 0, 0, 0, 0,
                             "allocator needs both alloc and free_fn");
        }
        if ((in->workspace == NULL) != (in->workspace_bytes == 0u)) {
            return qwip_fail(diag, op, QWI_ERR_INVALID_ARGUMENT,
                             QWI_DIAG_PARAM, 0, 0, 0, 0,
                             "workspace and workspace_bytes must be both set or both zero");
        }
        if (in->workspace != NULL &&
            (((uintptr_t)in->workspace) % (uintptr_t)8u) != 0u) {
            return qwip_fail(diag, op, QWI_ERR_INVALID_ARGUMENT,
                             QWI_DIAG_PARAM, 0, 0, 8, 0,
                             "caller workspace must be 8-byte aligned");
        }
        max_pixels = in->max_pixels != 0u ? in->max_pixels
                                          : QWI_DEFAULT_MAX_PIXELS;
        max_bytes = in->max_bytes;
        max_workspace = in->max_workspace_bytes != 0u
                            ? in->max_workspace_bytes
                            : QWI_DEFAULT_MAX_WORKSPACE;
        if (in->workspace != NULL) {
            r.workspace = in->workspace;
            r.workspace_bytes = in->workspace_bytes;
        }
        if (in->allocator.alloc != NULL) {
            r.alloc = in->allocator.alloc;
            r.free_fn = in->allocator.free_fn;
            r.user = in->allocator.user;
        }
        r.cancel = in->cancel;
        r.cancel_ctx = in->cancel_context;
    } else {
        max_pixels = QWI_DEFAULT_MAX_PIXELS;
        max_bytes = 0u;
        max_workspace = QWI_DEFAULT_MAX_WORKSPACE;
    }
    if (max_bytes == 0u) {
        if (max_pixels > SIZE_MAX / 8u) {
            max_bytes = SIZE_MAX;
        } else {
            max_bytes = max_pixels * 8u;
        }
    }
    if (r.alloc == NULL) {
        r.alloc = qwip_default_alloc;
        r.free_fn = qwip_default_free;
        r.user = NULL;
    }
    r.max_pixels = max_pixels;
    r.max_bytes = max_bytes;
    r.max_workspace = max_workspace;
    *out = r;
    return QWI_OK;
}

QwiStatus qwip_view_validate(const QwiView *view, const char *name,
                             QwiDiagnostic *diag, QwiOperation op) {
    size_t tsize;
    size_t row_bytes;
    size_t total;
    uint64_t wide_row;
    uint64_t wide_total;
    (void)name;
    if (view == NULL) {
        return qwip_fail(diag, op, QWI_ERR_INVALID_ARGUMENT, QWI_DIAG_VIEW,
                         0, 0, 0, 0, "view pointer is NULL");
    }
    if (view->data == NULL) {
        return qwip_fail(diag, op, QWI_ERR_INVALID_ARGUMENT, QWI_DIAG_VIEW,
                         0, 0, 0, 0, "view data is NULL");
    }
    tsize = qwimg_type_size(view->type);
    if (tsize == 0u) {
        return qwip_fail(diag, op, QWI_ERR_INVALID_ARGUMENT, QWI_DIAG_TYPE,
                         0, (uint64_t)view->type, 3, 0,
                         "view sample type is unknown");
    }
    if (view->channels != 1u && view->channels != 3u &&
        view->channels != 4u) {
        return qwip_fail(diag, op, QWI_ERR_INVALID_ARGUMENT,
                         QWI_DIAG_CHANNELS, 0, (uint64_t)view->channels, 4,
                         0, "view channels must be 1, 3 or 4");
    }
    if (view->alpha != QWI_ALPHA_NONE && view->alpha != QWI_ALPHA_STRAIGHT &&
        view->alpha != QWI_ALPHA_PREMULTIPLIED) {
        return qwip_fail(diag, op, QWI_ERR_INVALID_ARGUMENT, QWI_DIAG_ALPHA,
                         0, (uint64_t)view->alpha, 2, 0,
                         "view alpha mode is unknown");
    }
    if (qwimg_channels_for_alpha(view->channels, view->alpha) == 0u) {
        return qwip_fail(diag, op, QWI_ERR_INVALID_ARGUMENT, QWI_DIAG_ALPHA,
                         0, (uint64_t)view->alpha,
                         (uint64_t)view->channels, 0,
                         "channels 4 requires an alpha mode; channels 1/3 requires NONE");
    }
    if (view->width == 0u || view->height == 0u) {
        return qwip_fail(diag, op, QWI_ERR_INVALID_ARGUMENT, QWI_DIAG_VIEW, 0,
                         (uint64_t)view->height, 1, 0,
                         "view width and height must be nonzero");
    }
    if (view->width > QWI_MAX_DIMENSION ||
        view->height > QWI_MAX_DIMENSION) {
        return qwip_fail(diag, op, QWI_ERR_RESOURCE_LIMIT, QWI_DIAG_VIEW, 0,
                         (uint64_t)(view->width > view->height ? view->width
                                                               : view->height),
                         (uint64_t)QWI_MAX_DIMENSION, 0,
                         "view dimension exceeds QWI_MAX_DIMENSION");
    }
    wide_row = (uint64_t)view->width * (uint64_t)view->channels *
               (uint64_t)tsize;
    if (view->height != 0u &&
        view->stride > (size_t)SIZE_MAX / (size_t)view->height) {
        return qwip_fail(diag, op, QWI_ERR_OVERFLOW, QWI_DIAG_OVERFLOW, 0,
                         (uint64_t)view->stride, (uint64_t)SIZE_MAX, 0,
                         "stride*height overflows size_t");
    }
    wide_total = (uint64_t)view->stride * (uint64_t)view->height;
    if (wide_row > (uint64_t)SIZE_MAX || wide_total > (uint64_t)SIZE_MAX) {
        return qwip_fail(diag, op, QWI_ERR_OVERFLOW, QWI_DIAG_OVERFLOW, 0,
                         wide_total, (uint64_t)SIZE_MAX, 0,
                         "row or view byte accounting overflows size_t");
    }
    row_bytes = (size_t)wide_row;
    total = (size_t)wide_total;
    if (view->stride < row_bytes) {
        return qwip_fail(diag, op, QWI_ERR_INVALID_ARGUMENT, QWI_DIAG_STRIDE,
                         0, (uint64_t)view->stride, (uint64_t)row_bytes, 0,
                         "stride is smaller than width*channels*sample_size");
    }
    if (view->size != total) {
        return qwip_fail(diag, op, QWI_ERR_INVALID_ARGUMENT, QWI_DIAG_SIZE, 0,
                         (uint64_t)view->size, (uint64_t)total, 0,
                         "view size must equal stride*height");
    }
    return QWI_OK;
}

int qwimg_view_is_valid(const QwiView *view) {
    QwiDiagnostic local;
    qwimg_diagnostic_init(&local);
    return qwip_view_validate(view, "view", &local, QWI_OP_NONE) == QWI_OK;
}

QwiStatus qwimg_view_init(QwiView *out, void *data, uint32_t width,
                        uint32_t height, uint32_t channels,
                        QwiSampleType type, QwiAlphaMode alpha,
                        size_t stride) {
    size_t tsize;
    size_t row_bytes;
    size_t total;
    size_t use_stride;
    if (out == NULL) return QWI_ERR_INVALID_ARGUMENT;
    if (data == NULL || width == 0u || height == 0u ||
        width > QWI_MAX_DIMENSION || height > QWI_MAX_DIMENSION ||
        (channels != 1u && channels != 3u && channels != 4u) ||
        qwimg_channels_for_alpha(channels, alpha) == 0u) {
        return QWI_ERR_INVALID_ARGUMENT;
    }
    tsize = qwimg_type_size(type);
    if (tsize == 0u) return QWI_ERR_INVALID_ARGUMENT;
    if ((uint64_t)width * channels * tsize > (uint64_t)SIZE_MAX) {
        return QWI_ERR_OVERFLOW;
    }
    row_bytes = (size_t)width * (size_t)channels * tsize;
    use_stride = stride == 0u ? row_bytes : stride;
    if (use_stride < row_bytes) return QWI_ERR_INVALID_ARGUMENT;
    if (use_stride > (size_t)SIZE_MAX / (size_t)height) {
        return QWI_ERR_OVERFLOW;
    }
    total = use_stride * (size_t)height;
    out->data = data;
    out->stride = use_stride;
    out->size = total;
    out->width = width;
    out->height = height;
    out->channels = channels;
    out->type = type;
    out->alpha = alpha;
    return QWI_OK;
}

QwiStatus qwimg_view_subview(const QwiView *base, uint32_t x, uint32_t y,
                           uint32_t width, uint32_t height, QwiView *out) {
    QwiDiagnostic local;
    QwiStatus st;
    size_t tsize;
    size_t offset;
    size_t total;
    if (out == NULL) return QWI_ERR_INVALID_ARGUMENT;
    qwimg_diagnostic_init(&local);
    st = qwip_view_validate(base, "base", &local, QWI_OP_NONE);
    if (st != QWI_OK) return st;
    if (width == 0u || height == 0u ||
        (uint64_t)x + width > base->width ||
        (uint64_t)y + height > base->height) {
        return QWI_ERR_INVALID_ARGUMENT;
    }
    tsize = qwimg_type_size(base->type);
    offset = (size_t)y * base->stride +
             (size_t)x * base->channels * tsize;
    if ((uint64_t)base->stride * height > (uint64_t)SIZE_MAX) {
        return QWI_ERR_OVERFLOW;
    }
    total = base->stride * (size_t)height;
    out->data = (unsigned char *)base->data + offset;
    out->stride = base->stride;
    out->size = total;
    out->width = width;
    out->height = height;
    out->channels = base->channels;
    out->type = base->type;
    out->alpha = base->alpha;
    return QWI_OK;
}

int qwimg_rect_is_valid(const QwiRect *rect, uint32_t width, uint32_t height) {
    if (rect == NULL || rect->width == 0u || rect->height == 0u) return 0;
    if ((uint64_t)rect->x + rect->width > width) return 0;
    if ((uint64_t)rect->y + rect->height > height) return 0;
    return 1;
}

int qwip_same_format(const QwiView *a, const QwiView *b) {
    return a->type == b->type && a->channels == b->channels &&
           a->alpha == b->alpha;
}

int qwip_overlap(const QwiView *a, const QwiView *b) {
    uintptr_t a0;
    uintptr_t a1;
    uintptr_t b0;
    uintptr_t b1;
    if (a == NULL || b == NULL || a->data == NULL || b->data == NULL) {
        return 0;
    }
    a0 = (uintptr_t)a->data;
    b0 = (uintptr_t)b->data;
    if (a->size > UINTPTR_MAX - a0 || b->size > UINTPTR_MAX - b0) {
        return 1;
    }
    a1 = a0 + a->size;
    b1 = b0 + b->size;
    return a0 < b1 && b0 < a1;
}

QwiStatus qwip_budget(const QwipOpts *opts, const QwiView *src,
                      const QwiView *dst, size_t required,
                      QwiDiagnostic *diag, QwiOperation op) {
    uint64_t pixels;
    uint64_t total = 0u;
    uint64_t b;
    (void)src;
    (void)dst;
    (void)op;
    if (src != NULL) {
        pixels = (uint64_t)src->width * (uint64_t)src->height;
        if (pixels > (uint64_t)opts->max_pixels) {
            return qwip_fail(diag, op, QWI_ERR_RESOURCE_LIMIT,
                             QWI_DIAG_BUDGET, 0, pixels,
                             (uint64_t)opts->max_pixels, 0,
                             "source pixels exceed max_pixels");
        }
        if ((uint64_t)src->size > UINT64_MAX - total) {
            return qwip_fail(diag, op, QWI_ERR_RESOURCE_LIMIT,
                             QWI_DIAG_BUDGET, 0, UINT64_MAX,
                             (uint64_t)opts->max_bytes, 0,
                             "byte budget accounting overflow");
        }
        total += (uint64_t)src->size;
    }
    if (dst != NULL) {
        pixels = (uint64_t)dst->width * (uint64_t)dst->height;
        if (pixels > (uint64_t)opts->max_pixels) {
            return qwip_fail(diag, op, QWI_ERR_RESOURCE_LIMIT,
                             QWI_DIAG_BUDGET, 0, pixels,
                             (uint64_t)opts->max_pixels, 0,
                             "destination pixels exceed max_pixels");
        }
        if ((uint64_t)dst->size > UINT64_MAX - total) {
            return qwip_fail(diag, op, QWI_ERR_RESOURCE_LIMIT,
                             QWI_DIAG_BUDGET, 0, UINT64_MAX,
                             (uint64_t)opts->max_bytes, 0,
                             "byte budget accounting overflow");
        }
        total += (uint64_t)dst->size;
    }
    b = (uint64_t)required;
    if (b > UINT64_MAX - total) {
        return qwip_fail(diag, op, QWI_ERR_RESOURCE_LIMIT, QWI_DIAG_BUDGET, 0,
                         UINT64_MAX, (uint64_t)opts->max_bytes, 0,
                         "byte budget accounting overflow");
    }
    total += b;
    if (total > (uint64_t)opts->max_bytes) {
        return qwip_fail(diag, op, QWI_ERR_RESOURCE_LIMIT, QWI_DIAG_BUDGET, 0,
                         total, (uint64_t)opts->max_bytes, 0,
                         "source+destination+workspace bytes exceed max_bytes");
    }
    if ((uint64_t)required > (uint64_t)opts->max_workspace) {
        return qwip_fail(diag, op, QWI_ERR_RESOURCE_LIMIT,
                         QWI_DIAG_BUDGET, 0, (uint64_t)required,
                         (uint64_t)opts->max_workspace, 0,
                         "workspace requirement exceeds max_workspace_bytes");
    }
    return QWI_OK;
}

QwiStatus qwip_scratch_acquire(const QwipOpts *opts, size_t required,
                               QwipScratch *out, QwiDiagnostic *diag,
                               QwiOperation op) {
    void *ptr;
    memset(out, 0, sizeof(*out));
    if (required == 0u) return QWI_OK;
    if ((uint64_t)required > (uint64_t)opts->max_workspace) {
        return qwip_fail(diag, op, QWI_ERR_RESOURCE_LIMIT, QWI_DIAG_BUDGET, 0,
                         (uint64_t)required, (uint64_t)opts->max_workspace, 0,
                         "workspace exceeds max_workspace_bytes");
    }
    if (opts->workspace != NULL) {
        if (opts->workspace_bytes < required) {
            return qwip_fail(diag, op, QWI_ERR_WORKSPACE, QWI_DIAG_WORKSPACE,
                             0, (uint64_t)opts->workspace_bytes,
                             (uint64_t)required, (uint64_t)required,
                             "caller workspace is smaller than required");
        }
        if ((((uintptr_t)opts->workspace) % (uintptr_t)8u) != 0u) {
            return qwip_fail(diag, op, QWI_ERR_INVALID_ARGUMENT,
                             QWI_DIAG_PARAM, 0, 0, 8, (uint64_t)required,
                             "caller workspace must be 8-byte aligned");
        }
        out->data = (unsigned char *)opts->workspace;
        out->bytes = required;
        return QWI_OK;
    }
    ptr = opts->alloc(opts->user, required);
    if (ptr == NULL) {
        return qwip_fail(diag, op, QWI_ERR_OUT_OF_MEMORY, QWI_DIAG_ALLOC, 0,
                         (uint64_t)required, 0, (uint64_t)required,
                         "workspace allocation failed");
    }
    out->data = (unsigned char *)ptr;
    out->owned = ptr;
    out->bytes = required;
    return QWI_OK;
}

void qwip_scratch_release(const QwipOpts *opts, QwipScratch *scratch) {
    if (scratch->owned != NULL) {
        opts->free_fn(opts->user, scratch->owned);
    }
    memset(scratch, 0, sizeof(*scratch));
}

int qwip_cancel_requested(const QwipOpts *opts) {
    if (opts->cancel == NULL) return 0;
    return opts->cancel(opts->cancel_ctx) != 0;
}

QwiStatus qwip_preflight_cancel(const QwipOpts *opts, QwiDiagnostic *diag,
                                QwiOperation op) {
    if (qwip_cancel_requested(opts)) {
        return qwip_fail(diag, op, QWI_ERR_CANCELLED, QWI_DIAG_CANCELLED, 0, 0,
                         0, 0, "cancellation requested before processing");
    }
    return QWI_OK;
}

void qwip_zero_view(QwiView *view) {
    if (view != NULL && view->data != NULL && view->size != 0u) {
        memset(view->data, 0, view->size);
    }
}

QwiStatus qwip_check_finite_input(const QwiView *view, const QwipOpts *opts,
                                  QwiDiagnostic *diag, QwiOperation op,
                                  const char *name) {
    uint32_t x;
    uint32_t y;
    uint32_t c;
    const char *label = name != NULL ? name : "input";
    if (view->type != QWI_TYPE_F32) return QWI_OK;
    for (y = 0; y < view->height; ++y) {
        const unsigned char *row = (const unsigned char *)view->data +
                                   (size_t)y * view->stride;
        if (qwip_cancel_requested(opts)) {
            return qwip_fail(diag, op, QWI_ERR_CANCELLED, QWI_DIAG_CANCELLED,
                             0, y, 0, 0, "cancellation requested during pre-scan");
        }
        for (x = 0; x < view->width; ++x) {
            for (c = 0; c < view->channels; ++c) {
                float f;
                memcpy(&f, row + ((size_t)x * view->channels + c) * 4u,
                       sizeof(f));
                if (!isfinite((double)f)) {
                    uint64_t off = (uint64_t)y * view->stride +
                                   ((uint64_t)x * view->channels + c) * 4u;
                    return qwip_fail(diag, op, QWI_ERR_NONFINITE,
                                     QWI_DIAG_NONFINITE, off, 0, 0, 0,
                                     label);
                }
            }
        }
    }
    return QWI_OK;
}

QwiStatus qwip_status_from_pixel(QwPixelStatus status) {
    switch (status) {
    case QW_PIXEL_OK: return QWI_OK;
    case QW_PIXEL_ERR_INVALID_ARGUMENT: return QWI_ERR_INVALID_ARGUMENT;
    case QW_PIXEL_ERR_OUT_OF_MEMORY: return QWI_ERR_OUT_OF_MEMORY;
    case QW_PIXEL_ERR_UNSUPPORTED: return QWI_ERR_UNSUPPORTED;
    case QW_PIXEL_ERR_RESOURCE_LIMIT: return QWI_ERR_RESOURCE_LIMIT;
    case QW_PIXEL_ERR_CANCELLED: return QWI_ERR_CANCELLED;
    default: return QWI_ERR_INTERNAL;
    }
}

size_t qwip_row_active_bytes(const QwiView *view) {
    return (size_t)view->width * (size_t)view->channels *
           qwimg_type_size(view->type);
}

size_t qwip_pixel_bytes(const QwiView *view) {
    return (size_t)view->channels * qwimg_type_size(view->type);
}

double qwip_max_for_type(QwiSampleType type) {
    switch (type) {
    case QWI_TYPE_U8: return 255.0;
    case QWI_TYPE_U16: return 65535.0;
    case QWI_TYPE_F32: return 1.0;
    default: return 1.0;
    }
}

double qwip_read_norm(const QwiView *view, uint32_t x, uint32_t y,
                      uint32_t channel) {
    const unsigned char *row = (const unsigned char *)view->data +
                               (size_t)y * view->stride;
    size_t tsize = qwimg_type_size(view->type);
    const unsigned char *p = row + ((size_t)x * view->channels + channel) * tsize;
    if (view->type == QWI_TYPE_U8) {
        return (double)p[0] / 255.0;
    }
    if (view->type == QWI_TYPE_U16) {
        uint16_t v;
        memcpy(&v, p, sizeof(v));
        return (double)v / 65535.0;
    }
    {
        float f;
        memcpy(&f, p, sizeof(f));
        return (double)f;
    }
}

float qwip_read_f32(const QwiView *view, uint32_t x, uint32_t y,
                    uint32_t channel) {
    const unsigned char *row = (const unsigned char *)view->data +
                               (size_t)y * view->stride;
    const unsigned char *p = row + ((size_t)x * view->channels + channel) * 4u;
    float f;
    memcpy(&f, p, sizeof(f));
    return f;
}

void qwip_write_raw_pixel(QwiView *dst, uint32_t x, uint32_t y,
                          const uint8_t *pixel) {
    unsigned char *row = (unsigned char *)dst->data + (size_t)y * dst->stride;
    memcpy(row + (size_t)x * qwip_pixel_bytes(dst), pixel,
           qwip_pixel_bytes(dst));
}

void qwip_copy_raw_pixel(const QwiView *src, uint32_t sx, uint32_t sy,
                         QwiView *dst, uint32_t dx, uint32_t dy) {
    const unsigned char *row = (const unsigned char *)src->data +
                               (size_t)sy * src->stride;
    size_t bytes = qwip_pixel_bytes(src);
    unsigned char *drow = (unsigned char *)dst->data +
                          (size_t)dy * dst->stride;
    memcpy(drow + (size_t)dx * bytes,
           row + (size_t)sx * bytes, bytes);
}

double qwip_clamp01(double value) {
    if (!(value > 0.0)) return 0.0;
    if (value > 1.0) return 1.0;
    return value;
}

int qwip_is_integer(const QwiView *view) {
    return view->type != QWI_TYPE_F32;
}

QwiStatus qwip_check_pair(const QwiView *src, QwiView *dst, QwiOperation op,
                          QwiDiagnostic *diag) {
    QwiStatus st;
    st = qwip_view_validate(src, "source", diag, op);
    if (st != QWI_OK) return st;
    st = qwip_view_validate(dst, "destination", diag, op);
    if (st != QWI_OK) return st;
    if (!qwip_same_format(src, dst)) {
        return qwip_fail(diag, op, QWI_ERR_UNSUPPORTED, QWI_DIAG_UNSUPPORTED,
                         0, (uint64_t)src->type, (uint64_t)dst->type, 0,
                         "source and destination must have the same type, channels and alpha mode");
    }
    if (qwip_overlap(src, dst)) {
        return qwip_fail(diag, op, QWI_ERR_ALIAS, QWI_DIAG_ALIAS, 0, 0, 0, 0,
                         "source and destination overlap; in-place is not supported");
    }
    return QWI_OK;
}

void qwip_stats_init(QwipStats *stats) {
    stats->loss_flags = 0u;
    stats->clipped = 0;
}

int qwip_pixel_format_for(const QwiView *view, QwPixelFormat *format) {
    if (view->type != QWI_TYPE_U8) return 0;
    if (view->channels == 1u && view->alpha == QWI_ALPHA_NONE) {
        *format = QW_PIXEL_GRAY8;
        return 1;
    }
    if (view->channels == 3u && view->alpha == QWI_ALPHA_NONE) {
        *format = QW_PIXEL_RGB24;
        return 1;
    }
    if (view->channels == 4u && view->alpha == QWI_ALPHA_STRAIGHT) {
        *format = QW_PIXEL_RGBA32;
        return 1;
    }
    if (view->channels == 4u && view->alpha == QWI_ALPHA_PREMULTIPLIED) {
        *format = QW_PIXEL_RGBA32_PREMUL;
        return 1;
    }
    return 0;
}

int qwip_to_pixel_image(const QwiView *view, QwPixelImage *image) {
    QwPixelFormat format;
    if (!qwip_pixel_format_for(view, &format)) return 0;
    image->pixels = (uint8_t *)view->data;
    image->size = view->size;
    image->stride = view->stride;
    image->width = view->width;
    image->height = view->height;
    image->format = format;
    return 1;
}

QwPixelAffine qwip_matrix_to_pixel_affine(const QwgMatrix *m) {
    QwPixelAffine a;
    a.m00 = m->a;
    a.m01 = m->c;
    a.m02 = m->e;
    a.m10 = m->b;
    a.m11 = m->d;
    a.m12 = m->f;
    return a;
}

int qwip_matrix_finite(const QwgMatrix *m) {
    return isfinite(m->a) && isfinite(m->b) && isfinite(m->c) &&
           isfinite(m->d) && isfinite(m->e) && isfinite(m->f);
}

int qwip_sampling_edge_valid(QwiEdgeMode edge) {
    return edge == QWI_EDGE_CLAMP || edge == QWI_EDGE_TRANSPARENT;
}

int qwip_filter_border_valid(QwiFilterBorder border) {
    return border == QWI_BORDER_CLAMP || border == QWI_BORDER_REFLECT ||
           border == QWI_BORDER_ZERO;
}

int qwip_filter_index(QwiEdgeMode edge, int64_t v, uint32_t dim) {
    int64_t d = (int64_t)dim;
    if (edge == QWI_EDGE_ZERO) {
        if (v < 0 || v >= d) return -1;
        return (int)v;
    }
    if (edge == QWI_EDGE_CLAMP) {
        if (v < 0) return 0;
        if (v >= d) return dim - 1u;
        return (int)v;
    }
    /* REFLECT (half-sample mirror, no repeated edge sample). */
    if (d <= 1) return 0;
    {
        int64_t period = 2 * d - 2;
        int64_t r = v % period;
        if (r < 0) r += period;
        if (r >= d) r = period - r;
        return (int)r;
    }
}

void qwip_emit_pixel(QwiView *dst, uint32_t x, uint32_t y,
                     const double values[4], QwipStats *stats) {
    qwip_emit_pixel_q(dst, x, y, values, stats, 1);
}

void qwip_emit_pixel_q(QwiView *dst, uint32_t x, uint32_t y,
                       const double values[4], QwipStats *stats,
                       int quantize_flag) {
    double v[4];
    uint32_t c;
    size_t tsize = qwimg_type_size(dst->type);
    unsigned char *row = (unsigned char *)dst->data + (size_t)y * dst->stride;
    unsigned char *out = row + (size_t)x * dst->channels * tsize;
    int premul = dst->channels == 4u &&
                 dst->alpha == QWI_ALPHA_PREMULTIPLIED;
    for (c = 0; c < dst->channels; ++c) {
        double t = values[c];
        if (!(t == t)) {
            t = 0.0;
            stats->loss_flags |= QWI_LOSS_CLIP;
            stats->clipped++;
        }
        if (t < 0.0) {
            t = 0.0;
            stats->loss_flags |= QWI_LOSS_CLIP;
            stats->clipped++;
        } else if (t > 1.0) {
            t = 1.0;
            stats->loss_flags |= QWI_LOSS_CLIP;
            stats->clipped++;
        }
        v[c] = t;
    }
    if (premul) {
        for (c = 0; c < 3u; ++c) {
            if (v[c] > v[3]) {
                v[c] = v[3];
                stats->loss_flags |= QWI_LOSS_PREMUL_CLAMP;
                stats->clipped++;
            }
        }
    }
    if (quantize_flag && dst->type != QWI_TYPE_F32) {
        stats->loss_flags |= QWI_LOSS_QUANTIZATION;
    }
    for (c = 0; c < dst->channels; ++c) {
        if (dst->type == QWI_TYPE_U8) {
            double q = floor(v[c] * 255.0 + 0.5);
            uint8_t b = (uint8_t)q;
            out[c] = b;
        } else if (dst->type == QWI_TYPE_U16) {
            uint32_t q = (uint32_t)floor(v[c] * 65535.0 + 0.5);
            uint16_t w = (uint16_t)q;
            memcpy(out + (size_t)c * 2u, &w, sizeof(w));
        } else {
            float f = (float)v[c];
            memcpy(out + (size_t)c * 4u, &f, sizeof(f));
        }
    }
}

QwiStatus qwip_transfer_apply(double input, QwiTransferMode mode,
                              double *output) {
    QwcStatus st;
    double in = qwip_clamp01(input);
    switch (mode) {
    case QWI_TRANSFER_SRGB_DECODE:
        st = qwc_transfer_srgb_decode(in, output);
        break;
    case QWI_TRANSFER_SRGB_ENCODE:
        st = qwc_transfer_srgb_encode(in, output);
        break;
    case QWI_TRANSFER_PQ_EOTF:
        st = qwc_transfer_pq_eotf(in, output);
        break;
    case QWI_TRANSFER_PQ_OETF:
        st = qwc_transfer_pq_oetf(in, output);
        break;
    case QWI_TRANSFER_HLG_OETF:
        st = qwc_transfer_hlg_oetf(in, output);
        break;
    case QWI_TRANSFER_HLG_INVERSE_OETF:
        st = qwc_transfer_hlg_inverse_oetf(in, output);
        break;
    default:
        return QWI_ERR_INVALID_ARGUMENT;
    }
    if (st != QWC_OK) return QWI_ERR_INTERNAL;
    return QWI_OK;
}

int qwip_color_channels(const QwiView *view) {
    if (view == NULL) return 0;
    if (view->channels == 4u) return 3;
    return (int)view->channels;
}

int qwip_is_premultiplied_rgba(const QwiView *view) {
    return view != NULL && view->channels == 4u &&
           view->alpha == QWI_ALPHA_PREMULTIPLIED;
}
