// Faza 2: sile (uzgon, hladjenje, blijedjenje dima) i vorticity confinement.
#include "FluidSolver.h"

#include <algorithm>
#include <cmath>

#include "Parallel.h"

// Uzgon, formula (4), na vertikalnu brzinu w (osa z prema gore):
//   S1, S2, S4: fz = b c;   S3: fz = -alpha c + beta theta, zatim hladjenje theta *= (1 - k dt).
// w-stranica lezi izmedju dvije celije i nema svoje c ni theta, pa se uzima njihova srednja
// vrijednost. Uzgon koristi theta prije hladjenja (redoslijed iz tabele 5).
//
// OpenMP: jedan region. Uzgon pise samo w i cita c i theta dvije susjedne celije; barijera na kraju te petlje
// je obavezna, jer hladjenje i blijedjenje mijenjaju upravo theta i c (bez barijere bi nit koja je zavrsila
// uzgon mogla ohladiti theta koju druga nit jos cita za svoj uzgon). Hladjenje i blijedjenje su medjusobno
// nezavisni (razlicita polja), pa idu sa nowait.
//
// SIMD: niti dijele k-slojeve (omp for), a unutar reda (j, k) se petlja po i vektorizuje (FLUID_SIMD).
// Stranice uz prepreku (blockedW) se ne preskacu sa `continue` nego se rezultat bira blendom
// (`blocked ? staro : novo`), jer `continue` otezava vektorizaciju. Racun je isti element po element, pa je
// rezultat bit-po-bit isti kao prije. Hladjenje i blijedjenje su ravne petlje; podijeljene su po k-slojevima
// (n * n uzastopnih elemenata), da bi se ispod `omp for` mogao staviti FLUID_SIMD bez OpenMP 4.0 `for simd`.
void FluidSolver::applyForces() {
    Grid3D& g = grid_;
    const int   n = g.n();
    const float dt = cfg_.dt;
    const int   slice = n * n;
    const bool  cool = cfg_.useTemperature;
    const bool  decay = cfg_.smokeDecay > 0.0f;
    const float keepTheta = 1.0f - cfg_.coolingK * dt;
    const float keepSmoke = 1.0f - cfg_.smokeDecay * dt;
    const bool  useTheta = cfg_.useTemperature;
    const float alpha = cfg_.alpha, beta = cfg_.beta, buoyancyB = cfg_.buoyancyB;

    const float* const c = g.c.data();
    const float* const thetaIn = g.theta.data();
    float* const       w = g.w.data();
    float* const       thetaOut = g.theta.data();
    float* const       cOut = g.c.data();

#pragma omp parallel if(omp_)
    {
#pragma omp for schedule(runtime)
        for (int k = 1; k < n; ++k)
            for (int j = 0; j < n; ++j) {
                const std::size_t below = g.idxC(0, j, k - 1);
                const std::size_t above = g.idxC(0, j, k);
                float* const      wRow = w + g.idxW(0, j, k);
                if (useTheta) {
                    FLUID_SIMD
                        for (int i = 0; i < n; ++i) {
                            const float smokeOnFace = 0.5f * (c[below + i] + c[above + i]);
                            const float thetaOnFace = 0.5f * (thetaIn[below + i] + thetaIn[above + i]);
                            const float fz = -alpha * smokeOnFace + beta * thetaOnFace;
                            const float wNew = wRow[i] + dt * fz;
                            wRow[i] = g.blockedW(i, j, k) ? wRow[i] : wNew;
                        }
                }
                else {
                    FLUID_SIMD
                        for (int i = 0; i < n; ++i) {
                            const float smokeOnFace = 0.5f * (c[below + i] + c[above + i]);
                            const float fz = buoyancyB * smokeOnFace;
                            const float wNew = wRow[i] + dt * fz;
                            wRow[i] = g.blockedW(i, j, k) ? wRow[i] : wNew;
                        }
                }
            }
        // <- implicitna barijera

        if (cool) {
#pragma omp for schedule(static) nowait
            for (int k = 0; k < n; ++k) {
                const int len = slice;
                const float factor = keepTheta;
                float* __restrict t = thetaOut + static_cast<std::size_t>(len) * k;
                FLUID_SIMD
                    for (int i = 0; i < len; ++i) t[i] *= factor;
            }
        }
        // Blijedjenje dima (S10, S11): para isparava, pa oblak postepeno nestaje umjesto da se gomila pod plafonom.
        if (decay) {
#pragma omp for schedule(static) nowait
            for (int k = 0; k < n; ++k) {
                const int len = slice;
                const float factor = keepSmoke;
                float* __restrict s = cOut + static_cast<std::size_t>(len) * k;
                FLUID_SIMD
                    for (int i = 0; i < len; ++i) s[i] *= factor;
            }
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

    // Pokazivaci za SIMD petlje (nakon assign(), koji bi mogao premjestiti bafere).
    float* const       cuP = cu_.data();
    float* const       cvP = cv_.data();
    float* const       cwP = cw_.data();
    const float* const uP = g.u.data();
    const float* const vP = g.v.data();
    const float* const wP = g.w.data();
    float* const       uW = g.u.data();
    float* const       vW = g.v.data();
    float* const       wW = g.w.data();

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
        // SIMD: prosjek dvije stranice u centar celije; sve su uzastopne adrese po i, bez grananja.
        for (int k = 0; k < n; ++k)
            for (int j = 0; j < n; ++j) {
                const std::size_t c0 = g.idxC(0, j, k);
                const std::size_t u0 = g.idxU(0, j, k);
                const std::size_t vLo = g.idxV(0, j, k), vHi = g.idxV(0, j + 1, k);
                const std::size_t wLo = g.idxW(0, j, k), wHi = g.idxW(0, j, k + 1);
                const int len = n;
                float* __restrict const cuR = cuP + c0;
                float* __restrict const cvR = cvP + c0;
                float* __restrict const cwR = cwP + c0;
                FLUID_SIMD
                    for (int i = 0; i < len; ++i) {
                        cuR[i] = 0.5f * (uP[u0 + i] + uP[u0 + i + 1]);
                        cvR[i] = 0.5f * (vP[vLo + i] + vP[vHi + i]);
                        cwR[i] = 0.5f * (wP[wLo + i] + wP[wHi + i]);
                    }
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
        // SIMD: dodavanje sile na stranice; `blocked ? staro : novo` umjesto if-a (blend).
        for (int k = 0; k < n; ++k)
            for (int j = 0; j < n; ++j) {
                const std::size_t c0 = g.idxC(0, j, k);
                float* const      uRow = uW + g.idxU(0, j, k);
                FLUID_SIMD
                    for (int i = 1; i < n; ++i) {
                        const float uNew = uRow[i] + dt * 0.5f * (cuP[c0 + i - 1] + cuP[c0 + i]);
                        uRow[i] = g.blockedU(i, j, k) ? uRow[i] : uNew;
                    }
            }

#pragma omp for schedule(runtime) nowait
        for (int k = 0; k < n; ++k)
            for (int j = 1; j < n; ++j) {
                const std::size_t cLo = g.idxC(0, j - 1, k), cHi = g.idxC(0, j, k);
                float* const      vRow = vW + g.idxV(0, j, k);
                FLUID_SIMD
                    for (int i = 0; i < n; ++i) {
                        const float vNew = vRow[i] + dt * 0.5f * (cvP[cLo + i] + cvP[cHi + i]);
                        vRow[i] = g.blockedV(i, j, k) ? vRow[i] : vNew;
                    }
            }

#pragma omp for schedule(runtime) nowait
        for (int k = 1; k < n; ++k)
            for (int j = 0; j < n; ++j) {
                const std::size_t cLo = g.idxC(0, j, k - 1), cHi = g.idxC(0, j, k);
                float* const      wRow = wW + g.idxW(0, j, k);
                FLUID_SIMD
                    for (int i = 0; i < n; ++i) {
                        const float wNew = wRow[i] + dt * 0.5f * (cwP[cLo + i] + cwP[cHi + i]);
                        wRow[i] = g.blockedW(i, j, k) ? wRow[i] : wNew;
                    }
            }
    }
}