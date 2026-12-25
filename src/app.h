/* app.h: what RadioScan's source files share: the types, the state and the functions that cross files, grouped by
 * the file that has them. */
#ifndef RS_APP_H
#define RS_APP_H

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <SDL2/SDL.h>

#include <limits.h>
#include <math.h>
#include <pthread.h>
#include <sched.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <time.h>
#include <unistd.h>

#include "aclock.h"
#include "blinkauto.h"
#include "dsp.h"
#include "route.h"
#include "font.h"
#include "https.h"
#include "perflog.h"
#include "ringleds.h"
#include "stations.h"
#include "stream.h"
#include "dial.h"
#include "decode.h"
#include "sync.h"
#include "midi.h"
#include "link.h"
#include "update.h"
#include "usbaudio.h"
#include "kdrv.h"
#include "uapanel.h"
#include "padnav.h"

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define SCREEN_W 640
#define SCREEN_H 480


/* ------------------------------------------------------------------ shared types */

/* The TrimUI's buttons come in as a joystick (see the input section near main); a keyboard works too, for trying it
 * on a computer, with the Miyoo's key layout. */
enum { B_UP, B_DOWN, B_LEFT, B_RIGHT, B_A, B_B, B_X, B_Y, B_L1, B_R1, B_L2, B_R2, B_SELECT, B_START, B_MENU, B_F1, B_F2, B_COUNT,
       B_NONE = -1 };

#define RAW_FADES ((int)(sizeof raw_fade_s / sizeof raw_fade_s[0]))

enum { SCR_PLAY, SCR_EDIT, SCR_RAW };

enum { OV_NONE, OV_KEYBOARD, OV_SCANMENU, OV_SCANRESULTS, OV_UPDATE, OV_HELP, OV_QUIT, OV_PADS, OV_STEPS, OV_TUNE };

enum { KB_ADD_URL, KB_ADD_NAME, KB_SEARCH, KB_SCENE_NAME, KB_FIND };

enum { TAB_RADIO, TAB_VOICES, TAB_RHYTHM, TAB_ENGINE, TAB_MOD, TAB_MIX, TAB_SCENES, TAB_AUDIO, TAB_COUNT };

#define ROW_HEADER (-3)

#define CELL_EMPTY (-4) /* a gap in one column of a settings page */

/* the settings pages' sections: each shows its few main settings, then a MORE row that opens the finer ones (ui.more,
 * a bit each, kept in settings.cfg) */
enum { MS_VOICE, MS_RHYTHM, MS_STUT, MS_XRHYTHM, MS_XSTUT, MS_CROSS, MS_SHAPE, MS_SPACE, MS_STRINGS, MS_MACROS, MS_LFO1, MS_LFO2,
       MS_FOLLOW, MS_SCAN, MS_POPUP, MS_COUNT };
#define CELL_MORE 1000                    /* + MS_*, + MORE_B in the right column: that section's MORE row */
#define MORE_B 32
static inline int is_more(int id) { return id >= CELL_MORE; }

typedef struct {
    int screen, overlay;
    int tab;
    int sel[TAB_COUNT], scroll[TAB_COUNT], col[TAB_COUNT]; /* col: the settings pages' column (0 left, 1 right) */
    int radio_sel, radio_scroll;
    int radio_view;      /* RV_*: the RADIO page AS LISTED, BY KIND, BY FORMAT or RECENT */
    int lost_hop;        /* a station that drops and doesn't come back: wait for it (0) or hop on to the next (1) */
    int confirm_delete;
    int octave;
    unsigned more;       /* the sections showing their finer settings too (MORE): a bit each, MS_* */
    int rings;           /* PLAY: its front page (0) or the RINGS (1) */
    int front_row, front_scene; /* the front page's row (FR_*) and the scene selected on it */
    int macro;           /* the front page: the macro selected (0 .. MACROS - 1), or -1: on another row */
    int held[B_COUNT];
    Uint32 held_since[B_COUNT], last_repeat[B_COUNT];
    PadNav nav;               /* brickio's shared controls: the repeats, L2 fine, and the lone taps of L2 (grab) and START
                               * (start / stop): a button pressed while either is held makes it a modifier, not a tap */
    int cell;                 /* PLAY: selected rhythm, SEQ_A, SEQ_B or SEQ_X (the cross rhythm in the middle) */
    char toast[128];
    Uint32 toast_until;
    Uint32 grab_flash, menu_armed;
    int grab_osc;             /* voice of the last grab: 0, 1 or -1 for both */
    Uint32 taps[8];
    int ntaps;
    int pending_station[2];
    Uint32 pending_at[2];
    int tuned[2];
    int kb_purpose, kb_row, kb_col, kb_shift;
    char kb_text[512], kb_url[512];
    int kb_cat;
    int scan_sel, scan_scroll, scan_menu_sel, scan_menu_scroll, scan_cat;
    StationList scan_results;
    volatile int scan_busy;
    char scan_title[96];
    int dirty_settings;
    int repeating;
    int running;
    int raw_fade;             /* RAW: index into raw_fade_s, how long L1 / R1 / A take to fade across */
    float raw_to;             /* RAW: where a fade is heading (0 A .. 1 B), or -1 when the fader is still */
    int stage;                /* PLAY: the selected stage circle (0-4: cross .. space), or -1: a ring (cell) */
    int update_asked, update_tries; /* the update prompt has been shown this session; checks made */
    Uint32 update_next_check, relaunch_at;
} UiState;

/* ------------------------------------------------------------------ the live input
 * What comes in on the USB interface's input, made ready for the voices that tune to INPUT (input://, a station
 * like any other): its channels (both, the left or the right one to both sides, or the two summed), its gain, and
 * three things against what a Brick's charge port can bring with it: the ground loop's mains hum (notches at 50 or
 * 60 Hz and its next three harmonics), rumble and DC (a low cut) and what hum is left between phrases (a gate). Set
 * on the AUDIO page, kept in settings.cfg; the main thread changes the filters under audio_lock. */
enum { IN_STEREO, IN_LEFT, IN_RIGHT, IN_MONO, IN_MODES };

#define IN_LOWCUTS ((int)(sizeof in_lowcut_hz / sizeof in_lowcut_hz[0]))

#define IN_GATES ((int)(sizeof in_gate_db / sizeof in_gate_db[0]))

typedef struct {
    int gain_db, mode, hum, lowcut, gate; /* the settings (main thread) */
    int follow[FOLLOWERS];                /* each input follower's input: FIN_OFF, FIN_MAIN or FIN_CH + 0 .. 7 */
} InSet;
enum { FIN_OFF, FIN_MAIN, FIN_CH, FIN_COUNT = FIN_CH + 8 };
void follow_name(int src, char *buf, int n); /* "OFF", "MAIN IN", "IN 3" */

/* in double: a narrow notch this close to DC needs it to be deep (float leaves -30 dB of 50 Hz) */
typedef struct { double b0, b1, b2, a1, a2, z1[2], z2[2]; } Biquad;

#define HUM_NOTCHES 4

typedef struct {               /* the audio thread's side: one stage for each voice (MULTICHANNEL, two inputs) */
    float gain, gate_th;      /* linear; gate_th 0: no gate */
    int mode, nq;             /* nq: filters in use */
    Biquad q[HUM_NOTCHES + 1];
    float env, gate_g;        /* the gate's follower and gain */
    int hold;                 /* frames the gate stays open after the input falls */
} LiveStage;

/* brickio's every-channel path: the interface's input and output as they are, and the routing for this callback */
typedef struct {
    const float *in;  /* in_ch interleaved, or NULL: no input */
    int in_ch;
    float *out;       /* out_ch interleaved, zeroed */
    int out_ch;
    UarPlan pl;       /* the routing on this interface, this callback */
    unsigned lanes;   /* the lanes out on a channel of their own (route.h's rt_lanes_live) */
} McIo;

#define RGB(r, g, b) ((Uint32)(((r) << 16) | ((g) << 8) | (b)))

/* The settings pages (VOICES, RHYTHM, ENGINE, MOD) in two columns. On VOICES, RHYTHM and MOD voice A is on the left
 * and voice B on the right, the same setting on the same row, so Left / Right flips between the voices; ENGINE has the
 * cross effects on the left and the five stages' settings on the right. Each column is a list of cells: a setting
 * (id >= 0), a heading (ROW_HEADER, with its name) or a gap (CELL_EMPTY). Clock out and MIDI clock are on AUDIO. */
#define GRID_ROWS 48

typedef struct {
    int n;                       /* rows: the longer column */
    int len[2];
    int id[GRID_ROWS][2];
    const char *hdr[GRID_ROWS][2];
} Grid;

/* one control on the MIX page: a fader, or a knob under its strip's fader (a voice's drive, the limiter's release,
 * the output ceiling) */
typedef struct { int id, meter, group, strip, knob, stage; const char *name; } MixStrip; /* stage: of the five, or -1 */

enum { MG_A, MG_B, MG_FX, MG_MASTER, MG_COUNT };

#define MIX_N ((int)(sizeof mix_strips / sizeof mix_strips[0]))

/* ------------------------------------------------------------------ AUDIO page: the devices and the live input
 * As TrimFX's SETUP: the output and input (AUTO, USB first, or a device), the channel pair of a multichannel
 * interface each way, the buffer and a measured round trip (brickio's); the live input's stage (gain, channels, hum
 * filter, low cut, gate) with its meter; the MIDI map and the log. A line of what the hardware runs under them. */
enum { AR_H_DEV, AR_OUT, AR_IN, AR_OUTPAIR, AR_INPAIR, AR_MC, AR_BUFFER, AR_LATENCY, AR_H_LIVE,
       AR_GAIN, AR_INMODE, AR_HUM, AR_LOWCUT, AR_GATE, AR_FOLLOW1, AR_FOLLOW2, AR_H_TIME, AR_SYNC, AR_FADE, AR_HOP, AR_H_CLOCK, AR_OUTPUT, AR_CLK_SIDE, AR_CLK_PPQN, AR_CLK_PULSE,
       AR_MIDI, AR_MIDI_START, AR_MIDI_START_OUT, AR_MIDI_IN_DIV, AR_MIDI_OUT_DIV, AR_H_REC, AR_REC, AR_REC_STEMS,
       AR_REC_STATION, AR_REC_BACK, AR_H_STATIONS, AR_CHECK, AR_LOST, AR_H_STICKS, AR_STICK_L, AR_STICK_R, AR_H_MORE, AR_MIDIMAP, AR_LOG, AR_COUNT };

/* ================================================================== input
 * The buttons, as SDL sees them: MustardOS's "muOS-Keys" controller, numbered as in MustardOS's own controller maps
 * (device/tui-brick*), which differ between the Brick and the Brick Pro. The d-pad is hat 0, L2 and R2 are buttons,
 * the Brick Pro's sticks are axes 0, 1 and 2, 3. One build serves both devices, so which one it is comes from the
 * controller (product 2: Brick, 3: Brick Pro), else from the board MustardOS names. Any other controller (the
 * TrimUI's own one underneath it) is not read, so a press can't arrive twice.
 * The Brick Pro's left stick sweeps the stations (see radio_scan), its right stick plays morph and the filter (see
 * rstick_step), and its clicks are the buttons after MENU, read as F1 and F2. RS_JOYMAP=A=1,B=0,... sets another firmware's button numbers
 * (for every controller); a button that isn't mapped is noted in log.txt when pressed. As in Columbia Street, HI5
 * and Jaffedrone. */
enum { PAD_MUOS_BRICK, PAD_MUOS_BRICKPRO, PAD_KINDS };
extern int have_sticks; /* a Brick Pro is open */

/* ------------------------------------------------------------------ src/main_trimui.c: the platform layer: the screen, SDL's input, setup and main */

extern SDL_Window *win;
extern int joy_map[PAD_KINDS][32];

void joy_map_init(void);
void button(int b, int down, Uint32 now);
void on_event(const SDL_Event *e, Uint32 now);
void init_common(void);

/* ------------------------------------------------------------------ src/ui.c: the state of the pages, the overlays (keyboard, scan, update) and the buttons */

extern Synth *syn;
extern Stream *st[2];
extern Stream *st_next[2];
extern volatile int xf_state[2];
extern volatile float dial_off[2], dial_beat[2]; /* how far off its station each voice is, and the whistle (dial.h) */
extern volatile float xf_pos[2], xf_step[2];
extern volatile int raw_on;
extern Uint32 leds_pressed[2];
extern volatile float raw_xf;
extern volatile float raw_hand;
extern volatile float raw_peak[2];
extern const float raw_fade_s[7];
extern int audio_rate;
extern StationList stations;
extern char app_dir[PATH_MAX], stations_path[PATH_MAX + 16], settings_path[PATH_MAX + 16];
extern const char *const tab_names[TAB_COUNT];
int tab_next(int t, int dir);  /* the next page, round */
extern UiState ui;
extern short midi_map[128]; /* each CC's setting (a P_ id), MIDI_MORPH, or -1 */
#define MIDI_MORPH P_COUNT   /* midi_map's target for the scene morph */
extern char midimap_path[PATH_MAX + 16];
extern int update_auto;
extern const char *const button_names[B_COUNT];

static inline float toward(float x, float h, float lo, float hi) { return x + h * (h > 0 ? hi - x : x - lo); }
void open_keyboard(int purpose, const char *initial);
void draw_keyboard(void);
Uint32 cat_col(int cat);
void draw_scan_menu(void);
void draw_scan_results(void);
void update_watch(Uint32 now);
void draw_update(void);
void set_pitch(void);
void adjust_param(int id, int dir);
void set_engine(int o, int mode);        /* a voice's engine, with a size that suits it */
void raw_update(Uint32 now);
void macro_button(int b);                /* the front page's selected macro */
void toggle_mute(int o);
void toggle_cross(void); /* the cross-modulation out of the sound, or back */
void cell_button(int b);
void cell_fix(int q); /* a rhythm's pulses and rotation kept inside its steps */
void dice_section(float amount); /* Y: the dice (1) on the selected section; L2 + Y: a mutation (0.12) */
int stage_ids(int s, int *ids); /* a stage's settings (not its MIX levels), at most 10 */
void dice_ids(const int *ids, int n, const char *name, float amount); /* the same on a list of settings */
void edit_follow(int id); /* the EDIT cursor back on setting id after rows came or went */
extern const char *const macro_names[MACROS];
void edit_nav(int b);
void play_edit_jump(void);
void play_edit_page(void);
void on_press(int b);
void on_release(int b, int tap);
void held_keys_update(Uint32 now);

/* ------------------------------------------------------------------ src/page_play.c: the PLAY and RAW screens */

Uint32 osc_col(int o);
int voice_muted(int o);
Uint32 state_col(int o);
void draw_toast(void);
void draw_beat(int x, int y);
void update_blooms(void);
void draw_bloom(int cx, int cy, float rin, float rout, float rmax, int tap, Uint32 col, float fold);
const char *seq_name(int q);
void draw_stages(int x0, int y, int spacing, float rmin, float rmax, int highlight, int labels);
void draw_play(void);
void draw_raw(void);
void draw_voice_disc(int o, int cx, int cy, int R);
void draw_macros(int x0, int y, int spacing);
const char *osc_station_name(int o);
void osc_status_line(int o, char *buf, int n);

/* ------------------------------------------------------------------ src/page_front.c: PLAY's front page, the station list for a voice */

enum { FR_VOICES, FR_MACROS, FR_SCENES };
int on_front(void);                      /* PLAY's front page is up (not the RINGS) */
int front_voice(void);                   /* the voice selected on it, or last */
void front_go(int row, int at);
void play_view(int rings);
void front_button(int b);
void front_help(char *name, int nn, char *what, int nw);
void draw_front(void);
void tune_open(int o);                   /* a voice's station list: favourites, recent, all */
int tune_station(void);                  /* the station selected in it, or -1 */
void tune_button(int b);
void draw_tune(void);

/* ------------------------------------------------------------------ src/page_edit.c: the EDIT pages (MIX, AUDIO, the audio pop-up) */

extern const char *const mix_group_names[MG_COUNT];
extern const MixStrip mix_strips[13];

void build_grid(int tab, Grid *g);
void grid_put(Grid *g, int c, int id, const char *hdr);
void grid_level(Grid *g);
void grid_section(Grid *g, int c, int ms, const char *hdr, int from, int to, int page); /* ms -1: no MORE, all of them */
void grid_more_row(Grid *g, int c, int ms, int first); /* ms's MORE row; first: a setting of the section */
void more_toggle(int id);      /* A on a MORE row, or on any setting of the section */
int more_first(int id);        /* a setting of the section a MORE row belongs to */
int more_of(const Grid *g, int row, int col); /* the MORE row of the section a cell is in, or -1 */
int page_param(void);          /* the settings pages' selected cell as it is: a setting, a MORE row or -1 */
extern int grid_all;           /* every setting on the grids, whatever is folded or idle (the tests, the dice) */
int param_shown(int id);       /* not idle */
int param_idle(int id);        /* does nothing as things are set (a rhythm off, an LFO with no destination...) */
void draw_grid(const Grid *gp, int *sel, int *col, int *scroll, int gx, int gy, int colw, int rows);
void draw_param_full(int id, int x, int y, int chars);
void grid_fix_sel(const Grid *g, int *row, int *col);
void grid_seek(const Grid *g, int id, int *row, int *col);
int grid_section_of(const Grid *g, int id, int *ids, int max, const char **name);
int ar_param(int r);
const char *ar_name(int r);
void audio_row_value(int r, char *v, int n);
int ar_header(int r);
int ar_hidden(int r); /* left off SETUP: idle, or its section folded */
int ar_idle(int r);
int ar_section_open(void);
void ar_section_toggle(int h);
void audio_adjust(int r, int dir);
void audio_press_a(int r);
void pop_draw(void);
int pop_button(int b);
void rpage_draw(void);
int rpage_button(int b);
int selected_param(void);
int learn_target(void);
void draw_edit(void);

/* ------------------------------------------------------------------ src/gfx.c: drawing into the 640x480 page */

extern SDL_Surface *screen;
extern Uint32 *px;
extern int pitch_px;
extern const Uint32 C_BG, C_PANEL, C_PANEL2, C_SEL, C_TEXT, C_DIM, C_OFF, C_LEAF, C_AMBER, C_RUST, C_WATER, C_BARK;
extern const Uint32 ring_cols[5];

Uint32 map_col(Uint32 c);
void fill(int x, int y, int w, int h, Uint32 c);
static inline void pset(int x, int y, Uint32 m)
{
    if ((unsigned)x < SCREEN_W && (unsigned)y < SCREEN_H) px[y * pitch_px + x] = m;
}
Uint32 mix_col(Uint32 a, Uint32 b, float t);
void line(int x0, int y0, int x1, int y1, Uint32 c);
void disc(int cx, int cy, int r, Uint32 c);
void circle(int cx, int cy, int r, Uint32 c);
void arc(int cx, int cy, int r, int thick, float a0, float a1, Uint32 c);
void polar(int cx, int cy, float r, float frac, int *x, int *y);
int text(int x, int y, const char *s, Uint32 col, int max_chars);
int text_big(int x, int y, const char *s, Uint32 col);
void text_right(int xr, int y, const char *s, Uint32 col, int max_chars);
void text_center(int xc, int y, const char *s, Uint32 col, int max_chars);
void knob(int cx, int cy, int r, float frac, int bipolar, Uint32 col);
void toast(const char *fmt, ...);

/* ------------------------------------------------------------------ src/audio.c: the sound: the live input, the callbacks, the devices, the event log */

extern int use_bio;
extern SDL_AudioDeviceID adev;
extern int audio_open_ok, audio_buffer, audio_latency;
extern char adev_name[128];
extern pthread_mutex_t dev_mx;
extern float bufA[4096], bufB[4096], bufO[4096], bufN[4096], bufIn[4096], bufIn2[4096];
extern UarRouting routing;
extern UarPage rpage;
extern int lg_mc, lg_in[2];
extern const char *const in_mode_names[IN_MODES];
extern const char *const in_hum_names[3];
extern const float in_lowcut_hz[5];
extern const float in_gate_db[6];
extern InSet in_set;
extern LiveStage lin[2];
extern volatile float in_peak;
extern const float *live_in[2];
extern int link_audio;
extern float raw_w;
extern volatile unsigned aud_late, aud_calls;
extern int aud_rt_wanted;
extern volatile float aud_recent_gap_ms;
extern uint64_t ev_t0;

void audio_lock(void);
void audio_unlock(void);
void live_apply(void);
void live_prepare(const float *in, int n);
void live_read(int kind, float *out, int frames);
uint64_t now_us(void);
double mono_ms(void);
void make_sound(const float *in, float *outf, int16_t *outs, int frames, const McIo *mc);
void audio_cb(void *ud, Uint8 *stream, int len);
void bio_process_mc(const float *in, int in_ch, float *out, int out_ch, int frames, int have_input, void *ud);
void route_update(void);
void routing_load(void);
void ev_flush(void);
void ev(const char *fmt, ...);
void audio_report(Uint32 now);
const char *pick_output(void);
int audio_open(const char *name);
void audio_hotplug(void);
void audio_watch(Uint32 now);
void bio_opened(int frames, const char *device);
void bio_latency(void);
void bio_tick(void);
void bio_settings(char *path, size_t n);

/* ------------------------------------------------------------------ src/settings.c: settings.cfg, the stations and the directory scan */

extern int settings_were_reset;
extern int live_stations;
extern StationList scan_tmp;
extern char scan_err[200];
extern volatile int scan_done, scan_rc;

void write_settings(int background);
void settings_watch(void);
void save_settings(void);
int load_settings(void);
void save_stations(void);
void save_stations_soon(void);       /* once the changes stop */
void stations_flush(Uint32 now);     /* a save that's due (0: now) */
void learn_formats(void);            /* a station heard playing keeps its format */
int move_station(int idx, int d);    /* one place up (-1) or down (+1); returns where it is now */
int station_param(int o);
void scan_cancel(int o);
void tune_now(int o, int idx);
void tune_later(int o, int idx);
int pool_next(int o, int random);
int first_of_kind(int cat, int fallback);
void delete_station(int idx);
void start_scan(int kind, const char *query, int cat);

/* src/check.c: the station check */
void check_toggle(void);
void check_tick(Uint32 now);
int check_running(void);
void check_status(char *b, int n);

/* ------------------------------------------------------------------ src/logic.c: tempo, Wi-Fi sync, radio scan, the sticks and lights, the log */
/* a station that failed to play a minute ago or less (radio scan and hops leave it for that long) */
int station_wont_play(int idx, Uint32 now);
/* Station Lost on HOP: the station after cur in the scan pool that isn't dead and hasn't just failed */
int lost_hop_next(int cur, Uint32 now);

extern const SyncClock sync_clock;
extern const MidiClock midi_clock;
extern float sweep[2];
extern float rstick[2];
extern int stick_stay[2];  /* AUDIO's Left / Right Stick: SPRING BACK (0) or STAY (1), settings.cfg */

int sc_mode(void);
void clock_latency(float seconds);
void tap_tempo(void);
void rstick_step(float secs);
void leds_try(int brickpro, const char *why);
void leds_update(void);
float sweep_nudge(float pos, float x, float secs, int m);
void stick_reset(int which);
void logic_update(Uint32 now);

/* ------------------------------------------------------------------ src/midimap.c: USB MIDI: the CC map, MIDI learn, notes */

extern int learn_id;

int midimap_default_count(void);
void midimap_default(void);
void midimap_load(void);
int midimap_cc_of(int id);
int midimap_save(void); /* 1: saved */
int midimap_assign(int id, int cc);
const char *midimap_target_name(int id); /* a setting's label, or "the morph" */
void learn_toggle(int id);
void learn_forget(void);
void midimap_reset(void);
int midimap_count(void);
void midi_drain(void);
int midi_chart(void);

/* ------------------------------------------------------------------ src/main_test.c: the test modes (--uitest, --miditest ...) and --render */

int offline_render(int argc, char **argv);
int sync_sim(void);
int joy_test(void);
int midi_test(void);
int input_test(void);
int ui_test(void);
int feature_test(void);
int decode_test(int argc, char **argv);
int route_test(void);
int jump_test(void);
int led_test(const char *out);

/* ------------------------------------------------------------------ src/scenes.c: snapshots, undo, scenes, the sequence */

#define SCENES 8
#define SEQ_STEPS 16
enum { SCENE_CHANGES = 5, SCENE_GLIDES = 5, SEQ_BARS = 5 };
typedef struct {
    int used;
    char name[24];
    float p[P_COUNT];  /* every setting (snap_keeps says which a scene or undo puts back) */
    char url[2][512];  /* each voice's station, by URL ("" none) */
    int octave;
    SqLane steps[SEQ_COUNT]; /* the rhythms' steps set by hand */
} Snap;
typedef struct {
    int change, glide, loop;     /* scene_change_names, scene_glide_names; loop 0 / 1 */
    int morph_from, morph_to;    /* the scene morph: between these two scenes (0-7) */
} SceneSettings;
typedef struct { int scene, bars; } SeqStep;               /* scene -1: the end; bars: an index into seq_bar_choices */

extern Snap scenes[SCENES];
extern int scene_cur, scene_pending;
extern SceneSettings scn;
extern float morph_amt;                 /* the scene morph: 0 all morph_from, 1 all morph_to */
void morph_set(float a);                /* (applied by scenes_update) */
int morph_ready(void);                  /* both its scenes are there and differ */
extern SeqStep seq[SEQ_STEPS];
extern int seq_on, seq_idx;
extern const char *const scene_change_names[SCENE_CHANGES];
extern const char *const scene_glide_names[SCENE_GLIDES];
extern const int seq_bar_choices[SEQ_BARS];

void snap_take(Snap *s);
void snap_apply(const Snap *s);
void undo_push(const char *what);
void undo_watch(Uint32 now);            /* each frame: a single setting changed is a step of its own */
void undo_sync(void);                   /* the settings changed in a way that isn't a step (taken in as they are) */
void undo_do(void);
void redo_do(void);
int undo_count(void);
int redo_count(void);
void scene_recall(int k);
#define FACTORY 8                      /* the starting points (scenes.c) */
void factory_snap(int k, Snap *s);     /* starting point k as a scene */
void factory_try(void);                /* the next one, at once (L2 + A on SCENES) */
void scene_save(int k);
/* the anchor: the sound to come back to (START + up drops it, START + down goes back on the bar line; again, with nothing
 * changed since, out to where it left). Not saved */
void anchor_drop(void);
void anchor_back(void);
int anchor_state(void);                /* 0 none, 1 dropped, 2 on its way back */
void scene_clear(int k);
int seq_length(void);
void seq_start(int from);
void seq_stop(void);
float seq_progress(void);
void scenes_update(void);
int scenes_save(void); /* 1: saved */
void scenes_load(const char *dir);
const char *scenes_path_for_test(void);

/* ------------------------------------------------------------------ src/page_radio.c: the RADIO page */

enum { RV_LIST, RV_KIND, RV_FORMAT, RV_RECENT, RV_COUNT };
extern const char *const radio_view_names[RV_COUNT];
void draw_radio_page(void);
void radio_nav(int b);
void radio_set_view(int view);
void radio_kind_cycle(void);
int radio_view_row(int r);  /* for the tests: line r of the view, a station or -1 - g for group g's heading */
int radio_view_groups(void);
void radio_find_key(void);              /* the find keyboard's text changed: the first station with it in its name */
void radio_find_open(void);             /* L2 + Y */
/* the RECENT view: the last RECENT_MAX stations heard, newest first (kept in settings.cfg by URL) */
#define RECENT_MAX 10
void recent_push(const char *url);
int recent_count(void);
const char *recent_url(int k);          /* 0: the newest */

/* ------------------------------------------------------------------ src/page_scenes.c: the SCENES page */

void draw_scenes_page(void);
void scenes_button(int b);
void scene_rename(const char *name);
void scene_slot_button(int k, int b);    /* A recall, X save, Y clear, B name, L2 + A a starting point: here and on the front page */
void scene_slot_help(int k, char *name, int nn, char *what, int nw);
void scene_confirm_drop(void);           /* moved off: X or Y pressed once is forgotten */
void scene_box(int k, int x, int y, int h, int sel);

/* ------------------------------------------------------------------ src/page_popup.c: PLAY's settings pop-up */

int play_popup_open(void);
int play_popup_param(void); /* the setting selected in it, -1 none */
void play_popup_toggle(void);
void play_popup_close(void);
void play_popup_button(int b);
void draw_play_popup(void);

/* ------------------------------------------------------------------ src/page_pads.c: the eight pads, their files and pop-up */

extern unsigned pads_locked;
int pads_filled(void);
int pads_cut_from(int o);               /* voice o's last 4 s, at its words and hits, into the unlocked pads: how many */
void pads_flush(Uint32 now);            /* each frame: a save that's due (0: now, on quitting) */
void pads_load(void);
void pads_open(void);
void pads_button(int b);
void pads_help(char *name, int nn, char *what, int nw);
void draw_pads(void);

/* ------------------------------------------------------------------ src/page_steps.c: the step editor's pop-up (START + Y) */

void steps_open(void);
void steps_button(int b);
void steps_tick(void);                  /* each frame */
void steps_help(char *name, int nn, char *what, int nw);
void draw_steps_popup(void);
/* scenes.c: a snapshot's steps in and out of a file (settings.cfg, scenes.txt): lines steps_a .. steps_sx */
int steps_print(const SqLane *six, char *buf, int n); /* its length; only the rhythms on steps of their own */
int steps_read(SqLane *six, const char *key, const char *v); /* 1: the key was one of them */

/* ------------------------------------------------------------------ src/help.c: the controls overlay, quitting */

void help_open(void);
void scenes_help(char *name, int nn, char *what, int nw); /* the SCENES page's selection, for the help */
void help_input(int b);
void draw_help(void);
void quit_ask(void);
void quit_input(int b);
void draw_quit(void);

/* ------------------------------------------------------------------ src/rec.c: recording the output */

extern int rec_stems, rec_station;
enum { REC_BACKS = 4 };
extern int rec_back;                    /* Record Back: OFF, 15, 30, 60 s (rec_back_secs) */
extern const int rec_back_secs[REC_BACKS];
void rec_back_setup(void);              /* after Record Back or Rec Stems change, and at start */
float rec_back_seconds(void);           /* how much is kept now */
int rec_active(void);
int rec_wants_stems(void);
float rec_seconds(void);
void rec_feed(const float *mix, const float *a, const float *b, const float *x, int n);
int rec_start(void);
void rec_stop(void);
void rec_toggle(void);
void rec_poll(void);
void rec_shutdown(void);
const char *rec_last_name(void);

/* ------------------------------------------------------------------ hops and the station pool (settings.c) */

extern volatile double xf_at[2];
extern int hop_to[2];
int hop_steps(void);
void hop_request(int o, int idx);
int pool_size(void);
int pool_station(int k);
int pool_pos(int idx);

#endif
