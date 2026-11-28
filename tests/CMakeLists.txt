find_package(Threads REQUIRED)
find_package(Python3 QUIET COMPONENTS Interpreter)
if(NOT Python3_Interpreter_FOUND)
    set(Python3_EXECUTABLE python3)
endif()

add_test(NAME sdk_resources_smoke COMMAND "${Python3_EXECUTABLE}"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources_smoke.py"
    --server "$<TARGET_FILE:server_dedicated>"
    --sandbox "$<TARGET_FILE:mp_sandbox_server>"
    --client "$<TARGET_FILE:mp_headless>"
    --adapter "$<TARGET_FILE:mp_sandbox_server_adapter>")
set_tests_properties(sdk_resources_smoke PROPERTIES TIMEOUT 120)

add_executable(mp_protocol_tests protocol.cpp)
mp_configure(mp_protocol_tests)
target_include_directories(mp_protocol_tests PRIVATE "${PROJECT_SOURCE_DIR}/core/src")
target_link_libraries(mp_protocol_tests PRIVATE mp::client mp::server)
add_test(NAME sdk_protocol COMMAND mp_protocol_tests)

add_executable(mp_scripting_tests scripting.cpp)
mp_configure(mp_scripting_tests)
target_include_directories(mp_scripting_tests PRIVATE "${PROJECT_SOURCE_DIR}/core/src" "${PROJECT_SOURCE_DIR}/server/src")
target_link_libraries(mp_scripting_tests PRIVATE mp::server)
add_test(NAME sdk_scripting COMMAND mp_scripting_tests "$<TARGET_FILE:mp_sandbox_server_adapter>")
set_tests_properties(sdk_scripting PROPERTIES TIMEOUT 15)

add_executable(mp_loopback_tests loopback.cpp)
mp_configure(mp_loopback_tests)
target_include_directories(mp_loopback_tests PRIVATE "${PROJECT_SOURCE_DIR}/core/src")
target_link_libraries(mp_loopback_tests PRIVATE mp::client mp::server Threads::Threads)
add_test(NAME sdk_loopback COMMAND mp_loopback_tests)
set_tests_properties(sdk_loopback PROPERTIES TIMEOUT 30)

add_executable(mp_load load.cpp)
mp_configure(mp_load)
target_link_libraries(mp_load PRIVATE mp::client Threads::Threads)

add_test(NAME sdk_installed_consumer
    COMMAND "${CMAKE_COMMAND}"
        "-DBUILD_TREE=${CMAKE_BINARY_DIR}"
        "-DSTAGE=${CMAKE_CURRENT_BINARY_DIR}/installed"
        "-DSOURCE=${CMAKE_CURRENT_SOURCE_DIR}/consumer"
        "-DCONSUMER_BUILD=${CMAKE_CURRENT_BINARY_DIR}/consumer"
        "-DCONFIG=$<CONFIG>"
        "-DGENERATOR=${CMAKE_GENERATOR}"
        "-DPLATFORM=${CMAKE_GENERATOR_PLATFORM}"
        "-DTOOLCHAIN=${CMAKE_TOOLCHAIN_FILE}"
        "-DTRIPLET=${VCPKG_TARGET_TRIPLET}"
        "-DDEPENDENCIES=${VCPKG_INSTALLED_DIR}"
        "-DCTEST_COMMAND=${CMAKE_CTEST_COMMAND}"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/consumer/check_install.cmake")

set(adapter_fixtures "")
foreach(case RANGE 0 5)
    add_library(mp_adapter_fixture_${case} MODULE adapter_fixture.c)
    target_compile_definitions(mp_adapter_fixture_${case} PRIVATE MP_TEST_ADAPTER_CASE=${case})
    target_include_directories(mp_adapter_fixture_${case} PRIVATE "${mp_sdk_include}")
    list(APPEND adapter_fixtures "$<TARGET_FILE:mp_adapter_fixture_${case}>")
endforeach()

add_executable(mp_adapter_tests adapter.cpp)
mp_configure(mp_adapter_tests)
target_link_libraries(mp_adapter_tests PRIVATE mp::client mp::server Threads::Threads)
mp_copy_client_dll(mp_adapter_tests mp_loopback_tests mp_load mp_protocol_tests)
if(WIN32)
    target_link_libraries(mp_adapter_tests PRIVATE mp::chat_opengl opengl32 gdi32)
endif()
add_test(NAME sdk_adapter COMMAND mp_adapter_tests ${adapter_fixtures} "$<TARGET_FILE:mp_sandbox_adapter>")
set_tests_properties(sdk_adapter PROPERTIES TIMEOUT 30)

if(WIN32)
    add_executable(mp_launcher_fixture launcher_fixture.cpp)
    mp_configure(mp_launcher_fixture)
    add_library(mp_launcher_adapter_fixture MODULE launcher_adapter_fixture.cpp)
    mp_configure(mp_launcher_adapter_fixture)
    target_link_libraries(mp_launcher_adapter_fixture PRIVATE mp::client)

    add_executable(mp_patch_rollback_tests patch_rollback.cpp
        "${PROJECT_SOURCE_DIR}/core/src/memory/windows/patch.cpp")
    mp_configure(mp_patch_rollback_tests)
    target_include_directories(mp_patch_rollback_tests PRIVATE "${mp_sdk_include}" "${PROJECT_SOURCE_DIR}/core/src")
    target_compile_definitions(mp_patch_rollback_tests PRIVATE MP_GAME_BUILD MP_PATCH_TESTING WIN32_LEAN_AND_MEAN NOMINMAX)
    add_test(NAME sdk_patch_rollback COMMAND mp_patch_rollback_tests)
endif()
