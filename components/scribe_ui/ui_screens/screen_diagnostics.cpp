#include "screen_diagnostics.h"
#include "diagnostics_facts.h"
#include "localization.h"
#include "../theme/theme.h"
#include <esp_log.h>
#include <cstdio>

static const char* TAG = "SCRIBE_SCREEN_DIAGNOSTICS";

// The base size of the list, before the scale of the interface. The list is wide: each fact is
// on one line, and the text of a row must not scroll.
constexpr int kListBaseWidth = 560;
constexpr int kListSideMargin = 40;
constexpr int kListBaseHeight = 600;
// The space under the list: the row with the instructions.
constexpr int kListBottomMargin = 100;
constexpr int kListTop = 60;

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

// The size and the position of the list. The list takes the width that the rows need and the
// height between the title and the instructions.
static void placeList(lv_obj_t* list) {
    lv_obj_set_size(list, Theme::fitWidth(kListBaseWidth, kListSideMargin),
                    Theme::fitHeight(kListBaseHeight, kListBottomMargin));
    lv_obj_align(list, LV_ALIGN_TOP_MID, 0, Theme::scalePx(kListTop));
}

static void styleList(lv_obj_t* list, const Theme::Colors& colors) {
    lv_obj_set_style_bg_color(list, colors.fg, 0);
    lv_obj_set_style_bg_opa(list, LV_OPA_COVER, 0);
    lv_obj_set_style_border_color(list, colors.border, 0);
    lv_obj_set_style_border_width(list, 1, 0);
    lv_obj_set_style_text_font(list, Theme::getUIFont(Theme::UiFontRole::Body), 0);
}

void ScreenDiagnostics::createWidgets() {
    // Title
    title_label_ = lv_label_create(screen_);
    lv_label_set_text(title_label_, Strings::getInstance().get("diagnostics.title"));
    lv_obj_align(title_label_, LV_ALIGN_TOP_MID, 0, Theme::scalePx(20));
    lv_obj_set_style_text_font(title_label_, Theme::getUIFont(Theme::UiFontRole::Title), 0);

    // The list of the facts. `updateSystemInfo` puts the rows in the list.
    info_list_ = Theme::createList(screen_);
    placeList(info_list_);
    styleList(info_list_, Theme::getColors());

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
        placeList(info_list_);
        styleList(info_list_, colors);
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

lv_obj_t* ScreenDiagnostics::addRow(const char* icon, const char* text) {
    lv_obj_t* row = lv_list_add_button(info_list_, icon, text);
    // The icon and the text do not take the touch: the row does.
    const uint32_t children = lv_obj_get_child_count(row);
    for (uint32_t i = 0; i < children; ++i) {
        lv_obj_remove_flag(lv_obj_get_child(row, i), LV_OBJ_FLAG_CLICKABLE);
    }
    // The selected row has the color of a selection and keeps the color of the text.
    const Theme::Colors& colors = Theme::getColors();
    lv_obj_set_style_bg_color(row, colors.selection, LV_PART_MAIN | LV_STATE_CHECKED);
    lv_obj_set_style_bg_opa(row, LV_OPA_COVER, LV_PART_MAIN | LV_STATE_CHECKED);
    lv_obj_set_style_text_color(row, colors.text, LV_PART_MAIN | LV_STATE_CHECKED);
    lv_obj_set_style_text_color(row, colors.text, LV_PART_MAIN);
    lv_obj_add_event_cb(row, &ScreenDiagnostics::onRowClicked, LV_EVENT_CLICKED, this);
    rows_.push_back(row);
    return row;
}

void ScreenDiagnostics::onRowClicked(lv_event_t* e) {
    auto* self = static_cast<ScreenDiagnostics*>(lv_event_get_user_data(e));
    if (!self) {
        return;
    }
    // A touch on a row puts the selection there. Only the row to go back acts on the touch: a
    // touch on a row with a fact must not export a report.
    self->selected_index_ = lv_obj_get_index(lv_event_get_target_obj(e));
    self->updateSelection();
    if (self->selected_index_ == static_cast<int>(self->rows_.size()) - 1) {
        self->selectCurrent();
    }
}

void ScreenDiagnostics::moveSelection(int delta) {
    const int count = static_cast<int>(rows_.size());
    if (count <= 0) {
        return;
    }
    selected_index_ = (selected_index_ + delta) % count;
    if (selected_index_ < 0) {
        selected_index_ += count;
    }
    updateSelection();
}

void ScreenDiagnostics::selectCurrent() {
    if (selected_index_ < 0 || selected_index_ >= static_cast<int>(rows_.size())) {
        return;
    }
    if (selected_index_ == static_cast<int>(rows_.size()) - 1) {
        if (close_cb_) {
            close_cb_();
        }
        return;
    }
    if (export_cb_) {
        export_cb_();
    }
}

void ScreenDiagnostics::updateSelection() {
    for (size_t i = 0; i < rows_.size(); ++i) {
        if (static_cast<int>(i) == selected_index_) {
            lv_obj_add_state(rows_[i], LV_STATE_CHECKED);
        } else {
            lv_obj_clear_state(rows_[i], LV_STATE_CHECKED);
        }
    }
    if (!rows_.empty()) {
        lv_obj_scroll_to_view(rows_[selected_index_], LV_ANIM_OFF);
    }
    lv_obj_invalidate(info_list_);
}

// The row of the battery. The screen shows the voltage only when the monitor of the battery gave
// it. Without a value from the monitor, the voltage is an estimate, and the report says so.
static std::string batteryText(const DeviceFacts& f) {
    std::string text = "Battery: " + std::to_string(f.battery_percent) + "%";
    if (f.battery_charging) {
        text += " (Charging)";
    }
    if (f.battery_measured) {
        char voltage[24];
        snprintf(voltage, sizeof(voltage), ", %.2f V", static_cast<double>(f.battery_cell_voltage));
        text += voltage;
    }
    return text;
}

// The row of the clock. The time is in UTC. The clock of a device that no network set can be
// wrong: compare the time with a clock that you trust. The report says whether a time server set
// the clock.
static std::string clockText(const DeviceFacts& f) {
    // The time has the form 2026-12-22T09:00:00Z. Another form gives no time.
    if (f.time_iso.size() < 16 || f.time_iso[10] != 'T') {
        return "Clock: no time";
    }
    return "Clock: " + f.time_iso.substr(0, 10) + " " + f.time_iso.substr(11, 5) + " UTC";
}

// The row of the Wi-Fi. The report has the addresses of the device.
static std::string wifiText(const DeviceFacts& f) {
    if (!f.wifi_enabled) {
        return "WiFi: off";
    }
    if (!f.wifi_connected) {
        return "WiFi: on, not connected";
    }
    if (f.ssid.empty()) {
        return "WiFi: connected";
    }
    return "WiFi: connected to " + f.ssid;
}

void ScreenDiagnostics::updateSystemInfo() {
    if (!info_list_) {
        return;
    }

    // Put the current data in the list
    lv_obj_clean(info_list_);
    rows_.clear();

    char buf[128];
    // The screen and the diagnostics report read the facts of the device together.
    const DeviceFacts f = readDeviceFacts();

    // Chip
    snprintf(buf, sizeof(buf), "Chip: %s %d cores", f.chip_name.c_str(), f.cores);
    addRow(nullptr, buf);

    // CPU frequency
    snprintf(buf, sizeof(buf), "CPU: %d MHz", f.cpu_mhz);
    addRow(LV_SYMBOL_BARS, buf);

    // Flash size
    snprintf(buf, sizeof(buf), "Flash: %lu MB", static_cast<unsigned long>(f.flash_mb));
    addRow(LV_SYMBOL_SD_CARD, buf);

    // Internal RAM
    snprintf(buf, sizeof(buf), "Internal RAM: %zu/%zu KB (largest %zu)", f.internal_free_kb,
             f.internal_total_kb, f.internal_largest_kb);
    addRow(LV_SYMBOL_BATTERY_FULL, buf);

    // PSRAM
    if (f.has_psram) {
        snprintf(buf, sizeof(buf), "PSRAM: %zu/%zu KB (largest %zu)", f.psram_free_kb, f.psram_total_kb,
                 f.psram_largest_kb);
    } else {
        snprintf(buf, sizeof(buf), "PSRAM: not available");
    }
    addRow(LV_SYMBOL_BATTERY_FULL, buf);

    // Storage
    snprintf(buf, sizeof(buf), "SD card: %s", f.card_mounted ? "Mounted" : "Not mounted");
    addRow(LV_SYMBOL_SD_CARD, buf);

    // Battery
    addRow(LV_SYMBOL_CHARGE, batteryText(f).c_str());

    // Wi-Fi
    addRow(LV_SYMBOL_WIFI, wifiText(f).c_str());

    // Clock and uptime
    addRow(nullptr, clockText(f).c_str());
    snprintf(buf, sizeof(buf), "Uptime: %llu s", static_cast<unsigned long long>(f.uptime_s));
    addRow(LV_SYMBOL_REFRESH, buf);

    // Audio + IMU status
    snprintf(buf, sizeof(buf), "Audio: %s", f.audio_open ? "open (speaker, mics)" : "opens on demand");
    addRow(LV_SYMBOL_VOLUME_MAX, buf);

    snprintf(buf, sizeof(buf), "IMU: %s", f.imu_ready ? "Ready" : "Not detected");
    addRow(LV_SYMBOL_GPS, buf);

    // Temperature of the chip
    if (f.soc_available) {
        snprintf(buf, sizeof(buf), "SoC: %.1f C", static_cast<double>(f.soc_celsius));
    } else {
        snprintf(buf, sizeof(buf), "SoC: no value");
    }
    addRow(LV_SYMBOL_CHARGE, buf);

    // Internal memory that DMA can reach. The LVGL buffers and the Wi-Fi driver use it.
    snprintf(buf, sizeof(buf), "DMA heap: %u KB free, %u KB block",
             static_cast<unsigned>(f.dma_free_kb), static_cast<unsigned>(f.dma_largest_kb));
    addRow(LV_SYMBOL_DRIVE, buf);

    // The pool of LVGL: the memory of the objects of the screens. A screen cannot be made when
    // the pool is full.
    if (f.ui_total_kb > 0) {
        snprintf(buf, sizeof(buf), "LVGL: %zu/%zu KB (largest %zu)", f.ui_free_kb, f.ui_total_kb,
                 f.ui_largest_kb);
    } else {
        snprintf(buf, sizeof(buf), "LVGL: no value");
    }
    addRow(nullptr, buf);

    // SDK version
    snprintf(buf, sizeof(buf), "ESP-IDF: %s", f.idf_version);
    addRow(nullptr, buf);

    // The row to go back is the last row.
    addRow(LV_SYMBOL_LEFT, Strings::getInstance().get("common.back"));

    // The selection stays on the same row. The row is in view.
    if (selected_index_ >= static_cast<int>(rows_.size())) {
        selected_index_ = static_cast<int>(rows_.size()) - 1;
    }
    if (selected_index_ < 0) {
        selected_index_ = 0;
    }
    updateSelection();
}
