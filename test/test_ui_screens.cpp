// Tests of the screens on the host
//
// The screens run on the LVGL of the device build, without a display: LVGL draws in the
// memory, and a pointer stands in for the touch screen (ui/ui_test_support.h). The configuration
// of LVGL is in ui/lv_conf.h. The memory limit of the device (128 KiB for the objects) is also
// the limit here: when it is full, the device stops.
//
// No draw may ask LVGL for a temporary layer. A layer needs a block of the pool at each redraw,
// and LVGL stops in an endless loop when the pool has no block that is large enough. Each test
// checks this in `tearDown`.
//
// The tests cover the keyboard layout (US is the default, and the list of the layouts is easy to
// open), the Settings screen, the menu, the first-run screen, the Diagnostics screen, the touch
// screen, the strings of the user interface, and the memory that the screens need.
//
// The tests that read sdkconfig.defaults and the sources of the screens need SCRIBE_ROOT, the
// root of the repository. The Makefile and CMakeLists.txt set it.

#include <unity.h>
#include "ui_test_support.h"

#include "keymap.h"
#include "localization.h"
#include "confirm_dialog.h"
#include "dialog_power_off.h"
#include "editor_core.h"
#include "screen_advanced.h"
#include "screen_ai_prompt.h"
#include "screen_diagnostics.h"
#include "screen_editor.h"
#include "screen_export.h"
#include "screen_find.h"
#include "screen_first_run.h"
#include "screen_help.h"
#include "screen_menu.h"
#include "screen_new_project.h"
#include "screen_projects.h"
#include "screen_recovery.h"
#include "screen_settings.h"
#include "screen_usb_storage.h"
#include "settings_store.h"
#include "theme.h"

#include <cJSON.h>
#include <algorithm>
#include <climits>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <set>
#include <string>
#include <vector>

#ifndef SCRIBE_ROOT
#error "SCRIBE_ROOT is the root of the repository. The Makefile and CMakeLists.txt set it."
#endif

// Each test gets a new display with the size of the device. The objects of the test die
// before `end()` removes the display: keep each screen in a local variable of the test.
void setUp(void) {
    ui_test::begin();
}

void tearDown(void) {
    // No draw of a test may ask LVGL for a temporary layer (see the comment at the top of the
    // file). The test fails with the size of the layer. `end()` comes first: it puts the numbers
    // back to zero for the next test, also when this test fails.
    const ui_test::TemporaryBuffers buffers = ui_test::temporaryBuffers();
    ui_test::end();
    char message[200];
    std::snprintf(message, sizeof(message),
                  "the draws of this test asked LVGL for a temporary layer %u time(s). The largest"
                  " asks %u bytes of the pool in one block",
                  static_cast<unsigned>(buffers.count), static_cast<unsigned>(buffers.largest));
    TEST_ASSERT_EQUAL_size_t_MESSAGE(0, buffers.count, message);
}

namespace {

std::string readFile(const char* relative_path) {
    std::ifstream input(std::string(SCRIBE_ROOT) + "/" + relative_path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
}

// True when the file is in the checkout.
bool fileExists(const char* relative_path) {
    std::ifstream input(std::string(SCRIBE_ROOT) + "/" + relative_path, std::ios::binary);
    return input.good();
}

const char* layoutName(int layout) {
    return Strings::getInstance().get(Theme::getKeyboardLayoutLabelKey(layout));
}

// The distance between two options of a list, in pixels.
int rowPitch(lv_obj_t* roller) {
    const lv_font_t* font = lv_obj_get_style_text_font(roller, LV_PART_MAIN);
    return lv_font_get_line_height(font) + lv_obj_get_style_text_line_space(roller, LV_PART_MAIN);
}

// The list of a screen scrolls: this puts a row in view without a selection.
void showRow(lv_obj_t* row) {
    lv_obj_scroll_to_view_recursive(row, LV_ANIM_OFF);
    ui_test::runFor(50);
}

// True when the object is completely inside the visible area of the scrollable list.
bool isVisibleInList(lv_obj_t* list, lv_obj_t* obj) {
    lv_area_t outer;
    lv_area_t inner;
    lv_obj_get_coords(list, &outer);
    lv_obj_get_coords(obj, &inner);
    const int32_t pad_top = lv_obj_get_style_pad_top(list, LV_PART_MAIN);
    const int32_t pad_bottom = lv_obj_get_style_pad_bottom(list, LV_PART_MAIN);
    return inner.y1 >= outer.y1 + pad_top && inner.y2 <= outer.y2 - pad_bottom &&
           inner.x1 >= outer.x1 && inner.x2 <= outer.x2;
}

// The code point of the UTF-8 sequence at `position`. `position` moves past the sequence.
uint32_t codePointAt(const std::string& text, size_t& position) {
    const unsigned char lead = static_cast<unsigned char>(text[position]);
    if (lead < 0x80) {
        ++position;
        return lead;
    }
    int following = lead >= 0xF0 ? 3 : lead >= 0xE0 ? 2 : 1;
    uint32_t code = lead & (0x3F >> following);
    ++position;
    while (following-- > 0 && position < text.size()) {
        code = (code << 6) | (static_cast<unsigned char>(text[position]) & 0x3F);
        ++position;
    }
    return code;
}

// True when the area has the point.
bool isOn(const lv_area_t& area, int x, int y) {
    return x >= area.x1 && x <= area.x2 && y >= area.y1 && y <= area.y2;
}

bool isInside(const lv_area_t& outer, const lv_area_t& inner) {
    return inner.x1 >= outer.x1 && inner.y1 >= outer.y1 && inner.x2 <= outer.x2 && inner.y2 <= outer.y2;
}

// True when the object is completely on the display.
bool isOnTheDisplay(lv_obj_t* obj) {
    lv_area_t display = {0, 0, static_cast<int32_t>(lv_display_get_horizontal_resolution(nullptr)) - 1,
                         static_cast<int32_t>(lv_display_get_vertical_resolution(nullptr)) - 1};
    lv_area_t area;
    lv_obj_get_coords(obj, &area);
    return isInside(display, area);
}

// The Settings screen with a record of each change that it reports. The tests play the app.
class SettingsProbe {
public:
    struct Change {
        std::string setting;
        int value = 0;
        bool absolute = false;
        std::string value_str;
    };

    ScreenSettings screen;
    AppSettings settings;
    std::vector<Change> changes;
    int closed = 0;
    std::vector<std::string> navigations;

    explicit SettingsProbe(const AppSettings& initial = AppSettings()) : settings(initial) {
        screen.init();
        screen.setSettings(settings);
        screen.setSettingChangeCallback(
            [this](const std::string& setting, int value, bool absolute, const std::string& value_str) {
                changes.push_back({setting, value, absolute, value_str});
            });
        screen.setCloseCallback([this]() { ++closed; });
        screen.setNavigateCallback([this](const char* destination) {
            if (destination) {
                navigations.push_back(destination);
            }
        });
        screen.show();
        ui_test::runFor(50);
    }

    uint32_t listPosition() const {
        return lv_roller_get_selected(screen.pickerRoller());
    }
};

// The menu screen with labels and a record of the items that run.
class MenuProbe {
public:
    ScreenMenu menu;
    std::vector<int> runs;

    explicit MenuProbe(const std::vector<std::string>& labels) : labels_(labels) {
        menu.init();
        std::vector<MenuItem> items;
        for (size_t i = 0; i < labels_.size(); ++i) {
            items.push_back({labels_[i].c_str(), [this, i]() { runs.push_back(static_cast<int>(i)); }});
        }
        menu.setItems(items.data(), items.size());
        menu.show();
        ui_test::runFor(50);
    }

    int index_of(const char* label) const {
        for (size_t i = 0; i < labels_.size(); ++i) {
            if (labels_[i] == label) {
                return static_cast<int>(i);
            }
        }
        return -1;
    }

private:
    std::vector<std::string> labels_;
};

// The first-run screen with a record of each layout that the row reports.
class FirstRunProbe {
public:
    ScreenFirstRun screen;
    std::vector<int> reported;
    int dismissed = 0;

    FirstRunProbe(bool with_callback = true) {
        screen.init();
        if (with_callback) {
            screen.setLayoutChangeCallback([this](int layout) { reported.push_back(layout); });
        }
        screen.setDismissCallback([this]() { ++dismissed; });
        screen.show();
        ui_test::runFor(50);
    }

    void tapArrow(lv_obj_t* arrow) {
        int x = 0;
        int y = 0;
        ui_test::center(arrow, x, y);
        ui_test::tap(x, y);
    }
};

// The order of the items of the menu of the firmware (UIApp::init), without Bluetooth.
const std::vector<std::string> kMenuLabels = {
    "Resume writing", "Projects",       "New project", "Find",        "Export",
    "Settings",       "Keyboard layout", "Help",        "Sleep",       "Power off",
};

}  // namespace

// ============================================================================
// The configuration of LVGL
// ============================================================================

// A line "CONFIG_LV_<name>=<number>" of the configuration of the device. `name` is the macro of
// lv_conf.h without "LV_".
struct ConfigLine {
    std::string name;
    long value = 0;
};

std::vector<ConfigLine> numericConfigLines(const std::string& text) {
    std::vector<ConfigLine> lines;
    const std::string prefix = "CONFIG_LV_";
    size_t start = 0;
    while (start <= text.size()) {
        size_t end = text.find('\n', start);
        if (end == std::string::npos) {
            end = text.size();
        }
        std::string line = text.substr(start, end - start);
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        start = end + 1;
        if (line.compare(0, prefix.size(), prefix) != 0) {
            continue;
        }
        const size_t equal = line.find('=');
        if (equal == std::string::npos || equal + 1 >= line.size() || line[equal + 1] == '"') {
            continue;  // a symbol that is off, or a string
        }
        const std::string value_text = line.substr(equal + 1);
        if (value_text.empty() || value_text[0] < '0' || value_text[0] > '9') {
            continue;  // "y", "n", or an address like 0x0
        }
        char* stop = nullptr;
        const long value = std::strtol(value_text.c_str(), &stop, 10);
        if (stop != value_text.c_str() + value_text.size()) {
            continue;
        }
        lines.push_back({line.substr(prefix.size(), equal - prefix.size()), value});
    }
    return lines;
}

// ui/lv_conf.h must say the same as the configuration of the device: a different memory limit,
// color depth or font on the host hides a problem of the device, or reports one that is not there.
// sdkconfig.defaults is in the repository. It has one numeric line of LVGL, the memory limit.
// sdkconfig and build-wokwi/sdkconfig are the files of the builds of the device and of the
// simulator: they are not in the repository, a build of the firmware makes them, and each has
// the full set of the values. A clean checkout (the CI) has no build: there the test reads
// sdkconfig.defaults only.
void test_lv_conf_agrees_with_the_configuration_of_the_device(void) {
    const char* const files[] = {"sdkconfig.defaults", "sdkconfig", "build-wokwi/sdkconfig"};
    // The numeric lines that a file gives when it is in the checkout.
    const int minimum[3] = {1, 20, 20};
    for (size_t i = 0; i < 3; ++i) {
        const char* file = files[i];
        if (!fileExists(file)) {
            TEST_ASSERT_TRUE_MESSAGE(i > 0, "sdkconfig.defaults is not in the checkout");
            continue;  // this checkout has no build of the firmware
        }
        const std::string text = readFile(file);
        TEST_ASSERT_MESSAGE(!text.empty(), file);
        int compared = 0;
        for (const ConfigLine& line : numericConfigLines(text)) {
            long actual = 0;
            std::string message = std::string(file) + ": add " + line.name +
                                  " to the table of ui_test::configValue (test/ui)";
            TEST_ASSERT_MESSAGE(ui_test::configValue(line.name.c_str(), actual), message.c_str());
            message = std::string(file) + ": LV_" + line.name + " is " + std::to_string(line.value) +
                      " on the device and " + std::to_string(actual) + " in test/ui/lv_conf.h";
            TEST_ASSERT_MESSAGE(actual == line.value, message.c_str());
            ++compared;
        }
        // The lines that matter were there.
        const std::string count_message = std::string(file) + ": fewer than " +
                                          std::to_string(minimum[i]) + " numeric lines of LVGL";
        TEST_ASSERT_TRUE_MESSAGE(compared >= minimum[i], count_message.c_str());
    }
    // The limit of the device: 128 KiB for the objects. The test got a pool of that size.
    TEST_ASSERT_EQUAL_size_t(128u * 1024u, ui_test::pool().capacity);
}

// ============================================================================
// The Settings screen: the keyboard layout
// ============================================================================

// The rows of the Settings screen, in order. A new device has the US layout, and the row shows
// its name, the name of the list.
void test_settings_has_the_keyboard_layout_row(void) {
    SettingsProbe probe;
    const char* const keys[] = {"theme",          "display_orientation", "font_size",  "ui_scale",
                                "editor_font",    "editor_margin",      "typewriter_mode",
                                "autosave_interval", "keyboard_layout", "auto_sleep", "brightness",
                                "advanced",       "back"};
    TEST_ASSERT_EQUAL_INT(13, probe.screen.rowCount());
    for (size_t i = 0; i < sizeof(keys) / sizeof(keys[0]); ++i) {
        TEST_ASSERT_EQUAL_STRING(keys[i], probe.screen.rowKey(i));
        TEST_ASSERT_EQUAL_INT(static_cast<int>(i), probe.screen.indexOfKey(keys[i]));
    }
    TEST_ASSERT_EQUAL_INT(-1, probe.screen.indexOfKey("no_such_setting"));
    const int layout = probe.screen.indexOfKey("keyboard_layout");
    TEST_ASSERT_EQUAL_INT(static_cast<int>(KeyboardLayout::US), probe.settings.keyboard_layout);
    TEST_ASSERT_EQUAL_STRING("US (English)", probe.screen.rowValue(layout));
    TEST_ASSERT_NULL(probe.screen.rowValue(probe.screen.indexOfKey("advanced")));
    TEST_ASSERT_NULL(probe.screen.rowKey(99));
    TEST_ASSERT_NULL(probe.screen.rowButton(99));
}

// Left and Right on the row step through the layouts: the app gets a step of one.
void test_settings_layout_row_steps_with_left_and_right(void) {
    SettingsProbe probe;
    probe.screen.selectRow("keyboard_layout");
    TEST_ASSERT_EQUAL_INT(8, probe.screen.selectedIndex());
    probe.screen.adjustValue(-1);
    probe.screen.adjustValue(1);
    TEST_ASSERT_EQUAL_INT(2, static_cast<int>(probe.changes.size()));
    TEST_ASSERT_EQUAL_STRING("keyboard_layout", probe.changes[0].setting.c_str());
    TEST_ASSERT_EQUAL_INT(-1, probe.changes[0].value);
    TEST_ASSERT_FALSE(probe.changes[0].absolute);
    TEST_ASSERT_EQUAL_INT(1, probe.changes[1].value);
    TEST_ASSERT_FALSE(probe.changes[1].absolute);
    TEST_ASSERT_FALSE(probe.screen.pickerActive());
}

// Enter opens the list of the layouts. The list names each layout, and it starts at the layout
// of the device.
void test_settings_enter_opens_the_list_of_the_layouts(void) {
    SettingsProbe probe;
    probe.screen.selectRow("keyboard_layout");
    probe.screen.selectCurrent();
    TEST_ASSERT_TRUE(probe.screen.pickerActive());
    TEST_ASSERT_NOT_NULL(probe.screen.pickerRoller());
    TEST_ASSERT_EQUAL_INT(0, static_cast<int>(probe.changes.size()));
    TEST_ASSERT_EQUAL_STRING(
        "US (English)\nUK (English)\nGerman (QWERTZ)\nFrench (AZERTY)\nCroatian (QWERTZ)",
        lv_roller_get_options(probe.screen.pickerRoller()));
    TEST_ASSERT_EQUAL_UINT32(0, probe.listPosition());
    for (int layout = 0; layout < kKeyboardLayoutCount; ++layout) {
        // A label is a string of the files, not the key.
        TEST_ASSERT_FALSE(Strings::getInstance().get(Theme::getKeyboardLayoutLabelKey(layout)) ==
                          std::string(Theme::getKeyboardLayoutLabelKey(layout)));
    }
}

// The list accepts the layout itself: the app gets the number of the layout.
void test_settings_the_list_accepts_a_layout(void) {
    SettingsProbe probe;
    probe.screen.openPicker("keyboard_layout");
    TEST_ASSERT_TRUE(probe.screen.pickerActive());
    TEST_ASSERT_EQUAL_INT(8, probe.screen.selectedIndex());
    probe.screen.moveSelection(3);
    TEST_ASSERT_EQUAL_UINT32(3, probe.listPosition());
    probe.screen.selectCurrent();
    TEST_ASSERT_FALSE(probe.screen.pickerActive());
    TEST_ASSERT_NULL(probe.screen.pickerRoller());
    TEST_ASSERT_EQUAL_INT(1, static_cast<int>(probe.changes.size()));
    TEST_ASSERT_EQUAL_STRING("keyboard_layout", probe.changes[0].setting.c_str());
    TEST_ASSERT_TRUE(probe.changes[0].absolute);
    TEST_ASSERT_EQUAL_INT(3, probe.changes[0].value);
    TEST_ASSERT_EQUAL_STRING("", probe.changes[0].value_str.c_str());
    // The app gives the new settings back to the screen: the row shows the name of the layout.
    probe.settings.keyboard_layout = static_cast<int>(intToLayout(probe.changes[0].value));
    probe.screen.setSettings(probe.settings);
    TEST_ASSERT_EQUAL_STRING("French (AZERTY)",
                            probe.screen.rowValue(probe.screen.indexOfKey("keyboard_layout")));
}

// A device with the Croatian layout shows its name, and the list opens at it and wraps.
void test_settings_the_list_starts_at_the_current_layout_and_wraps(void) {
    AppSettings settings;
    settings.keyboard_layout = static_cast<int>(KeyboardLayout::HR);
    SettingsProbe probe(settings);
    TEST_ASSERT_EQUAL_STRING("Croatian (QWERTZ)",
                            probe.screen.rowValue(probe.screen.indexOfKey("keyboard_layout")));
    probe.screen.openPicker("keyboard_layout");
    TEST_ASSERT_EQUAL_UINT32(4, probe.listPosition());
    probe.screen.moveSelection(1);
    TEST_ASSERT_EQUAL_UINT32(0, probe.listPosition());
    probe.screen.selectCurrent();
    TEST_ASSERT_EQUAL_INT(1, static_cast<int>(probe.changes.size()));
    TEST_ASSERT_TRUE(probe.changes[0].absolute);
    TEST_ASSERT_EQUAL_INT(0, probe.changes[0].value);
}

// A number without a layout in the settings gives US on the screen.
void test_settings_a_layout_without_a_number_shows_us(void) {
    AppSettings settings;
    settings.keyboard_layout = 42;
    SettingsProbe probe(settings);
    TEST_ASSERT_EQUAL_STRING("US (English)",
                            probe.screen.rowValue(probe.screen.indexOfKey("keyboard_layout")));
}

// Left and Right move in the list, as Up and Down do. Nothing changes before Enter.
void test_settings_left_and_right_move_in_the_list(void) {
    SettingsProbe probe;
    probe.screen.openPicker("keyboard_layout");
    probe.screen.adjustValue(1);
    TEST_ASSERT_EQUAL_UINT32(1, probe.listPosition());
    probe.screen.adjustValue(-1);
    probe.screen.adjustValue(-1);
    TEST_ASSERT_EQUAL_UINT32(4, probe.listPosition());
    probe.screen.moveSelection(-1);
    TEST_ASSERT_EQUAL_UINT32(3, probe.listPosition());
    TEST_ASSERT_EQUAL_INT(0, static_cast<int>(probe.changes.size()));
}

// Esc puts the list away and stays on the screen. A second Esc leaves the screen.
void test_settings_escape_puts_the_list_away(void) {
    SettingsProbe probe;
    probe.screen.openPicker("keyboard_layout");
    TEST_ASSERT_TRUE(probe.screen.handleBack());
    TEST_ASSERT_FALSE(probe.screen.pickerActive());
    TEST_ASSERT_EQUAL_INT(0, probe.closed);
    TEST_ASSERT_EQUAL_INT(0, static_cast<int>(probe.changes.size()));
    // The row is still selected: Enter opens the list again.
    TEST_ASSERT_EQUAL_INT(8, probe.screen.selectedIndex());
    probe.screen.selectCurrent();
    TEST_ASSERT_TRUE(probe.screen.pickerActive());
    probe.screen.handleBack();
    TEST_ASSERT_FALSE(probe.screen.handleBack());
}

// A key without a row changes nothing. A setting without a list selects its row only.
void test_settings_open_without_a_list_selects_the_row(void) {
    SettingsProbe probe;
    probe.screen.selectRow("brightness");
    const int before = probe.screen.selectedIndex();
    probe.screen.openPicker("no_such_setting");
    TEST_ASSERT_EQUAL_INT(before, probe.screen.selectedIndex());
    TEST_ASSERT_FALSE(probe.screen.pickerActive());
    probe.screen.openPicker("theme");
    TEST_ASSERT_EQUAL_INT(0, probe.screen.selectedIndex());
    TEST_ASSERT_FALSE(probe.screen.pickerActive());
    // Enter on a row without a list gives a step of that setting.
    probe.screen.selectCurrent();
    TEST_ASSERT_EQUAL_INT(1, static_cast<int>(probe.changes.size()));
    TEST_ASSERT_EQUAL_STRING("theme", probe.changes[0].setting.c_str());
    TEST_ASSERT_EQUAL_INT(1, probe.changes[0].value);
    // "Advanced" and "Back" have no value and no step.
    probe.screen.selectRow("back");
    probe.screen.adjustValue(1);
    probe.screen.selectCurrent();
    TEST_ASSERT_EQUAL_INT(1, static_cast<int>(probe.changes.size()));
    TEST_ASSERT_EQUAL_INT(1, probe.closed);
    probe.screen.selectRow("advanced");
    probe.screen.selectCurrent();
    TEST_ASSERT_EQUAL_INT(1, static_cast<int>(probe.navigations.size()));
    TEST_ASSERT_EQUAL_STRING("advanced", probe.navigations[0].c_str());
}

// The box of the list covers the rows of the screen below it. A row above it stays free: a
// touch on it puts the list away and does what a touch on the row does.
void test_settings_a_touch_on_a_free_row_puts_the_list_away(void) {
    SettingsProbe probe;
    probe.screen.openPicker("keyboard_layout");
    const int theme = probe.screen.indexOfKey("theme");
    lv_obj_t* row = probe.screen.rowButton(theme);
    TEST_ASSERT_TRUE(isOnTheDisplay(row));
    int x = 0;
    int y = 0;
    ui_test::center(row, x, y);
    // The row is free: the box of the list is not on the point.
    lv_area_t box;
    lv_obj_get_coords(lv_obj_get_parent(probe.screen.pickerRoller()), &box);
    TEST_ASSERT_FALSE(isOn(box, x, y));
    ui_test::tap(x, y);
    TEST_ASSERT_FALSE(probe.screen.pickerActive());
    TEST_ASSERT_EQUAL_INT(theme, probe.screen.selectedIndex());
    // The touch is a step of that setting, as Enter on the row is.
    TEST_ASSERT_EQUAL_INT(1, static_cast<int>(probe.changes.size()));
    TEST_ASSERT_EQUAL_STRING("theme", probe.changes[0].setting.c_str());
    TEST_ASSERT_EQUAL_INT(1, probe.changes[0].value);
    TEST_ASSERT_FALSE(probe.changes[0].absolute);
}

// The list is in its box, and the box is on the display: on the device and on the small display
// of the simulator.
void test_settings_the_list_is_in_its_box_on_the_display(void) {
    const int sizes[][2] = {{ui_test::kDeviceWidth, ui_test::kDeviceHeight},
                            {ui_test::kSimulatorWidth, ui_test::kSimulatorHeight}};
    for (const auto& size : sizes) {
        ui_test::begin(size[0], size[1]);
        SettingsProbe probe;
        probe.screen.openPicker("keyboard_layout");
        lv_obj_t* roller = probe.screen.pickerRoller();
        lv_area_t roller_area;
        lv_area_t box_area;
        lv_obj_get_coords(roller, &roller_area);
        lv_obj_get_coords(lv_obj_get_parent(roller), &box_area);
        TEST_ASSERT_TRUE(isInside(box_area, roller_area));
        TEST_ASSERT_TRUE(isOnTheDisplay(roller));
        TEST_ASSERT_TRUE(lv_obj_get_height(roller) >= 3 * rowPitch(roller));
    }
}

// On the device, each layout is in view at the first selection and at the last. The user sees
// that the Croatian layout is there without a scroll.
void test_settings_the_list_shows_each_layout_at_each_selection(void) {
    SettingsProbe probe;
    probe.screen.openPicker("keyboard_layout");
    lv_obj_t* roller = probe.screen.pickerRoller();
    // Nine rows: the five layouts, and four rows on each side of the selection.
    TEST_ASSERT_EQUAL_INT(9, lv_obj_get_height(roller) / rowPitch(roller));
    TEST_ASSERT_EQUAL_INT(1, static_cast<int>(lv_obj_get_child_count(roller)));
    lv_obj_t* options = lv_obj_get_child(roller, 0);
    lv_area_t roller_area;
    lv_area_t options_area;
    lv_obj_get_coords(roller, &roller_area);
    lv_obj_get_coords(options, &options_area);
    TEST_ASSERT_TRUE(options_area.y2 - options_area.y1 + 1 > 4 * rowPitch(roller));
    TEST_ASSERT_TRUE(isInside(roller_area, options_area));
    // The box is on the display.
    TEST_ASSERT_TRUE(isOnTheDisplay(lv_obj_get_parent(roller)));

    probe.screen.moveSelection(4);
    TEST_ASSERT_EQUAL_UINT32(4, probe.listPosition());
    lv_obj_get_coords(options, &options_area);
    TEST_ASSERT_TRUE(isInside(roller_area, options_area));
}

// The box of a list with three options is lower: five rows are enough for each option.
void test_settings_the_list_of_three_options_has_five_rows(void) {
    SettingsProbe probe;
    probe.screen.openPicker("editor_margin");
    lv_obj_t* roller = probe.screen.pickerRoller();
    TEST_ASSERT_EQUAL_INT(5, lv_obj_get_height(roller) / rowPitch(roller));
    probe.screen.openPicker("font_size");
    roller = probe.screen.pickerRoller();
    // A long list has nine rows at the most.
    TEST_ASSERT_EQUAL_INT(9, lv_obj_get_height(roller) / rowPitch(roller));
}

// The options of the list of the font sizes, as the table of the fonts has them.
std::string fontSizeOptions() {
    std::string options;
    for (size_t i = 0; i < Theme::getEditorFontSizeCount(); ++i) {
        if (i > 0) {
            options += "\n";
        }
        options += std::to_string(Theme::getEditorFontSize(i)) + " px";
    }
    return options;
}

// The place of a size in the table of the fonts, or -1 when the fonts do not have the size.
int fontSizeIndex(int size) {
    for (size_t i = 0; i < Theme::getEditorFontSizeCount(); ++i) {
        if (Theme::getEditorFontSize(i) == size) {
            return static_cast<int>(i);
        }
    }
    return -1;
}

// The list of the font sizes has the sizes of the fonts and no other size. Before, it had each
// even number from 14 to 240 (114 options), and a text showed in the nearest font: most options
// did nothing. The list must have its rows on the first open of a screen, as on the next opens.
// (The device once showed a vertical line only.) On the device the list has nine rows.
void test_settings_the_list_of_the_font_sizes_opens_on_the_first_open(void) {
    const int sizes[][2] = {{ui_test::kDeviceWidth, ui_test::kDeviceHeight},
                            {ui_test::kSimulatorWidth, ui_test::kSimulatorHeight}};
    // The table of the fonts starts at 14 and has 16 after it.
    TEST_ASSERT_EQUAL_INT(14, Theme::getEditorFontSize(0));
    TEST_ASSERT_EQUAL_INT(16, Theme::getEditorFontSize(1));
    TEST_ASSERT_TRUE(Theme::getEditorFontSizeCount() >= 10);
    for (const auto& size : sizes) {
        ui_test::begin(size[0], size[1]);
        AppSettings settings;
        settings.font_size = 40;
        SettingsProbe probe(settings);
        probe.screen.openPicker("font_size");
        lv_obj_t* roller = probe.screen.pickerRoller();
        TEST_ASSERT_NOT_NULL(roller);
        const int rows = lv_obj_get_height(roller) / rowPitch(roller);
        TEST_ASSERT_TRUE(rows >= 3);
        if (size[0] == ui_test::kDeviceWidth) {
            TEST_ASSERT_EQUAL_INT(9, rows);
        }
        TEST_ASSERT_EQUAL_STRING(fontSizeOptions().c_str(), lv_roller_get_options(roller));
        // 40 is a size of the fonts: the list is on it.
        TEST_ASSERT_EQUAL_INT(fontSizeIndex(40), static_cast<int>(probe.listPosition()));
        TEST_ASSERT_TRUE(isOnTheDisplay(lv_obj_get_parent(roller)));
        // The list is a rectangle, not a vertical line.
        TEST_ASSERT_TRUE(lv_obj_get_width(roller) > 3 * rowPitch(roller));
        const int height = lv_obj_get_height(roller);
        const int width = lv_obj_get_width(roller);

        // Esc puts the list away. The next open gives the same list at the same option.
        TEST_ASSERT_TRUE(probe.screen.handleBack());
        TEST_ASSERT_FALSE(probe.screen.pickerActive());
        probe.screen.selectCurrent();
        roller = probe.screen.pickerRoller();
        TEST_ASSERT_EQUAL_INT(height, lv_obj_get_height(roller));
        TEST_ASSERT_EQUAL_INT(width, lv_obj_get_width(roller));
        TEST_ASSERT_EQUAL_INT(fontSizeIndex(40), static_cast<int>(probe.listPosition()));
    }
}

// A settings file of an older firmware can have a size that the fonts do not have. The list
// opens on the size that the editor shows, and Enter gives a size of the fonts.
void test_settings_the_list_of_the_font_sizes_opens_on_the_nearest_size(void) {
    // The stored size and the size that the editor shows. 26 is between 24 and 28: the nearest
    // size is the smaller one.
    const int cases[][2] = {{100, 72}, {26, 24}, {27, 28}, {240, 72}, {-5, 14}, {17, 16}};
    for (const auto& item : cases) {
        ui_test::begin(ui_test::kDeviceWidth, ui_test::kDeviceHeight);
        AppSettings settings;
        settings.font_size = item[0];
        SettingsProbe probe(settings);
        probe.screen.openPicker("font_size");
        TEST_ASSERT_EQUAL_INT(fontSizeIndex(item[1]), static_cast<int>(probe.listPosition()));
        probe.screen.selectCurrent();
        TEST_ASSERT_FALSE(probe.screen.pickerActive());
        TEST_ASSERT_EQUAL_INT(1, static_cast<int>(probe.changes.size()));
        TEST_ASSERT_EQUAL_STRING("font_size", probe.changes[0].setting.c_str());
        TEST_ASSERT_TRUE(probe.changes[0].absolute);
        TEST_ASSERT_EQUAL_INT(item[1], probe.changes[0].value);
    }
}

// Left and Right on the row of the font size give the next size of the fonts, through
// Theme::stepEditorFontSize(). No step gives a size that the fonts do not have, also from a
// size of an older firmware.
void test_the_font_size_steps_through_the_sizes_of_the_fonts(void) {
    const int count = static_cast<int>(Theme::getEditorFontSizeCount());
    TEST_ASSERT_TRUE(count >= 10);
    const int smallest = Theme::getEditorFontSize(0);
    const int largest = Theme::getEditorFontSize(static_cast<size_t>(count - 1));
    for (int i = 0; i < count; ++i) {
        const int size = Theme::getEditorFontSize(static_cast<size_t>(i));
        TEST_ASSERT_EQUAL_INT(size, Theme::nearestEditorFontSize(size));
        TEST_ASSERT_EQUAL_INT(size, Theme::stepEditorFontSize(size, 0));
        // A step at an end of the list stays at that end.
        TEST_ASSERT_EQUAL_INT(Theme::getEditorFontSize(static_cast<size_t>(std::min(i + 1, count - 1))),
                              Theme::stepEditorFontSize(size, 1));
        TEST_ASSERT_EQUAL_INT(Theme::getEditorFontSize(static_cast<size_t>(std::max(i - 1, 0))),
                              Theme::stepEditorFontSize(size, -1));
        if (i + 1 < count) {
            // A size between two sizes of the fonts goes to the size above and to the size below.
            const int above = Theme::getEditorFontSize(static_cast<size_t>(i + 1));
            TEST_ASSERT_EQUAL_INT(above, Theme::stepEditorFontSize(size + 1, 1));
            TEST_ASSERT_EQUAL_INT(size, Theme::stepEditorFontSize(above - 1, -1));
        }
    }
    TEST_ASSERT_EQUAL_INT(smallest, Theme::stepEditorFontSize(smallest, -1));
    TEST_ASSERT_EQUAL_INT(largest, Theme::stepEditorFontSize(largest, 1));
    // A stored size out of the table comes back into the table with each direction.
    TEST_ASSERT_EQUAL_INT(largest, Theme::stepEditorFontSize(240, 1));
    TEST_ASSERT_EQUAL_INT(largest, Theme::stepEditorFontSize(240, -1));
    TEST_ASSERT_EQUAL_INT(smallest, Theme::stepEditorFontSize(0, 1));
    TEST_ASSERT_EQUAL_INT(smallest, Theme::stepEditorFontSize(0, -1));
    TEST_ASSERT_EQUAL_INT(smallest, Theme::nearestEditorFontSize(-5));
    TEST_ASSERT_EQUAL_INT(largest, Theme::nearestEditorFontSize(240));
    // An index out of range gives the last size.
    TEST_ASSERT_EQUAL_INT(largest, Theme::getEditorFontSize(static_cast<size_t>(count)));
    TEST_ASSERT_EQUAL_INT(largest, Theme::getEditorFontSize(static_cast<size_t>(count + 7)));
}

// A touch on an option of the list accepts that option.
void test_settings_a_touch_on_an_option_accepts_it(void) {
    SettingsProbe probe;
    probe.screen.openPicker("keyboard_layout");
    lv_obj_t* roller = probe.screen.pickerRoller();
    int x = 0;
    int y = 0;
    ui_test::center(roller, x, y);
    // The third option is two rows below the middle of the list.
    ui_test::tap(x, y + 2 * rowPitch(roller));
    TEST_ASSERT_EQUAL_INT(1, static_cast<int>(probe.changes.size()));
    TEST_ASSERT_TRUE(probe.changes[0].absolute);
    TEST_ASSERT_EQUAL_INT(2, probe.changes[0].value);
    TEST_ASSERT_FALSE(probe.screen.pickerActive());
}

// A drag moves the list. When the finger goes up, the option in the middle is accepted.
void test_settings_a_drag_in_the_list_accepts_the_option_in_the_middle(void) {
    SettingsProbe probe;
    probe.screen.openPicker("keyboard_layout");
    lv_obj_t* roller = probe.screen.pickerRoller();
    int x = 0;
    int y = 0;
    ui_test::center(roller, x, y);
    const int distance = 2 * rowPitch(roller);
    ui_test::pointerDown(x, y);
    ui_test::runFor(60);
    for (int step = 1; step <= 8; ++step) {
        ui_test::pointerMove(x, y - distance * step / 8);
        ui_test::runFor(40);
    }
    TEST_ASSERT_EQUAL_INT(0, static_cast<int>(probe.changes.size()));
    // The finger stops before it goes up: the list does not move on.
    ui_test::runFor(150);
    ui_test::pointerUp();
    ui_test::runFor(100);
    TEST_ASSERT_EQUAL_INT(1, static_cast<int>(probe.changes.size()));
    TEST_ASSERT_TRUE(probe.changes[0].absolute);
    TEST_ASSERT_EQUAL_INT(2, probe.changes[0].value);
    TEST_ASSERT_FALSE(probe.screen.pickerActive());
}

// In Doze, the screen is dark (issue #38). The app refuses a touch in Doze in its callback on
// the input device: the touch turns the backlight on, and it does not click the object under
// the finger. The test pins the rules of LVGL that the app relies on:
//
// - An event of the input device goes to the callbacks of the device first, then to the object.
//   In a callback of the device, `lv_indev_active()` is the device, and `lv_event_get_indev()`
//   is the object under the finger. A call of `lv_indev_wait_release()` with that value writes
//   into the object.
// - `lv_indev_stop_processing()` keeps the press from the object, and
//   `lv_indev_wait_release()` ends the touch without a click. Without these calls, the same
//   touch accepts the option (the two tests before).
void test_settings_a_refused_touch_does_not_click(void) {
    SettingsProbe probe;
    probe.screen.openPicker("keyboard_layout");
    lv_obj_t* roller = probe.screen.pickerRoller();
    int x = 0;
    int y = 0;
    ui_test::center(roller, x, y);
    struct Rule {
        int presses = 0;  // The events LV_EVENT_PRESSED of the input device
        int presses_on_object = 0;  // The events LV_EVENT_PRESSED of the roller
        const void* param = nullptr;  // The param of the first event of the input device
    } rule;
    lv_indev_add_event_cb(
        ui_test::touchPointer(),
        [](lv_event_t* event) {
            auto* rule = static_cast<Rule*>(lv_event_get_user_data(event));
            ++rule->presses;
            rule->param = lv_event_get_param(event);
            // The app refuses a touch only in Doze: the first touch here.
            if (rule->presses == 1) {
                lv_indev_stop_processing(lv_indev_active());
                lv_indev_wait_release(lv_indev_active());
            }
        },
        LV_EVENT_PRESSED, &rule);
    lv_obj_add_event_cb(
        roller,
        [](lv_event_t* event) {
            ++static_cast<Rule*>(lv_event_get_user_data(event))->presses_on_object;
        },
        LV_EVENT_PRESSED, &rule);
    const int third = y + 2 * rowPitch(roller);
    // The point is the third option, as in the test before.
    ui_test::tap(x, third);
    ui_test::runFor(200);
    // The param of the event of the input device is the object under the finger.
    TEST_ASSERT_EQUAL_PTR(roller, rule.param);
    // The input device got one press. The roller got none, and no option is accepted.
    TEST_ASSERT_EQUAL_INT(1, rule.presses);
    TEST_ASSERT_EQUAL_INT(0, rule.presses_on_object);
    TEST_ASSERT_EQUAL_INT(0, static_cast<int>(probe.changes.size()));
    TEST_ASSERT_TRUE(probe.screen.pickerActive());
    // The touch that follows is a normal touch: the refusal is for one touch.
    ui_test::tap(x, third);
    ui_test::runFor(100);
    TEST_ASSERT_EQUAL_INT(2, rule.presses);
    TEST_ASSERT_EQUAL_INT(1, rule.presses_on_object);
    TEST_ASSERT_EQUAL_INT(1, static_cast<int>(probe.changes.size()));
    TEST_ASSERT_FALSE(probe.screen.pickerActive());
}

// ============================================================================
// The menu
// ============================================================================

// The menu starts at the first item. Enter runs the item.
void test_menu_starts_at_the_first_item_and_runs_it(void) {
    MenuProbe probe(kMenuLabels);
    TEST_ASSERT_EQUAL_INT(10, static_cast<int>(probe.menu.itemCount()));
    TEST_ASSERT_EQUAL_INT(0, probe.menu.selectedIndex());
    TEST_ASSERT_EQUAL_STRING("Resume writing", probe.menu.itemLabel(0));
    TEST_ASSERT_NULL(probe.menu.itemLabel(10));
    probe.menu.selectCurrent();
    TEST_ASSERT_EQUAL_INT(1, static_cast<int>(probe.runs.size()));
    TEST_ASSERT_EQUAL_INT(0, probe.runs[0]);
}

// The selection wraps at the two ends of the list.
void test_menu_selection_wraps(void) {
    MenuProbe probe(kMenuLabels);
    probe.menu.moveSelection(-1);
    TEST_ASSERT_EQUAL_INT(9, probe.menu.selectedIndex());
    TEST_ASSERT_TRUE(probe.menu.itemButton(9) != nullptr);
    probe.menu.selectCurrent();
    TEST_ASSERT_EQUAL_INT(9, probe.runs[0]);
    // Ten steps go round the list of ten items: the last step is the first item again.
    for (int i = 0; i < 9; ++i) {
        probe.menu.moveSelection(1);
        TEST_ASSERT_EQUAL_INT(i, probe.menu.selectedIndex());
    }
    probe.menu.moveSelection(1);
    TEST_ASSERT_EQUAL_INT(9, probe.menu.selectedIndex());
    probe.menu.show();
    TEST_ASSERT_EQUAL_INT(0, probe.menu.selectedIndex());
}

// "Keyboard layout" is in the menu, next to "Settings". A touch runs it.
void test_menu_has_keyboard_layout_next_to_settings(void) {
    MenuProbe probe(kMenuLabels);
    const int layout = probe.index_of("Keyboard layout");
    const int settings = probe.index_of("Settings");
    TEST_ASSERT_TRUE(layout >= 0);
    TEST_ASSERT_EQUAL_INT(settings + 1, layout);
    int x = 0;
    int y = 0;
    ui_test::center(probe.menu.itemButton(static_cast<size_t>(layout)), x, y);
    ui_test::tap(x, y);
    TEST_ASSERT_EQUAL_INT(1, static_cast<int>(probe.runs.size()));
    TEST_ASSERT_EQUAL_INT(layout, probe.runs[0]);
}

// The list of the menu has more rows than its height on the small display of the simulator. The
// selection stays in view.
void test_menu_keeps_the_selection_in_view_on_a_small_display(void) {
    ui_test::begin(ui_test::kSimulatorWidth, ui_test::kSimulatorHeight);
    MenuProbe probe(kMenuLabels);
    lv_obj_t* list = lv_obj_get_parent(probe.menu.itemButton(0));
    TEST_ASSERT_TRUE(isVisibleInList(list, probe.menu.itemButton(0)));
    for (int i = 0; i < 9; ++i) {
        probe.menu.moveSelection(1);
        ui_test::runFor(20);
        TEST_ASSERT_TRUE(isVisibleInList(list, probe.menu.itemButton(static_cast<size_t>(i + 1))));
    }
    probe.menu.moveSelection(1);
    ui_test::runFor(20);
    TEST_ASSERT_TRUE(isVisibleInList(list, probe.menu.itemButton(0)));
}

// ============================================================================
// The first-run screen
// ============================================================================

// The first-run screen shows the tip, the row of the keyboard layout, and the way to continue.
void test_first_run_shows_the_tip_the_layout_and_the_way_to_continue(void) {
    FirstRunProbe probe;
    TEST_ASSERT_EQUAL_STRING("Scribe", probe.screen.titleText());
    TEST_ASSERT_EQUAL_STRING("Start typing to write. Press Esc for menu. Hold Space for status.",
                             probe.screen.tipText());
    TEST_ASSERT_EQUAL_STRING("Press Enter to continue", probe.screen.dismissText());
    TEST_ASSERT_EQUAL_STRING("Keyboard layout", probe.screen.layoutLabelText());
    // The default is US.
    TEST_ASSERT_EQUAL_INT(static_cast<int>(KeyboardLayout::US), probe.screen.keyboardLayout());
    TEST_ASSERT_EQUAL_STRING("US (English)", probe.screen.layoutValueText());
    TEST_ASSERT_EQUAL_STRING(layoutName(static_cast<int>(KeyboardLayout::HR)), "Croatian (QWERTZ)");
    // Esc and Enter leave the screen through the app (`UIApp` handles the two keys itself).
}

// Left and Right step through the layouts and wrap. Each step reports the layout itself.
void test_first_run_left_and_right_step_through_the_layouts(void) {
    FirstRunProbe probe;
    for (int step = 0; step < kKeyboardLayoutCount; ++step) {
        probe.screen.adjustLayout(1);
        // The app applies the layout and gives it back to the screen.
        probe.screen.setKeyboardLayout(probe.reported.back());
        TEST_ASSERT_EQUAL_INT((step + 1) % kKeyboardLayoutCount, probe.screen.keyboardLayout());
    }
    TEST_ASSERT_EQUAL_INT(kKeyboardLayoutCount, static_cast<int>(probe.reported.size()));
    TEST_ASSERT_EQUAL_INT(0, probe.screen.keyboardLayout());
    TEST_ASSERT_EQUAL_STRING("US (English)", probe.screen.layoutValueText());
    // Back from the first layout gives the last one: Croatian.
    probe.screen.adjustLayout(-1);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(KeyboardLayout::HR), probe.reported.back());
    probe.screen.setKeyboardLayout(probe.reported.back());
    TEST_ASSERT_EQUAL_STRING("Croatian (QWERTZ)", probe.screen.layoutValueText());
}

// The arrows of the row are the touch screen: the left arrow goes back, the right one goes on.
void test_first_run_the_arrows_change_the_layout(void) {
    FirstRunProbe probe;
    probe.tapArrow(probe.screen.nextLayoutButton());
    TEST_ASSERT_EQUAL_INT(1, static_cast<int>(probe.reported.size()));
    TEST_ASSERT_EQUAL_INT(1, probe.reported[0]);
    probe.screen.setKeyboardLayout(1);
    probe.tapArrow(probe.screen.previousLayoutButton());
    TEST_ASSERT_EQUAL_INT(2, static_cast<int>(probe.reported.size()));
    TEST_ASSERT_EQUAL_INT(0, probe.reported[1]);
    probe.screen.setKeyboardLayout(0);
    TEST_ASSERT_EQUAL_INT(0, probe.dismissed);
    TEST_ASSERT_EQUAL_INT(2, static_cast<int>(probe.reported.size()));
}

// A long press on the first-run screen opens the menu in the app. The screen tells the app when
// the object under the finger is an arrow: a long press on an arrow stays on the screen, and the
// release changes the layout once.
void test_first_run_a_long_press_on_an_arrow_stays_on_the_screen(void) {
    FirstRunProbe probe;
    lv_obj_t* next = probe.screen.nextLayoutButton();
    lv_obj_t* previous = probe.screen.previousLayoutButton();
    lv_obj_t* box = lv_obj_get_parent(lv_obj_get_parent(next));
    lv_obj_t* tip = lv_obj_get_child(box, 0);
    TEST_ASSERT_TRUE(probe.screen.isArrow(next));
    TEST_ASSERT_TRUE(probe.screen.isArrow(previous));
    // The symbol of an arrow is the arrow.
    TEST_ASSERT_TRUE(probe.screen.isArrow(lv_obj_get_child(next, 0)));
    TEST_ASSERT_FALSE(probe.screen.isArrow(nullptr));
    TEST_ASSERT_FALSE(probe.screen.isArrow(tip));
    TEST_ASSERT_FALSE(probe.screen.isArrow(box));

    // The rule of the app (UIApp): a long press that is not on an arrow opens the menu.
    struct Rule {
        const ScreenFirstRun* screen;
        int menu_opens = 0;
    } rule{&probe.screen, 0};
    lv_indev_add_event_cb(
        ui_test::touchPointer(),
        [](lv_event_t* event) {
            auto* rule = static_cast<Rule*>(lv_event_get_user_data(event));
            if (!rule->screen->isArrow(lv_indev_get_active_obj())) {
                ++rule->menu_opens;
            }
        },
        LV_EVENT_LONG_PRESSED, &rule);

    int x = 0;
    int y = 0;
    ui_test::center(next, x, y);
    ui_test::hold(x, y, 600);
    TEST_ASSERT_EQUAL_INT(0, rule.menu_opens);
    TEST_ASSERT_EQUAL_INT(1, static_cast<int>(probe.reported.size()));
    ui_test::center(tip, x, y);
    ui_test::hold(x, y, 600);
    TEST_ASSERT_EQUAL_INT(1, rule.menu_opens);
    TEST_ASSERT_EQUAL_INT(1, static_cast<int>(probe.reported.size()));
}

// Without the app, the row changes the layout itself. A number without a layout gives US.
void test_first_run_the_row_works_without_the_app(void) {
    FirstRunProbe probe(/*with_callback=*/false);
    probe.screen.adjustLayout(1);
    TEST_ASSERT_EQUAL_INT(1, probe.screen.keyboardLayout());
    TEST_ASSERT_EQUAL_STRING("UK (English)", probe.screen.layoutValueText());
    probe.screen.setKeyboardLayout(42);
    TEST_ASSERT_EQUAL_INT(static_cast<int>(KeyboardLayout::US), probe.screen.keyboardLayout());
    TEST_ASSERT_EQUAL_STRING("US (English)", probe.screen.layoutValueText());
}

// On the small display of the simulator, the box of the tip and of the row is lower than what
// is in it, and it scrolls. The row is below the tip. A scroll brings the arrows in view, and a
// touch changes the layout.
void test_first_run_the_row_is_reachable_on_a_small_display(void) {
    ui_test::begin(ui_test::kSimulatorWidth, ui_test::kSimulatorHeight);
    FirstRunProbe probe;
    lv_obj_t* next = probe.screen.nextLayoutButton();
    lv_obj_t* box = lv_obj_get_parent(lv_obj_get_parent(next));
    TEST_ASSERT_TRUE(isOnTheDisplay(box));
    TEST_ASSERT_TRUE(lv_obj_get_height(box) < lv_obj_get_height(lv_obj_get_parent(next)));
    // The box is lower than its content, and an arrow fits in it.
    TEST_ASSERT_TRUE(lv_obj_get_scroll_bottom(box) > 0 || lv_obj_get_scroll_top(box) > 0);
    const int frame = 2 * (lv_obj_get_style_pad_top(box, LV_PART_MAIN) +
                           lv_obj_get_style_border_width(box, LV_PART_MAIN));
    TEST_ASSERT_TRUE(lv_obj_get_height(box) >= lv_obj_get_height(next) + frame);
    showRow(next);
    TEST_ASSERT_TRUE(isVisibleInList(box, next));
    probe.tapArrow(next);
    TEST_ASSERT_EQUAL_INT(1, static_cast<int>(probe.reported.size()));
    TEST_ASSERT_EQUAL_INT(1, probe.reported[0]);
    // The app applies the layout and gives it back to the screen.
    probe.screen.setKeyboardLayout(probe.reported[0]);
    showRow(probe.screen.previousLayoutButton());
    TEST_ASSERT_TRUE(isVisibleInList(box, probe.screen.previousLayoutButton()));
    probe.tapArrow(probe.screen.previousLayoutButton());
    TEST_ASSERT_EQUAL_INT(2, static_cast<int>(probe.reported.size()));
    TEST_ASSERT_EQUAL_INT(0, probe.reported[1]);
}

// On the device, the tip is above the row, and each part of the row is in view.
void test_first_run_the_tip_is_above_the_row_on_the_device(void) {
    FirstRunProbe probe;
    // The box has the tip and the row. The row has, in order, the name of the setting, the
    // arrows, the layout, and the hint.
    lv_obj_t* next = probe.screen.nextLayoutButton();
    lv_obj_t* row = lv_obj_get_parent(next);
    lv_obj_t* box = lv_obj_get_parent(row);
    TEST_ASSERT_EQUAL_INT(2, lv_obj_get_child_count(box));
    TEST_ASSERT_EQUAL_INT(5, lv_obj_get_child_count(row));
    lv_area_t box_area;
    lv_area_t tip;
    lv_area_t row_area;
    lv_area_t value;
    lv_area_t hint;
    lv_area_t name;
    lv_obj_get_coords(box, &box_area);
    lv_obj_get_coords(lv_obj_get_child(box, 0), &tip);
    lv_obj_get_coords(row, &row_area);
    lv_obj_get_coords(lv_obj_get_child(row, 0), &name);
    lv_obj_get_coords(lv_obj_get_child(row, 3), &value);
    lv_obj_get_coords(lv_obj_get_child(row, 4), &hint);
    TEST_ASSERT_TRUE(isOnTheDisplay(box));
    TEST_ASSERT_TRUE(isVisibleInList(box, row));
    TEST_ASSERT_TRUE(isVisibleInList(box, lv_obj_get_child(box, 0)));
    TEST_ASSERT_TRUE(tip.y2 < name.y1);
    // From top to bottom: the name, the layout, the hint.
    TEST_ASSERT_TRUE(name.y2 < value.y1);
    TEST_ASSERT_TRUE(value.y2 < hint.y1);
    TEST_ASSERT_TRUE(hint.y2 <= row_area.y2);
    // The layout is between the two arrows.
    lv_area_t previous_area;
    lv_area_t next_area;
    lv_obj_get_coords(probe.screen.previousLayoutButton(), &previous_area);
    lv_obj_get_coords(next, &next_area);
    TEST_ASSERT_TRUE(previous_area.x2 < value.x1);
    TEST_ASSERT_TRUE(next_area.x1 > value.x2);
    TEST_ASSERT_TRUE(previous_area.y1 == next_area.y1);
    // The hint is in the row: it wraps on a narrow display.
    TEST_ASSERT_TRUE(hint.x1 >= row_area.x1 && hint.x2 <= row_area.x2);
    // The layout has the center of the arrows.
    TEST_ASSERT_EQUAL_INT((previous_area.y1 + previous_area.y2) / 2, (value.y1 + value.y2) / 2);
    // The tip, the gap, and the row are a group in the middle of the box.
    const int above = tip.y1 - box_area.y1;
    const int below = box_area.y2 - row_area.y2;
    TEST_ASSERT_TRUE(above > below ? above - below <= 1 : below - above <= 1);
    // Each arrow has 56 pixels on each side: a target for a finger.
    TEST_ASSERT_EQUAL_INT(56, lv_obj_get_width(next));
    TEST_ASSERT_EQUAL_INT(56, lv_obj_get_height(next));
    TEST_ASSERT_EQUAL_INT(56, lv_obj_get_width(probe.screen.previousLayoutButton()));
}

// The group is in the middle of the box at each scale of the interface on the device. The box
// is on the display, and the row is in the box.
void test_first_run_fits_at_each_ui_scale(void) {
    static const int scales[] = {50, 75, 100, 125, 150};
    for (int scale : scales) {
        Theme::setUiScalePercent(scale);
        FirstRunProbe probe;
        lv_obj_t* next = probe.screen.nextLayoutButton();
        lv_obj_t* row = lv_obj_get_parent(next);
        lv_obj_t* box = lv_obj_get_parent(row);
        lv_area_t box_area;
        lv_area_t row_area;
        lv_area_t hint_area;
        lv_area_t title_area;
        lv_area_t dismiss_area;
        lv_obj_get_coords(box, &box_area);
        lv_obj_get_coords(row, &row_area);
        lv_obj_get_coords(lv_obj_get_child(row, 4), &hint_area);
        lv_obj_get_coords(lv_obj_get_child(lv_obj_get_parent(box), 0), &title_area);
        lv_obj_get_coords(lv_obj_get_child(lv_obj_get_parent(box), 3), &dismiss_area);
        if (std::getenv("SCRIBE_UI_TREE")) {
            printf("--- first-run at %d percent\n", scale);
            ui_test::printTree(lv_obj_get_parent(box));
        }
        char message[64];
        std::snprintf(message, sizeof(message), "scale %d: the box", scale);
        TEST_ASSERT_TRUE_MESSAGE(isOnTheDisplay(box), message);
        std::snprintf(message, sizeof(message), "scale %d: the title is above the box", scale);
        TEST_ASSERT_TRUE_MESSAGE(title_area.y2 < box_area.y1, message);
        std::snprintf(message, sizeof(message), "scale %d: the box is above the way to continue",
                      scale);
        TEST_ASSERT_TRUE_MESSAGE(box_area.y2 < dismiss_area.y1, message);
        std::snprintf(message, sizeof(message), "scale %d: the hint is in the row or is away", scale);
        TEST_ASSERT_TRUE_MESSAGE(lv_obj_has_flag(lv_obj_get_child(row, 4), LV_OBJ_FLAG_HIDDEN) ||
                                     hint_area.y2 <= row_area.y2,
                                 message);
        std::snprintf(message, sizeof(message), "scale %d: the row is in view", scale);
        TEST_ASSERT_TRUE_MESSAGE(isVisibleInList(box, row), message);
        printf("  First run at %d percent: the box is %d px high, the row ends %d px below it.\n",
               scale, static_cast<int>(box_area.y2 - box_area.y1 + 1),
               static_cast<int>(row_area.y2 - box_area.y2));
    }
}

// The list of the layouts and the menu are on the display at each scale of the interface.
void test_the_list_and_the_menu_fit_at_each_ui_scale(void) {
    static const int scales[] = {50, 75, 100, 125, 150};
    for (int scale : scales) {
        Theme::setUiScalePercent(scale);
        {
            SettingsProbe probe;
            probe.screen.openPicker("keyboard_layout");
            lv_obj_t* roller = probe.screen.pickerRoller();
            lv_area_t roller_area;
            lv_area_t options_area;
            lv_area_t title_area;
            lv_obj_get_coords(roller, &roller_area);
            lv_obj_get_coords(lv_obj_get_child(roller, 0), &options_area);
            lv_obj_get_coords(lv_obj_get_child(lv_obj_get_parent(roller), 0), &title_area);
            char message[64];
            std::snprintf(message, sizeof(message), "scale %d: the box of the list", scale);
            TEST_ASSERT_TRUE_MESSAGE(isOnTheDisplay(lv_obj_get_parent(roller)), message);
            TEST_ASSERT_TRUE_MESSAGE(lv_obj_get_height(roller) >= 3 * rowPitch(roller), message);
            std::snprintf(message, sizeof(message), "scale %d: the title is above the list", scale);
            TEST_ASSERT_TRUE_MESSAGE(title_area.y2 < roller_area.y1, message);
            std::snprintf(message, sizeof(message), "scale %d: each layout is in view", scale);
            TEST_ASSERT_TRUE_MESSAGE(isInside(roller_area, options_area), message);
        }
        {
            MenuProbe probe(kMenuLabels);
            // The list of the menu is the second child of the screen.
            lv_obj_t* list = lv_obj_get_child(lv_obj_get_parent(probe.menu.itemButton(0)), 1);
            TEST_ASSERT_TRUE_MESSAGE(isOnTheDisplay(list), "the menu is on the display");
        }
    }
}

// ============================================================================
// The strings of the user interface
// ============================================================================

namespace {

// The keys of the strings of assets/strings/en.json, in the order of the file. A key is
// "block.name". `duplicates` gets each key whose name appears more than one time in its object:
// the loader keeps each child, and a parser that keeps the last value hides the first.
std::vector<std::string> stringKeysOfEnJson(std::vector<std::string>* duplicates) {
    std::vector<std::string> keys;
    const std::string text = readFile("assets/strings/en.json");
    cJSON* root = cJSON_Parse(text.c_str());
    TEST_ASSERT_NOT_NULL(root);
    std::function<void(cJSON*, const std::string&)> walk = [&](cJSON* node, const std::string& prefix) {
        std::set<std::string> names;
        for (cJSON* child = node->child; child; child = child->next) {
            if (!child->string) {
                continue;
            }
            const std::string key = prefix.empty() ? child->string : prefix + "." + child->string;
            if (!names.insert(child->string).second) {
                duplicates->push_back(key);
            }
            if (cJSON_IsString(child)) {
                keys.push_back(key);
            } else if (cJSON_IsObject(child)) {
                walk(child, key);
            }
        }
    };
    walk(root, "");
    cJSON_Delete(root);
    return keys;
}

// The text of each source of the firmware under components/ and main/. The generated fonts
// are not sources of the firmware: the strings do not appear in them.
std::string firmwareSources() {
    std::string text;
    for (const char* directory : {"components", "main"}) {
        const std::string root = std::string(SCRIBE_ROOT) + "/" + directory;
        for (const auto& entry : std::filesystem::recursive_directory_iterator(root)) {
            const std::string extension = entry.path().extension().string();
            if (!entry.is_regular_file() ||
                (extension != ".cpp" && extension != ".h" && extension != ".c")) {
                continue;
            }
            const std::string path = entry.path().string();
            if (path.find("/theme/generated/") != std::string::npos) {
                continue;
            }
            text += readFile(path.substr(std::string(SCRIBE_ROOT).size() + 1).c_str());
            text += '\n';
        }
    }
    return text;
}

}  // namespace

// A key that appears twice in en.json is a defect that waits. The loader keeps each child of the
// two blocks, and a tool that reads the file shows only the last block.
void test_en_json_has_no_key_twice(void) {
    std::vector<std::string> duplicates;
    const std::vector<std::string> keys = stringKeysOfEnJson(&duplicates);
    // The file has more than 300 strings today.
    TEST_ASSERT_TRUE(keys.size() > 300);
    std::string message = "A key appears twice in one object of assets/strings/en.json:";
    for (const std::string& key : duplicates) {
        message += " " + key;
    }
    TEST_ASSERT_MESSAGE(duplicates.empty(), message.c_str());
}

// A string that no source reads costs flash, and its line in SPECS.md describes a behavior that
// the device does not have. Each key of the file appears between quotes in a source.
void test_each_string_of_en_json_has_a_reader(void) {
    const std::string sources = firmwareSources();
    // The sources have a size in megabytes: the walk found them.
    TEST_ASSERT_TRUE(sources.size() > 1000000);
    std::vector<std::string> duplicates;
    for (const std::string& key : stringKeysOfEnJson(&duplicates)) {
        const std::string quoted = "\"" + key + "\"";
        const std::string message =
            key + " is in assets/strings/en.json, but no source reads it. Remove the string and "
                  "its line in SPECS.md, or add its reader.";
        TEST_ASSERT_MESSAGE(sources.find(quoted) != std::string::npos, message.c_str());
    }
}

// A string that is not in en.json shows its key on the display. Each key that a source of the
// firmware gives to `get` or `format` must be in the file.
void test_each_string_key_of_the_sources_is_in_en_json(void) {
    Strings& strings = Strings::getInstance();
    TEST_ASSERT_TRUE(strings.isLoaded());
    const char* const sources[] = {
        "components/scribe_ui/ui_app.cpp",
        "components/scribe_ui/key_input.cpp",
        "components/scribe_ui/ui_dialog.cpp",
        "components/scribe_ui/theme/theme.cpp",
        "components/scribe_ui/theme/fonts.cpp",
        "components/scribe_ui/widgets/text_view.cpp",
        "components/scribe_ui/widgets/toast.cpp",
        "main/app_main.cpp",
        "main/storage_task.cpp",
        "main/diagnostics_report.cpp",
    };
    std::vector<std::string> files(sources, sources + sizeof(sources) / sizeof(sources[0]));
    for (const char* name : {"confirm_dialog", "dialog_backup", "dialog_power_off", "screen_advanced",
                             "screen_ai", "screen_ai_prompt", "screen_backup", "screen_bluetooth",
                             "screen_diagnostics", "screen_editor", "screen_export", "screen_find",
                             "screen_first_run", "screen_help", "screen_magic_bar", "screen_menu",
                             "screen_new_project", "screen_projects", "screen_recovery",
                             "screen_settings", "screen_storage", "screen_usb_storage", "screen_wifi"}) {
        files.push_back(std::string("components/scribe_ui/ui_screens/") + name + ".cpp");
    }

    int keys = 0;
    for (const std::string& file : files) {
        const std::string text = readFile(file.c_str());
        TEST_ASSERT_MESSAGE(!text.empty(), file.c_str());
        // A line of a comment can name a key: the code gives the key between quotes.
        const std::string pattern[] = {"get(\"", "format(\""};
        for (const std::string& start : pattern) {
            size_t position = 0;
            while ((position = text.find(start, position)) != std::string::npos) {
                const size_t begin = position + start.size();
                const size_t end = text.find('"', begin);
                position = end == std::string::npos ? text.size() : end;
                const std::string key = text.substr(begin, end == std::string::npos ? end : end - begin);
                // Only a key of the strings: letters, digits, a dot or an underscore.
                if (key.empty() || key.find_first_not_of("abcdefghijklmnopqrstuvwxyz0123456789._") !=
                                       std::string::npos) {
                    continue;
                }
                ++keys;
                std::string message = file + ": \"" + key + "\" is not in assets/strings/en.json";
                TEST_ASSERT_MESSAGE(strings.get(key.c_str()) != key, message.c_str());
            }
        }
    }
    // The sources have keys, thus the search found them.
    TEST_ASSERT_TRUE(keys > 100);
}

// The keys that the code gives through a table: each theme, writing font and keyboard layout
// has a label.
void test_the_labels_of_the_tables_are_in_en_json(void) {
    Strings& strings = Strings::getInstance();
    for (size_t i = 0; i < Theme::getThemeCount(); ++i) {
        const char* key = Theme::getThemeLabelKey(Theme::getThemeIdByIndex(i));
        TEST_ASSERT_MESSAGE(strings.get(key) != key, key);
    }
    for (size_t i = 0; i < Theme::getEditorFontCount(); ++i) {
        const char* key = Theme::getEditorFontLabelKey(Theme::getEditorFontIdByIndex(i));
        TEST_ASSERT_MESSAGE(strings.get(key) != key, key);
    }
    for (int layout = 0; layout < kKeyboardLayoutCount; ++layout) {
        const char* key = Theme::getKeyboardLayoutLabelKey(layout);
        TEST_ASSERT_MESSAGE(strings.get(key) != key, key);
        // A number without a layout gives the label of US.
        TEST_ASSERT_EQUAL_STRING(Theme::getKeyboardLayoutLabelKey(static_cast<int>(KeyboardLayout::US)),
                                 Theme::getKeyboardLayoutLabelKey(kKeyboardLayoutCount + layout));
    }
}

// A character without a glyph in the font is an empty rectangle on the display. The device
// once showed that rectangle in the toast "Backup: synced". Each character of each string
// that the loader gives has a glyph in each font of the interface, at each scale.
void test_each_character_of_the_strings_has_a_glyph_in_each_font(void) {
    Strings& strings = Strings::getInstance();
    TEST_ASSERT_TRUE(strings.isLoaded());
    // The keys in the order of the file. Another test verifies that no key appears twice.
    std::vector<std::string> duplicates;
    const std::vector<std::string> keys = stringKeysOfEnJson(&duplicates);
    TEST_ASSERT_TRUE(duplicates.empty());
    // The file has more than 300 strings today.
    TEST_ASSERT_TRUE(keys.size() > 300);

    static const Theme::UiFontRole roles[] = {Theme::UiFontRole::Small, Theme::UiFontRole::Body,
                                              Theme::UiFontRole::Title, Theme::UiFontRole::Display};
    static const int scales[] = {50, 75, 100, 125, 150};
    size_t characters = 0;
    for (int scale : scales) {
        Theme::setUiScalePercent(scale);
        for (Theme::UiFontRole role : roles) {
            const lv_font_t* font = Theme::getUIFont(role);
            TEST_ASSERT_NOT_NULL(font);
            for (const std::string& key : keys) {
                const std::string value = strings.get(key.c_str());
                for (size_t i = 0; i < value.size();) {
                    const uint32_t code = codePointAt(value, i);
                    if (code < 0x20) {
                        continue;  // a line break
                    }
                    ++characters;
                    lv_font_glyph_dsc_t glyph;
                    const bool found = lv_font_get_glyph_dsc(font, &glyph, code, 0);
                    char message[160];
                    std::snprintf(message, sizeof(message), "U+%04X of \"%s\" at %d percent, role %d",
                                  static_cast<unsigned>(code), key.c_str(), scale, static_cast<int>(role));
                    TEST_ASSERT_TRUE_MESSAGE(found && !glyph.is_placeholder, message);
                }
            }
        }
    }
    TEST_ASSERT_TRUE(characters > 20000);
    // The loader writes "..." for the ellipsis and a symbol of LVGL for the check mark.
    TEST_ASSERT_TRUE(std::string(strings.get("hud.backup_synced")).find(kCheckMarkSymbol) !=
                     std::string::npos);
    TEST_ASSERT_TRUE(std::string(strings.get("hud.saving")).find("...") != std::string::npos);
}

// ============================================================================
// The Advanced settings screen
// ============================================================================

// The button of the list with the given text, or null.
lv_obj_t* listButtonWithText(lv_obj_t* list, const char* text) {
    const uint32_t count = lv_obj_get_child_count(list);
    for (uint32_t i = 0; i < count; ++i) {
        lv_obj_t* child = lv_obj_get_child(list, i);
        if (std::string(lv_list_get_button_text(list, child)) == text) {
            return child;
        }
    }
    return nullptr;
}

// "Back" is the last item of the Advanced settings. The keys reach it and run it, and a touch
// on it runs it too. The Bluetooth keyboard is off in the tests of the host, thus the screen
// has seven items here.
void test_advanced_back_goes_back_with_the_keys_and_with_a_touch(void) {
    ScreenAdvanced screen;
    int backs = 0;
    std::vector<std::string> destinations;
    screen.init();
    screen.setBackCallback([&] { ++backs; });
    screen.setNavigateCallback([&](const char* destination) { destinations.emplace_back(destination); });
    screen.show();
    ui_test::runFor(50);

    // The list is the second child of the screen, below the title.
    lv_obj_t* list = lv_obj_get_child(lv_screen_active(), 1);
    TEST_ASSERT_EQUAL_UINT32(7, lv_obj_get_child_count(list));
    lv_obj_t* back = lv_obj_get_child(list, 6);
    TEST_ASSERT_EQUAL_STRING(Strings::getInstance().get("settings.back"), lv_list_get_button_text(list, back));

    // The selection starts at the first item. Down moves it one row each time and wraps.
    TEST_ASSERT_TRUE(lv_obj_has_state(lv_obj_get_child(list, 0), LV_STATE_CHECKED));
    for (int i = 1; i <= 7; ++i) {
        screen.moveSelection(1);
        TEST_ASSERT_TRUE(lv_obj_has_state(lv_obj_get_child(list, i % 7), LV_STATE_CHECKED));
    }
    TEST_ASSERT_FALSE(lv_obj_has_state(back, LV_STATE_CHECKED));
    // Up from the first item wraps to "Back". Enter runs it.
    screen.moveSelection(-1);
    TEST_ASSERT_TRUE(lv_obj_has_state(back, LV_STATE_CHECKED));
    screen.selectCurrent();
    TEST_ASSERT_EQUAL_INT(1, backs);
    TEST_ASSERT_TRUE(listButtonWithText(list, Strings::getInstance().get("settings.back")) == back);
    TEST_ASSERT_TRUE(destinations.empty());

    // The selection goes back to the first item. A touch on "Back" runs it and does not move
    // the selection to another item first.
    screen.moveSelection(1);
    TEST_ASSERT_TRUE(lv_obj_has_state(lv_obj_get_child(list, 0), LV_STATE_CHECKED));
    TEST_ASSERT_FALSE(lv_obj_has_state(back, LV_STATE_CHECKED));
    showRow(back);
    int x = 0;
    int y = 0;
    ui_test::center(back, x, y);
    ui_test::tap(x, y);
    TEST_ASSERT_EQUAL_INT(2, backs);
    TEST_ASSERT_TRUE(destinations.empty());
    // A touch on another item runs that item, not "Back".
    lv_obj_t* diagnostics = listButtonWithText(list, Strings::getInstance().get("settings.diagnostics"));
    TEST_ASSERT_NOT_NULL(diagnostics);
    showRow(diagnostics);
    ui_test::center(diagnostics, x, y);
    ui_test::tap(x, y);
    TEST_ASSERT_EQUAL_INT(2, backs);
    TEST_ASSERT_EQUAL_UINT32_MESSAGE(1, static_cast<uint32_t>(destinations.size()),
                                     "one destination: diagnostics");
    if (destinations.size() == 1) {
        TEST_ASSERT_EQUAL_STRING("diagnostics", destinations[0].c_str());
    }
    TEST_ASSERT_TRUE(lv_obj_has_state(diagnostics, LV_STATE_CHECKED));
}

// The list of the Advanced settings shows its last item, "Back", at each scale of the
// interface, and a tap on it reaches the item and not the border of the list.
void test_advanced_back_is_reachable_at_each_ui_scale(void) {
    static const int scales[] = {50, 75, 100, 125, 150};
    for (int scale : scales) {
        ui_test::begin();
        Theme::setUiScalePercent(scale);
        ScreenAdvanced screen;
        int backs = 0;
        screen.init();
        screen.setBackCallback([&] { ++backs; });
        screen.show();
        ui_test::runFor(50);
        lv_obj_t* list = lv_obj_get_child(lv_screen_active(), 1);
        lv_obj_t* back = lv_obj_get_child(list, lv_obj_get_child_count(list) - 1);
        showRow(back);
        char message[96];
        std::snprintf(message, sizeof(message), "scale %d: the list is on the display", scale);
        TEST_ASSERT_TRUE_MESSAGE(isOnTheDisplay(list), message);
        std::snprintf(message, sizeof(message), "scale %d: \"Back\" is in view", scale);
        TEST_ASSERT_TRUE_MESSAGE(isVisibleInList(list, back), message);
        int x = 0;
        int y = 0;
        ui_test::center(back, x, y);
        ui_test::tap(x, y);
        std::snprintf(message, sizeof(message), "scale %d: a touch on \"Back\" goes back", scale);
        TEST_ASSERT_EQUAL_INT_MESSAGE(1, backs, message);
        if (scale == 100) ui_test::shot("advanced");
    }
}

// ============================================================================
// The Diagnostics screen
// ============================================================================

// The text of a row of a list, without its icon. A row is a button with a label
// (`lv_list_add_button()`), or a label with an icon before the text (`Theme::createTextRow()`).
// The icon is a symbol of LVGL: its bytes are above ASCII.
std::string rowText(lv_obj_t* list, lv_obj_t* row) {
    if (!lv_obj_check_type(row, &lv_label_class)) {
        return lv_list_get_button_text(list, row);
    }
    std::string text = lv_label_get_text(row);
    size_t start = 0;
    while (start < text.size() && (static_cast<unsigned char>(text[start]) & 0x80) != 0) {
        ++start;
    }
    while (start < text.size() && text[start] == ' ') {
        ++start;
    }
    return text.substr(start);
}

// The texts of the rows of a list, in order.
std::vector<std::string> listTexts(lv_obj_t* list) {
    std::vector<std::string> texts;
    const uint32_t count = lv_obj_get_child_count(list);
    for (uint32_t i = 0; i < count; ++i) {
        texts.push_back(rowText(list, lv_obj_get_child(list, i)));
    }
    return texts;
}

// The width of the text of a row of a list, and the width that the row gives to the text. The
// text scrolls when it is wider than its place, thus a reader does not see all of it at once.
struct RowTextWidth {
    int32_t text = 0;
    int32_t place = 0;
};

RowTextWidth rowTextWidth(lv_obj_t* row) {
    lv_obj_update_layout(row);
    // The text of a button is in its label. A text row is a label (`Theme::createTextRow()`).
    lv_obj_t* label = nullptr;
    if (lv_obj_check_type(row, &lv_label_class)) {
        label = row;
    } else {
        for (uint32_t i = 0; i < lv_obj_get_child_count(row) && label == nullptr; ++i) {
            lv_obj_t* child = lv_obj_get_child(row, i);
            if (lv_obj_check_type(child, &lv_label_class)) {
                label = child;
            }
        }
    }
    if (label == nullptr) {
        return {0, 0};
    }
    // A label of one line, with the text and the font of the row, has the width of the text.
    lv_obj_t* measure = lv_label_create(row);
    lv_label_set_text(measure, lv_label_get_text(label));
    lv_label_set_long_mode(measure, LV_LABEL_LONG_MODE_CLIP);
    lv_obj_set_style_text_font(measure, lv_obj_get_style_text_font(label, LV_PART_MAIN), 0);
    lv_obj_set_style_text_letter_space(measure, lv_obj_get_style_text_letter_space(label, LV_PART_MAIN), 0);
    lv_obj_update_layout(measure);
    const int32_t text = lv_obj_get_width(measure);
    lv_obj_delete(measure);
    lv_obj_update_layout(row);
    // The row clips its text. The text is visible up to the end of the content of the row.
    lv_area_t label_area;
    lv_area_t content;
    lv_obj_get_coords(label, &label_area);
    lv_obj_get_content_coords(row, &content);
    const int32_t place = label == row ? content.x2 - content.x1 + 1
                                       : std::min(lv_obj_get_width(label), content.x2 - label_area.x1 + 1);
    return {text, place};
}

// True when the row of a list has the selection.
bool isSelected(lv_obj_t* row) {
    return lv_obj_has_state(row, LV_STATE_CHECKED);
}

// The Diagnostics screen with a record of each close and of each export. The tests give the facts
// of the device.
class DiagnosticsProbe {
public:
    ScreenDiagnostics screen;
    int closed = 0;
    int exported = 0;

    DiagnosticsProbe() {
        screen.init();
        screen.setCloseCallback([this]() { ++closed; });
        screen.setExportCallback([this]() { ++exported; });
        screen.show();
        ui_test::runFor(50);
    }

    // The list is the second child of the screen, below the title.
    lv_obj_t* list() const { return lv_obj_get_child(lv_screen_active(), 1); }

    std::vector<std::string> rows() const { return listTexts(list()); }

    lv_obj_t* row(uint32_t index) const { return lv_obj_get_child(list(), index); }

    uint32_t count() const { return lv_obj_get_child_count(list()); }
};

// The screen shows the facts that the reader gives: one row for each fact, then the row to go
// back. The diagnostics report writes the same facts.
void test_diagnostics_shows_the_facts_that_the_reader_gives(void) {
    DiagnosticsProbe probe;
    const std::vector<std::string> expected = {
        "Chip: ESP32-P4 2 cores",
        "CPU: 360 MHz",
        "Flash: 16 MB",
        "Internal RAM: 300/768 KB (largest 100)",
        "PSRAM: 30720/32768 KB (largest 1024)",
        "SD card: Mounted",
        "Battery: 77% (Charging), 3.85 V",
        "Battery power: -947 mW, current -123 mA",
        "WiFi: connected to net",
        "Clock: 2026-12-22 09:00 UTC",
        "Uptime: 123 s",
        "Audio: open (speaker, mics)",
        "IMU: Ready",
        "SoC: 42.5 C",
        "DMA heap: 180 KB free, 64 KB block",
        "LVGL: 114/128 KB (largest 6)",
        "ESP-IDF: v5.5.2",
        Strings::getInstance().get("common.back"),
    };
    TEST_ASSERT_EQUAL_size_t(expected.size(), probe.rows().size());
    for (size_t i = 0; i < expected.size() && i < probe.rows().size(); ++i) {
        TEST_ASSERT_EQUAL_STRING_MESSAGE(expected[i].c_str(), probe.rows()[i].c_str(), expected[i].c_str());
    }

    // A device without the optional parts says so in each row.
    DeviceFacts& d = ui_test::deviceFacts();
    d.has_psram = false;
    d.card_mounted = false;
    d.battery_charging = false;
    d.audio_open = false;
    d.imu_ready = false;
    d.soc_available = false;
    d.chip_name = "Unknown";
    d.cores = 1;
    probe.screen.refreshData();
    ui_test::runFor(50);
    std::vector<std::string> rows = probe.rows();
    TEST_ASSERT_EQUAL_size_t(expected.size(), rows.size());
    const char* const changed[] = {"Chip: Unknown 1 cores", "PSRAM: not available", "SD card: Not mounted",
                                   "Battery: 77%, 3.85 V", "Audio: opens on demand", "IMU: Not detected",
                                   "SoC: no value"};
    for (const char* text : changed) {
        bool found = false;
        for (const std::string& row : rows) {
            found = found || row == text;
        }
        std::string message = std::string("the list has no row \"") + text + "\"";
        TEST_ASSERT_TRUE_MESSAGE(found, message.c_str());
    }

    // Without a value from the monitor of the battery, the screen shows no voltage: the voltage
    // is an estimate then. It shows that the monitor gave no power. The report says both.
    d.battery_measured = false;
    d.battery_power_measured = false;
    probe.screen.refreshData();
    ui_test::runFor(50);
    rows = probe.rows();
    bool found = false;
    for (const std::string& row : rows) {
        found = found || row == "Battery: 77%";
    }
    TEST_ASSERT_TRUE_MESSAGE(found, "the list has no row \"Battery: 77%\"");
    TEST_ASSERT_EQUAL_STRING("Battery power: no value", rows[7].c_str());

    // A build of LVGL without a pool gives no value.
    d.ui_total_kb = 0;
    probe.screen.refreshData();
    ui_test::runFor(50);
    TEST_ASSERT_EQUAL_STRING("LVGL: no value", probe.rows()[15].c_str());

    // The screen reads the facts each time that it shows: a new value is in the list.
    d.cpu_mhz = 240;
    probe.screen.show();
    ui_test::runFor(50);
    rows = probe.rows();
    TEST_ASSERT_EQUAL_STRING("CPU: 240 MHz", rows[1].c_str());
    TEST_ASSERT_EQUAL_INT(0, probe.closed);
    TEST_ASSERT_EQUAL_INT(0, probe.exported);
}

// The row of the clock shows the time of the device in UTC, and the row of the Wi-Fi shows the
// state of the connection. The diagnostics report says more: whether a time server set the clock,
// and the addresses of the device.
void test_diagnostics_shows_the_clock_and_the_wifi(void) {
    DiagnosticsProbe probe;
    const uint32_t wifi_row = 8;
    const uint32_t clock_row = 9;
    TEST_ASSERT_EQUAL_STRING("WiFi: connected to net", probe.rows()[wifi_row].c_str());
    TEST_ASSERT_EQUAL_STRING("Clock: 2026-12-22 09:00 UTC", probe.rows()[clock_row].c_str());

    DeviceFacts& d = ui_test::deviceFacts();

    // The row shows the time in the same way when no time server set the clock in this session.
    d.clock_synced = false;
    probe.screen.refreshData();
    ui_test::runFor(50);
    TEST_ASSERT_EQUAL_STRING("Clock: 2026-12-22 09:00 UTC", probe.rows()[clock_row].c_str());

    // A time of another form gives no time.
    d.time_iso = "";
    probe.screen.refreshData();
    ui_test::runFor(50);
    TEST_ASSERT_EQUAL_STRING("Clock: no time", probe.rows()[clock_row].c_str());
    d.time_iso = "2026-12-22 09:00:00";
    probe.screen.refreshData();
    ui_test::runFor(50);
    TEST_ASSERT_EQUAL_STRING("Clock: no time", probe.rows()[clock_row].c_str());

    // Wi-Fi is off, on without a connection, and connected.
    d.wifi_enabled = false;
    d.wifi_connected = false;
    d.ssid = "";
    probe.screen.refreshData();
    ui_test::runFor(50);
    TEST_ASSERT_EQUAL_STRING("WiFi: off", probe.rows()[wifi_row].c_str());

    d.wifi_enabled = true;
    probe.screen.refreshData();
    ui_test::runFor(50);
    TEST_ASSERT_EQUAL_STRING("WiFi: on, not connected", probe.rows()[wifi_row].c_str());

    d.wifi_connected = true;
    probe.screen.refreshData();
    ui_test::runFor(50);
    TEST_ASSERT_EQUAL_STRING("WiFi: connected", probe.rows()[wifi_row].c_str());

    d.ssid = "library-5g";
    probe.screen.refreshData();
    ui_test::runFor(50);
    TEST_ASSERT_EQUAL_STRING("WiFi: connected to library-5g", probe.rows()[wifi_row].c_str());
}

// The keys move the selection through the rows. Enter on a row with a fact exports the report;
// Enter on the row to go back closes the screen. A touch on a row with a fact only moves the
// selection, and the list follows the selection at each scale of the interface.
void test_diagnostics_moves_the_selection_with_the_keys(void) {
    // The selection is on the first row when the screen opens. Enter exports the report.
    DiagnosticsProbe probe;
    const uint32_t count = probe.count();
    ui_test::shot("diagnostics-open");
    TEST_ASSERT_EQUAL_INT32(0, probe.screen.selectedIndex());
    TEST_ASSERT_TRUE(isSelected(probe.row(0)));
    probe.screen.selectCurrent();
    TEST_ASSERT_EQUAL_INT(1, probe.exported);
    TEST_ASSERT_EQUAL_INT(0, probe.closed);

    // Down moves to the next row. The row to go back is the last row.
    for (uint32_t i = 1; i < count; ++i) {
        probe.screen.moveSelection(1);
        TEST_ASSERT_EQUAL_INT32(static_cast<int32_t>(i), probe.screen.selectedIndex());
    }
    TEST_ASSERT_TRUE(isSelected(probe.row(count - 1)));
    TEST_ASSERT_FALSE(isSelected(probe.row(0)));
    probe.screen.selectCurrent();
    TEST_ASSERT_EQUAL_INT(1, probe.closed);
    TEST_ASSERT_EQUAL_INT(1, probe.exported);

    // The selection goes from the last row to the first row, and from the first row to the last.
    probe.screen.moveSelection(1);
    TEST_ASSERT_EQUAL_INT32(0, probe.screen.selectedIndex());
    probe.screen.moveSelection(-1);
    TEST_ASSERT_EQUAL_INT32(static_cast<int32_t>(count - 1), probe.screen.selectedIndex());

    // A touch on a row with a fact moves the selection there. It does not export a report.
    lv_obj_t* fact = probe.row(2);
    showRow(fact);
    int x = 0;
    int y = 0;
    ui_test::center(fact, x, y);
    ui_test::tap(x, y);
    TEST_ASSERT_EQUAL_INT32(2, probe.screen.selectedIndex());
    TEST_ASSERT_EQUAL_INT(1, probe.exported);

    // The facts change: the rows are new, and the selection stays on the same row.
    probe.screen.refreshData();
    ui_test::runFor(50);
    TEST_ASSERT_EQUAL_INT32(2, probe.screen.selectedIndex());
    TEST_ASSERT_TRUE(isSelected(probe.row(2)));

    // At each scale of the interface, the list follows the selection to the last row.
    static const int scales[] = {50, 75, 100, 125, 150};
    for (int scale : scales) {
        ui_test::begin();
        Theme::setUiScalePercent(scale);
        DiagnosticsProbe scaled;
        TEST_ASSERT_EQUAL_INT32(0, scaled.screen.selectedIndex());
        char open_name[48];
        std::snprintf(open_name, sizeof(open_name), "diagnostics-open-%d", scale);
        ui_test::shot(open_name);
        for (uint32_t i = 1; i < scaled.count(); ++i) {
            scaled.screen.moveSelection(1);
            ui_test::runFor(20);
            char message[96];
            std::snprintf(message, sizeof(message), "scale %d: the selected row %u is in view", scale, i);
            TEST_ASSERT_TRUE_MESSAGE(isVisibleInList(scaled.list(), scaled.row(i)), message);
        }
        char name[48];
        std::snprintf(name, sizeof(name), "diagnostics-last-%d", scale);
        ui_test::shot(name);
    }
}

// Each fact is on one line of its row. The text of a row fits at each scale of the interface:
// nothing scrolls, and nothing is cut.
void test_diagnostics_rows_fit_at_each_scale(void) {
    static const int scales[] = {50, 75, 100, 125, 150};
    for (int scale : scales) {
        ui_test::begin();
        Theme::setUiScalePercent(scale);
        DiagnosticsProbe probe;
        std::string report;
        for (uint32_t i = 0; i < probe.count(); ++i) {
            lv_obj_t* row = probe.row(i);
            const RowTextWidth width = rowTextWidth(row);
            if (width.text > width.place) {
                char message[160];
                std::snprintf(message, sizeof(message), "scale %d: the row \"%s\" has %ld px of %ld px\n", scale,
                              rowText(probe.list(), row).c_str(), static_cast<long>(width.text),
                              static_cast<long>(width.place));
                report += message;
            }
        }
        TEST_ASSERT_EMPTY_MESSAGE(report.c_str(), report.c_str());
    }
}

// "Back" is the last row of the list. A touch on it closes the screen, at each scale of the
// interface, and a touch on a row with a fact does nothing.
void test_diagnostics_back_closes_the_screen_with_a_touch(void) {
    static const int scales[] = {50, 75, 100, 125, 150};
    for (int scale : scales) {
        ui_test::begin();
        Theme::setUiScalePercent(scale);
        DiagnosticsProbe probe;
        lv_obj_t* list = probe.list();
        lv_obj_t* back = lv_obj_get_child(list, lv_obj_get_child_count(list) - 1);
        TEST_ASSERT_EQUAL_STRING(Strings::getInstance().get("common.back"), rowText(list, back).c_str());
        char message[96];
        std::snprintf(message, sizeof(message), "scale %d: the list is on the display", scale);
        TEST_ASSERT_TRUE_MESSAGE(isOnTheDisplay(list), message);

        // A row with a fact does not close the screen.
        lv_obj_t* row = lv_obj_get_child(list, 0);
        showRow(row);
        int x = 0;
        int y = 0;
        ui_test::center(row, x, y);
        ui_test::tap(x, y);
        TEST_ASSERT_EQUAL_INT(0, probe.closed);

        showRow(back);
        ui_test::center(back, x, y);
        ui_test::tap(x, y);
        std::snprintf(message, sizeof(message), "scale %d: a touch on \"Back\" goes back", scale);
        TEST_ASSERT_EQUAL_INT_MESSAGE(1, probe.closed, message);
        if (scale == 100) ui_test::shot("diagnostics");
    }
}

// ============================================================================
// Text rows
// ============================================================================

// Two lists at the same distance from the sides of the screen: the first has a row from
// `lv_list_add_button()`, the second the same row from `Theme::createTextRow()`, with the same icon
// and the same text. The button row has the color of the text of the theme, as the rows of the
// lists of Scribe set it: the default theme of LVGL gives its label another white.
struct BothRows {
    lv_obj_t* button_list = nullptr;
    lv_obj_t* text_list = nullptr;
    // The list of the text row is this number of pixels below the list of the button row.
    int32_t dy = 0;
    lv_obj_t* button = nullptr;
    lv_obj_t* label = nullptr;  // The label of the button.
    lv_obj_t* text = nullptr;   // The text row.
};

BothRows bothRows(const char* icon) {
    BothRows rows;
    rows.button_list = Theme::createList(lv_screen_active());
    lv_obj_set_pos(rows.button_list, 0, 0);
    lv_obj_set_size(rows.button_list, Theme::fitWidth(560, 40), LV_SIZE_CONTENT);
    rows.button = lv_list_add_button(rows.button_list, icon, "Text of the row");
    lv_obj_set_style_text_color(rows.button, Theme::getColors().text, LV_PART_MAIN);
    // The label is the last child of the button.
    rows.label = lv_obj_get_child(rows.button, lv_obj_get_child_count(rows.button) - 1);

    rows.text_list = Theme::createList(lv_screen_active());
    lv_obj_align_to(rows.text_list, rows.button_list, LV_ALIGN_OUT_BOTTOM_LEFT, 0, 12);
    lv_obj_set_size(rows.text_list, Theme::fitWidth(560, 40), LV_SIZE_CONTENT);
    rows.text = Theme::createTextRow(rows.text_list, icon, "Text of the row");

    lv_obj_update_layout(rows.text_list);
    lv_obj_update_layout(rows.button_list);
    rows.dy = lv_obj_get_y(rows.text_list) - lv_obj_get_y(rows.button_list);
    return rows;
}

// A color for the message of a test, for example "rgb(41,40,49)".
std::string rgb(lv_color_t color) {
    char text[40];
    std::snprintf(text, sizeof(text), "rgb(%u,%u,%u)", color.red, color.green, color.blue);
    return text;
}

// The area of the list of the button row on the screen. A finger on a row changes the area of the
// row, thus the test reads the area of the list before.
lv_area_t listArea(const BothRows& rows) {
    lv_area_t area;
    lv_obj_get_coords(rows.button_list, &area);
    return area;
}

// The pixels that differ between the image of the two lists, or "" when each pixel has the same
// color. `right` is the first column that can differ: after an icon, the text of a text row is one
// pixel more to the right, thus the columns from the text of a button row can differ. `INT32_MAX`
// compares each column. The function draws the screen.
std::string pixelDifferences(const BothRows& rows, const lv_area_t& area, int32_t right) {
    lv_area_t of_button = area;
    lv_area_t of_text = area;
    of_text.y1 += rows.dy;
    of_text.y2 += rows.dy;
    of_button.x2 = std::min(of_button.x2, right - 1);
    of_text.x2 = std::min(of_text.x2, right - 1);
    const std::vector<lv_color_t> button = ui_test::pixels(of_button);
    const std::vector<lv_color_t> text = ui_test::pixels(of_text);
    size_t count = 0;
    size_t first = 0;
    for (size_t i = 0; i < button.size(); ++i) {
        if (!lv_color_eq(button[i], text[i])) {
            if (count == 0) {
                first = i;
            }
            ++count;
        }
    }
    std::string description;
    if (count > 0) {
        const int32_t width = of_button.x2 - of_button.x1 + 1;
        char line[240];
        std::snprintf(line, sizeof(line),
                      "%u pixels differ. The first is at %d,%d in the list: %s with a button row and %s with a"
                      " text row",
                      static_cast<unsigned>(count), static_cast<int>(first % width),
                      static_cast<int>(first / width), rgb(button[first]).c_str(), rgb(text[first]).c_str());
        description = line;
    }
    return description;
}

// A text row looks like a row of a list from `lv_list_add_button()`: it has the same size, the
// same padding, the same colors, and the same line under the row. The image of a list with a text
// row has the pixels of the image of a list with a button row, at rest and under a finger. The
// display gives the padding. The test reads the rows on the display of the device and on the
// display of the simulator, with a dark theme and with a light theme, with an icon and without an
// icon.
void test_a_text_row_has_the_look_of_a_row_of_a_list(void) {
    struct DisplaySize {
        int width;
        int height;
        const char* name;
    };
    static const DisplaySize sizes[] = {
        {ui_test::kDeviceWidth, ui_test::kDeviceHeight, "the display of the device"},
        {ui_test::kSimulatorWidth, ui_test::kSimulatorHeight, "the display of the simulator"},
    };
    static const char* const themes[] = {"dracula", "scribe_light"};
    static const char* const icons[] = {nullptr, LV_SYMBOL_WIFI};
    for (const DisplaySize& size : sizes) {
        for (const char* theme : themes) {
            for (const char* icon : icons) {
                ui_test::begin(size.width, size.height, theme);
                const BothRows rows = bothRows(icon);
                char where[96];
                char line[320];
                std::snprintf(where, sizeof(where), "%s, theme %s, %s", size.name, theme,
                              icon ? "with an icon" : "without an icon");
                std::string report;
                const auto same = [&report, &where, &line](const char* what, int32_t of_button, int32_t of_text) {
                    if (of_button != of_text) {
                        std::snprintf(line, sizeof(line), "%s: the %s is %ld on a button row and %ld on a text row\n",
                                      where, what, static_cast<long>(of_button), static_cast<long>(of_text));
                        report += line;
                    }
                };
                same("height", lv_obj_get_height(rows.button), lv_obj_get_height(rows.text));
                same("width", lv_obj_get_width(rows.button), lv_obj_get_width(rows.text));
                same("x", lv_obj_get_x(rows.button), lv_obj_get_x(rows.text));
                same("padding on top", lv_obj_get_style_pad_top(rows.button, LV_PART_MAIN),
                     lv_obj_get_style_pad_top(rows.text, LV_PART_MAIN));
                same("padding at the bottom", lv_obj_get_style_pad_bottom(rows.button, LV_PART_MAIN),
                     lv_obj_get_style_pad_bottom(rows.text, LV_PART_MAIN));
                same("padding on the left", lv_obj_get_style_pad_left(rows.button, LV_PART_MAIN),
                     lv_obj_get_style_pad_left(rows.text, LV_PART_MAIN));
                same("padding on the right", lv_obj_get_style_pad_right(rows.button, LV_PART_MAIN),
                     lv_obj_get_style_pad_right(rows.text, LV_PART_MAIN));
                same("width of the line under the row", lv_obj_get_style_border_width(rows.button, LV_PART_MAIN),
                     lv_obj_get_style_border_width(rows.text, LV_PART_MAIN));
                same("side of the line under the row", lv_obj_get_style_border_side(rows.button, LV_PART_MAIN),
                     lv_obj_get_style_border_side(rows.text, LV_PART_MAIN));
                same("radius", lv_obj_get_style_radius(rows.button, LV_PART_MAIN),
                     lv_obj_get_style_radius(rows.text, LV_PART_MAIN));
                same("opacity of the background", lv_obj_get_style_bg_opa(rows.button, LV_PART_MAIN),
                     lv_obj_get_style_bg_opa(rows.text, LV_PART_MAIN));
                same("space between the lines",
                     lv_obj_get_style_text_line_space(rows.label, LV_PART_MAIN),
                     lv_obj_get_style_text_line_space(rows.text, LV_PART_MAIN));
                same("space between the letters",
                     lv_obj_get_style_text_letter_space(rows.label, LV_PART_MAIN),
                     lv_obj_get_style_text_letter_space(rows.text, LV_PART_MAIN));
                TEST_ASSERT_EMPTY_MESSAGE(report.c_str(), report.c_str());

                // The colors: the text has the color of the theme (the default theme of LVGL gives
                // another white to the label of a button row), the line under the row is the grey
                // of a row of a list, and the row with the selection has the color of the
                // selection and keeps the color of the text.
                TEST_ASSERT_TRUE_MESSAGE(lv_color_eq(Theme::getColors().text,
                                                     lv_obj_get_style_text_color(rows.text, LV_PART_MAIN)),
                                         "the text of a text row does not have the color of the text of the theme");
                TEST_ASSERT_EQUAL_STRING_MESSAGE(
                    rgb(lv_obj_get_style_border_color(rows.button, LV_PART_MAIN)).c_str(),
                    rgb(lv_obj_get_style_border_color(rows.text, LV_PART_MAIN)).c_str(),
                    "the line under a text row has not the color of the line under a button row");
                TEST_ASSERT_TRUE(lv_obj_get_style_border_width(rows.text, LV_PART_MAIN) > 0);
                // The row has the color of a card of the default theme of LVGL. The selection of the
                // theme `dracula` has the color of the background of the list: without the color of
                // the card, the row with the selection would look like the other rows.
                TEST_ASSERT_EQUAL_STRING_MESSAGE(
                    rgb(lv_obj_get_style_bg_color(rows.button, LV_PART_MAIN)).c_str(),
                    rgb(lv_obj_get_style_bg_color(rows.text, LV_PART_MAIN)).c_str(),
                    "a text row has not the color of the background of a button row");
                if (std::strcmp(theme, "dracula") == 0) {
                    TEST_ASSERT_FALSE(lv_color_eq(lv_obj_get_style_bg_color(rows.text, LV_PART_MAIN),
                                                  Theme::getColors().fg));
                }
                lv_obj_add_state(rows.text, LV_STATE_CHECKED);
                TEST_ASSERT_TRUE(lv_color_eq(Theme::getColors().selection,
                                             lv_obj_get_style_bg_color(rows.text, LV_PART_MAIN)));
                TEST_ASSERT_EQUAL(LV_OPA_COVER, lv_obj_get_style_bg_opa(rows.text, LV_PART_MAIN));
                TEST_ASSERT_TRUE(lv_color_eq(Theme::getColors().text,
                                             lv_obj_get_style_text_color(rows.text, LV_PART_MAIN)));

                // The image of the two lists without a selection and without a finger on the rows.
                // Without an icon, each pixel has the same color in the two images. With an icon,
                // the text of a text row is one pixel more to the right: the pixels left of the
                // text have the same color.
                lv_obj_remove_state(rows.text, LV_STATE_CHECKED);
                const lv_area_t area = listArea(rows);
                lv_area_t area_of_label;
                lv_obj_get_coords(rows.label, &area_of_label);
                const int32_t right = icon ? area_of_label.x1 : INT32_MAX;
                std::string difference = pixelDifferences(rows, area, right);
                std::snprintf(line, sizeof(line), "%s: %s\n", where, difference.c_str());
                TEST_ASSERT_EMPTY_MESSAGE(difference.c_str(), line);

                // A finger on the rows: the rows get darker and grow to the sides of the list, in
                // the same way. The pixel is in the padding of the text row.
                lv_area_t area_of_text;
                lv_obj_get_coords(rows.text, &area_of_text);
                const int32_t x = area_of_text.x1 + 2;
                const int32_t y = area_of_text.y1 + 2;
                const lv_color_t at_rest = ui_test::pixel(x, y);
                lv_obj_add_state(rows.button, LV_STATE_PRESSED);
                lv_obj_add_state(rows.text, LV_STATE_PRESSED);
                difference = pixelDifferences(rows, area, right);
                std::snprintf(line, sizeof(line), "%s, with a finger on the rows: %s\n", where, difference.c_str());
                TEST_ASSERT_EMPTY_MESSAGE(difference.c_str(), line);
                const lv_color_t pressed = ui_test::pixel(x, y);
                std::snprintf(line, sizeof(line),
                              "%s: a finger on a text row does not change the color of the row\n", where);
                TEST_ASSERT_FALSE_MESSAGE(lv_color_eq(at_rest, pressed), line);
                printf("  %s: the background of a text row is %s at rest and %s with a finger on it.\n", where,
                       rgb(at_rest).c_str(), rgb(pressed).c_str());
                lv_obj_clear_state(rows.button, LV_STATE_PRESSED);
                lv_obj_clear_state(rows.text, LV_STATE_PRESSED);
                printf("  %s: the padding of a row is %d px.\n", where,
                       static_cast<int>(lv_obj_get_style_pad_top(rows.text, LV_PART_MAIN)));
            }
        }
    }
}

// A text row costs less than half of a row from `lv_list_add_button()`. The rows of the Diagnostics
// screen stay in the pool of 128 KiB of the device after the first visit. The long mode of a label
// starts an animation before the layout gives the row its width. The animation costs 152 bytes a
// row for less than 50 ms, and the test waits for its end.
void test_a_text_row_costs_less_than_half_of_a_button_row(void) {
    constexpr int kRows = 17;
    const char* text = "Internal RAM: 300/768 KB (largest 100)";
    const auto cost = [kRows, text](bool text_rows) {
        ui_test::begin();
        lv_obj_t* list = Theme::createList(lv_screen_active());
        lv_obj_set_size(list, Theme::fitWidth(560, 40), LV_SIZE_CONTENT);
        ui_test::runFor(1);
        const size_t before = ui_test::pool().used;
        for (int i = 0; i < kRows; ++i) {
            if (text_rows) {
                Theme::createTextRow(list, LV_SYMBOL_WIFI, text);
            } else {
                lv_list_add_button(list, LV_SYMBOL_WIFI, text);
            }
        }
        ui_test::runFor(200);
        return ui_test::pool().used - before;
    };
    const size_t buttons = cost(false);
    const size_t texts = cost(true);
    char message[160];
    std::snprintf(message, sizeof(message), "17 rows of a button use %u bytes of the pool, 17 text rows use %u bytes",
                  static_cast<unsigned>(buttons), static_cast<unsigned>(texts));
    printf("  %s.\n", message);
    TEST_ASSERT_TRUE_MESSAGE(texts * 2 < buttons, message);
}

// The colors of a text row come from the theme. A row that exists when the theme changes has the
// colors of the new theme, and a new row has them too.
void test_the_text_rows_take_the_colors_of_the_theme(void) {
    ui_test::begin();
    lv_obj_t* list = Theme::createList(lv_screen_active());
    lv_obj_set_size(list, 400, LV_SIZE_CONTENT);
    lv_obj_t* row = Theme::createTextRow(list, nullptr, "Text");
    lv_obj_add_state(row, LV_STATE_CHECKED);
    const lv_color_t text_of_the_dark_theme = lv_obj_get_style_text_color(row, LV_PART_MAIN);
    const lv_color_t selection_of_the_dark_theme = lv_obj_get_style_bg_color(row, LV_PART_MAIN);

    Theme::applyTheme("scribe_light");
    lv_obj_t* new_row = Theme::createTextRow(list, nullptr, "Text");
    const Theme::Colors& light = Theme::getColors();
    TEST_ASSERT_TRUE(lv_color_eq(light.text, lv_obj_get_style_text_color(row, LV_PART_MAIN)));
    TEST_ASSERT_TRUE(lv_color_eq(light.selection, lv_obj_get_style_bg_color(row, LV_PART_MAIN)));
    TEST_ASSERT_TRUE(lv_color_eq(light.text, lv_obj_get_style_text_color(new_row, LV_PART_MAIN)));
    TEST_ASSERT_FALSE(lv_color_eq(text_of_the_dark_theme, light.text));
    TEST_ASSERT_FALSE(lv_color_eq(selection_of_the_dark_theme, light.selection));
}

// ============================================================================
// The memory of the screens
// ============================================================================

// The screens of the firmware live together: the app makes them once and keeps them. The pool
// of LVGL on the device is 128 KiB and does not grow. When it is full, the device stops. The
// test makes the four screens, opens the list, and gives the memory back.
void test_the_screens_together_leave_memory_in_the_pool(void) {
    const ui_test::Pool before = ui_test::pool();
    size_t settings_bytes = 0;
    size_t menu_bytes = 0;
    size_t first_run_bytes = 0;
    size_t diagnostics_bytes = 0;
    size_t picker_bytes = 0;
    {
        ScreenSettings settings_screen;
        settings_screen.init();
        settings_screen.setSettings(AppSettings());
        settings_screen.show();
        ui_test::runFor(50);
        settings_bytes = ui_test::pool().used - before.used;
        TEST_ASSERT_TRUE(settings_bytes < 24u * 1024u);

        ScreenMenu menu;
        menu.init();
        std::vector<MenuItem> items;
        for (const std::string& label : kMenuLabels) {
            items.push_back({label.c_str(), []() {}});
        }
        menu.setItems(items.data(), items.size());
        menu.show();
        ui_test::runFor(50);
        menu_bytes = ui_test::pool().used - before.used - settings_bytes;
        TEST_ASSERT_TRUE(menu_bytes < 16u * 1024u);

        ScreenFirstRun first_run;
        first_run.init();
        first_run.show();
        ui_test::runFor(50);
        first_run_bytes = ui_test::pool().used - before.used - settings_bytes - menu_bytes;
        TEST_ASSERT_TRUE(first_run_bytes < 8u * 1024u);

        // The Diagnostics screen has eighteen text rows in its list. Each row costs about 290
        // bytes of the pool on the host.
        ScreenDiagnostics diagnostics_screen;
        diagnostics_screen.init();
        diagnostics_screen.show();
        ui_test::runFor(50);
        diagnostics_bytes = ui_test::pool().used - before.used - settings_bytes - menu_bytes - first_run_bytes;
        char message[96];
        std::snprintf(message, sizeof(message), "the Diagnostics screen uses %u bytes",
                      static_cast<unsigned>(diagnostics_bytes));
        TEST_ASSERT_TRUE_MESSAGE(diagnostics_bytes < 8u * 1024u, message);

        // A list is open on the screen that is on top.
        settings_screen.show();
        settings_screen.openPicker("keyboard_layout");
        ui_test::runFor(50);
        picker_bytes =
            ui_test::pool().used - before.used - settings_bytes - menu_bytes - first_run_bytes - diagnostics_bytes;
        TEST_ASSERT_TRUE(picker_bytes < 4u * 1024u);
    }
    // The screens are gone. The display needs a screen before it refreshes again. The timers
    // and the animations of the deleted screens must not run: an assert stops the test here.
    lv_obj_t* blank = lv_obj_create(nullptr);
    lv_screen_load(blank);
    ui_test::runFor(50);
    const ui_test::Pool after = ui_test::pool();
    lv_obj_delete(blank);
    // Each object came back, with the screen of this test.
    TEST_ASSERT_TRUE(after.used <= before.used + 1024);
    printf("  Pool of LVGL: %u bytes free of %u. The Settings screen uses %u, the menu %u, the"
           " first-run screen %u, the Diagnostics screen %u, an open list %u. The four screens"
           " together use %u bytes.\n",
           static_cast<unsigned>(after.capacity - after.free),
           static_cast<unsigned>(after.capacity), static_cast<unsigned>(settings_bytes),
           static_cast<unsigned>(menu_bytes), static_cast<unsigned>(first_run_bytes),
           static_cast<unsigned>(diagnostics_bytes), static_cast<unsigned>(picker_bytes),
           static_cast<unsigned>(settings_bytes + menu_bytes + first_run_bytes + diagnostics_bytes +
                                 picker_bytes));
}

// ============================================================================
// The lists of the screens
// ============================================================================

// The lists in the tree of an object, in the order of the tree.
std::vector<lv_obj_t*> listsUnder(lv_obj_t* root) {
    std::vector<lv_obj_t*> lists;
    const std::function<void(lv_obj_t*)> walk = [&](lv_obj_t* obj) {
        if (lv_obj_check_type(obj, &lv_list_class)) {
            lists.push_back(obj);
        }
        for (uint32_t i = 0; i < lv_obj_get_child_count(obj); ++i) {
            walk(lv_obj_get_child(obj, i));
        }
    };
    walk(root);
    return lists;
}

// Six projects for the list of the Projects screen.
std::vector<ProjectListItem> sixProjects() {
    std::vector<ProjectListItem> projects;
    for (int i = 0; i < 6; ++i) {
        projects.push_back({"id" + std::to_string(i), "Notes of the winter " + std::to_string(i),
                            "2026-12-2" + std::to_string(i) + "T09:00:00Z"});
    }
    return projects;
}

// The lines of the sources of the interface that can make LVGL draw a temporary layer, as
// `<file from scribe_ui>:<line>: <what>`. A comment does not count.
//
// LVGL draws the children of an object in a temporary layer when the object clips them at its
// rounded corners (the default theme gives this clip to each `lv_list`), and when they have a
// scale, a rotation or a skew, a blend mode, a layer opacity, or a bitmap mask. The layer needs one
// block of the pool of `width * radius * 4` bytes at each redraw of the ends of the object. When
// the largest free block is smaller, LVGL gives no error and stops in an endless loop.
//
// The screens that need a service of the device are not in these tests, thus the test reads the
// sources. The theme is the one place that may make a list, and it removes the clip there.
std::vector<std::string> sourcesThatMakeALayer() {
    std::vector<std::string> offenders;
    const std::string root = std::string(SCRIBE_ROOT) + "/components/scribe_ui";
    static const char* const kThemeFile = "/theme/theme.cpp";
    static const char* const kMakesALayer[] = {
        "lv_list_create(", "clip_corner(", "transform_", "blend_mode(", "opa_layered(", "bitmap_mask_",
    };
    for (const auto& entry : std::filesystem::recursive_directory_iterator(root)) {
        const std::string path = entry.path().string();
        if (entry.path().extension() != ".cpp" || path.find("/theme/generated/") != std::string::npos) {
            continue;
        }
        const bool theme = path.rfind(kThemeFile) == path.size() - std::strlen(kThemeFile);
        std::ifstream input(path, std::ios::binary);
        std::string line;
        for (int number = 1; std::getline(input, line); ++number) {
            for (const char* what : kMakesALayer) {
                const size_t at = line.find(what);
                // Only the theme makes a list, and it removes the clip there with
                // `lv_obj_set_style_clip_corner(list, false, 0)`. The lists on the screen keep
                // their corners and do not clip: the next test reads the property.
                const bool list_or_clip = std::strcmp(what, "lv_list_create(") == 0 ||
                                          std::strcmp(what, "clip_corner(") == 0;
                // The width and the height of a transform change the area of an object only. LVGL
                // makes a layer for a scale, a rotation and a skew (`calculate_layer_type` in
                // lv_obj_style.c). The theme gives a width of a transform to a row under a finger.
                const char* property = at == std::string::npos ? "" : line.c_str() + at;
                const bool width_of_a_transform = std::strncmp(property, "transform_width(", 16) == 0;
                const bool allowed = theme && (list_or_clip || width_of_a_transform);
                if (at == std::string::npos || line.find("//") < at || allowed) {
                    continue;
                }
                offenders.push_back(path.substr(root.size() + 1) + ":" + std::to_string(number) + ": " + what);
            }
        }
    }
    return offenders;
}

// No source of the interface makes a temporary layer. See `sourcesThatMakeALayer()`.
void test_no_source_makes_a_temporary_layer(void) {
    const std::vector<std::string> offenders = sourcesThatMakeALayer();
    std::string lines;
    for (const std::string& offender : offenders) {
        lines += offender + "; ";
    }
    const std::string message = "these lines can make LVGL draw a temporary layer: " + lines;
    TEST_ASSERT_TRUE_MESSAGE(lines.empty(), message.c_str());
    // A list of the interface comes from the theme.
    const std::string theme = readFile("components/scribe_ui/theme/theme.cpp");
    TEST_ASSERT_TRUE_MESSAGE(theme.find("lv_list_create(parent)") != std::string::npos,
                             "Theme::createList() does not make a list");
}

// The lists keep their rounded corners and do not clip their children at the corners: LVGL takes
// no temporary layer when it draws them. Each row stays `radius` pixels or more from the sides
// of the list, thus no pixel of a row was in a corner of the clip.
//
// The image changes a little where the clip was. The pixels differ by one step of the 565 format
// at the four corners of the border (before, the clip cut the arc of the border a second time)
// and in the text of a row that the bottom edge of the list cuts.
void test_the_lists_do_not_clip_at_the_corners(void) {
    size_t found = 0;
    const auto check = [&found](const char* screen) {
        for (lv_obj_t* list : listsUnder(lv_screen_active())) {
            ++found;
            const int32_t radius = lv_obj_get_style_radius(list, LV_PART_MAIN);
            std::string message = std::string(screen) + ": the list clips its children at the corners";
            TEST_ASSERT_FALSE_MESSAGE(lv_obj_get_style_clip_corner(list, LV_PART_MAIN), message.c_str());
            message = std::string(screen) + ": the list lost its rounded corners";
            TEST_ASSERT_TRUE_MESSAGE(radius > 0 && radius != LV_RADIUS_CIRCLE, message.c_str());
            lv_area_t outer;
            lv_obj_get_coords(list, &outer);
            for (uint32_t i = 0; i < lv_obj_get_child_count(list); ++i) {
                lv_obj_t* row = lv_obj_get_child(list, i);
                lv_area_t inner;
                lv_obj_get_coords(row, &inner);
                if (lv_obj_has_flag(row, LV_OBJ_FLAG_HIDDEN) || inner.x2 < inner.x1) {
                    continue;
                }
                message = std::string(screen) + ": a row of the list reaches the corner of a clip. It" +
                          " is " + std::to_string(inner.x1 - outer.x1) + " px from the left side and " +
                          std::to_string(outer.x2 - inner.x2) + " px from the right side. The radius is " +
                          std::to_string(radius) + " px";
                TEST_ASSERT_TRUE_MESSAGE(inner.x1 - outer.x1 >= radius && outer.x2 - inner.x2 >= radius,
                                         message.c_str());
            }
            const size_t buffer = static_cast<size_t>(lv_obj_get_width(list)) * radius * 4u;
            printf("  %s: the list is %d px wide with a radius of %d px. A clip at the corners asks"
                   " a temporary buffer of %u bytes.\n",
                   screen, lv_obj_get_width(list), radius, static_cast<unsigned>(buffer));
        }
    };
    {
        MenuProbe probe(kMenuLabels);
        check("menu");
    }
    {
        ScreenProjects screen;
        screen.init();
        screen.setProjects(sixProjects());
        screen.show();
        ui_test::runFor(50);
        check("projects");
    }
    {
        ScreenExport screen;
        screen.init();
        screen.show();
        ui_test::runFor(50);
        check("export");
    }
    {
        SettingsProbe probe;
        check("settings");
    }
    {
        ScreenAdvanced screen;
        screen.init();
        screen.show();
        ui_test::runFor(50);
        check("advanced settings");
    }
    {
        DiagnosticsProbe probe;
        check("diagnostics");
    }
    // The Wi-Fi screen and the Storage screen have a list too. They need a service of the device.
    TEST_ASSERT_EQUAL_size_t(6, found);
}

// All the screens that the tests compile, with the memory that each one takes from the pool.
//
// The app makes most of its screens at boot and keeps them for the life of the firmware. It
// makes the Help screen and the prompt of the AI at the first use. The pool of LVGL on the device
// is 128 KiB and does not grow. When it is full, the device stops.
//
// The pointers of this host have 64 bits, thus the screens together need more than the pool of
// the device: the test makes them in three groups, and each group stays in the pool. The sum of
// the groups is more than the device needs. It is less than what the app has: the Wi-Fi, backup,
// storage, Bluetooth, AI and Magic Bar screens need the services of the device and are not in the
// tests. The row "LVGL" of the Diagnostics screen shows the real number on the device.
//
// `tearDown` fails the test when a draw asks LVGL for a temporary layer.
void test_all_the_screens_together_leave_memory_in_the_pool(void) {
    const ui_test::Pool before = ui_test::pool();
    struct Row {
        const char* name;
        size_t limit;
        size_t bytes;
    };
    std::vector<Row> rows;
    size_t last = before.used;
    const auto measure = [&rows, &last](const char* name, size_t limit) {
        const size_t now = ui_test::pool().used;
        rows.push_back({name, limit, now - last});
        last = now;
    };
    // The screens of a group are gone. The display needs a screen before it refreshes again. The
    // timers and the animations of the deleted screens must not run: an assert stops the test.
    const auto groupIsGone = [&before, &last](const char* group) {
        lv_obj_t* blank = lv_obj_create(nullptr);
        lv_screen_load(blank);
        ui_test::runFor(50);
        const size_t used = ui_test::pool().used;
        lv_obj_delete(blank);
        // Each object came back, with the screen of this test.
        std::string message = std::string("after ") + group + " the pool still holds " +
                              std::to_string(used - before.used) + " bytes more than at the start";
        TEST_ASSERT_TRUE_MESSAGE(used <= before.used + 1024, message.c_str());
        last = ui_test::pool().used;
    };

    EditorCore editor;
    std::string manuscript;
    for (int i = 0; i < 80; ++i) {
        manuscript += "The rain stopped before the first light, and the road was a mirror of the sky.\n\n";
    }
    editor.load(manuscript);

    // Group 1: the editor and the screens of a project.
    {
        ScreenEditor editor_screen;
        editor_screen.init();
        editor_screen.setEditorCore(&editor);
        editor_screen.setEditorFont(Theme::getEditorFont("montserrat", 16));
        editor_screen.setEditorMargin(Theme::scalePx(40));
        editor_screen.setHUDProjectName("Notes of the winter");
        editor_screen.setHUDWordCounts(320, 5120);
        editor_screen.setHUDBattery(77, true);
        editor_screen.setHUDSaveState("Saved");
        editor_screen.showHUD(true);
        editor_screen.show();
        editor_screen.update();
        ui_test::runFor(50);
        measure("the editor with the HUD", 12u * 1024u);

        ScreenMenu menu;
        menu.init();
        std::vector<MenuItem> items;
        for (const std::string& label : kMenuLabels) {
            items.push_back({label.c_str(), []() {}});
        }
        menu.setItems(items.data(), items.size());
        menu.show();
        ui_test::runFor(50);
        measure("the menu", 16u * 1024u);

        ScreenProjects projects;
        projects.init();
        projects.setProjects(sixProjects());
        projects.show();
        ui_test::runFor(50);
        measure("the projects", 12u * 1024u);

        ScreenNewProject new_project;
        new_project.init();
        new_project.show();
        ui_test::runFor(50);
        measure("the form of a new project", 8u * 1024u);

        ScreenExport export_screen;
        export_screen.init();
        export_screen.show();
        ui_test::runFor(50);
        measure("the export screen", 8u * 1024u);
    }
    groupIsGone("group 1");

    // Group 2: the settings and the screens that the app shows on its own.
    {
        ScreenSettings settings;
        settings.init();
        settings.setSettings(AppSettings());
        settings.show();
        ui_test::runFor(50);
        measure("the settings", 24u * 1024u);

        ScreenRecovery recovery;
        recovery.init();
        const std::string* recovered = &manuscript;
        recovery.show("Notes of the winter", "The text that the card has.", recovered, true);
        ui_test::runFor(50);
        measure("the recovery screen", 8u * 1024u);

        ScreenFirstRun first_run;
        first_run.init();
        first_run.show();
        ui_test::runFor(50);
        measure("the first-run screen", 8u * 1024u);

        // The bar of find and replace is on the editor. The app hides it after a search.
        ScreenFind find_bar;
        find_bar.init();
        find_bar.setQuery("rain");
        find_bar.show();
        find_bar.showMatch(1, 80);
        ui_test::runFor(50);
        measure("the find bar", 6u * 1024u);
        find_bar.hide();
        ui_test::runFor(50);

        // The Diagnostics screen has eighteen text rows in its list. Each row costs about 290
        // bytes of the pool on the host.
        ScreenDiagnostics diagnostics;
        diagnostics.init();
        diagnostics.show();
        ui_test::runFor(50);
        measure("the Diagnostics screen", 8u * 1024u);
    }
    groupIsGone("group 2");

    // Group 3: the screens that the user opens rarely.
    {
        ScreenAdvanced advanced;
        advanced.init();
        advanced.show();
        ui_test::runFor(50);
        measure("the advanced settings", 12u * 1024u);

        ScreenUsbStorage usb_storage;
        usb_storage.init();
        usb_storage.show();
        usb_storage.setConnected(true);
        ui_test::runFor(50);
        measure("the USB storage screen", 4u * 1024u);

        DialogPowerOff power_off;
        power_off.init();
        power_off.show();
        ui_test::runFor(50);
        measure("the dialog of power off", 4u * 1024u);

        // The app has three dialogs with two answers. They make their parts at the first
        // question. One was open and is closed again: its parts stay.
        ConfirmDialog question;
        question.show("Archive this project?", "Cancel", "Archive", []() {});
        ui_test::runFor(50);
        measure("a question with two answers", 6u * 1024u);
        question.hide();
        ui_test::runFor(50);
        ConfirmDialog idle_question;
        ConfirmDialog other_idle_question;
        (void)idle_question;
        (void)other_idle_question;
        measure("the two other questions", 2u * 1024u);

        ScreenHelp help;
        help.init();
        help.show();
        ui_test::runFor(50);
        measure("the help", 8u * 1024u);

        ScreenAIPrompt ai_prompt;
        ai_prompt.init();
        ai_prompt.setScopeLabel("Paragraph");
        ai_prompt.show();
        ui_test::runFor(50);
        measure("the prompt of the AI", 6u * 1024u);

        // A message of the app is an object with a label on the top layer.
        lv_obj_t* message = lv_obj_create(lv_layer_top());
        lv_obj_set_size(message, LV_HOR_RES - Theme::scalePx(60), Theme::scalePx(50));
        lv_obj_add_flag(message, LV_OBJ_FLAG_HIDDEN);
        lv_obj_t* message_label = lv_label_create(message);
        lv_label_set_text(message_label, "Saved");
        ui_test::runFor(50);
        measure("a message", 2u * 1024u);
        lv_obj_delete(message);
    }
    groupIsGone("group 3");

    // The peak is the sum of the rows: no screen of a group was deleted before the last one.
    size_t total = 0;
    size_t largest = 0;
    const char* largest_name = "";
    std::string line = "  The screens together use ";
    for (const Row& row : rows) {
        total += row.bytes;
        if (row.bytes > largest) {
            largest = row.bytes;
            largest_name = row.name;
        }
        line += std::string(row.name) + " " + std::to_string(row.bytes) + ", ";
        // A new screen needs an object, a label, and a style for each row. A dialog has three
        // objects and two buttons.
        std::string message = std::string(row.name) + " uses " + std::to_string(row.bytes) +
                              " bytes of the pool of LVGL";
        TEST_ASSERT_TRUE_MESSAGE(row.bytes < row.limit, message.c_str());
    }
    line += "bytes.";
    printf("%s\n", line.c_str());
    // Even with the 64-bit pointers of this host, the screens together leave room in the pool of
    // the device for the screens that need its services, a message, and a dialog.
    char message[160];
    std::snprintf(message, sizeof(message),
                  "the screens that the tests compile use %u bytes together; the pool has %u bytes",
                  static_cast<unsigned>(total), static_cast<unsigned>(before.capacity));
    TEST_ASSERT_TRUE_MESSAGE(total + 16u * 1024u <= before.capacity, message);
    // One screen alone must not take a quarter of the pool.
    TEST_ASSERT_TRUE_MESSAGE(largest < 24u * 1024u, largest_name);
}

// The screens draw with the fonts of the device. The image of each screen goes to
// SCRIBE_UI_SHOTS when the variable has the path of a folder.
void test_the_screens_draw(void) {
    {
        SettingsProbe probe;
        probe.screen.openPicker("keyboard_layout");
        ui_test::shot("settings-keyboard-layout");
    }
    {
        MenuProbe probe(kMenuLabels);
        ui_test::shot("menu");
    }
    {
        FirstRunProbe probe;
        ui_test::shot("first-run");
    }
    // The screens with a list, and the lists that scroll: the selection is on the last row, the
    // first rows are above the list, and the last row is at the bottom.
    {
        ScreenProjects screen;
        screen.init();
        screen.setProjects(sixProjects());
        screen.show();
        ui_test::shot("projects");
    }
    {
        ScreenExport screen;
        screen.init();
        screen.show();
        ui_test::shot("export");
    }
    {
        ScreenAdvanced screen;
        screen.init();
        screen.show();
        ui_test::shot("advanced");
    }
    {
        SettingsProbe probe;
        probe.screen.selectRow("back");
        ui_test::runFor(50);
        ui_test::shot("settings-back");
    }
    {
        DiagnosticsProbe probe;
        for (uint32_t i = 1; i < probe.count(); ++i) {
            probe.screen.moveSelection(1);
        }
        ui_test::runFor(50);
        ui_test::shot("diagnostics-end");
    }
    // At the larger scales the list of the Diagnostics screen is wider.
    Theme::setUiScalePercent(100);
    {
        DiagnosticsProbe probe;
        ui_test::shot("diagnostics-100");
        for (uint32_t i = 1; i < probe.count(); ++i) {
            probe.screen.moveSelection(1);
        }
        ui_test::runFor(50);
        ui_test::shot("diagnostics-end-100");
    }
    // The largest scale of the interface on the device: the fonts stop at 100 percent there.
    Theme::setUiScalePercent(150);
    {
        FirstRunProbe probe;
        ui_test::shot("first-run-150");
    }
    {
        SettingsProbe probe;
        probe.screen.openPicker("keyboard_layout");
        ui_test::shot("settings-keyboard-layout-150");
    }
    ui_test::begin(ui_test::kSimulatorWidth, ui_test::kSimulatorHeight);
    {
        MenuProbe probe(kMenuLabels);
        ui_test::shot("menu-small");
    }
    {
        FirstRunProbe probe;
        ui_test::shot("first-run-small");
    }
    {
        SettingsProbe probe;
        probe.screen.openPicker("keyboard_layout");
        ui_test::shot("settings-keyboard-layout-small");
    }
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_lv_conf_agrees_with_the_configuration_of_the_device);
    RUN_TEST(test_settings_has_the_keyboard_layout_row);
    RUN_TEST(test_settings_layout_row_steps_with_left_and_right);
    RUN_TEST(test_settings_enter_opens_the_list_of_the_layouts);
    RUN_TEST(test_settings_the_list_accepts_a_layout);
    RUN_TEST(test_settings_the_list_starts_at_the_current_layout_and_wraps);
    RUN_TEST(test_settings_a_layout_without_a_number_shows_us);
    RUN_TEST(test_settings_left_and_right_move_in_the_list);
    RUN_TEST(test_settings_escape_puts_the_list_away);
    RUN_TEST(test_settings_open_without_a_list_selects_the_row);
    RUN_TEST(test_settings_a_touch_on_a_free_row_puts_the_list_away);
    RUN_TEST(test_settings_the_list_is_in_its_box_on_the_display);
    RUN_TEST(test_settings_the_list_shows_each_layout_at_each_selection);
    RUN_TEST(test_settings_the_list_of_three_options_has_five_rows);
    RUN_TEST(test_settings_the_list_of_the_font_sizes_opens_on_the_first_open);
    RUN_TEST(test_settings_the_list_of_the_font_sizes_opens_on_the_nearest_size);
    RUN_TEST(test_the_font_size_steps_through_the_sizes_of_the_fonts);
    RUN_TEST(test_settings_a_touch_on_an_option_accepts_it);
    RUN_TEST(test_settings_a_drag_in_the_list_accepts_the_option_in_the_middle);
    RUN_TEST(test_settings_a_refused_touch_does_not_click);
    RUN_TEST(test_menu_starts_at_the_first_item_and_runs_it);
    RUN_TEST(test_menu_selection_wraps);
    RUN_TEST(test_menu_has_keyboard_layout_next_to_settings);
    RUN_TEST(test_menu_keeps_the_selection_in_view_on_a_small_display);
    RUN_TEST(test_first_run_shows_the_tip_the_layout_and_the_way_to_continue);
    RUN_TEST(test_first_run_left_and_right_step_through_the_layouts);
    RUN_TEST(test_first_run_the_arrows_change_the_layout);
    RUN_TEST(test_first_run_a_long_press_on_an_arrow_stays_on_the_screen);
    RUN_TEST(test_first_run_the_row_works_without_the_app);
    RUN_TEST(test_first_run_the_row_is_reachable_on_a_small_display);
    RUN_TEST(test_first_run_the_tip_is_above_the_row_on_the_device);
    RUN_TEST(test_advanced_back_goes_back_with_the_keys_and_with_a_touch);
    RUN_TEST(test_advanced_back_is_reachable_at_each_ui_scale);
    RUN_TEST(test_diagnostics_shows_the_facts_that_the_reader_gives);
    RUN_TEST(test_diagnostics_shows_the_clock_and_the_wifi);
    RUN_TEST(test_diagnostics_moves_the_selection_with_the_keys);
    RUN_TEST(test_diagnostics_rows_fit_at_each_scale);
    RUN_TEST(test_diagnostics_back_closes_the_screen_with_a_touch);
    RUN_TEST(test_a_text_row_has_the_look_of_a_row_of_a_list);
    RUN_TEST(test_a_text_row_costs_less_than_half_of_a_button_row);
    RUN_TEST(test_the_text_rows_take_the_colors_of_the_theme);
    RUN_TEST(test_first_run_fits_at_each_ui_scale);
    RUN_TEST(test_the_list_and_the_menu_fit_at_each_ui_scale);
    RUN_TEST(test_each_string_key_of_the_sources_is_in_en_json);
    RUN_TEST(test_en_json_has_no_key_twice);
    RUN_TEST(test_each_string_of_en_json_has_a_reader);
    RUN_TEST(test_the_labels_of_the_tables_are_in_en_json);
    RUN_TEST(test_each_character_of_the_strings_has_a_glyph_in_each_font);
    RUN_TEST(test_the_screens_together_leave_memory_in_the_pool);
    RUN_TEST(test_no_source_makes_a_temporary_layer);
    RUN_TEST(test_the_lists_do_not_clip_at_the_corners);
    RUN_TEST(test_all_the_screens_together_leave_memory_in_the_pool);
    RUN_TEST(test_the_screens_draw);
    return UNITY_END();
}
