# SPDX-License-Identifier: MPL-2.0
# MEthanol engine check: read-only engine computer probe (see README.md).
#   make test                                  desktop model tests, no SDK
#   make qnx NBT_SDK_DIR=/path/to/sdk          the car's native QNX program
.DEFAULT_GOAL := test
.DELETE_ON_ERROR:
BUILD_DIR ?= build
NBT_SDK_DIR ?= ../../../sdk
NBT_SDK_BUILD_DIR ?= $(abspath $(BUILD_DIR)/sdk)
PIN := 0ea6d572efcde40a8f32a22d41b224fd50cd980b
CXX ?= c++
PYTHON ?= python3
FLAGS := -std=c++11 -Wall -Wextra -Werror -pedantic
.PHONY: test qnx verify-pin
$(BUILD_DIR):
	mkdir -p "$@"
test: $(BUILD_DIR)/model-tests
	"$<"
$(BUILD_DIR)/model-tests: tests/model.cpp probe.hpp | $(BUILD_DIR)
	$(CXX) $(FLAGS) -O2 -I. $< -o $@

ifneq ($(filter qnx,$(MAKECMDGOALS)),)
include $(NBT_SDK_DIR)/nbt-sdk.mk
verify-pin:
	@test "$$(git -C "$(NBT_SDK_DIR)" rev-parse HEAD)" = "$(PIN)"
	@test -z "$$(git -C "$(NBT_SDK_DIR)" status --porcelain --untracked-files=no)"
probe := $(BUILD_DIR)/meethprobe
qnx: verify-pin $(probe)
	$(NBT_MOD_READELF) -h -d $(probe)
	@! $(NBT_MOD_READELF) -n $(probe) | grep -q 'NBT' || { echo "unexpected NBT module note"; exit 1; }
$(BUILD_DIR)/main-qnx.o: main.cpp probe.hpp | $(BUILD_DIR) verify-pin
	$(NBT_QNX_CXX) $(NBT_QNX_CXXFLAGS) $(NBT_QNX_SDK_INC) $(NBT_SDK_UI_INC) -std=c++11 -O2 \
		-Wall -Wextra -Werror -I. -c $< -o $@
$(probe): $(BUILD_DIR)/main-qnx.o $(NBT_SDK_UI_QNX_LIBS) | nbt-sdk-qnx verify-pin
	$(call nbt_qnx_link,$@,$(BUILD_DIR)/main-qnx.o $(NBT_SDK_UI_QNX_LIBS),$(NBT_SDK_QNX_LDLIBS))
endif
