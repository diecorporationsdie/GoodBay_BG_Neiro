#include "process.h"
#include "image.h"
#include "bg.h"
#include "onnx_seg.h"

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static OnnxSeg *g_seg = NULL;
static int      g_init_done = 0;
static char     g_model_override[MAX_PATH] = {0};

static void exe_dir(char *out, size_t n) {
    DWORD len = GetModuleFileNameA(NULL, out, (DWORD)n);
    if (!len) { out[0] = '\0'; return; }
    for (DWORD i = len; i > 0; i--) {
        if (out[i - 1] == '\\' || out[i - 1] == '/') { out[i - 1] = '\0'; return; }
    }
    out[0] = '\0';
}

static void print_model_size(const char *path) {
    WIN32_FILE_ATTRIBUTE_DATA fad;
    if (!GetFileAttributesExA(path, GetFileExInfoStandard, &fad)) return;
    ULONGLONG size = ((ULONGLONG)fad.nFileSizeHigh << 32) | fad.nFileSizeLow;
    printf("  [model] size: %.1f MB\n", (double)size / (1024.0 * 1024.0));
}

static void print_cache_marker(void) {
    /* Чтобы ловить "один и тот же файл под разными именами":
       если u2net.onnx и u2netp.onnx совпадают по размеру — это копия. */
    char base[MAX_PATH], a[MAX_PATH], b[MAX_PATH];
    exe_dir(base, sizeof(base));
    snprintf(a, sizeof(a), "%s\\models\\u2net.onnx", base);
    snprintf(b, sizeof(b), "%s\\models\\u2netp.onnx", base);

    WIN32_FILE_ATTRIBUTE_DATA fa, fb;
    if (!GetFileAttributesExA(a, GetFileExInfoStandard, &fa)) return;
    if (!GetFileAttributesExA(b, GetFileExInfoStandard, &fb)) return;

    ULONGLONG sa = ((ULONGLONG)fa.nFileSizeHigh << 32) | fa.nFileSizeLow;
    ULONGLONG sb = ((ULONGLONG)fb.nFileSizeHigh << 32) | fb.nFileSizeLow;
    if (sa == sb)
        printf("  [model] WARNING: u2net.onnx and u2netp.onnx have same size "
               "(%llu B) — probably one is a copy of the other\n", sa);
}

void onnx_seg_set_model(const char *path_or_name) {
    if (!path_or_name || !path_or_name[0]) {
        g_model_override[0] = '\0';
    } else {
        strncpy(g_model_override, path_or_name, MAX_PATH - 1);
        g_model_override[MAX_PATH - 1] = '\0';
    }
    g_init_done = 0;
    if (g_seg) { onnx_seg_destroy(g_seg); g_seg = NULL; }
}

static int resolve_model_path(char *path, size_t n) {
    char base[MAX_PATH];
    exe_dir(base, sizeof(base));

    if (g_model_override[0]) {
        int is_abs = (g_model_override[0] == '\\' || g_model_override[0] == '/')
                  || (g_model_override[1] == ':');
        if (is_abs) {
            snprintf(path, n, "%s", g_model_override);
        } else if (strstr(g_model_override, ".onnx")) {
            snprintf(path, n, "%s\\models\\%s", base, g_model_override);
        } else {
            snprintf(path, n, "%s\\models\\%s.onnx", base, g_model_override);
        }
        return GetFileAttributesA(path) != INVALID_FILE_ATTRIBUTES;
    }

    static const char *candidates[] = {
        "u2net.onnx", "isnet-general-use.onnx", "isnet.onnx", "u2netp.onnx", NULL
    };
    for (int i = 0; candidates[i]; i++) {
        char t[MAX_PATH];
        snprintf(t, sizeof(t), "%s\\models\\%s", base, candidates[i]);
        if (GetFileAttributesA(t) != INVALID_FILE_ATTRIBUTES) {
            snprintf(path, n, "%s", t);
            printf("  [model] auto-detected: %s\n", candidates[i]);
            return 1;
        }
    }
    snprintf(path, n, "%s\\models\\u2netp.onnx", base);
    return 0;
}

static void init_onnx_once(void) {
    if (g_init_done) return;
    g_init_done = 1;

    if (g_model_override[0])
        printf("  [model] requested: %s\n", g_model_override);
    print_cache_marker();

    char path[MAX_PATH];
    int exists = resolve_model_path(path, sizeof(path));
    if (!exists) {
        fprintf(stderr, "  [onnx] WARNING: model not found: %s\n", path);
        fprintf(stderr, "  [onnx] falling back to channel_alpha\n");
        return;
    }

    g_seg = onnx_seg_create(path);
    if (g_seg) {
        printf("  [onnx] loaded: %s\n", path);
        print_model_size(path);
    } else {
        printf("  [onnx] unavailable, using channel_alpha fallback\n");
    }
}

int process_one(const char *in_path, const char *out_path, int tol) {
    (void)tol;
    Image im;
    if (!image_load(in_path, &im)) {
        fprintf(stderr, "[skip] %s: load failed\n", in_path);
        return -1;
    }

    int W = im.w, H = im.h, N = W * H;
    printf("[run]  %s (%dx%d)\n", in_path, W, H);

    init_onnx_once();

    uint8_t *alpha = malloc(N);
    int used_onnx = 0;
    if (g_seg) {
        used_onnx = onnx_seg_run(g_seg, im.rgb, W, H, alpha);
        if (used_onnx) printf("  [onnx] mask ok\n");
    }
    if (!used_onnx) channel_alpha(&im, alpha);

    uint8_t *out = malloc(N * 4);
    for (int i = 0; i < N; i++) {
        out[i * 4 + 0] = im.rgb[i * 3 + 0];
        out[i * 4 + 1] = im.rgb[i * 3 + 1];
        out[i * 4 + 2] = im.rgb[i * 3 + 2];
        out[i * 4 + 3] = alpha[i];
    }
    int ok = image_save_rgba_png(out_path, W, H, out);

    free(out);
    free(alpha);
    image_free(&im);

    if (!ok) { fprintf(stderr, "[fail] %s: write failed\n", out_path); return -1; }
    printf("       -> %s\n", out_path);
    return 0;
}