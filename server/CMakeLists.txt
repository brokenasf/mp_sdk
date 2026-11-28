add_library(mp_server STATIC
    src/resources/server_resources.cpp
    src/rules/server_rules.cpp
    src/session/server_session.cpp
    src/session/server_session_impl.cpp
    src/session/server_session_replication.cpp
    src/session/server_session_scripting.cpp)
add_library(mp::server ALIAS mp_server)
mp_configure(mp_server)
target_include_directories(mp_server
    PUBLIC "$<BUILD_INTERFACE:${mp_sdk_include}>" $<INSTALL_INTERFACE:include>
    PRIVATE src "${PROJECT_SOURCE_DIR}/core/src")
target_link_libraries(mp_server PUBLIC mp::shared)
set_target_properties(mp_server PROPERTIES EXPORT_NAME server)
install(TARGETS mp_server EXPORT mp_sdk_targets ARCHIVE DESTINATION lib)
install(DIRECTORY "${mp_sdk_include}/mp/server/" DESTINATION include/mp/server)

add_subdirectory(src/dedicated)
