/* RadioScan — a synthesizer for the TrimUI Brick, Brick Hammer and Brick Pro (running MustardOS) whose sound sources are
 * internet radio streams. Ported from the Miyoo Mini Plus version: the same 640x480 pages, drawn into a buffer and
 * scaled to fill the screen through SDL2 (1.6x on the Brick's 1024x768).
 *
 * main_trimui.c: the platform layer: the keyboard's buttons, the screen (presentation), SDL's input (MustardOS's
 * "muOS-Keys" controller, the Brick Pro's sticks), setup and main. What the files share is in app.h. */
#include "app.h"
#include "shown.h"

/* ================================================================== buttons */

static int map_key(SDL_Keycode k)
{
    switch (k) {
    case SDLK_UP: return B_UP;
    case SDLK_DOWN: return B_DOWN;
    case SDLK_LEFT: return B_LEFT;
    case SDLK_RIGHT: return B_RIGHT;
    case SDLK_SPACE: return B_A;
    case SDLK_LCTRL: return B_B;
    case SDLK_LSHIFT: return B_X;
    case SDLK_LALT: return B_Y;
    case SDLK_e: return B_L1;
    case SDLK_t: return B_R1;
    case SDLK_TAB: return B_L2;
    case SDLK_BACKSPACE: return B_R2;
    case SDLK_RCTRL: return B_SELECT;
    case SDLK_RETURN: return B_START;
    case SDLK_ESCAPE: return B_MENU;
    case SDLK_F1: return B_F1;
    case SDLK_F2: return B_F2;
    default: return B_NONE;
    }
}

/* ================================================================== presentation */

/* the 640x480 page, scaled to fill the screen and kept in proportion (1.6x on the Brick's 1024x768) */
SDL_Window *win;
static SDL_Renderer *ren;
static SDL_Texture *tex;
static SDL_Rect dst_rect;
static int rotate; /* RS_ROTATE=90/180/270, for a firmware whose screen is turned */

/* A display that is switched off and on (wake_screen.sh does that, as waking from sleep does) can take the renderer's
 * picture with it: SDL then reports a reset, or drawing fails, and the screen stays black while the app runs on. So
 * the texture (or the renderer and texture) is made again when SDL says so, when drawing fails, and once after the
 * screen wake has had time to finish (RS_SCREEN_REBUILD=0: not). Each is logged. As in Jaffedrone. */
static int screen_reset; /* 1: the texture, 2: the renderer and texture */
static int draw_fails;
static Uint32 last_rebuild;

static void make_renderer(void)
{
    ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_ACCELERATED);
    if (!ren) ren = SDL_CreateRenderer(win, -1, SDL_RENDERER_SOFTWARE);
}

static void make_texture(void)
{
    tex = ren ? SDL_CreateTexture(ren, SDL_PIXELFORMAT_ARGB8888, SDL_TEXTUREACCESS_STREAMING, SCREEN_W, SCREEN_H) : NULL;
    if (tex) SDL_SetTextureBlendMode(tex, SDL_BLENDMODE_NONE); /* copied as it is, alpha and all (the pixels are opaque) */
}

static int tex_whole = 1; /* the texture is new, or its last upload failed: all of the picture goes up */
static void screen_rebuild(int renderer, const char *why)
{
    if (tex) SDL_DestroyTexture(tex);
    tex = NULL;
    if (renderer) {
        if (ren) SDL_DestroyRenderer(ren);
        ren = NULL;
        make_renderer();
    }
    make_texture();
    tex_whole = 1;
    last_rebuild = SDL_GetTicks();
    perf_log("SCREEN", "%s made again (%s)%s%s", renderer ? "renderer and picture" : "picture", why,
             tex ? "" : ": failed, ", tex ? "" : SDL_GetError());
}

/* RS_SCREEN_WAKE: a command to run once the window is on show. MustardOS's mux_launch.sh points it at
 * wake_screen.sh: on the Brick Pro the screen can stay dark when an app opens its window there, until waking from
 * sleep sets the display up again, so the script does what waking does. Run in the background (a double fork, so
 * nothing is left to reap), never waited for. As in Columbia Street, HI5 and Jaffedrone. */
#define SCREEN_WAKE_FRAME 10 /* about a third of a second of frames */
#define SCREEN_REBUILD_AFTER 75 /* frames after the wake: 2.5 s, past its second pass */
static void screen_wake(void)
{
    const char *cmd = getenv("RS_SCREEN_WAKE");
    if (!cmd || !*cmd) return;
    perf_log("SCREEN", "waking the screen: %s", cmd);
    pid_t p = fork();
    if (p == 0) {
        if (fork() == 0) {
            execl("/bin/sh", "sh", "-c", cmd, (char *)NULL);
            _exit(127);
        }
        _exit(0);
    }
    if (p > 0) waitpid(p, NULL, 0);
}

static void present(void)
{
    static int frames;
    /* opaque: the page is drawn with the alpha byte left at 0, and SDL copies it to the screen as it is. MustardOS's
     * display shows the screen's alpha, so a picture with alpha 0 is black there (other firmwares ignore it). As in
     * Jaffedrone. */
    for (int y = 0; y < SCREEN_H; y++) {
        Uint32 *row = (Uint32 *)((Uint8 *)screen->pixels + y * screen->pitch);
        for (int x = 0; x < SCREEN_W; x++) row[x] |= 0xFF000000u;
    }
    if (screen_reset) {
        screen_rebuild(screen_reset == 2, "SDL reset it");
        screen_reset = 0;
    }
    /* sent only if it changed, except through the screen wake and its rebuild, and every 2 s in case the display lost it */
    static uint32_t shown[SCREEN_W * SCREEN_H];
    static Uint32 shown_at;
    const uint32_t *fb = screen->pixels; /* (32 bits, SCREEN_W wide: no padding) */
    Uint32 now = SDL_GetTicks();
    int y0, y1, whole = tex_whole || frames < SCREEN_WAKE_FRAME + SCREEN_REBUILD_AFTER + 10 || now - shown_at > 2000;
    if (shown_rows(shown, fb, SCREEN_W, SCREEN_H, whole, &y0, &y1)) {
        shown_at = now;
        SDL_Rect rows = {0, y0, SCREEN_W, y1 - y0 + 1};
        int bad = !tex || SDL_UpdateTexture(tex, &rows, fb + y0 * SCREEN_W, SCREEN_W * 4) < 0;
        if (ren) {
            SDL_SetRenderDrawColor(ren, 0, 0, 0, 255);
            SDL_RenderClear(ren);
            bad |= !tex || SDL_RenderCopyEx(ren, tex, NULL, &dst_rect, rotate, NULL, SDL_FLIP_NONE) < 0;
            SDL_RenderPresent(ren);
        } else
            bad = 1;
        if (bad) {
            if (draw_fails++ < 5) perf_log("SCREEN", "drawing failed: %s", SDL_GetError());
            /* at most once a second: the texture first, then everything */
            if (SDL_GetTicks() - last_rebuild > 1000) screen_rebuild(draw_fails > 2 || !ren, "drawing failed");
        }
        tex_whole = bad;
    }
    if (++frames == SCREEN_WAKE_FRAME) screen_wake();
    /* the wake has finished (it runs twice, a second apart): the renderer is made again in case the display took its
     * picture with it */
    const char *wake = getenv("RS_SCREEN_WAKE");
    if (frames == SCREEN_WAKE_FRAME + SCREEN_REBUILD_AFTER && wake && *wake &&
        (!getenv("RS_SCREEN_REBUILD") || atoi(getenv("RS_SCREEN_REBUILD"))))
        screen_rebuild(1, "after the screen wake");
}

static int video_init(void)
{
#ifdef RS_DEVICE
    int windowed = 0;
#else
    int windowed = 1; /* on a computer: a window the size of the Brick's screen */
#endif
    if (getenv("RS_WINDOWED")) windowed = atoi(getenv("RS_WINDOWED")) != 0;
    SDL_DisplayMode dm;
    int sw = 1024, sh = 768;
    if (!windowed && SDL_GetCurrentDisplayMode(0, &dm) == 0 && dm.w > 0 && dm.h > 0) sw = dm.w, sh = dm.h;
    win = SDL_CreateWindow("RadioScan", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, sw, sh,
                           SDL_WINDOW_SHOWN | (windowed ? 0 : SDL_WINDOW_FULLSCREEN));
    if (win) make_renderer();
    make_texture();
    if (!tex) {
        fprintf(stderr, "video: %s\n", SDL_GetError());
        return 0;
    }
    SDL_RendererInfo ri;
    SDL_GetRendererInfo(ren, &ri);
    SDL_GetRendererOutputSize(ren, &sw, &sh);
    fprintf(stderr, "radioscan: screen %dx%d, drawn by %s, %d cores\n", sw, sh, ri.name, (int)sysconf(_SC_NPROCESSORS_ONLN));
    rotate = getenv("RS_ROTATE") ? atoi(getenv("RS_ROTATE")) : 0;
    int side = rotate == 90 || rotate == 270;
    float scale = side ? fminf((float)sw / SCREEN_H, (float)sh / SCREEN_W) : fminf((float)sw / SCREEN_W, (float)sh / SCREEN_H);
    dst_rect.w = (int)(SCREEN_W * scale + 0.5f), dst_rect.h = (int)(SCREEN_H * scale + 0.5f);
    dst_rect.x = (sw - dst_rect.w) / 2, dst_rect.y = (sh - dst_rect.h) / 2;
    return 1;
}

static const char *const pad_names[PAD_KINDS] = {"MustardOS (Brick)", "MustardOS (Brick Pro)"};
/* each pad's button numbers, in the order of the B_ enum. F1 and F2 are the two buttons SDL numbers after MENU (L3 and
 * R3 in MustardOS's maps; the Brick has no sticks to click). */
static const signed char pad_buttons[PAD_KINDS][B_COUNT] = {
    /*                     UP  DN  LT  RT  A  B  X  Y  L1  R1  L2  R2  SEL STA MENU F1  F2 */
    [PAD_MUOS_BRICK]    = {-1, -1, -1, -1, 5, 4, 6, 7, 8,  9,  10, 11, 12, 13, 14,  15, 16},
    [PAD_MUOS_BRICKPRO] = {-1, -1, -1, -1, 6, 5, 7, 8, 9,  10, 11, 12, 13, 14, 15,  16, 17},
};
/* what each pad's axes do: the Brick Pro's sticks */
enum { AX_NONE, AX_LX, AX_LY, AX_RX, AX_RY };
#define PAD_AXES 4
static const unsigned char pad_axes[PAD_KINDS][PAD_AXES] = {
    [PAD_MUOS_BRICK] = {AX_NONE},
    [PAD_MUOS_BRICKPRO] = {AX_LX, AX_LY, AX_RX, AX_RY},
};
/* joy_map[pad][SDL button]: a B_, or B_NONE */
int joy_map[PAD_KINDS][32];

void joy_map_init(void)
{
    for (int p = 0; p < PAD_KINDS; p++) {
        for (int i = 0; i < 32; i++) joy_map[p][i] = B_NONE;
        for (int b = 0; b < B_COUNT; b++)
            if (pad_buttons[p][b] >= 0) joy_map[p][(int)pad_buttons[p][b]] = b;
    }
    /* MustardOS's Brick Pro sends the two function buttons under the screen as 0 and 1 (its keys F1 and F2, which SDL
     * numbers first; 2 and 3 are volume down and up, left to MustardOS, 4 is HOME; MustardOS's
     * input/devices/tui-brick-pro): they are F1 and F2 too, alongside the sticks' clicks */
    joy_map[PAD_MUOS_BRICKPRO][0] = B_F1;
    joy_map[PAD_MUOS_BRICKPRO][1] = B_F2;
    const char *m = getenv("RS_JOYMAP");
    while (m && *m) {
        char key[16];
        int num;
        if (sscanf(m, "%15[^=]=%d", key, &num) == 2 && num >= 0 && num < 32)
            for (int b = 0; b < B_COUNT; b++)
                if (!strcasecmp(key, button_names[b]))
                    for (int p = 0; p < PAD_KINDS; p++) {
                        for (int i = 0; i < 32; i++)
                            if (joy_map[p][i] == b) joy_map[p][i] = B_NONE;
                        joy_map[p][num] = b;
                    }
        m = strchr(m, ',');
        if (m) m++;
    }
}

/* the open controllers, by SDL instance id, and which kind each is */
#define MAX_PADS 8
static struct {
    SDL_JoystickID id;
    int kind;
} pads[MAX_PADS];
static int npads;
int have_sticks; /* a Brick Pro: PLAY shows what its right stick plays */

/* vendor and product from the GUID (Linux: bytes 4-5 and 8-9, little-endian), which every SDL2 has, unlike
 * SDL_JoystickGetVendor */
static int pad_vendor(SDL_Joystick *j)
{
    SDL_JoystickGUID g = SDL_JoystickGetGUID(j);
    return g.data[4] | g.data[5] << 8;
}
static int pad_product(SDL_Joystick *j)
{
    SDL_JoystickGUID g = SDL_JoystickGetGUID(j);
    return g.data[8] | g.data[9] << 8;
}

/* MustardOS's controller: named muOS-Keys, vendor 0x756d ("mu"); product 2 on the Brick and Brick Hammer, 3 on
 * the Brick Pro. Otherwise the board MustardOS names (tui-brick, tui-brick-pro), else its button count. -1 for any
 * other controller. */
static int pad_kind(SDL_Joystick *j)
{
    const char *name = SDL_JoystickName(j);
    if (!(name && strcasestr(name, "muos")) && pad_vendor(j) != 0x756d) return -1;
    switch (pad_product(j)) {
    case 2: return PAD_MUOS_BRICK;
    case 3: return PAD_MUOS_BRICKPRO;
    }
    char board[64] = "";
    FILE *f = fopen("/opt/muos/device/config/board/name", "r");
    if (f) {
        if (!fgets(board, sizeof board, f)) board[0] = 0;
        fclose(f);
    }
    if (board[0]) return strstr(board, "pro") ? PAD_MUOS_BRICKPRO : PAD_MUOS_BRICK;
    return SDL_JoystickNumButtons(j) > 17 ? PAD_MUOS_BRICKPRO : PAD_MUOS_BRICK;
}

/* which map an event uses, or -1 to ignore it (not MustardOS's controller) */
static int event_pad(SDL_JoystickID id)
{
    for (int i = 0; i < npads; i++)
        if (pads[i].id == id) return pads[i].kind;
    return -1;
}

static void open_joysticks(void)
{
    for (int i = 0; i < SDL_NumJoysticks(); i++) {
        SDL_Joystick *j = SDL_JoystickOpen(i);
        if (!j) continue;
        SDL_JoystickID id = SDL_JoystickInstanceID(j);
        int known = 0;
        for (int k = 0; k < npads; k++) known |= pads[k].id == id;
        if (known) { /* already open: drop the extra reference */
            SDL_JoystickClose(j);
            continue;
        }
        int kind = pad_kind(j);
        if (npads < MAX_PADS) pads[npads].id = id, pads[npads].kind = kind, npads++;
        have_sticks |= kind == PAD_MUOS_BRICKPRO;
        fprintf(stderr, "controller %d: %s (%04x:%04x), %d buttons, %d axes, %d hats: %s\n", i,
                SDL_JoystickName(j), pad_vendor(j), pad_product(j), SDL_JoystickNumButtons(j), SDL_JoystickNumAxes(j),
                SDL_JoystickNumHats(j), kind >= 0 ? pad_names[kind] : "not read");
    }
}

/* a button pressed or let go, from whichever source; held buttons repeat in held_keys_update */
void button(int b, int down, Uint32 now)
{
    if (b == B_NONE) return;
    if (down) {
        if (ui.held[b]) return;
        ui.held[b] = 1;
        ui.held_since[b] = ui.last_repeat[b] = now;
        PnAction a;
        if (b < PN_COUNT) pn_button(&ui.nav, b, 1, now, &a);
        on_press(b);
    } else if (ui.held[b]) {
        ui.held[b] = 0;
        PnAction a;
        int tap = b < PN_COUNT && pn_button(&ui.nav, b, 0, now, &a) && a.kind == PN_TAP;
        on_release(b, tap);
    }
}

/* the d-pad is hat 0 */
static int dpad_hat;
static void dpad_update(Uint32 now)
{
    static const int bit[4] = {SDL_HAT_UP, SDL_HAT_DOWN, SDL_HAT_LEFT, SDL_HAT_RIGHT};
    static const int btn[4] = {B_UP, B_DOWN, B_LEFT, B_RIGHT};
    for (int i = 0; i < 4; i++) button(btn[i], (dpad_hat & bit[i]) != 0, now);
}

/* a stick axis as -1..1, the centre's dead zone removed */
static float stick_value(int v)
{
    float x = v / 32767.0f, a = fabsf(x);
    return a < 0.2f ? 0.0f : (x > 0 ? 1.0f : -1.0f) * fminf((a - 0.2f) / 0.75f, 1.0f);
}

static void on_axis(int role, int v)
{
    if (role == AX_LX || role == AX_LY) { /* the left stick sweeps the stations: across A, up and down B */
        sweep[role == AX_LY] = stick_value(v);
        if (sweep[role == AX_LY] != 0.0f) leds_try(1, "a stick moved");
    } else if (role == AX_RX || role == AX_RY) { /* the right stick plays morph and the filter by hand */
        rstick[role == AX_RY] = stick_value(v);
        if (rstick[role == AX_RY] != 0.0f) leds_try(1, "a stick moved");
    }
}

void on_event(const SDL_Event *e, Uint32 now)
{
    switch (e->type) {
    case SDL_QUIT: ui.running = 0; break;
    case SDL_KEYDOWN:
    case SDL_KEYUP:
        if (!e->key.repeat) button(map_key(e->key.keysym.sym), e->type == SDL_KEYDOWN, now);
        break;
    case SDL_JOYBUTTONDOWN:
    case SDL_JOYBUTTONUP: {
        int pad = event_pad(e->jbutton.which), down = e->type == SDL_JOYBUTTONDOWN;
        int b = e->jbutton.button, m = pad >= 0 && b < 32 ? joy_map[pad][b] : B_NONE;
        /* every press, raw and as read: for checking a firmware's numbering */
        if (perf_level() == PERF_DETAIL)
            perf_log("INPUT", "controller %d button %d %s: %s", (int)e->jbutton.which, b, down ? "down" : "up",
                     pad < 0 ? "ignored (not MustardOS's controller)" : m != B_NONE ? button_names[m] : "not used");
        if (pad < 0) break;
        if (m != B_NONE && m < B_COUNT) button(m, down, now);
        else if (m == B_NONE && down) ev("button %d (not used)", b); /* worth knowing on a new firmware */
        break;
    }
    case SDL_JOYHATMOTION:
        if (perf_level() == PERF_DETAIL)
            perf_log("INPUT", "controller %d hat %d: %d", (int)e->jhat.which, e->jhat.hat, e->jhat.value);
        if (e->jhat.hat == 0 && event_pad(e->jhat.which) >= 0) {
            dpad_hat = e->jhat.value;
            dpad_update(now);
        }
        break;
    case SDL_JOYAXISMOTION: {
        int pad = event_pad(e->jaxis.which);
        int role = pad >= 0 && e->jaxis.axis < PAD_AXES ? pad_axes[pad][e->jaxis.axis] : AX_NONE;
        on_axis(role, e->jaxis.value);
        break;
    }
    case SDL_JOYDEVICEADDED: open_joysticks(); break;
    case SDL_JOYDEVICEREMOVED:
        for (int i = 0; i < npads; i++)
            if (pads[i].id == e->jdevice.which) {
                pads[i] = pads[--npads];
                break;
            }
        break;
    case SDL_AUDIODEVICEADDED:
    case SDL_AUDIODEVICEREMOVED:
        if (use_bio) ua_event(e); /* brickio follows both directions */
        else if (!e->adevice.iscapture) audio_hotplug();
        break;
    case SDL_RENDER_TARGETS_RESET:
    case SDL_RENDER_DEVICE_RESET:
        perf_log("SCREEN", "SDL says the %s was reset", e->type == SDL_RENDER_DEVICE_RESET ? "renderer" : "picture");
        screen_reset = e->type == SDL_RENDER_DEVICE_RESET ? 2 : (screen_reset ? screen_reset : 1);
        break;
    }
}

/* while it starts, as in the sibling apps: the name and what is going on */
static void draw_loading(const char *msg)
{
    fill(0, 0, SCREEN_W, SCREEN_H, C_BG);
    fill(250, 200, 10, 60, C_LEAF);
    text_big(270, 194, "RADIO", C_TEXT);
    text_big(270, 228, "SCAN", C_LEAF);
    text_center(SCREEN_W / 2, 300, msg, C_DIM, 0);
}

static void render(void)
{
    update_blooms();
    if (ui.screen == SCR_PLAY) draw_play();
    else if (ui.screen == SCR_RAW) draw_raw();
    else draw_edit();
    if (rec_active()) { /* recording: a red dot and the time, on every screen */
        char t[24];
        float sec = rec_seconds();
        snprintf(t, sizeof t, "REC %d:%02d", (int)sec / 60, (int)sec % 60);
        fill(536, 450, 100, 26, C_BG);
        if ((SDL_GetTicks() / 500) & 1 || sec < 1) disc(548, 463, 6, RGB(220, 40, 40));
        text(560, 455, t, C_TEXT, 0);
    }
    if (ui.overlay == OV_KEYBOARD) draw_keyboard();
    else if (ui.overlay == OV_SCANMENU) draw_scan_menu();
    else if (ui.overlay == OV_SCANRESULTS) draw_scan_results();
    else if (ui.overlay == OV_UPDATE) draw_update();
    else if (ui.overlay == OV_HELP) draw_help();
    else if (ui.overlay == OV_QUIT) draw_quit();
    else if (ui.overlay == OV_PADS) draw_pads();
    else if (ui.overlay == OV_STEPS) draw_steps_popup();
    else if (ui.overlay == OV_TUNE) draw_tune();
    if (uar_page_is_open(&rpage)) rpage_draw();
    if (uap_is_open()) pop_draw();
    draw_toast();
}

/* ================================================================== setup */

static void resolve_paths(void)
{
    const char *env = getenv("RADIOSCAN_DIR");
    if (env) snprintf(app_dir, sizeof app_dir, "%s", env);
    else if (!getcwd(app_dir, sizeof app_dir)) snprintf(app_dir, sizeof app_dir, ".");
    snprintf(stations_path, sizeof stations_path, "%s/stations.txt", app_dir);
    snprintf(settings_path, sizeof settings_path, "%s/settings.cfg", app_dir);
}

void init_common(void)
{
    update_setup(&rs_release);
    pn_init(&ui.nav);
    char ca[PATH_MAX + 16];
    snprintf(ca, sizeof ca, "%s/cacert.pem", app_dir);
    https_init("RadioScan/" RS_VERSION " (TrimUI Brick)", ca);
    stream_set_file_root(app_dir);
    int fresh = stations_load(&stations, stations_path) < 0;
    if (fresh) {
        stations_add(&stations, "SomaFM Drone Zone", "http://ice1.somafm.com/dronezone-128-mp3", CAT_SOUND);
        stations_add(&stations, "SomaFM Mission Control", "http://ice1.somafm.com/missioncontrol-128-mp3", CAT_VOICE);
        stations_add(&stations, "SomaFM Groove Salad", "http://ice1.somafm.com/groovesalad-128-mp3", CAT_MUSIC);
    }
    { /* stations shipped since this stations.txt was made (updates never replace it): added once */
        char add[PATH_MAX + 32], done[PATH_MAX + 32];
        snprintf(add, sizeof add, "%s/stations-new.txt", app_dir);
        snprintf(done, sizeof done, "%s/stations-added.txt", app_dir);
        int n = stations_merge_new(&stations, add, done);
        if (n) {
            fprintf(stderr, "radioscan: added %d new station%s from stations-new.txt\n", n, n == 1 ? "" : "s");
            if (stations_save(&stations, stations_path)) unlink(done); /* not kept: added again the next time */
        }
    }
    /* .wav files dropped into the app's wav folder join the list as stations */
    char wav_dir[PATH_MAX + 16];
    snprintf(wav_dir, sizeof wav_dir, "%s/wav", app_dir);
    int wavs = stations_add_wav_folder(&stations, wav_dir, "wav");
    if (wavs) fprintf(stderr, "radioscan: added %d .wav file%s from %s\n", wavs, wavs == 1 ? "" : "s", wav_dir);
    if (fresh || wavs) save_stations();
    ui.pending_station[0] = ui.pending_station[1] = -2;
    ui.tuned[0] = ui.tuned[1] = -2;
    ui.tab = TAB_VOICES;
    ui.raw_fade = 3; /* 2 s */
    ui.raw_to = -1;
    if (load_settings() < 0) { /* first run: music on A, a talk station sliced into rhythm on B */
        synth_set_param(syn, P_A_STATION, (float)first_of_kind(CAT_MUSIC, 0));
        synth_set_param(syn, P_B_STATION, (float)first_of_kind(CAT_VOICE, 1));
    }
    midimap_load();
    scenes_load(app_dir);
    pads_load();
    if (settings_were_reset) toast("new version: sound settings reset, stations kept");
    /* the live feeds, as stations: the USB interface's input, and a leading Brick's sound over the link. Once, at the
     * end of the list; taken out (X on RADIO), they stay out */
    if (!live_stations) {
        int added = 0;
        if (stations_find_url(&stations, "input://") < 0) added += stations_add(&stations, "INPUT (USB audio in)", "input://", CAT_ANY) >= 0;
        if (stations_find_url(&stations, "link://") < 0) added += stations_add(&stations, "BRICK LINK (a leading Brick)", "link://", CAT_ANY) >= 0;
        if (added) save_stations();
        live_stations = 1;
        ui.dirty_settings = 1;
    }
    if (raw_on) ui.screen = SCR_RAW;
    set_pitch();
    for (int o = 0; o < 2; o++) {
        int idx = station_param(o);
        if (idx >= stations.count) idx = -1;
        tune_now(o, idx);
    }
}

/* ================================================================== main */

static volatile sig_atomic_t got_signal;
static void on_signal(int sig) { got_signal = sig; }

int main(int argc, char **argv)
{
    resolve_paths();
    if (argc >= 4 && !strcmp(argv[1], "--render")) return offline_render(argc, argv);
    if (argc >= 2 && !strcmp(argv[1], "--syncsim")) return sync_sim();
    if (argc >= 2 && !strcmp(argv[1], "--midi-chart")) return midi_chart();
    if (argc >= 2 && !strcmp(argv[1], "--miditest")) return midi_test();

    if (argc >= 2 && !strcmp(argv[1], "--jumptest")) return jump_test();
    if (argc >= 2 && !strcmp(argv[1], "--inputtest")) return input_test();
    if (argc >= 2 && !strcmp(argv[1], "--routetest")) return route_test();
    if (argc >= 2 && !strcmp(argv[1], "--uitest")) return ui_test();
    if (argc >= 2 && !strcmp(argv[1], "--featuretest")) return feature_test();
    if (argc >= 2 && !strcmp(argv[1], "--decodetest")) return decode_test(argc, argv);
    if (argc >= 2 && !strcmp(argv[1], "--ledtest")) return led_test(argc > 2 ? argv[2] : ".");
#ifndef RS_DEVICE
    if (argc >= 2 && !strcmp(argv[1], "--joytest")) return joy_test();
#endif
    if (argc >= 2 && !strcmp(argv[1], "--synctest")) { /* --synctest LEAD|FOLLOW|AUTO [bpm] [seconds] */
        int mode = argc > 2 && !strcmp(argv[2], "LEAD") ? SYNC_LEAD : argc > 2 && !strcmp(argv[2], "FOLLOW") ? SYNC_FOLLOW : SYNC_AUTO;
        float bpm = argc > 3 ? (float)atof(argv[3]) : 120.0f;
        int secs = argc > 4 ? atoi(argv[4]) : 5;
        syn = synth_create(48000);
        synth_set_param(syn, P_SYNC, (float)mode);
        synth_set_param(syn, P_BPM, bpm);
        synth_set_running(syn, mode == SYNC_LEAD);
        sync_init(&sync_clock);
        static float zin[2 * 480], zout[2 * 480];
        uint64_t t0 = now_us();
        while (now_us() - t0 < (uint64_t)secs * 1000000ULL) {
            synth_process(syn, zin, zin, zout, 480);
            sync_poll(now_us());
            usleep(10000);
        }
        const SyncStatus *ss = sync_status();
        printf("RADIOSCAN %s: bpm %.1f playing %d peers %d leading %d following %d offset %+.1f ms pos %.2f\n",
               argc > 2 ? argv[2] : "AUTO", synth_get_param(syn, P_BPM), synth_running(syn), ss->peers, ss->leading,
               ss->following, ss->offset_ms, synth_position(syn));
        sync_close();
        return 0;
    }
    if (argc >= 3 && !strcmp(argv[1], "--scan")) { /* --scan <0 tag|1 name|2 random> [query]: test the directory */
        char ca[PATH_MAX + 16], err[200];
        snprintf(ca, sizeof ca, "%s/cacert.pem", app_dir);
        https_init("RadioScan/" RS_VERSION " (TrimUI Brick)", ca);
        int rc = directory_search(atoi(argv[2]), argc > 3 ? argv[3] : "", &scan_tmp, err, sizeof err);
        if (rc < 0) { fprintf(stderr, "%s\n", err); return 1; }
        for (int i = 0; i < scan_tmp.count; i++)
            printf("%s | %s | %s | %s\n", scan_tmp.items[i].name, scan_tmp.items[i].url, scan_tmp.items[i].info,
                   category_names[scan_tmp.items[i].cat]);
        return 0;
    }
    if (argc >= 2 && !strcmp(argv[1], "--update")) { /* --update: check GitHub (or RS_UPDATE_API) and install into the app folder */
        char ca[PATH_MAX + 16];
        snprintf(ca, sizeof ca, "%s/cacert.pem", app_dir);
        https_init("RadioScan/" RS_VERSION " (TrimUI Brick)", ca);
        update_setup(&rs_release);
        const UpdateStatus *u = update_status();
        if (update_check()) { fprintf(stderr, "%s\n", u->err); return 1; }
        printf("this is v" RS_VERSION ", the latest release is v%s\n", u->latest);
        if (u->state != UP_AVAILABLE && !(argc > 2 && !strcmp(argv[2], "--force"))) return 0;
        if (update_install(app_dir)) { fprintf(stderr, "update failed: %s\n", u->err); return 1; }
        printf("installed v%s into %s\n", u->latest, app_dir);
        return 0;
    }

    /* --shot file.bmp <play|edit|radio|kb|scan|update|audio|scenes|popup|stage|help|quit ...> [tab] : render one frame (for docs/tests) */
    const char *shot = NULL, *shot_view = "play";
    int shot_tab = TAB_VOICES;
    if (argc >= 3 && !strcmp(argv[1], "--shot")) {
        shot = argv[2];
        if (argc >= 4) shot_view = argv[3];
        if (argc >= 5) shot_tab = atoi(argv[4]);
    }

    fprintf(stderr, "radioscan v" RS_VERSION " for TrimUI (brickio " RS_BRICKIO ")\n");
    /* the sound: brickio's, unless RS_AUDIO_PATH=sdl keeps the old SDL path */
    { const char *ap = getenv("RS_AUDIO_PATH");
      use_bio = !(ap && !strcasecmp(ap, "sdl")); }
    /* brickio's audio threads get cores of their own: before SDL's threads, the streams' and MIDI's start. ua_pin
     * also starts brickio's audio mode (full speed, interrupts off the audio cores; RS_TUNE=0: not) and loads its
     * newer USB audio driver (snd-usb-audio-bk.ko, shipped beside the app; RS_DRIVER=builtin: not). The audio mode
     * would turn Wi-Fi off once the app is done with the network: RadioScan never is (the stations, Wi-Fi sync, the
     * update check), so it is kept, whatever launch.sh says, and ua_wifi(0) is never called. ua_stop on the way out,
     * however main returns: the driver's safety net counts a run that never gets there as a crash */
    if (!shot && use_bio) {
        setenv("RS_WIFI", "1", 1);
        static char pin_txt[PATH_MAX + 16]; /* where the pop-up's audio mode and driver are kept: audio.txt */
        bio_settings(pin_txt, sizeof pin_txt);
        ua_settings(pin_txt);
        ua_pin("RS");
        atexit(ua_stop);
    }
    if (!shot) perf_init("RS", NULL); /* the performance log, in log.txt (RS_LOG); one build for both devices */
    ev_t0 = perf_now_us();
    perf_before_stat(ev_flush); /* the event log is written out with each STAT line, so the lines stay in order */
    /* 1 GB: the program and its buffers stay in memory, so the sound never waits for a page to be read back in */
#ifdef RS_DEVICE
    if (!shot && !use_bio && (!getenv("RS_MLOCK") || atoi(getenv("RS_MLOCK"))) && mlockall(MCL_CURRENT | MCL_FUTURE) != 0)
        fprintf(stderr, "radioscan: could not lock memory\n");
#endif
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, getenv("RS_SCALE") ? getenv("RS_SCALE") : "linear");
    SDL_SetHint(SDL_HINT_JOYSTICK_ALLOW_BACKGROUND_EVENTS, "1");
    if (!shot && SDL_Init(SDL_INIT_VIDEO | SDL_INIT_AUDIO | SDL_INIT_JOYSTICK) < 0) {
        fprintf(stderr, "SDL_Init: %s\n", SDL_GetError());
        return 1;
    }
    screen = SDL_CreateRGBSurface(0, SCREEN_W, SCREEN_H, 32, 0x00FF0000, 0x0000FF00, 0x000000FF, 0);
    if (!screen) { fprintf(stderr, "SDL_CreateRGBSurface: %s\n", SDL_GetError()); return 1; }
    px = screen->pixels;
    pitch_px = screen->pitch / 4;
    if (!shot) {
        SDL_ShowCursor(SDL_DISABLE);
        if (!video_init()) { SDL_Quit(); return 1; }
        draw_loading("LOADING..."), present();
        joy_map_init();
        open_joysticks();
        int brickpro = 0;
        for (int i = 0; i < npads; i++) brickpro |= pads[i].kind == PAD_MUOS_BRICKPRO;
        leds_try(brickpro, brickpro ? "MustardOS's Brick Pro controller" : "RS_LED_FRAME");
    }

    audio_rate = getenv("RS_RATE") ? atoi(getenv("RS_RATE")) : 48000;
    if (getenv("RS_RT")) aud_rt_wanted = atoi(getenv("RS_RT")) != 0;
    /* ~21 ms: the A53s have the time for half the Miyoo's delay */
    if (getenv("RS_BUFFER")) audio_buffer = atoi(getenv("RS_BUFFER"));
    if (audio_buffer < 64 || audio_buffer > 8192) audio_buffer = 1024;
    if (getenv("RS_SYNC_LATENCY")) audio_latency = atoi(getenv("RS_SYNC_LATENCY"));
    int buffer = audio_buffer;

    srand((unsigned)time(NULL) ^ (unsigned)getpid());
    syn = synth_create(audio_rate);
    st[0] = stream_create(audio_rate);
    st[1] = stream_create(audio_rate);
    st_next[0] = stream_create(audio_rate);
    st_next[1] = stream_create(audio_rate);
    if (!syn || !st[0] || !st[1]) { fprintf(stderr, "out of memory\n"); return 1; }
    init_common();
    stream_set_live(live_read); /* INPUT and BRICK LINK, the live feeds */
    live_apply();
    int audio_ok = 0;
    if (!shot) {
        draw_loading("STARTING THE SOUND..."), present();
        if (use_bio) {
            /* lib/brickio: a USB interface first, straight through ALSA (DUPLEX on one interface, its input the live
             * feed), the system's default otherwise; it follows hot-plugging and keeps its choices in audio.txt */
            static char audio_txt[PATH_MAX + 16];
            bio_settings(audio_txt, sizeof audio_txt);
            route_update(); /* the routing table, before the first callback */
            UaConfig ac = {.app = "RS", .process_mc = bio_process_mc, .log = perf_log, .settings = audio_txt,
                           .opened = bio_opened, .rate = audio_rate};
            ua_start(&ac);
            bio_tick();
            UaStatus a;
            ua_status(&a);
            audio_ok = a.out_name[0] != 0;
            buffer = a.buffer;
        } else
            audio_ok = audio_open(pick_output());
        if (!audio_ok) toast("audio device unavailable");
        perf_log("AUDIO", "path: %s", use_bio ? "brickio " RS_BRICKIO " (lib/brickio)" : "SDL (RS_AUDIO_PATH=sdl)");
    }

    if (shot) {
        ui.screen = SCR_EDIT;
        ui.rings = !strcmp(shot_view, "rings") || !strncmp(shot_view, "popup", 5) || !strcmp(shot_view, "stage");
        if (!strcmp(shot_view, "rings") || !strcmp(shot_view, "ringsmod")) ui.screen = SCR_PLAY;
        if (!strcmp(shot_view, "play")) { /* the front page, with scenes in the first of its eight */
            ui.screen = SCR_PLAY;
            synth_set_param(syn, P_M_DRIFT, 0.4f), synth_set_param(syn, P_M_AIR, 0.7f);
            for (int k = 0; k < FACTORY && k < 6; k++) factory_snap(k, &scenes[k]);
            scene_cur = 1;
            front_go(FR_VOICES, 0);
        }
        if (!strcmp(shot_view, "playmod")) { ui.screen = SCR_PLAY; ui.held[B_R2] = 1; ui.held[B_UP] = 0; }
        if (!strcmp(shot_view, "playmacro")) { /* the macro row, DRIFT selected, a few up */
            ui.screen = SCR_PLAY, front_go(FR_MACROS, 1);
            synth_set_param(syn, P_M_CHOP, 0.3f), synth_set_param(syn, P_M_DRIFT, 0.7f), synth_set_param(syn, P_M_AIR, 1);
        }
        if (!strcmp(shot_view, "tune")) ui.screen = SCR_PLAY, ui.cell = SEQ_B, stations.items[3].fav = stations.items[8].fav = stations.items[14].fav = 1, tune_open(1);
        if (!strcmp(shot_view, "pop")) ui.screen = SCR_PLAY, play_popup_toggle(); /* a voice's settings, folded */
        if (!strncmp(shot_view, "stickmacro", 10)) /* as on a Brick Pro; on BLEND, the cross muted */
            have_sticks = 1, ui.screen = SCR_PLAY, front_go(FR_MACROS, atoi(shot_view + 10)), synth_set_param(syn, P_CROSS_MUTE, ui.macro == 4);
        if (!strncmp(shot_view, "popmacro", 8)) ui.screen = SCR_PLAY, front_go(FR_MACROS, atoi(shot_view + 8)), play_popup_toggle();
        if (!strcmp(shot_view, "popmore")) ui.screen = SCR_PLAY, ui.more = 1u << MS_POPUP, play_popup_toggle();
        if (!strcmp(shot_view, "edit")) ui.tab = shot_tab;
        if (!strcmp(shot_view, "editall")) ui.tab = shot_tab, ui.more = (1u << MS_COUNT) - 1; /* every MORE open */
        if (!strcmp(shot_view, "radio")) ui.tab = TAB_RADIO;
        if (!strcmp(shot_view, "radiokind")) ui.tab = TAB_RADIO, ui.radio_view = RV_KIND, ui.radio_sel = 20, ui.radio_scroll = 0;
        if (!strcmp(shot_view, "radiodead")) { /* BY KIND, two stations found dead, at the end of the list */
            ui.tab = TAB_RADIO, ui.radio_view = RV_KIND, ui.radio_scroll = 0;
            stations.items[1].dead = stations.items[5].dead = 1;
            ui.radio_sel = stations.count > 5 ? 5 : 0;
        }
        if (!strcmp(shot_view, "radiofmt")) ui.tab = TAB_RADIO, ui.radio_view = RV_FORMAT, ui.radio_sel = stations.count > 40 ? 40 : 0, ui.radio_scroll = 0;
        if (!strcmp(shot_view, "rhythm")) ui.tab = TAB_RHYTHM;
        if (!strcmp(shot_view, "rhythmx")) { ui.tab = TAB_RHYTHM; ui.sel[TAB_RHYTHM] = 99; }
        if (!strcmp(shot_view, "clock")) { /* AUDIO at CLOCK OUT, in mono + clock */
            ui.tab = TAB_AUDIO, ui.sel[TAB_AUDIO] = AR_OUTPUT;
            synth_set_param(syn, P_OUTPUT, OUT_MONO_CLOCK);
        }
        if (!strcmp(shot_view, "midi")) ui.tab = TAB_AUDIO, ui.sel[TAB_AUDIO] = AR_MIDI; /* AUDIO at MIDI CLOCK */
        if (!strcmp(shot_view, "voices")) ui.tab = TAB_VOICES, ui.col[TAB_VOICES] = 1, ui.sel[TAB_VOICES] = 3;
        if (!strcmp(shot_view, "engine")) ui.tab = TAB_ENGINE;
        if (!strcmp(shot_view, "cross")) ui.tab = TAB_ENGINE; /* the cross effects are on ENGINE now */
        if (!strcmp(shot_view, "mod")) ui.tab = TAB_MOD;
        if (!strcmp(shot_view, "mix")) ui.tab = TAB_MIX;
        if (!strcmp(shot_view, "raw")) { /* RAW, partway from A to B */
            ui.screen = SCR_RAW;
            raw_on = 1;
            raw_xf = 0.3f;
            raw_peak[0] = 0.5f;
            raw_peak[1] = 0.2f;
        }
        if (!strcmp(shot_view, "scenes") || !strcmp(shot_view, "scenesq")) { /* SCENES with three scenes and a sequence */
            ui.tab = TAB_SCENES;
            for (int k = 0; k < 3; k++) {
                synth_set_param(syn, P_A_MODE, (float)k), synth_set_param(syn, P_B_MODE, (float)(3 - k));
                scene_save(k);
            }
            static const int sc[] = {0, 1, 0, 2}, bars[] = {2, 1, 2, 3};
            for (int i = 0; i < 4; i++) seq[i].scene = sc[i], seq[i].bars = bars[i];
            scene_cur = 1;
            seq_on = 1, seq_idx = 1;
            if (!strcmp(shot_view, "scenesq")) for (int k = 0; k < 6; k++) scenes_button(B_DOWN);
        }
        if (!strcmp(shot_view, "scenesmorph")) { /* SCENES, on the morph from scene 1 to scene 3, a third of the way */
            ui.tab = TAB_SCENES;
            for (int k = 0; k < 3; k++) {
                synth_set_param(syn, P_A_MODE, (float)k), synth_set_param(syn, P_B_MODE, (float)(3 - k));
                scene_save(k);
            }
            scn.morph_from = 0, scn.morph_to = 2;
            morph_set(0.33f);
            scenes_button(B_UP), scenes_button(B_RIGHT), scenes_button(B_RIGHT);
        }
        if (!strcmp(shot_view, "popup")) { ui.screen = SCR_PLAY; ui.cell = SEQ_A; play_popup_toggle(); }
        if (!strcmp(shot_view, "popupx")) { ui.screen = SCR_PLAY; ui.cell = SEQ_X; play_popup_toggle(); }
        if (!strcmp(shot_view, "stage")) { ui.screen = SCR_PLAY; ui.stage = 1; }
        if (!strcmp(shot_view, "popupstage")) { ui.screen = SCR_PLAY; ui.stage = 2; play_popup_toggle(); }
        if (!strcmp(shot_view, "help")) { ui.screen = SCR_PLAY; help_open(); }
        if (!strcmp(shot_view, "audiorows")) { ui.tab = TAB_AUDIO; ui.sel[TAB_AUDIO] = AR_REC_BACK; }
        if (!strcmp(shot_view, "helpedit")) { ui.tab = TAB_VOICES; ui.sel[TAB_VOICES] = 4; help_open(); }
        if (!strcmp(shot_view, "helpaudio")) { ui.tab = TAB_AUDIO; ui.sel[TAB_AUDIO] = AR_CHECK; help_open(); }
        if (!strcmp(shot_view, "helpradio")) { ui.tab = TAB_RADIO; ui.radio_sel = 3; help_open(); }
        if (!strcmp(shot_view, "quit")) { ui.screen = SCR_PLAY; quit_ask(); }
        if (!strcmp(shot_view, "moment")) { ui.screen = SCR_PLAY; synth_set_param(syn, P_B_FREEZE_AS, 1), synth_set_param(syn, P_B_FREEZE, 1); }
        if (!strcmp(shot_view, "frozen")) { ui.screen = SCR_PLAY; synth_set_param(syn, P_B_FREEZE, 1); }
        if (!strcmp(shot_view, "kb")) open_keyboard(KB_ADD_URL, "http://ice1.somafm.com/");
        if (!strcmp(shot_view, "scan")) ui.overlay = OV_SCANMENU;
        if (!strcmp(shot_view, "audio")) uap_open(1);
        if (!strcmp(shot_view, "audiolow")) ui.tab = TAB_AUDIO, ui.sel[TAB_AUDIO] = AR_COUNT - 1; /* scrolled to the end */
        if (!strcmp(shot_view, "routing")) { /* the routing page: STEMS, voice B on mono 5 */
            ui.tab = TAB_AUDIO, ui.sel[TAB_AUDIO] = AR_MC;
            uar_page_apply(&rpage, RT_P_STEMS);
            routing.l[RT_B].in = UAR_IN_CH + 4;
            uar_page_open(&rpage, 1);
        }
        if (!strcmp(shot_view, "update")) { /* the prompt, as if v9.9.9 were out */
            UpdateStatus *u = (UpdateStatus *)update_status();
            snprintf(u->latest, sizeof u->latest, "9.9.9");
            u->state = UP_AVAILABLE;
            ui.overlay = OV_UPDATE;
        }
        /* let the engine run a moment so the rings and waves have something to show */
        static float fa[2048], fb[2048], fo[2048], fn[2048];
        for (int i = 0; i < 2048; i++) { /* A: noisy, bursty; B: a plain tone */
            fa[i] = 0.25f * sinf(i * 0.05f) * sinf(i * 0.002f) + 0.15f * ((float)rand() / (float)RAND_MAX - 0.5f) * (i % 700 < 200);
            fb[i] = 0.2f * sinf(i * 0.011f);
        }
        for (int k = 0; k < 40; k++) synth_process(syn, fa, fb, fo, 1024);
        synth_grab(syn, -1);
        if (!strncmp(shot_view, "pads", 4)) { /* the pads, cut from voice A, which plays them */
            for (int k = 0; k < 190; k++) {
                float g = expf(-(float)(k % 23) * 0.35f) * (0.5f + 0.5f * ((k / 23) % 3));
                for (int i = 0; i < 2048; i++) fn[i] = fa[i] * g * 2;
                synth_process(syn, fn, fb, fo, 1024);
            }
            set_engine(0, OSC_PADS);
            pads_locked = 1u << 2;
            if (strcmp(shot_view, "padsplay")) pads_open(), pads_button(B_RIGHT);
            else ui.screen = SCR_PLAY;
        }
        if (!strncmp(shot_view, "steps", 5)) { /* the step editor, or a ring on steps of its own */
            ui.screen = SCR_PLAY, ui.cell = SEQ_B;
            synth_set_param(syn, P_B_MODE, OSC_LOOP);
            synth_set_param(syn, P_A_STUT_ON, 1);
            steps_open();
            static const int keys[] = {B_RIGHT, B_RIGHT, B_RIGHT, B_A, B_SELECT, B_SELECT, B_SELECT, B_X, B_X, B_X, B_RIGHT, B_RIGHT, B_RIGHT,
                                       B_X, B_X, B_X, B_X, B_X, B_X, B_X, B_RIGHT, B_RIGHT, B_B, B_B, B_B, B_B, B_B, B_SELECT, B_X, B_SELECT, B_SELECT, B_SELECT};
            for (unsigned k = 0; k < sizeof keys / sizeof *keys; k++) steps_button(keys[k]);
            if (!strcmp(shot_view, "stepsplay")) steps_button(B_MENU);
            ui.toast_until = 0;
        }
        for (int k = 0; k < 30; k++) {
            synth_process(syn, fa, fb, fo, 1024);
            update_blooms();
        }
        render();
        if (!strcmp(shot_view, "loading")) draw_loading("LOADING...");
        SDL_SaveBMP(screen, shot);
        stream_destroy(st[0]);
        stream_destroy(st[1]);
        stream_destroy(st_next[0]);
        stream_destroy(st_next[1]);
        SDL_Quit();
        return 0;
    }

    sync_init(&sync_clock);
    signal(SIGTERM, on_signal);
    signal(SIGINT, on_signal);
#ifdef RS_DEVICE
    update_auto = 1;
#endif
    if (getenv("RS_UPDATE")) update_auto = atoi(getenv("RS_UPDATE")) != 0;
    ui.update_next_check = SDL_GetTicks() + 5000;
    fprintf(stderr, "radioscan v" RS_VERSION ": update check %s, from %s\n", update_auto ? "on" : "off", update_asset());
    fprintf(stderr, "radioscan: audio %s at %d Hz, %d frames/buffer\n", audio_ok ? "open" : "FAILED", audio_rate, buffer);
    ui.running = 1;
    midi_set_host(&midi_clock);
    /* the clock out leaves as the sound is heard: the audio clock, else the device's buffer behind the synth */
    if (use_bio) bio_latency(); /* set as the device opened: again only if it changed */
    else clock_latency((float)(audio_latency >= 0 ? audio_latency : buffer) / audio_rate);
    /* brickio's MIDI reader and its clock (mclockio), and the bottom port as the Brick link: a Brick with a hub can
     * lead this one, its clock and (BRICK LINK) its sound (RS_MIDI=0: none of it) */
    if (!getenv("RS_MIDI") || atoi(getenv("RS_MIDI")) != 0) {
        midi_io_start();
        link_audio = midi_link_audio_on();
    }
    perf_log("START", "running after %.2f s", (perf_now_us() - ev_t0) / 1e6);
    ev("start (event times are seconds since the app started, as the performance log's)");
    while (ui.running && !got_signal) {
        SDL_Event e;
        Uint32 now = SDL_GetTicks();
        while (SDL_PollEvent(&e)) on_event(&e, now);
        midi_drain();
        if (use_bio) bio_tick();
        held_keys_update(now);
        if (uap_menu_tick(now) == UAP_MENU_OPEN) {
            ui.menu_armed = 0;
            if (!use_bio) uap_open(0), toast("the audio pop-up needs brickio (RS_AUDIO_PATH=sdl)");
            else ev("audio pop-up opened");
        }
        logic_update(now);
        pads_flush(now);
        sync_poll(now_us());
        double f0 = mono_ms();
        render();
        present();
        perf_frame((uint64_t)((mono_ms() - f0) * 1000.0));
        leds_update();
        Uint32 spent = SDL_GetTicks() - now; /* ~30 frames per second, whatever the drawing cost */
        if (spent < 33) SDL_Delay(33 - spent);
    }

    ev("quit");
    rec_shutdown(); /* a recording's files finished */
    midi_io_stop(); /* the clock, the readers, the link's sound, and the bottom port given back */
    sync_close();
    save_settings();
    pads_flush(0);
    if (use_bio) ua_stop(); /* brickio's SUMMARY into the log, the system put back, the driver's safety net cleared */
    ev_flush();
    ringleds_close();
    perf_close();
    pthread_mutex_lock(&dev_mx);
    if (adev) SDL_CloseAudioDevice(adev);
    adev = 0;
    pthread_mutex_unlock(&dev_mx);
    stream_destroy(st[0]);
    stream_destroy(st[1]);
    stream_destroy(st_next[0]);
    stream_destroy(st_next[1]);
    synth_destroy(syn);
    SDL_Quit();
    return update_status()->state == UP_INSTALLED ? RELAUNCH_STATUS : 0; /* launch.sh starts the new version */
}
