#include "RunInfo.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <set>
#include <thread>

#include "fluid_build_info.h"

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <intrin.h>
#include <vector>
#else
#include <fstream>
#include <sys/utsname.h>
#include <unistd.h>
#endif

#ifndef FLUID_BUILD_TYPE
#define FLUID_BUILD_TYPE "nepoznato"
#endif
#ifndef FLUID_CXX_FLAGS
#define FLUID_CXX_FLAGS ""
#endif

namespace {

std::string trim(std::string s) {
    const auto first = s.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) return {};
    const auto last = s.find_last_not_of(" \t\r\n");
    return s.substr(first, last - first + 1);
}

#if defined(_WIN32)

std::string cpuBrand() {
    int regs[4] = {};
    __cpuid(regs, static_cast<int>(0x80000000));
    if (static_cast<unsigned>(regs[0]) < 0x80000004u) return "nepoznato";
    char brand[49] = {};
    for (int leaf = 0; leaf < 3; ++leaf) {
        __cpuid(regs, static_cast<int>(0x80000002u + leaf));
        std::memcpy(brand + 16 * leaf, regs, 16);
    }
    return trim(brand);
}

int physicalCoreCount() {
    DWORD bytes = 0;
    GetLogicalProcessorInformationEx(RelationProcessorCore, nullptr, &bytes);
    if (bytes == 0) return 0;
    std::vector<char> buf(bytes);
    auto* info = reinterpret_cast<SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(buf.data());
    if (!GetLogicalProcessorInformationEx(RelationProcessorCore, info, &bytes)) return 0;
    int cores = 0;
    for (DWORD off = 0; off < bytes;) {
        auto* item = reinterpret_cast<SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(buf.data() + off);
        if (item->Relationship == RelationProcessorCore) ++cores;
        off += item->Size;
    }
    return cores;
}

std::string gpuNames() {
    std::set<std::string> names;
    DISPLAY_DEVICEA dev{};
    dev.cb = sizeof dev;
    for (DWORD i = 0; EnumDisplayDevicesA(nullptr, i, &dev, 0); ++i) {
        const std::string name = trim(dev.DeviceString);
        if (!name.empty()) names.insert(name);
        dev = DISPLAY_DEVICEA{};
        dev.cb = sizeof dev;
    }
    std::string all;
    for (const auto& n : names) all += (all.empty() ? "" : " | ") + n;
    return all.empty() ? "nepoznato" : all;
}

// GetVersionEx bez manifesta prijavljuje Windows 8, pa se verzija cita iz ntdll.
std::string osVersion() {
    using RtlGetVersionFn = LONG(WINAPI*)(OSVERSIONINFOW*);
    const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
    if (!ntdll) return "Windows";
    const auto fn = reinterpret_cast<RtlGetVersionFn>(reinterpret_cast<void*>(GetProcAddress(ntdll, "RtlGetVersion")));
    OSVERSIONINFOW v{};
    v.dwOSVersionInfoSize = sizeof v;
    if (!fn || fn(&v) != 0) return "Windows";
    char s[64];
    std::snprintf(s, sizeof s, "Windows %lu.%lu.%lu", v.dwMajorVersion, v.dwMinorVersion, v.dwBuildNumber);
    return s;
}

#endif

}  // namespace

MachineInfo detectMachine() {
    MachineInfo m;
    m.logicalCores = static_cast<int>(std::thread::hardware_concurrency());
#if defined(_WIN32)
    char host[MAX_COMPUTERNAME_LENGTH + 1] = {};
    DWORD hostLen = sizeof host;
    m.hostname = GetComputerNameA(host, &hostLen) ? host : "nepoznato";
    m.cpu = cpuBrand();
    m.physicalCores = physicalCoreCount();
    MEMORYSTATUSEX mem{};
    mem.dwLength = sizeof mem;
    if (GlobalMemoryStatusEx(&mem)) m.ramGiB = static_cast<double>(mem.ullTotalPhys) / (1024.0 * 1024.0 * 1024.0);
    m.gpu = gpuNames();
    m.os = osVersion();
#else
    char host[256] = {};
    m.hostname = gethostname(host, sizeof host) == 0 ? host : "nepoznato";
    std::ifstream cpuinfo("/proc/cpuinfo");
    std::set<std::string> coreIds;
    std::string line, physId;
    while (std::getline(cpuinfo, line)) {
        const auto colon = line.find(':');
        if (colon == std::string::npos) continue;
        const std::string key = trim(line.substr(0, colon)), val = trim(line.substr(colon + 1));
        if (key == "model name" && m.cpu.empty()) m.cpu = val;
        if (key == "physical id") physId = val;
        if (key == "core id") coreIds.insert(physId + ":" + val);
    }
    m.physicalCores = static_cast<int>(coreIds.size());
    std::ifstream meminfo("/proc/meminfo");
    std::string label;
    double kb = 0.0;
    if (meminfo >> label >> kb) m.ramGiB = kb / (1024.0 * 1024.0);
    m.gpu = "nepoznato";
    utsname u{};
    m.os = uname(&u) == 0 ? std::string(u.sysname) + " " + u.release : "nepoznato";
#endif
    if (m.cpu.empty()) m.cpu = "nepoznato";
    return m;
}

BuildInfo buildInfo() {
    BuildInfo b;
    b.gitCommit = FLUID_GIT_COMMIT;
    b.gitDirty = FLUID_GIT_DIRTY != 0;
    b.buildType = FLUID_BUILD_TYPE;
    b.flags = trim(FLUID_CXX_FLAGS);
#if defined(__clang__)
    b.compiler = std::string("Clang ") + __clang_version__;
#elif defined(_MSC_VER)
    b.compiler = "MSVC " + std::to_string(_MSC_FULL_VER);
#elif defined(__GNUC__)
    b.compiler = std::string("GCC ") + __VERSION__;
#else
    b.compiler = "nepoznato";
#endif
    return b;
}

std::string localTimestamp() {
    const std::time_t now = std::chrono::system_clock::to_time_t(std::chrono::system_clock::now());
    std::tm tm{};
#if defined(_WIN32)
    localtime_s(&tm, &now);
#else
    localtime_r(&now, &tm);
#endif
    char s[32];
    std::strftime(s, sizeof s, "%Y-%m-%dT%H:%M:%S", &tm);
    return s;
}
