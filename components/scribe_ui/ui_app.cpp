#include "ui_app.h"
#include "display_driver.h"
#include "mipi_dsi_display.h"
#include "touch_gt911.h"
#include "touch_st7123.h"
#include "../scribe_export/export_sd.h"
#include "../scribe_export/send_to_computer.h"
#include "../scribe_export/send_outcome.h"
#include "../scribe_input/keyboard_host.h"
#include "../scribe_input/keymap.h"
#include "../scribe_utils/string_utils.h"
#include "../scribe_utils/localization.h"
#include "ui_screens/screen_editor.h"
#include "ui_screens/screen_menu.h"
#include "ui_screens/screen_projects.h"
#include "ui_screens/screen_export.h"
#include "ui_screens/screen_settings.h"
#include "ui_screens/screen_help.h"
#include "ui_screens/screen_recovery.h"
#include "ui_screens/screen_new_project.h"
#include "ui_screens/screen_find.h"
#include "ui_screens/screen_first_run.h"
#include "ui_screens/screen_diagnostics.h"
#include "ui_screens/screen_advanced.h"
#include "ui_screens/screen_storage.h"
#include "ui_screens/screen_usb_storage.h"
#include "ui_screens/screen_wifi.h"
#include "ui_screens/screen_bluetooth.h"
#include "ui_screens/screen_backup.h"
#include "ui_screens/screen_ai.h"
#include "ui_screens/screen_ai_prompt.h"
#include "ui_screens/screen_magic_bar.h"
#include "ui_screens/dialog_power_off.h"
#include "ui_screens/dialog_backup.h"
#include "ui_screens/confirm_dialog.h"
#include "theme/theme.h"
#include "editor_core.h"
#include "project_library.h"
#include "storage_manager.h"
#include "file_utils.h"
#include "recovery.h"
#include "session_state.h"
#include "settings_store.h"
#include "../scribe_services/battery.h"
#include "../scribe_services/ai_assist.h"
#include "../scribe_services/github_backup.h"
#include "../scribe_services/imu_manager.h"
#include "../scribe_services/power_manager.h"
#include "../scribe_services/rtc_time.h"
#include "../scribe_services/wifi_manager.h"
#include "sdkconfig.h"
#include <esp_log.h>
#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>
#include <freertos/task.h>
#include "esp_lvgl_port.h"
#include <lvgl.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>
#include <ctime>
#include <new>
#include <esp_system.h>
#include <esp_timer.h>
#include <sys/stat.h>
#include <unistd.h>

static const char* TAG = "SCRIBE_UI";

namespace {
constexpr float kImuOrientationMinTiltG = 0.35f;
constexpr float kImuOrientationMinDeltaG = 0.15f;
constexpr bool kImuPortraitPositiveIsUpright = true;
constexpr bool kImuLandscapePositiveIsUpright = false;
// The settings file is written this time after the last change of a setting. A key that
// repeats changes a setting every 35 ms.
constexpr uint32_t kSettingsWriteDelayMs = 1000;

// The message for the user about an error of the AI service
const char* aiErrorText(AIError error) {
    Strings& strings = Strings::getInstance();
    switch (error) {
        case AIError::AUTH:
            return strings.get("ai.error_auth");
        case AIError::RATE_LIMITED:
            return strings.get("ai.error_busy");
        case AIError::OFFLINE:
            return strings.get("ai.offline");
        case AIError::DISABLED:
        case AIError::NO_KEY:
            return strings.get("ai.disabled_hint");
        default:
            return strings.get("ai.error");
    }
}

bool getImuOrientation(MIPIDSI::Orientation& orientation) {
    ImuManager& imu = ImuManager::getInstance();
    if (!imu.isAvailable() || !imu.hasSample()) {
        return false;
    }

    ImuSample sample = imu.getSample();
    float ax = sample.accel_x;
    float ay = sample.accel_y;
    float abs_x = std::fabs(ax);
    float abs_y = std::fabs(ay);

    if (abs_x < kImuOrientationMinTiltG && abs_y < kImuOrientationMinTiltG) {
        return false;
    }
    if (std::fabs(abs_x - abs_y) < kImuOrientationMinDeltaG) {
        return false;
    }

    // Map IMU tilt to display orientation (Tab5 axes are rotated).
    // DO NOT revert to abs_x>abs_y => LANDSCAPE; that is wrong on this device.
    if (abs_x > abs_y) {
        bool upright = ax >= 0.0f;
        if (!kImuPortraitPositiveIsUpright) {
            upright = !upright;
        }
        orientation = upright ? MIPIDSI::Orientation::PORTRAIT
                              : MIPIDSI::Orientation::PORTRAIT_INVERTED;
    } else {
        bool upright = ay >= 0.0f;
        if (!kImuLandscapePositiveIsUpright) {
            upright = !upright;
        }
        orientation = upright ? MIPIDSI::Orientation::LANDSCAPE
                              : MIPIDSI::Orientation::LANDSCAPE_INVERTED;
    }
    return true;
}

// True when the key can change the text of the editor
bool keyCanEditText(const KeyEvent& event) {
    if (event.key == KeyEvent::Key::ENTER || event.key == KeyEvent::Key::TAB ||
        event.key == KeyEvent::Key::BACKSPACE || event.key == KeyEvent::Key::DELETE) {
        return true;
    }
    if (event.ctrl || event.meta) {
        return event.key == KeyEvent::Key::V || event.key == KeyEvent::Key::X ||
               event.key == KeyEvent::Key::Z || event.key == KeyEvent::Key::Y;
    }
    return event.isPrintable() && !event.alt;
}

constexpr bool sameText(const char* a, const char* b) {
    while (*a != '\0' && *a == *b) {
        ++a;
        ++b;
    }
    return *a == *b;
}

// The strings replace a check mark with this symbol. The symbol must be the symbol of LVGL.
static_assert(sameText(kCheckMarkSymbol, LV_SYMBOL_OK),
              "kCheckMarkSymbol is not LV_SYMBOL_OK. Update it in localization.h.");

int normalizeAutosaveIntervalSetting(int value) {
    constexpr size_t kIntervalCount =
        sizeof(SettingsDefaults::kAutosaveIntervalOptions) /
        sizeof(SettingsDefaults::kAutosaveIntervalOptions[0]);
    for (size_t i = 0; i < kIntervalCount; ++i) {
        if (SettingsDefaults::kAutosaveIntervalOptions[i] == value) {
            return value;
        }
    }
    return SettingsDefaults::kAutosaveIntervalDefault;
}

int stepAutosaveIntervalSetting(int current, int delta) {
    constexpr size_t kIntervalCount =
        sizeof(SettingsDefaults::kAutosaveIntervalOptions) /
        sizeof(SettingsDefaults::kAutosaveIntervalOptions[0]);
    if (kIntervalCount == 0) {
        return SettingsDefaults::kAutosaveIntervalDefault;
    }
    int index = 0;
    for (size_t i = 0; i < kIntervalCount; ++i) {
        if (SettingsDefaults::kAutosaveIntervalOptions[i] == current) {
            index = static_cast<int>(i);
            break;
        }
    }
    int next = index + delta;
    while (next < 0) {
        next += static_cast<int>(kIntervalCount);
    }
    next = next % static_cast<int>(kIntervalCount);
    return SettingsDefaults::kAutosaveIntervalOptions[next];
}

// The text of the message of a send that ended (`SendMessage` in send_outcome.h)
std::string sendResultText(SendMessage message, const SendResult& result) {
    Strings& strings = Strings::getInstance();
    switch (message) {
        case SendMessage::Stopped:
            return strings.format("export.send_stopped", {{"sent", std::to_string(result.sent)},
                                                          {"total", std::to_string(result.total)}});
        case SendMessage::DonePartly:
            return strings.format("export.send_done_partial",
                                  {{"count", std::to_string(result.unsupported)}});
        case SendMessage::NoHost:
            return strings.get("export.send_no_host");
        case SendMessage::Failed:
            return strings.get("export.failed");
        case SendMessage::None:
            break;
    }
    return std::string();
}
}  // namespace

struct UIApp::WiFiEvent {
    enum class Type {
        ScanResults,
        Status
    };
    Type type;
    bool connected = false;
    std::string ssid;
    std::vector<WiFiNetwork> networks;
};

// LVGL tick task
static void lvgl_tick_task(void* arg) {
    while (true) {
        vTaskDelay(pdMS_TO_TICKS(5));
        lv_tick_inc(5);
    }
}

UIApp& UIApp::getInstance() {
    static UIApp instance;
    return instance;
}

esp_err_t UIApp::init() {
    ESP_LOGI(TAG, "Initializing UI...");

    lvgl_ready_ = false;
#if defined(CONFIG_SCRIBE_WOKWI_SIM) && CONFIG_SCRIBE_WOKWI_SIM
    lv_init();
    lvgl_ready_ = true;
#endif

    ai_event_queue_ = xQueueCreate(64, sizeof(AIEvent*));
    if (!ai_event_queue_) {
        ESP_LOGE(TAG, "Failed to create the AI event queue; the AI suggestions are off");
    }

    wifi_event_queue_ = xQueueCreate(8, sizeof(WiFiEvent*));
    if (!wifi_event_queue_) {
        ESP_LOGW(TAG, "Failed to create WiFi event queue; WiFi UI updates may be delayed");
    }

    ui_call_queue_ = xQueueCreate(16, sizeof(std::function<void()>*));
    if (!ui_call_queue_) {
        ESP_LOGW(TAG, "Failed to create the UI call queue");
    }

    // Try to initialize MIPI-DSI display first
    // Configure for common TFT panels via SPI (MIPI-DSI requires specific hardware)
#if defined(CONFIG_SCRIBE_WOKWI_SIM) && CONFIG_SCRIBE_WOKWI_SIM
    MIPIDSI::DisplayConfig dsi_config = {
        .panel = MIPIDSI::PanelType::ILI9341,   // Wokwi SPI TFT
        .width = 320,                           // Landscape layout
        .height = 240,
        .fps = 60,
        .use_spi = true,
        .spi_freq_mhz = 40,
        .dc_pin = GPIO_NUM_4,
        .reset_pin = GPIO_NUM_5,
        .cs_pin = GPIO_NUM_15,
        .backlight_pin = GPIO_NUM_16,
        .rgb565_byte_swap = true
    };
#else
    MIPIDSI::DisplayConfig dsi_config = {
        .panel = MIPIDSI::PanelType::ST7123,    // Tab5 MIPI-DSI panel
        .width = 720,
        .height = 1280,
        .fps = 60,
        .use_spi = false,
        .spi_freq_mhz = 0,
        .dc_pin = GPIO_NUM_NC,
        .reset_pin = GPIO_NUM_NC,
        .cs_pin = GPIO_NUM_NC,
        .backlight_pin = GPIO_NUM_22,
        .rgb565_byte_swap = false
    };
#endif

    esp_err_t ret = MIPIDSI::init(dsi_config);
    if (ret == ESP_OK) {
        ESP_LOGI(TAG, "MIPI-DSI display initialized successfully");
        lvgl_port_enabled_ = MIPIDSI::usesLvglPort();
        if (lvgl_port_enabled_) {
            lvgl_ready_ = true;
        }
        writeBacklight(50);

#if !defined(CONFIG_SCRIBE_WOKWI_SIM) || !CONFIG_SCRIBE_WOKWI_SIM
        auto attach_touch = [&](lv_indev_read_cb_t read_cb) {
            lv_indev_t* indev = lv_indev_create();
            lv_indev_set_type(indev, LV_INDEV_TYPE_POINTER);
            lv_indev_set_read_cb(indev, read_cb);
            lv_indev_set_display(indev, MIPIDSI::getLVGLDisplay());
            // The menu must be reachable before a keyboard is paired. An arrow of the
            // first-run screen is a button: a long press on it stays on that screen.
            lv_indev_add_event_cb(indev, [](lv_event_t* event) {
                auto* app = static_cast<UIApp*>(lv_event_get_user_data(event));
                const bool on_arrow = app->current_screen_ == ScreenType::FirstRun &&
                                      app->first_run_screen_ &&
                                      app->first_run_screen_->isArrow(lv_indev_get_active_obj());
                if ((app->current_screen_ == ScreenType::Editor ||
                     app->current_screen_ == ScreenType::FirstRun) &&
                    !on_arrow) {
                    app->runOnUi([app]() {
                        const bool has_keyboard =
                            app->keyboard_connected_ || KeyboardHost::getInstance().isConnected();
                        if (BleKeyboard::available && !has_keyboard) app->showBluetooth();
                        else app->showMenu();
                    });
                }
            }, LV_EVENT_LONG_PRESSED, this);
            // A touch is an activity of the user. It resets the auto-sleep timer.
            lv_indev_add_event_cb(
                indev,
                [](lv_event_t* e) {
                    UIApp* app = static_cast<UIApp*>(lv_event_get_user_data(e));
                    if (!app) {
                        return;
                    }
#if CONFIG_SCRIBE_DIM_DOZE
                    // In Doze the screen is dark. The touch turns the backlight on, and it
                    // does not click the object under the finger: the object does not get the
                    // press, and the touch ends without a click. This is an event of the input
                    // device. There `lv_indev_active()` is the input device, and
                    // `lv_event_get_indev()` is the object under the finger: a call of
                    // `lv_indev_wait_release()` with that value writes into the object.
                    if (app->isInDoze()) {
                        lv_indev_stop_processing(lv_indev_active());
                        lv_indev_wait_release(lv_indev_active());
                    }
#endif
                    app->noteUserInput();
#if CONFIG_SCRIBE_DIM_DOZE
                    // The backlight returns to the level of the user now, not at the next tick.
                    app->runOnUi([app]() { app->applyIdleBacklight(); });
#endif
                },
                LV_EVENT_PRESSED, this);
        };

        bool touch_ready = false;
        TouchST7123& st_touch = TouchST7123::getInstance();
        if (st_touch.init(dsi_config.width, dsi_config.height) == ESP_OK) {
            attach_touch(TouchST7123::lvglReadCb);
            touch_ready = true;
        }

        if (!touch_ready) {
            TouchGT911& gt_touch = TouchGT911::getInstance();
            if (gt_touch.init(dsi_config.width, dsi_config.height) == ESP_OK) {
                attach_touch(TouchGT911::lvglReadCb);
                touch_ready = true;
            }
        }

        if (!touch_ready) {
            ESP_LOGW(TAG, "Touch controller init failed");
        }
#endif
    } else {
#if !defined(CONFIG_SCRIBE_WOKWI_SIM) || !CONFIG_SCRIBE_WOKWI_SIM
        // The device has one display, so there is no fallback. lvgl_port_init() succeeded
        // before the panel failed, thus the port task runs: stop it. app_main does not start
        // the UI tasks after this error, so nothing uses LVGL from here on.
        ESP_LOGE(TAG, "MIPI-DSI display init failed: %s", esp_err_to_name(ret));
        MIPIDSI::deinitLvglPort();
        return ESP_FAIL;
#else
        ESP_LOGW(TAG, "MIPI-DSI display init failed: %s", esp_err_to_name(ret));
        ESP_LOGI(TAG, "Falling back to generic display driver");
        if (!lvgl_ready_) {
            lv_init();
            lvgl_ready_ = true;
        }

        // Fallback to generic display driver (for simulation/testing)
        DisplayDriver::DisplayConfig disp_config = {
            .width = 320,
            .height = 240,
            .rotation = 0,
            .double_buffer = true,
            .buffer_size = 0
        };

        ret = DisplayDriver::init(disp_config);
        if (ret != ESP_OK) {
            // Without a display, LVGL has no screen. As on the device, app_main does not
            // start the UI tasks after this error.
            ESP_LOGE(TAG, "The display fallback failed: %s", esp_err_to_name(ret));
            return ESP_FAIL;
        }
        ESP_LOGI(TAG, "Headless display fallback initialized");
#endif
    }

    // Load settings and theme
    SettingsStore& settings_store = SettingsStore::getInstance();
    settings_store.init();
    settings_store.load(settings_);
    // A settings file of an older firmware can have a size that the fonts do not have. The
    // editor shows the nearest size: the setting, the row of the setting, and the report of the
    // diagnostics say that size.
    settings_.font_size = Theme::nearestEditorFontSize(settings_.font_size);
    PowerManager::getInstance().setWakeCallback([this]() {
        writeBacklight(settings_.brightness);
    });

    bool lvgl_locked = false;
    if (lvgl_port_enabled_) {
        lvgl_locked = lvgl_port_lock(0);
    }
    applyDisplayOrientation();
    Theme::setUiScalePercent(settings_.ui_scale);
    Theme::applyTheme(settings_.theme_id.c_str());

    // Apply keyboard layout from settings
    setKeyboardLayout(intToLayout(settings_.keyboard_layout));

    // Load UI strings (SD override, then bundled assets)
    std::string strings_path = std::string(SCRIBE_BASE_PATH) + "/strings/en.json";
    Strings::getInstance().init(strings_path.c_str(), "assets/strings/en.json");

    // Initialize services. The main app started the cloud backup before the UI.
    GitHubBackup& backup = GitHubBackup::getInstance();
    backup.setStatusCallback([this](BackupStatus) {
        // The function runs on the task of the backup. Only the UI task calls LVGL.
        runOnUi([this]() {
            updateBackupScreen();
            if (hud_visible_) {
                updateHUD();
            }
        });
    });
    WiFiManager& wifi = WiFiManager::getInstance();
    wifi.init();
    wifi.setStatusCallback([this](bool connected, const std::string& ssid) {
        WiFiEvent* event = new WiFiEvent();
        event->type = WiFiEvent::Type::Status;
        event->connected = connected;
        event->ssid = ssid;
        enqueueWiFiEvent(event);
    });

    // Initialize screens
    editor_screen_ = new ScreenEditor();
    editor_screen_->init();
    editor_screen_->warning_action = [this](bool retry) {
        runOnUi([this, retry]() {
            if (!isEditorActive()) return;
            if (isRecoveryPending() && !recovery_in_flight_) {
                showRecovery();
            } else if (!retry || !StorageManager::getInstance().isMounted()) {
                showStorage();
            } else if (current_project_id_.empty()) {
                ensureProjectForLooseText();
            } else if (save_request_cb_ && !saving_) {
                save_request_cb_();
            }
        });
    };

    menu_screen_ = new ScreenMenu();
    menu_screen_->init();

    projects_screen_ = new ScreenProjects();
    projects_screen_->init();

    new_project_screen_ = new ScreenNewProject();
    new_project_screen_->init();

    export_screen_ = new ScreenExport();
    export_screen_->init();

    settings_screen_ = new ScreenSettings();
    settings_screen_->init();

    // Help screen is heavy; lazy-init on first use to avoid boot stalls.

    recovery_screen_ = new ScreenRecovery();
    recovery_screen_->init();

    first_run_screen_ = new ScreenFirstRun();
    first_run_screen_->init();

    find_bar_ = new ScreenFind();
    find_bar_->init();

    diagnostics_screen_ = new ScreenDiagnostics();
    diagnostics_screen_->init();

    advanced_screen_ = new ScreenAdvanced();
    advanced_screen_->init();

    storage_screen_ = new ScreenStorage();
    storage_screen_->init();

    usb_storage_screen_ = new ScreenUsbStorage();
    usb_storage_screen_->init();

    wifi_screen_ = new ScreenWiFi();
    wifi_screen_->init();

    backup_screen_ = new ScreenBackup();
    backup_screen_->init();

    // The dialogs of the backup are on the top layer. They make their parts when they open.
    token_dialog_ = new TokenInputDialog();
    repo_dialog_ = new RepoConfigDialog();
    backup_confirm_dialog_ = new ConfirmDialog();
    env_delete_dialog_ = new ConfirmDialog();

    // AI screens are lazy-initialized to avoid heavy UI setup on boot.

    power_off_dialog_ = new DialogPowerOff();
    power_off_dialog_->init();

    // Set up screen callbacks
    menu_screen_->setCloseCallback([this]() { showEditor(); });

    Strings& strings = Strings::getInstance();
    std::vector<MenuItem> menu_items = {
        {strings.get("menu.resume"), [this]() { showEditor(); }},
        {strings.get("menu.switch_project"), [this]() { showProjectSwitcher(); }},
        {strings.get("menu.new_project"), [this]() { showNewProject(); }},
        {strings.get("menu.find"), [this]() { showFind(); }},
        {strings.get("menu.export"), [this]() { showExport(); }},
        {strings.get("menu.settings"), [this]() { showSettings(); }},
        // The list of the layouts opens at once: a writer with a keyboard of another country
        // needs it before the first project.
        {strings.get("menu.keyboard_layout"), [this]() { showSettingsFor("keyboard_layout"); }},
        {strings.get("menu.help"), [this]() { showHelp(); }},
        {strings.get("menu.sleep"), [this]() {
             // The app saves the document before the device sleeps.
             if (sleep_request_cb_) {
                 sleep_request_cb_();
             } else {
                 PowerManager::getInstance().enterSleep();
             }
         }},
        {strings.get("menu.power_off"), [this]() { showPowerOffConfirmation(); }},
    };
    if (BleKeyboard::available) {
        // Bluetooth stays between Settings and Keyboard layout.
        menu_items.insert(menu_items.begin() + 6, MenuItem{strings.get("settings.bluetooth"),
                                                          [this]() { showBluetooth(); }});
    }
    menu_screen_->setItems(menu_items.data(), menu_items.size());

    projects_screen_->setCloseCallback([this]() { showMenu(); });
    projects_screen_->setOpenCallback([this](const std::string& id) {
        if (project_open_request_cb_) {
            project_open_request_cb_(id);
        } else {
            openProject(id);
        }
    });
    projects_screen_->setArchiveCallback([this](const std::string& id) {
        archiveProject(id);
    });

    new_project_screen_->setCreateCallback([this](const std::string& name) {
        createProject(name);
    });
    new_project_screen_->setCancelCallback([this]() {
        showMenu();
    });

    export_screen_->setCloseCallback([this]() { showEditor(); });
    export_screen_->setStopSendCallback([this]() { cancelSendToComputer(); });
    export_screen_->setExportCallback([this](const std::string& type) {
        handleExport(type);
    });

    settings_screen_->setCloseCallback([this]() { showEditor(); });
    settings_screen_->setSettingChangeCallback([this](const std::string& setting, int value, bool absolute,
                                                      const std::string& value_str) {
        changeSetting(setting, value, absolute, value_str);
    });
    settings_screen_->setNavigateCallback([this](const char* destination) {
        if (destination && strcmp(destination, "advanced") == 0) {
            showAdvanced();
        }
    });

    // The row of the keyboard layout on the first-run screen gives the layout itself.
    first_run_screen_->setLayoutChangeCallback([this](int layout) {
        changeSetting("keyboard_layout", layout, true, "");
    });

    // Help screen callback is set on first show (lazy init).

    recovery_screen_->setRecoveryCallback([this](bool restore) {
        handleRecovery(restore);
    });

    find_bar_->setCloseCallback([this]() {
        current_screen_ = ScreenType::Editor;
    });

    first_run_screen_->setDismissCallback([this]() {
        showEditor();
    });

    advanced_screen_->setBackCallback([this]() { showSettings(); });
    advanced_screen_->setNavigateCallback([this](const char* destination) {
        if (!destination) return;
        if (strcmp(destination, "wifi") == 0) {
            showWiFi();
        } else if (strcmp(destination, "bluetooth") == 0) {
            showBluetooth();
        } else if (strcmp(destination, "storage") == 0) {
            showStorage();
        } else if (strcmp(destination, "usb_storage") == 0) {
            if (usb_storage_request_cb_) {
                usb_storage_request_cb_(true);
            }
        } else if (strcmp(destination, "backup") == 0) {
            showBackup();
        } else if (strcmp(destination, "diagnostics") == 0) {
            showDiagnostics();
        } else if (strcmp(destination, "ai") == 0) {
            showAI();
        }
    });

    storage_screen_->setBackCallback([this]() { showAdvanced(); });
    if (usb_storage_screen_) {
        usb_storage_screen_->setBackCallback([this]() {
            if (usb_storage_request_cb_) {
                usb_storage_request_cb_(false);
            }
        });
    }
    storage_screen_->setFormatCallback([this]() {
        if (storage_format_in_progress_) {
            return;
        }
        storage_format_in_progress_ = true;
        Strings& strings = Strings::getInstance();
        if (storage_screen_) {
            storage_screen_->setBusy(true,
                                     strings.get("storage.formatting"),
                                     strings.get("storage.formatting_detail"));
        }
        bool queued = storage_format_request_cb_ ? storage_format_request_cb_() : false;
        if (!queued) {
            storage_format_in_progress_ = false;
            if (storage_screen_) {
                storage_screen_->setBusy(false);
                storage_screen_->setStatusText(strings.get("storage.format_failed"),
                                               strings.get("storage.format_start_failed"));
            }
            showToast(strings.get("storage.format_failed"));
        }
    });

    wifi_screen_->setBackCallback([this]() { showAdvanced(); });
    wifi_screen_->setToggleCallback([this](bool enabled) {
        // The switch is the mode of the WiFi: on is Auto, off is Off.
        settings_.wifi_mode = enabled ? WifiMode::Auto : WifiMode::Off;
        markSettingsDirty();
        applySettings();
        updateWiFiScreen();
    });
    wifi_screen_->setScanCallback([this]() {
        WiFiManager& wifi = WiFiManager::getInstance();
        esp_err_t err = wifi.startScan([this](const std::vector<WiFiNetwork>& networks) {
            WiFiEvent* event = new WiFiEvent();
            event->type = WiFiEvent::Type::ScanResults;
            event->networks = networks;
            enqueueWiFiEvent(event);
        });
        if (err == ESP_OK) {
            return;
        }
        ESP_LOGW(TAG, "WiFi scan start failed: %s", esp_err_to_name(err));
        if (wifi_screen_) {
            wifi_screen_->setScanning(false);
        }
        // When the Wi-Fi is off, the list shows that state. No message is necessary.
        if (err != ESP_ERR_INVALID_STATE) {
            Strings& strings = Strings::getInstance();
            showToast(strings.get(err == ESP_ERR_NOT_ALLOWED ? "wifi.scan_busy"
                                                              : "wifi.scan_failed"));
        }
    });
    wifi_screen_->setConnectCallback(
        [this](const std::string& ssid, const std::string& password) -> bool {
            WiFiManager& wifi = WiFiManager::getInstance();
            esp_err_t err = wifi.connect(ssid, password);
            if (err == ESP_OK) {
                // The status callback reports the end of the attempt.
                wifi_connect_request_us_ = esp_timer_get_time();
                return true;
            }
            ESP_LOGW(TAG, "WiFi connect failed: %s", esp_err_to_name(err));
            Strings& strings = Strings::getInstance();
            if (err == ESP_ERR_INVALID_ARG) {
                showToast(strings.get("wifi.password_invalid"));
            } else {
                showToast(strings.format("wifi.connect_failed", {{"ssid", ssid}}).c_str());
            }
            return false;
        });
    backup_screen_->setBackCallback([this]() { showAdvanced(); });
    // The row of the token comes first: the backup needs the token before a target.
    backup_screen_->setTokenCallback([this]() { promptForBackupToken(); });
    backup_screen_->setConfigureCallback(
        [this](BackupProvider provider) { configureBackup(provider); });
    backup_screen_->setSyncNowCallback([this]() { syncBackupNow(); });
    backup_screen_->setToggleCallback([this]() { toggleBackupEnabled(); });

    // AI screen callback is set on first show (lazy init).
    diagnostics_screen_->setCloseCallback([this]() { showAdvanced(); });
    diagnostics_screen_->setExportCallback([this]() { exportDiagnostics(); });

    power_off_dialog_->setConfirmCallback([this]() {
        handlePowerOffConfirm();
    });
    power_off_dialog_->setCancelCallback([this]() {
        handlePowerOffCancel();
    });

    applySettings();

    if (lvgl_locked) {
        lvgl_port_unlock();
    }

    ESP_LOGI(TAG, "UI initialized");
    return ESP_OK;
}

esp_err_t UIApp::start() {
    // Start LVGL task
    if (lvgl_ready_ && !lvgl_port_enabled_) {
        xTaskCreate(lvgl_tick_task, "lvgl_tick", 16384, nullptr, 5, nullptr);
    }

    ESP_LOGI(TAG, "UI started");
    return ESP_OK;
}

void UIApp::setEditor(EditorCore* editor) {
    editor_ = editor;
    if (editor_screen_) {
        editor_screen_->setEditorCore(editor);
    }
}

void UIApp::showEditor() {
    ensureProjectOpen();
    if (editor_screen_) {
        editor_screen_->show();
        editor_screen_->update();
    }
    current_screen_ = ScreenType::Editor;
    if (hud_visible_) {
        updateHUD();
    }
    // A complete text of a save that did not end is on the card. The decision comes before
    // the user writes on: at the start, at a switch of the project, when the card comes back.
    if (isRecoveryPending() && recovered_project_id_ == current_project_id_) {
        showRecovery();
    }
}

void UIApp::showMenu() {
    if (menu_screen_) {
        menu_screen_->show();
    }
    current_screen_ = ScreenType::Menu;
}

void UIApp::showProjectSwitcher() {
    if (projects_screen_) {
        // Load project list
        refreshProjectList();
        projects_screen_->setQuery("");
        projects_screen_->show();
    }
    current_screen_ = ScreenType::Projects;
}

void UIApp::showNewProject() {
    if (new_project_screen_) {
        new_project_screen_->show();
    }
    current_screen_ = ScreenType::NewProject;
}

void UIApp::showFind() {
    if (find_bar_) {
        find_bar_->setQuery("");
        find_bar_->show();
    }
    find_matches_.clear();
    find_index_ = 0;
    current_screen_ = ScreenType::Find;
}

void UIApp::showExport() {
    if (export_screen_) {
        export_screen_->show();
    }
    export_in_progress_ = false;
    current_screen_ = ScreenType::Export;
}

void UIApp::showSettings() {
    if (settings_screen_) {
        settings_screen_->setSettings(settings_);
        settings_screen_->show();
    }
    current_screen_ = ScreenType::Settings;
}

void UIApp::showSettingsFor(const char* setting_key) {
    if (!settings_screen_ || !setting_key) {
        showSettings();
        return;
    }
    settings_screen_->setSettings(settings_);
    settings_screen_->show();
    // The list of the setting is open: Enter accepts, and Esc puts it away.
    settings_screen_->openPicker(setting_key);
    current_screen_ = ScreenType::Settings;
}

// A screen changed one setting. `value` is a step when `absolute` is false, and the new value
// when it is true. `value_str` is the new value of a setting that has an identifier (the theme,
// the writing font).
void UIApp::changeSetting(const std::string& setting, int value, bool absolute,
                          const std::string& value_str) {
    if (setting == "theme") {
        if (absolute && !value_str.empty()) {
            settings_.theme_id = value_str;
        } else {
            settings_.theme_id = Theme::getNextThemeId(settings_.theme_id.c_str(), value);
        }
    } else if (setting == "font_size") {
        if (absolute) {
            settings_.font_size = Theme::clampEditorFontSize(value);
        } else {
            settings_.font_size = Theme::stepEditorFontSize(settings_.font_size, value);
        }
    } else if (setting == "editor_font") {
        if (absolute && !value_str.empty()) {
            settings_.editor_font_id = value_str;
        } else {
            settings_.editor_font_id = Theme::getNextEditorFontId(settings_.editor_font_id.c_str(), value);
        }
    } else if (setting == "editor_margin") {
        if (absolute) {
            settings_.editor_margin = std::max(0, std::min(2, value));
        } else {
            settings_.editor_margin = std::max(0, std::min(2, settings_.editor_margin + value));
        }
    } else if (setting == "typewriter_mode") {
        if (absolute) {
            settings_.typewriter_mode = (value != 0);
        } else {
            settings_.typewriter_mode = !settings_.typewriter_mode;
        }
    } else if (setting == "ui_scale") {
        if (absolute) {
            settings_.ui_scale = value;
        } else {
            int next = settings_.ui_scale + (value * 50);
            if (next < Theme::UI_SCALE_MIN) next = Theme::UI_SCALE_MIN;
            if (next > Theme::UI_SCALE_MAX) next = Theme::UI_SCALE_MAX;
            settings_.ui_scale = next;
        }
    } else if (setting == "brightness") {
        if (absolute) {
            settings_.brightness = std::max(0, std::min(100, value));
        } else {
            int next = settings_.brightness + (value * 10);
            settings_.brightness = std::max(0, std::min(100, next));
        }
    } else if (setting == "autosave_interval") {
        if (absolute) {
            settings_.autosave_interval = normalizeAutosaveIntervalSetting(value);
        } else {
            settings_.autosave_interval = stepAutosaveIntervalSetting(settings_.autosave_interval, value);
        }
    } else if (setting == "keyboard_layout") {
        // The list of the settings screen and the row of the first-run screen give the layout
        // itself. The Left and Right keys give a step of one.
        if (absolute) {
            settings_.keyboard_layout = static_cast<int>(intToLayout(value));
        } else {
            settings_.keyboard_layout =
                (settings_.keyboard_layout + value + kKeyboardLayoutCount) % kKeyboardLayoutCount;
        }
    } else if (setting == "auto_sleep") {
        settings_.auto_sleep = std::max(0, std::min(3, settings_.auto_sleep + value));
    } else if (setting == "display_orientation") {
        settings_.display_orientation = (settings_.display_orientation + value + 5) % 5;
    }
    markSettingsDirty();
    applySettings();
}

void UIApp::showHelp() {
    if (!help_screen_) {
        help_screen_ = new ScreenHelp();
        help_screen_->init();
        help_screen_->setCloseCallback([this]() { showEditor(); });
    }
    help_screen_->show();
    current_screen_ = ScreenType::Help;
}

void UIApp::showRecovery() {
    const bool can_restore = recovered_content_ && !unsaved_changes_ &&
                             recovered_project_id_ == current_project_id_;
    if (!can_restore) {
        recovery_select_restore_ = false;
    }
    if (recovery_screen_) {
        // The editor shows the manuscript that is on the card. The screen shows it next to
        // the recovered text.
        static const std::string empty;
        recovery_screen_->show(current_project_name_, editor_ ? editor_->textRef() : empty,
                               recovered_content_.get(), can_restore);
        recovery_screen_->setSelectedRestore(recovery_select_restore_);
    }
    current_screen_ = ScreenType::Recovery;
}

void UIApp::showFirstRun() {
    if (first_run_screen_) {
        first_run_screen_->setKeyboardLayout(settings_.keyboard_layout);
        first_run_screen_->show();
    }
    current_screen_ = ScreenType::FirstRun;
}

void UIApp::showDiagnostics() {
    if (diagnostics_screen_) {
        diagnostics_screen_->show();
    }
    current_screen_ = ScreenType::Diagnostics;
}

void UIApp::exportDiagnostics() {
    // The storage task writes the report. The result comes with LOGS_EXPORT_DONE.
    if (!logs_export_request_cb_ || !logs_export_request_cb_()) {
        showToast(Strings::getInstance().get("diagnostics.export_failed"));
    }
}

void UIApp::showBluetooth() {
    if (!BleKeyboard::available) return;
    if (!bluetooth_) bluetooth_ = new ScreenBluetooth();
    const auto from = current_screen_;
    bluetooth_->show([this, from]() {
        if (from == ScreenType::Advanced) showAdvanced();
        else if (from == ScreenType::Menu) showMenu();
        else showEditor();
    });
    current_screen_ = ScreenType::Bluetooth;
}

void UIApp::showAdvanced() {
    if (advanced_screen_) {
        advanced_screen_->show();
    }
    current_screen_ = ScreenType::Advanced;
}

void UIApp::showStorage() {
    if (storage_screen_) {
        if (!StorageManager::getInstance().isMounted() && storage_mount_request_cb_ &&
            !storage_mount_in_progress_) {
            // The card was not mounted at the boot, or the user changed it. Try again on the
            // storage task: a mount that fails takes time.
            Strings& strings = Strings::getInstance();
            storage_mount_in_progress_ = true;
            storage_screen_->setBusy(true, strings.get("storage.mounting"),
                                     strings.get("storage.formatting_detail"));
            if (!storage_mount_request_cb_()) {
                storage_mount_in_progress_ = false;
                storage_screen_->setBusy(false);
            }
        }
        storage_screen_->show();
    }
    current_screen_ = ScreenType::Storage;
}

void UIApp::handleStorageMountResult(bool success) {
    storage_mount_in_progress_ = false;
    if (storage_screen_) {
        storage_screen_->setBusy(false);
        storage_screen_->refreshStatus();
    }
    // Successful mounts follow the same reload and recovery path as USB return.
    if (!success) showToast(Strings::getInstance().get("storage.read_error"));
}

void UIApp::showUsbStorage() {
    if (usb_storage_screen_) {
        usb_storage_screen_->show();
    }
    current_screen_ = ScreenType::UsbStorage;
}

void UIApp::setUsbStorageConnected(bool connected) {
    if (usb_storage_screen_) {
        usb_storage_screen_->setConnected(connected);
    }
}

void UIApp::setUsbStorageExiting(bool exiting) {
    if (usb_storage_screen_) {
        usb_storage_screen_->setExiting(exiting);
    }
}

void UIApp::showStoragePrompt() {
    if (storage_screen_) {
        storage_screen_->requestFormatPrompt();
        storage_screen_->show();
    }
    current_screen_ = ScreenType::Storage;
}

void UIApp::handleStorageFormatUpdate(bool done, bool success, const std::string& status, const std::string& detail) {
    if (!storage_screen_) {
        storage_format_in_progress_ = false;
        return;
    }

    if (!done) {
        storage_screen_->setBusy(true,
                                 status.empty() ? nullptr : status.c_str(),
                                 detail.empty() ? nullptr : detail.c_str());
        return;
    }

    storage_format_in_progress_ = false;
    storage_screen_->setBusy(false);

    if (success) {
        // The card is empty: the open project and the project list are not valid anymore.
        handleStorageFormatted();
        storage_screen_->refreshStatus();
        if (!status.empty() || !detail.empty()) {
            storage_screen_->setStatusText(status.empty() ? nullptr : status.c_str(),
                                           detail.empty() ? nullptr : detail.c_str());
        }
        showToast(Strings::getInstance().get("storage.format_done"));
    } else {
        storage_screen_->setStatusText(status.empty() ? nullptr : status.c_str(),
                                       detail.empty() ? nullptr : detail.c_str());
        showToast(Strings::getInstance().get("storage.format_failed"));
    }
}

void UIApp::showWiFi() {
    current_screen_ = ScreenType::WiFi;
    // The screen keeps the WiFi on while it is open, so that the user can scan.
    tickWiFiPolicy();
    if (wifi_screen_) {
        updateWiFiScreen();
        wifi_screen_->show();
    }
}

void UIApp::updateWiFiScreen() {
    if (!wifi_screen_) {
        return;
    }
    WiFiManager& wifi = WiFiManager::getInstance();
    // The switch shows the state of the Wi-Fi. The Wi-Fi cannot start when the device has
    // no Wi-Fi module, or when the module does not answer.
    // The switch is the mode of the WiFi: on is Auto. The connection shows the state of the
    // WiFi manager, in both modes: a request or the schedule can have the WiFi on in Off.
    const bool enabled = settings_.wifi_mode == WifiMode::Auto;
    const bool connected = wifi.isConnected();
    std::string ssid = connected ? wifi.getSSID() : "";
    std::string connecting =
        (!connected && wifi.isEnabled() && wifi.isConnecting()) ? wifi.getConnectingSSID() : "";
    wifi_screen_->updateStatus(enabled, connected, ssid.c_str(), connecting.c_str());
}

void UIApp::tickWiFiPolicy() {
    // The WiFi settings screen keeps the WiFi on while it is open, so that the user can scan.
    if (current_screen_ == ScreenType::WiFi) {
        wifi_policy_.hold(WiFiPolicy::Holder::Settings);
    } else {
        wifi_policy_.release(WiFiPolicy::Holder::Settings);
    }
    GitHubBackup& backup = GitHubBackup::getInstance();
    wifi_policy_.setBackupUsable(backup.isEnabled() && backup.isConfigured());

    WiFiManager& wifi = WiFiManager::getInstance();
    const int64_t now_ms = esp_timer_get_time() / 1000;
    const bool pending = backup.isPending();
    const bool enabled = wifi.isEnabled();
    if (enabled && !wifi_policy_started_) {
        wifi_policy_.onStart(now_ms, wifi_policy_start_automatic_);
        wifi_policy_started_ = true;
    } else if (!enabled && wifi_policy_started_) {
        wifi_policy_.onStopped();
        wifi_policy_started_ = false;
    }
    if (!enabled && wifi_policy_.wantConnection(now_ms, pending)) {
        // A start without a request came from the schedule.
        wifi_policy_start_automatic_ = !wifi_policy_.hasHolder();
        wifi.setEnabled(true);
    } else if (enabled && wifi_policy_.wantStop(now_ms, pending)) {
        wifi.setEnabled(false);
    }
}

void UIApp::handleWiFiStatus(bool connected, const std::string& ssid) {
    // A failed attempt comes with the name of its network.
    const bool attempt_failed = !connected && !ssid.empty();
    // The policy of the WiFi follows the connection.
    const int64_t now_ms = esp_timer_get_time() / 1000;
    if (connected) {
        wifi_policy_.onConnected(now_ms);
    } else if (attempt_failed) {
        wifi_policy_.onAttemptFailed(now_ms);
    }
    const bool user_initiated = wifi_connect_request_us_ != 0;
    if (connected || attempt_failed) {
        wifi_connect_request_us_ = 0;
    }
    updateWiFiScreen();
    // The text of the backup screen changes with "offline".
    updateBackupScreen();
    if (attempt_failed && user_initiated && wifi_screen_) {
        // The device tries the connection again in the background. The user gets a message
        // only for the attempt that the user started, and only shortly after the start.
        std::string message =
            Strings::getInstance().format("wifi.connect_failed", {{"ssid", ssid}});
        showToast(message.c_str());
    }
}

void UIApp::showBackup() {
    // `show` reads the state of the backup: the screen shows the latest state.
    if (backup_screen_) {
        backup_screen_->show();
    }
    current_screen_ = ScreenType::Backup;
}

void UIApp::updateBackupScreen() {
    // Runs on the UI task.
    if (backup_screen_) {
        backup_screen_->updateStatus();
    }
}

void UIApp::handleBackupKeyEvent(const KeyEvent& event) {
    if (backup_screen_) {
        backup_screen_->handleKeyEvent(event);
    }
}

esp_err_t UIApp::queueCurrentDocumentForBackup() {
    GitHubBackup& backup = GitHubBackup::getInstance();
    if (!editor_ || current_project_id_.empty() || !backup.isEnabled() || !backup.isConfigured()) {
        return ESP_ERR_INVALID_STATE;
    }
    const std::string& text = editor_->textRef();
    if (text.size() > GitHubBackup::kMaxContentBytes) {
        return ESP_ERR_INVALID_SIZE;
    }
    // A copy is necessary: the editor changes its text after the call. The service compares the
    // copy with the text of the last upload, and with the text that waits.
    std::shared_ptr<const std::string> copy(new (std::nothrow) std::string(text));
    if (!copy) {
        return ESP_ERR_NO_MEM;
    }
    return backup.queueBackup(current_project_id_, copy);
}

void UIApp::applyBackupSettings() {
    // The settings are the source of the target and of the switch. The token is in the secure
    // storage of the device.
    GitHubBackup& backup = GitHubBackup::getInstance();
    const BackupProvider provider = settings_.backup_provider == 1
                                        ? BackupProvider::GITHUB_GIST
                                        : BackupProvider::GITHUB_REPO;
    const esp_err_t ret =
        backup.configure(provider, settings_.backup_repo_owner, settings_.backup_repo_name,
                         settings_.backup_branch);
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "The target of the backup is not in use: %s", esp_err_to_name(ret));
    }
    backup.setEnabled(settings_.backup_enabled);
}

void UIApp::configureBackup(BackupProvider provider) {
    GitHubBackup& backup = GitHubBackup::getInstance();
    // The setup continues after the dialog of the token. Cancel in the dialog stops the setup.
    backup_setup_pending_ = false;
    pending_backup_provider_ = provider;
    if (backup.hasToken()) {
        finishBackupConfiguration();
        return;
    }
    backup_setup_pending_ = true;
    promptForBackupToken();
}

void UIApp::promptForBackupToken() {
    if (!token_dialog_) {
        return;
    }
    token_dialog_->show(
        [this](const std::string& token) {
            // The dialog stays open when the device cannot store the token.
            const esp_err_t ret = GitHubBackup::getInstance().setToken(token);
            if (ret != ESP_OK) {
                ESP_LOGW(TAG, "The device cannot store the GitHub token: %s",
                         esp_err_to_name(ret));
                token_dialog_->showError(
                    Strings::getInstance().get("backup.token_error_storage"));
                return;
            }
            const bool setup_pending = backup_setup_pending_;
            backup_setup_pending_ = false;
            token_dialog_->hide();
            updateBackupScreen();
            if (hud_visible_) {
                updateHUD();
            }
            if (setup_pending) {
                finishBackupConfiguration();
            } else {
                showToast(Strings::getInstance().get("backup.token_saved_toast"));
            }
        },
        [this]() {
            // The dialog closed. A setup that waited for the token stops here.
            backup_setup_pending_ = false;
        });
}

void UIApp::finishBackupConfiguration() {
    Strings& strings = Strings::getInstance();
    if (pending_backup_provider_ == BackupProvider::GITHUB_GIST) {
        // A Gist is not in a repository.
        settings_.backup_provider = 1;
        settings_.backup_repo_owner.clear();
        settings_.backup_repo_name.clear();
        settings_.backup_branch = "main";
        setBackupEnabled(true);
        showToast(strings.get("backup.configured_toast"));
        return;
    }

    // A repository needs an owner, a name, and a branch. The dialog shows the values that the
    // device has.
    if (!repo_dialog_) {
        return;
    }
    repo_dialog_->show(
        settings_.backup_repo_owner, settings_.backup_repo_name, settings_.backup_branch,
        [this](const std::string& owner, const std::string& repo, const std::string& branch) {
            repo_dialog_->hide();
            settings_.backup_provider = 0;
            settings_.backup_repo_owner = owner;
            settings_.backup_repo_name = repo;
            settings_.backup_branch = branch;
            setBackupEnabled(true);
            showToast(Strings::getInstance().get("backup.configured_toast"));
        });
}

void UIApp::syncBackupNow() {
    GitHubBackup& backup = GitHubBackup::getInstance();
    Strings& strings = Strings::getInstance();
    // The latest text of the open document goes in the queue before the upload. The text of
    // the other projects is in the queue from the saves.
    const esp_err_t queued = queueCurrentDocumentForBackup();
    if (queued != ESP_OK && queued != ESP_ERR_INVALID_SIZE && queued != ESP_ERR_INVALID_STATE) {
        ESP_LOGW(TAG, "The text of the open document is not in the queue of the backup: %s",
                 esp_err_to_name(queued));
    }
    // The status of the backup shows the progress.
    const esp_err_t ret = backup.syncNow();
    const char* message = nullptr;
    if (ret == ESP_OK) {
        message = strings.get("backup.queued_toast");
    } else if (ret == ESP_ERR_NOT_FOUND) {
        message = strings.get("backup.up_to_date");
    } else {
        message = strings.get("backup.not_configured_toast");
    }
    showToast(message);
}

void UIApp::toggleBackupEnabled() {
    Strings& strings = Strings::getInstance();
    if (GitHubBackup::getInstance().isEnabled()) {
        // The text that waits for an upload is lost when the backup is off. A question comes
        // first.
        if (backup_confirm_dialog_) {
            backup_confirm_dialog_->show(strings.get("backup.disable_confirm"),
                                         strings.get("backup.disable_no"),
                                         strings.get("backup.disable_yes"), [this]() {
                                             setBackupEnabled(false);
                                         });
        }
        return;
    }
    setBackupEnabled(true);
}

void UIApp::setBackupEnabled(bool enabled) {
    settings_.backup_enabled = enabled;
    markSettingsDirty();
    applyBackupSettings();
    if (enabled) {
        // The open document is the first text that goes out.
        queueCurrentDocumentForBackup();
    }
    updateBackupScreen();
    if (hud_visible_) {
        updateHUD();
    }
}

bool UIApp::dialogVisible() const {
    return (token_dialog_ && token_dialog_->isVisible()) ||
           (repo_dialog_ && repo_dialog_->isVisible()) ||
           (backup_confirm_dialog_ && backup_confirm_dialog_->isVisible()) ||
           (env_delete_dialog_ && env_delete_dialog_->isVisible());
}

void UIApp::handleDialogKey(const KeyEvent& event) {
    // The dialogs are never open at the same time. A dialog can open the next dialog from a
    // callback: the event goes to one dialog only.
    if (env_delete_dialog_ && env_delete_dialog_->isVisible()) {
        env_delete_dialog_->handleKeyEvent(event);
    } else if (backup_confirm_dialog_ && backup_confirm_dialog_->isVisible()) {
        backup_confirm_dialog_->handleKeyEvent(event);
    } else if (repo_dialog_ && repo_dialog_->isVisible()) {
        repo_dialog_->handleKeyEvent(event);
    } else if (token_dialog_ && token_dialog_->isVisible()) {
        token_dialog_->handleKeyEvent(event);
    }
}

void UIApp::closeBackupDialogs() {
    backup_setup_pending_ = false;
    if (token_dialog_) {
        token_dialog_->hide();
    }
    if (repo_dialog_) {
        repo_dialog_->hide();
    }
    if (backup_confirm_dialog_) {
        backup_confirm_dialog_->hide();
    }
}

void UIApp::askDeleteEnvFile() {
    Strings& strings = Strings::getInstance();
    // The dialog is on the top layer. The app calls the function after it shows the Advanced
    // screen, where the question belongs.
    if (!env_delete_dialog_) {
        env_delete_dialog_ = new ConfirmDialog();
    }
    // "Keep the file" has the focus when the dialog opens: Enter alone changes nothing.
    env_delete_dialog_->show(strings.get("usb_storage.env_delete_question"),
                             strings.get("usb_storage.env_delete_keep"),
                             strings.get("usb_storage.env_delete_confirm"),
                             [this]() { deleteEnvFile(); });
}

void UIApp::deleteEnvFile() {
    // The storage task removes the file. Its event shows the result.
    if (!env_delete_request_cb_ || !env_delete_request_cb_()) {
        showToast(Strings::getInstance().get("usb_storage.env_delete_failed"));
    }
}

void UIApp::showAI() {
    if (!ai_screen_) {
        ai_screen_ = new ScreenAI();
        ai_screen_->init();
        ai_screen_->setBackCallback([this]() { showAdvanced(); });
        // The HUD shows the state of the AI
        ai_screen_->setStateCallback([this]() {
            if (hud_visible_) {
                updateHUD();
            }
        });
    }
    ai_screen_->show();
    current_screen_ = ScreenType::AI;
}

void UIApp::showMagicBar() {
    showAIPrompt();
}

void UIApp::hideMagicBar() {
    if (magic_bar_) {
        magic_bar_->hide();
    }
    cancelAIRequest();
    current_screen_ = ScreenType::Editor;
}

void UIApp::cancelAIRequest() {
    // The new number makes the UI task discard the events that are on the way.
    AIAssist::getInstance().cancel();
    ai_request_.cancel();
    clearAIEventQueue();
}

void UIApp::showAIPrompt() {
    if (current_screen_ != ScreenType::Editor) {
        return;
    }

    if (!ai_prompt_) {
        ai_prompt_ = new ScreenAIPrompt();
        ai_prompt_->init();
    }

    if (!magic_bar_) {
        magic_bar_ = new ScreenMagicBar();
        magic_bar_->init();
        magic_bar_->setInsertCallback([this](const std::string& text) {
            if (editor_) {
                editor_->insert(text);
                updateEditor();
                hideMagicBar();
            }
        });
        magic_bar_->setCancelCallback([this]() {
            hideMagicBar();
        });
    }

    AIAssist& ai = AIAssist::getInstance();
    if (!ai.isEnabled()) {
        // The AI is off, or the device has no API key.
        showToast(aiErrorText(ai.getAPIKey().empty() ? AIError::NO_KEY : AIError::DISABLED));
        return;
    }

    if (magic_bar_ && magic_bar_->isVisible()) {
        hideMagicBar();
    }

    ai_prompt_->cycle_scope = [this]() { changeAIScope(false); };
    changeAIScope(true);
    ai_prompt_->show();
    current_screen_ = ScreenType::AIPrompt;
}

void UIApp::hideAIPrompt() {
    if (ai_prompt_) {
        ai_prompt_->hide();
    }
    current_screen_ = ScreenType::Editor;
}

void UIApp::invalidateAISuggestion() {
    if (magic_bar_ && magic_bar_->isVisible()) magic_bar_->hide();
    if (ai_prompt_ && ai_prompt_->isVisible()) hideAIPrompt();
    cancelAIRequest();
}

void UIApp::changeAIScope(bool first) {
    if (!editor_) return;
    using ai_context::Scope;
    const auto& text = editor_->textRef();
    const auto& selection = editor_->getSelection();
    const auto cursor = editor_->getCursor().pos;
    const auto paragraph = ai_context::range(text, Scope::Paragraph, cursor, 0, 0);
    const bool distinct = paragraph.length && paragraph.length < text.size();
    if (first) {
        ai_scope_ = selection.isActive() ? Scope::Selection :
                    distinct ? Scope::Paragraph : Scope::Prompt;
    } else {
        switch (ai_scope_) {
            case Scope::Prompt:
                ai_scope_ = selection.isActive() ? Scope::Selection :
                            distinct ? Scope::Paragraph : Scope::Manuscript;
                break;
            case Scope::Selection: ai_scope_ = distinct ? Scope::Paragraph : Scope::Manuscript; break;
            case Scope::Paragraph: ai_scope_ = Scope::Manuscript; break;
            case Scope::Manuscript: ai_scope_ = Scope::Prompt; break;
        }
    }
    const auto r = ai_context::range(text, ai_scope_, cursor, selection.min(), selection.max());
    auto& strings = Strings::getInstance();
    const char* key = ai_scope_ == Scope::Selection ? "ai.selection" :
                      ai_scope_ == Scope::Paragraph ? "ai.paragraph" :
                      ai_scope_ == Scope::Manuscript ? "ai.manuscript" : "ai.prompt_only";
    std::string label = strings.get(key);
    if (r.fits()) {
        label += " (" + std::to_string(ai_context::words(text, r)) + " " + strings.get("ai.words") + ")";
    } else {
        label += " - ";
        label += strings.get("ai.too_large");
    }
    ai_prompt_->setScopeLabel(label);
}

void UIApp::submitAIPrompt() {
    if (!ai_prompt_) {
        return;
    }

    std::string prompt = ai_prompt_->getPrompt();
    if (prompt.empty()) {
        showToast(Strings::getInstance().get("ai.prompt_empty"));
        return;
    }

    if (!editor_) return;
    const auto& selection = editor_->getSelection();
    const auto& text = editor_->textRef();
    const auto r = ai_context::range(text, ai_scope_, editor_->getCursor().pos,
                                     selection.min(), selection.max());
    std::string input;
    if (!ai_context::build(prompt, text, r, input)) {
        showToast(Strings::getInstance().get("ai.input_error"));
        return;
    }
    hideAIPrompt();
    startAIPromptRequest(std::move(input));
}

void UIApp::startAIPromptRequest(std::string input) {
    if (!magic_bar_ || !editor_) {
        return;
    }

    AIAssist& ai = AIAssist::getInstance();
    // The new request replaces the request that runs, if there is one.
    cancelAIRequest();
    const uint32_t request_id = ai_request_.current();

    // The functions of the request run on the task of the request. The number of the request
    // is in each event, so that the UI task can discard the events of an old request.
    AIError error = AIError::NONE;
    esp_err_t ret = ai.requestSuggestion(
        AIStyle::CUSTOM, std::move(input), request_id, error,
        [this](uint32_t request_id, const char* delta) {
            AIEvent* event = new (std::nothrow)
                AIEvent{AIEvent::Type::Delta, request_id, delta ? delta : "", AIError::NONE};
            if (event) {
                enqueueAIEvent(request_id, event);
            }
        },
        [this](uint32_t request_id, AIError error) {
            AIEvent* event =
                new (std::nothrow) AIEvent{AIEvent::Type::Complete, request_id, "", error};
            if (event) {
                enqueueAIEvent(request_id, event);
            }
        });
    if (ret != ESP_OK) {
        ESP_LOGW(TAG, "The AI request did not start: %s (%s)", esp_err_to_name(ret),
                 aiErrorName(error));
        showToast(aiErrorText(error));
        return;
    }

    magic_bar_->show();
    magic_bar_->startGenerating();
    // The time limit of the request starts now
    ai_request_.started(esp_timer_get_time() / 1000);
}

void UIApp::processAsyncEvents() {
    if (editor_screen_ && isEditorActive()) {
        auto& storage = StorageManager::getInstance();
        const bool waiting = unsaved_changes_ && (current_project_id_.empty() ||
            !storage.isMounted() || storage.isSuspended() || isRecoveryPending());
        const char* key = waiting ? "hud.save_waiting" : save_failed_ ? "hud.save_failed" : nullptr;
        editor_screen_->setSaveWarning(key ? Strings::getInstance().get(key) : nullptr);
    }
    if (BleKeyboard::available) {
        const auto status = BleKeyboard::status();
        bool connected = status.state == BleKeyboard::State::Connected;
        if (connected && !keyboard_connected_) {
            showToast(Strings::getInstance().format("ble.toast", {{"name", status.name}}).c_str());
        }
        keyboard_connected_ = connected;
        if (current_screen_ == ScreenType::Bluetooth && bluetooth_) bluetooth_->update(status);
    }
    if (ui_call_queue_) {
        std::function<void()>* item = nullptr;
        while (xQueueReceive(ui_call_queue_, &item, 0) == pdTRUE) {
            if (!item) {
                continue;
            }
            std::function<void()> fn = std::move(*item);
            delete item;
            if (fn) {
                fn();
            }
        }
    }

    // Write the settings to the card after the last change
    if (settings_dirty_ &&
        (xTaskGetTickCount() - settings_dirty_since_) >= pdMS_TO_TICKS(kSettingsWriteDelayMs)) {
        flushSettings();
    }

    // A dialog of the backup belongs to the backup screen. Another screen can come over it,
    // for example the question before the power off. The dialog closes then.
    if (current_screen_ != ScreenType::Backup) {
        closeBackupDialogs();
    }

    // The question about the ".env" file belongs to the Advanced screen. Another screen can
    // come over it, for example the question before the power off. The question closes then.
    // The user can delete the file later in USB drive mode.
    if (env_delete_dialog_ && env_delete_dialog_->isVisible() &&
        current_screen_ != ScreenType::Advanced) {
        env_delete_dialog_->hide();
    }

    if (magic_bar_ && magic_bar_->isVisible() && current_screen_ != ScreenType::Editor) {
        // The user opened another screen while the device asked the AI service. The suggestion
        // goes into the document from the editor only, so the request has no use now.
        magic_bar_->hide();
        cancelAIRequest();
    }

    if (ai_event_queue_) {
        const uint32_t current_request = ai_request_.current();
        AIEvent* event = nullptr;
        while (xQueueReceive(ai_event_queue_, &event, 0) == pdTRUE) {
            if (!event) {
                continue;
            }
            // The user cancelled an old request, or a new request replaced it.
            const bool stale = !ai_request_.isCurrent(event->request_id);
            if (!stale && magic_bar_ && magic_bar_->isVisible()) {
                if (event->type == AIEvent::Type::Delta) {
                    magic_bar_->onStreamDelta(event->text.c_str());
                } else {
                    ai_request_.ended();
                    magic_bar_->onComplete(event->error == AIError::NONE, aiErrorText(event->error));
                }
            }
            delete event;
        }

        // A request must end, also when the service sends data without an end.
        if (ai_request_.running() && magic_bar_ && magic_bar_->isVisible() &&
            ai_request_.timedOut(esp_timer_get_time() / 1000)) {
            ESP_LOGW(TAG, "The AI request %lu did not end in time",
                     static_cast<unsigned long>(current_request));
            cancelAIRequest();
            magic_bar_->onComplete(false, aiErrorText(AIError::NETWORK));
        }
    }

    if (wifi_event_queue_) {
        WiFiEvent* event = nullptr;
        while (xQueueReceive(wifi_event_queue_, &event, 0) == pdTRUE) {
            if (!event) {
                continue;
            }

            if (wifi_screen_) {
                if (event->type == WiFiEvent::Type::ScanResults) {
                    wifi_screen_->setNetworks(event->networks);
                } else if (event->type == WiFiEvent::Type::Status) {
                    handleWiFiStatus(event->connected, event->ssid);
                }
            }

            delete event;
        }
    }
}

void UIApp::runOnUi(std::function<void()> fn) {
    if (!ui_call_queue_) {
        return;
    }
    auto* item = new std::function<void()>(std::move(fn));
    if (xQueueSend(ui_call_queue_, &item, 0) != pdTRUE) {
        delete item;
        ESP_LOGW(TAG, "The UI call queue is full. One call is not executed.");
        return;
    }
    // The UI task blocks on its event queue, so the call needs a wake.
    if (ui_call_pending_cb_) {
        ui_call_pending_cb_();
    }
}

bool UIApp::runOnUiWaiting(std::function<void()> fn, uint32_t timeout_ms) {
    if (!ui_call_queue_) {
        return false;
    }
    auto* item = new (std::nothrow) std::function<void()>(std::move(fn));
    if (!item) {
        return false;
    }
    TickType_t waited = 0;
    const TickType_t timeout = pdMS_TO_TICKS(timeout_ms) + 1;
    while (xQueueSend(ui_call_queue_, &item, 0) != pdTRUE) {
        if (++waited > timeout) {
            delete item;
            ESP_LOGW(TAG, "The UI call queue is full. One result is not delivered.");
            return false;
        }
        vTaskDelay(1);
    }
    if (ui_call_pending_cb_) {
        ui_call_pending_cb_();
    }
    return true;
}

void UIApp::markSettingsDirty() {
    settings_dirty_ = true;
    settings_dirty_since_ = xTaskGetTickCount();
}

void UIApp::flushSettings() {
    if (!settings_dirty_) {
        return;
    }
    if (SettingsStore::getInstance().save(settings_) == ESP_OK) {
        settings_dirty_ = false;
    } else {
        // The card can be missing or busy. Try again later.
        settings_dirty_since_ = xTaskGetTickCount();
    }
}

void UIApp::noteUserInput() {
    PowerManager::getInstance().resetActivityTimer();
    ++input_generation_;
}

void UIApp::writeBacklight(int percent) {
    MIPIDSI::setBacklight(percent);
#if CONFIG_SCRIBE_DIM_DOZE
    backlight_level_ = percent;
#endif
}

#if CONFIG_SCRIBE_DIM_DOZE
void UIApp::applyIdleBacklight() {
    // The function runs on the UI task after each event. It writes only a change of the level.
    // During a send, an export, or a format of the card, the screen shows its progress: the
    // level is the level of the user then. A key can start that work in Doze, thus the level
    // comes back through here.
    const bool work_on_screen = export_in_progress_ || storage_format_in_progress_;
    const int target = PowerManager::getInstance().backlightPercentAfterIdle(
        settings_.brightness, work_on_screen);
    if (target != backlight_level_) {
        writeBacklight(target);
    }
}

bool UIApp::isInDoze() const {
    return backlight_level_ == 0 && settings_.brightness > 0;
}
#endif

void UIApp::enqueueAIEvent(uint32_t request_id, AIEvent* event) {
    if (!event) {
        return;
    }

    if (!ai_request_.isCurrent(request_id) || !ai_event_queue_) {
        // The user cancelled the request, or a new request replaced it.
        delete event;
        return;
    }

    // The UI task empties the queue every few milliseconds. Wait for a free place, so that a
    // busy UI task does not make the device lose a part of the answer or its end.
    const TickType_t limit = pdMS_TO_TICKS(event->type == AIEvent::Type::Complete ? 2000 : 100);
    TickType_t waited = 0;
    while (xQueueSend(ai_event_queue_, &event, 0) != pdTRUE) {
        if (!ai_request_.isCurrent(request_id) || waited >= limit) {
            delete event;
            ESP_LOGW(TAG, "The AI event queue stays full. One event is not delivered.");
            return;
        }
        ++waited;
        vTaskDelay(1);
    }
}

void UIApp::clearAIEventQueue() {
    if (!ai_event_queue_) {
        return;
    }

    AIEvent* event = nullptr;
    while (xQueueReceive(ai_event_queue_, &event, 0) == pdTRUE) {
        delete event;
    }
}

void UIApp::enqueueWiFiEvent(WiFiEvent* event) {
    if (!event) {
        return;
    }

    if (!wifi_event_queue_ || xQueueSend(wifi_event_queue_, &event, 0) != pdTRUE) {
        delete event;
    }
}

void UIApp::showPowerOffConfirmation() {
    if (power_off_dialog_) {
        power_off_dialog_->show();
    }
    current_screen_ = ScreenType::PowerOff;
}

void UIApp::toggleHUD() {
    hud_visible_ = !hud_visible_;
    if (editor_screen_) {
        editor_screen_->showHUD(hud_visible_);
        if (hud_visible_) {
            updateHUD();
        }
    }
}

void UIApp::showToast(const char* message) {
    ESP_LOGI(TAG, "Toast: %s", message);
    showToastInternal(message, 2000);
}

void UIApp::updateEditor() {
    if (editor_screen_) {
        editor_screen_->update();
    }
    if (hud_visible_) {
        updateHUD();
    }
    if (editor_ && editor_->consumeUndoHistoryLost()) {
        // The edit is in the document, but the user cannot undo it.
        showToast(Strings::getInstance().get("editor.undo_lost"));
    }
    if (editor_ && editor_->consumeEditRefused()) {
        // The document is at the size limit of the device. Nothing went in.
        showToast(Strings::getInstance().get("editor.document_full"));
    }
}

void UIApp::refreshHUD() {
    if (hud_visible_) {
        updateHUD();
    }
}

std::string UIApp::pickStartupProject() {
    // The function reads the card: call it when the UI task can wait for the card.
    ProjectLibrary& lib = ProjectLibrary::getInstance();

    // The project of the last session comes first
    const std::string last_id = lib.getLastOpenedProjectId();
    if (!last_id.empty()) {
        ProjectInfo info;
        if (lib.getProjectById(last_id, info) && lib.projectFolderExists(info)) {
            return last_id;
        }
    }

    // The project of the last session is gone. Open the most recent project.
    const std::vector<ProjectInfo> projects = lib.getProjects();
    for (const auto& info : projects) {
        if (lib.projectFolderExists(info)) {
            return info.id;
        }
    }
    return std::string();
}

void UIApp::ensureProjectOpen() {
    // The function opens a project that is on the card. It does not make a project. A new
    // project comes from the New Project screen, or from `ensureFirstProject`.
    if (!editor_ || !current_project_id_.empty()) {
        return;
    }
    if (editor_->getLength() > 0) {
        // The editor has text that has no project: the card was not usable when the user
        // wrote the text. Do not replace the text with the text of another project.
        return;
    }

    const std::string id = pickStartupProject();
    if (!id.empty()) {
        openProjectInternal(id);
    }
}

void UIApp::ensureProjectForLooseText() {
    if (!editor_ || !current_project_id_.empty() || editor_->getLength() == 0) {
        return;
    }
    StorageManager& storage = StorageManager::getInstance();
    if (!storage.isMounted() || storage.isSuspended() || storage_format_in_progress_) {
        // The card cannot take a new project now. The text stays in the memory.
        return;
    }

    ESP_LOGI(TAG, "The text in the editor has no project. Make a project for it");
    ProjectLibrary& lib = ProjectLibrary::getInstance();
    std::string new_id;
    if (lib.createProject(uniqueProjectName(), new_id) != ESP_OK) {
        showToast(Strings::getInstance().get("storage.write_error"));
        return;
    }
    // `openProjectInternal` gives the text to the new project and asks the app to save it
    if (openProjectInternal(new_id)) {
        updateEditor();
    }
}

void UIApp::ensureFirstProject() {
    if (!editor_ || !current_project_id_.empty()) {
        return;
    }

    StorageManager& storage = StorageManager::getInstance();
    if (!storage.isMounted() || storage.isSuspended() || storage_format_in_progress_) {
        // The card cannot take a new project now. The text stays in the memory.
        showToast(Strings::getInstance().get("storage.no_project"));
        return;
    }

    ESP_LOGI(TAG, "The device has no project. Make the first project");
    ProjectLibrary& lib = ProjectLibrary::getInstance();
    std::string new_id;
    if (lib.createProject(uniqueProjectName(), new_id) != ESP_OK) {
        showToast(Strings::getInstance().get("storage.write_error"));
        return;
    }
    openProjectInternal(new_id);
}

std::string UIApp::uniqueProjectName() const {
    ProjectLibrary& lib = ProjectLibrary::getInstance();
    const std::vector<ProjectInfo> projects = lib.getProjects();
    const std::string base = Strings::getInstance().get("project.untitled");
    std::string name = base;
    int suffix = 1;
    while (std::any_of(projects.begin(), projects.end(),
                       [&name](const ProjectInfo& project) { return project.name == name; })) {
        ++suffix;
        name = base + " " + std::to_string(suffix);
    }
    return name;
}

void UIApp::refreshProjectList() {
    if (!projects_screen_) {
        return;
    }
    ProjectLibrary& lib = ProjectLibrary::getInstance();
    const std::vector<ProjectInfo> projects = lib.getProjects();

    std::vector<ProjectListItem> items;
    items.reserve(projects.size());
    for (const auto& p : projects) {
        items.push_back({p.id, p.name, p.last_opened_utc, p.total_words});
    }
    projects_screen_->setProjects(items);
}

void UIApp::createProject(const std::string& name) {
    ESP_LOGI(TAG, "Creating new project: %s", name.c_str());

    std::string trimmed = trim(name);
    if (trimmed.empty()) {
        new_project_screen_->showError(Strings::getInstance().get("new_project.error_empty"));
        return;
    }

    ProjectLibrary& lib = ProjectLibrary::getInstance();
    std::string new_id;

    esp_err_t ret = lib.createProject(trimmed, new_id);
    if (ret != ESP_OK) {
        if (ret == ESP_ERR_INVALID_ARG) {
            new_project_screen_->showError(Strings::getInstance().get("new_project.error_exists"));
        } else {
            showToast(Strings::getInstance().get("storage.write_error"));
        }
        return;
    }

    if (project_open_request_cb_) {
        // The app saves the open document first, then it opens the new project
        project_open_request_cb_(new_id);
    } else {
        openProject(new_id);
    }
}

bool UIApp::openProject(const std::string& id) {
    if (!openProjectInternal(id)) {
        return false;
    }
    updateEditor();
    showEditor();
    return true;
}

bool UIApp::openProjectInternal(const std::string& id) {
    if (recovery_in_flight_) return false;
    if (!editor_) {
        return false;
    }
    ESP_LOGI(TAG, "Opening project: %s", id.c_str());

    Strings& strings = Strings::getInstance();
    ProjectLibrary& lib = ProjectLibrary::getInstance();

    ProjectInfo info;
    if (!lib.getProjectById(id, info) || !lib.projectFolderExists(info)) {
        ESP_LOGW(TAG, "The project %s is not on the card", id.c_str());
        showToast(strings.get("storage.project_missing"));
        return false;
    }

    // Put the files of the project in a known state and look for the complete text of a save
    // that did not end. The check comes before the manuscript is read.
    RecoveryCheck recovery = checkProjectRecovery(id);
    if (recovery.repair != ESP_OK) {
        // A file could not move. The manuscript is missing, and the text is where it was.
        // The project does not open: an open project without a manuscript takes the next
        // save of an empty document, and the user would not see the text that is on the card.
        // The user can open the project again; the repair runs again.
        ESP_LOGE(TAG, "The files of %s need a repair that did not end", id.c_str());
        showToast(strings.get("storage.repair_failed"));
        return false;
    }
    // The folder is the folder of the id. `info.path` is what an older version wrote; the
    // device does not read or write through it.
    std::string path = getProjectDir(id) + "/";

    std::string content;
    esp_err_t err = scribe::readWholeFile(path + "manuscript.md", content, scribe::kMaxManuscriptBytes);
    if (err == ESP_OK && !fitsDocument(content)) err = ESP_ERR_INVALID_SIZE;
    if (err != ESP_OK && err != ESP_ERR_NOT_FOUND) {
        // Do not replace a manuscript that the card cannot give back, or that is too large
        // for the memory. The editor keeps the open document.
        ESP_LOGE(TAG, "Cannot read the manuscript of %s: %s", id.c_str(), esp_err_to_name(err));
        showToast(strings.get(err == ESP_ERR_INVALID_SIZE ? "storage.file_too_large"
                                                          : "storage.read_error"));
        return false;
    }

    // Text that the user wrote when the card was not usable has no project
    std::string loose_text;
    if (current_project_id_.empty() && editor_->getLength() > 0) {
        loose_text = editor_->getText();
        if (!content.empty()) {
            // The project has its own text. The text in the editor must not replace it.
            showToast(strings.get("storage.loose_text_blocked"));
            return false;
        }
    }

    if (recovery.needed) {
        // The recovery screen comes after the project is open (see `showEditor`). The text of
        // the stopped save stays on the card until the user decides.
        setRecoveredContent(id, std::move(recovery.content), recovery.content_valid);
    } else {
        recovered_project_id_.clear();
        recovered_content_.reset();
    }

    invalidateAISuggestion();
    current_project_id_ = id;
    current_project_name_ = info.name;
    current_project_path_ = path;
    editor_->load(content);
    unsaved_changes_ = false;

    // The project is now the most recent one. The app writes the library from the storage
    // task.
    lib.touchProjectOpened(id, getCurrentTimeISO());
    session_start_words_ = editor_->getWordCount();

    // The app sets the save state for the new document and writes the library file.
    if (project_opened_cb_) {
        project_opened_cb_(id);
    }

    if (!loose_text.empty()) {
        // The text that had no project is now the text of this project. The card does not
        // have the text: the document is "unsaved" until the app saves it.
        editor_->load(loose_text);
        editor_->moveCursor(loose_text.size());
        session_start_words_ = editor_->getWordCount();
        unsaved_changes_ = true;
        if (isRecoveryPending()) {
            // The text that had no project stays in the editor: a restore cannot replace it.
            // The recovery screen offers "Keep current".
            recovery_select_restore_ = false;
        }
        if (save_request_cb_) {
            save_request_cb_();
        }
        return true;
    }

    if (err == ESP_ERR_NOT_FOUND) {
        // There is no manuscript. The project is empty until the next save.
        showToast(strings.get("storage.manuscript_missing"));
        return true;
    }

    // Come back to the position of the last session
    SessionState& session = SessionState::getInstance();
    EditorState state;
    if (session.loadEditorState(id, state) == ESP_OK) {
        editor_->moveCursor(state.cursor_pos);
    }
    // The cloud backup gets the text that came from the card. The service starts no upload
    // when this text is on GitHub already.
    (void)queueCurrentDocumentForBackup();
    return true;
}

void UIApp::archiveProject(const std::string& id) {
    if (id == current_project_id_ && project_archive_request_cb_) {
        // The app saves the open document first. Then it calls `completeProjectArchive`, so
        // the archive has the latest text.
        project_archive_request_cb_(id);
        return;
    }
    completeProjectArchive(id);
}

void UIApp::completeProjectArchive(const std::string& id) {
    ProjectLibrary& lib = ProjectLibrary::getInstance();
    if (lib.archiveProject(id) != ESP_OK) {
        showToast(Strings::getInstance().get("storage.write_error"));
        return;
    }

    if (id == current_project_id_) {
        // The folder of the project is in the archive now. The editor must not write to it
        detachCurrentProject();
    }
    refreshProjectList();
}

void UIApp::detachCurrentProject() {
    invalidateAISuggestion();
    current_project_id_.clear();
    current_project_name_.clear();
    current_project_path_.clear();
    if (!recovery_in_flight_) {
        recovered_project_id_.clear();
        recovered_content_.reset();
    }
    session_start_words_ = 0;
    unsaved_changes_ = false;
    if (editor_) {
        editor_->load("");
    }
    updateEditor();
}

void UIApp::handleStorageFormatted() {
    // The card has a new file system. The open project and the settings file on the card
    // are gone. The storage task read the project list of the new card before the app
    // reported the format.
    if (!current_project_id_.empty()) {
        // The folder of the open project is gone. The editor must not write to it.
        detachCurrentProject();
    }
    refreshProjectList();

    // The format removed the settings file. Write the settings from the memory to the card.
    markSettingsDirty();

    // Text that the user wrote without a project gets a project on the new card
    ensureProjectForLooseText();
}

bool UIApp::handleCardAvailable() {
    refreshProjectList();
    ensureProjectForLooseText();
    return reloadCurrentProject();
}

bool UIApp::reloadCurrentProject() {
    if (recovery_in_flight_) return false;
    // The function returns true when the text in the editor is the text on the card.
    if (!editor_) {
        return true;
    }
    if (current_project_id_.empty()) {
        return editor_->getLength() == 0;
    }

    ProjectLibrary& lib = ProjectLibrary::getInstance();
    ProjectInfo info;
    if (!lib.getProjectById(current_project_id_, info) || !lib.projectFolderExists(info)) {
        // The card may have changed, or a duplicate ID may block this folder.
        // Never clear a draft that has not reached the card.
        if (unsaved_changes_) {
            invalidateAISuggestion();
            current_project_id_.clear();
            current_project_name_.clear();
            current_project_path_.clear();
            recovered_project_id_.clear();
            recovered_content_.reset();
            showToast(Strings::getInstance().get("storage.project_missing"));
            return false;
        }
        detachCurrentProject();
        showToast(Strings::getInstance().get("storage.project_missing"));
        return true;
    }

    // The card comes back (USB drive mode, a new card): the files can be in the state of a
    // stopped save. The recovery check comes before the manuscript is read.
    RecoveryCheck recovery = checkProjectRecovery(current_project_id_);
    if (recovery.repair != ESP_OK) {
        // The manuscript is missing and the repair could not put it back. The reload reads
        // nothing then and the editor would show an empty document. The editor keeps its
        // text, which is the text that the card had before.
        ESP_LOGE(TAG, "The files of %s need a repair that did not end", current_project_id_.c_str());
        showToast(Strings::getInstance().get("storage.repair_failed"));
        return false;
    }
    const RecoveryDecision decision = decideRecovery(recovery, unsaved_changes_);
    if (decision != RecoveryDecision::Nothing) {
        setRecoveredContent(current_project_id_, std::move(recovery.content), recovery.content_valid);
        if (decision == RecoveryDecision::KeepTheEditorText) {
            // The text on the card is older than the text in the editor. It goes to the
            // snapshots folder without a question.
            requestRecoveryAction(false);
        }
        // The app shows the recovery screen. The editor keeps its text until the decision.
        return false;
    }

    if (unsaved_changes_) {
        // Text that is not on the card stays in the memory. The next save writes it.
        return false;
    }

    std::string content;
    esp_err_t err = scribe::readWholeFile(current_project_path_ + "manuscript.md", content, scribe::kMaxManuscriptBytes);
    if (err == ESP_OK && !fitsDocument(content)) err = ESP_ERR_INVALID_SIZE;
    if (err == ESP_ERR_NOT_FOUND) {
        // The computer deleted the manuscript
        content.clear();
    } else if (err != ESP_OK) {
        // Keep the text that is in the memory
        showToast(Strings::getInstance().get(err == ESP_ERR_INVALID_SIZE ? "storage.file_too_large"
                                                                        : "storage.read_error"));
        return false;
    }

    if (content == editor_->textRef()) {
        return true;
    }

    const size_t cursor = editor_->getCursor().pos;
    invalidateAISuggestion();
    editor_->load(content);
    editor_->moveCursor(cursor > content.size() ? content.size() : cursor);
    updateEditor();
    return true;
}

void UIApp::handleExport(const std::string& type) {
    ESP_LOGI(TAG, "Export: %s", type.c_str());

    if (!editor_ || !export_screen_) {
        return;
    }

    const bool known = type == "send_to_computer" || type == "sd_md" || type == "sd_txt";
    if (!known) {
        return;
    }

    // The open document goes to the card before the device changes its USB mode, and before
    // it writes a file. The app does the save, then it calls `runExportCommand`.
    if (export_command_request_cb_ && export_command_request_cb_(type)) {
        return;
    }
    runExportCommand(type);
}

void UIApp::runExportCommand(const std::string& command) {
    if (!editor_ || !export_screen_) {
        return;
    }

    if (command == "send_to_computer") {
        // The user can leave the screen during the save. The instructions are then of no use.
        if (current_screen_ == ScreenType::Export) {
            export_screen_->showSendInstructions();
        }
        return;
    }

    if (command == "sd_md") {
        exportToCard(".md");
    } else if (command == "sd_txt") {
        exportToCard(".txt");
    }
}

void UIApp::exportToCard(const char* extension) {
    if (current_project_path_.empty() || !export_request_cb_) {
        export_screen_->showComplete(Strings::getInstance().get("export.failed"));
        return;
    }
    if (export_in_progress_) {
        return;
    }

    export_screen_->updateProgress();
    export_in_progress_ = true;

    // The storage task writes the file. The SD card is slow: the write must not stop the UI.
    if (!export_request_cb_(current_project_id_, editor_->textRef(), extension)) {
        export_in_progress_ = false;
        export_screen_->showComplete(Strings::getInstance().get("export.failed"));
    }
}

void UIApp::handleExportResult(bool success) {
    if (!export_in_progress_) {
        return;
    }
    export_in_progress_ = false;

    const char* message = Strings::getInstance().get(success ? "export.done" : "export.failed");
    if (export_screen_ && current_screen_ == ScreenType::Export) {
        export_screen_->showComplete(message);
    } else {
        showToast(message);
    }
}

void UIApp::startSendToComputer() {
    if (!editor_ || !export_screen_ || export_in_progress_) {
        return;
    }

    std::string content = editor_->getText();
    if (content.empty()) {
        export_screen_->show();
        export_screen_->showComplete(Strings::getInstance().get("export.send_empty"));
        return;
    }

    SendToComputer& sender = SendToComputer::getInstance();
    export_screen_->showSendRunning();
    export_in_progress_ = true;
    // A result with another number comes from an earlier send that the user stopped
    ++send_session_;
    const uint32_t session = send_session_;

    // The sender reports from its own task. LVGL calls must run on the UI task. The result
    // must arrive, thus the sender waits for a free place in the queue.
    esp_err_t ret = sender.start(
        std::move(content),
        [this, session](const SendResult& result) {
            runOnUiWaiting([this, session, result]() { handleSendResult(session, result); }, 2000);
        },
        [this, session](size_t sent, size_t total) {
            // A progress message can get lost: the next one comes half a second later
            runOnUi([this, session, sent, total]() { updateSendProgress(session, sent, total); });
        });
    if (ret == ESP_OK) {
        return;
    }

    export_in_progress_ = false;
    const char* key = (ret == ESP_ERR_NOT_SUPPORTED) ? "export.send_unavailable" : "export.failed";
    export_screen_->show();
    export_screen_->showComplete(Strings::getInstance().get(key));
}

void UIApp::cancelSendToComputer() {
    if (!export_screen_) {
        return;
    }
    if (export_in_progress_) {
        SendToComputer::getInstance().stop();
        export_in_progress_ = false;
    }
    export_screen_->show();
}

void UIApp::updateSendProgress(uint32_t session, size_t sent, size_t total) {
    if (!export_in_progress_ || !export_screen_ || session != send_session_ ||
        current_screen_ != ScreenType::Export) {
        return;
    }
    Strings& strings = Strings::getInstance();
    const int percent = sendPercent(sent, total);
    export_screen_->showProgress(strings.format("export.send_progress",
                                                {{"percent", std::to_string(percent)}})
                                     .c_str());
}

void UIApp::handleSendResult(uint32_t session, const SendResult& result) {
    if (!export_screen_ || session != send_session_) {
        // The result of an earlier send
        return;
    }
    const bool active = export_in_progress_;
    export_in_progress_ = false;

    // The rules are in `decideSendEnd()` (send_outcome.h)
    const SendEndDecision decision = decideSendEnd(active, result);
    if (decision.screen == SendEnding::ShowList) {
        // The user stopped the send with Esc or **Stop**. The list is open already
        export_screen_->show();
    }
    if (decision.screen == SendEnding::Done) {
        export_screen_->showSendDone();
    }
    if (decision.message == SendMessage::None) {
        return;
    }

    const std::string text = sendResultText(decision.message, result);
    if (decision.message == SendMessage::Stopped) {
        // A toast: the list is open
        showToast(text.c_str());
        return;
    }
    // The screen stays in the sending mode. The keyboard can be off, thus the screen shows a
    // **Back** button. Enter or Esc also goes back to the list.
    export_screen_->showSendEnded(text.c_str());
}

// Put the decision of the user in the queue of the storage task. The function returns false
// and keeps the recovery screen when the request cannot start.
bool UIApp::requestRecoveryAction(bool restore) {
    if (recovery_in_flight_) return false;
    if (!recovery_action_cb_ || !recovery_action_cb_(restore, recovered_project_id_, recovered_content_)) {
        ESP_LOGE(TAG, "The recovery request cannot start");
        showToast(Strings::getInstance().get("storage.write_error"));
        if (current_screen_ != ScreenType::Recovery) {
            showRecovery();
        }
        return false;
    }
    recovery_in_flight_ = true;
    return true;
}

void UIApp::checkCurrentProjectRecovery() {
    // A save of the open project did not start: a complete text of a save that did not end is
    // on the card.
    if (current_project_id_.empty() || isRecoveryPending()) {
        return;
    }
    RecoveryCheck recovery = checkProjectRecovery(current_project_id_);
    if (recovery.repair != ESP_OK) {
        // The repair could not put the manuscript back. Nothing moves here: the save stays
        // blocked, the user hears it, and the next open of the project runs the repair again.
        ESP_LOGE(TAG, "The files of %s need a repair that did not end", current_project_id_.c_str());
        showToast(Strings::getInstance().get("storage.repair_failed"));
        return;
    }
    const RecoveryDecision decision = decideRecovery(recovery, unsaved_changes_);
    if (decision == RecoveryDecision::Nothing) {
        // The repair put the files in order. The next save starts.
        return;
    }
    setRecoveredContent(current_project_id_, std::move(recovery.content), recovery.content_valid);
    if (decision == RecoveryDecision::KeepTheEditorText) {
        // The text on the card is older than the text in the editor. It goes to the snapshots
        // folder without a question. The save starts when the storage task is done.
        requestRecoveryAction(false);
        return;
    }
    showRecovery();
}

void UIApp::handleRecovery(bool restore) {
    ESP_LOGI(TAG, "Recovery: %s", restore ? "restore" : "keep current");

    const std::string project_id = recovered_project_id_;
    if (project_id.empty()) {
        showEditor();
        return;
    }
    // A restore replaces the text of the editor with the text on the card. The editor has
    // text that is not on the card (text that had no project): that text must not go away,
    // thus the user keeps the text of the editor.
    const bool can_restore = restore && editor_ && !unsaved_changes_ &&
                             project_id == current_project_id_;
    // The storage task does the moves. The screen stays until the result comes.
    if (restore && (!can_restore || !recovered_content_)) {
        showToast(Strings::getInstance().get("storage.read_error"));
        return;
    }
    (void)requestRecoveryAction(restore);
}

bool UIApp::handleRecoveryRestored(bool ok) {
    recovery_in_flight_ = false;
    Strings& strings = Strings::getInstance();
    if (!ok || !editor_ || !recovered_content_ || recovered_project_id_ != current_project_id_ ||
        unsaved_changes_) {
        showToast(strings.get("storage.write_error"));
        return false;
    }
    invalidateAISuggestion();
    editor_->load(*recovered_content_);
    session_start_words_ = editor_->getWordCount();
    unsaved_changes_ = false;
    updateEditor();
    showToast(strings.get("storage.recovery_done"));
    recovered_content_.reset();
    recovered_project_id_.clear();
    showEditor();
    return true;
}

void UIApp::handleRecoveryDiscarded(bool ok) {
    recovery_in_flight_ = false;
    Strings& strings = Strings::getInstance();
    if (!ok) {
        // The text is still on the card. The screen stays when it is up; else it comes, and
        // the user can repeat.
        showToast(strings.get("storage.write_error"));
        if (current_screen_ != ScreenType::Recovery) {
            showRecovery();
        }
        return;
    }
    recovered_content_.reset();
    recovered_project_id_.clear();
    if (current_screen_ == ScreenType::Recovery) {
        showEditor();
    }
}

bool UIApp::handleKeyEvent(const KeyEvent& event) {
    if (!event.pressed || !event.repeat) {
        // A repeat of a held key is not a new input of the user.
        ++input_generation_;
    }
    if (!event.pressed) {
        return false;
    }
    // The keyboard host repeats a key that the user holds. A screen gets only the repeats
    // of text, cursor movement, and deletion. A command must not run many times.
    if (event.repeat && !event.canRepeat()) {
        return true;
    }

    PowerManager::getInstance().resetActivityTimer();

    if (current_screen_ == ScreenType::AIPrompt && ai_prompt_) {
        if (event.key == KeyEvent::Key::TAB) {
            changeAIScope(false);
            return true;
        }
        if (event.key == KeyEvent::Key::ESC) {
            hideAIPrompt();
            return true;
        }
        if (event.key == KeyEvent::Key::ENTER) {
            submitAIPrompt();
            return true;
        }
        if (event.key == KeyEvent::Key::BACKSPACE) {
            ai_prompt_->backspacePrompt();
            return true;
        }
        if (event.isPrintable() && !event.ctrl && !event.alt && !event.meta) {
            ai_prompt_->appendPromptText(event.textString());
            return true;
        }
        return true;
    }

    // The bar is over the editor. A different screen gets its own keys.
    if (magic_bar_ && magic_bar_->isVisible() && current_screen_ == ScreenType::Editor) {
        if (event.key == KeyEvent::Key::ESC) {
            magic_bar_->discardSuggestion();
            return true;
        }
        if (event.key == KeyEvent::Key::ENTER) {
            if (magic_bar_->isReady()) {
                magic_bar_->acceptSuggestion();
            }
            return true;
        }
    }

    // A dialog covers the screen. It gets each key. The shortcuts of the brightness stay
    // available, so that the user can read the dialog on a dark display.
    if (dialogVisible()) {
        if (event.ctrl && event.shift && event.key == KeyEvent::Key::UP) {
            adjustBrightness(10);
            return true;
        }
        if (event.ctrl && event.shift && event.key == KeyEvent::Key::DOWN) {
            adjustBrightness(-10);
            return true;
        }
        handleDialogKey(event);
        return true;
    }

    // The global shortcuts must not open a different screen while the computer has the
    // card, while a format runs, or while a mandatory recovery decision is active.
    bool allow_global = (current_screen_ != ScreenType::UsbStorage) &&
                        (current_screen_ != ScreenType::Recovery) &&
                        !storage_format_in_progress_ && !recovery_in_flight_ &&
                        !StorageManager::getInstance().isSuspended();
    if (current_screen_ == ScreenType::Export && export_screen_) {
        if (export_screen_->isSendInstructions() || export_in_progress_) {
            allow_global = false;
        }
    }

    if (allow_global) {
        if (event.ctrl && event.shift && event.key == KeyEvent::Key::UP) {
            adjustBrightness(10);
            return true;
        }
        if (event.ctrl && event.shift && event.key == KeyEvent::Key::DOWN) {
            adjustBrightness(-10);
            return true;
        }
        if (event.ctrl && event.key == KeyEvent::Key::N) {
            showNewProject();
            return true;
        }
        if (event.ctrl && event.key == KeyEvent::Key::O) {
            showProjectSwitcher();
            return true;
        }
        if (event.ctrl && event.key == KeyEvent::Key::E) {
            showExport();
            return true;
        }
        if (event.ctrl && event.key == KeyEvent::Key::COMMA) {
            showSettings();
            return true;
        }
        if (event.ctrl && event.key == KeyEvent::Key::Q) {
            showPowerOffConfirmation();
            return true;
        }
        if (event.key == KeyEvent::Key::F1) {
            toggleHUD();
            return true;
        }
        if (event.meta && event.key == KeyEvent::Key::P) {
            showAIPrompt();
            return true;
        }
    }

    switch (current_screen_) {
        case ScreenType::Menu:
            if (event.key == KeyEvent::Key::ESC) {
                showEditor();
                return true;
            }
            if (event.key == KeyEvent::Key::UP || (event.key == KeyEvent::Key::TAB && event.shift)) {
                menu_screen_->moveSelection(-1);
                return true;
            }
            if (event.key == KeyEvent::Key::DOWN || (event.key == KeyEvent::Key::TAB && !event.shift)) {
                menu_screen_->moveSelection(1);
                return true;
            }
            if (event.key == KeyEvent::Key::ENTER) {
                menu_screen_->selectCurrent();
                return true;
            }
            return true;
        case ScreenType::Projects:
            if (projects_screen_->isArchiveDialogShowing()) {
                if (event.key == KeyEvent::Key::ENTER) {
                    projects_screen_->confirmArchive();
                } else if (event.key == KeyEvent::Key::ESC) {
                    projects_screen_->cancelArchive();
                }
                return true;
            }
            if (event.key == KeyEvent::Key::ESC) {
                showMenu();
                return true;
            }
            if (event.ctrl && event.key == KeyEvent::Key::N) {
                showNewProject();
                return true;
            }
            if ((event.meta || event.ctrl) && event.key == KeyEvent::Key::D) {
                projects_screen_->archiveCurrent();
                return true;
            }
            if (event.key == KeyEvent::Key::UP || (event.key == KeyEvent::Key::TAB && event.shift)) {
                projects_screen_->moveSelection(-1);
                return true;
            }
            if (event.key == KeyEvent::Key::DOWN || (event.key == KeyEvent::Key::TAB && !event.shift)) {
                projects_screen_->moveSelection(1);
                return true;
            }
            if (event.key == KeyEvent::Key::ENTER) {
                projects_screen_->selectCurrent();
                return true;
            }
            if (event.key == KeyEvent::Key::DELETE) {
                projects_screen_->archiveCurrent();
                return true;
            }
            if (event.key == KeyEvent::Key::BACKSPACE) {
                projects_screen_->backspaceQuery();
                return true;
            }
            if (event.isPrintable() && !event.ctrl && !event.alt && !event.meta) {
                projects_screen_->appendQueryText(event.textString());
                return true;
            }
            return true;
        case ScreenType::NewProject:
            if (event.key == KeyEvent::Key::ESC) {
                showMenu();
                return true;
            }
            if (event.key == KeyEvent::Key::ENTER) {
                createProject(new_project_screen_->getName());
                return true;
            }
            if (event.key == KeyEvent::Key::BACKSPACE) {
                new_project_screen_->backspaceName();
                new_project_screen_->clearError();
                return true;
            }
            if (event.isPrintable() && !event.ctrl && !event.alt && !event.meta) {
                new_project_screen_->appendNameText(event.textString());
                new_project_screen_->clearError();
                return true;
            }
            return true;
        case ScreenType::Find:
            if (event.key == KeyEvent::Key::ESC) {
                find_bar_->hide();
                showEditor();
                return true;
            }
            if (event.key == KeyEvent::Key::ENTER) {
                jumpToFindMatch(event.shift ? -1 : 1);
                return true;
            }
            if (event.key == KeyEvent::Key::BACKSPACE) {
                find_bar_->backspaceQuery();
                updateFindMatches();
                return true;
            }
            if (event.isPrintable() && !event.ctrl && !event.alt && !event.meta) {
                find_bar_->appendQueryText(event.textString());
                updateFindMatches();
                return true;
            }
            return true;
        case ScreenType::Export:
            if (event.key == KeyEvent::Key::ESC) {
                if (export_screen_->isSendInstructions() || export_screen_->isSendRunning()) {
                    if (export_in_progress_) {
                        SendToComputer::getInstance().stop();
                        export_in_progress_ = false;
                    }
                    export_screen_->show();
                    return true;
                }
                showEditor();
                return true;
            }
            if (export_screen_->isSendInstructions()) {
                if (event.key == KeyEvent::Key::ENTER) {
                    startSendToComputer();
                }
                return true;
            }
            if (export_in_progress_) {
                // A send to the computer or an export to the card is in progress
                if (event.key == KeyEvent::Key::ESC) {
                    cancelSendToComputer();
                }
                return true;
            }
            if (export_screen_->isSendRunning()) {
                // The send ended. Enter or Esc goes back to the list
                export_screen_->show();
                return true;
            }
            if (event.key == KeyEvent::Key::UP || (event.key == KeyEvent::Key::TAB && event.shift)) {
                export_screen_->moveSelection(-1);
                return true;
            }
            if (event.key == KeyEvent::Key::DOWN || (event.key == KeyEvent::Key::TAB && !event.shift)) {
                export_screen_->moveSelection(1);
                return true;
            }
            if (event.key == KeyEvent::Key::ENTER) {
                export_screen_->selectCurrent();
                return true;
            }
            return true;
        case ScreenType::Settings:
            if (event.key == KeyEvent::Key::ESC) {
                if (settings_screen_ && settings_screen_->handleBack()) {
                    return true;
                }
                showEditor();
                return true;
            }
            if (event.key == KeyEvent::Key::UP || (event.key == KeyEvent::Key::TAB && event.shift)) {
                settings_screen_->moveSelection(-1);
                return true;
            }
            if (event.key == KeyEvent::Key::DOWN || (event.key == KeyEvent::Key::TAB && !event.shift)) {
                settings_screen_->moveSelection(1);
                return true;
            }
            if (event.key == KeyEvent::Key::LEFT) {
                settings_screen_->adjustValue(-1);
                return true;
            }
            if (event.key == KeyEvent::Key::RIGHT) {
                settings_screen_->adjustValue(1);
                return true;
            }
            if (event.key == KeyEvent::Key::ENTER) {
                settings_screen_->selectCurrent();
                return true;
            }
            return true;
        case ScreenType::Help:
            if (event.key == KeyEvent::Key::ESC || event.key == KeyEvent::Key::ENTER) {
                showEditor();
                return true;
            }
            return true;
        case ScreenType::Recovery: {
            const bool can_restore = recovered_content_ && !unsaved_changes_ &&
                                     recovered_project_id_ == current_project_id_;
            if (event.key == KeyEvent::Key::UP || event.key == KeyEvent::Key::DOWN ||
                event.key == KeyEvent::Key::TAB) {
                recovery_select_restore_ = can_restore ? !recovery_select_restore_ : false;
                recovery_screen_->setSelectedRestore(recovery_select_restore_);
                return true;
            }
            if (event.key == KeyEvent::Key::ENTER) {
                handleRecovery(can_restore && recovery_select_restore_);
                return true;
            }
            if (event.key == KeyEvent::Key::ESC) {
                handleRecovery(false);
                return true;
            }
            return true;
        }
        case ScreenType::FirstRun:
            if (event.key == KeyEvent::Key::ENTER || event.key == KeyEvent::Key::ESC) {
                showEditor();
                return true;
            }
            // The row of the keyboard layout is the one control of the screen.
            if (event.key == KeyEvent::Key::LEFT) {
                first_run_screen_->adjustLayout(-1);
                return true;
            }
            if (event.key == KeyEvent::Key::RIGHT) {
                first_run_screen_->adjustLayout(1);
                return true;
            }
            return true;
        case ScreenType::PowerOff:
            if (event.key == KeyEvent::Key::ESC) {
                handlePowerOffCancel();
                return true;
            }
            if (event.key == KeyEvent::Key::ENTER) {
                handlePowerOffConfirm();
                return true;
            }
            return true;
        case ScreenType::Bluetooth:
            if (bluetooth_) bluetooth_->handle(event);
            return true;
        case ScreenType::Advanced:
            if (event.key == KeyEvent::Key::ESC) {
                showSettings();
                return true;
            }
            if (event.key == KeyEvent::Key::UP || (event.key == KeyEvent::Key::TAB && event.shift)) {
                advanced_screen_->moveSelection(-1);
                return true;
            }
            if (event.key == KeyEvent::Key::DOWN || (event.key == KeyEvent::Key::TAB && !event.shift)) {
                advanced_screen_->moveSelection(1);
                return true;
            }
            if (event.key == KeyEvent::Key::ENTER) {
                advanced_screen_->selectCurrent();
                return true;
            }
            return true;
        case ScreenType::Storage:
            if (event.key == KeyEvent::Key::ESC) {
                if (storage_screen_ && storage_screen_->isConfirmVisible()) {
                    storage_screen_->cancelConfirm();
                } else {
                    showAdvanced();
                }
                return true;
            }
            if (event.key == KeyEvent::Key::UP || (event.key == KeyEvent::Key::TAB && event.shift)) {
                storage_screen_->moveSelection(-1);
                return true;
            }
            if (event.key == KeyEvent::Key::DOWN || (event.key == KeyEvent::Key::TAB && !event.shift)) {
                storage_screen_->moveSelection(1);
                return true;
            }
            if (event.key == KeyEvent::Key::ENTER) {
                storage_screen_->selectCurrent();
                return true;
            }
            return true;
        case ScreenType::UsbStorage:
            if (event.key == KeyEvent::Key::ESC) {
                if (usb_storage_request_cb_) {
                    usb_storage_request_cb_(false);
                } else {
                    showAdvanced();
                }
                return true;
            }
            return true;
        case ScreenType::Diagnostics:
            if (event.key == KeyEvent::Key::ESC) {
                showAdvanced();
                return true;
            }
            if (event.key == KeyEvent::Key::UP || (event.key == KeyEvent::Key::TAB && event.shift)) {
                diagnostics_screen_->moveSelection(-1);
                return true;
            }
            if (event.key == KeyEvent::Key::DOWN || (event.key == KeyEvent::Key::TAB && !event.shift)) {
                diagnostics_screen_->moveSelection(1);
                return true;
            }
            if (event.key == KeyEvent::Key::ENTER) {
                // A row with a fact exports the report. The row to go back closes the screen.
                diagnostics_screen_->selectCurrent();
            }
            return true;
        case ScreenType::AI:
            // The screen has a form: the keys type the API key and select the buttons.
            if (ai_screen_) {
                ai_screen_->handleKeyEvent(event);
            }
            return true;
        case ScreenType::Backup:
            handleBackupKeyEvent(event);
            return true;
        case ScreenType::WiFi:
            if (wifi_screen_ && wifi_screen_->handleKeyEvent(event)) {
                return true;
            }
            if (event.key == KeyEvent::Key::ESC) {
                showAdvanced();
                return true;
            }
            return true;
        case ScreenType::Editor:
        default:
            // The first key that makes text opens the first project when there is none
            if (editor_ && current_project_id_.empty() && keyCanEditText(event)) {
                ensureFirstProject();
            }
            return false;
    }
}

bool UIApp::isEditorActive() const {
    return current_screen_ == ScreenType::Editor;
}

void UIApp::setRecoveredContent(const std::string& project_id, std::string content,
                                bool valid) {
    recovered_project_id_ = project_id;
    recovered_content_ = valid ? std::make_shared<const std::string>(std::move(content)) : nullptr;
    recovery_select_restore_ = valid;
}

void UIApp::updateHUD() {
    if (!editor_screen_ || !editor_) {
        return;
    }

    size_t total = editor_->getWordCount();
    size_t today = total >= session_start_words_ ? (total - session_start_words_) : 0;
    editor_screen_->setHUDProjectName(current_project_name_.empty()
        ? Strings::getInstance().get("project.untitled")
        : current_project_name_);
    editor_screen_->setHUDWordCounts(today, total);

    // The main task reads the battery. The HUD shows the last value: an I2C read for each
    // key would stop the UI task.
    Battery& battery = Battery::getInstance();
    editor_screen_->setHUDBattery(battery.getPercentage(), battery.isCharging());

    // The state of the save. Routine saves are quiet: "Saved" or "Saving". A warning stays
    // visible while the text is in the memory only: after a failed save, or when the card
    // cannot take the text now.
    Strings& strings = Strings::getInstance();
    if (save_failed_) {
        editor_screen_->setHUDSaveState(strings.get("hud.save_failed"), true);
    } else if (saving_) {
        editor_screen_->setHUDSaveState(strings.get("hud.saving"));
    } else if (unsaved_changes_) {
        StorageManager& storage = StorageManager::getInstance();
        const bool card_ready =
            storage.isMounted() && !storage.isSuspended() && !isRecoveryPending() &&
            !current_project_id_.empty();
        editor_screen_->setHUDSaveState(strings.get(card_ready ? "hud.unsaved" : "hud.save_waiting"),
                                        !card_ready);
    } else {
        editor_screen_->setHUDSaveState(strings.get("hud.saved"));
    }

    // The backup is on only when the device has a token and a target.
    GitHubBackup& backup = GitHubBackup::getInstance();
    const char* backup_text = strings.get("hud.backup_off");
    if (settings_.backup_enabled && backup.isConfigured()) {
        switch (backup.getStatus()) {
            case BackupStatus::QUEUED:
                backup_text = strings.get("hud.backup_queued");
                break;
            case BackupStatus::SYNCING:
                backup_text = strings.get("hud.backup_syncing");
                break;
            case BackupStatus::SUCCESS:
            case BackupStatus::CONFLICT:
                // The device saved the copy of the device as a second file: the text is on
                // GitHub.
                backup_text = strings.get("hud.backup_synced");
                break;
            case BackupStatus::FAILED:
                backup_text = strings.get("hud.backup_failed");
                break;
            case BackupStatus::IDLE:
                // After the start of the device, the first upload comes with the next save,
                // or with the open of a project.
                backup_text = strings.get(backup.getLastSyncTime() > 0 ? "hud.backup_synced"
                                                                     : "hud.backup_queued");
                break;
        }
    }
    editor_screen_->setHUDBackupState(backup_text);

    AIAssist& ai = AIAssist::getInstance();
    editor_screen_->setHUDAIState(ai.isEnabled() ? strings.get("hud.ai_on") : strings.get("hud.ai_off"));
}

void UIApp::updateFindMatches() {
    if (!editor_ || !find_bar_) {
        return;
    }
    std::string query = find_bar_->getQuery();
    find_matches_ = editor_->find(query);
    find_index_ = 0;

    if (query.empty()) {
        find_bar_->showNoResults();
        return;
    }

    if (find_matches_.empty()) {
        find_bar_->showNoResults();
        return;
    }

    find_bar_->showMatch(1, static_cast<int>(find_matches_.size()));
    jumpToFindMatch(0);
}

void UIApp::jumpToFindMatch(int direction) {
    if (!editor_ || find_matches_.empty()) {
        find_bar_->showNoResults();
        return;
    }

    if (direction > 0) {
        find_index_ = (find_index_ + 1) % find_matches_.size();
    } else if (direction < 0) {
        if (find_index_ == 0) {
            find_index_ = find_matches_.size() - 1;
        } else {
            find_index_--;
        }
    }

    const auto& match = find_matches_[find_index_];
    editor_->moveCursor(match.start);
    updateEditor();
    find_bar_->showMatch(static_cast<int>(find_index_ + 1), static_cast<int>(find_matches_.size()));
}

void UIApp::showToastInternal(const char* message, uint32_t duration_ms) {
    const Theme::Colors& colors = Theme::getColors();
    int toast_width = LV_HOR_RES - Theme::scalePx(60);
    int toast_height = Theme::scalePx(50);
    int toast_offset = -Theme::scalePx(20);
    if (!toast_) {
        toast_ = lv_obj_create(lv_layer_top());
        lv_obj_set_size(toast_, toast_width, toast_height);
        lv_obj_align(toast_, LV_ALIGN_BOTTOM_MID, 0, toast_offset);
        lv_obj_set_style_bg_opa(toast_, LV_OPA_80, 0);
        lv_obj_set_style_border_width(toast_, 0, 0);
        // A message must not take a touch. The touch goes to the object below the message.
        lv_obj_remove_flag(toast_, static_cast<lv_obj_flag_t>(LV_OBJ_FLAG_CLICKABLE |
                                                             LV_OBJ_FLAG_CLICK_FOCUSABLE));
        lv_obj_add_flag(toast_, LV_OBJ_FLAG_HIDDEN);

        toast_label_ = lv_label_create(toast_);
        lv_obj_center(toast_label_);
    }

    lv_obj_set_size(toast_, toast_width, toast_height);
    lv_obj_align(toast_, LV_ALIGN_BOTTOM_MID, 0, toast_offset);
    lv_obj_set_style_bg_color(toast_, colors.fg, 0);
    lv_obj_set_style_text_color(toast_label_, colors.text, 0);
    lv_obj_set_style_text_font(toast_label_, Theme::getUIFont(Theme::UiFontRole::Body), 0);
    lv_label_set_text(toast_label_, message);
    // A dialog that is open must not cover the message.
    lv_obj_move_foreground(toast_);
    lv_obj_clear_flag(toast_, LV_OBJ_FLAG_HIDDEN);

    if (!toast_timer_) {
        toast_timer_ = lv_timer_create([](lv_timer_t* timer) {
            UIApp* app = static_cast<UIApp*>(lv_timer_get_user_data(timer));
            if (app && app->toast_) {
                lv_obj_add_flag(app->toast_, LV_OBJ_FLAG_HIDDEN);
            }
        }, duration_ms, this);
    } else {
        lv_timer_set_period(toast_timer_, duration_ms);
        lv_timer_reset(toast_timer_);
    }
}

void UIApp::applySettings() {
    if (current_orientation_ != settings_.display_orientation) {
        current_orientation_ = settings_.display_orientation;
        applyDisplayOrientation();
    }

    Theme::setUiScalePercent(settings_.ui_scale);
    Theme::applyTheme(settings_.theme_id.c_str());
    if (editor_screen_) {
        int base_margin = 20;
        if (settings_.editor_margin == 0) {
            base_margin = 10;
        } else if (settings_.editor_margin == 2) {
            base_margin = 30;
        }
        editor_screen_->setEditorFont(Theme::getEditorFont(settings_.editor_font_id.c_str(), settings_.font_size));
        editor_screen_->setEditorMargin(Theme::scalePx(base_margin));
        editor_screen_->setTypewriterMode(settings_.typewriter_mode);
    }
    writeBacklight(settings_.brightness);
    setKeyboardLayout(intToLayout(settings_.keyboard_layout));
    // The policy of the WiFi decides when the WiFi is on. The next tick acts on the mode.
    wifi_policy_.setMode(settings_.wifi_mode == WifiMode::Auto ? WiFiPolicy::Mode::Auto
                                                                : WiFiPolicy::Mode::Off);

    // The target and the switch of the cloud backup come from the settings.
    applyBackupSettings();

    AutoSleepTimeout timeout = AutoSleepTimeout::OFF;
    switch (settings_.auto_sleep) {
        case 1:
            timeout = AutoSleepTimeout::MIN_5;
            break;
        case 2:
            timeout = AutoSleepTimeout::MIN_15;
            break;
        case 3:
            timeout = AutoSleepTimeout::MIN_30;
            break;
        default:
            timeout = AutoSleepTimeout::OFF;
            break;
    }

    PowerManager& power = PowerManager::getInstance();
    power.setAutoSleepTimeout(timeout);
    if (timeout == AutoSleepTimeout::OFF) {
        power.stopActivityMonitoring();
    } else {
        power.startActivityMonitoring();
    }

    if (settings_screen_) {
        settings_screen_->setSettings(settings_);
    }
}

void UIApp::adjustBrightness(int delta) {
    int next = settings_.brightness + delta;
    if (next < 0) next = 0;
    if (next > 100) next = 100;
    if (next == settings_.brightness) {
        return;
    }
    settings_.brightness = next;
    markSettingsDirty();
    writeBacklight(settings_.brightness);
    if (settings_screen_) {
        settings_screen_->setSettings(settings_);
    }
}

void UIApp::applyDisplayOrientation() {
    if (!MIPIDSI::getLVGLDisplay()) {
        return;
    }
    // The numbers are the values of the setting "Display orientation". The mapping is the
    // same as the mapping of the automatic orientation.
    MIPIDSI::Orientation orientation = MIPIDSI::Orientation::LANDSCAPE;
    if (settings_.display_orientation == 1) {
        orientation = MIPIDSI::Orientation::LANDSCAPE;
    } else if (settings_.display_orientation == 2) {
        orientation = MIPIDSI::Orientation::PORTRAIT;
    } else if (settings_.display_orientation == 3) {
        orientation = MIPIDSI::Orientation::LANDSCAPE_INVERTED;
    } else if (settings_.display_orientation == 4) {
        orientation = MIPIDSI::Orientation::PORTRAIT_INVERTED;
    } else {
        MIPIDSI::Orientation imu_orientation = MIPIDSI::Orientation::LANDSCAPE;
        if (getImuOrientation(imu_orientation)) {
            orientation = imu_orientation;
        }
    }
    MIPIDSI::setOrientation(orientation);
    if (editor_screen_) {
        editor_screen_->handleDisplayResize();
    }
    current_orientation_ = settings_.display_orientation;
}

void UIApp::updateAutoOrientation() {
    if (settings_.display_orientation != 0) {
        return;
    }
    if (!MIPIDSI::getLVGLDisplay()) {
        return;
    }

    MIPIDSI::Orientation imu_orientation = MIPIDSI::Orientation::LANDSCAPE;
    if (!getImuOrientation(imu_orientation)) {
        return;
    }

    if (imu_orientation == MIPIDSI::getOrientation()) {
        return;
    }

    MIPIDSI::setOrientation(imu_orientation);
    if (editor_screen_) {
        editor_screen_->handleDisplayResize();
    }
}

void UIApp::handlePowerOffConfirm() {
    if (power_off_dialog_) {
        power_off_dialog_->hide();
    }
    // A held Enter key repeats. The repeats must not confirm the dialog again.
    current_screen_ = ScreenType::Editor;

    // The app saves the document, writes the settings, and unmounts the card. Then the
    // power goes off.
    if (power_off_request_cb_) {
        power_off_request_cb_();
    } else {
        PowerManager::getInstance().powerOff();
    }
}

void UIApp::handlePowerOffCancel() {
    if (power_off_dialog_) {
        power_off_dialog_->hide();
    }
    showEditor();
}
