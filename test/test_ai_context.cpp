#include <unity.h>
#include "../components/scribe_services/ai_context.h"

using namespace ai_context;
void setUp() {}
void tearDown() {}

void test_only_the_chosen_text_is_in_the_request() {
    const std::string text = "private\nčaj 世界\nprivate";
    std::string input;
    auto r = range(text, Scope::Paragraph, 9, 0, 0);
    TEST_ASSERT_EQUAL(2, words(text, r));
    TEST_ASSERT_TRUE(build("Rewrite", text, r, input));
    TEST_ASSERT_EQUAL_STRING("Rewrite\n# TEXT\nčaj 世界", input.c_str());
    r = range(text, Scope::Selection, 12, 8, 12);
    TEST_ASSERT_TRUE(build("Rewrite", text, r, input));
    TEST_ASSERT_EQUAL_STRING("Rewrite\n# TEXT\nčaj", input.c_str());
    TEST_ASSERT_TRUE(build("Rewrite", text, range(text, Scope::Prompt, 0, 0, 0), input));
    TEST_ASSERT_EQUAL_STRING("Rewrite", input.c_str());
}

void test_empty_lines_do_not_include_neighbors() {
    const std::string text = "\nsecret\n\nprivate\n";
    for (size_t pos : {size_t(0), size_t(8), text.size()}) {
        TEST_ASSERT_EQUAL(0, range(text, Scope::Paragraph, pos, 0, 0).length);
    }
}

void test_oversize_or_invalid_context_is_never_partially_sent() {
    std::string input;
    const std::string text(kMaxContext + 1, 'a');
    TEST_ASSERT_TRUE(build("p", text, {1, kMaxContext}, input));
    TEST_ASSERT_FALSE(build("p", text, range(text, Scope::Manuscript, 0, 0, 0), input));
    TEST_ASSERT_TRUE(input.empty());
    TEST_ASSERT_FALSE(build(std::string(kMaxPrompt + 1, 'b'), text, {0, 0}, input));
    TEST_ASSERT_FALSE(build("p", text, {text.size(), 1}, input));
    TEST_ASSERT_FALSE(build("p", std::string("a\0b", 3), {0, 3}, input));
}

void test_reversed_or_out_of_bounds_ranges_are_safe() {
    const std::string text = "hello world";
    const Range reversed = range(text, Scope::Selection, 0, 8, 3);
    TEST_ASSERT_EQUAL(8, reversed.start);
    TEST_ASSERT_EQUAL(0, reversed.length);
    const Range oob = range(text, Scope::Selection, 0, 100, 200);
    TEST_ASSERT_EQUAL(text.size(), oob.start);
    TEST_ASSERT_EQUAL(0, oob.length);
    TEST_ASSERT_EQUAL(2, words(text, {0, 1000}));
    TEST_ASSERT_EQUAL(0, words(text, {1000, 10}));
}

int main() {
    UNITY_BEGIN();
    RUN_TEST(test_only_the_chosen_text_is_in_the_request);
    RUN_TEST(test_empty_lines_do_not_include_neighbors);
    RUN_TEST(test_oversize_or_invalid_context_is_never_partially_sent);
    RUN_TEST(test_reversed_or_out_of_bounds_ranges_are_safe);
    return UNITY_END();
}
