// Unit tests for the generated fonts
// The fonts of ASCII have a fallback chain for the characters that are not in ASCII. The chain
// uses the Latin fonts (components/scribe_ui/theme/generated/*_latin.c). A character that is
// not in these files is a box on the display.
//
// The tests read the sources of the keyboard layouts and the generated files. They need no
// LVGL. SCRIBE_ROOT is the root of the repository. The Makefile and CMakeLists.txt set it.

#include <unity.h>
#include "utf8.h"

#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <set>
#include <string>
#include <vector>

#ifndef SCRIBE_ROOT
#error "SCRIBE_ROOT is the root of the repository. The Makefile and CMakeLists.txt set it."
#endif

// Unity test fixtures
void setUp(void) {}
void tearDown(void) {}

namespace {

const char* const kKeymapFile = "components/scribe_input/keymap.cpp";
const char* const kFontsHeader = "components/scribe_ui/theme/generated/scribe_fonts.h";
const char* const kFontsManifest = "components/scribe_ui/theme/generated/scribe_fonts_manifest.c";
const char* const kGenerate = "Run: node tools/generate_editor_fonts.js";

// Latin-1 Supplement and Latin Extended-A. Each Latin font has these two blocks.
constexpr uint32_t kLatinFirst = 0xa0;
constexpr uint32_t kLatinLast = 0x17f;

std::string readStart(const char* relative_path, size_t bytes) {
    std::ifstream input(std::string(SCRIBE_ROOT) + "/" + relative_path, std::ios::binary);
    std::string text(bytes, '\0');
    input.read(&text[0], static_cast<std::streamsize>(bytes));
    text.resize(static_cast<size_t>(input.gcount()));
    return text;
}

std::string readFile(const char* relative_path) {
    return readStart(relative_path, 4u << 20);
}

// Returns the bytes of each string literal of a C++ file. The function skips the comments and
// the characters in quotes, and it decodes the escapes of C: "\xHH", octal numbers, "\n",
// "\t", "\r". tools/generate_editor_fonts.js has the same decoder.
std::vector<std::string> stringLiterals(const std::string& text) {
    std::vector<std::string> literals;
    size_t i = 0;
    const size_t n = text.size();
    while (i < n) {
        const char c = text[i];
        if (c == '/' && i + 1 < n && text[i + 1] == '/') {
            const size_t end = text.find('\n', i);
            i = end == std::string::npos ? n : end;
        } else if (c == '/' && i + 1 < n && text[i + 1] == '*') {
            const size_t end = text.find("*/", i + 2);
            i = end == std::string::npos ? n : end + 2;
        } else if (c == '"') {
            ++i;
            std::string bytes;
            while (i < n && text[i] != '"') {
                if (text[i] == '\\' && i + 1 < n) {
                    ++i;
                    const char e = text[i];
                    if (e == 'x') {
                        ++i;
                        std::string digits;
                        while (i < n && digits.size() < 2 && std::isxdigit(static_cast<unsigned char>(text[i]))) {
                            digits += text[i];
                            ++i;
                        }
                        bytes.push_back(digits.empty() ? '\0'
                                                       : static_cast<char>(std::stoul(digits, nullptr, 16) & 0xff));
                        continue;
                    }
                    if (e >= '0' && e <= '7') {
                        std::string digits;
                        while (i < n && digits.size() < 3 && text[i] >= '0' && text[i] <= '7') {
                            digits += text[i];
                            ++i;
                        }
                        bytes.push_back(static_cast<char>(std::stoul(digits, nullptr, 8) & 0xff));
                        continue;
                    }
                    if (e == 'n') {
                        bytes.push_back('\n');
                    } else if (e == 't') {
                        bytes.push_back('\t');
                    } else if (e == 'r') {
                        bytes.push_back('\r');
                    } else {
                        bytes.push_back(e);
                    }
                    ++i;
                    continue;
                }
                bytes.push_back(text[i]);
                ++i;
            }
            ++i;
            literals.push_back(bytes);
        } else if (c == '\'') {
            ++i;
            while (i < n && text[i] != '\'') {
                i += text[i] == '\\' ? 2 : 1;
            }
            ++i;
        } else {
            ++i;
        }
    }
    return literals;
}

// The code points outside ASCII that the keyboard layouts put in a string literal.
std::set<uint32_t> typedCodePoints() {
    const std::string text = readFile(kKeymapFile);
    TEST_ASSERT_TRUE_MESSAGE(text.size() > 1000, kKeymapFile);
    std::set<uint32_t> points;
    for (const std::string& literal : stringLiterals(text)) {
        size_t pos = 0;
        while (pos < literal.size()) {
            size_t length = 0;
            const uint32_t cp = utf8::decodeAt(literal, pos, &length);
            TEST_ASSERT_TRUE_MESSAGE(length > 0, "a string literal of the key map is not UTF-8 text");
            if (cp > 0x7e) {
                points.insert(cp);
            }
            pos += length;
        }
    }
    return points;
}

// The names of the fonts of a family in scribe_fonts.h, for example "scribe_font_dejavu_16".
std::vector<std::string> fontNames(const std::string& header, const char* family, bool latin) {
    const std::string declaration = "extern const lv_font_t scribe_font_" + std::string(family) + "_";
    const std::string suffix = latin ? "_latin" : "";
    std::vector<std::string> names;
    size_t pos = 0;
    while ((pos = header.find(declaration, pos)) != std::string::npos) {
        const size_t end = header.find(';', pos);
        TEST_ASSERT_TRUE(end != std::string::npos);
        std::string name = header.substr(pos + std::strlen("extern const lv_font_t "), end - pos - std::strlen("extern const lv_font_t "));
        pos = end;
        const bool is_latin = name.size() > 6 && name.compare(name.size() - 6, 6, "_latin") == 0;
        if (is_latin == latin) {
            names.push_back(name.substr(0, name.size() - (is_latin ? 6 : 0)) + suffix);
        }
    }
    return names;
}

// The sizes of the fonts of ASCII of a family, in the order of its table in
// scribe_fonts_manifest.c: each line of the table is "{ 16, &scribe_font_dejavu_16 },".
std::vector<int> fontSizes(const std::string& manifest, const char* family) {
    const std::string declaration = "const ScribeFontEntry scribe_" + std::string(family) + "_fonts[] = {";
    std::vector<int> sizes;
    size_t pos = manifest.find(declaration);
    TEST_ASSERT_TRUE_MESSAGE(pos != std::string::npos, "scribe_fonts_manifest.c has no table of the family");
    pos += declaration.size();
    const size_t end = manifest.find("};", pos);
    TEST_ASSERT_TRUE(end != std::string::npos);
    while (pos < end) {
        const size_t open = manifest.find('{', pos);
        if (open == std::string::npos || open > end) {
            break;
        }
        const size_t comma = manifest.find(',', open);
        sizes.push_back(std::atoi(manifest.substr(open + 1, comma - open - 1).c_str()));
        pos = comma;
    }
    return sizes;
}

// The characters in the option -r of a font file, for example "-r 0xA0-0x17F,0x2010". The
// comment at the start of the file has the options of the generation.
std::set<uint32_t> fontCharacters(const std::string& name) {
    const std::string source = readStart(("components/scribe_ui/theme/generated/" + name + ".c").c_str(), 4096);
    TEST_ASSERT_TRUE_MESSAGE(source.size() == 4096, ("components/scribe_ui/theme/generated/" + name + ".c").c_str());
    const size_t start = source.find(" -r ");
    TEST_ASSERT_TRUE_MESSAGE(start != std::string::npos, (name + " has no option -r").c_str());
    const size_t end = source.find(' ', start + 4);
    const std::string ranges = source.substr(start + 4, end == std::string::npos ? std::string::npos : end - start - 4);
    std::set<uint32_t> points;
    size_t pos = 0;
    for (;;) {
        const size_t comma = ranges.find(',', pos);
        const std::string range = ranges.substr(pos, comma == std::string::npos ? std::string::npos : comma - pos);
        const size_t dash = range.find('-');
        const uint32_t first = static_cast<uint32_t>(std::stoul(range.substr(0, dash), nullptr, 16));
        const uint32_t last = dash == std::string::npos ? first : static_cast<uint32_t>(std::stoul(range.substr(dash + 1), nullptr, 16));
        TEST_ASSERT_TRUE(last >= first);
        for (uint32_t cp = first; cp <= last; ++cp) {
            points.insert(cp);
        }
        if (comma == std::string::npos) {
            break;
        }
        pos = comma + 1;
    }
    return points;
}

void testCharactersInFont(const std::set<uint32_t>& characters, const std::string& name) {
    const std::set<uint32_t> font = fontCharacters(name);
    for (uint32_t cp : characters) {
        if (font.count(cp) == 0) {
            char message[160];
            std::snprintf(message, sizeof(message), "%s has no glyph for U+%04X. %s", name.c_str(), cp, kGenerate);
            TEST_FAIL_MESSAGE(message);
        }
    }
}

} // namespace

void test_the_keyboard_layouts_type_characters_outside_ascii(void) {
    const std::set<uint32_t> typed = typedCodePoints();
    // The layouts are US, UK, DE, FR, and HR. UK types £ and ¬. DE, FR, and HR type accented
    // letters.
    TEST_ASSERT_TRUE_MESSAGE(typed.size() > 100, "the key map puts too few characters in string literals");
    TEST_ASSERT_TRUE(typed.count(0xe9) != 0);  // é
    TEST_ASSERT_TRUE(typed.count(0x161) != 0); // š
    TEST_ASSERT_TRUE(typed.count(0x20ac) != 0); // €
}

// DejaVu Sans is the last fallback of the other families. It must have each character that the
// keyboard layouts type, in each size.
void test_each_typed_character_is_in_the_latin_fonts_of_dejavu_sans(void) {
    const std::set<uint32_t> typed = typedCodePoints();
    const std::vector<std::string> fonts = fontNames(readFile(kFontsHeader), "dejavu", true);
    TEST_ASSERT_TRUE_MESSAGE(fonts.size() >= 15, "scribe_fonts.h declares too few Latin fonts of DejaVu Sans");
    for (const std::string& name : fonts) {
        testCharactersInFont(typed, name);
    }
}

// fonts.cpp pairs each font of ASCII with the Latin font of the same family at the nearest
// size. Each size of the editor needs its Latin font, or the accent is too large or too small.
void test_each_editor_font_has_a_latin_font(void) {
    const std::string header = readFile(kFontsHeader);
    TEST_ASSERT_TRUE_MESSAGE(header.size() > 100, kFontsHeader);
    for (const char* family : {"montserrat", "dejavu", "ubuntu"}) {
        const std::vector<std::string> ascii_fonts = fontNames(header, family, false);
        const std::vector<std::string> latin_fonts = fontNames(header, family, true);
        TEST_ASSERT_TRUE_MESSAGE(ascii_fonts.size() >= 15, "scribe_fonts.h declares too few fonts");
        for (const std::string& name : ascii_fonts) {
            bool found = false;
            for (const std::string& latin : latin_fonts) {
                found = found || latin == name + "_latin";
            }
            if (!found) {
                char message[160];
                std::snprintf(message, sizeof(message), "scribe_fonts.h does not declare %s_latin. %s", name.c_str(),
                              kGenerate);
                TEST_FAIL_MESSAGE(message);
            }
        }
    }
}

void test_each_latin_font_has_the_latin_letters(void) {
    std::set<uint32_t> letters;
    for (uint32_t cp = kLatinFirst; cp <= kLatinLast; ++cp) {
        letters.insert(cp);
    }
    const std::string header = readFile(kFontsHeader);
    for (const char* family : {"montserrat", "dejavu", "ubuntu"}) {
        for (const std::string& name : fontNames(header, family, true)) {
            testCharactersInFont(letters, name);
        }
    }
}

// The list of the setting "Font size" and Left and Right on its row give the sizes of the table
// of the first family (Theme::getEditorFontSize() and Theme::stepEditorFontSize() in fonts.cpp).
// Each family must have the same sizes from the smallest, or a text of another family shows in
// another size than the setting says.
void test_each_family_has_the_sizes_of_the_editor_from_the_smallest(void) {
    const std::string manifest = readFile(kFontsManifest);
    std::vector<int> sizes_of_the_editor;
    for (const char* family : {"montserrat", "dejavu", "ubuntu"}) {
        const std::vector<int> sizes = fontSizes(manifest, family);
        TEST_ASSERT_TRUE_MESSAGE(sizes.size() >= 15, "scribe_fonts_manifest.c has too few fonts of a family");
        for (size_t i = 1; i < sizes.size(); ++i) {
            TEST_ASSERT_TRUE_MESSAGE(sizes[i - 1] < sizes[i], "the table of a family does not start at the smallest size");
        }
        if (sizes_of_the_editor.empty()) {
            sizes_of_the_editor = sizes;
        } else {
            TEST_ASSERT_TRUE_MESSAGE(sizes == sizes_of_the_editor, "the families do not have the same sizes");
        }
    }
}

int main(void) {
    UNITY_BEGIN();
    RUN_TEST(test_the_keyboard_layouts_type_characters_outside_ascii);
    RUN_TEST(test_each_typed_character_is_in_the_latin_fonts_of_dejavu_sans);
    RUN_TEST(test_each_editor_font_has_a_latin_font);
    RUN_TEST(test_each_latin_font_has_the_latin_letters);
    RUN_TEST(test_each_family_has_the_sizes_of_the_editor_from_the_smallest);
    return UNITY_END();
}
