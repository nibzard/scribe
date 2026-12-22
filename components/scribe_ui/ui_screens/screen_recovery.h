#pragma once

#include <lvgl.h>
#include <string>
#include <functional>

// Recovery screen - Shown when a complete saved text is on the card and the manuscript
// does not have that text yet. The screen shows the two versions: the manuscript that is on
// the card, and the recovered text of the save that did not end.
class ScreenRecovery {
public:
    using RecoveryAction = std::function<void(bool restore)>;

    ScreenRecovery();
    ~ScreenRecovery();

    void init();
    // `saved_text` is the manuscript on the card. `recovered_text` is the text of the save
    // that did not end. The screen shows the first characters of each one with the word
    // count of the complete text.
    void show(const std::string& project, const std::string& saved_text,
                          const std::string* recovered_text, bool can_restore);
    void hide();

    void setRecoveryCallback(RecoveryAction cb) { recovery_cb_ = cb; }
    void setSelectedRestore(bool restore);

private:
    lv_obj_t* screen_ = nullptr;
    lv_obj_t* header_row_ = nullptr;
    lv_obj_t* icon_label_ = nullptr;
    lv_obj_t* title_label_ = nullptr;
    lv_obj_t* message_label_ = nullptr;
    lv_obj_t* versions_box_ = nullptr;
    lv_obj_t* saved_box_ = nullptr;
    lv_obj_t* saved_title_label_ = nullptr;
    lv_obj_t* saved_preview_label_ = nullptr;
    lv_obj_t* recovered_box_ = nullptr;
    lv_obj_t* recovered_title_label_ = nullptr;
    lv_obj_t* recovered_preview_label_ = nullptr;
    lv_obj_t* buttons_row_ = nullptr;
    lv_obj_t* restore_btn_ = nullptr;
    lv_obj_t* keep_btn_ = nullptr;

    RecoveryAction recovery_cb_;

    void createWidgets();
    void updateLayout();
};
