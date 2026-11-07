#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <memory>
#include <random>
#include <string>
#include <vector>

#include "FluidSolver.h"
#include "SimConfig.h"
#include "VTKExporter.h"

// fluid_serial [scenarij] [N] [broj_koraka] [opcije...]
//   scenarij: S0..S4 (podrazumijevano S1), N: broj celija po osi (32), broj_koraka (1)
//   Izvoz je podrazumijevano ISKLJUCEN. Opcije (bilo kojim redom, "--opcija X" ili "--opcija=X"):
//     --export on|off            ukljuci/iskljuci izvoz za ParaView
//     --export-format vti|vti-ascii   binarni .vti (podrazumijevano) ili stari ASCII .vti
//     --export-compress zlib|none     kompresija binarnog .vti (podrazumijevano zlib ako je ugradjen)
//     --export-level 1..9        nivo zlib kompresije (1 = najbrze)
//     --export-every N           svaki N-ti korak (uvijek i korak 0 i zadnji korak); podrazumijevano 10
//     --export-fields LISTA      npr. c,solid ili c,velocity,solid (podrazumijevano sva)
//     --export-dir PUTANJA       folder (podrazumijevano "output")
//   Bilo koja --export-* opcija ukljucuje izvoz, osim ako je zadano --export off.
//   Stare opcije i dalje rade: noise, tol, vtk (= --export on), every=K, dir=PUTANJA.
//   Dijagnostika (faza 7) se ispisuje u tabeli, a na kraju profil vremena i sazetak izvrsavanja.

namespace {

    using Clock = std::chrono::steady_clock;

    struct Options {
        bool            noise = false;
        bool            tol = false;
        int             exportSwitch = -1;  // -1 = nije zadano, 0 = off, 1 = on
        bool            exportImplied = false;
        int             every = 10;
        std::string     dir = "output";
        VtiWriteOptions vti;
        bool            ascii = false;
        bool            compress = VTKExporter::zlibAvailable();
        bool            exportOn() const { return exportSwitch == 1 || (exportSwitch == -1 && exportImplied); }
    };

    bool startsWith(const std::string& s, const char* prefix) { return s.rfind(prefix, 0) == 0; }

    bool toInt(const std::string& s, int& out) {
        char* end = nullptr;
        const long v = std::strtol(s.c_str(), &end, 10);
        if (s.empty() || *end != '\0') return false;
        out = static_cast<int>(v);
        return true;
    }

    void printUsage() {
        std::fprintf(stderr,
            "Upotreba: fluid_serial [S0..S4] [N] [broj_koraka] [opcije]\n"
            "  --export on|off               izvoz za ParaView (podrazumijevano off)\n"
            "  --export-format vti|vti-ascii binarni (podrazumijevano) ili stari ASCII .vti\n"
            "  --export-compress zlib|none   kompresija binarnog .vti (podrazumijevano %s)\n"
            "  --export-level 1..9           nivo zlib kompresije (podrazumijevano 1)\n"
            "  --export-every N              svaki N-ti korak (podrazumijevano 10)\n"
            "  --export-fields c,velocity,solid  izbor polja (podrazumijevano sva)\n"
            "  --export-dir PUTANJA          folder (podrazumijevano output)\n"
            "  noise | tol | vtk | every=K | dir=PUTANJA   (stare opcije)\n"
            "Primjer:  fluid_serial S2 64 200 --export on --export-every 5 --export-fields c,solid\n",
            VTKExporter::zlibAvailable() ? "zlib" : "none (zlib nije ugradjen)");
    }

    // Vraca 0 = ok, 1 = greska, 2 = --help.
    int parseArgs(int argc, char** argv, std::vector<std::string>& positional, Options& o) {
        for (int i = 1; i < argc; ++i) {
            std::string a = argv[i];
            if (a == "-h" || a == "--help") return 2;
            if (startsWith(a, "--")) {
                std::string key = a, val;
                const std::size_t eq = a.find('=');
                if (eq != std::string::npos) {
                    key = a.substr(0, eq);
                    val = a.substr(eq + 1);
                } else if (i + 1 < argc) {
                    val = argv[++i];
                } else {
                    std::fprintf(stderr, "Opcija %s trazi vrijednost\n", a.c_str());
                    return 1;
                }
                if (key != "--export") o.exportImplied = true;

                if (key == "--export") {
                    if (val == "on" || val == "1") o.exportSwitch = 1;
                    else if (val == "off" || val == "0") o.exportSwitch = 0;
                    else { std::fprintf(stderr, "--export: ocekuje on ili off\n"); return 1; }
                } else if (key == "--export-format") {
                    if (val == "vti") o.ascii = false;
                    else if (val == "vti-ascii" || val == "ascii") o.ascii = true;
                    else if (val == "vtkhdf") {
                        std::fprintf(stderr,
                            "--export-format vtkhdf: nije ugradjeno u C++ izvoz (trazilo bi biblioteku HDF5, a mjerenje\n"
                            "u EXPORT.md pokazuje da binarni .vti vec uklanja usko grlo). Za jedan .vtkhdf fajl:\n"
                            "  fluid_serial ... --export on   pa   python tools/vti_to_vtkhdf.py <dir>/fluid_<S>_N<n>.pvd\n");
                        return 1;
                    } else { std::fprintf(stderr, "--export-format: vti ili vti-ascii\n"); return 1; }
                } else if (key == "--export-compress") {
                    if (val == "zlib") {
                        if (!VTKExporter::zlibAvailable()) {
                            std::fprintf(stderr, "zlib nije ugradjen (CMake: -DFLUID_WITH_ZLIB=ON)\n");
                            return 1;
                        }
                        o.compress = true;
                    } else if (val == "none") o.compress = false;
                    else { std::fprintf(stderr, "--export-compress: zlib ili none\n"); return 1; }
                } else if (key == "--export-level") {
                    if (!toInt(val, o.vti.zlibLevel) || o.vti.zlibLevel < 1 || o.vti.zlibLevel > 9) {
                        std::fprintf(stderr, "--export-level: 1..9\n");
                        return 1;
                    }
                } else if (key == "--export-every") {
                    if (!toInt(val, o.every) || o.every < 1) { std::fprintf(stderr, "--export-every: N >= 1\n"); return 1; }
                } else if (key == "--export-fields") {
                    if (!ExportFields::parse(val, o.vti.fields)) {
                        std::fprintf(stderr, "--export-fields: lista od c, velocity, solid (npr. c,solid)\n");
                        return 1;
                    }
                } else if (key == "--export-dir") {
                    if (val.empty()) { std::fprintf(stderr, "--export-dir: prazna putanja\n"); return 1; }
                    o.dir = val;
                } else {
                    std::fprintf(stderr, "Nepoznata opcija: %s\n", a.c_str());
                    return 1;
                }
            }
            // --- stare opcije ---
            else if (a == "noise") o.noise = true;
            else if (a == "tol") o.tol = true;
            else if (a == "vtk") o.exportSwitch = o.exportSwitch == 0 ? 0 : 1;
            else if (startsWith(a, "every=")) {
                if (!toInt(a.substr(6), o.every) || o.every < 1) return 1;
            } else if (startsWith(a, "dir=")) {
                o.dir = a.substr(4);
                if (o.dir.empty()) return 1;
            } else if (positional.size() < 3) positional.push_back(a);
            else {
                std::fprintf(stderr, "Nepoznata opcija: %s\n", a.c_str());
                return 1;
            }
        }
        o.vti.encoding = o.ascii ? VtkEncoding::Ascii : (o.compress ? VtkEncoding::Zlib : VtkEncoding::Raw);
        return 0;
    }

    const char* encodingName(VtkEncoding e) {
        switch (e) {
            case VtkEncoding::Ascii: return "vti-ascii";
            case VtkEncoding::Raw: return "vti binarni";
            case VtkEncoding::Zlib: return "vti binarni+zlib";
        }
        return "?";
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

    // Traka od `width` znakova za udio 0..1 (ASCII, radi u svakoj konzoli).
    std::string bar(double fraction, int width = 24) {
        fraction = std::clamp(fraction, 0.0, 1.0);
        const int full = static_cast<int>(fraction * width + 0.5);
        return "[" + std::string(full, '#') + std::string(width - full, '.') + "]";
    }

    std::string humanBytes(double b) {
        char s[32];
        if (b >= 1024.0 * 1024.0 * 1024.0) std::snprintf(s, sizeof s, "%.2f GB", b / (1024.0 * 1024.0 * 1024.0));
        else if (b >= 1024.0 * 1024.0) std::snprintf(s, sizeof s, "%.1f MB", b / (1024.0 * 1024.0));
        else std::snprintf(s, sizeof s, "%.1f kB", b / 1024.0);
        return s;
    }

}  // namespace

int main(int argc, char** argv) {
    const auto wallStart = Clock::now();
    try {
        Options                  opt;
        std::vector<std::string> pos;
        const int                parsed = parseArgs(argc, argv, pos, opt);
        if (parsed == 2) { printUsage(); return 0; }

        const ScenarioId id = pos.size() > 0 ? parseScenario(pos[0]) : ScenarioId::S1;
        int n = 32, steps = 1;
        if (parsed != 0 || (pos.size() > 1 && !toInt(pos[1], n)) || (pos.size() > 2 && !toInt(pos[2], steps)) || n < 2 ||
            steps < 0) {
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
        if (opt.exportOn())
            std::printf("Izvoz: %s%s | svaki %d. korak | polja %s | %s\n", encodingName(opt.vti.encoding),
                opt.vti.encoding == VtkEncoding::Zlib ? (" (nivo " + std::to_string(opt.vti.zlibLevel) + ")").c_str() : "",
                opt.every, opt.vti.fields.str().c_str(), opt.dir.c_str());
        else
            std::printf("Izvoz: iskljucen (--export on za ParaView)\n");

        if (opt.noise) {
            std::mt19937                          rng(42);
            std::uniform_real_distribution<float> dist(-1.0f, 1.0f);
            Grid3D& g = solver.grid();
            for (float& x : g.u) x = dist(rng);
            for (float& x : g.v) x = dist(rng);
            for (float& x : g.w) x = dist(rng);
            solver.applyBoundaries();
        }

        // --- izvoz ----------------------------------------------------------------------
        std::unique_ptr<VtiSeriesWriter> series;
        if (opt.exportOn()) {
            series = std::make_unique<VtiSeriesWriter>(opt.dir, cfg.name, n, opt.vti);
            if (!series->open()) {
                std::fprintf(stderr, "Greska: ne mogu napraviti folder %s\n", opt.dir.c_str());
                return 1;
            }
        }
        auto writeFrame = [&]() -> bool {
            const int s = solver.stepCount();
            if (!series->writeFrame(solver.grid(), s, static_cast<double>(s) * cfg.dt)) {
                std::fprintf(stderr, "Greska: ne mogu upisati %s\n",
                    VTKExporter::framePath(opt.dir, cfg.name, n, s).c_str());
                return false;
            }
            return true;
        };

        // --- dijagnostika: tabela, prvo stanje prije prvog koraka ----------------------
        printDiagHeader();
        Diagnostics d0 = solver.computeDiagnostics();
        printDiagRow(d0);
        if (opt.noise) std::printf("(slucajne brzine: max |div u| prije prvog koraka = %.3e)\n", d0.maxDivergence);
        if (series && !writeFrame()) return 1;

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
            if (series && solver.stepCount() % opt.every == 0 && !writeFrame()) return 1;
        }

        // stanje poslije zadnje projekcije (dopunjava tabelu ako zadnji korak nije bio na redu)
        const Diagnostics fin = solver.computeDiagnostics();
        if (fin.step != lastPrintedStep) printDiagRow(fin);
        if (!fin.ok()) invalid = true;
        if (series && series->lastStep() != solver.stepCount() && !writeFrame()) return 1;
        if (series && !series->finish()) {
            std::fprintf(stderr, "Greska: ne mogu upisati %s\n", series->pvdPath().c_str());
            return 1;
        }

        std::printf("\nKoraka: %d | max |div u| = %.3e | %s\n", solver.stepCount(), fin.maxDivergence,
            fin.ok() ? "sve vrijednosti su valjane"
            : "UPOZORENJE: nevazece vrijednosti (NaN/Inf) ili c van [0,1] - simulacija je zaustavljena");
        std::printf("Pritisak: %d iteracija u zadnjem koraku", solver.lastPressureIters());
        if (cfg.pressureToTolerance) std::printf(" | relativni rezidual = %.3e", solver.lastRelativeResidual());
        std::printf("\nNajveci CFL: %.3f\n", std::max(solver.peakCfl(), fin.cfl));

        // profil po fazama (E2)
        const PhaseTimes& t = solver.phaseTimes();
        const int         done = solver.stepCount();
        std::printf("\nVrijeme po fazama (ukupno %.4f s, %.3f ms po koraku):\n", t.total(),
            done > 0 ? 1000.0 * t.total() / done : 0.0);
        for (std::size_t i = 0; i < kPhaseCount; ++i) {
            const double frac = t.total() > 0.0 ? t.seconds[i] / t.total() : 0.0;
            std::printf("  %d %-13s %9.4f s  %5.1f %%  %s\n", static_cast<int>(i), phaseName(static_cast<Phase>(i)),
                t.seconds[i], 100.0 * frac, bar(frac, 20).c_str());
        }

        // --- sazetak izvrsavanja (samo nekoliko redova teksta; nista se ne cuva) ----------
        const double wall = std::chrono::duration<double>(Clock::now() - wallStart).count();
        const double exportS = series ? series->seconds() : 0.0;
        const double other = std::max(0.0, wall - t.total() - exportS);
        std::printf("\n== Sazetak izvrsavanja ===============================================\n");
        std::printf("  Ukupno (wall)   %9.3f s\n", wall);
        std::printf("  Simulacija      %9.3f s  %5.1f %%  %s\n", t.total(), wall > 0 ? 100.0 * t.total() / wall : 0.0,
            bar(wall > 0 ? t.total() / wall : 0.0).c_str());
        std::printf("  Izvoz           %9.3f s  %5.1f %%  %s\n", exportS, wall > 0 ? 100.0 * exportS / wall : 0.0,
            bar(wall > 0 ? exportS / wall : 0.0).c_str());
        std::printf("  Ostalo          %9.3f s  %5.1f %%  %s\n", other, wall > 0 ? 100.0 * other / wall : 0.0,
            bar(wall > 0 ? other / wall : 0.0).c_str());
        std::printf("  Brzina          %9.3f ms/korak | %.2f koraka/s | %.2f Mcelija*korak/s\n",
            done > 0 ? 1000.0 * t.total() / done : 0.0, t.total() > 0 ? done / t.total() : 0.0,
            t.total() > 0 ? static_cast<double>(solver.grid().cellCount()) * done / t.total() / 1e6 : 0.0);
        if (series) {
            const int    fr = series->frames();
            const double b = static_cast<double>(series->bytes());
            std::printf("  Izvoz           %d frame(ova) + .pvd | %s ukupno, %s/frame | %.1f ms/frame | %.0f MB/s\n", fr,
                humanBytes(b).c_str(), humanBytes(fr > 0 ? b / fr : 0.0).c_str(), fr > 0 ? 1000.0 * exportS / fr : 0.0,
                exportS > 0 ? b / (1024.0 * 1024.0) / exportS : 0.0);
            std::printf("  ParaView        %s\n", std::filesystem::absolute(series->pvdPath()).string().c_str());
        }
        std::printf("======================================================================\n");
        return invalid ? 2 : 0;
    }
    catch (const std::exception& e) {
        std::fprintf(stderr, "Greska: %s\n", e.what());
        return 1;
    }
}
