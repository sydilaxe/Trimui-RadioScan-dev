/* RadioScan's multichannel routing: see route.h */
#include "route.h"
#include <stdio.h>
#include <string.h>

/* 1-2, 1, 2, 3-4, 3, 4, ...: a pair, then its two channels alone */
int rt_input_first(int choice)
{
    if (choice < 0 || choice >= RT_INPUTS) choice = 0;
    int pair = choice / 3, k = choice % 3;
    return pair * 2 + (k == 2);
}
int rt_input_is_mono(int choice) { return choice > 0 && choice < RT_INPUTS && choice % 3 != 0; }
int rt_input_fits(int choice, int in_ch) { return rt_input_first(choice) < in_ch; }
const char *rt_input_name(int choice, char *b, int n)
{
    int c = rt_input_first(choice);
    if (rt_input_is_mono(choice)) snprintf(b, (size_t)n, "%d", c + 1);
    else snprintf(b, (size_t)n, "%d-%d", c + 1, c + 2);
    return b;
}
int rt_input_parse(const char *s)
{
    for (int i = 0; i < RT_INPUTS; i++) {
        char b[8];
        if (!strcmp(s, rt_input_name(i, b, sizeof b))) return i;
    }
    return -1;
}

void rt_build(Route *r, int mc, int in_pair, int out_pair, const int in_choice[2])
{
    memset(r, -1, sizeof *r);
    r->mc = mc != 0;
    r->fallback = !r->mc;
    if (in_pair < 0 || in_pair >= 16) in_pair = 0; /* (brickio's pairs go to 16 on the direct path) */
    if (out_pair < 0 || out_pair >= 16) out_pair = 0;
    if (!r->mc) {
        r->out[RT_MIX][0] = (signed char)(out_pair * 2), r->out[RT_MIX][1] = (signed char)(out_pair * 2 + 1);
        for (int v = 0; v < 2; v++) r->in[v][0] = (signed char)(in_pair * 2), r->in[v][1] = (signed char)(in_pair * 2 + 1);
        return;
    }
    for (int l = 0; l < RT_LANES; l++) r->out[l][0] = (signed char)(l * 2), r->out[l][1] = (signed char)(l * 2 + 1);
    for (int v = 0; v < 2; v++) {
        int c = in_choice ? in_choice[v] : 0, f = rt_input_first(c);
        r->in[v][0] = (signed char)f;
        r->in[v][1] = (signed char)(rt_input_is_mono(c) ? f : f + 1);
    }
}

/* where lane l's left and right go on an interface with och channels (-1: nowhere) */
static void lane_out(const Route *r, int l, int och, int *cl, int *cr)
{
    int a = r->out[l][0], b = r->out[l][1];
    if (l == RT_MIX && r->fallback && b >= och) a = 0, b = 1; /* off: a pair the interface hasn't, 1-2 */
    *cl = a >= 0 && a < och ? a : -1;
    *cr = b >= 0 && b < och ? b : -1;
}

unsigned rt_lanes_live(const Route *r, int out_ch)
{
    unsigned m = 0;
    if (out_ch == 1) return 1u << RT_MIX; /* mono: the mix alone */
    for (int l = 0; l < RT_LANES; l++) {
        int a, b;
        lane_out(r, l, out_ch, &a, &b);
        if (a >= 0 || b >= 0) m |= 1u << l;
    }
    return m;
}

int rt_voice_input(const Route *r, int v, int in_ch, int *l, int *rr)
{
    int a = r->in[v][0], b = r->in[v][1];
    *l = *rr = -1;
    if (in_ch <= 0 || a < 0) return 0;
    if (r->fallback) { /* off: brickio's rule, a pair the interface hasn't is the first one; mono to both sides */
        if (b >= in_ch) a = 0, b = in_ch > 1 ? 1 : 0;
    } else if (a >= in_ch) {
        return 0; /* past the interface's channels: silence */
    } else if (b >= in_ch) {
        b = a; /* a pair with only its first channel there (a mono interface's 1-2): that one to both sides */
    }
    *l = a, *rr = b;
    return 1;
}

static inline float clean(float v) { return v != v ? 0.f : v > 1.f ? 1.f : v < -1.f ? -1.f : v; }

static void pick(const float *in, int ich, int frames, int a, int b, float *dst)
{
    for (int i = 0; i < frames; i++) {
        float x = in[i * ich + a], y = in[i * ich + b];
        dst[i * 2] = x != x ? 0.f : x, dst[i * 2 + 1] = y != y ? 0.f : y;
    }
}

unsigned rt_gather(const Route *r, const float *in, int in_ch, int frames, float *a, float *b, int *same)
{
    int al, ar, bl, br;
    int ha = in ? rt_voice_input(r, 0, in_ch, &al, &ar) : 0, hb = in ? rt_voice_input(r, 1, in_ch, &bl, &br) : 0;
    *same = ha == hb && (!ha || (al == bl && ar == br));
    if (ha) pick(in, in_ch, frames, al, ar, a);
    if (hb && !*same) pick(in, in_ch, frames, bl, br, b);
    return (unsigned)ha | (unsigned)hb << 1;
}

void rt_scatter(const Route *r, const float *mix, const float *const stem[RT_LANES], int frames, float *out, int out_ch)
{
    if (out_ch <= 0) return;
    if (out_ch == 1) { /* mono: the mix, both sides summed, as brickio does it for stereo */
        for (int i = 0; i < frames; i++) out[i] = 0.5f * (clean(mix[i * 2]) + clean(mix[i * 2 + 1]));
        return;
    }
    for (int l = 0; l < RT_LANES; l++) {
        const float *src = l == RT_MIX ? mix : stem ? stem[l] : NULL;
        int a, b;
        lane_out(r, l, out_ch, &a, &b);
        if (!src || (a < 0 && b < 0)) continue;
        for (int i = 0; i < frames; i++) {
            if (a >= 0) out[i * out_ch + a] = clean(src[i * 2]);
            if (b >= 0) out[i * out_ch + b] = clean(src[i * 2 + 1]);
        }
    }
}

void rt_box_init(RouteBox *b, const Route *r)
{
    b->slot[0] = b->slot[1] = *r;
    atomic_store(&b->pub, 0);
    atomic_store(&b->seen, 0);
}

int rt_box_publish(RouteBox *b, const Route *r)
{
    int p = atomic_load_explicit(&b->pub, memory_order_relaxed);
    if (atomic_load_explicit(&b->seen, memory_order_acquire) != p) return 0; /* the other slot may still be read */
    b->slot[!p] = *r;
    atomic_store_explicit(&b->pub, !p, memory_order_release);
    return 1;
}

void rt_box_take(RouteBox *b, Route *r)
{
    int p = atomic_load_explicit(&b->pub, memory_order_acquire);
    *r = b->slot[p];
    atomic_store_explicit(&b->seen, p, memory_order_release);
}
