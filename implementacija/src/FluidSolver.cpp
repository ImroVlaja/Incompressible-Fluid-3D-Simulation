// Jezgro solvera: konstrukcija, korak (redoslijed faza iz tabele 5), maska prepreke, dijagnostika.
// Faze su u Source.cpp, Advection.cpp, Forces.cpp i Pressure.cpp.
#include "FluidSolver.h"

#include <algorithm>
#include <cmath>
#include <limits>

#include "MeshVoxelizer.h"
#include "Parallel.h"

FluidSolver::FluidSolver(const SimConfig& cfg) : cfg_(cfg), grid_(cfg.n) {
    if (cfg_.hasMesh) mesh_ = buildPlacedMesh(cfg_.mesh);   // baca izuzetak ako mreza nije valjana
    div_.assign(grid_.cellCount(), 0.0f);
    pNew_.assign(grid_.cellCount(), 0.0f);
    u2_.assign(grid_.uCount(), 0.0f);
    v2_.assign(grid_.vCount(), 0.0f);
    w2_.assign(grid_.wCount(), 0.0f);
    c2_.assign(grid_.cellCount(), 0.0f);
    theta2_.assign(grid_.cellCount(), 0.0f);
    reset();
}

void FluidSolver::reset() {
    grid_.clearFields();
    std::fill(div_.begin(), div_.end(), 0.0f);
    std::fill(pNew_.begin(), pNew_.end(), 0.0f);
    buildObstacleMask();
    buildSourceCells();
    steps_ = 0;
    lastDiag_ = Diagnostics{};
    diagCount_ = 0;
    peakCfl_ = 0.0;
    times_ = PhaseTimes{};
    lastPressureIters_ = 0;
    lastRelResidual_ = 0.0;
}

void FluidSolver::step() {
    timed(Phase::Source, [&] { applySource(); });
    timed(Phase::Advection, [&] { advect(); });
    timed(Phase::Forces, [&] { applyForces(); });
    timed(Phase::Boundaries, [&] { applyBoundaries(); });
    timed(Phase::Divergence, [&] { computeDivergence(); });
    timed(Phase::Pressure, [&] {
        if (cfg_.pressureToTolerance)
            solvePressureToTolerance(cfg_.tolerance, cfg_.maxPressureIters);
        else
            solvePressure();
        });
    timed(Phase::Projection, [&] { projectVelocity(); });
    ++steps_;
    if (cfg_.diagnosticsEvery > 0 && steps_ % cfg_.diagnosticsEvery == 0) {
        timed(Phase::Diagnostics, [&] {
            lastDiag_ = computeDiagnostics();
            ++diagCount_;
            peakCfl_ = std::max(peakCfl_, lastDiag_.cfl);
            });
    }
}

// Spec. 2.9: celija je cvrsta ako joj je centar unutar kugle.
// Faktor 1 / sum(a) za Jacobijevu iteraciju sa djelimicnim stranicama; 0 za cvrste celije i fluidne celije
// bez ijedne otvorene stranice (nemaju jednacinu pritiska).
void FluidSolver::buildInvDiag() {
    const Grid3D& g = grid_;
    const int     n = g.n();
    invDiag_.assign(g.cellCount(), 0.0f);
    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) {
                const std::size_t idx = g.idxC(i, j, k);
                if (g.solid[idx]) continue;
                const float sum = g.au[g.idxU(i, j, k)] + g.au[g.idxU(i + 1, j, k)] + g.av[g.idxV(i, j, k)] +
                    g.av[g.idxV(i, j + 1, k)] + g.aw[g.idxW(i, j, k)] + g.aw[g.idxW(i, j, k + 1)];
                invDiag_[idx] = sum > 0.0f ? 1.0f / sum : 0.0f;
            }
}

void FluidSolver::buildObstacleMask() {
    // Mreza se pretvara u masku/udjele samo jednom: clearFields() ih ne dira, pa reset() (npr. poslije
    // zagrijavanja) ne mora ponovo uzorkovati povrs.
    // Udjeli stranica postoje uvijek (jedna putanja za pritisak): mreza u nacinu Fraction ih racuna sama,
    // a za kuglu i mrezu u nacinu Voxel izvode se iz maske celija (0 ili 1).
    if (cfg_.hasMesh) {
        if (!maskBuilt_) {
            meshStats_ = voxelizeMesh(mesh_, grid_, cfg_.mesh);
            if (!grid_.hasFractions()) grid_.fractionsFromMask();
            maskBuilt_ = true;
            buildInvDiag();
        }
        return;
    }
    std::fill(grid_.solid.begin(), grid_.solid.end(), std::uint8_t{ 0 });
    if (cfg_.hasObstacle) {
        const int    n = grid_.n();
        const double h = 1.0 / n;
        for (int k = 0; k < n; ++k)
            for (int j = 0; j < n; ++j)
                for (int i = 0; i < n; ++i)
                    if (cfg_.obstacle.contains((i + 0.5) * h, (j + 0.5) * h, (k + 0.5) * h))
                        grid_.setSolid(i, j, k, true);
    }
    grid_.fractionsFromMask();
    buildInvDiag();
}

const char* phaseName(Phase p) {
    switch (p) {
    case Phase::Source:      return "Izvor";
    case Phase::Advection:   return "Advekcija";
    case Phase::Forces:      return "Sile";
    case Phase::Boundaries:  return "Granice";
    case Phase::Divergence:  return "Divergencija";
    case Phase::Pressure:    return "Pritisak";
    case Phase::Projection:  return "Projekcija";
    case Phase::Diagnostics: return "Dijagnostika";
    case Phase::Count:       break;
    }
    return "?";
}

Diagnostics FluidSolver::computeDiagnostics() {
    const Grid3D& g = grid_;
    Diagnostics   d;
    d.step = steps_;

    // OpenMP: maksimum, minimum i broj NaN/Inf ne zavise od redoslijeda obrade, pa su reduction(max/min/+)
    // deterministicki (isti rezultat za bilo koji broj niti). Sabiranje dima nije, pa ono ide preko sumSlices.
    long long invalid = 0;
    double    maxSpeed = 0.0;
    for (const std::vector<float>* f : { &g.u, &g.v, &g.w }) {
        const float*         x = f->data();
        const std::ptrdiff_t cnt = static_cast<std::ptrdiff_t>(f->size());
#pragma omp parallel for schedule(static) reduction(max : maxSpeed) reduction(+ : invalid) if(omp_)
        for (std::ptrdiff_t i = 0; i < cnt; ++i) {
            if (!std::isfinite(x[i])) { ++invalid; continue; }
            const double a = std::fabs(static_cast<double>(x[i]));
            if (a > maxSpeed) maxSpeed = a;
        }
    }
    for (const std::vector<float>* f : { &g.p, &g.theta }) {
        const float*         x = f->data();
        const std::ptrdiff_t cnt = static_cast<std::ptrdiff_t>(f->size());
#pragma omp parallel for schedule(static) reduction(+ : invalid) if(omp_)
        for (std::ptrdiff_t i = 0; i < cnt; ++i)
            if (!std::isfinite(x[i])) ++invalid;
    }

    // Min i max dima samo po konacnim vrijednostima; ako ih nema, ostaju 0 (kao ranije).
    double    cMin = std::numeric_limits<double>::infinity(), cMax = -std::numeric_limits<double>::infinity();
    long long finite = 0;
    {
        const float*         x = g.c.data();
        const std::ptrdiff_t cnt = static_cast<std::ptrdiff_t>(g.c.size());
#pragma omp parallel for schedule(static) reduction(min : cMin) reduction(max : cMax) reduction(+ : invalid, finite) if(omp_)
        for (std::ptrdiff_t i = 0; i < cnt; ++i) {
            if (!std::isfinite(x[i])) { ++invalid; continue; }
            const double c = static_cast<double>(x[i]);
            ++finite;
            cMin = std::min(cMin, c);
            cMax = std::max(cMax, c);
        }
    }
    if (finite == 0) cMin = cMax = 0.0;
    // Suma po k-slojevima (sumSlices), da ne zavisi od broja niti.
    const std::size_t slice = static_cast<std::size_t>(g.n()) * g.n();
    const double sum = sumSlices(g.n(), omp_, [&](int k) {
        double s = 0.0;
        for (std::size_t idx = slice * k; idx < slice * (k + 1); ++idx)
            if (std::isfinite(g.c[idx])) s += g.c[idx];
        return s;
    });

    const double h = static_cast<double>(g.h());
    d.maxSpeed = maxSpeed;
    d.cfl = maxSpeed * static_cast<double>(cfg_.dt) / h;
    d.cflAboveLimit = d.cfl > Diagnostics::kMaxCfl;
    d.smokeTotal = sum * h * h * h;
    d.smokeMin = cMin;
    d.smokeMax = cMax;
    d.smokeInRange = cMin >= -Diagnostics::kRangeTol && cMax <= 1.0 + Diagnostics::kRangeTol;
    d.invalidCount = static_cast<std::size_t>(invalid);

    computeDivergence();
    d.maxDivergence = maxAbsDivergence();
    return d;
}
