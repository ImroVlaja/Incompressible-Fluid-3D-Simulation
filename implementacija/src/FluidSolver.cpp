#include "FluidSolver.h"

#include <algorithm>
#include <cmath>

FluidSolver::FluidSolver(const SimConfig& cfg) : cfg_(cfg), grid_(cfg.n) {
    div_.assign(grid_.cellCount(), 0.0f);
    reset();
}

void FluidSolver::reset() {
    grid_.clearFields();
    std::fill(div_.begin(), div_.end(), 0.0f);
    buildObstacleMask();
    buildSourceCells();
    steps_ = 0;
}

void FluidSolver::step() {
    applySource();     // 0 Izvor
    // 1 Advekcija - Faza 5 razvoja
    // 2 Sile   - Faza 6 razvoja
    applyBoundaries();   // 3 Granice
    computeDivergence(); // 4 Divergencija
    // 5 Pritisak  - Faza 4 razvoja
    // 6 Projekcija - Faza 4 razvoja (+ ponovo granice)
    // 7 Dijagnostika - Faza 7 razvoja
    ++steps_;
}


// Pocetni uslovi
// ---------------------------------------------------------------------------

// Celija je cvrsta ako joj je centar unutar kugle prepreke
void FluidSolver::buildObstacleMask() {
    std::fill(grid_.solid.begin(), grid_.solid.end(), std::uint8_t{0});
    if (!cfg_.hasObstacle) return;

    const int    n = grid_.n();
    const double h = 1.0 / n;
    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i)
                if (cfg_.obstacle.contains((i + 0.5) * h, (j + 0.5) * h, (k + 0.5) * h))
                    grid_.setSolid(i, j, k, true);
}

// Celije izvora se odrede jednom
void FluidSolver::buildSourceCells() {
    sourceCells_.clear();
    if (!cfg_.hasSource) return;

    const int    n = grid_.n();
    const double h = 1.0 / n;
    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i)
                if (grid_.isFluid(i, j, k) &&
                    cfg_.source.contains((i + 0.5) * h, (j + 0.5) * h, (k + 0.5) * h))
                    sourceCells_.push_back(grid_.idxC(i, j, k));
}

// Faza 0 - Izvor
// -------------------------------------------------------------
void FluidSolver::applySource() {
    for (std::size_t idx : sourceCells_) {
        grid_.c[idx] = 1.0f;
        if (cfg_.useTemperature) grid_.theta[idx] = 1.0f;
    }
}


// Faza 3 - granice 
// Stranica ima brzinu = 0 ako je bar jedna od dvije celije koje razdvaja cvrsta
// ---------------------------------------------------------------------------
void FluidSolver::applyBoundaries() {
    Grid3D&   g = grid_;
    const int n = g.n();

    // u: stranica (i,j,k) izmedju celija (i-1,j,k) i (i,j,k)
    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i <= n; ++i)
                if (g.isSolid(i - 1, j, k) || g.isSolid(i, j, k)) g.u[g.idxU(i, j, k)] = 0.0f;

    // v: stranica (i,j,k) izmedju celija (i,j-1,k) i (i,j,k)
    for (int k = 0; k < n; ++k)
        for (int j = 0; j <= n; ++j)
            for (int i = 0; i < n; ++i)
                if (g.isSolid(i, j - 1, k) || g.isSolid(i, j, k)) g.v[g.idxV(i, j, k)] = 0.0f;

    // w: stranica (i,j,k) izmedju celija (i,j,k-1) i (i,j,k)
    for (int k = 0; k <= n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i)
                if (g.isSolid(i, j, k - 1) || g.isSolid(i, j, k)) g.w[g.idxW(i, j, k)] = 0.0f;
}


// Faza 4 - Divergencija, formula (7):
//   d = [(u_{i+1} - u_i) + (v_{j+1} - v_j) + (w_{k+1} - w_k)] / h
// ---------------------------------------------------------------------------
void FluidSolver::computeDivergence() {
    const Grid3D& g    = grid_;
    const int     n    = g.n();
    const float   invH = 1.0f / g.h();

    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) {
                const std::size_t idx = g.idxC(i, j, k);
                if (g.solid[idx]) {
                    div_[idx] = 0.0f;
                    continue;
                }
                const float du = g.u[g.idxU(i + 1, j, k)] - g.u[g.idxU(i, j, k)];
                const float dv = g.v[g.idxV(i, j + 1, k)] - g.v[g.idxV(i, j, k)];
                const float dw = g.w[g.idxW(i, j, k + 1)] - g.w[g.idxW(i, j, k)];
                div_[idx] = (du + dv + dw) * invH;
            }
}

double FluidSolver::maxAbsDivergence() const {
    double m = 0.0;
    for (std::size_t idx = 0; idx < div_.size(); ++idx)
        if (!grid_.solid[idx]) m = std::max(m, std::abs(static_cast<double>(div_[idx])));
    return m;
}
