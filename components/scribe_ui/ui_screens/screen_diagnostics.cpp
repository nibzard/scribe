#include "screen_diagnostics.h"
#include "../../scribe_services/battery.h"
#include "../../scribe_services/audio_manager.h"
#include "../../scribe_services/imu_manager.h"
#include "../../scribe_services/soc_temperature.h"
#include "../../scribe_storage/storage_manager.h"
#include "../../scribe_utils/localization.h"
#include "../theme/theme.h"
#include <esp_chip_info.h>
#include <esp_flash.h>
#include <esp_heap_caps.h>
#include <esp_log.h>
#include <esp_private/esp_clk.h>
#include <esp_system.h>
#include <esp_timer.h>
#include <cstdio>

static const char* TAG = "SCRIBE_SCREEN_DIAGNOSTICS";

ScreenDiagnostics::ScreenDiagnostics() : screen_(nullptr) {
}

ScreenDiagnostics::~ScreenDiagnostics() {
    if (screen_) {
        lv_obj_delete(screen_);
    }
}

void ScreenDiagnostics::init() {
    ESP_LOGI(TAG, "Initializing diagnostics screen");

    screen_ = lv_obj_create(nullptr);
    lv_obj_set_size(screen_, LV_HOR_RES, LV_VER_RES);
    Theme::applyScreenStyle(screen_);

    createWidgets();
}

void ScreenDiagnostics::createWidgets() {
    // Title
    title_label_ = lv_label_create(screen_);
    lv_label_set_text(title_label_, Strings::getInstance().get("diagnostics.title"));
    lv_obj_align(title_label_, LV_ALIGN_TOP_MID, 0, Theme::scalePx(20));
    lv_obj_set_style_text_font(title_label_, Theme::getUIFont(Theme::UiFontRole::Title), 0);

    // System info list. `updateSystemInfo` puts the rows in the list.
    info_list_ = lv_list_create(screen_);
    lv_obj_set_size(info_list_, Theme::fitWidth(380, 40), Theme::fitHeight(350, 200));
    lv_obj_align(info_list_, LV_ALIGN_TOP_MID, 0, Theme::scalePx(60));
    const Theme::Colors& colors = Theme::getColors();
    lv_obj_set_style_bg_color(info_list_, colors.fg, 0);
    lv_obj_set_style_bg_opa(info_list_, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(info_list_, colors.border, 0);
    lv_obj_set_style_border_width(info_list_, 1, 0);
    lv_obj_set_style_text_font(info_list_, Theme::getUIFont(Theme::UiFontRole::Body), 0);

    // Instructions
    instruction_label_ = lv_label_create(screen_);
    lv_label_set_text(instruction_label_, Strings::getInstance().get("diagnostics.instruction"));
    lv_obj_align(instruction_label_, LV_ALIGN_BOTTOM_MID, 0, -Theme::scalePx(10));
    lv_obj_set_style_text_font(instruction_label_, Theme::getUIFont(Theme::UiFontRole::Small), 0);
}

void ScreenDiagnostics::show() {
    if (!screen_) {
        return;
    }

    Theme::applyScreenStyle(screen_);
    const Theme::Colors& colors = Theme::getColors();
    lv_obj_set_style_text_font(screen_, Theme::getUIFont(Theme::UiFontRole::Body), 0);
    if (title_label_) {
        lv_obj_set_style_text_color(title_label_, colors.text, 0);
        lv_obj_set_style_text_font(title_label_, Theme::getUIFont(Theme::UiFontRole::Title), 0);
        lv_obj_align(title_label_, LV_ALIGN_TOP_MID, 0, Theme::scalePx(20));
    }
    if (info_list_) {
        lv_obj_set_size(info_list_, Theme::fitWidth(380, 40), Theme::fitHeight(350, 200));
        lv_obj_align(info_list_, LV_ALIGN_TOP_MID, 0, Theme::scalePx(60));
        lv_obj_set_style_bg_color(info_list_, colors.fg, 0);
        lv_obj_set_style_bg_opa(info_list_, LV_OPA_COVER, 0);
        lv_obj_set_style_border_color(info_list_, colors.border, 0);
        lv_obj_set_style_border_width(info_list_, 1, 0);
        lv_obj_set_style_text_font(info_list_, Theme::getUIFont(Theme::UiFontRole::Body), 0);
    }
    if (instruction_label_) {
        lv_obj_set_style_text_color(instruction_label_, colors.text_secondary, 0);
        lv_obj_set_style_text_font(instruction_label_, Theme::getUIFont(Theme::UiFontRole::Small), 0);
        lv_obj_align(instruction_label_, LV_ALIGN_BOTTOM_MID, 0, -Theme::scalePx(10));
    }
    lv_screen_load(screen_);
    refreshData();
}

void ScreenDiagnostics::hide() {
    if (close_cb_) {
        close_cb_();
    }
}

void ScreenDiagnostics::refreshData() {
    updateSystemInfo();
}

void ScreenDiagnostics::addInfoRow(const char* icon, const char* text) {
    lv_list_add_button(info_list_, icon, text);
}

void ScreenDiagnostics::addBackRow() {
    // The row closes the screen with a touch or a click.
    lv_obj_t* row = lv_list_add_button(info_list_, LV_SYMBOL_LEFT,
                                       Strings::getInstance().get("common.back"));
    lv_obj_add_event_cb(
        row,
        [](lv_event_t* e) {
            auto* self = static_cast<ScreenDiagnostics*>(lv_event_get_user_data(e));
            if (self && self->close_cb_) {
                self->close_cb_();
            }
        },
        LV_EVENT_CLICKED, this);
}

void ScreenDiagnostics::updateSystemInfo() {
    if (!info_list_) {
        return;
    }

    // Put the current data in the list
    lv_obj_clean(info_list_);

    char buf[128];

    // Chip
    esp_chip_info_t chip_info;
    esp_chip_info(&chip_info);
    const char* chip_name = "Unknown";
    switch (chip_info.model) {
        case CHIP_ESP32P4:
            chip_name = "ESP32-P4";
            break;
        case CHIP_ESP32S3:
            chip_name = "ESP32-S3";
            break;
        default:
            break;
    }
    snprintf(buf, sizeof(buf), "Chip: %s %d cores", chip_name, chip_info.cores);
    addInfoRow(nullptr, buf);

    // CPU frequency
    snprintf(buf, sizeof(buf), "CPU: %d MHz", esp_clk_cpu_freq() / 1000000);
    addInfoRow(LV_SYMBOL_BARS, buf);

    // Flash size
    uint32_t flash_size = 0;
    if (esp_flash_get_size(nullptr, &flash_size) != ESP_OK) {
        flash_size = 0;
    }
    snprintf(buf, sizeof(buf), "Flash: %lu MB",
             static_cast<unsigned long>(flash_size / (1024U * 1024U)));
    addInfoRow(LV_SYMBOL_SD_CARD, buf);

    // Internal RAM
    size_t internal_free = heap_caps_get_free_size(MALLOC_CAP_INTERNAL) / 1024;
    size_t internal_total = heap_caps_get_total_size(MALLOC_CAP_INTERNAL) / 1024;
    size_t internal_largest = heap_caps_get_largest_free_block(MALLOC_CAP_INTERNAL) / 1024;
    snprintf(buf, sizeof(buf), "Internal RAM: %zu/%zu KB (largest %zu)",
             internal_free, internal_total, internal_largest);
    addInfoRow(LV_SYMBOL_BATTERY_FULL, buf);

    // PSRAM
    size_t psram_total = heap_caps_get_total_size(MALLOC_CAP_SPIRAM) / 1024;
    if (psram_total > 0) {
        size_t psram_free = heap_caps_get_free_size(MALLOC_CAP_SPIRAM) / 1024;
        size_t psram_largest = heap_caps_get_largest_free_block(MALLOC_CAP_SPIRAM) / 1024;
        snprintf(buf, sizeof(buf), "PSRAM: %zu/%zu KB (largest %zu)",
                 psram_free, psram_total, psram_largest);
    } else {
        snprintf(buf, sizeof(buf), "PSRAM: not available");
    }
    addInfoRow(LV_SYMBOL_BATTERY_FULL, buf);

    // Storage
    StorageManager& storage = StorageManager::getInstance();
    snprintf(buf, sizeof(buf), "SD card: %s",
             storage.isMounted() ? "Mounted" : "Not mounted");
    addInfoRow(LV_SYMBOL_SD_CARD, buf);

    // Battery
    Battery& battery = Battery::getInstance();
    snprintf(buf, sizeof(buf), "Battery: %d%% %s",
             battery.getPercentage(),
             battery.isCharging() ? "(Charging)" : "");
    addInfoRow(LV_SYMBOL_CHARGE, buf);

    // Uptime
    snprintf(buf, sizeof(buf), "Uptime: %llu s", esp_timer_get_time() / 1000000);
    addInfoRow(LV_SYMBOL_REFRESH, buf);

    // Audio + IMU status
    AudioManager& audio = AudioManager::getInstance();
    snprintf(buf, sizeof(buf), "Audio: %s",
             audio.isAvailable() ? "open (speaker, mics)" : "opens on demand");
    addInfoRow(LV_SYMBOL_VOLUME_MAX, buf);

    ImuManager& imu = ImuManager::getInstance();
    snprintf(buf, sizeof(buf), "IMU: %s", imu.isAvailable() ? "Ready" : "Not detected");
    addInfoRow(LV_SYMBOL_GPS, buf);

    // Temperature of the chip
    float die_c = 0.0f;
    if (soc_temperature::readCelsius(die_c)) {
        snprintf(buf, sizeof(buf), "SoC: %.1f C", die_c);
    } else {
        snprintf(buf, sizeof(buf), "SoC: no value");
    }
    addInfoRow(LV_SYMBOL_CHARGE, buf);

    // Internal memory that DMA can reach. The LVGL buffers and the Wi-Fi driver use it.
    const uint32_t dma_caps = MALLOC_CAP_DMA | MALLOC_CAP_INTERNAL;
    snprintf(buf, sizeof(buf), "DMA heap: %u KB free, %u KB block",
             static_cast<unsigned>(heap_caps_get_free_size(dma_caps) / 1024),
             static_cast<unsigned>(heap_caps_get_largest_free_block(dma_caps) / 1024));
    addInfoRow(LV_SYMBOL_DRIVE, buf);

    // SDK version
    snprintf(buf, sizeof(buf), "ESP-IDF: %s", esp_get_idf_version());
    addInfoRow(nullptr, buf);

    addBackRow();
}
