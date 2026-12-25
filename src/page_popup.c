/* page_popup.c: PLAY's settings pop-up. START + A on PLAY opens the settings of what's selected there, in a box over
 * the page while it plays on: a voice's ring (the voice, its mix, its rhythm and LFOs), a stutter ring, the cross ring
 * (the cross effects and the cross rhythm), the cross stutter, or one of the five stage circles along the bottom. The
 * same two-column grid as the EDIT pages: the d-pad moves, X / B change (L2: fine), Y rolls the dice on the section,
 * A (or START + A again) closes it. */
#include "app.h"

static int open_, sel, col, scroll;

int play_popup_open(void) { return open_; }
void play_popup_close(void) { open_ = 0; }

/* the settings of a stage: the ones on it, and its MIX return */
static const int stage_on[5][8] = {
        {P_VOCODE, P_VOCODE_AMT, P_BANDS, P_FM, P_FM_DIR, -1},
        {P_TONE, P_RESO, P_LOW, P_HIGH, P_STRINGS, P_STR_CHORD, P_STR_RING, -1},
        {P_DRIVE, P_FOLD, P_CRUSH, -1},
        {P_ECHO, -1},
        {P_SPACE, P_WIDTH, -1},
};
static const int stage_more[5][4] = {
        {P_RING, P_MORPH, P_CONVERSE, P_CROSS_LEVEL},
        {P_SHAPE_LEVEL, -1},
        {P_SHAPE_LEVEL, -1},
        {P_ECHO_LEVEL, -1},
        {P_SPACE_LEVEL, P_VOLUME, -1},
};
static int stage_level(int id) { return id == P_CROSS_LEVEL || id == P_SHAPE_LEVEL || id == P_ECHO_LEVEL || id == P_SPACE_LEVEL || id == P_VOLUME; }

/* what the dice and mutation move on a stage: its settings, not the MIX levels */
int stage_ids(int s, int *ids)
{
    int n = 0;
    for (int i = 0; i < 8 && stage_on[s][i] >= 0; i++) ids[n++] = stage_on[s][i];
    for (int i = 0; i < 4 && stage_more[s][i] >= 0; i++)
        if (!stage_level(stage_more[s][i])) ids[n++] = stage_more[s][i];
    return n;
}

static void stage_grid(Grid *g, int s)
{
    static const char *const names[5] = {"CROSS", "FILTER", "SHAPE", "ECHO", "SPACE"};
    grid_put(g, 0, ROW_HEADER, names[s]);
    for (int i = 0; i < 8 && stage_on[s][i] >= 0; i++)
        if (param_shown(stage_on[s][i])) grid_put(g, 0, stage_on[s][i], NULL);
    grid_put(g, 1, ROW_HEADER, s == 0 ? "" : "MIX");
    for (int i = 0; i < 4 && stage_more[s][i] >= 0; i++)
        if (param_shown(stage_more[s][i])) grid_put(g, 1, stage_more[s][i], NULL);
    grid_level(g);
}

static void cross_grid(Grid *g)
{
    grid_section(g, 0, -1, "CROSS", P_VOCODE, P_CONVERSE, PAGE_ENGINE);
    grid_section(g, 1, -1, "CROSS RHYTHM", P_X_GATE_ON, P_X_STUT_ON - 1, PAGE_RHYTHM);
    grid_level(g);
}

/* a macro on the front page: the settings it plays over, so BLEND's is the way to the vocoder, the morph and the rest
 * of the cross-modulation */
static void macro_grid(Grid *g, char *title, int n)
{
    static const char *const t[MACROS] = {"what CHOP moves", "what DRIFT moves", "what DIRT moves", "what AIR moves", "what BLEND moves"};
    snprintf(title, n, "%s", t[ui.macro]);
    if (ui.macro == 4) { cross_grid(g); return; }
    if (ui.macro == 2) { stage_grid(g, 2); return; }
    if (ui.macro == 3) {
        grid_put(g, 0, ROW_HEADER, "ECHO, SPACE, WIDTH");
        grid_put(g, 0, P_ECHO, NULL), grid_put(g, 0, P_SPACE, NULL), grid_put(g, 0, P_WIDTH, NULL);
        grid_put(g, 1, ROW_HEADER, "MIX");
        grid_put(g, 1, P_ECHO_LEVEL, NULL), grid_put(g, 1, P_SPACE_LEVEL, NULL);
        grid_level(g);
        return;
    }
    for (int v = 0; v < 2; v++) {
        int b = v * OSC_STRIDE;
        if (ui.macro == 0) {
            grid_section(g, v, -1, v ? "RHYTHM B" : "RHYTHM A", P_A_GATE_ON + b, P_A_STUT_ON - 1 + b, PAGE_RHYTHM);
            continue;
        }
        static const short id[3] = {P_A_TUNE, P_A_SIZE, P_A_PAN};
        grid_put(g, v, ROW_HEADER, v ? "VOICE B" : "VOICE A");
        for (int k = 0; k < 3; k++)
            if (param_shown(id[k] + b)) grid_put(g, v, id[k] + b, NULL);
    }
    grid_level(g);
    if (ui.macro == 0)
        for (int v = 0; v < 2; v++)
            grid_section(g, v, -1, v ? "STUTTER B" : "STUTTER A", P_A_STUT_ON + v * OSC_STRIDE, P_A_STUT_CHANCE + v * OSC_STRIDE, PAGE_RHYTHM);
    else grid_put(g, 0, ROW_HEADER, "FILTER"), grid_put(g, 0, P_TONE, NULL);
    grid_level(g);
}

/* what the pop-up shows for PLAY's selection */
static void popup_grid(Grid *g, char *title, int n)
{
    memset(g, 0, sizeof *g);
    if (on_front() && ui.macro >= 0) { macro_grid(g, title, n); return; }
    if (ui.stage >= 0) {
        static const char *const t[5] = {"the cross stage", "the filter and the strings", "drive, fold, crush", "the echo", "the space"};
        snprintf(title, n, "%s", t[ui.stage]);
        stage_grid(g, ui.stage);
        return;
    }
    int q = ui.cell, v = SEQ_VOICE(q);
    if (v == SEQ_X) {
        if (q == SEQ_X) {
            snprintf(title, n, "the cross ring");
            cross_grid(g);
            return;
        } else {
            snprintf(title, n, "the cross stutter");
            grid_section(g, 0, -1, "CROSS STUTTER", P_X_STUT_ON, P_X_STUT_CHANCE, PAGE_RHYTHM);
            grid_put(g, 1, ROW_HEADER, "ITS RATE");
            grid_put(g, 1, P_X_RATE, NULL);
        }
        grid_level(g);
        return;
    }
    int b = v * OSC_STRIDE;
    char *hv = v ? "VOICE B" : "VOICE A";
    if (q >= SEQ_SA) {
        snprintf(title, n, "voice %c's stutter", 'A' + v);
        grid_section(g, 0, -1, v ? "STUTTER B" : "STUTTER A", P_A_STUT_ON + b, P_A_STUT_CHANCE + b, PAGE_RHYTHM);
        grid_put(g, 1, ROW_HEADER, "ITS RATE");
        grid_put(g, 1, P_A_RATE + b, NULL);
        grid_level(g);
        return;
    }
    snprintf(title, n, "voice %c", 'A' + v);
    static const short first[2][3] = {{P_A_STATION, P_A_MODE, P_A_SIZE}, {P_A_LEVEL, P_A_TUNE, -1}}; /* what a voice is played with */
    int open = grid_all || (ui.more >> MS_POPUP & 1);
    for (int c = 0; c < 2; c++) {
        grid_put(g, c, ROW_HEADER, c ? "" : hv);
        for (int k = 0; k < 3 && first[c][k] >= 0; k++)
            if (param_shown(first[c][k] + b)) grid_put(g, c, first[c][k] + b, NULL);
    }
    grid_more_row(g, 1, MS_POPUP, P_A_STATION + b);
    grid_level(g);
    if (!open) return;
    grid_put(g, 0, ROW_HEADER, "ENGINE AND MIX");
    for (int i = P_A_STATION; i < P_A_LFO1_WAVE; i++) {
        int seen = 0;
        for (int k = 0; k < 6; k++) seen |= first[k / 3][k % 3] == i;
        if (!seen && i < P_A_GATE_ON && param_shown(i + b)) grid_put(g, 0, i + b, NULL);
    }
    grid_section(g, 1, MS_RHYTHM, v ? "RHYTHM B" : "RHYTHM A", P_A_GATE_ON + b, P_A_STUT_ON - 1 + b, PAGE_RHYTHM);
    grid_section(g, 1, MS_LFO1, v ? "LFO B1" : "LFO A1", P_A_LFO1_WAVE + b, P_A_LFO1_DEST + b, PAGE_MOD);
    grid_section(g, 1, MS_LFO2, v ? "LFO B2" : "LFO A2", P_A_LFO2_WAVE + b, P_A_LFO2_DEST + b, PAGE_MOD);
    grid_level(g);
}

void play_popup_toggle(void)
{
    if (open_) { open_ = 0; return; }
    open_ = 1, sel = 1, col = 0, scroll = 0;
}

int play_popup_param(void)
{
    Grid g;
    char t[48];
    popup_grid(&g, t, sizeof t);
    if (!g.n) return -1;
    grid_fix_sel(&g, &sel, &col);
    return is_more(g.id[sel][col]) ? -1 : g.id[sel][col];
}

void play_popup_button(int b)
{
    Grid g;
    char t[48];
    popup_grid(&g, t, sizeof t);
    if (!g.n) { open_ = 0; return; }
    grid_fix_sel(&g, &sel, &col);
    int id = g.id[sel][col];
    if (b == B_A && !is_more(id)) { /* a station: the list for its voice; anywhere else it closes */
        open_ = 0;
        if (id == P_A_STATION || id == P_B_STATION) tune_open(id == P_B_STATION);
        return;
    }
    if (b == B_UP || b == B_DOWN) { /* the next setting in this column, round to the other end */
        int d = b == B_UP ? -1 : 1, r = sel;
        for (int k = 0; k < g.n; k++) {
            r = (r + d + g.n) % g.n;
            if (g.id[r][col] >= 0) { sel = r; break; }
        }
        return;
    }
    if (b == B_LEFT || b == B_RIGHT) {
        int c = b == B_LEFT ? 0 : 1;
        if (c != col) { col = c; grid_fix_sel(&g, &sel, &col); }
        return;
    }
    if (is_more(id)) {
        if (ui.repeating) return;
        if (b != B_Y) more_toggle(id);
    } else if (b == B_X || b == B_B) adjust_param(id, b == B_X ? 1 : -1);
    if (b == B_Y) { /* the dice on the selected section, hidden rows too */
        int ids[64];
        const char *name;
        int all = grid_all;
        grid_all = 1;
        popup_grid(&g, t, sizeof t);
        grid_all = all;
        int n = grid_section_of(&g, more_first(id), ids, 64, &name); /* (sets name first) */
        dice_ids(ids, n, name, 1.0f);
    }
    if (b == B_X || b == B_B || b == B_Y || is_more(id)) { /* rows may have come or gone: the cursor stays on its setting */
        popup_grid(&g, t, sizeof t);
        grid_seek(&g, id, &sel, &col);
    }
}

#define POP_X 18
#define POP_Y 30
#define POP_W 604
#define POP_ROWS 15
void draw_play_popup(void)
{
    Grid g;
    char title[48];
    popup_grid(&g, title, sizeof title);
    if (!g.n) return;
    int rows = g.n < POP_ROWS ? g.n : POP_ROWS, h = 28 + rows * 22 + 34; /* as tall as it needs to be */
    fill(POP_X, POP_Y, POP_W, h, C_BG);
    Uint32 edge = ui.stage >= 0 ? C_TEXT : SEQ_VOICE(ui.cell) == SEQ_X ? C_TEXT : osc_col(SEQ_VOICE(ui.cell));
    fill(POP_X, POP_Y, POP_W, 2, edge), fill(POP_X, POP_Y + h - 2, POP_W, 2, edge);
    fill(POP_X, POP_Y, 2, h, edge), fill(POP_X + POP_W - 2, POP_Y, 2, h, edge);
    text(POP_X + 14, POP_Y + 8, title, C_TEXT, 0);
    text_right(POP_X + POP_W - 14, POP_Y + 8, "X/B set  L2 fine  Y dice  A close", C_DIM, 0);
    draw_grid(&g, &sel, &col, &scroll, POP_X + 4, POP_Y + 34, (POP_W - 8) / 2, rows);
    draw_param_full(g.id[sel][col], POP_X + 14, POP_Y + 34 + rows * 22, 56);
}
