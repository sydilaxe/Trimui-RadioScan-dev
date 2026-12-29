/* RadioScan's multichannel routing: see route.h */
#include "route.h"
#include <stdio.h>
#include <string.h>

const UarLaneInfo rt_lane_info[RT_LANES] = {{"VOICE A", UAR_LANE_INPUT}, {"VOICE B", UAR_LANE_INPUT}, {"MORPH", 0}};

static void p_off(UarRouting *r, int n)
{
    for (int l = 0; l < n && l < RT_LANES; l++) r->l[l].out = UAR_OUT_MAIN, r->l[l].keep = 1;
    r->l[RT_A].in = r->l[RT_B].in = UAR_IN_MAIN, r->l[RT_X].in = UAR_IN_OFF;
    r->l[RT_A].mono = r->l[RT_B].mono = 0;
}
static void p_stems(UarRouting *r, int n)
{
    for (int l = 0; l < n && l < RT_LANES; l++) r->l[l].out = (unsigned char)(UAR_OUT_PAIR + 1 + l), r->l[l].keep = 1;
}
/* two stereo interfaces (brickio's OUTPUT 2), or one with four channels: voice B alone on 3-4, the rest the mix on 1-2 */
static void p_two_outs(UarRouting *r, int n)
{
    for (int l = 0; l < n && l < RT_LANES; l++) r->l[l].out = UAR_OUT_MAIN, r->l[l].keep = 1;
    r->l[RT_B].out = UAR_OUT_PAIR + 1, r->l[RT_B].keep = 0;
}
const UarPreset rt_preset[RT_PRESETS] = {{"OFF", p_off}, {"STEMS", p_stems}, {"TWO OUTS", p_two_outs}};

void rt_default(UarRouting *r)
{
    memset(r, 0, sizeof *r);
    p_off(r, RT_LANES);
}

int rt_input_parse(const char *s)
{
    int a, b;
    if (sscanf(s, "%d-%d", &a, &b) == 2) return a >= 1 && a <= 7 && a % 2 == 1 && b == a + 1 ? UAR_IN_PAIR + (a - 1) / 2 : -1;
    if (sscanf(s, "%d", &a) == 1) return a >= 1 && a <= 8 ? UAR_IN_CH + a - 1 : -1;
    return -1;
}

void rt_legacy(UarRouting *r, int mc, const int in[2])
{
    rt_default(r);
    if (!mc) return;
    p_stems(r, RT_LANES);
    for (int v = 0; v < 2; v++)
        if (in[v] >= 0) r->l[v].in = (unsigned char)in[v];
}

static inline float clean(float v) { return v != v ? 0.f : v > 1.f ? 1.f : v < -1.f ? -1.f : v; }

unsigned rt_gather(const UarPlan *p, const float *in, int in_ch, int frames, float *a, float *b, int *same)
{
    const UarLanePlan *A = &p->l[RT_A], *B = &p->l[RT_B];
    int ha = in && A->src == UAR_SRC_CH, hb = in && B->src == UAR_SRC_CH;
    *same = ha == hb && (!ha || (A->in_c == B->in_c && A->in_n == B->in_n));
    if (ha) ha = uar_take(in, in_ch, A->in_c, A->in_n, a, frames);
    if (hb && !*same) hb = uar_take(in, in_ch, B->in_c, B->in_n, b, frames);
    float *bufs[2] = {ha ? a : NULL, hb && !*same ? b : NULL};
    for (int k = 0; k < 2; k++)
        if (bufs[k])
            for (int i = 0; i < 2 * frames; i++)
                if (bufs[k][i] != bufs[k][i]) bufs[k][i] = 0.f; /* a NaN in: silence, not a stuck filter */
    return (unsigned)ha | (unsigned)hb << 1;
}

unsigned rt_lanes_live(const UarPlan *p)
{
    unsigned m = 0;
    for (int l = 0; l < RT_LANES; l++)
        if (p->l[l].own_n) m |= 1u << l;
    return m;
}

unsigned rt_lanes_leave(const UarPlan *p)
{
    unsigned m = 0;
    for (int l = 0; l < RT_LANES; l++)
        if (p->l[l].own_n && !p->l[l].to_mix) m |= 1u << l;
    return m;
}

void rt_scatter(const UarPlan *p, const float *mix, const float *const stem[RT_LANES], int frames, float *out, int out_ch)
{
    if (out_ch <= 0) return;
    uar_put_main(p, out, out_ch, mix, frames);
    for (int l = 0; l < RT_LANES; l++)
        if (stem && stem[l]) uar_put_lane(p, l, out, out_ch, stem[l], frames);
    for (int i = 0; i < frames * out_ch; i++) out[i] = clean(out[i]);
}
