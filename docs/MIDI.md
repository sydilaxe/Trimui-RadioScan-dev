# RadioScan MIDI implementation chart

RadioScan reads MIDI over USB: plug a class-compliant keyboard or controller into the TrimUI's USB host port (the
Brick's top USB-C, through an OTG adapter or hub). Ports are found as they are plugged in, and a message names each
one. Everything below works from any page. The reader (at real-time priority, each message stamped as it arrives),
the clock and the Brick link are [brickio](https://github.com/sydilaxe/Brickio-dev)'s, shared with Columbia Street,
Jaffedrone and Conduit.

## Summary

| Function | Transmitted | Recognized | Remarks |
|---|---|---|---|
| Basic channel | none | 1-2 notes, 1-16 CCs | Notes: channel 1 plays voice A, channel 2 voice B. CCs are heard on any channel. |
| Mode | none | Omni off for notes, omni on for CCs | |
| Note number | none | 0-127 | The voice's pitch: middle C (60) is its own PITCH setting, each key a semitone from it, up to two octaves either way. |
| Velocity | none | no | |
| Aftertouch | none | no | |
| Pitch bend | none | yes | Channels 1 and 2: two semitones either way on the voice's pitch. |
| Control change | none | yes | The settings in the CC table below, or as MIDI learn has changed them. CC 120 and 123 let every key go. |
| Program change | none | yes | 1-8 recall the scenes 1-8, on any channel, as A on the SCENES page does: when CHANGE says (at once, or on the next beat or bar), with its GLIDE. An empty scene changes nothing; 9-128 are ignored. `RS_MIDI_PROGRAM=0` in `launch.sh` ignores them all. |
| System exclusive | yes | yes | Only the Brick link's position (`F0 7D 'T' 'L' ... F7`, 14 bytes, about 50 a second, to linked Bricks only); others pass by. |
| Song position | none | yes | Places the rhythms, in 16ths (not with MIDI Start/Stop set to IGNORE). |
| Song select | none | no | |
| Clock | yes | yes | Out: 24 a quarter note while the rhythms run and no clock comes in, timed to the sound as it is heard, at MIDI Out Div times the tempo (1/4 to x4). In: the tempo follows it (at MIDI In Div times its tempo), its phase is held, lost ticks are counted. Followed on AUTO, it goes on to the other ports from the heard sound (`RS_MIDI_RELAY=0`: not). SETUP's MIDI Clock picks the way (AUTO, SEND, FOLLOW, OFF). `RS_MIDI_CLOCK=0` sends none; `RS_MIDI_FOLLOW=0` ignores it. |
| Start, Continue, Stop | yes | yes | Out with the rhythms (not with MIDI Start Out OFF). In: START from the top, CONTINUE on the next tick, STOP; ignored with MIDI Start/Stop set to IGNORE. |
| Active sensing, reset | none | no | |

`RS_MIDI=0` in `launch.sh` turns MIDI off.

## Notes

| Channel | Plays |
|---|---|
| 1 | Voice A's pitch |
| 2 | Voice B's pitch |

While keys are held, the voice plays at the last key's pitch; letting that key go returns to the key still held
before it. With every key let go, the voice goes back to its own PITCH setting, so playing never changes the song.
A key changes the pitch of whatever the voice plays (the station live, its loop, grains or the oscillator).

## Settings by CC

The important voice, engine and mix settings, on any channel. A CC's 0-127 spans the setting's whole range; a size
steps evenly in octaves, and a choice or an on / off takes the nearest. CC 14-25 are voice A, 102-113 the same
settings for voice B; 3 and 9 turn their rhythms on and off; 75-79 are the five macros; 80 is the strings, 81 and 82 the pads voice A and B play,
83 is Dial Static; 92 is ENERGY (64: the rhythms as they are); 93 mutes the cross-modulation; 26-31, 85-90 and 114-119 are the engine and mix. The
numbers are ones MIDI leaves free. While another unit leads by Wi-Fi sync, it sets the tempo and CC 117 is ignored.

The table is RadioScan's own map. **MIDI learn** changes it: on a setting of VOICES, RHYTHM, ENGINE, MOD or MIX,
press R2 and move a knob, and that CC is the setting's (its only one; a CC another setting had is taken from it). R2
again cancels; X while learning leaves the setting with no CC. The map is kept in `midimap.txt` in the app folder, a
line `cc <number> <setting>` for each CC (the settings' names as in `settings.cfg`), and `nocc <setting>` for one of
the table's settings given no CC; it is the whole map, so a CC not in it does nothing, except that a setting of the
table the file never names (one a newer version added, like the macros' 75-79 or the strings' 80) gets its CC where that CC is free. **SETUP → MIDI Map** (A), or deleting the file, puts the table below back. The **scene morph**
is in the map too (`scene_morph`, the mod wheel by default): on the SCENES page's MORPH CC, X / B step it to a CC no
setting has, and R2 learns it as on a setting.

<!-- cc table -->
| CC | Setting | Range |
|---|---|---|
| 1 | Scene morph (SCENES) | 0 to 1, from MORPH FROM to MORPH TO |
| 3 | Voice A Rhythm | 0-63 OFF, 64-127 ON |
| 9 | Voice B Rhythm | 0-63 OFF, 64-127 ON |
| 14 | Voice A Engine | 0-15 LIVE, 16-47 LOOP, 48-79 WAVE, 80-111 GRAIN, 112-127 PADS |
| 15 | Voice A Pitch | -24 to 24 (st) |
| 16 | Voice A Size | 1 to 2700 (ms), in even steps of octaves |
| 17 | Voice A Texture | 0 to 1 |
| 18 | Voice A Direction | 0-31 FORWARD, 32-95 REVERSE, 96-127 BOTH |
| 19 | Voice A Focus | 0-31 ALL SOUND, 32-95 VOICES ONLY, 96-127 MUSIC ONLY |
| 20 | Voice A Level | 0 to 2 (lvl) |
| 21 | Voice A Mute | 0-63 OFF, 64-127 ON |
| 22 | Voice A Pan | -1 to 1 (pan) |
| 23 | Voice A Drive | 0 to 1 |
| 24 | Voice A Oscillator | 0-15 OFF, 16-47 SINE, 48-79 TRIANGLE, 80-111 SAW, 112-127 SQUARE |
| 25 | Voice A Osc Mix | 0 to 1 |
| 26 | Morph A>B | 0 to 1 (morph) |
| 27 | Filter | -1 to 1 (tone) |
| 28 | Resonance | 0 to 1 |
| 29 | FM | 0 to 1 |
| 30 | Ring Mod | 0 to 1 |
| 31 | Converse | 0 to 1 |
| 85 | Vocode | 0-31 OFF, 32-95 A SPEAKS THRU B, 96-127 B SPEAKS THRU A |
| 86 | Vocode Amount | 0 to 1 |
| 87 | Drive | 0 to 1 |
| 88 | Fold | 0 to 1 |
| 75 | Chop | 0 to 1 |
| 76 | Drift | 0 to 1 |
| 77 | Dirt | 0 to 1 |
| 78 | Air | 0 to 1 |
| 79 | Blend | 0 to 1 |
| 89 | Crush | 0 to 1 |
| 90 | Echo | 0 to 1 |
| 92 | Energy | -1 to 1 |
| 93 | Cross Mute | 0-63 OFF, 64-127 ON |
| 80 | Strings | 0 to 1 |
| 81 | Voice A Pads | 0-7 ALL IN TURN, 8-23 PAD 1, 24-39 PAD 2, 40-55 PAD 3, 56-71 PAD 4, 72-87 PAD 5, 88-103 PAD 6, 104-119 PAD 7, 120-127 PAD 8 |
| 82 | Voice B Pads | 0-7 ALL IN TURN, 8-23 PAD 1, 24-39 PAD 2, 40-55 PAD 3, 56-71 PAD 4, 72-87 PAD 5, 88-103 PAD 6, 104-119 PAD 7, 120-127 PAD 8 |
| 83 | Dial Static | 0 to 1 |
| 102 | Voice B Engine | 0-15 LIVE, 16-47 LOOP, 48-79 WAVE, 80-111 GRAIN, 112-127 PADS |
| 103 | Voice B Pitch | -24 to 24 (st) |
| 104 | Voice B Size | 1 to 2700 (ms), in even steps of octaves |
| 105 | Voice B Texture | 0 to 1 |
| 106 | Voice B Direction | 0-31 FORWARD, 32-95 REVERSE, 96-127 BOTH |
| 107 | Voice B Focus | 0-31 ALL SOUND, 32-95 VOICES ONLY, 96-127 MUSIC ONLY |
| 108 | Voice B Level | 0 to 2 (lvl) |
| 109 | Voice B Mute | 0-63 OFF, 64-127 ON |
| 110 | Voice B Pan | -1 to 1 (pan) |
| 111 | Voice B Drive | 0 to 1 |
| 112 | Voice B Oscillator | 0-15 OFF, 16-47 SINE, 48-79 TRIANGLE, 80-111 SAW, 112-127 SQUARE |
| 113 | Voice B Osc Mix | 0 to 1 |
| 114 | Space | 0 to 1 |
| 115 | Stereo Width | 0 to 2 |
| 116 | Volume | -24 to 12 (dB) |
| 117 | Tempo (SELECT) | 20 to 300 (bpm) |
| 118 | Bass | -12 to 12 (dB) |
| 119 | Treble | -12 to 12 (dB) |
<!-- end cc table -->
