// Faza 1: advekcija (semi-Lagrange iz specifikacije; MacCormack samo za vizualizaciju).
#include "FluidSolver.h"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "Parallel.h"

namespace {
    // Stagger je parametar sablona: dimenzije i ofseti postaju konstante pri prevodjenju, a osam
    // uzoraka se cita iz jedne bazne adrese (i1 = i0 + 1 uvijek, jer je i0 <= dim - 2).
    // Redoslijed i oblik racuna je isti kao ranije, pa su rezultati bit-po-bit isti.
    template <Stagger Where>
    inline float sampleT(const std::vector<float>& f, int n, float h, Vec3 x, float* lo = nullptr,
        float* hi = nullptr) {
        // Ofset prvog uzorka u jedinicama h: centri celija su na (i + 0.5) h, a stranice
        // na i h duz svoje ose (isto kao uPos/vPos/wPos u Grid3D).
        constexpr bool ex = Where == Stagger::U, ey = Where == Stagger::V, ez = Where == Stagger::W;
        const int   nx = n + (ex ? 1 : 0), ny = n + (ey ? 1 : 0), nz = n + (ez ? 1 : 0);
        constexpr float ox = ex ? 0.0f : 0.5f, oy = ey ? 0.0f : 0.5f, oz = ez ? 0.0f : 0.5f;

        // Zid ne propusta dim ni temperaturu, pa tacka unazad ostaje u kutiji (spec. 2.9).
        x.x = std::min(std::max(x.x, 0.0f), 1.0f);
        x.y = std::min(std::max(x.y, 0.0f), 1.0f);
        x.z = std::min(std::max(x.z, 0.0f), 1.0f);

        // Ogranicenje na [0, dim-1] i i0 <= dim-2, da svih 8 susjeda postoji.
        const float gx = std::min(std::max(x.x / h - ox, 0.0f), static_cast<float>(nx - 1));
        const float gy = std::min(std::max(x.y / h - oy, 0.0f), static_cast<float>(ny - 1));
        const float gz = std::min(std::max(x.z / h - oz, 0.0f), static_cast<float>(nz - 1));

        const int i0 = std::min(static_cast<int>(gx), nx - 2);
        const int j0 = std::min(static_cast<int>(gy), ny - 2);
        const int k0 = std::min(static_cast<int>(gz), nz - 2);
        const float tx = gx - static_cast<float>(i0);
        const float ty = gy - static_cast<float>(j0);
        const float tz = gz - static_cast<float>(k0);

        const std::size_t sy = static_cast<std::size_t>(nx);
        const std::size_t sz = sy * static_cast<std::size_t>(ny);
        const float* p = f.data() + static_cast<std::size_t>(i0) + sy * static_cast<std::size_t>(j0) + sz * static_cast<std::size_t>(k0);

        // Oblik a + t (b - a) za a == b daje tacno a, pa konstantno polje ostaje tacno
        // konstantno (test T2).
        auto lerp = [](float a, float b, float t) { return a + t * (b - a); };

        const float a000 = p[0], a100 = p[1];
        const float a010 = p[sy], a110 = p[sy + 1];
        const float a001 = p[sz], a101 = p[sz + 1];
        const float a011 = p[sz + sy], a111 = p[sz + sy + 1];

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

    // Ako su lo/hi zadani, vraca i min/max 8 uzoraka oko tacke (limiter za MacCormack,
    // Selle i dr. 2008).
    float sampleField(const std::vector<float>& f, int n, float h, Stagger where, Vec3 x,
        float* lo = nullptr, float* hi = nullptr) {
        switch (where) {
        case Stagger::U: return sampleT<Stagger::U>(f, n, h, x, lo, hi);
        case Stagger::V: return sampleT<Stagger::V>(f, n, h, x, lo, hi);
        case Stagger::W: return sampleT<Stagger::W>(f, n, h, x, lo, hi);
        default:         return sampleT<Stagger::Cell>(f, n, h, x, lo, hi);
        }
    }
}  // namespace

float FluidSolver::interpolate(const std::vector<float>& f, Stagger where, Vec3 x) const {
    return sampleField(f, grid_.n(), grid_.h(), where, x);
}

Vec3 FluidSolver::velocityAt(Vec3 x) const {
    const int   n = grid_.n();
    const float h = grid_.h();
    return { sampleT<Stagger::U>(grid_.u, n, h, x), sampleT<Stagger::V>(grid_.v, n, h, x),
            sampleT<Stagger::W>(grid_.w, n, h, x) };
}

// Eulerov korak unazad (formula (3)). Brzina se cita iz grid_, koji advekcija mijenja tek pri zamjeni
// bafera na kraju faze, pa je to uvijek polje s pocetka koraka (spec. 2.4).
Vec3 FluidSolver::trace(Vec3 x, float signedDt) const {
    const Vec3 v = velocityAt(x);
    return Vec3{ x.x - signedDt * v.x, x.y - signedDt * v.y, x.z - signedDt * v.z };
}

// xb = trace(x, +dt), xf = trace(x, -dt).
//  SemiLagrange (formula (3)): dst(x) = src(xb)
//  MacCormack:  hat(x) = src(xb);  dst(x) = hat(x) + 0.5 (src(x) - hat(xf))
// Kod MacCormacka se rezultat ogranicava na [min, max] 8 uzoraka src oko xb, jer
// korekcija greske inace pravi nove ekstreme i nestabilnost (Selle i dr. 2008).
// Uzorci na cvrstim celijama i stranicama uz njih su 0.
// Skalar (dim, temperatura) je na pocetku nula u vecem dijelu kutije. Ako je src jednak nuli u svih
// (R = ceil(pomak) + 2) celija oko x, svih osam uzoraka u xb (i u hat(xf)) je nula, pa je rezultat
// advekcije u x tacno nula i trasiranje se moze preskociti; rezultat je isti bit-po-bit.
// pomak = max|u| dt / h (u celijama) s gornje granice brzine iz polja na pocetku koraka.
// Vraca false ako preskakanje ne bi uspjelo (skoro sve je aktivno) pa se obicna petlja koristi bez provjera.
bool FluidSolver::buildActiveMask(const std::vector<float>& src) {
    const Grid3D& g = grid_;
    const int     n = g.n();

    // Faza 1, B3. Sve je ili po k-sloju (pa se djelimicni rezultati spajaju u jednoj niti) ili po liniji celija,
    // a max, brojanje i dilatacija ne zavise od redoslijeda, pa je rezultat isti za bilo koji broj niti i raspored.
    // Najveca brzina po komponenti; slices = broj k-slojeva polja (u i v: n, w: n + 1).
    float vmax = 0.0f;
    bool  allFinite = true;
    // Bez lambde: MSVC ne dozvoljava da klauzule #pragma omp unutar lambde koriste uhvacene varijable.
    // Polja brzine i broj njihovih k-slojeva (u i v: n, w: n + 1).
    const std::vector<float>* const velocity[3] = { &g.u, &g.v, &g.w };
    const int                       velocitySlices[3] = { n, n, n + 1 };
    for (int fi = 0; fi < 3; ++fi) {
        const std::vector<float>& f = *velocity[fi];
        const int                 slices = velocitySlices[fi];
        const std::size_t         slice = f.size() / static_cast<std::size_t>(slices);
        std::vector<float>        partMax(static_cast<std::size_t>(slices), 0.0f);
        std::vector<std::uint8_t> partBad(static_cast<std::size_t>(slices), 0);
#pragma omp parallel for schedule(static) if(omp_)
        for (int k = 0; k < slices; ++k) {
            const float* p = f.data() + slice * static_cast<std::size_t>(k);
            float        m = 0.0f;
            std::uint8_t bad = 0;
            for (std::size_t i = 0; i < slice; ++i) {
                const float a = std::fabs(p[i]);
                if (!std::isfinite(a)) bad = 1;     // NaN ili Inf: ne preskace se nista (vidi dolje)
                else if (a > m) m = a;
            }
            partMax[static_cast<std::size_t>(k)] = m;
            partBad[static_cast<std::size_t>(k)] = bad;
        }
        for (int k = 0; k < slices; ++k) {
            vmax = std::max(vmax, partMax[static_cast<std::size_t>(k)]);
            if (partBad[static_cast<std::size_t>(k)]) allFinite = false;
        }
    }
    if (!allFinite) return false;
    const int R = static_cast<int>(std::ceil(vmax * cfg_.dt / g.h())) + 2;
    if (R > n) return false;

    const std::size_t cells = g.cellCount();
    const std::size_t sn = static_cast<std::size_t>(n);
    active_.assign(cells, 0);
    // Oznacavanje nenultih celija; broj ih se sabira po k-sloju (cijeli brojevi, tacno za svaki redoslijed).
    std::vector<std::size_t> perSlice(sn, 0);
#pragma omp parallel for schedule(static) if(omp_)
    for (int k = 0; k < n; ++k) {
        const std::size_t first = sn * sn * static_cast<std::size_t>(k);
        std::size_t       cnt = 0;
        for (std::size_t i = first; i < first + sn * sn; ++i)
            if (src[i] != 0.0f) { active_[i] = 1; ++cnt; }
        perSlice[static_cast<std::size_t>(k)] = cnt;
    }
    std::size_t nonzero = 0;
    for (std::size_t c : perSlice) nonzero += c;
    if (nonzero == 0) return true;                       // sve je nula
    if (nonzero * 3 > cells) return false;               // vec je zauzeto >1/3 kutije: preskakanje ne isplati

    // Dilatacija po svakoj osi posebno (kocka radijusa R): klizni zbir po liniji od n celija.
    // Linije jedne ose su nezavisne, pa se dijele nitima; tri ose idu jedna za drugom (implicitna barijera
    // poslije svake petlje). Bafer `run` je po niti (deklarisan unutar paralelne regije), a ne dijeljen.
#pragma omp parallel if(omp_)
    {
        std::vector<int> run(sn);
        auto pass = [&](std::size_t base, std::size_t stride) {
            // linija od n celija: base + t * stride
            int sum = 0;
            for (int t = 0; t < std::min(R, n - 1) + 1 && t < n; ++t) sum += active_[base + static_cast<std::size_t>(t) * stride];
            for (int t = 0; t < n; ++t) {
                run[t] = sum > 0;
                const int add = t + R + 1, sub = t - R;
                if (add < n) sum += active_[base + static_cast<std::size_t>(add) * stride];
                if (sub >= 0) sum -= active_[base + static_cast<std::size_t>(sub) * stride];
            }
            for (int t = 0; t < n; ++t) active_[base + static_cast<std::size_t>(t) * stride] = static_cast<std::uint8_t>(run[t]);
            };
#pragma omp for schedule(static)
        for (int k = 0; k < n; ++k)
            for (int j = 0; j < n; ++j) pass(sn * (static_cast<std::size_t>(j) + sn * k), 1);
#pragma omp for schedule(static)
        for (int k = 0; k < n; ++k)
            for (int i = 0; i < n; ++i) pass(static_cast<std::size_t>(i) + sn * sn * k, sn);
#pragma omp for schedule(static)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i) pass(static_cast<std::size_t>(i) + sn * j, sn * sn);
    }
    return true;
}

template <Stagger Where>
void FluidSolver::advectFieldT(const std::vector<float>& src, std::vector<float>& dst, AdvectionScheme scheme) {
    constexpr Stagger where = Where;   // konstanta pri prevodjenju: switch-evi ispod se svode na jednu granu
    const Grid3D& g = grid_;
    const int     n = g.n();
    const float   h = g.h();
    const float   dt = cfg_.dt;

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
        case Stagger::U: return g.blockedU(i, j, k);
        case Stagger::V: return g.blockedV(i, j, k);
        case Stagger::W: return g.blockedW(i, j, k);
        default:         return g.isSolid(i, j, k);
        }
        };
    auto index = [&](int i, int j, int k) {
        return static_cast<std::size_t>(i) + static_cast<std::size_t>(nx) *
            (static_cast<std::size_t>(j) + static_cast<std::size_t>(ny) * k);
        };
    auto sample = [&](const std::vector<float>& f, Vec3 x, float* lo = nullptr, float* hi = nullptr) {
        return sampleT<Where>(f, n, h, x, lo, hi);
        };

    // Preskakanje praznih dijelova polja (samo dim/temperatura; vidi buildActiveMask).
    bool useSkip = false;
    if constexpr (Where == Stagger::Cell) useSkip = buildActiveMask(src);

    // Faza 1, B1: svaka iteracija pise samo svoj idx, a polja koja cita (src, grid_.u/v/w) se ne mijenjaju do
    // zamjene bafera u advect(). schedule(runtime): static ili dynamic se bira sa --schedule (E5), jer preskakanje
    // praznih celija daje neravnomjeran posao po k-slojevima.
    //
    // SIMD: kad se preskakanje ne koristi (sva tri polja brzine i dim/temperatura kad je kutija vec dobrim dijelom
    // puna), unutrasnja petlja po i ide kroz FLUID_SIMD u obliku bez grananja: uzorak se izracuna za svaku celiju, a
    // `masked ? 0 : uzorak` je blend (celija u prepreci daje isti 0 kao prije; racun za nju je bezopasan, jer
    // sampleT stezanjem drzi sve indekse unutar polja). Kad se preskakanje koristi, ostaje skalarna petlja:
    // njen smisao je upravo da se prazne celije uopste ne racunaju, a SIMD traka koja ima bar jednu aktivnu
    // celiju bi ionako racunala svih osam. Trilinearna interpolacija cita 8 susjeda sa proizvoljnih adresa
    // (gather), pa je dobitak ovdje manji nego u pritisku; provjeriti izvjestajem vektorizatora.
    std::vector<float>& semiLagrangeOut = (scheme == AdvectionScheme::SemiLagrange) ? dst : hat_;
    float* const        semiOut = semiLagrangeOut.data();
#pragma omp parallel for schedule(runtime) if(omp_)
    for (int k = 0; k < nz; ++k)
        for (int j = 0; j < ny; ++j) {
            if (useSkip) {
                for (int i = 0; i < nx; ++i) {
                    const std::size_t idx = index(i, j, k);
                    if (!active_[idx]) { semiOut[idx] = 0.0f; continue; }
                    semiOut[idx] = masked(i, j, k) ? 0.0f : sample(src, trace(pos(i, j, k), dt));
                }
            }
            else {
                FLUID_SIMD
                    for (int i = 0; i < nx; ++i) {
                        const std::size_t idx = index(i, j, k);
                        const float       v = sample(src, trace(pos(i, j, k), dt));
                        semiOut[idx] = masked(i, j, k) ? 0.0f : v;
                    }
            }
        }
    if (scheme == AdvectionScheme::SemiLagrange) return;

    // MacCormack (B2). Cita hat_ iz petlje iznad (barijera na njenom kraju), a pise samo dst[idx];
    // lo, hi i p su lokalni u tijelu petlje, pa su po niti.
    // SIMD: isto kao gore (vektorska putanja samo bez preskakanja, blend umjesto `continue`).
    float* const dstP = dst.data();
#pragma omp parallel for schedule(runtime) if(omp_)
    for (int k = 0; k < nz; ++k)
        for (int j = 0; j < ny; ++j) {
            if (useSkip) {
                for (int i = 0; i < nx; ++i) {
                    const std::size_t idx = index(i, j, k);
                    if (!active_[idx] || masked(i, j, k)) { dstP[idx] = 0.0f; continue; }
                    const Vec3 p = pos(i, j, k);
                    float lo, hi;
                    (void)sample(src, trace(p, dt), &lo, &hi);
                    const float back = sample(hat_, trace(p, -dt));
                    const float val = hat_[idx] + 0.5f * (src[idx] - back);
                    dstP[idx] = std::min(std::max(val, lo), hi);
                }
            }
            else {
                FLUID_SIMD
                    for (int i = 0; i < nx; ++i) {
                        const std::size_t idx = index(i, j, k);
                        const Vec3 p = pos(i, j, k);
                        float lo, hi;
                        (void)sample(src, trace(p, dt), &lo, &hi);
                        const float back = sample(hat_, trace(p, -dt));
                        const float val = hat_[idx] + 0.5f * (src[idx] - back);
                        const float r = std::min(std::max(val, lo), hi);
                        dstP[idx] = masked(i, j, k) ? 0.0f : r;
                    }
            }
        }
}

void FluidSolver::advectField(const std::vector<float>& src, std::vector<float>& dst, Stagger where,
    AdvectionScheme scheme) {
    switch (where) {
    case Stagger::U: advectFieldT<Stagger::U>(src, dst, scheme); break;
    case Stagger::V: advectFieldT<Stagger::V>(src, dst, scheme); break;
    case Stagger::W: advectFieldT<Stagger::W>(src, dst, scheme); break;
    case Stagger::Cell: advectFieldT<Stagger::Cell>(src, dst, scheme); break;
    }
}

// Suma u double (spec. 5.2) i po k-slojevima (sumSlices), da broj niti ne mijenja faktor.
void FluidSolver::restoreTotal(const std::vector<float>& before, std::vector<float>& after) {
    const std::size_t slice = static_cast<std::size_t>(grid_.n()) * grid_.n();
    auto sliceSum = [slice](const std::vector<float>& f) {
        return [&f, slice](int k) {
            double s = 0.0;
            const float* p = f.data() + slice * static_cast<std::size_t>(k);
            for (std::size_t i = 0; i < slice; ++i) s += p[i];
            return s;
            };
        };
    const double sumBefore = sumSlices(grid_.n(), omp_, sliceSum(before));
    const double sumAfter = sumSlices(grid_.n(), omp_, sliceSum(after));
    if (sumAfter <= 0.0) return;
    const float scale = static_cast<float>(sumBefore / sumAfter);
    // B4: elementi su nezavisni; ravna petlja, pa schedule(static) (dynamic bi uz podjelu od 1 iteracije bio spor).
    // SIMD: petlja je podijeljena po k-slojevima (n * n elemenata) da FLUID_SIMD stoji ispod `omp for`.
    // Suma gore (sumSlices) se namjerno NE vektorizuje: SIMD bi promijenio redoslijed sabiranja u double-u.
    const int   n = grid_.n();
    const int   sliceLen = n * n;
    float* const out = after.data();
#pragma omp parallel for schedule(static) if(omp_)
    for (int k = 0; k < n; ++k) {
        const int len = sliceLen;
        const float factor = scale;
        float* __restrict o = out + static_cast<std::size_t>(len) * k;
        FLUID_SIMD
            for (int i = 0; i < len; ++i) o[i] = std::min(1.0f, o[i] * factor);
    }
}

void FluidSolver::advect() {
    const Grid3D& g = grid_;

    const AdvectionScheme vel = cfg_.velocityAdvection, scal = cfg_.scalarAdvection;
    if (vel != AdvectionScheme::SemiLagrange || scal != AdvectionScheme::SemiLagrange) {
        const std::size_t need = std::max(std::max(g.uCount(), g.vCount()), std::max(g.wCount(), g.cellCount()));
        if (hat_.size() < need) hat_.assign(need, 0.0f);
    }

    advectField(g.u, u2_, Stagger::U, vel);
    advectField(g.v, v2_, Stagger::V, vel);
    advectField(g.w, w2_, Stagger::W, vel);
    advectField(g.c, c2_, Stagger::Cell, scal);
    if (cfg_.useTemperature) advectField(g.theta, theta2_, Stagger::Cell, scal);
    if (cfg_.conserveScalarMass) {
        restoreTotal(g.c, c2_);
        if (cfg_.useTemperature) restoreTotal(g.theta, theta2_);
    }

    grid_.u.swap(u2_);
    grid_.v.swap(v2_);
    grid_.w.swap(w2_);
    grid_.c.swap(c2_);
    if (cfg_.useTemperature) grid_.theta.swap(theta2_);
}