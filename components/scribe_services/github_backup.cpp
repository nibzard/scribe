#include "github_backup.h"

#include <esp_crt_bundle.h>
#include <esp_http_client.h>
#include <esp_log.h>
#include <esp_timer.h>
#include <mbedtls/base64.h>
#include <nvs.h>

#include <algorithm>
#include <cinttypes>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <new>
#include <utility>

#include "../scribe_secrets/secrets_nvs.h"
#include "wifi_manager.h"

static const char* TAG = "SCRIBE_BACKUP";

namespace {

constexpr const char* kGitHubApiBase = "https://api.github.com";
// The namespace of NVS for the number of the Gist of each project
constexpr const char* kGistNvsNamespace = "scribe_backup";
constexpr const char* kDefaultBranch = "main";

// The quiet period after the last change of a project, in milliseconds. The upload starts
// when no new text comes in this period.
constexpr int64_t kQuietPeriodMs = 15000;
// The longest time from the first change of the text to its upload, in milliseconds
constexpr int64_t kForceAfterMs = 5 * 60 * 1000;
// The first wait after a failure of the network or of GitHub. The wait doubles each time.
constexpr int64_t kRetryNetworkMs = 30000;
// The wait after a failure that a new attempt cannot correct soon: GitHub does not accept
// the token, or GitHub cannot find the repository.
constexpr int64_t kRetryConfigMs = 15 * 60 * 1000;
constexpr int64_t kRetryMaxMs = 30 * 60 * 1000;

// The longest wait of the task of the backup while text waits for an upload
constexpr TickType_t kPollTicks = pdMS_TO_TICKS(2000);
// The same, when the device has no network. A new network wakes the task also.
constexpr TickType_t kOfflinePollTicks = pdMS_TO_TICKS(5000);

// The longest wait for the connection and for one read or write, in milliseconds
constexpr int kTimeoutMs = 15000;
// The size of the buffers of the HTTP client, in bytes. The buffer of the request must have
// room for the first line and for one header with the token (at most 280 bytes).
constexpr int kHttpBufferSize = 4096;
constexpr int kHttpTxBufferSize = 4096;
// The longest URL that the client sends
constexpr size_t kMaxUrlBytes = 1024;

// The bytes of text that one part of a body holds. The output buffer is 4/3 of this size
// for base64, and 6 times this size for JSON.
constexpr size_t kBase64PartBytes = 768;
constexpr size_t kEscapePartBytes = 512;

// The bytes of an answer that the functions read: the reason of an error, or one field
constexpr size_t kErrorBodyBytes = 1024;
constexpr size_t kFieldBodyBytes = 8192;

// A message for the task of the backup: text came, or the state changed
constexpr uint8_t kMsgWake = 0;

// Stack of the task of the backup, in bytes. The TLS handshake needs much stack.
constexpr uint32_t kTaskStackBytes = 12288;
// The task is below the storage task, so that an upload does not delay a save.
constexpr UBaseType_t kTaskPriority = 2;

int64_t nowMs() {
    return esp_timer_get_time() / 1000;
}

// True when the device set the clock after the start: the time is from the year 2020 on.
bool clockIsSet() {
    return time(nullptr) > 1577836800;
}

// True when each character of the text is in `allowed`
bool hasOnly(const std::string& text, const char* allowed) {
    for (char c : text) {
        if (c == '\0' || strchr(allowed, c) == nullptr) {
            return false;
        }
    }
    return true;
}

// FNV-1a hash of the bytes of the text. The length is in the hash also.
uint32_t hashBytes(const char* data, size_t length) {
    uint32_t hash = 2166136261u;
    for (size_t i = 0; i < length; ++i) {
        hash ^= static_cast<unsigned char>(data[i]);
        hash *= 16777619u;
    }
    hash ^= static_cast<uint32_t>(length) * 2654435761u;
    return hash;
}

// Encode one part of the path of a URL, or the value of the query. Letters, digits, and
// `-._~` stay as they are. The function writes each other byte as `%` and two hex digits.
std::string encodeUrlPart(const std::string& text) {
    static const char* hex = "0123456789ABCDEF";
    std::string out;
    out.reserve(text.size() + 8);
    for (unsigned char c : text) {
        const bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                           (c >= '0' && c <= '9') || c == '-' || c == '.' || c == '_' || c == '~';
        if (plain) {
            out += static_cast<char>(c);
        } else {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
        }
    }
    return out;
}

// The number of bytes of the text after the escape for JSON
size_t jsonEscapedLength(const std::string& text) {
    size_t length = 0;
    for (unsigned char c : text) {
        if (c == '"' || c == '\\' || c == '\n' || c == '\r' || c == '\t') {
            length += 2;
        } else if (c < 0x20) {
            length += 6;
        } else {
            ++length;
        }
    }
    return length;
}

// Write a string to the client. The function returns false after an error.
bool writeString(esp_http_client_handle_t client, const std::string& text) {
    const int length = static_cast<int>(text.size());
    return esp_http_client_write(client, text.data(), length) == length;
}

// Write the text in base64 to the client, one part at a time. The device does not make a
// second copy of the complete text. The function returns false after an error.
bool writeBase64(esp_http_client_handle_t client, const std::string& text) {
    unsigned char in[kBase64PartBytes];
    unsigned char out[kBase64PartBytes / 3 * 4];
    size_t offset = 0;
    while (offset < text.size()) {
        const size_t length = std::min(kBase64PartBytes, text.size() - offset);
        memcpy(in, text.data() + offset, length);
        size_t written = 0;
        if (mbedtls_base64_encode(out, sizeof(out), &written, in, length) != 0) {
            return false;
        }
        if (esp_http_client_write(client, reinterpret_cast<const char*>(out),
                                  static_cast<int>(written)) != static_cast<int>(written)) {
            return false;
        }
        offset += length;
    }
    return true;
}

// Write the text with the escape for JSON to the client, one part at a time. The function
// does not write the double quotes. It returns false after an error.
bool writeEscaped(esp_http_client_handle_t client, const std::string& text) {
    char in[kEscapePartBytes];
    char out[kEscapePartBytes * 6];
    size_t offset = 0;
    while (offset < text.size()) {
        const size_t length = std::min(kEscapePartBytes, text.size() - offset);
        memcpy(in, text.data() + offset, length);

        size_t out_length = 0;
        for (size_t i = 0; i < length; ++i) {
            const unsigned char c = static_cast<unsigned char>(in[i]);
            switch (c) {
                case '"': out[out_length++] = '\\'; out[out_length++] = '"'; break;
                case '\\': out[out_length++] = '\\'; out[out_length++] = '\\'; break;
                case '\n': out[out_length++] = '\\'; out[out_length++] = 'n'; break;
                case '\r': out[out_length++] = '\\'; out[out_length++] = 'r'; break;
                case '\t': out[out_length++] = '\\'; out[out_length++] = 't'; break;
                default:
                    if (c < 0x20) {
                        static const char* hex = "0123456789abcdef";
                        out[out_length++] = '\\';
                        out[out_length++] = 'u';
                        out[out_length++] = '0';
                        out[out_length++] = '0';
                        out[out_length++] = hex[c >> 4];
                        out[out_length++] = hex[c & 15];
                    } else {
                        out[out_length++] = static_cast<char>(c);
                    }
            }
        }
        if (esp_http_client_write(client, out, static_cast<int>(out_length)) !=
            static_cast<int>(out_length)) {
            return false;
        }
        offset += length;
    }
    return true;
}

const char* errorName(BackupError error) {
    switch (error) {
        case BackupError::NONE: return "success";
        case BackupError::NETWORK: return "network error";
        case BackupError::AUTH: return "GitHub does not accept the token";
        case BackupError::NOT_FOUND: return "GitHub cannot find the repository or the branch";
        case BackupError::RATE_LIMITED: return "GitHub limits the requests";
        case BackupError::TOO_LARGE: return "the text is too large";
        case BackupError::SERVER: return "GitHub reports an error";
        case BackupError::OTHER: return "GitHub refused the request";
    }
    return "unknown error";
}

// The answer of GitHub to a request
struct Response {
    int status = 0;      // The status code of the answer, or 0 when GitHub sent no answer
    std::string body;    // The first bytes of the body
};

// Writes the body of a request. The function returns false after an error.
using BodyWriter = std::function<bool(esp_http_client_handle_t)>;

// Send a request to the GitHub API and read the start of the answer. The function reads at
// most `max_body` bytes of the body.
//  - ESP_OK: GitHub sent an answer.
//  - ESP_ERR_INVALID_ARG: the URL is too long.
//  - ESP_ERR_NO_MEM: the client did not start, or it has no room for the headers.
//  - ESP_FAIL: the connection failed, the body was not complete, or GitHub sent no answer.
esp_err_t sendRequest(const std::string& token, esp_http_client_method_t method,
                      const std::string& url, size_t body_length, const BodyWriter& write_body,
                      size_t max_body, Response& out) {
    out.status = 0;
    out.body.clear();
    if (url.size() > kMaxUrlBytes) {
        ESP_LOGW(TAG, "The URL is too long");
        return ESP_ERR_INVALID_ARG;
    }

    esp_http_client_config_t config = {};
    config.url = url.c_str();
    config.method = method;
    config.timeout_ms = kTimeoutMs;
    config.buffer_size = kHttpBufferSize;
    config.buffer_size_tx = kHttpTxBufferSize;
    // GitHub must show a certificate that a known authority signed.
    config.crt_bundle_attach = esp_crt_bundle_attach;

    esp_http_client_handle_t client = esp_http_client_init(&config);
    if (!client) {
        ESP_LOGE(TAG, "The HTTP client did not start");
        return ESP_ERR_NO_MEM;
    }

    // The client copies the values of the headers.
    const std::string auth = "Bearer " + token;
    bool ok = esp_http_client_set_header(client, "Authorization", auth.c_str()) == ESP_OK &&
              esp_http_client_set_header(client, "User-Agent", "scribe-firmware") == ESP_OK &&
              esp_http_client_set_header(client, "Accept", "application/vnd.github+json") ==
                  ESP_OK &&
              esp_http_client_set_header(client, "X-GitHub-Api-Version", "2022-11-28") ==
                  ESP_OK;
    if (ok && write_body) {
        ok = esp_http_client_set_header(client, "Content-Type", "application/json") == ESP_OK;
    }

    esp_err_t err = ESP_ERR_NO_MEM;
    if (!ok) {
        ESP_LOGE(TAG, "The HTTP client did not accept a header");
    } else if ((err = esp_http_client_open(client, static_cast<int>(body_length))) != ESP_OK) {
        ESP_LOGW(TAG, "The connection to GitHub failed: %s", esp_err_to_name(err));
        err = ESP_FAIL;
    } else if (write_body && !write_body(client)) {
        ESP_LOGW(TAG, "The body of the request was not complete");
        err = ESP_FAIL;
    } else if (esp_http_client_fetch_headers(client) < 0) {
        ESP_LOGW(TAG, "GitHub sent no answer");
        err = ESP_FAIL;
    } else {
        out.status = esp_http_client_get_status_code(client);
        char buf[1024];
        while (out.body.size() < max_body) {
            const size_t room = std::min(max_body - out.body.size(), sizeof(buf));
            const int len = esp_http_client_read(client, buf, static_cast<int>(room));
            if (len <= 0) {
                // GitHub sent the complete answer, the connection closed, or a timeout came.
                break;
            }
            out.body.append(buf, static_cast<size_t>(len));
        }
        err = ESP_OK;
    }
    esp_http_client_cleanup(client);
    return err;
}

// Find a field with a string value near the start of a JSON answer: `"key":"value"`. The
// answer can be longer than the bytes that the function reads. A complete analysis of the
// answer is not necessary for one field.
bool findStringField(const std::string& body, const char* key, size_t max_length,
                     std::string& out) {
    const std::string needle = std::string("\"") + key + "\":\"";
    const size_t start = body.find(needle);
    if (start == std::string::npos) {
        return false;
    }
    const size_t value_start = start + needle.size();
    const size_t end = body.find('"', value_start);
    if (end == std::string::npos || end == value_start || end - value_start > max_length) {
        return false;
    }
    out = body.substr(value_start, end - value_start);
    return true;
}

// True when the body of an error of GitHub reports the end of a rate limit
bool bodyMentionsRateLimit(const std::string& body) {
    std::string lower;
    lower.reserve(body.size());
    for (char c : body) {
        lower += static_cast<char>(c >= 'A' && c <= 'Z' ? c + ('a' - 'A') : c);
    }
    return lower.find("rate limit") != std::string::npos;
}

// The cause of an answer that is not a success
BackupError classifyResponse(const Response& response) {
    switch (response.status) {
        case 0: return BackupError::NETWORK;
        case 401: return BackupError::AUTH;
        case 403:
            // GitHub answers 403 for a token without permission and for the end of a rate
            // limit.
            return bodyMentionsRateLimit(response.body) ? BackupError::RATE_LIMITED
                                                        : BackupError::AUTH;
        case 404: return BackupError::NOT_FOUND;
        case 413: return BackupError::TOO_LARGE;
        case 429: return BackupError::RATE_LIMITED;
        default: break;
    }
    return response.status >= 500 ? BackupError::SERVER : BackupError::OTHER;
}

// The wait before the next attempt
int64_t retryDelayMs(BackupError error, int failures) {
    const bool transient = error == BackupError::NETWORK || error == BackupError::SERVER ||
                           error == BackupError::RATE_LIMITED;
    int64_t delay = transient ? kRetryNetworkMs : kRetryConfigMs;
    for (int i = 1; i < failures && delay < kRetryMaxMs; ++i) {
        delay *= 2;
    }
    return std::min(delay, kRetryMaxMs);
}

// The key of NVS for the number of the Gist of a project: "gist_" and 8 hex digits. A key of
// NVS has at most 15 characters.
std::string gistNvsKey(const std::string& project_id) {
    char key[16];
    snprintf(key, sizeof(key), "gist_%08" PRIx32, hashBytes(project_id.data(), project_id.size()));
    return key;
}

// The number of the Gist of a project. The result is empty when the device did not make a
// Gist for the project.
std::string loadGistId(const std::string& project_id) {
    const std::string key = gistNvsKey(project_id);
    nvs_handle_t handle;
    if (nvs_open(kGistNvsNamespace, NVS_READONLY, &handle) != ESP_OK) {
        return "";
    }
    std::string id;
    size_t length = 0;
    // The first call gives the length of the value. The length includes the null terminator.
    if (nvs_get_str(handle, key.c_str(), nullptr, &length) == ESP_OK && length > 1) {
        id.resize(length);
        if (nvs_get_str(handle, key.c_str(), &id[0], &length) == ESP_OK) {
            id.resize(length - 1);
        } else {
            id.clear();
        }
    }
    nvs_close(handle);
    // The number is in a URL: it must have hex digits only.
    if (!hasOnly(id, "0123456789abcdefABCDEF")) {
        return "";
    }
    return id;
}

void saveGistId(const std::string& project_id, const std::string& gist_id) {
    const std::string key = gistNvsKey(project_id);
    nvs_handle_t handle;
    esp_err_t err = nvs_open(kGistNvsNamespace, NVS_READWRITE, &handle);
    if (err == ESP_OK) {
        err = nvs_set_str(handle, key.c_str(), gist_id.c_str());
        if (err == ESP_OK) {
            err = nvs_commit(handle);
        }
        nvs_close(handle);
    }
    if (err != ESP_OK) {
        ESP_LOGW(TAG, "The device cannot store the number of the Gist: %s",
                 esp_err_to_name(err));
    }
}

// The body of an error of GitHub, for the log. The log must stay short.
std::string errorBodyForLog(const Response& response) {
    std::string text;
    for (char c : response.body) {
        if (c == '\n' || c == '\r') {
            c = ' ';
        }
        if (c == ' ' && !text.empty() && text.back() == ' ') {
            continue;
        }
        if (static_cast<unsigned char>(c) >= 0x20) {
            text += c;
        }
        if (text.size() >= 160) {
            break;
        }
    }
    return text;
}

}  // namespace

GitHubBackup& GitHubBackup::getInstance() {
    static GitHubBackup instance;
    return instance;
}

bool GitHubBackup::isValidToken(const std::string& token) {
    return token.size() >= kMinTokenLength && token.size() <= kMaxTokenLength &&
           hasOnly(token, "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz_");
}

bool GitHubBackup::isValidOwner(const std::string& owner) {
    return !owner.empty() && owner.size() <= kMaxOwnerLength &&
           hasOnly(owner, "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz-");
}

bool GitHubBackup::isValidRepoName(const std::string& name) {
    return !name.empty() && name.size() <= kMaxRepoLength && name != "." && name != ".." &&
           hasOnly(name, "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz._-");
}

bool GitHubBackup::isValidBranch(const std::string& branch) {
    if (branch.empty() || branch.size() > kMaxBranchLength ||
        !hasOnly(branch,
                 "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz._/-")) {
        return false;
    }
    // The rules of Git for a name: no two dots or two slashes in a row, no part that starts
    // with a dot, and no part that ends with ".lock".
    if (branch.find("..") != std::string::npos || branch.find("//") != std::string::npos ||
        branch.front() == '-' || branch.front() == '.' || branch.back() == '/' ||
        branch.back() == '.') {
        return false;
    }
    size_t start = 0;
    while (true) {
        const size_t end = branch.find('/', start);
        const std::string part =
            branch.substr(start, end == std::string::npos ? std::string::npos : end - start);
        if (part.empty() || part.front() == '.') {
            return false;
        }
        if (part.size() >= 5 && part.compare(part.size() - 5, 5, ".lock") == 0) {
            return false;
        }
        if (end == std::string::npos) {
            break;
        }
        start = end + 1;
    }
    return true;
}

bool GitHubBackup::isValidProjectId(const std::string& project_id) {
    if (project_id.empty() || project_id.size() > kMaxProjectIdLength) {
        return false;
    }
    for (unsigned char c : project_id) {
        // The id is one part of a path: no slash, and no control character.
        if (c < 0x20 || c == 0x7F || c == '/') {
            return false;
        }
    }
    return true;
}

esp_err_t GitHubBackup::start() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (task_) {
        return ESP_OK;
    }
    if (!queue_) {
        queue_ = xQueueCreate(4, sizeof(uint8_t));
        if (!queue_) {
            return ESP_ERR_NO_MEM;
        }
    }
    task_ = nullptr;
    if (xTaskCreate(workerTask, "backup_sync", kTaskStackBytes, this, kTaskPriority, &task_) !=
        pdPASS) {
        ESP_LOGE(TAG, "The task of the backup did not start");
        return ESP_ERR_NO_MEM;
    }
    return ESP_OK;
}

esp_err_t GitHubBackup::init() {
    SecretsNVS& secrets = SecretsNVS::getInstance();
    esp_err_t err = secrets.init();
    if (err == ESP_OK) {
        const std::string stored = secrets.getGitHubToken();
        std::lock_guard<std::mutex> lock(mutex_);
        // A token that the interface stored before this call is the newest.
        if (token_.empty()) {
            token_ = stored;
        }
    } else {
        ESP_LOGW(TAG, "The secret storage did not open: %s", esp_err_to_name(err));
    }
    ESP_LOGI(TAG, "GitHub backup starts (%s)", hasToken() ? "token stored" : "no token");
    const esp_err_t start_err = start();
    if (start_err != ESP_OK) {
        return start_err;
    }
    return err;
}

void GitHubBackup::setEnabled(bool enabled) {
    if (enabled && start() != ESP_OK) {
        // The state changes, but no upload is possible until a restart.
        ESP_LOGE(TAG, "The backup is on, but the task of the backup did not start");
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (enabled_.load() == enabled) {
            return;
        }
        enabled_.store(enabled);
        if (!enabled) {
            items_.clear();
        }
        force_ = false;
        last_result_ = BackupStatus::IDLE;
        last_error_ = BackupError::NONE;
    }
    ESP_LOGI(TAG, "Backup is %s", enabled ? "enabled" : "off");
    wake();
}

bool GitHubBackup::isEnabled() const {
    return enabled_.load();
}

esp_err_t GitHubBackup::setToken(const std::string& token) {
    if (!isValidToken(token)) {
        ESP_LOGW(TAG, "The GitHub token has an invalid length or character");
        return ESP_ERR_INVALID_ARG;
    }
    SecretsNVS& secrets = SecretsNVS::getInstance();
    esp_err_t err = secrets.init();
    if (err == ESP_OK) {
        err = secrets.setGitHubToken(token);
    }
    if (err != ESP_OK) {
        return err;
    }
    (void)start();
    {
        std::lock_guard<std::mutex> lock(mutex_);
        token_ = token;
        // A new token can be the correction of the cause of a failure.
        clearRetriesLocked();
    }
    // The log does not show the token.
    ESP_LOGI(TAG, "GitHub token stored");
    wake();
    return ESP_OK;
}

bool GitHubBackup::hasToken() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return !token_.empty();
}

esp_err_t GitHubBackup::configure(BackupProvider provider, const std::string& repo_owner,
                                  const std::string& repo_name, const std::string& branch) {
    std::string owner = repo_owner;
    std::string name = repo_name;
    std::string branch_name = branch.empty() ? kDefaultBranch : branch;
    if (provider == BackupProvider::GITHUB_GIST) {
        // A Gist is not in a repository.
        owner.clear();
        name.clear();
        branch_name = kDefaultBranch;
    }
    if (provider == BackupProvider::GITHUB_REPO &&
        (!isValidOwner(owner) || !isValidRepoName(name) || !isValidBranch(branch_name))) {
        ESP_LOGW(TAG, "The target of the backup is not valid");
        return ESP_ERR_INVALID_ARG;
    }

    esp_err_t err = start();
    if (err != ESP_OK) {
        return err;
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const bool changed = provider_ != provider || repo_owner_ != owner ||
                             repo_name_ != name || branch_ != branch_name;
        provider_ = provider;
        repo_owner_ = owner;
        repo_name_ = name;
        branch_ = branch_name;
        if (changed) {
            // The other target does not have the text of the last upload.
            uploaded_id_.clear();
            uploaded_hash_ = 0;
            uploaded_length_ = 0;
            last_result_ = BackupStatus::IDLE;
            last_error_ = BackupError::NONE;
            for (const auto& item : items_) {
                // A new file on GitHub: no conflict is possible.
                item->conflicted = false;
            }
        }
        // A new target can be the correction of the cause of a failure.
        clearRetriesLocked();
    }
    ESP_LOGI(TAG, "Backup target: %s", provider == BackupProvider::GITHUB_GIST
                                           ? "a secret Gist"
                                           : "a repository");
    wake();
    return ESP_OK;
}

BackupProvider GitHubBackup::getProvider() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return provider_;
}

std::string GitHubBackup::getRepoOwner() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return repo_owner_;
}

std::string GitHubBackup::getRepoName() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return repo_name_;
}

std::string GitHubBackup::getBranch() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return branch_;
}

bool GitHubBackup::isConfigured() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return configuredLocked();
}

esp_err_t GitHubBackup::queueBackup(const std::string& project_id, const std::string& content) {
    // A check before the copy: most saves come here.
    if (!enabled_.load() || content.size() > kMaxContentBytes) {
        return enabled_.load() ? ESP_ERR_INVALID_SIZE : ESP_OK;
    }
    auto* copy = new (std::nothrow) std::string(content);
    if (!copy) {
        return ESP_ERR_NO_MEM;
    }
    return queueBackup(project_id, std::shared_ptr<const std::string>(copy));
}

esp_err_t GitHubBackup::queueBackup(const std::string& project_id,
                                    std::shared_ptr<const std::string> content) {
    if (!enabled_.load()) {
        return ESP_OK;  // The backup is off: the text needs no upload.
    }
    esp_err_t err = start();
    if (err != ESP_OK) {
        return err;
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        err = queueLocked(project_id, std::move(content));
    }
    if (err == ESP_OK) {
        wake();
    }
    return err;
}

esp_err_t GitHubBackup::queueLocked(const std::string& project_id,
                                    std::shared_ptr<const std::string> content) {
    if (!enabled_.load() || !configuredLocked()) {
        return ESP_ERR_INVALID_STATE;
    }
    if (!content) {
        return ESP_ERR_INVALID_ARG;
    }
    if (!isValidProjectId(project_id)) {
        ESP_LOGW(TAG, "The id of the project is not valid");
        return ESP_ERR_INVALID_ARG;
    }
    if (content->size() > kMaxContentBytes) {
        ESP_LOGW(TAG, "The text of %s is too large for a backup: %u bytes", project_id.c_str(),
                 static_cast<unsigned>(content->size()));
        return ESP_ERR_INVALID_SIZE;
    }
    // An empty document does not change the backup. GitHub keeps the last text.
    if (content->empty()) {
        return ESP_OK;
    }

    const uint32_t hash = hashBytes(content->data(), content->size());
    if (project_id == uploaded_id_ && hash == uploaded_hash_ &&
        content->size() == uploaded_length_) {
        // GitHub has this text from the last upload. Text that was different does not need an
        // upload now.
        for (auto it = items_.begin(); it != items_.end(); ++it) {
            if ((*it)->project_id == project_id) {
                items_.erase(it);
                break;
            }
        }
        return ESP_OK;
    }

    const int64_t now = nowMs();
    for (const auto& item : items_) {
        if (item->project_id != project_id) {
            continue;
        }
        if (item->hash == hash && item->content->size() == content->size()) {
            return ESP_OK;  // The same text waits already.
        }
        // The new text replaces the text that waits. The new text was not in a conflict.
        item->content = std::move(content);
        item->hash = hash;
        item->last_change_ms = now;
        item->conflicted = false;
        return ESP_OK;
    }

    if (items_.size() >= kMaxQueuedProjects) {
        ESP_LOGW(TAG, "The backup queue is full");
        return ESP_ERR_NO_MEM;
    }
    auto* created = new (std::nothrow) Item();
    if (!created) {
        return ESP_ERR_NO_MEM;
    }
    std::shared_ptr<Item> item(created);
    item->project_id = project_id;
    item->content = std::move(content);
    item->hash = hash;
    item->first_change_ms = now;
    item->last_change_ms = now;
    items_.push_back(std::move(item));
    return ESP_OK;
}

esp_err_t GitHubBackup::syncNow() {
    esp_err_t err = start();
    if (err != ESP_OK) {
        return err;
    }
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!enabled_.load() || !configuredLocked()) {
            return ESP_ERR_INVALID_STATE;
        }
        if (items_.empty()) {
            return ESP_ERR_NOT_FOUND;
        }
        force_ = true;
    }
    wake();
    return ESP_OK;
}

BackupStatus GitHubBackup::getStatus() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return statusLocked();
}

BackupError GitHubBackup::getLastError() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return last_error_;
}

bool GitHubBackup::isPending() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return syncing_ || !items_.empty();
}

time_t GitHubBackup::getLastSyncTime() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return last_sync_;
}

void GitHubBackup::setStatusCallback(BackupStatusCallback callback) {
    std::lock_guard<std::mutex> lock(mutex_);
    callback_ = std::move(callback);
}

bool GitHubBackup::configuredLocked() const {
    if (token_.empty()) {
        return false;
    }
    if (provider_ == BackupProvider::GITHUB_GIST) {
        return true;
    }
    return !repo_owner_.empty() && !repo_name_.empty() && !branch_.empty();
}

BackupStatus GitHubBackup::statusLocked() const {
    if (!enabled_.load()) {
        return BackupStatus::IDLE;
    }
    if (syncing_) {
        return BackupStatus::SYNCING;
    }
    if (items_.empty()) {
        return last_result_;
    }
    // Text waits. A failure shows until the next attempt ends.
    for (const auto& item : items_) {
        if (item->failures > 0) {
            return last_result_;
        }
    }
    return BackupStatus::QUEUED;
}

bool GitHubBackup::targetIsCurrentLocked(const Target& target) const {
    return provider_ == target.provider && repo_owner_ == target.owner &&
           repo_name_ == target.name && branch_ == target.branch && token_ == target.token;
}

void GitHubBackup::removeItemLocked(const std::shared_ptr<Item>& item) {
    for (auto it = items_.begin(); it != items_.end(); ++it) {
        if (it->get() == item.get()) {
            items_.erase(it);
            return;
        }
    }
}

void GitHubBackup::clearRetriesLocked() {
    for (const auto& item : items_) {
        item->failures = 0;
        item->retry_at_ms = 0;
    }
}

void GitHubBackup::wake() {
    if (!queue_) {
        return;
    }
    // A message that is in the queue is sufficient.
    uint8_t message = kMsgWake;
    (void)xQueueSend(queue_, &message, 0);
}

bool GitHubBackup::isDue(const Item& item, int64_t now) {
    if (now < item.retry_at_ms) {
        return false;
    }
    if (now - item.first_change_ms >= kForceAfterMs) {
        return true;
    }
    return now - item.last_change_ms >= kQuietPeriodMs;
}

void GitHubBackup::workerTask(void* arg) {
    static_cast<GitHubBackup*>(arg)->workerLoop();
    // The loop ends never.
    vTaskDelete(nullptr);
}

void GitHubBackup::workerLoop() {
    while (true) {
        TickType_t wait = portMAX_DELAY;
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (!items_.empty()) {
                wait = WiFiManager::getInstance().isConnected() ? kPollTicks : kOfflinePollTicks;
            }
        }
        uint8_t message = 0;
        (void)xQueueReceive(queue_, &message, wait);

        processDueWork();
        reportStatus();
    }
}

void GitHubBackup::processDueWork() {
    std::shared_ptr<Item> item;
    std::shared_ptr<const std::string> content;
    bool conflicted = false;
    Target target;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!enabled_.load()) {
            // Off removes the text that waits. An upload that runs ends without a result.
            items_.clear();
            force_ = false;
            return;
        }
        if (!configuredLocked() || items_.empty()) {
            return;
        }
        // The device is offline most of the time. The text waits for a network.
        if (!WiFiManager::getInstance().isConnected()) {
            return;
        }
        const int64_t now = nowMs();
        for (const auto& candidate : items_) {
            if (force_ || isDue(*candidate, now)) {
                item = candidate;
                break;
            }
        }
        if (!item) {
            force_ = false;
            return;
        }
        target.provider = provider_;
        target.token = token_;
        target.owner = repo_owner_;
        target.name = repo_name_;
        target.branch = branch_;
        // The pointer keeps the text the same during the upload, also when new text comes.
        content = item->content;
        conflicted = item->conflicted;
        syncing_ = true;
    }

    const UploadResult result = upload(target, item->project_id, *content, conflicted);

    {
        std::lock_guard<std::mutex> lock(mutex_);
        syncing_ = false;
        applyResultLocked(item, content, result, target);
    }
}

void GitHubBackup::applyResultLocked(const std::shared_ptr<Item>& item,
                                     const std::shared_ptr<const std::string>& uploaded,
                                     const UploadResult& result, const Target& target) {
    const bool same_text = item->content == uploaded;
    const int64_t now = nowMs();

    if (!enabled_.load()) {
        removeItemLocked(item);
        return;
    }

    if (result.error == BackupError::NONE) {
        last_error_ = BackupError::NONE;
        last_result_ = result.conflict_copy_saved ? BackupStatus::CONFLICT : BackupStatus::SUCCESS;
        item->conflicted = false;
        if (targetIsCurrentLocked(target)) {
            // The text is on GitHub at the current target.
            uploaded_id_ = item->project_id;
            uploaded_hash_ = item->hash;
            uploaded_length_ = uploaded->size();
            if (clockIsSet()) {
                last_sync_ = time(nullptr);
            }
        }
        if (same_text) {
            removeItemLocked(item);
        } else {
            // Newer text came during the upload. It goes to GitHub after a quiet period.
            item->failures = 0;
            item->retry_at_ms = 0;
            item->first_change_ms = now;
        }
        return;
    }

    ++item->failures;
    item->retry_at_ms = now + retryDelayMs(result.error, item->failures);
    if (result.conflict_detected) {
        item->conflicted = true;
    }
    last_error_ = result.error;
    last_result_ = BackupStatus::FAILED;
    if (!result.retry && same_text) {
        // A new attempt with the same text cannot succeed.
        removeItemLocked(item);
    }
}

void GitHubBackup::reportStatus() {
    BackupStatusCallback callback;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const BackupStatus status = statusLocked();
        if (status == reported_) {
            return;
        }
        reported_ = status;
        callback = callback_;
    }
    // The call is outside the mutex: the callback must be able to call other functions.
    if (callback) {
        callback(reported_);
    }
}

GitHubBackup::UploadResult GitHubBackup::upload(const Target& target,
                                                const std::string& project_id,
                                                const std::string& content, bool conflicted) {
    UploadResult result;
    if (content.size() > kMaxContentBytes) {
        result.error = BackupError::TOO_LARGE;
        result.retry = false;
    } else if (target.provider == BackupProvider::GITHUB_GIST) {
        result = uploadToGist(target, project_id, content);
    } else {
        result = uploadToRepository(target, project_id, content, conflicted);
    }

    // The log shows no text of the project and no token.
    ESP_LOGI(TAG, "Upload of %s (%u bytes): %s%s", project_id.c_str(),
             static_cast<unsigned>(content.size()), errorName(result.error),
             result.conflict_copy_saved ? ". The text is in a second file" : "");
    // A number for a test on the device: the stack of the task must have room for TLS.
    ESP_LOGI(TAG, "Stack of the task of the backup: %u bytes free",
             static_cast<unsigned>(uxTaskGetStackHighWaterMark(nullptr)));
    return result;
}

GitHubBackup::UploadResult GitHubBackup::uploadToRepository(const Target& target,
                                                            const std::string& project_id,
                                                            const std::string& content,
                                                            bool conflicted) {
    UploadResult result;
    const std::string base = std::string(kGitHubApiBase) + "/repos/" +
                             encodeUrlPart(target.owner) + "/" + encodeUrlPart(target.name) +
                             "/contents/Projects/" + encodeUrlPart(project_id) + "/";
    const std::string query = std::string("?ref=") + encodeUrlPart(target.branch);
    const std::string file_url = base + "manuscript.md" + query;
    const size_t encoded_length = 4 * ((content.size() + 2) / 3);

    if (!conflicted) {
        // Step 1: read the commit of the file, its SHA. GitHub refuses a change that has an
        // old SHA. Thus the device cannot replace text that changed on GitHub.
        Response response;
        std::string sha;
        esp_err_t err = sendRequest(target.token, HTTP_METHOD_GET, file_url, 0, nullptr,
                                    kFieldBodyBytes, response);
        if (err != ESP_OK) {
            result.error = BackupError::NETWORK;
            return result;
        }
        if (response.status == 200) {
            if (!findStringField(response.body, "sha", 40, sha) || sha.size() != 40 ||
                !hasOnly(sha, "0123456789abcdef")) {
                ESP_LOGW(TAG, "The answer of GitHub has no SHA for the file");
                result.error = BackupError::OTHER;
                return result;
            }
        } else if (response.status != 404) {
            // 404: the file does not exist. Step 2 makes the file.
            ESP_LOGW(TAG, "GitHub answered HTTP %d for the file: %s", response.status,
                     errorBodyForLog(response).c_str());
            result.error = classifyResponse(response);
            return result;
        }

        // Step 2: write the file. The base64 of the text goes in parts, after the start of
        // the body.
        const std::string prefix =
            "{\"message\":\"Scribe backup\",\"branch\":\"" + target.branch + "\",\"content\":\"";
        const std::string suffix = sha.empty() ? "\"}" : "\",\"sha\":\"" + sha + "\"}";
        const BodyWriter write_body = [&](esp_http_client_handle_t client) {
            return writeString(client, prefix) && writeBase64(client, content) &&
                   writeString(client, suffix);
        };
        err = sendRequest(target.token, HTTP_METHOD_PUT, file_url,
                          prefix.size() + encoded_length + suffix.size(), write_body,
                          kErrorBodyBytes, response);
        if (err != ESP_OK) {
            result.error = BackupError::NETWORK;
            return result;
        }
        if (response.status == 200 || response.status == 201) {
            return result;  // Success
        }
        if (response.status != 409) {
            ESP_LOGW(TAG, "GitHub answered HTTP %d for the upload: %s", response.status,
                     errorBodyForLog(response).c_str());
            result.error = classifyResponse(response);
            return result;
        }
        // 409: the file changed on GitHub after step 1, or the user made the file in that
        // time. The device does not try to replace the file again with this text.
        result.conflict_detected = true;
        ESP_LOGW(TAG, "The file of %s changed on GitHub", project_id.c_str());
    }

    // Step 3: the text of the device goes into a second file. Thus no text is lost.
    const UploadResult copy =
        saveConflictCopy(target, base, query, content);
    if (copy.conflict_copy_saved) {
        // The next change of the project does a normal upload.
        return copy;
    }
    result.error = copy.error;
    result.retry = copy.retry;
    return result;
}

GitHubBackup::UploadResult GitHubBackup::saveConflictCopy(const Target& target,
                                                          const std::string& base,
                                                          const std::string& query,
                                                          const std::string& content) {
    UploadResult result;
    result.conflict_detected = true;
    const size_t encoded_length = 4 * ((content.size() + 2) / 3);
    const std::string message = "Scribe backup: the file changed on GitHub";
    const std::string prefix =
        "{\"message\":\"" + message + "\",\"branch\":\"" + target.branch + "\",\"content\":\"";
    const std::string suffix = "\"}";

    // A file of an earlier attempt can exist when its answer did not come. The second name
    // and the third name have a number.
    for (int attempt = 0; attempt < 3; ++attempt) {
        std::string stamp = "unknown";
        if (clockIsSet()) {
            const time_t now = time(nullptr);
            struct tm parts = {};
            if (localtime_r(&now, &parts)) {
                char text[32];
                strftime(text, sizeof(text), "%Y%m%d-%H%M", &parts);
                stamp = text;
            }
        }
        if (attempt > 0) {
            stamp += "-" + std::to_string(attempt + 1);
        }
        Response response;
        const BodyWriter write_body = [&](esp_http_client_handle_t client) {
            return writeString(client, prefix) && writeBase64(client, content) &&
                   writeString(client, suffix);
        };
        const esp_err_t err =
            sendRequest(target.token, HTTP_METHOD_PUT,
                        base + "manuscript.conflict-" + stamp + ".md" + query,
                        prefix.size() + encoded_length + suffix.size(), write_body,
                        kErrorBodyBytes, response);
        if (err != ESP_OK) {
            result.error = BackupError::NETWORK;
            return result;
        }
        if (response.status == 200 || response.status == 201) {
            result.error = BackupError::NONE;
            result.conflict_copy_saved = true;
            result.conflict_detected = false;
            return result;
        }
        if (response.status != 409) {
            ESP_LOGW(TAG, "GitHub answered HTTP %d for the second file: %s", response.status,
                     errorBodyForLog(response).c_str());
            result.error = classifyResponse(response);
            return result;
        }
    }
    ESP_LOGW(TAG, "The device could not write a second file for the conflict");
    result.error = BackupError::OTHER;
    return result;
}

GitHubBackup::UploadResult GitHubBackup::uploadToGist(const Target& target,
                                                      const std::string& project_id,
                                                      const std::string& content) {
    UploadResult result;
    // The number of bytes must be known before the body goes out. The escape of the text
    // changes the number, thus the count comes first.
    const size_t escaped_length = jsonEscapedLength(content);
    const std::string suffix = "\"}}}";
    const std::string prefix_create =
        "{\"description\":\"Scribe backup\",\"public\":false,\"files\":{\"manuscript.md\":"
        "{\"content\":\"";
    const std::string prefix_update = "{\"files\":{\"manuscript.md\":{\"content\":\"";

    std::string gist_id = loadGistId(project_id);
    // Two attempts at most: the second one runs when the user removed the Gist on GitHub.
    for (int attempt = 0; attempt < 2; ++attempt) {
        const bool create = gist_id.empty();
        const std::string& prefix = create ? prefix_create : prefix_update;
        const std::string url = create ? std::string(kGitHubApiBase) + "/gists"
                                       : std::string(kGitHubApiBase) + "/gists/" + gist_id;
        const BodyWriter write_body = [&](esp_http_client_handle_t client) {
            return writeString(client, prefix) && writeEscaped(client, content) &&
                   writeString(client, suffix);
        };
        Response response;
        const esp_err_t err =
            sendRequest(target.token, create ? HTTP_METHOD_POST : HTTP_METHOD_PATCH, url,
                        prefix.size() + escaped_length + suffix.size(), write_body,
                        create ? kFieldBodyBytes : kErrorBodyBytes, response);
        if (err != ESP_OK) {
            result.error = BackupError::NETWORK;
            return result;
        }
        if (response.status == (create ? 201 : 200)) {
            if (create) {
                std::string id;
                if (!findStringField(response.body, "id", 64, id) ||
                    !hasOnly(id, "0123456789abcdefABCDEF")) {
                    ESP_LOGW(TAG, "The answer of GitHub has no number for the new Gist");
                    result.error = BackupError::OTHER;
                    return result;
                }
                saveGistId(project_id, id);
            }
            return result;  // Success
        }
        if (!create && response.status == 404) {
            ESP_LOGW(TAG, "The Gist of %s is not on GitHub. The device makes a new Gist",
                     project_id.c_str());
            gist_id.clear();
            continue;
        }
        ESP_LOGW(TAG, "GitHub answered HTTP %d for the Gist: %s", response.status,
                 errorBodyForLog(response).c_str());
        result.error = classifyResponse(response);
        return result;
    }
    result.error = BackupError::OTHER;
    return result;
}
