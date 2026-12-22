idf_component_register(SRCS "app_main.cpp" "diagnostics_report.cpp" "diagnostics_text.cpp"
                              "save_coordinator.cpp" "storage_request.cpp"
                              "app_event.cpp" "storage_task.cpp"
    INCLUDE_DIRS "."
    REQUIRES
        lvgl
        esp_app_format
        m5stack-tab5
        scribe_ui
        scribe_input
        scribe_editor
        scribe_storage
        scribe_export
        scribe_services
        scribe_secrets
        scribe_utils
        scribe_hw
    PRIV_REQUIRES bt nvs_flash
)

if(CONFIG_SCRIBE_BLE_PROBE)
    target_sources(${COMPONENT_LIB} PRIVATE "ble_probe.cpp")
endif()
