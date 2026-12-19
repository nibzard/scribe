#include "secrets_nvs.h"

#include <esp_log.h>
#include <nvs.h>
#include <nvs_flash.h>

static const char* TAG = "SCRIBE_SECRETS";
static const char* NVS_NAMESPACE = "scribe_secrets";

namespace {

constexpr const char* kGitHubTokenKey = "github_token";
constexpr const char* kOpenAIKey = "openai_key";
constexpr const char* kAIEnabledKey = "ai_enabled";

// Store a string. An empty value is an error: use `eraseKey()` to remove a value.
esp_err_t writeString(const char* key, const std::string& value) {
    if (value.empty()) {
        return ESP_ERR_INVALID_ARG;
    }
    nvs_handle_t handle;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_str(handle, key, value.c_str());
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    return err;
}

// Read a string. The result is empty when the device has no value for the key.
std::string readString(const char* key) {
    nvs_handle_t handle;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &handle) != ESP_OK) {
        return "";
    }
    std::string value;
    size_t len = 0;
    // The first call gives the length of the value. The length includes the null terminator.
    if (nvs_get_str(handle, key, nullptr, &len) == ESP_OK && len > 0) {
        value.resize(len);
        if (nvs_get_str(handle, key, &value[0], &len) == ESP_OK && len > 0) {
            value.resize(len - 1);
        } else {
            value.clear();
        }
    }
    nvs_close(handle);
    return value;
}

void eraseKey(const char* key) {
    nvs_handle_t handle;
    if (nvs_open(NVS_NAMESPACE, NVS_READWRITE, &handle) != ESP_OK) {
        return;
    }
    esp_err_t err = nvs_erase_key(handle, key);
    if (err == ESP_OK || err == ESP_ERR_NVS_NOT_FOUND) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Cannot remove the secret %s: %s", key, esp_err_to_name(err));
    }
}

}  // namespace

SecretsNVS& SecretsNVS::getInstance() {
    static SecretsNVS instance;
    return instance;
}

esp_err_t SecretsNVS::init() {
    if (initialized_.load()) {
        return ESP_OK;
    }

    ESP_LOGI(TAG, "Initializing secrets storage...");

    // Open the namespace. A call with write access creates the namespace.
    nvs_handle_t handle;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (err == ESP_OK) {
        nvs_close(handle);
        initialized_.store(true);
    } else {
        ESP_LOGE(TAG, "Cannot open the secret storage: %s", esp_err_to_name(err));
    }

    return err;
}

esp_err_t SecretsNVS::setGitHubToken(const std::string& token) {
    esp_err_t err = writeString(kGitHubTokenKey, token);
    if (err != ESP_OK) {
        // The log does not show the value of the secret.
        ESP_LOGE(TAG, "Failed to save the GitHub token: %s", esp_err_to_name(err));
    }
    return err;
}

std::string SecretsNVS::getGitHubToken() const {
    return readString(kGitHubTokenKey);
}

void SecretsNVS::clearGitHubToken() {
    eraseKey(kGitHubTokenKey);
    ESP_LOGI(TAG, "GitHub token cleared");
}

esp_err_t SecretsNVS::setOpenAIKey(const std::string& key) {
    esp_err_t err = writeString(kOpenAIKey, key);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "Failed to save the OpenAI key: %s", esp_err_to_name(err));
    }
    return err;
}

std::string SecretsNVS::getOpenAIKey() const {
    return readString(kOpenAIKey);
}

void SecretsNVS::clearOpenAIKey() {
    eraseKey(kOpenAIKey);
    ESP_LOGI(TAG, "OpenAI key cleared");
}

esp_err_t SecretsNVS::setAIEnabled(bool enabled) {
    nvs_handle_t handle;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        return err;
    }
    err = nvs_set_u8(handle, kAIEnabledKey, enabled ? 1 : 0);
    if (err == ESP_OK) {
        err = nvs_commit(handle);
    }
    nvs_close(handle);
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "Failed to save the AI state: %s", esp_err_to_name(err));
    }
    return err;
}

bool SecretsNVS::getAIEnabled() const {
    nvs_handle_t handle;
    if (nvs_open(NVS_NAMESPACE, NVS_READONLY, &handle) != ESP_OK) {
        return false;
    }
    uint8_t value = 0;
    esp_err_t err = nvs_get_u8(handle, kAIEnabledKey, &value);
    nvs_close(handle);
    if (err != ESP_OK && err != ESP_ERR_NVS_NOT_FOUND) {
        ESP_LOGW(TAG, "Failed to read the AI state: %s", esp_err_to_name(err));
    }
    return err == ESP_OK && value != 0;
}

esp_err_t SecretsNVS::wipeAll() {
    nvs_handle_t handle;
    esp_err_t err = nvs_open(NVS_NAMESPACE, NVS_READWRITE, &handle);
    if (err != ESP_OK) {
        return err;
    }

    nvs_erase_all(handle);
    err = nvs_commit(handle);
    nvs_close(handle);

    ESP_LOGI(TAG, "All secrets wiped");
    return err;
}
