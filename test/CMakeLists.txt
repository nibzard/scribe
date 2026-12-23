cmake_minimum_required(VERSION 3.16)

if (COMMAND idf_component_test)
    # ESP-IDF component tests
    idf_component_test(
        SRCS "test_piece_table.cpp"
             "test_undo_stack.cpp"
             "test_editor_core.cpp"
             "test_line_layout.cpp"
             "test_keymap.cpp"
             "test_key_report_tracker.cpp"
             "test_keybinding.cpp"
        INCLUDE_DIRS "."
        REQUIRES
            scribe_editor
            scribe_input
            scribe_utils
            unity
    )
else()
    # Host-based tests
    project(scribe_host_tests LANGUAGES C CXX)

    set(CMAKE_C_STANDARD 11)
    set(CMAKE_CXX_STANDARD 17)
    set(CMAKE_CXX_STANDARD_REQUIRED ON)

    if (NOT UNITY_SRC)
        if (DEFINED ENV{IDF_PATH})
            set(UNITY_SRC "$ENV{IDF_PATH}/components/unity/unity/src/unity.c")
        endif()
    endif()

    if (NOT UNITY_SRC OR NOT EXISTS "${UNITY_SRC}")
        message(FATAL_ERROR "UNITY_SRC not set or not found. Set UNITY_SRC or IDF_PATH to an ESP-IDF checkout.")
    endif()

    get_filename_component(UNITY_DIR "${UNITY_SRC}" DIRECTORY)

    # The storage tests use the cJSON parser of ESP-IDF.
    if (NOT CJSON_SRC)
        if (DEFINED ENV{IDF_PATH})
            set(CJSON_SRC "$ENV{IDF_PATH}/components/json/cJSON/cJSON.c")
        endif()
    endif()
    if (NOT CJSON_SRC OR NOT EXISTS "${CJSON_SRC}")
        message(FATAL_ERROR "CJSON_SRC not set or not found. Set CJSON_SRC or IDF_PATH to an ESP-IDF checkout.")
    endif()
    get_filename_component(CJSON_DIR "${CJSON_SRC}" DIRECTORY)
    set_source_files_properties("${CJSON_SRC}" PROPERTIES COMPILE_OPTIONS "-w")

    set(SCRIBE_COMPONENTS_DIR "${CMAKE_CURRENT_LIST_DIR}/../components")
    set(SCRIBE_EDITOR_DIR "${SCRIBE_COMPONENTS_DIR}/scribe_editor")
    set(SCRIBE_UTILS_DIR "${SCRIBE_COMPONENTS_DIR}/scribe_utils")
    set(SCRIBE_INPUT_DIR "${SCRIBE_COMPONENTS_DIR}/scribe_input")
    set(SCRIBE_SERVICES_DIR "${SCRIBE_COMPONENTS_DIR}/scribe_services")
    set(SCRIBE_STORAGE_DIR "${SCRIBE_COMPONENTS_DIR}/scribe_storage")
    set(SCRIBE_EXPORT_DIR "${SCRIBE_COMPONENTS_DIR}/scribe_export")

    # The storage tests run the storage code of the device on a card that is a folder under
    # /tmp (SCRIBE_BASE_PATH). The headers in host/ stand in for the ESP-IDF headers, and
    # fat_card.cpp puts hooks in the file table for the faults of a card.
    set(SCRIBE_HOST_DIR "${CMAKE_CURRENT_LIST_DIR}/host")
    set(HOST_STORAGE_SRCS
        "${SCRIBE_STORAGE_DIR}/file_utils.cpp"
        "${SCRIBE_STORAGE_DIR}/autosave.cpp"
        "${SCRIBE_STORAGE_DIR}/recovery.cpp"
        "${SCRIBE_STORAGE_DIR}/session_state.cpp"
        "${SCRIBE_STORAGE_DIR}/settings_store.cpp"
        "${SCRIBE_STORAGE_DIR}/project_library.cpp"
        "${SCRIBE_EDITOR_DIR}/piece_table.cpp"
        "${SCRIBE_HOST_DIR}/host_stubs.cpp"
        "${SCRIBE_HOST_DIR}/storage_manager_stub.cpp"
        "${SCRIBE_HOST_DIR}/fat_card.cpp"
    )

    set(EDITOR_INCLUDE_DIRS "${SCRIBE_EDITOR_DIR}" "${SCRIBE_UTILS_DIR}" "${SCRIBE_INPUT_DIR}"
        "${SCRIBE_SERVICES_DIR}")

    set(INPUT_SRCS
        "${SCRIBE_INPUT_DIR}/key_event.cpp"
        "${SCRIBE_INPUT_DIR}/keymap.cpp"
        "${SCRIBE_INPUT_DIR}/key_report_tracker.cpp"
        "${SCRIBE_INPUT_DIR}/key_repeater.cpp"
        "${SCRIBE_INPUT_DIR}/key_pipeline.cpp"
        "${SCRIBE_INPUT_DIR}/keybinding.cpp"
    )

    set(EDITOR_SRCS
        "${SCRIBE_EDITOR_DIR}/piece_table.cpp"
        "${SCRIBE_EDITOR_DIR}/undo_stack.cpp"
    )
    set(EDITOR_CORE_SRCS
        ${EDITOR_SRCS}
        "${SCRIBE_EDITOR_DIR}/editor_core.cpp"
        "${SCRIBE_EDITOR_DIR}/selection.cpp"
        "${SCRIBE_EDITOR_DIR}/line_layout.cpp"
    )

    enable_testing()

    # test_editor_agreement makes the text of snapshots on a thread.
    find_package(Threads REQUIRED)

    function(add_scribe_test target source)
        add_executable(${target} "${source}" ${UNITY_SRC} ${ARGN})
        target_include_directories(${target} PRIVATE ${EDITOR_INCLUDE_DIRS} "${UNITY_DIR}")
        add_test(NAME ${target} COMMAND ${target})
    endfunction()

    add_scribe_test(test_piece_table "${CMAKE_CURRENT_LIST_DIR}/test_piece_table.cpp" ${EDITOR_SRCS})
    add_scribe_test(test_undo_stack "${CMAKE_CURRENT_LIST_DIR}/test_undo_stack.cpp" ${EDITOR_SRCS})
    add_scribe_test(test_editor_core "${CMAKE_CURRENT_LIST_DIR}/test_editor_core.cpp" ${EDITOR_CORE_SRCS})
    add_scribe_test(test_line_layout "${CMAKE_CURRENT_LIST_DIR}/test_line_layout.cpp"
                    "${SCRIBE_EDITOR_DIR}/line_layout.cpp")
    # test_editor_agreement makes random edits. It is a test of the host: it needs the thread
    # library and it runs for seconds.
    add_scribe_test(test_editor_agreement "${CMAKE_CURRENT_LIST_DIR}/test_editor_agreement.cpp"
                    ${EDITOR_CORE_SRCS})
    target_link_libraries(test_editor_agreement PRIVATE Threads::Threads)
    # The test compares the complete text after each of 80,000 steps. Without optimization it
    # takes four times longer.
    target_compile_options(test_editor_agreement PRIVATE -O1)
    # test_keymap reads the defaults of the settings file: the default layout and the number of
    # the layouts are the same in the key map and in the settings.
    add_scribe_test(test_keymap "${CMAKE_CURRENT_LIST_DIR}/test_keymap.cpp" ${INPUT_SRCS})
    target_include_directories(test_keymap PRIVATE "${SCRIBE_STORAGE_DIR}" "${SCRIBE_HOST_DIR}")
    add_scribe_test(test_key_report_tracker
                    "${CMAKE_CURRENT_LIST_DIR}/test_key_report_tracker.cpp"
                    "${SCRIBE_INPUT_DIR}/key_report_tracker.cpp"
                    "${SCRIBE_INPUT_DIR}/key_repeater.cpp")
    # test_send_text runs the loop of "Send to Computer" on a fake of the device that types. The
    # loop has no I/O.
    add_scribe_test(test_send_text "${CMAKE_CURRENT_LIST_DIR}/test_send_text.cpp"
                    "${SCRIBE_EXPORT_DIR}/send_text.cpp"
                    "${SCRIBE_INPUT_DIR}/keymap.cpp"
                    "${SCRIBE_INPUT_DIR}/key_event.cpp")
    target_include_directories(test_send_text PRIVATE "${SCRIBE_EXPORT_DIR}")
    add_scribe_test(test_ble_hid "${CMAKE_CURRENT_LIST_DIR}/test_ble_hid.cpp" ${INPUT_SRCS})
    add_scribe_test(test_key_pipeline "${CMAKE_CURRENT_LIST_DIR}/test_key_pipeline.cpp" ${INPUT_SRCS})
    # test_keyboard_host runs the two tasks of the USB keyboard host step by step on a fake USB
    # host library and a fake clock. The headers in host/ stand in for the FreeRTOS, timer, and
    # USB headers of ESP-IDF.
    add_scribe_test(test_keyboard_host "${CMAKE_CURRENT_LIST_DIR}/test_keyboard_host.cpp"
                    "${SCRIBE_INPUT_DIR}/keyboard_host.cpp" ${INPUT_SRCS}
                    "${SCRIBE_HOST_DIR}/host_stubs.cpp")
    target_include_directories(test_keyboard_host PRIVATE "${SCRIBE_HOST_DIR}")
    target_link_libraries(test_keyboard_host PRIVATE Threads::Threads)
    add_scribe_test(test_keybinding "${CMAKE_CURRENT_LIST_DIR}/test_keybinding.cpp"
                    "${SCRIBE_INPUT_DIR}/keybinding.cpp" "${SCRIBE_INPUT_DIR}/key_event.cpp")
    # test_wifi_policy builds the policy of the WiFi connection, which has no I/O.
    add_scribe_test(test_wifi_policy "${CMAKE_CURRENT_LIST_DIR}/test_wifi_policy.cpp"
                    "${SCRIBE_SERVICES_DIR}/wifi_policy.cpp")
    # test_backlight_policy builds the levels of Dim and Doze: the backlight after a time
    # without input. The policy has no I/O.
    add_scribe_test(test_backlight_policy "${CMAKE_CURRENT_LIST_DIR}/test_backlight_policy.cpp"
                    "${SCRIBE_SERVICES_DIR}/backlight_policy.cpp")
    # test_backup_queue builds the queue of the cloud backup, which has no I/O.
    add_scribe_test(test_backup_queue "${CMAKE_CURRENT_LIST_DIR}/test_backup_queue.cpp"
                    "${SCRIBE_SERVICES_DIR}/backup_queue.cpp")
    # test_save_coordinator builds the decisions of the save logic of the app, which has no I/O.
    add_scribe_test(test_save_coordinator "${CMAKE_CURRENT_LIST_DIR}/test_save_coordinator.cpp"
                    "${CMAKE_CURRENT_LIST_DIR}/../main/save_coordinator.cpp")
    target_include_directories(test_save_coordinator PRIVATE "${CMAKE_CURRENT_LIST_DIR}/../main")
    # test_diagnostics_report builds the text of the diagnostics report, which has no I/O.
    add_scribe_test(test_diagnostics_report "${CMAKE_CURRENT_LIST_DIR}/test_diagnostics_report.cpp"
                    "${CMAKE_CURRENT_LIST_DIR}/../main/diagnostics_text.cpp")
    target_include_directories(test_diagnostics_report PRIVATE "${CMAKE_CURRENT_LIST_DIR}/../main")
    # test_storage_request builds the types of the requests of the storage task and the numbers
    # in the results, which have no I/O. The UI task and the storage task agree on them.
    add_scribe_test(test_storage_request "${CMAKE_CURRENT_LIST_DIR}/test_storage_request.cpp"
                    "${CMAKE_CURRENT_LIST_DIR}/../main/storage_request.cpp"
                    "${SCRIBE_EDITOR_DIR}/piece_table.cpp")
    target_include_directories(test_storage_request PRIVATE "${CMAKE_CURRENT_LIST_DIR}/../main")
    # test_ina226 runs the driver of the battery monitor on a fake I2C bus. The headers in host/
    # stand in for the I2C and GPIO headers of ESP-IDF.
    set(SCRIBE_HW_DIR "${SCRIBE_COMPONENTS_DIR}/scribe_hw")
    add_scribe_test(test_ina226 "${CMAKE_CURRENT_LIST_DIR}/test_ina226.cpp"
                    "${SCRIBE_HW_DIR}/tab5_i2c.cpp" "${SCRIBE_HW_DIR}/tab5_ina226.cpp")
    target_include_directories(test_ina226 PRIVATE "${SCRIBE_HW_DIR}" "${SCRIBE_HOST_DIR}")
    # test_fonts reads files of the repository: the sources of the keyboard layouts and the
    # generated fonts. Thus it is a test of the host only. SCRIBE_ROOT is the root of the
    # repository.
    add_scribe_test(test_fonts "${CMAKE_CURRENT_LIST_DIR}/test_fonts.cpp")
    target_compile_definitions(test_fonts PRIVATE SCRIBE_ROOT="${CMAKE_CURRENT_LIST_DIR}/..")

    function(add_storage_test target source)
        add_executable(${target} "${source}" ${UNITY_SRC} "${CJSON_SRC}" ${HOST_STORAGE_SRCS})
        target_include_directories(${target} PRIVATE ${EDITOR_INCLUDE_DIRS} "${UNITY_DIR}"
                                    "${SCRIBE_STORAGE_DIR}" "${SCRIBE_HOST_DIR}" "${CJSON_DIR}")
        target_compile_definitions(${target} PRIVATE SCRIBE_BASE_PATH="/tmp/scribe-host-test/Scribe")
        add_test(NAME ${target} COMMAND ${target})
    endfunction()

    add_scribe_test(test_ai_context "${CMAKE_CURRENT_LIST_DIR}/test_ai_context.cpp")
    # test_ai_request reads the number of the AI request from a thread, as the task of the
    # request does on the device. The state has no I/O.
    add_scribe_test(test_ai_request "${CMAKE_CURRENT_LIST_DIR}/test_ai_request.cpp")
    target_link_libraries(test_ai_request PRIVATE Threads::Threads)
    add_storage_test(test_file_utils "${CMAKE_CURRENT_LIST_DIR}/test_file_utils.cpp")
    target_sources(test_file_utils PRIVATE "${SCRIBE_COMPONENTS_DIR}/scribe_export/export_sd.cpp")
    add_storage_test(test_storage_recovery "${CMAKE_CURRENT_LIST_DIR}/test_storage_recovery.cpp")
    add_storage_test(test_storage_metadata "${CMAKE_CURRENT_LIST_DIR}/test_storage_metadata.cpp")

    # The tests of the screens (test_ui_screens) run the screens of the firmware on LVGL, without
    # a display: LVGL draws in the memory, and a pointer stands in for the touch screen
    # (ui/ui_test_support.h). They need LVGL v9.4.0, the version of dependencies.lock. The default
    # is the LVGL of the component manager (managed_components/lvgl__lvgl), which is in the tree
    # after `idf.py reconfigure`. A checkout of the sources has no managed components: give the
    # directory of a checkout of the tag v9.4.0 of LVGL.
    #
    #     cmake -S test -B build-host-tests -DLVGL_DIR=/path/to/lvgl
    #
    # Without LVGL, the build makes the other tests and prints a message.
    if (NOT LVGL_DIR)
        set(LVGL_DIR "${CMAKE_CURRENT_LIST_DIR}/../managed_components/lvgl__lvgl")
    endif()
    if (EXISTS "${LVGL_DIR}/lvgl.h")
        set(SCRIBE_UI_COMPONENT_DIR "${SCRIBE_COMPONENTS_DIR}/scribe_ui")
        set(SCRIBE_UI_TEST_DIR "${CMAKE_CURRENT_LIST_DIR}/ui")
        set(SCRIBE_ROOT_DIR "${CMAKE_CURRENT_LIST_DIR}/..")

        enable_language(ASM)
        file(GLOB_RECURSE LVGL_HOST_SRCS "${LVGL_DIR}/src/*.c")
        file(GLOB SCRIBE_UI_FONT_SRCS "${SCRIBE_UI_COMPONENT_DIR}/theme/generated/*.c")
        set(LVGL_HOST_INCLUDE_DIRS "${LVGL_DIR}" "${LVGL_DIR}/src")
        # The build of the firmware makes lv_version.h from lv_version.h.in. A checkout of the
        # sources has the template only: the build makes the header of v9.4.0 here.
        if (NOT EXISTS "${LVGL_DIR}/lv_version.h")
            set(SCRIBE_LVGL_VERSION_DIR "${CMAKE_CURRENT_BINARY_DIR}/lvgl-version")
            set(LVGL_VERSION_MAJOR 9)
            set(LVGL_VERSION_MINOR 4)
            set(LVGL_VERSION_PATCH 0)
            set(LVGL_VERSION_INFO "")
            file(MAKE_DIRECTORY "${SCRIBE_LVGL_VERSION_DIR}")
            configure_file("${LVGL_DIR}/lv_version.h.in" "${SCRIBE_LVGL_VERSION_DIR}/lv_version.h" @ONLY)
            list(APPEND LVGL_HOST_INCLUDE_DIRS "${SCRIBE_LVGL_VERSION_DIR}")
        endif()

        # LVGL and the generated fonts are not sources of the repository: the build shows no
        # warning of them. LV_CONF_INCLUDE_SIMPLE makes each source read ui/lv_conf.h.
        add_library(lvgl_host STATIC ${LVGL_HOST_SRCS} ${SCRIBE_UI_FONT_SRCS})
        target_compile_options(lvgl_host PRIVATE -w)
        target_compile_definitions(lvgl_host PUBLIC LV_CONF_INCLUDE_SIMPLE)
        target_include_directories(lvgl_host PUBLIC ${LVGL_HOST_INCLUDE_DIRS} "${SCRIBE_UI_TEST_DIR}")

        # The screens that need no device service. The list is the list UI_SCREEN_NAMES of the
        # Makefile: change the two together.
        set(SCRIBE_UI_SCREEN_NAMES confirm_dialog dialog_power_off screen_advanced screen_ai_prompt
            screen_diagnostics screen_editor screen_export screen_find screen_first_run screen_help screen_menu
            screen_new_project screen_projects screen_recovery screen_settings screen_usb_storage)
        set(SCRIBE_UI_SCREEN_SRCS)
        foreach (screen ${SCRIBE_UI_SCREEN_NAMES})
            list(APPEND SCRIBE_UI_SCREEN_SRCS "${SCRIBE_UI_COMPONENT_DIR}/ui_screens/${screen}.cpp")
        endforeach()
        set(SCRIBE_UI_OWN_SRCS ${SCRIBE_UI_SCREEN_SRCS}
            "${SCRIBE_UI_COMPONENT_DIR}/key_input.cpp"
            "${SCRIBE_UI_COMPONENT_DIR}/ui_dialog.cpp"
            "${SCRIBE_UI_COMPONENT_DIR}/theme/theme.cpp"
            "${SCRIBE_UI_COMPONENT_DIR}/theme/fonts.cpp"
            "${SCRIBE_UI_COMPONENT_DIR}/widgets/toast.cpp"
            "${SCRIBE_UI_COMPONENT_DIR}/widgets/text_view.cpp"
            "${SCRIBE_UTILS_DIR}/strings.cpp"
            "${SCRIBE_INPUT_DIR}/key_event.cpp"
            "${SCRIBE_INPUT_DIR}/keymap.cpp"
            ${EDITOR_CORE_SRCS}
            "${SCRIBE_HOST_DIR}/host_stubs.cpp")
        # The strings of the user interface, with the names of the build of the firmware (see
        # embedded.S).
        set(SCRIBE_UI_EMBEDDED_FILES "${SCRIBE_ROOT_DIR}/assets/strings/en.json")
        set_source_files_properties("${SCRIBE_UI_TEST_DIR}/embedded.S" PROPERTIES
            COMPILE_OPTIONS "-I${SCRIBE_ROOT_DIR}/assets/strings"
            OBJECT_DEPENDS "${SCRIBE_UI_EMBEDDED_FILES}")

        # The test reads files of the repository when it runs (the strings): SCRIBE_ROOT is the
        # root of the repository.
        add_executable(test_ui_screens "${CMAKE_CURRENT_LIST_DIR}/test_ui_screens.cpp"
            "${SCRIBE_UI_TEST_DIR}/ui_test_support.cpp"
            "${SCRIBE_UI_TEST_DIR}/embedded.S"
            ${SCRIBE_UI_OWN_SRCS} ${UNITY_SRC} ${CJSON_SRC})
        target_include_directories(test_ui_screens PRIVATE ${EDITOR_INCLUDE_DIRS} "${UNITY_DIR}"
            "${SCRIBE_UI_COMPONENT_DIR}" "${SCRIBE_UI_COMPONENT_DIR}/theme"
            "${SCRIBE_UI_COMPONENT_DIR}/ui_screens" "${SCRIBE_STORAGE_DIR}" "${SCRIBE_HOST_DIR}"
            "${CJSON_DIR}")
        target_compile_definitions(test_ui_screens PRIVATE SCRIBE_ROOT="${SCRIBE_ROOT_DIR}")
        target_link_libraries(test_ui_screens PRIVATE lvgl_host m)
        add_test(NAME test_ui_screens COMMAND test_ui_screens)
    else()
        message(STATUS "LVGL is not in ${LVGL_DIR}: the build makes no test of the screens. Run 'idf.py reconfigure' in the root of the repository, or give the directory of a checkout of LVGL v9.4.0 with -DLVGL_DIR=<path>.")
    endif()
endif()
