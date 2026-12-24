# DSi Hi-Fi music player (ARM9 + Teak DSP, DSi mode only).
BLOCKSDS ?= /opt/wonderful/thirdparty/blocksds/core
NAME := dsi_music
GAME_TITLE := DSi Fliptune
GAME_SUBTITLE := MP3 / FLAC
GAME_AUTHOR := v$(shell awk -F'"' '$$1 ~ / APP_VERSION / {print $$2}' arm9/source/app.h)
GAME_ICON := icon.gif
ifeq ($(MUSIC_TEAK),1)
GAME_SUBTITLE := Teak FFT lab
endif
ifneq ($(filter 1,$(MUSIC_USB) $(MUSIC_WIFI)),)
ifeq ($(MUSIC_TEAK),1)
$(error Teak is a separate lab target)
endif
ifeq ($(MUSIC_USB)$(MUSIC_WIFI),11)
GAME_TITLE := DSi Fliptune
GAME_SUBTITLE := Player / USB / Wi-Fi
else ifeq ($(MUSIC_USB),1)
# USB sessions are started from the PC panel, which the Wi-Fi sources own.
$(error MUSIC_USB=1 needs MUSIC_WIFI=1: USB is a page of the PC panel)
else
GAME_TITLE := DSi Fliptune Wi-Fi
GAME_SUBTITLE := WPA2 / PC Link
endif
endif
# DSi-exclusive header (unit code 3). The toys (tools/toys) travel in the
# file system of the ROM.
TOYS := $(wildcard assets/toys/*.toy)
NDSTOOL_ARGS := -uc 3 $(if $(TOYS),-d assets)
include $(BLOCKSDS)/sys/default_makefiles/rom_arm9arm7teak/Makefile
$(ROM): $(TOYS)
