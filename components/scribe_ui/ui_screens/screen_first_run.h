#pragma once

#include <lvgl.h>
#include <functional>

// First run screen. The app shows it when the card has no project: a short tip, the row of the
// keyboard layout, and the way to continue.
class ScreenFirstRun {
public:
    using DismissCallback = std::function<void()>;
    // The user changed the keyboard layout on the row. `layout` is the number of the new
    // layout (KeyboardLayout, scribe_input/keymap.h). The app applies it and calls
    // `setKeyboardLayout`.
    using LayoutChangeCallback = std::function<void(int layout)>;

    ScreenFirstRun();
    ~ScreenFirstRun();

    void init();
    void show();
    void hide();

    void setDismissCallback(DismissCallback cb) { dismiss_cb_ = std::move(cb); }
    void setLayoutChangeCallback(LayoutChangeCallback cb) { layout_change_cb_ = std::move(cb); }

    // The layout that the row shows: the number of the layout (KeyboardLayout).
    void setKeyboardLayout(int layout);
    int keyboardLayout() const { return keyboard_layout_; }
    // One step in the layouts. The Left and Right keys, and the arrows of the row, call it. The
    // last layout gives the first.
    void adjustLayout(int delta);

    // The texts of the screen, for a test.
    const char* titleText() const { return title_label_ ? lv_label_get_text(title_label_) : nullptr; }
    const char* tipText() const { return tip_label_ ? lv_label_get_text(tip_label_) : nullptr; }
    const char* dismissText() const {
        return dismiss_label_ ? lv_label_get_text(dismiss_label_) : nullptr;
    }
    const char* layoutLabelText() const {
        return layout_label_ ? lv_label_get_text(layout_label_) : nullptr;
    }
    const char* layoutValueText() const {
        return layout_value_ ? lv_label_get_text(layout_value_) : nullptr;
    }
    // The arrows of the row, for a test of the touch screen.
    lv_obj_t* previousLayoutButton() const { return layout_prev_; }
    lv_obj_t* nextLayoutButton() const { return layout_next_; }
    // True when the object is an arrow of the row, or a part of an arrow. The app opens the menu
    // on a long press on this screen: a long press on an arrow stays a press on that arrow.
    bool isArrow(lv_obj_t* obj) const;

private:
    lv_obj_t* screen_ = nullptr;
    lv_obj_t* title_label_ = nullptr;
    lv_obj_t* tagline_label_ = nullptr;
    lv_obj_t* content_ = nullptr;
    lv_obj_t* tip_label_ = nullptr;
    lv_obj_t* dismiss_label_ = nullptr;
    lv_obj_t* layout_row_ = nullptr;
    lv_obj_t* layout_label_ = nullptr;
    lv_obj_t* layout_value_ = nullptr;
    lv_obj_t* layout_hint_ = nullptr;
    lv_obj_t* layout_prev_ = nullptr;
    lv_obj_t* layout_next_ = nullptr;
    int keyboard_layout_ = 0;
    DismissCallback dismiss_cb_;
    LayoutChangeCallback layout_change_cb_;

    void createWidgets();
    // The height of the row from its base value, with or without the hint.
    void setRowHeight(int base_px);
    void placeLayoutRow();
    static void arrowClicked(lv_event_t* event);
    void updateLayoutLabel();
};
