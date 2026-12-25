/* page_scenes.c: the SCENES page: the eight scenes, the sequence of them, the page's settings (when a scene
 * changes, how it glides, whether the sequence loops) and the scene morph (from one scene to another, played by a
 * MIDI CC or the Brick Pro's right stick). The scenes themselves are in scenes.c. */
#include "app.h"

/* the cursor: a scene (0-7, two rows of four), a step of the sequence (0-15, two rows of eight), a setting (0-3) or
 * the morph's (0-3) */
enum { SZ_SCENES, SZ_STEPS, SZ_SETTINGS, SZ_MORPH };
enum { MO_FROM, MO_TO, MO_AMOUNT, MO_CC, MORPH_N };
static const char *const set_names[] = {"CHANGE", "GLIDE", "LOOP", "SEQUENCE"};
static const char *const morph_names[MORPH_N] = {"MORPH FROM", "MORPH TO", "MORPH", "MORPH CC"};

static int zone, at;
static int confirm = -1, confirm_what; /* X (save over) or Y (clear) pressed once on scene `confirm` */
enum { SET_CHANGE, SET_GLIDE, SET_LOOP, SET_PLAY, SETTINGS_N };

#define SC_X 8
#define SC_W 150
#define SC_H 44
#define SC_Y 56
#define SEQ_LABEL_Y 154
#define ST_Y 174
#define ST_W 74
#define ST_H 38
#define SET_Y 260
#define MORPH_Y 302

/* a setting's tile along the bottom: its name, and its value (NULL: the caller draws it) */
static void tile(int x, int y, const char *name, const char *value, int sel)
{
    fill(x, y, SC_W, 36, sel ? C_SEL : C_PANEL);
    text(x + 8, y + 1, name, C_DIM, 0);
    if (value) text(x + 8, y + 18, value, sel ? C_TEXT : C_DIM, 14);
}


static void scenes_nav(int b)
{
    confirm = -1;
    if (learn_id == MIDI_MORPH) learn_id = -1; /* moved off MORPH CC: MIDI LEARN lets it be */
    if (zone == SZ_SCENES) {
        int r = at / 4, c = at % 4;
        if (b == B_LEFT) c = (c + 3) % 4;
        if (b == B_RIGHT) c = (c + 1) % 4;
        if (b == B_UP) { if (r == 0) { zone = SZ_MORPH, at = c; return; } r = 0; }
        if (b == B_DOWN) { if (r == 1) { zone = SZ_STEPS, at = c * 2; return; } r = 1; }
        at = r * 4 + c;
    } else if (zone == SZ_STEPS) {
        int r = at / 8, c = at % 8;
        if (b == B_LEFT) c = (c + 7) % 8;
        if (b == B_RIGHT) c = (c + 1) % 8;
        if (b == B_UP) { if (r == 0) { zone = SZ_SCENES, at = 4 + c / 2; return; } r = 0; }
        if (b == B_DOWN) { if (r == 1) { zone = SZ_SETTINGS, at = c / 2; return; } r = 1; }
        at = r * 8 + c;
    } else if (zone == SZ_SETTINGS) {
        if (b == B_LEFT) at = (at + SETTINGS_N - 1) % SETTINGS_N;
        if (b == B_RIGHT) at = (at + 1) % SETTINGS_N;
        if (b == B_UP) zone = SZ_STEPS, at = 8 + at * 2;
        if (b == B_DOWN) zone = SZ_MORPH; /* the same column */
    } else {
        if (b == B_LEFT) at = (at + MORPH_N - 1) % MORPH_N;
        if (b == B_RIGHT) at = (at + 1) % MORPH_N;
        if (b == B_UP) zone = SZ_SETTINGS;
        if (b == B_DOWN) zone = SZ_SCENES; /* the scene in the same column, round from the bottom to the top */
    }
}

/* a step: the scene it plays (none, 1-8), or (with L2) how many bars */
static void step_change(int i, int dir, int bars)
{
    int n = seq_length();
    if (i > n) { toast("fill step %d first", n + 1); return; }
    if (bars) {
        if (seq[i].scene < 0) return;
        seq[i].bars = (seq[i].bars + dir + SEQ_BARS) % SEQ_BARS;
    } else {
        int s = seq[i].scene + dir; /* -1 none, 0..7 */
        if (s < -1) s = SCENES - 1;
        if (s >= SCENES) s = -1;
        if (s < 0 && i < n - 1) s = SCENES - 1; /* only the last step can be emptied (Y clears one in the middle) */
        seq[i].scene = s;
    }
    if (seq[i].scene < 0 && seq_on && seq_length() == 0) seq_stop();
    scenes_save();
}

static void step_clear(int i)
{
    int n = seq_length();
    if (i >= n) return;
    memmove(&seq[i], &seq[i + 1], sizeof seq[0] * (SEQ_STEPS - 1 - i));
    seq[SEQ_STEPS - 1].scene = -1, seq[SEQ_STEPS - 1].bars = 2;
    if (seq_on && seq_idx >= i && seq_idx > 0) seq_idx--;
    if (seq_length() == 0) seq_stop();
    if (scenes_save()) toast("step %d taken out", i + 1);
}

static void setting_change(int i, int dir)
{
    if (i == SET_CHANGE) scn.change = (scn.change + dir + SCENE_CHANGES) % SCENE_CHANGES;
    if (i == SET_GLIDE) scn.glide = (scn.glide + dir + SCENE_GLIDES) % SCENE_GLIDES;
    if (i == SET_LOOP) scn.loop = !scn.loop;
    if (i == SET_PLAY) { if (seq_on) seq_stop(); else seq_start(0); return; }
    scenes_save();
}

/* the morph's row: its two scenes (X / B: the next one that's there), how far, its CC */
static void morph_change(int i, int dir, int fine)
{
    if (i == MO_FROM || i == MO_TO) {
        int *k = i == MO_FROM ? &scn.morph_from : &scn.morph_to;
        for (int n = 0; n < SCENES; n++) {
            *k = (*k + dir + SCENES) % SCENES;
            if (scenes[*k].used) break;
        }
        if (scenes_save() && !morph_ready()) toast("the morph needs two different scenes saved");
        return;
    }
    if (i == MO_AMOUNT) {
        if (!morph_ready()) { toast("save two scenes, then choose them here"); return; }
        morph_set(morph_amt + dir * (fine ? 0.01f : 0.05f));
        return;
    }
    int had = midimap_cc_of(MIDI_MORPH), c = had; /* the next CC no setting has (-1: none) */
    do c = c + dir < -1 ? 127 : c + dir > 127 ? -1 : c + dir;
    while (c >= 0 && midi_map[c] >= 0 && c != had);
    midimap_assign(MIDI_MORPH, c);
}

/* the scene being named on the keyboard (B on a scene) */
static int naming = -1;
void scene_rename(const char *name)
{
    if (naming < 0 || !scenes[naming].used) return;
    snprintf(scenes[naming].name, sizeof scenes[naming].name, "%s", name[0] ? name : "SCENE");
    scenes_save();
    naming = -1;
}

void scene_confirm_drop(void) { confirm = -1; }

void scene_slot_button(int k, int b)
{
    int l2 = ui.held[B_L2];
    if (l2) pn_use(&ui.nav, PN_L2);
    Snap *s = &scenes[k];
    if (b == B_A && l2) { confirm = -1; factory_try(); return; } /* L2 + A: the next starting point */
    if (b == B_A) { confirm = -1; scene_recall(k); }
    if (b == B_X) {
        if (s->used && !(confirm == k && confirm_what == B_X)) {
            confirm = k, confirm_what = B_X;
            toast("X again saves over scene %d", k + 1);
            return;
        }
        confirm = -1;
        scene_save(k);
    }
    if (b == B_Y && s->used) {
        if (!(confirm == k && confirm_what == B_Y)) {
            confirm = k, confirm_what = B_Y;
            toast("Y again clears scene %d", k + 1);
            return;
        }
        confirm = -1;
        scene_clear(k);
    }
    if (b == B_B && s->used) { naming = k; open_keyboard(KB_SCENE_NAME, s->name); }
}

void scenes_button(int b)
{
    if (b == B_UP || b == B_DOWN || b == B_LEFT || b == B_RIGHT) { scenes_nav(b); return; }
    int l2 = ui.held[B_L2];
    if (l2) pn_use(&ui.nav, PN_L2);
    if (zone == SZ_SCENES) { scene_slot_button(at, b); return; }
    if (zone == SZ_STEPS) {
        if (b == B_X || b == B_B) step_change(at, b == B_X ? 1 : -1, l2);
        if (b == B_Y) step_clear(at);
        if (b == B_A) {
            if (seq_on && seq_idx == at) seq_stop();
            else seq_start(at);
        }
        return;
    }
    if (zone == SZ_MORPH) {
        if (at == MO_CC && b == B_R2) { learn_toggle(MIDI_MORPH); return; } /* MIDI LEARN, as on a setting */
        if (at == MO_CC && b == B_X && learn_id == MIDI_MORPH) { learn_forget(); return; }
        if (b == B_X || b == B_B) morph_change(at, b == B_B ? -1 : 1, l2);
        if (b == B_A && at == MO_AMOUNT && morph_ready()) morph_set(morph_amt < 0.5f ? 1 : 0); /* to the other end */
        return;
    }
    if (b == B_X || b == B_B || (b == B_A && (at == SET_PLAY || at == SET_LOOP))) setting_change(at, b == B_B ? -1 : 1);
}

/* for the help (MENU + Y): what's selected and what it does */
void scene_slot_help(int k, char *name, int nn, char *what, int nw)
{
    const Snap *s = &scenes[k];
    snprintf(name, nn, "SCENE %d: %s", k + 1, s->used ? s->name : "empty");
    snprintf(what, nw, "A scene keeps the whole sound (both voices, the rhythms, the cross, the effects, the mix and each "
                       "voice's station) but not the tempo, the clock or the volume. A recalls it when CHANGE (the SCENES page) says.");
}

void scenes_help(char *name, int nn, char *what, int nw)
{
    if (zone == SZ_SCENES) {
        scene_slot_help(at, name, nn, what, nw);
    } else if (zone == SZ_STEPS) {
        if (seq[at].scene >= 0) snprintf(name, nn, "STEP %d: scene %d for %d bar%s", at + 1, seq[at].scene + 1,
                                         seq_bar_choices[seq[at].bars], seq_bar_choices[seq[at].bars] == 1 ? "" : "s");
        else snprintf(name, nn, "STEP %d: empty", at + 1);
        snprintf(what, nw, "The sequence plays its steps in turn, each scene for its bars, then loops if LOOP is on.");
    } else if (zone == SZ_SETTINGS) {
        static const char *const w[SETTINGS_N] = {
            "When a recalled scene comes in: at once, on the next beat, bar or second bar.",
            "How long the settings take to glide to a scene's: none, or a beat to four bars.",
            "The sequence goes round again at its end, or stops.",
            "A: play the sequence from its first step, or stop it."};
        snprintf(name, nn, "%s", set_names[at]);
        snprintf(what, nw, "%s", w[at]);
    } else {
        snprintf(name, nn, "MORPH: scene %d to scene %d, %.0f%%", scn.morph_from + 1, scn.morph_to + 1, morph_amt * 100);
        snprintf(what, nw, "The sound between two scenes: each setting on its way from one to the other, the choices and "
                           "the stations changing over half-way. Played by its MIDI CC (the mod wheel unless you choose "
                           "another, or R2 learns one), the Brick Pro's right stick across on this page, or X / B on MORPH.");
    }
}

void scene_box(int k, int x, int y, int h, int sel)
{
    const Snap *s = &scenes[k];
    int t1 = h < SC_H ? 3 : 5, t2 = h - 20, cur = scene_cur == k, pend = scene_pending == k;
    Uint32 edge = pend ? ((SDL_GetTicks() / 200) & 1 ? C_AMBER : C_PANEL2) : cur ? C_LEAF : C_PANEL2;
    fill(x, y, SC_W, h, sel ? C_SEL : C_PANEL);
    fill(x, y, SC_W, 2, edge), fill(x, y + h - 2, SC_W, 2, edge), fill(x, y, 2, h, edge), fill(x + SC_W - 2, y, 2, h, edge);
    char b[32];
    snprintf(b, sizeof b, "%d", k + 1);
    text(x + 8, y + t1, b, cur ? C_LEAF : C_TEXT, 0);
    if (!s->used) { text(x + 28, y + t1, "empty", C_OFF, 0); return; }
    text(x + 28, y + t1, s->name, sel ? C_TEXT : C_DIM, 12);
    /* a sketch of the scene: its two engines and how much cross it has */
    static const char *const mn[] = {"LIVE", "LOOP", "WAVE", "GRAIN", "PADS"};
    if (confirm != k) {
        snprintf(b, sizeof b, "%s %s", mn[(int)s->p[P_A_MODE]], mn[(int)s->p[P_B_MODE]]);
        text(x + 8, y + t2, b, C_DIM, 14);
    } else text(x + 8, y + t2, confirm_what == B_X ? "X: save over" : "Y: clear", C_RUST, 14);
}

static void step_box(int i, int x, int y)
{
    int n = seq_length(), sel = zone == SZ_STEPS && at == i, playing = seq_on && seq_idx == i;
    fill(x, y, ST_W, ST_H, sel ? C_SEL : i <= n ? C_PANEL : C_BG);
    if (playing) {
        Uint32 c = C_LEAF;
        fill(x, y, ST_W, 2, c), fill(x, y + ST_H - 2, ST_W, 2, c), fill(x, y, 2, ST_H, c), fill(x + ST_W - 2, y, 2, ST_H, c);
        fill(x + 4, y + ST_H - 7, (int)((ST_W - 8) * seq_progress()), 3, C_LEAF);
    }
    char b[24];
    if (seq[i].scene >= 0) {
        snprintf(b, sizeof b, "S%d", seq[i].scene + 1);
        text(x + 6, y + 4, b, scenes[seq[i].scene].used ? C_TEXT : C_RUST, 0);
        snprintf(b, sizeof b, "%dbar", seq_bar_choices[seq[i].bars]);
        text(x + 6, y + 20, b, C_DIM, 0);
    } else if (i == n) {
        text(x + 6, y + 4, "+", sel ? C_TEXT : C_OFF, 0);
    }
    snprintf(b, sizeof b, "%d", i + 1);
    text_right(x + ST_W - 4, y + 4, b, C_DIM, 0);
}

void draw_scenes_page(void)
{
    text(16, 38, "SCENES", C_LEAF, 0);
    fill(84, 47, 548, 1, C_PANEL2);
    for (int k = 0; k < SCENES; k++) scene_box(k, SC_X + (k % 4) * (SC_W + 6), SC_Y + (k / 4) * (SC_H + 6), SC_H, zone == SZ_SCENES && at == k);
    text(16, SEQ_LABEL_Y, "SEQUENCE", C_LEAF, 0);
    char b[96];
    int n = seq_length(), bars = 0;
    for (int i = 0; i < n; i++) bars += seq_bar_choices[seq[i].bars];
    if (n) snprintf(b, sizeof b, "%d step%s, %d bars%s", n, n == 1 ? "" : "s", bars, seq_on ? "  - playing" : "");
    else snprintf(b, sizeof b, "empty");
    text(104, SEQ_LABEL_Y, b, seq_on ? C_TEXT : C_DIM, 0);
    fill(104 + (int)strlen(b) * FONT_W + 10, SEQ_LABEL_Y + 9, 528 - (int)strlen(b) * FONT_W, 1, C_PANEL2);
    for (int i = 0; i < SEQ_STEPS; i++) step_box(i, SC_X + (i % 8) * (ST_W + 4), ST_Y + (i / 8) * (ST_H + 4));

    for (int i = 0; i < SETTINGS_N; i++) {
        const char *v = i == SET_CHANGE ? scene_change_names[scn.change] : i == SET_GLIDE ? scene_glide_names[scn.glide]
                        : i == SET_LOOP ? (scn.loop ? "ON" : "OFF") : seq_on ? "PLAYING" : "STOPPED";
        tile(SC_X + i * (SC_W + 6), SET_Y, set_names[i], v, zone == SZ_SETTINGS && at == i);
    }
    int ready = morph_ready();
    for (int i = 0; i < MORPH_N; i++) {
        int x = SC_X + i * (SC_W + 6), sel = zone == SZ_MORPH && at == i;
        char v[32];
        if (i == MO_AMOUNT) {
            int w = SC_W - 16;
            tile(x, MORPH_Y, morph_names[i], ready ? NULL : "two scenes", sel);
            fill(x + 8, MORPH_Y + 25, w, 2, C_PANEL2);
            if (ready) disc(x + 8 + (int)(morph_amt * w), MORPH_Y + 26, 6, sel ? C_LEAF : C_DIM);
            continue;
        }
        if (i == MO_CC) {
            int cc = midimap_cc_of(MIDI_MORPH);
            if (learn_id == MIDI_MORPH) snprintf(v, sizeof v, "LEARN...");
            else if (cc < 0) snprintf(v, sizeof v, "OFF");
            else snprintf(v, sizeof v, "CC %d%s", cc, cc == 1 ? " (mod)" : "");
        } else {
            int k = i == MO_FROM ? scn.morph_from : scn.morph_to;
            if (scenes[k].used) snprintf(v, sizeof v, "%d %s", k + 1, scenes[k].name);
            else snprintf(v, sizeof v, "%d (empty)", k + 1);
        }
        tile(x, MORPH_Y, morph_names[i], v, sel);
    }
    const char *hint = zone == SZ_SCENES ? "A recall  X save  Y clear  B name  L2+A starting points" :
                       zone == SZ_STEPS ? "X/B scene  L2+X/B bars  A play from here  Y take out" :
                       zone == SZ_MORPH ? (at == MO_AMOUNT ? "X/B morph (L2 fine)  A the other end  stick across" :
                                                             at == MO_CC ? "X/B its CC  R2 MIDI learn" : "X/B change   the morph: its CC, the Pro's right stick") :
                                          "X/B change  A on SEQUENCE: play / stop";
    text(16, 346, hint, C_DIM, 0);
}
