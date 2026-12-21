// SPDX-License-Identifier: MIT
// Minimal test runner shared by the PERCUSSION LAB test programs (no JUCE).
// Run all cases, or one case by name: <program> <case>. Exit code 1 if any case fails.
#pragma once
#include <cstdlib>
#include <cstring>
#include <iostream>
#include <stdexcept>
#include <string>
#if defined(_MSC_VER)
#include <crtdbg.h>
#include <stdlib.h>
#endif

namespace ei::perc::test {
struct Case {
    const char* name;
    void (*run)();
};

inline void check(bool valid, const std::string& message) {
    if (!valid) throw std::runtime_error(message);
}

// A failed CRT check (for example a vector index out of range in a Debug build) ends the program
// with a message on stderr and a non-zero exit code, instead of opening a dialog on the desktop.
inline void reportCrtFailuresToConsole() {
#if defined(_MSC_VER)
    _set_abort_behavior(0, _WRITE_ABORT_MSG | _CALL_REPORTFAULT);
    for (int kind : {_CRT_WARN, _CRT_ERROR, _CRT_ASSERT}) {
        _CrtSetReportMode(kind, _CRTDBG_MODE_FILE);
        _CrtSetReportFile(kind, _CRTDBG_FILE_STDERR);
        (void) kind; // the two calls above compile to nothing in Release builds
    }
#endif
}

template <std::size_t N>
int runCases(const Case (&cases)[N], int argc, char** argv) {
    reportCrtFailuresToConsole();
    const bool headless = argc > 1 && std::strcmp(argv[1], "--headless") == 0;
    const char* only = argc > 1 && !headless ? argv[1] : nullptr;
    int ran = 0, failed = 0;
    for (const auto& c : cases) {
        if (headless && (std::strcmp(c.name, "typed_value_in_a_window") == 0 || std::strcmp(c.name, "opens_its_window") == 0)) {
            std::cout << "DEFERRED native window required: " << c.name << '\n';
            continue;
        }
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
