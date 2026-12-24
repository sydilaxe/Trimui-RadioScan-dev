/* hold.h: one moment of a sound, held for as long as you like (Freeze As MOMENT): a vowel, a chord, a breath.
 *
 * The moment's spectrum is taken once (85 ms at 48 kHz) and played on with new phases every quarter of that, so it
 * neither loops nor stutters. One transform makes both channels, and what the two sides had between them is kept, so
 * the moment stays where it was in the stereo picture. The spectrum can be played higher or lower. No allocation or
 * waiting after hold_create: the rest is for the audio thread. */
#ifndef HOLD_H
#define HOLD_H

typedef struct Hold Hold;

Hold *hold_create(void);
void hold_free(Hold *h);
/* take the moment that ends just before frame `end` of a stereo ring of mask + 1 frames */
void hold_take(Hold *h, const float *ring, unsigned end, unsigned mask);
/* the next frame; ratio: 1 as it was, 2 an octave up */
void hold_next(Hold *h, float ratio, float *l, float *r);

#endif
