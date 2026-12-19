// Faze 3-6: granice, divergencija, pritisak (Jacobi v1.1, crveno-crni Gauss-Seidel/SOR v2) i projekcija.
#include "FluidSolver.h"

#include <algorithm>
#include <cmath>

#include "Parallel.h"

#if defined(__AVX2__)
#include <immintrin.h>
#endif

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
    float time = static_cast<float>(steps_) * cfg_.dt;
    // Kasni pocetak (S16): do startTime nema strujanja, a rampa i naleti se racunaju od startTime.
    if (t.startTime > 0.0f) {
        if (time < t.startTime) return 0.0f;
        time -= t.startTime;
    }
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
    // Otkucaji srca (S18): u svakom periodu sistolni vrh (brz porast i pad) i manji dikrotski vrh poslije
    // zatvaranja zaliska; izmedju otkucaja tok ne staje (heartBase), kao u velikim arterijama.
    if (t.heartRate > 0.0f) {
        const double ph = static_cast<double>(time) * t.heartRate - std::floor(static_cast<double>(time) * t.heartRate);
        const double sys = std::exp(-std::pow((ph - 0.12) / 0.07, 2.0));
        const double dic = 0.35 * std::exp(-std::pow((ph - 0.40) / 0.06, 2.0));
        const double wave = std::min(1.0, sys + dic);
        r *= t.heartBase + (1.0f - t.heartBase) * static_cast<float>(wave);
    }
    return t.speed * r;
}

// Formula (7): d = [(u_{i+1} - u_i) + (v_{j+1} - v_j) + (w_{k+1} - w_k)] / h, sa udjelima otvorenosti
// stranica: d = sum(a * u po stranicama) / h, tj. tok kroz otvorenu povrsinu. Bez mreze prepreke su udjeli
// 0 ili 1 (Grid3D::fractionsFromMask), a brzina na zatvorenoj stranici je ionako 0, pa je to tacno (7).
// Na MAC mrezi celija (i,j,k) ima lijevu stranicu u(i) i desnu u(i+1).
// SIMD: glavna petlja racuna tok za sve celije u redu bez grananja. Zidovi tunela (i == 0 i i == n - 1) i
// cvrste celije se poprave poslije nje.
void FluidSolver::computeDivergence() {
    const Grid3D& g = grid_;
    const int     n = g.n();
    const float   invH = 1.0f / g.h();
    const bool    tunnel = cfg_.tunnel.enabled;   // zidovi x su otvoreni (zadani tok), iako je au tamo 0

    const float* const au = g.au.data();
    const float* const av = g.av.data();
    const float* const aw = g.aw.data();
    const float* const u = g.u.data();
    const float* const v = g.v.data();
    const float* const w = g.w.data();
    const auto* const  solid = g.solid.data();
    float* const       div = div_.data();

    // Svaka celija pise samo svoj div_[idx] i cita brzine sa svojih stranica.
#pragma omp parallel for schedule(runtime) if(omp_)
    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j) {
            const std::size_t row = g.idxC(0, j, k);
            const std::size_t uRow = g.idxU(0, j, k);
            const std::size_t vLo = g.idxV(0, j, k), vHi = g.idxV(0, j + 1, k);
            const std::size_t wLo = g.idxW(0, j, k), wHi = g.idxW(0, j, k + 1);
            const int len = n;   // lokalna granica petlje (MSVC kod 501)
            float* __restrict const dR = div + row;
            FLUID_SIMD
                for (int i = 0; i < len; ++i) {
                    const float du = au[uRow + i + 1] * u[uRow + i + 1] - au[uRow + i] * u[uRow + i];
                    const float dv = av[vHi + i] * v[vHi + i] - av[vLo + i] * v[vLo + i];
                    const float dw = aw[wHi + i] * w[wHi + i] - aw[wLo + i] * w[wLo + i];
                    dR[i] = (du + dv + dw) * invH;
                }
            // Rubni slucajevi van glavne petlje, da u njoj nema grananja.
            // Stranica na zidu tunela nema svoj udio (au = 0, Neumann za pritisak), pa se za tok kroz nju uzima udio
            // susjedne unutrasnje stranice: u S13, S7, S8 je to 1, a u cijevi (S18) celija uz zid cijevi koju mreza
            // djelimicno zatvara ne prima vise krvi nego sto moze proci dalje.
            if (tunnel)
                for (const int i : { 0, len - 1 }) {
                    const float aul = i == 0 ? (len > 1 ? au[uRow + 1] : 1.0f) : au[uRow + i];
                    const float aur = i == len - 1 ? (len > 1 ? au[uRow + len - 1] : 1.0f) : au[uRow + i + 1];
                    const float du = aur * u[uRow + i + 1] - aul * u[uRow + i];
                    const float dv = av[vHi + i] * v[vHi + i] - av[vLo + i] * v[vLo + i];
                    const float dw = aw[wHi + i] * w[wHi + i] - aw[wLo + i] * w[wLo + i];
                    dR[i] = (du + dv + dw) * invH;
                }
            for (int i = 0; i < len; ++i)
                if (solid[row + i]) dR[i] = 0.0f;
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
    //
    // SIMD: red (j, k) ciji su svi susjedi (j +- 1, k +- 1) unutar kutije je "unutrasnji"; u njemu je i svaki
    // pristup idx +- 1 unutar polja za SVE i = 0..n-1 (i = 0 cita zadnju celiju prethodnog reda, i = n-1 prvu
    // sljedeceg; te vrijednosti se odbacuju jer je tamo a = 0). Zato se tamo `if (a > 0) sum += ...` pise kao
    // `sum += a * p` (za a == 0 doprinos je nula), bez grananja. Dodavanje nule ne mijenja
    // sum (sum nikad nije -0), a redoslijed sabiranja je isti, pa je rezultat bit-po-bit isti kao skalarna
    // verzija. Redovi uz plohe kutije (j ili k = 0 ili n-1) idu skalarnom putanjom, jer bi idx - nn ili
    // idx + nn tamo izasli iz polja.
    void jacobiSlice(const PressureStencil& s, const float* __restrict pOld, float* __restrict pNew, int k) {
        const float* __restrict const au = s.au;
        const float* __restrict const av = s.av;
        const float* __restrict const aw = s.aw;
        const float* __restrict const invDiag = s.invDiag;
        const float* __restrict const div = s.div;
        const float       coef = s.coef;
        const int         n = s.n;
        const std::size_t sn = static_cast<std::size_t>(n), nn = sn * sn;
        for (int j = 0; j < n; ++j) {
            const std::size_t row = sn * (static_cast<std::size_t>(j) + sn * k);                          // idxC(0,j,k)
            const std::size_t uRow = (sn + 1) * (static_cast<std::size_t>(j) + sn * k);                   // idxU(0,j,k)
            const std::size_t vRow = sn * (static_cast<std::size_t>(j) + (sn + 1) * static_cast<std::size_t>(k));  // idxV(0,j,k)
            const bool interiorRow = j > 0 && j < n - 1 && k > 0 && k < n - 1;
            if (interiorRow) {
                const float* const pXm = pOld + row - 1;
                const float* const pXp = pOld + row + 1;
                const float* const pYm = pOld + row - sn;
                const float* const pYp = pOld + row + sn;
                const float* const pZm = pOld + row - nn;
                const float* const pZp = pOld + row + nn;
                const float* const auL = au + uRow;
                const float* const auR = au + uRow + 1;
                const float* const avL = av + vRow;
                const float* const avR = av + vRow + sn;
                const float* const awL = aw + row;
                const float* const awR = aw + row + nn;
                const float* const idR = invDiag + row;
                const float* const divR = div + row;
                float* __restrict const outR = pNew + row;

                FLUID_SIMD
                    for (int i = 0; i < n; ++i) {
                        const float id = idR[i];
                        const float a0 = auL[i], a1 = auR[i];
                        const float a2 = avL[i], a3 = avR[i];
                        const float a4 = awL[i], a5 = awR[i];
                        const float q0 = pXm[i], q1 = pXp[i], q2 = pYm[i], q3 = pYp[i];
                        const float q4 = pZm[i], q5 = pZp[i];
                        // Bez ?: (MSVC kod 1100). a >= 0, a za a == 0 proizvod je nula i ne mijenja sum.
                        float sum = 0.0f;
                        sum += a0 * q0;
                        sum += a1 * q1;
                        sum += a2 * q2;
                        sum += a3 * q3;
                        sum += a4 * q4;
                        sum += a5 * q5;
                        // id == 0 (cvrsta celija) daje nulu; "+ 0.0f" pretvara -0 u +0, kao skalarna putanja.
                        outR[i] = (sum - coef * divR[i]) * id + 0.0f;
                    }
                continue;
            }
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

#if defined(__AVX2__)
    // Crveno-crni, jedan unutrasnji red (j, k) sa AVX2 (8 celija odjednom). MSVC-ov auto-vektorizator petlju
    // `for (i = start; i < n; i += 2)` ne vektorizuje (korak nije 1, kod 1301 u /Qvec-report:2), a FLUID_SIMD
    // (loop(ivdep)) tu ne pomaze. Zato: racunaju se svih 8 uzastopnih celija reda (uzastopna ucitavanja, bez
    // gather-a), a u memoriju se maskiranim upisom (vmaskmovps) pisu samo celije boje `color`; celije druge
    // boje se ne diraju, kao u skalarnoj petlji. Iteracije su nezavisne: celija boje `color` cita samo susjede
    // suprotne boje (+-1, +-sn, +-nn), koje ovaj prolaz ne mijenja.
    // Isti racun, istim redoslijedom i bez FMA kao skalarna petlja (posebno mnozenje pa sabiranje), pa je
    // rezultat bit-po-bit isti: `a > 0 ? a * q : 0` je and sa maskom (daje +0, a sum + 0 = sum, sum nikad nije
    // -0), id == 0 (cvrsta celija) daje 0. Granice: red je unutrasnji, pa su idx - 1 i idx + 8 unutar polja
    // (prethodni/sljedeci red), kao u jacobiSlice; ostatak reda (n nije djeljiv sa 8) ide skalarno.
    void redBlackRowAvx2(const PressureStencil& s, float* p, float omega, int start, std::size_t row, std::size_t uRow,
                         std::size_t vRow) {
        const int         n = s.n;
        const std::size_t sn = static_cast<std::size_t>(n), nn = sn * sn;
        const float* const au = s.au + uRow;
        const float* const avLo = s.av + vRow;
        const float* const avHi = s.av + vRow + sn;
        const float* const awLo = s.aw + row;
        const float* const awHi = s.aw + row + nn;
        const float* const id8 = s.invDiag + row;
        const float* const dv8 = s.div + row;
        float* const       pr = p + row;
        const __m256  zero = _mm256_setzero_ps();
        const __m256  vcoef = _mm256_set1_ps(s.coef);
        const __m256  vomega = _mm256_set1_ps(omega);
        const bool    plainGS = omega == 1.0f;
        // celije boje `color` u bloku od 8 (blok pocinje parnim i): parne ili neparne trake
        const __m256i active = start == 0 ? _mm256_setr_epi32(-1, 0, -1, 0, -1, 0, -1, 0)
                                          : _mm256_setr_epi32(0, -1, 0, -1, 0, -1, 0, -1);
        // Upis: trake druge boje se pretapaju (blend) sa vrijednostima ucitanim iz p, pa se upisuje cijeli blok od 8
        // (obicni storeu). Maskirani upis (_mm256_maskstore_ps) je izmjereno bio sporiji od skalarne petlje: blok
        // i + 8 cita p[i + 7] (q0 trake 0), a maskirani upis procesor ne moze proslijediti tom citanju
        // (store-forwarding stall). Zato se upis jos i odgadja za jedan blok. Ispravno je jer ovaj prolaz ne mijenja
        // celije druge boje (upisuje se ista vrijednost koja je procitana), a q0 trake 0 je ili celija druge boje
        // ili traka koja se ne upisuje. Redovi ne dijele celije, pa se niti sa OpenMP ne preklapaju u upisu.
        __m256      pending = zero;
        std::size_t pendingAt = 0;
        bool        havePending = false;
        int i = 0;
        for (; i + 8 <= n; i += 8) {
            const __m256 id = _mm256_loadu_ps(id8 + i);
            const __m256 a0 = _mm256_loadu_ps(au + i), a1 = _mm256_loadu_ps(au + i + 1);
            const __m256 a2 = _mm256_loadu_ps(avLo + i), a3 = _mm256_loadu_ps(avHi + i);
            const __m256 a4 = _mm256_loadu_ps(awLo + i), a5 = _mm256_loadu_ps(awHi + i);
            const __m256 q0 = _mm256_loadu_ps(pr + i - 1), q1 = _mm256_loadu_ps(pr + i + 1);
            const __m256 q2 = _mm256_loadu_ps(pr + i - sn), q3 = _mm256_loadu_ps(pr + i + sn);
            const __m256 q4 = _mm256_loadu_ps(pr + i - nn), q5 = _mm256_loadu_ps(pr + i + nn);
            __m256 sum = zero;
            sum = _mm256_add_ps(sum, _mm256_and_ps(_mm256_cmp_ps(a0, zero, _CMP_GT_OQ), _mm256_mul_ps(a0, q0)));
            sum = _mm256_add_ps(sum, _mm256_and_ps(_mm256_cmp_ps(a1, zero, _CMP_GT_OQ), _mm256_mul_ps(a1, q1)));
            sum = _mm256_add_ps(sum, _mm256_and_ps(_mm256_cmp_ps(a2, zero, _CMP_GT_OQ), _mm256_mul_ps(a2, q2)));
            sum = _mm256_add_ps(sum, _mm256_and_ps(_mm256_cmp_ps(a3, zero, _CMP_GT_OQ), _mm256_mul_ps(a3, q3)));
            sum = _mm256_add_ps(sum, _mm256_and_ps(_mm256_cmp_ps(a4, zero, _CMP_GT_OQ), _mm256_mul_ps(a4, q4)));
            sum = _mm256_add_ps(sum, _mm256_and_ps(_mm256_cmp_ps(a5, zero, _CMP_GT_OQ), _mm256_mul_ps(a5, q5)));
            const __m256 gs = _mm256_mul_ps(_mm256_sub_ps(sum, _mm256_mul_ps(vcoef, _mm256_loadu_ps(dv8 + i))), id);
            __m256 upd = gs;
            if (!plainGS) {
                const __m256 cur = _mm256_loadu_ps(pr + i);
                upd = _mm256_add_ps(cur, _mm256_mul_ps(vomega, _mm256_sub_ps(gs, cur)));
            }
            const __m256 res0 = _mm256_andnot_ps(_mm256_cmp_ps(id, zero, _CMP_EQ_OQ), upd);   // id == 0 -> 0
            const __m256 res = _mm256_blendv_ps(_mm256_loadu_ps(pr + i), res0, _mm256_castsi256_ps(active));
            if (havePending) _mm256_storeu_ps(pr + pendingAt, pending);
            pending = res;
            pendingAt = static_cast<std::size_t>(i);
            havePending = true;
        }
        if (havePending) _mm256_storeu_ps(pr + pendingAt, pending);
        for (i += start; i < n; i += 2) {   // ostatak reda (i je paran poslije blokova), skalarno
            const std::size_t c = row + i;
            const float       id = s.invDiag[c];
            if (id == 0.0f) { p[c] = 0.0f; continue; }
            float sum = 0.0f, a;
            a = au[i];         if (a > 0.0f) sum += a * p[c - 1];
            a = au[i + 1];     if (a > 0.0f) sum += a * p[c + 1];
            a = avLo[i];       if (a > 0.0f) sum += a * p[c - sn];
            a = avHi[i];       if (a > 0.0f) sum += a * p[c + sn];
            a = awLo[i];       if (a > 0.0f) sum += a * p[c - nn];
            a = awHi[i];       if (a > 0.0f) sum += a * p[c + nn];
            const float gs = (sum - s.coef * s.div[c]) * id;
            p[c] = omega == 1.0f ? gs : p[c] + omega * (gs - p[c]);
        }
    }
#endif

    // Crveno-crni: celije boje `color` u sloju k, u mjestu.
    //
    // SIMD: ista podjela na unutrasnje i rubne redove kao u jacobiSlice. U mjestu je sigurno: celija boje
    // `color` cita samo susjede suprotne boje (idx +- 1, +- sn, +- nn), koje ova petlja ne pise, a korak 2 po
    // i preskace celije iste boje, pa su iteracije nezavisne (to je obecanje koje FLUID_SIMD daje kompajleru).
    // Korak 2 znaci da su citanja p[idx +- 1] "strided"; AVX ih sklapa shuffle-ovima, pa je dobitak ovdje
    // manji nego kod Jacobija i treba ga izmjeriti (--impl serial sa i bez FLUID_SIMD).
    void redBlackSlice(const PressureStencil& s, float* p, float omega, int color, int k) {
        const float* const au = s.au;
        const float* const av = s.av;
        const float* const aw = s.aw;
        const float* const invDiag = s.invDiag;
        const float* const div = s.div;
        const float       coef = s.coef;
        const int         n = s.n;
        const bool        plainGS = omega == 1.0f;
        const bool        avx2 = simdKernels();   // AVX2 jezgro za unutrasnje redove (iskljucuje ga --no-simd)
        (void)avx2;
        const std::size_t sn = static_cast<std::size_t>(n), nn = sn * sn;
        for (int j = 0; j < n; ++j) {
            const std::size_t row = sn * (static_cast<std::size_t>(j) + sn * k);
            const std::size_t uRow = (sn + 1) * (static_cast<std::size_t>(j) + sn * k);
            const std::size_t vRow = sn * (static_cast<std::size_t>(j) + (sn + 1) * static_cast<std::size_t>(k));
            const int         start = (color ^ j ^ k) & 1;
            const bool interiorRow = j > 0 && j < n - 1 && k > 0 && k < n - 1;
#if defined(__AVX2__)
            if (interiorRow && avx2) {
                redBlackRowAvx2(s, p, omega, start, row, uRow, vRow);
                continue;
            }
#endif
            if (interiorRow) {
                FLUID_SIMD
                    for (int i = start; i < n; i += 2) {
                        const std::size_t idx = row + i;
                        const float       id = invDiag[idx];
                        const float       a0 = au[uRow + i], a1 = au[uRow + i + 1];
                        const float       a2 = av[vRow + i], a3 = av[vRow + i + sn];
                        const float       a4 = aw[idx], a5 = aw[idx + nn];
                        const float q0 = p[idx - 1], q1 = p[idx + 1], q2 = p[idx - sn], q3 = p[idx + sn];
                        const float q4 = p[idx - nn], q5 = p[idx + nn];   // ucitano bezuslovno (blend, ne maskirano ucitavanje)
                        float sum = 0.0f;
                        sum += a0 > 0.0f ? a0 * q0 : 0.0f;
                        sum += a1 > 0.0f ? a1 * q1 : 0.0f;
                        sum += a2 > 0.0f ? a2 * q2 : 0.0f;
                        sum += a3 > 0.0f ? a3 * q3 : 0.0f;
                        sum += a4 > 0.0f ? a4 * q4 : 0.0f;
                        sum += a5 > 0.0f ? a5 * q5 : 0.0f;
                        const float gs = (sum - coef * div[idx]) * id;
                        const float cur = p[idx];
                        const float upd = plainGS ? gs : cur + omega * (gs - cur);
                        p[idx] = id == 0.0f ? 0.0f : upd;
                    }
                continue;
            }
            for (int i = start; i < n; i += 2) {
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
    float* pNew = pNew_.data();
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
    Grid3D& g = grid_;
    const float h = g.h();
    const PressureStencil st{ g.au.data(), g.av.data(), g.aw.data(), invDiag_.data(), div_.data(), g.n(),
                              cfg_.rho * h * h / cfg_.dt };
    float* p = g.p.data();
    const float omega = cfg_.sorOmega;
    const int   n = g.n();

#pragma omp for schedule(runtime)
    for (int k = 0; k < n; ++k) redBlackSlice(st, p, omega, color, k);
    // <- implicitna barijera: druga boja krece tek kad je ova gotova u cijeloj kutiji
}

// Suma u double (spec. 5.2) i po k-slojevima (sumSlices): rezultat ne zavisi od broja niti.
void FluidSolver::subtractMeanPressure() {
    const Grid3D& g = grid_;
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
    // SIMD: ravna petlja podijeljena po k-slojevima (n * n elemenata); `solid ? staro : staro - mean` je blend.
    // Samo oduzimanje je elementarno (nije suma), pa je rezultat isti kao prije.
    const int          n = g.n();
    const int          sliceLen = n * n;
    float* const       pp = grid_.p.data();
    const auto* const  sol = grid_.solid.data();
#pragma omp parallel for schedule(static) if(omp_)
    for (int k = 0; k < n; ++k) {
        float* const      pk = pp + static_cast<std::size_t>(sliceLen) * k;
        const auto* const sk = sol + static_cast<std::size_t>(sliceLen) * k;
        FLUID_SIMD
            for (int i = 0; i < sliceLen; ++i) pk[i] = sk[i] ? pk[i] : pk[i] - mean;
    }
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
// pa koristi samo njihovu razliku pritiska. Stranice uz cvrste celije se ovdje ipak racunaju, a
// applyBoundaries() na kraju ih vraca na 0.
void FluidSolver::projectVelocity() {
    Grid3D& g = grid_;
    const int   n = g.n();
    const float s = cfg_.dt / (cfg_.rho * g.h());

    // Kao applyBoundaries(): tri nezavisne petlje (pisu u, v, w; citaju samo p) u jednom regionu, sa nowait.
    // SIMD: unutar reda (j, k) petlja po i je uzastopna u p i u polju brzine; bez provjere prepreke u petlji.
    const float* const pp = g.p.data();
    float* const       uP = g.u.data();
    float* const       vP = g.v.data();
    float* const       wP = g.w.data();
#pragma omp parallel if(omp_)
    {
#pragma omp for schedule(runtime) nowait
        for (int k = 0; k < n; ++k)
            for (int j = 0; j < n; ++j) {
                const std::size_t row = g.idxC(0, j, k);
                float* const      uRow = uP + g.idxU(0, j, k);
                const int len = n;
                const float factor = s;
                FLUID_SIMD
                    for (int i = 1; i < len; ++i) uRow[i] -= factor * (pp[row + i] - pp[row + i - 1]);
            }

#pragma omp for schedule(runtime) nowait
        for (int k = 0; k < n; ++k)
            for (int j = 1; j < n; ++j) {
                const std::size_t rowHi = g.idxC(0, j, k), rowLo = g.idxC(0, j - 1, k);
                float* const      vRow = vP + g.idxV(0, j, k);
                const int len = n;
                const float factor = s;
                FLUID_SIMD
                    for (int i = 0; i < len; ++i) vRow[i] -= factor * (pp[rowHi + i] - pp[rowLo + i]);
            }

#pragma omp for schedule(runtime) nowait
        for (int k = 1; k < n; ++k)
            for (int j = 0; j < n; ++j) {
                const std::size_t rowHi = g.idxC(0, j, k), rowLo = g.idxC(0, j, k - 1);
                float* const      wRow = wP + g.idxW(0, j, k);
                const int len = n;
                const float factor = s;
                FLUID_SIMD
                    for (int i = 0; i < len; ++i) wRow[i] -= factor * (pp[rowHi + i] - pp[rowLo + i]);
            }
    }

    applyBoundaries();
}