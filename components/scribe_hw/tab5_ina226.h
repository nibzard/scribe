#pragma once

#include "tab5_i2c.h"
#include <cstdint>

namespace tab5 {

class Ina226 {
public:
    // The monitor of the M5Tab5 is at 0x41. The INA226 has the address 0x40 when both address
    // pins are at ground; on this board 0x40 is the converter of the microphones.
    static constexpr uint8_t kAddress = 0x41;

    enum class Sampling : uint8_t {
        Rate1 = 0b000,
        Rate4 = 0b001,
        Rate16 = 0b010,
        Rate64 = 0b011,
        Rate128 = 0b100,
        Rate256 = 0b101,
        Rate512 = 0b110,
        Rate1024 = 0b111,
    };

    enum class ConversionTime : uint8_t {
        Us140 = 0b000,
        Us204 = 0b001,
        Us332 = 0b010,
        Us588 = 0b011,
        Us1100 = 0b100,
        Us2116 = 0b101,
        Us4156 = 0b110,
        Us8244 = 0b111,
    };

    enum class Mode : uint8_t {
        PowerDown = 0b000,
        ShuntVoltageSingle = 0b001,
        BusVoltageSingle = 0b010,
        ShuntAndBusSingle = 0b011,
        ShuntVoltage = 0b101,
        BusVoltage = 0b110,
        ShuntAndBus = 0b111,
    };

    struct Config {
        float shunt_res = 0.1f;
        float max_expected_current = 2.0f;
        Sampling sampling_rate = Sampling::Rate16;
        ConversionTime shunt_conversion_time = ConversionTime::Us1100;
        ConversionTime bus_conversion_time = ConversionTime::Us1100;
        Mode mode = Mode::ShuntAndBus;
    };

    // Find the monitor on the bus. The function returns false when the monitor does not
    // answer or when its identifier is not the identifier of the INA226.
    bool init();

    // Write the configuration and the calibration to the monitor. The function returns an
    // error when a write fails: the readings are then not reliable.
    esp_err_t configure(const Config& cfg);

    // Read the bus voltage in volts. The function returns an error when the monitor does
    // not answer. A read that failed gives no value: 0 V is a valid reading of the monitor.
    esp_err_t readBusVoltage(float& out);

    // Read the current through the shunt of the board in amperes. The value has the sign of the
    // shunt voltage register of the monitor: positive when the pin IN+ is above the pin IN-. The
    // function returns an error when `configure` did not give the shunt to the driver or when
    // the monitor does not answer.
    esp_err_t readCurrent(float& out);

private:
    uint16_t readRegister16(uint8_t reg);
    esp_err_t writeRegister16(uint8_t reg, uint16_t value);

    I2CDevice dev_{};
    bool initialized_{false};
    // The shunt of the last configuration, in ohms. 0 before `configure`.
    float shunt_res_ = 0.0f;
};

} // namespace tab5
