#include "runtime/bat/bat_initializer.h"
#include <cassert>
#include <filesystem>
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
start "" "PES2017.exe"
)BAT";
    std::filesystem::create_directories("/tmp/game/pesdata");
    BatPlan plan = parseBatContent(content, "1-PES 2017 - NORMAL.bat", "/tmp/game");
    assert(plan.mode == BatMode::Normal);
    assert(plan.baseDirectory == "/tmp/game");
    assert(plan.workingDirectory.find("pesdata") != std::string::npos);
    assert(plan.executable == "PES2017.exe");
    bool hasStartLaunch = false;
    for (auto& o : plan.operations) if (o.command == "start" && o.essential) hasStartLaunch = true;
    assert(hasStartLaunch);
    bool hasSkip = false;
    for (auto& o : plan.operations) if (o.windowsSpecific) hasSkip = true;
    assert(hasSkip);
    assert(!plan.essentialOps.empty());
    std::string err;
    bool ok = prepareWorkingDirectory(plan, &err);
    assert(ok);
    // missing directory should fail
    BatPlan plan2 = parseBatContent(content, "x.bat", "/tmp/nonexistent_xyz");
    std::string err2;
    bool ok2 = prepareWorkingDirectory(plan2, &err2);
    assert(!ok2);
    assert(!err2.empty());
    std::cout << renderReport(plan) << "\n";
    // Optimization BAT sample
    const char* optContent = R"BAT(@echo off
cd /d "%~dp0"
cd pesdata
start "" "PES2017.exe"
taskkill /f /im chrome.exe
del /q %temp%\*
)BAT";
    std::filesystem::create_directories("/tmp/opt/pesdata");
    BatPlan optPlan = parseBatContent(optContent, "2-PES 2017 - OPTIMIZACION.bat", "/tmp/opt");
    assert(optPlan.mode == BatMode::Optimization);
    bool hasSkipOpt = false;
    for (auto& o : optPlan.operations) if (o.windowsSpecific) hasSkipOpt = true;
    assert(hasSkipOpt);
    std::cout << renderReport(optPlan) << "\n";
    std::cout << "BAT TEST PASS\n";
    return 0;
}