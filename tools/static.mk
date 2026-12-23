include tools/sources.mk

BUILD_TOOLS_DIR ?= .tools
RUFF ?= ruff
STYLUA ?= stylua
LUACHECK ?= lua-language-server
REDSCRIPT_CLI ?= $(realpath $(BUILD_TOOLS_DIR)/bin/redscript-cli)

.PHONY: tools \
        lint lint-python lint-lua lint-redscript \
        format format-python format-lua format-redscript \
        check $(REDS_CHECK_TARGETS) $(REDS_FORMAT_TARGETS)

tools: $(REDSCRIPT_CLI)

$(REDSCRIPT_CLI):
	@mkdir -p $(BUILD_TOOLS_DIR)
	cargo install --git https://github.com/jac3km4/redscript --locked --root $(BUILD_TOOLS_DIR) redscript-cli
	touch $(REDSCRIPT_CLI)

## Run static validation across all languages
lint: lint-python lint-lua lint-reds

## Verify formatting without modifying files (useful for CI / AI checks)
check: check-python check-lua check-reds

## Format code in-place across all languages
format: format-python format-lua format-reds

# ==============================================================================
# Language-Specific Lint Targets
# ==============================================================================

lint-python: $(PY_SRCS)
	$(RUFF) check $(PY_SRCS)

lint-lua: $(LUA_SRCS)
	$(LUACHECK) --check $(MOD_LUA_DIRS) --checklevel=Warning

lint-reds: $(REDSCRIPT_CLI) $(REDS_SRC)
	@test -f "$(REDSCRIPT_BASELINE)" || { \
		echo "Error: Baseline bundle not found at '$(REDSCRIPT_BASELINE)'"; \
		echo "Pass BASELINE_BUNDLE=/path/to/final.redscripts"; \
		exit 1; \
	}
	(cd $(MOD_DIR) && $(REDSCRIPT_CLI) lint --src $(REDS_PATH) -b "$(REDSCRIPT_BASELINE)")

# ==============================================================================
# Language-Specific Format Check Targets
# ==============================================================================

check-python:
	$(RUFF) format --check $(PY_SRCS)

check-lua:
	$(STYLUA) --check $(LUA_DIRS)

check-reds: $(REDSCRIPT_CLI)
	(cd $(MOD_DIR) && $(REDSCRIPT_CLI) format --check --src $(REDS_PATH))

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

fix-python:
	$(RUFF) check --fix $(PY_SRCS)

fix-python-unsafe:
	$(RUFF) check --fix --unsafe-fixes $(PY_SRCS)
