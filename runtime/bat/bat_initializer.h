#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace pes17::bat {

enum class BatMode {
    Normal,
    Optimization,
    Unknown
};

struct BatOperation {
    std::string raw;
    std::string command;   // first token, lowercased
    bool essential = false;
    bool windowsSpecific = false;
    bool safeOnAndroid = false;
    std::string adapted;   // description of adapted action (if any)
};

struct BatPlan {
    BatMode mode = BatMode::Unknown;
    std::string sourcePath;
    std::string baseDirectory;   // %~dp0 resolved
    std::string workingDirectory; // base + pesdata (or base)
    std::string executable;      // PES2017.exe
    std::vector<BatOperation> operations;
    std::vector<std::string> essentialOps;
    std::vector<std::string> skippedOps;
    std::vector<std::string> adaptedOps;
    std::vector<std::string> errors;
};

// Resolve "%~dp0"-style directory from a BAT path (directory containing the BAT).
std::string resolveBatDirectory(const std::string& batPath);

// Classify a single BAT line.
BatOperation classifyOperation(const std::string& line);

// Parse a BAT file content into a plan. baseDirectory overrides %~dp0.
BatPlan parseBatContent(const std::string& content, const std::string& sourcePath,
                       const std::string& baseDirectory);

// Load and parse a BAT file from disk.
BatPlan loadBatFile(const std::string& batPath);

// Prepare the working directory (create pesdata if needed, chdir). Returns success.
bool prepareWorkingDirectory(const BatPlan& plan, std::string* errorOut = nullptr);

// Build the launch command line without executing it.
std::string buildLaunchCommand(const BatPlan& plan);

// Human readable report.
std::string renderReport(const BatPlan& plan);

} // namespace pes17::bat