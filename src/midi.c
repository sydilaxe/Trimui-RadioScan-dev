/* MIDI over USB (see midi.h), on brickio (lib/brickio): its reader finds and reads the ports, its musical clock
 * (mclock, wired by mclockio) follows, leads and passes on the clock over MIDI and the Brick link, and blinkauto
 * takes a leading Brick's sound. What is RadioScan's own is here: the notes, bend and CCs, queued for the main
 * thread (which plays them as the buttons do), the RHYTHM page's clock settings, the notices. */
#define _GNU_SOURCE
#include "midi.h"

#include "../lib/brickio/blinkauto.h"
#include "../lib/brickio/link.h"
#include "../lib/brickio/linkpos.h"
#include "../lib/brickio/mclockio.h"
#include "../lib/brickio/midi.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static uint64_t now_us(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000000ULL + (uint64_t)(ts.tv_nsec / 1000);
}

/* ------------------------------------------------------------- notices */

static pthread_mutex_t nmx = PTHREAD_MUTEX_INITIALIZER;
static char notices[8][48];
static int n_head, n_tail;

void midi_notice(const char *fmt, const char *arg)
{
    pthread_mutex_lock(&nmx);
    if (n_head - n_tail < 8) {
        snprintf(notices[n_head % 8], sizeof notices[0], fmt, arg);
        n_head++;
    }
    pthread_mutex_unlock(&nmx);
}

int midi_take_notice(char *buf, int n)
{
    int got = 0;
    pthread_mutex_lock(&nmx);
    if (n_tail < n_head) {
        snprintf(buf, (size_t)n, "%s", notices[n_tail % 8]);
        n_tail++;
        got = 1;
    }
    pthread_mutex_unlock(&nmx);
    return got;
}

static void notice_line(const char *msg) { midi_notice("%.46s", msg); }

/* --------------------------------------------------- the queue, the parser */

/* one writer (the reader thread, or midi_feed), one reader (the main thread) */
#define MQ 512
static volatile uint32_t mq[MQ];
static volatile unsigned mq_w, mq_r;
static pthread_mutex_t put_mx = PTHREAD_MUTEX_INITIALIZER; /* the reader and a test's feed never at once */

static void put(int kind, int ch, int a, int b)
{
    if (mq_w - mq_r >= MQ)
        return; /* full: the newest are dropped */
    mq[mq_w % MQ] = (uint32_t)kind << 24 | (uint32_t)(ch & 15) << 16 | (uint32_t)(a & 127) << 8 | (uint32_t)(b & 127);
    __sync_synchronize();
    mq_w++;
}

int midi_take(int *kind, int *ch, int *a, int *b)
{
    if (mq_r == mq_w)
        return 0;
    __sync_synchronize();
    uint32_t m = mq[mq_r % MQ];
    __sync_synchronize();
    mq_r++;
    *kind = (int)(m >> 24), *ch = (int)(m >> 16 & 15), *a = (int)(m >> 8 & 127), *b = (int)(m & 127);
    return 1;
}

/* the notes, bend and CCs; the clock, song position and the link's position are brickio's (the reader's clock
 * hook, or mcio_feed) */
static uint8_t status, data[2];
static int ndata, skip; /* skip: inside a SysEx, or a system common message's data */

static int data_len(uint8_t st) { return (st & 0xf0) == 0xc0 || (st & 0xf0) == 0xd0 ? 1 : 2; }

static void message(void)
{
    switch (status & 0xf0) {
    case 0x90: put(data[1] ? 0x90 : 0x80, status & 15, data[0], data[1]); break; /* velocity 0: a note off */
    case 0x80: put(0x80, status & 15, data[0], 0); break;
    case 0xb0: put(0xb0, status & 15, data[0], data[1]); break;
    case 0xe0: put(0xe0, status & 15, data[0], data[1]); break;
    }
}

static void feed(const uint8_t *b, int n)
{
    pthread_mutex_lock(&put_mx);
    for (int i = 0; i < n; i++) {
        uint8_t c = b[i];
        if (c >= 0xf8) /* real time: anywhere, even inside another message (the clock's) */
            continue;
        if (c >= 0xf0) { /* SysEx, system common: their data isn't a channel message's */
            status = 0;
            skip = c != 0xf7;
            continue;
        }
        if (c & 0x80) {
            skip = 0;
            status = c;
            ndata = 0;
            continue;
        }
        if (skip || !status)
            continue;
        data[ndata++] = c;
        if (ndata >= data_len(status)) {
            message();
            ndata = 0; /* running status: the same kind again */
        }
    }
    pthread_mutex_unlock(&put_mx);
}

/* a port's bytes, on brickio's reader thread (its clock hook has had the clock already) */
static void on_raw(int dev, const uint8_t *b, int n, uint64_t t_ns, void *ud)
{
    (void)dev, (void)t_ns, (void)ud;
    feed(b, n);
}

/* ------------------------------------------------------------- the clock */

static const MidiClock *clk;
static int clock_out = 1, follow = 1, relay = 1; /* RS_MIDI_CLOCK=0, RS_MIDI_FOLLOW=0, RS_MIDI_RELAY=0 */

void midi_set_latency(float seconds) { mclock_set_latency(seconds < 0.f ? 0.f : seconds); }

/* the RHYTHM page's MIDI CLOCK settings (Clock, Start/Stop, Start Out, In Div, Out Div) over launch.sh's, into
 * brickio's clock (a few atomics; any thread) */
static void apply(void)
{
    if (!clk)
        return;
    int m = clk->mode();
    int f = follow && (m == MIDI_AUTO || m == MIDI_FOLLOW), s = clock_out && (m == MIDI_AUTO || m == MIDI_SEND);
    mclock_set_mode(f && s ? MCLOCK_AUTO : f ? MCLOCK_FOLLOW : s ? MCLOCK_SEND : MCLOCK_OFF);
    mclock_set_transport(!clk->clock_only());
    mclock_set_start_out(clk->start_out());
    mclock_set_ratio(clk->in_ratio(), clk->out_ratio());
    mclock_set_relay(relay && f && s); /* following on AUTO: the clock goes on to the other ports */
}

/* the rhythms, as brickio's clock sees them */
static float h_bpm(void) { return clk->bpm(); }
static void h_set_bpm(float b) { clk->set_bpm(b); }
static double h_position(void) { return clk->position(); }
static void h_set_position(double s) { clk->set_position(s); }
static void h_set_rate(double r) { clk->set_rate(r); }
static int h_playing(void) { return clk->playing(); }
static void h_set_playing(int on) { clk->set_playing(on); }
static const ClockHost host = {h_bpm, h_set_bpm, h_position, h_set_position, h_set_rate, h_playing, h_set_playing};
static void lk(void)
{
    if (clk && clk->lock)
        clk->lock();
}
static void ul(void)
{
    if (clk && clk->unlock)
        clk->unlock();
}

static int inited;
static void init_clock(int io)
{
    McioConfig c = {.host = &host, .lock = lk, .unlock = ul, .midi = io, .links = io, .notice = notice_line};
    mcio_init(&c);
    inited = 1;
}

void midi_set_host(const MidiClock *c)
{
    clk = c;
    if (!inited)
        init_clock(0);
    apply();
}

int midi_following(void) { return mclock_following(); }
int midi_links(void) { return mcio_links(); }
int midi_ports(void) { return midi_count() + mcio_links(); }
const char *midi_port_name(void) { return midi_count() ? midi_name() : ""; }

/* ---------------------------------------------------- for the tests */

void midi_feed_at(const uint8_t *b, int n, uint64_t t)
{
    if (!inited)
        init_clock(0);
    apply();
    mcio_feed(b, n, t);
    feed(b, n);
}

void midi_feed(const uint8_t *b, int n) { midi_feed_at(b, n, now_us()); }

void midi_reset(void)
{
    pthread_mutex_lock(&put_mx);
    status = 0, ndata = 0, skip = 0;
    mq_r = mq_w;
    pthread_mutex_unlock(&put_mx);
    if (!inited)
        init_clock(0);
    else
        mclock_reset();
}

int midi_link_pos(uint8_t *out, int max, double heard, double bpm, int playing)
{
    return linkpos_encode(out, max, heard, bpm, playing);
}

int midi_clock_step(uint64_t t, uint8_t *out, int max)
{
    if (!inited)
        init_clock(0);
    apply();
    mclock_watch(t);
    return mclock_step(t, out, max);
}

int midi_link_step(uint64_t t, uint8_t *out, int max) { return mclock_link_step(t, out, max); }

/* ------------------------------------------------------------- running */

static int running, link_on, link_audio;

static int env_on(const char *name)
{
    const char *v = getenv(name);
    return !(v && *v == '0');
}

void midi_io_start(void)
{
    clock_out = env_on("RS_MIDI_CLOCK");
    follow = env_on("RS_MIDI_FOLLOW");
    relay = env_on("RS_MIDI_RELAY");
    init_clock(1); /* the reader's clock and SysEx hooks, the links */
    midi_reset();
    apply();
    /* the readers at real-time priority (below the sound, above the screen): each byte's time is taken as it arrives */
    midi_set_priority(40);
    midi_set_raw(on_raw, NULL);
    midi_start(NULL, NULL);
    /* the bottom port as a clock link: a Brick with a hub can lead this one (RS_LINK=0: left alone), with the data
     * channel beside it for the leader's sound (BRICK LINK, a live feed; RS_LINK_AUDIO=0: not) */
    link_audio = env_on("RS_LINK_AUDIO");
    link_follow_data(link_audio);
    link_follow_priority(40);
    link_on = link_follow_start("RS", mcio_link_bytes, NULL, notice_line);
    if (link_on && link_audio) {
        BlConfig bc = {.app = "RS", .name = "RadioScan", .rate = 48000, .nports = 1};
        bc.ports[0] = (BlinkPort){BLINK_PORT_AUDIO_IN, 0, 2, "LIVE"};
        link_audio = bla_follow_start(&bc) == 0;
    }
    else
        link_audio = 0;
    mcio_start();
    running = 1;
}

void midi_io_stop(void)
{
    if (!running)
        return;
    running = 0;
    mcio_stop(); /* STOP out if the clock was going (and START OUT is on) */
    if (link_audio)
        bla_stop();
    link_audio = 0;
    if (link_on)
        link_follow_stop(); /* the bottom port given back */
    midi_set_raw(NULL, NULL);
    midi_stop();
}

int midi_link_audio_on(void) { return link_audio; }

int midi_link_audio_peer(char *name, int n)
{
    if (!link_audio)
        return 0;
    BlinkHello h;
    int k = bla_peers(&h);
    if (k && name)
        snprintf(name, (size_t)n, "%s", h.name);
    return k > 0;
}

/* main thread, each frame: the settings into the clock, and MIDI ports coming and going */
void midi_tick(void)
{
    static int ports_was;
    apply();
    if (!running)
        return;
    int n = midi_count();
    if (n > ports_was)
        midi_notice("MIDI: %.40s", n == 1 ? midi_name() : "another port");
    else if (n < ports_was)
        midi_notice("MIDI: %.40s", "a port went");
    ports_was = n;
}
