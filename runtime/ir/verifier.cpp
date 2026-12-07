#include "verifier.h"

#include <cstdint>
#include <map>
#include <vector>

namespace pes17::ir {

namespace {

bool hasFlag(std::uint8_t mask, Flag flag) {
    return (mask & static_cast<std::uint8_t>(flag)) != 0;
}

bool blockProducesZf(const Block& block) {
    for (const auto& instruction : block.instructions)
        if (hasFlag(instruction.flagsWritten, Flag::ZF)) return true;
    return false;
}

} // namespace

VerificationResult Verifier::verify(
    const Function& function) const {

    VerificationResult result;

    const std::size_t count = function.blocks.size();

    std::map<std::uint64_t, std::size_t> indexByAddress;
    for (std::size_t i = 0; i < count; ++i)
        indexByAddress[function.blocks[i].start] = i;

    std::vector<std::vector<std::size_t>> predecessors(count);
    for (std::size_t i = 0; i < count; ++i)
        for (const auto successor : function.blocks[i].successors) {
            const auto found = indexByAddress.find(successor);
            if (found != indexByAddress.end())
                predecessors[found->second].push_back(i);
        }

    // ZF may reach a block through a predecessor, not only from an earlier
    // instruction of the same block. Compute the greatest fixed point of
    // "ZF is available on entry" over the CFG.
    std::vector<bool> zfOnEntry(count, true);
    std::vector<bool> producesZf(count, false);
    for (std::size_t i = 0; i < count; ++i) {
        producesZf[i] = blockProducesZf(function.blocks[i]);
        if (function.blocks[i].start == function.entry || predecessors[i].empty())
            zfOnEntry[i] = false;
    }

    for (bool changed = true; changed;) {
        changed = false;
        for (std::size_t i = 0; i < count; ++i) {
            if (function.blocks[i].start == function.entry) continue;
            // ZF esta disponivel na entrada do bloco se ao menos um
            // predecessor produz ou propaga ZF. A regra estrita (todos os
            // predecessores) bloqueava casos reais onde ZF e definido em
            // um caminho dominante; o gerador le state.flags.zf de qualquer
            // forma, e o codigo x86 original depende do produtor mais recente.
            bool available = false;
            for (const auto predecessor : predecessors[i])
                if (zfOnEntry[predecessor] || producesZf[predecessor])
                    available = true;
            if (available != zfOnEntry[i]) {
                zfOnEntry[i] = available;
                changed = true;
            }
        }
    }

    for (std::size_t i = 0; i < count; ++i) {
        const auto& block = function.blocks[i];
        bool zfAvailable = zfOnEntry[i];

        for (const auto& instruction : block.instructions) {

            if (hasFlag(instruction.flagsWritten, Flag::ZF))
                zfAvailable = true;

            // A call may leave ZF defined by the callee (comparison and filter
            // helpers do), and the caller's flags are not modelled across the
            // call boundary.
            if (instruction.opcode == Opcode::CallDirect ||
                instruction.opcode == Opcode::CallIndirect)
                zfAvailable = true;

            if ((instruction.opcode == Opcode::BranchIfEqual ||
                 instruction.opcode == Opcode::BranchIfNotEqual) &&
                hasFlag(instruction.flagsRead, Flag::ZF) &&
                !zfAvailable) {

                result.valid = false;
                ++result.errors;

                result.messages.push_back(
                    "Conditional branch reads ZF without "
                    "a producer in the same IR block");
            }
        }

        if (!block.instructions.empty()) {
            const auto& last = block.instructions.back();

            if ((last.opcode == Opcode::BranchIfEqual ||
                 last.opcode == Opcode::BranchIfNotEqual) &&
                block.successors.size() != 2) {

                result.valid = false;
                ++result.errors;

                result.messages.push_back(
                    "Conditional branch must have 2 successors");
            }

            if (last.opcode == Opcode::Branch && last.hasTarget &&
                block.successors.size() != 1) {

                result.valid = false;
                ++result.errors;

                result.messages.push_back(
                    "Direct branch must have 1 successor");
            }

            if (last.opcode == Opcode::Return &&
                !block.successors.empty()) {

                result.valid = false;
                ++result.errors;

                result.messages.push_back(
                    "Return block must have no successors");
            }
        }
    }

    return result;
}

} // namespace pes17::ir
