# RadioScan

A rhythm instrument for the **TrimUI Brick**, **Brick Hammer** and **Brick Pro** (running
[MustardOS](https://muos.dev)) played with **internet radio** (or your own
**.wav files**). Two stations become two voices. Each voice is opened and closed by its own Euclidean rhythm, the two can
cross-modulate each other (vocode, FM, ring mod, spectral morph), and the result runs through a filter,
a wavefolder, echo and space.

![play screen](docs/play.png)

This is the TrimUI port of the Miyoo Mini Plus version ([Miyoo-RadioScan-dev](https://github.com/sydilaxe/Miyoo-RadioScan-dev)):
the same instrument and the same sound, on SDL2, with the 640x480 pages scaled 1.6x to fill the Brick's 1024x768
screen. What's new on the TrimUI: half the Miyoo's audio delay, a USB audio interface takes over the output while
it's plugged in and its **input becomes a live feed** a voice can play like a station, MIDI learn, and the Brick
Pro's sticks walk the stations and move morph and the filter, springing back or staying where they're left. The sound, MIDI, clock and Brick link are
[brickio](https://github.com/sydilaxe/Brickio-dev), shared with Columbia Street, Jaffedrone and Conduit. Settings and
station lists from the Miyoo load as they are.

**Latest release:** [v1.5.1](../../releases/tag/v1.5.1) · [all releases](../../releases) · each release has this
README as a PDF manual beside the package (`RadioScan-manual.pdf`)

## How it works

- **Two radio voices.** Each voice plays one station with one of five engines:
  - **LIVE:** the broadcast as it is (the default for voice A), with an optional sample-rate crush.
  - **LOOP:** a slice of the stream, replayed at the voice's pitch; every rhythm pulse restarts it (the default
    for voice B).
  - **WAVE:** a few milliseconds of the stream as a pitched waveform that keeps re-scanning the broadcast.
  - **GRAIN:** a cloud of grains from the last moments of the stream.
  - **PADS:** eight sounds cut from the stream at its words and hits, played in the voice's rhythm. See [Pads](#pads).

  LOOP, WAVE, GRAIN and PADS voices can play **forward**, in **reverse**, or **both** (a loop ping-pongs; grains go
  either way at random; every other pad is backwards). Loops can be up to 2.7 seconds long.

  A voice can also play a **live feed** instead of a station: **INPUT** is what comes in on a USB audio
  interface (a mic, a synth, a mixer's send), and **BRICK LINK** is the sound of a Brick this one follows over the
  USB link. Both are in the station list and every engine plays them: loop, stutter, vocode or morph the input with
  the radio on the other voice. See [Live input](#live-input).

  Each voice has its own **level**, **drive** and **pan**. **Focus** can make a voice listen only to speech or only to
  music; either voice can play any station. An optional **oscillator** (sine,
  triangle, saw or square) can be mixed into each voice for a cleaner tone or a carrier for cross-modulation.
  It's off by default; the radio comes first.
- **Two rhythms.** Each voice has a Euclidean rhythm that decides when it sounds: steps, pulses, rotate, rate
  and chance, and a gate shape (attack, length, release) from soft swells to sharp chops. With the rhythm off,
  the voice plays continuously. A third, **cross rhythm** brings the cross-modulation (morph, vocode, ring,
  FM) in on its pulses, with the same controls and gate shape; off, the cross stage stays on as set. All three
  rhythms are played directly on the RINGS page, as on hi5.
- **Stutter and glitch.** Each voice has a **stutter rhythm**, and so does the mix after cross-modulation and
  morph. On the steps it marks, the sound is chopped into 2 to 8 ratchets, in one of six modes:
  - **REPEAT:** the step's first slice, again and again.
  - **REVERSE:** every other ratchet backwards.
  - **RANDOM:** a random count, sometimes reversed.
  - **PITCH:** each ratchet higher (now and then lower), an octave over the step.
  - **DROPOUT:** some ratchets drop to silence.
  - **SCATTER:** latches a sample and plays fragments of it from anywhere, either way, at an octave down, as
    is, or up. Grabbing (tap L2) latches a new sample.

  A voice's stutter runs at its rate and opens the voice for the step; the cross stutter runs at the cross
  rhythm's rate. All work on any engine and turn on and off like the other rhythms. Tap tempo (SELECT) and Wi-Fi sync drive them all.
- **Cross-modulation.**
  - **Vocode:** A speaks through B, or B through A, with 5, 8, 13, 21 or 34 bands.
  - **FM:** one voice bends the other's pitch.
  - **Ring mod.**
  - **Morph:** blends the two voices' spectra from A toward B.
  - **Converse:** whichever voice is talking holds the floor and the other ducks. When the speaker pauses and
    the other station is talking, the floor passes over, so two broadcasts take turns like an overheard
    dialogue. It's made for two speech stations, but works on anything.
- **Sound.**
  - **Filter:** one knob from dark (low-pass) through open to thin (high-pass), plus resonance.
  - **Bass** and **treble** shelves.
  - **Drive** (warm saturation), **fold**, and **crush** (fewer bits, lower sample rate).
  - **Echo** (a dotted-eighth ping-pong), **space** (reverb) and **stereo width**.
  - **Mute** for each voice (L2 + A on PLAY, A on the MIX page); it fades rather than cuts.
  - **Volume**, a look-ahead **limiter** (push, release, ceiling), and a leveller (**auto level**) that keeps the
    overall loudness steady so the radio comes through clearly.
- **LFOs.** Each voice has two independent LFOs (MOD page): wave (sine, triangle, saw up, saw down, square,
  random, drift), rate (0.02 to 20 Hz, or **Sync** to a note value from 1/32 to 16 bars), depth and destination: the voice's pitch, level, pan, size, texture, drive
  or oscillator mix, or the shared filter, morph, fold, echo or space. Stepped waves glide a few ms so they don't
  click. They move the values the engine plays, never your settings, so turning one off puts everything back.
  A synced LFO takes its position from the clock the rhythms follow: tap tempo restarts it on the downbeat, Wi-Fi
  sync locks it to the lead unit, stopping the rhythms holds it, and its random and drift values come from the bar
  position, so synced units move together.
- **Radio scan.** An LFO sent to RADIO SCAN tunes its voice around the station list like a wave scanner: depth
  sets how far from the voice's own station it roams (a station or two either side at low depth, the whole list at
  full depth), the wave sets how (sine sweeps up and down the dial, random jumps), and the voice crossfades into
  each new station once it is playing (slower LFOs, longer fades, 0.3 to 4 s). A station that won't play is skipped.
  With scan off the voice glides back to its own station. The station name shows `~` while it is away.
- **Dial static.** The sound between stations: crackling static and a carrier's whistle that falls as a station comes
  into tune. See [Dial static](#dial-static).
- **Macros.** Five big controls (CHOP, DRIFT, DIRT, AIR, BLEND) on PLAY, each moving many settings at once, and
  eight starting points that show them off. See [Macros](#macros).
- **Input followers.** An input's level can move a setting or a macro, so a drum machine or a voice on the USB
  interface can play the radio. See [Live input](#live-input).
- **Mix.** One page of faders with live meters: each voice's level and drive, how loud each effect comes back
  (cross, shape, echo, space), the limiter and the master volume.
- **RAW.** Hold MENU + SELECT for the two stations exactly as they arrive, through one crossfader and nothing else:
  no engine, no effects, no leveller, limiter or dither. With the fader at one end, that station comes out
  sample for sample as it was decoded. In between it's a plain linear crossfade, which can't add up louder than the
  louder station, so nothing clips. See [RAW](#raw) below.
- **Stations.** About 50 are preloaded and you can add more three ways:
  1. Edit `stations.txt` on the SD card (`Name|URL|voice|music|sound`).
  2. Type a URL on the on-screen keyboard (RADIO page, **Y**).
  3. **Scan** the free [radio-browser.info](https://www.radio-browser.info) directory by genre, by name or at
     random, then audition results on either voice and save them (RADIO page, **R2**).

  HTTPS works through a built-in mbedTLS, along with ICY song titles, redirects, `.pls` / `.m3u` playlists and HLS
  (`.m3u8`).
- **WAV files.** A `.wav` file can stand in for a radio station on either voice. Copy files into the app's `wav`
  folder (`MUOS/application/RadioScan/wav/`) and they join the station list the next time RadioScan starts, named after the file
  (kind: sound). Pick one on the RADIO page with A or B like any station; a voice can play a station and the other a
  file, or both files. A file plays looped and goes through the same engines, rhythms, cross-modulation and effects,
  and radio scan can land on it. Files elsewhere on the card can be listed in `stations.txt` as `file://wav/name.wav`
  (relative to the app folder) or `file:///mnt/SDCARD/path/name.wav` (absolute), or typed on the keyboard (Y).
  PCM 8/16/24/32-bit and 32/64-bit float at any sample rate, mono or stereo, are supported (compressed WAVs are not).
  The file is read from the card as it plays, so long files are fine.

## The screen

**PLAY**, the first page, is the whole instrument in three rows: the two stations (each voice's sound, engine, song
title and level), the five [macros](#macros), and the eight scenes. Between the macros and the scenes is the sound as
R2 plays it: the **morph** (from A to B), the **filter** (left of the middle darker, right thinner), the **fold** and the
**space**, each with a bar and its value as you hear it now, with the macros, the LFOs and the right stick in it. **RINGS**, one page on (START + R1), is the same
music from the inside: the rhythms, the stutters and the sound, live.

On RINGS:

- **Voice circles (left A, right B).** Each voice's waveform is wrapped around its circle like a polar
  oscilloscope, swinging out and in with the signal: faint and small inside for the raw broadcast, bright and wide
  outside for the voice as it sounds. Each is scaled to its own recent peak, so a quiet station still swings wide,
  and the outer one opens and closes with the voice's rhythm. Five dots underneath show how speech-like the
  station is.
- **Stutter rings.** Under each voice and under the centre, a stutter rhythm drawn geometrically: the pulses
  joined into a polygon that flashes when a step ratchets, with its mode and ratchet count beside it.
- **Rhythm rings.** Each voice wears its rhythm around its rim: coloured pulses, a white ring on the current step,
  and pulses/steps and the rate under the engine name. The cross rhythm circles the centre the same way.
- **Spectrum backdrop.** A soft frequency spectrum of the overall sound behind the circles. Its colour follows
  frequency, from indigo in the bass through rose in the mids to sky blue in the highs, hues kept apart from the
  voices' green and amber.
- **Converse.** The voice holding the floor gets a bright ring.
- **Centre.** The final sound, with the cross rhythm around it. The dot travelling over the top shows the morph
  position, from A on the left to B on the right. Underneath, each active cross effect is spelled out (like
  *A talks thru B*, *morph 40% to B*, *B bends A pitch*, *A talks, B waits*), with a bar showing its set amount
  and, brighter, how much of it the cross rhythm and the MIX return let through right now.
- **Five circles along the bottom:** *cross → filter → fold → echo → space*. Each grows the more it changes
  the sound.
- **Abstract forms.** The centre and the five stage circles are driven by the sound rather than drawn as a waveform:
  - Loudness swells the core.
  - Brightness adds petals (3, 5, 8, 13, 21) and spin.
  - Spiky sound sharpens the petals.
  - Attacks send out ripples.
  - In the fold circle the petals bend through the folder itself.

The EDIT pages (**RADIO, VOICES, RHYTHM, ENGINE, MOD, MIX, SCENES, SETUP**) hold every setting. A strip at the bottom shows the voices
and the five stages, with the stage you're editing ringed.

| | |
|---|---|
| ![rings](docs/rings.png) | ![a voice's stations](docs/tune.png) |
| ![engine](docs/engine.png) | ![rhythm](docs/rhythm.png) |
| ![radio](docs/radio.png) | ![sound gestures](docs/playmod.png) |
| ![mix](docs/mix.png) | ![mod](docs/mod.png) |
| ![raw](docs/raw.png) | ![scenes](docs/scenes.png) |
| ![pads](docs/pads.png) | ![setup](docs/midi.png) |

## Install

RadioScan is built only for MustardOS. Each release has one package, `RadioScan-mustardos.muxapp`, which works on
the Brick, Brick Hammer and Brick Pro.

1. Download `RadioScan-mustardos.muxapp` from the latest [Release](../../releases) (or the `RadioScan-mustardos`
   artifact of an [Actions build](../../actions)).
2. Copy it into the `ARCHIVE` folder at the root of the first SD card (SD1).
3. On the device, open **Applications → Archive Manager** and install it. It lands in
   `MUOS/application/RadioScan` (on SD2 if you have one, else SD1).
4. Turn Wi-Fi on, then open **Applications → RadioScan**. Press MENU twice to quit; hold MENU for the audio settings.

By hand instead: unzip the `.muxapp` (it is a zip) and copy its `RadioScan` folder into `MUOS/application/` on the
card. RadioScan reads MustardOS's own controller and tells the Brick from the Brick Pro by it, so the buttons are as
labelled whatever A/B layout MustardOS is set to; `log.txt` names the controller it found. On the Brick Pro the
screen can stay dark after an app opens under MustardOS (it plays, but nothing shows until the power button sleeps
and wakes the device), so once its window is up RadioScan runs `wake_screen.sh`, which does what MustardOS does on
waking: the framebuffer blanked and unblanked, and the saved brightness applied again. `RS_SCREEN_WAKE=` (empty) in
`mux_launch.sh` turns it off.

### MustardOS's idle

Two minutes without a press, MustardOS dims the screen, drops the processor to its slowest and, with
**Idle Mute** on (its default), mutes the sound; later it can put the device to sleep. Music goes on with
the hands off, so the sound would stop a while after the last press and come back with the next. While
RadioScan is open, `mux_launch.sh` asks MustardOS not to: it sets MustardOS's `idle_inhibit` (again every
2 s, as MustardOS's idle watcher clears it when the buttons go quiet) and its `caffeine` flag, and gives both
back when RadioScan closes. An empty file named `no_keep_awake` in the app folder leaves MustardOS's idle as
it is.

### Over Wi-Fi

With the TrimUI's SSH server on (on MustardOS, Secure Shell under Web Services), run this on a computer on the same
network:

```sh
curl -fsSL https://raw.githubusercontent.com/sydilaxe/Trimui-RadioScan-dev/main/install.sh | bash
```

The script finds the TrimUI by scanning the local /24 for an SSH server (dropbear first). It checks the installed
version against the latest [release](../../releases), and if the release is newer it copies it to
MustardOS's application folder. Your
`stations.txt` and `settings.cfg` are kept. Run it again any time to update. The address
that worked is saved in `~/.config/radioscan-trimui/host`. To skip the scan, set `RS_HOST`:

```sh
curl -fsSL https://raw.githubusercontent.com/sydilaxe/Trimui-RadioScan-dev/main/install.sh | RS_HOST=192.168.1.28 bash
```

`RS_USER` changes the SSH user (`root` by default). `RS_FORCE=1` reinstalls even when the version matches. Quit
RadioScan on the TrimUI before updating.

With the card mounted on a computer, `make install SD=/path/to/card` copies the built app into
`MUOS/application/`.

### Updating from the TrimUI

Once it's installed, RadioScan keeps itself up to date. A few seconds after it starts, it asks GitHub for the
latest release (retrying each minute, up to five times, while Wi-Fi comes up). When there's a newer one it asks
**A update and restart / B not now**. A downloads the release's package (about 1 MB) while the radio
keeps playing, checks every file, swaps them in and starts the new version. Your stations and settings stay as they
are. If anything goes wrong on the way, nothing is changed. B asks again next time you open the app. `RS_UPDATE=0`
in `launch.sh` turns the check off. An update replaces `launch.sh`, so set any of its switches again afterwards.

## Controls

**The pattern.** On PLAY, RINGS and the settings pages the buttons mean the same everywhere:

| Button | Means |
|---|---|
| X / B | more / less of what's selected |
| A | a switch: on / off, all / none, more / less of a section; on a station or a scene, play it |
| Y | the dice: something new at random (MENU + L1 takes it back) |
| L2 + … | the same button's second layer, finer or gentler: L2 + X / B fine steps or the gate, L2 + Y a nudge (a mutation; on a ring, a turn of its pattern), L2 + A a second switch (mute) |
| START + … | where you are: start / stop, pages, pop-ups |
| MENU + … | the app: undo / redo, record, help, the audio pop-up, quit |
| R2 + … | playing: the filter, morph, fold, space and ENERGY by hand, MIDI learn |

The lists (RADIO, SCENES, MIX) have buttons of their own, shown on their pages and in help (MENU + Y).

**PLAY** (the front page: the d-pad goes up and down its three rows, and along each)

| Button | On a station | On a macro | On a scene |
|---|---|---|---|
| A | its [station list](#station-list) | all or nothing | recall it, on SCENES' CHANGE line |
| X | louder | more | save the sound into it (press twice over a used one) |
| B | quieter | less | name it (a saved one) |
| Y | the dice: another station | the dice | clear it (press twice) |
| hold L2 + X / B | fine steps | fine steps | |
| hold L2 + A | mute / unmute | on BLEND: mute / unmute the cross-modulation | try the next [starting point](#starting-points) |
| hold L2 + Y | | a nudge | |
| START + A | its settings in a pop-up (see below) | the settings it moves: **BLEND** has the morph, vocoder, FM, ring mod and the cross rhythm | |
| START + B | its ring, on RINGS | the RINGS page | the RINGS page |

On the Brick Pro the right stick's up / down plays the selected macro and across the one to its right (marked < >); on BLEND,
across is the **morph**. On the stations and the scenes the stick is the morph (across) and the filter (up / down).

<a id="station-list"></a>**The station list (A on a station)** picks what one voice plays without leaving the page, while everything plays on. It
opens on your **FAVOURITES** (on ALL if you have none yet); left / right change to **RECENT** and **ALL**. Up / down go
through it (L1 / R1 ten at a time), **A** plays the station and closes the list, **X** plays it and stays, so you can try
several, **SELECT** makes it a favourite or not, and **B** closes. A station comes in when Station Hop says.

**RINGS** (START + R1 from PLAY, START + L1 back)

The six rhythm rings are played like hi5's pattern cells. The d-pad moves round them as they sit on screen: voice A,
the cross and voice B along the top, each one's stutter ring under it. The selected ring is outlined, and every change
shows its pattern briefly, like `A  E(5,8) >2  1/8`.

| Button | Action |
|---|---|
| D-pad left / right | the ring beside: voice A, cross, voice B (round from one end to the other) |
| D-pad up / down | the ring above or below: a voice's (or the cross) ring, or its stutter |
| X | more pulses |
| B | fewer pulses, wrapping back to all |
| A | rhythm on / off (off = the voice plays continuously; a stutter off never ratchets) |
| Y | the dice: a new random pattern (on) |
| hold L2 + Y | turn the pattern a step (rotate) |
| hold L2 + up / down | steps |
| hold L2 + left / right | rate: jump between 1/4, 1/8, 1/16 and 1/32 (right = faster; every rate is on the RHYTHM page) |
| hold L2 + X / B | gate length longer / shorter (a stutter: more / fewer ratchets) |
| hold L2 + A | mute / unmute the selected voice, or the cross-modulation on the cross ring (on a stutter ring: its mode) |
| D-pad down from a stutter ring | the five stages (cross, filter, fold, echo, space): left / right between them, X / B its main amount, Y dice, up back to the rings |
| hold L2 + Y on a stage | mutate it: a small random nudge to each of its settings; held, it keeps going, so the sound wanders (one undo for the whole hold) |
| START + A | the selected ring's or stage's settings in a pop-up (see below) |
| START + B | the selected ring's section on RHYTHM instead (the cross rings: at the bottom) |

**On PLAY and RINGS both**

| Button | Action |
|---|---|
| hold L2 + L1 / R1 | freeze voice A / B: it loops the last bar it heard, or holds this moment ([Freeze As](#freeze)), and lets the radio go (again: back to the radio) |
| tap L2 | grab a fresh slice for the selected voice (both voices when the cross rhythm is selected); a voice on PADS cuts new pads |
| hold R2 + D-pad | up/down: filter brighter / darker; left/right: morph toward A / B |
| hold R2 + X / B | fold more / less |
| hold R2 + Y / A | space less / more |
| R2 + L1 / R1 | [ENERGY](#energy) down / up (held: on and on) |
| R2 + SELECT | hop both stations |
| R2 + F2 | mute / unmute the cross-modulation (vocoder, FM, ring mod, morph, converse); on the Brick Pro, R2 + the right stick's click |
| F1 | new Euclidean patterns on all six rings, new steps on one with [its own](#steps) (each stays on or off as it was) |
| F2 | dice on every voice and engine setting |
| L2 + F1 / F2 | Brick Pro: put back what the left / right stick moved (L2 + the stick's click; see [the sticks](#brick-pro-the-sticks)) |
| L1 / R1 | pitch down / up an octave (LOOP, WAVE, GRAIN and PADS voices, a held moment, and the strings) |
| SELECT | tap tempo |
| START | start / stop (any screen; see below) |
| START + up | drop the [anchor](#energy): the sound as it is now, to come back to (any screen) |
| START + down | back to the anchor, on the next bar line (any screen) |
| START + X | the [pads](#pads) (any screen) |
| START + Y | the [step editor](#steps), on the selected ring (any screen) |
| START + L1 / R1 | previous / next page (any screen): from PLAY, R1 goes to RINGS and then EDIT's RADIO, L1 to SETUP |
| hold MENU + START | clean slate (any screen): both voices plain LIVE feeds, no effects |
| hold MENU + SELECT | RAW in / out (any screen): the two stations untouched, with a crossfader |
| hold MENU + L1 / R1 | undo / redo (any screen): a setting you changed, the dice, F1 / F2, a clean slate, a scene, a new pattern |
| hold MENU + A | record the output (any screen; see [Recording](#recording)); again to stop |
| hold MENU + Y | help for the screen you're on (any screen): what's selected and what it does, then the buttons; up / down scroll, left / right turn a page, any other button closes |
| hold MENU | the audio pop-up (any screen; see below) |
| tap MENU | quit: it asks first (A leaves; B, X, Y or MENU stay). A tap counts as it's let go |

<a id="energy"></a>**ENERGY (R2 + L1 / R1; RHYTHM → Energy; MIDI CC 92)** is one control over all the rhythms, from -100% to +100%, and 0 leaves
them as they are. Going down, the 16ths thin out first and then the offbeats, until only the beats are left (and each
rhythm's first pulse), the stutters go (all of them by half way) and the filter closes a little. Going up, quiet pulses come in between the
others, more of the steps between the beats ratchet, and it drives harder. It changes the same steps every four bars, so it stays a pattern, and your
rhythms are never rewritten: back at 0 they are what they were. A rhythm that is off stays off. The top line shows it
when it isn't 0. The dice leave it alone, a scene keeps it, and a clean slate puts it to 0.

**The anchor (START + up, START + down)** is a place to come back to. Drop it on a sound you like, then go anywhere:
stations, dice, macros, scenes. START + down brings everything back on the next bar line (at once while stopped), and
again, if you've changed nothing since, takes you out to where you were. The top line shows *anchor* while there is one.
It lasts until you quit or drop another; to keep the sound, save it in a scene.

**The pop-up (START + A):** settings over the page, while it plays on. For a voice, on PLAY or its ring, they are
**Station** (A opens the station list), **Engine**, its size, **Level** and **Pitch**, and a **more ...** row: A on it
opens the rest, the voice's other settings, its rhythm and its LFOs. A stutter ring has the stutter and its rate, the
cross ring the cross effects and the cross rhythm, a stage its own settings and its return level. A macro on PLAY has the settings it plays over. The d-pad moves round them, X / B change
the selected one (hold L2 for fine steps), Y rolls the dice on its section (MENU + L1 takes it back), and A (or
START + A again, or a tap of MENU) closes it.

**EDIT** (RADIO, VOICES, RHYTHM, ENGINE, MOD, MIX, SCENES, SETUP)

| Button | Action |
|---|---|
| L1 / R1 | previous / next page |
| D-pad | move round the page: up / down a setting, left / right the other column (RADIO: up / down a station, left / right a group, L2 + left / right the view) |
| X / B | the selected setting up / down (held: it keeps going); hold L2 for fine steps |
| tap L2 | grab a fresh slice for the voice of the selected setting (both when it isn't a voice setting); on RADIO it sets the station's kind, on SETUP it does nothing |
| Y | roll the dice on the selected section (one column's: voice A's or voice B's), the rows under its *more ...* too |
| hold L2 + Y | mutate the selected section: a small random nudge to each setting; held, it keeps going (one undo for the whole hold) |
| A | open the selected section's **more ...** rows, or close them (see below); on a Station, its [station list](#station-list) |
| F1 / F2 | new Euclidean patterns / dice on the sound, as on PLAY (L2 + F1 / F2: put back what a stick moved) |
| SELECT | tap tempo |
| START | start / stop |
| START + A | back to PLAY or RINGS, whichever you came from (on RINGS, to the ring of the rhythm setting that's selected) |
| START + L1 / R1 | previous / next page, PLAY and RINGS included |
| R2 | MIDI learn on the selected setting (VOICES, RHYTHM, ENGINE, MOD and MIX): move a knob and it's that setting's CC; R2 again cancels, X while learning leaves the setting with no CC |
| hold MENU + START | clean slate (see below) |
| hold MENU + L1 / R1, A, Y | undo / redo, record, help, as on PLAY |
| hold MENU | the audio pop-up (see below) |

**More rows:** each section shows the few settings that shape the sound most, then a **more ...** row where it has
others. A opens them and the row says **less**; A again puts them away. RadioScan remembers which are open. A setting that does nothing as things are set
isn't shown: a rhythm's or stutter's settings while it's off, an LFO's while it has no destination (and its rate
while it's synced), the oscillator's mix while it's off, the strings' tuning and ring at 0, LIVE's size and direction, the vocoder's amount and bands
while it's off, FM's direction at 0, a follower's depth and speed with no destination, and on SETUP the clock-out
rows in STEREO and the MIDI clock rows while it's OFF. Turn the switch on and its settings come back. Where one voice
shows a setting and the other doesn't, the row stays with a gap beside it, so the two voices still line up.

**VOICES, RHYTHM, ENGINE and MOD** are in two columns. On VOICES, RHYTHM and MOD voice A is on the left and
voice B on the right, the same setting on the same row, so Left / Right flips between the two voices on one setting.
RHYTHM has the tempo and [Energy](#energy) along the top, then each voice's rhythm and stutter, and at the
bottom the cross rhythm (it brings the cross effects in on its pulses) and the cross stutter. ENGINE has the stages
in the order of RINGS' circles: the cross effects (vocode, FM, ring, morph, converse) and the shape stages on the
left, echo, space and width, then the [strings](#strings), on the right, then the pitch root and the five macros. MOD has each
voice's LFOs, the two input followers, Scan Among and Dial Static. A line under the columns gives the
selected setting's whole name and value, where the columns cut them short, and the right edge shows a long page: what's
on screen, a tick for each section, and the section you're in lit.

**MIX page:** faders in four groups: VOICE A and VOICE B (a level fader with a drive knob under it), EFFECTS
(cross, shape, echo and space return levels) and MASTER: **limit** (how hard the mix is pushed into the limiter,
0 to +18 dB, with a **release** knob under it), **volume** (with the output **ceiling** under it, -1 dB by default)
and **auto** (how much of the leveller is applied). Left / Right step through the controls
(each voice's drive knob comes right after its fader), Up / Down set the selected one (hold B for fine steps),
A mutes or unmutes the selected voice, and Y puts a control back to its default. Levels are shown in dB; the tick on each track is unity
(0 dB), and faders go up to +6 dB. Each meter shows its signal after the fader; the limiter's meter shows
how much it is turning the sound down. An effect's return level sets how loud it comes back, while its amount on
the ENGINE page still sets its character (echo feedback, reverb length, how hard the folder works).

**SETUP page:** what is set once and left: the sound devices, the live input, sync, clocks, recording and the sticks.
It is in sections, one open at a time: A on a heading opens it and closes the one before. Up / Down choose a row, Left / Right
change it, A runs a row's action (the latency test, record, the station check, the MIDI map back). **Output** and **Input**: AUTO (a USB interface
first, else the speaker and no input) or a device by name, kept across restarts and hot-plugs in `audio.txt`.
**Out / In Channels**: the pair of a multichannel interface (1-2, 3-4...). **Routing** (OFF by default, see
[Routing](#routing)): Left / Right choose a preset (OFF, STEMS, TWO OUTS), A opens the routing page, where voice A, voice B
and the morph output can have channels of their own. **Buffer**: AUTO (small, growing a step
if the output runs dry) or 64 to 2048 frames, kept for each interface. **Latency Test**: with a cable from the
output to the input, A measures the round trip. Then the live input (see [Live input](#live-input)): **In Gain**
(-24 to +24 dB, hold L2 for 1 dB steps), **In Channels Used** (STEREO, LEFT ONLY, RIGHT ONLY or MONO), **Hum Filter**, **Low Cut** and
**Noise Gate**, with a meter beside the heading, and **Follower 1 In** / **Follower 2 In** (the inputs of the
[input followers](#live-input)). **TIME**: Wi-Fi Sync (see [Wi-Fi sync](#wi-fi-sync)), Start/Stop Fade and Station Hop. **CLOCK OUT AND MIDI CLOCK**: Output, Clock On, PPQN and Pulse Width
(see [Clock out](#clock-out-mono--clock); the last three only with MONO + CLOCK), then MIDI Clock, Start/Stop, Start
Out, In Div and Out Div (see [USB MIDI](#usb-midi); not while MIDI Clock is OFF). **RECORDING**: Record (A), Rec Stems, Rec As Station and Record Back (see
[Recording](#recording)). **STATIONS**: Check Stations (A: try every station, see the RADIO page) and Station Lost
(WAIT or HOP, see "When a station drops"). **STICKS (BRICK PRO)**: Left Stick and Right Stick, SPRING BACK or
STAY (see [the sticks](#brick-pro-the-sticks)). X / B change a row too, as Right / Left. **MIDI Map** shows how many CCs are mapped (A: RadioScan's own
again) and **Log** sets `log.txt`'s level. Lines under the rows say what runs: DUPLEX or DIRECT, the hardware's
format, real-time priority, dropouts, and the Brick leading over the link. The page scrolls: a mark at the right
edge shows there are rows above or below.

**Audio pop-up (hold MENU, from any screen):** the same sound settings as every TrimUI app on brickio, over the
page that's showing, while the music plays on. Up / Down choose a row, Left / Right (or Y / X) change it, A runs
it, B or MENU closes it; START still starts and stops. **OUTPUT**, **INPUT**, **OUT CH** / **IN CH** and **BUFFER**
are the SETUP page's; on BUFFER, A keeps the buffer running now (AUTO's, after it grew for an
interface that needed more) as that interface's own. Under its **MORE** row (A opens it, B goes back) are **LATENCY** and what is set once: **AUDIO MODE** (the processor at full speed, interrupts off
the audio cores): OFF at once, ON from the next start. **DRIVER**: brickio's newer USB audio driver (NEW) or the
kernel's own (BUILT-IN), from the next start. **CLOCK**, **USB MIDI** and **IPAD USB** show when they
apply (below). Then **ROUTING** (the routing preset: Left / Right step it, A
closes the pop-up and opens the routing page) and the **LIVE INPUT** rows: gain, channels used, hum filter, low cut
and gate. To keep the pop-up short, only IN GAIN shows at first: A on it shows the input's stage (channels used,
hum filter, low cut, gate), and A again hides it. The
other choices are kept in `audio.txt` for the next time; `RS_TUNE`, `RS_DRIVER` and `RS_BUFFER` in
`launch.sh` still win. A tap of MENU is still the first half of quitting, now when it's let go.

<!-- brickio popup-rows: this text is brickio's (docs/popup-rows.md), the same in every app; change it there -->
**OUTPUT 2 to 4, INPUT 2 to 4, CLOCK, USB MIDI, IPAD USB and BRICK AUDIO** are rows of the audio pop-up that show only when
they apply, all but CLOCK on the page its **MORE** row opens (A; B goes back):

- **OUTPUT 2**, **OUTPUT 3** and **OUTPUT 4**, in the apps with a ROUTING page: up to three more USB interfaces joined to
  the first as one device, like an aggregate device on a Mac. Put them all on a powered USB hub in the top port and
  choose the second here; the row for the next one then shows. The first is outputs 1-2 (or as many as it has), and each
  of the others the ones after: its row says which, such as **OUT 3-4**. Four stereo ones are outputs 1 to 8. ROUTING
  then sends each part to any of them.
  - They are kept in time with each other, which makes the sound a little later (LATENCY on the same page counts it).
  - With one unplugged its parts go into the main mix until it's plugged in again. The others keep their outputs.
  - Several of the same interface work. If two or more are pulled out and put back they may change places: choose them
    again.
  - If the hub has no room for them all, the last ones play in 16 bits, and one that still doesn't fit says **not
    playing**.
  - Not yet tried on a Brick.

- **INPUT 2**, **INPUT 3** and **INPUT 4**, in the apps with a ROUTING page that take an input: the same for inputs. The
  first interface is inputs 1-2 (or as many as it has), and each of the others the ones after, such as **IN 3-4**.
  IN CH and the app's own input settings then have them all.
  - Set the interfaces to the same sample rate. One that can't run at the app's is converted.
  - One unplugged is silent until it's plugged in again. The others keep their inputs.
  - Inputs and outputs are chosen apart, so one interface can be both. Both ways on several at once may be more than one
    hub can carry.
  - Not yet tried on a Brick.

- **CLOCK**, for an interface with more than one clock source, such as the MCHStreamer: INTERNAL (its own) or ADAT
  (the clock on its ADAT input). **CLOCK ... NOT LOCKED** comes up when the chosen one has no signal: with ADAT, the
  device at the other end of the optical cable must be on and sending.
- **USB MIDI**, when the output is an interface with MIDI of its own: OFF leaves that interface's MIDI alone, notes and
  clock both ways. It is for one whose MIDI makes the sound stall, such as the bluebox. Other MIDI devices keep working.
- **IPAD USB** joins an iPad to the Brick's **bottom** USB-C port, with nothing to install on the iPad:
  - **RECORD**: the iPad records the app. Choose the Brick as the input in AUM, GarageBand or another audio app. The
    app plays on through its own output too.
  - **RECORD 4 CH** and **RECORD 8 CH**, in the apps with a ROUTING page: the iPad records outputs 1-4 or 1-8, each on
    its own, as ROUTING sends them, even with a stereo interface. That one plays outputs 1-2 only: a part sent to 3-4
    is heard there only if ROUTING keeps it in the mix.
  - **SAMPLE**: what the iPad plays is the app's input, in place of the interface's. Choose the Brick as the iPad's
    output.
  - **SAMPLE 4 CH** and **SAMPLE 8 CH**, in the apps with a ROUTING page: the iPad's channels are inputs 1-4 or 1-8,
    each one for ROUTING to pick, in place of the interface's inputs of those numbers. In AUM, send tracks to the
    Brick's outputs 1-2, 3-4 and so on.
  - MIDI goes both ways in either. Sound goes one way at a time, which is the port's limit.
  - The row says **plug in the iPad** until the iPad is there, then **iPad connected**. It is OFF each time the app
    starts. The clock link between Bricks uses the same port, so an app that has one stops following over it until
    this is OFF again.
  - Tried on a Brick Pro; not yet on a Brick or Brick Hammer.
- **BRICK AUDIO** plays one Brick into another, over the cable of the clock link: a powered USB hub in the **top** port
  of the Brick that sends, and the **bottom** port of the Brick that listens in that hub.
  - **SEND**: the app's output goes to every Brick listening. The app plays on through its own output too.
  - **LISTEN**: the other Brick's sound is the app's input, in place of the interface's.
  - The row says **link a Brick** until the other one is there, then the name of its app. Both need the same sample
    rate; the row says so when they differ, and nothing is played until they agree.
  - It is OFF each time the app starts. LISTEN and IPAD USB use the same port: turning one on turns the other off.
  - Not yet tried on two Bricks.

OUTPUT 2 to 4 and INPUT 2 to 4 are kept in `audio.txt` (`out2=<vendor:product>`, `in2=` and so on), and CLOCK and USB MIDI there for each interface:
`clock@<vendor:product>=internal` or `=adat`, and `midi@<vendor:product>=off`.
<!-- end brickio popup-rows -->

RadioScan has no BRICK AUDIO row: it takes another Brick's sound by itself, as the BRICK LINK feed.

**RADIO page:** the list can be shown four ways, changed with **L2 + left / right** and kept in `settings.cfg`:
**AS LISTED** (the order in `stations.txt`; left / right move a page), **BY KIND** (VOICE, MUSIC, SOUND, OTHER),
**BY FORMAT** (MP3, AAC, OGG, HLS, NOT HEARD YET, FILES for `.wav` files, LIVE for the input and the Brick link) and
**RECENT** (the last ten stations the voices played, newest first, kept in `settings.cfg`). Stations the last check
found dead (below) are in a **DEAD** group of their own at the end of BY KIND and BY FORMAT, marked DEAD. Grouped,
each group has a heading, the line under the page's title lists the groups with how many stations each has (the one
you're in lit), and **left / right jump to the previous / next group**. Up / down go through the stations past the
headings. **L2 + up / down** moves the selected station up or down the list itself (AS LISTED; the voices keep
their stations). **L2 + Y** finds a station: type part of its name and the list follows as you type; START closes
the keyboard, and L2 + Y, START again finds the next. **L2 + X** checks every station (again: stop; see below).
A station's format is what its URL says (`.m3u8`, `.aac`, `-aac`, `aacp`, `.ogg`, `opus`, `mp3`) until it plays,
then what it turned out to be, kept in `stations.txt` as `|aac`, `|ogg`, `|mp3` or `|hls` when the URL doesn't say; the
directory scan's stations come with the directory's word for it. A sends the selected station to voice A and B
sends it to voice B. Y adds a URL, X deletes
(press twice), a tap of L2 sets the station's kind (voice / music / sound), R2 scans the directory, and SELECT makes it a
favourite or not (an amber `*` beside it; kept in `stations.txt` as `Name|URL|category|fav`). **MOD → RADIO SCAN → Scan Among**
FAVOURITES keeps radio scan and the station hops (R2 + SELECT) to the favourites; ALL STATIONS uses them all.
The list comes with AAC and Ogg stations as well as MP3 (SomaFM, Radio Paradise, FIP, France Culture, Radio Swiss
Jazz and Deutschlandfunk in AAC; Nightride FM's channels, Nightwave Plaza and Deutschlandfunk in Ogg). As an update
never replaces your `stations.txt`, stations added in a new version come in `stations-new.txt` and join your list
once (`stations-added.txt` remembers which set it was, so one you let go of stays gone). Stations can be MP3, AAC (HE-AAC included) or Ogg Vorbis / Opus: the format is told from the stream itself, and
the status under a voice says which (`Playing AAC`) until a song title comes in (ICY titles, or an Ogg song's
ARTIST and TITLE). The directory scan lists stations in all of them.

**HLS (`.m3u8`):** the way many big broadcasters stream now. A master playlist's audio variant is chosen (the one
nearest 128 kbps without pictures, or its audio rendition), and a live list's segments are played one after another
from three back from the live end, the list read again as it grows: MPEG-TS with AAC or MP3 in it, packed AAC or MP3
(with their ID3 tags), plain or AES-128 encrypted. The status reads `Playing HLS AAC`. fMP4 segments and DRM (SAMPLE-AES
and the like) aren't played and say so.

**When a station drops:** a station that was playing and lost its connection (or whose server ended the stream) is
connected again by itself, after 1, 2, 4 and 8 s and then every 15 s, saying `Reconnecting in ...` under the voice,
while what it had buffered (up to six seconds) plays on. **SETUP → Station Lost** decides what happens if it doesn't
come back: **WAIT** for it (the default), or **HOP** on to the next station of the scan pool that isn't marked dead
after three tries (about 7 s), as a station hop (in time by Station Hop), and the one after if that won't play.
A station that won't play or keeps dropping, a voice's own or one radio scan tried, is left alone for a minute by
radio scan, the hops and Station Lost.

**Checking the stations (SETUP → Check Stations, or L2 + X on RADIO):** every station is tried in the background,
three at a time, while the voices play on: one that gets as far as playing is alive (and its format is noted), one
that fails or stays silent for 15 s is marked DEAD (`|dead` in `stations.txt`, the DEAD group on RADIO, `DEAD` on its
line). A `.wav` file is alive if it's there; INPUT and BRICK LINK aren't tried. A dead station that plays later (or
at the next check) is cleared. The RADIO page's top line shows the progress, and `log.txt` why each one failed.

**Station Hop (SETUP → TIME):** AT ONCE, NEXT BEAT, NEXT BAR or NEXT 2 BARS. Set to a line, a station
chosen by hand (the RADIO page, a hop, a scene) connects in the background while the old one plays on, then crossfades
in over 30 ms exactly on that line, so a change lands in time. A station that doesn't connect is let go and the old
one stays. While the clock is stopped a station changes at once.

<a id="dial-static"></a>**Dial Static (MOD → RADIO SCAN; MIDI CC 83):** what a voice hears between stations, from 0 (nothing,
the default) to 1 (static alone). It comes in while the Brick Pro's left stick or a RADIO SCAN LFO moves the voice from
one station to the next, and while a station you chose is connecting, so a change of station is a sweep across the dial
instead of a gap. Sweeping with the stick, the whistle falls and rises as each station goes by; as the new station fades
in, it falls to nothing. It goes into the voice like any broadcast, so LOOP, GRAIN, the rhythms and the effects all play
it. A hop on a beat or bar line keeps its old station clean up to the line, a station that failed stays silent, and RAW
never has it. Scenes keep it; the dice leave it alone and a clean slate turns it off.

<a id="freeze"></a>**Freeze (L2 + L1 / R1 on PLAY, or VOICES → Freeze):** the voice keeps what it heard and stops listening to its station: change station, scan or hop the other voice while this
one holds. LOOP and WAVE voices stop grabbing new slices. The dice leave
Freeze alone; a clean slate lets go. **Freeze As** (VOICES, under *more ...*) says what it keeps:

- **THE LAST BAR** (the default): the last bar it heard (0.25 to 5 s), looped with a crossfaded seam. The voice shows
  FROZEN over its ring.
- **THIS MOMENT:** the tone of the instant you froze it, a vowel or a chord, sustained for as long as you like without
  a loop to hear. On LIVE, Pitch and L1 / R1 play it as a note; the other engines play it as if it were the station. The
  voice shows HELD.

### Steps

**START + Y**, from any screen, opens the step editor over it while everything plays on: all six rhythms on one page,
each with its stutter under it. Each shows the Euclidean pattern it plays now. Change a step and the rhythm keeps the
rest of its beat and goes on from there, so there is no mode to switch first.

| button | |
|---|---|
| d-pad | up / down the rhythms, left / right along the steps |
| A | the step on or off (on a rhythm that is off: the rhythm on) |
| SELECT | the next lock: CHANCE, LEVEL, LENGTH, PITCH, PAD, WHEN; a stutter's CHANCE, RATCHET, MODE, WHEN |
| X / B | that lock up / down, for this step alone |
| Y | the dice: new steps |
| R1 | tap a step in as it plays |
| L1, held | erase the steps as they pass |
| L2 + left / right | turn the rhythm a step |
| L2 + up / down | longer / shorter (its Steps setting) |
| L2 + A | even again: the Euclidean pattern nearest to it (or, on an even one, its steps as they are) |
| L2 + Y | clear the step's locks |
| L2 + L1 / R1 | copy the step's locks / paste them (again: on every step that's on) |
| START | start / stop |
| START + Y, or MENU | close; RINGS goes to that rhythm's ring |

A lock is what one step does differently; `-` is as the rhythm is set. **LEVEL** and **LENGTH** are how loud and how
long it opens. **PITCH** moves the voice up to two octaves either way (not a LIVE voice: that one is the station as it
comes). **PAD** picks the pad (a voice on PADS). **WHEN** is which times round it plays: 1:2 is every other, 4:4 the
last of four, FIRST only the first since the start. A step with a lock has a dot in it.

On RINGS, a ring on its own steps draws them; Y rolls new ones, L2 + Y turns them, and X / B (pulses) leave them alone.
Pulses and Rotate leave the settings pages meanwhile. Undo takes an edit back, a scene keeps its rhythms' steps and
brings them in on the bar line, and `settings.cfg` keeps the ones that play.

### Pads

Eight sounds from the radio, shared by both voices. Set a voice's **Engine** to **PADS** (VOICES, or R2 in the pop-up)
and it plays them: each pulse of its rhythm plays the next one, and with the rhythm off they follow one another. The
first time, they're cut by themselves from what the voice has just heard.

**START + X**, from any screen, opens the pads over it while everything plays on:

| Button | Action |
|---|---|
| D-pad | the pads |
| A | play the pad, over the voices |
| L1 / R1 | cut and keep from voice A / voice B |
| Y | cut the last 4 s of that voice into every unlocked pad, at its words and hits |
| X | keep that voice's sound in this pad, and lock it: a LOOP voice's loop, or else the last 2 s |
| hold L2 + Y | put back the pads the last cut or keep replaced (again: the new ones) |
| SELECT | lock / unlock the pad: a cut leaves a locked one alone |
| R2 | that voice plays the pads, or goes back to LIVE |
| B, or START + X | close |

On a PADS voice, a **tap of L2** on PLAY cuts new pads too. Its settings on VOICES: **Pads** (ALL IN TURN, or one of
them), **Longest** (how much of a pad is heard; short is tighter), **Wander** (how often it jumps to any pad rather
than the next), Direction, and Pitch. MIDI CC 81 and 82 choose voice A's and B's pad.

The pads are kept on the card (`pads/1.wav` to `8.wav` in the app folder), so they outlast a lost station and
quitting, and a set can play from them with no Wi-Fi. You can put `.wav` files of your own there (16-bit, mono or
stereo, up to 2.7 s) while RadioScan is closed. There is one set of pads: a scene keeps which pads a voice plays,
not the sounds in them.

**SCENES page:** eight scenes, each a whole sound (every setting but the tempo, sync, volume and the SETUP page's,
plus the two stations and the octave), and a sequence of them, kept in `scenes.txt`.

| Button | On a scene | On a step of the sequence |
|---|---|---|
| A | recall it, on the CHANGE line | play the sequence from this step (again: stop) |
| X | save the sound into it (press twice over a used one) | the next scene for this step |
| B | name it (a saved one) | the scene before |
| L2 + X / B | | the step's length: 1, 2, 4, 8 or 16 bars |
| Y | clear it (press twice) | take the step out (the steps after it move up) |
| L2 + A | try the next [starting point](#starting-points) (the sound changes at once; X then keeps it in this scene) | |

The settings along the bottom: **CHANGE** (AT ONCE, NEXT BEAT, NEXT BAR, NEXT 2 BARS or NEXT 4 BARS: when a recalled
scene comes in while the clock runs), **GLIDE** (NONE, 1 BEAT, 1 BAR, 2 BARS, 4 BARS: amounts slide there from the
line, choices and stations switch on it), **LOOP** (the sequence goes round, or stops on its last step) and
**SEQUENCE** (A plays or stops it). The sequence starts on the next bar line and plays each step for its bars; a
start from the downbeat starts it again from step 1. Each recall can be undone (MENU + L1).

**Scene morph (the MORPH row under the settings):** the sound between two scenes. **MORPH FROM** and **MORPH TO**
choose the scenes (X / B step through the saved ones), **MORPH** is how far from one to the other (X / B, L2 for
fine steps; A jumps to the other end), and **MORPH CC** the MIDI CC that plays it from any page (CC 1, the mod wheel,
by default): X / B step it to a CC no setting has (or OFF), R2 learns it from a knob as on a setting. It's kept in
`midimap.txt` with the settings' CCs (a setting that learns its CC takes it over). On the Brick Pro, the right stick across moves it while the SCENES page is up (faster the further it's pushed;
it springs back or stays as SETUP's Right Stick says). Each setting is on its way from one scene's value to the other's
(a rate or size in even steps of its curve, a count rounded); a choice, the octave and each voice's station change
over at half-way (the station as a hop). The morph is played, not stored: its first move is one undo step (MENU + L1
brings back the sound from before it), and its moves after that make none until something else changes.

**Undo (MENU + L1 / R1):** 32 steps back. A setting you change, on any page, in a pop-up, with PLAY's gestures or a
MIDI CC, is a step: moving it on (a held button, a knob turned) stays one step until it rests for 1.5 s or you move
another one. So is what changes a lot at once: the dice (F1, F2, Y on a section), the anchor, a clean slate, a new
pattern, a recalled scene or a sequence started. Undo puts the settings and stations back as they were (the toast
says what: `undone: A Pitch`); redo goes forward again until something new is done.

**Help (MENU + Y, any screen):** as in Jaffedrone: the setting, ring, stage, station, scene or row that's selected,
with its value and what it does (on VOICES, Size, Texture and Direction say what they are on the voice's engine),
then the buttons of the screen you're on and those that work anywhere. Up / down scroll it, left / right (or L1 / R1)
turn a page; any other button closes it.

**Start / stop (tap START, from any screen):** stop fades all the sound out (the rhythms play on until it is
silent, then stop); start begins on the downbeat and fades back in. The fade time is **SETUP → TIME →
Start/Stop Fade** (cut, 0.5 to 16 s; 2 s by default). START only starts or stops when it is let go without another
button pressed, so START + L1 / R1 just changes page. The pages go round in a ring: PLAY and RINGS (RAW while RAW is on), then
EDIT's RADIO, VOICES, RHYTHM, ENGINE, MOD, MIX, SCENES and SETUP.

**Clean slate (hold MENU + START, from any screen):** both voices become plain LIVE feeds at unity level (no
pitch, crush, oscillator or drive, unmuted), the gate, stutter and cross rhythms are switched off (their patterns
are kept for when you turn them back on), and every effect goes neutral: cross-modulation, filter, EQ, drive, fold,
crush, echo, space and width, with the MIX returns at unity, the limiter's push off and every LFO's depth at 0 (so
radio scan stops and the voices glide home). Echo and reverb tails are cleared. Stations, volume, tempo, sync and the clock output stay. The sound fades out and back in over 10 ms, so it doesn't click.

### Macros

Five big controls that each move many settings at once, so one gesture changes the whole character of the sound. They
are PLAY's middle row, in ENGINE's MACROS section, on MIDI CC 75-79, and on the
Brick Pro's right stick (while one is selected on PLAY: up / down that one, across the one to its right, so one
stick plays two). At 0 a macro changes nothing; turned up it plays
over the top of your settings, as an LFO does, so your settings stay as they are and turning it back down puts the
sound back. They are saved, kept in scenes (so the scene morph and GLIDE sweep them) and undone like any setting.

| Macro | Turned up |
|---|---|
| **CHOP** | both voices' rhythms on (from 15%), their gates shorter and harder (attack, length and release cut), then from 45% their stutters on and coming in more and more often, every step at the top |
| **DRIFT** | a slow tape wobble that never repeats: each voice's pitch (up to most of a semitone), loop or grain size and pan, and the filter, a little differently on each voice |
| **DIRT** | drive, then fold, then from 40% the crush, and each voice's own drive |
| **AIR** | more echo, much more space, a wider stereo |
| **BLEND** | the voices into each other: morph toward B, converse, a little ring mod and FM |

The macros don't change Volume, the stations or the tempo, and the dice and mutation leave them alone; a clean slate
puts them to 0. An input follower can play a macro (see [Live input](#live-input)).

### Strings

Six tuned strings that whatever is broadcast sets ringing, so speech hums a chord and a drum strikes one. They come
before the filter. On ENGINE, or START + A on RINGS' filter stage: **Strings** is how much of them is heard,
and once it's above 0, **Tuning** chooses the chord and **Ring** how long they sound (0.1 to 12 s). They're
tuned to the Pitch Root and follow L1 / R1. MIDI CC 80 is Strings.

### Starting points

Eight sounds made to show what the macros do. Each tunes the two voices to the kinds of station it suits, a voice
(talk, news), music or a sound (drones, space), picked at random from your list, so each try is a little different;
where your list has none of a kind, that voice keeps its station. Start Here keeps both. A first start (no `scenes.txt`) finds them in the eight scenes, so A on the SCENES page plays
one; **L2 + A** on the SCENES page tries the next one at any time (MENU + L1 takes it back; X keeps it in a scene, and
saving your own sound over one gives the scene a name of its own).

| Starting point | Sweep | What you hear |
|---|---|---|
| Start Here | any macro | the default sound, every macro at 0, on the stations you have |
| Tape Ghost | DRIFT | two music stations: voice A live, voice B as a wide grain cloud, darker; from steady to a melting tape |
| Shortwave Chop | CHOP | a voice and music: busy 16- and 12-step rhythms, voice B looping; from long gates to stutters (reversing on A, pitching on B) |
| Numbers Station | BLEND | a voice speaking through a sound's waveform an octave down, crushed and dark |
| Cathedral Radio | AIR | music and a sound, both as slow grain clouds, B an octave down; from a small room to a nave |
| Broken Transmitter | DIRT | two voices, B as its waveform, a resonant filter and a dropping-out stutter; from warm to wrecked |
| Two Voices Talk | BLEND | two talk stations trading the floor, morphing into each other |
| Glitch Choir | CHOP | music and a sound as grain voices scattering in stutters; turn CHOP down and the glitch settles into a choir |

**Mutation (L2 + Y):** a gentler dice. On a stage on RINGS, or a section of an EDIT page, it nudges each setting a
little (an eighth of its range at most) and leaves the switches alone; held, it keeps nudging, so the sound wanders off
by itself. Let go when it's right; one MENU + L1 takes the whole hold back.

### Recording

MENU + A, from any screen, records what you hear to `rec/RS_<date>_<time>.wav` in the app's folder, 24-bit at the
engine's rate; MENU + A again stops. REC and the time show at the top of the screen. On the SETUP page, under
RECORDING: **Rec Stems** ON also writes voice A, voice B and the cross-modulation into files of their own beside it
(`_A`, `_B`, `_X`), sample for sample with the mix; **Rec As Station** (ON by default) adds a finished recording to
the station list (a sound, `file://rec/...`), so a voice can loop or slice it at once. **Record Back** (OFF, 15 s by
default, 30 s or 60 s) keeps that much of what you hear in memory all the time, so a recording starts that far back:
the moment you just heard, then on, in one file without a seam (the part from before the press in 16 bits; with Rec
Stems on, the stems too). It fills again after each recording. Leaving the app finishes the
file properly. The audio callback only copies into a ring; a thread of its own writes the card.

### RAW

Hold **MENU + SELECT** (from any screen) to hear the two stations untouched, with one crossfader between them.
Hold MENU + SELECT again to go back to the engine. The switch either way is a 10 ms crossfade, so it doesn't click.

| Button | Action |
|---|---|
| D-pad left / right | move the fader (hold B to move it slowly) |
| L1 / R1 | fade all the way to A / B, taking the fade time |
| A | fade across to the other side |
| Y | fade to the centre |
| D-pad up / down | fade time: cut, 0.5, 1, 2, 4, 8 or 16 s for the whole way across |
| hold L2 + up / down | the previous / next station on A |
| hold R2 + up / down | the previous / next station on B |
| START | start / stop (the engine underneath; RAW plays on) |
| START + L1 / R1 | EDIT (the RADIO page picks stations too); START + L1 / R1 from RADIO / SETUP comes back to RAW |

Each side shows its station, its song title, a meter of the stream as it arrives and how much the fader lets
through. Only the crossfade happens to the sound. At either end of the fader the other station is
silent and this one comes out sample for sample as decoded, when the station's sample rate matches the
output (48 kHz by default; a 44.1 kHz station is still resampled to fit the hardware). In between, the mix is
`A × (1 − x) + B × x`, eased over 5 ms so a jump doesn't click. The engine keeps running underneath, unheard, so the
tempo, Wi-Fi sync and every setting are just as you left them when you come back. Radio scan pauses while RAW is
on. RAW, the fader and the fade time are saved, so RadioScan opens in RAW if you left it there. RAW is stereo even
when the output is set to mono + clock.

### Brick Pro: the sticks

Both sticks **nudge**: pushed, a stick moves what it plays along its whole range, faster the further you push it,
and the centre means "no change". What happens when you let go is yours to choose on the SETUP page (**STICKS**,
kept in `settings.cfg`): **SPRING BACK** (the default) or **STAY**, for each stick. **L2 + a stick's click** puts
back what that stick moved in STAY, to where it was before its first push. Once you change it another way (a
station picked on RADIO, a knob, X / B), that is yours: the click leaves it.

The left stick walks the stations, like turning a tuning dial: **left / right for voice A, up / down for voice B**
(right and down go further down the station list, as on the RADIO page). Pushed all the way it walks six stations a
second, a light push one now and then, round the list (all stations, or the favourites by VOICES' Scan Among); the
name of the station under the stick shows as you walk. Rest the stick on one and the voice crossfades into it once
it is playing (walking straight past doesn't connect to every station on the way). Let go and, on SPRING BACK, the
voice glides back to its own station: it is radio scan played by hand, and nothing is saved. On STAY the station
you let go on becomes the voice's own. It takes over from a voice's RADIO SCAN LFO while pushed and works on every
screen, RAW included.

The right stick: **left / right moves morph toward voice A / voice B, up / down opens / closes the filter**; on PLAY's
macro row it plays two macros instead (up / down the selected one, across the one to its right; on BLEND, across stays the
morph). **R2 + its click** mutes the whole cross-modulation and brings it back. Pushed
all the way it goes from one end of the range to the other in two seconds. On SPRING BACK it plays them by hand
over the top of the settings and any LFO, and glides back when you let go: your settings don't change and nothing
is saved. On STAY it changes the settings themselves: they stay where you leave them, are saved, and MENU + L1
undoes them like any change. The centre of RINGS shows the morph as it plays. In RAW, left / right moves the
crossfader; on the SCENES page (with a morph to play), the scene morph; on PLAY with a [macro](#macros) selected,
up / down plays that macro instead of the filter (SPRING BACK: it goes back to where it was when you let go).

Clicking the sticks does F1 (left) and F2 (right): the Brick Pro's controller numbers its clicks where the Brick's
F1 and F2 are.

The same zip works on every Brick: the plain Brick and the Brick Hammer have no stick, and nothing changes for them.

### Brick Pro: the lights

On the Brick Pro RadioScan drives the lights one by one:

| Lights | Show |
| --- | --- |
| left stick's ring | Points where the left stick is pushed, brighter the further: green across (voice A), amber up and down (voice B) |
| right stick's ring | Points where the right stick is pushed: green toward voice A, amber toward voice B (morph), blue up and down (the filter) |
| top bar | A stereo level meter of the output, from the centre out: the left channel to the left, the right to the right, green rising to amber and red near full scale |
| under L1, R1 | Voice A's (green) / voice B's (amber) rhythm: a flash on each pulse; dark while that rhythm is off or stopped |
| under L2, R2 | The beat while the rhythm runs: a flash each quarter note, orange on the bar's first |
| F1, F2 | Voice A (green) / voice B (amber), as loud as it plays: they pulse with each voice's rhythm, fade with a stop and go dark when the voice is muted or in RAW. A press flashes the button white |

They come on with MustardOS's Brick Pro controller. When RadioScan
closes the lights go back to how they were. Settings in `launch.sh`: `RS_LEDS=0` leaves the lights alone,
`RS_LED_BAR=0` keeps the top bar dark, `RS_LED_BRIGHTNESS=1..60` (60 by default).

## USB MIDI

Plug a class-compliant MIDI keyboard or controller into the TrimUI's USB host port (the Brick's top USB-C). It
works from any page:

- **Notes:** channel 1 plays voice A's pitch, channel 2 voice B's. Middle C (60) is the voice's own PITCH, each key
  a semitone from it; with every key let go, the voice goes back to its PITCH. **Pitch bend** moves it up to two
  semitones either way; CC 120 and 123 let every key go.
- **CCs, on any channel:** 14-25 voice A's engine, pitch, size, texture, direction, focus, level, mute, pan, drive,
  oscillator and osc mix; 102-113 the same for voice B; 3 and 9 their rhythms on and off; 75-79 the five macros,
  80 the strings, 81 and 82 the pads, 83 Dial Static; 26-31, 85-90 and 114-119 morph, filter, resonance, FM, ring, converse, vocode, drive, fold, crush, echo, space, width, volume, tempo,
  bass and treble.
- **MIDI learn:** on any setting of VOICES, RHYTHM, ENGINE, MOD or MIX, press **R2** (the panel says *LEARN: move a
  CC*) and move a knob: that CC is the setting's now, and its only one. R2 again cancels; X while learning leaves
  the setting with no CC. The panel shows each setting's CC. The map is kept in `midimap.txt` in the app folder;
  **SETUP → MIDI Map** (A) or deleting the file puts RadioScan's own back. A CC a newer version adds (the macros'
  75-79) joins a kept map where that CC is still free.
- **Program change:** 1-8 recall the scenes 1-8, on any channel, when CHANGE on SCENES says, so a sequencer or a foot
  controller can switch them. (Some gear counts programs from 0: its 0 is 1 here.)

- **Clock** (SETUP, CLOCK OUT AND MIDI CLOCK): **MIDI Clock** picks which way it goes. **AUTO** (the default) sends clock (24 a
  quarter note), START and STOP to every MIDI port while the rhythms run, and follows a clock that comes in
  instead; **SEND** always sends and ignores one coming in; **FOLLOW** only follows; **OFF** neither. A clock coming
  in sets the tempo (a straight line through the last four beats of ticks, so USB's jitter averages out: within a
  few tenths of a millisecond at 250 BPM) and its phase is held on the sound as it is heard, as Wi-Fi sync does;
  START, CONTINUE, STOP and song position start, stop and place the rhythms. **MIDI Start/Stop** set to **IGNORE**
  follows the tempo only, so you start and stop RadioScan yourself. The clock going out is timed to the sound as
  it is heard (the audio clock, through whichever output plays it), so a drum machine lands on the beat, with USB
  audio on the same hub too. **MIDI Start Out** OFF sends the clock without START and STOP. **MIDI In Div** follows a
  clock at a ratio of its tempo (1/2: half time, x2: double) and **MIDI Out Div** sends one at a ratio of RadioScan's
  (1/4 to x4). Following a clock on AUTO, RadioScan passes it on to its other MIDI ports and the Bricks following
  it, from its own heard sound. Lost ticks are counted in `log.txt`.

[docs/MIDI.md](docs/MIDI.md) is the full MIDI implementation chart. `RS_MIDI=0` in `launch.sh` turns MIDI off;
`RS_MIDI_CLOCK=0` never sends clock and `RS_MIDI_FOLLOW=0` never follows it, whatever MIDI Clock says;
`RS_MIDI_RELAY=0` doesn't pass a followed clock on. The reader, the clock and the link are brickio's
(`lib/brickio`), the same code as Columbia Street, Jaffedrone and Conduit run.

## Linking Bricks over USB

Several Bricks can play in time with one, by cable, with no MIDI interface between them: the **leader** has a
powered USB hub in its **top** port, and each **follower** plugs its **bottom** (charging) port into the hub with a
data cable. The wiring decides who leads, and any number can follow (up to eight MIDI devices and Bricks on the
leader together). Columbia Street, HI5, Jaffedrone and Conduit link the same way, so a Brick running any of them can lead
RadioScan, or follow it.

Nothing to set up: RadioScan offers its bottom port as a "TrimUI clock link" (TrimUI's kernel has no USB MIDI
gadget, so the link is the apps' own), and a leader finds the Bricks on its hub within a second and sends them its
clock with START and STOP, plus where its sound is about 50 times a second. Each follower moves its own sound onto
that, measured by its audio clock, so they sound together within a tenth of a millisecond, at any tempo up to 250
BPM. A follower plugged in mid-song comes in at the leader's place; one set to MIDI Start/Stop IGNORE keeps the
leader's tempo and bar but is started and stopped by hand. A leader that follows a drum machine's clock passes it
on. `RS_LINK=0` in `launch.sh` leaves the bottom port alone.

The same cable carries the leader's sound: tune a voice to **BRICK LINK** and it plays what the leading Brick
plays (a leader running an app that sends it, such as Columbia Street). The SETUP page names the Brick sending.
`RS_LINK_AUDIO=0` doesn't offer it.

## Live input

Plug a USB audio interface into the top port (through a hub, with MIDI or a leading Brick's link beside it) and its
input becomes the **INPUT** station: a voice tuned to it plays the input live through its engine, rhythms, stutter
and cross-modulation, as it would a station. The interface's output takes over from the speaker as before. Both run
through brickio's USB audio: one interface both ways runs from one real-time thread (DUPLEX: one clock, no
cushion), else the input is resampled onto the output's clock. The interface runs on brickio's newer USB audio
driver where it can (SETUP's status line: `driver NEW`; see `RS_DRIVER` under [Settings](#settings)), in its own
sample format (`NATIVE`). A mono interface, or one channel chosen with **In
Channels Used**, plays on both sides.

**Hum.** Powering or charging the Brick while it's wired to other gear can make a ground loop: a steady mains hum
(50 or 60 Hz and its harmonics) on the input. Best is to stop it at the source: run the Brick on its battery, power
the hub (not the Brick) from the wall, or put a ground-loop isolator or a USB isolator in the audio or USB line.
What's left, the SETUP page takes off: **Hum Filter** 50 Hz or 60 Hz (your country's mains) puts narrow notches on it
and its next three harmonics (over 45 dB down, the music around them untouched), **Low Cut** (30 Hz by default, up to
240) takes rumble and DC, and **Noise Gate** (-72 to -30 dB) shuts what hum or hiss is left between phrases (2 ms
open, held 100 ms, closing over 80 ms).

**Input followers.** Two followers turn an input's level into movement: the louder it is, the further it moves a
setting. On SETUP, **Follower 1 In** and **Follower 2 In** pick what each one hears: **MAIN IN** (what voice A's INPUT
hears, after the input stage) or one channel of the interface, **IN 1** to **IN 8** (with In Gain; without a
multichannel interface IN 1 and IN 2 are the input's left and right). The row shows its level as it moves. On the MOD
page, each follower's **Destination** is what it moves: the filter, morph, fold, echo or space, one of the five
[macros](#macros), a voice's level, or a voice's pitch; **Depth** how far (negative moves it down: a voice's level with
a negative depth ducks it while the input plays, like a sidechain); **Speed** FAST (each hit), MEDIUM or SLOW (the
swell of a phrase). Like the LFOs they play over the top of your settings, and the followers are kept in scenes.

So a four-channel interface can bring four mono sources into the engine: two played by the voices (each voice's **IN**
on the routing page can be one channel), and two more driving it through the followers. A drum machine on IN 3
following into CHOP makes the radio stutter with the kick; a mic on IN 4 following into voice B's level, negative,
ducks the radio while you speak.

## Routing

RadioScan's routing is brickio's routing page, the same page as in TrimFX and the other TrimUI apps. Open it with A on
**SETUP → Routing** or on the audio pop-up's **ROUTING** row. Up / Down choose a row, Left / Right (or Y / X, A)
change it, B closes it, and MENU opens the audio pop-up over it. The page starts with **PRESET**:

- **OFF** (the default): RadioScan sounds and behaves as before on any interface. The mix goes on the Out Channels
  pair (1-2 unless chosen), and both voices' INPUT station hear the In Channels pair.
- **STEMS**, with a multichannel interface (an MCHStreamer over ADAT, a MixPre-6 II), gives every part channels of
  its own, for a mixer or a recorder:

| Out | STEMS |
|---|---|
| Out Channels (1-2) | the mix, as you hear it (every effect, volume, limiter) |
| 3-4 | voice A |
| 5-6 | voice B |
| 7-8 | the morph output: what the cross-modulation (vocode, ring mod, spectral morph) adds to the voices |

- **TWO OUTS**, for a voice on each of two stereo interfaces: voice A and the morph output are the mix on the Out Channels
  pair (1-2), with every effect; voice B is alone on 3-4 and out of the mix. The morph output
  is made of both voices, so with Morph or Vocode up some of voice B is heard on 1-2 in it.

**Up to four interfaces at once**, for a player, an effect or a mixer channel on each: put them all on a powered USB hub in
the top port and choose the second on the pop-up (hold MENU, **MORE**, **OUTPUT 2**), then the third and fourth on the
rows that show below it. The first is outputs 1-2, the second 3-4, the third 5-6 and the fourth 7-8. TWO OUTS is made for
two; for four, STEMS has the mix, voice A, voice B and the morph output on one each. A part whose interface isn't there plays
in the mix. Not yet tried on a Brick.

Under the preset, each lane (**VOICE A**, **VOICE B**, **MORPH**) has its own rows. **OUT** is the main mix only, a
pair or one channel. **IN** (the voices only) is the input its INPUT station hears: the main input, off, a pair (1-2 to
7-8) to its left and right, or one channel (1 to 8) to both sides. **MONO IN** sums a pair to one. Changing a row
makes the preset CUSTOM. On an output of its own, **IN MAIN MIX** says
whether a lane stays in the mix too (YES, the default) or leaves it (NO). One that leaves it is heard without the shared effects,
and a recording of the mix is without it (**Rec Stems** has it in a file of its own).

The voices and the morph output come from before the shared effects (filter, fold, echo, space, limiter): each
voice after its rhythm, drive, level, mute and pan, so 3-8 together are the engine's dry mix; FM bends the voice it
modulates, so it is heard in that voice. They follow **Volume** and the start / stop and clean-slate fades, and
fall silent in RAW. A lane whose channels the interface hasn't got stays in the mix only, and an input the interface
hasn't got is silent (the page says so). A change of routing dips the sound for 10 ms instead of clicking. Half a pair
(a 3-channel interface) gets the lane in mono.

The routing is kept in `routing.txt` beside `settings.cfg`, one line a lane (`VOICE A=in:3-4 out:3-4 keep`). The
first time, the old `multichannel`, `in_a` and `in_b` settings are read into it. Everything runs at 48 kHz.

## Wi-Fi sync

RadioScan shares its clock with other units on the same Wi-Fi network that speak the same sync protocol.
Set it under **SETUP → TIME → Wi-Fi Sync**:

| Setting | Behavior |
|---|---|
| AUTO (default) | Syncs whenever another unit is around; the lowest-numbered unit leads |
| LEAD | Always leads when present |
| FOLLOW | Never leads; waits for a leader |
| OFF | Runs alone and sends nothing |

The leader sets the tempo; tap tempo on the leader and every follower jumps to the new downbeat. Followers
nudge their clock speed by up to 3% to stay in phase. They line up what is heard, to within a millisecond or so:
each packet carries the time it was sent, so Wi-Fi delays and slow screen frames don't count, and units echo each
other's packets to time the trip. Older units of the sibling apps still sync, a few milliseconds less closely. Sync moves RadioScan's
two rhythms and the echo time; the radio streams themselves just keep playing. If the leader stops its
transport, followers stop too, each fading out over its own Start/Stop Fade time, and they fade back in when it starts.

The badge next to the tempo shows the state: an empty ring while searching, then *lead* or *follow* once
linked. Each unit sends 32 bytes ten times a second, so sync adds almost nothing on top of the two radio
streams. All units must be on the same network, and the network must allow devices to see each other. Guest
networks and some public Wi-Fi block this; a phone hotspot works well and also gives the radio its internet.

## Clock out (mono + clock)

As on HI5, RadioScan can lead other gear with clock pulses. Under **SETUP → CLOCK OUT AND MIDI CLOCK**, set **Output** to
**MONO + CLOCK**: the sound plays in mono on one side of the headphone jack and clock pulses on the other. Split
it with a stereo-to-two-mono cable and plug the clock side into a Pocket Operator, Volca or other sync input.

| Setting | Behavior |
|---|---|
| Output | STEREO (default) or MONO + CLOCK |
| Clock On | which side carries the pulses: RIGHT (default) or LEFT |
| PPQN | pulses per quarter note: 1, 2 (Pocket Operators, Volcas; the default), 4, 8, 16, 24 (DIN sync) or 32 |
| Pulse Width | 1 to 20 ms (5 by default) |

The pulses follow the same clock as the rhythms, so tap tempo, start / stop (START) and Wi-Fi sync carry
through: stopped, there are no pulses (while a stop fades out the pulses carry on, then stop with the sound). They leave with the sound, after the limiter's 1.5 ms look-ahead, so each
lands on its beat. In mono + clock every pan and stereo spread plays from the centre: each voice's Pan (and an
LFO on it), the grains' spread and Stereo Width. The settings are kept and come back with STEREO; their rows say
so. The clock side goes out without dither. Dice and the clean slate leave the output settings alone.

## Building

The TrimUI build is cross-compiled with [zig](https://ziglang.org) for aarch64 against glibc 2.28, linking a
stand-in for the device's own `libSDL2-2.0.so.0` (the device has the real one), as in the other TrimUI ports:

```sh
pip install ziglang==0.14.1     # or put zig 0.14 on the PATH, or pass ZIG=/path/to/zig
make package
# -> build/trimui/radioscan and build/RadioScan-mustardos.muxapp
```

`lib/brickio` is a copy of [Brickio-dev](https://github.com/sydilaxe/Brickio-dev)'s `src/`, the version in
`lib/brickio/BRICKIO_VERSION`: refresh it with Brickio-dev's `tools/brickio-sync.sh <tag or branch> lib/brickio`,
never by editing it here.

Desktop build for development (needs the SDL2 dev files, e.g. `libsdl2-dev`):

```sh
make desktop
RADIOSCAN_DIR=Apps/RadioScan ./build/desktop/radioscan
```

It opens a 1024x768 window, as on the Brick. Keyboard on desktop, the Miyoo's key layout:

| Keys | Buttons |
|---|---|
| arrows | D-pad |
| Space / L-Ctrl / L-Shift / L-Alt | A / B / X / Y |
| E / T | L1 / R1 |
| Tab / Backspace | L2 / R2 |
| R-Ctrl / Enter / Esc | SELECT / START / MENU |
| F1 / F2 | F1 / F2 |

On the TrimUI the buttons arrive as MustardOS's "muOS-Keys" controller, numbered as in its `device/tui-brick*`
maps (different on the Brick and the Brick Pro), with the d-pad as hat 0 and L2 and R2 as buttons; RadioScan reads it
alone and ignores any other controller (the TrimUI's own one underneath it). The Brick Pro's left stick (axes 0
and 1) sweeps the stations and the right one (axes 2 and 3) plays morph and the filter. If the numbering differs,
`RS_JOYMAP=A=1,B=0,...` in `launch.sh` remaps it; a button RadioScan doesn't know is noted in `log.txt` when
pressed. F1 and F2 are taken to be the two buttons after MENU: 15 and 16 on MustardOS's Brick controller, 16 and 17
on its Brick Pro one (the numbers MustardOS calls L3 and R3, so on the Brick Pro the stick clicks do F1 and F2), and
on the Brick Pro also 0 and 1, its lit function buttons; if they turn out different, the log names the button
pressed and `RS_JOYMAP=F1=..,F2=..` moves them.

### Layout

| Path | Contents |
| --- | --- |
| `src/main_trimui.c` | The platform layer: the screen (scaled from 640x480), SDL's input (MustardOS's controller, the Brick Pro's sticks), setup and `main` |
| `src/ui.c` | The pages' state, the on-screen keyboard, the scan lists, the update prompt, and what every button does |
| `src/page_front.c` | PLAY, the front page (stations, macros, scenes), and a voice's station list |
| `src/page_play.c`, `src/page_edit.c` | Drawing RINGS and RAW; the EDIT pages, MIX, SETUP and the audio pop-up |
| `src/page_steps.c` | The step editor's pop-up (brickio's `stepedit` on the six rhythms) |
| `src/page_pads.c` | The pads: cutting, keeping, their files and pop-up |
| `src/gfx.c`, `src/font.h` | Drawing into the page, and the font |
| `src/audio.c` | The live input stage, the voices' reads, the callbacks (brickio's and SDL's) and the sound devices |
| `src/settings.c` | `settings.cfg`, the stations and the directory scan |
| `src/logic.c` | Tempo, Wi-Fi sync, radio scan, the Brick Pro's sticks and lights, run once a frame |
| `src/midimap.c`, `src/midi.c` | The CC map and MIDI learn; USB MIDI on brickio |
| `src/app.h` | What the files above share |
| `src/dsp.c`, `src/hold.c`, `src/pads.c`, `src/stream.c`, `src/stations.c` | The synth, its held moment, the pad cutter, the streams and the station list, shared with the Miyoo version |
| `src/update.c` | Self-update: which release is RadioScan's and which files are yours; the rest is brickio's `appupdate` and `https` (the stations' HTTP too) |
| `src/route.c`, `src/ringleds.c` | The routing (brickio's routing page); the Brick Pro's lights |
| `src/main_test.c` | `--render` and the test modes CI runs |
| `lib/brickio/` | The TrimUI apps' shared USB audio, MIDI, clock, link and log (a copy; see above) |

### Releasing

Any of these builds, tests and publishes a GitHub Release with
`RadioScan-mustardos.muxapp` attached (notes come from
`.github/release-notes.md`). The release is built as the version in its tag (`make VERSION=1.2.3`), which the app
compares with newer release tags. The tag must look like `v1.2.3`. First set the new version in `RS_VERSION`
(`src/update.h`, also the version of untagged builds) and in the README's **Latest release** line, and merge that: CI
fails when the tag isn't that version, when the two differ, or when they are behind the newest tag.

- **Actions → build → Run workflow**, with a tag such as `v1.2.3` filled in.
- Push a version tag: `git tag v0.2.0 && git push origin v0.2.0`.
- Create a release on the GitHub website; the zip is added to it automatically.

### Testing without the internet

`tools/fake_icecast.py` generates a speech-like and a music-like MP3 stream and serves them the way Icecast
does: ICY metadata, a redirect, a `.pls` playlist, a fake directory, and optional HTTPS with a throwaway CA. With
ffmpeg on the path it also serves the music as AAC, Ogg Vorbis and Ogg Opus (`/music.aac`, `/music.ogg`,
`/music.opus`). `tools/mkcodectest.sh DIR` makes two-tone test files in each format, and
`radioscan --decodetest FILE FORMAT RATE SECONDS [SKIP] ...` checks the decoder on them (CI runs both).
`tools/gen_wav.py` writes test `.wav` files in each supported encoding.
`radioscan --render <seconds> <out.wav> [param=value ...]` runs both streams through the synth offline.
It reports level, the voice/music verdict for each stream, and DSP cost.

`radioscan --synctest LEAD|FOLLOW|AUTO [bpm] [seconds]` runs only the clock and Wi-Fi sync, then prints
whether it found peers, who led and how far apart the units ended up. Run two or more on the same network.

`radioscan --joytest` (desktop builds) drives the TrimUI's button, hat, trigger and stick numbers through SDL's
virtual joystick and checks what the app does with each, then does the same with a MustardOS Brick Pro controller.

`radioscan --ledtest [folder]` drives the Brick Pro's lights against a stand-in for the LED driver made in the folder,
and checks the rings, the level bar, the beat and that the lights are given back.

`radioscan --uitest` checks the two-column pages (every setting on one page once, voice B's beside voice A's, the
d-pad reaching every setting, X / B and L2's fine steps, the dice on one column's section, the clock rows on SETUP),
the front page and the station list, RINGS' d-pad round the six rings, with X, B, Y, A and L2 + A on a ring, START + A both ways, and that `settings.cfg`
keeps the page, the ring and each page's row.

`radioscan --featuretest` checks what plays and what is kept: undo, scenes, freeze and the held moment, the pads (cut at
known words, played, swapped without a click, their files), the strings' tuning, recording, the station lists and help.

`radioscan --routetest` checks the routing: the OFF and STEMS presets on 1 to 8 channel interfaces (a lane past
the interface's channels kept in the mix only, nothing written past them), mono and pair inputs, an input past the
interface's channels silent, the old `multichannel` settings read into the page, the hand-over of a new routing to
the audio thread and its dip, and that OFF gives exactly the same samples as the stereo path before it.

`radioscan --update [--force]` checks for a newer release and installs it into `RADIOSCAN_DIR`, the way the app
does. `lib/brickio/tools/fake_github.py` serves a local zip as GitHub's latest release, redirect and all; point
`RS_UPDATE_API` at it (`http://127.0.0.1:8766/latest.json`) to test an update without publishing one.

CI runs all of these on every push.

## Settings

All parameters are saved to `settings.cfg` in the app folder, and so is where you were: PLAY or EDIT, the page,
the selected ring and each page's selected row, so RadioScan opens where you left it. When a new
version changes the sound defaults, older settings keep their stations but start from the new sound.

`launch.sh` keeps all four cores online with the performance CPU governor while RadioScan runs (and puts the
governor back afterwards), as the other TrimUI ports do. It has a few optional switches:

- `RS_BUFFER`: one audio buffer size for every device, over the SETUP page's **Buffer** (1024 frames by default,
  about 21 ms, half the Miyoo's; 2048 if you hear crackle).
- `RS_SYNC_LATENCY`: the frames the sound driver holds before they're heard (`RS_BUFFER` by default). Change it
  only if Wi-Fi sync sounds early or late against another app.
- `RS_RATE`: engine rate (48000 by default; 44100 is a little lighter).
- `RS_AUDIO`: `internal` keeps the sound on the speaker and headphones; part of a device's name picks that device
  (the names are in `log.txt`). By default a USB sound card or DAC takes over while it's plugged in, and the
  speaker comes back when it's unplugged. The SETUP page's **Output** choice is kept in `audio.txt`.
- `RS_INPUT`: the same for the live input (`internal`: none).
- `RS_DIRECT=0`, `RS_DUPLEX=0`, `RS_PERIODS=3`, `RS_PIN=0`, `RS_CORES=out,in`: brickio's USB audio, for comparing
  (the shared ALSA path, no single-thread DUPLEX, a period more queued, no cores of their own for the audio threads).
- `RS_TUNE=0`: no audio mode. By default, while RadioScan runs, brickio puts the processor at full speed and keeps
  every interrupt but USB's off the two audio cores, and puts it all back when the app ends, however it ends.
  brickio's audio mode can also turn Wi-Fi off; RadioScan always keeps it on (the stations, Wi-Fi sync and the
  update check need it), whatever `RS_WIFI` says.
- `RS_DRIVER=builtin`: the kernel's own USB audio driver. By default brickio loads a newer one (Linux 5.15's, built
  for the Brick: `snd-usb-audio-bk.ko` in the app folder) and moves USB audio interfaces to it; any it won't take
  stay with the built-in one, and on any other kernel nothing changes. If a run with it doesn't end cleanly (a
  crash, the Brick frozen), the next start writes `driver-off.txt` saying so and uses the built-in driver from then
  on; delete the file, or set `RS_DRIVER=bk`, to try the newer one again. The SETUP page says which is in use.
- `RS_AUDIO_PATH=sdl`: the old SDL-only sound path (no input, no device choice), to compare.
- `RS_ROTATE`: 90, 180 or 270 turns the picture, for a firmware whose screen is turned.
- `RS_JOYMAP`: another firmware's button numbers, e.g. `RS_JOYMAP=A=0,B=1`.
- `RS_MIDI=0`: no USB MIDI (and no clock link); `RS_MIDI_CLOCK=0` / `RS_MIDI_FOLLOW=0`: never send / follow MIDI
  clock, whatever SETUP's MIDI Clock says; `RS_MIDI_RELAY=0`: don't pass a followed clock on; `RS_MIDI_PROGRAM=0`: ignore program changes; `RS_LINK=0`: leave
  the bottom USB port alone, `RS_LINK_AUDIO=0`: no BRICK LINK feed (see
  [Linking Bricks over USB](#linking-bricks-over-usb)).
- `RS_MLOCK=0`: don't lock the program in memory (it is by default, so the sound never waits on a page being read
  back in).
- `RS_UPDATE`: set it to 0 to stop RadioScan checking GitHub for updates (on by default on the TrimUI, off on
  the desktop).
- `RS_LOG`: the performance log in `log.txt`: 1 (the default) a status line every 10 s, 2 every second and every
  button press, 0 off. `RS_SYSINFO=0`: no `sysinfo.txt`.

## Logs and tuning

Two files in the app folder tell you how RadioScan runs on your device, Brick or Brick Pro:

- **`log.txt`**, written by the app. At start: the firmware and board, the processor's governor and clock range,
  the memory, the screen, the controllers found (and which numbering is used), the sound device and buffer, and how
  long start-up took. Then what you do and what the stations do, time-stamped (presses, settings as they settle,
  stations connecting and failing, late audio buffers), and a **STAT** line every 10 seconds:

  ```
     30.512 STAT  audio load avg 6% peak 14% | dropouts 0, late calls 0, jumps 0 | gap max 22.0 ms (buffer 21.3) | 47 calls/s | screen 30 fps, avg 7.2 ms max 11.8 ms | cpu 1800 MHz 49 C cores 0-3 load 0.80
     30.512 PROC  cpu 31% (audio:SDLAudioP2 14%, radioscan 9%, stream 3%, stream 3%) | memory 38.2 MB, peak 41.0 | faults 0 major, 12 minor | free 520 MB | audio thread waited 470, preempted 2
  ```

  *audio load* is the time spent making sound against the time it lasts (over 60%, crackles are near); *dropouts*
  count the times the sound device ran dry (a crackle each); *late calls* the buffers asked for over one and a half
  buffers late (a dropout or not); *gap max* is the longest wait between two buffers. *jumps* count the times the
  app's own output jumped far more sharply than the sound around it (a click made inside RadioScan; each is also
  logged as a **JUMP** line with its time, at most one a second). A click you hear with no jump and no dropout in
  the log comes from after RadioScan: the sound server (see `sysinfo.txt`).
  The **PROC** line shows where the processor's time goes (the app and its busiest threads, as % of one core; the
  audio thread is marked), the app's memory and its peak, page faults (major ones wait on the SD card), the
  system's free memory, and how often the audio thread was preempted (made to wait while something else ran).
  **HINT** lines say what to change, such as `RS_BUFFER=2048` when the load is high or there were dropouts, or that
  the processor was slowed down or is hot. At quit an **END** line sums up the session's worst figures.
- **`sysinfo.txt`**, written by `sysinfo.sh` from `launch.sh`: the firmware, the processor, memory, sound, USB,
  input and network devices, the sound path (SDL's driver settings, PipeWire's devices, rate and quantum, the
  mixer) and the processes running at start, then every 10 seconds the system load, clock, temperature, the
  busiest processes and PipeWire's nodes with their **ERR** count: the times the sound server itself ran short.

`RS_LOG=2` writes the STAT line every second and logs every button, hat, trigger and stick move as the controller
sends it and as RadioScan reads it: the way to check a firmware's button numbering. Both files are rewritten each
time RadioScan starts.

## Performance

The engine runs at 48 kHz. On the desktop it takes about 1–3% of one 2.1 GHz Xeon core (vocode and morph are
the heaviest). The Brick's A133P has four Cortex-A53 cores, which leaves a lot of headroom, even with each MP3 decoder on top. Denormals are flushed to zero in the audio thread so long
reverb tails stay cheap.

## Fidelity and headroom

The output chain is: a DC blocker, the leveller, volume, then a look-ahead limiter that sees peaks 1.5 ms early and
eases its gain down before they arrive, holding the output under the ceiling without bending the waveform. A soft
knee above 0.95 only touches true overs, and the 16-bit output is dithered. Stations, loops, waves and grains are
resampled with 4-point cubic interpolation. A 1 kHz tone comes through at about -107 to -117 dB THD+N, even with
the limiter working, where the previous chain measured -26 to -51 dB.

## No clicks

Every change that could jump is smoothed over a few milliseconds: rhythm gates close before their step ends (so a
LOOP restarts from silence), stutter ratchets and the return from a stutter fade, scatter crossfades in from the
live sound, levels and mutes glide, and a station fades in and out when it starts, changes or runs dry.

Settings are saved a few seconds after you stop changing them, in the background, so writing to the SD card never
interrupts the sound. If you still hear dropouts, `log.txt` says whether the audio thread got real-time priority and,
every 10 s while anything is late, how many buffers went missing, the longest wait between buffers, the synth's
average and slowest run against a buffer's length, and how long the screen takes to draw. That tells a busy CPU
apart from a slow driver or a sound problem. Around those lines, `log.txt` also keeps a time-stamped record of
what you did (each button press with the screen and selection it landed on, each setting as it settles, octave
changes, stations connecting, playing or failing) with every late audio buffer marked `AUDIO LATE` in between, so
a dropout can be matched to the action that caused it.

If the sound driver gets stuck (the audio falls clearly behind real time, 8 or more buffers in 2 s), RadioScan
reopens the sound device by itself: a moment's silence instead of dropouts for the rest of the session. The log
marks it `AUDIO STALLED`. `RS_RT=0` in `launch.sh` turns off the audio thread's real-time priority, for comparison. The record is written in one go every 10 s, so logging
itself never touches the SD card on a button press.

## Limitations

- MP3, AAC (in ADTS: LC and HE-AAC v1 and v2) and Ogg (Vorbis or stereo Opus) streams, HLS with MPEG-TS or packed
  audio segments, plus local `.wav` files. FLAC, HLS in fMP4 segments or with DRM, AAC in MP4 or LATM, and surround
  Opus stations are skipped or reported as unsupported.
- Station URLs change over time. Check Stations (SETUP) finds the ones that stopped working; remove them (X twice
  on the RADIO page) or scan for a replacement.
- The voice detector uses simple speech features (pauses between syllables, fricative bursts). It works well on
  clear talk against dense music, but a sparse solo instrument or a busy talk show can fool it.
- The TrimUI build has run on a TrimUI Brick. If something is off, `log.txt` lists the controller, screen and audio
  device RadioScan found.

## Credits

- [minimp3](https://github.com/lieff/minimp3) (CC0) for MP3 decoding.
- [faad2](https://github.com/knik0/faad2) 2.11.2 (GPL-2.0-or-later) for AAC, `third_party/faad2`.
- [Opus](https://github.com/xiph/opus) 1.5.2 (BSD-3-Clause), the decoder, `third_party/opus`.
- [stb_vorbis](https://github.com/nothings/stb) (public domain / MIT) for Ogg Vorbis, `third_party/stb_vorbis`.
- [Mbed TLS](https://github.com/Mbed-TLS/mbedtls) (Apache-2.0) for HTTPS.
- CA certificates from Mozilla via [certifi](https://github.com/certifi/python-certifi) (MPL-2.0).
- Font rendered from DejaVu Sans Mono (Bitstream Vera license).
- Station directory: [radio-browser.info](https://www.radio-browser.info), a free community database.

## License

RadioScan is free software under the [GNU General Public License, version 3](LICENSE) or (at your option) any later
version. It is GPL because it decodes AAC streams with faad2 (GPL-2.0-or-later); version 3 because Mbed TLS's
Apache-2.0 fits with GPLv3. The code it includes from others keeps its own license, as listed under Credits, in
the folder it came in (`third_party/`).
