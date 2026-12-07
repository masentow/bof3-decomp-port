// SDK calls the port does not implement yet: each logs one line on its first call, and the
// calls are counted and listed at exit.
#pragma once

#include <span>

namespace bof3 {

struct StubHit {
    const char* name;
    unsigned long calls;
};

void Stub(const char* name);
void ReportStubs();

// The stubs called so far, in first-call order.
std::span<const StubHit> StubHits();

}  // namespace bof3
