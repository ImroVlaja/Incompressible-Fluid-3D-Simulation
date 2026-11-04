#include <gtest/gtest.h>

#include <cmath>
#include <random>
#include <set>
#include <stdexcept>

#include "FluidSolver.h"
#include "Grid3D.h"
#include "SimConfig.h"

namespace {
constexpr double kPi = 3.14159265358979323846;

// Popuni sve brzine slucajnim vrijednostima u [-1, 1].
void fillRandomVelocity(Grid3D& g, unsigned seed = 42) {
    std::mt19937 rng(seed);
    std::uniform_real_distribution<float> dist(-1.0f, 1.0f);
    for (float& x : g.u) x = dist(rng);
    for (float& x : g.v) x = dist(rng);
    for (float& x : g.w) x = dist(rng);
}
}  // namespace

// ===========================================================================
// Faza 1 - 3D MAC mreza
// ===========================================================================

TEST(Grid3D, CellSizeIsOneOverN) {
    Grid3D g(32);
    EXPECT_EQ(g.n(), 32);
    EXPECT_FLOAT_EQ(g.h(), 1.0f / 32.0f);
}

TEST(Grid3D, RejectsNonPositiveN) {
    EXPECT_THROW(Grid3D(0), std::invalid_argument);
    EXPECT_THROW(Grid3D(-4), std::invalid_argument);
}

TEST(Grid3D, ArraySizesFollowMacLayout) {
    const int n = 5;
    Grid3D g(n);
    EXPECT_EQ(g.u.size(), std::size_t((n + 1) * n * n));
    EXPECT_EQ(g.v.size(), std::size_t(n * (n + 1) * n));
    EXPECT_EQ(g.w.size(), std::size_t(n * n * (n + 1)));
    EXPECT_EQ(g.p.size(), std::size_t(n * n * n));
    EXPECT_EQ(g.c.size(), std::size_t(n * n * n));
    EXPECT_EQ(g.theta.size(), std::size_t(n * n * n));
    EXPECT_EQ(g.solid.size(), std::size_t(n * n * n));
}

// Svaki indeks mora biti jedinstven i pokriti cijeli niz (bijekcija).
TEST(Grid3D, IndexingIsBijective) {
    const int n = 4;
    Grid3D g(n);

    auto check = [](std::size_t count, auto&& forEach) {
        std::set<std::size_t> seen;
        forEach([&](std::size_t idx) {
            EXPECT_LT(idx, count);
            seen.insert(idx);
        });
        EXPECT_EQ(seen.size(), count);
    };

    check(g.cellCount(), [&](auto f) {
        for (int k = 0; k < n; ++k)
            for (int j = 0; j < n; ++j)
                for (int i = 0; i < n; ++i) f(g.idxC(i, j, k));
    });
    check(g.uCount(), [&](auto f) {
        for (int k = 0; k < n; ++k)
            for (int j = 0; j < n; ++j)
                for (int i = 0; i <= n; ++i) f(g.idxU(i, j, k));
    });
    check(g.vCount(), [&](auto f) {
        for (int k = 0; k < n; ++k)
            for (int j = 0; j <= n; ++j)
                for (int i = 0; i < n; ++i) f(g.idxV(i, j, k));
    });
    check(g.wCount(), [&](auto f) {
        for (int k = 0; k <= n; ++k)
            for (int j = 0; j < n; ++j)
                for (int i = 0; i < n; ++i) f(g.idxW(i, j, k));
    });
}

// i se mijenja najbrze (kontinualni redovi u memoriji).
TEST(Grid3D, IFastestLayout) {
    Grid3D g(6);
    EXPECT_EQ(g.idxC(1, 0, 0) - g.idxC(0, 0, 0), 1u);
    EXPECT_EQ(g.idxC(0, 1, 0) - g.idxC(0, 0, 0), 6u);
    EXPECT_EQ(g.idxC(0, 0, 1) - g.idxC(0, 0, 0), 36u);
    EXPECT_EQ(g.idxU(0, 1, 0) - g.idxU(0, 0, 0), 7u);
}

TEST(Grid3D, SamplePositions) {
    Grid3D g(4);  // h = 0.25
    const Vec3 cc = g.cellCenter(0, 1, 3);
    EXPECT_FLOAT_EQ(cc.x, 0.125f);
    EXPECT_FLOAT_EQ(cc.y, 0.375f);
    EXPECT_FLOAT_EQ(cc.z, 0.875f);

    const Vec3 pu = g.uPos(4, 0, 0);  // desni zid
    EXPECT_FLOAT_EQ(pu.x, 1.0f);
    EXPECT_FLOAT_EQ(pu.y, 0.125f);
    const Vec3 pv = g.vPos(0, 0, 0);  // prednji zid
    EXPECT_FLOAT_EQ(pv.y, 0.0f);
    EXPECT_FLOAT_EQ(pv.z, 0.125f);
    const Vec3 pw = g.wPos(2, 2, 4);  // plafon
    EXPECT_FLOAT_EQ(pw.z, 1.0f);
    EXPECT_FLOAT_EQ(pw.x, 0.625f);
}

TEST(Grid3D, OutsideOfBoxIsSolid) {
    Grid3D g(4);
    EXPECT_TRUE(g.isFluid(0, 0, 0));
    EXPECT_TRUE(g.isSolid(-1, 0, 0));
    EXPECT_TRUE(g.isSolid(0, 4, 0));
    EXPECT_TRUE(g.isSolid(0, 0, -1));
    g.setSolid(2, 2, 2, true);
    EXPECT_TRUE(g.isSolid(2, 2, 2));
    EXPECT_EQ(g.solidCount(), 1u);
}

TEST(Grid3D, ClearFieldsKeepsMask) {
    Grid3D g(4);
    fillRandomVelocity(g);
    g.c[3] = 0.7f;
    g.setSolid(1, 1, 1, true);
    g.clearFields();
    for (float x : g.u) EXPECT_EQ(x, 0.0f);
    for (float x : g.c) EXPECT_EQ(x, 0.0f);
    EXPECT_EQ(g.solidCount(), 1u);
}

// ===========================================================================
// Faza 2 - Scenariji i pocetni uslovi
// ===========================================================================

TEST(SimConfig, ParseScenario) {
    EXPECT_EQ(parseScenario("S2"), ScenarioId::S2);
    EXPECT_EQ(parseScenario("s4"), ScenarioId::S4);
    EXPECT_EQ(parseScenario("1"), ScenarioId::S1);
    EXPECT_THROW(parseScenario("S9"), std::invalid_argument);
}

TEST(SimConfig, ParametersMatchSpecification) {
    const SimConfig s1 = makeScenario(ScenarioId::S1, 64);
    EXPECT_EQ(s1.n, 64);
    EXPECT_FLOAT_EQ(s1.dt, 0.005f);
    EXPECT_EQ(s1.jacobiIters, 80);
    EXPECT_FLOAT_EQ(s1.rho, 1.2f);
    EXPECT_FLOAT_EQ(s1.buoyancyB, 2.0f);
    EXPECT_TRUE(s1.hasSource);
    EXPECT_FALSE(s1.hasObstacle);
    EXPECT_DOUBLE_EQ(s1.source.cz, 0.15);
    EXPECT_DOUBLE_EQ(s1.source.r, 0.08);

    const SimConfig s2 = makeScenario(ScenarioId::S2, 64);
    EXPECT_TRUE(s2.hasObstacle);
    EXPECT_DOUBLE_EQ(s2.obstacle.cz, 0.55);
    EXPECT_DOUBLE_EQ(s2.obstacle.r, 0.12);

    const SimConfig s3 = makeScenario(ScenarioId::S3, 64);
    EXPECT_TRUE(s3.useTemperature);
    EXPECT_FLOAT_EQ(s3.alpha, 0.3f);
    EXPECT_FLOAT_EQ(s3.beta, 3.0f);
    EXPECT_FLOAT_EQ(s3.coolingK, 0.5f);

    const SimConfig s4 = makeScenario(ScenarioId::S4, 64);
    EXPECT_FLOAT_EQ(s4.rho, 1000.0f);
    EXPECT_FLOAT_EQ(s4.buoyancyB, -2.0f);
    EXPECT_DOUBLE_EQ(s4.source.cz, 0.85);

    const SimConfig s0 = makeScenario(ScenarioId::S0, 32);
    EXPECT_FALSE(s0.hasSource);
    EXPECT_FALSE(s0.hasObstacle);
    EXPECT_FLOAT_EQ(s0.buoyancyB, 0.0f);
}

TEST(InitialConditions, AllFieldsStartAtZero) {
    for (ScenarioId id : {ScenarioId::S0, ScenarioId::S1, ScenarioId::S2, ScenarioId::S3,
                          ScenarioId::S4}) {
        FluidSolver s(makeScenario(id, 16));
        const Grid3D& g = s.grid();
        for (float x : g.u) ASSERT_EQ(x, 0.0f);
        for (float x : g.v) ASSERT_EQ(x, 0.0f);
        for (float x : g.w) ASSERT_EQ(x, 0.0f);
        for (float x : g.p) ASSERT_EQ(x, 0.0f);
        for (float x : g.c) ASSERT_EQ(x, 0.0f);
        for (float x : g.theta) ASSERT_EQ(x, 0.0f);
    }
}

TEST(InitialConditions, S0HasNoSourceAndNoObstacle) {
    FluidSolver s(makeScenario(ScenarioId::S0, 16));
    EXPECT_EQ(s.sourceCellCount(), 0u);
    EXPECT_EQ(s.grid().solidCount(), 0u);
    s.applySource();
    for (float x : s.grid().c) EXPECT_EQ(x, 0.0f);
}

TEST(InitialConditions, SourceSetsSmokeOnlyInsideSphere) {
    FluidSolver s(makeScenario(ScenarioId::S1, 32));
    s.applySource();
    const Grid3D&    g   = s.grid();
    const SimConfig& cfg = s.config();
    std::size_t ones = 0;
    for (int k = 0; k < g.n(); ++k)
        for (int j = 0; j < g.n(); ++j)
            for (int i = 0; i < g.n(); ++i) {
                const double h      = 1.0 / g.n();
                const bool   inside = cfg.source.contains((i + 0.5) * h, (j + 0.5) * h, (k + 0.5) * h);
                const float  cv     = g.c[g.idxC(i, j, k)];
                EXPECT_EQ(cv, inside ? 1.0f : 0.0f);
                if (cv == 1.0f) ++ones;
            }
    EXPECT_EQ(ones, s.sourceCellCount());
    EXPECT_GT(ones, 0u);
    // S1 nema temperaturu
    for (float x : g.theta) EXPECT_EQ(x, 0.0f);
}

TEST(InitialConditions, S3SourceAlsoSetsTemperature) {
    FluidSolver s(makeScenario(ScenarioId::S3, 32));
    s.applySource();
    const Grid3D& g = s.grid();
    for (std::size_t idx = 0; idx < g.cellCount(); ++idx) EXPECT_EQ(g.theta[idx], g.c[idx]);
}

// Diskretna zapremina kugle priblizno odgovara analitickoj (4/3 pi r^3).
TEST(InitialConditions, SphereVolumesAreReasonable) {
    const int   n  = 64;
    FluidSolver s(makeScenario(ScenarioId::S2, n));
    const double cellVol  = std::pow(1.0 / n, 3);
    const double srcVol   = s.sourceCellCount() * cellVol;
    const double obstVol  = s.grid().solidCount() * cellVol;
    const double srcExact = 4.0 / 3.0 * kPi * std::pow(0.08, 3);
    const double obsExact = 4.0 / 3.0 * kPi * std::pow(0.12, 3);
    EXPECT_NEAR(srcVol / srcExact, 1.0, 0.15);
    EXPECT_NEAR(obstVol / obsExact, 1.0, 0.10);
}

// Maska prepreke (S2) i izvor (S1) moraju biti simetricni lijevo-desno i naprijed-nazad.
TEST(InitialConditions, MasksAreSymmetricInXY) {
    const int   n = 32;
    FluidSolver s2(makeScenario(ScenarioId::S2, n));
    FluidSolver s1(makeScenario(ScenarioId::S1, n));
    s1.applySource();
    const Grid3D& g2 = s2.grid();
    const Grid3D& g1 = s1.grid();
    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) {
                EXPECT_EQ(g2.solid[g2.idxC(i, j, k)], g2.solid[g2.idxC(n - 1 - i, j, k)]);
                EXPECT_EQ(g2.solid[g2.idxC(i, j, k)], g2.solid[g2.idxC(i, n - 1 - j, k)]);
                EXPECT_EQ(g1.c[g1.idxC(i, j, k)], g1.c[g1.idxC(n - 1 - i, j, k)]);
                EXPECT_EQ(g1.c[g1.idxC(i, j, k)], g1.c[g1.idxC(i, n - 1 - j, k)]);
            }
}

// Izvor S4 je tacna zrcalna slika izvora S1 po z (preduslov za T5).
TEST(InitialConditions, S4SourceMirrorsS1InZ) {
    const int   n = 32;
    FluidSolver s1(makeScenario(ScenarioId::S1, n));
    FluidSolver s4(makeScenario(ScenarioId::S4, n));
    s1.applySource();
    s4.applySource();
    const Grid3D& a = s1.grid();
    const Grid3D& b = s4.grid();
    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i)
                EXPECT_EQ(a.c[a.idxC(i, j, k)], b.c[b.idxC(i, j, n - 1 - k)]);
}

TEST(InitialConditions, ResetRestoresInitialState) {
    FluidSolver s(makeScenario(ScenarioId::S2, 16));
    const std::size_t solidBefore = s.grid().solidCount();
    fillRandomVelocity(s.grid());
    s.step();
    s.reset();
    EXPECT_EQ(s.stepCount(), 0);
    EXPECT_EQ(s.grid().solidCount(), solidBefore);
    for (float x : s.grid().u) ASSERT_EQ(x, 0.0f);
    for (float x : s.grid().c) ASSERT_EQ(x, 0.0f);
}

// ===========================================================================
// Faza 3 - Granice i divergencija
// ===========================================================================

// Zidovi kutije: normalna brzina tacno 0, unutrasnje stranice netaknute.
TEST(Boundaries, WallNormalVelocityIsZero) {
    const int   n = 8;
    FluidSolver s(makeScenario(ScenarioId::S1, n));
    Grid3D&     g = s.grid();
    fillRandomVelocity(g);
    const Grid3D before = g;
    s.applyBoundaries();

    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i <= n; ++i) {
                const std::size_t idx  = g.idxU(i, j, k);
                const bool        wall = (i == 0 || i == n);
                EXPECT_EQ(g.u[idx], wall ? 0.0f : before.u[idx]);
            }
    for (int k = 0; k < n; ++k)
        for (int j = 0; j <= n; ++j)
            for (int i = 0; i < n; ++i) {
                const std::size_t idx  = g.idxV(i, j, k);
                const bool        wall = (j == 0 || j == n);
                EXPECT_EQ(g.v[idx], wall ? 0.0f : before.v[idx]);
            }
    for (int k = 0; k <= n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) {
                const std::size_t idx  = g.idxW(i, j, k);
                const bool        wall = (k == 0 || k == n);
                EXPECT_EQ(g.w[idx], wall ? 0.0f : before.w[idx]);
            }
}

// Prepreka (S2): sve stranice cvrstih celija tacno 0 (dio T4).
TEST(Boundaries, ObstacleFacesAreZero) {
    const int   n = 32;
    FluidSolver s(makeScenario(ScenarioId::S2, n));
    Grid3D&     g = s.grid();
    ASSERT_GT(g.solidCount(), 0u);
    fillRandomVelocity(g);
    s.applyBoundaries();

    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) {
                if (!g.isSolid(i, j, k)) continue;
                EXPECT_EQ(g.u[g.idxU(i, j, k)], 0.0f);
                EXPECT_EQ(g.u[g.idxU(i + 1, j, k)], 0.0f);
                EXPECT_EQ(g.v[g.idxV(i, j, k)], 0.0f);
                EXPECT_EQ(g.v[g.idxV(i, j + 1, k)], 0.0f);
                EXPECT_EQ(g.w[g.idxW(i, j, k)], 0.0f);
                EXPECT_EQ(g.w[g.idxW(i, j, k + 1)], 0.0f);
            }
    // Stranica izmedju dvije fluidne celije se ne dira
    const int mid = n / 2;
    EXPECT_NE(g.u[g.idxU(1, mid, 1)], 0.0f);
}

TEST(Divergence, ZeroForZeroAndConstantField) {
    FluidSolver s(makeScenario(ScenarioId::S0, 8));
    s.computeDivergence();
    EXPECT_EQ(s.maxAbsDivergence(), 0.0);

    // Konstantno polje (bez primjene granica) ima d = 0 svuda.
    Grid3D& g = s.grid();
    std::fill(g.u.begin(), g.u.end(), 0.3f);
    std::fill(g.v.begin(), g.v.end(), -0.7f);
    std::fill(g.w.begin(), g.w.end(), 1.1f);
    s.computeDivergence();
    EXPECT_NEAR(s.maxAbsDivergence(), 0.0, 1e-6);
}

// u = x, v = 2y, w = -0.5z  =>  div = 1 + 2 - 0.5 = 2.5 u svakoj celiji.
TEST(Divergence, LinearFieldGivesExactValue) {
    const int   n = 16;
    FluidSolver s(makeScenario(ScenarioId::S0, n));
    Grid3D&     g = s.grid();
    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i <= n; ++i) g.u[g.idxU(i, j, k)] = g.uPos(i, j, k).x;
    for (int k = 0; k < n; ++k)
        for (int j = 0; j <= n; ++j)
            for (int i = 0; i < n; ++i) g.v[g.idxV(i, j, k)] = 2.0f * g.vPos(i, j, k).y;
    for (int k = 0; k <= n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) g.w[g.idxW(i, j, k)] = -0.5f * g.wPos(i, j, k).z;

    s.computeDivergence();
    for (float d : s.divergence()) EXPECT_NEAR(d, 2.5f, 1e-4f);
}

// Primjer iz spec. 2.6: ulaz 0,3 m/s lijevo, izlaz 0,5 m/s desno -> d = 0,2/h > 0.
TEST(Divergence, SingleCellFluxExample) {
    const int   n = 4;
    FluidSolver s(makeScenario(ScenarioId::S0, n));
    Grid3D&     g = s.grid();
    g.u[g.idxU(1, 1, 1)] = 0.3f;
    g.u[g.idxU(2, 1, 1)] = 0.5f;
    s.computeDivergence();
    EXPECT_NEAR(s.divergence()[g.idxC(1, 1, 1)], 0.2f / g.h(), 1e-5f);
    // lijevi susjed: 0,3 m/s izlazi kroz njegovu desnu stranicu -> +0,3/h
    // desni susjed: 0,5 m/s ulazi kroz njegovu lijevu stranicu  -> -0,5/h
    EXPECT_NEAR(s.divergence()[g.idxC(0, 1, 1)], 0.3f / g.h(), 1e-5f);
    EXPECT_NEAR(s.divergence()[g.idxC(2, 1, 1)], -0.5f / g.h(), 1e-5f);
}

// Ukupni protok kroz zatvorenu kutiju je 0, pa je suma divergencija 0
// (diskretna Gaussova teorema - preduslov da Poissonova jednacina ima rjesenje).
TEST(Divergence, SumIsZeroAfterBoundaries) {
    FluidSolver s(makeScenario(ScenarioId::S2, 16));
    fillRandomVelocity(s.grid(), 7);
    s.applyBoundaries();
    s.computeDivergence();
    double sum = 0.0;
    for (float d : s.divergence()) sum += d;
    EXPECT_NEAR(sum, 0.0, 1e-2);
}

TEST(Divergence, SolidCellsHaveZeroDivergence) {
    FluidSolver s(makeScenario(ScenarioId::S2, 32));
    fillRandomVelocity(s.grid());
    s.computeDivergence();  // namjerno bez granica
    const Grid3D& g = s.grid();
    for (std::size_t idx = 0; idx < g.cellCount(); ++idx)
        if (g.solid[idx]) EXPECT_EQ(s.divergence()[idx], 0.0f);
}

// T1 (djelimicno - samo implementirane faze): S0 ostaje tacno nula.
TEST(Step, S0StaysAtRest) {
    FluidSolver s(makeScenario(ScenarioId::S0, 16));
    for (int i = 0; i < 100; ++i) s.step();
    EXPECT_EQ(s.stepCount(), 100);
    for (float x : s.grid().u) ASSERT_EQ(x, 0.0f);
    for (float x : s.grid().c) ASSERT_EQ(x, 0.0f);
    EXPECT_EQ(s.maxAbsDivergence(), 0.0);
}
