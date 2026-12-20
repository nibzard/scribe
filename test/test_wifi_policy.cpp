// Unit tests for WiFiPolicy
// Tests cover the two modes, the on-demand holders, the backoff after failed automatic
// attempts, the minimum interval between automatic starts, and the grace period before stop.

#include <unity.h>
#include "wifi_policy.h"

void setUp(void) {}
void tearDown(void) {}

namespace {

using Mode = WiFiPolicy::Mode;
using Holder = WiFiPolicy::Holder;

constexpr int64_t kMinute = 60 * 1000;
constexpr int64_t kHour = 60 * kMinute;

// A start that connects
void connect(WiFiPolicy& p, int64_t now_ms, bool automatic) {
    p.onStart(now_ms, automatic);
    p.onConnected(now_ms + 2000);
}

// A start that fails with no known network at the same instant
void fail(WiFiPolicy& p, int64_t now_ms, bool automatic) {
    p.onStart(now_ms, automatic);
    p.onAttemptFailed(now_ms);
}

}  // namespace

// Mode Off: nothing starts the WiFi without a request, whatever the backup does.
void test_off_mode_never_connects_by_itself(void) {
    WiFiPolicy p;
    p.setMode(Mode::Off);
    p.setBackupUsable(true);
    TEST_ASSERT_FALSE(p.wantConnection(0, true));
    TEST_ASSERT_FALSE(p.wantConnection(kHour, true));
    TEST_ASSERT_EQUAL_INT64(-1, p.nextAutomaticMs(kHour, true));
}

// A request starts the WiFi in mode Off and holds it until the release.
void test_holder_connects_in_off_mode_and_holds(void) {
    WiFiPolicy p;
    p.setMode(Mode::Off);
    p.hold(Holder::SyncNow);
    TEST_ASSERT_TRUE(p.wantConnection(1000, false));
    connect(p, 1000, false);
    TEST_ASSERT_FALSE(p.wantConnection(3000, false));
    // Still held after a long time with no work
    TEST_ASSERT_FALSE(p.wantStop(kHour, false));
    p.release(Holder::SyncNow);
    TEST_ASSERT_FALSE(p.wantStop(kHour + WiFiPolicy::kGraceMs - 1, false));
    TEST_ASSERT_TRUE(p.wantStop(kHour + WiFiPolicy::kGraceMs, false));
    p.onStopped();
    TEST_ASSERT_FALSE(p.wantConnection(kHour + kMinute, false));
}

// Auto without a usable backup has no work.
void test_auto_needs_a_usable_backup(void) {
    WiFiPolicy p;
    p.setMode(Mode::Auto);
    p.setBackupUsable(false);
    TEST_ASSERT_FALSE(p.wantConnection(0, true));
    p.setBackupUsable(true);
    TEST_ASSERT_TRUE(p.wantConnection(0, true));
    // Nothing to do without pending work
    TEST_ASSERT_FALSE(p.wantConnection(0, false));
}

// An automatic start that connects ends after the grace period when the work is done.
void test_auto_connects_for_pending_backup_then_stops_after_grace(void) {
    WiFiPolicy p;
    p.setMode(Mode::Auto);
    p.setBackupUsable(true);
    TEST_ASSERT_TRUE(p.wantConnection(0, true));
    p.onStart(0, true);
    // The start is on its way: no second start
    TEST_ASSERT_FALSE(p.wantConnection(100, true));
    p.onConnected(2000);
    // The backup has work: the WiFi stays on, and each tick with work starts the grace
    TEST_ASSERT_FALSE(p.wantStop(3000, true));
    TEST_ASSERT_FALSE(p.wantStop(9000, true));
    // The backup is done: the grace period runs from the last tick with work (9 s)
    TEST_ASSERT_FALSE(p.wantStop(9000 + WiFiPolicy::kGraceMs - 1, false));
    TEST_ASSERT_TRUE(p.wantStop(9000 + WiFiPolicy::kGraceMs, false));
    p.onStopped();
}

// A failed automatic attempt stops the WiFi, then waits 30 minutes, 1 hour, 2 hours, and
// then gives up until the next boot.
void test_failed_automatic_attempt_backs_off(void) {
    WiFiPolicy p;
    p.setMode(Mode::Auto);
    p.setBackupUsable(true);

    fail(p, 0, true);
    TEST_ASSERT_TRUE(p.wantStop(1000, true));
    p.onStopped();
    // The wait counts from the failure
    TEST_ASSERT_EQUAL_INT64(30 * kMinute, p.nextAutomaticMs(0, true));
    TEST_ASSERT_FALSE(p.wantConnection(30 * kMinute - 1, true));
    TEST_ASSERT_TRUE(p.wantConnection(30 * kMinute, true));

    fail(p, 30 * kMinute, true);
    p.onStopped();
    TEST_ASSERT_TRUE(p.wantConnection(30 * kMinute + kHour, true));
    TEST_ASSERT_FALSE(p.wantConnection(30 * kMinute + kHour - 1, true));

    fail(p, 90 * kMinute, true);
    p.onStopped();
    TEST_ASSERT_TRUE(p.wantConnection(90 * kMinute + 2 * kHour, true));

    // The fourth failure: no automatic attempt until the next boot
    fail(p, 90 * kMinute + 2 * kHour, true);
    p.onStopped();
    TEST_ASSERT_TRUE(p.gaveUp());
    TEST_ASSERT_FALSE(p.wantConnection(90 * kMinute + 2 * kHour + 24 * kHour, true));
    TEST_ASSERT_EQUAL_INT64(-1, p.nextAutomaticMs(90 * kMinute + 2 * kHour + 24 * kHour, true));

    // A request still works after the policy gave up
    p.hold(Holder::AiRequest);
    TEST_ASSERT_TRUE(p.wantConnection(90 * kMinute + 2 * kHour + 24 * kHour, false));
}

// A success ends the backoff.
void test_success_resets_the_backoff(void) {
    WiFiPolicy p;
    p.setMode(Mode::Auto);
    p.setBackupUsable(true);
    fail(p, 0, true);
    p.onStopped();
    fail(p, 30 * kMinute, true);
    p.onStopped();
    connect(p, 90 * kMinute, true);
    TEST_ASSERT_FALSE(p.gaveUp());
    p.onStopped();
    TEST_ASSERT_EQUAL_INT64(kMinute, p.nextAutomaticMs(90 * kMinute + 29 * kMinute, true));
    TEST_ASSERT_TRUE(p.wantConnection(90 * kMinute + 30 * kMinute, true));
}

// Automatic starts are at most every 30 minutes.
void test_min_interval_between_automatic_starts(void) {
    WiFiPolicy p;
    p.setMode(Mode::Auto);
    p.setBackupUsable(true);
    connect(p, 0, true);
    p.onStopped();
    // New work 10 minutes later: too early
    TEST_ASSERT_FALSE(p.wantConnection(10 * kMinute, true));
    TEST_ASSERT_EQUAL_INT64(20 * kMinute, p.nextAutomaticMs(10 * kMinute, true));
    // New work 30 minutes later: due
    TEST_ASSERT_TRUE(p.wantConnection(30 * kMinute, true));
}

// A request ignores the mode, the backoff, and the interval.
void test_holder_ignores_mode_and_backoff(void) {
    WiFiPolicy p;
    p.setMode(Mode::Off);
    fail(p, 0, true);
    p.onStopped();
    p.hold(Holder::BeforeSleep);
    TEST_ASSERT_TRUE(p.wantConnection(1000, true));
    connect(p, 1000, false);
    const int64_t held_until = 1000 + WiFiPolicy::kGraceMs + 1;
    TEST_ASSERT_FALSE(p.wantStop(held_until, false));
    p.release(Holder::BeforeSleep);
    // The grace period runs from the release
    TEST_ASSERT_FALSE(p.wantStop(held_until + WiFiPolicy::kGraceMs - 1, false));
    TEST_ASSERT_TRUE(p.wantStop(held_until + WiFiPolicy::kGraceMs, false));
}

// A failed request keeps the WiFi on: the WiFi manager tries again and the request shows
// the failure. Only an automatic attempt stops after a failure.
void test_failed_holder_attempt_keeps_wifi_on(void) {
    WiFiPolicy p;
    p.hold(Holder::SyncNow);
    fail(p, 0, false);
    TEST_ASSERT_FALSE(p.wantStop(3000, false));
    // No time limit while a holder waits
    TEST_ASSERT_FALSE(p.wantStop(kHour, false));
    p.release(Holder::SyncNow);
    TEST_ASSERT_TRUE(p.wantStop(kHour, false));
}

// An automatic start that reports nothing ends after the start timeout.
void test_start_timeout_without_holder(void) {
    WiFiPolicy p;
    p.setMode(Mode::Auto);
    p.setBackupUsable(true);
    p.onStart(0, true);
    TEST_ASSERT_FALSE(p.wantStop(WiFiPolicy::kStartTimeoutMs - 1, true));
    TEST_ASSERT_TRUE(p.wantStop(WiFiPolicy::kStartTimeoutMs, true));
}

// A choice of the user gives the automatic attempts a new start.
void test_mode_change_resets_the_backoff(void) {
    WiFiPolicy p;
    p.setMode(Mode::Auto);
    p.setBackupUsable(true);
    for (int i = 0; i < 4; i++) {
        fail(p, i * 10 * kMinute, true);
        p.onStopped();
    }
    TEST_ASSERT_TRUE(p.gaveUp());
    p.setMode(Mode::Off);
    p.setMode(Mode::Auto);
    TEST_ASSERT_FALSE(p.gaveUp());
    TEST_ASSERT_TRUE(p.wantConnection(100 * kMinute, true));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_off_mode_never_connects_by_itself);
    RUN_TEST(test_holder_connects_in_off_mode_and_holds);
    RUN_TEST(test_auto_needs_a_usable_backup);
    RUN_TEST(test_auto_connects_for_pending_backup_then_stops_after_grace);
    RUN_TEST(test_failed_automatic_attempt_backs_off);
    RUN_TEST(test_success_resets_the_backoff);
    RUN_TEST(test_min_interval_between_automatic_starts);
    RUN_TEST(test_holder_ignores_mode_and_backoff);
    RUN_TEST(test_failed_holder_attempt_keeps_wifi_on);
    RUN_TEST(test_start_timeout_without_holder);
    RUN_TEST(test_mode_change_resets_the_backoff);
    return UNITY_END();
}
