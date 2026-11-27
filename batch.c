#include "batch.h"
#include "process.h"

#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MODEL_MAX       32
#define MODEL_NAME_MAX  260
#define WIN_CLASS_NAME  "GooBayBGModelChooser"
#define ID_LIST         100
#define ID_SELECT_BTN   101

typedef struct {
    char      name[MODEL_NAME_MAX];
    ULONGLONG size;
} ModelEntry;

static int g_selected_index = -1;

static void exe_dir(char *out, size_t n) {
    DWORD len = GetModuleFileNameA(NULL, out, (DWORD)n);
    if (!len) { out[0] = '\0'; return; }
    for (DWORD i = len; i > 0; i--) {
        if (out[i - 1] == '\\' || out[i - 1] == '/') { out[i - 1] = '\0'; return; }
    }
    out[0] = '\0';
}

static int has_image_ext(const char *name) {
    static const char *exts[] = {
        ".png", ".jpg", ".jpeg", ".bmp", ".tga",
        ".gif", ".hdr", ".psd", ".pnm", NULL
    };
    const char *dot = strrchr(name, '.');
    if (!dot) return 0;
    for (int i = 0; exts[i]; i++)
        if (_stricmp(dot, exts[i]) == 0) return 1;
    return 0;
}

static void msgbox(const char *text, UINT type) {
    MessageBoxA(NULL, text, "GooBayBG", MB_OK | type);
}

static void format_size(ULONGLONG bytes, char *out, size_t n) {
    double mb = (double)bytes / (1024.0 * 1024.0);
    if (mb >= 1.0) snprintf(out, n, "%.1f MB", mb);
    else           snprintf(out, n, "%.0f KB", (double)bytes / 1024.0);
}

/* --- Input files --- */

static int collect_input_files(const char *input_dir, char ***out_files) {
    char pattern[MAX_PATH];
    snprintf(pattern, sizeof(pattern), "%s\\*", input_dir);

    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) return -1;

    char **files = NULL;
    int n = 0, cap = 0;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        if (!has_image_ext(fd.cFileName)) continue;
        if (n >= cap) {
            cap = cap ? cap * 2 : 32;
            files = realloc(files, sizeof(char *) * cap);
        }
        files[n++] = _strdup(fd.cFileName);
    } while (FindNextFileA(h, &fd));
    FindClose(h);

    *out_files = files;
    return n;
}

static void free_file_list(char **files, int n) {
    if (!files) return;
    for (int i = 0; i < n; i++) free(files[i]);
    free(files);
}

/* --- Model scan --- */

static int scan_models(ModelEntry *entries) {
    char base[MAX_PATH], pattern[MAX_PATH];
    exe_dir(base, sizeof(base));
    snprintf(pattern, sizeof(pattern), "%s\\models\\*.onnx", base);

    WIN32_FIND_DATAA fd;
    HANDLE h = FindFirstFileA(pattern, &fd);
    if (h == INVALID_HANDLE_VALUE) return 0;

    int n = 0;
    do {
        if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
        if (n >= MODEL_MAX) break;
        strncpy(entries[n].name, fd.cFileName, MODEL_NAME_MAX - 1);
        entries[n].name[MODEL_NAME_MAX - 1] = '\0';
        entries[n].size = ((ULONGLONG)fd.nFileSizeHigh << 32) | fd.nFileSizeLow;
        n++;
    } while (FindNextFileA(h, &fd));
    FindClose(h);
    return n;
}

/* --- Chooser window --- */

static void chooser_populate_list(HWND hwnd, const ModelEntry *entries, int count) {
    HWND list = GetDlgItem(hwnd, ID_LIST);
    for (int i = 0; i < count; i++) {
        char base[MODEL_NAME_MAX], disp[MODEL_NAME_MAX + 32], sz[32];
        strncpy(base, entries[i].name, MODEL_NAME_MAX - 1);
        base[MODEL_NAME_MAX - 1] = '\0';
        char *dot = strrchr(base, '.');
        if (dot) *dot = '\0';
        format_size(entries[i].size, sz, sizeof(sz));
        snprintf(disp, sizeof(disp), "%s  (%s)", base, sz);
        SendMessageA(list, LB_ADDSTRING, 0, (LPARAM)disp);
    }
    SendMessageA(list, LB_SETCURSEL, 0, 0);
}

static LRESULT CALLBACK chooser_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
    case WM_CREATE: {
        HINSTANCE hinst = ((LPCREATESTRUCT)lp)->hInstance;
        CreateWindowExA(0, "STATIC", "Select model to use:",
            WS_CHILD | WS_VISIBLE, 10, 10, 440, 20, hwnd, NULL, hinst, NULL);
        CreateWindowExA(WS_EX_CLIENTEDGE, "LISTBOX", "",
            WS_CHILD | WS_VISIBLE | WS_VSCROLL | WS_TABSTOP |
            LBS_NOTIFY | LBS_NOINTEGRALHEIGHT,
            10, 32, 440, 200, hwnd, (HMENU)ID_LIST, hinst, NULL);
        CreateWindowExA(0, "BUTTON", "Select",
            WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_PUSHBUTTON,
            370, 242, 80, 28, hwnd, (HMENU)ID_SELECT_BTN, hinst, NULL);
        return 0;
    }
    case WM_COMMAND: {
        HWND list = GetDlgItem(hwnd, ID_LIST);
        UINT id   = LOWORD(wp);
        UINT code = HIWORD(wp);

        if (id == ID_SELECT_BTN && code == BN_CLICKED) {
            int i = (int)SendMessageA(list, LB_GETCURSEL, 0, 0);
            if (i == LB_ERR) {
                MessageBoxA(hwnd, "Pick a model from the list first.",
                            "GooBayBG", MB_OK | MB_ICONWARNING);
                return 0;
            }
            g_selected_index = i;
            DestroyWindow(hwnd);
        } else if (id == ID_LIST && code == LBN_DBLCLK) {
            int i = (int)SendMessageA(list, LB_GETCURSEL, 0, 0);
            if (i != LB_ERR) { g_selected_index = i; DestroyWindow(hwnd); }
        }
        return 0;
    }
    case WM_CLOSE:
        DestroyWindow(hwnd);
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcA(hwnd, msg, wp, lp);
}

static void chooser_register_class(HINSTANCE hinst) {
    WNDCLASSA wc;
    memset(&wc, 0, sizeof(wc));
    wc.lpfnWndProc   = chooser_proc;
    wc.hInstance     = hinst;
    wc.lpszClassName = WIN_CLASS_NAME;
    wc.hCursor       = LoadCursor(NULL, IDC_ARROW);
    wc.hbrBackground = (HBRUSH)(COLOR_BTNFACE + 1);
    RegisterClassA(&wc);
}

static int chooser_pre_translate(HWND hwnd, MSG *msg) {
    if (msg->message != WM_KEYDOWN) return 0;

    if (msg->wParam == VK_RETURN) {
        HWND btn = GetDlgItem(hwnd, ID_SELECT_BTN);
        if (msg->hwnd != btn)
            SendMessageA(hwnd, WM_COMMAND,
                         MAKEWPARAM(ID_SELECT_BTN, BN_CLICKED), (LPARAM)btn);
        return 1;
    }
    if (msg->wParam == VK_ESCAPE) {
        DestroyWindow(hwnd);
        return 1;
    }
    return 0;
}

static int show_model_chooser(const ModelEntry *entries, int count, int *out_index) {
    HINSTANCE hinst = GetModuleHandleA(NULL);
    chooser_register_class(hinst);

    RECT rc = {0, 0, 460, 280};
    AdjustWindowRectEx(&rc, WS_CAPTION | WS_SYSMENU, FALSE, 0);
    int winW = rc.right - rc.left;
    int winH = rc.bottom - rc.top;
    int sx = (GetSystemMetrics(SM_CXSCREEN) - winW) / 2;
    int sy = (GetSystemMetrics(SM_CYSCREEN) - winH) / 2;

    g_selected_index = -1;
    HWND hwnd = CreateWindowExA(0, WIN_CLASS_NAME, "GooBayBG - choose model",
        WS_CAPTION | WS_SYSMENU | WS_POPUP,
        sx, sy, winW, winH, NULL, NULL, hinst, NULL);
    if (!hwnd) return 0;

    chooser_populate_list(hwnd, entries, count);

    HWND con = GetConsoleWindow();
    if (con) EnableWindow(con, FALSE);

    ShowWindow(hwnd, SW_SHOW);
    SetForegroundWindow(hwnd);
    UpdateWindow(hwnd);

    MSG msg;
    while (GetMessageA(&msg, NULL, 0, 0) > 0) {
        if (chooser_pre_translate(hwnd, &msg)) continue;
        if (!IsDialogMessageA(hwnd, &msg)) {
            TranslateMessage(&msg);
            DispatchMessageA(&msg);
        }
    }

    if (con) { EnableWindow(con, TRUE); SetForegroundWindow(con); }

    *out_index = g_selected_index;
    return g_selected_index >= 0;
}

static int select_model_dialog(char *chosen, size_t n) {
    ModelEntry entries[MODEL_MAX];
    int count = scan_models(entries);

    printf("  [model] found %d .onnx file(s):\n", count);
    for (int i = 0; i < count; i++) {
        char sz[32];
        format_size(entries[i].size, sz, sizeof(sz));
        printf("         [%d] %-32s  %s\n", i + 1, entries[i].name, sz);
    }

    if (count == 0) return 0;
    if (count == 1) {
        snprintf(chosen, n, "%s", entries[0].name);
        printf("  [model] only one, using: %s\n", entries[0].name);
        return 1;
    }

    int idx = -1;
    if (!show_model_chooser(entries, count, &idx)) {
        snprintf(chosen, n, "%s", entries[0].name);
        printf("  [model] cancelled, using default: %s\n", chosen);
        return 1;
    }
    snprintf(chosen, n, "%s", entries[idx].name);
    printf("  [model] selected: %s\n", chosen);
    return 1;
}

/* --- Batch --- */

static void report_no_input(const char *input_dir) {
    char msg[MAX_PATH + 256];
    snprintf(msg, sizeof(msg),
        "No input files found.\n\n"
        "Create folder:\n%s\n"
        "and put images inside.\n\n"
        "Supported formats:\n"
        ".png .jpg .jpeg .bmp .tga .gif .hdr .psd .pnm",
        input_dir);
    msgbox(msg, MB_ICONWARNING);
    fprintf(stderr, "no input files: %s\n", input_dir);
}

static void report_done(int ok, int total, const char *output_dir, ULONGLONG ms) {
    char msg[MAX_PATH + 256];
    snprintf(msg, sizeof(msg),
        "Done: %d / %d processed.\n"
        "Time: %llu ms total, %llu ms/image.\n\n"
        "Output:\n%s",
        ok, total, ms, total ? ms / total : 0, output_dir);
    msgbox(msg, MB_ICONINFORMATION);
    printf("\n[%d/%d] processed in %llu ms (%llu ms/image), output -> %s\n",
           ok, total, ms, total ? ms / total : 0, output_dir);
}

static void build_output_path(const char *output_dir, const char *filename,
                              char *out, size_t n) {
    char stem[MAX_PATH];
    snprintf(stem, sizeof(stem), "%s", filename);
    char *dot = strrchr(stem, '.');
    if (dot) *dot = '\0';
    snprintf(out, n, "%s\\%s.png", output_dir, stem);
}

int run_batch(int tol, int ask_model) {
    char base[MAX_PATH];
    exe_dir(base, sizeof(base));
    if (!base[0]) {
        msgbox("Cannot determine exe directory.", MB_ICONERROR);
        return 1;
    }

    char input_dir[MAX_PATH], output_dir[MAX_PATH];
    snprintf(input_dir,  sizeof(input_dir),  "%s\\input",  base);
    snprintf(output_dir, sizeof(output_dir), "%s\\output", base);
    CreateDirectoryA(output_dir, NULL);

    char **files = NULL;
    int nfiles = collect_input_files(input_dir, &files);
    if (nfiles <= 0) {
        report_no_input(input_dir);
        free_file_list(files, nfiles > 0 ? nfiles : 0);
        return 1;
    }

    if (ask_model) {
        char chosen[MODEL_NAME_MAX];
        if (select_model_dialog(chosen, sizeof(chosen)))
            onnx_seg_set_model(chosen);
    }

    ULONGLONG t0 = GetTickCount64();
    int ok = 0;
    for (int i = 0; i < nfiles; i++) {
        char in_path[MAX_PATH], out_path[MAX_PATH];
        snprintf(in_path, sizeof(in_path), "%s\\%s", input_dir, files[i]);
        build_output_path(output_dir, files[i], out_path, sizeof(out_path));
        if (process_one(in_path, out_path, tol) == 0) ok++;
    }
    ULONGLONG elapsed = GetTickCount64() - t0;
    free_file_list(files, nfiles);

    report_done(ok, nfiles, output_dir, elapsed);
    return ok == nfiles ? 0 : 1;
}