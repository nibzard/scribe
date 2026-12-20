#include "display_driver.h"
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/semphr.h>
#include <cstring>
#include <algorithm>

static const char* TAG = "SCRIBE_DISPLAY";

// Display state
static struct {
    lv_display_t* display;
    int width;
    int height;
    int rotation;
    bool double_buffer;
    bool initialized;

    // Draw buffers
    lv_draw_buf_t* dbuf1;
    lv_draw_buf_t* dbuf2;

    // Hardware interface
    void* hw_handle;  // Platform-specific handle

    // Semaphore for flush operations
    SemaphoreHandle_t flush_sem;
} state = {
    .display = nullptr,
    .width = 320,
    .height = 240,
    .rotation = 0,
    .double_buffer = false,
    .initialized = false,
    .dbuf1 = nullptr,
    .dbuf2 = nullptr,
    .hw_handle = nullptr,
    .flush_sem = nullptr
};

// The fallback keeps the LVGL event loop alive without a physical panel.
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

    state.width = config.width;
    state.height = config.height;
    state.rotation = config.rotation;
    state.double_buffer = config.double_buffer;

    // Create flush semaphore
    state.flush_sem = xSemaphoreCreateBinary();
    if (!state.flush_sem) {
        ESP_LOGE(TAG, "Failed to create flush semaphore");
        return ESP_ERR_NO_MEM;
    }

    // Calculate buffer size
    int hor_res = config.width;
    int ver_res = config.height;

    if (config.rotation == 90 || config.rotation == 270) {
        std::swap(hor_res, ver_res);
    }

    // Buffer height: either full screen or specified line count
    int lines = (config.buffer_size > 0) ? config.buffer_size : ver_res;
    state.dbuf1 = lv_draw_buf_create(hor_res, lines, LV_COLOR_FORMAT_RGB565, 0);
    if (!state.dbuf1) {
        ESP_LOGE(TAG, "Failed to create LVGL draw buffer 1");
        vSemaphoreDelete(state.flush_sem);
        state.flush_sem = nullptr;
        return ESP_ERR_NO_MEM;
    }
    if (config.double_buffer) {
        state.dbuf2 = lv_draw_buf_create(hor_res, lines, LV_COLOR_FORMAT_RGB565, 0);
        if (!state.dbuf2) {
            ESP_LOGW(TAG, "Failed to create second draw buffer, using single buffer");
            state.double_buffer = false;
        }
    }

    // Create LVGL display
    state.display = lv_display_create(hor_res, ver_res);
    if (!state.display) {
        ESP_LOGE(TAG, "Failed to create LVGL display");
        if (state.dbuf1) {
            lv_draw_buf_destroy(state.dbuf1);
            state.dbuf1 = nullptr;
        }
        if (state.dbuf2) {
            lv_draw_buf_destroy(state.dbuf2);
            state.dbuf2 = nullptr;
        }
        vSemaphoreDelete(state.flush_sem);
        state.flush_sem = nullptr;
        return ESP_ERR_NO_MEM;
    }

    // Set flush callback
    lv_display_set_flush_cb(state.display, flushCallback);

    // Set draw buffers
    lv_display_set_draw_buffers(state.display, state.dbuf1, state.double_buffer ? state.dbuf2 : nullptr);

    // Set default color format
    lv_display_set_color_format(state.display, LV_COLOR_FORMAT_RGB565);

    ESP_LOGW(TAG, "Headless fallback. Panel flush, rotation, backlight and power controls unavailable.");
    ESP_LOGI(TAG, "  Resolution: %dx%d", hor_res, ver_res);
    ESP_LOGI(TAG, "  Buffering: %s", state.double_buffer ? "double" : "single");

    state.initialized = true;
    return ESP_OK;
}

esp_err_t DisplayDriver::setRotation(int rotation_degrees) {
    if (!state.initialized) {
        return ESP_ERR_INVALID_STATE;
    }

    // Validate rotation
    if (rotation_degrees % 90 != 0) {
        return ESP_ERR_INVALID_ARG;
    }

    return ESP_ERR_NOT_SUPPORTED;
}

void DisplayDriver::getDimensions(int* width, int* height) {
    if (width) *width = state.width;
    if (height) *height = state.height;
}

esp_err_t DisplayDriver::setBacklight(int percent) {
    if (percent < 0 || percent > 100) {
        return ESP_ERR_INVALID_ARG;
    }

    return ESP_ERR_NOT_SUPPORTED;
}

esp_err_t DisplayDriver::displayOn(bool) {
    return ESP_ERR_NOT_SUPPORTED;
}

void DisplayDriver::deinit() {
    if (!state.initialized) {
        return;
    }

    ESP_LOGI(TAG, "Deinitializing display driver");

    if (state.display) {
        lv_display_delete(state.display);
        state.display = nullptr;
    }

    if (state.dbuf1) {
        lv_draw_buf_destroy(state.dbuf1);
        state.dbuf1 = nullptr;
    }
    if (state.dbuf2) {
        lv_draw_buf_destroy(state.dbuf2);
        state.dbuf2 = nullptr;
    }

    if (state.flush_sem) {
        vSemaphoreDelete(state.flush_sem);
        state.flush_sem = nullptr;
    }

    state.initialized = false;
}

lv_display_t* DisplayDriver::getDisplay() {
    return state.display;
}
