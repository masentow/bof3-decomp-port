// Dynamic keyboard remapping (hot-reloaded from keybindings.json) plus gamepad passthrough.
#pragma once

#include <filesystem>

namespace bof3 {

// Ensures `file` exists with defaults, loads it, and prepares per-frame pad updates.
void InstallInputState(std::filesystem::path file);

// Checks `keybindings.json` for edits and publishes port 0's PS1 controller frame to PsyZ.
void PollInputState();

}  // namespace bof3
