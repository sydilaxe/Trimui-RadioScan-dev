/* dial.h: what a radio's dial sounds like between stations (MOD's Dial Static): static that crackles and swells, and
 * the whistle of a carrier not quite tuned in, falling to nothing as the station comes. Over one voice's radio, before
 * its engine, so the loops, grains, rhythms and effects play it like any broadcast. */
#ifndef DIAL_H
#define DIAL_H

typedef struct {
    unsigned rng;           /* any number but 0 to begin with */
    float mix;              /* how much of the radio is static now, 0..1 */
    float beat;             /* the whistle's place, eased: 0 on the station .. 1 halfway to the next */
    float lp1, lp2, hp;     /* the static's band */
    float swell, swell_to;  /* it comes and goes slowly */
    float crack, phase;
} Dial;

#define DIAL_WHISTLE 2600.0f /* Hz, at beat 1 */

/* audio thread: n stereo frames of a voice's radio. amount: Dial Static, 0..1; off: how far off the station, 0 (in
 * tune) .. 1; quick: be out of the way at once (RAW). With nothing to add buf is left as it is, sample for sample */
void dial_process(Dial *d, float *buf, int n, float rate, float amount, float off, float beat, int quick);

#endif
