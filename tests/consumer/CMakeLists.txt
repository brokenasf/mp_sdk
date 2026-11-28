cmake_minimum_required(VERSION 3.20)
project(mp_sdk_consumer LANGUAGES CXX)

find_package(mp_sdk 1.1 CONFIG REQUIRED)
add_executable(mp_sdk_consumer main.cpp)
target_link_libraries(mp_sdk_consumer PRIVATE mp::client mp::server)

enable_testing()
add_test(NAME installed_sdk_runs COMMAND mp_sdk_consumer)
