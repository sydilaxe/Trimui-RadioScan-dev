/* decode.c: a radio stream's bytes to 16-bit PCM (see decode.h). MP3 is minimp3 as before; AAC is faad2 on ADTS
 * frames, which this file finds and checks itself so faad2 only ever sees a whole frame; Ogg pages are found and
 * checked (CRC) here too, then their packets go to libopus, or the pages to stb_vorbis's push API. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "decode.h"

#define MINIMP3_IMPLEMENTATION
#include "minimp3.h"

#include <neaacdec.h>
#include <opus.h>

#define STB_VORBIS_NO_PULLDATA_API
#define STB_VORBIS_NO_STDIO
#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#define IN_MAX (64 * 1024)      /* bytes waiting to be decoded */
#define DETECT_BYTES 8192       /* how much to look at before deciding, at most */
#define VB_MAX (512 * 1024)     /* Vorbis: pages waiting (the headers of a song with a big comment block) */
#define PKT_MAX (64 * 1024)     /* Opus: the largest packet taken */
#define OUT_MAX 8192            /* frames of PCM handed on at once */

enum { OGG_NONE, OGG_VORBIS, OGG_OPUS };

struct Decoder {
    int fmt;
    char ctype[64];
    unsigned char in[IN_MAX];
    int in_len;
    int frames_ok, bad_bytes, bitrate;
    int16_t out[OUT_MAX * 2];

    mp3dec_t mp3;
    int16_t mp3pcm[MINIMP3_MAX_SAMPLES_PER_FRAME];

    NeAACDecHandle aac;
    int aac_ready, aac_sbr;

    /* Ogg: the logical stream followed (its serial), what's in it, and its decoder */
    int ogg_kind, ogg_serial, ogg_npkt;
    unsigned char *pkt;
    int pkt_len, pkt_skip; /* a packet built across pages; pkt_skip: too big, dropped to its end */
    unsigned char *vb;
    int vb_len;
    stb_vorbis *vorbis;
    OpusDecoder *opus;
    int opus_ch, opus_skip;
    float opus_gain;
    char title[256]; /* an Ogg song's ARTIST - TITLE, from its comments */
    int title_new;
};

/* ------------------------------------------------------------------ telling the format */

static int adts_len(const unsigned char *p) /* an ADTS frame's length, or 0 if p isn't one's header */
{
    if (p[0] != 0xFF || (p[1] & 0xF6) != 0xF0) return 0; /* sync, layer 0 */
    if (((p[2] >> 2) & 0xF) > 12) return 0;              /* the sample rate's index */
    int len = ((p[3] & 3) << 11) | (p[4] << 3) | (p[5] >> 5);
    return len >= 7 ? len : 0;
}

static int mp3_len(const unsigned char *p) /* an MPEG audio frame's length (layer III), or 0 */
{
    if (p[0] != 0xFF || (p[1] & 0xE0) != 0xE0) return 0;
    int ver = (p[1] >> 3) & 3, layer = (p[1] >> 1) & 3, bri = p[2] >> 4, sri = (p[2] >> 2) & 3, pad = (p[2] >> 1) & 1;
    if (ver == 1 || layer != 1 || bri == 0 || bri == 15 || sri == 3) return 0;
    static const int br1[15] = {0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320};
    static const int br2[15] = {0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160};
    static const int sr[3] = {44100, 48000, 32000};
    int rate = sr[sri] >> (ver == 3 ? 0 : ver == 2 ? 1 : 2);
    return ver == 3 ? 144000 * br1[bri] / rate + pad : 72000 * br2[bri] / rate + pad;
}

/* two frames in a row, one right after the other: then it's that format */
static int chain(const unsigned char *p, int n, int (*flen)(const unsigned char *))
{
    for (int i = 0; i + 6 < n; i++) {
        int l = flen(p + i);
        if (l && i + l + 6 < n && flen(p + i + l)) return 1;
    }
    return 0;
}

static int detect(Decoder *d, int final)
{
    const unsigned char *p = d->in;
    int n = d->in_len;
    if (n >= 4 && !memcmp(p, "OggS", 4)) return FMT_OGG;
    int aac = chain(p, n, adts_len), mp3 = chain(p, n, mp3_len);
    if (aac && !mp3) return FMT_AAC;
    if (mp3 && !aac) return FMT_MP3;
    if (n >= 4 && memmem(p, n, "OggS", 4)) return FMT_OGG;
    if (!final && n < DETECT_BYTES) return FMT_UNKNOWN;
    /* still not sure: the Content-Type, else MP3 as always */
    if (strcasestr(d->ctype, "ogg") || strcasestr(d->ctype, "opus") || strcasestr(d->ctype, "vorbis")) return FMT_OGG;
    if (strcasestr(d->ctype, "aac") || strcasestr(d->ctype, "mp4a")) return FMT_AAC;
    return FMT_MP3;
}

const char *decoder_unsupported(const char *ct)
{
    if (!ct) return NULL;
    if (strcasestr(ct, "flac")) return "FLAC";
    if (strcasestr(ct, "mp4") && !strcasestr(ct, "mp4a")) return "MP4";
    return NULL;
}

/* ------------------------------------------------------------------ PCM out */

static int16_t s16(float v)
{
    v *= 32767.0f;
    return v > 32767.0f ? 32767 : v < -32768.0f ? -32768 : (int16_t)lrintf(v);
}

/* `frames` frames of `ch` planes (Vorbis) or interleaved (Opus) floats, as 16-bit stereo or mono */
static int emit_float(Decoder *d, float **planes, const float *inter, int ch, int frames, int rate, DecodeEmit emit, void *ctx)
{
    int oc = ch > 1 ? 2 : 1;
    int r1 = ch >= 3 ? 2 : 1; /* Vorbis 3+ channels: left, centre, right... (the right is the third) */
    for (int at = 0; at < frames;) {
        int n = frames - at > OUT_MAX ? OUT_MAX : frames - at;
        for (int i = 0; i < n; i++) {
            float l = planes ? planes[0][at + i] : inter[(at + i) * ch];
            d->out[i * oc] = s16(l);
            if (oc == 2) d->out[i * 2 + 1] = s16(planes ? planes[r1][at + i] : inter[(at + i) * ch + 1]);
        }
        if (emit(ctx, d->out, n, oc, rate)) return -1;
        at += n;
    }
    return 0;
}

/* ------------------------------------------------------------------ MP3 (as stream.c did it) */

static int feed_mp3(Decoder *d, DecodeEmit emit, void *ctx)
{
    int pos = 0;
    while (d->in_len - pos > 2048) { /* whole frames, keeping a tail for a partial one */
        mp3dec_frame_info_t info;
        int samples = mp3dec_decode_frame(&d->mp3, d->in + pos, d->in_len - pos, d->mp3pcm, &info);
        if (info.frame_bytes == 0) { pos = d->in_len; break; }
        pos += info.frame_bytes;
        if (samples > 0) {
            d->frames_ok++, d->bad_bytes = 0;
            if (!d->bitrate) d->bitrate = info.bitrate_kbps;
            if (emit(ctx, d->mp3pcm, samples, info.channels, info.hz)) return -1;
        } else
            d->bad_bytes += info.frame_bytes;
    }
    memmove(d->in, d->in + pos, d->in_len - pos);
    d->in_len -= pos;
    return 0;
}

/* ------------------------------------------------------------------ AAC (ADTS) */

static int aac_open(Decoder *d, const unsigned char *frame, int len)
{
    d->aac = NeAACDecOpen();
    if (!d->aac) return -1;
    NeAACDecConfigurationPtr c = NeAACDecGetCurrentConfiguration(d->aac);
    c->outputFormat = FAAD_FMT_16BIT;
    c->downMatrix = 1; /* 5.1 to stereo */
    c->defObjectType = LC;
    NeAACDecSetConfiguration(d->aac, c);
    unsigned long rate;
    unsigned char ch;
    if (NeAACDecInit(d->aac, (unsigned char *)frame, (unsigned long)len, &rate, &ch) < 0) {
        NeAACDecClose(d->aac);
        d->aac = NULL;
        return -1;
    }
    d->aac_ready = 1;
    return 0;
}

static int feed_aac(Decoder *d, DecodeEmit emit, void *ctx)
{
    int pos = 0;
    while (d->in_len - pos >= 7) {
        unsigned char *p = d->in + pos;
        int len = adts_len(p);
        if (!len) { pos++, d->bad_bytes++; continue; } /* find the next header */
        if (d->in_len - pos < len + 7) {
            if (len > IN_MAX / 2) { pos++, d->bad_bytes++; continue; } /* not a real frame */
            break; /* the rest of the frame, and the next header to check it by, aren't here yet */
        }
        if (!adts_len(p + len)) { pos++, d->bad_bytes++; continue; } /* the next frame's header must follow it */
        if (!d->aac_ready && aac_open(d, p, len)) { pos += len, d->bad_bytes += len; continue; }
        NeAACDecFrameInfo fi;
        int16_t *pcm = NeAACDecDecode(d->aac, &fi, p, (unsigned long)len);
        pos += len;
        if (fi.error || !pcm) {
            d->bad_bytes += len;
            continue;
        }
        if (fi.samples && fi.channels) {
            d->frames_ok++, d->bad_bytes = 0;
            d->aac_sbr = fi.sbr != NO_SBR;
            int frames = (int)(fi.samples / fi.channels);
            if (fi.channels <= 2) {
                if (emit(ctx, pcm, frames, fi.channels, (int)fi.samplerate)) return -1;
            } else { /* downMatrix should have made it stereo; if not, the first two */
                for (int at = 0; at < frames;) {
                    int n = frames - at > OUT_MAX ? OUT_MAX : frames - at;
                    for (int i = 0; i < n; i++)
                        d->out[i * 2] = pcm[(at + i) * fi.channels], d->out[i * 2 + 1] = pcm[(at + i) * fi.channels + 1];
                    if (emit(ctx, d->out, n, 2, (int)fi.samplerate)) return -1;
                    at += n;
                }
            }
        }
    }
    memmove(d->in, d->in + pos, d->in_len - pos);
    d->in_len -= pos;
    return 0;
}

/* ------------------------------------------------------------------ Ogg */

static uint32_t crc_table[256];
static void crc_init(void)
{
    if (crc_table[1]) return;
    for (uint32_t i = 0; i < 256; i++) {
        uint32_t r = i << 24;
        for (int k = 0; k < 8; k++) r = r & 0x80000000u ? (r << 1) ^ 0x04c11db7u : r << 1;
        crc_table[i] = r;
    }
}
static uint32_t ogg_crc(const unsigned char *p, int n)
{
    uint32_t c = 0;
    for (int i = 0; i < n; i++) {
        unsigned char b = (i >= 22 && i < 26) ? 0 : p[i]; /* the CRC's own field counts as zero */
        c = (c << 8) ^ crc_table[((c >> 24) ^ b) & 0xff];
    }
    return c;
}
static uint32_t le32(const unsigned char *p) { return p[0] | p[1] << 8 | p[2] << 16 | (uint32_t)p[3] << 24; }

/* a song's comments (KEY=value, the key in any case) as its title: "ARTIST - TITLE", or what there is */
static void comments_title(Decoder *d, char **list, const int *lens, int n)
{
    char artist[128] = "", title[128] = "";
    for (int i = 0; i < n; i++) {
        const char *c = list[i];
        int l = lens ? lens[i] : (int)strlen(c);
        char *dst = NULL;
        int k = 0;
        if (l > 7 && !strncasecmp(c, "ARTIST=", 7)) dst = artist, k = 7;
        else if (l > 6 && !strncasecmp(c, "TITLE=", 6)) dst = title, k = 6;
        if (!dst || dst[0]) continue;
        int m = l - k < 127 ? l - k : 127;
        memcpy(dst, c + k, m);
        dst[m] = 0;
    }
    if (!artist[0] && !title[0]) return;
    snprintf(d->title, sizeof d->title, "%s%s%s", artist, artist[0] && title[0] ? " - " : "", title);
    d->title_new = 1;
}

static uint32_t le32(const unsigned char *p);
static void opus_tags(Decoder *d, const unsigned char *p, int n)
{
    if (n < 16 || memcmp(p, "OpusTags", 8)) return;
    int at = 8;
    uint32_t vl = le32(p + at);
    if (vl > (uint32_t)(n - 16)) return;
    at += 4 + (int)vl;
    uint32_t cnt = le32(p + at);
    at += 4;
    char *list[32];
    int lens[32], k = 0;
    for (uint32_t i = 0; i < cnt && k < 32 && at + 4 <= n; i++) {
        uint32_t l = le32(p + at);
        at += 4;
        if (l > (uint32_t)(n - at)) break;
        list[k] = (char *)p + at, lens[k++] = (int)l;
        at += (int)l;
    }
    comments_title(d, list, lens, k);
}

static void ogg_close_codec(Decoder *d)
{
    if (d->vorbis) stb_vorbis_close(d->vorbis), d->vorbis = NULL;
    if (d->opus) opus_decoder_destroy(d->opus), d->opus = NULL;
    d->ogg_kind = OGG_NONE, d->vb_len = 0, d->pkt_len = 0, d->pkt_skip = 0, d->ogg_npkt = 0;
}

static int vorbis_run(Decoder *d, DecodeEmit emit, void *ctx)
{
    int pos = 0;
    if (!d->vorbis) {
        int used = 0, err = 0;
        d->vorbis = stb_vorbis_open_pushdata(d->vb, d->vb_len, &used, &err, NULL);
        if (!d->vorbis) {
            if (err == VORBIS_need_more_data && d->vb_len < VB_MAX - 65536) return 0;
            d->bad_bytes += d->vb_len;
            ogg_close_codec(d); /* not one we can play: wait for the next song's stream */
            return 0;
        }
        pos = used;
        stb_vorbis_comment c = stb_vorbis_get_comment(d->vorbis);
        comments_title(d, c.comment_list, NULL, c.comment_list_length);
    }
    int rate = (int)stb_vorbis_get_info(d->vorbis).sample_rate;
    for (;;) {
        int ch = 0, samples = 0;
        float **out = NULL;
        int used = stb_vorbis_decode_frame_pushdata(d->vorbis, d->vb + pos, d->vb_len - pos, &ch, &out, &samples);
        if (used == 0) break;
        pos += used;
        if (samples > 0 && ch > 0) {
            d->frames_ok++, d->bad_bytes = 0;
            if (emit_float(d, out, NULL, ch, samples, rate, emit, ctx)) return -1;
        }
    }
    memmove(d->vb, d->vb + pos, d->vb_len - pos);
    d->vb_len -= pos;
    return 0;
}

static int opus_packet(Decoder *d, const unsigned char *p, int n, DecodeEmit emit, void *ctx)
{
    int k = d->ogg_npkt++;
    if (k == 0) { /* OpusHead */
        if (n < 19 || memcmp(p, "OpusHead", 8)) { ogg_close_codec(d); return 0; }
        int ch = p[9], family = p[18], err = 0;
        if (ch < 1 || ch > 2 || family != 0) { ogg_close_codec(d); return 0; } /* surround Opus: not here */
        d->opus_ch = ch;
        d->opus_skip = p[10] | p[11] << 8;
        int16_t gain = (int16_t)(p[16] | p[17] << 8);
        d->opus_gain = powf(10.0f, gain / (20.0f * 256.0f));
        d->opus = opus_decoder_create(48000, ch, &err);
        if (!d->opus || err != OPUS_OK) ogg_close_codec(d);
        return 0;
    }
    if (k == 1) { opus_tags(d, p, n); return 0; }
    if (!d->opus) return 0;
    static float pcm[5760 * 2];
    int got = opus_decode_float(d->opus, p, n, pcm, 5760, 0);
    if (got <= 0) { d->bad_bytes += n; return 0; }
    d->frames_ok++, d->bad_bytes = 0;
    int skip = d->opus_skip < got ? d->opus_skip : got;
    d->opus_skip -= skip;
    if (d->opus_gain != 1.0f)
        for (int i = 0; i < got * d->opus_ch; i++) pcm[i] *= d->opus_gain;
    if (got > skip && emit_float(d, NULL, pcm + skip * d->opus_ch, d->opus_ch, got - skip, 48000, emit, ctx)) return -1;
    return 0;
}

/* one checked page of the stream followed (or the start of a new one) */
static int ogg_page(Decoder *d, const unsigned char *pg, int hlen, int blen, DecodeEmit emit, void *ctx)
{
    int flags = pg[5], serial = (int)le32(pg + 14), nseg = pg[26];
    const unsigned char *body = pg + hlen;
    if (flags & 2) { /* the first page of a stream: a new song, or the station's first */
        int kind = blen >= 7 && !memcmp(body, "\x01vorbis", 7) ? OGG_VORBIS
                 : blen >= 8 && !memcmp(body, "OpusHead", 8) ? OGG_OPUS : OGG_NONE;
        if (kind == OGG_NONE) return 0; /* a stream of something else (a skeleton, video): not followed */
        ogg_close_codec(d);
        d->ogg_kind = kind, d->ogg_serial = serial;
    }
    if (d->ogg_kind == OGG_NONE || serial != d->ogg_serial) return 0;
    if (d->ogg_kind == OGG_VORBIS) {
        if (d->vb_len + hlen + blen > VB_MAX) { d->bad_bytes += d->vb_len; ogg_close_codec(d); return 0; }
        memcpy(d->vb + d->vb_len, pg, hlen + blen);
        d->vb_len += hlen + blen;
        return vorbis_run(d, emit, ctx);
    }
    /* Opus: the page's packets, from the lacing values */
    if (!(flags & 1)) d->pkt_len = 0, d->pkt_skip = 0;      /* not a continuation: a part-packet before is lost */
    else if (d->pkt_len == 0 && !d->pkt_skip) d->pkt_skip = 1; /* a continuation of a packet we never saw the start of */
    int at = 0;
    for (int i = 0; i < nseg; i++) {
        int l = pg[27 + i];
        if (!d->pkt_skip) {
            if (d->pkt_len + l > PKT_MAX) d->pkt_skip = 1, d->pkt_len = 0;
            else memcpy(d->pkt + d->pkt_len, body + at, l), d->pkt_len += l;
        }
        at += l;
        if (l < 255) { /* the packet ends here */
            int r = 0;
            if (d->pkt_skip) d->ogg_npkt++; /* lost or too big (the tags, with a picture): counted, not decoded */
            else r = opus_packet(d, d->pkt, d->pkt_len, emit, ctx);
            d->pkt_len = 0, d->pkt_skip = 0;
            if (r) return -1;
            if (d->ogg_kind == OGG_NONE) return 0;
        }
    }
    return 0;
}

static int feed_ogg(Decoder *d, DecodeEmit emit, void *ctx)
{
    int pos = 0;
    while (d->in_len - pos >= 27) {
        unsigned char *p = d->in + pos;
        if (memcmp(p, "OggS", 4) || p[4] != 0) { pos++, d->bad_bytes++; continue; }
        int nseg = p[26], hlen = 27 + nseg;
        if (d->in_len - pos < hlen) break;
        int blen = 0;
        for (int i = 0; i < nseg; i++) blen += p[27 + i];
        if (d->in_len - pos < hlen + blen) break;
        if (ogg_crc(p, hlen + blen) != le32(p + 22)) { pos++, d->bad_bytes++; continue; }
        if (ogg_page(d, p, hlen, blen, emit, ctx)) return -1;
        pos += hlen + blen;
    }
    memmove(d->in, d->in + pos, d->in_len - pos);
    d->in_len -= pos;
    return 0;
}

/* ------------------------------------------------------------------ the API */

Decoder *decoder_create(const char *content_type)
{
    Decoder *d = calloc(1, sizeof *d);
    if (!d) return NULL;
    snprintf(d->ctype, sizeof d->ctype, "%s", content_type ? content_type : "");
    mp3dec_init(&d->mp3);
    crc_init();
    return d;
}

void decoder_destroy(Decoder *d)
{
    if (!d) return;
    ogg_close_codec(d);
    if (d->aac) NeAACDecClose(d->aac);
    free(d->pkt);
    free(d->vb);
    free(d);
}

static int run(Decoder *d, DecodeEmit emit, void *ctx)
{
    switch (d->fmt) {
    case FMT_MP3: return feed_mp3(d, emit, ctx);
    case FMT_AAC: return feed_aac(d, emit, ctx);
    case FMT_OGG: return feed_ogg(d, emit, ctx);
    }
    return 0;
}

int decoder_feed(Decoder *d, const unsigned char *p, int n, DecodeEmit emit, void *ctx)
{
    while (n > 0) {
        int k = IN_MAX - d->in_len;
        if (k == 0) { /* nothing in it decodes: start again from what comes next */
            d->bad_bytes += d->in_len;
            d->in_len = 0;
            k = IN_MAX;
        }
        if (k > n) k = n;
        memcpy(d->in + d->in_len, p, k);
        d->in_len += k, p += k, n -= k;
        if (d->fmt == FMT_UNKNOWN) {
            d->fmt = detect(d, d->in_len == IN_MAX);
            if (d->fmt == FMT_UNKNOWN) continue;
            if (d->fmt == FMT_OGG) {
                d->pkt = malloc(PKT_MAX), d->vb = malloc(VB_MAX);
                if (!d->pkt || !d->vb) return -1;
            }
        }
        if (run(d, emit, ctx)) return -1;
    }
    return 0;
}

int decoder_format(const Decoder *d) { return d->fmt; }
int decoder_title(Decoder *d, char *buf, int n)
{
    if (!d->title_new) return 0;
    d->title_new = 0;
    snprintf(buf, n, "%s", d->title);
    return 1;
}
int decoder_frames_ok(const Decoder *d) { return d->frames_ok; }
int decoder_bad_bytes(const Decoder *d) { return d->bad_bytes; }
int decoder_bitrate(const Decoder *d) { return d->bitrate; }

const char *decoder_name(const Decoder *d)
{
    switch (d->fmt) {
    case FMT_MP3: return "MP3";
    case FMT_AAC: return d->aac_sbr ? "HE-AAC" : "AAC";
    case FMT_OGG: return d->ogg_kind == OGG_VORBIS ? "VORBIS" : d->ogg_kind == OGG_OPUS ? "OPUS" : "OGG";
    }
    return "";
}
