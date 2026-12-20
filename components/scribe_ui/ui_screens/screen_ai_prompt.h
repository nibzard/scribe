#pragma once

#include <lvgl.h>
#include <string>
#include <functional>

// AI prompt dialog - centered popup with a single input field
class ScreenAIPrompt {
public:
    ScreenAIPrompt();
    ~ScreenAIPrompt();

    void init();
    void show();
    void hide();
    void setScopeLabel(const std::string& caption);
    std::function<void()> cycle_scope;

    bool isVisible() const { return visible_; }

    void clearPrompt();
    void appendPromptText(const std::string& text);
    void backspacePrompt();
    std::string getPrompt() const;

private:
    lv_obj_t* dialog_ = nullptr;
    lv_obj_t* title_label_ = nullptr;
    lv_obj_t* prompt_input_ = nullptr;
    lv_obj_t* scope_label_ = nullptr;
    lv_obj_t* hint_label_ = nullptr;
    bool visible_ = false;

    void createWidgets();
};
