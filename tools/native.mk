CMAKE ?= cmake
NATIVE_BUILD_DIR ?= build/native
NATIVE_BUILD_TYPE ?= Release
NATIVE_TOOLCHAIN ?= cmake/toolchains/windows-msvc.cmake
XWIN_ROOT ?= $(CURDIR)/.tools/xwin
CMAKE_ARGS ?=
NATIVE_STAGE_DIR := $(NATIVE_BUILD_DIR)/stage
NATIVE_ZIP := $(CURDIR)/dist/SkinShaker-native.zip

.PHONY: native-configure native native-package

native-configure:
	$(CMAKE) -S . -B "$(NATIVE_BUILD_DIR)" -G Ninja \
		-DCMAKE_TOOLCHAIN_FILE="$(abspath $(NATIVE_TOOLCHAIN))" \
		-DCMAKE_BUILD_TYPE="$(NATIVE_BUILD_TYPE)" \
		-DXWIN_ROOT="$(XWIN_ROOT)" $(CMAKE_ARGS)

native: native-configure
	$(CMAKE) --build "$(NATIVE_BUILD_DIR)" --target SkinShaker

native-package: native
	rm -rf "$(NATIVE_STAGE_DIR)"
	$(CMAKE) --install "$(NATIVE_BUILD_DIR)" --prefix "$(abspath $(NATIVE_STAGE_DIR))"
	mkdir -p dist
	rm -f "$(NATIVE_ZIP)"
	(cd "$(NATIVE_STAGE_DIR)" && zip -r "$(NATIVE_ZIP)" red4ext r6)

HOST_TEST_BUILD_DIR ?= build/host-tests
CTEST ?= ctest

.PHONY: native-test-configure native-test
native-test-configure:
	$(CMAKE) -S . -B "$(HOST_TEST_BUILD_DIR)" -G Ninja \
		-DSKIN_SHAKER_BUILD_PLUGIN=OFF -DSKIN_SHAKER_BUILD_TESTS=ON

native-test: native-test-configure
	$(CMAKE) --build "$(HOST_TEST_BUILD_DIR)" --target IronFixerTests SkinShakerTests
	$(CTEST) --test-dir "$(HOST_TEST_BUILD_DIR)" --output-on-failure
