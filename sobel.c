#include "sobel.h"
#include <stdlib.h>
#include <math.h>

void sobel_lum(const Image *im, float *G) {
    int W = im->w, H = im->h;

    float *L = malloc(sizeof(float) * W * H);
    for (int i = 0; i < W * H; i++)
        L[i] = 0.299f * im->rgb[i * 3 + 0]
             + 0.587f * im->rgb[i * 3 + 1]
             + 0.114f * im->rgb[i * 3 + 2];

    static const int gx[9] = {-1, 0, 1, -2, 0, 2, -1, 0, 1};
    static const int gy[9] = {-1, -2, -1, 0, 0, 0, 1, 2, 1};

    for (int y = 1; y < H - 1; y++) {
        for (int x = 1; x < W - 1; x++) {
            float sx = 0, sy = 0;
            for (int j = 0; j < 3; j++) {
                for (int i = 0; i < 3; i++) {
                    float v = L[(y + j - 1) * W + (x + i - 1)];
                    sx += gx[j * 3 + i] * v;
                    sy += gy[j * 3 + i] * v;
                }
            }
            G[y * W + x] = sqrtf(sx * sx + sy * sy);
        }
    }
    for (int x = 0; x < W; x++) { G[x] = 0; G[(H - 1) * W + x] = 0; }
    for (int y = 0; y < H; y++) { G[y * W] = 0; G[y * W + W - 1] = 0; }

    free(L);
}