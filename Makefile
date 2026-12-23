# In Cold Blood / El Dorado: root Makefile, a thin wrapper around CMake.
#
#   make           build everything into build/
#   make test      run the unit tests
#   make check     parse every cluster of both games (needs data/)
#   make walk      play the missions of walks/ to their ends (needs data/)
#   make run       run every session of both games headless (needs data/)
#   make run-icb   ... of In Cold Blood only
#   make run-ed    ... of El Dorado only
#                  CYCLES=n sets the frames per session (default 100); a frame
#                  is a logic cycle, two when the camera changes.
#                  SESSION=<path to a .sex file> runs that one session and
#                  prints its full trace and object list instead.
#   make play-icb  open In Cold Blood in a window; the
#                  keys are listed in src/main.c
#   make play-ed   ... El Dorado
#                  They start at the beginning; SESSION=<path to a
#                  .sex file> starts there.
#   make windows   build/win-x86_64/icb.exe with MinGW-w64; WINARCH=i686 for
#                  build/win-i686
#   make android   platforms/android/build/icb.apk (platforms/android/README.md);
#                  VERSION=v1.2.3 names it
#   make android-install   ... and puts it on the connected device
#   make android-data      copies the games of data/ to the device
#   make progress  update docs/PROGRESS.md from decomp/functions/
#   make clean     remove build/

BUILD ?= build
CMAKE ?= cmake
CYCLES ?= 100
SESSION ?=

# $(call run_game,<data dir>): run its sessions, one summary per session.
define run_game
	@if [ -n "$(SESSION)" ]; then \
		$(BUILD)/icbtool run "$(SESSION)" $(CYCLES) -o; \
	elif [ ! -d $(1)/m ]; then \
		echo "$(1)/m not found: extract the game data first"; exit 1; \
	else \
		echo "== $(1): $(CYCLES) frames per session"; \
		for f in $$(find $(1)/m -name '*.sex' | sort); do \
			echo "-- $$f"; \
			$(BUILD)/icbtool run $$f $(CYCLES) | grep -E '^# (after|running)' || exit 1; \
		done; \
	fi
endef

# What play-icb and play-ed open: the games from their start.
PLAY_ICB ?= data/icb
PLAY_ED  ?= data/eldorado

.PHONY: windows android android-install android-data all test check walk run run-icb run-ed play-icb play-ed progress clean

all:
	$(CMAKE) -S . -B $(BUILD) -DCMAKE_BUILD_TYPE=RelWithDebInfo
	$(CMAKE) --build $(BUILD)

test: all
	cd $(BUILD) && ctest --output-on-failure

check: all
	@for d in data/icb data/eldorado; do \
		[ -d $$d ] && { echo "== $$d"; $(BUILD)/icbtool check $$d || exit 1; }; \
	done; true

# walks/<icb or ed>_<mission>.walk
walk: all
	@for f in walks/*.walk; do \
		n=$$(basename $$f .walk); m=$${n#*_}; \
		case $$n in ed_*) d=data/eldorado;; *) d=data/icb;; esac; \
		[ -d $$d ] || continue; \
		printf "%s: " $$n; \
		$(BUILD)/icbtool walk $$d $$m $$f 2>/dev/null | tail -1; \
	done; true

run: run-icb run-ed

run-icb: all
	$(call run_game,data/icb)

run-ed: all
	$(call run_game,data/eldorado)

play-icb: all
	$(BUILD)/icb "$(if $(SESSION),$(SESSION),$(PLAY_ICB))"

play-ed: all
	$(BUILD)/icb "$(if $(SESSION),$(SESSION),$(PLAY_ED))"

WINARCH ?= x86_64
VERSION ?= v0.0.0
ADB     ?= $(shell command -v adb || echo $(ANDROID_HOME)/platform-tools/adb)
ANDROID_FILES = /sdcard/Android/data/io.github.xesf.icb/files

windows:
	$(CMAKE) -S . -B $(BUILD)/win-$(WINARCH) -DCMAKE_BUILD_TYPE=Release -DARCH=$(WINARCH) \
		-DCMAKE_TOOLCHAIN_FILE=platforms/windows/mingw.cmake
	$(CMAKE) --build $(BUILD)/win-$(WINARCH)

android:
	platforms/android/build.sh $(VERSION)

android-install: android
	$(ADB) install -r platforms/android/build/icb.apk

# Only what the games read, and nothing that is there already.
android-data:
	@for g in icb eldorado; do \
		for d in a c engine g gmovies m movies __support; do \
			[ -d data/$$g/$$d ] || continue; \
			echo "$$g/$$d"; \
			$(ADB) shell mkdir -p $(ANDROID_FILES)/$$g && \
			$(ADB) push --sync data/$$g/$$d $(ANDROID_FILES)/$$g/ | tail -1 || exit 1; \
		done; \
	done

progress:
	python3 tools/progress.py --write

clean:
	rm -rf $(BUILD)
