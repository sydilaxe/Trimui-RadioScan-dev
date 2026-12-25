/* scenes.c: snapshots of the sound, and what's built on them: undo / redo (MENU + L1 / R1), the eight scenes and the
 * scene sequence (the SCENES page), kept in scenes.txt.
 *
 * Undo also takes single settings as they're changed (undo_watch, below).
 *
 * A snapshot is every setting that makes the sound (the voices, rhythms, cross, engine, LFOs and MIX levels), each
 * voice's station by URL, and the pitch. It leaves out what belongs to the set-up or the performance rather than the
 * sound: the tempo, Wi-Fi sync, the clock out and MIDI clock, Start/Stop Fade, Station Hop, Scan Among, the volume and
 * the two Freeze switches. */
#include "app.h"
#include "safefile.h"

static int snap_keeps(int id)
{
    int f = id >= P_A_STATION && id <= P_B_STUT_CHANCE ? (id - P_A_STATION) % OSC_STRIDE + P_A_STATION : id;
    if (f == P_A_STATION || f == P_A_FREEZE) return 0;
    if (id == P_BPM || id == P_SYNC || id == P_FADE || id == P_HOP || id == P_VOLUME || id == P_SCAN_POOL) return 0;
    if (id >= P_OUTPUT && id <= P_MIDI_OUT_DIV) return 0;
    return 1;
}

void snap_take(Snap *s)
{
    memset(s, 0, sizeof *s);
    s->used = 1;
    for (int i = 0; i < P_COUNT; i++) s->p[i] = synth_get_param(syn, i);
    for (int o = 0; o < 2; o++) {
        int idx = hop_to[o] >= 0 ? hop_to[o] : station_param(o);
        if (idx >= 0 && idx < stations.count) snprintf(s->url[o], sizeof s->url[o], "%s", stations.items[idx].url);
    }
    s->octave = ui.octave;
    for (int q = 0; q < SEQ_COUNT; q++) s->steps[q] = *synth_steps(syn, q);
}

/* the stations a snapshot asks for: by hand (a hop, in time if Station Hop says so), or at once (undo). at: where
 * each was found last time (stations_find_url_hint), or NULL */
static void snap_stations(const Snap *s, int now, int *at)
{
    for (int o = 0; o < 2; o++) {
        if (!s->url[o][0]) continue;
        int idx = stations_find_url_hint(&stations, s->url[o], at ? &at[o] : NULL);
        int cur = hop_to[o] >= 0 ? hop_to[o] : station_param(o);
        if (idx < 0 || idx == cur) continue;
        if (now) tune_now(o, idx);
        else hop_request(o, idx);
    }
}

static void snap_pitch(const Snap *s)
{
    if (s->octave != ui.octave && s->octave >= -3 && s->octave <= 3) { ui.octave = s->octave; set_pitch(); }
}

static void snap_steps(const Snap *s)
{
    audio_lock();
    for (int q = 0; q < SEQ_COUNT; q++) synth_set_steps(syn, q, &s->steps[q]);
    audio_unlock();
}

/* at once, as it was */
void snap_apply(const Snap *s)
{
    audio_lock();
    synth_schedule_cancel(syn);
    audio_unlock();
    for (int i = 0; i < P_COUNT; i++)
        if (snap_keeps(i)) synth_set_param(syn, i, s->p[i]);
    snap_steps(s);
    snap_stations(s, 1, NULL);
    snap_pitch(s);
    set_pitch();
    ui.dirty_settings = 1;
    undo_sync(); /* the watcher takes this in as it is */
}

/* ------------------------------------------------------------------ undo / redo */

#define UNDO_N 32
static Snap undo_st[UNDO_N], redo_st[UNDO_N];
static char undo_what[UNDO_N][32], redo_what[UNDO_N][32];
static int undo_n, redo_n;

static void stack_push(Snap *st, char (*what)[32], int *n, const Snap *s, const char *w)
{
    if (*n == UNDO_N) { /* full: the oldest goes */
        memmove(st, st + 1, sizeof *st * (UNDO_N - 1));
        memmove(what, what + 1, sizeof *what * (UNDO_N - 1));
        (*n)--;
    }
    st[*n] = *s;
    snprintf(what[*n], 32, "%s", w);
    (*n)++;
}

/* the single-setting watcher's state (below): the settings as they were last seen, and the step it has open */
static float shadow[P_COUNT];
static SqLane shadow_steps[SEQ_COUNT];
#define OPEN_MORPH P_COUNT /* open_id while the morph is being played: its moves are one step */
#define OPEN_STEPS (P_COUNT + 1) /* + a rhythm: its steps being edited */
static void shadow_take(const float *p)
{
    memcpy(shadow, p, sizeof shadow);
    for (int q = 0; q < SEQ_COUNT; q++) shadow_steps[q] = *synth_steps(syn, q);
}
static int shadow_ok, sync_pending, open_id = -1;
static Uint32 open_last;

/* before something changes a lot at once (the dice, a clean slate, a scene): how it was, to go back to */
void undo_push(const char *what)
{
    Snap s;
    snap_take(&s);
    stack_push(undo_st, undo_what, &undo_n, &s, what);
    redo_n = 0;
    sync_pending = 1, open_id = -1; /* the change that follows is this step's, not one of the watcher's */
}

void undo_sync(void) { sync_pending = 1, open_id = -1; }

/* Single settings, however they were changed (a button on any page or pop-up, PLAY's gestures, a MIDI CC): each frame
 * the settings are compared with the last frame's. One setting moving starts an undo step holding how everything was
 * before it; it goes on moving in the same step until it rests for 1.5 s or another setting moves. More than three
 * changing in one frame is a change of its own (the dice, a scene, undo itself, the scene morph) that has its own
 * step or none, and is only taken in. The station, the tempo and the rest a snapshot leaves out aren't watched. */
void undo_watch(Uint32 now)
{
    const float *p = synth_params(syn);
    static int was_scheduled;
    int sched = synth_scheduled(syn) != 0;
    if (sched || was_scheduled) sync_pending = 1; /* a scene coming in or gliding (its recall is its own step) */
    was_scheduled = sched;
    if (!shadow_ok || sync_pending) {
        shadow_take(p);
        shadow_ok = 1, sync_pending = 0;
        return;
    }
    int n = 0, id = -1;
    for (int i = 0; i < P_COUNT; i++)
        if (p[i] != shadow[i] && snap_keeps(i)) n++, id = id < 0 ? i : id;
    for (int q = 0; q < SEQ_COUNT; q++)
        if (memcmp(&shadow_steps[q], synth_steps(syn, q), sizeof(SqLane))) n++, id = OPEN_STEPS + q;
    if (!n) return;
    if (n > 3) { open_id = -1; shadow_take(p); return; }
    if (id != open_id || now - open_last > 1500) { /* a new step: how it was before this one moved */
        Snap s;
        snap_take(&s);
        memcpy(s.p, shadow, sizeof s.p);
        memcpy(s.steps, shadow_steps, sizeof s.steps);
        char what[32];
        int o = id >= P_A_STATION && id < P_B_STATION ? 0 : id >= P_B_STATION && id < P_BPM ? 1 : -1;
        if (id >= OPEN_STEPS) snprintf(what, sizeof what, "%s steps", seq_name(id - OPEN_STEPS));
        else snprintf(what, sizeof what, "%s%s", o < 0 ? "" : o ? "B " : "A ", param_label(id, shadow));
        stack_push(undo_st, undo_what, &undo_n, &s, what);
        redo_n = 0;
        open_id = id;
    }
    open_last = now;
    shadow_take(p);
}

int undo_count(void) { return undo_n; }
int redo_count(void) { return redo_n; }

void undo_do(void)
{
    if (!undo_n) { toast("nothing to undo"); return; }
    Snap now;
    snap_take(&now);
    undo_n--;
    stack_push(redo_st, redo_what, &redo_n, &now, undo_what[undo_n]);
    snap_apply(&undo_st[undo_n]);
    toast("undone: %s", undo_what[undo_n]);
}

void redo_do(void)
{
    if (!redo_n) { toast("nothing to redo"); return; }
    Snap now;
    snap_take(&now);
    redo_n--;
    stack_push(undo_st, undo_what, &undo_n, &now, redo_what[redo_n]);
    snap_apply(&redo_st[redo_n]);
    toast("redone: %s", redo_what[redo_n]);
}

/* ------------------------------------------------------------------ scenes */

Snap scenes[SCENES];
int scene_cur = -1;        /* the scene last recalled or saved */
int scene_pending = -1;    /* a scene waiting for its bar line */
SceneSettings scn = {2, 0, 1, 0, 1};
SeqStep seq[SEQ_STEPS];
int seq_on, seq_idx = -1;  /* the sequence playing, and the step it's on */
static double seq_next_at; /* the 16th the next step begins */
static double scene_at;    /* the 16th the pending scene begins */
static char scenes_path[PATH_MAX + 16];

static const int change_steps[SCENE_CHANGES] = {0, 4, 16, 32, 64};
const char *const scene_change_names[SCENE_CHANGES] = {"AT ONCE", "NEXT BEAT", "NEXT BAR", "NEXT 2 BARS", "NEXT 4 BARS"};
static const int glide_steps[SCENE_GLIDES] = {0, 4, 16, 32, 64};
const char *const scene_glide_names[SCENE_GLIDES] = {"NONE", "1 BEAT", "1 BAR", "2 BARS", "4 BARS"};
const int seq_bar_choices[SEQ_BARS] = {1, 2, 4, 8, 16};

/* the next line of a change: a beat, bar or bars from now (a change already on its line waits for the next one) */
static double next_line(int q)
{
    double pos = synth_position(syn);
    return q > 0 ? (floor(pos / q) + 1) * q : pos;
}

/* a snapshot into the synth from the 16th `at`, gliding over `glide` 16ths; its stations come in as Station Hop says */
static void snap_send(const Snap *s, double at, int glide)
{
    float to[P_COUNT];
    unsigned char mask[P_COUNT];
    for (int i = 0; i < P_COUNT; i++) to[i] = s->p[i], mask[i] = (unsigned char)snap_keeps(i);
    audio_lock();
    synth_schedule(syn, at, to, mask, glide);
    synth_schedule_steps(syn, s->steps);
    audio_unlock();
    snap_stations(s, 0, NULL);
    snap_pitch(s);
    ui.dirty_settings = 1;
}
static void scene_send(int k, double at) { snap_send(&scenes[k], at, glide_steps[scn.glide]); }

/* ------------------------------------------------------------------ the anchor (Columbia Street's) */

static Snap anc, away;
static int anc_on, away_on, anc_due;
int anchor_state(void)
{
    if (anc_due && !synth_scheduled(syn)) anc_due = 0;
    return anc_on ? 1 + anc_due : 0;
}
void anchor_drop(void)
{
    snap_take(&anc);
    anc_on = 1, away_on = anc_due = 0;
    toast("anchor dropped: START + down comes back here");
}
/* the sound is the anchor's: every setting, the steps, the pitch and the stations */
static int at_anchor(const Snap *now)
{
    for (int i = 0; i < P_COUNT; i++)
        if (snap_keeps(i) && fabsf(now->p[i] - anc.p[i]) > 1e-5f * (1 + fabsf(anc.p[i]))) return 0;
    return !memcmp(now->steps, anc.steps, sizeof anc.steps) && now->octave == anc.octave && !strcmp(now->url[0], anc.url[0]) &&
           !strcmp(now->url[1], anc.url[1]);
}
void anchor_back(void)
{
    if (!anc_on) { toast("no anchor yet: START + up drops one"); return; }
    if (anchor_state() == 2) { toast("already on its way"); return; }
    Snap now;
    snap_take(&now);
    int out = away_on && at_anchor(&now);
    if (!out) away = now;
    undo_push("the anchor");
    if (seq_on) seq_stop();
    scene_pending = -1;
    int run = synth_running(syn);
    snap_send(out ? &away : &anc, run ? next_line(16) : synth_position(syn), 0);
    away_on = !out, anc_due = run;
    toast("%s%s", out ? "out to where you were" : "back to the anchor", run ? " on the bar" : "");
}

/* A on a scene: it comes in at the next CHANGE line (at once while stopped) */
void scene_recall(int k)
{
    if (k < 0 || k >= SCENES || !scenes[k].used) { toast("scene %d is empty: X saves the sound into it", k + 1); return; }
    undo_push("a scene");
    int q = change_steps[scn.change];
    if (!synth_running(syn) || q == 0) {
        scene_send(k, synth_position(syn));
        scene_cur = k, scene_pending = -1;
        toast("scene %d: %s", k + 1, scenes[k].name);
        return;
    }
    scene_at = next_line(q);
    scene_send(k, scene_at);
    scene_pending = k;
    toast("scene %d on the %s", k + 1, scn.change == 1 ? "next beat" : "next bar line");
}

/* The starting points: eight sounds built to show what the macros do, on whatever the voices are playing (they keep
 * the stations). A first start, with no scenes.txt, finds them in the eight scenes; L2 + A on the SCENES page tries
 * them one after another at any time. Each is the defaults and these settings. */
static const struct { const char *name, *set, *hint, *kinds; } factory[FACTORY] = {
    {"Start Here", "", "every macro at 0: sweep each one on PLAY (down past the stages)", ""},
    {"Tape Ghost", "a_gate_on=0 b_gate_on=0 b_engine=3 b_size=900 b_texture=0.6 tone=-0.25 macro_drift=0.7 macro_air=0.45",
     "sweep DRIFT: from steady to a melting tape", "mm"},
    {"Shortwave Chop", "a_gate_steps=16 a_gate_pulses=9 b_gate_steps=12 b_gate_pulses=5 b_engine=1 a_stut_mode=1 "
     "b_stut_mode=3 reso=0.5 tone=0.2 macro_chop=0.65 macro_dirt=0.3", "sweep CHOP: from long gates to stutters", "vm"},
    {"Numbers Station", "a_gate_on=0 b_gate_on=0 b_engine=2 b_tune=-12 vocode=1 vocode_amt=0.9 bands=3 crush=0.3 "
     "tone=-0.35 macro_blend=0.55 macro_dirt=0.25 macro_air=0.2", "sweep BLEND: voice A speaking through voice B", "vs"},
    {"Cathedral Radio", "a_gate_on=0 b_gate_on=0 a_engine=3 a_size=1200 a_texture=0.7 b_engine=3 b_size=2000 "
     "b_texture=0.5 b_tune=-12 echo_level=1.2 macro_air=0.9 macro_drift=0.3", "sweep AIR: from a small room to a nave", "ms"},
    {"Broken Transmitter", "b_engine=2 reso=0.6 tone=0.3 fold=0.2 a_stut_on=1 a_stut_mode=4 macro_dirt=0.85 macro_chop=0.35",
     "sweep DIRT: from warm to wrecked", "vv"},
    {"Two Voices Talk", "a_gate_on=0 b_gate_on=0 b_engine=0 morph=0.2 converse=0.8 macro_blend=0.7 macro_air=0.25",
     "sweep BLEND: the voices trading the floor", "vv"},
    {"Glitch Choir", "a_engine=3 b_engine=3 a_gate_steps=16 a_gate_pulses=11 a_stut_mode=5 b_stut_mode=5 a_ratchet=5 "
     "b_ratchet=4 macro_chop=0.95 macro_air=0.35", "sweep CHOP back down: the glitch settles into a choir", "ms"},
};

/* a station of the kind a starting point asks for (v voice, m music, s sound), at random, not dead, not the other
 * voice's; none of that kind leaves the voice's station as it is */
static void factory_station(Snap *s, int o, char kind)
{
    int cat = kind == 'v' ? CAT_VOICE : kind == 'm' ? CAT_MUSIC : kind == 's' ? CAT_SOUND : -1, n = 0, pick;
    if (cat < 0) return;
    for (int pass = 0; pass < 2; pass++) {
        if (pass) {
            if (!n) return;
            pick = rand() % n, n = 0;
        }
        for (int i = 0; i < stations.count; i++) {
            const Station *st = &stations.items[i];
            if (st->cat != cat || st->dead || !strcmp(st->url, s->url[!o])) continue;
            if (pass && n == pick) { snprintf(s->url[o], sizeof s->url[o], "%s", st->url); return; }
            n++;
        }
    }
}

void scene_save(int k)
{
    if (k < 0 || k >= SCENES) return;
    char name[sizeof scenes[k].name];
    snprintf(name, sizeof name, "%s", scenes[k].name);
    snap_take(&scenes[k]);
    for (int f = 0; f < FACTORY; f++) /* your own sound over a starting point: its name goes with it */
        if (!strcmp(name, factory[f].name)) name[0] = 0;
    if (name[0]) snprintf(scenes[k].name, sizeof scenes[k].name, "%s", name);
    else snprintf(scenes[k].name, sizeof scenes[k].name, "SCENE %d", k + 1);
    scene_cur = k;
    if (scenes_save()) toast("saved the sound as scene %d", k + 1);
}

void scene_clear(int k)
{
    if (k < 0 || k >= SCENES) return;
    memset(&scenes[k], 0, sizeof scenes[k]);
    if (scene_cur == k) scene_cur = -1;
    if (scene_pending == k) scene_pending = -1;
    if (scenes_save()) toast("scene %d cleared", k + 1);
}

/* ------------------------------------------------------------------ the sequence */

/* the steps in use: up to the first empty one */
int seq_length(void)
{
    int n = 0;
    while (n < SEQ_STEPS && seq[n].scene >= 0) n++;
    return n;
}

static int step_len(int i) { return 16 * seq_bar_choices[seq[i].bars]; }

/* start the sequence on step `from`, its scene on the next bar line (at once while stopped) */
void seq_start(int from)
{
    int n = seq_length();
    if (!n) { toast("the sequence is empty: pick a scene for step 1"); return; }
    if (from < 0 || from >= n) from = 0;
    for (int i = 0; i < n; i++)
        if (!scenes[seq[i].scene].used) { toast("step %d's scene %d is empty", i + 1, seq[i].scene + 1); return; }
    undo_push("the sequence");
    double at = synth_running(syn) ? next_line(16) : synth_position(syn);
    seq_on = 1, seq_idx = from;
    scene_send(seq[from].scene, at);
    scene_cur = seq[from].scene, scene_pending = synth_running(syn) ? seq[from].scene : -1, scene_at = at;
    seq_next_at = at + step_len(from);
    toast("sequence from step %d", from + 1);
}

void seq_stop(void)
{
    if (!seq_on) return;
    seq_on = 0, seq_idx = -1;
    toast("sequence stopped (the sound stays as it is)");
}

/* ------------------------------------------------------------------ the scene morph
 * Between two scenes (the SCENES page's MORPH row): at 0 the sound is the first, at 1 the second, and in between
 * each setting is on its way from one to the other (a rate or a size in even steps of its curve, a count rounded); a
 * choice, the octave and each voice's station change over at the half-way point (the station as a hop, in time by
 * Station Hop). A MIDI CC plays it (the mod wheel, CC 1, by default), the Brick Pro's right stick across nudges it on
 * the SCENES page, and so do X / B on its row. It is played, not stored: its first move after anything else is one
 * undo step (the sound before it), its moves after that none; settings.cfg keeps whatever it last made. A CC that a
 * setting has learned stays the setting's. */
float morph_amt;
static int morph_moved; /* played since it was last applied (it does nothing until it's moved) */

int morph_ready(void)
{
    int a = scn.morph_from, b = scn.morph_to;
    return a >= 0 && a < SCENES && b >= 0 && b < SCENES && a != b && scenes[a].used && scenes[b].used;
}

void morph_set(float a)
{
    a = a < 0 ? 0 : a > 1 ? 1 : a;
    if (a == morph_amt) return; /* a knob or stick held at an end: nothing to apply */
    morph_amt = a;
    morph_moved = 1;
}

static void morph_apply(void)
{
    if (!morph_moved) return;
    morph_moved = 0;
    if (!morph_ready()) return;
    static int morph_near = -1; /* whose steps are in: put in once, so they can be edited after */
    if (open_id != OPEN_MORPH) morph_near = -1, undo_push("the morph"); /* the sound before the morph took over can come back */
    float t = morph_amt;
    int near = t < 0.5f ? 0 : 1;
    const Snap *a = &scenes[scn.morph_from], *b = &scenes[scn.morph_to], *n = near ? b : a;
    for (int i = 0; i < P_COUNT; i++) {
        if (!snap_keeps(i)) continue;
        float x = a->p[i], y = b->p[i], v;
        const ParamInfo *pi = &param_info[i];
        if (x == y) v = x;
        else if (pi->choices) v = n->p[i];
        else {
            v = param_lerp(i, x, y, t);
            if (pi->step >= 1.0f && !pi->log) v = roundf(v);
        }
        if (v != synth_get_param(syn, i)) synth_set_param(syn, i, v);
    }
    static int at[SCENES][2] = {{-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}, {-1, -1}};
    snap_stations(n, 0, at[n - scenes]); /* the stations of the scene it's nearer, as hops (looked up once) */
    if (near != morph_near) snap_steps(n), morph_near = near; /* the steps change over with the choices */
    snap_pitch(n);
    undo_sync(); /* played on, not a step of each move */
    open_id = OPEN_MORPH;
    ui.dirty_settings = 1;
}

/* once a frame: the morph, a pending scene arriving, and the sequence's next step sent a beat before its bar line, so the synth
 * begins it on the line itself */
void scenes_update(void)
{
    morph_apply();
    double pos = synth_position(syn);
    static double last_pos;
    int back = pos < last_pos - 0.5; /* the clock started again from the downbeat (or Wi-Fi sync moved it back) */
    last_pos = pos;
    if (scene_pending >= 0 && (!synth_scheduled(syn) || back)) {
        scene_cur = scene_pending, scene_pending = -1;
        if (!seq_on) toast("scene %d: %s", scene_cur + 1, scenes[scene_cur].name);
    }
    if (!seq_on) return;
    int n = seq_length();
    if (!n) { seq_stop(); return; }
    if (back) { /* started again: the sequence too, from its first step on the downbeat */
        seq_idx = 0;
        scene_send(seq[0].scene, pos);
        scene_cur = seq[0].scene;
        seq_next_at = pos + step_len(0);
        return;
    }
    if (pos < seq_next_at - 4) return;
    int next = seq_idx + 1;
    if (next >= n) {
        if (!scn.loop) {
            if (pos >= seq_next_at) { seq_on = 0, seq_idx = -1; toast("sequence done"); }
            return;
        }
        next = 0;
    }
    if (!scenes[seq[next].scene].used) { seq_stop(); return; }
    scene_send(seq[next].scene, seq_next_at);
    scene_pending = seq[next].scene, scene_at = seq_next_at;
    seq_idx = next;
    seq_next_at += step_len(next);
}

/* where the sequence is, for the page: 0..1 through the step playing */
float seq_progress(void)
{
    if (!seq_on || seq_idx < 0) return 0;
    double len = step_len(seq_idx), t = 1.0 - (seq_next_at - synth_position(syn)) / len;
    return t < 0 ? 0 : t > 1 ? 1 : (float)t;
}

/* ------------------------------------------------------------------ scenes.txt */

static const char *const steps_keys[SEQ_COUNT] = {"steps_a", "steps_b", "steps_x", "steps_sa", "steps_sb", "steps_sx"};

int steps_print(const SqLane *six, char *buf, int n)
{
    int at = 0;
    buf[0] = 0;
    for (int q = 0; q < SEQ_COUNT; q++) {
        char t[SQ_TEXT];
        if (!six[q].own || !sq_write(&six[q], t, sizeof t)) continue; /* (a file without them is the rhythms as they were) */
        int k = snprintf(buf + at, (size_t)(n - at), "%s=%s\n", steps_keys[q], t);
        if (k >= n - at) { buf[at] = 0; break; }
        at += k;
    }
    return at;
}

int steps_read(SqLane *six, const char *key, const char *v)
{
    for (int q = 0; q < SEQ_COUNT; q++) {
        if (strcmp(key, steps_keys[q])) continue;
        SqLane l = {0};
        if (!sq_read(&l, v)) return 1;
        for (int i = 0; i < SQ_STEPS; i++) { /* a file edited by hand: every lock in its range */
            int8_t *k = l.lock[i];
            static const int8_t lo[SQ_LOCKS] = {[SL_CHANCE] = -19, [SL_LEVEL] = -19, [SL_PITCH] = -24};
            static const int8_t hi[SQ_LOCKS] = {[SL_LENGTH] = 10, [SL_PITCH] = 24, [SL_PAD] = PADS, [SL_WHEN] = SQ_NCOND - 1,
                                                [SL_TIMES] = 7, [SL_MODE] = STUT_SCATTER + 1};
            for (int j = 0; j < SQ_LOCKS; j++) k[j] = k[j] < lo[j] ? lo[j] : k[j] > hi[j] ? hi[j] : k[j];
        }
        six[q] = l;
        return 1;
    }
    return 0;
}

int scenes_save(void)
{
    SafeFile sf; /* (no flush: the main thread, which reads the buttons and the MIDI) */
    FILE *f = safe_open(&sf, scenes_path);
    if (!f) { toast("could not save scenes.txt"); return 0; }
    fprintf(f, "# RadioScan's scenes and sequence (the SCENES page)\n");
    fprintf(f, "change=%d\nglide=%d\nloop=%d\n", scn.change, scn.glide, scn.loop);
    fprintf(f, "morph=%d,%d\n", scn.morph_from + 1, scn.morph_to + 1);
    for (int i = 0; i < SEQ_STEPS; i++)
        if (seq[i].scene >= 0) fprintf(f, "step=%d,%d,%d\n", i + 1, seq[i].scene + 1, seq_bar_choices[seq[i].bars]);
    for (int k = 0; k < SCENES; k++) {
        const Snap *s = &scenes[k];
        if (!s->used) continue;
        fprintf(f, "\n[scene %d]\nname=%s\noctave=%d\n", k + 1, s->name, s->octave);
        for (int o = 0; o < 2; o++)
            if (s->url[o][0]) fprintf(f, "%c_url=%s\n", 'a' + o, s->url[o]);
        for (int i = 0; i < P_COUNT; i++)
            if (snap_keeps(i)) fprintf(f, "%s=%g\n", param_info[i].key, s->p[i]);
        char st[SEQ_COUNT * SQ_TEXT];
        steps_print(s->steps, st, sizeof st);
        fputs(st, f);
    }
    if (safe_close(&sf, 0)) return 1;
    toast("could not save scenes.txt");
    return 0;
}

const char *scenes_path_for_test(void) { return scenes_path; }

void factory_snap(int k, Snap *s)
{
    memset(s, 0, sizeof *s);
    s->used = 1;
    s->octave = 99; /* (no octave: it leaves PLAY's L1 / R1 pitch as it is) */
    snprintf(s->name, sizeof s->name, "%s", factory[k].name);
    for (int i = 0; i < P_COUNT; i++) s->p[i] = param_info[i].def;
    const char *c = factory[k].set;
    char key[48];
    float v;
    int used;
    while (sscanf(c, " %47[^=]=%f%n", key, &v, &used) == 2) {
        for (int i = 0; i < P_COUNT; i++)
            if (!strcmp(param_info[i].key, key)) s->p[i] = param_clamp(i, v);
        c += used;
    }
    for (int o = 0; o < 2 && factory[k].kinds[0]; o++) factory_station(s, o, factory[k].kinds[o]);
}

/* L2 + A on SCENES: the next starting point, at once (MENU + L1 takes it back; X then keeps it in a scene) */
void factory_try(void)
{
    static int next;
    Snap s;
    int k = next;
    next = (next + 1) % FACTORY;
    factory_snap(k, &s);
    undo_push("a starting point");
    snap_apply(&s);
    toast("starting point %d/%d, %s: %s", k + 1, FACTORY, factory[k].name, factory[k].hint);
}

void scenes_load(const char *dir)
{
    snprintf(scenes_path, sizeof scenes_path, "%s/scenes.txt", dir);
    for (int i = 0; i < SEQ_STEPS; i++) seq[i].scene = -1, seq[i].bars = 2;
    FILE *f = fopen(scenes_path, "r");
    if (!f) { /* the first time: the starting points, until a scene is saved over one */
        for (int k = 0; k < FACTORY && k < SCENES; k++) factory_snap(k, &scenes[k]);
        return;
    }
    char l[SQ_TEXT + 32];
    Snap *s = NULL;
    int old_cc = 0;
    while (fgets(l, sizeof l, f)) {
        l[strcspn(l, "\r\n")] = 0;
        int k;
        if (sscanf(l, "[scene %d]", &k) == 1) {
            s = k >= 1 && k <= SCENES ? &scenes[k - 1] : NULL;
            if (s) { /* what isn't in the file is the default */
                memset(s, 0, sizeof *s);
                s->used = 1;
                for (int i = 0; i < P_COUNT; i++) s->p[i] = param_info[i].def;
            }
            continue;
        }
        char *eq = strchr(l, '=');
        if (!eq || l[0] == '#') continue;
        *eq = 0;
        const char *v = eq + 1;
        if (!s) {
            if (!strcmp(l, "change")) scn.change = atoi(v);
            else if (!strcmp(l, "glide")) scn.glide = atoi(v);
            else if (!strcmp(l, "loop")) scn.loop = atoi(v) != 0;
            else if (!strcmp(l, "morph")) {
                int a, b;
                if (sscanf(v, "%d,%d", &a, &b) == 2 && a >= 1 && a <= SCENES && b >= 1 && b <= SCENES)
                    scn.morph_from = a - 1, scn.morph_to = b - 1;
            } else if (!strcmp(l, "morph_cc")) { /* where it was kept before midimap.txt took it: moved there once */
                /* a CC a setting has, or OFF: the morph played from no CC, so it keeps none */
                int c = atoi(v), had = midimap_cc_of(MIDI_MORPH);
                int want = c >= 0 && c <= 127 && (midi_map[c] < 0 || midi_map[c] == MIDI_MORPH) ? c : -1;
                if (want != had) midimap_assign(MIDI_MORPH, want);
                old_cc = 1;
            }
            else if (!strcmp(l, "step")) {
                int i, sc, bars;
                if (sscanf(v, "%d,%d,%d", &i, &sc, &bars) == 3 && i >= 1 && i <= SEQ_STEPS && sc >= 1 && sc <= SCENES) {
                    seq[i - 1].scene = sc - 1;
                    for (int b = 0; b < SEQ_BARS; b++)
                        if (seq_bar_choices[b] == bars) seq[i - 1].bars = b;
                }
            }
            continue;
        }
        if (!strcmp(l, "name")) snprintf(s->name, sizeof s->name, "%s", v);
        else if (!strcmp(l, "octave")) s->octave = atoi(v);
        else if ((l[0] == 'a' || l[0] == 'b') && !strcmp(l + 1, "_url")) snprintf(s->url[l[0] - 'a'], sizeof s->url[0], "%s", v);
        else if (steps_read(s->steps, l, v)) continue;
        else
            for (int i = 0; i < P_COUNT; i++)
                if (!strcmp(param_info[i].key, l)) s->p[i] = (float)atof(v);
    }
    fclose(f);
    if (old_cc) scenes_save(); /* without it */
    if (scn.change < 0 || scn.change >= SCENE_CHANGES) scn.change = 2;
    if (scn.glide < 0 || scn.glide >= SCENE_GLIDES) scn.glide = 0;
    /* the steps after a gap are dropped: the sequence is the steps up to the first empty one */
    int n = seq_length();
    for (int i = n; i < SEQ_STEPS; i++) seq[i].scene = -1;
}
