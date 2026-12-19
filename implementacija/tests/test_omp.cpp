// OpenMP implementacija mora dati ISTA polja kao serijska, bit-po-bit (E1, hipoteza H1).
// To je moguce jer svaka iteracija paralelne petlje pise samo svoj indeks, a sume idu preko sumSlices
// (Parallel.h) umjesto reduction(+:...). Ako test padne poslije dodavanja #pragma omp u neku petlju,
// u toj petlji niti dijele nesto sto ne bi smjele (race condition) ili se suma racuna drugim redom.
//
// Pokretanje samo ovih testova:  ctest --test-dir build -C Release -R OpenMP
#include <gtest/gtest.h>

#include <string>
#include <vector>

#include "FluidSolver.h"
#include "Parallel.h"
#include "SimConfig.h"

namespace {

constexpr int kN = 24;       // mala mreza: test je brz, a i dalje ima vise k-slojeva po niti
constexpr int kSteps = 15;
constexpr int kThreads = 4;

struct Case {
    std::string name;
    SimConfig   cfg;
};

SimConfig rb(SimConfig c) {
    c.pressureSolver = PressureSolver::RedBlack;   // isto kao --solver rb --omega 1.8 --K 30
    c.sorOmega = 1.8f;
    c.jacobiIters = 30;
    return c;
}

SimConfig viz(ScenarioId id) {
    SimConfig c = makeScenario(id, kN);
    applyVizSettings(c);
    return c;
}

SimConfig withModel(SimConfig c) {
    c.mesh.path = std::string(FLUID_SOURCE_DIR) + "/" + c.mesh.path;
    return c;
}

// Pokriva sve faze i obje putanje kroz advekciju (semi-Lagrange i MacCormack sa preskakanjem praznih
// celija), Gaussov izvor, vorticity confinement, cuvanje kolicine dima, kuglu, mrezu i oba rjesavaca.
std::vector<Case> cases() {
    std::vector<Case> v;
    for (ScenarioId id : { ScenarioId::S1, ScenarioId::S2, ScenarioId::S3 }) {
        v.push_back({ std::string(scenarioName(id)) + "_jacobi", makeScenario(id, kN) });
        v.push_back({ std::string(scenarioName(id)) + "_rb", rb(makeScenario(id, kN)) });
        v.push_back({ std::string(scenarioName(id)) + "_viz_rb", rb(viz(id)) });
    }
    v.push_back({ "S5", makeScenario(ScenarioId::S5, kN) });
    SimConfig tree = rb(viz(ScenarioId::S2));     // kao bench/run_viz.py --rb za S2
    tree.hasMesh = true;
    tree.hasObstacle = false;
    tree.mesh = MeshObstacle{};
    tree.mesh.path = "builtin:tree";
    tree.mesh.cz = 0.35;
    tree.mesh.size = 0.5;
    v.push_back({ "S2_viz_rb_drvo", tree });
    v.push_back({ "S9", withModel(makeScenario(ScenarioId::S9, kN)) });
    v.push_back({ "S10", withModel(makeScenario(ScenarioId::S10, kN)) });
    v.push_back({ "S12", withModel(makeScenario(ScenarioId::S12, kN)) });   // animirana prepreka, izvor prati usta
    v.push_back({ "S13", makeScenario(ScenarioId::S13, kN) });   // aerotunel: ulaz/izlaz kroz zidove x, pruge boje
    // S15-S18: dodatni izvori i prepreke. Dogadjaji su pomjereni na prvih nekoliko koraka, da test (15 koraka) prode
    // kroz paljenje i gasenje izvora i kasni pocetak vjetra.
    SimConfig volcano = makeScenario(ScenarioId::S15, kN);
    volcano.extraSources[0].activeFrom = 5 * volcano.dt;
    v.push_back({ "S15", volcano });
    SimConfig candles = makeScenario(ScenarioId::S16, kN);
    for (std::size_t i = 0; i < candles.extraSources.size(); ++i) {
        candles.extraSources[i].activeFrom = static_cast<float>(i % 4) * 2 * candles.dt;
        candles.extraSources[i].activeUntil = candles.extraSources[i].activeFrom + 8 * candles.dt;
    }
    candles.tunnel.startTime = 6 * candles.dt;
    v.push_back({ "S16", candles });
    SimConfig castle = withModel(makeScenario(ScenarioId::S17, kN));
    for (auto& f : castle.extraSources) f.activeFrom = 3 * castle.dt;
    v.push_back({ "S17", castle });
    v.push_back({ "S18", makeScenario(ScenarioId::S18, kN) });
    return v;
}

void run(FluidSolver& s) {
    for (int i = 0; i < kSteps; ++i) s.step();
}

void expectSameFields(const Grid3D& a, const Grid3D& b, const std::string& name) {
    const struct { const char* f; const std::vector<float>& x; const std::vector<float>& y; } fields[] = {
        { "u", a.u, b.u }, { "v", a.v, b.v }, { "w", a.w, b.w },
        { "p", a.p, b.p }, { "c", a.c, b.c }, { "theta", a.theta, b.theta },
    };
    for (const auto& f : fields) {
        ASSERT_EQ(f.x.size(), f.y.size());
        std::size_t diff = 0, first = f.x.size();
        for (std::size_t i = 0; i < f.x.size(); ++i)
            if (f.x[i] != f.y[i]) { if (diff++ == 0) first = i; }
        EXPECT_EQ(diff, 0u) << name << ": polje " << f.f << " se razlikuje u " << diff << " uzoraka (prvi indeks "
                            << first << ": serijski " << (first < f.x.size() ? f.x[first] : 0.0f) << ", omp "
                            << (first < f.y.size() ? f.y[first] : 0.0f) << ")";
    }
}

}  // namespace

TEST(OpenMP, SerialAndOmpGiveIdenticalFields) {
    if (!openmpAvailable()) GTEST_SKIP() << "program je preveden bez OpenMP-a (FLUID_WITH_OPENMP=OFF)";
    for (const std::string sched : { "static", "dynamic" }) {
        setThreadCount(kThreads);
        ASSERT_TRUE(setLoopSchedule(sched));
        for (const Case& c : cases()) {
            FluidSolver serial(c.cfg);
            FluidSolver omp(c.cfg);
            omp.setOpenMP(true);
            run(serial);
            run(omp);
            expectSameFields(serial.grid(), omp.grid(), c.name + " (" + sched + ")");
            EXPECT_EQ(serial.lastDiagnostics().smokeTotal, omp.lastDiagnostics().smokeTotal) << c.name;
        }
    }
}

// AVX2 jezgro crveno-crnog koraka (Pressure.cpp) daje bit-po-bit isti rezultat kao skalarna petlja: N = 32
// (redovi djeljivi sa 8) i N = 37 (ostatak reda ide skalarno), SOR (omega 1.8) i Gauss-Seidel (omega 1),
// serijski i sa OpenMP-om. Bez AVX2 builda se preskace.
TEST(Simd, Avx2RedBlackIsBitIdenticalToScalar) {
    if (!avx2KernelsBuilt()) GTEST_SKIP() << "prevedeno bez AVX2 (MSVC /arch:AVX2, gcc -DFLUID_AVX2=ON)";
    for (int n : { 32, 37 })
        for (float omega : { 1.8f, 1.0f })
            for (bool useOmp : { false, true }) {
                if (useOmp && !openmpAvailable()) continue;
                SimConfig cfg = makeScenario(ScenarioId::S2, n);   // kugla: i cvrste celije (id == 0) u redovima
                applyVizSettings(cfg);
                cfg.pressureSolver = PressureSolver::RedBlack;
                cfg.sorOmega = omega;
                cfg.jacobiIters = 30;
                setSimdKernels(false);
                FluidSolver scalar(cfg);
                scalar.setOpenMP(useOmp);
                run(scalar);
                setSimdKernels(true);
                FluidSolver simd(cfg);
                simd.setOpenMP(useOmp);
                run(simd);
                expectSameFields(scalar.grid(), simd.grid(),
                                 "N=" + std::to_string(n) + " omega=" + std::to_string(omega) + (useOmp ? " omp" : ""));
            }
    setSimdKernels(true);
}

// Deterministicka suma: isti rezultat za 1, 2, 3 i 4 niti (i serijski), bit-po-bit.
TEST(OpenMP, SumSlicesDoesNotDependOnThreadCount) {
    const int         n = 37;
    std::vector<float> data(static_cast<std::size_t>(n) * 1000);
    for (std::size_t i = 0; i < data.size(); ++i) data[i] = 1.0f / static_cast<float>(1 + (i * 7919) % 1013);
    auto slice = [&](int k) {
        double s = 0.0;
        for (int i = 0; i < 1000; ++i) s += data[static_cast<std::size_t>(k) * 1000 + i];
        return s;
    };
    const double serial = sumSlices(n, false, slice);
    for (int t = 1; t <= 4; ++t) {
        setThreadCount(t);
        EXPECT_EQ(sumSlices(n, true, slice), serial) << t << " niti";
    }
}
