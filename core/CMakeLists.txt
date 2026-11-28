# Existing Windows build trees can cache packages from the former DLL triplet.
if(WIN32 AND VCPKG_TARGET_TRIPLET STREQUAL "${mp_windows_arch}-windows-static-md")
    get_cmake_property(mp_cached_dependencies CACHE_VARIABLES)
    foreach(dependency IN LISTS mp_cached_dependencies)
        if(dependency MATCHES "^((unofficial-enet|unofficial-lua-cpp|nlohmann_json|sol2|OpenSSL)_DIR|_?OPENSSL_|LIB_EAY|SSL_EAY)")
            file(TO_CMAKE_PATH "${${dependency}}" dependency_path)
            if(dependency_path MATCHES "/${mp_windows_arch}-windows(/|$)")
                unset("${dependency}" CACHE)
            endif()
        endif()
    endforeach()
endif()

find_package(unofficial-enet CONFIG REQUIRED)
find_package(Threads REQUIRED)
find_package(OpenSSL REQUIRED COMPONENTS Crypto)
find_package(nlohmann_json CONFIG REQUIRED)
find_package(unofficial-lua-cpp CONFIG REQUIRED)
find_package(sol2 CONFIG REQUIRED)

add_library(mp_diagnostics OBJECT src/platform/windows/diagnostics/log.cpp)
mp_configure(mp_diagnostics)
target_link_libraries(mp_diagnostics PRIVATE Threads::Threads)
set_target_properties(mp_diagnostics PROPERTIES POSITION_INDEPENDENT_CODE ON)

add_library(mp_shared STATIC
    $<TARGET_OBJECTS:mp_diagnostics>
    src/network/enet/enet_transport.cpp
    src/network/error.cpp
    src/network/rate_limit.cpp
    src/platform/console/command_line_usage.cpp
    src/platform/dynamic_library.cpp
    src/protocol/custom.cpp
    src/protocol/fields.cpp
    src/protocol/messages/chat.cpp
    src/protocol/messages/chat_request.cpp
    src/protocol/messages/hello.cpp
    src/protocol/messages/movement.cpp
    src/protocol/messages/rejection.cpp
    src/protocol/messages/resource.cpp
    src/protocol/messages/snapshot.cpp
    src/protocol/messages/visibility.cpp
    src/protocol/messages/welcome.cpp
    src/protocol/packet_reader.cpp
    src/protocol/packet_trace.cpp
    src/protocol/packet_registry.cpp
    src/protocol/packet_writer.cpp
    src/protocol/utf8.cpp
    src/protocol/validation.cpp
    src/resources/resource_cache.cpp
    src/resources/resource_store.cpp
    src/scripting/script_host.cpp
    src/scripting/server_adapter.cpp
    "${PROJECT_SOURCE_DIR}/sdk/bindings/lua_api.cpp"
    src/streaming/visibility_query.cpp
    src/synchronization/entity_interpolation.cpp)
add_library(mp::shared ALIAS mp_shared)
mp_configure(mp_shared)
# Lua errors unwind the C++ binding stack, including allocator quota failures.
target_compile_definitions(mp_shared PRIVATE SOL_USING_CXX_LUA=1)
target_include_directories(mp_shared
    PUBLIC "$<BUILD_INTERFACE:${mp_sdk_include}>" $<INSTALL_INTERFACE:include>
    PRIVATE src)
target_link_libraries(mp_shared PRIVATE unofficial::enet::enet
    Threads::Threads OpenSSL::Crypto lua-cpp ${CMAKE_DL_LIBS}
    $<BUILD_INTERFACE:nlohmann_json::nlohmann_json>
    $<BUILD_INTERFACE:sol2::sol2>)
if(WIN32)
    target_link_libraries(mp_shared PRIVATE ws2_32 winmm)
endif()
set_target_properties(mp_shared PROPERTIES EXPORT_NAME shared POSITION_INDEPENDENT_CODE ON)
install(TARGETS mp_shared EXPORT mp_sdk_targets ARCHIVE DESTINATION lib)
install(DIRECTORY "${mp_sdk_include}/mp/shared/" DESTINATION include/mp/shared)

add_subdirectory(src/runtime)
