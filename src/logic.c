/* logic.c: the tempo and Wi-Fi sync, the log's watch, the Brick Pro's sticks and lights, radio scan, and
 * logic_update, run once a frame. */
#include "app.h"

/* ================================================================== notes, tempo */


/* ================================================================== Wi-Fi sync */

int sc_mode(void) { return (int)synth_get_param(syn, P_SYNC); }
static float sc_bpm(void) { return synth_get_param(syn, P_BPM); }
static void sc_set_bpm(float b) { synth_set_param(syn, P_BPM, roundf(b * 10.0f) / 10.0f); }
static double sc_position(void) { audio_lock(); double p = synth_position(syn); audio_unlock(); return p; }
static void sc_set_position(double p)
{
    audio_lock();
    double was = synth_position(syn);
    synth_set_position(syn, p);
    aclock_shift(synth_position(syn) - was);
    audio_unlock();
}
static void sc_set_rate(double r) { synth_set_clock_rate(syn, r); }
static int sc_playing(void) { return synth_running(syn); }
static void sc_set_playing(int on) { synth_set_running(syn, on); }
const SyncClock sync_clock = {sc_mode, sc_bpm, sc_set_bpm, sc_position, sc_set_position,
                                     sc_set_rate, sc_playing, sc_set_playing};

/* the MIDI clock and the Brick link (brickio's clock thread and reader, through midi.c): the same clock, at the tempo
 * it is given exactly. The set_ functions are called holding the audio lock (recursive, so sc_ taking it again is
 * harmless). Started by a clock (or a leading Brick), the rhythms start where the sound being heard is the top */
static int mc_mode(void) { return (int)synth_get_param(syn, P_MIDI); }
static int mc_clock_only(void) { return (int)synth_get_param(syn, P_MIDI_START) != 0; }
static int mc_start_out(void) { return (int)synth_get_param(syn, P_MIDI_START_OUT) != 0; }
static double mc_in_ratio(void) { return clkdiv_ratio((int)synth_get_param(syn, P_MIDI_IN_DIV)); }
static double mc_out_ratio(void) { return clkdiv_ratio((int)synth_get_param(syn, P_MIDI_OUT_DIV)); }
static void mc_set_bpm(float b) { synth_set_param(syn, P_BPM, b); }
static volatile float clk_lat_s = 0.02f; /* from the clock's position to the sound heard */
static float mc_latency_s(void) { return clk_lat_s; }
void clock_latency(float seconds) { clk_lat_s = seconds; midi_set_latency(seconds); }
static void mc_set_playing(int on)
{
    if (on && !synth_running(syn)) sc_set_position(mc_latency_s() * sc_bpm() / 15.0);
    synth_set_running(syn, on);
}
const MidiClock midi_clock = {mc_mode, mc_clock_only, mc_start_out, mc_in_ratio, mc_out_ratio, sc_bpm, mc_set_bpm,
                                     sc_position, sc_set_position, sc_set_rate, sc_playing, mc_set_playing,
                                     audio_lock, audio_unlock};

void tap_tempo(void)
{
    Uint32 now = SDL_GetTicks();
    if (sync_status()->following) { toast("following the lead unit's tempo"); return; }
    if (midi_following()) { toast("following the MIDI clock's tempo"); return; }
    if (ui.ntaps > 0 && now - ui.taps[ui.ntaps - 1] > 2000) ui.ntaps = 0;
    if (ui.ntaps == 8) { memmove(ui.taps, ui.taps + 1, sizeof(Uint32) * 7); ui.ntaps = 7; }
    ui.taps[ui.ntaps++] = now;
    synth_tap_reset(syn);
    if (ui.ntaps >= 2) {
        float avg = (float)(ui.taps[ui.ntaps - 1] - ui.taps[0]) / (ui.ntaps - 1);
        synth_set_param(syn, P_BPM, roundf(60000.0f / avg));
        ui.dirty_settings = 1;
        toast("tempo %.0f bpm", synth_get_param(syn, P_BPM));
    } else {
        toast("tap again to set the tempo");
    }
}

/* settings as they settle (a held fader is one line, not hundreds), station state changes, late audio */
static void log_watch(Uint32 now)
{
    static float last[P_COUNT], from[P_COUNT];
    static Uint32 changed_at[P_COUNT];
    static unsigned char pending[P_COUNT];
    static int started, last_state[2] = {-1, -1};
    static unsigned last_late;
    const float *p = synth_params(syn);
    if (!started) { memcpy(last, p, sizeof last); started = 1; }
    for (int i = 0; i < P_COUNT; i++) {
        if (p[i] != last[i]) {
            if (!pending[i]) { from[i] = last[i]; pending[i] = 1; changed_at[i] = 0; }
            if (!changed_at[i]) changed_at[i] = now;
            last[i] = p[i];
            changed_at[i] = now;
        } else if (pending[i] && now - changed_at[i] > 400) {
            float tmp[P_COUNT];
            char a[48], b[48];
            memcpy(tmp, p, sizeof tmp);
            tmp[i] = from[i];
            param_format_ctx(i, tmp, a, sizeof a);
            param_format_ctx(i, p, b, sizeof b);
            ev("  set %s: %s -> %s", param_info[i].key, a, b);
            pending[i] = 0;
        }
    }
    for (int o = 0; o < 2; o++) {
        int stt = stream_state(st[o]);
        if (stt != last_state[o]) {
            static const char *const names[] = {"idle", "connecting", "buffering", "playing", "error"};
            char msg[160];
            stream_status(st[o], msg, sizeof msg);
            ev("  voice %c stream %s: %s", 'A' + o, names[stt], msg);
            last_state[o] = stt;
        }
    }
    static int last_octave = 99;
    if (ui.octave != last_octave) {
        if (last_octave != 99) ev("  set octave: %+d -> %+d", last_octave, ui.octave);
        last_octave = ui.octave;
    }
    unsigned late = aud_late;
    if (late != last_late) {
        ev("AUDIO LATE x%u (longest gap %.0f ms)", late - last_late, aud_recent_gap_ms);
        last_late = late;
    }
    aud_recent_gap_ms = 0;
}

/* The Brick Pro's sticks nudge: pushed, a stick moves what it plays along its whole range, faster the further it is
 * pushed (the centre is "no change"). Let go and, by AUDIO's Left / Right Stick, it SPRINGS BACK (0) or STAYS (1).
 * L2 + a stick's click puts back what that stick moved (stick_reset).
 *
 * The left stick walks the stations, like turning a tuning dial: across for voice A (right = further down the
 * list), up and down for voice B (down = further down the list, as on the RADIO page). SPRING BACK: let go, the voice
 * glides back to its own station (radio scan played by hand, nothing saved). STAY: the station it was left on
 * becomes the voice's own. -1 .. 1, set by on_axis. */
float sweep[2];
/* The right stick: across moves morph (right toward B), up and down the filter (up brighter). In RAW, across moves
 * the crossfader; on the SCENES page, the scene morph. SPRING BACK plays them by hand over the top of the settings
 * (nothing saved); STAY changes the settings themselves (saved, and undone with SELECT + Y like any change). */
float rstick[2];
int stick_stay[2];
int stick_home[2] = {-1, -1}, stick_left_at[2] = {-1, -1};

/* where the left stick has a voice, in stations from its own: full push walks 6 a second, a light push one now and
 * then; it goes round the m stations of the pool */
float sweep_nudge(float pos, float x, float secs, int m)
{
    pos += x * fabsf(x) * 6.0f * secs;
    if (m > 0) pos = fmodf(pos, (float)m);
    return pos;
}

/* the right stick's axes, what each moves here: RS_NONE for nothing */
enum { RS_MORPH, RS_FILTER, RS_XFADE, RS_SCENE, RS_NONE };
static int rs_target(int axis)
{
    if (raw_on) return axis == 0 ? RS_XFADE : RS_NONE;
    if (axis == 0 && ui.screen == SCR_EDIT && ui.tab == TAB_SCENES && morph_ready()) return RS_SCENE;
    return axis == 0 ? RS_MORPH : RS_FILTER;
}

static float rs_get(int t) /* 0..1 */
{
    int id = t == RS_MORPH ? P_MORPH : P_TONE;
    if (t == RS_XFADE) return raw_xf;
    if (t == RS_SCENE) return morph_amt;
    const ParamInfo *pi = &param_info[id];
    return (synth_get_param(syn, id) - pi->min) / (pi->max - pi->min);
}

static void rs_set(int t, float v)
{
    v = v < 0 ? 0 : v > 1 ? 1 : v;
    if (t == RS_XFADE) raw_xf = v, ui.dirty_settings = 1;
    else if (t == RS_SCENE) morph_set(v);
    else if (t == RS_MORPH || t == RS_FILTER) {
        int id = t == RS_MORPH ? P_MORPH : P_TONE;
        const ParamInfo *pi = &param_info[id];
        synth_set_param(syn, id, pi->min + v * (pi->max - pi->min));
        ui.dirty_settings = 1;
    }
}

/* the right stick's state per axis: what it moves, the hand's offset (SPRING BACK), where the setting was before the
 * stick moved it (for L2 + click), where it was when this push began, and the value the stick last set */
static int rs_tgt[2] = {RS_NONE, RS_NONE}, rs_pushed[2], rs_have_home[2];
static float rs_hand[2], rs_home[2], rs_start[2], rs_last[2];

static void rs_let_go(int a) /* SPRING BACK: what this axis moved goes back */
{
    rs_hand[a] = 0;
    if (rs_tgt[a] == RS_SCENE && rs_pushed[a] && !stick_stay[1]) morph_set(rs_start[a]);
    rs_pushed[a] = 0;
}

void stick_reset(int which)
{
    if (which == 0) {
        int back = 0;
        for (int o = 0; o < 2; o++) {
            if (stick_home[o] >= 0 && stick_home[o] < stations.count && stick_home[o] != station_param(o)) {
                synth_set_param(syn, P_A_STATION + o * OSC_STRIDE, (float)stick_home[o]);
                ui.dirty_settings = 1, back = 1;
            }
            stick_home[o] = stick_left_at[o] = -1;
        }
        toast(back ? "left stick: back to the stations before it" : "left stick: nothing to put back");
        return;
    }
    int back = 0;
    for (int a = 0; a < 2; a++) {
        back |= rs_hand[a] != 0;
        rs_let_go(a);
        if (rs_have_home[a] && rs_tgt[a] != RS_NONE && stick_stay[1] && fabsf(rs_get(rs_tgt[a]) - rs_home[a]) > 1e-4f) {
            rs_set(rs_tgt[a], rs_home[a]);
            back = 1;
        }
        rs_have_home[a] = 0;
    }
    rstick_step(0);
    toast(back ? "right stick: back to where it was" : "right stick: nothing to put back");
}

void rstick_apply(void)
{
    static Uint32 last;
    Uint32 now = SDL_GetTicks();
    float secs = last ? (now - last) * 0.001f : 0;
    last = now;
    rstick_step(secs > 0.1f ? 0.1f : secs);
}

void rstick_step(float secs) /* rstick_apply, secs after the last */
{
    for (int a = 0; a < 2; a++) {
        float x = a ? -rstick[1] : rstick[0]; /* up is negative */
        int t = rs_target(a);
        if (t != rs_tgt[a]) { /* the screen changed what this axis moves: let go of the old one */
            rs_let_go(a);
            rs_have_home[a] = 0;
            rs_tgt[a] = t;
        }
        if (t == RS_NONE) continue;
        if (x == 0.0f) {
            if (rs_pushed[a] && !stick_stay[1]) rs_let_go(a);
            rs_pushed[a] = 0;
            continue;
        }
        float cur = rs_get(t), d = x * fabsf(x) * secs * 0.5f; /* full push: end to end in 2 s */
        if (!rs_pushed[a]) {
            rs_pushed[a] = 1, rs_start[a] = cur;
            /* where to put it back: kept from earlier pushes unless the setting was changed some other way since */
            if (!rs_have_home[a] || fabsf(cur - rs_last[a]) > 1e-4f) rs_home[a] = cur, rs_have_home[a] = 1;
        }
        if (stick_stay[1] || t == RS_SCENE) {
            rs_set(t, cur + d);
            rs_last[a] = rs_get(t);
        } else { /* SPRING BACK: by hand over the top of the setting, -1 .. 1 (each end of the range) */
            rs_hand[a] += d * 2;
            rs_hand[a] = rs_hand[a] < -1 ? -1 : rs_hand[a] > 1 ? 1 : rs_hand[a];
        }
    }
    synth_set_hand(syn, HAND_MORPH, rs_tgt[0] == RS_MORPH ? rs_hand[0] : 0);
    synth_set_hand(syn, HAND_FILTER, rs_tgt[1] == RS_FILTER ? rs_hand[1] : 0);
    raw_hand = rs_tgt[0] == RS_XFADE ? rs_hand[0] : 0;
}

/* The Brick Pro's lights (ringleds.h): the left stick's ring points with the sweep, green across (voice A), amber up and
 * down (voice B); the right stick's ring with the hand, green toward A and amber toward B across (morph), the river's
 * blue up and down (filter); the top bar the output's level; L1, L2, R1, R2 the beat while the rhythm runs. One build
 * serves every device: the lights come on with MustardOS's Brick Pro controller, or the first move of a stick (only
 * the Brick Pro has them). */
static int leds_state; /* 0 not yet, 1 driven, -1 not here */
void leds_try(int brickpro, const char *why)
{
    if (leds_state) return;
    if (ringleds_open("RS", brickpro)) {
        leds_state = 1;
        perf_log("START", "LEDs: the Brick Pro's rings, top bar and shoulders (%s)", why);
    } else if (brickpro)
        leds_state = -1;
}

static uint32_t leds_axis_col(float x, float y, uint32_t left, uint32_t right, uint32_t vert)
{
    return fabsf(y) > fabsf(x) ? vert : x < 0 ? left : right;
}

void leds_update(void)
{
    if (leds_state != 1) return;
    enum { LED_A = 0x50e030, LED_B = 0xffa020, LED_WATER = 0x40c8d0 };
    float lx = sweep[0], ly = -sweep[1], rx = rstick[0], ry = -rstick[1]; /* the rings' y is up */
    int run = synth_running(syn);
    float fade = synth_fade_level(syn), heard = raw_on ? 0.0f : fade * fade; /* RAW: the engine isn't heard */
    /* F1 / F2: voice A / B, as loud as it plays (dark when muted, or while stopped), white for a moment on a press */
    uint32_t f[2];
    Uint32 now = SDL_GetTicks();
    for (int o = 0; o < 2; o++) {
        float db = 20.0f * log10f(synth_mix_meter(syn, o ? MIX_B : MIX_A) + 1e-6f), lv = (db + 42.0f) / 42.0f;
        f[o] = ringleds_glow(o ? LED_B : LED_A, lv * heard);
        Uint32 ago = now - leds_pressed[o];
        if (leds_pressed[o] && ago < 250) f[o] = ringleds_glow(0xffffff, 1.0f - ago / 250.0f);
    }
    /* L1 / R1: voice A's / B's rhythm, a flash on each pulse (dark while its rhythm is off: the voice plays on);
     * L2 / R2: the beat */
    uint32_t sh[2];
    for (int o = 0; o < 2; o++) {
        int q = o ? SEQ_B : SEQ_A, on = (int)synth_get_param(syn, SEQ_PARAM(q, 0)) && run;
        sh[o] = on ? ringleds_glow(o ? LED_B : LED_A, synth_seq_flash(syn, q) * fade) : 0;
    }
    ringleds_shoulders(sh[0], RINGLEDS_BEAT, sh[1], RINGLEDS_BEAT);
    ringleds_update(lx, ly, leds_axis_col(lx, ly, LED_A, LED_A, LED_B), rx, ry, leds_axis_col(rx, ry, LED_A, LED_B, LED_WATER),
                    run, run ? (int)floor(sc_position()) : 0, sc_bpm(), f[0], f[1]);
}

/* AUDIO's Station Lost on HOP: a voice whose station dropped and hasn't come back after three tries (about 7 s;
 * what it had buffered plays meanwhile) hops on to the next station of the scan pool that isn't marked dead, as a
 * station hop does (in time, by RHYTHM's Station Hop). If that one won't play either, the one after, every 5 s. */
int station_wont_play(int idx, Uint32 now)
{
    unsigned u = idx >= 0 && idx < stations.count ? stations.items[idx].wont_until : 0;
    return u && (int)(now - u) < 0;
}

int lost_hop_next(int cur, Uint32 now)
{
    int m = pool_size(), p = pool_pos(cur);
    for (int k = 1; k < m; k++) {
        int c = pool_station((p + k) % m);
        if (c != cur && !stations.items[c].dead && !station_wont_play(c, now)) return c;
    }
    return -1;
}

static void lost_hop(Uint32 now)
{
    static Uint32 last[2];
    for (int o = 0; o < 2; o++) {
        int cur = ui.tuned[o], m = pool_size();
        if (stream_drops(st[o]) < 3) continue;
        if (!ui.lost_hop || cur < 0 || cur >= stations.count || cur != station_param(o) || xf_state[o] || hop_to[o] >= 0 ||
            m < 2 || now - last[o] < 5000)
            continue;
        int to = lost_hop_next(cur, now); /* one that failed is left for a minute by the hop itself */
        if (to < 0) continue;
        last[o] = now;
        hop_to[o] = to;
        ev("  voice %c lost %s, hops on to %s", 'A' + o, stations.items[cur].name, stations.items[to].name);
        toast("voice %c: %s lost, on to %s", 'A' + o, stations.items[cur].name, stations.items[to].name);
    }
}

/* Radio scan: a voice's LFO set to RADIO SCAN picks stations from a window of the list around the voice's own
 * station (depth: from a station or two either side up to the whole list), and the voice crossfades into each one
 * once it is playing. With scan off it glides back home. One switch at a time; a station that fails is skipped.
 * The left stick (sweep) wins over the LFO while it is pushed, and works in RAW too, where the LFO waits. */
static void radio_scan(Uint32 now)
{
    static int target_of[2], hand_off[2], by_hand[2], was_pushed[2];
    static float hand_pos[2];
    static Uint32 started[2], next_try[2], hand_moved[2], last;
    float secs = last ? (now - last) * 0.001f : 0;
    if (secs > 0.1f) secs = 0.1f;
    last = now;
    int n = stations.count;
    for (int o = 0; o < 2; o++) {
        /* Until its fade begins, nothing reads the next stream, and a stream only drops the old station's audio when
         * it is read. Read nothing from it here, so the drop happens now: otherwise the old audio stays in its
         * buffer (a full buffer stalls the next station), and the fade's first read throws away what it buffered. */
        if (xf_state[o] < 2) {
            float none[2];
            stream_read(st_next[o], none, 0);
        }
        float v = 0, depth = 0, rate = 0;
        for (int k = 0; k < 2 && !raw_on; k++)
            if ((int)synth_get_param(syn, LFO_PARAM(o, k, DEST)) == LFO_SCAN) {
                float d = synth_get_param(syn, LFO_PARAM(o, k, DEPTH));
                if (d > depth) { depth = d; v = synth_lfo_value(syn, o, k); rate = synth_lfo_hz(syn, o, k); }
            }
        int base = station_param(o), scanning = depth > 0.01f, pushed = sweep[o] != 0.0f, hop = hop_to[o];
        if (hop >= n) hop = hop_to[o] = -1;
        if (base < 0 || base >= n || n < 2 || ui.pending_station[o] >= -1) { hand_pos[o] = 0, was_pushed[o] = 0; continue; }
        /* the stick and the scan move through the pool (all stations, or the favourites), from the voice's own */
        int m = pool_size(), bp = pool_pos(base);
        if (m < 1) m = 1;
        if (pushed && !was_pushed[o] && (stick_home[o] < 0 || base != stick_left_at[o]))
            stick_home[o] = base; /* where L2 + click goes back to, unless the voice is where the stick left it */
        if (pushed) hand_pos[o] = sweep_nudge(hand_pos[o], sweep[o], secs, m);
        int off = (int)lroundf(hand_pos[o]) % m;
        if (!pushed && was_pushed[o] && stick_stay[0] && off) { /* STAY: the station it was left on is the voice's own */
            int at = pool_station(((bp + off) % m + m) % m);
            if (at >= 0) {
                synth_set_param(syn, P_A_STATION + o * OSC_STRIDE, (float)at);
                stick_left_at[o] = at;
                ui.dirty_settings = 1;
            }
            hand_pos[o] = 0, hand_off[o] = 0, was_pushed[o] = 0;
            continue;
        }
        was_pushed[o] = pushed;
        if (!pushed) hand_pos[o] = 0, off = 0;
        int hand = pushed; /* the stick wins over the LFO while it is pushed */
        if (off != hand_off[o]) {
            hand_off[o] = off;
            hand_moved[o] = now;
            if (hand && hop < 0) toast("voice %c: %s", 'A' + o, stations.items[pool_station(((bp + off) % m + m) % m)].name);
        }
        if (hand) by_hand[o] = 1;
        else if (by_hand[o] && ((xf_state[o] == 0 && ui.tuned[o] == base) || scanning))
            by_hand[o] = 0; /* home again, or the LFO's scan takes over */
        if (raw_on && !by_hand[o]) continue; /* in RAW only the stick moves a voice */
        int target = base;
        if (hop >= 0)
            target = hop; /* a hop in time wins until it is in */
        else if (hand)
            target = pool_station(((bp + off) % m + m) % m);
        else if (scanning) {
            int span = (int)lroundf(depth * (m - 1) * 0.5f);
            if (span < 1) span = 1;
            target = pool_station(((bp + (int)lroundf(v * span)) % m + m) % m);
        }
        if (target < 0) target = base;
        switch (xf_state[o]) {
        case 0:
            if (hop >= 0 && target == ui.tuned[o]) { /* the hop's station is already the one playing */
                synth_set_param(syn, P_A_STATION + o * OSC_STRIDE, (float)hop);
                hop_to[o] = -1;
                break;
            }
            if (hop >= 0 && station_wont_play(target, now)) { toast("voice %c: that station won't play", 'A' + o); hop_to[o] = -1; break; }
            if (target == ui.tuned[o] || now < next_try[o] || station_wont_play(target, now)) break;
            if (hand && now - hand_moved[o] < 200) break; /* sweeping past: wait until the stick rests on one */
            stream_play(st_next[o], stations.items[target].url);
            target_of[o] = target;
            started[o] = now;
            xf_state[o] = 1;
            ev("  voice %c %s %s", 'A' + o, hop >= 0 ? "hops to" : hand ? "sweeps to" : scanning ? "scans to" : "returns to",
               stations.items[target].name);
            break;
        case 1:
            if (target != target_of[o] && (by_hand[o] || hop >= 0)) { /* the stick has moved on, or another hop: drop it */
                stream_stop(st_next[o]);
                xf_state[o] = 0;
                break;
            }
            if (stream_state(st_next[o]) == ST_PLAYING && stream_buffer_seconds(st_next[o]) > 1.0f && hop >= 0) {
                /* a hop in time: a 30 ms crossfade from the next beat or bar line (read_voice starts it there) */
                int q = hop_steps();
                double pos = synth_position(syn);
                xf_pos[o] = 0;
                xf_step[o] = 1.0f / (0.03f * audio_rate);
                xf_at[o] = q > 0 ? (floor(pos / q) + 1) * q : pos;
                xf_state[o] = q > 0 ? 4 : 2;
            } else if (stream_state(st_next[o]) == ST_PLAYING && stream_buffer_seconds(st_next[o]) > 1.0f) {
                float fade = hand ? 0.4f : scanning ? 0.6f / rate : 1.5f; /* slower scans, longer fades */
                fade = fade < 0.3f ? 0.3f : fade > 4.0f ? 4.0f : fade;
                xf_pos[o] = 0;
                xf_step[o] = 1.0f / (fade * audio_rate);
                xf_state[o] = 2;
            } else if (stream_state(st_next[o]) == ST_ERROR || now - started[o] > 12000) {
                ev("  voice %c scan skips %s (it did not play)", 'A' + o, stations.items[target_of[o]].name);
                if (hop >= 0) { toast("voice %c: %s won't play", 'A' + o, stations.items[target_of[o]].name); hop_to[o] = -1; }
                stream_stop(st_next[o]);
                stations.items[target_of[o]].wont_until = (now + 60000) | 1; /* not tried again for a minute */
                xf_state[o] = 0;
            }
            break;
        case 3: { /* faded in: the new station becomes the voice's stream */
            audio_lock();
            Stream *t = st[o];
            st[o] = st_next[o];
            st_next[o] = t;
            xf_state[o] = 0;
            audio_unlock();
            stream_stop(st_next[o]);
            ui.tuned[o] = target_of[o];
            next_try[o] = now + 250;
            if (target_of[o] == hop_to[o]) { /* a hop: the voice's own station from now on */
                synth_set_param(syn, P_A_STATION + o * OSC_STRIDE, (float)hop_to[o]);
                hop_to[o] = -1;
                ui.dirty_settings = 1;
            }
            break;
        }
        }
    }
}

void logic_update(Uint32 now)
{
    log_watch(now);
    update_watch(now);
    scenes_update(); /* a scene arriving, the sequence's next step */
    rec_back_setup(); /* (nothing unless Record Back or Rec Stems changed) */
    rec_poll();      /* a finished recording */
    learn_formats(); /* what a station turned out to be (MP3, AAC, OGG) */
    radio_scan(now); /* in RAW only the left stick's sweep */
    lost_hop(now);
    undo_watch(now);
    check_tick(now);
    stations_flush(now);
    rstick_apply();
    raw_update(now);
    audio_watch(now);
    for (int o = 0; o < 2; o++)
        if (ui.pending_station[o] >= -1 && now >= ui.pending_at[o]) tune_now(o, ui.pending_station[o]);
    if (ui.scan_busy && scan_done) {
        ui.scan_busy = 0;
        ui.scan_results = scan_tmp;
        ui.scan_sel = ui.scan_scroll = 0;
    }
    /* save once the settings have stopped changing for a few seconds, so tweaking doesn't keep writing to the card */
    static Uint32 last_change;
    static unsigned last_hash;
    unsigned h = 2166136261u;
    const float *p = synth_params(syn);
    for (int i = 0; i < P_COUNT; i++) { unsigned v; memcpy(&v, &p[i], sizeof v); h = (h ^ v) * 16777619u; }
    h = (h ^ (unsigned)ui.octave) * 16777619u;
    float rx = raw_xf;
    unsigned rv;
    memcpy(&rv, &rx, sizeof rv);
    h = (h ^ rv ^ (unsigned)raw_on << 30 ^ (unsigned)ui.raw_fade << 26) * 16777619u;
    if (h != last_hash) { last_hash = h; last_change = now; }
    if (ui.dirty_settings && now - last_change > 4000) write_settings(1);
    audio_report(now);
}

