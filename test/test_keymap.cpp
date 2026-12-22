// Unit tests for the keyboard layout tables and the key text mapper
// Tests cover the five layouts, Caps Lock, dead keys, AltGr, and the modifier rule.

#include <unity.h>
#include "key_event.h"
#include "keymap.h"
#include "settings_store.h"
#include <string>

void setUp(void) {}
void tearDown(void) {}

using K = KeyEvent::Key;
namespace M = HidModifier;

namespace {

// The text of a key press with the left modifiers
// Presses one key: returns the text that the key types
std::string type(KeyTextMapper& mapper, uint8_t usage, uint8_t modifiers = 0) {
    mapper.onKeyPress(usage);
    return mapper.makeEvent(usage, true, modifiers).textString();
}

std::string type(uint8_t usage, uint8_t modifiers = 0) {
    KeyTextMapper mapper;
    return type(mapper, usage, modifiers);
}

}  // namespace

// ============================================================================
// Usage table
// ============================================================================

void test_usage_to_key(void) {
    TEST_ASSERT_EQUAL(K::A, mapHIDUsageToKey(0x04));
    TEST_ASSERT_EQUAL(K::ENTER, mapHIDUsageToKey(0x28));
    TEST_ASSERT_EQUAL(K::SPACE, mapHIDUsageToKey(0x2C));
    TEST_ASSERT_EQUAL(K::UP, mapHIDUsageToKey(0x52));
    TEST_ASSERT_EQUAL(K::ENTER, mapHIDUsageToKey(0x58));  // Key pad Enter
    // Usage 0x64 is the key to the left of the left Shift key on ISO keyboards
    TEST_ASSERT_EQUAL(K::ISO_KEY, mapHIDUsageToKey(0x64));
    // Modifiers and keys without a function do not go to the UI
    TEST_ASSERT_EQUAL(K::UNKNOWN, mapHIDUsageToKey(0x00));
    TEST_ASSERT_EQUAL(K::UNKNOWN, mapHIDUsageToKey(0x39));  // Caps Lock
    TEST_ASSERT_EQUAL(K::UNKNOWN, mapHIDUsageToKey(0x59));  // Key pad digit
    TEST_ASSERT_EQUAL(K::UNKNOWN, mapHIDUsageToKey(0xE0));
    TEST_ASSERT_EQUAL(K::UNKNOWN, mapHIDUsageToKey(0xFF));
}

// ============================================================================
// US layout
// ============================================================================

void test_us_letters_and_case(void) {
    setKeyboardLayout(KeyboardLayout::US);
    TEST_ASSERT_EQUAL_STRING("a", type(0x04).c_str());
    TEST_ASSERT_EQUAL_STRING("A", type(0x04, M::kLeftShift).c_str());
    TEST_ASSERT_EQUAL_STRING("Z", type(0x1D, M::kRightShift).c_str());
    TEST_ASSERT_EQUAL_STRING("m", type(0x10).c_str());
}

void test_us_numbers_and_symbols(void) {
    setKeyboardLayout(KeyboardLayout::US);
    TEST_ASSERT_EQUAL_STRING("1", type(0x1E).c_str());
    TEST_ASSERT_EQUAL_STRING("!", type(0x1E, M::kLeftShift).c_str());
    TEST_ASSERT_EQUAL_STRING("0", type(0x27).c_str());
    TEST_ASSERT_EQUAL_STRING(")", type(0x27, M::kLeftShift).c_str());
    TEST_ASSERT_EQUAL_STRING("/", type(0x38).c_str());
    TEST_ASSERT_EQUAL_STRING("?", type(0x38, M::kLeftShift).c_str());
    TEST_ASSERT_EQUAL_STRING("\\", type(0x64).c_str());
    TEST_ASSERT_EQUAL_STRING("|", type(0x64, M::kLeftShift).c_str());
    TEST_ASSERT_EQUAL_STRING(" ", type(0x2C).c_str());
    TEST_ASSERT_EQUAL_STRING(" ", type(0x2C, M::kLeftShift).c_str());
}

void test_event_flags(void) {
    setKeyboardLayout(KeyboardLayout::US);
    KeyTextMapper mapper;
    KeyEvent event = mapper.makeEvent(0x04, true, M::kLeftShift);
    TEST_ASSERT_EQUAL(K::A, event.key);
    TEST_ASSERT_TRUE(event.pressed);
    TEST_ASSERT_TRUE(event.shift);
    TEST_ASSERT_FALSE(event.ctrl);
    TEST_ASSERT_FALSE(event.alt);
    TEST_ASSERT_FALSE(event.meta);
    TEST_ASSERT_TRUE(event.isPrintable());
    TEST_ASSERT_EQUAL('A', event.char_code);
    TEST_ASSERT_EQUAL_STRING("Shift+A", event.toString().c_str());
    TEST_ASSERT_EQUAL_STRING("Enter", KeyTextMapper().makeEvent(0x28, true, 0).toString().c_str());

    // A release has no text
    event = mapper.makeEvent(0x04, false, 0);
    TEST_ASSERT_FALSE(event.pressed);
    TEST_ASSERT_FALSE(event.isPrintable());
}

void test_modifiers_give_no_text(void) {
    setKeyboardLayout(KeyboardLayout::US);
    // Ctrl+A is a shortcut. It types nothing.
    KeyEvent event = KeyTextMapper().makeEvent(0x04, true, M::kLeftCtrl);
    TEST_ASSERT_TRUE(event.ctrl);
    TEST_ASSERT_FALSE(event.isPrintable());

    event = KeyTextMapper().makeEvent(0x1D, true, M::kLeftCtrl | M::kLeftShift);
    TEST_ASSERT_TRUE(event.ctrl);
    TEST_ASSERT_TRUE(event.shift);
    TEST_ASSERT_FALSE(event.isPrintable());

    // Meta and the left Alt key also give a shortcut
    event = KeyTextMapper().makeEvent(0x10, true, M::kLeftGui);
    TEST_ASSERT_TRUE(event.meta);
    TEST_ASSERT_FALSE(event.isPrintable());

    event = KeyTextMapper().makeEvent(0x10, true, M::kRightGui);
    TEST_ASSERT_TRUE(event.meta);
    TEST_ASSERT_FALSE(event.isPrintable());

    event = KeyTextMapper().makeEvent(0x10, true, M::kLeftAlt);
    TEST_ASSERT_TRUE(event.alt);
    TEST_ASSERT_FALSE(event.ctrl);
    TEST_ASSERT_FALSE(event.isPrintable());
}

// ============================================================================
// UK layout
// ============================================================================

void test_uk_layout(void) {
    setKeyboardLayout(KeyboardLayout::UK);
    TEST_ASSERT_EQUAL_STRING("\xC2\xA3", type(0x20, M::kLeftShift).c_str());  // £
    TEST_ASSERT_EQUAL_STRING("#", type(0x31).c_str());
    TEST_ASSERT_EQUAL_STRING("~", type(0x31, M::kLeftShift).c_str());
    TEST_ASSERT_EQUAL_STRING("@", type(0x34, M::kLeftShift).c_str());
    TEST_ASSERT_EQUAL_STRING("'", type(0x34).c_str());
    TEST_ASSERT_EQUAL_STRING("\xC2\xAC", type(0x35).c_str());  // ¬
    TEST_ASSERT_EQUAL_STRING("\\", type(0x64).c_str());
    // Keys that the UK layout does not change give the US characters
    TEST_ASSERT_EQUAL_STRING("a", type(0x04).c_str());
    TEST_ASSERT_EQUAL_STRING("A", type(0x04, M::kLeftShift).c_str());
    TEST_ASSERT_EQUAL_STRING("!", type(0x1E, M::kLeftShift).c_str());
}

// ============================================================================
// German layout
// ============================================================================

void test_de_layout(void) {
    setKeyboardLayout(KeyboardLayout::DE);
    // The Z key and the Y Key swap
    TEST_ASSERT_EQUAL_STRING("z", type(0x1C).c_str());  // Y key
    TEST_ASSERT_EQUAL_STRING("Z", type(0x1C, M::kLeftShift).c_str());
    TEST_ASSERT_EQUAL_STRING("y", type(0x1D).c_str());  // Z key
    TEST_ASSERT_EQUAL_STRING("\xC3\xBC", type(0x2F).c_str());  // ü
    TEST_ASSERT_EQUAL_STRING("\xC3\x9C", type(0x2F, M::kLeftShift).c_str());  // Ü
    TEST_ASSERT_EQUAL_STRING("\xC3\xB6", type(0x33).c_str());  // ö
    TEST_ASSERT_EQUAL_STRING("\xC3\xA4", type(0x34).c_str());  // ä
    TEST_ASSERT_EQUAL_STRING("\xC3\x9F", type(0x2D).c_str());  // ß
    TEST_ASSERT_EQUAL_STRING("?", type(0x2D, M::kLeftShift).c_str());
    TEST_ASSERT_EQUAL_STRING(",", type(0x36).c_str());
    TEST_ASSERT_EQUAL_STRING(";", type(0x36, M::kLeftShift).c_str());
    TEST_ASSERT_EQUAL_STRING(".", type(0x37).c_str());
    TEST_ASSERT_EQUAL_STRING(":", type(0x37, M::kLeftShift).c_str());
    TEST_ASSERT_EQUAL_STRING("-", type(0x38).c_str());
    TEST_ASSERT_EQUAL_STRING("_", type(0x38, M::kLeftShift).c_str());
    TEST_ASSERT_EQUAL_STRING("<", type(0x64).c_str());
    TEST_ASSERT_EQUAL_STRING(">", type(0x64, M::kLeftShift).c_str());
}

void test_de_altgr(void) {
    setKeyboardLayout(KeyboardLayout::DE);
    // Many keyboards send Ctrl with the right Alt key. The key types a character, and
    // the event is not a Ctrl shortcut.
    KeyEvent event = KeyTextMapper().makeEvent(0x14, true, M::kRightAlt | M::kLeftCtrl);
    TEST_ASSERT_EQUAL_STRING("@", event.textString().c_str());
    TEST_ASSERT_TRUE(event.alt);
    TEST_ASSERT_FALSE(event.ctrl);
    TEST_ASSERT_TRUE(event.isPrintable());

    TEST_ASSERT_EQUAL_STRING("\xE2\x82\xAC", type(0x08, M::kRightAlt).c_str());  // €
    TEST_ASSERT_EQUAL_STRING("{", type(0x24, M::kRightAlt).c_str());
    TEST_ASSERT_EQUAL_STRING("}", type(0x27, M::kRightAlt).c_str());
    TEST_ASSERT_EQUAL_STRING("\\", type(0x2D, M::kRightAlt).c_str());
    // A key without an AltGr character types its normal character
    TEST_ASSERT_EQUAL_STRING("a", type(0x04, M::kRightAlt).c_str());
    // The left Alt key is a shortcut key
    event = KeyTextMapper().makeEvent(0x14, true, M::kLeftAlt);
    TEST_ASSERT_FALSE(event.isPrintable());
}

void test_de_dead_keys(void) {
    setKeyboardLayout(KeyboardLayout::DE);
    KeyTextMapper mapper;
    // The acute accent key, then a letter
    TEST_ASSERT_EQUAL_STRING("", type(mapper, 0x2E).c_str());
    TEST_ASSERT_EQUAL_STRING("\xC3\xA1", type(mapper, 0x04).c_str());  // á
    // The next letter is normal again
    TEST_ASSERT_EQUAL_STRING("a", type(mapper, 0x04).c_str());

    // The grave accent key (Shift), then a letter
    mapper.reset();
    TEST_ASSERT_EQUAL_STRING("", type(mapper, 0x2E, M::kLeftShift).c_str());
    TEST_ASSERT_EQUAL_STRING("\xC3\xA8", type(mapper, 0x08).c_str());  // è
    // The same accent with Caps Lock gives a capital letter
    mapper.reset();
    type(mapper, 0x39);  // Caps Lock on
    type(mapper, 0x2E);
    TEST_ASSERT_EQUAL_STRING("\xC3\x89", type(mapper, 0x08).c_str());  // É

    // The circumflex key
    mapper.reset();
    type(mapper, 0x35);
    TEST_ASSERT_EQUAL_STRING("\xC3\xA2", type(mapper, 0x04).c_str());  // â

    // A letter that does not compose with the accent: the accent stands alone
    mapper.reset();
    type(mapper, 0x2E);
    TEST_ASSERT_EQUAL_STRING("\xC2\xB4x", type(mapper, 0x1B).c_str());
    // Two dead keys: the first accent stands alone
    mapper.reset();
    type(mapper, 0x2E);
    TEST_ASSERT_EQUAL_STRING("\xC2\xB4", type(mapper, 0x35).c_str());
    TEST_ASSERT_EQUAL_STRING("\xC3\xA2", type(mapper, 0x04).c_str());  // â
}

void test_de_dead_key_with_space(void) {
    setKeyboardLayout(KeyboardLayout::DE);
    KeyTextMapper mapper;
    type(mapper, 0x2E);
    TEST_ASSERT_EQUAL_STRING("\xC2\xB4", type(mapper, 0x2C).c_str());
}

// ============================================================================
// French layout
// ============================================================================

void test_fr_layout(void) {
    setKeyboardLayout(KeyboardLayout::FR);
    // A is on the Q key, Q is on the A key, Z is on the W key, W is on the Z key
    TEST_ASSERT_EQUAL_STRING("a", type(0x14).c_str());
    TEST_ASSERT_EQUAL_STRING("q", type(0x04).c_str());
    TEST_ASSERT_EQUAL_STRING("z", type(0x1A).c_str());
    TEST_ASSERT_EQUAL_STRING("w", type(0x1D).c_str());
    TEST_ASSERT_EQUAL_STRING("Z", type(0x1A, M::kLeftShift).c_str());
    // The digits need no Shift. The symbols need Shift.
    TEST_ASSERT_EQUAL_STRING("\xC3\xA9", type(0x1F).c_str());  // é
    TEST_ASSERT_EQUAL_STRING("2", type(0x1F, M::kLeftShift).c_str());
    TEST_ASSERT_EQUAL_STRING("&", type(0x1E).c_str());
    TEST_ASSERT_EQUAL_STRING("1", type(0x1E, M::kLeftShift).c_str());
    TEST_ASSERT_EQUAL_STRING("\xC3\xA0", type(0x27).c_str());  // à
    TEST_ASSERT_EQUAL_STRING("0", type(0x27, M::kLeftShift).c_str());
    // The comma is on the M key
    TEST_ASSERT_EQUAL_STRING(",", type(0x10).c_str());
    TEST_ASSERT_EQUAL_STRING("?", type(0x10, M::kLeftShift).c_str());
    TEST_ASSERT_EQUAL_STRING("m", type(0x33).c_str());
    TEST_ASSERT_EQUAL_STRING("M", type(0x33, M::kLeftShift).c_str());
    TEST_ASSERT_EQUAL_STRING(";", type(0x36).c_str());
    TEST_ASSERT_EQUAL_STRING(".", type(0x36, M::kLeftShift).c_str());
    TEST_ASSERT_EQUAL_STRING(":", type(0x37).c_str());
    TEST_ASSERT_EQUAL_STRING("/", type(0x37, M::kLeftShift).c_str());
    TEST_ASSERT_EQUAL_STRING("!", type(0x38).c_str());
    TEST_ASSERT_EQUAL_STRING("\xC3\xB9", type(0x34).c_str());  // ù
}

void test_fr_altgr_and_dead_keys(void) {
    setKeyboardLayout(KeyboardLayout::FR);
    TEST_ASSERT_EQUAL_STRING("\xE2\x82\xAC", type(0x08, M::kRightAlt).c_str());  // €
    TEST_ASSERT_EQUAL_STRING("\xC5\x93", type(0x12, M::kRightAlt).c_str());  // œ
    TEST_ASSERT_EQUAL_STRING("\xC3\xA6", type(0x14, M::kRightAlt).c_str());  // æ
    TEST_ASSERT_EQUAL_STRING("{", type(0x21, M::kRightAlt).c_str());

    KeyTextMapper mapper;
    // The circumflex key, then E
    type(mapper, 0x2F);
    TEST_ASSERT_EQUAL_STRING("\xC3\xAA", type(mapper, 0x08).c_str());  // ê
    // The diaeresis key (Shift), then E
    type(mapper, 0x2F, M::kLeftShift);
    TEST_ASSERT_EQUAL_STRING("\xC3\xAB", type(mapper, 0x08).c_str());  // ë
}

// ============================================================================
// Croatian layout
// ============================================================================

void test_hr_layout(void) {
    setKeyboardLayout(KeyboardLayout::HR);
    TEST_ASSERT_EQUAL_STRING("z", type(0x1C).c_str());
    TEST_ASSERT_EQUAL_STRING("Z", type(0x1C, M::kLeftShift).c_str());
    TEST_ASSERT_EQUAL_STRING("y", type(0x1D).c_str());
    TEST_ASSERT_EQUAL_STRING("\xC5\xA1", type(0x2F).c_str());  // š
    TEST_ASSERT_EQUAL_STRING("\xC5\xA0", type(0x2F, M::kLeftShift).c_str());  // Š
    TEST_ASSERT_EQUAL_STRING("\xC4\x91", type(0x30).c_str());  // đ
    TEST_ASSERT_EQUAL_STRING("\xC4\x90", type(0x30, M::kLeftShift).c_str());  // Đ
    TEST_ASSERT_EQUAL_STRING("\xC5\xBE", type(0x31).c_str());  // ž
    TEST_ASSERT_EQUAL_STRING("\xC4\x8D", type(0x33).c_str());  // č
    TEST_ASSERT_EQUAL_STRING("\xC4\x87", type(0x34).c_str());  // ć
    TEST_ASSERT_EQUAL_STRING("\xC4\x86", type(0x34, M::kLeftShift).c_str());  // Ć
    TEST_ASSERT_EQUAL_STRING("0", type(0x27).c_str());
    TEST_ASSERT_EQUAL_STRING("=", type(0x27, M::kLeftShift).c_str());
    TEST_ASSERT_EQUAL_STRING("8", type(0x25).c_str());
    TEST_ASSERT_EQUAL_STRING("(", type(0x25, M::kLeftShift).c_str());
    TEST_ASSERT_EQUAL_STRING("\xC4\x8C", type(0x33, M::kLeftShift).c_str());  // Č
}

// ============================================================================
// Caps Lock
// ============================================================================

void test_caps_lock(void) {
    setKeyboardLayout(KeyboardLayout::US);
    KeyTextMapper mapper;
    // Caps Lock is usage 0x39
    type(mapper, 0x39);
    TEST_ASSERT_TRUE(mapper.capsLock());
    TEST_ASSERT_EQUAL_STRING("A", type(mapper, 0x04).c_str());
    TEST_ASSERT_EQUAL_STRING("a", type(mapper, 0x04, M::kLeftShift).c_str());
    // Caps Lock does not change digits and symbols
    TEST_ASSERT_EQUAL_STRING("1", type(mapper, 0x1E).c_str());
    TEST_ASSERT_EQUAL_STRING("!", type(mapper, 0x1E, M::kLeftShift).c_str());

    // Caps Lock off again
    type(mapper, 0x39);
    TEST_ASSERT_FALSE(mapper.capsLock());
    TEST_ASSERT_EQUAL_STRING("a", type(mapper, 0x04).c_str());

    // A release of Caps Lock does not change the state
    mapper.onKeyPress(0x39);
    mapper.onKeyPress(0x39);
    TEST_ASSERT_FALSE(mapper.capsLock());
}

void test_caps_lock_in_other_layouts(void) {
    // German: ß has no uppercase form, thus Caps Lock does not change it
    setKeyboardLayout(KeyboardLayout::DE);
    KeyTextMapper de;
    type(de, 0x39);
    TEST_ASSERT_EQUAL_STRING("\xC3\x9F", type(de, 0x2D).c_str());  // ß
    TEST_ASSERT_EQUAL_STRING("\xC3\x9C", type(de, 0x2F).c_str());  // Ü

    // Croatian: the diacritic letters have an uppercase form
    setKeyboardLayout(KeyboardLayout::HR);
    KeyTextMapper hr;
    type(hr, 0x39);
    TEST_ASSERT_EQUAL_STRING("\xC5\xA0", type(hr, 0x2F).c_str());  // Š
    TEST_ASSERT_EQUAL_STRING("\xC4\x90", type(hr, 0x30).c_str());  // Đ

    setKeyboardLayout(KeyboardLayout::US);
}

// ============================================================================
// Repeat
// ============================================================================

void test_repeat_event_does_not_change_dead_key(void) {
    setKeyboardLayout(KeyboardLayout::DE);
    KeyTextMapper mapper;
    type(mapper, 0x2E);  // The acute accent key waits for the next letter
    KeyEvent repeat = mapper.makeRepeatEvent(0x04, 0);
    TEST_ASSERT_TRUE(repeat.pressed);
    TEST_ASSERT_EQUAL(K::A, repeat.key);
    // The repeat does not compose and does not use the accent
    TEST_ASSERT_EQUAL_STRING("a", repeat.textString().c_str());
    // The accent is still there for the next key press
    TEST_ASSERT_EQUAL_STRING("\xC3\xA1", type(mapper, 0x04).c_str());  // á

    // The repeat of a dead key types the accent
    mapper.reset();
    type(mapper, 0x2E);
    repeat = mapper.makeRepeatEvent(0x2E, 0);
    TEST_ASSERT_EQUAL_STRING("\xC2\xB4", repeat.textString().c_str());

    // A repeat with Ctrl types nothing
    repeat = mapper.makeRepeatEvent(0x04, M::kLeftCtrl);
    TEST_ASSERT_TRUE(repeat.ctrl);
    TEST_ASSERT_FALSE(repeat.isPrintable());
}

void test_auto_repeat_keys(void) {
    TEST_ASSERT_TRUE(keyAutoRepeats(K::A));
    TEST_ASSERT_TRUE(keyAutoRepeats(K::_0));
    TEST_ASSERT_TRUE(keyAutoRepeats(K::COMMA));
    TEST_ASSERT_TRUE(keyAutoRepeats(K::ENTER));
    TEST_ASSERT_TRUE(keyAutoRepeats(K::TAB));
    TEST_ASSERT_TRUE(keyAutoRepeats(K::BACKSPACE));
    TEST_ASSERT_TRUE(keyAutoRepeats(K::DELETE));
    TEST_ASSERT_TRUE(keyAutoRepeats(K::LEFT));
    TEST_ASSERT_TRUE(keyAutoRepeats(K::PAGE_UP));

    // Space is a command when the user holds it
    TEST_ASSERT_FALSE(keyAutoRepeats(K::SPACE));
    TEST_ASSERT_FALSE(keyAutoRepeats(K::ESC));
    TEST_ASSERT_FALSE(keyAutoRepeats(K::F1));
    TEST_ASSERT_FALSE(keyAutoRepeats(K::F12));
    TEST_ASSERT_FALSE(keyAutoRepeats(K::LSHIFT));
    TEST_ASSERT_FALSE(keyAutoRepeats(K::RALT));
    TEST_ASSERT_FALSE(keyAutoRepeats(K::UNKNOWN));
}

// ============================================================================
// Layout setting
// ============================================================================

void test_layout_setting(void) {
    TEST_ASSERT_EQUAL_STRING("US", getLayoutName(KeyboardLayout::US));
    TEST_ASSERT_EQUAL_STRING("FR", getLayoutName(KeyboardLayout::FR));
    TEST_ASSERT_EQUAL_STRING("HR", getLayoutName(KeyboardLayout::HR));
    TEST_ASSERT_EQUAL(KeyboardLayout::DE, intToLayout(2));
    TEST_ASSERT_EQUAL(KeyboardLayout::US, intToLayout(-1));
    TEST_ASSERT_EQUAL(KeyboardLayout::US, intToLayout(99));
    TEST_ASSERT_EQUAL(KeyboardLayout::US, intToLayout(kKeyboardLayoutCount));

    setKeyboardLayout(static_cast<KeyboardLayout>(77));
    TEST_ASSERT_EQUAL(KeyboardLayout::US, getKeyboardLayout());
    TEST_ASSERT_EQUAL_STRING("a", type(0x04).c_str());

    setKeyboardLayout(KeyboardLayout::FR);
    TEST_ASSERT_EQUAL(KeyboardLayout::FR, getKeyboardLayout());
    setKeyboardLayout(KeyboardLayout::US);
}

// US is the layout of a new device: the key map starts with it, the settings file has its number
// as the default, and both agree on the number of the layouts. The names are the short codes
// that the Settings screen shows.
void test_us_is_the_default_layout(void) {
    TEST_ASSERT_EQUAL_INT(0, static_cast<int>(KeyboardLayout::US));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(KeyboardLayout::US), intToLayout(0));
    TEST_ASSERT_EQUAL_INT(static_cast<int>(KeyboardLayout::US), AppSettings{}.keyboard_layout);
    TEST_ASSERT_EQUAL_INT(kKeyboardLayoutCount, SettingsDefaults::kKeyboardLayoutCount);
    const char* const names[] = {"US", "UK", "DE", "FR", "HR"};
    static_assert(sizeof(names) / sizeof(names[0]) == kKeyboardLayoutCount, "One name for each layout");
    for (int layout = 0; layout < kKeyboardLayoutCount; ++layout) {
        TEST_ASSERT_EQUAL_STRING(names[layout], getLayoutName(static_cast<KeyboardLayout>(layout)));
    }
    // An unknown number gives US in each function.
    TEST_ASSERT_EQUAL_STRING("US", getLayoutName(static_cast<KeyboardLayout>(-7)));
    TEST_ASSERT_EQUAL_STRING("US", getLayoutName(static_cast<KeyboardLayout>(kKeyboardLayoutCount)));
}

void test_key_event_character(void) {
    KeyEvent event = KeyEvent::character('x');
    TEST_ASSERT_TRUE(event.pressed);
    TEST_ASSERT_TRUE(event.isPrintable());
    TEST_ASSERT_EQUAL('x', event.char_code);
    TEST_ASSERT_EQUAL_STRING("x", event.textString().c_str());
    TEST_ASSERT_FALSE(event.ctrl);
}

// ============================================================================

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_usage_to_key);
    RUN_TEST(test_us_letters_and_case);
    RUN_TEST(test_us_numbers_and_symbols);
    RUN_TEST(test_event_flags);
    RUN_TEST(test_modifiers_give_no_text);
    RUN_TEST(test_uk_layout);
    RUN_TEST(test_de_layout);
    RUN_TEST(test_de_altgr);
    RUN_TEST(test_de_dead_keys);
    RUN_TEST(test_de_dead_key_with_space);
    RUN_TEST(test_fr_layout);
    RUN_TEST(test_fr_altgr_and_dead_keys);
    RUN_TEST(test_hr_layout);
    RUN_TEST(test_caps_lock);
    RUN_TEST(test_caps_lock_in_other_layouts);
    RUN_TEST(test_repeat_event_does_not_change_dead_key);
    RUN_TEST(test_auto_repeat_keys);
    RUN_TEST(test_layout_setting);
    RUN_TEST(test_us_is_the_default_layout);
    RUN_TEST(test_key_event_character);
    return UNITY_END();
}
