// SPDX-License-Identifier: MIT
// Minimal test runner shared by the PERCUSSION LAB test programs (no JUCE).
// Run all cases, or one case by name: <program> <case>. Exit code 1 if any case fails.
#pragma once
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>

namespace ei::perc::test {
struct Case {
    const char* name;
    void (*run)();
};

inline void check(bool valid, const std::string& message) {
    if (!valid) throw std::runtime_error(message);
}

template <std::size_t N>
int runCases(const Case (&cases)[N], int argc, char** argv) {
    const char* only = argc > 1 ? argv[1] : nullptr;
    int ran = 0, failed = 0;
    for (const auto& c : cases) {
        if (only && std::strcmp(only, c.name) != 0) continue;
        ++ran;
        try {
            c.run();
            std::cout << "PASS " << c.name << '\n';
        } catch (const std::exception& e) {
            ++failed;
            std::cout << "FAIL " << c.name << ": " << e.what() << '\n';
        }
    }
    if (ran == 0) {
        std::cout << "FAIL no case named " << (only ? only : "") << '\n';
        return EXIT_FAILURE;
    }
    std::cout << ran - failed << " of " << ran << " cases passed\n";
    return failed == 0 ? EXIT_SUCCESS : EXIT_FAILURE;
}
}
