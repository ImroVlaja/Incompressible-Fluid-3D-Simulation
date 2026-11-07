#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <random>
#include <string>

#include "FluidSolver.h"
#include "SimConfig.h"
#include "VTKExporter.h"

// fluid_serial [scenarij] [N] [broj_koraka] [opcije...]
//   scenarij: S0..S4 (podrazumijevano S1), N: broj celija po osi (32), broj_koraka (1)
//   opcije (bilo kojim redom):
//     noise      prije prvog koraka puni brzine slucajnim vrijednostima (demo pritiska/projekcije)
//     tol        pritisak se rjesava do relativnog reziduala (tolerance), umjesto fiksnog K
//     vtk        upisuje .vti fajlove za ParaView (korak 0, svakih `every` koraka i zadnji korak)
//     every=K    razmak izmedju VTK slika u koracima (podrazumijevano 10)
//     dir=PUTANJA folder za VTK fajlove (podrazumijevano "output")
//   Dijagnostika (faza 7) se ispisuje u tabeli, a na kraju i profil vremena po fazama.

namespace {

    struct Options {
        bool        noise = false;
        bool        tol = false;
        bool        vtk = false;
        int         every = 10;
        std::string dir = "output";
    };

    bool startsWith(const std::string& s, const char* prefix) { return s.rfind(prefix, 0) == 0; }

    bool parseOptions(int argc, char** argv, Options& o) {
        for (int i = 4; i < argc; ++i) {
            const std::string a = argv[i];
            if (a == "noise") o.noise = true;
            else if (a == "tol") o.tol = true;
            else if (a == "vtk") o.vtk = true;
            else if (startsWith(a, "every=")) o.every = std::atoi(a.c_str() + 6);
            else if (startsWith(a, "dir=")) o.dir = a.substr(4);
            else {
                std::fprintf(stderr, "Nepoznata opcija: %s\n", a.c_str());
                return false;
            }
        }
        return o.every >= 1 && !o.dir.empty();
    }

    void printUsage() {
        std::fprintf(stderr,
            "Upotreba: fluid_serial [S0..S4] [N] [broj_koraka] [noise] [tol] [vtk] [every=K] [dir=PUTANJA]\n"
            "Primjer:  fluid_serial S1 32 200 vtk every=10\n");
    }

    void printDiagHeader() {
        std::printf("\n%6s %10s %7s %12s %12s %10s %s\n", "korak", "max|u|", "CFL", "max|div u|", "dim [m^3]", "c u [0,1]",
            "NaN/Inf");
    }

    void printDiagRow(const Diagnostics& d) {
        std::printf("%6d %10.4f %7.3f %12.3e %12.4e %10s %zu%s\n", d.step, d.maxSpeed, d.cfl, d.maxDivergence,
            d.smokeTotal, d.smokeInRange ? "da" : "NE", d.invalidCount,
            d.cflAboveLimit ? "   <-- CFL > 3: smanji dt prije mjerenja" : "");
    }

}  // namespace

int main(int argc, char** argv) {
    try {
        const ScenarioId id = argc > 1 ? parseScenario(argv[1]) : ScenarioId::S1;
        const int        n = argc > 2 ? std::atoi(argv[2]) : 32;
        const int        steps = argc > 3 ? std::atoi(argv[3]) : 1;

        Options opt;
        if (n < 2 || steps < 0 || !parseOptions(argc, argv, opt)) {
            printUsage();
            return 1;
        }

        SimConfig cfg = makeScenario(id, n);
        if (opt.tol) cfg.pressureToTolerance = true;
        FluidSolver solver(cfg);

        std::printf("FluidSim3D - serijska implementacija\n");
        std::printf("Scenarij %s | N = %d (h = %.5f m) | dt = %.4f s | rho = %.1f kg/m^3\n", cfg.name.c_str(), n,
            solver.grid().h(), cfg.dt, cfg.rho);
        std::printf("Celije izvora: %zu | cvrste celije: %zu od %zu\n", solver.sourceCellCount(),
            solver.grid().solidCount(), solver.grid().cellCount());

        if (opt.noise) {
            std::mt19937                          rng(42);
            std::uniform_real_distribution<float> dist(-1.0f, 1.0f);
            Grid3D& g = solver.grid();
            for (float& x : g.u) x = dist(rng);
            for (float& x : g.v) x = dist(rng);
            for (float& x : g.w) x = dist(rng);
            solver.applyBoundaries();
        }

        // --- VTK izvoz ---------------------------------------------------------------
        int         framesWritten = 0;
        std::string firstFrame, lastFrame;
        int         lastFrameStep = -1;
        auto writeFrame = [&]() -> bool {
            const std::string path = VTKExporter::framePath(opt.dir, cfg.name, n, solver.stepCount());
            if (!VTKExporter::writeVTI(solver.grid(), path)) {
                std::fprintf(stderr, "Greska: ne mogu upisati %s\n", path.c_str());
                return false;
            }
            if (framesWritten == 0) firstFrame = path;
            lastFrame = path;
            lastFrameStep = solver.stepCount();
            ++framesWritten;
            return true;
            };

        // --- dijagnostika: tabela, prvo stanje prije prvog koraka ----------------------
        printDiagHeader();
        Diagnostics d0 = solver.computeDiagnostics();
        printDiagRow(d0);
        if (opt.noise) std::printf("(slucajne brzine: max |div u| prije prvog koraka = %.3e)\n", d0.maxDivergence);
        if (opt.vtk && !writeFrame()) return 1;

        int  printedCount = 0;      // koliko je dijagnostika iz faze 7 vec ispisano
        int  lastPrintedStep = 0;   // korak zadnjeg ispisanog reda
        bool invalid = !d0.ok();
        for (int s = 0; s < steps && !invalid; ++s) {
            solver.step();
            if (solver.diagnosticsCount() > printedCount) {   // nova dijagnostika iz faze 7
                printedCount = solver.diagnosticsCount();
                printDiagRow(solver.lastDiagnostics());
                lastPrintedStep = solver.lastDiagnostics().step;
                if (!solver.lastDiagnostics().ok()) invalid = true;   // NaN/Inf ili c van [0,1]: zaustavi
            }
            if (opt.vtk && solver.stepCount() % opt.every == 0 && !writeFrame()) return 1;
        }

        // stanje poslije zadnje projekcije (dopunjava tabelu ako zadnji korak nije bio na redu)
        const Diagnostics fin = solver.computeDiagnostics();
        if (fin.step != lastPrintedStep) printDiagRow(fin);
        if (!fin.ok()) invalid = true;
        if (opt.vtk && lastFrameStep != solver.stepCount() && !writeFrame()) return 1;

        std::printf("\nKoraka: %d | max |div u| = %.3e | %s\n", solver.stepCount(), fin.maxDivergence,
            fin.ok() ? "sve vrijednosti su valjane"
            : "UPOZORENJE: nevazece vrijednosti (NaN/Inf) ili c van [0,1] - simulacija je zaustavljena");
        std::printf("Pritisak: %d iteracija u zadnjem koraku", solver.lastPressureIters());
        if (cfg.pressureToTolerance) std::printf(" | relativni rezidual = %.3e", solver.lastRelativeResidual());
        std::printf("\nNajveci CFL: %.3f\n", std::max(solver.peakCfl(), fin.cfl));

        // profil po fazama (E2)
        const PhaseTimes& t = solver.phaseTimes();
        std::printf("\nVrijeme po fazama (ukupno %.4f s, %.3f ms po koraku):\n", t.total(),
            steps > 0 ? 1000.0 * t.total() / steps : 0.0);
        for (std::size_t i = 0; i < kPhaseCount; ++i)
            std::printf("  %d %-13s %9.4f s  %5.1f %%\n", static_cast<int>(i), phaseName(static_cast<Phase>(i)),
                t.seconds[i], t.total() > 0.0 ? 100.0 * t.seconds[i] / t.total() : 0.0);

        if (opt.vtk) {
            std::printf("\nVTK: upisano %d fajl(ova) u %s\n", framesWritten,
                std::filesystem::absolute(opt.dir).string().c_str());
            std::printf("     prvi:   %s\n     zadnji: %s\n", firstFrame.c_str(), lastFrame.c_str());
        }
        return invalid ? 2 : 0;
    }
    catch (const std::exception& e) {
        std::fprintf(stderr, "Greska: %s\n", e.what());
        return 1;
    }
}