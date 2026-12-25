/* midimap.c: USB MIDI on the main thread: the CC map and MIDI learn (midimap.txt), notes and bend. */
#include "app.h"
#include "safefile.h"

/* ================================================================== MIDI
 * Notes on channel 1 play voice A's pitch, on channel 2 voice B's: middle C (60) is the voice's own PITCH, each key
 * a semitone from it. While keys are held the voice follows the last one; with all let go it goes back to its PITCH.
 * The important voice, engine and mix settings each have a CC, on any channel and from any page. The numbers are
 * ones MIDI leaves free (and the mod wheel, CC 1, for the scene morph): 14-25 voice A, 102-113 voice B (the same order), 3 / 9 their rhythms on and off, 75-79 the macros,
 * 92 ENERGY, 93 the cross on / off, 80 the strings, 81 / 82 the pads voice A / B plays, 83 the dial's static, and
 * 26-31, 85-90 and 114-119 the engine and mix. A CC's 0-127 spans the setting's range, along its own curve (a
 * size or rate steps evenly in octaves); a choice or an on / off takes the nearest. */
#define V(o, F) (P_A_##F + (o) * OSC_STRIDE)
static const struct {
    unsigned char cc;
    short id;
} midi_cc_default[] = {
    {1, MIDI_MORPH}, /* the mod wheel: the SCENES page's morph */
    {3, P_A_GATE_ON},    {9, P_B_GATE_ON},
    {14, V(0, MODE)},    {15, V(0, TUNE)},    {16, V(0, SIZE)},    {17, V(0, TEXTURE)},  {18, V(0, DIR)},
    {19, V(0, FOCUS)},   {20, V(0, LEVEL)},   {21, V(0, MUTE)},    {22, V(0, PAN)},      {23, V(0, DRIVE)},
    {24, V(0, OSC)},     {25, V(0, OSC_MIX)},
    {26, P_MORPH},       {27, P_TONE},        {28, P_RESO},        {29, P_FM},           {30, P_RING},
    {31, P_CONVERSE},    {85, P_VOCODE},      {86, P_VOCODE_AMT},  {87, P_DRIVE},        {88, P_FOLD},
    {75, P_M_CHOP},      {76, P_M_DRIFT},     {77, P_M_DIRT},      {78, P_M_AIR},        {79, P_M_BLEND},
    {89, P_CRUSH},       {90, P_ECHO},
    {92, P_ENERGY},      {93, P_CROSS_MUTE},      {80, P_STRINGS},     {81, V(0, PAD)},     {82, V(1, PAD)},    {83, P_DIAL},
    {102, V(1, MODE)},   {103, V(1, TUNE)},   {104, V(1, SIZE)},   {105, V(1, TEXTURE)}, {106, V(1, DIR)},
    {107, V(1, FOCUS)},  {108, V(1, LEVEL)},  {109, V(1, MUTE)},   {110, V(1, PAN)},     {111, V(1, DRIVE)},
    {112, V(1, OSC)},    {113, V(1, OSC_MIX)},
    {114, P_SPACE},      {115, P_WIDTH},      {116, P_VOLUME},     {117, P_BPM},         {118, P_LOW},
    {119, P_HIGH},
};
#undef V
#define NMIDI_CC ((int)(sizeof midi_cc_default / sizeof midi_cc_default[0]))
int midimap_default_count(void) { return NMIDI_CC; }

/* The CCs in use: RadioScan's own above, unless MIDI LEARN has changed them (R2 on a setting, then move a knob), kept
 * in midimap.txt ("cc <number> <setting's key>" a line, "scene_morph" for the morph; the file is the whole map). A setting has one CC, on any
 * channel; the AUDIO page's MIDI MAP puts RadioScan's back. */

void midimap_default(void)
{
    for (int c = 0; c < 128; c++) midi_map[c] = -1;
    for (int i = 0; i < NMIDI_CC; i++) midi_map[midi_cc_default[i].cc] = midi_cc_default[i].id;
}

const char *midimap_target_name(int id)
{
    return id == MIDI_MORPH ? "the morph" : param_label(id, synth_params(syn));
}

static const char *target_key(int id) { return id == MIDI_MORPH ? "scene_morph" : param_info[id].key; }

int midimap_save(void)
{
    SafeFile sf; /* (no flush: this thread reads the MIDI) */
    FILE *f = safe_open(&sf, midimap_path);
    if (!f) { toast("could not save midimap.txt"); return 0; }
    fprintf(f, "# RadioScan's MIDI map: cc <number> <setting>, any channel (MIDI LEARN writes it; delete it for the default)\n");
    for (int c = 0; c < 128; c++)
        if (midi_map[c] >= 0) fprintf(f, "cc %d %s\n", c, target_key(midi_map[c]));
    for (int i = 0; i < NMIDI_CC; i++) /* a default taken away (learn's "no CC"), so it isn't put back as new */
        if (midimap_cc_of(midi_cc_default[i].id) < 0) fprintf(f, "nocc %s\n", target_key(midi_cc_default[i].id));
    if (safe_close(&sf, 0)) return 1;
    toast("could not save midimap.txt");
    return 0;
}

void midimap_load(void)
{
    snprintf(midimap_path, sizeof midimap_path, "%s/midimap.txt", app_dir);
    midimap_default();
    FILE *f = fopen(midimap_path, "r");
    if (!f) return;
    for (int c = 0; c < 128; c++) midi_map[c] = -1;
    char l[256], key[96];
    static unsigned char said[MIDI_MORPH + 1];
    memset(said, 0, sizeof said);
    int cc, n = 0;
    while (fgets(l, sizeof l, f)) {
        int nocc = sscanf(l, "nocc %95s", key) == 1, yes = sscanf(l, "cc %d %95s", &cc, key) == 2 && cc >= 0 && cc < 128;
        if (nocc || yes)
            for (int i = 0; i <= MIDI_MORPH; i++)
                if (!strcmp(target_key(i), key)) {
                    said[i] = 1;
                    if (yes) midi_map[cc] = (short)i, n++;
                }
    }
    fclose(f);
    /* defaults newer than the file (the morph's mod wheel, the macros' 75-79): theirs, where the CC is free */
    for (int i = 0; i < NMIDI_CC; i++)
        if (!said[midi_cc_default[i].id] && midi_map[midi_cc_default[i].cc] < 0)
            midi_map[midi_cc_default[i].cc] = midi_cc_default[i].id;
    fprintf(stderr, "radioscan: MIDI map from midimap.txt, %d CCs\n", n);
}

/* the CC a setting answers to, or -1 */
int midimap_cc_of(int id)
{
    for (int c = 0; c < 128; c++)
        if (midi_map[c] == id) return c;
    return -1;
}

/* MIDI LEARN: R2 on a setting (EDIT's settings pages and MIX) waits for a CC; R2 again lets it be, X forgets the
 * setting's CC */
int learn_id = -1;
void learn_toggle(int id)
{
    if (id < 0) return;
    learn_id = learn_id == id ? -1 : id;
    if (learn_id >= 0) toast("MIDI LEARN: move a knob for %s  (R2: cancel, X: no CC)", midimap_target_name(id));
    else toast("MIDI LEARN off");
}
/* a target's CC is this one now (-1: none), and its only one; midimap.txt keeps it */
int midimap_assign(int id, int cc)
{
    for (int c = 0; c < 128; c++)
        if (midi_map[c] == id) midi_map[c] = -1;
    if (cc >= 0 && cc < 128) midi_map[cc] = (short)id;
    return midimap_save();
}

void learn_forget(void)
{
    if (midimap_assign(learn_id, -1)) toast("%s: no CC", midimap_target_name(learn_id));
    learn_id = -1;
}

void midimap_reset(void)
{
    unlink(midimap_path);
    midimap_default();
    learn_id = -1;
    ev("MIDI map: RadioScan's own");
}

int midimap_count(void)
{
    int n = 0;
    for (int c = 0; c < 128; c++) n += midi_map[c] >= 0;
    return n;
}

/* a setting stepped in whole numbers: a choice, or a count */
static int param_whole(int id)
{
    const ParamInfo *pi = &param_info[id];
    return pi->choices || (!pi->log && pi->step >= 1.0f);
}

static float midi_cc_value(int id, int v)
{
    const ParamInfo *pi = &param_info[id];
    float x = v / 127.0f;
    if (pi->log && pi->min > 0) return pi->min * powf(pi->max / pi->min, x);
    float y = pi->min + (pi->max - pi->min) * x;
    return param_whole(id) ? roundf(y) : y;
}

static int midi_cc(int ch, int cc, int v)
{
    (void)ch;
    if (cc < 0 || cc > 127) return 0;
    if (learn_id >= 0) { /* MIDI LEARN: this CC is the setting's now, and its only one */
        if (midimap_assign(learn_id, cc)) toast("CC %d: %s", cc, midimap_target_name(learn_id));
        ev("MIDI LEARN: CC %d is %s", cc, target_key(learn_id));
        learn_id = -1;
        return 1;
    }
    int id = midi_map[cc];
    if (id < 0) return 0;
    if (id == MIDI_MORPH) { /* the scene morph (the mod wheel unless learnt elsewhere) */
        if (morph_ready()) morph_set(v / 127.0f);
        return 1;
    }
    float x = midi_cc_value(id, v);
    if (id == P_BPM && (sync_status()->following || midi_following())) return 1; /* the lead unit sets the tempo */
    if (x != synth_get_param(syn, id)) {
        synth_set_param(syn, id, x);
        ui.dirty_settings = 1;
    }
    return 1;
}

/* each voice's held keys, oldest first, and its PITCH before the first */
static struct {
    int n;
    unsigned char key[16];
    float base;
} midi_keys[2];

static float midi_bend[2]; /* each voice's pitch bend, in semitones (two either way) */

static void midi_pitch(int o)
{
    int id = P_A_TUNE + o * OSC_STRIDE;
    float t = midi_keys[o].n ? midi_keys[o].base + (midi_keys[o].key[midi_keys[o].n - 1] - 60) : midi_keys[o].base;
    synth_set_param(syn, id, t + midi_bend[o]); /* clamped to the setting's two octaves */
}

static void midi_note(int o, int key, int on)
{
    if (o < 0 || o > 1) return;
    typeof(midi_keys[0]) *h = &midi_keys[o];
    int was_held = h->n > 0;
    for (int i = 0; i < h->n; i++) /* a key already held moves to the end, or goes */
        if (h->key[i] == key) {
            memmove(&h->key[i], &h->key[i + 1], (size_t)(h->n - i - 1));
            h->n--;
            break;
        }
    if (on) {
        if (!h->n) h->base = synth_get_param(syn, P_A_TUNE + o * OSC_STRIDE) - midi_bend[o];
        if (h->n == (int)sizeof h->key) memmove(&h->key[0], &h->key[1], (size_t)--h->n);
        h->key[h->n++] = (unsigned char)key;
    } else if (!h->n && !was_held)
        return; /* a key let go that wasn't held: the PITCH stays as it is */
    midi_pitch(o);
}

/* what MIDI has brought since the last frame (main thread) */
void midi_drain(void)
{
    char note[48];
    while (midi_take_notice(note, sizeof note)) {
        toast("%s", note);
        ev("%s", note);
    }
    int kind, ch, a, b;
    while (midi_take(&kind, &ch, &a, &b)) {
        if (kind == 0xb0 && (a == 120 || a == 123)) { /* all sound / notes off: every key let go */
            for (int o = 0; o < 2; o++)
                if (midi_keys[o].n) midi_keys[o].n = 0, midi_pitch(o);
        } else if (kind == 0xb0) midi_cc(ch, a, b);
        else if (kind == 0xc0) { /* program 1-8: the scenes, as A on SCENES; the rest are for something else */
            if (a < SCENES) scene_recall(a);
        }
        else if (kind == 0xe0 && ch < 2) { /* pitch bend: two semitones either way, on the voice's pitch */
            float was = midi_bend[ch];
            int v = ((b << 7) | a) - 8192;
            midi_bend[ch] = v / (v > 0 ? 8191.0f : 8192.0f) * 2.0f; /* all the way up: two exactly */
            if (!midi_keys[ch].n) midi_keys[ch].base = synth_get_param(syn, P_A_TUNE + ch * OSC_STRIDE) - was;
            midi_pitch(ch);
        } else if (ch < 2 && (kind == 0x90 || kind == 0x80)) midi_note(ch, a, kind == 0x90);
    }
    midi_tick();
}

/* the implementation chart's CC table, as Markdown (--midi-chart) */
int midi_chart(void)
{
    printf("| CC | Setting | Range |\n|---|---|---|\n");
    for (int i = 0; i < NMIDI_CC; i++) {
        int id = midi_cc_default[i].id;
        if (id == MIDI_MORPH) {
            printf("| %d | Scene morph (SCENES) | 0 to 1, from MORPH FROM to MORPH TO |\n", midi_cc_default[i].cc);
            continue;
        }
        const ParamInfo *pi = &param_info[id];
        const char *who = id >= P_A_STATION && id < P_B_STATION ? "Voice A " : id >= P_B_STATION && id < P_BPM ? "Voice B " : "";
        printf("| %d | %s%s | ", midi_cc_default[i].cc, who, pi->label);
        if (pi->choices) {
            int n = (int)(pi->max - pi->min) + 1;
            for (int k = 0; k < n; k++) {
                int lo = k == 0 ? 0 : (int)ceilf((k - 0.5f) * 127.0f / (n - 1)), hi = k == n - 1 ? 127 : (int)ceilf((k + 0.5f) * 127.0f / (n - 1)) - 1;
                printf("%s%d-%d %s", k ? ", " : "", lo, hi, pi->choices[k]);
            }
        } else
            printf("%g to %g%s%s%s", pi->min, pi->max, *pi->unit && strcmp(pi->unit, "int") ? " (" : "",
                   *pi->unit && strcmp(pi->unit, "int") ? pi->unit : "", *pi->unit && strcmp(pi->unit, "int") ? ")" : "");
        if (pi->log) printf(", in even steps of octaves");
        printf(" |\n");
    }
    return 0;
}

