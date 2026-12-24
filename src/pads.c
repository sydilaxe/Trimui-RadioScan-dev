/* pads.c: see pads.h. */
#include "pads.h"
#include "interp.h"
#include "safefile.h"

#include <math.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#define FPS 200              /* the sound is looked at 200 times a second */
#define GAP (FPS / 10)       /* pads begin at least 100 ms apart */
#define LONGEST_S 1.5f
#define SHORTEST_S 0.06f

static int by_place(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }

int pad_copy(const float *x, int n, int rate, Pad *out)
{
    if (n > PAD_MAX) n = PAD_MAX;
    if (n < 64) return 0;
    float *d = malloc((size_t)n * 2 * sizeof *d);
    if (!d) return 0;
    int in = rate / 1000, end = rate / 200; /* 1 ms in, so a hit keeps its edge, and 5 ms out */
    if (end > n / 2) end = n / 2;
    if (in > n / 2) in = n / 2;
    for (int i = 0; i < n; i++) {
        float g = i < in ? (float)i / in : n - 1 - i < end ? (float)(n - 1 - i) / end : 1;
        d[i * 2] = x[i * 2] * g, d[i * 2 + 1] = x[i * 2 + 1] * g;
    }
    out->x = d, out->len = n;
    return 1;
}

int pads_cut(const float *x, int n, int rate, Pad *out, int want)
{
    const int hop = rate / FPS, nf = n / hop;
    if (want < 1 || nf < 2 * GAP) return 0;
    if (want > PADS) want = PADS;
    float *lv = malloc((size_t)nf * 2 * sizeof *lv);
    if (!lv) return 0;
    float *rise = lv + nf, prev = 0, top = -9;
    double sum = 0;
    for (int f = 0; f < nf; f++) { /* each frame's level (log), its highs counted more: consonants and hits */
        double e = 0;
        for (int i = f * hop; i < (f + 1) * hop; i++) {
            float m = 0.5f * (x[i * 2] + x[i * 2 + 1]), d = m - prev;
            prev = m;
            e += m * m + 4 * d * d;
            sum += m * m;
        }
        lv[f] = log10f((float)(e / hop) + 1e-9f);
        if (lv[f] > top) top = lv[f];
    }
    if (sqrt(sum / n) < 0.001) { free(lv); return 0; } /* nothing playing */
    for (int f = 0; f < nf; f++) { /* how far each frame rises over the 40 ms before it */
        float was = 0;
        int k = 0;
        for (int j = f - 8; j < f; j++) was += j >= 0 ? lv[j] : -9, k++;
        rise[f] = lv[f] < top - 3.5f ? 0 : lv[f] - was / k;
        if (f == 0) rise[f] = 0;
    }
    int at[PADS + 1], c = 0;
    while (c < want) { /* the biggest rises, apart from each other and from the end */
        int best = -1;
        for (int f = 1; f < nf - GAP; f++) {
            int near = rise[f] < 0.35f;
            for (int k = 0; k < c && !near; k++) near = abs(f - at[k]) < GAP;
            if (!near && (best < 0 || rise[f] > rise[best])) best = f;
        }
        if (best < 0) break;
        at[c++] = best;
    }
    if (!c) at[c++] = 0;
    qsort(at, (size_t)c, sizeof at[0], by_place);
    int start[PADS + 1], len[PADS + 1], longest = (int)(LONGEST_S * rate), shortest = (int)(SHORTEST_S * rate);
    for (int k = 0; k < c; k++) start[k] = at[k] > 0 ? (at[k] - 1) * hop : 0; /* 5 ms early: all of the attack */
    for (int k = 0; k < c; k++) {
        len[k] = (k + 1 < c ? start[k + 1] : n) - start[k];
        if (len[k] > longest && c >= want) len[k] = longest;
        int f = (start[k] + len[k]) / hop - 1; /* the silence after it goes */
        while (f > start[k] / hop && lv[f] < top - 3.5f) f--;
        int e = (f + 1) * hop - start[k];
        if (e < len[k]) len[k] = e > shortest ? e : shortest;
        if (start[k] + len[k] > n) len[k] = n - start[k];
    }
    free(lv);
    while (c < want) { /* too few: the longest in two */
        int k = 0;
        for (int i = 1; i < c; i++)
            if (len[i] > len[k]) k = i;
        if (len[k] < 3 * shortest) break;
        memmove(start + k + 1, start + k, (size_t)(c - k) * sizeof start[0]);
        memmove(len + k + 1, len + k, (size_t)(c - k) * sizeof len[0]);
        c++;
        len[k] /= 2;
        start[k + 1] = start[k] + len[k], len[k + 1] -= len[k];
    }
    int made = 0;
    for (int k = 0; k < c; k++) {
        if (len[k] > longest) len[k] = longest;
        if (!pad_copy(x + start[k] * 2, len[k], rate, &out[made])) continue;
        Pad *p = &out[made++];
        float pk = 0;
        for (int i = 0; i < p->len * 2; i++) pk = fmaxf(pk, fabsf(p->x[i]));
        float g = pk > 1e-4f ? 0.7f / pk : 1; /* about as loud as each other */
        g = g > 4 ? 4 : g < 0.5f ? 0.5f : g;
        for (int i = 0; i < p->len * 2; i++) p->x[i] *= g;
    }
    return made;
}

/* ------------------------------------------------------------------ files */

static void put32(unsigned char *p, uint32_t v) { p[0] = v & 255, p[1] = v >> 8 & 255, p[2] = v >> 16 & 255, p[3] = v >> 24; }
static uint32_t get32(const unsigned char *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

int pad_save(const char *path, const short *pcm, int n, int rate)
{
    SafeFile sf;
    FILE *f = safe_open(&sf, path);
    if (!f) return 0;
    unsigned char h[44] = "RIFF....WAVEfmt \20\0\0\0\1\0\2\0........\4\0\20\0data";
    put32(h + 4, (uint32_t)n * 4 + 36);
    put32(h + 24, (uint32_t)rate);
    put32(h + 28, (uint32_t)rate * 4);
    put32(h + 40, (uint32_t)n * 4);
    fwrite(h, sizeof h, 1, f);
    fwrite(pcm, 4, (size_t)n, f);
    return safe_close(&sf, 1);
}

int pad_load(const char *path, int rate, Pad *out)
{
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    unsigned char h[24];
    int ch = 0, bits = 0, n = 0, done = 0;
    uint32_t from = 0;
    short *pcm = NULL;
    if (fread(h, 12, 1, f) == 1 && !memcmp(h, "RIFF", 4) && !memcmp(h + 8, "WAVE", 4))
        while (!pcm && fread(h, 8, 1, f) == 1) {
            uint32_t size = get32(h + 4);
            if (!memcmp(h, "fmt ", 4)) {
                if (size < 16 || fread(h, 16, 1, f) != 1) break;
                ch = (h[0] | h[1] << 8) == 1 ? h[2] | h[3] << 8 : 0, from = get32(h + 4), bits = h[14] | h[15] << 8;
                size -= 16;
            } else if (!memcmp(h, "data", 4)) {
                if ((ch != 1 && ch != 2) || bits != 16 || from < 8000 || from > 192000) break;
                uint32_t most = (uint32_t)((double)PAD_MAX * from / rate), have = size / (2 * (uint32_t)ch);
                if (have > most) have = most;
                if (have >= 64 && (pcm = malloc((size_t)have * 2 * (size_t)ch)))
                    n = (int)fread(pcm, 2 * (size_t)ch, have, f);
                break;
            }
            if (fseek(f, (long)(size + (size & 1)), SEEK_CUR)) break;
        }
    fclose(f);
    if (n >= 64) {
        double step = (double)from / rate;
        int len = (int)((n - 1) / step) + 1;
        if (len > PAD_MAX) len = PAD_MAX;
        float *d = malloc((size_t)len * 2 * sizeof *d);
        if (d) {
            for (int i = 0; i < len; i++) {
                double at = i * step;
                int a = (int)at;
                float fr = (float)(at - a);
                for (int c = 0; c < 2; c++) {
                    float v[4];
                    for (int k = 0; k < 4; k++) {
                        int j = a - 1 + k;
                        v[k] = j < 0 || j >= n ? 0 : pcm[j * ch + (ch == 2 ? c : 0)] / 32768.0f;
                    }
                    d[i * 2 + c] = hermite(v[0], v[1], v[2], v[3], fr);
                }
            }
            out->x = d, out->len = len, done = 1;
        }
    }
    free(pcm);
    return done;
}
