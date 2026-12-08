// fluid_app: simulacija + prikaz u jednom programu (VTK, isti motor kao ParaView).
//
// Simulacija radi u svojoj niti i svaki k-ti korak sprema frame u RAM (FrameStore). Prozor odmah prikazuje
// najnoviji frame (uzivo), a kad simulacija zavrsi, pusta sve frameove u petlji, kao Play u ParaView-u.
// Scenariji imaju podesavanja kao uz --viz u fluid_serial. Izvoz za ParaView (--export on) i dalje radi.
//
//   fluid_app S10 64                         zmaj: racunaj i prikazuj (koraka koliko scenarij zada)
//   fluid_app S10 64 400 --impl omp          OpenMP, 400 koraka
//   fluid_app --play output/zmaj/fluid_S10_N64.pvd     pusti vec izvezene podatke
//   fluid_app S10 64 200 --png zmaj.png       bez prozora: zadnji frame u PNG
//   fluid_app S10 64 --png-dir renders/zmaj   bez prozora: svi frameovi u PNG (za video)

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include "FluidSolver.h"
#include "Mesh.h"
#include "Parallel.h"
#include "SimConfig.h"
#include "VTKExporter.h"
#include "render/FrameStore.h"
#include "render/PvdLoader.h"
#include "render/SceneStyle.h"
#include "render/Viewer.h"

#ifndef FLUID_SOURCE_DIR
#define FLUID_SOURCE_DIR "."
#endif

namespace fs = std::filesystem;
using Clock = std::chrono::steady_clock;

namespace {

struct AppOptions {
    std::vector<std::string> pos;          // scenarij, N, broj koraka
    std::string impl = "serial";
    int         threads = 0;
    std::string schedule;
    bool        redBlack = false, jacobi = false;
    float       omega = 1.8f;
    bool        omegaGiven = false;
    int         K = -1;
    std::vector<std::pair<std::string, std::string>> sets;
    int         every = -1;                // frame svaki k-ti korak (podrazumijevano exportEvery scenarija)
    bool        exportOn = false;
    std::string exportDir = "output";
    std::string play;                      // .pvd
    std::string png, pngDir;
    int         frame = -1;                // uz --png: koji frame (podrazumijevano zadnji)
    double      fps = 30.0;
    int         width = 1100, height = 900;
    bool        fire = true, shade = true, box = false, gray = false;
    double      density = 1.0;
    double      maxRamMB = 3072.0;
};

void printUsage()
{
    std::printf(
        "Upotreba: fluid_app [S0..S11] [N] [broj_koraka] [opcije]\n"
        "          fluid_app --play <fajl.pvd> [opcije prikaza]\n"
        "\n"
        "Simulacija (kao fluid_serial --viz):\n"
        "  --impl serial|omp   podrazumijevano serial\n"
        "  --threads T         samo omp; podrazumijevano sve logicke jezgre\n"
        "  --schedule static|dynamic   samo omp; podrazumijevano static\n"
        "  --solver rb|jacobi  --omega W     --K iteracija   --set kljuc=vrijednost\n"
        "  --every K           frame za prikaz svaki K-ti korak (podrazumijevano kao izvoz scenarija)\n"
        "  --export on         uz to pisi .vti/.pvd za ParaView (--export-dir PUTANJA, podrazumijevano output)\n"
        "\n"
        "Prikaz:\n"
        "  --play FAJL.pvd     pusti izvezene podatke umjesto racunanja\n"
        "  --png FAJL          bez prozora: jedan frame (--frame I, podrazumijevano zadnji) u PNG\n"
        "  --png-dir FOLDER    bez prozora: svi frameovi kao frame.0000.png ...\n"
        "  --fps F (30)  --size W H (1100 900)  --density X (1.0)  --no-fire  --no-shade  --box  --gray\n"
        "  --max-ram MB        najvise RAM-a za frameove (3072)\n"
        "\n"
        "Tasteri: Space play/pauza, <- -> frame, Home pocetak, End uzivo/zadnji, + - brzina,\n"
        "         R kamera, S slika (PNG), Q/Esc izlaz. Mis: rotacija, zum (tocak), pomjeranje (Shift).\n");
}

bool toInt(const std::string& s, int& out)
{
    char* end = nullptr;
    const long v = std::strtol(s.c_str(), &end, 10);
    if (s.empty() || *end) return false;
    out = static_cast<int>(v);
    return true;
}

bool toDouble(const std::string& s, double& out)
{
    char* end = nullptr;
    out = std::strtod(s.c_str(), &end);
    return !s.empty() && !*end;
}

// 0 = ok, 1 = greska, 2 = --help
int parseArgs(int argc, char** argv, AppOptions& o)
{
    for (int i = 1; i < argc; ++i) {
        std::string a = argv[i], val;
        const std::size_t eq = a.find('=');
        const bool hasEq = a.rfind("--", 0) == 0 && eq != std::string::npos && a.rfind("--set", 0) != 0;
        if (hasEq) { val = a.substr(eq + 1); a = a.substr(0, eq); }
        auto next = [&](std::string& out) -> bool {
            if (hasEq) { out = val; return true; }
            if (i + 1 >= argc) { std::fprintf(stderr, "%s trazi vrijednost\n", a.c_str()); return false; }
            out = argv[++i];
            return true;
        };
        std::string v;
        double d = 0.0;
        if (a == "--help" || a == "-h") return 2;
        else if (a == "--impl") { if (!next(o.impl)) return 1; }
        else if (a == "--threads") { if (!next(v) || !toInt(v, o.threads) || o.threads < 1) return 1; }
        else if (a == "--schedule") { if (!next(o.schedule)) return 1; }
        else if (a == "--solver") {
            if (!next(v)) return 1;
            if (v == "rb") o.redBlack = true;
            else if (v == "jacobi") o.jacobi = true;
            else { std::fprintf(stderr, "--solver rb|jacobi\n"); return 1; }
        }
        else if (a == "--omega") { if (!next(v) || !toDouble(v, d)) return 1; o.omega = static_cast<float>(d); o.omegaGiven = true; }
        else if (a == "--K") { if (!next(v) || !toInt(v, o.K) || o.K < 1) return 1; }
        else if (a == "--set") {
            if (!next(v)) return 1;
            const std::size_t p = v.find('=');
            if (p == std::string::npos) { std::fprintf(stderr, "--set kljuc=vrijednost\n"); return 1; }
            o.sets.emplace_back(v.substr(0, p), v.substr(p + 1));
        }
        else if (a == "--every") { if (!next(v) || !toInt(v, o.every) || o.every < 1) return 1; }
        else if (a == "--export") { if (!next(v)) return 1; o.exportOn = (v == "on"); }
        else if (a == "--export-dir") { if (!next(o.exportDir)) return 1; o.exportOn = true; }
        else if (a == "--play") { if (!next(o.play)) return 1; }
        else if (a == "--png") { if (!next(o.png)) return 1; }
        else if (a == "--png-dir") { if (!next(o.pngDir)) return 1; }
        else if (a == "--frame") { if (!next(v) || !toInt(v, o.frame)) return 1; }
        else if (a == "--fps") { if (!next(v) || !toDouble(v, o.fps) || o.fps <= 0) return 1; }
        else if (a == "--size") {
            std::string w, h;
            if (!next(w) || i + 1 >= argc) return 1;
            h = argv[++i];
            if (!toInt(w, o.width) || !toInt(h, o.height) || o.width < 64 || o.height < 64) return 1;
        }
        else if (a == "--density") { if (!next(v) || !toDouble(v, o.density) || o.density <= 0) return 1; }
        else if (a == "--max-ram") { if (!next(v) || !toDouble(v, o.maxRamMB) || o.maxRamMB <= 0) return 1; }
        else if (a == "--no-fire") o.fire = false;
        else if (a == "--no-shade") o.shade = false;
        else if (a == "--box") o.box = true;
        else if (a == "--gray") o.gray = true;
        else if (a.rfind("--", 0) == 0) { std::fprintf(stderr, "Nepoznata opcija: %s\n", a.c_str()); return 1; }
        else o.pos.push_back(a);
    }
    return 0;
}

// Putanje u scenarijima (models/zmaj.stl) su relativne prema folderu implementacija; program se moze
// pokrenuti i iz build/Release.
std::string resolveData(const std::string& rel)
{
    if (rel.empty() || rel.rfind("builtin:", 0) == 0 || fs::exists(rel)) return rel;
    const fs::path alt = fs::path(FLUID_SOURCE_DIR) / rel;
    return fs::exists(alt) ? alt.string() : rel;
}

// Simulacija (radi u svojoj niti u interaktivnom nacinu).
struct SimJob {
    FluidSolver*                     solver = nullptr;
    int                              steps = 0;
    int                              every = 5;
    double                           maxBytes = 0.0;
    FrameStore*                      store = nullptr;
    std::unique_ptr<VtiSeriesWriter> series;
    std::atomic<int>                 stepDone{0};
    std::atomic<bool>                stop{false}, done{false}, ramFull{false};
    std::atomic<double>              stepsPerSecond{0.0};
    std::mutex                       errorMutex;
    std::string                      error;

    void fail(const std::string& e)
    {
        std::lock_guard<std::mutex> lock(errorMutex);
        error = e;
    }
    void keep()
    {
        const Grid3D& g = solver->grid();
        const int     s = solver->stepCount();
        const double  t = s * static_cast<double>(solver->config().dt);
        static const std::vector<float> none;
        if (store->bytes() < maxBytes) store->add(s, t, g.c, solver->config().useTemperature ? g.theta : none);
        else ramFull = true;
        if (series && !series->writeFrame(g, s, t)) fail("ne mogu upisati frame za ParaView");
    }
    void run()
    {
        try {
            keep();
            int lastKept = 0, nextReport = steps / 10;
            const auto t0 = Clock::now();
            for (int s = 0; s < steps && !stop; ++s) {
                solver->step();
                const int done_ = solver->stepCount();
                stepDone = done_;
                const double el = std::chrono::duration<double>(Clock::now() - t0).count();
                if (el > 0) stepsPerSecond = done_ / el;
                if (solver->diagnosticsCount() > 0 && !solver->lastDiagnostics().ok()) {
                    fail("nevazece vrijednosti (NaN/Inf ili c van [0,1]) u koraku " + std::to_string(done_));
                    break;
                }
                if (done_ % every == 0) { keep(); lastKept = done_; }
                if (steps >= 10 && done_ >= nextReport) {
                    std::printf("  korak %d/%d (%.0f %%) | %.2f koraka/s\n", done_, steps, 100.0 * done_ / steps,
                        stepsPerSecond.load());
                    std::fflush(stdout);
                    nextReport += std::max(1, steps / 10);
                }
            }
            if (!stop && solver->stepCount() != lastKept) keep();
            if (series) {
                series->finish();
                std::printf("ParaView: %s\n", fs::absolute(series->pvdPath()).string().c_str());
            }
        } catch (const std::exception& e) {
            fail(e.what());
        }
        done = true;
    }
};

std::string fmt(const char* f, ...)
{
    char buf[512];
    va_list ap;
    va_start(ap, f);
    std::vsnprintf(buf, sizeof buf, f, ap);
    va_end(ap);
    return buf;
}

}  // namespace

int main(int argc, char** argv)
{
    try {
        AppOptions o;
        const int parsed = parseArgs(argc, argv, o);
        if (parsed == 2) { printUsage(); return 0; }
        if (parsed != 0) { printUsage(); return 1; }
        const bool offscreen = !o.png.empty() || !o.pngDir.empty();

        FrameStore                   store;
        std::unique_ptr<FluidSolver> solver;
        SimJob                       job;
        TriMesh                      mesh;
        ScenarioId                   id = ScenarioId::S1;
        std::string                  scenarioName;
        std::string                  implLabel = "--play";
        int                          n = 0, steps = 0;

        if (!o.play.empty()) {
            // --- pustanje izvezenih podataka ---
            std::printf("Ucitavam %s\n", o.play.c_str());
            const PvdSeries s = loadPvd(o.play, store, [](int i, int total) {
                if (i == total || i % 20 == 0) { std::printf("  frame %d/%d\r", i, total); std::fflush(stdout); }
            });
            std::printf("\n%d frameova, N = %d, %.0f MB u RAM-u\n", s.frames, s.n, store.bytes() / 1048576.0);
            n = s.n;
            if (!s.scenario.empty()) id = parseScenario(s.scenario);
            scenarioName = s.scenario.empty() ? "?" : s.scenario;
            const fs::path stl = fs::path(s.dir) / "obstacle.stl";
            if (fs::exists(stl)) mesh = loadMesh(stl.string());
            job.done = true;
        } else {
            // --- simulacija ---
            id = parseScenario(o.pos.empty() ? "S10" : o.pos[0]);
            n = 64;
            if (o.pos.size() > 1 && !toInt(o.pos[1], n)) { printUsage(); return 1; }
            if (n < 8) { std::fprintf(stderr, "N >= 8\n"); return 1; }
            SimConfig cfg = makeScenario(id, n);
            applyVizSettings(cfg);   // scenariji samo za prikaz (S5, S10, S11) vec imaju svoja podesavanja
            for (const auto& [k, v] : o.sets) {
                std::string err;
                if (!setConfigValue(cfg, k, v, err)) { std::fprintf(stderr, "--set %s\n", err.c_str()); return 1; }
            }
            if (o.redBlack) { cfg.pressureSolver = PressureSolver::RedBlack; cfg.sorOmega = o.omegaGiven ? o.omega : 1.8f; }
            if (o.jacobi) cfg.pressureSolver = PressureSolver::Jacobi;
            if (o.omegaGiven && cfg.pressureSolver == PressureSolver::RedBlack) cfg.sorOmega = o.omega;
            if (o.K > 0) cfg.jacobiIters = o.K;
            steps = cfg.steps;
            if (o.pos.size() > 2 && (!toInt(o.pos[2], steps) || steps < 0)) { printUsage(); return 1; }
            if (cfg.hasMesh) {
                cfg.mesh.path = resolveData(cfg.mesh.path);
                if (cfg.mesh.path.rfind("builtin:", 0) != 0 && !fs::exists(cfg.mesh.path)) {
                    std::fprintf(stderr, "Nema mreze %s\n", cfg.mesh.path.c_str());
                    return 1;
                }
            }
            if (o.impl != "serial" && o.impl != "omp") { std::fprintf(stderr, "--impl serial|omp\n"); return 3; }
            if (o.impl == "omp" && !openmpAvailable()) { std::fprintf(stderr, "Program je preveden bez OpenMP-a\n"); return 3; }
            // Kao fluid_serial: --threads/--schedule samo uz omp; podrazumijevano sve logicke jezgre i static.
            if (o.impl == "serial" && (o.threads > 1 || !o.schedule.empty())) {
                std::fprintf(stderr, "--threads i --schedule vrijede samo uz --impl omp\n");
                return 1;
            }
            if (o.impl == "omp") {
                if (o.threads <= 0) o.threads = maxThreadCount();
                if (o.schedule.empty()) o.schedule = "static";
                setThreadCount(o.threads);
                if (!setLoopSchedule(o.schedule)) { std::fprintf(stderr, "--schedule static|dynamic\n"); return 1; }
            }
            implLabel = o.impl == "omp" ? fmt("omp, %d niti, %s", o.threads, o.schedule.c_str()) : std::string("serial");

            scenarioName = cfg.name;
            std::printf("fluid_app | %s | N = %d | %d koraka | %s\n", cfg.name.c_str(), n, steps, implLabel.c_str());
            std::printf("Pripremam scenarij (mreza prepreke se prenosi na mrezu simulacije)...\n");
            solver = std::make_unique<FluidSolver>(cfg);
            solver->setOpenMP(o.impl == "omp");
            mesh = solver->obstacleMesh();

            job.solver = solver.get();
            job.steps = steps;
            job.every = o.every > 0 ? o.every : std::max(1, cfg.exportEvery);
            job.store = &store;
            job.maxBytes = o.maxRamMB * 1048576.0;
            if (o.exportOn) {
                VtiWriteOptions vti;
                vti.encoding = VTKExporter::zlibAvailable() ? VtkEncoding::Zlib : VtkEncoding::Raw;
                vti.fields.c = true;
                vti.fields.velocity = false;
                vti.fields.solid = cfg.hasObstacle;
                vti.fields.theta = cfg.useTemperature;
                job.series = std::make_unique<VtiSeriesWriter>(o.exportDir, cfg.name, n, vti);
                if (!job.series->open()) { std::fprintf(stderr, "Ne mogu napraviti %s\n", o.exportDir.c_str()); return 1; }
                if (cfg.hasMesh) writeBinaryStl(mesh, (fs::path(o.exportDir) / "obstacle.stl").string());
            }
        }

        // --- prikaz ---
        const SceneStyle style = sceneStyleFor(id, o.fire, o.shade, o.density);
        ViewerOptions vo;
        vo.width = o.width;
        vo.height = o.height;
        vo.offscreen = offscreen;
        vo.box = o.box;
        vo.gray = o.gray;
        vo.modelsDir = fs::exists("models") ? std::string("models") : (fs::path(FLUID_SOURCE_DIR) / "models").string();

        std::vector<float> c, theta;
        FrameStore::Info   info;
        auto statusLine = [&](std::size_t idx, std::size_t count) {
            return fmt("%s | N = %d | %s | t = %.3f s (korak %d) | frame %zu/%zu", scenarioName.c_str(), n,
                implLabel.c_str(), info.time, info.step, idx + 1, count);
        };

        if (offscreen) {
            if (solver) {
                const auto t0 = Clock::now();
                job.run();
                if (!job.error.empty()) { std::fprintf(stderr, "Greska: %s\n", job.error.c_str()); return 2; }
                std::printf("Simulacija: %.1f s, %zu frameova (%.0f MB)\n",
                    std::chrono::duration<double>(Clock::now() - t0).count(), store.size(), store.bytes() / 1048576.0);
            }
            if (store.size() == 0) { std::fprintf(stderr, "Nema frameova\n"); return 1; }
            Viewer viewer(style, n, mesh, vo);
            auto renderOne = [&](std::size_t i, const std::string& path) {
                store.get(i, c, theta, info);
                viewer.showFrame(c, theta);
                viewer.setStatus(statusLine(i, store.size()));
                const auto t0 = Clock::now();
                const bool ok = viewer.savePng(path);
                std::printf("[%zu/%zu] t = %.3f s -> %s (%.0f ms)\n", i + 1, store.size(), info.time, path.c_str(),
                    1000.0 * std::chrono::duration<double>(Clock::now() - t0).count());
                return ok;
            };
            if (!o.png.empty()) {
                const std::size_t i = o.frame >= 0 ? std::min<std::size_t>(o.frame, store.size() - 1) : store.size() - 1;
                if (!renderOne(i, o.png)) return 1;
            }
            if (!o.pngDir.empty()) {
                fs::create_directories(o.pngDir);
                for (std::size_t i = 0; i < store.size(); ++i)
                    if (!renderOne(i, (fs::path(o.pngDir) / fmt("frame.%04zu.png", i)).string())) return 1;
            }
            return 0;
        }

        // --- interaktivno: simulacija u svojoj niti, prikaz u glavnoj ---
        Viewer      viewer(style, n, mesh, vo);
        std::thread worker;
        if (solver) worker = std::thread([&] { job.run(); });

        int    cur = -1;
        bool   follow = static_cast<bool>(solver);   // dok se racuna: prikazuj najnoviji frame
        bool   playing = !solver;                     // --play: odmah pusti
        bool   doneHandled = !solver;
        double speed = 1.0, acc = 0.0;
        auto   last = Clock::now();
        std::string shownStatus;
        int    shownCount = -1;

        auto show = [&](int i) {
            if (!store.get(static_cast<std::size_t>(i), c, theta, info)) return;
            viewer.showFrame(c, theta);
            cur = i;
        };

        Viewer::Callbacks cb;
        cb.onTick = [&] {
            const auto now = Clock::now();
            const double dt = std::chrono::duration<double>(now - last).count();
            last = now;
            const int  count = static_cast<int>(store.size());
            const bool running = !job.done;
            bool changed = false;

            if (!doneHandled && job.done) {
                doneHandled = true;
                std::lock_guard<std::mutex> lock(job.errorMutex);
                if (!job.error.empty()) std::fprintf(stderr, "Greska u simulaciji: %s\n", job.error.c_str());
                if (follow) { follow = false; playing = true; acc = 0.0; if (count > 0) { show(0); changed = true; } }
            }
            if (count > 0) {
                int target = cur < 0 ? 0 : cur;
                if (follow) target = count - 1;
                else if (playing) {
                    acc += dt * o.fps * speed;
                    const int adv = static_cast<int>(acc);
                    acc -= adv;
                    target = cur + adv;
                    if (target >= count) {
                        if (running) { follow = true; target = count - 1; }
                        else target %= count;
                    }
                }
                if (target != cur) { show(target); changed = true; }
            }

            std::string st = count > 0 ? statusLine(static_cast<std::size_t>(cur), static_cast<std::size_t>(count))
                                       : fmt("%s | N = %d", scenarioName.c_str(), n);
            st += follow ? "  [UZIVO]" : (playing ? fmt("  [PLAY %gx]", speed) : std::string("  [PAUZA]"));
            if (running)
                st += fmt("\nRacunam: korak %d/%d (%.0f %%) | %.2f koraka/s", job.stepDone.load(), job.steps,
                    job.steps > 0 ? 100.0 * job.stepDone.load() / job.steps : 100.0, job.stepsPerSecond.load());
            if (job.ramFull) st += "\nRAM limit za frameove je dostignut (--max-ram); novi frameovi se ne cuvaju";
            if (st != shownStatus || count != shownCount) {
                viewer.setStatus(st);
                viewer.setSlider(count, std::max(cur, 0));
                shownStatus = st;
                shownCount = count;
                changed = true;
            }
            if (changed) viewer.render();
        };
        cb.onKey = [&](const std::string& k) {
            const int count = static_cast<int>(store.size());
            if (k == "space") {
                if (follow) { follow = false; playing = false; }
                else { playing = !playing; acc = 0.0; }
            } else if (k == "Right" || k == "Left") {
                follow = playing = false;
                if (count > 0) show(std::clamp(cur + (k == "Right" ? 1 : -1), 0, count - 1));
            } else if (k == "Home") {
                follow = false;
                if (count > 0) show(0);
            } else if (k == "End") {
                if (!job.done) follow = true;
                else if (count > 0) { playing = false; show(count - 1); }
            } else if (k == "plus" || k == "KP_Add" || k == "equal") {
                speed = std::min(8.0, speed * 2.0);
            } else if (k == "minus" || k == "KP_Subtract") {
                speed = std::max(0.125, speed / 2.0);
            } else if (k == "r" || k == "R") {
                viewer.resetCamera();
            } else if (k == "s" || k == "S") {
                const std::string path = fmt("fluid_app_%s_N%d_%06d.png", scenarioName.c_str(), n, info.step);
                if (viewer.savePng(path)) std::printf("Slika: %s\n", fs::absolute(path).string().c_str());
            } else if (k == "q" || k == "Q" || k == "Escape") {
                viewer.quit();
                return;
            }
            shownStatus.clear();   // osvjezi tekst i sliku u sljedecem ticku
            viewer.render();
        };
        cb.onSlider = [&](int i) {
            follow = playing = false;
            if (i != cur) show(i);
            shownStatus.clear();
            viewer.render();
        };

        viewer.run(cb);

        job.stop = true;
        if (worker.joinable()) worker.join();
        return 0;
    } catch (const std::exception& e) {
        std::fprintf(stderr, "Greska: %s\n", e.what());
        return 1;
    }
}
