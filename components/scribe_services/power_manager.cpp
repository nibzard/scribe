#include "power_manager.h"
#include "sdkconfig.h"
#include <esp_log.h>
#include <esp_sleep.h>
#include <driver/gpio.h>
#include <cstring>
#include "battery.h"
#include "../scribe_hw/tab5_io_expander.h"
#include "../scribe_ui/mipi_dsi_display.h"
#if CONFIG_SCRIBE_USB_OFF_IN_SLEEP
#include "../scribe_input/keyboard_host_control.h"
#endif
#if CONFIG_SCRIBE_DIM_DOZE
#include "backlight_policy.h"
#endif

static const char* TAG = "SCRIBE_POWER";

// Hardware configuration
#define WAKE_GPIO_MASK          (1ULL << 0)  // GPIO0 as wake source

// The interrupt pin of the touch controller. The controller pulls the pin low during a
// touch. The pin is the same for both touch controllers of the Tab5.
constexpr gpio_num_t kTouchIntPin = GPIO_NUM_23;

PowerManager& PowerManager::getInstance() {
    static PowerManager instance;
    return instance;
}

esp_err_t PowerManager::init() {
    ESP_LOGI(TAG, "Initializing power management...");

    last_activity_time_.store(xTaskGetTickCount());

    // The battery monitor hangs on the same I2C bus. Its first value is for the HUD.
    Battery::getInstance().init();

    return ESP_OK;
}

esp_err_t PowerManager::configureWakeSources() {
    // The power button (GPIO0) wakes the device. EXT1 is necessary: EXT0 is not available
    // on the ESP32-P4.
    esp_err_t ret = esp_sleep_enable_ext1_wakeup(1ULL << GPIO_NUM_0, ESP_EXT1_WAKEUP_ANY_LOW);
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "Cannot use the power button as a wake source: %s", esp_err_to_name(ret));
    }

    // A touch on the screen also wakes the device. The touch controller pulls its interrupt
    // pin low. A failure keeps the power button as the only wake source.
    if (gpio_wakeup_enable(kTouchIntPin, GPIO_INTR_LOW_LEVEL) != ESP_OK ||
        esp_sleep_enable_gpio_wakeup() != ESP_OK) {
        ESP_LOGW(TAG, "A touch cannot wake the device. Use the power button.");
        return ret;
    }
    gpio_sleep_set_pull_mode(kTouchIntPin, GPIO_PULLUP_ONLY);
    touch_wake_enabled_ = true;
    return ret;
}

void PowerManager::disableTouchWakeSource() {
    if (!touch_wake_enabled_) {
        return;
    }
    touch_wake_enabled_ = false;
    // The function puts back the configuration of the touch driver.
    gpio_wakeup_disable(kTouchIntPin);
}

esp_err_t PowerManager::prepareForSleep() {
    ESP_LOGI(TAG, "Preparing for sleep...");

    // Turn off display and backlight
    MIPIDSI::setBacklight(0);
    MIPIDSI::sleep(true);

#if CONFIG_SCRIBE_USB_OFF_IN_SLEEP
    // The keyboard on the USB-A port closes, and each key that is down sends its release.
    // The port gives no power in the sleep: a device that stays plugged in draws nothing.
    usb_host_was_running_ = keyboard_host_is_running();
    if (usb_host_was_running_) {
        esp_err_t ret = keyboard_host_stop();
        if (ret != ESP_OK) {
            ESP_LOGW(TAG, "The USB keyboard host did not stop: %s", esp_err_to_name(ret));
        }
    }
    esp_err_t ret = tab5::IOExpander::getInstance().setUsb5VEnable(false);
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "The USB-A port keeps its power: %s", esp_err_to_name(ret));
    }
#endif
    // The CPU needs no lower frequency here: the light sleep stops its clock. With the power
    // management of ESP-IDF on, the display keeps the CPU at its maximum frequency (issue #37).

    // Configure wake sources
    configureWakeSources();

    return ESP_OK;
}

esp_err_t PowerManager::resumeFromSleep() {
    ESP_LOGI(TAG, "Resuming from sleep...");

    // The touch driver needs its own configuration of the interrupt pin
    disableTouchWakeSource();

    // Wake display and restore backlight
    MIPIDSI::sleep(false);
    MIPIDSI::setBacklight(50);  // Default brightness on wake

#if CONFIG_SCRIBE_USB_OFF_IN_SLEEP
    // The port gives its power back, then the host starts. A keyboard that stays plugged in
    // connects again by itself.
    esp_err_t ret = tab5::IOExpander::getInstance().setUsb5VEnable(true);
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "The USB-A port has no power: %s", esp_err_to_name(ret));
    }
    if (usb_host_was_running_) {
        usb_host_was_running_ = false;
        ret = keyboard_host_start();
        if (ret != ESP_OK) {
            ESP_LOGW(TAG, "The USB keyboard host did not start: %s", esp_err_to_name(ret));
        }
    }
#endif

    return ESP_OK;
}

esp_err_t PowerManager::enterSleep() {
    if (state_.load() == PowerState::SLEEPING) {
        return ESP_OK;
    }

    ESP_LOGI(TAG, "Entering sleep mode...");
    state_.store(PowerState::SLEEPING);

    prepareForSleep();

    // Use light sleep for faster wake
    esp_err_t ret = esp_light_sleep_start();
    slept_ = (ret == ESP_OK);
    if (!slept_) {
        ESP_LOGW(TAG, "The device did not sleep: %s", esp_err_to_name(ret));
    }

    return wake();
}

esp_err_t PowerManager::wake() {
    if (state_.load() != PowerState::SLEEPING) {
        return ESP_OK;
    }

    ESP_LOGI(TAG, "Waking from sleep...");

    resumeFromSleep();
    state_.store(PowerState::ACTIVE);

    // When the device did not sleep (for example because a computer is connected), the
    // display went off and on one time. The timer must not do this again each minute: the
    // request stays latched until the user gives an input.
    last_activity_time_.store(xTaskGetTickCount());
    if (slept_) {
        sleep_requested_.store(false);
    }

    // Call wake callback
    if (wake_callback_) {
        wake_callback_();
    }

    return ESP_OK;
}

esp_err_t PowerManager::powerOff() {
    ESP_LOGI(TAG, "Shutting down...");

    // The caller saved the document, wrote the settings, and unmounted the SD card.
    // TODO: Turn off all peripherals

    tab5::IOExpander::getInstance().init();
    tab5::IOExpander::getInstance().pulsePowerOff();

    // Enter deep sleep (effectively power off)
    esp_deep_sleep_start();

    return ESP_OK;  // Never reached
}

void PowerManager::resetActivityTimer() {
    last_activity_time_.store(xTaskGetTickCount());
    sleep_requested_.store(false);
}

void PowerManager::activityTimerCallback(TimerHandle_t timer) {
    PowerManager* pm = static_cast<PowerManager*>(pvTimerGetTimerID(timer));
    pm->checkInactivitySleep();
}

void PowerManager::checkInactivitySleep() {
    if (!activity_monitoring_.load() || state_.load() != PowerState::ACTIVE) {
        return;
    }

    if (auto_sleep_timeout_.load() == AutoSleepTimeout::OFF) {
        return;
    }
    if (sleep_blocked_.load()) {
        return;
    }

    // Calculate timeout in ticks
    TickType_t timeout_ms = 0;
    switch (auto_sleep_timeout_.load()) {
        case AutoSleepTimeout::MIN_5:
            timeout_ms = 5 * 60 * 1000;
            break;
        case AutoSleepTimeout::MIN_15:
            timeout_ms = 15 * 60 * 1000;
            break;
        case AutoSleepTimeout::MIN_30:
            timeout_ms = 30 * 60 * 1000;
            break;
        default:
            return;
    }

    TickType_t elapsed_ms = (xTaskGetTickCount() - last_activity_time_) * portTICK_PERIOD_MS;

    if (elapsed_ms < timeout_ms) {
        return;
    }

    ESP_LOGI(TAG, "Inactivity timeout");
    if (!sleep_request_cb_) {
        // This code runs in the timer task. `enterSleep` changes the display, thus only the
        // UI task can call it. Without the callback there is no automatic sleep.
        ESP_LOGW(TAG, "No callback for the sleep request. The device stays on.");
        return;
    }
    // The UI task saves the document, then it enters sleep. Ask one time: the next user
    // input makes the request possible again.
    if (!sleep_requested_.exchange(true)) {
        sleep_request_cb_();
    }
}

esp_err_t PowerManager::startActivityMonitoring() {
    if (activity_monitoring_.load()) {
        return ESP_OK;
    }

    if (!activity_timer_) {
        activity_timer_ = xTimerCreate(
            "activity_timer",
            pdMS_TO_TICKS(60000),  // Check every minute
            pdTRUE,                 // Auto-reload
            this,
            activityTimerCallback
        );

        if (!activity_timer_) {
            ESP_LOGE(TAG, "Failed to create activity timer");
            return ESP_ERR_NO_MEM;
        }
    }

    if (xTimerStart(activity_timer_, 0) != pdPASS) {
        ESP_LOGE(TAG, "Failed to start activity timer");
        return ESP_FAIL;
    }

    activity_monitoring_.store(true);
    ESP_LOGI(TAG, "Activity monitoring started");
    return ESP_OK;
}

esp_err_t PowerManager::stopActivityMonitoring() {
    if (!activity_monitoring_.load()) {
        return ESP_OK;
    }

    if (activity_timer_) {
        xTimerStop(activity_timer_, 0);
    }

    activity_monitoring_.store(false);
    ESP_LOGI(TAG, "Activity monitoring stopped");
    return ESP_OK;
}

#if CONFIG_SCRIBE_DIM_DOZE
int PowerManager::backlightPercentAfterIdle(int user_percent, bool work_on_screen) const {
    // Dim and Doze follow the automatic sleep. They are on when that sleep is on and is not
    // blocked, for example while a computer reads the SD card.
    const bool enabled = activity_monitoring_.load() &&
                         auto_sleep_timeout_.load() != AutoSleepTimeout::OFF &&
                         !sleep_blocked_.load() && state_.load() == PowerState::ACTIVE;
    const int64_t idle_ms = static_cast<int64_t>(xTaskGetTickCount() - last_activity_time_.load()) *
                            portTICK_PERIOD_MS;
    return BacklightPolicy::targetPercent(user_percent, idle_ms, enabled, work_on_screen);
}
#endif
