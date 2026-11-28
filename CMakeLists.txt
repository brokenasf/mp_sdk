cmake_minimum_required(VERSION 3.20)
project(mp_sdk VERSION 1.2.0 LANGUAGES C CXX)

include(CTest)
include(CMakePackageConfigHelpers)
include(cmake/mp_configure.cmake)

set(mp_sdk_include "${CMAKE_CURRENT_SOURCE_DIR}/sdk/include")

if(WIN32)
    if(CMAKE_CXX_COMPILER_ARCHITECTURE_ID STREQUAL "X86")
        set(mp_windows_arch x86)
    else()
        set(mp_windows_arch x64)
    endif()
endif()

add_subdirectory(core)
add_subdirectory(client)
if(WIN32)
    target_link_libraries(mp_chat_dx11 PUBLIC mp::client)
    target_link_libraries(mp_chat_opengl PUBLIC mp::client)
endif()
add_subdirectory(server)
add_subdirectory(sdk/examples)
if(WIN32 AND mp_windows_arch STREQUAL "x86")
    mp_stage_release(release_client "x86" mp_headless mp_client mp_game)
else()
    mp_stage_release(release_client "." mp_headless mp_client mp_game)
endif()
if(WIN32)
    set(mp_games_release "${PROJECT_SOURCE_DIR}/release/games")
    add_custom_command(TARGET release_client POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${mp_games_release}"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "$<TARGET_FILE:mp_client>" "${mp_games_release}/$<TARGET_FILE_NAME:mp_client>"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "$<TARGET_FILE:mp_game>" "${mp_games_release}/mp_game_${mp_windows_arch}.dll"
        VERBATIM)
endif()
mp_stage_release(release_server "." server_dedicated)

if(CMAKE_VS_MSBUILD_COMMAND AND CMAKE_CXX_COMPILER_ARCHITECTURE_ID STREQUAL "x64")
    add_custom_target(launcher
        COMMAND "${CMAKE_VS_MSBUILD_COMMAND}" "${PROJECT_SOURCE_DIR}/launcher/launcher.vcxproj"
            /p:Configuration=Release /p:Platform=x64 /verbosity:minimal
        VERBATIM)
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
