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
