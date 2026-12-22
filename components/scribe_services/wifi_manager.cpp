#include "wifi_manager.h"
#include "sdkconfig.h"
#include <esp_log.h>
#include <esp_event.h>
#include <esp_timer.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include <algorithm>
#include <climits>
#include <cstring>
#include <soc/soc_caps.h>

#if defined(CONFIG_ESP_WIFI_REMOTE_ENABLED) && CONFIG_ESP_WIFI_REMOTE_ENABLED
#define SCRIBE_WIFI_REMOTE 1
#else
#define SCRIBE_WIFI_REMOTE 0
#endif

#if SOC_WIFI_SUPPORTED || SCRIBE_WIFI_REMOTE
#define SCRIBE_WIFI_AVAILABLE 1
#else
#define SCRIBE_WIFI_AVAILABLE 0
#endif

#if SCRIBE_WIFI_AVAILABLE
#include <esp_wifi.h>
#include <esp_wifi_default.h>
#include <esp_netif.h>
#endif

#if SCRIBE_WIFI_REMOTE
#include "tab5_io_expander.h"
#endif

static const char* TAG = "SCRIBE_WIFI";

namespace {

constexpr uint16_t kMaxScanNetworks = 20;
constexpr size_t kMaxSSIDLength = 32;
constexpr size_t kMaxPasswordLength = 63;
// A scan of all channels needs about 3 seconds. When the driver does not report in this
// time, the scan is at an end.
constexpr int64_t kScanTimeoutMs = 20000;
// A scan that the worker task does not know ends after this time. Then a new scan can start.
constexpr int64_t kStaleScanMs = kScanTimeoutMs + 10000;
// The driver ends each connection attempt with an event. When no event comes in this time,
// the manager considers the attempt as ended.
constexpr int64_t kAttemptWindowMs = 30000;
// Two starts of a connection attempt have this time between them.
constexpr int64_t kAttemptGraceMs = 15000;
// The worker task waits this time for the event that ends the old connection.
constexpr int64_t kStopConnectionWaitMs = 2000;
// The wait before the device tries a connection again. Each failed attempt doubles the wait.
constexpr uint32_t kFirstReconnectDelayMs = 2000;
constexpr uint32_t kMaxReconnectDelayMs = 5 * 60 * 1000;
constexpr uint32_t kScanBlocksReconnectMs = 3000;
// The longest wait of the worker task for a message
constexpr int64_t kMaxWorkerWaitMs = 60000;
constexpr uint32_t kPostWaitMs = 50;

int64_t nowMs() {
    return esp_timer_get_time() / 1000;
}

}  // namespace

#if SCRIBE_WIFI_AVAILABLE
// The networks of the last scan. Only the worker task uses this array.
static wifi_ap_record_t s_scan_records[kMaxScanNetworks];

static void wifi_event_handler(void* arg, esp_event_base_t event_base,
                                int32_t event_id, void* event_data);
#endif

WiFiManager& WiFiManager::getInstance() {
    static WiFiManager instance;
    return instance;
}

esp_err_t WiFiManager::init() {
    if (initialized_) {
        return ESP_OK;
    }

    ESP_LOGI(TAG, "Initializing WiFi manager (opportunistic mode)...");

#if SCRIBE_WIFI_AVAILABLE
    esp_err_t ret = esp_event_loop_create_default();
    if (ret != ESP_OK && ret != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "Failed to create event loop: %s", esp_err_to_name(ret));
        return ret;
    }

    // The TCP/IP stack starts here, not with the chip: SNTP and the network clients use it
    // before the first WiFi start.
    ret = esp_netif_init();
    if (ret != ESP_OK && ret != ESP_ERR_INVALID_STATE) {
        ESP_LOGE(TAG, "Failed to initialize netif: %s", esp_err_to_name(ret));
        return ret;
    }

#if CONFIG_BT_NIMBLE_ENABLED
    // The Tab5 keyboard needs the shared C6 ready before NimBLE starts.
    ret = initWiFiStack();
    if (ret != ESP_OK) return ret;
#endif

    // The worker task does the work that the event task must not do. It blocks on its
    // queue, so it costs nothing while WiFi is off.
    queue_ = xQueueCreate(32, sizeof(Msg));
    if (!queue_) {
        ESP_LOGE(TAG, "Failed to create the worker queue");
        return ESP_ERR_NO_MEM;
    }
    if (xTaskCreate(workerLoop, "wifi_mgr", 4096, this, 4, nullptr) != pdPASS) {
        ESP_LOGE(TAG, "Failed to create the worker task");
        vQueueDelete(static_cast<QueueHandle_t>(queue_));
        queue_ = nullptr;
        return ESP_ERR_NO_MEM;
    }
#else
    ESP_LOGW(TAG, "WiFi is not available in this build");
    return ESP_ERR_NOT_SUPPORTED;
#endif

    initialized_ = true;
    ESP_LOGI(TAG, "WiFi manager initialized");
    return ESP_OK;
}

esp_err_t WiFiManager::powerOnModule() {
#if SCRIBE_WIFI_REMOTE
#if defined(CONFIG_SCRIBE_WOKWI_SIM) && CONFIG_SCRIBE_WOKWI_SIM
    return ESP_OK;
#else
    const int64_t start_ms = nowMs();
    tab5::IOExpander& io = tab5::IOExpander::getInstance();
    esp_err_t ret = io.init();
    if (ret != ESP_OK) {
        return ret;
    }
    ret = io.setWlanPower(true);
    if (ret != ESP_OK) {
        return ret;
    }
    ret = io.setWifiAntennaExternal(false);
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "Failed to set WiFi antenna: %s", esp_err_to_name(ret));
    }
    vTaskDelay(pdMS_TO_TICKS(20));
    // The transport of esp_hosted stays up. Its deinit and init do not make a clean cycle
    // on this version (the device aborts on the init after a power cut), and the transport
    // sees the chip come up through its interrupt.
    ESP_LOGI(TAG, "The WiFi chip has power (%lld ms)", static_cast<long long>(nowMs() - start_ms));
    return ESP_OK;
#endif
#else
    return ESP_OK;
#endif
}

void WiFiManager::powerOffModule() {
#if SCRIBE_WIFI_REMOTE
#if defined(CONFIG_SCRIBE_WOKWI_SIM) && CONFIG_SCRIBE_WOKWI_SIM
    // The simulator has no chip
#else
    tab5::IOExpander::getInstance().setWlanPower(false);
    ESP_LOGI(TAG, "The WiFi chip has no power");
#endif
#endif
}

esp_err_t WiFiManager::initWiFiStack() {
#if SCRIBE_WIFI_AVAILABLE
    esp_err_t ret = powerOnModule();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to power the WiFi chip: %s", esp_err_to_name(ret));
        return ret;
    }

    // Create default WiFi station interface
    sta_netif_ = esp_netif_create_default_wifi_sta();

    bool wifi_inited = false;
    bool wifi_handler_registered = false;
    auto cleanup = [&]() {
        if (wifi_handler_registered) {
            esp_event_handler_unregister(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler);
        }
        if (wifi_inited) {
            esp_wifi_deinit();
        }
        if (sta_netif_) {
            esp_netif_destroy_default_wifi(sta_netif_);
            sta_netif_ = nullptr;
        }
#if !CONFIG_BT_NIMBLE_ENABLED
        powerOffModule();
#endif
    };

    // Initialize WiFi with default config
    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    ret = esp_wifi_init(&cfg);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to init WiFi: %s", esp_err_to_name(ret));
        cleanup();
        return ret;
    }
    wifi_inited = true;

    // Set WiFi mode to station
    ret = esp_wifi_set_mode(WIFI_MODE_STA);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to set WiFi mode: %s", esp_err_to_name(ret));
        cleanup();
        return ret;
    }

    // Register event handlers
    ret = esp_event_handler_register(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler, this);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to register WiFi event handler: %s", esp_err_to_name(ret));
        cleanup();
        return ret;
    }
    wifi_handler_registered = true;

    ret = esp_event_handler_register(IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler, this);
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to register IP event handler: %s", esp_err_to_name(ret));
        cleanup();
        return ret;
    }

    stack_inited_.store(true);
    ESP_LOGI(TAG, "WiFi stack ready");
    return ESP_OK;
#else
    return ESP_ERR_NOT_SUPPORTED;
#endif
}

void WiFiManager::deinitWiFiStack() {
#if SCRIBE_WIFI_AVAILABLE
    esp_event_handler_unregister(WIFI_EVENT, ESP_EVENT_ANY_ID, &wifi_event_handler);
    esp_event_handler_unregister(IP_EVENT, IP_EVENT_STA_GOT_IP, &wifi_event_handler);

    esp_err_t ret = esp_wifi_deinit();
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "Failed to deinit WiFi: %s", esp_err_to_name(ret));
    }
    if (sta_netif_) {
        esp_netif_destroy_default_wifi(sta_netif_);
        sta_netif_ = nullptr;
    }
    stack_inited_.store(false);
    powerOffModule();
#endif
}

esp_err_t WiFiManager::setEnabled(bool enabled) {
#if SCRIBE_WIFI_AVAILABLE
    const bool was_enabled = enabled_.exchange(enabled);
    if (enabled == was_enabled) {
        return ESP_OK;
    }
    // The worker task does the work. The start of the chip takes time, and the stop takes
    // the transport down: neither can run on the UI task.
    Msg msg;
    msg.type = enabled ? Msg::Type::Start : Msg::Type::Stop;
    if (!post(msg)) {
        enabled_.store(was_enabled);
        return ESP_FAIL;
    }
    return ESP_OK;
#else
    (void)enabled;
    enabled_.store(false);
    return ESP_ERR_NOT_SUPPORTED;
#endif
}

esp_err_t WiFiManager::startWiFi() {
#if SCRIBE_WIFI_AVAILABLE
    if (!stack_inited_.load()) {
        esp_err_t ret = initWiFiStack();
        if (ret != ESP_OK) {
            enabled_.store(false);
            return ret;
        }
    }

    esp_err_t ret = esp_wifi_start();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to start WiFi: %s", esp_err_to_name(ret));
        enabled_.store(false);
#if !CONFIG_BT_NIMBLE_ENABLED
        deinitWiFiStack();
#endif
        return ret;
    }

    ESP_LOGI(TAG, "WiFi started");
    return ESP_OK;
#else
    return ESP_ERR_NOT_SUPPORTED;
#endif
}

esp_err_t WiFiManager::stopWiFi() {
#if SCRIBE_WIFI_AVAILABLE
    // The events that follow must not start a connection attempt.
    connect_requested_.store(false);
    clearPendingConfig();
    last_attempt_ms_.store(0);

    const bool was_connected = connected_.exchange(false);
    if (stack_inited_.load() && (was_connected || isAttemptActive())) {
        esp_wifi_disconnect();
    }
    link_up_.store(false);
    setTargetSsid("");

    esp_err_t ret = ESP_OK;
    if (stack_inited_.load()) {
        ret = esp_wifi_stop();
        if (ret != ESP_OK) {
            ESP_LOGW(TAG, "Failed to stop WiFi: %s", esp_err_to_name(ret));
        }
#if !CONFIG_BT_NIMBLE_ENABLED
        deinitWiFiStack();
#endif
    }

    if (was_connected) {
        notifyStatus(false, "");
    }

    ESP_LOGI(TAG, "WiFi stopped");
    return ret;
#else
    return ESP_OK;
#endif
}

bool WiFiManager::isAttemptActive() const {
    if (connected_.load()) {
        return true;
    }
    const int64_t last = last_attempt_ms_.load();
    return last != 0 && nowMs() - last < kAttemptWindowMs;
}

bool WiFiManager::isConnecting() const {
    return enabled_.load() && connect_requested_.load() && isAttemptActive();
}

std::string WiFiManager::getConnectingSSID() const {
    if (!isConnecting()) {
        return "";
    }
    return targetSsid();
}

bool WiFiManager::isScanning() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return scanning_;
}

std::string WiFiManager::getSSID() const {
    if (!connected_.load()) {
        return "";
    }
    return targetSsid();
}

esp_err_t WiFiManager::startScan(WiFiScanCallback callback) {
#if SCRIBE_WIFI_AVAILABLE
    if (!enabled_.load()) {
        ESP_LOGE(TAG, "WiFi is not enabled");
        return ESP_ERR_INVALID_STATE;
    }
    if (!stack_inited_.load()) {
        // The worker task powers the chip and starts the driver after `setEnabled(true)`.
        ESP_LOGW(TAG, "WiFi is starting. A scan is not possible now");
        return ESP_ERR_INVALID_STATE;
    }
    if (!callback) {
        return ESP_ERR_INVALID_ARG;
    }
    if (isConnecting()) {
        // A scan stops the attempt of the driver to connect.
        ESP_LOGW(TAG, "A scan is not possible during a connection attempt");
        return ESP_ERR_NOT_ALLOWED;
    }

    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (scanning_ && nowMs() - scan_started_ms_ < kStaleScanMs) {
            ESP_LOGW(TAG, "A scan is in progress");
            return ESP_ERR_NOT_ALLOWED;
        }
        // A scan does not need a disconnect. The station goes to the channels one after the
        // other and comes back to the channel of its network between them.
        scanning_ = true;
        scan_started_ms_ = nowMs();
        scan_callback_ = std::move(callback);
    }

    ESP_LOGI(TAG, "Starting WiFi scan...");
    esp_err_t ret = esp_wifi_scan_start(NULL, false);  // Don't block
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to start scan: %s", esp_err_to_name(ret));
        std::lock_guard<std::mutex> lock(mutex_);
        scanning_ = false;
        scan_callback_ = nullptr;
        return ret;
    }

    Msg msg;
    msg.type = Msg::Type::ScanStarted;
    post(msg);
    return ESP_OK;
#else
    (void)callback;
    return ESP_ERR_NOT_SUPPORTED;
#endif
}

esp_err_t WiFiManager::connect(const std::string& ssid, const std::string& password) {
#if SCRIBE_WIFI_AVAILABLE
    if (!enabled_.load()) {
        ESP_LOGE(TAG, "WiFi is not enabled");
        return ESP_ERR_INVALID_STATE;
    }
    const bool valid_password =
        password.empty() || (password.size() >= 8 && password.size() <= kMaxPasswordLength);
    if (ssid.empty() || ssid.size() > kMaxSSIDLength || !valid_password) {
        ESP_LOGW(TAG, "The network name or the password has an invalid length");
        return ESP_ERR_INVALID_ARG;
    }

    ESP_LOGI(TAG, "Connecting to '%s'...", ssid.c_str());

    // The worker task sets the network when it starts the attempt.
    {
        std::lock_guard<std::mutex> lock(mutex_);
        pending_ssid_ = ssid;
        pending_password_ = password;
        has_pending_config_ = true;
        target_ssid_ = ssid;
    }
    connect_requested_.store(true);

    Msg msg;
    msg.type = Msg::Type::Connect;
    if (!post(msg)) {
        clearPendingConfig();
        return ESP_FAIL;
    }
    return ESP_OK;
#else
    (void)ssid; (void)password;
    return ESP_ERR_NOT_SUPPORTED;
#endif
}

esp_err_t WiFiManager::disconnect() {
#if SCRIBE_WIFI_AVAILABLE
    if (!enabled_.load()) {
        return ESP_ERR_INVALID_STATE;
    }

    ESP_LOGI(TAG, "Disconnecting WiFi...");
    // The driver does not start an attempt again after this call.
    connect_requested_.store(false);
    clearPendingConfig();

    const bool was_connected = connected_.exchange(false);
    if (stack_inited_.load() && (was_connected || isAttemptActive())) {
        esp_err_t ret = esp_wifi_disconnect();
        if (ret != ESP_OK) {
            ESP_LOGW(TAG, "Disconnect failed: %s", esp_err_to_name(ret));
        }
    }
    link_up_.store(false);
    setTargetSsid("");

    if (was_connected) {
        notifyStatus(false, "");
    }

    return ESP_OK;
#else
    return ESP_ERR_NOT_SUPPORTED;
#endif
}

std::string WiFiManager::getMacAddress() const {
#if SCRIBE_WIFI_AVAILABLE
    uint8_t mac[6];
    esp_err_t ret = esp_wifi_get_mac(WIFI_IF_STA, mac);
    if (ret != ESP_OK) {
        return "";
    }

    char mac_str[18];
    snprintf(mac_str, sizeof(mac_str), "%02X:%02X:%02X:%02X:%02X:%02X",
             mac[0], mac[1], mac[2], mac[3], mac[4], mac[5]);
    return std::string(mac_str);
#else
    return std::string();
#endif
}

std::string WiFiManager::getIPAddress() const {
#if SCRIBE_WIFI_AVAILABLE
    if (!connected_.load()) {
        return "";
    }

    esp_netif_ip_info_t ip_info;
    esp_netif_t* netif = esp_netif_get_handle_from_ifkey("WIFI_STA_DEF");
    if (!netif) {
        return "";
    }

    esp_err_t ret = esp_netif_get_ip_info(netif, &ip_info);
    if (ret != ESP_OK) {
        return "";
    }

    // Convert IP to string
    char ip_str[16];
    snprintf(ip_str, sizeof(ip_str), IPSTR, IP2STR(&ip_info.ip));
    return std::string(ip_str);
#else
    return std::string();
#endif
}

void WiFiManager::handleWiFiEvent(int32_t event_id, void* event_data) {
#if SCRIBE_WIFI_AVAILABLE
    // This code runs on the event task of the system. It only changes the state and sends a
    // message to the worker task.
    switch (event_id) {
        case WIFI_EVENT_STA_START:
            ESP_LOGD(TAG, "WiFi station started");
            post(Msg{Msg::Type::StaStart});
            break;

        case WIFI_EVENT_STA_CONNECTED: {
            // The name in the event has no end mark. The event has the length of the name.
            auto* event = static_cast<wifi_event_sta_connected_t*>(event_data);
            const size_t len = std::min<size_t>(event->ssid_len, sizeof(event->ssid));
            ESP_LOGI(TAG, "Network accepted the device: %.*s", static_cast<int>(len),
                     reinterpret_cast<const char*>(event->ssid));
            setTargetSsid(std::string(reinterpret_cast<const char*>(event->ssid), len));
            link_up_.store(true);
            break;
        }

        case WIFI_EVENT_STA_DISCONNECTED: {
            auto* event = static_cast<wifi_event_sta_disconnected_t*>(event_data);
            ESP_LOGW(TAG, "Disconnected, reason %d", event->reason);
            // The event reports the end of a connection and the end of an attempt. It is the
            // only report of a failed attempt, thus the manager reports the change now.
            Msg msg;
            msg.type = Msg::Type::Disconnected;
            msg.was_connected = connected_.exchange(false);
            link_up_.store(false);
            post(msg);
            break;
        }

        case WIFI_EVENT_SCAN_DONE: {
            auto* event = static_cast<wifi_event_sta_scan_done_t*>(event_data);
            ESP_LOGI(TAG, "Scan done: status=%d, count=%d", event->status, event->number);
            Msg msg;
            msg.type = Msg::Type::ScanDone;
            msg.status = static_cast<uint8_t>(event->status);
            msg.count = event->number;
            post(msg);
            break;
        }

        default:
            break;
    }
#else
    (void)event_id;
    (void)event_data;
#endif
}

void WiFiManager::handleIPEvent(int32_t event_id, void* event_data) {
#if SCRIBE_WIFI_AVAILABLE
    if (event_id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t* event = (ip_event_got_ip_t*)event_data;
        ESP_LOGI(TAG, "Got IP: " IPSTR, IP2STR(&event->ip_info.ip));

        // The event also comes when the lease of the address is new. Only the first address
        // is a change of the status.
        if (!connected_.exchange(true)) {
            post(Msg{Msg::Type::GotIp});
        }
    }
#else
    (void)event_id;
    (void)event_data;
#endif
}

#if SCRIBE_WIFI_AVAILABLE
// C wrapper for event handler
static void wifi_event_handler(void* arg, esp_event_base_t event_base,
                                int32_t event_id, void* event_data) {
    WiFiManager* mgr = static_cast<WiFiManager*>(arg);

    if (event_base == WIFI_EVENT) {
        mgr->handleWiFiEvent(event_id, event_data);
    } else if (event_base == IP_EVENT) {
        mgr->handleIPEvent(event_id, event_data);
    }
}
#endif

bool WiFiManager::post(const Msg& msg) {
    if (!queue_) {
        ESP_LOGE(TAG, "The worker task is not available");
        return false;
    }
    // The event task of the system must not wait for a long time.
    if (xQueueSend(static_cast<QueueHandle_t>(queue_), &msg, pdMS_TO_TICKS(kPostWaitMs)) !=
        pdTRUE) {
        ESP_LOGE(TAG, "The worker queue is full. A WiFi message is lost");
        return false;
    }
    return true;
}

void WiFiManager::workerLoop(void* arg) {
    static_cast<WiFiManager*>(arg)->runWorker();
}

void WiFiManager::runWorker() {
#if SCRIBE_WIFI_AVAILABLE
    QueueHandle_t queue = static_cast<QueueHandle_t>(queue_);
    Msg msg;

    while (true) {
        // The worker task wakes for a message, for the end of the scan, or for the next
        // connection attempt.
        int64_t wake_ms = INT64_MAX;
        if (reconnect_pending_) {
            wake_ms = std::min(wake_ms, next_attempt_ms_);
        }
        if (isScanning() && scan_deadline_ms_ > 0) {
            wake_ms = std::min(wake_ms, scan_deadline_ms_);
        }

        bool got_message = false;
        if (wake_ms == INT64_MAX) {
            got_message = xQueueReceive(queue, &msg, portMAX_DELAY) == pdTRUE;
        } else {
            const int64_t wait_ms =
                std::clamp<int64_t>(wake_ms - nowMs(), 1, kMaxWorkerWaitMs);
            got_message = xQueueReceive(queue, &msg, pdMS_TO_TICKS(wait_ms)) == pdTRUE;
        }
        if (got_message) {
            processMessage(msg);
        }

        const int64_t now = nowMs();
        if (isScanning() && scan_deadline_ms_ > 0 && now >= scan_deadline_ms_) {
            ESP_LOGW(TAG, "The scan did not report in time. The scan is at an end");
            esp_wifi_scan_stop();
            finishScan(nullptr);
        }
        if (reconnect_pending_ && now >= next_attempt_ms_) {
            reconnect_pending_ = false;
            checkReconnect();
        }
    }
#else
    vTaskDelete(nullptr);
#endif
}

void WiFiManager::processMessage(const Msg& msg) {
#if SCRIBE_WIFI_AVAILABLE
    switch (msg.type) {
        case Msg::Type::ScanStarted:
            scan_deadline_ms_ = nowMs() + kScanTimeoutMs;
            break;

        case Msg::Type::ScanDone: {
            std::vector<WiFiNetwork> networks;
            if (isScanning()) {
                if (msg.status == 0) {
                    // The driver gives the networks with the strongest signal first.
                    uint16_t count = std::min(msg.count, kMaxScanNetworks);
                    if (count > 0 &&
                        esp_wifi_scan_get_ap_records(&count, s_scan_records) == ESP_OK) {
                        networks.reserve(count);
                        for (uint16_t i = 0; i < count; i++) {
                            networks.push_back({std::string(reinterpret_cast<const char*>(
                                                    s_scan_records[i].ssid)),
                                                s_scan_records[i].rssi,
                                                s_scan_records[i].authmode != WIFI_AUTH_OPEN});
                        }
                    }
                }
                // The driver allocated memory for the networks of the scan. A new scan or a
                // connection can fail when that memory is still in use.
                esp_wifi_clear_ap_list();
                scan_deadline_ms_ = 0;
                finishScan(msg.status == 0 ? &networks : nullptr);
            } else {
                // The scan was at an end before the report came.
                esp_wifi_clear_ap_list();
            }
            break;
        }

        case Msg::Type::Disconnected:
            // The event reports the end of a connection attempt.
            last_attempt_ms_.store(0);
            if (msg.was_connected) {
                notifyStatus(false, "");
            }
            if (!enabled_.load() || !connect_requested_.load()) {
                // The user or the app ended the connection.
                break;
            }
            if (hasPendingConfig()) {
                // `connect()` ended the old connection to set a new network. The driver is
                // free now.
                connectAttempt();
                break;
            }
            if (!msg.was_connected) {
                // The attempt failed. The device tries again after a wait.
                ESP_LOGW(TAG, "The connection attempt did not succeed");
                notifyStatus(false, targetSsid());
            }
            scheduleReconnect();
            break;

        case Msg::Type::GotIp:
            reconnect_pending_ = false;
            reconnect_delay_ms_ = kFirstReconnectDelayMs;
            notifyStatus(true, targetSsid());
            break;

        case Msg::Type::StaStart: {
            // The driver connects by itself to the network of the last connection. The
            // configuration of the driver has that network.
            wifi_config_t config = {};
            if (esp_wifi_get_config(WIFI_IF_STA, &config) != ESP_OK ||
                config.sta.ssid[0] == '\0') {
                break;
            }
            const size_t len = strnlen(reinterpret_cast<const char*>(config.sta.ssid),
                                       sizeof(config.sta.ssid));
            setTargetSsid(
                std::string(reinterpret_cast<const char*>(config.sta.ssid), len));
            ESP_LOGI(TAG, "The driver connects to the stored network '%s'",
                     targetSsid().c_str());
            connect_requested_.store(true);
            reconnect_delay_ms_ = kFirstReconnectDelayMs;
            // When the attempt of the driver does not report, try again after the window.
            last_attempt_ms_.store(nowMs());
            scheduleReconnect();
            break;
        }

        case Msg::Type::Connect:
            startRequestedConnection();
            break;

        case Msg::Type::Start:
            startWiFi();
            break;

        case Msg::Type::Stop:
            stopWiFi();
            reconnect_pending_ = false;
            finishScan(nullptr);
            break;
    }
#else
    (void)msg;
#endif
}

void WiFiManager::startRequestedConnection() {
#if SCRIBE_WIFI_AVAILABLE
    if (!hasPendingConfig() || !enabled_.load()) {
        return;
    }
    reconnect_pending_ = false;

    if (isAttemptActive()) {
        // The driver accepts a new network only when the old connection or the old attempt
        // ended.
        ESP_LOGI(TAG, "The old connection ends for the new network");
        esp_err_t ret = esp_wifi_disconnect();
        if (ret != ESP_OK) {
            ESP_LOGW(TAG, "The old connection did not end: %s", esp_err_to_name(ret));
        }
        // The event of the end starts the attempt in `processMessage()`. Wait for the event.
        const int64_t deadline = nowMs() + kStopConnectionWaitMs;
        while (hasPendingConfig() && enabled_.load()) {
            const int64_t wait_ms = deadline - nowMs();
            if (wait_ms <= 0) {
                // The event did not come. The old connection had time to end.
                ESP_LOGW(TAG, "No event for the end of the old connection. The attempt starts");
                break;
            }
            Msg msg;
            if (xQueueReceive(static_cast<QueueHandle_t>(queue_), &msg,
                              pdMS_TO_TICKS(wait_ms)) != pdTRUE) {
                break;
            }
            processMessage(msg);
        }
    }

    if (hasPendingConfig() && enabled_.load()) {
        connectAttempt();
    }
#endif
}

void WiFiManager::connectAttempt() {
#if SCRIBE_WIFI_AVAILABLE
    // `connect()` stores a network here. Use it one time.
    std::string new_ssid;
    std::string new_password;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (has_pending_config_) {
            has_pending_config_ = false;
            new_ssid = pending_ssid_;
            new_password = pending_password_;
            pending_password_.clear();
            pending_ssid_.clear();
        }
    }

    if (!new_ssid.empty()) {
        // The lengths are valid. `connect()` checked them. The struct is zero-initialized,
        // thus the password has its end mark.
        wifi_config_t config = {};
        memcpy(config.sta.ssid, new_ssid.data(), new_ssid.size());
        memcpy(config.sta.password, new_password.data(), new_password.size());
        new_password.clear();

        esp_err_t ret = esp_wifi_set_config(WIFI_IF_STA, &config);
        if (ret != ESP_OK) {
            // A new attempt with the same data has no chance.
            ESP_LOGE(TAG, "Failed to set WiFi config: %s", esp_err_to_name(ret));
            connect_requested_.store(false);
            notifyStatus(false, new_ssid);
            return;
        }
        setTargetSsid(new_ssid);
    }

    ESP_LOGI(TAG, "Connecting to '%s'...", targetSsid().c_str());
    last_attempt_ms_.store(nowMs());
    reconnect_pending_ = false;

    // The driver makes one attempt. It reports the end of the attempt with an event.
    esp_err_t ret = esp_wifi_connect();
    if (ret != ESP_OK) {
        ESP_LOGE(TAG, "Failed to connect: %s", esp_err_to_name(ret));
        last_attempt_ms_.store(0);
        if (connect_requested_.load()) {
            notifyStatus(false, targetSsid());
        }
        if (enabled_.load() && connect_requested_.load()) {
            // The driver can be busy for a short time. A new attempt can succeed then.
            scheduleReconnect();
        }
    }
#endif
}

void WiFiManager::scheduleReconnect() {
    const uint32_t delay =
        reconnect_delay_ms_ != 0 ? reconnect_delay_ms_ : kFirstReconnectDelayMs;
    next_attempt_ms_ = nowMs() + delay;
    reconnect_pending_ = true;
    reconnect_delay_ms_ = std::min(delay * 2, kMaxReconnectDelayMs);
}

void WiFiManager::checkReconnect() {
    if (!enabled_.load() || !connect_requested_.load() || connected_.load()) {
        reconnect_pending_ = false;
        return;
    }
    if (hasPendingConfig()) {
        // A network is waiting. `esp_wifi_connect()` was not successful before.
        connectAttempt();
        return;
    }
    const int64_t now = nowMs();
    if (link_up_.load()) {
        // The network accepted the device. The driver waits for an IP address. A new
        // attempt stops that wait.
        next_attempt_ms_ = now + kAttemptGraceMs;
        reconnect_pending_ = true;
        return;
    }
    if (isScanning()) {
        // A new attempt stops the scan.
        next_attempt_ms_ = now + kScanBlocksReconnectMs;
        reconnect_pending_ = true;
        return;
    }
    const int64_t since_attempt = last_attempt_ms_.load();
    if (since_attempt != 0 && now - since_attempt < kAttemptGraceMs) {
        // The last attempt started a short time ago. Its event can still come.
        next_attempt_ms_ = now + (kAttemptGraceMs - (now - since_attempt));
        reconnect_pending_ = true;
        return;
    }
    // The driver tries a connection only one time. Try again.
    connectAttempt();
}

void WiFiManager::finishScan(const std::vector<WiFiNetwork>* networks) {
    WiFiScanCallback callback;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!scanning_) {
            return;
        }
        scanning_ = false;
        callback = std::move(scan_callback_);
        scan_callback_ = nullptr;
    }
    scan_deadline_ms_ = 0;
    if (callback) {
        callback(networks ? *networks : std::vector<WiFiNetwork>());
    }
}

void WiFiManager::setStatusCallback(WiFiStatusCallback callback) {
    std::lock_guard<std::mutex> lock(mutex_);
    status_callback_ = std::move(callback);
}

void WiFiManager::notifyStatus(bool connected, const std::string& ssid) {
    WiFiStatusCallback callback;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        callback = status_callback_;
    }
    if (callback) {
        callback(connected, ssid);
    }
}

std::string WiFiManager::targetSsid() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return target_ssid_;
}

void WiFiManager::setTargetSsid(const std::string& ssid) {
    std::lock_guard<std::mutex> lock(mutex_);
    target_ssid_ = ssid;
}

bool WiFiManager::hasPendingConfig() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return has_pending_config_;
}

void WiFiManager::clearPendingConfig() {
    std::lock_guard<std::mutex> lock(mutex_);
    has_pending_config_ = false;
    pending_password_.clear();
}
