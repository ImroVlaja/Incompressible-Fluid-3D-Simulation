// Faza 2: sile (uzgon, hladjenje, blijedjenje dima) i vorticity confinement.
#include "FluidSolver.h"

#include <algorithm>
#include <cmath>

// Uzgon, formula (4), na vertikalnu brzinu w (osa z prema gore):
//   S1, S2, S4: fz = b c;   S3: fz = -alpha c + beta theta, zatim hladjenje theta *= (1 - k dt).
// w-stranica lezi izmedju dvije celije i nema svoje c ni theta, pa se uzima njihova srednja
// vrijednost. Uzgon koristi theta prije hladjenja (redoslijed iz tabele 5).
//
// OpenMP: jedan region. Uzgon pise samo w i cita c i theta dvije susjedne celije; barijera na kraju te petlje
// je obavezna, jer hladjenje i blijedjenje mijenjaju upravo theta i c (bez barijere bi nit koja je zavrsila
// uzgon mogla ohladiti theta koju druga nit jos cita za svoj uzgon). Hladjenje i blijedjenje su medjusobno
// nezavisni (razlicita polja), pa idu sa nowait.
void FluidSolver::applyForces() {
    Grid3D& g = grid_;
    const int   n = g.n();
    const float dt = cfg_.dt;
    const std::ptrdiff_t cells = static_cast<std::ptrdiff_t>(g.cellCount());
    const bool  cool = cfg_.useTemperature;
    const bool  decay = cfg_.smokeDecay > 0.0f;
    const float keepTheta = 1.0f - cfg_.coolingK * dt;
    const float keepSmoke = 1.0f - cfg_.smokeDecay * dt;

#pragma omp parallel if(omp_)
    {
#pragma omp for schedule(runtime)
        for (int k = 1; k < n; ++k)
            for (int j = 0; j < n; ++j)
                for (int i = 0; i < n; ++i) {
                    if (g.blockedW(i, j, k)) continue;
                    const std::size_t below = g.idxC(i, j, k - 1);
                    const std::size_t above = g.idxC(i, j, k);
                    const float       smokeOnFace = 0.5f * (g.c[below] + g.c[above]);
                    float             fz;
                    if (cfg_.useTemperature) {
                        const float thetaOnFace = 0.5f * (g.theta[below] + g.theta[above]);
                        fz = -cfg_.alpha * smokeOnFace + cfg_.beta * thetaOnFace;
                    }
                    else {
                        fz = cfg_.buoyancyB * smokeOnFace;
                    }
                    g.w[g.idxW(i, j, k)] += dt * fz;
                }
        // <- implicitna barijera

        if (cool) {
#pragma omp for schedule(static) nowait
            for (std::ptrdiff_t idx = 0; idx < cells; ++idx) g.theta[idx] *= keepTheta;
        }
        // Blijedjenje dima (S10, S11): para isparava, pa oblak postepeno nestaje umjesto da se gomila pod plafonom.
        if (decay) {
#pragma omp for schedule(static) nowait
            for (std::ptrdiff_t idx = 0; idx < cells; ++idx) g.c[idx] *= keepSmoke;
        }
    }

    if (cfg_.vorticityEps > 0.0f) applyVorticityConfinement();
}

// Vorticity confinement (Fedkiw, Stam, Jensen 2001, pogl. 3):
//   omega = rot u,  N = grad|omega| / |grad|omega||,  f = eps h (N x omega)
// vraca energiju malih vrtloga koju semi-Lagrangeova advekcija numericki prigusi.
// Sve se racuna u centrima celija (brzina = prosjek dvije stranice); na stranicu izmedju
// dvije fluidne celije dodaje se dt * prosjek f te dvije celije. Derivacije su centralne,
// a uz zid ili prepreku jednostrane.
void FluidSolver::applyVorticityConfinement() {
    Grid3D& g = grid_;
    const int   n = g.n();
    const float h = g.h();
    const float dt = cfg_.dt;
    const float eps = cfg_.vorticityEps;
    const std::size_t cells = g.cellCount();

    for (std::vector<float>* b : { &cu_, &cv_, &cw_, &ox_, &oy_, &oz_, &om_ })
        if (b->size() != cells) b->assign(cells, 0.0f);

    auto diff = [&](const std::vector<float>& f, int i, int j, int k, int axis) -> float {
        int ip = i, jp = j, kp = k, im = i, jm = j, km = k;
        if (axis == 0) { ++ip; --im; }
        else if (axis == 1) { ++jp; --jm; }
        else { ++kp; --km; }
        const bool plusIsFluid = g.isFluid(ip, jp, kp);
        const bool minusIsFluid = g.isFluid(im, jm, km);
        const std::size_t c = g.idxC(i, j, k);
        const float fp = plusIsFluid ? f[g.idxC(ip, jp, kp)] : f[c];
        const float fm = minusIsFluid ? f[g.idxC(im, jm, km)] : f[c];
        const int spanCells = (plusIsFluid ? 1 : 0) + (minusIsFluid ? 1 : 0);
        return spanCells > 0 ? (fp - fm) / (static_cast<float>(spanCells) * h) : 0.0f;
        };

    // OpenMP: jedan region, tri faze pa tri petlje dodavanja sile. Svaka faza cita susjede iz rezultata
    // prethodne (rotor cita cu_ susjeda, gradijent cita om_ susjeda, sila na stranicu cita cu_ dvije celije),
    // pa je implicitna barijera na kraju prve tri petlje obavezna. Treca faza prepisuje cu_/cv_/cw_, ali ih
    // cita samo druga faza (rotor), koja je tada vec zavrsena. Zadnje tri petlje pisu razlicita polja (u, v, w),
    // pa idu sa nowait. Lambda diff samo cita, pa je dijele sve niti.
#pragma omp parallel if(omp_)
    {
#pragma omp for schedule(runtime)
        for (int k = 0; k < n; ++k)
            for (int j = 0; j < n; ++j)
                for (int i = 0; i < n; ++i) {
                    const std::size_t c = g.idxC(i, j, k);
                    cu_[c] = 0.5f * (g.u[g.idxU(i, j, k)] + g.u[g.idxU(i + 1, j, k)]);
                    cv_[c] = 0.5f * (g.v[g.idxV(i, j, k)] + g.v[g.idxV(i, j + 1, k)]);
                    cw_[c] = 0.5f * (g.w[g.idxW(i, j, k)] + g.w[g.idxW(i, j, k + 1)]);
                }

#pragma omp for schedule(runtime)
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

        // Brzine u centrima vise ne trebaju, pa se cu_, cv_, cw_ ponovo koriste za silu.

#pragma omp for schedule(runtime)
        for (int k = 0; k < n; ++k)
            for (int j = 0; j < n; ++j)
                for (int i = 0; i < n; ++i) {
                    const std::size_t c = g.idxC(i, j, k);
                    if (g.solid[c]) { cu_[c] = cv_[c] = cw_[c] = 0.0f; continue; }
                    const float gx = diff(om_, i, j, k, 0);
                    const float gy = diff(om_, i, j, k, 1);
                    const float gz = diff(om_, i, j, k, 2);
                    // Gdje je grad|omega| = 0, N nije definisan; mali dodatak daje N = 0 umjesto dijeljenja nulom.
                    const float len = std::sqrt(gx * gx + gy * gy + gz * gz) + 1e-20f;
                    const float Nx = gx / len, Ny = gy / len, Nz = gz / len;
                    cu_[c] = eps * h * (Ny * oz_[c] - Nz * oy_[c]);
                    cv_[c] = eps * h * (Nz * ox_[c] - Nx * oz_[c]);
                    cw_[c] = eps * h * (Nx * oy_[c] - Ny * ox_[c]);
                }

#pragma omp for schedule(runtime) nowait
        for (int k = 0; k < n; ++k)
            for (int j = 0; j < n; ++j)
                for (int i = 1; i < n; ++i)
                    if (!g.blockedU(i, j, k))
                        g.u[g.idxU(i, j, k)] += dt * 0.5f * (cu_[g.idxC(i - 1, j, k)] + cu_[g.idxC(i, j, k)]);

#pragma omp for schedule(runtime) nowait
        for (int k = 0; k < n; ++k)
            for (int j = 1; j < n; ++j)
                for (int i = 0; i < n; ++i)
                    if (!g.blockedV(i, j, k))
                        g.v[g.idxV(i, j, k)] += dt * 0.5f * (cv_[g.idxC(i, j - 1, k)] + cv_[g.idxC(i, j, k)]);

#pragma omp for schedule(runtime) nowait
        for (int k = 1; k < n; ++k)
            for (int j = 0; j < n; ++j)
                for (int i = 0; i < n; ++i)
                    if (!g.blockedW(i, j, k))
                        g.w[g.idxW(i, j, k)] += dt * 0.5f * (cw_[g.idxC(i, j, k - 1)] + cw_[g.idxC(i, j, k)]);
    }
}
