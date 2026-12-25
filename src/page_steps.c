/* page_steps.c: the STEPS pop-up (START + Y, from any screen): brickio's step editor (stepedit.h, the same in every
 * app) on the six rhythms, each voice's and the cross stage's with their stutters.
 *
 * The editor works on copies: steps_fill makes them from what plays (a Euclidean rhythm's pattern too), and `changed`
 * gives a lane back to the synth. The rhythm's Steps, Rate and on / off stay the settings they are everywhere else. */
#include "app.h"
#include "stepedit.h"

/* the lanes down the page: each rhythm with its stutter under it */
static const int order[SEQ_COUNT] = {SEQ_A, SEQ_SA, SEQ_B, SEQ_SB, SEQ_X, SEQ_SX};

static void pct(int v, char *b, int n) { snprintf(b, (size_t)n, "%d%%", 100 + 5 * v); }
static void length(int v, char *b, int n) { snprintf(b, (size_t)n, "%d%%", 10 * v); }
static void semis(int v, char *b, int n) { snprintf(b, (size_t)n, "%+d", v); }
static void number(int v, char *b, int n) { snprintf(b, (size_t)n, "%d", v); }
static void times(int v, char *b, int n) { snprintf(b, (size_t)n, "x%d", v + 1); }
static void when(int v, char *b, int n) { snprintf(b, (size_t)n, "%s", sq_cond_name(v)); }
static void mode(int v, char *b, int n)
{
    snprintf(b, (size_t)n, "%s", param_info[P_A_STUT_MODE].choices[v < 1 ? 0 : v > STUT_SCATTER + 1 ? STUT_SCATTER : v - 1]);
}

static const SteLock l_chance = {"CHANCE", SL_CHANCE, -19, 0, pct}, l_level = {"LEVEL", SL_LEVEL, -19, 0, pct},
                     l_length = {"LENGTH", SL_LENGTH, 0, 10, length}, l_pitch = {"PITCH", SL_PITCH, -24, 24, semis},
                     l_pad = {"PAD", SL_PAD, 0, PADS, number}, l_when = {"WHEN", SL_WHEN, 0, SQ_NCOND - 1, when},
                     l_times = {"RATCHET", SL_TIMES, 0, 7, times}, l_mode = {"MODE", SL_MODE, 0, STUT_SCATTER + 1, mode};

static SqLane lanes[SEQ_COUNT];
static SteLock locks[SEQ_COUNT][SQ_LOCKS];
static SteLane info[SEQ_COUNT];

static void changed(int i, int what, void *ud);
static double now(int i, void *ud);
static void note(int i, char *b, int n, void *ud)
{
    (void)ud;
    if (order[i] >= SEQ_SA) b[0] = 0; /* (its rhythm's) */
    else param_format_ctx(SEQ_SHAPE(order[i], RATE), synth_params(syn), b, n);
}
static void say(const char *s, void *ud) { (void)ud; toast("%s", s); }
static float chance01(void *ud) { (void)ud; return (float)rand() / ((float)RAND_MAX + 1.0f); }

static StepEdit ed = {.title = "STEPS", .close = "START+Y", .info = info, .lane = lanes, .n = SEQ_COUNT, .max_len = 16,
                      .changed = changed, .now = now, .note = note, .say = say, .rnd = chance01};

static void add(int i, const SteLock *l) { locks[i][info[i].nlocks++] = *l; }

/* the lanes as they play now, and the locks each can have as its voice is set */
static void steps_fill(void)
{
    static const char *const names[SEQ_COUNT] = {"A", "stutter", "B", "stutter", "cross", "stutter"};
    for (int i = 0; i < SEQ_COUNT; i++) {
        int q = order[i], v = SEQ_VOICE(q);
        SqLane *l = &lanes[i];
        *l = *synth_steps(syn, q);
        l->len = (uint8_t)synth_get_param(syn, SEQ_PARAM(q, 1));
        l->off = !(int)synth_get_param(syn, SEQ_PARAM(q, 0));
        if (!l->own) {
            l->on = 0;
            for (int s = 0; s < l->len; s++) l->on |= (uint32_t)synth_hit(syn, q, s) << s;
        }
        info[i] = (SteLane){names[i], v == SEQ_X ? C_TEXT : osc_col(v), locks[i], 0};
        add(i, &l_chance);
        if (q >= SEQ_SA) add(i, &l_times), add(i, &l_mode);
        else {
            int engine = v == SEQ_X ? OSC_LIVE : (int)synth_get_param(syn, P_A_MODE + v * OSC_STRIDE);
            add(i, &l_level), add(i, &l_length);
            if (engine != OSC_LIVE) add(i, &l_pitch);
            if (engine == OSC_PADS) add(i, &l_pad);
        }
        add(i, &l_when);
    }
}

/* the Euclidean pattern nearest to a lane's steps: as many pulses, turned to where most of them were */
static void even(int q, const SqLane *l)
{
    int n = l->len, k = sq_hits(l), best = 0, most = -1;
    for (int rot = 0; rot < n; rot++) {
        int same = 0;
        for (int s = 0; s < n; s++) same += euclid_hit(n, k, rot, s) == sq_hit(l, s);
        if (same > most) most = same, best = rot;
    }
    synth_set_param(syn, SEQ_PARAM(q, 2), (float)k);
    synth_set_param(syn, SEQ_PARAM(q, 3), (float)best);
}

static void changed(int i, int what, void *ud)
{
    (void)ud;
    int q = order[i];
    if (what == STE_ON) synth_set_param(syn, SEQ_PARAM(q, 0), 1);
    else if (what == STE_LEN) {
        synth_set_param(syn, SEQ_PARAM(q, 1), (float)lanes[i].len);
        cell_fix(q);
    } else {
        SqLane l = lanes[i];
        if (what == STE_EVEN) even(q, &l), memset(&l, 0, sizeof l);
        l.len = l.off = 0; /* (the settings') */
        audio_lock();
        synth_set_steps(syn, q, &l);
        audio_unlock();
    }
    steps_fill();
    ui.dirty_settings = 1;
}

/* what is heard now, in 16ths: the audio clock's (the output's delay taken off), or the synth's */
static double heard(void)
{
    double pos, eng = synth_position(syn);
    if (aclock_position(now_us(), &pos) && fabs(pos - eng) < 16.0) return pos > 0 ? pos : 0;
    return eng > 0 ? eng : 0;
}
static double now(int i, void *ud)
{
    (void)ud;
    if (!synth_running(syn)) return -1;
    return heard() / 4 / synth_rate_beats((int)synth_get_param(syn, SEQ_SHAPE(order[i], RATE)));
}

/* START + Y: on the ring selected on PLAY */
void steps_open(void)
{
    int at = 0;
    for (int i = 0; i < SEQ_COUNT; i++)
        if (order[i] == ui.cell) at = i;
    steps_fill();
    ste_open(&ed, at);
    ui.overlay = OV_STEPS;
}

static void steps_close(void)
{
    ste_close(&ed);
    ui.cell = order[ed.sel]; /* PLAY's ring follows */
    ui.overlay = OV_NONE;
}

void steps_button(int b)
{
    if (b == B_MENU || (b == B_Y && ui.held[B_START])) { steps_close(); return; }
    if (b == B_START || b >= PN_COUNT || ui.held[B_START]) return;
    steps_fill();
    if (ui.held[B_L2]) pn_use(&ui.nav, PN_L2);
    ste_button(&ed, b, ui.held[B_L2] ? PN_BIT(PN_L2) : 0, ui.repeating);
}

/* each frame: L1 held alone erases what passes */
void steps_tick(void)
{
    if (ui.overlay != OV_STEPS) return;
    steps_fill();
    ste_tick(&ed, ui.held[B_L1] && !ui.held[B_L2] && !ui.held[B_START] && !ui.held[B_MENU] && !uap_is_open());
}

void steps_help(char *name, int nn, char *what, int nw)
{
    steps_fill();
    ste_where(&ed, name, nn);
    snprintf(what, (size_t)nw, "%s", order[ed.sel] >= SEQ_SA
        ? "A step that's on chops its sound into ratchets. Its locks: how likely, how many, which mode, and on which times round (1:2 is every other)."
        : "The rhythm opens on the steps that are on. Its locks: how likely, how loud, how long, its pitch or pad, and on which times round (1:2 is every other).");
}

static void st_fill(int x, int y, int w, int h, unsigned rgb, void *ud) { (void)ud; fill(x, y, w, h, rgb); }
static void st_text(int x, int y, const char *s, unsigned rgb, void *ud) { (void)ud; text(x, y, s, rgb, 0); }

void draw_steps_popup(void)
{
    UapDraw d = {st_fill, st_text, FONT_W, FONT_H + 2, 0, C_BG, C_PANEL2, C_TEXT, C_TEXT, C_DIM, C_SEL, C_AMBER, C_RUST, NULL};
    steps_fill();
    ste_draw(&ed, &d, 0, 0, SCREEN_W, SCREEN_H - 24, ui.held[B_L2]);
}
