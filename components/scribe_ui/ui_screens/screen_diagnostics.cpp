#include "screen_diagnostics.h"
#include "diagnostics_facts.h"
#include "localization.h"
#include "../theme/theme.h"
#include <esp_log.h>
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
    // The screen and the diagnostics report read the facts of the device together.
    const DeviceFacts f = readDeviceFacts();

    // Chip
    snprintf(buf, sizeof(buf), "Chip: %s %d cores", f.chip_name.c_str(), f.cores);
    addInfoRow(nullptr, buf);

    // CPU frequency
    snprintf(buf, sizeof(buf), "CPU: %d MHz", f.cpu_mhz);
    addInfoRow(LV_SYMBOL_BARS, buf);

    // Flash size
    snprintf(buf, sizeof(buf), "Flash: %lu MB", static_cast<unsigned long>(f.flash_mb));
    addInfoRow(LV_SYMBOL_SD_CARD, buf);

    // Internal RAM
    snprintf(buf, sizeof(buf), "Internal RAM: %zu/%zu KB (largest %zu)", f.internal_free_kb,
             f.internal_total_kb, f.internal_largest_kb);
    addInfoRow(LV_SYMBOL_BATTERY_FULL, buf);

    // PSRAM
    if (f.has_psram) {
        snprintf(buf, sizeof(buf), "PSRAM: %zu/%zu KB (largest %zu)", f.psram_free_kb, f.psram_total_kb,
                 f.psram_largest_kb);
    } else {
        snprintf(buf, sizeof(buf), "PSRAM: not available");
    }
    addInfoRow(LV_SYMBOL_BATTERY_FULL, buf);

    // Storage
    snprintf(buf, sizeof(buf), "SD card: %s", f.card_mounted ? "Mounted" : "Not mounted");
    addInfoRow(LV_SYMBOL_SD_CARD, buf);

    // Battery
    snprintf(buf, sizeof(buf), "Battery: %d%% %s", f.battery_percent,
             f.battery_charging ? "(Charging)" : "");
    addInfoRow(LV_SYMBOL_CHARGE, buf);

    // Uptime
    snprintf(buf, sizeof(buf), "Uptime: %llu s", static_cast<unsigned long long>(f.uptime_s));
    addInfoRow(LV_SYMBOL_REFRESH, buf);

    // Audio + IMU status
    snprintf(buf, sizeof(buf), "Audio: %s", f.audio_open ? "open (speaker, mics)" : "opens on demand");
    addInfoRow(LV_SYMBOL_VOLUME_MAX, buf);

    snprintf(buf, sizeof(buf), "IMU: %s", f.imu_ready ? "Ready" : "Not detected");
    addInfoRow(LV_SYMBOL_GPS, buf);

    // Temperature of the chip
    if (f.soc_available) {
        snprintf(buf, sizeof(buf), "SoC: %.1f C", static_cast<double>(f.soc_celsius));
    } else {
        snprintf(buf, sizeof(buf), "SoC: no value");
    }
    addInfoRow(LV_SYMBOL_CHARGE, buf);

    // Internal memory that DMA can reach. The LVGL buffers and the Wi-Fi driver use it.
    snprintf(buf, sizeof(buf), "DMA heap: %u KB free, %u KB block",
             static_cast<unsigned>(f.dma_free_kb), static_cast<unsigned>(f.dma_largest_kb));
    addInfoRow(LV_SYMBOL_DRIVE, buf);

    // SDK version
    snprintf(buf, sizeof(buf), "ESP-IDF: %s", f.idf_version);
    addInfoRow(nullptr, buf);

    addBackRow();
}
