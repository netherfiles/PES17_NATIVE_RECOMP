#include <cstdint>
#include <cmath>
#include <utility>
#include "runtime/execution/bit_cast_compat.h"
#include "runtime/execution/machine_state.h"
#include "runtime/execution/alu_helpers.h"
#include "runtime/execution/function_registry.h"
#include "runtime/win32/win32_bridge.h"

bool pes17_fn_033743bc(pes17::execution::MachineState& state) {
    goto block_033743bc;

block_033743bc: {
        // 0x033743bc lea eax, [ecx + 0x18]
        state.reg(pes17::ir::Register::EAX) = static_cast<std::uint32_t>((state.reg(pes17::ir::Register::ECX) + 0x18u));
        // 0x033743bf ret
        const auto retaddr_033743bf_1 = state.memory.read32(state.reg(pes17::ir::Register::ESP));
        if (!retaddr_033743bf_1) return false;
        state.reg(pes17::ir::Register::ESP) += 4u;
        return true;
    }

    return false;
}

namespace {
const bool pes17_registered_pes17_fn_033743bc =
    pes17::execution::RegisterRecompiledFunction(0x033743bcu, &pes17_fn_033743bc);
} // namespace
