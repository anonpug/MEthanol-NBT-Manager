# SPDX-License-Identifier: MPL-2.0
# Parts of this recipe are derived from other work; see CREDITS.md.
.DEFAULT_GOAL := test
.DELETE_ON_ERROR:
# QNX_CPU=x86 builds the native program for the original NBT (Intel Atom),
# in a folder of its own beside build/; the default, armle-v7, is the NBT Evo's.
ifeq ($(QNX_CPU),x86)
BUILD_DIR ?= build-x86
endif
BUILD_DIR ?= build
NBT_SDK_DIR ?= ../sdk
# make splits paths at spaces (in these rules and the SDK's): stop with a
# clear message for every goal instead of failing later.
spaced_paths := $(strip $(foreach v,CURDIR BUILD_DIR,$(if $(word 2,$($(v))),$(v))))
ifneq ($(spaced_paths),)
$(error $(spaced_paths): a path with a space isn't supported; use a folder without spaces)
endif
PYTHON ?= python3
CC ?= gcc
CXX ?= g++
C_WARN := -std=c99 -Wall -Wextra -Werror -pedantic
CXX_WARN := -std=c++11 -Wall -Wextra -Werror -fno-exceptions -fno-rtti

# Pass whole effective commands/flags to the input checker as individual
# arguments. It fails on missing compilers, even when all products exist.
q = '$(subst ','"'"',$(1))'
check := $(PYTHON) tools/check_build.py
test_c = $(CPPFLAGS) -O2 $(C_WARN) $(CFLAGS) -UNDEBUG -Isrc
test_cxx = $(CPPFLAGS) -O2 $(CXX_WARN) $(CXXFLAGS) -UNDEBUG -Isrc
test_link = $(LDFLAGS) $(LDLIBS) -lm
test_objs := $(BUILD_DIR)/mix-test.o $(BUILD_DIR)/state-test.o
test_bins := $(addprefix $(BUILD_DIR)/,test-workspace test-math-regressions test-state-regressions test-fill-correction test-blend-range)
test_stamp := $(BUILD_DIR)/.test-config
dep = -MMD -MP -MF "$@.d" -MT "$@"

.PHONY: test clean host module native check-native test-ui test-package check-package check-lifecycle prepare-build FORCE
prepare-build:
	@$(check) prepare $(call q,$(BUILD_DIR))

FORCE:

test: $(test_bins) test-package
	@set -e; for suite in $(test_bins); do "$$suite"; done
	@echo "All MEthanol portable test suites passed"

# The same portable, screen and settings-file tests with memory-error and
# undefined-behavior detection, in their own build directory. Any finding fails.
asan_flags := -g -fno-omit-frame-pointer -fsanitize=address,undefined -fno-sanitize-recover=all
.PHONY: test-asan
test-asan:
	$(MAKE) BUILD_DIR=$(call q,$(BUILD_DIR)-asan) CFLAGS=$(call q,$(asan_flags)) \
		CXXFLAGS=$(call q,$(asan_flags)) LDFLAGS=$(call q,$(asan_flags)) test test-ui
	SANITIZE=$(call q,$(asan_flags)) sh tests/run_preference_store.sh

# The declaration and ABI reader tests need neither an SDK nor a compiler.
test-package: tests/test_package_contract.py tools/check_package.py tools/check_cloud_build.py release/package.args src/theme.hpp
	$(PYTHON) -B $<

$(test_stamp): FORCE | prepare-build
	@$(check) stamp "$@" --tool $(call q,$(CC)) --tool $(call q,$(CXX)) \
		--value=$(call q,$(test_c)) --value=$(call q,$(test_cxx)) --value=$(call q,$(test_link))

$(BUILD_DIR)/test-workspace: tests/test_workspace.cpp $(test_objs) $(test_stamp)
	$(CXX) $(test_cxx) $(dep) $< $(test_objs) $(test_link) -o $@

$(BUILD_DIR)/test-fill-correction: tests/test_fill_correction.cpp $(BUILD_DIR)/mix-test.o $(test_stamp)
	$(CXX) $(test_cxx) $(dep) $< $(BUILD_DIR)/mix-test.o $(test_link) -o $@

$(BUILD_DIR)/test-blend-range: tests/test_blend_range.cpp $(test_stamp)
	$(CXX) $(test_cxx) $(dep) $< $(test_link) -o $@

$(BUILD_DIR)/test-math-regressions: tests/test_math_regressions.c $(BUILD_DIR)/mix-test.o $(test_stamp)
	$(CC) $(test_c) $(dep) $< $(BUILD_DIR)/mix-test.o $(test_link) -o $@

$(BUILD_DIR)/test-state-regressions: tests/test_state_regressions.c $(test_objs) $(test_stamp)
	$(CC) $(test_c) $(dep) $< $(test_objs) $(test_link) -o $@

$(BUILD_DIR)/mix-test.o: src/core/methanol_mix.c $(test_stamp)
	$(CC) $(test_c) $(dep) -c $< -o $@

$(BUILD_DIR)/state-test.o: src/core/methanol_state.c $(test_stamp)
	$(CC) $(test_c) $(dep) -c $< -o $@

# Validate before including any SDK makefile. The portable tests above do
# not read an SDK, require a network connection or call a vehicle.
mod_goals := $(filter module check-package native check-native $(addprefix $(BUILD_DIR)/,methanol.so methanol.so.map main-mod.o mix-mod.o methanol main-qnx.o),$(MAKECMDGOALS))
host_goals := $(filter host test-ui check-lifecycle $(addprefix $(BUILD_DIR)/,methanol-host main-host.o test-ui test-fuel-menu lifecycle-fixture),$(MAKECMDGOALS))
ifneq ($(strip $(mod_goals) $(host_goals)),)
NBT_TOOLCHAIN ?= $(abspath $(NBT_SDK_DIR))/toolchain/nbt-toolchain-1.4.0
# The same for the SDK's own paths, for the goals that use them.
spaced_paths := $(strip $(foreach v,NBT_SDK_DIR NBT_TOOLCHAIN,$(if $(word 2,$($(v))),$(v))))
ifneq ($(spaced_paths),)
$(error $(spaced_paths): a path with a space isn't supported; use a folder without spaces)
endif
sdk_key := $(shell $(check) sdk-key $(call q,$(NBT_SDK_DIR)) \
	$(if $(mod_goals),--toolchain $(call q,$(NBT_TOOLCHAIN))) \
	$(if $(host_goals),--tool $(call q,$(CC)) --tool $(call q,$(CXX))))
ifeq ($(strip $(sdk_key)),)
$(error Could not verify NBT build inputs; see the diagnostic above)
endif
# One SDK build per CPU, even in one BUILD_DIR.
override NBT_SDK_BUILD_DIR := $(abspath $(BUILD_DIR))/sdk/$(sdk_key)$(if $(filter x86,$(QNX_CPU)),-x86)
include $(NBT_SDK_DIR)/nbt-sdk.mk
ifeq ($(QNX_CPU),x86)
# The original NBT: the toolchain's i686 QNX target. SDK v0.22.0 points
# ordinary programs at the ARM target and gives its UI objects ARM NEON
# flags, so its sub-make gets the x86 target and its own QNX_CFLAGS and
# QNX_CXXFLAGS without them. Stop if the SDK's lines are not those any more.
NBT_QNX := $(NBT_TOOLCHAIN)/i686-nbt/qnx
-include $(NBT_QNX)/target.mk
sdk_qnx_cflags := QNX_CFLAGS = $$(NBT_QNX_CFLAGS) -O2 -std=gnu99 $$(WARN) $$(INC) $$(NBT_QNX_SDK_INC)
sdk_qnx_cxxflags := QNX_CXXFLAGS = $$(NBT_QNX_CXXFLAGS) -O2 -std=c++11 $$(WARN) -fno-exceptions -fno-rtti $$(INC) $$(NBT_QNX_SDK_INC)
ifneq ($(shell grep -cFx -e $(call q,$(sdk_qnx_cflags)) -e $(call q,$(sdk_qnx_cxxflags)) $(NBT_SDK_DIR)/Makefile),2)
$(error The SDK's QNX_CFLAGS or QNX_CXXFLAGS changed: check the x86 build's copy of them in this Makefile)
endif
NBT_SDK_MAKE += NBT_QNX=$(NBT_QNX) $(call q,$(subst QNX_CFLAGS = ,QNX_CFLAGS=,$(sdk_qnx_cflags))) \
	$(call q,$(subst QNX_CXXFLAGS = ,QNX_CXXFLAGS=,$(sdk_qnx_cxxflags)))
endif
# The SDK's own build steps write inside BUILD_DIR: never before it is checked
# and marked as this project's (also for a native build run on its own).
nbt-sdk-mod nbt-sdk-host nbt-sdk-qnx: | prepare-build
APP_INC := $(NBT_SDK_INC) $(NBT_SDK_UI_INC) -Isrc
host_cxx = -DME_HOST_PREVIEW=1 $(APP_INC) $(CPPFLAGS) -O2 $(CXX_WARN) $(CXXFLAGS)
host_link = $(LDFLAGS) $(NBT_SDK_HOST_LDLIBS) $(LDLIBS)
host_stamp := $(BUILD_DIR)/.host-config

$(host_stamp): FORCE | prepare-build
	@$(check) stamp "$@" --tool $(call q,$(CXX)) --value=$(call q,$(sdk_key)) \
		--value=$(call q,$(host_cxx)) --value=$(call q,$(host_link))

# Host rendering is a developer test harness only, never part of the ARM .so.
host: $(BUILD_DIR)/methanol-host
$(BUILD_DIR)/main-host.o: src/main.cpp $(host_stamp)
	$(CXX) $(host_cxx) $(dep) -c $< -o $@
$(BUILD_DIR)/methanol-host: $(BUILD_DIR)/main-host.o $(test_objs) $(NBT_SDK_UI_HOST_LIBS) $(host_stamp)
	$(CXX) $(BUILD_DIR)/main-host.o $(test_objs) $(NBT_SDK_UI_HOST_LIBS) $(host_link) -o $@

# This displayless suite uses the same UI code as the SDK's own gallery.
# Ask the SDK for just those archives/input objects, never the X11 Window
# back end. Its own build directory avoids a parallel host/submake race.
offscreen := $(NBT_SDK_BUILD_DIR)/offscreen
offscreen_libs := $(addprefix $(offscreen)/lib/,libnbt-ui-host.a libnbt-ui-text-host.a libnbt-ui-fonts-host.a libnbt-lvgl-host.a)
offscreen_objs := $(addprefix $(offscreen)/obj/host/src/,back_gesture.o readers/gamepad_input.o readers/gamepad_wire.o)
offscreen_cxxflags = $(CXXFLAGS) -I$(NBT_SDK_ROOT)/third_party/OpenGL-Registry/api -I$(NBT_SDK_ROOT)/third_party/EGL-Registry/api

.PHONY: me-ui-libs
me-ui-libs: | prepare-build
	+@$(MAKE) --no-print-directory -C "$(NBT_SDK_ROOT)" BUILD_DIR="$(offscreen)" \
		CXXFLAGS=$(call q,$(offscreen_cxxflags)) $(offscreen_libs) $(offscreen_objs)
$(offscreen_libs) $(offscreen_objs): me-ui-libs ;

test-ui: $(BUILD_DIR)/test-ui $(BUILD_DIR)/test-fuel-menu
	@set -e; for suite in $^; do "$$suite"; done
	@# --only with a name that matches no test must fail, never pass by running nothing.
	@if "$(BUILD_DIR)/test-fuel-menu" --only=no_such_test_name 2>/dev/null; then \
	  echo "test-fuel-menu --only accepted an unknown test name" >&2; exit 1; fi
$(BUILD_DIR)/test-ui: tests/test_ui_regressions.cpp $(test_objs) $(offscreen_objs) $(offscreen_libs) $(host_stamp)
	$(CXX) $(host_cxx) -UNDEBUG $(dep) $< $(test_objs) \
		$(offscreen_objs) $(offscreen_libs) $(test_link) -o $@

# The vehicle's fuel settings with invented car-data values; never the desktop fixture.
$(BUILD_DIR)/test-fuel-menu: tests/test_fuel_menu.cpp $(test_objs) $(offscreen_objs) $(offscreen_libs) $(host_stamp)
	$(CXX) $(filter-out -DME_HOST_PREVIEW=1,$(host_cxx)) -UME_HOST_PREVIEW -UNDEBUG $(dep) $< $(test_objs) \
		$(offscreen_objs) $(offscreen_libs) $(test_link) -o $@

# Same main.cpp as ARM, with host SDK plumbing for tests and no simulated
# vehicle inputs. This executable is never packaged or distributed.
check-lifecycle: $(BUILD_DIR)/lifecycle-fixture $(BUILD_DIR)/refuse-swap.so
	$(PYTHON) tests/test_lifecycle.py "$<"
# One object per source, so each keeps its own header dependencies.
fixture_cxx = $(filter-out -DME_HOST_PREVIEW=1,$(host_cxx)) -UME_HOST_PREVIEW -DME_SWAP_RESULT=1
$(BUILD_DIR)/main-fixture.o: src/main.cpp $(host_stamp)
	$(CXX) $(fixture_cxx) $(dep) -c $< -o $@
$(BUILD_DIR)/prefs-fixture.o: src/preference_store.cpp $(host_stamp)
	$(CXX) $(fixture_cxx) $(dep) -c $< -o $@
# A display that refuses frames when told to (LD_PRELOAD in the test).
$(BUILD_DIR)/refuse-swap.so: tests/refuse_swap.c $(host_stamp)
	$(CC) $(test_c) $(dep) -shared -fPIC $< -ldl -o $@
$(BUILD_DIR)/swap-fixture.o: src/swap_result.c $(host_stamp)
	$(CC) $(test_c) $(dep) -c $< -o $@
$(BUILD_DIR)/lifecycle-fixture: $(BUILD_DIR)/main-fixture.o $(BUILD_DIR)/prefs-fixture.o $(BUILD_DIR)/swap-fixture.o $(test_objs) $(NBT_SDK_UI_HOST_LIBS) $(host_stamp)
	$(CXX) $(BUILD_DIR)/main-fixture.o $(BUILD_DIR)/prefs-fixture.o $(BUILD_DIR)/swap-fixture.o $(test_objs) $(NBT_SDK_UI_HOST_LIBS) \
		-Wl,--wrap=eglSwapBuffers $(host_link) -o $@

ifneq ($(mod_goals),)
# A module must use the pinned tools, not a path or command-line override
# inherited from an unrelated build. Set NBT_TOOLCHAIN to move the whole kit.
expected_tools := $(addprefix $(NBT_TOOLCHAIN)/bin/,clang clang++ llvm-ar ld.lld llvm-readelf)
ifneq ($(NBT_MOD_CC) $(NBT_MOD_CXX) $(NBT_MOD_AR) $(NBT_MOD_LD) $(NBT_MOD_READELF),$(expected_tools))
$(error Use the tools from NBT_TOOLCHAIN for an ARM module)
endif
# Use Clang's size optimization on our objects only. Keep the pinned SDK's
# rendering libraries, ARM instruction/float ABI, unwind tables and fonts.
module_c = $(NBT_MOD_CFLAGS) $(APP_INC) $(CPPFLAGS) -Oz $(C_WARN) $(CFLAGS)
module_cxx = $(NBT_MOD_CXXFLAGS) $(APP_INC) $(CPPFLAGS) -Oz $(CXX_WARN) $(CXXFLAGS)
# Some runtime archives carry non-loaded DWARF even in production. Strip
# only that data at link time, before the SDK checks this exact file. Keep
# the static/ARM mapping symbols for its instruction check and crash triage.
# Diagnostic build: make module BUILD_DIR=build-dwarf ME_KEEP_DWARF=1 ...
ME_KEEP_DWARF ?= 0
ifeq ($(ME_KEEP_DWARF),0)
NBT_MOD_LDFLAGS += --strip-debug
else ifneq ($(ME_KEEP_DWARF),1)
$(error ME_KEEP_DWARF must be 0 or 1)
endif
module_objs := $(BUILD_DIR)/main-mod.o $(BUILD_DIR)/mix-mod.o $(BUILD_DIR)/state-mod.o $(BUILD_DIR)/prefs-mod.o
module_stamp := $(BUILD_DIR)/.module-config
module_image := $(BUILD_DIR)/methanol.so
module_license := MPL-2.0 AND MIT
module: $(module_image) $(module_image).map

# Even when make module is up to date, verify its actual ELF and link map.
# This does not use Manager's signing tool or produce an installable package.
check-package: test-package module
	$(PYTHON) -B "$(NBT_SDK_ROOT)/tools/check_module.py" --readelf "$(NBT_MOD_READELF)" \
		--objdump "$(NBT_TOOLCHAIN)/bin/llvm-objdump" --map "$(module_image).map" \
		--app-license "$(module_license)" "$(module_image)"
	$(PYTHON) -B tools/check_package.py "$(module_image)"

$(module_stamp): FORCE | prepare-build
	@$(check) stamp "$@" --value=$(call q,$(sdk_key)) \
		--value=$(call q,$(module_c)) --value=$(call q,$(module_cxx)) \
		--value=$(call q,$(NBT_MOD_LD) $(NBT_MOD_LDFLAGS) $(NBT_MOD_APP_LIBS) $(NBT_MOD_CHECK))

$(BUILD_DIR)/main-mod.o: src/main.cpp $(module_stamp) | nbt-sdk-mod
	$(NBT_MOD_CXX) $(module_cxx) $(dep) -c $< -o $@
$(BUILD_DIR)/mix-mod.o: src/core/methanol_mix.c $(module_stamp) | nbt-sdk-mod
	$(NBT_MOD_CC) $(module_c) $(dep) -c $< -o $@
$(BUILD_DIR)/state-mod.o: src/core/methanol_state.c $(module_stamp) | nbt-sdk-mod
	$(NBT_MOD_CC) $(module_c) $(dep) -c $< -o $@
# Settings file in Manager's data folder, with the QNX6 commit sequence.
$(BUILD_DIR)/prefs-mod.o: src/preference_store.cpp $(module_stamp) | nbt-sdk-mod
	$(NBT_MOD_CXX) $(module_cxx) -DME_PREFS_MANAGER_QNX6=1 $(dep) -c $< -o $@
# The SDK checker needs both files. If either one is lost, relink the pair.
$(module_image) $(module_image).map &: $(module_objs) $(NBT_SDK_MOD_DEPS) $(module_stamp)
	$(call nbt_module_link,$(module_image),$(module_objs),$(module_license))

# The vehicle build since 0.3.0: an ordinary QNX 6.5 program, linking the
# car's own libraries when it starts (no nbt-runner), because only a native
# program has NBT Manager's diagnostics channel, for the engine's ethanol
# reading (ME_ENGINE_DIAG). Same pinned toolchain and SDK UI libraries.
native_c = $(NBT_QNX_CFLAGS) $(APP_INC) $(CPPFLAGS) -O2 $(C_WARN) $(CFLAGS)
native_cxx = $(NBT_QNX_CXXFLAGS) $(NBT_QNX_SDK_INC) $(APP_INC) -DME_ENGINE_DIAG=1 -DME_NATIVE_QNX=1 $(CPPFLAGS) -O2 $(CXX_WARN) $(CXXFLAGS)
native_objs := $(addprefix $(BUILD_DIR)/,main-qnx.o mix-qnx.o state-qnx.o prefs-qnx.o)
# The original NBT opens its graphics libraries at run time (src/x86_no_gles.c):
# its program links none of them, so the loader finds all it needs.
native_libs := $(NBT_SDK_QNX_LDLIBS)
ifeq ($(QNX_CPU),x86)
native_objs += $(BUILD_DIR)/no-gles-qnx.o
native_libs := $(filter-out -lscreen -lEGL -lGLESv2,$(NBT_SDK_QNX_LDLIBS))
else
# The NBT Evo's display answers each frame through eglSwapBuffers; the SDK
# ignores that answer, so it is kept at the link (src/swap_result.c).
native_cxx += -DME_SWAP_RESULT=1
native_objs += $(BUILD_DIR)/swap-qnx.o
native_libs := --wrap=eglSwapBuffers $(native_libs)
endif
native_image := $(BUILD_DIR)/methanol
# The linked program keeps its symbol tables for reading crash addresses on
# the PC; the car gets a copy without them (about 290 KB smaller unpacked,
# 61 KiB in the package). Its loaded sections are byte for byte the same.
native_full := $(BUILD_DIR)/methanol.full
native_stamp := $(BUILD_DIR)/.native-config
native: $(native_image)

# The program's shape: a dynamically linked ARM QNX executable without the
# module note (NBT Manager would hand a payload with it to nbt-runner).
check-native: test-package native
	$(NBT_MOD_READELF) -h -d $(native_image)
	@$(NBT_MOD_READELF) -h $(native_image) | grep -q 'EXEC' || { echo "not an executable"; exit 1; }
	@! $(NBT_MOD_READELF) -n $(native_image) | grep -q 'NBT' || { echo "unexpected NBT module note"; exit 1; }
	$(PYTHON) -B tools/check_package.py --native --cpu $(QNX_CPU) "$(native_image)"

$(native_stamp): FORCE | prepare-build
	@$(check) stamp "$@" --value=$(call q,$(sdk_key)) \
		--value=$(call q,$(native_c)) --value=$(call q,$(native_cxx)) \
		--value=$(call q,$(NBT_MOD_LD) $(NBT_QNX_LDFLAGS) $(native_libs) $(NBT_QNX_LDLIBS))

$(BUILD_DIR)/main-qnx.o: src/main.cpp $(native_stamp) | nbt-sdk-qnx
	$(NBT_QNX_CXX) $(native_cxx) $(dep) -c $< -o $@
$(BUILD_DIR)/mix-qnx.o: src/core/methanol_mix.c $(native_stamp)
	$(NBT_QNX_CC) $(native_c) $(dep) -c $< -o $@
$(BUILD_DIR)/state-qnx.o: src/core/methanol_state.c $(native_stamp)
	$(NBT_QNX_CC) $(native_c) $(dep) -c $< -o $@
$(BUILD_DIR)/no-gles-qnx.o: src/x86_no_gles.c $(native_stamp)
	$(NBT_QNX_CC) $(native_c) $(NBT_QNX_SDK_INC) $(dep) -c $< -o $@
$(BUILD_DIR)/swap-qnx.o: src/swap_result.c $(native_stamp)
	$(NBT_QNX_CC) $(native_c) $(dep) -c $< -o $@
$(BUILD_DIR)/prefs-qnx.o: src/preference_store.cpp $(native_stamp)
	$(NBT_QNX_CXX) $(native_cxx) -DME_PREFS_MANAGER_QNX6=1 $(dep) -c $< -o $@
$(native_full): $(native_objs) $(NBT_SDK_UI_QNX_LIBS) $(native_stamp) | nbt-sdk-qnx
	$(call nbt_qnx_link,$@,$(native_objs) $(NBT_SDK_UI_QNX_LIBS),$(native_libs))
$(native_image): $(native_full)
	$(NBT_TOOLCHAIN)/bin/llvm-strip --strip-all -o $@ $<
endif
endif

clean:
	@$(check) clean $(call q,$(BUILD_DIR))

-include $(wildcard $(BUILD_DIR)/*.d)
