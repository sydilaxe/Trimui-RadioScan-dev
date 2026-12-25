# RadioScan build — TrimUI Brick, Brick Hammer and Brick Pro, running MustardOS
#   make                 cross-compile for the TrimUI with zig (aarch64, glibc 2.28, against the device's SDL2)
#                        -> build/trimui/radioscan
#   make desktop         a build for this computer (needs the SDL2 dev files) -> build/desktop/radioscan
#   make package         the TrimUI build + build/RadioScan-mustardos.muxapp, the MustardOS application archive
#   make install SD=/path/to/card   copy the app onto a mounted MustardOS card (MUOS/application/RadioScan)
#   make version         print the version: RS_VERSION in src/update.h, or VERSION=x.y.z when given
#                        (CI passes the release tag's version, so a release is built as v<tag>)
#
# zig: ZIG=/path/to/zig, or `pip install ziglang==0.14.1` (used as `python3 -m ziglang`)

ZIG      ?= $(shell command -v zig 2>/dev/null || echo python3 -m ziglang)
ZTARGET  := aarch64-linux-gnu.2.28
CPU      := cortex_a53
APP      := radioscan
APPDIR   := Apps/RadioScan
SDL_INC  := third_party/SDL2-2.30.9-headers
# lib/brickio: the TrimUI apps' shared USB audio, MIDI, clock, Brick link, Wi-Fi sync and performance log, a copy of
# sydilaxe/Brickio-dev's src/ at lib/brickio/BRICKIO_VERSION (update it with Brickio-dev's tools/brickio-sync.sh,
# never by editing it here)
BIO      := lib/brickio
BIO_SRC  := $(BIO)/aclock.c $(BIO)/perflog.c $(BIO)/link.c $(BIO)/linkpos.c $(BIO)/mclock.c $(BIO)/mclockio.c \
            $(BIO)/midi.c $(BIO)/sync.c $(BIO)/usbaudio.c $(BIO)/duplex.c $(BIO)/aring.c $(BIO)/blinkauto.c \
            $(BIO)/blinkio.c $(BIO)/blink.c $(BIO)/tune.c $(BIO)/kdrv.c $(BIO)/uapanel.c $(BIO)/padnav.c $(BIO)/uaroute.c \
            $(BIO)/stepseq.c $(BIO)/stepedit.c \
            $(BIO)/https.c $(BIO)/appupdate.c
BIO_AUDIO := $(BIO)/usbaudio.c $(BIO)/duplex.c $(BIO)/aring.c $(BIO)/tune.c $(BIO)/kdrv.c
APP_SRC  := src/main_trimui.c src/main_test.c src/ui.c src/page_play.c src/page_front.c src/page_edit.c src/page_radio.c src/page_scenes.c src/page_popup.c src/page_pads.c src/page_steps.c src/pads.c src/hold.c src/dial.c src/help.c src/scenes.c src/rec.c src/gfx.c src/audio.c src/settings.c src/logic.c src/midimap.c src/midi.c src/ringleds.c src/dsp.c src/route.c src/check.c src/stream.c src/hls.c src/decode.c src/stations.c src/update.c
SRC      := $(APP_SRC) $(BIO_SRC)
HDR      := $(wildcard src/*.h) $(wildcard $(BIO)/*.h)
BIO_VER  := $(shell cat $(BIO)/BRICKIO_VERSION)
MBED_DIR := third_party/mbedtls
MBED_SRC := $(wildcard $(MBED_DIR)/library/*.c)
VERSION  := $(shell sed -n 's/^\#define RS_VERSION "\([^"]*\)".*/\1/p' src/update.h)

WARN     := -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers
CFLAGS   ?= -O2
CFLAGS   += -std=gnu11 $(WARN) $(CODEC_INC) -I$(MBED_DIR)/include -I$(BIO) -DRS_VERSION='"$(VERSION)"' -DRS_BRICKIO='"$(BIO_VER)"'
MBED_CFLAGS := -O2 -I$(MBED_DIR)/include -I$(MBED_DIR)/library
# the stream decoders: faad2 (AAC, GPL-2.0-or-later), libopus (BSD), stb_vorbis (public domain), each in third_party
FAAD_DIR := third_party/faad2
FAAD_SRC := $(wildcard $(FAAD_DIR)/libfaad/*.c)
FAAD_CFLAGS := -O2 -I$(FAAD_DIR)/include -I$(FAAD_DIR)/libfaad -DHAVE_INTTYPES_H=1 -DHAVE_MEMCPY=1 -DHAVE_STRING_H=1 \
            -DHAVE_STRINGS_H=1 -DHAVE_SYS_STAT_H=1 -DHAVE_SYS_TYPES_H=1 -DHAVE_LRINTF=1 -DPACKAGE_VERSION='"2.11.2"' \
            -DAPPLY_DRC -w
OPUS_DIR := third_party/opus
OPUS_SRC := $(addprefix $(OPUS_DIR)/,$(shell cat $(OPUS_DIR)/SOURCES))
OPUS_CFLAGS := -O2 -I$(OPUS_DIR)/include -I$(OPUS_DIR)/celt -I$(OPUS_DIR)/silk -I$(OPUS_DIR)/silk/float \
            -DOPUS_BUILD -DUSE_ALLOCA -DHAVE_LRINTF -DHAVE_LRINT -w
VORBIS_SRC := third_party/stb_vorbis/stb_vorbis.c
VORBIS_CFLAGS := -O2 -DSTB_VORBIS_NO_PULLDATA_API -DSTB_VORBIS_NO_STDIO -w
CODEC_INC := -I$(FAAD_DIR)/include -I$(OPUS_DIR)/include -Ithird_party/stb_vorbis

# --- the TrimUI build
DEV_CC   = $(ZIG) cc -target $(ZTARGET) -mcpu=$(CPU)
DEV_OBJ  := $(patsubst src/%.c,build/trimui/%.o,$(APP_SRC)) $(patsubst $(BIO)/%.c,build/trimui/bio/%.o,$(BIO_SRC))
DEV_MBED := $(patsubst $(MBED_DIR)/library/%.c,build/trimui/mbedtls/%.o,$(MBED_SRC))
DEV_CODEC := $(patsubst %.c,build/trimui/%.o,$(FAAD_SRC) $(OPUS_SRC) $(VORBIS_SRC))

all: build/trimui/$(APP)

build/trimui/$(APP): $(DEV_OBJ) build/trimui/libmbedtls.a build/trimui/libcodecs.a build/sdl2/libSDL2-2.0.so.0
	$(DEV_CC) -o $@ $(DEV_OBJ) build/trimui/libmbedtls.a build/trimui/libcodecs.a build/sdl2/libSDL2-2.0.so.0 -lm -lpthread -ldl \
		-Wl,--allow-shlib-undefined -s

build/trimui/%.o: src/%.c $(HDR) | build/trimui
	$(DEV_CC) $(CFLAGS) -DRS_DEVICE -I$(SDL_INC) -c -o $@ $<

build/trimui/bio/%.o: $(BIO)/%.c $(HDR) | build/trimui/bio
	$(DEV_CC) $(CFLAGS) -DRS_DEVICE -I$(SDL_INC) -c -o $@ $<

build/trimui/libmbedtls.a: $(DEV_MBED)
	$(ZIG) ar rcs $@ $^

build/trimui/mbedtls/%.o: $(MBED_DIR)/library/%.c | build/trimui/mbedtls
	$(DEV_CC) $(MBED_CFLAGS) -c -o $@ $<

build/trimui/libcodecs.a: $(DEV_CODEC)
	$(ZIG) ar rcs $@ $^

build/trimui/$(FAAD_DIR)/%.o: $(FAAD_DIR)/%.c
	@mkdir -p $(dir $@)
	$(DEV_CC) $(FAAD_CFLAGS) -c -o $@ $<

build/trimui/third_party/stb_vorbis/%.o: third_party/stb_vorbis/%.c
	@mkdir -p $(dir $@)
	$(DEV_CC) $(VORBIS_CFLAGS) -c -o $@ $<

build/trimui/$(OPUS_DIR)/%.o: $(OPUS_DIR)/%.c
	@mkdir -p $(dir $@)
	$(DEV_CC) $(OPUS_CFLAGS) -c -o $@ $<

# a stand-in for the device's libSDL2-2.0.so.0, to link against (the device has the real one)
build/sdl2/libSDL2-2.0.so.0: lib/brickio/tools/mksdlstub.py $(APP_SRC) $(BIO_AUDIO)
	@mkdir -p build/sdl2
	python3 lib/brickio/tools/mksdlstub.py build/sdl2/sdl2_stub.c $(APP_SRC) $(BIO_AUDIO)
	$(ZIG) cc -target $(ZTARGET) -shared -Wl,-soname,libSDL2-2.0.so.0 -o $@ build/sdl2/sdl2_stub.c

# --- a desktop build, for trying it and for the tests
HOST_CC  ?= cc
HOST_OBJ := $(patsubst src/%.c,build/desktop/%.o,$(APP_SRC)) $(patsubst $(BIO)/%.c,build/desktop/bio/%.o,$(BIO_SRC))
HOST_MBED := $(patsubst $(MBED_DIR)/library/%.c,build/desktop/mbedtls/%.o,$(MBED_SRC))
HOST_CODEC := $(patsubst %.c,build/desktop/%.o,$(FAAD_SRC) $(OPUS_SRC) $(VORBIS_SRC))
# GCC 15 stopped zeroing a whole union for `= {0}`, which Mbed TLS 3.6.2 relies on (TLS 1.3 fails without this)
HOST_MBED_CFLAGS := $(MBED_CFLAGS) $(shell $(HOST_CC) -fzero-init-padding-bits=unions -E -x c /dev/null >/dev/null 2>&1 && echo -fzero-init-padding-bits=unions)

desktop: build/desktop/$(APP)

build/desktop/$(APP): $(HOST_OBJ) build/desktop/libmbedtls.a build/desktop/libcodecs.a
	$(HOST_CC) -o $@ $(HOST_OBJ) build/desktop/libmbedtls.a build/desktop/libcodecs.a $(shell sdl2-config --libs) -lpthread -lm -ldl

build/desktop/%.o: src/%.c $(HDR) | build/desktop
	$(HOST_CC) $(CFLAGS) $(shell sdl2-config --cflags | sed 's|-I\([^ ]*\)/SDL2|-I\1|') -c -o $@ $<

build/desktop/bio/%.o: $(BIO)/%.c $(HDR) | build/desktop/bio
	$(HOST_CC) $(CFLAGS) $(shell sdl2-config --cflags | sed 's|-I\([^ ]*\)/SDL2|-I\1|') -c -o $@ $<

build/desktop/libmbedtls.a: $(HOST_MBED)
	ar rcs $@ $^

build/desktop/mbedtls/%.o: $(MBED_DIR)/library/%.c | build/desktop/mbedtls
	$(HOST_CC) $(HOST_MBED_CFLAGS) -c -o $@ $<

build/desktop/libcodecs.a: $(HOST_CODEC)
	ar rcs $@ $^

build/desktop/$(FAAD_DIR)/%.o: $(FAAD_DIR)/%.c
	@mkdir -p $(dir $@)
	$(HOST_CC) $(FAAD_CFLAGS) -c -o $@ $<

build/desktop/third_party/stb_vorbis/%.o: third_party/stb_vorbis/%.c
	@mkdir -p $(dir $@)
	$(HOST_CC) $(VORBIS_CFLAGS) -c -o $@ $<

build/desktop/$(OPUS_DIR)/%.o: $(OPUS_DIR)/%.c
	@mkdir -p $(dir $@)
	$(HOST_CC) $(OPUS_CFLAGS) -c -o $@ $<

build/trimui build/trimui/mbedtls build/trimui/bio build/desktop build/desktop/mbedtls build/desktop/bio:
	mkdir -p $@

# --- the package. MustardOS: a .muxapp is a zip that its Archive Manager unpacks into the application folder
# (MUOS/application on the card), and the folder's name is the name in the Applications list. The app folder
# (Apps/RadioScan in this repo) and binary, plus mux_launch.sh (how MustardOS starts an app), wake_screen.sh (the
# Brick Pro's screen can stay dark otherwise) and the list glyph.
package: build/RadioScan-mustardos.muxapp

MUX := mustardos
build/RadioScan-mustardos.muxapp: build/trimui/$(APP) $(shell find $(APPDIR) $(MUX) -type f) $(BIO)/kmod/snd-usb-audio-bk.ko $(BIO)/kmod/usb_f_uac2_bk.ko $(BIO)/kmod/usb_f_midi_bk.ko
	rm -rf build/mux $@
	mkdir -p build/mux/RadioScan
	cp -r $(APPDIR)/. build/mux/RadioScan/
	cp -r $(MUX)/. build/mux/RadioScan/
	rm -f build/mux/RadioScan/settings.cfg build/mux/RadioScan/log.txt build/mux/RadioScan/sysinfo.txt \
		build/mux/RadioScan/stations-added.txt build/mux/RadioScan/audio.txt build/mux/RadioScan/midimap.txt build/mux/RadioScan/driver.run build/mux/RadioScan/driver-off.txt
	cp build/trimui/$(APP) build/mux/RadioScan/$(APP)
	cp $(MBED_DIR)/LICENSE build/mux/RadioScan/LICENSE-mbedtls.txt
	cp LICENSE build/mux/RadioScan/LICENSE.txt # RadioScan: GPL-3.0-or-later
	cp $(FAAD_DIR)/COPYING build/mux/RadioScan/LICENSE-faad2.txt
	cp $(OPUS_DIR)/COPYING build/mux/RadioScan/LICENSE-opus.txt
	cp $(BIO)/kmod/snd-usb-audio-bk.ko $(BIO)/kmod/usb_f_uac2_bk.ko $(BIO)/kmod/usb_f_midi_bk.ko $(BIO)/kmod/bk-usb-audio.sh build/mux/RadioScan/ # brickio's newer USB audio driver
	echo $(VERSION) > build/mux/RadioScan/VERSION # read by install.sh to tell whether the TrimUI is up to date
	chmod +x build/mux/RadioScan/launch.sh build/mux/RadioScan/sysinfo.sh build/mux/RadioScan/$(APP) \
		build/mux/RadioScan/mux_launch.sh build/mux/RadioScan/wake_screen.sh build/mux/RadioScan/bk-usb-audio.sh
	cd build/mux && zip -qr ../RadioScan-mustardos.muxapp RadioScan
	@echo "$@ ready: copy it into ARCHIVE on the MustardOS card and install it from the Archive Manager"

INSTALL_DIR = $(SD)/MUOS/application/RadioScan
INSTALL_ROOT = $(SD)/MUOS
INSTALL_FROM = build/mux/RadioScan
install: package
	@test -n "$(SD)" || (echo "usage: make install SD=/path/to/mounted/sdcard" && exit 1)
	@test -d "$(INSTALL_ROOT)" || (echo "$(INSTALL_ROOT) not found - is this the MustardOS card?" && exit 1)
	mkdir -p "$(INSTALL_DIR)"
	cp -r $(INSTALL_FROM)/. "$(INSTALL_DIR)/"
	sync

version:
	@echo $(VERSION)

# the manual: README.md's sections for players (and docs/MIDI.md) as a PDF, attached to each release
# (tools/mkmanual.py; needs pip install markdown, and Chrome or Chromium)
manual: build/RadioScan-manual.pdf

# the README's and the manual's pictures, from the app itself with docs/shots.cfg's settings (needs Pillow). Take them
# again when a page changes, and commit them
SHOTS := play rings tune midi playmod engine rhythm radio mix mod raw scenes pads
shots: desktop
	@for v in $(SHOTS); do rm -rf build/shots && cp -r Apps/RadioScan build/shots && cp docs/shots.cfg build/shots/settings.cfg && \
	  (cd build/shots && SDL_VIDEODRIVER=dummy SDL_AUDIODRIVER=dummy RS_UPDATE=0 ../desktop/$(APP) --shot $$v.bmp $$v 2>/dev/null) && \
	  python3 -c "from PIL import Image; Image.open('build/shots/$$v.bmp').convert('RGB').save('docs/$$v.png', optimize=True)" || exit 1; done
build/RadioScan-manual.pdf: README.md docs/MIDI.md tools/mkmanual.py $(wildcard docs/*.png)
	python3 tools/mkmanual.py --version $(VERSION) --out $@

clean:
	rm -rf build

.PHONY: all desktop package install version manual shots clean
