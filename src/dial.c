/* dial.c: static and whistles between stations (see dial.h). Nothing is allocated, and it costs nothing in tune. */
#include "dial.h"
#include <math.h>

#define CHUNK 16 /* frames the slow parts hold for */

static float rnd(Dial *d) /* -1..1 */
{
    unsigned x = d->rng;
    x ^= x << 13, x ^= x >> 17, x ^= x << 5;
    d->rng = x;
    return (float)(int)x * (1.0f / 2147483648.0f);
}

void dial_process(Dial *d, float *buf, int n, float rate, float amount, float off, float beat, int quick)
{
    float want = amount * off;
    if (want <= 0 && d->mix <= 0) return;
    const float step = 1.0f / ((quick ? 0.005f : 0.025f) * rate), dt = CHUNK / rate;
    const float ease = 1.0f - expf(-dt / 0.03f), drift = 1.0f - expf(-dt / 0.25f), fall = expf(-1.0f / (0.0015f * rate));
    const float hp_k = 1.0f - expf(-2.0f * (float)M_PI * 280.0f / rate);
    for (int at = 0; at < n; at += CHUNK) {
        int m = n - at < CHUNK ? n - at : CHUNK;
        d->beat += (beat - d->beat) * ease;
        if (rnd(d) > 1.0f - 6.0f * dt) d->swell_to = 0.5f + 0.5f * fabsf(rnd(d)); /* a new swell about three times a second */
        d->swell += (d->swell_to - d->swell) * drift;
        if (rnd(d) > 1.0f - 20.0f * dt) { /* and ten crackles, small ones mostly */
            float c = rnd(d);
            d->crack += 0.9f * c * c * c;
        }
        /* the static opens as the station comes near; the whistle wavers a little with it */
        float lp_k = 1.0f - expf(-2.0f * (float)M_PI * (4200.0f - 2200.0f * d->beat) / rate);
        float hz = DIAL_WHISTLE * d->beat * (1.0f + 0.02f * (d->swell - 0.75f)), w = 2.0f * (float)M_PI * hz / rate;
        float loud = 0.09f * fminf(1.0f, hz / 150.0f);
        for (int i = at; i < at + m; i++) {
            d->mix = d->mix < want ? fminf(d->mix + step, want) : fmaxf(d->mix - step, want);
            d->lp1 += (rnd(d) - d->lp1) * lp_k;
            d->lp2 += (d->lp1 - d->lp2) * lp_k;
            d->hp += (d->lp2 - d->hp) * hp_k;
            d->crack *= fall;
            d->phase += w;
            if (d->phase > (float)M_PI) d->phase -= 2.0f * (float)M_PI;
            float x = (d->lp2 - d->hp) * 0.75f * d->swell + d->crack + loud * sinf(d->phase);
            buf[i * 2] = buf[i * 2] * (1 - d->mix) + x * d->mix;
            buf[i * 2 + 1] = buf[i * 2 + 1] * (1 - d->mix) + x * d->mix;
        }
    }
}
