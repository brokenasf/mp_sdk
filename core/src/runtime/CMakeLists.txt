set(mp_vendor "${PROJECT_SOURCE_DIR}/vendor")

add_library(mp_game SHARED mp_session.cpp session_abi.cpp)
add_library(mp::runtime ALIAS mp_game)
mp_configure(mp_game)
target_compile_definitions(mp_game PRIVATE MP_GAME_BUILD)
target_include_directories(mp_game PUBLIC
    "$<BUILD_INTERFACE:${mp_sdk_include}>"
    $<INSTALL_INTERFACE:include>
    PRIVATE ..)
set_target_properties(mp_game PROPERTIES CXX_VISIBILITY_PRESET hidden EXPORT_NAME runtime)

if(WIN32)
    if(NOT MSVC OR NOT CMAKE_CXX_COMPILER_ARCHITECTURE_ID MATCHES "^(X86|x64)$")
        message(FATAL_ERROR "The native Windows runtime requires MSVC x86 or x64.")
    endif()

    add_library(mp_minhook STATIC
        "${mp_vendor}/minhook/lib/buffer.c"
        "${mp_vendor}/minhook/lib/hde/hde32.c"
        "${mp_vendor}/minhook/lib/hde/hde64.c"
        "${mp_vendor}/minhook/lib/hook.c"
        "${mp_vendor}/minhook/lib/trampoline.c")
    target_include_directories(mp_minhook PRIVATE "${PROJECT_SOURCE_DIR}")
    target_compile_definitions(mp_minhook PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)

    add_library(mp_imgui OBJECT
        "${mp_vendor}/imgui/imgui.cpp"
        "${mp_vendor}/imgui/imgui_draw.cpp"
        "${mp_vendor}/imgui/imgui_widgets.cpp"
        "${mp_vendor}/imgui/imgui_stdlib.cpp"
        "${mp_vendor}/imgui/imgui_impl_win32.cpp"
        "${mp_vendor}/imgui/imgui_impl_dx11.cpp")
    target_compile_definitions(mp_imgui PRIVATE MP_GAME_BUILD WIN32_LEAN_AND_MEAN NOMINMAX)

    target_sources(mp_game PRIVATE
        ../hooking/hook_scope.cpp
        ../hooking/mapped_hooks.cpp
        ../hooking/hooking.cpp
        ../hooking/hooks/hook_dxgi.cpp
        ../memory/windows/mapped_image.cpp
        ../memory/windows/patch.cpp
        ../memory/windows/signature_resolve.cpp
        ../platform/windows/diagnostics/crash_log.cpp
        ../platform/windows/diagnostics/log.cpp
        ../platform/windows/dllmain.cpp
        ../platform/windows/overlay/dxgi_methods.c
        ../platform/windows/overlay/imgui_dx11.cpp
        windows/runtime.cpp)
    target_include_directories(mp_game PRIVATE "${mp_vendor}")
    target_include_directories(mp_game PUBLIC "$<BUILD_INTERFACE:${mp_vendor}/imgui>")
    target_compile_definitions(mp_game PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_link_libraries(mp_game PRIVATE mp_imgui mp_minhook d3d11 dxgi d3dcompiler dwmapi imm32 comctl32)

    set(chat_widget ../platform/windows/overlay/imgui_chat.cpp)
    add_library(mp_chat_dx11 STATIC ${chat_widget})
    add_library(mp::chat_dx11 ALIAS mp_chat_dx11)
    mp_configure(mp_chat_dx11)
    set_target_properties(mp_chat_dx11 PROPERTIES EXPORT_NAME chat_dx11)
    target_include_directories(mp_chat_dx11 PRIVATE "${mp_vendor}/imgui")
    target_compile_definitions(mp_chat_dx11 PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_link_libraries(mp_chat_dx11 PUBLIC mp::runtime)

    add_library(mp_chat_opengl STATIC ${chat_widget}
        ../platform/windows/overlay/imgui_chat_gl.cpp
        "${mp_vendor}/imgui/imgui.cpp"
        "${mp_vendor}/imgui/imgui_draw.cpp"
        "${mp_vendor}/imgui/imgui_widgets.cpp"
        "${mp_vendor}/imgui/imgui_impl_win32.cpp"
        "${mp_vendor}/imgui/imgui_impl_opengl2.cpp")
    add_library(mp::chat_opengl ALIAS mp_chat_opengl)
    mp_configure(mp_chat_opengl)
    set_target_properties(mp_chat_opengl PROPERTIES EXPORT_NAME chat_opengl)
    target_include_directories(mp_chat_opengl PRIVATE "${mp_sdk_include}" "${mp_vendor}/imgui")
    target_compile_definitions(mp_chat_opengl PRIVATE MP_IMGUI_STATIC WIN32_LEAN_AND_MEAN NOMINMAX)
    target_link_libraries(mp_chat_opengl PRIVATE opengl32 gdi32 imm32 dwmapi)
    install(TARGETS mp_chat_dx11 mp_chat_opengl EXPORT mp_sdk_targets ARCHIVE DESTINATION lib)
    install(FILES "${mp_sdk_include}/mp_runtime.h"
        "${mp_vendor}/imgui/imgui.h"
        "${mp_vendor}/imgui/imconfig.h"
        "${mp_vendor}/imgui/imgui_stdlib.h" DESTINATION include)
    install(FILES "${mp_sdk_include}/mp/runtime/lifecycle.h"
        "${mp_sdk_include}/mp/runtime/native_hook.h"
        "${mp_sdk_include}/mp/runtime/memory.h"
        "${mp_sdk_include}/mp/runtime/overlay.h"
        "${mp_sdk_include}/mp/runtime/patch.h"
        "${mp_sdk_include}/mp/runtime/signature.h" DESTINATION include/mp/runtime)
    install(FILES "${mp_vendor}/imgui/LICENSE.txt" DESTINATION licenses RENAME imgui.txt)
    install(FILES "${mp_vendor}/minhook/minhook.hpp" DESTINATION licenses)
endif()

install(TARGETS mp_game EXPORT mp_sdk_targets
    RUNTIME DESTINATION bin LIBRARY DESTINATION lib ARCHIVE DESTINATION lib)
install(FILES "${mp_sdk_include}/mp_game.h" DESTINATION include)
install(FILES "${mp_sdk_include}/mp/runtime/abi.h"
    "${mp_sdk_include}/mp/runtime/event.h"
    "${mp_sdk_include}/mp/runtime/result.h"
    "${mp_sdk_include}/mp/runtime/session.h"
    "${mp_sdk_include}/mp/runtime/session_callbacks.h"
    "${mp_sdk_include}/mp/runtime/session_types.h" DESTINATION include/mp/runtime)
