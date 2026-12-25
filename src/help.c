/* help.c: help for the screen you're on (MENU + Y, from anywhere), as Jaffedrone has it: what's selected and what
 * it does, then the buttons of the screen and those that work anywhere (up / down scroll them, any other button
 * closes it); and the question before quitting (a tap of MENU). Both are overlays: the music plays on underneath. */
#include "app.h"

/* ------------------------------------------------------------------ what each setting does
 * A voice's settings say the same for voice A and B, a rhythm's for A, B and the cross rhythm (help_field gives the
 * field's own). Size, Texture and Direction say what they are on each engine. */

static const char *const voice_help[OSC_STRIDE] = {
    [P_A_STATION - P_A_STATION] = "The station (or .wav file, or live feed) the voice plays. X / B step through the list; the RADIO page picks one by name.",
    [P_A_MODE - P_A_STATION] = "The engine: LIVE the broadcast as it is, LOOP a slice replayed at the voice's pitch (each pulse restarts it), WAVE a few ms as a pitched waveform, GRAIN a cloud of grains.",
    [P_A_TUNE - P_A_STATION] = "The voice's pitch in semitones, two octaves either way (LOOP, WAVE and GRAIN; MIDI keys play it).",
    [P_A_FOCUS - P_A_STATION] = "What the voice listens to: everything, only speech or only music (it ducks the rest).",
    [P_A_LEVEL - P_A_STATION] = "How loud the voice is in the mix (the MIX page's fader).",
    [P_A_MUTE - P_A_STATION] = "Mutes the voice with a short fade (L2 + A on PLAY, A on MIX).",
    [P_A_FREEZE - P_A_STATION] = "Keeps the last bar the voice heard, looped, and lets the radio go (L2 + L1 / R1 on PLAY). Freeze As says what it keeps.",
    [P_A_FREEZE_AS - P_A_STATION] = "What Freeze keeps: THE LAST BAR, looped, or THIS MOMENT, a vowel or a chord held for as long as you like (on LIVE, Pitch and L1 / R1 play it).",
    [P_A_PAN - P_A_STATION] = "Where the voice sits, left to right.",
    [P_A_DRIVE - P_A_STATION] = "Warm saturation on the voice alone, before the mix.",
    [P_A_OSC - P_A_STATION] = "An oscillator mixed into the voice (sine, triangle, saw, square): a cleaner tone, or a carrier for the cross effects.",
    [P_A_OSC_MIX - P_A_STATION] = "How much of the oscillator is heard against the radio.",
    [P_A_LFO1_WAVE - P_A_STATION] = "The LFO's shape: sine, triangle, saw up or down, square, random steps or a slow drift.",
    [P_A_LFO1_RATE - P_A_STATION] = "How fast the LFO runs, 0.02 to 20 Hz (when Sync is FREE).",
    [P_A_LFO1_SYNC - P_A_STATION] = "FREE runs at Rate; a note value (1/32 to 16 bars) locks the LFO to the tempo and the bar.",
    [P_A_LFO1_DEPTH - P_A_STATION] = "How far the LFO moves what it's sent to.",
    [P_A_LFO1_DEST - P_A_STATION] = "What the LFO moves: the voice's pitch, level, pan, size, texture, drive or osc mix, the shared filter, morph, fold, echo or space, or RADIO SCAN (round the station list).",
    [P_A_GATE_ON - P_A_STATION] = "The rhythm on or off: on, the voice sounds on its pulses; off, it plays all the time (A on PLAY).",
    [P_A_GATE_STEPS - P_A_STATION] = "The rhythm's steps: the length of its pattern (L2 + up / down on PLAY).",
    [P_A_GATE_PULSES - P_A_STATION] = "The pulses, spread as evenly as they go over the steps (X / B on PLAY).",
    [P_A_GATE_ROT - P_A_STATION] = "Turns the pattern round by this many steps (Y on PLAY).",
    [P_A_RATE - P_A_STATION] = "How long each step is, a note value of the tempo (L2 + left / right on PLAY).",
    [P_A_LENGTH - P_A_STATION] = "How long each pulse holds the voice open, from a click to the whole step.",
    [P_A_ATTACK - P_A_STATION] = "How each pulse opens: a sharp chop at 0, a swell further up.",
    [P_A_RELEASE - P_A_STATION] = "How each pulse closes: a cut at 0, a tail further up.",
    [P_A_CHANCE - P_A_STATION] = "The chance each pulse plays.",
    [P_A_STUT_ON - P_A_STATION] = "The stutter on or off: on its steps the sound is chopped into ratchets.",
    [P_A_STUT_STEPS - P_A_STATION] = "The stutter pattern's steps.",
    [P_A_STUT_PULSES - P_A_STATION] = "The steps that stutter, spread evenly over them.",
    [P_A_STUT_ROT - P_A_STATION] = "Turns the stutter pattern round.",
    [P_A_STUT_RATCHET - P_A_STATION] = "How many ratchets a stuttered step is chopped into, 2 to 8 (L2 + X / B on PLAY).",
    [P_A_STUT_MODE - P_A_STATION] = "REPEAT the first slice, REVERSE every other one, RANDOM, PITCH up an octave over the step, DROPOUT some, or SCATTER fragments of a latched sample (tap L2 latches a new one).",
    [P_A_STUT_CHANCE - P_A_STATION] = "The chance each stutter step stutters.",
};

static const char *help_field(int id)
{
    static const char *const size_h[] = {"Unused on LIVE.", "How long the loop is.",
                                         "How long a cycle of the waveform is: its pitch before Pitch moves it.",
                                         "How long each grain is.", "The most of a pad that is heard: short makes them tighter."};
    static const char *const tex_h[] = {"LIVE: a sample-rate crush, from clean to gritty.",
                                        "LOOP: how often it grabs a fresh slice by itself (0: only when you tap L2).",
                                        "WAVE: how fast it re-scans the broadcast for a new cycle.",
                                        "GRAIN: how many grains play at once.",
                                        "PADS: how often it jumps to any pad rather than the next."};
    static const char *const dir_h[] = {"Unused on LIVE.", "Forward, in reverse, or both (the loop ping-pongs).",
                                        "Forward, in reverse, or both (the cycle ping-pongs).",
                                        "Which way the grains play: forward, reversed, or either at random.",
                                        "Forward, in reverse, or every other pad backwards."};
    int voice = id >= P_A_STATION && id <= P_B_STUT_CHANCE;
    int x = id >= P_X_GATE_ON;
    if (voice || x) {
        int base = voice ? (id >= P_B_STATION ? P_B_STATION : P_A_STATION) : P_X_GATE_ON - (P_A_GATE_ON - P_A_STATION);
        int f = id - base, mode = voice ? (int)synth_get_param(syn, base + (P_A_MODE - P_A_STATION)) : 0;
        if (f == P_A_SIZE - P_A_STATION) return size_h[mode];
        if (f == P_A_TEXTURE - P_A_STATION) return tex_h[mode];
        if (f == P_A_DIR - P_A_STATION) return dir_h[mode];
        if (f >= P_A_LFO2_WAVE - P_A_STATION && f <= P_A_LFO2_DEST - P_A_STATION) f -= P_A_LFO2_WAVE - P_A_LFO1_WAVE;
        if (x && f == P_A_GATE_ON - P_A_STATION) return "The cross rhythm: on, the cross effects (morph, vocode, ring, FM) come in on its pulses; off, they stay on as set.";
        if (x && f == P_A_STUT_ON - P_A_STATION) return "The cross stutter: the mix after the cross effects, chopped into ratchets on its steps.";
        if (f >= 0 && f < OSC_STRIDE && voice_help[f]) return voice_help[f];
    }
    switch (id) {
    case P_BPM: return "The tempo of the rhythms, the synced LFOs, the echo and the clock out. SELECT taps it.";
    case P_CROSS_MUTE: return "The whole cross-modulation (vocoder, FM, ring mod, morph, converse) out of the sound, its settings kept. R2 + F2 on PLAY and RINGS (R2 + the right stick's click), or L2 + A on BLEND or the cross ring.";
    case P_ENERGY: return "One control over all the rhythms (R2 + L1 / R1 on PLAY). Below 0 the pulses thin to the beats, the stutters go and the filter closes a little; above, quiet pulses come in between, more steps ratchet and it drives harder. 0: as they are.";
    case P_SYNC: return "Wi-Fi sync with other Bricks: AUTO, LEAD or FOLLOW the tempo and the bar, or OFF.";
    case P_FADE: return "How long START takes to fade the sound in and out.";
    case P_HOP: return "When a station chosen by hand (or a scene's) comes in: at once, or on the next beat, bar or second bar.";
    case P_OUTPUT: return "STEREO, or MONO + CLOCK: the sound in mono on one side and clock pulses on the other, for modular gear.";
    case P_CLK_SIDE: return "Which side the clock pulses come out of.";
    case P_CLK_PPQN: return "Clock pulses per quarter note.";
    case P_CLK_PULSE: return "How long each clock pulse is, in ms.";
    case P_MIDI: return "The MIDI clock over USB: send it, follow one coming in, both (AUTO) or neither.";
    case P_MIDI_START: return "Follow a MIDI START / STOP coming in, or only its tempo.";
    case P_MIDI_START_OUT: return "Send START and STOP with the clock.";
    case P_MIDI_IN_DIV: return "Run at a ratio of the clock coming in.";
    case P_MIDI_OUT_DIV: return "Send the clock at a ratio of the tempo.";
    case P_VOCODE: return "Vocode: A speaks through B, or B through A.";
    case P_VOCODE_AMT: return "How much of the vocoded sound is heard.";
    case P_BANDS: return "The vocoder's bands: 5 (rough) to 34 (clear).";
    case P_FM: return "FM: one voice bends the other's pitch, this far.";
    case P_FM_DIR: return "Which voice bends which.";
    case P_RING: return "Ring modulation of the two voices.";
    case P_MORPH: return "Blends the two voices' spectra from A toward B (the Brick Pro's right stick plays it by hand).";
    case P_CONVERSE: return "Whichever voice is talking holds the floor and the other ducks, so two broadcasts take turns.";
    case P_SCAN_POOL: return "What radio scan, the left stick and the hops move among: every station, or the favourites (SELECT on RADIO).";
    case P_DIAL: return "Static and whistles while a voice moves between stations or waits for one, over its radio and into its engine.";
    case P_ROOT: return "The pitch root the voices' pitches are counted from (and the MIDI keys).";
    case P_TONE: return "One filter knob: dark (low-pass) through open to thin (high-pass). R2 + up / down on PLAY.";
    case P_RESO: return "The filter's resonance.";
    case P_LOW: return "A bass shelf, -12 to +12 dB.";
    case P_HIGH: return "A treble shelf, -12 to +12 dB.";
    case P_DRIVE: return "Warm saturation on the mix.";
    case P_FOLD: return "Wavefolding: more overtones, growling at the top (R2 + X / B on PLAY).";
    case P_CRUSH: return "Fewer bits and a lower sample rate.";
    case P_STRINGS: return "Six tuned strings that whatever is broadcast sets ringing: speech hums a chord. How much of them is heard.";
    case P_STR_CHORD: return "What the strings are tuned to, on the pitch being played (L1 / R1, Pitch Root).";
    case P_STR_RING: return "How long the strings ring, 0.1 to 12 s.";
    case P_ECHO: return "A dotted-eighth ping-pong echo: how much comes round again.";
    case P_SPACE: return "Reverb: how big the space is (R2 + Y / A on PLAY).";
    case P_WIDTH: return "Stereo width: 0 mono, 1 as it is, 2 wider.";
    case P_VOLUME: return "The master volume.";
    case P_CROSS_LEVEL: return "How loud the cross effects come back into the mix.";
    case P_SHAPE_LEVEL: return "How loud the drive, fold and crush stage comes back.";
    case P_ECHO_LEVEL: return "How loud the echo comes back (ENGINE's Echo sets its feedback).";
    case P_SPACE_LEVEL: return "How loud the reverb comes back (ENGINE's Space sets its size).";
    case P_LIMIT: return "How hard the mix is pushed into the limiter, 0 to +18 dB.";
    case P_LIM_RELEASE: return "How fast the limiter lets go.";
    case P_LIM_CEILING: return "The output's ceiling: nothing goes over it.";
    case P_AUTO_LEVEL: return "How much of the leveller is applied: it keeps the loudness steady so the radio comes through.";
    case P_M_CHOP: return "Macro: shorter, harder gates on both voices, then their stutters coming in more and more often. 0 changes nothing.";
    case P_M_DRIFT: return "Macro: a slow tape wobble on both voices' pitch, size and pan, and the filter. 0 changes nothing.";
    case P_M_DIRT: return "Macro: drive, then fold, then crush, and each voice's own drive. 0 changes nothing.";
    case P_M_AIR: return "Macro: more echo, more space, wider. 0 changes nothing.";
    case P_M_BLEND: return "Macro: the voices into each other: morph, converse, a little ring and FM. 0 changes nothing.";
    case P_F1_DEST: case P_F2_DEST:
        return "What this follower moves with its input's level (AUDIO's Follower In): an effect, a macro, a voice's level or pitch.";
    case P_F1_DEPTH: case P_F2_DEPTH: return "How far a loud input moves it; negative moves it down (a voice's level: ducking).";
    case P_F1_SPEED: case P_F2_SPEED: return "How fast it follows: FAST for each hit, SLOW for the swell of a phrase.";
    }
    return "";
}

static const char *audio_row_help(int r)
{
    int id = ar_param(r);
    if (id >= 0) return help_field(id);
    switch (r) {
    case AR_OUT: return "Where the sound goes: the speaker and headphones, or a USB audio interface in the top port.";
    case AR_IN: return "The USB interface the INPUT station listens to.";
    case AR_OUTPAIR: return "The interface's output pair the mix comes out of.";
    case AR_INPAIR: return "The interface's input pair INPUT hears.";
    case AR_MC: return "The routing page (A): the mix and the stems (voice A, voice B, the morph) on the interface's outputs.";
    case AR_BUFFER: return "The audio buffer: smaller is quicker to answer, larger is safer from drop-outs.";
    case AR_LATENCY: return "A: a click out and back through a cable from the output to the input, to measure the delay.";
    case AR_GAIN: return "How loud the input comes in (L2: 1 dB steps).";
    case AR_INMODE: return "Which of the input's channels are used: both, left or right alone, or the two summed.";
    case AR_HUM: return "Notches for mains hum (50 or 60 Hz and three harmonics).";
    case AR_LOWCUT: return "A low cut on the input, for rumble and handling noise.";
    case AR_GATE: return "A noise gate on the input: quiet between sounds.";
    case AR_FOLLOW1: case AR_FOLLOW2:
        return "The input whose level this follower follows: MAIN IN (voice A's input) or one channel. MOD sets what it moves.";
    case AR_REC: return "A: record what you hear to rec/ as a 24-bit WAV (again: stop). MENU + A does it from anywhere.";
    case AR_REC_STEMS: return "Also record voice A, voice B and the cross stage, each in a file of its own beside the mix.";
    case AR_REC_STATION: return "A finished recording joins the station list, so a voice can loop or slice it at once.";
    case AR_REC_BACK: return "Keep the last 15, 30 or 60 s heard in memory: a recording starts that far back, with the moment you just heard.";
    case AR_CHECK: return "A: try every station in the background, three at a time. The silent ones are marked DEAD (their own group on RADIO); the next check that hears one clears it.";
    case AR_STICK_L: return "The Brick Pro's left stick walks the stations (across voice A, up / down voice B), faster the further it's pushed. Let go: SPRING BACK glides the voice back to its own station; STAY keeps the station it was left on. L2 + the stick's click puts the voices back on the stations they had before.";
    case AR_STICK_R: return "The Brick Pro's right stick moves morph (across) and the filter (up / down), faster the further it's pushed; the crossfader in RAW, the scene morph on SCENES; on PLAY's macro row, the selected macro (up / down) and the one to its right (across). Let go: SPRING BACK puts them back; STAY leaves the settings where they are (saved, MENU + L1 undoes). L2 + the stick's click puts them back to before the stick moved them.";
    case AR_LOST: return "When a station drops and hasn't come back after three tries: WAIT for it (it's tried every 15 s), or HOP on to the next station of the scan pool.";
    case AR_MIDIMAP: return "The CCs that move the settings (MIDI learn changes them: R2 on a setting). A: RadioScan's own back.";
    case AR_LOG: return "The performance log in log.txt: OFF, BASIC every 10 s, DETAIL every second.";
    }
    return "";
}

/* ------------------------------------------------------------------ the buttons: "keys|what", NULL ends a list */

static const char *const help_any[] = {
    "START|start / stop (a tap)",
    "START + L1/R1|previous / next page (PLAY, RINGS, RADIO ...)",
    "SELECT|tap tempo",
    "START + up|drop the ANCHOR: this sound, to come back to",
    "START + down|back to it on the bar (again: and out)",
    "F1|new patterns on all six rings",
    "F2|dice on the sound",
    "L2 + stick click|put back what it moved (Brick Pro)",
    "MENU + L1/R1|undo / redo (settings, dice, scenes)",
    "MENU + A|record (again: stop)",
    "MENU + START|clean slate",
    "MENU + SELECT|RAW in / out",
    "MENU + Y|this help",
    "hold MENU|the audio pop-up",
    "MENU|quit (it asks first)",
    NULL};

static const char *const help_front[] = {
    "d-pad|the stations, the macros, the scenes",
    "station: A|a short list of stations for it",
    "station: X / B|its level (L2: fine)",
    "station: Y|the dice: another station",
    "station: L2 + A|mute it",
    "START + A|its settings, in a pop-up",
    "START + B|its ring, on the RINGS page",
    "macro: X / B|more / less (A all / none)",
    "macro: Y|the dice (L2 + Y: a nudge)",
    "macro: START+A|what it moves (BLEND: morph, vocode ...)",
    "macro: stick|up/down it, across the next (Pro)",
    "BLEND: stick|up/down it, across the morph (Pro)",
    "BLEND: L2 + A|mute the cross",
    "scene: A|recall it (on CHANGE's line)",
    "scene: X / Y|save into it / clear it (twice)",
    "scene: B|name it",
    "scene: L2 + A|try the next starting point",
    "START + R1|the RINGS: rhythms and stages",
    NULL};

/* on both of PLAY's pages */
static const char *const help_hands[] = {
    "tap L2|grab a fresh slice (PADS: cut new pads)",
    "L2 + L1 / R1|freeze voice A / B",
    "L1 / R1|pitch down / up an octave",
    "R2 + d-pad|filter (up/down), morph (l/r)",
    "R2 + X / B|fold more / less",
    "R2 + Y / A|space less / more",
    "R2 + L1 / R1|ENERGY: thinner / busier (held: on)",
    "R2 + SELECT|hop both stations",
    "R2 + F2|mute the cross (stick click, Pro)",
    "right stick|morph (l/r), filter (up/down) (Pro)",
    "START + X|the pads",
    "START + Y|the step editor",
    NULL};

static const char *const help_tune[] = {
    "up / down|the stations (L1 / R1: ten)",
    "left / right|favourites, recent or all of them",
    "A|play it, and close",
    "X|play it, and stay to try another",
    "SELECT|favourite or not",
    "B|close",
    NULL};

static const char *const help_play[] = {
    "d-pad|the ring or stage beside, above, below",
    "X / B|more / fewer pulses (stage: more/less)",
    "A|rhythm on / off",
    "Y|the dice: a new pattern",
    "START + A|its settings, in a pop-up",
    "START + B|its section on the RHYTHM page",
    "L2 + A|mute the voice (stutter: its mode)",
    "L2 + up/down|steps",
    "L2 + left/rt|rate: 1/4, 1/8, 1/16, 1/32",
    "L2 + X / B|gate longer / shorter (stutter: ratchets)",
    "L2 + Y|turn the pattern a step",
    "stage: L2 + Y|mutate it (hold: on and on)",
    NULL};

static const char *const help_popup[] = {
    "d-pad|move round the settings",
    "X / B|change the selected one (L2: fine)",
    "Y|dice on its section",
    "A|on MORE, the rest; on Station, the list",
    "A elsewhere|close it (or START + A again)",
    NULL};

static const char *const help_pads[] = {
    "d-pad|the pads",
    "A|play it, over the radio",
    "L1 / R1|cut and keep from voice A / B",
    "X|keep the voice's sound in it, locked",
    "Y|cut the voice into all the unlocked ones",
    "L2 + Y|the pads before that, and back",
    "SELECT|lock it or not (a cut leaves it)",
    "R2|the voice plays them, or LIVE",
    "B|close",
    NULL};

static const char *const help_steps[] = {
    "d-pad|the rhythms and their steps",
    "A|the step on / off",
    "X / B|the chosen lock, up / down",
    "SELECT|which lock: chance, level ...",
    "Y|the dice: new steps",
    "R1|tap a step in as it plays",
    "hold L1|erase the steps as they pass",
    "L2 + left/rt|turn the rhythm a step",
    "L2 + up/down|longer / shorter",
    "L2 + A|even again (a Euclidean pattern), or steps",
    "L2 + Y|clear the step's locks",
    "L2 + L1 / R1|copy / paste its locks (again: all)",
    "START|start / stop",
    "START + Y|close (or MENU)",
    NULL};

static const char *const help_edit[] = {
    "L1 / R1|previous / next page",
    "d-pad|move round the page (two columns)",
    "X / B|change the setting (L2: fine steps)",
    "Y|dice on the section",
    "L2 + Y|mutate the section (hold: on and on)",
    "A|MORE: the section's finer settings",
    "A on Station|a short list of stations for the voice",
    "tap L2|grab a fresh slice for its voice",
    "R2|MIDI learn on the setting",
    "START + A|back to PLAY",
    NULL};

static const char *const help_radio[] = {
    "up / down|the stations",
    "left / right|the next group (listed: a page)",
    "L2 + left/rt|the view: listed, kind, format, recent",
    "L2 + up/down|move the station in the list",
    "L2 + Y|find by name (again: the next)",
    "L2 + X|check every station (again: stop)",
    "A / B|the station to voice A / B",
    "SELECT|favourite or not",
    "Y|add a URL",
    "X twice|let the station go",
    "tap L2|its kind: voice / music / sound",
    "R2|scan the directory",
    NULL};

static const char *const help_mix[] = {
    "left / right|the controls",
    "up / down|set it (hold B: fine)",
    "A|mute the voice",
    "Y|back to the default",
    "R2|MIDI learn on the control",
    NULL};

static const char *const help_scenes[] = {
    "d-pad|scenes, steps, settings, morph",
    "A|recall the scene (on CHANGE's line)",
    "L2 + A|try the next starting point",
    "X|save the sound into it (twice over one)",
    "Y twice|clear it",
    "B|name it",
    "step: X / B|its scene (L2: its bars)",
    "step: A|play from it (again: stop)",
    "step: Y|take the step out",
    "MORPH: X / B|scenes, amount (L2 fine), CC",
    "MORPH CC: R2|MIDI learn its CC from a knob",
    "MORPH: A|to the other end",
    "right stick|across: the morph (Brick Pro)",
    NULL};

static const char *const help_audio[] = {
    "up / down|the rows",
    "A|open a section; a row's action",
    "left / right|change it (X / B too)",
    "R2|MIDI learn on a TIME row",
    NULL};

static const char *const help_raw[] = {
    "left / right|the fader (hold B: slowly)",
    "L1 / R1|fade to A / B",
    "A|fade across",
    "Y|to the centre",
    "up / down|the fade time",
    "L2 + up/down|station A",
    "R2 + up/down|station B",
    NULL};

/* ------------------------------------------------------------------ what's selected */

static int help_back; /* what closing it goes back to: the PADS or the STEPS pop-up, or none */
static char sel_name[96], sel_what[400], sel_where[24];

static void param_context(int id)
{
    char v[48];
    param_format_ctx(id, synth_params(syn), v, sizeof v);
    const char *sec = param_section(id);
    snprintf(sel_name, sizeof sel_name, "%s %s: %s", sec, param_label(id, synth_params(syn)), v);
    snprintf(sel_what, sizeof sel_what, "%s", help_field(id));
}

static void context(void)
{
    sel_name[0] = sel_what[0] = 0;
    if (ui.overlay == OV_PADS) {
        snprintf(sel_where, sizeof sel_where, "THE PADS");
        pads_help(sel_name, sizeof sel_name, sel_what, sizeof sel_what);
        return;
    }
    if (ui.overlay == OV_STEPS) {
        snprintf(sel_where, sizeof sel_where, "THE STEPS");
        steps_help(sel_name, sizeof sel_name, sel_what, sizeof sel_what);
        return;
    }
    if (ui.overlay == OV_TUNE) {
        snprintf(sel_where, sizeof sel_where, "THE STATIONS");
        int i = tune_station();
        if (i >= 0) snprintf(sel_name, sizeof sel_name, "%s", stations.items[i].name), snprintf(sel_what, sizeof sel_what, "%s", stations.items[i].url);
        return;
    }
    if (play_popup_open()) {
        snprintf(sel_where, sizeof sel_where, "PLAY'S POP-UP");
        int id = play_popup_param();
        if (id >= 0) param_context(id);
        return;
    }
    if (on_front()) {
        snprintf(sel_where, sizeof sel_where, "PLAY");
        if (ui.macro >= 0) param_context(P_M_CHOP + ui.macro);
        else front_help(sel_name, sizeof sel_name, sel_what, sizeof sel_what);
        return;
    }
    if (ui.screen == SCR_PLAY) {
        snprintf(sel_where, sizeof sel_where, "THE RINGS");
        if (ui.stage >= 0) {
            static const char *const st[5] = {"THE CROSS STAGE", "THE FILTER AND THE STRINGS", "DRIVE, FOLD, CRUSH", "THE ECHO", "THE SPACE"};
            static const char *const wh[5] = {
                "Where the two voices meet: vocode, FM, ring, morph and converse. X / B: more or less of it; START + A: all of them.",
                "One knob from dark through open to thin, with resonance. X / B move it; START + A: all of it, and the tuned strings before it.",
                "Saturation, wavefolding and the bit and rate crush. X / B: more or less.",
                "A ping-pong echo in time. X / B: more or less.",
                "The reverb and the stereo width. X / B: more or less."};
            snprintf(sel_name, sizeof sel_name, "%s", st[ui.stage]);
            snprintf(sel_what, sizeof sel_what, "%s", wh[ui.stage]);
            return;
        }
        int q = ui.cell, v = SEQ_VOICE(q), stut = q >= SEQ_SA;
        int on = (int)synth_get_param(syn, SEQ_PARAM(q, 0)), steps = (int)synth_get_param(syn, SEQ_PARAM(q, 1));
        int pulses = synth_hits(syn, q);
        snprintf(sel_name, sizeof sel_name, "%s %s: %s, %d of %d steps", v == SEQ_X ? "THE CROSS" : v ? "VOICE B'S" : "VOICE A'S",
                 stut ? "STUTTER" : "RHYTHM", on ? "on" : "off", pulses, steps);
        snprintf(sel_what, sizeof sel_what, "%s", stut ? "Its steps chop the sound into ratchets (L2 + A: the mode, L2 + X / B: how many)."
                                            : v == SEQ_X ? "Brings the cross effects in on its pulses."
                                                         : "The voice sounds on its pulses: a Euclidean pattern of pulses spread over steps.");
        return;
    }
    if (ui.screen == SCR_RAW) {
        snprintf(sel_where, sizeof sel_where, "RAW");
        snprintf(sel_name, sizeof sel_name, "THE TWO STATIONS, AS THEY ARRIVE");
        snprintf(sel_what, sizeof sel_what, "One crossfader and nothing else: no engine, effects, leveller or limiter. At one end that station comes out sample for sample as it was decoded.");
        return;
    }
    snprintf(sel_where, sizeof sel_where, "%s", tab_names[ui.tab]);
    if (ui.tab == TAB_RADIO) {
        if (!stations.count) return;
        const Station *s = &stations.items[ui.radio_sel];
        int f = station_format(s);
        snprintf(sel_name, sizeof sel_name, "%s", s->name);
        snprintf(sel_what, sizeof sel_what, "%s%s%s%s%s. %s", s->cat ? category_names[s->cat] : "no kind", f ? ", " : "",
                 f ? sfmt_names[f] : "", s->fav ? ", a favourite" : "", s->dead ? ", DEAD at the last check" : "", s->url);
        return;
    }
    if (ui.tab == TAB_SCENES) {
        scenes_help(sel_name, sizeof sel_name, sel_what, sizeof sel_what);
        return;
    }
    if (ui.tab == TAB_AUDIO) {
        int r = ui.sel[TAB_AUDIO];
        if (r <= 0 || r >= AR_COUNT) return;
        char v[96];
        audio_row_value(r, v, sizeof v);
        snprintf(sel_name, sizeof sel_name, "%s: %s", ar_name(r), v);
        snprintf(sel_what, sizeof sel_what, "%s", audio_row_help(r));
        return;
    }
    int id = ui.tab == TAB_MIX ? learn_target() : selected_param();
    if (id >= 0) param_context(id);
}

/* ------------------------------------------------------------------ the page */

#define HELP_MAX 80
static const char *help_lines[HELP_MAX];
static int help_n, help_top, help_rows;

static void help_add(const char *head, const char *const *l)
{
    if (help_n < HELP_MAX) help_lines[help_n++] = head;
    for (; *l && help_n < HELP_MAX; l++) help_lines[help_n++] = *l;
}

void help_open(void)
{
    help_n = help_top = 0;
    help_back = ui.overlay == OV_PADS || ui.overlay == OV_STEPS || ui.overlay == OV_TUNE ? ui.overlay : OV_NONE;
    context();
    static char here_head[48]; /* kept: help_lines points at it */
    snprintf(here_head, sizeof here_head, "#BUTTONS ON %s", sel_where);
    if (help_back == OV_PADS) help_add(here_head, help_pads);
    else if (help_back == OV_STEPS) help_add(here_head, help_steps);
    else if (help_back == OV_TUNE) help_add(here_head, help_tune);
    else if (play_popup_open()) help_add(here_head, help_popup), help_add("#ON PLAY", ui.rings ? help_play : help_front), help_add("#ON BOTH OF PLAY'S PAGES", help_hands);
    else if (ui.screen == SCR_PLAY) help_add(here_head, ui.rings ? help_play : help_front), help_add("#ON BOTH OF PLAY'S PAGES", help_hands);
    else if (ui.screen == SCR_RAW) help_add(here_head, help_raw);
    else help_add(here_head, ui.tab == TAB_RADIO ? help_radio : ui.tab == TAB_MIX ? help_mix : ui.tab == TAB_SCENES ? help_scenes
                                 : ui.tab == TAB_AUDIO ? help_audio : help_edit);
    help_add("#ANYWHERE", help_any);
    ui.overlay = OV_HELP;
}

void help_input(int b)
{
    if (b == B_UP) { if (help_top > 0) help_top--; return; }
    if (b == B_DOWN) { if (help_top + help_rows < help_n) help_top++; return; }
    if (b == B_LEFT || b == B_L1) { help_top = help_top > help_rows ? help_top - help_rows : 0; return; }
    if (b == B_RIGHT || b == B_R1) {
        help_top += help_rows;
        if (help_top > help_n - help_rows) help_top = help_n > help_rows ? help_n - help_rows : 0;
        return;
    }
    ui.overlay = help_back; /* anything else closes it */
}

/* text in lines of at most w characters, split at spaces; returns the y below it */
static int wrap_text(int x, int y, const char *t, int w, Uint32 c, int max_lines)
{
    char line[96];
    for (int n_lines = 0; *t && n_lines < max_lines; n_lines++) {
        int n = 0, cut = -1;
        while (t[n] && n < w) {
            if (t[n] == ' ') cut = n;
            n++;
        }
        if (t[n] && cut > 0) n = cut;
        snprintf(line, sizeof line, "%.*s", n, t);
        text(x, y, line, c, 0);
        y += 19;
        t += n;
        while (*t == ' ') t++;
    }
    return y;
}

void draw_help(void)
{
    fill(16, 16, SCREEN_W - 32, SCREEN_H - 32, C_BG);
    fill(16, 16, SCREEN_W - 32, 1, C_PANEL2), fill(16, SCREEN_H - 17, SCREEN_W - 32, 1, C_PANEL2);
    char hd[48];
    snprintf(hd, sizeof hd, "HELP: %s", sel_where);
    text(32, 24, hd, C_LEAF, 0);
    text_right(SCREEN_W - 32, 24, "up/down more   any other key closes", C_DIM, 0);
    int y = 50;
    if (sel_name[0]) {
        fill(24, y - 3, SCREEN_W - 48, 22, C_SEL);
        text(32, y, sel_name, C_TEXT, 57);
        y += 26;
        y = wrap_text(32, y, sel_what, 57, C_DIM, 5) + 6;
    }
    int top = y, bottom = SCREEN_H - 24;
    help_rows = (bottom - top) / 19;
    if (help_top > help_n - help_rows) help_top = help_n > help_rows ? help_n - help_rows : 0;
    for (int r = 0; r < help_rows && help_top + r < help_n; r++) {
        const char *l = help_lines[help_top + r];
        int yy = top + r * 19;
        if (l[0] == '#') { text(32, yy, l + 1, C_AMBER, 0); continue; }
        const char *bar = strchr(l, '|');
        char key[40];
        snprintf(key, sizeof key, "%.*s", (int)(bar - l), l);
        text(40, yy, key, C_LEAF, 0);
        text(40 + 16 * FONT_W, yy, bar + 1, C_TEXT, 41);
    }
    if (help_n > help_rows) { /* where in the list */
        int h = help_rows * 19;
        fill(SCREEN_W - 26, top, 1, h, C_PANEL);
        fill(SCREEN_W - 27, top + help_top * h / help_n, 3, help_rows * h / help_n, C_PANEL2);
    }
}

/* ------------------------------------------------------------------ leaving */

void quit_ask(void)
{
    ui.overlay = OV_QUIT;
}

void quit_input(int b)
{
    if (b == B_A) { ui.running = 0; return; }
    if (b == B_B || b == B_MENU || b == B_Y || b == B_X) ui.overlay = OV_NONE;
}

void draw_quit(void)
{
    int w = 360, h = 120, x = (SCREEN_W - w) / 2, y = (SCREEN_H - h) / 2;
    fill(x, y, w, h, C_BG);
    fill(x, y, w, 2, C_AMBER), fill(x, y + h - 2, w, 2, C_AMBER), fill(x, y, 2, h, C_AMBER), fill(x + w - 2, y, 2, h, C_AMBER);
    text_center(SCREEN_W / 2, y + 22, "leave RadioScan?", C_TEXT, 0);
    text_center(SCREEN_W / 2, y + 48, rec_active() ? "the recording will be saved" : "your settings are kept", C_DIM, 0);
    text_center(SCREEN_W / 2, y + 82, "A leave     B stay", C_TEXT, 0);
}
