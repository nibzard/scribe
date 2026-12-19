#pragma once

#include <lvgl.h>
#include <string>
#include <functional>
#include "key_event.h"
#include "wifi_manager.h"

// WiFi settings screen - Enable/disable WiFi, show connection status
class ScreenWiFi {
public:
    using BackCallback = std::function<void()>;
    using ToggleCallback = std::function<void(bool enabled)>;
    using ScanCallback = std::function<void()>;
    // The callback starts a connection. It returns false when the connection cannot start.
    using ConnectCallback = std::function<bool(const std::string& ssid, const std::string& password)>;

    ScreenWiFi();
    ~ScreenWiFi();

    void init();
    void show();
    void hide();

    void setBackCallback(BackCallback cb) { back_cb_ = cb; }
    void setToggleCallback(ToggleCallback cb) { toggle_cb_ = cb; }
    void setScanCallback(ScanCallback cb) { scan_cb_ = cb; }
    void setConnectCallback(ConnectCallback cb) { connect_cb_ = cb; }

    // `ssid` is the name of the connected network. `connecting_ssid` is the name of the
    // network of the connection attempt that runs.
    void updateStatus(bool enabled, bool connected, const char* ssid = nullptr,
                      const char* connecting_ssid = nullptr);
    void setNetworks(const std::vector<WiFiNetwork>& networks);
    void setScanning(bool scanning);
    bool handleKeyEvent(const KeyEvent& event);

private:
    struct ButtonData {
        ScreenWiFi* screen = nullptr;
        int index = 0;
    };

    lv_obj_t* screen_ = nullptr;
    lv_obj_t* title_label_ = nullptr;
    lv_obj_t* status_label_ = nullptr;
    lv_obj_t* wifi_switch_ = nullptr;
    lv_obj_t* on_label_ = nullptr;
    lv_obj_t* back_btn_ = nullptr;
    lv_obj_t* ssid_label_ = nullptr;
    lv_obj_t* scan_btn_ = nullptr;
    lv_obj_t* scan_label_ = nullptr;
    lv_obj_t* list_ = nullptr;
    lv_obj_t* password_overlay_ = nullptr;
    lv_obj_t* password_title_ = nullptr;
    lv_obj_t* password_value_ = nullptr;
    lv_obj_t* password_hint_ = nullptr;

    BackCallback back_cb_;
    ToggleCallback toggle_cb_;
    ScanCallback scan_cb_;
    ConnectCallback connect_cb_;

    bool wifi_enabled_ = false;
    bool wifi_connected_ = false;
    bool scanning_ = false;
    std::string connected_ssid_;
    std::string connecting_ssid_;
    bool password_visible_ = false;
    int selected_index_ = 0;
    std::string pending_ssid_;
    std::string password_;
    std::vector<WiFiNetwork> networks_;
    std::vector<lv_obj_t*> buttons_;
    std::vector<ButtonData> button_data_;

    void createWidgets();
    void toggleWiFi(lv_obj_t* obj, lv_event_t* event);
    void rebuildList();
    // Set the line with the state of the connection from the state of the screen
    void updateConnectionLabel();
    void updateSelection();
    void moveSelection(int delta);
    void selectCurrent();
    void requestScan();
    void showPasswordPrompt(const std::string& ssid);
    void hidePasswordPrompt();
    void appendPasswordText(const std::string& text);
    void backspacePassword();
    void updatePasswordLabel();
};
