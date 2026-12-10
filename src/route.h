/* RadioScan's multichannel routing, for brickio 0.7's process_mc: which output channels the mix and the stems go to,
 * and which input channels each voice's live input (input://) reads.
 *
 *   MULTICHANNEL OFF (the default): the mix on the AUDIO page's Out Channels pair (1-2 unless chosen), and both
 *     voices hear its In Channels pair: exactly as before process_mc.
 *   MULTICHANNEL ON: 1-2 the mix; 3-4 voice A; 5-6 voice B; 7-8 the morph output (the cross-modulation: vocode,
 *     FM, ring mod, spectral morph). Each voice chooses its live input: a pair (1-2 .. 7-8) or a mono channel (1 .. 8).
 *
 * The channel counts are the interface's, read on every callback (a hot-plug changes them): a lane with no channel
 * there is dropped (the stems are in the mix already), nothing is written past out_ch, and an input past in_ch reads
 * as silence. The tables are built on the main thread (rt_build) and handed to the audio thread through RouteBox, a
 * double buffer with an atomic index: the audio thread copies the published one at the start of each callback and
 * never waits. Nothing here allocates, locks or logs. */
#ifndef RS_ROUTE_H
#define RS_ROUTE_H
#include <stdatomic.h>

#define RT_MAXCH 8 /* the layouts use at most 8 channels each way */
enum { RT_MIX, RT_A, RT_B, RT_X, RT_LANES };

/* a voice's live input: 12 choices, in the order the row steps through them: 1-2, 1, 2, 3-4, 3, 4, ... 7-8, 7, 8 */
#define RT_INPUTS 12
int rt_input_first(int choice);                       /* its first channel (0-based) */
int rt_input_is_mono(int choice);                     /* one channel, to both sides of the voice */
int rt_input_fits(int choice, int in_ch);             /* its (first) channel is on an interface with in_ch */
const char *rt_input_name(int choice, char *b, int n); /* "1-2", "3" */
int rt_input_parse(const char *s);                    /* "1-2" or "3" back to a choice; -1 if neither */

typedef struct {
    int mc;                       /* multichannel on */
    int fallback;                 /* off: a pair the interface hasn't falls back to 1-2 (brickio's own rule) */
    signed char out[RT_LANES][2]; /* each lane's left and right output channel (0-based); -1: not sent */
    signed char in[2][2];         /* voice A, B: the input channels of its left and right */
} Route;

/* the table for a setting. in_pair / out_pair: the AUDIO page's pairs (0: 1-2); in_choice: each voice's input */
void rt_build(Route *r, int mc, int in_pair, int out_pair, const int in_choice[2]);
/* the lanes that have a channel on an interface with out_ch (bit 1 << RT_*) */
unsigned rt_lanes_live(const Route *r, int out_ch);
/* the input channels voice v reads on an interface with in_ch: *l, *r (-1: silence). 0 if it hears nothing at all */
int rt_voice_input(const Route *r, int v, int in_ch, int *l, int *rr);
/* audio thread: in (in_ch interleaved, or NULL / in_ch 0: none) into each voice's stereo, a and b (frames x 2).
 * Returns a bit for each voice that has an input; *same: B hears what A hears (b is left as it is: read a) */
unsigned rt_gather(const Route *r, const float *in, int in_ch, int frames, float *a, float *b, int *same);
/* audio thread: the mix and the stems (stereo, frames x 2; a stem NULL: silent) into out (out_ch interleaved, zeroed
 * by the caller), clipped to full scale and never a NaN. Nothing past out_ch is touched */
void rt_scatter(const Route *r, const float *mix, const float *const stem[RT_LANES], int frames, float *out, int out_ch);

/* the hand-over: two tables and the index of the one published */
typedef struct {
    Route slot[2];
    atomic_int pub;  /* the one to read */
    atomic_int seen; /* the one the audio thread last took (the other is then free to write) */
} RouteBox;
void rt_box_init(RouteBox *b, const Route *r);
/* main thread: 1 published; 0 the audio thread hasn't taken the last one yet (try again next frame) */
int rt_box_publish(RouteBox *b, const Route *r);
/* audio thread, once a callback: a copy of the published table */
void rt_box_take(RouteBox *b, Route *r);

#endif
