#include "runtime/bat/bat_initializer.h"
#include <cassert>
#include <iostream>

int main() {
    using namespace pes17::bat;
    const char* content = R"BAT(@echo off
cd /d "%~dp0"
cd pesdata
set PESDIR=%CD%
if not exist saves mkdir saves
taskkill /f /im pes2017.exe
reg add HKCU\Software\PES /v x /t REG_SZ /d 1
PES2017.exe
)BAT";
    BatPlan plan = parseBatContent(content, "1-PES 2017 - NORMAL.bat", "/tmp/game");
    assert(plan.mode == BatMode::Normal);
    assert(plan.baseDirectory == "/tmp/game");
    assert(plan.workingDirectory.find("pesdata") != std::string::npos);
    assert(plan.executable == "PES2017.exe");
    // taskkill/reg are windows-specific skipped
    bool hasSkip = false;
    for (auto& o : plan.operations) if (o.windowsSpecific) hasSkip = true;
    assert(hasSkip);
    // essential includes cd
    assert(!plan.essentialOps.empty());
    // prepareWorkingDirectory
    std::string err;
    bool ok = prepareWorkingDirectory(plan, &err);
    assert(ok);
    std::cout << renderReport(plan) << "\n";
    std::cout << "BAT TEST PASS\n";
    return 0;
}