// Faza 0: izvor dima/toplote (kugla iz specifikacije ili Gaussov izvor za vizualizaciju).
#include "FluidSolver.h"

#include <algorithm>
#include <cmath>

#include "HashNoise.h"

// Izvor se ne mijenja kroz vrijeme, pa se njegove celije odrede jednom umjesto u svakom koraku
// (osim u S12, gdje izvor prati usta animiranog modela: tada svaki korak, vidi updateAnimation()).
void FluidSolver::buildSourceCells() {
    sourceCells_.clear();
    gaussian_ = GaussianLists{};
    if (!cfg_.hasSource) return;

    const int    n = grid_.n();
    const double h = 1.0 / n;
    if (cfg_.gaussian.enabled) {
        buildGaussianLists(cfg_.gaussian, gaussian_);
        for (const WeightedSample& s : gaussian_.cells) sourceCells_.push_back(s.idx);
        return;
    }
    for (int k = 0; k < n; ++k)
        for (int j = 0; j < n; ++j)
            for (int i = 0; i < n; ++i)
                if (grid_.isFluid(i, j, k) &&
                    cfg_.source.contains((i + 0.5) * h, (j + 0.5) * h, (k + 0.5) * h))
                    sourceCells_.push_back(grid_.idxC(i, j, k));
}

// Dodatni izvori (cfg.extraSources) stoje na mjestu, pa se liste prave kad se promijeni maska prepreke (reset,
// novi uzorak animiranog modela), a ne u svakom koraku kao izvor koji prati usta.
void FluidSolver::buildExtraSourceCells() {
    extraGaussian_.assign(cfg_.extraSources.size(), GaussianLists{});
    for (std::size_t s = 0; s < cfg_.extraSources.size(); ++s) buildGaussianLists(cfg_.extraSources[s], extraGaussian_[s]);
}

void FluidSolver::buildGaussianLists(const SimConfig::GaussianSource& gs, GaussianLists& out) const {
    const int    n = grid_.n();
    const double h = 1.0 / n;
    {
        // Ispod 1e-3 doprinos je nevidljiv, a odsijecanje cuva listu kratkom (oko 3 sigma).
        constexpr double kMinWeight = 1e-3;
        auto weight = [&](double x, double y, double z) {
            const double dx = x - gs.cx, dy = y - gs.cy, dz = z - gs.cz;
            return std::exp(-(dx * dx + dy * dy + dz * dz) / (static_cast<double>(gs.sigma) * gs.sigma));
            };
        // Tezina za brzinu: kao za dim, a uz jetLength > 0 jos i duz ose mlaza (vidi SimConfig.h).
        const double axisLen = std::sqrt(static_cast<double>(gs.inflowU) * gs.inflowU +
            static_cast<double>(gs.inflowV) * gs.inflowV + static_cast<double>(gs.inflowSpeed) * gs.inflowSpeed);
        const bool   jet = gs.jetLength > 0.0f && axisLen > 0.0;
        const double ax = jet ? gs.inflowU / axisLen : 0.0, ay = jet ? gs.inflowV / axisLen : 0.0,
            az = jet ? gs.inflowSpeed / axisLen : 0.0;
        auto faceWeight = [&](double x, double y, double z) {
            const double g = weight(x, y, z);
            if (!jet) return g;
            const double dx = x - gs.cx, dy = y - gs.cy, dz = z - gs.cz;
            const double s = dx * ax + dy * ay + dz * az;            // udaljenost duz ose
            if (s <= 0.0 || s >= gs.jetLength) return g;
            const double t = s / gs.jetLength;
            const double taper = 0.5 * (1.0 + std::cos(3.141592653589793 * t));
            const double sig = gs.sigma * (1.0 + gs.jetSpread * t);
            const double r2 = std::max(0.0, dx * dx + dy * dy + dz * dz - s * s);
            return std::max(g, taper * std::exp(-r2 / (sig * sig)));
            };
        // Petlje idu samo kroz kvadar oko izvora: tezina >= 1e-3 znaci r <= sqrt(ln 1000) sigma ~ 2.63 sigma od centra,
        // a uz mlaz jos najvise jetLength duz ose uz sirinu sigma (1 + jetSpread). Redoslijed (k, j, i) je isti kao
        // kroz cijelu mrezu, pa su liste iste; S12 ih pravi u svakom koraku (izvor prati usta).
        const double reach = 2.7 * gs.sigma * (jet ? 1.0 + gs.jetSpread : 1.0) + (jet ? gs.jetLength : 0.0) + h;
        auto lo = [&](double c, int first) { return std::max(first, static_cast<int>(std::floor((c - reach) / h)) - 1); };
        auto hi = [&](double c, int last) { return std::min(last, static_cast<int>(std::ceil((c + reach) / h)) + 1); };
        const int i0 = lo(gs.cx, 0), i1 = hi(gs.cx, n), j0 = lo(gs.cy, 0), j1 = hi(gs.cy, n), k0 = lo(gs.cz, 0),
            k1 = hi(gs.cz, n);
        for (int k = k0; k <= std::min(k1, n - 1); ++k)
            for (int j = j0; j <= std::min(j1, n - 1); ++j)
                for (int i = i0; i <= std::min(i1, n - 1); ++i) {
                    const double g = weight((i + 0.5) * h, (j + 0.5) * h, (k + 0.5) * h);
                    if (g >= kMinWeight && grid_.isFluid(i, j, k))
                        out.cells.push_back({ grid_.idxC(i, j, k), i, j, k, static_cast<float>(g) });
                }
        for (int k = std::max(k0, 1); k <= std::min(k1, n - 1); ++k)
            for (int j = j0; j <= std::min(j1, n - 1); ++j)
                for (int i = i0; i <= std::min(i1, n - 1); ++i) {
                    const double g = faceWeight((i + 0.5) * h, (j + 0.5) * h, k * h);
                    if (g >= kMinWeight && !grid_.blockedW(i, j, k))
                        out.facesW.push_back({ grid_.idxW(i, j, k), i, j, k, static_cast<float>(g) });
                }
        // Stranice u (okomite na x): centar na (i h, (j + 0.5) h, (k + 0.5) h), i = 1..n-1
        for (int k = k0; k <= std::min(k1, n - 1); ++k)
            for (int j = j0; j <= std::min(j1, n - 1); ++j)
                for (int i = std::max(i0, 1); i <= std::min(i1, n - 1); ++i) {
                    const double g = faceWeight(i * h, (j + 0.5) * h, (k + 0.5) * h);
                    if (g >= kMinWeight && !grid_.blockedU(i, j, k))
                        out.facesU.push_back({ grid_.idxU(i, j, k), i, j, k, static_cast<float>(g) });
                }
        // Stranice v (okomite na y): centar na ((i + 0.5) h, j h, (k + 0.5) h), j = 1..n-1
        for (int k = k0; k <= std::min(k1, n - 1); ++k)
            for (int j = std::max(j0, 1); j <= std::min(j1, n - 1); ++j)
                for (int i = i0; i <= std::min(i1, n - 1); ++i) {
                    const double g = faceWeight((i + 0.5) * h, j * h, (k + 0.5) * h);
                    if (g >= kMinWeight && !grid_.blockedV(i, j, k))
                        out.facesV.push_back({ grid_.idxV(i, j, k), i, j, k, static_cast<float>(g) });
                }
    }
}

void FluidSolver::applySource() {
    if (cfg_.tunnel.enabled) injectTunnelDye();
    if (cfg_.gaussian.enabled && cfg_.hasSource) {
        // anim*Mul_: otvorenost usta i nalet vatre animiranog modela (S12), inace 1.
        applyGaussianSource(cfg_.gaussian, gaussian_, animSmokeMul_, animThetaMul_, animSpeedMul_);
    } else {
        for (std::size_t idx : sourceCells_) {
            grid_.c[idx] = 1.0f;
            if (cfg_.useTemperature) grid_.theta[idx] = 1.0f;
        }
    }
    for (std::size_t s = 0; s < extraGaussian_.size(); ++s)
        applyGaussianSource(cfg_.extraSources[s], extraGaussian_[s], 1.0f, 1.0f, 1.0f);
}

// Pruge boje na ulazu aerotunela (S13): c = 1 u prve dvije kolone celija (i = 0, 1) ako je centar celije unutar
// pruge (|y - y_m| <= dyeWidth / 2, y_m = dyeSpacing (m + 1/2)) ili celija sadrzi y_m, i u sloju |z - 0.5| < dyeHalfDepth.
void FluidSolver::injectTunnelDye() {
    const auto& t = cfg_.tunnel;
    if (!(t.dyeSpacing > 0.0f)) return;
    const int    n = grid_.n();
    const double h = grid_.h();
    for (int k = 0; k < n; ++k) {
        const double z = (k + 0.5) * h;
        if (std::abs(z - 0.5) >= t.dyeHalfDepth) continue;
        for (int j = 0; j < n; ++j) {
            const double y = (j + 0.5) * h;
            const double m = std::floor(y / t.dyeSpacing);
            const double ym = t.dyeSpacing * (m + 0.5);
            // Celija koja sadrzi sredinu pruge je uvijek obojena, pa nijedna pruga ne nestane kad je dyeWidth < h.
            const bool containsCenter = ym >= j * h && ym < (j + 1) * h;
            if (!containsCenter && std::abs(y - ym) > 0.5 * t.dyeWidth + 1e-9) continue;
            for (int i = 0; i < std::min(2, n); ++i) {
                const std::size_t idx = grid_.idxC(i, j, k);
                if (!grid_.solid[idx]) grid_.c[idx] = 1.0f;
            }
        }
    }
}

// Izvor koji korisnik crta misem (UserSource). Radi samo u kvadru oko oblaka (2.5 radius), serijski: to je
// nekoliko hiljada celija, a isti redoslijed daje isti rezultat sa i bez OpenMP-a.
void FluidSolver::applyUserSource() {
    const UserSource& us = user_;
    if (!us.active || !(us.radius > 0.0f)) return;
    Grid3D&     g = grid_;
    const int   n = g.n();
    const float h = static_cast<float>(g.h());
    const float dt = cfg_.dt;
    const float reach = 2.5f * us.radius, reach2 = reach * reach, inv = 1.0f / (us.radius * us.radius);
    // Indeksi uzoraka (celija ili stranica) sa koordinatom (idx + off) h u [c - reach, c + reach].
    auto span = [&](float c, float off, int maxIdx, int& lo, int& hi) {
        lo = std::max(0, static_cast<int>(std::floor((c - reach) / h - off)));
        hi = std::min(maxIdx, static_cast<int>(std::ceil((c + reach) / h - off)));
    };
    auto weight = [&](float x, float y, float z) {
        const float dx = x - us.pos.x, dy = y - us.pos.y, dz = z - us.pos.z;
        const float d2 = dx * dx + dy * dy + dz * dz;
        return d2 > reach2 ? 0.0f : std::exp(-d2 * inv);
    };
    int i0, i1, j0, j1, k0, k1;
    span(us.pos.x, 0.5f, n - 1, i0, i1);
    span(us.pos.y, 0.5f, n - 1, j0, j1);
    span(us.pos.z, 0.5f, n - 1, k0, k1);
    for (int k = k0; k <= k1; ++k)
        for (int j = j0; j <= j1; ++j)
            for (int i = i0; i <= i1; ++i) {
                const std::size_t idx = g.idxC(i, j, k);
                if (g.solid[idx]) continue;
                const float gw = weight((i + 0.5f) * h, (j + 0.5f) * h, (k + 0.5f) * h);
                if (gw <= 0.0f) continue;
                g.c[idx] = std::min(1.0f, g.c[idx] + gw * us.smokeRate * dt);
                if (cfg_.useTemperature) g.theta[idx] = std::min(1.0f, g.theta[idx] + gw * us.thetaRate * dt);
            }
    if (!(us.push > 0.0f)) return;
    // Stranice: u u (i h, (j+1/2) h, (k+1/2) h), v u ((i+1/2) h, j h, ...), w u (..., k h).
    int a0, a1;
    span(us.pos.x, 0.0f, n, a0, a1);
    for (int k = k0; k <= k1; ++k)
        for (int j = j0; j <= j1; ++j)
            for (int i = a0; i <= a1; ++i) {
                if (g.blockedU(i, j, k)) continue;
                const float gw = weight(i * h, (j + 0.5f) * h, (k + 0.5f) * h) * us.push;
                float& u = g.u[g.idxU(i, j, k)];
                u += gw * (us.vel.x - u);
            }
    span(us.pos.y, 0.0f, n, a0, a1);
    for (int k = k0; k <= k1; ++k)
        for (int j = a0; j <= a1; ++j)
            for (int i = i0; i <= i1; ++i) {
                if (g.blockedV(i, j, k)) continue;
                const float gw = weight((i + 0.5f) * h, j * h, (k + 0.5f) * h) * us.push;
                float& v = g.v[g.idxV(i, j, k)];
                v += gw * (us.vel.y - v);
            }
    span(us.pos.z, 0.0f, n, a0, a1);
    for (int k = a0; k <= a1; ++k)
        for (int j = j0; j <= j1; ++j)
            for (int i = i0; i <= i1; ++i) {
                if (g.blockedW(i, j, k)) continue;
                const float gw = weight((i + 0.5f) * h, (j + 0.5f) * h, k * h) * us.push;
                float& w = g.w[g.idxW(i, j, k)];
                w += gw * (us.vel.z - w);
            }
}

// Sum ima razlicit seed za c, theta i brzinu, da ta tri polja ne dobiju istu sliku suma.
// Faktor pulsiranja zavisi samo od vremena, pa ga GPU verzija moze dobiti kao uniform
// izracunat na CPU-u (isti sin() za sve implementacije).
void FluidSolver::applyGaussianSource(const SimConfig::GaussianSource& gs, const GaussianLists& lists, float smokeMul,
                                      float thetaMul, float speedMul) {
    // Granica u cijelim koracima: 40 * 0.005f u float-u pada tacno na granicu 0.2 s, pa bi
    // poredjenje vremena moglo dati jedan korak vise ili manje zavisno od zaokruzivanja.
    if (steps_ >= std::round(static_cast<double>(gs.activeUntil) / cfg_.dt)) return;
    if (gs.activeFrom > 0.0f && steps_ < std::round(static_cast<double>(gs.activeFrom) / cfg_.dt)) return;
    const float time = static_cast<float>(steps_) * cfg_.dt;

    constexpr double kTwoPi = 6.283185307179586;
    // Uz pulseAmplitude > 1 puls je dio perioda 0 (izvor miruje izmedju naleta); nikad nije negativan.
    const float pulse = std::max(0.0f, 1.0f + gs.pulseAmplitude *
        static_cast<float>(std::sin(kTwoPi * static_cast<double>(gs.pulseFrequency) * static_cast<double>(time))));
    // Postepeni start (rampTime > 0): smoothstep od 0 do 1, pa izvor ne "eksplodira" u prvom koraku.
    // Uz activeFrom > 0 rampa krece od trenutka paljenja (glavni izvor: activeFrom = 0, isto kao ranije).
    float ramp = 1.0f;
    if (gs.rampTime > 0.0f) {
        const float x = std::min(1.0f, (gs.activeFrom > 0.0f ? time - gs.activeFrom : time) / gs.rampTime);
        ramp = x * x * (3.0f - 2.0f * x);
    }
    // Nepravilni naleti (gustAmplitude > 0): zbir tri sinusa nesamjerljivih frekvencija, mnozi i dim i brzinu.
    float gust = 1.0f;
    if (gs.gustAmplitude > 0.0f) {
        const double ft = kTwoPi * static_cast<double>(gs.gustFrequency) * static_cast<double>(time);
        const double s = 0.55 * std::sin(ft) + 0.30 * std::sin(2.13 * ft + 1.7) + 0.15 * std::sin(4.37 * ft + 4.1);
        gust = std::max(0.0f, 1.0f + gs.gustAmplitude * static_cast<float>(s));
    }
    const float smokeStep = gs.smokeRate * cfg_.dt * pulse * ramp * gust * smokeMul;
    const float thetaStep = gs.thetaRate * cfg_.dt * pulse * ramp * gust * thetaMul;
    // Ciljna brzina: uz pulseInflow i ona prati puls (dah), a uz rampTime krece od nule.
    const float inflowScale = ramp * gust * (gs.pulseInflow ? std::max(0.0f, pulse) : 1.0f) * speedMul;
    Grid3D& g = grid_;

    // Faza 1, B5: svaki uzorak ima svoj idx (listu pravi buildSourceCells, bez ponavljanja), a sum zavisi samo od
    // (i, j, k, steps_, seed), pa redoslijed izvrsavanja ne mijenja rezultat. Ravna petlja: schedule(static).
    const int cellCount = static_cast<int>(lists.cells.size());
#pragma omp parallel for schedule(static) if(omp_)
    for (int m = 0; m < cellCount; ++m) {
        const WeightedSample& s = lists.cells[static_cast<std::size_t>(m)];
        const float noiseC = 1.0f + gs.noiseAmplitude * hashSigned(s.i, s.j, s.k, steps_, gs.seed);
        g.c[s.idx] = std::min(1.0f, g.c[s.idx] + s.weight * smokeStep * noiseC);
        if (cfg_.useTemperature) {
            const float noiseT = 1.0f + gs.noiseAmplitude * hashSigned(s.i, s.j, s.k, steps_, gs.seed + 1u);
            g.theta[s.idx] = std::min(1.0f, g.theta[s.idx] + s.weight * thetaStep * noiseT);
        }
    }
    // Komponenta brzine se priblizava ciljnoj srazmjerno tezini: u centru izvora skoro je postigne,
    // na rubu je gotovo ne mijenja, pa na rubu izvora nema skoka brzine. Komponente sa ciljem 0 se ne
    // diraju (inace bi izvor kocio strujanje kroz sebe); ranije se inflowU/inflowV nisu primjenjivali.
    // Uz njihanje (wobbleAngle > 0) se zadaju sve tri komponente, jer nagnut smjer ima i one koje su u osi 0.
    const bool wobble = gs.wobbleAngle > 0.0f;
    float tu = gs.inflowU, tv = gs.inflowV, tw = gs.inflowSpeed;
    if (wobble) {
        // Osa a = smjer izvora; p1, p2 okomiti na nju. Smjer = a + nagib u ravni (p1, p2), pa normiran.
        const double len = std::sqrt(static_cast<double>(tu) * tu + static_cast<double>(tv) * tv +
            static_cast<double>(tw) * tw);
        if (len > 0.0) {
            const double ax = tu / len, ay = tv / len, az = tw / len;
            double p1x = ay, p1y = -ax;                           // a x z (vodoravno)
            double p1l = std::sqrt(p1x * p1x + p1y * p1y);
            if (p1l < 1e-6) { p1x = 1.0; p1y = 0.0; p1l = 1.0; }  // os izvora je uspravna
            p1x /= p1l; p1y /= p1l;
            const double p2x = -az * p1y, p2y = az * p1x, p2z = ax * p1y - ay * p1x;   // a x p1
            const double ft = kTwoPi * static_cast<double>(gs.wobbleFrequency) * static_cast<double>(time);
            const double w1 = gs.wobbleAngle * (0.7 * std::sin(ft) + 0.3 * std::sin(2.71 * ft + 2.3));
            const double w2 = gs.wobbleAngle * (0.7 * std::sin(1.37 * ft + 0.9) + 0.3 * std::sin(3.19 * ft + 5.1));
            const double dx = ax + w1 * p1x + w2 * p2x, dy = ay + w1 * p1y + w2 * p2y, dz = az + w2 * p2z;
            const double dl = std::sqrt(dx * dx + dy * dy + dz * dz);
            tu = static_cast<float>(len * dx / dl);
            tv = static_cast<float>(len * dy / dl);
            tw = static_cast<float>(len * dz / dl);
        }
    }
    // B5: komponenta brzine se priblizava cilju na svakoj stranici iz liste. Bez lambde, jer MSVC ne dozvoljava da
    // klauzule #pragma omp unutar lambde koriste uhvacene varijable. Svaka stranica ima svoj idx u svom polju.
    struct FaceSet { std::vector<float>* field; const std::vector<WeightedSample>* faces; float speed; unsigned salt; };
    const FaceSet sets[3] = { { &g.w, &lists.facesW, tw * inflowScale, 2u },
                              { &g.u, &lists.facesU, tu * inflowScale, 3u },
                              { &g.v, &lists.facesV, tv * inflowScale, 4u } };
    for (const FaceSet& fs : sets) {
        if (fs.speed == 0.0f && !wobble) continue;
        std::vector<float>& field = *fs.field;
        const std::vector<WeightedSample>& faces = *fs.faces;
        const float                          speed = fs.speed;
        const unsigned                       salt = fs.salt;
        const int                            count = static_cast<int>(faces.size());
#pragma omp parallel for schedule(static) if(omp_)
        for (int m = 0; m < count; ++m) {
            const WeightedSample& s = faces[static_cast<std::size_t>(m)];
            const float target = speed * (1.0f + gs.noiseAmplitude * hashSigned(s.i, s.j, s.k, steps_, gs.seed + salt));
            field[s.idx] += s.weight * (target - field[s.idx]);
        }
    }
}