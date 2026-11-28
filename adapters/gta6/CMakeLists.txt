add_library(mp_gta6_client_adapter SHARED src/client/client_adapter.cpp src/hooking/hooks/hook_story.cpp)
mp_configure(mp_gta6_client_adapter)
target_include_directories(mp_gta6_client_adapter PRIVATE include)
target_link_libraries(mp_gta6_client_adapter PRIVATE mp::client mp::runtime shell32)
target_compile_definitions(mp_gta6_client_adapter PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
add_custom_command(TARGET mp_gta6_client_adapter POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "$<TARGET_FILE:mp_game>" "$<TARGET_FILE_DIR:mp_gta6_client_adapter>"
    VERBATIM)

add_library(mp_gta6_server_adapter SHARED src/server/server_adapter.cpp)
mp_configure(mp_gta6_server_adapter)
target_include_directories(mp_gta6_server_adapter PRIVATE include)
target_link_libraries(mp_gta6_server_adapter PRIVATE mp::server)
target_compile_definitions(mp_gta6_server_adapter PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)

add_executable(gta6_server src/entry/server_main.cpp)
mp_configure(gta6_server)
target_link_libraries(gta6_server PRIVATE mp_gta6_server_adapter)
target_compile_definitions(gta6_server PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)

mp_stage_release(release_adapter_gta6 "adapters/gta6"
    gta6_server mp_gta6_server_adapter mp_gta6_client_adapter mp_game)
add_custom_command(TARGET release_adapter_gta6 POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_directory
        "${CMAKE_CURRENT_SOURCE_DIR}/resources" "${PROJECT_SOURCE_DIR}/release/adapters/gta6/resources"
    COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${CMAKE_CURRENT_SOURCE_DIR}/configs/resources.json" "${PROJECT_SOURCE_DIR}/release/adapters/gta6/resources.json"
    VERBATIM)

if(BUILD_TESTING)
    find_package(Python3 COMPONENTS Interpreter QUIET)
    if(Python3_Interpreter_FOUND)
        add_executable(gta6_network_test tests/network.cpp tests/game_bridge.cpp)
        mp_configure(gta6_network_test)
        target_include_directories(gta6_network_test PRIVATE include "${PROJECT_SOURCE_DIR}/tests")
        target_link_libraries(gta6_network_test PRIVATE mp::client)
        target_compile_definitions(gta6_network_test PRIVATE WIN32_LEAN_AND_MEAN NOMINMAX)
        add_test(NAME gta6_vehicle_network
            COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/network.py"
                "$<TARGET_FILE:gta6_server>" "$<TARGET_FILE:gta6_network_test>"
                "$<TARGET_FILE:mp_gta6_client_adapter>")
    endif()
endif()
