#include "function_registry.h"

#include <map>

#include "../win32/win32_bridge.h"
#include "machine_state.h"

namespace pes17::execution {

namespace {

std::map<std::uint32_t, RecompiledFunction>& Table() {
    static std::map<std::uint32_t, RecompiledFunction> table;
    return table;
}

} // namespace

bool RegisterRecompiledFunction(std::uint32_t address, RecompiledFunction function) {
    if (!function) return false;
    auto& table = Table();
    const auto [it, inserted] = table.emplace(address, function);
    if (!inserted) return it->second == function;
    return true;
}

RecompiledFunction FindRecompiledFunction(std::uint32_t address) {
    const auto& table = Table();
    const auto it = table.find(address);
    return it == table.end() ? nullptr : it->second;
}

bool DispatchCall(MachineState& state, std::uint32_t target) {
    // A Win32 import thunk updates EAX/EDX/ESP itself and returns true.
    if (DispatchWin32Thunk(state, target)) return true;

    const RecompiledFunction function = FindRecompiledFunction(target);
    if (!function) return false;
    return function(state);
}

} // namespace pes17::execution
