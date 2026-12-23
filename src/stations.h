/* Station list (stations.txt: "Name|URL|category|fav|format|dead" per line, all but the first two optional; fav, the
 * format (mp3, aac, ogg, hls) and dead are words after the category, in any order; a URL can also be a local file:// .wav) and the online directory scanner
 * (radio-browser.info, a free community database of internet radio stations). */
#ifndef STATIONS_H
#define STATIONS_H

#define MAX_STATIONS 512

typedef struct {
    char name[96];
    char url[512];
    char info[64]; /* genre / bitrate / country, shown in scan results */
    int cat;       /* CAT_ANY / CAT_VOICE / CAT_MUSIC / CAT_SOUND (see dsp.h) */
    int fav;       /* a favourite: "Name|URL|category|fav" (radio scan can keep to them) */
    int fmt;       /* SFMT_*: what it was heard to be (or the directory said), 0 if not known; see station_format */
    int dead;      /* the last station check found it silent: "|dead" (the next check that hears it clears it) */
    unsigned wont_until; /* not kept: it failed to play just now, so it isn't tried again until then (ms ticks) */
} Station;

/* a station's format, for the RADIO page's groups: a stream's codec, a file, or a live feed */
enum { SFMT_UNKNOWN, SFMT_MP3, SFMT_AAC, SFMT_OGG, SFMT_FILE, SFMT_LIVE, SFMT_HLS, SFMT_COUNT };
extern const char *const sfmt_names[SFMT_COUNT]; /* "?", "MP3", "AAC", "OGG", "WAV", "LIVE", "HLS" */
int station_format(const Station *s);        /* s->fmt if known, else what the URL says (station_url_format) */
int station_url_format(const char *url);     /* file://, input://, link://, or a codec named in the URL; else 0 */
int sfmt_from_codec(const char *codec);      /* a decoder's or the directory's codec name ("HE-AAC", "OPUS"...) */

typedef struct {
    Station items[MAX_STATIONS];
    int count;
} StationList;

int stations_load(StationList *l, const char *path);   /* returns count, -1 if file missing */
/* swap stations i and j (moving one up or down the list) */
void stations_swap(StationList *l, int i, int j);
int stations_save(const StationList *l, const char *path);
int stations_add(StationList *l, const char *name, const char *url, int cat); /* index, or -1 */
int category_from_text(const char *s);     /* "voice"/"music"/"sound" (or genre tags) -> CAT_* */
void stations_remove(StationList *l, int idx);
int stations_find_url(const StationList *l, const char *url);
/* the same, first trying *hint (where it was found last time) and keeping where it's found there: one compare while
 * the list stays as it is, a search after it moved (hint NULL: just the search) */
int stations_find_url_hint(const StationList *l, const char *url, int *hint);
/* stations shipped after the user's stations.txt was made (an update never replaces that file): `path`'s stations
 * that aren't in the list already join it, once for each set the file names ("# set=N"); the set done is kept in
 * `done_path`, so a station let go of stays gone. Returns how many were added. */
int stations_merge_new(StationList *l, const char *path, const char *done_path);
/* a name from a URL: the host, or a file's name without its extension */
void station_default_name(const char *url, char *out, int n);
/* add every .wav in `dir` not already listed, as file://<url_prefix>/<name>.wav; returns how many were added */
int stations_add_wav_folder(StationList *l, const char *dir, const char *url_prefix);

/* Scanner menu: genre tags grouped by category (VOICES / SOUND / MUSIC). */
typedef struct { const char *tag; int cat; } ScanGenre;
extern const ScanGenre scan_genres[];
extern const int scan_genre_count;

/* Blocking directory query. kind: 0 = by tag, 1 = by name, 2 = random. Fills `out` with the stations RadioScan plays: MP3, AAC, Ogg Vorbis and Opus. */
int directory_search(int kind, const char *query, StationList *out, char *err, int errlen);

#endif
