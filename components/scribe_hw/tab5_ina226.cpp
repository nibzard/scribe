#include "tab5_ina226.h"
namespace tab5 {

namespace {
constexpr uint8_t kRegConfig = 0x00;
constexpr uint8_t kRegShuntVoltage = 0x01;
constexpr uint8_t kRegBusVoltage = 0x02;
constexpr uint8_t kRegCalibration = 0x05;
constexpr uint8_t kRegDeviceId = 0xFF;

// The data sheet of the INA226 gives two identifiers for the die.
constexpr uint16_t kDieId = 0x2260;
constexpr uint16_t kOtherDieId = 0x2261;

// One bit of each voltage register of the monitor, in volts.
constexpr float kShuntVoltageLsb = 2.5e-6f;
constexpr float kBusVoltageLsb = 1.25e-3f;
}

bool Ina226::init() {
    if (initialized_) {
        return true;
    }
    if (dev_.init(kAddress) != ESP_OK) {
        return false;
    }
    uint16_t id = readRegister16(kRegDeviceId);
    initialized_ = (id == kDieId || id == kOtherDieId);
    return initialized_;
}

esp_err_t Ina226::configure(const Config& cfg) {
    uint16_t value = (static_cast<uint16_t>(cfg.sampling_rate) << 9)
                   | (static_cast<uint16_t>(cfg.bus_conversion_time) << 6)
                   | (static_cast<uint16_t>(cfg.shunt_conversion_time) << 3)
                   | static_cast<uint16_t>(cfg.mode);

    shunt_res_ = cfg.shunt_res;

    esp_err_t ret = writeRegister16(kRegConfig, value);

    float current_lsb = cfg.max_expected_current / 32768.0f;
    uint16_t calibration = static_cast<uint16_t>(0.00512f / (current_lsb * cfg.shunt_res));
    esp_err_t cal_ret = writeRegister16(kRegCalibration, calibration);

    return (ret != ESP_OK) ? ret : cal_ret;
}

esp_err_t Ina226::readBusVoltage(float& out) {
    uint8_t buf[2] = {0, 0};
    esp_err_t ret = dev_.readReg(kRegBusVoltage, buf, sizeof(buf));
    if (ret != ESP_OK) {
        return ret;
    }
    int16_t raw = static_cast<int16_t>(buf[0] << 8 | buf[1]);
    out = raw * kBusVoltageLsb;
    return ESP_OK;
}

esp_err_t Ina226::readCurrent(float& out) {
    if (!(shunt_res_ > 0.0f)) {
        return ESP_ERR_INVALID_STATE;
    }
    uint8_t buf[2] = {0, 0};
    esp_err_t ret = dev_.readReg(kRegShuntVoltage, buf, sizeof(buf));
    if (ret != ESP_OK) {
        return ret;
    }
    int16_t raw = static_cast<int16_t>(buf[0] << 8 | buf[1]);
    out = (raw * kShuntVoltageLsb) / shunt_res_;
    return ESP_OK;
}

uint16_t Ina226::readRegister16(uint8_t reg) {
    uint8_t buf[2] = {0, 0};
    if (dev_.readReg(reg, buf, sizeof(buf)) != ESP_OK) {
        return 0;
    }
    return static_cast<uint16_t>(buf[0] << 8 | buf[1]);
}

esp_err_t Ina226::writeRegister16(uint8_t reg, uint16_t value) {
    uint8_t buf[2] = {
        static_cast<uint8_t>((value >> 8) & 0xFF),
        static_cast<uint8_t>(value & 0xFF)
    };
    return dev_.writeReg(reg, buf, sizeof(buf));
}

} // namespace tab5
