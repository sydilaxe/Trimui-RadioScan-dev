/* page_scenes.c: the SCENES page: the eight scenes, the sequence of them, and the page's settings (when a scene
 * changes, how it glides, whether the sequence loops). The scenes themselves are in scenes.c. */
#include "app.h"

/* the cursor: a scene (0-7, two rows of four), a step of the sequence (0-15, two rows of eight) or a setting (0-3) */
enum { SZ_SCENES, SZ_STEPS, SZ_SETTINGS };
static int zone, at;
static int confirm = -1, confirm_what; /* X (save over) or Y (clear) pressed once on scene `confirm` */
enum { SET_CHANGE, SET_GLIDE, SET_LOOP, SET_PLAY, SETTINGS_N };

#define SC_X 8
#define SC_W 150
#define SC_H 54
#define SC_Y 58
#define ST_Y 196
#define ST_W 74
#define ST_H 38
#define SET_Y 296

int scenes_selected(void) { return zone == SZ_SCENES ? at : -1; }

static void scenes_nav(int b)
{
    confirm = -1;
    if (zone == SZ_SCENES) {
        int r = at / 4, c = at % 4;
        if (b == B_LEFT) c = (c + 3) % 4;
        if (b == B_RIGHT) c = (c + 1) % 4;
        if (b == B_UP) { if (r == 0) { zone = SZ_SETTINGS, at = c; return; } r = 0; }
        if (b == B_DOWN) { if (r == 1) { zone = SZ_STEPS, at = c * 2; return; } r = 1; }
        at = r * 4 + c;
    } else if (zone == SZ_STEPS) {
        int r = at / 8, c = at % 8;
        if (b == B_LEFT) c = (c + 7) % 8;
        if (b == B_RIGHT) c = (c + 1) % 8;
        if (b == B_UP) { if (r == 0) { zone = SZ_SCENES, at = 4 + c / 2; return; } r = 0; }
        if (b == B_DOWN) { if (r == 1) { zone = SZ_SETTINGS, at = c / 2; return; } r = 1; }
        at = r * 8 + c;
    } else {
        if (b == B_LEFT) at = (at + SETTINGS_N - 1) % SETTINGS_N;
        if (b == B_RIGHT) at = (at + 1) % SETTINGS_N;
        if (b == B_UP) zone = SZ_STEPS, at = 8 + at * 2;
        if (b == B_DOWN) zone = SZ_SCENES; /* the scene above the setting: the same column */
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
    scenes_save();
    toast("step %d taken out", i + 1);
}

static void setting_change(int i, int dir)
{
    if (i == SET_CHANGE) scn.change = (scn.change + dir + SCENE_CHANGES) % SCENE_CHANGES;
    if (i == SET_GLIDE) scn.glide = (scn.glide + dir + SCENE_GLIDES) % SCENE_GLIDES;
    if (i == SET_LOOP) scn.loop = !scn.loop;
    if (i == SET_PLAY) { if (seq_on) seq_stop(); else seq_start(0); return; }
    scenes_save();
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

void scenes_button(int b)
{
    if (b == B_UP || b == B_DOWN || b == B_LEFT || b == B_RIGHT) { scenes_nav(b); return; }
    int l2 = ui.held[B_L2];
    if (l2) pn_use(&ui.nav, PN_L2);
    if (zone == SZ_SCENES) {
        Snap *s = &scenes[at];
        if (b == B_A) { confirm = -1; scene_recall(at); }
        if (b == B_X) {
            if (s->used && !(confirm == at && confirm_what == B_X)) {
                confirm = at, confirm_what = B_X;
                toast("X again saves over scene %d", at + 1);
                return;
            }
            confirm = -1;
            scene_save(at);
        }
        if (b == B_Y && s->used) {
            if (!(confirm == at && confirm_what == B_Y)) {
                confirm = at, confirm_what = B_Y;
                toast("Y again clears scene %d", at + 1);
                return;
            }
            confirm = -1;
            scene_clear(at);
        }
        if (b == B_B && s->used) { naming = at; open_keyboard(KB_SCENE_NAME, s->name); }
        return;
    }
    if (zone == SZ_STEPS) {
        if (b == B_X || b == B_B) step_change(at, b == B_X ? 1 : -1, l2);
        if (b == B_Y) step_clear(at);
        if (b == B_A) {
            if (seq_on && seq_idx == at) seq_stop();
            else seq_start(at);
        }
        return;
    }
    if (b == B_X || b == B_B || (b == B_A && (at == SET_PLAY || at == SET_LOOP))) setting_change(at, b == B_B ? -1 : 1);
}

static void scene_box(int k, int x, int y)
{
    const Snap *s = &scenes[k];
    int sel = zone == SZ_SCENES && at == k, cur = scene_cur == k, pend = scene_pending == k;
    Uint32 edge = pend ? ((SDL_GetTicks() / 200) & 1 ? C_AMBER : C_PANEL2) : cur ? C_LEAF : C_PANEL2;
    fill(x, y, SC_W, SC_H, sel ? C_SEL : C_PANEL);
    fill(x, y, SC_W, 2, edge), fill(x, y + SC_H - 2, SC_W, 2, edge), fill(x, y, 2, SC_H, edge), fill(x + SC_W - 2, y, 2, SC_H, edge);
    char b[32];
    snprintf(b, sizeof b, "%d", k + 1);
    text(x + 8, y + 6, b, cur ? C_LEAF : C_TEXT, 0);
    if (!s->used) { text(x + 28, y + 6, "empty", C_PANEL2, 0); return; }
    text(x + 28, y + 6, s->name, sel ? C_TEXT : C_DIM, 12);
    /* a sketch of the scene: its two engines and how much cross it has */
    static const char *const mn[] = {"LIVE", "LOOP", "WAVE", "GRAIN"};
    snprintf(b, sizeof b, "%s %s", mn[(int)s->p[P_A_MODE] & 3], mn[(int)s->p[P_B_MODE] & 3]);
    text(x + 8, y + 30, b, C_PANEL2, 14);
    if (confirm == k) text(x + 8, y + 30, confirm_what == B_X ? "X: save over" : "Y: clear", C_RUST, 14);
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
        text(x + 6, y + 4, "+", sel ? C_TEXT : C_PANEL2, 0);
    }
    snprintf(b, sizeof b, "%d", i + 1);
    text_right(x + ST_W - 4, y + 4, b, C_PANEL2, 0);
}

void draw_scenes_page(void)
{
    text(16, 38, "SCENES", C_LEAF, 0);
    fill(84, 47, 548, 1, C_PANEL2);
    for (int k = 0; k < SCENES; k++) scene_box(k, SC_X + (k % 4) * (SC_W + 6), SC_Y + (k / 4) * (SC_H + 6));
    text(16, 176, "SEQUENCE", C_LEAF, 0);
    char b[96];
    int n = seq_length(), bars = 0;
    for (int i = 0; i < n; i++) bars += seq_bar_choices[seq[i].bars];
    if (n) snprintf(b, sizeof b, "%d step%s, %d bars%s", n, n == 1 ? "" : "s", bars, seq_on ? "  - playing" : "");
    else snprintf(b, sizeof b, "empty");
    text(104, 176, b, seq_on ? C_TEXT : C_DIM, 0);
    fill(104 + (int)strlen(b) * FONT_W + 10, 185, 528 - (int)strlen(b) * FONT_W, 1, C_PANEL2);
    for (int i = 0; i < SEQ_STEPS; i++) step_box(i, SC_X + (i % 8) * (ST_W + 4), ST_Y + (i / 8) * (ST_H + 4));

    static const char *const set_names[SETTINGS_N] = {"CHANGE", "GLIDE", "LOOP", "SEQUENCE"};
    for (int i = 0; i < SETTINGS_N; i++) {
        int x = SC_X + i * (SC_W + 6), sel = zone == SZ_SETTINGS && at == i;
        fill(x, SET_Y, SC_W, 40, sel ? C_SEL : C_PANEL);
        text(x + 8, SET_Y + 2, set_names[i], C_DIM, 0);
        const char *v = i == SET_CHANGE ? scene_change_names[scn.change] : i == SET_GLIDE ? scene_glide_names[scn.glide]
                        : i == SET_LOOP ? (scn.loop ? "ON" : "OFF") : seq_on ? "PLAYING" : "STOPPED";
        text(x + 8, SET_Y + 20, v, sel ? C_TEXT : C_DIM, 14);
    }
    const char *hint = zone == SZ_SCENES ? "A recall  X save  Y clear  B name" :
                       zone == SZ_STEPS ? "X/B scene  L2+X/B bars  A play from here  Y take out" :
                                          "X/B change  A on SEQUENCE: play / stop";
    text(16, 346, hint, C_PANEL2, 0);
}
