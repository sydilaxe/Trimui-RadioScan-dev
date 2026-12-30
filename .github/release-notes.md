RadioScan, an internet-radio synthesizer for the TrimUI Brick, Brick Hammer and Brick Pro running MustardOS.

**Install on MustardOS**

Copy `RadioScan-mustardos.muxapp` into the `ARCHIVE` folder of the first SD card, install it from **Applications →
Archive Manager**, turn Wi-Fi on, then open **Applications → RadioScan**. Press MENU twice to quit. The package works on all three devices.

Or, with the TrimUI's SSH server on, run this on a computer on the same network:

```sh
curl -fsSL https://raw.githubusercontent.com/sydilaxe/Trimui-RadioScan-dev/main/install.sh | bash
```

RadioScan checks for new releases when it starts and offers to update itself.

**The manual:** `RadioScan-manual.pdf`, attached here, is this version's manual (made from the README).

**Fixed in 1.5.1**
- **ROUTING's help line** said the voices and the morph always stay in the mix too, which isn't so with **TWO OUTS**. It now says what
  **IN MAIN MIX** does: YES stays in the mix too, NO leaves it. Nothing else changes.

**New in 1.5**
- **The sound by hand is always on PLAY**: morph, filter, fold and space have a row between the macros and the scenes, each with a bar
  and the value you hear now. Hold R2 to play them, with the same buttons as before; the macros now stay on screen while you do.
- **Up to four USB interfaces at once**: OUTPUT 2 to 4 and INPUT 2 to 4 in the audio pop-up (hold MENU) join more interfaces to the
  first. ROUTING's **TWO OUTS** puts voice B alone on 3-4, and **IN MAIN MIX: NO** takes a voice or the morph that has its own output out of
  the mix (BrickIO 0.13.0). Tested on simulated interfaces only, not yet on a Brick with real ones.

**Fixed in 1.4.1**
- **No feedback with no interface plugged in.** A voice playing the INPUT station could hear RadioScan's own output. With no USB interface
  there is now no input, unless you choose one by name (BrickIO 0.10.2).

**New in 1.4: simpler to play**
- **PLAY** is now the two stations, the five macros and the eight scenes on one page: d-pad up / down between them, A plays, X / B
  more / less, Y the dice. The rhythm rings and the stages are **RINGS**, one page on (START + R1).
- **Stations without leaving PLAY**: A on a voice opens a short list of your favourites (left / right: recent, all). X tries one and stays.
- **Scenes without leaving PLAY**: A recalls, X saves, Y clears, B names.
- **The cross-modulation on the stick (Brick Pro)**: on BLEND, the right stick plays BLEND up / down and the morph across. R2 + its click
  (R2 + F2 on any Brick, or L2 + A on BLEND) mutes the cross and brings it back (CC 93).
- **START + A on a macro** opens the settings it moves: on BLEND, the morph, vocoder, FM and ring mod.
- **ENERGY** (R2 + L1 / R1, CC 92): all the rhythms thinner or busier with one control, never rewritten.
- **The anchor**: START + up marks this sound, START + down comes back to it on the bar line, and again goes back out.
- **Fewer settings at once**: each section shows its main settings and a **more ...** row (A) in place of BASIC / ALL. A voice's pop-up starts
  with station, engine, size, level and pitch.
- **SETUP** (it was AUDIO) has everything set once: devices, input, Wi-Fi sync, fades, hops, clocks, recording, sticks.
- **Changed buttons**: R2 + L1 / R1 were the dice; those are F1 (new patterns) and F2 (new sound), as before.
- A **loading screen** while RadioScan starts.
- **Steps** (START + Y): the step editor on all six rhythms.

**Fixed in 1.4**
- **The audio pop-up is one page** (hold MENU). What is set once, like LATENCY, AUDIO MODE and DRIVER, is on the page its **MORE** row
  opens, with the status in full.
- **The Roland E-4** goes to the newer USB audio driver by itself; it was silent on the built-in one. The switch by itself
  hasn't been tried on an E-4 yet.
- **An interface that stops answering no longer freezes the app.**
- **Fewer needless buffer changes**: AUTO's buffer no longer grows because an interface was unplugged (BrickIO 0.10.0).

**New in 1.3**
- **Dial Static** (MOD, RADIO SCAN; CC 83): crackling static and a carrier's whistle while a voice moves between stations, falling
  as each one comes into tune. Off at first.
- **MIDI program changes** 1-8 recall the scenes 1-8, when CHANGE says and with its GLIDE (`RS_MIDI_PROGRAM=0` in `launch.sh`
  ignores them).
- **Fewer dropouts on some USB interfaces**: one that asks for more sound than it sends (a 1010music bluebox, for one) no longer
  runs the output dry (BrickIO 0.9.7).
- The manual's pictures are this version's: MOD, MIX, RADIO, RAW and PLAY are new, and SCENES has one.

**New in 1.2: play the radio as pads**
- **PADS**, a fifth engine: it cuts what a voice just heard, at its words and hits, into eight pads, and the voice's rhythm plays
  them in turn, one of them, or wandering.
- **START + X** opens the pads from any screen: A plays one, X keeps the voice's sound in it and locks it, Y cuts new ones into
  the unlocked pads, L2 + Y puts the old ones back, SELECT locks, L1 / R1 choose the source voice, R2 puts that voice on the pads.
- They are kept in `pads/` and play with no Wi-Fi. There is one set, shared by both voices and every scene.

**New in 1.2: a held moment, and tuned strings**
- **Freeze As: THIS MOMENT** sustains the instant you froze; on LIVE, Pitch and L1 / R1 play it as a note. THE LAST BAR is the
  freeze as it was.
- **Strings**, before the filter: six tuned strings that ring with whatever is on air, in nine tunings.
- MIDI CC 80 is the strings; 81 and 82 choose the pads. Old settings and scenes load as they were.

**Also in 1.2**
- **IPAD USB** also has 4 and 8 channels each way (RECORD 4 CH / 8 CH, SAMPLE 4 CH / 8 CH).
- **BRICK LINK** takes the sound of any Brick that sends (the other apps' new BRICK AUDIO row).
- The updater is now the one every sydilaxe app shares. It takes over from the update after this one.

**New in 1.1.1**
- **A full SD card no longer costs your scenes, MIDI map, stations or settings.** Each keeps its last good copy, and a
  save that fails says so instead of "saved".
- **Easier to read:** the tabs' names no longer run into each other, and hints and notes stand out more.
- **Lighter:** a picture that hasn't changed isn't sent to the screen again.
- **Steadier clock:** the MIDI clock and linked Bricks no longer jump when the audio buffer changes.
- **IPAD USB:** closing RadioScan with it on no longer leaves the bottom port taken (brickio 0.7.7).

**New in 1.1: big controls, simpler pages, one button pattern**
- **Macros**: CHOP (shorter, harder gates, then stutters), DRIFT (tape wobble), DIRT (drive, fold, then crush), AIR
  (echo, space, width) and BLEND (the voices into each other). Each moves many settings at once and plays over the
  top of them, so turning it back to 0 gives your sound back. On PLAY (D-pad down past the stages), on ENGINE, on
  MIDI CC 75-79 and on the Brick Pro's right stick; kept in scenes, so the scene morph sweeps them too.
- **Eight starting points** that show the macros off (Tape Ghost, Shortwave Chop, Numbers Station, Cathedral Radio,
  Broken Transmitter, Two Voices Talk, Glitch Choir, Start Here): they change the engine, not your stations. A first
  start finds them in the scenes; **L2 + A** on SCENES tries the next one (MENU + L1 takes it back).
- **Input followers**: two of them turn an input's level (MAIN IN, or one interface channel) into movement of an
  effect, a macro, or a voice's level or pitch; a negative depth ducks. AUDIO's Follower In rows, MOD's FOLLOWER
  sections.
- **BASIC / ALL**: the settings pages open on the main settings; **A** shows them all (and back). Rows that do
  nothing as things are set (a rhythm's settings while it's off, an LFO's with no destination, the clock-out rows in
  STEREO) are left out until they would.
- **Mutation (L2 + Y)**: a gentle dice on a stage or section; held, the sound keeps wandering; one undo for the hold.
- **Fewer pages**: BASIC shows RADIO, VOICES, RHYTHM, ENGINE and SCENES; ALL (A) adds MOD, MIX and AUDIO. The CROSS
  page is gone: its effects are on ENGINE, its rhythm and stutter at the bottom of RHYTHM.
- **One button pattern**: X / B more / less, A a switch, Y the dice, L2 the second layer (finer or gentler), START
  where you are, MENU the app (the README's Controls starts with it). On PLAY's rings this moves three: **Y** is a new
  random pattern (was L2 + A), **L2 + Y** turns the pattern (was Y), **L2 + X / B** the gate (was L2 + X / Y) and
  **L2 + A** mutes (was L2 + B). On the macro row, Y rolls the dice and L2 + Y nudges.
- **Starting points pick stations**: each tunes the voices to the kinds it suits (a voice, music, a sound) from your
  list, at random; Start Here keeps yours.
- **Two macros on one stick (Brick Pro)**: on the macro row, the right stick's up / down plays the selected macro and
  across the one to its right.
- **Sticks (Brick Pro)**: they nudge what they play, faster the further they're pushed; SPRING BACK or STAY for each
  stick on AUDIO; **L2 + a stick's click** puts back what it moved.
- HLS stations keep their connection; a station that fails is left for a minute.
- Installs of v1.0 and v0.1.2 are offered this update.

**iPad over USB (brickio)**: plug the Brick's bottom USB-C port into an iPad, then set **IPAD USB** in the audio pop-up to RECORD (iPad apps such as AUM or GarageBand record the Brick's output) or SAMPLE (the iPad's audio comes in as the Brick's input). MIDI runs both ways in either setting. One audio direction at a time is the Brick's hardware limit. OFF gives the port back. Tested on the Brick Pro.

**Controls shared with the other apps** (brickio 0.7.5's `padnav`): the buttons do what they did; the timing of a
held button is now the same in every app. On the settings pages the D-pad walks at a steady pace and X / B speed up
the longer they're held; hold L2 for fine steps; a lone tap of L2 grabs, of START starts and stops.

**New in 0.9: multichannel** (brickio 0.7.2)
- **AUDIO → Multichannel** (off by default): 1-2 the mix, 3-4 voice A, 5-6 voice B, 7-8 the morph output (the
  cross-modulation), for a mixer or recorder on an 8-channel interface (an MCHStreamer over ADAT, a MixPre-6 II).
  Fewer channels get what fits. Off, everything sounds and works as before.
- **Voice A Input** / **Voice B Input**: with Multichannel on, each voice's INPUT station hears its own pair (1-2 ..
  7-8) or mono channel (1 .. 8). Also on the audio pop-up (hold MENU).
- brickio 0.7.2: known interfaces start with buffer and periods that suit them (MCHStreamer ADAT, MixPre-6 II,
  bluebox, OP-Z); a **CLOCK** row in the pop-up for an interface with more than one clock (the MCHStreamer), with a
  note when it isn't locked; interfaces with packets under 1 ms stay on the built-in driver; the newer driver module
  fixes "open: Invalid argument" on high-speed interfaces and a kernel Oops.
- The AUDIO page scrolls.

**New: easier to play**
- **VOICES, RHYTHM, ENGINE and MOD in two columns**: voice A on the left, voice B on the right, the same setting on
  the same row (ENGINE: the cross effects beside the stages). The d-pad moves round the page, **X / B** turn the
  selected setting up / down (hold **L2** for fine steps), a tap of **L2** grabs a slice, **Y** still rolls the dice on
  the section.
- **PLAY**: the d-pad moves round the rings as they sit (A, cross, B along the top, their stutters under them), **X /
  B** more / fewer pulses, **Y** rotates, **A** on / off, **L2 + A** a new random pattern.
- A **CROSS** page: the cross effects, the cross rhythm and the cross stutter together. ENGINE keeps the stages.
- **START + A** on PLAY opens the selected ring's settings (RHYTHM or CROSS); on EDIT it goes back to PLAY.
- Long pages show a tick for each section at the right edge, the one you're in lit.
- RadioScan opens where you left it: PLAY or EDIT, the page, the ring and each page's row.
- The clock-out and MIDI-clock settings moved from RHYTHM to **AUDIO → CLOCK OUT AND MIDI CLOCK**.

**New: the live input**
- A USB audio interface's input is a feed a voice can play: tune a voice to the **INPUT** station and its engine,
  rhythms, stutter and cross-modulation work on what comes in, as on a radio station. **BRICK LINK** plays the sound
  of a Brick this one follows over the USB link.
- Against the charge port's ground-loop hum: **Hum Filter** (notches at 50 or 60 Hz and three harmonics), **Low Cut**
  and a **Noise Gate**, with **In Gain** and **In Channels Used**, on the new AUDIO page. The README's Live input
  section says how to stop the hum at its source.

**New: the AUDIO page** (after MIX), as TrimFX's SETUP
- The output and input devices (AUTO: a USB interface first), their channel pairs, the buffer (AUTO or 64 to 2048
  frames, kept for each interface in `audio.txt`), a round-trip latency test, the MIDI map and the log's level.

**New: brickio**
- The sound, MIDI, clock, Brick link, Wi-Fi sync and log are now [brickio](https://github.com/sydilaxe/Brickio-dev),
  shared with Columbia Street, Jaffedrone and Conduit: a USB interface runs straight through ALSA (DIRECT), from one
  real-time thread when it plays both ways (DUPLEX), with the audio threads on cores of their own.
- brickio 0.4.0's audio mode (the processor at full speed, interrupts kept off the audio cores, all put back when
  RadioScan ends) and its newer USB audio driver (Linux 5.15's, built for the Brick, shipped as
  `snd-usb-audio-bk.ko`), both on by default; `RS_TUNE=0` and `RS_DRIVER=builtin` in `launch.sh` turn them off.
  Wi-Fi always stays on: the stations need it.

**New: MIDI**
- **MIDI learn**: R2 on a setting, then move a knob. The map is kept in `midimap.txt`; AUDIO → MIDI Map puts
  RadioScan's own back.
- Pitch bend (two semitones), CC 120 / 123 let every key go.
- RHYTHM → MIDI CLOCK: **Start Out** (the clock without START / STOP), **In Div** and **Out Div** (1/4 to x4 of the
  tempo). A followed clock is passed on to the other ports; CONTINUE lands on the tick; lost ticks are logged.

**Change: MustardOS only**
- RadioScan is now built only for MustardOS. `RadioScan-trimui.zip` is no longer released; a copy installed from it
  won't find its update, so install the `.muxapp` instead.

**New: USB MIDI**
- A MIDI keyboard plays the voices' pitches: channel 1 voice A, channel 2 voice B. Middle C is the voice's own
  PITCH, each key a semitone from it, and letting go of every key gives the PITCH back.
- The important voice, engine and mix settings each have a MIDI CC, on any channel and from any page: 14-25
  voice A, 102-113 voice B, 3 and 9 their rhythms, 26-31, 85-90 and 114-119 the engine and mix.
- `docs/MIDI.md` is the MIDI implementation chart.
**Fix: the black screen on MustardOS, and F1 / F2 on the Brick Pro**
- The picture is now sent to the screen opaque. Its pixels went out with their alpha (transparency) at 0, which
  TrimUI OS ignores but MustardOS's display shows, so on MustardOS nothing the app drew was visible.
- After MustardOS's screen wake the app makes its renderer again, and it rebuilds the picture whenever SDL reports
  it lost or drawing fails. The log's `SCREEN` lines record each rebuild.
- F1 and F2 (the two lit buttons under the screen) now work on a Brick Pro under MustardOS, which sends them as
  buttons 0 and 1; the sticks' clicks still do the same. Volume up and down (2 and 3) only change the volume
  again; they had been read as F1 and F2.

**New: deeper logs, to find clicks and tune the app**
- `log.txt` adds a **PROC** line every 10 s: the processor's time by thread (the audio thread marked), memory and
  its peak, page faults, free memory, and how often the audio thread was preempted.
- **JUMP** lines: the app watches its own output for clicks and logs each with its time. A click heard with no
  JUMP and no dropout comes from after the app, in the sound server.
- STAT counts late audio calls (dropout or not) and jumps; the log names SDL's audio driver and what the device took.
- `sysinfo.txt` records the sound path: PipeWire's devices, rate and quantum, the mixer, and every 10 s PipeWire's
  nodes with their xrun (ERR) counts.

**New: MustardOS, and logs for tuning**
- A package for MustardOS on the Brick, Brick Hammer and Brick Pro, installed from the Archive Manager. RadioScan
  reads MustardOS's controller, so every button (and the Brick Pro's stick) works, and it updates
  itself from the MustardOS package.
- The screen no longer stays dark on a Brick Pro under MustardOS.
- `log.txt` now has a performance line every 10 s (audio load, dropouts, the screen, the processor's clock and
  temperature) with hints on what to change, and `sysinfo.txt` a report of the system. `RS_LOG=2` in `launch.sh`
  logs every second and every button press.

**New on TrimUI**
- Ported from the Miyoo Mini Plus: the same instrument and the same sound, on SDL2, the pages scaled 1.6x to fill
  the 1024x768 screen. Settings and station lists from the Miyoo load as they are.
- Half the Miyoo's audio delay (1024-frame buffers), memory locked.
- **USB audio:** a USB sound card or DAC takes over the output while it is plugged in.
- **Brick Pro:** the left stick sweeps the stations by hand, like a tuning dial (left / right voice A, up / down
  voice B; let go and each glides home to its selected station). The right stick plays morph (left / right) and
  the filter (up / down) by hand and springs back; in RAW it moves the crossfader. Clicking the sticks does F1
  and F2.
- Radio scan's crossfades now fade in from the new station's buffered audio, not from silence, and no longer stall
  after the first switch on a `.wav` station.
- **Updates itself** from this repo's releases.

If something is off, check `log.txt` in the app folder (it lists the controller, screen and sound device found, and
every 10 s the audio load, dropouts and the processor's state, with hints) and `sysinfo.txt`, and try these in
`launch.sh` (uncomment the line):
- Crackles or dropouts: `export RS_BUFFER=2048`.
- A turned picture: `export RS_ROTATE=180`.
- Buttons in the wrong place: `export RS_JOYMAP=A=1,B=0` (`log.txt` names any button it doesn't know).

MP3 streams only (AAC, Ogg and HLS stations are skipped). Your own `.wav` files can be voices too: put them in
`wav/` in the app folder. Some preset station URLs may have changed; replace them from the RADIO page.

See the README for controls and features.
