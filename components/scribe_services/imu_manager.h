#pragma once

#include <esp_err.h>
#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>

struct ImuSample {
    float accel_x = 0.0f;  // g
    float accel_y = 0.0f;
    float accel_z = 0.0f;
    float gyro_x = 0.0f;   // deg/s
    float gyro_y = 0.0f;
    float gyro_z = 0.0f;
};

class ImuManager {
public:
    static ImuManager& getInstance();

    esp_err_t init();
    bool isAvailable() const { return initialized_.load(); }
    bool hasSample() const { return has_sample_.load(); }

    ImuSample getSample() const;

private:
    ImuManager() = default;
    ~ImuManager() = default;

    static void imuTask(void* arg);
    void updateSample();

    std::atomic<bool> initialized_{false};
    std::atomic<bool> running_{false};
    std::atomic<bool> has_sample_{false};

    mutable std::mutex sample_mutex_;
    ImuSample last_sample_;
};
