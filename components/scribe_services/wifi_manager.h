// WiFi manager. Three kinds of tasks call this class:
// - the UI task calls `setEnabled()`, `startScan()` and `connect()`,
// - the event task of the system calls `handleWiFiEvent()` and `handleIPEvent()`. They only
//   change the state and send a message to the worker task,
// - the worker task of this class runs the logic, the connection attempts, and the callbacks.
// The class guards the data that these tasks share.
#pragma once
#include <atomic>
#include <cstdint>
#include <mutex>

#include <esp_err.h>
#include "sdkconfig.h"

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
#include <functional>
#include <string>
#include <vector>

// WiFi network info
struct WiFiNetwork {
    std::string ssid;
    int rssi;           // Signal strength
    bool secure;        // Whether password required
};

// WiFi status callback. `connected` is true when the device has an IP address. When a
// connection attempt fails, `connected` is false and `ssid` is the name of the network.
// When a connection ends, `connected` is false and `ssid` is empty.
// The callback runs on the UI task or on the worker task of the Wi-Fi manager.
// It must not call the functions of this class.
using WiFiStatusCallback = std::function<void(bool connected, const std::string& ssid)>;

// WiFi scan callback. The callback runs one time, on the worker task of the Wi-Fi manager.
// An empty list means that the scan found no network or that the scan failed.
// It must not call the functions of this class.
using WiFiScanCallback = std::function<void(const std::vector<WiFiNetwork>& networks)>;

// WiFi manager - handles WiFi connectivity (MVP3 feature)
// Based on SPECS.md section 6.6 - Wi-Fi bring-up
// Opportunistic WiFi: offline is normal, connection is bonus
class WiFiManager {
public:
    static WiFiManager& getInstance();

    // Start the worker. NimBLE builds also initialize the shared C6 at boot.
    esp_err_t init();

    // The worker starts and stops WiFi. Only WiFi-only builds power down the C6.
    esp_err_t setEnabled(bool enabled);

    // Check if WiFi is enabled
    bool isEnabled() const { return enabled_.load(); }

    // True while the WiFi chip has power and the driver is ready
    bool isPowered() const { return stack_inited_.load(); }

    // Check if the device has an IP address
    bool isConnected() const { return connected_.load(); }

    // A connection attempt started a short time ago and did not end, or the network accepted
    // the device and the driver waits for an IP address. A scan is not possible at that time.
    bool isConnecting() const;

    // A scan runs and its callback did not get a result until now
    bool isScanning() const;

    // The name of the network of the connection attempt that runs. The result is empty
    // when the device does not connect.
    std::string getConnectingSSID() const;

    // Get the name of the connected network. The result is empty when the device is not
    // connected.
    std::string getSSID() const;

    // Start a scan for networks. The result comes with the callback. The device does not
    // need to disconnect for the scan. The scan ends after a timeout when the driver does
    // not report.
    //  - ESP_ERR_INVALID_STATE: WiFi is off
    //  - ESP_ERR_NOT_ALLOWED: a scan runs, or the device connects to a network
    //  - other codes: the driver did not start the scan
    esp_err_t startScan(WiFiScanCallback callback);

    // Connect to network. The name has 1 to 32 bytes. The password has 8 to 63 bytes, or it
    // is empty for a network without a password. The result comes with the status callback.
    // The driver keeps the network, and it connects to the network after the next start.
    // When a connection attempt does not end with an event, the device tries again after a
    // wait that doubles each time (2 seconds to 5 minutes).
    //  - ESP_ERR_INVALID_STATE: WiFi is off
    //  - ESP_ERR_INVALID_ARG: the name or the password has an invalid length
    esp_err_t connect(const std::string& ssid, const std::string& password);

    // Register status change callback
    void setStatusCallback(WiFiStatusCallback callback);

    // The address of the device on a Wi-Fi network (the MAC address). The worker task reads
    // it from the chip when the driver starts, thus the call does not wait for the chip. The
    // result is empty while the Wi-Fi is off.
    std::string getMacAddress() const;

    // Get IP address (empty if not connected)
    std::string getIPAddress() const;

    // Internal event handlers (public for C wrapper access). They run on the event task of
    // the system.
    void handleWiFiEvent(int32_t event_id, void* event_data);
    void handleIPEvent(int32_t event_id, void* event_data);

private:
    WiFiManager() = default;
    ~WiFiManager() = default;

    // A message for the worker task
    struct Msg {
        enum class Type : uint8_t {
            ScanStarted,    // `startScan()` started a scan
            ScanDone,       // the driver reports the end of a scan
            Disconnected,   // a connection or a connection attempt ended
            GotIp,          // the device has an IP address
            StaStart,       // the driver started the station
            Connect,        // `connect()` got a network
            Start,          // `setEnabled(true)`: power the chip and start the driver
            Stop            // `setEnabled(false)`: stop WiFi and keep shared Bluetooth available
        };
        Type type;
        // ScanDone: status of the scan (0 is a success)
        uint8_t status = 0;
        // ScanDone: number of networks that the driver found
        uint16_t count = 0;
        // Disconnected: the device had an IP address before the event
        bool was_connected = false;
    };

    std::atomic<bool> enabled_{false};
    std::atomic<bool> connected_{false};
    // The network accepted the device. An IP address can still be missing.
    std::atomic<bool> link_up_{false};
    // The user selected a network, thus the device must stay connected to it
    std::atomic<bool> connect_requested_{false};
    // Time of the last start of a connection attempt, in milliseconds. 0: no attempt.
    std::atomic<int64_t> last_attempt_ms_{0};
    // `init()` ran without error
    bool initialized_ = false;
    // The chip has power and the driver is ready
    std::atomic<bool> stack_inited_{false};

    // Guards the members that follow
    mutable std::mutex mutex_;
    bool scanning_ = false;
    int64_t scan_started_ms_ = 0;
    bool has_pending_config_ = false;
    std::string pending_ssid_;
    std::string pending_password_;
    // The network of the current connection or attempt
    std::string target_ssid_;
    WiFiScanCallback scan_callback_;
    // The MAC address of the device, from the start of the driver. Empty while the Wi-Fi is off.
    std::string mac_address_;
    WiFiStatusCallback status_callback_;

    // The worker task. The members that follow belong to the worker task only, thus they
    // need no guard. The type is `QueueHandle_t`.
    void* queue_ = nullptr;
    bool reconnect_pending_ = false;
    int64_t next_attempt_ms_ = 0;
    uint32_t reconnect_delay_ms_ = 0;
    int64_t scan_deadline_ms_ = 0;
    // The station interface of the driver. The type is `esp_netif_t*`.
    void* sta_netif_ = nullptr;

    // Give the chip power and start the transport to it
    esp_err_t powerOnModule();

    // Stop the transport and remove the power of the chip
    void powerOffModule();

    // Power the chip, then start the network interface and the driver. The worker task
    // calls the function when the stack is down.
    esp_err_t initWiFiStack();

    // Stop the driver, destroy the network interface, and power the chip off. The worker
    // task calls the function.
    void deinitWiFiStack();

    // Start the driver. The worker task calls the function: the start of the chip takes
    // time.
    esp_err_t startWiFi();

    // Stop the driver and power the chip off. The worker task calls the function.
    esp_err_t stopWiFi();

    // Reads the MAC address through the driver. The call waits for the chip: only the worker
    // task makes it, after the start of the driver.
    std::string readMacAddress() const;

    // A connection attempt started less than `kAttemptWindowMs` ago and did not report, or
    // a connection exists
    bool isAttemptActive() const;

    // Send a message to the worker task. The result is false when the message is lost.
    bool post(const Msg& msg);

    static void workerLoop(void* arg);
    void runWorker();
    void processMessage(const Msg& msg);
    // `connect()` got a network. The worker task starts the attempt.
    void startRequestedConnection();

    // Start a connection attempt. When `connect()` stored a network, the function sets that
    // network first.
    void connectAttempt();

    // The worker task tries the connection again after the current wait
    void scheduleReconnect();

    // The wait is over: start the next connection attempt, or wait more
    void checkReconnect();

    // End the scan. `networks` is the result, or nullptr when the scan failed.
    void finishScan(const std::vector<WiFiNetwork>* networks);

    // Run the status callback
    void notifyStatus(bool connected, const std::string& ssid);

    std::string targetSsid() const;
    void setTargetSsid(const std::string& ssid);
    bool hasPendingConfig() const;
    void clearPendingConfig();
};
