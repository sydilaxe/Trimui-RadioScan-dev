/* ui.c: the state of the pages (ui), the on-screen keyboard, the directory scan's lists, the update prompt, and what
 * every button does (on_press, on_release, held_keys_update). */
#include "app.h"

/* ================================================================== state */

Synth *syn;
Stream *st[2];
/* Radio scan: the station a voice is crossfading into, on its own stream. xf_state: 0 idle, 1 connecting (main
 * thread), 2 fading (audio thread), 3 faded in (audio thread done; the main thread swaps the streams over). */
Stream *st_next[2];
volatile int xf_state[2];
volatile float xf_pos[2], xf_step[2];
volatile double xf_at[2]; /* xf_state 4: a hop in time waiting for this 16th (read_voice begins its fade there) */
int hop_to[2] = {-1, -1}; /* a hop asked for (hop_request), until its station comes in */
/* RAW: the two streams just as they arrive, through one crossfader, with nothing else in the way: no engine, no
 * effects, no leveller, limiter or dither. The engine keeps running underneath, unheard, so the clock, Wi-Fi sync and
 * everything as it was carry on for when RAW is left. raw_xf: 0 all A .. 1 all B, set by the main thread;
 * raw_peak: each stream's loudest sample since the screen last looked. */
volatile int raw_on;
Uint32 leds_pressed[2]; /* when F1 / F2 were last pressed (their lights flash white) */
volatile float raw_xf = 0.5f;
volatile float raw_hand; /* the Brick Pro's right stick across: -1..1 over the top of raw_xf, 0 lets go */

/* x pulled toward one end of lo..hi by h (-1..1, all the way at the ends), as the right stick plays things by hand */
volatile float raw_peak[2];
const float raw_fade_s[] = {0, 0.5f, 1, 2, 4, 8, 16}; /* how long L1 / R1 / A take to fade all the way across */
int audio_rate = 48000;
StationList stations;
char app_dir[PATH_MAX], stations_path[PATH_MAX + 16], settings_path[PATH_MAX + 16];

const char *const tab_names[TAB_COUNT] = {"RADIO", "VOICES", "RHYTHM", "ENGINE", "MOD", "MIX", "SCENES", "SETUP"};

int tab_next(int t, int dir) { return (t + dir + TAB_COUNT) % TAB_COUNT; }

UiState ui = {.stage = -1, .macro = -1};

/* MIDI LEARN and the MIDI map (the MIDI section, below): each CC's setting, or -1 */
short midi_map[128];
char midimap_path[PATH_MAX + 16];

/* ================================================================== on-screen keyboard */

static const char *const kb_rows[2][4] = {
    {"1234567890-=", "qwertyuiop/:", "asdfghjkl.?&", "zxcvbnm_~%#@"},
    {"!\"$'()*+,;[]", "QWERTYUIOP/:", "ASDFGHJKL.?&", "ZXCVBNM_~%#@"},
};
static const char *const kb_special[] = {"SHIFT", "SPACE", "DEL", "http://", "https://", ".com", "DONE"};
#define KB_SPECIAL_N 7

void open_keyboard(int purpose, const char *initial)
{
    ui.overlay = OV_KEYBOARD;
    ui.kb_purpose = purpose;
    ui.kb_row = ui.kb_col = ui.kb_shift = 0;
    snprintf(ui.kb_text, sizeof ui.kb_text, "%s", initial ? initial : "");
}

static void kb_append(const char *s)
{
    size_t n = strlen(ui.kb_text);
    snprintf(ui.kb_text + n, sizeof ui.kb_text - n, "%s", s);
    if (ui.kb_purpose == KB_FIND) radio_find_key();
}

static void kb_backspace(void)
{
    size_t n = strlen(ui.kb_text);
    if (n) ui.kb_text[n - 1] = 0;
    if (ui.kb_purpose == KB_FIND) radio_find_key();
}

static void kb_done(void)
{
    if (ui.kb_purpose == KB_ADD_URL) {
        if (strncasecmp(ui.kb_text, "http://", 7) && strncasecmp(ui.kb_text, "https://", 8) &&
            strncasecmp(ui.kb_text, "file://", 7)) {
            toast("the URL must start with http://, https:// or file://");
            return;
        }
        snprintf(ui.kb_url, sizeof ui.kb_url, "%s", ui.kb_text);
        char name[96];
        station_default_name(ui.kb_url, name, sizeof name);
        if (!stream_is_file(ui.kb_url)) name[strcspn(name, "/:")] = 0; /* just the host */
        open_keyboard(KB_ADD_NAME, name);
        return;
    }
    if (ui.kb_purpose == KB_ADD_NAME) {
        int idx = stations_add(&stations, ui.kb_text[0] ? ui.kb_text : "custom", ui.kb_url, CAT_ANY);
        ui.overlay = OV_NONE;
        if (idx < 0) { toast("station list is full"); return; }
        save_stations();
        ui.radio_sel = idx;
        toast("added %s  (L2 sets voice/music/sound)", stations.items[idx].name);
        return;
    }
    if (ui.kb_purpose == KB_SCENE_NAME) {
        ui.overlay = OV_NONE;
        scene_rename(ui.kb_text);
        return;
    }
    if (ui.kb_purpose == KB_FIND) {
        ui.overlay = OV_NONE;
        radio_find_key();
        if (ui.kb_text[0] && stations.count && !strcasestr(stations.items[ui.radio_sel].name, ui.kb_text))
            toast("no station has \"%s\" in its name", ui.kb_text);
        return;
    }
    ui.overlay = OV_SCANRESULTS;
    start_scan(1, ui.kb_text, CAT_ANY);
}

static void kb_press(void)
{
    if (ui.kb_row < 4) {
        char ch[2] = {kb_rows[ui.kb_shift][ui.kb_row][ui.kb_col], 0};
        kb_append(ch);
        return;
    }
    switch (ui.kb_col) {
    case 0: ui.kb_shift = !ui.kb_shift; break;
    case 1: kb_append(" "); break;
    case 2: kb_backspace(); break;
    case 3: kb_append("http://"); break;
    case 4: kb_append("https://"); break;
    case 5: kb_append(".com"); break;
    default: kb_done(); break;
    }
}

static void kb_input(int b)
{
    int cols = ui.kb_row < 4 ? 12 : KB_SPECIAL_N;
    switch (b) {
    case B_UP: ui.kb_row = (ui.kb_row + 4) % 5; break;
    case B_DOWN: ui.kb_row = (ui.kb_row + 1) % 5; break;
    case B_LEFT: ui.kb_col = (ui.kb_col + cols - 1) % cols; break;
    case B_RIGHT: ui.kb_col = (ui.kb_col + 1) % cols; break;
    case B_A: kb_press(); break;
    case B_B: kb_backspace(); break;
    case B_Y: kb_append(" "); break;
    case B_X: ui.kb_shift = !ui.kb_shift; break;
    case B_START: kb_done(); break;
    case B_MENU: case B_SELECT: ui.overlay = OV_NONE; break;
    }
    cols = ui.kb_row < 4 ? 12 : KB_SPECIAL_N;
    if (ui.kb_col >= cols) ui.kb_col = cols - 1;
}

void draw_keyboard(void)
{
    fill(20, 56, 600, 384, C_PANEL);
    const char *title = ui.kb_purpose == KB_ADD_URL ? "add station - stream URL" :
                        ui.kb_purpose == KB_ADD_NAME ? "add station - name" :
                        ui.kb_purpose == KB_FIND ? "find a station: the list follows as you type" :
                        ui.kb_purpose == KB_SCENE_NAME ? "the scene's name" : "search the directory by name";
    text(36, 66, title, C_LEAF, 0);
    fill(36, 94, 568, 30, C_BG);
    int len = (int)strlen(ui.kb_text);
    const char *shown = len > 54 ? ui.kb_text + len - 54 : ui.kb_text;
    int w = text(44, 100, shown, C_TEXT, 0);
    if ((SDL_GetTicks() / 400) & 1) fill(44 + w + 1, 100, 2, FONT_H, C_LEAF);
    for (int r = 0; r < 4; r++)
        for (int c = 0; c < 12; c++) {
            int cx = 61 + c * 47, cy = 162 + r * 48;
            int sel = ui.kb_row == r && ui.kb_col == c;
            disc(cx, cy, 20, sel ? C_LEAF : C_PANEL2);
            char ch[2] = {kb_rows[ui.kb_shift][r][c], 0};
            text(cx - 4, cy - 9, ch, sel ? C_BG : C_TEXT, 0);
        }
    int x = 40;
    for (int c = 0; c < KB_SPECIAL_N; c++) {
        int wbtn = (int)strlen(kb_special[c]) * FONT_W + 20;
        int sel = ui.kb_row == 4 && ui.kb_col == c;
        Uint32 bg = sel ? C_LEAF : (c == 0 && ui.kb_shift) ? C_SEL : C_PANEL2;
        disc(x + 14, 370, 14, bg);
        disc(x + wbtn - 14, 370, 14, bg);
        fill(x + 14, 356, wbtn - 28, 29, bg);
        text(x + 10, 361, kb_special[c], sel ? C_BG : C_TEXT, 0);
        x += wbtn + 6;
    }
    text(36, 404, "A type  B del  X shift  Y space  START done  MENU cancel", C_DIM, 0);
}

/* ================================================================== scan overlays */

static void scan_menu_input(int b)
{
    int n = scan_genre_count + 2;
    switch (b) {
    case B_UP: ui.scan_menu_sel = (ui.scan_menu_sel + n - 1) % n; break;
    case B_DOWN: ui.scan_menu_sel = (ui.scan_menu_sel + 1) % n; break;
    case B_LEFT: ui.scan_menu_sel = ui.scan_menu_sel >= 10 ? ui.scan_menu_sel - 10 : 0; break;
    case B_RIGHT: ui.scan_menu_sel = ui.scan_menu_sel + 10 < n ? ui.scan_menu_sel + 10 : n - 1; break;
    case B_A:
        if (ui.scan_menu_sel == 0) { open_keyboard(KB_SEARCH, ""); break; }
        ui.overlay = OV_SCANRESULTS;
        if (ui.scan_menu_sel == 1) start_scan(2, NULL, CAT_ANY);
        else start_scan(0, scan_genres[ui.scan_menu_sel - 2].tag, scan_genres[ui.scan_menu_sel - 2].cat);
        break;
    case B_B: case B_MENU: case B_R2: ui.overlay = OV_NONE; break;
    }
}

Uint32 cat_col(int cat)
{
    switch (cat) {
    case CAT_VOICE: return C_WATER;
    case CAT_MUSIC: return C_LEAF;
    case CAT_SOUND: return C_BARK;
    default: return C_PANEL2;
    }
}

static void draw_list_frame(const char *title, const char *hint)
{
    fill(20, 40, 600, 404, C_PANEL);
    text(36, 50, title, C_LEAF, 50);
    text(36, 418, hint, C_DIM, 58);
}

void draw_scan_menu(void)
{
    draw_list_frame("scan the airwaves  (radio-browser.info)", "A open  B back    river = voices  bark = sound  leaf = music");
    int n = scan_genre_count + 2, rows = 15;
    if (ui.scan_menu_sel < ui.scan_menu_scroll) ui.scan_menu_scroll = ui.scan_menu_sel;
    if (ui.scan_menu_sel >= ui.scan_menu_scroll + rows) ui.scan_menu_scroll = ui.scan_menu_sel - rows + 1;
    for (int r = 0; r < rows && ui.scan_menu_scroll + r < n; r++) {
        int i = ui.scan_menu_scroll + r;
        int y = 76 + r * 22;
        if (i == ui.scan_menu_sel) fill(28, y - 2, 584, 22, C_SEL);
        if (i == 0) text(52, y, "search by name...", C_TEXT, 0);
        else if (i == 1) text(52, y, "random stations", C_TEXT, 0);
        else {
            disc(40, y + 8, 5, cat_col(scan_genres[i - 2].cat));
            text(52, y, scan_genres[i - 2].tag, i == ui.scan_menu_sel ? C_LEAF : C_TEXT, 0);
        }
    }
}

static void scan_results_input(int b)
{
    int n = ui.scan_results.count;
    Station *s = n ? &ui.scan_results.items[ui.scan_sel] : NULL;
    switch (b) {
    case B_UP: if (n) ui.scan_sel = (ui.scan_sel + n - 1) % n; break;
    case B_DOWN: if (n) ui.scan_sel = (ui.scan_sel + 1) % n; break;
    case B_LEFT: ui.scan_sel = ui.scan_sel >= 10 ? ui.scan_sel - 10 : 0; break;
    case B_RIGHT: if (n) ui.scan_sel = ui.scan_sel + 10 < n ? ui.scan_sel + 10 : n - 1; break;
    case B_A: if (s) { stream_play(st[0], s->url); ui.tuned[0] = -1; toast("OSC A hears %s", s->name); } break;
    case B_Y: if (s) { stream_play(st[1], s->url); ui.tuned[1] = -1; toast("OSC B hears %s", s->name); } break;
    case B_X:
        if (s) {
            int cat = ui.scan_cat != CAT_ANY ? ui.scan_cat : s->cat;
            int idx = stations_add(&stations, s->name, s->url, cat);
            if (idx >= 0 && !stations.items[idx].fmt) stations.items[idx].fmt = s->fmt; /* the directory's codec */
            if (idx >= 0) { save_stations(); toast("saved %s", s->name); }
            else toast("station list is full");
        }
        break;
    case B_B: case B_MENU: ui.overlay = OV_SCANMENU; break;
    }
}

void draw_scan_results(void)
{
    draw_list_frame(ui.scan_title, "A try on OSC A   Y try on OSC B   X save   B back");
    if (ui.scan_busy) {
        /* five orbiting dots while the directory answers */
        float t = SDL_GetTicks() / 1000.0f;
        for (int i = 0; i < 5; i++) {
            int x, y;
            polar(320, 220, 30, t * 0.4f + i / 5.0f, &x, &y);
            disc(x, y, 4, ring_cols[i]);
        }
        text_center(320, 270, "listening to the directory...", C_DIM, 0);
        return;
    }
    int n = ui.scan_results.count, rows = 15;
    if (n == 0) { text_center(320, 220, scan_rc < 0 ? scan_err : "no stations found", C_DIM, 56); return; }
    if (ui.scan_sel < ui.scan_scroll) ui.scan_scroll = ui.scan_sel;
    if (ui.scan_sel >= ui.scan_scroll + rows) ui.scan_scroll = ui.scan_sel - rows + 1;
    for (int r = 0; r < rows && ui.scan_scroll + r < n; r++) {
        int i = ui.scan_scroll + r;
        int y = 76 + r * 22;
        Station *s = &ui.scan_results.items[i];
        if (i == ui.scan_sel) fill(28, y - 2, 584, 22, C_SEL);
        disc(40, y + 8, 5, cat_col(ui.scan_cat != CAT_ANY ? ui.scan_cat : s->cat));
        if (stations_find_url(&stations, s->url) >= 0) circle(40, y + 8, 8, C_TEXT);
        text(54, y, s->name, i == ui.scan_sel ? C_LEAF : C_TEXT, 33);
        text_right(604, y, s->info, C_DIM, 21);
    }
    char c[32];
    snprintf(c, sizeof c, "%d/%d", ui.scan_sel + 1, n);
    text_right(604, 50, c, C_DIM, 0);
}

/* ================================================================== self-update */

int update_auto; /* check GitHub for a newer release: on the TrimUI, or with RS_UPDATE=1 */

/* a few seconds after starting (so Wi-Fi is up), then every minute until GitHub has answered, five tries */
void update_watch(Uint32 now)
{
    const UpdateStatus *u = update_status();
    if (update_auto && (u->state == UP_IDLE || u->state == UP_CHECK_FAILED) && ui.update_tries < 5 &&
        now >= ui.update_next_check) {
        if (u->state == UP_CHECK_FAILED) ev("  %s", u->err);
        ui.update_tries++;
        ui.update_next_check = now + 60000;
        update_check_start();
    }
    if (u->state == UP_AVAILABLE && !ui.update_asked && ui.overlay == OV_NONE) {
        ui.update_asked = 1;
        ui.overlay = OV_UPDATE;
        ev("  update: v%s is out (this is v" RS_VERSION ")", u->latest);
    }
    if (u->state == UP_INSTALLED && !ui.relaunch_at) {
        ev("  update: v%s installed, relaunching", u->latest);
        ui.relaunch_at = now + 1200; /* long enough to read "restarting" */
    }
    if (ui.relaunch_at && now >= ui.relaunch_at) ui.running = 0;
}

static void update_input(int b)
{
    const UpdateStatus *u = update_status();
    if (u->state == UP_INSTALLING || u->state == UP_INSTALLED) return;
    if (b == B_A && (u->state == UP_AVAILABLE || u->state == UP_FAILED)) { update_install_start(app_dir); return; }
    if (b == B_B || b == B_MENU) {
        ui.overlay = OV_NONE;
        if (u->state == UP_AVAILABLE) toast("v%s will be offered again next time", u->latest);
    }
}

void draw_update(void)
{
    const UpdateStatus *u = update_status();
    char b[200];
    fill(60, 130, 520, 220, C_PANEL);
    snprintf(b, sizeof b, "RadioScan v%s is out", u->latest);
    text_center(320, 150, b, C_LEAF, 0);
    text_center(320, 176, "you have v" RS_VERSION, C_DIM, 0);
    if (u->state == UP_INSTALLING || u->state == UP_INSTALLED) {
        float t = SDL_GetTicks() / 1000.0f;
        for (int i = 0; i < 5; i++) {
            int x, y;
            polar(320, 250, 26, t * 0.4f + i / 5.0f, &x, &y);
            disc(x, y, 4, ring_cols[i]);
        }
        if (u->state == UP_INSTALLED) snprintf(b, sizeof b, "updated - restarting...");
        else snprintf(b, sizeof b, "downloading... %d%%", u->progress);
        text_center(320, 300, b, C_TEXT, 0);
        return;
    }
    if (u->state == UP_FAILED) {
        text_center(320, 220, u->err, C_RUST, 50);
        text_center(320, 244, "nothing was changed", C_DIM, 0);
        text_center(320, 310, "A try again    B close", C_TEXT, 0);
        return;
    }
    text_center(320, 220, "download it now and restart?", C_TEXT, 0);
    text_center(320, 244, "your stations and settings stay as they are", C_DIM, 0);
    text_center(320, 310, "A update and restart    B not now", C_TEXT, 0);
}

/* ================================================================== input */

void set_pitch(void)
{
    int note = 60 + 12 * ui.octave + (int)synth_get_param(syn, P_ROOT);
    synth_note_on(syn, note);
    synth_note_off(syn, note); /* the pitch stays on the last note */
}

/* a fresh slice from the stream for one voice (0, 1) or both (-1); LIVE voices have nothing to grab */
static void do_grab(int osc)
{
    synth_grab(syn, osc);
    for (int o = 0; o < 2; o++) /* a voice on PADS: new pads (from voice A when both are) */
        if ((osc < 0 || osc == o) && (int)synth_get_param(syn, P_A_MODE + o * OSC_STRIDE) == OSC_PADS) {
            int made = pads_cut_from(o);
            if (osc >= 0) { if (made) ui.grab_osc = osc, ui.grab_flash = SDL_GetTicks() + 600; return; }
            break;
        }
    ui.grab_osc = osc;
    ui.grab_flash = SDL_GetTicks() + 600;
    for (int o = 0; o < 2; o++)
        if ((osc < 0 || osc == o) && (int)synth_get_param(syn, P_A_MODE + o * OSC_STRIDE) == OSC_LIVE)
            toast(osc < 0 ? "grabbed (voice %c is LIVE: nothing to grab)" : "voice %c is LIVE: nothing to grab", 'A' + o);
}

/* PLAY: the selected rhythm's voice, or both when the cross rhythm is selected */
static int play_voice(void) { if (on_front() && ui.front_row != FR_VOICES) return -1; return SEQ_VOICE(ui.cell) == SEQ_X ? -1 : SEQ_VOICE(ui.cell); }

static void hop(int o)
{
    int next = pool_next(o, 1);
    if (next >= 0) hop_request(o, next);
}

/* freeze a voice or let it go (L2 + L1 / R1 on PLAY): it holds the radio it has */
static void toggle_freeze(int o)
{
    int id = P_A_FREEZE + o * OSC_STRIDE, on = !(int)synth_get_param(syn, id);
    synth_set_param(syn, id, (float)on);
    int moment = (int)synth_get_param(syn, P_A_FREEZE_AS + o * OSC_STRIDE) == FREEZE_MOMENT;
    toast(!on ? "voice %c back to the radio" : moment ? "voice %c holds this moment" : "voice %c frozen: it loops the last bar", 'A' + o);
    ui.dirty_settings = 1;
}

/* PLAY's stage row: the main setting of each of the five stages, for X / B */
static const int stage_main[5] = {P_CROSS_LEVEL, P_TONE, P_FOLD, P_ECHO, P_SPACE};

static void cell_say(int q);
/* a stage's settings (0 cross .. 4 space): the ones Y's dice and L2 + Y's mutation move */
static const char *const stage_say[5] = {"the cross stage", "the filter", "the shape", "the echo", "the space"};

/* L2 + Y: a nudge to every setting of what's selected, an eighth of their range at most (held: again and again,
 * so the sound wanders off by itself), one undo for the whole hold */
static void mutate(const int *ids, int n, const char *what)
{
    if (!ui.repeating) undo_push("the mutation");
    synth_randomize(syn, ids, n, 0.12f);
    if (!ui.repeating) toast("mutating %s (hold L2 + Y to keep going)", what);
    ui.dirty_settings = 1;
}

const char *const macro_names[MACROS] = {"chop", "drift", "dirt", "air", "blend"};
static const char *const macro_what[MACROS] = {"shorter gates, then stutters", "tape wobble: pitch, filter, pan",
                                               "drive, fold, then crush", "echo, space and width",
                                               "morph, converse, ring and FM"};

/* the front page's macro row: X / B more / less, A all or nothing, Y the dice (front_button moves along it) */
void macro_button(int b)
{
    int m = ui.macro, id = P_M_CHOP + m;
    switch (b) {
    case B_X: case B_B: adjust_param(id, b == B_X ? 1 : -1); break;
    case B_A:
        if (ui.repeating) return;
        if (ui.held[B_L2] && m == MACROS - 1) { pn_use(&ui.nav, PN_L2); toggle_cross(); return; } /* BLEND: the cross itself */
        undo_push("a macro");
        synth_set_param(syn, id, synth_get_param(syn, id) > 0 ? 0 : 1);
        ui.dirty_settings = 1;
        break;
    case B_Y: { /* the dice (L2 + Y: a nudge; held, it wanders; one undo for the hold) */
        int nudge = ui.held[B_L2];
        if (nudge) pn_use(&ui.nav, PN_L2);
        if (ui.repeating && !nudge) return;
        if (!ui.repeating) undo_push(nudge ? "the mutation" : "the dice");
        float r = (float)rand() / (float)RAND_MAX, x = synth_get_param(syn, id);
        synth_set_param(syn, id, nudge ? x + (r - 0.5f) * 0.24f : r);
        ui.dirty_settings = 1;
        break;
    }
    default: return;
    }
    char v[32];
    param_format_ctx(P_M_CHOP + ui.macro, synth_params(syn), v, sizeof v);
    toast("%s %s: %s", macro_names[ui.macro], v, macro_what[ui.macro]);
}

static void stage_button(int b)
{
    int s = ui.stage;
    switch (b) {
    case B_LEFT: ui.stage = (s + 4) % 5; break;
    case B_RIGHT: ui.stage = (s + 1) % 5; break;
    case B_UP: { /* back to the stutter ring above */
        static const int ring[5] = {SEQ_SA, SEQ_SA, SEQ_SX, SEQ_SB, SEQ_SB};
        ui.cell = ring[s], ui.stage = -1;
        cell_say(ui.cell);
        return;
    }
    case B_X: case B_B: adjust_param(stage_main[s], b == B_X ? 1 : -1); break;
    case B_A: toast("START + A: this stage's settings"); return;
    case B_Y: { int ids[10], n = stage_ids(s, ids); dice_ids(ids, n, stage_say[s], 1.0f); return; }
    default: return;
    }
    char v[32];
    param_format_ctx(stage_main[ui.stage], synth_params(syn), v, sizeof v);
    toast("%s %s", param_label(stage_main[ui.stage], synth_params(syn)), v);
}

void set_engine(int o, int mode)
{
    static const float size_for[OSC_MODES] = {250, 300, 5, 120, 2700};
    synth_set_param(syn, P_A_MODE + o * OSC_STRIDE, (float)mode);
    synth_set_param(syn, P_A_SIZE + o * OSC_STRIDE, size_for[mode]);
    if (mode == OSC_PADS) {
        synth_set_param(syn, P_A_TEXTURE + o * OSC_STRIDE, 0); /* in turn, until Wander says otherwise */
        if (!pads_filled()) pads_cut_from(o); /* something to play from the start */
    }
    ui.dirty_settings = 1;
}

void adjust_param(int id, int dir)
{
    int fine = ui.screen == SCR_EDIT && ui.tab == TAB_MIX ? ui.held[B_B] : ui.held[B_L2]; /* MIX: hold B; else hold L2 */
    if (ui.held[B_L2]) pn_use(&ui.nav, PN_L2);
    const ParamInfo *pi = &param_info[id];
    if (!strcmp(pi->unit, "station")) {
        int o = id == P_A_STATION ? 0 : 1;
        int idx = (int)synth_get_param(syn, id) + dir;
        if (idx < -1) idx = stations.count - 1;
        if (idx >= stations.count) idx = -1;
        tune_later(o, idx);
        return;
    }
    float before = synth_get_param(syn, id);
    float v = param_adjust(id, before, dir, fine);
    if ((id == P_A_MODE || id == P_B_MODE) && v != before) set_engine(id == P_B_MODE, (int)v);
    else synth_set_param(syn, id, v);
    if (id == P_ROOT) set_pitch();
    ui.dirty_settings = 1;
}

/* ---- rhythm cells on the PLAY page, played like hi5's pattern grid ---- */

/* START (a tap), from any screen: start / stop. Stopping fades the whole sound out over the Start/Stop Fade time (the rhythms run on until it is
 * silent, then the clock stops); starting begins again from the downbeat and fades back in */
static void transport_toggle(void)
{
    if (sync_status()->following) { toast("the lead unit starts and stops the rhythms"); return; }
    audio_lock();
    int run = !synth_running(syn);
    if (run) synth_tap_reset(syn);
    synth_set_running(syn, run);
    audio_unlock();
    static const char *const secs[] = {"", "0.5 s", "1 s", "2 s", "4 s", "8 s", "16 s"};
    int f = (int)synth_get_param(syn, P_FADE);
    if (f <= 0 || f > 6) toast(run ? "playing" : "stopped");
    else toast(run ? "playing - fading in over %s" : "stopping - fading out over %s", secs[f]);
}

/* mute or unmute a voice (it fades over a few ms) */
void toggle_mute(int o)
{
    synth_set_param(syn, P_A_MUTE + o * OSC_STRIDE, !voice_muted(o));
    toast(voice_muted(o) ? "voice %c muted" : "voice %c back", 'A' + o);
    ui.dirty_settings = 1;
}

void toggle_cross(void)
{
    int off = !(int)synth_get_param(syn, P_CROSS_MUTE);
    synth_set_param(syn, P_CROSS_MUTE, off);
    toast(off ? "the cross muted" : "the cross back");
    ui.dirty_settings = 1;
}

/* ------------------------------------------------------------------ RAW */

/* in or out of RAW (MENU + SELECT, from anywhere); radio scan waits while it's on */
static void raw_toggle(void)
{
    raw_on = !raw_on;
    ui.raw_to = -1;
    ui.menu_armed = 0;
    ui.screen = raw_on ? SCR_RAW : SCR_PLAY;
    if (raw_on) { scan_cancel(0); scan_cancel(1); }
    ui.dirty_settings = 1;
    toast(raw_on ? "RAW: the two streams as they are" : "RAW off: back to the engine");
}

static void raw_fade_to(float to)
{
    if (raw_fade_s[ui.raw_fade] <= 0) { raw_xf = to; ui.raw_to = -1; ui.dirty_settings = 1; }
    else ui.raw_to = to;
}

static void raw_station(int o, int dir)
{
    int n = stations.count, cur = station_param(o);
    if (n < 1) return;
    int next = cur < 0 ? 0 : ((cur + dir) % n + n) % n;
    tune_later(o, next);
    toast("voice %c: %s", 'A' + o, stations.items[next].name);
}

static void raw_button(int b)
{
    float dest = ui.raw_to >= 0 ? ui.raw_to : raw_xf;
    if (b == B_L1) raw_fade_to(0);
    if (b == B_R1) raw_fade_to(1);
    if (b == B_A) raw_fade_to(dest < 0.5f ? 1 : 0);
    if (b == B_Y) raw_fade_to(0.5f);
    if ((b == B_UP || b == B_DOWN) && (ui.held[B_L2] || ui.held[B_R2])) { /* L2 / R2 + up / down: a station */
        if (ui.held[B_L2]) raw_station(0, b == B_UP ? -1 : 1);
        if (ui.held[B_R2]) raw_station(1, b == B_UP ? -1 : 1);
    } else if (b == B_UP || b == B_DOWN) { /* the fade time */
        int f = ui.raw_fade + (b == B_UP ? 1 : -1);
        ui.raw_fade = f < 0 ? 0 : f >= RAW_FADES ? RAW_FADES - 1 : f;
        ui.dirty_settings = 1;
    }
}

/* the fader follows a held left / right (hold B to go slowly), or glides to where L1 / R1 / A / Y sent it */
void raw_update(Uint32 now)
{
    static Uint32 last;
    float dt = last ? (now - last) / 1000.0f : 0, x = raw_xf;
    last = now;
    if (dt > 0.1f) dt = 0.1f;
    int dir = ui.screen == SCR_RAW && ui.overlay == OV_NONE ? ui.held[B_RIGHT] - ui.held[B_LEFT] : 0;
    if (dir) {
        ui.raw_to = -1;
        x += dir * dt / (ui.held[B_B] ? 8.0f : 1.5f);
    } else if (ui.raw_to >= 0) {
        float fade = raw_fade_s[ui.raw_fade], d = fade > 0 ? dt / fade : 1;
        x = x < ui.raw_to ? fminf(x + d, ui.raw_to) : fmaxf(x - d, ui.raw_to);
        if (x == ui.raw_to) ui.raw_to = -1;
    }
    x = x < 0 ? 0 : x > 1 ? 1 : x;
    if (x != raw_xf) { raw_xf = x; ui.dirty_settings = 1; }
}

static void cell_say(int q)
{
    const float *p = synth_params(syn);
    if (synth_steps(syn, q)->own && (int)p[SEQ_PARAM(q, 0)]) {
        toast("%s  steps, %d of %d  (START+Y edits them)", seq_name(q), synth_hits(syn, q), (int)p[SEQ_PARAM(q, 1)]);
        return;
    }
    char rate[24];
    param_format_ctx(SEQ_SHAPE(q, RATE), p, rate, sizeof rate);
    if (q >= SEQ_SA) {
        int o = SEQ_VOICE(q);
        char mode[16];
        param_format_ctx(RHYTHM_P(o, STUT_MODE), p, mode, sizeof mode);
        if (!(int)p[SEQ_PARAM(q, 0)]) toast("%s off", seq_name(q));
        else toast("%s  E(%d,%d) >%d  x%d %s", seq_name(q), (int)p[SEQ_PARAM(q, 2)], (int)p[SEQ_PARAM(q, 1)],
                   (int)p[SEQ_PARAM(q, 3)], (int)p[RHYTHM_P(o, STUT_RATCHET)], mode);
        return;
    }
    if (!(int)p[SEQ_PARAM(q, 0)]) toast(q == SEQ_X ? "cross rhythm off (cross always on)" : "%s rhythm off (always open)", seq_name(q));
    else toast("%s  E(%d,%d) >%d  %s", seq_name(q), (int)p[SEQ_PARAM(q, 2)], (int)p[SEQ_PARAM(q, 1)],
               (int)p[SEQ_PARAM(q, 3)], rate);
}

/* keep pulses and rotation inside the pattern */
void cell_fix(int q)
{
    int st = (int)synth_get_param(syn, SEQ_PARAM(q, 1));
    if (synth_get_param(syn, SEQ_PARAM(q, 2)) > st) synth_set_param(syn, SEQ_PARAM(q, 2), (float)st);
    if (synth_get_param(syn, SEQ_PARAM(q, 3)) >= st) synth_set_param(syn, SEQ_PARAM(q, 3), (float)(st - 1));
}

static float rand01(void *ud) { (void)ud; return (float)rand() / ((float)RAND_MAX + 1.0f); }

/* a new random Euclidean pattern (steps, pulses, rotation) for one rhythm, or new steps for one on steps of its own;
 * whether it's on stays as it is */
static void seq_shuffle(int q)
{
    if (synth_steps(syn, q)->own) {
        SqLane l = *synth_steps(syn, q);
        l.len = (uint8_t)synth_get_param(syn, SEQ_PARAM(q, 1));
        sq_dice(&l, rand01, NULL);
        audio_lock();
        synth_set_steps(syn, q, &l);
        audio_unlock();
        return;
    }
    static const int lens[] = {5, 6, 7, 8, 9, 10, 11, 12, 13, 16, 16, 16};
    int n = lens[rand() % 12], kmax = q >= SEQ_SA ? (n / 3 > 1 ? n / 3 : 1) : (n * 2 / 3 > 1 ? n * 2 / 3 : 1);
    synth_set_param(syn, SEQ_PARAM(q, 1), (float)n);
    synth_set_param(syn, SEQ_PARAM(q, 2), (float)(1 + rand() % kmax));
    synth_set_param(syn, SEQ_PARAM(q, 3), (float)(rand() % n));
}

void cell_button(int b)
{
    /* the six rings as they sit on screen: voice A, cross, voice B along the top, each one's stutter under it */
    static const int grid[2][3] = {{SEQ_A, SEQ_X, SEQ_B}, {SEQ_SA, SEQ_SX, SEQ_SB}};
    int q = ui.cell;
    int on = SEQ_PARAM(q, 0), steps = SEQ_PARAM(q, 1), pulses = SEQ_PARAM(q, 2), rot = SEQ_PARAM(q, 3);
    int st = (int)synth_get_param(syn, steps);
    if ((b == B_X || b == B_B) && !ui.held[B_L2] && synth_steps(syn, q)->own) { /* pulses mean nothing to steps set by hand */
        toast("%s is on steps: START+Y edits them, L2+A there makes it even", seq_name(q));
        return;
    }
    if (ui.held[B_L2]) { /* steps, rate and gate length */
        pn_use(&ui.nav, PN_L2);
        if (b == B_UP || b == B_DOWN) { synth_set_param(syn, steps, st + (b == B_UP ? 1 : -1)); cell_fix(q); }
        if (b == B_LEFT || b == B_RIGHT) { /* jump between 1/4, 1/8, 1/16 and 1/32; right = faster */
            static const int quick[] = {0, 1, 3, 7}; /* indices of 1/32, 1/16, 1/8, 1/4 in the rate list */
            int r = SEQ_SHAPE(q, RATE), cur = (int)synth_get_param(syn, r), next = cur;
            if (b == B_RIGHT) { for (int i = 3; i >= 0; i--) if (quick[i] < cur) { next = quick[i]; break; } }
            else { for (int i = 0; i < 4; i++) if (quick[i] > cur) { next = quick[i]; break; } }
            synth_set_param(syn, r, (float)next);
        }
        if (b == B_Y) { /* turn the pattern a step (as plain Y did before 1.2) */
            if (synth_steps(syn, q)->own) {
                SqLane l = *synth_steps(syn, q);
                l.len = (uint8_t)st;
                sq_turn(&l, 1);
                audio_lock();
                synth_set_steps(syn, q, &l);
                audio_unlock();
            }
            else
            synth_set_param(syn, rot, (float)(((int)synth_get_param(syn, rot) + 1) % st));
            cell_say(q);
            ui.dirty_settings = 1;
            return;
        }
        if (b == B_A) { /* a switch: a voice's mute, a stutter's mode */
            if (q >= SEQ_SA) {
                int id = RHYTHM_P(SEQ_VOICE(q), STUT_MODE);
                synth_set_param(syn, id, param_adjust(id, synth_get_param(syn, id), 1, 0));
                synth_set_param(syn, on, 1);
                cell_say(q);
                ui.dirty_settings = 1;
            } else if (q == SEQ_X) toggle_cross();
            else toggle_mute(q);
            return;
        }
        if (q >= SEQ_SA && (b == B_X || b == B_B)) { /* a stutter: more / fewer ratchets */
            int id = RHYTHM_P(SEQ_VOICE(q), STUT_RATCHET);
            synth_set_param(syn, id, synth_get_param(syn, id) + (b == B_X ? 1 : -1));
            synth_set_param(syn, on, 1);
            cell_say(q);
            ui.dirty_settings = 1;
            return;
        }
        if (b == B_X || b == B_B) { /* gate length longer / shorter */
            int l = SEQ_SHAPE(q, LENGTH);
            synth_set_param(syn, l, synth_get_param(syn, l) + (b == B_X ? 0.05f : -0.05f));
            char v[16];
            param_format_ctx(l, synth_params(syn), v, sizeof v);
            toast("%s gate length %s", seq_name(q), v);
            ui.dirty_settings = 1;
            return;
        }
    } else {
        int gr = 0, gc = 0;
        for (int r = 0; r < 2; r++)
            for (int c = 0; c < 3; c++)
                if (grid[r][c] == q) gr = r, gc = c;
        switch (b) {
        case B_LEFT: ui.cell = grid[gr][(gc + 2) % 3]; break;
        case B_RIGHT: ui.cell = grid[gr][(gc + 1) % 3]; break;
        case B_UP: ui.cell = grid[0][gc]; break;
        case B_DOWN: /* the stutter ring below, then the stage circles along the bottom */
            if (gr == 1) { static const int st[3] = {0, 2, 4}; ui.stage = st[gc]; stage_button(B_NONE); return; }
            ui.cell = grid[1][gc];
            break;
        case B_X: synth_set_param(syn, pulses, synth_get_param(syn, pulses) + 1); synth_set_param(syn, on, 1); break;
        case B_A: synth_set_param(syn, on, !(int)synth_get_param(syn, on)); break;
        case B_B: { /* fewer pulses, wrapping back to all of them (as on hi5) */
            int k = (int)synth_get_param(syn, pulses);
            synth_set_param(syn, pulses, (float)(k > 1 ? k - 1 : st));
            synth_set_param(syn, on, 1);
            break;
        }
        case B_Y: /* the dice: a new random Euclidean pattern, on */
            if (ui.repeating) return;
            undo_push("a new pattern");
            seq_shuffle(q);
            synth_set_param(syn, on, 1);
            break;
        default: return;
        }
    }
    cell_say(ui.cell);
    ui.dirty_settings = 1;
}

void dice_ids(const int *ids, int n, const char *name, float amount)
{
    if (n <= 0) return;
    if (amount < 1.0f) { mutate(ids, n, name); return; }
    undo_push("the dice");
    synth_randomize(syn, ids, n, 1.0f);
    toast("rolled the dice on %s", name);
    ui.dirty_settings = 1;
}

void edit_follow(int id)
{
    Grid g;
    build_grid(ui.tab, &g);
    grid_seek(&g, id, &ui.sel[ui.tab], &ui.col[ui.tab]);
}

void dice_section(float amount)
{
    int cell = page_param(), id = more_first(cell), ids[64]; /* on MORE: its section */
    if (id < 0) return;
    const char *name;
    Grid g;
    int all = grid_all;
    grid_all = 1; /* the whole section, hidden rows too */
    build_grid(ui.tab, &g);
    grid_all = all;
    int n = grid_section_of(&g, id, ids, 64, &name); /* (sets name first) */
        dice_ids(ids, n, name, amount);
    edit_follow(cell);
}

/* EDIT: the voice the selected setting belongs to, or -1 (both) */
static int edit_voice(void)
{
    if (ui.tab == TAB_MIX) { int g = mix_strips[ui.sel[TAB_MIX]].group; return g == MG_A ? 0 : g == MG_B ? 1 : -1; }
    int id = more_first(page_param());
    if (id < P_A_STATION || id > P_B_STUT_CHANCE) return -1;
    return id >= P_B_STATION;
}

void edit_nav(int b)
{
    if (ui.tab == TAB_AUDIO) {
        int *sel = &ui.sel[TAB_AUDIO];
        if (b == B_UP || b == B_DOWN) {
            int d = b == B_UP ? -1 : 1;
            do { *sel = (*sel + d + AR_COUNT) % AR_COUNT; } while (ar_hidden(*sel));
        } else
            audio_adjust(*sel, b == B_LEFT ? -1 : 1);
        learn_id = -1;
        return;
    }
    if (learn_id >= 0 && ui.tab == TAB_MIX && (b == B_LEFT || b == B_RIGHT))
        learn_id = -1; /* moved off the setting: MIDI LEARN lets it be */
    if (ui.tab == TAB_MIX) {
        if (b == B_LEFT) ui.sel[TAB_MIX] = (ui.sel[TAB_MIX] + MIX_N - 1) % MIX_N;
        if (b == B_RIGHT) ui.sel[TAB_MIX] = (ui.sel[TAB_MIX] + 1) % MIX_N;
        if (b == B_UP || b == B_DOWN) adjust_param(mix_strips[ui.sel[TAB_MIX]].id, b == B_UP ? 1 : -1);
        return;
    }
    if (ui.tab == TAB_RADIO) { radio_nav(b); return; } /* page_radio.c: stations, groups, the view */
    /* the settings pages: the d-pad moves around the two columns (X / B change the setting, in on_press) */
    Grid g;
    build_grid(ui.tab, &g);
    int *sel = &ui.sel[ui.tab], *col = &ui.col[ui.tab];
    if (!g.n) return;
    grid_fix_sel(&g, sel, col);
    if (b == B_UP || b == B_DOWN) { /* the next setting in this column, round to the other end */
        int d = b == B_UP ? -1 : 1, r = *sel;
        for (int k = 0; k < g.n; k++) {
            r = (r + d + g.n) % g.n;
            if (g.id[r][*col] >= 0) { *sel = r; break; }
        }
    } else { /* the other column: the same row (on mirrored pages, the other voice's same setting), or the nearest */
        int c = b == B_LEFT ? 0 : 1;
        if (c == *col) return;
        int r = *sel;
        *col = c;
        grid_fix_sel(&g, &r, col);
        *sel = r;
    }
    learn_id = -1; /* moved off the setting: MIDI LEARN lets it be */
}

const char *const button_names[B_COUNT] = {"UP", "DOWN", "LEFT", "RIGHT", "A", "B", "X", "Y", "L1", "R1",
                                                   "L2", "R2", "SELECT", "START", "MENU", "F1", "F2"};

/* where a press lands, for the event log: the screen, page and selection */
static void log_press(int b)
{
    char where[96], mods[32] = "";
    if (ui.overlay == OV_KEYBOARD) snprintf(where, sizeof where, "keyboard");
    else if (ui.overlay == OV_SCANMENU || ui.overlay == OV_SCANRESULTS) snprintf(where, sizeof where, "scan");
    else if (ui.overlay == OV_HELP) snprintf(where, sizeof where, "controls");
    else if (ui.overlay == OV_PADS) snprintf(where, sizeof where, "pads");
    else if (ui.overlay == OV_STEPS) snprintf(where, sizeof where, "steps");
    else if (ui.overlay == OV_QUIT) snprintf(where, sizeof where, "leave?");
    else if (ui.overlay == OV_TUNE) snprintf(where, sizeof where, "a voice's stations");
    else if (ui.screen == SCR_PLAY && play_popup_open()) snprintf(where, sizeof where, "PLAY pop-up, %s", ui.stage >= 0 ? "a stage" : seq_name(ui.cell));
    else if (on_front()) snprintf(where, sizeof where, "PLAY, %s", ui.front_row == FR_VOICES ? (front_voice() ? "voice B" : "voice A") :
                                  ui.front_row == FR_MACROS ? macro_names[ui.macro] : "the scenes");
    else if (ui.screen == SCR_PLAY && ui.stage >= 0) snprintf(where, sizeof where, "RINGS, stage %d", ui.stage + 1);
    else if (ui.screen == SCR_PLAY) snprintf(where, sizeof where, "RINGS, %s", seq_name(ui.cell));
    else if (ui.screen == SCR_RAW) snprintf(where, sizeof where, "RAW, fader %.2f", raw_xf);
    else if (ui.tab == TAB_MIX) snprintf(where, sizeof where, "MIX, %s", param_info[mix_strips[ui.sel[TAB_MIX]].id].key);
    else if (ui.tab == TAB_RADIO) snprintf(where, sizeof where, "RADIO, station %d", ui.radio_sel + 1);
    else if (ui.tab == TAB_AUDIO) snprintf(where, sizeof where, "SETUP, %s", ar_name(ui.sel[TAB_AUDIO]));
    else if (ui.tab == TAB_SCENES) snprintf(where, sizeof where, "SCENES");
    else {
        int id = page_param();
        snprintf(where, sizeof where, "%s, %s", tab_names[ui.tab], is_more(id) ? "MORE" : id >= 0 ? param_info[id].key : "-");
    }
    if (ui.held[B_L2] && b != B_L2) strcat(mods, " +L2");
    if (ui.held[B_R2] && b != B_R2) strcat(mods, " +R2");
    ev("press %s%s  (%s)", button_names[b], mods, where);
}

/* the pages in a ring: PLAY, its RINGS (RAW in their place when it is on), then EDIT's RADIO .. SETUP */
static void page_step(int dir)
{
    play_popup_close();
    enum { FRONT = -2, RINGS = -1 }; /* then the tabs, 0 .. TAB_COUNT - 1; RAW stands for both of PLAY's */
    int at = ui.screen == SCR_EDIT ? ui.tab : ui.screen == SCR_RAW ? (dir > 0 ? RINGS : FRONT) : ui.rings ? RINGS : FRONT;
    at += dir;
    if (at < FRONT) at = TAB_COUNT - 1;
    if (at >= TAB_COUNT) at = FRONT;
    if (at < 0) {
        ui.screen = raw_on ? SCR_RAW : SCR_PLAY;
        if (!raw_on) play_view(at == RINGS);
    } else ui.screen = SCR_EDIT, ui.tab = at;
    ui.confirm_delete = 0;
    ui.dirty_settings = 1; /* the page is kept for the next start */
}

/* START + A. From PLAY: the selected ring's section on RHYTHM,
 * on its first setting. From EDIT: back to PLAY (RAW when it is on), on the ring of a rhythm setting that was selected */
void play_edit_jump(void)
{
    if (ui.screen == SCR_EDIT) {
        int id = selected_param();
        for (int q = 0; q < SEQ_COUNT && id >= 0; q++) {
            int first = SEQ_PARAM(q, 0), last = q >= SEQ_SA ? SEQ_PARAM(q, P_A_STUT_CHANCE - P_A_STUT_ON)
                                                              : SEQ_PARAM(q, P_A_STUT_ON - P_A_GATE_ON - 1);
            if (id >= first && id <= last) ui.cell = q, play_view(1);
        }
        ui.screen = raw_on ? SCR_RAW : SCR_PLAY;
        learn_id = -1, ui.dirty_settings = 1;
        return;
    }
    if (ui.screen != SCR_PLAY) return;
    play_popup_toggle(); /* the selected ring's or stage's settings, in a pop-up over PLAY */
}

/* the selected ring's section on EDIT: RHYTHM (the cross rhythm and its stutter at the bottom) */
void play_edit_page(void)
{
    int q = ui.cell, tab = TAB_RHYTHM, want = SEQ_PARAM(q, 0);
    Grid g;
    build_grid(tab, &g);
    for (int r = 0; r < g.n; r++)
        for (int c = 0; c < 2; c++)
            if (g.id[r][c] == want) ui.sel[tab] = r, ui.col[tab] = c;
    ui.screen = SCR_EDIT, ui.tab = tab;
    ui.scroll[tab] = ui.sel[tab] - 1; /* the section's heading at the top */
    ui.confirm_delete = 0, ui.dirty_settings = 1;
}

/* R2 + L1 / R1 on PLAY: ENERGY down / up, stopping at 0 on the way through */
static void energy_step(int dir)
{
    float v = synth_get_param(syn, P_ENERGY);
    synth_set_param(syn, P_ENERGY, param_adjust(P_ENERGY, v, dir, 0));
    char t[24];
    param_format_ctx(P_ENERGY, synth_params(syn), t, sizeof t);
    toast("energy: %s%s", fabsf(synth_get_param(syn, P_ENERGY)) < 0.005f ? "the rhythms " : "", t);
    ui.dirty_settings = 1;
}

void on_press(int b)
{
    if (!ui.repeating) log_press(b);
    if (b == B_MENU) { if (!ui.repeating) uap_menu_press(SDL_GetTicks()); return; } /* a tap quits on release */
    if (ui.held[B_MENU] && b != B_MENU) uap_menu_combo(); /* MENU + START / SELECT: not a tap, not a hold */
    if (b == B_START && (ui.held[B_MENU] || (ui.overlay != OV_NONE && ui.overlay != OV_STEPS && ui.overlay != OV_TUNE))) pn_use(&ui.nav, PN_START); /* a lone tap starts / stops */
    else if (ui.held[B_START] && b >= PN_COUNT) pn_use(&ui.nav, PN_START); /* MENU, F1, F2: not padnav's buttons */
    if (b == B_START && ui.held[B_MENU]) { /* MENU + START, from anywhere: a clean slate */
        undo_push("the clean slate");
        synth_clean(syn);
        ui.menu_armed = 0;
        ui.dirty_settings = 1;
        toast("clean slate: both voices live, no effects");
        return;
    }
    if (b == B_SELECT && ui.held[B_MENU]) { raw_toggle(); return; } /* MENU + SELECT, from anywhere: RAW in / out */
    if (ui.held[B_MENU] && !uap_is_open()) { /* MENU + L1 / R1 undo / redo, + A record, + Y the controls */
        if (b == B_L1) { undo_do(); return; }
        if (b == B_R1) { redo_do(); return; }
        if (b == B_A) { rec_toggle(); return; }
        if (b == B_Y) { if (ui.overlay == OV_NONE || ui.overlay == OV_PADS || ui.overlay == OV_STEPS || ui.overlay == OV_TUNE) help_open(); return; }
    }
    if (pop_button(b)) return;
    if (rpage_button(b)) return;
    if (ui.overlay == OV_KEYBOARD) { kb_input(b); return; }
    if (ui.overlay == OV_SCANMENU) { scan_menu_input(b); return; }
    if (ui.overlay == OV_SCANRESULTS) { scan_results_input(b); return; }
    if (ui.overlay == OV_UPDATE) { update_input(b); return; }
    if (ui.overlay == OV_HELP) { help_input(b); return; }
    if (ui.overlay == OV_QUIT) { quit_input(b); return; }
    if (ui.overlay == OV_PADS) { pads_button(b); return; }
    if (ui.overlay == OV_STEPS) { steps_button(b); return; }
    if (ui.overlay == OV_TUNE) { tune_button(b); return; }

    /* F1 and F2, from any screen: new Euclidean patterns for every rhythm (each stays on or off as it was), and the
     * dice on every voice and engine setting */
    if (b == B_F1 || b == B_F2) leds_pressed[b == B_F2] = SDL_GetTicks();
    if ((b == B_F1 || b == B_F2) && ui.held[B_L2]) { /* L2 + a stick's click: not a tap of L2 */
        pn_use(&ui.nav, PN_L2);
        stick_reset(b == B_F2);
        return;
    }
    if (b == B_F2 && ui.held[B_R2] && !raw_on && ui.screen == SCR_PLAY) { /* R2 + the right stick's click: the cross in or out */
        if (!ui.repeating) toggle_cross();
        return;
    }
    if (b == B_F1) {
        undo_push("new patterns");
        for (int q = 0; q < SEQ_COUNT; q++) seq_shuffle(q);
        toast("new patterns");
        ui.dirty_settings = 1;
        return;
    }
    if (b == B_F2) { undo_push("new sound"); synth_dice(syn, DICE_SOUND); toast("new sound"); ui.dirty_settings = 1; return; }

    if (ui.screen == SCR_PLAY && ui.held[B_R2] && b != B_R2 && !play_popup_open()) { /* sound gestures and dice */
        if (b == B_L1 || b == B_R1) energy_step(b == B_R1 ? 1 : -1); /* (held: held_keys_update) */
        if (b == B_SELECT) {
            undo_push("the stations");
            hop(0), hop(1);
            toast(hop_steps() && synth_running(syn) ? "hopping stations on the %s" : "hopping stations",
                  hop_steps() == 4 ? "next beat" : "next bar line");
        }
        return; /* d-pad and face buttons act continuously while held */
    }
    if (b == B_SELECT && ui.screen == SCR_EDIT && ui.tab == TAB_RADIO && stations.count) { /* a favourite, or not */
        Station *s = &stations.items[ui.radio_sel < stations.count ? ui.radio_sel : 0];
        s->fav = !s->fav;
        save_stations();
        toast(s->fav ? "%s is a favourite" : "%s is no longer a favourite", s->name);
        return;
    }
    if (b == B_SELECT) { tap_tempo(); return; }
    if (b == B_START) return; /* start / stop on release, if START was only tapped */
    if (ui.held[B_START]) { /* START + L1 / R1, from anywhere: previous / next page, PLAY (or RAW) first */
        if (b == B_L1 || b == B_R1) page_step(b == B_R1 ? 1 : -1);
        if (b == B_UP && !ui.repeating) anchor_drop(); /* START + up / down, from anywhere: the anchor, and back to it */
        if (b == B_DOWN && !ui.repeating) anchor_back();
        if (b == B_A) play_edit_jump(); /* START + A: PLAY's pop-up of the selected ring's settings; EDIT back to PLAY */
        if (b == B_X && !ui.repeating) pads_open(); /* START + X, from anywhere: the pads */
        if (b == B_Y && !ui.repeating) steps_open(); /* START + Y, from anywhere: the step editor */
        if (b == B_B && on_front()) { play_popup_close(); play_view(1); } /* START + B: the voice's ring, then its EDIT page */
        else if (b == B_B && ui.screen == SCR_PLAY && ui.stage < 0) { play_popup_close(); play_edit_page(); }
        return;
    }
    if (ui.screen == SCR_RAW) { raw_button(b); return; }

    if (ui.screen == SCR_PLAY) {
        if (b == B_L2 || b == B_R2) return;
        if ((b == B_L1 || b == B_R1) && ui.held[B_L2]) { pn_use(&ui.nav, PN_L2); toggle_freeze(b == B_R1); return; }
        if (b == B_L1 && ui.octave > -3) { ui.octave--; set_pitch(); ui.dirty_settings = 1; return; }
        if (b == B_R1 && ui.octave < 3) { ui.octave++; set_pitch(); ui.dirty_settings = 1; return; }
        if (play_popup_open()) { play_popup_button(b); return; }
        if (!ui.rings) { front_button(b); return; }
        if (ui.stage >= 0 && !ui.held[B_L2]) { stage_button(b); return; }
        if (ui.stage >= 0) { /* L2 + Y: mutate the stage; nothing else with L2 there */
            if (b == B_Y) { int ids[10], n = stage_ids(ui.stage, ids); pn_use(&ui.nav, PN_L2); dice_ids(ids, n, stage_say[ui.stage], 0.12f); }
            return;
        }
        cell_button(b);
        return;
    }

    /* EDIT */
    if (b == B_L1 || b == B_R1) {
        ui.tab = tab_next(ui.tab, b == B_R1 ? 1 : -1);
        ui.confirm_delete = 0, learn_id = -1, ui.dirty_settings = 1;
        return;
    }
    if (ui.tab == TAB_SCENES) { scenes_button(b); return; }
    if (b == B_UP || b == B_DOWN || b == B_LEFT || b == B_RIGHT) { edit_nav(b); return; }
    if (ui.tab == TAB_AUDIO) {
        if (b == B_R2) { if (learn_target() >= 0) learn_toggle(learn_target()); return; }
        if (b == B_X && learn_id >= 0) { learn_forget(); return; }
        if (b == B_A) audio_press_a(ui.sel[TAB_AUDIO]);
        if (b == B_X || b == B_B) audio_adjust(ui.sel[TAB_AUDIO], b == B_X ? 1 : -1); /* as Right / Left */
        return;
    }
    if (ui.tab != TAB_RADIO && ui.tab != TAB_SCENES) { /* MIDI LEARN: R2 on a setting, X while learning gives it no CC */
        if (b == B_R2) { learn_toggle(learn_target()); return; }
        if (b == B_X && learn_id >= 0) { learn_forget(); return; }
    }

    if (ui.tab == TAB_RADIO) {
        int n = stations.count;
        Station *s = n ? &stations.items[ui.radio_sel] : NULL;
        if (ui.held[B_L2] && (b == B_Y || b == B_X)) { /* L2 + Y: find a station; L2 + X: check them all (again: stop) */
            pn_use(&ui.nav, PN_L2);
            if (b == B_Y) radio_find_open();
            else check_toggle();
            return;
        }
        if ((b == B_A || b == B_B) && s) {
            int o = b == B_B, later = hop_steps() && synth_running(syn) && station_param(o) >= 0;
            hop_request(o, ui.radio_sel);
            if (later) toast("voice %c: %s on the %s", 'A' + o, s->name, hop_steps() == 4 ? "next beat" : "next bar line");
            else toast("voice %c hears %s", 'A' + o, s->name);
        }
        if (b == B_Y) open_keyboard(KB_ADD_URL, "http://");
        if (b == B_R2) ui.overlay = OV_SCANMENU;
        if (b == B_X && s) {
            if (ui.confirm_delete) {
                char name[96];
                snprintf(name, sizeof name, "%s", s->name);
                delete_station(ui.radio_sel);
                toast("let go of %s", name);
                ui.confirm_delete = 0;
            } else {
                ui.confirm_delete = 1;
            }
        }
        return;
    }
    if (b == B_L2) return; /* a tap grabs (on release); held, X / B take fine steps */
    if (b == B_A && ui.tab != TAB_MIX) { /* the settings pages: the section's MORE; on a station, the list for it */
        if (ui.repeating) return;
        Grid g;
        build_grid(ui.tab, &g);
        int id = page_param();
        if (id == P_A_STATION || id == P_B_STATION) { tune_open(id == P_B_STATION); return; }
        int m = is_more(id) ? id : more_of(&g, ui.sel[ui.tab], ui.col[ui.tab]);
        if (m < 0) return;
        more_toggle(m);
        build_grid(ui.tab, &g);
        int r = -1, c = 0;
        grid_seek(&g, id, &r, &c);
        edit_follow(r >= 0 ? id : m); /* the cursor stays on its setting, or on the MORE it folded under */
        return;
    }
    if (b == B_Y && ui.held[B_L2] && ui.tab != TAB_MIX) { pn_use(&ui.nav, PN_L2); dice_section(0.12f); return; }
    if (b == B_Y && ui.repeating) return;
    if ((b == B_X || b == B_B) && ui.tab != TAB_MIX) { /* the settings pages: X up, B down */
        int id = page_param();
        if (is_more(id)) { if (!ui.repeating) more_toggle(id); }
        else if (id >= 0) adjust_param(id, b == B_X ? 1 : -1);
        edit_follow(id); /* rows may have come or gone */
        return;
    }
    if (b == B_A && ui.tab == TAB_MIX) { /* mute the voice of the selected control */
        int g = mix_strips[ui.sel[TAB_MIX]].group;
        if (g == MG_A || g == MG_B) toggle_mute(g == MG_B);
    }
    if (b == B_Y && ui.tab == TAB_MIX) { /* back to unity / the default */
        const MixStrip *m = &mix_strips[ui.sel[TAB_MIX]];
        synth_set_param(syn, m->id, param_info[m->id].def);
        toast("%s %s reset", mix_group_names[m->group], m->name);
        ui.dirty_settings = 1;
    } else if (b == B_Y) dice_section(1.0f);
}

/* tap: padnav says L2 or START was let go with nothing pressed while it was held */
void on_release(int b, int tap)
{
    if (b == B_MENU && uap_menu_release(SDL_GetTicks()) == UAP_MENU_QUIT) { /* a tap of MENU: twice leaves */
        Uint32 now = SDL_GetTicks();
        (void)now;
        if (ui.overlay != OV_NONE) { /* an overlay's own MENU (cancel, back) */
            if (ui.overlay == OV_KEYBOARD) kb_input(b);
            else if (ui.overlay == OV_SCANMENU) scan_menu_input(b);
            else if (ui.overlay == OV_SCANRESULTS) scan_results_input(b);
            else if (ui.overlay == OV_UPDATE) update_input(b);
            else if (ui.overlay == OV_HELP) help_input(b);
            else if (ui.overlay == OV_QUIT) quit_input(b);
            else if (ui.overlay == OV_PADS) pads_button(b);
            else if (ui.overlay == OV_STEPS) steps_button(b);
            else if (ui.overlay == OV_TUNE) tune_button(b);
            return;
        }
        if (play_popup_open()) { play_popup_close(); return; } /* MENU closes PLAY's pop-up first */
        quit_ask(); /* a tap of MENU: leave? A leaves, B stays */
        return;
    }
    if (b == B_START && tap && (ui.overlay == OV_NONE || ui.overlay == OV_STEPS || ui.overlay == OV_TUNE)) transport_toggle(); /* a tap of START */
    if (ui.screen == SCR_PLAY && ui.overlay == OV_NONE && b == B_L2 && tap) do_grab(play_voice()); /* a tap of L2 */
    if (ui.screen == SCR_EDIT && ui.overlay == OV_NONE && b == B_L2 && tap && ui.tab != TAB_RADIO && ui.tab != TAB_AUDIO)
        do_grab(edit_voice()); /* a tap of L2 on EDIT: a fresh slice */
    if (ui.screen == SCR_EDIT && ui.overlay == OV_NONE && b == B_L2 && tap && ui.tab == TAB_RADIO)
        radio_kind_cycle(); /* a tap of L2 on RADIO: the station's kind (held, L2 + left / right: the view) */
}

_Static_assert((int)B_UP == (int)PN_UP && (int)B_A == (int)PN_A && (int)B_L2 == (int)PN_L2 && (int)B_START == (int)PN_START &&
                   (int)B_MENU == (int)PN_COUNT,
               "RadioScan's buttons are padnav's, in its order");

static int is_face(int b) { return b == B_A || b == B_B || b == B_X || b == B_Y; }

void held_keys_update(Uint32 now)
{
    steps_tick();
    int gesture = ui.screen == SCR_PLAY && ui.overlay == OV_NONE && ui.held[B_R2] && !uap_is_open() && !ui.held[B_START] &&
                  !play_popup_open();
    if (gesture) {
        static Uint32 last; /* L1 / R1 held: ENERGY goes on */
        for (int b = B_L1; b <= B_R1; b++)
            if (ui.held[b] && now - ui.held_since[b] > 400 && now - last > 130) last = now, energy_step(b == B_R1 ? 1 : -1);
        static const int keys[8] = {B_UP, B_DOWN, B_LEFT, B_RIGHT, B_X, B_B, B_Y, B_A};
        for (int i = 0; i < 8; i++) {
            int b = keys[i];
            if (!ui.held[b]) continue;
            /* real-time sound: d-pad = filter (up brighter) / morph (right toward B), X/B = fold, Y/A = space */
            float step = ui.held[B_L2] ? 0.004f : 0.015f;
            int id = -1, dir = 0;
            switch (b) {
            case B_UP: id = P_TONE; dir = 1; break;
            case B_DOWN: id = P_TONE; dir = -1; break;
            case B_LEFT: id = P_MORPH; dir = -1; break;
            case B_RIGHT: id = P_MORPH; dir = 1; break;
            case B_X: id = P_FOLD; dir = 1; break;
            case B_B: id = P_FOLD; dir = -1; break;
            case B_Y: id = P_SPACE; dir = -1; break;
            case B_A: id = P_SPACE; dir = 1; break;
            }
            synth_set_param(syn, id, synth_get_param(syn, id) + dir * step);
            ui.dirty_settings = 1;
        }
    }
    /* the repeats, paced by brickio's padnav: the D-pad steady, X / B faster the longer they're held (on EDIT);
     * on PLAY every face button repeats, all at one steady pace */
    PadNav *p = &ui.nav;
    int popup = ui.screen == SCR_PLAY && ui.overlay == OV_NONE && play_popup_open();
    int play = ui.screen == SCR_PLAY && ui.overlay == OV_NONE && !popup;
    p->repeats = PN_BIT(PN_UP) | PN_BIT(PN_DOWN) | PN_BIT(PN_LEFT) | PN_BIT(PN_RIGHT) | PN_BIT(PN_X) | PN_BIT(PN_B) |
                 PN_BIT(PN_Y) | (play ? PN_BIT(PN_A) : 0);
    p->move_every = play ? 140 : 110;
    p->change_every = play ? 140 : 70;
    p->fast_after = play ? 0xffffffffu : 1500;
    PnAction r[8];
    int n = pn_tick(p, now, r, 8);
    for (int i = 0; i < n; i++) {
        int b = r[i].button;
        if (gesture || ui.held[B_START]) continue; /* R2 acts continuously, above; START + a button does nothing more */
        if (uap_is_open()) { /* the pop-up: the d-pad repeats, the face buttons don't */
            if (is_face(b)) continue;
        } else if (play) { /* face buttons repeat on PLAY */
        } else if ((popup || ui.overlay == OV_STEPS) && (b == B_X || b == B_B)) { /* and X / B in its pop-up, and the steps' */
        } else if (ui.screen == SCR_EDIT && ui.overlay == OV_NONE && b == B_Y && ui.held[B_L2] && ui.tab != TAB_RADIO &&
                   ui.tab != TAB_MIX && ui.tab != TAB_SCENES && ui.tab != TAB_AUDIO) { /* and L2 + Y, the mutation */
        } else if (ui.screen == SCR_EDIT && ui.overlay == OV_NONE && (b == B_X || b == B_B) && ui.tab != TAB_RADIO &&
                   ui.tab != TAB_MIX && ui.tab != TAB_SCENES && learn_id < 0) { /* and X / B where they change a setting */
        } else if (is_face(b)) {
            continue;
        }
        ui.last_repeat[b] = now;
        ui.repeating = 1; /* a held key repeating: not logged as a new press */
        on_press(b);
        ui.repeating = 0;
    }
}

