/* rec.c: recording the output to WAV (MENU + A, from anywhere). The audio thread copies each block into a ring (no
 * lock, no allocation, no file); a writer thread empties it into rec/RS_<date>_<time>.wav, 24-bit at the engine's
 * rate: the mix as heard, and with the AUDIO page's Rec Stems on, voice A, voice B and the cross-modulation each in a
 * file of its own beside it (_A, _B, _X), sample for sample with the mix. With Rec As Station on, a finished
 * recording joins the station list (file://rec/..., kind sound), so a voice can loop, slice or scan it at once.
 * Record Back (15, 30 or 60 s) keeps that much of what was heard in memory all the time (16-bit, the stems too when
 * they're on), so a recording starts that far back: the moment you just heard, then on, sample for sample. The
 * audio thread stops filling it when a recording starts (so the writer can read it while nothing writes), and it
 * starts empty again after. */
#include "app.h"

#define REC_FRAMES (1 << 17) /* the ring: 2.7 s at 48 kHz, far longer than the writer ever waits */
#define REC_FILES 4          /* the mix, then A, B and X */

int rec_stems, rec_station = 1; /* the AUDIO page's rows, kept in settings.cfg */
int rec_back = 1;               /* Record Back: REC_BACKS index (OFF, 15, 30, 60 s) */
const int rec_back_secs[REC_BACKS] = {0, 15, 30, 60};

static int16_t *back;           /* back_len frames of back_ch interleaved stereo pairs */
static unsigned back_len;
static int back_ch;
static volatile int back_on;    /* the audio thread fills it */
static volatile unsigned bw, back_n; /* frames written, how many of them are kept (back_len at most) */
static volatile unsigned back_end; /* bw when the recording took over (the back frames are [back_end - back_take, back_end)) */
static volatile int back_cut;   /* the audio thread has stopped filling it for this recording */
static unsigned back_take;      /* frames of it the recording starts with */

static float *ring;             /* REC_FRAMES frames of rec_ch interleaved stereo pairs */
static int rec_ch;              /* 2: the mix; 8: the mix and the three stems */
static volatile unsigned rw, rr; /* frames written by the audio thread, read by the writer */
static volatile int rec_on;     /* the audio thread feeds the ring */
static volatile int rec_stopping, rec_finished;
static volatile unsigned rec_lost; /* frames the ring had no room for */
static pthread_t rec_thread;
static int rec_thread_live;
static FILE *rec_f[REC_FILES];
static long rec_frames_written;
static char rec_base[PATH_MAX];  /* rec/RS_<date>_<time> */
static char rec_name[64];        /* RS_<date>_<time> */
static Uint32 rec_started;

int rec_active(void) { return rec_on || rec_thread_live; }
int rec_wants_stems(void) { return (rec_on && rec_ch > 2) || (back_on && back_ch > 2 && !back_cut); }
float rec_seconds(void) { return rec_active() ? (SDL_GetTicks() - rec_started) / 1000.0f : 0; }

static void wav_header(FILE *f, long frames)
{
    long bytes = frames * 6; /* 24-bit stereo */
    unsigned char h[44];
    memcpy(h, "RIFF", 4);
    unsigned v = (unsigned)(36 + bytes);
    for (int i = 0; i < 4; i++) h[4 + i] = v >> (8 * i);
    memcpy(h + 8, "WAVEfmt ", 8);
    h[16] = 16, h[17] = h[18] = h[19] = 0;
    h[20] = 1, h[21] = 0, h[22] = 2, h[23] = 0;          /* PCM, stereo */
    for (int i = 0; i < 4; i++) h[24 + i] = (unsigned)audio_rate >> (8 * i);
    for (int i = 0; i < 4; i++) h[28 + i] = (unsigned)(audio_rate * 6) >> (8 * i);
    h[32] = 6, h[33] = 0, h[34] = 24, h[35] = 0;         /* 6 bytes a frame, 24 bits */
    memcpy(h + 36, "data", 4);
    for (int i = 0; i < 4; i++) h[40 + i] = (unsigned)bytes >> (8 * i);
    fseek(f, 0, SEEK_SET);
    fwrite(h, 1, 44, f);
    fseek(f, 0, SEEK_END);
}

/* audio thread: this block's mix (clamped, as heard) and the stems (NULL where not made) */
static void back_feed(const float *const *src, int n)
{
    unsigned w = bw, j = w % back_len;
    for (int i = 0; i < n; i++, j = j + 1 == back_len ? 0 : j + 1) {
        int16_t *d = back + (size_t)j * back_ch;
        for (int k = 0; k < back_ch / 2; k++) {
            const float *s = src[k];
            for (int c = 0; c < 2; c++) {
                float v = s ? s[i * 2 + c] : 0;
                v = v > 1.0f ? 1.0f : v < -1.0f ? -1.0f : v;
                d[k * 2 + c] = (int16_t)lrintf(v * 32767.0f);
            }
        }
    }
    __atomic_store_n(&bw, w + n, __ATOMIC_RELEASE);
    back_n = back_n + n > back_len ? back_len : back_n + n;
}

void rec_feed(const float *mix, const float *a, const float *b, const float *x, int n)
{
    const float *src[REC_FILES] = {mix, a, b, x};
    int on = __atomic_load_n(&rec_on, __ATOMIC_ACQUIRE);
    if (!on) {
        if (back_on && !back_cut) back_feed(src, n); /* until a recording's first block takes over */
        return;
    }
    if (!back_cut) { /* the recording's first block: what's in the back ring ends here, and all of it is taken */
        back_take = back_on ? back_n : 0;
        __atomic_store_n(&back_end, bw, __ATOMIC_RELEASE);
        __atomic_store_n(&back_cut, 1, __ATOMIC_RELEASE);
    }
    unsigned w = rw, r = rr;
    if (REC_FRAMES - (w - r) < (unsigned)n) { rec_lost += n; return; }
    for (int i = 0; i < n; i++) {
        float *d = ring + (size_t)((w + i) & (REC_FRAMES - 1)) * rec_ch;
        for (int k = 0; k < rec_ch / 2; k++) {
            const float *s = src[k];
            d[k * 2] = s ? s[i * 2] : 0;
            d[k * 2 + 1] = s ? s[i * 2 + 1] : 0;
        }
    }
    __atomic_store_n(&rw, w + n, __ATOMIC_RELEASE);
}

static void drain(void)
{
    static unsigned char buf[4096 * 6];
    for (;;) {
        unsigned w = __atomic_load_n(&rw, __ATOMIC_ACQUIRE), r = rr;
        unsigned n = w - r;
        if (!n) return;
        if (n > 4096) n = 4096;
        for (int k = 0; k < rec_ch / 2; k++) {
            if (!rec_f[k]) continue;
            unsigned char *o = buf;
            for (unsigned i = 0; i < n; i++) {
                const float *s = ring + (size_t)((r + i) & (REC_FRAMES - 1)) * rec_ch + k * 2;
                for (int c = 0; c < 2; c++) {
                    float v = s[c];
                    v = v > 1.0f ? 1.0f : v < -1.0f ? -1.0f : v;
                    int q = (int)lrintf(v * 8388607.0f);
                    *o++ = (unsigned char)q, *o++ = (unsigned char)(q >> 8), *o++ = (unsigned char)(q >> 16);
                }
            }
            fwrite(buf, 6, n, rec_f[k]);
        }
        rec_frames_written += n;
        __atomic_store_n(&rr, r + n, __ATOMIC_RELEASE);
    }
}

/* the back ring's frames, before the live ones: 16-bit to 24-bit, a stem missing from it silent */
static void write_back(void)
{
    while (!__atomic_load_n(&back_cut, __ATOMIC_ACQUIRE) && !rec_stopping) SDL_Delay(5);
    if (!back_take || !back_cut) return;
    static unsigned char buf[4096 * 6];
    unsigned end = back_end, start = end - back_take;
    for (unsigned r = start; r != end;) {
        unsigned n = end - r > 4096 ? 4096 : end - r;
        for (int k = 0; k < rec_ch / 2; k++) {
            if (!rec_f[k]) continue;
            unsigned char *o = buf;
            for (unsigned i = 0, at = r % back_len; i < n; i++, at = at + 1 == back_len ? 0 : at + 1) {
                const int16_t *s = back + (size_t)at * back_ch;
                for (int c = 0; c < 2; c++) {
                    int q = k * 2 < back_ch ? s[k * 2 + c] * 256 : 0;
                    *o++ = (unsigned char)q, *o++ = (unsigned char)(q >> 8), *o++ = (unsigned char)(q >> 16);
                }
            }
            fwrite(buf, 6, n, rec_f[k]);
        }
        rec_frames_written += n;
        r += n;
    }
}

static void *writer(void *arg)
{
    (void)arg;
    write_back();
    while (!rec_stopping) {
        drain();
        SDL_Delay(40);
    }
    drain(); /* what the audio thread wrote before it saw the stop */
    for (int k = 0; k < REC_FILES; k++)
        if (rec_f[k]) {
            wav_header(rec_f[k], rec_frames_written);
            fclose(rec_f[k]);
            rec_f[k] = NULL;
        }
    rec_finished = 1;
    return NULL;
}

int rec_start(void)
{
    if (rec_active()) return 0;
    char dir[PATH_MAX + 8];
    snprintf(dir, sizeof dir, "%s/rec", app_dir);
    mkdir(dir, 0755);
    time_t t = time(NULL);
    struct tm tm;
    localtime_r(&t, &tm);
    strftime(rec_name, sizeof rec_name, "RS_%Y%m%d_%H%M%S", &tm);
    snprintf(rec_base, sizeof rec_base, "%.*s/%s", (int)(sizeof rec_base - 72), dir, rec_name);
    if (!ring) ring = malloc(sizeof(float) * REC_FRAMES * 8);
    if (!ring) { toast("no memory to record"); return -1; }
    rec_ch = rec_stems ? 8 : 2;
    static const char *const suffix[REC_FILES] = {"", "_A", "_B", "_X"};
    for (int k = 0; k < rec_ch / 2; k++) {
        char p[PATH_MAX + 16];
        snprintf(p, sizeof p, "%s%s.wav", rec_base, suffix[k]);
        rec_f[k] = fopen(p, "wb");
        if (!rec_f[k]) {
            for (int j = 0; j < k; j++) fclose(rec_f[j]), rec_f[j] = NULL;
            toast("could not write in %s", dir);
            return -1;
        }
        wav_header(rec_f[k], 0);
    }
    rw = rr = 0, rec_lost = 0, rec_frames_written = 0, rec_stopping = rec_finished = 0;
    back_take = 0; /* the audio thread sets it with back_end, on the recording's first block */
    unsigned back_had = back_on ? back_n : 0;
    if (pthread_create(&rec_thread, NULL, writer, NULL) != 0) {
        for (int k = 0; k < REC_FILES; k++) if (rec_f[k]) fclose(rec_f[k]), rec_f[k] = NULL;
        toast("could not start recording");
        return -1;
    }
    rec_thread_live = 1;
    rec_started = SDL_GetTicks() - back_had * 1000ull / audio_rate;
    __atomic_store_n(&rec_on, 1, __ATOMIC_RELEASE);
    ev("REC   recording %s%s, from %.1f s back", rec_name, rec_stems ? " with stems" : "", (double)back_had / audio_rate);
    if (back_had) toast("recording %s%s, from %.0f s back", rec_name, rec_stems ? " + stems" : "", (double)back_had / audio_rate);
    else toast("recording %s%s", rec_name, rec_stems ? " + stems" : "");
    return 0;
}

/* stop feeding; the writer finishes the files and rec_poll sees it done */
void rec_stop(void)
{
    if (!rec_on) return;
    __atomic_store_n(&rec_on, 0, __ATOMIC_RELEASE);
    rec_stopping = 1;
}

void rec_toggle(void)
{
    if (rec_on) rec_stop();
    else if (!rec_thread_live) rec_start();
}

/* main thread, once a frame: a finished recording joins the stations */
void rec_poll(void)
{
    if (!rec_thread_live || !rec_finished) return;
    pthread_join(rec_thread, NULL);
    rec_thread_live = 0;
    back_n = 0; /* what it held is in the recording: it fills again from now */
    __atomic_store_n(&back_cut, 0, __ATOMIC_RELEASE);
    rec_back_setup();
    float secs = (float)rec_frames_written / audio_rate;
    ev("REC   saved %s, %.1f s%s", rec_name, secs, rec_lost ? " (frames lost: the card was too slow)" : "");
    if (rec_station && rec_frames_written > 0) {
        char url[128];
        snprintf(url, sizeof url, "file://rec/%s.wav", rec_name);
        int idx = stations_add(&stations, rec_name, url, CAT_SOUND);
        if (idx >= 0) save_stations();
        toast("saved %s (%.0f s), now a station", rec_name, secs);
    } else
        toast("saved rec/%s.wav (%.0f s)", rec_name, secs);
}

/* on the way out: the files closed properly, whatever happens next */
void rec_shutdown(void)
{
    if (!rec_thread_live) return;
    rec_stop();
    pthread_join(rec_thread, NULL);
    rec_thread_live = 0;
    ev("REC   saved %s on the way out", rec_name);
}

/* main thread: the back ring for Record Back's length and Rec Stems (set again when either changes) */
void rec_back_setup(void)
{
    if (rec_active()) return; /* after the recording (rec_poll calls it) */
    unsigned len = (unsigned)(rec_back_secs[rec_back < 0 || rec_back >= REC_BACKS ? 0 : rec_back] * audio_rate);
    int ch = rec_stems ? 8 : 2;
    if (len == back_len && ch == back_ch && (back != NULL) == (len > 0)) return;
    audio_lock(); /* no callback is filling it */
    __atomic_store_n(&back_on, 0, __ATOMIC_RELEASE);
    audio_unlock();
    free(back);
    back = NULL, back_len = 0, back_n = 0, bw = 0;
    if (!len) return;
    back = malloc(sizeof(int16_t) * len * ch);
    if (!back) { toast("no memory for Record Back"); return; }
    back_len = len, back_ch = ch;
    __atomic_store_n(&back_on, 1, __ATOMIC_RELEASE);
}

/* the audio thread makes the stems while the back ring keeps them too */
float rec_back_seconds(void) { return back_on ? (float)back_n / audio_rate : 0; }

/* --------------------------------------------------------------- for the tests: the name of the last recording */
const char *rec_last_name(void) { return rec_name; }
