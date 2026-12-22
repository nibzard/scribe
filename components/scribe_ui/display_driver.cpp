#include "display_driver.h"
#include <esp_log.h>
#include <utility>

static const char* TAG = "SCRIBE_DISPLAY";

static struct {
    bool double_buffer;  // The second draw buffer exists.
    bool initialized;
    lv_draw_buf_t* dbuf1;
    lv_draw_buf_t* dbuf2;
} state = {
    .double_buffer = false,
    .initialized = false,
    .dbuf1 = nullptr,
    .dbuf2 = nullptr
};

// The flush callback reports the end of the flush at once. No pixel leaves the device.
void DisplayDriver::flushCallback(lv_display_t* display, const lv_area_t*, uint8_t*) {
    lv_display_flush_ready(display);
}

esp_err_t DisplayDriver::init(const DisplayConfig& config) {
    if (state.initialized) {
        ESP_LOGW(TAG, "Display driver already initialized");
        return ESP_OK;
    }

    ESP_LOGI(TAG, "Initializing display driver: %dx%d, rotation=%d",
             config.width, config.height, config.rotation);

    int hor_res = config.width;
    int ver_res = config.height;
    if (config.rotation == 90 || config.rotation == 270) {
        std::swap(hor_res, ver_res);
    }

    // Buffer height: the given line count, or the full screen for 0.
    int lines = (config.buffer_size > 0) ? config.buffer_size : ver_res;
    state.dbuf1 = lv_draw_buf_create(hor_res, lines, LV_COLOR_FORMAT_RGB565, 0);
    if (!state.dbuf1) {
        ESP_LOGE(TAG, "Failed to create LVGL draw buffer 1");
        return ESP_ERR_NO_MEM;
    }
    if (config.double_buffer) {
        state.dbuf2 = lv_draw_buf_create(hor_res, lines, LV_COLOR_FORMAT_RGB565, 0);
        if (!state.dbuf2) {
            ESP_LOGW(TAG, "Failed to create second draw buffer, using single buffer");
        }
    }
    state.double_buffer = state.dbuf2 != nullptr;

    // Create LVGL display
    lv_display_t* display = lv_display_create(hor_res, ver_res);
    if (!display) {
        ESP_LOGE(TAG, "Failed to create LVGL display");
        lv_draw_buf_destroy(state.dbuf1);
        if (state.dbuf2) {
            lv_draw_buf_destroy(state.dbuf2);
        }
        state.dbuf1 = nullptr;
        state.dbuf2 = nullptr;
        state.double_buffer = false;
        return ESP_ERR_NO_MEM;
    }

    // Set flush callback and draw buffers
    lv_display_set_flush_cb(display, flushCallback);
    lv_display_set_draw_buffers(display, state.dbuf1, state.double_buffer ? state.dbuf2 : nullptr);
    lv_display_set_color_format(display, LV_COLOR_FORMAT_RGB565);

    ESP_LOGW(TAG, "Headless fallback. Panel flush, rotation, backlight and power controls unavailable.");
    ESP_LOGI(TAG, "  Resolution: %dx%d", hor_res, ver_res);
    ESP_LOGI(TAG, "  Buffering: %s", state.double_buffer ? "double" : "single");

    state.initialized = true;
    return ESP_OK;
}
