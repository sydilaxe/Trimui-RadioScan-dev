/* page_front.c: PLAY's front page, the one RadioScan opens on: the two stations, the five macros and the eight scenes,
 * each on the screen and one press away, with what R2 plays (morph, filter, fold, space) shown between them. The six rings and the five stages are the next page (RINGS, START + R1, or
 * START + B from a station). And the station list for one voice (A on a station): the favourites, the ones heard
 * lately or all of them, over the page while it plays on. */
#include "app.h"

/* ------------------------------------------------------------------ the cursor
 * ui.front_row says which row it is on. On the macros ui.macro is the one selected, and -1 anywhere else (the Brick
 * Pro's right stick reads it); on the stations ui.cell is the voice's ring, so the pop-up (START + A), the step editor,
 * the mute and the rings page all open on that voice. */

int front_voice(void) { return SEQ_VOICE(ui.cell) == 1; }
int on_front(void) { return ui.screen == SCR_PLAY && !ui.rings; }

void front_go(int row, int at)
{
    ui.front_row = row, ui.stage = -1, ui.macro = -1;
    if (row == FR_VOICES) ui.cell = at ? SEQ_B : SEQ_A;
    else ui.cell = front_voice() ? SEQ_B : SEQ_A;
    if (row == FR_MACROS) ui.macro = at;
    if (row == FR_SCENES) ui.front_scene = at;
}

/* PLAY's two pages: the front and the rings */
void play_view(int rings)
{
    if (rings) ui.rings = 1, ui.macro = -1;
    else ui.rings = 0, front_go(FR_VOICES, front_voice());
    ui.dirty_settings = 1;
}

/* a column of the page (0 .. 7) for a place on a row, so up and down go straight */
static int column(void)
{
    if (ui.front_row == FR_VOICES) return front_voice() ? 6 : 1;
    if (ui.front_row == FR_MACROS) return ui.macro * 7 / (MACROS - 1);
    return (ui.front_scene & 3) * 2;
}

static void move(int b)
{
    int d = b == B_LEFT ? -1 : 1, c = column();
    if (b == B_LEFT || b == B_RIGHT) {
        if (ui.front_row == FR_VOICES) front_go(FR_VOICES, !front_voice());
        else if (ui.front_row == FR_MACROS) front_go(FR_MACROS, (ui.macro + d + MACROS) % MACROS);
        else ui.front_scene = (ui.front_scene & 4) | ((ui.front_scene + d) & 3);
        return;
    }
    int row = ui.front_row == FR_VOICES ? 0 : ui.front_row == FR_MACROS ? 1 : ui.front_scene < 4 ? 2 : 3;
    row = (row + (b == B_UP ? 3 : 1)) % 4;
    if (row == 0) front_go(FR_VOICES, c > 3);
    else if (row == 1) front_go(FR_MACROS, (c * (MACROS - 1) + 3) / 7);
    else front_go(FR_SCENES, c / 2 + (row == 3 ? 4 : 0));
}

static void voice_button(int b)
{
    int o = front_voice(), id = P_A_LEVEL + o * OSC_STRIDE;
    if (b == B_X || b == B_B) { /* its level (L2: fine) */
        adjust_param(id, b == B_X ? 1 : -1);
        char v[24];
        param_format_ctx(id, synth_params(syn), v, sizeof v);
        toast("voice %c level %s", 'A' + o, v);
        return;
    }
    if (ui.repeating) return;
    if (b == B_A && ui.held[B_L2]) { pn_use(&ui.nav, PN_L2); toggle_mute(o); return; }
    if (b == B_A) { tune_open(o); return; }
    if (b == B_Y) { /* the dice: another station */
        if (ui.held[B_L2]) pn_use(&ui.nav, PN_L2);
        undo_push("the station");
        int next = pool_next(o, 1);
        if (next < 0) { toast("no other station to go to"); return; }
        hop_request(o, next);
        toast("voice %c: %s", 'A' + o, stations.items[next].name);
    }
}

void front_button(int b)
{
    if (b == B_UP || b == B_DOWN || b == B_LEFT || b == B_RIGHT) { scene_confirm_drop(); move(b); return; }
    if (ui.front_row == FR_VOICES) voice_button(b);
    else if (ui.front_row == FR_MACROS) macro_button(b);
    else if (!ui.repeating) scene_slot_button(ui.front_scene, b);
}

/* for the help (MENU + Y): what's selected and what it does */
void front_help(char *name, int nn, char *what, int nw)
{
    if (ui.front_row == FR_SCENES) { scene_slot_help(ui.front_scene, name, nn, what, nw); return; }
    int o = front_voice(), idx = station_param(o);
    snprintf(name, nn, "VOICE %c: %s", 'A' + o, idx >= 0 && idx < stations.count ? stations.items[idx].name : "no station");
    snprintf(what, nw, "One of the two stations. A opens a short list of stations for it; START + A its settings: the engine, "
                       "size, level and pitch first, the rest under MORE; START + B its ring on the RINGS page.");
}

/* ------------------------------------------------------------------ the page */

#define VO_Y 34
#define VO_H 158
#define VO_W 308
#define MA_Y 218
#define HA_Y 290 /* the sound by hand: morph, filter, fold, space */
#define SC_TOP 325
#define SC_BOX_H 40

static void frame(int x, int y, int w, int h, Uint32 c)
{
    fill(x, y, w, 2, c), fill(x, y + h - 2, w, 2, c), fill(x, y, 2, h, c), fill(x + w - 2, y, 2, h, c);
}

/* text on up to two lines of n characters, split at a space where there is one */
static void two_lines(int x, int y, const char *s, int n, Uint32 c)
{
    int len = (int)strlen(s), cut = len;
    if (len > n)
        for (cut = n; cut > n / 2 && s[cut] != ' '; cut--) {}
    if (len > n && s[cut] != ' ') cut = n;
    char l[64];
    snprintf(l, sizeof l, "%.*s", cut, s);
    text(x, y, l, c, n);
    if (cut < len) text(x, y + 19, s + cut + (s[cut] == ' '), c, n);
}

static void draw_card(int o)
{
    static const char *const en[OSC_MODES] = {"LIVE", "LOOP", "WAVE", "GRAIN", "PADS"};
    const float *p = synth_params(syn);
    int x = o ? SCREEN_W - 8 - VO_W : 8, b = o * OSC_STRIDE, sel = ui.front_row == FR_VOICES && front_voice() == o;
    int tx = x + 146, muted = voice_muted(o);
    fill(x, VO_Y, VO_W, VO_H, sel ? C_SEL : C_PANEL);
    if (sel) frame(x, VO_Y, VO_W, VO_H, osc_col(o));
    draw_voice_disc(o, x + 74, VO_Y + 76, 62);
    char t[256];
    snprintf(t, sizeof t, "%c", 'A' + o);
    text(tx, VO_Y + 10, t, osc_col(o), 0);
    text(tx + 18, VO_Y + 10, muted ? "muted" : (int)p[P_A_FREEZE + b] ? "frozen" : en[(int)p[P_A_MODE + b]], muted ? C_RUST : C_DIM, 0);
    disc(x + VO_W - 16, VO_Y + 18, 5, state_col(o));
    two_lines(tx, VO_Y + 34, osc_station_name(o), 16, C_TEXT);
    osc_status_line(o, t, sizeof t);
    two_lines(tx, VO_Y + 76, t, 16, C_DIM);
    int lw = 150, ly = VO_Y + 130; /* the level, with its meter under it */
    text(tx, ly - 16, "level", C_DIM, 0);
    param_format_ctx(P_A_LEVEL + b, p, t, sizeof t);
    text_right(tx + lw, ly - 16, t, sel ? C_TEXT : C_DIM, 0);
    fill(tx, ly + 6, lw, 6, C_BG);
    fill(tx, ly + 6, (int)(fminf(p[P_A_LEVEL + b] / 2, 1) * lw), 6, muted ? C_PANEL2 : osc_col(o));
    fill(tx, ly + 14, (int)(fminf(synth_mix_meter(syn, o ? MIX_B : MIX_A), 1) * lw), 3, C_TEXT);
}

/* the four R2 plays, always up with what is heard now (the macros, the LFOs and the right stick in it): a name, a value
 * and a bar each. The morph's runs from A's colour to B's with a marker on it, the filter's either way from its middle (left darker, right thinner). */
static void draw_hand(void)
{
    static const struct { short id; const char *name; signed char more, less; } h[4] = {
        {P_MORPH, "morph", B_RIGHT, B_LEFT}, {P_TONE, "filter", B_UP, B_DOWN}, {P_FOLD, "fold", B_X, B_B}, {P_SPACE, "space", B_A, B_Y}};
    int r2 = ui.held[B_R2];
    for (int i = 0; i < 4; i++) {
        int x = 8 + i * 156, w = 140, y = HA_Y + 20;
        float v = synth_played_param(syn, h[i].id);
        int now = r2 && (ui.held[h[i].more] || ui.held[h[i].less]), on = fabsf(v) >= (i == 1 ? 0.02f : 0.01f);
        int muted = i == 0 && (int)synth_get_param(syn, P_CROSS_MUTE);
        char t[16];
        if (muted) snprintf(t, sizeof t, "muted");
        else if (!on) snprintf(t, sizeof t, i == 1 ? "open" : "off");
        else if (i == 1) snprintf(t, sizeof t, "%+.0f%%", v * 100);
        else snprintf(t, sizeof t, i == 0 ? "%.0f%% B" : "%.0f%%", v * 100);
        text(x, HA_Y, h[i].name, now ? C_TEXT : C_DIM, 0);
        text_right(x + w, HA_Y, t, muted ? C_RUST : now || on ? C_TEXT : C_OFF, 0);
        fill(x, y, w, 5, r2 ? C_PANEL2 : C_PANEL);
        if (i == 0) {
            if (on && !muted)
                for (int k = 0; k < w; k++) fill(x + k, y, 1, 5, mix_col(C_BG, mix_col(C_LEAF, C_AMBER, (float)k / w), 0.6f));
            fill(x + (int)(v * (w - 4)), y - 2, 4, 9, on && !muted ? C_TEXT : C_DIM);
        } else if (i == 1) {
            int d = (int)(v * (w / 2));
            fill(d < 0 ? x + w / 2 + d : x + w / 2, y, abs(d), 5, C_WATER);
            fill(x + w / 2 - 1, y - 2, 2, 9, C_DIM);
        } else fill(x, y, (int)(v * w), 5, C_AMBER);
    }
}

void draw_front(void)
{
    for (int o = 0; o < 2; o++) draw_card(o);
    if (SDL_GetTicks() < ui.grab_flash)
        for (int o = 0; o < 2; o++)
            if (ui.grab_osc < 0 || ui.grab_osc == o) text_center((o ? SCREEN_W - 8 - VO_W : 8) + 74, VO_Y + 140, "grabbed", C_TEXT, 0);
    draw_macros(72, MA_Y, 124);
    draw_hand();
    for (int k = 0; k < SCENES; k++)
        scene_box(k, 8 + (k % 4) * 156, SC_TOP + (k / 4) * (SC_BOX_H + 4), SC_BOX_H, ui.front_row == FR_SCENES && ui.front_scene == k);
    const char *hint = ui.held[B_R2] ? "dpad: filter / morph  X B: fold  Y A: space  L1 R1: energy" :
                       ui.held[B_L2] ? (ui.front_row == FR_SCENES ? "L2+A try a starting point   L2+L1/R1 freeze" :
                                        ui.front_row == FR_VOICES ? "L2+A mute   L2+X/B level, fine   L2+L1/R1 freeze" :
                                                                    "L2+X/B fine   L2+Y a nudge   L2+L1/R1 freeze") :
                       ui.front_row == FR_VOICES ? "A stations  X/B level  Y another  START+A its settings" :
                       ui.front_row == FR_MACROS ? "X/B more / less   A all / none   Y dice" :
                                                   "A recall  X save  Y clear  B name";
    text_center(320, 414, hint, C_DIM, 0);
    if (!ui.held[B_R2]) text(16, 434, "R2+: morph, filter, fold and space by hand, L1/R1 energy", C_DIM, 0);
    text(16, 455, "START+: R1 rings  L1 setup  ^ anchor, v back   MENU+Y help", C_DIM, 0);
}

/* ------------------------------------------------------------------ the station list for one voice */

enum { TL_FAV, TL_RECENT, TL_ALL, TL_N };
static const char *const list_names[TL_N] = {"FAVOURITES", "RECENT", "ALL"};
static int tl_voice, tl_list, tl_sel, tl_top;

/* the list's rows, as places in the stations; ids NULL: only how many */
static int rows_of(int list, short *ids)
{
    int n = 0;
    if (list == TL_RECENT)
        for (int k = 0; k < recent_count(); k++) {
            int i = stations_find_url(&stations, recent_url(k));
            if (i >= 0) { if (ids) ids[n] = (short)i; n++; }
        }
    else
        for (int i = 0; i < stations.count; i++)
            if (list == TL_ALL || stations.items[i].fav) { if (ids) ids[n] = (short)i; n++; }
    return n;
}

static void list_set(int list)
{
    static short ids[MAX_STATIONS];
    tl_list = list, tl_sel = tl_top = 0;
    int n = rows_of(list, ids);
    for (int k = 0; k < n; k++)
        if (ids[k] == station_param(tl_voice)) tl_sel = k; /* on the one it plays, if it's here */
}

void tune_open(int o)
{
    tl_voice = o;
    ui.overlay = OV_TUNE;
    list_set(rows_of(TL_FAV, NULL) ? TL_FAV : TL_ALL); /* no favourites yet: all of them */
    if (!stations.count) { ui.overlay = OV_NONE; toast("no stations: RADIO, R2 finds some"); }
}

int tune_station(void)
{
    static short ids[MAX_STATIONS];
    int n = rows_of(tl_list, ids);
    if (tl_sel >= n) tl_sel = n ? n - 1 : 0;
    return n ? ids[tl_sel] : -1;
}

void tune_button(int b)
{
    int n = rows_of(tl_list, NULL), i = tune_station();
    if (b == B_LEFT || b == B_RIGHT) { list_set((tl_list + (b == B_LEFT ? TL_N - 1 : 1)) % TL_N); return; }
    if (n && (b == B_UP || b == B_DOWN)) tl_sel = (tl_sel + (b == B_UP ? n - 1 : 1)) % n;
    if (n && (b == B_L1 || b == B_R1)) tl_sel += b == B_L1 ? -10 : 10, tl_sel = tl_sel < 0 ? 0 : tl_sel >= n ? n - 1 : tl_sel;
    if (b == B_B || b == B_MENU) { ui.overlay = OV_NONE; return; }
    if (i < 0) return;
    if (b == B_A || b == B_X) { /* A: play it and close; X: play it and stay, to try another */
        int later = hop_steps() && synth_running(syn) && station_param(tl_voice) >= 0;
        undo_push("the station");
        hop_request(tl_voice, i);
        if (later) toast("voice %c: %s on the %s", 'A' + tl_voice, stations.items[i].name, hop_steps() == 4 ? "next beat" : "next bar line");
        else toast("voice %c hears %s", 'A' + tl_voice, stations.items[i].name);
        if (b == B_A) ui.overlay = OV_NONE;
    }
    if (b == B_SELECT) { /* as on RADIO */
        Station *s = &stations.items[i];
        s->fav = !s->fav;
        save_stations_soon();
        toast(s->fav ? "%s is a favourite" : "%s is no longer a favourite", s->name);
    }
}

void draw_tune(void)
{
    enum { ROWS = 13 };
    static short ids[MAX_STATIONS];
    int n = rows_of(tl_list, ids), x = 60, y = 40, w = 520, h = 28 + 26 + ROWS * 22 + 34;
    tune_station(); /* keeps tl_sel in range */
    if (tl_sel < tl_top) tl_top = tl_sel;
    if (tl_sel >= tl_top + ROWS) tl_top = tl_sel - ROWS + 1;
    fill(x, y, w, h, C_BG);
    frame(x, y, w, h, osc_col(tl_voice));
    char t[64];
    snprintf(t, sizeof t, "voice %c's station", 'A' + tl_voice);
    text(x + 14, y + 8, t, C_TEXT, 0);
    int tx = x + 14;
    for (int l = 0; l < TL_N; l++) {
        text(tx, y + 32, list_names[l], l == tl_list ? osc_col(tl_voice) : C_DIM, 0);
        tx += (int)strlen(list_names[l]) * FONT_W + 24;
    }
    text_right(x + w - 14, y + 32, "</> list", C_DIM, 0);
    if (!n) text_center(x + w / 2, y + 150, tl_list == TL_FAV ? "no favourites yet: SELECT on a station makes one" : "nothing here yet", C_DIM, 0);
    for (int r = 0; r < ROWS && tl_top + r < n; r++) {
        int k = tl_top + r, yy = y + 58 + r * 22;
        const Station *s = &stations.items[ids[k]];
        if (k == tl_sel) fill(x + 6, yy - 2, w - 12, 22, C_SEL);
        disc(x + 20, yy + 8, 5, cat_col(s->cat));
        text(x + 34, yy, s->name, s->dead ? C_OFF : k == tl_sel ? C_TEXT : C_DIM, 46);
        if (s->fav) text(x + w - 36, yy, "*", C_AMBER, 0);
        for (int o = 0; o < 2; o++)
            if (station_param(o) == ids[k]) text(x + w - 64 + o * 12, yy, o ? "B" : "A", osc_col(o), 0);
    }
    if (n > ROWS) {
        int top = y + 58, sh = ROWS * 22 - 4;
        fill(x + w - 8, top, 1, sh, C_PANEL), fill(x + w - 9, top + tl_top * sh / n, 3, ROWS * sh / n, C_PANEL2);
    }
    text(x + 14, y + h - 26, "A play   X play and stay   SELECT favourite   B close", C_DIM, 0);
}
