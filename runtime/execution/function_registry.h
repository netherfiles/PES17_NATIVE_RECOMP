#pragma once

#include <cstdint>

namespace pes17::execution {

class MachineState;

using RecompiledFunction = bool (*)(MachineState&);

// Registers a recompiled function so CALL instructions can reach it.
// Returns false when the address is already taken by a different function.
bool RegisterRecompiledFunction(std::uint32_t address, RecompiledFunction function);

RecompiledFunction FindRecompiledFunction(std::uint32_t address);

// Dispatches a guest CALL target: Win32 import thunk first, then a recompiled
// function. Returns false when the target is unknown (the caller then fails).
bool DispatchCall(MachineState& state, std::uint32_t target);

} // namespace pes17::execution
