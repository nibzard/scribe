#include "theme.h"
#include "../../scribe_input/keymap.h"
#include <esp_log.h>
#include <lvgl.h>
#include "themes/default/lv_theme_default.h"
#include <cstring>
#include <string>

static const char* TAG = "SCRIBE_THEME";

namespace Theme {

static constexpr const char* kDefaultThemeId = "dracula";

static const ThemeDefinition kThemes[] = {
    {
        .id = "scribe_light",
        .label_key = "settings.theme_scribe_light",
        .dark = false,
        .colors = {
            .bg = LV_COLOR_MAKE(0xFA, 0xFA, 0xFA),
            .fg = LV_COLOR_MAKE(0xFF, 0xFF, 0xFF),
            .text = LV_COLOR_MAKE(0x20, 0x20, 0x20),
            .text_secondary = LV_COLOR_MAKE(0x75, 0x75, 0x75),
        .accent = LV_COLOR_MAKE(0x42, 0xA5, 0xF5),
        .selection = LV_COLOR_MAKE(0x64, 0xB5, 0xF6),
        .border = LV_COLOR_MAKE(0xE0, 0xE0, 0xE0),
        .shadow = LV_COLOR_MAKE(0x00, 0x00, 0x00),
        .success = LV_COLOR_MAKE(0x4C, 0xAF, 0x50),
        .warning = LV_COLOR_MAKE(0xFF, 0xC1, 0x07),
        .error = LV_COLOR_MAKE(0xF4, 0x43, 0x36),
        .info = LV_COLOR_MAKE(0x21, 0x96, 0xF3),
    },
        .primary = LV_COLOR_MAKE(0x42, 0xA5, 0xF5),
        .secondary = LV_COLOR_MAKE(0x64, 0xB5, 0xF6),
    },
    {
        .id = "scribe_dark",
        .label_key = "settings.theme_scribe_dark",
        .dark = true,
        .colors = {
            .bg = LV_COLOR_MAKE(0x1E, 0x1E, 0x1E),
            .fg = LV_COLOR_MAKE(0x2D, 0x2D, 0x2D),
            .text = LV_COLOR_MAKE(0xE0, 0xE0, 0xE0),
            .text_secondary = LV_COLOR_MAKE(0x9E, 0x9E, 0x9E),
        .accent = LV_COLOR_MAKE(0x64, 0xB5, 0xF6),
        .selection = LV_COLOR_MAKE(0x42, 0xA5, 0xF5),
        .border = LV_COLOR_MAKE(0x30, 0x30, 0x30),
        .shadow = LV_COLOR_MAKE(0x00, 0x00, 0x00),
        .success = LV_COLOR_MAKE(0x4C, 0xAF, 0x50),
        .warning = LV_COLOR_MAKE(0xFF, 0xC1, 0x07),
        .error = LV_COLOR_MAKE(0xF4, 0x43, 0x36),
        .info = LV_COLOR_MAKE(0x21, 0x96, 0xF3),
    },
        .primary = LV_COLOR_MAKE(0x64, 0xB5, 0xF6),
        .secondary = LV_COLOR_MAKE(0x42, 0xA5, 0xF5),
    },
    {
        .id = "dracula",
        .label_key = "settings.theme_dracula",
        .dark = true,
        .colors = {
            .bg = LV_COLOR_MAKE(0x28, 0x2A, 0x36),
            .fg = LV_COLOR_MAKE(0x44, 0x47, 0x5A),
            .text = LV_COLOR_MAKE(0xF8, 0xF8, 0xF2),
            .text_secondary = LV_COLOR_MAKE(0x62, 0x72, 0xA4),
        .accent = LV_COLOR_MAKE(0xBD, 0x93, 0xF9),
        .selection = LV_COLOR_MAKE(0x44, 0x47, 0x5A),
        .border = LV_COLOR_MAKE(0x3B, 0x3D, 0x4A),
        .shadow = LV_COLOR_MAKE(0x00, 0x00, 0x00),
        .success = LV_COLOR_MAKE(0x50, 0xFA, 0x7B),
        .warning = LV_COLOR_MAKE(0xFF, 0xB8, 0x6C),
        .error = LV_COLOR_MAKE(0xFF, 0x55, 0x55),
        .info = LV_COLOR_MAKE(0x8B, 0xE9, 0xFD),
    },
        .primary = LV_COLOR_MAKE(0xBD, 0x93, 0xF9),
        .secondary = LV_COLOR_MAKE(0x8B, 0xE9, 0xFD),
    },
    {
        .id = "catppuccin_latte",
        .label_key = "settings.theme_catppuccin_latte",
        .dark = false,
        .colors = {
            .bg = LV_COLOR_MAKE(0xEF, 0xF1, 0xF5),
            .fg = LV_COLOR_MAKE(0xCC, 0xD0, 0xDA),
            .text = LV_COLOR_MAKE(0x4C, 0x4F, 0x69),
            .text_secondary = LV_COLOR_MAKE(0x6C, 0x6F, 0x85),
        .accent = LV_COLOR_MAKE(0x88, 0x39, 0xEF),
        .selection = LV_COLOR_MAKE(0xBC, 0xC0, 0xCC),
        .border = LV_COLOR_MAKE(0xDC, 0xE0, 0xE8),
        .shadow = LV_COLOR_MAKE(0x00, 0x00, 0x00),
        .success = LV_COLOR_MAKE(0x40, 0xA0, 0x2B),
        .warning = LV_COLOR_MAKE(0xFE, 0x64, 0x0B),
        .error = LV_COLOR_MAKE(0xD2, 0x0F, 0x39),
        .info = LV_COLOR_MAKE(0x1E, 0x66, 0xF5),
    },
        .primary = LV_COLOR_MAKE(0x88, 0x39, 0xEF),
        .secondary = LV_COLOR_MAKE(0x1E, 0x66, 0xF5),
    },
    {
        .id = "catppuccin_mocha",
        .label_key = "settings.theme_catppuccin_mocha",
        .dark = true,
        .colors = {
            .bg = LV_COLOR_MAKE(0x1E, 0x1E, 0x2E),
            .fg = LV_COLOR_MAKE(0x31, 0x32, 0x44),
            .text = LV_COLOR_MAKE(0xCD, 0xD6, 0xF4),
            .text_secondary = LV_COLOR_MAKE(0xA6, 0xAD, 0xC8),
        .accent = LV_COLOR_MAKE(0xCB, 0xA6, 0xF7),
        .selection = LV_COLOR_MAKE(0x45, 0x47, 0x5A),
        .border = LV_COLOR_MAKE(0x58, 0x5B, 0x70),
        .shadow = LV_COLOR_MAKE(0x00, 0x00, 0x00),
        .success = LV_COLOR_MAKE(0xA6, 0xE3, 0xA1),
        .warning = LV_COLOR_MAKE(0xFA, 0xB3, 0x87),
        .error = LV_COLOR_MAKE(0xF3, 0x8B, 0xA8),
        .info = LV_COLOR_MAKE(0x89, 0xB4, 0xFA),
    },
        .primary = LV_COLOR_MAKE(0xCB, 0xA6, 0xF7),
        .secondary = LV_COLOR_MAKE(0x89, 0xB4, 0xFA),
    },
    {
        .id = "solarized_light",
        .label_key = "settings.theme_solarized_light",
        .dark = false,
        .colors = {
            .bg = LV_COLOR_MAKE(0xFD, 0xF6, 0xE3),
            .fg = LV_COLOR_MAKE(0xEE, 0xE8, 0xD5),
            .text = LV_COLOR_MAKE(0x65, 0x7B, 0x83),
            .text_secondary = LV_COLOR_MAKE(0x93, 0xA1, 0xA1),
        .accent = LV_COLOR_MAKE(0x26, 0x8B, 0xD2),
        .selection = LV_COLOR_MAKE(0xEE, 0xE8, 0xD5),
        .border = LV_COLOR_MAKE(0x93, 0xA1, 0xA1),
        .shadow = LV_COLOR_MAKE(0x00, 0x00, 0x00),
        .success = LV_COLOR_MAKE(0x85, 0x99, 0x00),
        .warning = LV_COLOR_MAKE(0xB5, 0x89, 0x00),
        .error = LV_COLOR_MAKE(0xDC, 0x32, 0x2F),
        .info = LV_COLOR_MAKE(0x2A, 0xA1, 0x98),
    },
        .primary = LV_COLOR_MAKE(0x26, 0x8B, 0xD2),
        .secondary = LV_COLOR_MAKE(0x2A, 0xA1, 0x98),
    },
    {
        .id = "solarized_dark",
        .label_key = "settings.theme_solarized_dark",
        .dark = true,
        .colors = {
            .bg = LV_COLOR_MAKE(0x00, 0x2B, 0x36),
            .fg = LV_COLOR_MAKE(0x07, 0x36, 0x42),
            .text = LV_COLOR_MAKE(0x83, 0x94, 0x96),
            .text_secondary = LV_COLOR_MAKE(0x58, 0x6E, 0x75),
        .accent = LV_COLOR_MAKE(0x26, 0x8B, 0xD2),
        .selection = LV_COLOR_MAKE(0x07, 0x36, 0x42),
        .border = LV_COLOR_MAKE(0x58, 0x6E, 0x75),
        .shadow = LV_COLOR_MAKE(0x00, 0x00, 0x00),
        .success = LV_COLOR_MAKE(0x85, 0x99, 0x00),
        .warning = LV_COLOR_MAKE(0xB5, 0x89, 0x00),
        .error = LV_COLOR_MAKE(0xDC, 0x32, 0x2F),
        .info = LV_COLOR_MAKE(0x2A, 0xA1, 0x98),
    },
        .primary = LV_COLOR_MAKE(0x26, 0x8B, 0xD2),
        .secondary = LV_COLOR_MAKE(0x2A, 0xA1, 0x98),
    },
};

static size_t current_theme_index = 0;

size_t getThemeCount() {
    return sizeof(kThemes) / sizeof(kThemes[0]);
}

const ThemeDefinition& getThemeByIndex(size_t index) {
    if (index >= getThemeCount()) {
        return kThemes[0];
    }
    return kThemes[index];
}

const ThemeDefinition* findTheme(const char* id) {
    if (!id) {
        return nullptr;
    }
    for (size_t i = 0; i < getThemeCount(); ++i) {
        if (std::strcmp(kThemes[i].id, id) == 0) {
            return &kThemes[i];
        }
    }
    return nullptr;
}

const char* getThemeLabelKey(const char* id) {
    const ThemeDefinition* theme = findTheme(id);
    if (theme) {
        return theme->label_key;
    }
    const ThemeDefinition* fallback = findTheme(kDefaultThemeId);
    return fallback ? fallback->label_key : kThemes[0].label_key;
}

const char* getThemeIdByIndex(size_t index) {
    return getThemeByIndex(index).id;
}

int getThemeIndex(const char* id) {
    if (!id) {
        return -1;
    }
    for (size_t i = 0; i < getThemeCount(); ++i) {
        if (std::strcmp(kThemes[i].id, id) == 0) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

const char* getNextThemeId(const char* current_id, int delta) {
    const size_t count = getThemeCount();
    if (count == 0) {
        return kDefaultThemeId;
    }

    int index = getThemeIndex(current_id);
    if (index < 0) {
        int fallback = getThemeIndex(kDefaultThemeId);
        index = fallback >= 0 ? fallback : 0;
    }
    int next = index + delta;
    while (next < 0) {
        next += static_cast<int>(count);
    }
    next = next % static_cast<int>(count);
    return kThemes[next].id;
}

const char* getDefaultThemeId() {
    return kDefaultThemeId;
}

const char* getKeyboardLayoutLabelKey(int layout) {
    // One entry for each value of KeyboardLayout, in the order of the enum.
    static const char* const kLayoutLabelKeys[] = {
        "settings.layout_us", "settings.layout_uk", "settings.layout_de", "settings.layout_fr",
        "settings.layout_hr",
    };
    static_assert(sizeof(kLayoutLabelKeys) / sizeof(kLayoutLabelKeys[0]) == kKeyboardLayoutCount,
                  "Each keyboard layout has a label");
    if (layout < 0 || layout >= kKeyboardLayoutCount) {
        layout = static_cast<int>(KeyboardLayout::US);
    }
    return kLayoutLabelKeys[layout];
}

const char* getCurrentThemeId() {
    return getThemeByIndex(current_theme_index).id;
}

// The styles of a text row (`createTextRow`). Each row has the three styles, and no row has a local
// style: a row costs its label and its text. The styles live for the life of LVGL. `applyTheme()`
// gives them the padding of the display and the colors of the theme.
lv_style_t text_row_style;
lv_style_t text_row_selected_style;
lv_style_t text_row_pressed_style;
bool text_row_styles_ready = false;

// The padding of a row of a list in the default theme of LVGL (`PAD_SMALL` in lv_theme_default.c).
// The display gives the number of pixels through its DPI and its size. A text row has the same
// padding, thus it has the height of a row from `lv_list_add_button()`.
static int32_t listRowPad(lv_display_t* display) {
    const int32_t dpi = lv_display_get_dpi(display);
    const int32_t greater = LV_MAX(lv_display_get_horizontal_resolution(display),
                                   lv_display_get_vertical_resolution(display));
    const int32_t base = greater <= 320 ? 10 : greater < 720 ? 12 : 14;
    return LV_DPX_CALC(dpi, base);
}

// The width that a row of a list gains on each side under a finger (`PAD_DEF` in
// lv_theme_default.c, the style `list_item_grow`). It is the horizontal padding of the list: the
// row covers the padding of the list while a finger is on it.
static int32_t listRowGrow(lv_display_t* display) {
    const int32_t dpi = lv_display_get_dpi(display);
    const int32_t greater = LV_MAX(lv_display_get_horizontal_resolution(display),
                                   lv_display_get_vertical_resolution(display));
    const int32_t base = greater <= 320 ? 16 : greater < 720 ? 20 : 24;
    return LV_DPX_CALC(dpi, base);
}

static void updateTextRowStyles(lv_display_t* display, const ThemeDefinition& theme) {
    if (!text_row_styles_ready) {
        lv_style_init(&text_row_style);
        lv_style_init(&text_row_selected_style);
        lv_style_init(&text_row_pressed_style);
        lv_style_set_width(&text_row_style, LV_PCT(100));
        lv_style_set_radius(&text_row_style, 0);
        lv_style_set_bg_opa(&text_row_style, LV_OPA_COVER);
        lv_style_set_border_side(&text_row_style, LV_BORDER_SIDE_BOTTOM);
        lv_style_set_bg_opa(&text_row_selected_style, LV_OPA_COVER);
        // A finger on the row makes each color of the row darker (the style `pressed` of the
        // default theme), and the row grows to the sides of the list (the style `list_item_grow`).
        // The two styles change the colors and the area of the row only: a recolor and a width of a
        // transform do not make a temporary layer.
        lv_style_set_recolor(&text_row_pressed_style, lv_color_black());
        lv_style_set_recolor_opa(&text_row_pressed_style, 35);
        text_row_styles_ready = true;
    }
    const int32_t dpi = lv_display_get_dpi(display);
    lv_style_set_pad_all(&text_row_style, listRowPad(display));
    lv_style_set_pad_column(&text_row_style, listRowPad(display));
    lv_style_set_border_width(&text_row_style, LV_DPX_CALC(dpi, 1));
    // The colors are those of a row of a list in the default theme of LVGL: the row has the color
    // of a card over the background of the list, the line under the row is grey, and the text keeps
    // its color on the row that has the selection.
    lv_style_set_bg_color(&text_row_style, theme.dark ? lv_color_hex(0x282b30) : lv_color_white());
    lv_style_set_border_color(&text_row_style,
                              theme.dark ? lv_color_hex(0x2f3237) : lv_palette_lighten(LV_PALETTE_GREY, 2));
    lv_style_set_text_color(&text_row_style, theme.colors.text);
    lv_style_set_bg_color(&text_row_selected_style, theme.colors.selection);
    lv_style_set_transform_width(&text_row_pressed_style, listRowGrow(display));
}

lv_obj_t* createList(lv_obj_t* parent) {
    lv_obj_t* list = lv_list_create(parent);
    // The theme of LVGL sets the clip at the corners. A local style has the last word.
    lv_obj_set_style_clip_corner(list, false, 0);
    return list;
}

lv_obj_t* createTextRow(lv_obj_t* list, const char* icon, const char* text) {
    // The theme of the display is not applied yet: a row makes the styles for its list.
    if (!text_row_styles_ready) {
        updateTextRowStyles(lv_obj_get_display(list), *findTheme(getCurrentThemeId()));
    }
    std::string label = icon ? std::string(icon) + "   " : "";
    label += text;
    lv_obj_t* row = lv_label_create(list);
    lv_label_set_text(row, label.c_str());
    // A text that is wider than the row scrolls, as the text of a row from `lv_list_add_button()`.
    lv_label_set_long_mode(row, LV_LABEL_LONG_MODE_SCROLL_CIRCULAR);
    lv_obj_add_flag(row, LV_OBJ_FLAG_CLICKABLE);
    lv_obj_add_style(row, &text_row_style, 0);
    lv_obj_add_style(row, &text_row_selected_style, LV_STATE_CHECKED);
    lv_obj_add_style(row, &text_row_pressed_style, LV_STATE_PRESSED);
    return row;
}

void applyTheme(const char* theme_id) {
    const ThemeDefinition* theme = findTheme(theme_id);
    if (!theme) {
        theme = findTheme(kDefaultThemeId);
        if (!theme) {
            theme = &kThemes[0];
        }
    }
    current_theme_index = static_cast<size_t>(theme - kThemes);

    lv_display_t* disp = lv_display_get_default();
    if (!disp) {
        ESP_LOGW(TAG, "No default display found for theme application");
    } else {
#if LV_USE_THEME_DEFAULT
        const lv_font_t* ui_font = getUIFont(UiFontRole::Body);
        lv_theme_t* lv_theme = lv_theme_default_init(disp, theme->primary, theme->secondary, theme->dark,
                                                     ui_font ? ui_font : LV_FONT_DEFAULT);
        lv_display_set_theme(disp, lv_theme);
#endif
        updateTextRowStyles(disp, *theme);
        lv_obj_report_style_change(&text_row_style);
        lv_obj_report_style_change(&text_row_selected_style);
        lv_obj_report_style_change(&text_row_pressed_style);
    }

    lv_obj_t* scr = lv_screen_active();
    if (scr) {
        const lv_font_t* ui_font = getUIFont(UiFontRole::Body);
        lv_obj_set_style_bg_color(scr, theme->colors.bg, 0);
        lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, 0);
        lv_obj_set_style_text_color(scr, theme->colors.text, 0);
        if (ui_font) {
            lv_obj_set_style_text_font(scr, ui_font, 0);
        }
        ESP_LOGI(TAG, "Applied theme: %s", theme->id);
    }
}

void applyScreenStyle(lv_obj_t* screen) {
    if (!screen) {
        return;
    }
    const Colors& colors = getColors();
    lv_obj_set_style_bg_color(screen, colors.bg, 0);
    lv_obj_set_style_bg_opa(screen, LV_OPA_COVER, 0);
    lv_obj_set_style_text_color(screen, colors.text, 0);
}

const Colors& getColors() {
    return getThemeByIndex(current_theme_index).colors;
}

bool isDark() {
    return getThemeByIndex(current_theme_index).dark;
}

} // namespace Theme
