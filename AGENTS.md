# AGENTS.md

RadioScan is a two-voice internet-radio synthesizer for the TrimUI Brick, Brick Hammer and Brick Pro running
MustardOS (Allwinner A133P: four Cortex-A53 cores, 1 GB, a 1024x768 screen), ported from the Miyoo Mini Plus
version (sydilaxe/Miyoo-RadioScan-dev) the way Columbia Street and Jaffedrone were
(sydilaxe/Trimui-Columbiastreet-dev, sydilaxe/Trimui-Jaffedrone-dev).

`make` cross-compiles `build/trimui/radioscan` with zig (aarch64, glibc 2.28) against a stand-in for the device's
SDL2 (`lib/brickio/tools/mksdlstub.py`; the headers are in `third_party/SDL2-2.30.9-headers`). `make package` zips it as
`build/RadioScan-mustardos.muxapp`, the only package built, holding the app folder (`Apps/RadioScan` in this repo)
as `RadioScan/` plus `mustardos/` (`mux_launch.sh`; `wake_screen.sh`, run through `RS_SCREEN_WAKE` once the window is
up, as the Brick Pro's screen can stay dark on MustardOS; the list glyph). One build serves all three devices. Only
MustardOS is built for: no TrimUI OS or Knulli packages. `make desktop` builds
for this computer against the system SDL2; CI runs its tests (`.github/workflows/build.yml`). Without zig on the
path, `pip install ziglang==0.14.1`.

`mux_launch.sh` holds MustardOS's idle off while the app is open (its Idle Mute would stop the sound two
minutes after the last press): `idle_inhibit` re-set every 2 s and `caffeine`, given back on exit. The block
is the same in Jaffedrone, Columbia Street, HI5, RadioScan and Conduit; keep the copies the same.

`lib/brickio` is a copy of sydilaxe/Brickio-dev's `src/` (the version in `lib/brickio/BRICKIO_VERSION`), the
TrimUI apps' shared USB audio (`usbaudio`, `duplex`, `aring`), MIDI reader (`midi`), musical clock (`mclock`,
`mclockio`), Brick link (`link`, `linkpos`, `blinkauto` and `blink*` for the leader's sound), Wi-Fi sync (`sync`),
audio clock (`aclock`) and performance log (`perflog`). Never edit it here: change Brickio-dev, then refresh the
copy with its `tools/brickio-sync.sh <ref> lib/brickio`, so Columbia Street, Jaffedrone, Conduit and RadioScan stay
the same. The app's own MIDI (`src/midi.c`: notes, bend, CCs, the SETUP page's clock settings) is named apart
from brickio's (`midi_io_start`, `midi_set_host`).

The app's own code is split as Columbia Street's is, sharing `src/app.h` (the types, the state and the functions that
cross files, grouped by file): `src/main_trimui.c` (the platform layer: the screen, SDL's input, setup and `main`),
`src/ui.c` (the `ui` state, the overlays and what every button does), `src/page_front.c` (PLAY, the front page: the stations, the macros, the scenes, and a voice's station list),
`src/page_play.c` (RINGS, PLAY's second view, `ui.rings`, and RAW),
`src/page_edit.c` (the EDIT pages and the audio pop-up), `src/page_radio.c` (the RADIO page: its views, groups,
RECENT, find and moving stations), `src/check.c` (the station check), `src/gfx.c` (drawing), `src/audio.c` (the live input,
`make_sound`, the callbacks and the sound devices), `src/settings.c` (settings.cfg, the stations, the scan),
`src/logic.c` (tempo, Wi-Fi sync, radio scan, the sticks and lights), `src/midimap.c` (the CC map and learn),
`src/scenes.c` (snapshots, undo / redo with the single-setting watcher, the eight scenes, their sequence and the scene
morph, `scenes.txt`, and the eight starting points that show off the macros), `src/page_scenes.c` (the
SCENES page), `src/page_popup.c` (PLAY's settings pop-up, START + A), `src/page_steps.c` (the step editor, START + Y), `src/page_pads.c` (the
eight pads: cutting and keeping them, `pads/1.wav` to `8.wav`, and their pop-up, START + X), `src/help.c` (help, MENU + Y, laid out as
Jaffedrone's: the selection and what it does, then the buttons; and the question before quitting), `src/rec.c`
(recording to WAV, and Record Back's ring: the callback only copies into lock-free rings, a writer thread writes the
files) and `src/main_test.c` (`--render` and the test modes; `--featuretest` covers undo (single settings
too), scenes on the bar, the sequence, the morph, freeze, the held moment, the pads, the strings, hops, favourites, the macros, the input followers, mutation and the starting points, recording and Record Back, the pop-ups,
the RADIO views, find, moves and the station check, HLS's playlists and TS, help and quit). A function or variable stays `static` unless another file uses it.
The 640x480
pages are drawn into a software surface as on the Miyoo and scaled to the screen with an SDL2 renderer; the TrimUI's
buttons come in as MustardOS's "muOS-Keys" joystick (any other controller is ignored), with the Brick or
Brick Pro numbering told apart by the controller's product id, else MustardOS's board name (`RS_JOYMAP` remaps
them); the sound goes through brickio's `usbaudio` (`bio_process_mc`, every channel: brickio 0.7's `process_mc`), routed by
`src/route.c` on brickio's routing page (`uaroute`, the same page in every app: lanes VOICE A, VOICE B and MORPH,
presets OFF, STEMS and TWO OUTS, kept in `routing.txt` beside `settings.cfg`; settings.cfg's old `multichannel`/`in_a`/`in_b`
are read once into it). OFF is the old stereo path: the mix on the Out Channels pair and the input from the In
Channels pair; STEMS puts voice A on 3-4, voice B on 5-6 and the morph output from `synth_set_stems` on 7-8, each lane
in the mix too; TWO OUTS puts voice B on 3-4 and out of the mix (`rt_lanes_leave`, `synth_set_leave`: with none out the mix is the same to the bit). The SETUP page's Routing row and the pop-up's ROUTING row open it (A). The
main thread publishes the routing (`UarBox`, in `rt_changed`/`routing_load`) and the pop-up's pairs
(`route_update`); the callback follows it with a 10 ms dip (`UarFollow`) and resolves the plan for the interface
each callback (`uar_resolve`): it never waits, allocates or logs. `radioscan --routetest` checks the presets, the
inputs, the legacy settings and that OFF gives the same samples as the stereo
path. The engine's five macros (`P_M_*`) and two input followers (`P_F*`, fed by `follow_feed` in `audio.c` from SETUP's
Follower In rows) play over the top of the settings in `lfo_apply`, as the LFOs do. The settings pages keep a
section's main settings up and the rest under its MORE row (`grid_section`, `ui.more`'s bits, the `MS_*` sections: a new setting goes under MORE unless it is
one of the few that shape the sound; about eight a voice stay up) and leave out idle rows. SETUP opens one section at a time (`ar_section_open`): what is set once and left goes there, never on a playing page. See `param_shown`, `param_idle` (`grid_all` shows everything, for the tests).
The settings pages are two-column grids (`build_grid`: voice A left, voice B right on VOICES, RHYTHM and MOD;
the clock-out and MIDI-clock params are SETUP rows, `ar_param`); `radioscan --uitest` checks them and PLAY's ring grid. The buttons go through brickio's `padnav` (`ui.nav`): it paces held buttons' repeats (`held_keys_update`) and says when L2 or START was tapped alone (grab, start / stop); RadioScan's `B_*` buttons are `PN_*` in the same order. A USB interface's output takes over and its input
is the live feed `input://` (the INPUT station; `link://`, BRICK LINK, is a leading Brick's sound), conditioned by
the SETUP page's input stage (gain, channels, hum notches, low cut, gate) in `live_prepare`. Holding MENU opens brickio's audio pop-up (`uapanel`, the same in every app: devices, buffer, latency test, audio mode, driver), with the input stage as its own rows (`pop_rows`); a tap of MENU counts on release (twice quits). `RS_AUDIO_PATH=sdl`
keeps the old SDL-only path (`audio_cb`, no input) working; the whole-app test runs both. `ua_pin` (first in `main`,
for the app run only, never the test modes) also starts brickio's audio mode (`tune`) and loads its newer USB audio
driver (`kdrv`, `snd-usb-audio-bk.ko` from `lib/brickio/kmod`, shipped in the package beside the binary). RadioScan
needs Wi-Fi the whole time: it sets `RS_WIFI=1` before `ua_pin` and never calls `ua_wifi(0)`. `ua_stop` must run
however `main` ends (it is also registered with `atexit`): the driver's safety net counts a run that never gets
there as a crash and turns the driver off (`driver-off.txt`). Everything else (the synth in `src/dsp.c` with `src/hold.c` (a moment held as a spectrum, for Freeze As) and `src/pads.c` (finding the words and hits, pad files), `src/dial.c` (the static between stations: `dial_update` in `logic.c` says how far off its station a voice is), streams, stations, Wi-Fi sync, the updater) is shared with
the Miyoo version: keep it the same so changes can be carried across in either direction. HLS (`src/hls.c`: playlists, the TS demuxer; `stream.c` fetches the
segments over kept connections (one for the playlists, one for the segments and keys), brickio's `http_open_keep` (`https.c`; a station's connection is `lenient`, the updater's never), AES-128 through Mbed TLS) and reconnecting are in the shared stream code too. The stream decoders (`src/decode.c`: minimp3,
faad2 for AAC, stb_vorbis and libopus for Ogg, with its own ADTS and Ogg page readers) came after the split from the
Miyoo version, with the GPL-3.0-or-later license faad2 brings (`LICENSE`); the decoder libraries are in
`third_party/` (faad2's `libfaad`, the decoder sources of Opus listed in `third_party/opus/SOURCES`, `stb_vorbis.c`),
built into `libcodecs.a`. `radioscan --decodetest` checks them on `tools/mkcodectest.sh`'s files; CI plays `tools/fake_icecast.py`'s streams
(MP3, AAC, Ogg, HLS of each kind, and one that drops). New stations for existing lists go in
`Apps/RadioScan/stations-new.txt` with its `# set=` number raised (they join a user's `stations.txt` once). The updater differs in
one place: it fetches the release file `RadioScan-mustardos.muxapp`.

`src/midi.c` is USB MIDI on brickio: notes, bend and CCs queued for the main thread (the CC map and MIDI learn,
`midimap.txt`, are in `midimap.c`), and the SETUP page's clock settings applied to brickio's `mclock`, which follows
and sends the clock through the main program's clock (`MidiClock`, the same calls Wi-Fi sync makes). The clock link
between Bricks is brickio's `link.c` (started as "RS"), so the apps link to each other. `radioscan --miditest`
checks the notes, bend, learn, the clock and the link; `radioscan --inputtest` the live input's stage and feed.

`lib/brickio/perflog.c` (the performance log in `log.txt`, `RS_LOG`) and `Apps/RadioScan/sysinfo.sh`
(`sysinfo.txt`) are shared with HI5 (and `sysinfo.sh` with Jaffedrone); keep `sysinfo.sh` the same. So is `src/ringleds.c`, the Brick
Pro's lights. The audio callback only calls
`perf_audio_begin` / `perf_audio_end`; the event log is written out with each STAT line.

When you change a control or a screen, update the README's Controls section and the footer hints in `src/page_front.c`, `src/page_play.c` and `src/page_edit.c`.
When you change the input code, keep `radioscan --joytest` passing (it covers MustardOS's numbering too). When you change the updater or the package
layout, run the self-update test from the workflow (it serves the .muxapp with `lib/brickio/tools/fake_github.py`).

`make manual` (`tools/mkmanual.py`: python's `markdown`, printed by headless Chrome) turns README.md's sections for
players, with `docs/MIDI.md` after them, into `build/RadioScan-manual.pdf`; CI builds it on every run and attaches
it to each release beside the .muxapp. The README is the manual, so keep it true to what the app does.

The app updates itself from the latest GitHub release of this repo (brickio's `appupdate`, told by `src/update.c`; HTTPS through the Mbed TLS in
`third_party/mbedtls`). Releases are built as the version in their tag (`make VERSION=x.y.z`); `RS_VERSION` in
`src/update.h` is the version of untagged builds, and must be the tag's version before a release (CI checks).

The pads: `synth_pad_swap` (audio lock held) trades one pad's memory with the caller's, so the audio thread never
allocates or frees and the main thread owns what comes back; a pad swapped while it plays is eased over.

ENERGY (`P_ENERGY`; `energy_keeps`, `energy_hash` in `src/dsp.c`) works on each pulse as it comes and never writes to a rhythm; at 0 the
engine is sample for sample what it was, and draws the same random numbers. The anchor (`anchor_drop`, `anchor_back` in `src/scenes.c`) is a `Snap`, not saved.
One control for one thing: the dice are F1 / F2 and Y, not also a chord.

The steps (START + Y): `src/page_steps.c` is brickio's step editor (`stepedit`, `stepseq`) on the six rhythms. The engine
keeps an `SqLane` for each (`synth_steps`, `synth_set_steps` under the audio lock); `own` 0, the default, is the Euclidean
pattern, and the engine is then sample for sample what it was, random numbers too: keep it so. How many steps a rhythm
has stays its Steps setting. Anything that draws or counts a pattern asks `synth_hit` / `synth_hits`, never `euclid_hit`
with the params. The locks' slots (`SL_*` in `dsp.h`) are in saved files: add at the end. Scenes, undo and `settings.cfg`
keep them (`steps_print`, `steps_read` in `scenes.c`).
