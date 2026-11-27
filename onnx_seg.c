#if defined(_WIN32) && !defined(_stdcall) && !defined(_MSC_VER)
#define _stdcall __stdcall
#endif

#if !defined(_MSC_VER)
#define _In_
#define _Out_
#define _Inout_
#define _In_opt_
#define _Inout_opt_
#define _In_z_
#define _In_reads_(n)
#define _In_reads_opt_(n)
#define _In_reads_z_(n)
#define _In_reads_bytes_(n)
#define _In_reads_opt_z_(n)
#define _Inout_updates_(n)
#define _Out_writes_(n)
#define _Out_writes_opt_(n)
#define _Out_writes_z_(n)
#define _Out_writes_bytes_(n)
#define _Out_writes_bytes_all_(n)
#define _Out_writes_all_(n)
#define _Out_writes_to_(a,b)
#define _Out_writes_bytes_to_(a,b)
#define _Out_bytecap_post_bytecount_(a,b)
#define _Outptr_
#define _Outptr_opt_
#define _Outptr_result_maybenull_
#define _Outptr_result_z_
#define _Outptr_opt_result_z_
#define _Outptr_result_buffer_(n)
#define _Outptr_result_buffer_maybenull_(n)
#define _Check_return_
#define _Ret_maybenull_
#define _Ret_notnull_
#define _Ret_z_
#define _Ret_writes_(n)
#define _Ret_writes_bytes_(n)
#define _Field_size_(n)
#define _Field_size_bytes_(n)
#define _Field_size_opt_(n)
#define _Post_invalid_
#define _Analysis_noreturn_
#define _Success_(x)
#define _Use_decl_annotations_
#define _Frees_ptr_
#define _Frees_ptr_opt_
#define _Frees_ptr_opt_impl_
#define _Must_inspect_result_
#endif

#include "onnx_seg.h"
#include "onnxruntime_c_api.h"

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define MODEL_SIZE 320

struct OnnxSeg {
    OrtEnv            *env;
    OrtSession        *session;
    OrtSessionOptions *opts;
    OrtMemoryInfo     *mem;
    char              *input_name;
    char              *output_name;
};

static HMODULE           g_dll      = NULL;
static const OrtApi     *g_api      = NULL;
static const OrtApiBase *g_api_base = NULL;

static int load_ort(void) {
    if (g_api) return 1;
    g_dll = LoadLibraryA("onnxruntime.dll");
    if (!g_dll) return 0;
    typedef const OrtApiBase *(ORT_API_CALL *GetBaseFn)(void);
    GetBaseFn fn = (GetBaseFn)GetProcAddress(g_dll, "OrtGetApiBase");
    if (!fn) return 0;
    g_api_base = fn();
    g_api = g_api_base->GetApi(ORT_API_VERSION);
    return g_api != NULL;
}

static void print_err(const char *ctx, OrtStatus *st) {
    if (!st) return;
    const char *msg = g_api->GetErrorMessage(st);
    fprintf(stderr, "  [onnx] %s: %s\n", ctx, msg);
    g_api->ReleaseStatus(st);
}

static void *read_whole_file(const char *path, size_t *out_size) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (sz <= 0) { fclose(f); return NULL; }
    void *buf = malloc((size_t)sz);
    if (!buf) { fclose(f); return NULL; }
    if (fread(buf, 1, (size_t)sz, f) != (size_t)sz) {
        free(buf); fclose(f); return NULL;
    }
    fclose(f);
    *out_size = (size_t)sz;
    return buf;
}

static void resize_u8_bilinear(const uint8_t *src, int sw, int sh,
                               uint8_t *dst, int dw, int dh) {
    float sx = (float)sw / dw, sy = (float)sh / dh;
    for (int y = 0; y < dh; y++) {
        for (int x = 0; x < dw; x++) {
            float fx = (x + 0.5f) * sx - 0.5f;
            float fy = (y + 0.5f) * sy - 0.5f;
            int x0 = (int)floorf(fx), y0 = (int)floorf(fy);
            int x1 = x0 + 1, y1 = y0 + 1;
            float tx = fx - x0, ty = fy - y0;
            if (x0 < 0) x0 = 0; if (x1 < 0) x1 = 0;
            if (x0 >= sw) x0 = sw - 1; if (x1 >= sw) x1 = sw - 1;
            if (y0 < 0) y0 = 0; if (y1 < 0) y1 = 0;
            if (y0 >= sh) y0 = sh - 1; if (y1 >= sh) y1 = sh - 1;
            for (int c = 0; c < 3; c++) {
                float v00 = src[(y0 * sw + x0) * 3 + c], v10 = src[(y0 * sw + x1) * 3 + c];
                float v01 = src[(y1 * sw + x0) * 3 + c], v11 = src[(y1 * sw + x1) * 3 + c];
                float v = (1 - tx) * (1 - ty) * v00 + tx * (1 - ty) * v10
                        + (1 - tx) * ty * v01 + tx * ty * v11;
                dst[(y * dw + x) * 3 + c] = (uint8_t)(v + 0.5f);
            }
        }
    }
}

static void preprocess(const uint8_t *rgb, int w, int h, float *tensor) {
    uint8_t *rs = malloc(MODEL_SIZE * MODEL_SIZE * 3);
    resize_u8_bilinear(rgb, w, h, rs, MODEL_SIZE, MODEL_SIZE);

    float maxv = 1.0f;
    for (int i = 0; i < MODEL_SIZE * MODEL_SIZE * 3; i++)
        if (rs[i] > maxv) maxv = rs[i];

    static const float mean[3] = {0.485f, 0.456f, 0.406f};
    static const float stdv[3] = {0.229f, 0.224f, 0.225f};

    for (int c = 0; c < 3; c++)
        for (int i = 0; i < MODEL_SIZE * MODEL_SIZE; i++) {
            float v = rs[i * 3 + c] / maxv;
            tensor[c * MODEL_SIZE * MODEL_SIZE + i] = (v - mean[c]) / stdv[c];
        }
    free(rs);
}

static void postprocess(const float *mask, int mw, int mh,
                        uint8_t *alpha, int w, int h) {
    float mn = mask[0], mx = mask[0];
    for (int i = 1; i < mw * mh; i++) {
        if (mask[i] < mn) mn = mask[i];
        if (mask[i] > mx) mx = mask[i];
    }
    float range = mx - mn;
    if (range < 1e-6f) range = 1.0f;

    float sx = (float)mw / w, sy = (float)mh / h;
    for (int y = 0; y < h; y++) {
        for (int x = 0; x < w; x++) {
            float fx = (x + 0.5f) * sx - 0.5f;
            float fy = (y + 0.5f) * sy - 0.5f;
            int x0 = (int)floorf(fx), y0 = (int)floorf(fy);
            int x1 = x0 + 1, y1 = y0 + 1;
            float tx = fx - x0, ty = fy - y0;
            if (x0 < 0) x0 = 0; if (x1 < 0) x1 = 0;
            if (x0 >= mw) x0 = mw - 1; if (x1 >= mw) x1 = mw - 1;
            if (y0 < 0) y0 = 0; if (y1 < 0) y1 = 0;
            if (y0 >= mh) y0 = mh - 1; if (y1 >= mh) y1 = mh - 1;
            float v00 = mask[y0 * mw + x0], v10 = mask[y0 * mw + x1];
            float v01 = mask[y1 * mw + x0], v11 = mask[y1 * mw + x1];
            float v = (1 - tx) * (1 - ty) * v00 + tx * (1 - ty) * v10
                    + (1 - tx) * ty * v01 + tx * ty * v11;
            v = (v - mn) / range;
            if (v < 0) v = 0;
            if (v > 1) v = 1;
            alpha[y * w + x] = (uint8_t)(v * 255.0f + 0.5f);
        }
    }
}

static char *first_output_name(OrtSession *sess) {
    OrtAllocator *alloc = NULL;
    (void)g_api->GetAllocatorWithDefaultOptions(&alloc);

    size_t count = 0;
    if (g_api->SessionGetOutputCount(sess, &count) != NULL || count == 0)
        return NULL;

    for (size_t i = 0; i < count; i++) {
        char *name = NULL;
        if (g_api->SessionGetOutputName(sess, i, alloc, &name) == NULL) {
            if (name && strcmp(name, "d0") == 0) return name;
            if (name) (void)g_api->AllocatorFree(alloc, name);
        }
    }
    char *name = NULL;
    if (g_api->SessionGetOutputName(sess, 0, alloc, &name) == NULL)
        return name;
    return NULL;
}

OnnxSeg *onnx_seg_create(const char *model_path) {
    if (!load_ort()) {
        fprintf(stderr, "  [onnx] onnxruntime.dll not found next to exe\n");
        return NULL;
    }

    size_t model_size = 0;
    void *model_data = read_whole_file(model_path, &model_size);
    if (!model_data) {
        fprintf(stderr, "  [onnx] cannot read model: %s\n", model_path);
        return NULL;
    }

    OnnxSeg *s = calloc(1, sizeof(*s));
    OrtStatus *st;

    st = g_api->CreateEnv(ORT_LOGGING_LEVEL_ERROR, "goobaybg", &s->env);
    if (st) { print_err("CreateEnv", st); free(model_data); free(s); return NULL; }

    st = g_api->CreateSessionOptions(&s->opts);
    if (st) { print_err("CreateSessionOptions", st); free(model_data); onnx_seg_destroy(s); return NULL; }

    (void)g_api->SetIntraOpNumThreads(s->opts, 0);
    (void)g_api->SetSessionGraphOptimizationLevel(s->opts, ORT_ENABLE_ALL);

    st = g_api->CreateSessionFromArray(s->env, model_data, model_size, s->opts, &s->session);
    free(model_data);

    if (st) { print_err("CreateSessionFromArray (model load)", st); onnx_seg_destroy(s); return NULL; }

    st = g_api->CreateCpuMemoryInfo(OrtArenaAllocator, OrtMemTypeDefault, &s->mem);
    if (st) { print_err("CreateCpuMemoryInfo", st); onnx_seg_destroy(s); return NULL; }

    OrtAllocator *alloc = NULL;
    (void)g_api->GetAllocatorWithDefaultOptions(&alloc);
    (void)g_api->SessionGetInputName(s->session, 0, alloc, &s->input_name);
    s->output_name = first_output_name(s->session);

    if (!s->input_name || !s->output_name) {
        fprintf(stderr, "  [onnx] cannot enumerate input/output names\n");
        onnx_seg_destroy(s);
        return NULL;
    }
    return s;
}

void onnx_seg_destroy(OnnxSeg *s) {
    if (!s) return;
    OrtAllocator *alloc = NULL;
    if (g_api && s->session) (void)g_api->GetAllocatorWithDefaultOptions(&alloc);
    if (alloc && s->input_name)  (void)g_api->AllocatorFree(alloc, s->input_name);
    if (alloc && s->output_name) (void)g_api->AllocatorFree(alloc, s->output_name);
    if (g_api && s->mem)     g_api->ReleaseMemoryInfo(s->mem);
    if (g_api && s->session) g_api->ReleaseSession(s->session);
    if (g_api && s->opts)    g_api->ReleaseSessionOptions(s->opts);
    if (g_api && s->env)     g_api->ReleaseEnv(s->env);
    free(s);
}

int onnx_seg_run(OnnxSeg *s, const uint8_t *rgb, int w, int h, uint8_t *alpha_out) {
    if (!s || !s->session) return 0;

    float *input_data = malloc(3 * MODEL_SIZE * MODEL_SIZE * sizeof(float));
    preprocess(rgb, w, h, input_data);

    int64_t shape[4] = {1, 3, MODEL_SIZE, MODEL_SIZE};
    OrtValue *input_tensor = NULL;
    OrtStatus *st = g_api->CreateTensorWithDataAsOrtValue(
        s->mem, input_data, 3 * MODEL_SIZE * MODEL_SIZE * sizeof(float),
        shape, 4, ONNX_TENSOR_ELEMENT_DATA_TYPE_FLOAT, &input_tensor);
    if (st) { print_err("CreateTensor", st); free(input_data); return 0; }

    const char *in_names[]  = {s->input_name};
    const char *out_names[] = {s->output_name};
    const OrtValue *inputs[] = {input_tensor};
    OrtValue *outputs[1] = {NULL};

    st = g_api->Run(s->session, NULL, in_names, inputs, 1, out_names, 1, outputs);

    free(input_data);
    g_api->ReleaseValue(input_tensor);

    if (st) { print_err("Run", st); return 0; }
    if (!outputs[0]) return 0;

    OrtTensorTypeAndShapeInfo *info = NULL;
    st = g_api->GetTensorTypeAndShape(outputs[0], &info);
    if (st) { print_err("GetTensorTypeAndShape", st); g_api->ReleaseValue(outputs[0]); return 0; }

    size_t nd = 0;
    (void)g_api->GetDimensionsCount(info, &nd);
    int64_t dims[8] = {0};
    if (nd > 8) nd = 8;
    (void)g_api->GetDimensions(info, dims, nd);
    g_api->ReleaseTensorTypeAndShapeInfo(info);

    int mh = (int)dims[nd - 2];
    int mw = (int)dims[nd - 1];

    void *raw = NULL;
    st = g_api->GetTensorMutableData(outputs[0], &raw);
    if (st) { print_err("GetTensorMutableData", st); g_api->ReleaseValue(outputs[0]); return 0; }

    postprocess((const float *)raw, mw, mh, alpha_out, w, h);
    g_api->ReleaseValue(outputs[0]);
    return 1;
}