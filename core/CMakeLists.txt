find_package(unofficial-enet CONFIG REQUIRED)

add_library(mp_shared STATIC
    src/network/enet/enet_transport.cpp
    src/network/error.cpp
    src/network/rate_limit.cpp
    src/platform/console/command_line_usage.cpp
    src/protocol/custom.cpp
    src/protocol/fields.cpp
    src/protocol/messages/chat.cpp
    src/protocol/messages/chat_request.cpp
    src/protocol/messages/hello.cpp
    src/protocol/messages/movement.cpp
    src/protocol/messages/rejection.cpp
    src/protocol/messages/snapshot.cpp
    src/protocol/messages/visibility.cpp
    src/protocol/messages/welcome.cpp
    src/protocol/packet_reader.cpp
    src/protocol/packet_registry.cpp
    src/protocol/packet_writer.cpp
    src/protocol/utf8.cpp
    src/protocol/validation.cpp
    src/streaming/visibility_query.cpp
    src/synchronization/player_interpolation.cpp)
add_library(mp::shared ALIAS mp_shared)
mp_configure(mp_shared)
target_include_directories(mp_shared
    PUBLIC "$<BUILD_INTERFACE:${mp_sdk_include}>" $<INSTALL_INTERFACE:include>
    PRIVATE src)
target_link_libraries(mp_shared PRIVATE unofficial::enet::enet)
if(WIN32)
    target_link_libraries(mp_shared PRIVATE ws2_32 winmm)
endif()
set_target_properties(mp_shared PROPERTIES EXPORT_NAME shared)
install(TARGETS mp_shared EXPORT mp_sdk_targets ARCHIVE DESTINATION lib)
install(DIRECTORY "${mp_sdk_include}/mp/shared/" DESTINATION include/mp/shared)

add_subdirectory(src/runtime)
