/* hls.h: HTTP Live Streaming (.m3u8) for the stream player, as the big broadcasters serve radio now. The playlist
 * reader (a master playlist's variants, a media playlist's segments, AES-128 keys), the MPEG-TS demuxer that takes
 * the audio out of a segment (ADTS AAC or MP3), and the clean-up of packed-audio segments (their ID3 tag). Pure
 * functions: stream.c fetches and feeds. fMP4 segments (#EXT-X-MAP) aren't read. */
#ifndef HLS_H
#define HLS_H

#include <stdint.h>

#define HLS_MAX_SEGS 64

typedef struct {
    char url[1024];
    long seq;          /* its media sequence number */
    float dur;
    int key;           /* 1: AES-128, the key at key_url */
    char key_url[1024];
    uint8_t iv[16];    /* the IV: given, or the sequence number */
} HlsSeg;

typedef struct {
    int master;              /* a master playlist: variant is the one to play */
    char variant[1024];
    int target;              /* #EXT-X-TARGETDURATION, s */
    long media_seq;
    int endlist;
    int fmp4;                /* #EXT-X-MAP: fragmented MP4, not read */
    int bad_key;             /* a key method other than NONE and AES-128 */
    int nseg;
    HlsSeg seg[HLS_MAX_SEGS];
} HlsList;

/* an #EXTM3U body read from base (its URL, for relative links). 0, or -1 if it isn't HLS */
int hls_parse(const char *body, const char *base, HlsList *l);
/* ref relative to base, as a browser would */
void hls_resolve(const char *base, const char *ref, char *out, int n);
/* how many bytes of a packed-audio segment's ID3 tag to skip (0 without one) */
int hls_id3_len(const uint8_t *p, int n);
/* a segment that is MPEG-TS (sync bytes every 188) */
int hls_is_ts(const uint8_t *p, int n);

/* MPEG-TS: the audio stream's bytes (the first AAC or MP3 stream in the program), in order, to out */
typedef struct {
    uint8_t carry[188];
    int ncarry;
    int pmt_pid, audio_pid, stream_type; /* 0x0F ADTS AAC, 0x03 / 0x04 MP3 */
    int in_pes;                          /* inside an audio PES, its header passed */
    int skip;                            /* PES header bytes still to skip (a header split over packets) */
} TsDemux;

void ts_init(TsDemux *t);
/* -1 if out asked to stop (out returning nonzero) */
int ts_feed(TsDemux *t, const uint8_t *p, int n, int (*out)(void *ctx, const uint8_t *p, int n), void *ctx);

#endif
