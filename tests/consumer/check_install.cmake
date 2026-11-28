function(run)
    execute_process(COMMAND ${ARGV} COMMAND_ERROR_IS_FATAL ANY)
endfunction()

set(install_args "")
set(build_args "")
set(test_args "")
if(NOT "${CONFIG}" STREQUAL "")
    list(APPEND install_args --config "${CONFIG}")
    list(APPEND build_args --config "${CONFIG}")
    list(APPEND test_args -C "${CONFIG}")
endif()

set(consumer_args -G "${GENERATOR}" "-DCMAKE_PREFIX_PATH=${STAGE}"
    "-DMP_TEST_RESOURCES=${STAGE}/examples/sandbox/resources")
if(NOT "${PLATFORM}" STREQUAL "")
    list(APPEND consumer_args -A "${PLATFORM}")
endif()
if(NOT "${TOOLCHAIN}" STREQUAL "")
    list(APPEND consumer_args "-DCMAKE_TOOLCHAIN_FILE=${TOOLCHAIN}"
        "-DVCPKG_TARGET_TRIPLET=${TRIPLET}" "-DVCPKG_INSTALLED_DIR=${DEPENDENCIES}")
    if(CMAKE_HOST_WIN32 AND EXISTS "${CONSUMER_BUILD}/CMakeCache.txt")
        file(STRINGS "${CONSUMER_BUILD}/CMakeCache.txt" previous_triplet
            REGEX "^VCPKG_TARGET_TRIPLET:[^=]+=" LIMIT_COUNT 1)
        if(previous_triplet AND NOT previous_triplet MATCHES "=${TRIPLET}$")
            list(APPEND consumer_args "-Uunofficial-enet_DIR" "-Uunofficial-lua-cpp_DIR"
                "-UOpenSSL_DIR" "-UOPENSSL_*" "-U_OPENSSL_*" "-ULIB_EAY*" "-USSL_EAY*")
        endif()
    endif()
endif()

run("${CMAKE_COMMAND}" --install "${BUILD_TREE}" --prefix "${STAGE}" ${install_args})
run("${CMAKE_COMMAND}" -S "${SOURCE}" -B "${CONSUMER_BUILD}" ${consumer_args})
run("${CMAKE_COMMAND}" --build "${CONSUMER_BUILD}" ${build_args})
if(CMAKE_HOST_WIN32)
    set(ENV{PATH} "${STAGE}/bin;$ENV{PATH}")
endif()
run("${CTEST_COMMAND}" --test-dir "${CONSUMER_BUILD}" --output-on-failure ${test_args})
