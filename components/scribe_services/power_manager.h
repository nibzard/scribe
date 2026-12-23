#pragma once

#include <esp_err.h>
#include "sdkconfig.h"
#include <functional>
#include <atomic>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>
#include <freertos/timers.h>
#include "battery.h"

// State
enum class PowerState {
    ACTIVE,
    SLEEPING,
    OFF
};

// Auto-sleep timeout options
enum class AutoSleepTimeout {
    OFF,
    MIN_5,
    MIN_15,
    MIN_30
};

// Wake callback (called when device wakes from sleep)
using WakeCallback = std::function<void()>;

// Power management for battery, sleep, shutdown
class PowerManager {
public:
    static PowerManager& getInstance();

    // Initialize power management
    esp_err_t init();

    // Get battery percentage. The main task reads the battery.
    int getBatteryPercentage() const { return Battery::getInstance().getPercentage(); }

    // Check if charging
    bool isCharging() const { return Battery::getInstance().isCharging(); }

    // Get current power state
    PowerState getState() const { return state_.load(); }

    // Enter light sleep. The function changes the display, thus call it from the UI task
    // only. Before the call, save the document and write the settings to the card.
    // The device comes back when the user touches the screen or presses the power button.
    // When the chip does not agree to sleep, the display comes back without a sleep.
    esp_err_t enterSleep();

    // Wake from sleep
    esp_err_t wake();

    // Power off. The caller showed the confirmation, saved the document, wrote the
    // settings, and unmounted the SD card.
    esp_err_t powerOff();

    // Register wake callback
    void setWakeCallback(WakeCallback cb) { wake_callback_ = cb; }

    // Check if battery is low (20% or less)
    bool isBatteryLow() const { return Battery::getInstance().isLow(); }

    // Set auto-sleep timeout
    void setAutoSleepTimeout(AutoSleepTimeout timeout) {
        auto_sleep_timeout_.store(timeout);
    }

    // Get auto-sleep timeout
    AutoSleepTimeout getAutoSleepTimeout() const { return auto_sleep_timeout_.load(); }

    // The activity timer calls this callback one time when the device was idle for the
    // auto-sleep time. The callback runs in the FreeRTOS timer task. It must not call
    // `enterSleep()`: send an event to the UI task instead. When no callback is set, the
    // timer calls `enterSleep()` directly.
    void setSleepRequestCallback(std::function<void()> cb) { sleep_request_cb_ = std::move(cb); }

    // Block the automatic sleep, for example while a computer reads the SD card. A command
    // of the user can still enter sleep.
    void setSleepBlocked(bool blocked) { sleep_blocked_.store(blocked); }

    // True when the device ignored the auto-sleep because it is blocked
    bool isSleepBlocked() const { return sleep_blocked_.load(); }

    // Reset activity timer (call on user input)
    void resetActivityTimer();

    // Start activity monitoring
    esp_err_t startActivityMonitoring();

    // Stop activity monitoring
    esp_err_t stopActivityMonitoring();

#if CONFIG_SCRIBE_DIM_DOZE
    // The level of the backlight after the time without input: the level of the user, the
    // level of Dim, or 0 in Doze (`BacklightPolicy`). Dim and Doze follow the automatic
    // sleep: they are on when that sleep is on and is not blocked. `work_on_screen` is true
    // while work shows its progress on the screen: the level is the level of the user then.
    // The UI task calls the function after each event.
    int backlightPercentAfterIdle(int user_percent, bool work_on_screen) const;
#endif

private:
    PowerManager()
        : state_(PowerState::ACTIVE), auto_sleep_timeout_(AutoSleepTimeout::MIN_15) {}
    ~PowerManager() = default;

    std::atomic<PowerState> state_;
    WakeCallback wake_callback_;

    // Auto-sleep. The timer task reads these values. The UI task sets them.
    std::atomic<AutoSleepTimeout> auto_sleep_timeout_;
    TimerHandle_t activity_timer_{nullptr};
    std::atomic<bool> activity_monitoring_{false};
    std::atomic<TickType_t> last_activity_time_;
    std::atomic<bool> sleep_blocked_{false};
    std::atomic<bool> sleep_requested_{false};
    std::atomic<bool> slept_{true};
    std::function<void()> sleep_request_cb_;

    // Activity timer callback
    static void activityTimerCallback(TimerHandle_t timer);

    // Check if should enter sleep based on inactivity
    void checkInactivitySleep();

    bool touch_wake_enabled_ = false;

    // True when the device stopped the USB keyboard host before the sleep, thus the host
    // starts again at the wake. The option SCRIBE_USB_OFF_IN_SLEEP turns this on.
    bool usb_host_was_running_ = false;

    // Configure wake sources: the power button and a touch on the screen
    esp_err_t configureWakeSources();

    // Undo the configuration of the touch wake source after the wake
    void disableTouchWakeSource();

    // Enable/disable peripherals for sleep
    esp_err_t prepareForSleep();
    esp_err_t resumeFromSleep();
};
