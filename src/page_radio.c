/* page_radio.c: the RADIO page, the station list. It can be shown AS LISTED (stations.txt's order), BY KIND (voice,
 * music, sound, other), BY FORMAT (MP3, AAC, OGG, HLS, not heard yet, .wav files, live feeds) or RECENT (the last ten
 * heard), under a heading for each group; the stations the last check found dead are in a DEAD group of their own at
 * the end of BY KIND and BY FORMAT. Left / right jump from group to group, L2 + left / right changes the view. The
 * groups are only a way of showing the list: a station keeps its place in stations.txt, so the voices' stations,
 * scenes and radio scan don't move when the view does. L2 + up / down moves a station in the list itself (AS
 * LISTED), and L2 + Y finds one by name. */
#include "app.h"

#define RADIO_ROWS 12 /* lines on screen */
#define RADIO_Y 84    /* the first line's top */
#define MAX_GROUPS 12

const char *const radio_view_names[RV_COUNT] = {"AS LISTED", "BY KIND", "BY FORMAT", "RECENT"};

/* ------------------------------------------------------------------ RECENT */
static char recent[RECENT_MAX][512];
static int recent_at[RECENT_MAX]; /* where each was in the list last time (a hint: see stations_find_url_hint) */
static int nrecent;

void recent_push(const char *url)
{
    if (!url || !url[0]) return;
    int k = 0;
    while (k < nrecent && strcmp(recent[k], url)) k++;
    if (k == nrecent) k = nrecent < RECENT_MAX ? nrecent++ : RECENT_MAX - 1; /* new: the oldest goes */
    for (; k > 0; k--) memcpy(recent[k], recent[k - 1], sizeof recent[0]), recent_at[k] = recent_at[k - 1];
    snprintf(recent[0], sizeof recent[0], "%s", url);
    recent_at[0] = -1;
    ui.dirty_settings = 1;
}
int recent_count(void) { return nrecent; }
const char *recent_url(int k) { return k >= 0 && k < nrecent ? recent[k] : ""; }

static const int kind_order[] = {CAT_VOICE, CAT_MUSIC, CAT_SOUND, CAT_ANY};
static const char *const kind_names[] = {"", "VOICE", "MUSIC", "SOUND"}; /* CAT_ANY: "OTHER" */
static const int fmt_order[] = {SFMT_MP3, SFMT_AAC, SFMT_OGG, SFMT_HLS, SFMT_UNKNOWN, SFMT_FILE, SFMT_LIVE};
static const char *const fmt_names[SFMT_COUNT] = {"NOT HEARD YET", "MP3", "AAC", "OGG", "FILES", "LIVE", "HLS"};

typedef struct {
    int n, row[MAX_STATIONS + MAX_GROUPS]; /* a station's index, or -1 - g: group g's heading */
    int ng, gstart[MAX_GROUPS], gcount[MAX_GROUPS];
    const char *gname[MAX_GROUPS];
    Uint32 gcol[MAX_GROUPS];
} RadioView;

#define KEY_DEAD 99

static int group_key(const Station *s)
{
    if (s->dead) return KEY_DEAD;
    return ui.radio_view == RV_KIND ? s->cat : station_format(s);
}

static void add_group(RadioView *v, const char *name, Uint32 col)
{
    int g = v->ng++;
    v->gstart[g] = v->n;
    v->gname[g] = name;
    v->gcol[g] = col;
    v->row[v->n++] = -1 - g;
}

static void build_view(RadioView *v)
{
    memset(v, 0, sizeof *v);
    if (ui.radio_view == RV_LIST) {
        for (int i = 0; i < stations.count; i++) v->row[v->n++] = i;
        return;
    }
    if (ui.radio_view == RV_RECENT) {
        for (int k = 0; k < nrecent; k++) {
            int i = stations_find_url_hint(&stations, recent[k], &recent_at[k]);
            if (i < 0) continue;
            if (!v->ng) add_group(v, "RECENT", C_LEAF);
            v->row[v->n++] = i;
            v->gcount[0]++;
        }
        return;
    }
    int kinds = ui.radio_view == RV_KIND;
    const int *order = kinds ? kind_order : fmt_order;
    int norder = kinds ? (int)(sizeof kind_order / sizeof kind_order[0]) : (int)(sizeof fmt_order / sizeof fmt_order[0]);
    for (int k = 0; k <= norder; k++) { /* then the dead, whatever they are */
        int key = k < norder ? order[k] : KEY_DEAD, first = 1;
        for (int i = 0; i < stations.count; i++) {
            if (group_key(&stations.items[i]) != key) continue;
            if (first) {
                if (key == KEY_DEAD) add_group(v, "DEAD", C_RUST);
                else if (kinds) add_group(v, key == CAT_ANY ? "OTHER" : kind_names[key], cat_col(key));
                else add_group(v, fmt_names[key], key == SFMT_UNKNOWN ? C_DIM : ring_cols[(k + 1) % 5]);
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
    static const char *const how[RV_COUNT] = {"as listed", "by kind", "by format", "heard lately"};
    toast("stations %s", how[ui.radio_view]);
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
    if ((b == B_UP || b == B_DOWN) && ui.held[B_L2]) { /* L2 + up / down: the station up or down the list itself */
        pn_use(&ui.nav, PN_L2);
        if (ui.radio_view != RV_LIST) { toast("stations move AS LISTED (L2 + left / right)"); return; }
        ui.radio_sel = move_station(ui.radio_sel, b == B_UP ? -1 : 1);
        return;
    }
    RadioView v;
    build_view(&v);
    if (!v.n) return; /* RECENT, before anything's been heard */
    int r = row_of(&v, ui.radio_sel);
    if (r < 0) { /* not in this view (RECENT): its first */
        for (r = 0; r < v.n && v.row[r] < 0; r++) {}
        ui.radio_sel = v.row[r];
        if (b == B_UP || b == B_DOWN) return;
    }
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

/* ------------------------------------------------------------------ find (L2 + Y): the keyboard, the selection
 * jumping to the first station with the text in its name as it's typed, from the one after where it was (so the
 * same text again, START at once, finds the next) */
static int find_from;
static char find_last[64];

void radio_find_open(void)
{
    find_from = stations.count ? (ui.radio_sel + 1) % stations.count : 0;
    open_keyboard(KB_FIND, find_last);
}

void radio_find_key(void)
{
    snprintf(find_last, sizeof find_last, "%s", ui.kb_text);
    if (!ui.kb_text[0] || !stations.count) return;
    for (int k = 0; k < stations.count; k++) {
        int i = (find_from + k) % stations.count;
        if (strcasestr(stations.items[i].name, ui.kb_text)) {
            ui.radio_sel = i;
            RadioView v;
            build_view(&v);
            if (row_of(&v, i) < 0) ui.radio_view = RV_LIST, ui.radio_scroll = 0; /* not in this view: the whole list */
            return;
        }
    }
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
    if (check_running()) {
        check_status(b, sizeof b);
        text_right(624, 38, b, C_AMBER, 0);
    } else
        text_right(624, 38, "A/B voice  Y add  X del  L2 kind  R2 scan", C_PANEL2, 0);
    if (stations.count == 0) { text_center(320, 180, "no stations yet - Y adds a URL, R2 scans the directory", C_DIM, 0); return; }
    if (ui.radio_sel >= stations.count) ui.radio_sel = stations.count - 1;
    if (ui.radio_sel < 0) ui.radio_sel = 0;
    RadioView v;
    build_view(&v);
    int sel_row = row_of(&v, ui.radio_sel);
    int cur = group_of_row(&v, sel_row);

    /* the view, and its groups: the one the cursor is in lit */
    int x = 24 + text(24, 60, radio_view_names[ui.radio_view], C_AMBER, 0) + 16;
    if (ui.radio_view == RV_LIST) text(x, 60, "</> a page  L2+</> views  L2+^v move", C_PANEL2, 0);
    if (!v.n) { text_center(320, 180, "nothing heard yet: the stations the voices play come here", C_DIM, 0); return; }
    for (int g = 0; g < v.ng; g++) {
        snprintf(b, sizeof b, "%s %d", v.gname[g], v.gcount[g]);
        int w = (int)strlen(b) * FONT_W;
        if (x + w > 624) break;
        if (g == cur) fill(x - 4, 58, w + 8, 20, C_SEL);
        x += text(x, 60, b, g == cur ? C_TEXT : C_DIM, 0) + 14;
    }

    /* scrolling: the selected line in view, and a group's heading over its first station */
    if (sel_row >= 0) {
        int want = sel_row > 0 && v.row[sel_row - 1] < 0 ? sel_row - 1 : sel_row;
        if (want < ui.radio_scroll) ui.radio_scroll = want;
        if (sel_row >= ui.radio_scroll + RADIO_ROWS) ui.radio_scroll = sel_row - RADIO_ROWS + 1;
    }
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
        if (s->dead) text(496, y, "DEAD", C_RUST, 0);
        else if (f != SFMT_UNKNOWN && ui.radio_view != RV_FORMAT) text(496, y, sfmt_names[f], C_PANEL2, 0);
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
        snprintf(b, sizeof b, "%s %s%s  %s", category_names[s->cat], f ? sfmt_names[f] : "", s->dead ? " DEAD" : "", s->url);
        text(24, 356, b, C_PANEL2, 60);
    }
}
