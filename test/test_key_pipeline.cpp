// ABOUTME: Host tests for KeyPipeline: reports to events, the repeat of a held key, reset.
// ABOUTME: The tests inject the time, thus the pipeline needs no timer.

#include <unity.h>
#include "key_pipeline.h"
#include <string>
#include <vector>

void setUp(void) {}
void tearDown(void) {}

namespace {

constexpr uint8_t kA = 0x04;
constexpr uint8_t kLeftCtrl = 0xE0;
constexpr uint8_t kCapsLock = 0x39;
constexpr uint8_t kShift = HidModifier::kLeftShift;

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

class Pipeline {
public:
    KeyPipeline pipeline;

    Pipeline() {
        pipeline.setCallback([this](const KeyEvent& event) { events.push_back(event); });
    }

    // Gives a report to the pipeline. The events of the report replace the old events.
    bool feed(const Report& report, int64_t now_us = 0) {
        events.clear();
        return pipeline.ingestReport(report.data, sizeof(report.data), now_us);
    }

    // Polls the repeat. Returns true when the poll makes an event.
    bool poll(int64_t now_us) {
        events.clear();
        pipeline.pollRepeat(now_us);
        return !events.empty();
    }

    std::vector<KeyEvent> events;
};

}  // namespace

void test_pipeline_reports_press_and_release(void) {
    Pipeline p;
    TEST_ASSERT_TRUE(p.feed(Report({kA})));
    TEST_ASSERT_EQUAL(1, p.events.size());
    TEST_ASSERT_EQUAL(static_cast<int>(KeyEvent::Key::A), static_cast<int>(p.events[0].key));
    TEST_ASSERT_TRUE(p.events[0].pressed);
    TEST_ASSERT_FALSE(p.events[0].repeat);
    TEST_ASSERT_EQUAL_STRING("a", p.events[0].textString().c_str());

    // The same report again gives no event
    TEST_ASSERT_TRUE(p.feed(Report({kA})));
    TEST_ASSERT_EQUAL(0, p.events.size());

    TEST_ASSERT_TRUE(p.feed(Report({})));
    TEST_ASSERT_EQUAL(1, p.events.size());
    TEST_ASSERT_EQUAL(static_cast<int>(KeyEvent::Key::A), static_cast<int>(p.events[0].key));
    TEST_ASSERT_FALSE(p.events[0].pressed);
}

void test_pipeline_passes_the_modifiers(void) {
    Pipeline p;
    TEST_ASSERT_TRUE(p.feed(Report({kA}, kShift)));
    TEST_ASSERT_EQUAL(1, p.events.size());
    TEST_ASSERT_TRUE(p.events[0].shift);
    TEST_ASSERT_FALSE(p.events[0].ctrl);
    TEST_ASSERT_EQUAL_STRING("A", p.events[0].textString().c_str());
}

void test_pipeline_repeats_a_held_key(void) {
    Pipeline p;
    const int64_t press = 1000000;
    TEST_ASSERT_TRUE(p.feed(Report({kA}), press));

    TEST_ASSERT_TRUE(p.pipeline.repeatActive());
    // No repeat before the delay
    TEST_ASSERT_FALSE(p.poll(press + KeyRepeater::kDelayUs - 1));

    // The first repeat at the end of the delay, then one repeat for each period
    const int64_t first = press + KeyRepeater::kDelayUs;
    TEST_ASSERT_TRUE(p.poll(first));
    TEST_ASSERT_EQUAL(1, p.events.size());
    TEST_ASSERT_TRUE(p.events[0].repeat);
    TEST_ASSERT_TRUE(p.events[0].pressed);
    TEST_ASSERT_EQUAL_STRING("a", p.events[0].textString().c_str());
    TEST_ASSERT_FALSE(p.poll(first + KeyRepeater::kPeriodUs - 1));
    TEST_ASSERT_TRUE(p.poll(first + KeyRepeater::kPeriodUs));
    TEST_ASSERT_TRUE(p.poll(first + 2 * KeyRepeater::kPeriodUs));

    // The release stops the repeat
    TEST_ASSERT_TRUE(p.feed(Report({}), first + 3 * KeyRepeater::kPeriodUs));
    TEST_ASSERT_EQUAL(1, p.events.size());
    TEST_ASSERT_FALSE(p.events[0].pressed);
    TEST_ASSERT_FALSE(p.pipeline.repeatActive());
    TEST_ASSERT_FALSE(p.poll(first + 100 * KeyRepeater::kPeriodUs));
}

// A held arrow key repeats with its modifiers (issue #29). Ctrl+Shift+Left selects word by
// word: each repeat carries Ctrl and Shift, and it is handled like the press.
void test_pipeline_repeats_a_held_arrow_with_its_modifiers(void) {
    Pipeline p;
    constexpr uint8_t kLeft = 0x50;  // HID usage of the Left arrow
    constexpr uint8_t kCtrlShift = HidModifier::kLeftCtrl | HidModifier::kLeftShift;
    constexpr int64_t press = 0;
    TEST_ASSERT_TRUE(p.feed(Report({kLeft}, kCtrlShift), press));
    TEST_ASSERT_EQUAL(1, p.events.size());
    TEST_ASSERT_EQUAL(static_cast<int>(KeyEvent::Key::LEFT), static_cast<int>(p.events[0].key));
    TEST_ASSERT_TRUE(p.events[0].ctrl);
    TEST_ASSERT_TRUE(p.events[0].shift);
    TEST_ASSERT_FALSE(p.events[0].repeat);
    TEST_ASSERT_TRUE(p.events[0].canRepeat());

    // The first repeat comes after the delay, then one for each period. Each repeat keeps
    // the modifiers of the press.
    TEST_ASSERT_FALSE(p.poll(press + KeyRepeater::kDelayUs - 1));
    for (int i = 1; i <= 3; ++i) {
        TEST_ASSERT_TRUE(p.poll(press + KeyRepeater::kDelayUs + i * KeyRepeater::kPeriodUs));
        TEST_ASSERT_EQUAL(1, p.events.size());
        TEST_ASSERT_TRUE(p.events[0].repeat);
        TEST_ASSERT_TRUE(p.events[0].pressed);
        TEST_ASSERT_EQUAL(static_cast<int>(KeyEvent::Key::LEFT), static_cast<int>(p.events[0].key));
        TEST_ASSERT_TRUE(p.events[0].ctrl);
        TEST_ASSERT_TRUE(p.events[0].shift);
        TEST_ASSERT_TRUE(p.events[0].canRepeat());
    }

    // The release of the arrow stops the repeat
    TEST_ASSERT_TRUE(p.feed(Report({}, kCtrlShift), 2000000));
    TEST_ASSERT_EQUAL(1, p.events.size());
    TEST_ASSERT_FALSE(p.events[0].pressed);
    TEST_ASSERT_FALSE(p.pipeline.repeatActive());
}

void test_pipeline_modifier_changes_the_repeated_text(void) {
    Pipeline p;
    TEST_ASSERT_TRUE(p.feed(Report({kA}), 0));

    // The user presses Shift while the key is down. The key does not change: no event.
    TEST_ASSERT_TRUE(p.feed(Report({kA}, kShift), 600000));
    TEST_ASSERT_EQUAL(0, p.events.size());

    // The next repeat types the shifted character
    TEST_ASSERT_TRUE(p.poll(600000));
    TEST_ASSERT_TRUE(p.events[0].shift);
    TEST_ASSERT_EQUAL_STRING("A", p.events[0].textString().c_str());

    // The user releases Shift. The next repeat types the character of the press again
    TEST_ASSERT_TRUE(p.feed(Report({kA}, 0), 650000));
    TEST_ASSERT_EQUAL(0, p.events.size());
    TEST_ASSERT_TRUE(p.poll(600000 + KeyRepeater::kPeriodUs + 25000));
    TEST_ASSERT_FALSE(p.events[0].shift);
    TEST_ASSERT_EQUAL_STRING("a", p.events[0].textString().c_str());
}

void test_pipeline_reset_forgets_the_keys_and_the_repeat(void) {
    Pipeline p;
    TEST_ASSERT_TRUE(p.feed(Report({kA}), 0));
    p.pipeline.reset();
    TEST_ASSERT_FALSE(p.pipeline.repeatActive());

    // The pipeline sends no repeat and no release for the old key
    TEST_ASSERT_FALSE(p.poll(KeyRepeater::kDelayUs + 1000));
    TEST_ASSERT_TRUE(p.feed(Report({}), 2000000));
    TEST_ASSERT_EQUAL(0, p.events.size());

    // The same key again is a new press
    TEST_ASSERT_TRUE(p.feed(Report({kA}), 3000000));
    TEST_ASSERT_EQUAL(1, p.events.size());
    TEST_ASSERT_TRUE(p.events[0].pressed);
}

void test_pipeline_reset_clears_caps_lock(void) {
    Pipeline p;
    // Caps Lock on. The Caps Lock key itself makes no event.
    p.feed(Report({kCapsLock}), 0);
    p.feed(Report({}), 1000);
    TEST_ASSERT_TRUE(p.feed(Report({kA}), 2000));
    TEST_ASSERT_EQUAL_STRING("A", p.events[0].textString().c_str());

    // A reset is a new keyboard: Caps Lock is off
    p.pipeline.reset();
    TEST_ASSERT_FALSE(p.pipeline.repeatActive());
    p.feed(Report({}), 3000);
    TEST_ASSERT_TRUE(p.feed(Report({kA}), 4000));
    TEST_ASSERT_EQUAL_STRING("a", p.events[0].textString().c_str());
}

void test_pipeline_two_pipelines_have_their_own_state(void) {
    Pipeline a;
    Pipeline b;
    // Caps Lock on the keyboard of pipeline a
    a.feed(Report({kCapsLock}), 0);
    a.feed(Report({}), 1000);

    TEST_ASSERT_TRUE(a.feed(Report({kA}), 2000));
    TEST_ASSERT_TRUE(b.feed(Report({kA}), 2000));
    TEST_ASSERT_EQUAL_STRING("A", a.events[0].textString().c_str());
    TEST_ASSERT_EQUAL_STRING("a", b.events[0].textString().c_str());
}

void test_pipeline_refuses_bad_reports(void) {
    Pipeline p;
    // A report that is too short
    uint8_t short_report[7] = {};
    TEST_ASSERT_FALSE(p.pipeline.ingestReport(short_report, sizeof(short_report), 0));
    TEST_ASSERT_FALSE(p.pipeline.ingestReport(nullptr, 8, 0));

    // ErrorRollOver: the keyboard cannot report its keys. The state does not change.
    TEST_ASSERT_TRUE(p.feed(Report({kA}), 0));
    TEST_ASSERT_EQUAL(1, p.events.size());
    TEST_ASSERT_FALSE(p.feed(Report({0x01, 0x01, 0x01, 0x01, 0x01, 0x01}), 10));
    TEST_ASSERT_EQUAL(0, p.events.size());

    // The keyboard can report again. The key is still down: no new press
    TEST_ASSERT_TRUE(p.feed(Report({kA}), 20));
    TEST_ASSERT_EQUAL(0, p.events.size());
}

void test_pipeline_modifier_key_makes_no_event(void) {
    Pipeline p;
    // Left Ctrl is in the key array of the report. It makes no event.
    TEST_ASSERT_TRUE(p.feed(Report({kLeftCtrl}, 0x01), 0));
    TEST_ASSERT_EQUAL(0, p.events.size());

    // Ctrl + A is a shortcut. The event goes to the UI, and the key types no character.
    TEST_ASSERT_TRUE(p.feed(Report({kLeftCtrl, kA}, 0x01), 1000));
    TEST_ASSERT_EQUAL(1, p.events.size());
    TEST_ASSERT_EQUAL(static_cast<int>(KeyEvent::Key::A), static_cast<int>(p.events[0].key));
    TEST_ASSERT_TRUE(p.events[0].ctrl);
    TEST_ASSERT_FALSE(p.events[0].isPrintable());

    // The pipeline repeats a shortcut like a letter. The keybinding dispatcher drops the
    // repeat of a shortcut (test_keybinding, test_held_key_repeats_only_text_and_movement).
    TEST_ASSERT_TRUE(p.poll(1000 + KeyRepeater::kDelayUs));
    TEST_ASSERT_TRUE(p.events[0].repeat);
    TEST_ASSERT_TRUE(p.events[0].ctrl);
}

void test_pipeline_without_callback_does_not_fail(void) {
    KeyPipeline pipeline;
    Report report({kA});
    TEST_ASSERT_TRUE(pipeline.ingestReport(report.data, sizeof(report.data), 0));
    pipeline.pollRepeat(KeyRepeater::kDelayUs);
    pipeline.reset();
    TEST_ASSERT_FALSE(pipeline.ingestReport(report.data, 4, 1000));
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_pipeline_reports_press_and_release);
    RUN_TEST(test_pipeline_passes_the_modifiers);
    RUN_TEST(test_pipeline_repeats_a_held_key);
    RUN_TEST(test_pipeline_modifier_changes_the_repeated_text);
    RUN_TEST(test_pipeline_repeats_a_held_arrow_with_its_modifiers);
    RUN_TEST(test_pipeline_reset_forgets_the_keys_and_the_repeat);
    RUN_TEST(test_pipeline_reset_clears_caps_lock);
    RUN_TEST(test_pipeline_two_pipelines_have_their_own_state);
    RUN_TEST(test_pipeline_refuses_bad_reports);
    RUN_TEST(test_pipeline_modifier_key_makes_no_event);
    RUN_TEST(test_pipeline_without_callback_does_not_fail);
    return UNITY_END();
}
