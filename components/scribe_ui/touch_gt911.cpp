#include "touch_gt911.h"
#include "../scribe_hw/tab5_i2c.h"
#include "../scribe_hw/tab5_io_expander.h"
#include <driver/gpio.h>
#include <esp_lcd_panel_io.h>
#include <esp_lcd_io_i2c.h>
#include <esp_lcd_touch_gt911.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace {
constexpr gpio_num_t kTouchIntPin = GPIO_NUM_23;
constexpr uint32_t kTouchI2cAddr = ESP_LCD_TOUCH_IO_I2C_GT911_ADDRESS_BACKUP;
constexpr int kProbeTimeoutMs = 50;

}  // namespace

TouchGT911& TouchGT911::getInstance() {
    static TouchGT911 instance;
    return instance;
}

esp_err_t TouchGT911::init(int width, int height) {
    if (initialized_) {
        return ESP_OK;
    }

    width_ = width;
    height_ = height;

    tab5::IOExpander::getInstance().init();
    tab5::IOExpander::getInstance().setTouchReset(false);
    vTaskDelay(pdMS_TO_TICKS(5));
    tab5::IOExpander::getInstance().setTouchReset(true);

    gpio_config_t io_conf = {};
    io_conf.pin_bit_mask = (1ULL << kTouchIntPin);
    io_conf.mode = GPIO_MODE_INPUT;
    io_conf.pull_up_en = GPIO_PULLUP_ENABLE;
    io_conf.pull_down_en = GPIO_PULLDOWN_DISABLE;
    io_conf.intr_type = GPIO_INTR_DISABLE;
#if SOC_GPIO_SUPPORT_PIN_HYS_FILTER
    io_conf.hys_ctrl_mode = GPIO_HYS_SOFT_DISABLE;
#endif
    gpio_config(&io_conf);

    tab5::I2CBus& bus = tab5::I2CBus::getInstance();
    esp_err_t ret = bus.init();
    if (ret != ESP_OK) {
        return ret;
    }
    ret = i2c_master_probe(bus.handle(), kTouchI2cAddr, kProbeTimeoutMs);
    if (ret != ESP_OK) {
        return ret;
    }

    esp_lcd_panel_io_handle_t io_handle = nullptr;
    // The macro of the component gives no value for half of the members of the configuration.
    // The macro stays the source of the values, thus the warning is off for the statement.
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wmissing-field-initializers"
    esp_lcd_panel_io_i2c_config_t io_cfg = ESP_LCD_TOUCH_IO_I2C_GT911_CONFIG();
#pragma GCC diagnostic pop
    io_cfg.dev_addr = kTouchI2cAddr;
    io_cfg.scl_speed_hz = 400000;
    io_cfg.on_color_trans_done = nullptr;
    io_cfg.user_ctx = nullptr;
    io_cfg.lcd_param_bits = 8;

    ret = esp_lcd_new_panel_io_i2c(bus.handle(), &io_cfg, &io_handle);
    if (ret != ESP_OK) {
        return ret;
    }

    const esp_lcd_touch_config_t tp_cfg = {
        .x_max = static_cast<uint16_t>(width_),
        .y_max = static_cast<uint16_t>(height_),
        .rst_gpio_num = GPIO_NUM_NC,
        .int_gpio_num = kTouchIntPin,
        .levels = {
            .reset = 0,
            .interrupt = 0,
        },
        .flags = {
            .swap_xy = 0,
            .mirror_x = 0,
            .mirror_y = 0,
        },
        .process_coordinates = nullptr,
        .interrupt_callback = nullptr,
        .user_data = nullptr,
        .driver_data = nullptr,
    };

    ret = esp_lcd_touch_new_i2c_gt911(io_handle, &tp_cfg, &touch_);
    if (ret != ESP_OK) {
        return ret;
    }

    esp_lcd_touch_exit_sleep(touch_);
    initialized_ = true;
    return ESP_OK;
}

bool TouchGT911::read(lv_indev_data_t* data) {
    if (!initialized_ || !touch_) {
        return false;
    }

    esp_lcd_touch_read_data(touch_);

    esp_lcd_touch_point_data_t point[1] = {};
    // The count is 0 when the panel has no touch
    uint8_t count = 0;
    if (esp_lcd_touch_get_data(touch_, point, &count, 1) != ESP_OK) {
        count = 0;
    }

    if (count > 0) {
        // The controller reports the point in the portrait frame of the panel (720 x 1280).
        // LVGL turns the point by the rotation of the display. The driver must not turn it.
        data->state = LV_INDEV_STATE_PRESSED;
        data->point.x = static_cast<int>(point[0].x);
        data->point.y = static_cast<int>(point[0].y);
        last_point_ = data->point;
    } else {
        data->state = LV_INDEV_STATE_RELEASED;
        data->point = last_point_;
    }

    return false;
}

void TouchGT911::lvglReadCb(lv_indev_t* indev, lv_indev_data_t* data) {
    (void)indev;
    TouchGT911::getInstance().read(data);
}
