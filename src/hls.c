/* hls.c: HLS playlists and MPEG-TS audio. See hls.h. */
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "hls.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

void hls_resolve(const char *base, const char *ref, char *out, int n)
{
    if (strstr(ref, "://")) { snprintf(out, n, "%s", ref); return; }
    const char *scheme = strstr(base, "://");
    if (!scheme) { snprintf(out, n, "%s", ref); return; }
    const char *host_end = strchr(scheme + 3, '/');
    int host_len = host_end ? (int)(host_end - base) : (int)strlen(base);
    if (ref[0] == '/' && ref[1] == '/') { /* scheme-relative */
        snprintf(out, n, "%.*s:%s", (int)(scheme - base), base, ref);
        return;
    }
    if (ref[0] == '/') { snprintf(out, n, "%.*s%s", host_len, base, ref); return; }
    /* relative to base's directory, its query left behind */
    const char *q = strchr(base, '?');
    int blen = q ? (int)(q - base) : (int)strlen(base);
    int dir = blen;
    while (dir > host_len && base[dir - 1] != '/') dir--;
    if (dir <= host_len) snprintf(out, n, "%.*s/%s", host_len, base, ref);
    else snprintf(out, n, "%.*s%s", dir, base, ref);
}

/* the value of NAME= in an attribute list (quoted or not) */
static int attr(const char *line, const char *name, char *out, int n)
{
    int nl = (int)strlen(name);
    for (const char *p = line; (p = strcasestr(p, name)); p += nl) {
        if (p != line && p[-1] != ',' && p[-1] != ':') continue;
        if (p[nl] != '=') continue;
        const char *v = p + nl + 1;
        int k = 0;
        if (*v == '"') {
            v++;
            while (v[k] && v[k] != '"') k++;
        } else {
            while (v[k] && v[k] != ',' && v[k] != '\r' && v[k] != '\n') k++;
        }
        if (k >= n) k = n - 1;
        memcpy(out, v, k);
        out[k] = 0;
        return 1;
    }
    return 0;
}

static int hexval(int c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

int hls_parse(const char *body, const char *base, HlsList *l)
{
    memset(l, 0, sizeof *l);
    while (*body == ' ' || *body == '\r' || *body == '\n' || (unsigned char)*body == 0xEF || (unsigned char)*body == 0xBB ||
           (unsigned char)*body == 0xBF)
        body++;
    if (strncmp(body, "#EXTM3U", 7)) return -1;
    /* variants: the one nearest 128 kbps, sound only before one with pictures; an audio rendition beats a video one */
    long best_score = -1;
    char audio_uri[1024] = "";
    int pending_variant = 0, pending_video = 0;
    long pending_bw = 0;
    float dur = 0;
    int key = 0, have_iv = 0;
    char key_url[1024] = "";
    uint8_t iv[16];
    long seq = 0;
    const char *p = body;
    while (*p) {
        const char *e = strpbrk(p, "\r\n");
        int len = e ? (int)(e - p) : (int)strlen(p);
        char line[2048];
        if (len >= (int)sizeof line) len = sizeof line - 1;
        memcpy(line, p, len);
        line[len] = 0;
        p = e ? e + 1 : p + len;
        while (len && (line[len - 1] == ' ' || line[len - 1] == '\t')) line[--len] = 0;
        if (!len) continue;
        char v[1024], dflt[16];
        if (!strncmp(line, "#EXT-X-STREAM-INF:", 18)) {
            pending_variant = 1;
            pending_bw = attr(line, "BANDWIDTH", v, sizeof v) ? atol(v) : 0;
            pending_video = attr(line, "CODECS", v, sizeof v) && (strstr(v, "avc") || strstr(v, "hvc") || strstr(v, "hev"));
            if (!pending_video && attr(line, "RESOLUTION", v, sizeof v)) pending_video = 1;
            l->master = 1;
        } else if (!strncmp(line, "#EXT-X-MEDIA:", 13)) {
            if (attr(line, "TYPE", v, sizeof v) && !strcasecmp(v, "AUDIO") && attr(line, "URI", v, sizeof v) &&
                (!audio_uri[0] || (attr(line, "DEFAULT", dflt, sizeof dflt) && !strcasecmp(dflt, "YES"))))
                hls_resolve(base, v, audio_uri, sizeof audio_uri);
            l->master = 1;
        } else if (!strncmp(line, "#EXT-X-TARGETDURATION:", 22)) {
            l->target = atoi(line + 22);
        } else if (!strncmp(line, "#EXT-X-MEDIA-SEQUENCE:", 22)) {
            l->media_seq = seq = atol(line + 22);
        } else if (!strncmp(line, "#EXT-X-ENDLIST", 14)) {
            l->endlist = 1;
        } else if (!strncmp(line, "#EXT-X-MAP:", 11)) {
            l->fmp4 = 1;
        } else if (!strncmp(line, "#EXTINF:", 8)) {
            dur = (float)atof(line + 8);
        } else if (!strncmp(line, "#EXT-X-KEY:", 11)) {
            key = 0, have_iv = 0, key_url[0] = 0;
            if (attr(line, "METHOD", v, sizeof v)) {
                if (!strcasecmp(v, "AES-128")) {
                    key = 1;
                    if (attr(line, "URI", v, sizeof v)) hls_resolve(base, v, key_url, sizeof key_url);
                    if (attr(line, "IV", v, sizeof v) && (v[0] == '0') && (v[1] == 'x' || v[1] == 'X') && strlen(v) == 34) {
                        have_iv = 1;
                        for (int i = 0; i < 16; i++) iv[i] = (uint8_t)(hexval(v[2 + i * 2]) << 4 | hexval(v[3 + i * 2]));
                    }
                } else if (strcasecmp(v, "NONE")) {
                    l->bad_key = 1;
                }
            }
        } else if (line[0] == '#') {
            continue;
        } else if (pending_variant) { /* a variant's URI */
            pending_variant = 0;
            long score = 1000000000L - labs(pending_bw - 128000) - (pending_video ? 500000000L : 0);
            if (score > best_score) {
                best_score = score;
                hls_resolve(base, line, l->variant, sizeof l->variant);
            }
        } else if (!l->master) { /* a segment */
            HlsSeg *s;
            if (l->nseg < HLS_MAX_SEGS) s = &l->seg[l->nseg++];
            else { memmove(&l->seg[0], &l->seg[1], sizeof l->seg[0] * (HLS_MAX_SEGS - 1)); s = &l->seg[HLS_MAX_SEGS - 1]; }
            memset(s, 0, sizeof *s);
            hls_resolve(base, line, s->url, sizeof s->url);
            s->seq = seq++;
            s->dur = dur;
            s->key = key;
            snprintf(s->key_url, sizeof s->key_url, "%s", key_url);
            if (have_iv) memcpy(s->iv, iv, 16);
            else for (int i = 0; i < 8; i++) s->iv[15 - i] = (uint8_t)((unsigned long)s->seq >> (8 * i));
            dur = 0;
        }
    }
    if (l->master && best_score >= 0 && best_score < 600000000L && audio_uri[0]) /* only pictures: the audio's own */
        snprintf(l->variant, sizeof l->variant, "%s", audio_uri);
    else if (l->master && !l->variant[0] && audio_uri[0])
        snprintf(l->variant, sizeof l->variant, "%s", audio_uri);
    if (l->target <= 0) l->target = 6;
    return 0;
}

int hls_id3_len(const uint8_t *p, int n)
{
    int len = 0;
    while (n - len >= 10 && !memcmp(p + len, "ID3", 3)) {
        const uint8_t *h = p + len;
        int sz = (h[6] & 0x7f) << 21 | (h[7] & 0x7f) << 14 | (h[8] & 0x7f) << 7 | (h[9] & 0x7f);
        len += 10 + sz + ((h[5] & 0x10) ? 10 : 0);
    }
    return len > n ? n : len;
}

int hls_is_ts(const uint8_t *p, int n)
{
    if (n < 188 || p[0] != 0x47) return 0;
    return n < 376 || p[188] == 0x47;
}

void ts_init(TsDemux *t)
{
    memset(t, 0, sizeof *t);
    t->pmt_pid = t->audio_pid = -1;
}

static void ts_psi(TsDemux *t, int pid, const uint8_t *p, int n)
{
    if (n < 1) return;
    int ptr = p[0];
    p += 1 + ptr, n -= 1 + ptr;
    if (n < 8) return;
    int sec_len = (p[1] & 0x0f) << 8 | p[2];
    int end = 3 + sec_len - 4; /* the CRC left off */
    if (end > n) end = n;
    if (pid == 0 && p[0] == 0x00) {
        for (int i = 8; i + 4 <= end; i += 4) {
            int prog = p[i] << 8 | p[i + 1];
            if (prog) { t->pmt_pid = (p[i + 2] & 0x1f) << 8 | p[i + 3]; break; }
        }
    } else if (pid == t->pmt_pid && p[0] == 0x02 && end > 12) {
        int pil = (p[10] & 0x0f) << 8 | p[11];
        for (int i = 12 + pil; i + 5 <= end;) {
            int type = p[i], epid = (p[i + 1] & 0x1f) << 8 | p[i + 2], esl = (p[i + 3] & 0x0f) << 8 | p[i + 4];
            if (t->audio_pid < 0 && (type == 0x0f || type == 0x03 || type == 0x04)) {
                t->audio_pid = epid;
                t->stream_type = type;
            }
            i += 5 + esl;
        }
    }
}

static int ts_packet(TsDemux *t, const uint8_t *k, int (*out)(void *, const uint8_t *, int), void *ctx)
{
    if (k[0] != 0x47) return 0;
    int pusi = k[1] & 0x40, pid = (k[1] & 0x1f) << 8 | k[2], afc = (k[3] >> 4) & 3;
    if (!(afc & 1)) return 0;
    int off = 4;
    if (afc & 2) off += 1 + k[4];
    if (off >= 188) return 0;
    const uint8_t *p = k + off;
    int n = 188 - off;
    if (pid == 0 || pid == t->pmt_pid) {
        if (pusi) ts_psi(t, pid, p, n);
        return 0;
    }
    if (pid != t->audio_pid) return 0;
    if (pusi) {
        t->in_pes = 0;
        if (n < 9 || p[0] || p[1] || p[2] != 1) return 0;
        int hdr = 9 + p[8];
        t->in_pes = 1;
        if (hdr >= n) { t->skip = hdr - n; return 0; }
        p += hdr, n -= hdr;
        t->skip = 0;
    } else if (!t->in_pes) {
        return 0;
    } else if (t->skip) {
        int s = t->skip < n ? t->skip : n;
        t->skip -= s, p += s, n -= s;
    }
    return n > 0 && out(ctx, p, n) ? -1 : 0;
}

int ts_feed(TsDemux *t, const uint8_t *p, int n, int (*out)(void *ctx, const uint8_t *p, int n), void *ctx)
{
    if (t->ncarry) {
        int need = 188 - t->ncarry, k = need < n ? need : n;
        memcpy(t->carry + t->ncarry, p, k);
        t->ncarry += k, p += k, n -= k;
        if (t->ncarry < 188) return 0;
        t->ncarry = 0;
        if (ts_packet(t, t->carry, out, ctx)) return -1;
    }
    while (n >= 188) {
        if (p[0] != 0x47) { p++, n--; continue; } /* lost sync: find it again */
        if (ts_packet(t, p, out, ctx)) return -1;
        p += 188, n -= 188;
    }
    if (n > 0) memcpy(t->carry, p, n), t->ncarry = n;
    return 0;
}
