#pragma once

// The requests that the UI task puts in the queue of the storage task, and the numbers that
// the storage task sends back in the events of the results. The UI task and the storage task
// agree on these definitions. `test_storage_request` keeps them.

#include "editor_core.h"

#include <cstdint>
#include <memory>
#include <string>

enum class StorageRequestType : uint8_t {
    Save,
    Export,
    ExportLogs,
    FlushLibrary,
    Mount,
    Format,
    VerifyCard,
    UsbEnter,
    UsbExit,
    // Remove the ".env" file from the card. The user agreed in the dialog
    DeleteEnvFile,
    // The user decided about the recovered text of a save that did not end. The manuscript
    // goes to the snapshots folder, then the recovered text takes its place (Restore), or the
    // recovered text goes to the snapshots folder (Discard). `project_id` names the project.
    RestoreRecovered,
    DiscardRecovered,
    PowerOff
};

// A request for the storage task. The UI task makes the request and puts it in the queue.
struct StorageRequest {
    StorageRequestType type = StorageRequestType::Save;

    // Save: the text to write
    EditorSnapshot snapshot;
    std::shared_ptr<const std::string> recovery_preview;
    // Save: Ctrl+S, or a save before a command. The user sees the result.
    bool user_requested = false;
    // Save: the document of the UI task at the time of the request
    uint32_t generation = 0;

    // Export: the document and file extension. Resolve the project folder at dispatch.
    // ExportLogs: the report.
    std::string text;
    std::string extension;

    // PowerOff: the position of the cursor goes to the session file
    std::string project_id;
    size_t cursor_pos = 0;
};

// Make a request of `type`. The other fields have their default values. The result is false
// when the device has no memory for the request.
bool makeRequest(StorageRequestType type, StorageRequest*& out);

// ---- The results ----------------------------------------------------------------------------
//
// The storage task puts each result in the `int_param` of an event (`app_event.h`).

// STORAGE_SAVE_DONE. Bit 0 is 1 when the text is on the card. Bit 1 is 1 when the user asked
// for the save. `param2` is the generation of the document, and `u64_param` is the revision of
// the text that the save wrote.
constexpr int saveDoneParam(bool success, bool user_requested) {
    return (success ? 1 : 0) | (user_requested ? 2 : 0);
}
constexpr bool saveDoneSucceeded(int param) {
    return (param & 1) != 0;
}
constexpr bool saveDoneUserRequested(int param) {
    return (param & 2) != 0;
}

// STORAGE_FORMAT_STATUS without its text. Bit 0 is 1 when the format ended. Bit 1 is 1 when
// the card is ready.
constexpr int formatStatusParam(bool done, bool success) {
    return (done ? 1 : 0) | (success ? 2 : 0);
}
constexpr bool formatStatusDone(int param) {
    return (param & 1) != 0;
}
constexpr bool formatStatusSucceeded(int param) {
    return (param & 2) != 0;
}

// The other results: 1 when the operation succeeded, and 0 when it failed.
constexpr int successParam(bool success) {
    return success ? 1 : 0;
}
constexpr bool succeeded(int param) {
    return param == 1;
}

// CARD_CHECK_RESULT: the check of the card after a sleep.
enum class CardCheck : int {
    Ok = 0,            // The card answers
    MountedAgain = 1,  // The card did not answer. The storage task started it again
    NoCard = 2         // The firmware cannot use the card
};
constexpr CardCheck cardCheckResult(int param) {
    return param == 1 ? CardCheck::MountedAgain : param == 2 ? CardCheck::NoCard : CardCheck::Ok;
}

// The time without input before the autosave saves the document, in milliseconds. An interval
// of one minute or less is one minute.
constexpr uint32_t autosaveDelayMs(int minutes) {
    return static_cast<uint32_t>(minutes > 0 ? minutes : 1) * 60U * 1000U;
}
