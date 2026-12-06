// SDK calls the port does not implement yet: each logs one line on its first call, and the
// calls are counted and listed at exit.
#pragma once

namespace bof3 {

void Stub(const char* name);
void ReportStubs();

}  // namespace bof3
