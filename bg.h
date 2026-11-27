#ifndef BG_H
#define BG_H

#include <stdint.h>
#include "image.h"

void border_color(const Image *im, uint8_t out[3]);
void flood_fill_bg(const Image *im, const uint8_t bg[3], int tol, uint8_t *bg_mask);
void channel_alpha(const Image *im, uint8_t *alpha_out);

#endif