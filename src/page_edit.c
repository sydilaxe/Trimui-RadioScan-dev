/* page_edit.c: the EDIT pages: the two-column settings grids (build_grid), RADIO, MIX, AUDIO and the audio pop-up. */
#include "app.h"

/* ================================================================== EDIT screen */



void grid_put(Grid *g, int c, int id, const char *hdr)
{
    if (g->len[c] >= GRID_ROWS) return;
    g->id[g->len[c]][c] = id, g->hdr[g->len[c]][c] = hdr;
    g->len[c]++;
    if (g->len[c] > g->n) g->n = g->len[c];
}
/* both columns level again (gaps under the shorter), so the next sections start on the same row */
void grid_level(Grid *g)
{
    for (int c = 0; c < 2; c++)
        while (g->len[c] < g->n) grid_put(g, c, CELL_EMPTY, NULL);
}
int grid_all;

/* a voice's or the cross rhythm's setting as voice A's (P_A_*), so one rule serves all three; others as they are */
static int field_of(int id)
{
    if (id >= P_A_STATION && id <= P_B_STUT_CHANCE) return (id - P_A_STATION) % OSC_STRIDE + P_A_STATION;
    if (id >= P_X_GATE_ON && id <= P_X_STUT_CHANCE) return id - P_X_GATE_ON + P_A_GATE_ON;
    return id;
}

int param_idle(int id)
{
    const float *p = synth_params(syn);
    int f = field_of(id), base = id - f; /* base: what to add to a P_A_* field for this voice or the cross rhythm */
    if (strstr(param_label(id, p), "(unused)")) return 1; /* LIVE's size and direction, the clock out in STEREO */
    if (f > P_A_GATE_ON && f < P_A_STUT_ON && !(int)p[base + P_A_GATE_ON] &&
        !(f == P_A_RATE && (int)p[base + P_A_STUT_ON])) return 1; /* (the rate is the stutter's too) */
    if (f > P_A_STUT_ON && f <= P_A_STUT_CHANCE && !(int)p[base + P_A_STUT_ON]) return 1;
    for (int q = 0; q < SEQ_COUNT; q++) /* steps set by hand: no pulses to spread or turn */
        if ((id == SEQ_PARAM(q, 2) || id == SEQ_PARAM(q, 3)) && synth_steps(syn, q)->own) return 1;
    for (int k = 0; k < 2; k++) {
        int w = P_A_LFO1_WAVE + k * (P_A_LFO2_WAVE - P_A_LFO1_WAVE);
        if (f >= w && f < w + 4 && !(int)p[base + w + 4]) return 1; /* no destination */
        if (f == w + 1 && (int)p[base + w + 2]) return 1;          /* synced: no rate */
    }
    if (f == P_A_OSC_MIX && !(int)p[base + P_A_OSC]) return 1;
    if ((id == P_VOCODE_AMT || id == P_BANDS) && !(int)p[P_VOCODE]) return 1;
    if ((id == P_STR_CHORD || id == P_STR_RING) && p[P_STRINGS] < 0.001f) return 1;
    if (id == P_FM_DIR && p[P_FM] < 0.001f) return 1;
    for (int k = 0; k < FOLLOWERS; k++)
        if ((id == FOLLOW_P(k, DEPTH) || id == FOLLOW_P(k, SPEED)) && !(int)p[FOLLOW_P(k, DEST)]) return 1;
    if (id > P_MIDI && id <= P_MIDI_OUT_DIV && (int)p[P_MIDI] == 3) return 1; /* MIDI clock OFF */
    return 0;
}

/* the settings a section keeps under MORE: the finer ones, and all of the second LFOs and the macros (the front page
 * plays those) */
static int param_fine(int id)
{
    static const short fine[] = {P_A_DIR, P_A_PAD, P_A_FOCUS, P_A_PAN, P_A_DRIVE, P_A_OSC, P_A_OSC_MIX, P_A_FREEZE, P_A_FREEZE_AS,
                                 P_A_GATE_STEPS, P_A_GATE_ROT, P_A_LENGTH, P_A_ATTACK, P_A_RELEASE, P_A_CHANCE,
                                 P_A_STUT_STEPS, P_A_STUT_PULSES, P_A_STUT_ROT, P_A_STUT_CHANCE, P_A_LFO1_WAVE, P_A_LFO1_SYNC,
                                 P_VOCODE_AMT, P_BANDS, P_FM, P_FM_DIR, P_RING, P_CONVERSE, P_RESO, P_LOW, P_HIGH, P_DRIVE, P_CRUSH,
                                 P_WIDTH, P_STR_CHORD, P_STR_RING, P_ROOT, P_F1_SPEED, P_F2_SPEED};
    int f = field_of(id);
    if (f >= P_A_LFO2_WAVE && f <= P_A_LFO2_DEST) return 1;
    if (id >= P_M_CHOP && id <= P_M_BLEND) return 1;
    for (unsigned i = 0; i < sizeof fine / sizeof fine[0]; i++)
        if (fine[i] == f) return 1;
    return 0;
}

int param_shown(int id) { return grid_all || !param_idle(id); }

static short more_at[MORE_B * 2]; /* a setting of each section with a MORE row */
static int more_open(int ms) { return ms < 0 || grid_all || (ui.more >> ms & 1); }
int more_first(int id) { return is_more(id) ? more_at[id - CELL_MORE] : id; }
void more_toggle(int id)
{
    if (is_more(id)) ui.more ^= 1u << ((id - CELL_MORE) % MORE_B), ui.dirty_settings = 1;
}
void grid_more_row(Grid *g, int c, int ms, int first)
{
    if (grid_all) return;
    int k = ms + c * MORE_B;
    more_at[k] = (short)first;
    grid_put(g, c, CELL_MORE + k, NULL);
}
int more_of(const Grid *g, int row, int col)
{
    for (int r = row; r < g->n; r++) {
        if (is_more(g->id[r][col])) return g->id[r][col];
        if (r > row && g->id[r][col] == ROW_HEADER) break;
    }
    return -1;
}

/* a heading, then the settings from..to that are on the page: the main ones, and with its MORE open the finer ones too */
void grid_section(Grid *g, int c, int ms, const char *hdr, int from, int to, int page)
{
    int any = 0, fine = 0; /* a section with nothing to show (idle) leaves no heading either */
    for (int i = from; i <= to; i++)
        if (param_info[i].page == page && param_shown(i)) any = 1, fine |= param_fine(i);
    if (!any) return;
    grid_put(g, c, ROW_HEADER, hdr);
    for (int i = from; i <= to; i++)
        if (param_info[i].page == page && param_shown(i) && (more_open(ms) || !param_fine(i))) grid_put(g, c, i, NULL);
    if (from == P_VOCODE) grid_put(g, c, P_CROSS_MUTE, NULL); /* the cross's own on / off */
    if (fine && ms >= 0) grid_more_row(g, c, ms, from);
}
/* voice A's from..to on the left, voice B's on the right, the same setting on the same row: a row is there if either
 * voice shows it, with a gap on the side that doesn't */
static void grid_mirror(Grid *g, int ms, const char *ha, const char *hb, int from, int to, int page)
{
    int any = 0, fine = 0;
    for (int i = from; i <= to; i++)
        if (param_info[i].page == page && (param_shown(i) || param_shown(i + OSC_STRIDE))) any = 1, fine |= param_fine(i);
    if (!any) return;
    grid_level(g);
    grid_put(g, 0, ROW_HEADER, ha);
    grid_put(g, 1, ROW_HEADER, hb);
    for (int i = from; i <= to; i++) {
        if (param_info[i].page != page || (!more_open(ms) && param_fine(i))) continue;
        int a = param_shown(i), b = param_shown(i + OSC_STRIDE);
        if (!a && !b) continue;
        grid_put(g, 0, a ? i : CELL_EMPTY, NULL);
        grid_put(g, 1, b ? i + OSC_STRIDE : CELL_EMPTY, NULL);
    }
    if (fine) grid_more_row(g, 0, ms, from), grid_more_row(g, 1, ms, from + OSC_STRIDE);
    grid_level(g);
}

void build_grid(int tab, Grid *g)
{
    memset(g, 0, sizeof *g);
    switch (tab) {
    case TAB_VOICES: grid_mirror(g, MS_VOICE, "VOICE A", "VOICE B", P_A_STATION, P_A_STATION + OSC_STRIDE - 1, PAGE_VOICES); break;
    case TAB_RHYTHM:
        grid_put(g, 0, ROW_HEADER, "CLOCK"); /* (Wi-Fi sync, the fade and the hops' timing are on SETUP) */
        grid_put(g, 0, P_BPM, NULL);
        grid_put(g, 1, ROW_HEADER, "");
        grid_put(g, 1, P_ENERGY, NULL);
        grid_level(g);
        grid_mirror(g, MS_RHYTHM, "RHYTHM A", "RHYTHM B", P_A_GATE_ON, P_A_STUT_ON - 1, PAGE_RHYTHM);
        grid_mirror(g, MS_STUT, "STUTTER A", "STUTTER B", P_A_STUT_ON, P_A_STUT_CHANCE, PAGE_RHYTHM);
        /* the cross rhythm that brings the cross effects in, and its stutter on the mix after them */
        grid_section(g, 0, MS_XRHYTHM, "CROSS RHYTHM", P_X_GATE_ON, P_X_STUT_ON - 1, PAGE_RHYTHM);
        grid_section(g, 1, MS_XSTUT, "CROSS STUTTER", P_X_STUT_ON, P_X_STUT_CHANCE, PAGE_RHYTHM);
        grid_level(g);
        break;
    case TAB_ENGINE: /* the stages, in the order of the RINGS page's circles (the cross first), the key and the macros */
        grid_section(g, 0, MS_CROSS, "CROSS", P_VOCODE, P_CONVERSE, PAGE_ENGINE);
        grid_section(g, 0, MS_SHAPE, "SHAPE", P_TONE, P_CRUSH, PAGE_ENGINE);
        grid_section(g, 1, MS_SPACE, "SPACE", P_ECHO, P_WIDTH, PAGE_ENGINE);
        grid_put(g, 1, ROW_HEADER, "STRINGS AND KEY");
        for (int i = P_STRINGS; i <= P_STR_RING; i++)
            if (param_shown(i) && (more_open(MS_STRINGS) || !param_fine(i))) grid_put(g, 1, i, NULL);
        if (more_open(MS_STRINGS)) grid_put(g, 1, P_ROOT, NULL);
        grid_more_row(g, 1, MS_STRINGS, P_STRINGS);
        grid_section(g, 1, MS_MACROS, "MACROS", P_M_CHOP, P_M_BLEND, PAGE_ENGINE);
        grid_level(g);
        break;
    case TAB_MOD:
        grid_mirror(g, MS_LFO1, "LFO A1", "LFO B1", P_A_LFO1_WAVE, P_A_LFO1_DEST, PAGE_MOD);
        grid_mirror(g, MS_LFO2, "LFO A2", "LFO B2", P_A_LFO2_WAVE, P_A_LFO2_DEST, PAGE_MOD);
        grid_section(g, 0, MS_FOLLOW, "FOLLOWER 1", P_F1_DEST, P_F1_SPEED, PAGE_MOD);
        grid_section(g, 1, MS_FOLLOW, "FOLLOWER 2", P_F2_DEST, P_F2_SPEED, PAGE_MOD);
        grid_level(g);
        grid_section(g, 0, MS_SCAN, "RADIO SCAN", P_SCAN_POOL, P_DIAL, PAGE_MOD);
        grid_level(g);
        break;
    }
}

/* the selected cell kept on a setting: in its column, the nearest setting to its row */
void grid_fix_sel(const Grid *g, int *row, int *col)
{
    if (*col < 0 || *col > 1) *col = 0;
    if (*row < 0) *row = 0;
    if (*row >= g->n) *row = g->n - 1;
    for (int d = 0; d < g->n; d++)
        for (int s = -1; s <= 1; s += 2) {
            int r = *row + d * s;
            if (r >= 0 && r < g->n && g->id[r][*col] >= 0) { *row = r; return; }
        }
}

/* the cursor put back on setting id after rows came or went (a change, a MORE row); unchanged if it's gone */
void grid_seek(const Grid *g, int id, int *row, int *col)
{
    for (int r = 0; r < g->n && id >= 0; r++)
        for (int c = 0; c < 2; c++)
            if (g->id[r][c] == id) { *row = r, *col = c; return; }
}

/* the settings of the section that holds id (its column, between headings) and the section's name: g is built with
 * grid_all set, so the dice and mutation reach what MORE and idle rows hide */
int grid_section_of(const Grid *g, int id, int *ids, int max, const char **name)
{
    int row = -1, c = 0;
    grid_seek(g, id, &row, &c);
    *name = "section";
    if (row < 0) return 0;
    int start = row, end = row, k = 0;
    while (start > 0 && g->id[start - 1][c] != ROW_HEADER) start--;
    while (end + 1 < g->n && g->id[end + 1][c] != ROW_HEADER) end++;
    for (int i = start; i <= end && k < max; i++)
        if (g->id[i][c] >= 0) ids[k++] = g->id[i][c];
    if (start > 0 && g->hdr[start - 1][c] && g->hdr[start - 1][c][0]) *name = g->hdr[start - 1][c];
    return k;
}

/* the setting a row's label shows, shortened where the column's heading already says it (RHYTHM A: "Steps") */
static const char *grid_label(int id, const float *p)
{
    const char *l = param_label(id, p);
    if (!strncmp(l, "Rhythm ", 7)) return l + 7;
    if (!strncmp(l, "Stutter ", 8)) return l + 8;
    if (!strncmp(l, "Vocode ", 7)) return l + 7;
    return l;
}

static void draw_tabs(void)
{
    int x = 12;
    for (int i = 0; i < TAB_COUNT; i++) {
        int sel = ui.tab == i;
        if (sel) disc(x, 16, 7, C_LEAF);
        else circle(x, 16, 7, C_DIM);
        text(x + 14, 7, tab_names[i], sel ? C_TEXT : C_DIM, 0);
        x += 14 + (int)strlen(tab_names[i]) * FONT_W + 16; /* (all eight just fit) */
    }
}

/* where a value sits between its parameter's ends, 0..1 (log parameters on a log scale) */
static float param_frac(int id, float v)
{
    const ParamInfo *pi = &param_info[id];
    float f = pi->log ? logf(v / pi->min) / logf(pi->max / pi->min) : (v - pi->min) / (pi->max - pi->min);
    return f < 0 ? 0 : f > 1 ? 1 : f;
}

static void draw_param_row(int id, int x, int y, int knob_x, int val_x, int val_chars, int selected)
{
    const ParamInfo *pi = &param_info[id];
    const float *p = synth_params(syn);
    text(x, y, grid_label(id, p), selected ? C_TEXT : C_DIM, (knob_x - x - 12) / FONT_W);
    int ky = y + 8;
    char val[128];
    if (!strcmp(pi->unit, "station")) {
        int idx = (int)p[id], o = id == P_A_STATION ? 0 : 1;
        snprintf(val, sizeof val, "%s", idx >= 0 && idx < stations.count ? stations.items[idx].name : "no station");
        if (ui.pending_station[o] >= -1) strcat(val, " ...");
        disc(knob_x, ky, 6, state_col(o));
        text(val_x, y, val, selected ? C_TEXT : C_DIM, val_chars);
        return;
    }
    param_format_ctx(id, p, val, sizeof val);
    Uint32 kc = selected ? C_LEAF : C_DIM;
    if (id >= P_A_STATION && id <= P_B_STUT_CHANCE) kc = selected ? osc_col(id >= P_B_STATION) : C_DIM;
    if (pi->choices) {
        int n = (int)pi->max + 1, v = (int)p[id];
        circle(knob_x, ky, 8, C_PANEL2); /* choices: a dot orbiting to its position */
        int dx, dy;
        polar(knob_x, ky, 8, (float)v / n, &dx, &dy);
        disc(dx, dy, 3, kc);
    } else {
        knob(knob_x, ky, 9, param_frac(id, p[id]), pi->min < 0 && !pi->log, kc);
    }
    text(val_x, y, val, selected ? C_TEXT : C_DIM, val_chars);
}

#define GRID_VISIBLE 14
#define GRID_COL_W 316
/* a two-column grid of settings: `rows` rows from (gx, gy), each column colw wide, scrolled to keep the selected one
 * (and its heading) in view, with the page's sections ticked down the right edge when it doesn't all fit. The EDIT
 * pages and PLAY's pop-up */
void draw_grid(const Grid *gp, int *sel, int *col, int *scroll, int gx, int gy, int colw, int rows)
{
    const Grid g = *gp;
    grid_fix_sel(&g, sel, col);
    if (*sel < *scroll + 1) *scroll = *sel - 1; /* (its heading in view too) */
    if (*sel >= *scroll + rows - 1) *scroll = *sel - rows + 2;
    if (*scroll > g.n - rows) *scroll = g.n - rows;
    if (*scroll < 0) *scroll = 0;
    for (int r = 0; r < rows && *scroll + r < g.n; r++) {
        int i = *scroll + r, y = gy + r * 22;
        for (int c = 0; c < 2; c++) {
            int x0 = gx + c * colw, x = x0 + 12, id = g.id[i][c];
            if (id == CELL_EMPTY) continue;
            if (id == ROW_HEADER) {
                const char *h = g.hdr[i][c];
                int tw = (int)strlen(h) * FONT_W;
                text(x, y + 2, h, C_LEAF, 0);
                fill(x + tw + (tw ? 10 : 0), y + 11, x0 + colw - 8 - (x + tw + (tw ? 10 : 0)), 1, C_PANEL2);
                if (!strncmp(h, "LFO ", 4)) { /* the LFO moving, live: a dot riding a short track */
                    int o = h[4] == 'B', k = h[5] == '2', w = 40, cx = x0 + colw - 16 - w;
                    int on = (int)synth_get_param(syn, LFO_PARAM(o, k, DEST)) != LFO_OFF &&
                             synth_get_param(syn, LFO_PARAM(o, k, DEPTH)) > 0.001f;
                    fill(cx - w - 6, y + 4, 2 * w + 12, 15, C_BG);
                    fill(cx - w, y + 11, 2 * w, 1, on ? C_DIM : C_PANEL2);
                    disc(cx + (int)(synth_lfo_value(syn, o, k) * w), y + 11, 4, on ? osc_col(o) : C_PANEL2);
                }
                continue;
            }
            int on = i == *sel && c == *col;
            if (on) fill(x0, y - 2, colw - 4, 22, C_SEL);
            if (is_more(id)) { /* the section's finer settings: A shows or folds them */
                int open = ui.more >> ((id - CELL_MORE) % MORE_B) & 1;
                text(x, y, open ? "less" : "more ...", on ? C_LEAF : C_OFF, 0);
                continue;
            }
            draw_param_row(id, x, y, x0 + 150, x0 + 163, (x0 + colw - 6 - (x0 + 163)) / FONT_W, on);
        }
    }
    fill(gx + colw - 2, gy, 1, rows * 22 - 4, C_PANEL); /* between the columns */
    if (g.n > rows) { /* the page at the right edge: what's on screen, a tick for each section, the one you're in lit */
        int top = gy, h = rows * 22 - 4, cur = -1, ex = gx + 2 * colw;
        for (int r = 0; r <= *sel; r++)
            if (g.id[r][*col] == ROW_HEADER) cur = r;
        fill(ex - 4, top, 1, h, C_PANEL);
        fill(ex - 5, top + *scroll * h / g.n, 3, rows * h / g.n, C_PANEL2);
        for (int r = 0; r < g.n; r++)
            if (g.id[r][0] == ROW_HEADER || g.id[r][1] == ROW_HEADER)
                fill(ex - 8, top + r * h / g.n, 8, 2, r == cur ? C_LEAF : C_DIM);
    }
}

/* the selected setting in full, as the columns cut long names and values short */
void draw_param_full(int id, int x, int y, int chars)
{
    const float *p = synth_params(syn);
    if (is_more(id)) { text(x, y, "A: the finer settings of this section, shown or folded away", C_DIM, chars); return; }
    if (id >= 0) {
        char val[160], b[200];
        if (!strcmp(param_info[id].unit, "station")) {
            int idx = (int)p[id];
            snprintf(val, sizeof val, "%s", idx >= 0 && idx < stations.count ? stations.items[idx].name : "no station");
        } else
            param_format_ctx(id, p, val, sizeof val);
        snprintf(b, sizeof b, "%s: %s", param_label(id, p), val);
        text(x, y, b, C_TEXT, chars);
    }
}

static void draw_param_page(void)
{
    Grid g;
    build_grid(ui.tab, &g);
    int *sel = &ui.sel[ui.tab], *col = &ui.col[ui.tab];
    draw_grid(&g, sel, col, &ui.scroll[ui.tab], 4, 40, GRID_COL_W, GRID_VISIBLE);
    if (g.n) draw_param_full(g.id[*sel][*col], 16, 40 + GRID_VISIBLE * 22 + 2, 61);
}

/* ------------------------------------------------------------------ MIX page: a fader for every level */

const char *const mix_group_names[MG_COUNT] = {"VOICE A", "VOICE B", "EFFECTS", "MASTER"};
const MixStrip mix_strips[] = { /* in Left / Right order */
    {P_A_LEVEL, MIX_A, MG_A, 0, 0, -1, "level"},           {P_A_DRIVE, -1, MG_A, 0, 1, -1, "drive"},
    {P_B_LEVEL, MIX_B, MG_B, 1, 0, -1, "level"},           {P_B_DRIVE, -1, MG_B, 1, 1, -1, "drive"},
    {P_CROSS_LEVEL, MIX_CROSS, MG_FX, 2, 0, 0, "cross"},  {P_SHAPE_LEVEL, MIX_SHAPE, MG_FX, 3, 0, 2, "shape"},
    {P_ECHO_LEVEL, MIX_ECHO, MG_FX, 4, 0, 3, "echo"},     {P_SPACE_LEVEL, MIX_SPACE, MG_FX, 5, 0, 4, "space"},
    {P_LIMIT, MIX_LIMIT, MG_MASTER, 6, 0, -1, "limit"},    {P_LIM_RELEASE, -1, MG_MASTER, 6, 1, -1, "rel"},
    {P_VOLUME, MIX_OUT, MG_MASTER, 7, 0, -1, "volume"},    {P_LIM_CEILING, -1, MG_MASTER, 7, 1, -1, "ceil"},
    {P_AUTO_LEVEL, -1, MG_MASTER, 8, 0, -1, "auto"},
};
#define MIX_W 62      /* strip width; the two voice strips are wider */
#define MIX_W_VOICE 88
#define MIX_TOP 84
#define MIX_BOT 236
#define MIX_KNOB_Y 288

static int mix_strip_x(int strip) { return 15 + (strip < 2 ? strip * MIX_W_VOICE : 2 * MIX_W_VOICE + (strip - 2) * MIX_W); }
static int mix_strip_w(int strip) { return strip < 2 ? MIX_W_VOICE : MIX_W; }

static Uint32 mix_group_col(int g) { return g == MG_A ? C_LEAF : g == MG_B ? C_AMBER : g == MG_FX ? C_WATER : C_TEXT; }



/* short value for under a control: the full one without its " dB" (shown in full for the selected control) */
static void mix_short_value(int id, char *b, int n)
{
    param_format_ctx(id, synth_params(syn), b, n);
    size_t len = strlen(b);
    if (len > 3 && !strcmp(b + len - 3, " dB")) b[len - 3] = 0;
}

static void draw_mix_fader(const MixStrip *m, int cx, int sel, const float *p)
{
    Uint32 col = mix_group_col(m->group);
    int h = MIX_BOT - MIX_TOP;
    int tx = cx - 6; /* the track, with the meter to its right */
    fill(tx - 1, MIX_TOP, 3, h, C_PANEL2);
    float f = param_frac(m->id, p[m->id]);
    int ty = MIX_BOT - (int)(f * h);
    int muted = (m->id == P_A_LEVEL || m->id == P_B_LEVEL) && voice_muted(m->id == P_B_LEVEL);
    fill(tx - 1, ty, 3, MIX_BOT - ty, muted ? C_RUST : sel ? col : mix_col(C_PANEL2, col, 0.6f));
    float unity = !strcmp(param_info[m->id].unit, "lvl") ? param_frac(m->id, 1.0f) :
                  m->id == P_VOLUME ? param_frac(m->id, 0.0f) : -1;
    if (unity >= 0) { int uy = MIX_BOT - (int)(unity * h); fill(tx - 9, uy, 4, 1, C_DIM); }
    fill(tx - 11, ty - 4, 23, 9, sel ? C_TEXT : C_DIM); /* thumb */
    fill(tx - 9, ty, 19, 1, C_BG);
    if (m->meter >= 0) {
        float mv = synth_mix_meter(syn, m->meter);
        int mx = cx + 10;
        fill(mx, MIX_TOP, 5, h, C_PANEL);
        if (m->meter == MIX_LIMIT) { /* gain reduction grows down from the top */
            int gh = (int)(fminf(mv * 2.0f, 1.0f) * h);
            fill(mx, MIX_TOP, 5, gh, C_RUST);
        } else {
            float db = 20.0f * log10f(mv + 1e-6f), mf = (db + 48.0f) / 48.0f; /* -48 .. 0 dB */
            mf = mf < 0 ? 0 : mf > 1 ? 1 : mf;
            int mh = (int)(mf * h);
            fill(mx, MIX_BOT - mh, 5, mh, db > -1.0f ? C_RUST : db > -9.0f ? C_AMBER : col);
        }
    }
    char v[24];
    mix_short_value(m->id, v, sizeof v);
    text_center(cx, MIX_BOT + 8, muted ? "muted" : v, muted ? C_RUST : sel ? C_TEXT : C_DIM, 7);
}

static void draw_mix_knob(const MixStrip *m, int cx, int sel, const float *p)
{
    Uint32 col = mix_group_col(m->group);
    int w = mix_strip_w(m->strip);
    if (sel) fill(cx - w / 2 + 2, MIX_KNOB_Y - 26, w - 4, 66, C_SEL);
    text_center(cx, MIX_KNOB_Y - 24, m->name, sel ? C_TEXT : C_DIM, 7);
    knob(cx, MIX_KNOB_Y + 4, 13, param_frac(m->id, p[m->id]), 0, sel ? col : C_DIM);
    char v[24];
    mix_short_value(m->id, v, sizeof v);
    text_center(cx, MIX_KNOB_Y + 20, v, sel ? C_TEXT : C_DIM, 7);
}

static void draw_mix_page(void)
{
    const float *p = synth_params(syn);
    if (ui.sel[TAB_MIX] < 0 || ui.sel[TAB_MIX] >= MIX_N) ui.sel[TAB_MIX] = 0;
    /* group headings over their strips */
    for (int g = 0; g < MG_COUNT; g++) {
        int first = -1, last = -1;
        for (int i = 0; i < MIX_N; i++)
            if (mix_strips[i].group == g) { if (first < 0) first = mix_strips[i].strip; last = mix_strips[i].strip; }
        int x0 = mix_strip_x(first) + 4, x1 = mix_strip_x(last) + mix_strip_w(last) - 4;
        Uint32 col = mix_group_col(g);
        text_center((x0 + x1) / 2, 36, mix_group_names[g], mix_col(C_DIM, col, 0.6f), 0);
        fill(x0, 58, x1 - x0, 1, mix_col(C_PANEL2, col, 0.4f));
    }
    const MixStrip *cur = &mix_strips[ui.sel[TAB_MIX]];
    for (int i = 0; i < MIX_N; i++) { /* the selected fader's strip is lit */
        const MixStrip *m = &mix_strips[i];
        if (m->knob) continue;
        int x = mix_strip_x(m->strip), w = mix_strip_w(m->strip), cx = x + w / 2, sel = m == cur;
        if (sel) fill(x + 2, 62, w - 4, MIX_BOT - 62 + 30, C_SEL);
        text_center(cx, 62, m->name, sel ? C_TEXT : C_DIM, 7);
        draw_mix_fader(m, cx, sel, p);
    }
    for (int i = 0; i < MIX_N; i++)
        if (mix_strips[i].knob)
            draw_mix_knob(&mix_strips[i], mix_strip_x(mix_strips[i].strip) + mix_strip_w(mix_strips[i].strip) / 2,
                          &mix_strips[i] == cur, p);
    char full[64], line_[160];
    param_format_ctx(cur->id, p, full, sizeof full);
    snprintf(line_, sizeof line_, "%s %s  %s", mix_group_names[cur->group], param_info[cur->id].label, full);
    char *val = strstr(line_, full);
    for (char *c = line_; *c && c < val; c++) *c = (char)tolower((unsigned char)*c); /* names in lower case */
    text(24, 340, line_, C_TEXT, 36);
    text_right(624, 340, "A mute  B fine", C_DIM, 0);
}

/* the parameter selected on a list page (VOICES, RHYTHM, ENGINE), or -1 */
static const char *const ar_names[AR_COUNT] = {"DEVICES", "Output", "Input", "Out Channels", "In Channels",
                                               "Routing", "Buffer", "Latency Test", "LIVE INPUT", "In Gain",
                                               "In Channels Used", "Hum Filter", "Low Cut",
                                               "Noise Gate", "Follower 1 In", "Follower 2 In",
                                               "TIME", "Wi-Fi Sync", "Start/Stop Fade", "Station Hop",
                                               "CLOCK OUT AND MIDI CLOCK", "", "", "", "", "", "", "",
                                               "", "", "RECORDING", "Record", "Rec Stems", "Rec As Station",
                                               "Record Back", "STATIONS", "Check Stations", "Station Lost",
                                               "STICKS (BRICK PRO)", "Left Stick", "Right Stick",
                                               "MIDI AND LOG", "MIDI Map", "Log"};
/* the clock-out and MIDI-clock rows are settings (settings.cfg, MIDI learn aside): AR_OUTPUT .. AR_MIDI_OUT_DIV */
_Static_assert(AR_MIDI_OUT_DIV - AR_OUTPUT == P_MIDI_OUT_DIV - P_OUTPUT, "AUDIO's clock rows follow the params");
int ar_param(int r)
{
    if (r >= AR_OUTPUT && r <= AR_MIDI_OUT_DIV) return P_OUTPUT + (r - AR_OUTPUT);
    return r == AR_SYNC ? P_SYNC : r == AR_FADE ? P_FADE : r == AR_HOP ? P_HOP : -1;
}
const char *ar_name(int r) { return ar_param(r) >= 0 ? param_label(ar_param(r), synth_params(syn)) : ar_names[r]; }
#define AR_VISIBLE 16 /* rows on screen at once: the page scrolls to keep the selected one in view */
int ar_header(int r) { return r == AR_H_DEV || r == AR_H_LIVE || r == AR_H_TIME || r == AR_H_CLOCK || r == AR_H_REC || r == AR_H_STATIONS || r == AR_H_STICKS || r == AR_H_MORE; }
static int section_of_row(int r) { while (r > 0 && !ar_header(r)) r--; return r; }
/* SETUP's sections: one open at a time (the one the cursor is in, or the last opened), the others only their headings */
static int ar_open = AR_H_DEV;
int ar_section_open(void) { return ar_open; }
void ar_section_toggle(int h) { ar_open = ar_open == h ? -1 : h; }
/* a row that isn't shown: its section is folded, or it does nothing as things are set (STEREO, MIDI clock OFF) */
int ar_idle(int r) { return ar_param(r) >= 0 && param_idle(ar_param(r)); }
int ar_hidden(int r) { return !grid_all && !ar_header(r) && (section_of_row(r) != ar_open || ar_idle(r)); }
static float in_meter; /* the live input's peak as shown, decaying */

void audio_row_value(int r, char *v, int n)
{
    UaStatus a;
    if (use_bio) ua_status(&a);
    else memset(&a, 0, sizeof a);
    float ms = 0.f;
    if (ar_param(r) >= 0) { param_format_ctx(ar_param(r), synth_params(syn), v, n); return; }
    switch (r) {
    case AR_OUT:
    case AR_IN: {
        if (!use_bio) { snprintf(v, n, "%s", r == AR_IN ? "none (RS_AUDIO_PATH=sdl)" : adev_name[0] ? adev_name : "speaker / headphones"); break; }
        int au = r == AR_IN ? a.in_auto : a.out_auto;
        const char *nm = r == AR_IN ? a.in_name : a.out_name;
        snprintf(v, n, "%s%s", au ? "AUTO: " : "", nm[0] ? nm : "none");
        break;
    }
    case AR_OUTPAIR:
    case AR_INPAIR: {
        int ch = r == AR_INPAIR ? a.in_ch : a.out_ch, pr = r == AR_INPAIR ? a.in_pair : a.out_pair;
        if (!use_bio || ch <= 0) snprintf(v, n, "-");
        else snprintf(v, n, "%d-%d of %d", pr * 2 + 1, pr * 2 + 2, ch);
        break;
    }
    case AR_MC: /* the routing page's preset; A opens it */
        if (!use_bio) { snprintf(v, n, "%s (not on the SDL path)", uar_page_preset_name(&rpage)); break; }
        uar_row_value(v, n, &rpage);
        break;
    case AR_BUFFER:
        if (!use_bio) snprintf(v, n, "%d frames (RS_BUFFER)", audio_buffer);
        else snprintf(v, n, "%s%d frames, ~%.0f ms", a.buffer_auto ? "AUTO " : "", a.buffer, a.latency_ms);
        break;
    case AR_LATENCY: {
        int lt = use_bio ? ua_latency_result(&ms) : 0;
        if (!use_bio) snprintf(v, n, "-");
        else if (lt == 2) snprintf(v, n, "%.1f ms round trip", ms);
        else snprintf(v, n, "%s", lt == 1 ? "listening..." : lt == -1 ? "nothing came back" : "A: out to in, by a cable");
        break;
    }
    case AR_GAIN: snprintf(v, n, "%+d dB", in_set.gain_db); break;
    case AR_INMODE: snprintf(v, n, "%s", in_mode_names[in_set.mode]); break;
    case AR_HUM: snprintf(v, n, "%s%s", in_hum_names[in_set.hum], in_set.hum ? " + 3 harmonics" : ""); break;
    case AR_LOWCUT:
        if (in_set.lowcut) snprintf(v, n, "%.0f Hz", in_lowcut_hz[in_set.lowcut]);
        else snprintf(v, n, "OFF");
        break;
    case AR_GATE:
        if (in_set.gate) snprintf(v, n, "below %.0f dB", in_gate_db[in_set.gate]);
        else snprintf(v, n, "OFF");
        break;
    case AR_FOLLOW1: case AR_FOLLOW2: {
        int k = r - AR_FOLLOW1;
        follow_name(in_set.follow[k], v, n);
        if (in_set.follow[k]) {
            size_t l = strlen(v);
            snprintf(v + l, n - l, "  %3.0f%%", synth_follow_value(syn, k) * 100);
        }
        break;
    }
    case AR_REC:
        if (rec_active()) snprintf(v, n, "RECORDING %d:%02d  (A: stop)", (int)rec_seconds() / 60, (int)rec_seconds() % 60);
        else snprintf(v, n, "A: start, into rec/");
        break;
    case AR_REC_STEMS: snprintf(v, n, "%s", rec_stems ? "ON: the mix + A, B, X" : "OFF: the mix"); break;
    case AR_REC_STATION: snprintf(v, n, "%s", rec_station ? "ON: joins the stations" : "OFF"); break;
    case AR_REC_BACK:
        if (!rec_back) snprintf(v, n, "OFF: from the press");
        else snprintf(v, n, "%d s  (%.0f s kept)", rec_back_secs[rec_back], rec_back_seconds());
        break;
    case AR_CHECK: check_status(v, n); break;
    case AR_LOST: snprintf(v, n, "%s", ui.lost_hop ? "HOP on to the next" : "WAIT for it"); break;
    case AR_STICK_L:
    case AR_STICK_R: snprintf(v, n, "%s", stick_stay[r == AR_STICK_R] ? "STAY where it's left" : "SPRING BACK"); break;
    case AR_MIDIMAP: snprintf(v, n, "%d CCs%s  (A: RadioScan's)", midimap_count(), access(midimap_path, F_OK) ? "" : ", learned"); break;
    case AR_LOG: {
        static const char *const lv[] = {"OFF", "BASIC (every 10 s)", "DETAIL (every second)"};
        snprintf(v, n, "%s", lv[perf_level() < 0 ? 0 : perf_level() > 2 ? 2 : perf_level()]);
        break;
    }
    default: v[0] = 0;
    }
}

static void draw_audio_page(void)
{
    int *sel = &ui.sel[TAB_AUDIO];
    if (*sel < 0 || *sel >= AR_COUNT) *sel = AR_H_DEV;
    if (!ar_header(*sel)) ar_open = section_of_row(*sel);
    if (ar_hidden(*sel)) *sel = section_of_row(*sel);
    char v[160];
    int vis[AR_COUNT], nv = 0, at = 0, live_at = -1; /* the rows shown (idle ones left out), and where sel is */
    for (int r = 0; r < AR_COUNT; r++)
        if (!ar_hidden(r)) {
            if (r == *sel) at = nv;
            if (r == AR_H_LIVE) live_at = nv;
            vis[nv++] = r;
        }
    static int top; /* the first row on screen */
    if (at - 1 < top) top = at - 1 < 0 ? 0 : at - 1; /* (its heading too, at the top) */
    if (at >= top + AR_VISIBLE) top = at - AR_VISIBLE + 1;
    if (top > nv - AR_VISIBLE) top = nv - AR_VISIBLE;
    if (top < 0) top = 0;
    for (int i = top; i < top + AR_VISIBLE && i < nv; i++) {
        int r = vis[i], y = 38 + (i - top) * 18;
        if (ar_header(r)) {
            if (r == *sel) fill(14, y - 1, 626, 18, C_SEL);
            text(24, y, r == ar_open ? "-" : "+", C_DIM, 0);
            text(40, y, ar_names[r], r == *sel ? C_TEXT : C_LEAF, 0);
            fill(40 + (int)strlen(ar_names[r]) * FONT_W + 10, y + 10, 580 - (int)strlen(ar_names[r]) * FONT_W, 1, C_PANEL2);
            continue;
        }
        if (r == *sel) fill(14, y - 1, 626, 18, C_SEL);
        text(50, y, ar_name(r), r == *sel ? C_TEXT : C_DIM, 20);
        audio_row_value(r, v, sizeof v);
        text(252, y, v, r == *sel ? C_TEXT : C_DIM, 47);
    }
    /* the live input's meter, beside its heading: the level after its stage, -60 .. 0 dB, red at the top */
    float pk = in_peak;
    in_peak = 0;
    in_meter = fmaxf(pk, in_meter * 0.85f);
    float db = 20.0f * log10f(fmaxf(in_meter, 1e-4f));
    int mx = 420, my = 38 + (live_at - top) * 18 + 3, mw = 200, w = (int)((db + 60.0f) / 60.0f * mw);
    if (ar_open == AR_H_LIVE && live_at >= top && live_at < top + AR_VISIBLE) {
        fill(mx - 2, my - 2, mw + 4, 14, C_BG);
        fill(mx, my, mw, 10, C_PANEL);
        if (w > 0) fill(mx, my, w > mw ? mw : w, 10, db > -3.0f ? C_RUST : db > -12.0f ? C_AMBER : C_LEAF);
    }
    /* more rows above or below: a mark at the right edge */
    if (top > 0) fill(632, 40, 4, 12, C_PANEL2);
    if (top + AR_VISIBLE < nv) fill(632, 38 + (AR_VISIBLE - 1) * 18 + 2, 4, 12, C_PANEL2);
    /* what the hardware runs */
    char b[200];
    if (use_bio) {
        UaStatus a;
        ua_status(&a);
        /* the path, the interface's own format or ALSA converting the rate, brickio's newer USB driver or the
         * kernel's own (the hardware's format and period are in log.txt) */
        snprintf(b, sizeof b, "%s%s  driver %s  RT %s  dropouts %u%s",
                 a.duplex ? (a.have_input ? "DUPLEX" : "PLAYBACK") : a.direct_out ? "DIRECT" : "SHARED",
                 a.resampling ? " RESAMPLED" : a.native ? " NATIVE" : "", kd_loaded() ? "NEW" : "BUILT-IN",
                 a.rt > 0 ? "on" : a.rt < 0 ? "REFUSED" : "-", a.dropouts, a.in_clips ? "  INPUT CLIPS" : "");
        text(24, 38 + AR_VISIBLE * 18 + 2, b, C_DIM, 61);
        if (link_audio) {
            char nm[64] = "";
            int on = midi_link_audio_peer(nm, sizeof nm);
            snprintf(b, sizeof b, "BRICK LINK: %s", on ? nm : "no leading Brick sending");
            text(24, 38 + AR_VISIBLE * 18 + 20, b, C_DIM, 61);
        } else if (!a.in_name[0])
            text(24, 38 + AR_VISIBLE * 18 + 20, "no input: plug a USB audio interface into the top port", C_DIM, 61);
    } else
        text(24, 38 + AR_VISIBLE * 18 + 2, "the SDL path (RS_AUDIO_PATH=sdl): no input, no device choice", C_DIM, 61);
}

/* the AUDIO page's rows, changed with left / right (A on LATENCY TEST and MIDI MAP) */
void audio_adjust(int r, int dir)
{
    int live_changed = 1;
    if (ar_header(r)) { ar_section_toggle(r); return; }
    if (ar_param(r) >= 0) { adjust_param(ar_param(r), dir); return; }
    switch (r) {
    case AR_OUT: if (use_bio) ua_cycle_device(0, dir); live_changed = 0; break;
    case AR_IN: if (use_bio) ua_cycle_device(1, dir); live_changed = 0; break;
    case AR_OUTPAIR: if (use_bio) ua_cycle_pair(0, dir); live_changed = 0; break;
    case AR_INPAIR: if (use_bio) ua_cycle_pair(1, dir); live_changed = 0; break;
    case AR_BUFFER: if (use_bio) ua_cycle_buffer(dir); live_changed = 0; break;
    case AR_MC: uar_row_adjust(dir, &rpage); live_changed = 0; ui.dirty_settings = 1; break;
    case AR_GAIN: in_set.gain_db = in_set.gain_db + dir * (ui.held[B_L2] ? 1 : 3); if (ui.held[B_L2]) pn_use(&ui.nav, PN_L2); break;
    case AR_INMODE: in_set.mode = (in_set.mode + dir + IN_MODES) % IN_MODES; break;
    case AR_HUM: in_set.hum = (in_set.hum + dir + 3) % 3; break;
    case AR_LOWCUT: in_set.lowcut = in_set.lowcut + dir < 0 ? 0 : in_set.lowcut + dir >= IN_LOWCUTS ? IN_LOWCUTS - 1 : in_set.lowcut + dir; break;
    case AR_GATE: in_set.gate = in_set.gate + dir < 0 ? 0 : in_set.gate + dir >= IN_GATES ? IN_GATES - 1 : in_set.gate + dir; break;
    case AR_FOLLOW1: case AR_FOLLOW2: {
        int *f = &in_set.follow[r - AR_FOLLOW1];
        *f = (*f + dir + FIN_COUNT) % FIN_COUNT;
        break;
    }
    case AR_LOG: perf_set_level((perf_level() + dir + 3) % 3); perf_log("LOG", "level %d", perf_level()); live_changed = 0; break;
    case AR_REC_STEMS:
        if (rec_active()) toast("from the next recording");
        rec_stems = !rec_stems, live_changed = 0, ui.dirty_settings = 1;
        break;
    case AR_REC_STATION: rec_station = !rec_station, live_changed = 0, ui.dirty_settings = 1; break;
    case AR_REC_BACK: rec_back = (rec_back + dir + REC_BACKS) % REC_BACKS, live_changed = 0, ui.dirty_settings = 1; break;
    case AR_LOST: ui.lost_hop = !ui.lost_hop, live_changed = 0, ui.dirty_settings = 1; break;
    case AR_STICK_L:
    case AR_STICK_R: stick_stay[r == AR_STICK_R] ^= 1, live_changed = 0, ui.dirty_settings = 1; break;
    default: live_changed = 0;
    }
    if (live_changed) {
        in_set.gain_db = in_set.gain_db < -24 ? -24 : in_set.gain_db > 24 ? 24 : in_set.gain_db;
        live_apply();
        ui.dirty_settings = 1;
    }
}

void audio_press_a(int r)
{
    if (ar_header(r)) ar_section_toggle(r);
    else if (r == AR_LATENCY && use_bio) { ua_latency_test(); toast("latency test: a cable from the output to the input"); }
    else if (r == AR_MIDIMAP) { midimap_reset(); toast("MIDI map: RadioScan's own (docs/MIDI.md)"); }
    else if (r == AR_MC) uar_page_open(&rpage, 1);
    else if (r == AR_REC) rec_toggle();
    else if (r == AR_CHECK) check_toggle();
    else audio_adjust(r, 1);
}

/* ------------------------------------------------------------------ the audio pop-up (brickio's uapanel): hold MENU
 * over any page. brickio's rows (devices, buffer, latency test, audio mode, driver), then the live input's stage as
 * the AUDIO page has it */
static void pop_value(char *b, int n, void *ud) { audio_row_value((int)(intptr_t)ud, b, n); }
static void pop_adjust(int dir, void *ud) { audio_adjust((int)(intptr_t)ud, dir); }
/* ROUTING (the routing page's preset: left / right step it, A opens the page), then the input's stage folded under
 * IN GAIN (brickio 0.7.3: A shows it) */
#define POP(l, r, f) {l, pop_value, pop_adjust, NULL, (void *)(intptr_t)(r), f}
static const UapRow pop_rows[] = {
    {"ROUTING", uar_row_value, uar_row_adjust, uar_row_press, &rpage, 0},
    POP("IN GAIN", AR_GAIN, UAP_ROW_FOLD),
    POP("IN CH USED", AR_INMODE, UAP_ROW_DETAIL),
    POP("HUM FILTER", AR_HUM, UAP_ROW_DETAIL),
    POP("LOW CUT", AR_LOWCUT, UAP_ROW_DETAIL),
    POP("NOISE GATE", AR_GATE, UAP_ROW_DETAIL),
};
#undef POP
static void pop_fill(int x, int y, int w, int h, unsigned rgb, void *ud) { (void)ud; fill(x, y, w, h, rgb); }
static void pop_text(int x, int y, const char *t, unsigned rgb, void *ud) { (void)ud; text(x, y, t, rgb, 0); }
void pop_draw(void)
{
    static int set;
    if (!set) set = 1, uap_set_title("RadioScan"), uap_set_rows("LIVE INPUT", pop_rows, (int)(sizeof pop_rows / sizeof pop_rows[0]));
    UapDraw d = {pop_fill, pop_text, FONT_W, FONT_H + 2, 0, C_BG, C_PANEL2, C_LEAF, C_TEXT, C_DIM, C_SEL, C_AMBER, C_RUST,
                 NULL};
    uap_draw(&d, 0, 0, SCREEN_W, SCREEN_H);
}
/* the routing page, over any page (the audio pop-up over it) */
void rpage_draw(void)
{
    UapDraw d = {pop_fill, pop_text, FONT_W, FONT_H + 2, 0, C_BG, C_PANEL2, C_LEAF, C_TEXT, C_DIM, C_SEL, C_AMBER, C_RUST,
                 NULL};
    uar_page_draw(&rpage, &d, 0, 0, SCREEN_W, SCREEN_H);
}
/* a button while it's open (and the pop-up isn't): everything but START and MENU */
int rpage_button(int b)
{
    static const int map[B_COUNT] = {[B_UP] = UAP_UP + 1, [B_DOWN] = UAP_DOWN + 1, [B_LEFT] = UAP_LEFT + 1,
                                     [B_RIGHT] = UAP_RIGHT + 1, [B_A] = UAP_A + 1, [B_B] = UAP_B + 1, [B_X] = UAP_X + 1,
                                     [B_Y] = UAP_Y + 1, [B_L1] = UAP_L1 + 1, [B_R1] = UAP_R1 + 1};
    if (!uar_page_is_open(&rpage) || uap_is_open() || b == B_START) return 0;
    if (map[b]) uar_page_button(&rpage, map[b] - 1);
    return 1;
}
/* a button while it's open: everything but START (a tap still starts and stops) */
int pop_button(int b)
{
    static const int map[B_COUNT] = {[B_UP] = UAP_UP + 1, [B_DOWN] = UAP_DOWN + 1, [B_LEFT] = UAP_LEFT + 1,
                                     [B_RIGHT] = UAP_RIGHT + 1, [B_A] = UAP_A + 1, [B_B] = UAP_B + 1, [B_X] = UAP_X + 1,
                                     [B_Y] = UAP_Y + 1, [B_L1] = UAP_L1 + 1, [B_R1] = UAP_R1 + 1};
    if (!uap_is_open() || b == B_START) return 0;
    if (map[b]) uap_button(map[b] - 1);
    return 1;
}

int page_param(void)
{
    if (ui.tab == TAB_RADIO || ui.tab == TAB_MIX || ui.tab == TAB_SCENES || ui.tab == TAB_AUDIO) return -1;
    Grid g;
    build_grid(ui.tab, &g);
    int row = ui.sel[ui.tab], col = ui.col[ui.tab];
    grid_fix_sel(&g, &row, &col);
    return g.n ? g.id[row][col] : -1;
}

int selected_param(void)
{
    int id = page_param();
    return is_more(id) ? -1 : id;
}

/* the setting MIDI LEARN would take: the selected one on a settings page or MIX, else -1 */
int learn_target(void)
{
    if (ui.screen != SCR_EDIT || ui.overlay != OV_NONE) return -1;
    if (ui.tab == TAB_MIX) return mix_strips[ui.sel[TAB_MIX]].id;
    if (ui.tab == TAB_AUDIO) { /* SETUP's TIME: the sync, the fade and the hops (the clock out and MIDI clock have no CC) */
        int r = ui.sel[TAB_AUDIO];
        return r >= AR_SYNC && r <= AR_HOP ? ar_param(r) : -1;
    }
    return selected_param();
}

/* which of the five stages the selected setting acts on (-1: a voice or nothing) */
static int selected_stage(void)
{
    if (ui.tab == TAB_MIX) return mix_strips[ui.sel[TAB_MIX]].stage;
    if (ui.tab != TAB_ENGINE) return -1;
    int id = selected_param();
    if (id >= P_VOCODE && id <= P_CONVERSE) return 0;
    if (id == P_TONE || id == P_RESO || id == P_LOW || id == P_HIGH) return 1;
    if (id == P_DRIVE || id == P_FOLD || id == P_CRUSH) return 2;
    if (id == P_ECHO) return 3;
    if (id == P_SPACE || id == P_WIDTH || id == P_VOLUME) return 4;
    return -1;
}

void draw_edit(void)
{
    fill(0, 0, SCREEN_W, SCREEN_H, C_BG);
    draw_tabs();
    if (ui.tab == TAB_RADIO) draw_radio_page();
    else if (ui.tab == TAB_MIX) draw_mix_page();
    else if (ui.tab == TAB_AUDIO) draw_audio_page();
    else if (ui.tab == TAB_SCENES) draw_scenes_page();
    else draw_param_page();

    /* the two voices, then the five stages, with the stage being edited ringed */
    for (int o = 0; o < 2; o++) {
        int cx = 30 + o * 64;
        disc(cx, 402, 26, C_PANEL);
        circle(cx, 402, 26, osc_col(o));
        draw_bloom(cx, 402, 6, 24, 30, o ? TAP_B : TAP_A, osc_col(o), 0);
    }
    draw_stages(168, 402, 64, 12, 26, selected_stage(), 0);
    draw_beat(440, 456);
    /* MIDI: the selected setting's CC, and MIDI LEARN */
    int lid = learn_target();
    if (lid >= 0) {
        char b[32];
        int cc = midimap_cc_of(lid);
        if (learn_id >= 0) snprintf(b, sizeof b, "LEARN: move a CC");
        else if (cc >= 0) snprintf(b, sizeof b, "MIDI CC %d", cc);
        else snprintf(b, sizeof b, "MIDI: no CC");
        text(462, 382, b, learn_id >= 0 ? C_AMBER : C_DIM, 17);
        text(462, 402, learn_id >= 0 ? "R2 cancel X none" : "R2 MIDI learn", C_DIM, 17);
    }
    if (raw_on) text(16, 456, "L1/R1 page  START+L1/R1 to RAW (the engine isn't heard)", C_DIM, 0);
    else text(16, 456, ui.tab == TAB_MIX ? "L1/R1 page  Y reset  R2 MIDI learn"
                       : ui.tab == TAB_AUDIO ? "X/B set  A open  hold MENU: audio"
                       : ui.tab == TAB_SCENES ? "A recall  X save  MENU+Y help"
                       : ui.tab == TAB_RADIO ? "</> group  L2+</> view  SELECT fav"
                                             : "X/B set  A more / less  Y dice", C_DIM, 0);
}

