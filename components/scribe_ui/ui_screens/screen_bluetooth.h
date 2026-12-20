#pragma once
#include "ble_keyboard.h"
#include <lvgl.h>
#include <functional>
#include <vector>

class ScreenBluetooth {
public:
    void show(std::function<void()> back);
    void update(const BleKeyboard::Status& status);
    void handle(const KeyEvent& event);
private:
    void select();
    void focus();
    void render();
    void back();
    std::function<void()> onBack_;
    lv_obj_t* screen_ = nullptr;
    lv_obj_t* list_ = nullptr;
    lv_obj_t* panel_ = nullptr;
    std::vector<lv_obj_t*> rows_;
    std::vector<int> actions_;
    int selected_ = 0;
    int pending_ = -1;
    int64_t lastTap_ = 0;
    enum class Page { Pair, Manage, ConfirmOff, ConfirmForget };
    Page page_ = Page::Pair;
    bool autoScan_ = false;
    bool selectedDevice_ = false;
    BleKeyboard::Status snapshot_;
};
