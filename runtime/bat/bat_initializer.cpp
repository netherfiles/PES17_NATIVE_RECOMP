#include "bat_initializer.h"

#include <algorithm>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <system_error>

namespace fs = std::filesystem;
namespace pes17::bat {

namespace {

std::string trim(const std::string& s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

std::string lower(const std::string& s) {
    std::string r = s;
    for (char& c : r) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return r;
}

std::string firstToken(const std::string& line) {
    std::istringstream iss(line);
    std::string t;
    iss >> t;
    // strip leading @
    if (!t.empty() && t[0] == '@') t.erase(0, 1);
    return lower(t);
}

bool startsWith(const std::string& s, const std::string& p) {
    return s.rfind(p, 0) == 0;
}

std::string joinPath(const std::string& base, const std::string& rel) {
    if (rel.empty()) return base;
    fs::path p(base);
    p /= rel;
    return p.string();
}

} // namespace

std::string resolveBatDirectory(const std::string& batPath) {
    if (batPath.empty()) return ".";
    fs::path p(batPath);
    if (p.has_parent_path()) return p.parent_path().string();
    return ".";
}

BatOperation classifyOperation(const std::string& line) {
    BatOperation op;
    op.raw = line;
    std::string t = trim(line);
    if (t.empty()) { op.command = ""; return op; }
    if (t[0] == ':' || t[0] == ';') { op.command = "label"; op.essential = false; return op; }
    if (t[0] == 'R' && t[1] == 'E' && t[2] == 'M') { // REM
        // case-insensitive check
    }
    std::string cmd = firstToken(t);
    // handle REM case-insensitively
    if (lower(t).rfind("rem ", 0) == 0 || lower(t) == "rem") { cmd = "rem"; }
    op.command = cmd;

    // Windows-specific dangerous/irrelevant commands
    static const char* winSpecific[] = {
        "taskkill", "tasklist", "sc", "net", "reg", "regedit", "regsvr32",
        "services.msc", "powercfg", "bcdedit", "sfc", "dism", "shutdown",
        "explorer", "cmd", "pause", "cls"
    };
    for (const char* w : winSpecific) {
        if (cmd == w) { op.windowsSpecific = true; }
    }
    // "start" may launch the game: treat as essential launch, not discardable.
    if (cmd == "start") {
        std::string lowline = lower(t);
        if (lowline.find("pes2017") != std::string::npos || lowline.find(".exe") != std::string::npos) {
            op.windowsSpecific = false;
            op.essential = true;
            op.safeOnAndroid = true;
            op.adapted = "adapt: launch game via start (record only, no direct exec)";
        } else {
            op.windowsSpecific = true;
        }
    }

    // Essential safe commands
    if (cmd == "cd" || cmd == "chdir" || cmd == "pushd" || cmd == "popd") {
        op.essential = true; op.safeOnAndroid = true;
        op.adapted = "adapt: set working directory (chdir) on Android";
    } else if (cmd == "set") {
        op.essential = true; op.safeOnAndroid = true;
        op.adapted = "adapt: set environment variable";
    } else if (cmd == "mkdir" || cmd == "md") {
        op.essential = true; op.safeOnAndroid = true;
        op.adapted = "adapt: create directory";
    } else if (cmd == "copy" || cmd == "xcopy" || cmd == "robocopy") {
        op.essential = true; op.safeOnAndroid = true;
        op.adapted = "adapt: copy files";
    } else if (cmd == "if" || cmd == "goto" || cmd == "call" || cmd == "echo") {
        op.essential = true; op.safeOnAndroid = true;
        op.adapted = "adapt: control flow / logging";
    } else if (cmd == "exit" || cmd == "exit /b") {
        op.essential = true; op.safeOnAndroid = true;
        op.adapted = "adapt: end script";
    } else if (cmd == "pes2017.exe" || cmd == "pes2017" || startsWith(cmd, "pes")) {
        op.essential = true; op.safeOnAndroid = true;
        op.adapted = "adapt: launch PES2017.exe (record only, no direct exec)";
    }

    if (op.windowsSpecific) {
        op.safeOnAndroid = false;
        op.adapted = "skip: Windows-specific optimization (" + cmd + ")";
    }
    if (cmd == "rem" || cmd.empty() || cmd == "label") {
        op.essential = false; op.safeOnAndroid = true;
        op.adapted = "comment/label";
    }
    return op;
}

BatPlan parseBatContent(const std::string& content, const std::string& sourcePath,
                       const std::string& baseDirectory) {
    BatPlan plan;
    plan.sourcePath = sourcePath;
    plan.baseDirectory = baseDirectory.empty() ? resolveBatDirectory(sourcePath) : baseDirectory;
    // detect mode from filename
    std::string low = lower(sourcePath);
    if (low.find("optimiz") != std::string::npos) plan.mode = BatMode::Optimization;
    else if (low.find("normal") != std::string::npos) plan.mode = BatMode::Normal;
    else plan.mode = BatMode::Unknown;

    std::istringstream in(content);
    std::string line;
    while (std::getline(in, line)) {
        BatOperation op = classifyOperation(line);
        if (op.command.empty() && trim(line).empty()) continue;
        plan.operations.push_back(op);
        if (op.essential) plan.essentialOps.push_back(trim(line));
        if (op.windowsSpecific) plan.skippedOps.push_back(trim(line));
        if (op.safeOnAndroid && op.adapted.find("adapt:") == 0) plan.adaptedOps.push_back(op.adapted);
    }

    // working directory: base/pesdata
    plan.workingDirectory = joinPath(plan.baseDirectory, "pesdata");
    plan.executable = "PES2017.exe";

    // detect cd pesdata from ops (already captured)
    return plan;
}

BatPlan loadBatFile(const std::string& batPath) {
    BatPlan plan;
    std::ifstream f(batPath);
    if (!f) {
        plan.errors.push_back("cannot open bat file: " + batPath);
        plan.baseDirectory = resolveBatDirectory(batPath);
        plan.workingDirectory = joinPath(plan.baseDirectory, "pesdata");
        plan.executable = "PES2017.exe";
        return plan;
    }
    std::ostringstream ss;
    ss << f.rdbuf();
    return parseBatContent(ss.str(), batPath, resolveBatDirectory(batPath));
}

bool prepareWorkingDirectory(const BatPlan& plan, std::string* errorOut) {
    std::error_code ec;
    if (!fs::exists(plan.workingDirectory)) {
        if (errorOut) *errorOut = "working directory does not exist: " + plan.workingDirectory;
        return false;
    }
    if (!fs::is_directory(plan.workingDirectory)) {
        if (errorOut) *errorOut = "working path is not a directory: " + plan.workingDirectory;
        return false;
    }
    fs::current_path(plan.workingDirectory, ec);
    if (ec) {
        if (errorOut) *errorOut = "chdir failed: " + ec.message();
        return false;
    }
    return true;
}

std::string buildLaunchCommand(const BatPlan& plan) {
    std::ostringstream ss;
    ss << "\"" << joinPath(plan.workingDirectory, plan.executable) << "\"";
    return ss.str();
}

std::string renderReport(const BatPlan& plan) {
    std::ostringstream ss;
    ss << "BAT INITIALIZER REPORT\n";
    ss << "mode: ";
    switch (plan.mode) {
        case BatMode::Normal: ss << "NORMAL\n"; break;
        case BatMode::Optimization: ss << "OPTIMIZATION\n"; break;
        default: ss << "UNKNOWN\n"; break;
    }
    ss << "baseDirectory: " << plan.baseDirectory << "\n";
    ss << "workingDirectory: " << plan.workingDirectory << "\n";
    ss << "executable: " << plan.executable << "\n";
    ss << "operations: " << plan.operations.size() << "\n";
    ss << "essential: " << plan.essentialOps.size() << "\n";
    ss << "skipped(windows): " << plan.skippedOps.size() << "\n";
    ss << "adapted: " << plan.adaptedOps.size() << "\n";
    for (const auto& e : plan.errors) ss << "error: " << e << "\n";
    ss << "launch: " << buildLaunchCommand(plan) << "\n";
    return ss.str();
}

} // namespace pes17::bat