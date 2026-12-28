# Support for persistent environment
ifneq (,$(wildcard .env.mk))
    include .env.mk
    export
endif

include tools/static.mk
include tools/native.mk

PYTHON ?= python3
WOLVENKIT ?= wolvenkit-cli
GAME_DIR ?=
REDSCRIPT_BASELINE ?= $(wildcard $(GAME_DIR)/r6/cache/final.redscripts)

.PHONY: sss ssm scp runtime all
all: sss scp runtime
sss: dist/SkinShaker-SSM.zip dist/SkinShaker-SSS.zip
ssm: dist/SkinShaker-SSM.zip
scp: dist/SkinShaker-SCP.zip
runtime: dist/SkinShaker.zip

# Packaging
dist/SkinShaker-legacy.zip: $(iron_srcs) $(shaker_srcs)
	$(warning "Target depracated. Removal deferred until native reimplementation.")
	mkdir -p dist
	rm "$@"
	(cd iron && zip -r "../$@" .)
	(cd shaker && zip -r "../$@" .)

dist/SkinShaker.zip: NATIVE_ZIP := $(abspath dist/SkinShaker.zip)
dist/SkinShaker.zip: native-package
	# Reuse native-package instructions
dist/SkinShaker-SCP.zip:
	mkdir -p dist
	(cd packs/scp/ && zip -r "../../$@" .)
dist/SkinShaker-SSS.zip: packs/sss/build.stamp
dist/SkinShaker-SSM.zip: packs/ssm/build.stamp
dist/SkinShaker-SSS.zip dist/SkinShaker-SSM.zip:
	mkdir -p "$(@D)"
	@set -e; \
	temporary_dir=$$(mktemp -d "$(abspath $(@D))/.pack-zip.XXXXXX"); \
	trap 'rm -f "$$temporary_dir/$(@F)"; rmdir "$$temporary_dir"' 0; \
	(cd "$(dir $<)build" && zip -r "$$temporary_dir/$(@F)" .); \
	mv -f "$$temporary_dir/$(@F)" "$@"

# Build resources
PACK_LIB_SRCS := $(wildcard packs/packlib/*.py)
packs/sss/build.stamp: packs/sss/generate.py packs/sss/resources.py packs/sss/inspection.py packs/sss/presets.yaml packs/sss/icons.json $(PACK_LIB_SRCS)
	$(PYTHON) "$<" --game "$(GAME_DIR)" --cli "$(WOLVENKIT)"
	touch packs/sss/build.stamp

packs/ssm/build.stamp: packs/ssm/generate.py packs/ssm/resources.py packs/ssm/presets.yaml packs/ssm/icons.json $(PACK_LIB_SRCS)
	$(PYTHON) "$<" --game "$(GAME_DIR)" --cli "$(WOLVENKIT)" --models "all"
	touch packs/ssm/build.stamp
