cmake_minimum_required(VERSION 3.20)
project(mp_game VERSION 1.0.0 LANGUAGES C CXX)

add_library(mp_game SHARED core/src/mp_game.cpp)
target_compile_features(mp_game PRIVATE cxx_std_17)
target_compile_definitions(mp_game PRIVATE MP_GAME_BUILD)
target_include_directories(mp_game PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/core/include>
    $<INSTALL_INTERFACE:include>)
set_target_properties(mp_game PROPERTIES CXX_EXTENSIONS OFF CXX_VISIBILITY_PRESET hidden)

if(WIN32)
    if(NOT MSVC OR NOT CMAKE_SIZEOF_VOID_P EQUAL 8)
        message(FATAL_ERROR "The native Windows runtime requires MSVC x64.")
    endif()

    add_library(mp_minhook STATIC
        vendor/minhook/lib/buffer.c
        vendor/minhook/lib/hde/hde32.c
        vendor/minhook/lib/hde/hde64.c
        vendor/minhook/lib/hook.c
        vendor/minhook/lib/trampoline.c)
    target_include_directories(mp_minhook PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_compile_definitions(mp_minhook PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)

    add_library(mp_imgui OBJECT
        vendor/imgui/imgui.cpp
        vendor/imgui/imgui_draw.cpp
        vendor/imgui/imgui_widgets.cpp
        vendor/imgui/imgui_stdlib.cpp
        vendor/imgui/imgui_impl_win32.cpp
        vendor/imgui/imgui_impl_dx11.cpp)
    target_compile_definitions(mp_imgui PRIVATE MP_GAME_BUILD WIN32_LEAN_AND_MEAN NOMINMAX)

    target_sources(mp_game PRIVATE
        core/src/windows/dllmain.cpp
        core/src/windows/runtime.cpp
        core/src/windows/log.cpp
        core/src/windows/crash_log.cpp
        core/src/windows/hooking.cpp
        core/src/windows/signature_resolve.cpp
        core/src/windows/imgui_dx11.cpp
        core/src/windows/imgui_hooks.cpp
        core/src/windows/dxgi_methods.c)
    target_include_directories(mp_game PRIVATE vendor)
    target_include_directories(mp_game PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/vendor/imgui>)
    target_compile_definitions(mp_game PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_compile_options(mp_game PRIVATE /W4 /permissive-)
    target_link_libraries(mp_game PRIVATE mp_imgui mp_minhook d3d11 dxgi d3dcompiler dwmapi imm32 comctl32)

    install(FILES core/include/mp_runtime.h vendor/imgui/imgui.h vendor/imgui/imconfig.h
        vendor/imgui/imgui_stdlib.h DESTINATION include)
    install(FILES vendor/imgui/LICENSE.txt DESTINATION licenses RENAME imgui.txt)
    install(FILES vendor/minhook/minhook.hpp DESTINATION licenses)
else()
    target_compile_options(mp_game PRIVATE -Wall -Wextra -Wpedantic)
endif()

install(TARGETS mp_game RUNTIME DESTINATION bin LIBRARY DESTINATION lib ARCHIVE DESTINATION lib)
install(FILES core/include/mp_game.h DESTINATION include)

include(CTest)
if(BUILD_TESTING AND WIN32)
    add_executable(mp_game_smoke examples/windows_smoke.cpp)
    target_compile_features(mp_game_smoke PRIVATE cxx_std_17)
    target_compile_definitions(mp_game_smoke PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_link_libraries(mp_game_smoke PRIVATE mp_game d3d11 dxgi)
    add_test(NAME runtime_smoke COMMAND mp_game_smoke)
endif()