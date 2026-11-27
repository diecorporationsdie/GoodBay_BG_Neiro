#ifndef ONNX_SEG_H
#define ONNX_SEG_H

#include <stdint.h>

typedef struct OnnxSeg OnnxSeg;

/* Загружает модель. Возвращает NULL при любой ошибке
   (DLL не найдена, модель не найдена, версия несовместима). */
OnnxSeg *onnx_seg_create(const char *model_path);

void onnx_seg_destroy(OnnxSeg *s);

/* Возвращает 1 при успехе, 0 при ошибке. */
int onnx_seg_run(OnnxSeg *s, const uint8_t *rgb, int w, int h, uint8_t *alpha_out);

#endif