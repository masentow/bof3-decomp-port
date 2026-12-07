// The core test runner: maps RAM at its PS1 address, then runs every group.
#include "core/address_space.h"
#include "os/memory.h"

#include "check.h"

#include <cstdio>

int main() {
    if (!bof3::os::MapFixed(bof3::kRamBase, bof3::kRamSize, "main RAM")) {
        return 1;
    }

    bof3::test::TestPsxExe();
    bof3::test::TestProgramImages();
    bof3::test::TestStaticHandlers();
    bof3::test::TestDiscSources();
    bof3::test::TestOptions();

    if (bof3::test::g_failures != 0) {
        return 1;
    }
    std::printf("core tests: all passed\n");
    return 0;
}
