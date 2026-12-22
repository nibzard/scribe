#pragma once

#include "../scribe_input/keymap.h"
#include <cstddef>
#include <cstdint>
#include <string>

// Why a send did not type the full text
enum class SendError {
    None,     // The device typed the text
    Stopped,  // The user stopped the send
    NoHost,   // The computer did not set up the device in time, or it disconnected the device
    UsbError  // The computer stopped taking the key reports
};

// The outcome of one send
struct SendResult {
    bool complete = false;
    SendError error = SendError::None;
    size_t sent = 0;         // characters that the device handled before the send ended
    size_t total = 0;        // characters in the text
    size_t unsupported = 0;  // characters without a key on a USB keyboard; the device did not type them
};

// The loop of a send gets three things from the device that types. `SendToComputer` gives
// them through USB. The tests give a fake.
class SendSink {
public:
    virtual ~SendSink() = default;

    // Type one key: press it in one report and release it in the next report. The result is
    // SendError::None when the key went out.
    virtual SendError typeKey(uint8_t keycode, uint8_t modifiers) = 0;
    // True when the user stopped this send
    virtual bool stopped() const = 0;
    // The send loop calls the function after each character.
    virtual void progress(size_t sent, size_t total) = 0;
};

// One USB HID (Human Interface Device) usage with its modifiers
struct HidKey {
    uint8_t keycode = 0;  // 0 when the keyboard has no key
    uint8_t modifiers = 0;
};

// The key for an ASCII character on a USB keyboard with the US layout. The result has no key
// (a keycode of 0) for a control character and for a byte that is not ASCII.
HidKey asciiToHid(unsigned char c);

// The key for a Unicode code point on a USB keyboard with `layout` (normal, Shift, or AltGr).
// Returns keycode 0 when `layout` has no direct key for `cp`.
HidKey codePointToHid(uint32_t cp, KeyboardLayout layout = KeyboardLayout::US);

// Characters that a document can have from other sources, with the ASCII text that the device
// types instead. The result has at most three characters. The return value is the length of the
// text, or 0 when there is no replacement.
size_t asciiForCodePoint(uint32_t cp, char out[4]);

// The number of characters in the text. A Windows line break has two characters.
size_t countSendCharacters(const std::string& text);

// Type the text of a document, character by character, and fill `result`.
//
// The device sends a USB HID usage for each character using `layout`. Characters with a direct
// key on `layout` (including layout-native accented letters) are typed directly; other
// characters in `asciiForCodePoint` fall back to ASCII typed through `layout`. A character with
// no key is not typed; `result.unsupported` counts these characters. A Windows line break is
// one Enter. A byte of a broken UTF-8 sequence is a character without a key.
//
// The function asks the sink before each character whether the user stopped the send. A key
// that does not go out ends the send. The function returns the error of `result`.
SendError sendText(const std::string& text, SendResult& result, SendSink& sink,
                   KeyboardLayout layout = KeyboardLayout::US);
