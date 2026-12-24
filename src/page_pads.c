/* page_pads.c: the eight pads: cutting them from what a voice heard, keeping one, their files (pads/1.wav .. 8.wav,
 * read at start, written a moment after a change), and the PADS pop-up (START + X, from any screen).
 *
 * The pads belong to both voices: a voice whose Engine is PADS plays them in its rhythm. The sound plays on under the
 * pop-up. Everything here is on the main thread, bar the file writer; the audio lock is held only to swap a pad in. */
#include "app.h"
#include "pads.h"

#define CUT_S 4.0f  /* how far back a cut looks */
#define KEEP_S 2.0f /* and keeping one pad of a voice that isn't on LOOP */

unsigned pads_locked;       /* a bit for each pad a cut leaves alone (settings.cfg) */
static int sel, from;       /* the pad selected; the voice they are cut from */
static Pad was[PADS];       /* what the last cut or keep replaced (L2 + Y puts it back) */
static unsigned was_set;    /* which of them it replaced */
static Uint32 save_due;
static unsigned save_set;   /* the pads whose files are out of date */

/* ------------------------------------------------------------------ the pads */

int pads_filled(void)
{
    int n = 0;
    for (int i = 0; i < PADS; i++) n += synth_pad(syn, i)->len > 0;
    return n;
}

static void changed(unsigned set)
{
    save_set |= set;
    save_due = (SDL_GetTicks() + 1500) | 1;
}

/* the pads in `set` become p[]'s; what they were can be put back */
static void put_in(Pad *p, unsigned set)
{
    for (int i = 0; i < PADS; i++) free(was[i].x), was[i] = (Pad){0};
    audio_lock();
    for (int i = 0; i < PADS; i++)
        if (set >> i & 1) synth_pad_swap(syn, i, &p[i]);
    audio_unlock();
    for (int i = 0; i < PADS; i++)
        if (set >> i & 1) was[i] = p[i];
    was_set = set;
    changed(set);
}

int pads_cut_from(int o)
{
    Pad got[PADS] = {{0}}, p[PADS] = {{0}};
    int n = (int)(CUT_S * audio_rate), want = 0, k = 0;
    if (n > synth_heard_max(syn)) n = synth_heard_max(syn);
    for (int i = 0; i < PADS; i++) want += !(pads_locked >> i & 1);
    if (!want) { toast("every pad is locked (SELECT on PADS unlocks one)"); return 0; }
    float *x = malloc((size_t)n * 2 * sizeof *x);
    if (!x) return 0;
    synth_heard(syn, o, x, n);
    int made = pads_cut(x, n, audio_rate, got, want);
    free(x);
    if (!made) { toast("nothing heard on voice %c yet to cut", 'A' + o); return 0; }
    unsigned set = 0;
    for (int i = 0; i < PADS && k < made; i++)
        if (!(pads_locked >> i & 1)) p[i] = got[k++], set |= 1u << i;
    put_in(p, set);
    toast("cut %d pad%s from voice %c", made, made == 1 ? "" : "s", 'A' + o);
    return made;
}

/* pad i becomes what voice o has now: a LOOP voice's slice, or else the last 2 s it heard */
static void keep(int i, int o)
{
    int max = (int)(KEEP_S * audio_rate), n = 0, loop = (int)synth_get_param(syn, P_A_MODE + o * OSC_STRIDE) == OSC_LOOP;
    float *x = malloc((size_t)PAD_MAX * 2 * sizeof *x);
    if (!x) return;
    if (loop) {
        audio_lock();
        n = synth_slice(syn, o, x, PAD_MAX);
        audio_unlock();
    } else
        synth_heard(syn, o, x, n = max < PAD_MAX ? max : PAD_MAX);
    float pk = 0;
    for (int k = 0; k < n * 2; k++) pk = fmaxf(pk, fabsf(x[k]));
    Pad p[PADS] = {{0}};
    if (pk < 0.002f || !pad_copy(x, n, audio_rate, &p[i])) toast("nothing heard on voice %c yet to keep", 'A' + o);
    else {
        put_in(p, 1u << i);
        pads_locked |= 1u << i; /* chosen by hand: the next cut leaves it */
        ui.dirty_settings = 1;
        toast("pad %d: voice %c's %s, locked", i + 1, 'A' + o, loop ? "loop" : "last 2 s");
    }
    free(x);
}

static void put_back(void)
{
    if (!was_set) { toast("no pads to put back"); return; }
    audio_lock();
    for (int i = 0; i < PADS; i++)
        if (was_set >> i & 1) synth_pad_swap(syn, i, &was[i]);
    audio_unlock();
    changed(was_set);
    toast("the pads before that (L2 + Y: these again)");
}

/* ------------------------------------------------------------------ their files */

typedef struct { short *pcm; int len; } SaveJob;
static SaveJob job[PADS];
static unsigned job_set;
static int job_rate;
static pthread_t writer;
static int writing;                 /* a writer thread to join */
static volatile int write_done, write_failed;

static void pad_path(char *b, size_t n, int i) { snprintf(b, n, "%s/pads/%d.wav", app_dir, i + 1); }

static void *write_pads(void *arg)
{
    (void)arg;
    char path[PATH_MAX + 32];
    snprintf(path, sizeof path, "%s/pads", app_dir);
    mkdir(path, 0755);
    for (int i = 0; i < PADS; i++) {
        if (!(job_set >> i & 1)) continue;
        pad_path(path, sizeof path, i);
        if (!job[i].len) unlink(path);
        else if (!job[i].pcm || !pad_save(path, job[i].pcm, job[i].len, job_rate)) write_failed = 1;
        free(job[i].pcm), job[i].pcm = NULL;
    }
    write_done = 1;
    return NULL;
}

void pads_flush(Uint32 now)
{
    if (writing && (write_done || !now)) {
        pthread_join(writer, NULL), writing = 0;
        if (write_failed) write_failed = 0, toast("could not save the pads");
    }
    if (writing || !save_due || (now && (int)(now - save_due) < 0)) return;
    save_due = 0, job_set = save_set, save_set = 0, job_rate = audio_rate, write_done = 0;
    for (int i = 0; i < PADS; i++) { /* copies, so a pad can go while its file is being written */
        if (!(job_set >> i & 1)) continue;
        const Pad *p = synth_pad(syn, i);
        job[i].len = p->len;
        job[i].pcm = p->len ? malloc((size_t)p->len * 4) : NULL;
        for (int k = 0; job[i].pcm && k < p->len * 2; k++) {
            float v = p->x[k] * 32767;
            job[i].pcm[k] = (short)lrintf(v > 32767 ? 32767 : v < -32768 ? -32768 : v);
        }
    }
    if (now && !pthread_create(&writer, NULL, write_pads, NULL)) writing = 1;
    else {
        write_pads(NULL);
        if (write_failed) write_failed = 0, toast("could not save the pads");
    }
}

void pads_load(void)
{
    for (int i = 0; i < PADS; i++) {
        char path[PATH_MAX + 32];
        Pad p = {0};
        pad_path(path, sizeof path, i);
        if (!pad_load(path, audio_rate, &p)) continue;
        audio_lock();
        synth_pad_swap(syn, i, &p);
        audio_unlock();
        free(p.x);
    }
}

/* ------------------------------------------------------------------ the pop-up */

void pads_open(void)
{
    int v = SEQ_VOICE(ui.cell);
    if (ui.screen == SCR_PLAY && v != SEQ_X) from = v; /* from the voice you're on */
    play_popup_close();
    ui.overlay = OV_PADS;
}

void pads_button(int b)
{
    if (ui.repeating && b != B_UP && b != B_DOWN && b != B_LEFT && b != B_RIGHT) return;
    if (b == B_X && ui.held[B_START]) b = B_B; /* START + X again closes it */
    switch (b) {
    case B_LEFT: sel = (sel & 4) | ((sel + 3) & 3); break;
    case B_RIGHT: sel = (sel & 4) | ((sel + 1) & 3); break;
    case B_UP: case B_DOWN: sel ^= 4; break;
    case B_L1: case B_R1: from = b == B_R1; break;
    case B_A:
        audio_lock();
        synth_pad_play(syn, sel);
        audio_unlock();
        if (!synth_pad(syn, sel)->len) toast("pad %d is empty: X keeps voice %c in it", sel + 1, 'A' + from);
        break;
    case B_X: keep(sel, from); break;
    case B_Y:
        if (ui.held[B_L2]) pn_use(&ui.nav, PN_L2), put_back();
        else pads_cut_from(from);
        break;
    case B_SELECT:
        pads_locked ^= 1u << sel;
        toast(pads_locked >> sel & 1 ? "pad %d locked: cuts leave it" : "pad %d unlocked", sel + 1);
        ui.dirty_settings = 1;
        break;
    case B_R2: { /* the voice plays the pads, or goes back to the radio */
        int id = P_A_MODE + from * OSC_STRIDE, on = (int)synth_get_param(syn, id) != OSC_PADS;
        undo_push("the engine");
        set_engine(from, on ? OSC_PADS : OSC_LIVE);
        toast(on ? "voice %c plays the pads" : "voice %c back to LIVE", 'A' + from);
        break;
    }
    case B_B: case B_MENU: ui.overlay = OV_NONE; break;
    }
}

void pads_help(char *name, int nn, char *what, int nw)
{
    int len = synth_pad(syn, sel)->len;
    char t[24] = "empty";
    if (len) snprintf(t, sizeof t, "%.2f s", (float)len / audio_rate);
    snprintf(name, nn, "PAD %d: %s%s", sel + 1, t, pads_locked >> sel & 1 ? ", locked" : "");
    snprintf(what, nw, "Eight sounds from the radio, kept on the card. A voice whose Engine is PADS plays them on its rhythm's pulses.");
}

#define PX 18
#define PY 74
#define PW 604
#define PH 320
#define CW 142
#define CH 106

static void draw_pad(int i, int x, int y)
{
    const Pad *p = synth_pad(syn, i);
    int on = i == sel;
    fill(x, y, CW, CH, on ? C_SEL : C_PANEL);
    if (on) fill(x, y, CW, 2, C_LEAF), fill(x, y + CH - 2, CW, 2, C_LEAF), fill(x, y, 2, CH, C_LEAF), fill(x + CW - 2, y, 2, CH, C_LEAF);
    char t[24];
    snprintf(t, sizeof t, "%d", i + 1);
    text(x + 10, y + 8, t, C_TEXT, 0);
    if (pads_locked >> i & 1) { /* a padlock */
        circle(x + 32, y + 14, 4, C_AMBER), circle(x + 32, y + 14, 3, C_AMBER);
        fill(x + 26, y + 15, 13, 9, C_AMBER);
    }
    if (!p->len) { text_center(x + CW / 2, y + 52, "empty", on ? C_DIM : C_OFF, 0); return; }
    snprintf(t, sizeof t, "%.2fs", (float)p->len / audio_rate);
    text_right(x + CW - 10, y + 8, t, C_DIM, 0);
    /* its shape, and who is playing it, where */
    float place[3];
    int who = -1;
    for (int w = 0; w < 3; w++)
        if (synth_pad_playing(syn, w, &place[w]) == i) who = w;
    Uint32 col = who < 0 ? C_DIM : who == 2 ? C_TEXT : osc_col(who);
    int w = CW - 20, mid = y + 64;
    for (int k = 0; k < w; k++) {
        int a = (int)((long)p->len * k / w), b = (int)((long)p->len * (k + 1) / w);
        float pk = 0;
        for (int j = a; j < b; j += 1 + (b - a) / 24) pk = fmaxf(pk, fabsf(p->x[j * 2] + p->x[j * 2 + 1]) * 0.5f);
        int h = (int)(pk * 40);
        fill(x + 10 + k, mid - (h > 32 ? 32 : h), 1, (h > 32 ? 32 : h) * 2 + 1, col);
    }
    for (int k = 0; k < 3; k++)
        if (synth_pad_playing(syn, k, NULL) == i) fill(x + 10 + (int)(place[k] * w), y + 30, 2, 68, C_TEXT);
}

void draw_pads(void)
{
    fill(PX, PY, PW, PH, C_BG);
    Uint32 edge = osc_col(from);
    fill(PX, PY, PW, 2, edge), fill(PX, PY + PH - 2, PW, 2, edge);
    fill(PX, PY, 2, PH, edge), fill(PX + PW - 2, PY, 2, PH, edge);
    text(PX + 14, PY + 10, "PADS", C_TEXT, 0);
    char t[64];
    snprintf(t, sizeof t, "from voice %c  (L1/R1)", 'A' + from);
    text(PX + 74, PY + 10, t, edge, 0);
    int n = 0;
    for (int o = 0; o < 2; o++) n |= ((int)synth_get_param(syn, P_A_MODE + o * OSC_STRIDE) == OSC_PADS) << o;
    text_right(PX + PW - 14, PY + 10, n == 3 ? "A and B play them" : n == 1 ? "A plays them" : n == 2 ? "B plays them" : "no voice plays them",
               n ? C_TEXT : C_OFF, 0);
    for (int i = 0; i < PADS; i++) draw_pad(i, PX + 9 + (i & 3) * (CW + 6), PY + 36 + (i >> 2) * (CH + 6));
    text(PX + 14, PY + PH - 50, "A play  X keep the voice here  Y cut all  L2+Y put back", C_DIM, 0);
    snprintf(t, sizeof t, "SELECT lock  R2 voice %c plays them / LIVE  B close", 'A' + from);
    text(PX + 14, PY + PH - 28, t, C_DIM, 0);
}
