#include <gtest/gtest.h>

#include <algorithm>
#include <numeric>
#include <string>

#include "FluidSolver.h"
#include "HashNoise.h"
#include "SimConfig.h"

// Vrijednosti izracunate nezavisnom Python implementacijom (32-bitna aritmetika). GPU verzija
// mora dati iste brojeve, inace sum nije isti u svim implementacijama.
TEST(HashNoise, MatchesReferenceValues) {
    EXPECT_EQ(hashMix(0u), 0u);
    EXPECT_EQ(hashMix(1u), 0x688990c0u);
    EXPECT_EQ(hashCell(0, 0, 0, 0, 1u), 0x663092ecu);
    EXPECT_EQ(hashCell(5, 7, 11, 123, 1u), 0x7c914b30u);
    EXPECT_EQ(hashCell(63, 0, 31, 799, 42u), 0x51dace06u);
    EXPECT_EQ(hashSigned(5, 7, 11, 123, 1u), -0.02681601047515869f);
}

TEST(HashNoise, IsUniformInSignedUnitRange) {
    double sum = 0.0;
    float lo = 1.0f, hi = -1.0f;
    const int n = 32;
    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) {
                const float x = hashSigned(i, j, k, 7, 3u);
                lo = std::min(lo, x);
                hi = std::max(hi, x);
                sum += x;
            }
    EXPECT_GE(lo, -1.0f);
    EXPECT_LT(hi, 1.0f);
    EXPECT_LT(lo, -0.99f);
    EXPECT_GT(hi, 0.99f);
    EXPECT_NEAR(sum / (n * n * n), 0.0, 0.01);
    EXPECT_NE(hashSigned(1, 2, 3, 4, 5u), hashSigned(1, 2, 3, 5, 5u));
    EXPECT_NE(hashSigned(1, 2, 3, 4, 5u), hashSigned(1, 2, 3, 4, 6u));
}

TEST(VizSettings, SpecificationScenariosHaveNoVizFeatures) {
    for (ScenarioId id : {ScenarioId::S0, ScenarioId::S1, ScenarioId::S2, ScenarioId::S3, ScenarioId::S4}) {
        const SimConfig cfg = makeScenario(id, 16);
        EXPECT_FALSE(cfg.gaussian.enabled);
        EXPECT_EQ(cfg.velocityAdvection, AdvectionScheme::SemiLagrange);
        EXPECT_EQ(cfg.scalarAdvection, AdvectionScheme::SemiLagrange);
        EXPECT_EQ(cfg.vorticityEps, 0.0f);
    }
}

TEST(VizSettings, SmokeScenariosGetSoftSourceSharperAdvectionAndConfinement) {
    for (ScenarioId id : {ScenarioId::S1, ScenarioId::S2, ScenarioId::S3}) {
        SimConfig cfg = makeScenario(id, 16);
        applyVizSettings(cfg);
        EXPECT_TRUE(cfg.gaussian.enabled);
        EXPECT_EQ(cfg.velocityAdvection, AdvectionScheme::SemiLagrange);
        EXPECT_EQ(cfg.scalarAdvection, AdvectionScheme::MacCormack);
        EXPECT_GT(cfg.vorticityEps, 0.0f);
        EXPECT_GE(cfg.steps, 600);
    }
    SimConfig s0 = makeScenario(ScenarioId::S0, 16);
    applyVizSettings(s0);
    EXPECT_FALSE(s0.gaussian.enabled);
    EXPECT_EQ(s0.vorticityEps, 0.0f);
}

TEST(VizSettings, SetConfigValueChangesNamedParameter) {
    SimConfig cfg = makeScenario(ScenarioId::S1, 16);
    std::string err;
    EXPECT_TRUE(setConfigValue(cfg, "vorticityEps", "7.5", err));
    EXPECT_FLOAT_EQ(cfg.vorticityEps, 7.5f);
    EXPECT_TRUE(setConfigValue(cfg, "cx", "0.53", err));
    EXPECT_DOUBLE_EQ(cfg.gaussian.cx, 0.53);
    EXPECT_TRUE(setConfigValue(cfg, "velocityAdvection", "bfecc", err));
    EXPECT_EQ(cfg.velocityAdvection, AdvectionScheme::BFECC);
    EXPECT_FALSE(setConfigValue(cfg, "nepostoji", "1", err));
    EXPECT_FALSE(setConfigValue(cfg, "sigma", "abc", err));
    EXPECT_FALSE(setConfigValue(cfg, "scalarAdvection", "x", err));
}

namespace {
    SimConfig gaussianS1(int n) {
        SimConfig cfg = makeScenario(ScenarioId::S1, n);
        applyVizSettings(cfg);
        return cfg;
    }
}  // namespace

TEST(GaussianSource, InjectsGraduallyWithSoftEdgeAndStaysInRange) {
    FluidSolver s(gaussianS1(32));
    ASSERT_GT(s.sourceCellCount(), 0u);
    s.applySource();
    const auto& c = s.grid().c;
    const auto& gs = s.config().gaussian;
    const float maxStep = gs.smokeRate * s.config().dt * (1.0f + gs.pulseAmplitude) * (1.0f + gs.noiseAmplitude);
    const float cmax = *std::max_element(c.begin(), c.end());
    EXPECT_GT(cmax, 0.0f);
    EXPECT_LE(cmax, maxStep);
    // Rub: celija daleko od centra (> 3 sigma) ne dobija dim.
    const Grid3D& g = s.grid();
    EXPECT_EQ(c[g.idxC(2, 2, 2)], 0.0f);
    for (int i = 0; i < 300; ++i) s.applySource();
    EXPECT_LE(*std::max_element(c.begin(), c.end()), 1.0f);
    EXPECT_GT(*std::max_element(c.begin(), c.end()), 0.9f);
}

TEST(GaussianSource, IsDeterministic) {
    FluidSolver a(gaussianS1(16)), b(gaussianS1(16));
    for (int i = 0; i < 12; ++i) {
        a.step();
        b.step();
    }
    EXPECT_EQ(a.grid().c, b.grid().c);
    EXPECT_EQ(a.grid().w, b.grid().w);
}

TEST(GaussianSource, StopsAfterActiveUntil) {
    SimConfig cfg = gaussianS1(16);
    cfg.gaussian.activeUntil = 2.5f * cfg.dt;   // aktivan samo u koracima 0, 1 i 2
    cfg.gaussian.inflowSpeed = 0.0f;
    FluidSolver s(cfg);
    for (int i = 0; i < 3; ++i) s.step();
    const double before = std::accumulate(s.grid().c.begin(), s.grid().c.end(), 0.0);
    s.applySource();
    const double after = std::accumulate(s.grid().c.begin(), s.grid().c.end(), 0.0);
    EXPECT_GT(before, 0.0);
    EXPECT_EQ(before, after);
}

TEST(GaussianSource, InflowPushesWTowardTargetOnlyNearCenter) {
    SimConfig cfg = gaussianS1(32);
    cfg.gaussian.inflowSpeed = -0.6f;
    cfg.gaussian.noiseAmplitude = 0.0f;
    FluidSolver s(cfg);
    s.applySource();
    const Grid3D& g = s.grid();
    const auto [lo, hi] = std::minmax_element(g.w.begin(), g.w.end());
    EXPECT_LT(*lo, -0.3f);
    EXPECT_GE(*lo, -0.6f);
    EXPECT_EQ(*hi, 0.0f);
    EXPECT_EQ(g.w[g.idxW(2, 2, 20)], 0.0f);
}

// inflowU/inflowV se ranije nisu primjenjivali (izvor je mijenjao samo w i samo kad je inflowSpeed != 0).
TEST(GaussianSource, HorizontalInflowPushesUAndV) {
    SimConfig cfg = gaussianS1(32);
    cfg.gaussian.inflowSpeed = 0.0f;
    cfg.gaussian.inflowU = 0.5f;
    cfg.gaussian.inflowV = -0.4f;
    cfg.gaussian.noiseAmplitude = 0.0f;
    FluidSolver s(cfg);
    s.applySource();
    const Grid3D& g = s.grid();
    const auto [uLo, uHi] = std::minmax_element(g.u.begin(), g.u.end());
    const auto [vLo, vHi] = std::minmax_element(g.v.begin(), g.v.end());
    EXPECT_GT(*uHi, 0.25f);
    EXPECT_LE(*uHi, 0.5f);
    EXPECT_EQ(*uLo, 0.0f);
    EXPECT_LT(*vLo, -0.2f);
    EXPECT_GE(*vLo, -0.4f);
    EXPECT_EQ(*vHi, 0.0f);
    for (float w : g.w) EXPECT_EQ(w, 0.0f);   // cilj 0 za w: w se ne dira
}

TEST(GaussianSource, VizRunStaysValid) {
    for (ScenarioId id : {ScenarioId::S1, ScenarioId::S2, ScenarioId::S3}) {
        SimConfig cfg = makeScenario(id, 16);
        applyVizSettings(cfg);
        FluidSolver s(cfg);
        for (int i = 0; i < 60; ++i) s.step();
        EXPECT_TRUE(s.computeDiagnostics().ok()) << scenarioName(id);
    }
}

TEST(S5InkDrop, IsVizOnlyWaterScenarioWithShortDownwardInjection) {
    EXPECT_EQ(parseScenario("S5"), ScenarioId::S5);
    EXPECT_STREQ(scenarioName(ScenarioId::S5), "S5");
    const SimConfig cfg = makeScenario(ScenarioId::S5, 32);
    EXPECT_TRUE(cfg.vizOnly);
    EXPECT_FLOAT_EQ(cfg.rho, 1000.0f);
    EXPECT_LT(cfg.buoyancyB, 0.0f);
    EXPECT_TRUE(cfg.gaussian.enabled);
    EXPECT_LT(cfg.gaussian.inflowSpeed, 0.0f);
    EXPECT_LE(cfg.gaussian.activeUntil, 0.3f);
    EXPECT_GT(cfg.vorticityEps, 0.0f);
    EXPECT_EQ(cfg.exportEvery, 4);
    SimConfig viz = cfg;
    applyVizSettings(viz);
    EXPECT_EQ(viz.gaussian.inflowSpeed, cfg.gaussian.inflowSpeed);
    EXPECT_EQ(viz.vorticityEps, cfg.vorticityEps);
    EXPECT_EQ(viz.exportEvery, cfg.exportEvery);
}

TEST(S5InkDrop, InkStopsBeingAddedAndSinks) {
    FluidSolver s(makeScenario(ScenarioId::S5, 16));
    const int activeSteps = static_cast<int>(s.config().gaussian.activeUntil / s.config().dt + 0.5f);
    for (int i = 0; i < activeSteps; ++i) s.step();
    auto total = [&] { return std::accumulate(s.grid().c.begin(), s.grid().c.end(), 0.0); };
    auto centroidZ = [&] {
        const Grid3D& g = s.grid();
        double m = 0.0, mz = 0.0;
        for (int k = 0; k < g.n(); ++k)
            for (int j = 0; j < g.n(); ++j)
                for (int i = 0; i < g.n(); ++i) {
                    const double c = g.c[g.idxC(i, j, k)];
                    m += c;
                    mz += c * (k + 0.5) * g.h();
                }
        return m > 0.0 ? mz / m : 0.0;
    };
    const double injected = total();
    const double zStart = centroidZ();
    EXPECT_GT(injected, 0.0);
    for (int i = 0; i < 60; ++i) s.step();
    EXPECT_TRUE(s.computeDiagnostics().ok());
    // Poslije izvora tinta se samo prenosi; conserveScalarMass cuva kolicinu (do ogranicenja c <= 1).
    EXPECT_NEAR(total(), injected, injected * 1e-3);
    EXPECT_LT(centroidZ(), zStart - 0.02);   // tone; na 16^3 oko 4 cm za 0,3 s
}

// S9: hodnik i soba iz models/soba (tools/prepare_room.py). Mreza je vec u koordinatama simulacije.
TEST(S9Room, SourceIsInCorridorAndDoorConnectsToRoom) {
    SimConfig cfg = makeScenario(ScenarioId::S9, 48);
    EXPECT_TRUE(cfg.vizOnly);
    ASSERT_TRUE(cfg.hasMesh);
    cfg.mesh.path = std::string(FLUID_SOURCE_DIR) + "/" + cfg.mesh.path;
    FluidSolver s(cfg);
    const Grid3D& g = s.grid();
    auto cell = [&](double x, double y, double z) {
        return g.isSolid(static_cast<int>(x * g.n()), static_cast<int>(y * g.n()), static_cast<int>(z * g.n()));
    };
    EXPECT_GT(s.sourceCellCount(), 0u);
    EXPECT_LT(cfg.gaussian.cx, 0.194);           // izvor je u hodniku, lijevo od zida sa vratima
    EXPECT_TRUE(cell(0.5, 0.3, 0.6));            // iznad plafona (z = 0.376) je sve cvrsto
    EXPECT_FALSE(cell(0.5, 0.3, 0.2));           // soba
    EXPECT_FALSE(cell(0.10, 0.70, 0.2));         // hodnik
    // Zid sa vratima (x 0.194-0.212) je tanji od celije, pa se provjeravaju stranice u na x = 10/48 = 0.208:
    // ispred vrata su zatvorene, u otvoru vrata (y 0.484-0.618, krilo je otvoreno prema sobi) otvorene.
    auto wallFace = [&](double y, double z) {
        return g.blockedU(10, static_cast<int>(y * g.n()), static_cast<int>(z * g.n()));
    };
    EXPECT_TRUE(wallFace(0.40, 0.2));
    EXPECT_FALSE(wallFace(0.55, 0.2));
    EXPECT_FALSE(wallFace(0.55, 0.34));          // resetka iznad krila vrata propusta dim
    EXPECT_TRUE(cell(0.10, 0.30, 0.2));          // hodnik je zatvoren iza vrata
    for (int i = 0; i < 40; ++i) s.step();
    EXPECT_TRUE(s.computeDiagnostics().ok());
}
