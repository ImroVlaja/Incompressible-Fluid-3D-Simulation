#pragma once

#include <array>
#include <string>
#include <vector>

#include "FluidSolver.h"
#include "RunInfo.h"

// Jedan red CSV-a po pokretanju programa (mjerenja E1-E5). Vremena su u ms po koraku.
struct RunRecord {
    std::string timestamp;
    MachineInfo machine;
    BuildInfo   build;

    std::string impl;
    std::string scenario;
    int         n = 0;
    int         steps = 0;      // stvarno izvrseni koraci
    int         jacobiIters = 0;   // K: broj iteracija pritiska (Jacobi ili crveno-crni), 0 = do tolerance
    std::string solver = "jacobi"; // "jacobi" (v1.1) ili "rb" (crveno-crni Gauss-Seidel/SOR, v2)
    double      omega = 0.0;       // SOR faktor (samo rb)
    std::string threads;        // "-" kad parametar ne vrijedi za implementaciju
    std::string schedule;
    std::string workGroup;
    int         warmupSteps = 0;
    int         repetition = 0;
    std::string tag;
    bool        viz = false;

    std::array<double, kPhaseCount> msPerStep{};
    double msPerStepTotal = 0.0;   // faze 0-6, bez dijagnostike
    double mcellsPerSecond = 0.0;
    double maxCfl = 0.0;
    double maxDivergence = 0.0;    // nakon zadnje projekcije
    bool   valid = true;
};

RunRecord makeRunRecord(const PhaseTimes& times, int steps, int n);

const std::vector<std::string>& csvColumns();
std::string csvHeaderLine();
std::string csvLine(const RunRecord& r);

// Samo dodaje na kraj: postojeci redovi se nikad ne prepisuju. Prazan ili nov fajl dobija
// zaglavlje; ako postojeci fajl ima drugacije zaglavlje, nista se ne upisuje i vraca se false,
// da se rezultati razlicitih verzija programa ne pomijesaju u istoj tabeli.
bool appendCsvRow(const std::string& path, const RunRecord& r, std::string& error);
