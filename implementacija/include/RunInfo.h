#pragma once

#include <string>

struct MachineInfo {
    std::string hostname;
    std::string cpu;
    int         physicalCores = 0;
    int         logicalCores = 0;
    double      ramGiB = 0.0;
    std::string gpu;   // svi graficki adapteri, odvojeni sa " | "
    std::string os;
};

struct BuildInfo {
    std::string gitCommit;   // "nepoznato" ako git nije bio dostupan pri buildu
    bool        gitDirty = false;
    std::string compiler;
    std::string flags;
    std::string buildType;
};

MachineInfo detectMachine();
BuildInfo   buildInfo();

// Lokalno vrijeme, ISO 8601 bez vremenske zone: 2026-11-10T21:05:33
std::string localTimestamp();
