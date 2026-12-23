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
static void stage_grid(Grid *g, int s)
{
    static const char *const names[5] = {"CROSS", "FILTER", "SHAPE", "ECHO", "SPACE"};
    static const int ids[5][6] = {
        {P_VOCODE, P_VOCODE_AMT, P_BANDS, P_FM, P_FM_DIR, -1},
        {P_TONE, P_RESO, P_LOW, P_HIGH, -1},
        {P_DRIVE, P_FOLD, P_CRUSH, -1},
        {P_ECHO, -1},
        {P_SPACE, P_WIDTH, -1},
    };
    static const int more[5][4] = {
        {P_RING, P_MORPH, P_CONVERSE, P_CROSS_LEVEL},
        {P_SHAPE_LEVEL, -1},
        {P_SHAPE_LEVEL, -1},
        {P_ECHO_LEVEL, -1},
        {P_SPACE_LEVEL, P_VOLUME, -1},
    };
    grid_put(g, 0, ROW_HEADER, names[s]);
    for (int i = 0; i < 6 && ids[s][i] >= 0; i++)
        if (param_shown(ids[s][i])) grid_put(g, 0, ids[s][i], NULL);
    grid_put(g, 1, ROW_HEADER, s == 0 ? "" : "MIX");
    for (int i = 0; i < 4 && more[s][i] >= 0; i++)
        if (param_shown(more[s][i])) grid_put(g, 1, more[s][i], NULL);
    grid_level(g);
}

/* what the pop-up shows for PLAY's selection */
static void popup_grid(Grid *g, char *title, int n)
{
    memset(g, 0, sizeof *g);
    if (ui.stage >= 0) {
        static const char *const t[5] = {"the cross stage", "the filter", "drive, fold, crush", "the echo", "the space"};
        snprintf(title, n, "%s", t[ui.stage]);
        stage_grid(g, ui.stage);
        return;
    }
    int q = ui.cell, v = SEQ_VOICE(q);
    if (v == SEQ_X) {
        if (q == SEQ_X) {
            snprintf(title, n, "the cross ring");
            grid_section(g, 0, "CROSS", P_VOCODE, P_CONVERSE, PAGE_ENGINE);
            grid_section(g, 1, "CROSS RHYTHM", P_X_GATE_ON, P_X_STUT_ON - 1, PAGE_RHYTHM);
        } else {
            snprintf(title, n, "the cross stutter");
            grid_section(g, 0, "CROSS STUTTER", P_X_STUT_ON, P_X_STUT_CHANCE, PAGE_RHYTHM);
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
        grid_section(g, 0, v ? "STUTTER B" : "STUTTER A", P_A_STUT_ON + b, P_A_STUT_CHANCE + b, PAGE_RHYTHM);
        grid_put(g, 1, ROW_HEADER, "ITS RATE");
        grid_put(g, 1, P_A_RATE + b, NULL);
        grid_level(g);
        return;
    }
    snprintf(title, n, "voice %c", 'A' + v);
    grid_section(g, 0, hv, P_A_STATION + b, P_A_OSC_MIX + b, PAGE_VOICES);
    grid_section(g, 0, v ? "MIX B" : "MIX A", P_A_LEVEL + b, P_A_DRIVE + b, PAGE_MIX);
    grid_section(g, 1, v ? "RHYTHM B" : "RHYTHM A", P_A_GATE_ON + b, P_A_STUT_ON - 1 + b, PAGE_RHYTHM);
    grid_section(g, 1, v ? "LFO B1" : "LFO A1", P_A_LFO1_WAVE + b, P_A_LFO1_DEST + b, PAGE_MOD);
    grid_section(g, 1, v ? "LFO B2" : "LFO A2", P_A_LFO2_WAVE + b, P_A_LFO2_DEST + b, PAGE_MOD);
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
    return g.id[sel][col];
}

void play_popup_button(int b)
{
    Grid g;
    char t[48];
    popup_grid(&g, t, sizeof t);
    if (!g.n) { open_ = 0; return; }
    grid_fix_sel(&g, &sel, &col);
    if (b == B_A) { open_ = 0; return; }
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
    if (b == B_X || b == B_B) {
        int id = play_popup_param();
        if (id >= 0) adjust_param(id, b == B_X ? 1 : -1);
        return;
    }
    if (b == B_Y) { /* the dice on the selected section */
        int start = sel, end = sel;
        while (start > 0 && g.id[start - 1][col] != ROW_HEADER) start--;
        while (end + 1 < g.n && g.id[end + 1][col] != ROW_HEADER) end++;
        int ids[64], k = 0;
        for (int i = start; i <= end && k < 64; i++)
            if (g.id[i][col] >= 0) ids[k++] = g.id[i][col];
        undo_push("the dice");
        synth_randomize(syn, ids, k, 1.0f);
        const char *name = start > 0 && g.hdr[start - 1][col] && g.hdr[start - 1][col][0] ? g.hdr[start - 1][col] : "section";
        toast("rolled the dice on %s", name);
        ui.dirty_settings = 1;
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
    int h = 28 + POP_ROWS * 22 + 30;
    fill(POP_X, POP_Y, POP_W, h, C_BG);
    Uint32 edge = ui.stage >= 0 ? C_TEXT : SEQ_VOICE(ui.cell) == SEQ_X ? C_TEXT : osc_col(SEQ_VOICE(ui.cell));
    fill(POP_X, POP_Y, POP_W, 2, edge), fill(POP_X, POP_Y + h - 2, POP_W, 2, edge);
    fill(POP_X, POP_Y, 2, h, edge), fill(POP_X + POP_W - 2, POP_Y, 2, h, edge);
    text(POP_X + 14, POP_Y + 8, title, C_TEXT, 0);
    text_right(POP_X + POP_W - 14, POP_Y + 8, "X/B set  L2 fine  Y dice  A close", C_PANEL2, 0);
    draw_grid(&g, &sel, &col, &scroll, POP_X + 4, POP_Y + 34, (POP_W - 8) / 2, POP_ROWS);
    draw_param_full(g.id[sel][col], POP_X + 14, POP_Y + 34 + POP_ROWS * 22, 56);
}
