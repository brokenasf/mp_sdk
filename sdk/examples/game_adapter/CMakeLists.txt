add_library(mp_sandbox_adapter MODULE sandbox_adapter.cpp)
target_compile_features(mp_sandbox_adapter PRIVATE cxx_std_17)
target_include_directories(mp_sandbox_adapter PRIVATE "$<TARGET_PROPERTY:mp::client,INTERFACE_INCLUDE_DIRECTORIES>")
set_target_properties(mp_sandbox_adapter PROPERTIES PREFIX "" CXX_VISIBILITY_PRESET hidden)

add_executable(mp_adapter_sandbox main.cpp)
target_compile_features(mp_adapter_sandbox PRIVATE cxx_std_17)
target_link_libraries(mp_adapter_sandbox PRIVATE mp::client Threads::Threads)
mp_copy_client_dll(mp_adapter_sandbox)

if(WIN32)
    target_link_libraries(mp_adapter_sandbox PRIVATE mp::chat_dx11 d3d11)
    target_link_libraries(mp_sandbox_adapter PRIVATE mp::runtime)
    add_custom_command(TARGET mp_adapter_sandbox POST_BUILD
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "$<TARGET_FILE:mp_game>" "$<TARGET_FILE_DIR:mp_adapter_sandbox>")
    add_dependencies(mp_adapter_sandbox mp_game)
endif()
