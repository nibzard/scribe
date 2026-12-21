idf_component_register(SRCS
    "export_sd.cpp"
    "send_to_computer.cpp"
    "send_text.cpp"
    "usb_hid_device.cpp"
    "usb_msc_device.cpp"
    INCLUDE_DIRS "."
    REQUIRES
        usb
        esp_tinyusb
        fatfs
        scribe_input
        scribe_storage
)
