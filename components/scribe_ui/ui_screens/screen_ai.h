#pragma once

#include <lvgl.h>

#include <cstddef>
#include <functional>

#include "key_event.h"

// AI settings screen. The user types the API key and turns the AI on or off.
class ScreenAI {
public:
    using BackCallback = std::function<void()>;
    // The AI is on or off after an action on the screen
    using StateCallback = std::function<void()>;

    ScreenAI();
    ~ScreenAI();

    void init();
    void show();
    void hide();

    void setBackCallback(BackCallback cb) { back_cb_ = std::move(cb); }
    void setStateCallback(StateCallback cb) { state_cb_ = std::move(cb); }

    // A key of the keyboard. The function returns true when the screen used the key.
    bool handleKeyEvent(const KeyEvent& event);

private:
    // The objects of the form, in the order of Tab: the key, the switch, Save, Back
    static constexpr size_t kMaxFormObjects = 4;

    lv_obj_t* screen_ = nullptr;
    lv_obj_t* title_label_ = nullptr;
    lv_obj_t* description_label_ = nullptr;
    lv_obj_t* key_prompt_label_ = nullptr;
    lv_obj_t* hint_label_ = nullptr;
    lv_obj_t* status_label_ = nullptr;
    lv_obj_t* api_key_input_ = nullptr;
    lv_obj_t* toggle_btn_ = nullptr;
    lv_obj_t* toggle_label_ = nullptr;
    lv_obj_t* save_btn_ = nullptr;
    lv_obj_t* back_btn_ = nullptr;

    // The objects that the user can select. The switch is in the form only when the device
    // has a key.
    lv_obj_t* form_objects_[kMaxFormObjects] = {};
    size_t form_count_ = 0;
    int focus_ = 0;

    BackCallback back_cb_;
    StateCallback state_cb_;

    void createWidgets();
    void updateStatus();
    // The label of the switch shows the action: turn the AI on, or turn it off
    void updateToggle();
    // Make the list of the objects that the user can select
    void rebuildForm();

    // Save API key
    void saveAPIKey();
    // Turn the AI on or off
    void toggleEnabled();
    void goBack();

    // Give the focus to the object at position `index` of the form
    void setFocus(int index);
    // The position of the object in the form, or -1
    int indexOf(lv_obj_t* obj) const;
    // A form object got the focus, also by a touch
    void onFocus(lv_obj_t* obj);
    static void onFocusStatic(void* form, lv_obj_t* obj);
};
