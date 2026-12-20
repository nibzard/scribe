// Standalone matched editor workload. Measure edits separately from loading and navigation.
#include "editor_core.h"
#include <algorithm>
#include <chrono>
#include <cstdio>
#include <vector>

static void measure(const char* label, const std::string& text, size_t position, bool hold) {
    std::vector<long long> samples;
    for (int run = 0; run < 7; ++run) {
        EditorCore editor;
        editor.load(text);
        editor.moveCursor(position);
        EditorSnapshot snapshot;
        const auto start = std::chrono::steady_clock::now();
        for (int i = 0; i < 500; ++i) {
            if (hold && i % 100 == 0) snapshot = editor.createSnapshot("bench");
            editor.insert("x");
        }
        samples.push_back(std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - start).count());
    }
    std::sort(samples.begin(), samples.end());
    printf("%s: %lld us median per 500 edits\n", label, samples[3]);
}

int main() {
    measure("short word", std::string(1000, 'x'), 1000, false);
    measure("long word", std::string(100000, 'x'), 100000, false);
    std::string paragraphs;
    for (int i = 0; i < 2000; ++i) paragraphs += "A paragraph with punctuation and multilingual text.\n";
    measure("paragraph end", paragraphs, paragraphs.size() - 1, false);
    measure("near start", paragraphs, 1, false);
    measure("held snapshot", paragraphs, paragraphs.size(), true);
}
