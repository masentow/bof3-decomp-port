// Synthetic program images: retail bytes, hashes, loads and calls through PS1 addresses.
#include "images.h"

#include "core/address_space.h"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace bof3::test {

namespace {

constexpr std::uint32_t kFnvOffsetBasis = 0x811C9DC5U;
constexpr std::uint32_t kFnvPrime = 0x01000193U;
constexpr std::uint8_t kByteStep = 7;

}  // namespace

std::vector<std::uint8_t> RetailCode(std::uint8_t seed, std::uint32_t count) {
    std::vector<std::uint8_t> code(static_cast<std::size_t>(count) * kFunctionSize);
    std::uint8_t byte = seed;
    for (std::uint8_t& out : code) {
        out = byte;
        byte = static_cast<std::uint8_t>(byte + kByteStep);
    }
    return code;
}

std::uint32_t HashOf(const std::vector<std::uint8_t>& code, std::uint32_t index) {
    std::uint32_t hash = kFnvOffsetBasis;
    for (std::uint32_t i = 0; i < kFunctionSize; ++i) {
        hash = (hash ^ code[(index * kFunctionSize) + i]) * kFnvPrime;
    }
    return hash;
}

const void* NoBody(std::uint32_t address) {
    return reinterpret_cast<const void*>(static_cast<std::uintptr_t>(address));
}

void Load(const std::vector<std::uint8_t>& code) {
    std::memcpy(HostPointer(kWindow), code.data(), code.size());
}

int CallAt(std::uint32_t address) {
    return reinterpret_cast<int (*)()>(static_cast<std::uintptr_t>(address))();
}

int ExitStatusOfCall(std::uint32_t address) {
    const pid_t child = fork();
    if (child == 0) {
        const int null = open("/dev/null", O_WRONLY);
        dup2(null, STDERR_FILENO);
        CallAt(address);
        _exit(0);
    }

    int status = 0;
    waitpid(child, &status, 0);
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

}  // namespace bof3::test
