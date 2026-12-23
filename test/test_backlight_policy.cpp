// ABOUTME: Unit tests for the levels of Dim and Doze: the backlight after a time without input.
// ABOUTME: The policy is pure logic, thus the tests need no device and no stand-in.

#include <unity.h>

#include "backlight_policy.h"

void setUp(void) {}
void tearDown(void) {}

namespace {

using Policy = BacklightPolicy;

constexpr int64_t kMinute = 60 * 1000;
constexpr int64_t kHour = 60 * kMinute;
// After one minute and before three minutes
constexpr int64_t kDimTime = 90 * 1000;
// After three minutes
constexpr int64_t kDozeTime = 4 * kMinute;

// The level without work on the screen.
int level(int user_percent, int64_t idle_ms, bool enabled = true) {
    return Policy::targetPercent(user_percent, idle_ms, enabled, false);
}

// The times and the levels are a decision: a change of one of them is a change of the design.
void test_the_times_and_the_levels_of_the_design(void) {
    TEST_ASSERT_EQUAL_INT64(60 * 1000, Policy::kDimAfterMs);
    TEST_ASSERT_EQUAL_INT64(3 * 60 * 1000, Policy::kDozeAfterMs);
    TEST_ASSERT_EQUAL(30, Policy::kDimPercent);
    TEST_ASSERT_EQUAL(5, Policy::kDimFloorPercent);
}

// Before one minute, the backlight has the level of the user.
void test_awake_keeps_the_level_of_the_user(void) {
    TEST_ASSERT_EQUAL(50, level(50, 0));
    TEST_ASSERT_EQUAL(50, level(50, 30 * 1000));
    TEST_ASSERT_EQUAL(100, level(100, Policy::kDimAfterMs - 1));
    TEST_ASSERT_EQUAL(7, level(7, 59 * 1000));
}

// Dim starts at one minute without input.
void test_dim_starts_at_one_minute(void) {
    TEST_ASSERT_EQUAL(15, level(50, Policy::kDimAfterMs));
    TEST_ASSERT_EQUAL(15, level(50, Policy::kDozeAfterMs - 1));
}

// Doze starts at three minutes without input: the backlight is off.
void test_doze_starts_at_three_minutes(void) {
    TEST_ASSERT_EQUAL(0, level(50, Policy::kDozeAfterMs));
    TEST_ASSERT_EQUAL(0, level(100, kDozeTime));
    TEST_ASSERT_EQUAL(0, level(5, kHour));
}

void test_dim_is_thirty_percent_of_the_level_of_the_user(void) {
    TEST_ASSERT_EQUAL(30, level(100, kDimTime));
    // A fraction rounds down
    TEST_ASSERT_EQUAL(29, level(99, kDimTime));
    TEST_ASSERT_EQUAL(9, level(31, kDimTime));
    TEST_ASSERT_EQUAL(0, level(0, kDimTime));
}

void test_dim_is_five_percent_at_the_least(void) {
    TEST_ASSERT_EQUAL(5, level(5, kDimTime));
    TEST_ASSERT_EQUAL(5, level(10, kDimTime));
    TEST_ASSERT_EQUAL(5, level(16, kDimTime));
    TEST_ASSERT_EQUAL(5, level(17, kDimTime));
    TEST_ASSERT_EQUAL(6, level(20, kDimTime));
}

// A level of the user below 5 stays at that level.
void test_dim_is_never_above_the_level_of_the_user(void) {
    TEST_ASSERT_EQUAL(0, level(0, kDimTime));
    TEST_ASSERT_EQUAL(1, level(1, kDimTime));
    TEST_ASSERT_EQUAL(3, level(3, kDimTime));
    TEST_ASSERT_EQUAL(5, level(5, kDimTime));
}

// After an input, the time without input starts again at zero.
void test_an_input_gives_the_level_of_the_user_back(void) {
    // Dim, then an input
    TEST_ASSERT_EQUAL(15, level(50, kDimTime));
    TEST_ASSERT_EQUAL(50, level(50, 0));
    // Doze, then an input
    TEST_ASSERT_EQUAL(0, level(50, kDozeTime));
    TEST_ASSERT_EQUAL(50, level(50, 1));
}

// Dim and Doze are off: the backlight keeps the level of the user at each time.
void test_off_keeps_the_level_of_the_user(void) {
    TEST_ASSERT_EQUAL(50, level(50, kDimTime, false));
    TEST_ASSERT_EQUAL(50, level(50, kDozeTime, false));
    TEST_ASSERT_EQUAL(50, level(50, 24 * kHour, false));
}

// A send, an export, or a format of the card shows its progress on the screen, and the user
// must see that screen. The backlight is at the level of the user during that work. A key can
// start the work in Dim or in Doze, and the time without input is long then.
void test_work_on_the_screen_keeps_the_level_of_the_user(void) {
    // The work starts in Dim
    TEST_ASSERT_EQUAL(50, Policy::targetPercent(50, kDimTime, true, true));
    // The work starts in Doze
    TEST_ASSERT_EQUAL(50, Policy::targetPercent(50, kDozeTime, true, true));
    TEST_ASSERT_EQUAL(50, Policy::targetPercent(50, 24 * kHour, true, true));
    // The level of the user is the level at each setting
    TEST_ASSERT_EQUAL(100, Policy::targetPercent(100, kDozeTime, true, true));
    TEST_ASSERT_EQUAL(7, Policy::targetPercent(7, kDozeTime, true, true));
    TEST_ASSERT_EQUAL(0, Policy::targetPercent(0, kDozeTime, true, true));
    // The work lasts more than three minutes
    TEST_ASSERT_EQUAL(50, Policy::targetPercent(50, 10 * kMinute, true, true));
    // Without work on the screen, Dim and Doze keep their rules.
    TEST_ASSERT_EQUAL(15, Policy::targetPercent(50, kDimTime, true, false));
    TEST_ASSERT_EQUAL(0, Policy::targetPercent(50, kDozeTime, true, false));
}

// The rules hold at each level of the user. The backlight gets darker or stays the same while
// the time passes, and it is never above the level of the user.
void test_the_rules_hold_at_each_level_of_the_user(void) {
    for (int user = 0; user <= 100; user++) {
        const int awake = level(user, 0);
        const int dim = level(user, kDimTime);
        TEST_ASSERT_EQUAL(user, awake);
        TEST_ASSERT_EQUAL(0, level(user, kDozeTime));
        TEST_ASSERT_TRUE(dim <= awake);
        if (user < Policy::kDimFloorPercent) {
            TEST_ASSERT_EQUAL(user, dim);
        } else {
            TEST_ASSERT_TRUE(dim >= Policy::kDimFloorPercent);
        }
    }
}

}  // namespace

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_the_times_and_the_levels_of_the_design);
    RUN_TEST(test_awake_keeps_the_level_of_the_user);
    RUN_TEST(test_dim_starts_at_one_minute);
    RUN_TEST(test_doze_starts_at_three_minutes);
    RUN_TEST(test_dim_is_thirty_percent_of_the_level_of_the_user);
    RUN_TEST(test_dim_is_five_percent_at_the_least);
    RUN_TEST(test_dim_is_never_above_the_level_of_the_user);
    RUN_TEST(test_an_input_gives_the_level_of_the_user_back);
    RUN_TEST(test_off_keeps_the_level_of_the_user);
    RUN_TEST(test_work_on_the_screen_keeps_the_level_of_the_user);
    RUN_TEST(test_the_rules_hold_at_each_level_of_the_user);
    return UNITY_END();
}
