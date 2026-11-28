add_library(mp_client SHARED
    src/adapter/adapter_client.cpp
    src/resources/client_resources.cpp
    src/session/client_session.cpp
    src/session/client_session_impl.cpp)
if(WIN32)
    target_sources(mp_client PRIVATE src/adapter/windows_launch.cpp)
endif()
add_library(mp::client ALIAS mp_client)
mp_configure(mp_client)
target_compile_definitions(mp_client PRIVATE MP_CLIENT_BUILD)
target_include_directories(mp_client
    PUBLIC "$<BUILD_INTERFACE:${mp_sdk_include}>" $<INSTALL_INTERFACE:include>
    PRIVATE src "${PROJECT_SOURCE_DIR}/core/src")
target_link_libraries(mp_client PUBLIC mp::shared)
set_target_properties(mp_client PROPERTIES EXPORT_NAME client CXX_VISIBILITY_PRESET hidden)
if(WIN32)
    set_target_properties(mp_client PROPERTIES OUTPUT_NAME "mp_client_${mp_windows_arch}")
endif()

install(TARGETS mp_client EXPORT mp_sdk_targets
    RUNTIME DESTINATION bin LIBRARY DESTINATION lib ARCHIVE DESTINATION lib)
install(DIRECTORY "${mp_sdk_include}/mp/client/" DESTINATION include/mp/client)
install(DIRECTORY "${mp_sdk_include}/mp/adapter/" DESTINATION include/mp/adapter)
