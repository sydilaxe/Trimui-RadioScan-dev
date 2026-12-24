/* pads.h: cutting a stretch of sound into pads at its words and hits, and a pad as a .wav file. Main thread only. */
#ifndef PADS_H
#define PADS_H

#include "dsp.h"

/* Cut n frames of stereo sound at rate into at most `want` pads: a new one begins where the sound does (a word, a
 * drum hit, a note), the most striking places first, in the order they were heard; a stretch with fewer of those is
 * divided evenly. Each is levelled, trimmed of the silence after it and faded at its ends. Returns how many were made
 * (their .x is malloc'd), 0 if there was nothing to hear. */
int pads_cut(const float *x, int n, int rate, Pad *out, int want);

/* a copy of n frames as one pad, faded at its ends */
int pad_copy(const float *x, int n, int rate, Pad *out);

/* 16-bit stereo; pad_load also reads mono, and other rates (played at their own pitch). 1: done */
int pad_save(const char *path, const short *pcm, int n, int rate);
int pad_load(const char *path, int rate, Pad *out);

#endif
