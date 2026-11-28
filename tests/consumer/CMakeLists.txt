cmake_minimum_required(VERSION 3.20)
project(mp_sdk_consumer LANGUAGES C CXX)

find_package(mp_sdk 1.2 CONFIG REQUIRED)
add_executable(mp_sdk_consumer main.cpp)
target_link_libraries(mp_sdk_consumer PRIVATE mp::client mp::server)

add_library(mp_installed_adapter MODULE ../adapter_fixture.c)
target_include_directories(mp_installed_adapter PRIVATE "$<TARGET_PROPERTY:mp::client,INTERFACE_INCLUDE_DIRECTORIES>")

add_library(mp_installed_server_adapter MODULE ../../sdk/examples/sandbox/server_adapter.c)
target_include_directories(mp_installed_server_adapter PRIVATE "$<TARGET_PROPERTY:mp::server,INTERFACE_INCLUDE_DIRECTORIES>")
add_library(mp_installed_bad_server_adapter MODULE incompatible_server_adapter.c)
target_include_directories(mp_installed_bad_server_adapter PRIVATE "$<TARGET_PROPERTY:mp::server,INTERFACE_INCLUDE_DIRECTORIES>")

enable_testing()
add_test(NAME installed_sdk_runs COMMAND mp_sdk_consumer
    "$<TARGET_FILE:mp_installed_adapter>" "$<TARGET_FILE:mp_installed_server_adapter>"
    "$<TARGET_FILE:mp_installed_bad_server_adapter>" "${MP_TEST_RESOURCES}")
set_tests_properties(installed_sdk_runs PROPERTIES TIMEOUT 30)
