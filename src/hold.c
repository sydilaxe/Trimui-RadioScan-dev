/* hold.c: see hold.h. */
#include "hold.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define N 4096
#define HOP (N / 4)

struct Hold {
    float cs[N], sn[N];      /* one turn, for the transform and the random phases */
    float win[N];            /* Hann */
    float mag[N / 2 + 1];    /* the moment: the left side's level in each bin ... */
    float rr[N / 2 + 1], ri[N / 2 + 1]; /* ... and the right side's, turned by the left's phase */
    float re[N], im[N];      /* the transform's work space */
    float out[N * 2];        /* what the frames so far add up to, from pos */
    int pos;                 /* 0 .. HOP: frames of out already played */
    unsigned rng;
};

Hold *hold_create(void)
{
    Hold *h = calloc(1, sizeof *h);
    if (!h) return NULL;
    for (int i = 0; i < N; i++) {
        double a = 2 * M_PI * i / N;
        h->cs[i] = (float)cos(a), h->sn[i] = (float)sin(a);
        h->win[i] = (float)(0.5 - 0.5 * cos(a));
    }
    h->pos = HOP;
    h->rng = 0x401du;
    return h;
}

void hold_free(Hold *h) { free(h); }

/* the transform in place, radix 2 (its own inverse but for the sign of the turn, which random phases make no odds of) */
static void fft(Hold *h)
{
    float *re = h->re, *im = h->im;
    for (int i = 1, j = 0; i < N; i++) {
        int bit = N >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) {
            float t = re[i]; re[i] = re[j], re[j] = t;
            t = im[i]; im[i] = im[j], im[j] = t;
        }
    }
    for (int len = 2; len <= N; len <<= 1) {
        int half = len / 2, step = N / len;
        for (int a = 0; a < N; a += len)
            for (int k = 0; k < half; k++) {
                float c = h->cs[k * step], s = h->sn[k * step];
                int p = a + k, q = p + half;
                float xr = re[q] * c - im[q] * s, xi = re[q] * s + im[q] * c;
                re[q] = re[p] - xr, im[q] = im[p] - xi;
                re[p] += xr, im[p] += xi;
            }
    }
}

void hold_take(Hold *h, const float *ring, unsigned end, unsigned mask)
{
    for (int i = 0; i < N; i++) {
        unsigned k = (end - N + (unsigned)i) & mask;
        h->re[i] = ring[k * 2] * h->win[i];
        h->im[i] = ring[k * 2 + 1] * h->win[i];
    }
    fft(h);
    h->mag[0] = h->rr[0] = h->ri[0] = 0; /* no DC */
    for (int k = 1; k <= N / 2; k++) { /* the two real channels, back out of the one transform */
        int m = (N - k) & (N - 1);
        float lr = 0.5f * (h->re[k] + h->re[m]), li = 0.5f * (h->im[k] - h->im[m]);
        float rr = 0.5f * (h->im[k] + h->im[m]), ri = 0.5f * (h->re[m] - h->re[k]);
        float g = sqrtf(lr * lr + li * li), c = g > 1e-9f ? lr / g : 1, s = g > 1e-9f ? li / g : 0;
        h->mag[k] = g;
        h->rr[k] = rr * c + ri * s;
        h->ri[k] = ri * c - rr * s;
    }
    memset(h->out, 0, sizeof h->out);
    h->pos = HOP;
}

/* a hop on: the played part goes, and one more frame of the moment is added, its phases new */
static void frame(Hold *h, float ratio)
{
    memmove(h->out, h->out + HOP * 2, (N - HOP) * 2 * sizeof(float));
    memset(h->out + (N - HOP) * 2, 0, HOP * 2 * sizeof(float));
    /* 1 / N for the transform, 4/3 for the two windows and the overlap; a stretched spectrum has more bins in it */
    const float g = 4.0f / 3.0f / N / sqrtf(ratio), back = 1.0f / ratio;
    h->re[0] = h->im[0] = h->re[N / 2] = h->im[N / 2] = 0;
    for (int k = 1; k < N / 2; k++) {
        float x = k * back;
        int i = (int)x, m = N - k;
        if (i >= N / 2) { h->re[k] = h->im[k] = h->re[m] = h->im[m] = 0; continue; }
        float f = x - i;
        float ml = h->mag[i] + f * (h->mag[i + 1] - h->mag[i]);
        float rr = h->rr[i] + f * (h->rr[i + 1] - h->rr[i]), ri = h->ri[i] + f * (h->ri[i + 1] - h->ri[i]);
        h->rng = h->rng * 1664525u + 1013904223u;
        unsigned t = h->rng >> 20; /* 0 .. N - 1 */
        float c = h->cs[t] * g, s = h->sn[t] * g;
        float lr = ml * c, li = ml * s, r_r = rr * c - ri * s, r_i = rr * s + ri * c;
        /* left + i * right, and the mirror bin that makes both real */
        h->re[k] = lr - r_i, h->im[k] = li + r_r;
        h->re[m] = lr + r_i, h->im[m] = r_r - li;
    }
    fft(h);
    for (int i = 0; i < N; i++) {
        h->out[i * 2] += h->re[i] * h->win[i];
        h->out[i * 2 + 1] += h->im[i] * h->win[i];
    }
    h->pos = 0;
}

void hold_next(Hold *h, float ratio, float *l, float *r)
{
    if (h->pos >= HOP) frame(h, ratio < 0.0625f ? 0.0625f : ratio > 16 ? 16 : ratio);
    *l = h->out[h->pos * 2];
    *r = h->out[h->pos * 2 + 1];
    h->pos++;
}
