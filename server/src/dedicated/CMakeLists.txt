find_package(Threads REQUIRED)

add_library(mp_dedicated_console STATIC console.cpp)
mp_configure(mp_dedicated_console)
target_include_directories(mp_dedicated_console PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
target_link_libraries(mp_dedicated_console PUBLIC mp::server PRIVATE Threads::Threads)

add_executable(server_dedicated main.cpp)
mp_configure(server_dedicated)
target_link_libraries(server_dedicated PRIVATE mp_dedicated_console)
install(TARGETS server_dedicated RUNTIME DESTINATION bin)
if(WIN32 AND VCPKG_APPLOCAL_DEPS AND COMMAND x_vcpkg_install_local_dependencies)
    x_vcpkg_install_local_dependencies(TARGETS server_dedicated DESTINATION bin)
endif()
