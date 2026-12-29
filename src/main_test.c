/* main_test.c: --render and the test modes: --syncsim, --joytest, --miditest, --inputtest, --uitest, --routetest,
 * --jumptest, --ledtest, --featuretest. CI runs them (.github/workflows/build.yml). */
#include "app.h"
#include "shown.h"
#include "hls.h"
#include "pads.h"
#include <arpa/inet.h>
#include <signal.h>
#include <sys/socket.h>
#include <unistd.h>
#include <sys/resource.h>

/* ================================================================== offline render (testing) */

static void write_wav_header(FILE *f, long data_bytes)
{
    unsigned char h[44];
    unsigned v32;
    unsigned short v16;
    memcpy(h, "RIFF", 4);
    v32 = (unsigned)(data_bytes + 36); memcpy(h + 4, &v32, 4);
    memcpy(h + 8, "WAVEfmt ", 8);
    v32 = 16; memcpy(h + 16, &v32, 4);
    v16 = 1; memcpy(h + 20, &v16, 2);
    v16 = 2; memcpy(h + 22, &v16, 2);
    v32 = (unsigned)audio_rate; memcpy(h + 24, &v32, 4);
    v32 = (unsigned)audio_rate * 4; memcpy(h + 28, &v32, 4);
    v16 = 4; memcpy(h + 32, &v16, 2);
    v16 = 16; memcpy(h + 34, &v16, 2);
    memcpy(h + 36, "data", 4);
    v32 = (unsigned)data_bytes; memcpy(h + 40, &v32, 4);
    fseek(f, 0, SEEK_SET);
    fwrite(h, 44, 1, f);
}

/* radioscan --render <seconds> <out.wav> [key=value ...] [note=N] [grab=1] [dice=0|1|2] */
int offline_render(int argc, char **argv)
{
    double secs = atof(argv[2]);
    audio_rate = getenv("RS_RATE") ? atoi(getenv("RS_RATE")) : 48000;
    syn = synth_create(audio_rate);
    st[0] = stream_create(audio_rate);
    st[1] = stream_create(audio_rate);
    st_next[0] = stream_create(audio_rate);
    st_next[1] = stream_create(audio_rate);
    init_common();
    for (int i = 4; i < argc; i++) {
        char k[64];
        float v;
        if (sscanf(argv[i], "%63[^=]=%f", k, &v) != 2) continue;
        if (!strcmp(k, "note")) { synth_note_on(syn, (int)v); continue; }
        if (!strcmp(k, "grab")) { synth_grab(syn, -1); continue; }
        if (!strcmp(k, "dice")) { synth_dice(syn, (int)v); continue; }
        if (!strcmp(k, "raw")) { raw_on = v != 0; continue; }
        if (!strcmp(k, "raw_xf")) { raw_xf = v; continue; }
        for (int p = 0; p < P_COUNT; p++)
            if (!strcmp(param_info[p].key, k)) synth_set_param(syn, p, v);
    }
    for (int i = 0; i < 200; i++) {
        int ready = 1;
        for (int o = 0; o < 2; o++) {
            StreamState s = stream_state(st[o]);
            if (s == ST_CONNECTING || s == ST_BUFFERING) ready = 0;
        }
        if (ready) break;
        SDL_Delay(100);
    }
    learn_formats(); /* what each station turned out to be */
    for (int o = 0; o < 2; o++) {
        int idx = ui.tuned[o];
        if (idx >= 0 && idx < stations.count)
            fprintf(stderr, "OSC %c: station format %s\n", 'A' + o, sfmt_names[station_format(&stations.items[idx])]);
    }
    for (int o = 0; o < 2; o++) {
        char m[160];
        stream_status(st[o], m, sizeof m);
        fprintf(stderr, "OSC %c: %s (%d Hz, %d kbps)\n", 'A' + o, m, stream_src_rate(st[o]), stream_bitrate(st[o]));
    }
    FILE *f = fopen(argv[3], "wb");
    if (!f) return 1;
    write_wav_header(f, 0);
    long frames = (long)(secs * audio_rate);
    int16_t pcm[1024 * 2];
    double peak = 0, sum = 0;
    Uint32 dsp_ms = 0;
    char last_msg[2][160] = {"", ""};
    for (long done = 0; done < frames; done += 1024) {
        for (int o = 0; o < 2 && getenv("RS_RENDER_STATUS"); o++) { /* each change of a voice's status, as it happens */
            char m[160];
            stream_status(st[o], m, sizeof m);
            if (strcmp(m, last_msg[o])) {
                fprintf(stderr, "OSC %c at %.1fs: %s\n", 'A' + o, (double)done / audio_rate, m);
                snprintf(last_msg[o], sizeof last_msg[o], "%s", m);
            }
        }
        Uint32 t0 = SDL_GetTicks();
        audio_cb(NULL, (Uint8 *)pcm, sizeof pcm);
        dsp_ms += SDL_GetTicks() - t0;
        for (int i = 0; i < 2048; i++) { double v = pcm[i] / 32768.0; sum += v * v; if (fabs(v) > peak) peak = fabs(v); }
        fwrite(pcm, sizeof pcm, 1, f);
        if (!getenv("RS_FAST")) SDL_Delay(1024 * 1000 / audio_rate); /* real time so the network keeps up */
    }
    write_wav_header(f, frames / 1024 * 1024 * 4);
    fclose(f);
    fprintf(stderr, "rendered %.1fs: peak %.3f rms %.4f, dsp %.1f%% of real time\n", secs, peak,
            sqrt(sum / (frames * 2.0)), 100.0 * dsp_ms / (secs * 1000.0));
    static const char *const vs[] = {"silent", "music", "voice"};
    for (int o = 0; o < 2; o++) {
        char t[256];
        stream_title(st[o], t, sizeof t);
        fprintf(stderr, "OSC %c: voice sense %.2f (%s), title \"%s\"\n", 'A' + o, synth_speechness(syn, o),
                vs[synth_voice_state(syn, o)], t);
    }
    stream_destroy(st[0]);
    stream_destroy(st[1]);
    stream_destroy(st_next[0]);
    stream_destroy(st_next[1]);
    synth_destroy(syn);
    return 0;
}

/* Wi-Fi sync over a simulated network: a leader 1.7 steps ahead whose
 * packets arrive 3 ms late at best and up to 40 ms later at random (one in
 * twenty held 100 ms, as for a power-saving unit), read only every 33 ms,
 * with the audio made in 1024-frame buffers. echo: the leader echoes our
 * packets (a current unit), or not (an older one). Returns how far the
 * follower is heard from the leader over the last 4 of 20 s, in ms. */
#define SIM_RATE 48000
static unsigned sim_rand = 12345;
static double sim_jitter(void)
{
    sim_rand = sim_rand * 1103515245u + 12345u;
    double u = (sim_rand >> 8) / 16777216.0;
    return 3000.0 + (u < 0.05 ? 100000.0 : u * 40000.0);
}

typedef struct {
    uint8_t b[SYNC_PKT_LEN];
    uint64_t at;
    int live;
} SimPkt;

static void sim_sync(int echo, double *mean_ms, double *worst_ms, float *delay)
{
    const double bpm = 120.0, spu = bpm / 15e6; /* 16ths per us */
    const uint64_t off = 987654321ULL;           /* the leader's clock runs elsewhere */
    const int buf = 1024;
    if (syn) synth_destroy(syn);
    syn = synth_create(SIM_RATE);
    synth_set_param(syn, P_SYNC, (float)SYNC_FOLLOW);
    synth_set_param(syn, P_BPM, 97.0f);
    sync_core_init(&sync_clock, 100);
    aclock_init(SIM_RATE, 0);
    static float zin[2 * 1024], zout[2 * 1024];
    SimPkt q[64];
    memset(q, 0, sizeof q);
    uint64_t heard_mine = 0, heard_mine_at = 0;
    double sum = 0, worst = 0;
    int n = 0;
    uint64_t next_cb = 0, next_poll = 0, next_lead = 7000, next_mine = 57000;
    for (uint64_t t = 0; t < 20000000ULL; t += 250) {
        double lead_pos = 1.7 + spu * (double)t, wire_pos = lead_pos + SYNC_WIRE_LEAD_US * spu;
        if (t >= next_cb) { /* the audio device asks for a buffer */
            aclock_request(t, buf);
            synth_process(syn, zin, zin, zout, buf);
            aclock_made(buf, synth_position(syn), synth_steps_per_frame(syn));
            next_cb += (uint64_t)(buf * 1e6 / SIM_RATE);
        }
        if (t >= next_lead) { /* the leader sends */
            next_lead += 100000;
            for (int i = 0; i < 64; i++)
                if (!q[i].live) {
                    uint8_t *b = q[i].b;
                    uint64_t ts = t + off;
                    float fb = (float)bpm;
                    uint32_t id = 7;
                    memset(b, 0, sizeof q[i].b);
                    memcpy(b, "HI5S", 4);
                    b[4] = 1, b[5] = 1, b[6] = SYNC_LEAD;
                    memcpy(b + 8, &id, 4);
                    memcpy(b + 12, &fb, 4);
                    memcpy(b + 16, &wire_pos, 8);
                    memcpy(b + 24, &ts, 8);
                    if (echo && heard_mine_at && t - heard_mine_at < 1000000) {
                        uint32_t me = 100, hold = (uint32_t)(t - heard_mine_at);
                        b[7] = 1;
                        memcpy(b + 32, &me, 4);
                        memcpy(b + 36, &heard_mine, 8);
                        memcpy(b + 44, &hold, 4);
                    }
                    q[i].at = t + (uint64_t)sim_jitter();
                    q[i].live = 1;
                    break;
                }
        }
        if (t >= next_mine) { /* we send; the leader hears it a trip later */
            next_mine += 100000;
            uint8_t b[SYNC_PKT_LEN];
            sync_make_packet(b, t);
            memcpy(&heard_mine, b + 24, 8);
            heard_mine_at = t + (uint64_t)sim_jitter();
        }
        if (t >= next_poll) { /* the screen's frame reads what has come in */
            next_poll += 33000;
            for (int i = 0; i < 64; i++)
                if (q[i].live && q[i].at <= t) {
                    sync_handle_packet(q[i].b, SYNC_PKT_LEN, q[i].at);
                    q[i].live = 0;
                }
        }
        if (t >= 16000000ULL && t % 10000 == 0) {
            double mine;
            if (aclock_position(t, &mine)) {
                double e = fmod(lead_pos - mine, 16.0);
                if (e > 8)
                    e -= 16;
                if (e <= -8)
                    e += 16;
                e = fabs(e / spu / 1000.0);
                sum += e;
                worst = e > worst ? e : worst;
                n++;
            }
        }
    }
    *mean_ms = n ? sum / n : 1e9;
    *worst_ms = worst;
    *delay = sync_status()->delay_ms;
}

/* --syncsim: the simulated network above, with a current leader and an older one */
int sync_sim(void)
{
    double mean, worst;
    float delay;
    sim_sync(1, &mean, &worst, &delay);
    printf("sync timing: packets 3-43 ms late, read every 33 ms -> off by %.2f ms on average, %.2f at worst, "
           "trip measured %.1f ms (want under 1 and 2: %d)\n",
           mean, worst, delay, mean < 1.0 && worst < 2.0);
    int ok = mean < 1.0 && worst < 2.0;
    sim_sync(0, &mean, &worst, &delay);
    printf("sync timing, a leader without echo: off by %.2f ms on average (want under 6: %d)\n", mean, mean < 6.0);
    return ok && mean < 6.0 ? 0 : 1;
}


#ifndef RS_DEVICE
/* --joytest: MustardOS's buttons, hat and sticks on a Brick Pro through SDL's virtual joystick, checked against what the
 * app does with them (desktop builds only: the device's SDL2 may be older than the virtual joystick) */
static SDL_Joystick *jt;
static void jt_pump(void)
{
    SDL_Event e;
    SDL_JoystickUpdate();
    while (SDL_PollEvent(&e)) on_event(&e, SDL_GetTicks());
}
static void jt_button(int n, int down) { SDL_JoystickSetVirtualButton(jt, n, (Uint8)down); jt_pump(); }
static void jt_axis(int n, int v) { SDL_JoystickSetVirtualAxis(jt, n, (Sint16)v); jt_pump(); }
static void jt_hat(int v) { SDL_JoystickSetVirtualHat(jt, 0, (Uint8)v); jt_pump(); }

int joy_test(void)
{
    if (SDL_Init(SDL_INIT_JOYSTICK | SDL_INIT_EVENTS) < 0) { fprintf(stderr, "SDL_Init: %s\n", SDL_GetError()); return 1; }
    audio_rate = 48000;
    syn = synth_create(audio_rate);
    for (int o = 0; o < 2; o++) st[o] = stream_create(audio_rate), st_next[o] = stream_create(audio_rate);
    init_common();
    ui.screen = SCR_PLAY;
    ui.running = 1;
    joy_map_init();
    /* MustardOS on a Brick Pro: its "muOS-Keys" controller (vendor "mu", product 3), numbered as MustardOS's
     * tui-brick-pro map, L2 and R2 as buttons, the sticks as axes 0, 1 and 2, 3 */
    SDL_VirtualJoystickDesc d;
    SDL_zero(d);
    d.version = SDL_VIRTUAL_JOYSTICK_DESC_VERSION;
    d.type = SDL_JOYSTICK_TYPE_GAMECONTROLLER;
    d.naxes = 4, d.nbuttons = 18, d.nhats = 1;
    d.vendor_id = 0x756d, d.product_id = 3;
    d.name = "muOS-Keys";
    int idx = SDL_JoystickAttachVirtualEx(&d);
    jt = idx >= 0 ? SDL_JoystickOpen(idx) : NULL;
    if (!jt) { fprintf(stderr, "virtual joystick: %s\n", SDL_GetError()); return 1; }
    jt_pump(); /* the device arrives: opened and recognised */
    int ok = 1, r;
#define JT_CHECK(what, cond) (r = (cond), ok &= r, printf("joy %s: %d\n", what, r))
    int was_running = synth_running(syn);
    jt_button(14, 1), jt_button(14, 0);
    JT_CHECK("START (14) tapped starts / stops", synth_running(syn) != was_running && ui.screen == SCR_PLAY);
    jt_button(14, 1), jt_button(14, 0);
    int front = on_front();
    jt_button(14, 1), jt_button(10, 1), jt_button(10, 0);
    int rings = ui.screen == SCR_PLAY && ui.rings;
    jt_button(10, 1), jt_button(10, 0);
    JT_CHECK("START + R1: from PLAY's front page to its RINGS, then EDIT's first page", front && rings && ui.screen == SCR_EDIT && ui.tab == 0 && ui.held[B_START]);
    jt_button(9, 1), jt_button(9, 0);
    rings = ui.screen == SCR_PLAY && ui.rings;
    jt_button(9, 1), jt_button(9, 0);
    front = on_front();
    jt_button(9, 1), jt_button(9, 0);
    int setup = ui.screen == SCR_EDIT && ui.tab == TAB_AUDIO;
    jt_button(10, 1), jt_button(10, 0), jt_button(14, 0);
    JT_CHECK("START + L1 back to the RINGS, the front page, round to SETUP; without starting / stopping",
             rings && front && setup && on_front() && synth_running(syn) == was_running);
    ui.screen = SCR_EDIT;
    int tab = ui.tab;
    jt_button(10, 1), jt_button(10, 0);
    JT_CHECK("R1 (10) next page", ui.tab == tab_next(tab, 1));
    jt_button(9, 1), jt_button(9, 0);
    JT_CHECK("L1 (9) page back", ui.tab == tab);
    static const struct { int n, b; const char *what; } face[] = {
        {5, B_B, "B (5)"}, {6, B_A, "A (6)"}, {8, B_Y, "Y (8)"}, {7, B_X, "X (7)"}, {13, B_SELECT, "SELECT (13)"}};
    ui.screen = SCR_PLAY, ui.rings = 1;
    for (int i = 0; i < 5; i++) {
        jt_button(face[i].n, 1);
        int held = ui.held[face[i].b];
        jt_button(face[i].n, 0);
        JT_CHECK(face[i].what, held && !ui.held[face[i].b]);
    }
    { /* F1 (16): new patterns, each rhythm still on or off; F2 (17): the dice on the sound */
        float before[SEQ_COUNT][4], after_on[SEQ_COUNT];
        for (int q = 0; q < SEQ_COUNT; q++) {
            synth_set_param(syn, SEQ_PARAM(q, 0), (float)(q & 1));
            for (int f = 0; f < 4; f++) before[q][f] = synth_get_param(syn, SEQ_PARAM(q, f));
        }
        int changed = 0, kept = 1;
        for (int t = 0; t < 4 && !changed; t++) { /* a roll can land on the same pattern; four in a row all can't */
            jt_button(16, 1), jt_button(16, 0);
            for (int q = 0; q < SEQ_COUNT; q++) {
                after_on[q] = synth_get_param(syn, SEQ_PARAM(q, 0));
                kept &= after_on[q] == before[q][0];
                for (int f = 1; f < 4; f++) changed |= synth_get_param(syn, SEQ_PARAM(q, f)) != before[q][f];
                kept &= synth_get_param(syn, SEQ_PARAM(q, 2)) <= synth_get_param(syn, SEQ_PARAM(q, 1));
            }
        }
        JT_CHECK("F1 (16) new patterns, on/off kept", changed && kept);
        float size_a = synth_get_param(syn, P_A_SIZE), size_b = synth_get_param(syn, P_B_SIZE);
        jt_button(17, 1), jt_button(17, 0);
        JT_CHECK("F2 (17) dice on the sound",
                 synth_get_param(syn, P_A_SIZE) != size_a || synth_get_param(syn, P_B_SIZE) != size_b);
    }
    jt_hat(SDL_HAT_RIGHT);
    int right = ui.held[B_RIGHT];
    jt_hat(SDL_HAT_RIGHTUP);
    int both = ui.held[B_RIGHT] && ui.held[B_UP];
    jt_hat(SDL_HAT_CENTERED);
    JT_CHECK("d-pad hat", right && both && !ui.held[B_RIGHT] && !ui.held[B_UP]);
    jt_button(11, 1);
    int l2 = ui.held[B_L2];
    jt_button(11, 0);
    JT_CHECK("L2 (11)", l2 && !ui.held[B_L2]);
    jt_button(12, 1);
    int r2 = ui.held[B_R2];
    jt_button(12, 0);
    JT_CHECK("R2 (12)", r2 && !ui.held[B_R2]);
    jt_axis(0, 32767);
    int sa = sweep[0] == 1.0f && !ui.held[B_RIGHT]; /* the stick sweeps; it is no longer a d-pad */
    jt_axis(1, -32767);
    int sb = sweep[1] == -1.0f && !ui.held[B_UP];
    jt_axis(0, 4000); /* inside the dead zone */
    jt_axis(1, 0);
    JT_CHECK("left stick sweeps A across, B up / down", sa && sb && sweep[0] == 0.0f && sweep[1] == 0.0f);
    JT_CHECK("left stick nudges: 6 stations a second pushed all the way, slower pushed less, round the list",
             fabsf(sweep_nudge(0, 1, 1, 21) - 6) < 1e-4f && fabsf(sweep_nudge(0, -1, 0.5f, 21) + 3) < 1e-4f &&
                 fabsf(sweep_nudge(0, 0.3f, 1, 21) - 0.54f) < 1e-4f && fabsf(sweep_nudge(20, 1, 1, 21) - 5) < 1e-4f);
    { /* the right stick nudges morph and the filter: SPRING BACK by hand, the settings untouched; STAY changes them,
       * L2 + its click puts them back */
        static float in0[512 * 2], out0[512 * 2];
        float played[4][2];
        ui.screen = SCR_PLAY;
        stick_stay[1] = 0;
        synth_set_param(syn, P_MORPH, 0.25f);
        synth_set_param(syn, P_TONE, 0);
        jt_axis(2, 32767), jt_axis(3, -32767);
        for (int k = 0; k < 4; k++) {
            if (k == 1) jt_axis(2, 0), jt_axis(3, 0);                /* let go: back */
            if (k == 2) jt_axis(2, 16384), jt_axis(3, 0);            /* half way across: slower */
            if (k == 3) jt_axis(2, -32767);                          /* the other way: toward A */
            rstick_step(k == 0 ? 2.0f : k == 2 ? 0.5f : 1.0f);
            audio_lock();
            for (int i = 0; i < 40; i++) synth_process(syn, in0, in0, out0, 512);
            played[k][0] = synth_played_param(syn, P_MORPH), played[k][1] = synth_played_param(syn, P_TONE);
            audio_unlock();
        }
        jt_axis(2, 0);
        rstick_step(0);
        JT_CHECK("right stick SPRING BACK: pushed it moves morph and the filter along, let go they're back",
                 played[0][0] > 0.99f && played[0][1] > 0.99f && fabsf(played[1][0] - 0.25f) < 1e-3f &&
                     fabsf(played[1][1]) < 1e-3f && played[2][0] > 0.3f && played[2][0] < 0.4f && played[3][0] < 0.25f &&
                     synth_get_param(syn, P_MORPH) == 0.25f && synth_get_param(syn, P_TONE) == 0);
        stick_stay[1] = 1;
        jt_axis(2, 32767);
        rstick_step(0.5f); /* full push, half a second: a quarter of the way */
        jt_axis(2, 0);
        rstick_step(0.1f);
        float s1 = synth_get_param(syn, P_MORPH);
        jt_axis(2, 32767);
        rstick_step(0.2f);
        jt_axis(2, 0);
        rstick_step(0.1f);
        float s2 = synth_get_param(syn, P_MORPH);
        raw_on = 1, rstick_step(0), raw_on = 0, rstick_step(0); /* RAW in and out: the morph's home stays */
        Uint32 t = SDL_GetTicks();
        button(B_L2, 1, t), button(B_F2, 1, t), button(B_F2, 0, t);
        int l2used = ui.nav.used[PN_L2]; /* its release isn't a tap of L2 (a grab) */
        button(B_L2, 0, t);
        float s3 = synth_get_param(syn, P_MORPH);
        JT_CHECK("right stick STAY: the setting stays where it's left, L2 + its click (F2) puts it back",
                 fabsf(s1 - 0.5f) < 1e-3f && fabsf(s2 - 0.6f) < 1e-3f && fabsf(s3 - 0.25f) < 1e-3f && l2used);
        jt_axis(2, 32767), rstick_step(0.5f), jt_axis(2, 0), rstick_step(0.1f);
        synth_set_param(syn, P_MORPH, 0.9f); /* changed some other way: nothing of the stick's to put back */
        stick_reset(1);
        float s4 = synth_get_param(syn, P_MORPH);
        stick_stay[1] = 0;
        jt_axis(2, 32767), rstick_step(1.0f);
        stick_stay[1] = 1; /* SPRING BACK to STAY while pushed: let go, the hand still goes */
        jt_axis(2, 0), rstick_step(0.1f);
        audio_lock();
        for (int i = 0; i < 40; i++) synth_process(syn, in0, in0, out0, 512);
        float s5 = synth_played_param(syn, P_MORPH);
        audio_unlock();
        JT_CHECK("right stick: reset leaves a change made another way; a mode change mid-push still lets go",
                 fabsf(s4 - 0.9f) < 1e-3f && fabsf(s5 - 0.9f) < 1e-3f);
        stick_stay[1] = 0;
        synth_set_param(syn, P_MORPH, 0);
        /* the macro row: up / down plays the selected macro, across the one to its right (STAY keeps them) */
        int scr = ui.screen;
        ui.screen = SCR_PLAY, ui.rings = 0, front_go(FR_MACROS, 1), stick_stay[1] = 1;
        synth_set_param(syn, P_M_DRIFT, 0.5f), synth_set_param(syn, P_M_DIRT, 0.5f);
        jt_axis(2, 32767), rstick_step(0.5f), jt_axis(2, 0), rstick_step(0.1f);
        float across = synth_get_param(syn, P_M_DIRT), still = synth_get_param(syn, P_M_DRIFT);
        jt_axis(3, -32767), rstick_step(0.5f), jt_axis(3, 0), rstick_step(0.1f);
        JT_CHECK("right stick on the macro row: across the next macro (DIRT), up / down the selected one (DRIFT)",
                 across > 0.6f && fabsf(still - 0.5f) < 1e-3f && fabsf(synth_get_param(syn, P_M_DRIFT) - 0.5f) > 0.1f);
        front_go(FR_MACROS, 4), synth_set_param(syn, P_MORPH, 0.2f), synth_set_param(syn, P_M_BLEND, 0.2f);
        jt_axis(2, 32767), rstick_step(0.5f), jt_axis(2, 0), rstick_step(0.1f);
        float mo = synth_get_param(syn, P_MORPH);
        jt_axis(3, -32767), rstick_step(0.5f), jt_axis(3, 0), rstick_step(0.1f);
        JT_CHECK("right stick on BLEND: across the morph, up / down BLEND", mo > 0.3f && synth_get_param(syn, P_M_BLEND) > 0.3f);
        synth_set_param(syn, P_MORPH, 0), synth_set_param(syn, P_M_BLEND, 0);
        stick_stay[1] = 0, ui.macro = -1, ui.screen = scr;
        synth_set_param(syn, P_M_DRIFT, 0), synth_set_param(syn, P_M_DIRT, 0);
    }
    { /* hold MENU: the audio pop-up, over any page; its release doesn't quit; B closes it; MENU + START isn't a tap */
        jt_button(15, 1);
        int opened = uap_menu_tick(SDL_GetTicks() + UAP_HOLD_MS) == UAP_MENU_OPEN && uap_is_open();
        jt_button(15, 0);
        int stays = ui.running && uap_is_open();
        int oct = ui.octave;
        Uint32 t = SDL_GetTicks();
        button(B_L1, 1, t), button(B_L1, 0, t); /* the pop-up's, not PLAY's octave */
        button(B_B, 1, t), button(B_B, 0, t);
        int closed = !uap_is_open() && ui.octave == oct;
        jt_button(15, 1), button(B_START, 1, t), button(B_START, 0, t);
        jt_button(15, 0);
        int combo = ui.running && !ui.menu_armed;
        JT_CHECK("hold MENU (15): the audio pop-up, B closes it, MENU + START no tap", opened && stays && closed && combo);
    }
    jt_button(15, 1), jt_button(15, 0);
    int asks = ui.running && ui.overlay == OV_QUIT;
    jt_button(15, 1), jt_button(15, 0); /* MENU again: stay */
    int stays = ui.running && ui.overlay == OV_NONE;
    jt_button(15, 1), jt_button(15, 0);
    int asked = ui.running && ui.overlay == OV_QUIT;
    jt_button(6, 1), jt_button(6, 0); /* A: leave */
    JT_CHECK("MENU (15) asks before quitting: MENU again stays, A (6) leaves", asks && stays && asked && !ui.running);
    setenv("RS_JOYMAP", "A=0,B=1", 1);
    joy_map_init();
    ui.screen = SCR_PLAY;
    jt_button(0, 1);
    int a = ui.held[B_A];
    jt_button(0, 0);
    JT_CHECK("RS_JOYMAP=A=0,B=1", a && joy_map[PAD_MUOS_BRICKPRO][1] == B_B);

    /* any other controller (the TrimUI's own one under MustardOS's) is not read, or a press would arrive twice */
    unsetenv("RS_JOYMAP");
    joy_map_init();
    int oidx = SDL_JoystickAttachVirtual(SDL_JOYSTICK_TYPE_GAMECONTROLLER, 6, 11, 1);
    SDL_Joystick *oj = oidx >= 0 ? SDL_JoystickOpen(oidx) : NULL;
    jt_pump();
    int twice = 0;
    if (oj) {
        ui.screen = SCR_PLAY;
        SDL_JoystickSetVirtualButton(oj, 1, 1), jt_pump();
        twice = ui.held[B_A];
        SDL_JoystickSetVirtualButton(oj, 1, 0), jt_pump();
    }
    JT_CHECK("another controller ignored", oj != NULL && !twice);
    /* the lit buttons under the screen are MustardOS's 0 and 1; 2 and 3 are volume, not F1 / F2 */
    JT_CHECK("MustardOS F1 (0), F2 (1); volume (2, 3) left alone",
             joy_map[PAD_MUOS_BRICKPRO][0] == B_F1 && joy_map[PAD_MUOS_BRICKPRO][1] == B_F2 &&
                 joy_map[PAD_MUOS_BRICKPRO][2] == B_NONE && joy_map[PAD_MUOS_BRICKPRO][3] == B_NONE);
    printf("joytest: %s\n", ok ? "all good" : "FAILED");
    if (oj) SDL_JoystickClose(oj);
    SDL_JoystickDetachVirtual(oidx);
    SDL_JoystickClose(jt);
    SDL_JoystickDetachVirtual(idx);
    SDL_Quit();
    return !ok;
}
#endif

/* the synth run for a while with no radio, as the audio callback runs it */
static void mt_render(int frames)
{
    static float z[2048 * 2], o[2048 * 2];
    while (frames > 0) {
        int n = frames > 1024 ? 1024 : frames;
        synth_process(syn, z, z, o, n);
        frames -= n;
    }
}

static void mt_fresh(int mode, int clock_only, float lat)
{
    synth_set_running(syn, 0);
    synth_set_clock_rate(syn, 1.0);
    synth_set_position(syn, 0);
    synth_set_param(syn, P_BPM, 80);
    synth_set_param(syn, P_MIDI, (float)mode);
    synth_set_param(syn, P_MIDI_START, (float)clock_only);
    synth_set_param(syn, P_MIDI_START_OUT, 1);
    synth_set_param(syn, P_MIDI_IN_DIV, CLKDIV_X1);
    synth_set_param(syn, P_MIDI_OUT_DIV, CLKDIV_X1);
    midi_reset();
    clock_latency(lat);
    mt_render(48000); /* the stop's fade over */
}

/* the MIDI clock (the RHYTHM page's MIDI Clock and Start/Stop), the tight clock in, and the Brick link */
static int clock_test(void)
{
    enum { RATE = 48000 };
    midi_set_host(&midi_clock);
    const uint8_t start = 0xfa, stop = 0xfc, tick = 0xf8;
    /* AUTO follows and sends, SEND only sends, FOLLOW only follows, OFF neither */
    int got[NMIDIMODE][2], modes_ok = 1;
    static const int want[NMIDIMODE][2] = {{1, 1}, {0, 1}, {1, 0}, {0, 0}};
    uint64_t t = 1000000;
    for (int m = 0; m < NMIDIMODE; m++) {
        mt_fresh(m, 0, 0.f);
        midi_feed_at(&start, 1, t);
        for (int i = 0; i < 48; i++) {
            t += 20833;
            midi_feed_at(&tick, 1, t);
            mt_render(1000);
        }
        got[m][0] = midi_following() && synth_running(syn);
        midi_feed_at(&stop, 1, t);
        mt_fresh(m, 0, 0.f);
        synth_set_running(syn, 1);
        uint8_t out[64];
        int ticks = 0;
        for (int i = 0; i < 100; i++) {
            mt_render(RATE / 100);
            t += 10000;
            int n = midi_clock_step(t, out, sizeof out);
            for (int k = 0; k < n; k++)
                ticks += out[k] == 0xf8;
        }
        synth_set_running(syn, 0);
        midi_clock_step(t + 10000, out, sizeof out);
        got[m][1] = ticks > 0;
        modes_ok &= got[m][0] == want[m][0] && got[m][1] == want[m][1];
    }
    printf("miditest modes (follows, sends): AUTO %d %d, SEND %d %d, FOLLOW %d %d, OFF %d %d: %d\n", got[0][0],
           got[0][1], got[1][0], got[1][1], got[2][0], got[2][1], got[3][0], got[3][1], modes_ok);

    /* clock out: 24 a quarter note at 120 BPM, with START and STOP */
    mt_fresh(MIDI_AUTO, 0, 0.f);
    synth_set_param(syn, P_BPM, 120);
    synth_set_running(syn, 1);
    int ticks_out = 0, starts = 0, stops = 0;
    uint8_t out[64];
    for (int i = 0; i < 400; i++) {
        mt_render(RATE / 100);
        t += 10000;
        int n = midi_clock_step(t, out, sizeof out);
        for (int k = 0; k < n; k++)
            ticks_out += out[k] == 0xf8, starts += out[k] == 0xfa;
    }
    synth_set_running(syn, 0);
    int n = midi_clock_step(t + 10000, out, sizeof out);
    for (int k = 0; k < n; k++)
        stops += out[k] == 0xfc;
    int out_ok = starts == 1 && abs(ticks_out - 192) <= 1 && stops == 1;
    printf("miditest clock out: START %d, %d ticks in 4 s at 120 BPM (want 192), STOP %d: %d\n", starts, ticks_out,
           stops, out_ok);

    /* clock only: START and STOP pass by, the tempo still follows */
    mt_fresh(MIDI_AUTO, 1, 0.f);
    midi_feed_at(&start, 1, t);
    int start_ignored = !synth_running(syn);
    for (int i = 0; i < 48; i++) {
        t += 20833;
        midi_feed_at(&tick, 1, t);
        mt_render(1000);
    }
    int tempo = midi_following() && fabsf(synth_get_param(syn, P_BPM) - 120.f) < 0.2f;
    synth_set_running(syn, 1); /* started by hand */
    midi_feed_at(&stop, 1, t);
    int stop_ignored = synth_running(syn);
    int only_ok = start_ignored && stop_ignored && tempo;
    printf("miditest clock only: START ignored %d, STOP ignored %d, the tempo followed %d: %d\n", start_ignored,
           stop_ignored, tempo, only_ok);

    /* IN DIV 1/2: a 120 BPM clock in plays the rhythms at 60; OUT DIV x2 with START OUT off: 48 ticks a beat out,
     * and no START or STOP */
    mt_fresh(MIDI_AUTO, 0, 0.f);
    synth_set_param(syn, P_MIDI_IN_DIV, CLKDIV_HALF);
    midi_feed_at(&start, 1, t);
    for (int i = 0; i < 96; i++) {
        t += 20833;
        midi_feed_at(&tick, 1, t);
        mt_render(1000);
    }
    float half = synth_get_param(syn, P_BPM);
    midi_feed_at(&stop, 1, t);
    mt_fresh(MIDI_AUTO, 0, 0.f);
    synth_set_param(syn, P_BPM, 120);
    synth_set_param(syn, P_MIDI_OUT_DIV, CLKDIV_X2);
    synth_set_param(syn, P_MIDI_START_OUT, 0);
    synth_set_running(syn, 1);
    int dticks = 0, dstarts = 0, dstops = 0;
    for (int i = 0; i < 200; i++) {
        mt_render(RATE / 100);
        t += 10000;
        int k = midi_clock_step(t, out, sizeof out);
        for (int j = 0; j < k; j++)
            dticks += out[j] == 0xf8, dstarts += out[j] == 0xfa;
    }
    synth_set_running(syn, 0);
    n = midi_clock_step(t + 10000, out, sizeof out);
    for (int k = 0; k < n; k++)
        dstops += out[k] == 0xfc;
    int div_ok = fabsf(half - 60.f) < 0.5f && abs(dticks - 192) <= 1 && !dstarts && !dstops;
    printf("miditest clock divide: IN DIV 1/2 plays a 120 BPM clock at %.1f (want 60), OUT DIV x2 sends %d ticks in "
           "2 s at 120 BPM (want 192), START OUT off: START %d STOP %d: %d\n", half, dticks, dstarts, dstops, div_ok);
    mt_fresh(MIDI_AUTO, 0, 0.f);

    /* plain MIDI clock at 250 BPM (a tick every 10 ms), each up to 2 ms late at random: how much the sound
     * wobbles around its average offset */
    mt_fresh(MIDI_AUTO, 0, 0.f);
    t = 20000000;
    midi_feed_at(&start, 1, t);
    mt_render(64);
    static double tk_err[24 * 8];
    int ne = 0;
    for (int i = 1; i <= 24 * 32; i++) {
        int late = rand() % (int)(0.002 * RATE + 1);
        mt_render(late);
        midi_feed_at(&tick, 1, t + 10000 + (uint64_t)late * 1000000 / RATE);
        mt_render(RATE / 100 - late);
        t += 10000;
        if (i > 24 * 24 && ne < 24 * 8)
            tk_err[ne++] = synth_position(syn) - i / 6.0;
    }
    midi_feed_at(&stop, 1, t);
    double mean = 0.0, wob = 0.0;
    for (int k = 0; k < ne; k++)
        mean += tk_err[k] / ne;
    for (int k = 0; k < ne; k++)
        wob = fmax(wob, fabs(tk_err[k] - mean));
    double tick_ms = wob * 15000.0 / 250.0;
    float bpm250 = synth_get_param(syn, P_BPM);
    int tick_ok = tick_ms < 0.5 && fabsf(bpm250 - 250.f) < 0.5f;
    printf("miditest clock in at 250 BPM: the tempo %.1f, the sound within %.3f ms of steady (want under 0.5): %d\n",
           bpm250, tick_ms, tick_ok);

    /* the link: a leader sends where its sound is every 20 ms; this one, stopped, joins it mid-song and holds it */
    static const double tempos[] = {137.37, 200.0, 224.5, 250.0};
    double worst_at[4], worst_ms = 0.0, bpm = 0.0, lat = 1024.0 / RATE, lead0 = 37.25;
    int joined = 1, exact = 1;
    uint8_t msg[16];
    for (int k = 0; k < 4; k++) {
        bpm = tempos[k];
        mt_fresh(MIDI_AUTO, 0, (float)lat);
        t = 5000000;
        double worst = 0.0;
        for (int i = 0; i < 400; i++) { /* 8 s */
            double lead = lead0 + (double)(t - 5000000) * 1e-6 * bpm / 15.0;
            if (i > 150) {
                double heard = synth_position(syn) - lat * synth_get_param(syn, P_BPM) / 15.0;
                worst = fmax(worst, fabs(lead - heard));
            }
            n = midi_link_pos(msg, sizeof msg, lead, bpm, 1);
            int late = (int)(0.00015 * RATE) + rand() % (int)(0.0003 * RATE + 1); /* through the hub, at random */
            mt_render(late);
            midi_feed_at(msg, n, t + (uint64_t)late * 1000000 / RATE);
            if (i == 0)
                joined &= synth_running(syn);
            mt_render(RATE / 50 - late);
            t += 20000;
        }
        worst_at[k] = worst * 15000.0 / bpm;
        worst_ms = fmax(worst_ms, worst_at[k]);
        exact &= fabs(synth_get_param(syn, P_BPM) - bpm) < 0.001;
    }
    n = midi_link_pos(msg, sizeof msg, 0.0, bpm, 0);
    midi_feed_at(msg, n, t);
    int stops_with = !synth_running(syn);
    /* clock only over the link: started by hand somewhere else, it lines up the bar and keeps playing */
    mt_fresh(MIDI_AUTO, 1, (float)lat);
    synth_set_running(syn, 1);
    synth_set_position(syn, 5.3);
    double bar_err = 99.0;
    for (int i = 0; i < 150; i++) {
        double lead = lead0 + (double)(t - 5000000) * 1e-6 * bpm / 15.0;
        n = midi_link_pos(msg, sizeof msg, lead, bpm, 1);
        midi_feed_at(msg, n, t);
        mt_render(RATE / 50);
        t += 20000;
        if (i == 149) {
            double heard = synth_position(syn) - lat * synth_get_param(syn, P_BPM) / 15.0;
            double d = lead + (20000 * 1e-6 + 0.0003) * bpm / 15.0 - heard;
            bar_err = fabs(d - 16.0 * floor((d + 8.0) / 16.0));
        }
    }
    n = midi_link_pos(msg, sizeof msg, 0.0, bpm, 0);
    midi_feed_at(msg, n, t);
    int keeps = synth_running(syn);
    /* following another clock, it passes it on to the Bricks linked to it */
    mt_fresh(MIDI_AUTO, 0, 0.f);
    t = 9000000;
    midi_feed_at(&start, 1, t);
    for (int i = 0; i < 48; i++) {
        t += 20833;
        midi_feed_at(&tick, 1, t);
        mt_render(1000);
    }
    n = midi_link_step(t + 1, msg, sizeof msg);
    int relays = midi_following() && n == 14 && msg[0] == 0xf0 && msg[1] == 0x7d && msg[13] == 0xf7;
    midi_feed_at(&stop, 1, t);
    int link_ok = joined && exact && worst_ms < 0.25 && stops_with && bar_err < 0.01 && keeps && relays;
    printf("miditest link sync: joins mid-song %d, the exact tempo %d, the sound within %.3f / %.3f / %.3f / %.3f ms "
           "of the leader's at 137.37 / 200 / 224.5 / 250 BPM (want under 0.25), stops with it %d; clock only: the "
           "bar within %.3f steps, keeps playing %d; passes the clock on %d: %d\n",
           joined, exact, worst_at[0], worst_at[1], worst_at[2], worst_at[3], stops_with, bar_err, keeps, relays,
           link_ok);

    /* the follower's USB descriptors, and the leader finding a linked Brick in a stand-in sysfs (not the
     * memory stick with the same ids) */
    uint8_t d[256];
    int dn = link_descriptors(d, sizeof d), sn = link_strings(d + 128, 128);
    int desc = dn == 52 && d[0] == 3 && d[20 + 5] == 0xff && d[20 + 6] == LINK_SUBCLASS && d[20 + 7] == LINK_PROTOCOL &&
               d[29 + 2] == 0x01 && d[29 + 3] == 2 && d[45 + 4] == 0 && d[45 + 5] == 2 && sn > 16;
    char fs[] = "/tmp/rs-fakeusb-XXXXXX", fp[600];
    int found = 0;
    LinkDev ld[4];
    if (mkdtemp(fs)) {
        static const char *const tree[][2] = {
            {"1-1.3/idVendor", "1d6b"}, {"1-1.3/idProduct", "0104"}, {"1-1.3/busnum", "1"}, {"1-1.3/devnum", "5"},
            {"1-1.3/1-1.3:1.0/bInterfaceClass", "ff"}, {"1-1.3/1-1.3:1.0/bInterfaceSubClass", "42"},
            {"1-1.3/1-1.3:1.0/bInterfaceProtocol", "4c"}, {"1-1.3/1-1.3:1.0/ep_02/direction", "out"},
            {"1-1.3/1-1.3:1.0/ep_02/type", "Bulk"}, {"1-1.3/1-1.3:1.0/ep_02/bEndpointAddress", "02"},
            {"1-1.4/idVendor", "1d6b"}, {"1-1.4/idProduct", "0104"}, {"1-1.4/busnum", "1"}, {"1-1.4/devnum", "6"},
            {"1-1.4/1-1.4:1.0/bInterfaceClass", "08"},
        };
        for (size_t k = 0; k < sizeof tree / sizeof tree[0]; k++) {
            snprintf(fp, sizeof fp, "%s/%s", fs, tree[k][0]);
            for (char *c = fp + strlen(fs) + 1; *c; c++)
                if (*c == '/') {
                    *c = 0;
                    mkdir(fp, 0755);
                    *c = '/';
                }
            FILE *f = fopen(fp, "w");
            if (f) {
                fprintf(f, "%s\n", tree[k][1]);
                fclose(f);
            }
        }
        found = link_find(fs, ld, 4);
        char rm[700];
        snprintf(rm, sizeof rm, "rm -rf %s", fs);
        if (system(rm) != 0) { /* left in /tmp */ }
    }
    int usb_ok = desc && found == 1 && ld[0].bus == 1 && ld[0].dev == 5 && ld[0].ep == 0x02;
    printf("miditest link usb: descriptors %d (%d bytes), a linked Brick found, the memory stick passed over: %d\n",
           desc, dn, usb_ok);
    midi_reset();
    return modes_ok && out_ok && only_ok && div_ok && tick_ok && link_ok && usb_ok;
}

static void program_play(void) /* a scene comes in with the sound: a few blocks of it */
{
    static float z[512 * 2], o[512 * 2];
    for (int i = 0; i < 100; i++) synth_process(syn, z, z, o, 512), scenes_update();
}

/* --miditest: notes play each voice's pitch and give it back, CCs set the settings, programs recall the scenes */
int midi_test(void)
{
    syn = synth_create(48000);
    midimap_default(); /* RadioScan's own map, whatever midimap.txt says */
    int ok = 1;
    synth_set_param(syn, P_A_TUNE, 3);
    uint8_t m[] = {0x90, 64, 100,  /* A: +4 from its +3 */
                   0x90, 55, 100,  /* A: the last key, -5 */
                   0x91, 72, 90};  /* B: +12 */
    midi_feed(m, sizeof m);
    midi_drain();
    float a1 = synth_get_param(syn, P_A_TUNE), b1 = synth_get_param(syn, P_B_TUNE);
    uint8_t off1[] = {0x80, 55, 0};  /* back to the key still held */
    midi_feed(off1, sizeof off1);
    midi_drain();
    float a2 = synth_get_param(syn, P_A_TUNE);
    uint8_t off2[] = {0x90, 64, 0, 0x81, 72, 0}; /* note on at velocity 0 is a note off */
    midi_feed(off2, sizeof off2);
    midi_drain();
    float a3 = synth_get_param(syn, P_A_TUNE), b3 = synth_get_param(syn, P_B_TUNE);
    int notes_ok = a1 == -2 && b1 == 12 && a2 == 7 && a3 == 3 && b3 == 0;
    printf("miditest notes: A follows the last key %g (want -2), B %g (want 12), back to the held one %g (want 7), "
           "let go %g %g (want 3 0): %d\n", a1, b1, a2, a3, b3, notes_ok);
    uint8_t cc[] = {0xbf, 26, 127,   /* morph: all the way, on channel 16 */
                    0xb0, 117, 0,    /* BPM: the bottom */
                    0xb0, 109, 127,  /* B muted */
                    0xb0, 104, 0,    /* B size: the bottom */
                    0xb0, 7, 64};    /* not one of ours */
    midi_feed(cc, sizeof cc);
    midi_drain();
    int cc_ok = synth_get_param(syn, P_MORPH) == 1 && synth_get_param(syn, P_BPM) == param_info[P_BPM].min &&
                synth_get_param(syn, P_B_MUTE) == 1 && !synth_get_param(syn, P_A_MUTE) &&
                fabsf(synth_get_param(syn, P_B_SIZE) - param_info[P_B_SIZE].min) < 0.01f;
    printf("miditest cc: morph 1, BPM the lowest, B muted, B size the smallest: %d\n", cc_ok);

    /* pitch bend: two semitones either way on the voice's pitch, and back */
    synth_set_param(syn, P_A_TUNE, 3);
    uint8_t bend_up[] = {0xe0, 127, 127}, bend_mid[] = {0xe0, 0, 64}, bend_down[] = {0xe0, 0, 0};
    midi_feed(bend_up, 3), midi_drain();
    float bu = synth_get_param(syn, P_A_TUNE);
    midi_feed(bend_down, 3), midi_drain();
    float bd = synth_get_param(syn, P_A_TUNE);
    midi_feed(bend_mid, 3), midi_drain();
    float bm = synth_get_param(syn, P_A_TUNE);
    int bend_ok = fabsf(bu - 5.f) < 0.01f && fabsf(bd - 1.f) < 0.01f && fabsf(bm - 3.f) < 0.01f;
    printf("miditest bend: up %.2f (want 5), down %.2f (want 1), centred %.2f (want 3): %d\n", bu, bd, bm, bend_ok);

    /* MIDI LEARN: CC 70 (not one of RadioScan's) becomes the morph's, its only one (26 lets it be), kept in midimap.txt and read back */
    char dir[] = "/tmp/rs-learn-XXXXXX";
    int learn_ok = 0, program_ok = 0;
    if (mkdtemp(dir)) {
        snprintf(app_dir, sizeof app_dir, "%s", dir);
        midimap_load();
        synth_set_param(syn, P_MORPH, 0);
        learn_toggle(P_MORPH);
        uint8_t l1[] = {0xb3, 70, 10}, l2[] = {0xb0, 26, 127}, l3[] = {0xb0, 70, 127};
        midi_feed(l1, 3), midi_drain(); /* learnt: this value isn't applied */
        int learnt = learn_id < 0 && midi_map[70] == P_MORPH && midi_map[26] < 0;
        midi_feed(l2, 3), midi_drain();
        int old_gone = synth_get_param(syn, P_MORPH) == 0;
        midi_feed(l3, 3), midi_drain();
        int moves = synth_get_param(syn, P_MORPH) == 1;
        midimap_default();
        midimap_load(); /* read back */
        int kept = midi_map[70] == P_MORPH && midi_map[26] < 0 && midimap_count() == midimap_default_count();
        learn_toggle(P_MORPH);
        learn_forget(); /* X: no CC */
        int forgot = midimap_cc_of(P_MORPH) < 0;
        midimap_reset();
        int reset = midi_map[26] == P_MORPH && midi_map[70] < 0;
        learn_ok = learnt && old_gone && moves && kept && forgot && reset;
        printf("miditest learn: CC 70 learnt %d, the old CC let go %d, it moves the morph %d, kept in midimap.txt %d, "
               "forgotten %d, the default back %d: %d\n", learnt, old_gone, moves, kept, forgot, reset, learn_ok);
        /* program change: 1-8 the scenes, as A on SCENES; an empty one and the rest change nothing */
        memset(scenes, 0, sizeof scenes);
        scn.change = scn.glide = 0;
        synth_set_param(syn, P_TONE, -0.5f), scene_save(2);
        synth_set_param(syn, P_TONE, 0.5f), scene_save(0);
        uint8_t p3[] = {0xc5, 2}, none[] = {0xc0, 4, 8, 127}, p1[] = {0xc0, 0};
        midi_feed(p3, sizeof p3), midi_drain(), program_play();
        int third = scene_cur == 2 && fabsf(synth_get_param(syn, P_TONE) + 0.5f) < 0.01f;
        midi_feed(none, sizeof none), midi_drain(), program_play();
        int still = scene_cur == 2 && scene_pending < 0 && fabsf(synth_get_param(syn, P_TONE) + 0.5f) < 0.01f;
        midi_feed(p1, sizeof p1), midi_drain(), program_play();
        int first = scene_cur == 0 && fabsf(synth_get_param(syn, P_TONE) - 0.5f) < 0.01f;
        program_ok = third && still && first;
        printf("miditest program: 3 recalls scene 3 %d, empty or past 8 nothing %d, 1 scene 1 %d: %d\n", third, still, first,
               program_ok);
        memset(scenes, 0, sizeof scenes);
        char rm[64];
        snprintf(rm, sizeof rm, "rm -rf %s", dir);
        if (system(rm) != 0) { /* left in /tmp */ }
        midimap_default();
    }
    ok = notes_ok && cc_ok && bend_ok && learn_ok && program_ok && clock_test();
    printf("miditest: %s\n", ok ? "all good" : "FAILED");
    return !ok;
}

/* --inputtest: the live input's stage (the hum notches, the low cut, the gate, the channels) and a voice tuned to
 * INPUT hearing it through its stream */
static float it_gain(float f, float amp, int ch_in) /* a tone through the stage: what is left of it, after 1.5 s */
{
    static float in[1024 * 2];
    double ph = 0, sum_in = 0, sum_out = 0;
    live_apply();
    for (int b = 0; b < 72; b++) { /* 72 blocks of 1024 frames: 1.5 s */
        for (int i = 0; i < 1024; i++, ph += f / audio_rate) {
            float x = amp * sinf(2.0f * (float)M_PI * (float)ph);
            in[i * 2] = ch_in != 1 ? x : 0.0f, in[i * 2 + 1] = ch_in != 0 ? x : 0.0f;
        }
        live_prepare(in, 1024);
        if (b >= 48)
            for (int i = 0; i < 1024; i++) {
                sum_in += (double)amp * amp / 2;
                sum_out += (double)bufIn[i * 2 + (ch_in == 0)] * bufIn[i * 2 + (ch_in == 0)];
            }
    }
    return (float)(10.0 * log10(sum_out / sum_in + 1e-20));
}

int input_test(void)
{
    audio_rate = 48000;
    in_set.gain_db = 0, in_set.mode = IN_STEREO, in_set.lowcut = 0, in_set.gate = 0;
    in_set.hum = 2; /* 60 Hz */
    float h1 = it_gain(60, 0.3f, 2), h3 = it_gain(180, 0.3f, 2), h4 = it_gain(240, 0.3f, 2), keep = it_gain(1000, 0.3f, 2);
    in_set.hum = 1; /* 50 Hz */
    float e1 = it_gain(50, 0.3f, 2), e2 = it_gain(100, 0.3f, 2), voice = it_gain(440, 0.3f, 2);
    int hum_ok = h1 < -45 && h3 < -45 && h4 < -45 && e1 < -45 && e2 < -45 && fabsf(keep) < 0.5f && fabsf(voice) < 0.5f;
    printf("inputtest hum: 60 Hz %.1f dB, 180 Hz %.1f, 240 Hz %.1f, 1 kHz %.2f; 50 Hz %.1f, 100 Hz %.1f, 440 Hz %.2f "
           "(want under -45, the music within 0.5): %d\n", h1, h3, h4, keep, e1, e2, voice, hum_ok);
    in_set.hum = 0, in_set.lowcut = 3; /* 120 Hz */
    float rumble = it_gain(30, 0.3f, 2), above = it_gain(2000, 0.3f, 2);
    int cut_ok = rumble < -20 && fabsf(above) < 0.5f;
    printf("inputtest low cut 120 Hz: 30 Hz %.1f dB (want under -20), 2 kHz %.2f: %d\n", rumble, above, cut_ok);
    in_set.lowcut = 0, in_set.gate = 3; /* below -50 dB */
    float quiet = it_gain(1000, 0.001f, 2), loud = it_gain(1000, 0.1f, 2); /* -60 dB of hum left, then a phrase */
    float after = it_gain(1000, 0.001f, 2);
    int gate_ok = quiet < -60 && fabsf(loud) < 0.5f && after < -60;
    printf("inputtest gate -50 dB: -60 dB shut %.1f dB, a phrase %.2f, shut again %.1f: %d\n", quiet, loud, after, gate_ok);
    in_set.gate = 0, in_set.mode = IN_LEFT, in_set.gain_db = 6;
    float left = it_gain(1000, 0.1f, 0); /* in on the left, heard on the right */
    in_set.mode = IN_MONO, in_set.gain_db = 0;
    float mono = it_gain(1000, 0.1f, 0); /* half of the left on each side */
    int mode_ok = fabsf(left - 6.0f) < 0.1f && fabsf(mono + 6.02f) < 0.1f;
    printf("inputtest channels: LEFT ONLY +6 dB on the right %.2f (want 6), MONO %.2f (want -6): %d\n", left, mono, mode_ok);

    /* a voice tuned to INPUT: its stream plays this block's input */
    in_set.mode = IN_STEREO, in_set.lowcut = 0, in_set.hum = 0, in_set.gate = 0;
    live_apply();
    stream_set_live(live_read);
    Stream *s = stream_create(audio_rate);
    stream_play(s, "input://");
    static float in[256 * 2], out[256 * 2];
    float diff = 0, peak = 0;
    for (int b = 0; b < 40; b++) {
        for (int i = 0; i < 256; i++) in[i * 2] = 0.5f * sinf(i * 0.1f + b), in[i * 2 + 1] = -in[i * 2];
        live_prepare(in, 256);
        stream_read(s, out, 256);
        if (b >= 20)
            for (int i = 0; i < 512; i++) diff = fmaxf(diff, fabsf(out[i] - in[i])), peak = fmaxf(peak, fabsf(out[i]));
    }
    char st_line[128];
    stream_status(s, st_line, sizeof st_line);
    int playing = stream_state(s) == ST_PLAYING;
    live_prepare(NULL, 256); /* no input: silence, not the last block again */
    stream_read(s, out, 256);
    int silent = fabsf(out[511]) < 1e-6f;
    stream_play(s, "link://");
    int no_link = stream_state(s) == ST_PLAYING; /* offered, quiet until a leader sends */
    stream_destroy(s);
    int feed_ok = playing && diff < 1e-6f && peak > 0.4f && silent && no_link;
    printf("inputtest feed: \"%s\", the input as it came %d (off by %.2g), silent without it %d, BRICK LINK quiet %d: %d\n",
           st_line, playing && diff < 1e-6f && peak > 0.4f, diff, silent, no_link, feed_ok);
    int ok = hum_ok && cut_ok && gate_ok && mode_ok && feed_ok;
    printf("inputtest: %s\n", ok ? "all good" : "FAILED");
    return !ok;
}

/* --routetest: the routing (route.c, on brickio's routing page) and the every-channel sound path. The presets on 1 to 8
 * channel interfaces, nothing written past out_ch, mono and pair inputs, an input past in_ch silent, OFF exactly
 * brickio's own stereo rules, the hand-over and its dip, settings.cfg's MULTICHANNEL read into the page, the stems
 * leaving the mix as it was, and the whole sound path with OFF giving the same samples as the stereo path before it */
#define RT_FR 64
static int rt_check(const char *what, int ok)
{
    printf("routetest %s: %d\n", what, ok);
    return ok;
}
/* the mix (lane 0) and the stems (1-3) as constants, scattered onto out_ch channels; the buffer's guard past them */
static void rt_plan(UarPlan *p, const UarRouting *r, int ich, int och, int in_pair, int out_pair)
{
    uar_resolve(p, r, RT_LANES, NULL, ich, och, in_pair, out_pair);
}
static int rt_scatter_case(const UarRouting *r, int out_pair, int och, const float *want)
{
    UarPlan p;
    rt_plan(&p, r, 2, och, 0, out_pair);
    static float mix[RT_FR * 2], st[3][RT_FR * 2], out[RT_FR * 16 + 16];
    for (int i = 0; i < RT_FR; i++) {
        mix[i * 2] = 0.1f, mix[i * 2 + 1] = 0.2f;
        for (int k = 0; k < 3; k++) st[k][i * 2] = 0.3f + 0.2f * k, st[k][i * 2 + 1] = 0.4f + 0.2f * k;
    }
    for (size_t i = 0; i < sizeof out / sizeof out[0]; i++) out[i] = i < (size_t)RT_FR * (size_t)och ? 0.f : 9.f;
    const float *lane[RT_LANES] = {st[0], st[1], st[2]};
    rt_scatter(&p, mix, lane, RT_FR, out, och);
    int ok = 1;
    for (int i = 0; i < RT_FR; i++)
        for (int c = 0; c < och; c++) ok &= fabsf(out[i * och + c] - want[c]) < 1e-6f;
    for (size_t i = (size_t)RT_FR * (size_t)och; i < sizeof out / sizeof out[0]; i++) ok &= out[i] == 9.f; /* untouched */
    return ok;
}
/* in_ch channels, channel c carrying (c + 1) / 10; what voice A and B hear (their first frame's left and right) */
static unsigned rt_gather_case(const UarRouting *r, int in_pair, int ich, float *al, float *ar, float *bl, float *br, int *same)
{
    UarPlan p;
    rt_plan(&p, r, ich, 2, in_pair, 0);
    static float in[RT_FR * 16], a[RT_FR * 2], b[RT_FR * 2];
    for (int i = 0; i < RT_FR; i++)
        for (int c = 0; c < ich; c++) in[i * ich + c] = (c + 1) / 10.0f;
    memset(a, 0, sizeof a), memset(b, 0, sizeof b);
    unsigned has = rt_gather(&p, ich > 0 ? in : NULL, ich, RT_FR, a, b, same);
    const float *bb = *same ? a : b;
    *al = has & 1 ? a[2] : 0, *ar = has & 1 ? a[3] : 0, *bl = has & 2 ? bb[2] : 0, *br = has & 2 ? bb[3] : 0;
    return has;
}
static int near(float x, float y) { return fabsf(x - y) < 1e-6f; }

/* the whole sound path: the synth and both voices on INPUT, fed the same 8 channels each run (channel c a tone of its
 * own), `blocks` callbacks of 256 frames. io NULL: the stereo path (make_sound with the 1-2 pair as before); else every
 * channel through it. mix: the stereo mix of every block */
static void rt_run(McIo *io, int blocks, float *mix, float *dev)
{
    static float in8[256 * 8], in2[256 * 2];
    if (syn) synth_destroy(syn);
    for (int o = 0; o < 2; o++) {
        if (st[o]) stream_destroy(st[o]);
        if (st_next[o]) stream_destroy(st_next[o]);
        st[o] = stream_create(audio_rate), st_next[o] = stream_create(audio_rate);
        stream_play(st[o], "input://");
    }
    srand(7);
    syn = synth_create(audio_rate);
    synth_set_param(syn, P_ECHO, 0.4f), synth_set_param(syn, P_RING, 0.5f), synth_set_param(syn, P_MORPH, 0.4f);
    synth_set_param(syn, P_B_PAN, 0.5f);
    synth_set_param(syn, P_A_GATE_ON, 0), synth_set_param(syn, P_B_GATE_ON, 0), synth_set_param(syn, P_X_GATE_ON, 0);
    synth_set_param(syn, P_B_MODE, OSC_LIVE);
    memset(lin, 0, sizeof lin);
    live_apply();
    raw_on = 0, raw_w = 0;
    for (int b = 0; b < blocks; b++) {
        for (int i = 0; i < 256; i++) {
            for (int c = 0; c < 8; c++) in8[i * 8 + c] = 0.3f * sinf((float)(b * 256 + i) * 0.01f * (float)(c + 1));
            in2[i * 2] = in8[i * 8], in2[i * 2 + 1] = in8[i * 8 + 1];
        }
        if (io) {
            io->in = io->in_ch == 2 ? in2 : in8;
            io->out = dev + (size_t)b * 256 * (size_t)io->out_ch;
            io->lanes = rt_lanes_live(&io->pl);
            make_sound(NULL, mix + b * 256 * 2, NULL, 256, io);
        } else
            make_sound(in2, mix + b * 256 * 2, NULL, 256, NULL);
    }
}

/* --uitest: the two-column settings pages and the PLAY rings' grid. Every setting of a page in its grid once (clock out
 * and MIDI clock on AUDIO instead), voice B's beside voice A's on the mirrored pages, the d-pad reaching every setting,
 * X / B changing it (hold L2: fine; a tap of L2 alone grabs), the dice on one column's section, and PLAY's d-pad
 * moving round the six rings as they sit on screen */
static int ui_check(const char *what, int ok) { printf("uitest %s: %d\n", what, ok); return ok; }
static int grid_has(const Grid *g, int id)
{
    for (int r = 0; r < g->n; r++)
        if (g->id[r][0] == id || g->id[r][1] == id) return 1;
    return 0;
}
int ui_test(void)
{
    pn_init(&ui.nav);
    audio_rate = 48000;
    syn = synth_create(audio_rate);
    int ok = 1;
    grid_all = 1; /* the layout as a whole; MORE and the idle rows are checked at the end */
    ui.rings = 1;
    static const int tabs[4] = {TAB_VOICES, TAB_RHYTHM, TAB_ENGINE, TAB_MOD};
    { /* every setting of the VOICES, RHYTHM, ENGINE and MOD params on one settings page, once (the sync, the fade,
       * the hops, the clock out and MIDI clock on SETUP, the MIX page's levels on MIX) */
        int seen[P_COUNT] = {0}, good = 1;
        for (int t = 0; t < 4; t++) {
            Grid g;
            build_grid(tabs[t], &g);
            for (int r = 0; r < g.n; r++)
                for (int c = 0; c < 2; c++)
                    if (g.id[r][c] >= 0) seen[g.id[r][c]]++;
        }
        for (int i = 0; i < P_COUNT; i++) {
            int pg = param_info[i].page;
            int want = pg != PAGE_MIX && !(i >= P_OUTPUT && i <= P_MIDI_OUT_DIV) && i != P_SYNC && i != P_FADE && i != P_HOP;
            if (seen[i] != want) good = 0, printf("uitest   %s seen %d times\n", param_info[i].key, seen[i]);
        }
        ok &= ui_check("every setting on one settings page, once", good);
    }
    for (int t = 0; t < 4; t++) {
        Grid g;
        build_grid(tabs[t], &g);
        int good = 1, mirror = 1;
        if (tabs[t] != TAB_ENGINE)
            for (int r = 0; r < g.n; r++) {
                int a = g.id[r][0], b = g.id[r][1];
                if (a >= P_A_STATION && a < P_B_STATION && b != a + OSC_STRIDE) mirror = 0;
            }
        /* down from the top, round the column and back: every setting in it, and nothing else */
        int moved = 1;
        for (int c = 0; c < 2; c++) {
            int n = 0;
            for (int r = 0; r < g.n; r++) n += g.id[r][c] >= 0;
            ui.screen = SCR_EDIT, ui.tab = tabs[t], ui.col[ui.tab] = c, ui.sel[ui.tab] = 0;
            grid_fix_sel(&g, &ui.sel[ui.tab], &ui.col[ui.tab]);
            int start = ui.sel[ui.tab], k = 0;
            do { edit_nav(B_DOWN); k++; } while (ui.sel[ui.tab] != start && k <= g.n);
            if (k != n || g.id[ui.sel[ui.tab]][c] < 0) moved = 0;
        }
        char what[96];
        snprintf(what, sizeof what, "%s: %sthe d-pad round each column", tab_names[tabs[t]],
                 tabs[t] == TAB_ENGINE ? "" : "B beside A, ");
        ok &= ui_check(what, good && mirror && moved && g.n <= GRID_ROWS);
    }
    /* VOICES: right from A's Pitch is B's Pitch, left goes back; a gap in the other column lands on its nearest */
    ui.screen = SCR_EDIT, ui.tab = TAB_VOICES, ui.col[TAB_VOICES] = 0, ui.sel[TAB_VOICES] = 3;
    int a_id = selected_param();
    edit_nav(B_RIGHT);
    int b_id = selected_param();
    edit_nav(B_LEFT);
    ok &= ui_check("VOICES: left / right flips between the voices' same setting",
                   a_id == P_A_TUNE && b_id == P_B_TUNE && selected_param() == P_A_TUNE);
    /* X / B: a step up and down; L2 held: a fine step, and letting L2 go then grabs nothing */
    ui.tab = TAB_ENGINE;
    edit_follow(P_HIGH); /* SHAPE: Treble */
    int id = selected_param();
    float v0 = synth_get_param(syn, id);
    memset(ui.held, 0, sizeof ui.held);
    pn_release_all(&ui.nav);
    on_press(B_X);
    float v1 = synth_get_param(syn, id);
    on_press(B_B);
    float v2 = synth_get_param(syn, id);
    button(B_L2, 1, 0), button(B_X, 1, 0), button(B_X, 0, 0);
    int used = ui.nav.used[PN_L2];
    Uint32 grabs = ui.grab_flash;
    button(B_L2, 0, 0);
    used &= ui.grab_flash == grabs;
    ok &= ui_check("EDIT: X up, B down, L2 + X a step, L2 marked used (no grab on release)",
                   id == P_HIGH && v1 > v0 && v2 == v0 && used);
    /* padnav's pace on EDIT: X held repeats only after 320 ms, then about every 70 ms; L2 alone is a tap (a grab) */
    synth_set_param(syn, id, v0);
    button(B_X, 1, 10000);
    float h0 = synth_get_param(syn, id);
    held_keys_update(10300);
    float h1 = synth_get_param(syn, id);
    held_keys_update(10330);
    float h2 = synth_get_param(syn, id);
    held_keys_update(10400);
    float h3 = synth_get_param(syn, id);
    button(B_X, 0, 10400);
    held_keys_update(11000);
    float h4 = synth_get_param(syn, id);
    ui.grab_flash = 0;
    button(B_L2, 1, 12000), button(B_L2, 0, 12500);
    ok &= ui_check("EDIT: X held repeats at padnav's pace, stops when let go; L2 tapped alone grabs",
                   h1 == h0 && h2 > h1 && h3 > h2 && h4 == h3 && ui.grab_flash != 0);
    synth_set_param(syn, id, v0);
    /* SETUP: the clock rows are the settings */
    ui.tab = TAB_AUDIO, ui.sel[TAB_AUDIO] = AR_MIDI;
    float m0 = synth_get_param(syn, P_MIDI);
    on_press(B_X);
    ok &= ui_check("SETUP: MIDI Clock and the sync, fade and hops are the settings, X changes one", ar_param(AR_SYNC) == P_SYNC && ar_param(AR_FADE) == P_FADE && ar_param(AR_HOP) == P_HOP &&
                   ar_param(AR_MIDI) == P_MIDI && synth_get_param(syn, P_MIDI) != m0 &&
                   ar_param(AR_OUTPUT) == P_OUTPUT && ar_param(AR_MIDI_OUT_DIV) == P_MIDI_OUT_DIV && ar_param(AR_LOG) < 0);
    /* the dice on a column's section: STUTTER B alone */
    ui.tab = TAB_RHYTHM, ui.col[TAB_RHYTHM] = 1;
    {
        Grid g;
        build_grid(TAB_RHYTHM, &g);
        for (int r = 0; r < g.n; r++) if (g.id[r][1] == P_B_STUT_RATCHET) ui.sel[TAB_RHYTHM] = r;
        float before[P_COUNT];
        memcpy(before, synth_params(syn), sizeof before);
        int changed_out = 0, changed_in = 0;
        for (int k = 0; k < 8; k++) dice_section(1.0f);
        const float *p = synth_params(syn);
        for (int i = 0; i < P_COUNT; i++) {
            int in = i >= P_B_STUT_ON && i <= P_B_STUT_CHANCE;
            if (p[i] != before[i]) in ? changed_in++ : changed_out++;
        }
        ok &= ui_check("RHYTHM: Y's dice on STUTTER B change it and nothing else", changed_in > 0 && changed_out == 0);
    }
    /* PLAY: the d-pad round the rings as they sit; X more pulses, Y a new pattern, L2 + Y rotate */
    ui.screen = SCR_PLAY, ui.cell = SEQ_A;
    memset(ui.held, 0, sizeof ui.held);
    int path[6], k = 0;
    cell_button(B_RIGHT), path[k++] = ui.cell; /* cross */
    cell_button(B_DOWN), path[k++] = ui.cell;  /* the cross stutter */
    cell_button(B_RIGHT), path[k++] = ui.cell; /* B's stutter */
    cell_button(B_UP), path[k++] = ui.cell;    /* B */
    cell_button(B_RIGHT), path[k++] = ui.cell; /* round to A */
    cell_button(B_LEFT), path[k++] = ui.cell;  /* back to B */
    ok &= ui_check("PLAY: right, down, right, up, right, left: cross, cross stutter, B stutter, B, A, B",
                   path[0] == SEQ_X && path[1] == SEQ_SX && path[2] == SEQ_SB && path[3] == SEQ_B && path[4] == SEQ_A && path[5] == SEQ_B);
    int q = SEQ_B;
    synth_set_param(syn, SEQ_PARAM(q, 1), 8), synth_set_param(syn, SEQ_PARAM(q, 2), 3), synth_set_param(syn, SEQ_PARAM(q, 3), 0);
    cell_button(B_X);
    int pulses = (int)synth_get_param(syn, SEQ_PARAM(q, 2));
    ui.held[B_L2] = 1;
    cell_button(B_Y); /* L2 + Y: turn the pattern a step */
    int rot = (int)synth_get_param(syn, SEQ_PARAM(q, 3));
    float len0 = synth_get_param(syn, SEQ_SHAPE(q, LENGTH));
    cell_button(B_B); /* L2 + B: a shorter gate */
    int shorter = synth_get_param(syn, SEQ_SHAPE(q, LENGTH)) < len0;
    int muted = (int)synth_get_param(syn, P_B_MUTE);
    cell_button(B_A); /* L2 + A: mute the voice */
    int mute = (int)synth_get_param(syn, P_B_MUTE) != muted;
    cell_button(B_A);
    ui.held[B_L2] = 0;
    cell_button(B_B);
    int fewer = (int)synth_get_param(syn, SEQ_PARAM(q, 2));
    synth_set_param(syn, SEQ_PARAM(q, 0), 0);
    cell_button(B_Y); /* Y: the dice, a new pattern, on */
    int fresh = (int)synth_get_param(syn, SEQ_PARAM(q, 0)) == 1;
    cell_button(B_A);
    int off = (int)synth_get_param(syn, SEQ_PARAM(q, 0)) == 0;
    ok &= ui_check("PLAY: X a pulse more, B fewer, Y a new pattern (on), A on / off; L2 + Y rotates, L2 + B a shorter "
                   "gate, L2 + A mutes",
                   pulses == 4 && rot == 1 && fewer == 3 && fresh && off && shorter && mute);
    /* START + B: from PLAY to the ring's section; START + A back to that ring */
    memset(ui.held, 0, sizeof ui.held);
    ui.screen = SCR_PLAY, ui.cell = SEQ_SB;
    play_edit_page();
    int j1 = ui.screen == SCR_EDIT && ui.tab == TAB_RHYTHM && selected_param() == P_B_STUT_ON;
    ui.screen = SCR_PLAY, ui.cell = SEQ_X;
    play_edit_page();
    int j2 = ui.screen == SCR_EDIT && ui.tab == TAB_RHYTHM && selected_param() == P_X_GATE_ON;
    edit_nav(B_DOWN), edit_nav(B_DOWN), edit_nav(B_DOWN), edit_nav(B_DOWN); /* the cross rhythm's Rate */
    int rate = selected_param() == P_X_RATE;
    ui.cell = SEQ_A;
    play_edit_jump();
    int j3 = ui.screen == SCR_PLAY && ui.cell == SEQ_X;
    ok &= ui_check("START + B: B's stutter ring to STUTTER B, the cross ring to CROSS; START + A back to the cross ring", j1 && j2 && rate && j3);
    /* where you were, through settings.cfg: the page, the ring, each page's row and column */
    char cfg[] = "/tmp/rs_uitest_XXXXXX";
    int fd = mkstemp(cfg);
    if (fd >= 0) close(fd);
    snprintf(settings_path, sizeof settings_path, "%s", cfg);
    ui.screen = SCR_EDIT, ui.tab = TAB_MOD, ui.cell = SEQ_SX, ui.sel[TAB_MOD] = 9, ui.col[TAB_MOD] = 1, ui.radio_sel = 4;
    write_settings(0);
    ui.screen = SCR_PLAY, ui.tab = TAB_VOICES, ui.cell = SEQ_A, ui.sel[TAB_MOD] = 0, ui.col[TAB_MOD] = 0, ui.radio_sel = 0;
    load_settings();
    unlink(cfg);
    ok &= ui_check("settings.cfg keeps EDIT, MOD, row 9 in the right column, the cross stutter ring, station 5",
                   ui.screen == SCR_EDIT && ui.tab == TAB_MOD && ui.sel[TAB_MOD] == 9 && ui.col[TAB_MOD] == 1 &&
                   ui.cell == SEQ_SX && ui.radio_sel == 4);

    { /* MORE and the idle rows: what the grids leave out, and what brings it back */
        grid_all = 0;
        synth_destroy(syn);
        syn = synth_create(audio_rate);
        Grid g;
#define ON_GRID(tab, id) (build_grid(tab, &g), grid_has(&g, id))
        ui.more = 0;
        int counts = 1, folded = !ON_GRID(TAB_RHYTHM, P_A_ATTACK) && ON_GRID(TAB_RHYTHM, P_A_GATE_PULSES) &&
                    !ON_GRID(TAB_VOICES, P_A_PAN) && ON_GRID(TAB_VOICES, P_A_TUNE) && !ON_GRID(TAB_MOD, P_A_LFO2_DEST) &&
                    !ON_GRID(TAB_ENGINE, P_M_CHOP) && ON_GRID(TAB_MOD, P_F1_DEST);
        for (int t = 0; t < 4; t++) { /* about eight settings to a page */
            int n = 0;
            build_grid(tabs[t], &g);
            for (int k = 0; k < g.n; k++) n += (g.id[k][0] >= 0 && !is_more(g.id[k][0])) + (g.id[k][1] >= 0 && !is_more(g.id[k][1]));
            printf("uitest   %s: %d settings, %d rows\n", tab_names[tabs[t]], n, g.n);
            counts &= n <= 12;
        }
        ok &= ui_check("a new start's settings pages: 12 settings at most, the finer ones under MORE", folded && counts);
        ui.screen = SCR_EDIT, ui.overlay = OV_NONE, ui.tab = TAB_VOICES;
        memset(ui.held, 0, sizeof ui.held);
        edit_follow(P_B_TUNE);
        on_press(B_A); /* A on a setting: its section's MORE, both voices' */
        int opened = ON_GRID(TAB_VOICES, P_A_PAN) && ON_GRID(TAB_VOICES, P_B_PAN) && !ON_GRID(TAB_RHYTHM, P_A_ATTACK) && selected_param() == P_B_TUNE;
        edit_follow(P_B_PAN);
        on_press(B_A); /* folded from a finer setting: the cursor on MORE */
        int shut = !ON_GRID(TAB_VOICES, P_B_PAN) && page_param() == CELL_MORE + MS_VOICE + MORE_B && selected_param() < 0 && learn_target() < 0;
        float texture = synth_get_param(syn, P_B_FOCUS);
        int rolled = 0;
        for (int k = 0; k < 20 && !rolled; k++) on_press(B_Y), rolled = synth_get_param(syn, P_B_PAN) != param_info[P_B_PAN].def;
        (void)texture;
        on_press(B_X);
        int again = ON_GRID(TAB_VOICES, P_B_PAN);
        ok &= ui_check("A opens a section's MORE and folds it, the cursor kept; Y on MORE rolls the section, X opens it", opened && shut && rolled && again);
        synth_destroy(syn);
        syn = synth_create(audio_rate);
        ui.more = (1u << MS_COUNT) - 1;
        int lfo_off = !ON_GRID(TAB_MOD, P_A_LFO1_WAVE) && ON_GRID(TAB_MOD, P_A_LFO1_DEST);
        synth_set_param(syn, P_A_LFO1_DEST, LFO_FILTER);
        int lfo_on = ON_GRID(TAB_MOD, P_A_LFO1_WAVE) && ON_GRID(TAB_MOD, P_A_LFO1_RATE);
        synth_set_param(syn, P_A_LFO1_SYNC, 3);
        int synced = !ON_GRID(TAB_MOD, P_A_LFO1_RATE);
        ok &= ui_check("an LFO with no destination shows only that; synced, no rate", lfo_off && lfo_on && synced);
        synth_set_param(syn, P_A_GATE_ON, 0);
        int gate_off = !ON_GRID(TAB_RHYTHM, P_A_GATE_PULSES) && ON_GRID(TAB_RHYTHM, P_B_GATE_PULSES) &&
                       ON_GRID(TAB_RHYTHM, P_A_GATE_ON);
        build_grid(TAB_RHYTHM, &g);
        int mirrored = 1; /* voice B's pulses still on its row, a gap beside it */
        for (int r = 0; r < g.n; r++)
            if (g.id[r][1] == P_B_GATE_PULSES) mirrored = g.id[r][0] == CELL_EMPTY;
        ok &= ui_check("rhythm A off: its settings leave, B's stay on their rows", gate_off && mirrored);
        int stut = !ON_GRID(TAB_RHYTHM, P_A_STUT_MODE);
        synth_set_param(syn, P_A_STUT_ON, 1);
        stut &= ON_GRID(TAB_RHYTHM, P_A_STUT_MODE) && ON_GRID(TAB_RHYTHM, P_A_RATE); /* the rate: the stutter's too */
        int live = !ON_GRID(TAB_VOICES, P_A_SIZE) && ON_GRID(TAB_VOICES, P_B_SIZE); /* A LIVE, B LOOP */
        ok &= ui_check("stutter off hides its settings (not the rate it shares); LIVE hides size", stut && live);
        ui.tab = TAB_AUDIO, ui.sel[TAB_AUDIO] = AR_H_CLOCK;
        if (ar_section_open() != AR_H_CLOCK) on_press(B_A);
        int one = !ar_hidden(AR_OUTPUT) && ar_hidden(AR_OUT) && ar_hidden(AR_SYNC) && !ar_hidden(AR_H_REC);
        int clk = ar_hidden(AR_CLK_PPQN) && !ar_hidden(AR_OUTPUT);
        synth_set_param(syn, P_OUTPUT, OUT_MONO_CLOCK);
        clk &= !ar_hidden(AR_CLK_PPQN);
        on_press(B_A);
        one &= ar_hidden(AR_OUTPUT);
        ok &= ui_check("SETUP: one section open at a time, the clock rows only with MONO + CLOCK", clk && one);
        ok &= ui_check("the pages in turn, round; the cross on ENGINE / RHYTHM", tab_next(TAB_ENGINE, 1) == TAB_MOD && tab_next(TAB_RADIO, -1) == TAB_AUDIO &&
                       ON_GRID(TAB_ENGINE, P_VOCODE) && ON_GRID(TAB_RHYTHM, P_X_GATE_ON) && ON_GRID(TAB_RHYTHM, P_X_STUT_ON));
        { /* PLAY's front page: the d-pad round it, a voice's level, mute and stations; the pop-up's few settings and MORE */
            int scr = ui.screen, rings = ui.rings;
            StationList was = stations;
            memset(&stations, 0, sizeof stations);
            stations_add(&stations, "one", "http://a/1", CAT_VOICE), stations_add(&stations, "two", "http://a/2", CAT_MUSIC);
            stations_add(&stations, "three", "http://a/3", CAT_MUSIC);
            memset(ui.held, 0, sizeof ui.held);
            ui.screen = SCR_PLAY, ui.overlay = OV_NONE, ui.cell = SEQ_SX, ui.stage = 2;
            play_view(0);
            int start = on_front() && ui.front_row == FR_VOICES && !front_voice() && ui.cell == SEQ_A && ui.stage < 0;
            on_press(B_RIGHT);
            int voice_b = front_voice();
            on_press(B_DOWN);
            int macro = ui.front_row == FR_MACROS && ui.macro == 3;
            on_press(B_DOWN);
            int sc = ui.front_row == FR_SCENES && ui.front_scene == 2 && ui.macro < 0;
            on_press(B_DOWN), on_press(B_RIGHT);
            sc &= ui.front_scene == 7;
            on_press(B_DOWN);
            int round = ui.front_row == FR_VOICES && front_voice();
            ok &= ui_check("PLAY's front page: the d-pad over the stations, the macros and the scenes, round", start && voice_b && macro && sc && round);
            float l0 = synth_get_param(syn, P_B_LEVEL);
            on_press(B_X);
            float l1 = synth_get_param(syn, P_B_LEVEL);
            on_press(B_B);
            ui.held[B_L2] = 1, on_press(B_A), ui.held[B_L2] = 0;
            int mute = voice_muted(1) && !voice_muted(0);
            toggle_mute(1);
            ok &= ui_check("the front page: X / B a voice's level, L2 + A its mute", l1 > l0 && fabsf(synth_get_param(syn, P_B_LEVEL) - l0) < 1e-4f && mute);
            synth_set_param(syn, P_B_STATION, 0), synth_set_param(syn, P_HOP, 1), synth_set_running(syn, 1); /* hops wait for their line: no streams here */
            on_press(B_A);
            int all = ui.overlay == OV_TUNE && tune_station() == 0; /* no favourites: every station */
            on_press(B_UP);
            all &= tune_station() == 2;
            on_press(B_SELECT); /* a favourite */
            on_press(B_RIGHT);
            int favs = tune_station() == 2;
            on_press(B_DOWN);
            favs &= tune_station() == 2; /* the only one */
            on_press(B_X);
            int stay = ui.overlay == OV_TUNE && hop_to[1] == 2 && hop_to[0] < 0;
            on_press(B_A);
            int shut = ui.overlay == OV_NONE;
            on_press(B_A);
            int first = ui.overlay == OV_TUNE && tune_station() == 2; /* favourites first, now there is one */
            on_press(B_B);
            hop_to[1] = -1;
            ok &= ui_check("A on a voice: its station list; all of them, then the favourites; X plays and stays, A plays and closes",
                           all && favs && stay && shut && first && ui.overlay == OV_NONE);
            ui.more = 0;
            ui.held[B_START] = 1, on_press(B_A), ui.held[B_START] = 0;
            int pop = play_popup_open() && play_popup_param() == P_B_STATION, n = 0, few = 0;
            for (int k = 0; k < 2; k++) {
                int from = play_popup_param();
                do { n++; play_popup_button(B_DOWN); } while (play_popup_param() != from && n < 60);
                if (!k) play_popup_button(B_RIGHT);
            }
            few = n <= 6; /* station, engine, size | level, pitch, MORE */
            while (play_popup_param() >= 0 && n++ < 80) play_popup_button(B_DOWN);
            on_press(B_A); /* MORE */
            int more = play_popup_open() && (ui.more >> MS_POPUP & 1);
            on_press(B_MENU), play_popup_close();
            ui.held[B_START] = 1, on_press(B_B), ui.held[B_START] = 0;
            int ring = ui.rings && ui.cell == SEQ_B;
            ok &= ui_check("START + A: a voice's five settings and MORE; START + B: its ring", pop && few && more && ring);
            stations = was;
            ui.screen = scr, ui.rings = rings, ui.overlay = OV_NONE, ui.more = (1u << MS_COUNT) - 1;
        }
        { /* the macro row: Y the dice, L2 + Y a nudge, A all / none */
            int scr = ui.screen;
            ui.screen = SCR_PLAY, ui.rings = 0, front_go(FR_MACROS, 2);
            memset(ui.held, 0, sizeof ui.held);
            synth_set_param(syn, P_M_DIRT, 0);
            int moved = 0;
            for (int k = 0; k < 4 && !moved; k++) on_press(B_Y), moved = synth_get_param(syn, P_M_DIRT) > 0;
            synth_set_param(syn, P_M_DIRT, 0.5f);
            ui.held[B_L2] = 1;
            on_press(B_Y);
            ui.held[B_L2] = 0;
            float d = synth_get_param(syn, P_M_DIRT);
            on_press(B_A);
            ok &= ui_check("PLAY's macro row: Y the dice, L2 + Y a nudge, A all or none",
                           moved && fabsf(d - 0.5f) <= 0.121f && synth_get_param(syn, P_M_DIRT) == 0);
            ui.macro = -1, ui.rings = 1, ui.screen = scr;
        }
        { /* rows that come with a change: the cursor stays on its setting; the dice reach the hidden ones */
            int tab = ui.tab, scr = ui.screen, all = grid_all;
            ui.tab = TAB_MOD, ui.more = 0, grid_all = 0, ui.screen = SCR_EDIT;
            synth_set_param(syn, P_A_LFO1_DEST, 0);
            edit_follow(P_A_LFO1_DEST);
            int on = selected_param() == P_A_LFO1_DEST;
            on_press(B_X); /* OFF to a destination: wave, rate, sync, depth appear above it */
            int kept = on && synth_params(syn)[P_A_LFO1_DEST] != 0 && selected_param() == P_A_LFO1_DEST;
            synth_set_param(syn, P_A_LFO1_DEST, 0);
            edit_follow(P_A_LFO1_DEST);
            float d0 = synth_params(syn)[P_A_LFO1_DEPTH];
            int rolled = 0;
            for (int k = 0; k < 8 && !rolled; k++) dice_section(1.0f), rolled = synth_params(syn)[P_A_LFO1_DEPTH] != d0;
            ok &= ui_check("a change that brings rows keeps the cursor on its setting; the dice roll hidden rows too",
                           kept && rolled && selected_param() >= 0);
            ui.tab = tab, ui.screen = scr, grid_all = all;
        }
#undef ON_GRID
        ui.more = 0;
        grid_all = 1;
    }
    { /* shown.h: only the rows that changed go to the screen, and an unchanged picture not at all */
        uint32_t was[4 * 5] = {0}, now[4 * 5] = {0};
        int y0 = -1, y1 = -1;
        int good = !shown_rows(was, now, 4, 5, 0, &y0, &y1);
        now[1 * 4 + 3] = 7, now[3 * 4] = 9;
        good &= shown_rows(was, now, 4, 5, 0, &y0, &y1) && y0 == 1 && y1 == 3 && !memcmp(was, now, sizeof was);
        now[4 * 4 + 3] = 1;
        good &= shown_rows(was, now, 4, 5, 0, &y0, &y1) && y0 == 4 && y1 == 4;
        good &= shown_rows(was, now, 4, 5, 1, &y0, &y1) && y0 == 0 && y1 == 4;
        ok &= ui_check("only the rows that changed are sent to the screen", good);
    }
    printf("uitest: %s\n", ok ? "all good" : "FAILED");
    synth_destroy(syn);
    syn = NULL;
    return ok ? 0 : 1;
}

int route_test(void)
{
    audio_rate = 48000;
    int ok = 1;
    UarRouting r;
    UarPlan p;
    UarPage pg = rpage;
    pg.r = &r, pg.changed = NULL, pg.channels = NULL;
    /* the presets: OFF, STEMS (1-2 mix, 3-4 A, 5-6 B, 7-8 morph); a lane past out_ch stays in the mix only */
    rt_default(&r);
    ok &= rt_check("the default is OFF", uar_page_which(&pg) == RT_P_OFF);
    uar_page_apply(&pg, RT_P_STEMS);
    ok &= rt_check("STEMS", uar_page_which(&pg) == RT_P_STEMS && r.l[RT_X].out == UAR_OUT_PAIR + 3 && r.l[RT_A].keep);
    const float on8[8] = {0.1f, 0.2f, 0.3f, 0.4f, 0.5f, 0.6f, 0.7f, 0.8f};
    const float on4[4] = {0.1f, 0.2f, 0.3f, 0.4f}, on2[2] = {0.1f, 0.2f}, on6[6] = {0.1f, 0.2f, 0.3f, 0.4f, 0.5f, 0.6f};
    const float on3[3] = {0.1f, 0.2f, 0.35f}, mono[1] = {0.15f};
    rt_plan(&p, &r, 0, 8, 0, 0);
    ok &= rt_check("stems, 8 ch: mix, A, B, morph", rt_scatter_case(&r, 0, 8, on8) && rt_lanes_live(&p) == 7);
    rt_plan(&p, &r, 0, 6, 0, 0);
    ok &= rt_check("stems, 6 ch: the morph in the mix only", rt_scatter_case(&r, 0, 6, on6) && rt_lanes_live(&p) == 3);
    rt_plan(&p, &r, 0, 4, 0, 0);
    ok &= rt_check("stems, 4 ch: B and the morph in the mix only", rt_scatter_case(&r, 0, 4, on4) && rt_lanes_live(&p) == 1);
    ok &= rt_check("stems, 3 ch: A on 3 alone, (L + R) / 2, nothing past ch 3", rt_scatter_case(&r, 0, 3, on3));
    rt_plan(&p, &r, 0, 2, 0, 0);
    ok &= rt_check("stems, 2 ch (the speaker): the mix alone", rt_scatter_case(&r, 0, 2, on2) && rt_lanes_live(&p) == 0);
    rt_plan(&p, &r, 0, 1, 0, 0);
    ok &= rt_check("stems, 1 ch: the mix summed", rt_scatter_case(&r, 0, 1, mono) && rt_lanes_live(&p) == 0);
    uar_page_apply(&pg, RT_P_TWO_OUTS);
    const float two4[4] = {0.1f, 0.2f, 0.5f, 0.6f};
    rt_plan(&p, &r, 0, 4, 0, 0);
    int two = uar_page_which(&pg) == RT_P_TWO_OUTS && rt_scatter_case(&r, 0, 4, two4) && rt_lanes_live(&p) == 2 && rt_lanes_leave(&p) == 2;
    rt_plan(&p, &r, 0, 2, 0, 0);
    ok &= rt_check("two outs: B on 3-4 and out of the mix, in it on 2 ch", two && rt_scatter_case(&r, 0, 2, on2) && !rt_lanes_leave(&p));
    uar_page_apply(&pg, RT_P_STEMS);
    rt_plan(&p, &r, 0, 8, 0, 0);
    ok &= rt_check("stems after it: all in the mix too", uar_page_which(&pg) == RT_P_STEMS && !rt_lanes_leave(&p));
    /* OFF: the mix on the Out Channels pair, the stems nowhere; a pair the interface hasn't falls back to 1-2 */
    rt_default(&r);
    const float off4[4] = {0, 0, 0.1f, 0.2f}, off8[8] = {0, 0, 0.1f, 0.2f, 0, 0, 0, 0};
    ok &= rt_check("off, pair 3-4 on 4 and 8 ch", rt_scatter_case(&r, 1, 4, off4) && rt_scatter_case(&r, 1, 8, off8));
    ok &= rt_check("off, pair 3-4 on 2 ch: on 1-2", rt_scatter_case(&r, 1, 2, on2));
    ok &= rt_check("off, mono interface: summed", rt_scatter_case(&r, 1, 1, mono));
    const float off_8[8] = {0.1f, 0.2f, 0, 0, 0, 0, 0, 0};
    ok &= rt_check("off on 8 ch: 1-2 only", rt_scatter_case(&r, 0, 8, off_8));

    /* the inputs: a pair to left and right, a mono channel to both sides, past in_ch silent */
    float al, ar, bl, br;
    int same;
    uar_page_apply(&pg, RT_P_STEMS);
    r.l[RT_A].in = (unsigned char)rt_input_parse("3"), r.l[RT_B].in = (unsigned char)rt_input_parse("5-6");
    unsigned has = rt_gather_case(&r, 0, 8, &al, &ar, &bl, &br, &same);
    ok &= rt_check("input A mono 3, B pair 5-6 on 8 ch",
                   has == 3 && !same && near(al, 0.3f) && near(ar, 0.3f) && near(bl, 0.5f) && near(br, 0.6f));
    has = rt_gather_case(&r, 0, 4, &al, &ar, &bl, &br, &same);
    ok &= rt_check("on 4 ch: A hears 3, B (5-6) silent", has == 1 && near(al, 0.3f) && bl == 0 && br == 0);
    has = rt_gather_case(&r, 0, 2, &al, &ar, &bl, &br, &same);
    ok &= rt_check("on 2 ch: both silent", has == 0 && al == 0 && bl == 0);
    r.l[RT_A].in = r.l[RT_B].in = (unsigned char)rt_input_parse("7-8");
    has = rt_gather_case(&r, 0, 8, &al, &ar, &bl, &br, &same);
    ok &= rt_check("both on 7-8: one input, shared", has == 3 && same && near(al, 0.7f) && near(ar, 0.8f) && near(br, 0.8f));
    has = rt_gather_case(&r, 0, 7, &al, &ar, &bl, &br, &same);
    ok &= rt_check("7-8 on 7 ch: channel 7 to both sides", has == 3 && near(al, 0.7f) && near(ar, 0.7f));
    r.l[RT_A].in = (unsigned char)rt_input_parse("1-2"), r.l[RT_B].in = (unsigned char)rt_input_parse("2");
    has = rt_gather_case(&r, 0, 1, &al, &ar, &bl, &br, &same);
    ok &= rt_check("mono interface: 1-2 is channel 1 both sides, 2 silent", has == 1 && near(al, 0.1f) && near(ar, 0.1f));
    has = rt_gather_case(&r, 0, 0, &al, &ar, &bl, &br, &same);
    ok &= rt_check("no input: nothing heard", has == 0);
    rt_default(&r); /* off: the In Channels pair (5-6) for both; a pair the interface hasn't, 1-2 */
    has = rt_gather_case(&r, 2, 8, &al, &ar, &bl, &br, &same);
    int off_in = has == 3 && same && near(al, 0.5f) && near(ar, 0.6f);
    has = rt_gather_case(&r, 2, 2, &al, &ar, &bl, &br, &same);
    off_in &= has == 3 && near(al, 0.1f) && near(ar, 0.2f);
    has = rt_gather_case(&r, 2, 1, &al, &ar, &bl, &br, &same);
    off_in &= has == 3 && near(al, 0.1f) && near(ar, 0.1f);
    ok &= rt_check("off: the In Channels pair for both voices, brickio's fallbacks", off_in);
    static const char *const names[12] = {"1-2", "1", "2", "3-4", "3", "4", "5-6", "5", "6", "7-8", "7", "8"};
    int parsed = 1;
    for (int i = 0; i < 12; i++) parsed &= rt_input_parse(names[i]) >= UAR_IN_PAIR;
    ok &= rt_check("the 12 input choices parse", parsed && rt_input_parse("9") < 0 && rt_input_parse("2-3") < 0);

    /* settings.cfg's MULTICHANNEL before the page: off is OFF, on is STEMS with the voices' inputs */
    int lin2[2] = {rt_input_parse("3"), rt_input_parse("5-6")};
    rt_legacy(&r, 0, lin2);
    int legacy = uar_page_which(&pg) == RT_P_OFF;
    rt_legacy(&r, 1, lin2);
    legacy &= uar_page_which(&pg) == RT_P_STEMS && r.l[RT_A].in == UAR_IN_CH + 2 && r.l[RT_B].in == UAR_IN_PAIR + 2;
    ok &= rt_check("settings.cfg's multichannel=0 / 1 with in_a, in_b", legacy);

    /* the hand-over: published, taken whole; a change dips out over 10 ms and back in */
    {
        static UarBox box;
        static UarFollow fol;
        float g0, g1;
        rt_default(&r);
        uar_box_publish(&box, &r);
        uar_follow(&fol, &box, 256, 48000, &g0, &g1);
        int hand = g0 == 1.f && g1 == 1.f && !memcmp(&fol.cur, &r, sizeof r);
        uar_page_apply(&pg, RT_P_STEMS);
        uar_box_publish(&box, &r);
        int blocks = 0;
        while (memcmp(&fol.cur, &r, sizeof r) && blocks < 10) uar_follow(&fol, &box, 256, 48000, &g0, &g1), blocks++;
        hand &= blocks >= 2 && blocks <= 4 && g1 == 0.f;
        ok &= rt_check("the hand-over: taken whole, a change made while silent", hand);
    }

    /* the stems leave the mix as it was, and carry the voices */
    static float zin[480 * 2], ain[480 * 2], bin[480 * 2], m0[480 * 2], m1[480 * 2], sa[480 * 2], sb[480 * 2], sx[480 * 2];
    (void)zin;
    for (int i = 0; i < 480; i++) ain[i * 2] = ain[i * 2 + 1] = 0.3f * sinf(i * 0.05f), bin[i * 2] = bin[i * 2 + 1] = 0.3f * sinf(i * 0.031f);
    int same_mix = 1;
    float pa = 0, pb = 0, px = 0;
    for (int run = 0; run < 2; run++) {
        srand(3);
        Synth *y = synth_create(audio_rate);
        synth_set_param(y, P_RING, 0.6f);
        synth_set_param(y, P_A_GATE_ON, 0), synth_set_param(y, P_B_GATE_ON, 0), synth_set_param(y, P_X_GATE_ON, 0);
        synth_set_param(y, P_B_MODE, OSC_LIVE);
        if (run) synth_set_stems(y, sa, sb, sx);
        for (int b = 0; b < 40; b++) {
            synth_process(y, ain, bin, run ? m1 : m0, 480);
            if (run && b >= 20) {
                for (int i = 0; i < 960; i++) pa = fmaxf(pa, fabsf(sa[i])), pb = fmaxf(pb, fabsf(sb[i])), px = fmaxf(px, fabsf(sx[i]));
            }
        }
        synth_destroy(y);
    }
    same_mix = !memcmp(m0, m1, sizeof m0);
    ok &= rt_check("stems: the mix the same to the bit, and voice A, B and the ring mod in them",
                   same_mix && pa > 0.05f && pb > 0.05f && px > 0.001f);
    printf("routetest stem peaks: A %.3f, B %.3f, morph %.3f\n", pa, pb, px);

    /* the whole path: MULTICHANNEL off on a stereo interface, and on with both inputs on 1-2, give the old mix */
    enum { NB = 60 };
    static float ref[NB * 256 * 2], got[NB * 256 * 2], dev[NB * 256 * 8];
    in_set.gain_db = 0, in_set.mode = IN_STEREO, in_set.lowcut = 1, in_set.hum = 0, in_set.gate = 0;
    stream_set_live(live_read);
    rt_run(NULL, NB, ref, NULL);
    McIo io = {NULL, 2, NULL, 2};
    rt_default(&r);
    rt_plan(&io.pl, &r, 2, 2, 0, 0);
    memset(dev, 0, sizeof dev);
    rt_run(&io, NB, got, dev);
    float pk = 0;
    int off_same = !memcmp(ref, got, sizeof ref);
    for (int i = 0; i < NB * 256 * 2; i++) off_same &= dev[i] == got[i], pk = fmaxf(pk, fabsf(ref[i]));
    ok &= rt_check("off on 2 ch: the same samples as the stereo path, on 1-2", off_same && pk > 0.05f);
    io.in_ch = 8, io.out_ch = 8;
    uar_page_apply(&pg, RT_P_STEMS);
    r.l[RT_A].in = r.l[RT_B].in = UAR_IN_PAIR;
    rt_plan(&io.pl, &r, 8, 8, 0, 0);
    memset(dev, 0, sizeof dev);
    rt_run(&io, NB, got, dev);
    int on_same = !memcmp(ref, got, sizeof ref), mix12 = 1;
    float lp[4] = {0, 0, 0, 0};
    for (int i = 0; i < NB * 256; i++) {
        mix12 &= dev[i * 8] == ref[i * 2] && dev[i * 8 + 1] == ref[i * 2 + 1];
        for (int l = 1; l < 4; l++) lp[l] = fmaxf(lp[l], fmaxf(fabsf(dev[i * 8 + l * 2]), fabsf(dev[i * 8 + l * 2 + 1])));
    }
    ok &= rt_check("on, 8 ch, both inputs 1-2: the same mix on 1-2, the voices and morph on 3-8",
                   on_same && mix12 && lp[1] > 0.01f && lp[2] > 0.01f && lp[3] > 0.0001f);
    printf("routetest on 8 ch: peaks 3-4 %.3f, 5-6 %.3f, 7-8 %.4f\n", lp[1], lp[2], lp[3]);
    /* TWO OUTS through the whole path: B's sound on 3-4 as in STEMS. The mix without it (and without the morph, which at this
     * setting is all of the mix, made of both voices); all three out of the mix, none left */
    {
        static float dev2[NB * 256 * 8], got2[NB * 256 * 2];
        uar_page_apply(&pg, RT_P_TWO_OUTS);
        rt_plan(&io.pl, &r, 8, 8, 0, 0);
        memset(dev2, 0, sizeof dev2);
        rt_run(&io, NB, got2, dev2);
        int b_same = 1;
        float left = 0, none = 0;
        for (int i = 0; i < NB * 256; i++) b_same &= dev2[i * 8 + 2] == dev[i * 8 + 4] && dev2[i * 8 + 3] == dev[i * 8 + 5];
        r.l[RT_X].out = UAR_OUT_PAIR + 3, r.l[RT_X].keep = 0;
        rt_plan(&io.pl, &r, 8, 8, 0, 0);
        rt_run(&io, NB, got2, dev2);
        for (int i = 0; i < NB * 256; i++) left = fmaxf(left, fabsf(got2[i * 2] - ref[i * 2]));
        for (int l = 0; l < RT_LANES; l++) r.l[l].out = (unsigned char)(UAR_OUT_PAIR + 1 + l), r.l[l].keep = 0;
        rt_plan(&io.pl, &r, 8, 8, 0, 0);
        memset(dev2, 0, sizeof dev2);
        rt_run(&io, NB, got2, dev2);
        for (int i = 0; i < NB * 256 * 2; i++) none = fmaxf(none, fabsf(got2[i]));
        ok &= rt_check("two outs, the whole path: B on 3-4 as it was, out of the mix; all three out of it, a silent mix",
                       b_same && left > 0.01f && none < 0.001f);
        printf("routetest leaving: the mix differs by %.3f without B and the morph, %.5f left without all three\n", left, none);
        uar_page_apply(&pg, RT_P_STEMS);
    }
    /* each voice its own input: A on mono 3, B on 5-6, through their stages */
    r.l[RT_A].in = (unsigned char)rt_input_parse("3"), r.l[RT_B].in = (unsigned char)rt_input_parse("5-6");
    rt_plan(&io.pl, &r, 8, 8, 0, 0);
    in_set.lowcut = 0;
    rt_run(&io, 4, got, dev);
    int own = live_in[0] == bufIn && live_in[1] == bufIn2, k = 255;
    float ph = (float)(3 * 256 + k);
    own &= near(bufIn[k * 2], 0.3f * sinf(ph * 0.03f)) && near(bufIn[k * 2 + 1], bufIn[k * 2]);
    own &= near(bufIn2[k * 2], 0.3f * sinf(ph * 0.05f)) && near(bufIn2[k * 2 + 1], 0.3f * sinf(ph * 0.06f));
    ok &= rt_check("each voice its own input: A mono 3 to both sides, B 5-6", own);
    io.in_ch = 4;
    rt_plan(&io.pl, &r, 4, 8, 0, 0);
    rt_run(&io, 2, got, dev);
    ok &= rt_check("B's 5-6 on a 4 ch input: B hears nothing", live_in[0] == bufIn && live_in[1] == NULL);

    printf("routetest: %s\n", ok ? "all good" : "FAILED");
    return !ok;
}

/* --jumptest: the click check finds a click in a clean tone, and nothing in a tone, a square wave or a
 * crushed sound */
int jump_test(void)
{
    static int16_t b[48000 * 2];
    int n = 48000;
    uint32_t seg[4];
    for (int k = 0; k < 4; k++) {
        for (int i = 0; i < n; i++) {
            double ph = 2 * M_PI * 220.0 * i / 48000.0, x;
            if (k == 2) x = sin(ph) > 0 ? 0.5 : -0.5;                    /* square */
            else if (k == 3) x = 0.5 * sin(ph);                           /* crushed below */
            else x = 0.4 * sin(ph);
            if (k == 3) x = floor(x * 8.0) / 8.0;
            if (k == 1 && i == 30000) x += 0.5;                          /* one sample off: a click */
            b[i * 2] = b[i * 2 + 1] = (int16_t)(x * 32767);
        }
        if (k >= 2) perf_audio_output(b, n); /* a second of it first: the switch to it is a jump of its own */
        uint32_t before = perf_jumps();
        perf_audio_output(b, n);
        seg[k] = perf_jumps() - before;
    }
    uint32_t j = seg[0] + seg[1] + seg[2] + seg[3];
    int ok = seg[0] == 0 && seg[1] == 1 && seg[2] == 0 && seg[3] == 0;
    printf("jumptest: a tone %u, the tone with a click %u, a square wave %u, a crushed tone %u (want 0 1 0 0): %s\n",
           seg[0], seg[1], seg[2], seg[3], ok ? "all good" : "FAILED");
    (void)j;
    return !ok;
}

#define LED_PREFIX "RS"
/* --ledtest [folder]: the Brick Pro's lights (ringleds.h) against a stand-in for the driver's folder */
int led_test(const char *out)
{
    /* the Brick Pro's LEDs (ringleds.h), against a stand-in for the driver's folder */
    char d[300], p[400], v[256];
    snprintf(d, sizeof d, "%s/led_anim", out);
    mkdir(d, 0755);
    static const char *const files[][2] = {
        {"frame_hex", "\n"}, {"effect_enable", "1\n"}, {"max_scale", "0\n"}, {"effect_lr", "4\n"},
        {"effect_rgb_hex_lr", "0000FF \n"}, {"effect_f1", "1\n"}, {"effect_rgb_hex_f1", "FF0000 \n"}};
    for (unsigned i = 0; i < sizeof files / sizeof files[0]; i++) {
        snprintf(p, sizeof p, "%s/%s", d, files[i][0]);
        FILE *f = fopen(p, "w");
        if (f)
            fputs(files[i][1], f), fclose(f);
}
    setenv(LED_PREFIX "_LED_DIR", d, 1);
    setenv(LED_PREFIX "_LED_FRAME", "1", 1);
    remove("ringleds_saved.txt");
#define LED_READ(name)                                                                                                 \
    do {                                                                                                               \
    snprintf(p, sizeof p, "%s/%s", d, name);                                                                       \
    FILE *f = fopen(p, "r");                                                                                       \
    v[0] = 0;                                                                                                      \
    if (f) {                                                                                                       \
        if (!fgets(v, sizeof v, f))                                                                                \
            v[0] = 0;                                                                                              \
        fclose(f);                                                                                                 \
    }                                                                                                              \
    } while (0)
    int opened = ringleds_open(LED_PREFIX, 0);
    LED_READ("effect_enable");
    int effects_off = atoi(v) == 0;
    LED_READ("max_scale");
    int bright = atoi(v) == 60;
    /* full scale on the left channel, silence on the right */
    static int16_t s[256 * 2];
    for (int i = 0; i < 256; i++)
        s[i * 2] = i & 1 ? 32000 : -32000, s[i * 2 + 1] = 0;
    ringleds_audio(s, 256);
    /* the left stick up, the right stick right, the bar's first beat */
    ringleds_update(0.f, 1.f, 0x46b4ff, 1.f, 0.f, 0xff2030, 1, 0, 120.f, 0, 0);
    LED_READ("frame_hex");
    unsigned c[23] = {0};
    int n = 0;
    for (char *q = v; n < 23 && *q;) {
        char *e;
        unsigned long x = strtoul(q, &e, 16);
        if (e == q)
            break;
        c[n++] = (unsigned)x, q = e;
}
    /* the left ring's upper corners (11 and 14) lit, the lower dark; the right ring's right corners (17, 18) */
    int rings = n == 23 && c[10] && c[13] && !c[11] && !c[12] && !c[14] && !c[15] && c[16] && c[17] &&
                (c[10] & 0xff) > (c[10] >> 16) && (c[16] >> 16) > (c[16] & 0xff);
    /* the bar: the left channel all the way out (LEDs 4 .. 1, red at the end), the right dark */
    int bar = c[0] == 0xff2010 && c[3] && !c[4] && !c[5] && !c[6] && !c[7];
    int beat = c[18] && c[19] && c[20] && c[21] && (c[18] >> 16) > (c[18] & 0xff), others = !c[8] && !c[9] && !c[22];
    /* the shoulders as the app sets them: L1 a colour, R1 dark, L2 and R2 still the beat */
    ringleds_shoulders(0x123456, RINGLEDS_BEAT, 0, RINGLEDS_BEAT);
    ringleds_update(0.f, 1.f, 0x46b4ff, 1.f, 0.f, 0xff2030, 1, 0, 120.f, 0x00ff00, 0);
    LED_READ("frame_hex");
    unsigned c2[23] = {0};
    n = 0;
    for (char *q = v; n < 23 && *q;) {
        char *e;
        unsigned long x = strtoul(q, &e, 16);
        if (e == q)
            break;
        c2[n++] = (unsigned)x, q = e;
    }
    int own = n == 23 && c2[18] == 0x123456 && c2[19] == c[19] && c2[20] == c[20] && !c2[21] && c2[9] == 0x00ff00;
    ringleds_shoulders(RINGLEDS_BEAT, RINGLEDS_BEAT, RINGLEDS_BEAT, RINGLEDS_BEAT);
    ringleds_close();
    LED_READ("frame_hex");
    int dark = !strncmp(v, "000000 000000", 13);
    LED_READ("effect_enable");
    int back = atoi(v) == 1;
    LED_READ("effect_rgb_hex_lr");
    back &= !strncmp(v, "0000FF", 6);
    LED_READ("effect_lr");
    back &= atoi(v) == 4;
    LED_READ("max_scale");
    back &= atoi(v) == 0;
    back &= access("ringleds_saved.txt", F_OK) != 0;
    printf("leds: driven %d, effects off %d, bright %d; rings point with the sticks %d, level bar %d, beat on the "
           "shoulders %d, the rest dark %d; shoulders and F1 as the app sets them %d; given back (dark frame, effects on): %d\n",
           opened, effects_off, bright, rings, bar, beat, others, own, dark && back);
    unsetenv(LED_PREFIX "_LED_FRAME");
        int good = opened && effects_off && bright && rings && bar && beat && others && own && dark && back;
    printf("ledtest: %s\n", good ? "all good" : "FAILED");
    return !good;
}


/* --featuretest: undo / redo, scenes on the bar line, the sequence, freeze, hops, the favourites, recording, PLAY's
 * pop-ups, help and quitting. No sound device, no network: the synth run here as the callback runs it. */
/* ---- HLS for the tests: a TS packet, and the demuxer's output gathered */
static unsigned char ts_out[4096];
static int ts_out_n;
static int ts_take(void *ctx, const uint8_t *p, int n)
{
    (void)ctx;
    if (ts_out_n + n <= (int)sizeof ts_out) memcpy(ts_out + ts_out_n, p, n), ts_out_n += n;
    return 0;
}
static void ts_pkt(unsigned char *k, int pid, int pusi, const unsigned char *pay, int n)
{
    memset(k, 0xff, 188);
    k[0] = 0x47, k[1] = (unsigned char)((pusi ? 0x40 : 0) | pid >> 8), k[2] = (unsigned char)pid;
    if (n >= 184) { k[3] = 0x10; memcpy(k + 4, pay, 184); return; }
    k[3] = 0x30, k[4] = (unsigned char)(183 - n);
    if (k[4]) k[5] = 0;
    memcpy(k + 188 - n, pay, n);
}

static int rd24s(const unsigned char *p) /* a 24-bit little-endian sample */
{
    int v = p[0] | p[1] << 8 | p[2] << 16;
    return v & 0x800000 ? v - 0x1000000 : v;
}
/* a full card: until card_full(0), every write to a file fails */
static void card_full(int on)
{
    static struct rlimit was;
    fflush(stdout), fflush(stderr);
    if (on) {
        struct rlimit none;
        signal(SIGXFSZ, SIG_IGN);
        getrlimit(RLIMIT_FSIZE, &was);
        none = was, none.rlim_cur = 0;
        setrlimit(RLIMIT_FSIZE, &none);
    } else setrlimit(RLIMIT_FSIZE, &was);
}
static size_t file_text(const char *path, char *buf, size_t cap)
{
    FILE *f = fopen(path, "r");
    size_t n = f ? fread(buf, 1, cap - 1, f) : 0;
    if (f) fclose(f);
    buf[n] = 0;
    return n;
}

static int ft_check(const char *what, int ok) { printf("featuretest %s: %d\n", what, ok); return ok; }
static void ft_run_to(double pos) /* the synth on to the 16th `pos`, the main thread's scenes_update between blocks */
{
    static float z[512 * 2], o[512 * 2];
    for (int guard = 0; synth_position(syn) < pos && guard < 100000; guard++) {
        synth_process(syn, z, z, o, 512);
        scenes_update();
    }
}
static long ft_size(const char *p)
{
    struct stat st;
    return stat(p, &st) ? -1 : (long)st.st_size;
}
/* how much of a stretch of stereo sound is at hz: 0 none .. 1 a sine that loud */
static float ft_tone(const float *x, int n, double hz)
{
    double c = 0, s = 0;
    for (int i = 0; i < n; i++) {
        double a = 2 * M_PI * hz * i / 48000, w = 0.5 - 0.5 * cos(2 * M_PI * i / n), v = 0.5 * (x[i * 2] + x[i * 2 + 1]);
        c += w * v * cos(a), s += w * v * sin(a);
    }
    return (float)(4 * sqrt(c * c + s * s) / n);
}
static float ft_rms(const float *x, int n)
{
    double e = 0;
    for (int i = 0; i < n * 2; i++) e += x[i] * x[i];
    return (float)sqrt(e / (n * 2));
}
/* n frames of the engine, with x on both voices' stations (NULL: silence, as when a station is lost) */
static void ft_play(const float *x, float *out, int n)
{
    static const float z[512 * 2];
    for (int i = 0; i + 512 <= n; i += 512) synth_process(syn, x ? x + i * 2 : z, x ? x + i * 2 : z, out + i * 2, 512);
}
/* steps set by hand: what is heard of them, the pop-up's buttons, undo, the scenes and the files */
static void ft_plain(int mode);
static int steps_test(const char *dir)
{
    enum { N = 48000 * 4 / 512 * 512 };
    float *in = malloc(N * 2 * sizeof *in), *a = calloc(N * 2, sizeof *a), *b = calloc(N * 2, sizeof *b);
    int ok = in && a && b;
    if (!ok) return 0;
    for (int i = 0; i < N * 2; i++) in[i] = 0.3f * sinf(2 * (float)M_PI * 220 * (i / 2) / 48000);

    /* the same steps by hand as the Euclidean pattern: the same sound to the bit, random numbers and all */
    Synth *was = syn;
    for (int k = 0; k < 2; k++) {
        syn = synth_create(audio_rate);
        for (int q = 0; q < SEQ_COUNT; q++) synth_set_param(syn, SEQ_PARAM(q, 0), 1);
        if (k)
            for (int q = 0; q < SEQ_COUNT; q++) {
                SqLane l = {.own = 1};
                for (int i = 0; i < 16; i++) l.on |= (uint32_t)synth_hit(syn, q, i) << i;
                synth_set_steps(syn, q, &l);
            }
        ft_play(in, k ? b : a, N);
        if (!k) synth_destroy(syn);
    }
    ok &= ft_check("a pattern's own steps set by hand sound the same", !memcmp(a, b, N * 2 * sizeof *a) && ft_rms(a, N) > 0.001f);

    /* voice A alone, 16ths at 120 (6000 frames each): step 0 plain, step 4 at half level, step 8 never on this pass, 12 short */
    ft_plain(OSC_LIVE);
    synth_set_param(syn, P_BPM, 120), synth_set_param(syn, P_B_LEVEL, 0), synth_set_param(syn, P_CROSS_LEVEL, 0), synth_set_param(syn, P_AUTO_LEVEL, 0);
    synth_set_param(syn, P_A_RATE, 1), synth_set_param(syn, P_A_LENGTH, 0.9f), synth_set_param(syn, P_A_ATTACK, 0.002f), synth_set_param(syn, P_A_RELEASE, 0.005f);
    synth_set_param(syn, SEQ_PARAM(SEQ_A, 1), 16), synth_set_param(syn, SEQ_PARAM(SEQ_A, 0), 1);
    SqLane l = {.own = 1, .on = 0x1111};
    l.lock[4][SL_LEVEL] = -10, l.lock[8][SL_WHEN] = SQ_COND_2OF2, l.lock[12][SL_LENGTH] = 2;
    synth_set_steps(syn, SEQ_A, &l);
    ft_play(in, a, N); /* two bars: the levels settle in the first */
    double pos = synth_position(syn);
    float lv[2][16] = {{0}}, tail[2] = {0};
    for (int k = 0; k < 2; k++) { /* two passes, 1:2 and 2:2 being one each */
        double from = ceil(pos / 16 + 1e-6) * 16 + 16 * k;
        for (int i = 0; i < 16; i++) {
            while (synth_position(syn) < from + i + 0.15) ft_play(in, b, 512);
            ft_play(in, b, 1024);
            lv[k][i] = ft_rms(b, 1024);
            if (i == 12) { while (synth_position(syn) < from + i + 0.6) ft_play(in, b, 512); ft_play(in, b, 512); tail[k] = ft_rms(b, 512); }
        }
    }
    float full = lv[0][0];
    ok &= ft_check("a step's level, length and condition are heard, and only its", full > 0.01f && fabsf(lv[0][4] / full - 0.5f) < 0.1f &&
                   (lv[0][8] > full * 0.8f) != (lv[1][8] > full * 0.8f) && fminf(lv[0][8], lv[1][8]) < full * 0.02f &&
                   tail[0] < full * 0.05f && lv[0][2] < full * 0.02f && lv[1][0] > full * 0.8f);

    /* the pop-up: START + Y on ring B, the first edit keeps the beat */
    synth_set_steps(syn, SEQ_B, &(SqLane){0});
    ui.cell = SEQ_B, steps_open(), steps_button(B_A); /* A on a rhythm that's off turns it on, and no more */
    int woke = (int)synth_get_param(syn, SEQ_PARAM(SEQ_B, 0)) == 1 && !synth_steps(syn, SEQ_B)->own;
    steps_button(B_MENU);
    undo_sync(), undo_watch(10000);
    ui.screen = SCR_PLAY, ui.rings = 1, ui.overlay = OV_NONE, ui.cell = SEQ_B, ui.stage = -1;
    memset(ui.held, 0, sizeof ui.held);
    int steps = (int)synth_get_param(syn, SEQ_PARAM(SEQ_B, 1)), pat = 0;
    for (int i = 0; i < steps; i++) pat |= synth_hit(syn, SEQ_B, i) << i;
    button(B_START, 1, 0), button(B_Y, 1, 0), button(B_Y, 0, 0), button(B_START, 0, 0);
    int open = ui.overlay == OV_STEPS && !synth_steps(syn, SEQ_B)->own;
    button(B_A, 1, 0), button(B_A, 0, 0);
    const SqLane *sb = synth_steps(syn, SEQ_B);
    int kept = sb->own && (int)sb->on == (pat ^ 1) && synth_hits(syn, SEQ_B) == __builtin_popcount(pat ^ 1);
    undo_watch(10100);
    int run = synth_running(syn);
    button(B_START, 1, 0), button(B_START, 0, 1);
    int toggled = synth_running(syn) != run && ui.overlay == OV_STEPS;
    synth_set_running(syn, run);
    button(B_MENU, 1, 0), button(B_Y, 1, 0), button(B_Y, 0, 0), button(B_MENU, 0, 0);
    int helped = ui.overlay == OV_HELP;
    help_input(B_X);
    helped &= ui.overlay == OV_STEPS;
    undo_do();
    int undone = !synth_steps(syn, SEQ_B)->own;
    redo_do();
    undone &= synth_steps(syn, SEQ_B)->own;
    button(B_START, 1, 0), button(B_Y, 1, 0), button(B_Y, 0, 0), button(B_START, 0, 0);
    ok &= ft_check("START + Y: the step editor on that ring, the beat kept, START plays, help, undo and redo, START + Y closes",
                   woke && open && kept && toggled && helped && undone && ui.overlay == OV_NONE && ui.cell == SEQ_B);

    /* on PLAY: X leaves them, Y rolls them, L2 + Y turns them; and even again */
    uint32_t on = synth_steps(syn, SEQ_B)->on;
    on_press(B_X);
    int left = synth_steps(syn, SEQ_B)->on == on;
    ui.held[B_L2] = 1, on_press(B_Y), ui.held[B_L2] = 0;
    int turned = synth_steps(syn, SEQ_B)->own && synth_steps(syn, SEQ_B)->on != on && synth_hits(syn, SEQ_B) == __builtin_popcount(on);
    int rolled = 0;
    for (int i = 0; i < 8; i++) { uint32_t o = synth_steps(syn, SEQ_B)->on; on_press(B_Y); rolled |= synth_steps(syn, SEQ_B)->on != o; }
    rolled &= synth_steps(syn, SEQ_B)->own;
    int hits = synth_hits(syn, SEQ_B);
    steps_open();
    ui.held[B_L2] = 1, steps_button(B_A), ui.held[B_L2] = 0;
    int even = !synth_steps(syn, SEQ_B)->own && (int)synth_get_param(syn, SEQ_PARAM(SEQ_B, 2)) == hits && synth_hits(syn, SEQ_B) == hits;
    steps_button(B_MENU);
    ok &= ft_check("a ring on steps: X leaves it, L2 + Y turns it, Y rolls it, L2 + A in the editor makes it even", left && turned && rolled && even);

    /* the scenes keep them, bring them in on the bar line, and scenes.txt has them; a scene without them clears them */
    Snap keep[2] = {scenes[0], scenes[1]};
    int cur = scene_cur;
    synth_set_steps(syn, SEQ_A, &l);
    scene_save(0);
    SqLane none = {0};
    synth_set_steps(syn, SEQ_A, &none);
    scene_save(1);
    synth_set_running(syn, 1);
    scn.glide = 0;
    scene_recall(0);
    int early = !synth_steps(syn, SEQ_A)->own;
    ft_run_to(ceil(synth_position(syn) / 16 + 1e-9) * 16 + 1);
    int came = !memcmp(synth_steps(syn, SEQ_A), &l, sizeof l);
    scenes_save();
    memset(scenes[0].steps, 0, sizeof scenes[0].steps);
    scenes_load(dir);
    int filed = !memcmp(&scenes[0].steps[SEQ_A], &l, sizeof l) && !scenes[1].steps[SEQ_A].own;
    scene_recall(1);
    ft_run_to(ceil(synth_position(syn) / 16 + 1e-9) * 16 + 1);
    int went = !synth_steps(syn, SEQ_A)->own;
    scenes[0] = keep[0], scenes[1] = keep[1], scene_cur = cur;
    ok &= ft_check("a scene keeps its steps, brings them in on the bar line, and scenes.txt has them", early && came && filed && went);

    char buf[SEQ_COUNT * SQ_TEXT];
    SqLane six[SEQ_COUNT] = {0}, back[SEQ_COUNT] = {0};
    int none_len = steps_print(six, buf, sizeof buf);
    six[SEQ_SX] = l;
    steps_print(six, buf, sizeof buf);
    buf[strcspn(buf, "\n")] = 0;
    char *eq = strchr(buf, '=');
    int file = none_len == 0 && eq && (*eq = 0, steps_read(back, buf, eq + 1)) && !memcmp(six, back, sizeof six) && !steps_read(back, "tone", "1");
    ok &= ft_check("settings.cfg's steps lines: none for the Euclidean, the same again for the rest", file);
    synth_destroy(syn);
    syn = was;
    undo_sync();
    free(in), free(a), free(b);
    return ok;
}

/* a voice alone, dry and level: nothing but its engine in the way */
static void ft_plain(int mode)
{
    synth_clean(syn);
    static float o[4096 * 2];
    ft_play(NULL, o, 4096);
    synth_set_param(syn, P_AUTO_LEVEL, 0), synth_set_param(syn, P_VOLUME, 0), synth_set_param(syn, P_A_PAN, 0);
    synth_set_param(syn, P_B_MUTE, 1), synth_set_param(syn, P_A_MODE, (float)mode);
    synth_set_param(syn, P_A_SIZE, 2700), synth_set_param(syn, P_BPM, 120);
}

/* the pads, the held moment and the strings */
static int pads_test(void)
{
    enum { SEC = 48000, N = 4 * SEC / 512 * 512 };
    static const float hit_at[6] = {0.31f, 0.92f, 1.40f, 2.05f, 2.66f, 3.31f}, hit_hz[6] = {300, 700, 450, 1100, 600, 900};
    float *in = calloc(N * 2, sizeof *in), *out = calloc(N * 2, sizeof *out);
    Pad got[PADS] = {{0}};
    int ok = in && out;
    if (!ok) return 0;
    for (int i = 0; i < N; i++) { /* six words over a little noise */
        float v = 0.002f * ((float)rand() / (float)RAND_MAX - 0.5f);
        for (int h = 0; h < 6; h++) {
            float t = (float)i / SEC - hit_at[h];
            if (t >= 0 && t < 0.28f) v += 0.3f * sinf(2 * (float)M_PI * hit_hz[h] * t) * sinf((float)M_PI * fminf(1, t / 0.02f) / 2) * (1 - t / 0.28f);
        }
        in[i * 2] = in[i * 2 + 1] = v;
    }
    int n = pads_cut(in, N, SEC, got, 6), right = n == 6;
    for (int k = 0; k < n; k++) { /* each is its word, from the start of it, without the gap after */
        float a = ft_tone(got[k].x + 960 * 2, 4800, hit_hz[k]), b = ft_tone(got[k].x + 960 * 2, 4800, hit_hz[(k + 1) % 6]);
        right &= a > 0.3f && b < 0.1f * a && got[k].len > SEC / 5 && got[k].len < SEC * 2 / 5;
        right &= ft_rms(got[k].x, 240) < 0.2f && got[k].x[0] == 0 && fabsf(got[k].x[got[k].len * 2 - 1]) < 0.001f;
    }
    ok &= ft_check("a cut finds the six words, each from its start, without the gap after", right);
    for (int k = 0; k < n; k++) free(got[k].x);
    memset(out, 0, N * 2 * sizeof *out);
    ok &= ft_check("silence cuts nothing", pads_cut(out, N, SEC, got, 8) == 0);

    /* on the engine: choosing PADS cuts them, the rhythm plays them in turn, whatever becomes of the station */
    memset(ui.held, 0, sizeof ui.held);
    ui.screen = SCR_PLAY, ui.rings = 1, ui.overlay = OV_NONE, ui.cell = SEQ_A;
    ft_plain(OSC_LIVE);
    ft_play(in, out, N);
    set_engine(0, OSC_PADS);
    synth_set_param(syn, P_A_GATE_ON, 1), synth_set_param(syn, P_A_GATE_STEPS, 4), synth_set_param(syn, P_A_GATE_PULSES, 4);
    synth_set_param(syn, P_A_RATE, 7), synth_set_param(syn, P_A_CHANCE, 1), synth_set_param(syn, P_A_SIZE, 300);
    int seen[12], ns = 0;
    float loud = 1;
    synth_tap_reset(syn);
    for (int b = 0; b < 10; b++) { /* ten beats at 120 */
        ft_play(NULL, out, 4608);
        loud = fminf(loud, ft_rms(out, 4096));
        seen[ns++] = synth_pad_playing(syn, 0, NULL);
        ft_play(NULL, out, 23552 - 4608 + (b % 2 ? 512 : 0) + (b % 8 == 0 ? 512 : 0));
    }
    int turn = pads_filled() == 8;
    for (int k = 1; k < ns; k++) turn &= seen[k] == (seen[k - 1] + 1) % 8;
    ok &= ft_check("a voice on PADS plays them in turn on its pulses, with the station lost", turn && loud > 0.01f);
    synth_set_param(syn, P_A_PAD, 3);
    ft_play(NULL, out, 48128);
    ok &= ft_check("Pads set to one plays that one", synth_pad_playing(syn, 0, NULL) == 2 || synth_pad_playing(syn, 0, NULL) < 0);
    synth_set_param(syn, P_A_GATE_ON, 0); /* the rhythm off: it comes round again by itself */
    ft_play(NULL, out, 96256);
    ok &= ft_check("with the rhythm off a pad repeats", synth_pad_playing(syn, 0, NULL) == 2 && ft_rms(out + 48128 * 2, 48128) > 0.01f);

    /* the pop-up: keep one (locked), cut the rest, put them back */
    synth_set_param(syn, P_A_PAD, 0);
    ft_play(in, out, N);
    const float *p0 = synth_pad(syn, 0)->x, *p5 = synth_pad(syn, 5)->x;
    button(B_START, 1, 0), button(B_X, 1, 0), button(B_X, 0, 0), button(B_START, 0, 0);
    int open = ui.overlay == OV_PADS;
    on_press(B_X);
    const float *kept = synth_pad(syn, 0)->x;
    on_press(B_Y);
    int cut = synth_pad(syn, 0)->x == kept && kept != p0 && synth_pad(syn, 5)->x != p5 && pads_locked == 1;
    const float *c5 = synth_pad(syn, 5)->x;
    ui.held[B_L2] = 1;
    on_press(B_Y);
    int back = synth_pad(syn, 5)->x == p5;
    on_press(B_Y);
    back &= synth_pad(syn, 5)->x == c5 && synth_pad(syn, 0)->x == kept;
    ui.held[B_L2] = 0;
    synth_set_param(syn, P_A_LEVEL, 0);
    ft_play(NULL, out, 9728);
    float quiet = ft_rms(out + 4096 * 2, 4096);
    on_press(B_A);
    ft_play(NULL, out, 9728);
    int heard = quiet < 1e-4f && ft_rms(out, 9728) > 1e-3f && synth_pad_playing(syn, 2, NULL) == 0;
    help_open();
    help_input(B_X);
    int helped = ui.overlay == OV_PADS;
    on_press(B_B);
    ok &= ft_check("START + X: X keeps a pad and locks it, Y cuts the rest, L2 + Y puts them back, A plays one, help, B closes",
                   open && cut && back && heard && helped && ui.overlay == OV_NONE);

    /* swapped, stopped and restarted in full flow: no step bigger than the sound's own */
    synth_set_param(syn, P_A_LEVEL, 1);
    Pad tone[2] = {{0}};
    for (int k = 0; k < 2; k++) {
        tone[k].x = malloc(SEC * 2 * sizeof(float)), tone[k].len = SEC;
        for (int i = 0; i < SEC * 2; i++) tone[k].x[i] = 0.5f * cosf(2 * (float)M_PI * 110 * (i / 2) / SEC + k * 2.5f);
    }
    synth_pad_swap(syn, 4, &tone[0]);
    synth_pad_play(syn, 4);
    synth_set_param(syn, P_A_MUTE, 1);
    float worst = 0, last = 0;
    for (int b = 0; b < 40; b++) {
        ft_play(NULL, out, 1024);
        if (b % 9 == 4) synth_pad_swap(syn, 4, &tone[1]);
        if (b % 13 == 7) synth_pad_play(syn, 4);
        for (int i = 0; i < 1024; i++) {
            if (b > 1) worst = fmaxf(worst, fabsf(out[i * 2] - last));
            last = out[i * 2];
        }
    }
    if (worst > 0.03f) printf("  the biggest step: %.4f\n", worst);
    ok &= ft_check("swapping and restarting a pad as it plays doesn't click", worst <= 0.03f);
    synth_pad_swap(syn, 4, &tone[0]);
    free(tone[0].x), free(tone[1].x);
    synth_set_param(syn, P_A_MUTE, 0);

    /* the files */
    pads_flush(0);
    char path[PATH_MAX + 32];
    int files = 0, same = 1;
    for (int i = 0; i < PADS; i++) {
        const Pad *p = synth_pad(syn, i);
        Pad q = {0};
        snprintf(path, sizeof path, "%s/pads/%d.wav", app_dir, i + 1);
        if (!pad_load(path, SEC, &q)) continue;
        files++;
        same &= i == 4 || q.len == p->len; /* (4 was swapped behind its back, above) */
        for (int k = 0; k < q.len * 2 && i != 4 && same; k++) same = fabsf(q.x[k] - p->x[k]) < 1e-4f;
        free(q.x);
    }
    snprintf(path, sizeof path, "%s/pads/1.wav", app_dir);
    Pad half = {0};
    int rates = pad_load(path, SEC / 2, &half) && abs(half.len * 2 - synth_pad(syn, 0)->len) < 4;
    free(half.x);
    FILE *f = fopen(path, "r+b");
    if (f) fseek(f, 40, SEEK_SET), fwrite("\xff\xff\xff\xff", 4, 1, f), fclose(f); /* a length that is a lie */
    int lie = pad_load(path, SEC, &half) && half.len <= PAD_MAX;
    free(half.x), half = (Pad){0};
    if (truncate(path, 30)) {}
    int bad = !pad_load(path, SEC, &half);
    ok &= ft_check("the pads' files come back as they were, at any rate; a damaged one is let be", files == 8 && same && rates && lie && bad);

    /* a held moment: a chord on the station, then the station gone, and an octave up */
    ft_plain(OSC_LIVE);
    for (int i = 0; i < N; i++) {
        float t = (float)i / SEC, l = 0.2f * sinf(2 * (float)M_PI * 220 * t), r = 0.1f * sinf(2 * (float)M_PI * 554 * t);
        in[i * 2] = l + r, in[i * 2 + 1] = l + r;
    }
    ft_play(in, out, SEC / 512 * 512);
    float rms0 = ft_rms(out + SEC, SEC / 4);
    synth_set_param(syn, P_A_FREEZE_AS, FREEZE_MOMENT);
    ui.held[B_L2] = 1;
    on_press(B_L1);
    ui.held[B_L2] = 0;
    ft_play(NULL, out, N);
    float rms1 = ft_rms(out + SEC * 2, SEC * 2), lo = 0, hi = 0, off = 0;
    for (int k = 0; k < 8; k++) { /* (it shimmers: over several looks) */
        const float *x = out + (SEC + k * 12000) * 2;
        lo += ft_tone(x, 12000, 220), hi += ft_tone(x, 12000, 554), off += ft_tone(x, 12000, 370);
    }
    int held = fabsf(20 * log10f(rms1 / rms0)) < 2.5f && lo > 3 * off && hi > 1.5f * off && lo > hi;
    synth_set_param(syn, P_A_TUNE, 12);
    ft_play(NULL, out, N);
    float up = 0, old = 0;
    for (int k = 0; k < 8; k++) up += ft_tone(out + (SEC + k * 12000) * 2, 12000, 440), old += ft_tone(out + (SEC + k * 12000) * 2, 12000, 220);
    if (!held || up < 5 * old) printf("  held %.4f of %.4f; 220 %.3f 554 %.3f between %.3f; up %.3f old %.3f\n", rms1, rms0, lo, hi, off, up, old);
    ok &= ft_check("Freeze As THIS MOMENT holds a chord as loud as it was with the station gone, and Pitch plays it", held && up > 5 * old);
    synth_set_param(syn, P_A_TUNE, 0), synth_set_param(syn, P_A_FREEZE, 0);
    ft_play(NULL, out, 48128);
    ok &= ft_check("and lets go", ft_rms(out + 24064 * 2, 24064) < 1e-4f);

    /* the strings: noise sets the chord ringing, and it dies away in about Ring */
    ft_plain(OSC_LIVE);
    ui.octave = 0;
    synth_set_param(syn, P_ROOT, 9);
    set_pitch();
    synth_set_param(syn, P_STRINGS, 1), synth_set_param(syn, P_STR_CHORD, 2), synth_set_param(syn, P_STR_RING, 4000);
    ft_play(NULL, out, 48128);
    for (int i = 0; i < N * 2; i++) in[i] = i < SEC ? 0.3f * ((float)rand() / (float)RAND_MAX - 0.5f) : 0;
    ft_play(in, out, N);
    const float *x = out + SEC * 2;
    float a1 = ft_tone(x, SEC, 110), a3 = ft_tone(x, SEC, 138.6), between = ft_tone(x, SEC, 123.5), minor = ft_tone(x, SEC, 130.8);
    float e1 = ft_rms(out + SEC * 2, SEC / 2), e2 = ft_rms(out + SEC * 6, SEC / 2);
    int rings = a1 > 4 * between && a3 > 4 * minor && e2 < 0.4f * e1 && e2 > 0.003f * e1;
    if (!rings) printf("  A %.4f C# %.4f B %.4f C %.4f; %.4f then %.4f\n", a1, a3, between, minor, e1, e2);
    ok &= ft_check("the strings ring an A major chord after a burst of noise, and die away", rings);
    synth_set_param(syn, P_STRINGS, 0), synth_set_param(syn, P_ROOT, 0), set_pitch();
    ft_play(NULL, out, 48128);
    ok &= ft_check("Strings at 0 is silent again", ft_rms(out + 24064 * 2, 24064) < 1e-5f);
    free(in), free(out);
    pads_locked = 0;
    return ok;
}

/* the dial's static alone: out of the way in tune, a whistle where it should be, and nothing left behind it */
static int dial_test(void)
{
    enum { N = 48000 };
    float *a = malloc(sizeof(float) * N * 2), *b = malloc(sizeof(float) * N * 2);
    Dial d = {.rng = 1};
    for (int i = 0; i < N * 2; i++) a[i] = b[i] = 0.3f * sinf(2 * (float)M_PI * 440 * (float)(i / 2) / 48000);
#define DIAL(amount, off, beat, quick) \
    do { \
        memcpy(a, b, sizeof(float) * N * 2); \
        for (int i = 0; i < N; i += 240) dial_process(&d, a + i * 2, 240, 48000, amount, off, beat, quick); \
    } while (0)
    DIAL(1, 0, 0.5f, 0);
    int clean = !memcmp(a, b, sizeof(float) * N * 2);
    DIAL(0, 1, 0.5f, 0);
    clean &= !memcmp(a, b, sizeof(float) * N * 2);
    int ok = ft_check("Dial Static: in tune, or at 0, the radio is untouched", clean);
    DIAL(1, 1, 0.5f, 0);
    const float *x = a + N; /* its second half */
    float rms = ft_rms(x, N / 2), whistle = 0, beside = 0, station = ft_tone(x, N / 2, 440), peak = 0;
    for (int hz = 1270; hz <= 1330; hz += 2) whistle = fmaxf(whistle, ft_tone(x, N / 2, hz));
    for (int hz = 1570; hz <= 1630; hz += 2) beside = fmaxf(beside, ft_tone(x, N / 2, hz));
    for (int i = 0; i < N * 2; i++) peak = fmaxf(peak, fabsf(a[i]));
    printf("  static %.3f, peak %.2f, whistle %.4f beside %.4f, the station %.4f\n", rms, peak, whistle, beside, station);
    ok &= ft_check("off the station: static and a whistle, no louder than radio, the station gone",
                   rms > 0.04f && rms < 0.2f && peak < 1.0f && whistle > 4 * beside && station < 0.02f);
    DIAL(0.5f, 1, 0.5f, 0);
    ok &= ft_check("at 50% half the station is heard through it", fabsf(ft_tone(x, N / 2, 440) - 0.15f) < 0.02f);
    DIAL(1, 0, 0, 0);
    ok &= ft_check("back in tune: the radio sample for sample after 25 ms", !memcmp(a + 1440 * 2, b + 1440 * 2, sizeof(float) * (N - 1440) * 2));
    DIAL(1, 1, 0.5f, 0);
    DIAL(1, 0, 0, 1);
    ok &= ft_check("and in RAW after 5 ms", !memcmp(a + 480 * 2, b + 480 * 2, sizeof(float) * (N - 480) * 2));
#undef DIAL
    free(a), free(b);
    return ok;
}

int feature_test(void)
{
    pn_init(&ui.nav);
    audio_rate = 48000;
    syn = synth_create(audio_rate);
    int ok = 1;
    char dir[] = "/tmp/rs_featuretest_XXXXXX";
    if (!mkdtemp(dir)) { perror("mkdtemp"); return 1; }
    snprintf(app_dir, sizeof app_dir, "%s", dir);
    snprintf(stations_path, sizeof stations_path, "%s/stations.txt", dir);
    snprintf(settings_path, sizeof settings_path, "%s/settings.cfg", dir);
    scenes_load(dir);
    { /* a first start: the eight starting points in the scenes; each one's macros are what it shows off */
        int all = 1;
        for (int k = 0; k < SCENES; k++) all &= scenes[k].used;
        Snap s;
        factory_snap(2, &s);
        ok &= ft_check("a first start has the starting points in the scenes",
                       all && !strcmp(scenes[1].name, "Tape Ghost") && scenes[1].p[P_M_DRIFT] > 0.5f &&
                           fabsf(s.p[P_M_CHOP] - 0.65f) < 1e-4f && (int)s.p[P_A_GATE_STEPS] == 16 &&
                           scenes[0].p[P_M_CHOP] == 0);
        /* each tunes its voices to the kinds it suits (Numbers Station: a voice through a sound), not a dead one */
        static StationList keep;
        keep = stations;
        stations.count = 0;
        stations_add(&stations, "talk", "http://t/1", CAT_VOICE);
        stations_add(&stations, "drone", "http://d/1", CAT_SOUND);
        int dead = stations_add(&stations, "drone 2", "http://d/2", CAT_SOUND);
        stations.items[dead].dead = 1;
        int kinds = 1;
        for (int k = 0; k < 8; k++) {
            factory_snap(3, &s);
            kinds &= !strcmp(s.url[0], "http://t/1") && !strcmp(s.url[1], "http://d/1");
        }
        factory_snap(0, &s); /* Start Here keeps the stations */
        kinds &= !s.url[0][0] && !s.url[1][0];
        factory_snap(1, &s); /* Tape Ghost wants music: there is none, so it keeps them */
        kinds &= !s.url[0][0];
        stations = keep;
        ok &= ft_check("a starting point picks stations of its kinds (not a dead one), or keeps them", kinds);
        memset(scenes, 0, sizeof scenes); /* (the tests below start from none) */
    }

    /* undo / redo */
    synth_set_param(syn, P_ECHO, 0.2f);
    undo_push("a test");
    synth_set_param(syn, P_ECHO, 0.6f);
    undo_do();
    float u1 = synth_get_param(syn, P_ECHO);
    redo_do();
    float r1 = synth_get_param(syn, P_ECHO);
    undo_do();
    ok &= ft_check("undo puts a setting back, redo does it again", fabsf(u1 - 0.2f) < 1e-4f && fabsf(r1 - 0.6f) < 1e-4f &&
                   fabsf(synth_get_param(syn, P_ECHO) - 0.2f) < 1e-4f && redo_count() == 1);
    undo_push("another");
    ok &= ft_check("something new forgets the redo", redo_count() == 0 && undo_count() == 1);

    { /* the macros and the input followers: over the top of the settings, which stay as they are */
        static float z[512 * 2], o[512 * 2];
        synth_set_param(syn, P_FOLD, 0.1f);
        synth_set_param(syn, P_M_DIRT, 1);
        synth_process(syn, z, z, o, 512);
        int dirt = synth_played_param(syn, P_FOLD) > 0.6f && synth_played_param(syn, P_CRUSH) > 0.5f &&
                   fabsf(synth_get_param(syn, P_FOLD) - 0.1f) < 1e-6f;
        synth_set_param(syn, P_M_DIRT, 0);
        synth_process(syn, z, z, o, 512);
        dirt &= fabsf(synth_played_param(syn, P_FOLD) - 0.1f) < 1e-6f && synth_played_param(syn, P_CRUSH) == 0;
        synth_set_param(syn, P_A_GATE_ON, 0);
        synth_set_param(syn, P_A_LENGTH, 0.8f);
        synth_set_param(syn, P_M_CHOP, 1);
        synth_process(syn, z, z, o, 512);
        int chop = (int)synth_played_param(syn, P_A_GATE_ON) && synth_played_param(syn, P_A_LENGTH) < 0.2f &&
                   (int)synth_played_param(syn, P_A_STUT_ON) && !(int)synth_get_param(syn, P_A_GATE_ON);
        synth_set_param(syn, P_M_CHOP, 0);
        synth_set_param(syn, P_A_GATE_ON, 1);
        ok &= ft_check("DIRT and CHOP move the sound, and back at 0, nothing under them changed", dirt && chop);
        synth_set_param(syn, P_F1_DEST, FD_AIR);
        synth_set_param(syn, P_F1_DEPTH, 1);
        synth_set_param(syn, P_F1_SPEED, 0);
        float space = synth_get_param(syn, P_SPACE);
        for (int k = 0; k < 6; k++) synth_set_follow(syn, 0, 1), synth_process(syn, z, z, o, 512);
        int loud = synth_played_param(syn, P_M_AIR) > 0.8f && synth_played_param(syn, P_SPACE) > space + 0.4f;
        for (int k = 0; k < 40; k++) synth_set_follow(syn, 0, 0), synth_process(syn, z, z, o, 512);
        int quiet = synth_played_param(syn, P_M_AIR) < 0.05f;
        synth_set_param(syn, P_F1_DEST, FD_A_LEVEL), synth_set_param(syn, P_F1_DEPTH, -1);
        for (int k = 0; k < 6; k++) synth_set_follow(syn, 0, 1), synth_process(syn, z, z, o, 512);
        int duck = synth_played_param(syn, P_A_LEVEL) < 0.1f * synth_get_param(syn, P_A_LEVEL);
        synth_set_param(syn, P_F1_DEST, FD_OFF);
        synth_set_follow(syn, 0, 0);
        ok &= ft_check("a follower plays AIR with the input's level, and ducks a voice with a negative depth",
                       loud && quiet && duck);
        /* the front page's macros: X more, A all or nothing, up to the voices */
        ui.screen = SCR_PLAY, ui.rings = 0, ui.overlay = OV_NONE, front_go(FR_MACROS, 2);
        int row = 1;
        on_press(B_X);
        float more = synth_get_param(syn, P_M_DIRT);
        on_press(B_A);
        float none = synth_get_param(syn, P_M_DIRT);
        on_press(B_A);
        float full = synth_get_param(syn, P_M_DIRT);
        on_press(B_UP);
        ok &= ft_check("the front page's macros: X more, A all or nothing, up to the stations",
                       row && more > 0 && none == 0 && full == 1 && ui.front_row == FR_VOICES && ui.macro < 0);
        front_go(FR_MACROS, 4); /* START + A on BLEND: the cross-modulation and its rhythm */
        play_popup_toggle();
        int vocode = play_popup_param() == P_VOCODE, morph = 0;
        for (int k = 0; k < 8; k++) play_popup_button(B_DOWN), morph |= play_popup_param() == P_MORPH;
        play_popup_close();
        ok &= ft_check("START + A on BLEND: the vocoder, the morph and the rest of the cross-modulation", vocode && morph);
        { /* the cross muted: the voices alone, its settings kept; R2 + F2 (the right stick's click) and L2 + A on BLEND */
            static float si[256 * 2], sb[256 * 2], so[3][256 * 2];
            Synth *keep = syn;
            float far = 0, dry = 0;
            for (int k = 0; k < 3; k++) { /* 0 the morph, 1 the morph muted, 2 none */
                syn = synth_create(audio_rate);
                synth_set_param(syn, P_MORPH, k < 2 ? 0.8f : 0), synth_set_param(syn, P_AUTO_LEVEL, 0);
                synth_set_param(syn, P_A_GATE_ON, 0), synth_set_param(syn, P_B_GATE_ON, 0);
                if (k == 1) ui.held[B_R2] = 1, on_press(B_F2), ui.held[B_R2] = 0;
                if (k == 1) ok &= (int)synth_get_param(syn, P_CROSS_MUTE) && synth_get_param(syn, P_MORPH) > 0.7f;
                for (int n = 0; n < 400; n++) {
                    for (int i = 0; i < 256; i++) {
                        double t = (n * 256 + i) / (double)audio_rate;
                        si[i * 2] = si[i * 2 + 1] = 0.3f * (float)sin(t * 1382), sb[i * 2] = sb[i * 2 + 1] = 0.3f * (float)sin(t * 4900);
                    }
                    synth_process(syn, si, sb, so[k], 256);
                }
                synth_destroy(syn);
            }
            for (int i = 0; i < 512; i++) far = fmaxf(far, fabsf(so[0][i] - so[2][i])), dry = fmaxf(dry, fabsf(so[1][i] - so[2][i]));
            syn = keep;
            ui.held[B_L2] = 1, on_press(B_A), ui.held[B_L2] = 0;
            int off = (int)synth_get_param(syn, P_CROSS_MUTE);
            ui.held[B_R2] = 1, on_press(B_F2), ui.held[B_R2] = 0;
            ok &= ft_check("the cross muted by R2 + F2 (the right stick's click): the voices alone, its settings kept", far > 0.05f && dry < 1e-3f);
            ok &= ft_check("L2 + A on BLEND mutes the cross too, R2 + F2 brings it back", off && !(int)synth_get_param(syn, P_CROSS_MUTE));
        }
        play_view(1), ui.stage = 2;
        synth_set_param(syn, P_M_DIRT, 0);
        { /* ENERGY: the pulses of 16 16ths over four bars, thinner below 0 and more above; and the anchor */
            Synth *keep = syn;
            int n[5] = {0}, beats = 1, ghosts = 1;
            for (int k = 0; k < 5; k++) {
                static float si[256 * 2], so[256 * 2];
                syn = synth_create(audio_rate);
                synth_set_param(syn, P_A_GATE_ON, 1), synth_set_param(syn, P_A_GATE_STEPS, 16);
                synth_set_param(syn, P_A_GATE_PULSES, k == 4 ? 4 : 16), synth_set_param(syn, P_A_GATE_ROT, 0), synth_set_param(syn, P_A_RATE, 1);
                synth_set_param(syn, P_A_CHANCE, 1);
                synth_set_param(syn, P_ENERGY, k == 0 ? 0 : k == 1 ? -0.5f : k == 2 ? -1 : 1);
                synth_set_running(syn, 1);
                float flash = 0;
                while (synth_position(syn) < 63.5) {
                    synth_process(syn, si, si, so, 256);
                    float f = synth_seq_flash(syn, SEQ_A);
                    if (f > flash) {
                        n[k]++;
                        if (k == 2) beats &= synth_seq_step(syn, SEQ_A) % 4 == 0;
                        if (k == 4 && synth_seq_step(syn, SEQ_A) % 4) ghosts &= f < 0.5f;
                    }
                    flash = f;
                }
                synth_destroy(syn);
            }
            printf("  energy: pulses in 4 bars at 0 %d, -50%% %d, -100%% %d; of 4 a bar at +100%% %d\n", n[0], n[1], n[2], n[4]);
            ok &= ft_check("ENERGY thins a rhythm to its beats, and brings quiet pulses in between",
                           n[0] == 64 && n[1] < 56 && n[1] > 20 && n[2] == 16 && beats && n[4] > 26 && n[4] < 60 && ghosts);
            syn = synth_create(audio_rate);
            ui.held[B_R2] = 1;
            on_press(B_R1);
            float up = synth_get_param(syn, P_ENERGY);
            on_press(B_L1), on_press(B_L1);
            float down = synth_get_param(syn, P_ENERGY);
            ui.held[B_R2] = 0;
            ok &= ft_check("R2 + L1 / R1: ENERGY down / up", fabsf(up - 0.1f) < 1e-4f && fabsf(down + 0.1f) < 1e-4f);
            synth_set_param(syn, P_FOLD, 0.2f), synth_set_param(syn, P_ENERGY, 0);
            ui.held[B_START] = 1;
            on_press(B_DOWN); /* none yet: nothing */
            on_press(B_UP);
            synth_set_param(syn, P_FOLD, 0.7f), synth_set_param(syn, P_ENERGY, 0.5f);
            synth_set_running(syn, 1);
            ft_run_to(5);
            on_press(B_DOWN);
            ft_run_to(14);
            int waits = anchor_state() == 2 && synth_get_param(syn, P_FOLD) > 0.6f;
            ft_run_to(17);
            int home = anchor_state() == 1 && fabsf(synth_get_param(syn, P_FOLD) - 0.2f) < 1e-4f && synth_get_param(syn, P_ENERGY) == 0;
            on_press(B_DOWN);
            ft_run_to(33);
            int out = fabsf(synth_get_param(syn, P_FOLD) - 0.7f) < 1e-4f && fabsf(synth_get_param(syn, P_ENERGY) - 0.5f) < 1e-4f;
            on_press(B_DOWN);
            ft_run_to(49);
            int again = fabsf(synth_get_param(syn, P_FOLD) - 0.2f) < 1e-4f;
            ui.held[B_START] = 0;
            synth_destroy(syn);
            syn = keep;
            ok &= ft_check("the anchor: START + down goes back on the bar line, again goes out to where you were", waits && home && out && again);
        }
        /* L2 + Y on a stage: a mutation, a small nudge and one undo */
        synth_set_param(syn, P_FOLD, 0.5f);
        int undos = undo_count();
        ui.held[B_L2] = 1;
        on_press(B_Y);
        ui.repeating = 1, on_press(B_Y), ui.repeating = 0;
        ui.held[B_L2] = 0;
        float d = fabsf(synth_get_param(syn, P_FOLD) - 0.5f);
        ok &= ft_check("L2 + Y mutates the stage a little, held one undo", d > 0 && d < 0.2f && undo_count() == undos + 1);
        ui.stage = -1;
    }

    /* scenes: saved, recalled on the next bar line while the clock runs, kept in scenes.txt */
    synth_set_param(syn, P_BPM, 120);
    synth_set_param(syn, P_ECHO, 0.7f);
    scene_save(0);
    synth_set_param(syn, P_ECHO, 0.3f);
    scene_save(1);
    synth_set_param(syn, P_ECHO, 0.1f);
    scn.change = 2, scn.glide = 0, scn.loop = 1;
    synth_set_position(syn, 0);
    synth_set_running(syn, 1);
    ft_run_to(2);
    scene_recall(0);
    ft_run_to(15.5);
    float before = synth_get_param(syn, P_ECHO);
    int waiting = scene_pending == 0;
    ft_run_to(16.5);
    float after = synth_get_param(syn, P_ECHO);
    ok &= ft_check("a scene waits for the bar line, then comes in", fabsf(before - 0.1f) < 1e-4f && waiting &&
                   fabsf(after - 0.7f) < 1e-4f && scene_cur == 0 && scene_pending < 0);
    float kept = scenes[1].p[P_ECHO];
    memset(scenes, 0, sizeof scenes);
    scenes_load(dir);
    ok &= ft_check("scenes.txt keeps the scenes and their names", scenes[0].used && scenes[1].used &&
                   fabsf(scenes[1].p[P_ECHO] - kept) < 1e-4f && !strcmp(scenes[1].name, "SCENE 2") && !scenes[2].used);

    /* the sequence: scene 1 a bar, scene 2 a bar, round again */
    seq[0].scene = 0, seq[0].bars = 0, seq[1].scene = 1, seq[1].bars = 0, seq[2].scene = -1;
    synth_set_param(syn, P_ECHO, 0.5f);
    ft_run_to(20);
    seq_start(0);
    float e[4];
    for (int b = 0; b < 4; b++) {
        ft_run_to(32 + 16 * b + 8);
        e[b] = synth_get_param(syn, P_ECHO);
    }
    ok &= ft_check("the sequence plays its steps on the bar lines, round and round", seq_on &&
                   fabsf(e[0] - 0.7f) < 1e-4f && fabsf(e[1] - 0.3f) < 1e-4f && fabsf(e[2] - 0.7f) < 1e-4f && fabsf(e[3] - 0.3f) < 1e-4f);
    seq_stop();
    ft_run_to(32 + 16 * 4 + 12);
    ok &= ft_check("stopped, the sequence leaves the sound alone", !seq_on && fabsf(synth_get_param(syn, P_ECHO) - 0.3f) < 1e-4f);
    scn.glide = 2; /* a glide over a bar: halfway there halfway through */
    synth_set_param(syn, P_ECHO, 0.3f);
    scene_recall(0);
    double line = ceil(synth_position(syn) / 16 + 1e-9) * 16;
    ft_run_to(line + 8);
    float mid = synth_get_param(syn, P_ECHO);
    ft_run_to(line + 17);
    ok &= ft_check("a scene glides over a bar", mid > 0.35f && mid < 0.65f && fabsf(synth_get_param(syn, P_ECHO) - 0.7f) < 1e-4f);
    scn.glide = 0;

    /* freeze: L2 + L1 on PLAY; the dice leave it alone */
    ui.screen = SCR_PLAY, ui.overlay = OV_NONE, ui.cell = SEQ_A, ui.stage = -1;
    memset(ui.held, 0, sizeof ui.held);
    ui.held[B_L2] = 1;
    on_press(B_L1);
    ui.held[B_L2] = 0;
    int fz = (int)synth_get_param(syn, P_A_FREEZE) == 1 && (int)synth_get_param(syn, P_B_FREEZE) == 0;
    synth_dice(syn, DICE_SOUND), synth_dice(syn, DICE_RHYTHM), synth_dice(syn, DICE_MUTATE);
    for (int i = 0; i < 48000 / 512; i++) ft_run_to(synth_position(syn) + 0.1);
    ok &= ft_check("L2 + L1 freezes voice A, the dice leave it frozen", fz && (int)synth_get_param(syn, P_A_FREEZE) == 1);
    synth_set_param(syn, P_A_FREEZE, 0);

    { /* on an engine of its own: the tests around it go on with theirs */
        Synth *mine = syn;
        int cell = ui.cell, oct = ui.octave;
        syn = synth_create(audio_rate);
        ok &= pads_test();
        synth_destroy(syn);
        syn = mine;
        ok &= steps_test(dir);
        ui.cell = cell, ui.octave = oct;
        undo_sync();
    }

    ok &= dial_test();

    /* the favourites: radio scan keeps to them, stations.txt keeps them */
    stations.count = 0;
    for (int i = 0; i < 4; i++) {
        char n[16], u[48];
        snprintf(n, sizeof n, "st%d", i), snprintf(u, sizeof u, "http://example.invalid/%d", i);
        stations_add(&stations, n, u, CAT_MUSIC);
    }
    stations.items[1].fav = stations.items[3].fav = 1;
    synth_set_param(syn, P_SCAN_POOL, POOL_FAVS);
    synth_set_param(syn, P_A_STATION, 1);
    int n1 = pool_next(0, 0);
    synth_set_param(syn, P_A_STATION, 3);
    int n3 = pool_next(0, 0);
    synth_set_param(syn, P_A_STATION, 0);
    int n0 = pool_next(0, 0), rnd = 1;
    for (int i = 0; i < 20; i++) { int r = pool_next(0, 1); rnd &= r == 1 || r == 3; }
    ok &= ft_check("Scan Among FAVOURITES: two of four, in turn and at random", pool_size() == 2 && pool_station(1) == 3 &&
                   n1 == 3 && n3 == 1 && n0 == 1 && rnd);
    synth_set_param(syn, P_SCAN_POOL, POOL_ALL);
    synth_set_param(syn, P_A_STATION, 1);
    ok &= ft_check("Scan Among ALL STATIONS: the next one", pool_size() == 4 && pool_next(0, 0) == 2);
    stations_save(&stations, stations_path);
    static StationList back;
    stations_load(&back, stations_path);
    ok &= ft_check("stations.txt keeps the favourites", back.count == 4 && !back.items[0].fav && back.items[1].fav &&
                   !back.items[2].fav && back.items[3].fav);

    /* a hop by hand waits for its line while the clock runs */
    synth_set_param(syn, P_HOP, HOP_BAR);
    synth_set_param(syn, P_A_STATION, 0);
    ui.tuned[0] = 0;
    hop_request(0, 2);
    ok &= ft_check("Station Hop NEXT BAR: a station by hand waits for its crossfade", hop_steps() == 16 && hop_to[0] == 2 &&
                   station_param(0) == 0);
    hop_to[0] = -1;
    synth_set_param(syn, P_HOP, HOP_NOW);

    /* the left stick STAY: the station it's left on becomes the voice's own; L2 + its click puts the old one back */
    for (int o = 0; o < 2; o++) st[o] = stream_create(audio_rate), st_next[o] = stream_create(audio_rate);
    synth_set_param(syn, P_A_STATION, 0);
    synth_set_param(syn, P_B_STATION, 1);
    ui.tuned[0] = 0, ui.tuned[1] = 1, ui.pending_station[0] = ui.pending_station[1] = -2;
    stick_stay[0] = 1;
    Uint32 lt = 100000;
    sweep[0] = 1;
    logic_update(lt), logic_update(lt + 50), logic_update(lt + 100), logic_update(lt + 150), logic_update(lt + 200);
    int walked = station_param(0) == 0; /* still the voice's own while pushed */
    sweep[0] = 0;
    logic_update(lt + 250);
    int stayed = station_param(0) == 1; /* 0.2 s at full push: a station on */
    Uint32 t = SDL_GetTicks();
    button(B_L2, 1, t), button(B_F1, 1, t), button(B_F1, 0, t), button(B_L2, 0, t);
    ok &= ft_check("left stick STAY: the station it's left on stays, L2 + its click (F1) puts it back",
                   walked && stayed && station_param(0) == 0 && station_param(1) == 1);
    stick_stay[0] = 0;
    sweep[0] = 1;
    logic_update(lt + 300), logic_update(lt + 400);
    sweep[0] = 0;
    logic_update(lt + 450);
    ok &= ft_check("left stick SPRING BACK: let go, the voice's station is its own again", station_param(0) == 0);
    stick_stay[0] = 1;
    sweep[0] = 1;
    logic_update(lt + 500), logic_update(lt + 700);
    sweep[0] = 0;
    logic_update(lt + 750);
    int walked2 = station_param(0) == 1;
    synth_set_param(syn, P_A_STATION, 3); /* picked another way: L2 + click leaves it */
    stick_reset(0);
    ok &= ft_check("left stick: L2 + click leaves a station picked another way", walked2 && station_param(0) == 3);
    stick_stay[0] = 0;
    synth_set_param(syn, P_A_STATION, 0);
    { /* the dial: off the station as the stick leaves it, in tune once it's back; off while a station connects */
        scan_cancel(0), stream_stop(st[0]);
        ui.tuned[0] = 0;
        logic_update(lt + 800);
        int tuned = dial_off[0] == 0;
        float low = 1, high = 0;
        sweep[0] = 0.6f;
        for (int i = 1; i <= 40; i++) {
            logic_update(lt + 800 + i * 16);
            if (i > 20) low = fminf(low, dial_beat[0]), high = fmaxf(high, dial_beat[0]);
        }
        int swept = dial_off[0] == 1;
        sweep[0] = 0;
        logic_update(lt + 1500);
        int home = dial_off[0] == 0;
        int s = socket(AF_INET, SOCK_STREAM, 0); /* a station that takes the call and says nothing */
        struct sockaddr_in at = {.sin_family = AF_INET, .sin_addr.s_addr = htonl(INADDR_LOOPBACK)};
        socklen_t len = sizeof at;
        char url[48];
        int up = s >= 0 && !bind(s, (struct sockaddr *)&at, sizeof at) && !listen(s, 4) && !getsockname(s, (struct sockaddr *)&at, &len);
        snprintf(url, sizeof url, "http://127.0.0.1:%d/quiet", ntohs(at.sin_port));
        stream_play(st[0], url);
        float none[2];
        stream_read(st[0], none, 0);
        for (int i = 0; i < 10; i++) logic_update(lt + 1600 + i * 50);
        int waits = dial_off[0] == 1;
        stream_stop(st[0]);
        logic_update(lt + 2200);
        int off = dial_off[0] == 0;
        if (s >= 0) close(s);
        if (!(tuned && swept && home)) printf("  tuned %d swept %d home %d\n", tuned, swept, home);
        printf("  whistle %.2f to %.2f\n", low, high);
        ok &= ft_check("the dial: static and a whistle that rises and falls as the stick passes stations, none once home",
                       tuned && swept && home && low < 0.3f && high > 0.7f);
        ok &= ft_check("static while a station connects, none with the voice off", up && waits && off);
        /* and through the voices: only with Dial Static up */
        static float mix[4096 * 2];
        float loud[2];
        int back = rec_back;
        rec_back = 0, rec_back_setup(); /* (it would keep this for the recording below) */
        dial_off[0] = dial_off[1] = 1;
        for (int k = 0; k < 2; k++) {
            synth_set_param(syn, P_DIAL, (float)k);
            make_sound(NULL, mix, NULL, 4096, NULL);
            loud[k] = ft_rms(bufA + 2048, 1024);
        }
        dial_off[0] = dial_off[1] = 0;
        synth_set_param(syn, P_DIAL, 0);
        rec_back = back, rec_back_setup();
        ok &= ft_check("Dial Static is what brings it into the voice", loud[0] == 0 && loud[1] > 0.02f);
    }
    { /* a voice's own station that fails is marked won't-play, as a station radio scan tried is */
        stations.items[2].wont_until = 0;
        synth_set_param(syn, P_A_STATION, 2);
        ui.tuned[0] = 2;
        stream_play(st[0], "http://127.0.0.1:1/refused");
        for (int i = 0; i < 300 && stream_state(st[0]) != ST_ERROR; i++) SDL_Delay(10);
        int before = station_wont_play(2, SDL_GetTicks());
        logic_update(SDL_GetTicks());
        ok &= ft_check("a voice's own station that fails won't be tried by scan or hops for a minute",
                       !before && station_wont_play(2, SDL_GetTicks()) && !station_wont_play(1, SDL_GetTicks()));
        stream_stop(st[0]);
        stations.items[2].wont_until = 0;
        synth_set_param(syn, P_A_STATION, 0);
        ui.tuned[0] = 0;
    }
    for (int o = 0; o < 2; o++) scan_cancel(o), stream_destroy(st[o]), stream_destroy(st_next[o]), st[o] = st_next[o] = NULL;

    /* recording: the mix and the stems, sample for sample, then a station */
    rec_stems = 1, rec_station = 1;
    int started = rec_start() == 0;
    enum { RF = 48000, BLK = 256 };
    static float mix[BLK * 2], sa[BLK * 2], sb[BLK * 2], sx[BLK * 2];
    for (int f = 0; f < RF; f += BLK) {
        for (int i = 0; i < BLK * 2; i++) {
            float v = 0.5f * sinf((float)(f * 2 + i) * 0.01f);
            mix[i] = v, sa[i] = v * 0.5f, sb[i] = -v, sx[i] = 2.0f; /* x: clipped */
        }
        rec_feed(mix, sa, sb, sx, BLK);
        SDL_Delay(1);
    }
    rec_stop();
    for (int i = 0; i < 300 && rec_active(); i++) { rec_poll(); SDL_Delay(10); }
    char p[PATH_MAX + 64];
    long want = 44 + (long)((RF + BLK - 1) / BLK * BLK) * 6, sizes[4]; /* whole blocks */
    static const char *const suf[4] = {"", "_A", "_B", "_X"};
    int sz = 1;
    for (int k = 0; k < 4; k++) {
        snprintf(p, sizeof p, "%s/rec/%s%s.wav", dir, rec_last_name(), suf[k]);
        sizes[k] = ft_size(p);
        sz &= sizes[k] == want;
    }
    int first = 0, clipped = 0;
    snprintf(p, sizeof p, "%s/rec/%s_B.wav", dir, rec_last_name());
    FILE *f = fopen(p, "rb");
    if (f) {
        unsigned char h[44 + 6 * 3];
        if (fread(h, 1, sizeof h, f) == sizeof h) {
            int rate = h[24] | h[25] << 8 | h[26] << 16;
            int s = rd24s(h + 44 + 6 * 2 + 3); /* frame 2, right */
            float wantv = -0.5f * sinf(5 * 0.01f);
            first = rate == 48000 && h[34] == 24 && fabsf(s / 8388607.0f - wantv) < 1e-5f;
        }
        fclose(f);
    }
    snprintf(p, sizeof p, "%s/rec/%s_X.wav", dir, rec_last_name());
    if ((f = fopen(p, "rb"))) {
        unsigned char h[47];
        if (fread(h, 1, sizeof h, f) == sizeof h) clipped = h[44] == 0xff && h[45] == 0xff && h[46] == 0x7f;
        fclose(f);
    }
    char url[128];
    snprintf(url, sizeof url, "file://rec/%s.wav", rec_last_name());
    ok &= ft_check("recording: four 24-bit WAVs of a second each, the samples as fed, clipped at full scale",
                   started && !rec_active() && sz && first && clipped);
    ok &= ft_check("a finished recording is a station", stations_find_url(&stations, url) >= 0);

    /* Record Back: two seconds heard before the press, then one after, in one file, sample for sample */
    rec_stems = 0, rec_station = 0, rec_back = 1;
    rec_back_setup();
    long g = 0;
    for (int fr = 0; fr < 2 * RF; fr += BLK) {
        for (int i = 0; i < BLK; i++, g++) mix[i * 2] = mix[i * 2 + 1] = (float)(g % 1000) / 1000.0f - 0.5f;
        rec_feed(mix, NULL, NULL, NULL, BLK);
    }
    float back_kept = rec_back_seconds();
    int bstart = rec_start() == 0;
    for (int fr = 0; fr < RF; fr += BLK) {
        for (int i = 0; i < BLK; i++, g++) mix[i * 2] = mix[i * 2 + 1] = (float)(g % 1000) / 1000.0f - 0.5f;
        rec_feed(mix, NULL, NULL, NULL, BLK);
        SDL_Delay(1);
    }
    rec_stop();
    for (int i = 0; i < 300 && rec_active(); i++) { rec_poll(); SDL_Delay(10); }
    snprintf(p, sizeof p, "%s/rec/%s.wav", dir, rec_last_name());
    long bsize = ft_size(p);
    int bok = 1;
    if ((f = fopen(p, "rb"))) { /* each frame g's left sample is (g % 1000) / 1000 - 0.5, the back ones in 16 bits */
        static unsigned char wbuf[3 * 48000 * 6 + 64];
        size_t got = fread(wbuf, 1, sizeof wbuf, f);
        fclose(f);
        long frames = ((long)got - 44) / 6;
        for (long k = 0; k < frames; k += 997) {
            int v = rd24s(wbuf + 44 + k * 6);
            if (fabsf(v / 8388607.0f - ((float)(k % 1000) / 1000.0f - 0.5f)) > 1.0f / 16000) bok = 0;
        }
    } else bok = 0;
    ok &= ft_check("Record Back: 2 s from before the press, then on, in one file, without a gap or a jump",
                   fabsf(back_kept - 2.0f) < 0.01f && bstart && bsize == 44 + (2L * RF + (RF + BLK - 1) / BLK * BLK) * 6 && bok);
    rec_back = 0;
    rec_back_setup();
    rec_station = 1;

    /* undo for single settings: one step while a setting moves, a new one after a rest or for another, none for a
     * change of many at once; redo */
    undo_sync();
    undo_watch(1000);
    float tone0 = synth_get_param(syn, P_TONE), reso0 = synth_get_param(syn, P_RESO);
    int u0 = undo_count();
    synth_set_param(syn, P_TONE, 0.2f), undo_watch(1100);
    synth_set_param(syn, P_TONE, 0.3f), undo_watch(1300);
    int one = undo_count() == u0 + 1;
    synth_set_param(syn, P_TONE, 0.4f), undo_watch(3000); /* after a rest */
    synth_set_param(syn, P_RESO, 0.7f), undo_watch(3100); /* another setting */
    int three = undo_count() == u0 + 3;
    synth_set_param(syn, P_FOLD, 0.9f), synth_set_param(syn, P_CRUSH, 0.9f), synth_set_param(syn, P_SPACE, 0.9f),
        synth_set_param(syn, P_ECHO_LEVEL, 0.5f);
    undo_watch(3200); /* many at once */
    int bulk = undo_count() == u0 + 3;
    undo_do();
    int ur = synth_get_param(syn, P_RESO) == reso0 && synth_get_param(syn, P_TONE) == 0.4f;
    undo_watch(3300); /* undo isn't a step of its own */
    undo_do();
    int ut = synth_get_param(syn, P_TONE) == 0.3f;
    undo_do();
    int u_0 = synth_get_param(syn, P_TONE) == tone0;
    redo_do();
    int rd = synth_get_param(syn, P_TONE) == 0.3f && redo_count() == 2;
    ok &= ft_check("undo: a setting moving is one step, a rest or another setting a new one, many at once none; undo / redo",
                   one && three && bulk && ur && ut && u_0 && rd);

    /* the scene morph: settings on their way, a choice and the station over half-way; an undo step for its first move */
    synth_set_param(syn, P_TONE, -0.5f), synth_set_param(syn, P_A_MODE, OSC_LIVE), synth_set_param(syn, P_A_GATE_STEPS, 4);
    scene_save(4);
    synth_set_param(syn, P_TONE, 0.5f), synth_set_param(syn, P_A_MODE, OSC_WAVE), synth_set_param(syn, P_A_GATE_STEPS, 12);
    scene_save(5);
    scn.morph_from = 4, scn.morph_to = 5;
    undo_sync(), undo_watch(4000);
    int mu = undo_count();
    morph_set(0.25f);
    scenes_update();
    undo_watch(4100);
    int mo1 = fabsf(synth_get_param(syn, P_TONE) + 0.25f) < 1e-5f && synth_get_param(syn, P_A_MODE) == OSC_LIVE &&
             synth_get_param(syn, P_A_GATE_STEPS) == 6;
    morph_set(0.75f);
    scenes_update();
    undo_watch(4200);
    int mo2 = fabsf(synth_get_param(syn, P_TONE) - 0.25f) < 1e-5f && synth_get_param(syn, P_A_MODE) == OSC_WAVE &&
             synth_get_param(syn, P_A_GATE_STEPS) == 10;
    int mu1 = undo_count() == mu + 1; /* its first move: the sound before it */
    synth_set_param(syn, P_RESO, 0.3f), undo_watch(4300); /* a hand edit in between */
    morph_set(0.5f), scenes_update(), undo_watch(4400);
    ok &= ft_check("scene morph: a quarter and three quarters of the way, a choice over half-way; one undo step for its "
                   "first move, another after an edit",
                   morph_ready() && mo1 && mo2 && mu1 && undo_count() == mu + 3);
    scn.morph_from = 0, scn.morph_to = 1;
    scene_clear(4), scene_clear(5);

    /* a scene gliding in is its recall's (or none), not the watcher's: no step, redo kept */
    {
        undo_sync(), undo_watch(5000);
        synth_set_param(syn, P_TONE, 0.1f), undo_watch(5100);
        undo_do(), undo_watch(5200); /* a redo to keep */
        int u1 = undo_count(), r1 = redo_count();
        static float to[P_COUNT];
        static unsigned char mask[P_COUNT];
        memcpy(to, synth_params(syn), sizeof to);
        to[P_TONE] = 0.9f, mask[P_TONE] = 1;
        audio_lock();
        synth_schedule(syn, synth_position(syn), to, mask, 16);
        audio_unlock();
        static float z[512 * 2], o[512 * 2];
        Uint32 t = 5300;
        for (int k = 0; k < 400 && synth_scheduled(syn); k++) synth_process(syn, z, z, o, 512), undo_watch(t += 20);
        synth_process(syn, z, z, o, 512), undo_watch(t += 20), undo_watch(t += 20);
        ok &= ft_check("undo: a scene gliding in makes no steps and keeps redo",
                       fabsf(synth_get_param(syn, P_TONE) - 0.9f) < 1e-4f && undo_count() == u1 && redo_count() == r1);
        mask[P_TONE] = 0;
    }

    /* the morph's CC: in the MIDI map (CC 1 by default), learnt like a setting's; a setting learning its CC takes it;
     * an older scenes.txt's morph_cc moves into midimap.txt once */
    {
        scene_save(4), synth_set_param(syn, P_TONE, -0.9f), scene_save(5);
        scn.morph_from = 4, scn.morph_to = 5;
        midimap_load(); /* midimap.txt in the test's folder */
        midimap_reset();
        unsigned char cc1[] = {0xb0, 1, 100}, cc2[] = {0xb0, 2, 50};
        midi_feed(cc1, 3), midi_drain();
        int def = midimap_cc_of(MIDI_MORPH) == 1 && fabsf(morph_amt - 100 / 127.0f) < 1e-5f;
        learn_toggle(MIDI_MORPH);
        midi_feed(cc2, 3), midi_drain(); /* learnt */
        midi_feed(cc2, 3), midi_drain(); /* plays it */
        int learnt = midimap_cc_of(MIDI_MORPH) == 2 && midi_map[1] < 0 && fabsf(morph_amt - 50 / 127.0f) < 1e-5f;
        learn_toggle(P_RESO);
        midi_feed(cc2, 3), midi_drain(); /* Reso takes CC 2: the morph has none */
        float amt = morph_amt;
        midi_feed(cc2, 3), midi_drain();
        int taken = midi_map[2] == P_RESO && midimap_cc_of(MIDI_MORPH) < 0 && morph_amt == amt;
        { /* the line as an older version wrote it, among the top lines */
            static char was[65536];
            FILE *sf = fopen(scenes_path_for_test(), "r");
            size_t got = sf ? fread(was, 1, sizeof was - 1, sf) : 0;
            if (sf) fclose(sf);
            if ((sf = fopen(scenes_path_for_test(), "w"))) fprintf(sf, "morph_cc=7\n"), fwrite(was, 1, got, sf), fclose(sf);
        }
        midimap_load();
        scenes_load(dir);
        int moved = midimap_cc_of(MIDI_MORPH) == 7 && midi_map[2] == P_RESO;
        scenes_load(dir); /* again: the line is gone, the map stays */
        moved &= midimap_cc_of(MIDI_MORPH) == 7;
        ok &= ft_check("scene morph CC: CC 1 by default, learnt like a setting's, taken by a setting that learns it; "
                       "an old scenes.txt's moves to midimap.txt", def && learnt && taken && moved);
        { /* older files: a midimap.txt from before the morph was in it gets the mod wheel; a scenes.txt morph_cc on a
           * CC a setting had leaves the morph with none, as it played then */
            static char was[65536], kept[65536];
            FILE *mf = fopen(midimap_path, "r");
            size_t got = mf ? fread(was, 1, sizeof was - 1, mf) : 0, k = 0;
            if (mf) fclose(mf);
            was[got] = 0;
            for (char *l = strtok(was, "\n"); l; l = strtok(NULL, "\n"))
                if (!strstr(l, "scene_morph")) k += (size_t)snprintf(kept + k, sizeof kept - k, "%s\n", l);
            if ((mf = fopen(midimap_path, "w"))) fputs(kept, mf), fclose(mf);
            midimap_load();
            int wheel = midimap_cc_of(MIDI_MORPH) == 1 && midi_map[2] == P_RESO;
            FILE *sf = fopen(scenes_path_for_test(), "r");
            got = sf ? fread(was, 1, sizeof was - 1, sf) : 0;
            if (sf) fclose(sf);
            if ((sf = fopen(scenes_path_for_test(), "w"))) fprintf(sf, "morph_cc=2\n"), fwrite(was, 1, got, sf), fclose(sf);
            scenes_load(dir);
            midimap_load();
            ok &= ft_check("scene morph CC: an older midimap.txt gets the mod wheel; an old morph_cc a setting had: none",
                           wheel && midimap_cc_of(MIDI_MORPH) < 0 && midi_map[2] == P_RESO);
            /* a midimap.txt from before the macros gets CCs 75-79; one whose CHOP was given "no CC" keeps none */
            midimap_reset();
            midimap_assign(P_RESO, 2); /* now there's a file */
            mf = fopen(midimap_path, "r");
            got = mf ? fread(was, 1, sizeof was - 1, mf) : 0, k = 0;
            if (mf) fclose(mf);
            was[got] = 0;
            for (char *l = strtok(was, "\n"); l; l = strtok(NULL, "\n"))
                if (!strstr(l, "macro_")) k += (size_t)snprintf(kept + k, sizeof kept - k, "%s\n", l);
            if ((mf = fopen(midimap_path, "w"))) fputs(kept, mf), fclose(mf);
            midimap_load();
            int macros = midimap_cc_of(P_M_CHOP) == 75 && midimap_cc_of(P_M_BLEND) == 79 && midi_map[2] == P_RESO;
            midimap_assign(P_M_CHOP, -1);
            midimap_load();
            ok &= ft_check("MIDI map: an older midimap.txt gets the macros' CCs; a macro given no CC keeps none",
                           macros && midimap_cc_of(P_M_CHOP) < 0 && midimap_cc_of(P_M_DRIFT) == 76);
        }
        { /* a full card: every file stays as it was, the message says so, and the next save works */
            static char was[4][65536], now[65536];
            char st[PATH_MAX + 32], old_cfg[sizeof settings_path];
            snprintf(st, sizeof st, "%s/full-stations.txt", dir);
            snprintf(old_cfg, sizeof old_cfg, "%s", settings_path);
            snprintf(settings_path, sizeof settings_path, "%s/full-settings.cfg", dir);
            const char *path[4] = {scenes_path_for_test(), midimap_path, st, settings_path};
            static StationList one;
            memset(&one, 0, sizeof one);
            stations_add(&one, "Kept", "http://k/kept.mp3", CAT_MUSIC);
            int before = scenes_save() && midimap_save() && !stations_save(&one, st);
            write_settings(0);
            for (int i = 0; i < 4; i++) before &= file_text(path[i], was[i], sizeof was[i]) > 0;
            card_full(1);
            ui.toast[0] = 0;
            scene_save(6);
            int said = !strcmp(ui.toast, "could not save scenes.txt");
            ui.toast[0] = 0;
            int refused = !midimap_assign(P_RESO, 3);
            said &= !strcmp(ui.toast, "could not save midimap.txt");
            stations_add(&one, "New", "http://k/new.mp3", CAT_MUSIC);
            refused &= stations_save(&one, st) != 0;
            write_settings(0), settings_watch();
            said &= !strcmp(ui.toast, "could not save settings.cfg");
            card_full(0);
            int kept = 1;
            for (int i = 0; i < 4; i++) {
                char tmp[PATH_MAX + 64];
                snprintf(tmp, sizeof tmp, "%s.tmp", path[i]);
                file_text(path[i], now, sizeof now);
                kept &= !strcmp(now, was[i]) && access(tmp, F_OK) != 0;
            }
            ok &= ft_check("a full card: scenes, MIDI map, stations and settings stay as they were, and it says so",
                           before && refused && said && kept);
            scene_clear(6);
            ok &= ft_check("a full card: with room again the next save works", scenes_save() && midimap_save() &&
                           !stations_save(&one, st) && file_text(st, now, sizeof now) && strstr(now, "new.mp3"));
            snprintf(settings_path, sizeof settings_path, "%s", old_cfg);
        }
        midimap_reset();
        scn.morph_from = 0, scn.morph_to = 1;
        scene_clear(4), scene_clear(5);
    }

    /* PLAY's pop-up: every ring and stage opens on a setting that X changes; A closes */
    int pop = 1;
    for (int k = 0; k < SEQ_COUNT + 5; k++) {
        ui.cell = k < SEQ_COUNT ? k : SEQ_A, ui.stage = k < SEQ_COUNT ? -1 : k - SEQ_COUNT;
        play_popup_toggle();
        int id = play_popup_param();
        if (!play_popup_open() || id < 0) { pop = 0; printf("featuretest   pop-up %d: no setting\n", k); continue; }
        float v0 = synth_get_param(syn, id);
        play_popup_button(B_X);
        if (synth_get_param(syn, id) == v0) play_popup_button(B_B);
        if (synth_get_param(syn, id) == v0) { pop = 0; printf("featuretest   pop-up %d: %s didn't move\n", k, param_info[id].key); }
        play_popup_button(B_DOWN);
        if (play_popup_param() < 0) pop = 0;
        play_popup_button(B_A);
        if (play_popup_open()) pop = 0;
    }
    ui.stage = -1;
    ok &= ft_check("PLAY pop-ups: each ring's and stage's settings, X sets, A closes", pop);

    /* the station list's formats: from the URL, then as heard; kept in stations.txt only when the URL doesn't say */
    int uf = station_url_format("http://ice1.somafm.com/groovesalad-128-aac") == SFMT_AAC &&
             station_url_format("http://stream.srg-ssr.ch/m/rsj/aacp_96") == SFMT_AAC &&
             station_url_format("https://stream.nightride.fm/nightride.ogg") == SFMT_OGG &&
             station_url_format("https://x/dlf/01/high/opus/stream.opus") == SFMT_OGG &&
             station_url_format("https://x/dlf/01/128/mp3/stream.mp3") == SFMT_MP3 &&
             station_url_format("http://stream0.wfmu.org/freeform-128k") == SFMT_UNKNOWN &&
             station_url_format("file://wav/a.wav") == SFMT_FILE && station_url_format("input://") == SFMT_LIVE &&
             sfmt_from_codec("HE-AAC") == SFMT_AAC && sfmt_from_codec("OPUS") == SFMT_OGG && sfmt_from_codec("AAC+") == SFMT_AAC;
    ok &= ft_check("formats: from a URL and from a codec's name", uf);
    stations.count = 0;
    stations_add(&stations, "v mp3", "http://a/talk.mp3", CAT_VOICE);       /* 0 */
    stations_add(&stations, "m aac", "http://a/music-aac", CAT_MUSIC);      /* 1 */
    stations_add(&stations, "m ?", "http://a/music", CAT_MUSIC);            /* 2: heard as Ogg */
    stations_add(&stations, "s ogg", "http://a/drone.ogg", CAT_SOUND);      /* 3 */
    stations_add(&stations, "v ?", "http://a/news", CAT_VOICE);             /* 4: heard as AAC, a favourite */
    stations_add(&stations, "input", "input://", CAT_ANY);                  /* 5 */
    stations.items[2].fmt = SFMT_OGG, stations.items[4].fmt = SFMT_AAC, stations.items[4].fav = 1;
    stations.items[1].fmt = SFMT_AAC; /* as the URL says: not written */
    stations_save(&stations, stations_path);
    stations_load(&back, stations_path);
    FILE *sf = fopen(stations_path, "r");
    char sbuf[4096] = "";
    if (sf) { size_t k = fread(sbuf, 1, sizeof sbuf - 1, sf); sbuf[k] = 0; fclose(sf); }
    ok &= ft_check("stations.txt keeps a heard format (and fav) only where the URL doesn't say it",
                   back.count == 5 /* input:// isn't kept: it's added at each start */ && station_format(&back.items[2]) == SFMT_OGG && station_format(&back.items[4]) == SFMT_AAC &&
                   back.items[4].fav && station_format(&back.items[1]) == SFMT_AAC && strstr(sbuf, "|music|ogg\n") &&
                   strstr(sbuf, "|voice|fav|aac\n") && strstr(sbuf, "http://a/music-aac|music\n"));

    /* the RADIO page's views: headings, groups, left / right a group, up / down past the headings, L2 + left / right */
    memset(ui.held, 0, sizeof ui.held);
    ui.screen = SCR_EDIT, ui.tab = TAB_RADIO, ui.overlay = OV_NONE, ui.radio_view = RV_LIST, ui.radio_sel = 0;
    int list = radio_view_groups() == 0 && radio_view_row(0) == 0 && radio_view_row(5) == 5;
    ui.held[B_L2] = 1;
    PnAction pa;
    pn_button(&ui.nav, PN_L2, 1, 1000, &pa);
    radio_nav(B_RIGHT);
    int to_kind = ui.radio_view == RV_KIND;
    ui.held[B_L2] = 0;
    int l2tap = pn_button(&ui.nav, PN_L2, 0, 1100, &pa) && pa.kind == PN_TAP; /* used as a modifier: not a tap */
    /* BY KIND: VOICE (0, 4), MUSIC (1, 2), SOUND (3), OTHER (5) */
    int kind = radio_view_groups() == 4 && radio_view_row(0) == -1 && radio_view_row(1) == 0 && radio_view_row(2) == 4 &&
               radio_view_row(3) == -2 && radio_view_row(4) == 1 && radio_view_row(8) == -4 && radio_view_row(9) == 5;
    ui.radio_sel = 4;
    radio_nav(B_DOWN);
    int past = ui.radio_sel == 1; /* over MUSIC's heading */
    radio_nav(B_RIGHT);
    int jump = ui.radio_sel == 3; /* SOUND's first */
    radio_nav(B_RIGHT), radio_nav(B_RIGHT);
    int round = ui.radio_sel == 0; /* OTHER, then round to VOICE */
    radio_nav(B_LEFT);
    int back1 = ui.radio_sel == 5;
    radio_nav(B_UP);
    int up = ui.radio_sel == 3; /* over OTHER's heading, back into SOUND */
    ok &= ft_check("RADIO: L2 + right to BY KIND (not a tap of L2); groups with headings; up / down past them; "
                   "left / right a group, round", list && to_kind && !l2tap && kind && past && jump && round && back1 && up);
    ui.radio_view = RV_FORMAT;
    /* BY FORMAT: MP3 (0), AAC (1, 4), OGG (2, 3), LIVE (5) */
    int fmtv = radio_view_groups() == 4 && radio_view_row(1) == 0 && radio_view_row(3) == 1 && radio_view_row(4) == 4 &&
               radio_view_row(6) == 2 && radio_view_row(7) == 3 && radio_view_row(9) == 5;
    ui.radio_sel = 0;
    radio_nav(B_RIGHT);
    int fj = ui.radio_sel == 1;
    ok &= ft_check("RADIO BY FORMAT: MP3, AAC, OGG and LIVE groups, a heard format counted where it was heard", fmtv && fj);
    int cat0 = stations.items[1].cat;
    on_press(B_L2); /* the press alone no longer changes the kind */
    int kind_kept = stations.items[1].cat == cat0;
    on_release(B_L2, 1);
    ok &= ft_check("RADIO: a tap of L2 changes the station's kind (on release), and BY FORMAT keeps it in place",
                   kind_kept && stations.items[1].cat == (cat0 + 1) % 4 && ui.radio_sel == 1);
    ui.radio_view = RV_LIST;

    /* HLS: the variant nearest 128 kbps with no pictures, links relative to the list, a live list's segments with
     * their keys and IVs; and the audio out of MPEG-TS, whatever size the bytes come in */
    {
        HlsList *hl = malloc(sizeof *hl);
        const char *master = "#EXTM3U\n#EXT-X-STREAM-INF:BANDWIDTH=48000,CODECS=\"mp4a.40.5\"\nlo/a.m3u8\n"
                             "#EXT-X-STREAM-INF:BANDWIDTH=130000,CODECS=\"avc1.4d401f,mp4a.40.2\"\nvideo.m3u8\n"
                             "#EXT-X-STREAM-INF:BANDWIDTH=128000,CODECS=\"mp4a.40.2\"\nhi/a.m3u8?t=1\n";
        int m_ok = hls_parse(master, "https://x.org/live/master.m3u8?k=2", hl) == 0 && hl->master &&
                   !strcmp(hl->variant, "https://x.org/live/hi/a.m3u8?t=1");
        const char *media = "#EXTM3U\n#EXT-X-TARGETDURATION:6\n#EXT-X-MEDIA-SEQUENCE:41\n#EXTINF:6.0,\n/seg/41.ts\n"
                            "#EXT-X-KEY:METHOD=AES-128,URI=\"key.bin\",IV=0x000102030405060708090a0b0c0d0e0f\n"
                            "#EXTINF:6.0,\n42.ts\n#EXT-X-KEY:METHOD=AES-128,URI=\"https://k.org/k\"\n#EXTINF:5.5,\n"
                            "http://cdn.org/43.aac\n";
        int p_ok = hls_parse(media, "http://x.org/a/b.m3u8", hl) == 0 && !hl->master && hl->nseg == 3 && hl->target == 6 &&
                   hl->seg[0].seq == 41 && !strcmp(hl->seg[0].url, "http://x.org/seg/41.ts") && !hl->seg[0].key &&
                   !strcmp(hl->seg[1].url, "http://x.org/a/42.ts") && hl->seg[1].key &&
                   !strcmp(hl->seg[1].key_url, "http://x.org/a/key.bin") && hl->seg[1].iv[15] == 0x0f &&
                   hl->seg[2].key && hl->seg[2].iv[15] == 43 && hl->seg[2].iv[0] == 0 && hl->seg[2].dur == 5.5f;
        int f_ok = hls_parse("#EXTM3U\n#EXT-X-MAP:URI=\"init.mp4\"\n#EXTINF:6,\na.m4s\n", "http://x/", hl) == 0 && hl->fmp4 &&
                   hls_parse("#EXTM3U\n#EXT-X-KEY:METHOD=SAMPLE-AES,URI=\"k\"\n#EXTINF:6,\na.ts\n", "http://x/", hl) == 0 &&
                   hl->bad_key && hls_parse("[playlist]\nFile1=x\n", "http://x/", hl) < 0;
        free(hl);
        /* a PAT, a PMT with a video stream (0x102) before the AAC one (0x101), a video packet, then a PES of 300 audio
         * bytes over two packets, and a null packet */
        static unsigned char tsb[188 * 6];
        unsigned char pat[] = {0, 0x00, 0xB0, 0x0D, 0, 1, 0xC1, 0, 0, 0, 1, 0xE1, 0x00, 0, 0, 0, 0};
        unsigned char pmt[] = {0, 0x02, 0xB0, 0x17, 0, 1, 0xC1, 0, 0, 0xE1, 0x01, 0xF0, 0, 0x1B, 0xE1, 0x02, 0xF0, 0,
                               0x0F, 0xE1, 0x01, 0xF0, 0, 0, 0, 0, 0};
        unsigned char pes[14 + 300];
        memcpy(pes, "\x00\x00\x01\xC0\x00\x00\x80\x80\x05\x21\x00\x01\x00\x01", 14);
        for (int i = 0; i < 300; i++) pes[14 + i] = (unsigned char)(i * 7 + 1);
        unsigned char vid[100] = {0, 0, 1, 0xE0};
        ts_pkt(tsb, 0, 1, pat, sizeof pat);
        ts_pkt(tsb + 188, 0x100, 1, pmt, sizeof pmt);
        ts_pkt(tsb + 376, 0x102, 1, vid, sizeof vid); /* the video: not ours */
        ts_pkt(tsb + 564, 0x101, 1, pes, 184);
        ts_pkt(tsb + 752, 0x101, 0, pes + 184, sizeof pes - 184);
        ts_pkt(tsb + 940, 0x1FFF, 0, vid, 0); /* null packet */
        TsDemux td;
        ts_init(&td);
        ts_out_n = 0;
        for (int at = 0, step = 1; at < (int)sizeof tsb; at += step, step = step * 3 % 97 + 1) /* odd sizes */
            ts_feed(&td, tsb + at, at + step > (int)sizeof tsb ? (int)sizeof tsb - at : step, ts_take, NULL);
        int t_ok = td.audio_pid == 0x101 && td.stream_type == 0x0F && ts_out_n == 300 && !memcmp(ts_out, pes + 14, 300) &&
                   hls_is_ts(tsb, sizeof tsb);
        unsigned char id3[30] = {'I', 'D', '3', 4, 0, 0, 0, 0, 0, 10, 'P', 'R', 'I', 'V'};
        int i_ok = hls_id3_len(id3, sizeof id3) == 20 && hls_id3_len((const unsigned char *)"\xFF\xF1", 2) == 0;
        ok &= ft_check("HLS: the master's audio variant, a live list's segments, keys and IVs; fMP4 and DRM told; TS audio out",
                       m_ok && p_ok && f_ok && t_ok && i_ok);
    }

    /* the list moved by hand: a voice keeps its station */
    synth_set_param(syn, P_A_STATION, 1), ui.tuned[0] = 1;
    synth_set_param(syn, P_B_STATION, 2), ui.tuned[1] = 2;
    ui.radio_view = RV_LIST, ui.radio_sel = 1;
    memset(ui.held, 0, sizeof ui.held);
    ui.held[B_L2] = 1;
    radio_nav(B_DOWN); /* station 1 down to 2 */
    ui.held[B_L2] = 0;
    int moved = ui.radio_sel == 2 && !strcmp(stations.items[2].name, "m aac") && station_param(0) == 2 && ui.tuned[0] == 2 &&
                station_param(1) == 1 && ui.tuned[1] == 1;
    move_station(2, -1); /* back */
    ok &= ft_check("RADIO: L2 + down moves a station down the list, the voices on theirs", moved && station_param(0) == 1);
    { /* and a station deleted before them: the voices keep theirs, a hop too */
        static StationList keep;
        keep = stations;
        hop_to[1] = 3;
        delete_station(0);
        int del = station_param(0) == 0 && ui.tuned[0] == 0 && station_param(1) == 1 && hop_to[1] == 2;
        hop_to[1] = -1;
        stations = keep;
        synth_set_param(syn, P_A_STATION, 1), ui.tuned[0] = 1; /* as they were (no streams in this test) */
        synth_set_param(syn, P_B_STATION, 2), ui.tuned[1] = 2;
        ok &= ft_check("RADIO: a station deleted before the voices' stations: they keep theirs, and a hop its", del);
    }

    /* find: the first with the text as it's typed, from the one after the selection */
    ui.radio_sel = 0;
    radio_find_open();
    snprintf(ui.kb_text, sizeof ui.kb_text, "V ");
    radio_find_key();
    int found = ui.radio_sel == 4; /* "v ?" after 0's "v mp3" */
    ui.overlay = OV_NONE;
    ok &= ft_check("RADIO: L2 + Y finds a station by name, from the one after", found);

    /* RECENT: the stations heard, newest first, once each */
    for (int k = 0; k < RECENT_MAX; k++) recent_push("http://nowhere/old");
    recent_push(stations.items[3].url), recent_push(stations.items[1].url), recent_push(stations.items[3].url);
    ui.radio_view = RV_RECENT;
    int rec_v = recent_count() == 3 && radio_view_groups() == 1 && radio_view_row(1) == 3 && radio_view_row(2) == 1 &&
                radio_view_row(3) == -999; /* the one not in the list isn't shown */
    ok &= ft_check("RADIO RECENT: newest first, once each, only stations still listed", rec_v);
    ui.radio_view = RV_LIST;

    /* the station check: an unreachable station and a missing file dead, a file there alive, the live feed left
     * alone; dead in stations.txt and its own group */
    {
        static StationList keep;
        keep = stations;
        stations.count = 0;
        char wp[PATH_MAX + 32];
        snprintf(wp, sizeof wp, "%s/wav", dir);
        mkdir(wp, 0755);
        snprintf(wp, sizeof wp, "%s/wav/there.wav", dir);
        FILE *wf = fopen(wp, "wb");
        if (wf) { write_wav_header(wf, 0); fclose(wf); }
        stream_set_file_root(dir);
        stations_add(&stations, "unreachable", "http://127.0.0.1:9/x.mp3", CAT_MUSIC);
        stations_add(&stations, "a file", "file://wav/there.wav", CAT_SOUND);
        stations_add(&stations, "no file", "file://wav/gone.wav", CAT_SOUND);
        stations_add(&stations, "input", "input://", CAT_ANY);
        check_toggle();
        for (int i = 0; i < 400 && check_running(); i++) { check_tick(SDL_GetTicks()); SDL_Delay(50); }
        int chk = !check_running() && stations.items[0].dead && !stations.items[1].dead && stations.items[2].dead &&
                  !stations.items[3].dead;
        ui.radio_view = RV_KIND;
        int dg = radio_view_groups() == 3 && radio_view_row(4) == -3 && radio_view_row(5) == 0 && radio_view_row(6) == 2;
        stations_save(&stations, stations_path);
        stations_load(&back, stations_path);
        int saved = back.items[0].dead && !back.items[1].dead;
        ok &= ft_check("station check: unreachable and missing dead, a file there alive, live left alone; a DEAD group; |dead kept",
                       chk && dg && saved);
        Uint32 t0 = SDL_GetTicks();
        int h1 = lost_hop_next(0, t0); /* from the dead one: 1 */
        stations.items[1].wont_until = (t0 + 60000) | 1; /* 1 won't play (radio scan's hop said so) */
        int h2 = lost_hop_next(0, t0), h3 = lost_hop_next(3, t0); /* then 3; from the last, round to 3 itself: none */
        int h4 = lost_hop_next(3, t0 + 61000);                     /* a minute on: 1 again */
        stations.items[1].wont_until = 0;
        ok &= ft_check("Station Lost on HOP: the next in the pool that isn't dead or just failed, round the end",
                       h1 == 1 && h2 == 3 && h3 < 0 && h4 == 1);
        ui.radio_view = RV_LIST;
        stations = keep;
        stream_set_file_root(app_dir);
    }

    /* stations shipped after stations.txt was made: added once a set, a station let go of stays gone */
    char np[PATH_MAX + 32], dp[PATH_MAX + 32];
    snprintf(np, sizeof np, "%s/stations-new.txt", dir);
    snprintf(dp, sizeof dp, "%s/stations-added.txt", dir);
    FILE *nf = fopen(np, "w");
    if (nf) {
        fprintf(nf, "# set=1\nNew AAC|http://n/new-aac|music\nAlready|http://a/talk.mp3|voice\nNew Ogg|https://n/x.ogg|sound\n");
        fclose(nf);
    }
    int c0 = stations.count;
    int m1 = stations_merge_new(&stations, np, dp);
    int got_new = stations.count == c0 + 2 && stations_find_url(&stations, "http://n/new-aac") >= 0 &&
                  station_format(&stations.items[stations_find_url(&stations, "https://n/x.ogg")]) == SFMT_OGG;
    stations_remove(&stations, stations_find_url(&stations, "http://n/new-aac"));
    int m2 = stations_merge_new(&stations, np, dp);
    if ((nf = fopen(np, "w"))) {
        fprintf(nf, "# set=2\nNew AAC|http://n/new-aac|music\nNewer|http://n/newer.mp3|music\n");
        fclose(nf);
    }
    int m3 = stations_merge_new(&stations, np, dp);
    ok &= ft_check("stations-new.txt: its new stations once; a set again adds nothing (one let go stays gone); the next set adds",
                   m1 == 2 && got_new && m2 == 0 && m3 == 2);

    /* help and quitting */
    ui.running = 1;
    help_open();
    int h1 = ui.overlay == OV_HELP;
    help_input(B_DOWN);
    int h2 = ui.overlay == OV_HELP;
    help_input(B_X);
    quit_ask();
    int q1 = ui.overlay == OV_QUIT;
    quit_input(B_B);
    int q2 = ui.overlay == OV_NONE && ui.running;
    quit_ask();
    quit_input(B_A);
    ok &= ft_check("help scrolls and closes; quit asks, B stays, A leaves", h1 && h2 && q1 && q2 && !ui.running);

    char cmd[PATH_MAX + 16];
    snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
    if (system(cmd)) {}
    printf("featuretest: %s\n", ok ? "all good" : "FAILED");
    synth_destroy(syn);
    syn = NULL;
    return ok ? 0 : 1;
}

/* --decodetest FILE FORMAT RATE SECONDS [SKIP]...: each file through the stream decoder in chunks of random sizes
 * (after SKIP bytes: joining a stream mid-frame), as the radio's bytes come: its format and rate, how long it is,
 * and the pitch on each side (tools/mkcodectest.sh makes them: 1 kHz on the left, 1.5 kHz on the right). */
typedef struct { long frames; int rate, ch, xings[2], last[2]; long counted; } DtSink;
static int dt_emit(void *ctx, const int16_t *pcm, int frames, int channels, int rate)
{
    DtSink *k = ctx;
    k->rate = rate, k->ch = channels;
    for (int i = 0; i < frames; i++, k->frames++) {
        if (k->frames < rate / 2) continue; /* the codec's start-up */
        for (int c = 0; c < 2; c++) {
            int v = pcm[i * channels + (channels > 1 ? c : 0)] >= 0;
            if (k->counted && v && !k->last[c]) k->xings[c]++;
            k->last[c] = v;
        }
        k->counted++;
    }
    return 0;
}
int decode_test(int argc, char **argv)
{
    int ok = 1;
    srand(7);
    for (int a = 2; a + 3 < argc;) {
        const char *path = argv[a], *want = argv[a + 1];
        int want_rate = atoi(argv[a + 2]);
        double secs = atof(argv[a + 3]);
        long skip = 0;
        a += 4;
        if (a < argc && argv[a][0] >= '0' && argv[a][0] <= '9') skip = atol(argv[a++]);
        FILE *f = fopen(path, "rb");
        if (!f) { printf("decodetest %s: can't open\n", path); ok = 0; continue; }
        fseek(f, skip, SEEK_SET);
        Decoder *d = decoder_create("");
        DtSink k = {0};
        unsigned char buf[6000];
        size_t n;
        char title[256] = "";
        while ((n = fread(buf, 1, 1 + rand() % sizeof buf, f)) > 0) {
            decoder_feed(d, buf, (int)n, dt_emit, &k);
            decoder_title(d, title, sizeof title);
        }
        fclose(f);
        double got = k.rate ? (double)k.frames / k.rate : 0, ct = k.counted ? (double)k.counted / k.rate : 1;
        double fl = k.xings[0] / ct, fr = k.xings[1] / ct;
        int good = !strcmp(decoder_name(d), want) && k.rate == want_rate && k.ch == 2 && fabs(got - secs) < 0.15 &&
                   fabs(fl - 1000) < 15 && fabs(fr - 1500) < 20;
        int ogg = decoder_format(d) == FMT_OGG;
        good &= !ogg || !strcmp(title, "RS - Tone"); /* an Ogg song's title, from its comments */
        printf("decodetest %s: %s %d Hz %d ch, %.2f s (want %s %d Hz, %.2f s), left %.0f Hz, right %.0f Hz%s%s: %d\n",
               path, decoder_name(d), k.rate, k.ch, got, want, want_rate, secs, fl, fr, ogg ? ", title " : "", title, good);
        ok &= good;
        decoder_destroy(d);
    }
    printf("decodetest: %s\n", ok ? "all good" : "FAILED");
    return !ok;
}
