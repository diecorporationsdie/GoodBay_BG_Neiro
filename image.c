#include "image.h"
#include "stb_image.h"
#include "stb_image_write.h"

int image_load(const char *path, Image *out) {
    int n;
    out->rgb = stbi_load(path, &out->w, &out->h, &n, 3);
    return out->rgb != 0;
}

void image_free(Image *im) {
    if (im->rgb) { stbi_image_free(im->rgb); im->rgb = 0; }
}

int image_save_rgba_png(const char *path, int w, int h, const uint8_t *rgba) {
    return stbi_write_png(path, w, h, 4, rgba, w * 4) != 0;
}