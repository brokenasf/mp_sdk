function(mp_configure target)
    target_compile_features(${target} PUBLIC cxx_std_17)
    set_target_properties(${target} PROPERTIES CXX_EXTENSIONS OFF)
    if(MSVC)
        target_compile_options(${target} PRIVATE /W4 /permissive-)
    else()
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endfunction()

function(mp_stage_release target destination)
    set(files)
    foreach(binary IN LISTS ARGN)
        list(APPEND files "$<TARGET_FILE:${binary}>")
    endforeach()
    set(output "${PROJECT_SOURCE_DIR}/release/${destination}")
    add_custom_target(${target}
        COMMAND "${CMAKE_COMMAND}" -E make_directory "${output}"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different ${files} "${output}"
        DEPENDS ${ARGN}
        VERBATIM)
    if(WIN32 AND VCPKG_APPLOCAL_DEPS AND EXISTS "${Z_VCPKG_EXECUTABLE}")
        foreach(binary IN LISTS ARGN)
            add_custom_command(TARGET "${target}" POST_BUILD
                COMMAND "${Z_VCPKG_EXECUTABLE}" z-applocal
                    "--target-binary=${output}/$<TARGET_FILE_NAME:${binary}>"
                    "--installed-bin-dir=${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}$<$<CONFIG:Debug>:/debug>/bin"
                VERBATIM)
        endforeach()
    endif()
endfunction()

# Windows starts example and test executables from their own build directories.
function(mp_copy_client_dll target)
    if(NOT WIN32)
        return()
    endif()
    add_custom_target(${target}_client_dll
        COMMAND "${CMAKE_COMMAND}" -E make_directory "$<TARGET_FILE_DIR:${target}>"
        COMMAND "${CMAKE_COMMAND}" -E copy_if_different
            "$<TARGET_FILE:mp_client>" "$<TARGET_FILE_DIR:${target}>"
        DEPENDS mp_client
        VERBATIM)
    add_dependencies(${target} ${target}_client_dll)
    foreach(consumer IN LISTS ARGN)
        add_dependencies(${consumer} ${target}_client_dll)
    endforeach()
endfunction()
