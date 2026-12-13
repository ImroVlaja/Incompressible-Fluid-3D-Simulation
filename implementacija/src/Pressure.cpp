// Faze 3-6: granice, divergencija, pritisak (Jacobi v1.1, crveno-crni Gauss-Seidel/SOR v2) i projekcija.
#include "FluidSolver.h"

#include <algorithm>
#include <cmath>

#include "Parallel.h"

// Zid je nepropustan i bez trenja (spec. 2.9): nula je samo komponenta okomita na zid, tj.
// brzina na stranici kojoj je bar jedna od dvije susjedne celije cvrsta.
// OpenMP: jedan paralelni region i tri petlje sa nowait. Petlje pisu razlicita polja (u, v, w) i citaju samo
// udjele stranica, pa nit koja zavrsi u ne mora cekati ostale prije v; barijera je tek na kraju regiona.
void FluidSolver::applyBoundaries() {
    Grid3D& g = grid_;
    const int n = g.n();

#pragma omp parallel if(omp_)
    {
#pragma omp for schedule(runtime) nowait
        for (int k = 0; k < n; ++k)
            for (int j = 0; j < n; ++j)
                for (int i = 0; i <= n; ++i)
                    if (g.blockedU(i, j, k)) g.u[g.idxU(i, j, k)] = 0.0f;

#pragma omp for schedule(runtime) nowait
        for (int k = 0; k < n; ++k)
            for (int j = 0; j <= n; ++j)
                for (int i = 0; i < n; ++i)
                    if (g.blockedV(i, j, k)) g.v[g.idxV(i, j, k)] = 0.0f;

#pragma omp for schedule(runtime) nowait
        for (int k = 0; k <= n; ++k)
            for (int j = 0; j < n; ++j)
                for (int i = 0; i < n; ++i)
                    if (g.blockedW(i, j, k)) g.w[g.idxW(i, j, k)] = 0.0f;
    }

    // Aerotunel (S13): na zidovima x = 0 i x = 1 brzina je zadana (ulaz = izlaz = U) za svaku fluidnu celiju uz zid.
    // Projekcija mijenja samo unutrasnje stranice (i = 1..n-1), pa ova vrijednost ostaje; pritisak na tim
    // stranicama i dalje ima Neumannov uslov (udio au = 0), sto je ispravno za zadanu brzinu.
    if (cfg_.tunnel.enabled) {
        const float U0 = tunnelSpeed();
        const auto& tc = cfg_.tunnel;
        for (int k = 0; k < n; ++k) {
            float U = U0;
            if (tc.profileHeight > 0.0f) {   // prizemni sloj (S7, S8)
                const float z = (static_cast<float>(k) + 0.5f) * g.h();
                const float x = std::clamp((z - tc.profileBase) / tc.profileHeight, 0.0f, 1.0f);
                U *= std::pow(x, tc.profileExponent);
            }
            for (int j = 0; j < n; ++j) {
                g.u[g.idxU(0, j, k)] = g.solid[g.idxC(0, j, k)] ? 0.0f : U;
                g.u[g.idxU(n, j, k)] = g.solid[g.idxC(n - 1, j, k)] ? 0.0f : U;
            }
        }
    }
}

float FluidSolver::tunnelSpeed() const {
    const auto& t = cfg_.tunnel;
    if (!t.enabled) return 0.0f;
    const float time = static_cast<float>(steps_) * cfg_.dt;
    float r = 1.0f;
    if (t.rampTime > 0.0f) {
        const float x = std::min(1.0f, time / t.rampTime);
        r = x * x * (3.0f - 2.0f * x);
    }
    // Naleti vjetra (S7, S8): ista funkcija kao naleti izvora u Source.cpp; S13 ih nema (gustAmplitude = 0).
    if (t.gustAmplitude > 0.0f) {
        const double ft = 2.0 * 3.14159265358979323846 * static_cast<double>(t.gustFrequency) * static_cast<double>(time);
        const double s = 0.55 * std::sin(ft) + 0.30 * std::sin(2.13 * ft + 1.7) + 0.15 * std::sin(4.37 * ft + 4.1);
        r *= std::max(0.0f, 1.0f + t.gustAmplitude * static_cast<float>(s));
    }
    return t.speed * r;
}

// Formula (7): d = [(u_{i+1} - u_i) + (v_{j+1} - v_j) + (w_{k+1} - w_k)] / h, sa udjelima otvorenosti
// stranica: d = sum(a * u po stranicama) / h, tj. tok kroz otvorenu povrsinu. Bez mreze prepreke su udjeli
// 0 ili 1 (Grid3D::fractionsFromMask), a brzina na zatvorenoj stranici je ionako 0, pa je to tacno (7).
// Na MAC mrezi celija (i,j,k) ima lijevu stranicu u(i) i desnu u(i+1).
void FluidSolver::computeDivergence() {
    const Grid3D& g = grid_;
    const int     n = g.n();
    const float   invH = 1.0f / g.h();
    const bool    tunnel = cfg_.tunnel.enabled;   // zidovi x su otvoreni (zadani tok), iako je au tamo 0

    // Svaka celija pise samo svoj div_[idx] i cita brzine sa svojih stranica.
#pragma omp parallel for schedule(runtime) if(omp_)
    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) {
                const std::size_t idx = g.idxC(i, j, k);
                if (g.solid[idx]) {
                    div_[idx] = 0.0f;
                    continue;
                }
                const std::size_t ul = g.idxU(i, j, k), ur = g.idxU(i + 1, j, k);
                const std::size_t vl = g.idxV(i, j, k), vr = g.idxV(i, j + 1, k);
                const std::size_t wl = g.idxW(i, j, k), wr = g.idxW(i, j, k + 1);
                const float aul = (tunnel && i == 0) ? 1.0f : g.au[ul];
                const float aur = (tunnel && i == n - 1) ? 1.0f : g.au[ur];
                const float du = aur * g.u[ur] - aul * g.u[ul];
                const float dv = g.av[vr] * g.v[vr] - g.av[vl] * g.v[vl];
                const float dw = g.aw[wr] * g.w[wr] - g.aw[wl] * g.w[wl];
                div_[idx] = (du + dv + dw) * invH;
            }
}

// reduction(max:) je deterministicka: maksimum ne zavisi od redoslijeda (za razliku od sume).
double FluidSolver::maxAbsDivergence() const {
    double m = 0.0;
    const std::ptrdiff_t cells = static_cast<std::ptrdiff_t>(div_.size());
#pragma omp parallel for schedule(static) reduction(max : m) if(omp_)
    for (std::ptrdiff_t idx = 0; idx < cells; ++idx)
        if (!grid_.solid[idx]) m = std::max(m, std::abs(static_cast<double>(div_[idx])));
    return m;
}

namespace {
    // Jedan k-sloj Jacobija i crveno-crnog racuna obicna funkcija sa argumentima (pokazivaci, n, koeficijent),
    // a "omp for" samo dijeli slojeve medju nitima. Kad je isti kod pisan direktno u tijelu "omp for",
    // kompajler ga premjesti u posebnu funkciju kojoj sve vrijednosti stizu kroz zajednicku strukturu, pa ih
    // losije optimizuje: serijski crveno-crni je tako bio ~13 % sporiji, a Jacobi sa collapse(2) ~20 %
    // (izmjereno na i5-9500, N = 64).
    struct PressureStencil {
        const float* au;
        const float* av;
        const float* aw;
        const float* invDiag;
        const float* div;
        int          n;
        float        coef;    // rho h^2 / dt
    };

    // Jacobi: pNew = [sum a_f pOld_f - coef d] / sum a_f u sloju k.
    void jacobiSlice(const PressureStencil& s, const float* pOld, float* pNew, int k) {
        // Lokalne kopije: upis u p/pNew bi inace (za kompajler) mogao promijeniti s, pa bi s.au, s.coef...
        // citao iz memorije u svakoj iteraciji umjesto da ih drzi u registrima.
        const float* const au = s.au;
        const float* const av = s.av;
        const float* const aw = s.aw;
        const float* const invDiag = s.invDiag;
        const float* const div = s.div;
        const float       coef = s.coef;
        const int         n = s.n;
        const std::size_t sn = static_cast<std::size_t>(n), nn = sn * sn;
        for (int j = 0; j < n; ++j) {
            const std::size_t row = sn * (static_cast<std::size_t>(j) + sn * k);                          // idxC(0,j,k)
            const std::size_t uRow = (sn + 1) * (static_cast<std::size_t>(j) + sn * k);                   // idxU(0,j,k)
            const std::size_t vRow = sn * (static_cast<std::size_t>(j) + (sn + 1) * static_cast<std::size_t>(k));  // idxV(0,j,k)
            for (int i = 0; i < n; ++i) {
                const std::size_t idx = row + i;
                const float       id = invDiag[idx];
                if (id == 0.0f) {
                    pNew[idx] = 0.0f;
                    continue;
                }
                float sum = 0.0f, a;
                a = au[uRow + i];          if (a > 0.0f) sum += a * pOld[idx - 1];
                a = au[uRow + i + 1];      if (a > 0.0f) sum += a * pOld[idx + 1];
                a = av[vRow + i];          if (a > 0.0f) sum += a * pOld[idx - sn];
                a = av[vRow + i + sn];     if (a > 0.0f) sum += a * pOld[idx + sn];
                a = aw[idx];               if (a > 0.0f) sum += a * pOld[idx - nn];
                a = aw[idx + nn];          if (a > 0.0f) sum += a * pOld[idx + nn];
                pNew[idx] = (sum - coef * div[idx]) * id;
            }
        }
    }

    // Crveno-crni: celije boje `color` u sloju k, u mjestu.
    void redBlackSlice(const PressureStencil& s, float* p, float omega, int color, int k) {
        // Lokalne kopije: upis u p/pNew bi inace (za kompajler) mogao promijeniti s, pa bi s.au, s.coef...
        // citao iz memorije u svakoj iteraciji umjesto da ih drzi u registrima.
        const float* const au = s.au;
        const float* const av = s.av;
        const float* const aw = s.aw;
        const float* const invDiag = s.invDiag;
        const float* const div = s.div;
        const float       coef = s.coef;
        const int         n = s.n;
        const std::size_t sn = static_cast<std::size_t>(n), nn = sn * sn;
        for (int j = 0; j < n; ++j) {
            const std::size_t row = sn * (static_cast<std::size_t>(j) + sn * k);
            const std::size_t uRow = (sn + 1) * (static_cast<std::size_t>(j) + sn * k);
            const std::size_t vRow = sn * (static_cast<std::size_t>(j) + (sn + 1) * static_cast<std::size_t>(k));
            for (int i = (color ^ j ^ k) & 1; i < n; i += 2) {
                const std::size_t idx = row + i;
                const float       id = invDiag[idx];
                if (id == 0.0f) { p[idx] = 0.0f; continue; }
                float sum = 0.0f, a;
                a = au[uRow + i];      if (a > 0.0f) sum += a * p[idx - 1];
                a = au[uRow + i + 1];  if (a > 0.0f) sum += a * p[idx + 1];
                a = av[vRow + i];      if (a > 0.0f) sum += a * p[idx - sn];
                a = av[vRow + i + sn]; if (a > 0.0f) sum += a * p[idx + sn];
                a = aw[idx];           if (a > 0.0f) sum += a * p[idx - nn];
                a = aw[idx + nn];      if (a > 0.0f) sum += a * p[idx + nn];
                const float gs = (sum - coef * div[idx]) * id;
                p[idx] = omega == 1.0f ? gs : p[idx] + omega * (gs - p[idx]);
            }
        }
    }
}  // namespace

// Jacobi (v1.1). Formula (8) sa udjelima otvorenosti stranica (djelimicne stranice, Batty i dr. 2007):
//   sum_f a_f (p_f - p) = (rho h^2 / dt) d,   d = sum(a u po stranicama) / h
//   p_novo = [sum a_f p_f - (rho h^2 / dt) d] / sum a_f
// Za a iz {0, 1} (prepreka bez mreze, Grid3D::fractionsFromMask) to je tacno formula (8): sum a_f je broj
// fluidnih susjeda, pa je uslov da kroz zid nema protoka ugradjen (Bridson 2007, pogl. 4). Ista putanja za
// sve prepreke: 1 / sum a_f je unaprijed izracunat (invDiag_), pa u petlji nema brojanja susjeda ni provjera
// granica kutije (ranija verzija sa maskom celija je bila ~2x sporija).
// Stranica sa a > 0 uvijek ima fluidnog susjeda unutar kutije (zidovi i cvrste celije imaju a = 0), pa je
// pristup pOld[idx +- 1] siguran.
//
// OpenMP: funkcija se poziva iz paralelnog regiona u solvePressure() (sve niti je pozivaju), pa ovdje nema
// "parallel", nego samo "omp for" koji dijeli k-slojeve medju nitima tog regiona; van regiona (serijski,
// testovi) radi kao obicna petlja. Citanje iz pOld i pisanje u pNew je nezavisno po celijama. Na kraju petlje
// je implicitna barijera, pa zamjenu bafera radi tacno jedna nit (single), a ostale cekaju na barijeri iza
// single, da sljedeca iteracija cita vec zamijenjene bafere.
void FluidSolver::jacobiIteration() {
    const Grid3D& g = grid_;
    const float   h = g.h();
    const PressureStencil st{ g.au.data(), g.av.data(), g.aw.data(), invDiag_.data(), div_.data(), g.n(),
                              cfg_.rho * h * h / cfg_.dt };
    const float* pOld = g.p.data();
    float*       pNew = pNew_.data();
    const int    n = g.n();

#pragma omp for schedule(runtime)
    for (int k = 0; k < n; ++k) jacobiSlice(st, pOld, pNew, k);
    // <- implicitna barijera: sve niti su zavrsile svoje slojeve
#pragma omp single
    grid_.p.swap(pNew_);
    // <- implicitna barijera iza single: niko ne krece u sljedecu iteraciju prije zamjene
}

void FluidSolver::pressureIteration() {
    if (cfg_.pressureSolver == PressureSolver::RedBlack) {
        redBlackSweep(0);
        redBlackSweep(1);
    }
    else {
        jacobiIteration();
    }
}

// Crno-crveni Gauss-Seidel / SOR (izvan specifikacije). Celije se dijele u dvije boje po parnosti
// i + j + k; svih susjeda neke celije je suprotne boje, pa se jedna boja azurira "u mjestu" iz vec
// azuriranih vrijednosti druge. Za razliku od Jacobija:
//   - nema drugog bafera (pNew_) ni zamjene, pa je manje prometa kroz memoriju,
//   - nove vrijednosti se koriste odmah, pa je konvergencija oko dva puta brza po iteraciji
//     (faktor konvergencije se kvadrira), a sa omega ~ 1.8 jos mnogo brza (SOR),
//   - svaka boja je potpuno paralelna (nema zavisnosti unutar boje), pa se OpenMP/GPU verzija
//     pise kao dvije paralelne petlje.
// Jedna "iteracija" = crvena + crna polusweep, pa kosta kao jedna Jacobijeva.
//
// OpenMP: kao jacobiIteration(), poziva se iz paralelnog regiona u solvePressure(), pa je ovdje samo "omp for".
// Unutar jedne boje celija cita samo susjede druge boje, koje se u ovom polusweepu ne mijenjaju, pa niti
// nemaju zavisnosti i rezultat je isti bit-po-bit kao serijski. Implicitna barijera na kraju petlje je
// obavezna: crna boja smije krenuti tek kad je cijela crvena gotova.
void FluidSolver::redBlackSweep(int color) {
    Grid3D&     g = grid_;
    const float h = g.h();
    const PressureStencil st{ g.au.data(), g.av.data(), g.aw.data(), invDiag_.data(), div_.data(), g.n(),
                              cfg_.rho * h * h / cfg_.dt };
    float*      p = g.p.data();
    const float omega = cfg_.sorOmega;
    const int   n = g.n();

#pragma omp for schedule(runtime)
    for (int k = 0; k < n; ++k) redBlackSlice(st, p, omega, color, k);
    // <- implicitna barijera: druga boja krece tek kad je ova gotova u cijeloj kutiji
}

// Suma u double (spec. 5.2) i po k-slojevima (sumSlices): rezultat ne zavisi od broja niti.
void FluidSolver::subtractMeanPressure() {
    const Grid3D&     g = grid_;
    const std::size_t slice = static_cast<std::size_t>(g.n()) * g.n();
    const double sum = sumSlices(g.n(), omp_, [&](int k) {
        double s = 0.0;
        for (std::size_t idx = slice * k; idx < slice * (k + 1); ++idx)
            if (!g.solid[idx]) s += g.p[idx];
        return s;
    });
    const std::size_t cnt = g.cellCount() - g.solidCount();
    if (cnt == 0) return;
    const float mean = static_cast<float>(sum / static_cast<double>(cnt));
    const std::ptrdiff_t cells = static_cast<std::ptrdiff_t>(grid_.p.size());
#pragma omp parallel for schedule(static) if(omp_)
    for (std::ptrdiff_t idx = 0; idx < cells; ++idx)
        if (!grid_.solid[idx]) grid_.p[idx] -= mean;
}

// grid_.p se ne brise: pritisak iz proslog koraka je pocetna vrijednost, jer se sporo mijenja
// (spec. 2.7).
//
// OpenMP: jedan paralelni region oko svih K iteracija, umjesto novog regiona u svakoj iteraciji. Niti se
// stvore/probude jednom po koraku, a ne 2K puta (crveno-crni ima dva polusweepa po iteraciji); izmedju
// iteracija ih sinhronizuju barijere na kraju "omp for" petlji u jacobiIteration()/redBlackSweep().
// Sve niti izvrsavaju istu for-petlju po m, pa sve stizu na iste barijere.
void FluidSolver::solvePressure() {
    const int iters = cfg_.jacobiIters;
#pragma omp parallel if(omp_)
    for (int m = 0; m < iters; ++m) pressureIteration();
    subtractMeanPressure();
    lastPressureIters_ = cfg_.jacobiIters;
}

int FluidSolver::solvePressureToTolerance(float tol, int maxIters) {
    const double r0 = pressureResidual();
    int    m = 0;
    double rel = 0.0;
    if (r0 > 0.0) {
        rel = 1.0;
        while (m < maxIters && rel > static_cast<double>(tol)) {
            // Rezidual se racuna poslije svake iteracije (izvan regiona), pa je ovdje region po iteraciji.
#pragma omp parallel if(omp_)
            pressureIteration();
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
    const std::size_t nn = static_cast<std::size_t>(n) * n;

    const double acc = sumSlices(n, omp_, [&](int k) {
        double s = 0.0;
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) {
                const std::size_t idx = g.idxC(i, j, k);
                if (g.solid[idx]) continue;
                const double pc = g.p[idx];
                double       lap = 0.0;
                auto         add = [&](float a, std::size_t nb) {
                    if (a > 0.0f) lap += static_cast<double>(a) * (static_cast<double>(g.p[nb]) - pc);
                };
                add(g.au[g.idxU(i, j, k)], idx - 1);
                add(g.au[g.idxU(i + 1, j, k)], idx + 1);
                add(g.av[g.idxV(i, j, k)], idx - n);
                add(g.av[g.idxV(i, j + 1, k)], idx + n);
                add(g.aw[g.idxW(i, j, k)], idx - nn);
                add(g.aw[g.idxW(i, j, k + 1)], idx + nn);
                const double r = rhsScale * static_cast<double>(div_[idx]) - lap / (h * h);
                s += r * r;
            }
        return s;
    });
    return std::sqrt(acc);
}

// Formula (5): u -= (dt/rho) (p_i - p_{i-1}) / h. Stranica u(i) lezi izmedju celija i-1 i i,
// pa koristi samo njihovu razliku pritiska. Stranice uz cvrste celije se preskacu i ostaju 0.
void FluidSolver::projectVelocity() {
    Grid3D& g = grid_;
    const int   n = g.n();
    const float s = cfg_.dt / (cfg_.rho * g.h());

    // Kao applyBoundaries(): tri nezavisne petlje (pisu u, v, w; citaju samo p) u jednom regionu, sa nowait.
#pragma omp parallel if(omp_)
    {
#pragma omp for schedule(runtime) nowait
        for (int k = 0; k < n; ++k)
            for (int j = 0; j < n; ++j)
                for (int i = 1; i < n; ++i)
                    if (!g.blockedU(i, j, k))
                        g.u[g.idxU(i, j, k)] -= s * (g.p[g.idxC(i, j, k)] - g.p[g.idxC(i - 1, j, k)]);

#pragma omp for schedule(runtime) nowait
        for (int k = 0; k < n; ++k)
            for (int j = 1; j < n; ++j)
                for (int i = 0; i < n; ++i)
                    if (!g.blockedV(i, j, k))
                        g.v[g.idxV(i, j, k)] -= s * (g.p[g.idxC(i, j, k)] - g.p[g.idxC(i, j - 1, k)]);

#pragma omp for schedule(runtime) nowait
        for (int k = 1; k < n; ++k)
            for (int j = 0; j < n; ++j)
                for (int i = 0; i < n; ++i)
                    if (!g.blockedW(i, j, k))
                        g.w[g.idxW(i, j, k)] -= s * (g.p[g.idxC(i, j, k)] - g.p[g.idxC(i, j, k - 1)]);
    }

    applyBoundaries();
}
