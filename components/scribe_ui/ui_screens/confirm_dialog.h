#pragma once

#include <lvgl.h>

#include <functional>

#include "key_event.h"

// A dialog with a question and two buttons: Cancel and Confirm. The dialog covers the screen.
// Cancel has the focus when the dialog opens: Enter alone changes nothing.
class ConfirmDialog {
public:
    using Callback = std::function<void()>;

    ~ConfirmDialog();

    // Show the question. The dialog hides itself before it calls a callback. A callback can
    // open a dialog again.
    void show(const char* message, const char* cancel_text, const char* confirm_text,
              Callback on_confirm, Callback on_cancel = nullptr);
    void hide();
    bool isVisible() const;

    // A key of the keyboard. The function returns true when the dialog used the key.
    bool handleKeyEvent(const KeyEvent& event);

private:
    // Base width of the panel
    static constexpr int kPanelBaseWidth = 400;
    static constexpr size_t kFormObjects = 2;

    lv_obj_t* overlay_ = nullptr;
    lv_obj_t* panel_ = nullptr;
    lv_obj_t* message_label_ = nullptr;
    lv_obj_t* cancel_btn_ = nullptr;
    lv_obj_t* confirm_btn_ = nullptr;

    // The buttons of the dialog, in the order of Tab
    lv_obj_t* form_objects_[kFormObjects] = {};
    size_t form_count_ = 0;
    int focus_ = 0;

    Callback on_confirm_;
    Callback on_cancel_;

    void confirm();
    void cancel();
    // Remove the mark of the focus from the buttons
    void releaseFocus();
    // Give the focus to the object at position `index` of the form
    void setFocus(int index);
    int indexOf(lv_obj_t* obj) const;
    // A button got the focus, also by a touch
    void onFocus(lv_obj_t* obj);
    static void onFocusStatic(void* form, lv_obj_t* obj);
    static void onClickedStatic(lv_event_t* e);
};
