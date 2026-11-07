#include <cstdio>
#include <cstdlib>
#include <exception>
#include <random>
#include <string>

#include "FluidSolver.h"
#include "SimConfig.h"

// fluid_serial [scenarij] [N] [broj_koraka] [noise|tol]
//   ispisuje dijagnostiku (faza 7) svakih cfg.diagnosticsEvery koraka i profil vremena po fazama
//   noise: prije prvog koraka puni brzine slucajnim vrijednostima (demo pritiska/projekcije)
//   tol:   pritisak se rjesava do relativnog reziduala (tolerance), umjesto fiksnog K

int main(int argc, char** argv) {
    try {
        const ScenarioId id = argc > 1 ? parseScenario(argv[1]) : ScenarioId::S1;
        const int n = argc > 2 ? std::atoi(argv[2]) : 32;
        const int  steps = argc > 3 ? std::atoi(argv[3]) : 1;

        const std::string mode = argc > 4 ? argv[4] : "";

        SimConfig cfg = makeScenario(id, n);
        if (mode == "tol") cfg.pressureToTolerance = true;
        FluidSolver  solver(cfg);

        std::printf("FluidSim3D - serijska implementacija\n");
        std::printf("Scenarij %s | N = %d (h = %.5f m) | dt = %.4f s | rho = %.1f kg/m^3\n",
            cfg.name.c_str(), n, solver.grid().h(), cfg.dt, cfg.rho);
        std::printf("Celije izvora: %zu | cvrste celije: %zu od %zu\n", solver.sourceCellCount(), solver.grid().solidCount(),
            solver.grid().cellCount());

        if (mode == "noise") {
            std::mt19937 rng(42);
            std::uniform_real_distribution<float> dist(-1.0f, 1.0f);
            Grid3D& g = solver.grid();
            for (float& x : g.u) x = dist(rng);
            for (float& x : g.v) x = dist(rng);
            for (float& x : g.w) x = dist(rng);
            solver.applyBoundaries();
            solver.computeDivergence();
            std::printf("Slucajne brzine | max |div u| prije = %.3e\n", solver.maxAbsDivergence());
        }

        std::printf("\n%6s %10s %7s %12s %12s %10s %s\n", "korak", "max|u|", "CFL", "max|div u|", "dim [m^3]",
            "c u [0,1]", "NaN/Inf");
        auto printDiag = [](const Diagnostics& d) {
            std::printf("%6d %10.4f %7.3f %12.3e %12.4e %10s %zu%s\n", d.step, d.maxSpeed, d.cfl, d.maxDivergence,
                d.smokeTotal, d.smokeInRange ? "da" : "NE", d.invalidCount,
                d.cflAboveLimit ? "   <-- CFL > 3: smanji dt prije mjerenja" : "");
            };
        int printed = 0;
        for (int s = 0; s < steps; ++s) {
            solver.step();
            if (solver.diagnosticsCount() > printed) {   // nova dijagnostika iz faze 7
                printed = solver.diagnosticsCount();
                printDiag(solver.lastDiagnostics());
            }
        }

        const Diagnostics fin = solver.computeDiagnostics();   // stanje poslije zadnje projekcije
        std::printf("\nKoraka: %d | max |div u| = %.3e | %s\n", solver.stepCount(), fin.maxDivergence,
            fin.ok() ? "sve vrijednosti su valjane" : "UPOZORENJE: nevazece vrijednosti ili c van [0,1]");
        std::printf("Pritisak: %d iteracija u zadnjem koraku", solver.lastPressureIters());
        if (cfg.pressureToTolerance) std::printf(" | relativni rezidual = %.3e", solver.lastRelativeResidual());
        std::printf("\nNajveci CFL: %.3f\n", solver.peakCfl());

        // profil po fazama (E2)
        const PhaseTimes& t = solver.phaseTimes();
        std::printf("\nVrijeme po fazama (ukupno %.4f s, %.3f ms po koraku):\n", t.total(),
            steps > 0 ? 1000.0 * t.total() / steps : 0.0);
        for (std::size_t i = 0; i < kPhaseCount; ++i)
            std::printf("  %d %-13s %9.4f s  %5.1f %%\n", static_cast<int>(i), phaseName(static_cast<Phase>(i)),
                t.seconds[i], t.total() > 0.0 ? 100.0 * t.seconds[i] / t.total() : 0.0);
        return 0;
    }
    catch (const std::exception& e) {
        std::fprintf(stderr, "Greska: %s\n", e.what());
        return 1;
    }
}