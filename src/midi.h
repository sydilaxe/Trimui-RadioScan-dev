/* MIDI over USB, on brickio (lib/brickio), as in Columbia Street, Jaffedrone and Conduit: class-compliant keyboards,
 * controllers, sequencers and drum machines on the TrimUI's USB host port (the Brick's top USB-C), read through
 * ALSA's raw MIDI ports (/dev/snd/midiC*D*) by brickio's reader, at real-time priority, each message stamped as it
 * arrives. Ports are found as they are plugged in.
 *
 * In:
 *   notes   channel 1 plays voice A's pitch, channel 2 voice B's: middle C (60) is the voice's own PITCH, each key
 *           a semitone from it (up to two octaves either way). While keys are held the voice follows the last one;
 *           with all let go it goes back to its PITCH. Pitch bend moves it up to two semitones more either way.
 *   CC      the voice, engine and mix settings, on any channel: the map (main.c's midi_map; docs/MIDI.md is the
 *           chart) is RadioScan's own by default, and MIDI LEARN (R2 on a setting) changes it, kept in midimap.txt.
 *           CC 120 / 123 let every key go
 *   clock   brickio's musical clock (mclock, wired by mclockio): the tempo from a line through the last four beats
 *           of ticks (one beat after a change), the phase held on the audio clock by trimming the clock's speed,
 *           lost ticks counted; START, CONTINUE (on the tick), STOP and song position start, stop and place the
 *           rhythms (not with MIDI Start set to IGNORE). IN DIV follows a clock at a ratio of its tempo (1/2: half
 *           time)
 * Out, to every port: clock (24 a quarter note, at OUT DIV times the tempo), START and STOP (not with START OUT
 * off) while the rhythms run and no clock is coming in, timed to the sound as it is heard. Following a clock on
 * AUTO, it goes on to the other ports from this Brick's heard sound (RS_MIDI_RELAY=0: not). Which way the clock
 * goes is the RHYTHM page's MIDI Clock (P_MIDI: AUTO as above, SEND always, FOLLOW only, OFF neither). Bricks also
 * follow one another over USB through a hub (brickio's link.h), as Columbia Street, HI5, Jaffedrone and Conduit
 * do, at the leader's own tempo whatever IN DIV says; a leading Brick's sound comes in on the same cable (BRICK
 * LINK, a live feed: RS_LINK_AUDIO=0 doesn't offer it).
 *
 * In launch.sh: RS_MIDI=0 turns it off, RS_MIDI_CLOCK=0 never sends clock, RS_MIDI_FOLLOW=0 never follows it,
 * RS_MIDI_RELAY=0 doesn't pass a followed clock on, RS_LINK=0 leaves the bottom port alone. */
#pragma once
#include <stdint.h>

/* the tempo clock the MIDI clock drives and is driven by, from the main program. brickio's clock thread calls the
 * set_ functions holding lock / unlock (the audio lock); the reads are made without it */
enum { MIDI_AUTO, MIDI_SEND, MIDI_FOLLOW, MIDI_OFF, NMIDIMODE };
typedef struct {
    int (*mode)(void);          /* MIDI_* */
    int (*clock_only)(void);    /* follow the tempo, not START / STOP / song position */
    int (*start_out)(void);     /* START and STOP go out with the clock */
    double (*in_ratio)(void);   /* the rhythms' tempo to a clock coming in (IN DIV: 0.5 half time) */
    double (*out_ratio)(void);  /* the clock sent to the rhythms' tempo (OUT DIV: 2 double time) */
    float (*bpm)(void);
    void (*set_bpm)(float bpm);
    double (*position)(void);   /* in 16ths */
    void (*set_position)(double steps);
    void (*set_rate)(double rate); /* the speed trim, 1 = none */
    int (*playing)(void);
    void (*set_playing)(int on);
    void (*lock)(void);
    void (*unlock)(void);
} MidiClock;
void midi_set_host(const MidiClock *c);
void midi_set_latency(float seconds); /* from the clock's position to the sound heard, without the audio clock */

/* brickio's reader (real time), the Brick link's follower on the bottom port (RS_LINK=0 leaves it alone) with its
 * data channel for the leader's sound (RS_LINK_AUDIO=0: not), and the clock's own thread (every millisecond) */
void midi_io_start(void);
void midi_io_stop(void);
int midi_link_audio_on(void); /* the leader's sound can come in (BRICK LINK): brickio's blinkauto is running */
int midi_link_audio_peer(char *name, int n); /* a leading Brick is sending it now, and its name */
void midi_tick(void);      /* main thread, each frame: the settings into the clock, ports coming and going */
int midi_following(void);  /* an outside clock leads */
int midi_ports(void);      /* the MIDI ports open, links included */
int midi_links(void);      /* Bricks following this one over the USB clock link */
const char *midi_port_name(void); /* the first MIDI port's name ("" if none) */
/* a message for the screen, any thread (fmt with one %s) */
void midi_notice(const char *fmt, const char *arg);
/* messages for the screen ("MIDI: <device>"), main thread */
int midi_take_notice(char *buf, int n);
/* the next note, CC or bend for the main thread: kind 0x90 note on, 0x80 note off, 0xb0 CC, 0xe0 pitch bend (a: the
 * low 7 bits, b: the high); 0 when there's none */
int midi_take(int *kind, int *ch, int *a, int *b);

/* the parser and the clock without the threads or devices, for the tests: bytes in, as if from a port */
void midi_feed(const uint8_t *b, int n);
void midi_feed_at(const uint8_t *b, int n, uint64_t now_us); /* as heard at that time */
void midi_reset(void);
/* the clock out, stepped by hand: the bytes it would send now */
int midi_clock_step(uint64_t now_us, uint8_t *out, int max);
/* the leading Brick's position for the ones following over the link: its bytes (F0 7D 'T' 'L' ... F7, brickio's
 * linkpos), and when they are due (every 20 ms while the clock goes out; 0 when not) */
int midi_link_pos(uint8_t *out, int max, double heard, double bpm, int playing);
int midi_link_step(uint64_t now_us, uint8_t *out, int max);
