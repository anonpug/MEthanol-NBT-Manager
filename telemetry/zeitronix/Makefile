# SPDX-License-Identifier: MPL-2.0
.DEFAULT_GOAL := test
.DELETE_ON_ERROR:
BUILD_DIR ?= build
CXX ?= c++
WARN := -std=c++11 -Wall -Wextra -Werror -pedantic
.PHONY: test test-sanitize
$(BUILD_DIR):
	mkdir -p "$@"
test: $(BUILD_DIR)/eca-test
	"$<"
test-sanitize: $(BUILD_DIR)/eca-sanitize
	"$<"
$(BUILD_DIR)/eca-test: test.cpp eca.hpp | $(BUILD_DIR)
	$(CXX) $(WARN) $(CXXFLAGS) -O2 -UNDEBUG $< -o "$@"
$(BUILD_DIR)/eca-sanitize: test.cpp eca.hpp | $(BUILD_DIR)
	$(CXX) $(WARN) $(CXXFLAGS) -O1 -g -UNDEBUG -fno-omit-frame-pointer -fsanitize=address,undefined $< -o "$@"

CORE := ../../src/core
C_WARN := -std=c99 -Wall -Wextra -Werror -pedantic
test: measured
.PHONY: measured measured-sanitize
measured: $(BUILD_DIR)/measured-plan
	"$<"
measured-sanitize: $(BUILD_DIR)/measured-plan-sanitize
	"$<"
$(BUILD_DIR)/mix.o: $(CORE)/methanol_mix.c $(CORE)/methanol_mix.h | $(BUILD_DIR)
	$(CC) $(C_WARN) $(CFLAGS) -O2 -c $< -o "$@"
$(BUILD_DIR)/mix-sanitize.o: $(CORE)/methanol_mix.c $(CORE)/methanol_mix.h | $(BUILD_DIR)
	$(CC) $(C_WARN) $(CFLAGS) -O1 -g -fsanitize=address,undefined -c $< -o "$@"
$(BUILD_DIR)/measured-plan: test_measured_plan.cpp measured_plan.hpp eca.hpp $(BUILD_DIR)/mix.o
	$(CXX) $(WARN) $(CXXFLAGS) -I../../src -O2 -UNDEBUG test_measured_plan.cpp $(BUILD_DIR)/mix.o -o "$@"
$(BUILD_DIR)/measured-plan-sanitize: test_measured_plan.cpp measured_plan.hpp eca.hpp $(BUILD_DIR)/mix-sanitize.o
	$(CXX) $(WARN) $(CXXFLAGS) -I../../src -O1 -g -UNDEBUG -fsanitize=address,undefined test_measured_plan.cpp $(BUILD_DIR)/mix-sanitize.o -o "$@"
