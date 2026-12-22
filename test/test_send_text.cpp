// Unit tests for the loop of "Send to Computer": components/scribe_export/send_text.h
// The tests give a fake for the device that types. The fake has the table of a US keyboard,
// thus each test reads the text again as a computer with the US layout reads it.
// The tests at the end keep the decision for the Export screen after a send
// (components/scribe_export/send_outcome.h).

#include <unity.h>
#include "send_text.h"
#include "send_outcome.h"

#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

void setUp(void) {}
void tearDown(void) {}

namespace {

constexpr uint8_t kLeftShift = 0x02;

// One key report that the fake received
struct Key {
    uint8_t keycode;
    uint8_t modifiers;
};

// The fake of the device. It keeps the keys that went out.
struct FakeSink : SendSink {
    // A stop request after this number of keys went out. -1: no stop request.
    int stop_after_keys = -1;
    // The call number of the one key that does not go out, and its error. -1: each key goes out.
    int fail_at_call = -1;
    SendError failure = SendError::UsbError;

    std::vector<Key> keys;
    int typed = 0;                          // The keys that went out
    int calls = 0;                          // The calls of `typeKey()`
    mutable int stop_checks = 0;            // The calls of `stopped()`
    std::vector<std::pair<size_t, size_t>> reports;  // The calls of `progress()`

    SendError typeKey(uint8_t keycode, uint8_t modifiers) override {
        // The device also sees a stop request between two keys of one character.
        if (stop_after_keys >= 0 && typed >= stop_after_keys) {
            return SendError::Stopped;
        }
        if (calls++ == fail_at_call) {
            return failure;
        }
        ++typed;
        keys.push_back(Key{keycode, modifiers});
        return SendError::None;
    }

    bool stopped() const override {
        ++stop_checks;
        return stop_after_keys >= 0 && typed >= stop_after_keys;
    }

    void progress(size_t sent, size_t total) override { reports.emplace_back(sent, total); }
};

// The table of a US keyboard: a USB HID usage, its character, and its character with Shift.
// The source is the "HID Usage Tables", Keyboard / Keypad page (0x07). The table is of the
// test only: the code of the device has its own table.
struct Usage {
    uint8_t keycode;
    const char* plain;
    const char* shifted;
};

const Usage kUsKeyboard[] = {
    {0x1E, "1", "!"}, {0x1F, "2", "@"}, {0x20, "3", "#"}, {0x21, "4", "$"}, {0x22, "5", "%"},
    {0x23, "6", "^"}, {0x24, "7", "&"}, {0x25, "8", "*"}, {0x26, "9", "("}, {0x27, "0", ")"},
    {0x28, "\n", "\n"}, {0x2B, "\t", "\t"}, {0x2C, " ", " "}, {0x2D, "-", "_"}, {0x2E, "=", "+"},
    {0x2F, "[", "{"}, {0x30, "]", "}"}, {0x31, "\\", "|"}, {0x33, ";", ":"}, {0x34, "'", "\""},
    {0x35, "`", "~"}, {0x36, ",", "<"}, {0x37, ".", ">"}, {0x38, "/", "?"},
};

// The text that a computer with the US layout reads from the keys. A key report with an
// unknown usage, or with a modifier other than Shift, gives a marker in the text. Thus the
// comparison with the expected text fails when the device sends a wrong key report.
std::string usLayoutText(const std::vector<Key>& keys) {
    std::string out;
    char marker[32];
    for (const Key& key : keys) {
        if (key.modifiers & ~kLeftShift) {
            std::snprintf(marker, sizeof marker, "[[modifiers %02X]]", key.modifiers);
            out += marker;
            continue;
        }
        const bool shift = (key.modifiers & kLeftShift) != 0;
        if (key.keycode >= 0x04 && key.keycode <= 0x1D) {
            const char letter = static_cast<char>('a' + (key.keycode - 0x04));
            out.push_back(shift ? static_cast<char>(letter - 'a' + 'A') : letter);
            continue;
        }
        bool found = false;
        for (const Usage& usage : kUsKeyboard) {
            if (usage.keycode == key.keycode) {
                out.append(shift ? usage.shifted : usage.plain);
                found = true;
                break;
            }
        }
        if (!found) {
            std::snprintf(marker, sizeof marker, "[[usage %02X]]", key.keycode);
            out += marker;
        }
    }
    return out;
}

// Each printable ASCII character, from the space to the tilde.
std::string printableAscii() {
    std::string text;
    for (int c = 0x20; c <= 0x7E; ++c) {
        text.push_back(static_cast<char>(c));
    }
    return text;
}

// Runs a send and compares the complete result with the expected values.
void expectSend(const std::string& text, const std::string& typed, size_t unsupported) {
    FakeSink sink;
    SendResult result;
    TEST_ASSERT_EQUAL(static_cast<int>(SendError::None),
                      static_cast<int>(sendText(text, result, sink)));
    TEST_ASSERT_TRUE(result.complete);
    TEST_ASSERT_EQUAL(static_cast<int>(SendError::None), static_cast<int>(result.error));
    TEST_ASSERT_EQUAL(unsupported, result.unsupported);
    TEST_ASSERT_EQUAL(result.total, result.sent);
    TEST_ASSERT_EQUAL_STRING(typed.c_str(), usLayoutText(sink.keys).c_str());
}

}  // namespace

// ============================================================================
// The characters and the keys
// ============================================================================

// A computer with the US layout reads each printable ASCII character again.
void test_the_us_layout_reads_the_printable_ascii_again(void) {
    const std::string text = printableAscii();
    FakeSink sink;
    SendResult result;
    TEST_ASSERT_EQUAL(static_cast<int>(SendError::None),
                      static_cast<int>(sendText(text, result, sink)));
    TEST_ASSERT_TRUE(result.complete);
    TEST_ASSERT_EQUAL(0, result.unsupported);
    TEST_ASSERT_EQUAL(text.size(), result.sent);
    TEST_ASSERT_EQUAL(text.size(), result.total);
    TEST_ASSERT_EQUAL(text.size(), sink.keys.size());
    TEST_ASSERT_TRUE(usLayoutText(sink.keys) == text);
}

// The characters of ASCII that have no key are the control characters and Delete. A byte that
// is not ASCII has no key: the device types ASCII only.
void test_the_control_characters_have_no_key(void) {
    for (int c = 0; c < 0x20; ++c) {
        if (c == '\n' || c == '\t' || c == '\r') continue;
        TEST_ASSERT_EQUAL_HEX8(0, asciiToHid(static_cast<unsigned char>(c)).keycode);
    }
    TEST_ASSERT_EQUAL_HEX8(0, asciiToHid(0x7F).keycode);
    TEST_ASSERT_EQUAL_HEX8(0, asciiToHid(0x80).keycode);
    TEST_ASSERT_EQUAL_HEX8(0, asciiToHid(0xC6).keycode);
    TEST_ASSERT_EQUAL_HEX8(0, asciiToHid(0xFF).keycode);
}

// The key of a letter with Shift has no other modifier, and the key of a digit with Shift is
// the same key as the digit.
void test_the_modifiers_of_the_keys(void) {
    const HidKey a = asciiToHid('a');
    TEST_ASSERT_EQUAL_HEX8(0x04, a.keycode);
    TEST_ASSERT_EQUAL_HEX8(0x00, a.modifiers);
    const HidKey upper = asciiToHid('A');
    TEST_ASSERT_EQUAL_HEX8(0x04, upper.keycode);
    TEST_ASSERT_EQUAL_HEX8(0x02, upper.modifiers);
    TEST_ASSERT_EQUAL_HEX8(0x1E, asciiToHid('1').keycode);
    TEST_ASSERT_EQUAL_HEX8(0x1E, asciiToHid('!').keycode);
    TEST_ASSERT_EQUAL_HEX8(0x02, asciiToHid('!').modifiers);
    // The space needs no Shift.
    TEST_ASSERT_EQUAL_HEX8(0, asciiToHid(' ').modifiers);
    // Tab and Enter need no Shift.
    TEST_ASSERT_EQUAL_HEX8(0x2B, asciiToHid('\t').keycode);
    TEST_ASSERT_EQUAL_HEX8(0, asciiToHid('\t').modifiers);
    TEST_ASSERT_EQUAL_HEX8(0x28, asciiToHid('\n').keycode);
    TEST_ASSERT_EQUAL_HEX8(0, asciiToHid('\n').modifiers);
}

// A replacement gives at most three ASCII characters, and each has a key. A character without
// a replacement gives none, and it leaves the buffer alone.
void test_a_replacement_has_at_most_three_characters(void) {
    const uint32_t replaced[] = {
        0x00A0, 0x2007, 0x202F, 0x2018, 0x2019, 0x201B, 0x2032, 0x201C, 0x201D, 0x201F, 0x2033,
        0x00AB, 0x00BB, 0x2010, 0x2011, 0x2012, 0x2013, 0x2014, 0x2015, 0x2212, 0x2026, 0x2022,
        0x2039, 0x203A, 0x00C6, 0x00E6, 0x0152, 0x0153,
    };
    for (const uint32_t cp : replaced) {
        char out[4] = {};
        const size_t count = asciiForCodePoint(cp, out);
        TEST_ASSERT_TRUE_MESSAGE(count >= 1 && count <= 3, "A replacement has 1 to 3 characters");
        TEST_ASSERT_EQUAL_HEX8(0, out[count]);
        for (size_t i = 0; i < count; ++i) {
            TEST_ASSERT_NOT_EQUAL_HEX8(0, asciiToHid(static_cast<unsigned char>(out[i])).keycode);
        }
    }
    const uint32_t kept[] = {'a', '\n', 0x00E9, 0x00DF, 0x03A9, 0x4E2D, 0x1F642, 0x2020};
    for (const uint32_t cp : kept) {
        char out[4] = {'#', '#', '#', '#'};
        TEST_ASSERT_EQUAL_MESSAGE(0, asciiForCodePoint(cp, out), "The character has no replacement");
        TEST_ASSERT_EQUAL_HEX8(0x23, out[0]);
        TEST_ASSERT_EQUAL_HEX8(0x23, out[3]);
    }
}

// ============================================================================
// A document
// ============================================================================

// A Windows line break is one Enter. A line break alone is also one Enter.
void test_each_kind_of_line_break_types_one_enter(void) {
    const std::string text = "a\r\nb\nc\rd\r\n";
    FakeSink sink;
    SendResult result;
    TEST_ASSERT_EQUAL(static_cast<int>(SendError::None),
                      static_cast<int>(sendText(text, result, sink)));
    // The two characters of a Windows line break count as two.
    TEST_ASSERT_EQUAL(text.size(), result.sent);
    TEST_ASSERT_EQUAL(text.size(), result.total);
    TEST_ASSERT_EQUAL(text.size() - 2, sink.keys.size());
    TEST_ASSERT_TRUE(usLayoutText(sink.keys) == "a\nb\nc\nd\n");
}

// A Windows line break at the end of the text is one Enter.
void test_a_windows_line_break_at_the_end_types_one_enter(void) {
    expectSend("ab\r\n", "ab\n", 0);
    expectSend("\r\n", "\n", 0);
}

// The characters that a document can have from other sources become ASCII.
void test_characters_from_other_sources_become_ascii(void) {
    const std::string text =
        "\xE2\x80\x9CQuoted\xE2\x80\x9D \xE2\x80\x98one\xE2\x80\x99 \xE2\x80\x93 \xE2\x80\x94 "
        "\xE2\x80\xA6 \xE2\x80\xA2 \xC2\xAB"
        "angle\xC2\xBB \xE2\x80\xB9single\xE2\x80\xBA \xC3\x86ther \xC3\xA6ther \xC5\x92uvre "
        "c\xC5\x93ur a\xC2\xA0"
        "b \xE2\x80\x87"
        "c \xE2\x80\xAF"
        "d";
    // The angle quotation marks with two characters become a double quote. The ones with one
    // character become < and >.
    const std::string ascii = "\"Quoted\" 'one' - - ... * \"angle\" <single> AEther aether "
                              "OEuvre coeur a b  c  d";
    expectSend(text, ascii, 0);
}

// A character without a key is not typed, and the result counts it. The send goes on with the
// next character.
void test_characters_without_a_key_are_counted_and_not_typed(void) {
    const std::string text = "a\xE4\xB8\xAD" "b\xF0\x9F\x99\x82" "c\x01" "d\x7F" "e\xC3\xA9" "f";
    expectSend(text, "abcdef", 5);
}

// A text of letters only: each letter is one key report, and a capital letter has Shift.
void test_a_text_types_one_key_report_for_each_letter(void) {
    FakeSink sink;
    SendResult result;
    sendText("Hi there", result, sink);
    TEST_ASSERT_EQUAL(8, sink.keys.size());
    TEST_ASSERT_EQUAL_HEX8(kLeftShift, sink.keys[0].modifiers);
    TEST_ASSERT_EQUAL_HEX8(0, sink.keys[1].modifiers);
    TEST_ASSERT_TRUE(usLayoutText(sink.keys) == "Hi there");
}

// A broken sequence is a character without a key. The device does not type a replacement for
// its byte, although the byte value alone is the code point of a character with a replacement.
void test_a_broken_sequence_is_a_character_without_a_key(void) {
    // 0xC6 and 0xE6 start a sequence of two bytes. 0xA0, 0xAB and 0xBB are continuation bytes.
    expectSend("a\xC6" "b\xE6" "c\xA0" "d\xAB" "e\xBB" "f", "abcdef", 5);
}

// A sequence without its last bytes is also a broken sequence.
void test_a_sequence_without_its_last_bytes_has_no_key(void) {
    // "e" with its accent, then the first two bytes of a left double quotation mark
    expectSend("ab\xC3\xA9\xE2\x80", "ab", 3);
    // A character of three bytes, then the first three bytes of a character of four bytes
    expectSend("\xE4\xB8\xAD\xF0\x9F\x99", "", 4);
}

// The count of the characters is the count of the code points.
void test_the_count_of_the_characters(void) {
    TEST_ASSERT_EQUAL(0, countSendCharacters(""));
    TEST_ASSERT_EQUAL(3, countSendCharacters("a\r\n"));
    TEST_ASSERT_EQUAL(5, countSendCharacters("a\r\nb\xE4\xB8\xAD"));
}

// An empty document is a complete send without keys.
void test_an_empty_document_is_complete(void) {
    FakeSink sink;
    SendResult result;
    sendText("", result, sink);
    TEST_ASSERT_TRUE(result.complete);
    TEST_ASSERT_EQUAL(static_cast<int>(SendError::None), static_cast<int>(result.error));
    TEST_ASSERT_EQUAL(0, result.total);
    TEST_ASSERT_EQUAL(0, result.sent);
    TEST_ASSERT_EQUAL(0, result.unsupported);
    TEST_ASSERT_TRUE(sink.keys.empty());
    TEST_ASSERT_TRUE(sink.reports.empty());
    TEST_ASSERT_EQUAL(0, sink.stop_checks);
}

// ============================================================================
// A stop and a failure
// ============================================================================

// The user stops the send. The characters before the stop are on the computer, and the result
// counts them.
void test_a_stop_ends_the_send(void) {
    FakeSink sink;
    sink.stop_after_keys = 3;
    SendResult result;
    TEST_ASSERT_EQUAL(static_cast<int>(SendError::Stopped),
                      static_cast<int>(sendText("abcdef", result, sink)));
    TEST_ASSERT_FALSE(result.complete);
    TEST_ASSERT_EQUAL(static_cast<int>(SendError::Stopped), static_cast<int>(result.error));
    TEST_ASSERT_EQUAL(3, result.sent);
    TEST_ASSERT_EQUAL(6, result.total);
    TEST_ASSERT_EQUAL(0, result.unsupported);
    TEST_ASSERT_TRUE(usLayoutText(sink.keys) == "abc");
    // The loop asked the sink before each character. The fourth answer was "stopped".
    TEST_ASSERT_EQUAL(4, sink.stop_checks);
    // The last report of the progress is after the third character.
    TEST_ASSERT_EQUAL(3, sink.reports.size());
    TEST_ASSERT_EQUAL(3, sink.reports.back().first);
}

// A stop request before the first character types nothing. The result is complete for the
// characters that the device handled before: none.
void test_a_stop_before_the_first_character_types_nothing(void) {
    FakeSink sink;
    sink.stop_after_keys = 0;
    SendResult result;
    TEST_ASSERT_EQUAL(static_cast<int>(SendError::Stopped),
                      static_cast<int>(sendText("abc", result, sink)));
    TEST_ASSERT_FALSE(result.complete);
    TEST_ASSERT_EQUAL(0, result.sent);
    TEST_ASSERT_EQUAL(3, result.total);
    TEST_ASSERT_TRUE(sink.keys.empty());
    TEST_ASSERT_TRUE(sink.reports.empty());
}

// A stop request between two keys of one replacement ends the send there. A part of the
// replacement is on the computer, and the result counts the character.
void test_a_stop_inside_a_replacement_types_a_part_of_it(void) {
    FakeSink sink;
    sink.stop_after_keys = 2;
    SendResult result;
    sendText("\xE2\x80\xA6x", result, sink);  // "...x"
    TEST_ASSERT_EQUAL(static_cast<int>(SendError::Stopped), static_cast<int>(result.error));
    TEST_ASSERT_EQUAL(1, result.sent);
    TEST_ASSERT_TRUE(usLayoutText(sink.keys) == "..");
}

// The computer stops taking the key reports, or it disconnects. The send ends with that error.
void test_a_key_that_does_not_go_out_ends_the_send(void) {
    for (const SendError error : {SendError::NoHost, SendError::UsbError}) {
        FakeSink sink;
        sink.fail_at_call = 2;
        sink.failure = error;
        SendResult result;
        TEST_ASSERT_EQUAL(static_cast<int>(error),
                          static_cast<int>(sendText("abcdef", result, sink)));
        TEST_ASSERT_FALSE(result.complete);
        TEST_ASSERT_EQUAL(static_cast<int>(error), static_cast<int>(result.error));
        // The character of the key that did not go out counts as handled.
        TEST_ASSERT_EQUAL(3, result.sent);
        TEST_ASSERT_EQUAL(6, result.total);
        TEST_ASSERT_TRUE(usLayoutText(sink.keys) == "ab");
    }
}

// The user stops the send after the first character, and the second key of the fake does not
// go out. The loop asks about the stop before each character, thus it does not try the second
// key, and the result reports the stop.
void test_the_stop_check_comes_before_each_character(void) {
    FakeSink sink;
    sink.stop_after_keys = 1;
    sink.fail_at_call = 1;
    sink.failure = SendError::NoHost;
    SendResult result;
    TEST_ASSERT_EQUAL(static_cast<int>(SendError::Stopped),
                      static_cast<int>(sendText("abc", result, sink)));
    TEST_ASSERT_EQUAL(static_cast<int>(SendError::Stopped), static_cast<int>(result.error));
    TEST_ASSERT_EQUAL(1, result.sent);
    TEST_ASSERT_EQUAL(2, sink.stop_checks);
    TEST_ASSERT_TRUE(usLayoutText(sink.keys) == "a");
}

// The second key of a replacement does not go out. The send ends there: the device does not
// type the rest of the replacement.
void test_a_failed_key_inside_a_replacement_ends_the_send(void) {
    FakeSink sink;
    sink.fail_at_call = 1;
    sink.failure = SendError::UsbError;
    SendResult result;
    sendText("\xE2\x80\xA6x", result, sink);  // "...x"
    TEST_ASSERT_EQUAL(static_cast<int>(SendError::UsbError), static_cast<int>(result.error));
    TEST_ASSERT_FALSE(result.complete);
    // The character of the failed key counts as handled.
    TEST_ASSERT_EQUAL(1, result.sent);
    TEST_ASSERT_EQUAL(2, result.total);
    // The device did not try the third key.
    TEST_ASSERT_EQUAL(2, sink.calls);
    TEST_ASSERT_EQUAL_STRING(".", usLayoutText(sink.keys).c_str());
}

// ============================================================================
// The progress
// ============================================================================

// The loop reports the progress after each character. The first part of a Windows line break
// has no report: the Enter comes with the second part.
void test_the_progress_comes_after_each_character(void) {
    FakeSink sink;
    SendResult result;
    sendText("ab\r\ncd", result, sink);
    TEST_ASSERT_EQUAL(5, sink.reports.size());
    const size_t expected[][2] = {{1, 6}, {2, 6}, {4, 6}, {5, 6}, {6, 6}};
    for (size_t i = 0; i < sink.reports.size(); ++i) {
        TEST_ASSERT_EQUAL(expected[i][0], sink.reports[i].first);
        TEST_ASSERT_EQUAL(expected[i][1], sink.reports[i].second);
    }
}

// A character without a key also has a report: the count of the characters goes on.
void test_the_progress_counts_a_character_without_a_key(void) {
    FakeSink sink;
    SendResult result;
    sendText("a\xE4\xB8\xAD" "b", result, sink);
    TEST_ASSERT_EQUAL(3, sink.reports.size());
    TEST_ASSERT_EQUAL(2, sink.reports[1].first);
    TEST_ASSERT_EQUAL(3, sink.reports[2].first);
    TEST_ASSERT_EQUAL(3, sink.reports[2].second);
}

// The result starts clean: a second use of the same result has no number of the first send.
void test_the_result_starts_clean(void) {
    FakeSink sink;
    SendResult result;
    result.sent = 99;
    result.unsupported = 99;
    result.complete = true;
    result.error = SendError::UsbError;
    sendText("a\xE4\xB8\xAD", result, sink);
    TEST_ASSERT_EQUAL(2, result.total);
    TEST_ASSERT_EQUAL(2, result.sent);
    TEST_ASSERT_EQUAL(1, result.unsupported);
    TEST_ASSERT_EQUAL(static_cast<int>(SendError::None), static_cast<int>(result.error));
    TEST_ASSERT_TRUE(result.complete);
}

// ---- What the Export screen shows after a send ---------------------------------------------

// The rules are the rules of `UIApp::handleSendResult()` before the decision moved into
// `decideSendEnd()`. The function has no screen: each test gives the two values that the
// screen kept (`active` and the result) and reads the decision.

void expectDecision(SendEnding screen, SendMessage message, const SendEndDecision& decision) {
    TEST_ASSERT_EQUAL(static_cast<int>(screen), static_cast<int>(decision.screen));
    TEST_ASSERT_EQUAL(static_cast<int>(message), static_cast<int>(decision.message));
}

void test_a_complete_send_shows_the_end_of_the_send(void) {
    SendResult result;
    result.complete = true;
    result.sent = 5;
    result.total = 5;
    expectDecision(SendEnding::Done, SendMessage::None, decideSendEnd(true, result));
}

void test_a_complete_send_with_a_character_without_a_key_shows_the_count(void) {
    // A USB keyboard has no key for "ae" as one character or for an emoji.
    SendResult result;
    result.complete = true;
    result.sent = 9;
    result.total = 10;
    result.unsupported = 1;
    expectDecision(SendEnding::DonePartly, SendMessage::DonePartly, decideSendEnd(true, result));
}

void test_a_send_that_the_user_stopped_opens_the_list_and_reports_the_count(void) {
    // The user pressed Esc or **Stop**. The list is open already, and the sender ends the send.
    SendResult result;
    result.error = SendError::Stopped;
    result.sent = 3;
    result.total = 10;
    expectDecision(SendEnding::ShowList, SendMessage::Stopped, decideSendEnd(true, result));
}

void test_the_end_of_a_send_that_the_user_stopped_on_the_screen_is_only_a_toast(void) {
    // Esc on the Export screen stops the sender and opens the list. The result of the send
    // comes later: the screen is open, and the toast still says how many characters went out.
    SendResult result;
    result.error = SendError::Stopped;
    result.sent = 3;
    result.total = 10;
    expectDecision(SendEnding::Ignore, SendMessage::Stopped, decideSendEnd(false, result));
}

void test_another_result_of_a_send_that_is_not_active_changes_nothing(void) {
    // The result of a send can come after Esc, also when the sender did not see the stop.
    for (int error = 0; error <= static_cast<int>(SendError::UsbError); ++error) {
        if (error == static_cast<int>(SendError::Stopped)) {
            continue;
        }
        for (int complete = 0; complete < 2; ++complete) {
            SendResult result;
            result.error = static_cast<SendError>(error);
            result.complete = complete != 0;
            result.unsupported = 2;
            expectDecision(SendEnding::Ignore, SendMessage::None, decideSendEnd(false, result));
        }
    }
}

void test_the_stop_of_the_user_comes_before_the_result(void) {
    // The user stopped the send when the last character went out. The screen says that the
    // user stopped the send, and the list is open.
    SendResult result;
    result.error = SendError::Stopped;
    result.complete = true;
    expectDecision(SendEnding::ShowList, SendMessage::Stopped, decideSendEnd(true, result));
}

void test_a_send_without_a_host_shows_that_the_computer_set_no_device_up(void) {
    SendResult result;
    result.error = SendError::NoHost;
    expectDecision(SendEnding::Ended, SendMessage::NoHost, decideSendEnd(true, result));
}

void test_a_send_that_the_usb_ends_shows_a_failure(void) {
    SendResult result;
    result.error = SendError::UsbError;
    result.sent = 4;
    result.total = 10;
    expectDecision(SendEnding::Ended, SendMessage::Failed, decideSendEnd(true, result));

    // A result without an error and without the end is not a success.
    result.error = SendError::None;
    expectDecision(SendEnding::Ended, SendMessage::Failed, decideSendEnd(true, result));
}

void test_the_percent_is_a_whole_number_from_0_to_100(void) {
    TEST_ASSERT_EQUAL(0, sendPercent(0, 0));
    TEST_ASSERT_EQUAL(0, sendPercent(0, 10));
    TEST_ASSERT_EQUAL(75, sendPercent(3, 4));
    TEST_ASSERT_EQUAL(33, sendPercent(1, 3));
    TEST_ASSERT_EQUAL(100, sendPercent(10, 10));
}

// Overlong UTF-8 sequences, surrogates, and out-of-range code points are broken bytes and
// must never be typed as ASCII or replacements.
void test_overlong_and_surrogate_utf8_are_not_typed(void) {
    // \xC0\xAF (overlong '/'), \xC1\x81 (overlong 'A'), \xE0\x82\xA0 (overlong U+00A0),
    // \xED\xA0\x80 (U+D800 surrogate), \xF4\x90\x80\x80 (U+110000)
    const std::string bad = "\xC0\xAF\xC1\x81\xE0\x82\xA0\xED\xA0\x80\xF4\x90\x80\x80";
    FakeSink sink;
    SendResult result;
    TEST_ASSERT_EQUAL(static_cast<int>(SendError::None),
                      static_cast<int>(sendText(bad, result, sink)));
    TEST_ASSERT_TRUE(sink.keys.empty());
    TEST_ASSERT_EQUAL(bad.size(), result.total);
    TEST_ASSERT_EQUAL(bad.size(), result.unsupported);
}

static std::string decodeWithLayout(const std::vector<Key>& keys, KeyboardLayout layout) {
    setKeyboardLayout(layout);
    KeyTextMapper mapper;
    std::string out;
    for (const Key& key : keys) {
        if (key.keycode == 0x28 && key.modifiers == 0) {
            out.push_back('\n');
            continue;
        }
        if (key.keycode == 0x2B && key.modifiers == 0) {
            out.push_back('\t');
            continue;
        }
        const KeyEvent ev = mapper.makeEvent(key.keycode, true, key.modifiers);
        out.append(ev.textString());
    }
    setKeyboardLayout(KeyboardLayout::US);
    return out;
}

void test_send_text_supports_all_five_keyboard_layouts(void) {
    struct Case {
        KeyboardLayout layout;
        const char* text;
    };
    const Case cases[] = {
        {KeyboardLayout::US, "Hello, World! 0123456789 @#$%^&*()_+-=[]{}\\|;:'\",.<>/?`~\n\t"},
        {KeyboardLayout::UK, "Price: \xC2\xA3" "10 \"quoted\" @home #tag ~tilde \\slash\n"},
        {KeyboardLayout::DE, "Zw\xC3\xB6lf \xC3\x84rzte \xC3\xBC" "ben Gr\xC3\xBC\xC3\x9F" "e: yz YZ 10\xE2\x82\xAC [a]{b}@c\n"},
        {KeyboardLayout::FR, "Azerty: aq wz mM 0123456789 \xC3\xA9\xC3\xA8\xC3\xA7\xC3\xA0\xC3\xB9 \xE2\x82\xAC\n"},
        {KeyboardLayout::HR, "Pri\xC4\x8D" "a: \xC4\x8D\xC4\x87\xC4\x91\xC5\xA1\xC5\xBE \xC4\x8C\xC4\x86\xC4\x90\xC5\xA0\xC5\xBD yz YZ <>\n"},
    };
    for (const Case& c : cases) {
        FakeSink sink;
        SendResult result;
        TEST_ASSERT_EQUAL(static_cast<int>(SendError::None),
                          static_cast<int>(sendText(c.text, result, sink, c.layout)));
        TEST_ASSERT_TRUE(result.complete);
        TEST_ASSERT_EQUAL(0, result.unsupported);
        TEST_ASSERT_EQUAL_STRING(c.text, decodeWithLayout(sink.keys, c.layout).c_str());
    }
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_the_us_layout_reads_the_printable_ascii_again);
    RUN_TEST(test_the_control_characters_have_no_key);
    RUN_TEST(test_the_modifiers_of_the_keys);
    RUN_TEST(test_a_replacement_has_at_most_three_characters);
    RUN_TEST(test_each_kind_of_line_break_types_one_enter);
    RUN_TEST(test_a_windows_line_break_at_the_end_types_one_enter);
    RUN_TEST(test_characters_from_other_sources_become_ascii);
    RUN_TEST(test_characters_without_a_key_are_counted_and_not_typed);
    RUN_TEST(test_a_text_types_one_key_report_for_each_letter);
    RUN_TEST(test_the_count_of_the_characters);
    RUN_TEST(test_a_broken_sequence_is_a_character_without_a_key);
    RUN_TEST(test_a_sequence_without_its_last_bytes_has_no_key);
    RUN_TEST(test_an_empty_document_is_complete);
    RUN_TEST(test_a_stop_ends_the_send);
    RUN_TEST(test_a_stop_before_the_first_character_types_nothing);
    RUN_TEST(test_a_stop_inside_a_replacement_types_a_part_of_it);
    RUN_TEST(test_a_key_that_does_not_go_out_ends_the_send);
    RUN_TEST(test_the_stop_check_comes_before_each_character);
    RUN_TEST(test_a_failed_key_inside_a_replacement_ends_the_send);
    RUN_TEST(test_the_progress_comes_after_each_character);
    RUN_TEST(test_the_progress_counts_a_character_without_a_key);
    RUN_TEST(test_the_result_starts_clean);
    RUN_TEST(test_a_complete_send_shows_the_end_of_the_send);
    RUN_TEST(test_a_complete_send_with_a_character_without_a_key_shows_the_count);
    RUN_TEST(test_a_send_that_the_user_stopped_opens_the_list_and_reports_the_count);
    RUN_TEST(test_the_end_of_a_send_that_the_user_stopped_on_the_screen_is_only_a_toast);
    RUN_TEST(test_another_result_of_a_send_that_is_not_active_changes_nothing);
    RUN_TEST(test_the_stop_of_the_user_comes_before_the_result);
    RUN_TEST(test_a_send_without_a_host_shows_that_the_computer_set_no_device_up);
    RUN_TEST(test_a_send_that_the_usb_ends_shows_a_failure);
    RUN_TEST(test_the_percent_is_a_whole_number_from_0_to_100);
    RUN_TEST(test_overlong_and_surrogate_utf8_are_not_typed);
    RUN_TEST(test_send_text_supports_all_five_keyboard_layouts);
    return UNITY_END();
}
