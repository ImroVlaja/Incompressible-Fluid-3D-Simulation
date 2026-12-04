// Jezgro solvera: konstrukcija, korak (redoslijed faza iz tabele 5), maska prepreke, dijagnostika.
// Faze su u Source.cpp, Advection.cpp, Forces.cpp i Pressure.cpp.
#include "FluidSolver.h"

#include <algorithm>
#include <cmath>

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

    std::size_t invalid = 0;

    double maxSpeed = 0.0;
    auto scanVelocity = [&](const std::vector<float>& f) {
        for (float x : f) {
            if (!std::isfinite(x)) { ++invalid; continue; }
            const double a = std::fabs(static_cast<double>(x));
            if (a > maxSpeed) maxSpeed = a;
        }
        };
    scanVelocity(g.u);
    scanVelocity(g.v);
    scanVelocity(g.w);

    auto countInvalid = [&](const std::vector<float>& f) {
        for (float x : f)
            if (!std::isfinite(x)) ++invalid;
        };
    countInvalid(g.p);
    countInvalid(g.theta);

    double cMin = 0.0, cMax = 0.0;
    bool   first = true;
    for (float x : g.c) {
        if (!std::isfinite(x)) { ++invalid; continue; }
        const double c = static_cast<double>(x);
        if (first) { cMin = cMax = c; first = false; }
        else { cMin = std::min(cMin, c); cMax = std::max(cMax, c); }
    }
    // Suma po k-slojevima (sumSlices), da ne zavisi od broja niti. Min, max i broj NaN-ova ne zavise od
    // redoslijeda, pa ih osoba A moze paralelizovati sa djelimicnim rezultatima po sloju.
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
    d.invalidCount = invalid;

    computeDivergence();
    d.maxDivergence = maxAbsDivergence();
    return d;
}
