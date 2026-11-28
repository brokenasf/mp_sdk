.DEFAULT_GOAL := all

ifeq ($(OS),Windows_NT)
PRESET ?= windows
else ifeq ($(shell uname -s),Darwin)
PRESET ?= macos
else
PRESET ?= linux
endif

BUILD_DIR ?= build/$(PRESET)

# These goals share one CMake build tree, including when make is called with -j.
.NOTPARALLEL:
.PHONY: all configure client server test

all: client server

configure:
	cmake --preset "$(PRESET)" -B "$(BUILD_DIR)" $(CMAKE_ARGS) -DBUILD_TESTING=ON

client: configure
	cmake --build "$(BUILD_DIR)" --config Release --parallel --target mp_headless mp_game

server: configure
	cmake --build "$(BUILD_DIR)" --config Release --parallel --target server_dedicated

test: configure
	cmake --build "$(BUILD_DIR)" --config Release --parallel
	ctest --test-dir "$(BUILD_DIR)" -C Release --output-on-failure --no-tests=error
