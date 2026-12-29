/* RadioScan's multichannel routing on brickio's routing page (lib/brickio/uaroute.h, the same page in every app):
 * three lanes, VOICE A and VOICE B (each with a live input: MAIN IN, a pair or one channel) and the MORPH output (the
 * cross-modulation: vocode, FM, ring mod, spectral morph), each into the mix or out on its own pair or channel too.
 * The synth makes the mix itself and copies the lanes out of it (synth_set_stems). A lane on an output of its own stays in
 * the mix as well (IN MAIN MIX: YES, as it always did before) or leaves it (NO: synth_set_leave).
 *
 *   OFF (the default preset): every lane into the mix, on the audio pop-up's Out Channels pair, and both voices hear
 *     its In Channels pair: exactly as before process_mc.
 *   STEMS: 3-4 voice A, 5-6 voice B, 7-8 the morph output, the mix on the Out Channels pair (1-2 unless chosen);
 *     each voice's input as it was.
 *   TWO OUTS: voice B on 3-4 and out of the mix, voice A and the morph the mix: a voice to each of two stereo interfaces.
 *   Anything else on the page: CUSTOM.
 *
 * The channel counts are the interface's, read on every callback (a hot-plug changes them): a lane with no channel
 * there stays in the mix only, nothing is written past out_ch, and an input past in_ch reads as silence. The page
 * changes the routing on the main thread and hands it over through a UarBox; the audio thread follows it with
 * UarFollow (a 10 ms dip around a change) and makes the plan for the interface with uar_resolve each callback.
 * Nothing here allocates, locks or logs. */
#ifndef RS_ROUTE_H
#define RS_ROUTE_H
#include "uaroute.h"

enum { RT_A, RT_B, RT_X, RT_LANES };
enum { RT_P_OFF, RT_P_STEMS, RT_P_TWO_OUTS, RT_PRESETS };
extern const UarLaneInfo rt_lane_info[RT_LANES];
extern const UarPreset rt_preset[RT_PRESETS];

void rt_default(UarRouting *r); /* OFF */

/* settings.cfg before the routing page: multichannel=0/1, in_a= / in_b= "1-2" or "3" (the 12 choices 1-2, 1, 2,
 * 3-4 ... 7-8, 7, 8). Read once, when there's no routing.txt yet */
int rt_input_parse(const char *s); /* a UAR_IN_PAIR / UAR_IN_CH choice, or -1 */
void rt_legacy(UarRouting *r, int mc, const int in[2]);

/* audio thread: in (in_ch interleaved, or NULL / in_ch 0: none) into each voice's stereo, a and b (frames x 2). Returns
 * a bit for each voice that has an input; *same: B hears what A hears (b is left as it is: read a) */
unsigned rt_gather(const UarPlan *p, const float *in, int in_ch, int frames, float *a, float *b, int *same);
/* the lanes out on a channel of their own (bit 1 << RT_*): the synth makes their stems */
unsigned rt_lanes_live(const UarPlan *p);
/* ... and those of them out of the mix (IN MAIN MIX: NO), for synth_set_leave */
unsigned rt_lanes_leave(const UarPlan *p);
/* audio thread: the mix and the stems (stereo, frames x 2; a stem NULL: silent) added into out (out_ch interleaved,
 * zeroed by the caller), then clipped to full scale and never a NaN. Nothing past out_ch is touched */
void rt_scatter(const UarPlan *p, const float *mix, const float *const stem[RT_LANES], int frames, float *out, int out_ch);

#endif
