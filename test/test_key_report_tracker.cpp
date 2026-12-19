// Unit tests for KeyReportTracker and KeyRepeater
// Tests cover report differences, invalid reports, and the repeat timing.

#include <unity.h>
#include "key_report_tracker.h"
#include "key_repeater.h"
#include <string>
#include <vector>

void setUp(void) {}
void tearDown(void) {}

namespace {

struct KeyChange {
    uint8_t usage;
    bool pressed;
    uint8_t modifiers;
};

// A boot protocol report: byte 0 is the modifiers, bytes 2 to 7 are the keys
struct Report {
    uint8_t data[8] = {};

    Report(std::initializer_list<uint8_t> keys, uint8_t modifiers = 0) {
        int i = 2;
        for (uint8_t key : keys) {
            data[i++] = key;
        }
        data[0] = modifiers;
    }
};

class Tracker {
public:
    KeyReportTracker tracker;

    bool feed(const Report& report) {
        changes.clear();
        tracker.setCallback([this](uint8_t usage, bool pressed, uint8_t modifiers) {
            changes.push_back({usage, pressed, modifiers});
        });
        return tracker.process(report.data, sizeof(report.data));
    }

    // The usages in order. A minus sign is a release.
    std::string sequence() const {
        std::string result;
        for (const KeyChange& change : changes) {
            if (!result.empty()) result += ' ';
            if (!change.pressed) result += '-';
            result += std::to_string(static_cast<int>(change.usage));
        }
        return result;
    }

    std::vector<KeyChange> changes;
};

}  // namespace

void test_tracker_reports_press_and_release(void) {
    Tracker t;
    TEST_ASSERT_TRUE(t.feed(Report({0x04})));
    TEST_ASSERT_EQUAL_STRING("4", t.sequence().c_str());
    TEST_ASSERT_EQUAL(0x04, t.changes[0].usage);
    TEST_ASSERT_TRUE(t.changes[0].pressed);

    // The same report again gives no event
    TEST_ASSERT_TRUE(t.feed(Report({0x04})));
    TEST_ASSERT_EQUAL_STRING("", t.sequence().c_str());

    TEST_ASSERT_TRUE(t.feed(Report({})));
    TEST_ASSERT_EQUAL_STRING("-4", t.sequence().c_str());
    TEST_ASSERT_FALSE(t.changes[0].pressed);
}

void test_tracker_reports_two_keys(void) {
    Tracker t;
    // The user holds A, then also B
    t.feed(Report({0x04}));
    TEST_ASSERT_TRUE(t.feed(Report({0x04, 0x05})));
    TEST_ASSERT_EQUAL_STRING("5", t.sequence().c_str());
    TEST_ASSERT_EQUAL(0x05, t.tracker.lastPressed());

    // The user releases A. B is still down
    TEST_ASSERT_TRUE(t.feed(Report({0x05})));
    TEST_ASSERT_EQUAL_STRING("-4", t.sequence().c_str());
    TEST_ASSERT_EQUAL(0x05, t.tracker.lastPressed());

    // The user releases B
    t.feed(Report({}));
    TEST_ASSERT_EQUAL_STRING("-5", t.sequence().c_str());
    TEST_ASSERT_EQUAL(0, t.tracker.lastPressed());
}

void test_tracker_reports_modifiers(void) {
    Tracker t;
    // Shift goes down before the key
    t.feed(Report({0x04}, 0x02));
    TEST_ASSERT_EQUAL(0x02, t.changes[0].modifiers);

    // Shift goes up while the key is still down. The release has the new modifiers
    t.feed(Report({0x04}, 0x00));
    TEST_ASSERT_EQUAL_STRING("", t.sequence().c_str());
    t.feed(Report({}, 0x00));
    TEST_ASSERT_EQUAL_STRING("-4", t.sequence().c_str());
    TEST_ASSERT_EQUAL(0x00, t.changes[0].modifiers);
}

void test_tracker_ignores_invalid_reports(void) {
    Tracker t;
    // A report that is too short
    TEST_ASSERT_FALSE(t.tracker.process(nullptr, 8));
    uint8_t short_report[7] = {};
    TEST_ASSERT_FALSE(t.tracker.process(short_report, sizeof(short_report)));

    // ErrorRollOver: the keyboard cannot report its keys. The state does not change
    t.feed(Report({0x04}));
    TEST_ASSERT_FALSE(t.feed(Report({0x01, 0x01, 0x01, 0x01, 0x01, 0x01})));
    TEST_ASSERT_FALSE(t.feed(Report({0x02, 0x02, 0x02, 0x02, 0x02, 0x02})));
    TEST_ASSERT_FALSE(t.feed(Report({0x03, 0x03, 0x03, 0x03, 0x03, 0x03})));
    TEST_ASSERT_EQUAL_STRING("", t.sequence().c_str());

    // The keyboard can report again. The key is still down: no new press
    TEST_ASSERT_TRUE(t.feed(Report({0x04})));
    TEST_ASSERT_EQUAL_STRING("", t.sequence().c_str());
    t.feed(Report({}));
    TEST_ASSERT_EQUAL_STRING("-4", t.sequence().c_str());
}

void test_tracker_reset_forgets_keys(void) {
    Tracker t;
    t.feed(Report({0x04, 0x05}));
    t.tracker.reset();
    TEST_ASSERT_EQUAL(0, t.tracker.lastPressed());

    // The tracker sends no release for the old keys
    TEST_ASSERT_TRUE(t.feed(Report({})));
    TEST_ASSERT_EQUAL_STRING("", t.sequence().c_str());

    // The same key again is a new press
    t.feed(Report({0x04}));
    TEST_ASSERT_EQUAL_STRING("4", t.sequence().c_str());
}

void test_tracker_has_no_callback(void) {
    // A tracker without a callback does not fail
    KeyReportTracker tracker;
    Report report({0x04});
    TEST_ASSERT_TRUE(tracker.process(report.data, sizeof(report.data)));
}

// ============================================================================
// KeyRepeater
// ============================================================================

void test_repeater_starts_after_delay(void) {
    KeyRepeater repeater;
    TEST_ASSERT_FALSE(repeater.poll(1000));

    repeater.onKey(true, 0x08, true, 1000000);
    TEST_ASSERT_EQUAL(0x08, repeater.activeUsage());

    // No repeat before the delay
    TEST_ASSERT_FALSE(repeater.poll(1000000 + KeyRepeater::kDelayUs - 1));

    // The first repeat at the end of the delay
    TEST_ASSERT_TRUE(repeater.poll(1000000 + KeyRepeater::kDelayUs));

    // Then one repeat for each period
    const int64_t t1 = 1000000 + KeyRepeater::kDelayUs;
    TEST_ASSERT_FALSE(repeater.poll(t1 + KeyRepeater::kPeriodUs - 1));
    TEST_ASSERT_TRUE(repeater.poll(t1 + KeyRepeater::kPeriodUs));
    TEST_ASSERT_TRUE(repeater.poll(t1 + 2 * KeyRepeater::kPeriodUs));
}

void test_repeater_stops_on_release(void) {
    KeyRepeater repeater;
    repeater.onKey(true, 0x4F, true, 0);
    TEST_ASSERT_TRUE(repeater.poll(KeyRepeater::kDelayUs + 10));

    // The release of a different key does not stop the repeat
    repeater.onKey(false, 0x04, true, 20);
    TEST_ASSERT_EQUAL(0x4F, repeater.activeUsage());
    TEST_ASSERT_TRUE(repeater.poll(KeyRepeater::kDelayUs + KeyRepeater::kPeriodUs + 20));

    // The release of the key stops the repeat
    repeater.onKey(false, 0x4F, true, 30);
    TEST_ASSERT_EQUAL(0, repeater.activeUsage());
    TEST_ASSERT_FALSE(repeater.poll(100 * KeyRepeater::kDelayUs));
}

void test_repeater_last_key_wins(void) {
    KeyRepeater repeater;
    repeater.onKey(true, 0x08, true, 0);
    // A second key goes down at 200 ms. Its delay starts then
    repeater.onKey(true, 0x09, true, 200000);
    TEST_ASSERT_EQUAL(0x09, repeater.activeUsage());
    TEST_ASSERT_FALSE(repeater.poll(KeyRepeater::kDelayUs));
    TEST_ASSERT_FALSE(repeater.poll(200000 + KeyRepeater::kDelayUs - 1));
    TEST_ASSERT_TRUE(repeater.poll(200000 + KeyRepeater::kDelayUs));

    // The release of the second key stops the repeat
    repeater.onKey(false, 0x09, true, 900000);
    TEST_ASSERT_EQUAL(0, repeater.activeUsage());
}

void test_repeater_ignores_keys_that_do_not_repeat(void) {
    KeyRepeater repeater;
    // Space does not repeat
    repeater.onKey(true, 0x2C, false, 0);
    TEST_ASSERT_EQUAL(0, repeater.activeUsage());
    TEST_ASSERT_FALSE(repeater.poll(KeyRepeater::kDelayUs + 5000));

    // A Space press does not stop the repeat of a letter that is still down
    repeater.onKey(true, 0x08, true, 10000);
    repeater.onKey(true, 0x2C, false, 20000);
    TEST_ASSERT_EQUAL(0x08, repeater.activeUsage());
    TEST_ASSERT_TRUE(repeater.poll(10000 + KeyRepeater::kDelayUs));

    // Usage 0 is not a key
    repeater.reset();
    repeater.onKey(true, 0, true, 0);
    TEST_ASSERT_EQUAL(0, repeater.activeUsage());
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_tracker_reports_press_and_release);
    RUN_TEST(test_tracker_reports_two_keys);
    RUN_TEST(test_tracker_reports_modifiers);
    RUN_TEST(test_tracker_ignores_invalid_reports);
    RUN_TEST(test_tracker_reset_forgets_keys);
    RUN_TEST(test_tracker_has_no_callback);
    RUN_TEST(test_repeater_starts_after_delay);
    RUN_TEST(test_repeater_stops_on_release);
    RUN_TEST(test_repeater_last_key_wins);
    RUN_TEST(test_repeater_ignores_keys_that_do_not_repeat);
    return UNITY_END();
}
