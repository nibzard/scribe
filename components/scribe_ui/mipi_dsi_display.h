#pragma once

#include <lvgl.h>
#include <esp_err.h>
#include <driver/gpio.h>
#include <driver/spi_master.h>
#include <cstddef>

// The display of Scribe: the MIPI-DSI panel of the Tab5 through its BSP, or the SPI panel
// ILI9341 of the simulator.

namespace MIPIDSI {

// Display panel types
enum class PanelType {
    ST7123,    // The MIPI-DSI panel of the Tab5. The BSP of the Tab5 starts it.
    ILI9341,    // The SPI panel of the simulator
};

// Display configuration
struct DisplayConfig {
    PanelType panel;
    int width;
    int height;
    int fps;                    // Target frames per second
    bool use_spi;               // Use SPI instead of MIPI-DSI
    int spi_freq_mhz;           // SPI frequency in MHz
    gpio_num_t dc_pin;          // Data/Command select
    gpio_num_t reset_pin;       // Reset pin
    gpio_num_t cs_pin;          // Chip select (SPI only)
    gpio_num_t backlight_pin;   // Backlight control
    bool rgb565_byte_swap;      // Swap bytes for RGB565
};

// Orientation
enum class Orientation {
    PORTRAIT = 0,
    LANDSCAPE = 1,
    PORTRAIT_INVERTED = 2,
    LANDSCAPE_INVERTED = 3
};

// Initialize MIPI-DSI display
esp_err_t init(const DisplayConfig& config);

// Set display orientation
esp_err_t setOrientation(Orientation orientation);
Orientation getOrientation();

// Fill rectangle with color
void fillRect(int x1, int y1, int x2, int y2, uint16_t color);

// Clear display
void clear(uint16_t color);

// Power control
esp_err_t sleep(bool enter);
esp_err_t setBacklight(int percent);  // 0-100

// Get LVGL display handle
lv_display_t* getLVGLDisplay();

// Whether LVGL is managed by esp_lvgl_port
bool usesLvglPort();

// Stop the LVGL port task and its tick timer. Call this when the panel fails after the
// port started, so that no task touches LVGL after that.
void deinitLvglPort();

} // namespace MIPIDSI
