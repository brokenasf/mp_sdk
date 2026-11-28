cmake_minimum_required(VERSION 3.20)
project(mp_sdk VERSION 1.2.0 LANGUAGES C CXX)

include(CTest)
include(CMakePackageConfigHelpers)
include(cmake/mp_configure.cmake)

set(mp_sdk_include "${CMAKE_CURRENT_SOURCE_DIR}/sdk/include")

add_subdirectory(core)
add_subdirectory(client)
if(WIN32)
    target_link_libraries(mp_chat_dx11 PUBLIC mp::client)
    target_link_libraries(mp_chat_opengl PUBLIC mp::client)
endif()
add_subdirectory(server)
add_subdirectory(sdk/examples)
mp_stage_release(release_client "." mp_headless mp_game)
mp_stage_release(release_server "." server_dedicated)

if(CMAKE_VS_MSBUILD_COMMAND AND CMAKE_CXX_COMPILER_ARCHITECTURE_ID STREQUAL "x64")
    add_custom_target(launcher
        COMMAND "${CMAKE_VS_MSBUILD_COMMAND}" "${PROJECT_SOURCE_DIR}/launcher/launcher.vcxproj"
            /p:Configuration=Release /p:Platform=x64 /verbosity:minimal
        VERBATIM)
endif()

if(WIN32 AND CMAKE_CXX_COMPILER_ARCHITECTURE_ID STREQUAL "X86")
    add_subdirectory(adapters/hotline_miami)
endif()
if(WIN32 AND CMAKE_CXX_COMPILER_ARCHITECTURE_ID STREQUAL "x64")
    add_subdirectory(adapters/gta6)
endif()
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()

set(mp_package_dir lib/cmake/mp_sdk)
install(EXPORT mp_sdk_targets NAMESPACE mp:: DESTINATION ${mp_package_dir})
configure_package_config_file(cmake/mp_sdk-config.cmake.in mp_sdk-config.cmake
    INSTALL_DESTINATION ${mp_package_dir})
write_basic_package_version_file(mp_sdk-config-version.cmake
    VERSION ${PROJECT_VERSION} COMPATIBILITY SameMajorVersion)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/mp_sdk-config.cmake"
              "${CMAKE_CURRENT_BINARY_DIR}/mp_sdk-config-version.cmake"
        DESTINATION ${mp_package_dir})
