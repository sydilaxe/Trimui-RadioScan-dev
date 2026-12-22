/* help.c: the controls for the screen you're on (MENU + Y, from anywhere), and the question before quitting (a tap
 * of MENU). Both are overlays: the music plays on underneath. */
#include "app.h"

static const char *const help_any[] = {
    "# EVERYWHERE",
    "START          start / stop (a tap)",
    "START + L1/R1  previous / next page",
    "SELECT         tap tempo",
    "F1             new patterns on all six rings",
    "F2             dice on the sound",
    "MENU + L1/R1   undo / redo (dice, clean slate, scenes)",
    "MENU + A       record the output to rec/ (again: stop)",
    "MENU + START   clean slate",
    "MENU + SELECT  RAW in / out",
    "MENU + Y       these controls",
    "hold MENU      the audio pop-up",
    "MENU           quit (it asks first)",
    NULL};

static const char *const help_play[] = {
    "# PLAY: the rings and the five stages",
    "d-pad          the ring or stage beside, above, below",
    "X / B          more / fewer pulses (a stage: more / less)",
    "A              rhythm on / off",
    "Y              rotate",
    "START + A      the selected one's settings, in a pop-up",
    "tap L2         grab a fresh slice",
    "L2 + A         a new random pattern",
    "L2 + up/down   steps",
    "L2 + left/rt   rate: 1/4, 1/8, 1/16, 1/32",
    "L2 + Y / X     gate length (stutter: ratchets)",
    "L2 + B         mute (stutter: its mode)",
    "L2 + L1 / R1   freeze voice A / B",
    "L1 / R1        pitch down / up an octave",
    "R2 + d-pad     filter (up/down), morph (left/right)",
    "R2 + X / B     fold more / less",
    "R2 + Y / A     space less / more",
    "R2 + L1 / R1   dice: new rhythms / new sound",
    "R2 + SELECT    hop both stations",
    NULL};

static const char *const help_popup[] = {
    "# THE POP-UP (START + A on PLAY)",
    "d-pad          move round the settings",
    "X / B          change the selected one (L2: fine)",
    "Y              dice on its section",
    "A              close it (or START + A again)",
    "START + B      its full EDIT page instead",
    NULL};

static const char *const help_edit[] = {
    "# EDIT: the settings pages",
    "L1 / R1        previous / next page",
    "d-pad          move round the page (two columns)",
    "X / B          change the setting (L2: fine steps)",
    "Y              dice on the section",
    "tap L2         grab a fresh slice for its voice",
    "R2             MIDI learn on the setting",
    "START + A      back to PLAY",
    NULL};

static const char *const help_radio[] = {
    "# RADIO",
    "up / down      the stations",
    "left / right   the next group (as listed: a page)",
    "L2 + left/rt   the view: as listed, by kind, by format",
    "A / B          the station to voice A / B",
    "               (on the next beat or bar: RHYTHM's Station Hop)",
    "SELECT         favourite or not (radio scan can keep to them)",
    "Y              add a URL",
    "X twice        let the station go",
    "tap L2         its kind: voice / music / sound",
    "R2             scan the directory",
    NULL};

static const char *const help_mix[] = {
    "# MIX",
    "left / right   the controls",
    "up / down      set it (hold B: fine)",
    "A              mute the voice",
    "Y              back to the default",
    NULL};

static const char *const help_scenes[] = {
    "# SCENES",
    "A              recall the scene (on CHANGE's line)",
    "X              save the sound into it (twice over one)",
    "Y twice        clear it",
    "B              name it",
    "on a step:",
    "X / B          its scene  (L2 + X / B: how many bars)",
    "A              play the sequence from it (again: stop)",
    "Y              take the step out",
    NULL};

static const char *const help_audio[] = {
    "# AUDIO",
    "up / down      the rows",
    "left / right   change it (X / B too)",
    "A              latency test, MIDI map back to RadioScan's",
    NULL};

static const char *const help_raw[] = {
    "# RAW",
    "left / right   the fader (hold B: slowly)",
    "L1 / R1        fade to A / B",
    "A              fade across",
    "Y              to the centre",
    "up / down      the fade time",
    "L2 + up/down   station A",
    "R2 + up/down   station B",
    NULL};

#define HELP_MAX 80
static const char *help_lines[HELP_MAX];
static int help_n, help_top;

static void help_add(const char *const *l)
{
    if (help_n && help_n < HELP_MAX) help_lines[help_n++] = "";
    for (; *l && help_n < HELP_MAX; l++) help_lines[help_n++] = *l;
}

void help_open(void)
{
    help_n = help_top = 0;
    if (play_popup_open()) help_add(help_popup), help_add(help_play);
    else if (ui.screen == SCR_PLAY) help_add(help_play);
    else if (ui.screen == SCR_RAW) help_add(help_raw);
    else {
        if (ui.tab == TAB_RADIO) help_add(help_radio);
        else if (ui.tab == TAB_MIX) help_add(help_mix);
        else if (ui.tab == TAB_SCENES) help_add(help_scenes);
        else if (ui.tab == TAB_AUDIO) help_add(help_audio);
        else help_add(help_edit);
    }
    help_add(help_any);
    ui.overlay = OV_HELP;
}

#define HELP_ROWS 20
void help_input(int b)
{
    if (b == B_UP) { if (help_top > 0) help_top--; return; }
    if (b == B_DOWN) { if (help_top + HELP_ROWS < help_n) help_top++; return; }
    if (b == B_LEFT || b == B_L1) { help_top = help_top > HELP_ROWS ? help_top - HELP_ROWS : 0; return; }
    if (b == B_RIGHT || b == B_R1) {
        help_top += HELP_ROWS;
        if (help_top > help_n - HELP_ROWS) help_top = help_n > HELP_ROWS ? help_n - HELP_ROWS : 0;
        return;
    }
    ui.overlay = OV_NONE; /* anything else closes it */
}

void draw_help(void)
{
    fill(16, 16, SCREEN_W - 32, SCREEN_H - 32, C_BG);
    fill(16, 16, SCREEN_W - 32, 1, C_PANEL2), fill(16, SCREEN_H - 17, SCREEN_W - 32, 1, C_PANEL2);
    text(32, 24, "CONTROLS", C_LEAF, 0);
    text_right(SCREEN_W - 32, 24, help_n > HELP_ROWS ? "up/down scroll   any other key closes" : "any key closes", C_PANEL2, 0);
    for (int r = 0; r < HELP_ROWS && help_top + r < help_n; r++) {
        const char *l = help_lines[help_top + r];
        int y = 52 + r * 19;
        if (l[0] == '#') text(32, y, l + 2, C_AMBER, 0);
        else text(32, y, l, C_TEXT, 58);
    }
    if (help_n > HELP_ROWS) { /* where in the list */
        int h = HELP_ROWS * 19;
        fill(SCREEN_W - 26, 52, 1, h, C_PANEL);
        fill(SCREEN_W - 27, 52 + help_top * h / help_n, 3, HELP_ROWS * h / help_n, C_PANEL2);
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
