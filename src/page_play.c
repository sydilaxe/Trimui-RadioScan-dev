/* page_play.c: the PLAY screen (the voices, the rhythm rings, the centre, the five stages) and RAW. */
#include "app.h"

/* ================================================================== shared widgets */

Uint32 osc_col(int o) { return o ? C_AMBER : C_LEAF; }
int voice_muted(int o) { return (int)synth_get_param(syn, P_A_MUTE + o * OSC_STRIDE); }

void osc_status_line(int o, char *buf, int n)
{
    char status[160], title[256];
    stream_status(st[o], status, sizeof status);
    stream_title(st[o], title, sizeof title);
    if (stream_state(st[o]) == ST_PLAYING && title[0]) snprintf(buf, n, "%s", title);
    else snprintf(buf, n, "%s", status);
}

const char *osc_station_name(int o)
{
    int idx = station_param(o);
    int t = ui.tuned[o];
    if (t >= 0 && t != idx && t < stations.count) { /* radio scan has moved away from the voice's own station */
        static char away[2][100];
        snprintf(away[o], sizeof away[o], "~%s", stations.items[t].name);
        return away[o];
    }
    if (ui.tuned[o] == -1 && stream_state(st[o]) != ST_IDLE) return "(trying a scan result)";
    if (idx >= 0 && idx < stations.count) return stations.items[idx].name;
    return "no station";
}

Uint32 state_col(int o)
{
    switch (stream_state(st[o])) {
    case ST_PLAYING: return C_LEAF;
    case ST_ERROR: return C_RUST;
    case ST_IDLE: return C_PANEL2;
    default: return C_AMBER;
    }
}

void draw_toast(void)
{
    if (!ui.toast[0] || SDL_GetTicks() > ui.toast_until) return;
    int w = (int)strlen(ui.toast) * FONT_W + 32;
    if (w > 620) w = 620;
    int x = 320 - w / 2;
    disc(x + 15, 420, 15, C_TEXT);
    disc(x + w - 15, 420, 15, C_TEXT);
    fill(x + 15, 405, w - 30, 31, C_TEXT);
    text(x + 16, 411, ui.toast, C_BG, 58);
}

void draw_beat(int x, int y)
{
    float ph = synth_beat_phase(syn);
    char b[24];
    if (synth_running(syn)) {
        disc(x, y + 8, 6, ph < 0.15f ? C_TEXT : C_PANEL2);
        snprintf(b, sizeof b, "%.0f bpm", synth_get_param(syn, P_BPM));
    } else { /* stopped: a square, as on a transport */
        fill(x - 5, y + 3, 11, 11, C_RUST);
        snprintf(b, sizeof b, synth_fade_level(syn) > 0 ? "stopping" : "stopped"); /* fading out */
    }
    text(x + 14, y, b, synth_running(syn) ? C_DIM : C_RUST, 0);
    if (sc_mode() != SYNC_OFF) { /* Wi-Fi sync: ring = searching, filled = linked */
        const SyncStatus *ss = sync_status();
        const char *t = ss->leading ? "lead" : ss->following ? "follow" : "sync";
        int linked = ss->leading || ss->following;
        int w = (int)strlen(t) * FONT_W;
        int bx = x - w - 26;
        if (linked) disc(bx, y + 8, 5, C_WATER);
        else circle(bx, y + 8, 5, C_PANEL2);
        text(bx + 10, y, t, linked ? C_WATER : C_OFF, 0);
    }
}

/* voice sense as five dots: river-blue for speech, leaf for music */
static void draw_voice_dots(int cx, int y, int o)
{
    float sp = synth_speechness(syn, o);
    int vs = synth_voice_state(syn, o);
    int lit = (int)(sp * 5 + 0.5f);
    for (int i = 0; i < 5; i++) {
        int x = cx - 32 + i * 16;
        if (vs == VS_SILENT) circle(x, y, 4, C_PANEL2);
        else if (i < lit) disc(x, y, 4, C_WATER);
        else disc(x, y, 4, C_PANEL2);
    }
}

/* ================================================================== PLAY screen */

/* Abstract sound forms. Each tap of the signal chain drives a "bloom": its core swells with loudness,
 * brightness sets how many petals it has (3, 5, 8, 13, 21) and how fast it turns, a spiky signal gives
 * sharp petals, and sudden attacks send out ripples. No waveform is drawn literally. */
typedef struct { float r, a; } Ripple;
typedef struct {
    float level, peak_env, slow;
    float bright, rough, spin;
    Ripple rip[5];
} Bloom;
static Bloom blooms[TAP_COUNT];

static void bloom_update(int tap, float dir)
{
    float rms, br, cr;
    synth_tap_features(syn, tap, &rms, &br, &cr);
    Bloom *b = &blooms[tap];
    b->peak_env = rms > b->peak_env ? rms : b->peak_env * 0.985f;
    float lv = rms / (b->peak_env > 0.003f ? b->peak_env : 0.003f);
    if (rms < 0.0006f) lv *= rms / 0.0006f; /* true silence stays still */
    b->level += (lv - b->level) * 0.35f;
    b->bright += (br - b->bright) * 0.08f;
    float rough = (cr - 1.3f) / 2.5f;
    rough = rough < 0 ? 0 : rough > 1 ? 1 : rough;
    b->rough += (rough - b->rough) * 0.15f;
    b->spin += (0.004f + b->bright * 0.025f) * dir;
    if (rms > b->slow * 1.6f && rms > 0.002f) /* an attack: release a ripple */
        for (int i = 0; i < 5; i++)
            if (b->rip[i].a < 0.05f) { b->rip[i].r = 0; b->rip[i].a = 1; break; }
    b->slow += (rms - b->slow) * 0.05f;
    for (int i = 0; i < 5; i++) {
        b->rip[i].r += 0.05f;
        b->rip[i].a *= 0.88f;
    }
}

void update_blooms(void)
{
    for (int t = 0; t < TAP_COUNT; t++) bloom_update(t, (t & 1) ? -1.0f : 1.0f);
}

/* a bloom in the band rin..rout; ripples travel out to rmax. fold > 0 shapes the petals through the
 * folder, so folding is seen as petals bending and splitting. */
void draw_bloom(int cx, int cy, float rin, float rout, float rmax, int tap, Uint32 col, float fold)
{
    static const int fib[5] = {3, 5, 8, 13, 21};
    const Bloom *b = &blooms[tap];
    for (int i = 0; i < 5; i++)
        if (b->rip[i].a > 0.05f) circle(cx, cy, (int)(rin + (rmax - rin) * b->rip[i].r), mix_col(C_BG, col, b->rip[i].a * 0.6f));
    float bn = b->bright / 1.1f;
    bn = bn < 0 ? 0 : bn > 1 ? 1 : bn;
    float fi = bn * (rout - rin > 30 ? 4.0f : 3.0f);
    int k0i = (int)fi, k1i = k0i + 1 > 4 ? 4 : k0i + 1;
    float w = fi - k0i;
    float lv = b->level > 1 ? 1 : b->level;
    float rc = rin + (rout - rin) * (0.12f + 0.38f * lv);
    float amp = (rout - rin) * (0.22f + 0.45f * b->rough) * (0.25f + 0.75f * lv);
    float sharp = 1.0f + b->rough * 3.0f;
    int x0 = 0, y0 = 0;
    const int N = 120;
    for (int i = 0; i <= N; i++) {
        float th = (float)(i % N) / N * 2.0f * (float)M_PI, g = 0;
        for (int pass = 0; pass < 2; pass++) {
            float k = (float)fib[pass ? k1i : k0i];
            float u = sinf(k * th + b->spin), gv;
            if (fold > 0.01f) gv = 0.5f + 0.5f * synth_fold_preview(u * 0.8f, fold);
            else gv = powf(0.5f + 0.5f * u, sharp);
            g += pass ? w * gv : (1 - w) * gv;
        }
        int x, y;
        polar(cx, cy, rc + amp * g, (float)(i % N) / N, &x, &y);
        if (i) line(x0, y0, x, y, col);
        x0 = x;
        y0 = y;
    }
}

/* ------------------------------------------------------------------ spectrum backdrop */

#define FFT_N 1024
#define SPEC_BANDS 64

static void fft(float *re, float *im, int n) /* in-place radix-2 */
{
    for (int i = 1, j = 0; i < n; i++) {
        int bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) { float t = re[i]; re[i] = re[j]; re[j] = t; t = im[i]; im[i] = im[j]; im[j] = t; }
    }
    for (int len = 2; len <= n; len <<= 1) {
        float ang = -2.0f * (float)M_PI / len, wr = cosf(ang), wi = sinf(ang);
        for (int i = 0; i < n; i += len) {
            float cr = 1, ci = 0;
            for (int k = 0; k < len / 2; k++) {
                float ur = re[i + k], ui = im[i + k];
                float vr = re[i + k + len / 2] * cr - im[i + k + len / 2] * ci;
                float vi = re[i + k + len / 2] * ci + im[i + k + len / 2] * cr;
                re[i + k] = ur + vr; im[i + k] = ui + vi;
                re[i + k + len / 2] = ur - vr; im[i + k + len / 2] = ui - vi;
                float t = cr * wr - ci * wi;
                ci = cr * wi + ci * wr;
                cr = t;
            }
        }
    }
}

/* band powers (log-spaced 50 Hz .. 16 kHz) of a tap */
static void tap_bands(int tap, float *bands)
{
    static float re[FFT_N], im[FFT_N], win[FFT_N];
    if (win[1] == 0)
        for (int i = 0; i < FFT_N; i++) win[i] = 0.5f - 0.5f * cosf(2.0f * (float)M_PI * i / (FFT_N - 1));
    synth_tap_read(syn, tap, re, FFT_N);
    for (int i = 0; i < FFT_N; i++) { re[i] *= win[i]; im[i] = 0; }
    fft(re, im, FFT_N);
    static int edge[SPEC_BANDS + 1];
    if (!edge[SPEC_BANDS]) { /* FFT bins at the band edges, computed once */
        float hz_per_bin = (float)audio_rate / FFT_N;
        for (int b = 0; b <= SPEC_BANDS; b++) {
            int k = (int)(50.0f * powf(320.0f, (float)b / SPEC_BANDS) / hz_per_bin);
            if (b && k <= edge[b - 1]) k = edge[b - 1] + 1;
            edge[b] = k > FFT_N / 2 ? FFT_N / 2 : k;
        }
    }
    for (int b = 0; b < SPEC_BANDS; b++) {
        int k0 = edge[b], k1 = edge[b + 1] > k0 ? edge[b + 1] : k0 + 1;
        float pw = 0;
        for (int k = k0; k < k1; k++) pw += re[k] * re[k] + im[k] * im[k];
        bands[b] = pw / (k1 - k0);
    }
}

/* Soft spectrum of the overall sound behind the circles, mirrored around the middle of the screen. Its colour runs
 * with frequency, from indigo bass through rose mids to sky-blue highs: hues away from the voices' green and amber,
 * so it reads as the whole mix rather than either voice. */
static Uint32 spectrum_col(float t) /* t: 0 lowest band .. 1 highest */
{
    static const Uint32 stops[3] = {RGB(118, 92, 214), RGB(206, 102, 168), RGB(118, 192, 232)};
    return t < 0.5f ? mix_col(stops[0], stops[1], t * 2) : mix_col(stops[1], stops[2], t * 2 - 1);
}

static void draw_spectrum(void)
{
    static float height[SPEC_BANDS];
    float out[SPEC_BANDS];
    tap_bands(TAP_OUT, out);
    float w = (float)SCREEN_W / SPEC_BANDS;
    for (int i = 0; i < SPEC_BANDS; i++) {
        float db = 10.0f * log10f(out[i] + 1e-12f);       /* about -110 .. +30 */
        float h = (db + 60.0f) / 80.0f;
        h = h < 0 ? 0 : h > 1 ? 1 : h;
        height[i] = h > height[i] ? h : height[i] * 0.9f; /* rises fast, falls gently */
        int hp = (int)(height[i] * 130);
        if (hp < 1) continue;
        Uint32 col = mix_col(C_BG, spectrum_col((float)i / (SPEC_BANDS - 1)), 0.10f + 0.18f * height[i]); /* a quiet backdrop */
        int x = (int)(i * w);
        fill(x + 1, 240 - hp, (int)w - 2, hp * 2, col);
    }
}

/* centred text with a dark outline 2 px wide, so it reads over a busy waveform. The outline is each glyph grown
 * by 2 px in every direction, drawn in one pass, then the text goes on top. */
static void text_halo(int cx, int y, const char *s, Uint32 col)
{
    Uint32 m = map_col(C_PANEL);
    int x = cx - (int)strlen(s) * FONT_W / 2;
    for (const char *c = s; *c; c++, x += FONT_W) {
        unsigned char ch = (unsigned char)*c;
        if (ch < FONT_FIRST || ch > FONT_LAST) ch = '?';
        const uint16_t *g = font_bits[ch - FONT_FIRST];
        for (int r = -2; r < FONT_H + 2; r++) {
            uint32_t rows = 0; /* the glyph rows within 2 of this one, shifted so column -2 is bit 19 */
            for (int rr = r - 2; rr <= r + 2; rr++)
                if (rr >= 0 && rr < FONT_H) rows |= (uint32_t)g[rr] << 2;
            uint32_t d = rows | rows << 1 | rows << 2 | rows >> 1 | rows >> 2;
            for (int k = -2; k < FONT_W + 2; k++)
                if (d & (1u << (17 - k))) pset(x + k, y + r, m);
        }
    }
    text_center(cx, y, s, col, 0);
}

/* PLAY layout: two voices with the cross stage between them, each wearing its rhythm as a ring of steps */
#define VOICE_Y 118
#define VOICE_R 80
#define VOICE_AX 108
#define VOICE_BX 532
#define CENTRE_R 68
#define STUT_Y 256          /* the stutter rings, under the voices */
#define STUT_R 30

const char *seq_name(int q)
{
    static const char *const names[SEQ_COUNT] = {"A", "B", "cross", "A stutter", "B stutter", "cross stutter"};
    return names[q];
}
static Uint32 seq_col(int q) { return SEQ_VOICE(q) == SEQ_X ? C_TEXT : osc_col(SEQ_VOICE(q)); }

/* a rhythm's steps around a circle: pulses lit (with a dark edge so they read over a waveform), a white ring on the
 * current step. big: the gate rings around the voices; otherwise the small stutter rings. */
static void draw_steps(int q, int cx, int cy, float r, int big)
{
    const float *p = synth_params(syn);
    int on = (int)p[SEQ_PARAM(q, 0)], steps = (int)p[SEQ_PARAM(q, 1)];
    Uint32 cc = on ? seq_col(q) : mix_col(C_PANEL2, seq_col(q), 0.3f);
    int cur = synth_seq_step(syn, q);
    float fl = synth_seq_flash(syn, q);
    for (int i = 0; i < steps; i++) {
        int dx, dy;
        polar(cx, cy, r, (float)i / steps, &dx, &dy);
        int now = i == cur && on;
        Uint32 dot = now ? mix_col(cc, C_TEXT, fl) : cc;
        if (!synth_hit(syn, q, i)) {
            if (big) disc(dx, dy, 4, C_BG);
            disc(dx, dy, big ? 2 : 1, mix_col(C_PANEL2, C_DIM, big ? 0.5f : 0.4f));
        } else if (big) {
            int rr = now ? 6 + (int)(fl * 3) : 6;
            disc(dx, dy, rr + 2, C_BG);
            disc(dx, dy, rr, dot);
        } else {
            disc(dx, dy, 5, C_BG);
            disc(dx, dy, now ? 4 + (int)(fl * 2) : 3, dot);
        }
        if (now && big) { circle(dx, dy, 9, C_TEXT); circle(dx, dy, 10, C_TEXT); }
        else if (now) circle(dx, dy, 6, C_TEXT);
    }
}

/* a stutter rhythm, drawn geometrically: its pulses joined into a polygon, which lights up when a step ratchets */
static void draw_stut_ring(int o, int cx, int cy, int r) /* o: voice 0, 1 or SEQ_X */
{
    const float *p = synth_params(syn);
    int q = SEQ_SA + o;
    Uint32 col = seq_col(q);
    int on = (int)p[SEQ_PARAM(q, 0)], steps = (int)p[SEQ_PARAM(q, 1)];
    float fl = on ? synth_seq_flash(syn, q) : 0;
    disc(cx, cy, r + 6, C_PANEL);
    if (ui.cell == q && ui.stage < 0) { circle(cx, cy, r + 10, col); circle(cx, cy, r + 11, col); }
    int px_[16], py_[16], k = 0;
    for (int i = 0; i < steps; i++)
        if (synth_hit(syn, q, i)) polar(cx, cy, r, (float)i / steps, &px_[k], &py_[k]), k++;
    Uint32 lc = mix_col(on ? mix_col(C_PANEL2, col, 0.55f) : C_PANEL2, C_TEXT, fl);
    if (k == 1) line(cx, cy, px_[0], py_[0], lc);
    for (int i = 0; k > 1 && i < k; i++) {
        line(px_[i], py_[i], px_[(i + 1) % k], py_[(i + 1) % k], lc);
        if (fl > 0.05f) line(px_[i] + 1, py_[i], px_[(i + 1) % k] + 1, py_[(i + 1) % k], lc); /* a flash thickens it */
    }
    draw_steps(q, cx, cy, r, 0);
    char t[8], mode[16] = "stutter";
    if (on) {
        snprintf(t, sizeof t, "x%d", (int)p[RHYTHM_P(o, STUT_RATCHET)]);
        int id = RHYTHM_P(o, STUT_MODE); /* its mode's name, in lower case */
        snprintf(mode, sizeof mode, "%s", param_info[id].choices[(int)p[id]]);
        for (char *c = mode; *c; c++) *c = (char)tolower((unsigned char)*c);
    } else {
        snprintf(t, sizeof t, "off");
    }
    int lx = o == 1 ? cx - r - 44 : cx + r + 44; /* beside the ring, so the shape stays clear */
    text_halo(lx, cy - 18, mode, on ? C_DIM : C_OFF);
    text_halo(lx, cy, t, on ? (fl > 0.3f ? C_TEXT : C_DIM) : C_OFF);
}

/* a gate rhythm, hi5 style, as a ring of steps (outlined when selected) */
static void draw_seq_ring(int q, int cx, int cy, float r)
{
    if (ui.cell == q && ui.stage < 0) { circle(cx, cy, (int)r + 9, seq_col(q)); circle(cx, cy, (int)r + 10, seq_col(q)); }
    draw_steps(q, cx, cy, r, 1);
}

static void seq_label(int q, char *t, int n)
{
    const float *p = synth_params(syn);
    if ((int)p[SEQ_PARAM(q, 0)]) snprintf(t, n, "%d/%d", synth_hits(syn, q), (int)p[SEQ_PARAM(q, 1)]);
    else snprintf(t, n, "open");
}

static void seq_rate_label(int q, char *t, int n) { param_format_ctx(SEQ_SHAPE(q, RATE), synth_params(syn), t, n); }

/* A waveform wrapped around a circle, like a polar oscilloscope: the line swings out and in with the signal.
 * It is triggered on a rising zero crossing so it holds still on a steady tone, and scaled to its own recent
 * peak so even a quiet station swings wide. *env keeps that peak between frames. */
static void draw_polar_wave(int cx, int cy, float base, float swing, int tap, Uint32 col, int thick, float *env)
{
    enum { WN = 2048, SPAN = 1024, PTS = 180 };
    static float buf[WN];
    synth_tap_read(syn, tap, buf, WN);
    int start = WN - SPAN;
    for (int i = WN - SPAN - 1; i > WN - SPAN - 900; i--) /* the latest rising zero crossing with room after it */
        if (buf[i - 1] < 0 && buf[i] >= 0) { start = i; break; }
    float pk = 0;
    for (int i = 0; i < SPAN; i++) pk = fmaxf(pk, fabsf(buf[start + i]));
    *env = pk > *env ? pk : *env * 0.93f;
    float g = 1.0f / fmaxf(*env, 0.01f);
    if (pk < 0.0005f) g = 0; /* silence: a still circle */
    float v[PTS];
    for (int k = 0; k < PTS; k++) { /* average each slice so the line is smooth, not aliased */
        int a = start + k * SPAN / PTS, b = start + (k + 1) * SPAN / PTS;
        float sum = 0, mx = 0;
        for (int i = a; i < b; i++) { sum += buf[i]; if (fabsf(buf[i]) > fabsf(mx)) mx = buf[i]; }
        v[k] = 0.5f * (sum / (b - a)) + 0.5f * mx; /* keep some of the peaks: it should look lively */
        v[k] *= g;
        v[k] = v[k] > 1 ? 1 : v[k] < -1 ? -1 : v[k];
    }
    for (int k = 0; k < PTS / 10; k++) { /* close the loop smoothly */
        float t = (float)k / (PTS / 10);
        v[PTS - 1 - k] = v[PTS - 1 - k] * t + v[0] * (1 - t);
    }
    static float sn[PTS + 1], cs[PTS + 1]; /* the same angles every frame: what polar() would compute */
    if (cs[0] == 0)
        for (int k = 0; k <= PTS; k++) {
            float frac = (float)k / PTS;
            sn[k] = sinf(frac * 2 * (float)M_PI);
            cs[k] = cosf(frac * 2 * (float)M_PI);
        }
    for (int th = 0; th < thick; th++) {
        int x0 = 0, y0 = 0;
        for (int k = 0; k <= PTS; k++) {
            float r = base + th + swing * v[k % PTS];
            int x = cx + (int)lroundf(sn[k] * r), y = cy - (int)lroundf(cs[k] * r);
            if (k) line(x0, y0, x, y, col);
            x0 = x;
            y0 = y;
        }
    }
}

/* a voice's disc: the raw broadcast's waveform faint inside, the voice as it sounds bright outside */
void draw_voice_disc(int o, int cx, int cy, int R)
{
    Uint32 col = osc_col(o);
    float gate = synth_gate_value(syn, o);
    disc(cx, cy, R, C_PANEL);
    circle(cx, cy, R, mix_col(C_PANEL2, col, gate * synth_osc_level(syn, o) * 2.0f));
    if (synth_floor(syn) == o) { circle(cx, cy, R + 1, col); circle(cx, cy, R + 2, col); } /* converse: has the floor */
    static float env_raw[2], env_out[2];
    draw_polar_wave(cx, cy, R * 0.34f, R * 0.14f, o ? TAP_RAW_B : TAP_RAW_A, mix_col(C_PANEL, col, 0.5f), 1, &env_raw[o]);
    float open = gate > 0.02f ? 0.35f + 0.65f * gate : 0.0f; /* the swing opens and closes with the rhythm */
    draw_polar_wave(cx, cy, R * 0.58f, R * 0.26f * open, o ? TAP_B : TAP_A, col, 2, &env_out[o]);
}

/* a voice on the rings page: its disc, and its rhythm around the rim */
static void draw_voice(int o, int cx, int cy, int R)
{
    const float *p = synth_params(syn);
    draw_voice_disc(o, cx, cy, R);
    draw_seq_ring(o, cx, cy, R - 7);
    static const char *const mn[] = {"live", "loop", "wave", "grain", "pads"};
    char t[16];
    seq_label(o, t, sizeof t);
    int mode = (int)p[P_A_MODE + o * OSC_STRIDE], dir = (int)p[P_A_DIR + o * OSC_STRIDE];
    char mt[16];
    snprintf(mt, sizeof mt, "%s%s", mn[mode], mode == OSC_LIVE || dir == DIR_FORWARD ? "" : dir == DIR_REVERSE ? " rev" : " <>");
    if (mode == OSC_PADS) { /* the pad it plays, or played last */
        static int last[2] = {-1, -1};
        int at = synth_pad_playing(syn, o, NULL);
        if (at >= 0) last[o] = at;
        if (!pads_filled()) snprintf(mt, sizeof mt, "pads empty");
        else if (last[o] >= 0) snprintf(mt, sizeof mt, "pad %d", last[o] + 1);
    }
    text_halo(cx, cy - 20, mt, C_TEXT);
    if (voice_muted(o)) text_halo(cx, cy - 44, "muted", C_RUST);
    disc(cx, cy + 4, 4, state_col(o));
    text_halo(cx, cy + 12, t, (int)p[SEQ_PARAM(o, 0)] ? C_DIM : C_OFF);
    if ((int)p[SEQ_PARAM(o, 0)]) {
        seq_rate_label(o, t, sizeof t);
        text_halo(cx, cy + 30, t, C_DIM);
    }
}

/* five circles along the chain after the voices; each grows the more it changes the sound */
static const char *const stage_names[5] = {"cross", "filter", "fold", "echo", "space"};
static const int stage_taps[5] = {TAP_CROSS, TAP_FILTER, TAP_FOLD, TAP_ECHO, TAP_OUT};

static float stage_amount(int i)
{
    const float *p = synth_params(syn);
    switch (i) {
    case 0: return synth_cross_amount(syn);
    case 1: { /* filter and bass / treble */
        float tone = synth_played_param(syn, P_TONE); /* with the LFOs and the right stick */
        float f = fabsf(tone) > 0.02f ? fabsf(tone) + p[P_RESO] * 0.2f : 0;
        float eq = (fabsf(p[P_LOW]) + fabsf(p[P_HIGH])) / 24.0f;
        return fminf(1.0f, fmaxf(fmaxf(f, eq), p[P_STRINGS]));
    }
    case 2: return fmaxf(p[P_FOLD], fmaxf(p[P_DRIVE], p[P_CRUSH])); /* drive, fold, crush */
    case 3: return p[P_ECHO];
    default: return fminf(1.0f, fmaxf(p[P_SPACE], fabsf(p[P_WIDTH] - 1.0f)));
    }
}

void draw_stages(int x0, int y, int spacing, float rmin, float rmax, int highlight, int labels)
{
    for (int i = 0; i < 5; i++) {
        int cx = x0 + i * spacing;
        float amt = stage_amount(i);
        float R = rmin + (rmax - rmin) * amt;
        if (i < 4) line(cx + (int)R + 3, y, cx + spacing - (int)(rmin + (rmax - rmin) * stage_amount(i + 1)) - 3, y, C_PANEL2);
        disc(cx, y, (int)R, C_PANEL);
        Uint32 col = amt > 0.01f ? mix_col(C_DIM, C_TEXT, amt) : C_PANEL2;
        circle(cx, y, (int)R, i == highlight ? C_TEXT : mix_col(C_PANEL2, C_LEAF, amt));
        if (i == highlight) circle(cx, y, (int)R + 4, C_TEXT);
        draw_bloom(cx, y, R * 0.2f, R * 0.92f, R, stage_taps[i], col, i == 2 ? synth_get_param(syn, P_FOLD) : 0);
        if (labels) text_center(cx, y + (int)rmax + 6, stage_names[i], amt > 0.01f ? C_DIM : C_OFF, 0);
    }
}

/* the front page's macro row: a knob each, its amount */
void draw_macros(int x0, int y, int spacing)
{
    for (int i = 0; i < MACROS; i++) {
        int cx = x0 + i * spacing, sel = i == ui.macro;
        float v = synth_get_param(syn, P_M_CHOP + i);
        if (i < MACROS - 1) line(cx + 20, y, cx + spacing - 20, y, C_PANEL2);
        disc(cx, y, 16, C_PANEL);
        knob(cx, y, 16, v, 0, v > 0.01f ? mix_col(C_DIM, C_AMBER, v) : C_PANEL2);
        if (sel) circle(cx, y, 20, C_TEXT);
        if (have_sticks && ui.macro >= 0 && i == ui.macro + 1) { /* the right stick across plays this one */
            text(cx - 30, y - 4, "<", C_DIM, 0);
            text(cx + 24, y - 4, ">", C_DIM, 0);
        }
        if (have_sticks && sel && i == MACROS - 1) text_center(cx, y + 52, "< morph >", C_DIM, 0); /* across, on BLEND */
        if (i == MACROS - 1 && (int)synth_get_param(syn, P_CROSS_MUTE)) { text_center(cx, y + 34, "muted", C_RUST, 0); continue; }
        text_center(cx, y + 34, macro_names[i], sel ? C_TEXT : v > 0.01f ? C_DIM : C_OFF, 0);
    }
}

/* one line under the centre: a bar for the effect's set amount, brighter for how much of it is let through
 * now (open), and what it does */
static void centre_fx(int cx, int *y, int *n, float amt, float open, Uint32 col, const char *what)
{
    if (++*n > 3) return;
    int bx = cx - 92;
    float now = amt * open;
    fill(bx, *y + 6, 36, 6, C_PANEL);
    fill(bx, *y + 6, (int)(36 * fminf(amt, 1.0f)), 6, mix_col(C_PANEL, col, 0.35f));
    fill(bx, *y + 6, (int)(36 * fminf(now, 1.0f)), 6, col);
    text(bx + 44, *y, what, now > 0.02f ? C_TEXT : C_DIM, 15);
    *y += 17;
}

/* centre: the final sound with the cross rhythm around it, the morph position travelling over the top from
 * A (left) to B (right), and underneath, in words, what the cross stage is doing to the sound right now */
static void draw_centre(int cx, int cy)
{
    const float *p = synth_params(syn);
    int on = (int)p[P_X_GATE_ON];
    int muted = (int)p[P_CROSS_MUTE];
    float open = muted ? 0 : synth_cross_gate(syn) * fminf(p[P_CROSS_LEVEL], 1.0f); /* the cross rhythm and the MIX return */
    float amount = synth_cross_amount(syn);
    disc(cx, cy, CENTRE_R, C_PANEL);
    circle(cx, cy, CENTRE_R, mix_col(C_PANEL2, C_TEXT, amount * open));
    draw_bloom(cx, cy, 12, CENTRE_R - 16, CENTRE_R + 20, TAP_OUT, C_TEXT, 0);
    draw_seq_ring(SEQ_X, cx, cy, CENTRE_R - 7);
    text_center(cx, cy - 20, muted ? "muted" : "cross", muted ? C_RUST : amount > 0.01f ? C_TEXT : C_DIM, 0);
    char t[16];
    seq_label(SEQ_X, t, sizeof t);
    text_halo(cx, cy + 12, t, on ? C_DIM : C_OFF);
    if (on) { seq_rate_label(SEQ_X, t, sizeof t); text_halo(cx, cy + 30, t, C_DIM); }

    float m = synth_played_param(syn, P_MORPH); /* with the LFOs and the right stick */
    int ar = CENTRE_R + 20;
    arc(cx, cy, ar, 2, 0.75f, 1.25f, C_PANEL2);
    int mx, my;
    polar(cx, cy, ar, 0.75f + 0.5f * m, &mx, &my);
    disc(mx, my, m > 0.01f ? 6 : 4, m > 0.01f ? mix_col(C_LEAF, C_AMBER, m) : C_PANEL2);

    /* one line per active effect (up to three): a bar for how much it is set and how much is applied now, and
     * what it does */
    int y = cy + CENTRE_R + 8, n = 0;
    int voc = (int)p[P_VOCODE];
    if (voc && p[P_VOCODE_AMT] > 0.01f)
        centre_fx(cx, &y, &n, p[P_VOCODE_AMT], open, voc == VOC_A_TO_B ? C_LEAF : C_AMBER,
                  voc == VOC_A_TO_B ? "A talks thru B" : "B talks thru A");
    if (m > 0.01f) {
        char what[24];
        snprintf(what, sizeof what, "morph %.0f%% to B", m * 100);
        centre_fx(cx, &y, &n, m, open, mix_col(C_LEAF, C_AMBER, m), what);
    }
    if (p[P_FM] > 0.01f) {
        int ab = (int)p[P_FM_DIR] == FM_A_TO_B;
        centre_fx(cx, &y, &n, p[P_FM], synth_cross_gate(syn), ab ? C_LEAF : C_AMBER, ab ? "A bends B pitch" : "B bends A pitch");
    }
    if (p[P_RING] > 0.01f) centre_fx(cx, &y, &n, p[P_RING], open, C_TEXT, "ring A x B");
    if (p[P_CONVERSE] > 0.01f) {
        int f = synth_floor(syn);
        centre_fx(cx, &y, &n, p[P_CONVERSE], 1, f == 1 ? C_AMBER : C_LEAF, f == 1 ? "B talks, A waits" : "A talks, B waits");
    }
    if (n == 0) text_center(cx, y, "no cross-mod", C_OFF, 0);
}

void draw_play(void)
{
    fill(0, 0, SCREEN_W, SCREEN_H, C_BG);
    if (ui.rings) draw_spectrum();
    text(16, 8, "radioscan", C_DIM, 0);
    draw_beat(520, 8);
    char info[48];
    snprintf(info, sizeof info, "pitch %+d", ui.octave);
    text(126, 8, info, C_DIM, 0);
    float en = synth_get_param(syn, P_ENERGY);
    snprintf(info, sizeof info, "energy %+.0f%%", en * 100);
    if (fabsf(en) > 0.005f) text(212, 8, info, en > 0 ? C_AMBER : C_WATER, 0);
    int an = anchor_state();
    if (an && (an == 1 || (SDL_GetTicks() / 200 & 1))) text(326, 8, "anchor", an == 1 ? C_LEAF : C_AMBER, 0);
    if (!ui.rings) { /* the two stations, the macros and the scenes */
        draw_front();
        if (play_popup_open()) draw_play_popup();
        return;
    }

    draw_voice(0, VOICE_AX, VOICE_Y, VOICE_R);
    draw_voice(1, VOICE_BX, VOICE_Y, VOICE_R);
    draw_centre(320, VOICE_Y);
    for (int o = 0; o < 2; o++) {
        int cx = o ? VOICE_BX : VOICE_AX;
        draw_voice_dots(cx, VOICE_Y + VOICE_R + 12, o);
        draw_stut_ring(o, cx, STUT_Y, STUT_R);
        if (o == 0) draw_stut_ring(SEQ_X, 320, STUT_Y + 26, 24); /* under the centre: the mix after cross / morph */
        text_center(cx, STUT_Y + STUT_R + 14, osc_station_name(o), C_TEXT, 19);
        char line_[256];
        osc_status_line(o, line_, sizeof line_);
        text_center(cx, STUT_Y + STUT_R + 31, line_, C_DIM, 19);
    }
    if (SDL_GetTicks() < ui.grab_flash)
        for (int o = 0; o < 2; o++)
            if (ui.grab_osc < 0 || ui.grab_osc == o) text_center(o ? VOICE_BX : VOICE_AX, VOICE_Y + 34, "grabbed", C_TEXT, 0);

    int hl = -1;
    if (ui.held[B_R2]) {
        if (ui.held[B_UP] || ui.held[B_DOWN]) hl = 1;
        if (ui.held[B_X] || ui.held[B_B]) hl = 2;
        if (ui.held[B_Y] || ui.held[B_A]) hl = 4;
        if (ui.held[B_LEFT] || ui.held[B_RIGHT]) hl = 0;
    } else if (ui.stage >= 0) hl = ui.stage;
    draw_stages(72, 394, 124, 14, 28, hl, 1);

    int stut = ui.cell >= SEQ_SA;
    const char *hint = ui.held[B_R2] ? "dpad: filter / morph  X B: fold  Y A: space  L1 R1: energy" :
                       ui.held[B_L2] ? (stut ? "^v steps  <> rate  Y X ratchets  B mode  L1/R1 freeze" :
                                               "^v steps  <> rate  Y X length  B mute  L1/R1 freeze") :
                       ui.stage >= 0 ? "<> stage  ^ rings  X/B set  Y dice  L2+Y mutate" :
                                       synth_steps(syn, ui.cell)->own ? "dpad ring  START+Y its steps  A on/off  Y new  L2+Y turn" :
                                       "dpad ring  X more  B fewer  A on/off  Y new  L2+Y turn";
    text_center(320, 344, hint, C_DIM, 0);
    for (int o = 0; o < 2; o++) /* a frozen voice says so */
        if ((int)synth_get_param(syn, P_A_FREEZE + o * OSC_STRIDE)) text_halo(o ? VOICE_BX : VOICE_AX, VOICE_Y - 64,
                      (int)synth_get_param(syn, P_A_FREEZE_AS + o * OSC_STRIDE) == FREEZE_MOMENT ? "HELD" : "FROZEN", C_WATER);
    text(16, 455, "START+: A settings  Y steps  X pads  L1 stations  MENU+Y help", C_DIM, 0);
    if (play_popup_open()) draw_play_popup();
}

/* ================================================================== RAW screen */

#define RAW_X0 64 /* the crossfader's travel */
#define RAW_X1 576
#define RAW_Y 276

void draw_raw(void)
{
    static float shown[2];
    fill(0, 0, SCREEN_W, SCREEN_H, C_BG);
    text(16, 8, "radioscan", C_DIM, 0);
    text(126, 8, "RAW", C_TEXT, 0);
    text_right(624, 8, "no engine, no effects", C_DIM, 0);
    float x = toward(raw_xf, raw_hand, 0, 1);
    for (int o = 0; o < 2; o++) {
        int x0 = o ? 332 : 24, w = 284, cx = x0 + w / 2;
        float g = o ? x : 1 - x; /* this stream's share */
        Uint32 col = osc_col(o);
        fill(x0, 44, w, 168, C_PANEL);
        disc(cx, 80, 22, mix_col(C_PANEL2, col, 0.25f + 0.75f * g));
        text_center(cx, 71, o ? "B" : "A", C_BG, 0);
        text_center(cx, 116, osc_station_name(o), C_TEXT, 27);
        char line_[256];
        osc_status_line(o, line_, sizeof line_);
        text_center(cx, 138, line_, C_DIM, 27);
        /* the stream's level as it arrives (-48 .. 0 dB), then what the fader lets through */
        shown[o] = fmaxf(raw_peak[o], shown[o] * 0.8f);
        raw_peak[o] = 0;
        float db = 20.0f * log10f(shown[o] + 1e-6f), mf = (db + 48.0f) / 48.0f;
        mf = mf < 0 ? 0 : mf > 1 ? 1 : mf;
        int mx = x0 + 20, mw = w - 40;
        fill(mx, 168, mw, 8, C_BG);
        fill(mx, 168, (int)(mf * mw), 8, db > -1.0f ? C_RUST : col);
        char gs[24];
        if (g <= 0) snprintf(gs, sizeof gs, "faded out");
        else if (g >= 1) snprintf(gs, sizeof gs, "fader 0 dB");
        else snprintf(gs, sizeof gs, "fader %.1f dB", 20.0f * log10f(g));
        text_center(cx, 184, gs, g > 0 ? C_TEXT : C_DIM, 0);
    }

    /* the crossfader */
    text_center(RAW_X0 - 28, RAW_Y - 9, "A", C_LEAF, 0);
    text_center(RAW_X1 + 28, RAW_Y - 9, "B", C_AMBER, 0);
    fill(RAW_X0, RAW_Y - 3, RAW_X1 - RAW_X0, 6, C_PANEL2);
    for (int i = 0; i <= 4; i++) {
        int tx = RAW_X0 + i * (RAW_X1 - RAW_X0) / 4, th = i == 2 ? 14 : 8;
        fill(tx, RAW_Y - 22 - th, 1, th, C_DIM);
    }
    if (ui.raw_to >= 0) { /* where a fade is heading */
        int gx = RAW_X0 + (int)(ui.raw_to * (RAW_X1 - RAW_X0));
        fill(gx - 1, RAW_Y + 24, 3, 10, C_DIM);
    }
    int tx = RAW_X0 + (int)(x * (RAW_X1 - RAW_X0));
    fill(tx - 11, RAW_Y - 20, 23, 41, C_TEXT);
    fill(tx - 9, RAW_Y, 19, 1, C_BG);
    char fs[48], fade[16];
    float f = raw_fade_s[ui.raw_fade];
    if (f <= 0) snprintf(fade, sizeof fade, "cut");
    else snprintf(fade, sizeof fade, "%g s", f);
    const char *to = ui.raw_to <= 0 ? "A" : ui.raw_to >= 1 ? "B" : "centre";
    if (ui.raw_to >= 0) snprintf(fs, sizeof fs, "fading to %s   fade %s", to, fade);
    else snprintf(fs, sizeof fs, "fade %s", fade);
    text_center(320, RAW_Y + 40, fs, C_DIM, 0);

    text_center(320, 352, "<> fader (B held: slow)   L1/R1 fade to A/B   A across", C_DIM, 0);
    text_center(320, 374, "Y centre   ^v fade time   L2/R2 + ^v station A/B", C_DIM, 0);
    text(16, 455, "START play/stop  START+R1 edit  MENU+SELECT leave RAW", C_DIM, 0);
}

