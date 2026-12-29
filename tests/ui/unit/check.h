/*
 * SPDX-FileCopyrightText: 2026 Hopstone contributors
 *
 * SPDX-License-Identifier: GPL-3.0-only
 */

#pragma once

#include <exception>
#include <iostream>
#include <string>
#include <vector>

namespace check {

struct Test {
    const char* name;
    void (*run)();
};

inline std::vector<Test>& tests() {
    static std::vector<Test> all;
    return all;
}

inline int& failures() {
    static int count = 0;
    return count;
}

struct Register {
    Register(const char* name, void (*run)()) {
        tests().push_back({name, run});
    }
};

inline void report(const char* file, int line, const std::string& what) {
    ++failures();
    std::cerr << file << ":" << line << ": " << what << "\n";
}

template <typename Left, typename Right>
void equal(const Left& left, const Right& right, const char* file, int line, const char* text) {
    if (!(left == right)) {
        std::cerr << "  got:  " << left << "\n  want: " << right << "\n";
        report(file, line, text);
    }
}

inline int run_all() {
    for (const auto& test : tests()) {
        const int before = failures();
        try {
            test.run();
        }
        catch (const std::exception& error) {
            report(test.name, 0, error.what());
        }
        std::cout << (failures() == before ? "ok   " : "FAIL ") << test.name << "\n";
    }
    return failures() == 0 ? 0 : 1;
}

} // namespace check

#define TEST(name)                                                                                           \
    static void name();                                                                                      \
    static const check::Register register_##name(#name, name);                                               \
    static void name()
#define CHECK(condition)                                                                                     \
    do {                                                                                                     \
        if (!(condition)) {                                                                                  \
            check::report(__FILE__, __LINE__, #condition);                                                   \
        }                                                                                                    \
    } while (false)
#define CHECK_EQ(left, right) check::equal((left), (right), __FILE__, __LINE__, #left " == " #right)
