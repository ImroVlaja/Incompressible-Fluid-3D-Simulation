#include "FluidSolver.h"

#include <algorithm>
#include <cmath>

FluidSolver::FluidSolver(const SimConfig& cfg) : cfg_(cfg), grid_(cfg.n) {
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
    // Svaka faza se mjeri posebno (E2: profil po fazama).
    timed(Phase::Source, [&] { applySource(); });       // 0 Izvor
    timed(Phase::Advection, [&] { advect(); });            // 1 Advekcija
    timed(Phase::Forces, [&] { applyForces(); });       // 2 Sile
    timed(Phase::Boundaries, [&] { applyBoundaries(); });   // 3 Granice
    timed(Phase::Divergence, [&] { computeDivergence(); }); // 4 Divergencija
    timed(Phase::Pressure, [&] {                            // 5 Pritisak
        if (cfg_.pressureToTolerance)
            solvePressureToTolerance(cfg_.tolerance, cfg_.maxPressureIters);
        else
            solvePressure();
        });
    timed(Phase::Projection, [&] { projectVelocity(); });   // 6 Projekcija (+ ponovo granice)
    ++steps_;
    if (cfg_.diagnosticsEvery > 0 && steps_ % cfg_.diagnosticsEvery == 0) {
        timed(Phase::Diagnostics, [&] {                     // 7 Dijagnostika (povremeno)
            lastDiag_ = computeDiagnostics();
            ++diagCount_;
            peakCfl_ = std::max(peakCfl_, lastDiag_.cfl);
            });
    }
}


// Pocetni uslovi
// ---------------------------------------------------------------------------

// Celija je cvrsta ako joj je centar unutar kugle prepreke
void FluidSolver::buildObstacleMask() {
    std::fill(grid_.solid.begin(), grid_.solid.end(), std::uint8_t{ 0 });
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
    Grid3D& g = grid_;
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
    const Grid3D& g = grid_;
    const int     n = g.n();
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


// Faza 5 - Pritisak, Jacobi, formula (8):
//   p_novo = [ sum p_susjed - (rho h^2 / dt) d ] / n
// suma ide po fluidnim susjedima, n je njihov broj (zid/prepreka nisu susjedi).
// ---------------------------------------------------------------------------
void FluidSolver::jacobiIteration() {
    const Grid3D& g = grid_;
    const int     n = g.n();
    const float   h = g.h();
    const float   coef = cfg_.rho * h * h / cfg_.dt;
    const std::vector<float>& pOld = g.p;

    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) {
                const std::size_t idx = g.idxC(i, j, k);
                if (g.solid[idx]) {
                    pNew_[idx] = 0.0f;
                    continue;
                }
                float sum = 0.0f;
                int   cnt = 0;
                if (g.isFluid(i - 1, j, k)) { sum += pOld[g.idxC(i - 1, j, k)]; ++cnt; }
                if (g.isFluid(i + 1, j, k)) { sum += pOld[g.idxC(i + 1, j, k)]; ++cnt; }
                if (g.isFluid(i, j - 1, k)) { sum += pOld[g.idxC(i, j - 1, k)]; ++cnt; }
                if (g.isFluid(i, j + 1, k)) { sum += pOld[g.idxC(i, j + 1, k)]; ++cnt; }
                if (g.isFluid(i, j, k - 1)) { sum += pOld[g.idxC(i, j, k - 1)]; ++cnt; }
                if (g.isFluid(i, j, k + 1)) { sum += pOld[g.idxC(i, j, k + 1)]; ++cnt; }
                // fluidna celija potpuno okruzena cvrstim: nema jednacine, p = 0
                pNew_[idx] = cnt > 0 ? (sum - coef * div_[idx]) / static_cast<float>(cnt) : 0.0f;
            }
    grid_.p.swap(pNew_);  // zamjena uloga bafera, bez kopiranja
}

// Srednja vrijednost se racuna u double (spec. 5.2, redukcije).
void FluidSolver::subtractMeanPressure() {
    double sum = 0.0;
    std::size_t cnt = 0;
    for (std::size_t idx = 0; idx < grid_.p.size(); ++idx)
        if (!grid_.solid[idx]) { sum += grid_.p[idx]; ++cnt; }
    if (cnt == 0) return;
    const float mean = static_cast<float>(sum / static_cast<double>(cnt));
    for (std::size_t idx = 0; idx < grid_.p.size(); ++idx)
        if (!grid_.solid[idx]) grid_.p[idx] -= mean;
}

// Fiksni broj iteracija K (isti posao u svim implementacijama).
// Pocetna vrijednost je pritisak iz proslog koraka (grid_.p se ne brise).
void FluidSolver::solvePressure() {
    for (int m = 0; m < cfg_.jacobiIters; ++m) jacobiIteration();
    subtractMeanPressure();
    lastPressureIters_ = cfg_.jacobiIters;
}

// Rad do tolerance: relativni rezidual = rezidual / pocetni rezidual.
int FluidSolver::solvePressureToTolerance(float tol, int maxIters) {
    const double r0 = pressureResidual();
    int    m = 0;
    double rel = 0.0;
    if (r0 > 0.0) {
        rel = 1.0;
        while (m < maxIters && rel > static_cast<double>(tol)) {
            jacobiIteration();
            ++m;
            rel = pressureResidual() / r0;
        }
    }
    subtractMeanPressure();
    lastPressureIters_ = m;
    lastRelResidual_ = rel;
    return m;
}

double FluidSolver::pressureResidual() const {
    const Grid3D& g = grid_;
    const int     n = g.n();
    const double  h = g.h();
    const double  rhsScale = static_cast<double>(cfg_.rho) / static_cast<double>(cfg_.dt);

    double acc = 0.0;
    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) {
                const std::size_t idx = g.idxC(i, j, k);
                if (g.solid[idx]) continue;
                double sum = 0.0;
                int    cnt = 0;
                if (g.isFluid(i - 1, j, k)) { sum += g.p[g.idxC(i - 1, j, k)]; ++cnt; }
                if (g.isFluid(i + 1, j, k)) { sum += g.p[g.idxC(i + 1, j, k)]; ++cnt; }
                if (g.isFluid(i, j - 1, k)) { sum += g.p[g.idxC(i, j - 1, k)]; ++cnt; }
                if (g.isFluid(i, j + 1, k)) { sum += g.p[g.idxC(i, j + 1, k)]; ++cnt; }
                if (g.isFluid(i, j, k - 1)) { sum += g.p[g.idxC(i, j, k - 1)]; ++cnt; }
                if (g.isFluid(i, j, k + 1)) { sum += g.p[g.idxC(i, j, k + 1)]; ++cnt; }
                const double lap = (sum - cnt * static_cast<double>(g.p[idx])) / (h * h);
                const double r = rhsScale * static_cast<double>(div_[idx]) - lap;
                acc += r * r;
            }
    return std::sqrt(acc);
}


// Faza 6 - Projekcija, formula (5):
//   u_nova = u - (dt/rho) * (p_i - p_{i-1}) / h
// Samo za stranice izmedju dvije fluidne celije; ostale ostaju 0 (granice).
// ---------------------------------------------------------------------------
void FluidSolver::projectVelocity() {
    Grid3D& g = grid_;
    const int   n = g.n();
    const float s = cfg_.dt / (cfg_.rho * g.h());

    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 1; i < n; ++i)
                if (g.isFluid(i - 1, j, k) && g.isFluid(i, j, k))
                    g.u[g.idxU(i, j, k)] -= s * (g.p[g.idxC(i, j, k)] - g.p[g.idxC(i - 1, j, k)]);

    for (int k = 0; k < n; ++k)
        for (int j = 1; j < n; ++j)
            for (int i = 0; i < n; ++i)
                if (g.isFluid(i, j - 1, k) && g.isFluid(i, j, k))
                    g.v[g.idxV(i, j, k)] -= s * (g.p[g.idxC(i, j, k)] - g.p[g.idxC(i, j - 1, k)]);

    for (int k = 1; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i)
                if (g.isFluid(i, j, k - 1) && g.isFluid(i, j, k))
                    g.w[g.idxW(i, j, k)] -= s * (g.p[g.idxC(i, j, k)] - g.p[g.idxC(i, j, k - 1)]);

    applyBoundaries();
}


// Faza 1 - Advekcija
// ---------------------------------------------------------------------------
// Trilinearna interpolacija. Ako su lo/hi zadani, vraca se i min/max od 8 susjednih uzoraka
// (limiter za MacCormack/BFECC). Aritmetika interpolacije je ista kao u staroj verziji,
// pa je semi-Lagrange rezultat bit-tacno isti.
namespace {
    float sampleField(const std::vector<float>& f, int n, float h, Stagger where, Vec3 x,
        float* lo = nullptr, float* hi = nullptr) {
        // dimenzije polja i ofset prvog uzorka (u jedinicama h): celije su na (i + 0.5) h,
        // u-stranice na i h po x, v po y, w po z - isto kao uPos/vPos/wPos u Grid3D.
        int   nx = n, ny = n, nz = n;
        float ox = 0.5f, oy = 0.5f, oz = 0.5f;
        switch (where) {
        case Stagger::U: nx = n + 1; ox = 0.0f; break;
        case Stagger::V: ny = n + 1; oy = 0.0f; break;
        case Stagger::W: nz = n + 1; oz = 0.0f; break;
        case Stagger::Cell: break;
        }

        // 1) tacka ostaje unutar kutije (zid ne propusta dim ni temperaturu)
        x.x = std::min(std::max(x.x, 0.0f), 1.0f);
        x.y = std::min(std::max(x.y, 0.0f), 1.0f);
        x.z = std::min(std::max(x.z, 0.0f), 1.0f);

        // 2) koordinate u mrezi uzoraka, ogranicene na [0, dim-1] da 8 susjeda uvijek postoji
        const float gx = std::min(std::max(x.x / h - ox, 0.0f), static_cast<float>(nx - 1));
        const float gy = std::min(std::max(x.y / h - oy, 0.0f), static_cast<float>(ny - 1));
        const float gz = std::min(std::max(x.z / h - oz, 0.0f), static_cast<float>(nz - 1));

        const int i0 = std::min(static_cast<int>(gx), std::max(nx - 2, 0));
        const int j0 = std::min(static_cast<int>(gy), std::max(ny - 2, 0));
        const int k0 = std::min(static_cast<int>(gz), std::max(nz - 2, 0));
        const int i1 = std::min(i0 + 1, nx - 1);
        const int j1 = std::min(j0 + 1, ny - 1);
        const int k1 = std::min(k0 + 1, nz - 1);
        const float tx = gx - static_cast<float>(i0);
        const float ty = gy - static_cast<float>(j0);
        const float tz = gz - static_cast<float>(k0);

        // raspored u memoriji: i najbrze, pa j, pa k (isto kao idxC/idxU/idxV/idxW)
        auto at = [&](int i, int j, int k) {
            return f[static_cast<std::size_t>(i) + static_cast<std::size_t>(nx) *
                (static_cast<std::size_t>(j) + static_cast<std::size_t>(ny) * k)];
            };
        // a + t (b - a): za a == b daje tacno a (konstantno polje ostaje konstantno)
        auto lerp = [](float a, float b, float t) { return a + t * (b - a); };

        const float a000 = at(i0, j0, k0), a100 = at(i1, j0, k0);
        const float a010 = at(i0, j1, k0), a110 = at(i1, j1, k0);
        const float a001 = at(i0, j0, k1), a101 = at(i1, j0, k1);
        const float a011 = at(i0, j1, k1), a111 = at(i1, j1, k1);

        if (lo && hi) {
            *lo = std::min(std::min(std::min(a000, a100), std::min(a010, a110)),
                std::min(std::min(a001, a101), std::min(a011, a111)));
            *hi = std::max(std::max(std::max(a000, a100), std::max(a010, a110)),
                std::max(std::max(a001, a101), std::max(a011, a111)));
        }

        const float c00 = lerp(a000, a100, tx);
        const float c10 = lerp(a010, a110, tx);
        const float c01 = lerp(a001, a101, tx);
        const float c11 = lerp(a011, a111, tx);
        return lerp(lerp(c00, c10, ty), lerp(c01, c11, ty), tz);
    }
}  // namespace

float FluidSolver::interpolate(const std::vector<float>& f, Stagger where, Vec3 x) const {
    return sampleField(f, grid_.n(), grid_.h(), where, x);
}

Vec3 FluidSolver::velocityAt(Vec3 x) const {
    return { interpolate(grid_.u, Stagger::U, x), interpolate(grid_.v, Stagger::V, x),
            interpolate(grid_.w, Stagger::W, x) };
}

// x - signedDt * u(x); RK2 (midpoint): xm = x - 0.5 signedDt u(x), xb = x - signedDt u(xm).
// Brzina se uvijek cita iz polja s pocetka koraka (grid_ se mijenja tek pri zamjeni).
Vec3 FluidSolver::trace(Vec3 x, float signedDt) const {
    const Vec3 v1 = velocityAt(x);
    if (!cfg_.rk2Backtrace)
        return Vec3{ x.x - signedDt * v1.x, x.y - signedDt * v1.y, x.z - signedDt * v1.z };

    const Vec3 xm{ x.x - 0.5f * signedDt * v1.x, x.y - 0.5f * signedDt * v1.y, x.z - 0.5f * signedDt * v1.z };
    const Vec3 v2 = velocityAt(xm);
    return Vec3{ x.x - signedDt * v2.x, x.y - signedDt * v2.y, x.z - signedDt * v2.z };
}

// Advekcija jednog polja src -> dst.
//  SemiLagrange: dst(x) = src(xb)                                         (formula (3))
//  MacCormack:   hat(x) = src(xb);  back(x) = hat(xf);
//                dst(x) = hat(x) + 0.5 (src(x) - back(x)),  ogranicen na [min, max] 8 susjeda u xb
//  BFECC:        hat(x) = src(xb);  back(x) = hat(xf);
//                err(x) = src(x) + 0.5 (src(x) - back(x));  dst(x) = err(xb), isto ogranicen
// xb = trace(x, +dt) (nazad), xf = trace(x, -dt) (naprijed).
// Tacke uz zid/prepreku (maskirane) su 0, kao i ranije.
void FluidSolver::advectField(const std::vector<float>& src, std::vector<float>& dst, Stagger where) {
    const Grid3D& g = grid_;
    const int     n = g.n();
    const float   h = g.h();
    const float   dt = cfg_.dt;
    const AdvectionScheme scheme = cfg_.advection;

    int nx = n, ny = n, nz = n;
    switch (where) {
    case Stagger::U: nx = n + 1; break;
    case Stagger::V: ny = n + 1; break;
    case Stagger::W: nz = n + 1; break;
    case Stagger::Cell: break;
    }

    auto pos = [&](int i, int j, int k) -> Vec3 {
        switch (where) {
        case Stagger::U: return g.uPos(i, j, k);
        case Stagger::V: return g.vPos(i, j, k);
        case Stagger::W: return g.wPos(i, j, k);
        default:         return g.cellCenter(i, j, k);
        }
        };
    auto masked = [&](int i, int j, int k) -> bool {
        switch (where) {
        case Stagger::U: return g.isSolid(i - 1, j, k) || g.isSolid(i, j, k);
        case Stagger::V: return g.isSolid(i, j - 1, k) || g.isSolid(i, j, k);
        case Stagger::W: return g.isSolid(i, j, k - 1) || g.isSolid(i, j, k);
        default:         return g.isSolid(i, j, k);
        }
        };
    auto index = [&](int i, int j, int k) {
        return static_cast<std::size_t>(i) + static_cast<std::size_t>(nx) *
            (static_cast<std::size_t>(j) + static_cast<std::size_t>(ny) * k);
        };
    auto sample = [&](const std::vector<float>& f, Vec3 x, float* lo = nullptr, float* hi = nullptr) {
        return sampleField(f, n, h, where, x, lo, hi);
        };

    // Prolaz 1: semi-Lagrange korak. Za SL ide direktno u dst, za ostale u hat_.
    std::vector<float>& first = (scheme == AdvectionScheme::SemiLagrange) ? dst : hat_;
    for (int k = 0; k < nz; ++k)
        for (int j = 0; j < ny; ++j)
            for (int i = 0; i < nx; ++i) {
                const std::size_t idx = index(i, j, k);
                first[idx] = masked(i, j, k) ? 0.0f : sample(src, trace(pos(i, j, k), dt));
            }
    if (scheme == AdvectionScheme::SemiLagrange) return;

    if (scheme == AdvectionScheme::MacCormack) {
        for (int k = 0; k < nz; ++k)
            for (int j = 0; j < ny; ++j)
                for (int i = 0; i < nx; ++i) {
                    const std::size_t idx = index(i, j, k);
                    if (masked(i, j, k)) { dst[idx] = 0.0f; continue; }
                    const Vec3 p = pos(i, j, k);
                    float lo, hi;
                    (void)sample(src, trace(p, dt), &lo, &hi);
                    const float back = sample(hat_, trace(p, -dt));
                    const float val = hat_[idx] + 0.5f * (src[idx] - back);
                    dst[idx] = std::min(std::max(val, lo), hi);
                }
        return;
    }

    // BFECC
    for (int k = 0; k < nz; ++k)
        for (int j = 0; j < ny; ++j)
            for (int i = 0; i < nx; ++i) {
                const std::size_t idx = index(i, j, k);
                if (masked(i, j, k)) { err_[idx] = 0.0f; continue; }
                const float back = sample(hat_, trace(pos(i, j, k), -dt));
                err_[idx] = src[idx] + 0.5f * (src[idx] - back);
            }
    for (int k = 0; k < nz; ++k)
        for (int j = 0; j < ny; ++j)
            for (int i = 0; i < nx; ++i) {
                const std::size_t idx = index(i, j, k);
                if (masked(i, j, k)) { dst[idx] = 0.0f; continue; }
                const Vec3 xb = trace(pos(i, j, k), dt);
                float lo, hi;
                (void)sample(src, xb, &lo, &hi);
                const float val = sample(err_, xb);
                dst[idx] = std::min(std::max(val, lo), hi);
            }
}

void FluidSolver::advect() {
    const Grid3D& g = grid_;

    // pomocni baferi samo kad su potrebni (najveci raspored uzoraka)
    if (cfg_.advection != AdvectionScheme::SemiLagrange) {
        const std::size_t need = std::max(std::max(g.uCount(), g.vCount()), std::max(g.wCount(), g.cellCount()));
        if (hat_.size() < need) hat_.assign(need, 0.0f);
        if (cfg_.advection == AdvectionScheme::BFECC && err_.size() < need) err_.assign(need, 0.0f);
    }

    // Sve se cita iz polja s pocetka koraka (g.u, g.v, g.w, ...), a pise u u2_, v2_, ...
    advectField(g.u, u2_, Stagger::U);
    advectField(g.v, v2_, Stagger::V);
    advectField(g.w, w2_, Stagger::W);
    // dim (i temperatura u S3) - u cvrstim celijama je 0
    advectField(g.c, c2_, Stagger::Cell);
    if (cfg_.useTemperature) advectField(g.theta, theta2_, Stagger::Cell);

    // nova polja postaju trenutna (zamjena, bez kopiranja)
    grid_.u.swap(u2_);
    grid_.v.swap(v2_);
    grid_.w.swap(w2_);
    grid_.c.swap(c2_);
    if (cfg_.useTemperature) grid_.theta.swap(theta2_);
}


// Faza 2 - Sile: uzgon na vertikalnu brzinu w (osa z prema gore), formula (4)
//   S1, S2, S4 (pojednostavljeno):  fz = b * c
//   S3 (puni oblik):                fz = -alpha * c + beta * theta, pa hladjenje theta *= (1 - k dt)
// w-stranica nema vlastitu vrijednost c ni theta, pa se uzima srednja vrijednost dvije
// celije koje stranica razdvaja. Sile se dodaju samo na stranice izmedju dvije fluidne
// celije (zidovi i prepreka ostaju 0, kao u projekciji). Uzgon koristi theta s pocetka
// faze (prije hladjenja), jer tabela faza kaze "uzgon, a zatim hladjenje".
// Na kraju, ako je cfg.vorticityEps > 0, dodaje se vorticity confinement.
// ---------------------------------------------------------------------------
void FluidSolver::applyForces() {
    Grid3D& g = grid_;
    const int   n = g.n();
    const float dt = cfg_.dt;

    for (int k = 1; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) {
                if (g.isSolid(i, j, k - 1) || g.isSolid(i, j, k)) continue;
                const std::size_t lo = g.idxC(i, j, k - 1);
                const std::size_t hi = g.idxC(i, j, k);
                const float       cf = 0.5f * (g.c[lo] + g.c[hi]);
                float             fz;
                if (cfg_.useTemperature) {
                    const float tf = 0.5f * (g.theta[lo] + g.theta[hi]);
                    fz = -cfg_.alpha * cf + cfg_.beta * tf;
                }
                else {
                    fz = cfg_.buoyancyB * cf;
                }
                g.w[g.idxW(i, j, k)] += dt * fz;
            }

    if (cfg_.useTemperature) {
        const float keep = 1.0f - cfg_.coolingK * dt;
        for (float& t : g.theta) t *= keep;
    }

    if (cfg_.vorticityEps > 0.0f) applyVorticityConfinement();
}


// Vorticity confinement (Fedkiw, Stam, Jensen 2001)
//   omega = rot u (u centrima celija), N = grad|omega| / |grad|omega||, f = eps * h * (N x omega)
// Sila se racuna u centrima celija, pa se na stranicu izmedju dvije fluidne celije dodaje
// dt * srednja vrijednost f te dvije celije (isto kao uzgon). Derivacije su centralne;
// uz zid/prepreku se koristi jednostrana razlika.
// ---------------------------------------------------------------------------
void FluidSolver::applyVorticityConfinement() {
    Grid3D& g = grid_;
    const int   n = g.n();
    const float h = g.h();
    const float dt = cfg_.dt;
    const float eps = cfg_.vorticityEps;
    const std::size_t cells = g.cellCount();

    for (std::vector<float>* b : { &cu_, &cv_, &cw_, &ox_, &oy_, &oz_, &om_ })
        if (b->size() != cells) b->assign(cells, 0.0f);

    // brzina u centrima celija
    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) {
                const std::size_t c = g.idxC(i, j, k);
                cu_[c] = 0.5f * (g.u[g.idxU(i, j, k)] + g.u[g.idxU(i + 1, j, k)]);
                cv_[c] = 0.5f * (g.v[g.idxV(i, j, k)] + g.v[g.idxV(i, j + 1, k)]);
                cw_[c] = 0.5f * (g.w[g.idxW(i, j, k)] + g.w[g.idxW(i, j, k + 1)]);
            }

    // derivacija polja f po osi ax u celiji (i,j,k); susjed koji nije fluid se preskace
    auto diff = [&](const std::vector<float>& f, int i, int j, int k, int ax) -> float {
        int ip = i, jp = j, kp = k, im = i, jm = j, km = k;
        if (ax == 0) { ++ip; --im; }
        else if (ax == 1) { ++jp; --jm; }
        else { ++kp; --km; }
        const bool okp = g.isFluid(ip, jp, kp);
        const bool okm = g.isFluid(im, jm, km);
        const std::size_t c = g.idxC(i, j, k);
        const float fp = okp ? f[g.idxC(ip, jp, kp)] : f[c];
        const float fm = okm ? f[g.idxC(im, jm, km)] : f[c];
        const int cnt = (okp ? 1 : 0) + (okm ? 1 : 0);
        return cnt > 0 ? (fp - fm) / (static_cast<float>(cnt) * h) : 0.0f;
        };

    // vorticitet i njegova velicina
    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) {
                const std::size_t c = g.idxC(i, j, k);
                if (g.solid[c]) { ox_[c] = oy_[c] = oz_[c] = om_[c] = 0.0f; continue; }
                const float wx = diff(cw_, i, j, k, 1) - diff(cv_, i, j, k, 2);
                const float wy = diff(cu_, i, j, k, 2) - diff(cw_, i, j, k, 0);
                const float wz = diff(cv_, i, j, k, 0) - diff(cu_, i, j, k, 1);
                ox_[c] = wx; oy_[c] = wy; oz_[c] = wz;
                om_[c] = std::sqrt(wx * wx + wy * wy + wz * wz);
            }

    // sila f = eps h (N x omega); upisuje se preko cu_, cv_, cw_ (brzine vise ne trebaju)
    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) {
                const std::size_t c = g.idxC(i, j, k);
                if (g.solid[c]) { cu_[c] = cv_[c] = cw_[c] = 0.0f; continue; }
                const float gx = diff(om_, i, j, k, 0);
                const float gy = diff(om_, i, j, k, 1);
                const float gz = diff(om_, i, j, k, 2);
                const float len = std::sqrt(gx * gx + gy * gy + gz * gz) + 1e-20f;
                const float Nx = gx / len, Ny = gy / len, Nz = gz / len;
                cu_[c] = eps * h * (Ny * oz_[c] - Nz * oy_[c]);
                cv_[c] = eps * h * (Nz * ox_[c] - Nx * oz_[c]);
                cw_[c] = eps * h * (Nx * oy_[c] - Ny * ox_[c]);
            }

    // na stranice izmedju dvije fluidne celije
    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 1; i < n; ++i)
                if (g.isFluid(i - 1, j, k) && g.isFluid(i, j, k))
                    g.u[g.idxU(i, j, k)] += dt * 0.5f * (cu_[g.idxC(i - 1, j, k)] + cu_[g.idxC(i, j, k)]);
    for (int k = 0; k < n; ++k)
        for (int j = 1; j < n; ++j)
            for (int i = 0; i < n; ++i)
                if (g.isFluid(i, j - 1, k) && g.isFluid(i, j, k))
                    g.v[g.idxV(i, j, k)] += dt * 0.5f * (cv_[g.idxC(i, j - 1, k)] + cv_[g.idxC(i, j, k)]);
    for (int k = 1; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i)
                if (g.isFluid(i, j, k - 1) && g.isFluid(i, j, k))
                    g.w[g.idxW(i, j, k)] += dt * 0.5f * (cw_[g.idxC(i, j, k - 1)] + cw_[g.idxC(i, j, k)]);
}


// Faza 7 - Dijagnostika (spec. tabela 5, 2.9 i poglavlje 7)
// Najveca brzina, CFL, divergencija poslije projekcije, ukupna kolicina dima,
// raspon c i provjera nevazecih vrijednosti (NaN/Inf) u svim poljima.
// ---------------------------------------------------------------------------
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

    // najveca brzina (komponente na stranicama); nevazece vrijednosti se samo broje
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

    // dim: suma (double), min i max
    double sum = 0.0, cMin = 0.0, cMax = 0.0;
    bool   first = true;
    for (float x : g.c) {
        if (!std::isfinite(x)) { ++invalid; continue; }
        const double c = static_cast<double>(x);
        sum += c;
        if (first) { cMin = cMax = c; first = false; }
        else { cMin = std::min(cMin, c); cMax = std::max(cMax, c); }
    }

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