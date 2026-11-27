#ifndef CC_H
#define CC_H

#include <stdint.h>

int label_components(const uint8_t *mask, int W, int H, int *labels, int *sizes);

#endif