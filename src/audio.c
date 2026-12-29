/* audio.c: the sound: the live input stage, the voices' reads, make_sound and the two callbacks (brickio's
 * bio_process_mc, SDL's audio_cb), the event log, and the sound devices (SDL's and brickio's). */
#include "app.h"

/* ================================================================== audio */

/* Two ways to the sound device, both kept working:
 *   brickio (the default): lib/brickio's usbaudio. A USB interface straight through ALSA, in float, at real-time
 *     priority on a core of its own: one interface both ways runs DUPLEX (a period in, the synth, the same period
 *     out), its input the live feed (input://). Without one, SDL's own devices, as before. It follows hot-plugging,
 *     and the AUDIO page chooses the devices, channel pairs and buffer (kept in audio.txt). bio_process_mc: every
 *     channel of the interface (brickio 0.7's process_mc), routed by route.c: with MULTICHANNEL off the mix on the
 *     Out Channels pair and the input from the In Channels pair, as before; on, the voices and the morph on 3-8.
 *   SDL (RS_AUDIO_PATH=sdl): the old path, SDL's 16-bit stream with no input. audio_cb.
 * audio_lock() holds off whichever runs while the main thread changes what it reads; dev_mx also keeps the device
 * from being swapped (a USB sound card plugged in) while it is held. brickio's thread takes dev_mx itself. */
int use_bio = 1;
SDL_AudioDeviceID adev;
int audio_open_ok, audio_buffer = 1024, audio_latency = -1; /* the SDL path's; RS_SYNC_LATENCY (frames) */
char adev_name[128]; /* the SDL path's device: "" is the speaker and headphones */
pthread_mutex_t dev_mx = PTHREAD_RECURSIVE_MUTEX_INITIALIZER_NP;
void audio_lock(void)
{
    pthread_mutex_lock(&dev_mx);
    if (!use_bio && adev) SDL_LockAudioDevice(adev);
}
void audio_unlock(void)
{
    if (!use_bio && adev) SDL_UnlockAudioDevice(adev);
    pthread_mutex_unlock(&dev_mx);
}

float bufA[4096], bufB[4096], bufO[4096], bufN[4096], bufIn[4096], bufIn2[4096];

/* ROUTING (brickio's routing page, route.h; the AUDIO page's Routing row and the audio pop-up open it; kept in
 * routing.txt beside settings.cfg): OFF, the mix on the Out Channels pair and both voices' live input from the In
 * Channels pair, as before; STEMS, 3-4 voice A, 5-6 voice B, 7-8 the morph output; or each lane as the page sets it.
 * The main thread changes it and publishes it (route_box); the audio thread follows it (UarFollow) and makes the plan
 * for the interface each callback. The pop-up's pairs reach it through rt_in_pair / rt_out_pair */
UarRouting routing;
static UarBox route_box;
static atomic_int rt_in_pair, rt_out_pair;
int lg_mc, lg_in[2] = {-1, -1}; /* settings.cfg's MULTICHANNEL before the page, read once */
static void rt_changed(void *ud);
static void rt_channels(UarChannels *c, void *ud);
UarPage rpage = {"ROUTING", "RadioScan", rt_lane_info, RT_LANES, &routing, rt_preset, RT_PRESETS, NULL, rt_channels,
                 rt_changed, NULL, "IN MAIN MIX: YES stays in the mix too, NO leaves it.", NULL, 0, 0};

const char *const in_mode_names[IN_MODES] = {"STEREO", "LEFT ONLY", "RIGHT ONLY", "MONO (L+R)"};
const char *const in_hum_names[3] = {"OFF", "50 Hz", "60 Hz"};
const float in_lowcut_hz[] = {0, 30, 60, 120, 240};
const float in_gate_db[] = {0, -72, -60, -50, -40, -30};
InSet in_set = {0, IN_STEREO, 0, 1, 0};

LiveStage lin[2] = {{1.0f, 0, IN_STEREO, 0}, {1.0f, 0, IN_STEREO, 0}};
volatile float in_peak; /* the live input's loudest sample, after its stage, since the screen last looked */
static volatile int in_frames; /* frames of input the audio thread has had: the meter shows "no input" without */
/* audio thread: this block's live input for voice A and B (bufIn, or bufIn2 when B hears another input), or NULL
 * when there is none; live_voice: the voice whose stream is reading (read_voice) */
const float *live_in[2];
static int live_voice;
/* BRICK LINK (link://): a leading Brick's sound over the link's data channel (brickio's blinkauto, as Columbia
 * Street's sampler takes it), when this Brick follows one on its bottom port; RS_LINK_AUDIO=0: not offered */
int link_audio;
static float bufL[4096];
static const float *live_link; /* audio thread: this block's link sound (bufL), or NULL */

static void bq_set(Biquad *q, int highpass, float f, float Q)
{
    double w = 2.0 * M_PI * f / audio_rate, c = cos(w), al = sin(w) / (2.0 * Q), a0 = 1.0 + al;
    if (highpass) q->b0 = (1.0 + c) / 2.0 / a0, q->b1 = -(1.0 + c) / a0, q->b2 = q->b0;
    else q->b0 = 1.0 / a0, q->b1 = -2.0 * c / a0, q->b2 = q->b0; /* a notch */
    q->a1 = -2.0 * c / a0, q->a2 = (1.0 - al) / a0;
}
static inline double bq_run(Biquad *q, int ch, double x)
{
    double y = q->b0 * x + q->z1[ch];
    q->z1[ch] = q->b1 * x - q->a1 * y + q->z2[ch];
    q->z2[ch] = q->b2 * x - q->a2 * y;
    return y;
}

/* the settings into the audio thread's stage (main thread) */
void live_apply(void)
{
    Biquad q[HUM_NOTCHES + 1];
    int n = 0;
    memset(q, 0, sizeof q);
    if (in_set.lowcut > 0 && in_set.lowcut < IN_LOWCUTS) bq_set(&q[n++], 1, in_lowcut_hz[in_set.lowcut], 0.707f);
    float mains = in_set.hum == 1 ? 50.0f : in_set.hum == 2 ? 60.0f : 0.0f;
    for (int h = 1; mains > 0 && h <= HUM_NOTCHES; h++) /* a narrow notch on the mains and each of its next harmonics */
        bq_set(&q[n++], 0, mains * h, 30.0f);
    audio_lock();
    for (int v = 0; v < 2; v++) {
        Biquad qv[HUM_NOTCHES + 1];
        memcpy(qv, q, sizeof q);
        for (int i = 0; i < n; i++) /* a filter kept in place keeps its state: no click as another is added */
            if (i < lin[v].nq) memcpy(qv[i].z1, lin[v].q[i].z1, sizeof qv[i].z1), memcpy(qv[i].z2, lin[v].q[i].z2, sizeof qv[i].z2);
        memcpy(lin[v].q, qv, sizeof qv);
        lin[v].nq = n;
        lin[v].gain = powf(10.0f, in_set.gain_db / 20.0f);
        lin[v].mode = in_set.mode;
        lin[v].gate_th = in_set.gate > 0 && in_set.gate < IN_GATES ? powf(10.0f, in_gate_db[in_set.gate] / 20.0f) : 0.0f;
    }
    audio_unlock();
}

/* audio thread: a block of input (stereo float, or NULL: none) through voice v's stage, into bufIn (A) or bufIn2 (B)
 * for its live feed */
static void live_stage(int v, const float *in, int n)
{
    if (!in) { live_in[v] = NULL; return; }
    float *dst = v ? bufIn2 : bufIn;
    __typeof__(lin[0]) *lp = &lin[v];
    float pk = in_peak, gate_k = 1.0f - expf(-1.0f / (0.002f * audio_rate)), rel = 1.0f - expf(-1.0f / (0.08f * audio_rate));
    int hold = audio_rate / 10;
    for (int i = 0; i < n; i++) {
        float l = in[i * 2], r = in[i * 2 + 1];
        switch (lp->mode) {
        case IN_LEFT: r = l; break;
        case IN_RIGHT: l = r; break;
        case IN_MONO: l = r = 0.5f * (l + r); break;
        }
        l *= lp->gain, r *= lp->gain;
        if (lp->nq) {
            double dl = l, dr = r;
            for (int k = 0; k < lp->nq; k++) dl = bq_run(&lp->q[k], 0, dl), dr = bq_run(&lp->q[k], 1, dr);
            l = (float)dl, r = (float)dr;
        }
        if (lp->gate_th > 0.0f) { /* opens in a moment, closes 100 ms after the input falls, over 80 ms */
            float a = fmaxf(fabsf(l), fabsf(r));
            lp->env = a > lp->env ? a : lp->env * 0.9995f;
            if (lp->env > lp->gate_th) lp->hold = hold;
            else if (lp->hold > 0) lp->hold--;
            float want = lp->hold > 0 ? 1.0f : 0.0f;
            lp->gate_g += (want - lp->gate_g) * (want > lp->gate_g ? gate_k : rel);
            l *= lp->gate_g, r *= lp->gate_g;
        }
        dst[i * 2] = l, dst[i * 2 + 1] = r;
        pk = fmaxf(pk, fmaxf(fabsf(l), fabsf(r)));
    }
    in_peak = pk;
    if (!v || !live_in[0]) in_frames += n; /* (once a block) */
    live_in[v] = dst;
}
void follow_name(int src, char *buf, int n)
{
    if (src <= FIN_OFF || src >= FIN_COUNT) snprintf(buf, n, "OFF");
    else if (src == FIN_MAIN) snprintf(buf, n, "MAIN IN");
    else snprintf(buf, n, "IN %d", src - FIN_CH + 1);
}

/* audio thread: the input followers' levels for this block, from voice A's input as staged (MAIN IN) or one channel
 * of the interface (raw: in_ch channels; without the multichannel path the stereo input's left or right), with the
 * input's gain. -54 dB and below is 0, -6 dB and above 1 */
static void follow_feed(const float *raw, int in_ch, int n)
{
    static float tmp[4096];
    for (int k = 0; k < FOLLOWERS; k++) {
        int src = in_set.follow[k];
        const float *x = NULL;
        float g = 1.0f;
        if (src == FIN_MAIN) x = live_in[0];
        else if (src >= FIN_CH && raw && src - FIN_CH < in_ch && uar_take(raw, in_ch, src - FIN_CH, 1, tmp, n))
            x = tmp, g = powf(10.0f, in_set.gain_db / 20.0f);
        double e = 0;
        if (x)
            for (int i = 0; i < 2 * n; i++) e += (double)x[i] * x[i];
        float db = x && e > 0 ? 10.0f * log10f((float)(e / (2 * n))) + 20.0f * log10f(g) : -120.0f;
        synth_set_follow(syn, k, (db + 54.0f) / 48.0f);
    }
}
/* the same input for both voices (MULTICHANNEL off, or both on the same channels): voice A's stage, heard by both */
void live_prepare(const float *in, int n)
{
    live_stage(0, in, n);
    live_in[1] = live_in[0];
}

/* audio thread: a block of the leading Brick's sound, taken once a block whether a voice hears it or not (so it
 * never piles up) */
static void link_prepare(int n)
{
    double pos;
    live_link = link_audio && bla_pull(0, bufL, n, &pos) ? bufL : NULL;
}

/* stream.c's reader for input:// and link://: this block's input or link sound, as the voice asks for it */
void live_read(int kind, float *out, int frames)
{
    const float *src = kind == STREAM_LIVE_LINK ? live_link : live_in[live_voice];
    if (src) memcpy(out, src, sizeof(float) * 2 * (size_t)frames);
    else memset(out, 0, sizeof(float) * 2 * (size_t)frames);
}

/* a voice's radio: its stream, or during a radio-scan switch an equal-power crossfade into the next station. A hop in
 * time (xf_state 4, see hop_request) waits for the 16th xf_at and begins its crossfade on that very frame. */
static void read_voice(int o, float *buf, int n)
{
    live_voice = o; /* (an INPUT station hears this voice's input) */
    stream_read(st[o], buf, n);
    int x = xf_state[o], from = 0;
    if (x == 4) {
        double spf = synth_steps_per_frame(syn), ahead = xf_at[o] - synth_position(syn);
        if (spf > 0 && ahead > 0) {
            double k = ceil(ahead / spf);
            if (k >= n) return;
            from = (int)k;
        }
        xf_state[o] = x = 2;
    }
    if (x < 2) return;
    if (from) memset(bufN, 0, sizeof(float) * 2 * (size_t)from);
    stream_read(st_next[o], bufN + 2 * from, n - from);
    if (x == 3) { memcpy(buf, bufN, sizeof(float) * n * 2); return; }
    float g = xf_pos[o], step = xf_step[o];
    for (int i = from; i < n; i++) {
        float a = cosf(g * (float)M_PI * 0.5f), b = sinf(g * (float)M_PI * 0.5f);
        buf[i * 2] = buf[i * 2] * a + bufN[i * 2] * b;
        buf[i * 2 + 1] = buf[i * 2 + 1] * a + bufN[i * 2 + 1] * b;
        g = g + step > 1 ? 1 : g + step;
    }
    xf_pos[o] = g;
    if (g >= 1) xf_state[o] = 3;
}

/* the dial's static over a voice's radio while it's off its station; never in RAW */
static void dial_over(int o, float *buf, int n)
{
    static Dial dial[2] = {{.rng = 2463534242u}, {.rng = 362436069u}};
    dial_process(&dial[o], buf, n, (float)audio_rate, synth_get_param(syn, P_DIAL), raw_on ? 0 : dial_off[o], dial_beat[o], raw_on);
}

float raw_w; /* audio thread: 0 the engine .. 1 RAW */

/* RAW: bufO becomes A * (1 - x) + B * x, the fader x eased over ~5 ms so a jump doesn't click. It lands exactly, so
 * a fader at either end passes that stream through untouched, and a linear fade never adds up past the louder
 * stream, so nothing can clip and nothing needs limiting. Going in and out of RAW crossfades with the engine's
 * output over 10 ms. Returns 1 when the whole buffer was RAW alone. */
static int raw_mix(int n, float *const *stem)
{
    static float x = -1;
    float w = raw_w, target = toward(raw_xf, raw_hand, 0, 1), want = raw_on ? 1.0f : 0.0f, pk[2] = {raw_peak[0], raw_peak[1]};
    float k = 1.0f - expf(-1.0f / (0.005f * audio_rate)), step = 1.0f / (0.01f * audio_rate);
    if (x < 0) x = target;
    int pure = w >= 1 && want >= 1;
    for (int i = 0; i < n; i++) {
        x += (target - x) * k;
        if (fabsf(target - x) < 1e-4f) x = target;
        w = w < want ? fminf(w + step, want) : fmaxf(w - step, want);
        for (int c = 0; c < 2; c++) {
            float a = bufA[i * 2 + c], b = bufB[i * 2 + c];
            pk[0] = fmaxf(pk[0], fabsf(a));
            pk[1] = fmaxf(pk[1], fabsf(b));
            bufO[i * 2 + c] = bufO[i * 2 + c] * (1 - w) + (a * (1 - x) + b * x) * w;
        }
        for (int k = 0; stem && k < 3; k++) /* RAW: the engine isn't heard, its stems neither */
            if (stem[k]) stem[k][i * 2] *= 1 - w, stem[k][i * 2 + 1] *= 1 - w;
    }
    raw_w = w;
    raw_peak[0] = pk[0];
    raw_peak[1] = pk[1];
    return pure;
}

/* Treat denormal floats as zero in the audio thread: decaying reverb/filter tails otherwise
 * fall into denormals, which are slow on many CPUs. */
static void enable_flush_to_zero(void)
{
#if defined(__aarch64__)
    unsigned long fpcr;
    __asm__ volatile("mrs %0, fpcr" : "=r"(fpcr));
    fpcr |= (1ul << 24); /* FZ */
    __asm__ volatile("msr fpcr, %0" : : "r"(fpcr));
#elif defined(__arm__)
    unsigned fpscr;
    __asm__ volatile("vmrs %0, fpscr" : "=r"(fpscr));
    fpscr |= (1u << 24); /* FZ */
    __asm__ volatile("vmsr fpscr, %0" : : "r"(fpscr));
#elif defined(__x86_64__) || defined(__SSE__)
    unsigned csr;
    __asm__ volatile("stmxcsr %0" : "=m"(csr));
    csr |= 0x8040; /* FTZ | DAZ */
    __asm__ volatile("ldmxcsr %0" : : "m"(csr));
#endif
}

/* Audio timing, for the event log and the stall watch: a callback that comes much later than its buffer lasts means
 * the sound dropped out (a pop). Written by the audio thread, read by the main thread. The load, dropouts and
 * gaps reported every 10 s come from the shared performance log (perflog.c). */
volatile unsigned aud_late, aud_calls;
static volatile int aud_rt = -1;          /* real-time priority: 1 granted, 0 refused or turned off */
int aud_rt_wanted = 1;             /* RS_RT=0 turns it off */
static volatile unsigned aud_epoch;       /* bumps each time the sound device is reopened */
static volatile double aud_first_ms;      /* when steady audio started, to count missing buffers */
static volatile float aud_buf_ms;
volatile float aud_recent_gap_ms;  /* longest gap since the main loop last looked (for the event log) */

uint64_t now_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000ULL + (uint64_t)(ts.tv_nsec / 1000);
}

double mono_ms(void) { return now_us() / 1000.0; }

static float bufG[2][4096], bufSt[3][4096]; /* each voice's input as routed; the stems (voice A, B, the morph) */

/* the synth's sound, `frames` of it, in blocks of up to 2048: into float (outf, brickio's path, straight to the
 * interface's own 24 or 32 bits) or 16-bit with dither (outs, SDL's). in: the input's stereo, or NULL (none).
 * mc: brickio's every-channel path (in is then ignored): the input routed to each voice, the stereo mix in outf as
 * well as on its channels, and the stems on theirs */
void make_sound(const float *in, float *outf, int16_t *outs, int frames, const McIo *mc)
{
    for (int done = 0; done < frames;) {
        int n = frames - done > 2048 ? 2048 : frames - done;
        float *stem[3] = {NULL, NULL, NULL};
        if (mc) {
            int same;
            unsigned has = rt_gather(&mc->pl, mc->in ? mc->in + (size_t)done * (size_t)mc->in_ch : NULL, mc->in_ch, n,
                                     bufG[0], bufG[1], &same);
            if (same) live_prepare(has & 1 ? bufG[0] : NULL, n);
            else live_stage(0, has & 1 ? bufG[0] : NULL, n), live_stage(1, has & 2 ? bufG[1] : NULL, n);
            follow_feed(mc->in ? mc->in + (size_t)done * (size_t)mc->in_ch : NULL, mc->in ? mc->in_ch : 0, n);
            for (int k = 0; k < 3; k++)
                if (mc->lanes & 1u << (RT_A + k)) stem[k] = bufSt[k];
        } else {
            live_prepare(in ? in + done * 2 : NULL, n);
            follow_feed(in ? in + done * 2 : NULL, in ? 2 : 0, n);
        }
        if (rec_wants_stems()) /* recording the stems: the synth makes them even where no output takes them */
            for (int k = 0; k < 3; k++)
                if (!stem[k]) stem[k] = bufSt[k];
        link_prepare(n);
        read_voice(0, bufA, n);
        read_voice(1, bufB, n);
        dial_over(0, bufA, n);
        dial_over(1, bufB, n);
        synth_set_stems(syn, stem[0], stem[1], stem[2]);
        synth_set_leave(syn, mc ? rt_lanes_leave(&mc->pl) : 0);
        synth_process(syn, bufA, bufB, bufO, n);
        int pure = (raw_on || raw_w > 0) && raw_mix(n, stem);
        rec_feed(bufO, stem[0], stem[1], stem[2], n); /* (nothing unless recording) */
        if (outf) {
            float *o = outf + done * 2;
            for (int i = 0; i < n * 2; i++) { /* full scale at most: the converter's, not a wrap */
                float v = bufO[i];
                o[i] = v > 1.0f ? 1.0f : v < -1.0f ? -1.0f : v;
            }
            if (mc) {
                const float *lane[RT_LANES] = {stem[0], stem[1], stem[2]};
                rt_scatter(&mc->pl, o, lane, n, mc->out + (size_t)done * (size_t)mc->out_ch, mc->out_ch);
            }
        } else if (pure) { /* RAW alone: straight to 16 bits, no dither */
            int16_t *out = outs + done * 2;
            for (int i = 0; i < n * 2; i++) {
                float v = bufO[i] * 32768.0f; /* the streams' own scale, so 16-bit samples come back as they were */
                out[i] = (int16_t)lrintf(v > 32767.0f ? 32767.0f : v < -32768.0f ? -32768.0f : v);
            }
        } else {
            int16_t *out = outs + done * 2;
            static unsigned dith = 22222;
            /* mono + clock: the clock side is pulses, not sound, so it goes out exactly, without dither */
            int clk_ch = (int)synth_get_param(syn, P_OUTPUT) == OUT_MONO_CLOCK ? !(int)synth_get_param(syn, P_CLK_SIDE) : -1;
            for (int i = 0; i < n * 2; i++) { /* to 16 bits with TPDF dither: quiet tails fade into noise, not grit */
                dith = dith * 1664525u + 1013904223u;
                float d = (i & 1) == clk_ch ? 0.0f : (float)(dith >> 16 & 0xff) - (float)(dith >> 24); /* -255 .. 255, triangular */
                float v = bufO[i] * 32767.0f + d * (1.0f / 256.0f);
                v = v > 32767.0f ? 32767.0f : v < -32768.0f ? -32768.0f : v;
                out[i] = (int16_t)lrintf(v);
            }
        }
        done += n;
    }
}

void audio_cb(void *ud, Uint8 *stream, int len)
{
    (void)ud;
    static __thread int ftz;
    if (!ftz) {
        enable_flush_to_zero();
        /* real-time priority, so a busy moment elsewhere (an SD card write, drawing) can't starve the sound;
         * MustardOS runs apps as root, and where it isn't allowed nothing changes */
        struct sched_param sp = {.sched_priority = 50};
        aud_rt = !aud_rt_wanted ? 0 : pthread_setschedparam(pthread_self(), SCHED_FIFO, &sp) == 0;
        ftz = 1;
    }
    static double last_start;
    uint64_t perf_t0 = perf_audio_begin(len / 4); /* the performance log's load and dropout counters */
    double t0 = perf_t0 / 1000.0, buf_ms = len / 4 * 1000.0 / audio_rate;
    aclock_request((uint64_t)(t0 * 1000.0), len / 4);
    aud_buf_ms = (float)buf_ms;
    if (aud_calls == 20) aud_first_ms = t0;
    if (last_start > 0 && aud_calls > 20) { /* skip start-up */
        float gap = (float)(t0 - last_start);
        if (gap > buf_ms * 2.0) aud_late++; /* longer than two buffers: the driver's cushion is nearly gone */
        if (gap > aud_recent_gap_ms) aud_recent_gap_ms = gap;
    }
    last_start = t0;
    aud_calls++;
    make_sound(NULL, NULL, (int16_t *)stream, len / 4, NULL);
    aclock_made(len / 4, synth_position(syn), synth_steps_per_frame(syn)); /* where the music is, for Wi-Fi sync */
    perf_audio_output((const int16_t *)stream, len / 4); /* JUMP: a click made here */
    ringleds_audio((const int16_t *)stream, len / 4);   /* the Brick Pro's top bar meter */
    perf_audio_end(perf_t0);
}

/* brickio's audio thread (real time, on a core of its own): every channel of the input and the output in one call
 * (process_mc), float at audio_rate. The routing is this callback's copy of the main thread's table (route_box: no
 * waiting); in_ch / out_ch are read each call, as a hot-plug changes them. The synth is made holding dev_mx, so the
 * main thread's audio_lock holds it off */
void bio_process_mc(const float *in, int in_ch, float *out, int out_ch, int frames, int have_input, void *ud)
{
    (void)ud;
    static __thread int ftz;
    if (!ftz) enable_flush_to_zero(), ftz = 1;
    static int16_t s16[8192 * 2]; /* the same sound in 16 bits, for the click check and the Brick Pro's meter */
    static float mix[8192 * 2];   /* the stereo mix */
    if (frames > 8192) frames = 8192;
    McIo io = {have_input && in_ch > 0 ? in : NULL, in_ch, out, out_ch};
    static UarFollow fol;
    float g0, g1;
    uar_follow(&fol, &route_box, frames, audio_rate, &g0, &g1);
    uar_resolve(&io.pl, &fol.cur, RT_LANES, NULL, io.in ? in_ch : 0, out_ch,
                atomic_load_explicit(&rt_in_pair, memory_order_relaxed), atomic_load_explicit(&rt_out_pair, memory_order_relaxed));
    io.lanes = rt_lanes_live(&io.pl);
    uint64_t perf_t0 = perf_audio_begin(frames);
    aclock_request(perf_t0, frames);
    aud_calls++;
    pthread_mutex_lock(&dev_mx);
    make_sound(NULL, mix, NULL, frames, &io);
    aclock_made(frames, synth_position(syn), synth_steps_per_frame(syn));
    pthread_mutex_unlock(&dev_mx);
    int n = frames;
    if (g0 < 1.f || g1 < 1.f) /* a change of routing: out over 10 ms, changed while silent, back in over 10 ms */
        for (int i = 0; i < n; i++) {
            float g = g0 + (g1 - g0) * (float)i / (float)n;
            for (int c = 0; c < out_ch; c++) out[i * out_ch + c] *= g;
        }
    for (int i = 0; i < n * 2; i++) s16[i] = (int16_t)lrintf(mix[i] * 32767.0f);
    perf_audio_gain(g0, g1, n); /* (a routing change is hidden by the dip: not a click) */
    perf_audio_output(s16, n);
    ringleds_audio(s16, n);
    perf_audio_end(perf_t0);
}

/* main thread, each frame (bio_tick) and before the first callback: the pop-up's pairs, for the audio thread's plan */
void route_update(void)
{
    static int published, calls;
    if (!published) uar_box_publish(&route_box, &routing), published = 1;
    int ip = 0, op = 0;
    if (use_bio && calls++) { /* (the first, before ua_start: 1-2) */
        UaStatus a;
        ua_status(&a);
        ip = a.in_pair, op = a.out_pair;
    }
    atomic_store_explicit(&rt_in_pair, ip, memory_order_relaxed);
    atomic_store_explicit(&rt_out_pair, op, memory_order_relaxed);
}
static void routing_path(char *b, int n)
{
    snprintf(b, (size_t)n, "%s", settings_path);
    char *sl = strrchr(b, '/');
    snprintf(sl ? sl + 1 : b, (size_t)(n - (sl ? sl + 1 - b : 0)), "routing.txt");
}
static void rt_changed(void *ud)
{
    (void)ud;
    char path[PATH_MAX + 16];
    uar_box_publish(&route_box, &routing);
    routing_path(path, sizeof path);
    uar_save(&rpage, path);
    char a[16], b[16];
    snprintf(a, sizeof a, "%s", uar_in_name(routing.l[RT_A].in)), snprintf(b, sizeof b, "%s", uar_in_name(routing.l[RT_B].in));
    perf_log("AUDIO", "routing %s: A %s > %s, B %s > %s, morph > %s", uar_page_preset_name(&rpage), a,
             uar_out_name(routing.l[RT_A].out), b, uar_out_name(routing.l[RT_B].out), uar_out_name(routing.l[RT_X].out));
}
static void rt_channels(UarChannels *c, void *ud)
{
    (void)ud;
    memset(c, 0, sizeof *c);
    if (!use_bio) return;
    UaStatus a;
    ua_status(&a);
    c->in_ch = a.in_name[0] ? a.in_ch : 0, c->out_ch = a.out_ch, c->in_pair = a.in_pair, c->out_pair = a.out_pair;
}
/* routing.txt, or settings.cfg's MULTICHANNEL as it was before the page */
void routing_load(void)
{
    char path[PATH_MAX + 16];
    routing_path(path, sizeof path);
    rt_default(&routing);
    if (!uar_load(&rpage, path)) rt_legacy(&routing, lg_mc, lg_in), uar_page_fix(&rpage);
    uar_box_publish(&route_box, &routing);
}

/* ------------------------------------------------------------------ event log
 * What the player does (button presses with the screen they were on, settings as they settle, stations starting
 * and failing) and every late audio buffer, each with a time stamp, so a dropout can be matched to the action that
 * caused it. Kept in memory and written to log.txt in one go every 10 s and on quit: no SD card write per press. */
static char ev_buf[32 * 1024];
static int ev_len;
uint64_t ev_t0; /* perf_now_us() at start: the same clock as the performance log's lines */

void ev_flush(void)
{
    if (!ev_len) return;
    fwrite(ev_buf, 1, (size_t)ev_len, stderr);
    fflush(stderr);
    ev_len = 0;
}

void ev(const char *fmt, ...)
{
    if (ev_len > (int)sizeof ev_buf - 256) ev_flush(); /* full: rare, only during a long burst */
    double t = (perf_now_us() - ev_t0) / 1e6;
    ev_len += snprintf(ev_buf + ev_len, sizeof ev_buf - ev_len, "%9.3f ", t);
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(ev_buf + ev_len, sizeof ev_buf - ev_len, fmt, ap);
    va_end(ap);
    if (n > 0) ev_len += n < (int)sizeof ev_buf - ev_len ? n : (int)sizeof ev_buf - ev_len - 1;
    if (ev_len < (int)sizeof ev_buf - 1) ev_buf[ev_len++] = '\n';
}

/* Every 10 s (every second with RS_LOG=2), the shared performance log's STAT line about the time since the last:
 * the audio callback's load against the time a buffer lasts, dropouts (the sound card went without), the longest
 * wait between buffers, the screen's frame rate and time, and the processor's clock, temperature and cores; HINT
 * lines when something should change. The event log is written out first, so the lines stay in time order. */
void audio_report(Uint32 now)
{
    static int said_rt = -1;
    if (aud_rt >= 0 && aud_rt != said_rt) {
        said_rt = aud_rt;
        perf_audio_rt(aud_rt);
        if (!aud_rt) perf_log("AUDIO", "real-time priority %s", aud_rt_wanted ? "refused" : "off (RS_RT=0)");
    }
    perf_tick(); /* writes the event log out first (perf_before_stat) */
    static Uint32 last_flush;
    if (perf_level() == PERF_OFF && now - last_flush >= 10000) { /* no STAT lines: the events on their own */
        last_flush = now;
        ev_flush();
    }
}

/* ================================================================== periodic logic */

/* ------------------------------------------------------------------ the sound device
 * The speaker and headphones, or a USB sound card or DAC while one is plugged in (RS_AUDIO=internal keeps to the
 * speaker; RS_AUDIO=<part of a name> picks a device, see log.txt). The synth always makes 16-bit stereo at
 * audio_rate; SDL converts for a device that wants something else. */

static int is_usb_name(const char *n)
{
    return n && (strcasestr(n, "usb") || strcasestr(n, "uac") || strcasestr(n, "dac"));
}

const char *pick_output(void)
{
    const char *want = getenv("RS_AUDIO");
    if (want && !strcasecmp(want, "internal")) return NULL;
    int n = SDL_GetNumAudioDevices(0);
    for (int i = 0; i < n; i++) {
        const char *name = SDL_GetAudioDeviceName(i, 0);
        if (!name) continue;
        if (want && *want && strcasecmp(want, "auto") ? strcasestr(name, want) != NULL : is_usb_name(name)) return name;
    }
    return NULL;
}

/* (re)open the output and start it; NULL is the system's own */
int audio_open(const char *name)
{
    char keep[128];
    snprintf(keep, sizeof keep, "%s", name ? name : ""); /* the name may belong to SDL's list, which reopening changes */
    name = *keep ? keep : NULL;
    pthread_mutex_lock(&dev_mx);
    if (adev) {
        SDL_CloseAudioDevice(adev);
        adev = 0;
    }
    aud_calls = 0;
    aud_first_ms = 0;
    aud_epoch++;
    /* the driver holds about a buffer before it's heard; RS_SYNC_LATENCY (frames) lines this unit up with other
     * apps by ear if needed. Each device starts the audio clock afresh. */
    aclock_init(audio_rate, audio_latency >= 0 ? audio_latency : audio_buffer);
    SDL_AudioSpec want, have;
    memset(&want, 0, sizeof want);
    want.freq = audio_rate;
    want.format = AUDIO_S16SYS;
    want.channels = 2;
    want.samples = (Uint16)audio_buffer;
    want.callback = audio_cb;
    adev = SDL_OpenAudioDevice(name, 0, &want, &have, 0);
    if (!adev && name) {
        fprintf(stderr, "audio: could not open %s (%s), using the speaker\n", name, SDL_GetError());
        name = NULL;
        adev = SDL_OpenAudioDevice(NULL, 0, &want, &have, 0);
    }
    audio_open_ok = adev != 0;
    if (adev) {
        snprintf(adev_name, sizeof adev_name, "%s", name ? name : "");
        perf_audio_open(audio_rate, have.samples, name);
        /* which way the sound goes (on MustardOS: PipeWire, or ALSA through PipeWire's plugin), and what the
         * device took */
        perf_log("AUDIO", "SDL %s driver: %d Hz, %d channels, format 0x%x, %d frames a buffer", SDL_GetCurrentAudioDriver(),
                 have.freq, (int)have.channels, (unsigned)have.format, (int)have.samples);
        SDL_PauseAudioDevice(adev, 0);
    } else
        fprintf(stderr, "audio: %s\n", SDL_GetError());
    pthread_mutex_unlock(&dev_mx);
    return audio_open_ok;
}

/* a USB device came or went: follow it (unless RS_AUDIO names one) */
void audio_hotplug(void)
{
    const char *want = getenv("RS_AUDIO");
    if (want && *want && strcasecmp(want, "auto")) return;
    const char *name = pick_output();
    if (audio_open_ok && !strcmp(name ? name : "", adev_name)) return;
    ev("audio device change: %s", name ? name : "speaker / headphones");
    audio_open(name);
    toast("audio: %.40s", name ? name : "speaker / headphones");
}

/* A sound driver can get stuck feeding the hardware at half speed after a hiccup, and stay that way (heard as
 * constant dropouts) until the device is reopened; the Miyoo's did. Every 2 s, if the audio has fallen clearly
 * behind real time, close and reopen it: a moment's silence instead of dropouts for the rest of the session. */
static void reopen_audio(void)
{
    char name[128];
    snprintf(name, sizeof name, "%s", adev_name);
    if (!audio_open(*name ? name : NULL)) ev("  could not reopen the sound device: %s", SDL_GetError());
}

void audio_watch(Uint32 now)
{
    static Uint32 last_check, last_reopen;
    static double last_missing = -1;
    static unsigned last_epoch;
    if (use_bio || !audio_open_ok || now - last_check < 2000) return; /* brickio has a watchdog of its own */
    last_check = now;
    if (aud_epoch != last_epoch) { last_epoch = aud_epoch; last_missing = -1; }
    if (aud_first_ms <= 0 || aud_buf_ms <= 0) return;
    double missing = (mono_ms() - aud_first_ms) / aud_buf_ms - (aud_calls - 20);
    if (last_missing >= 0 && missing - last_missing >= 8 && (!last_reopen || now - last_reopen > 10000)) {
        ev("AUDIO STALLED: %.0f buffers missing in 2 s, reopening the sound device", missing - last_missing);
        reopen_audio();
        last_reopen = now;
        ev("  sound device reopened");
        return;
    }
    last_missing = missing;
}

/* ------------------------------------------------------------------ brickio's devices (the default path)
 * usbaudio opens them (USB first, DIRECT, DUPLEX on one interface), follows hot-plugging, reopens one that stops and
 * grows an AUTO buffer that keeps running dry; this side tells the log, the audio clock and the MIDI clock what it
 * opened, and shows its notes. */
static float bio_lat_ms = -1;

void bio_opened(int frames, const char *device)
{
    perf_audio_open(audio_rate, frames, is_usb_name(device) ? device : NULL);
}

/* the sound's real delay to the speaker, for the audio clock (Wi-Fi sync, the MIDI clock out, the link): brickio's
 * figure for what is open, measured on the direct path; RS_SYNC_LATENCY (frames) sets it by hand */
void bio_latency(void)
{
    UaStatus a;
    ua_status(&a);
    /* the synth's sound to the ear: the output's buffering (the input's cushion is the live feed's own delay, not the
     * clock's); DUPLEX measures what it holds. Re-timed only on a real change (a new device or buffer), not the
     * cushion's wander */
    float ms = a.duplex ? a.latency_ms : a.latency_ms - (float)a.cushion * 1000.f / (float)(a.rate > 0 ? a.rate : 48000);
    if (ms < 0.f) ms = 0.f;
    if (fabsf(ms - bio_lat_ms) < 3.f) return;
    int first = bio_lat_ms < 0.f;
    bio_lat_ms = ms;
    int lat = audio_latency >= 0 ? audio_latency : (int)(ms * audio_rate / 1000.f);
    /* the audio clock starts once, as the sound first opens; a later figure is taken gradually. Starting it over each
     * time left what is timed by it (the clock out, Wi-Fi sync) following the callbacks' raw jitter for seconds */
    if (first) {
        audio_lock();
        aclock_init(audio_rate, lat);
        audio_unlock();
    } else
        aclock_set_latency(lat);
    clock_latency((float)lat / audio_rate);
    perf_log("AUDIO", "latency %.1f ms (%s): the clock out, the link and Wi-Fi sync timed to it", ms,
             a.duplex ? "measured, direct" : "the output's buffers");
}

/* each frame: brickio's watchdog, hot-plug and buffer; its notes as toasts; a latency test's result; the input coming
 * and going */
void bio_tick(void)
{
    char nb[160];
    int notes = ua_tick();
    for (int b = 1; b <= UA_NOTE_LAST; b <<= 1) /* every note, CLOCK (0.7.2) and later ones too */
        if ((notes & b) && ua_note_text(b, nb, sizeof nb)) { toast("%s", nb); ev("%s", nb); }
    bio_latency();
    route_update();
    UaStatus a;
    ua_status(&a);
    static char was_in[128] = "?";
    if (strcmp(was_in, a.in_name)) {
        if (a.in_name[0]) perf_log("AUDIO", "live input: %s, %d ch (pair %d)%s", a.in_name, a.in_ch, a.in_pair + 1, a.duplex ? ", DUPLEX" : "");
        else if (strcmp(was_in, "?")) perf_log("AUDIO", "live input: none");
        if (strcmp(was_in, "?")) toast("input: %.40s", a.in_name[0] ? a.in_name : "none");
        snprintf(was_in, sizeof was_in, "%s", a.in_name);
    }
    static int lt_was;
    float ms = 0.f;
    int lt = ua_latency_result(&ms);
    if (lt_was == 1 && lt != 1) {
        /* brickio logs the result (LATENCY, or an ISSUE) */
        if (lt == 2) toast("round trip %.1f ms", ms);
        else toast("latency test: nothing came back (a cable from the output to the input?)");
    }
    lt_was = lt;
}

/* audio.txt, brickio's choices (the devices, channel pairs, the buffer for each interface): on a first start the
 * buffer is 1024 frames, as RadioScan has always run (a stream player wants the room); the AUDIO page sets it lower
 * (or AUTO) for playing the live input with less delay */
void bio_settings(char *path, size_t n)
{
    const char *at = getenv("RS_AUDIO_TXT");
    snprintf(path, n, "%s", at && *at ? at : "");
    if (!*path) snprintf(path, n, "%s/audio.txt", app_dir);
    if (access(path, F_OK) == 0) return;
    FILE *f = fopen(path, "w");
    if (f) {
        fputs("buffer=1024\n", f);
        fclose(f);
    }
}

