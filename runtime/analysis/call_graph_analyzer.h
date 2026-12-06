#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "call_graph.h"
#include "function_analyzer.h"
#include "../pe/pe_image.h"

namespace pes17::analysis {

class CallGraphAnalyzer {
public:
    CallGraphAnalyzer(
        const PeImage& image,
        const FunctionAnalyzer& analyzer);

    CallGraph analyze(
        std::uint64_t root,
        std::size_t maxDepth = 3,
        std::size_t maxFunctions = 256) const;

    // Same traversal, but seeded with several entry points at depth 0 (entry
    // point plus every named export, for instance). Useful when the entry
    // point is a packed stub and the real code is only reachable from exports.
    CallGraph analyzeRoots(
        const std::vector<std::uint64_t>& roots,
        std::size_t maxDepth = 64,
        std::size_t maxFunctions = 4096) const;

private:
    bool isMapped(std::uint64_t address) const;

    const PeImage& image_;
    const FunctionAnalyzer& analyzer_;
};

}
