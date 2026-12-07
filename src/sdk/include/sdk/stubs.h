// SDK calls the port does not implement yet: each logs one line on its first call, and the
// calls are counted and listed at exit.
#pragma once

#include <cstdint>

namespace bof3 {

void Stub(const char* name);
void ReportStubs();

// Registers the callback Exec() uses to run a child PS-X EXE (such as LOGO.EXE) natively.
void SetExecHandler(void (*handler)(std::uint32_t pc0));

}  // namespace bof3
