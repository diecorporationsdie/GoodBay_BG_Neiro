#include "bg.h"
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <stdio.h>

static int cmp_u8(const void *a, const void *b) {
    return (int)(*(const uint8_t *)a) - (int)(*(const uint8_t *)b);
}

void border_color(const Image *im, uint8_t out[3]) {
    int W = im->w, H = im->h;
    int P = 2 * (W + H);
    uint8_t *r = malloc(P), *g = malloc(P), *b = malloc(P);
    int k = 0;

    for (int x = 0; x < W; x++) {
        const uint8_t *p1 = im->rgb + (0 * W + x) * 3;
        const uint8_t *p2 = im->rgb + ((H - 1) * W + x) * 3;
        r[k] = p1[0]; g[k] = p1[1]; b[k] = p1[2]; k++;
        r[k] = p2[0]; g[k] = p2[1]; b[k] = p2[2]; k++;
    }
    for (int y = 1; y < H - 1; y++) {
        const uint8_t *p1 = im->rgb + (y * W + 0) * 3;
        const uint8_t *p2 = im->rgb + (y * W + W - 1) * 3;
        r[k] = p1[0]; g[k] = p1[1]; b[k] = p1[2]; k++;
        r[k] = p2[0]; g[k] = p2[1]; b[k] = p2[2]; k++;
    }

    qsort(r, P, 1, cmp_u8);
    qsort(g, P, 1, cmp_u8);
    qsort(b, P, 1, cmp_u8);
    out[0] = r[P / 2];
    out[1] = g[P / 2];
    out[2] = b[P / 2];

    free(r); free(g); free(b);
}

void flood_fill_bg(const Image *im, const uint8_t bg[3], int tol, uint8_t *bg_mask) {
    int W = im->w, H = im->h, N = W * H;
    memset(bg_mask, 0, N);

    int *q = malloc(sizeof(int) * N);
    int head = 0, tail = 0;

    #define TRY(x, y) do { \
        int _i = (y) * W + (x); \
        if (!bg_mask[_i]) { \
            const uint8_t *_p = im->rgb + _i * 3; \
            int _d = abs(_p[0] - bg[0]) + abs(_p[1] - bg[1]) + abs(_p[2] - bg[2]); \
            if (_d <= tol) { bg_mask[_i] = 1; q[tail++] = _i; } \
        } \
    } while (0)

    for (int x = 0; x < W; x++) { TRY(x, 0); TRY(x, H - 1); }
    for (int y = 0; y < H; y++) { TRY(0, y); TRY(W - 1, y); }

    static const int dx[4] = {1, -1, 0, 0};
    static const int dy[4] = {0, 0, 1, -1};

    while (head < tail) {
        int i = q[head++];
        int x = i % W, y = i / W;
        for (int k = 0; k < 4; k++) {
            int nx = x + dx[k], ny = y + dy[k];
            if (nx < 0 || ny < 0 || nx >= W || ny >= H) continue;
            TRY(nx, ny);
        }
    }
    #undef TRY
    free(q);
}

void channel_alpha(const Image *im, uint8_t *alpha_out) {
    int W = im->w, H = im->h, N = W * H;

    /* 1. Выбор канала по std */
    double sum[3] = {0}, sum2[3] = {0};
    for (int i = 0; i < N; i++)
        for (int c = 0; c < 3; c++) {
            double x = im->rgb[i*3+c];
            sum[c] += x; sum2[c] += x*x;
        }
    int ch = 0; double stdv[3];
    for (int c = 0; c < 3; c++) {
        double m = sum[c]/N, var = sum2[c]/N - m*m;
        stdv[c] = sqrt(var < 0 ? 0 : var);
    }
    if (stdv[1] > stdv[ch]) ch = 1;
    if (stdv[2] > stdv[ch]) ch = 2;

    uint8_t *v = malloc(N);
    for (int i = 0; i < N; i++) v[i] = im->rgb[i*3+ch];

    /* 2. Auto-levels по 5/95 перцентилям */
    int hist[256] = {0};
    for (int i = 0; i < N; i++) hist[v[i]]++;
    int lo_t = N*5/100, hi_t = N*95/100;
    int lo = 0, hi = 255, acc = 0;
    for (int i = 0; i < 256; i++) { acc += hist[i]; if (acc >= lo_t) { lo = i; break; } }
    acc = 0;
    for (int i = 0; i < 256; i++) { acc += hist[i]; if (acc >= hi_t) { hi = i; break; } }
    if (hi <= lo) hi = lo + 1;
    int span = hi - lo;
    for (int i = 0; i < N; i++) {
        int x = v[i];
        if (x < lo) x = lo;
        if (x > hi) x = hi;
        v[i] = (uint8_t)(((x - lo) * 255 + span/2) / span);
    }

    /* 3. Инверсия, если фон ярче */
    double bs = 0; int bc = 0;
    for (int x = 0; x < W; x++) { bs += v[x]; bc++; bs += v[(H-1)*W+x]; bc++; }
    for (int y = 1; y < H-1; y++) { bs += v[y*W]; bc++; bs += v[y*W+W-1]; bc++; }
    double bmean = bs / bc;
    int inv = (bmean > 128.0);
    if (inv) for (int i = 0; i < N; i++) v[i] = 255 - v[i];

    /* v[i] теперь: 0 = фон, 255 = объект */

    /* 4. Flood от краёв через v < 128 */
    uint8_t *reached = calloc(N, 1);
    int *q = malloc(sizeof(int) * N);
    int head = 0, tail = 0;
    #define SEED(x, y) do { \
        int _i = (y)*W + (x); \
        if (!reached[_i] && v[_i] < 128) { reached[_i] = 1; q[tail++] = _i; } \
    } while (0)
    for (int x = 0; x < W; x++) { SEED(x, 0); SEED(x, H-1); }
    for (int y = 0; y < H; y++) { SEED(0, y); SEED(W-1, y); }
    static const int dx[4] = {1,-1,0,0};
    static const int dy[4] = {0,0,1,-1};
    while (head < tail) {
        int i = q[head++];
        int x = i%W, y = i/W;
        for (int k = 0; k < 4; k++) {
            int nx = x+dx[k], ny = y+dy[k];
            if (nx<0||ny<0||nx>=W||ny>=H) continue;
            int ni = ny*W+nx;
            if (reached[ni] || v[ni] >= 128) continue;
            reached[ni] = 1; q[tail++] = ni;
        }
    }
    #undef SEED

    /* 5. Дырки: encloséd-области низкого v, средний цвет ~ border_color */
    uint8_t bg[3]; border_color(im, bg);
    uint8_t *is_hole = calloc(N, 1);
    uint8_t *seen = malloc(N);
    memcpy(seen, reached, N);

    int MIN_HOLE = 40;   /* меньше — считаем шумом текстуры */
    int HOLE_TOL = 90;   /* L1-дистанция цвета до border, при которой это точно фон */

    for (int i = 0; i < N; i++) {
        if (seen[i] || v[i] >= 128) continue;
        int h2 = 0, t2 = 0;
        q[t2++] = i; seen[i] = 1;
        double sr = 0, sg = 0, sb = 0;
        while (h2 < t2) {
            int j = q[h2++];
            sr += im->rgb[j*3]; sg += im->rgb[j*3+1]; sb += im->rgb[j*3+2];
            int x = j%W, y = j/W;
            for (int k = 0; k < 4; k++) {
                int nx = x+dx[k], ny = y+dy[k];
                if (nx<0||ny<0||nx>=W||ny>=H) continue;
                int ni = ny*W+nx;
                if (seen[ni] || v[ni] >= 128) continue;
                seen[ni] = 1; q[t2++] = ni;
            }
        }
        if (t2 < MIN_HOLE) continue;
        double ar = sr/t2, ag = sg/t2, ab = sb/t2;
        double d = fabs(ar-bg[0]) + fabs(ag-bg[1]) + fabs(ab-bg[2]);
        if (d < HOLE_TOL) {
            for (int k = 0; k < t2; k++) is_hole[q[k]] = 1;
        }
    }

    /* 6. Финальная alpha */
    int a0 = 0, a255 = 0, amid = 0;
    for (int i = 0; i < N; i++) {
        uint8_t a;
        if (v[i] >= 128)         a = v[i];        /* ядро объекта */
        else if (reached[i])     a = v[i];        /* внешний фон + кромка */
        else if (is_hole[i])     a = v[i];        /* ДЫРКА → прозрачно */
        else                     a = 255;         /* текстура объекта → защита */
        alpha_out[i] = a;
        if (a == 0) a0++;
        else if (a == 255) a255++;
        else amid++;
    }

    /* 7. Диагностика */
    printf("  channel=%c std=%.1f levels=[%d..%d] border=%.0f invert=%d\n",
           "RGB"[ch], stdv[ch], lo, hi, bmean, inv);
    printf("  alpha: 0=%.1f%% 255=%.1f%% mid=%.1f%%\n",
           100.0*a0/N, 100.0*a255/N, 100.0*amid/N);

    if (100.0*a0/N < 3.0)
        printf("  WARNING: almost nothing removed - bg may not be uniform or object too dark\n");
    if (100.0*a255/N > 97.0)
        printf("  WARNING: almost everything opaque - bg color similar to object\n");
    if (amid > 0.4 * N)
        printf("  WARNING: heavy gradient in alpha - textured object or photo, expect artifacts\n");

    free(seen); free(is_hole); free(reached); free(q); free(v);
}
