#include "BenchCsv.h"

#include <cerrno>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <thread>

namespace {

const char* const kPhaseColumns[kPhaseCount] = {
    "ms_izvor", "ms_advekcija", "ms_sile", "ms_granice",
    "ms_divergencija", "ms_pritisak", "ms_projekcija", "ms_dijagnostika",
};

std::string csvField(const std::string& s) {
    if (s.find_first_of(",\"\r\n") == std::string::npos) return s;
    std::string q = "\"";
    for (char ch : s) {
        if (ch == '"') q += '"';
        q += ch;
    }
    return q + "\"";
}

std::string num(double x) {
    char s[32];
    std::snprintf(s, sizeof s, "%.6g", x);
    return s;
}

}  // namespace

RunRecord makeRunRecord(const PhaseTimes& times, int steps, int n) {
    RunRecord r;
    r.steps = steps;
    r.n = n;
    if (steps <= 0) return r;
    for (std::size_t i = 0; i < kPhaseCount; ++i) r.msPerStep[i] = 1000.0 * times.seconds[i] / steps;
    const double seconds = times.stepTotal();
    r.msPerStepTotal = 1000.0 * seconds / steps;
    const double cells = static_cast<double>(n) * n * n;
    r.mcellsPerSecond = seconds > 0.0 ? cells * steps / seconds / 1e6 : 0.0;
    return r;
}

const std::vector<std::string>& csvColumns() {
    static const std::vector<std::string> cols = [] {
        std::vector<std::string> c = {
            "datum", "git_commit", "git_izmijenjeno", "masina", "cpu", "jezgra_fizicka", "jezgra_logicka",
            "ram_gb", "gpu", "os", "kompajler", "flagovi", "build_tip",
            "impl", "scenarij", "N", "koraci", "K", "rjesavac", "omega", "niti", "raspored", "wg", "zagrijavanje", "ponavljanje",
            "oznaka", "viz",
        };
        for (const char* p : kPhaseColumns) c.push_back(p);
        for (const char* p : {"ms_ukupno", "mcelija_s", "max_cfl", "max_div", "valjano"}) c.push_back(p);
        return c;
    }();
    return cols;
}

std::string csvHeaderLine() {
    std::string s;
    for (const auto& c : csvColumns()) s += (s.empty() ? "" : ",") + c;
    return s;
}

std::string csvLine(const RunRecord& r) {
    std::vector<std::string> v = {
        r.timestamp, r.build.gitCommit, r.build.gitDirty ? "1" : "0", r.machine.hostname, r.machine.cpu,
        std::to_string(r.machine.physicalCores), std::to_string(r.machine.logicalCores), num(r.machine.ramGiB),
        r.machine.gpu, r.machine.os, r.build.compiler, r.build.flags, r.build.buildType,
        r.impl, r.scenario, std::to_string(r.n), std::to_string(r.steps), std::to_string(r.jacobiIters),
        r.solver, num(r.omega), r.threads, r.schedule, r.workGroup, std::to_string(r.warmupSteps), std::to_string(r.repetition),
        r.tag, r.viz ? "1" : "0",
    };
    for (double ms : r.msPerStep) v.push_back(num(ms));
    v.push_back(num(r.msPerStepTotal));
    v.push_back(num(r.mcellsPerSecond));
    v.push_back(num(r.maxCfl));
    v.push_back(num(r.maxDivergence));
    v.push_back(r.valid ? "1" : "0");

    std::string s;
    for (std::size_t i = 0; i < v.size(); ++i) s += (i ? "," : "") + csvField(v[i]);
    return s;
}

bool appendCsvRow(const std::string& path, const RunRecord& r, std::string& error) {
    namespace fs = std::filesystem;
    std::error_code ec;
    const fs::path p(path);
    if (p.has_parent_path()) fs::create_directories(p.parent_path(), ec);

    bool needHeader = true;
    if (fs::exists(p, ec) && fs::file_size(p, ec) > 0) {
        std::ifstream in(p, std::ios::binary);
        std::string first;
        std::getline(in, first);
        if (!first.empty() && first.back() == '\r') first.pop_back();
        if (first != csvHeaderLine()) {
            error = "postojeci CSV ima drugacije kolone: " + path + " (upisi u novi fajl)";
            return false;
        }
        needHeader = false;
    }

    // Na Windowsu antivirus ili indeksiranje zna nakratko zakljucati tek upisan fajl; jedno
    // neuspjelo otvaranje ne smije izgubiti mjerenje koje je trajalo minutama.
    std::ofstream out;
    for (int attempt = 0; attempt < 40; ++attempt) {
        errno = 0;
        out.open(p, std::ios::binary | std::ios::app);
        if (out) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(250));
    }
    if (!out) {
        error = "ne mogu otvoriti " + path + " (" + std::strerror(errno) + ")";
        return false;
    }
    if (needHeader) out << csvHeaderLine() << "\n";
    out << csvLine(r) << "\n";
    out.flush();
    if (!out) {
        error = "greska pri upisu u " + path;
        return false;
    }
    return true;
}
