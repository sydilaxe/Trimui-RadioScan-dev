/* decode.h: a radio stream's bytes to 16-bit PCM, whatever it is: MP3 (minimp3), AAC in ADTS (faad2, HE-AAC v1
 * and v2 included), or Ogg with Vorbis (stb_vorbis) or Opus (libopus) in it, chained streams included (a new song
 * on an Ogg station is a new stream). The format is told from the first bytes, the server's Content-Type breaking
 * a tie. Worker thread only. */
#ifndef DECODE_H
#define DECODE_H

#include <stdint.h>

enum { FMT_UNKNOWN, FMT_MP3, FMT_AAC, FMT_OGG };

typedef struct Decoder Decoder;

/* PCM out: `frames` frames of `channels` (1 or 2) interleaved samples at `rate`. Return nonzero to stop decoding. */
typedef int (*DecodeEmit)(void *ctx, const int16_t *pcm, int frames, int channels, int rate);

Decoder *decoder_create(const char *content_type);
void decoder_destroy(Decoder *d);
/* the next bytes of the stream; -1 if emit asked to stop */
int decoder_feed(Decoder *d, const unsigned char *p, int n, DecodeEmit emit, void *ctx);
int decoder_format(const Decoder *d);  /* FMT_*: FMT_UNKNOWN until the first bytes have told */
const char *decoder_name(const Decoder *d); /* "MP3", "AAC", "HE-AAC", "VORBIS", "OPUS", or "" */
int decoder_frames_ok(const Decoder *d); /* frames decoded so far */
int decoder_bad_bytes(const Decoder *d); /* bytes since the last good frame that decoded to nothing */
int decoder_bitrate(const Decoder *d);   /* kbps if the format says, else 0 */
/* an Ogg song's title from its comments ("ARTIST - TITLE"): 1 and the title when a new one has come since */
int decoder_title(Decoder *d, char *buf, int n);
/* FLAC and the like: the format's name if the Content-Type is one we can't play, else NULL */
const char *decoder_unsupported(const char *content_type);

#endif
