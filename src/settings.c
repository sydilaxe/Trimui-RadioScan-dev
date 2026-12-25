/* settings.c: settings.cfg, stations.txt, tuning the voices and the directory scan's thread. */
#include "app.h"
#include "safefile.h"

/* ================================================================== settings & stations */

/* Settings from an older version only keep their stations: the sound defaults changed. */
#define SETTINGS_VERSION 3
int settings_were_reset;
int live_stations; /* the live feeds have been put in the station list once (a player may take them out) */

/* The settings text is built on the main thread and written by a short-lived background thread, so a slow SD card
 * never holds up the screen, the buttons or (through them) the audio. */
static char save_buf[64 * 1024];
static volatile int save_busy, save_failed;

static void *save_thread(void *arg)
{
    (void)arg;
    SafeFile sf;
    FILE *f = safe_open(&sf, settings_path);
    if (f) fputs(save_buf, f);
    if (!safe_close(&sf, 1)) save_failed = 1; /* (flushed: a power cut leaves the old file or the new one) */
    save_busy = 0;
    return NULL;
}

/* once a frame: a save that failed is said once, and tried again with the next change or on quit */
void settings_watch(void)
{
    if (!save_failed) return;
    save_failed = 0;
    toast("could not save settings.cfg");
}

/* background: write from a short-lived thread; otherwise write now (on quit) */
void write_settings(int background)
{
    if (save_busy) return; /* the previous save is still writing: try again later */
    int n = 0, cap = (int)sizeof save_buf;
    n += snprintf(save_buf + n, cap - n, "version=%d\n", SETTINGS_VERSION);
    for (int i = 0; i < P_COUNT && n < cap; i++) n += snprintf(save_buf + n, cap - n, "%s=%g\n", param_info[i].key, synth_get_param(syn, i));
    for (int o = 0; o < 2 && n < cap; o++) {
        int idx = (int)synth_get_param(syn, P_A_STATION + o * OSC_STRIDE);
        if (idx >= 0 && idx < stations.count) n += snprintf(save_buf + n, cap - n, "%c_url=%s\n", 'a' + o, stations.items[idx].url);
    }
    SqLane own[SEQ_COUNT];
    for (int q = 0; q < SEQ_COUNT; q++) own[q] = *synth_steps(syn, q);
    if (n < cap) n += steps_print(own, save_buf + n, cap - n);
    if (n < cap) n += snprintf(save_buf + n, cap - n, "octave=%d\nrec_stems=%d\nrec_station=%d\nrec_back=%d\nlost_hop=%d\nstick_stay_l=%d\nstick_stay_r=%d\nmore=%u\nrings=%d\npads_locked=%u\n", ui.octave, rec_stems, rec_station, rec_back, ui.lost_hop, stick_stay[0], stick_stay[1], ui.more, ui.rings, pads_locked);
    for (int k = recent_count() - 1; k >= 0 && n < cap; k--) /* oldest first, so loading pushes them back in order */
        n += snprintf(save_buf + n, cap - n, "recent=%s\n", recent_url(k));
    if (n < cap) n += snprintf(save_buf + n, cap - n, "raw=%d\nraw_xf=%g\nraw_fade=%d\n", raw_on, raw_xf, ui.raw_fade);
    if (n < cap) n += snprintf(save_buf + n, cap - n, "in_gain=%d\nin_mode=%d\nin_hum=%d\nin_lowcut=%d\nin_gate=%d\nlive_stations=%d\nfollow1_in=%d\nfollow2_in=%d\n",
                               in_set.gain_db, in_set.mode, in_set.hum, in_set.lowcut, in_set.gate, live_stations,
                               in_set.follow[0], in_set.follow[1]);
    /* where you were: PLAY or EDIT, the page (by name), the ring, and each page's row and column */
    if (n < cap) n += snprintf(save_buf + n, cap - n, "radio_view=%d\n", ui.radio_view);
    if (n < cap) n += snprintf(save_buf + n, cap - n, "screen=%s\ntab=%s\ncell=%d\n", ui.screen == SCR_EDIT ? "edit" : "play",
                               tab_names[ui.tab], ui.cell);
    for (int t = 0; t < TAB_COUNT && n < cap; t++)
        n += snprintf(save_buf + n, cap - n, "pos_%s=%d,%d\n", tab_names[t], t == TAB_RADIO ? ui.radio_sel : ui.sel[t], ui.col[t]);
    ui.dirty_settings = 0;
    save_busy = 1;
    pthread_t t;
    if (background && pthread_create(&t, NULL, save_thread, NULL) == 0) pthread_detach(t);
    else save_thread(NULL);
}

void save_settings(void) /* now, on this thread (on quit): after any save still writing */
{
    stations_flush(0);
    while (save_busy) SDL_Delay(5);
    write_settings(0);
}


int load_settings(void)
{
    FILE *f = fopen(settings_path, "r");
    if (!f) { routing_load(); return -1; }
    char line_[SQ_TEXT + 32];
    SqLane own[SEQ_COUNT] = {0};
    int version = 0;
    while (fgets(line_, sizeof line_, f))
        if (!strncmp(line_, "version=", 8)) version = atoi(line_ + 8);
    rewind(f);
    settings_were_reset = version < SETTINGS_VERSION;
    while (fgets(line_, sizeof line_, f)) {
        char *eq = strchr(line_, '=');
        if (!eq) continue;
        *eq = 0;
        char *v = eq + 1;
        v[strcspn(v, "\r\n")] = 0;
        if (!strcmp(line_, "octave")) { ui.octave = atoi(v); continue; }
        if (!strcmp(line_, "pads_locked")) { pads_locked = (unsigned)atoi(v) & ((1u << PADS) - 1); continue; }
        if (!strcmp(line_, "advanced")) continue; /* BASIC / ALL, up to 1.3 */
        if (!strcmp(line_, "more")) { ui.more = (unsigned)strtoul(v, NULL, 10); continue; }
        if (!strcmp(line_, "rings")) { ui.rings = atoi(v) != 0; continue; }
        if (!strcmp(line_, "rec_stems")) { rec_stems = atoi(v) != 0; continue; }
        if (!strcmp(line_, "rec_station")) { rec_station = atoi(v) != 0; continue; }
        if (!strcmp(line_, "rec_back")) { int k = atoi(v); rec_back = k < 0 ? 0 : k >= REC_BACKS ? REC_BACKS - 1 : k; continue; }
        if (!strcmp(line_, "lost_hop")) { ui.lost_hop = atoi(v) != 0; continue; }
        if (!strcmp(line_, "stick_stay_l") || !strcmp(line_, "stick_stay_r")) { stick_stay[line_[11] == 'r'] = atoi(v) != 0; continue; }
        if (!strcmp(line_, "recent")) { recent_push(v); continue; }
        if (!strcmp(line_, "raw")) { raw_on = atoi(v) != 0; continue; }
        if (!strcmp(line_, "raw_xf")) { float x = (float)atof(v); raw_xf = x < 0 ? 0 : x > 1 ? 1 : x; continue; }
        if (!strcmp(line_, "raw_fade")) { ui.raw_fade = atoi(v); continue; }
        if (!strcmp(line_, "in_gain")) { in_set.gain_db = atoi(v); continue; }
        if (!strcmp(line_, "in_mode")) { in_set.mode = atoi(v); continue; }
        if (!strcmp(line_, "in_hum")) { in_set.hum = atoi(v); continue; }
        if (!strcmp(line_, "in_lowcut")) { in_set.lowcut = atoi(v); continue; }
        if (!strcmp(line_, "in_gate")) { in_set.gate = atoi(v); continue; }
        if (!strcmp(line_, "follow1_in")) { in_set.follow[0] = atoi(v); continue; }
        if (!strcmp(line_, "follow2_in")) { in_set.follow[1] = atoi(v); continue; }
        if (!strcmp(line_, "live_stations")) { live_stations = atoi(v); continue; }
        if (!strcmp(line_, "multichannel")) { lg_mc = atoi(v) != 0; continue; } /* (before routing.txt) */
        if (!strcmp(line_, "screen")) { if (!strcmp(v, "edit")) ui.screen = SCR_EDIT; continue; }
        if (!strcmp(line_, "radio_view")) { int r = atoi(v); if (r >= 0 && r < RV_COUNT) ui.radio_view = r; continue; }
        if (!strcmp(line_, "cell")) { int c = atoi(v); if (c >= 0 && c < SEQ_COUNT) ui.cell = c; continue; }
        if (!strcmp(line_, "tab")) {
            for (int t = 0; t < TAB_COUNT; t++) if (!strcmp(v, tab_names[t])) ui.tab = t;
            if (!strcmp(v, "AUDIO")) ui.tab = TAB_AUDIO; /* SETUP's name up to 1.3 */
            continue;
        }
        if (!strncmp(line_, "pos_", 4)) { /* a row and a column; the pages keep them in range when drawn */
            int r = 0, c = 0;
            if (sscanf(v, "%d,%d", &r, &c) < 1 || r < 0) continue;
            for (int t = 0; t < TAB_COUNT; t++)
                if (!strcmp(line_ + 4, tab_names[t])) {
                    if (t == TAB_RADIO) ui.radio_sel = r;
                    else ui.sel[t] = r, ui.col[t] = c == 1;
                }
            continue;
        }
        if (!strcmp(line_, "in_a") || !strcmp(line_, "in_b")) { lg_in[line_[3] == 'b'] = rt_input_parse(v); continue; }
        if ((line_[0] == 'a' || line_[0] == 'b') && !strcmp(line_ + 1, "_url")) {
            int idx = stations_find_url(&stations, v); /* URL wins over a stale index */
            synth_set_param(syn, P_A_STATION + (line_[0] - 'a') * OSC_STRIDE, (float)idx);
            continue;
        }
        if (settings_were_reset) continue;
        if (steps_read(own, line_, v)) continue;
        for (int i = 0; i < P_COUNT; i++)
            if (!strcmp(param_info[i].key, line_)) synth_set_param(syn, i, (float)atof(v));
    }
    fclose(f);
    for (int q = 0; q < SEQ_COUNT; q++) synth_set_steps(syn, q, &own[q]);
    if (!ui.rings) front_go(FR_VOICES, front_voice()); /* the front page: on a voice, whatever ring it was */
    if (ui.octave < -3 || ui.octave > 3) ui.octave = 0;
    if (ui.raw_fade < 0 || ui.raw_fade >= RAW_FADES) ui.raw_fade = 3;
    in_set.gain_db = in_set.gain_db < -24 ? -24 : in_set.gain_db > 24 ? 24 : in_set.gain_db;
    if (in_set.mode < 0 || in_set.mode >= IN_MODES) in_set.mode = IN_STEREO;
    for (int k = 0; k < FOLLOWERS; k++)
        if (in_set.follow[k] < 0 || in_set.follow[k] >= FIN_COUNT) in_set.follow[k] = FIN_OFF;
    if (in_set.hum < 0 || in_set.hum > 2) in_set.hum = 0;
    if (in_set.lowcut < 0 || in_set.lowcut >= IN_LOWCUTS) in_set.lowcut = 1;
    if (in_set.gate < 0 || in_set.gate >= IN_GATES) in_set.gate = 0;
    routing_load();
    return 0;
}

void save_stations(void)
{
    if (stations_save(&stations, stations_path)) toast("Could not save stations.txt");
}

/* stations.txt saved once the changes stop (a held L2 + down moves a station many places), or on the way out */
static Uint32 stations_due;
void save_stations_soon(void) { stations_due = (SDL_GetTicks() + 1500) | 1; }
void stations_flush(Uint32 now)
{
    if (stations_due && (!now || (int)(now - stations_due) >= 0)) stations_due = 0, save_stations();
}

int station_param(int o) { return (int)synth_get_param(syn, P_A_STATION + o * OSC_STRIDE); }

/* once a frame: a station heard playing keeps what it turned out to be (an AAC station behind an .mp3-looking URL,
 * a URL that says nothing), for the RADIO page's FORMAT groups and stations.txt */
void learn_formats(void)
{
    static char heard[2][512]; /* the station each voice was last heard playing (by URL: the list can move) */
    for (int o = 0; o < 2; o++) {
        int idx = ui.tuned[o];
        if (idx < 0 || idx >= stations.count) { heard[o][0] = 0; continue; }
        Station *s = &stations.items[idx];
        if (stream_state(st[o]) != ST_PLAYING) continue;
        if (strcmp(heard[o], s->url)) { /* a station heard: the RECENT list, and alive after all */
            snprintf(heard[o], sizeof heard[o], "%s", s->url);
            recent_push(s->url);
            if (s->dead) s->dead = 0, save_stations();
        }
        int f = sfmt_from_codec(stream_codec(st[o]));
        if (!f || station_format(s) == f) continue;
        s->fmt = f;
        save_stations();
    }
}

/* the station indexes held outside the list (each voice's station, the one tuned, a hop, a pending change), after
 * the list changed: map(x, a, b) says where station x is now, -1 gone. A voice whose station went is let go. */
static int map_swap(int x, int a, int b) { return x == a ? b : x == b ? a : x; }
static int map_drop(int x, int a, int b) { (void)b; return x == a ? -1 : x > a ? x - 1 : x; }
static void stations_remap(int (*map)(int, int, int), int a, int b)
{
    for (int o = 0; o < 2; o++) {
        int cur = station_param(o), now = cur >= 0 ? map(cur, a, b) : cur;
        if (ui.tuned[o] >= 0) ui.tuned[o] = map(ui.tuned[o], a, b);
        if (hop_to[o] >= 0) hop_to[o] = map(hop_to[o], a, b);
        if (ui.pending_station[o] >= 0 && (ui.pending_station[o] = map(ui.pending_station[o], a, b)) < 0)
            ui.pending_station[o] = -2; /* its station went: nothing pending */
        if (cur >= 0 && now < 0) tune_now(o, -1);
        else synth_set_param(syn, P_A_STATION + o * OSC_STRIDE, (float)now);
    }
    ui.dirty_settings = 1;
}

/* the stations' order: idx moved one place up (d -1) or down (+1), everything that points at a station kept on it */
int move_station(int idx, int d)
{
    int j = idx + d;
    if (idx < 0 || idx >= stations.count || j < 0 || j >= stations.count) return idx;
    scan_cancel(0);
    scan_cancel(1);
    stations_swap(&stations, idx, j);
    stations_remap(map_swap, idx, j);
    save_stations_soon();
    return j;
}

/* stop a radio-scan switch in progress (a station chosen by hand wins) */
void scan_cancel(int o)
{
    if (!xf_state[o]) return;
    audio_lock();
    xf_state[o] = 0;
    audio_unlock();
    stream_stop(st_next[o]);
}

void tune_now(int o, int idx)
{
    scan_cancel(o);
    hop_to[o] = -1;
    synth_set_param(syn, P_A_STATION + o * OSC_STRIDE, (float)idx);
    ui.pending_station[o] = -2;
    ui.tuned[o] = idx;
    if (idx >= 0 && idx < stations.count) stream_play(st[o], stations.items[idx].url);
    else stream_stop(st[o]);
    ui.dirty_settings = 1;
}

void tune_later(int o, int idx)
{
    synth_set_param(syn, P_A_STATION + o * OSC_STRIDE, (float)idx);
    ui.pending_station[o] = idx;
    ui.pending_at[o] = SDL_GetTicks() + 700; /* debounce while scrolling */
}

/* The pool radio scan, the left stick and a hop move among: every station, or (MOD's Scan Among) the favourites,
 * when there are any. pool_size stations, the k-th of them pool_station(k); pool_pos: where a station sits in the
 * pool (a station outside it: the pool's next one after it) */
static int pool_favs(void)
{
    if ((int)synth_get_param(syn, P_SCAN_POOL) != POOL_FAVS) return 0;
    for (int i = 0; i < stations.count; i++)
        if (stations.items[i].fav) return 1;
    return 0;
}
int pool_size(void)
{
    if (!pool_favs()) return stations.count;
    int m = 0;
    for (int i = 0; i < stations.count; i++) m += stations.items[i].fav;
    return m;
}
int pool_station(int k)
{
    if (!pool_favs()) return k;
    for (int i = 0; i < stations.count; i++)
        if (stations.items[i].fav && k-- == 0) return i;
    return -1;
}
int pool_pos(int idx)
{
    if (!pool_favs()) return idx;
    int k = 0;
    for (int i = 0; i < stations.count; i++) {
        if (i >= idx && stations.items[i].fav) return k;
        k += stations.items[i].fav;
    }
    return 0;
}

/* another station for a voice from the pool: random, or the next one */
int pool_next(int o, int random)
{
    int m = pool_size(), cur = station_param(o);
    if (m == 0) return -1;
    if (random && m > 1) {
        int i;
        do { i = pool_station(rand() % m); } while (i == cur);
        return i;
    }
    int k = pool_pos(cur);
    return pool_station(cur >= 0 && pool_station(k) == cur ? (k + 1) % m : k % m);
}

/* a station by hand (the RADIO page, a hop, a scene): at once, or with Station Hop set and the rhythm running, crossfaded
 * in on the next beat or bar line once it plays (radio_scan and read_voice) */
int hop_steps(void)
{
    static const int q[HOPS] = {0, 4, 16, 32};
    int h = (int)synth_get_param(syn, P_HOP);
    return h > 0 && h < HOPS ? q[h] : 0;
}
void hop_request(int o, int idx)
{
    if (idx < 0 || idx >= stations.count || !hop_steps() || !synth_running(syn) || raw_on || station_param(o) < 0 ||
        stations.count < 2) {
        tune_now(o, idx);
        return;
    }
    if (idx == ui.tuned[o] && !xf_state[o]) { /* already there */
        hop_to[o] = -1;
        synth_set_param(syn, P_A_STATION + o * OSC_STRIDE, (float)idx);
        return;
    }
    if (hop_to[o] != idx) scan_cancel(o);
    hop_to[o] = idx;
    ui.pending_station[o] = -2;
}

int first_of_kind(int cat, int fallback)
{
    for (int i = 0; i < stations.count; i++)
        if (stations.items[i].cat == cat) return i;
    return fallback < stations.count ? fallback : -1;
}

void delete_station(int idx)
{
    scan_cancel(0);
    scan_cancel(1);
    stations_remove(&stations, idx);
    stations_remap(map_drop, idx, 0);
    for (int o = 0; o < 2; o++)
        if (ui.tuned[o] != station_param(o)) tune_now(o, station_param(o)); /* was scanning elsewhere: home */
    save_stations();
}

/* ================================================================== directory scan thread */

static int scan_kind;
static char scan_query[256];
StationList scan_tmp;
char scan_err[200];
volatile int scan_done, scan_rc;

static void *scan_thread(void *arg)
{
    (void)arg;
    scan_rc = directory_search(scan_kind, scan_query, &scan_tmp, scan_err, sizeof scan_err);
    scan_done = 1;
    return NULL;
}

void start_scan(int kind, const char *query, int cat)
{
    if (ui.scan_busy) return;
    scan_kind = kind;
    ui.scan_cat = cat;
    snprintf(scan_query, sizeof scan_query, "%s", query ? query : "");
    if (kind == 2) snprintf(ui.scan_title, sizeof ui.scan_title, "random stations");
    else snprintf(ui.scan_title, sizeof ui.scan_title, "%s: %s", kind == 0 ? "genre" : "search", scan_query);
    scan_done = 0;
    ui.scan_busy = 1;
    ui.scan_results.count = 0;
    pthread_t t;
    if (pthread_create(&t, NULL, scan_thread, NULL) == 0) pthread_detach(t);
    else ui.scan_busy = 0;
}

