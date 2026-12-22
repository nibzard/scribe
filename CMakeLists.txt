cmake_minimum_required(VERSION 3.16)

set(PROJECT_NAME "scribe")
set(PROJECT_VER "0.2.0")

# Target: ESP32-P4
set(IDF_TARGET esp32p4)

include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(${PROJECT_NAME} VERSION ${PROJECT_VER})

# The simulator (Wokwi) and the device differ in `CONFIG_SCRIBE_WOKWI_SIM`. The symbol comes
# from the `sdkconfig` file of the build, and an existing file wins over every file in
# `SDKCONFIG_DEFAULTS`. Stop the build when the two disagree: the firmware would run the
# display and the storage code of the other variant.
idf_build_get_property(scribe_sdkconfig SDKCONFIG)
idf_build_get_property(scribe_defaults SDKCONFIG_DEFAULTS)
set(scribe_wokwi_defaults OFF)
foreach(scribe_default IN LISTS scribe_defaults)
    get_filename_component(scribe_default_name "${scribe_default}" NAME)
    if(scribe_default_name STREQUAL "sdkconfig.wokwi")
        set(scribe_wokwi_defaults ON)
    endif()
endforeach()
if(CONFIG_SCRIBE_WOKWI_SIM AND NOT scribe_wokwi_defaults)
    message(FATAL_ERROR "${scribe_sdkconfig} holds the configuration of the Wokwi simulator "
        "(CONFIG_SCRIBE_WOKWI_SIM=y), but this build is for the device. Copy the values that "
        "you changed with menuconfig to sdkconfig.defaults, delete the file, and run the build "
        "again.")
elseif(scribe_wokwi_defaults AND NOT CONFIG_SCRIBE_WOKWI_SIM)
    message(FATAL_ERROR "This build is for the Wokwi simulator (sdkconfig.wokwi), but "
        "${scribe_sdkconfig} holds the configuration of the device. Use a separate file for "
        "the simulator: idf.py -B build-wokwi -D SDKCONFIG=build-wokwi/sdkconfig "
        "-D SDKCONFIG_DEFAULTS=\"sdkconfig.defaults;sdkconfig.wokwi\" build")
endif()

# Two files of the repository can be out of date without a sign in the build. An old `sdkconfig`
# file keeps its values after a change of `sdkconfig.defaults`: after `git pull`, the firmware can
# have values that the repository does not have. A file of `managed_components/` can be as the
# registry has it after a restore without the patch (`docs/patches/managed-components.patch`).
# The two tools in `tools/` compare the files. The build stops with the lines of the tool.
#
# `SCRIBE_SKIP_SDKCONFIG_CHECK` in the environment turns the comparison of `sdkconfig` off for
# one command. Use it for a test with menuconfig: the values of menuconfig are in `sdkconfig`
# only, and they must go in `sdkconfig.defaults` to stay.
set(scribe_tools "${CMAKE_CURRENT_LIST_DIR}/tools")
idf_build_get_property(scribe_python PYTHON)
function(scribe_run_check tool)
    execute_process(
        COMMAND "${scribe_python}" "${scribe_tools}/${tool}" ${ARGN}
        RESULT_VARIABLE scribe_result
        OUTPUT_VARIABLE scribe_output
        ERROR_VARIABLE scribe_error
        OUTPUT_STRIP_TRAILING_WHITESPACE
        ERROR_STRIP_TRAILING_WHITESPACE)
    if(NOT scribe_result EQUAL 0)
        message(FATAL_ERROR "tools/${tool} stopped the configuration (exit code ${scribe_result}):\n"
                            "${scribe_output}\n${scribe_error}")
    endif()
endfunction()
scribe_run_check(check_managed_components.py --quiet)
if(NOT DEFINED ENV{SCRIBE_SKIP_SDKCONFIG_CHECK})
    get_filename_component(scribe_config_file "${scribe_sdkconfig}" ABSOLUTE
                           BASE_DIR "${CMAKE_SOURCE_DIR}")
    set(scribe_default_files)
    foreach(scribe_default IN LISTS scribe_defaults)
        if(scribe_default MATCHES "^#")
            continue()
        endif()
        get_filename_component(scribe_default "${scribe_default}" ABSOLUTE
                               BASE_DIR "${CMAKE_SOURCE_DIR}")
        # ESP-IDF reads a file with the target appended after each file of the list.
        list(APPEND scribe_default_files "${scribe_default}")
        if(EXISTS "${scribe_default}.${IDF_TARGET}")
            list(APPEND scribe_default_files "${scribe_default}.${IDF_TARGET}")
        endif()
    endforeach()
    scribe_run_check(check_sdkconfig.py --quiet "${scribe_config_file}" ${scribe_default_files})
endif()

# The managed component `espp__display` sets a compiler option that only C++ files know. Each C
# file of the project then gave a warning about it. Keep the option for the C++ files.
idf_build_get_property(scribe_components BUILD_COMPONENTS)
if("espp__display" IN_LIST scribe_components)
    idf_component_get_property(scribe_display_lib espp__display COMPONENT_LIB)
    get_target_property(scribe_display_options ${scribe_display_lib} INTERFACE_COMPILE_OPTIONS)
    if(scribe_display_options)
        list(TRANSFORM scribe_display_options REPLACE "^-Wno-deprecated-enum-enum-conversion$"
            "$<$<COMPILE_LANGUAGE:CXX>:-Wno-deprecated-enum-enum-conversion>")
        set_target_properties(${scribe_display_lib} PROPERTIES
            INTERFACE_COMPILE_OPTIONS "${scribe_display_options}")
    endif()
endif()
