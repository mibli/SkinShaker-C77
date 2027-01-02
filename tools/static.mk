include tools/sources.mk

BUILD_TOOLS_DIR ?= .tools
RUFF ?= ruff
STYLUA ?= stylua
LUACHECK ?= lua-language-server
REDSCRIPT_BASELINE_CACHE ?= $(abspath $(BUILD_TOOLS_DIR)/bin/skinshaker-deps-0.5.32.redscripts)
REDSCRIPT_CLI ?= $(abspath $(BUILD_TOOLS_DIR)/bin/redscript-cli)
REDSCRIPT_CLI_LINT ?= $(REDSCRIPT_CLI)
REDSCRIPT_CLI_CHECK ?= $(REDSCRIPT_CLI)
CLANG_FORMAT ?= clang-format
CLANG_TIDY ?= clang-tidy

ARCHIVEXL_SCRIPTS:=$(wildcard $(GAME_DIR)/red4ext/plugins/ArchiveXL/*cripts)
TWEAKXL_SCRIPTS:=$(wildcard $(GAME_DIR)/red4ext/plugins/TweakXL/*cripts)
CODEWARE_SCRIPTS:=$(wildcard $(GAME_DIR)/red4ext/plugins/Codeware/*cripts)

.PHONY: tools \
        lint lint-python lint-lua lint-reds lint-cpp \
        format format-python format-lua format-reds format-cpp \
        check check-python check-lua check-reds check-cpp

tools: $(REDSCRIPT_CLI)

$(REDSCRIPT_CLI):
	@mkdir -p $(BUILD_TOOLS_DIR)
	cargo install --git https://github.com/jac3km4/redscript --locked --root $(BUILD_TOOLS_DIR) redscript-cli
	touch $(REDSCRIPT_CLI)

$(REDSCRIPT_BASELINE_CACHE): $(REDSCRIPT_CLI_LINT)
	$(REDSCRIPT_CLI_LINT) compile \
		-s "$(CODEWARE_SCRIPTS)" \
		-s "$(TWEAKXL_SCRIPTS)" \
		-s "$(ARCHIVEXL_SCRIPTS)" \
		-b "$(REDSCRIPT_BASELINE)" \
		-o "$@"

## Run static validation across all languages
lint: lint-python lint-lua lint-reds lint-cpp

## Verify formatting without modifying files (useful for CI / AI checks)
check: check-python check-lua check-reds check-cpp

## Format code in-place across all languages
format: format-python format-lua format-reds format-cpp

# ==============================================================================
# Language-Specific Lint Targets
# ==============================================================================

lint-python: $(PY_SRCS)
	$(RUFF) check $(PY_SRCS)

lint-lua: $(LUA_SRCS)
	$(LUACHECK) --check $(MOD_LUA_DIRS) --checklevel=Warning

lint-reds: $(REDSCRIPT_CLI_LINT) $(REDSCRIPT_BASELINE_CACHE) $(REDS_SRCS)
	(cd $(MOD_DIR) && $(REDSCRIPT_CLI_LINT) lint --src $(REDS_PATH) -b "$(REDSCRIPT_BASELINE_CACHE)")

CPP_TEST_SRCS := $(filter native/ironfixer/tests/% native/skinshaker/tests/%,$(CPP_SRCS))

lint-cpp: native-configure
	$(CLANG_TIDY) -p "$(NATIVE_BUILD_DIR)" $(filter-out $(CPP_TEST_SRCS),$(CPP_SRCS))

.PHONY: lint-cpp-tests
lint-cpp-tests: native-test-configure
	$(CLANG_TIDY) -p "$(HOST_TEST_BUILD_DIR)" $(CPP_TEST_SRCS)

# ==============================================================================
# Language-Specific Format Check Targets
# ==============================================================================

check-python:
	$(RUFF) format --check $(PY_SRCS)

check-lua:
	$(STYLUA) --check $(LUA_DIRS)

check-reds: $(REDSCRIPT_CLI_CHECK)
	(cd $(MOD_DIR) && $(REDSCRIPT_CLI_CHECK) format --check --src $(REDS_PATH))

check-cpp: $(CPP_FILES)
	$(CLANG_FORMAT) --dry-run --Werror $(CPP_FILES)

# ==============================================================================
# Language-Specific Format Targets
# ==============================================================================

format-python:
	$(RUFF) check --select I --fix $(PY_SRCS)
	$(RUFF) format $(PY_SRCS)

format-lua:
	$(STYLUA) $(LUA_DIRS)

format-reds: $(REDSCRIPT_CLI)
	(cd $(MOD_DIR) && $(REDSCRIPT_CLI) format --src $(REDS_PATH) --save)

format-cpp: $(CPP_FILES)
	$(CLANG_FORMAT) -i $(CPP_FILES)

fix-python:
	$(RUFF) check --fix $(PY_SRCS)

fix-python-unsafe:
	$(RUFF) check --fix --unsafe-fixes $(PY_SRCS)
