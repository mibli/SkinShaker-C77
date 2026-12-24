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
REDSCRIPT_BASELINE ?= $(GAME_DIR)/r6/cache/final.redscripts

.PHONY: sss scp runtime all
all: sss scp runtime
sss: dist/SkinShaker-SSM.zip dist/SkinShaker-SSS.zip
scp: dist/SkinShaker-SCP.zip
runtime: dist/SkinShaker.zip

# Packaging
dist/SkinShaker.zip: $(iron_srcs) $(shaker_srcs)
	mkdir -p dist
	rm "$@"
	(cd iron && zip -r "../$@" .)
	(cd shaker && zip -r "../$@" .)
dist/SkinShaker-SCP.zip:
	mkdir -p dist
	(cd packs/scp/ && zip -r "../../$@" .)
dist/SkinShaker-SSS.zip: packs/sss/build.stamp
	mkdir -p dist
	(cd packs/sss/build/ && zip -r "../../$@" .)
dist/SkinShaker-SSM.zip: packs/ssm/build.stamp
	mkdir -p dist
	(cd packs/ssm/build/ && zip -r "../../$@" .)

# Build resources
packs/sss/build.stamp: packs/sss/generate.py packs/sss/presets.yaml
	$(PYTHON) "$<" --game "$(GAME_DIR)" --cli "$(WOLVENKIT)" --config "packs/sss/presets.yaml"
	touch packs/sss/build.stamp

packs/ssm/build.stamp: packs/ssm/generate.py
	$(PYTHON) "$<" --game "$(GAME_DIR)" --cli "$(WOLVENKIT)" --models "all"
	touch packs/ssm/build.stamp
