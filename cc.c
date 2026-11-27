#include "cc.h"
#include <stdlib.h>
#include <string.h>

int label_components(const uint8_t *mask, int W, int H, int *labels, int *sizes) {
    int N = W * H;
    memset(labels, 0, sizeof(int) * N);

    int *q = malloc(sizeof(int) * N);
    int next = 0;

    static const int dx[4] = {1, -1, 0, 0};
    static const int dy[4] = {0, 0, 1, -1};

    for (int i = 0; i < N; i++) {
        if (!mask[i] || labels[i]) continue;
        next++;
        int head = 0, tail = 0;
        q[tail++] = i;
        labels[i] = next;

        while (head < tail) {
            int idx = q[head++];
            int x = idx % W, y = idx / W;
            for (int k = 0; k < 4; k++) {
                int nx = x + dx[k], ny = y + dy[k];
                if (nx < 0 || ny < 0 || nx >= W || ny >= H) continue;
                int ni = ny * W + nx;
                if (mask[ni] && !labels[ni]) {
                    labels[ni] = next;
                    q[tail++] = ni;
                }
            }
        }
        sizes[next] = tail;
    }

    free(q);
    return next;
}