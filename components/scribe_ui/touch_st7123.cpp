#include "touch_st7123.h"
#include "../scribe_hw/tab5_i2c.h"
#include "../scribe_hw/tab5_io_expander.h"
#include <driver/gpio.h>
#include <esp_log.h>
#include <esp_lcd_io_i2c.h>
#include <esp_lcd_panel_io.h>
#include <esp_lcd_touch_st7123.h>
#include <esp_lvgl_port.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace {
constexpr gpio_num_t kTouchIntPin = GPIO_NUM_23;
constexpr uint32_t kTouchI2cAddr = 0x55;
constexpr int kProbeTimeoutMs = 50;

// Period of the LVGL read timer of this indev while the panel has no touch. The interrupt
// pin makes the LVGL port read at once, so the timer is only a safety net.
constexpr uint32_t kIdleReadMs = 500;
// Period of the LVGL read timer during a touch, so that the release shows at once.
constexpr uint32_t kActiveReadMs = 20;

// The panel pulled the interrupt pin low: it has a report. The LVGL port task reads each
// indev right after this event.
void touchInterruptCallback(esp_lcd_touch_handle_t tp) {
    (void)tp;
    lvgl_port_task_wake(LVGL_PORT_EVENT_TOUCH, nullptr);
}

// The handler of the GPIO ISR service
void touchGpioIsr(void* arg) {
    touchInterruptCallback(static_cast<esp_lcd_touch_handle_t>(arg));
}

}  // namespace

TouchST7123& TouchST7123::getInstance() {
    static TouchST7123 instance;
    return instance;
}

esp_err_t TouchST7123::init(int width, int height) {
    if (initialized_) {
        return ESP_OK;
    }

    width_ = width;
    height_ = height;

    gpio_reset_pin(kTouchIntPin);
    tab5::IOExpander::getInstance().init();
    tab5::IOExpander::getInstance().setTouchReset(false);
    vTaskDelay(pdMS_TO_TICKS(100));
    tab5::IOExpander::getInstance().setTouchReset(true);
    vTaskDelay(pdMS_TO_TICKS(100));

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
        ESP_LOGW("SCRIBE_TOUCH_ST7123", "ST7123 touch probe failed: %s", esp_err_to_name(ret));
        return ret;
    }

    esp_lcd_panel_io_handle_t io_handle = nullptr;
    esp_lcd_panel_io_i2c_config_t io_cfg = {};
    io_cfg.dev_addr = kTouchI2cAddr;
    io_cfg.control_phase_bytes = 1;
    io_cfg.dc_bit_offset = 0;
    io_cfg.lcd_cmd_bits = 16;
    io_cfg.lcd_param_bits = 8;
    io_cfg.flags.disable_control_phase = 1;
    io_cfg.scl_speed_hz = 400000;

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

    ret = esp_lcd_touch_new_i2c_st7123(io_handle, &tp_cfg, &touch_);
    if (ret != ESP_OK) {
        ESP_LOGW("SCRIBE_TOUCH_ST7123", "ST7123 touch init failed: %s", esp_err_to_name(ret));
        return ret;
    }

    // The interrupt pin of the panel wakes the LVGL port task for each report. Another
    // driver installs the GPIO ISR service at boot. A second install logs an error, so the
    // handler goes in directly; the framework installs the service only when it is missing.
    ret = gpio_isr_handler_add(kTouchIntPin, touchGpioIsr, touch_);
    if (ret == ESP_ERR_INVALID_STATE) {
        ret = esp_lcd_touch_register_interrupt_callback(touch_, touchInterruptCallback);
    } else if (ret == ESP_OK) {
        ret = gpio_intr_enable(kTouchIntPin);
    }
    if (ret != ESP_OK) {
        ESP_LOGW("SCRIBE_TOUCH_ST7123", "Touch interrupt registration failed: %s",
                 esp_err_to_name(ret));
    }

    initialized_ = true;
    return ESP_OK;
}

bool TouchST7123::read(lv_indev_data_t* data) {
    if (!initialized_ || !touch_) {
        return false;
    }

    // The pin is low while the panel has a report. Without a report, do not read the bus.
    if (gpio_get_level(kTouchIntPin) != 0) {
        data->state = LV_INDEV_STATE_RELEASED;
        data->point = last_point_;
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

void TouchST7123::lvglReadCb(lv_indev_t* indev, lv_indev_data_t* data) {
    TouchST7123::getInstance().read(data);
    // Read fast during a touch, so that the release shows at once. Read slowly without a
    // touch: the interrupt pin wakes the read.
    lv_timer_set_period(lv_indev_get_read_timer(indev),
                        data->state == LV_INDEV_STATE_PRESSED ? kActiveReadMs : kIdleReadMs);
}
