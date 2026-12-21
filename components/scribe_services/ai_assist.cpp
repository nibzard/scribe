#include "ai_assist.h"

#include <cJSON.h>
#include <esp_crt_bundle.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <new>
#include <utility>

#include "../scribe_secrets/secrets_nvs.h"
#include "wifi_manager.h"

static const char* TAG = "SCRIBE_AI";

namespace {

// OpenAI API endpoint
constexpr char kOpenAIApiUrl[] = "https://api.openai.com/v1/responses";
// Model of the OpenAI API
constexpr char kOpenAIModel[] = "gpt-4o-mini";
// Size of the buffers of the HTTP client and of the read buffer, in bytes
constexpr int kHttpBufferSize = 2048;
// Longest wait for one read of the stream, in milliseconds
constexpr int kReadTimeoutMs = 10000;
// Longest wait for new data of the stream, in milliseconds
constexpr int64_t kNoDataLimitMs = 60000;
// Longest part of a line of the stream that does not end, in bytes
constexpr size_t kMaxSseLineBytes = 16 * 1024;
// Stack of the task of a request, in bytes. The TLS handshake needs much stack.
constexpr uint32_t kTaskStackBytes = 12288;
// The task is below the UI task, so that a request does not delay the typing.
constexpr UBaseType_t kTaskPriority = 4;

int64_t nowMs() {
    return esp_timer_get_time() / 1000;
}

// The message of an error event of the service, for the log
std::string serviceErrorMessage(cJSON* root) {
    const cJSON* candidates[] = {
        cJSON_GetObjectItem(root, "message"),
        nullptr,
        nullptr,
    };
    const cJSON* error = cJSON_GetObjectItem(root, "error");
    if (error) {
        candidates[1] = cJSON_GetObjectItem(error, "message");
    }
    const cJSON* response = cJSON_GetObjectItem(root, "response");
    if (response) {
        candidates[2] = cJSON_GetObjectItem(cJSON_GetObjectItem(response, "error"), "message");
    }
    for (const cJSON* item : candidates) {
        if (item && cJSON_IsString(item) && item->valuestring) {
            std::string message(item->valuestring);
            if (message.size() > 200) {
                message.resize(200);
            }
            return message;
        }
    }
    return "";
}

}  // namespace

// The data of one request
struct AIAssist::RequestData {
    uint32_t id = 0;
    std::string text;
    AIStyle style = AIStyle::CUSTOM;
    std::string api_key;
    StreamCallback stream_cb;
    CompleteCallback complete_cb;

    // `cancel()` sets the flag. The task of the request reads it between two waits.
    std::atomic<bool> cancel_flag{false};

    // The task of the request changes the members that follow.
    std::string sse_buffer;
    bool got_text = false;
    bool stream_ended = false;
    bool stream_failed = false;
};

const char* aiErrorName(AIError error) {
    switch (error) {
        case AIError::NONE: return "none";
        case AIError::DISABLED: return "disabled";
        case AIError::NO_KEY: return "no key";
        case AIError::OFFLINE: return "offline";
        case AIError::INVALID_ARG: return "invalid argument";
        case AIError::NO_MEMORY: return "no memory";
        case AIError::AUTH: return "key not accepted";
        case AIError::RATE_LIMITED: return "rate limited";
        case AIError::HTTP: return "HTTP status";
        case AIError::NETWORK: return "network";
        case AIError::SERVICE: return "service error";
        case AIError::CANCELLED: return "cancelled";
    }
    return "unknown";
}

AIAssist& AIAssist::getInstance() {
    static AIAssist instance;
    return instance;
}

esp_err_t AIAssist::init() {
    if (initialized_) {
        return ESP_OK;
    }

    SecretsNVS& secrets = SecretsNVS::getInstance();
    esp_err_t err = secrets.init();
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "The secret storage did not open: %s", esp_err_to_name(err));
        return err;
    }

    bool has_key = false;
    {
        std::lock_guard<std::mutex> lock(key_mutex_);
        api_key_ = secrets.getOpenAIKey();
        has_key = !api_key_.empty();
    }
    // The AI is on only when the user enabled it and the device has a key.
    enabled_ = has_key && secrets.getAIEnabled();

    initialized_ = true;
    ESP_LOGI(TAG, "AI is %s (%s)", enabled_.load() ? "enabled" : "off",
             has_key ? "key stored" : "no key");
    return ESP_OK;
}

esp_err_t AIAssist::setEnabled(bool enabled) {
    SecretsNVS& secrets = SecretsNVS::getInstance();
    esp_err_t err = secrets.init();
    if (err == ESP_OK) {
        err = secrets.setAIEnabled(enabled);
    }
    if (err != ESP_OK) {
        // The state changes now, but it can be different after a restart.
        ESP_LOGW(TAG, "The device cannot store the AI state: %s", esp_err_to_name(err));
    }
    enabled_.store(enabled);
    ESP_LOGI(TAG, "AI is %s", enabled ? "enabled" : "off");
    return err;
}

esp_err_t AIAssist::setAPIKey(const std::string& key) {
    if (key.length() < kMinKeyLength || key.length() > kMaxKeyLength) {
        ESP_LOGW(TAG, "The API key has an invalid length");
        return ESP_ERR_INVALID_ARG;
    }

    SecretsNVS& secrets = SecretsNVS::getInstance();
    esp_err_t err = secrets.init();
    if (err != ESP_OK) {
        return err;
    }
    err = secrets.setOpenAIKey(key);
    if (err != ESP_OK) {
        return err;
    }

    {
        std::lock_guard<std::mutex> lock(key_mutex_);
        api_key_ = key;
    }
    // A key means that the user wants the AI.
    enabled_.store(true);
    if (secrets.setAIEnabled(true) != ESP_OK) {
        ESP_LOGW(TAG, "The device cannot store the AI state. It is on until the restart.");
    }
    ESP_LOGI(TAG, "API key stored (redacted)");
    return ESP_OK;
}

std::string AIAssist::getAPIKey() const {
    std::lock_guard<std::mutex> lock(key_mutex_);
    return api_key_;
}

esp_err_t AIAssist::requestSuggestion(AIStyle style, std::string text, uint32_t request_id,
                                      AIError& out_error, StreamCallback stream_cb,
                                      CompleteCallback complete_cb) {
    out_error = AIError::NONE;
    if (!isEnabled()) {
        out_error = AIError::DISABLED;
        return ESP_ERR_INVALID_STATE;
    }

    std::string key;
    {
        std::lock_guard<std::mutex> lock(key_mutex_);
        key = api_key_;
    }
    if (key.empty()) {
        out_error = AIError::NO_KEY;
        return ESP_ERR_INVALID_STATE;
    }
    if (!WiFiManager::getInstance().isConnected()) {
        out_error = AIError::OFFLINE;
        return ESP_ERR_INVALID_STATE;
    }
    if (text.empty()) {
        out_error = AIError::INVALID_ARG;
        return ESP_ERR_INVALID_ARG;
    }

    RequestData* req = new (std::nothrow) RequestData();
    if (!req) {
        out_error = AIError::NO_MEMORY;
        return ESP_ERR_NO_MEM;
    }
    req->id = request_id;
    req->style = style;
    req->text = std::move(text);
    req->api_key = std::move(key);
    req->stream_cb = std::move(stream_cb);
    req->complete_cb = std::move(complete_cb);

    // The new request replaces the request that runs.
    std::lock_guard<std::mutex> lock(request_mutex_);
    RequestData* old = active_.exchange(req);
    if (old) {
        old->cancel_flag.store(true);
    }

    if (xTaskCreate(generationTask, "ai_gen", kTaskStackBytes, req, kTaskPriority, nullptr) !=
        pdPASS) {
        // Make the slot free only when no other request replaced this request.
        RequestData* expected = req;
        active_.compare_exchange_strong(expected, nullptr);
        delete req;
        ESP_LOGE(TAG, "Cannot start the task of the request");
        out_error = AIError::NO_MEMORY;
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

void AIAssist::cancel() {
    std::lock_guard<std::mutex> lock(request_mutex_);
    RequestData* req = active_.exchange(nullptr);
    if (req) {
        req->cancel_flag.store(true);
        ESP_LOGI(TAG, "The request is cancelled");
    }
}

void AIAssist::generationTask(void* arg) {
    RequestData* req = static_cast<RequestData*>(arg);
    AIAssist& ai = AIAssist::getInstance();

    ai.runRequest(req);

    // Make the slot free only when no other request replaced this request.
    {
        std::lock_guard<std::mutex> lock(ai.request_mutex_);
        RequestData* expected = req;
        ai.active_.compare_exchange_strong(expected, nullptr);
    }
    delete req;
    vTaskDelete(nullptr);
}

void AIAssist::runRequest(RequestData* req) {
    AIError error = AIError::CANCELLED;

    const std::string body = buildRequest(req->text, req->style);
    const std::string auth = "Bearer " + req->api_key;

    if (body.empty()) {
        error = AIError::NO_MEMORY;
    } else {
        esp_http_client_config_t config = {};
        config.url = kOpenAIApiUrl;
        config.method = HTTP_METHOD_POST;
        config.timeout_ms = kReadTimeoutMs;
        config.buffer_size = kHttpBufferSize;
        config.buffer_size_tx = kHttpBufferSize;
        // The service must show a certificate that a known authority signed.
        config.crt_bundle_attach = esp_crt_bundle_attach;

        esp_http_client_handle_t client = esp_http_client_init(&config);
        if (!client) {
            ESP_LOGE(TAG, "The HTTP client did not start");
            error = AIError::NO_MEMORY;
        } else {
            // The client copies the values of the headers.
            if (esp_http_client_set_header(client, "Accept", "text/event-stream") != ESP_OK ||
                esp_http_client_set_header(client, "Content-Type", "application/json") != ESP_OK ||
                esp_http_client_set_header(client, "Authorization", auth.c_str()) != ESP_OK) {
                ESP_LOGE(TAG, "The HTTP client did not accept a header");
                error = AIError::NO_MEMORY;
            } else if (esp_http_client_open(client, static_cast<int>(body.size())) != ESP_OK ||
                       esp_http_client_write(client, body.data(),
                                             static_cast<int>(body.size())) < 0) {
                ESP_LOGW(TAG, "The connection to the AI service failed");
                error = AIError::NETWORK;
            } else if (esp_http_client_fetch_headers(client) < 0) {
                ESP_LOGW(TAG, "The AI service did not send a response header");
                error = AIError::NETWORK;
            } else {
                error = readStream(req, client);
            }
            esp_http_client_cleanup(client);
        }
    }

    ESP_LOGI(TAG, "Request %lu ended: %s", static_cast<unsigned long>(req->id),
             aiErrorName(error));
    if (!req->cancel_flag.load() && req->complete_cb) {
        req->complete_cb(req->id, error);
    }
}

AIError AIAssist::readStream(RequestData* req, esp_http_client_handle_t client) {
    const int status = esp_http_client_get_status_code(client);
    if (status != 200) {
        // The body of an error response can contain the reason.
        char body[513];
        int len = esp_http_client_read_response(client, body, static_cast<int>(sizeof(body)) - 1);
        if (len > 0) {
            body[len] = '\0';
            ESP_LOGW(TAG, "The AI service answered HTTP %d: %s", status, body);
        } else {
            ESP_LOGW(TAG, "The AI service answered HTTP %d", status);
        }
        return errorForStatus(status);
    }

    char buf[kHttpBufferSize];
    int64_t last_data_ms = nowMs();
    while (!req->cancel_flag.load()) {
        int rlen = esp_http_client_read(client, buf, sizeof(buf));
        if (rlen > 0) {
            last_data_ms = nowMs();
            parseSSE(req, buf, static_cast<size_t>(rlen));
        } else if (rlen == 0) {
            // The service sent the complete answer, or it closed the connection.
            break;
        } else if (rlen == -ESP_ERR_HTTP_EAGAIN) {
            // No data came in this wait.
            if (nowMs() - last_data_ms >= kNoDataLimitMs) {
                ESP_LOGW(TAG, "The AI service sent no data for %lld ms",
                         static_cast<long long>(kNoDataLimitMs));
                return AIError::NETWORK;
            }
        } else {
            if (!esp_http_client_is_complete_data_received(client)) {
                ESP_LOGW(TAG, "The stream of the AI service ended too early (%d)", rlen);
                return AIError::NETWORK;
            }
            break;
        }
        if (req->stream_failed || req->stream_ended) {
            break;
        }
        if (esp_http_client_is_complete_data_received(client)) {
            break;
        }
    }

    // The last line of the stream can have no newline.
    if (!req->stream_failed && !req->sse_buffer.empty()) {
        std::string rest;
        rest.swap(req->sse_buffer);
        handleSSELine(req, rest);
    }

    if (req->cancel_flag.load()) {
        return AIError::CANCELLED;
    }
    if (req->stream_failed) {
        return AIError::SERVICE;
    }
    if (!req->stream_ended && !esp_http_client_is_complete_data_received(client)) {
        ESP_LOGW(TAG, "The stream of the AI service ended before the end of the answer");
        return AIError::NETWORK;
    }
    if (!req->got_text) {
        ESP_LOGW(TAG, "The AI service returned no text");
        return AIError::SERVICE;
    }
    return AIError::NONE;
}

AIError AIAssist::errorForStatus(int status) {
    if (status == 401 || status == 403) {
        return AIError::AUTH;
    }
    if (status == 429) {
        return AIError::RATE_LIMITED;
    }
    return AIError::HTTP;
}

std::string AIAssist::buildRequest(const std::string& text, AIStyle style) {
    cJSON* root = cJSON_CreateObject();
    if (!root) {
        return "";
    }

    cJSON_AddStringToObject(root, "model", kOpenAIModel);
    cJSON_AddStringToObject(root, "instructions", buildSystemPrompt(style).c_str());
    cJSON_AddStringToObject(root, "input", text.c_str());
    cJSON_AddBoolToObject(root, "stream", true);
    cJSON_AddNumberToObject(root, "temperature", 0.7);
    cJSON_AddNumberToObject(root, "max_output_tokens", 500);

    char* json_str = cJSON_PrintUnformatted(root);
    cJSON_Delete(root);
    if (!json_str) {
        return "";
    }

    std::string result(json_str);
    free(json_str);
    return result;
}

std::string AIAssist::buildSystemPrompt(AIStyle style) {
    switch (style) {
        case AIStyle::CONTINUE:
            return "You are a writing assistant. Continue the text naturally, maintaining "
                   "the same style, tone, and voice. Write 2-3 sentences that flow seamlessly "
                   "from the given text. Do not repeat the last sentence.";

        case AIStyle::REWRITE:
            return "You are a writing assistant. Rewrite the given text to improve clarity, "
                   "flow, and conciseness while preserving the original meaning. Maintain the "
                   "same tone and voice.";

        case AIStyle::SUMMARIZE:
            return "You are a writing assistant. Summarize the given text in 1-2 concise "
                   "sentences that capture the main points.";

        case AIStyle::EXPAND:
            return "You are a writing assistant. Expand on the given text by adding relevant "
                   "details, examples, or context. Maintain the same style and tone.";

        case AIStyle::CUSTOM:
        default:
            // The text of the request contains the instruction of the user.
            return "You are a helpful writing assistant.";
    }
}

void AIAssist::parseSSE(RequestData* req, const char* data, size_t len) {
    req->sse_buffer.append(data, len);

    // Process the lines that are complete.
    size_t start = 0;
    while (!req->stream_failed) {
        size_t end = req->sse_buffer.find('\n', start);
        if (end == std::string::npos) {
            break;
        }
        std::string line = req->sse_buffer.substr(start, end - start);
        start = end + 1;
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        handleSSELine(req, line);
    }
    req->sse_buffer.erase(0, start);

    if (req->sse_buffer.size() > kMaxSseLineBytes) {
        ESP_LOGW(TAG, "A line of the stream of the AI service is too long");
        req->sse_buffer.clear();
        req->stream_failed = true;
    }
}

void AIAssist::handleSSELine(RequestData* req, const std::string& line) {
    // SSE (Server-Sent Events) lines have the form "data: <json>".
    if (line.rfind("data:", 0) != 0) {
        return;
    }
    size_t payload_start = 5;
    if (line.size() > payload_start && line[payload_start] == ' ') {
        payload_start++;
    }
    std::string json_str = line.substr(payload_start);
    if (json_str.empty()) {
        return;
    }
    if (json_str == "[DONE]") {
        req->stream_ended = true;
        return;
    }

    cJSON* root = cJSON_Parse(json_str.c_str());
    if (!root) {
        // A line that is not JSON is not an error.
        return;
    }

    const cJSON* type = cJSON_GetObjectItem(root, "type");
    const char* event_type =
        (type && cJSON_IsString(type) && type->valuestring) ? type->valuestring : "";
    if (strcmp(event_type, "response.output_text.delta") == 0) {
        const cJSON* delta = cJSON_GetObjectItem(root, "delta");
        if (delta && cJSON_IsString(delta) && delta->valuestring && delta->valuestring[0]) {
            req->got_text = true;
            if (!req->cancel_flag.load() && req->stream_cb) {
                req->stream_cb(req->id, delta->valuestring);
            }
        }
    } else if (strcmp(event_type, "response.completed") == 0 ||
               strcmp(event_type, "response.incomplete") == 0) {
        // An incomplete answer hit the limit of the output tokens. Its text is correct.
        req->stream_ended = true;
    } else if (strcmp(event_type, "response.error") == 0 ||
               strcmp(event_type, "response.failed") == 0 ||
               strcmp(event_type, "error") == 0) {
        req->stream_failed = true;
        ESP_LOGW(TAG, "The AI service reported an error: %s", serviceErrorMessage(root).c_str());
    }

    cJSON_Delete(root);
}
