// ABOUTME: Reads the facts of the device for the Diagnostics screen and the diagnostics report.
#include "diagnostics_facts.h"

#include "audio_manager.h"
#include "battery.h"
#include "imu_manager.h"
#include "rtc_time.h"
#include "soc_temperature.h"
#include "storage_manager.h"
#include "wifi_manager.h"

#include <lvgl.h>

#include <esp_chip_info.h>
#include <esp_flash.h>
#include <esp_heap_caps.h>
#include <esp_private/esp_clk.h>
#include <esp_system.h>
#include <esp_timer.h>

namespace {

// The name of the chip. A chip that the firmware does not know is "Unknown".
const char* chipName(esp_chip_model_t model) {
    switch (model) {
        case CHIP_ESP32P4:
            return "ESP32-P4";
        case CHIP_ESP32S3:
            return "ESP32-S3";
        default:
            return "Unknown";
    }
}

size_t toKb(size_t bytes) {
    return bytes / 1024;
}

}  // namespace

DeviceFacts readDeviceFacts() {
    DeviceFacts f;

    // The chip and its memory
    esp_chip_info_t chip_info;
    esp_chip_info(&chip_info);
    f.chip_name = chipName(chip_info.model);
    f.cores = chip_info.cores;
    f.cpu_mhz = esp_clk_cpu_freq() / 1000000;
    uint32_t flash_size = 0;
    if (esp_flash_get_size(nullptr, &flash_size) != ESP_OK) {
        flash_size = 0;
    }
    f.flash_mb = flash_size / (1024U * 1024U);
    f.internal_free_kb = toKb(heap_caps_get_free_size(MALLOC_CAP_INTERNAL));
    f.internal_total_kb = toKb(heap_caps_get_total_size(MALLOC_CAP_INTERNAL));
    f.internal_largest_kb = toKb(heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL));
    const uint32_t dma_caps = MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL;
    f.dma_free_kb = toKb(heap_caps_get_free_size(dma_caps));
    f.dma_largest_kb = toKb(heap_caps_get_largest_free_block(dma_caps));
    f.psram_total_kb = toKb(heap_caps_get_total_size(MALLOC_CAP_SPIRAM));
    f.has_psram = f.psram_total_kb > 0;
    if (f.has_psram) {
        f.psram_free_kb = toKb(heap_caps_get_free_size(MALLOC_CAP_SPIRAM));
        f.psram_largest_kb = toKb(heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM));
    }
    // The pool of LVGL. Only the UI task can read it.
    lv_mem_monitor_t ui{};
    lv_mem_monitor(&ui);
    f.ui_total_kb = toKb(ui.total_size);
    f.ui_free_kb = toKb(ui.free_size);
    f.ui_largest_kb = toKb(ui.free_biggest_size);
    f.uptime_s = static_cast<uint64_t>(esp_timer_get_time() / 1000000);
    f.idf_version = esp_get_idf_version();

    // The function returns false when the sensor is not on the chip or the value is out of the
    // range of the sensor. The report then says that there is no value.
    f.soc_available = soc_temperature::readCelsius(f.soc_celsius);

    // The clock
    f.time_iso = getCurrentTimeISO();
    f.clock_synced = isTimeSynced();

    // The card. The value of the free space is the value of the last read on the storage task.
    StorageManager& storage = StorageManager::getInstance();
    f.card_mounted = storage.isMounted();
    f.card_suspended = storage.isSuspended();
    f.card_free_mb = static_cast<uint32_t>(storage.getFreeSpace() / (1024U * 1024U));

    // The battery
    Battery& battery = Battery::getInstance();
    f.battery_percent = battery.getPercentage();
    f.battery_charging = battery.isCharging();
    f.battery_measured = battery.hasMonitorValue();
    f.battery_cell_voltage = battery.getVoltage();
    f.battery_power_measured = battery.hasPowerValue();
    f.battery_current_ma = battery.getCurrent() * 1000.0f;
    f.battery_power_mw = battery.getPowerMw();

    // Wi-Fi. The stack gives the address of the device only while it runs.
    WiFiManager& wifi = WiFiManager::getInstance();
    f.wifi_enabled = wifi.isEnabled();
    f.wifi_connected = wifi.isConnected();
    if (wifi.isConnected()) {
        f.ssid = wifi.getSSID();
    }
    f.ip = wifi.getIPAddress();
    f.mac = wifi.isPowered() ? wifi.getMacAddress() : "";

    // The other devices
    AudioManager& audio = AudioManager::getInstance();
    f.audio_open = audio.isAvailable();
    f.imu_ready = ImuManager::getInstance().isAvailable();

    return f;
}
