// Unit tests for KeybindingDispatcher
// Tests cover text input, modifiers, global shortcuts, editor shortcuts, and the clipboard.

#include <unity.h>
#include "key_event.h"
#include "keybinding.h"
#include <string>
#include <vector>

void setUp(void) {}
void tearDown(void) {}

namespace {

using K = KeyEvent::Key;

// Records the names of the actions that the dispatcher starts
class Recorder {
public:
    KeybindingDispatcher dispatcher;
    std::vector<std::string> actions;
    std::string inserted;

    Recorder() {
        auto action = [this](const char* name) {
            return [this, name]() { actions.push_back(name); };
        };
        dispatcher.setMenuCallback(action("menu"));
        dispatcher.setHUDCallback(action("hud"));
        dispatcher.setNewProjectCallback(action("new_project"));
        dispatcher.setSwitchProjectCallback(action("switch_project"));
        dispatcher.setExportCallback(action("export"));
        dispatcher.setSettingsCallback(action("settings"));
        dispatcher.setPowerOffCallback(action("power_off"));
        dispatcher.setFindCallback(action("find"));
        dispatcher.setSaveCallback(action("save"));
        dispatcher.setMoveLeftCallback([this](int) { actions.push_back("left"); });
        dispatcher.setMoveRightCallback([this](int) { actions.push_back("right"); });
        dispatcher.setMoveUpCallback([this](int) { actions.push_back("up"); });
        dispatcher.setMoveDownCallback([this](int) { actions.push_back("down"); });
        dispatcher.setSelectLeftCallback([this](int) { actions.push_back("select_left"); });
        dispatcher.setSelectRightCallback([this](int) { actions.push_back("select_right"); });
        dispatcher.setSelectUpCallback([this](int) { actions.push_back("select_up"); });
        dispatcher.setSelectDownCallback([this](int) { actions.push_back("select_down"); });
        dispatcher.setMoveWordLeftCallback(action("word_left"));
        dispatcher.setMoveWordRightCallback(action("word_right"));
        dispatcher.setSelectWordLeftCallback(action("select_word_left"));
        dispatcher.setSelectWordRightCallback(action("select_word_right"));
        dispatcher.setMoveHomeCallback(action("home"));
        dispatcher.setMoveEndCallback(action("end"));
        dispatcher.setMovePageUpCallback(action("page_up"));
        dispatcher.setMovePageDownCallback(action("page_down"));
        dispatcher.setSelectPageUpCallback(action("select_page_up"));
        dispatcher.setSelectPageDownCallback(action("select_page_down"));
        dispatcher.setMoveDocStartCallback(action("doc_start"));
        dispatcher.setMoveDocEndCallback(action("doc_end"));
        dispatcher.setDeleteCharCallback([this](int) { actions.push_back("delete_char"); });
        dispatcher.setDeleteWordCallback([this](int) { actions.push_back("delete_word"); });
        dispatcher.setUndoCallback(action("undo"));
        dispatcher.setRedoCallback(action("redo"));
        dispatcher.setSelectAllCallback(action("select_all"));
        dispatcher.setToggleModeCallback(action("toggle_mode"));
        dispatcher.setAIMagicCallback(action("ai"));
        dispatcher.setCopyCallback(action("copy"));
        dispatcher.setCutCallback(action("cut"));
        dispatcher.setPasteCallback(action("paste"));
        dispatcher.setInsertTextCallback([this](const std::string& text) { inserted += text; });
    }

    // A key press
    static KeyEvent press(K key, bool ctrl = false, bool shift = false, bool alt = false,
                          bool meta = false, const char* text = "") {
        KeyEvent event;
        event.key = key;
        event.pressed = true;
        event.ctrl = ctrl;
        event.shift = shift;
        event.alt = alt;
        event.meta = meta;
        size_t i = 0;
        for (; text && text[i] && i < 4; i++) {
            event.text[i] = text[i];
        }
        event.text[i] = 0;
        return event;
    }

    // The recorded actions, one action after the other
    std::string sequence() const {
        std::string result;
        for (const std::string& action : actions) {
            if (!result.empty()) result += ' ';
            result += action;
        }
        return result;
    }
};

}  // namespace

void test_text_input(void) {
    Recorder r;
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::A, false, false, false, false, "a")));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::A, false, true, false, false, "A")));
    // A UTF-8 character
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::E, false, false, false, false, "\xC3\xA9")));
    TEST_ASSERT_EQUAL_STRING("aA\xC3\xA9", r.inserted.c_str());
    TEST_ASSERT_EQUAL_STRING("", r.sequence().c_str());

    // Enter and Tab
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::ENTER)));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::TAB)));
    TEST_ASSERT_EQUAL_STRING("aA\xC3\xA9\n    ", r.inserted.c_str());
}

void test_modifier_keys_do_not_type(void) {
    Recorder r;
    // Ctrl, Meta, and Alt turn a key into a shortcut. A key that is no shortcut does nothing.
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::B, true, false, false, false, "b")));
    // The keyboard gives no text to a key with the left Alt key
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::B, false, false, true)));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::B, false, false, false, true, "b")));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::ENTER, true)));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::TAB, false, false, false, true)));
    TEST_ASSERT_EQUAL_STRING("", r.inserted.c_str());
    TEST_ASSERT_EQUAL_STRING("", r.sequence().c_str());
}

void test_altgr_types_text(void) {
    Recorder r;
    // The right Alt key (AltGr) gives a character of the layout. The dispatcher types it.
    KeyEvent event = Recorder::press(K::E, false, false, true, false, "\xE2\x82\xAC");
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(event));
    TEST_ASSERT_EQUAL_STRING("\xE2\x82\xAC", r.inserted.c_str());
    TEST_ASSERT_EQUAL_STRING("", r.sequence().c_str());

    // AltGr and a letter that is also a shortcut: the key types text
    r.inserted.clear();
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::N, false, false, true, false, "n")));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::F, false, false, true, false, "{")));
    TEST_ASSERT_EQUAL_STRING("n{", r.inserted.c_str());
    TEST_ASSERT_EQUAL_STRING("", r.sequence().c_str());

    // The left Alt key with text in the event (not possible from the keyboard) is also text
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::Q, false, false, true, false, "@")));
    TEST_ASSERT_EQUAL_STRING("n{@", r.inserted.c_str());
}

void test_release_is_not_handled(void) {
    Recorder r;
    KeyEvent event = Recorder::press(K::A, false, false, false, false, "a");
    event.pressed = false;
    TEST_ASSERT_FALSE(r.dispatcher.processEvent(event));
    TEST_ASSERT_EQUAL_STRING("", r.inserted.c_str());
}

void test_global_shortcuts(void) {
    Recorder r;
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::ESC)));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::F1)));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::N, true)));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::O, true)));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::E, true)));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::COMMA, true)));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::Q, true)));
    TEST_ASSERT_EQUAL_STRING("menu hud new_project switch_project export settings power_off",
                             r.sequence().c_str());
    TEST_ASSERT_EQUAL_STRING("", r.inserted.c_str());
}

void test_global_shortcuts_need_ctrl_only(void) {
    Recorder r;
    // Ctrl+Alt+N and Ctrl+Meta+N are not the New project shortcut
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::N, true, false, true)));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::N, true, false, false, true)));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::Q, true, false, true)));
    TEST_ASSERT_EQUAL_STRING("", r.sequence().c_str());

    // Ctrl+Shift+N is still the shortcut
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::N, true, true)));
    TEST_ASSERT_EQUAL_STRING("new_project", r.sequence().c_str());
}

void test_editor_shortcuts(void) {
    Recorder r;
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::LEFT)));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::RIGHT)));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::UP)));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::DOWN)));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::LEFT, false, true)));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::RIGHT, false, true)));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::UP, false, true)));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::DOWN, false, true)));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::LEFT, true)));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::RIGHT, true)));
    TEST_ASSERT_EQUAL_STRING("left right up down select_left select_right select_up select_down "
                             "word_left word_right",
                             r.sequence().c_str());
}

void test_editor_shortcuts_two(void) {
    Recorder r;
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::HOME)));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::END)));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::HOME, true)));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::END, true)));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::PAGE_UP)));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::PAGE_DOWN)));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::BACKSPACE)));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::BACKSPACE, true)));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::DELETE)));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::DELETE, true)));
    TEST_ASSERT_EQUAL_STRING("home end doc_start doc_end page_up page_down delete_char delete_word "
                             "delete_char delete_word",
                             r.sequence().c_str());
}

// Shift+Page Up and Shift+Page Down extend the selection by a page. Ctrl+Shift+Page Up does the
// same: Ctrl has no meaning for the page keys. Without a callback for the selection, the key
// moves the cursor by a page.
void test_editor_shift_page_keys_extend_the_selection(void) {
    Recorder r;
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::PAGE_UP, false, true)));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::PAGE_DOWN, false, true)));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::PAGE_UP, true, true)));
    TEST_ASSERT_EQUAL_STRING("select_page_up select_page_down select_page_up", r.sequence().c_str());

    KeybindingDispatcher plain;
    std::string plain_actions;
    plain.setMovePageUpCallback([&plain_actions] { plain_actions += "page_up "; });
    plain.setMovePageDownCallback([&plain_actions] { plain_actions += "page_down "; });
    TEST_ASSERT_TRUE(plain.processEvent(Recorder::press(K::PAGE_UP, false, true)));
    TEST_ASSERT_TRUE(plain.processEvent(Recorder::press(K::PAGE_DOWN, false, true)));
    TEST_ASSERT_EQUAL_STRING("page_up page_down ", plain_actions.c_str());
}

// Ctrl+Shift+Left and Ctrl+Shift+Right select the text word by word (issue #29). A held key
// repeats: each repeat selects one more word. Without a callback for the word, the key
// selects one character: Ctrl has no meaning then.
void test_ctrl_shift_arrows_select_word_by_word(void) {
    Recorder r;
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::LEFT, true, true)));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::RIGHT, true, true)));
    KeyEvent held = Recorder::press(K::LEFT, true, true);
    held.repeat = true;
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(held));
    TEST_ASSERT_EQUAL_STRING("select_word_left select_word_right select_word_left",
                             r.sequence().c_str());

    KeybindingDispatcher plain;
    std::string plain_actions;
    plain.setSelectLeftCallback([&plain_actions](int) { plain_actions += "select_left "; });
    plain.setSelectRightCallback([&plain_actions](int) { plain_actions += "select_right "; });
    plain.setMoveWordLeftCallback([&plain_actions] { plain_actions += "word_left "; });
    TEST_ASSERT_TRUE(plain.processEvent(Recorder::press(K::LEFT, true, true)));
    TEST_ASSERT_TRUE(plain.processEvent(Recorder::press(K::RIGHT, true, true)));
    TEST_ASSERT_EQUAL_STRING("select_left select_right ", plain_actions.c_str());
}

void test_editing_shortcuts(void) {
    Recorder r;
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::Z, true)));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::Y, true)));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::F, true)));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::S, true)));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::A, true)));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::M, true)));
    TEST_ASSERT_EQUAL_STRING("undo redo find save select_all toggle_mode", r.sequence().c_str());
    TEST_ASSERT_EQUAL_STRING("", r.inserted.c_str());
}

void test_undo_redo_variants(void) {
    Recorder r;
    // Ctrl+Shift+Z is redo
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::Z, true, true)));
    // Ctrl+Shift+Y is also redo on some systems. The dispatcher makes it redo.
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::Y, true, true)));
    TEST_ASSERT_EQUAL_STRING("redo redo", r.sequence().c_str());

    // Alt+Z and Meta+Z are not undo
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::Z, false, false, true)));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::Z, false, false, false, true)));
    TEST_ASSERT_EQUAL_STRING("redo redo", r.sequence().c_str());
}

void test_clipboard_shortcuts(void) {
    Recorder r;
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::C, true)));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::X, true)));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::V, true)));
    TEST_ASSERT_EQUAL_STRING("copy cut paste", r.sequence().c_str());

    // Alt+V and Meta+C are not clipboard shortcuts
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::V, false, false, true)));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::C, false, false, false, true)));
    TEST_ASSERT_EQUAL_STRING("copy cut paste", r.sequence().c_str());
}

void test_ai_shortcut(void) {
    Recorder r;
    // Meta+P is the AI prompt
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::P, false, false, false, true)));
    TEST_ASSERT_EQUAL_STRING("ai", r.sequence().c_str());

    // Ctrl+P is no action. The key types nothing, thus the event is handled.
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::P, true)));
    TEST_ASSERT_EQUAL_STRING("", r.inserted.c_str());
    TEST_ASSERT_EQUAL_STRING("ai", r.sequence().c_str());
}

void test_altgr_is_never_a_shortcut(void) {
    Recorder r;
    // AltGr and a navigation key with text in the event (not possible from the keyboard)
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::LEFT, false, false, true, false, "x")));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(Recorder::press(K::ESC, false, false, true, false, "y")));
    TEST_ASSERT_EQUAL_STRING("", r.sequence().c_str());
    TEST_ASSERT_EQUAL_STRING("xy", r.inserted.c_str());
}

void test_shortcut_without_callback(void) {
    // A shortcut without a callback uses no action. The dispatcher then handles the key
    // as "no action" and types no text.
    KeybindingDispatcher dispatcher;
    TEST_ASSERT_TRUE(dispatcher.processEvent(Recorder::press(K::C, true)));
    TEST_ASSERT_TRUE(dispatcher.processEvent(Recorder::press(K::Z, true)));
    TEST_ASSERT_TRUE(dispatcher.processEvent(Recorder::press(K::LEFT)));
    TEST_ASSERT_FALSE(dispatcher.processEvent(Recorder::press(K::A, false, false, false, false, "a")));
}

void test_held_key_repeats_only_text_and_movement(void) {
    Recorder r;
    auto repeated = [](KeyEvent event) {
        event.repeat = true;
        return event;
    };

    // Text, cursor movement, and deletion follow the repeat of the held key
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(repeated(Recorder::press(K::A, false, false, false, false, "a"))));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(repeated(Recorder::press(K::A, false, true, false, false, "A"))));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(repeated(Recorder::press(K::E, false, false, true, false, "\xC3\xA9"))));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(repeated(Recorder::press(K::RIGHT))));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(repeated(Recorder::press(K::RIGHT, false, true))));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(repeated(Recorder::press(K::LEFT, true))));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(repeated(Recorder::press(K::UP))));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(repeated(Recorder::press(K::DOWN))));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(repeated(Recorder::press(K::HOME))));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(repeated(Recorder::press(K::END))));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(repeated(Recorder::press(K::PAGE_UP))));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(repeated(Recorder::press(K::PAGE_DOWN))));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(repeated(Recorder::press(K::BACKSPACE))));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(repeated(Recorder::press(K::BACKSPACE, true))));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(repeated(Recorder::press(K::DELETE))));
    TEST_ASSERT_EQUAL_STRING("aA\xC3\xA9", r.inserted.c_str());
    TEST_ASSERT_EQUAL_STRING("right select_right word_left up down home end page_up page_down "
                             "delete_char delete_word delete_char",
                             r.sequence().c_str());

    // A command runs one time for each press. The repeat is not handled and types nothing.
    r.actions.clear();
    r.inserted.clear();
    TEST_ASSERT_FALSE(r.dispatcher.processEvent(repeated(Recorder::press(K::ENTER))));
    TEST_ASSERT_FALSE(r.dispatcher.processEvent(repeated(Recorder::press(K::TAB))));
    TEST_ASSERT_FALSE(r.dispatcher.processEvent(repeated(Recorder::press(K::ESC))));
    TEST_ASSERT_FALSE(r.dispatcher.processEvent(repeated(Recorder::press(K::F1))));
    TEST_ASSERT_FALSE(r.dispatcher.processEvent(repeated(Recorder::press(K::S, true))));
    TEST_ASSERT_FALSE(r.dispatcher.processEvent(repeated(Recorder::press(K::Z, true))));
    TEST_ASSERT_FALSE(r.dispatcher.processEvent(repeated(Recorder::press(K::A, true, false, false, false, "a"))));
    TEST_ASSERT_FALSE(r.dispatcher.processEvent(repeated(Recorder::press(K::P, false, false, false, true))));
    TEST_ASSERT_EQUAL_STRING("", r.sequence().c_str());
    TEST_ASSERT_EQUAL_STRING("", r.inserted.c_str());
}

// The tests above cover a held Shift+Right. The other arrows follow the repeat in the same
// way: Shift and an arrow select by character and by line, Ctrl and Left or Right jumps by
// word, and Ctrl, Shift and an arrow selects by word.
void test_held_keys_select_and_jump_by_word(void) {
    Recorder r;
    auto repeated = [](KeyEvent event) {
        event.repeat = true;
        return event;
    };

    TEST_ASSERT_TRUE(r.dispatcher.processEvent(repeated(Recorder::press(K::LEFT, false, true))));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(repeated(Recorder::press(K::UP, false, true))));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(repeated(Recorder::press(K::DOWN, false, true))));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(repeated(Recorder::press(K::RIGHT, true))));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(repeated(Recorder::press(K::LEFT, true, true))));
    TEST_ASSERT_TRUE(r.dispatcher.processEvent(repeated(Recorder::press(K::RIGHT, true, true))));
    TEST_ASSERT_EQUAL_STRING(
        "select_left select_up select_down word_right select_word_left select_word_right",
        r.sequence().c_str());
    TEST_ASSERT_EQUAL_STRING("", r.inserted.c_str());
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_text_input);
    RUN_TEST(test_modifier_keys_do_not_type);
    RUN_TEST(test_altgr_types_text);
    RUN_TEST(test_release_is_not_handled);
    RUN_TEST(test_global_shortcuts);
    RUN_TEST(test_global_shortcuts_need_ctrl_only);
    RUN_TEST(test_editor_shortcuts);
    RUN_TEST(test_editor_shortcuts_two);
    RUN_TEST(test_editor_shift_page_keys_extend_the_selection);
    RUN_TEST(test_ctrl_shift_arrows_select_word_by_word);
    RUN_TEST(test_editing_shortcuts);
    RUN_TEST(test_undo_redo_variants);
    RUN_TEST(test_clipboard_shortcuts);
    RUN_TEST(test_ai_shortcut);
    RUN_TEST(test_altgr_is_never_a_shortcut);
    RUN_TEST(test_shortcut_without_callback);
    RUN_TEST(test_held_key_repeats_only_text_and_movement);
    RUN_TEST(test_held_keys_select_and_jump_by_word);
    return UNITY_END();
}
