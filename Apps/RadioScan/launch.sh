#!/bin/sh
# RadioScan launcher for the TrimUI Brick, Brick Hammer and Brick Pro under MustardOS,
# run through mux_launch.sh.
# All four cores stay online, at full speed, while it plays.
cd "$(dirname "$0")"

CPU=/sys/devices/system/cpu
gov_was=$(cat $CPU/cpu0/cpufreq/scaling_governor 2>/dev/null)
for c in 0 1 2 3; do
    [ -f $CPU/cpu$c/online ] && echo 1 > $CPU/cpu$c/online 2>/dev/null
done
echo performance > $CPU/cpu0/cpufreq/scaling_governor 2>/dev/null

export LD_LIBRARY_PATH="/usr/lib:$LD_LIBRARY_PATH"
export RADIOSCAN_DIR="$(pwd)"

# Optional overrides (remove the # to use one):
# export RS_BUFFER=2048     # one buffer size for every device, over the AUDIO page's Buffer (1024 by default)
# export RS_RATE=44100      # a lower sample rate: a little less work (48000 by default; keep 48000 with a
#                           # multichannel interface)
# export RS_RT=0            # the SDL path: no real-time priority for the audio thread (to compare, if the sound stalls)
# export RS_UPDATE=0        # don't check GitHub for new versions
# export RS_MIDI=0          # no USB MIDI (and no clock link);  RS_MIDI_CLOCK=0 / RS_MIDI_FOLLOW=0: never send / follow clock
# export RS_MIDI_RELAY=0    # following a clock on AUTO, don't pass it on to the other MIDI ports
# export RS_LINK=0          # leave the bottom USB port alone (no clock link from a leading Brick)
# export RS_LINK_AUDIO=0    # following a Brick over the link, don't take its sound (no BRICK LINK feed)
# export RS_AUDIO=internal  # always the speaker and headphones (default: a USB audio device when one is plugged in)
# export RS_AUDIO=<name>    # the output device whose name contains <name> (see log.txt)
# export RS_INPUT=internal  # no live input from a USB interface;  RS_INPUT=<name>: the input whose name contains <name>
# export RS_DIRECT=0        # a USB interface through the shared ALSA path, not straight through plughw
# export RS_DUPLEX=0        # one USB interface both ways, but not from one thread (DUPLEX)
# export RS_PERIODS=3       # DUPLEX: a period more queued out (if a fast interface drops out at small buffers)
# export RS_PIN=0           # don't give the audio threads cores of their own;  RS_CORES=3,2: which ones
# export RS_TUNE=0          # no audio mode (the processor at full speed, interrupts off the audio cores, put back
#                           # at the end). Wi-Fi is always kept on: the stations need it
# export RS_DRIVER=builtin  # the kernel's own USB audio driver, not brickio's newer one (snd-usb-audio-bk.ko);
#                           # RS_DRIVER=bk: the newer one again after a crash turned it off (driver-off.txt)
# export RS_AUDIO_PATH=sdl  # the old SDL-only sound path: no input, no AUDIO page device settings (to compare)
# export RS_AUDIO_TXT=/path # where the AUDIO page's device choices are kept (audio.txt in the app folder)
# In audio.txt, clock@<vendor:product>=internal|adat chooses an interface's clock source (the MCHStreamer: its own,
#   or the ADAT input's), as the pop-up's CLOCK row does: e.g. clock@2752:0019=adat (the key is in log.txt)
# AUDIO page, Multichannel (kept in settings.cfg, off by default): 1-2 the mix, 3-4 voice A, 5-6 voice B, 7-8 morph
# export RS_ROTATE=180      # turn the picture, for a firmware whose screen is turned
# export RS_JOYMAP=A=1,B=0  # another firmware's button numbers (see log.txt for buttons it doesn't know)
# export RS_LEDS=0          # Brick Pro: leave the lights alone;  RS_LED_BAR=0: keep the top bar dark
# export RS_LED_BRIGHTNESS=30  # Brick Pro: the lights' brightness, 1..60 (60 by default)
# export RS_LOG=2           # the performance log in log.txt every second, and every button press (1: every 10 s,
#                           # the default; 0: off)
# export RS_SYSINFO=0       # no sysinfo.txt, the system report (see sysinfo.sh)

[ "${RS_SYSINFO:-1}" != 0 ] && ./sysinfo.sh start radioscan

# exit status 75: the app has just updated itself, so start the new version
while :; do
    ./radioscan > log.txt 2>&1
    [ $? -eq 75 ] || break
done

./sysinfo.sh stop radioscan
[ -n "$gov_was" ] && echo "$gov_was" > $CPU/cpu0/cpufreq/scaling_governor 2>/dev/null
