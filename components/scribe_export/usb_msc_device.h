#pragma once

#include <esp_err.h>
#include <atomic>
#include <functional>
#include <driver/sdmmc_host.h>

class UsbMscDevice {
public:
    static UsbMscDevice& getInstance();

    // Start USB Mass Storage device mode. A computer reads the card from this time.
    // `card` is the handle of the SD card. The firmware must release its file system before
    // this call, and the handle must stay valid until `stop`.
    esp_err_t start(sdmmc_card_t* card);

    // Stop USB Mass Storage device mode.
    esp_err_t stop();

    bool isActive() const { return active_.load(); }
    bool isConnected() const { return connected_.load(); }

    void setStatusCallback(std::function<void(bool)> cb) { status_cb_ = cb; }
    void notifyConnection(bool connected);

private:
    UsbMscDevice() = default;
    ~UsbMscDevice() = default;

    void updateConnection(bool connected);
    // Start the keyboard host again after a failed start
    esp_err_t failStart(esp_err_t ret);

    std::atomic<bool> active_{false};
    std::atomic<bool> connected_{false};
    bool keyboard_was_running_ = false;
    std::function<void(bool)> status_cb_;

    void* storage_handle_ = nullptr;
};
