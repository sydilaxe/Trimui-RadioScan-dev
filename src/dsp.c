#include "dsp.h"
#include "hold.h"
#include "interp.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* ================================================================== parameter tables */

static const char *const osc_modes[] = {"LIVE", "LOOP", "WAVE", "GRAIN", "PADS", NULL};
static const char *const pad_sel[] = {"ALL IN TURN", "PAD 1", "PAD 2", "PAD 3", "PAD 4", "PAD 5", "PAD 6", "PAD 7", "PAD 8", NULL};
static const char *const freeze_as[] = {"THE LAST BAR", "THIS MOMENT", NULL};
static const char *const str_chords[] = {"OCTAVES", "FIFTHS", "MAJOR", "MINOR", "SUS 4", "MAJOR 7", "MINOR 9", "PENTATONIC", "WHOLE TONE", NULL};
static const char *const focuses[] = {"ALL SOUND", "VOICES ONLY", "MUSIC ONLY", NULL};
static const char *const directions[] = {"FORWARD", "REVERSE", "BOTH", NULL};
static const char *const lfo_waves[] = {"SINE", "TRIANGLE", "SAW UP", "SAW DOWN", "SQUARE", "RANDOM", "DRIFT", NULL};
static const char *const lfo_syncs[] = {"FREE", "1/32", "1/16", "1/8T", "1/8", "1/8.", "1/4T", "1/4", "1/4.", "1/2",
                                        "1 BAR", "2 BARS", "4 BARS", "8 BARS", "16 BARS", NULL};
static const double lfo_sync_beats[] = {0, 0.125, 0.25, 1.0 / 3, 0.5, 0.75, 2.0 / 3, 1, 1.5, 2, 4, 8, 16, 32, 64};
static const char *const lfo_dests[] = {"OFF", "PITCH", "LEVEL", "PAN", "SIZE", "TEXTURE", "DRIVE", "OSC MIX",
                                        "FILTER", "MORPH", "FOLD", "ECHO", "SPACE", "RADIO SCAN", NULL};
static const char *const follow_dests[] = {"OFF", "FILTER", "MORPH", "FOLD", "ECHO", "SPACE", "CHOP", "DRIFT",
                                           "DIRT", "AIR", "BLEND", "A LEVEL", "B LEVEL", "A PITCH", "B PITCH", NULL};
static const char *const follow_speeds[] = {"FAST", "MEDIUM", "SLOW", NULL};
static const char *const stut_modes[] = {"REPEAT", "REVERSE", "RANDOM", "PITCH", "DROPOUT", "SCATTER", NULL};
const char *const category_names[] = {"ANY", "VOICE", "MUSIC", "SOUND", NULL};
static const char *const offon[] = {"OFF", "ON", NULL};
static const char *const osc_waves[] = {"OFF", "SINE", "TRIANGLE", "SAW", "SQUARE", NULL};
static const char *const vocodes[] = {"OFF", "A SPEAKS THRU B", "B SPEAKS THRU A", NULL};
static const char *const fm_dirs[] = {"B BENDS A", "A BENDS B", NULL};
static const char *const band_names[] = {"5", "8", "13", "21", "34", NULL};
static const int band_counts[] = {5, 8, 13, 21, 34};
static const char *const sync_modes[] = {"OFF", "AUTO", "LEAD", "FOLLOW", NULL};
static const char *const fades[] = {"CUT", "0.5 s", "1 s", "2 s", "4 s", "8 s", "16 s", NULL};
static const char *const hops[] = {"AT ONCE", "NEXT BEAT", "NEXT BAR", "NEXT 2 BARS", NULL};
static const char *const pools[] = {"ALL STATIONS", "FAVOURITES", NULL};
static const float fade_s[] = {0.01f, 0.5f, 1, 2, 4, 8, 16}; /* CUT is 10 ms, so it doesn't click */
static const char *const outputs[] = {"STEREO", "MONO + CLOCK", NULL};
static const char *const clk_sides[] = {"RIGHT", "LEFT", NULL};
static const char *const midi_modes[] = {"AUTO", "SEND", "FOLLOW", "OFF", NULL};
static const char *const midi_starts[] = {"FOLLOW", "IGNORE", NULL};
static const char *const midi_start_outs[] = {"OFF", "ON", NULL};
/* as Jaffedrone's MIDI page: the clock's tempo to the rhythms' */
static const char *const clkdivs[] = {"1/4", "1/3", "1/2", "2/3", "x1", "3/2", "x2", "x3", "x4", NULL};
static const int clkdiv_r[][2] = {{1, 4}, {1, 3}, {1, 2}, {2, 3}, {1, 1}, {3, 2}, {2, 1}, {3, 1}, {4, 1}};
double clkdiv_ratio(int i)
{
    i = i < 0 || i >= NCLKDIV ? CLKDIV_X1 : i;
    return (double)clkdiv_r[i][0] / clkdiv_r[i][1];
}
static const char *const ppqns[] = {"1", "2  PO / VOLCA", "4", "8", "16", "24  DIN", "32", NULL};
static const int ppqn_values[] = {1, 2, 4, 8, 16, 24, 32};
int clk_ppqn_value(int i) { return ppqn_values[i < 0 ? 0 : i > 6 ? 6 : i]; }
static const char *const roots[] = {"C", "C#", "D", "D#", "E", "F", "F#", "G", "G#", "A", "A#", "B", NULL};
static const char *const rates[] = {"1/32", "1/16", "1/8T", "1/8", "1/8.", "5/16", "1/4T", "1/4", "1/4.",
                                    "5/8", "1/2", "1 BAR", "2 BARS", "4 BARS", "5 BARS", NULL};
static const float rate_beats[] = {0.125f, 0.25f, 1.0f / 3, 0.5f, 0.75f, 1.25f, 2.0f / 3, 1, 1.5f, 2.5f, 2, 4, 8, 16, 20};

const char *const page_names[PAGE_COUNT] = {"VOICES", "RHYTHM", "ENGINE", "MOD", "MIX"};

int euclid_hit(int steps, int pulses, int rotate, int step)
{
    if (steps <= 0 || pulses <= 0) return 0;
    if (pulses >= steps) return 1;
    int j = ((step - rotate) % steps + steps) % steps;
    return (j * pulses) % steps < pulses;
}

/* a rhythm's settings: its gate (on, pattern, rate, shape, chance) and its stutter */
#define RHYTHM_PARAMS(X, x, on, steps, pulses, length, attack, release, stut_rot, ratchet)                      \
    [P_##X##_GATE_ON] = {x "_gate_on", "Rhythm", PAGE_RHYTHM, 0, 1, on, 1, 0, "", offon},                        \
    [P_##X##_GATE_STEPS] = {x "_gate_steps", "Rhythm Steps", PAGE_RHYTHM, 1, 16, steps, 1, 0, "int", NULL},      \
    [P_##X##_GATE_PULSES] = {x "_gate_pulses", "Rhythm Pulses", PAGE_RHYTHM, 0, 16, pulses, 1, 0, "int", NULL},  \
    [P_##X##_GATE_ROT] = {x "_gate_rot", "Rhythm Rotate", PAGE_RHYTHM, 0, 15, 0, 1, 0, "int", NULL},             \
    [P_##X##_RATE] = {x "_rate", "Rate", PAGE_RHYTHM, 0, 14, 3, 1, 0, "", rates},                                \
    [P_##X##_LENGTH] = {x "_length", "Gate Length", PAGE_RHYTHM, 0.05f, 1, length, 0.05f, 0, "", NULL},          \
    [P_##X##_ATTACK] = {x "_attack", "Gate Attack", PAGE_RHYTHM, 0, 1, attack, 0.05f, 0, "", NULL},              \
    [P_##X##_RELEASE] = {x "_release", "Gate Release", PAGE_RHYTHM, 0, 1, release, 0.05f, 0, "", NULL},          \
    [P_##X##_CHANCE] = {x "_chance", "Chance", PAGE_RHYTHM, 0, 1, 1, 0.05f, 0, "", NULL},                        \
    [P_##X##_STUT_ON] = {x "_stut_on", "Stutter", PAGE_RHYTHM, 0, 1, 0, 1, 0, "", offon},                         \
    [P_##X##_STUT_STEPS] = {x "_stut_steps", "Stutter Steps", PAGE_RHYTHM, 1, 16, 8, 1, 0, "int", NULL},          \
    [P_##X##_STUT_PULSES] = {x "_stut_pulses", "Stutter Pulses", PAGE_RHYTHM, 0, 16, 1, 1, 0, "int", NULL},       \
    [P_##X##_STUT_ROT] = {x "_stut_rot", "Stutter Rotate", PAGE_RHYTHM, 0, 15, stut_rot, 1, 0, "int", NULL},      \
    [P_##X##_STUT_RATCHET] = {x "_ratchet", "Ratchets", PAGE_RHYTHM, 2, 8, ratchet, 1, 0, "int", NULL},           \
    [P_##X##_STUT_MODE] = {x "_stut_mode", "Stutter Mode", PAGE_RHYTHM, 0, 5, 0, 1, 0, "", stut_modes},          \
    [P_##X##_STUT_CHANCE] = {x "_stut_chance", "Stutter Chance", PAGE_RHYTHM, 0, 1, 1, 0.05f, 0, "", NULL}

#define FOLLOW_PARAMS(F, f)                                                                                    \
    [P_##F##_DEST] = {f "_dest", "Destination", PAGE_MOD, 0, FD_DESTS - 1, 0, 1, 0, "", follow_dests},           \
    [P_##F##_DEPTH] = {f "_depth", "Depth", PAGE_MOD, -1, 1, 0.5f, 0.05f, 0, "", NULL},                           \
    [P_##F##_SPEED] = {f "_speed", "Speed", PAGE_MOD, 0, 2, 1, 1, 0, "", follow_speeds}
#define LFO_PARAMS(X, x, n, rate)                                                                              \
    [P_##X##_LFO##n##_WAVE] = {x "_lfo" #n "_wave", "Wave", PAGE_MOD, 0, LFO_WAVES - 1, 0, 1, 0, "", lfo_waves}, \
    [P_##X##_LFO##n##_RATE] = {x "_lfo" #n "_rate", "Rate", PAGE_MOD, 0.02f, 20, rate, 1.1f, 1, "hz", NULL}, \
    [P_##X##_LFO##n##_SYNC] = {x "_lfo" #n "_sync", "Sync", PAGE_MOD, 0, 14, 0, 1, 0, "", lfo_syncs},           \
    [P_##X##_LFO##n##_DEPTH] = {x "_lfo" #n "_depth", "Depth", PAGE_MOD, 0, 1, 0, 0.02f, 0, "", NULL},      \
    [P_##X##_LFO##n##_DEST] = {x "_lfo" #n "_dest", "Destination", PAGE_MOD, 0, LFO_DESTS - 1, 0, 1, 0, "", lfo_dests}

#define VOICE_PARAMS(X, x, mode, size, tex, lvl, pan, steps, pulses, length)                                \
    [P_##X##_STATION] = {x "_station", "Station", PAGE_VOICES, -1, 511, -1, 1, 0, "station", NULL},              \
    [P_##X##_MODE] = {x "_engine", "Engine", PAGE_VOICES, 0, OSC_MODES - 1, mode, 1, 0, "", osc_modes},          \
    [P_##X##_TUNE] = {x "_tune", "Pitch", PAGE_VOICES, -24, 24, 0, 1, 0, "st", NULL},                            \
    [P_##X##_SIZE] = {x "_size", "Size", PAGE_VOICES, 1, 2700, size, 1.08f, 1, "ms", NULL},                      \
    [P_##X##_TEXTURE] = {x "_texture", "Texture", PAGE_VOICES, 0, 1, tex, 0.02f, 0, "", NULL},                   \
    [P_##X##_DIR] = {x "_dir", "Direction", PAGE_VOICES, 0, 2, 0, 1, 0, "", directions},                        \
    [P_##X##_PAD] = {x "_pad", "Pads", PAGE_VOICES, 0, PADS, 0, 1, 0, "", pad_sel},                              \
    [P_##X##_FOCUS] = {x "_focus", "Focus", PAGE_VOICES, 0, 2, 0, 1, 0, "", focuses},                            \
    [P_##X##_LEVEL] = {x "_level", "Level", PAGE_MIX, 0, 2, lvl, 0.02f, 0, "lvl", NULL},                       \
    [P_##X##_MUTE] = {x "_mute", "Mute", PAGE_MIX, 0, 1, 0, 1, 0, "", offon},                                \
    [P_##X##_FREEZE] = {x "_freeze", "Freeze", PAGE_VOICES, 0, 1, 0, 1, 0, "", offon},                          \
    [P_##X##_FREEZE_AS] = {x "_freeze_as", "Freeze As", PAGE_VOICES, 0, 1, 0, 1, 0, "", freeze_as},              \
    [P_##X##_PAN] = {x "_pan", "Pan", PAGE_VOICES, -1, 1, pan, 0.05f, 0, "pan", NULL},                           \
    [P_##X##_DRIVE] = {x "_drive", "Drive", PAGE_MIX, 0, 1, 0, 0.02f, 0, "", NULL},                              \
    [P_##X##_OSC] = {x "_osc", "Oscillator", PAGE_VOICES, 0, 4, 0, 1, 0, "", osc_waves},                         \
    [P_##X##_OSC_MIX] = {x "_osc_mix", "Osc Mix", PAGE_VOICES, 0, 1, 0, 0.02f, 0, "", NULL},                     \
    LFO_PARAMS(X, x, 1, 0.5f), LFO_PARAMS(X, x, 2, 0.13f),                                                      \
    RHYTHM_PARAMS(X, x, 1, steps, pulses, length, 0, 0.25f, 3, 3)

const ParamInfo param_info[P_COUNT] = {
    /* A plays the radio as it is, pulsing gently; B slices it into a five-against-eight rhythm. */
    VOICE_PARAMS(A, "a", OSC_LIVE, 250, 0.0f, 1.0f, -0.25f, 8, 5, 0.85f),
    VOICE_PARAMS(B, "b", OSC_LOOP, 300, 0.35f, 0.85f, 0.25f, 5, 3, 0.5f),

    [P_BPM]    = {"bpm", "Tempo (SELECT)", PAGE_RHYTHM, 20, 300, 80, 1, 0, "bpm", NULL},
    [P_SYNC]   = {"sync", "Wi-Fi Sync", PAGE_RHYTHM, 0, 3, 1, 1, 0, "", sync_modes},
    [P_FADE]   = {"fade", "Start/Stop Fade", PAGE_RHYTHM, 0, 6, 3, 1, 0, "", fades},
    [P_HOP]    = {"hop", "Station Hop", PAGE_RHYTHM, 0, HOPS - 1, 0, 1, 0, "", hops},
    [P_OUTPUT]    = {"output", "Output", PAGE_RHYTHM, 0, 1, 0, 1, 0, "", outputs},
    [P_CLK_SIDE]  = {"clock_side", "Clock On", PAGE_RHYTHM, 0, 1, 0, 1, 0, "", clk_sides},
    [P_CLK_PPQN]  = {"clock_ppqn", "PPQN", PAGE_RHYTHM, 0, 6, 1, 1, 0, "", ppqns},
    [P_CLK_PULSE] = {"clock_pulse", "Pulse Width", PAGE_RHYTHM, 1, 20, 5, 1, 0, "ms", NULL},
    [P_MIDI]       = {"midi_clock", "MIDI Clock", PAGE_RHYTHM, 0, 3, 0, 1, 0, "", midi_modes},
    [P_MIDI_START] = {"midi_start", "MIDI Start/Stop", PAGE_RHYTHM, 0, 1, 0, 1, 0, "", midi_starts},
    [P_MIDI_START_OUT] = {"midi_start_out", "MIDI Start Out", PAGE_RHYTHM, 0, 1, 1, 1, 0, "", midi_start_outs},
    [P_MIDI_IN_DIV]    = {"midi_in_div", "MIDI In Div", PAGE_RHYTHM, 0, 8, 4, 1, 0, "", clkdivs},
    [P_MIDI_OUT_DIV]   = {"midi_out_div", "MIDI Out Div", PAGE_RHYTHM, 0, 8, 4, 1, 0, "", clkdivs},
    [P_VOCODE]     = {"vocode", "Vocode", PAGE_ENGINE, 0, 2, 0, 1, 0, "", vocodes},
    [P_VOCODE_AMT] = {"vocode_amt", "Vocode Amount", PAGE_ENGINE, 0, 1, 0.8f, 0.05f, 0, "", NULL},
    [P_BANDS]      = {"bands", "Vocode Bands", PAGE_ENGINE, 0, 4, 2, 1, 0, "", band_names},
    [P_FM]         = {"fm", "FM", PAGE_ENGINE, 0, 1, 0, 0.02f, 0, "", NULL},
    [P_FM_DIR]     = {"fm_dir", "FM Direction", PAGE_ENGINE, 0, 1, 0, 1, 0, "", fm_dirs},
    [P_RING]       = {"ring", "Ring Mod", PAGE_ENGINE, 0, 1, 0, 0.05f, 0, "", NULL},
    [P_MORPH]      = {"morph", "Morph A>B", PAGE_ENGINE, 0, 1, 0, 0.04f, 0, "morph", NULL},
    [P_CONVERSE]   = {"converse", "Converse", PAGE_ENGINE, 0, 1, 0, 0.05f, 0, "", NULL},
    [P_SCAN_POOL]  = {"scan_pool", "Scan Among", PAGE_MOD, 0, 1, 0, 1, 0, "", pools},
    [P_DIAL]       = {"dial_static", "Dial Static", PAGE_MOD, 0, 1, 0, 0.05f, 0, "", NULL},
    [P_ROOT]   = {"root", "Pitch Root", PAGE_ENGINE, 0, 11, 0, 1, 0, "", roots},
    [P_TONE]   = {"tone", "Filter", PAGE_ENGINE, -1, 1, 0, 0.04f, 0, "tone", NULL},
    [P_RESO]   = {"reso", "Resonance", PAGE_ENGINE, 0, 1, 0.2f, 0.05f, 0, "", NULL},
    [P_LOW]    = {"low", "Bass", PAGE_ENGINE, -12, 12, 0, 1, 0, "dB", NULL},
    [P_HIGH]   = {"high", "Treble", PAGE_ENGINE, -12, 12, 0, 1, 0, "dB", NULL},
    [P_DRIVE]  = {"drive", "Drive", PAGE_ENGINE, 0, 1, 0, 0.04f, 0, "", NULL},
    [P_FOLD]   = {"fold", "Fold", PAGE_ENGINE, 0, 1, 0, 0.04f, 0, "", NULL},
    [P_CRUSH]  = {"crush", "Crush", PAGE_ENGINE, 0, 1, 0, 0.04f, 0, "", NULL},
    [P_STRINGS]   = {"strings", "Strings", PAGE_ENGINE, 0, 1, 0, 0.04f, 0, "", NULL},
    [P_STR_CHORD] = {"strings_chord", "Tuning", PAGE_ENGINE, 0, 8, 0, 1, 0, "", str_chords},
    [P_STR_RING]  = {"strings_ring", "Ring", PAGE_ENGINE, 100, 12000, 1500, 1.15f, 1, "ms", NULL},
    [P_ECHO]   = {"echo", "Echo", PAGE_ENGINE, 0, 1, 0.15f, 0.05f, 0, "", NULL},
    [P_SPACE]  = {"space", "Space", PAGE_ENGINE, 0, 1, 0.25f, 0.05f, 0, "", NULL},
    [P_WIDTH]  = {"width", "Stereo Width", PAGE_ENGINE, 0, 2, 1, 0.05f, 0, "", NULL},
    [P_VOLUME] = {"volume", "Volume", PAGE_MIX, -24, 12, 0, 1, 0, "dB", NULL},
    [P_CROSS_LEVEL] = {"cross_level", "Cross Level", PAGE_MIX, 0, 2, 1, 0.02f, 0, "lvl", NULL},
    [P_SHAPE_LEVEL] = {"shape_level", "Shape Level", PAGE_MIX, 0, 2, 1, 0.02f, 0, "lvl", NULL},
    [P_ECHO_LEVEL]  = {"echo_level", "Echo Level", PAGE_MIX, 0, 2, 1, 0.02f, 0, "lvl", NULL},
    [P_SPACE_LEVEL] = {"space_level", "Space Level", PAGE_MIX, 0, 2, 1, 0.02f, 0, "lvl", NULL},
    [P_LIMIT]       = {"limit", "Limiter", PAGE_MIX, 0, 1, 0, 0.02f, 0, "limit", NULL},
    [P_LIM_RELEASE] = {"lim_release", "Limiter Release", PAGE_MIX, 10, 1000, 80, 1.1f, 1, "ms", NULL},
    [P_LIM_CEILING] = {"lim_ceiling", "Ceiling", PAGE_MIX, -12, 0, -1, 0.5f, 0, "dB", NULL},
    [P_AUTO_LEVEL]  = {"auto_level", "Auto Level", PAGE_MIX, 0, 1, 1, 0.05f, 0, "", NULL},
    RHYTHM_PARAMS(X, "x", 0, 8, 3, 0.6f, 0.1f, 0.3f, 7, 4), /* the cross rhythm starts off */
    [P_M_CHOP]  = {"macro_chop", "Chop", PAGE_ENGINE, 0, 1, 0, 0.04f, 0, "", NULL},
    [P_M_DRIFT] = {"macro_drift", "Drift", PAGE_ENGINE, 0, 1, 0, 0.04f, 0, "", NULL},
    [P_M_DIRT]  = {"macro_dirt", "Dirt", PAGE_ENGINE, 0, 1, 0, 0.04f, 0, "", NULL},
    [P_M_AIR]   = {"macro_air", "Air", PAGE_ENGINE, 0, 1, 0, 0.04f, 0, "", NULL},
    [P_M_BLEND] = {"macro_blend", "Blend", PAGE_ENGINE, 0, 1, 0, 0.04f, 0, "", NULL},
    [P_ENERGY]  = {"energy", "Energy", PAGE_RHYTHM, -1, 1, 0, 0.1f, 0, "", NULL},
    [P_CROSS_MUTE] = {"cross_mute", "Cross Mute", PAGE_ENGINE, 0, 1, 0, 1, 0, "", offon},
    FOLLOW_PARAMS(F1, "follow1"), FOLLOW_PARAMS(F2, "follow2"),
};

static int osc_of(int id) { return id >= P_A_STATION && id <= P_B_STUT_CHANCE ? (id - P_A_STATION) / OSC_STRIDE : -1; }
static int osc_field(int id) { return (id - P_A_STATION) % OSC_STRIDE + P_A_STATION; }

const char *param_section(int id)
{
    int o = osc_of(id);
    if (o >= 0) {
        if (osc_field(id) >= P_A_STUT_ON) return o ? "STUTTER B" : "STUTTER A";
        if (osc_field(id) >= P_A_LFO2_WAVE && osc_field(id) <= P_A_LFO2_DEST) return o ? "LFO B2" : "LFO A2";
        if (osc_field(id) >= P_A_LFO1_WAVE && osc_field(id) <= P_A_LFO1_DEST) return o ? "LFO B1" : "LFO A1";
        if (osc_field(id) >= P_A_GATE_ON) return o ? "RHYTHM B" : "RHYTHM A";
        return o ? "VOICE B" : "VOICE A";
    }
    if (id == P_ENERGY) return "RHYTHMS";
    if (id == P_CROSS_MUTE) return "CROSS";
    if (id >= P_F2_DEST) return "FOLLOWER 2";
    if (id >= P_F1_DEST) return "FOLLOWER 1";
    if (id >= P_M_CHOP) return "MACRO";
    if (id >= P_X_STUT_ON) return "STUTTER CROSS";
    if (id >= P_X_GATE_ON) return "RHYTHM CROSS";
    if (id == P_SCAN_POOL || id == P_DIAL) return "RADIO SCAN";
    if (id <= P_HOP) return "CLOCK";
    if (id <= P_CLK_PULSE) return "CLOCK OUT";
    if (id <= P_MIDI_OUT_DIV) return "MIDI CLOCK";
    if (id <= P_CONVERSE) return "CROSS";
    if (id <= P_ROOT) return "KEY";
    if (id <= P_CRUSH) return "SHAPE";
    if (id <= P_STR_RING) return "STRINGS";
    if (id <= P_WIDTH) return "SPACE";
    if (id == P_VOLUME) return "OUTPUT";
    return "MIX";
}

const char *param_label(int id, const float *p)
{
    int o = osc_of(id);
    int mono = (int)p[P_OUTPUT] == OUT_MONO_CLOCK;
    if (id > P_OUTPUT && id <= P_CLK_PULSE && !mono) {
        static const char *const unused[] = {"Clock On (unused)", "PPQN (unused)", "Pulse Width (unused)"};
        return unused[id - P_OUTPUT - 1];
    }
    if (id == P_WIDTH && mono) return "Stereo Width (mono)";
    if (o < 0) return param_info[id].label;
    if (osc_field(id) == P_A_PAN && mono) return "Pan (mono: centre)";
    int mode = (int)p[P_A_MODE + o * OSC_STRIDE];
    int f = osc_field(id);
    static const char *const size_l[] = {"Size (unused)", "Loop Length", "Cycle Size", "Grain Size", "Longest"};
    static const char *const tex_l[] = {"Crush", "Auto Grab", "Scan Rate", "Density", "Wander"};
    if (f == P_A_SIZE) return size_l[mode];
    if (f == P_A_TEXTURE) return tex_l[mode];
    if (f == P_A_DIR) return mode == OSC_LIVE ? "Direction (unused)" : mode == OSC_GRAIN ? "Grain Direction" : "Direction";
    if (f == P_A_PAD && mode != OSC_PADS) return "Pads (unused)";
    return param_info[id].label;
}

float param_clamp(int id, float v)
{
    const ParamInfo *p = &param_info[id];
    if (v != v) v = p->def; /* NaN from a corrupt settings file */
    if (v < p->min) v = p->min;
    if (v > p->max) v = p->max;
    if (p->choices || !strcmp(p->unit, "station") || !strcmp(p->unit, "int")) v = floorf(v + 0.5f);
    return v;
}

float param_adjust(int id, float v, int dir, int fine)
{
    const ParamInfo *p = &param_info[id];
    if (p->choices) {
        int n = (int)p->max + 1;
        return (float)(((int)(v + 0.5f) + dir + n) % n); /* wrap through choices */
    }
    if (p->log) {
        float st = fine ? powf(p->step, 0.25f) : p->step;
        v = dir > 0 ? v * st : v / st;
    } else {
        float step = (fine && strcmp(p->unit, "int") && strcmp(p->unit, "station")) ? p->step * 0.1f : p->step;
        v += dir * step;
        if (fabsf(v) < p->step * 0.05f) v = 0; /* land exactly on zero */
    }
    return param_clamp(id, v);
}

static float loop_regrab_seconds(float t) { return t <= 0.001f ? 0 : 8.0f * powf(0.03f, t); }
static float wave_scan_hz(float t) { return t <= 0.001f ? 0 : 0.05f * powf(600.0f, t); }
static float grain_density(float t) { return 1.0f + t * 15.0f; }
static float tone_cutoff(float tone) /* < 0: low-pass from 20 kHz down to 150 Hz; > 0: high-pass up to 3 kHz */
{
    return tone < 0 ? 20000.0f * powf(150.0f / 20000.0f, -tone) : 20.0f * powf(3000.0f / 20.0f, tone);
}

void param_format_ctx(int id, const float *params, char *buf, int n)
{
    const ParamInfo *p = &param_info[id];
    float v = params[id];
    int o = osc_of(id);
    if (o >= 0 && osc_field(id) == P_A_TEXTURE) {
        int mode = (int)params[P_A_MODE + o * OSC_STRIDE];
        if (mode == OSC_LIVE) { snprintf(buf, n, v < 0.01f ? "off" : "1/%d", 1 + (int)(v * v * 31)); return; }
        if (mode == OSC_LOOP) { float s = loop_regrab_seconds(v); if (s == 0) snprintf(buf, n, "hold"); else snprintf(buf, n, "every %.2f s", s); return; }
        if (mode == OSC_WAVE) { float h = wave_scan_hz(v); if (h == 0) snprintf(buf, n, "hold"); else snprintf(buf, n, "%.2f Hz", h); return; }
        if (mode == OSC_PADS) { snprintf(buf, n, "%.0f%%", v * 100); return; }
        snprintf(buf, n, "%.1f grains", grain_density(v));
        return;
    }
    if (id == P_ENERGY) {
        if (fabsf(v) < 0.005f) snprintf(buf, n, "as they are");
        else snprintf(buf, n, "%+.0f%%", v * 100);
        return;
    }
    if (p->choices) {
        snprintf(buf, n, "%s", p->choices[(int)(v + 0.5f)]);
    } else if (!strcmp(p->unit, "station")) {
        snprintf(buf, n, v < 0 ? "-- off --" : "#%d", (int)v + 1);
    } else if (!strcmp(p->unit, "int")) {
        snprintf(buf, n, "%.0f", v);
    } else if (!strcmp(p->unit, "tone")) {
        if (fabsf(v) < 0.02f) snprintf(buf, n, "open");
        else {
            float hz = tone_cutoff(v);
            if (hz >= 1000) snprintf(buf, n, "%s %.1f kHz", v < 0 ? "dark" : "thin", hz / 1000);
            else snprintf(buf, n, "%s %.0f Hz", v < 0 ? "dark" : "thin", hz);
        }
    } else if (!strcmp(p->unit, "morph")) {
        if (v < 0.01f) snprintf(buf, n, "off");
        else snprintf(buf, n, "%.0f%% A / %.0f%% B", (1 - v) * 100, v * 100);
    } else if (!strcmp(p->unit, "pan")) {
        if (fabsf(v) < 0.01f) snprintf(buf, n, "centre");
        else snprintf(buf, n, "%s %.0f%%", v < 0 ? "left" : "right", fabsf(v) * 100);
    } else if (!strcmp(p->unit, "hz")) { /* an LFO rate; its Sync setting follows it */
        if ((int)params[id + 1] > 0) snprintf(buf, n, "(follows the tempo)");
        else snprintf(buf, n, v < 1 ? "%.2f Hz (%.1f s)" : "%.1f Hz", v, 1.0f / v);
    } else if (!strcmp(p->unit, "ms")) {
        snprintf(buf, n, v < 10 ? "%.1f ms" : "%.0f ms", v);
    } else if (!strcmp(p->unit, "limit")) { /* how hard the mix is pushed into the limiter, 0 .. +18 dB */
        if (v < 0.01f) snprintf(buf, n, "off");
        else snprintf(buf, n, "+%.1f dB", LIMIT_RANGE_DB * v);
    } else if (!strcmp(p->unit, "lvl")) { /* a fader: gain shown in dB */
        if (v < 0.001f) snprintf(buf, n, "off");
        else snprintf(buf, n, "%+.1f dB", 20.0f * log10f(v));
    } else if (!strcmp(p->unit, "dB")) {
        snprintf(buf, n, "%+.0f dB", v);
    } else if (!strcmp(p->unit, "st")) {
        snprintf(buf, n, "%+.0f st", v);
    } else if (!strcmp(p->unit, "bpm")) {
        snprintf(buf, n, "%.0f BPM", v);
    } else {
        snprintf(buf, n, "%.0f%%", v * 100);
    }
}

/* ================================================================== engine */

#define CAP_N (1 << 18)     /* live capture per voice (frames): 5.4 s @ 48 kHz */
#define SNAP_N (1 << 17)    /* grabbed loop / wavetable (frames): 2.73 s @ 48 kHz, so Size tops out at 2700 ms */
#define DLY_N (1 << 17)
#define LIM_N 256           /* look-ahead delay (frames) */
#define STUT_N (1 << 17)    /* stutter recording per voice (frames): 2.7 s @ 48 kHz, longer than any step */
#define REV_N 8192
#define REV_LINES 5
#define AP_N 1024
#define MAX_GRAINS 24
#define WIN_N 1024
#define VAD_HIST 50
#define TAP_LEN 2048
#define BLOCK 16
#define GRAIN_SPREAD_S 0.6f
#define BANDS 34            /* most vocoder bands */

typedef struct { float ic1, ic2; } Svf;
typedef struct { float a1, a2, a3; } SvfCoef;

/* a pad being played: by a voice on PADS, or by hand. A pad that starts, ends early or is swapped for another leaves
 * a step in the sound; `step` is that step, faded away over a few ms, so none of them clicks */
typedef struct {
    int pad, rev, jump;   /* pad -1: none; jump: work the step out at the next sample */
    double pos;
    float step[2], last[2];
} PadPlay;

#define STRINGS 6
#define STR_N 2048

typedef struct {
    double pos, rate;
    int len, age;
    float wpos, wstep;    /* place in the fade window, and its step per sample (no division per sample) */
    float gl, gr;
} Grain;

/* voice sense: speech vs music from low-energy-frame ratio and zero-crossing spread */
typedef struct {
    int flen, fcount, zc;
    float acc, prev;
    float e[VAD_HIST], z[VAD_HIST];
    int hidx, filled;
    float speech;
    int state;
} Vad;

/* stutter: a sound is recorded; on a step the stutter rhythm marks, its first slice repeats (ratchets) */
typedef struct {
    float *buf;
    unsigned w, mark;
    int n, rev, idx, mode;
    float seg, t, flash;
    /* the ratchet now playing: where it reads from, how fast, which way, and whether it is dropped */
    int k, k_mute, k_rev, pitch_dir;
    float k_off, k_rate;
    /* SCATTER: a latched sample */
    float *latch;
    int latch_len, latched;
    int tail;             /* samples left of the fade back in after a stutter step */
} Stut;

/* a rhythm: where its gate is, how open it is, and its stutter */
typedef struct {
    long step_abs;        /* the step now playing, counted from the downbeat (-1: start again) */
    int idx, hit;         /* that step within the pattern, and whether it is a pulse */
    float flash;          /* 1 on a pulse, fading (display) */
    float gate;           /* how open, smoothed */
    /* the step's own (its locks; steps set by hand): how loud, how long (0: as set), its pitch as a ratio, its pad (0: none) */
    float lvl, len, pitch;
    int pad;
    Stut st;
} Rhythm;

typedef struct {
    float *cap;           /* stereo ring of the (focus-filtered) live stream */
    unsigned cap_w;
    float *snap[2];       /* double-buffered grabs (stereo) */
    int snap_len[2];
    int cur;
    float morph, morph_step;
    double phase;
    int bounce;           /* DIR_BOTH: playing the loop backwards this time round */
    float timer;
    int want_grab, last_mode;
    int snap_silent;      /* the last grab caught silence (stream not started yet): try again soon */
    Grain grains[MAX_GRAINS];
    float grain_timer;
    float hold[2], dec_ph;
    float out[2];
    float focus_gain;
    /* FREEZE: the capture stops taking the stream in, so LOOP, WAVE and GRAIN play on what they hold; a LIVE voice
     * loops the last bar it heard (frz_len frames ending at frz_w), crossfading in and out over 10 ms (frz_x) */
    int frozen, frz_len;
    unsigned frz_w;
    long frz_pos;
    float frz_x;
    Hold *moment;         /* FREEZE AS THIS MOMENT: the capture takes the held sound in place of the stream */
    float moment_x;         /* how far it has taken over, 0 .. 1 */
    PadPlay pp;
    int pad_at;           /* the pad it played last: the next one comes after it */
    Vad vad;
    double osc_ph;        /* secondary oscillator */
    float talk_hp, talk_lp, talk_env, talk_peak; /* converse: how much this voice is talking right now */
    float duck;           /* converse gain */
    float level;          /* display follower */
} Osc;

struct Synth {
    float fs;
    float p[P_COUNT];          /* the values the engine plays: the player's, plus what the LFOs add */
    float u[P_COUNT];          /* the player's values */
    /* a scene scheduled by synth_schedule: begun at the 16th sch_at, gliding over sch_len 16ths */
    int sch_state;             /* 0 none, 1 waiting for sch_at, 2 gliding */
    double sch_at, sch_len;
    float sch_from[P_COUNT], sch_to[P_COUNT];
    unsigned char sch_mask[P_COUNT];
    SqLane steps[SEQ_COUNT];   /* the rhythms' steps set by hand (own), else unused */
    SqLane sch_steps[SEQ_COUNT];
    int sch_has_steps;
    Osc osc[2];
    unsigned rng;

    int notes[8], n_notes, last_note;
    float pitch;

    double beat_pos, clock_rate;
    int running;               /* the transport as asked for (start / stop) */
    int clock_on;              /* the clock moves: on while running, and while a stop fades out */
    float run_gain;            /* the start / stop fade on the whole output, 0 .. 1 */

    Svf filt[2], filt_hp[2];   /* the filter: a high-pass into a low-pass, per channel */
    /* cross-modulation filterbank (vocode and morph) */
    SvfCoef bank_c[BANDS];
    Svf bank_a[BANDS], bank_b[BANDS];
    float env_a[BANDS], env_b[BANDS];
    int nbands;
    /* shaping state: bass / treble split, crush hold */
    float lo_lp[2], hi_lp[2], crush_hold[2], crush_ph;
    float *str;                /* the strings: STRINGS delay lines of STR_N */
    unsigned str_w;
    float str_len[STRINGS], str_lp[STRINGS], str_hp, str_x; /* str_x: the wet amount, glided; 0: they rest */
    Pad pad[PADS];
    PadPlay pad_hand;
    float pad_fall;            /* PadPlay.step's decay per sample */
    float *dly;
    unsigned dly_w;
    float dly_time_s, dly_lp[2];
    float *rev[REV_LINES];
    unsigned rev_w;
    float rev_lp[REV_LINES];
    float *ap[4];
    unsigned ap_w;
    double rev_mod;

    float lev_env, lev_gain;   /* output leveller */
    int floor_holder;          /* converse: voice with the floor */
    float floor_quiet;         /* seconds the holder has been quiet */
    float s_lvl[2], s_vol;
    float s_fx[4];             /* smoothed effect return levels: cross, shape, echo, space */
    float meter[MIX_COUNT], meter_fall;
    /* output: DC blocker, then a look-ahead limiter (the signal is delayed LIM_LA samples so the gain can ease down
     * before a peak arrives, rather than bending the waveform) */
    float dc_x[2], dc_y[2];
    float *lim_dly;
    unsigned lim_w;
    int lim_la, lim_cnt;
    float lim_hold, lim_g, lim_pre, lim_att;
    Rhythm rh[3];              /* voice A, voice B and the cross stage (SEQ_X) */
    /* LFOs: two per voice */
    double lfo_ph[2][2];
    float lfo_val[2][2], lfo_from[2][2], lfo_to[2][2];
    int lfo_moded[P_COUNT];    /* ids the LFOs changed last block, to put back */
    int n_moded;
    volatile float hand_set[HAND_COUNT]; /* played by hand (the app's right stick): -1..1, 0 lets go */
    float hand[HAND_COUNT];              /* the same, glided so a flick doesn't click */
    float follow_in[FOLLOWERS];          /* the followers' input levels this block (synth_set_follow), 0..1 */
    float follow[FOLLOWERS];             /* the same, followed at each one's SPEED */
    double drift_t;                      /* DRIFT's wobble: seconds it has run */
    float drift_w[2];                    /* its pitch wobble per voice, -1..1 */
    unsigned lfo_rng;
    float flash_fall;          /* per-block decay of the rhythm flashes */
    float gate_k;              /* gate smoothing per sample: ~2 ms, so no gate change clicks */
    volatile int clean_req;    /* synth_clean asked for: fade out, reset, fade back in */
    int clean_fading;
    float clean_gain;
    float *stem[3];            /* synth_set_stems: voice A, voice B and the cross-modulation, or NULL */
    unsigned leave;            /* synth_set_leave: those out of the mix, bits 0-2 */
    float win[WIN_N + 1];
    float tap[TAP_COUNT][TAP_LEN];
    unsigned tap_w;
};

static inline float fast_tanh(float x)
{
    if (x > 3.0f) return 1.0f;
    if (x < -3.0f) return -1.0f;
    float x2 = x * x;
    return x * (27.0f + x2) / (27.0f + 9.0f * x2);
}

static inline float db2lin(float db) { return powf(10.0f, db / 20.0f); }

static inline float soft_clip(float x)
{
    const float knee = 0.95f;
    float a = fabsf(x);
    if (a <= knee) return x;
    float y = knee + (1.0f - knee) * fast_tanh((a - knee) / (1.0f - knee));
    return x < 0 ? -y : y;
}

static float rnd01(Synth *s)
{
    s->rng = s->rng * 1664525u + 1013904223u;
    return (float)(s->rng >> 8) / 16777216.0f;
}

/* vocoder / morph filterbank: n bands from 120 Hz to 7 kHz, narrower as there are more of them */
static void bank_setup(Synth *s, int n)
{
    float q = 0.45f * n;
    for (int b = 0; b < n; b++) {
        float fc = 120.0f * powf(7000.0f / 120.0f, (float)b / (n - 1));
        if (fc > s->fs * 0.45f) fc = s->fs * 0.45f;
        float g = tanf((float)M_PI * fc / s->fs), k = 1.0f / q;
        s->bank_c[b].a1 = 1.0f / (1.0f + g * (g + k));
        s->bank_c[b].a2 = g * s->bank_c[b].a1;
        s->bank_c[b].a3 = g * s->bank_c[b].a2;
    }
    memset(s->bank_a, 0, sizeof s->bank_a);
    memset(s->bank_b, 0, sizeof s->bank_b);
    s->nbands = n;
}

Synth *synth_create(int sample_rate)
{
    Synth *s = calloc(1, sizeof(Synth));
    if (!s) return NULL;
    s->fs = (float)sample_rate;
    s->dly = calloc(DLY_N * 2, sizeof(float));
    s->str = calloc(STRINGS * STR_N, sizeof(float));
    int ok = s->dly && s->str;
    for (int i = 0; i < REV_LINES; i++) ok = ok && (s->rev[i] = calloc(REV_N, sizeof(float)));
    for (int i = 0; i < 4; i++) ok = ok && (s->ap[i] = calloc(AP_N, sizeof(float)));
    ok = ok && (s->lim_dly = calloc(LIM_N * 2, sizeof(float)));
    for (int o = 0; o < 2; o++) {
        Osc *os = &s->osc[o];
        os->cap = calloc(CAP_N * 2, sizeof(float));
        os->snap[0] = calloc(SNAP_N * 2, sizeof(float));
        os->snap[1] = calloc(SNAP_N * 2, sizeof(float));
        os->moment = hold_create();
        os->pp.pad = -1;
        os->last_mode = -1;
        os->focus_gain = 1;
        os->duck = 1;
        os->vad.flen = sample_rate / 50; /* 20 ms frames */
        os->vad.speech = 0.5f;
        ok = ok && os->cap && os->snap[0] && os->snap[1] && os->moment;
    }
    for (int v = 0; v < 3; v++) {
        Rhythm *r = &s->rh[v];
        r->step_abs = -1;
        r->gate = r->lvl = r->pitch = 1;
        r->st.buf = calloc(STUT_N * 2, sizeof(float));
        r->st.latch = calloc(STUT_N, sizeof(float)); /* STUT_N / 2 stereo frames */
        ok = ok && r->st.buf && r->st.latch;
    }
    if (!ok) { synth_destroy(s); return NULL; }
    for (int i = 0; i < P_COUNT; i++) s->p[i] = s->u[i] = param_info[i].def;
    for (int i = 0; i <= WIN_N; i++) { float w = sinf((float)M_PI * i / WIN_N); s->win[i] = w * w; }
    s->rng = 0x5eed5u;
    s->last_note = 60;
    s->pitch = 60;
    s->clock_rate = 1.0;
    s->running = s->clock_on = 1;
    s->run_gain = 1.0f;
    s->lev_gain = 1.0f;
    s->lev_env = 0.04f;
    s->s_vol = 1.0f;
    for (int i = 0; i < 4; i++) s->s_fx[i] = 1.0f;
    s->meter_fall = expf(-1.0f / (0.3f * s->fs));
    s->lim_la = (int)(0.0015f * s->fs); /* 1.5 ms look-ahead */
    if (s->lim_la > LIM_N - 1) s->lim_la = LIM_N - 1;
    s->lim_att = 1.0f - expf(-5.0f / s->lim_la); /* reaches the needed gain within the look-ahead */
    s->lim_g = 1;
    s->lim_pre = 1;
    s->flash_fall = expf(-BLOCK / (0.15f * s->fs));
    s->gate_k = 1.0f - expf(-1.0f / (0.002f * s->fs));
    s->pad_hand.pad = -1;
    s->pad_fall = expf(-1.0f / (0.0015f * s->fs));
    s->clean_gain = 1;
    s->dly_time_s = 0.3f * s->fs;
    bank_setup(s, 13);
    return s;
}

void synth_destroy(Synth *s)
{
    if (!s) return;
    for (int o = 0; o < 2; o++) {
        free(s->osc[o].cap);
        free(s->osc[o].snap[0]);
        free(s->osc[o].snap[1]);
        hold_free(s->osc[o].moment);
    }
    for (int i = 0; i < PADS; i++) free(s->pad[i].x);
    free(s->str);
    for (int i = 0; i < REV_LINES; i++) free(s->rev[i]);
    for (int i = 0; i < 4; i++) free(s->ap[i]);
    free(s->dly);
    free(s->lim_dly);
    for (int v = 0; v < 3; v++) {
        free(s->rh[v].st.buf);
        free(s->rh[v].st.latch);
    }
    free(s);
}

void synth_set_stems(Synth *s, float *a, float *b, float *x) { s->stem[0] = a, s->stem[1] = b, s->stem[2] = x; }
void synth_set_leave(Synth *s, unsigned mask) { s->leave = mask; }
void synth_set_param(Synth *s, int id, float v) { s->p[id] = s->u[id] = param_clamp(id, v); }

void synth_schedule(Synth *s, double at, const float *to, const unsigned char *mask, double glide)
{
    for (int i = 0; i < P_COUNT; i++) s->sch_to[i] = param_clamp(i, to[i]), s->sch_mask[i] = mask[i];
    s->sch_at = at, s->sch_len = glide > 0 ? glide : 0;
    s->sch_has_steps = 0;
    s->sch_state = 1;
}
void synth_schedule_steps(Synth *s, const SqLane *six)
{
    memcpy(s->sch_steps, six, sizeof s->sch_steps);
    s->sch_has_steps = 1;
}
void synth_schedule_cancel(Synth *s) { s->sch_state = s->sch_has_steps = 0; }
int synth_scheduled(const Synth *s) { return s->sch_state; }

/* the scheduled scene, once a block: whole numbers and choices switch where it begins, the rest glide */
float param_lerp(int id, float a, float b, float t)
{
    return param_info[id].log && a > 0 && b > 0 ? a * powf(b / a, t) : a + (b - a) * t;
}

static void schedule_tick(Synth *s)
{
    if (!s->sch_state) return;
    double pos = s->beat_pos * 4.0;
    if (s->sch_state == 1) {
        if (s->clock_on && pos < s->sch_at) return;
        s->sch_at = pos;
        if (s->sch_has_steps) memcpy(s->steps, s->sch_steps, sizeof s->steps), s->sch_has_steps = 0;
        for (int i = 0; i < P_COUNT; i++) {
            if (!s->sch_mask[i]) continue;
            s->sch_from[i] = s->u[i];
            const ParamInfo *pi = &param_info[i];
            if (s->sch_len <= 0 || pi->choices || !strcmp(pi->unit, "int") || !strcmp(pi->unit, "station"))
                s->u[i] = s->sch_to[i], s->sch_mask[i] = 0;
        }
        s->sch_state = s->sch_len > 0 ? 2 : 0;
        if (!s->sch_state) return;
    }
    double t = s->clock_on ? (pos - s->sch_at) / s->sch_len : 1.0; /* stopped: the rest of the glide at once */
    if (t >= 1) t = 1, s->sch_state = 0;
    for (int i = 0; i < P_COUNT; i++)
        if (s->sch_mask[i]) s->u[i] = param_lerp(i, s->sch_from[i], s->sch_to[i], (float)t);
}
float synth_get_param(const Synth *s, int id) { return s->u[id]; }
const SqLane *synth_steps(const Synth *s, int q) { return &s->steps[q]; }
void synth_set_steps(Synth *s, int q, const SqLane *l) { s->steps[q] = *l; }
int synth_hit(const Synth *s, int q, int i)
{
    int n = (int)s->u[SEQ_PARAM(q, 1)];
    if (s->steps[q].own) return (int)(s->steps[q].on >> ((i % n + n) % n) & 1u);
    return euclid_hit(n, (int)s->u[SEQ_PARAM(q, 2)], (int)s->u[SEQ_PARAM(q, 3)], i);
}
int synth_hits(const Synth *s, int q)
{
    int k = 0;
    for (int i = 0; i < (int)s->u[SEQ_PARAM(q, 1)]; i++) k += synth_hit(s, q, i);
    return k;
}
float synth_rate_beats(int rate) { return rate_beats[rate]; }
const float *synth_params(const Synth *s) { return s->u; }
float synth_gate_value(const Synth *s, int o) { return s->rh[o].gate; }
float synth_speechness(const Synth *s, int o) { return s->osc[o].vad.speech; }
int synth_voice_state(const Synth *s, int o) { return s->osc[o].vad.state; }
float synth_osc_level(const Synth *s, int o) { return s->osc[o].level; }
int synth_seq_step(const Synth *s, int q) { return q >= SEQ_SA ? s->rh[q - SEQ_SA].st.idx : s->rh[q].idx; }
float synth_seq_flash(const Synth *s, int q) { return q >= SEQ_SA ? s->rh[q - SEQ_SA].st.flash : s->rh[q].flash; }
float synth_cross_gate(const Synth *s) { return s->rh[SEQ_X].gate; }
float synth_lfo_value(const Synth *s, int o, int k) { return s->lfo_val[o][k]; }
float synth_lfo_hz(const Synth *s, int o, int k)
{
    int sync = (int)s->u[LFO_PARAM(o, k, SYNC)];
    return sync > 0 ? (float)(s->u[P_BPM] / 60.0 / lfo_sync_beats[sync]) : s->u[LFO_PARAM(o, k, RATE)];
}

/* a random value in -1..1 for a clock-locked LFO's cycle: the same on every unit following the same clock */
static float lfo_cycle_random(long cycle, int o, int k)
{
    unsigned h = (unsigned)cycle * 2654435761u ^ (unsigned)(o * 2 + k + 1) * 40503u;
    h ^= h >> 15;
    h *= 2246822519u;
    h ^= h >> 13;
    return (float)(h >> 8) / 8388608.0f - 1.0f;
}
float synth_mix_meter(const Synth *s, int ch) { return ch >= 0 && ch < MIX_COUNT ? s->meter[ch] : 0; }
int synth_floor(const Synth *s) { return s->p[P_CONVERSE] > 0.01f ? s->floor_holder : -1; }

void synth_tap_read(const Synth *s, int tap, float *dst, int n)
{
    if (n > TAP_LEN) n = TAP_LEN;
    unsigned start = s->tap_w - (unsigned)n;
    for (int i = 0; i < n; i++) dst[i] = s->tap[tap][(start + i) & (TAP_LEN - 1)];
}

void synth_note_on(Synth *s, int note)
{
    for (int i = 0; i < s->n_notes; i++)
        if (s->notes[i] == note) return;
    if (s->n_notes < 8) s->notes[s->n_notes++] = note;
    s->last_note = note;
}

void synth_note_off(Synth *s, int note)
{
    int j = 0;
    for (int i = 0; i < s->n_notes; i++)
        if (s->notes[i] != note) s->notes[j++] = s->notes[i];
    s->n_notes = j;
    if (j > 0) s->last_note = s->notes[j - 1]; /* the pitch stays on the last note when keys are released */
}

void synth_clean(Synth *s) { s->clean_req = 1; }

/* the clean slate itself, applied by the audio thread while the output is faded out */
static void clean_now(Synth *s)
{
    static const int zero[] = {P_VOCODE, P_FM, P_RING, P_MORPH, P_CONVERSE, P_TONE, P_LOW, P_HIGH, P_DRIVE, P_FOLD,
                               P_CRUSH, P_STRINGS, P_ECHO, P_SPACE, P_LIMIT, P_X_GATE_ON, P_X_STUT_ON,
                               P_M_CHOP, P_M_DRIFT, P_M_DIRT, P_M_AIR, P_M_BLEND, P_F1_DEST, P_F2_DEST, P_DIAL, P_ENERGY, P_CROSS_MUTE};
    static const int voice_zero[] = {P_A_MODE, P_A_TUNE, P_A_TEXTURE, P_A_DIR, P_A_FOCUS, P_A_OSC, P_A_OSC_MIX,
                                     P_A_DRIVE, P_A_MUTE, P_A_FREEZE, P_A_GATE_ON, P_A_STUT_ON}; /* LIVE, FORWARD, ALL SOUND: all 0 */
    static const int unity[] = {P_CROSS_LEVEL, P_SHAPE_LEVEL, P_ECHO_LEVEL, P_SPACE_LEVEL, P_WIDTH};
    for (unsigned i = 0; i < sizeof zero / sizeof zero[0]; i++) synth_set_param(s, zero[i], 0);
    for (unsigned i = 0; i < sizeof unity / sizeof unity[0]; i++) synth_set_param(s, unity[i], 1);
    for (int o = 0; o < 2; o++) {
        for (unsigned i = 0; i < sizeof voice_zero / sizeof voice_zero[0]; i++)
            synth_set_param(s, voice_zero[i] + o * OSC_STRIDE, 0);
        synth_set_param(s, P_A_LEVEL + o * OSC_STRIDE, 1);
        for (int k = 0; k < 2; k++) synth_set_param(s, LFO_PARAM(o, k, DEPTH), 0); /* LFOs (and radio scan) off */
    }
    /* clear what the effects were still ringing with */
    memset(s->dly, 0, DLY_N * 2 * sizeof(float));
    for (int i = 0; i < REV_LINES; i++) memset(s->rev[i], 0, REV_N * sizeof(float));
    for (int i = 0; i < 4; i++) memset(s->ap[i], 0, AP_N * sizeof(float));
    s->str_x = 0; /* (they start from silence) */
    s->pad_hand.pad = -1;
    memset(s->rev_lp, 0, sizeof s->rev_lp);
    memset(s->dly_lp, 0, sizeof s->dly_lp);
    memset(s->filt, 0, sizeof s->filt);
    memset(s->filt_hp, 0, sizeof s->filt_hp);
    memset(s->lo_lp, 0, sizeof s->lo_lp);
    memset(s->hi_lp, 0, sizeof s->hi_lp);
    memset(s->bank_a, 0, sizeof s->bank_a);
    memset(s->bank_b, 0, sizeof s->bank_b);
    for (int v = 0; v < 3; v++) { s->rh[v].st.n = 0; s->rh[v].st.tail = 0; s->rh[v].st.latched = 0; }
}

void synth_grab(Synth *s, int osc)
{
    for (int o = 0; o < 2; o++)
        if (osc < 0 || osc == o) { s->osc[o].want_grab = 1; s->rh[o].st.latched = 0; } /* SCATTER latches anew */
    if (osc < 0) s->rh[SEQ_X].st.latched = 0;
}

void synth_tap_reset(Synth *s)
{
    s->beat_pos = 0;
    for (int v = 0; v < 3; v++) s->rh[v].step_abs = -1;
}

float synth_beat_phase(const Synth *s) { return (float)(s->beat_pos - floor(s->beat_pos)); }
double synth_position(const Synth *s) { return s->beat_pos * 4.0; }
void synth_set_position(Synth *s, double steps) { s->beat_pos = steps < 0 ? 0 : steps / 4.0; }
void synth_set_clock_rate(Synth *s, double r) { s->clock_rate = r < 0.9 ? 0.9 : r > 1.1 ? 1.1 : r; }
void synth_set_running(Synth *s, int on)
{
    s->running = on;
    if (on) s->clock_on = 1; /* a stop's fade-out ends the clock itself (synth_process) */
}
int synth_running(const Synth *s) { return s->running; }
float synth_fade_level(const Synth *s) { return s->run_gain; }
double synth_steps_per_frame(const Synth *s) { return s->clock_on ? s->p[P_BPM] / 15.0 / s->fs * s->clock_rate : 0.0; }

/* ------------------------------------------------------------------ dice */

static float rand_in(Synth *s, float lo, float hi, int lg)
{
    float r = rnd01(s);
    if (lg && lo > 0) return lo * powf(hi / lo, r);
    return lo + (hi - lo) * r;
}

/* the voice A field an id stands for: B's fields and the cross rhythm's map onto A's (others map to themselves) */
static int base_field(int id)
{
    if (id >= P_X_GATE_ON) return id - P_X_GATE_ON + P_A_GATE_ON;
    return osc_of(id) >= 0 ? osc_field(id) : id;
}

static void dice_range(int id, float *lo, float *hi)
{
    const ParamInfo *p = &param_info[id];
    *lo = p->min;
    *hi = p->max;
    int f = base_field(id);
    switch (f) {
    case P_A_TUNE: *lo = -12; *hi = 12; break;
    case P_A_MODE: *hi = OSC_GRAIN; break; /* (PADS is chosen by hand: the pads may be empty) */
    case P_A_SIZE: *lo = 2; *hi = 600; break;
    case P_A_LEVEL: *lo = 0.6f; *hi = 1; break;
    case P_A_PAN: *lo = -0.7f; *hi = 0.7f; break;
    case P_A_GATE_STEPS: case P_A_STUT_STEPS: *lo = 3; *hi = 16; break;
    case P_A_STUT_RATCHET: *lo = 2; *hi = 4; break;
    case P_A_STUT_CHANCE: *lo = 0.4f; *hi = 1; break;
    case P_A_ATTACK: *lo = 0; *hi = 0.5f; break;
    case P_A_RELEASE: *lo = 0; *hi = 0.6f; break;
    case P_A_RATE: *lo = 1; *hi = 11; break;
    case P_A_LENGTH: *lo = 0.2f; *hi = 1; break;
    case P_A_CHANCE: *lo = 0.5f; *hi = 1; break;
    case P_TONE: *lo = -0.7f; *hi = 0.5f; break;
    case P_RESO: *lo = 0; *hi = 0.7f; break;
    case P_FOLD: *lo = 0; *hi = 0.6f; break;
    case P_DRIVE: *lo = 0; *hi = 0.5f; break;
    case P_CRUSH: *lo = 0; *hi = 0.4f; break;
    case P_STRINGS: *lo = 0; *hi = 0.6f; break;
    case P_STR_RING: *lo = 300; *hi = 6000; break;
    case P_LOW: case P_HIGH: *lo = -6; *hi = 6; break;
    case P_WIDTH: *lo = 0.6f; *hi = 1.6f; break;
    case P_ECHO: *lo = 0; *hi = 0.5f; break;
    case P_SPACE: *lo = 0; *hi = 0.7f; break;
    case P_A_OSC_MIX: *lo = 0; *hi = 0.4f; break;
    case P_VOCODE_AMT: *lo = 0.4f; *hi = 1; break;
    case P_FM: *lo = 0; *hi = 0.35f; break;
    case P_RING: *lo = 0; *hi = 0.5f; break;
    case P_CONVERSE: *lo = 0.5f; *hi = 1; break;
    }
}

static int dice_excluded(int id)
{
    int o = osc_of(id);
    int f = o >= 0 ? osc_field(id) : id;
    return f == P_A_STATION || f == P_A_FOCUS || f == P_A_DRIVE || f == P_A_MUTE || f == P_A_FREEZE || f == P_A_FREEZE_AS || f == P_A_PAD || id == P_VOLUME || id == P_BPM || id == P_SYNC || id == P_FADE || id == P_HOP || id == P_SCAN_POOL || id == P_DIAL || id == P_ROOT ||
           (id >= P_OUTPUT && id <= P_MIDI_OUT_DIV) ||
           (id >= P_CROSS_LEVEL && id <= P_AUTO_LEVEL) || /* the effect returns stay where the player set them */
           id >= P_M_CHOP; /* and so do the macros and the followers */
}

static float dice01(void *ud) { return rnd01(ud); }

void synth_randomize(Synth *s, const int *ids, int n, float amount)
{
    for (int i = 0; i < n; i++) {
        int id = ids[i];
        if (dice_excluded(id)) continue;
        const ParamInfo *p = &param_info[id];
        float lo, hi;
        dice_range(id, &lo, &hi);
        float v = s->u[id];
        if (p->choices || !strcmp(p->unit, "int")) {
            if (amount < 0.5f) continue; /* gentle mutation leaves switches alone */
            v = floorf(rand_in(s, lo, hi + 0.999f, 0));
        } else if (amount >= 0.99f) {
            v = rand_in(s, lo, hi, p->log);
        } else {
            if (p->log && v > 0) v *= powf(hi / lo, (rnd01(s) * 2 - 1) * amount * 0.5f);
            else v += (hi - lo) * (rnd01(s) * 2 - 1) * amount * 0.5f;
            if (v < lo) v = lo;
            if (v > hi) v = hi;
        }
        s->u[id] = param_clamp(id, v);
    }
    for (int k = 0; k < n; k++) /* a rhythm on steps of its own: they are rolled (a nudge: now and then one of them) */
        for (int q = 0; q < SEQ_COUNT; q++) {
            if (ids[k] != SEQ_PARAM(q, 1) || !s->steps[q].own) continue;
            SqLane l = s->steps[q];
            l.len = (uint8_t)s->u[ids[k]];
            if (amount >= 1.0f) sq_dice(&l, dice01, s);
            else if (rnd01(s) < 0.25f) { int i = (int)(rnd01(s) * l.len) % l.len; sq_set(&l, i, !sq_hit(&l, i)); }
            if (sq_hits(&l)) s->steps[q] = l;
        }
    for (int q = 0; q < SEQ_COUNT; q++) { /* keep pulses <= steps and rotation inside the pattern */
        float *st = &s->u[SEQ_PARAM(q, 1)];
        if (st[1] > st[0]) st[1] = floorf(1 + rnd01(s) * (st[0] - 1));
        if (st[2] >= st[0]) st[2] = floorf(rnd01(s) * st[0]);
    }
    memcpy(s->p, s->u, sizeof s->p);
}

void synth_dice(Synth *s, int which)
{
    int ids[P_COUNT], n = 0;
    for (int i = 0; i < P_COUNT; i++) {
        int pg = param_info[i].page;
        int f = base_field(i);
        int rhythm = f >= P_A_GATE_ON && f <= P_A_STUT_CHANCE &&
                     !(i >= P_X_GATE_ON && (f == P_A_GATE_ON || f == P_A_STUT_ON)); /* the cross on/offs stay */
        if (which == DICE_SOUND && (pg == PAGE_VOICES || pg == PAGE_ENGINE || pg == PAGE_MIX)) ids[n++] = i;
        if (which == DICE_RHYTHM && rhythm) ids[n++] = i;
        if (which == DICE_MUTATE && !param_info[i].choices) ids[n++] = i;
    }
    synth_randomize(s, ids, n, which == DICE_MUTATE ? 0.12f : 1.0f);
    if (which == DICE_SOUND) {
        static const float lo[] = {50, 80, 1, 15}, hi[] = {500, 1500, 25, 350};
        static const float tunes[] = {-12, -7, -5, 0, 0, 0, 5, 7, 12};
        for (int o = 0; o < 2; o++) {
            int m = (int)s->u[P_A_MODE + o * OSC_STRIDE];
            s->u[P_A_SIZE + o * OSC_STRIDE] = rand_in(s, lo[m], hi[m], 1);
            s->u[P_A_TUNE + o * OSC_STRIDE] = tunes[(int)(rnd01(s) * 9) % 9];
            if (m == OSC_LIVE && rnd01(s) < 0.7f) s->u[P_A_TEXTURE + o * OSC_STRIDE] = 0;
            if (rnd01(s) < 0.7f) s->u[P_A_DIR + o * OSC_STRIDE] = DIR_FORWARD; /* reversing stays occasional */
        }
        if (rnd01(s) < 0.4f) s->u[P_TONE] = 0;
        if (rnd01(s) < 0.5f) s->u[P_FOLD] = 0;
        for (int o = 0; o < 2; o++)
            if (rnd01(s) < 0.65f) s->u[P_A_OSC + o * OSC_STRIDE] = 0; /* oscillators stay occasional */
        if (rnd01(s) < 0.6f) s->u[P_VOCODE] = VOC_OFF;
        if (rnd01(s) < 0.6f) s->u[P_FM] = 0;
        if (rnd01(s) < 0.6f) s->u[P_RING] = 0;
        if (rnd01(s) < 0.6f) s->u[P_MORPH] = 0;
        if (rnd01(s) < 0.7f) s->u[P_CONVERSE] = 0;
    }
    if (which == DICE_RHYTHM) {
        for (int o = 0; o < 2; o++) {
            s->u[RHYTHM_P(o, GATE_ON)] = rnd01(s) < 0.85f ? 1 : 0;
            s->u[RHYTHM_P(o, STUT_ON)] = rnd01(s) < 0.4f ? 1 : 0; /* stutters stay occasional */
        }
        for (int v = 0; v <= SEQ_X; v++) /* a few ratcheted steps, not most of them */
            if (s->u[RHYTHM_P(v, STUT_PULSES)] > 3) s->u[RHYTHM_P(v, STUT_PULSES)] = 1 + floorf(rnd01(s) * 3);
    }
    if (which == DICE_SOUND) {
        if (rnd01(s) < 0.6f) s->u[P_DRIVE] = 0;
        if (rnd01(s) < 0.7f) s->u[P_CRUSH] = 0;
        if (rnd01(s) < 0.7f) s->u[P_STRINGS] = 0;
    }
    memcpy(s->p, s->u, sizeof s->p);
}

/* ------------------------------------------------------------------ voice engines */

static inline float cap_get(const Osc *o, long back, int c)
{
    unsigned i = (o->cap_w - 1u - (unsigned)back) & (CAP_N - 1);
    return o->cap[i * 2 + c];
}

/* Grab the latest `len` frames, bake a crossfade into the seam so it loops cleanly, optionally normalise. */
static void osc_grab(Osc *o, int len, int normalise)
{
    if (len < 8) len = 8;
    if (len > SNAP_N) len = SNAP_N;
    if (o->morph > 0) { o->cur = !o->cur; o->morph = 0; }
    int dst = !o->cur;
    float *sn = o->snap[dst];
    int xf = len / 4;
    if (xf > 2048) xf = 2048;
    double sum[2] = {0, 0};
    float loudest = 0;
    for (int i = 0; i < len; i++) {
        long b0 = (long)len - 1 - i;
        for (int c = 0; c < 2; c++) {
            float v = cap_get(o, b0, c);
            if (i >= len - xf) {
                float t = (float)(i - (len - xf)) / xf;
                v = (1 - t) * v + t * cap_get(o, b0 + len, c);
            }
            sn[i * 2 + c] = v;
            sum[c] += v;
            if (fabsf(v) > loudest) loudest = fabsf(v);
        }
    }
    o->snap_silent = loudest < 0.002f;
    if (normalise) {
        float peak = 0;
        for (int c = 0; c < 2; c++) {
            float mean = (float)(sum[c] / len);
            for (int i = 0; i < len; i++) {
                sn[i * 2 + c] -= mean;
                float a = fabsf(sn[i * 2 + c]);
                if (a > peak) peak = a;
            }
        }
        float g = peak > 1e-4f ? 0.7f / peak : 0;
        if (g > 12) g = 12;
        for (int i = 0; i < len * 2; i++) sn[i] *= g;
    }
    o->snap_len[dst] = len;
    o->morph = 0.000001f;
}

static inline float snap_read(const Osc *o, int which, double phase, int c)
{
    int len = o->snap_len[which];
    if (len <= 0) return 0;
    double x = phase * len;
    int i0 = (int)x;
    float fr = (float)(x - i0);
    if (i0 >= len) i0 -= len;
    int im = i0 == 0 ? len - 1 : i0 - 1, i1 = i0 + 1 == len ? 0 : i0 + 1, i2 = i1 + 1 == len ? 0 : i1 + 1;
    const float *sn = o->snap[which];
    return hermite(sn[im * 2 + c], sn[i0 * 2 + c], sn[i1 * 2 + c], sn[i2 * 2 + c], fr);
}

/* a LIVE voice's frozen bar: frz_len frames ending where the capture stopped, looped, its seam crossfaded with what
 * came just before the bar (as osc_grab bakes a loop) */
static void frozen_read(Osc *o, float *l, float *r)
{
    int len = o->frz_len, xf = len / 8 < 480 ? len / 8 : 480;
    unsigned i = (o->frz_w - (unsigned)(len - o->frz_pos)) & (CAP_N - 1);
    float a = o->cap[i * 2], b = o->cap[i * 2 + 1];
    if (o->frz_pos >= len - xf) {
        float t = (float)(o->frz_pos - (len - xf)) / xf;
        unsigned j = (i - (unsigned)len) & (CAP_N - 1);
        a += t * (o->cap[j * 2] - a), b += t * (o->cap[j * 2 + 1] - b);
    }
    *l = a, *r = b;
    if (++o->frz_pos >= len) o->frz_pos = 0;
}

static void osc_control(Synth *s, int idx, int n)
{
    Osc *o = &s->osc[idx];
    const float *p = s->p + idx * OSC_STRIDE;
    int mode = (int)p[P_A_MODE];
    float tex = p[P_A_TEXTURE];
    int fz = (int)p[P_A_FREEZE] ? 1 + (int)p[P_A_FREEZE_AS] : 0; /* 1: the last bar, 2: this moment */
    if (fz == 2 && o->frozen != 2) {
        hold_take(o->moment, o->cap, o->cap_w, CAP_N - 1);
        o->frozen = 2;
    } else if (fz == 1 && o->frozen != 1) { /* the last bar at the tempo, from a quarter of a second to 5 s */
        float bar = 240.0f / (s->p[P_BPM] > 1 ? s->p[P_BPM] : 1) * s->fs;
        o->frz_len = (int)(bar < 0.25f * s->fs ? 0.25f * s->fs : bar > 5.0f * s->fs ? 5.0f * s->fs : bar);
        o->frz_w = o->cap_w, o->frz_pos = 0, o->frozen = 1;
    } else if (!fz) {
        o->frozen = 0;
    }
    if (mode != o->last_mode) { o->want_grab = 1; o->last_mode = mode; }
    if (mode == OSC_LOOP || mode == OSC_WAVE) {
        float interval = mode == OSC_LOOP ? loop_regrab_seconds(tex) : (wave_scan_hz(tex) > 0 ? 1.0f / wave_scan_hz(tex) : 0);
        if ((interval > 0 || o->snap_silent) && o->frozen != 1) {
            o->timer -= n / s->fs;
            if (o->timer <= 0) o->want_grab = 1;
        }
        if (o->want_grab) {
            osc_grab(o, (int)(p[P_A_SIZE] * 0.001f * s->fs), mode == OSC_WAVE);
            o->want_grab = 0;
            o->timer = interval > 0 ? interval : 1e9f;
            if (o->snap_silent && o->timer > 0.5f) o->timer = 0.5f; /* caught silence: look again shortly */
            float mt = mode == OSC_LOOP ? 0.015f : (interval > 0 ? interval : 0.02f);
            if (mt < 0.005f) mt = 0.005f;
            o->morph_step = 1.0f / (mt * s->fs);
        }
    } else {
        o->want_grab = 0;
    }
}

/* ------------------------------------------------------------------ the pads */

static void pad_start(PadPlay *pp, int pad, int rev) { pp->pad = pad, pp->rev = rev, pp->pos = 0, pp->jump = 1; }

/* the next sample of a pad (at most `most` frames of it), and whether there is more */
static int pad_next(const Synth *s, PadPlay *pp, float ratio, int most, float *out)
{
    float v[2] = {0, 0};
    if (pp->pad >= 0) {
        const Pad *p = &s->pad[pp->pad];
        int len = p->len < most ? p->len : most, cut = len < p->len; /* cut short: it fades out over its last 5 ms */
        if (pp->pos >= len) pp->pad = -1, pp->jump = 1;
        else {
            double at = pp->rev ? len - 1 - pp->pos : pp->pos;
            if (at < 0) at = 0;
            int i = (int)at;
            float f = (float)(at - i), left = (float)(len - pp->pos), g = 1;
            if (cut && left < 0.005f * s->fs) g = left / (0.005f * s->fs);
            const float *x = p->x;
            int a = i > 0 ? i - 1 : 0, b = i + 1 < p->len ? i + 1 : i, c = i + 2 < p->len ? i + 2 : b;
            for (int k = 0; k < 2; k++) v[k] = g * hermite(x[a * 2 + k], x[i * 2 + k], x[b * 2 + k], x[c * 2 + k], f);
            pp->pos += ratio;
        }
    }
    for (int k = 0; k < 2; k++) {
        pp->step[k] = pp->jump ? pp->last[k] - v[k] : pp->step[k] * s->pad_fall;
        if (fabsf(pp->step[k]) < 1e-6f) pp->step[k] = 0;
        out[k] = pp->last[k] = v[k] + pp->step[k];
    }
    pp->jump = 0;
    return pp->pad >= 0;
}

/* a voice on PADS goes to its next pad: the one it is set to, or the next with something in it (Wander: now and then
 * any of them); want: 1 + the pad its step asks for, 0 none */
static void pad_advance(Synth *s, int idx, int want)
{
    const float *p = s->p + idx * OSC_STRIDE;
    PadPlay *pp = &s->osc[idx].pp;
    int sel = (int)p[P_A_PAD], next = -1, dir = (int)p[P_A_DIR];
    if (want > 0 && s->pad[want - 1].len) next = want - 1;
    else if (sel > 0) next = s->pad[sel - 1].len ? sel - 1 : -1;
    else {
        int from = s->osc[idx].pad_at, full[PADS], n = 0;
        for (int k = 1; k <= PADS; k++) { /* those with something in them, the next one first */
            int i = (from + k) % PADS;
            if (s->pad[i].len) full[n++] = i;
        }
        if (n) next = full[n > 1 && rnd01(s) < p[P_A_TEXTURE] ? (int)(rnd01(s) * n) % n : 0];
    }
    s->osc[idx].bounce = !s->osc[idx].bounce; /* BOTH: every other one backwards */
    if (next >= 0) {
        s->osc[idx].pad_at = next;
        pad_start(pp, next, dir == DIR_REVERSE || (dir == DIR_BOTH && s->osc[idx].bounce));
    }
}

void synth_pad_swap(Synth *s, int i, Pad *p)
{
    Pad was = s->pad[i];
    s->pad[i] = *p, *p = was;
    PadPlay *pp[3] = {&s->osc[0].pp, &s->osc[1].pp, &s->pad_hand};
    for (int k = 0; k < 3; k++)
        if (pp[k]->pad == i) pp[k]->jump = 1; /* (past the new one's end: pad_next lets it go) */
}
const Pad *synth_pad(const Synth *s, int i) { return &s->pad[i]; }
void synth_pad_play(Synth *s, int i) { if (s->pad[i].len) pad_start(&s->pad_hand, i, 0); }
int synth_pad_playing(const Synth *s, int who, float *place)
{
    const PadPlay *pp = who == 2 ? &s->pad_hand : &s->osc[who].pp;
    int i = pp->pad;
    if (i < 0 || (who < 2 && (int)s->u[P_A_MODE + who * OSC_STRIDE] != OSC_PADS)) return -1;
    if (place) {
        float at = s->pad[i].len ? (float)(pp->pos / s->pad[i].len) : 0;
        *place = at > 1 ? 1 : pp->rev ? 1 - at : at;
    }
    return i;
}

/* 0.7 s less than the capture holds: what the audio thread can write over while this is being read */
int synth_heard_max(const Synth *s) { return CAP_N - (int)(0.7f * s->fs); }
void synth_heard(const Synth *s, int osc, float *dst, int n)
{
    const Osc *o = &s->osc[osc];
    if (n > synth_heard_max(s)) n = synth_heard_max(s);
    unsigned from = (o->cap_w - (unsigned)n) & (CAP_N - 1);
    int first = CAP_N - (int)from < n ? CAP_N - (int)from : n;
    memcpy(dst, o->cap + from * 2, (size_t)first * 2 * sizeof(float));
    memcpy(dst + first * 2, o->cap, (size_t)(n - first) * 2 * sizeof(float));
}
int synth_slice(const Synth *s, int osc, float *dst, int max)
{
    const Osc *o = &s->osc[osc];
    int k = o->morph > 0 ? !o->cur : o->cur, n = o->snap_len[k] < max ? o->snap_len[k] : max;
    if (n > 0) memcpy(dst, o->snap[k], (size_t)n * 2 * sizeof(float));
    return n;
}

/* polyBLEP correction for the oscillator's saw and square */
static inline float blep(double t, double dt)
{
    if (t < dt) { t /= dt; return (float)(t + t - t * t - 1.0); }
    if (t > 1.0 - dt) { t = (t - 1.0) / dt; return (float)(t * t + t + t + 1.0); }
    return 0;
}

static void osc_tick(Synth *s, int idx, float ratio, float freq)
{
    Osc *o = &s->osc[idx];
    const float *p = s->p + idx * OSC_STRIDE;
    switch ((int)p[P_A_MODE]) {
    case OSC_LIVE: {
        float l = cap_get(o, 0, 0) * o->focus_gain, r = cap_get(o, 0, 1) * o->focus_gain;
        float fx_to = o->frozen == 1 ? 1.0f : 0.0f;
        if (o->frz_x != fx_to) { /* into or out of the frozen bar, over 10 ms */
            float d = 100.0f / s->fs;
            o->frz_x = o->frz_x < fx_to ? fminf(o->frz_x + d, fx_to) : fmaxf(o->frz_x - d, fx_to);
        }
        if (o->frz_x > 0 && o->frz_len > 0) {
            float fl, fr;
            frozen_read(o, &fl, &fr);
            l += o->frz_x * (fl - l), r += o->frz_x * (fr - r);
        }
        float tex = p[P_A_TEXTURE];
        if (tex > 0.01f) { /* sample-rate crush */
            o->dec_ph += 1.0f;
            if (o->dec_ph >= 1.0f + tex * tex * 31.0f) { o->dec_ph = 0; o->hold[0] = l; o->hold[1] = r; }
            l = o->hold[0];
            r = o->hold[1];
        }
        o->out[0] = l;
        o->out[1] = r;
        break;
    }
    case OSC_LOOP:
    case OSC_WAVE: {
        int a = o->cur, b = !o->cur;
        int len = o->snap_len[a] > 0 ? o->snap_len[a] : o->snap_len[b];
        if (len <= 0) { o->out[0] = o->out[1] = 0; break; }
        int dir = (int)p[P_A_DIR];
        double rp = dir == DIR_REVERSE || (dir == DIR_BOTH && o->bounce) ? 1.0 - o->phase : o->phase;
        if (rp >= 1.0) rp = 0.999999;
        for (int c = 0; c < 2; c++) {
            float v = snap_read(o, a, rp, c);
            if (o->morph > 0) v += o->morph * (snap_read(o, b, rp, c) - v);
            o->out[c] = v;
        }
        double inc = (int)p[P_A_MODE] == OSC_LOOP ? ratio / (double)len : freq / s->fs;
        if (inc > 0.5) inc = 0.5;
        o->phase += inc;
        if (o->phase >= 1.0) { o->phase -= floor(o->phase); o->bounce = !o->bounce; }
        if (o->morph > 0) {
            o->morph += o->morph_step;
            if (o->morph >= 1.0f) { o->morph = 0; o->cur = b; }
        }
        break;
    }
    case OSC_GRAIN: {
        int glen = (int)(p[P_A_SIZE] * 0.001f * s->fs);
        if (glen < 32) glen = 32;
        if (glen > CAP_N / 8) glen = CAP_N / 8;
        float dens = grain_density(p[P_A_TEXTURE]);
        o->grain_timer -= 1.0f;
        if (o->grain_timer <= 0) {
            o->grain_timer += glen / dens;
            for (int g = 0; g < MAX_GRAINS; g++) {
                Grain *gr = &o->grains[g];
                if (gr->len) continue;
                int gdir = (int)p[P_A_DIR];
                int rev = gdir == DIR_REVERSE || (gdir == DIR_BOTH && rnd01(s) < 0.5f);
                double back = rnd01(s) * GRAIN_SPREAD_S * s->fs;
                if (rev) { /* start just behind the newest audio and read backwards, away from it */
                    gr->pos = (double)o->cap_w - 4 - back;
                    gr->rate = -ratio;
                } else {
                    double lead = glen * (ratio > 1 ? ratio : 1) + 4;
                    gr->pos = (double)o->cap_w - lead - back;
                    gr->rate = ratio;
                }
                gr->len = glen;
                gr->age = 0;
                gr->wpos = 0;
                gr->wstep = (float)WIN_N / glen;
                float pan = (int)s->p[P_OUTPUT] == OUT_MONO_CLOCK ? 0.0f : (rnd01(s) - 0.5f) * 0.6f;
                gr->gl = 0.75f - pan * 0.5f;
                gr->gr = 0.75f + pan * 0.5f;
                break;
            }
        }
        float l = 0, r = 0;
        for (int g = 0; g < MAX_GRAINS; g++) {
            Grain *gr = &o->grains[g];
            if (!gr->len) continue;
            float w = s->win[(int)gr->wpos];
            gr->wpos += gr->wstep;
            double ip = floor(gr->pos);
            float fr = (float)(gr->pos - ip);
            unsigned i0 = (unsigned)(long long)ip & (CAP_N - 1), im = (i0 - 1) & (CAP_N - 1);
            unsigned i1 = (i0 + 1) & (CAP_N - 1), i2 = (i0 + 2) & (CAP_N - 1);
            const float *cp = o->cap;
            float v = hermite(cp[im * 2] + cp[im * 2 + 1], cp[i0 * 2] + cp[i0 * 2 + 1], cp[i1 * 2] + cp[i1 * 2 + 1],
                              cp[i2 * 2] + cp[i2 * 2 + 1], fr) * w;
            l += v * gr->gl;
            r += v * gr->gr;
            gr->pos += gr->rate;
            if (++gr->age >= gr->len) gr->len = 0;
        }
        float norm = 0.8f / sqrtf(dens);
        o->out[0] = l * norm;
        o->out[1] = r * norm;
        break;
    }
    case OSC_PADS: /* on the rhythm's pulses (rhythm_eval), or with it off, one after another */
        if (o->pp.pad < 0 && !(int)p[P_A_GATE_ON]) pad_advance(s, idx, 0);
        pad_next(s, &o->pp, ratio, (int)(p[P_A_SIZE] * 0.001f * s->fs), o->out);
        break;
    }

    /* secondary oscillator at the voice's pitch: a clean tone or a carrier for ring / vocode / FM */
    int wave = (int)p[P_A_OSC];
    float mix = p[P_A_OSC_MIX];
    if (wave && mix > 0.001f) {
        double dt = freq / s->fs;
        if (dt > 0.45) dt = 0.45;
        double t = o->osc_ph;
        float v;
        switch (wave) {
        case 1: v = sinf(2.0f * (float)M_PI * (float)t); break;
        case 2: v = t < 0.5 ? (float)(4 * t - 1) : (float)(3 - 4 * t); break;
        case 3: v = (float)(2 * t - 1) - blep(t, dt); break;
        default: {
            double t2 = t + 0.5 >= 1 ? t - 0.5 : t + 0.5;
            v = (t < 0.5 ? 1.0f : -1.0f) + blep(t, dt) - blep(t2, dt);
        }
        }
        o->osc_ph += dt;
        if (o->osc_ph >= 1.0) o->osc_ph -= 1.0;
        v *= 0.5f;
        o->out[0] += mix * (v - o->out[0]);
        o->out[1] += mix * (v - o->out[1]);
    }
}

/* ------------------------------------------------------------------ voice sense */

static void vad_tick(Vad *v, float m)
{
    v->acc += m * m;
    if ((m >= 0) != (v->prev >= 0)) v->zc++;
    v->prev = m;
    if (++v->fcount < v->flen) return;
    v->e[v->hidx] = sqrtf(v->acc / v->flen);
    v->z[v->hidx] = (float)v->zc / v->flen;
    v->hidx = (v->hidx + 1) % VAD_HIST;
    if (v->filled < VAD_HIST) v->filled++;
    v->fcount = 0;
    v->acc = 0;
    v->zc = 0;
    if (v->filled < VAD_HIST) return;
    float em = 0, zm = 0;
    for (int i = 0; i < VAD_HIST; i++) { em += v->e[i]; zm += v->z[i]; }
    em /= VAD_HIST;
    zm /= VAD_HIST;
    if (em < 0.004f) { v->state = VS_SILENT; return; }
    int low = 0, hz = 0;
    for (int i = 0; i < VAD_HIST; i++) {
        if (v->e[i] < 0.5f * em) low++;
        if (v->z[i] > 1.5f * zm) hz++;
    }
    /* speech has many quiet gaps between syllables and bursts of fricatives; music is denser */
    float a = ((float)low / VAD_HIST - 0.12f) / 0.30f, b = ((float)hz / VAD_HIST - 0.04f) / 0.20f;
    a = a < 0 ? 0 : a > 1 ? 1 : a;
    b = b < 0 ? 0 : b > 1 ? 1 : b;
    v->speech += (0.6f * a + 0.4f * b - v->speech) * 0.03f;
    if (v->speech > 0.55f) v->state = VS_VOICE;
    else if (v->speech < 0.42f) v->state = VS_MUSIC;
    else if (v->state == VS_SILENT) v->state = VS_MUSIC;
}

/* ------------------------------------------------------------------ rhythm */

#define STUT_FADE_S 0.002f

static inline float step_seconds(const Synth *s, int rate) { return rate_beats[rate] * 60.0f / s->p[P_BPM]; }

/* does step i of a rhythm's hand-set steps play on this pass: it's on, its condition and its own chance (it draws no
 * random number unless it has one) */
static int own_step(Synth *s, const SqLane *l, int i, long pass)
{
    return (int)(l->on >> i & 1u) && sq_cond(l->lock[i][SL_WHEN], pass) &&
           (!l->lock[i][SL_CHANCE] || rnd01(s) < 1 + 0.05f * l->lock[i][SL_CHANCE]);
}

/* ENERGY, as Columbia Street has it. Where a step falls: 0 on a beat, 1 half way between two, 2 anywhere else; and a
 * number 0 .. 1 of the step's own, the same every four bars and on every Brick in time with this one, never random */
static int beat_place(double beat)
{
    double h = beat * 2, r = floor(h + 0.5);
    if (fabs(h - r) > 1e-3) return 2;
    return (long)r & 1 ? 1 : 0;
}
static float energy_hash(int v, double beat, unsigned salt)
{
    unsigned h = (unsigned)(long)floor((beat - 16 * floor(beat / 16)) * 48 + 0.5) * 2654435761u ^ (unsigned)(v + 1) * 40503u ^ salt;
    h ^= h >> 15, h *= 2246822519u, h ^= h >> 13, h *= 3266489917u, h ^= h >> 16;
    return (float)(h >> 8) / 16777216.0f;
}
/* a pulse at `beat` with the energy below 0: does it stay? The 16ths go first, then the offbeats; the beats stay, and
 * so does the pattern's first pulse (first), so no rhythm falls silent */
static int energy_keeps(float e, int v, double beat, int first)
{
    int k = beat_place(beat);
    if (k == 0 || first) return 1;
    return energy_hash(v, beat, 0x7f4a7c15u) >= (k == 2 ? -e * 1.4f : (-e - 0.3f) * 1.45f);
}

/* A new step for a rhythm's stutter (v: voice 0, 1 or SEQ_X): does this step ratchet? */
static void stut_step(Synth *s, Stut *st, int v, long step_abs, float step_s)
{
    const float *p = s->p;
    int steps = (int)p[RHYTHM_P(v, STUT_STEPS)];
    st->idx = (int)(step_abs % steps);
    st->n = 0;
    if (!s->clock_on) return;
    float e = p[P_ENERGY];
    double beat = (double)step_abs * rate_beats[(int)p[RHYTHM_P(v, RATE)]];
    /* ENERGY up: more of a voice's sounding steps ratchet, off the beat */
    int lift = e > 0 && v != SEQ_X && beat_place(beat) && (s->rh[v].hit || !(int)p[RHYTHM_P(v, GATE_ON)]) &&
               energy_hash(v, beat, 0x3c6ef372u) < e * 0.4f;
    if (!lift && !(int)p[RHYTHM_P(v, STUT_ON)]) return;
    if (e < 0 && energy_hash(v, beat, 0x51ed270bu) < -2 * e) return; /* down: they go, all of them from half way */
    const SqLane *own = s->steps[SEQ_SA + v].own && st->idx >= 0 ? &s->steps[SEQ_SA + v] : NULL;
    if (lift) {}
    else if (own ? !own_step(s, own, st->idx, step_abs / steps)
            : !euclid_hit(steps, (int)p[RHYTHM_P(v, STUT_PULSES)], (int)p[RHYTHM_P(v, STUT_ROT)], st->idx)) return;
    if (!lift && rnd01(s) >= p[RHYTHM_P(v, STUT_CHANCE)]) return;
    int n = (int)p[RHYTHM_P(v, STUT_RATCHET)], mode = (int)p[RHYTHM_P(v, STUT_MODE)];
    if (own && own->lock[st->idx][SL_TIMES]) n = 1 + own->lock[st->idx][SL_TIMES];
    if (own && own->lock[st->idx][SL_MODE]) mode = own->lock[st->idx][SL_MODE] - 1;
    if (mode == STUT_RANDOM) n = 2 + (int)(rnd01(s) * (n - 1) + 0.5f);
    st->n = n;
    st->mode = mode;
    st->rev = mode == STUT_REVERSE || (mode == STUT_RANDOM && rnd01(s) < 0.3f);
    st->pitch_dir = rnd01(s) < 0.7f ? 1 : -1; /* PITCH: mostly rising */
    st->seg = step_s * s->fs / n;
    if (st->seg > STUT_N / 2) st->seg = STUT_N / 2;
    if (st->seg < 32) st->seg = 32;
    st->mark = st->w;
    st->t = 0;
    st->k = -1;
    st->flash = 1;
    if (mode != STUT_SCATTER) st->latched = 0;
    else if (!st->latched) { /* latch the last step's sound, up to ~1.4 s: at most two runs of the ring */
        int len = (int)(step_s * s->fs);
        if (len > STUT_N / 2) len = STUT_N / 2;
        if (len < 64) len = 64;
        unsigned from = (st->w - (unsigned)len) & (STUT_N - 1);
        int first = STUT_N - (int)from < len ? STUT_N - (int)from : len;
        memcpy(st->latch, st->buf + from * 2, (size_t)first * 2 * sizeof(float));
        memcpy(st->latch + first * 2, st->buf, (size_t)(len - first) * 2 * sizeof(float));
        st->latch_len = len;
        st->latched = 1;
    }
}

/* A rhythm's gate at this beat (v: voice 0, 1 or SEQ_X): attack, hold for Length of the step, release. On a new
 * step it also decides the stutter. Sets *new_hit on the first sample of a step that has a pulse. Rhythm off =
 * always open. */
static float euclid_gate(Synth *s, int v, double beat, int *new_hit)
{
    const float *p = s->p;
    Rhythm *r = &s->rh[v];
    int rate = (int)p[RHYTHM_P(v, RATE)];
    float step_beats = rate_beats[rate];
    float step_s = step_seconds(s, rate);
    double sp = beat / step_beats;
    long step = (long)floor(sp);
    int on = (int)p[RHYTHM_P(v, GATE_ON)];
    *new_hit = 0;
    if (step != r->step_abs) {
        r->step_abs = step;
        int steps = (int)p[RHYTHM_P(v, GATE_STEPS)];
        r->idx = (int)(step % steps);
        const SqLane *own = s->steps[v].own && r->idx >= 0 ? &s->steps[v] : NULL;
        r->hit = on && (own ? own_step(s, own, r->idx, step / steps)
                            : euclid_hit(steps, (int)p[RHYTHM_P(v, GATE_PULSES)], (int)p[RHYTHM_P(v, GATE_ROT)], r->idx)) &&
                 rnd01(s) < p[RHYTHM_P(v, CHANCE)];
        float e = p[P_ENERGY];
        int ghost = 0;
        if (on && e < 0 && r->hit) {
            int first = 0;
            while (first < steps && !synth_hit(s, v, first)) first++;
            r->hit = energy_keeps(e, v, step * (double)step_beats, r->idx == first);
        } else if (on && e > 0 && !r->hit) /* quiet pulses between the others */
            r->hit = ghost = energy_hash(v, step * (double)step_beats, 0x1b873593u) < e * 0.5f;
        if (r->hit) { r->flash = ghost ? 0.4f : 1; *new_hit = 1; }
        r->lvl = r->pitch = 1, r->len = 0, r->pad = 0;
        if (ghost) r->lvl = 0.45f;
        else if (own && r->hit) {
            const int8_t *k = own->lock[r->idx];
            r->lvl = 1 + 0.05f * k[SL_LEVEL];
            r->len = 0.1f * k[SL_LENGTH];
            if (k[SL_PITCH]) r->pitch = exp2f(k[SL_PITCH] / 12.0f);
            r->pad = k[SL_PAD];
        }
        int was = r->st.n > 0;
        stut_step(s, &r->st, v, step, step_s);
        if (was) r->st.tail = (int)(STUT_FADE_S * s->fs); /* the last ratchet faded out: fade the sound back in */
    }
    if (!on) return 1.0f;
    if (!s->clock_on || !r->hit) return 0.0f; /* stopped: a rhythm that is on stays closed */
    float t = (float)(sp - step), len = r->len > 0 ? r->len : p[RHYTHM_P(v, LENGTH)];
    float min_att = 0.004f / step_s; /* never faster than 4 ms */
    /* close at least 8 ms before the step ends, so the next pulse (and a LOOP's restart) starts from silence */
    float end = 1.0f - 2 * min_att;
    if (len > end - min_att) len = end - min_att;
    if (len < min_att) len = min_att;
    float att = p[RHYTHM_P(v, ATTACK)] * len;
    if (att < min_att) att = min_att;
    if (att > len) att = len;
    float rel = p[RHYTHM_P(v, RELEASE)] * (1.0f - len) + min_att;
    if (len + rel > end) rel = end - len > min_att ? end - len : min_att;
    float g;
    if (t < att) g = t / att;
    else if (t < len) g = 1;
    else if (t < len + rel) g = 1 - (t - len) / rel;
    else g = 0;
    return g * g * (3 - 2 * g) * r->lvl;
}

/* choose how ratchet k plays */
static void stut_ratchet(Synth *s, Stut *st, int k)
{
    st->k = k;
    st->k_off = 0;
    st->k_rate = 1;
    st->k_mute = 0;
    st->k_rev = st->rev && (k & 1);
    switch (st->mode) {
    case STUT_PITCH: /* climbs (or falls) an octave over the step */
        st->k_rate = exp2f(st->pitch_dir * (float)k / st->n);
        break;
    case STUT_DROPOUT: /* some ratchets fall silent, and now and then the whole first one */
        st->k_mute = k > 0 ? rnd01(s) < 0.45f : rnd01(s) < 0.15f;
        break;
    case STUT_SCATTER: { /* a fragment of the latched sample from anywhere, either way, at an octave */
        static const float rates[] = {0.5f, 1, 1, 1, 2};
        st->k_rate = rates[(int)(rnd01(s) * 5) % 5];
        st->k_rev = rnd01(s) < 0.35f;
        float room = st->latch_len - st->seg * st->k_rate;
        st->k_off = room > 0 ? rnd01(s) * room : 0;
        break;
    }
    }
}

/* record a sound, and on a stutter step replace it with ratchets of the step's first slice */
static inline void stutter_tick(Synth *s, Stut *st, float *x)
{
    unsigned w = st->w & (STUT_N - 1);
    st->buf[w * 2] = x[0];
    st->buf[w * 2 + 1] = x[1];
    st->w++;
    float fade = STUT_FADE_S * s->fs, back = 1.0f; /* 2 ms edges on every ratchet, and coming back after */
    if (st->tail > 0) back = 1.0f - st->tail-- / fade;
    if (st->n && (!s->clock_on || st->t >= st->seg * st->n)) { /* stopped, or the step ran long (tempo change) */
        st->n = 0;
        st->tail = (int)fade;
        back = 0;
    }
    if (!st->n) { x[0] *= back; x[1] *= back; return; }
    float seg = st->seg, t = st->t;
    int k = (int)(t / seg);
    float pos = t - k * seg;
    if (k >= st->n) k = st->n - 1; /* rounding at the very end of the step */
    if (k != st->k) stut_ratchet(s, st, k);
    float e = back;
    /* scatter's first fragment crossfades from the live sound (unless a stutter step just ended in silence) */
    int from_live = k == 0 && pos < fade && back >= 1.0f && st->mode == STUT_SCATTER;
    float live[2] = {x[0], x[1]};
    if (pos < fade && (k > 0 || (st->mode == STUT_SCATTER && !from_live))) e = fminf(e, pos / fade);
    if (seg - pos < fade) e = fminf(e, (seg - pos) / fade);
    if (st->k_mute) e = k == 0 && pos < fade ? fminf(e, 1.0f - pos / fade) : 0; /* a dropped first ratchet fades away */
    if (st->mode == STUT_SCATTER && st->latched) { /* play from the latched sample */
        float rp = st->k_rev ? seg - 1 - pos : pos;
        float fp = st->k_off + rp * st->k_rate;
        int len = st->latch_len;
        int i0 = (int)fp;
        while (i0 >= len) i0 -= len;
        int i1 = i0 + 1 == len ? 0 : i0 + 1;
        float fr = fp - floorf(fp);
        for (int c = 0; c < 2; c++) x[c] = st->latch[i0 * 2 + c] + fr * (st->latch[i1 * 2 + c] - st->latch[i0 * 2 + c]);
        if (from_live)
            for (int c = 0; c < 2; c++) x[c] = live[c] + (pos / fade) * (x[c] - live[c]);
    } else if (k > 0 || st->k_rate != 1.0f) { /* replay the step's first slice */
        float rp = st->k_rev ? seg - 1 - pos : pos;
        float fp = rp * st->k_rate; /* a faster ratchet (under 2x) reads on past its slice, which is recorded by now */
        if (k == 0 && fp >= pos) fp = pos;      /* the first ratchet can only play what has been heard */
        unsigned r0 = (st->mark + (unsigned)fp) & (STUT_N - 1), r1 = (r0 + 1) & (STUT_N - 1);
        float fr = fp - floorf(fp);
        for (int c = 0; c < 2; c++) x[c] = st->buf[r0 * 2 + c] + fr * (st->buf[r1 * 2 + c] - st->buf[r0 * 2 + c]);
    }
    x[0] *= e;
    x[1] *= e;
    st->t = t + 1;
}

/* Each voice's rhythm opens it on every pulse. A LOOP voice also restarts its slice on every pulse.
 * On a step its stutter rhythm marks, the voice opens for the whole step and its first slice ratchets. */
static float rhythm_eval(Synth *s, int idx, double beat)
{
    Osc *o = &s->osc[idx];
    int nh;
    float g = euclid_gate(s, idx, beat, &nh);
    if (nh) {
        int mode = (int)s->p[P_A_MODE + idx * OSC_STRIDE];
        if (mode == OSC_LOOP) { o->phase = 0; o->bounce = 0; }
        if (mode == OSC_GRAIN) o->grain_timer = 0;
        if (mode == OSC_PADS) pad_advance(s, idx, s->rh[idx].pad);
    }
    return s->rh[idx].st.n ? s->rh[idx].lvl : g;
}

/* ------------------------------------------------------------------ reverb */

static const float rev_ms[REV_LINES] = {29.7f, 37.1f, 41.1f, 43.7f, 53.3f};
static const float ap_ms[4] = {4.7f, 6.1f, 3.9f, 5.3f};

static void reverb_gains(float size, float decay, float *g)
{
    float scale = 0.4f + size * 2.4f;
    for (int i = 0; i < REV_LINES; i++) g[i] = powf(10.0f, -3.0f * rev_ms[i] * scale * 0.001f / decay);
}

static void reverb_tick(Synth *s, float inL, float inR, float *outL, float *outR, float size, const float *gains)
{
    float x[2] = {inL, inR};
    for (int c = 0; c < 2; c++)
        for (int k = 0; k < 2; k++) {
            float *buf = s->ap[c * 2 + k];
            int d = (int)(ap_ms[c * 2 + k] * 0.001f * s->fs);
            if (d >= AP_N) d = AP_N - 1;
            float z = buf[(s->ap_w - d) & (AP_N - 1)];
            float y = z - 0.6f * x[c];
            buf[s->ap_w & (AP_N - 1)] = x[c] + 0.6f * y;
            x[c] = y;
        }
    s->ap_w++;
    float scale = 0.4f + size * 2.4f;
    s->rev_mod += 0.37 / s->fs;
    if (s->rev_mod > 1) s->rev_mod -= 1;
    float wob = sinf(2.0f * (float)M_PI * (float)s->rev_mod) * 0.0006f * s->fs;
    float d[REV_LINES], sum = 0;
    for (int i = 0; i < REV_LINES; i++) {
        float len = rev_ms[i] * scale * 0.001f * s->fs + (i == 0 ? wob : i == 3 ? -wob : 0);
        if (len > REV_N - 4) len = REV_N - 4;
        float rp = (float)s->rev_w - len;
        while (rp < 0) rp += REV_N;
        unsigned r0 = (unsigned)rp;
        float fr = rp - r0;
        float v = s->rev[i][r0 & (REV_N - 1)] + fr * (s->rev[i][(r0 + 1) & (REV_N - 1)] - s->rev[i][r0 & (REV_N - 1)]);
        s->rev_lp[i] += (v - s->rev_lp[i]) * 0.6f;
        d[i] = s->rev_lp[i];
        sum += d[i];
    }
    float hh = sum * (2.0f / REV_LINES);
    for (int i = 0; i < REV_LINES; i++)
        s->rev[i][s->rev_w & (REV_N - 1)] = ((i & 1) ? x[1] : x[0]) * 0.5f + (d[i] - hh) * gains[i];
    s->rev_w++;
    *outL = 0.6f * (d[0] - d[1] + d[2] + 0.5f * d[4]);
    *outR = 0.6f * (d[3] - d[2] + d[1] - 0.5f * d[4]);
}

/* ------------------------------------------------------------------ strings
 * Six strings tuned to a chord on the pitch being played (L1 / R1, Pitch Root), set ringing by whatever is broadcast:
 * each a delay line one cycle long, fed back so it takes Ring to die away, its highs a little sooner. The odd ones
 * lean left, the even ones right. */

static const signed char str_notes[][STRINGS] = {
    {0, 12, 12, 24, 0, 24}, {0, 7, 12, 19, 24, 31}, {0, 7, 12, 16, 19, 24}, {0, 7, 12, 15, 19, 24}, {0, 5, 7, 12, 17, 19},
    {0, 7, 11, 14, 16, 23}, {0, 7, 10, 14, 15, 22}, {0, 4, 7, 9, 14, 19}, {0, 2, 6, 8, 12, 16}};
#define STR_LP 0.72f

typedef struct { float len[STRINGS], fb[STRINGS], in[STRINGS]; } StrSet;

static void strings_set(const Synth *s, StrSet *t)
{
    const signed char *notes = str_notes[(int)s->p[P_STR_CHORD]];
    float base = s->pitch - 24, ring = s->p[P_STR_RING] * 0.001f;
    while (base < 29) base += 12; /* the lowest string stays between 44 Hz and 87 Hz: the capture of a small speaker */
    while (base > 41) base -= 12;
    for (int k = 0; k < STRINGS; k++) {
        float hz = 440.0f * exp2f((base + notes[k] + (k & 1 ? 0.03f : -0.03f) - 69) / 12); /* a hair apart: they shimmer */
        t->len[k] = s->fs / hz - (1 - STR_LP) / STR_LP; /* (the low-pass is part of the cycle) */
        t->fb[k] = powf(10.0f, -3.0f / (hz * ring));
        t->in[k] = sqrtf(1 - t->fb[k] * t->fb[k]); /* as loud whatever the ring */
    }
}

static inline void strings_tick(Synth *s, const StrSet *t, float amount, float glide, float *x)
{
    float in = 0.5f * (x[0] + x[1]), wet[2] = {0, 0};
    s->str_hp += (in - s->str_hp) * 0.004f; /* nothing under 30 Hz: a string would keep it */
    in -= s->str_hp;
    for (int k = 0; k < STRINGS; k++) {
        float *line = s->str + k * STR_N;
        s->str_len[k] += (t->len[k] - s->str_len[k]) * glide;
        float d = s->str_len[k];
        int i = (int)d;
        float f = d - i, a = line[(s->str_w - (unsigned)i) & (STR_N - 1)], b = line[(s->str_w - (unsigned)i - 1) & (STR_N - 1)];
        s->str_lp[k] += (a + f * (b - a) - s->str_lp[k]) * STR_LP;
        float v = s->str_lp[k];
        line[s->str_w & (STR_N - 1)] = in * t->in[k] + v * t->fb[k];
        wet[k & 1] += v, wet[!(k & 1)] += 0.4f * v;
    }
    s->str_w++;
    s->str_x += (amount - s->str_x) * glide;
    for (int c = 0; c < 2; c++) x[c] += s->str_x * (fast_tanh(wet[c] * 0.6f) * 1.1f - 0.8f * x[c]);
}

/* ------------------------------------------------------------------ main process */

float synth_cross_amount(const Synth *s)
{
    float a = (int)s->p[P_VOCODE] ? s->p[P_VOCODE_AMT] : 0;
    if (s->p[P_FM] * 2 > a) a = s->p[P_FM] * 2;
    if (s->p[P_RING] > a) a = s->p[P_RING];
    if (s->p[P_MORPH] > 0.01f && 0.5f + 0.5f * s->p[P_MORPH] > a) a = 0.5f + 0.5f * s->p[P_MORPH];
    if (s->p[P_CONVERSE] > a) a = s->p[P_CONVERSE];
    return a > 1 ? 1 : a;
}

static inline float band_bp(Svf *f, float x, const SvfCoef *c)
{
    float v3 = x - f->ic2;
    float v1 = c->a1 * f->ic1 + c->a2 * v3;
    float v2 = f->ic2 + c->a2 * f->ic1 + c->a3 * v3;
    f->ic1 = 2 * v1 - f->ic1;
    f->ic2 = 2 * v2 - f->ic2;
    return v1;
}

float synth_fold_preview(float x, float fold)
{
    if (fold < 0.01f) return x;
    float y = sinf(x * (1.0f + fold * 7.0f) * (float)M_PI * 0.5f);
    float mix = fold * 2.5f > 1 ? 1 : fold * 2.5f;
    return x + mix * (y - x);
}

/* a peak meter: jumps to v (>= 0) and falls back slowly */
static inline void meter_hit(float *m, float v, float fall) { *m = v > *m ? v : *m * fall; }
static inline void meter_peak(float *m, float l, float r, float fall) { meter_hit(m, fmaxf(fabsf(l), fabsf(r)), fall); }

/* ------------------------------------------------------------------ LFOs */

/* advance one LFO by n samples; returns -1..1 */
static float lfo_tick(Synth *s, int o, int k, int n)
{
    int wave = (int)s->u[LFO_PARAM(o, k, WAVE)], sync = (int)s->u[LFO_PARAM(o, k, SYNC)];
    double ph;
    int wrapped;
    if (sync > 0) { /* locked to the clock: the phase comes from the beat position (tap tempo, Wi-Fi sync) */
        double c = s->beat_pos / lfo_sync_beats[sync];
        long cycle = (long)floor(c);
        ph = c - cycle;
        s->lfo_ph[o][k] = ph;
        s->lfo_from[o][k] = lfo_cycle_random(cycle - 1, o, k);
        s->lfo_to[o][k] = lfo_cycle_random(cycle, o, k);
        wrapped = 0;
    } else {
        ph = s->lfo_ph[o][k] + s->u[LFO_PARAM(o, k, RATE)] * n / s->fs;
        wrapped = ph >= 1.0;
        if (wrapped) ph -= floor(ph);
        s->lfo_ph[o][k] = ph;
    }
    if (sync == 0 && (wrapped || (s->lfo_from[o][k] == 0 && s->lfo_to[o][k] == 0))) { /* a new random point each cycle */
        s->lfo_from[o][k] = s->lfo_to[o][k];
        s->lfo_rng = s->lfo_rng * 1664525u + 1013904223u; /* its own random numbers: the rest of the engine's stay put */
        s->lfo_to[o][k] = (float)(s->lfo_rng >> 8) / 8388608.0f - 1.0f;
    }
    float t = (float)ph;
    switch (wave) {
    case LFO_TRIANGLE: return t < 0.5f ? 4 * t - 1 : 3 - 4 * t;
    case LFO_SAW_UP: return 2 * t - 1;
    case LFO_SAW_DOWN: return 1 - 2 * t;
    case LFO_SQUARE: return t < 0.5f ? 1 : -1;
    case LFO_RANDOM: return s->lfo_to[o][k];
    case LFO_DRIFT: { /* glides from one random point to the next */
        float c = 0.5f - 0.5f * cosf((float)M_PI * t);
        return s->lfo_from[o][k] + c * (s->lfo_to[o][k] - s->lfo_from[o][k]);
    }
    default: return sinf(2 * (float)M_PI * t);
    }
}

static inline void mod_set(Synth *s, int id, float v)
{
    const ParamInfo *pi = &param_info[id];
    s->p[id] = v < pi->min ? pi->min : v > pi->max ? pi->max : v;
    s->lfo_moded[s->n_moded++] = id;
}

/* a value pushed toward its top end by a (0..1 of the way) */
static inline void mod_push(Synth *s, int id, float a)
{
    if (a > 0) mod_set(s, id, s->p[id] + a * (param_info[id].max - s->p[id]));
}

/* the input followers: each one's input level, followed (rising fast, falling slower, at its SPEED), moving its
 * destination by DEPTH (negative: down). They come before the macros, so a follower can play a macro. */
static void follow_apply(Synth *s, int n)
{
    static const float rise[3] = {0.005f, 0.03f, 0.15f}, fall[3] = {0.08f, 0.3f, 1.2f};
    for (int k = 0; k < FOLLOWERS; k++) {
        int sp = (int)s->u[FOLLOW_P(k, SPEED)], dest = (int)s->u[FOLLOW_P(k, DEST)];
        sp = sp < 0 ? 0 : sp > 2 ? 2 : sp;
        float in = s->follow_in[k], t = in > s->follow[k] ? rise[sp] : fall[sp];
        s->follow[k] += (in - s->follow[k]) * (1.0f - expf(-n / (t * s->fs)));
        float a = s->u[FOLLOW_P(k, DEPTH)] * s->follow[k];
        if (dest == FD_OFF || fabsf(a) < 1e-4f) continue;
        static const short ids[FD_DESTS] = {-1, P_TONE, P_MORPH, P_FOLD, P_ECHO, P_SPACE, P_M_CHOP, P_M_DRIFT,
                                            P_M_DIRT, P_M_AIR, P_M_BLEND, P_A_LEVEL, P_B_LEVEL, P_A_TUNE, P_B_TUNE};
        int id = ids[dest];
        if (dest == FD_A_LEVEL || dest == FD_B_LEVEL) mod_set(s, id, s->p[id] * (1 + a));
        else if (dest == FD_A_PITCH || dest == FD_B_PITCH) mod_set(s, id, s->p[id] + a * 12);
        else mod_set(s, id, s->p[id] + a);
    }
}

/* the macros, over the top of the settings (and the LFOs and followers): at 0 each one changes nothing */
static void macro_apply(Synth *s, int n)
{
    float chop = s->p[P_M_CHOP], drift = s->p[P_M_DRIFT], dirt = s->p[P_M_DIRT], air = s->p[P_M_AIR],
          blend = s->p[P_M_BLEND];
    if (chop > 0.001f) /* shorter, harder gates, then the stutters coming in more and more often */
        for (int o = 0; o < 2; o++) {
            if (chop >= 0.15f) mod_set(s, RHYTHM_P(o, GATE_ON), 1);
            mod_set(s, RHYTHM_P(o, LENGTH), s->p[RHYTHM_P(o, LENGTH)] * (1 - 0.8f * chop));
            mod_set(s, RHYTHM_P(o, ATTACK), s->p[RHYTHM_P(o, ATTACK)] * (1 - chop));
            mod_set(s, RHYTHM_P(o, RELEASE), s->p[RHYTHM_P(o, RELEASE)] * (1 - 0.8f * chop));
            if (chop >= 0.45f) {
                float c = (chop - 0.45f) / 0.55f;
                mod_set(s, RHYTHM_P(o, STUT_ON), 1);
                if (s->p[RHYTHM_P(o, STUT_CHANCE)] < c) mod_set(s, RHYTHM_P(o, STUT_CHANCE), c);
            }
        }
    float e = s->p[P_ENERGY]; /* ENERGY's colour: closing a little below, driving a little above */
    if (e < 0) mod_set(s, P_TONE, s->p[P_TONE] + 0.3f * e);
    else if (e > 0) mod_push(s, P_DRIVE, 0.3f * e);
    s->drift_t += (double)n / s->fs;
    for (int o = 0; o < 2; o++) { /* two slow waves that never line up: a tape's wow, a little different per voice */
        double t = s->drift_t;
        s->drift_w[o] = (float)(0.6 * sin(2 * M_PI * 0.11 * t + o * 1.7) + 0.4 * sin(2 * M_PI * 0.37 * t + o * 0.9));
        if (drift <= 0.001f) continue;
        float w = s->drift_w[o], w2 = (float)sin(2 * M_PI * 0.07 * t + o * 2.3);
        int vo = o * OSC_STRIDE;
        mod_set(s, P_A_TUNE + vo, s->p[P_A_TUNE + vo] + drift * 0.8f * w);
        mod_set(s, P_A_PAN + vo, s->p[P_A_PAN + vo] + drift * 0.5f * w2);
        mod_set(s, P_A_SIZE + vo, s->p[P_A_SIZE + vo] * exp2f(drift * 0.5f * w));
    }
    if (drift > 0.001f) mod_set(s, P_TONE, s->p[P_TONE] + drift * 0.35f * (float)sin(2 * M_PI * 0.05 * s->drift_t));
    if (dirt > 0.001f) {
        mod_push(s, P_DRIVE, 0.85f * dirt);
        mod_push(s, P_FOLD, 0.6f * dirt);
        if (dirt > 0.4f) mod_push(s, P_CRUSH, 0.7f * (dirt - 0.4f) / 0.6f);
        for (int o = 0; o < 2; o++) mod_push(s, P_A_DRIVE + o * OSC_STRIDE, 0.5f * dirt);
    }
    if (air > 0.001f) {
        mod_push(s, P_ECHO, 0.7f * air);
        mod_push(s, P_SPACE, 0.85f * air);
        mod_push(s, P_WIDTH, 0.5f * air);
    }
    if (blend > 0.001f) {
        mod_push(s, P_MORPH, 0.9f * blend);
        mod_push(s, P_CONVERSE, 0.6f * blend);
        mod_push(s, P_RING, 0.25f * blend);
        mod_push(s, P_FM, 0.15f * blend);
    }
    if ((int)s->u[P_CROSS_MUTE]) mod_set(s, P_CROSS_LEVEL, 0), mod_set(s, P_CONVERSE, 0); /* (the return glides: no click) */
}

void synth_set_follow(Synth *s, int k, float level)
{
    if (k >= 0 && k < FOLLOWERS) s->follow_in[k] = level < 0 ? 0 : level > 1 ? 1 : level;
}
float synth_follow_value(const Synth *s, int k) { return k >= 0 && k < FOLLOWERS ? s->follow[k] : 0; }

/* run the LFOs for a block and add them onto the values the engine plays (the player's stay as they are) */
static void lfo_apply(Synth *s, int n)
{
    for (int i = 0; i < s->n_moded; i++) s->p[s->lfo_moded[i]] = s->u[s->lfo_moded[i]];
    s->n_moded = 0;
    for (int o = 0; o < 2; o++)
        for (int k = 0; k < 2; k++) {
            /* a glide on the output, so a square, saw or random wave steps without clicking: up to 40 ms, shorter at
             * fast rates so they keep their edge; smooth waves only get a touch (2 ms) */
            int w = (int)s->u[LFO_PARAM(o, k, WAVE)];
            float glide = w == LFO_SINE || w == LFO_TRIANGLE || w == LFO_DRIFT ? 0.002f
                                                                              : fminf(0.04f, 0.15f / synth_lfo_hz(s, o, k));
            float v = s->lfo_val[o][k] + (lfo_tick(s, o, k, n) - s->lfo_val[o][k]) * (1.0f - expf(-n / (glide * s->fs)));
            s->lfo_val[o][k] = v;
            int dest = (int)s->u[LFO_PARAM(o, k, DEST)];
            float d = s->u[LFO_PARAM(o, k, DEPTH)], uni = d * (v + 1) * 0.5f; /* bipolar v * d, or upward only */
            if (dest == LFO_OFF || dest == LFO_SCAN || d < 0.001f) continue;
            int vo = o * OSC_STRIDE;
            switch (dest) {
            case LFO_PITCH: mod_set(s, P_A_TUNE + vo, s->p[P_A_TUNE + vo] + v * d * 12); break;
            case LFO_LEVEL: mod_set(s, P_A_LEVEL + vo, s->p[P_A_LEVEL + vo] * (1 - d * (1 - v) * 0.5f)); break;
            case LFO_PAN: mod_set(s, P_A_PAN + vo, s->p[P_A_PAN + vo] + v * d); break;
            case LFO_SIZE: mod_set(s, P_A_SIZE + vo, s->p[P_A_SIZE + vo] * exp2f(v * d * 2)); break;
            case LFO_TEXTURE: mod_set(s, P_A_TEXTURE + vo, s->p[P_A_TEXTURE + vo] + uni); break;
            case LFO_DRIVE: mod_set(s, P_A_DRIVE + vo, s->p[P_A_DRIVE + vo] + uni); break;
            case LFO_OSC_MIX: mod_set(s, P_A_OSC_MIX + vo, s->p[P_A_OSC_MIX + vo] + uni); break;
            case LFO_FILTER: mod_set(s, P_TONE, s->p[P_TONE] + v * d); break;
            case LFO_MORPH: mod_set(s, P_MORPH, s->p[P_MORPH] + uni); break;
            case LFO_FOLD: mod_set(s, P_FOLD, s->p[P_FOLD] + uni); break;
            case LFO_ECHO: mod_set(s, P_ECHO, s->p[P_ECHO] + uni); break;
            case LFO_SPACE: mod_set(s, P_SPACE, s->p[P_SPACE] + uni); break;
            }
        }
    follow_apply(s, n);
    macro_apply(s, n);
    /* by hand, over the top of the setting and the LFOs: h pulls the value toward one end of its range (all the
     * way at +-1), and letting go glides it back to where it was. Nothing the player set is changed. */
    static const int hand_id[HAND_COUNT] = {P_MORPH, P_TONE};
    float hk = 1.0f - expf(-n / (0.012f * s->fs));
    for (int h = 0; h < HAND_COUNT; h++) {
        float want = s->hand_set[h];
        s->hand[h] += (want - s->hand[h]) * hk;
        if (fabsf(want - s->hand[h]) < 1e-4f) s->hand[h] = want;
        float v = s->hand[h];
        if (v == 0) continue;
        const ParamInfo *pi = &param_info[hand_id[h]];
        float x = s->p[hand_id[h]];
        mod_set(s, hand_id[h], x + v * (v > 0 ? pi->max - x : x - pi->min));
    }
}

void synth_set_hand(Synth *s, int which, float v)
{
    if (which >= 0 && which < HAND_COUNT) s->hand_set[which] = v < -1 ? -1 : v > 1 ? 1 : v;
}

float synth_played_param(const Synth *s, int id) { return s->p[id]; }

/* ------------------------------------------------------------------ output stage */

/* DC blocker (r: pole near 1): radio streams and effects can carry a slow offset that only eats headroom */
static inline void dc_block(Synth *s, float *x, float r)
{
    for (int c = 0; c < 2; c++) {
        float y = x[c] - s->dc_x[c] + r * s->dc_y[c];
        s->dc_x[c] = x[c];
        s->dc_y[c] = y;
        x[c] = y;
    }
}

/* leveller: follows the mix's loudness and works out the gain (-6 .. +9.5 dB) toward a steady level, slowly
 * enough not to pump; Auto Level decides how much of it is applied */
static inline void leveller_track(Synth *s, const float *x)
{
    float e = 0.5f * (x[0] * x[0] + x[1] * x[1]);
    s->lev_env += (e - s->lev_env) * 0.0005f;
    if (s->lev_env > 1e-6f) {
        float target = 0.18f / sqrtf(s->lev_env);
        target = target < 0.5f ? 0.5f : target > 3.0f ? 3.0f : target;
        float coef = target < s->lev_gain ? 0.0002f : 0.00002f; /* down in ~0.1 s, up in ~1 s */
        s->lev_gain += (target - s->lev_gain) * coef;
    }
}

/* look-ahead limiter: holds the loudest peak of the last 1.5 ms and eases the gain down to keep it under the
 * ceiling by the time it comes out of the delay; releases at rel (per-sample coefficient) */
static inline void limiter_tick(Synth *s, float *x, float ceiling, float rel)
{
    float pk = fmaxf(fabsf(x[0]), fabsf(x[1]));
    if (pk >= s->lim_hold) { s->lim_hold = pk; s->lim_cnt = s->lim_la; }
    else if (--s->lim_cnt <= 0) { s->lim_hold = pk; s->lim_cnt = s->lim_la; }
    float target = s->lim_hold > ceiling ? ceiling / s->lim_hold : 1.0f;
    s->lim_g += (target - s->lim_g) * (target < s->lim_g ? s->lim_att : rel);
    unsigned w = s->lim_w & (LIM_N - 1), r = (s->lim_w - (unsigned)s->lim_la) & (LIM_N - 1);
    s->lim_dly[w * 2] = x[0];
    s->lim_dly[w * 2 + 1] = x[1];
    s->lim_w++;
    x[0] = s->lim_dly[r * 2] * s->lim_g;
    x[1] = s->lim_dly[r * 2 + 1] * s->lim_g;
}

/* a block's settings, worked out once every BLOCK samples; everything that makes a sample reads them from here */
typedef struct {
    int stems;                              /* somebody records them */
    unsigned leave;                         /* the ones out of the mix */
    float gate_k, fall;                     /* a level's glide (~2 ms), a meter's fall */
    /* the voices: their speed and pitch, where the level goes (0 muted), their own drive, and how loud each talks */
    float ratio[2], freq[2], lvl_target[2], vdrive[2], vd_gain[2], vd_comp[2], duck_target[2], hold_ratio[2];
    int focus[2];
    float fstep;
    /* the cross-modulation */
    float fm, ring, morph, vamt, cross_lvl, g_voc[BANDS], g_ma[BANDS], g_mb[BANDS];
    int fm_dir, vocode, bank_on, nb;
    float str_amt;
    int str_on;
    StrSet str;
    /* the filter, the EQ, and what bends the sound */
    SvfCoef lp_c, hp_c;
    float hp_k, filt_wet, g_low, g_high, k_lo, k_hi, drive, dgain, dcomp, fold, crush, cq, chold, shape_lvl;
    int eq_on;
    /* echo, space and the output */
    float echo, echo_lvl, dtarget, dfb, space, space_lvl, rsize, rgains[REV_LINES], width;
    float lev_apply, vol_t, pre_t, ceil_lin, lim_rel, dc_r, run_step;
    int clk_out, clk_left, clk_ppqn;
    double clk_spp, clk_w;
} Block;

/* the voices, n samples on */
static void block_voices(Synth *s, Block *bk, int n)
{
    const float fs = s->fs;
    s->pitch += ((float)s->last_note - s->pitch) * (1.0f - expf(-n / (0.02f * fs))); /* short glide */
    for (int o = 0; o < 2; o++) {
        float semi = s->pitch + s->p[P_A_TUNE + o * OSC_STRIDE];
        bk->ratio[o] = exp2f((semi - 60.0f) / 12.0f); /* C4 plays a slice at its own speed */
        bk->freq[o] = 440.0f * exp2f((semi - 69.0f) / 12.0f);
        /* followed sample by sample over ~2 ms */
        bk->lvl_target[o] = (int)s->p[P_A_MUTE + o * OSC_STRIDE] ? 0 : s->p[P_A_LEVEL + o * OSC_STRIDE];
        /* its own drive: warm saturation, roughly level-matched */
        bk->vdrive[o] = s->p[P_A_DRIVE + o * OSC_STRIDE];
        bk->vd_gain[o] = 1.0f + bk->vdrive[o] * 9.0f;
        bk->vd_comp[o] = 1.0f / (1.0f + bk->vdrive[o] * 2.5f);
        bk->focus[o] = (int)s->p[P_A_FOCUS + o * OSC_STRIDE];
        /* a held moment plays at the voice's pitch where the engine wouldn't change it (LIVE) */
        bk->hold_ratio[o] = (int)s->p[P_A_MODE + o * OSC_STRIDE] == OSC_LIVE ? bk->ratio[o] : 1.0f;
    }
    /* converse: whoever is talking holds the floor; when they pause and the other is talking, it passes */
    float converse = s->p[P_CONVERSE];
    if (converse > 0.01f) {
        int h = s->floor_holder, o2 = !h;
        int talk_h = s->osc[h].talk_env > 0.35f * s->osc[h].talk_peak && s->osc[h].talk_env > 0.003f;
        int talk_o = s->osc[o2].talk_env > 0.35f * s->osc[o2].talk_peak && s->osc[o2].talk_env > 0.003f;
        s->floor_quiet = talk_h ? 0 : s->floor_quiet + n / fs;
        if (talk_o && s->floor_quiet > 0.25f) { s->floor_holder = o2; s->floor_quiet = 0; }
    }
    for (int o = 0; o < 2; o++)
        bk->duck_target[o] = converse > 0.01f && o != s->floor_holder ? 1.0f - 0.95f * converse : 1.0f;
    bk->fstep = 1.0f / (0.15f * fs);
}

/* how the voices bend each other: the bank's gains steer each band toward the other voice */
static void block_cross(Synth *s, Block *bk)
{
    bk->fm = s->p[P_FM], bk->ring = s->p[P_RING], bk->morph = s->p[P_MORPH];
    bk->fm_dir = (int)s->p[P_FM_DIR], bk->vocode = (int)s->p[P_VOCODE];
    bk->vamt = s->p[P_VOCODE_AMT];
    bk->bank_on = bk->vocode != VOC_OFF || bk->morph > 0.01f;
    bk->nb = band_counts[(int)s->p[P_BANDS]];
    if (bk->nb != s->nbands) bank_setup(s, bk->nb);
    if (!bk->bank_on)
        return;
    for (int b = 0; b < bk->nb; b++) {
        float ea = s->env_a[b] + 1e-3f, eb = s->env_b[b] + 1e-3f;
        bk->g_voc[b] = bk->vocode == VOC_A_TO_B ? s->env_a[b] / eb : s->env_b[b] / ea;
        if (bk->morph > 0.01f) { /* both voices steered toward an envelope between theirs */
            float target = expf((1 - bk->morph) * logf(ea) + bk->morph * logf(eb));
            bk->g_ma[b] = (1 - bk->morph) * target / ea;
            bk->g_mb[b] = bk->morph * target / eb;
        }
    }
}

/* the strings rest until they're wanted, then start from silence; at 0 they fade away and rest again */
static void block_strings(Synth *s, Block *bk)
{
    bk->str_amt = s->p[P_STRINGS];
    bk->str_on = bk->str_amt > 0.001f || s->str_x > 0.001f;
    if (bk->str_on) {
        strings_set(s, &bk->str);
        if (s->str_x <= 0) {
            memset(s->str, 0, STRINGS * STR_N * sizeof(float));
            memset(s->str_lp, 0, sizeof s->str_lp);
            memcpy(s->str_len, bk->str.len, sizeof s->str_len);
        }
    } else
        s->str_x = 0;
}

/* the filter, the EQ, and the drive, fold and crush */
static void block_shape(const Synth *s, Block *bk)
{
    const float fs = s->fs;
    /* filter: one knob from dark through open to thin, as a high-pass into a low-pass that both always run, so
     * the sound stays continuous wherever the knob (or an LFO) moves it; dry exactly at open, fading in */
    float tone = s->p[P_TONE];
    float reso_k = 2.0f - 1.9f * s->p[P_RESO], flat_k = 1.414f;
    float gl = tanf((float)M_PI * fminf(tone < 0 ? tone_cutoff(tone) : 20000.0f, fs * 0.45f) / fs);
    float gh = tanf((float)M_PI * (tone > 0 ? tone_cutoff(tone) : 20.0f) / fs);
    float kl = tone < 0 ? reso_k : flat_k, kh = tone > 0 ? reso_k : flat_k;
    bk->lp_c.a1 = 1.0f / (1.0f + gl * (gl + kl)); bk->lp_c.a2 = gl * bk->lp_c.a1; bk->lp_c.a3 = gl * bk->lp_c.a2;
    bk->hp_c.a1 = 1.0f / (1.0f + gh * (gh + kh)); bk->hp_c.a2 = gh * bk->hp_c.a1; bk->hp_c.a3 = gh * bk->hp_c.a2;
    bk->hp_k = tone > 0 ? reso_k : flat_k;
    bk->filt_wet = fminf(1.0f, fabsf(tone) / 0.05f);
    bk->fold = s->p[P_FOLD];
    bk->g_low = db2lin(s->p[P_LOW]) - 1.0f, bk->g_high = db2lin(s->p[P_HIGH]) - 1.0f;
    bk->eq_on = fabsf(s->p[P_LOW]) > 0.1f || fabsf(s->p[P_HIGH]) > 0.1f;
    bk->drive = s->p[P_DRIVE], bk->dgain = 1.0f + bk->drive * 9.0f, bk->dcomp = 1.0f / (1.0f + bk->drive * 2.0f);
    bk->crush = s->p[P_CRUSH], bk->cq = exp2f(15.0f - bk->crush * 12.0f), bk->chold = 1.0f + bk->crush * bk->crush * 24.0f;
    bk->k_lo = 1.0f - expf(-2.0f * (float)M_PI * 250.0f / fs), bk->k_hi = 1.0f - expf(-2.0f * (float)M_PI * 3000.0f / fs);
}

/* echo, space and the output */
static void block_output(const Synth *s, Block *bk)
{
    const float fs = s->fs;
    bk->echo = s->p[P_ECHO], bk->space = s->p[P_SPACE];
    bk->dtarget = 0.75f * 60.0f / s->p[P_BPM] * fs; /* dotted eighth */
    if (bk->dtarget > DLY_N - 4) bk->dtarget = DLY_N - 4;
    bk->dfb = 0.25f + 0.45f * bk->echo;
    bk->rsize = 0.6f + 0.4f * bk->space;
    if (bk->space > 0.01f) reverb_gains(bk->rsize, 3.0f + 15.0f * bk->space, bk->rgains);
    bk->width = s->p[P_WIDTH];
    /* output: auto level amount, volume and the limiter's push, ceiling and release */
    const float auto_amt = s->p[P_AUTO_LEVEL];
    bk->lev_apply = auto_amt > 0.001f ? powf(s->lev_gain, auto_amt) : 1.0f;
    bk->vol_t = db2lin(s->p[P_VOLUME]), bk->pre_t = db2lin(LIMIT_RANGE_DB * s->p[P_LIMIT]);
    bk->ceil_lin = db2lin(s->p[P_LIM_CEILING]);
    bk->lim_rel = 1.0f - expf(-1.0f / (s->p[P_LIM_RELEASE] * 0.001f * fs));
    bk->dc_r = 1.0f - 2.0f * (float)M_PI * 5.0f / fs; /* DC blocker at 5 Hz */
    /* MONO + CLOCK: the sound from the centre on one side, clock pulses on the other; the pulses go out
     * lim_la samples late, with the sound the limiter holds back, so each lands on its beat */
    bk->clk_out = (int)s->p[P_OUTPUT] == OUT_MONO_CLOCK, bk->clk_left = (int)s->p[P_CLK_SIDE];
    bk->clk_ppqn = clk_ppqn_value((int)s->p[P_CLK_PPQN]);
    bk->clk_spp = fs * 60.0 / (s->p[P_BPM] * bk->clk_ppqn * s->clock_rate); /* samples per pulse */
    bk->clk_w = fmin(s->p[P_CLK_PULSE] * 0.001 * fs, bk->clk_spp * 0.5);
    int fi = (int)s->p[P_FADE];
    bk->run_step = 1.0f / (fade_s[fi < 0 ? 0 : fi > 6 ? 6 : fi] * fs);
}

/* the settings as they stand, for the next n samples */
static void block_setup(Synth *s, Block *bk, int n)
{
    bk->stems = s->stem[0] || s->stem[1] || s->stem[2];
    bk->leave = s->leave;
    bk->gate_k = s->gate_k;
    bk->fall = s->meter_fall;
    for (int f = 0; f < 4; f++) s->s_fx[f] += (s->p[P_CROSS_LEVEL + f] - s->s_fx[f]) * 0.15f;
    bk->cross_lvl = s->s_fx[0], bk->shape_lvl = s->s_fx[1], bk->echo_lvl = s->s_fx[2], bk->space_lvl = s->s_fx[3];
    const float flash_fall = n == BLOCK ? s->flash_fall : expf(-n / (0.15f * s->fs));
    for (int v = 0; v < 3; v++) {
        s->rh[v].flash *= flash_fall;
        s->rh[v].st.flash *= flash_fall;
    }
    block_voices(s, bk, n);
    block_cross(s, bk);
    block_strings(s, bk);
    block_shape(s, bk);
    block_output(s, bk);
}

/* a sample of voice o's stream: is it a voice or music, is it wanted (FOCUS), and into what it plays from */
static inline void capture_tick(Synth *s, const Block *bk, int o, const float *in, unsigned tw)
{
    Osc *os = &s->osc[o];
    float l = in[0], r = in[1];
    vad_tick(&os->vad, 0.5f * (l + r));
    int match = bk->focus[o] == FOCUS_ALL || (bk->focus[o] == FOCUS_VOICE && os->vad.state == VS_VOICE) ||
                (bk->focus[o] == FOCUS_MUSIC && os->vad.state == VS_MUSIC);
    if (os->frozen == 2 || os->moment_x > 0) { /* a held moment in place of the stream, 40 ms in and out */
        float hl, hr, d = 25.0f / s->fs;
        hold_next(os->moment, bk->hold_ratio[o], &hl, &hr);
        os->moment_x = os->frozen == 2 ? fminf(1, os->moment_x + d) : fmaxf(0, os->moment_x - d);
        l += os->moment_x * (hl - l), r += os->moment_x * (hr - r);
        match = 1; /* (it isn't the station: nothing to focus on) */
    }
    os->focus_gain += match ? bk->fstep : -bk->fstep;
    os->focus_gain = os->focus_gain > 1 ? 1 : os->focus_gain < 0 ? 0 : os->focus_gain;
    if ((match || os->focus_gain > 0) && os->frozen != 1) {
        os->cap[os->cap_w * 2] = l;
        os->cap[os->cap_w * 2 + 1] = r;
        os->cap_w = (os->cap_w + 1) & (CAP_N - 1);
    }
    s->tap[o ? TAP_RAW_B : TAP_RAW_A][tw] = 0.5f * (l + r);
}

/* a sample of voice o into the mix x, bent by fmr (FM): its engine, rhythm, duck, drive and level. m: its sound alone,
 * for the other voice; stem: what it adds to the mix */
static inline void voice_tick(Synth *s, const Block *bk, int o, double beat, float fmr, unsigned tw, float *x, float *m, float *stem)
{
    Osc *os = &s->osc[o];
    fmr *= s->rh[o].pitch; /* the step's own */
    osc_tick(s, o, bk->ratio[o] * fmr, bk->freq[o] * fmr);
    float gg = rhythm_eval(s, o, beat);
    Rhythm *rh = &s->rh[o];
    stutter_tick(s, &rh->st, os->out);
    rh->gate += (gg - rh->gate) * bk->gate_k;
    float vl = os->out[0] * rh->gate, vr = os->out[1] * rh->gate;
    /* speech-band activity of this voice (before ducking), for converse */
    float mono = 0.5f * (vl + vr);
    os->talk_hp += (mono - os->talk_hp) * 0.03f;           /* removes rumble below ~250 Hz */
    os->talk_lp += ((mono - os->talk_hp) - os->talk_lp) * 0.35f; /* and hiss above ~3.5 kHz */
    float ta = fabsf(os->talk_lp);
    os->talk_env += (ta - os->talk_env) * (ta > os->talk_env ? 0.01f : 0.0003f);
    os->talk_peak = os->talk_env > os->talk_peak ? os->talk_env : os->talk_peak * 0.99999f;
    os->duck += (bk->duck_target[o] - os->duck) * 0.0005f; /* ~40 ms */
    vl *= os->duck;
    vr *= os->duck;
    if (bk->vdrive[o] > 0.01f) {
        vl = fast_tanh(vl * bk->vd_gain[o]) * bk->vd_comp[o];
        vr = fast_tanh(vr * bk->vd_gain[o]) * bk->vd_comp[o];
    }
    s->s_lvl[o] += (bk->lvl_target[o] - s->s_lvl[o]) * bk->gate_k;
    *m = 0.5f * (vl + vr) * s->s_lvl[o];
    s->tap[o ? TAP_B : TAP_A][tw] = 0.5f * (vl + vr);
    os->level += (fabsf(vl) + fabsf(vr) - os->level) * 0.001f;
    meter_peak(&s->meter[o ? MIX_B : MIX_A], vl * s->s_lvl[o], vr * s->s_lvl[o], bk->fall);
    float pan = bk->clk_out ? 0.0f : s->p[P_A_PAN + o * OSC_STRIDE];
    const float x0 = x[0], x1 = x[1];
    x[0] += vl * s->s_lvl[o] * (1.0f - (pan > 0 ? pan : 0));
    x[1] += vr * s->s_lvl[o] * (1.0f + (pan < 0 ? pan : 0));
    if (bk->stems) stem[0] = x[0] - x0, stem[1] = x[1] - x1; /* the voice's stem: what it adds to the mix */
    if (bk->leave >> o & 1) x[0] = x0, x[1] = x1; /* on its own output alone */
}

/* the voices against each other, vm their sounds alone: ring, vocoder and morph; gate: how open the cross rhythm is */
static inline void cross_tick(Synth *s, const Block *bk, const float *vm, float gate, float *x, float *stem)
{
    float am = vm[0], bm = vm[1];
    const float dry[2] = {x[0], x[1]};
    if (bk->ring > 0.001f) {
        float rm = am * bm * 6.0f * bk->ring;
        x[0] += rm;
        x[1] += rm;
    }
    if (bk->bank_on) {
        float voc = 0, mor = 0;
        for (int b = 0; b < bk->nb; b++) {
            float ba = band_bp(&s->bank_a[b], am, &s->bank_c[b]);
            float bb = band_bp(&s->bank_b[b], bm, &s->bank_c[b]);
            float ea = fabsf(ba), eb = fabsf(bb);
            s->env_a[b] += (ea - s->env_a[b]) * (ea > s->env_a[b] ? 0.01f : 0.0015f);
            s->env_b[b] += (eb - s->env_b[b]) * (eb > s->env_b[b] ? 0.01f : 0.0015f);
            if (bk->vocode == VOC_A_TO_B) voc += bb * bk->g_voc[b]; /* B's sound with A's spectrum */
            else if (bk->vocode == VOC_B_TO_A) voc += ba * bk->g_voc[b];
            if (bk->morph > 0.01f) mor += ba * bk->g_ma[b] + bb * bk->g_mb[b];
        }
        if (bk->vocode != VOC_OFF) {
            float h = fast_tanh(voc * 1.5f) * 0.7f;
            x[0] += bk->vamt * (h - x[0]);
            x[1] += bk->vamt * (h - x[1]);
        }
        if (bk->morph > 0.01f) {
            float mm = bk->morph * 5 > 1 ? 1 : bk->morph * 5;
            float h = mor * 1.2f;
            x[0] += mm * (h - x[0]);
            x[1] += mm * (h - x[1]);
        }
    }
    for (int c = 0; c < 2; c++) x[c] = dry[c] + bk->cross_lvl * gate * (x[c] - dry[c]); /* cross return level, opened by the cross rhythm */
    meter_peak(&s->meter[MIX_CROSS], x[0] - dry[0], x[1] - dry[1], bk->fall);
    if (bk->stems) stem[0] = x[0] - dry[0], stem[1] = x[1] - dry[1]; /* the cross-modulation's own return */
    if (bk->leave & 4) x[0] = dry[0], x[1] = dry[1];
}

/* the filter, the EQ, and the drive, fold and crush */
static inline void shape_tick(Synth *s, const Block *bk, unsigned tw, float *x)
{
    float tf = 0, tfo = 0, pre[2];
    for (int c = 0; c < 2; c++) {
        float v = x[c];
        {
            Svf *h = &s->filt_hp[c], *l = &s->filt[c];
            float v3 = v - h->ic2; /* high-pass */
            float v1 = bk->hp_c.a1 * h->ic1 + bk->hp_c.a2 * v3;
            float v2 = h->ic2 + bk->hp_c.a2 * h->ic1 + bk->hp_c.a3 * v3;
            h->ic1 = 2 * v1 - h->ic1;
            h->ic2 = 2 * v2 - h->ic2;
            float hp = v - bk->hp_k * v1 - v2;
            v3 = hp - l->ic2; /* then low-pass */
            v1 = bk->lp_c.a1 * l->ic1 + bk->lp_c.a2 * v3;
            v2 = l->ic2 + bk->lp_c.a2 * l->ic1 + bk->lp_c.a3 * v3;
            l->ic1 = 2 * v1 - l->ic1;
            l->ic2 = 2 * v2 - l->ic2;
            v += bk->filt_wet * (v2 - v);
        }
        if (bk->eq_on) { /* bass and treble shelves around 250 Hz and 3 kHz */
            s->lo_lp[c] += (v - s->lo_lp[c]) * bk->k_lo;
            s->hi_lp[c] += (v - s->hi_lp[c]) * bk->k_hi;
            v += s->lo_lp[c] * bk->g_low + (v - s->hi_lp[c]) * bk->g_high;
        }
        tf += v;
        pre[c] = v;
        if (bk->drive > 0.01f) v = fast_tanh(v * bk->dgain) * bk->dcomp; /* warm saturation */
        v = synth_fold_preview(v, bk->fold);
        tfo += v;
        x[c] = v;
    }
    s->tap[TAP_FILTER][tw] = 0.5f * tf;
    if (bk->crush > 0.01f) { /* fewer bits and a lower sample rate */
        s->crush_ph += 1.0f;
        if (s->crush_ph >= bk->chold) {
            s->crush_ph -= bk->chold;
            for (int c = 0; c < 2; c++) s->crush_hold[c] = floorf(x[c] * bk->cq + 0.5f) / bk->cq;
        }
        x[0] = s->crush_hold[0];
        x[1] = s->crush_hold[1];
        tfo = x[0] + x[1];
    }
    if (fabsf(bk->shape_lvl - 1.0f) > 0.001f) { /* shape return level: blend the dry signal back in */
        for (int c = 0; c < 2; c++) x[c] = pre[c] + bk->shape_lvl * (x[c] - pre[c]);
        tfo = x[0] + x[1];
    }
    meter_peak(&s->meter[MIX_SHAPE], x[0] - pre[0], x[1] - pre[1], bk->fall);
    s->tap[TAP_FOLD][tw] = 0.5f * tfo;
}

/* the echo: ping-pong at a dotted eighth */
static inline void echo_tick(Synth *s, const Block *bk, unsigned tw, float *x)
{
    s->dly_time_s += (bk->dtarget - s->dly_time_s) * 0.0005f;
    float rp = (float)s->dly_w - s->dly_time_s;
    while (rp < 0) rp += DLY_N;
    unsigned r0 = (unsigned)rp;
    float fr = rp - r0;
    unsigned r1 = (r0 + 1) & (DLY_N - 1);
    r0 &= DLY_N - 1;
    float d[2];
    for (int c = 0; c < 2; c++) d[c] = s->dly[r0 * 2 + c] + fr * (s->dly[r1 * 2 + c] - s->dly[r0 * 2 + c]);
    for (int c = 0; c < 2; c++) {
        s->dly_lp[c] += (d[1 - c] - s->dly_lp[c]) * 0.6f;
        s->dly[s->dly_w * 2 + c] = fast_tanh(x[c] * (bk->echo > 0.01f ? 1.0f : 0.0f) + s->dly_lp[c] * bk->dfb);
    }
    s->dly_w = (s->dly_w + 1) & (DLY_N - 1);
    float el = bk->echo * bk->echo_lvl;
    x[0] += d[0] * el;
    x[1] += d[1] * el;
    meter_peak(&s->meter[MIX_ECHO], d[0] * el, d[1] * el, bk->fall);
    s->tap[TAP_ECHO][tw] = 0.5f * (x[0] + x[1]);
}

/* the space, then the width */
static inline void space_tick(Synth *s, const Block *bk, float *x)
{
    if (bk->space > 0.01f) {
        float wl, wr;
        reverb_tick(s, x[0], x[1], &wl, &wr, bk->rsize, bk->rgains);
        float sl = bk->space * 1.2f * bk->space_lvl;
        x[0] += wl * sl;
        x[1] += wr * sl;
        meter_peak(&s->meter[MIX_SPACE], wl * sl, wr * sl, bk->fall);
    } else {
        meter_hit(&s->meter[MIX_SPACE], 0, bk->fall);
    }

    if (fabsf(bk->width - 1.0f) > 0.01f) { /* stereo width: 0 mono .. 2 extra wide */
        float mid = 0.5f * (x[0] + x[1]), side = 0.5f * (x[0] - x[1]) * bk->width;
        x[0] = mid + side;
        x[1] = mid - side;
    }
}

/* the output: DC blocker, leveller, then auto level, volume and the limiter's push into the limiter */
static inline void output_tick(Synth *s, const Block *bk, float *x, float *out)
{
    dc_block(s, x, bk->dc_r);
    leveller_track(s, x);
    s->s_vol += (bk->vol_t - s->s_vol) * bk->gate_k;
    s->lim_pre += (bk->pre_t - s->lim_pre) * bk->gate_k;
    float in_g = bk->lev_apply * s->s_vol * s->lim_pre;
    x[0] *= in_g;
    x[1] *= in_g;
    limiter_tick(s, x, bk->ceil_lin, bk->lim_rel);
    meter_hit(&s->meter[MIX_LIMIT], 1.0f - s->lim_g, bk->fall); /* gain reduction */

    /* last safety: straight up to 0.95, then a soft knee into full scale, so only true overs are shaped */
    out[0] = soft_clip(x[0]);
    out[1] = soft_clip(x[1]);
}

/* the whole output's fades: a clean slate, start and stop */
static inline void fades_tick(Synth *s, const Block *bk, float *out)
{
    if (s->clean_req || s->clean_gain < 1) { /* clean slate: 10 ms out, reset, 10 ms back in */
        float step = 1.0f / (0.01f * s->fs);
        if (s->clean_req && !s->clean_fading) s->clean_fading = 1;
        if (s->clean_fading) {
            s->clean_gain -= step;
            if (s->clean_gain <= 0) {
                s->clean_gain = 0;
                clean_now(s);
                s->clean_fading = 0;
                s->clean_req = 0;
            }
        } else {
            s->clean_gain = s->clean_gain + step > 1 ? 1 : s->clean_gain + step;
        }
        out[0] *= s->clean_gain;
        out[1] *= s->clean_gain;
    }
    if (s->run_gain < 1 || !s->running) { /* start / stop: the whole output fades in / out */
        if (s->running) s->run_gain = fminf(1.0f, s->run_gain + bk->run_step);
        else if ((s->run_gain -= bk->run_step) <= 0) s->run_gain = 0, s->clock_on = 0; /* faded out: stop */
        float g = s->run_gain * s->run_gain; /* eased: an even fade to the ear, no tail at the end */
        out[0] *= g;
        out[1] *= g;
    }
}

/* MONO + CLOCK: the sound on one side, the pulse at this beat on the other */
static inline void clock_out_tick(const Synth *s, const Block *bk, double beat, float *out)
{
    float mono = 0.5f * (out[0] + out[1]);
    double ph = fmod(beat * bk->clk_ppqn - s->lim_la / bk->clk_spp, 1.0);
    float c = s->clock_on && (ph < 0 ? ph + 1.0 : ph) * bk->clk_spp < bk->clk_w ? 0.95f : 0.0f;
    out[0] = bk->clk_left ? c : mono;
    out[1] = bk->clk_left ? mono : c;
}

void synth_process(Synth *s, const float *inA, const float *inB, float *out, int frames)
{
    const float fs = s->fs;
    const float *in[2] = {inA, inB};
    const double beat_inc = s->clock_on ? s->p[P_BPM] / 60.0 / fs * s->clock_rate : 0.0;
    Block block, *bk = &block;

    for (int b0 = 0; b0 < frames; b0 += BLOCK) {
        int n = frames - b0 < BLOCK ? frames - b0 : BLOCK;
        schedule_tick(s);
        lfo_apply(s, n);
        double beat0 = s->beat_pos;
        s->beat_pos += beat_inc * n;
        osc_control(s, 0, n);
        osc_control(s, 1, n);
        block_setup(s, bk, n);

        for (int i = b0; i < b0 + n; i++) {
            double beat = beat0 + beat_inc * (i - b0);
            unsigned tw = s->tap_w & (TAP_LEN - 1);
            float *o2 = out + i * 2;
            for (int o = 0; o < 2; o++) capture_tick(s, bk, o, in[o] + i * 2, tw);
            s->tap[TAP_STREAM][tw] = 0.5f * (s->tap[TAP_RAW_A][tw] + s->tap[TAP_RAW_B][tw]);

            Rhythm *xr = &s->rh[SEQ_X];
            int xnh;
            float xg = euclid_gate(s, SEQ_X, beat, &xnh);
            xr->gate += (xg - xr->gate) * bk->gate_k;
            const float xgate = xr->gate;
            float x[2] = {0, 0}, vm[2] = {0, 0}, sv[3][2] = {{0, 0}, {0, 0}, {0, 0}};
            /* the modulating voice runs first so it can bend the other one's pitch (FM) */
            int first = bk->fm_dir == FM_B_TO_A ? 1 : 0;
            for (int k = 0; k < 2; k++) {
                int o = k ? !first : first;
                float fmr = k && bk->fm > 0.001f ? exp2f(bk->fm * xgate * 4.0f * vm[first] * 2.0f) : 1.0f;
                voice_tick(s, bk, o, beat, fmr, tw, x, &vm[o], sv[o]);
            }
            if (s->pad_hand.pad >= 0 || s->pad_hand.step[0] != 0 || s->pad_hand.step[1] != 0) { /* a pad played by hand */
                float h[2];
                pad_next(s, &s->pad_hand, 1, PAD_MAX, h);
                x[0] += h[0], x[1] += h[1];
            }
            s->tap[TAP_VOICES][tw] = 0.5f * (x[0] + x[1]);

            cross_tick(s, bk, vm, xgate, x, sv[2]);
            stutter_tick(s, &xr->st, x); /* the cross stutter ratchets the mix from here on */
            s->tap[TAP_CROSS][tw] = 0.5f * (x[0] + x[1]);
            if (bk->str_on) strings_tick(s, &bk->str, bk->str_amt, bk->gate_k, x);
            shape_tick(s, bk, tw, x);
            echo_tick(s, bk, tw, x);
            space_tick(s, bk, x);
            output_tick(s, bk, x, o2);
            fades_tick(s, bk, o2);
            meter_peak(&s->meter[MIX_OUT], o2[0], o2[1], bk->fall);
            if (bk->stems) { /* the stems: the volume and the start / stop and clean-slate fades, then the last safety */
                float g = s->s_vol * s->clean_gain * s->run_gain * s->run_gain;
                for (int k = 0; k < 3; k++)
                    if (s->stem[k]) s->stem[k][i * 2] = soft_clip(sv[k][0] * g), s->stem[k][i * 2 + 1] = soft_clip(sv[k][1] * g);
            }
            s->tap[TAP_OUT][tw] = 0.5f * (o2[0] + o2[1]);
            if (bk->clk_out) clock_out_tick(s, bk, beat, o2);
            s->tap_w++;
        }
    }
}

void synth_tap_features(const Synth *s, int tap, float *rms, float *bright, float *crest)
{
    const float *t = s->tap[tap];
    unsigned end = s->tap_w;
    double e = 0, d = 0;
    float pk = 0, prev = t[(end - 1025) & (TAP_LEN - 1)];
    for (unsigned i = end - 1024; i != end; i++) {
        float v = t[i & (TAP_LEN - 1)];
        e += v * v;
        d += (v - prev) * (v - prev);
        prev = v;
        if (fabsf(v) > pk) pk = fabsf(v);
    }
    float r = (float)sqrt(e / 1024.0);
    *rms = r;
    *bright = r > 1e-6f ? (float)sqrt(d / 1024.0) / r : 0;
    *crest = r > 1e-6f ? pk / r : 1.4f;
}
