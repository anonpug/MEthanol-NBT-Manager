# SPDX-License-Identifier: MPL-2.0
.DEFAULT_GOAL := test
.DELETE_ON_ERROR:
BUILD_DIR ?= build
NBT_SDK_DIR ?= ../sdk
NBT_SDK_BUILD_DIR ?= $(abspath $(BUILD_DIR)/sdk)
PIN := 0ea6d572efcde40a8f32a22d41b224fd50cd980b
CXX ?= c++
FLAGS := -std=c++11 -Wall -Wextra -Werror -pedantic -fno-exceptions -fno-rtti
.PHONY: test module verify-pin
$(BUILD_DIR):
	mkdir -p "$@"
test: $(BUILD_DIR)/model-tests
	"$<"
	python3 -B tests/test_scope.py
$(BUILD_DIR)/model-tests: tests/model.cpp shadow.hpp | $(BUILD_DIR)
	$(CXX) $(FLAGS) -O2 -I. $< -o $@
ifneq ($(filter module,$(MAKECMDGOALS)),)
include $(NBT_SDK_DIR)/nbt-sdk.mk
NBT_MOD_LDFLAGS += --strip-debug
verify-pin:
	@test "$$(git -C "$(NBT_SDK_DIR)" rev-parse HEAD)" = "$(PIN)"
	@test -z "$$(git -C "$(NBT_SDK_DIR)" status --porcelain --untracked-files=no)"
module: verify-pin nbt-sdk-mod $(BUILD_DIR)/meparkshadow.so $(BUILD_DIR)/meparkshadow.so.map
	$(NBT_MOD_CHECK) --map $(BUILD_DIR)/meparkshadow.so.map --app-license MPL-2.0 $(BUILD_DIR)/meparkshadow.so
$(BUILD_DIR)/main.o: main.cpp shadow.hpp | $(BUILD_DIR) verify-pin
	$(NBT_MOD_CXX) $(NBT_MOD_CXXFLAGS) $(NBT_SDK_INC) $(NBT_SDK_UI_INC) -Oz -Wall -Wextra -Werror -c $< -o $@
$(BUILD_DIR)/meparkshadow.so $(BUILD_DIR)/meparkshadow.so.map &: $(BUILD_DIR)/main.o $(NBT_SDK_MOD_DEPS) | verify-pin
	$(call nbt_module_link,$(BUILD_DIR)/meparkshadow.so,$(BUILD_DIR)/main.o,MPL-2.0)
endif

# Developer-only native integration tests; the test display is not distributed.
ifneq ($(filter fixture,$(MAKECMDGOALS)),)
ifeq ($(filter module,$(MAKECMDGOALS)),)
include $(NBT_SDK_DIR)/nbt-sdk.mk
endif
.PHONY: fixture
fixture: $(BUILD_DIR)/probe-fixture
	python3 -B tests/lifecycle.py "$<"
$(BUILD_DIR)/probe-fixture: main.cpp shadow.hpp tests/mesa.cpp $(NBT_SDK_UI_HOST_LIBS) | $(BUILD_DIR)
	$(CXX) $(CPPFLAGS) $(CXXFLAGS) $(FLAGS) -O2 -I. $(NBT_SDK_INC) $(NBT_SDK_UI_INC) \
		tests/mesa.cpp main.cpp $(NBT_SDK_UI_HOST_LIBS) $(LDFLAGS) $(NBT_SDK_HOST_LDLIBS) -o $@
endif
