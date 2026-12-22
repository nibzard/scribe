// ABOUTME: Host tests for the number of the AI request and its time limit.
// ABOUTME: Each test keeps a rule of the writing assistant: what the user sees when a request
// ABOUTME: ends, when the user cancels it, and when a new request replaces it.

#include <unity.h>
#include "ai_request.h"

#include <atomic>
#include <cstdint>
#include <thread>
#include <vector>

using ai_request::State;

void setUp() {}
void tearDown() {}

namespace {

// The parts of the answer that the service sends in two minutes: one part each ten seconds.
constexpr int64_t kTenSeconds = 10000;

// A copy of the rules of `UIApp` for the AI request, without LVGL and FreeRTOS. The test
// describes what the Magic Bar shows. `UIApp` cannot run on a host.
struct Harness {
    enum class Type { Delta, Complete };
    struct Event {
        Type type;
        uint32_t request_id;
        bool ok;
    };

    State request;
    std::vector<Event> queue;     // the queue that the UI task reads
    std::vector<uint32_t> parts;  // the number of the request of each part that the bar shows
    std::vector<bool> ends;       // the result of each end that the bar shows
    bool bar_visible = false;

    // A function of the request, on the task of the request (`UIApp::enqueueAIEvent()`). The
    // result is false when the event is stale: `UIApp` deletes the event.
    bool callback(uint32_t request_id, Type type, bool ok = true) {
        if (!request.isCurrent(request_id)) {
            return false;
        }
        queue.push_back({type, request_id, ok});
        return true;
    }

    // `UIApp::startAIPromptRequest()`: the new request replaces the request that runs.
    uint32_t start(int64_t now_ms) {
        cancel();
        bar_visible = true;
        request.started(now_ms);
        return request.current();
    }

    // `UIApp::cancelAIRequest()`
    void cancel() {
        request.cancel();
        queue.clear();
    }

    // The part of `UIApp::processAsyncEvents()` for the AI request
    void process(int64_t now_ms) {
        const uint32_t current = request.current();
        for (const Event& event : queue) {
            const bool stale = event.request_id != current;
            if (!stale && bar_visible) {
                if (event.type == Type::Delta) {
                    parts.push_back(event.request_id);
                } else {
                    request.ended();
                    ends.push_back(event.ok);
                }
            }
        }
        queue.clear();
        // A request must end, also when the service sends data without an end.
        if (bar_visible && request.timedOut(now_ms)) {
            cancel();
            ends.push_back(false);  // `onComplete(false, ...)`: the error "network"
        }
    }
};

}  // namespace

// ---- The number of the request ----------------------------------------------------------------

void test_the_first_request_has_the_number_1() {
    // `UIApp` ends the request that runs before each new request. Thus the number is higher by
    // one when the request starts.
    State state;
    TEST_ASSERT_EQUAL_UINT32(0, state.current());
    state.cancel();
    TEST_ASSERT_EQUAL_UINT32(1, state.current());
    state.cancel();
    TEST_ASSERT_EQUAL_UINT32(2, state.current());
}

void test_a_cancel_makes_the_events_on_the_way_stale() {
    // The task of the request can send an event after the cancel. Its number is the number of
    // the request that ended, and the UI task deletes the event.
    State state;
    state.cancel();
    const uint32_t request = state.current();
    TEST_ASSERT_TRUE(state.isCurrent(request));
    state.started(5000);
    state.cancel();
    TEST_ASSERT_FALSE(state.isCurrent(request));
    TEST_ASSERT_TRUE(state.current() > request);
}

void test_a_new_request_replaces_the_one_that_runs() {
    State state;
    const uint32_t first = [&] {
        state.cancel();
        state.started(0);
        return state.current();
    }();
    const uint32_t second = [&] {
        state.cancel();
        state.started(100);
        return state.current();
    }();
    TEST_ASSERT_TRUE(first != second);
    TEST_ASSERT_FALSE(state.isCurrent(first));
    TEST_ASSERT_TRUE(state.isCurrent(second));
}

// ---- The time limit ---------------------------------------------------------------------------

void test_the_limit_of_a_request_is_two_minutes() {
    State state;
    state.started(0);
    TEST_ASSERT_EQUAL_INT64(120000, ai_request::kLimitMs);
    TEST_ASSERT_FALSE(state.timedOut(0));
    TEST_ASSERT_FALSE(state.timedOut(119999));
    TEST_ASSERT_TRUE(state.timedOut(120000));
    TEST_ASSERT_TRUE(state.timedOut(600000));
}

void test_the_limit_starts_when_the_service_takes_the_request() {
    State state;
    const int64_t start = 3600000;  // one hour after the boot
    state.started(start);
    TEST_ASSERT_FALSE(state.timedOut(start + 119999));
    TEST_ASSERT_TRUE(state.timedOut(start + 120000));
}

void test_a_request_at_the_first_millisecond_after_a_reset_has_the_limit_too() {
    // The time of the device starts at 0. The old rule read the start time 0 as "no request
    // runs", and a request at that time had no limit.
    State state;
    state.started(0);
    TEST_ASSERT_TRUE(state.running());
    TEST_ASSERT_FALSE(state.timedOut(119999));
    TEST_ASSERT_TRUE(state.timedOut(120000));
}

void test_the_end_of_a_request_stops_the_limit() {
    State state;
    state.started(0);
    TEST_ASSERT_TRUE(state.running());
    state.ended();
    TEST_ASSERT_FALSE(state.running());
    TEST_ASSERT_FALSE(state.timedOut(1));
    TEST_ASSERT_FALSE(state.timedOut(120000));
    TEST_ASSERT_FALSE(state.timedOut(86400000));
}

void test_a_cancel_stops_the_limit() {
    State state;
    state.started(0);
    state.cancel();
    TEST_ASSERT_FALSE(state.running());
    TEST_ASSERT_FALSE(state.timedOut(120000));
    TEST_ASSERT_FALSE(state.timedOut(86400000));
}

void test_a_request_that_did_not_start_has_no_limit() {
    // The service did not take the request: `UIApp` shows a toast and does not call `started()`.
    State state;
    state.cancel();
    TEST_ASSERT_FALSE(state.running());
    TEST_ASSERT_FALSE(state.timedOut(86400000));
}

void test_a_new_request_gets_its_own_limit() {
    // The first request started at 0. The second request starts at 100 seconds. The limit of the
    // second request ends at 220 seconds.
    State state;
    state.started(0);
    state.cancel();
    state.started(100000);
    TEST_ASSERT_FALSE(state.timedOut(120000));
    TEST_ASSERT_FALSE(state.timedOut(219999));
    TEST_ASSERT_TRUE(state.timedOut(220000));
}

void test_parts_of_the_answer_do_not_move_the_limit() {
    // The limit counts from the start of the request. A stream that sends parts without an end
    // stops two minutes after the start.
    State state;
    state.started(0);
    for (int64_t now = kTenSeconds; now < ai_request::kLimitMs; now += kTenSeconds) {
        state.running();  // The bar shows a part here. The state does not change.
        TEST_ASSERT_FALSE(state.timedOut(now));
    }
    TEST_ASSERT_TRUE(state.timedOut(ai_request::kLimitMs));
}

void test_the_task_of_the_request_reads_the_number_while_the_ui_task_changes_it() {
    // The task of the request reads the number while the UI task changes it. The ThreadSanitizer
    // (`-fsanitize=thread`) reports a race when the number is not atomic.
    State state;
    std::atomic<bool> stop{false};
    std::atomic<uint32_t> reads{0};
    std::thread service([&] {
        while (!stop.load()) {
            const uint32_t request_id = state.current();
            // A read can come after a cancel: then the event is stale, and the UI task drops it.
            (void)state.isCurrent(request_id);
            ++reads;
        }
    });
    // The reader must run before the loop starts. Under load, the scheduler can start the new
    // thread after the loop: no read is in the test, and the test says nothing about a race.
    while (reads.load() == 0) {
        std::this_thread::yield();
    }
    constexpr uint32_t kRequests = 20000;
    for (uint32_t i = 0; i < kRequests; ++i) {
        state.cancel();
        state.started(i);
        state.ended();
    }
    stop.store(true);
    service.join();
    TEST_ASSERT_TRUE(reads.load() > 0);
    TEST_ASSERT_EQUAL_UINT32(kRequests, state.current());
    TEST_ASSERT_FALSE(state.isCurrent(kRequests - 1));
    TEST_ASSERT_TRUE(state.isCurrent(kRequests));
}

// ---- What the user sees -----------------------------------------------------------------------

void test_the_bar_shows_the_parts_of_the_request_in_order() {
    Harness ui;
    const uint32_t request = ui.start(1000);
    TEST_ASSERT_TRUE(ui.callback(request, Harness::Type::Delta));
    TEST_ASSERT_TRUE(ui.callback(request, Harness::Type::Delta));
    ui.process(1002);
    TEST_ASSERT_TRUE(ui.callback(request, Harness::Type::Delta));
    TEST_ASSERT_TRUE(ui.callback(request, Harness::Type::Complete));
    ui.process(1004);

    TEST_ASSERT_EQUAL_UINT32(3, ui.parts.size());
    for (uint32_t part : ui.parts) {
        TEST_ASSERT_EQUAL_UINT32(request, part);
    }
    TEST_ASSERT_EQUAL_UINT32(1, ui.ends.size());
    TEST_ASSERT_TRUE(ui.ends[0]);
    TEST_ASSERT_TRUE(ui.queue.empty());
}

void test_a_cancel_discards_the_parts_that_are_in_the_queue() {
    // The user hides the bar or edits the document before the UI task reads the queue.
    Harness ui;
    const uint32_t request = ui.start(1000);
    TEST_ASSERT_TRUE(ui.callback(request, Harness::Type::Delta));
    TEST_ASSERT_TRUE(ui.callback(request, Harness::Type::Complete));
    ui.cancel();
    ui.process(1002);
    TEST_ASSERT_TRUE(ui.parts.empty());
    TEST_ASSERT_TRUE(ui.ends.empty());
}

void test_the_end_of_a_cancelled_request_does_not_reach_the_bar() {
    // The service sends the end after the cancel.
    Harness ui;
    const uint32_t request = ui.start(1000);
    ui.cancel();
    TEST_ASSERT_FALSE(ui.callback(request, Harness::Type::Delta));
    TEST_ASSERT_FALSE(ui.callback(request, Harness::Type::Complete));
    ui.process(1002);
    TEST_ASSERT_TRUE(ui.parts.empty());
    TEST_ASSERT_TRUE(ui.ends.empty());
}

void test_the_parts_of_two_requests_do_not_mix() {
    // The user sends a new prompt while the first request runs.
    Harness ui;
    const uint32_t first = ui.start(1000);
    TEST_ASSERT_TRUE(ui.callback(first, Harness::Type::Delta));
    const uint32_t second = ui.start(1001);
    TEST_ASSERT_FALSE(ui.callback(first, Harness::Type::Delta));
    TEST_ASSERT_TRUE(ui.callback(second, Harness::Type::Delta));
    TEST_ASSERT_FALSE(ui.callback(first, Harness::Type::Complete));
    TEST_ASSERT_TRUE(ui.callback(second, Harness::Type::Complete));
    ui.process(1003);

    TEST_ASSERT_EQUAL_UINT32(1, ui.parts.size());
    TEST_ASSERT_EQUAL_UINT32(second, ui.parts[0]);
    TEST_ASSERT_EQUAL_UINT32(1, ui.ends.size());
    TEST_ASSERT_TRUE(ui.ends[0]);
}

void test_the_part_of_a_cancelled_request_in_the_queue_is_dropped_at_the_read() {
    // `UIApp::enqueueAIEvent()` reads the number of the request, and then it puts the event in
    // the queue. A cancel can come between the two. The event has an old number when the UI task
    // reads the queue, and the UI task drops it there.
    Harness ui;
    const uint32_t first = ui.start(1000);
    const uint32_t second = ui.start(1001);
    ui.queue.push_back({Harness::Type::Delta, first, true});
    TEST_ASSERT_TRUE(ui.callback(second, Harness::Type::Delta));
    ui.process(1003);
    TEST_ASSERT_EQUAL_UINT32(1, ui.parts.size());
    TEST_ASSERT_EQUAL_UINT32(second, ui.parts[0]);
}

void test_a_request_that_sends_no_end_stops_after_two_minutes_with_a_failure() {
    Harness ui;
    ui.start(0);
    for (int64_t now = 0; now < ai_request::kLimitMs; now += kTenSeconds) {
        ui.process(now);
    }
    TEST_ASSERT_TRUE(ui.ends.empty());
    ui.process(ai_request::kLimitMs);
    TEST_ASSERT_EQUAL_UINT32(1, ui.ends.size());
    TEST_ASSERT_FALSE(ui.ends[0]);
    // The request ended: the limit does not end it a second time.
    ui.process(ai_request::kLimitMs + kTenSeconds);
    TEST_ASSERT_EQUAL_UINT32(1, ui.ends.size());
    TEST_ASSERT_TRUE(ui.queue.empty());
}

void test_a_request_that_sends_parts_without_an_end_also_stops_at_the_limit() {
    Harness ui;
    const uint32_t request = ui.start(0);
    for (int64_t now = kTenSeconds; now <= ai_request::kLimitMs; now += kTenSeconds) {
        TEST_ASSERT_TRUE(ui.callback(request, Harness::Type::Delta));
        ui.process(now);
    }
    // Each part up to 120 seconds is on the bar: the UI task reads the queue before it looks
    // at the limit. Then the limit ends the request.
    TEST_ASSERT_EQUAL_UINT32(12, ui.parts.size());
    TEST_ASSERT_EQUAL_UINT32(1, ui.ends.size());
    TEST_ASSERT_FALSE(ui.ends[0]);
    // The service sends another part after the limit. The UI task drops it.
    TEST_ASSERT_FALSE(ui.callback(request, Harness::Type::Delta));
}

void test_the_end_of_a_request_stops_the_limit_for_the_rest_of_the_session() {
    Harness ui;
    const uint32_t request = ui.start(0);
    TEST_ASSERT_TRUE(ui.callback(request, Harness::Type::Complete, false));
    ui.process(500);
    TEST_ASSERT_EQUAL_UINT32(1, ui.ends.size());
    TEST_ASSERT_FALSE(ui.ends[0]);  // The service reported an error
    ui.process(ai_request::kLimitMs);
    ui.process(86400000);
    TEST_ASSERT_EQUAL_UINT32(1, ui.ends.size());
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_the_first_request_has_the_number_1);
    RUN_TEST(test_a_cancel_makes_the_events_on_the_way_stale);
    RUN_TEST(test_a_new_request_replaces_the_one_that_runs);
    RUN_TEST(test_the_limit_of_a_request_is_two_minutes);
    RUN_TEST(test_the_limit_starts_when_the_service_takes_the_request);
    RUN_TEST(test_a_request_at_the_first_millisecond_after_a_reset_has_the_limit_too);
    RUN_TEST(test_the_end_of_a_request_stops_the_limit);
    RUN_TEST(test_a_cancel_stops_the_limit);
    RUN_TEST(test_a_request_that_did_not_start_has_no_limit);
    RUN_TEST(test_a_new_request_gets_its_own_limit);
    RUN_TEST(test_parts_of_the_answer_do_not_move_the_limit);
    RUN_TEST(test_the_task_of_the_request_reads_the_number_while_the_ui_task_changes_it);
    RUN_TEST(test_the_bar_shows_the_parts_of_the_request_in_order);
    RUN_TEST(test_a_cancel_discards_the_parts_that_are_in_the_queue);
    RUN_TEST(test_the_end_of_a_cancelled_request_does_not_reach_the_bar);
    RUN_TEST(test_the_parts_of_two_requests_do_not_mix);
    RUN_TEST(test_the_part_of_a_cancelled_request_in_the_queue_is_dropped_at_the_read);
    RUN_TEST(test_a_request_that_sends_no_end_stops_after_two_minutes_with_a_failure);
    RUN_TEST(test_a_request_that_sends_parts_without_an_end_also_stops_at_the_limit);
    RUN_TEST(test_the_end_of_a_request_stops_the_limit_for_the_rest_of_the_session);
    return UNITY_END();
}
