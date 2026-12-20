#pragma once

#include <esp_err.h>
#include <esp_http_client.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>

// AI suggestion style
enum class AIStyle {
    CONTINUE,      // Continue writing
    REWRITE,       // Rewrite/paraphrase
    SUMMARIZE,     // Summarize
    EXPAND,        // Expand/elaborate
    CUSTOM         // The text of the request contains the instruction of the user
};

// Why a request did not succeed
enum class AIError {
    NONE = 0,      // The request succeeded
    DISABLED,      // The user did not enable the AI
    NO_KEY,        // The device has no API key
    OFFLINE,       // The device has no network
    INVALID_ARG,   // The request has an empty text
    NO_MEMORY,     // The device cannot start the request
    AUTH,          // The service does not accept the key (HTTP 401 or HTTP 403)
    RATE_LIMITED,  // The service is busy (HTTP 429)
    HTTP,          // The service returned another HTTP status
    NETWORK,       // The connection failed, timed out, or ended too early
    SERVICE,       // The service reported an error, or it returned no text
    CANCELLED      // The user stopped the request. A callback never reports this code.
};

// Name of an error code, for logs
const char* aiErrorName(AIError error);

// Stream callback. `request_id` is the identifier that the caller gave to the request, and
// `delta` is a part of the text.
using StreamCallback = std::function<void(uint32_t request_id, const char* delta)>;

// Completion callback. `error` is NONE when the request succeeded.
using CompleteCallback = std::function<void(uint32_t request_id, AIError error)>;

// AI assistance. The service sends a request to the OpenAI Responses API and reports the
// text of the answer in parts.
// Three tasks can call this class:
// - the UI task starts and cancels the requests,
// - the task of a request runs the connection and the callbacks of that request,
// - any task can read the state.
// The class guards the data that these tasks share. The API key is stored in NVS, and the
// user enables the service before the device sends text.
class AIAssist {
public:
    // Limits of the length of the API key, in bytes
    static constexpr size_t kMinKeyLength = 20;
    static constexpr size_t kMaxKeyLength = 1000;

    static AIAssist& getInstance();

    // Load the API key and the enabled state. Call one time at the start.
    esp_err_t init();

    // The user enabled the AI. A request also needs a key and a network.
    bool isEnabled() const { return enabled_.load(); }

    // Enable or disable the AI. The device stores the state, so it is the same after a
    // restart. A request that runs continues, but the device does not start a new request.
    esp_err_t setEnabled(bool enabled);

    // Store the API key and enable the AI. The key must have 20 to 1000 bytes.
    esp_err_t setAPIKey(const std::string& key);

    // A copy of the stored API key. The result is empty when the device has no key.
    std::string getAPIKey() const;

    // Start a request. The function returns at once, and it never calls a callback.
    // Each callback runs one time on the task of the request: `stream_cb` for each part of
    // the text, then `complete_cb`. A cancelled request has no more callbacks.
    // The caller selects `request_id`. The callbacks report that identifier, so that the
    // caller can discard the events of an old request.
    // A new request cancels the request that runs.
    //  - ESP_OK: the request started
    //  - ESP_ERR_INVALID_STATE: the AI is off, the device has no key, or it is offline
    //  - ESP_ERR_INVALID_ARG: the text is empty
    //  - ESP_ERR_NO_MEM: the device cannot start the task
    // `out_error` gives the reason when the result is not ESP_OK.
    // The request takes `text`. Give a buffer that nobody else needs with `std::move`, and
    // the request makes no copy of it.
    esp_err_t requestSuggestion(AIStyle style, std::string text, uint32_t request_id,
                                AIError& out_error, StreamCallback stream_cb,
                                CompleteCallback complete_cb);

    // Stop the request that runs. Its callbacks stop, and a new request can start at once.
    // The connection of the old request closes when its next wait ends.
    void cancel();

    // A request runs and its connection is open
    bool isGenerating() const { return active_.load() != nullptr; }

private:
    AIAssist() = default;
    ~AIAssist() = default;

    // The data of one request. The task of the request owns the data until the task ends.
    struct RequestData;

    static void generationTask(void* arg);
    // Connect, read the answer, and report the result. Runs on the task of the request.
    void runRequest(RequestData* req);
    // Read the answer of the service until the stream ends, an error occurs, or the user
    // cancels the request.
    static AIError readStream(RequestData* req, esp_http_client_handle_t client);

    static std::string buildRequest(const std::string& text, AIStyle style);
    static std::string buildSystemPrompt(AIStyle style);

    // Add a part of the stream of the request to its buffer, and process the lines that are
    // complete.
    static void parseSSE(RequestData* req, const char* data, size_t len);
    // Process one line of the stream
    static void handleSSELine(RequestData* req, const std::string& line);

    static AIError errorForStatus(int status);

    bool initialized_ = false;

    std::atomic<bool> enabled_{false};

    // Guards `api_key_`
    mutable std::mutex key_mutex_;
    std::string api_key_;

    // The request that runs, or nullptr
    // Protect the lifetime between taking a request out of the slot and
    // marking it cancelled. The worker may finish at the same time.
    std::mutex request_mutex_;
    std::atomic<RequestData*> active_{nullptr};
};
