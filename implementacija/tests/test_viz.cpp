#include <gtest/gtest.h>

#include <algorithm>
#include <fstream>
#include <iterator>
#include <cmath>
#include <numeric>
#include <string>
#include <vector>

#include "FluidSolver.h"
#include "HashNoise.h"
#include "MeshVoxelizer.h"
#include "ModelAnimation.h"
#include "Probe.h"
#include "render/AnimatedMesh.h"
#include "render/MovieWriter.h"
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
    EXPECT_TRUE(setConfigValue(cfg, "velocityAdvection", "maccormack", err));
    EXPECT_EQ(cfg.velocityAdvection, AdvectionScheme::MacCormack);
    EXPECT_FALSE(setConfigValue(cfg, "velocityAdvection", "bfecc", err));   // uklonjeno (nije se koristilo)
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

// Postepeni start (S10, S11): u prvom koraku izvor ne dodaje ni dim ni brzinu.
TEST(GaussianSource, RampTimeStartsFromZero) {
    SimConfig cfg = gaussianS1(16);
    cfg.gaussian.rampTime = 0.5f;
    FluidSolver s(cfg);
    s.applySource();   // t = 0
    for (float c : s.grid().c) EXPECT_EQ(c, 0.0f);
    for (float w : s.grid().w) EXPECT_EQ(w, 0.0f);
    for (int i = 0; i < 20; ++i) s.step();
    EXPECT_GT(std::accumulate(s.grid().c.begin(), s.grid().c.end(), 0.0), 0.0);
}

// pulseAmplitude > 1 uz pulseInflow (dah zmaja): u pauzi izmedju naleta izvor ne dodaje dim i ne gura brzinu,
// a dim nikad ne postaje negativan.
TEST(GaussianSource, PulseAboveOnePausesSmokeAndInflow) {
    SimConfig cfg = gaussianS1(16);
    cfg.gaussian.pulseAmplitude = 1.5f;
    cfg.gaussian.pulseFrequency = 1.0f;
    cfg.gaussian.pulseInflow = true;
    FluidSolver s(cfg);
    for (int i = 0; i < 150; ++i) s.step();     // t = 0.75 s: sin = -1, puls = max(0, 1 - 1.5) = 0
    const std::vector<float> c0 = s.grid().c, w0 = s.grid().w;
    s.applySource();
    EXPECT_EQ(s.grid().c, c0);
    EXPECT_EQ(s.grid().w, w0);
    EXPECT_TRUE(s.computeDiagnostics().ok());
}

// Usmjereni mlaz (S10): ciljna brzina vazi i duz ose mlaza, daleko od Gaussovog oblaka; dim se ne siri tamo.
TEST(GaussianSource, JetLengthPushesAlongAxisOnly) {
    SimConfig cfg = gaussianS1(32);
    cfg.gaussian.inflowSpeed = 0.5f;
    cfg.gaussian.noiseAmplitude = 0.0f;
    const int i = 16, j = 15, k = 10;          // stranica w na z = 0.31 m, ~0.16 m iznad izvora (z = 0.15)
    FluidSolver plain(cfg);
    plain.applySource();
    EXPECT_EQ(plain.grid().w[plain.grid().idxW(i, j, k)], 0.0f);
    cfg.gaussian.jetLength = 0.25f;
    FluidSolver jet(cfg);
    jet.applySource();
    const Grid3D& g = jet.grid();
    EXPECT_GT(g.w[g.idxW(i, j, k)], 0.02f);
    EXPECT_EQ(g.w[g.idxW(i, j, 20)], 0.0f);    // iza kraja mlaza (z = 0.625 m) nista
    EXPECT_EQ(g.w[g.idxW(3, 3, k)], 0.0f);     // daleko od ose nista
    EXPECT_EQ(jet.sourceCellCount(), plain.sourceCellCount());   // dim samo oko izvora
}

// Nepravilni naleti (S10, S11): uz veliku amplitudu izvor u nekim trenucima miruje (faktor se odsijece na 0),
// a dim nikad ne postaje negativan; korak u kojem miruje se nadje istom formulom kao u FluidSolver.cpp.
TEST(GaussianSource, GustsCanPauseSourceAndNeverGoNegative) {
    SimConfig cfg = gaussianS1(16);
    cfg.gaussian.pulseAmplitude = 0.0f;
    cfg.gaussian.gustAmplitude = 3.0f;
    cfg.gaussian.gustFrequency = 1.0f;
    int pause = -1;
    for (int n = 1; n < 400 && pause < 0; ++n) {
        const double ft = 6.283185307179586 * static_cast<double>(static_cast<float>(n) * cfg.dt);
        const double sum = 0.55 * std::sin(ft) + 0.30 * std::sin(2.13 * ft + 1.7) + 0.15 * std::sin(4.37 * ft + 4.1);
        if (1.0 + 3.0 * sum < -0.05) pause = n;
    }
    ASSERT_GT(pause, 0);
    FluidSolver s(cfg);
    for (int i = 0; i < pause; ++i) s.step();
    const std::vector<float> c0 = s.grid().c, w0 = s.grid().w;
    s.applySource();
    EXPECT_EQ(s.grid().c, c0);
    EXPECT_EQ(s.grid().w, w0);
    for (float c : s.grid().c) EXPECT_GE(c, 0.0f);
    EXPECT_TRUE(s.computeDiagnostics().ok());
}

// Njihanje mlaza: uz wobbleAngle > 0 izvor sa uspravnim mlazom zadaje i vodoravnu brzinu; bez njega ne.
TEST(GaussianSource, WobbleTiltsInflowDirection) {
    SimConfig cfg = gaussianS1(16);
    cfg.gaussian.noiseAmplitude = 0.0f;
    cfg.gaussian.wobbleAngle = 0.3f;
    cfg.gaussian.wobbleFrequency = 1.0f;
    auto horizontalAfterSource = [](const SimConfig& c) {
        FluidSolver s(c);
        for (int i = 0; i < 30; ++i) s.step();     // t = 0.15 s: nagib nije 0
        std::fill(s.grid().u.begin(), s.grid().u.end(), 0.0f);
        std::fill(s.grid().v.begin(), s.grid().v.end(), 0.0f);
        s.applySource();
        float m = 0.0f;
        for (float x : s.grid().u) m = std::max(m, std::fabs(x));
        for (float x : s.grid().v) m = std::max(m, std::fabs(x));
        return m;
    };
    EXPECT_GT(horizontalAfterSource(cfg), 0.005f);
    cfg.gaussian.wobbleAngle = 0.0f;
    EXPECT_EQ(horizontalAfterSource(cfg), 0.0f);
}

TEST(SmokeDecay, FadesSmokeOnlyWhenEnabled) {
    SimConfig cfg = makeScenario(ScenarioId::S0, 16);
    cfg.smokeDecay = 2.0f;
    FluidSolver a(cfg);
    std::fill(a.grid().c.begin(), a.grid().c.end(), 0.5f);
    a.applyForces();
    for (float c : a.grid().c) EXPECT_FLOAT_EQ(c, 0.5f * (1.0f - 2.0f * cfg.dt));
    cfg.smokeDecay = 0.0f;
    FluidSolver b(cfg);
    std::fill(b.grid().c.begin(), b.grid().c.end(), 0.5f);
    b.applyForces();
    for (float c : b.grid().c) EXPECT_EQ(c, 0.5f);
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

// S10 (zmaj) i S11 (cajnik): model stane u kutiju, izvor je u slobodnom prostoru, a kod zmaja je put iz izvora
// duboko u ustima naprijed duz ose usta slobodan (dim moze izaci iz usta).
TEST(S10S11, ModelFitsAndSourceIsInFreeSpace) {
    for (ScenarioId id : {ScenarioId::S10, ScenarioId::S11}) {
        SimConfig cfg = makeScenario(id, 64);
        EXPECT_TRUE(cfg.vizOnly);
        ASSERT_TRUE(cfg.hasMesh);
        EXPECT_GT(cfg.gaussian.rampTime, 0.0f);
        cfg.mesh.path = std::string(FLUID_SOURCE_DIR) + "/" + cfg.mesh.path;
        FluidSolver s(cfg);
        const Grid3D& g = s.grid();
        auto solid = [&](double x, double y, double z) {
            return g.isSolid(static_cast<int>(x * g.n()), static_cast<int>(y * g.n()), static_cast<int>(z * g.n()));
        };
        const auto& gs = cfg.gaussian;
        EXPECT_GT(s.sourceCellCount(), 10u) << scenarioName(id);
        EXPECT_FALSE(solid(gs.cx, gs.cy, gs.cz)) << scenarioName(id);
        const MeshBounds b = s.obstacleMesh().bounds();
        EXPECT_GT(std::min({b.lo.x, b.lo.y, b.lo.z}), 0.0) << scenarioName(id);
        EXPECT_LT(std::max({b.hi.x, b.hi.y, b.hi.z}), 1.0) << scenarioName(id);
        if (id == ScenarioId::S10) {
            const double len = std::sqrt(gs.inflowU * gs.inflowU + gs.inflowV * gs.inflowV + gs.inflowSpeed * gs.inflowSpeed);
            const double dx = gs.inflowU / len, dy = gs.inflowV / len, dz = gs.inflowSpeed / len;
            for (double d : {0.03, 0.08, 0.15})
                EXPECT_FALSE(solid(gs.cx + d * dx, gs.cy + d * dy, gs.cz + d * dz)) << "ispred usta " << d;
            EXPECT_FALSE(cfg.gaussian.pulseInflow);   // kontinuiran izlazak dima, bez ispuhivanja
            EXPECT_GT(cfg.gaussian.jetLength, 0.0f);
        }
        for (int i = 0; i < 20; ++i) s.step();
        EXPECT_TRUE(s.computeDiagnostics().ok()) << scenarioName(id);
    }
}

// Celije izvora se traze samo u kvadru oko izvora (Source.cpp); lista mora biti ista kao pretraga cijele mreze.
TEST(GaussianSource, BoundedSearchFindsAllCells) {
    SimConfig cfg = makeScenario(ScenarioId::S10, 48);
    cfg.mesh.path = std::string(FLUID_SOURCE_DIR) + "/" + cfg.mesh.path;
    FluidSolver   s(cfg);
    const Grid3D& g = s.grid();
    const auto&   gs = cfg.gaussian;
    const int     n = g.n();
    const double  h = 1.0 / n;
    std::size_t   expected = 0;
    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) {
                const double dx = (i + 0.5) * h - gs.cx, dy = (j + 0.5) * h - gs.cy, dz = (k + 0.5) * h - gs.cz;
                const double w = std::exp(-(dx * dx + dy * dy + dz * dz) / (double(gs.sigma) * gs.sigma));
                if (w >= 1e-3 && g.isFluid(i, j, k)) ++expected;
            }
    EXPECT_GT(expected, 10u);
    EXPECT_EQ(s.sourceCellCount(), expected);
}

namespace {
SimConfig s12(int n) {
    SimConfig cfg = makeScenario(ScenarioId::S12, n);
    cfg.mesh.path = std::string(FLUID_SOURCE_DIR) + "/" + cfg.mesh.path;
    return cfg;
}
}  // namespace

TEST(S12AnimatedDragon, TrackLoadsAndInterpolates) {
    const SimConfig cfg = s12(32);
    EXPECT_TRUE(cfg.vizOnly);
    EXPECT_TRUE(cfg.animation.enabled);
    EXPECT_TRUE(cfg.mesh.placed);
    const ModelAnimation a = loadModelAnimation(cfg.mesh.path);
    ASSERT_GT(a.sampleCount(), 40);
    EXPECT_EQ(a.meshPaths.size(), static_cast<std::size_t>(a.sampleCount()));
    EXPECT_NEAR(a.sampleDt, 1.0 / 12.0, 1e-6);
    // Animacija traje krace od scenarija: poslije zadnjeg uzorka model miruje.
    EXPECT_LT((a.sampleCount() - 1) * a.sampleDt, cfg.steps * cfg.dt);
    EXPECT_EQ(a.sampleAt(-1.0), 0);
    EXPECT_EQ(a.sampleAt(1e6), a.sampleCount() - 1);
    EXPECT_EQ(a.sampleAt(2.4 * a.sampleDt), 2);
    EXPECT_EQ(a.sampleAt(2.6 * a.sampleDt), 3);

    // Usta: zatvorena na pocetku i na kraju, potpuno otvorena negdje u sredini.
    EXPECT_LT(a.mouthAt(0.0).open, 0.05);
    EXPECT_LT(a.mouthAt(1e6).open, 0.05);
    double maxOpen = 0.0, tMax = 0.0;
    for (int s = 0; s < a.sampleCount(); ++s)
        if (a.mouth[s].open > maxOpen) { maxOpen = a.mouth[s].open; tMax = s * a.sampleDt; }
    EXPECT_NEAR(maxOpen, 1.0, 1e-6);
    EXPECT_GT(tMax, 1.5);
    EXPECT_LT(tMax, 5.0);

    // Polovina izmedju dva uzorka: polozaj je srednja vrijednost, smjer jedinicni.
    const MouthState m0 = a.mouth[10], m1 = a.mouth[11], mh = a.mouthAt(10.5 * a.sampleDt);
    EXPECT_NEAR(mh.x, 0.5 * (m0.x + m1.x), 1e-9);
    EXPECT_NEAR(mh.open, 0.5 * (m0.open + m1.open), 1e-9);
    EXPECT_NEAR(mh.dx * mh.dx + mh.dy * mh.dy + mh.dz * mh.dz, 1.0, 1e-9);
    for (const MouthState& m : a.mouth) {
        EXPECT_GT(std::min({m.x, m.y, m.z}), 0.05);
        EXPECT_LT(std::max({m.x, m.y, m.z}), 0.95);
    }
}

TEST(S12AnimatedDragon, ObstacleMovesAndSmokeFollowsMouth) {
    SimConfig cfg = s12(32);
    cfg.jacobiIters = 10;   // brz test; tacnost pritiska i ostrina dima ovdje nisu bitni
    cfg.scalarAdvection = AdvectionScheme::SemiLagrange;
    cfg.vorticityEps = 0.0f;
    FluidSolver   s(cfg);
    const Grid3D& g = s.grid();
    EXPECT_EQ(s.animationSample(), 0);
    const MeshBounds b = s.obstacleMesh().bounds();
    EXPECT_GT(std::min({b.lo.x, b.lo.y, b.lo.z}), 0.0);
    EXPECT_LT(std::max({b.hi.x, b.hi.y, b.hi.z}), 1.0);
    EXPECT_GT(s.meshStats().meshVolume, 4.0e-4);                      // puno tijelo, ne suplja ljuska
    EXPECT_GT(s.meshStats().gridVolume, 0.7 * s.meshStats().meshVolume);

    auto solidCellsEmpty = [&] {
        for (std::size_t i = 0; i < g.cellCount(); ++i)
            if (g.solid[i] && (g.c[i] != 0.0f || g.theta[i] != 0.0f)) return false;
        return true;
    };

    // Usta su na pocetku zatvorena: nema dima. Poslije 20 koraka (0.1 s) prepreka je vec u drugom uzorku.
    for (int i = 0; i < 20; ++i) s.step();
    EXPECT_EQ(s.animationSample(), 1);
    EXPECT_EQ(s.mouthScale(), 0.0f);
    EXPECT_EQ(s.computeDiagnostics().smokeTotal, 0.0);

    // t = 2.6 s: usta su sirom otvorena, izvor je u slobodnom prostoru i dim izlazi.
    const int target = static_cast<int>(std::lround(2.6 / cfg.dt));
    std::vector<int> seen;
    while (s.stepCount() < target) {
        s.step();
        if (seen.empty() || seen.back() != s.animationSample()) seen.push_back(s.animationSample());
    }
    EXPECT_GT(seen.size(), 25u);                         // prepreka se zaista mijenjala
    EXPECT_TRUE(std::is_sorted(seen.begin(), seen.end()));
    EXPECT_GT(s.mouthScale(), 0.9f);
    EXPECT_GT(s.sourceCellCount(), 0u);
    const auto& gs = s.config().gaussian;
    EXPECT_FALSE(g.isSolid(int(gs.cx * g.n()), int(gs.cy * g.n()), int(gs.cz * g.n())));
    const Diagnostics d = s.computeDiagnostics();
    EXPECT_TRUE(d.ok());
    EXPECT_GT(d.smokeTotal, 0.0);
    EXPECT_TRUE(solidCellsEmpty());
}

// Zatvaranje rupa prije remesh-a (tools/prepare_fatalis.py) ne smije zatvoriti usta: u svakom uzorku sa
// otvorenim ustima izvor i prostor ispred njega su slobodni, a tijelo je puno (ima cvrstih celija).
TEST(S12AnimatedDragon, MouthIsOpenSpaceInEverySample) {
    const SimConfig      cfg = s12(64);
    const ModelAnimation a = loadModelAnimation(cfg.mesh.path);
    MeshObstacle         mc = cfg.mesh;
    int                  checked = 0;
    for (int s = 0; s < a.sampleCount(); ++s) {
        const MouthState& m = a.mouth[static_cast<std::size_t>(s)];
        if (m.open < 0.5) continue;
        mc.path = a.meshPaths[static_cast<std::size_t>(s)];
        Grid3D g(64);
        const VoxelizeStats st = voxelizeMesh(buildPlacedMesh(mc), g, mc);
        // Tijelo je puno (ne suplja ljuska): uzorkovana zapremina je blizu zapremine mreze (~500 cm^3).
        EXPECT_GT(st.meshVolume, 4.0e-4) << "uzorak " << s;
        EXPECT_GT(st.gridVolume, 0.8 * st.meshVolume) << "uzorak " << s;
        EXPECT_GT(st.solidCells + st.cutCells, 300u) << "uzorak " << s;
        EXPECT_EQ(st.unbalancedColumns, 0u) << "uzorak " << s;
        auto solid = [&](double x, double y, double z) {
            return g.isSolid(static_cast<int>(x * 64), static_cast<int>(y * 64), static_cast<int>(z * 64));
        };
        EXPECT_FALSE(solid(m.x, m.y, m.z)) << "izvor, uzorak " << s;
        for (double d : {0.03, 0.06, 0.10})
            EXPECT_FALSE(solid(m.x + d * m.dx, m.y + d * m.dy, m.z + d * m.dz)) << "ispred usta " << d << ", uzorak " << s;
        ++checked;
    }
    EXPECT_GT(checked, 20);
}

// Mreza za prikaz (prikaz.bin) ima isti broj uzoraka i isto vrijeme kao prepreka, a usta u njoj su tamo gdje je
// izvor u simulaciji (prikaz i dim se ne smiju razilaziti).
TEST(S12AnimatedDragon, DisplayMeshMatchesSimulation) {
    const SimConfig      cfg = s12(32);
    const ModelAnimation a = loadModelAnimation(cfg.mesh.path);
    const std::string    dir = std::string(FLUID_SOURCE_DIR) + "/models/fatalis_anim";
    const AnimatedMesh   m = loadAnimatedMesh(dir);
    ASSERT_FALSE(m.empty());
    EXPECT_EQ(static_cast<int>(m.frames.size()), a.sampleCount());
    EXPECT_DOUBLE_EQ(m.sampleDt, a.sampleDt);
    EXPECT_GT(m.pointCount, 1000u);
    EXPECT_EQ(m.uv.size(), 2u * m.pointCount);
    EXPECT_EQ(m.tris.size(), 3u * m.triMaterial.size());
    EXPECT_GE(m.textures.size(), 3u);
    for (const std::string& t : m.textures) EXPECT_FALSE(t.empty());   // sve teksture postoje

    // Interpolacija: na uzorku tacno uzorak, na pola puta srednja vrijednost, poslije kraja zadnji uzorak.
    std::vector<float> p;
    m.positionsAt(5 * m.sampleDt, p);
    EXPECT_EQ(p, m.frames[5]);
    m.positionsAt(5.5 * m.sampleDt, p);
    EXPECT_NEAR(p[7], 0.5f * (m.frames[5][7] + m.frames[6][7]), 1e-6f);
    m.positionsAt(1e6, p);
    EXPECT_EQ(p, m.frames.back());

    // Izvor je blizu povrsi glave: najbliza tacka modela je na manje od 5 cm u svakom uzorku.
    for (int s = 0; s < a.sampleCount(); s += 8) {
        const MouthState& mo = a.mouth[static_cast<std::size_t>(s)];
        const auto&       f = m.frames[static_cast<std::size_t>(s)];
        double            best = 1e9;
        for (std::size_t i = 0; i < m.pointCount; ++i) {
            const double dx = f[3 * i] - mo.x, dy = f[3 * i + 1] - mo.y, dz = f[3 * i + 2] - mo.z;
            best = std::min(best, dx * dx + dy * dy + dz * dz);
        }
        EXPECT_LT(std::sqrt(best), 0.05) << "uzorak " << s;
    }
}

// GIF i AVI pisaci za fluid_app (bez VTK-a): ispravna zaglavlja, broj frameova i zatvoren fajl.
TEST(MovieWriter, GifAndAviHaveValidStructure) {
    const std::string dir = ::testing::TempDir();
    const int w = 16, h = 10;
    std::vector<std::uint8_t> rgb(static_cast<std::size_t>(w) * h * 3);
    auto readAll = [](const std::string& p) {
        std::ifstream in(p, std::ios::binary);
        return std::vector<std::uint8_t>((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    };
    auto u32 = [](const std::vector<std::uint8_t>& b, std::size_t i) {
        return std::uint32_t(b[i]) | std::uint32_t(b[i + 1]) << 8 | std::uint32_t(b[i + 2]) << 16 | std::uint32_t(b[i + 3]) << 24;
    };

    GifWriter gif;
    ASSERT_TRUE(gif.open(dir + "/t.gif", w, h, 10.0));
    for (int f = 0; f < 3; ++f) {
        for (std::size_t i = 0; i < rgb.size(); ++i) rgb[i] = static_cast<std::uint8_t>((i * 37 + f * 91) & 0xFF);
        ASSERT_TRUE(gif.addFrame(rgb.data()));
    }
    ASSERT_TRUE(gif.close());
    const auto g = readAll(dir + "/t.gif");
    ASSERT_GT(g.size(), 13u);
    EXPECT_EQ(std::string(g.begin(), g.begin() + 6), "GIF89a");
    EXPECT_EQ(g[6] | g[7] << 8, w);
    EXPECT_EQ(g[8] | g[9] << 8, h);
    EXPECT_EQ(g.back(), 0x3B);
    EXPECT_EQ(std::count(g.begin(), g.end(), std::uint8_t{0x2C}) >= 3, true);

    MjpegAviWriter avi;
    ASSERT_TRUE(avi.open(dir + "/t.avi", w, h, 25.0));
    const std::uint8_t fake[5] = {0xFF, 0xD8, 1, 0xFF, 0xD9};   // pisac ne dekodira JPEG, samo ga pakuje
    for (int f = 0; f < 4; ++f) ASSERT_TRUE(avi.addJpeg(fake, sizeof fake));
    ASSERT_TRUE(avi.close());
    const auto a = readAll(dir + "/t.avi");
    ASSERT_GT(a.size(), 220u);
    EXPECT_EQ(std::string(a.begin(), a.begin() + 4), "RIFF");
    EXPECT_EQ(std::string(a.begin() + 8, a.begin() + 12), "AVI ");
    EXPECT_EQ(u32(a, 4) + 8, a.size());
    EXPECT_EQ(u32(a, 48), 4u);                       // avih: broj frameova
    EXPECT_EQ(u32(a, 64), static_cast<std::uint32_t>(w));
    EXPECT_EQ(u32(a, 140), 4u);                      // strh: duzina
    EXPECT_EQ(std::string(a.begin() + 220, a.begin() + 224), "movi");
    const std::string all(a.begin(), a.end());
    EXPECT_NE(all.find("idx1"), std::string::npos);

    std::vector<std::uint8_t> small;
    int sw = 0, sh = 0;
    downscaleRgb(rgb, w, h, 0.5, small, sw, sh);
    EXPECT_EQ(sw, 8);
    EXPECT_EQ(sh, 4);
    EXPECT_EQ(small.size(), static_cast<std::size_t>(sw) * sh * 3);
}

// ---- S13: aerotunel ----

TEST(Probe, EstimatesFrequencyOfNoisySine) {
    std::vector<double> t, v;
    for (int i = 0; i <= 800; ++i) {
        const double tt = 0.005 * i;
        t.push_back(tt);
        // 1.8 Hz oko srednje vrijednosti 0.3, plus prelazni period (eksponencijalni pomak) koji se odbacuje
        v.push_back(0.3 + 0.6 * std::sin(2.0 * 3.141592653589793 * 1.8 * tt) + 2.0 * std::exp(-tt / 0.2));
    }
    const FrequencyEstimate fe = estimateFrequency(t, v, 1.0);
    EXPECT_NEAR(fe.frequency, 1.8, 0.02);
    EXPECT_NEAR(fe.amplitude, 0.6, 0.02);
    EXPECT_GE(fe.crossings, 5);
    // Konstantan signal nema perioda.
    EXPECT_EQ(estimateFrequency(t, std::vector<double>(t.size(), 1.0), 0.0).frequency, 0.0);
}

TEST(S13WindTunnel, CylinderSpansFullHeight) {
    SimConfig cfg = makeScenario(ScenarioId::S13, 32);
    FluidSolver   s(cfg);
    const Grid3D& g = s.grid();
    const int     n = g.n();
    auto solidInLayer = [&](int k) {
        int cnt = 0;
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) cnt += g.solid[g.idxC(i, j, k)] ? 1 : 0;
        return cnt;
    };
    const int mid = solidInLayer(n / 2);
    EXPECT_GT(mid, 0);
    for (int k = 0; k < n; ++k) EXPECT_EQ(solidInLayer(k), mid) << "sloj k = " << k;
    // Stub je ispred sredine kutije (x < 0.35), da iza njega ima mjesta za vrtloznu stazu.
    const MeshBounds b = s.obstacleMesh().bounds();
    EXPECT_LT(b.hi.x, 0.35);
    EXPECT_NEAR(b.hi.y - b.lo.y, cfg.mesh.size, 1e-6);
}

TEST(S13WindTunnel, DyeStripesAtInlet) {
    SimConfig cfg = makeScenario(ScenarioId::S13, 64);
    FluidSolver   s(cfg);
    s.applySource();
    const Grid3D& g = s.grid();
    const int     n = g.n();
    const int     kMid = n / 2;
    int stripes = 0;
    bool prev = false;
    for (int j = 0; j < n; ++j) {
        const bool dyed = g.c[g.idxC(0, j, kMid)] == 1.0f;
        EXPECT_EQ(g.c[g.idxC(1, j, kMid)] == 1.0f, dyed) << "j = " << j;
        EXPECT_EQ(g.c[g.idxC(2, j, kMid)], 0.0f);   // boja se dodaje samo u prve dvije kolone
        if (dyed && !prev) ++stripes;
        prev = dyed;
    }
    int expected = 0;   // pruge sa sredinom y_m = dyeSpacing (m + 1/2) < 1
    while (cfg.tunnel.dyeSpacing * (expected + 0.5) < 1.0) ++expected;
    EXPECT_EQ(stripes, expected);
    // Izvan tankog lista oko z = 0.5 nema boje.
    for (int j = 0; j < n; ++j) EXPECT_EQ(g.c[g.idxC(0, j, 2)], 0.0f);
}

// Tok kroz zid x = 0 je U * povrsina, jednak toku kroz izlaz i kroz svaku ravan x = const (nestisljivost).
TEST(S13WindTunnel, InflowEqualsOutflowAndMassIsConserved) {
    SimConfig cfg = makeScenario(ScenarioId::S13, 32);
    cfg.jacobiIters = 80;
    FluidSolver s(cfg);
    EXPECT_EQ(s.tunnelSpeed(), 0.0f);   // postepeni start
    const int rampSteps = static_cast<int>(std::lround(cfg.tunnel.rampTime / cfg.dt));
    for (int i = 0; i < rampSteps + 20; ++i) s.step();
    EXPECT_FLOAT_EQ(s.tunnelSpeed(), cfg.tunnel.speed);

    const Grid3D& g = s.grid();
    const int     n = g.n();
    const double  h = g.h();
    auto flux = [&](int i) {
        double f = 0.0;
        for (int k = 0; k < n; ++k)
            for (int j = 0; j < n; ++j) {
                const std::size_t f0 = g.idxU(i, j, k);
                const double a = (i == 0 || i == n) ? (g.u[f0] != 0.0f ? 1.0 : 0.0) : g.au[f0];
                f += a * g.u[f0] * h * h;
            }
        return f;
    };
    EXPECT_NEAR(flux(0), cfg.tunnel.speed * 1.0, 1e-5);   // stub ne dodiruje zid x = 0
    EXPECT_NEAR(flux(n), flux(0), 1e-5);
    for (int i : { n / 4, n / 2, 3 * n / 4 }) EXPECT_NEAR(flux(i), flux(0), 0.03) << "ravan i = " << i;
    EXPECT_LT(s.computeDiagnostics().maxDivergence, 0.05);
    EXPECT_TRUE(s.computeDiagnostics().ok());
    // Iza stuba je brzina manja nego sa strane (trag).
    const Vec3 wake = s.velocityAt({ 0.36f, 0.5f, 0.5f });
    const Vec3 side = s.velocityAt({ 0.36f, 0.15f, 0.5f });
    EXPECT_LT(wake.x, 0.6f * side.x);
}

// ---- S14: crtanje dimom (UserSource) ----

TEST(S14UserSource, PaintsSmokeOnlyWhileActiveAndPushesFlow) {
    SimConfig cfg = makeScenario(ScenarioId::S14, 32);
    cfg.jacobiIters = 20;
    FluidSolver s(cfg);
    for (int i = 0; i < 5; ++i) s.step();
    EXPECT_EQ(s.computeDiagnostics().smokeTotal, 0.0);   // prazna kutija: bez cetkice nema dima

    UserSource b;
    b.active = true;
    b.pos = { 0.3f, 0.5f, 0.4f };
    b.vel = { 1.0f, 0.0f, 0.0f };
    b.push = 0.5f;
    s.setUserSource(b);
    for (int i = 0; i < 10; ++i) s.step();
    const Diagnostics d = s.computeDiagnostics();
    EXPECT_GT(d.smokeTotal, 0.0);
    EXPECT_TRUE(d.ok());   // c ostaje u [0, 1]
    const Grid3D& g = s.grid();
    const int     n = g.n();
    const auto at = [&](float x, float y, float z) {
        return g.c[g.idxC(static_cast<int>(x * n), static_cast<int>(y * n), static_cast<int>(z * n))];
    };
    EXPECT_GT(at(0.3f, 0.5f, 0.4f), 0.3f);                 // dim je kod cetkice
    EXPECT_EQ(at(0.8f, 0.2f, 0.8f), 0.0f);                 // i nigdje daleko
    EXPECT_GT(s.velocityAt({ 0.3f, 0.5f, 0.4f }).x, 0.3f); // pokret misa gura zrak
    if (cfg.useTemperature) EXPECT_GT(g.theta[g.idxC(9, 16, 12)], 0.0f);

    // Pustena cetkica: dim se vise ne dodaje (ukupna kolicina samo blijedi, smokeDecay).
    b.active = false;
    s.setUserSource(b);
    const double before = s.computeDiagnostics().smokeTotal;
    for (int i = 0; i < 10; ++i) s.step();
    EXPECT_LT(s.computeDiagnostics().smokeTotal, before);
}
