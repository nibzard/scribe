// ABOUTME: Unit tests for the INA226 driver of the battery monitor (tab5_ina226.cpp).
// ABOUTME: The tests run the driver on a fake I2C bus that holds the chips of the board.

#include <unity.h>

#include <cstdint>
#include <deque>
#include <functional>
#include <map>

#include "tab5_i2c.h"
#include "tab5_ina226.h"

namespace {

using ReadFn = std::function<esp_err_t(uint8_t reg, uint8_t* data, size_t len)>;
using WriteFn = std::function<esp_err_t(uint8_t reg, const uint8_t* data, size_t len)>;

// A chip on the fake bus. A read or a write returns ESP_ERR_TIMEOUT when the chip does not
// have the function: that is the answer of the driver when no chip acknowledges the address.
struct Chip {
    ReadFn read;
    WriteFn write;
};

struct Device {
    uint8_t address;
};

int kBusToken = 0;

// The chips on the bus, by address
std::map<uint8_t, Chip> chips;
// The devices that the driver added, in that order
std::deque<Device> devices;
// The address of the last transaction
uint8_t last_address = 0xFF;

Chip* chipAt(uint8_t address) {
    auto it = chips.find(address);
    return (it == chips.end()) ? nullptr : &it->second;
}

uint16_t toU16(const uint8_t* data) {
    return static_cast<uint16_t>((data[0] << 8) | data[1]);
}

void fromU16(uint16_t value, uint8_t* data) {
    data[0] = static_cast<uint8_t>(value >> 8);
    data[1] = static_cast<uint8_t>(value & 0xFF);
}

// The INA226 of the board. The registers are those of the data sheet: the shunt voltage has
// 2.5 uV per bit, the bus voltage 1.25 mV per bit. The configuration has its value after a
// reset: one average, 1.1 ms for each conversion, shunt and bus in continuous mode.
struct FakeIna226 {
    uint16_t id = 0x2260;
    uint16_t config = 0x4127;
    uint16_t calibration = 0;
    int16_t shunt = 0;
    int16_t bus = 0;

    void attach(uint8_t address) {
        Chip chip;
        chip.read = [this](uint8_t reg, uint8_t* data, size_t len) -> esp_err_t {
            if (len != 2) {
                return ESP_ERR_INVALID_SIZE;
            }
            switch (reg) {
                case 0x00: fromU16(config, data); break;
                case 0x01: fromU16(static_cast<uint16_t>(shunt), data); break;
                case 0x02: fromU16(static_cast<uint16_t>(bus), data); break;
                case 0x05: fromU16(calibration, data); break;
                case 0xFF: fromU16(id, data); break;
                default: fromU16(0, data); break;
            }
            return ESP_OK;
        };
        chip.write = [this](uint8_t reg, const uint8_t* data, size_t len) -> esp_err_t {
            if (len != 2) {
                return ESP_ERR_INVALID_SIZE;
            }
            switch (reg) {
                case 0x00: config = toU16(data); break;
                case 0x05: calibration = toU16(data); break;
                default: break;
            }
            return ESP_OK;
        };
        chips[address] = chip;
    }
};

// A chip that is not the monitor: it answers at each register with its own identifier.
void attachOtherChip(uint8_t address, uint16_t id) {
    Chip chip;
    chip.read = [id](uint8_t, uint8_t* data, size_t len) -> esp_err_t {
        if (len != 2) {
            return ESP_ERR_INVALID_SIZE;
        }
        fromU16(id, data);
        return ESP_OK;
    };
    chips[address] = chip;
}

}  // namespace

// Each test starts with a bus without chips and without devices.
void setUp(void) {
    chips.clear();
    devices.clear();
}
void tearDown(void) {}

// The five functions of the driver of the stand-in header driver/i2c_master.h. The driver of the
// ESP-IDF adds a device without a transaction on the bus; a read or a write goes to the chip
// at the address of the device, or fails when no chip has that address.
esp_err_t i2c_new_master_bus(const i2c_master_bus_config_t*, i2c_master_bus_handle_t* bus_handle) {
    *bus_handle = reinterpret_cast<i2c_master_bus_handle_t>(&kBusToken);
    return ESP_OK;
}

esp_err_t i2c_master_bus_add_device(i2c_master_bus_handle_t, const i2c_device_config_t* dev_config,
                                    i2c_master_dev_handle_t* dev_handle) {
    devices.push_back(Device{static_cast<uint8_t>(dev_config->device_address)});
    *dev_handle = reinterpret_cast<i2c_master_dev_handle_t>(&devices.back());
    return ESP_OK;
}

esp_err_t i2c_master_transmit(i2c_master_dev_handle_t dev_handle, const uint8_t* write_buffer,
                              size_t write_size, int) {
    Device* dev = reinterpret_cast<Device*>(dev_handle);
    last_address = dev->address;
    if (write_size < 1) {
        return ESP_ERR_INVALID_ARG;
    }
    Chip* chip = chipAt(dev->address);
    if (!chip || !chip->write) {
        return ESP_ERR_TIMEOUT;
    }
    return chip->write(write_buffer[0], write_buffer + 1, write_size - 1);
}

esp_err_t i2c_master_receive(i2c_master_dev_handle_t dev_handle, uint8_t*, size_t, int) {
    Device* dev = reinterpret_cast<Device*>(dev_handle);
    last_address = dev->address;
    Chip* chip = chipAt(dev->address);
    return (chip && chip->read) ? ESP_OK : ESP_ERR_TIMEOUT;
}

esp_err_t i2c_master_transmit_receive(i2c_master_dev_handle_t dev_handle,
                                      const uint8_t* write_buffer, size_t write_size,
                                      uint8_t* read_buffer, size_t read_size, int) {
    Device* dev = reinterpret_cast<Device*>(dev_handle);
    last_address = dev->address;
    if (write_size < 1) {
        return ESP_ERR_INVALID_ARG;
    }
    Chip* chip = chipAt(dev->address);
    if (!chip || !chip->read) {
        return ESP_ERR_TIMEOUT;
    }
    return chip->read(write_buffer[0], read_buffer, read_size);
}

// Start the driver on a monitor that is on the bus.
bool openMonitor(tab5::Ina226& ina) {
    tab5::I2CBus::getInstance().adopt(reinterpret_cast<i2c_master_bus_handle_t>(&kBusToken));
    return ina.init();
}

// The board has the monitor at 0x41. The chip at 0x40 is the converter of the microphones.
// A driver that reads 0x40 finds that chip and reports that there is no monitor.
void test_init_finds_the_monitor_at_the_address_of_the_board(void) {
    FakeIna226 monitor;
    monitor.attach(0x41);
    attachOtherChip(0x40, 0x7210);
    tab5::I2CBus::getInstance().adopt(reinterpret_cast<i2c_master_bus_handle_t>(&kBusToken));

    tab5::Ina226 ina;
    TEST_ASSERT_TRUE(ina.init());

    TEST_ASSERT_EQUAL_HEX8(0x41, last_address);
    TEST_ASSERT_EQUAL(1, static_cast<int>(devices.size()));
    TEST_ASSERT_EQUAL_HEX8(0x41, devices.back().address);
}

// No chip at the address of the monitor: the driver reports that there is no monitor.
void test_init_fails_when_no_chip_answers(void) {
    attachOtherChip(0x40, 0x7210);
    tab5::I2CBus::getInstance().adopt(reinterpret_cast<i2c_master_bus_handle_t>(&kBusToken));

    tab5::Ina226 ina;
    TEST_ASSERT_FALSE(ina.init());
}

// A chip with another identifier is not the monitor.
void test_init_fails_at_a_chip_with_another_identifier(void) {
    attachOtherChip(tab5::Ina226::kAddress, 0x2190);
    tab5::I2CBus::getInstance().adopt(reinterpret_cast<i2c_master_bus_handle_t>(&kBusToken));

    tab5::Ina226 ina;
    TEST_ASSERT_FALSE(ina.init());
}

// The data sheet gives two identifiers for the die of the INA226: 2260 and 2261. The monitor is
// the INA226 with either identifier.
void test_init_finds_the_monitor_with_either_identifier_of_the_die(void) {
    for (uint16_t id : {0x2260, 0x2261}) {
        chips.clear();
        FakeIna226 monitor;
        monitor.id = id;
        monitor.attach(0x41);
        tab5::Ina226 ina;
        TEST_ASSERT_TRUE(openMonitor(ina));
    }

    chips.clear();
    FakeIna226 other;
    other.id = 0x2262;
    other.attach(0x41);
    tab5::Ina226 ina;
    TEST_ASSERT_FALSE(openMonitor(ina));
}

// A second call adds no device to the bus.
void test_init_twice_adds_one_device(void) {
    FakeIna226 monitor;
    monitor.attach(0x41);
    tab5::I2CBus::getInstance().adopt(reinterpret_cast<i2c_master_bus_handle_t>(&kBusToken));

    tab5::Ina226 ina;
    const size_t before = devices.size();
    TEST_ASSERT_TRUE(ina.init());
    TEST_ASSERT_TRUE(ina.init());
    TEST_ASSERT_EQUAL(before + 1, devices.size());
}

// The configuration register has the fields of the data sheet: the averaging in bits 11 to 9,
// the time of the bus conversion in bits 8 to 6, the time of the shunt conversion in bits 5 to
// 3, and the mode in bits 2 to 0.
void test_configure_writes_the_fields_of_the_configuration(void) {
    FakeIna226 chip;
    chip.attach(0x41);
    tab5::Ina226 ina;
    TEST_ASSERT_TRUE(openMonitor(ina));

    tab5::Ina226::Config cfg;
    TEST_ASSERT_EQUAL(ESP_OK, ina.configure(cfg));
    TEST_ASSERT_EQUAL_HEX16(0x0527, chip.config);

    cfg.sampling_rate = tab5::Ina226::Sampling::Rate128;
    cfg.bus_conversion_time = tab5::Ina226::ConversionTime::Us8244;
    cfg.shunt_conversion_time = tab5::Ina226::ConversionTime::Us140;
    cfg.mode = tab5::Ina226::Mode::BusVoltage;
    TEST_ASSERT_EQUAL(ESP_OK, ina.configure(cfg));
    TEST_ASSERT_EQUAL_HEX16(0x09C6, chip.config);
}

// The calibration register makes the register of the current read the maximum current of the
// configuration at full scale: 0.00512 / (maximum current / 32768 x shunt), without the digits
// after the point.
void test_configure_writes_the_calibration(void) {
    FakeIna226 chip;
    chip.attach(0x41);
    tab5::Ina226 ina;
    TEST_ASSERT_TRUE(openMonitor(ina));

    tab5::Ina226::Config cfg;
    TEST_ASSERT_EQUAL(ESP_OK, ina.configure(cfg));
    // 0.1 ohm and 2 A give 838.86.
    TEST_ASSERT_EQUAL_HEX16(0x0346, chip.calibration);

    // The battery of the board has a shunt of 0.005 ohm: 16777.2.
    cfg.shunt_res = 0.005f;
    TEST_ASSERT_EQUAL(ESP_OK, ina.configure(cfg));
    TEST_ASSERT_EQUAL_HEX16(0x4189, chip.calibration);
}

// A write that does not reach the monitor is an error of `configure`.
void test_configure_returns_the_error_of_a_failed_write(void) {
    FakeIna226 chip;
    chip.attach(0x41);
    tab5::Ina226 ina;
    TEST_ASSERT_TRUE(openMonitor(ina));

    chips.clear();
    TEST_ASSERT_EQUAL(ESP_ERR_TIMEOUT, ina.configure(tab5::Ina226::Config{}));
}

// The bus voltage register has 1.25 mV per bit. 0 V is a value, not an error.
void test_bus_voltage_has_1_25_mv_per_bit(void) {
    FakeIna226 chip;
    chip.attach(0x41);
    tab5::Ina226 ina;
    TEST_ASSERT_TRUE(openMonitor(ina));

    float out = -1.0f;
    chip.bus = 6400;
    TEST_ASSERT_EQUAL(ESP_OK, ina.readBusVoltage(out));
    TEST_ASSERT_EQUAL_FLOAT(8.0f, out);

    chip.bus = 5600;
    TEST_ASSERT_EQUAL(ESP_OK, ina.readBusVoltage(out));
    TEST_ASSERT_EQUAL_FLOAT(7.0f, out);

    chip.bus = 0;
    TEST_ASSERT_EQUAL(ESP_OK, ina.readBusVoltage(out));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, out);
}

// A read that does not reach the monitor is an error. The function does not change the value
// of the caller.
void test_bus_voltage_fails_when_the_monitor_does_not_answer(void) {
    FakeIna226 chip;
    chip.attach(0x41);
    tab5::Ina226 ina;
    TEST_ASSERT_TRUE(openMonitor(ina));

    chips.clear();
    float out = 1.0f;
    TEST_ASSERT_EQUAL(ESP_ERR_TIMEOUT, ina.readBusVoltage(out));
    TEST_ASSERT_EQUAL_FLOAT(1.0f, out);
}

// The current is the shunt voltage over the shunt: the register has 2.5 uV per bit, and the
// battery of the board has a shunt of 0.005 ohm. The sign is the sign of the register.
void test_current_is_the_shunt_voltage_over_the_shunt(void) {
    FakeIna226 chip;
    chip.attach(0x41);
    tab5::Ina226 ina;
    TEST_ASSERT_TRUE(openMonitor(ina));
    tab5::Ina226::Config cfg;
    cfg.shunt_res = 0.005f;
    TEST_ASSERT_EQUAL(ESP_OK, ina.configure(cfg));

    float out = -1.0f;
    // 100 bits x 2.5 uV = 250 uV; 250 uV / 0.005 ohm = 50 mA.
    chip.shunt = 100;
    TEST_ASSERT_EQUAL(ESP_OK, ina.readCurrent(out));
    TEST_ASSERT_EQUAL_FLOAT(0.05f, out);

    chip.shunt = -100;
    TEST_ASSERT_EQUAL(ESP_OK, ina.readCurrent(out));
    TEST_ASSERT_EQUAL_FLOAT(-0.05f, out);

    chip.shunt = 0;
    TEST_ASSERT_EQUAL(ESP_OK, ina.readCurrent(out));
    TEST_ASSERT_EQUAL_FLOAT(0.0f, out);
}

// The driver knows the shunt after `configure`. Before that, the current has no meaning.
void test_current_fails_before_configure(void) {
    FakeIna226 chip;
    chip.attach(0x41);
    tab5::Ina226 ina;
    TEST_ASSERT_TRUE(openMonitor(ina));

    float out = 1.0f;
    TEST_ASSERT_EQUAL(ESP_ERR_INVALID_STATE, ina.readCurrent(out));
    TEST_ASSERT_EQUAL_FLOAT(1.0f, out);
}

// A read that does not reach the monitor is an error. The function does not change the value
// of the caller.
void test_current_fails_when_the_monitor_does_not_answer(void) {
    FakeIna226 chip;
    chip.attach(0x41);
    tab5::Ina226 ina;
    TEST_ASSERT_TRUE(openMonitor(ina));
    TEST_ASSERT_EQUAL(ESP_OK, ina.configure(tab5::Ina226::Config{}));

    chips.clear();
    float out = 1.0f;
    TEST_ASSERT_EQUAL(ESP_ERR_TIMEOUT, ina.readCurrent(out));
    TEST_ASSERT_EQUAL_FLOAT(1.0f, out);
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_init_finds_the_monitor_at_the_address_of_the_board);
    RUN_TEST(test_init_fails_when_no_chip_answers);
    RUN_TEST(test_init_fails_at_a_chip_with_another_identifier);
    RUN_TEST(test_init_twice_adds_one_device);
    RUN_TEST(test_init_finds_the_monitor_with_either_identifier_of_the_die);
    RUN_TEST(test_configure_writes_the_fields_of_the_configuration);
    RUN_TEST(test_configure_writes_the_calibration);
    RUN_TEST(test_configure_returns_the_error_of_a_failed_write);
    RUN_TEST(test_bus_voltage_has_1_25_mv_per_bit);
    RUN_TEST(test_bus_voltage_fails_when_the_monitor_does_not_answer);
    RUN_TEST(test_current_is_the_shunt_voltage_over_the_shunt);
    RUN_TEST(test_current_fails_before_configure);
    RUN_TEST(test_current_fails_when_the_monitor_does_not_answer);
    return UNITY_END();
}
