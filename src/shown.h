/* SPDX-License-Identifier: GPL-3.0-or-later */
/* The picture last sent to the screen: one that hasn't changed isn't sent again, and one that has goes up only in the
 * rows that did. The upload and the scale-up are most of a frame's work, so a page standing still costs next to nothing.
 * The same file in HI5, Columbia Street and RadioScan. */
#pragma once
#include <stdint.h>
#include <string.h>

/* fb against shown (both w x h, no padding): the rows from the first to the last that differ, all of them if whole; they
 * are copied into shown. 0: nothing to send */
static inline int shown_rows(uint32_t *shown, const uint32_t *fb, int w, int h, int whole, int *y0, int *y1)
{
    size_t row = (size_t)w * 4;
    int a = 0, b = h - 1;
    if (!whole) {
        while (a < h && !memcmp(shown + a * w, fb + a * w, row)) a++;
        if (a == h) return 0;
        while (!memcmp(shown + b * w, fb + b * w, row)) b--;
    }
    memcpy(shown + a * w, fb + a * w, row * (size_t)(b - a + 1));
    *y0 = a, *y1 = b;
    return 1;
}
