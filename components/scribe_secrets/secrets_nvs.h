#pragma once

#include <esp_err.h>

#include <atomic>
#include <string>

// Secrets and states that must survive a restart. The device stores them in NVS
// (Non-Volatile Storage), so they are not on the card that a computer can read.
// The functions are safe to call from more than one task.
class SecretsNVS {
public:
    static SecretsNVS& getInstance();

    // Open the storage. Call one time at the start. The other functions call it also.
    esp_err_t init();

    // Store GitHub token for backup
    esp_err_t setGitHubToken(const std::string& token);

    // The stored GitHub token. The result is empty when the device has no token.
    std::string getGitHubToken() const;
    void clearGitHubToken();

    // Store OpenAI API key for AI features
    esp_err_t setOpenAIKey(const std::string& key);

    // The stored OpenAI API key. The result is empty when the device has no key.
    std::string getOpenAIKey() const;
    void clearOpenAIKey();

    // The user enabled the AI. The device stores the state, so it is the same after a
    // restart. The result is false when the device has no stored state.
    esp_err_t setAIEnabled(bool enabled);
    bool getAIEnabled() const;

    // Wipe all secrets
    esp_err_t wipeAll();

private:
    SecretsNVS() = default;
    ~SecretsNVS() = default;

    std::atomic<bool> initialized_{false};
};
