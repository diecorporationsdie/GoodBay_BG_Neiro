#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "process.h"
#include "batch.h"

int main(int argc, char **argv) {
    const char *model_arg = NULL;
    const char *positional[3] = {0};
    int np = 0;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "--model") == 0 && i + 1 < argc) {
            model_arg = argv[++i];
        } else if (np < 3) {
            positional[np++] = argv[i];
        }
    }

    if (model_arg)
        onnx_seg_set_model(model_arg);

    if (np == 0) {
        /* Ярлык / двойной клик — пакетный режим с меню выбора модели */
        return run_batch(40, model_arg == NULL);
    }

    if (np == 1) {
        fprintf(stderr, "usage: seg.exe [<in> <out> [tol]] [--model NAME]\n");
        fprintf(stderr, "       seg.exe            (batch from input/ to output/)\n");
        return 1;
    }

    /* Одиночный файл */
    int tol = 40;
    if (np >= 3) {
        char *end;
        long t = strtol(positional[2], &end, 10);
        if (*end == 0 && t > 0 && t < 1000) tol = (int)t;
    }
    return process_one(positional[0], positional[1], tol) == 0 ? 0 : 1;
}
