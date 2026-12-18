# SPDX-License-Identifier: MPL-2.0
# Derived in part from NBTFoundry/template; see NOTICE.md.
.DEFAULT_GOAL := test
BUILD_DIR ?= build
NBT_SDK_DIR ?= ../sdk
CC ?= gcc
CXX ?= g++
C_WARN := -std=c99 -O2 -Wall -Wextra -Werror -pedantic
CXX_WARN := -std=c++11 -O2 -Wall -Wextra -Werror -fno-exceptions -fno-rtti

.PHONY: test clean host module
test: $(BUILD_DIR)/test-planner $(BUILD_DIR)/test-workspace
	$(BUILD_DIR)/test-planner
	$(BUILD_DIR)/test-workspace
	@echo "MEthanol planner tests passed"

$(BUILD_DIR)/test-planner: tests/test_planner.cpp src/planner.hpp $(BUILD_DIR)/mix-test.o
	@mkdir -p $(dir $@)
	$(CXX) $(CXX_WARN) -Isrc tests/test_planner.cpp $(BUILD_DIR)/mix-test.o -o $@

$(BUILD_DIR)/mix-test.o: src/core/methanol_mix.c src/core/methanol_mix.h
	@mkdir -p $(dir $@)
	$(CC) $(C_WARN) -c $< -o $@

$(BUILD_DIR)/test-workspace: tests/test_workspace.cpp src/workspace.hpp src/core/methanol_state.h $(BUILD_DIR)/mix-test.o $(BUILD_DIR)/state-test.o
	@mkdir -p $(dir $@)
	$(CXX) $(CXX_WARN) -Isrc tests/test_workspace.cpp $(BUILD_DIR)/mix-test.o $(BUILD_DIR)/state-test.o -o $@

$(BUILD_DIR)/state-test.o: src/core/methanol_state.c src/core/methanol_state.h src/core/methanol_mix.h
	@mkdir -p $(dir $@)
	$(CC) $(C_WARN) -c $< -o $@

ifneq ($(filter host module,$(MAKECMDGOALS)),)
NBT_SDK_BUILD_DIR := $(abspath $(BUILD_DIR))/sdk
include $(NBT_SDK_DIR)/nbt-sdk.mk
APP_INC := $(NBT_SDK_INC) $(NBT_SDK_UI_INC) -Isrc
MODULE_OBJECTS := $(BUILD_DIR)/main-mod.o $(BUILD_DIR)/mix-mod.o

host: $(BUILD_DIR)/methanol-host
$(BUILD_DIR)/main-host.o: src/main.cpp src/planner.hpp src/workspace.hpp src/core/methanol_mix.h src/core/methanol_state.h
	@mkdir -p $(dir $@)
	$(CXX) -DME_HOST_PREVIEW=1 $(APP_INC) $(CXX_WARN) -MMD -MP -c $< -o $@
$(BUILD_DIR)/methanol-host: $(BUILD_DIR)/main-host.o $(BUILD_DIR)/mix-test.o $(BUILD_DIR)/state-test.o $(NBT_SDK_UI_HOST_LIBS)
	$(CXX) $^ $(NBT_SDK_HOST_LDLIBS) -o $@

module: $(BUILD_DIR)/methanol.so
$(BUILD_DIR)/main-mod.o: src/main.cpp src/core/methanol_mix.h | nbt-sdk-mod
	@mkdir -p $(dir $@)
	$(NBT_MOD_CXX) $(NBT_MOD_CXXFLAGS) $(APP_INC) $(CXX_WARN) -MMD -MP -c $< -o $@
$(BUILD_DIR)/mix-mod.o: src/core/methanol_mix.c src/core/methanol_mix.h | nbt-sdk-mod
	@mkdir -p $(dir $@)
	$(NBT_MOD_CC) $(NBT_MOD_CFLAGS) $(APP_INC) $(C_WARN) -MMD -MP -c $< -o $@
$(BUILD_DIR)/methanol.so: $(MODULE_OBJECTS) $(NBT_SDK_MOD_DEPS)
	$(call nbt_module_link,$@,$(MODULE_OBJECTS),MPL-2.0 AND MIT)
endif

clean:
	rm -rf -- "$(BUILD_DIR)"

-include $(wildcard $(BUILD_DIR)/*.d)
