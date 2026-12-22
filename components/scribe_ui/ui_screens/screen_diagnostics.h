#pragma once

#include <lvgl.h>
#include <functional>

// The Diagnostics screen: the facts of the device in a list (`diagnostics_facts.h`), and a row
// to go back. The app exports the diagnostics report with the Enter key.
class ScreenDiagnostics {
public:
    using CloseCallback = std::function<void()>;

    ScreenDiagnostics();
    ~ScreenDiagnostics();

    void init();
    void show();

    void setCloseCallback(CloseCallback cb) { close_cb_ = cb; }

    void refreshData();

private:
    lv_obj_t* screen_ = nullptr;
    lv_obj_t* title_label_ = nullptr;
    lv_obj_t* info_list_ = nullptr;
    lv_obj_t* instruction_label_ = nullptr;

    CloseCallback close_cb_;

    void createWidgets();
    void updateSystemInfo();
    void addInfoRow(const char* icon, const char* text);
    void addBackRow();
};
