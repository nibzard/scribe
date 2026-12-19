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
