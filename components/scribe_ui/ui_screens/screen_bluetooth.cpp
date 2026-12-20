#include "screen_bluetooth.h"
#include "../theme/theme.h"
#include "localization.h"
#include <cstring>
#include <algorithm>
#include <esp_log.h>
#include <esp_timer.h>

namespace {
using namespace BleKeyboard;
enum Row { Confirm = -9, Cancel, Enable, Disable, Scan, Forget, Back, Manage };
const char* statusKey(const Status& s) {
    switch (s.state) {
    case State::Off: return "ble.off";
    case State::Starting: return "ble.starting";
    case State::Idle: return "ble.idle";
    case State::Scanning: return "ble.scanning";
    case State::Results: return s.count ? "ble.choose" : "ble.empty";
    case State::Connecting: return "ble.connecting";
    case State::Searching: return "ble.searching";
    case State::Connected: return "ble.connected";
    case State::Failed: return "ble.failed";
    case State::Unsupported: return "ble.unsupported";
    default: return "ble.unavailable";
    }
}
}
void ScreenBluetooth::show(std::function<void()> backCallback) {
    ESP_LOGI("BLE_KEYBOARD", "Settings opened");
    onBack_ = std::move(backCallback);
    if (!screen_) {
        screen_ = lv_obj_create(nullptr);
        panel_ = lv_obj_create(screen_);
        lv_obj_remove_style_all(panel_);
        lv_obj_remove_flag(panel_, LV_OBJ_FLAG_SCROLLABLE);
    }
    Theme::applyScreenStyle(screen_);
    // The full-size settings list clips at large UI scales. Keep action positions
    // fixed on the 720 px short edge, and scroll only the discovered devices.
    lv_obj_set_size(panel_, 448, 424);
    lv_obj_center(panel_);
    snapshot_ = BleKeyboard::status();
    selected_ = 0;
    pending_ = -1;
    selectedDevice_ = false;
    autoScan_ = snapshot_.enabled && !snapshot_.paired;
    page_ = Page::Pair;
    lastTap_ = esp_timer_get_time();
    lv_screen_load(screen_);
    render();
}
void ScreenBluetooth::render() {
    auto& strings = Strings::getInstance();
    const auto& s = snapshot_;
    const auto& colors = Theme::getColors();
    lv_obj_clean(panel_);
    list_ = nullptr;
    rows_.clear();
    actions_.clear();
    auto label = [&](const char* text, int y, const lv_font_t* font, lv_color_t color) {
        auto* object = lv_label_create(panel_);
        lv_label_set_text(object, text);
        lv_obj_set_width(object, 444);
        lv_label_set_long_mode(object, LV_LABEL_LONG_DOT);
        lv_obj_set_style_text_align(object, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_set_style_text_font(object, font, 0);
        lv_obj_set_style_text_color(object, color, 0);
        lv_obj_align(object, LV_ALIGN_TOP_MID, 0, y);
    };
    label(strings.get("settings.bluetooth"), 4, &lv_font_montserrat_24, colors.text);
    auto status = strings.format(statusKey(s), {{"name", s.name}});
    if (page_ == Page::ConfirmForget) status = strings.get("ble.confirm");
    if (page_ == Page::ConfirmOff) status = strings.get("ble.confirm_off");
    label(status.c_str(), 45, &lv_font_montserrat_18, colors.text);
    auto add = [&](int action, const char* text, int x, int y, int width) {
        auto* row = lv_button_create(action >= 0 ? list_ : panel_);
        lv_obj_set_size(row, width, 60);
        lv_obj_set_pos(row, x, y);
        lv_obj_set_style_radius(row, 10, 0);
        lv_obj_set_style_shadow_width(row, 0, 0);
        lv_obj_set_style_bg_color(row, colors.fg, 0);
        lv_obj_set_style_bg_opa(row, LV_OPA_COVER, 0);
        lv_obj_set_style_border_width(row, 2, 0);
        lv_obj_set_style_border_color(row, colors.border, 0);
        lv_obj_set_style_border_color(row, colors.accent, LV_STATE_CHECKED);
        lv_obj_set_style_text_color(row, colors.text, 0);
        lv_obj_set_style_text_font(row, &lv_font_montserrat_20, 0);
        lv_obj_set_style_pad_all(row, 0, 0);
        auto* caption = lv_label_create(row);
        lv_label_set_text(caption, text);
        lv_label_set_long_mode(caption, LV_LABEL_LONG_DOT);
        lv_obj_set_width(caption, width - 26);
        lv_obj_set_style_text_align(caption, LV_TEXT_ALIGN_CENTER, 0);
        lv_obj_center(caption);
        lv_obj_add_event_cb(row, [](lv_event_t* e) {
            auto* self = static_cast<ScreenBluetooth*>(lv_event_get_user_data(e));
            const int64_t now = esp_timer_get_time();
            if (now - self->lastTap_ < 420000 || self->pending_ >= 0) return;
            auto it = std::find(self->rows_.begin(), self->rows_.end(), lv_event_get_target_obj(e));
            if (it == self->rows_.end()) return;
            self->lastTap_ = now;
            self->pending_ = it - self->rows_.begin();
        }, LV_EVENT_CLICKED, this);
        rows_.push_back(row);
        actions_.push_back(action);
    };
    if (page_ == Page::Pair) {
        if (!s.enabled) add(Enable, strings.get("ble.enable"), 2, 92, 444);
        else if (s.state == State::Scanning || s.state == State::Connecting)
            label(strings.get("ble.hint"), 108, &lv_font_montserrat_16, colors.text_secondary);
        else if (s.state != State::Starting && s.state != State::Unavailable)
            add(Scan, strings.get("ble.pair"), 2, 92, 444);
        if (s.state == State::Scanning || s.state == State::Results) {
            list_ = lv_obj_create(panel_);
            lv_obj_remove_style_all(list_);
            lv_obj_set_pos(list_, 0, 164);
            lv_obj_set_size(list_, 448, 176);
            lv_obj_set_scroll_dir(list_, LV_DIR_VER);
            for (int i = 0; i < s.count; ++i) {
                char text[64];
                snprintf(text, sizeof text, "%s   %d dBm", s.devices[i].name, s.devices[i].rssi);
                add(i, text, 2, 68 * i, 444);
            }
        }
        add(Back, strings.get("settings.back"), 2, 358, 180);
        if (s.enabled) add(Manage, strings.get("ble.manage"), 266, 358, 180);
    } else if (page_ == Page::Manage) {
        add(Cancel, strings.get("settings.back"), 2, 358, 180);
        add(Disable, strings.get("ble.disable"), 2, 92, 444);
        if (s.paired) add(Forget, strings.get("ble.forget"), 2, 174, 444);
    } else {
        add(Cancel, strings.get("ble.cancel"), 2, 180, 180);
        add(Confirm, strings.get(page_ == Page::ConfirmOff ? "ble.disable" : "ble.forget"),
            198, 180, 248);
    }
    selected_ = std::min(selected_, static_cast<int>(rows_.size()) - 1);
    focus();
}
void ScreenBluetooth::focus() {
    for (int i = 0; i < static_cast<int>(rows_.size()); ++i)
        lv_obj_set_state(rows_[i], LV_STATE_CHECKED, i == selected_);
    if (actions_[selected_] >= 0) lv_obj_scroll_to_view(rows_[selected_], LV_ANIM_OFF);
}
void ScreenBluetooth::back() {
    if (page_ != Page::Pair) {
        page_ = page_ == Page::Manage ? Page::Pair : Page::Manage;
        selected_ = 0;
        render();
        return;
    }
    BleKeyboard::request(Action::Cancel);
    onBack_();
}
void ScreenBluetooth::select() {
    const int action = actions_[selected_];
    switch (action) {
    case Back:
    case Cancel: back(); return;
    case Manage: page_ = Page::Manage; break;
    case Disable: page_ = Page::ConfirmOff; break;
    case Forget: page_ = Page::ConfirmForget; break;
    case Confirm:
        if (page_ == Page::ConfirmOff) BleKeyboard::enable(false);
        else BleKeyboard::request(Action::Forget);
        page_ = Page::Pair;
        break;
    case Enable:
        autoScan_ = BleKeyboard::enable(true) && !snapshot_.paired;
        return;
    case Scan: BleKeyboard::request(Action::Scan); return;
    default:
        selectedDevice_ = BleKeyboard::request(Action::Select, action, snapshot_.generation);
        return;
    }
    selected_ = 0;
    render();
}
void ScreenBluetooth::update(const BleKeyboard::Status& s) {
    if (autoScan_ && s.state == State::Idle && page_ == Page::Pair) {
        autoScan_ = false;
        BleKeyboard::request(Action::Scan);
    }
    if (selectedDevice_ && s.state == State::Connected) {
        selectedDevice_ = false;
        onBack_();
        return;
    }
    if (s.state == State::Failed || s.state == State::Unsupported) selectedDevice_ = false;
    if (pending_ >= 0) {
        selected_ = pending_;
        pending_ = -1;
        select();
        return;
    }
    if (s.enabled == snapshot_.enabled && s.paired == snapshot_.paired &&
        s.state == snapshot_.state && s.count == snapshot_.count && s.generation == snapshot_.generation &&
        !memcmp(s.devices, snapshot_.devices, sizeof s.devices)) return;
    const int previous = actions_[selected_];
    const bool firstResult = !snapshot_.count && s.count;
    snapshot_ = s;
    render();
    auto it = std::find(actions_.begin(), actions_.end(), previous);
    selected_ = firstResult || it == actions_.end() ? 0 : it - actions_.begin();
    focus();
}
void ScreenBluetooth::handle(const KeyEvent& e) {
    using Key = KeyEvent::Key;
    if (!e.pressed) return;
    if (e.key == Key::ESC) back();
    else if (e.key == Key::ENTER && !e.repeat) select();
    else if (e.key == Key::UP || e.key == Key::DOWN || e.key == Key::TAB) {
        const int n = rows_.size();
        const int delta = e.key == Key::UP || (e.key == Key::TAB && e.shift) ? -1 : 1;
        selected_ = (selected_ + n + delta) % n;
        focus();
    }
}
