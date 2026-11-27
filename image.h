#ifndef IMAGE_H
#define IMAGE_H

#include <stdint.h>

typedef struct { int w, h; uint8_t *rgb; } Image;

int  image_load(const char *path, Image *out);
void image_free(Image *im);
int  image_save_rgba_png(const char *path, int w, int h, const uint8_t *rgba);

#endif