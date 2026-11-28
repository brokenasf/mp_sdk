find_package(Threads REQUIRED)

add_executable(mp_protocol_tests protocol.cpp)
mp_configure(mp_protocol_tests)
target_include_directories(mp_protocol_tests PRIVATE "${PROJECT_SOURCE_DIR}/core/src")
target_link_libraries(mp_protocol_tests PRIVATE mp::client mp::server)
add_test(NAME sdk_protocol COMMAND mp_protocol_tests)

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
