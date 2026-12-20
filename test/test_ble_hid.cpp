#include <unity.h>
#include "ble_hid.h"
#include "key_pipeline.h"
#include <string>

void setUp() {}
void tearDown() {}
using namespace BleHid;

void test_advertisement_filter() {
    TEST_ASSERT_TRUE(candidate(961, false));
    TEST_ASSERT_TRUE(candidate(0, true));
    TEST_ASSERT_TRUE(candidate(960, true));
    TEST_ASSERT_FALSE(candidate(962, true));
    TEST_ASSERT_FALSE(candidate(0, false));
}
void test_mx_mechanical_characteristics() {
    Handles h{};
    h.last = 62;
    h.add(0x2a22, 34, 35, 0x12);
    h.add(0x2a32, 37, 38, 0x0e);
    h.add(0x2a4d, 41, 42, 0x12);
    h.add(0x2a4c, 59, 60, 4);
    TEST_ASSERT_FALSE(h.usable());
    h.add(0x2a4e, 61, 62, 6);
    TEST_ASSERT_TRUE(h.usable());
    TEST_ASSERT_EQUAL(36, h.descriptorEnd());
    TEST_ASSERT_EQUAL(35, h.input);
    TEST_ASSERT_EQUAL(60, h.control);
    TEST_ASSERT_EQUAL(62, h.mode);
}
void test_invalid_or_missing_characteristics() {
    Handles h{};
    h.last = 8;
    h.add(0x2a4e, 1, 2, 2);
    h.add(0x2a22, 3, 4, 2);
    TEST_ASSERT_FALSE(h.usable());
    h.add(0x2a4e, 5, 6, 8);
    h.add(0x2a22, 7, 8, 0x12);
    TEST_ASSERT_FALSE(h.usable());
    h.last = 9;
    TEST_ASSERT_TRUE(h.usable());
    TEST_ASSERT_EQUAL(9, h.descriptorEnd());
}
void test_only_subscribed_input_reaches_pipeline() {
    TEST_ASSERT_FALSE(acceptReport(false, 0, 35, 0, 35, 8));
    TEST_ASSERT_FALSE(acceptReport(true, 0, 35, 1, 35, 8));
    TEST_ASSERT_FALSE(acceptReport(true, 0, 35, 0, 42, 8));
    TEST_ASSERT_FALSE(acceptReport(true, 0, 35, 0, 35, 7));
    TEST_ASSERT_FALSE(acceptReport(true, 0, 35, 0, 35, 9));
    KeyPipeline ble, usb;
    std::string typed;
    ble.setCallback([&](const KeyEvent& e) { if (e.pressed) typed += e.textString(); });
    uint8_t report[8] = {};
    for (int key = 4; key <= 6; ++key) {
        report[2] = key;
        TEST_ASSERT_TRUE(acceptReport(true, 0, 35, 0, 35, sizeof report));
        TEST_ASSERT_TRUE(ble.ingestReport(report, sizeof report, 0));
        TEST_ASSERT_TRUE(ble.repeatActive());
        TEST_ASSERT_FALSE(usb.repeatActive());
        report[2] = 0;
        TEST_ASSERT_TRUE(ble.ingestReport(report, sizeof report, 10));
        TEST_ASSERT_FALSE(ble.repeatActive());
    }
    TEST_ASSERT_EQUAL_STRING("abc", typed.c_str());
}
void test_backoff_is_bounded() {
    TEST_ASSERT_EQUAL(1, retrySeconds(0));
    TEST_ASSERT_EQUAL(4, retrySeconds(2));
    TEST_ASSERT_EQUAL(16, retrySeconds(4));
    TEST_ASSERT_EQUAL(16, retrySeconds(1000));
}
int main() {
    UNITY_BEGIN();
    RUN_TEST(test_advertisement_filter);
    RUN_TEST(test_mx_mechanical_characteristics);
    RUN_TEST(test_invalid_or_missing_characteristics);
    RUN_TEST(test_only_subscribed_input_reaches_pipeline);
    RUN_TEST(test_backoff_is_bounded);
    return UNITY_END();
}
