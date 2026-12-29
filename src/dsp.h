/* RadioScan synth engine — two internet radio streams, each played through a voice and opened
 * and closed by its own Euclidean rhythm.
 *
 *  stream A -> [voice sense] -> VOICE A (LIVE | LOOP | WAVE | GRAIN | PADS) (+ osc) -> RHYTHM A --\
 *                                                       FM between the voices, either way    CROSS: ring, vocode, morph
 *  stream B -> [voice sense] -> VOICE B (LIVE | LOOP | WAVE | GRAIN | PADS) (+ osc) -> RHYTHM B --/   -> STRINGS -> FILTER -> FOLD
 *                                                                                             -> ECHO -> SPACE
 *                                                                                             -> VOLUME -> LEVELLER
 *  The tempo clock (tap tempo, Wi-Fi sync) drives both rhythms.
 *  "Voice sense" classifies each stream as speech or music so a voice can focus on either.
 */
#ifndef DSP_H
#define DSP_H
#include "stepseq.h"

/* a rhythm: a Euclidean gate and a stutter at the same rate; voices A and B and the cross stage each have one */
#define RHYTHM_FIELDS(X)                                                                                      \
    P_##X##_GATE_ON, P_##X##_GATE_STEPS, P_##X##_GATE_PULSES, P_##X##_GATE_ROT,                                 \
    P_##X##_RATE, P_##X##_LENGTH, P_##X##_ATTACK, P_##X##_RELEASE, P_##X##_CHANCE,                              \
    P_##X##_STUT_ON, P_##X##_STUT_STEPS, P_##X##_STUT_PULSES, P_##X##_STUT_ROT,                                 \
    P_##X##_STUT_RATCHET, P_##X##_STUT_MODE, P_##X##_STUT_CHANCE

#define VOICE_FIELDS(X)                                                                                       \
    P_##X##_STATION, P_##X##_MODE, P_##X##_TUNE, P_##X##_SIZE, P_##X##_TEXTURE, P_##X##_DIR, P_##X##_PAD, P_##X##_FOCUS, \
    P_##X##_LEVEL, P_##X##_MUTE, P_##X##_FREEZE, P_##X##_FREEZE_AS, P_##X##_PAN, P_##X##_DRIVE, P_##X##_OSC, P_##X##_OSC_MIX, \
    P_##X##_LFO1_WAVE, P_##X##_LFO1_RATE, P_##X##_LFO1_SYNC, P_##X##_LFO1_DEPTH, P_##X##_LFO1_DEST,            \
    P_##X##_LFO2_WAVE, P_##X##_LFO2_RATE, P_##X##_LFO2_SYNC, P_##X##_LFO2_DEPTH, P_##X##_LFO2_DEST,                                    \
    RHYTHM_FIELDS(X)

enum {
    VOICE_FIELDS(A), /* VOICE B id = VOICE A id + OSC_STRIDE */
    VOICE_FIELDS(B),
    P_BPM, P_SYNC, P_FADE, /* P_FADE: how long start / stop fades the sound in / out */
    P_HOP,                 /* when a station chosen by hand (or a scene) comes in: at once, or on the next beat or bar */
    P_OUTPUT, P_CLK_SIDE, P_CLK_PPQN, P_CLK_PULSE, /* stereo, or mono sound + clock pulses for other gear */
    P_MIDI, P_MIDI_START, /* the MIDI clock over USB: which way (midi.h's MIDI_*), and START / STOP followed or not */
    P_MIDI_START_OUT, P_MIDI_IN_DIV, P_MIDI_OUT_DIV, /* START / STOP sent with it; a clock in and out at a ratio */
    P_VOCODE, P_VOCODE_AMT, P_BANDS, P_FM, P_FM_DIR, P_RING, P_MORPH, P_CONVERSE,
    P_SCAN_POOL,           /* the stations radio scan, the left stick and a hop move among: all, or the favourites */
    P_DIAL,                /* static and whistles between stations (dial.h) */
    P_ROOT,
    P_TONE, P_RESO, P_LOW, P_HIGH, P_DRIVE, P_FOLD, P_CRUSH,
    P_STRINGS, P_STR_CHORD, P_STR_RING, /* six tuned strings the mix sets ringing, before the filter */
    P_ECHO, P_SPACE, P_WIDTH, P_VOLUME,
    P_CROSS_LEVEL, P_SHAPE_LEVEL, P_ECHO_LEVEL, P_SPACE_LEVEL, /* MIX page: how loud each effect comes back */
    P_LIMIT, P_LIM_RELEASE, P_LIM_CEILING, P_AUTO_LEVEL,      /* MIX page: master limiter and leveller */
    /* the cross rhythm: its gate brings cross-modulation (morph, vocode, ring, FM) in on its pulses, and its
     * stutter ratchets the mix after cross-modulation */
    RHYTHM_FIELDS(X),
    /* the macros: each moves many settings at once, over the top of them as the LFOs do (0: nothing changes). CHOP
     * cuts the rhythms shorter and brings the stutters in, DRIFT wobbles pitch, filter and pan like an old tape, DIRT
     * drives, folds and crushes, AIR opens the echo, space and width, BLEND brings the cross-modulation in */
    P_M_CHOP, P_M_DRIFT, P_M_DIRT, P_M_AIR, P_M_BLEND,
    /* two input followers: the level of an input (chosen on AUDIO) moving a setting or a macro, by DEPTH (negative
     * ducks it), as fast as SPEED */
    P_F1_DEST, P_F1_DEPTH, P_F1_SPEED, P_F2_DEST, P_F2_DEPTH, P_F2_SPEED,
    /* ENERGY: one control over all the rhythms, -1 .. 1, 0 as they are (and nothing runs): below, the pulses thin to
     * the beats and the stutters go; above, quiet pulses come in between and more steps ratchet */
    P_ENERGY,
    P_CROSS_MUTE, /* the cross-modulation out of the sound (vocode, FM, ring, morph, converse), its settings kept */
    P_COUNT
};
#define MACROS 5
#define FOLLOWERS 2
#define FOLLOW_P(k, F) (P_F1_##F + (k) * (P_F2_DEST - P_F1_DEST))
/* what a follower moves */
enum { FD_OFF, FD_FILTER, FD_MORPH, FD_FOLD, FD_ECHO, FD_SPACE, FD_CHOP, FD_DRIFT, FD_DIRT, FD_AIR, FD_BLEND,
       FD_A_LEVEL, FD_B_LEVEL, FD_A_PITCH, FD_B_PITCH, FD_DESTS };

#define OSC_STRIDE (P_B_STATION - P_A_STATION)
/* The rhythms on screen: each one's gate (A, B, cross) and each one's stutter. A rhythm belongs to v = 0 (A), 1 (B)
 * or SEQ_X (cross), and its settings are one RHYTHM_FIELDS block. */
enum { SEQ_A, SEQ_B, SEQ_X, SEQ_SA, SEQ_SB, SEQ_SX, SEQ_COUNT };
#define SEQ_VOICE(seq) ((seq) >= SEQ_SA ? (seq) - SEQ_SA : (seq))
#define RHYTHM_BASE(v) ((v) == SEQ_X ? P_X_GATE_ON : P_A_GATE_ON + (v) * OSC_STRIDE)
#define RHYTHM_P(v, F) (RHYTHM_BASE(v) + (P_A_##F - P_A_GATE_ON)) /* e.g. RHYTHM_P(v, RATE), RHYTHM_P(v, STUT_MODE) */
/* on (field 0), steps (1), pulses (2) or rotate (3) of a gate or stutter pattern */
#define SEQ_PARAM(seq, field) (RHYTHM_BASE(SEQ_VOICE(seq)) + ((seq) >= SEQ_SA ? P_A_STUT_ON - P_A_GATE_ON : 0) + (field))
#define SEQ_SHAPE(seq, F) RHYTHM_P(SEQ_VOICE(seq), F) /* RATE, LENGTH, ATTACK, RELEASE, CHANCE */
/* stutter modes: REPEAT the step's first slice; REVERSE every other ratchet; RANDOM count and direction;
 * PITCH each ratchet up (or down) the scale; DROPOUT some ratchets to silence; SCATTER fragments of a latched
 * sample at random places, directions and octaves (a grab re-latches) */
enum { STUT_REPEAT, STUT_REVERSE, STUT_RANDOM, STUT_PITCH, STUT_DROPOUT, STUT_SCATTER };

enum { OSC_LIVE, OSC_LOOP, OSC_WAVE, OSC_GRAIN, OSC_PADS, OSC_MODES };
enum { FREEZE_BAR, FREEZE_MOMENT }; /* what a frozen voice holds: its last bar, looped, or this moment (hold.h) */
/* P_HOP: a station change at once, or on the next beat, bar or second bar line (16ths: hop_steps) */
enum { HOP_NOW, HOP_BEAT, HOP_BAR, HOP_2BARS, HOPS };
enum { POOL_ALL, POOL_FAVS };
enum { FOCUS_ALL, FOCUS_VOICE, FOCUS_MUSIC };
enum { DIR_FORWARD, DIR_REVERSE, DIR_BOTH }; /* BOTH: loops ping-pong, grains go either way */
enum { CAT_ANY, CAT_VOICE, CAT_MUSIC, CAT_SOUND };
enum { VS_SILENT, VS_MUSIC, VS_VOICE };
enum { PAGE_VOICES, PAGE_RHYTHM, PAGE_ENGINE, PAGE_MOD, PAGE_MIX, PAGE_COUNT };
/* two LFOs per voice: k = 0 or 1; LFO_PARAM(o, k, WAVE / RATE / SYNC / DEPTH / DEST). SYNC 0 runs free at RATE Hz;
 * otherwise a note value, locked to the clock (tap tempo and Wi-Fi sync included) */
#define LFO_PARAM(o, k, F) (P_A_LFO1_##F + (o) * OSC_STRIDE + (k) * (P_A_LFO2_WAVE - P_A_LFO1_WAVE))
enum { LFO_SINE, LFO_TRIANGLE, LFO_SAW_UP, LFO_SAW_DOWN, LFO_SQUARE, LFO_RANDOM, LFO_DRIFT, LFO_WAVES };
/* what an LFO moves: its own voice's pitch, level, pan, size, texture, drive or oscillator mix, the shared filter,
 * morph, fold, echo or space, or the voice's station (radio scan, done by the app: see synth_lfo_value) */
enum { LFO_OFF, LFO_PITCH, LFO_LEVEL, LFO_PAN, LFO_SIZE, LFO_TEXTURE, LFO_DRIVE, LFO_OSC_MIX, LFO_FILTER, LFO_MORPH,
       LFO_FOLD, LFO_ECHO, LFO_SPACE, LFO_SCAN, LFO_DESTS };
/* OUTPUT: STEREO, or MONO + CLOCK: the sound in mono on one side and clock pulses (P_CLK_PPQN per quarter note,
 * P_CLK_PULSE ms wide) on the other (P_CLK_SIDE: 0 right, 1 left), while the clock runs. Every pan and stereo spread
 * plays from the centre; the settings are kept. */
enum { OUT_STEREO, OUT_MONO_CLOCK };
int clk_ppqn_value(int i);                             /* P_CLK_PPQN index -> pulses per quarter note */
/* P_MIDI_IN_DIV / P_MIDI_OUT_DIV: 1/4 .. x4 of the tempo (CLKDIV_X1, the tempo itself, by default) */
enum { CLKDIV_4TH, CLKDIV_3RD, CLKDIV_HALF, CLKDIV_2_3, CLKDIV_X1, CLKDIV_3_2, CLKDIV_X2, CLKDIV_X3, CLKDIV_X4, NCLKDIV };
double clkdiv_ratio(int i);
enum { VOC_OFF, VOC_A_TO_B, VOC_B_TO_A };
enum { FM_B_TO_A, FM_A_TO_B };

typedef struct {
    const char *key;      /* settings-file key */
    const char *label;    /* on-screen name */
    int page;
    float min, max, def;
    float step;           /* linear step, or multiplicative step when log=1 */
    int log;
    const char *unit;
    const char *const *choices; /* non-NULL: enumerated parameter */
} ParamInfo;

extern const ParamInfo param_info[P_COUNT];
extern const char *const page_names[PAGE_COUNT];
extern const char *const category_names[];
const char *param_label(int id, const float *params);  /* engine-aware labels */
const char *param_section(int id);                     /* group heading */
int euclid_hit(int steps, int pulses, int rotate, int step);

typedef struct Synth Synth;

/* played by hand (synth_set_hand): morph (-1 toward A, +1 toward B) and the filter (-1 darker, +1 brighter) */
enum { HAND_MORPH, HAND_FILTER, HAND_COUNT };

Synth *synth_create(int sample_rate);
void synth_destroy(Synth *s);
void synth_set_param(Synth *s, int id, float v);
float synth_get_param(const Synth *s, int id);
const float *synth_params(const Synth *s);
/* a scene: the values where mask[id] is set, from the 16th `at` (synth_position's count; at once if the clock is
 * stopped or `at` has passed), gliding over `glide` 16ths (0: at once; choices and whole numbers switch where it
 * begins). Main thread, holding the audio lock; one scheduled replaces another. synth_scheduled: 0 none, 1 waiting,
 * 2 gliding */
void synth_schedule(Synth *s, double at, const float *to, const unsigned char *mask, double glide);
void synth_schedule_cancel(Synth *s);
int synth_scheduled(const Synth *s);
/* with it (called after synth_schedule, the lock held): every rhythm's steps, switched where the scene begins */
void synth_schedule_steps(Synth *s, const SqLane *six);
/* Steps set by hand (brickio's stepseq.h; the step editor, page_steps.c): each rhythm plays its own (`own` 1) in place
 * of its Euclidean pattern, as many of them as its Steps; all zeros, the default, leaves the rhythm as it was. What a
 * step does differently is in its locks, 0 as the rhythm is set: */
enum { SL_CHANCE, SL_LEVEL,  /* -1 .. -19: 95% .. 5% */
       SL_LENGTH,            /* 1 .. 10: open for 10% .. 100% of the step */
       SL_PITCH,             /* semitones (a voice's rhythm; not LIVE) */
       SL_PAD,               /* 1 .. PADS: that pad (a voice on PADS) */
       SL_WHEN,              /* SQ_COND_* */
       SL_TIMES,             /* a stutter's: 1 .. 7: 2 .. 8 ratchets */
       SL_MODE };            /* a stutter's: 1 + STUT_* */
const SqLane *synth_steps(const Synth *s, int seq);
void synth_set_steps(Synth *s, int seq, const SqLane *l); /* (hold the audio lock) */
int synth_hit(const Synth *s, int seq, int i);         /* does step i play, whichever way the pattern is made */
int synth_hits(const Synth *s, int seq);
float synth_rate_beats(int rate);                      /* a Rate choice in beats */
/* a setting t of the way from a to b (0..1): in even steps of its curve (a rate or a size), else straight */
float param_lerp(int id, float a, float b, float t);

/* pitch for LOOP / WAVE / GRAIN voices (LIVE plays the radio as is); note 60 plays slices at their own speed */
void synth_note_on(Synth *s, int midi_note);
void synth_note_off(Synth *s, int midi_note);
void synth_grab(Synth *s, int osc);                    /* fresh slice from the stream; osc 0, 1 or -1 */
/* the pads: eight sounds cut or kept from the radio (or from .wav files), shared by both voices: a voice on PADS plays
 * the next one on each pulse of its rhythm (with the rhythm off, one after another) */
#define PADS 8
#define PAD_MAX (1 << 17) /* frames */
typedef struct { float *x; int len; } Pad; /* stereo, len frames; len 0: empty */
/* pad i becomes *p and *p what it was, whatever is playing it (hold the audio lock); the main thread owns the memory */
void synth_pad_swap(Synth *s, int i, Pad *p);
const Pad *synth_pad(const Synth *s, int i);           /* (main thread) */
void synth_pad_play(Synth *s, int i);                  /* by hand, into the mix (hold the audio lock) */
/* the pad playing now (-1 none) on voice A (0), voice B (1) or by hand (2), and how far through it is */
int synth_pad_playing(const Synth *s, int who, float *place);
/* main thread, no lock needed: the last n frames (at most synth_heard_max) a voice's capture took in, oldest first */
void synth_heard(const Synth *s, int osc, float *dst, int n);
int synth_heard_max(const Synth *s);
/* a LOOP voice's slice (hold the audio lock): copies it, returns its frames, 0 if it has none */
int synth_slice(const Synth *s, int osc, float *dst, int max);
/* clean slate: both voices plain LIVE feeds at unity, rhythms off (patterns kept), every effect neutral and its
 * tail cleared; stations, volume and tempo stay. Faded out and back in by the audio thread, so it doesn't click. */
void synth_clean(Synth *s);

/* clock: tap tempo and Wi-Fi sync (main thread; hold the audio lock around position calls) */
void synth_tap_reset(Synth *s);
float synth_beat_phase(const Synth *s);
double synth_position(const Synth *s);                 /* 16th notes since the downbeat */
void synth_set_position(Synth *s, double steps);
void synth_set_clock_rate(Synth *s, double rate);      /* 0.9 .. 1.1 speed trim */
double synth_steps_per_frame(const Synth *s);          /* how far the position moves each frame */
/* start / stop: stopping fades the whole output out over P_FADE with the clock still running, then stops the clock;
 * starting runs the clock and fades back in. synth_running is the transport as asked for. */
void synth_set_running(Synth *s, int on);
int synth_running(const Synth *s);
float synth_fade_level(const Synth *s);                /* 0 silent (stopped) .. 1 playing */

/* dice: randomise parameters within musical ranges (amount 1 = anything goes, small = gentle) */
void synth_randomize(Synth *s, const int *ids, int n, float amount);
enum { DICE_SOUND, DICE_RHYTHM, DICE_MUTATE };
void synth_dice(Synth *s, int which);

/* inA / inB: interleaved stereo stream audio; out: interleaved stereo */
void synth_process(Synth *s, const float *inA, const float *inB, float *out, int frames);
/* stems, for a multichannel interface: synth_process also writes (frame for frame with out, interleaved stereo) voice
 * A's and voice B's sound as each adds it to the mix (after its rhythm, drive, level, mute and pan), and the cross-
 * modulation's return (vocode, FM, ring, morph: what CROSS adds to the voices). Before the shared effects; with the
 * volume and the start / stop and clean-slate fades. NULL: not made (the default); the mix is the same either way */
void synth_set_stems(Synth *s, float *a, float *b, float *x);
/* the ones out of the mix (bit 0 voice A, 1 voice B, 2 the cross-modulation): heard on their stem alone, without the shared
 * effects. The voices still modulate each other. 0, the default: all in the mix, the same to the bit */
void synth_set_leave(Synth *s, unsigned mask);

/* display */
int synth_seq_step(const Synth *s, int seq);           /* current step of SEQ_A, SEQ_B or SEQ_X */
float synth_seq_flash(const Synth *s, int seq);
float synth_cross_gate(const Synth *s);                /* how open the cross rhythm is now, 0..1 */
float synth_lfo_value(const Synth *s, int o, int k);   /* an LFO's output now, -1..1 */
float synth_lfo_hz(const Synth *s, int o, int k);      /* its speed now, free or from the tempo */
float synth_gate_value(const Synth *s, int osc);       /* how open the voice is now, 0..1 */
float synth_speechness(const Synth *s, int osc);       /* 0 music .. 1 speech */
int synth_voice_state(const Synth *s, int osc);        /* VS_* */
float synth_osc_level(const Synth *s, int osc);
int synth_floor(const Synth *s);                       /* converse: which voice holds the floor (0, 1), -1 off */
/* copy the latest n samples (n <= 2048) of a tap, oldest first */
void synth_tap_read(const Synth *s, int tap, float *dst, int n);

enum { TAP_STREAM, TAP_VOICES, TAP_CROSS, TAP_FILTER, TAP_FOLD, TAP_ECHO, TAP_OUT, TAP_A, TAP_B, TAP_RAW_A, TAP_RAW_B, TAP_COUNT };
/* level (RMS), brightness (0 dark .. ~1.4 noise) and crest factor (peak / RMS) over the last ~20 ms */
void synth_tap_features(const Synth *s, int tap, float *rms, float *bright, float *crest);
float synth_fold_preview(float x, float fold);         /* the folder's shape at a fold amount */
void synth_set_hand(Synth *s, int which, float v);   /* -1..1 over the top of the setting, 0 lets go */
void synth_set_follow(Synth *s, int k, float level);  /* audio thread: follower k's input level this block, 0..1 */
float synth_follow_value(const Synth *s, int k);      /* the follower as it moves, 0..1 (for the screen) */
float synth_played_param(const Synth *s, int id);     /* a value as it plays now: with the LFOs and the hand */
float synth_cross_amount(const Synth *s);              /* 0..1: how much cross-modulation is on */
#define LIMIT_RANGE_DB 18.0f                           /* the limiter can push the mix up to +18 dB into its ceiling */
/* MIX page meters: peak level (0..~1) of each voice after its drive and fader, each effect's return and the
 * output; MIX_LIMIT is the limiter's gain reduction (0 none .. 1 full) */
enum { MIX_A, MIX_B, MIX_CROSS, MIX_SHAPE, MIX_ECHO, MIX_SPACE, MIX_LIMIT, MIX_OUT, MIX_COUNT };
float synth_mix_meter(const Synth *s, int ch);

float param_clamp(int id, float v);
float param_adjust(int id, float v, int dir, int fine);
void param_format_ctx(int id, const float *params, char *buf, int n);

#endif
