// ABOUTME: Key path of one keyboard without a transport: tracker, layout mapper, and repeat.
// ABOUTME: A boot protocol report goes in, KeyEvent values come out through the callback.
#include "key_pipeline.h"

// Copies a UTF-8 text of 4 bytes at most to a buffer of 5 bytes
static void copyText(char out[5], const char* text) {
    size_t n = 0;
    for (; text && text[n] != '\0' && n < 4; ++n) {
        out[n] = text[n];
    }
    out[n] = '\0';
}

KeyPipeline::KeyPipeline() {
    tracker_.setCallback([this](uint8_t usage, bool pressed, uint8_t modifiers) {
        handleKey(usage, pressed, modifiers);
    });
}

bool KeyPipeline::ingestReport(const uint8_t* report, size_t len, int64_t now_us) {
    now_us_ = now_us;
    if (!tracker_.process(report, len)) {
        return false;
    }
    // A modifier that the user presses during a repeat changes the repeated character.
    if (repeater_.activeUsage() != 0) {
        repeat_modifiers_ = report[0];
    }
    return true;
}

void KeyPipeline::handleKey(uint8_t usage, bool pressed, uint8_t modifiers) {
    if (pressed) {
        mapper_.onKeyPress(usage);
    }
    const KeyEvent event = mapper_.makeEvent(usage, pressed, modifiers);
    if (event.key == KeyEvent::Key::UNKNOWN) {
        // Modifier keys and unknown keys do not go to the UI.
        return;
    }

    repeater_.onKey(pressed, usage, keyAutoRepeats(event.key), now_us_);
    if (pressed && repeater_.activeUsage() == usage) {
        repeat_usage_ = usage;
        repeat_press_modifiers_ = modifiers;
        repeat_modifiers_ = modifiers;
        copyText(repeat_text_, event.text);
    }

    if (callback_) {
        callback_(event);
    }
}

void KeyPipeline::pollRepeat(int64_t now_us) {
    if (!repeater_.poll(now_us)) {
        return;
    }
    KeyEvent event = mapper_.makeRepeatEvent(repeat_usage_, repeat_modifiers_);
    if (repeat_modifiers_ == repeat_press_modifiers_) {
        // The modifiers did not change. The repeat types the same text as the press. Thus
        // a composed character (for example "\xC3\xA9") repeats correctly.
        copyText(event.text, repeat_text_);
    }
    if (callback_) {
        callback_(event);
    }
}

void KeyPipeline::reset() {
    tracker_.reset();
    mapper_.reset();
    repeater_.reset();
    repeat_usage_ = 0;
}
