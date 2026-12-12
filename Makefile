# In Cold Blood / El Dorado: root Makefile, a thin wrapper around CMake.
#
#   make           build everything into build/
#   make check     parse every cluster of both games (needs data/)
#   make progress  update docs/PROGRESS.md from decomp/functions/
#   make clean     remove build/

BUILD ?= build
CMAKE ?= cmake

.PHONY: all check progress clean

all:
	$(CMAKE) -S . -B $(BUILD) -DCMAKE_BUILD_TYPE=RelWithDebInfo
	$(CMAKE) --build $(BUILD)

check: all
	@for d in data/icb data/eldorado; do \
		[ -d $$d ] && { echo "== $$d"; $(BUILD)/icbtool check $$d || exit 1; }; \
	done; true

progress:
	python3 tools/progress.py --write

clean:
	rm -rf $(BUILD)
