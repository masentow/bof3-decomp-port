// The core tests' one assertion: CHECK records a failure with its line and carries on.
#pragma once

#include <cstdio>

namespace bof3::test {

inline int g_failures = 0;

inline void Check(bool ok, const char* what, const char* file, int line) {
    if (ok) {
        return;
    }
    std::fprintf(stderr, "%s:%d: FAILED: %s\n", file, line, what);
    ++g_failures;
}

// Each test group: synthetic inputs only, no game data.
void TestPsxExe();
void TestProgramImages();
void TestStaticHandlers();
void TestDiscSources();
void TestOptions();

}  // namespace bof3::test

#define CHECK(expr) ::bof3::test::Check((expr), #expr, __FILE__, __LINE__)
