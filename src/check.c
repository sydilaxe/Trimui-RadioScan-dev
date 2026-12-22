/* check.c: the station check (AUDIO's Check Stations, or L2 + X on RADIO). Every station is tried in the background,
 * three at a time, each through a Stream of its own that nothing plays: one that gets as far as playing is alive
 * (and its format is noted), one that fails or stays silent for 15 s is marked dead (|dead in stations.txt, the DEAD
 * group in the RADIO page's views). A .wav file is alive if it's there; the live feeds aren't tried. The voices play
 * on meanwhile. */
#include "app.h"

#define CHECK_SLOTS 3
#define CHECK_TIMEOUT 15000

static struct {
    Stream *s;
    int idx;                /* the station being tried, -1: free */
    char url[512];          /* its URL, to find it again if the list changed meanwhile */
    Uint32 started;
} slot[CHECK_SLOTS];
static int running, next_idx, checked, dead, total;
static Uint32 finished_at;

int check_running(void) { return running; }

void check_status(char *b, int n)
{
    if (running) snprintf(b, n, "checking %d / %d, %d dead  (A: stop)", checked, total, dead);
    else if (finished_at) snprintf(b, n, "%d checked, %d dead  (A: again)", checked, dead);
    else {
        int d = 0;
        for (int i = 0; i < stations.count; i++) d += stations.items[i].dead;
        if (d) snprintf(b, n, "A: try every station  (%d dead)", d);
        else snprintf(b, n, "A: try every station");
    }
}

static void slot_free(int k)
{
    if (slot[k].s) stream_stop(slot[k].s);
    slot[k].idx = -1;
}

/* a check stream's worker can be stuck in a lookup or a connect for seconds: it is let go in a thread of its own,
 * never waited for on the main thread */
static void *reap(void *s)
{
    stream_destroy(s);
    return NULL;
}

static void stop_all(void)
{
    for (int k = 0; k < CHECK_SLOTS; k++) {
        if (slot[k].s) {
            pthread_t t;
            stream_stop(slot[k].s);
            if (pthread_create(&t, NULL, reap, slot[k].s) == 0) pthread_detach(t); /* else kept: a leak, not a wait */
        }
        slot[k].s = NULL, slot[k].idx = -1;
    }
    running = 0;
}

void check_toggle(void)
{
    if (running) {
        stop_all();
        save_stations();
        toast("station check stopped: %d checked, %d dead", checked, dead);
        return;
    }
    running = 1, next_idx = 0, checked = 0, dead = 0, total = 0, finished_at = 0;
    for (int i = 0; i < stations.count; i++) total += !stream_live_kind(stations.items[i].url);
    for (int k = 0; k < CHECK_SLOTS; k++) slot[k].idx = -1;
    ev("CHECK checking %d stations", total);
    toast("checking %d stations, %d at a time", total, CHECK_SLOTS);
}

/* the verdict on a station: dead or alive (and what it was heard as) */
static void verdict(int k, int alive, int fmt, const char *why)
{
    int i = slot[k].idx;
    if (i >= stations.count || strcmp(stations.items[i].url, slot[k].url)) i = stations_find_url(&stations, slot[k].url);
    checked++;
    if (i >= 0) {
        Station *s = &stations.items[i];
        s->dead = !alive;
        if (alive && fmt && fmt != station_format(s)) s->fmt = fmt;
        if (!alive) ev("CHECK %s is dead: %s", s->name, why);
    }
    dead += !alive;
    slot_free(k);
}

void check_tick(Uint32 now)
{
    if (!running) return;
    int busy = 0;
    for (int k = 0; k < CHECK_SLOTS; k++) {
        if (slot[k].idx < 0) { /* the next station */
            while (next_idx < stations.count && stream_live_kind(stations.items[next_idx].url)) next_idx++;
            if (next_idx >= stations.count) continue;
            int i = next_idx++;
            slot[k].idx = i;
            snprintf(slot[k].url, sizeof slot[k].url, "%s", stations.items[i].url);
            if (stream_is_file(slot[k].url)) {
                char path[1024];
                stream_file_path(slot[k].url, path, sizeof path);
                verdict(k, access(path, R_OK) == 0, SFMT_FILE, "the file isn't there");
                continue;
            }
            if (!slot[k].s) slot[k].s = stream_create(audio_rate);
            if (!slot[k].s) { stop_all(); toast("no memory for the station check"); return; }
            stream_play(slot[k].s, slot[k].url);
            slot[k].started = now;
        }
        busy = 1;
        int stt = stream_state(slot[k].s);
        if (stt == ST_PLAYING) verdict(k, 1, sfmt_from_codec(stream_codec(slot[k].s)), "");
        else if (stt == ST_ERROR) {
            char m[160];
            stream_status(slot[k].s, m, sizeof m);
            verdict(k, 0, 0, m);
        } else if (now - slot[k].started > CHECK_TIMEOUT)
            verdict(k, 0, 0, "no sound in 15 s");
    }
    if (!busy && next_idx >= stations.count) {
        stop_all();
        finished_at = now;
        save_stations();
        ev("CHECK done: %d checked, %d dead", checked, dead);
        toast("%d stations checked: %d dead%s", checked, dead, dead ? " (the DEAD group, L2 + left/right)" : "");
    }
}
