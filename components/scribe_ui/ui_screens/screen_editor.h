#pragma once

#include <lvgl.h>
#include "../widgets/text_view.h"
#include "editor_core.h"
#include <string>
#include <functional>

// Main editor screen - full-screen text editor
class ScreenEditor {
public:
    ScreenEditor();
    ~ScreenEditor();

    // Initialize the editor screen
    void init();

    // Show/hide screen
    void show();
    void hide();

    // Load document content
    void loadContent(const std::string& content);

    // Get current content
    std::string getContent() const;

    // Set editor core reference. The screen gets the row navigation of the editor.
    void setEditorCore(EditorCore* editor);

    // Update display (called after edits)
    void update();

    // Show/hide HUD
    void showHUD(bool show);
    void setHUDProjectName(const std::string& name);
    void setHUDWordCounts(size_t today, size_t total);
    void setHUDBattery(int percentage, bool charging);
    // `warning` is true when the text is in the memory only: the status has the warning color.
    void setHUDSaveState(const std::string& status, bool warning = false);
    void setSaveWarning(const char* message);
    std::function<void(bool retry)> warning_action;
    void setHUDBackupState(const std::string& status);
    void setHUDAIState(const std::string& status);
    void setEditorFont(const lv_font_t* font);
    void setEditorMargin(int margin_px);
    void setTypewriterMode(bool enabled);
    void handleDisplayResize();

private:
    lv_obj_t* screen_;
    TextView* text_view_ = nullptr;
    lv_obj_t* hud_panel_;
    lv_obj_t* warning_ = nullptr;
    lv_obj_t* warning_text_ = nullptr;
    std::string warning_message_;
    bool warning_top_ = false;
    lv_obj_t* hud_project_label_ = nullptr;
    lv_obj_t* hud_project_value_ = nullptr;
    lv_obj_t* hud_today_label_ = nullptr;
    lv_obj_t* hud_today_value_ = nullptr;
    lv_obj_t* hud_total_label_ = nullptr;
    lv_obj_t* hud_total_value_ = nullptr;
    lv_obj_t* hud_battery_label_ = nullptr;
    lv_obj_t* hud_battery_value_ = nullptr;
    lv_obj_t* hud_save_label_ = nullptr;
    lv_obj_t* hud_backup_label_ = nullptr;
    lv_obj_t* hud_ai_label_ = nullptr;

    EditorCore* editor_ = nullptr;
    bool hud_visible_ = false;
    bool hud_save_warning_ = false;
    uint64_t last_revision_ = 0;
    bool revision_valid_ = false;  // False when the screen must get the text from the editor
    int text_margin_px_ = 0;

    void createWidgets();
    void updateHUD();
    void applyTheme();
    void updateTextViewLayout();
};
