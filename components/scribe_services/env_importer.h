#pragma once

#include <cstdint>
#include <string>

struct EnvImportResult {
    // The function could open the file
    bool found = false;
    bool ai_key_set = false;
    bool github_token_set = false;
    int keys_found = 0;
    // Empty when each key of the file is in the secure storage
    std::string error;
};

// Import API keys/tokens from a .env file without modifying the file.
EnvImportResult importEnvFile(const char* path);

// What the device learned from the ".env" file after USB drive mode. The number goes in the
// `param2` of the event `USB_STORAGE_EXITED`.
enum class EnvImportOutcome : uint32_t {
    NotFound = 0,   // The card has no ".env" file
    Imported,       // Each supported key of the file is in the secure storage
    ImportedPartly, // A key is in the storage, and a key is not valid. The file must stay
    Empty,          // The file has no supported key
    NoKeyValid,     // The file has supported keys, and no key is valid
    Error,          // The function could not read the file
};

// The outcome for a result of `importEnvFile`. The function has no I/O: `test_storage_request`
// covers each case.
//
// `importEnvFile()` sets `found` when it could open the file. When the card has no ".env"
// file, `found` and `error` are both empty: the function reports a file that is not there
// and a file that it could not read in the same way, and only `error` tells them apart.
inline EnvImportOutcome envImportOutcomeOf(const EnvImportResult& result) {
    if (result.ai_key_set || result.github_token_set) {
        // `error` is not empty when a key of the file is not in the storage. The user must
        // correct the file, thus the file must stay.
        const bool complete = result.error.empty();
        return complete ? EnvImportOutcome::Imported : EnvImportOutcome::ImportedPartly;
    }
    if (!result.found) {
        // No file of that name on the card (`error` is empty), or a file that the function
        // could not open (the cause is in `error`).
        return result.error.empty() ? EnvImportOutcome::NotFound : EnvImportOutcome::Error;
    }
    if (result.keys_found > 0) {
        return EnvImportOutcome::NoKeyValid;
    }
    if (!result.error.empty()) {
        // The function stopped before it read a line, and it found no key: the file is too
        // large for a ".env" file.
        return EnvImportOutcome::Error;
    }
    return EnvImportOutcome::Empty;
}
