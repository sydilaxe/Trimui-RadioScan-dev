#!/bin/sh
# Test streams for radioscan --decodetest, made with ffmpeg: 4 s of 1 kHz on the left and 1.5 kHz on the right as
# MP3, AAC (ADTS), Ogg Vorbis and Ogg Opus, and a chained Ogg Vorbis (two 4 s songs, two streams, back to back).
#   tools/mkcodectest.sh DIR
set -e
d=${1:-codectest}
mkdir -p "$d"
tone="-f lavfi -i sine=f=1000:r=44100:d=4 -f lavfi -i sine=f=1500:r=44100:d=4 -filter_complex [0][1]amerge=inputs=2 -metadata artist=RS -metadata title=Tone"
ff() { ffmpeg -hide_banner -loglevel error -y "$@"; }
ff $tone -c:a libmp3lame -b:a 128k "$d/t.mp3"
ff $tone -c:a aac -b:a 128k -f adts "$d/t.aac"
ff $tone -c:a libvorbis -q:a 4 "$d/t.ogg"
ff $tone -c:a libopus -b:a 96k "$d/t.opus"
ff $tone -c:a libvorbis -q:a 4 -serial_offset 77 "$d/t2.ogg"
cat "$d/t.ogg" "$d/t2.ogg" > "$d/chain.ogg"
ff $tone -c:a libopus -b:a 96k -serial_offset 77 "$d/t2.opus"
cat "$d/t.opus" "$d/t2.opus" > "$d/chain.opus"
