/* Minimal blocking HTTP/1.1 client with HTTPS (mbedTLS), redirects,
 * chunked transfer decoding and abortable reads. */
#ifndef NET_H
#define NET_H

#include <stddef.h>

struct TlsSession;

typedef struct {
    int fd;
    struct TlsSession *tls; /* NULL for plain HTTP */
    int chunked;
    long chunk_left;     /* bytes left in current chunk, -1 = need header */
    int eof;
    char buf[8192];      /* read-ahead */
    int buf_len, buf_pos;
    int status;
    char content_type[128];
    int icy_metaint;
    char icy_name[128];
    int icy_br;
    char location[4096];   /* redirects: GitHub's signed download links run to ~1000 characters */
    long content_length;   /* -1 if the server didn't say */
    volatile int *abort_flag; /* optional: read() returns -1 once *abort_flag != abort_value */
    int abort_value;
    int strict;            /* optional, set before http_open: the server must be checked (no CA certificates: no HTTPS) and a
                            * redirect may not leave HTTPS. For the updater, whose download is run; stations go on as they can */
    /* keep-alive (http_open_keep): the connection can serve the next request once its body is read to the end */
    int keep, reusable;
    long body_left;        /* a kept request's body bytes still to come (-1: to the end of the connection) */
} HttpConn;

/* a connection kept open between requests to the same server (HLS: a playlist and its segments), so HTTPS doesn't
 * shake hands for each one. fd -1: none; host, port and secure say whose it is. */
typedef struct {
    int fd;
    struct TlsSession *tls;
    char host[256];
    int port, secure;
} HttpKeep;

/* Load CA certificates (PEM bundle). Call once at startup; safe to skip (HTTPS is then unverified, and a
 * strict connection refuses it). */
int net_init(const char *ca_bundle_path);

/* Open url (follows up to 5 redirects). Returns 0 on success (2xx), -1 on error with err filled. */
int http_open(HttpConn *c, const char *url, int want_icy, char *err, size_t errlen);
/* Read up to n body bytes. Returns >0 bytes, 0 at EOF, -1 on error/abort. Timeouts after 15 s of silence. */
int http_read(HttpConn *c, void *dst, int n);
void http_close(HttpConn *c);
/* http_open through k: the connection k holds if it's to the same server (one fresh try if it was closed meanwhile),
 * else a new one. Finish with http_done, which gives the connection back to k when it can serve another request. */
void http_keep_init(HttpKeep *k);
int http_open_keep(HttpConn *c, HttpKeep *k, const char *url, int want_icy, char *err, size_t errlen);
void http_done(HttpConn *c, HttpKeep *k);
void http_keep_close(HttpKeep *k);
/* The rest of an open connection's body into a malloc'd NUL-terminated buffer (max_bytes at most): its length, or -1
 * (out of memory, or a read error before any byte). *broken: a read error (or an abort) cut it short. */
long http_read_all(HttpConn *c, char **out, long max_bytes, int *broken);
/* Fetch a whole (small) body into a malloc'd NUL-terminated buffer. Returns length or -1. */
long http_fetch(const char *url, char **out, long max_bytes, char *err, size_t errlen);
/* http_fetch on a strict connection (HttpConn.strict). */
long http_fetch_strict(const char *url, char **out, long max_bytes, char *err, size_t errlen);
/* Percent-encode s into dst. */
void url_encode(const char *s, char *dst, size_t n);

#endif
