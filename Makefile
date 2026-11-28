.DEFAULT_GOAL := all

ifeq ($(OS),Windows_NT)
PRESET ?= windows
else ifeq ($(shell uname -s),Darwin)
PRESET ?= macos
else
PRESET ?= linux
endif

BUILD_DIR ?= build/$(PRESET)

adapter_makefiles := $(wildcard adapters/*/build.mk)
adapter_names := $(patsubst adapters/%/build.mk,%,$(adapter_makefiles))
include $(adapter_makefiles)

make_targets := all configure client server launcher test build-adapter
ifneq ($(filter build-adapter,$(MAKECMDGOALS)),)
ifeq ($(adapter_names),)
$(error No adapters registered in adapters/*/build.mk)
endif
adapter_args := $(filter-out $(make_targets),$(MAKECMDGOALS))
ADAPTER ?= $(adapter_args)
ifneq ($(words $(ADAPTER)),1)
$(error Usage: make build-adapter <name>. Available adapters: $(adapter_names))
endif
ifeq ($(filter $(adapter_names),$(ADAPTER)),)
$(error Unknown adapter "$(ADAPTER)". Available adapters: $(adapter_names))
endif
ifneq ($(adapter_args),)
ifneq ($(adapter_args),$(ADAPTER))
$(error Pass one adapter name)
endif
.PHONY: $(adapter_args)
$(adapter_args): build-adapter
endif
endif

# The native goals share CMake trees, including when make is called with -j.
.NOTPARALLEL:
.PHONY: $(make_targets)

all: client server

configure:
	cmake --preset "$(PRESET)" -B "$(BUILD_DIR)" $(CMAKE_ARGS) -DBUILD_TESTING=ON

client: configure
	cmake --build "$(BUILD_DIR)" --config Release --parallel --target release_client
ifeq ($(OS):$(PRESET),Windows_NT:windows)
	$(MAKE) PRESET=windows-x86 BUILD_DIR=build/windows-x86 client
endif

server: configure
	cmake --build "$(BUILD_DIR)" --config Release --parallel --target release_server

ifeq ($(OS),Windows_NT)
launcher: configure
	cmake --build "$(BUILD_DIR)" --config Release --target launcher
else
launcher:
	$(error make launcher requires Windows and Visual Studio 2022)
endif

build-adapter:
	cmake --preset "$(ADAPTER_PRESET_$(ADAPTER))" $(CMAKE_ARGS) -DBUILD_TESTING=ON
	cmake --build --preset "$(ADAPTER_PRESET_$(ADAPTER))" --parallel --target "release_adapter_$(ADAPTER)"

test: configure
	cmake --build "$(BUILD_DIR)" --config Release --parallel
	ctest --test-dir "$(BUILD_DIR)" -C Release --output-on-failure --no-tests=error
