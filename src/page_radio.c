/* page_radio.c: the RADIO page, the station list. It can be shown AS LISTED (stations.txt's order), BY KIND (voice,
 * music, sound, other) or BY FORMAT (MP3, AAC, OGG, not heard yet, .wav files, live feeds), under a heading for each
 * group. Left / right jump from group to group, L2 + left / right changes the view. The groups are only a way of
 * showing the list: a station keeps its place in stations.txt, so the voices' stations, scenes and radio scan don't
 * move when the view does. */
#include "app.h"

#define RADIO_ROWS 12 /* lines on screen */
#define RADIO_Y 84    /* the first line's top */
#define MAX_GROUPS 8

const char *const radio_view_names[RV_COUNT] = {"AS LISTED", "BY KIND", "BY FORMAT"};

static const int kind_order[] = {CAT_VOICE, CAT_MUSIC, CAT_SOUND, CAT_ANY};
static const char *const kind_names[] = {"", "VOICE", "MUSIC", "SOUND"}; /* CAT_ANY: "OTHER" */
static const int fmt_order[] = {SFMT_MP3, SFMT_AAC, SFMT_OGG, SFMT_UNKNOWN, SFMT_FILE, SFMT_LIVE};
static const char *const fmt_names[SFMT_COUNT] = {"NOT HEARD YET", "MP3", "AAC", "OGG", "FILES", "LIVE"};

typedef struct {
    int n, row[MAX_STATIONS + MAX_GROUPS]; /* a station's index, or -1 - g: group g's heading */
    int ng, gstart[MAX_GROUPS], gcount[MAX_GROUPS];
    const char *gname[MAX_GROUPS];
    Uint32 gcol[MAX_GROUPS];
} RadioView;

static int group_key(const Station *s)
{
    return ui.radio_view == RV_KIND ? s->cat : station_format(s);
}

static void build_view(RadioView *v)
{
    memset(v, 0, sizeof *v);
    if (ui.radio_view == RV_LIST) {
        for (int i = 0; i < stations.count; i++) v->row[v->n++] = i;
        return;
    }
    int kinds = ui.radio_view == RV_KIND;
    const int *order = kinds ? kind_order : fmt_order;
    int norder = kinds ? 4 : 6;
    for (int k = 0; k < norder; k++) {
        int key = order[k], first = 1;
        for (int i = 0; i < stations.count; i++) {
            if (group_key(&stations.items[i]) != key) continue;
            if (first) {
                int g = v->ng++;
                v->gstart[g] = v->n;
                v->gname[g] = kinds ? (key == CAT_ANY ? "OTHER" : kind_names[key]) : fmt_names[key];
                v->gcol[g] = kinds ? cat_col(key) : key == SFMT_UNKNOWN ? C_DIM : ring_cols[(k + 1) % 5];
                v->row[v->n++] = -1 - g;
                first = 0;
            }
            v->row[v->n++] = i;
            v->gcount[v->ng - 1]++;
        }
    }
}

static int row_of(const RadioView *v, int station)
{
    for (int r = 0; r < v->n; r++)
        if (v->row[r] == station) return r;
    return -1;
}

static int group_of_row(const RadioView *v, int r)
{
    int g = -1;
    for (int k = 0; k < v->ng; k++)
        if (v->gstart[k] <= r) g = k;
    return g;
}

/* the station a group starts with */
static int group_first(const RadioView *v, int g) { return v->row[v->gstart[g] + 1]; }

void radio_set_view(int view)
{
    ui.radio_view = (view % RV_COUNT + RV_COUNT) % RV_COUNT;
    ui.radio_scroll = 0;
    ui.dirty_settings = 1;
    toast("stations %s", ui.radio_view == RV_LIST ? "as listed" : ui.radio_view == RV_KIND ? "by kind" : "by format");
}

/* d-pad on the RADIO page: up / down a station, left / right a group (AS LISTED: a page), L2 + left / right the view */
void radio_nav(int b)
{
    int n = stations.count;
    ui.confirm_delete = 0;
    if ((b == B_LEFT || b == B_RIGHT) && ui.held[B_L2]) {
        pn_use(&ui.nav, PN_L2); /* not a tap of L2 (that changes the station's kind) */
        radio_set_view(ui.radio_view + (b == B_RIGHT ? 1 : -1));
        return;
    }
    if (!n) return;
    RadioView v;
    build_view(&v);
    int r = row_of(&v, ui.radio_sel);
    if (r < 0) r = 0;
    if (b == B_UP || b == B_DOWN) { /* the next station, past the headings, round from one end to the other */
        int d = b == B_UP ? -1 : 1;
        for (int k = 0; k < v.n; k++) {
            r = (r + d + v.n) % v.n;
            if (v.row[r] >= 0) break;
        }
        ui.radio_sel = v.row[r];
        return;
    }
    if (b != B_LEFT && b != B_RIGHT) return;
    if (!v.ng) { /* AS LISTED: a page at a time */
        int s = ui.radio_sel + (b == B_LEFT ? -RADIO_ROWS : RADIO_ROWS);
        ui.radio_sel = s < 0 ? 0 : s >= n ? n - 1 : s;
        return;
    }
    int g = group_of_row(&v, r);
    g = (g + (b == B_RIGHT ? 1 : -1) + v.ng) % v.ng;
    ui.radio_sel = group_first(&v, g);
    ui.radio_scroll = v.gstart[g]; /* the group's heading at the top */
    char t[64];
    snprintf(t, sizeof t, "%s: %d station%s", v.gname[g], v.gcount[g], v.gcount[g] == 1 ? "" : "s");
    toast("%s", t);
}

/* a tap of L2: the selected station's kind, round VOICE, MUSIC, SOUND, none */
void radio_kind_cycle(void)
{
    if (!stations.count) return;
    Station *s = &stations.items[ui.radio_sel];
    s->cat = (s->cat + 1) % 4;
    save_stations();
    toast("%s is %s", s->name, s->cat ? category_names[s->cat] : "uncategorised");
}

/* for the tests: what's on line `r` of the view (a station's index, -1 - g for a heading) and how many lines */
int radio_view_row(int r)
{
    RadioView v;
    build_view(&v);
    return r >= 0 && r < v.n ? v.row[r] : -999;
}
int radio_view_groups(void)
{
    RadioView v;
    build_view(&v);
    return v.ng;
}

void draw_radio_page(void)
{
    char b[160];
    snprintf(b, sizeof b, "%d stations", stations.count);
    text(24, 38, b, C_DIM, 0);
    text_right(624, 38, "A/B to voice  Y add  X del  L2 kind  R2 scan", C_PANEL2, 0);
    if (stations.count == 0) { text_center(320, 180, "no stations yet - Y adds a URL, R2 scans the directory", C_DIM, 0); return; }
    if (ui.radio_sel >= stations.count) ui.radio_sel = stations.count - 1;
    if (ui.radio_sel < 0) ui.radio_sel = 0;
    RadioView v;
    build_view(&v);
    int sel_row = row_of(&v, ui.radio_sel);
    int cur = group_of_row(&v, sel_row);

    /* the view, and its groups: the one the cursor is in lit */
    int x = 24 + text(24, 60, radio_view_names[ui.radio_view], C_AMBER, 0) + 16;
    if (!v.ng) text(x, 60, "</> a page   L2+</> by kind, by format", C_PANEL2, 0);
    for (int g = 0; g < v.ng; g++) {
        snprintf(b, sizeof b, "%s %d", v.gname[g], v.gcount[g]);
        int w = (int)strlen(b) * FONT_W;
        if (x + w > 624) break;
        if (g == cur) fill(x - 4, 58, w + 8, 20, C_SEL);
        x += text(x, 60, b, g == cur ? C_TEXT : C_DIM, 0) + 14;
    }

    /* scrolling: the selected line in view, and a group's heading over its first station */
    int want = sel_row > 0 && v.row[sel_row - 1] < 0 ? sel_row - 1 : sel_row;
    if (want < ui.radio_scroll) ui.radio_scroll = want;
    if (sel_row >= ui.radio_scroll + RADIO_ROWS) ui.radio_scroll = sel_row - RADIO_ROWS + 1;
    if (ui.radio_scroll > v.n - RADIO_ROWS) ui.radio_scroll = v.n - RADIO_ROWS;
    if (ui.radio_scroll < 0) ui.radio_scroll = 0;
    for (int k = 0; k < RADIO_ROWS && ui.radio_scroll + k < v.n; k++) {
        int r = ui.radio_scroll + k, y = RADIO_Y + k * 22, i = v.row[r];
        if (i < 0) { /* a group's heading */
            int g = -1 - i;
            snprintf(b, sizeof b, "%s", v.gname[g]);
            int e = 24 + text(24, y + 2, b, v.gcol[g], 0);
            fill(e + 8, y + 10, 600 - e, 1, C_PANEL2);
            continue;
        }
        Station *s = &stations.items[i];
        if (i == ui.radio_sel) fill(8, y - 2, 624, 22, ui.confirm_delete ? RGB(80, 34, 24) : C_SEL);
        disc(24, y + 8, 5, cat_col(s->cat));
        text(40, y, s->name, i == ui.radio_sel ? C_TEXT : C_DIM, 44);
        int f = station_format(s);
        if (f != SFMT_UNKNOWN && ui.radio_view != RV_FORMAT) text(496, y, sfmt_names[f], C_PANEL2, 0);
        if (s->fav) text(556, y, "*", C_AMBER, 0); /* a favourite (SELECT) */
        for (int o = 0; o < 2; o++)
            if (station_param(o) == i) {
                disc(584 + o * 26, y + 8, 9, osc_col(o));
                text(580 + o * 26, y, o ? "B" : "A", C_BG, 0);
            }
    }
    if (v.n > RADIO_ROWS) { /* where the screen is in a long list */
        int h = RADIO_ROWS * 22, top = RADIO_Y - 2;
        int bh = h * RADIO_ROWS / v.n, by = top + (h - bh) * ui.radio_scroll / (v.n - RADIO_ROWS);
        fill(633, top, 2, h, C_PANEL);
        fill(633, by, 2, bh < 8 ? 8 : bh, C_DIM);
    }
    Station *s = &stations.items[ui.radio_sel];
    if (ui.confirm_delete) text(24, 356, "press X again to let this station go", C_RUST, 0);
    else {
        int f = station_format(s);
        snprintf(b, sizeof b, "%s %s  %s", category_names[s->cat], f ? sfmt_names[f] : "", s->url);
        text(24, 356, b, C_PANEL2, 60);
    }
}
