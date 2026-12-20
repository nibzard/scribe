idf_component_register(SRCS "app_main.cpp" "diagnostics_report.cpp" "ble_probe.cpp"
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
        bt
        nvs_flash
)
