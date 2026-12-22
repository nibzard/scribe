#pragma once

#include "send_text.h"

// What the Export screen does after a "Send to Computer" ended. `UIApp::handleSendResult()`
// makes the decision with `decideSendEnd()` and does the work on the screen. `test_send_text`
// keeps the decision.

// The state of the screen after the decision
enum class SendEnding {
    Ignore,      // The screen changes nothing
    ShowList,    // The list of the export commands is open
    Done,        // The screen shows that the device typed the text
    DonePartly,  // The screen shows how many characters have no key on a USB keyboard
    // The screen shows a message and **Back**. Enter or Esc also goes back to the list.
    Ended,
};

// The message that comes with the decision
enum class SendMessage {
    None,
    Stopped,     // A toast: the user stopped the send. It says how many characters went out
    DonePartly,  // On the screen: the count of the characters without a key
    NoHost,      // On the screen: the computer did not set up the device
    Failed,      // On the screen: the send did not type the text
};

struct SendEndDecision {
    SendEnding screen = SendEnding::Ignore;
    SendMessage message = SendMessage::None;
};

// The decision for the result of the send that the screen shows last.
//
// `active` is true when the Export screen shows that this send runs. The user can stop a send
// with Esc or **Stop**: the list is open then, and `active` is false.
//
// - The user stopped the send: the list opens when the send was active. A toast says how many
//   characters the device typed, also when the user stopped the send on the screen already.
// - Another result of a send that is not active: the user saw the end of it. The screen changes
//   nothing.
// - A complete send: the screen shows the end, with the count of the characters without a key.
// - A send that did not end well: the screen shows the cause.
inline SendEndDecision decideSendEnd(bool active, const SendResult& result) {
    if (result.error == SendError::Stopped) {
        // The user stopped the send with Esc or **Stop**. The list is open already
        return {active ? SendEnding::ShowList : SendEnding::Ignore, SendMessage::Stopped};
    }
    if (!active) {
        // The user stopped this send already. The list is open
        return {};
    }
    if (result.complete) {
        if (result.unsupported > 0) {
            // A USB keyboard has no key for these characters, for example "ae" as one
            // character or an emoji.
            return {SendEnding::DonePartly, SendMessage::DonePartly};
        }
        return {SendEnding::Done, SendMessage::None};
    }
    const SendMessage cause = result.error == SendError::NoHost ? SendMessage::NoHost
                                                                : SendMessage::Failed;
    return {SendEnding::Ended, cause};
}

// The part of the text that the device typed, from 0 to 100. The result is 0 when the text has
// no character.
inline int sendPercent(size_t sent, size_t total) {
    return total > 0 ? static_cast<int>((sent * 100) / total) : 0;
}
