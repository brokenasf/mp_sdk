find_package(Threads REQUIRED)

add_executable(mp_headless headless_client/main.cpp)
mp_configure(mp_headless)
target_link_libraries(mp_headless PRIVATE mp::client Threads::Threads)

add_executable(mp_sandbox_server sandbox/server.cpp)
mp_configure(mp_sandbox_server)
target_link_libraries(mp_sandbox_server PRIVATE mp::server Threads::Threads)

add_library(mp_sandbox_server_adapter MODULE sandbox/server_adapter.c)
target_include_directories(mp_sandbox_server_adapter PRIVATE "${mp_sdk_include}")
install(TARGETS mp_sandbox_server_adapter LIBRARY DESTINATION examples/sandbox RUNTIME DESTINATION examples/sandbox)
install(DIRECTORY sandbox/resources DESTINATION examples/sandbox)

add_executable(mp_custom_dedicated custom_packet/dedicated.cpp)
mp_configure(mp_custom_dedicated)
target_link_libraries(mp_custom_dedicated PRIVATE mp_dedicated_console)

add_executable(mp_custom_client custom_packet/client.cpp)
mp_configure(mp_custom_client)
target_link_libraries(mp_custom_client PRIVATE mp::client Threads::Threads)
mp_copy_client_dll(mp_headless mp_custom_client)
if(APPLE)
    set_property(TARGET mp_headless APPEND PROPERTY BUILD_RPATH "@loader_path")
elseif(UNIX)
    set_property(TARGET mp_headless APPEND PROPERTY BUILD_RPATH "$ORIGIN")
endif()

add_library(mp_runtime_bridge_example OBJECT headless_client/runtime_bridge.cpp)
mp_configure(mp_runtime_bridge_example)
target_link_libraries(mp_runtime_bridge_example PRIVATE mp_game mp::client)

if(BUILD_TESTING AND WIN32)
    add_executable(mp_game_smoke windows_smoke.cpp)
    mp_configure(mp_game_smoke)
    target_compile_definitions(mp_game_smoke PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
    target_link_libraries(mp_game_smoke PRIVATE mp::runtime d3d11 dxgi)
    add_custom_command(TARGET mp_game_smoke POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "$<TARGET_FILE:mp_game>" "$<TARGET_FILE_DIR:mp_game_smoke>")
    add_test(NAME runtime_smoke COMMAND mp_game_smoke)
    add_test(NAME runtime_sdk_smoke COMMAND mp_game_smoke --headless)
endif()

add_subdirectory(game_adapter)
