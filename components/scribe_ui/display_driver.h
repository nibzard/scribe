#pragma once

#include <lvgl.h>
#include <esp_err.h>

// The display fallback without a panel, for the simulator.
//
// `UIApp` uses it when the panel of the simulator does not start. LVGL draws in the draw
// buffers, and the flush callback reports the end of the flush at once: no pixel leaves the
// device. The controls that need a panel do not exist here: a flush to a panel, rotation,
// backlight, and power. `init()` logs that they are unavailable. The device has no fallback:
// its panel is ST7123 through the Board Support Package of the Tab5, and `app_main` does not
// start the UI tasks when the panel does not start.

namespace DisplayDriver {

// Display configuration
struct DisplayConfig {
    int width;
    int height;
    int rotation;           // 0, 90, 180, 270 degrees
    bool double_buffer;     // Use double buffering
    int buffer_size;        // Buffer size in lines (0 = full screen)
};

// Create the LVGL display with its buffers and its flush callback. The fallback stays for
// the life of the firmware: it has no `deinit()`.
esp_err_t init(const DisplayConfig& config);

// The flush callback of LVGL. It reports the end of the flush at once.
void flushCallback(lv_display_t* display, const lv_area_t* area, uint8_t* px_map);

} // namespace DisplayDriver
