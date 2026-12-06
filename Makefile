# Thin wrapper over CMake. BOF3_DECOMP_DIR defaults to ../bof3/decomp.
BUILD_DIR ?= build/i686
BOF3_DECOMP_DIR ?= $(abspath ../bof3/decomp)

.PHONY: all bootstrap configure build slice survey clean

all: build

bootstrap:
	tools/bootstrap.sh

configure:
	cmake -S . -B $(BUILD_DIR) -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo \
		-DCMAKE_TOOLCHAIN_FILE=cmake/i686-linux.cmake -DBOF3_DECOMP_DIR=$(BOF3_DECOMP_DIR)

build: $(BUILD_DIR)/build.ninja
	cmake --build $(BUILD_DIR)

$(BUILD_DIR)/build.ninja:
	$(MAKE) configure

slice: build
	BUILD_DIR=$(BUILD_DIR) tools/slice.sh

# The Phase 0 measurements (docs/feasibility.md); outputs in build/survey.
survey: build
	python3 tools/survey/sdk_surface.py --decomp $(BOF3_DECOMP_DIR) --psyz third_party/psyz \
		--psyz-lib $(BUILD_DIR)/psyz/libpsyz.a --out build/survey
	python3 tools/survey/sdk_layouts.py --decomp $(BOF3_DECOMP_DIR) --psyz third_party/psyz --out build/survey
	python3 tools/survey/address_survey.py --decomp $(BOF3_DECOMP_DIR) --out build/survey
	for m in c32 c64 cxx32; do python3 tools/survey/compile_survey.py --decomp $(BOF3_DECOMP_DIR) \
		--psyz third_party/psyz --mode $$m --headers psyq37 --out build/survey; done
	python3 tools/survey/compile_survey.py --decomp $(BOF3_DECOMP_DIR) --psyz third_party/psyz \
		--mode c32 --headers psyz --out build/survey
	python3 tools/survey/decomp_fixes.py --decomp $(BOF3_DECOMP_DIR) --survey build/survey/c32-psyq37-all.jsonl \
		--blocked $(BUILD_DIR)/gen/dropped_units.txt --out build/survey/DECOMP-FIXES.md

clean:
	rm -rf build
