#pragma once

#include <lvgl.h>
#include <functional>
#include <vector>

// The Diagnostics screen: the facts of the device in a list (`diagnostics_facts.h`), with the row
// to go back at the end. The Up and Down keys move the selection through the rows. Enter selects
// the row: a row with a fact exports the diagnostics report, and the row to go back closes the
// screen. A touch on the row to go back closes the screen.
class ScreenDiagnostics {
public:
    using CloseCallback = std::function<void()>;
    using ExportCallback = std::function<void()>;

    ScreenDiagnostics();
    ~ScreenDiagnostics();

    void init();
    void show();

    void setCloseCallback(CloseCallback cb) { close_cb_ = cb; }
    void setExportCallback(ExportCallback cb) { export_cb_ = cb; }

    void refreshData();

    // Moves the selection by `delta` rows. After the last row, the selection is on the first row.
    void moveSelection(int delta);
    // Does what the selected row does: a row with a fact exports the report, and the last row
    // goes back.
    void selectCurrent();
    int selectedIndex() const { return selected_index_; }

private:
    lv_obj_t* screen_ = nullptr;
    lv_obj_t* title_label_ = nullptr;
    lv_obj_t* info_list_ = nullptr;
    lv_obj_t* instruction_label_ = nullptr;

    std::vector<lv_obj_t*> rows_;
    int selected_index_ = 0;

    CloseCallback close_cb_;
    ExportCallback export_cb_;

    void createWidgets();
    void updateSystemInfo();
    lv_obj_t* addRow(const char* icon, const char* text);
    void updateSelection();
    static void onRowClicked(lv_event_t* e);
};
