#pragma once

#include <lvgl.h>

#include <cstddef>
#include <functional>

#include "github_backup.h"
#include "key_event.h"

// Cloud backup screen. The user enters the GitHub token, chooses the target of the backup,
// sees the state of the backup, and can send the changes now.
class ScreenBackup {
public:
    using Callback = std::function<void()>;
    // The user chose a target: a file in a GitHub repository, or a secret Gist
    using ConfigureCallback = std::function<void(BackupProvider provider)>;

    ScreenBackup();
    ~ScreenBackup();

    void init();
    void show();
    void hide();

    // Show the state of the backup, the target, and the time of the last sync. Call the
    // function after each change of the backup.
    void updateStatus();

    void setBackCallback(Callback cb) { back_cb_ = std::move(cb); }
    void setConfigureCallback(ConfigureCallback cb) { configure_cb_ = std::move(cb); }
    // The user wants to enter a new token
    void setTokenCallback(Callback cb) { token_cb_ = std::move(cb); }
    void setSyncNowCallback(Callback cb) { sync_now_cb_ = std::move(cb); }
    // The user wants to turn the backup on, or off
    void setToggleCallback(Callback cb) { toggle_cb_ = std::move(cb); }

    // A key of the keyboard. The function returns true when the screen used the key.
    bool handleKeyEvent(const KeyEvent& event);

private:
    static constexpr int kProviderCount = 2;
    // The row of the token, and the two rows of the targets
    static constexpr int kRowCount = 1 + kProviderCount;
    // Sync now, the switch, Back
    static constexpr int kRowButtons = 3;
    static constexpr size_t kMaxFormObjects = kRowCount + kRowButtons;

    lv_obj_t* screen_ = nullptr;
    lv_obj_t* title_label_ = nullptr;
    lv_obj_t* status_label_ = nullptr;
    lv_obj_t* target_label_ = nullptr;
    lv_obj_t* synced_label_ = nullptr;

    lv_obj_t* token_btn_ = nullptr;
    lv_obj_t* token_label_ = nullptr;
    lv_obj_t* token_state_label_ = nullptr;
    lv_obj_t* provider_btns_[kProviderCount] = {};
    lv_obj_t* provider_labels_[kProviderCount] = {};
    // The check mark of the target that the device uses now
    lv_obj_t* provider_marks_[kProviderCount] = {};

    lv_obj_t* sync_btn_ = nullptr;
    lv_obj_t* toggle_btn_ = nullptr;
    lv_obj_t* toggle_label_ = nullptr;
    lv_obj_t* back_btn_ = nullptr;

    // The objects that the user selects with Tab: the rows, then the buttons that are visible
    lv_obj_t* form_objects_[kMaxFormObjects] = {};
    size_t form_count_ = 0;
    int focus_ = 0;

    Callback back_cb_;
    ConfigureCallback configure_cb_;
    Callback token_cb_;
    Callback sync_now_cb_;
    Callback toggle_cb_;

    void createWidgets();
    // Make a row of the list. The device shows it as a card that the user can select.
    lv_obj_t* createRow();
    // Make a text at the left side, or at the right side, of a row
    static lv_obj_t* addRowLabel(lv_obj_t* row, const char* text, bool right);
    lv_obj_t* createButton(const char* text);
    // Set the position, the size, the font, and the color of each part for the display
    void layoutWidgets();
    // Set the position and the size of the buttons of the bottom row
    void layoutRowButtons();
    // Make the list of the objects that the user can select
    void rebuildForm();
    // Show the target of the backup and the time of the last sync
    void updateTarget();

    void editToken();
    void configure(int provider_index);
    void syncNow();
    void toggle();
    void goBack();

    // Give the focus to the object at position `index` of the form
    void setFocus(int index);
    int indexOf(lv_obj_t* obj) const;
    // An object of the form got the focus, also by a touch
    void onFocus(lv_obj_t* obj);
    static void onFocusStatic(void* form, lv_obj_t* obj);
    static void onClickedStatic(lv_event_t* e);
};
