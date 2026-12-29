/* SPDX-License-Identifier: GPL-3.0-or-later */
/* Up to three more USB inputs beside the app's own, all as one device (part of brickio, 0.13.0): what uaout2.h does for
 * outputs. For an app with process_mc: their channels come after its own input's, each from the next pair on.
 *
 *   - Each is read by a thread of its own into an ARing (aring.h), which follows the drift between its clock and the
 *     app's output's: no skips, no clicks. An interface at another rate is converted by ALSA (plughw)
 *   - One pulled out is silence and keeps its channels, so the ones after it stay where they are
 *   - In 16 bits if the USB bus has no room for more; the buffer (8 ms) doubles if it keeps overrunning
 *
 * Header only (static); usbaudio.c's, with uaout2.h's list of interfaces and its hold on libasound. */
#pragma once

#include "uaout2.h"

#define I2_CHUNK 256 /* frames it reads at a time, at most */

typedef struct {
    ARing ring;
    atomic_int on;     /* playing into the ring */
    atomic_int width;  /* the app's inputs that are its own, there or not (even; 0: this one isn't chosen) */
    atomic_int run, block; /* block: frames that come in at a time */
    atomic_int ms, s16, err;
    atomic_uint over;  /* times it overran */
    int card, dev, rate, ch, prio, core, thr_on; /* card: -1 not started */
    pthread_t thr;
} I2In;
static I2In i2[O2_N] = {{.card = -1, .ms = 8}, {.card = -1, .ms = 8}, {.card = -1, .ms = 8}};

static struct {
    int (*start)(o2_pcm *);
    long (*readi)(o2_pcm *, void *, unsigned long);
} I2A;
static O2_FN int i2_alsa(void)
{
    if (!o2_alsa()) return 0;
    *(void **)&I2A.start = dlsym(O2A.lib, "snd_pcm_start");
    *(void **)&I2A.readi = dlsym(O2A.lib, "snd_pcm_readi");
    return I2A.start && I2A.readi;
}

static O2_FN void *i2_loop(void *arg)
{
    I2In *o = arg;
    struct sched_param sp = {.sched_priority = o->prio};
    pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp); /* (best effort) */
    if (o->core >= 0) {
        cpu_set_t set;
        CPU_ZERO(&set);
        CPU_SET(o->core, &set);
        pthread_setaffinity_np(pthread_self(), sizeof set, &set);
    }
    const int ch = o->ch;
    float buf[I2_CHUNK * AR_MAXCH];
    int16_t b16[I2_CHUNK * AR_MAXCH];
    o2_pcm *pcm = NULL;
    unsigned over = 0;
    uint64_t over_at = 0;
    int stalled = 0;
    while (atomic_load(&o->run)) {
        const int s16 = atomic_load(&o->s16), ms = atomic_load(&o->ms);
        if (!pcm) {
            char dev[32];
            snprintf(dev, sizeof dev, "plughw:%d,%d", o->card, o->dev);
            /* 1 capture, 1 SND_PCM_NONBLOCK; 14 FLOAT_LE, 2 S16_LE; 3 RW_INTERLEAVED. set_params has it start only when
             * a whole buffer is read, so it's started here */
            int e = O2A.open(&pcm, dev, 1, 1);
            if (e >= 0 && ((e = O2A.set_params(pcm, s16 ? 2 : 14, 3, (unsigned)ch, (unsigned)o->rate, 1, 1000u * (unsigned)ms)) < 0 ||
                           (e = I2A.start(pcm)) < 0))
                O2A.close(pcm);
            if (e < 0) {
                pcm = NULL;
                if (e == -ENOSPC && !s16) { atomic_store(&o->s16, 1); continue; } /* (no room on the bus: 16 bits need less) */
                atomic_store(&o->err, e);
                for (int i = 0; i < 50 && atomic_load(&o->run); i++) usleep(10000);
                continue;
            }
            atomic_store(&o->err, 0), stalled = 0;
            atomic_store(&o->block, o->rate / 1000 * ms / 4); /* (set_params: four periods) */
            ar_restart(&o->ring);
            atomic_store_explicit(&o->on, 1, memory_order_release);
        }
        long r = I2A.readi(pcm, s16 ? (void *)b16 : (void *)buf, I2_CHUNK);
        if (r > 0) {
            for (long i = 0; s16 && i < r * ch; i++) buf[i] = (float)b16[i] / 32768.f;
            for (long i = 0; i < r * ch; i++) if (buf[i] != buf[i]) buf[i] = 0.f;
            ar_push(&o->ring, buf, (int)r, ch, AR_ALL, o2_now());
            stalled = 0;
            continue;
        }
        if (r == -EAGAIN || r == 0) { /* nothing yet (one that gives nothing for 2 s is opened again) */
            const int w = O2A.wait(pcm, 20);
            if (w > 0) { if (++stalled > 1000) usleep(1000); continue; }
            if (w == 0 && ++stalled < 100) continue;
            r = w ? w : -EIO;
        }
        if (r == -EPIPE || r == -ESTRPIPE) {
            atomic_fetch_add(&o->over, 1);
            const uint64_t t = o2_now();
            if (!over || t - over_at > 20000000000ull) over = 0, over_at = t;
            if (++over >= 3 && ms < 64) { over = 0, atomic_store(&o->ms, 2 * ms), O2A.close(pcm), pcm = NULL; continue; } /* three in 20 s: twice the buffer */
            if (O2A.recover(pcm, (int)r, 1) >= 0 && I2A.start(pcm) >= 0) { usleep(1000); continue; }
        }
        /* gone (unplugged), or no room on the bus, said only now it starts */
        atomic_store_explicit(&o->on, 0, memory_order_release);
        atomic_store(&o->err, (int)r);
        if (r == -ENOSPC) atomic_store(&o->s16, 1);
        O2A.close(pcm), pcm = NULL;
        for (int i = 0; i < 30 && atomic_load(&o->run); i++) usleep(10000);
    }
    if (pcm) O2A.close(pcm);
    return NULL;
}

static O2_FN void i2_stop(I2In *o)
{
    atomic_store(&o->run, 0);
    if (o->thr_on) pthread_join(o->thr, NULL), o->thr_on = 0;
    atomic_store(&o->on, 0), atomic_store(&o->err, 0);
    o->card = -1;
}

/* card's input opened by the thread, ch channels at rate; 0 when there's no libasound or no thread */
static O2_FN int i2_start(I2In *o, int card, int dev, int ch, int rate, int prio, int core)
{
    i2_stop(o);
    if (!i2_alsa()) return 0;
    usleep(20000); /* (an audio callback that saw it on is done with the ring) */
    ar_init(&o->ring);
    o->ring.rate = rate;
    atomic_store(&o->ring.ch, ch);
    atomic_store(&o->s16, 0);
    o->card = card, o->dev = dev, o->ch = ch, o->rate = rate, o->prio = prio, o->core = core;
    atomic_store(&o->run, 1);
    if (pthread_create(&o->thr, NULL, i2_loop, o) != 0) { o->card = -1; return 0; }
    return o->thr_on = 1;
}
