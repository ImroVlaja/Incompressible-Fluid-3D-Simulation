#include <gtest/gtest.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <sstream>
#include <fstream>
#include <filesystem>
#include <limits>
#include <string>
#include <random>
#include <set>
#include <stdexcept>

#include "FluidSolver.h"
#include "VTKExporter.h"
#include "Grid3D.h"
#include "SimConfig.h"

#if FLUID_HAVE_ZLIB
#include <zlib.h>
#endif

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

    // Glatko polje brzina sa divergencijom (nalik stvarnom strujanju, bez sumova).
    // Napomena: Jacobi za Poissonovu jednacinu sa Neumannovim uslovom NE gasi "sahovsko"
    // (i+j+k naizmjenicno +/-) sastavnicu reziduala, pa se konvergencija do tolerance
    // provjerava na glatkom polju; slucajni sum sluzi samo tamo gdje konvergencija nije potrebna.
    void fillSmoothVelocity(Grid3D& g) {
        const int n = g.n();
        for (int k = 0; k < n; ++k)
            for (int j = 0; j < n; ++j)
                for (int i = 0; i <= n; ++i) {
                    const Vec3 x = g.uPos(i, j, k);
                    g.u[g.idxU(i, j, k)] = static_cast<float>(std::sin(2.0 * kPi * x.x + 0.3) * std::cos(kPi * x.y) * (0.5 + x.z));
                }
        for (int k = 0; k < n; ++k)
            for (int j = 0; j <= n; ++j)
                for (int i = 0; i < n; ++i) {
                    const Vec3 x = g.vPos(i, j, k);
                    g.v[g.idxV(i, j, k)] = static_cast<float>(std::cos(kPi * x.x) * std::sin(2.0 * kPi * x.y + 0.5) * (1.0 - x.z));
                }
        for (int k = 0; k <= n; ++k)
            for (int j = 0; j < n; ++j)
                for (int i = 0; i < n; ++i) {
                    const Vec3 x = g.wPos(i, j, k);
                    g.w[g.idxW(i, j, k)] = static_cast<float>(std::sin(kPi * x.x) * std::cos(kPi * x.z + 0.2) * (0.3 + x.y));
                }
    }

    // Najveca |d| po fluidnim celijama za trenutno polje brzina (granice se NE primjenjuju).
    double maxDivNow(FluidSolver& s) {
        s.computeDivergence();
        return s.maxAbsDivergence();
    }

    // Srednja vrijednost pritiska po fluidnim celijama.
    double meanFluidPressure(const Grid3D& g) {
        double sum = 0.0;
        std::size_t cnt = 0;
        for (std::size_t idx = 0; idx < g.cellCount(); ++idx)
            if (!g.solid[idx]) { sum += g.p[idx]; ++cnt; }
        return cnt ? sum / static_cast<double>(cnt) : 0.0;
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
    const Grid3D& g = s.grid();
    const SimConfig& cfg = s.config();
    std::size_t ones = 0;
    for (int k = 0; k < g.n(); ++k)
        for (int j = 0; j < g.n(); ++j)
            for (int i = 0; i < g.n(); ++i) {
                const double h = 1.0 / g.n();
                const bool   inside = cfg.source.contains((i + 0.5) * h, (j + 0.5) * h, (k + 0.5) * h);
                const float  cv = g.c[g.idxC(i, j, k)];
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
    const int   n = 64;
    FluidSolver s(makeScenario(ScenarioId::S2, n));
    const double cellVol = std::pow(1.0 / n, 3);
    const double srcVol = s.sourceCellCount() * cellVol;
    const double obstVol = s.grid().solidCount() * cellVol;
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
    Grid3D& g = s.grid();
    fillRandomVelocity(g);
    const Grid3D before = g;
    s.applyBoundaries();

    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i <= n; ++i) {
                const std::size_t idx = g.idxU(i, j, k);
                const bool        wall = (i == 0 || i == n);
                EXPECT_EQ(g.u[idx], wall ? 0.0f : before.u[idx]);
            }
    for (int k = 0; k < n; ++k)
        for (int j = 0; j <= n; ++j)
            for (int i = 0; i < n; ++i) {
                const std::size_t idx = g.idxV(i, j, k);
                const bool        wall = (j == 0 || j == n);
                EXPECT_EQ(g.v[idx], wall ? 0.0f : before.v[idx]);
            }
    for (int k = 0; k <= n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) {
                const std::size_t idx = g.idxW(i, j, k);
                const bool        wall = (k == 0 || k == n);
                EXPECT_EQ(g.w[idx], wall ? 0.0f : before.w[idx]);
            }
}

// Prepreka (S2): sve stranice cvrstih celija tacno 0 (dio T4).
TEST(Boundaries, ObstacleFacesAreZero) {
    const int   n = 32;
    FluidSolver s(makeScenario(ScenarioId::S2, n));
    Grid3D& g = s.grid();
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
    Grid3D& g = s.grid();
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
    Grid3D& g = s.grid();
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


// ===========================================================================
// Faza 4 - Pritisak (Jacobi) i projekcija
// ===========================================================================

// Nema divergencije -> pritisak ostaje nula (i S1 i S2).
TEST(Pressure, ZeroDivergenceGivesZeroPressure) {
    for (ScenarioId id : {ScenarioId::S1, ScenarioId::S2}) {
        FluidSolver s(makeScenario(id, 16));
        s.computeDivergence();
        s.solvePressure();
        for (float x : s.grid().p) ASSERT_EQ(x, 0.0f);
    }
}

// Jedna Jacobijeva iteracija iz p = 0 racuna se rucno, formula (8):
//   p = -(rho h^2 / dt) d / n,  n = broj fluidnih susjeda (6 unutra, 5 uz zid).
TEST(Pressure, SingleJacobiIterationMatchesFormula) {
    const int   n = 4;
    FluidSolver s(makeScenario(ScenarioId::S0, n));
    Grid3D& g = s.grid();
    g.u[g.idxU(1, 1, 1)] = 0.3f;
    g.u[g.idxU(2, 1, 1)] = 0.5f;
    s.computeDivergence();
    s.jacobiIteration();

    const SimConfig& cfg = s.config();
    const float      h = g.h();
    const float      k = cfg.rho * h * h / cfg.dt;
    EXPECT_NEAR(g.p[g.idxC(1, 1, 1)], -k * (0.2f / h) / 6.0f, 1e-5f);   // unutrasnja celija
    EXPECT_NEAR(g.p[g.idxC(0, 1, 1)], -k * (0.3f / h) / 5.0f, 1e-5f);   // uz zid x = 0 (n = 5)
    EXPECT_NEAR(g.p[g.idxC(2, 1, 1)], -k * (-0.5f / h) / 6.0f, 1e-5f);
    EXPECT_EQ(g.p[g.idxC(3, 3, 3)], 0.0f);                              // d = 0 -> p = 0
}

// Uz prepreku: celija pored kugle ima manje od 6 fluidnih susjeda i to mora ulaziti u n.
TEST(Pressure, ObstacleReducesNeighbourCount) {
    const int   n = 16;
    FluidSolver s(makeScenario(ScenarioId::S2, n));
    Grid3D& g = s.grid();
    // nadji fluidnu celiju koja ima bar jednog cvrstog susjeda unutar kutije
    int fi = -1, fj = -1, fk = -1, expected = 0;
    for (int k = 1; k < n - 1 && fi < 0; ++k)
        for (int j = 1; j < n - 1 && fi < 0; ++j)
            for (int i = 1; i < n - 1 && fi < 0; ++i) {
                if (!g.isFluid(i, j, k)) continue;
                int cnt = g.isFluid(i - 1, j, k) + g.isFluid(i + 1, j, k) + g.isFluid(i, j - 1, k) +
                    g.isFluid(i, j + 1, k) + g.isFluid(i, j, k - 1) + g.isFluid(i, j, k + 1);
                if (cnt < 6) { fi = i; fj = j; fk = k; expected = cnt; }
            }
    ASSERT_GE(fi, 0);
    ASSERT_GT(expected, 0);

    // d = 1 samo u toj celiji (direktno kroz brzine: izlazni protok kroz +x stranicu)
    g.u[g.idxU(fi + 1, fj, fk)] = 1.0f;
    s.computeDivergence();
    s.jacobiIteration();
    const SimConfig& cfg = s.config();
    const float      h = g.h();
    const float      d = 1.0f / h;
    EXPECT_NEAR(g.p[g.idxC(fi, fj, fk)], -(cfg.rho * h * h / cfg.dt) * d / static_cast<float>(expected), 1e-4f);
}

TEST(Pressure, SolidCellsStayZero) {
    FluidSolver s(makeScenario(ScenarioId::S2, 16));
    fillRandomVelocity(s.grid(), 3);
    s.applyBoundaries();
    s.computeDivergence();
    s.solvePressure();
    const Grid3D& g = s.grid();
    ASSERT_GT(g.solidCount(), 0u);
    for (std::size_t idx = 0; idx < g.cellCount(); ++idx)
        if (g.solid[idx]) { EXPECT_EQ(g.p[idx], 0.0f); }
}

// Pritisak je odredjen do konstante -> srednja vrijednost je nakon rjesavanja 0.
TEST(Pressure, MeanIsZeroAfterSolve) {
    for (ScenarioId id : {ScenarioId::S1, ScenarioId::S2}) {
        FluidSolver s(makeScenario(id, 16));
        fillRandomVelocity(s.grid(), 11);
        s.applyBoundaries();
        s.computeDivergence();
        s.solvePressure();
        EXPECT_NEAR(meanFluidPressure(s.grid()), 0.0, 1e-3);
        EXPECT_EQ(s.lastPressureIters(), s.config().jacobiIters);
    }
}

// Rezidual (jednacina 6) se Jacobijem smanjuje.
TEST(Pressure, ResidualDecreasesWithIterations) {
    FluidSolver s(makeScenario(ScenarioId::S2, 16));
    fillRandomVelocity(s.grid(), 5);
    s.applyBoundaries();
    s.computeDivergence();
    const double r0 = s.pressureResidual();   // p = 0 -> rezidual = (rho/dt) |d|
    ASSERT_GT(r0, 0.0);
    double prev = r0;
    for (int m = 0; m < 5; ++m) {
        for (int t = 0; t < 20; ++t) s.jacobiIteration();
        const double r = s.pressureResidual();
        EXPECT_LT(r, prev);
        prev = r;
    }
    EXPECT_LT(prev, 0.5 * r0);
}

// Rad do tolerance: relativni rezidual mora stvarno biti ispod zadate vrijednosti.
TEST(Pressure, ToleranceModeReachesRequestedResidual) {
    for (ScenarioId id : {ScenarioId::S1, ScenarioId::S2}) {
        FluidSolver s(makeScenario(id, 16));
        fillSmoothVelocity(s.grid());
        s.applyBoundaries();
        s.computeDivergence();
        const double r0 = s.pressureResidual();
        const int iters = s.solvePressureToTolerance(1e-3f, 5000);
        EXPECT_GT(iters, 0);
        EXPECT_LT(iters, 5000);
        EXPECT_LE(s.lastRelativeResidual(), 1e-3);
        // nezavisna provjera (rezidual se ne mijenja oduzimanjem srednje vrijednosti)
        EXPECT_LE(s.pressureResidual() / r0, 1e-3 * 1.01);
    }
}

// Topla pocetna vrijednost: p se izmedju poziva ne brise, pa nova serija iteracija
// nastavlja od prethodnog rezultata i rezidual dalje pada.
TEST(Pressure, WarmStartContinuesFromPreviousPressure) {
    FluidSolver s(makeScenario(ScenarioId::S1, 16));
    fillSmoothVelocity(s.grid());
    s.applyBoundaries();
    s.computeDivergence();
    s.solvePressure();
    const double r1 = s.pressureResidual();
    s.solvePressure();
    const double r2 = s.pressureResidual();
    EXPECT_LT(r2, r1);
}

// Formula (5) na poznatom pritisku: p = a*x  =>  (p_i - p_{i-1})/h = a,
// unutrasnje u-stranice postaju -(dt/rho)*a, zidovi ostaju 0, v i w se ne mijenjaju.
TEST(Projection, SubtractsPressureGradient) {
    const int   n = 8;
    FluidSolver s(makeScenario(ScenarioId::S0, n));
    Grid3D& g = s.grid();
    const float a = 3.0f;
    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) g.p[g.idxC(i, j, k)] = a * g.cellCenter(i, j, k).x;

    s.projectVelocity();
    const SimConfig& cfg = s.config();
    const float      expected = -(cfg.dt / cfg.rho) * a;
    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j) {
            EXPECT_EQ(g.u[g.idxU(0, j, k)], 0.0f);
            EXPECT_EQ(g.u[g.idxU(n, j, k)], 0.0f);
            for (int i = 1; i < n; ++i) EXPECT_NEAR(g.u[g.idxU(i, j, k)], expected, 1e-6f);
        }
    for (float x : g.v) EXPECT_EQ(x, 0.0f);
    for (float x : g.w) EXPECT_EQ(x, 0.0f);
}

// T3 - Projekcija: pritisak do reziduala 1e-6, pa projekcija; divergencija
// se mora smanjiti bar 1000 puta (S1 i S2).
TEST(Projection, T3_ReducesDivergenceAtLeast1000x) {
    for (ScenarioId id : {ScenarioId::S1, ScenarioId::S2}) {
        FluidSolver s(makeScenario(id, 16));
        fillSmoothVelocity(s.grid());
        s.applyBoundaries();
        const double before = maxDivNow(s);
        ASSERT_GT(before, 1.0);

        s.solvePressureToTolerance(1e-6f, 20000);
        s.projectVelocity();
        const double after = maxDivNow(s);

        EXPECT_LT(after, before / 1000.0) << "scenarij " << scenarioName(id) << ": prije=" << before
            << " poslije=" << after;
    }
}

// Poslije projekcije vrijedi d_nova = (dt/rho) * rezidual (u svakoj celiji),
// pa se greska rjesavaca direktno vidi u divergenciji.
TEST(Projection, DivergenceAfterEqualsScaledResidual) {
    FluidSolver s(makeScenario(ScenarioId::S2, 16));
    fillRandomVelocity(s.grid(), 9);
    s.applyBoundaries();
    s.computeDivergence();
    s.solvePressure();                               // samo K = 80, nije do kraja rijeseno
    const double res = s.pressureResidual();         // d (prije) i p (poslije Jacobija)
    s.projectVelocity();
    s.computeDivergence();
    const Grid3D& g = s.grid();
    double acc = 0.0;
    for (std::size_t idx = 0; idx < g.cellCount(); ++idx)
        if (!g.solid[idx]) acc += static_cast<double>(s.divergence()[idx]) * s.divergence()[idx];
    const double divNorm = std::sqrt(acc);
    const SimConfig& cfg = s.config();
    EXPECT_NEAR(divNorm, (cfg.dt / cfg.rho) * res, 0.02 * (cfg.dt / cfg.rho) * res + 1e-4);
}

// Poslije projekcije granice moraju i dalje biti tacno 0 (zidovi + prepreka, dio T4).
TEST(Projection, BoundariesHoldAfterProjection) {
    const int   n = 16;
    FluidSolver s(makeScenario(ScenarioId::S2, n));
    Grid3D& g = s.grid();
    fillRandomVelocity(g, 13);
    s.applyBoundaries();
    s.computeDivergence();
    s.solvePressure();
    s.projectVelocity();
    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j) {
            EXPECT_EQ(g.u[g.idxU(0, j, k)], 0.0f);
            EXPECT_EQ(g.u[g.idxU(n, j, k)], 0.0f);
        }
    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i <= n; ++i)
                if (g.isSolid(i - 1, j, k) || g.isSolid(i, j, k)) { ASSERT_EQ(g.u[g.idxU(i, j, k)], 0.0f); }
    for (int k = 0; k < n; ++k)
        for (int j = 0; j <= n; ++j)
            for (int i = 0; i < n; ++i)
                if (g.isSolid(i, j - 1, k) || g.isSolid(i, j, k)) { ASSERT_EQ(g.v[g.idxV(i, j, k)], 0.0f); }
    for (int k = 0; k <= n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i)
                if (g.isSolid(i, j, k - 1) || g.isSolid(i, j, k)) { ASSERT_EQ(g.w[g.idxW(i, j, k)], 0.0f); }
}

// Projekcija ne smije mijenjati polje koje je vec bez divergencije (idempotentnost):
// druga projekcija nakon rjesenja skoro nista ne mijenja.
TEST(Projection, IsApproximatelyIdempotent) {
    FluidSolver s(makeScenario(ScenarioId::S1, 16));
    fillSmoothVelocity(s.grid());
    s.applyBoundaries();
    s.computeDivergence();
    s.solvePressureToTolerance(1e-6f, 20000);
    s.projectVelocity();

    const std::vector<float> u1 = s.grid().u;
    s.computeDivergence();
    s.solvePressureToTolerance(1e-3f, 20000);
    s.projectVelocity();
    double maxDiff = 0.0;
    for (std::size_t i = 0; i < u1.size(); ++i)
        maxDiff = std::max(maxDiff, static_cast<double>(std::abs(u1[i] - s.grid().u[i])));
    EXPECT_LT(maxDiff, 1e-3);
}

// Cijeli korak() sa pritiskom i projekcijom: divergencija nakon koraka mnogo manja nego prije.
TEST(Step, ProjectionReducesDivergenceInFullStep) {
    SimConfig cfg = makeScenario(ScenarioId::S2, 16);
    cfg.pressureToTolerance = true;
    cfg.tolerance = 1e-4f;
    FluidSolver s(cfg);
    fillSmoothVelocity(s.grid());
    s.applyBoundaries();
    const double before = maxDivNow(s);
    s.step();
    const double after = maxDivNow(s);
    EXPECT_LT(after, before / 100.0);
}

// Fiksni K = 80 u koraku: divergencija pada, ali ne mora do nule (zato postoji rad do tolerance).
TEST(Step, FixedKReducesDivergence) {
    FluidSolver s(makeScenario(ScenarioId::S1, 16));
    fillRandomVelocity(s.grid(), 31);
    s.applyBoundaries();
    const double before = maxDivNow(s);
    s.step();
    EXPECT_EQ(s.lastPressureIters(), 80);
    EXPECT_LT(maxDivNow(s), before);
}

// T4 (za implementirane faze): S1 i S2, svaki korak, zidovi i prepreka tacno 0.
TEST(Step, T4_WallsAndObstacleStayZeroEveryStep) {
    for (ScenarioId id : {ScenarioId::S1, ScenarioId::S2}) {
        const int   n = 16;
        FluidSolver s(makeScenario(id, n));
        Grid3D& g = s.grid();
        fillRandomVelocity(g, 77);
        for (int step = 0; step < 5; ++step) {
            s.step();
            for (int k = 0; k < n; ++k)
                for (int j = 0; j < n; ++j) {
                    ASSERT_EQ(g.u[g.idxU(0, j, k)], 0.0f);
                    ASSERT_EQ(g.u[g.idxU(n, j, k)], 0.0f);
                }
            for (int k = 0; k < n; ++k)
                for (int j = 0; j <= n; ++j)
                    for (int i = 0; i < n; ++i)
                        if (g.isSolid(i, j - 1, k) || g.isSolid(i, j, k)) { ASSERT_EQ(g.v[g.idxV(i, j, k)], 0.0f); }
            for (int k = 0; k <= n; ++k)
                for (int j = 0; j < n; ++j)
                    for (int i = 0; i < n; ++i)
                        if (g.isSolid(i, j, k - 1) || g.isSolid(i, j, k)) { ASSERT_EQ(g.w[g.idxW(i, j, k)], 0.0f); }
        }
    }
}


// ===========================================================================
// Faza 1 - Advekcija (semi-Lagrange + trilinearna interpolacija)
// ===========================================================================

namespace {
    // Popuni polje f linearnom funkcijom a*x + b*y + c*z na pozicijama uzoraka.
    void fillLinear(const Grid3D& g, std::vector<float>& f, Stagger where, float a, float b, float c) {
        const int n = g.n();
        const int nx = n + (where == Stagger::U), ny = n + (where == Stagger::V), nz = n + (where == Stagger::W);
        for (int k = 0; k < nz; ++k)
            for (int j = 0; j < ny; ++j)
                for (int i = 0; i < nx; ++i) {
                    Vec3 x{};
                    std::size_t idx = 0;
                    switch (where) {
                    case Stagger::Cell: x = g.cellCenter(i, j, k); idx = g.idxC(i, j, k); break;
                    case Stagger::U:    x = g.uPos(i, j, k);       idx = g.idxU(i, j, k); break;
                    case Stagger::V:    x = g.vPos(i, j, k);       idx = g.idxV(i, j, k); break;
                    case Stagger::W:    x = g.wPos(i, j, k);       idx = g.idxW(i, j, k); break;
                    }
                    f[idx] = a * x.x + b * x.y + c * x.z;
                }
    }

    // Sve unutrasnje u-stranice = u0 (zidovi x = 0 i x = 1 ostaju 0): ravnomjerno strujanje po +x.
    void fillUniformFlowX(Grid3D& g, float u0) {
        const int n = g.n();
        for (int k = 0; k < n; ++k)
            for (int j = 0; j < n; ++j)
                for (int i = 1; i < n; ++i) g.u[g.idxU(i, j, k)] = u0;
    }
}  // namespace

// Interpolacija u samom uzorku vraca tacno taj uzorak (sve cetiri vrste rasporeda).
TEST(Advection, InterpolationReproducesSamples) {
    const int   n = 8;
    FluidSolver s(makeScenario(ScenarioId::S0, n));
    Grid3D& g = s.grid();
    fillRandomVelocity(g, 5);
    std::mt19937 rng(6);
    std::uniform_real_distribution<float> dist(0.0f, 1.0f);
    for (float& x : g.c) x = dist(rng);

    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i)
                EXPECT_NEAR(s.interpolate(g.c, Stagger::Cell, g.cellCenter(i, j, k)), g.c[g.idxC(i, j, k)], 1e-6f);
    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i <= n; ++i)
                EXPECT_NEAR(s.interpolate(g.u, Stagger::U, g.uPos(i, j, k)), g.u[g.idxU(i, j, k)], 1e-6f);
    for (int k = 0; k < n; ++k)
        for (int j = 0; j <= n; ++j)
            for (int i = 0; i < n; ++i)
                EXPECT_NEAR(s.interpolate(g.v, Stagger::V, g.vPos(i, j, k)), g.v[g.idxV(i, j, k)], 1e-6f);
    for (int k = 0; k <= n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i)
                EXPECT_NEAR(s.interpolate(g.w, Stagger::W, g.wPos(i, j, k)), g.w[g.idxW(i, j, k)], 1e-6f);
}

// Trilinearna interpolacija tacno reprodukuje linearne funkcije (unutar raspona uzoraka).
// Time se provjeravaju i pozicije uzoraka (ofseti 0 / 0.5 h) za svaki raspored.
TEST(Advection, InterpolationIsExactForLinearFields) {
    const int   n = 16;
    FluidSolver s(makeScenario(ScenarioId::S0, n));
    Grid3D& g = s.grid();
    const float a = 1.5f, b = -2.0f, c = 0.75f;
    fillLinear(g, g.c, Stagger::Cell, a, b, c);
    fillLinear(g, g.u, Stagger::U, a, b, c);
    fillLinear(g, g.v, Stagger::V, a, b, c);
    fillLinear(g, g.w, Stagger::W, a, b, c);

    std::mt19937 rng(99);
    const float  lo = 0.5f * g.h(), hi = 1.0f - 0.5f * g.h();  // raspon uzoraka celija
    std::uniform_real_distribution<float> dist(lo, hi);
    for (int t = 0; t < 500; ++t) {
        const Vec3  x{ dist(rng), dist(rng), dist(rng) };
        const float expected = a * x.x + b * x.y + c * x.z;
        EXPECT_NEAR(s.interpolate(g.c, Stagger::Cell, x), expected, 2e-5f);
        EXPECT_NEAR(s.interpolate(g.u, Stagger::U, x), expected, 2e-5f);
        EXPECT_NEAR(s.interpolate(g.v, Stagger::V, x), expected, 2e-5f);
        EXPECT_NEAR(s.interpolate(g.w, Stagger::W, x), expected, 2e-5f);
    }
}

// Ogranicavanje na kutiju: tacka izvan kutije daje istu vrijednost kao najbliza tacka na granici.
TEST(Advection, InterpolationClampsPointToBox) {
    const int   n = 8;
    FluidSolver s(makeScenario(ScenarioId::S0, n));
    Grid3D& g = s.grid();
    fillLinear(g, g.c, Stagger::Cell, 1.0f, 2.0f, 3.0f);
    fillLinear(g, g.u, Stagger::U, 1.0f, 2.0f, 3.0f);

    EXPECT_FLOAT_EQ(s.interpolate(g.c, Stagger::Cell, { -7.0f, 0.5f, 0.5f }),
        s.interpolate(g.c, Stagger::Cell, { 0.0f, 0.5f, 0.5f }));
    EXPECT_FLOAT_EQ(s.interpolate(g.c, Stagger::Cell, { 9.0f, 0.5f, 0.5f }),
        s.interpolate(g.c, Stagger::Cell, { 1.0f, 0.5f, 0.5f }));
    EXPECT_FLOAT_EQ(s.interpolate(g.c, Stagger::Cell, { 0.5f, -3.0f, 4.0f }),
        s.interpolate(g.c, Stagger::Cell, { 0.5f, 0.0f, 1.0f }));
    EXPECT_FLOAT_EQ(s.interpolate(g.u, Stagger::U, { -1.0f, 0.5f, 0.5f }),
        s.interpolate(g.u, Stagger::U, { 0.0f, 0.5f, 0.5f }));
    // izvan kutije se nikad ne cita izvan niza (nema pada programa) i vrijednost je konacna
    for (float t : {-1e6f, -1.0f, 2.0f, 1e6f})
        EXPECT_TRUE(std::isfinite(s.interpolate(g.c, Stagger::Cell, { t, t, t })));
}

// Brzina u proizvoljnoj tacki: za ravnomjerno strujanje (daleko od zidova) jednaka je u0.
TEST(Advection, VelocityAtUniformFlow) {
    FluidSolver s(makeScenario(ScenarioId::S0, 16));
    fillUniformFlowX(s.grid(), 0.8f);
    const Vec3 v = s.velocityAt({ 0.5f, 0.5f, 0.5f });
    EXPECT_NEAR(v.x, 0.8f, 1e-6f);
    EXPECT_NEAR(v.y, 0.0f, 1e-6f);
    EXPECT_NEAR(v.z, 0.0f, 1e-6f);
}

// Mirovanje: brzina 0 -> xb = x -> polja se ne mijenjaju (do greske zaokruzivanja).
TEST(Advection, ZeroVelocityLeavesFieldsUnchanged) {
    const int   n = 16;
    FluidSolver s(makeScenario(ScenarioId::S2, n));
    Grid3D& g = s.grid();
    std::mt19937 rng(1);
    std::uniform_real_distribution<float> dist(0.0f, 1.0f);
    for (std::size_t idx = 0; idx < g.cellCount(); ++idx) g.c[idx] = g.solid[idx] ? 0.0f : dist(rng);
    const std::vector<float> c0 = g.c;
    s.advect();
    for (std::size_t idx = 0; idx < c0.size(); ++idx) ASSERT_NEAR(g.c[idx], c0[idx], 1e-5f);
    for (float x : g.u) ASSERT_EQ(x, 0.0f);
    for (float x : g.v) ASSERT_EQ(x, 0.0f);
    for (float x : g.w) ASSERT_EQ(x, 0.0f);
}

// Prenos dima ravnomjernim strujanjem: pomak od tacno jedne celije (u0 * dt = h).
TEST(Advection, SmokeShiftsByExactlyOneCell) {
    const int n = 16;
    SimConfig cfg = makeScenario(ScenarioId::S0, n);
    const float h = 1.0f / n;
    cfg.dt = h;                         // u0 = 1  ->  pomak = h
    FluidSolver s(cfg);
    Grid3D& g = s.grid();
    fillUniformFlowX(g, 1.0f);
    g.c[g.idxC(6, 8, 8)] = 1.0f;
    g.c[g.idxC(6, 9, 8)] = 0.5f;
    s.advect();
    EXPECT_NEAR(g.c[g.idxC(7, 8, 8)], 1.0f, 1e-5f);   // pomjereno za +1 u x
    EXPECT_NEAR(g.c[g.idxC(7, 9, 8)], 0.5f, 1e-5f);
    EXPECT_NEAR(g.c[g.idxC(6, 8, 8)], 0.0f, 1e-5f);   // stara pozicija prazna
    double total = 0.0;
    for (float x : g.c) total += x;
    EXPECT_NEAR(total, 1.5, 1e-4);                    // nista nije izgubljeno
}

// Pomak od pola celije: interpolacija usrednjava dva susjeda.
TEST(Advection, HalfCellShiftAveragesNeighbours) {
    const int n = 16;
    SimConfig cfg = makeScenario(ScenarioId::S0, n);
    cfg.dt = 0.5f / n;                  // u0 = 1  ->  pomak = h / 2
    FluidSolver s(cfg);
    Grid3D& g = s.grid();
    fillUniformFlowX(g, 1.0f);
    g.c[g.idxC(6, 8, 8)] = 1.0f;
    s.advect();
    EXPECT_NEAR(g.c[g.idxC(6, 8, 8)], 0.5f, 1e-5f);
    EXPECT_NEAR(g.c[g.idxC(7, 8, 8)], 0.5f, 1e-5f);
    EXPECT_NEAR(g.c[g.idxC(8, 8, 8)], 0.0f, 1e-5f);
}

// Temperatura se prenosi isto kao dim, ali samo kad je useTemperature (S3).
TEST(Advection, TemperatureIsAdvectedOnlyWhenEnabled) {
    const int n = 16;
    for (bool useTemp : {true, false}) {
        SimConfig cfg = makeScenario(ScenarioId::S0, n);
        cfg.dt = 1.0f / n;
        cfg.useTemperature = useTemp;
        FluidSolver s(cfg);
        Grid3D& g = s.grid();
        fillUniformFlowX(g, 1.0f);
        g.theta[g.idxC(6, 8, 8)] = 1.0f;
        s.advect();
        if (useTemp) {
            EXPECT_NEAR(g.theta[g.idxC(7, 8, 8)], 1.0f, 1e-5f);
            EXPECT_NEAR(g.theta[g.idxC(6, 8, 8)], 0.0f, 1e-5f);
        }
        else {
            EXPECT_EQ(g.theta[g.idxC(6, 8, 8)], 1.0f);  // polje se ne dira
            EXPECT_EQ(g.theta[g.idxC(7, 8, 8)], 0.0f);
        }
    }
}

// Brzine se prenose istim strujanjem: v i w "pojedu" iste pomake (pozicije uzoraka v i w).
TEST(Advection, VelocityComponentsAreCarriedByFlow) {
    const int n = 16;
    SimConfig cfg = makeScenario(ScenarioId::S0, n);
    cfg.dt = 1.0f / n;
    FluidSolver s(cfg);
    Grid3D& g = s.grid();
    fillUniformFlowX(g, 1.0f);
    g.v[g.idxV(6, 8, 8)] = 0.25f;
    g.w[g.idxW(6, 8, 8)] = -0.5f;
    s.advect();
    // v i w se na svojim uzorcima nalaze 1 celiju dalje u smjeru strujanja
    EXPECT_NEAR(g.v[g.idxV(7, 8, 8)], 0.25f, 1e-4f);
    EXPECT_NEAR(g.w[g.idxW(7, 8, 8)], -0.5f, 1e-4f);
    // i u (daleko od zida) ostaje ravnomjerno u0
    for (int i = 4; i <= n - 4; ++i) EXPECT_NEAR(g.u[g.idxU(i, 8, 8)], 1.0f, 1e-5f);
}

// Sve se cita iz polja s POCETKA koraka: poredjenje sa referentnim racunom koji koristi
// kopiju starih polja (otkriva greske tipa "pisanje u isti bafer iz kojeg se cita").
TEST(Advection, MatchesReferenceComputedFromStartOfStepFields) {
    const int n = 12;
    SimConfig cfg = makeScenario(ScenarioId::S2, n);
    cfg.dt = 0.05f;  // veliki korak: backtrace pogadja vise razlicitih celija
    FluidSolver s(cfg);
    Grid3D& g = s.grid();
    fillRandomVelocity(g, 2);
    s.applyBoundaries();
    std::mt19937 rng(3);
    std::uniform_real_distribution<float> dist(0.0f, 1.0f);
    for (std::size_t idx = 0; idx < g.cellCount(); ++idx) g.c[idx] = g.solid[idx] ? 0.0f : dist(rng);

    const std::vector<float> u0 = g.u, v0 = g.v, w0 = g.w, c0 = g.c;
    auto backTrace = [&](Vec3 x) {
        const Vec3 vel = s.velocityAt(x);  // grid_ jos nije mijenjan
        return Vec3{ x.x - cfg.dt * vel.x, x.y - cfg.dt * vel.y, x.z - cfg.dt * vel.z };
        };
    std::vector<float> uExp(u0.size(), 0.0f), vExp(v0.size(), 0.0f), wExp(w0.size(), 0.0f), cExp(c0.size(), 0.0f);
    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j) {
            for (int i = 0; i <= n; ++i)
                if (!(g.isSolid(i - 1, j, k) || g.isSolid(i, j, k)))
                    uExp[g.idxU(i, j, k)] = s.interpolate(u0, Stagger::U, backTrace(g.uPos(i, j, k)));
            for (int i = 0; i < n; ++i)
                if (!g.solid[g.idxC(i, j, k)])
                    cExp[g.idxC(i, j, k)] = s.interpolate(c0, Stagger::Cell, backTrace(g.cellCenter(i, j, k)));
        }
    for (int k = 0; k < n; ++k)
        for (int j = 0; j <= n; ++j)
            for (int i = 0; i < n; ++i)
                if (!(g.isSolid(i, j - 1, k) || g.isSolid(i, j, k)))
                    vExp[g.idxV(i, j, k)] = s.interpolate(v0, Stagger::V, backTrace(g.vPos(i, j, k)));
    for (int k = 0; k <= n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i)
                if (!(g.isSolid(i, j, k - 1) || g.isSolid(i, j, k)))
                    wExp[g.idxW(i, j, k)] = s.interpolate(w0, Stagger::W, backTrace(g.wPos(i, j, k)));

    s.advect();
    for (std::size_t i = 0; i < uExp.size(); ++i) ASSERT_NEAR(g.u[i], uExp[i], 1e-5f);
    for (std::size_t i = 0; i < vExp.size(); ++i) ASSERT_NEAR(g.v[i], vExp[i], 1e-5f);
    for (std::size_t i = 0; i < wExp.size(); ++i) ASSERT_NEAR(g.w[i], wExp[i], 1e-5f);
    for (std::size_t i = 0; i < cExp.size(); ++i) ASSERT_NEAR(g.c[i], cExp[i], 1e-5f);
}

// Trilinearna interpolacija je konveksna kombinacija: nema novih ekstrema (stabilnost).
TEST(Advection, NoNewExtremaAndSolidCellsStayEmpty) {
    const int   n = 16;
    FluidSolver s(makeScenario(ScenarioId::S2, n));
    Grid3D& g = s.grid();
    fillRandomVelocity(g, 8);
    s.applyBoundaries();
    std::mt19937 rng(4);
    std::uniform_real_distribution<float> dist(0.0f, 1.0f);
    for (std::size_t idx = 0; idx < g.cellCount(); ++idx) g.c[idx] = g.solid[idx] ? 0.0f : dist(rng);

    float umax0 = 0.0f;
    for (float x : g.u) umax0 = std::max(umax0, std::abs(x));
    s.advect();
    for (std::size_t idx = 0; idx < g.cellCount(); ++idx) {
        ASSERT_GE(g.c[idx], 0.0f);
        ASSERT_LE(g.c[idx], 1.0f);
        if (g.solid[idx]) { ASSERT_EQ(g.c[idx], 0.0f); }
    }
    for (float x : g.u) ASSERT_LE(std::abs(x), umax0 + 1e-6f);
}

// Backtrace daleko izvan kutije (CFL >> 1): ogranicavanje drzi rezultat konacnim i u rasponu.
TEST(Advection, StableForHugeTimeStep) {
    SimConfig cfg = makeScenario(ScenarioId::S1, 16);
    cfg.dt = 5.0f;   // CFL ~ 80
    FluidSolver s(cfg);
    Grid3D& g = s.grid();
    fillRandomVelocity(g, 12);
    s.applyBoundaries();
    float umax0 = 0.0f;
    for (float x : g.u) umax0 = std::max(umax0, std::abs(x));
    std::mt19937 rng(10);
    std::uniform_real_distribution<float> dist(0.0f, 1.0f);
    for (float& x : g.c) x = dist(rng);
    s.advect();
    for (float x : g.c) { ASSERT_TRUE(std::isfinite(x)); ASSERT_GE(x, 0.0f); ASSERT_LE(x, 1.0f); }
    for (float x : g.u) { ASSERT_TRUE(std::isfinite(x)); ASSERT_LE(std::abs(x), umax0 + 1e-6f); }
}

// Nakon advekcije stranice uz zid / prepreku su 0 (bez cekanja faze Granice).
TEST(Advection, WallAndObstacleFacesAreZeroAfterAdvect) {
    const int   n = 16;
    FluidSolver s(makeScenario(ScenarioId::S2, n));
    Grid3D& g = s.grid();
    fillRandomVelocity(g, 14);
    s.applyBoundaries();
    s.advect();
    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i <= n; ++i)
                if (g.isSolid(i - 1, j, k) || g.isSolid(i, j, k)) { ASSERT_EQ(g.u[g.idxU(i, j, k)], 0.0f); }
    for (int k = 0; k < n; ++k)
        for (int j = 0; j <= n; ++j)
            for (int i = 0; i < n; ++i)
                if (g.isSolid(i, j - 1, k) || g.isSolid(i, j, k)) { ASSERT_EQ(g.v[g.idxV(i, j, k)], 0.0f); }
    for (int k = 0; k <= n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i)
                if (g.isSolid(i, j, k - 1) || g.isSolid(i, j, k)) { ASSERT_EQ(g.w[g.idxW(i, j, k)], 0.0f); }
}

// Baferi se zamjenjuju, a ne kopiraju: velicine polja ostaju iste i poslije vise poziva.
TEST(Advection, FieldSizesAreStableAfterManySteps) {
    FluidSolver s(makeScenario(ScenarioId::S3, 12));
    const Grid3D& g = s.grid();
    for (int i = 0; i < 5; ++i) s.step();
    EXPECT_EQ(g.u.size(), g.uCount());
    EXPECT_EQ(g.v.size(), g.vCount());
    EXPECT_EQ(g.w.size(), g.wCount());
    EXPECT_EQ(g.c.size(), g.cellCount());
    EXPECT_EQ(g.theta.size(), g.cellCount());
}

// T2 - Konstantan dim: c = 0.5 svuda, proizvoljno polje brzina, 50 koraka -> c ostaje 0.5.
// (S0 i S1 bez izvora, jer izvor namjerno postavlja c = 1.)
TEST(Step, T2_ConstantSmokeStaysConstant) {
    for (ScenarioId id : {ScenarioId::S0, ScenarioId::S1}) {
        SimConfig cfg = makeScenario(id, 16);
        cfg.hasSource = false;
        FluidSolver s(cfg);
        Grid3D& g = s.grid();
        fillRandomVelocity(g, 42);
        std::fill(g.c.begin(), g.c.end(), 0.5f);
        for (int i = 0; i < 50; ++i) s.step();
        for (float x : g.c) ASSERT_EQ(x, 0.5f);
        for (float x : g.u) ASSERT_TRUE(std::isfinite(x));
    }
}

// T2 sa velikim korakom: backtrace stalno izlazi iz kutije -> ogranicavanje se provjerava.
TEST(Step, T2_ConstantSmokeStaysConstantWithClamping) {
    SimConfig cfg = makeScenario(ScenarioId::S0, 16);
    cfg.dt = 0.5f;
    FluidSolver s(cfg);
    Grid3D& g = s.grid();
    fillRandomVelocity(g, 43);
    std::fill(g.c.begin(), g.c.end(), 0.5f);
    for (int i = 0; i < 10; ++i) s.advect();
    for (float x : g.c) ASSERT_EQ(x, 0.5f);
}

// Izvor + advekcija na mirnom fluidu: dim je u izvoru, drugdje (skoro) nula.
TEST(Step, SourceSmokeStaysInPlaceWhenFluidIsAtRest) {
    FluidSolver s(makeScenario(ScenarioId::S1, 32));
    s.step();
    const Grid3D& g = s.grid();
    // celije izvora: c ~ 1; sve ostalo ~ 0
    std::size_t ones = 0;
    for (std::size_t idx = 0; idx < g.cellCount(); ++idx) {
        if (g.c[idx] > 0.99f) ++ones; else { ASSERT_LT(g.c[idx], 1e-4f); }
    }
    EXPECT_EQ(ones, s.sourceCellCount());
}

// Cijeli korak sa advekcijom: sve ostaje konacno, c u [0,1], zidovi 0 (S2, 20 koraka sa sumom).
TEST(Step, FullStepWithAdvectionStaysBounded) {
    const int   n = 16;
    FluidSolver s(makeScenario(ScenarioId::S2, n));
    Grid3D& g = s.grid();
    fillSmoothVelocity(g);
    s.applyBoundaries();
    for (int i = 0; i < 20; ++i) {
        s.step();
        for (float x : g.u) { ASSERT_TRUE(std::isfinite(x)); }
        for (float x : g.c) { ASSERT_GE(x, 0.0f); ASSERT_LE(x, 1.0f + 1e-6f); }
    }
    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j) { ASSERT_EQ(g.u[g.idxU(0, j, k)], 0.0f); ASSERT_EQ(g.u[g.idxU(n, j, k)], 0.0f); }
}


// ===========================================================================
// Faza 2 - Sile (uzgon i hladjenje)
// ===========================================================================

namespace {
    // Tezina dima po visini: srednja z-koordinata ponderisana sa c (0 ako nema dima).
    double smokeCentroidZ(const Grid3D& g) {
        const int n = g.n();
        double sum = 0.0, wz = 0.0;
        for (int k = 0; k < n; ++k)
            for (int j = 0; j < n; ++j)
                for (int i = 0; i < n; ++i) {
                    const double c = g.c[g.idxC(i, j, k)];
                    sum += c;
                    wz += c * g.cellCenter(i, j, k).z;
                }
        return sum > 0.0 ? wz / sum : 0.0;
    }
}  // namespace

// S0 nema sila: faza ne smije stvoriti brzinu ni promijeniti polja.
TEST(Forces, NoForceInS0) {
    FluidSolver s(makeScenario(ScenarioId::S0, 8));
    s.applyForces();
    for (float x : s.grid().w) ASSERT_EQ(x, 0.0f);
    for (float x : s.grid().u) ASSERT_EQ(x, 0.0f);
    for (float x : s.grid().v) ASSERT_EQ(x, 0.0f);
}

// Bez dima nema uzgona (S1): fz = b * c = 0.
TEST(Forces, NoSmokeMeansNoBuoyancy) {
    FluidSolver s(makeScenario(ScenarioId::S1, 8));
    s.applyForces();
    for (float x : s.grid().w) ASSERT_EQ(x, 0.0f);
}

// Formula (4), pojednostavljeno: w_stranice += dt * b * (srednja c dvije celije).
// c(3,3,3) = 1 i c(3,3,2) = 0.5  =>  stranica k=3: 0.75, k=4: 0.5, k=2: 0.25.
TEST(Forces, SimplifiedBuoyancyMatchesFormula) {
    const int   n = 8;
    FluidSolver s(makeScenario(ScenarioId::S1, n));
    Grid3D& g = s.grid();
    const SimConfig& cfg = s.config();
    g.c[g.idxC(3, 3, 3)] = 1.0f;
    g.c[g.idxC(3, 3, 2)] = 0.5f;
    s.applyForces();

    const float k = cfg.dt * cfg.buoyancyB;
    EXPECT_NEAR(g.w[g.idxW(3, 3, 3)], k * 0.75f, 1e-7f);
    EXPECT_NEAR(g.w[g.idxW(3, 3, 4)], k * 0.5f, 1e-7f);
    EXPECT_NEAR(g.w[g.idxW(3, 3, 2)], k * 0.25f, 1e-7f);
    EXPECT_GT(g.w[g.idxW(3, 3, 3)], 0.0f);                  // b > 0: dim se die
    // sve ostale stranice i sve u, v ostaju 0
    for (int kk = 0; kk <= n; ++kk)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) {
                const bool special = (i == 3 && j == 3 && (kk == 2 || kk == 3 || kk == 4));
                if (!special) { ASSERT_EQ(g.w[g.idxW(i, j, kk)], 0.0f); }
            }
    for (float x : g.u) ASSERT_EQ(x, 0.0f);
    for (float x : g.v) ASSERT_EQ(x, 0.0f);
}

// Sila se DODAJE na postojecu brzinu (w += ...), ne zamjenjuje je.
TEST(Forces, ForceIsAddedToExistingVelocity) {
    FluidSolver s(makeScenario(ScenarioId::S1, 8));
    Grid3D& g = s.grid();
    std::fill(g.c.begin(), g.c.end(), 1.0f);
    g.w[g.idxW(2, 2, 4)] = 1.0f;
    s.applyForces();
    const SimConfig& cfg = s.config();
    EXPECT_NEAR(g.w[g.idxW(2, 2, 4)], 1.0f + cfg.dt * cfg.buoyancyB, 1e-6f);
}

// Ravnomjeran dim c = 1: sve unutrasnje w-stranice dobijaju tacno dt*b, zidovi (k=0, k=N) 0.
TEST(Forces, UniformSmokeGivesUniformForceAndWallsStayZero) {
    const int   n = 8;
    FluidSolver s(makeScenario(ScenarioId::S1, n));
    Grid3D& g = s.grid();
    std::fill(g.c.begin(), g.c.end(), 1.0f);
    s.applyForces();
    const SimConfig& cfg = s.config();
    for (int j = 0; j < n; ++j)
        for (int i = 0; i < n; ++i) {
            EXPECT_EQ(g.w[g.idxW(i, j, 0)], 0.0f);
            EXPECT_EQ(g.w[g.idxW(i, j, n)], 0.0f);
            for (int k = 1; k < n; ++k) EXPECT_NEAR(g.w[g.idxW(i, j, k)], cfg.dt * cfg.buoyancyB, 1e-7f);
        }
}

// Linearnost po dt: dvostruki korak daje dvostruku silu.
TEST(Forces, ForceScalesLinearlyWithTimeStep) {
    SimConfig cfg = makeScenario(ScenarioId::S1, 8);
    FluidSolver a(cfg);
    cfg.dt *= 2.0f;
    FluidSolver b(cfg);
    std::fill(a.grid().c.begin(), a.grid().c.end(), 0.6f);
    std::fill(b.grid().c.begin(), b.grid().c.end(), 0.6f);
    a.applyForces();
    b.applyForces();
    const Grid3D& ga = a.grid();
    const Grid3D& gb = b.grid();
    for (std::size_t i = 0; i < ga.w.size(); ++i) ASSERT_NEAR(gb.w[i], 2.0f * ga.w[i], 1e-7f);
}

// Prepreka (S2): na stranice uz cvrstu celiju sila se ne dodaje (brzina kroz prepreku = 0).
TEST(Forces, NoForceOnFacesTouchingObstacle) {
    const int   n = 16;
    FluidSolver s(makeScenario(ScenarioId::S2, n));
    Grid3D& g = s.grid();
    for (std::size_t idx = 0; idx < g.cellCount(); ++idx) g.c[idx] = g.solid[idx] ? 0.0f : 1.0f;
    s.applyForces();
    const SimConfig& cfg = s.config();
    ASSERT_GT(g.solidCount(), 0u);
    int forced = 0;
    for (int k = 0; k <= n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) {
                const float val = g.w[g.idxW(i, j, k)];
                if (g.isSolid(i, j, k - 1) || g.isSolid(i, j, k)) {
                    ASSERT_EQ(val, 0.0f);
                }
                else {
                    ASSERT_NEAR(val, cfg.dt * cfg.buoyancyB, 1e-7f);
                    ++forced;
                }
            }
    EXPECT_GT(forced, 0);
}

// S4 (b < 0): boja tone, w < 0 tamo gdje je boje.
TEST(Forces, NegativeBuoyancyMakesDyeSink) {
    FluidSolver s(makeScenario(ScenarioId::S4, 8));
    Grid3D& g = s.grid();
    ASSERT_LT(s.config().buoyancyB, 0.0f);
    g.c[g.idxC(4, 4, 4)] = 1.0f;
    s.applyForces();
    EXPECT_LT(g.w[g.idxW(4, 4, 4)], 0.0f);
    EXPECT_LT(g.w[g.idxW(4, 4, 5)], 0.0f);
}

// Zrcalna simetrija na nivou sile (dio T5): S4 sa dimom okrenutim po z daje -w iz S1 okrenut po z.
// Gustina (1,2 vs 1000) ne ulazi u silu.
TEST(Forces, S4ForceIsMirrorOfS1) {
    const int   n = 12;
    FluidSolver s1(makeScenario(ScenarioId::S1, n));
    FluidSolver s4(makeScenario(ScenarioId::S4, n));
    Grid3D& g1 = s1.grid();
    Grid3D& g4 = s4.grid();
    std::mt19937 rng(17);
    std::uniform_real_distribution<float> dist(0.0f, 1.0f);
    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) {
                const float c = dist(rng);
                g1.c[g1.idxC(i, j, k)] = c;
                g4.c[g4.idxC(i, j, n - 1 - k)] = c;
            }
    s1.applyForces();
    s4.applyForces();
    for (int k = 0; k <= n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i)
                ASSERT_NEAR(g4.w[g4.idxW(i, j, n - k)], -g1.w[g1.idxW(i, j, k)], 1e-6f);
}

// S3, puni oblik (4): w += dt * (-alpha*c + beta*theta), sa theta prije hladjenja.
TEST(Forces, FullFormBuoyancyUsesTemperature) {
    const int   n = 8;
    FluidSolver s(makeScenario(ScenarioId::S3, n));
    Grid3D& g = s.grid();
    const SimConfig& cfg = s.config();
    ASSERT_TRUE(cfg.useTemperature);
    g.c[g.idxC(3, 3, 3)] = 1.0f;
    g.theta[g.idxC(3, 3, 3)] = 1.0f;
    g.c[g.idxC(3, 3, 2)] = 0.0f;
    g.theta[g.idxC(3, 3, 2)] = 0.5f;
    s.applyForces();
    // stranica izmedju k=2 i k=3: c = 0.5, theta = 0.75
    const float expected = cfg.dt * (-cfg.alpha * 0.5f + cfg.beta * 0.75f);
    EXPECT_NEAR(g.w[g.idxW(3, 3, 3)], expected, 1e-7f);
    EXPECT_GT(expected, 0.0f);   // beta*theta prevladava: topao zrak se die
    // b iz pojednostavljenog oblika se u S3 ne koristi
    EXPECT_EQ(cfg.buoyancyB, 0.0f);
}

// Cist dim bez temperature u S3: uzgon je samo -alpha*c (teze cestice: tone).
TEST(Forces, FullFormSmokeAloneSinks) {
    FluidSolver s(makeScenario(ScenarioId::S3, 8));
    Grid3D& g = s.grid();
    const SimConfig& cfg = s.config();
    g.c[g.idxC(3, 3, 3)] = 1.0f;
    g.c[g.idxC(3, 3, 2)] = 1.0f;
    s.applyForces();
    EXPECT_NEAR(g.w[g.idxW(3, 3, 3)], -cfg.dt * cfg.alpha, 1e-7f);
}

// Hladjenje: theta *= (1 - k dt) u svakoj celiji, dim c se ne mijenja.
TEST(Forces, TemperatureCoolsEveryCell) {
    FluidSolver s(makeScenario(ScenarioId::S3, 8));
    Grid3D& g = s.grid();
    const SimConfig& cfg = s.config();
    std::fill(g.theta.begin(), g.theta.end(), 0.8f);
    std::fill(g.c.begin(), g.c.end(), 0.3f);
    s.applyForces();
    const float keep = 1.0f - cfg.coolingK * cfg.dt;
    for (float t : g.theta) ASSERT_NEAR(t, 0.8f * keep, 1e-7f);
    for (float x : g.c) ASSERT_EQ(x, 0.3f);
}

// Hladjenje daje priblizno eksponencijalni pad: poslije 1 s (200 koraka) theta ~ exp(-k*1s).
TEST(Forces, CoolingDecaysLikeExponential) {
    FluidSolver s(makeScenario(ScenarioId::S3, 4));
    Grid3D& g = s.grid();
    const SimConfig& cfg = s.config();
    std::fill(g.theta.begin(), g.theta.end(), 1.0f);
    for (int m = 0; m < 200; ++m) s.applyForces();
    const double expected = std::pow(1.0 - static_cast<double>(cfg.coolingK) * cfg.dt, 200);
    EXPECT_NEAR(g.theta[0], expected, 1e-4);
    EXPECT_NEAR(g.theta[0], std::exp(-static_cast<double>(cfg.coolingK) * 200 * cfg.dt), 2e-3);
}

// Bez useTemperature (S1, S2, S4) polje theta se ne koristi i ne mijenja.
TEST(Forces, ThetaIsIgnoredWithoutTemperatureModel) {
    FluidSolver s(makeScenario(ScenarioId::S1, 8));
    Grid3D& g = s.grid();
    std::fill(g.theta.begin(), g.theta.end(), 0.7f);
    s.applyForces();
    for (float t : g.theta) ASSERT_EQ(t, 0.7f);
    for (float x : g.w) ASSERT_EQ(x, 0.0f);   // theta ne daje uzgon, a c = 0
}

// Sila djeluje samo na w: u i v se nikad ne diraju (ni u S3).
TEST(Forces, OnlyVerticalVelocityChanges) {
    for (ScenarioId id : {ScenarioId::S1, ScenarioId::S2, ScenarioId::S3, ScenarioId::S4}) {
        FluidSolver s(makeScenario(id, 12));
        Grid3D& g = s.grid();
        std::fill(g.c.begin(), g.c.end(), 0.9f);
        std::fill(g.theta.begin(), g.theta.end(), 0.9f);
        s.applyForces();
        for (float x : g.u) ASSERT_EQ(x, 0.0f);
        for (float x : g.v) ASSERT_EQ(x, 0.0f);
    }
}

// Sile unose divergenciju (uzgon nije ravnomjeran), a projekcija je opet uklanja:
// izvor -> sile -> granice -> pritisak do tolerance -> projekcija (S1 i S2).
TEST(Forces, BuoyancyDivergenceIsRemovedByProjection) {
    for (ScenarioId id : {ScenarioId::S1, ScenarioId::S2}) {
        FluidSolver s(makeScenario(id, 16));
        s.applySource();
        s.applyForces();
        s.applyBoundaries();
        const double before = maxDivNow(s);
        ASSERT_GT(before, 0.0);
        s.solvePressureToTolerance(1e-6f, 20000);
        s.projectVelocity();
        EXPECT_LT(maxDivNow(s), before / 1000.0);
    }
}

// Cijeli korak: S1 vise nije "mirna" - uzgon pokrece fluid i dim se die.
TEST(Step, S1BuoyancyStartsMotionUpwards) {
    FluidSolver s(makeScenario(ScenarioId::S1, 16));
    s.step();
    const Grid3D& g = s.grid();
    float wmax = 0.0f;
    for (float x : g.w) wmax = std::max(wmax, x);
    EXPECT_GT(wmax, 0.0f);
    // iznad izvora (centar kutije po x, y) w je pozitivno
    const int n = g.n();
    EXPECT_GT(g.w[g.idxW(n / 2, n / 2, 3)], 0.0f);
}

// Dim se u S1 die: teziste dima po visini raste s vremenom (100 koraka = 0,5 s;
// izmjereno na N = 16: 0,125 -> 0,168, a poslije 200 koraka 0,258).
TEST(Step, S1SmokeRisesOverTime) {
    FluidSolver s(makeScenario(ScenarioId::S1, 16));
    s.step();
    const double z1 = smokeCentroidZ(s.grid());
    for (int i = 0; i < 99; ++i) s.step();
    const double z100 = smokeCentroidZ(s.grid());
    EXPECT_GT(z100, z1 + 0.03) << "z(1) = " << z1 << ", z(100) = " << z100;
}

// S4 je zrcalna slika: boja tone, teziste dima pada.
TEST(Step, S4DyeSinksOverTime) {
    FluidSolver s(makeScenario(ScenarioId::S4, 16));
    s.step();
    const double z1 = smokeCentroidZ(s.grid());
    for (int i = 0; i < 99; ++i) s.step();
    const double z100 = smokeCentroidZ(s.grid());
    EXPECT_LT(z100, z1 - 0.03) << "z(1) = " << z1 << ", z(100) = " << z100;
}

// Prvi korak S1 i S4: c je zrcalno isto (advekcija ide prije sila), a w u S4 je zrcalno -w iz S1.
TEST(Step, S4FirstStepIsMirrorOfS1) {
    const int   n = 16;
    FluidSolver s1(makeScenario(ScenarioId::S1, n));
    FluidSolver s4(makeScenario(ScenarioId::S4, n));
    // izvor S1 je u z = 0.15, S4 u z = 0.85: tacno zrcalno za n = 16 (0.15 -> 0.85)
    s1.step();
    s4.step();
    const Grid3D& g1 = s1.grid();
    const Grid3D& g4 = s4.grid();
    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i)
                ASSERT_NEAR(g4.c[g4.idxC(i, j, n - 1 - k)], g1.c[g1.idxC(i, j, k)], 1e-6f);
    for (int k = 0; k <= n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i)
                ASSERT_NEAR(g4.w[g4.idxW(i, j, n - k)], -g1.w[g1.idxW(i, j, k)], 1e-4f);
}

// S3: temperatura se hladi u koraku i dalje ostaje u [0, 1]; dim i temperatura se die.
TEST(Step, S3TemperatureCoolsAndStaysBounded) {
    FluidSolver s(makeScenario(ScenarioId::S3, 16));
    for (int i = 0; i < 30; ++i) {
        s.step();
        for (float t : s.grid().theta) { ASSERT_GE(t, 0.0f); ASSERT_LE(t, 1.0f + 1e-6f); }
        for (float x : s.grid().w) { ASSERT_TRUE(std::isfinite(x)); }
    }
    // dalje od izvora se vidi hladjenje: theta poslije koraka u izvoru je 1 * (1 - k dt) < 1
    const Grid3D& g = s.grid();
    const int     n = g.n();
    EXPECT_LT(g.theta[g.idxC(n / 2, n / 2, 2)], 1.0f);
    EXPECT_GT(g.theta[g.idxC(n / 2, n / 2, 2)], 0.99f);
    // i S3 se pokrece (uzgon iz theta)
    float wmax = 0.0f;
    for (float x : g.w) wmax = std::max(wmax, x);
    EXPECT_GT(wmax, 0.0f);
}

// Cijela simulacija 100 koraka (S1, S2, S3, S4): sve konacno, c u [0,1], zidovi tacno 0 (T4).
TEST(Step, FullSimulationStaysValid) {
    for (ScenarioId id : {ScenarioId::S1, ScenarioId::S2, ScenarioId::S3, ScenarioId::S4}) {
        const int   n = 16;
        FluidSolver s(makeScenario(id, n));
        Grid3D& g = s.grid();
        for (int step = 0; step < 100; ++step) s.step();
        for (float x : g.u) ASSERT_TRUE(std::isfinite(x));
        for (float x : g.v) ASSERT_TRUE(std::isfinite(x));
        for (float x : g.w) ASSERT_TRUE(std::isfinite(x));
        for (float x : g.p) ASSERT_TRUE(std::isfinite(x));
        for (float x : g.c) { ASSERT_GE(x, 0.0f); ASSERT_LE(x, 1.0f + 1e-5f); }
        for (int k = 0; k < n; ++k)
            for (int j = 0; j < n; ++j) { ASSERT_EQ(g.u[g.idxU(0, j, k)], 0.0f); ASSERT_EQ(g.u[g.idxU(n, j, k)], 0.0f); }
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) { ASSERT_EQ(g.w[g.idxW(i, j, 0)], 0.0f); ASSERT_EQ(g.w[g.idxW(i, j, n)], 0.0f); }
    }
}


// ===========================================================================
// Faza 7 - Dijagnostika i mjerenje vremena po fazama
// ===========================================================================

// Mirovanje: sve statistike su nula, nema nevazecih vrijednosti.
TEST(Diagnostics, RestingStateIsAllZero) {
    FluidSolver s(makeScenario(ScenarioId::S0, 16));
    const Diagnostics d = s.computeDiagnostics();
    EXPECT_EQ(d.maxSpeed, 0.0);
    EXPECT_EQ(d.cfl, 0.0);
    EXPECT_FALSE(d.cflAboveLimit);
    EXPECT_EQ(d.maxDivergence, 0.0);
    EXPECT_EQ(d.smokeTotal, 0.0);
    EXPECT_EQ(d.smokeMin, 0.0);
    EXPECT_EQ(d.smokeMax, 0.0);
    EXPECT_TRUE(d.smokeInRange);
    EXPECT_EQ(d.invalidCount, 0u);
    EXPECT_TRUE(d.ok());
    EXPECT_EQ(d.step, 0);
}

// Najveca brzina: najveca |komponenta| po u, v i w (i negativne vrijednosti).
TEST(Diagnostics, MaxSpeedIsLargestAbsoluteComponent) {
    FluidSolver s(makeScenario(ScenarioId::S0, 8));
    Grid3D& g = s.grid();
    g.u[g.idxU(2, 3, 4)] = -2.0f;
    g.v[g.idxV(1, 1, 1)] = 1.5f;
    g.w[g.idxW(5, 5, 5)] = 0.3f;
    EXPECT_DOUBLE_EQ(s.computeDiagnostics().maxSpeed, 2.0);
    g.w[g.idxW(5, 5, 5)] = -7.25f;
    EXPECT_DOUBLE_EQ(s.computeDiagnostics().maxSpeed, 7.25);
    g.v[g.idxV(0, 0, 0)] = 9.0f;
    EXPECT_DOUBLE_EQ(s.computeDiagnostics().maxSpeed, 9.0);
}

// CFL = max|u| * dt / h, a granica je 3 (spec. 2.9).
TEST(Diagnostics, CflFollowsFormulaAndLimit) {
    const int   n = 32;
    FluidSolver s(makeScenario(ScenarioId::S0, n));
    Grid3D& g = s.grid();
    const double ratio = static_cast<double>(s.config().dt) / g.h();   // dt / h

    g.u[g.idxU(3, 3, 3)] = 1.0f;
    Diagnostics d = s.computeDiagnostics();
    EXPECT_NEAR(d.cfl, 1.0 * ratio, 1e-9);
    EXPECT_FALSE(d.cflAboveLimit);

    g.u[g.idxU(3, 3, 3)] = static_cast<float>(2.9 / ratio);
    EXPECT_FALSE(s.computeDiagnostics().cflAboveLimit);
    g.u[g.idxU(3, 3, 3)] = static_cast<float>(3.1 / ratio);
    d = s.computeDiagnostics();
    EXPECT_NEAR(d.cfl, 3.1, 1e-4);
    EXPECT_TRUE(d.cflAboveLimit);
}

// Divergencija: ista vrijednost kao maxAbsDivergence() za primjer iz spec. 2.6.
TEST(Diagnostics, DivergenceMatchesSolverValue) {
    const int   n = 4;
    FluidSolver s(makeScenario(ScenarioId::S0, n));
    Grid3D& g = s.grid();
    g.u[g.idxU(1, 1, 1)] = 0.3f;
    g.u[g.idxU(2, 1, 1)] = 0.5f;
    const Diagnostics d = s.computeDiagnostics();
    EXPECT_NEAR(d.maxDivergence, 0.5 / g.h(), 1e-4);      // celija (2,1,1): -0,5/h
    EXPECT_DOUBLE_EQ(d.maxDivergence, s.maxAbsDivergence());
}

// Ukupna kolicina dima = suma c * h^3 (ne zavisi od broja celija).
TEST(Diagnostics, SmokeTotalIsSumTimesCellVolume) {
    const int   n = 8;
    FluidSolver s(makeScenario(ScenarioId::S0, n));
    Grid3D& g = s.grid();
    g.c[g.idxC(1, 1, 1)] = 1.0f;
    g.c[g.idxC(2, 1, 1)] = 0.5f;
    g.c[g.idxC(3, 1, 1)] = 0.25f;
    const double h = g.h();
    const Diagnostics d = s.computeDiagnostics();
    EXPECT_NEAR(d.smokeTotal, 1.75 * h * h * h, 1e-12);
    EXPECT_FLOAT_EQ(static_cast<float>(d.smokeMax), 1.0f);
    EXPECT_FLOAT_EQ(static_cast<float>(d.smokeMin), 0.0f);
}

// Izvor S1 (kugla r = 0,08 m): kolicina dima ~ zapremina kugle, na vise rezolucija.
TEST(Diagnostics, SourceSmokeApproximatesSphereVolume) {
    const double sphere = 4.0 / 3.0 * kPi * 0.08 * 0.08 * 0.08;
    for (int n : {32, 64}) {
        FluidSolver s(makeScenario(ScenarioId::S1, n));
        s.applySource();
        const double total = s.computeDiagnostics().smokeTotal;
        EXPECT_NEAR(total, sphere, 0.15 * sphere) << "N = " << n;
    }
}

// Raspon dima: c izvan [0, 1] se prijavljuje, granicne vrijednosti i zaokruzivanje ne.
TEST(Diagnostics, SmokeRangeCheck) {
    FluidSolver s(makeScenario(ScenarioId::S0, 8));
    Grid3D& g = s.grid();
    g.c[0] = 1.0f;
    g.c[1] = 0.0f;
    EXPECT_TRUE(s.computeDiagnostics().smokeInRange);
    g.c[2] = 1.0f + 1e-7f;                          // zaokruzivanje float-a je dozvoljeno
    EXPECT_TRUE(s.computeDiagnostics().smokeInRange);

    g.c[2] = 1.01f;
    Diagnostics d = s.computeDiagnostics();
    EXPECT_FALSE(d.smokeInRange);
    EXPECT_FALSE(d.ok());
    EXPECT_NEAR(d.smokeMax, 1.01, 1e-6);

    g.c[2] = 0.5f;
    g.c[3] = -0.01f;
    d = s.computeDiagnostics();
    EXPECT_FALSE(d.smokeInRange);
    EXPECT_NEAR(d.smokeMin, -0.01, 1e-6);
    EXPECT_EQ(d.invalidCount, 0u);   // ovo nije NaN, nego pogresan raspon
}

// NaN i Inf se otkrivaju u SVAKOM polju (u, v, w, p, c, theta) i broje.
TEST(Diagnostics, DetectsNaNAndInfInEveryField) {
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    for (float bad : {nan, inf, -inf}) {
        for (int field = 0; field < 6; ++field) {
            FluidSolver s(makeScenario(ScenarioId::S3, 8));
            Grid3D& g = s.grid();
            std::vector<float>* f[] = { &g.u, &g.v, &g.w, &g.p, &g.c, &g.theta };
            (*f[field])[5] = bad;
            const Diagnostics d = s.computeDiagnostics();
            EXPECT_TRUE(d.hasInvalid()) << "polje " << field;
            EXPECT_EQ(d.invalidCount, 1u) << "polje " << field;
            EXPECT_FALSE(d.ok());
        }
    }
}

// Nevazece vrijednosti ne kvare ostale statistike (max brzina i c-raspon su nad konacnim vrijednostima).
TEST(Diagnostics, InvalidValuesDoNotPoisonOtherStatistics) {
    FluidSolver s(makeScenario(ScenarioId::S0, 8));
    Grid3D& g = s.grid();
    g.u[3] = std::numeric_limits<float>::quiet_NaN();
    g.v[4] = 2.0f;
    g.c[7] = std::numeric_limits<float>::infinity();
    g.c[8] = 0.5f;
    const Diagnostics d = s.computeDiagnostics();
    EXPECT_EQ(d.invalidCount, 2u);
    EXPECT_DOUBLE_EQ(d.maxSpeed, 2.0);
    EXPECT_TRUE(std::isfinite(d.smokeTotal));
    EXPECT_DOUBLE_EQ(d.smokeMax, 0.5);
}

// Dijagnostika ne mijenja polja simulacije (osim pomocne divergencije).
TEST(Diagnostics, DoesNotModifyFields) {
    FluidSolver s(makeScenario(ScenarioId::S2, 12));
    fillSmoothVelocity(s.grid());
    s.applyBoundaries();
    for (int i = 0; i < 3; ++i) s.step();
    const Grid3D g0 = s.grid();
    s.computeDiagnostics();
    const Grid3D& g = s.grid();
    EXPECT_EQ(g.u, g0.u);
    EXPECT_EQ(g.v, g0.v);
    EXPECT_EQ(g.w, g0.w);
    EXPECT_EQ(g.p, g0.p);
    EXPECT_EQ(g.c, g0.c);
    EXPECT_EQ(g.theta, g0.theta);
}

// "Povremeno": dijagnostika se u step() izvrsava svakih diagnosticsEvery koraka.
TEST(Diagnostics, RunsEveryNSteps) {
    SimConfig cfg = makeScenario(ScenarioId::S1, 12);
    cfg.diagnosticsEvery = 5;
    FluidSolver s(cfg);
    for (int i = 0; i < 4; ++i) s.step();
    EXPECT_EQ(s.diagnosticsCount(), 0);
    s.step();
    EXPECT_EQ(s.diagnosticsCount(), 1);
    EXPECT_EQ(s.lastDiagnostics().step, 5);
    for (int i = 0; i < 7; ++i) s.step();
    EXPECT_EQ(s.stepCount(), 12);
    EXPECT_EQ(s.diagnosticsCount(), 2);
    EXPECT_EQ(s.lastDiagnostics().step, 10);
}

TEST(Diagnostics, CanBeDisabledAndDefaultIsEveryTenSteps) {
    EXPECT_EQ(SimConfig{}.diagnosticsEvery, 10);
    SimConfig cfg = makeScenario(ScenarioId::S1, 12);
    cfg.diagnosticsEvery = 0;
    FluidSolver s(cfg);
    for (int i = 0; i < 20; ++i) s.step();
    EXPECT_EQ(s.diagnosticsCount(), 0);
    EXPECT_EQ(s.lastDiagnostics().step, 0);
    EXPECT_EQ(s.phaseTimes().of(Phase::Diagnostics), 0.0);
}

// Zabiljezena dijagnostika je ista kao rucno mjerenje u istom trenutku.
TEST(Diagnostics, RecordedValuesMatchManualMeasurement) {
    SimConfig cfg = makeScenario(ScenarioId::S1, 16);
    cfg.diagnosticsEvery = 10;
    FluidSolver s(cfg);
    for (int i = 0; i < 10; ++i) s.step();
    const Diagnostics rec = s.lastDiagnostics();
    const Diagnostics now = s.computeDiagnostics();
    EXPECT_EQ(rec.step, 10);
    EXPECT_DOUBLE_EQ(rec.maxSpeed, now.maxSpeed);
    EXPECT_DOUBLE_EQ(rec.cfl, now.cfl);
    EXPECT_DOUBLE_EQ(rec.maxDivergence, now.maxDivergence);
    EXPECT_DOUBLE_EQ(rec.smokeTotal, now.smokeTotal);
    EXPECT_EQ(rec.invalidCount, now.invalidCount);
}

// Stvarna simulacija: S1 je valjana (bez NaN, c u [0,1]), dim se nakuplja, CFL ostaje daleko ispod 3.
TEST(Diagnostics, RealRunIsValidAndSmokeAccumulates) {
    for (ScenarioId id : {ScenarioId::S1, ScenarioId::S2, ScenarioId::S3, ScenarioId::S4}) {
        SimConfig cfg = makeScenario(id, 16);
        cfg.diagnosticsEvery = 10;
        FluidSolver s(cfg);
        double prevSmoke = 0.0;
        for (int round = 0; round < 10; ++round) {
            for (int i = 0; i < 10; ++i) s.step();
            const Diagnostics& d = s.lastDiagnostics();
            ASSERT_TRUE(d.ok()) << scenarioName(id) << " korak " << d.step;
            EXPECT_FALSE(d.cflAboveLimit);
            EXPECT_GT(d.maxSpeed, 0.0);
            EXPECT_GE(d.smokeTotal, prevSmoke * 0.999);   // izvor stalno ubacuje dim
            prevSmoke = d.smokeTotal;
        }
        EXPECT_GT(s.peakCfl(), 0.0);
        EXPECT_LT(s.peakCfl(), Diagnostics::kMaxCfl);
        EXPECT_GE(s.peakCfl(), s.lastDiagnostics().cfl);
    }
}

// Dijagnostika u koraku primijeti pokvarenu vrijednost (NaN ubacen u dim).
TEST(Diagnostics, StepReportsInjectedNaN) {
    SimConfig cfg = makeScenario(ScenarioId::S1, 12);
    cfg.diagnosticsEvery = 1;
    FluidSolver s(cfg);
    s.grid().c[s.grid().idxC(6, 6, 6)] = std::numeric_limits<float>::quiet_NaN();
    s.step();
    EXPECT_TRUE(s.lastDiagnostics().hasInvalid());
    EXPECT_FALSE(s.lastDiagnostics().ok());
}

// Veliki korak: CFL > 3 se prijavljuje (program mora upozoriti da se korak smanji).
TEST(Diagnostics, LargeTimeStepRaisesCflFlag) {
    SimConfig cfg = makeScenario(ScenarioId::S1, 16);
    cfg.dt = 0.5f;
    cfg.diagnosticsEvery = 1;
    FluidSolver s(cfg);
    fillRandomVelocity(s.grid(), 3);
    s.applyBoundaries();
    s.step();
    EXPECT_TRUE(s.lastDiagnostics().cflAboveLimit);
    EXPECT_GT(s.peakCfl(), Diagnostics::kMaxCfl);
}

// reset() brise dijagnostiku, brojace i vremena.
TEST(Diagnostics, ResetClearsEverything) {
    FluidSolver s(makeScenario(ScenarioId::S1, 12));
    for (int i = 0; i < 10; ++i) s.step();
    ASSERT_GT(s.diagnosticsCount(), 0);
    s.reset();
    EXPECT_EQ(s.diagnosticsCount(), 0);
    EXPECT_EQ(s.lastDiagnostics().step, 0);
    EXPECT_EQ(s.peakCfl(), 0.0);
    EXPECT_EQ(s.phaseTimes().total(), 0.0);
    EXPECT_EQ(s.stepCount(), 0);
}

// ---- mjerenje vremena po fazama -------------------------------------------

TEST(PhaseTiming, PhaseNamesAreDistinctAndNonEmpty) {
    std::set<std::string> names;
    for (std::size_t i = 0; i < kPhaseCount; ++i) {
        const std::string n = phaseName(static_cast<Phase>(i));
        EXPECT_FALSE(n.empty());
        EXPECT_NE(n, "?");
        names.insert(n);
    }
    EXPECT_EQ(names.size(), kPhaseCount);
    EXPECT_EQ(kPhaseCount, 8u);   // faze 0..7 iz tabele 5
}

TEST(PhaseTiming, EveryPhaseIsTimedInStep) {
    SimConfig cfg = makeScenario(ScenarioId::S1, 24);
    cfg.diagnosticsEvery = 1;
    FluidSolver s(cfg);
    EXPECT_EQ(s.phaseTimes().total(), 0.0);
    for (int i = 0; i < 3; ++i) s.step();
    const PhaseTimes& t = s.phaseTimes();
    for (std::size_t i = 0; i < kPhaseCount; ++i) EXPECT_GE(t.seconds[i], 0.0);
    EXPECT_GT(t.total(), 0.0);
    // pritisak (80 Jacobijevih iteracija) mora biti skuplji od izvora (nekoliko celija)
    EXPECT_GT(t.of(Phase::Pressure), t.of(Phase::Source));
    EXPECT_GT(t.of(Phase::Pressure), 0.0);
    EXPECT_GT(t.of(Phase::Advection), 0.0);
}

TEST(PhaseTiming, TimesAccumulateAndCanBeReset) {
    FluidSolver s(makeScenario(ScenarioId::S1, 16));
    s.step();
    const double t1 = s.phaseTimes().total();
    s.step();
    EXPECT_GT(s.phaseTimes().total(), t1);
    s.resetPhaseTimes();
    EXPECT_EQ(s.phaseTimes().total(), 0.0);
    EXPECT_EQ(s.stepCount(), 2);   // brojac koraka se ne dira
}

// Mjerenje ne mijenja racun: step() daje bit-tacno isto kao rucni poziv svih faza istim redom.
TEST(PhaseTiming, StepEqualsManualPhaseSequence) {
    for (ScenarioId id : {ScenarioId::S1, ScenarioId::S2, ScenarioId::S3}) {
        SimConfig cfg = makeScenario(id, 12);
        cfg.diagnosticsEvery = 0;
        FluidSolver a(cfg), b(cfg);
        for (int i = 0; i < 5; ++i) {
            a.step();
            b.applySource();
            b.advect();
            b.applyForces();
            b.applyBoundaries();
            b.computeDivergence();
            b.solvePressure();
            b.projectVelocity();
        }
        EXPECT_EQ(a.grid().u, b.grid().u);
        EXPECT_EQ(a.grid().v, b.grid().v);
        EXPECT_EQ(a.grid().w, b.grid().w);
        EXPECT_EQ(a.grid().p, b.grid().p);
        EXPECT_EQ(a.grid().c, b.grid().c);
        EXPECT_EQ(a.grid().theta, b.grid().theta);
    }
}

// Dijagnostika (cak i svaki korak) ne mijenja rezultat simulacije.
TEST(PhaseTiming, DiagnosticsDoNotChangeSimulationResult) {
    SimConfig on = makeScenario(ScenarioId::S2, 12);
    on.diagnosticsEvery = 1;
    SimConfig off = on;
    off.diagnosticsEvery = 0;
    FluidSolver a(on), b(off);
    for (int i = 0; i < 20; ++i) { a.step(); b.step(); }
    EXPECT_EQ(a.grid().u, b.grid().u);
    EXPECT_EQ(a.grid().w, b.grid().w);
    EXPECT_EQ(a.grid().c, b.grid().c);
    EXPECT_EQ(a.grid().p, b.grid().p);
}


// ===========================================================================
// VTK izvoz (.vti za ParaView)
// ===========================================================================

namespace {
    namespace fs = std::filesystem;

    // Privremeni folder za jedan test; brise se na kraju.
    struct TempDir {
        fs::path path;
        explicit TempDir(const std::string& name) {
            path = fs::temp_directory_path() / ("fluid_vtk_test_" + name);
            fs::remove_all(path);
            fs::create_directories(path);
        }
        ~TempDir() {
            std::error_code ec;
            fs::remove_all(path, ec);
        }
        std::string file(const std::string& name) const { return (path / name).string(); }
    };

    std::string readTextFile(const std::string& path) {
        std::ifstream in(path, std::ios::binary);
        std::ostringstream ss;
        ss << in.rdbuf();
        return ss.str();
    }

    // Tekst izmedju '>' otvarajuceg taga DataArray sa datim imenom i '</DataArray>'.
    std::string arrayText(const std::string& xml, const std::string& name) {
        const std::size_t at = xml.find("Name=\"" + name + "\"");
        if (at == std::string::npos) return {};
        const std::size_t begin = xml.find('>', at) + 1;
        const std::size_t end = xml.find("</DataArray>", begin);
        return xml.substr(begin, end - begin);
    }

    std::vector<double> arrayValues(const std::string& xml, const std::string& name) {
        std::istringstream in(arrayText(xml, name));
        std::vector<double> v;
        double x;
        while (in >> x) v.push_back(x);
        return v;
    }

    // Vrijednost atributa (npr. WholeExtent) iz prvog taga u kojem se javlja.
    std::string xmlAttr(const std::string& xml, const std::string& attr) {
        // razmak ispred imena: "Extent" ne smije pogoditi unutar "WholeExtent"
        const std::string key = " " + attr + "=\"";
        const std::size_t at = xml.find(key);
        if (at == std::string::npos) return {};
        const std::size_t b = at + key.size();
        return xml.substr(b, xml.find('"', b) - b);
    }

    std::size_t countOf(const std::string& text, const std::string& what) {
        std::size_t n = 0;
        for (std::size_t at = text.find(what); at != std::string::npos; at = text.find(what, at + what.size())) ++n;
        return n;
    }
}  // namespace

TEST(VTKExport, WritesWellFormedFileAndReturnsTrue) {
    TempDir     dir("basic");
    FluidSolver s(makeScenario(ScenarioId::S1, 8));
    const std::string path = dir.file("a.vti");
    ASSERT_TRUE(VTKExporter::writeVTI(s.grid(), path));
    ASSERT_TRUE(fs::exists(path));
    const std::string xml = readTextFile(path);
    EXPECT_EQ(xml.rfind("<?xml", 0), 0u);
    EXPECT_NE(xml.find("<VTKFile type=\"ImageData\""), std::string::npos);
    EXPECT_NE(xml.find("byte_order=\"LittleEndian\""), std::string::npos);
    EXPECT_NE(xml.find("</VTKFile>"), std::string::npos);
    // tacno tri polja, svi tagovi zatvoreni
    EXPECT_EQ(countOf(xml, "<DataArray"), 3u);
    EXPECT_EQ(countOf(xml, "</DataArray>"), 3u);
    EXPECT_EQ(countOf(xml, "<Piece"), countOf(xml, "</Piece>"));
    EXPECT_EQ(countOf(xml, "<CellData"), countOf(xml, "</CellData>"));
}

// N celija po osi -> N+1 tacaka: extent 0..N, razmak h, pocetak (0,0,0).
TEST(VTKExport, HeaderDescribesGrid) {
    TempDir     dir("header");
    const int   n = 16;
    FluidSolver s(makeScenario(ScenarioId::S0, n));
    ASSERT_TRUE(VTKExporter::writeVTI(s.grid(), dir.file("h.vti")));
    const std::string xml = readTextFile(dir.file("h.vti"));
    EXPECT_EQ(xmlAttr(xml, "WholeExtent"), "0 16 0 16 0 16");
    EXPECT_EQ(xmlAttr(xml, "Extent"), "0 16 0 16 0 16");
    EXPECT_EQ(xmlAttr(xml, "Origin"), "0 0 0");
    std::istringstream sp(xmlAttr(xml, "Spacing"));
    double hx = 0, hy = 0, hz = 0;
    sp >> hx >> hy >> hz;
    EXPECT_NEAR(hx, 1.0 / n, 1e-9);
    EXPECT_NEAR(hy, 1.0 / n, 1e-9);
    EXPECT_NEAR(hz, 1.0 / n, 1e-9);
    // kutija je 1 m x 1 m x 1 m: n * h = 1
    EXPECT_NEAR(hx * n, 1.0, 1e-6);
}

TEST(VTKExport, ArraysHaveDeclaredNamesTypesAndSizes) {
    TempDir     dir("sizes");
    const int   n = 12;
    FluidSolver s(makeScenario(ScenarioId::S2, n));
    ASSERT_TRUE(VTKExporter::writeVTI(s.grid(), dir.file("s.vti")));
    const std::string xml = readTextFile(dir.file("s.vti"));
    const std::size_t cells = static_cast<std::size_t>(n) * n * n;
    EXPECT_EQ(arrayValues(xml, "c").size(), cells);
    EXPECT_EQ(arrayValues(xml, "velocity").size(), 3 * cells);
    EXPECT_EQ(arrayValues(xml, "solid").size(), cells);
    EXPECT_NE(xml.find("Name=\"velocity\" NumberOfComponents=\"3\""), std::string::npos);
    EXPECT_NE(xml.find("Name=\"c\" NumberOfComponents=\"1\""), std::string::npos);
    EXPECT_NE(xml.find("type=\"UInt8\" Name=\"solid\""), std::string::npos);
    EXPECT_NE(xml.find("Scalars=\"c\" Vectors=\"velocity\""), std::string::npos);
}

// c se upisuje u redoslijedu mreze: x najbrze, pa y, pa z (kao VTK ocekuje).
TEST(VTKExport, SmokeIsWrittenInCellOrder) {
    TempDir     dir("smoke");
    const int   n = 8;
    FluidSolver s(makeScenario(ScenarioId::S0, n));
    Grid3D& g = s.grid();
    std::mt19937 rng(5);
    std::uniform_real_distribution<float> dist(0.0f, 1.0f);
    for (float& x : g.c) x = dist(rng);
    ASSERT_TRUE(VTKExporter::writeVTI(g, dir.file("c.vti")));
    const std::vector<double> c = arrayValues(readTextFile(dir.file("c.vti")), "c");
    ASSERT_EQ(c.size(), g.cellCount());
    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) {
                const std::size_t idx = static_cast<std::size_t>(i) + n * (static_cast<std::size_t>(j) + n * k);
                ASSERT_NEAR(c[idx], g.c[g.idxC(i, j, k)], 1e-6);
            }
}

// Pojedinacne stranice: provjerava se sparivanje stranica i redoslijed komponenti (vx, vy, vz).
TEST(VTKExport, VelocityIsAveragedFromTwoFacesPerAxis) {
    TempDir     dir("vel1");
    const int   n = 4;
    FluidSolver s(makeScenario(ScenarioId::S0, n));
    Grid3D& g = s.grid();
    g.u[g.idxU(1, 0, 0)] = 1.0f;   // dira celije (0,0,0) i (1,0,0) po x
    g.v[g.idxV(0, 1, 0)] = 2.0f;   // celije (0,0,0) i (0,1,0) po y
    g.w[g.idxW(0, 0, 1)] = 4.0f;   // celije (0,0,0) i (0,0,1) po z
    ASSERT_TRUE(VTKExporter::writeVTI(g, dir.file("v.vti")));
    const std::vector<double> v = arrayValues(readTextFile(dir.file("v.vti")), "velocity");
    ASSERT_EQ(v.size(), 3 * g.cellCount());
    auto at = [&](int i, int j, int k, int comp) { return v[3 * g.idxC(i, j, k) + comp]; };

    EXPECT_NEAR(at(0, 0, 0, 0), 0.5, 1e-6);  EXPECT_NEAR(at(0, 0, 0, 1), 1.0, 1e-6);  EXPECT_NEAR(at(0, 0, 0, 2), 2.0, 1e-6);
    EXPECT_NEAR(at(1, 0, 0, 0), 0.5, 1e-6);  EXPECT_NEAR(at(1, 0, 0, 1), 0.0, 1e-6);  EXPECT_NEAR(at(1, 0, 0, 2), 0.0, 1e-6);
    EXPECT_NEAR(at(0, 1, 0, 0), 0.0, 1e-6);  EXPECT_NEAR(at(0, 1, 0, 1), 1.0, 1e-6);  EXPECT_NEAR(at(0, 1, 0, 2), 0.0, 1e-6);
    EXPECT_NEAR(at(0, 0, 1, 0), 0.0, 1e-6);  EXPECT_NEAR(at(0, 0, 1, 1), 0.0, 1e-6);  EXPECT_NEAR(at(0, 0, 1, 2), 2.0, 1e-6);
    EXPECT_NEAR(at(2, 2, 2, 0), 0.0, 1e-6);
}

// Za svaku celiju: srednja vrijednost dvije stranice (nezavisan racun u testu, slucajno polje).
TEST(VTKExport, VelocityMatchesIndependentAveragingForEveryCell) {
    TempDir     dir("vel2");
    const int   n = 8;
    FluidSolver s(makeScenario(ScenarioId::S0, n));
    Grid3D& g = s.grid();
    fillRandomVelocity(g, 21);
    ASSERT_TRUE(VTKExporter::writeVTI(g, dir.file("v.vti")));
    const std::vector<double> v = arrayValues(readTextFile(dir.file("v.vti")), "velocity");
    ASSERT_EQ(v.size(), 3 * g.cellCount());
    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) {
                const std::size_t b = 3 * g.idxC(i, j, k);
                ASSERT_NEAR(v[b + 0], 0.5 * (g.u[g.idxU(i, j, k)] + g.u[g.idxU(i + 1, j, k)]), 1e-5);
                ASSERT_NEAR(v[b + 1], 0.5 * (g.v[g.idxV(i, j, k)] + g.v[g.idxV(i, j + 1, k)]), 1e-5);
                ASSERT_NEAR(v[b + 2], 0.5 * (g.w[g.idxW(i, j, k)] + g.w[g.idxW(i, j, k + 1)]), 1e-5);
            }
}

// Linearno polje u = a*x: usrednjena brzina u centru celije je tacno a * x_centra.
TEST(VTKExport, LinearVelocityGivesExactCellCenterValues) {
    const int   n = 16;
    FluidSolver s(makeScenario(ScenarioId::S0, n));
    Grid3D& g = s.grid();
    fillLinear(g, g.u, Stagger::U, 2.0f, 0.0f, 0.0f);
    fillLinear(g, g.v, Stagger::V, 0.0f, -3.0f, 0.0f);
    fillLinear(g, g.w, Stagger::W, 0.0f, 0.0f, 5.0f);
    std::vector<float> v;
    VTKExporter::cellCenterVelocity(g, v);
    ASSERT_EQ(v.size(), 3 * g.cellCount());
    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) {
                const Vec3 x = g.cellCenter(i, j, k);
                const std::size_t b = 3 * g.idxC(i, j, k);
                ASSERT_NEAR(v[b + 0], 2.0f * x.x, 1e-5f);
                ASSERT_NEAR(v[b + 1], -3.0f * x.y, 1e-5f);
                ASSERT_NEAR(v[b + 2], 5.0f * x.z, 1e-5f);
            }
}

TEST(VTKExport, ZeroVelocityGivesZeroCellVelocity) {
    FluidSolver s(makeScenario(ScenarioId::S1, 8));
    std::vector<float> v;
    VTKExporter::cellCenterVelocity(s.grid(), v);
    ASSERT_EQ(v.size(), 3 * s.grid().cellCount());
    for (float x : v) ASSERT_EQ(x, 0.0f);
}

// Maska prepreke: 1 u cvrstim celijama (S2), nigdje u S1.
TEST(VTKExport, SolidMaskIsWritten) {
    TempDir dir("solid");
    {
        FluidSolver s(makeScenario(ScenarioId::S2, 16));
        ASSERT_TRUE(VTKExporter::writeVTI(s.grid(), dir.file("s2.vti")));
        const std::vector<double> m = arrayValues(readTextFile(dir.file("s2.vti")), "solid");
        const Grid3D& g = s.grid();
        ASSERT_EQ(m.size(), g.cellCount());
        std::size_t ones = 0;
        for (std::size_t i = 0; i < m.size(); ++i) {
            ASSERT_EQ(m[i], static_cast<double>(g.solid[i] ? 1 : 0));
            ones += m[i] == 1.0;
        }
        EXPECT_EQ(ones, g.solidCount());
        EXPECT_GT(ones, 0u);
    }
    {
        FluidSolver s(makeScenario(ScenarioId::S1, 16));
        ASSERT_TRUE(VTKExporter::writeVTI(s.grid(), dir.file("s1.vti")));
        for (double x : arrayValues(readTextFile(dir.file("s1.vti")), "solid")) ASSERT_EQ(x, 0.0);
    }
}

// NaN/Inf se ne upisuju kao tekst "nan"/"inf" (ParaView ih ne cita), nego kao 0.
TEST(VTKExport, NonFiniteValuesAreWrittenAsZero) {
    TempDir     dir("nan");
    FluidSolver s(makeScenario(ScenarioId::S0, 4));
    Grid3D& g = s.grid();
    g.c[5] = std::numeric_limits<float>::quiet_NaN();
    g.c[6] = std::numeric_limits<float>::infinity();
    g.u[g.idxU(1, 1, 1)] = -std::numeric_limits<float>::infinity();
    g.v[3] = std::numeric_limits<float>::quiet_NaN();
    ASSERT_TRUE(VTKExporter::writeVTI(g, dir.file("n.vti")));
    std::string xml = readTextFile(dir.file("n.vti"));
    for (char& ch : xml) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    EXPECT_EQ(xml.find("nan"), std::string::npos);
    EXPECT_EQ(xml.find("inf"), std::string::npos);
    const std::vector<double> c = arrayValues(readTextFile(dir.file("n.vti")), "c");
    ASSERT_EQ(c.size(), g.cellCount());
    EXPECT_EQ(c[5], 0.0);
    EXPECT_EQ(c[6], 0.0);
}

// Nedostajuci folderi se prave sami; postojeci fajl se prepisuje.
TEST(VTKExport, CreatesMissingFoldersAndOverwritesExistingFile) {
    TempDir     dir("mk");
    FluidSolver s(makeScenario(ScenarioId::S0, 4));
    const std::string path = (dir.path / "a" / "b" / "frame.vti").string();
    ASSERT_TRUE(VTKExporter::writeVTI(s.grid(), path));
    ASSERT_TRUE(fs::exists(path));

    s.grid().c[0] = 0.75f;
    ASSERT_TRUE(VTKExporter::writeVTI(s.grid(), path));
    EXPECT_NEAR(arrayValues(readTextFile(path), "c")[0], 0.75, 1e-6);
}

TEST(VTKExport, ReturnsFalseWhenFileCannotBeWritten) {
    TempDir     dir("bad");
    FluidSolver s(makeScenario(ScenarioId::S0, 4));
    EXPECT_FALSE(VTKExporter::writeVTI(s.grid(), ""));                 // prazna putanja
    EXPECT_FALSE(VTKExporter::writeVTI(s.grid(), dir.path.string()));  // putanja je folder
    // folder koji se ne moze napraviti jer je na tom mjestu obican fajl
    const std::string blocker = dir.file("blocker");
    { std::ofstream(blocker) << "x"; }
    EXPECT_FALSE(VTKExporter::writeVTI(s.grid(), (fs::path(blocker) / "sub" / "f.vti").string()));
}

// Naziv slike: fluid_<scenarij>_N<n>_<korak sa 6 cifara>.vti (ParaView grupise u seriju).
TEST(VTKExport, FramePathFormat) {
    const fs::path p(VTKExporter::framePath("output", "S1", 32, 100));
    EXPECT_EQ(p.filename().string(), "fluid_S1_N32_000100.vti");
    EXPECT_EQ(p.parent_path().string(), "output");
    EXPECT_EQ(fs::path(VTKExporter::framePath("x", "S4", 128, 0)).filename().string(), "fluid_S4_N128_000000.vti");
    EXPECT_EQ(fs::path(VTKExporter::framePath("x", "S2", 64, 123456)).filename().string(), "fluid_S2_N64_123456.vti");
}

// Dopunjavanje nulama: abecedni redoslijed fajlova = redoslijed koraka.
TEST(VTKExport, FrameNamesSortInStepOrder) {
    std::vector<std::string> names;
    for (int step : {0, 5, 9, 10, 100, 1000, 20000})
        names.push_back(fs::path(VTKExporter::framePath("d", "S1", 32, step)).filename().string());
    EXPECT_TRUE(std::is_sorted(names.begin(), names.end()));
}

// Stvarna simulacija: S2 poslije 20 koraka, polja su konacna, c u [0,1], brzina nije nula.
TEST(VTKExport, ExportsRealSimulationState) {
    TempDir     dir("real");
    FluidSolver s(makeScenario(ScenarioId::S2, 16));
    for (int i = 0; i < 20; ++i) s.step();
    ASSERT_TRUE(VTKExporter::writeVTI(s.grid(), dir.file("r.vti")));
    const std::string xml = readTextFile(dir.file("r.vti"));
    const std::vector<double> c = arrayValues(xml, "c");
    const std::vector<double> v = arrayValues(xml, "velocity");
    ASSERT_EQ(c.size(), s.grid().cellCount());
    double cmax = 0.0, vmax = 0.0;
    for (double x : c) { ASSERT_GE(x, 0.0); ASSERT_LE(x, 1.0 + 1e-6); cmax = std::max(cmax, x); }
    for (double x : v) { ASSERT_TRUE(std::isfinite(x)); vmax = std::max(vmax, std::abs(x)); }
    EXPECT_GT(cmax, 0.5);   // dim je prisutan
    EXPECT_GT(vmax, 0.0);   // fluid se krece (uzgon)
}

// Izvoz ne mijenja stanje simulacije.
TEST(VTKExport, ExportDoesNotModifyGrid) {
    TempDir     dir("const");
    FluidSolver s(makeScenario(ScenarioId::S2, 12));
    for (int i = 0; i < 5; ++i) s.step();
    const Grid3D g0 = s.grid();
    ASSERT_TRUE(VTKExporter::writeVTI(s.grid(), dir.file("x.vti")));
    EXPECT_EQ(s.grid().u, g0.u);
    EXPECT_EQ(s.grid().c, g0.c);
    EXPECT_EQ(s.grid().solid, g0.solid);
}


// ===========================================================================
// Binarni .vti izvoz (appended raw, opciono zlib) i serija sa .pvd
// ===========================================================================

namespace {
    // Dekodira jedan niz iz binarnog .vti koji pise VTKExporter::write (header_type UInt64).
    // Vraca bajtove niza; prazan vektor ako niz ne postoji.
    std::vector<std::uint8_t> appendedBytes(const std::string& file, const std::string& name) {
        const std::size_t tag = file.find("Name=\"" + name + "\"");
        if (tag == std::string::npos) return {};
        const std::size_t tagEnd = file.find("/>", tag);
        const std::size_t offset = std::stoull(xmlAttr(file.substr(tag, tagEnd - tag), "offset"));
        const std::size_t base = file.find('_', file.find("<AppendedData")) + 1;
        const bool zlib = file.find("compressor=\"vtkZLibDataCompressor\"") != std::string::npos;
        const char* p = file.data() + base + offset;
        auto u64 = [&](std::size_t i) { std::uint64_t v; std::memcpy(&v, p + 8 * i, 8); return v; };
        std::vector<std::uint8_t> out;
        if (!zlib) {
            const std::uint64_t n = u64(0);
            out.assign(p + 8, p + 8 + n);
            return out;
        }
#if FLUID_HAVE_ZLIB
        const std::uint64_t nb = u64(0), bs = u64(1), last = u64(2);
        const char* data = p + 8 * (3 + nb);
        for (std::uint64_t b = 0; b < nb; ++b) {
            const std::uint64_t want = (b + 1 == nb && last != 0) ? last : bs;
            std::vector<std::uint8_t> blk(static_cast<std::size_t>(want));
            uLongf len = static_cast<uLongf>(want);
            EXPECT_EQ(uncompress(blk.data(), &len, reinterpret_cast<const Bytef*>(data), static_cast<uLong>(u64(3 + b))), Z_OK);
            EXPECT_EQ(len, want);
            out.insert(out.end(), blk.begin(), blk.end());
            data += u64(3 + b);
        }
#endif
        return out;
    }

    template <class T>
    std::vector<T> asVector(const std::vector<std::uint8_t>& bytes) {
        std::vector<T> v(bytes.size() / sizeof(T));
        if (!v.empty()) std::memcpy(v.data(), bytes.data(), v.size() * sizeof(T));
        return v;
    }

    void advance(FluidSolver& s, int steps) {
        for (int i = 0; i < steps; ++i) s.step();
    }

    void expectExactRoundTrip(const Grid3D& g, const std::string& file) {
        std::vector<float> vel;
        VTKExporter::cellCenterVelocity(g, vel);
        EXPECT_EQ(asVector<float>(appendedBytes(file, "c")), g.c);   // bit-tacno, bez zaokruzivanja
        EXPECT_EQ(asVector<float>(appendedBytes(file, "velocity")), vel);
        EXPECT_EQ(appendedBytes(file, "solid"), g.solid);
    }
}  // namespace

TEST(VTKBinary, RawRoundTripIsBitExact) {
    TempDir     dir("raw");
    FluidSolver s(makeScenario(ScenarioId::S2, 16));
    advance(s, 5);
    VTKExporter     e;
    VtiWriteOptions o;
    o.encoding = VtkEncoding::Raw;
    ASSERT_TRUE(e.write(s.grid(), dir.file("r.vti"), o));
    const std::string f = readTextFile(dir.file("r.vti"));
    EXPECT_EQ(e.lastFileBytes(), f.size());
    EXPECT_EQ(xmlAttr(f, "WholeExtent"), "0 16 0 16 0 16");
    EXPECT_EQ(f.find("compressor"), std::string::npos);
    expectExactRoundTrip(s.grid(), f);
}

#if FLUID_HAVE_ZLIB
// N = 24: nizovi nisu visekratnik bloka (32 KiB); N = 32: c je tacno 4 puna bloka (zadnji blok = 0).
TEST(VTKBinary, ZlibRoundTripIsBitExactIncludingFullLastBlock) {
    for (int n : {24, 32}) {
        TempDir     dir("zlib" + std::to_string(n));
        FluidSolver s(makeScenario(ScenarioId::S2, n));
        advance(s, 3);
        VTKExporter     e;
        VtiWriteOptions o;
        o.encoding = VtkEncoding::Zlib;
        ASSERT_TRUE(e.write(s.grid(), dir.file("z.vti"), o));
        const std::string f = readTextFile(dir.file("z.vti"));
        EXPECT_EQ(e.lastFileBytes(), f.size());
        EXPECT_NE(f.find("compressor=\"vtkZLibDataCompressor\""), std::string::npos);
        expectExactRoundTrip(s.grid(), f);

        VTKExporter raw;
        o.encoding = VtkEncoding::Raw;
        ASSERT_TRUE(raw.write(s.grid(), dir.file("r.vti"), o));
        EXPECT_LT(e.lastFileBytes(), raw.lastFileBytes());   // kompresija smanjuje fajl
    }
}
#endif

TEST(VTKBinary, OnlySelectedFieldsAreWritten) {
    TempDir     dir("fields");
    FluidSolver s(makeScenario(ScenarioId::S2, 8));
    advance(s, 2);
    VTKExporter     e;
    VtiWriteOptions o;
    ASSERT_TRUE(ExportFields::parse("c,solid", o.fields));
    for (VtkEncoding enc : {VtkEncoding::Raw, VtkEncoding::Ascii}) {
        o.encoding = enc;
        ASSERT_TRUE(e.write(s.grid(), dir.file("f.vti"), o));
        const std::string f = readTextFile(dir.file("f.vti"));
        EXPECT_NE(f.find("Name=\"c\""), std::string::npos);
        EXPECT_NE(f.find("Name=\"solid\""), std::string::npos);
        EXPECT_EQ(f.find("Name=\"velocity\""), std::string::npos);
        EXPECT_EQ(f.find("Vectors="), std::string::npos);
    }
}

TEST(VTKBinary, ExportFieldsParse) {
    ExportFields f;
    EXPECT_TRUE(ExportFields::parse("velocity", f));
    EXPECT_FALSE(f.c);
    EXPECT_TRUE(f.velocity);
    EXPECT_FALSE(f.solid);
    EXPECT_EQ(f.str(), "velocity");
    EXPECT_TRUE(ExportFields::parse("solid,c", f));
    EXPECT_EQ(f.str(), "c,solid");
    EXPECT_TRUE(ExportFields::parse("all", f));
    EXPECT_EQ(f.str(), "c,velocity,solid");
    EXPECT_FALSE(ExportFields::parse("c,pressure", f));
    EXPECT_FALSE(ExportFields::parse("", f));
    EXPECT_EQ(f.str(), "c,velocity,solid");   // neuspjesno parsiranje ne mijenja izlaz
}

TEST(VTKBinary, NonFiniteValuesAreWrittenAsZeroAndGridIsUnchanged) {
    TempDir     dir("nanbin");
    FluidSolver s(makeScenario(ScenarioId::S0, 4));
    Grid3D& g = s.grid();
    g.c[5] = std::numeric_limits<float>::quiet_NaN();
    g.c[6] = std::numeric_limits<float>::infinity();
    g.u[g.idxU(1, 1, 1)] = -std::numeric_limits<float>::infinity();
    const std::vector<float> u0 = g.u;
    VTKExporter     e;
    VtiWriteOptions o;
    o.encoding = VtkEncoding::Raw;
    ASSERT_TRUE(e.write(g, dir.file("n.vti"), o));
    const std::string f = readTextFile(dir.file("n.vti"));
    const std::vector<float> c = asVector<float>(appendedBytes(f, "c"));
    ASSERT_EQ(c.size(), g.cellCount());
    EXPECT_EQ(c[5], 0.0f);
    EXPECT_EQ(c[6], 0.0f);
    for (float x : asVector<float>(appendedBytes(f, "velocity"))) ASSERT_TRUE(std::isfinite(x));
    EXPECT_TRUE(std::isnan(g.c[5]));   // izvoz ne dira mrezu
    EXPECT_TRUE(std::isinf(g.u[g.idxU(1, 1, 1)]));
    EXPECT_EQ(g.u.size(), u0.size());
}

TEST(VTKBinary, WriteFailsForBadPathOrNoFields) {
    TempDir         dir("badbin");
    FluidSolver     s(makeScenario(ScenarioId::S0, 4));
    VTKExporter     e;
    VtiWriteOptions o;
    EXPECT_FALSE(e.write(s.grid(), "", o));
    EXPECT_FALSE(e.write(s.grid(), dir.path.string(), o));   // putanja je folder
    o.fields.c = o.fields.velocity = o.fields.solid = false;
    EXPECT_FALSE(e.write(s.grid(), dir.file("x.vti"), o));
}

// Serija: folder se pravi jednom, .pvd navodi sve frameove sa fizickim vremenom, bajtovi se poklapaju.
TEST(VTKSeries, WritesFramesAndPvdCollection) {
    TempDir     dir("series");
    FluidSolver s(makeScenario(ScenarioId::S1, 8));
    const std::string out = (dir.path / "a" / "b").string();
    {
        VtiSeriesWriter w(out, "S1", 8, VtiWriteOptions{});
        ASSERT_TRUE(w.open());
        for (int step : {0, 10, 20, 25}) {
            while (s.stepCount() < step) s.step();
            ASSERT_TRUE(w.writeFrame(s.grid(), step, step * 0.005));
        }
        ASSERT_TRUE(w.finish());
        EXPECT_EQ(w.frames(), 4);
        EXPECT_EQ(w.lastStep(), 25);
        EXPECT_EQ(fs::path(w.firstPath()).filename().string(), "fluid_S1_N8_000000.vti");
        EXPECT_EQ(fs::path(w.lastPath()).filename().string(), "fluid_S1_N8_000025.vti");

        std::uintmax_t onDisk = 0;
        for (const auto& entry : fs::directory_iterator(out)) onDisk += entry.file_size();
        EXPECT_EQ(w.bytes(), onDisk);
        EXPECT_GT(w.seconds(), 0.0);
    }
    const std::string pvd = readTextFile((fs::path(out) / "fluid_S1_N8.pvd").string());
    EXPECT_NE(pvd.find("type=\"Collection\""), std::string::npos);
    EXPECT_EQ(countOf(pvd, "<DataSet "), 4u);
    EXPECT_NE(pvd.find("timestep=\"0.05\" group=\"\" part=\"0\" file=\"fluid_S1_N8_000010.vti\""), std::string::npos);
    EXPECT_NE(pvd.find("timestep=\"0.125\" group=\"\" part=\"0\" file=\"fluid_S1_N8_000025.vti\""), std::string::npos);
}

// Destruktor upisuje .pvd i kad finish() nije pozvan (npr. rani izlaz zbog greske).
TEST(VTKSeries, DestructorWritesPvd) {
    TempDir     dir("series2");
    FluidSolver s(makeScenario(ScenarioId::S0, 4));
    {
        VtiSeriesWriter w(dir.path.string(), "S0", 4, VtiWriteOptions{});
        ASSERT_TRUE(w.writeFrame(s.grid(), 0, 0.0));
    }
    EXPECT_TRUE(fs::exists(dir.path / "fluid_S0_N4.pvd"));
}
