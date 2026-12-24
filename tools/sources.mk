PACKS_DIR := packs
SSS_DIR := "$(PACKS_DIR)/sss"
SSM_DIR := "$(PACKS_DIR)/ssm"
REDS_PATH := r6/scripts
CET_PATH := bin/x64/plugins/cyber_engine_tweaks/mods
TWEAKS_PATH := r6/tweaks
MOD_DIR := runtime

MOD_REDS_DIR := $(MOD_DIR)/$(REDS_PATH)
MOD_LUA_DIR := $(MOD_DIR)/$(CET_PATH)

rwildcard = $(wildcard $1$2) $(foreach d,$(wildcard $1*/),$(call rwildcard,$d,$2))

IRON_NS := IronFixer
IRON_REDS_DIR := $(MOD_DIR)/$(REDS_PATH)/ironfixer
IRON_REDS := $(call rwildcard,$(IRON_REDS_DIR)/,*.reds)
IRON_LUA_DIR := $(MOD_DIR)/$(CET_PATH)/$(IRON_NS)
IRON_LUA := $(call rwildcard,$(IRON_LUA_DIR)/,*.lua)
IRON_SRCS := $(IRON_REDS) $(IRON_LUA)

SHAKER_NS := SkinShaker
SHAKER_REDS_DIR := $(MOD_DIR)/$(REDS_PATH)/skinshaker
SHAKER_REDS := $(call rwildcard,$(SHAKER_REDS_DIR)/,*.reds)
SHAKER_LUA_DIR := $(MOD_DIR)/$(CET_PATH)/$(SHAKER_NS)
SHAKER_LUA := $(call rwildcard,$(SHAKER_LUA_DIR)/,*.lua)
SHAKER_SRCS := $(SHAKER_REDS) $(SHAKER_LUA)

MOD_YAML := $(call rwildcard,$(MOD_DIR)/$(TWEAKS_PATH)/,*.yaml)
MOD_REDS_DIRS := $(IRON_REDS_DIR) $(SHAKER_REDS_DIR)
MOD_LUA_DIRS := $(IRON_LUA_DIR) $(SHAKER_LUA_DIR)

LUA_DIRS := $(MOD_LUA_DIRS)

REDS_SRCS := $(IRON_REDS) $(SHAKER_REDS)
LUA_SRCS := $(IRON_LUA) $(SHAKER_LUA)
PY_SRCS := $(wildcard *.py) $(call rwildcard,packs/,*.py) $(call rwildcard,tools/,*.py)

CPP_DIR := native
CPP_SRCS := $(sort $(call rwildcard,$(CPP_DIR)/,*.cpp))
CPP_HEADERS := $(sort $(call rwildcard,$(CPP_DIR)/,*.hpp))
CPP_FILES := $(CPP_SRCS) $(CPP_HEADERS)
