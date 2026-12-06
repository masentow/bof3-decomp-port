# The port's make verbs; `make` lists them. BOF3_DECOMP_DIR is a configured, built decomp
# checkout; without one, build and check cover the port core and its tests only.
BUILD_DIR ?= build/i686
BOF3_DECOMP_DIR ?= $(abspath ../bof3/decomp)
CPP_SOURCES = $(shell git ls-files 'src/*.cpp' 'src/*.h' 'tests/*.cpp' 'cmake/*.h' | grep -v '^src/shim/psyq37/')
CMAKE_SOURCES = CMakeLists.txt cmake/game.cmake
MD_SOURCES = README.md docs/*.md
CLANG_FORMAT = uvx --quiet clang-format@20.1.8
GERSEMI = uvx --quiet gersemi@0.17.1 --definitions cmake/game.cmake
MDFORMAT = uvx --quiet --with mdformat-gfm==0.4.1 mdformat@0.7.21

.DEFAULT_GOAL := help
.PHONY: help setup build test check slice format clean doctor survey

help: ## List the targets.
	@grep -E '^[a-z-]+:.*## ' $(MAKEFILE_LIST) | awk -F ':.*## ' '{printf "  %-8s %s\n", $$1, $$2}'
	@echo "Variables: BUILD_DIR=$(BUILD_DIR) BOF3_DECOMP_DIR=$(BOF3_DECOMP_DIR) CHECK=1 (format: verify only)"

setup: ## Fetch PsyZ, SDL3 and toml++ at their pinned commits.
	tools/bootstrap.sh

$(BUILD_DIR)/build.ninja:
	cmake -S . -B $(BUILD_DIR) -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
		-DCMAKE_TOOLCHAIN_FILE=cmake/i686-linux.cmake -DBOF3_DECOMP_DIR=$(BOF3_DECOMP_DIR)

build: $(BUILD_DIR)/build.ninja ## Build the port (and the game when the decomp is built).
	cmake --build $(BUILD_DIR)

test: build ## Run the tests that need no game data.
	ctest --test-dir $(BUILD_DIR) --output-on-failure

check: ## The full gate: format check, build, tests, and the slice when a disc is set.
	$(MAKE) format CHECK=1
	$(MAKE) test
	@if [ -n "$$BOF3_DISC" ] && [ -x $(BUILD_DIR)/bof3 ]; then $(MAKE) slice; \
	else echo "check: slice skipped (needs a built game and BOF3_DISC=<your .cue>)"; fi

slice: build ## Run the game on your disc (BOF3_DISC=.cue, BOF3_TREE=extracted folder) and check it.
	BUILD_DIR=$(BUILD_DIR) tools/slice.sh

format: ## Format C++ (clang-format), CMake (gersemi) and Markdown (mdformat); CHECK=1 only verifies.
ifeq ($(CHECK),1)
	$(CLANG_FORMAT) --dry-run --Werror $(CPP_SOURCES)
	$(GERSEMI) --check $(CMAKE_SOURCES)
	$(MDFORMAT) --check --wrap 100 $(MD_SOURCES)
else
	$(CLANG_FORMAT) -i $(CPP_SOURCES)
	$(GERSEMI) -i $(CMAKE_SOURCES)
	$(MDFORMAT) --wrap 100 $(MD_SOURCES)
endif

doctor: ## Report the host tools, the decomp and the disc.
	@tools/doctor.sh "$(BOF3_DECOMP_DIR)"

survey: build ## Re-measure the decomp and rewrite build/survey/DECOMP-FIXES.md.
	python3 tools/survey/sdk_surface.py --decomp $(BOF3_DECOMP_DIR) --psyz third_party/psyz \
		--psyz-lib $(BUILD_DIR)/psyz/libpsyz.a --out build/survey
	python3 tools/survey/sdk_layouts.py --decomp $(BOF3_DECOMP_DIR) --psyz third_party/psyz --out build/survey
	python3 tools/survey/address_survey.py --decomp $(BOF3_DECOMP_DIR) --out build/survey
	for m in c32 c64 cxx32; do python3 tools/survey/compile_survey.py --decomp $(BOF3_DECOMP_DIR) \
		--psyz third_party/psyz --mode $$m --headers psyq37 --out build/survey; done
	python3 tools/survey/decomp_fixes.py --decomp $(BOF3_DECOMP_DIR) --survey build/survey/c32-psyq37-all.jsonl \
		--blocked $(BUILD_DIR)/gen/dropped_units.txt --out build/survey/DECOMP-FIXES.md

clean: ## Remove the build folder.
	rm -rf build
