/* Background internet-radio player: HTTP(S)/ICY or HLS (hls.c) -> MP3 / AAC / Ogg Vorbis / Ogg Opus decode (decode.c) -> ring buffer -> resampled float output.
 * A file:// URL plays a local .wav file instead, looped, through the same ring and resampler.
 * Each Stream is independent (own thread, decoder and buffer), so two can run at once. */
#ifndef STREAM_H
#define STREAM_H

typedef enum { ST_IDLE, ST_CONNECTING, ST_BUFFERING, ST_PLAYING, ST_ERROR } StreamState;

typedef struct Stream Stream;

Stream *stream_create(int out_rate);
void stream_destroy(Stream *s);
void stream_play(Stream *s, const char *url);
void stream_stop(Stream *s);

/* Audio thread: fill `frames` interleaved stereo floats. Always fills (silence when starved). */
void stream_read(Stream *s, float *out, int frames);

StreamState stream_state(Stream *s);
void stream_status(Stream *s, char *buf, int n);   /* human-readable status line */
void stream_title(Stream *s, char *buf, int n);    /* ICY StreamTitle (now playing) */
int stream_src_rate(Stream *s);
int stream_bitrate(Stream *s);
const char *stream_codec(Stream *s); /* "MP3", "AAC", "HE-AAC", "VORBIS", "OPUS" while a stream plays, else "" */
float stream_buffer_seconds(Stream *s);
int stream_waiting(Stream *s); /* a station asked for and nothing of it (or left of it) to hear yet */
/* a station that played and dropped is reconnected by itself (after 1, 2, 4, 8, then every 15 s, its status saying
 * "Reconnecting"): how many tries since it last played, 0 while it plays */
int stream_drops(Stream *s);

/* local files: file://name.wav is relative to the root (the app folder), file:///abs/path.wav is absolute */
void stream_set_file_root(const char *dir);
int stream_is_file(const char *url);
void stream_file_path(const char *url, char *out, int n);

/* Live feeds: input:// plays the sound coming in on a USB audio interface's input instead of a station, and link://
 * a leading Brick's sound over the Brick link, through the same Stream, so a voice tunes to them, scans and
 * crossfades as with any station. The device's audio code gives the reader (stream_set_live): it fills `frames`
 * stereo floats of the feed asked for, from the block the audio thread is making now. Without one (the Miyoo), they
 * show as an error. */
enum { STREAM_LIVE_NONE, STREAM_LIVE_INPUT, STREAM_LIVE_LINK };
int stream_live_kind(const char *url);                 /* STREAM_LIVE_* */
void stream_set_live(void (*read)(int kind, float *out, int frames));

#endif
